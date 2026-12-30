/* kernel/drv/cnq.c on a simulated K8 (bench H's 12-29 survey: the BIOS's 2600 MHz at 1.325 V, P[Min] 1000 MHz at
 * 1.100 V, MaxVID = MaxRampVID 07h, the _PSS's timings): every FIDVID_CTL write checked against AMD's rules (BKDG
 * 32559 10.5.7: the VID held in a FID step, the FID in a VID step; a VCO step of 200 MHz at most; below 1600 MHz only
 * P[Min]; no voltage above MaxVID's; InitFidVid set; StpGntTOCnt on FID steps), down and up, the clock's deep
 * enter/leave around the low time, a refusal of each check, and a fault part way (P-states off, back to full). */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "io.h"                                 /* (tests/host/kstub/io.h first: its guard keeps the kernel's, cli and
                                                   all, out of power.h) */
#include "arch.h"
#include "cnq.h"
#include "k8pstate.h"
#include "kcfg.h"
#include "power.h"
#include "sched.h"
#include "timer.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("cnq_test: FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

/* ---- the simulated CPU */
static u8 cpu_fid = 0x12, cpu_vid = 0x09, cpu_pending;
static int writes, bad_writes, fault_at = -1, wedge_at = -1;
static char why_bad[160];

static u32 vco(u32 f) { return f < 8 ? 2 * (800 + 100 * f) : 800 + 100 * f; }

u32 try_rdmsr(u32 msr, u32 v[2])
{
    if (msr != K8_MSR_FIDVID_STATUS)
        return 14;
    v[0] = cpu_fid | 0x02u << 8 | 0x13u << 16 | 0x07u << 24 | (u32)cpu_pending << 31;
    v[1] = cpu_vid | 0x12u << 8 | 0x07u << 16 | 1u << 24 | 1u << 29;
    if (cpu_pending && writes - 1 != wedge_at)
        cpu_pending = 0;                        /* (done by the next look, unless wedged) */
    return 0;
}

u32 try_wrmsr(u32 msr, u32 lo, u32 hi)
{
    u8 nf = (u8)(lo & 0x3F), nv = (u8)((lo >> 8) & 0x3F);
    int k = writes++;
    if (msr != K8_MSR_FIDVID_CTL)
        return 14;
    if (k == fault_at)
        return 14;
    if (!(lo & 0x10000))
        bad_writes++, snprintf(why_bad, sizeof why_bad, "write %d without InitFidVid", k);
    if (nf != cpu_fid && nv != cpu_vid)
        bad_writes++, snprintf(why_bad, sizeof why_bad, "write %d changes FID and VID at once", k);
    if (nf != cpu_fid) {
        u32 a = vco(cpu_fid), b = vco(nf);
        if ((a > b ? a - b : b - a) > 200)
            bad_writes++, snprintf(why_bad, sizeof why_bad, "write %d: VCO step %u to %u", k, a, b);
        if (nf < 8 && nf != 0x02)
            bad_writes++, snprintf(why_bad, sizeof why_bad, "write %d: FID %x below 1600 MHz, not P[Min]", k, nf);
        if (hi != 400)
            bad_writes++, snprintf(why_bad, sizeof why_bad, "write %d: StpGntTOCnt %u, not 400", k, hi);
    }
    if (nv < 0x07)
        bad_writes++, snprintf(why_bad, sizeof why_bad, "write %d: VID %x above MaxVID's voltage", k, nv);
    cpu_fid = nf, cpu_vid = nv, cpu_pending = 1;
    return 0;
}

/* ---- the kernel around cnq.c */
static struct power_info info;
static int allowed = 1, deep = 0, deep_in = 0, deep_out = 0;
static u32 ticks, idle_ticks;
static char cfg_pstates[8] = "low";
const struct power_info *power_get(void) { return &info; }
int power_pm_wait_us(u32 us) { (void)us; return 1; }
void power_deep_enter(void) { deep++, deep_in++; }
void power_deep_leave(void) { deep--, deep_out++; }
void power_deep_tick(void) {}
static int disk_on, hold_fail, holds, holding;
int disk_busy(void) { return disk_on; }
int ide_hold_for(unsigned ms) { (void)ms; if (hold_fail) return -1; holds++, holding++; return 0; }
void ide_hold(int on) { if (!on && holding) holding--; }
const char *ide_holder(void) { return "-"; }
void thread_sleep_until_at(u32 tick, const char *why) { (void)tick, (void)why; }
int power_deep_allowed(const char **why) { if (why) *why = allowed ? 0 : "program"; return allowed; }
int kcfg_get(const char *s, const char *k, char *v, u32 n)
{
    (void)s;
    if (strcmp(k, "pstates"))
        return 0;
    snprintf(v, n, "%s", cfg_pstates);
    return 1;
}
void kprintf(const char *f, ...) { (void)f; }
int ksnprintf(char *b, size_t n, const char *f, ...)
{
    va_list a;
    int r;
    va_start(a, f);
    r = vsnprintf(b, n, f, a);
    va_end(a);
    return r;
}
u32 timer_ticks(void) { return ticks; }
u32 sched_idle_ticks(void) { return idle_ticks; }
static void (*thread_fn)(void *);
struct thread *thread_create(const char *n, int p, void (*fn)(void *), void *a) { (void)n, (void)p, (void)a; thread_fn = fn; return (struct thread *)1; }
int thread_wait_at(struct waitq *q, u32 tick, const char *w) { (void)q, (void)tick, (void)w; return 0; }
void thread_yield(void) {}
void preempt_disable(void) {}
void preempt_enable(void) {}
int in_irq(void) { return 0; }

