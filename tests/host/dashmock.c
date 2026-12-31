/* DASHMOCK: the games dashboard's mock screens (docs/v1/apps/dashboard-plan.md, step D0), for the owner's review
 * before anything is built. The Library and the Store drawn by GLOS's own toolkit (sdk/gui) on the host's shim
 * (tests/host/glosshim.c), from made-up data, in the plan's two looks:
 *
 *   flat   8 bits, or a PC that doesn't rate (a 486): plain grounds, square corners, no glow, no gradients in the
 *          ground; covers made at their size (pre-scaled), dithered into the palette's cube by gfx_image;
 *   full   16 and 32 bits on a rated PC (the desktop's effects' rule: kernel/wm/desk.c's FX_RATING): the ground's
 *          gradient and lines, rounded and smoothed corners, the focus's glow.
 *
 * What the toolkit draws by itself today: the labels (scaled TrueType faces, gui_font_scaled), the buttons (styles:
 * flat, rounded, a picture beside the text: Play, the chips, the Quick Launch tiles, the status pills), the boxes,
 * the ground's picture (gui_style_picture). What it can't yet, drawn here in canvases as stand-ins for what the plan
 * adds: the carousel and the Store's rows (the plan's shelf widget), the focus's frame and glow, the wordmark's
 * glow, the pad, network and button icons. Each canvas below says which.
 *
 * Covers: nobody's box art. Each is a gradient and a few shapes made here (a motif), with the title written over
 * it; the titles are GLOS's own games and ports' and made-up ones.
 *
 * Host-only: built by `make dash-mock` against the shim, never for GLOS, never in GLOS's image (no APPS entry, no
 * DJGPP rule). Its scripts: tests/host/dashmock/, library.txt and store.txt.
 *
 *   DASHMOCK -screen library|store [-tier flat|full]     (no -tier: the screen's depth and the CPU's rating say)
 *
 * "DASHMOCK ..." lines on stdout (the scripts'). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/glos.h>
#include <glos/gui.h>

static int W, H, bpp, full;             /* the screen; the full look (else the flat one) */
static double K;                        /* sizes are 1024x768's, times K (the screen's height / 768) */
static unsigned *bg;                    /* (full) the ground's picture, W by H: the root's style, and under canvases */
static struct gui_window *win;
static int store;                       /* the Store's screen (else the Library's) */

static int S(double v)                  /* a size at this screen */
{
    int r = (int)(v * K + 0.5);
    return r < 1 && v > 0 ? 1 : r;
}

static int FS(double px, int least)     /* a font's size: never below `least` */
{
    int r = S(px);
    return r < least ? least : r;
}

/* ---- the looks' colours (flat: the 8-bit palette's cube alone, so pictures and fills agree: pal.c) */

static struct {
    unsigned ground, ground2, panel, panel2, line, text, dim, green, amber, cyan, white, dark, blue, red, ink;
} L;

static void look_set(void)
{
    if (full) {
        L.ground = 0x101418, L.ground2 = 0x1A2026, L.panel = 0x1C2228, L.panel2 = 0x262E36, L.line = 0x38424C;
        L.text = 0xEEF1F4, L.dim = 0x98A3AE, L.green = 0x2EE86F, L.amber = 0xF5A623, L.cyan = 0x22C7E8;
        L.white = 0xE6E9EC, L.dark = 0x2A3239, L.blue = 0x3D8BFF, L.red = 0xFF4D4D, L.ink = 0x0B0E10;
    } else {
        L.ground = 0x000000, L.ground2 = 0x000000, L.panel = 0x333333, L.panel2 = 0x333333, L.line = 0x666666;
        L.text = 0xFFFFFF, L.dim = 0x999999, L.green = 0x33CC66, L.amber = 0xFF9933, L.cyan = 0x33CCFF;
        L.white = 0xCCCCCC, L.dark = 0x666666, L.blue = 0x3399FF, L.red = 0xFF3333, L.ink = 0x000000;
    }
}

static const struct gfx_font *font(int px, int bold)
{
    const struct gfx_font *f = gui_font_scaled(GUI_FAMILY_SANS, bold ? GUI_FS_BOLD : 0, px);
    return f ? f : gui_font_get(bold ? GUI_FONT_BOLD : GUI_FONT_SANS, px >= 14 ? 2 : px >= 11 ? 1 : 0);
}

/* ---- pictures in memory: 00RRGGBBh, drawn into with coverage (the full look's edges smoothed; the flat look's
   shapes at a half's threshold, so they stay the cube's colours) */

struct pic {
    unsigned *px;
    int w, h;
};

static struct pic pic_new(int w, int h, unsigned rgb)
{
    struct pic p;
    int i;
    p.w = w > 0 ? w : 1, p.h = h > 0 ? h : 1;
    p.px = malloc((size_t)p.w * p.h * sizeof *p.px);
    if (!p.px)
        abort();
    for (i = 0; i < p.w * p.h; i++)
        p.px[i] = rgb;
    return p;
}

static unsigned mix(unsigned a, unsigned b, int t)     /* t 0 (a) to 256 (b) */
{
    int i;
    unsigned out = 0;
    for (i = 0; i < 24; i += 8) {
        int x = (int)(a >> i & 255), y = (int)(b >> i & 255);
        out |= (unsigned)(x + (y - x) * t / 256) << i;
    }
    return out;
}

static void blend(struct pic *p, int x, int y, unsigned rgb, int a)    /* a 0 to 256 */
{
    if (x < 0 || y < 0 || x >= p->w || y >= p->h || a <= 0)
        return;
    if (!full)
        a = a >= 128 ? 256 : 0;
    if (a)
        p->px[y * p->w + x] = a >= 256 ? rgb : mix(p->px[y * p->w + x], rgb, a);
}

static void fill(struct pic *p, int x, int y, int w, int h, unsigned rgb)
{
    int i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            blend(p, i, j, rgb, 256);
}

static void grad(struct pic *p, int x, int y, int w, int h, unsigned top, unsigned bottom)
{
    int i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            blend(p, x + i, y + j, mix(top, bottom, h > 1 ? j * 256 / (h - 1) : 0), 256);
}

static double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

/* A rounded rectangle's signed distance at (px, py): negative inside. */
static double rr_dist(double px, double py, double x, double y, double w, double h, double r)
{
    double qx = fabs(px - (x + w / 2)) - (w / 2 - r), qy = fabs(py - (y + h / 2)) - (h / 2 - r);
    double ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
    return sqrt(ox * ox + oy * oy) + (in < 0 ? in : 0) - r;
}

/* Filled (thick 0) or a ring `thick` wide inside its edge; the flat look's corners square (r 0). */
static void rrect(struct pic *p, int x, int y, int w, int h, int r, int thick, unsigned rgb, int alpha)
{
    int i, j;
    if (!full)
        r = 0;
    for (j = y - 1; j <= y + h; j++)
        for (i = x - 1; i <= x + w; i++) {
            double d = rr_dist(i + 0.5, j + 0.5, x, y, w, h, r), c;
            c = thick ? clamp01(0.5 - (fabs(d + thick / 2.0) - thick / 2.0)) : clamp01(0.5 - d);
            blend(p, i, j, rgb, (int)(c * alpha));
        }
}

/* The full look's glow outside a rounded rectangle: `size` pixels, strongest at its edge. */
static void glow(struct pic *p, int x, int y, int w, int h, int r, int size, unsigned rgb, int alpha)
{
    int i, j;
    if (!full)
        return;
    for (j = y - size; j < y + h + size; j++)
        for (i = x - size; i < x + w + size; i++) {
            double d = rr_dist(i + 0.5, j + 0.5, x, y, w, h, r), t;
            if (d <= 0 || d >= size)
                continue;
            t = 1 - d / size;
            blend(p, i, j, rgb, (int)(alpha * t * t));
        }
}

static void disc(struct pic *p, double cx, double cy, double rad, unsigned rgb, int alpha)
{
    int i, j;
    for (j = (int)(cy - rad - 1); j <= (int)(cy + rad + 1); j++)
        for (i = (int)(cx - rad - 1); i <= (int)(cx + rad + 1); i++) {
            double d = sqrt((i + 0.5 - cx) * (i + 0.5 - cx) + (j + 0.5 - cy) * (j + 0.5 - cy)) - rad;
            blend(p, i, j, rgb, (int)(clamp01(0.5 - d) * alpha));
        }
}

