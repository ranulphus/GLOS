/* PAINT's picture and what its tools do to it (paintdoc.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "paintdoc.h"

/* ---- the picture */

static void all_again(struct pd_doc *d);
static int clip_rect(const struct pd_doc *d, int *x, int *y, int *w, int *h);

static struct pd_doc *make(int w, int h)
{
    struct pd_doc *d;
    if (w < 1 || h < 1 || w > PD_MAX || h > PD_MAX || !(d = calloc(1, sizeof *d)))
        return NULL;
    d->w = w, d->h = h;
    d->n = 1;
    d->layer[0].visible = 1, d->layer[0].opacity = 255;
    strcpy(d->layer[0].name, "Background");
    if (!(d->flat = malloc((size_t)w * (size_t)h * sizeof *d->flat))) {
        free(d);
        return NULL;
    }
    return d;
}

struct pd_doc *pd_new(int w, int h, unsigned paper)
{
    struct pd_doc *d = make(w, h);
    size_t i, all = (size_t)w * (size_t)h;
    if (!d)
        return NULL;
    if (!(d->layer[0].px = malloc(all * sizeof *d->layer[0].px))) {
        pd_free(d);
        return NULL;
    }
    for (i = 0; i < all; i++)
        d->layer[0].px[i] = 0xFF000000u | (paper & 0xFFFFFFu);
    pd_flatten(d, 0, 0, w, h);
    pd_clean(d);
    return d;
}

struct pd_doc *pd_from(unsigned *px, int w, int h)
{
    struct pd_doc *d = make(w, h);
    size_t i, all = (size_t)w * (size_t)h;
    if (!d)
        return NULL;
    for (i = 0; i < all; i++)
        px[i] |= 0xFF000000u;
    d->layer[0].px = px;
    pd_flatten(d, 0, 0, w, h);
    pd_clean(d);
    return d;
}

void pd_free(struct pd_doc *d)
{
    int i;
    if (!d)
        return;
    for (i = 0; i < d->n; i++)
        free(d->layer[i].px);
    free(d->flat);
    free(d);
}

void pd_clean(struct pd_doc *d) { d->x0 = d->y0 = d->x1 = d->y1 = 0; }

static void touch(struct pd_doc *d, int x0, int y0, int x1, int y1)     /* (x1, y1 past the end; clipped) */
{
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > d->w)
        x1 = d->w;
    if (y1 > d->h)
        y1 = d->h;
    if (x1 <= x0 || y1 <= y0)
        return;
    if (d->x1 <= d->x0) {
        d->x0 = x0, d->y0 = y0, d->x1 = x1, d->y1 = y1;
        return;
    }
    if (x0 < d->x0)
        d->x0 = x0;
    if (y0 < d->y0)
        d->y0 = y0;
    if (x1 > d->x1)
        d->x1 = x1;
    if (y1 > d->y1)
        d->y1 = y1;
}

/* One channel of a layer's colour (s) blended with what is under it (b), in the layer's mode. */
static unsigned blend1(int mode, unsigned b, unsigned s)
{
    switch (mode) {
    case PD_MULTIPLY: return (b * s + 127) / 255;
    case PD_ADDITIVE: return b + s > 255 ? 255 : b + s;
    case PD_SCREEN: return 255 - ((255 - b) * (255 - s) + 127) / 255;
    case PD_OVERLAY: return b < 128 ? (2 * b * s + 127) / 255 : 255 - (2 * (255 - b) * (255 - s) + 127) / 255;
    case PD_DIFFERENCE: return b > s ? b - s : s - b;
    case PD_LIGHTEN: return b > s ? b : s;
    case PD_DARKEN: return b < s ? b : s;
    }
    return s;
}

/* A layer's pixel p (its alpha a, the layer's opacity taken in) put onto q, what is under it (AARRGGBBh), in a
   mode: what they make together (W3C's compositing: where q is partly clear, the blend counts by as much as q
   is there, and the result is one over the other). */
static unsigned over(unsigned q, unsigned p, unsigned a, int mode)
{
    unsigned qa = q >> 24, oa, out = 0;
    int k;
    if (!a)
        return q;
    if (!qa)                                    /* (nothing under it: as it is) */
        return a << 24 | (p & 0xFFFFFFu);
    if (qa == 255) {                            /* (the usual: onto something opaque) */
        for (k = 0; k < 24; k += 8) {
            unsigned pc = p >> k & 255, qc = q >> k & 255;
            if (mode)
                pc = blend1(mode, qc, pc);
            out |= (a == 255 ? pc : (pc * a + qc * (255 - a)) / 255) << k;
        }
        return 0xFF000000u | out;
    }
    oa = a + qa * (255 - a) / 255;              /* the one over the other: its alpha, then each colour by the two's */
    for (k = 0; k < 24; k += 8) {
        unsigned pc = p >> k & 255, qc = q >> k & 255;
        if (mode)
            pc = ((255 - qa) * pc + qa * blend1(mode, qc, pc)) / 255;
        out |= ((pc * a * 255 + qc * qa * (255 - a)) / (oa * 255)) << k;
    }
    return oa << 24 | out;
}

/* What shows: the layers one over another, each in its mode, and then on a chequered ground where they are not
   all opaque (or on `paper`, plain, for pd_render). */
static void compose(const struct pd_doc *d, unsigned *to, int x0, int y0, int x1, int y1, int plain, unsigned paper)
{
    int x, y, i;
    for (y = y0; y < y1; y++) {
        unsigned *out = to + (size_t)y * d->w;
        if (d->n == 1 && d->layer[0].visible && d->layer[0].opacity == 255 && !plain) {  /* (the usual: quickly) */
            const unsigned *in = d->layer[0].px + (size_t)y * d->w;
            for (x = x0; x < x1; x++)
                out[x] = (in[x] >> 24) == 255 ? in[x] & 0xFFFFFFu : ((x >> 3) + (y >> 3)) & 1 ? 0xC0C0C0u : 0xFFFFFFu;
            continue;
        }
        for (x = x0; x < x1; x++) {
            unsigned q = 0, a, c;
            for (i = 0; i < d->n; i++) {
                unsigned p;
                if (!d->layer[i].visible)
                    continue;
                p = d->layer[i].px[(size_t)y * d->w + x];
                q = over(q, p, (p >> 24) * d->layer[i].opacity / 255, d->layer[i].mode);
            }
            if (plain == 2) {                   /* (as the layers make it, clear and all: pd_flatten_all's) */
                out[x] = q;
                continue;
            }
            if ((a = q >> 24) == 255) {
                out[x] = q & 0xFFFFFFu;
                continue;
            }
            c = plain ? paper : ((x >> 3) + (y >> 3)) & 1 ? 0xC0C0C0u : 0xFFFFFFu;
            out[x] = ((q >> 16 & 255) * a + (c >> 16 & 255) * (255 - a)) / 255 << 16
                   | ((q >> 8 & 255) * a + (c >> 8 & 255) * (255 - a)) / 255 << 8
                   | ((q & 255) * a + (c & 255) * (255 - a)) / 255;
        }
    }
}

void pd_flatten(struct pd_doc *d, int x0, int y0, int x1, int y1)
{
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > d->w)
        x1 = d->w;
    if (y1 > d->h)
        y1 = d->h;
    compose(d, d->flat, x0, y0, x1, y1, 0, 0);
}

void pd_render(const struct pd_doc *d, unsigned *out, unsigned paper)
{
    compose(d, out, 0, 0, d->w, d->h, paper == PD_NONE ? 2 : 1, paper);
}

unsigned pd_get(const struct pd_doc *d, int x, int y)
{
    return x < 0 || y < 0 || x >= d->w || y >= d->h ? 0 : d->flat[(size_t)y * d->w + x];
}

/* ---- the tools */

/* A tool's colour as a layer's pixel: opaque, or clear for PD_CLEAR. */
static unsigned ink(unsigned c) { return c == PD_CLEAR ? 0 : 0xFF000000u | (c & 0xFFFFFFu); }

/* ---- the selection: what the tools may change */

void pd_clip(struct pd_doc *d, int x, int y, int w, int h, const unsigned char *mask)
{
    d->cx = x, d->cy = y, d->cw = w > 0 && h > 0 ? w : 0, d->ch = h;
    d->cmask = d->cw ? mask : NULL;
}

static int in_sel(const struct pd_doc *d, int x, int y)
{
    if (!d->cw)
        return 1;
    if (x < d->cx || y < d->cy || x >= d->cx + d->cw || y >= d->cy + d->ch)
        return 0;
    return !d->cmask || d->cmask[(size_t)(y - d->cy) * d->cw + (x - d->cx)];
}

/* A row's pixels from x0 to x1 (the last one), clipped to the picture and the selection, on the current layer. */
static void span(struct pd_doc *d, int y, int x0, int x1, unsigned argb)
{
    unsigned *p;
    if (y < 0 || y >= d->h)
        return;
    if (x0 < 0)
        x0 = 0;
    if (x1 >= d->w)
        x1 = d->w - 1;
    if (d->cw) {
        if (y < d->cy || y >= d->cy + d->ch)
            return;
        if (x0 < d->cx)
            x0 = d->cx;
        if (x1 >= d->cx + d->cw)
            x1 = d->cx + d->cw - 1;
        if (d->cmask) {
            const unsigned char *m = d->cmask + (size_t)(y - d->cy) * d->cw - d->cx;
            for (p = d->layer[d->cur].px + (size_t)y * d->w + x0; x0 <= x1; x0++, p++)
                if (m[x0])
                    *p = argb;
            return;
        }
    }
    for (p = d->layer[d->cur].px + (size_t)y * d->w + x0; x0 <= x1; x0++)
        *p++ = argb;
}

/* A round tip `size` wide with its middle on (x, y): the rows of a disc (for an even size, the middle is
   the pixel right of and under its centre; two wide is a square of four). */
static void tip(struct pd_doc *d, int x, int y, unsigned argb, int size)
{
    int r, i, left = x - size / 2, top = y - size / 2;
    if (size <= 1) {
        span(d, y, x, x, argb);
        return;
    }
    for (r = 0; r < size; r++) {
        int dy = 2 * r + 1 - size, a = 0, b = size - 1;         /* (in half pixels from the centre) */
        for (i = 0; i < size; i++) {
            int dx = 2 * i + 1 - size;
            if (dx * dx + dy * dy < size * size - 1)    /* (a little inside the circle: three wide is a
                                                           cross, four wide has its corners off) */
                break;
        }
        a = i, b = size - 1 - i;
        if (a <= b)
            span(d, top + r, left + a, left + b, argb);
    }
}

/* A shape given as a picture of it: the current layer's pixels where mask has a byte that isn't 0 take the
   colour, the shape's corner at (x, y) (clipped). Text is put on a picture so (the app has the letters drawn). */
void pd_stamp(struct pd_doc *d, const unsigned char *mask, int w, int h, int x, int y, unsigned colour)
{
    unsigned argb = ink(colour);
    int i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            if (mask[j * w + i]) {
                int a = i;
                while (i + 1 < w && mask[j * w + i + 1])
                    i++;
                span(d, y + j, x + a, x + i, argb);
            }
    touch(d, x, y, x + w, y + h);
}

void pd_dot(struct pd_doc *d, int x, int y, unsigned colour, int size)
{
    if (size < 1)
        size = 1;
    tip(d, x, y, ink(colour), size);
    touch(d, x - size / 2, y - size / 2, x - size / 2 + size, y - size / 2 + size);
}

