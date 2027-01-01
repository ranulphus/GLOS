/* The API's calls (include/glos/api.h; docs/v1/phase-b.md, step 1: CORE).
 * glos_api (api.c) hands over every call whose number has major 2.
 *
 * An app's state (struct api2): its handles (handle.c), its timers, and
 * its events: a ring of whole events, each with its size first, so that an
 * EVENT that filters by area can take one from the middle (the ones queued
 * before it move up). The app's thread and the kernel's tick (interrupts
 * off) share it, so changes are made with interrupts off. */
#include <string.h>

#include "api2int.h"
#include "clock.h"
#include "display.h"
#include "dpmi.h"
#include "endsess.h"
#include "ndm.h"
#include "gpu.h"
#include "idle.h"
#include "io.h"
#include "kprintf.h"
#include "mgadisp.h"
#include "mixer.h"
#include "mm.h"
#include "nic.h"
#include "present.h"
#include "randombytes.h"
#include "sched.h"
#include "timer.h"
#include "vm.h"

#ifndef GLOS_BUILD
#define GLOS_BUILD "unknown"
#endif

const char *api2_build(void) { return GLOS_BUILD; }     /* (git describe's: a panic's report names it) */

#define RESUME  A2_RESUME

/* ---- helpers */

int a2_fail(struct trapframe *tf, u32 e)
{
    tf->eax = e;
    tf->eflags |= FL_CF;
    return 0;
}

int a2_ok(struct trapframe *tf, u32 v)
{
    tf->eax = v;
    return 0;
}

u32 a2_ticks_of(u32 ms)                 /* milliseconds as ticks, 1024 to the second (as api.c) */
{
    if (ms > 0x03FFFFFFu)
        ms = 0x03FFFFFFu;
    return ms + (ms * 24 + 999) / 1000;
}

u32 a2_ms_of(u32 ticks) { return (u32)(((unsigned long long)ticks * 125 + 127) >> 7); }
#define ticks_of a2_ticks_of
#define ms_of    a2_ms_of
static u32 now_ms(void) { return (u32)(((unsigned long long)timer_ticks() * 125) >> 7); }

/* The call's structure at DS:EBX: what GLOS knows of it read (n bytes at most), the rest zero; *size the
   caller's size. -1 if there is none, or its size can't even hold itself. */
int a2_rd(struct trapframe *tf, void *s, u32 n, u32 *size)
{
    u32 sz;
    memset(s, 0, n);
    if (!tf->ebx || user_rd((u16)tf->ds, tf->ebx, &sz, 4) != 0 || sz < 4)
        return -1;
    if (user_rd((u16)tf->ds, tf->ebx, s, sz < n ? sz : n) != 0)
        return -1;
    *size = sz;
    return 0;
}

/* ... and back: no more than the caller's size. */
int a2_wr(struct trapframe *tf, const void *s, u32 n, u32 size)
{
    return user_wr((u16)tf->ds, tf->ebx, s, size < n ? size : n);
}

/* ---- events */

static void qput(struct api2 *s, u32 at, const void *src, u32 n)
{
    const u8 *p = src;
    u32 i;
    for (i = 0; i < n; i++)
        s->q[(at + i) % A2_QBYTES] = p[i];
}

static void qget(const struct api2 *s, u32 at, void *dst, u32 n)
{
    u8 *p = dst;
    u32 i;
    for (i = 0; i < n; i++)
        p[i] = s->q[(at + i) % A2_QBYTES];
}

u32 a2_now_ms(void) { return now_ms(); }

static int post(struct app *a, struct glos_ev *ev, int merge);

/* An event for the app (any thread, or the tick): its time set here. 0, or -1 if the queue is full. */
int a2_post(struct app *a, struct glos_ev *ev, int merge)
{
    ev->time = now_ms();
    return post(a, ev, merge);
}

/* ... with a time of its own (a MIDI message's, when it came). */
int a2_post_at(struct app *a, struct glos_ev *ev, u32 time)
{
    ev->time = time;
    return post(a, ev, 0);
}

static int post(struct app *a, struct glos_ev *ev, int merge)
{
    struct api2 *s = a->v2;
    u32 f = irq_save();
    int r = -1;
    if (merge && s->last_merge && s->qt != s->qh) {     /* (a movement after a movement: the newer one) */
        struct glos_ev last;
        qget(s, s->last_at, &last, sizeof last);
        if (last.kind == ev->kind && last.handle == ev->handle && last.size == ev->size) {
            qput(s, s->last_at, ev, ev->size);
            irq_restore(f);
            return 0;
        }
    }
    if (ev->size >= sizeof *ev && ev->size <= GLOS_EV_MAX && s->qt - s->qh + ev->size <= A2_QBYTES) {
        if (s->qt == s->qh)
            a->ev_since = timer_ticks();        /* (waiting from now: app_stalled) */
        qput(s, s->qt, ev, ev->size);
        s->last_at = s->qt;
        s->last_merge = merge != 0;
        s->qt += ev->size;
        a->wake++;
        thread_wake(&a->wq);
        r = 0;
    } else {
        s->ndrop++;
    }
    irq_restore(f);
    return r;
}

/* The first queued event of the areas asked for (0: any) into ev (GLOS_EV_MAX bytes), taken from the queue if
   it fits room: 1 taken, 0 none, -1 too large for room (*need its size; it stays). */
static int take(struct app *a, u32 areas, void *ev, u32 room, u32 *need)
{
    struct api2 *s = a->v2;
    u32 f = irq_save(), at = s->qh, size = 0, i;
    u16 kind = 0;
    int r = 0;
    while (at != s->qt) {
        qget(s, at, &size, 4);
        qget(s, at + 4, &kind, 2);
        if (!areas || (areas >> GLOS_EV_AREA(kind) & 1))
            break;
        at += size;
    }
    if (at != s->qt) {
        if (size > room) {
            *need = size;
            r = -1;
        } else {
            qget(s, at, ev, size);
            a->ev_taken = 1;
            a->ev_since = timer_ticks();
            if (at == s->last_at)
                s->last_merge = 0;              /* (the one put last is gone: nothing takes its place) */
            for (i = at; i != s->qh; i--)       /* (those before it move up into its place) */
                s->q[(i - 1 + size) % A2_QBYTES] = s->q[(i - 1) % A2_QBYTES];
            s->qh += size;
            *need = size;
            r = 1;
        }
    }
    irq_restore(f);
    return r;
}