static void ring(struct pic *p, double cx, double cy, double rad, double thick, unsigned rgb, int alpha)
{
    int i, j;
    for (j = (int)(cy - rad - 2); j <= (int)(cy + rad + 2); j++)
        for (i = (int)(cx - rad - 2); i <= (int)(cx + rad + 2); i++) {
            double d = fabs(sqrt((i + 0.5 - cx) * (i + 0.5 - cx) + (j + 0.5 - cy) * (j + 0.5 - cy)) - rad);
            blend(p, i, j, rgb, (int)(clamp01(thick / 2 + 0.5 - d) * alpha));
        }
}

static void ellipse(struct pic *p, double cx, double cy, double rx, double ry, unsigned rgb, int alpha)
{
    int i, j, k;
    for (j = (int)(cy - ry - 1); j <= (int)(cy + ry + 1); j++)
        for (i = (int)(cx - rx - 1); i <= (int)(cx + rx + 1); i++) {
            int in = 0;
            for (k = 0; k < 4; k++) {
                double dx = (i + 0.25 + 0.5 * (k & 1) - cx) / rx, dy = (j + 0.25 + 0.5 * (k >> 1) - cy) / ry;
                in += dx * dx + dy * dy <= 1;
            }
            blend(p, i, j, rgb, in * alpha / 4);
        }
}

static void tri(struct pic *p, double x0, double y0, double x1, double y1, double x2, double y2, unsigned rgb, int alpha)
{
    int i, j, k, lx = (int)floor(fmin(x0, fmin(x1, x2))), hx = (int)ceil(fmax(x0, fmax(x1, x2)));
    int ly = (int)floor(fmin(y0, fmin(y1, y2))), hy = (int)ceil(fmax(y0, fmax(y1, y2)));
    double area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
    if (area == 0)
        return;
    for (j = ly; j <= hy; j++)
        for (i = lx; i <= hx; i++) {
            int in = 0;
            for (k = 0; k < 4; k++) {
                double sx = i + 0.25 + 0.5 * (k & 1), sy = j + 0.25 + 0.5 * (k >> 1);
                double a = ((x1 - sx) * (y2 - sy) - (x2 - sx) * (y1 - sy)) / area;
                double b = ((x2 - sx) * (y0 - sy) - (x0 - sx) * (y2 - sy)) / area;
                in += a >= 0 && b >= 0 && 1 - a - b >= 0;
            }
            blend(p, i, j, rgb, in * alpha / 4);
        }
}

static void line(struct pic *p, double x0, double y0, double x1, double y1, unsigned rgb, int alpha)
{
    double dx = x1 - x0, dy = y1 - y0, n = fmax(fabs(dx), fabs(dy)), t;
    int i;
    if (n < 1)
        n = 1;
    for (i = 0; i <= (int)n; i++) {
        double x = x0 + dx * i / n, y = y0 + dy * i / n;
        if (fabs(dx) >= fabs(dy)) {
            t = y - floor(y);
            blend(p, (int)x, (int)floor(y), rgb, (int)((1 - t) * alpha));
            blend(p, (int)x, (int)floor(y) + 1, rgb, (int)(t * alpha));
        } else {
            t = x - floor(x);
            blend(p, (int)floor(x), (int)y, rgb, (int)((1 - t) * alpha));
            blend(p, (int)floor(x) + 1, (int)y, rgb, (int)(t * alpha));
        }
    }
}

/* src into p at (x, y), its corners rounded (r) */
static void paste(struct pic *p, const struct pic *src, int x, int y, int r)
{
    int i, j;
    if (!full)
        r = 0;
    for (j = 0; j < src->h; j++)
        for (i = 0; i < src->w; i++) {
            double d = r ? rr_dist(i + 0.5, j + 0.5, 0, 0, src->w, src->h, r) : -1;
            blend(p, x + i, y + j, src->px[j * src->w + i], (int)(clamp01(0.5 - d) * 256));
        }
}

/* Text into a picture (its glyphs as gui_draw_text draws them anywhere: the surface is the picture's pixels) */
static void pic_text(struct pic *p, int x, int y, const struct gfx_font *f, const char *t, unsigned rgb)
{
    struct gfx_surface s;
    gfx_init(&s, p->px, p->w, p->h, (unsigned)p->w * 4, &gfx_fmt888);
    gui_draw_text(&s, x, y, f, t, rgb);
}

static unsigned rnd_state;
static unsigned rnd(unsigned n)
{
    rnd_state = rnd_state * 1103515245u + 12345u;
    return n ? (rnd_state >> 8) % n : 0;
}

/* ---- covers: a motif each (no game's art) */

enum { M_MOUNTAIN, M_SPACE, M_GRID, M_ISLANDS, M_ROAD, M_ARENA, M_CAVE, M_CIRCUIT, M_SEA, M_MOON, M_DISC };