void pd_line(struct pd_doc *d, int xa, int ya, int xb, int yb, unsigned colour, int size)
{
    int dx = abs(xb - xa), dy = -abs(yb - ya), sx = xa < xb ? 1 : -1, sy = ya < yb ? 1 : -1, err = dx + dy;
    int lx = xa < xb ? xa : xb, ly = ya < yb ? ya : yb, hx = xa < xb ? xb : xa, hy = ya < yb ? yb : ya, x = xa, y = ya;
    unsigned argb = ink(colour);
    if (size < 1)
        size = 1;
    for (;;) {                                  /* (Bresenham's, a tip at each of its pixels) */
        int e2 = 2 * err;
        if (x + size >= 0 && y + size >= 0 && x - size < d->w && y - size < d->h)       /* (far outside: no work) */
            tip(d, x, y, argb, size);
        if (x == xb && y == yb)
            break;
        if (e2 >= dy)
            err += dy, x += sx;
        if (e2 <= dx)
            err += dx, y += sy;
    }
    touch(d, lx - size / 2, ly - size / 2, hx - size / 2 + size, hy - size / 2 + size);
}

static void order(int *a, int *b)
{
    if (*a > *b) {
        int t = *a;
        *a = *b, *b = t;
    }
}

void pd_rect(struct pd_doc *d, int xa, int ya, int xb, int yb, unsigned colour, int size, unsigned fill)
{
    unsigned argb = ink(colour);
    int y;
    order(&xa, &xb);
    order(&ya, &yb);
    if (size < 0)
        size = 0;
    for (y = ya < 0 ? 0 : ya; y <= yb && y < d->h; y++) {
        if (y < ya + size || y > yb - size || xb - xa + 1 <= 2 * size) {
            if (size)
                span(d, y, xa, xb, argb);
            else if (fill != PD_NONE)
                span(d, y, xa, xb, ink(fill));
            continue;
        }
        if (size) {
            span(d, y, xa, xa + size - 1, argb);
            span(d, y, xb - size + 1, xb, argb);
        }
        if (fill != PD_NONE)
            span(d, y, xa + size, xb - size, ink(fill));
    }
    touch(d, xa, ya, xb + 1, yb + 1);
}

/* Is the pixel (x, y) inside the ellipse that fills the box x0..x1, y0..y1? Its centre against the ellipse's
   equation, in half pixels and whole numbers. */
static int in_oval(int x, int y, int x0, int y0, int x1, int y1)
{
    long long a = x1 - x0 + 1, b = y1 - y0 + 1, dx = 2 * (long long)x - (x0 + x1), dy = 2 * (long long)y - (y0 + y1);
    return dx * dx * b * b + dy * dy * a * a <= a * a * b * b;
}

/* The ellipse's row y: its first pixel (the last is its mirror), or 0 if the row has none of it. */
static int oval_row(int y, int x0, int y0, int x1, int y1, int *first)
{
    int lo = x0, hi = (x0 + x1) / 2;
    if (y < y0 || y > y1 || x1 < x0 || !in_oval(hi, y, x0, y0, x1, y1))
        return 0;
    while (lo < hi) {                           /* (the leftmost pixel inside: the row is inside from it to the middle) */
        int mid = (lo + hi) / 2;
        if (in_oval(mid, y, x0, y0, x1, y1))
            hi = mid;
        else
            lo = mid + 1;
    }
    *first = lo;
    return 1;
}

void pd_ellipse(struct pd_doc *d, int xa, int ya, int xb, int yb, unsigned colour, int size, unsigned fill)
{
    unsigned argb = ink(colour);
    int y;
    order(&xa, &xb);
    order(&ya, &yb);
    if (size < 0)
        size = 0;
    for (y = ya < 0 ? 0 : ya; y <= yb && y < d->h; y++) {
        int o = 0, i = 0, has_in;
        if (!oval_row(y, xa, ya, xb, yb, &o))
            continue;
        has_in = oval_row(y, xa + size, ya + size, xb - size, yb - size, &i);
        if (!size) {
            if (fill != PD_NONE)
                span(d, y, o, xa + xb - o, ink(fill));
        } else if (!has_in) {
            span(d, y, o, xa + xb - o, argb);
        } else {
            span(d, y, o, i - 1, argb);
            span(d, y, xa + xb - i + 1, xa + xb - o, argb);
            if (fill != PD_NONE)
                span(d, y, i, xa + xb - i, ink(fill));
        }
    }
    touch(d, xa, ya, xb + 1, yb + 1);
}

/* The rounded rectangle's row y: its first pixel (the last is its mirror), or 0 if the row has none of it. Its
   corners are the quarters of a circle `r` wide (at most half the shorter side). */
static int rr_row(int y, int x0, int y0, int x1, int y1, int r, int *first)
{
    if (y < y0 || y > y1 || x1 < x0)
        return 0;
    if (r > (x1 - x0 + 1) / 2)
        r = (x1 - x0 + 1) / 2;
    if (r > (y1 - y0 + 1) / 2)
        r = (y1 - y0 + 1) / 2;
    if (r <= 0 || (y >= y0 + r && y <= y1 - r)) {
        *first = x0;
        return 1;
    }
    if (y < y0 + r)
        return oval_row(y, x0, y0, x0 + 2 * r - 1, y0 + 2 * r - 1, first);
    return oval_row(y, x0, y1 - 2 * r + 1, x0 + 2 * r - 1, y1, first);
}

void pd_rrect(struct pd_doc *d, int xa, int ya, int xb, int yb, unsigned colour, int size, unsigned fill, int radius)
{
    unsigned argb = ink(colour);
    int y, inner;
    order(&xa, &xb);
    order(&ya, &yb);
    if (size < 0)
        size = 0;
    inner = radius - size < 0 ? 0 : radius - size;
    for (y = ya < 0 ? 0 : ya; y <= yb && y < d->h; y++) {
        int o = 0, i = 0, has_in;
        if (!rr_row(y, xa, ya, xb, yb, radius, &o))
            continue;
        has_in = size && rr_row(y, xa + size, ya + size, xb - size, yb - size, inner, &i);
        if (!size) {
            if (fill != PD_NONE)
                span(d, y, o, xa + xb - o, ink(fill));
        } else if (!has_in) {
            span(d, y, o, xa + xb - o, argb);
        } else {
            span(d, y, o, i - 1, argb);
            span(d, y, xa + xb - i + 1, xa + xb - o, argb);
            if (fill != PD_NONE)
                span(d, y, i, xa + xb - i, ink(fill));
        }
    }
    touch(d, xa, ya, xb + 1, yb + 1);
}

unsigned char *pd_oval_mask(int w, int h)
{
    unsigned char *m = w > 0 && h > 0 ? calloc((size_t)w * (size_t)h, 1) : NULL;
    int y, first;
    for (y = 0; m && y < h; y++)
        if (oval_row(y, 0, 0, w - 1, h - 1, &first))
            memset(m + (size_t)y * w + first, 1, (size_t)(w - 2 * first));
    return m;
}

static unsigned isqrt(unsigned long long v);

void pd_gradient(struct pd_doc *d, int xa, int ya, int xb, int yb, unsigned c1, unsigned c2, int radial)
{
    int x0 = d->cw ? d->cx : 0, y0 = d->cw ? d->cy : 0, x1 = d->cw ? d->cx + d->cw : d->w, y1 = d->cw ? d->cy + d->ch : d->h;
    long long dx = xb - xa, dy = yb - ya, len2 = dx * dx + dy * dy;
    unsigned *px = d->layer[d->cur].px;
    int x, y, k;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            long long t, ex = x - xa, ey = y - ya;
            unsigned c = 0;
            if (!in_sel(d, x, y))
                continue;
            if (!len2)
                t = 0;
            else if (radial)                    /* (the distance over the line's length, in 4096ths) */
                t = isqrt((unsigned long long)((ex * ex + ey * ey) << 24) / (unsigned long long)len2);
            else                                /* (how far along the line its foot is, in 4096ths) */
                t = (ex * dx + ey * dy) * 4096 / len2;
            t = t < 0 ? 0 : t > 4096 ? 4096 : t;
            for (k = 0; k < 24; k += 8)
                c |= (unsigned)(((c1 >> k & 255) * (4096 - t) + (c2 >> k & 255) * t + 2048) >> 12) << k;
            px[(size_t)y * d->w + x] = 0xFF000000u | c;
        }
    touch(d, x0, y0, x1, y1);
}

static int near(unsigned a, unsigned b, int tolerance)
{
    int k;
    if (a == b)
        return 1;
    if (!tolerance)
        return 0;
    for (k = 0; k < 32; k += 8) {
        int da = (int)(a >> k & 255) - (int)(b >> k & 255);
        if (da > tolerance || -da > tolerance)
            return 0;
    }
    return 1;
}

/* The pixels of the current layer within `tolerance` of (x, y)'s colour and inside the selection: those that touch
   it, by a flood by rows (a stack of rows' pieces to look above and below), or all of them (global): marked 1 in
   map (w by h, 0 to begin), how many, and their rectangle in box (the first and last x, y). */
static long region(const struct pd_doc *d, int x, int y, int tolerance, int global, unsigned char *map, int *box)
{
    struct piece {
        int y, x0, x1, dy;
    } *st = NULL, *ns;
    size_t n = 0, room = 0;
    const unsigned *px = d->layer[d->cur].px;
    unsigned seed;
    long done = 0;
    int w = d->w, h = d->h, lx = x, hx = x, ly = y, hy = y;
    if (x < 0 || y < 0 || x >= w || y >= h || !in_sel(d, x, y))
        return 0;
    seed = px[(size_t)y * w + x];
    if (global) {
        int i, j;
        lx = w, ly = h, hx = hy = -1;
        for (j = 0; j < h; j++)
            for (i = 0; i < w; i++)
                if (near(px[(size_t)j * w + i], seed, tolerance) && in_sel(d, i, j)) {
                    map[(size_t)j * w + i] = 1;
                    done++;
                    lx = i < lx ? i : lx, hx = i > hx ? i : hx, ly = j < ly ? j : ly, hy = j;
                }
        box[0] = lx, box[1] = ly, box[2] = hx, box[3] = hy;
        return done;
    }
#define OPEN(xx, yy) (!map[(size_t)(yy) * w + (xx)] && near(px[(size_t)(yy) * w + (xx)], seed, tolerance) && in_sel(d, xx, yy))
#define PUSH(yy, a, b, dd)                                                              \
    do {                                                                                \
        if (n == room) {                                                                \
            if (!(ns = realloc(st, (room = room * 2 + 256) * sizeof *st)))              \
                goto out;                                                               \
            st = ns;                                                                    \
        }                                                                               \
        st[n].y = (yy), st[n].x0 = (a), st[n].x1 = (b), st[n].dy = (dd), n++;           \
    } while (0)
    PUSH(y, x, x, 1);
    PUSH(y - 1, x, x, -1);
    while (n) {
        struct piece p = st[--n];
        int cx = p.x0, a;
        if (p.y < 0 || p.y >= h)
            continue;
        while (cx <= p.x1) {
            int b;
            while (cx <= p.x1 && !OPEN(cx, p.y))
                cx++;
            if (cx > p.x1)
                break;
            for (a = cx; a > 0 && OPEN(a - 1, p.y); a--)
                ;
            for (b = cx; b + 1 < w && OPEN(b + 1, p.y); b++)
                ;
            memset(map + (size_t)p.y * w + a, 1, (size_t)(b - a + 1));
            done += b - a + 1;
            if (a < lx)
                lx = a;
            if (b > hx)
                hx = b;
            if (p.y < ly)
                ly = p.y;
            if (p.y > hy)
                hy = p.y;
            PUSH(p.y + p.dy, a, b, p.dy);       /* on the way it was going, the whole piece */
            if (a < p.x0)
                PUSH(p.y - p.dy, a, p.x0 - 1, -p.dy);   /* and back, what sticks out past where it came from */
            if (b > p.x1)
                PUSH(p.y - p.dy, p.x1 + 1, b, -p.dy);
            cx = b + 1;
        }
    }
out:
#undef OPEN
#undef PUSH
    free(st);
    box[0] = lx, box[1] = ly, box[2] = hx, box[3] = hy;
    return done;
}

