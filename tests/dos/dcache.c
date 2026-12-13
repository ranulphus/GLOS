/* dcache.c - the disk cache in a direct-mode session (docs/disk-cache.md, "Direct mode"; DJGPP). The cache's
 * counters come from API 2's SYS STAT (GLOS_STAT_CACHE: glos cache's line), which any program may call: by the
 * entry point itself, not libglos, whose app mark would make it an app (a plain DOS program, as DSKTORT).
 *
 *   DCACHE /PREP DRIVE LBA            sectors [LBA, LBA + 400) of DRIVE written by INT 13h 43h: pattern A
 *   DCACHE FILE DRIVE LBA [PIOBASE]   the run in the direct-mode session (glos run --direct):
 *     - FILE read twice (16 KB reads, then 256 4 KB reads at offsets from a fixed seed): the CRC-32 of each pass
 *       and the cache's counters the pass moved. Natively these are the kernel's own file system's reads, through
 *       the cache (cache_kread), its misses GLOS's IDE driver's as with the cache bypassed;
 *     - sectors [LBA + 64, LBA + 320) read twice by INT 13h 42h, 32 a call, alternately by 0300h and by an INT
 *       instruction in real-mode code (0301h into a thunk: the V86 trap), checked against pattern A: the first
 *       pass's misses are the BIOS's (calls, no ide_calls), the second's hits (no calls);
 *     - [LBA, LBA + 16) read, written by 43h (pattern B), read back by 42h and one of them by CHS (02h): B;
 *     - with PIOBASE (170 for IDE 1:0), sector LBA + 384 read by INT 13h, written by the program through the IDE
 *       ports (pattern C, behind the BIOS's and the cache's back: unseen in direct mode), and read again by
 *       INT 13h: what it gives is said (stale, the block kept before: the trade written down at cache.c's
 *       cache_direct; the session's end drops it).
 *   DCACHE /CHECK DRIVE LBA           after the session: [LBA, LBA + 16) hold B, LBA + 384 holds C (the drop at
 *                                     the session's end let it through), [LBA + 64, LBA + 320) still A.
 *
 * Lines: "DCACHE file pass=P crc=X seek=X bytes=N hits= misses= calls= ide= direct=",
 * "DCACHE raw pass=P crc=X ok=0|1 hits= misses= calls= ide=", "DCACHE write ok=0|1",
 * "DCACHE pio wrote=0|1 after=stale|new|other", "DCACHE end ok=0|1"; "DCACHE check write= raw= pio=". */
#include <dpmi.h>
#include <fcntl.h>
#include <go32.h>
#include <pc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/movedata.h>
#include <unistd.h>

#include <glos/api.h>

#define PREP_N   400u
#define RAW_AT   64u
#define RAW_N    256u
#define RAW_CALL 32u
#define WR_N     16u
#define PIO_AT   384u

static int drive, dos_seg, dos_sel, thunk_seg, thunk_sel;
static unsigned heads, spt;
static unsigned char sec[RAW_CALL * 512], want[512];
static unsigned crc_tab[256];

static void crc_init(void)
{
    unsigned i, k, c;
    for (i = 0; i < 256; i++) {
        for (c = i, k = 0; k < 8; k++)
            c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_tab[i] = c;
    }
}

static unsigned crc(unsigned c, const unsigned char *p, unsigned n)     /* (zlib's: ~0 in, ~ out by the caller) */
{
    while (n--)
        c = crc_tab[(c ^ *p++) & 0xFF] ^ (c >> 8);
    return c;
}

static void pattern(unsigned lba, unsigned tag, unsigned char *out)
{
    unsigned i, *w = (unsigned *)out;
    for (i = 0; i < 128; i++)
        w[i] = (lba * 2654435761u) ^ (tag * 40503u) ^ (i * 69069u) ^ 0xA5C3E1F7u;
}

/* The cache's counters, from SYS's STAT (GLOS_STAT_CACHE's JSON line). */
struct st { unsigned hits, misses, calls, ide, direct; int ok; };

static unsigned num(const char *j, const char *key)
{
    const char *p = strstr(j, key);
    return p ? (unsigned)strtoul(p + strlen(key), 0, 10) : 0;
}