static void cover(struct pic *p, int motif, unsigned seed)
{
    double w = p->w, h = p->h;
    int i, j;
    rnd_state = seed * 2654435761u + 7;
    switch (motif) {
    case M_MOUNTAIN:                    /* Fall Line: a sky, peaks, a slope of snow, firs, a skier's tracks */
        grad(p, 0, 0, p->w, p->h, 0x2A64C8, 0xB4DCFF);
        tri(p, -0.1 * w, 0.62 * h, 0.3 * w, 0.18 * h, 0.7 * w, 0.62 * h, 0xC4D2E6, 256);
        tri(p, 0.35 * w, 0.62 * h, 0.78 * w, 0.1 * h, 1.2 * w, 0.62 * h, 0xD8E2F0, 256);
        tri(p, 0.22 * w, 0.28 * h, 0.3 * w, 0.18 * h, 0.38 * w, 0.28 * h, 0xFFFFFF, 256);
        tri(p, 0.7 * w, 0.2 * h, 0.78 * w, 0.1 * h, 0.86 * w, 0.2 * h, 0xFFFFFF, 256);
        grad(p, 0, (int)(0.55 * h), p->w, p->h - (int)(0.55 * h), 0xEEF4FF, 0xFFFFFF);
        for (i = 0; i < 14; i++) {
            double x = rnd(1000) / 1000.0 * w, y = (0.6 + rnd(300) / 1000.0) * h, s = (0.05 + rnd(40) / 1000.0) * w;
            tri(p, x - s, y, x, y - 2.2 * s, x + s, y, 0x1E6B3A, 256);
            tri(p, x - 0.8 * s, y - 0.9 * s, x, y - 3 * s, x + 0.8 * s, y - 0.9 * s, 0x2A8048, 256);
        }
        for (j = 0; j < 40; j++)
            blend(p, (int)(0.5 * w + sin(j / 6.0) * 0.12 * w), (int)(0.58 * h + j * 0.008 * h), 0x9DB4D6, 200);
        disc(p, 0.5 * w + sin(40 / 6.0) * 0.12 * w, 0.58 * h + 0.32 * h, 0.025 * w + 1, 0xE0302A, 256);
        break;
    case M_SPACE:                       /* Echoes of the Void: stars, a nebula, a ringed planet */
        grad(p, 0, 0, p->w, p->h, 0x05060F, 0x1C1250);
        for (i = 0; i < 6; i++)
            disc(p, rnd(1000) / 1000.0 * w, rnd(1000) / 1000.0 * h, (0.15 + rnd(200) / 1000.0) * w,
                 i & 1 ? 0x6A2DB8 : 0x1B8FB0, 40);
        for (i = 0; i < (int)(w * h / 90); i++)
            blend(p, (int)rnd((unsigned)p->w), (int)rnd((unsigned)p->h), 0xFFFFFF, 80 + (int)rnd(176));
        disc(p, 0.7 * w, 0.32 * h, 0.2 * w, 0xE07A34, 256);
        disc(p, 0.66 * w, 0.28 * h, 0.14 * w, 0xF4A65A, 160);
        for (j = 0; j < 360; j++) {
            double a = j * M_PI / 180;
            if (sin(a) < 0 && fabs(cos(a)) < 0.55)
                continue;           /* (behind the planet) */
            blend(p, (int)(0.7 * w + cos(a) * 0.34 * w), (int)(0.32 * h + sin(a) * 0.06 * w), 0xF0D6A8, 220);
        }
        break;
    case M_GRID:                        /* Star Patrol: a sunset, a striped sun, a grid to the horizon */
        grad(p, 0, 0, p->w, (int)(0.58 * h), 0x14062E, 0xFF7038);
        disc(p, 0.5 * w, 0.5 * h, 0.26 * w, 0xFFD24A, 256);
        for (j = 0; j < 5; j++)
            fill(p, 0, (int)((0.4 + j * 0.035) * h), p->w, (int)(j * 0.004 * h) + 1,
                 mix(0x14062E, 0xFF7038, (int)((0.4 + j * 0.035) / 0.58 * 256)));
        grad(p, 0, (int)(0.58 * h), p->w, p->h - (int)(0.58 * h), 0x1A0630, 0x2A0B44);
        for (i = 0; i < 9; i++) {
            double y = 0.58 * h + (h * 0.42) * (i * i) / 64.0;
            line(p, 0, y, w, y, 0xFF3DD2, 200);
        }
        for (i = -8; i <= 8; i++)
            line(p, 0.5 * w + i * 0.04 * w, 0.58 * h, 0.5 * w + i * 0.3 * w, h, 0xFF3DD2, 200);
        tri(p, 0.42 * w, 0.32 * h, 0.5 * w, 0.18 * h, 0.58 * w, 0.32 * h, 0xD8E6F0, 256);
        break;
    case M_ISLANDS:                     /* Pilot Islands: a sky, the sea, islands, a small plane */
        grad(p, 0, 0, p->w, (int)(0.48 * h), 0x3AA4F2, 0xD0EEFF);
        grad(p, 0, (int)(0.48 * h), p->w, p->h - (int)(0.48 * h), 0x1A86C4, 0x0A4878);
        ellipse(p, 0.3 * w, 0.62 * h, 0.26 * w, 0.07 * h, 0xF0D9A0, 256);
        ellipse(p, 0.3 * w, 0.615 * h, 0.23 * w, 0.055 * h, 0x3AA655, 256);
        tri(p, 0.18 * w, 0.62 * h, 0.3 * w, 0.48 * h, 0.42 * w, 0.62 * h, 0x2C8A46, 256);
        ellipse(p, 0.78 * w, 0.78 * h, 0.2 * w, 0.06 * h, 0xF0D9A0, 256);
        ellipse(p, 0.78 * w, 0.775 * h, 0.17 * w, 0.045 * h, 0x46B062, 256);
        ellipse(p, 0.7 * w, 0.55 * h, 0.08 * w, 0.02 * h, 0xF0D9A0, 256);
        tri(p, 0.52 * w, 0.24 * h, 0.82 * w, 0.27 * h, 0.52 * w, 0.29 * h, 0xFFFFFF, 256);
        tri(p, 0.62 * w, 0.27 * h, 0.66 * w, 0.18 * h, 0.7 * w, 0.27 * h, 0xF0F4F8, 256);
        tri(p, 0.62 * w, 0.27 * h, 0.66 * w, 0.36 * h, 0.7 * w, 0.27 * h, 0xC8D4E0, 256);
        disc(p, 0.88 * w, 0.13 * h, 0.06 * w, 0xFFF6C8, 230);
        break;
    case M_ROAD:                        /* Fifth Wheel: fields, a road to the horizon, a lorry */
        grad(p, 0, 0, p->w, (int)(0.36 * h), 0x86CEFF, 0xE0F4FF);
        grad(p, 0, (int)(0.36 * h), p->w, p->h - (int)(0.36 * h), 0x62C04E, 0x2E8A3A);
        tri(p, 0.1 * w, h, 0.47 * w, 0.36 * h, 0.9 * w, h, 0x50565C, 256);
        tri(p, 0.47 * w, 0.36 * h, 0.53 * w, 0.36 * h, 0.9 * w, h, 0x50565C, 256);
        for (j = 0; j < 6; j++) {
            double y0 = 0.4 * h + j * j * 0.018 * h, y1 = y0 + 0.02 * h + j * 0.008 * h;
            tri(p, 0.5 * w - 0.004 * w * (j + 1), y0, 0.5 * w + 0.004 * w * (j + 1), y0, 0.5 * w, y1, 0xF4F4E8, 256);
        }
        for (i = 0; i < 10; i++)
            disc(p, (i & 1 ? 0.85 + rnd(120) / 1000.0 : 0.03 + rnd(120) / 1000.0) * w, (0.42 + rnd(500) / 1000.0) * h,
                 (0.03 + rnd(30) / 1000.0) * w, 0x1F6B2A, 256);
        fill(p, (int)(0.36 * w), (int)(0.62 * h), (int)(0.2 * w), (int)(0.2 * h), 0xF2F2F2);
        fill(p, (int)(0.56 * w), (int)(0.7 * h), (int)(0.1 * w), (int)(0.12 * h), 0xE0302A);
        fill(p, (int)(0.58 * w), (int)(0.72 * h), (int)(0.06 * w), (int)(0.04 * h), 0x9CD6FF);
        disc(p, 0.41 * w, 0.83 * h, 0.03 * w, 0x202020, 256);
        disc(p, 0.52 * w, 0.83 * h, 0.03 * w, 0x202020, 256);
        disc(p, 0.62 * w, 0.83 * h, 0.03 * w, 0x202020, 256);
        break;
    case M_ARENA:                       /* Cushion: an arena's walls, a craft on its cushion */
        grad(p, 0, 0, p->w, p->h, 0x08363C, 0x021418);
        for (i = 0; i < 4; i++) {
            struct pic *q = p;
            int m = (int)((0.08 + i * 0.09) * w);
            rrect(q, m, m + (int)(0.1 * h), p->w - 2 * m, p->h - 2 * m - (int)(0.2 * h), 6, 2, 0x22D8E8, 200 - i * 40);
        }
        ellipse(p, 0.5 * w, 0.56 * h, 0.17 * w, 0.075 * h, 0x101418, 256);
        ellipse(p, 0.5 * w, 0.52 * h, 0.15 * w, 0.065 * h, 0xF08A28, 256);
        ellipse(p, 0.5 * w, 0.5 * h, 0.06 * w, 0.03 * h, 0xFFE0A0, 256);
        for (i = 0; i < 3; i++)
            fill(p, (int)((0.2 + i * 0.25) * w), (int)(0.78 * h), (int)(0.08 * w), (int)(0.03 * h), 0xFFD84A);
        break;
    case M_CAVE:                        /* Cave Runner (made up): bricks, gems, a lamp */
        grad(p, 0, 0, p->w, p->h, 0x2E1C10, 0x100804);
        for (j = 0; j < 12; j++)
            for (i = -1; i < 8; i++)
                rrect(p, (int)((i + (j & 1) * 0.5) * w / 6), (int)(j * h / 11), (int)(w / 6) - 2, (int)(h / 11) - 2,
                      2, 0, (j + i) % 3 ? 0x40281A : 0x4C3020, 256);
        disc(p, 0.3 * w, 0.4 * h, 0.22 * w, 0xFFB040, 50);
        disc(p, 0.3 * w, 0.4 * h, 0.05 * w, 0xFFE08A, 256);
        for (i = 0; i < 6; i++) {
            double x = (0.15 + rnd(700) / 1000.0) * w, y = (0.5 + rnd(350) / 1000.0) * h, s = 0.04 * w;
            unsigned c = i & 1 ? 0x40E0FF : 0xFFE040;
            tri(p, x - s, y, x, y - s, x + s, y, c, 256);
            tri(p, x - s, y, x, y + 1.4 * s, x + s, y, mix(c, 0x000000, 70), 256);
        }
        break;
    case M_CIRCUIT:                     /* Robot Factory (made up): traces and a chip */
        grad(p, 0, 0, p->w, p->h, 0x062018, 0x020806);
        for (i = 0; i < 18; i++) {
            double x = rnd(1000) / 1000.0 * w, y = rnd(1000) / 1000.0 * h, x2 = x + (rnd(600) / 1000.0 - 0.3) * w;
            line(p, x, y, x2, y, 0x2EE86F, 170);
            line(p, x2, y, x2, y + (rnd(500) / 1000.0 - 0.25) * h, 0x2EE86F, 170);
            disc(p, x, y, 0.015 * w + 1, 0x7CFFAA, 256);
        }
        fill(p, (int)(0.35 * w), (int)(0.35 * h), (int)(0.3 * w), (int)(0.3 * h), 0x14181C);
        for (i = 0; i < 5; i++) {
            fill(p, (int)((0.37 + i * 0.06) * w), (int)(0.31 * h), (int)(0.02 * w) + 1, (int)(0.04 * h), 0xC8CCD0);
            fill(p, (int)((0.37 + i * 0.06) * w), (int)(0.65 * h), (int)(0.02 * w) + 1, (int)(0.04 * h), 0xC8CCD0);
        }
        break;
    case M_SEA:                         /* Deep Dive (made up): light from above, bubbles, a submarine */
        grad(p, 0, 0, p->w, p->h, 0x0C6CAC, 0x021A30);
        for (i = 0; i < 4; i++)
            tri(p, (0.1 + i * 0.25) * w, 0, (0.2 + i * 0.25) * w, 0, (0.05 + i * 0.3) * w, h, 0xFFFFFF, 22);
        for (i = 0; i < 12; i++)
            ring(p, rnd(1000) / 1000.0 * w, rnd(1000) / 1000.0 * h, (0.01 + rnd(30) / 1000.0) * w + 1, 1, 0xBFEFFF, 180);
        ellipse(p, 0.52 * w, 0.62 * h, 0.26 * w, 0.08 * h, 0xF2C230, 256);
        fill(p, (int)(0.46 * w), (int)(0.5 * h), (int)(0.1 * w), (int)(0.07 * h), 0xF2C230);
        for (i = 0; i < 3; i++)
            disc(p, (0.4 + i * 0.1) * w, 0.62 * h, 0.022 * w + 1, 0x1C4C70, 256);
        break;
    case M_MOON:                        /* Moon Base (made up): a grey world, craters, a dome, the Earth */
        grad(p, 0, 0, p->w, p->h, 0x000000, 0x1C2230);
        for (i = 0; i < (int)(w * h / 120); i++)
            blend(p, (int)rnd((unsigned)p->w), (int)rnd((unsigned)(p->h / 2)), 0xFFFFFF, 60 + (int)rnd(196));
        disc(p, 0.5 * w, 1.55 * h, 1.0 * h, 0x8A909A, 256);
        for (i = 0; i < 6; i++)
            ellipse(p, (0.1 + rnd(800) / 1000.0) * w, (0.66 + rnd(280) / 1000.0) * h, (0.03 + rnd(50) / 1000.0) * w,
                    (0.012 + rnd(20) / 1000.0) * w, 0x6A707A, 256);
        disc(p, 0.62 * w, 0.62 * h, 0.13 * w, 0x7FE0FF, 120);
        disc(p, 0.8 * w, 0.2 * h, 0.09 * w, 0x2C7FD8, 256);
        disc(p, 0.78 * w, 0.18 * h, 0.04 * w, 0x3CB05A, 256);
        break;
    case M_DISC:                        /* Add a game I own: a disc */
        grad(p, 0, 0, p->w, p->h, 0x252C33, 0x14181C);
        disc(p, 0.5 * w, 0.46 * h, 0.3 * fmin(w, h * 1.4), 0xC8D2DC, 256);
        for (i = 0; i < 5; i++)
            ring(p, 0.5 * w, 0.46 * h, (0.1 + i * 0.04) * fmin(w, h * 1.4), 2,
                 (unsigned[]){ 0xFF6A6A, 0xFFD24A, 0x6AFF8A, 0x6AC8FF, 0xC86AFF }[i], 90);
        disc(p, 0.5 * w, 0.46 * h, 0.06 * fmin(w, h * 1.4), 0x14181C, 256);
        disc(p, 0.8 * w, 0.22 * h, 0.09 * fmin(w, h * 1.4), 0x2EE86F, 256);
        fill(p, (int)(0.8 * w - 0.05 * fmin(w, h * 1.4)), (int)(0.22 * h) - 1, (int)(0.1 * fmin(w, h * 1.4)), 3,
             0x0B0E10);
        fill(p, (int)(0.8 * w) - 1, (int)(0.22 * h - 0.05 * fmin(w, h * 1.4)), 3, (int)(0.1 * fmin(w, h * 1.4)),
             0x0B0E10);
        break;
    }
}

