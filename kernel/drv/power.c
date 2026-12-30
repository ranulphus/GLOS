/* The CPU's power management as GLOS finds it (docs/v1-route.md, CPU power management, step 2's survey before
 * steps 2 and 3: the owner's "Survey first, then ACPI", 2026-12-21). Read-only throughout: nothing here writes an
 * MSR, an ACPI register or the tables; `glos power` and a GLOS-POWER line at the start say what there is.
 *
 * The CPU (CPUID; MSRs through try_rdmsr, a #GP a failed read):
 *   - its halt: HLT is C1 everywhere; MONITOR/MWAIT (leaf 1's ECX bit 3) and leaf 5's sub-states per C-state;
 *   - C1E, the enhanced halt (a lower clock and voltage when the cores halt), where it can be read: Intel's Core 2
 *     and later in MSR_POWER_CTL (1FCh) bit 1 (the SDM's model-specific tables); AMD's family 0Fh (revision F on)
 *     and later in the Interrupt Pending MSR (C001_0055h), bit 28 C1eOnCmpHalt, bit 27 SmiOnCmpHalt (the BIOS's to
 *     set; while in it the TSC and the local APIC timer stop: GLOS's clocks by the TSC would stand still). Intel's
 *     Pentium 4 (Prescott) and Pentium D have it only by the BIOS, nothing GLOS can read: "bios";
 *   - the TSC: invariant (8000_0007h EDX bit 8: runs on in every C-state), else it may stop or slow when idle.
 * ACPI (the tables the BIOS left, found as ACPI 1.0's specification says, without an AML interpreter):
 *   - the RSDP in the EBDA's first KB or E0000h-FFFFFh (16-byte steps, its checksum), the RSDT's tables listed;
 *   - the FADT's: SCI, SMI_CMD and ACPI_ENABLE, SCI_EN now (PM1a_CNT bit 0: 1, ACPI's mode; 0, the BIOS's legacy
 *     mode), the PM1, PM2 and PM timer blocks, the timer's width (TMR_VAL_EXT) and whether it ticks (two reads),
 *     C2's and C3's latencies (over 100 and 1000 microseconds: not to be used, as the specification says);
 *   - the MADT's processors (local APICs enabled);
 *   - each processor's P_BLK (the DSDT's and SSDTs' Processor() objects, found by their opcode): P_LVL2 at +4,
 *     P_LVL3 at +5, the ports a read of which enters C2 and C3 (step 3's);
 *   - \_S5's SLP_TYP values (the package after "_S5_"): what PM1_CNT takes to turn the PC off (step 3's). */
#include <string.h>

#include "arch.h"
#include "ata.h"
#include "ide.h"
#include "io.h"
#include "cnq.h"
#include "k8pstate.h"
#include "kcfg.h"
#include "kprintf.h"
#include "mm.h"
#include "agent.h"
#include "ndm.h"
#include "power.h"
#include "powermath.h"
#include "sched.h"
#include "vdos.h"
#include "vm.h"

static struct power_info pw;
static int surveyed;
u16 power_c2_port;
u32 power_c2_entries;
u16 power_c3_port;                              /* [power] idle = c3 and C3 there: P_LVL3's port, else 0 */
u32 power_c3_entries, power_c3_demoted, power_c3_waived;
static u16 c3_pm2, c3_sts;                      /* PM2_CNT (ARB_DIS, bit 0) and PM1a_STS (BM_STS, bit 4) */
volatile u64 power_tsc_adj;
u32 power_deep_measured, power_deep_lost_n;
u64 power_deep_lost;

static void cpuid(u32 leaf, u32 r[4])
{
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(0));
}

static int has_cpuid(void)                      /* (EFLAGS.ID can be toggled: a 486 without it has none) */
{
    u32 a, b;
    __asm__ volatile("pushfl; pushfl; popl %0; movl %0, %1; xorl $0x200000, %0; pushl %0; popfl; pushfl; popl %0;"
                     " popfl" : "=&r"(a), "=&r"(b));
    return ((a ^ b) & 0x200000) != 0;
}

static int msr(u32 n, u32 v[2])
{
    u32 f = irq_save(), r = try_rdmsr(n, v);
    irq_restore(f);
    return r == 0;
}

