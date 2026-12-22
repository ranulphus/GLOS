/* The GPU lock (PRD D6, D24, §9.6; docs/milestones-m8.md step B): whose
 * the Matrox card's drawing engine is.
 *
 * The owner is a kernel thread (the desktop's composer, the test card, glos
 * shot: kernel/gfx/mga.c takes it for each use) or an app with its own copy
 * of MGA-Glide's HAL (DOS-GL). The HAL keeps what it believes of the
 * registers in variables of its own, FIFO space included, so a copy may be
 * stopped only where it can be told: an app's turn ends when someone else
 * wants the engine and the app is at a safe point (in a GLOS API call, or
 * waiting for the system VM in a DOS or BIOS call: never inside the HAL's
 * own work), or quiet (it says so in the shared page: long work without the
 * engine, between frames), or when it is ended. The app learns of it from the page GLOS shares
 * with it (glos_gpu_share: held, lost) before its next piece of work, and
 * resynchronises (engine_resync).
 *
 * The registers are mapped into an app only while it has the lock. Its
 * first touch without it faults, and the fault takes the lock for it (the
 * same wait as GLOS_FN_GPU_LOCK's), so a program that never asks is kept
 * out of everyone else's turn too; it just doesn't know when it lost one.
 *
 * Between two owners the engine is drained: a second at most, after which
 * the HAL resets it, and the owner that left it hung (an app) is ended. The
 * kernel's HAL resynchronises when it gets the engine back from an app.
 *
 * The watchdog: a thread that has waited for the engine longer than the
 * limit ([display] gpu_watchdog, 500 ms by default) while an app holds it
 * outside a safe point ends that app and resets the engine.
 *
 * An app's present (API 2.28, kernel/wm/present.c) is no safe point: from
 * its BEGIN to its END the engine stays the app's whatever calls it makes
 * (DOS's), and a waiter keeps to the present's limit (100 ms) rather than
 * the watchdog's. A present ended other than by END (the limit, the app's
 * end) takes the engine from the app and owes a reset, which the next
 * owner's handover (or gpu_settle) does before anyone draws.
 *
 * The hardware cursor and the display start are not the engine's: their
 * registers are the RAMDAC's and the CRTC's, written directly, so they move
 * whoever has the engine (mga.c). */
#include <string.h>

#include "kapi.h"
#include "../app/appint.h"
#include "gpu.h"
#include "glos/api.h"
#include "io.h"
#include "arch.h"
#include "kprintf.h"
#include "gpucard.h"
#include "mgadisp.h"
#include "mm.h"
#include "present.h"
#include "sched.h"
#include "timer.h"
#include "vm.h"

#define KERNEL ((const void *)1)                /* (g.prev: the kernel's HAL had it last) */
#define C      gpu_card()                       /* (W2) the card's part (gpucard.h): the Matrox's, or a Radeon's */

static struct {
    struct thread *kt;                          /* a kernel thread has it (depth times) ... */
    u32 depth;
    struct app *app;                            /* ... or an app */
    const void *prev;                           /* whose it was last: KERNEL, an app, or 0 (unknown) */
    u8 reset;                                   /* the watchdog ended an app: reset before the next use */
    struct waitq q;
    u32 waiting;
    volatile u32 kwaiting;                      /* (2026-12-19) kernel threads among them: BEGIN refused meanwhile */
    u32 took_at;                                /* (W2) how a Radeon claimant's last turn ended: TOOK_END, TOOK_LATE */
    u32 ends, last_end;                         /* (W2) a Radeon claimant's ENDs, and its last one's tick */
    u32 limit;                                  /* the watchdog's, in ticks; 0: none */
    u32 turns, faults, watchdogs, hangs;
    u32 since;                                  /* (2.38) the tick the holder's turn began */
    u32 held;                                   /* (2.38) every turn's ticks once it ended, all told (wrapping) */
    struct app *open[16];                       /* the apps that asked for the card (GLOS_FN_GPU) */
} g;