/* ---- the made-up data */

struct game {
    const char *title;
    int motif;
    const char *badge;                  /* the Store's: FREE, INSTALLED, DOWNLOAD, IMPORT */
};

/* The Library's carousel (the focus in its middle) and its Quick Launch row: GLOS's own games and ports, and
   made-up titles for the games a user brings from their own disks. */
static const struct game shelf[] = {
    { "Star Patrol", M_GRID, 0 }, { "Cushion", M_ARENA, 0 }, { "Echoes of the Void", M_SPACE, 0 },
    { "Fall Line", M_MOUNTAIN, 0 }, { "Fifth Wheel", M_ROAD, 0 }, { "Pilot Islands", M_ISLANDS, 0 },
    { "Cave Runner", M_CAVE, 0 } };
#define FOCUS 3
static const struct game quick[] = {
    { "Cave Runner", M_CAVE, 0 }, { "Moon Base", M_MOON, 0 }, { "Robot Factory", M_CIRCUIT, 0 },
    { "Deep Dive", M_SEA, 0 }, { "Star Patrol", M_GRID, 0 } };

/* The Store's rows: free first (the owner's decision 2): GLOS's own, ports, freeware and shareware; a game the user
   owns brought in from its disks. No prices: paying is a later step (D7). */
static const struct game row_new[] = {
    { "Fifth Wheel", M_ROAD, "FREE" }, { "Echoes of the Void", M_SPACE, "FREE" }, { "Cushion", M_ARENA, "INSTALLED" },
    { "Fall Line", M_MOUNTAIN, "INSTALLED" }, { "Star Patrol", M_GRID, "FREE" } };
static const struct game row_archive[] = {
    { "Cave Runner", M_CAVE, "DOWNLOAD" }, { "Moon Base", M_MOON, "DOWNLOAD" }, { "Add a game I own", M_DISC, "IMPORT" },
    { "Robot Factory", M_CIRCUIT, "DOWNLOAD" }, { "Deep Dive", M_SEA, "DOWNLOAD" } };

/* ---- canvases: the ground under them (the screen's picture, or a colour), drawn into, then out */

static struct pic ground_of(struct gui_widget *w, unsigned base)
{
    struct pic p = pic_new(w->r.w, w->r.h, base == GFX_NONE ? L.ground : base);
    int i, j;
    if (base == GFX_NONE && bg)
        for (j = 0; j < p.h; j++)
            for (i = 0; i < p.w; i++) {
                int x = w->r.x + i, y = w->r.y + j;
                if (x >= 0 && y >= 0 && x < W && y < H)
                    p.px[j * p.w + i] = bg[y * W + x];
            }
    return p;
}

static void out(struct gfx_surface *s, struct gui_widget *w, struct pic *p)
{
    gfx_image(s, w->r.x, w->r.y, p->px, p->w, p->h, p->w);
    free(p->px);
}