long pd_fill(struct pd_doc *d, int x, int y, unsigned colour, int tolerance)
{
    return pd_fill_ex(d, x, y, colour, tolerance, 0);
}

long pd_fill_ex(struct pd_doc *d, int x, int y, unsigned colour, int tolerance, int global)
{
    unsigned char *map = calloc((size_t)d->w * (size_t)d->h, 1);
    unsigned *px = d->layer[d->cur].px, argb = ink(colour);
    int box[4], i, j;
    long done;
    if (!map)
        return 0;
    if ((done = region(d, x, y, tolerance, global, map, box)) > 0) {
        for (j = box[1]; j <= box[3]; j++)
            for (i = box[0]; i <= box[2]; i++)
                if (map[(size_t)j * d->w + i])
                    px[(size_t)j * d->w + i] = argb;
        touch(d, box[0], box[1], box[2] + 1, box[3] + 1);
    }
    free(map);
    return done;
}

unsigned char *pd_wand(const struct pd_doc *d, int x, int y, int tolerance, int global, int *rx, int *ry, int *rw, int *rh)
{
    unsigned char *map = calloc((size_t)d->w * (size_t)d->h, 1), *m = NULL;
    int box[4], j, w, h;
    if (!map)
        return NULL;
    if (region(d, x, y, tolerance, global, map, box) > 0) {
        w = box[2] - box[0] + 1, h = box[3] - box[1] + 1;
        if ((m = malloc((size_t)w * (size_t)h)) != NULL) {
            for (j = 0; j < h; j++)
                memcpy(m + (size_t)j * w, map + (size_t)(box[1] + j) * d->w + box[0], (size_t)w);
            *rx = box[0], *ry = box[1], *rw = w, *rh = h;
        }
    }
    free(map);
    return m;
}

void pd_mask_clear(struct pd_doc *d, int x, int y, int w, int h, const unsigned char *mask)
{
    int k, r, c;
    for (k = 0; mask && k < d->n; k++)
        for (r = 0; r < h; r++)
            for (c = 0; c < w; c++)
                if (!mask[(size_t)r * w + c] && x + c >= 0 && y + r >= 0 && x + c < d->w && y + r < d->h)
                    d->layer[k].px[(size_t)(y + r) * d->w + x + c] = 0;
    all_again(d);
}

/* ---- the whole picture turned */

int pd_turn_back(int how) { return how == PD_RIGHT ? PD_LEFT : how == PD_LEFT ? PD_RIGHT : how; }

int pd_turn(struct pd_doc *d, int how)
{
    int quarter = how == PD_RIGHT || how == PD_LEFT, w = d->w, h = d->h, nw = quarter ? h : w, nh = quarter ? w : h;
    unsigned *n[PD_LAYERS], *flat;
    int i, x, y;
    if (how < PD_RIGHT || how > PD_OVER)
        return -1;
    for (i = 0; i < d->n; i++)
        if (!(n[i] = malloc((size_t)nw * (size_t)nh * sizeof **n))) {
            while (i--)
                free(n[i]);
            return -1;
        }
    if (!(flat = malloc((size_t)nw * (size_t)nh * sizeof *flat))) {
        for (i = 0; i < d->n; i++)
            free(n[i]);
        return -1;
    }
    for (i = 0; i < d->n; i++) {
        const unsigned *from = d->layer[i].px;
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                unsigned c = from[(size_t)y * w + x];
                switch (how) {
                case PD_RIGHT: n[i][(size_t)x * nw + (h - 1 - y)] = c; break;
                case PD_LEFT: n[i][(size_t)(w - 1 - x) * nw + y] = c; break;
                case PD_ACROSS: n[i][(size_t)y * nw + (w - 1 - x)] = c; break;
                default: n[i][(size_t)(h - 1 - y) * nw + x] = c; break;
                }
            }
        free(d->layer[i].px);
        d->layer[i].px = n[i];
    }
    free(d->flat);
    d->flat = flat;
    d->w = nw, d->h = nh;
    pd_flatten(d, 0, 0, nw, nh);
    pd_clean(d);
    return 0;
}

/* ---- adjustments */

static unsigned clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : (unsigned)v; }

/* Fixed-point powers, the same on every machine (no floating point: the host's goldens and GLOS's pictures are
   one): log2 of a whole number and 2 to a power, both in 65536ths. */
static long long log2_q16(unsigned n)           /* (n at least 1) */
{
    unsigned long long m;
    long long r;
    int ip = 0, b;
    while ((n >> ip) > 1)
        ip++;
    m = ((unsigned long long)n << 30) >> ip;    /* n over 2^ip: 1 to 2, in 2^30ths */
    r = (long long)ip << 16;
    for (b = 15; b >= 0; b--) {                 /* each squaring gives a bit more of it */
        m = (m * m) >> 30;
        if (m >= 2ull << 30) {
            m >>= 1;
            r |= 1ll << b;
        }
    }
    return r;
}

static unsigned exp2_q16(long long e)           /* 2^e (e in 65536ths, at most 0): in 65536ths */
{
    static const unsigned long long root[16] = {        /* 2^(2^-1) ... 2^(2^-16), in 2^30ths */
        1518500250ull, 1276901417ull, 1170923762ull, 1121280436ull, 1097253708ull, 1085434106ull, 1079572136ull,
        1076653033ull, 1075196443ull, 1074468888ull, 1074105294ull, 1073923544ull, 1073832680ull, 1073787251ull,
        1073764537ull, 1073753181ull };
    unsigned long long m = 1ull << 30;
    long long whole = e >> 16;                  /* (e = whole + f, f from 0 to 1) */
    unsigned f = (unsigned)(e & 0xFFFF);
    int b;
    for (b = 0; b < 16; b++)
        if (f & (0x8000u >> b))
            m = (m * root[b]) >> 30;
    if (whole <= -32)
        return 0;
    return (unsigned)((m >> 14) >> -whole);
}

/* RGB to hue (0 to 1535: a sixth of the circle is 256), saturation (0 to 255) and lightness (twice it: 0 to 510,
   so that nothing is lost to halving), and back. */
static void to_hsl(int r, int g, int b, int *h, int *s, int *l2)
{
    int mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b), d = mx - mn;
    *l2 = mx + mn;
    if (!d) {
        *h = *s = 0;
        return;
    }
    *s = *l2 < 255 ? (d * 255 + *l2 / 2) / *l2 : (d * 255 + (510 - *l2) / 2) / (510 - *l2);
    if (*s > 255)
        *s = 255;
    if (mx == r)
        *h = (g - b) * 256 / d;
    else if (mx == g)
        *h = 512 + (b - r) * 256 / d;
    else
        *h = 1024 + (r - g) * 256 / d;
    if (*h < 0)
        *h += 1536;
}

static int hue_part(int p, int q, int t)
{
    t = (t % 1536 + 1536) % 1536;
    if (t < 256)
        return p + ((q - p) * t + 128) / 256;
    if (t < 768)
        return q;
    if (t < 1024)
        return p + ((q - p) * (1024 - t) + 128) / 256;
    return p;
}

static void from_hsl(int h, int s, int l2, int *r, int *g, int *b)
{
    int q, p;
    if (!s) {
        *r = *g = *b = (l2 + 1) / 2;
        return;
    }
    q = l2 < 255 ? (l2 * (255 + s) + 255) / 510 : (l2 * 255 + 2 * s * 255 - l2 * s + 255) / 510;
    p = l2 - q;
    *r = hue_part(p, q, h + 512), *g = hue_part(p, q, h), *b = hue_part(p, q, h - 512);
}

void pd_adjust(struct pd_doc *d, int kind, int a, int b, int x, int y, int w, int h)
{
    int v[3];
    v[0] = a, v[1] = b, v[2] = 0;
    pd_adjust_ex(d, kind, v, x, y, w, h);
}

void pd_adjust_ex(struct pd_doc *d, int kind, const int *v, int x, int y, int w, int h)
{
    unsigned char map[3][256];                  /* (auto level, levels, posterize: each channel's values' new ones) */
    int r, c, i, k, a = v[0], b = v[1];
    if (x < 0)
        w += x, x = 0;
    if (y < 0)
        h += y, y = 0;
    if (x + w > d->w)
        w = d->w - x;
    if (y + h > d->h)
        h = d->h - y;
    if (w <= 0 || h <= 0)
        return;
    if (kind == PD_AUTOLEVEL) {                 /* each channel's darkest and lightest, a stray few left out */
        unsigned long count[3][256], n = 0, stray, sum;
        memset(count, 0, sizeof count);
        for (r = 0; r < h; r++) {
            const unsigned *p = d->layer[d->cur].px + (size_t)(y + r) * d->w + x;
            for (c = 0; c < w; c++, p++)
                if (*p >> 24 && in_sel(d, x + c, y + r)) {
                    count[0][*p >> 16 & 255]++, count[1][*p >> 8 & 255]++, count[2][*p & 255]++;
                    n++;
                }
        }
        stray = n / 200;
        for (k = 0; k < 3; k++) {
            int lo = 0, hi = 255;
            for (sum = 0; lo < 255 && sum + count[k][lo] <= stray; lo++)
                sum += count[k][lo];
            for (sum = 0; hi > 0 && sum + count[k][hi] <= stray; hi--)
                sum += count[k][hi];
            for (i = 0; i < 256; i++)
                map[k][i] = (unsigned char)(hi <= lo ? i : i <= lo ? 0 : i >= hi ? 255 : ((i - lo) * 255 * 2 + (hi - lo)) / (2 * (hi - lo)));
        }
    } else if (kind == PD_LEVELS) {             /* (v - black) / (white - black), to the power 1 / gamma */
        int lo = a < 0 ? 0 : a > 254 ? 254 : a, hi = b <= lo ? lo + 1 : b > 255 ? 255 : b;
        int gamma = v[2] < 10 ? 10 : v[2] > 999 ? 999 : v[2];
        for (i = 0; i < 256; i++) {
            int t = i <= lo ? 0 : i >= hi ? hi - lo : i - lo;
            map[0][i] = (unsigned char)(t == 0 ? 0 : t == hi - lo ? 255
                                        : (exp2_q16((log2_q16((unsigned)t) - log2_q16((unsigned)(hi - lo))) * 100 / gamma) * 255 + 32768) >> 16);
        }
        memcpy(map[1], map[0], 256), memcpy(map[2], map[0], 256);
    } else if (kind == PD_POSTERIZE) {          /* so many levels, evenly from black to the full colour */
        int n = a < 2 ? 2 : a > 64 ? 64 : a;
        for (i = 0; i < 256; i++)
            map[0][i] = (unsigned char)(((i * (n - 1) + 127) / 255 * 255 * 2 + (n - 1)) / (2 * (n - 1)));
        memcpy(map[1], map[0], 256), memcpy(map[2], map[0], 256);
    }
    for (r = 0; r < h; r++) {
        unsigned *p = d->layer[d->cur].px + (size_t)(y + r) * d->w + x;
        for (c = 0; c < w; c++, p++) {
            int R = (int)(*p >> 16 & 255), G = (int)(*p >> 8 & 255), B = (int)(*p & 255), grey;
            if (!(*p >> 24) || !in_sel(d, x + c, y + r))
                continue;
            switch (kind) {
            case PD_INVERT:
                R = 255 - R, G = 255 - G, B = 255 - B;
                break;
            case PD_GREY:
                R = G = B = (77 * R + 150 * G + 29 * B + 128) >> 8;
                break;
            case PD_SEPIA:
                grey = R;
                R = (393 * R + 769 * G + 189 * B + 500) / 1000;
                G = (349 * grey + 686 * G + 168 * B + 500) / 1000;
                B = (272 * grey + 534 * (int)(*p >> 8 & 255) + 131 * B + 500) / 1000;
                break;
            case PD_AUTOLEVEL:
            case PD_LEVELS:
            case PD_POSTERIZE:
                R = map[0][R], G = map[1][G], B = map[2][B];
                break;
            case PD_HUESAT: {                   /* the hue turned, the saturation scaled; then lighter or darker */
                int hh, ss, ll, light = v[2] < -100 ? -100 : v[2] > 100 ? 100 : v[2];
                if (a % 360 || b != 100) {
                    to_hsl(R, G, B, &hh, &ss, &ll);
                    ss = ss * (b < 0 ? 0 : b) / 100;
                    from_hsl(hh + (a % 360) * 1536 / 360, ss > 255 ? 255 : ss, ll, &R, &G, &B);
                }
                if (light > 0)
                    R += (255 - R) * light / 100, G += (255 - G) * light / 100, B += (255 - B) * light / 100;
                else if (light < 0)
                    R = R * (100 + light) / 100, G = G * (100 + light) / 100, B = B * (100 + light) / 100;
                break;
            }
            default:                            /* brightness, then contrast about the middle grey */
                R = (R + a * 255 / 100 - 128) * (100 + b) / 100 + 128;
                G = (G + a * 255 / 100 - 128) * (100 + b) / 100 + 128;
                B = (B + a * 255 / 100 - 128) * (100 + b) / 100 + 128;
                break;
            }
            *p = (*p & 0xFF000000u) | clamp8(R) << 16 | clamp8(G) << 8 | clamp8(B);
        }
    }
    touch(d, x, y, x + w, y + h);
}

