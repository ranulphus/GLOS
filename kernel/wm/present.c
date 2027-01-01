/* App-presented windows (present.h; API 2.28, docs/v1/glwin-api.md §4-7): the present state of the one screen,
 * the gate in front of GLOS's own use of the screen, and DRAW_PRESENT_BEGIN and END's work.
 *
 * An app holding the card's engine (the GPU lock, gpu.c) asks BEGIN for one of its windows: where its content
 * is, what of it shows (the visible rectangles, from the window manager's own order: wm_over) and the screen's
 * surface; its engine then copies its frame into the screen itself, and END names the block holding that frame
 * as the window's pixels from then on (what GLOS composes the window from when it must: an expose, a move). From
 * BEGIN to END the screen is the app's: GLOS neither writes nor reads its pixels, and nothing that changes what
 * BEGIN answered happens (the window's generation, pstate.c, is computed at each BEGIN and can't move inside one).
 *
 * BEGIN and END never wait, and are never safe points for the engine: an app holds the engine across them, and a
 * wait for anything of GLOS's that may want the engine meanwhile (the desktop's turn, which draws with it on the
 * Matrox; VNC's sync) would wait for the app itself. So BEGIN only takes the desktop's lock if it is free and the
 * screen is nobody's; otherwise it is refused (GLOS_E_REFUSED), and the app names its frame's block with an END
 * outside a present, which GLOS composes at its next turn. END inside a present takes no lock at all; outside
 * one it looks at the window only if the lock is free.
 *
 * The gate. Everything of GLOS's that touches the screen passes it first:
 *   - desk_lock() (desk.c) waits at it: the composer's turn, the software pointer (drawn by the composer), the
 *     saver, every window's move, size, order and drawing, an app's window calls, the input that moves windows;
 *   - screen_enter() and screen_leave() around display.c's mode sets and sessions (a mode of a window's own, the
 *     test card, the desktop going or coming back, GLOS's exit);
 *   - screen_try_enter() for those that may not wait: VNC's grab (vnc.c) and glos shot's capture (shot.c), which
 *     come back when the present has ended;
 *   - gpu.c: an app's present is no safe point for its engine (gpu_safe_begin, the watchdog's wait), and a forced
 *     take (a mode set's) waits at the gate first.
 * Users counted by screen_enter keep BEGIN off while they read or write; desk_lock's holders keep it off by the
 * lock itself.
 *
 * Nobody waits at the gate holding desk_lock (a holder that is in the manager already, by desk_lock again, passes:
 * no present can have begun while it held it), or anything END needs: END takes no lock but interrupts off, and
 * what it leaves for the desktop (the window's new pixels) waits in a slot here until the next desk_lock applies
 * it (deskapp_fronts).
 *
 * The limit: a present open 100 ms (PSTATE_LIMIT) ends the app (GLOS-GPU present-limit), checked by whoever
 * waits at the gate (each waits until then at most), by those that may not wait, and by the GPU lock's waiters.
 * Ended so, or by the app's end while one is open, the present is first SETTLING: the engine taken from the app
 * and owed a reset (gpu.c), the gate shut until that reset is done (the next owner's handover, or a waiter's
 * gpu_settle), and then the window is drawn again by GLOS.
 *
 * A window's front block keeps the format the screen had at its first END. A screen of another depth after it
 * (a mode set) composes the window from it converted (wm.c), and its app may no longer present (BEGIN refused,
 * gpuwin 0) until it lets the card go (GLOS_GPU_RELEASE) and asks again; its ENDs still name fronts in that
 * format. */
#include <string.h>

#include "kapi.h"
#include "app.h"
#include "deskint.h"
#include "display.h"
#include "gpu.h"
#include "io.h"
#include "kprintf.h"
#include "mgadisp.h"
#include "present.h"
#include "pstate.h"
#include "sched.h"
#include "timer.h"
#include "vnc.h"

#define RECTS 256                               /* rectangles BEGIN can answer (more: GLOS_E_ROOM) */
#define VIS   32                                /* ... kept for END's damage (more: the damage unclipped) */
#define OVER  160                               /* frames over a window looked at one by one (wm_over grows the
                                                   last over the rest) */

