/* The Terminal's tab secret and SSH.EXE's signed word (termsig.h). */
#include <string.h>
#include "termsig.h"
#include "../../third_party/tinyssh/crypto_hash_sha256.h"

void termsig_hmac(const unsigned char *key, unsigned keylen, const void *data, unsigned n, unsigned char out[32])
{
    static unsigned char buf[64 + 1024];        /* (the inner hash's input: the pad and the data, 1 KB at most) */
    unsigned char k[64], inner[32];
    unsigned i;
    memset(k, 0, sizeof k);
    if (keylen > 64)
        crypto_hash_sha256(k, key, keylen);
    else
        memcpy(k, key, keylen);
    if (n > sizeof buf - 64)
        n = sizeof buf - 64;                    /* (no word is that long: vt.c keeps 400 bytes) */
    for (i = 0; i < 64; i++)
        buf[i] = k[i] ^ 0x36;
    memcpy(buf + 64, data, n);
    crypto_hash_sha256(inner, buf, 64 + (unsigned long long)n);
    for (i = 0; i < 64; i++)
        buf[i] = k[i] ^ 0x5C;
    memcpy(buf + 64, inner, 32);
    crypto_hash_sha256(out, buf, 64 + 32);
    memset(k, 0, sizeof k), memset(buf, 0, 64 + n > 96 ? 64 + n : 96);
}

static int hexval(int c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static int key_bytes(const char *hex, unsigned char out[16])
{
    unsigned i;
    if (!hex || strlen(hex) != TERMSIG_KEY_HEX)
        return -1;
    for (i = 0; i < 16; i++) {
        int h = hexval(hex[2 * i]), l = hexval(hex[2 * i + 1]);
        if (h < 0 || l < 0)
            return -1;
        out[i] = (unsigned char)(h * 16 + l);
    }
    return 0;
}

static void mac_of(const unsigned char key[16], const char *fields, unsigned n, char out[TERMSIG_MAC_HEX + 1])
{
    static const char digits[] = "0123456789abcdef";
    unsigned char h[32];
    unsigned i;
    termsig_hmac(key, 16, fields, n, h);
    for (i = 0; i < 16; i++)
        out[2 * i] = digits[h[i] >> 4], out[2 * i + 1] = digits[h[i] & 15];
    out[TERMSIG_MAC_HEX] = 0;
}

int termsig_mac(const char *key_hex, const char *fields, char out[TERMSIG_MAC_HEX + 1])
{
    unsigned char key[16];
    if (key_bytes(key_hex, key) != 0)
        return -1;
    mac_of(key, fields, (unsigned)strlen(fields), out);
    memset(key, 0, sizeof key);
    return 0;
}

int termsig_check(const char *key_hex, const char *word, unsigned *fields_len)
{
    unsigned char key[16];
    char want[TERMSIG_MAC_HEX + 1];
    const char *m = strstr(word, ";mac="), *got;
    unsigned i, diff = 0;
    if (!m || strstr(m + 1, ";mac=") || key_bytes(key_hex, key) != 0)
        return 0;
    got = m + 5;
    if (strlen(got) != TERMSIG_MAC_HEX) {
        memset(key, 0, sizeof key);
        return 0;
    }
    mac_of(key, word, (unsigned)(m - word), want);
    memset(key, 0, sizeof key);
    for (i = 0; i < TERMSIG_MAC_HEX; i++)     /* (every byte looked at, whatever the first that differs) */
        diff |= (unsigned)(unsigned char)(want[i] ^ (got[i] | 0x20));
    if (fields_len)
        *fields_len = (unsigned)(m - word);
    return diff == 0;
}

int termsig_field(const char *fields, unsigned fields_len, const char *name, char *out, unsigned room)
{
    unsigned len = (unsigned)strlen(name), i = 0;
    while (i < fields_len) {
        unsigned j = i;
        while (j < fields_len && fields[j] != ';')
            j++;
        if (j - i > len && !strncmp(fields + i, name, len) && fields[i + len] == '=') {
            unsigned k = j - (i + len + 1);
            if (room) {
                if (k > room - 1)
                    k = room - 1;
                memcpy(out, fields + i + len + 1, k);
                out[k] = 0;
            }
            return (int)k;
        }
        i = j + 1;
    }
    return -1;
}
