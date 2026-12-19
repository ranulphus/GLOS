/* The desktop (kernel/include/desk.h; PRD §9.4; docs/graphics.md §3): the
 * window manager's core at work in the kernel.
 *
 * One manager, for the one screen. Its state is one thread's at a time
 * (desk_lock): the composer's own thread, an app's making or drawing in a
 * window, the agent's. The composer's thread is of the normal class, with
 * the system VM and the apps: drawing a whole screen takes a 486 tens of
 * milliseconds, and an urgent thread would keep the system VM from its
 * interrupts that long (the first desktop after a session did: vif-stuck).
 * It mostly waits, so it runs at once when woken, and the VM thread still
 * goes first. It wakes when something changed, and draws what is
 * out of date on the screen (wm_compose) when the screen is the desktop's;
 * while a session has it nothing is drawn, and the windows, which keep
 * their pixels, are all there again when it comes back (the display calls
 * the painter then, which says "everything").
 *
 * An app's window's pixels are whole pages of their own (mm_win_alloc), so
 * that they can be mapped into the app as well; the small things come from
 * the kernel's heap. The desktop's own windows (the task bar, its own
 * windows) keep their pixels in the card's memory while a drawing engine is
 * up and there is room (M7 step E), where the engine copies them to the
 * screen; before the screen changes hands (a session, another mode) they
 * are moved into the system's memory, and back when the engine is up again.
 * Apps' windows stay in the system's memory: a session takes the card's
 * memory whole, and an app may be drawing in its window meanwhile.
 *
 * The task bar shows the time from the RTC, to the minute, and a note while
 * someone is connected over ssh (PRD D35): there, and never drawn over a
 * program's own picture. */
#include <string.h>

#include "clock.h"
#include "deskint.h"
#include "display.h"
#include "glos/region.h"
#include "gpu.h"
#include "idle.h"
#include "saver.h"
#include "io.h"
#include "kcfg.h"
#include "kprintf.h"
#include "app.h"
#include "mgadisp.h"
#include "mm.h"
#include "present.h"
#include "sched.h"
#include "theme.h"
#include "timer.h"
#include "vnc.h"
#include "cpurate.h"

void wm_demo(struct wm *m);

static struct wm desk;
static struct waitq lockq = WAITQ("desktop"), wakeq = WAITQ("desktop");
static struct thread *owner;                    /* who has the manager */
static struct thread *desk_t;                   /* the desktop's thread (desk_thread) */
static volatile u8 changed, repaint;
static u8 demo;                                 /* the demonstration's windows are up: its clock stands */
static char note[16];
static volatile u32 frames;                     /* composes that drew something */
static u32 cursor_gen;                          /* the pointer's shape the card's cursor has (wm's cursor_gen) */
static s32 cursor_hx, cursor_hy;                /* ... and its hot spot */

/* The pointer's shape now into the card's cursor. */
static void cursor_image(struct wm *m)
{
    u8 and_mask[512], xor_mask[512];
    wm_pointer_masks(m, and_mask, xor_mask, &cursor_hx, &cursor_hy);
    display_cursor_image(and_mask, xor_mask);
    cursor_gen = m->cursor_gen;
}

u32 desk_frames(void) { return frames; }

/* A full-screen window that is all there is to see, in pixels of an app's own in the card's memory, is shown by
   pointing the display at them, not by copying them to the screen (docs/v1/fullscreen-apps.md, F1). While it is
   so nothing is composed: what lies under it is drawn when it is seen again. VNC's viewers are shown the
   composed screen, so with one there the window is copied as any other. */
static u32 scan_id;                             /* the window shown so, by its id; 0: none */
static u8 scan_left;                            /* it has just stopped being so: the screen composed whole, then
                                                   the display on it again */
static u32 scan_no;                             /* the last window that could have been, but for its pixels (the log's) */

/* The card is changing into or out of a mode of a window's own: nothing is drawn, and what was shown stays
   until the change is done. Once it is out of one, the screen is composed whole. */
static int scan_wait(struct wm *m)
{
    if (scan_id) {
        kprintf("GLOS-DESK scanout off win=%u why=mode\n", scan_id);
        scan_id = 0;
    }
    scan_left = 1;
    wm_damage_all(m);
    return 1;
}

