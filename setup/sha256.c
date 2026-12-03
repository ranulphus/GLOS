/* SHA-256 (FIPS 180-4), HMAC-SHA256 (RFC 2104) and PBKDF2-HMAC-SHA256 (RFC 8018) for SETUP.EXE: the password's
 * hash in KEYS\PASSWD as GLOS's SSH server checks it (glos:pbkdf2-sha256:<iterations>:<salt hex>:<key hex>), and
 * KEYS\SEED's mixing. Plain C89 for Open Watcom's 16-bit compiler: unsigned long is the 32-bit word. */
#include <string.h>

#include "sha256.h"

static const unsigned long K[64] = {
    0x428a2f98UL, 0x71374491UL, 0xb5c0fbcfUL, 0xe9b5dba5UL, 0x3956c25bUL, 0x59f111f1UL, 0x923f82a4UL, 0xab1c5ed5UL,
    0xd807aa98UL, 0x12835b01UL, 0x243185beUL, 0x550c7dc3UL, 0x72be5d74UL, 0x80deb1feUL, 0x9bdc06a7UL, 0xc19bf174UL,
    0xe49b69c1UL, 0xefbe4786UL, 0x0fc19dc6UL, 0x240ca1ccUL, 0x2de92c6fUL, 0x4a7484aaUL, 0x5cb0a9dcUL, 0x76f988daUL,
    0x983e5152UL, 0xa831c66dUL, 0xb00327c8UL, 0xbf597fc7UL, 0xc6e00bf3UL, 0xd5a79147UL, 0x06ca6351UL, 0x14292967UL,
    0x27b70a85UL, 0x2e1b2138UL, 0x4d2c6dfcUL, 0x53380d13UL, 0x650a7354UL, 0x766a0abbUL, 0x81c2c92eUL, 0x92722c85UL,
    0xa2bfe8a1UL, 0xa81a664bUL, 0xc24b8b70UL, 0xc76c51a3UL, 0xd192e819UL, 0xd6990624UL, 0xf40e3585UL, 0x106aa070UL,
    0x19a4c116UL, 0x1e376c08UL, 0x2748774cUL, 0x34b0bcb5UL, 0x391c0cb3UL, 0x4ed8aa4aUL, 0x5b9cca4fUL, 0x682e6ff3UL,
    0x748f82eeUL, 0x78a5636fUL, 0x84c87814UL, 0x8cc70208UL, 0x90befffaUL, 0xa4506cebUL, 0xbef9a3f7UL, 0xc67178f2UL
};

#define ROR(x, n) ((((x) >> (n)) | ((x) << (32 - (n)))) & 0xFFFFFFFFUL)

static void block(struct sha256 *c, const unsigned char *p)
{
    unsigned long w[64], a, b, d, e, f, g, h, cc, t1, t2;
    int i;

    for (i = 0; i < 16; i++)
        w[i] = (unsigned long)p[4 * i] << 24 | (unsigned long)p[4 * i + 1] << 16 | (unsigned long)p[4 * i + 2] << 8
               | p[4 * i + 3];
    for (i = 16; i < 64; i++) {
        unsigned long s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        unsigned long s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);

        w[i] = (w[i - 16] + s0 + w[i - 7] + s1) & 0xFFFFFFFFUL;
    }
    a = c->h[0], b = c->h[1], cc = c->h[2], d = c->h[3], e = c->h[4], f = c->h[5], g = c->h[6], h = c->h[7];
    for (i = 0; i < 64; i++) {
        t1 = (h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i]) & 0xFFFFFFFFUL;
        t2 = ((ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & cc) ^ (b & cc))) & 0xFFFFFFFFUL;
        h = g, g = f, f = e, e = (d + t1) & 0xFFFFFFFFUL, d = cc, cc = b, b = a, a = (t1 + t2) & 0xFFFFFFFFUL;
    }
    c->h[0] = (c->h[0] + a) & 0xFFFFFFFFUL, c->h[1] = (c->h[1] + b) & 0xFFFFFFFFUL;
    c->h[2] = (c->h[2] + cc) & 0xFFFFFFFFUL, c->h[3] = (c->h[3] + d) & 0xFFFFFFFFUL;
    c->h[4] = (c->h[4] + e) & 0xFFFFFFFFUL, c->h[5] = (c->h[5] + f) & 0xFFFFFFFFUL;
    c->h[6] = (c->h[6] + g) & 0xFFFFFFFFUL, c->h[7] = (c->h[7] + h) & 0xFFFFFFFFUL;
}