/* (W2) The desktop's card's part: the Matrox's until W2's Radeon (G5). */
const struct gpu_card *gpu_card(void) { return radeon_gpu_desk() ? &radeon_gpu_card : &mga_gpu_card; }

void gpu_watchdog(u32 watchdog_ms)
{
    g.limit = watchdog_ms ? watchdog_ms + (watchdog_ms * 24 + 999) / 1000 : 0;
    kprintf("GLOS-GPU watchdog-limit ms=%u\n", watchdog_ms);
}

void gpu_init(u32 watchdog_ms)
{
    g.limit = watchdog_ms ? watchdog_ms + (watchdog_ms * 24 + 999) / 1000 : 0;
}

/* ---- an app's registers in its address space */

static void map_regs(struct app *a)             /* its own thread, its space */
{
    u32 i;
    const struct gpu_card_info *c = C->info();
    for (i = 0; c && i < a->gpu.regs_bytes; i += 4096)
        mm_map(a->gpu.regs + i, c->regs_phys + i, MM_W | MM_U | MM_UC | MM_MAPPED);
}

static void unmap_regs(struct app *a)           /* from anywhere */
{
    u32 i;
    if (!a->ctx || !a->gpu.regs)
        return;
    for (i = 0; i < a->gpu.regs_bytes; i += 4096)
        mm_space_set(a->ctx->cr3, a->gpu.regs + i, 0);
}

/* The app's turn ends (interrupts off). */
static void revoke(struct app *a)
{
    unmap_regs(a);
    a->gpu.share->held = 0;
    a->gpu.share->want = 0;
    g.held += timer_ticks() - g.since;
    g.app = 0;
    thread_wake(&g.q);
}

#define TOOK_END 1                              /* (in its PRESENT_END: gpu_app_end_turn) */
#define TOOK_LATE 2                             /* (the second's fallback: anywhere in its frame) */
#define TOOK_BEGIN 3                            /* (its BEGIN refused while a kernel thread waits: gpu_app_begin_turn) */
#define TOOK_VM 4                               /* (waiting for the system VM's thread, the very thread that waits) */
#define TOOK_SAFE 5                             /* (at its GLOS or DOS call, a safe point: gpu_safe_begin) */

/* (W2, athlon64 12-19: step 7 stuck again on fe9bf561) A free engine isn't an app's while a kernel thread waits for it,
   on a Radeon: its END ended its turn for that thread, but the app's RG_GPU_ENTER right after END found the engine
   free before the woken thread ran and took it back, every frame, until the second's fallback took it mid-frame. */
static int app_may_have(const struct app *me)
{
    return !me || !g.kwaiting || gpu_card() != &radeon_gpu_card;
}

static int safe(const struct app *a)
{
    return ((a->gpu.safe || a->gpu.share->quiet) && !a->gpu.granting && !present_holds(a)) || a->kill;
}

/* (W2, DOS-GL 12-19) An app's turn may end now. A Radeon claimant's ends only in its PRESENT_END (gpu_app_end_turn:
   DOS-GL's fence comes before every END, so its ring is empty and the engine idle there; quiet isn't, it stays set
   through most of a frame), forced or not, for up to a second: stopping a live ring left the RV530's GA stuck past
   every reset (athlon64, a full-screen program over a GLQuake window). After the second, as before: drain and settle,
   the fallback for an app that never calls END (hung, or a long load). */
static int ready_for_take(const struct app *a, int force, u32 waited)
{
    if (a->kill)
        return 1;
    if (gpu_card() == &radeon_gpu_card && radeon_gpu_end_only())
        return 0;                               /* (W5: a SiS claimant's BEGIN or END ends its turn, or its kill) */
    /* (12-19: athlon64's GLQuake under a full-screen program's session start: its BIOS and DOS calls wait for the
       system VM's thread, which is the one waiting here, inside the session's start: no END could come for the
       second. Frozen inside that call, it has given its engine all it committed, whole packets and uploads
       (DOS-GL's w2fix3): taken now, as safe as the second's fallback and a second sooner.) */
    if (gpu_card() == &radeon_gpu_card && current == vm.thread && app_vm_waiting(a)) {
        g.took_at = TOOK_VM;
        return 1;
    }
    if (gpu_card() == &radeon_gpu_card && waited < 1024)
        return 0;                               /* (its END ends it: gpu_app_end_turn) */
    return force || safe(a);
}

