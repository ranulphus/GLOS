/* Scaled fonts (docs/v1/toolkit-parity-plan.md 1, step R1): the twelve TrueType faces GLOS installs (PDFFONTS.DAT
 * beside the program, the PDF Viewer's stand-ins: sans, serif and mono, each regular, bold, italic and bold italic,
 * cut from the Liberation fonts, SIL OFL 1.1; being changed fonts they carry none of its reserved names, so the
 * toolkit calls them Sans, Serif and Mono) at any size from GUI_FONT_PX_MIN to GUI_FONT_PX_MAX pixels to the em,
 * rasterised here as their glyphs are first drawn.
 *
 * A scaled font is a struct gfx_font like any (gui_font_scaled): gfx_text_width measures it, gfx_text draws it, a
 * label keeps it, and a style's scope puts it in fonts.c's slots (gui_style_font with a size in pixels). Its
 * advances are made with it (hmtx's, rounded to pixels). Its glyphs' bitmaps are made by its `need` (include/glos/
 * gfx.h), which gfx_text calls with the text before drawing it: a glyph the text uses and hasn't got is rasterised
 * then. The rasteriser is the PDF Viewer's (apps/shared/pdfdraw.c: a curve cut into lines by its length, each edge's
 * signed area summed into a row of floats, the sums run along the row, filled by the nonzero rule), so a glyph has
 * the coverage the viewer gives it at that size and place (tests/host/rtext_test.c compares them). No hinting. The
 * 1-bit bitmap is the pixels at least half covered; with [display] font_smoothing on, the coverage in fifteenths too
 * (gfx_aa's 4 bits, as SMOOTH.DAT gives the bitmap fonts), blended at 16 and 32 bits.
 *
 * The glyphs live in one block, the cache: 256 KB unless gui_font_budget said otherwise before, made with the first
 * scaled font, never moved or freed (every scaled font's bits point at it, and fonts.c's slots and the styles'
 * scopes keep copies of fonts). A glyph is a record there (the call that last used it, its size, whose it is) and its
 * bitmaps. When a glyph doesn't fit, the glyphs used least recently (never those of the text being drawn) are dropped
 * until it and a quarter of the room more fit, and the rest packed down; a dropped glyph is made again when next
 * drawn. A font's own tables (each character's glyph place, size and advance, its coverage's, the face's glyph
 * number: 18 bytes) are kept with the font for the program's life, so a pointer an app keeps stays good: some 4.6 KB
 * a font for a face's 250 characters. A face's bytes (faces.c's gui_font_face, 30-45 KB) are read when a font of it is
 * first made, and kept.
 *
 * fonts.c reaches this file through gui_scaled_ops, which it sets when a program first makes a scaled font, asks
 * gui_font_budget, or gives a style a scaled face or a size in pixels (stylefont.c): a program that does none of
 * those doesn't link it, or ttf.c.
 *
 * The window's thread's, as gui_font is: a task draws with gui_font_get's fonts. */
#include <stdio.h>

#include "guiint.h"
#include "glos/ttf.h"

#define NOTYET    0xFFFFFFFEu           /* a glyph's `at` before it is made, or once dropped (its width 0) */
#define EMPTY     0xFFFFFFFFu           /* ... made, and nothing to draw (a space) */
#define BAND      64                    /* rows filled at a time (pdfdraw.c's) */
#define MAX_CODES 4096                  /* characters a font has, at most (the faces have some 250) */
#define MAX_FONTS 1024
#define NONE      0xFFFFu               /* a record's font: dropped */
#define BUDGET_MIN (64 * 1024)
#define BUDGET_MAX (16 * 1024 * 1024)

struct blk {                            /* a glyph's record in the cache, its bitmaps after it */
    unsigned stamp;                     /* the `need` call that last used it */
    unsigned size;                      /* its bytes, the bitmaps with it (a multiple of 4) */
    unsigned short font, entry;         /* whose: fonts[font]->glyph[entry]; font NONE: dropped */
};

struct sfont {
    struct gfx_font f;                  /* what apps and gfx_text see (its glyph table right after this) */
    struct gfx_aa aa;                   /* its coverage: the chain's entry for &f */
    struct gfx_glyph *glyph;            /* each character's, then the face's missing glyph's (its box) */
    struct gfx_aa_glyph *cov;           /* ... their coverage's */
    unsigned short *gid;                /* ... and their glyphs in the face */
    const struct ttf *t;
    double scale;                       /* pixels to the font's unit */
    int family, px;
    unsigned style;
    unsigned short no;                  /* its place in fonts[] */
    unsigned short n;                   /* entries (the characters and the missing one) */
    char name[28];
};