static int scan_turn(struct wm *m, const struct gfx_surface *fb, int viewers)
{
    struct wm_window *w = viewers ? 0 : wm_scanout(m);
    int own = w && (w->ext.w != fb->w || w->ext.h != fb->h), r;
    /* A size of its own (WF_OWNMODE; F3): the card in a mode of that size first, by the system VM's thread, which
       tells this one when it is done; until then the window is composed in the middle of the screen. Out of
       such a mode the same way, before anything is drawn on the screen again: 1 (nothing composed) while the
       card is in one or changing. */
    if (own) {
        struct gfx_rect c;
        wm_client(m, w, &c);
        r = display_app_mode((u32)w->ext.w, (u32)w->ext.h, c.x, c.y, desk_kick, w->owner);
        if (r == 0)
            return scan_wait(m);                /* (asked for) */
        if (r < 0)
            w = 0, own = 0;                     /* (no such mode: composed in the middle, for good) */
    }
    if (!own && (display_app_mode(0, 0, 0, 0, desk_kick, 0) == 0 || display_app_busy()))
        return scan_wait(m);                    /* (the desktop's mode is on its way back) */
    if (w && (own || w->ext.pitch == fb->pitch) && display_scanout(&w->ext)) {
        if (scan_id != w->id) {
            scan_id = w->id;
            scan_left = 0;
            kprintf("GLOS-DESK scanout on win=%u\n", w->id);
        }
        gfx_region_set(&m->dirty, 0);
        return 1;
    }
    /* (The mode is there, but its rows are not the block's length: never again for this size; the desktop's mode
       back first.) */
    if (own) {
        display_app_refuse();
        return scan_wait(m);
    }
    if (scan_id) {
        kprintf("GLOS-DESK scanout off win=%u why=%s\n", scan_id, viewers ? "viewer" : !w ? "window" : "pixels");
        scan_id = 0;
        scan_left = 1;
        wm_damage_all(m);
    } else if (w && w->id != scan_no) {         /* (said once a window: why such a window is copied all the same) */
        scan_no = w->id;
        kprintf("GLOS-DESK scanout no win=%u pitch=%u screen=%u\n", w->id, w->ext.pitch, fb->pitch);
    }
    return 0;
}

/* The window shown so has other pixels to show (an app's swap: desk_win_vram, in the app's own call, under the
   desktop's lock): the display goes to them now, before the app draws into those it showed. If it cannot (they
   are not of the screen's row length any more), the display is the screen's again at once, composed as soon as
   the desktop's thread has its turn. 1 if the display is on the window's new pixels. */
int desk_scan_swap(struct wm *m, struct wm_window *w)
{
    (void)m;
    if (!scan_id || scan_id != w->id)
        return 0;
    if (w->has_ext && display_scanout(&w->ext)) {
        frames++;
        return 1;
    }
    display_scanout(0);                         /* (the next turn sees no such window, and composes) */
    desk_kick();
    return 0;
}

static void *d_alloc(u32 bytes, int kind)
{
    void *p;
    if (kind == WM_MEM_SMALL)
        return kmalloc(bytes);
    if (kind == WM_MEM_DESK && (p = display_vram_alloc(bytes)) != 0)
        return p;
    return mm_win_alloc(bytes);
}

static void d_free(void *p, u32 bytes, int kind)
{
    if (kind == WM_MEM_SMALL)
        kfree(p);
    else if (display_vram_free(p))
        ;
    else if (kind != WM_MEM_APP || !deskapp_keep(p))    /* (an app that has them mapped lets go first) */
        mm_win_free(p, bytes);
}

/* (W1b) A window whose outside pixels are the engine's owner's (present.c's claim: present_engine_lent, the Matrox's
   or W2's Radeon's): it presents them itself, so the desktop doesn't read them back from the card's memory. */
static int d_ext_own(const struct wm_window *w)
{
    u32 lent = present_engine_lent();
    return lent && w->owner && app_id((const struct app *)w->owner) == lent;
}

static const struct wm_host host = { d_alloc, d_free, display_vram_dev, d_ext_own };

/* The display is about to change hands or modes: the desktop's windows'
   pixels out of the card's memory (on the display's thread). */
static void evict(void)
{
    struct wm *m = desk_lock();
    struct wm_window *w;
    u32 n = 0, failed = 0;
    for (w = m->bottom; w; w = w->above)
        if (w->store.dev)
            wm_store_again(m, w, WM_MEM_RAM) == 0 ? n++ : failed++;
    if (n || failed)
        kprintf("GLOS-DESK vram-out windows=%u failed=%u\n", n, failed);
    desk_unlock();
}

