/* Password logins and host keys made at first start (the owner, 2026-12-03; kernel/ssh/sshkeys.c, sshpw.c):
 * KEYS\PASSWD's lines read and refused, PBKDF2-HMAC-SHA-256 against Python's hashlib.pbkdf2_hmac (16-byte salt
 * 00..0f), and an ed25519 key written in OpenSSH's format read back by GLOS's own parser. (OpenSSH's ssh-keygen
 * reads one too: tests/host/sshd_test.sh.) */
#include <stdio.h>
#include <string.h>
#include "sshbuf.h"
#include "randombytes.h"

void randombytes(void *out, long long len) { memset(out, 0x5A, (size_t)len); }  /* (TinySSH's sources want one) */

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("  FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static const char salt_hex[] = "000102030405060708090a0b0c0d0e0f";

static void line(char *out, unsigned iters, const char *hash)
{
    sprintf(out, "glos:pbkdf2-sha256:%u:%s:%s\r\n", iters, salt_hex, hash);
}

static void test_passwd(void)
{
    static const struct { const char *pw; unsigned iters; const char *hash; } v[] = {
        { "correct horse", 1000, "c914cc4f06cc6e8f46d157e3a1b5aa7abceebb17bb0444cd4c4ac16ca2ae9864" },
        { "correct horse", 10000, "e515070e0353a7db013961984b87babb9edccff4aadff4d081a0cfffc316e8bf" },
        { "", 1000, "c5b301b1fd61bced63f00642a2304ec674519fbd7cd83c4bc83dafe1743f9855" },
    };
    char text[200], long_pw[81];
    struct ssh_passwd p;
    unsigned i;
    for (i = 0; i < sizeof v / sizeof v[0]; i++) {
        line(text, v[i].iters, v[i].hash);
        CHECK(ssh_parse_passwd(text, (uint32_t)strlen(text), &p) == 0 && p.iters == v[i].iters && p.salt[15] == 15,
              "parse %u", i);
        CHECK(ssh_passwd_check(&p, (const uint8_t *)v[i].pw, (uint32_t)strlen(v[i].pw)) == 1, "right password %u", i);
        CHECK(ssh_passwd_check(&p, (const uint8_t *)"Correct horse", 13) == 0, "wrong password %u", i);
    }
    memset(long_pw, 'x', 80);                   /* (longer than HMAC's block: hashed first) */
    long_pw[80] = 0;
    line(text, 1000, "01e906c26a9100932b1078faa60939f7af745138ed1559edc4d624f309ff6609");
    CHECK(ssh_parse_passwd(text, (uint32_t)strlen(text), &p) == 0 && ssh_passwd_check(&p, (const uint8_t *)long_pw, 80) == 1,
          "an 80-byte password");
    /* refused: another scheme, too few or too many iterations, a short salt, a bad hex digit, something after */
    {
        static const char *const bad[] = {
            "glos:pbkdf2-sha1:1000:000102030405060708090a0b0c0d0e0f:c914cc4f06cc6e8f46d157e3a1b5aa7abceebb17bb0444cd4c4ac16ca2ae9864",
            "glos:pbkdf2-sha256:999:000102030405060708090a0b0c0d0e0f:c914cc4f06cc6e8f46d157e3a1b5aa7abceebb17bb0444cd4c4ac16ca2ae9864",
            "glos:pbkdf2-sha256:1000001:000102030405060708090a0b0c0d0e0f:c914cc4f06cc6e8f46d157e3a1b5aa7abceebb17bb0444cd4c4ac16ca2ae9864",
            "glos:pbkdf2-sha256:1000:0001020304050607:c914cc4f06cc6e8f46d157e3a1b5aa7abceebb17bb0444cd4c4ac16ca2ae9864",
            "glos:pbkdf2-sha256:1000:000102030405060708090a0b0c0d0e0g:c914cc4f06cc6e8f46d157e3a1b5aa7abceebb17bb0444cd4c4ac16ca2ae9864",
            "glos:pbkdf2-sha256:1000:000102030405060708090a0b0c0d0e0f:c914cc4f06cc6e8f46d157e3a1b5aa7abceebb17bb0444cd4c4ac16ca2ae9864x",
            "",
        };
        for (i = 0; i < sizeof bad / sizeof bad[0]; i++)
            CHECK(ssh_parse_passwd(bad[i], (uint32_t)strlen(bad[i]), &p) == -1, "bad line %u taken", i);
    }
}

static void test_keys(void)
{
    static char text[1024], pub[200];
    uint8_t sk[64], pk[32], sk2[64], pk2[32];
    uint32_t n, i, col = 0, longest = 0;
    for (i = 0; i < 32; i++)
        sk[i] = (uint8_t)(i * 7 + 1), pk[i] = (uint8_t)(255 - i);
    memcpy(sk + 32, pk, 32);                    /* (TinySSH's secret key: the seed, then the public key) */
    n = ssh_format_privkey(text, sizeof text, sk, pk, 0x12345678u, "glos@t42");
    CHECK(n > 0 && !strncmp(text, "-----BEGIN OPENSSH PRIVATE KEY-----\n", 36)
          && !strcmp(text + n - 34, "-----END OPENSSH PRIVATE KEY-----\n"), "the armour");
    for (i = 36; i + 34 < n; i++) {
        if (text[i] == '\n') {
            if (col > longest)
                longest = col;
            col = 0;
        } else {
            col++;
        }
    }
    CHECK(longest == 70, "lines of 70 (%u)", longest);
    CHECK(ssh_parse_privkey(text, n, sk2, pk2) == 0 && !memcmp(sk, sk2, 64) && !memcmp(pk, pk2, 32), "read back");
    CHECK(ssh_format_privkey(text, 200, sk, pk, 1, "x") == 0, "no room: 0");
    n = ssh_format_pubkey(pub, sizeof pub, pk, "glos@t42");
    CHECK(n > 0 && !strncmp(pub, "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAI", 37) && !strcmp(pub + n - 10, " glos@t42\n"),
          "the public line: %s", pub);
    CHECK(ssh_parse_authkeys(pub, n, (uint8_t (*)[32])pk2, 1) == 1 && !memcmp(pk, pk2, 32), "read as AUTHKEYS");
}

int main(void)
{
    test_passwd();
    test_keys();
    printf("sshpw_test: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