/* ---- DOS-era pictures: palettes, the picture reduced to one */

int pd_flatten_all(struct pd_doc *d, unsigned paper)
{
    unsigned *one = malloc((size_t)d->w * (size_t)d->h * sizeof *one);
    size_t i, all = (size_t)d->w * (size_t)d->h;
    int k;
    if (!one)
        return -1;
    compose(d, one, 0, 0, d->w, d->h, paper == PD_NONE ? 2 : 1, paper);
    for (i = 0; paper != PD_NONE && i < all; i++)
        one[i] |= 0xFF000000u;
    for (k = 0; k < d->n; k++)
        free(d->layer[k].px);
    memset(&d->layer[1], 0, sizeof d->layer[0] * (PD_LAYERS - 1));
    d->layer[0].px = one;
    d->layer[0].visible = 1, d->layer[0].opacity = 255, d->layer[0].mode = PD_NORMAL;
    if (d->n > 1)
        strcpy(d->layer[0].name, "Background");
    d->n = 1, d->cur = 0;
    all_again(d);
    return 0;
}

int pd_palette_vga(unsigned *pal, int n)
{
    static const unsigned ega[16] = { 0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
                                      0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF };
    static const unsigned char grey[16] = { 0, 5, 8, 11, 14, 17, 20, 24, 28, 32, 36, 40, 45, 50, 56, 63 };
    static const unsigned char lv[9][5] = {     /* (the rings' levels, six bits: as the BIOS has them) */
        { 0, 16, 31, 47, 63 }, { 31, 39, 47, 55, 63 }, { 45, 49, 54, 58, 63 },
        { 0, 7, 14, 21, 28 }, { 14, 17, 21, 24, 28 }, { 20, 22, 24, 26, 28 },
        { 0, 4, 8, 12, 16 }, { 8, 10, 12, 14, 16 }, { 11, 12, 13, 15, 16 } };
    static const unsigned char hue[24][3] = {   /* (blue to magenta, red, yellow, green, cyan: steps of a ring) */
        { 0, 0, 4 }, { 1, 0, 4 }, { 2, 0, 4 }, { 3, 0, 4 }, { 4, 0, 4 }, { 4, 0, 3 }, { 4, 0, 2 }, { 4, 0, 1 },
        { 4, 0, 0 }, { 4, 1, 0 }, { 4, 2, 0 }, { 4, 3, 0 }, { 4, 4, 0 }, { 3, 4, 0 }, { 2, 4, 0 }, { 1, 4, 0 },
        { 0, 4, 0 }, { 0, 4, 1 }, { 0, 4, 2 }, { 0, 4, 3 }, { 0, 4, 4 }, { 0, 3, 4 }, { 0, 2, 4 }, { 0, 1, 4 } };
    int i, r, h, c;
#define SIX(v) ((unsigned)(v) << 2 | (unsigned)(v) >> 4)        /* (six bits to eight, as the DAC shows them) */
    for (i = 0; i < 16; i++)
        pal[i] = ega[i];
    if (n <= 16)
        return 16;
    for (i = 0; i < 16; i++)
        pal[16 + i] = SIX(grey[i]) * 0x010101u;
    for (r = 0; r < 9; r++)
        for (h = 0; h < 24; h++) {
            unsigned rgb = 0;
            for (c = 0; c < 3; c++)
                rgb |= SIX(lv[r][hue[h][c]]) << (16 - 8 * c);
            pal[32 + r * 24 + h] = rgb;
        }
#undef SIX
    for (i = 248; i < 256; i++)
        pal[i] = 0;
    return 256;
}

/* Median cut. A colour is counted in its box of five bits a channel, with its exact channels added up there (so
   that a picture of few colours keeps them exactly); the boxes in use are split. */
struct bin {
    unsigned long n, r, g, b;
    unsigned short key;                 /* 5:5:5 */
};

static int bin_axis;
static int bin_cmp(const void *a, const void *b)
{
    const struct bin *x = a, *y = b;
    int sh = 10 - 5 * bin_axis, ka = x->key >> sh & 31, kb = y->key >> sh & 31;
    return ka != kb ? ka - kb : (int)x->key - (int)y->key;
}

int pd_palette_optimal(const struct pd_doc *d, int n, unsigned *pal)
{
    struct bin *all = calloc(32768, sizeof *all), *used;
    struct box {
        int from, to;                   /* bins [from, to) */
    } box[256];
    const unsigned *px = d->layer[d->cur].px;
    size_t i, count = (size_t)d->w * (size_t)d->h;
    int nb = 0, nbox = 1, k;
    if (!all)
        return 0;
    n = n < 1 ? 1 : n > 256 ? 256 : n;
    for (i = 0; i < count; i++) {
        unsigned p = px[i], key;
        if (!(p >> 24))
            continue;
        key = (p >> 19 & 31) << 10 | (p >> 11 & 31) << 5 | (p >> 3 & 31);
        all[key].n++, all[key].r += p >> 16 & 255, all[key].g += p >> 8 & 255, all[key].b += p & 255;
        all[key].key = (unsigned short)key;
    }
    used = all;                                 /* (the bins in use, packed to the front) */
    for (k = 0; k < 32768; k++)
        if (all[k].n)
            used[nb++] = all[k];
    if (!nb) {
        free(all);
        pal[0] = 0;
        return 1;
    }
    box[0].from = 0, box[0].to = nb;
    while (nbox < n) {                          /* the box widest along a channel (and holding more than a bin) split */
        int best = -1, bw = -1, axis = 0, b;
        for (b = 0; b < nbox; b++) {
            int lo[3] = { 31, 31, 31 }, hi[3] = { 0, 0, 0 }, a, j;
            if (box[b].to - box[b].from < 2)
                continue;
            for (j = box[b].from; j < box[b].to; j++)
                for (a = 0; a < 3; a++) {
                    int v = used[j].key >> (10 - 5 * a) & 31;
                    lo[a] = v < lo[a] ? v : lo[a], hi[a] = v > hi[a] ? v : hi[a];
                }
            for (a = 0; a < 3; a++)
                if (hi[a] - lo[a] > bw)
                    bw = hi[a] - lo[a], best = b, axis = a;
        }
        if (best < 0)
            break;
        {                                       /* at the median of its pixels along that channel */
            unsigned long total = 0, half = 0;
            int j, at;
            bin_axis = axis;
            qsort(used + box[best].from, (size_t)(box[best].to - box[best].from), sizeof *used, bin_cmp);
            for (j = box[best].from; j < box[best].to; j++)
                total += used[j].n;
            for (at = box[best].from; at < box[best].to - 2 && (half += used[at].n) < (total + 1) / 2; at++)
                ;
            at++;                               /* (the first bin of the second half; each half has one at least) */
            box[nbox].from = at, box[nbox].to = box[best].to;
            box[best].to = at;
            nbox++;
        }
    }
    for (k = 0; k < nbox; k++) {
        unsigned long t = 0, r = 0, g = 0, b = 0;
        int j;
        for (j = box[k].from; j < box[k].to; j++)
            t += used[j].n, r += used[j].r, g += used[j].g, b += used[j].b;
        pal[k] = (unsigned)((r + t / 2) / t) << 16 | (unsigned)((g + t / 2) / t) << 8 | (unsigned)((b + t / 2) / t);
    }
    free(all);
    return nbox;
}

int pd_palette_read(const unsigned char *data, unsigned long len, unsigned *pal)
{
    unsigned long i;
    int n = 0;
    if (len >= 8 && !memcmp(data, "JASC-PAL", 8)) {     /* text: JASC-PAL, 0100, the count, then a line "r g b" each */
        int line = 0, want = 256;
        for (i = 0; i < len && n < want; line++) {
            int v[3], got = 0;
            for (; got < 3 && line >= 2; got++) {               /* (up to three numbers on the line) */
                while (i < len && (data[i] == ' ' || data[i] == '\t'))
                    i++;
                if (i >= len || data[i] < '0' || data[i] > '9')
                    break;
                for (v[got] = 0; i < len && data[i] >= '0' && data[i] <= '9'; i++)
                    v[got] = v[got] * 10 + (data[i] - '0');
            }
            if (line == 2 && got >= 1)
                want = v[0] < 1 ? 0 : v[0] > 256 ? 256 : v[0];
            else if (line > 2 && got == 3)
                pal[n++] = clamp8(v[0]) << 16 | clamp8(v[1]) << 8 | clamp8(v[2]);
            while (i < len && data[i] != '\n')
                i++;
            i++;
        }
        return n;
    }
    if (len >= 24 && !memcmp(data, "RIFF", 4) && !memcmp(data + 8, "PAL data", 8)) {    /* RIFF: version, count,
                                                                                          then r g b flags */
        unsigned count = data[22] | (unsigned)data[23] << 8;
        for (i = 0; i < count && n < 256 && 24 + i * 4 + 3 <= len; i++)
            pal[n++] = (unsigned)data[24 + i * 4] << 16 | (unsigned)data[25 + i * 4] << 8 | data[26 + i * 4];
        return n;
    }
    if (len >= 128 + 769 && data[0] == 0x0A && data[3] == 8 && data[65] == 1 && data[len - 769] == 0x0C) {
        for (i = 0; i < 256; i++)               /* an 8-bit PCX: its 256 colours at its end */
            pal[i] = (unsigned)data[len - 768 + i * 3] << 16 | (unsigned)data[len - 767 + i * 3] << 8 | data[len - 766 + i * 3];
        return 256;
    }
    return 0;
}

/* The nearest of a palette's colours (by the squares of the channels' differences; the first of those as near),
   remembered by the colour in a small table: pictures have runs of a colour, and few colours. */
struct nearest {
    const unsigned *pal;
    int n;
    unsigned key[4096];
    unsigned char idx[4096];
};

