/* The guide's file, its pages and pictures, and the tour's steps (helpdat.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <glos/gfx.h>

#include "helpdat.h"
#include "../../loader/inflate.h"

/* ---- the file */

static int starts(const char *p, const char *end, const char *with)    /* the bytes at p begin `with` */
{
    size_t n = strlen(with);
    return (size_t)(end - p) >= n && !memcmp(p, with, n);
}

static int number(const char **p, const char *end, long *v)    /* a space, then a number of digits */
{
    const char *q = *p;
    long x = 0;
    if (q >= end || *q != ' ')
        return -1;
    for (q++; q < end && *q >= '0' && *q <= '9' && x < 100000000L; q++)
        x = x * 10 + (*q - '0');
    if (q == *p + 1 || (q < end && *q >= '0' && *q <= '9'))
        return -1;
    *p = q, *v = x;
    return 0;
}

int helpdat_read(struct helpdat *h, const char *dat, long size)
{
    const char *p, *end = dat + size;
    memset(h, 0, sizeof *h);
    if (size < 11 || (memcmp(dat, "GLOSHELP 1\n", 11) && memcmp(dat, "GLOSHELP 2\n", 11)))
        return -1;
    for (p = dat + 11; p < end;) {
        const char *line_end = memchr(p, '\n', (size_t)(end - p)), *name = p + 4, *q;
        size_t n;
        if (!starts(p, end, "=== ") || !line_end)
            return -1;
        for (q = name; q < line_end && *q != ' '; q++)
            ;
        n = (size_t)(q - name);
        if (n == 0 || n >= sizeof h->page[0].name)
            return -1;
        if (q < line_end) {                     /* a picture: its size, its colours, its bytes */
            long w, hh, colours, bytes;
            if (number(&q, line_end, &w) || number(&q, line_end, &hh) || number(&q, line_end, &colours)
                || number(&q, line_end, &bytes) || q != line_end || w < 1 || hh < 1 || w > HELPDAT_PIC_MAX
                || hh > HELPDAT_PIC_MAX || colours > 256 || bytes < 1 || bytes > end - line_end - 1)
                return -1;
            if (h->npics < HELPDAT_PICTURES) {
                struct helpdat_pic *g = &h->pic[h->npics++];
                memcpy(g->name, name, n);
                g->name[n] = 0;
                g->w = (int)w, g->h = (int)hh, g->colours = (int)colours;
                g->data = (const unsigned char *)line_end + 1;
                g->bytes = (unsigned)bytes;
            }
            p = line_end + 1 + bytes;
            if (p < end && *p == '\n')          /* (its line's end) */
                p++;
            continue;
        }
        {                                       /* a page: its text, to the next entry */
            const char *text = line_end + 1, *next = text;
            while (next < end && !starts(next, end, "=== ")) {
                const char *nl = memchr(next, '\n', (size_t)(end - next));
                next = nl ? nl + 1 : end;
            }
            if (h->npages < HELPDAT_PAGES) {
                struct helpdat_page *g = &h->page[h->npages++];
                memcpy(g->name, name, n);
                g->name[n] = 0;
                g->text = text;
                g->len = (int)(next - text);
                memcpy(g->title, g->name, n + 1);       /* (its name, until its first line says better) */
                if (g->len > 2 && text[0] == '#' && text[1] == ' ') {
                    const char *e = memchr(text, '\n', (size_t)g->len);
                    size_t t = (size_t)((e ? e : text + g->len) - (text + 2));
                    if (t >= sizeof g->title)
                        t = sizeof g->title - 1;
                    memcpy(g->title, text + 2, t);
                    g->title[t] = 0;
                }
            }
            p = next;
        }
    }
    return h->npages ? 0 : -1;
}

int helpdat_page(const struct helpdat *h, const char *name, size_t n)
{
    int i;
    for (i = 0; i < h->npages; i++) {
        size_t len = strlen(h->page[i].name);
        if (n && (n == len || (n + 3 == len && !strcmp(h->page[i].name + n, ".MD")))
            && !strncasecmp(name, h->page[i].name, n))
            return i;
    }
    return -1;
}

/* ---- what the pictures hold of memory (helpdat_held, helpdat_peak): their pixels, and while one is unpacked the
   inflater's window and state and two of its rows */

static unsigned long held, peak;

static void *take(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (p && (held += n) > peak)
        peak = held;
    return p;
}

static void give(void *p, size_t n)
{
    if (p) {
        free(p);
        held -= n;
    }
}