static struct pstate ps;                        /* (interrupts off around each use) */
static struct waitq gate = WAITQ("present");                       /* waiters for a present's end */
static u32 users;                               /* screen_enter's now */
static struct app *holder;                      /* whose present is open or settling */
static u32 gpuwin_app;                          /* the app holding the card for windowed GL (DRAW_GPU's gpuwin) */
static struct pstate_rect rects[RECTS];         /* (BEGIN's: under the desktop's lock) */
static struct gfx_rect over[OVER];
static struct pstate_rect vis[VIS];             /* the open present's rectangles, if no more than VIS */
static u32 nvis;
static struct pstate_rect content;              /* ... its window's content on the screen */
static u8 ptr_over;                             /* ... the software pointer over them (drawn again at its end) */
static struct present_front fronts[PSTATE_WINDOWS];

static const struct present_card *const cards[] = { &mga_present_card, &radeon_present_card };    /* (W2 G5) */
static const struct present_card *lent_card;    /* (W2 G6) the card whose engine the claim was lent: lent back at its end */

u32 present_engine_lent(void) { return lent_card ? lent_card->lent() : 0; }

/* (W2, DOS-GL 12-19) The app's front blocks' contents are undefined (its card was taken, its blocks not kept): its
   windows aren't filled from them until its next END names a fresh front. */
void present_front_drop(u32 app)
{
    u32 f = irq_save(), i;
    for (i = 0; i < ARRAY_SIZE(fronts); i++)
        if (fronts[i].app == app)
            fronts[i].how = 0;
    irq_restore(f);
}

/* desk: the desktop's card, also while a session holds the screen (what GPUWIN offers, END's checks); 0: the card
   the desktop is on now (the CPU's fills from a front block, BEGIN) */
static const struct present_card *card(int desk)
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(cards); i++)
        if (desk ? cards[i]->desk() : cards[i]->up())
            return cards[i];
    return 0;
}

/* The screen as windowed GL sees it: a 16-bit (565) or 32-bit (x8r8g8b8) desktop on a card with a part. Its
   format is then told by its bits a pixel alone. */
struct surf {
    const struct present_card *c;
    u32 offset, pitch;
    s32 w, h;
    struct gfx_fmt fmt;
};

/* desk: the desktop's layout also while a session holds the screen (VERSION's GPUWIN, DRAW_GPU, a front's format:
   a DOS program asks before its INIT, while its session still has the screen); 0: the screen now (BEGIN) */
static int surf_now(struct surf *s, int desk)
{
    const struct gfx_surface *fb = desk ? display_desktop_fb() : display_fb();
    const struct gfx_fmt *f;
    if (!(s->c = card(desk)) || !fb)
        return 0;
    f = &fb->fmt;
    if (!(f->bpp == 16 && f->rpos == 11 && f->rsize == 5 && f->gpos == 5 && f->gsize == 6 && f->bpos == 0 && f->bsize == 5)
        && !(f->bpp == 32 && f->rpos == 16 && f->rsize == 8 && f->gpos == 8 && f->gsize == 8 && f->bpos == 0 && f->bsize == 8))
        return 0;
    if (s->c->vendor == 0x1039 && f->bpp != 16)
        return 0;                               /* (W5, 2026-12-21: the SiS 6326's 3D draws 16 bits a pixel only) */
    s->c->surface(&s->offset);
    s->pitch = fb->pitch, s->w = fb->w, s->h = fb->h, s->fmt = *f;
    return 1;
}

static void surf_put(const struct surf *s, struct glos_format *f, u32 *offset, u32 *pitch, int *w, int *h)
{
    *offset = s->offset, *pitch = s->pitch, *w = s->w, *h = s->h;
    f->bpp = s->fmt.bpp;
    f->rpos = s->fmt.rpos, f->rsize = s->fmt.rsize, f->gpos = s->fmt.gpos, f->gsize = s->fmt.gsize;
    f->bpos = s->fmt.bpos, f->bsize = s->fmt.bsize;
    f->pad[0] = f->pad[1] = 0;
}

/* ---- what is left for the desktop (interrupts off) */