/* The engine is up: the desktop's windows' pixels into the card's memory,
   while there is room. */
static void place(struct wm *m)
{
    struct wm_window *w;
    u32 n = 0;
    for (w = m->bottom; w; w = w->above)
        if (!w->owner && !w->store.dev && wm_store_again(m, w, WM_MEM_DESK) == 0 && w->store.dev)
            n++;
    if (n)
        kprintf("GLOS-DESK vram-in windows=%u\n", n);
}

/* The desktop has the screen and is not done with it: a thread is in the manager (composing, or drawing in a
   window), or something is damaged and not yet composed. For glos shot (another thread, no lock taken: a look). */
int desk_drawing(void)
{
    return display_fb() && ((owner && owner != current) || desk.dirty.n != 0);
}

/* (N6g.5 part two, the owner's choice of 2026-12-08: a DOS program started from a full-screen app is full-screen
   too) The app's window is the focus, and full-screen. A look, with no lock taken (as desk_drawing's). */
int desk_app_full(const struct app *a)
{
    u32 f = irq_save();
    const struct wm_window *w = desk.focus;
    int r = a && display_fb() && w && w->owner == (const void *)a && (w->flags & WF_FULL);
    irq_restore(f);
    return r;
}

/* The manager, the caller's. An app's present open (API 2.28, kernel/wm/present.c) is waited out first, without
   the lock, as everything that draws or moves windows must; a holder taking it again passes (no present began
   while it held it). Then what an END left for the desktop (a window's new pixels) is applied. */
/* (2026-12-19, athlon64's W2 runs: sshd's glos desk asleep on lockq while TEXCUBE presented at 1,070 fps) The lock
   is taken in turn (tickets, served in order): a woken waiter that wasn't scheduled until the presenting app's next
   desk_trylock (BEGIN's), or the composer's next desk_lock (kicked by every END outside a present), lost the race
   each time and slept again, for good. desk_trylock takes it only while nobody waits: BEGIN is refused and END goes
   outside the lock meanwhile. (thread_wake wakes every waiter; each looks whether its turn has come) */
static volatile u32 tickets, serving;

struct wm *desk_lock(void)
{
    u32 f = irq_save();
    int want = 0, queued = 0;
    u32 my = 0;
    if (owner != current)
        for (;;) {
            if (!queued)
                my = tickets++, queued = 1;
            while ((owner && owner != current) || serving != my)
                thread_block(&lockq);
            if (!present_shut())
                break;
            if (!want)                          /* (BEGIN refused until this holds the lock: presents back to back
                                                   kept it at the gate for good, athlon64 2026-12-19) */
                present_want(1), want = 1;
            irq_restore(f);
            screen_wait();
            f = irq_save();
        }
    owner = current;
    if (want)
        present_want(0);
    if (queued)
        serving++;                              /* (the next ticket's turn at the next unlock) */
    irq_restore(f);
    deskapp_fronts(&desk);
    return &desk;
}

/* (2.28) For an app's BEGIN and END, which never wait: the manager if nobody has it, else NULL. */
struct wm *desk_trylock(void)
{
    u32 f = irq_save();
    int got = !owner && serving == tickets;    /* (one waits for it: its turn first) */
    if (got)
        owner = current;
    irq_restore(f);
    if (!got)
        return 0;
    deskapp_fronts(&desk);
    return &desk;
}

/* (W2, athlon64 2026-12-19: a 32-bit window's BEGIN refused nearly every frame) For a present's BEGIN where the desktop
   is the CPU's while the claim lasts (the Radeon's: its desk thread wants no engine): the manager, waited for up to
   `ticks` while the desk thread has it (its turn, a window filled from a front: at 32 bits longer than a frame, so
   each BEGIN found it busy with the fill the refused one before had asked for); anyone else's, a kernel thread
   waiting for the engine (the app has it), or the time up: 0, as desk_trylock. */
struct wm *desk_trylock_desk(u32 ticks)
{
    u32 until = timer_ticks() + ticks;
    struct wm *m;
    for (;;) {
        u32 f;
        int go;
        if ((m = desk_trylock()) != 0)
            return m;
        f = irq_save();
        go = desk_t && owner == desk_t && !gpu_kernel_waiting() && (s32)(until - timer_ticks()) > 0;
        if (go)
            thread_wait(&lockq, until);
        irq_restore(f);
        if (!go)
            return 0;
    }
}

