/* AMD family 0Fh P-states, switched: Cool'n'Quiet (kernel/include/cnq.h; the owner's plan "Cool'n'Quiet plan for bench H",
 * 2026-12-29: "Yes, build steps 3-7"; its choices: down only with no DOS program AND the CPU nearly idle, on any
 * K8 that passes every check). AMD's BKDG for NPT family 0Fh (32559 rev 3.08) throughout:
 *   - only where every check passes (cnq_config): FID and VID control (CPUID 8000_0007h), FIDVID_STATUS read with
 *     nothing pending, the BIOS's _PSS (it must declare P-states: 10.5.1) matching AMD's P[Max] and P[Min], the
 *     boot state within MaxVID and StartVID, a ticking PM timer and the TSC's measured rate (the clock), and AMD's
 *     planner finding a path both ways (k8_plan);
 *   - two states only: the BIOS's boot state (full speed: what the TSC's rate was measured at) and P[Min] (StartFID
 *     at StartVID, the power-up state); the board's timings from the _PSS (the most cautious of its entries);
 *   - each step (k8_plan's) written to FIDVID_CTL, FidVidPending waited for (2 ms at most), the result read back
 *     and compared, then the step's VST or IRT counted by the PM timer; a fault, a timeout or a mismatch: P-states
 *     off until the next start, one attempt back to the boot state, GLOS-WARN pstate;
 *   - the time at P[Min] inside power_deep_enter/leave: the TSC made good by the PM timer (it slows with the clock).
 * Nothing here runs with [power] pstates = off (the default) or on any other CPU. */
#include <string.h>

#include "arch.h"
#include "cache.h"
#include "ide.h"
#include "k8pstate.h"
#include "kcfg.h"
#include "kprintf.h"
#include "power.h"
#include "cnq.h"
#include "sched.h"
#include "timer.h"

#define TICKS_HZ 1024u                          /* (the RTC's: timer_ticks) */
#define WINDOW 102u                             /* (the policy's look, about 100 ms) */
#define WINDOWS 20                              /* (2 s of them: "nearly idle") */
#define CALM_TICKS (5u * TICKS_HZ)              /* (no DOS program for 5 s first) */
#define IDLE_LOW_PCT 95                         /* (down: halted 95% of the last 2 s) */
#define IDLE_UP_PCT 70                          /* (up: halted less than 70% of the last 100 ms) */

static struct {
    u8 on, low, failed, boot_fid, boot_vid, min_fid, min_vid, max_vid, max_ramp;
    struct k8_timing t;
    u32 stpgnt, switches, low_ticks, low_t0, last_err, deferred, unquiet;
    const char *why_off, *last_why;
} ps;
static volatile u8 ps_busy;                     /* (a transition under way: one at a time) */
static struct waitq pq = WAITQ("cnq");

static int status(u8 *fid, u8 *vid, int *pending)
{
    u32 v[2];
    if (try_rdmsr(K8_MSR_FIDVID_STATUS, v))
        return 0;
    *fid = (u8)(v[0] & 0x3F), *vid = (u8)(v[1] & 0x3F), *pending = (int)((v[0] >> 31) & 1);
    return 1;
}

/* One planned step (10.5.7.2.1, 10.5.7.2.2): 0, or why not (1 the write faulted, 2 the read, 3 still pending after
   2 ms, 4 the CPU says another FID or VID). */
static int step_do(const struct k8_step *s)
{
    u32 lo = (u32)s->fid | (u32)s->vid << 8 | 1u << 16, hi = s->kind == K8_STEP_FID ? ps.stpgnt : 0, i;
    u8 f = 0, v = 0;
    int pend = 1;
    if (try_wrmsr(K8_MSR_FIDVID_CTL, lo, hi))
        return 1;
    for (i = 0; i < 200 && pend; i++) {         /* (10 us a look) */
        if (!status(&f, &v, &pend))
            return 2;
        if (pend)
            power_pm_wait_us(10);
    }
    if (pend)
        return 3;
    if (f != s->fid || v != s->vid)
        return 4;
    power_pm_wait_us(s->wait_us);
    return 0;
}

/* To fid/vid from where the CPU is, by AMD's plan: 0, or the failing step's why + 10 x its index (5: no status,
   6: no plan). */
