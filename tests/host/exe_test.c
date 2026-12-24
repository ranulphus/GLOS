/* exe_test: kernel/ndos/exe.c, .COM and .EXE files as DOS loads them (RBIL INT 21h 4Bh and table 01594): the
 * image's size from the pages and the last page's bytes, memory needed and wanted, loading high, relocations,
 * the registers a program starts with. "exe_test: 0 failures" when all held. */
#include <stdio.h>
#include <string.h>

#include "../../kernel/ndos/exe.h"

static unsigned char kbuf[DOS_EXE_KIND_BUF];      /* (the caller's buffer for dos_exe_glos_kind) */

static int fails;

#define CHECK(cond, ...)                                                                                       \
    do {                                                                                                       \
        if (!(cond)) {                                                                                         \
            printf("FAIL %s:%d: ", __func__, __LINE__);                                                        \
            printf(__VA_ARGS__);                                                                               \
            printf("\n");                                                                                      \
            fails++;                                                                                           \
        }                                                                                                      \
    } while (0)

static void w16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

/* An .EXE header: signature, last page's bytes, pages, relocations, header paragraphs, min, max, SS, SP, IP, CS,
   relocation table offset. */
static void header(unsigned char *h, const char *sig, unsigned last, unsigned pages, unsigned nrel, unsigned hdr,
                   unsigned min, unsigned max, unsigned ss, unsigned sp, unsigned ip, unsigned cs, unsigned reloff)
{
    memset(h, 0, 64);
    h[0] = (unsigned char)sig[0];
    h[1] = (unsigned char)sig[1];
    w16(h + 2, last);
    w16(h + 4, pages);
    w16(h + 6, nrel);
    w16(h + 8, hdr);
    w16(h + 10, min);
    w16(h + 12, max);
    w16(h + 14, ss);
    w16(h + 16, sp);
    w16(h + 20, ip);
    w16(h + 22, cs);
    w16(h + 24, reloff);
}

static void t_com(void)
{
    unsigned char h[64] = { 0xB8, 0x00, 0x4C, 0xCD, 0x21 };     /* mov ax,4C00h; int 21h */
    struct dos_exe x;
    struct dos_regs0 r;
    unsigned long need, want;

    CHECK(dos_exe_header(h, 5, 1000, &x) == 0 && !x.exe && x.image_len == 1000, "a .COM");
    dos_exe_memory(&x, 1000, &need, &want);
    CHECK(need == 0x10 + 63 && want == 0xFFFF, "memory: %lx %lx", need, want);
    dos_exe_regs(&x, 0x1234, 0x9000, 1, 0, &r);
    CHECK(r.cs == 0x1234 && r.ds == 0x1234 && r.es == 0x1234 && r.ss == 0x1234 && r.ip == 0x100 &&
          r.sp == 0xFFFE && r.push0 && r.ax == 0xFF00, "registers: cs %x ip %x sp %x ax %x", r.cs, r.ip, r.sp, r.ax);
    dos_exe_regs(&x, 0x1234, 0x800, 0, 0, &r);
    CHECK(r.sp == 0x7FFE && r.ax == 0xFFFF, "a small block: sp %x ax %x", r.sp, r.ax);
    CHECK(dos_exe_header(h, 1, 1, &x) == 0 && !x.exe, "a 1-byte file");
}

