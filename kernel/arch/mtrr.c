/* Memory types by the MTRRs (Intel SDM vol. 3A, 11.11), for GLOS_FN_CACHE
 * (API 1.4): a program's conventional memory made write-combining, for a
 * device that fetches it without snooping the CPU's caches (the G400 by AGP
 * cycles). Only the fixed ranges below A0000h are changed: below 1 MB they
 * take precedence over the variable ranges, so the change never meets the
 * BIOS's write-back ranges over RAM (where WC overlapping WB is undefined).
 * Their units are 64 KB below 80000h and 16 KB from there to A0000h. Each
 * unit's type at boot is kept, and given back when the program that changed
 * it ends (mtrr_release).
 *
 * The variable ranges: one may be taken to make a video card's linear framebuffer write-combining (mtrr_wc; the
 * MTRR command, an experiment the owner asked for 2026-11-14: what FASTVID does from plain DOS, which cannot run
 * under GLOS, where only the kernel is at ring 0). A range the BIOS set is never changed. A page mapped with
 * both PCD and PWT stays uncached whatever the MTRR says (SDM 11.5.2.1, and with the PAT its entry 3 is UC), so
 * device memory inside the range is mapped for programs with PCD alone (mtrr_dev_flags: UC- by the PAT, and on
 * a Pentium II the MTRR's type), which is uncached everywhere else as before. */
#include "arch.h"
#include "io.h"
#include "kprintf.h"
#include "dpmi.h"

#define MSR_MTRRCAP     0x0FE
#define MSR_PHYSBASE0   0x200
#define MSR_FIX64K      0x250           /* 00000h-7FFFFh, a byte a 64 KB unit */
#define MSR_FIX16K      0x258           /* 80000h-9FFFFh, a byte a 16 KB unit */
#define MSR_FIX16K_VGA  0x259           /* A0000h-BFFFFh, the same */
#define MSR_DEFTYPE     0x2FF
#define DEF_FE          (1u << 10)      /* the fixed ranges enabled */
#define DEF_E           (1u << 11)      /* the MTRRs enabled */
#define CR0_NW          (1u << 29)
#define CR0_CD          (1u << 30)
#define UNITS           16              /* 8 of 64 KB, 8 of 16 KB */

static int usable;                      /* fixed ranges on, and WC a type the CPU has */
static int var_ok;                      /* variable ranges there and on, and WC a type the CPU has */
static u32 var_n;                       /* how many variable ranges the CPU has */
static u64 vga_boot;                    /* the VGA's fixed ranges (A0000h-BFFFFh) as found */
static int vga_on;                      /* ... A0000h-AFFFFh made write-combining (mtrr_vga) */
static int wc_reg = -1;                 /* the variable range GLOS took, or -1 */
static u32 wc_base, wc_bytes;
static u32 pg_base, pg_bytes;           /* a page of a card's own made write-combining (mtrr_wc_page): 0 bytes, none */
static int pg_reg = -1;                 /* ... the variable range taken for it, or -1 (it was write-combining already) */
static struct dpmi_ctx *pg_owner;       /* ... the program that asked (0: the MTRR command) */
static u8 boot_type[UNITS], cur_type[UNITS];
static struct dpmi_ctx *owner[UNITS];

#define MSR_PAT 0x277u
#define PAT_WC  0x01u                          /* (a PAT entry's type: write-combining) */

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

static void wbinvd(void) { __asm__ volatile("wbinvd" ::: "memory"); }
void cpu_caches_flush(void) { wbinvd(); }       /* (12-25: DRAW CACHE's switch of RAM pages to write-combining) */

static u32 unit_base(int u) { return u < 8 ? (u32)u << 16 : 0x80000u + ((u32)(u - 8) << 14); }
static u32 unit_size(int u) { return u < 8 ? 0x10000u : 0x4000u; }

