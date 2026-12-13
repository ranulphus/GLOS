/* The CPU's performance counters for a measurement over SSH (DOS-GL's request with the owner's choice,
 * 2026-11-24: GLQuake on the P3's Radeon 7500 ~6% slower after a change, and only the counters can say whether
 * it is the instruction cache, the branch predictor or stalls).
 *
 *   glos pmc start EV0 [EV1] [os]   the two counters set to these events and zeroed
 *   glos pmc read                   GLOS-PMC ev0=.. c0=.. ev1=.. c1=.. tsc=.. (the counts and the TSC, hexadecimal)
 *   glos pmc stop                   both off
 *
 * Intel's P6 family alone (CPUID family 6: Pentium Pro, II, III, M; GenuineIntel): PERFEVTSEL0/1 (MSRs 186h,
 * 187h) and PERFCTR0/1 (C1h, C2h, 40 bits). An event is given in hexadecimal as its unit mask and event number,
 * UUEE (81: IFU_IFETCH_MISS; C0: INST_RETIRED; C5: BR_MISS_PRED_RETIRED; 79: CPU_CLK_UNHALTED). They count in
 * user mode (CPL > 0: DPMI programs, which run in ring 3, and the V86 machine) unless "os" is given, which adds
 * the kernel's ring 0. EVTSEL0's enable bit starts both. While they run CR4.PCE is set, so a program can read
 * them itself with RDPMC. They count for the whole PC (every thread, every program), not for one program.
 * Anything else (a Pentium 4, an AMD, a CPU without MSRs) is refused: a missing MSR would fault in ring 0.
 * From Intel's Software Developer's Manual (the P6 family's performance-monitoring MSRs). */
#include "arch.h"
#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "pmc.h"
#include "sched.h"

#define EVTSEL0 0x186
#define EVTSEL1 0x187
#define PERFCTR0 0xC1
#define PERFCTR1 0xC2
#define SEL_USR (1u << 16)
#define SEL_OS  (1u << 17)
#define SEL_EN  (1u << 22)
#define CR4_PCE (1u << 8)

static u32 ev[2], running;

static u64 rdmsr(u32 msr)
{
    u32 lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((u64)hi << 32) | lo;
}

static void wrmsr(u32 msr, u64 v)
{
    __asm__ volatile("wrmsr" :: "c"(msr), "a"((u32)v), "d"((u32)(v >> 32)));
}

static void cpuid(u32 leaf, u32 *a, u32 *b, u32 *c, u32 *d)
{
    __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf));
}

/* 0 if this CPU is a P6 with MSRs; else why not. */
static const char *p6(u32 cpuid_edx)
{
    u32 a, b, c, d;
    if (!cpuid_edx)
        return "no CPUID";
    if (!(cpuid_edx & (1u << 5)))
        return "no MSRs";
    cpuid(0, &a, &b, &c, &d);
    if (b != 0x756E6547u || d != 0x49656E69u || c != 0x6C65746Eu)      /* "GenuineIntel" */
        return "not an Intel CPU (only Intel's P6 family is known)";
    cpuid(1, &a, &b, &c, &d);
    if (((a >> 8) & 0x0F) != 6)
        return "not a P6-family CPU (a Pentium Pro, II, III or M)";
    return 0;
}

const char *pmc_start(u32 cpuid_edx, u32 ev0, u32 ev1, int os)
{
    const char *why = p6(cpuid_edx);
    u32 f, mode = SEL_USR | (os ? SEL_OS : 0);
    if (why)
        return why;
    f = irq_save();
    wrmsr(EVTSEL0, 0);                          /* (both stopped while they are set) */
    wrmsr(EVTSEL1, (ev1 & 0xFFFF) | mode);
    wrmsr(PERFCTR0, 0);
    wrmsr(PERFCTR1, 0);
    wrmsr(EVTSEL0, (ev0 & 0xFFFF) | mode | SEL_EN);
    if (cpu_has_cr4)
        cpu_set_cr4(CR4_PCE, 0);
    ev[0] = ev0 & 0xFFFF, ev[1] = ev1 & 0xFFFF, running = 1;
    irq_restore(f);
    kprintf("GLOS-PMC start ev0=%x ev1=%x os=%d\n", ev[0], ev[1], os);
    return 0;
}