static void t_exe(void)
{
    unsigned char h[64];
    struct dos_exe x;
    struct dos_regs0 r;
    unsigned long need, want;

    /* 3 pages, 80 bytes in the last: 1,104 bytes; a 2-paragraph header: a 1,072-byte image, 67 paragraphs. */
    header(h, "MZ", 80, 3, 2, 2, 0x10, 0xFFFF, 0x40, 0x200, 0x10, 0x01, 0x1C);
    CHECK(dos_exe_header(h, 64, 2000, &x) == 0 && x.exe && x.image_off == 32 && x.image_len == 1072 &&
          x.image_paras == 67 && x.nrel == 2 && x.rel_off == 0x1C && !x.high, "header: %d %lu %lu %lu", x.exe,
          x.image_off, x.image_len, x.image_paras);
    dos_exe_memory(&x, 2000, &need, &want);
    CHECK(need == 0x10 + 67 + 0x10 && want == 0xFFFF, "memory: %lx %lx", need, want);
    CHECK(dos_exe_image_seg(&x, 0x2000, 0x1000) == 0x2010, "image segment");
    dos_exe_regs(&x, 0x2000, 0x1000, 1, 1, &r);
    CHECK(r.cs == 0x2011 && r.ip == 0x10 && r.ss == 0x2050 && r.sp == 0x200 && r.ds == 0x2000 && r.es == 0x2000 &&
          !r.push0 && r.ax == 0, "registers: cs %x ip %x ss %x sp %x", r.cs, r.ip, r.ss, r.sp);

    /* A modest maximum: wanted is image + max; never less than needed. */
    header(h, "MZ", 80, 3, 0, 2, 0x10, 0x20, 0, 0, 0, 0, 0x1C);
    dos_exe_header(h, 64, 2000, &x);
    dos_exe_memory(&x, 2000, &need, &want);
    CHECK(want == 0x10 + 67 + 0x20, "want %lx", want);
    header(h, "MZ", 80, 3, 0, 2, 0x30, 0x20, 0, 0, 0, 0, 0x1C);
    dos_exe_header(h, 64, 2000, &x);
    dos_exe_memory(&x, 2000, &need, &want);
    CHECK(want == need, "max below min: want %lx need %lx", want, need);

    /* Last page 0: every page full. ZM signed. */
    header(h, "ZM", 0, 4, 0, 4, 0, 1, 0, 0, 0, 0, 0x1C);
    CHECK(dos_exe_header(h, 64, 4096, &x) == 0 && x.exe && x.image_len == 4 * 512 - 64, "ZM, last 0: %lu",
          x.image_len);

    /* Min and max both 0: loaded high, at the top of the block. */
    header(h, "MZ", 80, 3, 0, 2, 0, 0, 0x40, 0x200, 0, 0, 0x1C);
    dos_exe_header(h, 64, 2000, &x);
    CHECK(x.high, "high");
    dos_exe_memory(&x, 2000, &need, &want);
    CHECK(want == 0xFFFF, "high wants all: %lx", want);
    CHECK(dos_exe_image_seg(&x, 0x2000, 0x1000) == 0x2000 + 0x1000 - 67, "high: image at %x",
          dos_exe_image_seg(&x, 0x2000, 0x1000));
    dos_exe_regs(&x, 0x2000, 0x1000, 1, 1, &r);
    CHECK(r.ss == 0x2000 + 0x1000 - 67 + 0x40, "high: ss %x", r.ss);

    /* Headers that make no sense. */
    header(h, "MZ", 80, 1, 0, 40, 0, 0, 0, 0, 0, 0, 0x1C);
    CHECK(dos_exe_header(h, 64, 2000, &x) == -1, "an image ending before it starts");
    header(h, "MZ", 80, 3, 100, 2, 0, 0, 0, 0, 0, 0, 0x1C);
    CHECK(dos_exe_header(h, 64, 300, &x) == -1, "relocations past the file");
    CHECK(dos_exe_header(h, 20, 2000, &x) == -1, "MZ in a file shorter than its header");
}

static void t_relocate(void)
{
    unsigned char mem[64], rel[16];
    unsigned n;

    memset(mem, 0, sizeof mem);
    w16(mem + 2, 0x1000);
    w16(mem + 16, 0xFFF0);
    w16(rel + 0, 2), w16(rel + 2, 0);           /* 0000:0002 */
    w16(rel + 4, 0), w16(rel + 6, 1);           /* 0001:0000 = byte 16 */
    w16(rel + 8, 0x30), w16(rel + 10, 1);       /* 0001:0030 = byte 64: past the memory */
    w16(rel + 12, 62), w16(rel + 14, 0);        /* the last word */
    n = dos_exe_relocate(mem, sizeof mem, rel, 4, 0x2345);
    CHECK(n == 3, "applied %u", n);
    CHECK(mem[2] == 0x45 && mem[3] == 0x33, "word at 2: %02x%02x", mem[3], mem[2]);
    CHECK(mem[16] == 0x35 && mem[17] == 0x23, "word at 16 wraps: %02x%02x", mem[17], mem[16]);
    CHECK(mem[62] == 0x45 && mem[63] == 0x23, "the last word");
}