static void front_note(u32 win, u32 app, u32 off, u32 pitch, u32 bpp, u32 how)
{
    struct present_front *e = 0;
    u32 i;
    for (i = 0; i < ARRAY_SIZE(fronts); i++)
        if (fronts[i].how && fronts[i].win == win && fronts[i].app == app)
            e = &fronts[i];
    for (i = 0; i < ARRAY_SIZE(fronts) && !e; i++)
        if (!fronts[i].how)
            e = &fronts[i];
    if (!e) {                                   /* (every slot a window's: the first drawn again, as it is) */
        e = &fronts[0];
        e->how = (e->how & ~(u32)(PF_SET | PF_QUIET)) | PF_DAMAGE;
    }
    if (!e->how)
        e->win = win, e->app = app, e->how = how;
    else                                        /* (quiet only if all of it was: the screen has the newest) */
        e->how = ((e->how | how) & ~(u32)PF_QUIET) | (e->how & how & PF_QUIET);
    if (how & PF_SET)
        e->off = off, e->pitch = pitch, e->bpp = bpp;
}

int present_front_take(struct present_front *f)
{
    u32 fl = irq_save(), i;
    for (i = 0; i < ARRAY_SIZE(fronts); i++)
        if (fronts[i].how) {
            *f = fronts[i];
            fronts[i].how = 0;
            irq_restore(fl);
            return 1;
        }
    irq_restore(fl);
    return 0;
}

static int front_fits(const struct present_card *c, u32 app, u32 off, u32 pitch, s32 w, s32 h, u32 bpp)
{
    u32 row = (u32)w * (bpp / 8u);
    return c && w > 0 && h > 0 && (bpp == 16 || bpp == 32) && !(off & 63) && !(pitch & 63) && pitch >= row
           && c->block(app, off, pitch * (u32)(h - 1) + row);
}

/* (12-31) The present card's own address of an offset in its memory (the base a front's pixels are taken from), 0
   with none up */
void *present_vram_ptr(u32 off)
{
    const struct present_card *c = card(0);
    return c ? c->ptr(off) : 0;
}

void *present_front_ptr(u32 app, u32 off, u32 pitch, s32 w, s32 h, u32 bpp)
{
    const struct present_card *c = card(0);
    return front_fits(c, app, off, pitch, w, h, bpp) ? c->ptr(off) : 0;
}

/* ---- the state's ends other than END (interrupts off) */

static void settled_locked(void)
{
    if (ps.state == PS_SETTLING) {
        pstate_settled(&ps);
        holder = 0;
        thread_wake(&gate);
    }
}

void present_settled(void)
{
    u32 f = irq_save();
    settled_locked();
    irq_restore(f);
}

/* The open present ended other than by END (the app killed at the limit, or ending): the engine taken from it,
   its reset owed before the screen is GLOS's; the window drawn again after. */
static void abort_open(struct app *a, const char *why)
{
    if (!pstate_abort(&ps, app_id(a)))
        return;
    if (why)
        app_kill(a, why);
    front_note(ps.win, app_id(a), 0, 0, 0, PF_DAMAGE | (ptr_over ? PF_POINTER : 0u));
    if (!gpu_present_lost(a))                   /* (another has had the engine since: drained at its handover) */
        settled_locked();
    thread_wake(&gate);
    desk_kick();
}

static void expire(void)
{
    struct app *a = holder;
    kprintf("GLOS-GPU present-limit app=%u ms=%u\n", app_id(a), (u32)(((timer_ticks() - ps.start) * 125u) >> 7));
    abort_open(a, "present-limit");
}

void present_poll(void)
{
    u32 f = irq_save();
    if (pstate_expired(&ps, timer_ticks()))
        expire();
    irq_restore(f);
}

/* (interrupts off: *f the caller's flags) Until no present is open: over its limit, ended here; settling, settled
   here when nobody has the engine. */
static volatile u32 wanted;

static void gate_locked(u32 *f)
{
    int want = 0;
    while (pstate_shut(&ps)) {
        if (!want)                              /* (2026-12-19: every waiter at the gate keeps BEGIN off while it
                                                   waits, as desk_lock's: back-to-back presents starved them) */
            wanted++, want = 1;
        u32 at;
        if (ps.state == PS_SETTLING) {
            irq_restore(*f);
            gpu_settle();
            *f = irq_save();
            if (ps.state == PS_SETTLING)        /* (another has the engine: its handover settles it) */
                thread_wait(&gate, timer_ticks() + 8);
            continue;
        }
        if (pstate_expired(&ps, timer_ticks())) {
            expire();
            continue;
        }
        at = ps.start + PSTATE_LIMIT;
        thread_wait(&gate, at ? at : 1);
    }
    if (want)
        wanted--;
}