static struct {                         /* PDFFONTS.DAT's faces (faces.c), by family * 4 + bold * 2 + italic */
    struct ttf t;
    int open;                           /* 1: t opened; 2: it can't be */
} face[12];

static unsigned char *cache;            /* the glyphs: made with the first font, never moved */
static unsigned cache_size, limit = 256u * 1024, filled;
static unsigned now;                    /* `need` calls */
static int smooth_on;                   /* coverage made too ([display] font_smoothing, as fonts.c last read it) */
static struct sfont **fonts;
static unsigned nfonts, fonts_room;
static struct gfx_aa *tail = &gui_aa_scaled;   /* (fonts.c's: every smoothing list ends with it, and each scaled
                                                   font's coverage is linked after it) */
struct gui_scaled_stats gui_scaled_stats;

static int family_no(int family)
{
    return family == GUI_FAMILY_SANS ? 0 : family == GUI_FAMILY_SERIF ? 1 : family == GUI_FAMILY_MONO ? 2 : -1;
}

static const struct ttf *face_open(int i)
{
    if (!face[i].open) {
        unsigned long len;
        const unsigned char *b = gui_font_face(GUI_FAMILY_SANS + (i / 4) * (GUI_FAMILY_SERIF - GUI_FAMILY_SANS),
                                               (i & 2 ? GUI_FS_BOLD : 0) | (i & 1 ? GUI_FS_ITALIC : 0), &len);
        face[i].open = b && ttf_open(&face[i].t, b, len) == 0 && face[i].t.glyphs ? 1 : 2;
    }
    return face[i].open == 1 ? &face[i].t : NULL;
}

/* ---- the cache */

static struct blk *blk_at(unsigned at) { return (struct blk *)(void *)(cache + at); }

static void entry_forget(struct sfont *sf, unsigned k)
{
    sf->glyph[k].at = NOTYET, sf->glyph[k].width = 0, sf->glyph[k].left = 0;
    sf->cov[k].at = 0, sf->cov[k].width = 0, sf->cov[k].left = 0;
}

/* Every glyph dropped: the cache empty (the smoothing turned on or off, a smaller budget). */
static void flush(void)
{
    unsigned i, k;
    for (i = 0; i < nfonts; i++)
        for (k = 0; k < fonts[i]->n; k++)
            entry_forget(fonts[i], k);
    filled = 0;
    gui_scaled_stats.flushed++;
}

/* The bytes of the records last used before `cut`. */
static unsigned before(unsigned cut)
{
    unsigned at, n = 0;
    for (at = 0; at < filled; at += blk_at(at)->size)
        if (blk_at(at)->font != NONE && blk_at(at)->stamp < cut)
            n += blk_at(at)->size;
    return n;
}

/* The records last used before `cut` dropped (their glyphs made again when next drawn), the rest packed down (their
   glyphs' places told). */
static void drop(unsigned cut)
{
    unsigned at, to = 0, size;
    for (at = 0; at < filled; at += size) {
        struct blk *b = blk_at(at);
        size = b->size;
        if (b->font != NONE && b->stamp < cut) {
            entry_forget(fonts[b->font], b->entry);
            b->font = NONE;
            gui_scaled_stats.dropped++;
        }
        if (b->font == NONE)
            continue;
        if (to != at) {
            struct sfont *sf = fonts[b->font];
            unsigned k = b->entry;
            memmove(cache + to, cache + at, size);
            sf->glyph[k].at -= at - to;
            if (sf->cov[k].width)
                sf->cov[k].at -= at - to;
        }
        to += size;
    }
    filled = to;
    gui_scaled_stats.packed++;
}

/* Room for `size` bytes at the cache's end: the glyphs used least recently dropped (those of the call under way kept)
   until it fits with a quarter of the budget free after it. 0, or -1: the text being drawn needs more than there is. */