/* (N6g.5) libglos's mark in a DJGPP program's .data: a made-up program, a 2 KB stub, then a COFF with .text, .data
   and .bss; the mark where a read's 4 KB chunks meet; in .text only it doesn't count. */
static unsigned char img[0x4000];
static int fail_reads;

static long rd(void *ctx, unsigned long off, void *buf, unsigned long n)
{
    (void)ctx;
    if (fail_reads)
        return -1;
    if (off >= sizeof img)
        return 0;
    if (n > sizeof img - off)
        n = sizeof img - off;
    memcpy(buf, img + off, n);
    return (long)n;
}

static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8); }
static void put32(unsigned char *p, unsigned long v) { put16(p, v & 0xFFFF), put16(p + 2, v >> 16); }

static void section(int i, const char *name, unsigned long size, unsigned long ptr)
{
    unsigned char *h = img + 2048 + 20 + 28 + 40 * i;

    memcpy(h, name, strlen(name));
    put32(h + 16, size), put32(h + 20, ptr);
}

static void t_glos_kind(void)
{
    static const char mark[9] = "GLOS-APP";

    memset(img, 0, sizeof img);
    img[0] = 'M', img[1] = 'Z';
    put16(img + 2, 0), put16(img + 4, 4);       /* (4 pages: the stub is 2048 bytes) */
    put16(img + 2048, 0x014C), put16(img + 2048 + 2, 3), put16(img + 2048 + 16, 28);
    section(0, ".text", 0x400, 0x100);
    section(1, ".data", 0x2000, 0x500);
    section(2, ".bss", 0x1000, 0);
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 0, "no mark: not an app");
    memcpy(img + 2048 + 0x100 + 0x10, mark, sizeof mark);
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 0, "the mark in .text: not an app");
    memcpy(img + 2048 + 0x500 + 4096 - 4, mark, sizeof mark);     /* (across the first chunk's end) */
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 1, "the mark in .data across two chunks: an app");
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, 64) == 1, "... and with a small buffer, 55-byte chunks");
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, 8) == -1, "a buffer too small: -1");
    memcpy(img + 2048 + 0x500 + 4096 - 4, "GLOS-GLW", 9);         /* (DOS-GL's alone: 2) */
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 2, "DOS-GL's mark alone: 2");
    memcpy(img + 2048 + 0x500 + 0x40, mark, sizeof mark);           /* (both: an app that links DOS-GL, N6g.6b) */
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 3, "both marks: an app linking DOS-GL, 3");
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, 64) == 3, "... and with a small buffer");
    fail_reads = 1;
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == -1, "a read that fails: -1");
    fail_reads = 0;
    memcpy(img + 0x1C, "GLOSAPPS", 8);                              /* (N6g.6b: glosmark.py --system's header mark) */
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 3, "GLOSAPPS at 1Ch: the system VM's, 3");
    memcpy(img + 0x1C, "GLOSAPP1", 8);
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 3, "GLOSAPP1 at 1Ch: as its .data says (both marks: 3)");
    memset(img + 0x1C, 0, 8);
    put16(img + 2048, 0x010B);
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 0, "no COFF after the stub: not an app");
    put16(img + 2048, 0x014C);
    img[0] = 'Z';
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 0, "no MZ: not an app");
}

/* (2026-12-24) The marks in an LE or LX program (Open Watcom's, for DOS/4GW or DOS/32A): a made-up one, a stub with
   its new header's offset at 3Ch, then the header at 80h, a code object of one page and a data object of two, pages
   of 4 KB from 400h. Only the data object's pages count, as only a DJGPP program's .data does. */