/* SYS STAT by GLOS's entry point (DPMI 0A00h "GLOS"; libglos's call): 0, or -1. */
static int sys_stat(unsigned kind, char *buf, unsigned room)
{
    static struct { unsigned long off; unsigned short sel; } entry;
    static int state;
    struct glos_sys_stat q;
    unsigned a = GLOS_SYS_STAT, b, c = 0, d = 0;
    unsigned char failed;
    __dpmi_paddr p;
    if (!state)
        state = __dpmi_get_vendor_specific_api_entry_point("GLOS", &p) == 0 ? (entry.off = p.offset32,
                                                                              entry.sel = p.selector, 1) : -1;
    if (state < 0)
        return -1;
    memset(&q, 0, sizeof q);
    q.size = sizeof q, q.kind = kind, q.buffer = (unsigned)buf, q.room = room;
    b = (unsigned)&q;
    __asm__ __volatile__("lcall *%[e]\n\tsetc %[f]"
                         : "+a"(a), "+b"(b), "+c"(c), "+d"(d), [f] "=m"(failed)
                         : [e] "m"(entry)
                         : "esi", "edi", "cc", "memory");
    return failed ? -1 : 0;
}

static struct st stats(void)
{
    static char j[2048];
    struct st s;
    memset(&s, 0, sizeof s);
    memset(j, 0, sizeof j);
    if (sys_stat(GLOS_STAT_CACHE, j, sizeof j - 1) != 0)
        return s;
    s.ok = 1;
    s.hits = num(j, "\"hits\":");
    s.misses = num(j, "\"misses\":");
    s.calls = num(j, "\"calls\":");
    s.ide = num(j, "\"ide_calls\":");
    s.direct = num(j, "\"direct\":");
    return s;
}

/* One INT 13h: by 0300h, or (real) by the thunk's INT instruction. The DOS block: DAP at 0, data at 16. */
static void i13(__dpmi_regs *r, int real)
{
    r->x.ss = r->x.sp = 0;
    if (real) {
        r->x.cs = (unsigned short)thunk_seg;
        r->x.ip = 0;
        __dpmi_simulate_real_mode_procedure_retf(r);
    } else {
        __dpmi_int(0x13, r);
    }
}

/* n sectors at lba by LBA (42h/43h), or one by CHS (02h); data in sec[]. 0, or AH | 100h (CF). */
static unsigned xfer(int write, int chs, int real, unsigned lba, unsigned n)
{
    __dpmi_regs r;
    unsigned char dap[16];
    unsigned base = (unsigned)dos_seg << 4;
    memset(&r, 0, sizeof r);
    if (write)
        dosmemput(sec, n * 512, base + 16);
    if (chs) {
        unsigned c = lba / (heads * spt), h = (lba / spt) % heads, s = lba % spt + 1;
        r.h.ah = 0x02;
        r.h.al = (unsigned char)n;
        r.x.cx = (unsigned short)(((c & 0xFF) << 8) | ((c >> 2) & 0xC0) | s);
        r.h.dh = (unsigned char)h;
        r.x.es = (unsigned short)dos_seg;
        r.x.bx = 16;
    } else {
        memset(dap, 0, 16);
        dap[0] = 16;
        *(unsigned short *)(dap + 2) = (unsigned short)n;
        *(unsigned short *)(dap + 4) = 16;
        *(unsigned short *)(dap + 6) = (unsigned short)dos_seg;
        *(unsigned *)(dap + 8) = lba;
        dosmemput(dap, 16, base);
        r.h.ah = write ? 0x43 : 0x42;
        r.x.ds = (unsigned short)dos_seg;
        r.x.si = 0;
    }
    r.h.dl = (unsigned char)drive;
    i13(&r, real);
    if (r.x.flags & 1)
        return 0x100 | r.h.ah;
    if (!write)
        dosmemget(base + 16, n * 512, sec);
    return 0;
}

/* Sectors [lba, lba + n) of sec[] against the pattern with tag: 1 if all are it. */
static int is(unsigned lba, unsigned n, unsigned tag)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        pattern(lba + i, tag, want);
        if (memcmp(want, sec + i * 512, 512))
            return 0;
    }
    return 1;
}

static int pio_wait(unsigned base, unsigned want_bits, int err)    /* BSY clear, want_bits set; err: ERR fails */
{
    long i;
    for (i = 0; i < 2000000L; i++) {
        unsigned s = inportb(base + 7);
        if (!(s & 0x80) && (s & want_bits) == want_bits)
            return err && (s & 1) ? -1 : 0;
    }
    return -2;
}