/* (W2) A Radeon claimant's PRESENT_END, or its BEGIN refused while a kernel thread waits (interrupts off): if anyone
   waits for the engine, the claimant's turn ends here, its engine idle (DOS-GL's fence before END, its drain before
   BEGIN); the waiter's handover drains and settles an idle CP. The app's next engine use (DOS-GL's RG_GPU_ENTER)
   waits for the lock and finds lost moved. */
void gpu_app_end_turn(struct app *a)
{
    g.ends++;
    g.last_end = timer_ticks();
    if (g.app == a && g.waiting) {
        revoke(a);
        g.took_at = TOOK_END;
    }
}

void gpu_app_begin_turn(struct app *a)          /* (interrupts off) */
{
    if (g.app == a && g.waiting && g.kwaiting) {
        revoke(a);
        g.took_at = TOOK_BEGIN;
    }
}

static void watchdog(struct app *a, u32 waited)
{
    kprintf("GLOS-GPU watchdog app=%u waited=%ums\n", a->id, (u32)(((unsigned long long)waited * 125) >> 7));
    g.watchdogs++;
    app_kill(a, "gpu-watchdog");
    revoke(a);
    g.reset = 1;
}

/* Until the engine may be taken by `me` (0: a kernel thread), with
   interrupts off: nobody has it, or an app's turn could be ended (it is,
   then). force: an app's turn ends wherever it is. */
static void wait_turn(int force, struct app *me)
{
    u32 start = timer_ticks();
    int said_end_only = 0;
    u32 limit = g.limit && gpu_card() == &radeon_gpu_card ? g.limit + 1024 : g.limit;   /* (W2: a Radeon claimant's
                                                   turn waits a second for its END first: the watchdog's after that) */
    for (;;) {
        if (!g.kt && !g.app && app_may_have(me))
            return;
        if (g.app && g.app != me && ready_for_take(g.app, force, timer_ticks() - start)) {
            if (gpu_card() == &radeon_gpu_card && g.took_at != TOOK_VM)
                g.took_at = TOOK_LATE;
            revoke(g.app);
            return;
        }
        if (me && me->kill)
            return;
        if (!said_end_only && g.app && timer_ticks() - start >= 1024 && gpu_card() == &radeon_gpu_card
            && radeon_gpu_end_only()) {
            said_end_only = 1;                  /* (W5, DOS-GL: not to look like a hang) */
            kprintf("GLOS-GPU waiting for app=%u, a windowed GL claimant taken only at its present (SiS, NVIDIA), to "
                    "present: its BEGIN or END ends its turn (glos kill it to go on)\n", app_id(g.app));
        }
        if (g.app && present_holds(g.app)) {    /* (its present: until its END, or its limit, which ends it) */
            present_poll();
            if (!g.app || !present_holds(g.app))
                continue;
        } else if (g.app && limit && timer_ticks() - start >= limit) {
            watchdog(g.app, timer_ticks() - start);
            continue;
        }
        if (g.app)
            g.app->gpu.share->want = 1;
        g.waiting++;
        thread_wait(waitq_named(&g.q, "gpu"), g.app ? timer_ticks() + 8 : 0);  /* (an app's turn: looked at again every 8 ms, for its
                                                   `quiet`, which it sets without telling anyone) */
        g.waiting--;
    }
}

/* The engine was someone else's: drained (and reset if it had hung, which
   the last owner, an app, pays for), the watchdog's reset done. */
static void handover(int kernel)
{
    const void *prev = g.prev;
    int reset = g.reset;
    g.turns++;
    if (C->handover(kernel, g.reset, prev && prev != KERNEL) < 0 && prev && prev != KERNEL) {
        g.hangs++;                              /* (an app that is gone is no longer prev) */
        app_kill((struct app *)prev, "gpu-hang");
    }
    g.reset = 0;
    if (reset)
        present_settled();                      /* (a present ended by the limit or an end: the screen GLOS's again) */
}