static void le_image(char kind)
{
    unsigned char *le = img + 0x80, *o;
    memset(img, 0, sizeof img);
    img[0] = 'M', img[1] = 'Z';
    put16(img + 2, 0x80), put16(img + 4, 1);    /* (the stub: 128 bytes) */
    put16(img + 0x18, 0x40);                    /* (relocations at 40h: a new header's offset at 3Ch) */
    put32(img + 0x3C, 0x80);
    le[0] = 'L', le[1] = (unsigned char)kind;
    put32(le + 0x14, 3);                        /* (pages) */
    put32(le + 0x28, 0x1000);                   /* (their size) */
    put32(le + 0x2C, kind == 'X' ? 0 : 0x1000); /* (LE: the last page's bytes; LX: the pages' offset shift) */
    put32(le + 0x40, 0x100);                    /* (the object table, from the header) */
    put32(le + 0x44, 2);
    put32(le + 0x48, 0x140);                    /* (the page table, from the header) */
    put32(le + 0x80, 0x400);                    /* (the data pages, from the file's start) */
    o = le + 0x100;
    put32(o + 8, 0x2005), put32(o + 12, 1), put32(o + 16, 1);           /* code: readable, executable; page 1 */
    o += 24;
    put32(o + 8, 0x2003), put32(o + 12, 2), put32(o + 16, 2);           /* data: readable, writable; pages 2-3 */
    if (kind == 'X') {                          /* (LX's page table: 8 bytes a page, its offset from the data pages) */
        put32(le + 0x140, 0), put32(le + 0x148, 0x1000), put32(le + 0x150, 0x2000);
    }
}

static void t_glos_kind_le(char kind)
{
    static const char mark[9] = "GLOS-APP";
    le_image(kind);
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 0, "L%c: no mark: not an app", kind);
    memcpy(img + 0x400 + 0x20, mark, sizeof mark);
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 0, "L%c: the mark in the code object: not an app", kind);
    memcpy(img + 0x1400 + 4096 - 4, mark, sizeof mark);                 /* (across the data object's two pages) */
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 1, "L%c: the mark in the data object: an app", kind);
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, 64) == 1, "L%c: ... and with a small buffer", kind);
    memcpy(img + 0x2400 + 0x100, "GLOS-GLW", 9);
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 3, "L%c: both marks: 3", kind);
    memset(img + 0x1400 + 4096 - 4, 0, sizeof mark);
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 2, "L%c: DOS-GL's mark alone: 2", kind);
    fail_reads = 1;
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == -1, "L%c: a read that fails: -1", kind);
    fail_reads = 0;
    put16(img + 0x18, 0x1C);                    /* (relocations below 40h: 3Ch is no new header's offset) */
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 0, "L%c: an old stub's 3Ch not followed", kind);
    put16(img + 0x18, 0x40);
    img[0x81] = 'Y';
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 0, "L%c: not LE or LX: not an app", kind);
}

/* (2026-12-24) A DJGPP program whose .data ends the file part-way through a chunk: its last bytes looked at too. */
static void t_glos_kind_short(void)
{
    static const char mark[9] = "GLOS-APP";
    memset(img, 0, sizeof img);
    img[0] = 'M', img[1] = 'Z';
    put16(img + 2, 0), put16(img + 4, 4);
    put16(img + 2048, 0x014C), put16(img + 2048 + 2, 1), put16(img + 2048 + 16, 28);
    section(0, ".data", 0x8000, 0x500);         /* (said to run past the file's end) */
    memcpy(img + sizeof img - 20, mark, sizeof mark);
    CHECK(dos_exe_glos_kind(rd, 0, kbuf, sizeof kbuf) == 1, "the mark in .data's last, short read: an app");
}

int main(void)
{
    t_com();
    t_exe();
    t_relocate();
    t_glos_kind();
    t_glos_kind_le('E');
    t_glos_kind_le('X');
    t_glos_kind_short();
    printf("exe_test: %d failures\n", fails);
    return fails != 0;
}