/* One sector by the IDE ports (master, LBA 28), the device's interrupt off (nIEN): as DSKTORT's. */
static int pio_write(unsigned base, unsigned lba, const unsigned char *data)
{
    unsigned i;
    int r;
    outportb(base + 0x206, 0x02);
    if (pio_wait(base, 0, 0) != 0)
        return -1;
    outportb(base + 6, 0xE0 | ((lba >> 24) & 0x0F));
    if (pio_wait(base, 0x40, 0) != 0)
        return -3;
    outportb(base + 2, 1);
    outportb(base + 3, lba & 0xFF);
    outportb(base + 4, (lba >> 8) & 0xFF);
    outportb(base + 5, (lba >> 16) & 0xFF);
    outportb(base + 7, 0x30);                   /* WRITE SECTORS */
    if (pio_wait(base, 0x08, 1) != 0)
        return -2;
    for (i = 0; i < 256; i++)
        outportw(base, ((const unsigned short *)data)[i]);
    r = pio_wait(base, 0, 1);
    inportb(base + 7);
    outportb(base + 0x206, 0x00);
    return r;
}

/* FILE once: its CRC-32 by 16 KB reads, and that of 256 4 KB reads at offsets from a fixed seed. 0, or -1. */
static int file_pass(const char *path, unsigned *whole, unsigned *seek, unsigned long *bytes)
{
    static unsigned char buf[16384];
    unsigned c = ~0u, s = ~0u, seed = 12345, i;
    long size;
    int fd = open(path, O_RDONLY | O_BINARY), n;
    *bytes = 0, *whole = *seek = 0;
    if (fd < 0)
        return -1;
    while ((n = read(fd, buf, sizeof buf)) > 0) {
        c = crc(c, buf, (unsigned)n);
        *bytes += (unsigned long)n;
    }
    size = lseek(fd, 0, SEEK_END);
    for (i = 0; size > 4096 && i < 256; i++) {
        seed = seed * 1103515245u + 12345u;
        lseek(fd, (long)((seed >> 8) % (unsigned long)(size - 4096)) & ~511L, SEEK_SET);
        if ((n = read(fd, buf, 4096)) != 4096)
            break;
        s = crc(s, buf, 4096);
    }
    close(fd);
    *whole = ~c;
    *seek = ~s;
    return i == 256 ? 0 : -1;
}

/* [lba, lba + RAW_N) by INT 13h 42h, RAW_CALL a call, 0300h and the V86 trap in turn: its CRC-32, *ok if it is
   pattern tag throughout and every call worked. */
static unsigned raw_pass(unsigned lba, unsigned tag, int *ok)
{
    unsigned c = ~0u, i;
    *ok = 1;
    for (i = 0; i < RAW_N; i += RAW_CALL) {
        if (xfer(0, 0, (i / RAW_CALL) & 1, lba + i, RAW_CALL) != 0) {
            *ok = 0;
            continue;
        }
        *ok &= is(lba + i, RAW_CALL, tag);
        c = crc(c, sec, RAW_CALL * 512);
    }
    return ~c;
}

static int setup(void)
{
    __dpmi_regs r;
    unsigned char code[3] = { 0xCD, 0x13, 0xCB };       /* INT 13h; RETF */
    if ((dos_seg = __dpmi_allocate_dos_memory((16 + RAW_CALL * 512 + 15) / 16, &dos_sel)) == -1
        || (thunk_seg = __dpmi_allocate_dos_memory(1, &thunk_sel)) == -1)
        return -1;
    dosmemput(code, 3, (unsigned)thunk_seg << 4);
    memset(&r, 0, sizeof r);
    r.h.ah = 0x08;
    r.h.dl = (unsigned char)drive;
    i13(&r, 0);
    if (r.x.flags & 1)
        return -1;
    heads = r.h.dh + 1u, spt = r.h.cl & 63u;
    return heads && spt ? 0 : -1;
}

static int prep(unsigned lba)
{
    unsigned i, k;
    for (i = 0; i < PREP_N; i += RAW_CALL) {
        unsigned n = PREP_N - i < RAW_CALL ? PREP_N - i : RAW_CALL;
        for (k = 0; k < n; k++)
            pattern(lba + i + k, 1, sec + k * 512);
        if (xfer(1, 0, 0, lba + i, n) != 0) {
            printf("DCACHE prep ok=0 lba=%u\n", lba + i);
            return 1;
        }
    }
    printf("DCACHE prep ok=1\n");
    return 0;
}

static int check(unsigned lba)
{
    int raw_ok, wr, pio_new, pio_old;
    wr = xfer(0, 0, 0, lba, WR_N) == 0 && is(lba, WR_N, 2);
    raw_pass(lba + RAW_AT, 1, &raw_ok);
    pio_new = xfer(0, 0, 0, lba + PIO_AT, 1) == 0 && is(lba + PIO_AT, 1, 3);
    pio_old = !pio_new && is(lba + PIO_AT, 1, 1);
    printf("DCACHE check write=%s raw=%s pio=%s\n", wr ? "ok" : "bad", raw_ok ? "ok" : "bad",
           pio_new ? "new" : pio_old ? "stale" : "other");
    return !(wr && raw_ok);
}