void desk_unlock_quiet(void)
{
    u32 f = irq_save();
    owner = 0;
    thread_wake(&lockq);
    irq_restore(f);
}

void desk_unlock(void)
{
    u32 f;
    deskin_focus(&desk);
    f = irq_save();
    owner = 0;
    thread_wake(&lockq);
    changed = 1;
    thread_wake(&wakeq);
    irq_restore(f);
}

void desk_kick(void)
{
    u32 f = irq_save();
    changed = 1;
    thread_wake(&wakeq);
    irq_restore(f);
}

/* The display has (again) set the desktop's mode: everything is to be drawn. */
static void painter(struct gfx_surface *fb)
{
    (void)fb;
    repaint = 1;
    desk_kick();
}

static u32 bcd(u8 v) { return (v >> 4) * 10u + (v & 15); }

/* The task bar's clock (as the region writes a time: [region] clock) and note, when either has changed. */
static void bar_text(struct wm *m)
{
    char t[sizeof m->clock];
    u32 f = irq_save(), h = bcd(rtc_read(4) & 0x7F), min = bcd(rtc_read(2));
    irq_restore(f);
    region_time(kcfg_region(), t, sizeof t, (int)h, (int)min, -1);
    /* (a remote session's note is an icon in the tray since phase D: desktray.c) */
    if (!demo && strcmp(t, m->clock))
        wm_bar_text(m, t, "");
}

/* ---- the theme ([desktop] theme; kernel/wm/theme.c) */

static const struct theme *theme_now = &themes[0], *theme_shown;  /* (Classic until [desktop] theme says:
                                                   THEME_DEFAULT, theme_test's; shown: what is drawn, none at first) */
static u32 desk_shown = THEME_DESK_THEME;       /* the [desktop] colour the frames were last drawn with */

const struct theme *desk_theme(void) { return theme_now; }

/* From anywhere: the theme of that name from now on (the desktop's thread draws it). 0, or -1: no such theme. */
void desk_bar_place(int top, int hide)
{
    struct wm *m = desk_lock();
    struct wm_window *w;
    struct gfx_rect work;
    wm_bar_place(m, top, hide);
    wm_work(m, &work);
    for (w = m->bottom; w; w = w->above)        /* the shell's desktop is the work area: there, and its size */
        if (w->flags & WF_DESKTOP) {
            wm_move(m, w, work.x, work.y);
            deskapp_resize(m, w, work.w, work.h);
        }
    deskapp_screen(m);                          /* (windows placed in the work area have new sizes: told) */
    desk_unlock();
    desk_kick();
}

void desk_bar_group(int how)
{
    wm_bar_group(desk_lock(), how);
    desk_unlock();
    desk_kick();
}

void desk_colour_set(u32 rgb)
{
    theme_desk = rgb;
    desk_kick();
}

/* (2026-12-12, the theme overhaul) [desktop] effects: 0 auto, 1 on, 2 off. Auto: on with a screen of 16 or 32 bits
   and a CPU rating (cpurate.c, CPURATE's: the owner's Ryzen 9 100, a P4 3.06 10) of FX_RATING or more; not rated
   (no CPURATE.EXE, or a 486's 0, which cpurate.c takes for none), off. On by hand for anyone who likes them on a
   slower PC. Only a theme with corners or a shadow has any.
   FX_RATING from bench A's sample (2026-12-13, glos desk bench: a Pentium II 300 with a G400, CPURATE 1, four
   windows, the whole screen drawn): effects off/on 0.73/4.3 ms a frame at 640x480x16, 1.22/5.0 at 640x480x32,
   1.22/4.9 at 1024x768x16, 2.29/6.2 at 1024x768x32. They cost a fixed ~4 ms of the CPU's, far inside a 60 Hz
   frame (16.7) on the slowest PC that rates at all; 3 (a fast Pentium III's, the first guess) left them off up
   to a fast Pentium 4. */
#define FX_RATING 1
static int fx_mode, fx_shown;

int desk_effects(void) { return fx_shown; }

void desk_effects_set(int mode)
{
    fx_mode = mode >= 0 && mode <= 2 ? mode : 0;
    desk_kick();
}

static int fx_now(const struct wm *m)
{
    if (!m->look.style.corner && !m->look.style.shadow)
        return 0;
    if (fx_mode == 1)
        return 1;
    if (fx_mode != 0 || m->fmt.bpp < 16)
        return 0;
    {
        struct cpu_rating c;
        cpurate_get(&c);
        return c.rating >= FX_RATING;
    }
}