static int room_for(unsigned size)
{
    unsigned want, lo, hi, oldest = now, at;
    if (filled + size <= limit)
        return 0;
    if (size > limit || filled + size - before(now) > limit)
        return -1;
    want = filled + size - limit + limit / 4;   /* (bytes to drop) */
    for (at = 0; at < filled; at += blk_at(at)->size)
        if (blk_at(at)->font != NONE && blk_at(at)->stamp < oldest)
            oldest = blk_at(at)->stamp;
    if (before(now) <= want) {
        lo = now;                               /* (all of them: still not a quarter free) */
    } else {                                    /* the least cut that drops enough: before(cut) grows with cut */
        lo = oldest + 1, hi = now;
        while (lo < hi) {
            unsigned mid = lo + (hi - lo) / 2;
            if (before(mid) >= want)
                hi = mid;
            else
                lo = mid + 1;
        }
    }
    drop(lo);
    return filled + size <= limit ? 0 : -1;
}

/* ---- the rasteriser: pdfdraw.c's, for one glyph at a time (the window's thread's) */

static struct {
    double *xy;                         /* the outline in pixels (x right, y down from the font's top), two a point */
    unsigned char *first;               /* 3: the point begins a piece (a contour, closed) */
    unsigned n, room;
    double gx, gy;                      /* where the last piece ended */
    double scale, asc;
    float *acc;                         /* the filler's sums: BAND rows */
    unsigned acc_room;
    unsigned char *grid;                /* the glyph's coverage (0 to 15), a byte a pixel */
    unsigned grid_room;
    int fail;
} R;

static double dabs(double v) { return v < 0 ? -v : v; }
static int ifloor(double v) { int i = (int)v; return i - (v < i); }
static int iceil(double v) { int i = (int)v; return i + (v > i); }

static void pt(double x, double y, int first)
{
    if (!(x > -1e5 && x < 1e5 && y > -1e5 && y < 1e5)) {        /* (out of all reason: a damaged glyph) */
        R.fail = 1;
        return;
    }
    if (R.n == R.room) {
        unsigned room = R.room ? R.room * 2 : 256;
        double *xy = realloc(R.xy, room * 2 * sizeof *xy);
        unsigned char *f;
        if (!xy) {
            R.fail = 1;
            return;
        }
        R.xy = xy;
        if (!(f = realloc(R.first, room))) {
            R.fail = 1;
            return;
        }
        R.first = f, R.room = room;
    }
    R.xy[2 * R.n] = x, R.xy[2 * R.n + 1] = y;
    R.first[R.n++] = (unsigned char)first;
}

static void r_move(void *c, double x, double y)
{
    (void)c;
    R.gx = x * R.scale, R.gy = R.asc - y * R.scale;
    pt(R.gx, R.gy, 3);
}

static void r_line(void *c, double x, double y)
{
    (void)c;
    R.gx = x * R.scale, R.gy = R.asc - y * R.scale;
    pt(R.gx, R.gy, 0);
}

static void r_curve(void *c, double cx, double cy, double x, double y)        /* (cut by its length, as g_curve) */
{
    double ax = cx * R.scale, ay = R.asc - cy * R.scale, bx = x * R.scale, by = R.asc - y * R.scale, len;
    int i, n;
    (void)c;
    len = dabs(ax - R.gx) + dabs(ay - R.gy) + dabs(bx - ax) + dabs(by - ay);
    n = len < 1.5 ? 1 : len < 6 ? 2 : len < 20 ? 4 : len < 80 ? 8 : 16;
    for (i = 1; i <= n; i++) {
        double t = (double)i / n, u = 1 - t;
        pt(u * u * R.gx + 2 * u * t * ax + t * t * bx, u * u * R.gy + 2 * u * t * ay + t * t * by, 0);
    }
    R.gx = bx, R.gy = by;
}

/* An edge's signed area added into the band's sums: rows 0 to rows - 1 of the band, columns from the glyph's left
   (pdfdraw.c's edge, the same sums in the same order). */