/* ---- kernel threads */

static void take(int force)
{
    u32 f;
    if (force && g.kt != current)
        screen_wait();                          /* (a mode set's: never inside an app's present) */
    f = irq_save();
    if (g.kt == current) {
        g.depth++;
        irq_restore(f);
        return;
    }
    g.kwaiting++;
    {
        /* (W2, DOS-GL 12-19) A wait for a Radeon claimant's turn: its ENDs and the engine's state at the start, said
           with the take (whether its ENDs stopped, and whether the engine was busy before the wait began) */
        int watch = g.app && gpu_card() == &radeon_gpu_card;
        u32 w_start = timer_ticks(), w_ends = g.ends, w_age = w_start - g.last_end, w_begins = present_begins();
        u32 w_rbbm = watch ? radeon_gpu_rbbm() : 0;
        /* (DOS-GL 12-19: begins=0 ends=0 at a late take: where was its thread?) its switches and ticks at the start */
        const struct app *w_app = watch ? g.app : 0;
        const struct thread *w_t = w_app ? w_app->thread : 0;
        u32 w_sw = w_t ? w_t->switches : 0, w_tk = w_t ? w_t->ticks : 0;
        do
            wait_turn(force, 0);
        while (g.kt || g.app);
        g.kwaiting--;
        g.kt = current;
        g.since = timer_ticks();
        g.depth = 1;
        irq_restore(f);
        if (g.took_at && g.prev && g.prev != KERNEL && w_t && g.prev == (const void *)w_app && w_app->thread == w_t) {
            static const char *const st[4] = { "ready", "running", "blocked", "dead" };
            const char *on = w_t->waiting_on && w_t->waiting_on->name ? w_t->waiting_on->name
                           : w_t->wait_why ? w_t->wait_why : "-";
            kprintf("GLOS-RGPU claimant app=%u thread=%s state=%s wait=%s switches=%u ran=%ums\n", w_app->id,
                    w_t->name ? w_t->name : "?", st[w_t->state & 3], w_t->state == T_BLOCKED ? on : "-",
                    w_t->switches - w_sw, (u32)(((unsigned long long)(w_t->ticks - w_tk) * 125) >> 7));
        }
        if (g.took_at && g.prev && g.prev != KERNEL)    /* (W2: which way a Radeon claimant's turn ended, said) */
            kprintf("GLOS-RGPU take app=%u at=%s waited=%ums begins=%u ends=%u last-end=%ums before=%ums rbbm-at-wait=%08x\n",
                    ((struct app *)g.prev)->id, g.took_at == TOOK_END ? "end" : g.took_at == TOOK_BEGIN ? "begin"
                    : g.took_at == TOOK_VM ? "vm" : g.took_at == TOOK_SAFE ? "safe" : "late",
                    (u32)(((unsigned long long)(g.since - w_start) * 125) >> 7), present_begins() - w_begins,
                    g.ends - w_ends,
                    (u32)(((unsigned long long)(g.since - g.last_end) * 125) >> 7),
                    (u32)(((unsigned long long)w_age * 125) >> 7), w_rbbm);
    }
    g.took_at = 0;
    if (g.prev != KERNEL || g.reset) {
        handover(1);
        g.prev = KERNEL;
    }
}

void gpu_take(void) { take(0); }
u32 gpu_kernel_waiting(void) { return g.kwaiting; }
void gpu_take_force(void) { take(1); }

/* (12-21, DOS-GL's P3: `glos kill` of an app parked in gpu_app_lock, waiting for a desktop on its card, never ended)
   The app is being killed: the lock's waiters woken to see it (app_kill; interrupts off or on) */
int gpu_lock_app_held(void) { return g.app != 0; }    /* (12-24) an app holds the engine now (a windowed claim's) */

int gpu_kill_at_end(struct app *a)
{
    return a && a->gpu.share && gpu_card() == &radeon_gpu_card && radeon_gpu_ring_claimant(a->id);
}

