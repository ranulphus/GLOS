/* ML-KEM-768 for GLOS (mlkem768.h): the reference's KEM, and the encapsulation key check FIPS 203 7.2 asks of
 * whoever encapsulates to a key from outside (ByteEncode12(ByteDecode12(ek)) == ek: no coefficient q or more),
 * which the reference leaves to its caller. */
#include "mlkem768.h"
#include "kem.h"
#include "params.h"

#if KYBER_K != 3 || CRYPTO_PUBLICKEYBYTES != MLKEM768_PUBLICKEYBYTES || CRYPTO_SECRETKEYBYTES != MLKEM768_SECRETKEYBYTES \
    || CRYPTO_CIPHERTEXTBYTES != MLKEM768_CIPHERTEXTBYTES || CRYPTO_BYTES != MLKEM768_BYTES
#error "third_party/mlkem is not ML-KEM-768"
#endif

int mlkem768_keypair(uint8_t pk[MLKEM768_PUBLICKEYBYTES], uint8_t sk[MLKEM768_SECRETKEYBYTES])
{
    return crypto_kem_keypair(pk, sk);
}

int mlkem768_pk_ok(const uint8_t pk[MLKEM768_PUBLICKEYBYTES])
{
    unsigned i;
    for (i = 0; i < KYBER_POLYVECBYTES; i += 3) {      /* two 12-bit coefficients in each three bytes */
        unsigned a = pk[i] | (unsigned)(pk[i + 1] & 0x0F) << 8, b = pk[i + 1] >> 4 | (unsigned)pk[i + 2] << 4;
        if (a >= KYBER_Q || b >= KYBER_Q)
            return 0;
    }
    return 1;                                   /* (the last 32 bytes are the matrix's seed: any value) */
}

int mlkem768_enc(uint8_t ct[MLKEM768_CIPHERTEXTBYTES], uint8_t ss[MLKEM768_BYTES],
                 const uint8_t pk[MLKEM768_PUBLICKEYBYTES])
{
    if (!mlkem768_pk_ok(pk))
        return -1;
    return crypto_kem_enc(ct, ss, pk);
}

int mlkem768_dec(uint8_t ss[MLKEM768_BYTES], const uint8_t ct[MLKEM768_CIPHERTEXTBYTES],
                 const uint8_t sk[MLKEM768_SECRETKEYBYTES])
{
    return crypto_kem_dec(ss, ct, sk);
}

int mlkem768_keypair_derand(uint8_t pk[MLKEM768_PUBLICKEYBYTES], uint8_t sk[MLKEM768_SECRETKEYBYTES],
                            const uint8_t coins[64])
{
    return crypto_kem_keypair_derand(pk, sk, coins);
}

int mlkem768_enc_derand(uint8_t ct[MLKEM768_CIPHERTEXTBYTES], uint8_t ss[MLKEM768_BYTES],
                        const uint8_t pk[MLKEM768_PUBLICKEYBYTES], const uint8_t m[32])
{
    if (!mlkem768_pk_ok(pk))
        return -1;
    return crypto_kem_enc_derand(ct, ss, pk, m);
}