static int go(u8 fid, u8 vid)
{
    struct k8_step st[K8_PLAN_MAX];
    u8 cf, cv;
    int pend, n, k, e = 0;
    if (!status(&cf, &cv, &pend) || pend)
        return 5;
    n = k8_plan(cf, cv, fid, vid, ps.max_vid, ps.max_ramp, &ps.t, st, K8_PLAN_MAX);
    if (n < 0)
        return 6;
    for (k = 0; k < n && !e; k++)
        if ((e = step_do(&st[k])))
            e += 10 * k;
    return e;
}

static int claim(void)
{
    u32 f = irq_save();
    int got = !ps_busy;
    if (got)
        ps_busy = 1;
    irq_restore(f);
    return got;
}

/* A failed transition: P-states off until the next start, one attempt at the boot state, its clock made good. */
static void failed(int e, const char *what)
{
    u32 f;
    ps.on = 0, ps.failed = 1, ps.last_err = (u32)e;
    kprintf("GLOS-WARN pstate failed=%s err=%d: P-states off until GLOS starts again\n", what, e);
    if (ps.low) {
        int e2 = go(ps.boot_fid, ps.boot_vid);
        kprintf("GLOS-POWER pstate back=%s err=%d\n", e2 ? "failed" : "full", e2);
        ps.low = 0;
        f = irq_save();
        power_deep_leave();
        irq_restore(f);
    }
}

/* (Preemption off before the claim and until it's let go: a switch is never left half done by a thread switch, so
   only an IRQ's caller can find one under way. GLOS's review, 12-29: a cnq line says how long each took.) */
/* (12-30, bench H's stalls 4 and 5: each FID step keeps bus masters from memory for a moment, BKDG 10.6.2.1.5, and
   two VIA SATA stalls came with switches during the BIOS's disk DMA; GLOS's disk_busy and ide_hold_for) No switch
   while a disk command may be in flight: the IDE hold taken around it (no BIOS INT 13h of the cache's or IDE
   command of GLOS's starts meanwhile), and disk_busy() 0 with it held (a floppy's BIOS call). A down-switch that
   can't have them is put off to the next look; an up-switch waits for them 200 ms at most, then goes anyway (a
   program's TSC rate comes first). Taken before preemption goes off: ide_hold_for may sleep. */
static int disk_quiet(unsigned ms)
{
    u32 i;
    if (in_irq() || ide_hold_for(ms))
        return 0;
    for (i = 0; disk_busy() && i < ms / 10; i++)
        thread_sleep_until(timer_ticks() + 10);
    if (disk_busy()) {
        ide_hold(0);
        return 0;
    }
    return 1;
}

static void to_low(void)
{
    u32 f, t0 = timer_ticks();
    int e;
    if (disk_busy() || !disk_quiet(20)) {
        ps.deferred++;
        return;
    }
    preempt_disable();
    if (!claim()) {
        preempt_enable();
        ide_hold(0);
        return;
    }
    if (ps.on && !ps.low) {
        f = irq_save();
        power_deep_enter();                     /* (from the first step on, the TSC runs slower) */
        irq_restore(f);
        ps.low = 1;
        e = go(ps.min_fid, ps.min_vid);
        if (e)
            failed(e, "down");
        else {
            ps.switches++, ps.low_t0 = timer_ticks();
            kprintf("GLOS-POWER pstate=low fid=%x vid=%x ms=%u\n", ps.min_fid, ps.min_vid,
                    (timer_ticks() - t0) * 1000u / TICKS_HZ);
        }
    }
    ps_busy = 0;
    preempt_enable();
    ide_hold(0);
}

/* (It may yield, bounded, if a switch is under way: never from a thread, as preemption is off through each, so
   only where an IRQ's caller found one. ndm.c's EXEC hook calls it inside a machine's INT 21h trap: a yield there
   is a sleep in the trap, GLOS's 12-29 review, tolerated since 51a0671e. An up-switch busy-waits up to ~15 steps of
   at most 2 ms each with preemption off: once per program; its ms= says how long.) */