int desk_theme_set(const char *name)
{
    const struct theme *t = theme_find(name);
    if (!t)
        return -1;
    theme_now = t;
    desk_kick();
    return 0;
}

static void theme_show(struct wm *m, const struct theme *t)
{
    struct theme_look c;
    theme_look(t, &c);
    wm_theme(m, &c);                            /* (its colours, style, typeface and frame sizes: wm.c) */
}

static void desk_thread(void *arg)
{
    struct gfx_surface *fb;
    struct wm *m;
    u32 f;
    int dirty, vnc;
    static struct gfx_region drawn;             /* (the desktop's thread's alone) */
    static u8 saved;                            /* the saver's black screen is drawn */
    static u32 wake_at;                         /* the tick the next turn must come by (0: the usual five seconds) */
    (void)arg;
    desk_t = current;
    for (;;) {
        f = irq_save();
        if (!changed) {                         /* (the clock, at the latest; sooner for a notification's time) */
            u32 at = timer_ticks() + 5 * 1024;
            if (wake_at && (s32)(wake_at - at) < 0)
                at = (s32)(wake_at - timer_ticks()) > 0 ? wake_at : timer_ticks() + 1;
            thread_wait(&wakeq, at);
        }
        changed = 0;
        irq_restore(f);
        clock_second();                         /* (summer time's changes, without a network: M10) */
        m = desk_lock();
        deskapp_hung(m);
        deskin_turn(m);
        deskapp_embeds(m);
        fb = display_fb();
        if (!fb && scan_id)                     /* (the screen is a session's: the display is its program's, and the
                                                   desktop's own again when it comes back) */
            scan_id = scan_left = 0;
        if (theme_shown != theme_now || desk_shown != theme_desk) {     /* a new theme or desktop colour: the
                                                                           frames, the bar and the desktop again */
            if (desk_shown != theme_desk && theme_shown == theme_now)
                kprintf("GLOS-DESK colour=%06x%s\n", theme_desk_of(theme_now) & 0xFFFFFF,
                        theme_desk == THEME_DESK_THEME ? " (the theme's)" : "");
            else
                kprintf("GLOS-DESK theme=%s\n", theme_now->name);
            theme_shown = theme_now;
            desk_shown = theme_desk;
            theme_show(m, theme_now);
            wm_bar_again(m);
            repaint = 1;
        }
        if (m->look.effects != fx_now(m)) {     /* (effects on or off: the setting, a new screen's depth, a theme) */
            m->look.effects = fx_shown = fx_now(m);
            kprintf("GLOS-DESK effects=%s\n", m->look.effects ? "on" : "off");
            wm_damage_all(m);
            repaint = 1;
        }
        /* The saver (kernel/wm/idle.c): a black screen in place of the windows, which are as they were under it;
           or a program's full-screen window (saver.c, phase D), over windows that go on being composed. */
        if (idle_turn(fb != 0, m->focus && (m->focus->flags & WF_FULL))) {
            int program = saver_turn(m);
            if (!saved) {                       /* (either way the pointer is away) */
                display_cursor(0, 0, 0);
                wm_hw_pointer(m, 1);
            }
            if (program) {
                saved = 2;
            } else if (saved != 1) {
                saved = 1;
                if (scan_id) {                  /* (the black screen is the screen's own pixels) */
                    scan_id = scan_left = 0;
                    display_scanout(0);
                }
                gfx_fill(fb, 0, 0, fb->w, fb->h, 0x000000);
                display_present(0);
                display_sync();
                if (vnc_viewers()) {
                    drawn.n = 1;
                    drawn.r[0].x = drawn.r[0].y = 0, drawn.r[0].w = fb->w, drawn.r[0].h = fb->h;
                    vnc_damage(&drawn, fb);
                }
            }
            if (!program)
                fb = 0;                         /* (nothing is composed under the blank one) */
        } else if (saved) {
            saved = 0;
            saver_end();                        /* (its program, if it had one, is ended) */
            repaint = 1;
        }
        if (!fb)
            wake_at = deskshell_turn(m, 0);     /* (notifications' time stands still while nothing is composed) */
        if (cursor_gen != m->cursor_gen)
            cursor_image(m);
        if (!saved)
            wm_hw_pointer(m, fb && display_cursor(m->pointer, m->px - cursor_hx, m->py - cursor_hy));  /* (M7 step F) */
        if (fb) {
            int fmt = fb->fmt.bpp != m->fmt.bpp || fb->fmt.gsize != m->fmt.gsize || fb->fmt.rpos != m->fmt.rpos;
            if (repaint || fmt || fb->w != m->w || fb->h != m->h) {
                repaint = 0;
                if (fmt || fb->w != m->w || fb->h != m->h)
                    wm_screen(m, fb->w, fb->h, &fb->fmt);
                if (fmt)
                    deskapp_screen(m);          /* (every window has new pixels: the apps are told) */
                place(m);
                wm_damage_all(m);
            }
            bar_text(m);
            wake_at = deskshell_turn(m, 1);     /* the tray's tooltip, the notification shown (deskshell.c) */
            dirty = m->dirty.n != 0;
            drawn = m->dirty;                   /* (what is drawn: VNC's viewers' and, doubled, a quarter mode's (M6)) */
            vnc = vnc_viewers() != 0;
            if (scan_turn(m, fb, vnc)) {        /* (a full-screen window's own pixels are on the display) */
                dirty = 0;
            } else {
                if (scan_left && vnc) {         /* (the viewers are owed the whole screen) */
                    drawn.n = 1;
                    drawn.r[0].x = drawn.r[0].y = 0, drawn.r[0].w = fb->w, drawn.r[0].h = fb->h;
                }
                wm_compose(m, fb);
                display_present(&drawn);        /* (M6: a quarter drawn doubled: what changed, to the screen) */
                if (scan_left) {                /* the screen is whole again: the display back on it */
                    scan_left = 0;
                    display_sync();
                    display_scanout(0);
                }
            }
            /* What changed, once it is drawn (M10): VNC's viewers are owed it, and glos rec counts a frame. After the
               compose, so that a viewer's update or a capture read while it was being drawn is made again. */
            if (vnc)
                vnc_damage(&drawn, fb);
            if (dirty)
                frames++;
        }
        deskin_focus(m);
        f = irq_save();                         /* (not desk_unlock(): that would wake this thread again) */
        owner = 0;
        thread_wake(&lockq);
        irq_restore(f);
        desktray_keep();                        /* (the volume, kept in GLOS.CFG: without the manager's lock) */
    }
}