void screen_wait(void)
{
    u32 f = irq_save();
    gate_locked(&f);
    irq_restore(f);
}

void screen_enter(void)
{
    u32 f = irq_save();
    gate_locked(&f);
    users++;
    irq_restore(f);
}

int screen_try_enter(void)
{
    u32 f = irq_save();
    int ok = !pstate_shut(&ps);
    if (ok)
        users++;
    irq_restore(f);
    if (!ok)
        present_poll();
    return ok;
}

void screen_leave(void)
{
    u32 f = irq_save();
    if (users)
        users--;
    irq_restore(f);
}

int present_shut(void) { return pstate_shut(&ps); }

/* (2026-12-19, athlon64's W2 run: sshd's `glos desk` never came back while TEXCUBE presented back to back on the
   X1650) A desk_lock waiting at the gate woke at each END, found the lock free and a present open again (BEGIN's
   desk_trylock had come first), and waited again, for good: the ssh thread with it. Now a waiter says so (wanted,
   until it holds the lock), and BEGIN is refused meanwhile: the app's END names its frame outside a present, which
   the waiter's turn composes. (interrupts off) */
void present_want(int on) { wanted += on ? 1u : (u32)-1; }

int present_holds(const struct app *a) { return a && pstate_holds(&ps, app_id(a)); }

/* ---- the API */

/* (interrupts off) Windowed GL for app a (NULL: a program that isn't an app) on the screen now. */
static int gpuwin_locked(const struct app *a, int in_machine, struct surf *s)
{
    static const char *said;                    /* (the last reason given: a line when it changes, not each ask) */
    const struct gfx_surface *fb = display_desktop_fb();
    const char *why = in_machine || (a && app_in_machine(a)) ? "machine"
                    : gpuwin_app && (!a || gpuwin_app != app_id(a)) ? "held"
                    : !card(1) ? "no-card" : !fb ? "no-desktop" : !surf_now(s, 1) ? "format"
                    : a && !pstate_fmt_ok(&ps, app_id(a), s->fmt.bpp) ? "front-format" : 0;
    if (why && why != said)
        kprintf("GLOS-GPU gpuwin-off why=%s app=%u held=%u bpp=%u\n", why, a ? app_id(a) : 0, gpuwin_app,
                fb ? fb->fmt.bpp : 0);
    said = why;
    return !why;
}

int present_gpuwin(const struct app *a, int in_machine)
{
    struct surf s;
    u32 f = irq_save();
    int r = gpuwin_locked(a, in_machine, &s);
    irq_restore(f);
    return r;
}

void present_gpu(struct app *a, struct glos_gpu *g, u32 want)
{
    struct surf s;
    u32 f;
    int win;
    f = irq_save();
    win = gpuwin_locked(a, 0, &s);
    if (win || surf_now(&s, 1)) {
        g->vendor = s.c->vendor, g->regs_bytes = s.c->regs_bytes;
        g->regs2 = g->regs2_bytes = g->regs2_phys = 0;
        surf_put(&s, &g->surf_format, &g->surf_offset, &g->surf_pitch, &g->surf_w, &g->surf_h);
        /* The card for windowed GL: the first app that asks for it (gpuwin 1 in its call: an app that only
           wants the engine, a compositor window's, passes 0, as libglos's glos_gpu() does), until it ends or
           lets it go. */
        if (win && want == 1) {
            int first = !gpuwin_app;
            gpuwin_app = app_id(a);
            g->gpuwin = 1;
            if (lent_card && lent_card != s.c)
                lent_card->lend(0);
            lent_card = s.c;
            s.c->lend(gpuwin_app);              /* (W1b, W2 G6: the desktop the CPU's meanwhile) */
            if (s.c->owned)                     /* (2.30, W1b: the Matrox's handovers from an app settle its ring
                                                   and WARPs, mga_handover; W2: a Radeon's its CP, radeon_gpu.c) */
                g->engine = GLOS_GPU_ENGINE_OWNED;
            if (first)                          /* (2027-01-01, DOS-GL's W3 lines: the card and its engine said) */
                kprintf("GLOS-GPU gpuwin app=%u vendor=%04x engine=%s\n", gpuwin_app, s.c->vendor,
                        s.c->owned ? "owned" : "shared");
        }
    }
    irq_restore(f);
}