void cnq_full(const char *why)
{
    u32 f, i, t0 = timer_ticks();
    int e, quiet;
    if (!ps.on || !ps.low)
        return;
    quiet = disk_quiet(200);
    if (!quiet)
        ps.unquiet++;
    for (i = 0;; i++) {
        preempt_disable();
        if (claim())
            break;
        preempt_enable();
        if (in_irq() || i > 1000) {
            if (quiet)
                ide_hold(0);
            return;
        }
        thread_yield();
    }
    if (ps.on && ps.low) {
        e = go(ps.boot_fid, ps.boot_vid);
        if (e)
            failed(e, "up");
        else {
            ps.low = 0, ps.switches++, ps.low_ticks += timer_ticks() - ps.low_t0, ps.last_why = why;
            f = irq_save();
            power_deep_leave();
            irq_restore(f);
            kprintf("GLOS-POWER pstate=full why=%s fid=%x vid=%x ms=%u%s\n", why, ps.boot_fid, ps.boot_vid,
                    (timer_ticks() - t0) * 1000u / TICKS_HZ, quiet ? "" : " disk=busy");
        }
    }
    ps_busy = 0;
    preempt_enable();
    if (quiet)
        ide_hold(0);
}

/* The policy: a look about every 100 ms (policy_look; the halted share of the last 100 ms and of the last 2 s, by
   sched_idle_ticks). Down after 5 s with no DOS program (calm) and 95% halted over 2 s; up at once for a program
   or a busy 100 ms, and then the 5 s again (no flapping: the 2 s just before were idle). */
static u32 halt[WINDOWS], span[WINDOWS], win, last, last_idle, calm;
static u8 primed;

static void policy_reset(void)
{
    memset(halt, 0, sizeof halt), memset(span, 0, sizeof span);
    win = calm = 0, primed = 0;
}

static void policy_look(void)
{
    u32 now = timer_ticks(), idle = sched_idle_ticks(), d, di, sh = 0, ss = 0, k;
    power_deep_tick();                          /* (the low time's PM ticks, past the 24-bit timer's wraps: 12-30) */
    if (!primed) {
        last = now, last_idle = idle, primed = 1;
        return;
    }
    d = now - last, di = idle - last_idle, last = now, last_idle = idle;
    if (di > d)
        di = d;
    halt[win] = di, span[win] = d, win = (win + 1) % WINDOWS;
    for (k = 0; k < WINDOWS; k++)
        sh += halt[k], ss += span[k];
    if (!power_deep_allowed(0)) {
        calm = 0;
        if (ps.low)
            cnq_full("program");
    } else if (ps.low) {
        if (d && di * 100 < d * IDLE_UP_PCT) {
            cnq_full("busy");
            calm = now ? now : 1;
        }
    } else {
        if (!calm)
            calm = now ? now : 1;
        if ((now - calm) >= CALM_TICKS && ss && sh * 100 >= ss * IDLE_LOW_PCT)
            to_low();
    }
}

static void policy(void *arg)
{
    (void)arg;
    while (ps.on) {
        thread_wait(&pq, timer_ticks() + WINDOW);
        policy_look();
    }
}

/* The most cautious of the _PSS entries' timings (they're the board's: its regulator's). */
static void timings(const struct power_info *p)
{
    u32 i;
    ps.t.vst_us = 0, ps.t.mvs_mv = 0xFFFF, ps.t.rvo_mv = 0, ps.t.irt_us = 0, ps.t.pll_us = 0;
    for (i = 0; i < p->pss_n; i++) {
        const struct k8_pss *e = &p->pss[i];
        if (e->vst_us > ps.t.vst_us) ps.t.vst_us = e->vst_us;
        if (e->mvs_mv < ps.t.mvs_mv) ps.t.mvs_mv = e->mvs_mv;
        if (e->rvo_mv > ps.t.rvo_mv) ps.t.rvo_mv = e->rvo_mv;
        if (e->irt_us > ps.t.irt_us) ps.t.irt_us = e->irt_us;
        if (e->pll_us > ps.t.pll_us) ps.t.pll_us = e->pll_us;
    }
    ps.stpgnt = ps.t.pll_us * 1000u / 5u;       /* (10.5.7.2.2: PLL_LOCK_TIME x 1000 / 5 ns) */
}