void gpu_app_killed(struct app *a)
{
    u32 f = irq_save();
    (void)a;
    thread_wake(&g.q);
    irq_restore(f);
}

void gpu_give(void)
{
    u32 f = irq_save();
    if (g.kt == current && --g.depth == 0) {
        g.held += timer_ticks() - g.since;
        g.kt = 0;
        thread_wake(&g.q);
    }
    irq_restore(f);
}

/* ---- apps */

int gpu_app_open(struct app *a, struct glos_gpu *out)
{
    const struct gpu_card_info *c = C->info();
    struct gpu_app *ga = &a->gpu;
    if (!c)
        return GLOS_E_NO_GPU;
    if (!ga->share) {
        struct glos_gpu_share *s = mm_win_alloc(4096);
        u32 lin;
        if (!s)
            return GLOS_E_MEMORY;
        if (win_map(s, 4096, &lin) != 0) {
            mm_win_free(s, 4096);
            return GLOS_E_MEMORY;
        }
        if (lin_reserve(c->regs_bytes, &ga->regs) != 0 || lin_reserve(c->vram, &ga->view) != 0) {
            if (ga->regs)
                phys_unmap(ga->regs);
            phys_unmap(lin);
            mm_win_free(s, 4096);
            ga->regs = 0;
            return GLOS_E_MEMORY;
        }
        ga->regs_bytes = c->regs_bytes;
        s->size = sizeof *s;
        s->lost = ga->lost_base;                /* (0, or past a released card's: moved) */
        ga->share_lin = lin;
        ga->share = s;
        for (u32 i = 0; i < ARRAY_SIZE(g.open); i++)
            if (!g.open[i]) {
                g.open[i] = a;
                break;
            }
    }
    memset(out, 0, sizeof *out);
    out->size = sizeof *out;
    out->vendor = c->vendor;                    /* (2.28) */
    out->regs_bytes = ga->regs_bytes;
    out->device = c->device;
    out->revision = c->revision;
    out->vram = c->vram;
    out->regs = ga->regs;
    out->base = ga->view;
    out->share = ga->share_lin;
    out->bpp = c->bpp;
    out->fb_phys = c->fb_phys;
    out->regs_phys = c->regs_phys;
    out->option = c->option;
    out->subsys = c->subsys;
    return 0;
}

int gpu_app_lock(struct app *a)
{
    u32 f;
    if (!a->gpu.share)
        return -1;
    f = irq_save();
    if (g.app == a) {
        irq_restore(f);
        return 0;
    }
    for (;;) {
        while (!C->info() && !a->kill)          /* no desktop on the card now: until there is (gpu_give wakes) */
            thread_wait(waitq_named(&g.q, "gpu"), timer_ticks() + 256);   /* (12-21: a kill seen within 1/4 s too) */
        wait_turn(0, a);
        if ((!g.kt && !g.app && C->info() && app_may_have(a)) || a->kill)
            break;
    }
    if (a->kill) {
        irq_restore(f);
        return -1;
    }
    g.app = a;
    g.took_at = 0;
    g.since = timer_ticks();
    a->gpu.granting = 1;                        /* (in a GLOS call, but not to be ended until it has begun) */
    irq_restore(f);
    if (g.prev != a || g.reset) {
        handover(0);
        if (g.prev != a)
            a->gpu.share->lost++;
        g.prev = a;
    }
    f = irq_save();
    map_regs(a);
    a->gpu.share->held = 1;
    a->gpu.granting = 0;
    irq_restore(f);
    return 0;
}

