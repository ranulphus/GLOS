/* The guide's file, its pages and pictures, and the tour's steps (helpdat.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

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

/* ---- a picture unpacked */

struct unpack {
    const unsigned char *in;
    unsigned in_n;
    unsigned char *window, *out;
    unsigned want, got;
};

static unsigned fill(const unsigned char **p, void *ctx)
{
    struct unpack *u = ctx;
    unsigned n = u->in_n;
    *p = u->in;
    u->in += n, u->in_n = 0;
    return n;
}

static int flush(unsigned n, void *ctx)
{
    struct unpack *u = ctx;
    if (n > u->want - u->got)                   /* (more than its size says: damaged) */
        return 1;
    memcpy(u->out + u->got, u->window, n);
    u->got += n;
    return 0;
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

static unsigned *unpack(const struct helpdat_pic *g)
{
    struct unpack u;
    void *state = malloc(inflate_state_size());
    unsigned *px = NULL;
    size_t bpp = g->colours ? 1 : 3, stride = 1 + (size_t)g->w * bpp, x, y;
    int ok = 1;
    memset(&u, 0, sizeof u);
    u.in = g->data, u.in_n = g->bytes;
    u.want = (unsigned)((size_t)g->colours * 3 + (size_t)g->h * stride);
    u.window = malloc(INFL_WINDOW);
    u.out = malloc(u.want);
    if (state && u.window && u.out && inflate_stream_r(state, fill, flush, &u, u.window) == 0 && u.got == u.want
        && (px = malloc((size_t)g->w * (size_t)g->h * sizeof *px)) != NULL) {
        const unsigned char *pal = u.out;
        unsigned char *rows = u.out + g->colours * 3;
        for (y = 0; ok && y < (size_t)g->h; y++) {
            unsigned char *row = rows + y * stride + 1;
            if (unfilter(row, y ? row - stride : NULL, row[-1], stride - 1, bpp)) {
                ok = 0;                         /* (a filter PNG hasn't: damaged) */
                break;
            }
            for (x = 0; x < (size_t)g->w; x++) {
                const unsigned char *c = g->colours ? pal + 3 * row[x] : row + 3 * x;
                if (g->colours && row[x] >= g->colours) {
                    ok = 0;                     /* (a colour it hasn't: damaged) */
                    break;
                }
                px[y * (size_t)g->w + x] = (unsigned)c[0] << 16 | (unsigned)c[1] << 8 | c[2];
            }
        }
        if (!ok) {
            free(px);
            px = NULL;
        }
    }
    free(u.out);
    free(u.window);
    free(state);
    return px;
}

int helpdat_picture(void *ctx, const char *name, const unsigned **px, int *w, int *h)
{
    struct helpdat *d = ctx;
    int i;
    for (i = 0; d && name && i < d->npics; i++) {
        struct helpdat_pic *g = &d->pic[i];
        if (strcasecmp(g->name, name))
            continue;
        if (!g->px && !g->bad && !(g->px = unpack(g)))
            g->bad = 1;
        if (!g->px)
            return -1;
        *px = g->px, *w = g->w, *h = g->h;
        return 0;
    }
    return -1;
}

void helpdat_free(struct helpdat *h)
{
    int i;
    for (i = 0; i < h->npics; i++) {
        free(h->pic[i].px);
        h->pic[i].px = NULL;
    }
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