static const char *checks(const struct power_info *p)
{
    struct k8_fidvid s;
    struct k8_pair hi, lo;
    struct k8_step st[K8_PLAN_MAX];
    if (!p->k8)
        return "not-k8";
    if ((p->apm_edx & 6) != 6)
        return "no-fidvid-control";
    if (!p->k8_fidvid)
        return "fidvid-unread";
    k8_fidvid_decode(p->fidvid_lo, p->fidvid_hi, &s);
    if (s.pending)
        return "fidvid-pending";
    if (p->pss_n < 2)
        return p->pss_methods ? "pss-method" : "no-pss";
    k8_pmax_pmin(&s, &hi, &lo);
    if (p->pss[0].fid != hi.fid || p->pss[0].vid != hi.vid || p->pss[p->pss_n - 1].fid != lo.fid
        || p->pss[p->pss_n - 1].vid != lo.vid)
        return "pss-mismatch";
    if (s.cur_vid < s.max_vid || s.cur_vid > s.start_vid || s.cur_fid <= lo.fid || s.cur_fid > s.max_fid)
        return "boot-state";
    if (!p->tsc_q16)
        return "no-clock";
    if (!power_pm_wait_us(1))
        return "no-pm-timer";
    ps.boot_fid = s.cur_fid, ps.boot_vid = s.cur_vid, ps.min_fid = lo.fid, ps.min_vid = lo.vid;
    ps.max_vid = s.max_vid, ps.max_ramp = s.max_ramp_vid;
    timings(p);
    if (!ps.t.vst_us || !ps.t.irt_us || !ps.t.pll_us || ps.t.mvs_mv == 0xFFFF)
        return "pss-timings";
    if (k8_plan(ps.boot_fid, ps.boot_vid, ps.min_fid, ps.min_vid, ps.max_vid, ps.max_ramp, &ps.t, st,
                K8_PLAN_MAX) <= 0
        || k8_plan(ps.min_fid, ps.min_vid, ps.boot_fid, ps.boot_vid, ps.max_vid, ps.max_ramp, &ps.t, st,
                   K8_PLAN_MAX) <= 0)
        return "no-plan";
    return 0;
}

void cnq_config(void)
{
    char v[8];
    const char *why;
    kcfg_get("power", "pstates", v, sizeof v);
    if (strcmp(v, "low"))
        return;
    if ((why = checks(power_get()))) {
        ps.why_off = why;
        kprintf("GLOS-POWER pstates=off asked=low why=%s\n", why);
        return;
    }
    ps.on = 1;
    policy_reset();
    if (!thread_create("cnq", PRIO_NORMAL, policy, 0)) {
        ps.on = 0, ps.why_off = "no-thread";
        kprintf("GLOS-POWER pstates=off asked=low why=no-thread\n");
        return;
    }
    kprintf("GLOS-POWER pstates=low boot=%x/%x min=%x/%x vst=%u mvs=%u rvo=%u irt=%u pll=%u\n", ps.boot_fid,
            ps.boot_vid, ps.min_fid, ps.min_vid, ps.t.vst_us, ps.t.mvs_mv, ps.t.rvo_mv, ps.t.irt_us, ps.t.pll_us);
}

u32 cnq_text(char *b, u32 room)
{
    u32 n = 0, low = ps.low_ticks + (ps.low ? timer_ticks() - ps.low_t0 : 0);
#define PUT(...) (n += (u32)ksnprintf(b + n, room > n ? room - n : 0, __VA_ARGS__))
    if (ps.on || ps.failed)
        PUT("p-state switching: %s ([power] pstates = low); now %s; full = the BIOS's %u MHz (fid %x vid %x), low = "
            "%u MHz (fid %x vid %x); %u switches, %u s low in all; %u down-switches put off and %u up-switches "
            "made with a disk busy%s%s\n", ps.on ? "on" : "off after a fault",
            ps.low ? "low" : "full", k8_fid_mhz(ps.boot_fid), ps.boot_fid, ps.boot_vid, k8_fid_mhz(ps.min_fid),
            ps.min_fid, ps.min_vid, ps.switches, low / TICKS_HZ, ps.deferred, ps.unquiet,
            ps.last_why ? "; last up for: " : "", ps.last_why ? ps.last_why : "");
    else if (ps.why_off)
        PUT("p-state switching: off ([power] pstates = low asked; why: %s)\n", ps.why_off);
    return n;
#undef PUT
}