static void edge(float *acc, int w, int rows, double ax, double ay, double bx, double by)
{
    double dir = 1, dxdy, x;
    int y, y_from, y_to;
    if (ay == by)
        return;
    if (ay > by) {
        double t = ax;
        ax = bx, bx = t;
        t = ay, ay = by, by = t;
        dir = -1;
    }
    if (by <= 0 || ay >= rows)
        return;
    dxdy = (bx - ax) / (by - ay);
    x = ax;
    if (ay < 0)
        x -= ay * dxdy, ay = 0;
    y_from = (int)ay, y_to = by > rows ? rows : iceil(by);
    for (y = y_from; y < y_to; y++) {
        float *row = acc + (size_t)y * (size_t)w;
        double top = ay > y ? ay : y, bottom = by < y + 1 ? by : y + 1, dy = bottom - top, xn = x + dxdy * dy, d = dy * dir;
        double xa = x < xn ? x : xn, xb = x < xn ? xn : x, xaf, xbc;
        int ia, ib;
        xa = xa < 0 ? 0 : xa > w - 2 ? w - 2 : xa;
        xb = xb < 0 ? 0 : xb > w - 2 ? w - 2 : xb;
        ia = ifloor(xa), ib = iceil(xb);
        xaf = ia, xbc = ib;
        if (ib <= ia + 1) {                     /* within one pixel: its share by where the middle is */
            double mid = 0.5 * (xa + xb) - xaf;
            row[ia] += (float)(d - d * mid);
            row[ia + 1] += (float)(d * mid);
        } else {
            double s = 1 / (xb - xa), f0 = xa - xaf, a0 = 0.5 * s * (1 - f0) * (1 - f0), f1 = xb - xbc + 1, am = 0.5 * s * f1 * f1;
            row[ia] += (float)(d * a0);
            if (ib == ia + 2) {
                row[ia + 1] += (float)(d * (1 - a0 - am));
            } else {
                double a1 = s * (1.5 - f0);
                int i;
                row[ia + 1] += (float)(d * (a1 - a0));
                for (i = ia + 2; i < ib - 1; i++)
                    row[i] += (float)(d * s);
                row[ib - 1] += (float)(d * (1 - (a1 + (ib - ia - 3) * s) - am));
            }
            row[ib] += (float)(d * am);
        }
        x = xn;
    }
}

/* The outline in R filled into R.grid: rows 0 to h - 1, columns left to left + gw - 1 (the glyph's place from the
   pen), each pixel's coverage 0 to 15. Columns x0 to x1 - 1 and rows y0 to y1 - 1 are the outline's box. */
static int fill(int x0, int x1, int y0, int y1, int left, int gw, int h)
{
    int w = x1 - x0 + 2, band, y, x;
    unsigned i;
    if ((unsigned)w * BAND > R.acc_room) {
        float *a = realloc(R.acc, (size_t)w * BAND * sizeof *a);
        if (!a)
            return -1;
        R.acc = a, R.acc_room = (unsigned)w * BAND;
    }
    if ((unsigned)gw * (unsigned)h > R.grid_room) {
        unsigned char *g = realloc(R.grid, (size_t)gw * (size_t)h);
        if (!g)
            return -1;
        R.grid = g, R.grid_room = (unsigned)gw * (unsigned)h;
    }
    memset(R.grid, 0, (size_t)gw * (size_t)h);
    for (band = y0; band < y1; band += BAND) {
        int rows = y1 - band < BAND ? y1 - band : BAND;
        unsigned from = 0;
        memset(R.acc, 0, (size_t)w * (size_t)rows * sizeof R.acc[0]);
        for (i = 1; i <= R.n; i++)              /* each piece's edges, and the one that closes it */
            if (i == R.n || R.first[i]) {
                unsigned k;
                for (k = from; k < i; k++) {
                    unsigned next = k + 1 < i ? k + 1 : from;
                    edge(R.acc, w, rows, R.xy[2 * k] - x0, R.xy[2 * k + 1] - band, R.xy[2 * next] - x0,
                         R.xy[2 * next + 1] - band);
                }
                from = i;
            }
        for (y = 0; y < rows; y++) {
            const float *row = R.acc + (size_t)y * (size_t)w;
            unsigned char *out = R.grid + (size_t)(band + y) * (size_t)gw;
            double sum = 0;
            for (x = 0; x < x1 - x0; x++) {
                double cover;
                int col = x0 + x - left;
                sum += row[x];
                cover = dabs(sum);
                if (cover > 1)
                    cover = 1;
                if (col >= 0 && col < gw)
                    out[col] = (unsigned char)(int)(cover * 15 + 0.5);
            }
        }
    }
    return 0;
}

/* Glyph k of the font made: rasterised into a record at the cache's end (room made for it), or left to be made the
   next time (no room, no memory). */