/* (2.38, SYS STAT's GPU) The lock as a record. */
void gpu_record(struct glos_sys_gpu *r)
{
    u32 f = irq_save(), i;
    memset(r, 0, sizeof *r);
    r->size = sizeof *r;
    r->holder = g.kt ? 0xFFFFFFFFu : g.app ? app_id(g.app) : 0;
    r->held_ms = (g.kt || g.app) ? (u32)(((u64)(timer_ticks() - g.since) * 1000u) >> 10) : 0;
    r->last = g.prev == KERNEL ? 0xFFFFFFFFu : g.prev ? app_id((const struct app *)g.prev) : 0;
    r->waiting = g.waiting;
    r->turns = g.turns, r->faults = g.faults, r->watchdogs = g.watchdogs, r->hangs = g.hangs;
    r->limit_ms = (u32)(((u64)g.limit * 1000u) >> 10);
    for (i = 0; i < ARRAY_SIZE(g.open); i++)
        r->apps += g.open[i] != 0;
    r->held_total_ms = (u32)(((u64)(g.held + ((g.kt || g.app) ? timer_ticks() - g.since : 0)) * 1000u) >> 10);
    irq_restore(f);
}

int gpu_app_holds(const struct app *a) { return g.app == a && !a->gpu.safe && !a->gpu.share->quiet; }

/* (W2, athlon64 12-19: a claimant paused mid-frame at a session's start, wait=paused ran=0ms, the take a second late
   and the engine dead) A Radeon claimant whose turn it is, quiet or not: not paused by a session (app_return) until
   its turn has ended, at its next BEGIN (refused while a kernel thread waits: gpu_app_begin_turn) or END. DOS-GL's
   quiet stays set through most of a frame, so gpu_app_holds isn't the test there. */
int gpu_app_turn_radeon(const struct app *a) { return g.app == a && gpu_card() == &radeon_gpu_card; }

int gpu_app_engine(const struct app *a) { return g.app == a; }

int gpu_present_lost(struct app *a)
{
    if (g.app == a)
        revoke(a);
    else if (g.app || g.kt || (g.prev && g.prev != a))
        return 0;                               /* (another has had it since: drained at that handover) */
    g.reset = 1;
    return 1;
}

void gpu_settle(void)
{
    u32 f = irq_save();
    if (!g.reset || g.app || g.kt) {            /* (done already, or the next owner's handover does it) */
        irq_restore(f);
        if (!g.reset)
            present_settled();
        return;
    }
    g.kt = current;                             /* (a kernel thread's turn, which the engine is nobody's for) */
    g.since = timer_ticks();
    g.depth = 1;
    irq_restore(f);
    handover(1);
    g.prev = KERNEL;
    gpu_give();
}

void gpu_app_unlock(struct app *a)
{
    u32 f = irq_save();
    if (g.app == a)
        revoke(a);
    irq_restore(f);
}

void gpu_safe_begin(struct app *a)
{
    u32 f = irq_save();
    a->gpu.safe++;
    if (g.app == a && g.waiting && !a->gpu.granting && !present_holds(a)
        && !(gpu_card() == &radeon_gpu_card && radeon_gpu_end_only())) {     /* (W5: not a SiS's) */
        revoke(a);
        if (gpu_card() == &radeon_gpu_card)     /* (athlon64 7b-2: a take with no line; said now) */
            g.took_at = TOOK_SAFE;
    }
    irq_restore(f);
}

void gpu_safe_end(struct app *a)
{
    u32 f = irq_save();
    if (a->gpu.safe)
        a->gpu.safe--;
    irq_restore(f);
}

/* ---- an app's blocks of the card's memory (step C), seen at their offsets
   from its view's base. They are mapped while the desktop is on the card;
   when it leaves (a session, another mode) they are unmapped first, and a
   touch waits for the next desktop, where they are again (mga.c keeps their
   contents meanwhile). */

static void view_map_as(struct app *a, u32 off, u32 bytes, int ro)    /* its own thread */
{
    const struct gpu_card_info *c = C->info();
    u32 i, phys = c ? c->fb_phys : 0, cache = MM_UC;
    if (c && c->view_wc && !ro)                 /* (W3: the PAT's WC entry, else PCD alone, so the desktop's MTRR WC
                                                   range applies: UC- under it; a read-only range stays uncached, its
                                                   reads the back end's flush) */
        cache = mtrr_pat_wc() ? MM_PAT_WC : 0x10u;
    for (i = 0; i < bytes && c; i += 4096)
        mm_map(a->gpu.view + off + i, phys + off + i, (ro ? 0 : MM_W) | MM_U | cache | MM_MAPPED);
}