/* (interrupts off) What GLOS keeps of an app's windows that present: their records and what their ENDs left. */
static void forget(u32 id)
{
    u32 i;
    if (gpuwin_app == id) {
        gpuwin_app = 0;
        if (lent_card)                          /* (W1b, W2 G6: the engine the desktop's again) */
            lent_card->lend(0);
        lent_card = 0;
    }
    pstate_app_gone(&ps, id);
    for (i = 0; i < ARRAY_SIZE(fronts); i++)
        if (fronts[i].app == id)
            fronts[i].how = 0;
}

void present_gpu_release(struct app *a)
{
    u32 f = irq_save();
    if (gpuwin_app == app_id(a))
        kprintf("GLOS-GPU gpuwin app=%u released\n", app_id(a));
    forget(app_id(a));                          /* (never inside a present: api2.c refuses every call but END) */
    irq_restore(f);
}

/* The software pointer drawn over any of the rectangles. */
static int pointer_over(const struct wm *m, const struct pstate_rect *r, u32 n)
{
    struct gfx_rect p;
    u32 i;
    if (!wm_pointer_rect(m, &p))
        return 0;
    for (i = 0; i < n; i++)
        if (p.x < r[i].x + r[i].w && r[i].x < p.x + p.w && p.y < r[i].y + r[i].h && r[i].y < p.y + p.h)
            return 1;
    return 0;
}

/* A record for the window: one of a window that is gone given up if every one is taken (m: the manager, held). */
static struct pstate_win *record(struct wm *m, u32 win, u32 app)
{
    struct pstate_win *pw = pstate_win(&ps, win, app, 1);
    u32 i;
    for (i = 0; !pw && m && i < PSTATE_WINDOWS; i++)
        if (!wm_find(m, ps.w[i].id))
            pstate_win_gone(&ps, ps.w[i].id), pw = pstate_win(&ps, win, app, 1);
    return pw;
}

/* (W2, DOS-GL 12-19) A refused BEGIN's reason said once per reason for each app (the last app's alone kept): which of
   them holds where presents fail (athlon64's 32-bit desktop: nearly all refused, none at 16 bits). */
#define REFUSE_HOLDS 1u                         /* the engine not the app's */
#define REFUSE_BUSY 2u                          /* a present open, GLOS's screen users, wanted, a kernel thread waiting */
#define REFUSE_DESK 4u                          /* the manager someone's */
#define REFUSE_LATE 8u                          /* at the end: users, the engine gone, pstate */
static u32 refused_app, refused_seen, refused_n[4];
static volatile u32 begins;                     /* (W2) BEGINs asked, said with a kernel take (present_begins) */
/* (W2, athlon64 12-19: why=desk for whole runs, at 32 bits from the window's start and at 16 after a session) The
   window whose last BEGIN found the manager busy, and its app: the END outside after it names its front without
   kicking the desk thread. Its fill from the front kept the manager busy past the next BEGIN, which was refused
   again, and its END kicked another fill, for good. The desk thread's next turn draws the newest front anyway; the
   next BEGIN, the manager free, is the app's own copy. */
static u32 desk_refused_win, desk_refused_app;

u32 present_begins(void) { return begins; }

static int refuse(u32 id, u32 why)
{
    static const char *const what[4] = { "holds", "busy", "desk", "late" };
    u32 i = why == REFUSE_HOLDS ? 0 : why == REFUSE_BUSY ? 1 : why == REFUSE_DESK ? 2 : 3;
    if (refused_app != id)
        refused_app = id, refused_seen = 0, memset(refused_n, 0, sizeof refused_n);
    refused_n[i]++;
    if (!(refused_seen & why)) {
        refused_seen |= why;
        kprintf("GLOS-PRESENT refused app=%u why=%s (first; so far holds=%u busy=%u desk=%u late=%u)\n", id, what[i],
                refused_n[0], refused_n[1], refused_n[2], refused_n[3]);
    }
    return GLOS_E_REFUSED;
}