static int nearest_of(struct nearest *t, unsigned rgb)
{
    unsigned h = (rgb * 2654435761u) >> 20;
    int i, best = 0;
    long bd = -1;
    if (t->key[h] == rgb)
        return t->idx[h];
    for (i = 0; i < t->n; i++) {
        long dr = (long)(rgb >> 16 & 255) - (long)(t->pal[i] >> 16 & 255), dg = (long)(rgb >> 8 & 255) - (long)(t->pal[i] >> 8 & 255);
        long db = (long)(rgb & 255) - (long)(t->pal[i] & 255), dist = dr * dr + dg * dg + db * db;
        if (bd < 0 || dist < bd)
            bd = dist, best = i;
    }
    t->key[h] = rgb, t->idx[h] = (unsigned char)best;
    return best;
}

int pd_reduce(struct pd_doc *d, const unsigned *pal, int n, int dither)
{
    struct nearest *t = malloc(sizeof *t);
    int *err = dither ? calloc((size_t)(d->w + 2) * 6, sizeof *err) : NULL, x, y, k;
    unsigned *px = d->layer[d->cur].px;
    if (!t || (dither && !err) || n < 1 || n > 256) {
        free(t), free(err);
        return -1;
    }
    t->pal = pal, t->n = n;
    memset(t->key, 0xFF, sizeof t->key);        /* (no colour is FFFFFFFFh: empty) */
    for (y = 0; y < d->h; y++) {
        int *cur = err ? err + (size_t)(y & 1) * (d->w + 2) * 3 : NULL, *nxt = err ? err + (size_t)(~y & 1) * (d->w + 2) * 3 : NULL;
        if (nxt)
            memset(nxt, 0, (size_t)(d->w + 2) * 3 * sizeof *nxt);
        for (x = 0; x < d->w; x++) {
            unsigned *p = px + (size_t)y * d->w + x, want = *p & 0xFFFFFFu, got;
            int e[3];
            if (!(*p >> 24))
                continue;
            if (cur) {                          /* (the errors kept in sixteenths) */
                want = 0;
                for (k = 0; k < 3; k++)
                    want |= clamp8((int)(*p >> (16 - 8 * k) & 255) + ((cur[(x + 1) * 3 + k] + 8) >> 4)) << (16 - 8 * k);
            }
            got = pal[nearest_of(t, want)];
            *p = (*p & 0xFF000000u) | got;
            if (!cur)
                continue;
            for (k = 0; k < 3; k++) {
                e[k] = (int)(want >> (16 - 8 * k) & 255) - (int)(got >> (16 - 8 * k) & 255);
                cur[(x + 2) * 3 + k] += e[k] * 7;
                nxt[x * 3 + k] += e[k] * 3;
                nxt[(x + 1) * 3 + k] += e[k] * 5;
                nxt[(x + 2) * 3 + k] += e[k];
            }
        }
    }
    free(t), free(err);
    memcpy(d->pal, pal, (size_t)n * sizeof *pal);
    d->npal = n;
    all_again(d);
    return 0;
}

unsigned char *pd_indices(const struct pd_doc *d, unsigned paper)
{
    struct nearest *t;
    unsigned *shown;
    unsigned char *out;
    size_t i, all = (size_t)d->w * (size_t)d->h;
    if (!d->npal || !(t = malloc(sizeof *t)))
        return NULL;
    shown = malloc(all * sizeof *shown), out = malloc(all);
    if (!shown || !out) {
        free(t), free(shown), free(out);
        return NULL;
    }
    compose(d, shown, 0, 0, d->w, d->h, 1, paper);
    t->pal = d->pal, t->n = d->npal;
    memset(t->key, 0xFF, sizeof t->key);
    for (i = 0; i < all; i++) {
        int k = nearest_of(t, shown[i] & 0xFFFFFFu);
        if (d->pal[k] != (shown[i] & 0xFFFFFFu)) {      /* (not one of the palette's: no 8-bit picture of it) */
            free(out);
            out = NULL;
            break;
        }
        out[i] = (unsigned char)k;
    }
    free(t), free(shown);
    return out;
}

void pd_curve(const int *xs, const int *ys, int n, unsigned char *map)
{
    long long m[16];                            /* each point's slope, in 65536ths */
    int i, x, seg = 0;
    if (n < 2) {
        for (x = 0; x < 256; x++)
            map[x] = (unsigned char)x;
        return;
    }
    n = n > 16 ? 16 : n;
    for (i = 0; i < n; i++) {
        int a = i ? i - 1 : 0, b = i < n - 1 ? i + 1 : n - 1;
        m[i] = xs[b] > xs[a] ? (long long)(ys[b] - ys[a]) * 65536 / (xs[b] - xs[a]) : 0;
    }
    for (x = 0; x < 256; x++) {
        long long t, t2, t3, h01, h10, h11, y;
        int h;
        if (x <= xs[0] || x >= xs[n - 1]) {     /* (before the first point, after the last: as they are) */
            map[x] = (unsigned char)clamp8(x <= xs[0] ? ys[0] : ys[n - 1]);
            continue;
        }
        while (seg < n - 2 && x >= xs[seg + 1])
            seg++;
        h = xs[seg + 1] - xs[seg];
        t = (long long)(x - xs[seg]) * 65536 / h, t2 = t * t >> 16, t3 = t2 * t >> 16;
        h01 = 3 * t2 - 2 * t3, h10 = t3 - 2 * t2 + t, h11 = t3 - t2;   /* (Hermite's: h00 is 1 - h01) */
        y = (65536 - h01) * ((long long)ys[seg] << 16) + h01 * ((long long)ys[seg + 1] << 16)
          + h10 * (h * m[seg]) + h11 * (h * m[seg + 1]);
        map[x] = (unsigned char)clamp8((int)((y + (1ll << 31)) >> 32));
    }
}

void pd_adjust_map(struct pd_doc *d, const unsigned char *map, int x, int y, int w, int h)
{
    int r, c;
    if (!clip_rect(d, &x, &y, &w, &h))
        return;
    for (r = y; r < y + h; r++)
        for (c = x; c < x + w; c++) {
            unsigned *p = d->layer[d->cur].px + (size_t)r * d->w + c;
            if (*p >> 24 && in_sel(d, c, r))
                *p = (*p & 0xFF000000u) | (unsigned)map[*p >> 16 & 255] << 16 | (unsigned)map[*p >> 8 & 255] << 8
                     | map[*p & 255];
        }
    touch(d, x, y, x + w, y + h);
}

/* ---- the whole picture another size */

/* The layers' new pixels put in place of the old (taken over), the picture nw by nh. */
/* ---- effects: the current layer's pixels in a rectangle made from their neighbours. Each is worked out from
   a copy of the rectangle as it was, so that no pixel is made from one already changed. What is clear stays
   clear, and a clear neighbour, or one outside the rectangle's layer, counts as the pixel itself (edges are not
   darkened by what is not there). */

static int clip_rect(const struct pd_doc *d, int *x, int *y, int *w, int *h);

/* A neighbour (nx, ny) of a pixel, in the copy of the layer: its colour, or the pixel's own where there is
   none. */
static unsigned near_px(const struct pd_doc *d, const unsigned *src, int nx, int ny, unsigned own)
{
    unsigned p;
    if (nx < 0 || ny < 0 || nx >= d->w || ny >= d->h)
        return own;
    p = src[(size_t)ny * d->w + nx];
    return p >> 24 ? p : own;
}

/* ---- the further effects (phase F): fixed-point turns and roots, the same on every machine */

static const short sine[257] = {        /* a quarter of the sine, in 16384ths, at 1024ths of a turn */
    0, 101, 201, 302, 402, 503, 603, 704, 804, 904, 1005, 1105, 1205, 1306, 1406, 1506, 1606, 1706, 1806, 1906,
    2006, 2105, 2205, 2305, 2404, 2503, 2603, 2702, 2801, 2900, 2999, 3098, 3196, 3295, 3393, 3492, 3590, 3688,
    3786, 3883, 3981, 4078, 4176, 4273, 4370, 4467, 4563, 4660, 4756, 4852, 4948, 5044, 5139, 5235, 5330, 5425,
    5520, 5614, 5708, 5803, 5897, 5990, 6084, 6177, 6270, 6363, 6455, 6547, 6639, 6731, 6823, 6914, 7005, 7096,
    7186, 7276, 7366, 7456, 7545, 7635, 7723, 7812, 7900, 7988, 8076, 8163, 8250, 8337, 8423, 8509, 8595, 8680,
    8765, 8850, 8935, 9019, 9102, 9186, 9269, 9352, 9434, 9516, 9598, 9679, 9760, 9841, 9921, 10001, 10080, 10159,
    10238, 10316, 10394, 10471, 10549, 10625, 10702, 10778, 10853, 10928, 11003, 11077, 11151, 11224, 11297, 11370,
    11442, 11514, 11585, 11656, 11727, 11797, 11866, 11935, 12004, 12072, 12140, 12207, 12274, 12340, 12406, 12472,
    12537, 12601, 12665, 12729, 12792, 12854, 12916, 12978, 13039, 13100, 13160, 13219, 13279, 13337, 13395, 13453,
    13510, 13567, 13623, 13678, 13733, 13788, 13842, 13896, 13949, 14001, 14053, 14104, 14155, 14206, 14256, 14305,
    14354, 14402, 14449, 14497, 14543, 14589, 14635, 14680, 14724, 14768, 14811, 14854, 14896, 14937, 14978, 15019,
    15059, 15098, 15137, 15175, 15213, 15250, 15286, 15322, 15357, 15392, 15426, 15460, 15493, 15525, 15557, 15588,
    15619, 15649, 15679, 15707, 15736, 15763, 15791, 15817, 15843, 15868, 15893, 15917, 15941, 15964, 15986, 16008,
    16029, 16049, 16069, 16088, 16107, 16125, 16143, 16160, 16176, 16192, 16207, 16221, 16235, 16248, 16261, 16273,
    16284, 16295, 16305, 16315, 16324, 16332, 16340, 16347, 16353, 16359, 16364, 16369, 16373, 16376, 16379, 16381,
    16383, 16384, 16384 };

static int fsin(int t)                  /* t in 1024ths of a turn: the sine in 16384ths */
{
    t &= 1023;
    return t < 256 ? sine[t] : t < 512 ? sine[512 - t] : t < 768 ? -sine[t - 512] : -sine[1024 - t];
}

static int fcos(int t) { return fsin(t + 256); }

static int deg1024(int degrees) { return (int)(((long)degrees * 1024 + (degrees < 0 ? -180 : 180)) / 360); }

static unsigned isqrt(unsigned long long v)
{
    unsigned long long r = 0, bit = 1ull << 62;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (unsigned)r;
}

static unsigned grey_of(unsigned p) { return (77 * (p >> 16 & 255) + 150 * (p >> 8 & 255) + 29 * (p & 255) + 128) >> 8; }

/* The pixel at (sx, sy) of the copy, the nearest one in the picture if that is outside it. */
static unsigned at_edge(const struct pd_doc *d, const unsigned *src, int sx, int sy)
{
    sx = sx < 0 ? 0 : sx >= d->w ? d->w - 1 : sx;
    sy = sy < 0 ? 0 : sy >= d->h ? d->h - 1 : sy;
    return src[(size_t)sy * d->w + sx];
}

/* The box blur three times over (as near a gaussian as is wanted), on one channel's plane w by h; `ok` says which
   pixels count (clear ones do not, and keep their value). r: how far the three reach together (their half widths
   r/3, (r+1)/3 and (r+2)/3); each across, then down. line: room for max(w, h). */