static void view_map(struct app *a, u32 off, u32 bytes) { view_map_as(a, off, bytes, 0); }

static void view_unmap(struct app *a, u32 off, u32 bytes)      /* from anywhere */
{
    u32 i;
    if (!a->ctx)
        return;
    for (i = 0; i < bytes; i += 4096)
        mm_space_set(a->ctx->cr3, a->gpu.view + off + i, 0);
}

void gpu_views_out(void)
{
    u32 i, off, start, bytes;
    for (i = 0; i < ARRAY_SIZE(g.open); i++) {
        struct app *a = g.open[i];
        if (!a)
            continue;
        for (off = 0; off < C->vram_size(); off = start + bytes)
            if (C->next(a->id, off, &start, &bytes))
                view_unmap(a, start, bytes);
            else
                break;
        for (off = 0; C->extra && C->extra(a->id, off, &start, &bytes); off++)
            view_unmap(a, start, bytes);        /* (W2: a Radeon claimant's reserved ranges too) */
    }
}

int gpu_vram_alloc(struct app *a, u32 min, u32 max, u32 align, int screen, u32 *off, u32 *bytes)
{
    if (!a->gpu.share || !C->info())
        return GLOS_E_NO_GPU;
    if (C->vram(a->id, min, max, align, screen, off, bytes) != 0)
        return GLOS_E_MEMORY;
    view_map(a, *off, *bytes);
    return 0;
}

int gpu_vram_free(struct app *a, u32 off)
{
    u32 bytes = a->gpu.share ? C->vram_free(a->id, off) : 0;
    if (!bytes)
        return GLOS_E_ARGUMENT;
    view_unmap(a, off, bytes);
    return 0;
}

/* (W2, DOS-GL's review) A range of the card's memory in the app's view besides its blocks (the card's extra: a
   Radeon's reserved ranges for its claimant), holding off: 1 and the range, or 0. */
static int extra_of(struct app *a, u32 off, u32 *start, u32 *bytes)      /* (1, or 2: read-only) */
{
    u32 k, s0, n;
    int x;
    for (k = 0; C->extra && (x = C->extra(a->id, k, &s0, &n)) != 0; k++)
        if (off >= s0 && off - s0 < n) {
            *start = s0, *bytes = n;
            return x;
        }
    return 0;
}

/* (W2 G6, DOS-GL's review (3)) The app's program ends (dpmi_end, a trap's context, before DOS frees its memory: a
   Radeon claimant's ring and write-backs live there): the card's release, the engine settled now; the rest (the
   claim's return) at the app's end (gpu_app_gone). */
void gpu_app_ending(struct app *a)
{
    if (!C->release || !a->gpu.share)
        return;
    /* (12-20, DOS-GL after t42pro's RV350 kill: no settle on a CP that a running claimant's thread can still write,
       only revoke, drain, settle) Its program's end, on its first thread (host.c's dpmi_end): its other threads, whose
       views still have the registers, leave first (app_stop_threads, which its end does next anyway) */
    if ((g.prev == a || g.app == a) && a == app_cur() && !app_in_machine(a))
        app_stop_threads(a);
    C->release(a->id, g.prev == a || g.app == a, 0);
}

