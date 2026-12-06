/* ML-KEM-768 (FIPS 203) for GLOS's SSH (mlkem768x25519-sha256): the CRYSTALS reference beside this (README.GLOS).
 * Randomness from the environment's randombytes(). */
#ifndef GLOS_MLKEM768_H
#define GLOS_MLKEM768_H
#include <stdint.h>

#define MLKEM768_PUBLICKEYBYTES  1184
#define MLKEM768_SECRETKEYBYTES  2400
#define MLKEM768_CIPHERTEXTBYTES 1088
#define MLKEM768_BYTES           32     /* the shared secret */

/* A key pair (the client's side). 0. */
int mlkem768_keypair(uint8_t pk[MLKEM768_PUBLICKEYBYTES], uint8_t sk[MLKEM768_SECRETKEYBYTES]);
/* 1 if pk passes FIPS 203 7.2's checks: its length is the caller's; every 12-bit coefficient below q. */
int mlkem768_pk_ok(const uint8_t pk[MLKEM768_PUBLICKEYBYTES]);
/* A ciphertext and its shared secret for pk (the server's side). 0, or -1: pk fails mlkem768_pk_ok, nothing made. */
int mlkem768_enc(uint8_t ct[MLKEM768_CIPHERTEXTBYTES], uint8_t ss[MLKEM768_BYTES],
                 const uint8_t pk[MLKEM768_PUBLICKEYBYTES]);
/* The shared secret of ct for sk (the client's side): a bad ct gives a pseudorandom one (implicit rejection). 0. */
int mlkem768_dec(uint8_t ss[MLKEM768_BYTES], const uint8_t ct[MLKEM768_CIPHERTEXTBYTES],
                 const uint8_t sk[MLKEM768_SECRETKEYBYTES]);
/* The same with the randomness given (the self-test's known answer, kernel/core/kat.c): coins d || z, and m. */
int mlkem768_keypair_derand(uint8_t pk[MLKEM768_PUBLICKEYBYTES], uint8_t sk[MLKEM768_SECRETKEYBYTES],
                            const uint8_t coins[64]);
int mlkem768_enc_derand(uint8_t ct[MLKEM768_CIPHERTEXTBYTES], uint8_t ss[MLKEM768_BYTES],
                        const uint8_t pk[MLKEM768_PUBLICKEYBYTES], const uint8_t m[32]);

#endif