int api2_pending(const struct app *a) { return a->v2 && a->v2->qt != a->v2->qh; }

/* How full its queue is, 0 (empty) to 256 (full): injected keys wait while the app with the keyboard is behind
   (desk_in_busy). */
u32 api2_backlog(const struct app *a) { return a->v2 ? (a->v2->qt - a->v2->qh) / (A2_QBYTES / 256) : 0; }

/* ---- timers */

static void timer_drop(struct api2 *s, struct timer2 *t)
{
    u32 f = irq_save(), i;
    for (i = 0; i < s->ntimers; i++)
        if (s->timers[i] == t) {
            s->timers[i] = s->timers[--s->ntimers];
            break;
        }
    irq_restore(f);
}

void api2_tick(struct app *a)
{
    struct api2 *s = a->v2;
    u32 now = timer_ticks(), i;
    api2_sys_tick(a);
    api2_audio_tick(a);
    for (i = 0; i < s->ntimers; i++) {
        struct timer2 *t = s->timers[i];
        if (!t->live || (s32)(now - t->next) < 0)
            continue;
        t->count++;
        t->fired = 1;                           /* (for THREAD's WAIT) */
        thread_wake(&a->wq);
        if (t->pending) {
            t->missed++;                        /* (the one queued stands for this one too) */
        } else {
            struct glos_ev_timer ev;
            memset(&ev, 0, sizeof ev);
            ev.ev.size = sizeof ev;
            ev.ev.kind = GLOS_EV_TIMER;
            ev.ev.handle = t->handle;
            ev.count = t->count;
            ev.missed = t->missed;
            if (a2_post(a, &ev.ev, 0) == 0) {
                t->pending = 1;
                t->missed = 0;
            }
        }
        if (!t->repeat)
            t->live = 0;
        else if ((s32)(now - t->next) > (s32)t->period)
            t->next = now + t->period;          /* (far behind: from now, not a burst to catch up) */
        else
            t->next += t->period;
    }
}

/* ---- properties: by number, for each kind of handle */

static int t_ms_get(struct app *a, void *o, s32 *v, char *x, u32 *l) { (void)a; (void)x; (void)l; *v = (s32)((struct timer2 *)o)->ms; return 0; }
static int t_ms_set(struct app *a, void *o, s32 v, const char *x, u32 l)
{
    struct timer2 *t = o;
    u32 f;
    (void)a; (void)x; (void)l;
    if (v < 1)
        return GLOS_E_ARGUMENT;
    f = irq_save();
    t->ms = (u32)v;
    t->period = ticks_of((u32)v);
    t->next = timer_ticks() + t->period;
    irq_restore(f);
    return 0;
}
static int t_rep_get(struct app *a, void *o, s32 *v, char *x, u32 *l) { (void)a; (void)x; (void)l; *v = ((struct timer2 *)o)->repeat; return 0; }
static int t_rep_set(struct app *a, void *o, s32 v, const char *x, u32 l)
{
    struct timer2 *t = o;
    (void)a; (void)x; (void)l;
    t->repeat = v != 0;
    return 0;
}
static int t_count_get(struct app *a, void *o, s32 *v, char *x, u32 *l) { (void)a; (void)x; (void)l; *v = (s32)((struct timer2 *)o)->count; return 0; }
static int t_name_get(struct app *a, void *o, s32 *v, char *x, u32 *l)
{
    struct timer2 *t = o;
    (void)a; (void)v;
    *l = (u32)strlen(t->name);
    memcpy(x, t->name, *l);
    return 0;
}
static int t_name_set(struct app *a, void *o, s32 v, const char *x, u32 l)
{
    struct timer2 *t = o;
    (void)a; (void)v;
    if (l >= sizeof t->name)
        return GLOS_E_ARGUMENT;
    memcpy(t->name, x, l);
    t->name[l] = 0;
    return 0;
}

static const struct propdef props[] = {
    { GLOS_PROP_TIMER_MS, P_NUM, t_ms_get, t_ms_set },
    { GLOS_PROP_TIMER_REPEAT, P_NUM, t_rep_get, t_rep_set },
    { GLOS_PROP_TIMER_COUNT, P_NUM | P_RO, t_count_get, 0 },
    { GLOS_PROP_TIMER_NAME, P_TEXT, t_name_get, t_name_set },
};

/* prop_call's ends: a large property's memory is let go. */
static int prop_done(char *text, char *small, int r)
{
    if (text != small)
        kfree(text);
    return r;
}

static int prop_end(struct trapframe *tf, char *text, char *small, u32 e)
{
    return prop_done(text, small, e ? a2_fail(tf, e) : a2_ok(tf, 0));
}

