/* Host test for GUI.SHL's header as the kernel takes it (include/glos/shlib.h's glos_shl_check; the CRC-32 the
 * kernel checks the payload with, kernel/lib/png.c's png_crc32, a piece at a time as kernel/dpmi/shlib.c reads it;
 * docs/v1/shared-toolkit-plan.md 3.2, S1/S2). A generator here makes valid files (built byte by byte at the plan's
 * offsets, not through the struct) and doctored ones: each doctored one must be refused, with the right word, and
 * each valid one taken. Then the real library, if there is one (argv[1], or build/sdk/GUI.SHL: the shared toolkit's
 * S1), through the same check: the packer and the kernel's parser agree. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glos/shlib.h"
#include "png.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); \
                                       printf("\n"); fails++; } } while (0)

static unsigned crc_bitwise(const unsigned char *p, unsigned n)        /* (the reference: not the kernel's) */
{
    unsigned c = 0xFFFFFFFFu, k;
    while (n--)
        for (c ^= *p++, k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & -(c & 1));
    return ~c;
}

static void le16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8); }
static void le32(unsigned char *p, unsigned v) { le16(p, v & 0xFFFF), le16(p + 2, v >> 16); }

struct file {
    unsigned char *b;
    unsigned n;
};

/* A valid file: code and data bytes of a pattern, the header written at the plan's offsets. */
static struct file make(const char *name, unsigned major, unsigned minor, unsigned code, unsigned data, unsigned bss)
{
    struct file f;
    unsigned i;

    f.n = GLOS_SHL_HEADER + code + data;
    f.b = calloc(1, f.n + 16);
    memcpy(f.b, "GLOSSL1\n", 8);
    strncpy((char *)f.b + 8, name, 8);
    le16(f.b + 16, major);
    le16(f.b + 18, minor);
    le32(f.b + 20, 0x7F400000u);
    le32(f.b + 24, code);
    le32(f.b + 28, data);
    le32(f.b + 32, bss);
    le32(f.b + 36, 486);
    le32(f.b + 40, 99);
    le32(f.b + 44, 0x5EED0001u);
    for (i = 0; i < code + data; i++)
        f.b[GLOS_SHL_HEADER + i] = (unsigned char)(i * 7 + (i >> 9) + (i < code ? 0x90 : 0x31));
    le32(f.b + 48, crc_bitwise(f.b + GLOS_SHL_HEADER, code + data));
    return f;
}

static void reseal(struct file *f)                  /* the CRC made right again after a doctoring of the header */
{
    le32(f->b + 48, crc_bitwise(f->b + GLOS_SHL_HEADER, f->n - GLOS_SHL_HEADER));
}

/* The kernel's sequence: the header against the file's size, then the payload's CRC, read 4 KB at a time. */
static const char *take(const struct file *f)
{
    const struct glos_shl_header *h = (const void *)f->b;
    const char *why;
    unsigned off, k, crc = 0;

    if (f->n < GLOS_SHL_HEADER)
        return "size";                          /* (the kernel's header read comes back short) */
    if ((why = glos_shl_check(h, f->n)) != 0)
        return why;
    for (off = 0; off < h->code + h->data; off += k) {
        k = h->code + h->data - off > 4096 ? 4096 : h->code + h->data - off;
        crc = png_crc32(crc, f->b + GLOS_SHL_HEADER + off, k);
    }
    return crc == h->crc ? 0 : "crc";
}

static void expect(const char *what, struct file f, const char *want)
{
    const char *got = take(&f);
    CHECK(want ? got && !strcmp(got, want) : !got, "%s: got %s, wanted %s", what, got ? got : "taken",
          want ? want : "taken");
    free(f.b);
}

/* The real file: taken by the kernel's check, its name GUI, and its jump table (4 KB of read-only variables, then
   8 bytes a slot: docs/v1/shared-toolkit-plan.md 2.1, 5.2) inside its code. */
static void real(const char *path)
{
    FILE *fp = fopen(path, "rb");
    struct file f;
    const struct glos_shl_header *h;
    const char *why;
    long n;

    if (!fp) {
        printf("shlib_test: no %s: the real library's check skipped\n", path);
        return;
    }
    fseek(fp, 0, SEEK_END);
    n = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    f.n = n > 0 ? (unsigned)n : 0;
    f.b = calloc(1, f.n + GLOS_SHL_HEADER);   /* (a header's room even for a file shorter than one) */
    if (fread(f.b, 1, f.n, fp) != f.n)
        f.n = 0;
    fclose(fp);
    h = (const void *)f.b;
    why = take(&f);
    CHECK(!why && !strncmp(h->name, "GUI", 8) && h->major >= 1 && 4096 + 8 * h->exports <= h->code,
          "%s: %s name=%.8s ver=%u.%u exports=%u code=%u", path, why ? why : "taken", h->name, h->major, h->minor,
          h->exports, h->code);
    printf("shlib_test: %s: %u bytes, %.8s %u.%u, code %u, data %u, bss %u, %u slots, %u imports, stamp %08x: %s\n",
           path, f.n, h->name, h->major, h->minor, h->code, h->data, h->bss, h->exports, h->imports, h->stamp,
           why ? why : "taken");
    free(f.b);
}