int gpu_fault(struct app *a, u32 lin)
{
    u32 start, bytes;
    if (a->gpu.regs && lin >= a->gpu.regs && lin - a->gpu.regs < a->gpu.regs_bytes) {
        g.faults++;
        gpu_app_lock(a);                        /* (ended meanwhile: its return to its code ends it) */
        return 1;
    }
    if (!a->gpu.view || lin < a->gpu.view || lin - a->gpu.view >= C->vram_size()
        || (!C->block(a->id, lin - a->gpu.view, 1, &start, &bytes) && !extra_of(a, lin - a->gpu.view, &start, &bytes)))
        return 0;
    if ((mm_lookup(lin) & 1u) && !C->block(a->id, lin - a->gpu.view, 1, &start, &bytes)    /* (1: present) */
        && extra_of(a, lin - a->gpu.view, &start, &bytes) == 2)
        return 0;                               /* (W3: a write to a read-only range there already: the app's fault) */
    while (!C->info() && !a->kill) {            /* the card is a session's now: until the next desktop */
        u32 f = irq_save();
        if (!C->info())
            thread_wait(waitq_named(&g.q, "gpu"), timer_ticks() + 256);   /* (12-21: a kill seen within 1/4 s too) */
        irq_restore(f);
    }
    if (!a->kill) {
        int x = 0;
        if (C->block(a->id, lin - a->gpu.view, 1, &start, &bytes) || (x = extra_of(a, lin - a->gpu.view, &start,
                                                                                    &bytes)) != 0)
            view_map_as(a, start, bytes, x == 2);
    }
    return 1;
}

void gpu_app_release(struct app *a)
{
    struct gpu_app *ga = &a->gpu;
    u32 f, i, start, bytes;
    if (!ga->share)
        return;
    if (C->release)                             /* (W2 G6: the card's own end of it first: a Radeon's engine settled
                                                   before any block or DOS memory of the app's goes) */
        C->release(a->id, g.prev == a || g.app == a, 1);
    f = irq_save();
    if (g.app == a)
        revoke(a);
    if (g.prev == a)
        g.prev = 0;                             /* (a DRAW_GPU after: its HAL resynchronises, lost moved) */
    for (i = 0; i < ARRAY_SIZE(g.open); i++)
        if (g.open[i] == a)
            g.open[i] = 0;
    irq_restore(f);
    while (C->next(a->id, 0, &start, &bytes) && gpu_vram_free(a, start) == 0)
        ;
    C->gone(a->id);                             /* (any the card's absence kept: freed all the same) */
    ga->lost_base = ga->share->lost + 1;        /* (a DRAW_GPU again: a fresh share page, its `lost` moved) */
    phys_unmap(ga->regs);                       /* (its own thread, its context: the ranges and what is mapped) */
    phys_unmap(ga->view);
    phys_unmap(ga->share_lin);
    mm_win_free(ga->share, 4096);
    ga->share = 0;
    ga->regs = ga->view = ga->share_lin = ga->regs_bytes = 0;
    kprintf("GLOS-GPU released app=%u\n", a->id);
}

void gpu_app_gone(struct app *a)
{
    u32 f, i;
    if (C->release && a->gpu.share)             /* (W2 G6: as gpu_app_release's) */
        C->release(a->id, g.prev == a || g.app == a, 1);
    f = irq_save();
    if (g.app == a) {
        g.held += timer_ticks() - g.since;
        g.app = 0;
        thread_wake(&g.q);
    }
    if (g.prev == a)
        g.prev = 0;
    for (i = 0; i < ARRAY_SIZE(g.open); i++)
        if (g.open[i] == a)
            g.open[i] = 0;
    irq_restore(f);
    C->gone(a->id);
    if (a->gpu.share)
        mm_win_free(a->gpu.share, 4096);        /* (its mappings went with its context) */
    a->gpu.share = 0;
}

int gpu_guards(u32 phys, u32 size)
{
    const struct gpu_card_info *c = C->info();
    u32 end = phys + size;
    if (!C->desktop() && !c)
        return 0;
    if (!c)
        return 1;                               /* (a session has the card: its apertures are still not an app's) */
    return (phys < c->regs_phys + c->regs_bytes && end > c->regs_phys) || (phys < c->fb_phys + c->vram && end > c->fb_phys);
}

u32 gpu_stat(char *buf, u32 max)
{
    char who[16];
    if (g.app)
        ksnprintf(who, sizeof who, "app%u", g.app->id);
    else
        ksnprintf(who, sizeof who, "%s", g.kt ? "kernel" : "none");
    return (u32)ksnprintf(buf, max, "gpu owner=%s turns=%u faults=%u watchdogs=%u hangs=%u\n", who, g.turns,
                          g.faults, g.watchdogs, g.hangs);
}