/* The PAT (CPUID EDX bit 16, the Pentium III's and later; N6g.6c): its entry 1, as reset write-through, made
   write-combining, so a page whose entry has PWT alone (PCD and PAT clear) is WC whatever the MTRRs say of RAM
   (WB there: the SDM's table 11-7, PAT WC over MTRR WB is WC). Entry 1, not 7 (PAT, PCD, PWT): entries 4-7 need
   the PAT bit of a 4 KB entry, which P6-family errata say can be ignored (as Linux, which keeps WC at entry 1).
   Nothing of GLOS's maps with PWT alone (mm.h's flags: MM_UC is PCD and PWT, a card's WC through the MTRRs PCD
   alone), so only the pages given it (ndm_cache: a machine's DOS-GL rings) change. Written by the SDM's procedure
   (11.12.4): caching off, caches written back and the TLB flushed around the write (no global pages: CR3 does). */
static int pat_on;
static u64 pat_boot;

static void pat_write(u64 v)
{
    u32 f = irq_save(), cr0 = read_cr0();

    write_cr0((cr0 | (1u << 30)) & ~(1u << 29));        /* (CD on, NW off: no new lines) */
    wbinvd();
    write_cr3(read_cr3());
    wrmsr(MSR_PAT, v);
    wbinvd();
    write_cr3(read_cr3());
    write_cr0(cr0);
    irq_restore(f);
}

int mtrr_pat_wc(void) { return pat_on; }
int mtrr_fixed_ok(void) { return usable; }

void mtrr_init(u32 cpuid_edx)
{
    u64 cap, def, b, m;
    u32 i;
    if (cpuid_edx & (1u << 16)) {
        pat_boot = rdmsr(MSR_PAT);
        pat_write((pat_boot & ~((u64)0xFF << 8)) | ((u64)PAT_WC << 8));
        pat_on = 1;
        kprintf("GLOS-PAT entry1=wc was=%x%08x\n", (u32)(pat_boot >> 32), (u32)pat_boot);
    }
    if (!(cpuid_edx & (1u << 12))) {
        kprintf("GLOS-MTRR none\n");
        return;
    }
    cap = rdmsr(MSR_MTRRCAP);
    def = rdmsr(MSR_DEFTYPE);
    for (i = 0; i < UNITS; i++)
        boot_type[i] = cur_type[i] = (u8)(rdmsr(i < 8 ? MSR_FIX64K : MSR_FIX16K) >> (8 * (i & 7)));
    usable = (cap & (1u << 8)) && (cap & (1u << 10)) && (def & (DEF_E | DEF_FE)) == (DEF_E | DEF_FE);
    vga_boot = rdmsr(MSR_FIX16K_VGA);
    var_n = (u32)(cap & 0xFF) < 16 ? (u32)(cap & 0xFF) : 16;
    var_ok = var_n && (cap & (1u << 10)) && (def & DEF_E);
    kprintf("GLOS-MTRR cap=%x def=%x fix64k=%x%08x fix16k=%x%08x wc=%s\n", (u32)cap, (u32)def,
            (u32)(rdmsr(MSR_FIX64K) >> 32), (u32)rdmsr(MSR_FIX64K), (u32)(rdmsr(MSR_FIX16K) >> 32),
            (u32)rdmsr(MSR_FIX16K), usable ? "yes" : "no");
    for (i = 0; i < (cap & 0xFF) && i < 16; i++) {
        m = rdmsr(MSR_PHYSBASE0 + 2 * i + 1);
        if (!(m & (1u << 11)))
            continue;
        b = rdmsr(MSR_PHYSBASE0 + 2 * i);
        kprintf("GLOS-MTRR var=%u base=%x%08x mask=%x%08x type=%u\n", i, (u32)(b >> 32), (u32)b & ~0xFFFu,
                (u32)(m >> 32), (u32)m & ~0xFFFu, (u32)b & 0xFF);
    }
}

/* The fixed ranges written from cur_type, by the SDM's procedure (11.11.7.2):
   caching off and the caches written back around the change, which is made
   with the MTRRs off. GLOS doesn't use global pages, so CR3 flushes the TLB. */
static void write_fixed(void)
{
    u64 v64 = 0, v16 = 0, def;
    u32 cr0, f, i;
    for (i = 0; i < 8; i++) {
        v64 |= (u64)cur_type[i] << (8 * i);
        v16 |= (u64)cur_type[8 + i] << (8 * i);
    }
    f = irq_save();
    cr0 = read_cr0();
    write_cr0((cr0 | CR0_CD) & ~CR0_NW);
    wbinvd();
    write_cr3(read_cr3());
    def = rdmsr(MSR_DEFTYPE);
    wrmsr(MSR_DEFTYPE, def & ~(u64)DEF_E);
    wrmsr(MSR_FIX64K, v64);
    wrmsr(MSR_FIX16K, v16);
    wbinvd();
    write_cr3(read_cr3());
    wrmsr(MSR_DEFTYPE, def);
    write_cr0(cr0);
    irq_restore(f);
}