int main(int argc, char **argv)
{
    struct file f;
    const struct glos_shl_header *h;
    unsigned char s[] = "123456789";
    unsigned big = GLOS_MOD_PART;

    /* The CRC: zlib's check value, and the same in pieces as at once. */
    CHECK(png_crc32(0, s, 9) == 0xCBF43926u, "crc32(123456789) = %08x", png_crc32(0, s, 9));
    CHECK(png_crc32(png_crc32(0, s, 4), s + 4, 5) == 0xCBF43926u, "crc32 in two pieces");

    /* The layout: the struct reads the bytes written at the plan's offsets. */
    f = make("GUI", 1, 7, 394560, 792, 101876);
    h = (const void *)f.b;
    CHECK(sizeof *h == 64 && !memcmp(h->magic, GLOS_SHL_MAGIC, 8) && !strcmp(h->name, "GUI") && h->major == 1
          && h->minor == 7 && h->at == GLOS_MOD_AT && h->code == 394560 && h->data == 792 && h->bss == 101876
          && h->exports == 486 && h->imports == 99 && h->stamp == 0x5EED0001u && !h->spare[0] && !h->spare[2],
          "layout: major=%u minor=%u code=%u data=%u bss=%u stamp=%08x", h->major, h->minor, h->code, h->data, h->bss,
          h->stamp);
    CHECK(h->crc == png_crc32(0, f.b + 64, f.n - 64), "the kernel's CRC and the reference differ");
    CHECK(GLOS_MOD_DATA_AT == 0x7F600000u && GLOS_MOD_SIZE == 0x400000u && GLOS_MOD_AT + GLOS_MOD_SIZE == 0x7F800000u,
          "the window");
    expect("the toolkit's sizes", f, 0);

    /* Valid ones at the edges. */
    expect("one byte of code", make("A", 1, 0, 1, 0, 0), 0);
    expect("8-letter name", make("ABCDEFGH", 1, 0, 4096, 4096, 0), 0);
    expect("2 MB of code, 2 MB of data", make("GUI", 1, 0, big, big, 0), 0);
    expect("2 MB of data and bss", make("GUI", 1, 0, 8192, 100, big - 100), 0);

    /* Doctored: each refused. */
    f = make("GUI", 1, 0, 9000, 300, 5000);
    f.b[3] ^= 0x20;
    expect("magic: a letter's case", f, "magic");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    f.b[6] = '2';
    expect("magic: GLOSSL2", f, "magic");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    f.b[7] = 0;
    expect("magic: no line feed", f, "magic");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    le32(f.b + 20, 0x7F401000u);
    reseal(&f);
    expect("at: a page off", f, "at");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    le32(f.b + 20, 0);
    expect("at: 0", f, "at");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    le32(f.b + 24, 0);
    expect("code: none", f, "code");
    f = make("GUI", 1, 0, big + 1, 0, 0);
    expect("code: 2 MB and a byte", f, "code");
    f = make("GUI", 1, 0, 4096, big + 1, 0);
    expect("data: 2 MB and a byte", f, "data");
    f = make("GUI", 1, 0, 4096, 100, big - 99);
    expect("data and bss: 2 MB and a byte", f, "data");
    f = make("GUI", 1, 0, 4096, 100, 0xFFFFFFF0u);
    expect("bss: wraps", f, "data");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    f.n--;
    expect("size: cut by a byte", f, "size");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    f.n = 9000 + GLOS_SHL_HEADER;
    expect("size: the data cut off", f, "size");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    f.n = 63;
    expect("size: less than a header", f, "size");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    f.n++;
    expect("size: a byte too many", f, "size");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    le32(f.b + 24, 9001);
    reseal(&f);
    expect("size: code says a byte more", f, "size");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    f.b[48] ^= 1;
    expect("crc: the header's", f, "crc");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    f.b[GLOS_SHL_HEADER + 4100] ^= 0x80;
    expect("crc: a code byte", f, "crc");
    f = make("GUI", 1, 0, 9000, 300, 5000);
    f.b[f.n - 1] ^= 1;
    expect("crc: the data's last byte", f, "crc");
    f = make("GUI", 1, 0, 9000, 300, 5000);   /* (a copy cut short and its header's sizes made to match: the CRC) */
    le32(f.b + 28, 200);
    f.n -= 100;
    expect("crc: cut, its sizes changed to match", f, "crc");

    real(argc > 1 ? argv[1] : "build/sdk/GUI.SHL");
    printf("shlib_test: %d failures\n", fails);
    return fails != 0;
}