static void make(struct sfont *sf, unsigned k)
{
    static const struct ttf_sink sink = { r_move, r_line, r_curve, NULL, NULL };
    struct gfx_glyph *g = &sf->glyph[k];
    double lo_x = 1e9, hi_x = -1e9, lo_y = 1e9, hi_y = -1e9;
    int h = sf->f.height, x0, x1, y0, y1, left, gw, x, y;
    unsigned i, s1, s4, size, at;
    unsigned char *b1, *b4;
    R.n = 0, R.fail = 0, R.scale = sf->scale, R.asc = sf->f.ascent;
    if (ttf_outline(sf->t, sf->gid[k], &sink) != 0 || R.fail || !R.n) {
        g->at = EMPTY;                          /* (no outline, or a damaged one: nothing drawn, as the viewer) */
        return;
    }
    for (i = 0; i < R.n; i++) {
        double px = R.xy[2 * i], py = R.xy[2 * i + 1];
        lo_x = px < lo_x ? px : lo_x, hi_x = px > hi_x ? px : hi_x;
        lo_y = py < lo_y ? py : lo_y, hi_y = py > hi_y ? py : hi_y;
    }
    x0 = ifloor(lo_x), x1 = iceil(hi_x), y0 = ifloor(lo_y), y1 = iceil(hi_y);
    y0 = y0 < 0 ? 0 : y0, y1 = y1 > h ? h : y1;    /* (rows above the font's ascent or below its descent cut) */
    left = x0 < -128 ? -128 : x0 > 127 ? 127 : x0;  /* (a bitmap's place from the pen is a byte) */
    gw = x1 - left > 255 ? 255 : x1 - left;
    if (x1 <= x0 || y1 <= y0 || gw <= 0) {
        g->at = EMPTY;
        return;
    }
    s1 = (unsigned)(gw + 7) / 8 * (unsigned)h;
    s4 = smooth_on ? (unsigned)(gw + 1) / 2 * (unsigned)h : 0;
    size = (unsigned)(sizeof(struct blk) + s1 + s4 + 3) & ~3u;
    if (room_for(size) != 0) {                  /* (before the filling: none for a glyph that won't be kept) */
        gui_scaled_stats.refused++;
        return;
    }
    if (fill(x0, x1, y0, y1, left, gw, h) != 0)
        return;
    at = filled;
    blk_at(at)->stamp = now, blk_at(at)->size = size;
    blk_at(at)->font = sf->no, blk_at(at)->entry = (unsigned short)k;
    b1 = cache + at + sizeof(struct blk), b4 = b1 + s1;
    memset(b1, 0, s1 + s4);
    for (y = y0; y < y1; y++) {
        const unsigned char *c = R.grid + (size_t)y * (size_t)gw;
        unsigned char *r1 = b1 + (unsigned)y * ((unsigned)(gw + 7) / 8), *r4 = b4 + (unsigned)y * ((unsigned)(gw + 1) / 2);
        for (x = 0; x < gw; x++) {
            if (c[x] >= 8)                      /* (at least half covered) */
                r1[x >> 3] |= (unsigned char)(0x80 >> (x & 7));
            if (s4)
                r4[x >> 1] |= (unsigned char)(c[x] << (x & 1 ? 0 : 4));
        }
    }
    filled += size;
    g->at = at + (unsigned)sizeof(struct blk), g->width = (unsigned char)gw, g->left = (signed char)left;
    if (s4)
        sf->cov[k].at = g->at + s1, sf->cov[k].width = (unsigned char)gw, sf->cov[k].left = (signed char)left;
    gui_scaled_stats.made++;
}

/* ---- the text's glyphs: as kernel/gfx/font.c reads them */

static unsigned long utf8(const unsigned char *p, int n, int *used)
{
    unsigned long c = p[0], v;
    int need = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0, k;
    *used = 1;
    if (c < 0x80 || c < 0xC2 || c > 0xF4 || need >= n)
        return c;
    v = c & (0x3Fu >> need);
    for (k = 1; k <= need; k++) {
        if ((p[k] & 0xC0) != 0x80)
            return c;
        v = v << 6 | (p[k] & 0x3F);
    }
    *used = need + 1;
    return v;
}

static const struct gfx_glyph *lookup(const struct gfx_font *f, unsigned long cp)
{
    unsigned lo = 0, hi = f->nmore;
    if (cp >= f->first && cp - f->first < f->count)
        return &f->glyph[cp - f->first];
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        const struct gfx_range *r = &f->more[mid];
        if (cp < r->first)
            hi = mid;
        else if (cp - r->first >= r->count)
            lo = mid + 1;
        else
            return &f->glyph[r->at + cp - r->first];
    }
    return &f->glyph[f->missing];
}

