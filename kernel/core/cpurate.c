/* The CPU's rating (the owner's, 2026-12-09: "a very short CPU benchmark on first boot", DOS-GL's GPU rating plan).
 * DOS-GL's CPURATE.EXE (RetroGPU's gl/build/exe; about 0.3 s: its transform and set-up, a software fill, a memory
 * copy; 100 = the owner's Ryzen 9) is run by GLOS, as a job in the system VM with nothing else of GLOS's started
 * yet, at the first start, and again when the CPU is another (its CPUID signature, or its clock 5% away) or the
 * shipped CPURATE.EXE is another (its size and CRC: a new reference, ref= its word); `glos cpu rerate` measures again.
 * The value is kept in GLOS.DAT (kind "cpurate", one record) with what it was measured on, and given to programs:
 * GLOS_STAT_SYSTEM's cpu_rating (API 2.21, libglos's glos_cpu_rating()) and GLOS_CPURATE=N in DOS's environment. */
#include <string.h>

#include "glos/bootinfo.h"
#include "agent.h"
#include "clock.h"
#include "cpurate.h"
#include "io.h"
#include "kapi.h"
#include "kcfg.h"
#include "kdata.h"
#include "kfile.h"
#include "kprintf.h"
#include "mm.h"
#include "sched.h"
#include "timer.h"
#include "vm.h"

static struct cpu_rating cur;           /* what programs are given */
static struct waitq wq = WAITQ("cpu rating");
static volatile u32 done_seq[8], done_code[8], done_n;  /* (the last jobs' ends: one may end before its post returns) */
static volatile u8 again;

static void cpuid(u32 leaf, u32 r[4])
{
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf));
}

/* The CPU's signature and name: CPUID's brand string where it has one (a Pentium 4, an Athlon and later), else its
   maker and family; "a 486 (no CPUID)" without CPUID. */
static void identify(struct cpu_rating *c)
{
    u32 r[4], max_ext, i, k;
    char *n = c->name;

    c->signature = 0;
    if (!vm.bi->cpuid_edx) {
        strcpy(n, "a 486 or earlier (no CPUID)");
        return;
    }
    cpuid(1, r);
    c->signature = r[0];
    cpuid(0x80000000u, r);
    max_ext = r[0];
    if (max_ext >= 0x80000004u && max_ext < 0x8000FFFFu) {
        for (i = 0; i < 3; i++) {
            cpuid(0x80000002u + i, r);
            memcpy(n + i * 16, r, 16);
        }
        n[47] = 0;
        for (i = 0; n[i] == ' '; i++) ;         /* (Intel pads it in front) */
        memmove(n, n + i, strlen(n + i) + 1);
        for (k = (u32)strlen(n); k && n[k - 1] == ' '; k--)
            n[k - 1] = 0;
        if (n[0])
            return;
    }
    cpuid(0, r);
    memcpy(n, &r[1], 4), memcpy(n + 4, &r[3], 4), memcpy(n + 8, &r[2], 4);
    n[12] = 0;
    ksnprintf(n + 12, sizeof c->name - 12, " family %u model %u", (c->signature >> 8) & 15, (c->signature >> 4) & 15);
}

/* The clock: the time stamp counter over a quarter second of the RTC's 1024 Hz ticks, the thread asleep meanwhile;
   0 with no TSC (a 486). */
static u32 measure_mhz(void)
{
    u32 t0, t1, f, lo0, hi0, lo1, hi1;
    u64 a, b;

    if (!(vm.bi->cpuid_edx & (1u << 4)))
        return 0;
    t0 = timer_ticks() + 1;
    thread_sleep_until(t0);
    f = irq_save();                             /* (the tick and the count read together) */
    __asm__ volatile("rdtsc" : "=a"(lo0), "=d"(hi0));
    t0 = timer_ticks();
    irq_restore(f);
    thread_sleep_until(t0 + 256);
    f = irq_save();
    __asm__ volatile("rdtsc" : "=a"(lo1), "=d"(hi1));
    t1 = timer_ticks();
    irq_restore(f);
    a = (u64)hi0 << 32 | lo0, b = (u64)hi1 << 32 | lo1;
    if (t1 - t0 < 256 || t1 - t0 > 4096)
        t1 = t0 + 256;
    /* MHz = counts / (ticks / 1024 s) / 10^6. The ticks actually between the two reads (2026-12-14: a late
       wake-up under load, a loaded devserver's bf6, counted its extra time as the same 250 ms: 331 MHz, then 350
       after a reboot, and the rating measured again). A quarter second's count fits in 32 bits up to 17 GHz; the
       kernel has no 64-bit division: (counts / ticks) * 1024 / 10^6, the counts a tick fitting 32 bits. */
    return (u32)((u32)(b - a) / (t1 - t0) * 1024u / 1000000u);
}