/* GLOS_FN_CACHE: lin..lin+bytes, whole units of conventional memory, made
   `type` for context c (MTRR_WC, or MTRR_WB: as at boot). 0, -1 when the
   CPU can't, -2 for a range that isn't whole units below A0000h or a type
   other than those. */
int mtrr_set(struct dpmi_ctx *c, u32 lin, u32 bytes, u32 type)
{
    u32 end = lin + bytes;
    int u, any = 0, changed = 0;
    if (!usable)
        return -1;
    if ((type != MTRR_WC && type != MTRR_WB) || !bytes || end < lin || end > 0xA0000u)
        return -2;
    for (u = 0; u < UNITS; u++) {
        u32 b = unit_base(u), e = b + unit_size(u);
        if (e <= lin || b >= end)
            continue;
        if (b < lin || e > end)
            return -2;                  /* (part of a unit) */
        if (owner[u] && owner[u] != c)
            return -2;                  /* (another program's) */
        any = 1;
    }
    if (!any)
        return -2;
    for (u = 0; u < UNITS; u++) {
        u32 b = unit_base(u);
        u8 t;
        if (b < lin || b >= end)
            continue;
        t = type == MTRR_WB ? boot_type[u] : (u8)type;
        owner[u] = t == boot_type[u] ? 0 : c;
        if (cur_type[u] != t) {
            cur_type[u] = t;
            changed = 1;
        }
    }
    if (changed) {
        write_fixed();
        kprintf("GLOS-MTRR set lin=%x bytes=%x type=%u psp=%04x\n", lin, bytes, type, c ? c->psp : 0);
    }
    return 0;
}

/* A program's context ends: the units it changed as they were at boot, and its page (mtrr_wc_page) off. */
void mtrr_release(struct dpmi_ctx *c)
{
    int u, changed = 0;
    for (u = 0; u < UNITS; u++)
        if (owner[u] == c && c) {
            owner[u] = 0;
            cur_type[u] = boot_type[u];
            changed = 1;
        }
    if (changed) {
        write_fixed();
        kprintf("GLOS-MTRR restored psp=%04x\n", c->psp);
    }
    if (c && pg_bytes && pg_owner == c)
        mtrr_wc_page(c, 0, 0, 0);
}

/* (N6g.6c) the units of [lin, lin + bytes) as they were at boot, whoever had them (a machine's lent rings, whose
   client may be gone already: no context looked at) */
void mtrr_release_range(u32 lin, u32 bytes)
{
    int u, changed = 0;

    for (u = 0; u < UNITS; u++) {
        u32 b = unit_base(u);

        if (b < lin || b >= lin + bytes)
            continue;
        owner[u] = 0;
        if (cur_type[u] != boot_type[u]) {
            cur_type[u] = boot_type[u];
            changed = 1;
        }
    }
    if (changed) {
        write_fixed();
        kprintf("GLOS-MTRR restored lin=%x bytes=%x\n", lin, bytes);
    }
}

/* ---- a variable range for a linear framebuffer */

/* A variable range as it is: 0 if it is off; its base, its size (0: not one run of bytes below 4 GB) and type. */
static int var_get(u32 i, u32 *base, u32 *bytes, u32 *type)
{
    u64 m = rdmsr(MSR_PHYSBASE0 + 2 * i + 1), b = rdmsr(MSR_PHYSBASE0 + 2 * i);
    u32 low = ~((u32)m & ~0xFFFu);              /* the mask's zeros, which should all be at the bottom */
    if (!(m & (1u << 11)))
        return 0;
    *base = (u32)b & ~0xFFFu;
    *type = (u32)b & 0xFF;
    *bytes = (b >> 32) || ((u32)(m >> 32) & 0xF) != 0xF || (low & (low + 1)) || low == 0xFFFFFFFFu ? 0 : low + 1;
    return 1;
}

