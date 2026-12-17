/* vds_test: kernel/vm/vds.c (VDS 1.0 for native machines) over a machine of its own: 640 KB whose frames break at
 * 50000h (two physical runs), video and BIOS pages no memory of its own (but its text screen), buffers from a pool
 * of malloc's at made-up physical addresses that honours the alignment asked. Each function and its errors as the
 * specification has them; copies checked byte for byte; every buffer given back at the end but those vds_end keeps.
 * "vds_test: 0 failures" when all held. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../kernel/vm/vds.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static unsigned char mem[0x100000];
#define RUN1 0x00400000ul               /* pages 00h-4Fh */
#define RUN2 0x00A30000ul               /* pages 50h-9Fh: 0A30000h + 0, so 64 KB boundaries fall inside */
#define TEXT 0x00700000ul               /* B8000h-BFFFFh */

static unsigned long f_phys(void *c, unsigned long lin)
{
    unsigned long pg = lin >> 12, o = lin & 0xFFF;

    (void)c;
    if (lin >= 0x100000)
        return VDS_NONE;
    if (pg < 0x50)
        return RUN1 + (pg << 12) + o;
    if (pg < 0xA0)
        return RUN2 + ((pg - 0x50) << 12) + o;
    if (pg >= 0xB8 && pg < 0xC0)
        return TEXT + ((pg - 0xB8) << 12) + o;
    return VDS_NONE;
}

static unsigned char *f_at(void *c, unsigned long lin) { (void)c; return lin < sizeof mem ? mem + lin : 0; }

/* the buffers: up to 8 at once, each its own malloc'd 128 KB, at 1000000h + n * 100000h + a start that makes the
   alignment asked hold (or, with `cross` set, one that breaks it: the test's own check) */
#define POOL 8
static unsigned char *pool[POOL];
static unsigned long pool_phys[POOL];
static unsigned pool_pages[POOL];
static int out, cross;

static unsigned long f_alloc(void *c, unsigned pages, unsigned long align)
{
    int i;
    unsigned long base;

    (void)c;
    for (i = 0; i < POOL && pool[i]; i++)
        ;
    if (i == POOL)
        return 0;
    base = 0x1000000ul + (unsigned long)i * 0x100000ul + 0xF000ul;    /* (one page short of a 64 KB boundary) */
    if (align && !cross && base / align != (base + pages * 4096ul - 1) / align)
        base = (base / align + 1) * align;
    pool[i] = calloc(1, 0x20000);
    pool_phys[i] = base, pool_pages[i] = pages;
    out++;
    return base;
}

static int pool_of(unsigned long phys)
{
    int i;

    for (i = 0; i < POOL; i++)
        if (pool[i] && phys >= pool_phys[i] && phys < pool_phys[i] + pool_pages[i] * 4096ul)
            return i;
    return -1;
}

static void f_free(void *c, unsigned long phys, unsigned pages)
{
    int i = pool_of(phys);

    (void)c;
    if (i < 0 || pool_phys[i] != phys || pool_pages[i] != pages) {
        printf("FAIL: buffer %lx (%u pages) given back is none given\n", phys, pages);
        fails++;
        return;
    }
    free(pool[i]), pool[i] = 0;
    out--;
}

static unsigned char *f_buf_at(void *c, unsigned long phys)
{
    int i = pool_of(phys);

    (void)c;
    if (i < 0) {
        printf("FAIL: buffer byte %lx is none given\n", phys);
        fails++;
        exit(1);
    }
    return pool[i] + (phys - pool_phys[i]);
}

static int bufs_out;                            /* buf_at's pointers (vds.c's) not yet given back by buf_done */
static unsigned char *f_buf_at_op(void *c, unsigned long phys) { bufs_out++; return f_buf_at(c, phys); }
static void f_buf_done(void *c, unsigned char *p) { (void)c; (void)p; bufs_out--; }

static struct vds v;
static struct vds_regs r;

static void call(unsigned ax, unsigned dx, unsigned es, unsigned di)
{
    memset(&r, 0, sizeof r);
    r.ax = (unsigned short)ax, r.dx = (unsigned short)dx, r.es = (unsigned short)es, r.di = (unsigned short)di;
    vds_call(&v, &r);
}