unsigned long helpdat_held(void) { return held; }
unsigned long helpdat_peak(void) { return peak; }
void helpdat_peak_reset(void) { peak = held; }

/* ---- a picture unpacked a row at a time, as the inflater gives its bytes: its palette, then each row's filter
   undone against the row above and the row put in the surface's format, so no more than two rows of it are kept on
   the way */

struct unpack {
    const struct helpdat_pic *g;
    const unsigned char *in;
    unsigned in_n;
    unsigned char *window;
    unsigned char pal[768];             /* its colours (red, green, blue) */
    size_t pal_n, pal_have;
    unsigned char *cur, *prev;          /* the row coming (its filter's byte, then its pixels' bytes) and the one before */
    size_t stride, have, bpp;
    int y, bad;
    struct gfx_surface *surf;           /* where its rows go */
    unsigned lut[256];                  /* (16 and 32 bits) its colours in the surface's format */
    int dithered;                       /* (8 bits, a palette's picture) dith made: each pixel a look-up */
    unsigned char dith[16][256];        /* ... its colours dithered at each place of the 4 by 4 pattern (y & 3, x & 3) */
};

static void row_surf(struct unpack *u, const unsigned char *pixels);

static unsigned fill(const unsigned char **p, void *ctx)
{
    struct unpack *u = ctx;
    unsigned n = u->in_n;
    *p = u->in;
    u->in += n, u->in_n = 0;
    return n;
}

/* PNG's filters undone, a row at a time (bpp: the bytes a pixel takes; prev the row above, unfiltered, or NULL). */
static int unfilter(unsigned char *row, const unsigned char *prev, int f, size_t n, size_t bpp)
{
    size_t x;
    for (x = 0; x < n; x++) {
        int a = x >= bpp ? row[x - bpp] : 0, b = prev ? prev[x] : 0, c = prev && x >= bpp ? prev[x - bpp] : 0;
        int pa, pb, pc;
        switch (f) {
        case 0: break;
        case 1: row[x] = (unsigned char)(row[x] + a); break;
        case 2: row[x] = (unsigned char)(row[x] + b); break;
        case 3: row[x] = (unsigned char)(row[x] + (a + b) / 2); break;
        case 4:
            pa = b - c < 0 ? c - b : b - c, pb = a - c < 0 ? c - a : a - c;
            pc = a + b - 2 * c < 0 ? 2 * c - a - b : a + b - 2 * c;
            row[x] = (unsigned char)(row[x] + (pa <= pb && pa <= pc ? a : pb <= pc ? b : c));
            break;
        default: return -1;
        }
    }
    return 0;
}

static int flush(unsigned n, void *ctx)
{
    struct unpack *u = ctx;
    const unsigned char *p = u->window;
    while (n) {
        size_t k;
        if (u->pal_have < u->pal_n) {           /* its palette first */
            k = u->pal_n - u->pal_have < n ? u->pal_n - u->pal_have : n;
            memcpy(u->pal + u->pal_have, p, k);
            u->pal_have += k;
        } else {
            unsigned char *t;
            size_t x;
            if (u->y >= u->g->h)                /* (more than its size says: damaged) */
                return u->bad = 1;
            k = u->stride - u->have < n ? u->stride - u->have : n;
            memcpy(u->cur + u->have, p, k);
            if ((u->have += k) == u->stride) {
                if (unfilter(u->cur + 1, u->y ? u->prev + 1 : NULL, u->cur[0], u->stride - 1, u->bpp))
                    return u->bad = 1;          /* (a filter PNG hasn't) */
                for (x = 0; u->g->colours && x < (size_t)u->g->w; x++)
                    if (u->cur[1 + x] >= u->g->colours)
                        return u->bad = 1;      /* (a colour it hasn't) */
                row_surf(u, u->cur + 1);
                t = u->prev, u->prev = u->cur, u->cur = t;
                u->have = 0;
                u->y++;
            }
        }
        p += k, n -= (unsigned)k;
    }
    return 0;
}

/* Pixel x of a row: its colour, 00RRGGBBh. */
static unsigned colour(const struct unpack *u, const unsigned char *pixels, size_t x)
{
    const unsigned char *c = u->g->colours ? u->pal + 3 * pixels[x] : pixels + 3 * x;
    return (unsigned)c[0] << 16 | (unsigned)c[1] << 8 | c[2];
}