const char *desk_note_text(void) { return note; }

void desk_note(const char *text)
{
    u32 i;
    for (i = 0; text[i] && i < sizeof note - 1; i++)
        note[i] = text[i];
    note[i] = 0;
    desk_kick();
}

/* (2026-12-13) glos desk bench [N]: the whole desktop drawn N times with effects off, then N times on (the theme's
   corners and shadows, whatever the setting), as the composer draws it (into the screen, then presented); the time
   of a frame of each, by the tick (976 us: N frames together; no TSC needed, the 486 has none). The evidence for
   [desktop] effects = auto's threshold (FX_RATING). Refused while the screen isn't the desktop's (a full-screen
   program on the card, a mode of its own, a session's). The effects as they were after it. */
int desk_bench(int n, struct desk_bench *b)
{
    struct gfx_surface *fb;
    struct wm *m;
    struct gfx_region whole;
    struct cpu_rating c;
    int pass, i, keep;
    if (n < 1 || n > 1000)
        return -1;
    m = desk_lock();
    fb = display_fb();
    if (!fb || display_app_busy() || wm_scanout(m) || scan_left) {
        desk_unlock();
        return -2;
    }
    keep = m->look.effects;
    whole.n = 1;
    whole.r[0].x = whole.r[0].y = 0, whole.r[0].w = fb->w, whole.r[0].h = fb->h;
    for (pass = 0; pass < 2; pass++) {
        u32 t;
        m->look.effects = pass;
        wm_damage_all(m);                       /* (a first frame not counted: the caches warm) */
        wm_compose(m, fb);
        t = timer_ticks();
        for (i = 0; i < n; i++) {
            wm_damage_all(m);
            wm_compose(m, fb);
            display_present(&whole);
        }
        t = timer_ticks() - t;
        b->us[pass] = t * 15625u / 16u / (u32)n;    /* (ticks of 1/1024 s in us: in 32 bits up to 4 minutes) */
    }
    m->look.effects = keep;
    wm_damage_all(m);
    cpurate_get(&c);
    b->w = fb->w, b->h = fb->h, b->bpp = (int)m->fmt.bpp, b->frames = n;
    b->rating = (int)c.rating, b->effects = keep, b->mode = fx_mode;
    desk_unlock();
    return 0;
}