const char *pmc_read(u32 cpuid_edx, char *out, u32 room)
{
    const char *why = p6(cpuid_edx);
    u64 c0, c1, t;
    u32 f;
    if (why)
        return why;
    f = irq_save();
    c0 = rdmsr(PERFCTR0) & 0xFFFFFFFFFFull;
    c1 = rdmsr(PERFCTR1) & 0xFFFFFFFFFFull;
    t = rdtsc();
    irq_restore(f);
    ksnprintf(out, room, "GLOS-PMC ev0=%x c0=%02x%08x ev1=%x c1=%02x%08x tsc=%08x%08x running=%u\n", ev[0],
              (u32)(c0 >> 32), (u32)c0, ev[1], (u32)(c1 >> 32), (u32)c1, (u32)(t >> 32), (u32)t, running);
    return 0;
}

const char *pmc_stop(u32 cpuid_edx)
{
    const char *why = p6(cpuid_edx);
    u32 f;
    if (why)
        return why;
    f = irq_save();
    wrmsr(EVTSEL0, 0);
    wrmsr(EVTSEL1, 0);
    if (cpu_has_cr4)
        cpu_set_cr4(0, CR4_PCE);
    running = 0;
    irq_restore(f);
    kprintf("GLOS-PMC stop\n");
    return 0;
}

/* ---- glos pmc prof (pmc.h) */
struct prof_bucket { u64 cyc; u32 n; };
/* The buckets, ~80 KB, taken from the heap the first time profiling is turned on and kept: in the kernel's image
   they took 20 of its 768 pages (docs: the image's one page table; 2026-12-14, 771 pages with windowed GL on top).
   Every adder runs only while prof_on, which is set only once they exist. */
static const u8 int_vecs[] = { 0x10, 0x13, 0x15, 0x16, 0x1A, 0x21, 0x2F, 0x33, 0x08, 0x1C, 0x28, 0x4B, 0x67 };
#define INT_VN (sizeof int_vecs)            /* (and one more: every other vector, AH its number's) */
struct prof_tables {
    struct prof_bucket vec[3][256], slot[PS_N];
    struct prof_bucket port[2][0x401];          /* (in, out; 400h: every port above 3FFh) */
    struct prof_bucket intr[INT_VN + 1][256];
};
static struct prof_tables *pt;
#define prof_vec  (pt->vec)
#define prof_slot (pt->slot)
#define prof_port (pt->port)
#define prof_int  (pt->intr)

void prof_int_add(u32 vec, u32 ah, u64 cycles)
{
    u32 i;

    for (i = 0; i < INT_VN && int_vecs[i] != (u8)vec; i++)
        ;
    if (i == INT_VN)
        ah = vec & 0xFF;
    prof_int[i][ah & 0xFF].cyc += cycles;
    prof_int[i][ah & 0xFF].n++;
}
static const char *const slot_name[PS_N] = { "cmos-c", "sched_tick", "sched_watch", "tick_hook", "rtc_tick",
    "vkbc_tick", "int15_tick", "joy_tick", "agent_vm_tick", "midi_tick", "mixer_tick", "softfm", "vm_lines_tick", "app_tick",
    "vm_kick", "watchdog", "vm_user_entry", "eoi", "kprintf_pump", "sched_trap_exit", "back_to_user", "espfix", "dr-kill_window",
    "dr-app_cur", "dr-app_force", "dr-vm_work_turn", "dr-gdbp_return", "dr-vpic", "dr-tail",
    "gp-other", "gp-cli", "gp-sti", "gp-pushf", "gp-popf", "gp-int", "gp-iret", "gp-hlt", "gp-in", "gp-out", "gp-ins",
    "gp-outs", "gp-priv",
    "irq0", "irq1", "irq2", "irq3", "irq4", "irq5", "irq6", "irq7", "irq8", "irq9", "irq10", "irq11", "irq12",
    "irq13", "irq14", "irq15" };
volatile u32 prof_on;
static u64 prof_since, prof_until;

u64 prof_tsc(void)
{
    u32 lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((u64)hi << 32) | lo;
}

void prof_vec_add(u32 origin, u32 vec, u64 cycles)
{
    prof_vec[origin][vec & 255].cyc += cycles;
    prof_vec[origin][vec & 255].n++;
}