/* The title on a cover: bold, white, its words broken over two lines at most, from the bottom up. */
static void cover_title(struct gfx_surface *s, int x, int y, int w, const struct gfx_font *f, const char *t, int upper)
{
    char buf[64], l1[64], l2[64];
    int i, n = 0, best = -1;
    snprintf(buf, sizeof buf, "%s", t);
    if (upper)
        for (i = 0; buf[i]; i++)
            if (buf[i] >= 'a' && buf[i] <= 'z')
                buf[i] -= 32;
    if (gui_text_w(f, buf) <= w) {
        gui_draw_text(s, x, y - f->height, f, buf, 0xFFFFFF);
        return;
    }
    for (i = 0; buf[i]; i++)            /* (the space whose lines fit and are the most even) */
        if (buf[i] == ' ') {
            int w1, w2;
            memcpy(l1, buf, (size_t)i);
            l1[i] = 0;
            w1 = gui_text_w(f, l1), w2 = gui_text_w(f, buf + i + 1);
            if (w1 <= w && (w2 <= w || best < 0) && (best < 0 || (w1 > w2 ? w1 : w2) < n))
                best = i, n = w1 > w2 ? w1 : w2;
        }
    if (best < 0) {
        gui_text_fit(s, x, y - f->height, w, f, buf, 0xFFFFFF);
        return;
    }
    memcpy(l1, buf, (size_t)best);
    l1[best] = 0;
    snprintf(l2, sizeof l2, "%s", buf + best + 1);
    n = f->height;
    gui_draw_text(s, x, y - 2 * n, f, l1, 0xFFFFFF);
    gui_text_fit(s, x, y - n, w, f, l2, 0xFFFFFF);
}

/* A card: its panel, its cover, the shade under its title; the focus's frame, corner marks and glow. */
static void card(struct pic *p, int x, int y, int w, int h, int pad, const struct game *g, int focused)
{
    struct pic c = pic_new(w - 2 * pad, h - 2 * pad, 0);
    int r = S(12);
    if (focused) {
        glow(p, x, y, w, h, r, S(26), L.green, 150);
        rrect(p, x, y, w, h, r, 0, L.panel, 256);
        rrect(p, x, y, w, h, r, S(3) < 2 ? 2 : S(3), L.green, 256);
        {                               /* the corner marks (amber): outside the frame */
            int m = S(9), a = S(26), t = S(3) < 2 ? 2 : S(3);
            fill(p, x - m, y - m, a, t, L.amber), fill(p, x - m, y - m, t, a, L.amber);
            fill(p, x + w + m - a, y - m, a, t, L.amber), fill(p, x + w + m - t, y - m, t, a, L.amber);
            fill(p, x - m, y + h + m - t, a, t, L.amber), fill(p, x - m, y + h + m - a, t, a, L.amber);
            fill(p, x + w + m - a, y + h + m - t, a, t, L.amber), fill(p, x + w + m - t, y + h + m - a, t, a, L.amber);
        }
    } else {
        rrect(p, x, y, w, h, r, 0, L.panel, 256);
        rrect(p, x, y, w, h, r, 1, L.line, 256);
    }
    cover(&c, g->motif, (unsigned)(g->title[0] * 31 + g->title[1]));
    paste(p, &c, x + pad, y + pad, r - pad / 2 > 2 ? r - pad / 2 : 2);
    free(c.px);
}

/* (The shade under a title: drawn over the pasted cover, the full look a gradient, the flat a band.) */
static void title_shade(struct pic *p, int x, int y, int w, int h)
{
    int j, i;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            blend(p, x + i, y + j, 0x000000, full ? 210 * j / h : (j > h / 2 ? 256 : 0));
}

/* ---- the Library's carousel (stand-in for the plan's shelf widget: the cards in a row, the focused one larger and
   framed, the row scrolled to keep it in the middle) */

static struct gui_widget *carousel;
static int car_card_w, car_card_h, car_focus_w, car_focus_h, car_gap, car_margin;

static void car_place(int i, int *x, int *y, int *w, int *h)
{
    int cx = W / 2, d = i - FOCUS, k;
    *y = car_margin;
    if (!d) {
        *w = car_focus_w, *h = car_focus_h, *x = cx - car_focus_w / 2;
        return;
    }
    *w = car_card_w, *h = car_card_h, *y = car_margin + (car_focus_h - car_card_h) / 2;
    if (d > 0) {
        *x = cx + car_focus_w / 2 + car_gap;
        for (k = 1; k < d; k++)
            *x += car_card_w + car_gap;
    } else {
        *x = cx - car_focus_w / 2 - car_gap - car_card_w;
        for (k = -1; k > d; k--)
            *x -= car_card_w + car_gap;
    }
}

static void car_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct pic p = ground_of(w, GFX_NONE);
    const struct gfx_font *fs = font(FS(17, 11), 1), *ff = font(FS(24, 13), 1);
    int i, x, y, cw, ch, pad = S(7) < 3 ? 3 : S(7);
    for (i = 0; i < (int)(sizeof shelf / sizeof shelf[0]); i++) {
        if (i == FOCUS)
            continue;
        car_place(i, &x, &y, &cw, &ch);
        card(&p, x, y, cw, ch, pad, &shelf[i], 0);
        title_shade(&p, x + pad, y + ch - pad - ch * 2 / 5, cw - 2 * pad, ch * 2 / 5);
    }
    car_place(FOCUS, &x, &y, &cw, &ch);
    card(&p, x, y, cw, ch, pad, &shelf[FOCUS], 1);
    title_shade(&p, x + pad, y + ch - pad - ch * 2 / 5, cw - 2 * pad, ch * 2 / 5);
    out(s, w, &p);
    for (i = 0; i < (int)(sizeof shelf / sizeof shelf[0]); i++) {
        const struct gfx_font *f = i == FOCUS ? ff : fs;
        car_place(i, &x, &y, &cw, &ch);
        cover_title(s, w->r.x + x + pad + S(12), w->r.y + y + ch - pad - S(12), cw - 2 * pad - S(20), f,
                    shelf[i].title, 1);
    }
}

static int car_event(struct gui_widget *w, struct gui_ev *e) { return 0; }

/* ---- the Store's rows (the same widget, landscape tiles, a badge each) */

static int tile_w, tile_h, tile_gap, tile_margin;

static void row_draw(struct gui_widget *w, struct gfx_surface *s)
{
    const struct game *row = w->id ? row_archive : row_new;
    int n = 5, i, x, y = tile_margin, r = S(10), focus = w->id == 0 ? 0 : -1;
    const struct gfx_font *ft = font(FS(15, 11), 1), *fb = font(FS(13, 11), 1);
    struct pic p = ground_of(w, GFX_NONE);
    int bw[5], bh = fb->height + S(8), top = W < 800;  /* (a small screen's badge at the top: the title has the width) */
    for (i = 0; i < n; i++) {
        struct pic c = pic_new(tile_w, tile_h, 0);
        unsigned col = !strcmp(row[i].badge, "INSTALLED") ? L.white : !strcmp(row[i].badge, "IMPORT") ? L.amber : L.green;
        x = S(36) + i * (tile_w + tile_gap);
        if (i == focus)
            glow(&p, x, y, tile_w, tile_h, r, S(14), L.green, 150);
        cover(&c, row[i].motif, (unsigned)(row[i].title[0] * 31 + row[i].title[1]));
        paste(&p, &c, x, y, r);
        free(c.px);
        title_shade(&p, x, y + tile_h / 2, tile_w, tile_h / 2);
        rrect(&p, x, y, tile_w, tile_h, r, i == focus ? (S(3) < 2 ? 2 : S(3)) : 1, i == focus ? L.green : L.line, 256);
        bw[i] = gui_text_w(fb, row[i].badge) + S(16);
        rrect(&p, x + tile_w - bw[i] - S(10), top ? y + S(10) : y + tile_h - bh - S(10), bw[i], bh, S(5), 0, col, 256);
    }
    out(s, w, &p);
    for (i = 0; i < n; i++) {
        x = w->r.x + S(36) + i * (tile_w + tile_gap);
        cover_title(s, x + S(12), w->r.y + y + tile_h - S(12) - (bh - ft->height) / 2,
                    top ? tile_w - S(24) : tile_w - bw[i] - S(30), ft, row[i].title, 1);
        gui_draw_text(s, x + tile_w - bw[i] - S(10) + S(8),
                      w->r.y + (top ? y + S(10) : y + tile_h - bh - S(10)) + (bh - fb->height) / 2, fb, row[i].badge,
                      L.ink);
    }
}

static int row_event(struct gui_widget *w, struct gui_ev *e) { return 0; }

/* ---- the Store's hero picture (its art: a canvas; the panel, its text and buttons: the toolkit's) */