static void boxes(unsigned char *plane, const unsigned char *ok, int w, int h, int r, unsigned char *line)
{
    int pass, dir, i, j;
    for (pass = 0; pass < 3; pass++) {
        int hw = (r + pass) / 3;
        if (!hw)
            continue;
        for (dir = 0; dir < 2; dir++) {
            int len = dir ? h : w, lines = dir ? w : h, step = dir ? w : 1, next = dir ? 1 : w;
            for (j = 0; j < lines; j++) {
                unsigned char *v = plane + (size_t)j * next;
                const unsigned char *o = ok + (size_t)j * next;
                long sum = 0;
                int cnt = 0;
                for (i = 0; i < hw && i < len; i++)
                    if (o[(size_t)i * step])
                        sum += v[(size_t)i * step], cnt++;
                for (i = 0; i < len; i++) {     /* the window from i - hw to i + hw, moved along */
                    int in = i + hw, out = i - hw - 1;
                    if (in < len && o[(size_t)in * step])
                        sum += v[(size_t)in * step], cnt++;
                    if (out >= 0 && o[(size_t)out * step])
                        sum -= v[(size_t)out * step], cnt--;
                    line[i] = cnt ? (unsigned char)((sum * 2 + cnt) / (2 * cnt)) : v[(size_t)i * step];
                }
                for (i = 0; i < len; i++)
                    if (o[(size_t)i * step])
                        v[(size_t)i * step] = line[i];
            }
        }
    }
}

/* Gaussian blur (each channel in turn) and pencil sketch (the grey, inverted, blurred and dodged): the rectangle
   and as far round it as the blur reaches. */
static int blurred(struct pd_doc *d, const unsigned *src, int sketch, int r, int x, int y, int w, int h)
{
    int ex0 = x - r < 0 ? 0 : x - r, ey0 = y - r < 0 ? 0 : y - r;
    int ex1 = x + w + r > d->w ? d->w : x + w + r, ey1 = y + h + r > d->h ? d->h : y + h + r;
    int ew = ex1 - ex0, eh = ey1 - ey0, i, j, k;
    unsigned *px = d->layer[d->cur].px;
    unsigned char *plane = malloc((size_t)ew * eh), *ok = malloc((size_t)ew * eh), *line = malloc(ew > eh ? ew : eh);
    if (!plane || !ok || !line) {
        free(plane), free(ok), free(line);
        return -1;
    }
    for (j = 0; j < eh; j++)
        for (i = 0; i < ew; i++)
            ok[(size_t)j * ew + i] = src[(size_t)(ey0 + j) * d->w + ex0 + i] >> 24 != 0;
    for (k = sketch ? 0 : 16; k >= 0; k -= 8) {
        for (j = 0; j < eh; j++)
            for (i = 0; i < ew; i++) {
                unsigned p = src[(size_t)(ey0 + j) * d->w + ex0 + i];
                plane[(size_t)j * ew + i] = (unsigned char)(sketch ? 255 - grey_of(p) : p >> k & 255);
            }
        boxes(plane, ok, ew, eh, r, line);
        for (j = y; j < y + h; j++)
            for (i = x; i < x + w; i++) {
                unsigned *p = px + (size_t)j * d->w + i, b = plane[(size_t)(j - ey0) * ew + i - ex0];
                if (!(src[(size_t)j * d->w + i] >> 24))
                    continue;
                if (sketch) {                   /* colour dodge of the grey by its blurred negative */
                    unsigned g = grey_of(src[(size_t)j * d->w + i]), o = b >= 255 ? 255 : g * 255 / (255 - b);
                    o = o > 255 ? 255 : o;
                    *p = (*p & 0xFF000000u) | o << 16 | o << 8 | o;
                } else {
                    *p = (*p & ~(255u << k)) | b << k;
                }
            }
    }
    free(plane), free(ok), free(line);
    return 0;
}

/* Median and reduce noise: each channel's values in the square round a pixel counted (a coarse count of sixteens
   and a fine one, kept as the square moves along the row), the one at the percentile found. */
static int ranked(struct pd_doc *d, const unsigned *src, int rad, int pct, int strength, int x, int y, int w, int h)
{
    unsigned short (*fine)[256] = malloc(3 * sizeof *fine), (*coarse)[16] = malloc(3 * sizeof *coarse);
    unsigned *px = d->layer[d->cur].px;
    int r, c;
    if (!fine || !coarse) {
        free(fine), free(coarse);
        return -1;
    }
    for (r = y; r < y + h; r++) {
        int n = 0, top = r - rad < 0 ? 0 : r - rad, bot = r + rad >= d->h ? d->h - 1 : r + rad;
        memset(fine, 0, 3 * sizeof *fine), memset(coarse, 0, 3 * sizeof *coarse);
        for (c = x; c < x + w; c++) {           /* the square from c - rad to c + rad: a column in, one out */
            int from = c == x ? c - rad : c + rad, to = c + rad, col, j, k, rank, out = 0;
            unsigned own;
            for (col = c == x ? 0 : -1; col <= to - from; col++) {
                int cc = col < 0 ? c - rad - 1 : from + col, sign = col < 0 ? -1 : 1;
                if (cc < 0 || cc >= d->w)
                    continue;
                for (j = top; j <= bot; j++) {
                    unsigned p = src[(size_t)j * d->w + cc];
                    if (!(p >> 24))
                        continue;
                    for (k = 0; k < 3; k++) {
                        unsigned vv = p >> (16 - 8 * k) & 255;
                        fine[k][vv] = (unsigned short)(fine[k][vv] + sign);
                        coarse[k][vv >> 4] = (unsigned short)(coarse[k][vv >> 4] + sign);
                    }
                    n += sign;
                }
            }
            own = src[(size_t)r * d->w + c];
            if (!(own >> 24) || n <= 0)
                continue;
            rank = (n - 1) * pct / 100;
            for (k = 0; k < 3; k++) {
                int b = 0, seen = 0, vv, o = (int)(own >> (16 - 8 * k) & 255);
                while (seen + coarse[k][b] <= rank)
                    seen += coarse[k][b++];
                for (vv = b * 16; seen + fine[k][vv] <= rank; vv++)
                    seen += fine[k][vv];
                vv = o + ((vv - o) * strength + (vv >= o ? 50 : -50)) / 100;
                out |= (int)clamp8(vv) << (16 - 8 * k);
            }
            px[(size_t)r * d->w + c] = (own & 0xFF000000u) | (unsigned)out;
        }
    }
    free(fine), free(coarse);
    return 0;
}

static int more_effects(struct pd_doc *d, const unsigned *src, int kind, const int *v, int x, int y, int w, int h)
{
    unsigned *px = d->layer[d->cur].px;
    int r, c, i, k, a = v[0], b = v[1];
    switch (kind) {
    case PD_GAUSSIAN:
        return blurred(d, src, 0, a < 1 ? 1 : a > 100 ? 100 : a, x, y, w, h);
    case PD_SKETCH:
        return blurred(d, src, 1, a < 1 ? 1 : a > 20 ? 20 : a, x, y, w, h);
    case PD_MEDIAN:
    case PD_DENOISE:
        return ranked(d, src, a < 1 ? 1 : a > 10 ? 10 : a, kind == PD_MEDIAN ? (b < 0 ? 0 : b > 100 ? 100 : b) : 50,
                      kind == PD_MEDIAN ? 100 : (b < 0 ? 0 : b > 100 ? 100 : b), x, y, w, h);
    case PD_MOTION:
    case PD_ZOOM: {                             /* the mean of samples along a line through each pixel */
        int n = kind == PD_ZOOM ? 16 : (b < 1 ? 1 : b > 200 ? 200 : b) + 1, *ox = malloc(n * 2 * sizeof *ox), *oy = ox + n;
        int t = deg1024(a), cs = fcos(t), sn = fsin(t), cx2 = 2 * x + w - 1, cy2 = 2 * y + h - 1;
        int zoom = a < 1 ? 1 : a > 100 ? 100 : a;
        if (!ox)
            return -1;
        for (i = 0; kind == PD_MOTION && i < n; i++) {  /* (offsets along the line, the pixel in its middle) */
            long along = i - (n - 1) / 2;
            ox[i] = (int)((along * cs + 8192) >> 14), oy[i] = (int)((-along * sn + 8192) >> 14);
        }
        for (r = y; r < y + h; r++)
            for (c = x; c < x + w; c++) {
                unsigned own = src[(size_t)r * d->w + c], sum[3] = { 0, 0, 0 }, cnt = 0;
                if (!(own >> 24))
                    continue;
                for (i = 0; i < n; i++) {
                    int sx, sy;
                    unsigned p;
                    if (kind == PD_MOTION) {
                        sx = c + ox[i], sy = r + oy[i];
                    } else {                    /* (towards the middle, in half pixels) */
                        long f = 1600 - (long)zoom * i;
                        sx = (int)((cx2 + (2L * c - cx2) * f / 1600 + 1) >> 1);
                        sy = (int)((cy2 + (2L * r - cy2) * f / 1600 + 1) >> 1);
                    }
                    if (sx < 0 || sy < 0 || sx >= d->w || sy >= d->h || !((p = src[(size_t)sy * d->w + sx]) >> 24))
                        continue;
                    sum[0] += p >> 16 & 255, sum[1] += p >> 8 & 255, sum[2] += p & 255, cnt++;
                }
                if (cnt)
                    px[(size_t)r * d->w + c] = (own & 0xFF000000u) | (sum[0] * 2 + cnt) / (2 * cnt) << 16
                                             | (sum[1] * 2 + cnt) / (2 * cnt) << 8 | (sum[2] * 2 + cnt) / (2 * cnt);
            }
        free(ox);
        return 0;
    }
    case PD_NOISE: {                            /* a grey part and a coloured part, each the sum of two evens */
        unsigned seed = 0x9E3779B9u ^ (unsigned)x * 73856093u ^ (unsigned)y * 19349663u;
        int amp = (a < 0 ? 0 : a > 100 ? 100 : a) * 64 / 100, sat = b < 0 ? 0 : b > 100 ? 100 : b;
#define RND() (seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5, seed)
#define TRI() (amp ? (int)(RND() % (unsigned)(amp + 1)) + (int)(RND() % (unsigned)(amp + 1)) - amp : 0)
        for (r = y; r < y + h; r++)
            for (c = x; c < x + w; c++) {
                unsigned *p = px + (size_t)r * d->w + c, out = 0;
                int g;
                if (!(*p >> 24))
                    continue;
                g = TRI();
                for (k = 16; k >= 0; k -= 8)
                    out |= clamp8((int)(*p >> k & 255) + g + TRI() * sat / 100) << k;
                *p = (*p & 0xFF000000u) | out;
            }
#undef TRI
#undef RND
        return 0;
    }
    case PD_OIL: {                              /* the commonest brightness round each pixel: its colours' mean */
        int rad = a < 1 ? 1 : a > 8 ? 8 : a, levels = b < 2 ? 2 : b > 64 ? 64 : b, cnt[64], j;
        unsigned long sum[64][3];
        for (r = y; r < y + h; r++)
            for (c = x; c < x + w; c++) {
                unsigned own = src[(size_t)r * d->w + c];
                int best = -1;
                if (!(own >> 24))
                    continue;
                memset(cnt, 0, sizeof cnt), memset(sum, 0, sizeof sum);
                for (j = r - rad; j <= r + rad; j++)
                    for (i = c - rad; i <= c + rad; i++) {
                        unsigned p;
                        int l;
                        if (i < 0 || j < 0 || i >= d->w || j >= d->h || !((p = src[(size_t)j * d->w + i]) >> 24))
                            continue;
                        l = (int)(((p >> 16 & 255) + (p >> 8 & 255) + (p & 255)) * (unsigned)levels / 766);
                        cnt[l]++, sum[l][0] += p >> 16 & 255, sum[l][1] += p >> 8 & 255, sum[l][2] += p & 255;
                    }
                for (i = 0; i < levels; i++)
                    if (cnt[i] && (best < 0 || cnt[i] > cnt[best]))
                        best = i;
                if (best >= 0) {
                    unsigned long n2 = 2ul * (unsigned)cnt[best];
                    px[(size_t)r * d->w + c] = (own & 0xFF000000u)
                        | (unsigned)((sum[best][0] * 2 + (unsigned)cnt[best]) / n2) << 16
                        | (unsigned)((sum[best][1] * 2 + (unsigned)cnt[best]) / n2) << 8
                        | (unsigned)((sum[best][2] * 2 + (unsigned)cnt[best]) / n2);
                }
            }
        return 0;
    }
    case PD_TWIST: {                            /* turned about the middle, by less the further out */
        long long r2 = w < h ? w : h;           /* (the circle's radius, in half pixels) */
        int cx2 = 2 * x + w - 1, cy2 = 2 * y + h - 1, amount = a < -720 ? -720 : a > 720 ? 720 : a;
        for (r = y; r < y + h; r++)
            for (c = x; c < x + w; c++) {
                long long dx = 2 * c - cx2, dy = 2 * r - cy2, dist = isqrt((unsigned long long)(dx * dx + dy * dy));
                int t, cs, sn;
                if (dist >= r2)
                    continue;
                t = (int)((long long)amount * 1024 * (r2 - dist) * (r2 - dist) / (360 * r2 * r2));
                cs = fcos(t), sn = fsin(t);
                px[(size_t)r * d->w + c] = at_edge(d, src, (int)((cx2 + ((dx * cs + dy * sn + 8192) >> 14) + 1) >> 1),
                                                    (int)((cy2 + ((dy * cs - dx * sn + 8192) >> 14) + 1) >> 1));
            }
        return 0;
    }
    case PD_TILES: {                            /* each tile a lens: from its middle out, further or back */
        int side = a < 4 ? 4 : a > 200 ? 200 : a, curve = b < -100 ? -100 : b > 100 ? 100 : b;
        for (r = y; r < y + h; r++)
            for (c = x; c < x + w; c++) {
                int ux = (c - x) % side - side / 2, uy = (r - y) % side - side / 2;
                px[(size_t)r * d->w + c] = at_edge(d, src, c + ux * curve / 50, r + uy * curve / 50);
            }
        return 0;
    }
    case PD_RELIEF: {                           /* the colours as they are, lighter where they face the light */
        int t = deg1024(a), cs = fcos(t), sn = fsin(t);
        for (r = y; r < y + h; r++)
            for (c = x; c < x + w; c++) {
                unsigned own = src[(size_t)r * d->w + c], out = 0;
                if (!(own >> 24))
                    continue;
                for (k = 16; k >= 0; k -= 8) {
#define N(dx, dy) ((int)(near_px(d, src, c + (dx), r + (dy), own) >> k & 255))
                    int gx = N(1, -1) + 2 * N(1, 0) + N(1, 1) - N(-1, -1) - 2 * N(-1, 0) - N(-1, 1);
                    int gy = N(-1, 1) + 2 * N(0, 1) + N(1, 1) - N(-1, -1) - 2 * N(0, -1) - N(1, -1);
#undef N
                    long lit = ((long)gx * cs - (long)gy * sn) >> 14;
                    out |= clamp8((int)(own >> k & 255) + (int)(lit / 4)) << k;
                }
                px[(size_t)r * d->w + c] = (own & 0xFF000000u) | out;
            }
        return 0;
    }
    }
    return 0;
}