/* a DDS at 0100:0000 (1000h) */
#define DDS 0x1000ul
static void dds(unsigned long size, unsigned seg, unsigned long off, unsigned id)
{
    unsigned char *p = mem + DDS;

    memset(p, 0, 16);
    p[0] = (unsigned char)size, p[1] = (unsigned char)(size >> 8), p[2] = (unsigned char)(size >> 16), p[3] = (unsigned char)(size >> 24);
    p[4] = (unsigned char)off, p[5] = (unsigned char)(off >> 8), p[6] = (unsigned char)(off >> 16), p[7] = (unsigned char)(off >> 24);
    p[8] = (unsigned char)seg, p[9] = (unsigned char)(seg >> 8);
    p[10] = (unsigned char)id, p[11] = (unsigned char)(id >> 8);
}
static unsigned long d32(unsigned long o) { return mem[o] | (unsigned long)mem[o + 1] << 8 | (unsigned long)mem[o + 2] << 16 | (unsigned long)mem[o + 3] << 24; }
static unsigned d16(unsigned long o) { return mem[o] | (unsigned)mem[o + 1] << 8; }
#define D_SIZE  d32(DDS)
#define D_ID    d16(DDS + 10)
#define D_PHYS  d32(DDS + 12)

static unsigned long held_lin, held_size;
static int helds;
static void held(void *c, unsigned long lin, unsigned long size) { (void)c; held_lin = lin, held_size = size, helds++; }