/* 1 if the CPU's variable ranges make phys write-combining: a WC range covers it and no UC one does (UC wins an
   overlap); the default type otherwise. (Above the first MB: the fixed ranges aren't looked at.) DRAW CACHE's
   query (API 2.19). */
int mtrr_is_wc(u32 phys)
{
    u32 i, b, n, t;
    int wc = 0;
    if (!var_ok)
        return 0;
    for (i = 0; i < var_n; i++) {
        if (!var_get(i, &b, &n, &t) || !n || phys < b || phys - b >= n)
            continue;
        if (t == 0)
            return 0;                           /* (UC) */
        if (t == MTRR_WC)
            wc = 1;
    }
    return wc || (rdmsr(MSR_DEFTYPE) & 0xFF) == MTRR_WC;
}

static void var_write(u32 i, u64 base, u64 mask)
{
    u64 def;
    u32 cr0, f = irq_save();
    cr0 = read_cr0();
    write_cr0((cr0 | CR0_CD) & ~CR0_NW);
    wbinvd();
    write_cr3(read_cr3());
    def = rdmsr(MSR_DEFTYPE);
    wrmsr(MSR_DEFTYPE, def & ~(u64)DEF_E);
    wrmsr(MSR_PHYSBASE0 + 2 * i, base);
    wrmsr(MSR_PHYSBASE0 + 2 * i + 1, mask);
    wbinvd();
    write_cr3(read_cr3());
    wrmsr(MSR_DEFTYPE, def);
    write_cr0(cr0);
    irq_restore(f);
}

/* base..base+bytes made write-combining (on), or GLOS's range taken away (off). bytes a power of two of 1 MB or
   more, base a multiple of it. 0; 1: it is write-combining already, by a range of the BIOS's; -1 the CPU can't;
   -2 a bad range; -3 it meets a range that is there (of another type, or in part); -4 no range is free; -5
   (off) GLOS has none. */
int mtrr_wc(u32 base, u32 bytes, int on)
{
    u32 i, b, n, t;
    int spare = -1;
    if (!var_ok)
        return -1;
    if (!on) {
        if (wc_reg < 0)
            return -5;
        var_write((u32)wc_reg, 0, 0);
        kprintf("GLOS-MTRR wc off var=%d base=%08x bytes=%x\n", wc_reg, wc_base, wc_bytes);
        wc_reg = -1;
        wc_base = wc_bytes = 0;
        return 0;
    }
    if (bytes < 0x100000u || (bytes & (bytes - 1)) || (base & (bytes - 1)) || base < 0x100000u || base + bytes < base)
        return -2;
    if (wc_reg >= 0)                            /* (one at a time: the range before goes) */
        mtrr_wc(0, 0, 0);
    for (i = 0; i < var_n; i++) {
        if (!var_get(i, &b, &n, &t)) {
            if (spare < 0)
                spare = (int)i;
            continue;
        }
        if (!n)
            return -3;                          /* (a range this can't read: left alone, and nothing risked) */
        if (b + n <= base || base + bytes <= b)
            continue;
        return t == MTRR_WC && b <= base && base + bytes <= b + n ? 1 : -3;
    }
    if (spare < 0)
        return -4;
    var_write((u32)spare, (u64)base | MTRR_WC, ((u64)0xF << 32) | (u64)(~(bytes - 1) & ~0xFFFu) | (1u << 11));
    wc_reg = spare;
    wc_base = base, wc_bytes = bytes;
    kprintf("GLOS-MTRR wc on var=%d base=%08x bytes=%x\n", spare, base, bytes);
    return 0;
}

/* A page of a card's own made write-combining, apart from the framebuffer's range: 4 KB to 64 KB, a power of
   two, the base a multiple of it. For a card whose command FIFO takes bursts through a window of its registers
   (DOS-GL on the Rage 128, 2026-11-21: every command word an uncached write). Asked for by a program for memory
   it has mapped (c; DRAW's CACHE, API 2.11: off again when it ends, mtrr_release) or by the MTRR command's PAGE
   (c 0: until PAGE OFF). The callers have seen by PCI that the range is inside a video card's own memory:
   never RAM, never another device. One such range at a time. 0; 1: it was write-combining already (the BIOS's
   range, or the framebuffer's); -1 the CPU can't; -2 a bad range; -3 it meets a range of another type; -4 no
   range left; -5 none to take away; -6 another program's, or the command's, is there. */
