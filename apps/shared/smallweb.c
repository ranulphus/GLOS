/* Gemini and Gopher (smallweb.h): a connection of GLOS's (NET), Gemini's over TLS taken on first use (sdk/tls's
 * tls_open_tofu), the whole page read into memory, then handed on: text/gemini and menus made HTML (gemtext.c).
 * Gemini: gemini://geminiprotocol.net/docs/protocol-specification.gmi (a request is the URL and CR LF; the answer
 * a header "NN META" and, for 2x, the body to the close). Gopher: RFC 1436 and 4266 (the selector, a tab and a
 * search's words, CR LF; the answer to the close). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/glos.h>
#include <glos/net.h>
#include <glos/tls.h>

#include "gemtext.h"
#include "smallweb.h"
#include "url.h"

#define HEADER_MAX 1029                 /* Gemini: two digits, a blank, 1024 bytes of meta, CR LF */

struct buf {
    char *b;
    unsigned long n, room, limit;
};

static int keep(struct buf *k, const char *d, unsigned long n)  /* 0, or 1 at the limit (what fits kept) */
{
    if (k->n + n > k->limit)
        n = k->limit - k->n;
    if (k->n + n + 1 > k->room) {
        unsigned long room = k->room ? k->room * 2 : 16384;
        char *b;
        while (room < k->n + n + 1)
            room *= 2;
        if (room > k->limit + 1)
            room = k->limit + 1;
        if (!(b = realloc(k->b, room)))
            return 1;
        k->b = b, k->room = room;
    }
    memcpy(k->b + k->n, d, n);
    k->n += n;
    k->b[k->n] = 0;
    return k->n >= k->limit;
}

static glos_handle connect_to(struct smallweb *s, const char *host, unsigned port)
{
    unsigned addr;
    const char *at = s->resolve ? strchr(s->resolve, ':') : 0;
    struct in_addr ia;
    glos_handle c;
    int e;
    if (at && (size_t)(at - s->resolve) == strlen(host) && !strncmp(s->resolve, host, strlen(host)) && inet_aton(at + 1, &ia))
        addr = (unsigned)ia.s_addr;
    else if (inet_aton(host, &ia))
        addr = (unsigned)ia.s_addr;
    else if ((e = glos_net_resolve(host, s->timeout_ms, &addr)) != 0) {
        snprintf(s->why, sizeof s->why, e == GLOS_E_NET_NAME ? "no such name: %s"
                                        : e == GLOS_E_NET_DOWN ? "no network (%s)" : "name not found in time: %s", host);
        return 0;
    }
    if (!(c = glos_net_connect(addr, port, s->timeout_ms, 0))) {
        e = glos_error();
        snprintf(s->why, sizeof s->why, "%s:%u: %s", host, port,
                 e == GLOS_E_NET_REFUSED ? "connection refused" : e == GLOS_E_NET_TIMEOUT ? "connection timed out"
                 : e == GLOS_E_NET_DOWN ? "no network" : "connection failed");
        return 0;
    }
    return c;
}

/* ---- the kept certificates (GEMHOSTS.TXT) */

static void hex(const unsigned char fp[32], char out[65])
{
    static const char d[] = "0123456789abcdef";
    int i;
    for (i = 0; i < 32; i++)
        out[2 * i] = d[fp[i] >> 4], out[2 * i + 1] = d[fp[i] & 15];
    out[64] = 0;
}

/* 1 the kept one, 0 none kept (now kept), -1 another kept. */
static int known_check(const char *known, const char *host, unsigned port, const unsigned char fp[32])
{
    FILE *f;
    char line[300], h[128], want[65], have[80];
    unsigned p;
    int r = 0;
    hex(fp, want);
    if ((f = fopen(known, "r")) != NULL) {
        while (r == 0 && fgets(line, sizeof line, f))
            if (sscanf(line, "%127s %u %79s", h, &p, have) == 3 && p == port && !strcmp(h, host))
                r = strcmp(have, want) ? -1 : 1;
        fclose(f);
    }
    if (r == 0 && (f = fopen(known, "a")) != NULL) {
        fprintf(f, "%s %u %s\n", host, port, want);
        fclose(f);
    }
    return r;
}

int smallweb_trust(const char *known, const char *host, unsigned port, const unsigned char fp[32])
{
    FILE *f;
    char *all = NULL, line[300], h[128], want[65];
    size_t n = 0, room = 0;
    unsigned p;
    hex(fp, want);
    if ((f = fopen(known, "r")) != NULL) {      /* (every other host's line kept) */
        while (fgets(line, sizeof line, f)) {
            size_t k = strlen(line);
            if (sscanf(line, "%127s %u", h, &p) == 2 && p == port && !strcmp(h, host))
                continue;
            if (n + k + 1 > room) {
                char *b = realloc(all, room = (n + k + 1) * 2);
                if (!b) {
                    fclose(f);
                    free(all);
                    return -1;
                }
                all = b;
            }
            memcpy(all + n, line, k);
            n += k;
        }
        fclose(f);
    }
    if (!(f = fopen(known, "w"))) {
        free(all);
        return -1;
    }
    if (n)
        fwrite(all, 1, n, f);
    fprintf(f, "%s %u %s\n", host, port, want);
    free(all);
    return fclose(f) == 0 ? 0 : -1;
}