int present_begin(struct app *a, u32 win, struct glos_present_begin *q, present_put put, void *ctx)
{
    u32 id = app_id(a), gen_in = q->gen, f, n = 0, flags, drawn, k;
    struct pstate_view v;
    struct pstate_win *pw;
    struct wm_window *w;
    struct gfx_rect c;
    struct surf s;
    struct wm *m;
    u64 h = PSTATE_HASH0;
    int r;

    begins++;
    if (gpuwin_app != id || !present_gpuwin(a, 0))
        return GLOS_E_NO_GPU;                   /* (the card for windowed GL the app's, DRAW_GPU's gpuwin 1; and the
                                                   screen of its windows' fronts' format) */
    if (!gpu_app_holds(a))
        return refuse(id, REFUSE_HOLDS);        /* (the engine the app's first: GPU_LOCK, or held in the share) */
    f = irq_save();
    k = pstate_shut(&ps) || users || wanted || gpu_kernel_waiting();    /* (2026-12-19: a kernel thread waiting for
                                                   the engine gets it at the app's next safe point, which an open present
                                                   never is: athlon64's glos shot behind TEXCUBE) */
    irq_restore(f);
    if (k) {
        /* (W2, athlon64 12-19: DOS-GL drains before every BEGIN and calls no END after a refused one, so a kernel
           thread waiting for a Radeon claimant's engine saw no END until its second ran out (ends=0, at=late), and
           then met TEXCUBE's busy ring: its turn ends here instead, its engine idle) */
        f = irq_save();
        if (card(1) == &radeon_present_card)
            gpu_app_begin_turn(a);
        /* (2027-01-01, the Desktop session on p4cuda's W3 run: each busy refusal's END asked the desk for a fill of the
           whole client from the front, read back by the CPU from uncached VRAM while it held the manager, so more
           waiters, more busy refusals; every API call of Notepad's beside TEXCUBE cost one. A busy refusal's END is
           now quiet as a desk refusal's: the screen keeps the frame before, the next BEGIN's AGAIN has it redrawn,
           and any damage meanwhile is composed from the named front as it is) */
        desk_refused_win = win, desk_refused_app = id;
        irq_restore(f);
        return refuse(id, REFUSE_BUSY);         /* (a present open, GLOS on the screen: no waiting with the engine the
                                                   app's; its END names the frame's block) */
    }
    if (!(m = desk_trylock())) {                /* (12-19: desk_trylock_desk's 20 ms wait slowed GLQuake's window to
                                                   15 ms a BEGIN on athlon64) */
        f = irq_save();
        desk_refused_win = win, desk_refused_app = id;
        if (card(1) == &radeon_present_card)    /* (as a busy refusal: drained before BEGIN, a waiting kernel thread
                                                   takes its engine here; runs 1-2's begins=0 were desk refusals) */
            gpu_app_begin_turn(a);
        irq_restore(f);
        return refuse(id, REFUSE_DESK);
    }
    if (desk_refused_app == id && desk_refused_win == win)
        desk_refused_win = desk_refused_app = 0;
    w = wm_find(m, win);
    if (!w || w->owner != (void *)a) {
        desk_unlock_quiet();
        return GLOS_E_HANDLE;
    }
    if (!surf_now(&s, 0)) {
        desk_unlock_quiet();
        return GLOS_E_NO_GPU;
    }
    wm_client(m, w, &c);
    memset(&v, 0, sizeof v);
    v.content.x = c.x, v.content.y = c.y, v.content.w = c.w, v.content.h = c.h;
    v.shown = (w->flags & WF_SHOWN) != 0;
    v.surf_offset = s.offset, v.surf_pitch = s.pitch, v.surf_w = s.w, v.surf_h = s.h;
    v.surf_format = s.fmt.bpp | (u32)s.fmt.rpos << 8 | (u32)s.fmt.gpos << 16 | (u32)s.fmt.gsize << 24;
    v.taken = s.c->taken();
    /* (the manager not yet on the screen as the display has it: a mode set's, until its next turn: OBSCURED) */
    if (v.shown && s.w == m->w && s.h == m->h && s.fmt.bpp == m->fmt.bpp && s.fmt.gsize == m->fmt.gsize
        && s.fmt.rpos == m->fmt.rpos) {
        struct pstate_rect scr = { 0, 0, s.w, s.h };
        u32 no = wm_over(m, w, over, OVER);
        n = pstate_rects(&ps.sc, &v.content, &scr, (const struct pstate_rect *)over, no, rects, RECTS, &h);
    }
    if (!(pw = record(m, win, id))) {
        desk_unlock_quiet();
        return GLOS_E_MEMORY;
    }
    drawn = w->drawn;
    q->gen = pstate_gen(pw, pstate_hash(&v, n, h));
    pw->w = c.w, pw->h = c.h, pw->bpp = s.fmt.bpp;
    flags = (pstate_again(pw, drawn) ? GLOS_PRESENT_AGAIN : 0u) | (pstate_same(pw, gen_in) ? GLOS_PRESENT_SAME : 0u)
          | (!n ? GLOS_PRESENT_OBSCURED : 0u);    /* (SAME: the app has this generation's rectangles, an opened
                                                   present's; a gen GLOS_E_ROOM or OBSCURED answered isn't one) */
    q->flags = flags;
    q->origin_x = c.x, q->origin_y = c.y;
    q->n_rects = n;
    surf_put(&s, &q->surf_format, &q->surf_offset, &q->surf_pitch, &q->surf_w, &q->surf_h);
    if (!n || (!(flags & GLOS_PRESENT_SAME) && (n > q->room || n > RECTS))) {
        r = put(ctx, q, 0, 0) != 0 ? GLOS_E_ARGUMENT : n ? GLOS_E_ROOM : 0;
        desk_unlock_quiet();                    /* (OBSCURED, or no room: nothing opened) */
        return r;
    }
    if (put(ctx, q, flags & GLOS_PRESENT_SAME ? 0 : rects, flags & GLOS_PRESENT_SAME ? 0 : n) != 0) {
        desk_unlock_quiet();
        return GLOS_E_ARGUMENT;
    }
    k = pointer_over(m, rects, n <= RECTS ? n : RECTS);
    f = irq_save();
    if (users || !gpu_app_engine(a) || pstate_begin(&ps, id, win, q->gen, drawn, timer_ticks()) != 0) {
        irq_restore(f);                         /* (none of it moves without a wait, and there was none: a check) */
        desk_unlock_quiet();
        return refuse(id, REFUSE_LATE);
    }
    holder = a;
    pstate_sent(pw);
    w->presents = 1;                            /* (never shown by the display itself: wm_scanout) */
    content = v.content;
    nvis = n;
    if (n <= VIS)
        memcpy(vis, rects, n * sizeof *rects);
    ptr_over = (u8)k;
    irq_restore(f);
    desk_unlock_quiet();
    return 0;
}