#include "../../kernel/drv/cnq.c"

static void survey(void)
{
    static const u32 pss[7][2] = { { 0x13, 9 }, { 0x12, 0x0A }, { 0x10, 0x0C }, { 0x0E, 0x0E }, { 0x0C, 0x10 },
                                   { 0x0A, 0x10 }, { 0x02, 0x12 } };
    u32 i, v[2];
    memset(&info, 0, sizeof info);
    info.k8 = 1, info.apm_edx = 0x7F, info.k8_fidvid = 1, info.tsc_q16 = 726u << 16;
    try_rdmsr(K8_MSR_FIDVID_STATUS, v);
    info.fidvid_lo = v[0], info.fidvid_hi = v[1];
    info.pss_n = 7, info.pss_named = 2;
    for (i = 0; i < 7; i++) {
        info.pss[i].mhz = 800 + 100 * pss[i][0];
        info.pss[i].control = 3u << 30 | 2u << 28 | 2u << 20 | 5u << 11 | (pss[i][1] & 0x1F) << 6 | pss[i][0];
        info.pss[i].status = pss[i][1] << 6 | pss[i][0];
        k8_pss_decode(&info.pss[i]);
    }
}

static void reset(void)
{
    memset(&ps, 0, sizeof ps);
    ps_busy = 0;
    cpu_fid = 0x12, cpu_vid = 9, cpu_pending = 0;
    writes = bad_writes = 0, fault_at = wedge_at = -1, why_bad[0] = 0;
    deep = deep_in = deep_out = 0;
    disk_on = hold_fail = holds = holding = 0;
    allowed = 1;
    snprintf(cfg_pstates, sizeof cfg_pstates, "low");
    survey();
}

