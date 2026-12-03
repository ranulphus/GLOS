/* Key files (PRD §7.1, D29): OpenSSH's private key format, unencrypted
 * ed25519 only (`ssh-keygen -t ed25519 -N ""`), and authorized_keys lines
 * of type ssh-ed25519 (lines with options, or of other types, are
 * skipped). The format: PROTOCOL.key in OpenSSH's sources. */
#include <string.h>
#include "sshbuf.h"

static int b64v(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/* Base64, skipping white space; stops at '=' or anything else. */
uint32_t b64_decode(uint8_t *out, uint32_t cap, const char *in, uint32_t n)
{
    uint32_t acc = 0, bits = 0, len = 0, i;
    for (i = 0; i < n; i++) {
        int v;
        if (in[i] == ' ' || in[i] == '\r' || in[i] == '\n' || in[i] == '\t')
            continue;
        if ((v = b64v(in[i])) < 0)
            break;
        acc = acc << 6 | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (len < cap)
                out[len] = (uint8_t)(acc >> bits);
            len++;
        }
    }
    return len <= cap ? len : 0;
}

uint32_t b64_encode(char *out, uint32_t cap, const uint8_t *in, uint32_t n)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint32_t i, o = 0;
    for (i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        if (o + 4 >= cap)
            return 0;
        out[o++] = t[v >> 18];
        out[o++] = t[(v >> 12) & 63];
        out[o++] = i + 1 < n ? t[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[o] = 0;
    return o;
}

static const char *find(const char *text, uint32_t n, const char *s)
{
    uint32_t k = (uint32_t)strlen(s), i;
    for (i = 0; i + k <= n; i++)
        if (memcmp(text + i, s, k) == 0)
            return text + i;
    return NULL;
}

int ssh_parse_privkey(const char *text, uint32_t n, uint8_t sk[64], uint8_t pk[32])
{
    static uint8_t blob[1024];
    const char *a = find(text, n, "-----BEGIN OPENSSH PRIVATE KEY-----"), *b;
    struct sread r, s;
    const uint8_t *p, *q;
    uint32_t len, plen, qlen;

    if (!a || !(b = find(a, n - (uint32_t)(a - text), "-----END OPENSSH PRIVATE KEY-----")))
        return -1;
    a += 35;
    len = b64_decode(blob, sizeof blob, a, (uint32_t)(b - a));
    sr_init(&r, blob, len);
    p = sr_bytes(&r, 15);
    if (!p || memcmp(p, "openssh-key-v1", 15) != 0)
        return -1;
    p = sr_string(&r, &plen);                   /* cipher, kdf: none, none */
    if (!sr_streq(p, plen, "none"))
        return -2;                              /* encrypted: not supported */
    p = sr_string(&r, &plen);
    if (!sr_streq(p, plen, "none"))
        return -2;
    sr_string(&r, &plen);                       /* kdf options */
    if (sr_u32(&r) != 1)                        /* one key */
        return -1;
    sr_string(&r, &plen);                       /* its public blob */
    p = sr_string(&r, &plen);                   /* the private section */
    if (r.err)
        return -1;
    sr_init(&s, p, plen);
    if (sr_u32(&s) != sr_u32(&s))               /* check words */
        return -1;
    p = sr_string(&s, &plen);
    if (!sr_streq(p, plen, "ssh-ed25519"))
        return -3;                              /* another key type */
    p = sr_string(&s, &plen);
    q = sr_string(&s, &qlen);
    if (s.err || plen != 32 || qlen != 64 || memcmp(q + 32, p, 32) != 0)
        return -1;
    memcpy(pk, p, 32);
    memcpy(sk, q, 64);                          /* seed and public key, as TinySSH wants */
    memset(blob, 0, sizeof blob);
    return 0;
}

int ssh_parse_authkeys(const char *text, uint32_t n, uint8_t (*pks)[32], int max)
{
    uint8_t blob[128];
    uint32_t i = 0, end, len;
    int count = 0;

    while (i < n && count < max) {
        for (end = i; end < n && text[end] != '\n'; end++) ;
        if (end - i > 12 && memcmp(text + i, "ssh-ed25519 ", 12) == 0) {
            uint32_t k = i + 12, e;
            struct sread r;
            const uint8_t *p;
            uint32_t plen;
            for (e = k; e < end && text[e] != ' ' && text[e] != '\r'; e++) ;
            len = b64_decode(blob, sizeof blob, text + k, e - k);
            sr_init(&r, blob, len);
            p = sr_string(&r, &plen);
            if (sr_streq(p, plen, "ssh-ed25519")) {
                p = sr_string(&r, &plen);
                if (!r.err && plen == 32)
                    memcpy(pks[count++], p, 32);
            }
        }
        i = end + 1;
    }
    return count;
}

/* ---- written (the host key made at first start) */

static uint32_t pubblob(struct sbuf *b, const uint8_t pk[32])
{
    uint32_t at = b->len;
    sb_cstr(b, "ssh-ed25519");
    sb_string(b, pk, 32);
    return b->len - at;
}

uint32_t ssh_format_privkey(char *out, uint32_t cap, const uint8_t sk[64], const uint8_t pk[32], uint32_t check,
                            const char *comment)
{
    static const char head[] = "-----BEGIN OPENSSH PRIVATE KEY-----\n", tail[] = "-----END OPENSSH PRIVATE KEY-----\n";
    static uint8_t blob[512], priv[256];
    static char b64[720];
    struct sbuf b, p;
    uint8_t pub[64];
    uint32_t n, o, i, k;
    sb_init(&p, pub, sizeof pub);
    pubblob(&p, pk);
    sb_init(&b, priv, sizeof priv);             /* the private section: check words, the key, its comment, padded */
    sb_u32(&b, check);
    sb_u32(&b, check);
    sb_cstr(&b, "ssh-ed25519");
    sb_string(&b, pk, 32);
    sb_string(&b, sk, 64);
    sb_cstr(&b, comment);
    for (i = 1; b.len % 8; i++)
        sb_u8(&b, (uint8_t)i);
    k = b.len;
    sb_init(&b, blob, sizeof blob);
    sb_bytes(&b, "openssh-key-v1", 15);         /* (with its NUL) */
    sb_cstr(&b, "none");
    sb_cstr(&b, "none");
    sb_string(&b, "", 0);
    sb_u32(&b, 1);
    sb_string(&b, pub, p.len);
    sb_string(&b, priv, k);
    memset(priv, 0, sizeof priv);
    if (b.err || p.err || !(n = b64_encode(b64, sizeof b64, blob, b.len))) {
        memset(blob, 0, sizeof blob);
        return 0;
    }
    memset(blob, 0, sizeof blob);
    o = (uint32_t)strlen(head);
    if (o + n + n / 70 + 2 + sizeof tail > cap)
        return 0;
    memcpy(out, head, o);
    for (i = 0; i < n; i += 70) {               /* (ssh-keygen's lines of 70) */
        k = n - i < 70 ? n - i : 70;
        memcpy(out + o, b64 + i, k);
        o += k;
        out[o++] = '\n';
    }
    memset(b64, 0, sizeof b64);
    memcpy(out + o, tail, sizeof tail);
    return o + (uint32_t)sizeof tail - 1;
}

uint32_t ssh_format_pubkey(char *out, uint32_t cap, const uint8_t pk[32], const char *comment)
{
    uint8_t blob[64];
    struct sbuf b;
    uint32_t n, c = (uint32_t)strlen(comment);
    sb_init(&b, blob, sizeof blob);
    pubblob(&b, pk);
    if (b.err || cap < 12 + 4 * ((b.len + 2) / 3) + 1 + c + 2)
        return 0;
    memcpy(out, "ssh-ed25519 ", 12);
    n = 12 + b64_encode(out + 12, cap - 12, blob, b.len);
    out[n++] = ' ';
    memcpy(out + n, comment, c);
    n += c;
    out[n++] = '\n';
    out[n] = 0;
    return n;
}

/* ---- KEYS\PASSWD */

static int hexv(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static int hex_take(const char **pp, const char *end, uint8_t *out, uint32_t n)
{
    const char *p = *pp;
    uint32_t i;
    for (i = 0; i < n; i++, p += 2) {
        int a, b;
        if (end - p < 2 || (a = hexv(p[0])) < 0 || (b = hexv(p[1])) < 0)
            return -1;
        out[i] = (uint8_t)(a << 4 | b);
    }
    *pp = p;
    return 0;
}

int ssh_parse_passwd(const char *text, uint32_t n, struct ssh_passwd *out)
{
    static const char pre[] = "glos:pbkdf2-sha256:";
    const char *p = text, *end = text + n;
    uint32_t it = 0, digits = 0;
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
        p++;
    if ((uint32_t)(end - p) < sizeof pre - 1 || memcmp(p, pre, sizeof pre - 1) != 0)
        return -1;
    for (p += sizeof pre - 1; p < end && *p >= '0' && *p <= '9' && digits < 8; p++, digits++)
        it = it * 10 + (uint32_t)(*p - '0');
    if (!digits || it < 1000 || it > 1000000 || p >= end || *p++ != ':' || hex_take(&p, end, out->salt, 16) != 0
        || p >= end || *p++ != ':' || hex_take(&p, end, out->hash, 32) != 0)
        return -1;
    if (p < end && *p != '\r' && *p != '\n' && *p != ' ' && *p != '\t')
        return -1;
    out->iters = it;
    return 0;
}
