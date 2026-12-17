/* digest_test: sdk/shell/digest.c's MD5, SHA-1 and SHA-256 against the standards' vectors (RFC 1321's test suite,
 * FIPS 180's examples), a million "a" fed in pieces of awkward sizes, and every length 0-200 against a one-shot
 * digest of the same bytes fed whole. */
#include <stdio.h>
#include <string.h>

#include "../../sdk/shell/digest.h"

static int fails;

static void hex_of(int kind, const void *data, unsigned long n, char *out)
{
    struct digest d;
    unsigned char bin[32];
    digest_init(&d, kind);
    digest_update(&d, data, n);
    digest_final(&d, bin);
    digest_hex(bin, digest_size(kind), out);
}

static void check(int kind, const char *msg, const char *want)
{
    char got[65];
    hex_of(kind, msg, strlen(msg), got);
    if (strcmp(got, want)) {
        printf("digest_test: FAIL kind=%d \"%.20s\" got %s want %s\n", kind, msg, got, want);
        fails++;
    }
}

int main(void)
{
    static const char *const long448 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    static unsigned char a[1000000], buf[200];
    struct digest d;
    unsigned char bin[32];
    char got[65], whole[65];
    int kind, i;
    unsigned long at;

    check(DIGEST_MD5, "", "d41d8cd98f00b204e9800998ecf8427e");
    check(DIGEST_MD5, "abc", "900150983cd24fb0d6963f7d28e17f72");
    check(DIGEST_MD5, "message digest", "f96b697d7cb7938d525a2f31aaf161d0");
    check(DIGEST_MD5, "12345678901234567890123456789012345678901234567890123456789012345678901234567890",
          "57edf4a22be3c955ac49da2e2107b67a");
    check(DIGEST_SHA1, "", "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    check(DIGEST_SHA1, "abc", "a9993e364706816aba3e25717850c26c9cd0d89d");
    check(DIGEST_SHA1, long448, "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
    check(DIGEST_SHA256, "", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    check(DIGEST_SHA256, "abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    check(DIGEST_SHA256, long448, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    memset(a, 'a', sizeof a);                   /* a million a's, in pieces of 1, 7, 63, 64, 65, ... bytes */
    for (kind = DIGEST_MD5; kind <= DIGEST_SHA256; kind++) {
        static const unsigned steps[] = { 1, 7, 63, 64, 65, 1000, 4093 };
        static const char *const want[] = { "7707d6ae4e027c70eea2a935c2296f21", "34aa973cd4c4daa4f61eeb2bdbad27316534016f",
                                            "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0" };
        digest_init(&d, kind);
        for (at = 0, i = 0; at < sizeof a; at += steps[i % 7], i++)
            digest_update(&d, a + at, at + steps[i % 7] <= sizeof a ? steps[i % 7] : sizeof a - at);
        digest_final(&d, bin);
        digest_hex(bin, digest_size(kind), got);
        if (strcmp(got, want[kind])) {
            printf("digest_test: FAIL a million a's kind=%d got %s\n", kind, got);
            fails++;
        }
    }
    for (i = 0; i < 200; i++)
        buf[i] = (unsigned char)(i * 37 + 11);
    for (kind = DIGEST_MD5; kind <= DIGEST_SHA256; kind++)
        for (at = 0; at <= 200; at++) {         /* each length: byte at a time against whole */
            unsigned long k;
            hex_of(kind, buf, at, whole);
            digest_init(&d, kind);
            for (k = 0; k < at; k++)
                digest_update(&d, buf + k, 1);
            digest_final(&d, bin);
            digest_hex(bin, digest_size(kind), got);
            if (strcmp(got, whole)) {
                printf("digest_test: FAIL length %lu kind=%d\n", at, kind);
                fails++;
                break;
            }
        }
    printf("digest_test: %d failures\n", fails);
    return fails != 0;
}
