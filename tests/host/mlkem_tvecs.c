/* ML-KEM-768's test vectors through GLOS's glue (third_party/mlkem/mlkem768.c): the CRYSTALS reference's
 * test/test_vectors.c (CC0; its deterministic randombytes by Daniel J. Bernstein, from SUPERCOP) with GLOS's
 * calls in place of the reference's, which draw the same randomness in the same order. Its output's SHA-256
 * must be the reference's (third_party/mlkem/README.GLOS: tvecs768 b59ac4d2...): the Makefile pipes it through
 * sha256sum. 10,000 key pairs, each encapsulated to (the key check passing every one) and decapsulated, and a
 * random ciphertext decapsulated (implicit rejection); a key with a coefficient of q refused by the check. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "mlkem768.h"
#include "fips202.h"
#include "randombytes.h"                        /* (TinySSH's name for it, as the KEM's calls have it) */

#define NTESTS 10000

static keccak_state rngstate = {{0x1F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, (1ULL << 63), 0, 0, 0, 0},
                                SHAKE128_RATE};

void randombytes(void *x, long long xlen)
{
    shake128_squeeze(x, (size_t)xlen, &rngstate);
}

static void hex(const char *what, const uint8_t *p, unsigned n)
{
    unsigned j;
    printf("%s", what);
    for (j = 0; j < n; j++)
        printf("%02x", p[j]);
    printf("\n");
}

int main(void)
{
    static uint8_t pk[MLKEM768_PUBLICKEYBYTES], sk[MLKEM768_SECRETKEYBYTES], ct[MLKEM768_CIPHERTEXTBYTES];
    uint8_t key_a[MLKEM768_BYTES], key_b[MLKEM768_BYTES];
    unsigned i;

    for (i = 0; i < NTESTS; i++) {
        mlkem768_keypair(pk, sk);
        hex("Public Key: ", pk, sizeof pk);
        hex("Secret Key: ", sk, sizeof sk);
        if (mlkem768_enc(ct, key_b, pk) != 0) {
            fprintf(stderr, "mlkem_tvecs: the key check refused a good key (%u)\n", i);
            return 1;
        }
        hex("Ciphertext: ", ct, sizeof ct);
        hex("Shared Secret B: ", key_b, sizeof key_b);
        mlkem768_dec(key_a, ct, sk);
        hex("Shared Secret A: ", key_a, sizeof key_a);
        if (memcmp(key_a, key_b, sizeof key_a)) {
            fprintf(stderr, "mlkem_tvecs: decapsulation differs (%u)\n", i);
            return 1;
        }
        randombytes(ct, sizeof ct);
        mlkem768_dec(key_a, ct, sk);
        hex("Pseudorandom shared Secret A: ", key_a, sizeof key_a);
    }
    pk[0] = 0x01, pk[1] = (uint8_t)((pk[1] & 0xF0) | 0x0D);    /* a first coefficient of 0xD01 = 3329 = q */
    if (mlkem768_enc(ct, key_b, pk) != -1 || !(pk[1] = (uint8_t)((pk[1] & 0xF0) | 0x0C), mlkem768_pk_ok(pk))) {
        fprintf(stderr, "mlkem_tvecs: the key check took a coefficient of q, or refused q - 256\n");
        return 1;
    }
    return 0;
}
