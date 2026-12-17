/* MD5, SHA-1 and SHA-256 a block at a time (digest.c): the shell's md5sum, sha1sum and sha256sum. */
#ifndef DIGEST_H
#define DIGEST_H

enum { DIGEST_MD5, DIGEST_SHA1, DIGEST_SHA256 };

struct digest {
    int kind;
    unsigned h[8];                              /* the state: 4, 5 or 8 words */
    unsigned lo, hi;                            /* the length so far, in bits */
    unsigned have;                              /* bytes in buf */
    unsigned char buf[64];
};

int digest_size(int kind);                      /* its bytes: 16, 20 or 32 */
void digest_init(struct digest *d, int kind);
void digest_update(struct digest *d, const void *data, unsigned long n);
void digest_final(struct digest *d, unsigned char *out);       /* digest_size(kind) bytes */
void digest_hex(const unsigned char *bin, int n, char *out);  /* 2n lowercase hex digits and a NUL */

#endif