static void hero_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct pic p = pic_new(w->r.w, w->r.h, L.panel), c = pic_new(w->r.w, w->r.h, 0);
    int i, j;
    cover(&c, M_ISLANDS, 77);
    for (j = 0; j < c.h; j++)           /* (its left edge into the panel: the full look fades, the flat cuts) */
        for (i = 0; i < c.w; i++) {
            int a = full ? (i < c.w / 3 ? 256 * i / (c.w / 3) : 256) : 256;
            blend(&p, i, j, c.px[j * c.w + i], a);
        }
    free(c.px);
    out(s, w, &p);
}

/* ---- the wordmark (the full look's glow: a canvas; the flat look's: a label) */

static void mark_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct pic p = ground_of(w, GFX_NONE), m = pic_new(w->r.w, w->r.h, 0), b = pic_new(w->r.w, w->r.h, 0);
    const struct gfx_font *f = font(FS(40, 20), 1);
    int x = S(4), y = (w->r.h - f->height) / 2, i, j, k, rad = S(6) < 2 ? 2 : S(6);
    pic_text(&m, x, y, f, "GLOS", 0xFFFFFF);
    for (k = 0; k < 2; k++) {           /* (a box blur, twice: across, then down) */
        for (j = 0; j < m.h; j++)
            for (i = 0; i < m.w; i++) {
                int sum = 0, n = 0, d;
                for (d = -rad; d <= rad; d++) {
                    int xx = k ? i : i + d, yy = k ? j + d : j;
                    if (xx >= 0 && yy >= 0 && xx < m.w && yy < m.h)
                        sum += (int)(m.px[yy * m.w + xx] & 255);
                    n++;
                }
                b.px[j * m.w + i] = (unsigned)(sum / n);
            }
        memcpy(m.px, b.px, (size_t)m.w * m.h * sizeof *m.px);
    }
    for (j = 0; j < p.h; j++)
        for (i = 0; i < p.w; i++)
            blend(&p, i, j, L.green, (int)(m.px[j * p.w + i] & 255) * 3 / 4);
    free(m.px);
    free(b.px);
    out(s, w, &p);
    gui_draw_text(s, w->r.x + x + S(3), w->r.y + y + S(3), f, "GLOS", 0x0C3A1E);  /* (its depth) */
    gui_draw_text(s, w->r.x + x, w->r.y + y, f, "GLOS", 0xF2FFF6);
}

/* ---- icons: the pad (connected), the network, the pad's buttons, a status dot */

static void pad_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct pic p = ground_of(w, GFX_NONE);
    double cw = w->r.w, ch = w->r.h, bx = cw * 0.08, by = ch * 0.3, bw = cw * 0.72, bh = ch * 0.42;
    rrect(&p, (int)bx, (int)by, (int)bw, (int)bh, (int)(bh / 2), 0, L.green, 256);
    disc(&p, bx + bw * 0.18, by + bh * 0.95, bh * 0.38, L.green, 256);
    disc(&p, bx + bw * 0.82, by + bh * 0.95, bh * 0.38, L.green, 256);
    fill(&p, (int)(bx + bw * 0.14), (int)(by + bh * 0.42), (int)(bw * 0.16), (int)(bh * 0.16) + 1, L.ground);
    fill(&p, (int)(bx + bw * 0.2), (int)(by + bh * 0.22), (int)(bh * 0.16) + 1, (int)(bw * 0.16), L.ground);
    disc(&p, bx + bw * 0.72, by + bh * 0.38, bh * 0.1 + 0.6, L.ground, 256);
    disc(&p, bx + bw * 0.82, by + bh * 0.58, bh * 0.1 + 0.6, L.ground, 256);
    {                                   /* (connected: two arcs at its top right) */
        int i, k;
        for (k = 1; k <= 2; k++)
            for (i = -40; i <= 40; i++) {
                double a = (i - 45) * M_PI / 180, rr = ch * 0.17 * k;
                blend(&p, (int)(cw * 0.8 + cos(a) * rr), (int)(ch * 0.3 + sin(a) * rr), L.green, 256);
                blend(&p, (int)(cw * 0.8 + cos(a) * rr) + 1, (int)(ch * 0.3 + sin(a) * rr), L.green, 200);
            }
    }
    out(s, w, &p);
}

static void net_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct pic p = ground_of(w, GFX_NONE);
    double cx = w->r.w / 2.0, cy = w->r.h * 0.78, u = w->r.h * 0.2;
    int i, j, k;
    for (j = 0; j < p.h; j++)
        for (i = 0; i < p.w; i++) {
            double dx = i + 0.5 - cx, dy = j + 0.5 - cy, d = sqrt(dx * dx + dy * dy);
            if (dy > 0 || fabs(dx) > -dy)
                continue;           /* (the quarter above, a right angle wide) */
            for (k = 1; k <= 3; k++)
                blend(&p, i, j, L.text, (int)(clamp01(u * 0.28 + 0.5 - fabs(d - k * u)) * 256));
        }
    disc(&p, cx, cy, u * 0.32, L.text, 256);
    out(s, w, &p);
}

/* A pad's button as the footer says it: a ring in its colour, its letter in it, then (a label after) */
struct hint {
    const char *letter;
    unsigned rgb;
};
static struct hint hints_lib[] = { { "A", 0 }, { "X", 0 }, { "B", 0 } };

static void hint_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct hint *h = w->user;
    struct pic p = ground_of(w, GFX_NONE);
    const struct gfx_font *f = font(FS(15, 11), 1);
    double r = fmin(w->r.w, w->r.h) / 2.0 - 1;
    ring(&p, w->r.w / 2.0, w->r.h / 2.0, r - 1, S(2) < 1 ? 1 : S(2), h->rgb, 256);
    out(s, w, &p);
    gui_draw_text(s, w->r.x + (w->r.w - gui_text_w(f, h->letter)) / 2 + 1, w->r.y + (w->r.h - f->height) / 2, f,
                  h->letter, h->rgb);
}

/* A button's picture (clear pixels: GFX_NONE's top bit): the pad's A in a dark disc; a status dot. Made against the
   button's face, so smoothed edges blend into it. */
static unsigned *button_pic(int side, unsigned face, unsigned ring_rgb, const char *letter, unsigned ink)
{
    struct pic p = pic_new(side, side, face);
    int i;
    disc(&p, side / 2.0, side / 2.0, side / 2.0 - 0.5, ring_rgb, 256);
    if (letter) {
        const struct gfx_font *f = font(side * 2 / 3 < 9 ? 9 : side * 2 / 3, 1);
        pic_text(&p, (side - gui_text_w(f, letter)) / 2 + 1, (side - f->height) / 2, f, letter, ink);
    }
    for (i = 0; i < side * side; i++)   /* (outside the disc: clear) */
        if (sqrt(((i % side) + 0.5 - side / 2.0) * ((i % side) + 0.5 - side / 2.0)
                 + ((i / side) + 0.5 - side / 2.0) * ((i / side) + 0.5 - side / 2.0)) > side / 2.0 + 0.5)
            p.px[i] = GFX_NONE;
    return p.px;
}

static void rule_draw(struct gui_widget *w, struct gfx_surface *s)
{
    gfx_fill(s, w->r.x, w->r.y, w->r.w, w->r.h, L.line);
}

/* ---- the toolkit's widgets, styled */

static struct gui_style *btn_style(unsigned face, unsigned text, unsigned edge, int px, int bold, int padx, int pady)
{
    struct gui_style *s = gui_style_new();
    if (!s)
        abort();
    gui_style_colour(s, GLOS_ROLE_FACE, face);
    gui_style_colour(s, GLOS_ROLE_FACE_TEXT, text);
    gui_style_colour(s, GLOS_ROLE_LINE, edge);
    gui_style_font(s, GUI_FAMILY_SANS | (bold ? GUI_FS_BOLD : 0), px);
    gui_style_button(s, GUI_BTN_FLAT, full ? GUI_SHAPE_ROUNDED : GUI_SHAPE_RECT, GUI_PLACE_BESIDE);
    gui_style_padding(s, padx, pady, padx, pady);
    return s;
}