void prof_port_add(u32 port, int out, u64 cycles)
{
    struct prof_bucket *b = &prof_port[out != 0][port < 0x400 ? port : 0x400];

    b->cyc += cycles;
    b->n++;
}

void prof_slot_add(u32 slot, u64 cycles)
{
    prof_slot[slot].cyc += cycles;
    prof_slot[slot].n++;
}

const char *prof_ctl(u32 cpuid_edx, int on)
{
    if (!(cpuid_edx & (1u << 4)))
        return "no time-stamp counter";
    prof_on = 0;
    if (!pt && on && !(pt = kmalloc(sizeof *pt)))
        return "no memory for its tables";
    if (pt)
        memset(pt, 0, sizeof *pt);
    prof_since = prof_tsc();
    prof_until = 0;
    sched_prof_reset();
    prof_on = (u32)on;
    return 0;
}

static u32 hex64(char *o, u32 room, u64 v)
{
    return (u32)ksnprintf(o, room, "%x%08x", (u32)(v >> 32), (u32)v);
}

/* Line *at: 0 the header (the TSC's span), then each bucket with traps in it, then the slots. */
u32 prof_dump(char *out, u32 room, u32 *at)
{
    u32 i = *at, n;
    if (i == 0) {
        if (!prof_until)
            prof_until = prof_tsc();
        n = (u32)ksnprintf(out, room, "GLOS-PROF on=%u span=", prof_on);
        n += hex64(out + n, room - n, prof_until - prof_since);
        n += (u32)ksnprintf(out + n, room - n, "\n");
        *at = 1;
        return n;
    }
    if (!pt)                                    /* (never turned on: the header alone) */
        return 0;
    for (i = *at - 1; i < 3 * 256; i++) {
        struct prof_bucket *b = &prof_vec[i / 256][i % 256];
        if (!b->n)
            continue;
        n = (u32)ksnprintf(out, room, "GLOS-PROF from=%s vec=%02x n=%u cyc=", (const char *[]){ "kernel", "v86", "pm" }[i / 256],
                           i % 256, b->n);
        n += hex64(out + n, room - n, b->cyc);
        n += (u32)ksnprintf(out + n, room - n, "\n");
        *at = i + 2;
        return n;
    }
    for (i = *at - 1 >= 3 * 256 ? (*at - 1) - 3 * 256 : 0; i < PS_N; i++) {
        if (!prof_slot[i].n)
            continue;
        n = (u32)ksnprintf(out, room, "GLOS-PROF slot=%s n=%u cyc=", slot_name[i], prof_slot[i].n);
        n += hex64(out + n, room - n, prof_slot[i].cyc);
        n += (u32)ksnprintf(out + n, room - n, "\n");
        *at = 3 * 256 + i + 2;
        return n;
    }
    for (i = *at - 1 >= 3 * 256 + PS_N ? (*at - 1) - 3 * 256 - PS_N : 0; i < 2 * 0x401; i++) {
        struct prof_bucket *b = &prof_port[i / 0x401][i % 0x401];

        if (!b->n)
            continue;
        n = (u32)ksnprintf(out, room, "GLOS-PROF port=%03x way=%s n=%u cyc=", i % 0x401, i / 0x401 ? "out" : "in", b->n);
        n += hex64(out + n, room - n, b->cyc);
        n += (u32)ksnprintf(out + n, room - n, "\n");
        *at = 3 * 256 + PS_N + i + 2;
        return n;
    }
    {
        u32 base = 3 * 256 + PS_N + 2 * 0x401, nb = (INT_VN + 1) * 256;

        for (i = *at - 1 >= base ? (*at - 1) - base : 0; i < nb; i++) {
            struct prof_bucket *b = &prof_int[i / 256][i % 256];

            if (!b->n)
                continue;
            if (i / 256 < INT_VN)
                n = (u32)ksnprintf(out, room, "GLOS-PROF int=%02x ah=%02x n=%u cyc=", int_vecs[i / 256], i % 256, b->n);
            else
                n = (u32)ksnprintf(out, room, "GLOS-PROF int=%02x n=%u cyc=", i % 256, b->n);
            n += hex64(out + n, room - n, b->cyc);
            n += (u32)ksnprintf(out + n, room - n, "\n");
            *at = base + i + 2;
            return n;
        }
    }
    return 0;
}