int desk_demo(int on)
{
    struct wm *m = desk_lock();
    struct wm_window *w, *next;
    int r = 0;
    for (w = m->bottom; w; w = next) {          /* the demonstration's windows are the kernel's own, with a frame */
        next = w->above;
        if (!w->owner && (w->flags & WF_FRAME))
            wm_destroy(m, w);
    }
    demo = 0;
    wm_pointer(m, m->w / 2, m->h / 2, 0);
    if (on) {
        u32 before = m->count;
        wm_demo(m);
        demo = 1;
        r = m->count >= before + 3 ? 0 : -1;
    } else {
        wm_bar(m, 1);
        wm_bar_text(m, "", "");                 /* (the composer's thread puts the time back) */
    }
    desk_unlock();
    return r;
}

u32 desk_stat(char *buf, u32 max)
{
    struct wm *m = desk_lock();
    const struct wm_window *w;
    u32 n, vram = 0, bytes = 0;
    for (w = m->top; w; w = w->below)
        if (w->store.dev)                       /* (pixels in the card's memory) */
            vram++, bytes += w->store.pitch * (u32)w->store.h;
    n = (u32)ksnprintf(buf, max, "desk %dx%dx%u windows=%u focus=%u pointer=%d,%d%s vram=%u/%uK frame=%d,%d\n", m->w, m->h,
                       m->fmt.bpp, m->count, m->focus ? m->focus->id : 0, m->px, m->py, m->pointer ? "" : " hidden", vram,
                       bytes >> 10, m->look.border, m->look.title_h);   /* (frame: the theme's border and title bar,
                                                   2026-12-12: where a framed window's client area is) */
    for (w = m->top; w && n < max; w = w->below)
        n += (u32)ksnprintf(buf + n, max - n, "window %u %s%s at %d,%d %dx%d \"%s\"\n", w->id,
                            w->flags & WF_SHOWN ? "shown" : "hidden", w == m->bar ? " bar" : w->flags & WF_POPUP ? " popup"
                            : w->flags & WF_DESKTOP ? " desktop"
                            : !(w->flags & WF_FRAME) ? " bare" : w->flags & WF_HUNG ? " hung" : w->flags & WF_FULL ? " full"
                            : w->owner ? " app" : "", w->frame.x,
                            w->frame.y, w->store.w, w->store.h, w->title);
    for (w = m->top; w && n < max; w = w->below) {   /* (2026-12-14) each framed window's own frame, a line of its
                                                   own (the window lines end with their titles): a tool window's
                                                   slim one, a fixed one's thinner border */
        struct gfx_rect c;
        if (!(w->flags & WF_FRAME) || (w->flags & WF_FULL))
            continue;
        wm_client(m, w, &c);
        n += (u32)ksnprintf(buf + n, max - n, "frame %u %d,%d\n", w->id, c.x - w->frame.x,
                            c.y - w->frame.y - (c.x - w->frame.x) * 2);
    }
    if (n < max)
        n += deskshell_list(m, buf + n, max - n);       /* (and the tray's icons: phase D) */
    desk_unlock();
    return n < max ? n : max;
}

void desk_init(void)
{
    wm_init(&desk, &host, 640, 480, &gfx_fmt8); /* (the screen's own size and format when there is one) */
    wm_bar(&desk, 1);
    deskin_init();
    cursor_image(&desk);
    display_painter(painter);
    display_evicter(evict);
    thread_create("desk", PRIO_NORMAL, desk_thread, NULL);
}

/* For GLOS_FN_STAT (M9): the windows an app has (owner NULL: every window); (2.33, NULLs: not asked) how many of
   them say it isn't answering, and the apps' windows' pixels in KB. */
u32 desk_windows(const void *owner, u32 *hung, u32 *kb)
{
    struct wm *m = desk_lock();
    const struct wm_window *w;
    u32 n = 0, h = 0, bytes = 0;
    for (w = m->top; w; w = w->below)
        if (!owner || w->owner == owner) {
            n++;
            h += (w->flags & WF_HUNG) != 0;
            if (w->owner && w->mem)
                bytes += w->store.pitch * (u32)w->store.h;
        }
    desk_unlock();
    if (hung)
        *hung = h;
    if (kb)
        *kb = bytes / 1024;
    return n;
}