static struct gui_widget *button(struct gui_widget *parent, const char *text, struct gui_style *s)
{
    struct gui_widget *b = gui_button(parent, text, NULL, 0);
    gui_set_style(b, s);
    gui_style_unref(s);
    return b;
}

static struct gui_widget *label(struct gui_widget *parent, const char *text, int px, int bold, unsigned rgb, int align)
{
    struct gui_widget *l = gui_label(parent, text);
    gui_label_style(l, font(px, bold), rgb, align);
    return l;
}

/* w in the middle of an hbox's height */
static struct gui_widget *middle(struct gui_widget *hbox)
{
    struct gui_widget *v = gui_vbox(hbox, 0, 0);
    gui_space(v, 0, 0);
    return v;
}

static void end_middle(struct gui_widget *v) { gui_space(v, 0, 0); }

/* The tab strip: five flat buttons in a box, the screen's own chosen (its text amber, edged) */
static void tabs(struct gui_widget *parent, int chosen)
{
    static const char *const names[] = { "Library", "Store", "Hardware", "Controllers", "System" };
    struct gui_widget *v = middle(parent), *strip = gui_hbox(v, 0, 0);
    struct gui_style *ss = gui_style_new();
    int i, px = FS(16, 11), padx = W < 800 ? 0 : S(12);   /* (a button is 5 lines of its text wide at least) */
    gui_style_colour(ss, GLOS_ROLE_FACE, L.panel);
    gui_style_colour(ss, GLOS_ROLE_LINE, L.line);
    gui_style_border(ss, GUI_BORDER_LINE);
    gui_style_padding(ss, S(3), S(3), S(3), S(3));
    gui_set_style(strip, ss);
    gui_style_unref(ss);
    for (i = 0; i < 5; i++) {
        if (i == chosen)
            button(strip, names[i], btn_style(full ? 0x3A2E14 : 0x333333, L.amber, L.amber, px, 1, padx, S(6)));
        else
            button(strip, names[i], btn_style(L.panel, L.dim, L.panel, px, 1, padx, S(6)));
    }
    end_middle(v);
}

static void header(struct gui_widget *root, int chosen)
{
    struct gui_widget *h, *v;
    gui_space(root, 0, S(18));
    h = gui_hbox(root, 0, 0);
    gui_space(h, S(36), 0);
    if (full) {
        const struct gfx_font *f = font(FS(40, 20), 1);
        gui_canvas(h, gui_text_w(f, "GLOS") + S(16), f->height + S(18), mark_draw, NULL);
    } else
        label(h, "GLOS", FS(40, 20), 1, L.green, -1);
    gui_space(h, 0, 0);
    tabs(h, chosen);
    gui_space(h, 0, 0);
    v = middle(h);
    gui_canvas(v, S(40), S(30), pad_draw, NULL);
    end_middle(v);
    gui_space(h, S(14), 0);
    v = middle(h);
    gui_canvas(v, S(28), S(28), net_draw, NULL);
    end_middle(v);
    gui_space(h, S(14), 0);
    label(h, "22:42", FS(22, 12), 1, L.text, 1);
    gui_space(h, S(36), 0);
}

/* The footer: the pad's buttons and what they do here; the PC's processor and sound card */
static void footer(struct gui_widget *root, const char *const *says)
{
    struct gui_widget *f, *v;
    static const char *const cpu[3] = { "CPU: 486DX2 66 MHz", "CPU: Pentium II 350 MHz", "CPU: Pentium III 1.4 GHz" };
    static const char *const audio[3] = { "AUDIO: Sound Blaster 16", "AUDIO: Sound Blaster 16",
                                          "AUDIO: Ensoniq AudioPCI" };
    int i, which = bpp == 8 ? 0 : bpp == 16 ? 1 : 2, side = FS(26, 15), dot = FS(10, 7);
    gui_canvas(root, W, 1, rule_draw, NULL);
    gui_space(root, 0, S(10));
    f = gui_hbox(root, 0, 0);
    gui_space(root, 0, S(10));
    gui_space(f, S(36), 0);
    hints_lib[0].rgb = L.green, hints_lib[1].rgb = L.blue, hints_lib[2].rgb = L.red;
    for (i = 0; i < 3; i++) {
        struct gui_widget *c;
        v = middle(f);
        c = gui_canvas(v, side, side, hint_draw, NULL);
        c->user = &hints_lib[i];
        end_middle(v);
        gui_space(f, S(9), 0);
        label(f, says[i], FS(19, 11), 0, L.text, -1);
        gui_space(f, S(30), 0);
    }
    gui_space(f, 0, 0);
    for (i = 0; i < 2; i++) {
        struct gui_style *s = btn_style(full ? 0x161B20 : 0x000000, L.text, L.line, FS(15, 11), i == 1, S(14), S(5));
        unsigned *pic = button_pic(dot, full ? 0x161B20 : 0x000000, L.green, NULL, 0);
        gui_style_button_pictures(s, pic, NULL, NULL, NULL, dot, dot);
        v = middle(f);
        button(v, i ? audio[which] : cpu[which], s);
        end_middle(v);
        gui_space(f, S(14), 0);
    }
    gui_space(f, S(22), 0);
}

/* A coloured chip (a hardware tag): a flat button, not taken by the keyboard */
static void chip(struct gui_widget *parent, const char *text, unsigned face, unsigned ink)
{
    button(parent, text, btn_style(face, ink, full ? mix(face, 0xFFFFFF, 60) : face, FS(14, 11), 1, S(11), S(4)));
}

/* ---- the screens */

static void library(struct gui_widget *root)
{
    struct gui_widget *h;
    int i;
    struct gui_style *ps;
    unsigned *apic;
    int aside = FS(26, 15);
    static const char *const says[] = { "Launch", "Config", "Back" };
    header(root, 0);
    gui_space(root, 0, S(14));
    car_focus_w = S(206), car_focus_h = S(292), car_card_w = S(150), car_card_h = S(214), car_gap = S(24);
    car_margin = S(18);
    carousel = gui_canvas(root, W, car_focus_h + 2 * car_margin, car_draw, car_event);
    /* Play: a flat rounded button, green, the pad's A beside its text */
    h = gui_hbox(root, 0, 0);
    gui_space(h, 0, 0);
    ps = btn_style(L.green, L.ink, L.green, FS(22, 12), 1, S(28), S(9));
    apic = button_pic(aside, L.green, L.ink, "A", L.green);
    gui_style_button_pictures(ps, apic, NULL, NULL, NULL, aside, aside);
    button(h, "PLAY NATIVE", ps);
    gui_space(h, 0, 0);
    gui_space(root, 0, S(16));
    /* the hardware it was made for (the catalogue's tags) */
    h = gui_hbox(root, S(10), 0);
    gui_space(h, 0, 0);
    chip(h, "GLOS NATIVE", full ? 0x1E5C34 : 0x336633, L.green);
    chip(h, "VGA 640x480", L.amber, L.ink);
    chip(h, "SOUND BLASTER", L.cyan, L.ink);
    chip(h, "486 OR BETTER", L.white, L.ink);
    chip(h, "32-BIT", L.dark, L.text);
    gui_space(h, 0, 0);
    gui_space(root, 0, S(12));
    h = gui_hbox(root, 0, 0);
    gui_space(h, 0, 0);
    label(h, "GLOS's own  \xE2\x80\xA2  Sports / Skiing  \xE2\x80\xA2  A GLOS app, full screen  \xE2\x80\xA2  "
          "Played 3 h 20 min", FS(17, 11), 0, L.dim, 0);
    gui_space(h, 0, 0);
    gui_space(root, 0, 0);
    /* Quick Launch: the games played last, flat tiles with their covers' small copies beside their titles */
    h = gui_hbox(root, 0, 0);
    gui_space(h, S(36), 0);
    label(h, "QUICK LAUNCH", FS(15, 11), 1, L.dim, -1);
    gui_space(root, 0, S(10));
    h = gui_hbox(root, S(16), 0);
    gui_space(h, S(20), 0);
    for (i = 0; i < (int)(sizeof quick / sizeof quick[0]); i++) {
        int side = S(48);
        struct pic c = pic_new(side, side, 0);
        struct gui_style *s = btn_style(L.panel, L.text, L.line, FS(17, 11), 1, S(10), S(8));
        struct gui_widget *b;
        cover(&c, quick[i].motif, (unsigned)(quick[i].title[0] * 31 + quick[i].title[1]));
        gui_style_button_pictures(s, c.px, NULL, NULL, NULL, side, side);
        b = button(h, quick[i].title, s);
        gui_size(b, S(222), S(66));
    }
    gui_space(root, 0, S(18));
    footer(root, says);
    gui_focus(carousel);
}