int mtrr_wc_page(struct dpmi_ctx *c, u32 base, u32 bytes, int on)
{
    u32 i, b, n, t;
    int spare = -1, had = 0;
    if (!var_ok)
        return -1;
    if (!on) {
        if (!pg_bytes || pg_owner != c)
            return -5;
        if (pg_reg >= 0)
            var_write((u32)pg_reg, 0, 0);
        kprintf("GLOS-MTRR page off var=%d base=%08x bytes=%x psp=%04x\n", pg_reg, pg_base, pg_bytes, c ? c->psp : 0);
        pg_reg = -1;
        pg_base = pg_bytes = 0;
        pg_owner = 0;
        return 0;
    }
    if (bytes < 0x1000u || bytes > 0x10000u || (bytes & (bytes - 1)) || (base & (bytes - 1)) || base < 0x100000u || base + bytes < base)
        return -2;
    if (pg_bytes) {
        if (pg_owner != c)                      /* (the command's is a program's too, if it is the same) */
            return !pg_owner && pg_base == base && pg_bytes == bytes ? 0 : -6;
        if (pg_base == base && pg_bytes == bytes)
            return 0;
        mtrr_wc_page(c, 0, 0, 0);
    }
    for (i = 0; i < var_n; i++) {
        if (!var_get(i, &b, &n, &t)) {
            if (spare < 0)
                spare = (int)i;
            continue;
        }
        if (!n)
            return -3;
        if (b + n <= base || base + bytes <= b)
            continue;
        if (t != MTRR_WC || b > base || base + bytes > b + n)
            return -3;
        had = 1;
    }
    if (!had) {
        if (spare < 0)
            return -4;
        var_write((u32)spare, (u64)base | MTRR_WC, ((u64)0xF << 32) | (u64)(~(bytes - 1) & ~0xFFFu) | (1u << 11));
    }
    pg_reg = had ? -1 : spare;
    pg_base = base, pg_bytes = bytes;
    pg_owner = c;
    kprintf("GLOS-MTRR page on var=%d base=%08x bytes=%x psp=%04x\n", pg_reg, base, bytes, c ? c->psp : 0);
    return had;
}

/* The page flags for a program's mapping of device memory at phys: uncached; inside GLOS's write-combining
   range, or the MTRR command's page, PCD alone, which lets the MTRR's type through. (Not inside a page that a
   program asked for: its own pages are mapped so when it asks, kernel/app/api.c, and every other mapping of
   that memory stays strictly uncached, whatever the CPU's range says: another program's writes to the card's
   registers there must go one by one.) */
u32 mtrr_dev_flags(u32 phys)
{
    return (wc_reg >= 0 && phys >= wc_base && phys - wc_base < wc_bytes)
           || (pg_bytes && !pg_owner && phys >= pg_base && phys - pg_base < pg_bytes) ? 0x10u : 0x18u;
}