static void survey_cpu(void)
{
    u32 r[4], max, max_ext = 0, fam, mod, v[2];
    char vend[13];
    pw.c1e = POWER_C1E_NONE;
    if (!has_cpuid()) {
        pw.cpu_known = 0;
        return;
    }
    cpuid(0, r);
    max = r[0];
    memcpy(vend, &r[1], 4), memcpy(vend + 4, &r[3], 4), memcpy(vend + 8, &r[2], 4), vend[12] = 0;
    pw.vendor = !strcmp(vend, "GenuineIntel") ? POWER_INTEL : !strcmp(vend, "AuthenticAMD") ? POWER_AMD : POWER_OTHER;
    cpuid(1, r);
    pw.has_tsc = (u8)((r[3] >> 4) & 1);
    fam = (r[0] >> 8) & 0xF, mod = (r[0] >> 4) & 0xF;
    pw.family = fam == 15 ? fam + ((r[0] >> 20) & 0xFF) : fam;
    pw.model = fam == 15 || (fam == 6 && pw.vendor == POWER_INTEL) ? mod | ((r[0] >> 12) & 0xF0) : mod;
    pw.stepping = r[0] & 0xF;
    pw.cpu_known = 1;
    pw.mwait = (r[2] >> 3) & 1;
    if (pw.mwait && max >= 5) {
        cpuid(5, r);
        pw.mwait_states = r[3];                 /* (sub-states of C0 to C7, a nibble each) */
    }
    cpuid(0x80000000u, r);
    if (r[0] >= 0x80000000u && r[0] < 0x8000FFFFu)
        max_ext = r[0];
    if (max_ext >= 0x80000007u) {
        cpuid(0x80000007u, r);
        pw.tsc_invariant = (r[3] >> 8) & 1;
        pw.apm_edx = r[3];                      /* (bit 1 FID control, bit 2 VID control: AMD's P-states) */
    }
    if (pw.vendor == POWER_INTEL && pw.family == 6 && pw.model >= 0x0F) {     /* Core 2 and later */
        pw.c1e = msr(0x1FC, v) ? (v[0] & 2 ? POWER_C1E_ON : POWER_C1E_OFF) : POWER_C1E_UNREAD;
        pw.c1e_msr = 0x1FC;
    } else if (pw.vendor == POWER_INTEL && pw.family == 15 && pw.model >= 3) {
        pw.c1e = POWER_C1E_BIOS;                /* (Prescott, Pentium D: the BIOS's alone) */
    } else if (pw.vendor == POWER_AMD && pw.family >= 15) {
        pw.c1e_msr = 0xC0010055u;
        if (msr(0xC0010055u, v)) {
            pw.c1e = v[0] & (1u << 28) ? POWER_C1E_ON : POWER_C1E_OFF;
            pw.c1e_smi = (v[0] >> 27) & 1;
        } else
            pw.c1e = POWER_C1E_UNREAD;
    }
    if (pw.vendor == POWER_AMD && pw.family == 15) {          /* (K8: its FID/VID registers, read only) */
        pw.k8 = 1;
        if (msr(K8_MSR_FIDVID_STATUS, v))
            pw.k8_fidvid = 1, pw.fidvid_lo = v[0], pw.fidvid_hi = v[1];
    }
}

/* ---- ACPI's tables, read a page at a time (kmap) */

static int phys_read(u32 phys, void *out, u32 n)
{
    u8 *o = out;
    while (n) {
        u32 off = phys & 0xFFF, k = 4096 - off < n ? 4096 - off : n;
        u8 *p = kmap(phys & ~0xFFFu);
        if (!p)
            return -1;
        memcpy(o, p + off, k);
        kunmap(p);
        phys += k, o += k, n -= k;
    }
    return 0;
}