static void store_screen(struct gui_widget *root)
{
    struct gui_widget *hero, *left, *h, *v, *c;
    struct gui_style *hs, *ps;
    unsigned *apic;
    int aside = FS(24, 15);
    static const char *const says[] = { "Select", "Preview", "Back" };
    header(root, 1);
    gui_space(root, 0, S(12));
    /* the featured game: a panel (a styled box) with its text and buttons, and its picture */
    h = gui_hbox(root, 0, 0);
    gui_space(h, S(36), 0);
    hero = gui_hbox(h, 0, 0);
    gui_grow(hero, 1);
    gui_space(h, S(36), 0);
    hs = gui_style_new();
    gui_style_colour(hs, GLOS_ROLE_FACE, L.panel);
    gui_style_colour(hs, GLOS_ROLE_LINE, L.line);
    gui_style_border(hs, GUI_BORDER_LINE);
    gui_set_style(hero, hs);
    gui_style_unref(hs);
    left = gui_vbox(hero, 0, 0);
    gui_space(left, 0, S(16));
    gui_space(left, 0, 0);
    v = gui_hbox(left, 0, 0);
    gui_space(v, S(30), 0);
    label(v, "PILOT ISLANDS", FS(40, 18), 1, L.text, -1);
    gui_space(left, 0, S(6));
    v = gui_hbox(left, 0, 0);
    gui_space(v, S(32), 0);
    label(v, "An open-world flight game  \xE2\x80\xA2  Made for DOS-GL and GLOS", FS(17, 11), 0, L.dim, -1);
    gui_space(left, 0, S(14));
    v = gui_hbox(left, S(8), 0);
    gui_space(v, S(32 - 8), 0);
    chip(v, "GLOS NATIVE", full ? 0x1E5C34 : 0x336633, L.green);
    chip(v, "DOS-GL 3D", L.amber, L.ink);
    chip(v, "SB16", L.cyan, L.ink);
    chip(v, "REAL x86", L.dark, L.text);
    gui_space(left, 0, S(18));
    v = gui_hbox(left, 0, 0);
    gui_space(v, S(32), 0);
    ps = btn_style(L.green, L.ink, L.green, FS(21, 12), 1, S(26), S(9));
    apic = button_pic(aside, L.green, L.ink, "A", L.green);
    gui_style_button_pictures(ps, apic, NULL, NULL, NULL, aside, aside);
    button(v, "GET  \xE2\x80\xA2  FREE", ps);
    if (H >= 600) {                     /* (a small screen leaves the line about its program to the game's page) */
        gui_space(left, 0, S(16));
        v = gui_hbox(left, 0, 0);
        gui_space(v, S(32), 0);
        label(v, "32-bit DOS program (DJGPP)  \xE2\x80\xA2  Pentium II and a Matrox G200 or better", FS(15, 11), 0,
              L.dim, -1);
    }
    gui_space(left, 0, 0);
    gui_space(left, 0, S(16));
    gui_space(hero, S(24), 0);
    gui_grow(gui_canvas(hero, S(300), S(232), hero_draw, NULL), 1);
    gui_space(root, 0, S(16));
    /* the rows */
    tile_w = S(206), tile_h = S(118), tile_gap = S(16), tile_margin = S(14);
    h = gui_hbox(root, 0, 0);
    gui_space(h, S(36), 0);
    label(h, "NEW FOR GLOS && DOS", FS(15, 11), 1, L.dim, -1);
    gui_space(root, 0, S(2));
    c = gui_canvas(root, W, tile_h + 2 * tile_margin, row_draw, row_event);
    c->id = 0;
    gui_focus(c);
    gui_space(root, 0, S(6));
    h = gui_hbox(root, 0, 0);
    gui_space(h, S(36), 0);
    label(h, "CLASSIC DOS ARCHIVE", FS(15, 11), 1, L.dim, -1);
    gui_space(root, 0, S(2));
    c = gui_canvas(root, W, tile_h + 2 * tile_margin, row_draw, row_event);
    c->id = 1;
    gui_space(root, 0, 0);
    footer(root, says);
}

/* The ground: the full look's picture (a dark gradient, a faint grid in the top left corner, a few lines across as a
   circuit board's), or the flat look's colour. */
static void ground(struct gui_widget *root)
{
    struct gui_style *s = gui_style_new();
    gui_style_colour(s, GLOS_ROLE_FACE, L.ground);
    if (full) {
        struct pic p = pic_new(W, H, 0);
        int i, j, step = S(22) < 8 ? 8 : S(22);
        for (j = 0; j < H; j++)
            for (i = 0; i < W; i++)
                p.px[j * W + i] = mix(mix(0x161B20, 0x0C0F12, j * 256 / H), 0x1E1A10,
                                      i < W / 3 && j > H / 2 ? (W / 3 - i) * (j - H / 2) * 70 / (W / 3 * (H / 2)) : 0);
        for (j = 0; j < S(200); j += step)
            for (i = 0; i < S(420); i++)
                blend(&p, i, j, 0x2EE86F, 18 * (S(420) - i) / S(420) * (S(200) - j) / S(200));
        for (i = 0; i < S(420); i += step)
            for (j = 0; j < S(200); j++)
                blend(&p, i, j, 0x2EE86F, 18 * (S(420) - i) / S(420) * (S(200) - j) / S(200));
        line(&p, 0, S(250), S(330), S(250), 0x8A7A40, 60);
        line(&p, S(330), S(250), S(390), S(200), 0x8A7A40, 60);
        line(&p, S(390), S(200), S(560), S(200), 0x8A7A40, 60);
        disc(&p, S(560), S(200), S(3), 0x8A7A40, 90);
        line(&p, W, S(270), W - S(220), S(270), 0x2EE86F, 40);
        line(&p, W - S(220), S(270), W - S(300), S(330), 0x2EE86F, 40);
        disc(&p, W - S(300), S(330), S(3), 0x2EE86F, 70);
        line(&p, 0, H - S(270), S(260), H - S(270), 0x8A7A40, 50);
        line(&p, W, H - S(250), W - S(200), H - S(250), 0x2EE86F, 35);
        line(&p, W - S(200), H - S(250), W - S(250), H - S(210), 0x2EE86F, 35);
        bg = p.px;
        gui_style_picture(s, bg, W, H, GUI_PIC_STRETCH);
    }
    gui_set_style(root, s);
    gui_style_unref(s);
}

int main(int argc, char **argv)
{
    int i, tier = -1;
    if (gui_init(argc, argv) != 0) {
        printf("DASHMOCK no GLOS\n");
        return 1;
    }
    for (i = 1; i < argc; i++)
        if (!strcmp(argv[i], "-screen") && i + 1 < argc)
            store = !strcmp(argv[++i], "store");
        else if (!strcmp(argv[i], "-tier") && i + 1 < argc)
            tier = !strcmp(argv[++i], "full");
    gui_screen_size(&W, &H);
    K = H / 768.0;
    win = gui_window("Dashboard", W, H, GUI_W_FIXED);
    gui_show(win, 1);
    glos_show(win->id, GLOS_WS_FULL);
    bpp = (int)win->s.fmt.bpp;
    full = tier >= 0 ? tier : bpp >= 16 && glos_cpu_rating(NULL) >= 1;    /* (the desktop's effects' rule) */
    look_set();
    ground(win->root);
    if (store)
        store_screen(win->root);
    else
        library(win->root);
    gui_step(0);
    printf("DASHMOCK look %dx%dx%d %s\n", W, H, bpp, full ? "full" : "flat");
    printf("DASHMOCK ready %s\n", store ? "store" : "library");
    fflush(stdout);
    gui_run();
    printf("DASHMOCK end\n");
    return 0;
}
