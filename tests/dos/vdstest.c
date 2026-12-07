/* VDSTEST: VDS (INT 4Bh, 1.0) as a DJGPP program reaches it, by DPMI 0300h with its DDS in the transfer buffer, as
 * DOS-GL does (kernel/vm/vds.c; docs/v1/native-dos.md, "VDS"). Its lines on standard output: "VDS-TEST name PASS"
 * or "FAIL detail", and "VDS-TEST end fails=N" last.
 *
 *   VDSTEST none                 in the system VM: no VDS (the BDA's bit clear): segment << 4 is physical there
 *   VDSTEST machine INFO GO      in a native machine: the BDA's bit, 8102h; 12 KB of its DOS memory filled and
 *                                locked (8103h), as runs and pages (8105h); INFO written with its physical address
 *                                ("phys=... size=... seed=..."); then, once GO exists, its bytes checked for what
 *                                `VDSTEST peek` wrote there (a card's writes); unlocked; the refusals, a buffer's
 *                                calls (8107h-810Ah), the translation counts, an unknown function
 *   VDSTEST peek PHYS SIZE SEED  in the system VM: the physical memory mapped (0800h) and checked for the machine's
 *                                pattern (a card's reads), then every byte written inverted
 *   VDSTEST held                 in a native machine: a region locked, never unlocked: its end keeps the frames
 *                                (GLOS-NDOS vds-held in GLOS's log) */
#include <dpmi.h>
#include <go32.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/farptr.h>
#include <sys/movedata.h>
#include <time.h>
#include <unistd.h>

#define SIZE 0x3000ul

static int fails;