int main(int argc, char **argv)
{
    struct st a, b;
    unsigned lba, whole = 0, seek = 0, pio = 0, i, w0 = 0, s0 = 0, rc0 = 0;
    unsigned long bytes;
    int ok = 1, pass, rok, wr;

    crc_init();
    if (argc >= 4 && (!strcasecmp(argv[1], "/PREP") || !strcasecmp(argv[1], "/CHECK"))) {
        drive = (int)strtol(argv[2], 0, 16);
        lba = (unsigned)strtoul(argv[3], 0, 0);
        if (setup() != 0) {
            printf("DCACHE error=setup ok=0\n");
            return 1;
        }
        return !strcasecmp(argv[1], "/PREP") ? prep(lba) : check(lba);
    }
    if (argc < 4) {
        printf("usage: DCACHE FILE DRIVE LBA [PIOBASE] | /PREP DRIVE LBA | /CHECK DRIVE LBA\n");
        return 2;
    }
    drive = (int)strtol(argv[2], 0, 16);
    lba = (unsigned)strtoul(argv[3], 0, 0);
    if (argc > 4)
        pio = (unsigned)strtoul(argv[4], 0, 16);
    if (setup() != 0) {
        printf("DCACHE error=setup ok=0\n");
        return 1;
    }

    for (pass = 1; pass <= 2; pass++) {         /* the file, twice */
        a = stats();
        if (file_pass(argv[1], &whole, &seek, &bytes) != 0)
            ok = 0;
        b = stats();
        printf("DCACHE file pass=%d crc=%08x seek=%08x bytes=%lu hits=%u misses=%u calls=%u ide=%u direct=%u "
               "stat=%d\n", pass, whole, seek, bytes, b.hits - a.hits, b.misses - a.misses, b.calls - a.calls,
               b.ide - a.ide, b.direct, a.ok && b.ok);
        if (pass == 1)
            w0 = whole, s0 = seek;
        else if (whole != w0 || seek != s0)
            ok = 0;
    }
    for (pass = 1; pass <= 2; pass++) {         /* raw sectors, twice */
        unsigned rc;
        a = stats();
        rc = raw_pass(lba + RAW_AT, 1, &rok);
        b = stats();
        printf("DCACHE raw pass=%d crc=%08x ok=%d hits=%u misses=%u calls=%u ide=%u\n", pass, rc, rok,
               b.hits - a.hits, b.misses - a.misses, b.calls - a.calls, b.ide - a.ide);
        ok &= rok;
        if (pass == 1)
            rc0 = rc;
        else if (rc != rc0)
            ok = 0;
    }
    /* A write by INT 13h, read back: the new data (LBA and CHS alike). */
    wr = xfer(0, 0, 0, lba, WR_N) == 0 && is(lba, WR_N, 1);
    for (i = 0; i < WR_N; i++)
        pattern(lba + i, 2, sec + i * 512);
    wr &= xfer(1, 0, 1, lba, WR_N) == 0;
    memset(sec, 0, sizeof sec);
    wr &= xfer(0, 0, 0, lba, WR_N) == 0 && is(lba, WR_N, 2);
    memset(sec, 0, sizeof sec);
    wr &= xfer(0, 1, 1, lba + 5, 1) == 0 && is(lba + 5, 1, 2);
    printf("DCACHE write ok=%d\n", wr);
    ok &= wr;
    if (pio) {                                  /* behind the cache's back, then read again in the session */
        int got = xfer(0, 0, 0, lba + PIO_AT, 1) == 0 && is(lba + PIO_AT, 1, 1), e;
        pattern(lba + PIO_AT, 3, sec);
        e = pio_write(pio, lba + PIO_AT, sec);
        memset(sec, 0, 512);
        if (xfer(0, 0, 1, lba + PIO_AT, 1) != 0)
            got = 0;
        printf("DCACHE pio wrote=%d before=%s after=%s\n", e == 0, got ? "ok" : "bad",
               is(lba + PIO_AT, 1, 1) ? "stale" : is(lba + PIO_AT, 1, 3) ? "new" : "other");
        ok &= got && e == 0;
    }
    printf("DCACHE end ok=%d\n", ok);
    return !ok;
}