int main(void)
{
    char t[512];
    /* Down and up on bench H's numbers */
    reset();
    cnq_config();
    CHECK(ps.on && thread_fn && ps.boot_fid == 0x12 && ps.boot_vid == 9 && ps.min_fid == 2 && ps.min_vid == 0x12,
          "config: on %u boot %x/%x min %x/%x", ps.on, ps.boot_fid, ps.boot_vid, ps.min_fid, ps.min_vid);
    CHECK(ps.t.vst_us == 100 && ps.t.mvs_mv == 25 && ps.t.rvo_mv == 50 && ps.t.irt_us == 80 && ps.t.pll_us == 2
          && ps.stpgnt == 400, "timings from the _PSS");
    to_low();
    CHECK(ps.low && cpu_fid == 2 && cpu_vid == 0x12 && !bad_writes && writes == 6 && deep == 1,
          "down: low %u at %x/%x, %d writes, %d bad (%s), deep %d", ps.low, cpu_fid, cpu_vid, writes, bad_writes,
          why_bad, deep);
    writes = 0;
    cnq_full("job");
    CHECK(!ps.low && cpu_fid == 0x12 && cpu_vid == 9 && !bad_writes && writes == 15 && deep == 0 && deep_out == 1,
          "up: low %u at %x/%x, %d writes, %d bad (%s), deep %d", ps.low, cpu_fid, cpu_vid, writes, bad_writes,
          why_bad, deep);
    CHECK(ps.switches == 2 && ps.on, "two switches, still on");
    cnq_full("job");                            /* (already full: nothing written) */
    CHECK(writes == 15, "full again: no writes");
    cnq_text(t, sizeof t);
    CHECK(strstr(t, "p-state switching: on ([power] pstates = low); now full; full = the BIOS's 2600 MHz") != 0,
          "glos power: %s", t);

    /* The policy: no DOS program for 5 s and 95% halted for 2 s -> low; a busy 100 ms -> full; a program -> full */
    reset();
    cnq_config();
    {
        int k;
        for (k = 0; k < 40 && !ps.low; k++) {   /* 4 s: not yet */
            ticks += WINDOW, idle_ticks += WINDOW;
            policy_look();
        }
        CHECK(!ps.low, "not low before 5 s calm (%d looks)", k);
        for (k = 0; k < 30 && !ps.low; k++) {
            ticks += WINDOW, idle_ticks += WINDOW;
            policy_look();
        }
        CHECK(ps.low && cpu_fid == 2, "low after 5 s calm and idle");
        ticks += WINDOW, idle_ticks += WINDOW / 2;           /* (half busy: up) */
        policy_look();
        CHECK(!ps.low && cpu_fid == 0x12 && cpu_vid == 9 && ps.last_why && !strcmp(ps.last_why, "busy"), "busy: full");
        for (k = 0; k < 80 && !ps.low; k++) {
            ticks += WINDOW, idle_ticks += WINDOW;
            policy_look();
        }
        CHECK(ps.low, "low again");
        allowed = 0;                            /* (a DOS program: up at the next look, if no hook did) */
        ticks += WINDOW, idle_ticks += WINDOW;
        policy_look();
        CHECK(!ps.low && !strcmp(ps.last_why, "program"), "a program: full");
        for (k = 0; k < 80; k++) {
            ticks += WINDOW, idle_ticks += WINDOW;
            policy_look();
        }
        CHECK(!ps.low, "never low while a program runs");
        CHECK(!bad_writes, "policy's writes all by AMD's rules (%s)", why_bad);
    }

    /* A fault part way down (the 4th write refused): off, back to full, the clock's enter/leave paired */
    reset();
    cnq_config();
    fault_at = 3;
    to_low();
    CHECK(!ps.on && ps.failed && !ps.low && cpu_fid == 0x12 && cpu_vid == 9 && deep == 0,
          "fault: on %u low %u at %x/%x deep %d", ps.on, ps.low, cpu_fid, cpu_vid, deep);
    cnq_text(t, sizeof t);
    CHECK(strstr(t, "off after a fault") != 0, "glos power after a fault: %s", t);
    /* ... a wedge (pending never clears): the same */
    reset();
    cnq_config();
    wedge_at = 2;
    to_low();
    CHECK(!ps.on && ps.failed && ps.last_err % 10 == 3, "wedge: on %u err %u", ps.on, ps.last_err);

    /* (12-30) The disk guard: no down-switch with a disk command in flight or the IDE hold taken; an up-switch
       still made (a program's TSC rate first), said so; the hold let go every time */
    reset();
    cnq_config();
    disk_on = 1;
    to_low();
    CHECK(!ps.low && writes == 0 && ps.deferred == 1, "disk busy: no down-switch (%d writes)", writes);
    disk_on = 0, hold_fail = 1;
    to_low();
    CHECK(!ps.low && writes == 0 && ps.deferred == 2, "IDE hold not had: no down-switch");
    hold_fail = 0;
    to_low();
    CHECK(ps.low && writes == 6 && holds == 1 && holding == 0, "quiet disk: down, the hold let go (%d holds, %d held)",
          holds, holding);
    disk_on = 1;
    cnq_full("job");
    CHECK(!ps.low && cpu_fid == 0x12 && ps.unquiet == 1 && holding == 0, "disk busy: up all the same (unquiet %u, %d held)",
          ps.unquiet, holding);
    CHECK(!bad_writes, "guarded switches by AMD's rules (%s)", why_bad);

    /* Each check refuses */
    {
        static const struct { const char *why; int what; } r[] = {
            { "not-k8", 1 }, { "no-fidvid-control", 2 }, { "fidvid-unread", 3 }, { "no-pss", 4 },
            { "pss-mismatch", 5 }, { "no-clock", 6 }, { "boot-state", 7 } };
        u32 i;
        for (i = 0; i < sizeof r / sizeof r[0]; i++) {
            reset();
            switch (r[i].what) {
            case 1: info.k8 = 0; break;
            case 2: info.apm_edx = 0; break;
            case 3: info.k8_fidvid = 0; break;
            case 4: info.pss_n = 0; break;
            case 5: info.pss[6].vid = 0x11; break;
            case 6: info.tsc_q16 = 0; break;
            case 7: info.fidvid_hi = (info.fidvid_hi & ~0x3Fu) | 0x05; break;  /* (above MaxVID's voltage) */
            }
            cnq_config();
            CHECK(!ps.on && ps.why_off && !strcmp(ps.why_off, r[i].why), "refusal %s: %s", r[i].why,
                  ps.why_off ? ps.why_off : "(none)");
        }
        reset();
        snprintf(cfg_pstates, sizeof cfg_pstates, "off");
        cnq_config();
        CHECK(!ps.on && !ps.why_off, "off: nothing");
    }

    printf("cnq_test: %d failures\n", fails);
    return fails != 0;
}
