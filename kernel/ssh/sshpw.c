/* Password logins' check (the owner, 2026-12-03; kernel/ssh/sshbuf.h): PBKDF2-HMAC-SHA-256 (RFC 8018, RFC 2104)
 * of the password typed, against KEYS\PASSWD's hash. Standard C types alone, so that the host's test server
 * (tests/host/sshd.c, 64-bit) builds it as the kernel does. The kernel's secrets store has its own PBKDF2
 * (kernel/core/secstore.c) on its types. */
#include <string.h>
#include "crypto_hash_sha256.h"
#include "crypto_verify_32.h"
#include "sshbuf.h"

/* HMAC-SHA-256 of a message of 4 to 64 bytes under a key already 64 bytes (zero-padded). */
static void hmac(const uint8_t key[64], const uint8_t *m, uint32_t n, uint8_t out[32])
{
    uint8_t buf[64 + 64];
    uint32_t i;
    for (i = 0; i < 64; i++)
        buf[i] = key[i] ^ 0x36;
    memcpy(buf + 64, m, n);
    crypto_hash_sha256(out, buf, 64 + n);
    for (i = 0; i < 64; i++)
        buf[i] = key[i] ^ 0x5c;
    memcpy(buf + 64, out, 32);
    crypto_hash_sha256(out, buf, 64 + 32);
    memset(buf, 0, sizeof buf);
}

/* PBKDF2's first block (32 bytes: dkLen 32). A password longer than 64 bytes is hashed first, as HMAC says. */
static void pbkdf2(const uint8_t *pw, uint32_t len, const uint8_t salt[16], uint32_t iters, uint8_t out[32])
{
    uint8_t key[64], u[32], first[16 + 4];
    uint32_t i, k;
    memset(key, 0, sizeof key);
    if (len > 64)
        crypto_hash_sha256(key, pw, len);
    else
        memcpy(key, pw, len);
    memcpy(first, salt, 16);
    first[16] = 0, first[17] = 0, first[18] = 0, first[19] = 1;
    hmac(key, first, sizeof first, u);
    memcpy(out, u, 32);
    for (i = 1; i < iters; i++) {
        hmac(key, u, 32, u);
        for (k = 0; k < 32; k++)
            out[k] ^= u[k];
    }
    memset(key, 0, sizeof key);
    memset(u, 0, sizeof u);
}

int ssh_passwd_check(const struct ssh_passwd *p, const uint8_t *pw, uint32_t len)
{
    uint8_t got[32];
    int ok;
    pbkdf2(pw, len, p->salt, p->iters, got);
    ok = crypto_verify_32(got, p->hash) == 0;
    memset(got, 0, sizeof got);
    return ok;
}