static void row_surf(struct unpack *u, const unsigned char *pixels)
{
    unsigned char *o = u->surf->pix + (size_t)u->y * u->surf->pitch;
    size_t x;
    if (u->y == 0 && u->g->colours && u->surf->fmt.bpp > 8)    /* (its palette in the format, once) */
        for (x = 0; x < (size_t)u->g->colours; x++)
            u->lut[x] = gfx_px(&u->surf->fmt, (unsigned)u->pal[3 * x] << 16 | (unsigned)u->pal[3 * x + 1] << 8
                                              | u->pal[3 * x + 2]);
    if (u->y == 0 && u->g->colours && u->surf->fmt.bpp == 8
        && (size_t)u->g->w * (size_t)u->g->h >= 16u * (size_t)u->g->colours) {
        /* (perf11, 2026-12-19) A palette's picture at 8 bits: its colours dithered once at each of the pattern's 16
           places, then each pixel looked up; gfx_pal_dither's own answers, so the same pixels. It was gfx_pal_dither
           a pixel, three divisions each: the tour's step on the 486 spent most of its time there (a 280 by 140
           picture, ~40,000 of them). */
        int i;
        for (i = 0; i < 16; i++)
            for (x = 0; x < (size_t)u->g->colours; x++)
                u->dith[i][x] = gfx_pal_dither((unsigned)u->pal[3 * x] << 16 | (unsigned)u->pal[3 * x + 1] << 8
                                               | u->pal[3 * x + 2], i & 3, i >> 2);
        u->dithered = 1;
    }
    if (u->dithered) {
        const unsigned char (*d)[256] = &u->dith[(u->y & 3) * 4];
        for (x = 0; x < (size_t)u->g->w; x++)
            o[x] = d[x & 3][pixels[x]];
        return;
    }
    for (x = 0; x < (size_t)u->g->w; x++) {
        if (u->surf->fmt.bpp == 8)              /* (dithered from its top left corner) */
            o[x] = gfx_pal_dither(colour(u, pixels, x), (int)x, u->y);
        else if (u->surf->fmt.bpp == 16)
            ((unsigned short *)(void *)o)[x] = (unsigned short)(u->g->colours ? u->lut[pixels[x]]
                                                                : gfx_px(&u->surf->fmt, colour(u, pixels, x)));
        else
            ((unsigned *)(void *)o)[x] = u->g->colours ? u->lut[pixels[x]] : gfx_px(&u->surf->fmt, colour(u, pixels, x));
    }
}

/* g unpacked through u (its surface set): 0, or -1 when it is damaged (or no memory). */
static int unpack(const struct helpdat_pic *g, struct unpack *u)
{
    size_t ssize = inflate_state_size(), rows;
    void *state = take(ssize);
    int ok;
    u->g = g;
    u->in = g->data, u->in_n = g->bytes;
    u->pal_n = (size_t)g->colours * 3;
    u->bpp = g->colours ? 1 : 3;
    u->stride = 1 + (size_t)g->w * u->bpp;
    rows = 2 * u->stride;
    u->window = take(INFL_WINDOW);
    u->cur = take(rows);
    u->prev = u->cur ? u->cur + u->stride : NULL;
    ok = state && u->window && u->cur && inflate_stream_r(state, fill, flush, u, u->window) == 0 && !u->bad
         && u->pal_have == u->pal_n && u->y == g->h && u->have == 0;
    give(u->cur < u->prev ? u->cur : u->prev, rows);
    give(u->window, INFL_WINDOW);
    give(state, ssize);
    return ok ? 0 : -1;
}

static struct helpdat_pic *named(struct helpdat *d, const char *name)
{
    int i;
    for (i = 0; d && name && i < d->npics; i++)
        if (!strcasecmp(d->pic[i].name, name))
            return &d->pic[i];
    return NULL;
}

int helpdat_has(struct helpdat *h, const char *name)
{
    return named(h, name) != NULL;
}

int helpdat_surface(struct helpdat *h, const char *name, const struct gfx_fmt *fmt, struct gfx_surface *out)
{
    struct helpdat_pic *g = named(h, name);
    struct unpack u;
    size_t bytes = fmt ? fmt->bpp / 8u : 0, size;
    unsigned char *pix;
    memset(out, 0, sizeof *out);
    if (!g || g->bad || (bytes != 1 && bytes != 2 && bytes != 4))
        return -1;
    size = (size_t)g->w * bytes * (size_t)g->h;
    if (!(pix = take(size)))
        return -1;
    gfx_init(out, pix, g->w, g->h, (unsigned)((size_t)g->w * bytes), fmt);
    memset(&u, 0, sizeof u);
    u.surf = out;
    if (unpack(g, &u) != 0) {
        g->bad = 1;
        give(pix, size);
        memset(out, 0, sizeof *out);
        return -1;
    }
    return 0;
}