/* END with no present of the app's open (after OBSCURED, GLOS_E_ROOM or a refused BEGIN): gen BEGIN's answer, or
   0 when BEGIN failed outright. The front is named, in the format the window's fronts have, and composed by GLOS
   at its next turn; checked against the window's size now if the manager is free, else its size at its last
   BEGIN (or, with neither, once it is applied: deskapp_fronts). */
static int end_outside(struct app *a, u32 win, const struct glos_present_end *q, const struct present_card *c)
{
    u32 id = app_id(a), bpp;
    struct pstate_win *pw = pstate_win(&ps, win, id, 0);
    s32 ww = pw ? pw->w : 0, wh = pw ? pw->h : 0;
    struct surf s;
    struct wm *m;
    s.fmt.bpp = 0;
    if (q->gen && (!pw || q->gen != pw->gen))
        return GLOS_E_ARGUMENT;
    if (q->front_offset == 0xFFFFFFFFu)
        return 0;                               /* (nothing named) */
    if ((m = desk_trylock()) != 0) {
        struct wm_window *w = wm_find(m, win);
        if (!w || w->owner != (void *)a) {
            desk_unlock_quiet();
            return GLOS_E_HANDLE;
        }
        ww = w->store.w, wh = w->store.h;
        if (!pw)
            pw = record(m, win, id);
        desk_unlock_quiet();
    } else if (!pw) {
        pw = record(0, win, id);
    }
    if (!pw)
        return GLOS_E_MEMORY;
    if (!pw->fmt && !surf_now(&s, 1))
        return GLOS_E_NO_GPU;                   /* (no front yet, and no screen windowed GL knows: no format) */
    bpp = pstate_fmt(pw, pw->fmt ? pw->fmt : s.fmt.bpp);
    if ((q->front_offset & 63) || (q->front_pitch & 63) || !c || !c->block(id, q->front_offset, 1)
        || (ww && !front_fits(c, id, q->front_offset, q->front_pitch, ww, wh, bpp)))
        return GLOS_E_ARGUMENT;
    if (desk_refused_app == id && desk_refused_win == win) {
        /* (its BEGIN refused for the manager, or busy (2027-01-01), above: the front named but no fill asked for, PF_QUIET, the screen
           keeping the frame before until the next present. Not just no kick: off the Matrox the pointer is the desk
           thread's to draw, and over a presenting window each END's PF_POINTER gave the desk thread a turn, which
           filled the window by the CPU from a front a refused BEGIN's END had left: athlon64 474e33b5, 258 of
           20,000 presents, 11 of 971 at 32 bits) */
        front_note(win, id, q->front_offset, q->front_pitch, bpp, PF_SET | PF_QUIET);
        return 0;
    }
    front_note(win, id, q->front_offset, q->front_pitch, bpp, PF_SET);
    desk_kick();
    return 0;
}

