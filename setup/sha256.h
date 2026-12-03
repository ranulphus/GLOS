/* SHA-256, PBKDF2-HMAC-SHA256 (setup/sha256.c). */
#ifndef SETUP_SHA256_H
#define SETUP_SHA256_H

struct sha256 {
    unsigned long h[8];
    unsigned char buf[64];
    unsigned n;
    unsigned long bits_lo, bits_hi;
};

void sha256_init(struct sha256 *c);
void sha256_add(struct sha256 *c, const void *data, unsigned len);
void sha256_end(struct sha256 *c, unsigned char out[32]);
/* dk = PBKDF2-HMAC-SHA256(pw, salt (64 bytes at most), iterations), 32 bytes; tick(n) now and then (a progress bar) */
void pbkdf2_sha256(const unsigned char *pw, unsigned pwlen, const unsigned char *salt, unsigned saltlen,
                   unsigned long iterations, unsigned char dk[32], void (*tick)(unsigned long done));

#endif