static void say(const char *name, int ok, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void say(const char *name, int ok, const char *fmt, ...)
{
    va_list a;

    printf("VDS-TEST %s %s", name, ok ? "PASS" : "FAIL");
    if (fmt && *fmt) {
        printf(" ");
        va_start(a, fmt);
        vprintf(fmt, a);
        va_end(a);
    }
    printf("\n");
    fflush(stdout);
    fails += !ok;
}

static unsigned char pat(unsigned long i, unsigned seed) { return (unsigned char)(i * 13u + seed + (i >> 8)); }

/* the DDS (or EDDS) in the transfer buffer: 16 bytes, then its entries */
static unsigned char dds[16 + 8 * 8];

static void dds_set(unsigned long size, unsigned seg, unsigned long off, unsigned id, unsigned avail)
{
    memset(dds, 0, sizeof dds);
    memcpy(dds, &size, 4);
    memcpy(dds + 4, &off, 4);
    dds[8] = (unsigned char)seg, dds[9] = (unsigned char)(seg >> 8);
    dds[10] = (unsigned char)id, dds[11] = (unsigned char)(id >> 8);
    dds[12] = (unsigned char)avail, dds[13] = (unsigned char)(avail >> 8);
}
static unsigned long d32(int o) { unsigned long v; memcpy(&v, dds + o, 4); return v; }
static unsigned d16(int o) { return dds[o] | (unsigned)dds[o + 1] << 8; }

/* INT 4Bh AX=ax, DX=dx, ES:DI the DDS; the DDS read back. CF in the return. */
static int vds(unsigned ax, unsigned dx, __dpmi_regs *out)
{
    __dpmi_regs r;

    memset(&r, 0, sizeof r);
    dosmemput(dds, sizeof dds, __tb);
    r.x.ax = (unsigned short)ax, r.x.dx = (unsigned short)dx;
    r.x.es = (unsigned short)(__tb >> 4), r.x.di = (unsigned short)(__tb & 15);
    __dpmi_simulate_real_mode_interrupt(0x4B, &r);
    dosmemget(__tb, sizeof dds, dds);
    if (out)
        *out = r;
    return (r.x.flags & 1) != 0;
}

static int vds_regs(unsigned ax, unsigned bx, unsigned cx, __dpmi_regs *out)
{
    __dpmi_regs r;

    memset(&r, 0, sizeof r);
    dosmemput(dds, sizeof dds, __tb);
    r.x.ax = (unsigned short)ax, r.x.bx = (unsigned short)bx, r.x.cx = (unsigned short)cx;
    r.x.es = (unsigned short)(__tb >> 4), r.x.di = (unsigned short)(__tb & 15);
    __dpmi_simulate_real_mode_interrupt(0x4B, &r);
    dosmemget(__tb, sizeof dds, dds);
    *out = r;
    return (r.x.flags & 1) != 0;
}

static int bda_vds(void) { return (_farpeekb(_dos_ds, 0x47B) & 0x20) != 0; }

static void fill(unsigned long lin, unsigned long n, unsigned seed)
{
    unsigned long i;

    for (i = 0; i < n; i++)
        _farpokeb(_dos_ds, lin + i, pat(i, seed));
}

static unsigned long differs(unsigned long lin, unsigned long n, unsigned seed, unsigned char x)
{
    unsigned long i, bad = 0;

    for (i = 0; i < n; i++)
        bad += _farpeekb(_dos_ds, lin + i) != (unsigned char)(pat(i, seed) ^ x);
    return bad;
}

static int machine(const char *info, const char *go)
{
    __dpmi_regs r;
    int sel, sel2, cf;
    unsigned seg, seg2, seed = (unsigned)time(0) & 0xFF, id, k, pages;
    unsigned long lin, phys, bad;
    FILE *f;
    time_t t0;

    say("bda", bda_vds(), "byte=%02x", _farpeekb(_dos_ds, 0x47B));
    dds_set(0, 0, 0, 0, 0);
    cf = vds(0x8102, 0, &r);
    say("version", !cf && r.x.ax == 0x0100 && r.x.bx == 0x474C && r.x.si == 1 && r.x.di == 0,
        "cf=%d ax=%04x bx=%04x si:di=%04x:%04x dx=%04x", cf, r.x.ax, r.x.bx, r.x.si, r.x.di, r.x.dx);

    if ((int)(seg = (unsigned)__dpmi_allocate_dos_memory((int)(SIZE / 16), &sel)) == -1
        || (int)(seg2 = (unsigned)__dpmi_allocate_dos_memory((int)(SIZE / 16), &sel2)) == -1) {
        say("dos-memory", 0, "none");
        return 1;
    }
    lin = (unsigned long)seg << 4;
    fill(lin, SIZE, seed);

    /* 8103h: its own address, one piece (its 640 KB is one run), not segment << 4 */
    dds_set(SIZE, seg, 0, 0x5555, 0);
    cf = vds(0x8103, 0, &r);
    phys = d32(12), id = d16(10);
    say("lock", !cf && id == 0 && phys >= 0x100000ul, "cf=%d al=%02x id=%u phys=%08lx seg=%04x", cf, r.h.al, id, phys,
        seg);

    /* 8105h as runs: one, the same; as pages: each the next frame, BX the offset in the first */
    dds_set(SIZE, seg, 0, 0, 8);
    cf = vds(0x8105, 0, &r);
    say("sg-runs", !cf && d16(14) == 1 && d32(16) == phys && d32(20) == SIZE, "cf=%d al=%02x used=%u %08lx/%lx", cf,
        r.h.al, d16(14), d32(16), d32(20));
    vds(0x8106, 0, 0);
    pages = (unsigned)(((lin & 0xFFF) + SIZE + 0xFFF) >> 12);
    dds_set(SIZE, seg, 0, 0, 8);
    cf = vds(0x8105, 0x40, &r);
    bad = cf || d16(14) != pages || r.x.bx != (lin & 0xFFF);
    for (k = 0; !bad && k < pages; k++)
        bad = d32(16 + 4 * (int)k) != (((phys & ~0xFFFul) + 0x1000ul * k) | 1);
    say("sg-pages", !bad, "cf=%d used=%u/%u bx=%03x first=%08lx", cf, d16(14), pages, r.x.bx, d32(16));
    vds(0x8106, 0, 0);
    dds_set(SIZE, seg, 0, 0, 1);
    cf = vds(0x8105, 0x40, &r);
    say("sg-too-few", cf && r.h.al == 0x09 && d16(14) == pages, "cf=%d al=%02x used=%u", cf, r.h.al, d16(14));

    /* the address told; a card's reads and writes there (VDSTEST peek in the system VM) waited for */
    if (!(f = fopen(info, "w"))) {
        say("info", 0, "can't write %s", info);
        return 1;
    }
    fprintf(f, "phys=%08lx size=%lx seed=%u\n", phys, SIZE, seed);
    fclose(f);
    printf("VDS-TEST waiting for %s\n", go);
    fflush(stdout);
    t0 = time(0);
    while (access(go, F_OK) != 0 && time(0) - t0 < 300)
        __dpmi_yield();
    bad = differs(lin, SIZE, seed, 0xFF);
    say("card-wrote", access(go, F_OK) == 0 && bad == 0, "bytes_wrong=%lu", bad);
    dds_set(SIZE, seg, 0, 0, 0);
    cf = vds(0x8104, 0, &r);
    say("unlock", !cf, "cf=%d al=%02x", cf, r.h.al);

    /* not its memory: its BIOS page (read-only), A0000h (no frames in text mode), above 1 MB */
    dds_set(16, 0xF000, 0, 0, 0);
    cf = vds(0x8103, 0, &r);
    say("bios-page", cf && r.h.al == 0x07, "cf=%d al=%02x", cf, r.h.al);
    dds_set(16, 0xA000, 0, 0, 0);
    cf = vds(0x8103, 0, &r);
    say("a0000", cf && r.h.al == 0x07, "cf=%d al=%02x", cf, r.h.al);
    dds_set(16, 0xFFFF, 0x20, 0, 0);
    cf = vds(0x8103, 0, &r);
    say("above-1mb", cf && r.h.al == 0x07, "cf=%d al=%02x", cf, r.h.al);

    /* a buffer: its region copied in, out to the second block, given back; twice: 0Ah */
    fill(lin, 0x1000, seed + 1);
    dds_set(0x1000, seg, 0, 0, 0);
    cf = vds(0x8107, 0x02, &r);
    id = d16(10);
    say("buf-request", !cf && id >= 1 && d32(12) >= 0x100000ul, "cf=%d al=%02x id=%u phys=%08lx", cf, r.h.al, id,
        d32(12));
    dds_set(0x1000, seg2, 0, id, 0);
    cf = vds_regs(0x810A, 0, 0, &r);
    bad = differs((unsigned long)seg2 << 4, 0x1000, seed + 1, 0);
    say("buf-copy-out", !cf && bad == 0, "cf=%d al=%02x bytes_wrong=%lu", cf, r.h.al, bad);
    fill((unsigned long)seg2 << 4, 0x800, seed + 2);
    dds_set(0x800, seg2, 0, id, 0);
    cf = vds_regs(0x8109, 0, 0x800, &r);
    dds_set(0x800, seg, 0, id, 0);
    cf |= vds_regs(0x810A, 0, 0x800, &r);
    bad = differs(lin, 0x800, seed + 2, 0);
    say("buf-copy-in", !cf && bad == 0, "cf=%d bytes_wrong=%lu", cf, bad);
    dds_set(0x800, seg, 0, id, 0);
    cf = vds_regs(0x8109, 0, 0xF00, &r);
    say("buf-past-end", cf && r.h.al == 0x0B, "cf=%d al=%02x", cf, r.h.al);
    dds_set(0x1000, seg, 0, id, 0);
    cf = vds(0x8108, 0, &r);
    say("buf-release", !cf, "cf=%d al=%02x", cf, r.h.al);
    cf = vds(0x8108, 0, &r);
    say("buf-release-again", cf && r.h.al == 0x0A, "cf=%d al=%02x", cf, r.h.al);

    /* a channel's translation off and on; an unknown function */
    cf = vds_regs(0x810B, 1, 0, &r);
    cf |= vds_regs(0x810C, 1, 0, &r);
    say("translation", !cf && (r.x.flags & 0x40), "cf=%d flags=%04x", cf, r.x.flags);
    cf = vds_regs(0x810C, 1, 0, &r);
    say("translation-under", cf && r.h.al == 0x0E, "cf=%d al=%02x", cf, r.h.al);
    cf = vds_regs(0x8101, 0, 0, &r);
    say("unknown", cf && r.h.al == 0x0F, "cf=%d al=%02x", cf, r.h.al);

    __dpmi_free_dos_memory(sel2);
    __dpmi_free_dos_memory(sel);
    return 0;
}

static int peek(unsigned long phys, unsigned long size, unsigned seed)
{
    __dpmi_meminfo m;
    int sel;
    unsigned long i, bad = 0;

    m.address = phys, m.size = size;
    if (__dpmi_physical_address_mapping(&m) != 0 || (sel = __dpmi_allocate_ldt_descriptors(1)) < 0) {
        say("peek-map", 0, "phys=%08lx", phys);
        return 1;
    }
    __dpmi_set_segment_base_address(sel, m.address);
    __dpmi_set_segment_limit(sel, size - 1);
    for (i = 0; i < size; i++)
        bad += _farpeekb(sel, i) != pat(i, seed);
    say("peek-read", bad == 0, "phys=%08lx linear=%08lx bytes_wrong=%lu", phys, m.address, bad);
    for (i = 0; i < size; i++)
        _farpokeb(sel, i, (unsigned char)(pat(i, seed) ^ 0xFF));
    __dpmi_free_ldt_descriptor(sel);
    __dpmi_free_physical_address_mapping(&m);
    return 0;
}

int main(int argc, char **argv)
{
    __dpmi_regs r;
    int sel, cf;
    unsigned seg;

    if (argc > 1 && !strcmp(argv[1], "none"))
        say("absent", !bda_vds(), "byte=%02x", _farpeekb(_dos_ds, 0x47B));
    else if (argc > 3 && !strcmp(argv[1], "machine"))
        machine(argv[2], argv[3]);
    else if (argc > 4 && !strcmp(argv[1], "peek"))
        peek(strtoul(argv[2], 0, 16), strtoul(argv[3], 0, 16), (unsigned)strtoul(argv[4], 0, 10));
    else if (argc > 1 && !strcmp(argv[1], "held")) {
        if ((int)(seg = (unsigned)__dpmi_allocate_dos_memory(0x100, &sel)) == -1) {
            say("held", 0, "no DOS memory");
        } else {
            dds_set(0x1000, seg, 0, 0, 0);
            cf = vds(0x8103, 0, &r);
            say("held", !cf && d16(10) == 0, "cf=%d al=%02x phys=%08lx (left locked)", cf, r.h.al, d32(12));
        }
    } else {
        printf("VDSTEST none | machine INFO GO | peek PHYS SIZE SEED | held\n");
        return 2;
    }
    printf("VDS-TEST end fails=%d\n", fails);
    return fails ? 1 : 0;
}
