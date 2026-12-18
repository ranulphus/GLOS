/* kmodlink.c against real objects (docs/v1/loadable-drivers-plan.md K0): kmod_sample.c built as a driver is linked into
 * executable memory, run, and its every relocation's work seen in what it returns; then the refusals (another ABI, a
 * function the kernel doesn't export, a damaged or foreign object), and the pack's checks; with KERNEL (a file
 * tools/mkpack.py appended a pack of the sample to, its image's stamp 12345678h), the trailer found and the driver
 * linked from the pack in it, and another build's stamp refused. Usage: kmod_test SAMPLE.o SAMPLE_BAD_ABI.o [KERNEL] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "kmod.h"
#include "../../loader/inflate.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int host_counter;
int host_add(int a, int b);
int host_add(int a, int b) { return a + b; }

static int hide_add;

static u32 resolve(void *ctx, const char *n)
{
    (void)ctx;
    if (!strcmp(n, "host_add"))
        return hide_add ? 0 : (u32)(unsigned long)host_add;
    if (!strcmp(n, "host_counter"))
        return (u32)(unsigned long)&host_counter;
    return 0;
}

static void *alloc(void *ctx, u32 n)
{
    void *p = mmap(0, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    (void)ctx;
    return p == MAP_FAILED ? 0 : p;
}

static u8 *slurp(const char *path, u32 *len)
{
    FILE *f = fopen(path, "rb");
    u8 *b;
    long n;
    if (!f || fseek(f, 0, SEEK_END) || (n = ftell(f)) <= 0 || fseek(f, 0, SEEK_SET)) {
        printf("kmod_test: can't read %s\n", path);
        exit(2);
    }
    b = malloc((size_t)n);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n)
        exit(2);
    fclose(f);
    *len = (u32)n;
    return b;
}

struct sample_ops {
    int (*f)(void);
};

static void put32(u8 *p, u32 v) { memcpy(p, &v, 4); }

int main(int argc, char **argv)
{
    struct kmod_image im;
    const char *why = "", *what = "";
    u8 *obj, *bad, *copy;
    u32 len, blen;
    int r;

    if (argc != 3 && argc != 4)
        return 2;
    obj = slurp(argv[1], &len);
    bad = slurp(argv[2], &blen);

    /* Linked and run: host_add(table[1], 40) + bss_area[5] = 2 + 40 + 7; host_counter += *ptr (table[2]) */
    r = kmod_link(obj, len, resolve, alloc, 0, &im, &why, &what);
    CHECK(r == 0);
    if (r == 0) {
        CHECK(im.head->kind == KMOD_NET && im.head->order == 5 && !strcmp(im.head->name, "sample"));
        CHECK(im.head->start() == 49 && host_counter == 3);
        CHECK(((const struct sample_ops *)im.head->ops)->f() == 49 && host_counter == 6);
        CHECK((const u8 *)im.head >= im.base && (const u8 *)im.head < im.base + im.size);
    } else {
        printf("kmod_test: link refused: %s %s\n", why, what);
    }

    /* Refusals */
    r = kmod_link(bad, blen, resolve, alloc, 0, &im, &why, &what);
    CHECK(r == -1 && !strcmp(why, "abi") && !strcmp(what, "sample"));
    hide_add = 1;
    r = kmod_link(obj, len, resolve, alloc, 0, &im, &why, &what);
    CHECK(r == -1 && !strcmp(why, "unresolved") && !strcmp(what, "host_add"));
    hide_add = 0;
    r = kmod_link(obj, 40, resolve, alloc, 0, &im, &why, &what);    /* (shorter than the ELF header) */
    CHECK(r == -1 && !strcmp(why, "short"));
    r = kmod_link(obj, 60, resolve, alloc, 0, &im, &why, &what);    /* (the header, its sections cut off) */
    CHECK(r == -1 && !strcmp(why, "bad-sections"));
    copy = malloc(len);
    memcpy(copy, obj, len);
    copy[18] = 62;                              /* e_machine: x86-64 */
    r = kmod_link(copy, len, resolve, alloc, 0, &im, &why, &what);
    CHECK(r == -1 && !strcmp(why, "not-i386-relocatable"));
    memcpy(copy, obj, len);
    put32(copy + 32, len - 8);                  /* e_shoff: the section table past the end */
    r = kmod_link(copy, len, resolve, alloc, 0, &im, &why, &what);
    CHECK(r == -1 && !strcmp(why, "bad-sections"));
    memcpy(copy, obj, len);
    copy[1] = 'X';
    r = kmod_link(copy, len, resolve, alloc, 0, &im, &why, &what);
    CHECK(r == -1 && !strcmp(why, "not-elf32-le"));

    /* The pack: two entries (the sample twice), checked; damage to an object or to an entry refused */
    {
        u32 hb = sizeof(struct kpack_head) + 2 * sizeof(struct kpack_entry), total = hb + 2 * len;
        u8 *p = calloc(1, total);
        struct kpack_head h = { KPACK_MAGIC, 2, total, 0 };
        struct kpack_entry e[2];
        memset(e, 0, sizeof e);
        strcpy(e[0].name, "sample"), strcpy(e[1].name, "again");
        e[0].kind = e[1].kind = KMOD_NET, e[0].order = 1, e[1].order = 2;
        e[0].off = hb, e[1].off = hb + len, e[0].len = e[1].len = len;
        e[0].adler = e[1].adler = kpack_adler(obj, len);
        memcpy(p + sizeof h, e, sizeof e);
        memcpy(p + hb, obj, len), memcpy(p + hb + len, obj, len);
        h.adler = kpack_adler(p + sizeof h, total - sizeof h);
        memcpy(p, &h, sizeof h);
        CHECK(kpack_check(p, total, &why) == 0);
        CHECK(!strcmp(kpack_entry(p, 1)->name, "again") && kpack_entry(p, 1)->off == hb + len);
        CHECK(kpack_check(p, total - 1, &why) == -1 && !strcmp(why, "bad-size"));
        p[hb + 3] ^= 1;                         /* an object's byte: the pack's sum */
        CHECK(kpack_check(p, total, &why) == -1 && !strcmp(why, "bad-sum"));
        h.adler = kpack_adler(p + sizeof h, total - sizeof h);  /* (the pack's sum made right: the entry's own) */
        memcpy(p, &h, sizeof h);
        CHECK(kpack_check(p, total, &why) == -1 && !strcmp(why, "bad-entry"));
        free(p);
    }

    if (argc == 4) {                            /* the kernel's own file, with its pack (tools/mkpack.py) */
        u32 klen;
        u8 *k = slurp(argv[3], &klen);
        struct kpack_trailer t;
        const u8 *pack;
        memcpy(&t, k + klen - sizeof t, sizeof t);
        CHECK(kpack_trailer(&t, klen, 0x12345678u, &why) == 0);
        CHECK(kpack_trailer(&t, klen, 0x12345679u, &why) == -1 && !strcmp(why, "other-build"));
        CHECK(kpack_trailer(&t, klen - 4, 0x12345678u, &why) == -1 && !strcmp(why, "bad-trailer"));
        pack = k + t.off;
        CHECK(kpack_adler(pack, t.len) == t.adler);
        CHECK(t.flags == KPACK_DEFLATED);       /* (kpackz: mkpack.py append stores it deflated) */
        if (t.flags & KPACK_DEFLATED) {
            u32 raw = kpack_raw_size(pack, t.len);
            u8 *out = malloc(raw ? raw : 1), *win = malloc(INFL_WINDOW), *st = malloc(inflate_state_size());
            CHECK(raw > sizeof(struct kpack_head) && kpack_unpack(pack, t.len, out, raw, st, win, &why) == 0);
            CHECK(kpack_unpack(pack, t.len, out, raw - 1, st, win, &why) == -1 && !strcmp(why, "bad-zhead"));
            {
                u8 *bad = malloc(t.len);
                memcpy(bad, pack, t.len);
                bad[t.len - 3] ^= 0x55;         /* (the stream's tail: its bytes or its length wrong) */
                CHECK(kpack_unpack(bad, t.len, out, raw, st, win, &why) == -1
                      && (!strcmp(why, "bad-raw") || !strcmp(why, "bad-deflate")));
                free(bad);
            }
            kpack_unpack(pack, t.len, out, raw, st, win, &why);
            free(win);
            free(st);
            pack = out;                         /* (kept to the end: freed with the file) */
            t.len = raw;
        }
        CHECK(kpack_check(pack, t.len, &why) == 0);
        if (kpack_check(pack, t.len, &why) == 0) {
            const struct kpack_entry *e = kpack_entry(pack, 0);
            CHECK(!strcmp(e->name, "sample") && e->kind == KMOD_NET && e->order == 1 && (e->off & 3) == 0);
            r = kmod_link(pack + e->off, e->len, resolve, alloc, 0, &im, &why, &what);
            CHECK(r == 0 && im.head->start() == 49);
        }
        memset(&t, 0, sizeof t);
        CHECK(kpack_trailer(&t, klen, 0x12345678u, &why) == -1 && !strcmp(why, "no-pack"));
    }

    printf("kmod_test: %d failures\n", fails);
    return fails != 0;
}