static int prop_call(struct app *a, struct trapframe *tf, int set)
{
    struct glos_prop p;
    const struct propdef *d = 0;
    char small[1040];                           /* (on the app's own kernel stack, 16 KB: a setter may wait for the
                                                   desktop with it in use) */
    char *text = small;
    u32 size, i, len = 0, room = sizeof small;
    int kind, e;
    void *obj;
    if (a2_rd(tf, &p, sizeof p, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    kind = handle_kind(&a->v2->h, p.handle);
    if (!kind)
        return a2_fail(tf, GLOS_E_HANDLE);
    for (i = 0; i < ARRAY_SIZE(props); i++)
        if (props[i].prop == p.prop)
            d = &props[i];
    for (i = 0; i < api2_win_nprops; i++)
        if (api2_win_props[i].prop == p.prop)
            d = &api2_win_props[i];
    for (i = 0; i < api2_thr_nprops; i++)
        if (api2_thr_props[i].prop == p.prop)
            d = &api2_thr_props[i];
    for (i = 0; i < api2_clip_nprops; i++)
        if (api2_clip_props[i].prop == p.prop)
            d = &api2_clip_props[i];
    for (i = 0; i < api2_shell_nprops; i++)
        if (api2_shell_props[i].prop == p.prop)
            d = &api2_shell_props[i];
    for (i = 0; i < api2_audio_nprops; i++)
        if (api2_audio_props[i].prop == p.prop)
            d = &api2_audio_props[i];
    for (i = 0; i < api2_net_nprops; i++)
        if (api2_net_props[i].prop == p.prop)
            d = &api2_net_props[i];
    if (!d || (p.prop >> 8) != (u32)kind || (set && (d->flags & P_RO)))
        return a2_fail(tf, (p.prop >> 8) != (u32)kind && d ? GLOS_E_KIND : GLOS_E_PROPERTY);
    obj = handle_obj(&a->v2->h, p.handle, (u8)kind);
    if (d->flags & P_BIG) {                     /* (a large one's bytes: the kernel's memory, let go in prop_big) */
        room = 4097;
        if (!(text = kmalloc(room)))
            return a2_fail(tf, GLOS_E_MEMORY);
    }
    if (set) {
        if (d->flags & (P_TEXT | P_DATA)) {
            if (p.room >= room || (p.room && user_rd((u16)tf->ds, p.data, text, p.room) != 0))
                return prop_end(tf, text, small, GLOS_E_ARGUMENT);
            len = p.room;
        }
        e = d->set(a, obj, p.value, text, len);
        return prop_end(tf, text, small, (u32)e);
    }
    e = d->get(a, obj, &p.value, text, &len);
    if (e)
        return prop_end(tf, text, small, (u32)e);
    if (d->flags & P_DATA) {                    /* bytes as they are: all of them, or as many as there is room for */
        p.length = len;
        if (p.room && len && user_wr((u16)tf->ds, p.data, text, len <= p.room ? len : p.room) != 0)
            return prop_done(text, small, a2_fail(tf, GLOS_E_ARGUMENT));
        if (a2_wr(tf, &p, sizeof p, size) != 0)
            return prop_done(text, small, a2_fail(tf, GLOS_E_ARGUMENT));
        return prop_done(text, small, p.room < len ? a2_fail(tf, GLOS_E_ROOM) : a2_ok(tf, 0));
    }
    if (d->flags & P_TEXT) {
        u32 n = len + 1 <= p.room ? len + 1 : p.room;     /* (its NUL too, where there is room for it) */
        text[len] = 0;
        p.length = len;
        if (n && user_wr((u16)tf->ds, p.data, text, n) != 0)
            return prop_done(text, small, a2_fail(tf, GLOS_E_ARGUMENT));
        if (a2_wr(tf, &p, sizeof p, size) != 0)
            return prop_done(text, small, a2_fail(tf, GLOS_E_ARGUMENT));
        return prop_done(text, small, p.room <= len ? a2_fail(tf, GLOS_E_ROOM) : a2_ok(tf, 0));
    }
    return prop_done(text, small, a2_wr(tf, &p, sizeof p, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0));
}

/* ---- the app's state */

int api2_app_new(struct app *a)
{
    struct api2 *s = kmalloc(sizeof *s);
    if (!s)
        return -1;
    memset(s, 0, sizeof *s);
    htab_init(&s->h);
    a->v2 = s;
    {
        static u8 hooked;
        if (!hooked) {
            hooked = 1;
            api2_input_init();
            api2_settings_init();
            api2_clip_init();
        }
    }
    return 0;
}

void api2_app_gone(struct app *a)
{
    struct api2 *s = a->v2;
    u32 i = 0, h;
    void *obj;
    if (!s)
        return;
    api2_dnd_gone(a, 0);                        /* (a drag of its, or over it) */
    api2_shell_gone(a);                         /* (its tray icons, its notifications) */
    end_gone(a->id);                            /* (2.40: an app asked "may we end?" that ends: YES) */
    s->ntimers = 0;                             /* (the tick looks at these no more) */
    while (handle_next(&s->h, &i, &h, &obj) == 0) {
        handle_close(&s->h, h);
        if (GLOS_HANDLE_KIND(h) == GLOS_HK_AWAKE)
            idle_awake(-1);                     /* (the screen need stay on for it no more) */
        if (GLOS_HANDLE_KIND(h) == GLOS_HK_CLIP)
            api2_clip_close(a, obj, 0);         /* (what it was writing is dropped) */
        if (GLOS_HANDLE_KIND(h) == GLOS_HK_LIST || GLOS_HANDLE_KIND(h) == GLOS_HK_DEFRAG)
            api2_fs_close(a, GLOS_HANDLE_KIND(h), obj, 1);  /* (its watches go with the app: watch_app_gone; a
                                                           defragmenting run stops after the move under way) */
        if (GLOS_HANDLE_KIND(h) == GLOS_HK_DEBUG)
            api2_debug_close(a, obj);           /* (the program it debugged runs on) */
        if (GLOS_HANDLE_KIND(h) == GLOS_HK_TIMER || GLOS_HANDLE_KIND(h) == GLOS_HK_LOCK
            || GLOS_HANDLE_KIND(h) == GLOS_HK_SIGNAL)
            kfree(obj);                         /* (a window's is its number: the desktop took the windows away; a
                                                   thread's is its record in the app) */
    }
    if (s->ndrop || s->ndrop1x)
        kprintf("GLOS-API2 app=%u drops=%u unmapped=%u\n", a->id, s->ndrop, s->ndrop1x);
    a->v2 = 0;
    kfree(s);
}

/* ---- the calls */

static u32 machine(const struct app *a, int in_machine)        /* (as api.c's caps(): the desktop's, even under a
                                                   session; GPUWIN alone is the screen's now, and the asker's) */
{
    u32 bpp = (u32)display_desktop_bpp();
    u32 m = (mixer_on() || mixer_found() ? GLOS_MACHINE_AUDIO : 0u) | (net_up() ? GLOS_MACHINE_NET : 0u);
    if (bpp)
        m |= GLOS_MACHINE_DESKTOP;
    if (bpp && mga_desktop_card() && !in_machine)   /* (2026-12-20, DOS-GL: DRAW_GPU refuses a machine's program,
                                                   so neither is said to it, as GPUWIN isn't: on a Matrox desktop its
                                                   dglInit tried the Matrox window and failed, error 19, rather than
                                                   take the software window) */
        m |= GLOS_MACHINE_GPU | (bpp == 16 ? GLOS_MACHINE_GLWIN : 0u);
    if (present_gpuwin(a, in_machine))          /* (2.28: kernel/wm/present.c) */
        m |= GLOS_MACHINE_GPUWIN;
    return m;
}

static int version(const struct app *a, int in_machine, struct trapframe *tf)
{
    struct glos_version v;
    u32 size;
    if (!tf->ebx)
        return a2_ok(tf, (GLOS_MAJOR << 16) | GLOS_MINOR);
    if (a2_rd(tf, &v, sizeof v, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    v.major = GLOS_MAJOR;
    v.minor = GLOS_MINOR;
    v.machine = machine(a, in_machine);
    memset(v.build, 0, sizeof v.build);
    memcpy(v.build, GLOS_BUILD, strlen(GLOS_BUILD) < sizeof v.build ? strlen(GLOS_BUILD) : sizeof v.build - 1);
    memset(v.functions, 0, sizeof v.functions);
    v.functions[GLOS_AREA_CORE][0] = (1u << 14) - 1;    /* VERSION to RANDOM; (2.40) END */
    v.functions[GLOS_AREA_WIN][0] = 0x7F;               /* CREATE, SHOW, PLACE, FOCUS, ENUM, EMBED, DRAG */
    v.functions[GLOS_AREA_DRAW][0] = 0x7FFF;            /* PIXELS, PRESENT, SCREEN, the GPU's five, BLIT, MODES, CACHE,
                                                           MONITOR (2.17), PRESENT_BEGIN and _END (2.28), PRESENT_RECTS
                                                           (2.43) */
    v.functions[GLOS_AREA_INPUT][0] = 0x1F;             /* KEYS, CAPTURE, PADS, GAMEPORT, MODE */
    v.functions[GLOS_AREA_SHELL][0] = 0xFFF;            /* DESKTOP, TRAY, NOTIFY, POINT, HELP, OPEN, ASSOC, ENTRY,
                                                           RECENT, SCHEDULE, SHOW (2.14), HANDOVER (2.46) */
    v.functions[GLOS_AREA_CLIP][0] = 0x1F;              /* OPEN, PUT, GET, FORMATS, FORMAT */
    v.functions[GLOS_AREA_DND][0] = 0x07;               /* DRAG, TARGET, ANSWER */
    v.functions[GLOS_AREA_THREAD][0] = 0x3FF;           /* CREATE to SELF */
    v.functions[GLOS_AREA_JOB][0] = 0x7F;               /* RUN, READ, WRITE, SIGNAL, STATUS, SIZE, FRAME (2.15) */
    v.functions[GLOS_AREA_FS][0] = 0xFF;                /* LIST, INFO, DRIVES, WATCH, SECTORS, FORMAT (2.14),
                                                           DEFRAG (2.16), DRIVE (2.35) */
    v.functions[GLOS_AREA_AUDIO][0] = 0x7F;             /* OUT, IN, MIXER, LEVELS, MIDI_OUT, MIDI_IN, DEVICES */
    v.functions[GLOS_AREA_CAPTURE][0] = 0x07;           /* PIXELS, KEYS, MOUSE */
    v.functions[GLOS_AREA_DEBUG][0] = 0x07;             /* ATTACH, READ, WRITE */
    v.functions[GLOS_AREA_SECRETS][0] = 0x3F;           /* PUT, GET, REMOVE, STORE (phase D); GRANTS, GRANT (2.26) */
    v.functions[GLOS_AREA_NET][0] = 0x7FF;              /* RESOLVE, CONNECT, SEND, RECEIVE, LISTEN, ACCEPT, STATE,
                                                           DATAGRAM, SENDTO, RECVFROM, SERIAL */
    v.functions[GLOS_AREA_SYS][0] = 0x1F;               /* STAT, KILL, LOG, PROGRAMS, TERMINAL */
    v.functions[GLOS_AREA_SETTINGS][0] = 0xFF;          /* GET, SET, SECTIONS, KEYS, SCHEMA, WATCH, THEME, REGION */
    v.functions[GLOS_AREA_IDLE][0] = 0x0F;              /* TIME, AWAKE, SAVER, POWER */
    v.functions[GLOS_AREA_MODULES][0] = 0x03;           /* MAP, INFO (2.32) */
    return a2_wr(tf, &v, sizeof v, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, (GLOS_MAJOR << 16) | GLOS_MINOR);
}

static int init(struct trapframe *tf)
{
    struct glos_init in;
    struct app *a;
    u32 size, id;
    int r;
    if (a2_rd(tf, &in, sizeof in, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (in.major != GLOS_MAJOR)
        return a2_fail(tf, GLOS_E_VERSION);
    if ((r = app_init(tf, 1, &id)) != 0) {
        static const char *const why[] = { "?", "already", "nested", "16-bit", "parent", "exclusive", "memory" };
        kprintf("GLOS-APP refuse psp=%04x why=%s\n", dctx ? dctx->psp : 0, why[r >= 0 && r < 7 ? r : 0]);
        in.why = (u32)r;
        a2_wr(tf, &in, sizeof in, size);
        return a2_fail(tf, GLOS_E_INIT);
    }
    api2_session_gone(dctx);                    /* (what it had open as a program that was not an app: closed) */
    a = app_pending();                          /* (its name, Help page and Start menu group, for later steps) */
    if (a)
        a->terminal = (in.flags & GLOS_INIT_TERMINAL) != 0;    /* (2.1: run at a terminal, a session waits for it) */
    if (a && a->v2) {
        in.name[sizeof in.name - 1] = in.help[sizeof in.help - 1] = in.category[sizeof in.category - 1] = 0;
        memcpy(a->v2->name, in.name, sizeof in.name);
        memcpy(a->v2->help, in.help, sizeof in.help);
        memcpy(a->v2->category, in.category, sizeof in.category);
    }
    in.app = id;
    in.why = 0;
    a2_wr(tf, &in, sizeof in, size);
    tf->eax = 0;
    return 1;                                   /* (the program is an app from its return: api.c, app.c) */
}

static int time_call(struct trapframe *tf)
{
    struct glos_time t;
    u32 size;
    if (a2_rd(tf, &t, sizeof t, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    t.utc = clock_utc();
    t.how = (u32)clock_how();
    t.offset = (int)clock_offset();
    return a2_wr(tf, &t, sizeof t, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
}

static int random_call(struct trapframe *tf)
{
    struct glos_random q;
    u8 buf[256];
    u32 size;
    int r;
    if (a2_rd(tf, &q, sizeof q, &size) != 0 || q.length > sizeof buf)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    randombytes(buf, q.length);
    r = q.length && user_wr((u16)tf->ds, q.buffer, buf, q.length) != 0;
    memset(buf, 0, sizeof buf);
    return r ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
}

/* A wait's milliseconds: the structure's, or, made again after an interrupt of the app's cut it short, what
   was left then (ECX, with EDX the mark). */
u32 a2_wait_ms(struct trapframe *tf, u32 ms)
{
    if (tf->edx == RESUME) {
        tf->edx = 0;
        return tf->ecx;
    }
    return ms;
}

static int event_call(struct app *a, struct trapframe *tf)
{
    struct glos_wait w;
    u8 ev[GLOS_EV_MAX];
    u32 size, need = 0, ms, left, until = 0, wake;
    int r;
    if (a2_rd(tf, &w, sizeof w, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    ms = a2_wait_ms(tf, w.ms);
    if (ms && ms != GLOS_FOREVER)
        until = timer_ticks() + ticks_of(ms);   /* (one end for the whole wait: going round never moves it) */
    for (;;) {
        r = take(a, w.areas, ev, w.room, &need);
        if (r)
            break;
        if (!ms) {
            w.length = 0;
            return a2_wr(tf, &w, sizeof w, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
        }
        wake = a->wake;
        left = ms == GLOS_FOREVER ? 0x7FFFFFFFu : (s32)(until - timer_ticks()) > 0 ? until - timer_ticks() : 0;
        if (left)
            left = app_sleep(a, left);
        if (!left) {
            ms = 0;                             /* (it has waited that long: one more look) */
            continue;
        }
        if (a->wake != wake) {                  /* (woken by an event posted: the rest of the same wait, not all of it
                                                   again. An event of an area not asked for stays queued: going round
                                                   with the whole wait each time, the wait never ended, and an app that
                                                   asks for SYS alone hung once the clipboard changed, EDIT's own copy
                                                   telling it so, 2026-11-28. Not "anything queued": a machine's app
                                                   woken for its timer's interrupt with such an event queued went
                                                   round at once, the interrupt never let through and the remaining
                                                   time rounded up each time, for ever: smoke's APITEST in a machine,
                                                   2026-12-13) */
            continue;
        }
        if (a->kill)
            return a2_ok(tf, 0);
        tf->ecx = ms == GLOS_FOREVER ? GLOS_FOREVER : ms_of(left);     /* an interrupt of its own: again after */
        tf->edx = RESUME;                                               /* its handler, for the rest */
        return 2;
    }
    w.length = need;
    if (r < 0) {
        a2_wr(tf, &w, sizeof w, size);
        return a2_fail(tf, GLOS_E_ROOM);
    }
    if (((struct glos_ev *)ev)->kind == GLOS_EV_TIMER) {          /* its timer may queue another now */
        struct timer2 *t = handle_obj(&a->v2->h, ((struct glos_ev *)ev)->handle, GLOS_HK_TIMER);
        if (t)
            t->pending = 0;
    }
    if (user_wr((u16)tf->ds, w.buffer, ev, need) != 0 || a2_wr(tf, &w, sizeof w, size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    return a2_ok(tf, 1);
}

static int sleep_call(struct app *a, struct trapframe *tf)
{
    struct glos_sleep q;
    u32 size, ms, left;
    if (a2_rd(tf, &q, sizeof q, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    ms = a2_wait_ms(tf, q.ms);
    left = app_sleep(a, ticks_of(ms));
    if (left && !a->kill) {
        tf->ecx = ms_of(left);
        tf->edx = RESUME;
        return 2;
    }
    q.left = 0;
    return a2_wr(tf, &q, sizeof q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
}

static int timer_call(struct app *a, struct trapframe *tf)
{
    struct api2 *s = a->v2;
    struct glos_timer q;
    struct timer2 *t;
    u32 size, f;
    if (a2_rd(tf, &q, sizeof q, &size) != 0 || !q.ms)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (s->ntimers >= A2_TIMERS || !(t = kmalloc(sizeof *t)))
        return a2_fail(tf, GLOS_E_MEMORY);
    memset(t, 0, sizeof *t);
    if (!(t->handle = handle_new(&s->h, GLOS_HK_TIMER, t))) {
        kfree(t);
        return a2_fail(tf, GLOS_E_MEMORY);
    }
    t->ms = q.ms;
    t->period = ticks_of(q.ms);
    t->repeat = q.repeat != 0;
    f = irq_save();
    t->next = timer_ticks() + t->period;
    t->live = 1;
    s->timers[s->ntimers++] = t;
    irq_restore(f);
    q.handle = t->handle;
    return a2_wr(tf, &q, sizeof q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
}

static int close_call(struct app *a, struct trapframe *tf)
{
    struct api2 *s = a->v2;
    struct glos_close q;
    u32 size;
    void *obj;
    int kind;
    if (a2_rd(tf, &q, sizeof q, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    kind = handle_kind(&s->h, q.handle);
    if (!kind)
        return a2_fail(tf, GLOS_E_HANDLE);
    if (kind == GLOS_HK_TIMER)
        timer_drop(s, handle_obj(&s->h, q.handle, GLOS_HK_TIMER));
    {
        u32 f = irq_save();                     /* (the desktop's thread looks windows' handles up for its events) */
        obj = handle_close(&s->h, q.handle);
        irq_restore(f);
    }
    if (kind == GLOS_HK_TIMER)
        kfree(obj);
    else if (kind == GLOS_HK_WINDOW) {
        api2_dnd_gone(a, (u32)obj);             /* (a drag from it or over it; its being a target) */
        api2_win_close(a, (u32)obj);
    }
    else if (kind == GLOS_HK_THREAD || kind == GLOS_HK_LOCK || kind == GLOS_HK_SIGNAL)
        api2_thread_close(a, kind, obj);
    else if (kind == GLOS_HK_AWAKE)
        idle_awake(-1);
    else if (kind == GLOS_HK_CLIP)
        api2_clip_close(a, obj, 1);
    else if (kind == GLOS_HK_LIST || kind == GLOS_HK_WATCH || kind == GLOS_HK_DEFRAG)
        api2_fs_close(a, kind, obj, 0);
    else if (kind == GLOS_HK_TRAY || kind == GLOS_HK_NOTIFY)
        api2_shell_close(a, kind, obj);
    else if (kind == GLOS_HK_JOB)
        api2_job_close(a, obj);
    else if (kind == GLOS_HK_STREAM)
        api2_audio_close(a, obj);
    else if (kind == GLOS_HK_MIDI)
        api2_midi_close(a, obj);
    else if (kind == GLOS_HK_CONNECTION)
        api2_net_close(a, obj);
    else if (kind == GLOS_HK_DEBUG)
        api2_debug_close(a, obj);
    return a2_ok(tf, 0);
}

static int post_call(struct app *a, struct trapframe *tf)
{
    struct glos_post q;
    struct glos_ev_post ev;
    u32 size;
    if (a2_rd(tf, &q, sizeof q, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    memset(&ev, 0, sizeof ev);
    ev.ev.size = sizeof ev;
    ev.ev.kind = GLOS_EV_POST;
    ev.code = q.code;
    ev.a = q.a;
    ev.b = q.b;
    ev.c = q.c;
    if (q.to && q.to != a->id) {                /* (2.13) another app's: one of the same program's alone */
        struct app *t;
        u32 f = irq_save();                     /* (it can't end between being found and being told) */
        int r;
        if (!(t = app_by_id(q.to)))
            r = GLOS_E_NOT_FOUND;
        else if (strcmp(t->prog, a->prog))
            r = GLOS_E_REFUSED;
        else
            r = a2_post(t, &ev.ev, 0) != 0 ? GLOS_E_MEMORY : 0;
        irq_restore(f);
        return r ? a2_fail(tf, (u32)r) : a2_ok(tf, 0);
    }
    return a2_post(a, &ev.ev, 0) != 0 ? a2_fail(tf, GLOS_E_MEMORY) : a2_ok(tf, 0);
}

/* (2.40) END: an app's answer to GLOS_EV_QUERY_END (kernel/app/endsess.c) */
static int end_call(struct app *a, struct trapframe *tf)
{
    struct glos_end q;
    u32 size;
    int r;
    if (a2_rd(tf, &q, sizeof q, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (size < sizeof q)
        return a2_fail(tf, GLOS_E_ROOM);
    r = end_answer(a, q.ask, q.answer);
    return r ? a2_fail(tf, (u32)r) : a2_ok(tf, 0);
}

static int core(struct app *a, struct trapframe *tf, u32 n)
{
    switch (n) {
    case GLOS_CORE_CLOSE & 0xFF:
        return close_call(a, tf);
    case GLOS_CORE_GET & 0xFF:
        return prop_call(a, tf, 0);
    case GLOS_CORE_SET & 0xFF:
        return prop_call(a, tf, 1);
    case GLOS_CORE_EVENT & 0xFF:
        return event_call(a, tf);
    case GLOS_CORE_POST & 0xFF:
        return post_call(a, tf);
    case GLOS_CORE_TIMER & 0xFF:
        return timer_call(a, tf);
    case GLOS_CORE_SLEEP & 0xFF:
        return sleep_call(a, tf);
    case GLOS_CORE_YIELD & 0xFF:
        thread_yield();
        return a2_ok(tf, 0);
    case GLOS_CORE_END & 0xFF:
        return end_call(a, tf);
    }
    return a2_fail(tf, GLOS_E_FUNCTION);
}

/* The calls that wait (for an event, a time, another thread): made without the app's lock, so that its other
   threads' calls go on meanwhile. What they touch they touch in one piece (no wait between), or look up again
   after their wait. */
static int waits(u32 fn)
{
    return fn == GLOS_CORE_EVENT || fn == GLOS_CORE_SLEEP || fn == GLOS_CORE_YIELD || fn == GLOS_THREAD_EXIT
           || fn == GLOS_THREAD_JOIN || fn == GLOS_THREAD_TAKE || fn == GLOS_THREAD_WAIT;
}

static int cache_call(struct trapframe *tf)     /* DRAW's CACHE: for any program */
{
    struct glos_cache q;
    u32 size, r;
    if (a2_rd(tf, &q, sizeof q, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (q.type == GLOS_CACHE_QUERY) {           /* (2.19: the answer in `type`) */
        u32 answer;
        if ((r = glos_cache_query(q.address, q.bytes, &answer)) != 0)
            return a2_fail(tf, r);
        q.type = answer;
        return a2_wr(tf, &q, sizeof q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
    }
    r = glos_cache_range(q.address, q.bytes, q.type);
    return r ? a2_fail(tf, r) : a2_ok(tf, 0);
}

/* (N6g.6c) DRAW's CACHE in a machine: its own DOS memory by its entries (ndm_cache: the PAT's; DOS-GL's rings), a
   card's memory it has mapped as the system VM's programs have it (cache_card: the caller's own entries, the
   MTRR page one program's at a time); the query likewise */
static int cache_call_machine(struct trapframe *tf)
{
    struct glos_cache q;
    u32 size, r;
    int k;

    if (a2_rd(tf, &q, sizeof q, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (q.address >= 0x110000u)
        return cache_call(tf);
    if (q.type == GLOS_CACHE_QUERY) {
        if ((k = ndm_cache_query(dctx->machine, q.address, q.bytes)) < 0)
            return a2_fail(tf, GLOS_E_ARGUMENT);
        q.type = k == 1 ? GLOS_CACHE_WC : k ? GLOS_CACHE_MIXED : GLOS_CACHE_WB;
        return a2_wr(tf, &q, sizeof q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
    }
    if (q.type != GLOS_CACHE_WC && q.type != GLOS_CACHE_WB)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    k = ndm_cache(dctx->machine, dctx, q.address, q.bytes, q.type == GLOS_CACHE_WC);
    r = k == -2 ? GLOS_E_FUNCTION : k ? GLOS_E_ARGUMENT : 0;
    return r ? a2_fail(tf, r) : a2_ok(tf, 0);
}

/* (N6g.6b) INIT for a native machine's client: an app on its machine's own thread (app_init_machine), not detached
   to one of its own: 0 back to it, not 1 (api.c's "an app from its return") */
static int init_machine(struct trapframe *tf)
{
    struct glos_init in;
    struct app *a;
    u32 size, id;
    int r;
    if (a2_rd(tf, &in, sizeof in, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (in.major != GLOS_MAJOR)
        return a2_fail(tf, GLOS_E_VERSION);
    if ((a = ndm_app(dctx->machine)) != 0 && a->implicit) {
        a->implicit = 0;                        /* (made an app by a call before its INIT: INIT names it now, as an
                                                   app's own INIT would have, N6g.6b) */
        id = a->id;
    } else if ((r = app_init_machine(dctx->machine, ndm_prog(dctx->machine), &id)) != 0) {
        kprintf("GLOS-APP refuse psp=%04x machine=%u why=%d\n", dctx->psp, ndm_id(dctx->machine), r);
        in.why = (u32)r;
        a2_wr(tf, &in, sizeof in, size);
        return a2_fail(tf, GLOS_E_INIT);
    }
    api2_session_gone(dctx);                    /* (what it had open as a program that was not an app: closed) */
    a = ndm_app(dctx->machine);
    a->terminal = (in.flags & GLOS_INIT_TERMINAL) != 0;
    in.name[sizeof in.name - 1] = in.help[sizeof in.help - 1] = in.category[sizeof in.category - 1] = 0;
    memcpy(a->v2->name, in.name, sizeof in.name);
    memcpy(a->v2->help, in.help, sizeof in.help);
    memcpy(a->v2->category, in.category, sizeof in.category);
    in.app = id;
    in.why = 0;
    a2_wr(tf, &in, sizeof in, size);
    return a2_ok(tf, 0);
}

/* CLOSE, GET and SET for a program that is not an app, of a handle NET gave it (api2sess.c). */
int api2_session_core(struct app *a, struct trapframe *tf, u32 fn)
{
    return fn == GLOS_CORE_CLOSE ? close_call(a, tf) : prop_call(a, tf, fn == GLOS_CORE_SET);
}

int api2_call(struct trapframe *tf)
{
    struct app *a = app_cur();
    u32 fn = tf->eax, area = GLOS_FN_AREA(fn), n = fn & 0xFFu;
    int r, first, in_machine = dctx && dctx->machine;    /* (N6g.6a, the owner's of 2026-12-10: a machine's client
                                                   has the calls below that need no app, and is refused INIT,
                                                   DRAW_CACHE and the rest until N6g.6b/c: docs/v1/n6g6-plan.md) */
    /* (N6g.6b) a machine's client's app, on its machine's thread: app_cur() is the system VM's apps' alone, the
       DPMI host's branches by it */
    if (!a && in_machine)
        a = ndm_app(dctx->machine);
    if (a && present_holds(a) && fn != GLOS_DRAW_PRESENT_END)
        return a2_fail(tf, GLOS_E_REFUSED);     /* (2.28: inside a present END alone, from any of its threads or its
                                                   handlers: the screen is the app's, and no call may wait for it) */
    if (fn == GLOS_CORE_VERSION)                /* (for any program, as the others below) */
        return version(a, in_machine, tf);
    if (fn == GLOS_CORE_INIT)                   /* (a machine's: on its own thread, app_init_machine) */
        return in_machine ? init_machine(tf) : init(tf);
    if (fn == GLOS_CORE_TICKS)
        return a2_ok(tf, now_ms());
    if (area == GLOS_AREA_MODULES)              /* (2.32: MAP for any 32-bit program at its level 1, before its INIT
                                                   too, in the system VM or a machine; INFO for any: shlib.c) */
        return shlib_call(tf, n);
    if (fn == GLOS_CORE_TIME)
        return time_call(tf);
    if (fn == GLOS_CORE_RANDOM)
        return random_call(tf);
    if (fn == GLOS_DRAW_SCREEN)
        return api2_screen(tf);
    if (fn == GLOS_DRAW_CACHE)                  /* (a machine's: its own DOS memory by its entries, N6g.6c) */
        return in_machine ? cache_call_machine(tf) : cache_call(tf);
    if (fn == GLOS_SYS_STAT)                    /* (what GLOS knows of itself: GLOSLOG's, and any program's) */
        return api2_sys_stat(tf);
    if (fn == GLOS_SYS_LOG && (!a || !a->v2 || a->machine))   /* (... and its log, as far as it has got) */
        return api2_sys_log(0, tf);
    /* (N6g.6b, apps in machines by default) A machine's program built as a GLOS app (glosmark's mark: kind 1 or 3)
       that skipped INIT, asking what the system VM gives programs that are not apps (API 2.3's NET, 2.5's stream
       out: api2_session_call): made its machine's app as INIT makes it, its calls an app's from there (a safety
       net, GLOS's review: an app should INIT; WEB -dump now does). A program with no mark gets NET's calls through a
       session of its own instead, as in the system VM (2026-12-17: below; api2sess.c). */
    if (!a && in_machine && (area == GLOS_AREA_NET || fn == GLOS_AUDIO_OUT) && ndm_client_marked(dctx->machine)) {
        u32 id;
        int why = app_init_machine(dctx->machine, ndm_prog(dctx->machine), &id);

        if (why == 0 && (a = ndm_app(dctx->machine)) != 0) {
            a->implicit = 1;
            kprintf("GLOS-APP implicit machine=%u fn=%08x\n", ndm_id(dctx->machine), fn);
        }
        else
            kprintf("GLOS-APP refuse psp=%04x machine=%u why=%d (implicit)\n", dctx->psp, ndm_id(dctx->machine), why);
    }
    /* (2026-12-17) A machine's program that is not an app: NET's calls through a session of its own (api2sess.c:
       one for each DPMI program), as the system VM's full-screen ones have had since 2.3; the rest refused */
    if (!a && in_machine)
        return api2_session_call(tf, fn, &r) ? r : a2_fail(tf, GLOS_E_REFUSED);
    if (!a)                                     /* (not an app: the network's calls all the same, API 2.3) */
        return api2_session_call(tf, fn, &r) ? r : a2_fail(tf, GLOS_E_NOT_APP);
    if (!a->v2)
        return a2_fail(tf, GLOS_E_NOT_APP);        /* (made an app without asking: it has no handles or events) */
    if (a->machine && area != GLOS_AREA_CORE && area != GLOS_AREA_JOB && area != GLOS_AREA_FS
        && area != GLOS_AREA_WIN && area != GLOS_AREA_DRAW && area != GLOS_AREA_INPUT && area != GLOS_AREA_NET
        && area != GLOS_AREA_CLIP && area != GLOS_AREA_DND && area != GLOS_AREA_SETTINGS && area != GLOS_AREA_IDLE
        && area != GLOS_AREA_AUDIO && area != GLOS_AREA_CAPTURE && area != GLOS_AREA_SECRETS && area != GLOS_AREA_DEBUG
        && area != GLOS_AREA_SYS && area != GLOS_AREA_THREAD && area != GLOS_AREA_SHELL)
        return a2_fail(tf, GLOS_E_REFUSED);        /* (N6g.6b: the areas opened in a machine so far) */
    if (area > GLOS_AREA_SHELL && area != GLOS_AREA_THREAD && area != GLOS_AREA_SETTINGS && area != GLOS_AREA_IDLE
        && area != GLOS_AREA_CLIP && area != GLOS_AREA_DND && area != GLOS_AREA_FS && area != GLOS_AREA_JOB
        && area != GLOS_AREA_SYS && area != GLOS_AREA_AUDIO && area != GLOS_AREA_NET && area != GLOS_AREA_CAPTURE
        && area != GLOS_AREA_DEBUG && area != GLOS_AREA_SECRETS)
        return a2_fail(tf, GLOS_E_FUNCTION);       /* (the other areas come with phase B's later steps) */
    first = a->machine ? 1 : app_first();       /* (a machine's app: its thread its first, N6g.6b) */
    if ((!first || a->machine) && area == GLOS_AREA_DRAW && ((n >= (GLOS_DRAW_GPU & 0xFF) && n <= (GLOS_DRAW_WINVRAM & 0xFF))
                                                         || fn == GLOS_DRAW_PRESENT_BEGIN || fn == GLOS_DRAW_PRESENT_END))
        return a2_fail(tf, GLOS_E_REFUSED);        /* (the GPU is the first thread's alone: supervisor.md 12.7; and
                                                      the system VM's, not a machine's app's: N6g.6b, GPU_LOCK too) */
    if (fn == GLOS_DRAW_GPU_LOCK)               /* (not a safe point: the lock is being taken, not left) */
        return gpu_app_lock(a) == 0 ? a2_ok(tf, 0) : a2_fail(tf, GLOS_E_NO_GPU);
    if (fn == GLOS_DRAW_PRESENT_BEGIN || fn == GLOS_DRAW_PRESENT_END)    /* (2.28: never safe points, no lock: neither
                                                   waits, and the engine stays the app's across both, held and lost
                                                   as they were; kernel/wm/present.c) */
        return fn == GLOS_DRAW_PRESENT_BEGIN ? api2_present_begin(a, tf) : api2_present_end(a, tf);
    if (area == GLOS_AREA_NET || area == GLOS_AREA_DEBUG || area == GLOS_AREA_SECRETS) {   /* (NET's calls wait
                                                   for the network, DEBUG's for the program debugged, SECRETS'
                                                   for the user's password: beside the app's others, and, as
                                                   api.c, at a point where its turn with the engine may end) */
        if (first)
            gpu_safe_begin(a);
        r = area == GLOS_AREA_NET ? api2_net(a, tf, n) : area == GLOS_AREA_DEBUG ? api2_debug(a, tf, n) : api2_secrets(a, tf, n);
        if (first)
            gpu_safe_end(a);
        if (r == 2) {                           /* (N6g.6b) a machine's app's wait cut short for its interrupt: again
                                                   after its handler, ECX and EDX as the handler left them */
            tf->eax = GLOS_E_AGAIN;
            tf->eflags |= FL_CF;
            r = 0;
        }
        return r;
    }
    if (waits(fn)) {                            /* (a call that waits: beside the app's others; and
                                                   a point where the first thread's turn with the
                                                   engine may end: a DOS-GL program waiting for an event doesn't
                                                   hold the desktop up) */
        if (first)
            gpu_safe_begin(a);
        r = area == GLOS_AREA_THREAD ? api2_thread(a, tf, n) : core(a, tf, n);
        if (first)
            gpu_safe_end(a);
        if (r == 2) {                           /* cut short for an interrupt of the app's: back to its code, where
                                                   the handler runs; the caller makes the call again (ECX, EDX).
                                                   (Not straight back into the call from the handler: DJGPP's
                                                   handlers shrink the data segment to raise a signal, which only a
                                                   touch of memory in the program's own code puts right) */
            tf->eax = GLOS_E_AGAIN;
            tf->eflags |= FL_CF;
            r = 0;
        }
        return r;
    }
    if (app_api_lock(a) != 0)                   /* the app's calls one at a time: each was written for one thread */
        return a2_fail(tf, GLOS_E_REFUSED);     /* (the app is ending) */
    if (first)
        gpu_safe_begin(a);                      /* (as api.c: the app's turn with the engine may end in a wait) */
    r = area == GLOS_AREA_WIN ? api2_win(a, tf, n) : area == GLOS_AREA_DRAW ? api2_draw(a, tf, n)
      : area == GLOS_AREA_INPUT ? api2_input(a, tf, n) : area == GLOS_AREA_THREAD ? api2_thread(a, tf, n)
      : area == GLOS_AREA_SETTINGS ? api2_settings(a, tf, n) : area == GLOS_AREA_IDLE ? api2_idle(a, tf, n)
      : area == GLOS_AREA_CLIP ? api2_clip(a, tf, n) : area == GLOS_AREA_DND ? api2_dnd(a, tf, n)
      : area == GLOS_AREA_FS ? api2_fs(a, tf, n) : area == GLOS_AREA_SHELL ? api2_shell(a, tf, n)
      : area == GLOS_AREA_JOB ? api2_job(a, tf, n) : area == GLOS_AREA_SYS ? api2_sys(a, tf, n)
      : area == GLOS_AREA_AUDIO ? api2_audio(a, tf, n) : area == GLOS_AREA_CAPTURE ? api2_capture(a, tf, n)
      : core(a, tf, n);
    if (first)
        gpu_safe_end(a);
    app_api_unlock(a);
    return r;
}