/* ---- Gemini */

static int gemini(struct smallweb *s, struct buf *k)
{
    char url[1100], meta[1030];
    int hops;
    snprintf(url, sizeof url, "%s", s->url);
    for (hops = 0; hops < 6; hops++) {
        struct url_parts u;
        struct tls *t;
        glos_handle c;
        char why[64], *end, req[1100];
        int status, r;
        unsigned long hl;
        if (url_split(url, &u) != 0 || strcmp(u.scheme, "gemini") || !u.host[0]) {
            snprintf(s->why, sizeof s->why, "not a Gemini address: %.100s", url);
            return -1;
        }
        snprintf(s->url_got, sizeof s->url_got, "%s", url);
        snprintf(s->host, sizeof s->host, "%s", u.host);
        s->port = url_port(&u);
        if (!(c = connect_to(s, u.host, s->port)))
            return -1;
        if (!(t = tls_open_tofu(c, u.host, s->timeout_ms, s->fp, why, sizeof why))) {
            snprintf(s->why, sizeof s->why, "%s: %s", u.host, why);
            return -1;
        }
        if (s->known && (r = known_check(s->known, u.host, s->port, s->fp)) < 0) {
            tls_close(t);
            s->changed = 1;
            snprintf(s->why, sizeof s->why, "%s's certificate isn't the one it had before", u.host);
            return -1;
        }
        {
            char *hash = strchr(url, '#');      /* (a request is the URL without its #place: the reader's alone) */
            snprintf(req, sizeof req, "%.*s\r\n", hash ? (int)(hash - url) : (int)strlen(url), url);
        }
        if (strlen(req) > 1026 || tls_write(t, req, strlen(req)) < 0) {
            snprintf(s->why, sizeof s->why, strlen(req) > 1026 ? "the address is too long for Gemini" : "%s: %s",
                     u.host, tls_why(t));
            tls_close(t);
            return -1;
        }
        k->n = 0;
        for (;;) {                              /* the whole answer, to the close */
            char b[2048];
            int n = tls_read(t, b, sizeof b);
            if (n < 0) {
                snprintf(s->why, sizeof s->why, "%s: %s", u.host, tls_why(t));
                tls_close(t);
                return -1;
            }
            if (!n || keep(k, b, (unsigned long)n))
                break;
        }
        tls_close(t);
        if (!k->b || !(end = memchr(k->b, '\n', k->n < HEADER_MAX ? k->n : HEADER_MAX))
            || gemini_header(k->b, (unsigned long)(end - k->b + 1), &status, meta, sizeof meta) != 0) {
            snprintf(s->why, sizeof s->why, "%s gave no Gemini answer", u.host);
            return -1;
        }
        hl = (unsigned long)(end - k->b + 1);
        switch (status / 10) {
        case 1:                                 /* words asked for: the caller asks the user */
            s->input = 1, s->sensitive = status == 11;
            snprintf(s->prompt, sizeof s->prompt, "%s", meta[0] ? meta : "Words for the capsule:");
            snprintf(s->type, sizeof s->type, "text/x-gemini-input");
            return 0;
        case 2: {
            const char *type = meta[0] ? meta : "text/gemini; charset=utf-8";
            if (!strncmp(type, "text/gemini", 11)) {
                unsigned long hn;
                char *h = gemtext_html(k->b + hl, k->n - hl, &hn);
                if (!h) {
                    snprintf(s->why, sizeof s->why, "out of memory");
                    return -1;
                }
                snprintf(s->type, sizeof s->type, "text/html; charset=utf-8");
                if (s->body)
                    s->body(s->arg, h, (unsigned)hn);
                free(h);
            } else {
                snprintf(s->type, sizeof s->type, "%s", type);
                if (s->body && k->n > hl)
                    s->body(s->arg, k->b + hl, (unsigned)(k->n - hl));
            }
            return 0;
        }
        case 3: {                               /* elsewhere: followed, if it is Gemini's */
            char next[1100];
            if (url_resolve(url, meta, next, sizeof next) != 0 || strncmp(next, "gemini:", 7)) {
                snprintf(s->why, sizeof s->why, "the capsule sends you to %.120s", meta);
                return -1;
            }
            snprintf(url, sizeof url, "%s", next);
            continue;
        }
        case 6:
            snprintf(s->why, sizeof s->why, "the capsule asks for a certificate of yours, which this reader hasn't (%d %.80s)",
                     status, meta);
            return -1;
        default:
            snprintf(s->why, sizeof s->why, "the capsule says %d %.120s", status, meta[0] ? meta : "(no reason)");
            return -1;
        }
    }
    snprintf(s->why, sizeof s->why, "too many redirects");
    return -1;
}

