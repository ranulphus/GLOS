/* Gemini and Gopher for the Web Reader (phase F; docs/v1/apps/web-reader.md), "the small web": a page fetched
   whole, on the caller's thread (webget.c's, or WEB -dump's), and handed on as the Web Reader shows pages: text/gemini
   and Gopher's menus made HTML (gemtext.c), text, pictures and files as they are. On GLOS only (NET, sdk/tls).

   Gemini's certificates are taken on first use (TOFU, as its capsules ask: theirs are mostly their own): the
   SHA-256 of each host's is kept in `known` (GEMHOSTS.TXT: a line "HOST PORT HEX"); one that isn't the kept one is
   refused, and the caller may keep the new one (smallweb_trust) and ask again. */
#ifndef SMALLWEB_H
#define SMALLWEB_H

struct smallweb {
    /* in */
    const char *url;                    /* gemini: or gopher: */
    const char *known;                  /* Gemini's kept certificates' file; NULL: none kept, every one taken */
    const char *resolve;                /* "NAME:a.b.c.d": that name's address (as http_get's; tests) */
    unsigned timeout_ms;                /* 0: 30 seconds */
    unsigned long limit;                /* the most bytes of a page (0: 2 MB) */
    int (*body)(void *arg, const void *data, unsigned n);  /* the page's bytes; nonzero: no more wanted */
    void *arg;
    /* out */
    char type[96];                      /* "text/html; charset=utf-8" (made), "text/plain", "image/png" ... */
    char url_got[1024];                 /* the URL it came from, after redirects */
    char why[160];                      /* a failure's reason, in a few words */
    int input;                          /* 1: the capsule (status 1x) or a Gopher search asks for words: prompt */
    int sensitive;                      /* ... and they are not to be shown as typed (status 11) */
    char prompt[256];
    int changed;                        /* refused: the certificate isn't the one kept for this host (fp: the new one) */
    unsigned char fp[32];               /* Gemini: the certificate's SHA-256 */
    char host[128];                     /* ... and where it was asked */
    unsigned port;
};

/* The page fetched: 0 (its bytes through body; or input set), or -1 (why). */
int smallweb_get(struct smallweb *s);

/* A host's certificate kept as its own from now on (the one a refusal saw): 0, or -1. */
int smallweb_trust(const char *known, const char *host, unsigned port, const unsigned char fp[32]);

#endif