int pd_effect(struct pd_doc *d, int kind, int amount, int x, int y, int w, int h)
{
    int v[2];
    v[0] = amount, v[1] = 0;
    return pd_effect_ex(d, kind, v, x, y, w, h);
}

int pd_effect_ex(struct pd_doc *d, int kind, const int *v, int x, int y, int w, int h)
{
    unsigned *px = d->layer[d->cur].px, *src;
    int r, c, k, amount = v[0], bad = 0;
    if (!clip_rect(d, &x, &y, &w, &h))
        return 0;
    if (!(src = malloc((size_t)d->w * d->h * sizeof *src)))
        return -1;
    memcpy(src, px, (size_t)d->w * d->h * sizeof *src);
    if (kind >= PD_GAUSSIAN) {
        bad = more_effects(d, src, kind, v, x, y, w, h);
    } else if (kind == PD_PIXELATE) {                  /* blocks `amount` a side, from the rectangle's corner: each its mean */
        int b = amount < 2 ? 2 : amount > 64 ? 64 : amount, by, bx;
        for (by = y; by < y + h; by += b)
            for (bx = x; bx < x + w; bx += b) {
                unsigned long R = 0, G = 0, B = 0, n = 0;
                unsigned m;
                for (r = by; r < by + b && r < y + h; r++)
                    for (c = bx; c < bx + b && c < x + w; c++) {
                        unsigned p = src[(size_t)r * d->w + c];
                        if (p >> 24)
                            R += p >> 16 & 255, G += p >> 8 & 255, B += p & 255, n++;
                    }
                if (!n)
                    continue;
                m = (unsigned)((R + n / 2) / n) << 16 | (unsigned)((G + n / 2) / n) << 8 | (unsigned)((B + n / 2) / n);
                for (r = by; r < by + b && r < y + h; r++)
                    for (c = bx; c < bx + b && c < x + w; c++)
                        if (px[(size_t)r * d->w + c] >> 24)
                            px[(size_t)r * d->w + c] = (px[(size_t)r * d->w + c] & 0xFF000000u) | m;
            }
    } else {
        int rad = kind == PD_BLUR ? (amount < 1 ? 1 : amount > 12 ? 12 : amount) : 1;
        for (r = y; r < y + h; r++)
            for (c = x; c < x + w; c++) {
                unsigned own = src[(size_t)r * d->w + c];
                int v[3], i, j;
                if (!(own >> 24))
                    continue;
                for (k = 0; k < 3; k++) {
                    int sh = 16 - k * 8;
#define N(dx, dy) ((int)(near_px(d, src, c + (dx), r + (dy), own) >> sh & 255))
                    if (kind == PD_BLUR) {      /* the mean of the square round it */
                        long sum = 0;
                        for (j = -rad; j <= rad; j++)
                            for (i = -rad; i <= rad; i++)
                                sum += N(i, j);
                        v[k] = (int)((sum + (2 * rad + 1) * (2 * rad + 1) / 2) / ((2 * rad + 1) * (2 * rad + 1)));
                    } else if (kind == PD_SHARPEN) {    /* itself, more, less its four neighbours */
                        v[k] = 5 * N(0, 0) - N(-1, 0) - N(1, 0) - N(0, -1) - N(0, 1);
                    } else if (kind == PD_EMBOSS) {     /* lit from the top left: grey where nothing changes */
                        v[k] = 128 + N(1, 1) - N(-1, -1);
                    } else {                    /* edges (Sobel's two sums): bright where the colour changes */
                        int gx = N(1, -1) + 2 * N(1, 0) + N(1, 1) - N(-1, -1) - 2 * N(-1, 0) - N(-1, 1);
                        int gy = N(-1, 1) + 2 * N(0, 1) + N(1, 1) - N(-1, -1) - 2 * N(0, -1) - N(1, -1);
                        v[k] = (gx < 0 ? -gx : gx) + (gy < 0 ? -gy : gy);
                    }
#undef N
                }
                px[(size_t)r * d->w + c] = (own & 0xFF000000u) | clamp8(v[0]) << 16 | clamp8(v[1]) << 8 | clamp8(v[2]);
            }
    }
    for (r = y; d->cw && !bad && r < y + h; r++)      /* (outside the selection's shape: as it was) */
        for (c = x; c < x + w; c++)
            if (!in_sel(d, c, r))
                px[(size_t)r * d->w + c] = src[(size_t)r * d->w + c];
    free(src);
    if (bad)
        return -1;
    touch(d, x, y, x + w, y + h);
    return 0;
}

static int resized(struct pd_doc *d, unsigned **n, int nw, int nh)
{
    unsigned *flat = malloc((size_t)nw * (size_t)nh * sizeof *flat);
    int i;
    if (!flat)
        return -1;
    for (i = 0; i < d->n; i++) {
        free(d->layer[i].px);
        d->layer[i].px = n[i];
    }
    free(d->flat);
    d->flat = flat;
    d->w = nw, d->h = nh;
    pd_flatten(d, 0, 0, nw, nh);
    pd_clean(d);
    return 0;
}

static int layers_new(const struct pd_doc *d, unsigned **n, int nw, int nh)
{
    int i;
    if (nw < 1 || nh < 1 || nw > PD_MAX || nh > PD_MAX)
        return -1;
    for (i = 0; i < d->n; i++)
        if (!(n[i] = malloc((size_t)nw * (size_t)nh * sizeof **n))) {
            while (i--)
                free(n[i]);
            return -1;
        }
    return 0;
}

int pd_resize(struct pd_doc *d, int nw, int nh, int smooth)
{
    unsigned *n[PD_LAYERS];
    int i, x, y, k, w = d->w, h = d->h;
    if (layers_new(d, n, nw, nh) != 0)
        return -1;
    for (i = 0; i < d->n; i++) {
        const unsigned *from = d->layer[i].px;
        for (y = 0; y < nh; y++)
            for (x = 0; x < nw; x++) {
                if (!smooth) {
                    n[i][(size_t)y * nw + x] = from[(size_t)((long long)y * h / nh) * w + (int)((long long)x * w / nw)];
                } else {                        /* where the new pixel's middle falls among the old ones' middles, in
                                                   256ths; the four round it, each by how near it is */
                    long long fx = ((2LL * x + 1) * w * 256) / (2LL * nw) - 128, fy = ((2LL * y + 1) * h * 256) / (2LL * nh) - 128;
                    int x0, y0, x1, y1, wx, wy;
                    unsigned c = 0;
                    if (fx < 0)
                        fx = 0;
                    if (fy < 0)
                        fy = 0;
                    x0 = (int)(fx >> 8), y0 = (int)(fy >> 8), wx = (int)(fx & 255), wy = (int)(fy & 255);
                    x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
                    for (k = 0; k < 32; k += 8) {
                        unsigned a = from[(size_t)y0 * w + x0] >> k & 255, b = from[(size_t)y0 * w + x1] >> k & 255;
                        unsigned e = from[(size_t)y1 * w + x0] >> k & 255, f = from[(size_t)y1 * w + x1] >> k & 255;
                        unsigned top = a * (256 - wx) + b * wx, bot = e * (256 - wx) + f * wx;
                        c |= ((top * (256 - wy) + bot * wy + 32768) >> 16) << k;
                    }
                    n[i][(size_t)y * nw + x] = c;
                }
            }
    }
    if (resized(d, n, nw, nh) != 0) {
        for (i = 0; i < d->n; i++)
            free(n[i]);
        return -1;
    }
    return 0;
}

/* The picture on a canvas nw by nh, its old corner at ox, oy of the new one. */
static int canvas_at(struct pd_doc *d, int nw, int nh, int ox, int oy, unsigned paper)
{
    unsigned *n[PD_LAYERS];
    int i, x, y, w = d->w, h = d->h;
    if (layers_new(d, n, nw, nh) != 0)
        return -1;
    for (i = 0; i < d->n; i++) {
        unsigned ground = i ? 0 : 0xFF000000u | (paper & 0xFFFFFFu);
        for (y = 0; y < nh; y++)
            for (x = 0; x < nw; x++) {
                int sx = x - ox, sy = y - oy;
                n[i][(size_t)y * nw + x] = sx >= 0 && sy >= 0 && sx < w && sy < h ? d->layer[i].px[(size_t)sy * w + sx]
                                                                                 : ground;
            }
    }
    if (resized(d, n, nw, nh) != 0) {
        for (i = 0; i < d->n; i++)
            free(n[i]);
        return -1;
    }
    return 0;
}