int main(void)
{
    static const struct vds_ops ops = { 0, f_phys, f_at, f_alloc, f_free, f_buf_at_op, f_buf_done };
    unsigned long i, p, bp;
    unsigned id, bufs;
    unsigned long kept;
    int k;

    for (i = 0; i < sizeof mem; i++)
        mem[i] = (unsigned char)(i * 7 + (i >> 8));
    vds_init(&v, &ops);

    call(0x8102, 0, 0, 0);
    CHECK(!r.cf && r.ax == 0x0100 && r.bx == VDS_PRODUCT && r.si == 1 && r.di == 0 && r.dx == 0,
          "8102h ax=%x bx=%x si:di=%x:%x dx=%x", r.ax, r.bx, r.si, r.di, r.dx);
    call(0x8101, 0, 0, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x0F && (r.ax >> 8) == 0x81, "8101h ax=%x", r.ax);

    /* 8103h: a contiguous region: its own address, no buffer; unlocked */
    dds(0x2000, 0x1000, 0x10, 0x5555);
    call(0x8103, 0, 0x100, 0);
    CHECK(!r.cf && D_PHYS == RUN1 + 0x10010 && D_ID == 0 && D_SIZE == 0x2000, "lock phys=%lx id=%u", D_PHYS, D_ID);
    call(0x8104, 0, 0x100, 0);
    CHECK(!r.cf, "unlock al=%x", r.ax & 0xFF);
    CHECK(!v.lock[0].used, "the lock still held after its unlock");
    /* a zero size: lin's address, nothing held */
    dds(0, 0x2000, 0x34, 0);
    call(0x8103, 0, 0x100, 0);
    CHECK(!r.cf && D_PHYS == RUN1 + 0x20034 && !v.lock[0].used, "size 0: cf=%d phys=%lx", r.cf, D_PHYS);
    /* an unlock that matches none: done */
    dds(0x100, 0x3000, 0, 0);
    call(0x8104, 0, 0x100, 0);
    CHECK(!r.cf, "unlock of none: al=%x", r.ax & 0xFF);

    /* across the break at 50000h, no buffer allowed: 01h, the size that would do */
    dds(0x2000, 0x4F00, 0x800, 0);
    call(0x8103, 0x04, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x01 && D_SIZE == 0x800, "across the break: al=%x size=%lx", r.ax & 0xFF, D_SIZE);
    /* ... with one (copied in), then written there and copied out at its unlock */
    dds(0x2000, 0x4F00, 0x800, 0);
    call(0x8103, 0x02, 0x100, 0);
    id = D_ID, bp = D_PHYS;
    CHECK(!r.cf && id == 1 && out == 1 && bp == pool_phys[0], "buffered lock: cf=%d id=%u phys=%lx", r.cf, id, bp);
    CHECK(!r.cf && !memcmp(f_buf_at(0, bp), mem + 0x4F800, 0x2000), "buffered lock: its bytes not copied in");
    if (!r.cf) {
        for (i = 0; i < 0x2000; i++)
            f_buf_at(0, bp + i)[0] = (unsigned char)(0xA5 ^ i);
        call(0x8104, 0x02, 0x100, 0);
        for (k = 0, i = 0; i < 0x2000; i++)
            k += mem[0x4F800 + i] != (unsigned char)(0xA5 ^ i);
        CHECK(!r.cf && !k && out == 0 && !v.lock[0].used, "buffered unlock: cf=%d bytes wrong=%d out=%d", r.cf, k, out);
    }
    /* contiguous but across 64 KB: pages 6Eh-71h are RUN2 + 1E000h-21FFFh, across 0A50000h (64 KB's, not 128 KB's);
       DX bit 4 */
    dds(0x4000, 0x6E00, 0, 0);
    call(0x8103, 0x14, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x02 && D_SIZE == 0x2000, "across 64 KB: al=%x size=%lx", r.ax & 0xFF, D_SIZE);
    dds(0x4000, 0x6E00, 0, 0);
    call(0x8103, 0x10, 0x100, 0);
    p = D_PHYS;
    CHECK(!r.cf && D_ID == 1 && p / 0x10000 == (p + 0x3FFF) / 0x10000, "64 KB buffer: cf=%d phys=%lx", r.cf, p);
    call(0x8104, 0, 0x100, 0);
    CHECK(!r.cf && out == 0, "64 KB buffer back: cf=%d out=%d", r.cf, out);
    /* ... and 128 KB (bit 5): no boundary of its crossed, one piece */
    dds(0x4000, 0x6E00, 0, 0);
    call(0x8103, 0x20, 0x100, 0);
    CHECK(!r.cf && D_ID == 0 && D_PHYS == RUN2 + 0x1E000, "128 KB: cf=%d id=%u phys=%lx", r.cf, D_ID, D_PHYS);
    call(0x8104, 0, 0x100, 0);

    /* not its memory: A0000h's page, above 1 MB, its BIOS page; a DDS above 1 MB */
    dds(0x10, 0xA000, 0, 0);
    call(0x8103, 0, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x07, "A0000h: al=%x", r.ax & 0xFF);
    dds(0x10, 0xFFFF, 0x20, 0);
    call(0x8103, 0, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x07, "above 1 MB: al=%x", r.ax & 0xFF);
    dds(0x2000, 0x9F00, 0, 0);
    call(0x8103, 0, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x07, "9F000h on into A0000h: al=%x", r.ax & 0xFF);
    call(0x8103, 0, 0xFFFF, 0x20);
    CHECK(r.cf && (r.ax & 0xFF) == 0x07, "a DDS above 1 MB: al=%x", r.ax & 0xFF);
    /* its text screen is its own */
    dds(0x1000, 0xB800, 0, 0);
    call(0x8103, 0, 0x100, 0);
    CHECK(!r.cf && D_PHYS == TEXT, "B8000h: cf=%d phys=%lx", r.cf, D_PHYS);
    call(0x8104, 0, 0x100, 0);
    /* too big for a buffer */
    dds(0x20000, 0x4000, 0, 0);
    call(0x8103, 0, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x05, "too big: al=%x", r.ax & 0xFF);
    CHECK(out == 0, "out=%d after the refusals", out);

    /* 8105h: runs across the break */
    dds(0x3000, 0x4F00, 0x800, 0);
    mem[DDS + 12] = 4, mem[DDS + 13] = 0;
    call(0x8105, 0, 0x100, 0);
    CHECK(!r.cf && d16(DDS + 14) == 2 && d32(DDS + 16) == RUN1 + 0x4F800 && d32(DDS + 20) == 0x800
          && d32(DDS + 24) == RUN2 && d32(DDS + 28) == 0x2800,
          "runs: cf=%d used=%u %lx/%lx %lx/%lx", r.cf, d16(DDS + 14), d32(DDS + 16), d32(DDS + 20), d32(DDS + 24), d32(DDS + 28));
    call(0x8106, 0, 0x100, 0);
    CHECK(!r.cf && !v.lock[0].used, "runs unlocked: cf=%d", r.cf);
    /* ... one entry only: 09h, 2 needed, the first run's bytes */
    dds(0x3000, 0x4F00, 0x800, 0);
    mem[DDS + 12] = 1, mem[DDS + 13] = 0;
    call(0x8105, 0, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x09 && d16(DDS + 14) == 2 && D_SIZE == 0x800 && !v.lock[0].used,
          "runs, too few: al=%x used=%u size=%lx", r.ax & 0xFF, d16(DDS + 14), D_SIZE);
    /* ... its pages (bit 6): BX the offset, 4 entries */
    dds(0x3000, 0x4F00, 0x800, 0);
    mem[DDS + 12] = 4, mem[DDS + 13] = 0;
    call(0x8105, 0x40, 0x100, 0);
    CHECK(!r.cf && r.bx == 0x800 && d16(DDS + 14) == 4 && d32(DDS + 16) == ((RUN1 + 0x4F000) | 1)
          && d32(DDS + 20) == (RUN2 | 1) && d32(DDS + 28) == ((RUN2 + 0x2000) | 1),
          "pages: cf=%d bx=%x used=%u %lx %lx %lx", r.cf, r.bx, d16(DDS + 14), d32(DDS + 16), d32(DDS + 20), d32(DDS + 28));
    call(0x8106, 0, 0x100, 0);
    /* ... into A0000h: refused, but for bit 7 (a 0 entry there) */
    dds(0x2000, 0x9F00, 0, 0);
    mem[DDS + 12] = 4, mem[DDS + 13] = 0;
    call(0x8105, 0x40, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x07, "pages into A0000h: al=%x", r.ax & 0xFF);
    dds(0x2000, 0x9F00, 0, 0);
    mem[DDS + 12] = 4, mem[DDS + 13] = 0;
    call(0x8105, 0xC0, 0x100, 0);
    CHECK(!r.cf && d16(DDS + 14) == 2 && d32(DDS + 16) == ((RUN2 + 0x4F000) | 1) && d32(DDS + 20) == 0,
          "present pages only: cf=%d used=%u %lx %lx", r.cf, d16(DDS + 14), d32(DDS + 16), d32(DDS + 20));
    call(0x8106, 0, 0x100, 0);
    CHECK(!v.lock[0].used, "scatter/gather locks left");

    /* 8107h-810Ah: a buffer, copies in and out, its errors */
    dds(0x3000, 0x2000, 0, 0);
    call(0x8107, 0, 0x100, 0);
    id = D_ID, bp = D_PHYS;
    CHECK(!r.cf && id == 1 && out == 1, "8107h: cf=%d id=%u out=%d", r.cf, id, out);
    CHECK(vds_buf_has(&v, bp) && vds_buf_has(&v, bp + 0x2FFF) && !vds_buf_has(&v, bp + 0x3000) && !vds_buf_has(&v, bp - 1),
          "vds_buf_has around %lx", bp);
    dds(0x200, 0x2000, 0x40, id);
    memset(mem + 0x20040, 0x3C, 0x200);
    memset(&r, 0, sizeof r), r.ax = 0x8109, r.es = 0x100, r.di = 0, r.bx = 0, r.cx = 0x100;
    vds_call(&v, &r);
    CHECK(!r.cf && f_buf_at(0, bp + 0x100)[0] == 0x3C && f_buf_at(0, bp + 0x2FF)[0] == 0x3C && f_buf_at(0, bp + 0x300)[0] == 0,
          "8109h: cf=%d", r.cf);
    memset(&r, 0, sizeof r), r.ax = 0x810A, r.es = 0x100, r.di = 0, r.bx = 0, r.cx = 0x0FF;
    memset(mem + 0x20040, 0, 0x200);
    vds_call(&v, &r);
    CHECK(!r.cf && mem[0x20040] == 0 && mem[0x20041] == 0x3C && mem[0x2023F] == 0x3C, "810Ah: cf=%d", r.cf);
    memset(&r, 0, sizeof r), r.ax = 0x8109, r.es = 0x100, r.di = 0, r.bx = 0, r.cx = 0x2F00;
    vds_call(&v, &r);
    CHECK(r.cf && (r.ax & 0xFF) == 0x0B, "past its end: al=%x", r.ax & 0xFF);
    memset(&r, 0, sizeof r), r.ax = 0x8109, r.es = 0x100, r.di = 0, r.bx = 1, r.cx = 0;
    vds_call(&v, &r);
    CHECK(r.cf && (r.ax & 0xFF) == 0x0B, "BX:CX 10000h: al=%x", r.ax & 0xFF);
    dds(0x10, 0x2000, 0, 3);
    call(0x8109, 0, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x0A, "no buffer 3: al=%x", r.ax & 0xFF);
    dds(0x10, 0x2000, 0, id);
    call(0x8108, 0, 0x100, 0);
    CHECK(!r.cf && out == 0 && !vds_buf_has(&v, bp), "8108h: cf=%d out=%d", r.cf, out);
    call(0x8108, 0, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x0A, "8108h again: al=%x", r.ax & 0xFF);
    dds(0x10001, 0x2000, 0, 0);
    call(0x8107, 0, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x05, "8107h 64 KB + 1: al=%x", r.ax & 0xFF);
    for (k = 0; k < VDS_BUFS; k++) {
        dds(0x1000, 0x2000, 0, 0);
        call(0x8107, 0, 0x100, 0);
        CHECK(!r.cf && D_ID == (unsigned)k + 1, "buffer %d: cf=%d id=%u", k, r.cf, D_ID);
    }
    dds(0x1000, 0x2000, 0, 0);
    call(0x8107, 0, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x04 && out == VDS_BUFS, "one too many: al=%x out=%d", r.ax & 0xFF, out);
    for (k = 1; k <= VDS_BUFS; k++) {
        dds(0, 0, 0, (unsigned)k);
        call(0x8108, 0, 0x100, 0);
    }
    CHECK(out == 0, "out=%d after the buffers", out);

    /* 810Bh, 810Ch */
    memset(&r, 0, sizeof r), r.ax = 0x810B, r.bx = 8;
    vds_call(&v, &r);
    CHECK(r.cf && (r.ax & 0xFF) == 0x0C, "channel 8: al=%x", r.ax & 0xFF);
    memset(&r, 0, sizeof r), r.ax = 0x810C, r.bx = 5;
    vds_call(&v, &r);
    CHECK(r.cf && (r.ax & 0xFF) == 0x0E, "on at 0: al=%x", r.ax & 0xFF);
    memset(&r, 0, sizeof r), r.ax = 0x810B, r.bx = 5;
    vds_call(&v, &r);
    vds_call(&v, &r);
    memset(&r, 0, sizeof r), r.ax = 0x810C, r.bx = 5;
    vds_call(&v, &r);
    CHECK(!r.cf && !r.zf, "on once of two: cf=%d zf=%d", r.cf, r.zf);
    memset(&r, 0, sizeof r), r.ax = 0x810C, r.bx = 5;
    vds_call(&v, &r);
    CHECK(!r.cf && r.zf, "on twice of two: cf=%d zf=%d", r.cf, r.zf);
    for (k = 0; k < 255; k++) {
        memset(&r, 0, sizeof r), r.ax = 0x810B, r.bx = 0;
        vds_call(&v, &r);
    }
    memset(&r, 0, sizeof r), r.ax = 0x810B, r.bx = 0;
    vds_call(&v, &r);
    CHECK(r.cf && (r.ax & 0xFF) == 0x0D, "the 256th off: al=%x", r.ax & 0xFF);

    /* the table full: 03h */
    for (k = 0; k < VDS_LOCKS; k++) {
        dds(0x100, 0x3000 + (unsigned)k * 0x10, 0, 0);
        call(0x8103, 0, 0x100, 0);
    }
    dds(0x100, 0x5000, 0, 0);
    call(0x8103, 0, 0x100, 0);
    CHECK(r.cf && (r.ax & 0xFF) == 0x03, "lock %d of %d: al=%x", VDS_LOCKS + 1, VDS_LOCKS, r.ax & 0xFF);
    for (k = 0; k < VDS_LOCKS; k++) {
        dds(0x100, 0x3000 + (unsigned)k * 0x10, 0, 0);
        call(0x8104, 0, 0x100, 0);
    }
    for (k = 0; k < VDS_LOCKS; k++)
        CHECK(!v.lock[k].used, "lock %d left", k);

    /* the end: a region still locked named, a buffer still held kept (not given back) */
    dds(0x1800, 0x6000, 0x100, 0);
    call(0x8103, 0, 0x100, 0);
    dds(0x2000, 0x4F00, 0x800, 0);
    call(0x8103, 0, 0x100, 0);                  /* (a buffer standing in: kept, not named) */
    dds(0x2100, 0, 0, 0);
    call(0x8107, 0, 0x100, 0);
    k = (int)vds_end(&v, held, &bufs, &kept);
    CHECK(k == 1 && helds == 1 && held_lin == 0x60100 && held_size == 0x1800 && bufs == 2 && kept == 0x2000 + 0x3000
          && out == 2, "end: locks=%d helds=%d %lx/%lx bufs=%u kept=%lx out=%d", k, helds, held_lin, held_size, bufs,
          kept, out);
    k = (int)vds_end(&v, held, &bufs, &kept);
    CHECK(k == 0 && bufs == 0 && kept == 0 && helds == 1, "end twice: locks=%d bufs=%u", k, bufs);

    CHECK(bufs_out == 0, "buf_at's pointers not all given back: %d", bufs_out);      /* (each kmap its kunmap) */
    printf("vds_test: %d failures\n", fails);
    return fails != 0;
}