/* ---- Gopher */

static int gopher(struct smallweb *s, struct buf *k)
{
    struct url_parts u;
    char type, sel[1024], words[512], req[1600];
    glos_handle c;
    unsigned long body_n;
    if (url_split(s->url, &u) != 0 || !u.host[0]) {
        snprintf(s->why, sizeof s->why, "not a Gopher address: %.100s", s->url);
        return -1;
    }
    snprintf(s->url_got, sizeof s->url_got, "%s", s->url);
    gopher_split(u.path, u.query, u.has_query, &type, sel, words, sizeof words);
    if (type == '7' && !words[0]) {             /* a search: its words first */
        s->input = 1;
        snprintf(s->prompt, sizeof s->prompt, "Words to search for:");
        snprintf(s->type, sizeof s->type, "text/x-gemini-input");
        return 0;
    }
    if (!(c = connect_to(s, u.host, url_port(&u))))
        return -1;
    snprintf(req, sizeof req, "%s%s%s\r\n", sel, type == '7' ? "\t" : "", type == '7' ? words : "");
    {
        const char *p = req;
        size_t n = strlen(req);
        while (n) {
            int r = glos_net_send(c, p, (unsigned)n, s->timeout_ms);
            if (r <= 0) {
                glos_net_close(c, 1);
                snprintf(s->why, sizeof s->why, "%s: connection lost", u.host);
                return -1;
            }
            p += r, n -= (size_t)r;
        }
    }
    for (;;) {                                  /* to the close */
        char b[2048];
        unsigned st = 0;
        int n = glos_net_receive(c, b, sizeof b, s->timeout_ms, &st);
        if (n > 0) {
            if (keep(k, b, (unsigned long)n))
                break;
            continue;
        }
        if (n == 0 && st == GLOS_NETS_CLOSED)
            break;
        glos_net_close(c, 1);
        snprintf(s->why, sizeof s->why, "%s: %s", u.host, n == 0 ? "timed out" : "connection lost");
        return -1;
    }
    glos_net_close(c, 0);
    body_n = k->n;
    if (type == '1' || type == '7' || type == '+') {
        unsigned long hn;
        char title[200], *h;
        snprintf(title, sizeof title, "%s%s", u.host, sel[0] && strcmp(sel, "/") ? sel : "");
        if (!(h = gopher_menu_html(k->b ? k->b : "", body_n, title, &hn))) {
            snprintf(s->why, sizeof s->why, "out of memory");
            return -1;
        }
        snprintf(s->type, sizeof s->type, "text/html; charset=utf-8");
        if (s->body)
            s->body(s->arg, h, (unsigned)hn);
        free(h);
        return 0;
    }
    if (type == '0') {                          /* a text file: its "." line at the end is Gopher's, not the text's */
        if (body_n >= 3 && !memcmp(k->b + body_n - 3, ".\r\n", 3) && (body_n == 3 || k->b[body_n - 4] == '\n'))
            body_n -= 3;
        else if (body_n >= 2 && !memcmp(k->b + body_n - 2, ".\n", 2) && (body_n == 2 || k->b[body_n - 3] == '\n'))
            body_n -= 2;
    }
    snprintf(s->type, sizeof s->type, "%s", type == '0' ? "text/plain" : type == 'h' ? "text/html"
             : type == 'g' ? "image/gif" : type == 'p' ? "image/png" : type == 'I' || type == ':' ? "image/x-gopher"
             : "application/octet-stream");
    if (s->body && body_n)
        s->body(s->arg, k->b, (unsigned)body_n);
    return 0;
}

int smallweb_get(struct smallweb *s)
{
    struct buf k = { 0, 0, 0, 0 };
    int r;
    s->type[0] = s->why[0] = s->prompt[0] = 0, s->input = s->sensitive = s->changed = 0;
    if (!s->timeout_ms)
        s->timeout_ms = 30000;
    k.limit = (s->limit ? s->limit : 2ul << 20) + HEADER_MAX;
    if (!strncmp(s->url, "gemini:", 7))
        r = gemini(s, &k);
    else if (!strncmp(s->url, "gopher:", 7))
        r = gopher(s, &k);
    else {
        snprintf(s->why, sizeof s->why, "not Gemini or Gopher");
        r = -1;
    }
    free(k.b);
    return r;
}