void sha256_init(struct sha256 *c)
{
    static const unsigned long iv[8] = { 0x6a09e667UL, 0xbb67ae85UL, 0x3c6ef372UL, 0xa54ff53aUL,
                                         0x510e527fUL, 0x9b05688cUL, 0x1f83d9abUL, 0x5be0cd19UL };
    memcpy(c->h, iv, sizeof iv);
    c->n = 0, c->bits_lo = 0, c->bits_hi = 0;
}

void sha256_add(struct sha256 *c, const void *data, unsigned len)
{
    const unsigned char *p = data;
    unsigned long before = c->bits_lo;

    c->bits_lo = (c->bits_lo + ((unsigned long)len << 3)) & 0xFFFFFFFFUL;
    if (c->bits_lo < before)
        c->bits_hi++;
    while (len--) {
        c->buf[c->n++] = *p++;
        if (c->n == 64) {
            block(c, c->buf);
            c->n = 0;
        }
    }
}

void sha256_end(struct sha256 *c, unsigned char out[32])
{
    unsigned char len[8];
    unsigned long hi = c->bits_hi, lo = c->bits_lo;
    int i;

    for (i = 0; i < 4; i++)
        len[i] = (unsigned char)(hi >> (24 - 8 * i)), len[4 + i] = (unsigned char)(lo >> (24 - 8 * i));
    c->buf[c->n++] = 0x80;
    if (c->n > 56) {
        while (c->n < 64)
            c->buf[c->n++] = 0;
        block(c, c->buf);
        c->n = 0;
    }
    while (c->n < 56)
        c->buf[c->n++] = 0;
    memcpy(c->buf + 56, len, 8);
    block(c, c->buf);
    for (i = 0; i < 8; i++) {
        out[4 * i] = (unsigned char)(c->h[i] >> 24), out[4 * i + 1] = (unsigned char)(c->h[i] >> 16);
        out[4 * i + 2] = (unsigned char)(c->h[i] >> 8), out[4 * i + 3] = (unsigned char)c->h[i];
    }
}

/* HMAC-SHA256's two contexts, the key's pads hashed once (PBKDF2 calls the MAC thousands of times). */
struct hmac {
    struct sha256 in, out;
};

static void hmac_key(struct hmac *m, const unsigned char *key, unsigned klen)
{
    unsigned char k[64], pad[64], hk[32];
    unsigned i;

    memset(k, 0, sizeof k);
    if (klen > 64) {
        struct sha256 c;

        sha256_init(&c);
        sha256_add(&c, key, klen);
        sha256_end(&c, hk);
        memcpy(k, hk, 32);
    } else {
        memcpy(k, key, klen);
    }
    for (i = 0; i < 64; i++)
        pad[i] = (unsigned char)(k[i] ^ 0x36);
    sha256_init(&m->in);
    sha256_add(&m->in, pad, 64);
    for (i = 0; i < 64; i++)
        pad[i] = (unsigned char)(k[i] ^ 0x5c);
    sha256_init(&m->out);
    sha256_add(&m->out, pad, 64);
}

static void hmac_run(const struct hmac *m, const unsigned char *data, unsigned len, unsigned char out[32])
{
    struct sha256 c = m->in;
    unsigned char inner[32];

    sha256_add(&c, data, len);
    sha256_end(&c, inner);
    c = m->out;
    sha256_add(&c, inner, 32);
    sha256_end(&c, out);
}

void pbkdf2_sha256(const unsigned char *pw, unsigned pwlen, const unsigned char *salt, unsigned saltlen,
                   unsigned long iterations, unsigned char dk[32], void (*tick)(unsigned long done))
{
    struct hmac m;
    unsigned char s[64 + 4], u[32];
    unsigned long i;
    unsigned j;

    hmac_key(&m, pw, pwlen);
    memcpy(s, salt, saltlen);
    s[saltlen] = 0, s[saltlen + 1] = 0, s[saltlen + 2] = 0, s[saltlen + 3] = 1;    /* (block 1: dkLen 32) */
    hmac_run(&m, s, saltlen + 4, u);
    memcpy(dk, u, 32);
    for (i = 1; i < iterations; i++) {
        hmac_run(&m, u, 32, u);
        for (j = 0; j < 32; j++)
            dk[j] ^= u[j];
        if (tick && !(i & 255))
            tick(i);
    }
}