/* gfx_font's need (f a scaled font, or a slot's copy of one: its glyph table is the font's): the glyphs the text has
   marked used now, then those it hasn't made. */
static void need(const struct gfx_font *f, const char *text, int n)
{
    struct sfont *sf = (struct sfont *)(void *)((char *)(void *)f->glyph - sizeof(struct sfont));
    const unsigned char *p = (const unsigned char *)text;
    int i, used;
    if (!cache || sf->glyph != f->glyph)
        return;
    if (++now == 0) {                           /* (four thousand million calls: the stamps begin again) */
        flush();
        now = 1;
    }
    for (i = 0; i < n; i += used) {
        const struct gfx_glyph *g = lookup(f, utf8(p + i, n - i, &used));
        if (g->width)
            blk_at(g->at - (unsigned)sizeof(struct blk))->stamp = now;
    }
    for (i = 0; i < n; i += used) {
        const struct gfx_glyph *g = lookup(f, utf8(p + i, n - i, &used));
        if (!g->width && g->at == NOTYET)
            make(sf, (unsigned)(g - f->glyph));
    }
}

/* ---- fonts */

static struct sfont *font_make(int fn, unsigned style, int px)
{
    int fi = fn * 4 + (style & GUI_FS_BOLD ? 2 : 0) + (style & GUI_FS_ITALIC ? 1 : 0);
    static const char *const family[3] = { "Sans", "Serif", "Mono" };
    const struct ttf *t = face_open(fi);
    unsigned long c, prev = 0;
    unsigned n = 0, runs = 0, k, r;
    struct sfont *sf;
    struct gfx_range *more;
    size_t bytes;
    double scale;
    int asc, desc;
    if (!t || nfonts >= MAX_FONTS)
        return NULL;
    if (!cache) {                               /* (the cache: once, at the budget then, never moved) */
        if (!(cache = malloc(limit)))
            return NULL;
        cache_size = limit;
    }
    if (nfonts == fonts_room) {
        struct sfont **more_fonts = realloc(fonts, (fonts_room ? fonts_room * 2 : 16) * sizeof *fonts);
        if (!more_fonts)
            return NULL;
        fonts = more_fonts, fonts_room = fonts_room ? fonts_room * 2 : 16;
    }
    for (c = ttf_next_code(t, 0x1F); c && c <= 0xFFFF && n < MAX_CODES; c = ttf_next_code(t, c)) {
        if (!n || c != prev + 1)                /* (its characters in runs: the first gfx_font's own, the rest ranges) */
            runs++;
        n++, prev = c;
    }
    if (!n)
        return NULL;
    bytes = sizeof *sf + (n + 1) * (sizeof(struct gfx_glyph) + sizeof(struct gfx_aa_glyph)) + runs * sizeof *more
            + (n + 1) * sizeof(unsigned short);
    if (!(sf = calloc(1, bytes)))
        return NULL;
    sf->glyph = (struct gfx_glyph *)(void *)(sf + 1);   /* (right after it: `need` finds the font by it) */
    sf->cov = (struct gfx_aa_glyph *)(void *)(sf->glyph + n + 1);
    more = (struct gfx_range *)(void *)(sf->cov + n + 1);
    sf->gid = (unsigned short *)(void *)(more + runs);
    sf->t = t, sf->family = GUI_FAMILY_SANS + fn * (GUI_FAMILY_SERIF - GUI_FAMILY_SANS), sf->style = style, sf->px = px;
    sf->scale = scale = (double)px / t->em;
    sf->n = (unsigned short)(n + 1), sf->no = (unsigned short)nfonts;
    k = 0, r = 0;
    for (c = ttf_next_code(t, 0x1F); c && c <= 0xFFFF && k < n; c = ttf_next_code(t, c)) {
        if (!k) {
            sf->f.first = (unsigned short)c;
        } else if (c != prev + 1) {
            more[r].first = (unsigned short)c, more[r].at = (unsigned short)k;
            r++;
        }
        if (r)
            more[r - 1].count++;
        else
            sf->f.count++;
        sf->gid[k++] = (unsigned short)ttf_by_unicode(t, c);
        prev = c;
    }
    sf->gid[n] = 0;                             /* (the face's box: for the characters it hasn't) */
    for (k = 0; k <= n; k++) {
        int adv = (int)(ttf_advance(t, sf->gid[k]) * scale + 0.5);
        sf->glyph[k].at = NOTYET;
        sf->glyph[k].advance = (unsigned char)(adv < 0 ? 0 : adv > 255 ? 255 : adv);
    }
    asc = t->ascent || t->descent ? iceil(t->ascent * scale - 1e-6) : iceil(px * 0.8);
    desc = t->ascent || t->descent ? iceil(t->descent * scale - 1e-6) : iceil(px * 0.2);
    asc = asc < 1 ? 1 : asc > 200 ? 200 : asc;
    desc = desc < 0 ? 0 : asc + desc > 255 ? 255 - asc : desc;
    snprintf(sf->name, sizeof sf->name, "%s%s%s %d", family[fn], style & GUI_FS_BOLD ? " Bold" : "",
             style & GUI_FS_ITALIC ? " Italic" : "", px);
    sf->f.name = sf->name;
    sf->f.height = (unsigned char)(asc + desc), sf->f.ascent = (unsigned char)asc;
    sf->f.glyph = sf->glyph, sf->f.bits = cache;
    sf->f.missing = (unsigned short)n;
    sf->f.more = r ? more : NULL, sf->f.nmore = (unsigned short)r;
    sf->f.need = need;
    sf->aa.font = &sf->f, sf->aa.glyph = sf->cov, sf->aa.bits = cache;
    tail->next = &sf->aa;                       /* (at the chain's end: every smoothing list ends with the chain) */
    tail = &sf->aa;
    fonts[nfonts++] = sf;
    gui_scaled_stats.fonts++;
    return sf;
}