static u32 crc32(const u8 *p, u32 n)
{
    u32 c = 0xFFFFFFFFu, k;
    while (n--) {
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = c & 1 ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return ~c;
}

/* CPURATE.EXE's fingerprint ("size:crc"), or 0 if it isn't in GLOS's folder. */
static int exe_print(const char *exe, char *out, u32 room)
{
    u32 cap = 512 * 1024;
    u8 *buf = kmalloc(cap);
    int n;

    if (!buf)
        return -1;
    n = kfile_read(exe, buf, cap);
    if (n > 0)
        ksnprintf(out, room, "%u:%08x", (u32)n, crc32(buf, (u32)n));
    kfree(buf);
    return n > 0 ? 0 : -1;
}

static u32 field(const char *rec, const char *key, char *out, u32 room)
{
    const char *p = rec;
    u32 kn = (u32)strlen(key), i;
    while ((p = strstr(p, key)) != 0) {
        if ((p == rec || p[-1] == ' ') && p[kn] == '=') {
            p += kn + 1;
            for (i = 0; p[i] && p[i] != ' ' && i + 1 < room; i++)
                out[i] = p[i];
            out[i] = 0;
            return i;
        }
        p += kn;
    }
    if (room)
        out[0] = 0;
    return 0;
}

static u32 num(const char *s, int hex)
{
    u32 v = 0;
    for (; *s; s++) {
        u32 d = *s >= '0' && *s <= '9' ? (u32)(*s - '0') : hex && (*s | 32) >= 'a' && (*s | 32) <= 'f'
                ? (u32)((*s | 32) - 'a' + 10) : 99;
        if (d > (hex ? 15u : 9u))
            break;
        v = v * (hex ? 16 : 10) + d;
    }
    return v;
}

/* The kept record holds for this CPU and this CPURATE.EXE: 1. */
static int holds(const char *rec, const struct cpu_rating *c, const char *print)
{
    char v[40];
    u32 mhz;
    field(rec, "sig", v, sizeof v);
    if (num(v, 1) != c->signature)
        return 0;
    field(rec, "exe", v, sizeof v);
    if (strcmp(v, print))
        return 0;
    field(rec, "mhz", v, sizeof v);
    mhz = num(v, 0);
    return (mhz == 0 && c->mhz == 0) || (mhz && c->mhz && (mhz > c->mhz ? mhz - c->mhz : c->mhz - mhz) * 12 <= mhz);
                                                /* (within 8%: a measure's own spread; another CPU or its bus speed
                                                   changed, 300 -> 333 MHz, is 11%) */
}

static void job_done(u32 seq, u32 code)         /* (the VM thread's: noted, the runner woken) */
{
    u32 f = irq_save(), k = done_n++ & 7;
    done_seq[k] = seq, done_code[k] = code;
    thread_wake(&wq);
    irq_restore(f);
}

static int ended(u32 seq, u32 *code)            /* (interrupts off) */
{
    u32 i;
    for (i = 0; i < 8 && i < done_n; i++)
        if (done_seq[(done_n - 1 - i) & 7] == seq) {
            *code = done_code[(done_n - 1 - i) & 7];
            return 1;
        }
    return 0;
}

/* CPURATE.EXE run as a job, its line read from the file its output went to: 0, with c's rating and ref. */
static int measure(const char *home, struct cpu_rating *c)
{
    static struct krun run;
    char out[128], line[160], v[24];
    u32 seq, f, t0 = timer_ticks(), code = 0;
    int n, done;

    ksnprintf(out, sizeof out, "%s\\CPURATE.OUT", home);
    kfile_unlink(out);
    memset(&run, 0, sizeof run);
    run.size = sizeof run;
    run.flags = KRUN_DETACH;
    ksnprintf(run.command, sizeof run.command, "%s\\CPURATE.EXE > %s", home, out);
    if (agent_post_app(0, &run, &seq) != 0) {
        kprintf("GLOS-CPURATE error=queue\n");
        return -1;
    }
    f = irq_save();
    while (!(done = ended(seq, &code)) && (s32)(timer_ticks() - t0) < 120 * 1024)
        thread_wait(&wq, t0 + 120 * 1024);
    irq_restore(f);
    if (!done || code) {
        kprintf("GLOS-CPURATE error=%s code=%u\n", done ? "run" : "timeout", code);
        return -1;
    }
    n = kfile_read(out, line, sizeof line - 1);
    kfile_unlink(out);
    if (n <= 0)
        return -1;
    line[n] = 0;
    for (n = 0; line[n] && line[n] != '\r' && line[n] != '\n'; n++) ;
    line[n] = 0;
    if (strncmp(line, "CPURATE ", 8) || !(c->rating = num(line + 8, 0))) {
        kprintf("GLOS-CPURATE error=output line=\"%s\"\n", line);
        return -1;
    }
    field(line, "ref", c->ref, sizeof c->ref);
    field(line, "ms", v, sizeof v);
    kprintf("GLOS-CPURATE measured rating=%u ref=%s ms=%u cpu=\"%s\" mhz=%u\n", c->rating, c->ref, num(v, 0), c->name,
            c->mhz);
    return 0;
}

static void runner(void *arg)
{
    char home[80], exe[96], print[40], rec[KDATA_TEXT + 1], v[24];
    struct cpu_rating c;
    int first = 1;
    (void)arg;
    while (!kcfg_settled())                     /* (GLOS.DAT is read with GLOS.CFG; the agent starts nothing before) */
        thread_sleep_until(timer_ticks() + 64);
    agent_on_done(job_done);
    vm_glos_home(home, sizeof home);
    ksnprintf(exe, sizeof exe, "%s\\CPURATE.EXE", home);
    for (;;) {
        memset(&c, 0, sizeof c);
        identify(&c);
        c.mhz = measure_mhz();
        if (exe_print(exe, print, sizeof print) != 0) {
            if (first)
                kprintf("GLOS-CPURATE none: %s isn't there\n", exe);
        } else if (!again && kdata_count("cpurate") && kdata_get("cpurate", 0, rec, sizeof rec) >= 0
                   && holds(rec, &c, print)) {
            c.rating = num((field(rec, "rating", v, sizeof v), v), 0);
            field(rec, "ref", c.ref, sizeof c.ref);
            c.time = num((field(rec, "time", v, sizeof v), v), 0);
            cur = c;
            if (first)
                kprintf("GLOS-CPURATE kept rating=%u ref=%s cpu=\"%s\" mhz=%u\n", c.rating, c.ref, c.name, c.mhz);
        } else if (measure(home, &c) == 0) {
            c.time = clock_utc();
            ksnprintf(rec, sizeof rec, "rating=%u ref=%s sig=%08x mhz=%u exe=%s time=%u", c.rating, c.ref,
                      c.signature, c.mhz, print, c.time);
            if (kdata_count("cpurate"))
                kdata_set("cpurate", 0, rec);
            else
                kdata_add("cpurate", rec, 0);
            cur = c;
        }
        first = 0;
        again = 0;
        {
            u32 f = irq_save();
            while (!again)
                thread_block(&wq);
            irq_restore(f);
        }
    }
}

void cpurate_start(void)
{
    thread_create("cpurate", PRIO_NORMAL, runner, 0);
}

void cpurate_rerate(void)
{
    u32 f = irq_save();
    again = 1;
    thread_wake(&wq);
    irq_restore(f);
}

void cpurate_get(struct cpu_rating *c)
{
    u32 f = irq_save();
    *c = cur;
    irq_restore(f);
}