int present_end(struct app *a, u32 win, const struct glos_present_end *q)
{
    const struct present_card *c = card(1);
    u32 f = irq_save(), id = app_id(a), i, how;
    struct pstate_win *pw;
    struct gfx_region dmg;
    struct gfx_rect d;
    int full = q->front_offset == 0xFFFFFFFFu, r;

    if (!pstate_holds(&ps, id)) {
        r = end_outside(a, win, q, c);
        if (c == &radeon_present_card)          /* (W2: after DOS-GL's fence either way, the engine idle) */
            gpu_app_end_turn(a);
        irq_restore(f);
        return r;
    }
    pw = pstate_win(&ps, win, id, 0);
    if (ps.state != PS_OPEN || ps.win != win || ps.gen != q->gen || !pw
        || (!full && !front_fits(c, id, q->front_offset, q->front_pitch, pw->w, pw->h, pw->bpp))) {
        irq_restore(f);
        return GLOS_E_ARGUMENT;                 /* (another generation, window or block: still open, the limit runs) */
    }
    pstate_end(&ps, id, win, q->gen);
    holder = 0;
    how = (full ? 0u : PF_SET | PF_QUIET) | (ptr_over ? PF_POINTER : 0u);
    if (how)
        front_note(win, id, q->front_offset, q->front_pitch, full ? 0 : pstate_fmt(pw, pw->bpp), how);
    /* What VNC's viewers are owed: the damage (the window's coordinates; w 0: all of it) on the screen, in the
       rectangles BEGIN gave. */
    d.x = content.x, d.y = content.y, d.w = content.w, d.h = content.h;
    if (q->w > 0 && q->h > 0) {
        struct gfx_rect part = { content.x + q->x, content.y + q->y, q->w, q->h };
        if (!gfx_rect_cut(&part, &d))
            part.w = part.h = 0;
        d = part;
    }
    gfx_region_set(&dmg, 0);
    for (i = 0; i < nvis && nvis <= VIS && d.w > 0; i++) {
        struct gfx_rect part = { vis[i].x, vis[i].y, vis[i].w, vis[i].h };
        if (gfx_rect_cut(&part, &d))
            gfx_region_add(&dmg, &part);
    }
    if (nvis > VIS && d.w > 0)
        gfx_region_set(&dmg, &d);
    thread_wake(&gate);
    if (c == &radeon_present_card)              /* (W2, DOS-GL 12-19: a Radeon claimant's turn ends in its END, the
                                                   engine idle after its fence, if anyone waits for it) */
        gpu_app_end_turn(a);
    irq_restore(f);
    if (dmg.n && vnc_viewers())
        vnc_damage(&dmg, display_fb());
    if (how & PF_POINTER)
        desk_kick();
    return 0;
}

void present_app_gone(struct app *a)
{
    u32 f = irq_save(), id = app_id(a);
    if (pstate_holds(&ps, id) && ps.state == PS_OPEN)
        abort_open(a, 0);
    while (pstate_holds(&ps, id)) {             /* (settled before its windows and its blocks go) */
        irq_restore(f);
        gpu_settle();
        f = irq_save();
        if (pstate_holds(&ps, id))
            thread_wait(&gate, timer_ticks() + 8);
    }
    forget(id);                                 /* (its windows go: drawn where they were) */
    irq_restore(f);
}
