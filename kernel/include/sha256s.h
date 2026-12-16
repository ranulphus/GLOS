/* SHA-256 a piece at a time (FIPS 180-4), for a file read in pieces (kernel/core/update.c: a release's files of up
 * to megabytes, the kernel's heap not to be asked for one buffer that large). TinySSH's crypto_hash_sha256 is the
 * one-shot for SSH's. kernel/lib/sha256s.c. */
#ifndef SHA256S_H
#define SHA256S_H

#include "types.h"

struct sha256s {
    u32 h[8];
    u8 buf[64];
    u32 fill;
    u32 len_lo, len_hi;                         /* the message's length in bytes */
};

void sha256s_init(struct sha256s *c);
void sha256s_update(struct sha256s *c, const void *data, u32 n);
void sha256s_final(struct sha256s *c, u8 out[32]);

#endif