static u32 rd32(const u8 *p) { return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

static int sum_ok(u32 phys, u32 len)            /* a table's bytes add up to 0 */
{
    u8 b[256], s = 0;
    u32 i, k;
    while (len) {
        k = len < sizeof b ? len : sizeof b;
        if (phys_read(phys, b, k))
            return 0;
        for (i = 0; i < k; i++)
            s = (u8)(s + b[i]);
        phys += k, len -= k;
    }
    return s == 0;
}

static u32 find_rsdp_in(u32 from, u32 len)
{
    static u8 b[4096];                          /* (once, at the start: not on a thread's stack) */
    u32 at, i;
    for (at = from; at < from + len; at += sizeof b) {
        u32 k = from + len - at < sizeof b ? from + len - at : sizeof b;
        if (phys_read(at, b, k))
            return 0;
        for (i = 0; i + 20 <= k; i += 16)
            if (!memcmp(b + i, "RSD PTR ", 8) && sum_ok(at + i, 20))
                return at + i;
    }
    return 0;
}

static int name_char(u8 c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

/* One AML Processor() object at p (ExtOpPrefix 5Bh, ProcessorOp 83h; at least 48 bytes there): its P_BLK. */
static int processor_at(const u8 *p, u32 *pblk, u32 *len)
{
    u32 i = 2, k;
    i += 1 + (p[i] >> 6);                       /* (PkgLength: its lead byte, and 0 to 3 more) */
    if (p[i] == '\\')
        i++;
    while (p[i] == '^')
        i++;
    if (p[i] == 0x2E)                           /* (DualNamePrefix: two segments; MultiNamePrefix: its count) */
        k = 2, i++;
    else if (p[i] == 0x2F)
        k = p[i + 1], i += 2;
    else
        k = 1;
    if (k == 0 || k > 4)
        return 0;
    for (; k; k--, i += 4)
        if (!name_char(p[i]) || !name_char(p[i + 1]) || !name_char(p[i + 2]) || !name_char(p[i + 3]))
            return 0;
    *pblk = rd32(p + i + 1);                    /* (ProcID, then PblkAddr, then PblkLen) */
    *len = p[i + 5];
    return *len == 0 || *len == 6;
}

/* \_S5's package: SLP_TYPa and SLP_TYPb (BytePrefix 0Ah and a byte, or Zero, One). At p, "_S5_". */
static int s5_at(const u8 *p, u32 *a, u32 *b)
{
    u32 i = 4, v[2], n;
    if (p[i] != 0x12)                           /* PackageOp */
        return 0;
    i++;
    i += 1 + (p[i] >> 6);
    i++;                                        /* (NumElements) */
    for (n = 0; n < 2; n++) {
        if (p[i] == 0x0A)
            v[n] = p[i + 1], i += 2;
        else if (p[i] <= 1)
            v[n] = p[i], i++;
        else
            return 0;
        if (v[n] > 7)
            return 0;
    }
    *a = v[0], *b = v[1];
    return 1;
}

/* An AML table's body (the DSDT, an SSDT) read in pieces, each with 64 bytes more for what a match needs. */
static void scan_aml(u32 phys, u32 len)
{
    static u8 b[4096 + 64];
    u32 at, i, k, pb, pl, sa, sb;
    if (len > 0x100000)
        len = 0x100000;
    for (at = 36; at < len; at += 4096) {
        k = len - at < 4096 + 64 ? len - at : 4096 + 64;
        if (phys_read(phys + at, b, k))
            return;
        for (i = 0; i + 1 < k && i < 4096; i++) {
            if (b[i] == 0x5B && b[i + 1] == 0x83 && i + 48 <= k && processor_at(b + i, &pb, &pl)) {
                if (!pw.cpus_aml++)
                    pw.p_blk = pb, pw.p_blk_len = pl;
            } else if (b[i] == '_' && i + 16 <= k && !memcmp(b + i, "_S5_", 4) && !pw.s5 && s5_at(b + i, &sa, &sb)) {
                pw.s5 = 1, pw.slp_typ_a = (u8)sa, pw.slp_typ_b = (u8)sb;
            } else if (b[i] == '_' && i + 4 <= k && !memcmp(b + i, "_PSS", 4) && pw.k8 && pw.pss_cands < 4) {
                pw.pss_at[pw.pss_cands++] = phys + at + i;  /* (read after the scan: a package outgrows the 64) */
            }
        }
    }
}

static void survey_fadt(u32 phys, u32 len)
{
    u8 f[116];
    u32 dsdt;
    memset(f, 0, sizeof f);
    if (phys_read(phys, f, len < sizeof f ? len : sizeof f))
        return;
    pw.fadt = 1;
    dsdt = rd32(f + 40);
    pw.sci = f[46] | f[47] << 8;
    pw.smi_cmd = rd32(f + 48), pw.acpi_enable = f[52];
    pw.pm1a_evt = rd32(f + 56), pw.pm1a_cnt = rd32(f + 64), pw.pm1b_cnt = rd32(f + 68), pw.pm2_cnt = rd32(f + 72);
    pw.pm_tmr = rd32(f + 76);
    kprintf("GLOS-POWER fadt len=%u evt=%x/%x cnt=%x/%x pm2=%x tmr=%x gpe=%x/%x lens=%u/%u/%u/%u\n", len,
            rd32(f + 56), rd32(f + 60), rd32(f + 64), rd32(f + 68), rd32(f + 72), rd32(f + 76), rd32(f + 80),
            rd32(f + 84), f[88], f[89], f[90], f[91]);
    pw.p_lvl2_lat = f[96] | f[97] << 8, pw.p_lvl3_lat = f[98] | f[99] << 8;
    pw.flags = len >= 116 ? rd32(f + 112) : 0;
    if (pw.pm1a_cnt && pw.pm1a_cnt < 0x10000)
        pw.sci_en = inw((u16)pw.pm1a_cnt) & 1;
    if (pw.pm_tmr && pw.pm_tmr < 0x10000) {    /* (two reads some 2 ms apart, by port 80h's microsecond reads:
                                                   the kernel's tick may not run yet) */
        u32 t0 = inl((u16)pw.pm_tmr), t1, w;
        for (w = 0; w < 2000; w++)
            inb(0x80);
        t1 = inl((u16)pw.pm_tmr);
        pw.pm_tmr_ticks = t1 != t0;
    }
    if (dsdt) {
        u8 h[8];
        if (!phys_read(dsdt, h, 8) && !memcmp(h, "DSDT", 4))
            scan_aml(dsdt, rd32(h + 4));
    }
}

static void survey_madt(u32 phys, u32 len)
{
    u8 b[256];
    u32 at = 44, k;
    if (len > 4096)
        len = 4096;
    while (at + 2 <= len) {
        if (phys_read(phys + at, b, 2) || b[1] < 2)
            return;
        k = b[1];
        if (b[0] == 0 && k >= 8 && !phys_read(phys + at, b, 8) && (b[4] & 1))
            pw.madt_cpus++;
        at += k;
    }
}

/* Each "_PSS" the scan saw (K8s only): a Name() of a plain package is read (the first, kept: a dual core's two are
   the same, BKDG 10.5.2), a Method() counted (its states need an AML interpreter, which GLOS hasn't). */
static void survey_pss(void)
{
    static u8 b[8 + 384];
    u32 c, j;
    for (c = 0; c < pw.pss_cands; c++) {
        if (phys_read(pw.pss_at[c] - 8, b, sizeof b))
            continue;
        if (b[7] == 0x08) {                     /* NameOp */
            pw.pss_named++;
            if (!pw.pss_n) {
                int n = k8_aml_pss(b + 8, sizeof b - 8, pw.pss, K8_PSS_MAX);
                pw.pss_n = (u8)(n > 0 ? n : 0);
            }
            continue;
        }
        for (j = 1; j <= 4; j++)                /* MethodOp, its PkgLength's j bytes, the name */
            if (b[8 - 1 - j] == 0x14 && (u32)(b[8 - j] >> 6) == j - 1) {
                pw.pss_methods++;
                break;
            }
    }
}

/* AMD PowerNow!'s PSB (BKDG 10.8): "AMDK7PNOW!" on a 16-byte boundary in F0000h-FFFFFh, then its version. */
static void survey_psb(void)
{
    static u8 b[4096];
    u32 at, i;
    for (at = 0xF0000; at < 0x100000; at += 4096) {
        if (phys_read(at, b, sizeof b))
            return;
        for (i = 0; i + 11 <= sizeof b; i += 16)
            if (!memcmp(b + i, "AMDK7PNOW!", 10)) {
                pw.psb_at = at + i, pw.psb_ver = b[i + 10];
                return;
            }
    }
}

static void survey_acpi(void)
{
    u8 r[36], h[8];
    u32 ebda = 0, rsdt, len, i, n;
    if (phys_read(0x40E, h, 2) == 0)
        ebda = ((u32)h[0] | (u32)h[1] << 8) << 4;
    pw.rsdp = ebda >= 0x80000 && ebda < 0xA0000 ? find_rsdp_in(ebda, 1024) : 0;
    if (!pw.rsdp)
        pw.rsdp = find_rsdp_in(0xE0000, 0x20000);
    if (!pw.rsdp || phys_read(pw.rsdp, r, 20))
        return;
    pw.acpi_rev = r[15];
    memcpy(pw.oem, r + 9, 6);
    pw.oem[6] = 0;
    rsdt = rd32(r + 16);
    if (!rsdt || phys_read(rsdt, h, 8) || memcmp(h, "RSDT", 4) || (len = rd32(h + 4)) < 36 || len > 4096
        || !sum_ok(rsdt, len))
        return;
    pw.rsdt = rsdt;
    n = (len - 36) / 4;
    for (i = 0; i < n && i < POWER_TABLES; i++) {
        u8 e[4];
        u32 t;
        if (phys_read(rsdt + 36 + i * 4, e, 4) || !(t = rd32(e)) || phys_read(t, h, 8))
            continue;
        memcpy(pw.tables[pw.ntables++], h, 4);
        len = rd32(h + 4);
        if (!memcmp(h, "FACP", 4))
            survey_fadt(t, len);
        else if (!memcmp(h, "APIC", 4))
            survey_madt(t, len);
        else if (!memcmp(h, "SSDT", 4))
            scan_aml(t, len);
    }
    survey_pss();
}

static u32 pm_mask(void) { return pw.flags & 0x100 ? 0xFFFFFFFFu : 0xFFFFFFu; }   /* TMR_VAL_EXT: 32 bits */

static int pm_ok(void) { return pw.pm_tmr && pw.pm_tmr < 0x10000 && pw.pm_tmr_ticks; }

/* The PM timer, read so that a glitch can't pass (the PIIX4's erratum: a read as the count's carry ripples may be
   off; 86Box's bf6 read a tick back, 12-24): three reads, the middle one once they're in order, as Linux's
   acpi_pm_read_verified. */
static u32 pm_read(void)
{
    u32 v1, v2, v3, k, mask = pm_mask();
    u16 port = (u16)pw.pm_tmr;
    for (k = 0; k < 8; k++) {
        v1 = inl(port) & mask;
        v2 = inl(port) & mask;
        v3 = inl(port) & mask;
        if (!((v1 > v2 && v1 < v3) || (v2 > v3 && v1 < v3) || (v1 > v2 && v2 > v3)))
            break;
    }
    return v2;
}

/* b - a on the timer, as a count forward: a step back (a glitch the reads let through) is none, not a wrap's
   4.7 s */
static u32 pm_since(u32 a, u32 b)
{
    u32 mask = pm_mask(), d = (b - a) & mask;
    return d > (mask >> 1) ? 0 : d;
}

/* The TSC's rate by the PM timer: 20 ms of its ticks (interrupts on between the two reads of both, which are taken
   together: an interrupt in the middle counts in both). */
static void tsc_calibrate(void)
{
    u32 f, pm0, pm = 0, el = 0, k, mask = pm_mask();
    u64 t0, t1;
    if (!pw.has_tsc || !pm_ok()) {
        if (pw.pm_tmr)
            kprintf("GLOS-POWER tsc=unmeasured why=%s\n", !pw.has_tsc ? "no-tsc" : "pm-timer");
        return;
    }
    f = irq_save();
    pm0 = pm_read();
    t0 = rdtsc();
    irq_restore(f);
    for (k = 0; el < POWER_PM_HZ / 50 && k < 20000000u; k++) {
        pm = inl((u16)pw.pm_tmr) & mask;
        el = pm_since(pm0, pm);
    }
    f = irq_save();
    t1 = rdtsc();
    pm = pm_read();
    irq_restore(f);
    el = pm_since(pm0, pm);
    pw.tsc_q16 = el >= POWER_PM_HZ / 100 ? power_tsc_q16(t1 - t0, el) : 0;   /* (10 ms at least of the 20) */
    if (!pw.tsc_q16)
        kprintf("GLOS-POWER tsc=unmeasured why=%s pm_ticks=%u reads=%u tsc_hi=%u tsc_lo=%u\n",
                el < POWER_PM_HZ / 100 ? "short" : "rate", el, k, (u32)((t1 - t0) >> 32), (u32)(t1 - t0));
}

void power_survey(void)
{
    if (surveyed)
        return;
    memset(&pw, 0, sizeof pw);
    survey_cpu();
    survey_acpi();
    if (pw.k8)
        survey_psb();
    tsc_calibrate();
    surveyed = 1;
    kprintf("GLOS-POWER cpu=%s c1e=%s tsc=%s mwait=%u acpi=%s pm_tmr=%x/%s c2=%s c3=%s s5=%s\n",
            !pw.cpu_known ? "none" : pw.vendor == POWER_INTEL ? "intel" : pw.vendor == POWER_AMD ? "amd" : "other",
            power_c1e_word(pw.c1e), pw.tsc_invariant ? "invariant" : "varies", pw.mwait,
            pw.rsdp ? (pw.fadt ? "yes" : "no-fadt") : "no", pw.pm_tmr, pw.pm_tmr_ticks ? "ticks" : "still",
            power_c2_word(&pw), power_c3_word(&pw), pw.s5 ? "found" : "none");
    if (pw.k8)
        kprintf("GLOS-POWER k8 control=%u fidvid=%s%08x%08x pss=%u named=%u methods=%u psb=%x\n", (pw.apm_edx >> 1) & 3,
                pw.k8_fidvid ? "" : "unread:", pw.fidvid_hi, pw.fidvid_lo, pw.pss_n, pw.pss_named, pw.pss_methods,
                pw.psb_at);
    if (pw.tsc_q16)
        kprintf("GLOS-POWER tsc per_pm_tick=%u.%03u mhz=%u\n", pw.tsc_q16 >> 16, ((pw.tsc_q16 & 0xFFFF) * 1000) >> 16,
                (u32)(((u64)pw.tsc_q16 * POWER_PM_HZ) >> 16) / 1000000u);   /* (u32 / u32 after the cast) */
}

/* Around an idle that may stop the TSC: the PM timer and the TSC read together on the way in and out (interrupts
   off), and what the TSC missed added to the kernel's (power_tsc_adj). An idle in which the TSC ran (C1, C2, an
   emulator's) adds nothing: power_tsc_lost's floor. */
static u32 deep_pm0;
static u64 deep_t0;

/* (Nested: a C3 inside a P-state's low time, pstate.c's, is the outer one's; only the outermost measures. Each
   with interrupts off.) */
static u32 deep_depth;

static u32 deep_pm_last;
static u64 deep_pm_acc;                         /* (the PM ticks since the outermost enter, summed past its wraps) */

void power_deep_enter(void)
{
    if (!pw.tsc_q16 || deep_depth++)
        return;
    deep_pm0 = deep_pm_last = pm_read();
    deep_pm_acc = 0;
    deep_t0 = rdtsc();
}

/* (12-30) A deep time's PM ticks summed so far: called at least every 4.68 s while it lasts (the 24-bit timer's wrap;
   cnq.c's policy every ~100 ms), else a long one (a P-state's low time) would lose whole wraps. */
void power_deep_tick(void)
{
    u32 f, now;
    if (!pw.tsc_q16 || !deep_depth)
        return;
    f = irq_save();
    if (deep_depth) {
        now = pm_read();
        deep_pm_acc += pm_since(deep_pm_last, now);
        deep_pm_last = now;
    }
    irq_restore(f);
}

void power_deep_leave(void)
{
    u64 t1, lost;
    u32 pm1;
    if (!pw.tsc_q16 || !deep_depth || --deep_depth)
        return;
    t1 = rdtsc();
    pm1 = pm_read();
    deep_pm_acc += pm_since(deep_pm_last, pm1);
    lost = power_tsc_lost64(deep_pm_acc, t1 - deep_t0, pw.tsc_q16);
    power_deep_measured++;
    if (lost) {
        power_tsc_adj += lost;
        power_deep_lost += lost;
        power_deep_lost_n++;
    }
}

/* A wait of us microseconds by the PM timer (pstate.c's VST and IRT, which the TSC can't time: its rate changes with
   the P-state); 0 if there is no ticking PM timer. */
int power_pm_wait_us(u32 us)
{
    u32 t0, ticks;
    if (!pm_ok())
        return 0;
    ticks = power_div64((u64)us * POWER_PM_HZ + 999999u, 1000000u) + 1;     /* (no libgcc: no u64 division) */
    t0 = pm_read();
    while (pm_since(t0, pm_read()) < ticks)
        ;
    return 1;
}

/* (the owner's 2026-12-24: "Only while no DOS program runs") A TSC-stopping idle only while no program but GLOS's
   own apps runs: no job of DOS's (a DOS program, DOS-GL's, a kind-3 app: agent_dos_busy), no machine's job. A DOS
   program's RDTSC is the CPU's, which such an idle stops. */
int power_deep_allowed(const char **why)
{
    const char *w = agent_dos_busy() ? "program" : ndm_dos_busy() ? "machine" : 0;
    if (why)
        *why = w;
    return !w;
}

/* [power] idle, once GLOS.CFG is read (kernel/core/config.c's apply_read: the file comes after the survey, which
   runs as GLOS starts). C2 when asked for and the PC has it: off by default, the owner's 2026-12-21. Once a
   start (CFG_RESTART). */
void power_config(void)
{
    static int done;
    char v[8] = "";
    if (done || !surveyed)
        return;
    done = 1;
    kcfg_get("power", "idle", v, sizeof v);
    if ((!strcmp(v, "c2") || !strcmp(v, "c3")) && !strcmp(power_c2_word(&pw), "yes") && pw.p_blk + 4 < 0x10000)
        power_c2_port = (u16)(pw.p_blk + 4);    /* (c3: C2 too, for when C3 waits: a program, a bus master) */
    if (!strcmp(v, "c3")) {
        /* (C3, the owner's 2026-12-24 order: the PM timer as the clock first, then C3, only while no DOS program
           runs) ACPI's C3 needs the bus masters held off while the caches aren't snooped: PM2_CNT's ARB_DIS (no
           PM2_CNT: no C3, as Linux's on one CPU), and the TSC's rate, which C3 stops, to make good what it misses */
        const char *why = strcmp(power_c3_word(&pw), "yes") ? "no-c3" : !pw.pm2_cnt || pw.pm2_cnt >= 0x10000 ? "no-arb"
                          : !pw.pm1a_evt || pw.pm1a_evt >= 0x10000 ? "no-pm1" : pw.has_tsc && !pw.tsc_q16 ? "no-clock"
                          : 0;
        if (!why) {
            power_c3_port = (u16)(pw.p_blk + 5);
            c3_pm2 = (u16)pw.pm2_cnt, c3_sts = (u16)pw.pm1a_evt;
            outw((u16)pw.pm1a_cnt, (u16)(inw((u16)pw.pm1a_cnt) | 0x0002));   /* BM_RLD: a bus master's request
                                                   wakes C3 (not SCI_EN: the BIOS's mode stays) */
            kprintf("GLOS-POWER idle=c3 port=%x latency=%u pm2=%x c2=%x\n", power_c3_port, pw.p_lvl3_lat, c3_pm2,
                    power_c2_port);
        } else {
            kprintf("GLOS-POWER idle=%s asked=c3 why=%s\n", power_c2_port ? "c2" : "hlt", why);
        }
    } else if (power_c2_port) {
        kprintf("GLOS-POWER idle=c2 port=%x latency=%u\n", power_c2_port, pw.p_lvl2_lat);
    } else if (v[0] && strcmp(v, "hlt")) {
        kprintf("GLOS-POWER idle=hlt asked=%s why=%s\n", v, strcmp(v, "c2") ? "unknown" : "no-c2");
    }
    cnq_config();                              /* ([power] pstates: AMD K8 P-states, off by default) */
}

/* C2 by the processor's P_LVL2 (ACPI's C2: a read of it stops the clock until an interrupt comes, the chipset's
   break event, interrupts off at the CPU as ACPI's idle does), a PM timer read after it (ACPI's: the chipset's
   own wait), then HLT as ever (sti; hlt: the interrupt that woke it is taken at once; where the read stopped
   nothing, the halt waits as before). */
/* C3 (ACPI's, on one CPU: Linux's acpi_idle_enter_bm): while no DOS program runs (power_deep_allowed) and no bus
   master has been at work since the last look (PM1_STS's BM_STS: else C2 this time), the bus masters held off
   (ARB_DIS), P_LVL3 read (the clock stops, the caches unsnooped, until a break event), the PM timer read (ACPI's
   wait), the bus masters let go; the TSC made good by the PM timer (power_deep_enter/leave), then HLT as ever. */
void power_idle_c3(void)
{
    if (!power_deep_allowed(0)) {
        power_c3_waived++;
        goto lighter;
    }
    if (inw(c3_sts) & 0x0010) {                 /* BM_STS: a bus master since the last look */
        outw(c3_sts, 0x0010);                   /* (write-1-to-clear) */
        power_c3_demoted++;
        goto lighter;
    }
    power_c3_entries++;
    power_deep_enter();
    outb(c3_pm2, (u8)(inb(c3_pm2) | 1));        /* ARB_DIS */
    inb(power_c3_port);
    inl((u16)pw.pm_tmr);
    outb(c3_pm2, (u8)(inb(c3_pm2) & ~1));
    power_deep_leave();
    __asm__ volatile("sti; hlt" ::: "memory");
    return;
lighter:
    if (power_c2_port)
        power_idle_c2();
    else
        __asm__ volatile("sti; hlt" ::: "memory");
}

void power_idle_c2(void)
{
    power_c2_entries++;
    power_deep_enter();                         /* (C2 keeps the TSC: measured for the proof that nothing is added
                                                   where it ran, glos power's "deep idles") */
    inb(power_c2_port);
    if (pw.pm_tmr && pw.pm_tmr < 0x10000)
        inl((u16)pw.pm_tmr);
    __asm__ volatile("sti; hlt" ::: "memory");
    cli();
    power_deep_leave();
}

int power_can_off(void)
{
    const struct power_info *p = power_get();
    return p->s5 && p->pm1a_cnt && p->pm1a_cnt < 0x10000;
}

/* About ms milliseconds, interrupts off: by the PM timer (3.579545 MHz, 24 or 32 bits) where it ticks, else by
   port 80h's reads (a microsecond each on a PC's ISA bus) */
static void pause_ms(u32 ms)
{
    const struct power_info *p = power_get();
    u32 k;
    if (p->pm_tmr && p->pm_tmr < 0x10000 && p->pm_tmr_ticks) {
        u32 mask = p->flags & 0x100 ? 0xFFFFFFFFu : 0xFFFFFFu, want = ms * 3580, got = 0;
        u32 last = inl((u16)p->pm_tmr) & mask, now;
        for (k = 0; got < want && k < ms * 20000; k++) {
            now = inl((u16)p->pm_tmr) & mask;
            got += (now - last) & mask;
            last = now;
        }
        return;
    }
    for (k = 0; k < ms * 1000; k++)
        inb(0x80);
}

static void s5_write(u32 port, u32 typ)         /* SLP_TYP (bits 10-12) first, then SLP_EN (13) with it, as ACPI's
                                                   OSes write them */
{
    u16 v;
    if (!port || port >= 0x10000)
        return;
    v = (u16)(inw((u16)port) & ~0x3C00u);
    outw((u16)port, (u16)(v | typ << 10));
    outw((u16)port, (u16)(v | typ << 10 | 0x2000));
}

/* Before the power goes or the PC resets (glos exit, restart and poweroff at vm_leave's start, every app and machine
   ended, GLOS's interrupts and PICs still its own; glos reboot, Ctrl+Alt+Del, an update's restart and the network
   rescue before vm_quiet_for_reset and cpu_reboot; the owner's 2026-12-22: "safe to switch this PC off" must be):
   every volume's held writes out (vdos_flush_now: GLOS holds a FAT's and folders' changes up to two seconds, a
   stick's one), then each IDE disk's own cache (FLUSH CACHE: its waits take interrupts, so never after vm_leave
   has given the PICs back to DOS, where an IRQ is GLOS's double fault). Any thread. */
static int disks_flushed = -1, disks;

void power_flush(const char *why)
{
    struct ata_dev *d;
    int i, vols;
    cnq_full("end");                            /* (the BIOS's boot state before DOS or the BIOS has the PC again) */
    vols = vdos_flush_now(2000);
    disks_flushed = disks = 0;
    if (ide_hold_for(2000)) {                   /* (12-30: bench H's BIOS stuck in an INT 13h under the IDE hold, a
                                                   forced reboot waited on ata_flush's hold for ever. Bounded: an
                                                   ordinary command waited out, a stuck one given up; a warm reset
                                                   keeps the drive's power, and a BSY drive takes no FLUSH CACHE) */
        kprintf("GLOS-END flush why=%s volumes=%d disks=skipped why=busy holder=%s\n", why, vols, ide_holder());
        return;
    }
    for (i = 0; (d = ide_dev(i)) != 0; i++)
        if (d->present && !d->atapi) {          /* (a drive without FLUSH CACHE aborts it: ATA-3's and older, and
                                                   86Box's, which keep no write cache) */
            disks++;
            if (ata_flush(d) == 0)
                disks_flushed++;
        }
    ide_hold(0);
    kprintf("GLOS-END flush why=%s volumes=%d disks=%d/%d\n", why, vols, disks_flushed, disks);
}

/* ... and its end (every device left, the disk cache ended): a tenth of a second for the disks and the log, then S5
   by PM1a_CNT (and PM1b_CNT), interrupts off. In the BIOS's mode as GLOS found it (SCI_EN untouched): Intel's and
   VIA's PM1_CNT take SLP_EN either way. */
void power_off(void)
{
    const struct power_info *p = power_get();
    u32 f;
    if (!power_can_off()) {
        kprintf("GLOS-POWER off=none why=%s\n", !p->rsdp ? "no-acpi" : !p->s5 ? "no-s5" : "no-pm1-cnt");
        return;
    }
    kprintf("GLOS-POWER off s5=%u/%u pm1a_cnt=%x pm1b_cnt=%x flushed=%d/%d\n", p->slp_typ_a, p->slp_typ_b,
            p->pm1a_cnt, p->pm1b_cnt, disks_flushed, disks);
    f = irq_save();
    pause_ms(100);
    s5_write(p->pm1a_cnt, p->slp_typ_a);
    s5_write(p->pm1b_cnt, p->slp_typ_b);
    pause_ms(1000);
    irq_restore(f);
    kprintf("GLOS-POWER off=failed: the PC is still on a second later (it stops: switch it off)\n");
}

const struct power_info *power_get(void)
{
    power_survey();
    return &pw;
}

const char *power_c1e_word(int c)
{
    static const char *const w[] = { "none", "on", "off", "bios", "unread" };
    return c >= 0 && c < 5 ? w[c] : "?";
}

/* C2 and C3 by the processor's P_LVL ports: there (a P_BLK), and the FADT's latency under the limit. */
const char *power_c2_word(const struct power_info *p)
{
    return !p->fadt || !p->p_blk || p->p_blk_len != 6 ? "none" : p->p_lvl2_lat > 100 ? "off" : "yes";
}

const char *power_c3_word(const struct power_info *p)
{
    return !p->fadt || !p->p_blk || p->p_blk_len != 6 ? "none" : p->p_lvl3_lat > 1000 ? "off" : "yes";
}

/* glos power: the survey in lines (kernel/ssh/sshd.c). */
/* A VID's voltage as glos power writes it: "1.300" (25 mV codes) or "0.7625" (12.5 mV codes), in v[8]. */
static const char *volts(u32 vid, char *v)
{
    u32 t = k8_vid_mv10(vid);
    if (t % 10)
        ksnprintf(v, 8, "%u.%04u", t / 10000, t % 10000);
    else
        ksnprintf(v, 8, "%u.%03u", t / 10000, (t % 10000) / 10);
    return v;
}

u32 power_text(char *b, u32 room)
{
    const struct power_info *p = power_get();
    u32 n = 0, i;
#define PUT(...) (n += (u32)ksnprintf(b + n, room > n ? room - n : 0, __VA_ARGS__))
    if (!p->cpu_known)
        PUT("cpu: no CPUID (a 486 or older): halt only (HLT, C1)\n");
    else
        PUT("cpu: %s family %u model %u stepping %u: HLT (C1); mwait %s; c1e %s%s; tsc %s\n",
            p->vendor == POWER_INTEL ? "Intel" : p->vendor == POWER_AMD ? "AMD" : "other", p->family, p->model,
            p->stepping, p->mwait ? "yes" : "no", power_c1e_word(p->c1e),
            p->c1e == POWER_C1E_ON && p->c1e_smi ? " (and SMI on halt)" : "",
            p->tsc_invariant ? "invariant (runs on in every C-state)" : "may stop or slow when idle");
    if (p->cpu_known && !p->k8)
        PUT("p-states: none GLOS reads (not an AMD family 0Fh CPU)\n");
    else if (p->k8) {                           /* (read only: the owner's Cool'n'Quiet plan, step 1) */
        struct k8_fidvid s;
        struct k8_pair hi, lo;
        char v1[8], v2[8];
        PUT("p-states: AMD family 0Fh; FID control %s, VID control %s (CPUID 8000_0007h EDX %x)\n",
            p->apm_edx & 2 ? "yes" : "no", p->apm_edx & 4 ? "yes" : "no", p->apm_edx);
        if (!p->k8_fidvid)
            PUT("fidvid: FIDVID_STATUS (MSR C001_0042h) refused the read\n");
        else {
            u32 v[2];
            if (msr(K8_MSR_FIDVID_STATUS, v))    /* (now: read now, not the start's survey; 12-30's live test) */
                k8_fidvid_decode(v[0], v[1], &s);
            else
                k8_fidvid_decode(p->fidvid_lo, p->fidvid_hi, &s);
            k8_pmax_pmin(&s, &hi, &lo);
            PUT("fidvid: now %u MHz at %s V (fid %x vid %x)%s; start %u MHz at %s V; max fid %x vid %x, ramp vid %x; "
                "voltage step %s; intermediate states %s\n", k8_fid_mhz(s.cur_fid), volts(s.cur_vid, v1), s.cur_fid,
                s.cur_vid, s.pending ? ", a change pending" : "", k8_fid_mhz(s.start_fid), volts(s.start_vid, v2),
                s.max_fid, s.max_vid, s.max_ramp_vid, s.pstate_step ? "50 mV" : "25 mV", s.int_pstate ? "yes" : "no");
            PUT("p-states by AMD's rule: P[Max] %u MHz at %s V (fid %x vid %x), P[Min] %u MHz at %s V (fid %x vid %x)\n",
                k8_fid_mhz(hi.fid), volts(hi.vid, v1), hi.fid, hi.vid, k8_fid_mhz(lo.fid), volts(lo.vid, v2), lo.fid,
                lo.vid);
        }
    }
    if (p->mwait && p->mwait_states) {
        PUT("mwait sub-states:");
        for (i = 0; i < 8; i++)
            if ((p->mwait_states >> (i * 4)) & 0xF)
                PUT(" C%u=%u", i, (p->mwait_states >> (i * 4)) & 0xF);
        PUT("\n");
    }
    if (!p->rsdp) {
        PUT("acpi: none (no RSDP in the EBDA or at E0000h-FFFFFh)\n");
        PUT("idle: HLT (C1)\npower off: none (glos poweroff stops GLOS for the PC to be switched off)\n");
        return n < room ? n : room;
    }
    PUT("acpi: rsdp %x revision %u oem \"%s\" rsdt %x tables", p->rsdp, p->acpi_rev, p->oem, p->rsdt);
    for (i = 0; i < p->ntables; i++) {         /* (its 4 bytes: ksnprintf has no %.4s) */
        char sig[5];
        memcpy(sig, p->tables[i], 4);
        sig[4] = 0;
        PUT(" %s", sig);
    }
    PUT("\n");
    if (p->fadt) {
        PUT("fadt: sci %u smi_cmd %x enable %x mode %s; pm1a_evt %x pm1a_cnt %x pm2_cnt %x\n", p->sci, p->smi_cmd,
            p->acpi_enable, p->sci_en ? "acpi" : "legacy", p->pm1a_evt, p->pm1a_cnt, p->pm2_cnt);
        PUT("pm timer: port %x, %u bits, %s\n", p->pm_tmr, p->flags & 0x100 ? 32 : 24,
            p->pm_tmr_ticks ? "ticking" : "not ticking");
        PUT("c-states: c2 %s (latency %u us) c3 %s (latency %u us); p_blk %x/%u%s\n", power_c2_word(p),
            p->p_lvl2_lat, power_c3_word(p), p->p_lvl3_lat, p->p_blk, p->p_blk_len,
            p->flags & 4 ? "; C1 by HLT" : "");
    }
    PUT("processors: %u in the tables (Processor objects), %u in the MADT\n", p->cpus_aml, p->madt_cpus);
    n += cnq_text(b + n, room > n ? room - n : 0);
    if (p->k8) {
        char v1[8];
        if (p->pss_n) {
            struct k8_fidvid s;
            struct k8_pair hi, lo;
            PUT("_pss: %u states (of %u named), each MHz mW: fid vid at volts, vst mvs rvo irt pll:", p->pss_n,
                p->pss_named);
            for (i = 0; i < p->pss_n; i++)
                PUT(" %u %u: %x %x at %s V, %u us %u mV %u mV %u us %u us;", p->pss[i].mhz, p->pss[i].mw,
                    p->pss[i].fid, p->pss[i].vid, volts(p->pss[i].vid, v1), p->pss[i].vst_us, p->pss[i].mvs_mv,
                    p->pss[i].rvo_mv, p->pss[i].irt_us, p->pss[i].pll_us);
            if (p->k8_fidvid) {
                k8_fidvid_decode(p->fidvid_lo, p->fidvid_hi, &s);
                k8_pmax_pmin(&s, &hi, &lo);
                PUT(" matches AMD's P[Max] and P[Min]: %s\n", p->pss[0].fid == hi.fid && p->pss[0].vid == hi.vid
                    && p->pss[p->pss_n - 1].fid == lo.fid && p->pss[p->pss_n - 1].vid == lo.vid ? "yes" : "no");
            } else
                PUT("\n");
        } else if (p->pss_methods)
            PUT("_pss: %u as methods (their states need AML, which GLOS doesn't run)\n", p->pss_methods);
        else
            PUT("_pss: none in the tables (the BIOS declares no P-states: Cool'n'Quiet off in its setup?)\n");
        if (p->psb_at)
            PUT("psb: PowerNow! block at %x, version %x\n", p->psb_at, p->psb_ver);
        else
            PUT("psb: none\n");
    }
    if (p->tsc_q16) {
        const char *why = 0;
        int ok = power_deep_allowed(&why);
        u32 hz = (u32)(((u64)p->tsc_q16 * POWER_PM_HZ) >> 16);
        PUT("tsc: %u.%03u cycles per PM tick (%u MHz); idles measured %u, the TSC stopped in %u (%u ms lost)\n",
            p->tsc_q16 >> 16, ((p->tsc_q16 & 0xFFFF) * 1000) >> 16, hz / 1000000u, power_deep_measured,
            power_deep_lost_n, power_div64(power_deep_lost, hz / 1000u + 1));
        PUT("deep idle now: %s%s\n", ok ? "allowed" : "not: a ", ok ? "" : why);
    }
    if (power_c3_port)
        PUT("idle: C3 by port %x while no DOS program runs ([power] idle = c3): entered %u times, %u times C2 for a "
            "bus master, %u for a program; C2 %u times\n", power_c3_port, power_c3_entries, power_c3_demoted,
            power_c3_waived, power_c2_entries);
    else if (power_c2_port)
        PUT("idle: C2 by port %x ([power] idle = c2), entered %u times\n", power_c2_port, power_c2_entries);
    else
        PUT("idle: HLT (C1)%s\n", !strcmp(power_c2_word(p), "yes") ? "; [power] idle = c2 would use C2" : "");
    if (power_can_off())
        PUT("power off: \\_S5 SLP_TYP %u/%u (glos poweroff, SHUTDOWN)\n", p->slp_typ_a, p->slp_typ_b);
    else
        PUT("power off: no \\_S5 found (glos poweroff stops GLOS for the PC to be switched off)\n");
#undef PUT
    return n < room ? n : room;
}
