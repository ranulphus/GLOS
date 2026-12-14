/* apps/shared/termsig.c: HMAC-SHA256 by RFC 4231's vectors; a signed word checked, forged, under another key; fields. */
#include <stdio.h>
#include <string.h>
#include "../../apps/shared/termsig.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL termsig: " __VA_ARGS__); printf("\n"); } } while (0)

static void hex(const unsigned char *b, unsigned n, char *out)
{
    unsigned i;
    for (i = 0; i < n; i++)
        sprintf(out + 2 * i, "%02x", b[i]);
}

int main(void)
{
    unsigned char k1[20], h[32];
    char out[65], mac[TERMSIG_MAC_HEX + 1], word[512], v[80];
    const char *key = "000102030405060708090a0b0c0d0e0f", *other = "ffeeddccbbaa99887766554433221100";
    unsigned fl;
    memset(k1, 0x0b, sizeof k1);
    termsig_hmac(k1, 20, "Hi There", 8, h);                                     /* RFC 4231, 4.2 */
    hex(h, 32, out);
    CHECK(!strcmp(out, "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"), "RFC 4231 1: %s", out);
    termsig_hmac((const unsigned char *)"Jefe", 4, "what do ya want for nothing?", 28, h);   /* 4.3 */
    hex(h, 32, out);
    CHECK(!strcmp(out, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"), "RFC 4231 2: %s", out);
    {   /* 4.7: a key longer than the block (131 bytes of 0xaa) */
        unsigned char k[131];
        memset(k, 0xaa, sizeof k);
        termsig_hmac(k, sizeof k, "Test Using Larger Than Block-Size Key - Hash Key First", 54, h);
        hex(h, 32, out);
        CHECK(!strcmp(out, "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54"), "RFC 4231 6: %s", out);
    }
    CHECK(termsig_mac(key, "ssh;n=0011223344556677;host=pc.example;port=22;user=ross;key=;hostkey=SHA256:abc", mac) == 0,
          "a mac made");
    snprintf(word, sizeof word, "ssh;n=0011223344556677;host=pc.example;port=22;user=ross;key=;hostkey=SHA256:abc;mac=%s", mac);
    CHECK(termsig_check(key, word, &fl) == 1 && fl == strlen(word) - 5 - TERMSIG_MAC_HEX, "a right word: %u", fl);
    CHECK(termsig_check(other, word, 0) == 0, "under another key");
    word[strlen(word) - 1] ^= 1;
    CHECK(termsig_check(key, word, 0) == 0, "a mac changed");
    word[strlen(word) - 1] ^= 1;
    word[10] = 'X';
    CHECK(termsig_check(key, word, 0) == 0, "a field changed");
    CHECK(termsig_check(key, "ssh;host=evil;mac=00", 0) == 0, "a short mac");
    CHECK(termsig_check(key, "ssh;host=evil", 0) == 0, "no mac");
    CHECK(termsig_check("short", word, 0) == 0 && termsig_mac("zz0102030405060708090a0b0c0d0e0f", "x", mac) == -1,
          "a bad key");
    CHECK(termsig_field("ssh;n=01;host=pc.example;port=22", 32, "host", v, sizeof v) == 10 && !strcmp(v, "pc.example"),
          "host: %s", v);
    CHECK(termsig_field("ssh;n=01;host=pc.example;port=22", 32, "port", v, sizeof v) == 2 && !strcmp(v, "22"), "port");
    CHECK(termsig_field("ssh;n=01;hostkey=x", 18, "host", v, sizeof v) == -1, "host isn't hostkey");
    CHECK(termsig_field("ssh;n=01;key=", 13, "key", v, sizeof v) == 0 && !v[0], "an empty one");
    printf("termsig_test: %d failures\n", fails);
    return fails != 0;
}