/* (fonts.c's gui_font_smaller, 2026-12-20) f's face and size, if it is a scaled font or a slot's copy of one (known
   by its glyph table, as `need` and gui_scaled_aa know it): 1; else 0. */
static int spec(const struct gfx_font *f, int *family, unsigned *style, int *px)
{
    const struct sfont *sf;
    if (!f || f->need != need)
        return 0;
    sf = (const struct sfont *)(const void *)((const char *)(const void *)f->glyph - sizeof(struct sfont));
    *family = sf->family, *style = sf->style, *px = sf->px;
    return 1;
}

/* (fonts.c's, once a program makes or styles a scaled font: fonts.c doesn't call this file itself, so a program that
   uses none doesn't link it) */
static const struct gui_scaled_ops ops = { gui_font_scaled, gui_scaled_aa, gui_scaled_smoothing, spec };

void gui_scaled_link(void)
{
    if (!gui_scaled_ops) {
        smooth_on = gui_fonts_smoothing();
        gui_scaled_ops = &ops;
    }
}

const struct gfx_font *gui_font_scaled(int family, unsigned style, int px)
{
    int fn = family_no(family);
    unsigned i;
    struct sfont *sf;
    gui_scaled_link();
    if (fn < 0 || (style & ~(unsigned)(GUI_FS_BOLD | GUI_FS_ITALIC)) || px < GUI_FONT_PX_MIN || px > GUI_FONT_PX_MAX)
        return NULL;
    for (i = 0; i < nfonts; i++)
        if (fonts[i]->family == family && fonts[i]->style == style && fonts[i]->px == px)
            return &fonts[i]->f;
    sf = font_make(fn, style, px);
    return sf ? &sf->f : NULL;
}

int gui_font_budget(int bytes)
{
    gui_scaled_link();
    if (bytes) {
        if (bytes < BUDGET_MIN || bytes > BUDGET_MAX || (cache && (unsigned)bytes > cache_size))
            return -1;
        limit = (unsigned)bytes;
        if (filled > limit)
            flush();
    }
    return (int)limit;
}

/* ---- fonts.c's */

void gui_scaled_smoothing(int on)
{
    on = on != 0;
    if (on != smooth_on) {
        smooth_on = on;
        if (cache)
            flush();                            /* (made again with their coverage, or without it) */
    }
}

const struct gfx_aa *gui_scaled_aa(const struct gfx_font *f)
{
    return f && f->need == need ? &((const struct sfont *)(const void *)((const char *)(const void *)f->glyph
                                                                           - sizeof(struct sfont)))->aa : NULL;
}

unsigned gui_scaled_filled(void) { return filled; }