int pd_canvas(struct pd_doc *d, int nw, int nh, int ax, int ay, unsigned paper)
{
    return canvas_at(d, nw, nh, ax == 0 ? 0 : ax == 1 ? (nw - d->w) / 2 : nw - d->w,
                     ay == 0 ? 0 : ay == 1 ? (nh - d->h) / 2 : nh - d->h, paper);
}

/* A rectangle clipped to the picture: 0 if nothing of it is left. */
static int clip_rect(const struct pd_doc *d, int *x, int *y, int *w, int *h)
{
    if (*x < 0)
        *w += *x, *x = 0;
    if (*y < 0)
        *h += *y, *y = 0;
    if (*x + *w > d->w)
        *w = d->w - *x;
    if (*y + *h > d->h)
        *h = d->h - *y;
    return *w > 0 && *h > 0;
}

int pd_crop(struct pd_doc *d, int x, int y, int w, int h)
{
    if (!clip_rect(d, &x, &y, &w, &h))
        return -1;
    return canvas_at(d, w, h, -x, -y, 0xFFFFFF);
}

unsigned *pd_copy(const struct pd_doc *d, int x, int y, int *w, int *h)
{
    unsigned *out;
    int r;
    if (!clip_rect(d, &x, &y, w, h) || !(out = malloc((size_t)*w * (size_t)*h * sizeof *out)))
        return NULL;
    for (r = 0; r < *h; r++) {
        int c;
        memcpy(out + (size_t)r * *w, d->layer[d->cur].px + (size_t)(y + r) * d->w + x, (size_t)*w * sizeof *out);
        for (c = 0; d->cw && c < *w; c++)       /* (outside the selection's shape: clear) */
            if (!in_sel(d, x + c, y + r))
                out[(size_t)r * *w + c] = 0;
    }
    return out;
}

static int layer_new(struct pd_doc *d, const char *name);

int pd_paste(struct pd_doc *d, const unsigned *px, int w, int h, int x, int y)
{
    int r, c;
    if (layer_new(d, "Pasted") != 0)
        return -1;
    memset(d->layer[d->cur].px, 0, (size_t)d->w * (size_t)d->h * sizeof(unsigned));
    for (r = 0; r < h; r++)
        for (c = 0; c < w; c++)
            if (x + c >= 0 && y + r >= 0 && x + c < d->w && y + r < d->h)
                d->layer[d->cur].px[(size_t)(y + r) * d->w + x + c] = px[(size_t)r * w + c];
    pd_flatten(d, 0, 0, d->w, d->h);
    pd_clean(d);
    return 0;
}

struct pd_kept *pd_keep(const struct pd_doc *d)
{
    struct pd_kept *k = calloc(1, sizeof *k);
    size_t all = (size_t)d->w * (size_t)d->h * sizeof(unsigned);
    int i;
    if (!k)
        return NULL;
    k->w = d->w, k->h = d->h, k->cur = d->cur;
    k->npal = d->npal;
    memcpy(k->pal, d->pal, sizeof k->pal);
    for (i = 0; i < d->n; i++) {
        k->layer[i] = d->layer[i];
        if (!(k->layer[i].px = malloc(all))) {
            pd_kept_free(k);
            return NULL;
        }
        memcpy(k->layer[i].px, d->layer[i].px, all);
        k->n = i + 1;
    }
    return k;
}

int pd_swap(struct pd_doc *d, struct pd_kept *k)
{
    struct pd_layer t;
    unsigned *flat;
    int i, w = d->w, h = d->h, n = d->n, cur = d->cur;
    if (!(flat = malloc((size_t)k->w * (size_t)k->h * sizeof *flat)))
        return -1;
    for (i = 0; i < PD_LAYERS; i++)
        t = d->layer[i], d->layer[i] = k->layer[i], k->layer[i] = t;
    free(d->flat);
    d->flat = flat;
    d->w = k->w, d->h = k->h, d->n = k->n, d->cur = k->cur;
    k->w = w, k->h = h, k->n = n, k->cur = cur;
    {                                           /* (and the palettes changed over) */
        unsigned pal[256];
        int np = d->npal;
        memcpy(pal, d->pal, sizeof pal);
        memcpy(d->pal, k->pal, sizeof pal), d->npal = k->npal;
        memcpy(k->pal, pal, sizeof pal), k->npal = np;
    }
    pd_flatten(d, 0, 0, d->w, d->h);
    pd_clean(d);
    return 0;
}

void pd_kept_free(struct pd_kept *k)
{
    int i;
    if (!k)
        return;
    for (i = 0; i < k->n; i++)
        free(k->layer[i].px);
    free(k);
}

unsigned pd_kept_bytes(const struct pd_kept *k)
{
    return (unsigned)(sizeof *k + (size_t)k->w * (size_t)k->h * (size_t)k->n * sizeof(unsigned));
}

/* ---- layers */

static void all_again(struct pd_doc *d)
{
    pd_flatten(d, 0, 0, d->w, d->h);
    pd_clean(d);
}

/* A place made over the current layer for one more, which is the current one then: its pixels are the caller's
   to fill. */
static int layer_new(struct pd_doc *d, const char *name)
{
    size_t all = (size_t)d->w * (size_t)d->h;
    unsigned *px;
    int i;
    if (d->n >= PD_LAYERS || !(px = malloc(all * sizeof *px)))
        return -1;
    for (i = d->n; i > d->cur + 1; i--)
        d->layer[i] = d->layer[i - 1];
    d->n++, d->cur++;
    memset(&d->layer[d->cur], 0, sizeof d->layer[0]);
    d->layer[d->cur].px = px;
    d->layer[d->cur].visible = 1, d->layer[d->cur].opacity = 255;
    strncpy(d->layer[d->cur].name, name, sizeof d->layer[0].name - 1);
    return 0;
}

int pd_layer_add(struct pd_doc *d)
{
    char name[24];
    int k = d->n + 1, i, taken;
    do {                                        /* ("Layer 2", or the first number no layer has) */
        sprintf(name, "Layer %d", k++);
        for (taken = 0, i = 0; i < d->n; i++)
            taken |= !strcmp(d->layer[i].name, name);
    } while (taken);
    if (layer_new(d, name) != 0)
        return -1;
    memset(d->layer[d->cur].px, 0, (size_t)d->w * (size_t)d->h * sizeof(unsigned));
    all_again(d);
    return 0;
}

int pd_layer_copy(struct pd_doc *d)
{
    char name[24];
    int from = d->cur;
    sprintf(name, "%.17s copy", d->layer[from].name);
    if (layer_new(d, name) != 0)
        return -1;
    memcpy(d->layer[d->cur].px, d->layer[from].px, (size_t)d->w * (size_t)d->h * sizeof(unsigned));
    d->layer[d->cur].visible = d->layer[from].visible, d->layer[d->cur].opacity = d->layer[from].opacity;
    d->layer[d->cur].mode = d->layer[from].mode;
    all_again(d);
    return 0;
}

int pd_layer_delete(struct pd_doc *d)
{
    int i;
    if (d->n < 2)
        return -1;
    free(d->layer[d->cur].px);
    for (i = d->cur; i + 1 < d->n; i++)
        d->layer[i] = d->layer[i + 1];
    d->n--;
    memset(&d->layer[d->n], 0, sizeof d->layer[0]);
    if (d->cur >= d->n)
        d->cur = d->n - 1;
    all_again(d);
    return 0;
}

int pd_layer_move(struct pd_doc *d, int up)
{
    int to = d->cur + (up ? 1 : -1);
    struct pd_layer t;
    if (to < 0 || to >= d->n)
        return -1;
    t = d->layer[d->cur], d->layer[d->cur] = d->layer[to], d->layer[to] = t;
    d->cur = to;
    all_again(d);
    return 0;
}

int pd_layer_merge(struct pd_doc *d)
{
    struct pd_layer *top = &d->layer[d->cur], *low;
    size_t i, all = (size_t)d->w * (size_t)d->h;
    if (d->cur < 1)
        return -1;
    low = top - 1;
    for (i = 0; top->visible && i < all; i++)   /* (one not shown adds nothing: it only goes) */
        low->px[i] = over(low->px[i], top->px[i], (top->px[i] >> 24) * top->opacity / 255, top->mode);
    return pd_layer_delete(d) == 0 ? 0 : -1;
}

void pd_layer_set(struct pd_doc *d, int i, int visible, int opacity)
{
    if (i < 0 || i >= d->n)
        return;
    if (visible >= 0)
        d->layer[i].visible = visible != 0;
    if (opacity >= 0)
        d->layer[i].opacity = (unsigned char)(opacity > 255 ? 255 : opacity);
    all_again(d);
}

void pd_layer_mode(struct pd_doc *d, int i, int mode)
{
    if (i < 0 || i >= d->n || mode < 0 || mode >= PD_MODES)
        return;
    d->layer[i].mode = (unsigned char)mode;
    all_again(d);
}

const char *pd_mode_name(int mode)
{
    static const char *const names[PD_MODES] = { "normal", "multiply", "additive", "screen", "overlay", "difference",
                                                 "lighten", "darken" };
    return mode >= 0 && mode < PD_MODES ? names[mode] : "?";
}

/* ---- steps to undo */

unsigned *pd_before(const struct pd_doc *d)
{
    size_t all = (size_t)d->w * (size_t)d->h * sizeof(unsigned);
    unsigned *b = malloc(all);
    if (b)
        memcpy(b, d->layer[d->cur].px, all);
    return b;
}

void pd_restore(struct pd_doc *d, const unsigned *before)
{
    int y;
    for (y = d->y0; y < d->y1 && d->x1 > d->x0; y++)
        memcpy(d->layer[d->cur].px + (size_t)y * d->w + d->x0, before + (size_t)y * d->w + d->x0,
               (size_t)(d->x1 - d->x0) * sizeof *before);
    pd_flatten(d, d->x0, d->y0, d->x1, d->y1);
    pd_clean(d);
}

struct pd_step *pd_step(struct pd_doc *d, unsigned *before)
{
    struct pd_step *s = NULL;
    int y, w = d->x1 - d->x0, h = d->y1 - d->y0;
    if (before && w > 0 && h > 0 && (s = calloc(1, sizeof *s))) {
        s->layer = d->cur, s->x = d->x0, s->y = d->y0, s->w = w, s->h = h;
        s->before = malloc((size_t)w * (size_t)h * sizeof(unsigned));
        s->after = malloc((size_t)w * (size_t)h * sizeof(unsigned));
        if (!s->before || !s->after) {
            pd_step_free(s);
            s = NULL;
        }
        for (y = 0; s && y < h; y++) {
            memcpy(s->before + (size_t)y * w, before + (size_t)(s->y + y) * d->w + s->x, (size_t)w * sizeof(unsigned));
            memcpy(s->after + (size_t)y * w, d->layer[d->cur].px + (size_t)(s->y + y) * d->w + s->x,
                   (size_t)w * sizeof(unsigned));
        }
    }
    free(before);
    return s;
}

void pd_apply(struct pd_doc *d, const struct pd_step *s, int redo)
{
    const unsigned *from = redo ? s->after : s->before;
    int y;
    if (s->layer >= d->n)
        return;
    for (y = 0; y < s->h; y++)
        memcpy(d->layer[s->layer].px + (size_t)(s->y + y) * d->w + s->x, from + (size_t)y * s->w,
               (size_t)s->w * sizeof(unsigned));
    pd_flatten(d, s->x, s->y, s->x + s->w, s->y + s->h);
}

void pd_step_free(struct pd_step *s)
{
    if (s) {
        free(s->before);
        free(s->after);
        free(s);
    }
}

unsigned pd_step_bytes(const struct pd_step *s)
{
    return (unsigned)(sizeof *s + (size_t)s->w * (size_t)s->h * 2 * sizeof(unsigned));
}
