/* MD5 (RFC 1321), SHA-1 (FIPS 180-4) and SHA-256 (FIPS 180-4), a block at a time: the shell's md5sum, sha1sum and
 * sha256sum (sdk/shell/shell.c; the owner, 2026-12-17). Written from the standards; no other code's. Pure C: the
 * kernel's shell, the Terminal's and the host tests (tests/host/digest_test.c, against the standards' vectors and
 * the host's own md5sum/sha1sum/sha256sum). */
#include <string.h>

#include "digest.h"

static unsigned rol(unsigned x, int n) { return x << n | x >> (32 - n); }
static unsigned ror(unsigned x, int n) { return x >> n | x << (32 - n); }

static unsigned le32(const unsigned char *p)
{
    return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static unsigned be32(const unsigned char *p)
{
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | (unsigned)p[3];
}

/* ---- MD5 */

static const unsigned md5_k[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391 };
static const unsigned char md5_r[64] = {
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21 };

static void md5_block(unsigned h[4], const unsigned char *b)
{
    unsigned w[16], a = h[0], bb = h[1], c = h[2], d = h[3], f, t;
    int i, g;
    for (i = 0; i < 16; i++)
        w[i] = le32(b + 4 * i);
    for (i = 0; i < 64; i++) {
        if (i < 16)
            f = (bb & c) | (~bb & d), g = i;
        else if (i < 32)
            f = (d & bb) | (~d & c), g = (5 * i + 1) & 15;
        else if (i < 48)
            f = bb ^ c ^ d, g = (3 * i + 5) & 15;
        else
            f = c ^ (bb | ~d), g = (7 * i) & 15;
        t = d;
        d = c;
        c = bb;
        bb = bb + rol(a + f + md5_k[i] + w[g], md5_r[i]);
        a = t;
    }
    h[0] += a, h[1] += bb, h[2] += c, h[3] += d;
}

/* ---- SHA-1 */

static void sha1_block(unsigned h[5], const unsigned char *b)
{
    unsigned w[80], a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4], f, k, t;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = be32(b + 4 * i);
    for (; i < 80; i++)
        w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    for (i = 0; i < 80; i++) {
        if (i < 20)
            f = (bb & c) | (~bb & d), k = 0x5A827999;
        else if (i < 40)
            f = bb ^ c ^ d, k = 0x6ED9EBA1;
        else if (i < 60)
            f = (bb & c) | (bb & d) | (c & d), k = 0x8F1BBCDC;
        else
            f = bb ^ c ^ d, k = 0xCA62C1D6;
        t = rol(a, 5) + f + e + k + w[i];
        e = d, d = c, c = rol(bb, 30), bb = a, a = t;
    }
    h[0] += a, h[1] += bb, h[2] += c, h[3] += d, h[4] += e;
}

/* ---- SHA-256 */

static const unsigned sha256_k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };

static void sha256_block(unsigned h[8], const unsigned char *b)
{
    unsigned w[64], v[8], s0, s1, t1, t2;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = be32(b + 4 * i);
    for (; i < 64; i++) {
        s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
        s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    memcpy(v, h, sizeof v);
    for (i = 0; i < 64; i++) {
        s1 = ror(v[4], 6) ^ ror(v[4], 11) ^ ror(v[4], 25);
        t1 = v[7] + s1 + ((v[4] & v[5]) ^ (~v[4] & v[6])) + sha256_k[i] + w[i];
        s0 = ror(v[0], 2) ^ ror(v[0], 13) ^ ror(v[0], 22);
        t2 = s0 + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof v[0]);
        v[4] += t1;
        v[0] = t1 + t2;
    }
    for (i = 0; i < 8; i++)
        h[i] += v[i];
}

/* ---- the common part: 64-byte blocks, the length in bits at the end (MD5 little-endian, SHA big) */

int digest_size(int kind) { return kind == DIGEST_MD5 ? 16 : kind == DIGEST_SHA1 ? 20 : 32; }

void digest_init(struct digest *d, int kind)
{
    static const unsigned md5_h[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
    static const unsigned sha1_h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
    static const unsigned sha256_h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c,
                                          0x1f83d9ab, 0x5be0cd19 };
    memset(d, 0, sizeof *d);
    d->kind = kind;
    if (kind == DIGEST_MD5)
        memcpy(d->h, md5_h, sizeof md5_h);
    else if (kind == DIGEST_SHA1)
        memcpy(d->h, sha1_h, sizeof sha1_h);
    else
        memcpy(d->h, sha256_h, sizeof sha256_h);
}

static void block(struct digest *d, const unsigned char *b)
{
    if (d->kind == DIGEST_MD5)
        md5_block(d->h, b);
    else if (d->kind == DIGEST_SHA1)
        sha1_block(d->h, b);
    else
        sha256_block(d->h, b);
}

void digest_update(struct digest *d, const void *data, unsigned long n)
{
    const unsigned char *p = data;
    d->lo += (unsigned)n << 3;                  /* (the length in bits, 64 of them) */
    if (d->lo < ((unsigned)n << 3))
        d->hi++;
    d->hi += (unsigned)(n >> 29);
    while (n) {
        unsigned take = 64 - d->have;
        if (take > n)
            take = (unsigned)n;
        memcpy(d->buf + d->have, p, take);
        d->have += take, p += take, n -= take;
        if (d->have == 64) {
            block(d, d->buf);
            d->have = 0;
        }
    }
}

void digest_final(struct digest *d, unsigned char *out)
{
    unsigned lo = d->lo, hi = d->hi, i, words = (unsigned)digest_size(d->kind) / 4;
    unsigned char len[8];
    static const unsigned char pad = 0x80, zero = 0;
    if (d->kind == DIGEST_MD5)
        for (i = 0; i < 4; i++)
            len[i] = (unsigned char)(lo >> 8 * i), len[4 + i] = (unsigned char)(hi >> 8 * i);
    else
        for (i = 0; i < 4; i++)
            len[i] = (unsigned char)(hi >> (24 - 8 * i)), len[4 + i] = (unsigned char)(lo >> (24 - 8 * i));
    digest_update(d, &pad, 1);
    while (d->have != 56)
        digest_update(d, &zero, 1);
    digest_update(d, len, 8);
    for (i = 0; i < words; i++) {
        unsigned v = d->h[i];
        if (d->kind == DIGEST_MD5)
            out[4 * i] = (unsigned char)v, out[4 * i + 1] = (unsigned char)(v >> 8),
            out[4 * i + 2] = (unsigned char)(v >> 16), out[4 * i + 3] = (unsigned char)(v >> 24);
        else
            out[4 * i] = (unsigned char)(v >> 24), out[4 * i + 1] = (unsigned char)(v >> 16),
            out[4 * i + 2] = (unsigned char)(v >> 8), out[4 * i + 3] = (unsigned char)v;
    }
}

void digest_hex(const unsigned char *bin, int n, char *out)
{
    static const char hx[] = "0123456789abcdef";
    int i;
    for (i = 0; i < n; i++)
        out[2 * i] = hx[bin[i] >> 4], out[2 * i + 1] = hx[bin[i] & 15];
    out[2 * n] = 0;
}