/* The ranges as text, a line each, for the MTRR command: its length. */
u32 mtrr_text(char *out, u32 room)
{
    static const char *const names[] = { "uncached", "write-combining", "2", "3", "write-through", "write-protected",
                                         "write-back" };
    u32 i, b, n, t, k = 0;
    if (!var_n)
        return (u32)ksnprintf(out, room, "This CPU has no MTRRs.\n");
    t = (u32)rdmsr(MSR_DEFTYPE) & 0xFF;
    k += (u32)ksnprintf(out + k, room - k, "memory not in a range: %s; write-combining %s\n", t < 7 ? names[t] : "?",
                        var_ok ? "possible" : "not possible");
    if (usable && k + 96 < room)
        k += (u32)ksnprintf(out + k, room - k, "the VGA's window (a0000, 64 KB): %s\n",
                            vga_on ? "write-combining (GLOS's)" : ((u32)rdmsr(MSR_FIX16K_VGA) & 0xFF) < 7
                            ? names[(u32)rdmsr(MSR_FIX16K_VGA) & 0xFF] : "?");
    if (usable) {                               /* conventional memory, as the CPU has it now (not as GLOS last
                                                   wrote it: a program's ring that the card fetches must stay
                                                   write-combining for the whole of its run) */
        u64 v64 = rdmsr(MSR_FIX64K), v16 = rdmsr(MSR_FIX16K);
        int u, from = 0, odd = 0;
        for (u = 0; u <= UNITS; u++) {
            u8 tu = u < UNITS ? (u8)((u < 8 ? v64 : v16) >> (8 * (u & 7))) : 0xFF;
            u8 tf = (u8)((from < 8 ? v64 : v16) >> (8 * (from & 7)));
            if (u < UNITS && tu != cur_type[u])
                odd = 1;
            if (tu == tf)
                continue;
            if (k + 96 < room)
                k += (u32)ksnprintf(out + k, room - k, "conventional memory %05x-%05x: %s\n", unit_base(from),
                                    (u < UNITS ? unit_base(u) : 0xA0000u) - 1, tf < 7 ? names[tf] : "?");
            from = u;
        }
        if (odd && k + 96 < room)
            k += (u32)ksnprintf(out + k, room - k, "conventional memory is not as GLOS set it: something else wrote the fixed ranges\n");
    }
    for (i = 0; i < var_n && k + 96 < room; i++) {
        if (!var_get(i, &b, &n, &t))
            continue;
        k += (u32)ksnprintf(out + k, room - k, "range %u: %08x, %u KB, %s%s\n", i, b, n >> 10, t < 7 ? names[t] : "?",
                            (int)i == wc_reg ? " (GLOS's)" : (int)i == pg_reg ? " (GLOS's page)" : "");
    }
    return k;
}


/* ---- the VGA's window */

/* A0000h-AFFFFh, the window VGA graphics modes and banked VESA modes are written through, made write-combining
   (on) or as it was found (off): a second trial (the owner, 2026-11-14), FASTVID's other half. The text screens'
   memory above it is left alone. Programs reach the window through the first megabyte's own pages, which have
   no cache bits set, so the fixed range's type is theirs at once. 0; -1 the CPU can't. */
int mtrr_vga(int on)
{
    u64 v = on ? (vga_boot & ~(u64)0xFFFFFFFFu) | 0x01010101u : vga_boot, def;
    u32 cr0, f;
    if (!usable)
        return -1;
    if ((on != 0) == vga_on)
        return 0;
    f = irq_save();
    cr0 = read_cr0();
    write_cr0((cr0 | CR0_CD) & ~CR0_NW);
    wbinvd();
    write_cr3(read_cr3());
    def = rdmsr(MSR_DEFTYPE);
    wrmsr(MSR_DEFTYPE, def & ~(u64)DEF_E);
    wrmsr(MSR_FIX16K_VGA, v);
    wbinvd();
    write_cr3(read_cr3());
    wrmsr(MSR_DEFTYPE, def);
    write_cr0(cr0);
    irq_restore(f);
    vga_on = on != 0;
    kprintf("GLOS-MTRR vga %s fix=%x%08x\n", on ? "wc" : "restored", (u32)(v >> 32), (u32)v);
    return 0;
}

int mtrr_vga_state(void) { return vga_on; }

void mtrr_leave(void)                           /* GLOS is leaving: the CPU as it was found */
{
    int u, n = 0;

    for (u = 0; u < UNITS; u++)                 /* (the fixed ranges, whoever had them: a machine killed by glos exit
                                                   whose own end hadn't run yet left its lent rings' units WC for
                                                   what runs after GLOS, N6g.6c, 2026-12-13) */
        if (cur_type[u] != boot_type[u] || owner[u]) {
            cur_type[u] = boot_type[u];
            owner[u] = 0;
            n++;
        }
    if (n && usable) {
        write_fixed();
        kprintf("GLOS-MTRR leave fixed units=%d as at boot\n", n);
    }
    if (pat_on) {                               /* (IA32_PAT as read at start: a soft restart, glos restart's 200,
                                                   doesn't reset the CPU, and the BIOS's calls and the next loader
                                                   start from the machine's own state) */
        pat_write(pat_boot);
        pat_on = 0;
        kprintf("GLOS-PAT leave entry1 as at boot (%x%08x)\n", (u32)(pat_boot >> 32), (u32)pat_boot);
    }
    if (wc_reg >= 0)
        mtrr_wc(0, 0, 0);
    if (pg_bytes)
        mtrr_wc_page(pg_owner, 0, 0, 0);
    mtrr_vga(0);
}
