/* unpack32_test: the loader's 32-bit unpacker (loader/unpack32.c with the LZMA SDK's decoder) against streams
 * packkernel.py's way made (tests/host/unpack32_cases.py writes NAME.raw and NAME.lz pairs): each unpacked, its
 * calls put back, equal to the raw bytes and its Adler-32 the raw bytes' own; then with its size a byte short and a
 * byte long, cut short, and damaged at many places, which must end with UNPACK32_BAD or (a damaged stream that still
 * decodes: LZMA has no sum of its own) an Adler-32 that isn't the raw bytes' (the loader refuses it: bad-kernel),
 * and never a write past the image or the decoder's room. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../loader/unpack32.h"

#define GUARD 64

unpack32_u32 unpack32(const struct unpack32_args *a);

static unsigned char *load(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    unsigned char *b;
    long len;
    if (!f || fseek(f, 0, SEEK_END) != 0 || (len = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0
        || !(b = malloc((size_t)len + 1)) || fread(b, 1, (size_t)len, f) != (size_t)len) {
        fprintf(stderr, "unpack32_test: can't read %s\n", path);
        exit(1);
    }
    fclose(f);
    *n = (size_t)len;
    return b;
}

static unpack32_u32 adler(const unsigned char *b, size_t n)      /* (RFC 1950's, plainly) */
{
    unpack32_u32 s1 = 1, s2 = 0;
    for (size_t i = 0; i < n; i++)
        s1 = (s1 + b[i]) % 65521u, s2 = (s2 + s1) % 65521u;
    return s2 << 16 | s1;
}

static unsigned char room[UNPACK32_ROOM + GUARD];

/* Unpacked into want bytes with guard bytes after it and after the room: the result, the guards checked. */
static unpack32_u32 run(const unsigned char *lz, size_t lzn, unsigned char *out, size_t want, const char *name,
                        const char *how)
{
    struct unpack32_args a;
    unpack32_u32 r;
    memset(out, 0xA5, want + GUARD);
    memset(room, 0x5A, sizeof room);
    memset(&a, 0, sizeof a);
    a.out = (unpack32_u32)(size_t)out, a.out_size = (unpack32_u32)want;
    a.in = (unpack32_u32)(size_t)lz, a.in_size = (unpack32_u32)lzn;
    a.state = (unpack32_u32)(size_t)room, a.state_size = UNPACK32_ROOM;
    r = unpack32(&a);
    for (size_t i = 0; i < GUARD; i++)
        if (out[want + i] != 0xA5 || room[UNPACK32_ROOM + i] != 0x5A) {
            fprintf(stderr, "unpack32_test: %s %s: written past the %s\n", name, how,
                    out[want + i] != 0xA5 ? "image" : "room");
            exit(1);
        }
    return r;
}

int main(int argc, char **argv)
{
    int fails = 0, cases = 0;
    for (int a = 1; a < argc; a++) {
        char path[512];
        size_t rawn, lzn;
        unsigned char *raw, *lz, *out, *bad;
        unpack32_u32 want, got;
        snprintf(path, sizeof path, "%s.raw", argv[a]);
        raw = load(path, &rawn);
        snprintf(path, sizeof path, "%s.lz", argv[a]);
        lz = load(path, &lzn);
        out = malloc(rawn + 1 + GUARD);
        bad = malloc(lzn);
        if (!out || !bad)
            return 1;
        want = adler(raw, rawn);
        cases++;
        if ((got = run(lz, lzn, out, rawn, argv[a], "whole")) != want || memcmp(out, raw, rawn) != 0) {
            fprintf(stderr, "unpack32_test: %s: not given back (adler %08x, want %08x)\n", argv[a], got, want);
            fails++;
        }
        if (rawn && run(lz, lzn, out, rawn - 1, argv[a], "a byte short") != UNPACK32_BAD) {
            fprintf(stderr, "unpack32_test: %s: a byte short taken for right\n", argv[a]);
            fails++;
        }
        if (run(lz, lzn, out, rawn + 1, argv[a], "a byte long") != UNPACK32_BAD) {
            fprintf(stderr, "unpack32_test: %s: a byte long taken for right\n", argv[a]);
            fails++;
        }
        for (size_t cut = 0; cut < lzn; cut += lzn / 23 + 1)
            if (run(lz, cut, out, rawn, argv[a], "cut short") != UNPACK32_BAD) {
                fprintf(stderr, "unpack32_test: %s: cut at %zu of %zu taken for right\n", argv[a], cut, lzn);
                fails++;
                break;
            }
        for (size_t at = 0; at < lzn; at += lzn / 97 + 1) {
            memcpy(bad, lz, lzn);
            bad[at] ^= (unsigned char)(0x5A + at);
            if (run(bad, lzn, out, rawn, argv[a], "damaged") == want && memcmp(out, raw, rawn) != 0) {
                fprintf(stderr, "unpack32_test: %s: damaged at %zu, wrong bytes with the right sum\n", argv[a], at);
                fails++;
                break;
            }
        }
        printf("unpack32_test: %s %zu -> %zu bytes ok\n", argv[a], lzn, rawn);
        free(raw), free(lz), free(out), free(bad);
    }
    if (fails || !cases) {
        printf("unpack32_test: %d of %d failed\n", fails, cases);
        return 1;
    }
    printf("unpack32_test: all %d passed\n", cases);
    return 0;
}