void helpdat_surface_free(struct gfx_surface *s)
{
    if (s->pix)
        give(s->pix, (size_t)s->pitch * (size_t)s->h);
    memset(s, 0, sizeof *s);
}

/* ---- Markdown as words */

void helpdat_plain(const char *line, size_t n, char *out, size_t room)
{
    size_t i, k = 0;
    for (i = 0; i < n && (line[i] == '#' || line[i] == ' ' || line[i] == '-' || line[i] == '>' || line[i] == '|'); i++)
        ;
    for (; i < n && k + 1 < room; i++) {
        if (line[i] == '*' || line[i] == '`' || line[i] == '[' || (line[i] == '!' && i + 1 < n && line[i + 1] == '['))
            continue;                           /* (a picture's "![": its words, as a link's) */
        if (line[i] == ']' && i + 1 < n && line[i + 1] == '(') {       /* a link: its words, not where it goes */
            while (i < n && line[i] != ')')
                i++;
            continue;
        }
        out[k++] = line[i] == '|' ? ' ' : line[i];
    }
    out[k] = 0;
}

/* ---- the tour */

static const char *const places[HELPDAT_PLACES] = { "*At the Start button.*", "*At the task bar.*",
                                                    "*At the notification area.*", "*At the clock.*" };

static const char *line_of(const char *p, const char *end, const char *with)  /* the next line beginning `with` */
{
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        if (starts(p, end, with))
            return p;
        p = nl ? nl + 1 : end;
    }
    return NULL;
}

static size_t trimmed(const char *p, const char *e)    /* the line's length less its spaces at the end */
{
    while (e > p && (e[-1] == ' ' || e[-1] == '\r' || e[-1] == '\t'))
        e--;
    return (size_t)(e - p);
}

/* A picture's line of its own, "![words](NAME)": its name into out (1), or 0. */
static int picture_line(const char *p, size_t n, char *out, size_t room)
{
    const char *close, *e = p + n;
    if (n < 6 || p[0] != '!' || p[1] != '[' || p[n - 1] != ')')
        return 0;
    if (!(close = memchr(p + 2, ']', n - 2)) || close + 1 >= e || close[1] != '(')
        return 0;
    n = (size_t)(e - 1 - (close + 2));
    if (n == 0 || n >= room || memchr(close + 2, ' ', n))
        return 0;
    memcpy(out, close + 2, n);
    out[n] = 0;
    return 1;
}

int helpdat_tour(const char *text, int len, struct helpdat_step *steps, int max)
{
    const char *p = text, *end = text + (len > 0 ? len : 0);
    int n = 0;
    while (n < max && (p = line_of(p, end, "## ")) != NULL) {
        struct helpdat_step *s = &steps[n];
        const char *e = memchr(p, '\n', (size_t)(end - p)), *tail;
        size_t k = 0, t;
        memset(s, 0, sizeof *s);
        if (!e)
            e = end;
        t = trimmed(p + 3, e);
        snprintf(s->title, sizeof s->title, "%.*s", (int)t, p + 3);
        p = e < end ? e + 1 : end;
        tail = line_of(p, end, "## ");
        if (!tail)
            tail = end;
        while (p < tail) {                      /* its lines: the place, the picture, the words */
            const char *le = memchr(p, '\n', (size_t)(tail - p));
            char line[400];
            int i, said = 0;
            if (!le)
                le = tail;
            t = trimmed(p, le);
            for (i = 0; i < HELPDAT_PLACES; i++)
                if (t == strlen(places[i]) && !memcmp(p, places[i], t))
                    s->place = i + 1, said = 1;
            if (!said && picture_line(p, t, s->picture, sizeof s->picture))
                said = 1;
            if (!said) {
                helpdat_plain(p, t, line, sizeof line);
                if (line[0] && k + 2 < sizeof s->text)
                    k += (size_t)snprintf(s->text + k, sizeof s->text - k, "%s%s",
                                          k && s->text[k - 1] != '\n' ? " " : "", line);
                else if (!line[0] && k && k + 2 < sizeof s->text && s->text[k - 1] != '\n')
                    s->text[k++] = '\n', s->text[k] = 0;        /* (an empty line: the paragraph ends) */
                if (k >= sizeof s->text)
                    k = sizeof s->text - 1;
            }
            p = le < tail ? le + 1 : tail;
        }
        while (k && (s->text[k - 1] == '\n' || s->text[k - 1] == ' '))
            s->text[--k] = 0;
        n++;
        p = tail;
    }
    return n;
}
