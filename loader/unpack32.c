/* The 32-bit unpacker's work (loader/unpack32.h says how it runs): the LZMA stream into the image's place by
 * the LZMA SDK's decoder (third_party/lzma/LzmaDec.c, public domain: the apps' 7-Zip reader's own), the whole
 * image its dictionary; the calls put back; the Adler-32. Freestanding, built -fPIE with hidden symbols so that
 * the allocator's address (the decoder takes one) is found relative to the code: the Makefile's rule checks the
 * blob is the same linked at two places. Built for the host too, by its test (tests/host/unpack32_test.c). */
#include "unpack32.h"
#include "../third_party/lzma/LzmaDec.h"

#define BLOCK 32768u

/* The decoder's one allocation (its probabilities, ~16 KB for lc 3): from the argument block's room. */
struct room {
    ISzAlloc a;                                 /* (first: the decoder hands this back) */
    unsigned char *at, *end;
};

static void *room_alloc(ISzAllocPtr p, size_t n)
{
    struct room *r = (struct room *)(void *)p;
    unsigned char *b = r->at;
    n = (n + 15) & ~(size_t)15;
    if ((size_t)(r->end - b) < n)
        return 0;
    r->at = b + n;
    return b;
}

static void room_free(ISzAllocPtr p, void *b)
{
    (void)p, (void)b;
}

/* packkernel.py's calls(image, False) for one block: E8h or E9h with its four bytes inside the block and ten
   bytes or more before the image's end, the five bytes stepped over whether changed or not; a value v at place p
   of an image of n bytes changes if -p <= v < n. (loader/main.c's pk_calls, back 0, in 32 bits.) */
static void calls_back(unsigned char *img, unpack32_u32 base, unpack32_u32 end, unpack32_u32 n)
{
    unpack32_u32 i = base;
    while (i + 5 <= end) {
        unsigned char op = img[i];
        int v, p = (int)i;
        if ((op != 0xE8 && op != 0xE9) || i + 10 >= n) {
            i++;
            continue;
        }
        v = (int)((unpack32_u32)img[i + 1] | (unpack32_u32)img[i + 2] << 8 | (unpack32_u32)img[i + 3] << 16
                  | (unpack32_u32)img[i + 4] << 24);
        if (v >= -p && v < (int)n) {
            v = v >= 0 ? v - p : v + (int)n;
            img[i + 1] = (unsigned char)v, img[i + 2] = (unsigned char)(v >> 8);
            img[i + 3] = (unsigned char)(v >> 16), img[i + 4] = (unsigned char)(v >> 24);
        }
        i += 5;
    }
}

unpack32_u32 unpack32(const struct unpack32_args *a);

unpack32_u32 unpack32(const struct unpack32_args *a)
{
    unsigned char *img = (unsigned char *)a->out, props[LZMA_PROPS_SIZE];
    unpack32_u32 n = a->out_size, base, s1 = 1, s2 = 0, i, k;
    SizeT out_n = n, in_n = a->in_size;
    ELzmaStatus st;
    struct room r;
    r.a.Alloc = room_alloc;
    r.a.Free = room_free;
    r.at = (unsigned char *)a->state;
    r.end = r.at + a->state_size;
    props[0] = (UNPACK32_PB * 5 + UNPACK32_LP) * 9 + UNPACK32_LC;      /* (packkernel.py's lc, lp, pb, and its */
    props[1] = (unsigned char)UNPACK32_DICT, props[2] = (unsigned char)(UNPACK32_DICT >> 8);   /* dictionary) */
    props[3] = (unsigned char)(UNPACK32_DICT >> 16), props[4] = (unsigned char)(UNPACK32_DICT >> 24);
    if (LzmaDecode(img, &out_n, (const unsigned char *)a->in, &in_n, props, LZMA_PROPS_SIZE, LZMA_FINISH_END, &st,
                   &r.a) != SZ_OK || out_n != n
        || (st != LZMA_STATUS_FINISHED_WITH_MARK && st != LZMA_STATUS_MAYBE_FINISHED_WITHOUT_MARK))
        return UNPACK32_BAD;
    for (base = 0; base < n; base += BLOCK)
        calls_back(img, base, n - base > BLOCK ? base + BLOCK : n, n);
    for (i = 0; i < n; ) {                      /* Adler-32 (5552 bytes at most between the remainders) */
        k = n - i > 5552 ? 5552 : n - i;
        while (k--) {
            s1 += img[i++];
            s2 += s1;
        }
        s1 %= 65521u;
        s2 %= 65521u;
    }
    return s2 << 16 | s1;
}
