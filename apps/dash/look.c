/* The games dashboard's looks and the drawing they share (look.h): DASH.EXE's and the mock screens'
 * (tests/host/dashmock.c, which drew them first: moved here as it drew them, so its pictures stay as the plan shows
 * them). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "look.h"

struct dash_look dl;

/* The pictures a build's widgets hold (styles keep the app's pixels, never copy or free them): freed when the next
   build's ground is in place (look_ground), the old ground's picture with them. */
#define KEPT 32
static void *kept[KEPT];
static int nkept;
static unsigned *old_bg;

static void *keep(void *p)
{
    if (p && nkept < KEPT)
        kept[nkept++] = p;
    return p;
}

void look_init(int w, int h, int bpp, int full)
{
    if (dl.bg) {
        free(old_bg);
        old_bg = dl.bg;
    }
    memset(&dl, 0, sizeof dl);
    dl.w = w, dl.h = h, dl.bpp = bpp, dl.full = full;
    dl.k = h / 768.0;
    if (full) {
        dl.c.ground = 0x101418, dl.c.ground2 = 0x1A2026, dl.c.panel = 0x1C2228, dl.c.panel2 = 0x262E36;
        dl.c.line = 0x38424C, dl.c.text = 0xEEF1F4, dl.c.dim = 0x98A3AE, dl.c.green = 0x2EE86F, dl.c.amber = 0xF5A623;
        dl.c.cyan = 0x22C7E8, dl.c.white = 0xE6E9EC, dl.c.dark = 0x2A3239, dl.c.blue = 0x3D8BFF, dl.c.red = 0xFF4D4D;
        dl.c.ink = 0x0B0E10;
    } else {                                    /* (the 8-bit palette's cube's own: pal.c) */
        dl.c.ground = 0x000000, dl.c.ground2 = 0x000000, dl.c.panel = 0x333333, dl.c.panel2 = 0x333333;
        dl.c.line = 0x666666, dl.c.text = 0xFFFFFF, dl.c.dim = 0x999999, dl.c.green = 0x33CC66, dl.c.amber = 0xFF9933;
        dl.c.cyan = 0x33CCFF, dl.c.white = 0xCCCCCC, dl.c.dark = 0x666666, dl.c.blue = 0x3399FF, dl.c.red = 0xFF3333;
        dl.c.ink = 0x000000;
    }
}

int look_s(double v)
{
    int r = (int)(v * dl.k + 0.5);
    return r < 1 && v > 0 ? 1 : r;
}

int look_fs(double px, int least)
{
    int r = look_s(px);
    return r < least ? least : r;
}

/* (2027-01-01) Without PDFFONTS.DAT the bitmap face's size nearest px; without FONTS.DAT too (the small and the large
   size not there: gui_font_get's NULL) its normal size, built into the toolkit (every GUI.SHL's): never NULL. The Loop
   A desk suite's dashboard case had neither file beside DASH.EXE, and DASH faulted measuring the clock's text. */
const struct gfx_font *look_font(int px, int bold)
{
    int face = bold ? GUI_FONT_BOLD : GUI_FONT_SANS;
    const struct gfx_font *f = gui_font_scaled(GUI_FAMILY_SANS, bold ? GUI_FS_BOLD : 0, px);
    if (!f)
        f = gui_font_get(face, px >= 14 ? 2 : px >= 11 ? 1 : 0);
    return f ? f : gui_font_get(face, 1);
}

unsigned rgb_mix(unsigned a, unsigned b, int t)
{
    int i;
    unsigned out = 0;
    for (i = 0; i < 24; i += 8) {
        int x = (int)(a >> i & 255), y = (int)(b >> i & 255);
        out |= (unsigned)(x + (y - x) * t / 256) << i;
    }
    return out;
}

/* ---- pictures in memory */

struct pic pic_new(int w, int h, unsigned rgb)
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

void pic_blend(struct pic *p, int x, int y, unsigned rgb, int a)
{
    if (x < 0 || y < 0 || x >= p->w || y >= p->h || a <= 0)
        return;
    if (!dl.full)
        a = a >= 128 ? 256 : 0;
    if (a)
        p->px[y * p->w + x] = a >= 256 ? rgb : rgb_mix(p->px[y * p->w + x], rgb, a);
}

void pic_fill(struct pic *p, int x, int y, int w, int h, unsigned rgb)
{
    int i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            pic_blend(p, i, j, rgb, 256);
}

void pic_grad(struct pic *p, int x, int y, int w, int h, unsigned top, unsigned bottom)
{
    int i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            pic_blend(p, x + i, y + j, rgb_mix(top, bottom, h > 1 ? j * 256 / (h - 1) : 0), 256);
}

static double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static double dmin(double a, double b) { return a < b ? a : b; }        /* (DJGPP's math.h has no fmin, fmax) */
static double dmax(double a, double b) { return a > b ? a : b; }

/* A rounded rectangle's signed distance at (px, py): negative inside. */
static double rr_dist(double px, double py, double x, double y, double w, double h, double r)
{
    double qx = fabs(px - (x + w / 2)) - (w / 2 - r), qy = fabs(py - (y + h / 2)) - (h / 2 - r);
    double ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
    return sqrt(ox * ox + oy * oy) + (in < 0 ? in : 0) - r;
}

void pic_rrect(struct pic *p, int x, int y, int w, int h, int r, int thick, unsigned rgb, int alpha)
{
    int i, j;
    if (!dl.full)
        r = 0;
    for (j = y - 1; j <= y + h; j++)
        for (i = x - 1; i <= x + w; i++) {
            double d = rr_dist(i + 0.5, j + 0.5, x, y, w, h, r), c;
            c = thick ? clamp01(0.5 - (fabs(d + thick / 2.0) - thick / 2.0)) : clamp01(0.5 - d);
            pic_blend(p, i, j, rgb, (int)(c * alpha));
        }
}

void pic_glow(struct pic *p, int x, int y, int w, int h, int r, int size, unsigned rgb, int alpha)
{
    int i, j;
    if (!dl.full)
        return;
    for (j = y - size; j < y + h + size; j++)
        for (i = x - size; i < x + w + size; i++) {
            double d = rr_dist(i + 0.5, j + 0.5, x, y, w, h, r), t;
            if (d <= 0 || d >= size)
                continue;
            t = 1 - d / size;
            pic_blend(p, i, j, rgb, (int)(alpha * t * t));
        }
}

void pic_disc(struct pic *p, double cx, double cy, double rad, unsigned rgb, int alpha)
{
    int i, j;
    for (j = (int)(cy - rad - 1); j <= (int)(cy + rad + 1); j++)
        for (i = (int)(cx - rad - 1); i <= (int)(cx + rad + 1); i++) {
            double d = sqrt((i + 0.5 - cx) * (i + 0.5 - cx) + (j + 0.5 - cy) * (j + 0.5 - cy)) - rad;
            pic_blend(p, i, j, rgb, (int)(clamp01(0.5 - d) * alpha));
        }
}

void pic_ring(struct pic *p, double cx, double cy, double rad, double thick, unsigned rgb, int alpha)
{
    int i, j;
    for (j = (int)(cy - rad - 2); j <= (int)(cy + rad + 2); j++)
        for (i = (int)(cx - rad - 2); i <= (int)(cx + rad + 2); i++) {
            double d = fabs(sqrt((i + 0.5 - cx) * (i + 0.5 - cx) + (j + 0.5 - cy) * (j + 0.5 - cy)) - rad);
            pic_blend(p, i, j, rgb, (int)(clamp01(thick / 2 + 0.5 - d) * alpha));
        }
}

void pic_ellipse(struct pic *p, double cx, double cy, double rx, double ry, unsigned rgb, int alpha)
{
    int i, j, k;
    for (j = (int)(cy - ry - 1); j <= (int)(cy + ry + 1); j++)
        for (i = (int)(cx - rx - 1); i <= (int)(cx + rx + 1); i++) {
            int in = 0;
            for (k = 0; k < 4; k++) {
                double dx = (i + 0.25 + 0.5 * (k & 1) - cx) / rx, dy = (j + 0.25 + 0.5 * (k >> 1) - cy) / ry;
                in += dx * dx + dy * dy <= 1;
            }
            pic_blend(p, i, j, rgb, in * alpha / 4);
        }
}

void pic_tri(struct pic *p, double x0, double y0, double x1, double y1, double x2, double y2, unsigned rgb, int alpha)
{
    int i, j, k, lx = (int)floor(dmin(x0, dmin(x1, x2))), hx = (int)ceil(dmax(x0, dmax(x1, x2)));
    int ly = (int)floor(dmin(y0, dmin(y1, y2))), hy = (int)ceil(dmax(y0, dmax(y1, y2)));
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
            pic_blend(p, i, j, rgb, in * alpha / 4);
        }
}

void pic_line(struct pic *p, double x0, double y0, double x1, double y1, unsigned rgb, int alpha)
{
    double dx = x1 - x0, dy = y1 - y0, n = dmax(fabs(dx), fabs(dy)), t;
    int i;
    if (n < 1)
        n = 1;
    for (i = 0; i <= (int)n; i++) {
        double x = x0 + dx * i / n, y = y0 + dy * i / n;
        if (fabs(dx) >= fabs(dy)) {
            t = y - floor(y);
            pic_blend(p, (int)x, (int)floor(y), rgb, (int)((1 - t) * alpha));
            pic_blend(p, (int)x, (int)floor(y) + 1, rgb, (int)(t * alpha));
        } else {
            t = x - floor(x);
            pic_blend(p, (int)floor(x), (int)y, rgb, (int)((1 - t) * alpha));
            pic_blend(p, (int)floor(x) + 1, (int)y, rgb, (int)(t * alpha));
        }
    }
}

void pic_paste(struct pic *p, const struct pic *src, int x, int y, int r)
{
    int i, j;
    if (!dl.full)
        r = 0;
    for (j = 0; j < src->h; j++)
        for (i = 0; i < src->w; i++) {
            double d = r ? rr_dist(i + 0.5, j + 0.5, 0, 0, src->w, src->h, r) : -1;
            pic_blend(p, x + i, y + j, src->px[j * src->w + i], (int)(clamp01(0.5 - d) * 256));
        }
}

void pic_text(struct pic *p, int x, int y, const struct gfx_font *f, const char *t, unsigned rgb)
{
    struct gfx_surface s;
    gfx_init(&s, p->px, p->w, p->h, (unsigned)p->w * 4, &gfx_fmt888);
    gui_draw_text(&s, x, y, f, t, rgb);
}

/* ---- canvases */

struct pic look_ground_of(struct gui_widget *w, unsigned base)
{
    struct pic p = pic_new(w->r.w, w->r.h, base == GFX_NONE ? dl.c.ground : base);
    int i, j;
    if (base == GFX_NONE && dl.bg)
        for (j = 0; j < p.h; j++)
            for (i = 0; i < p.w; i++) {
                int x = w->r.x + i, y = w->r.y + j;
                if (x >= 0 && y >= 0 && x < dl.w && y < dl.h)
                    p.px[j * p.w + i] = dl.bg[y * dl.w + x];
            }
    return p;
}

void look_out(struct gfx_surface *s, struct gui_widget *w, struct pic *p)
{
    gfx_image(s, w->r.x, w->r.y, p->px, p->w, p->h, p->w);
    free(p->px);
}

/* ---- the widgets, styled */

struct gui_style *look_btn_style(unsigned face, unsigned text, unsigned edge, int px, int bold, int padx, int pady)
{
    struct gui_style *s = gui_style_new();
    if (!s)
        abort();
    gui_style_colour(s, GLOS_ROLE_FACE, face);
    gui_style_colour(s, GLOS_ROLE_FACE_TEXT, text);
    gui_style_colour(s, GLOS_ROLE_LINE, edge);
    gui_style_font(s, GUI_FAMILY_SANS | (bold ? GUI_FS_BOLD : 0), px);
    gui_style_button(s, GUI_BTN_FLAT, dl.full ? GUI_SHAPE_ROUNDED : GUI_SHAPE_RECT, GUI_PLACE_BESIDE);
    gui_style_padding(s, padx, pady, padx, pady);
    return s;
}

struct gui_widget *look_button(struct gui_widget *parent, const char *text, struct gui_style *s)
{
    struct gui_widget *b = gui_button(parent, text, NULL, 0);
    gui_set_style(b, s);
    gui_style_unref(s);
    return b;
}

struct gui_widget *look_label(struct gui_widget *parent, const char *text, int px, int bold, unsigned rgb, int align)
{
    struct gui_widget *l = gui_label(parent, text);
    gui_label_style(l, look_font(px, bold), rgb, align);
    return l;
}

struct gui_widget *look_middle(struct gui_widget *hbox)
{
    struct gui_widget *v = gui_vbox(hbox, 0, 0);
    gui_space(v, 0, 0);
    return v;
}

void look_end_middle(struct gui_widget *v) { gui_space(v, 0, 0); }

void look_ground(struct gui_widget *root)
{
    struct gui_style *s = gui_style_new();
    int i;
    gui_style_colour(s, GLOS_ROLE_FACE, dl.c.ground);
    if (dl.full) {
        struct pic p = pic_new(dl.w, dl.h, 0);
        int j, W = dl.w, H = dl.h, step = look_s(22) < 8 ? 8 : look_s(22);
        for (j = 0; j < H; j++)
            for (i = 0; i < W; i++)
                p.px[j * W + i] = rgb_mix(rgb_mix(0x161B20, 0x0C0F12, j * 256 / H), 0x1E1A10,
                                          i < W / 3 && j > H / 2 ? (W / 3 - i) * (j - H / 2) * 70 / (W / 3 * (H / 2)) : 0);
        for (j = 0; j < look_s(200); j += step)
            for (i = 0; i < look_s(420); i++)
                pic_blend(&p, i, j, 0x2EE86F, 18 * (look_s(420) - i) / look_s(420) * (look_s(200) - j) / look_s(200));
        for (i = 0; i < look_s(420); i += step)
            for (j = 0; j < look_s(200); j++)
                pic_blend(&p, i, j, 0x2EE86F, 18 * (look_s(420) - i) / look_s(420) * (look_s(200) - j) / look_s(200));
        pic_line(&p, 0, look_s(250), look_s(330), look_s(250), 0x8A7A40, 60);
        pic_line(&p, look_s(330), look_s(250), look_s(390), look_s(200), 0x8A7A40, 60);
        pic_line(&p, look_s(390), look_s(200), look_s(560), look_s(200), 0x8A7A40, 60);
        pic_disc(&p, look_s(560), look_s(200), look_s(3), 0x8A7A40, 90);
        pic_line(&p, W, look_s(270), W - look_s(220), look_s(270), 0x2EE86F, 40);
        pic_line(&p, W - look_s(220), look_s(270), W - look_s(300), look_s(330), 0x2EE86F, 40);
        pic_disc(&p, W - look_s(300), look_s(330), look_s(3), 0x2EE86F, 70);
        pic_line(&p, 0, H - look_s(270), look_s(260), H - look_s(270), 0x8A7A40, 50);
        pic_line(&p, W, H - look_s(250), W - look_s(200), H - look_s(250), 0x2EE86F, 35);
        pic_line(&p, W - look_s(200), H - look_s(250), W - look_s(250), H - look_s(210), 0x2EE86F, 35);
        dl.bg = p.px;
        gui_style_picture(s, dl.bg, W, H, GUI_PIC_STRETCH);
    }
    gui_set_style(root, s);
    gui_style_unref(s);
    for (i = 0; i < nkept; i++)                 /* (the last build's pictures: nothing holds them now) */
        free(kept[i]);
    nkept = 0;
    free(old_bg);
    old_bg = NULL;
}

/* ---- the frame's parts */

static void mark_draw(struct gui_widget *w, struct gfx_surface *s)      /* the wordmark's glow: a blur of its text */
{
    struct pic p = look_ground_of(w, GFX_NONE), m = pic_new(w->r.w, w->r.h, 0), b = pic_new(w->r.w, w->r.h, 0);
    const struct gfx_font *f = look_font(look_fs(40, 20), 1);
    int x = look_s(4), y = (w->r.h - f->height) / 2, i, j, k, rad = look_s(6) < 2 ? 2 : look_s(6);
    pic_text(&m, x, y, f, "GLOS", 0xFFFFFF);
    for (k = 0; k < 2; k++) {                   /* (a box blur, twice: across, then down) */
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
            pic_blend(&p, i, j, dl.c.green, (int)(m.px[j * p.w + i] & 255) * 3 / 4);
    free(m.px);
    free(b.px);
    look_out(s, w, &p);
    gui_draw_text(s, w->r.x + x + look_s(3), w->r.y + y + look_s(3), f, "GLOS", 0x0C3A1E);    /* (its depth) */
    gui_draw_text(s, w->r.x + x, w->r.y + y, f, "GLOS", 0xF2FFF6);
}

void look_wordmark(struct gui_widget *parent)
{
    if (dl.full) {
        const struct gfx_font *f = look_font(look_fs(40, 20), 1);
        gui_canvas(parent, gui_text_w(f, "GLOS") + look_s(16), f->height + look_s(18), mark_draw, NULL);
    } else
        look_label(parent, "GLOS", look_fs(40, 20), 1, dl.c.green, -1);
}

void look_tab_style(struct gui_widget *tab, int chosen)
{
    int px = look_fs(16, 11), padx = dl.w < 800 ? 0 : look_s(12);     /* (a button is 5 lines of its text wide at
                                                   least: a small screen's without padding, or the strip fills it) */
    struct gui_style *s = chosen ? look_btn_style(dl.full ? 0x3A2E14 : 0x333333, dl.c.amber, dl.c.amber, px, 1, padx,
                                                  look_s(6))
                                 : look_btn_style(dl.c.panel, dl.c.dim, dl.c.panel, px, 1, padx, look_s(6));
    gui_set_style(tab, s);
    gui_style_unref(s);
}

void look_tabs(struct gui_widget *parent, const char *const *names, int n, int chosen, struct gui_widget **tab)
{
    struct gui_widget *v = look_middle(parent), *strip = gui_hbox(v, 0, 0), *b;
    struct gui_style *ss = gui_style_new();
    int i;
    gui_style_colour(ss, GLOS_ROLE_FACE, dl.c.panel);
    gui_style_colour(ss, GLOS_ROLE_LINE, dl.c.line);
    gui_style_border(ss, GUI_BORDER_LINE);
    gui_style_padding(ss, look_s(3), look_s(3), look_s(3), look_s(3));
    gui_set_style(strip, ss);
    gui_style_unref(ss);
    for (i = 0; i < n; i++) {
        b = gui_button(strip, names[i], NULL, 0);
        look_tab_style(b, i == chosen);
        if (tab)
            tab[i] = b;
    }
    look_end_middle(v);
}

static void pad_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct pic p = look_ground_of(w, GFX_NONE);
    double cw = w->r.w, ch = w->r.h, bx = cw * 0.08, by = ch * 0.3, bw = cw * 0.72, bh = ch * 0.42;
    pic_rrect(&p, (int)bx, (int)by, (int)bw, (int)bh, (int)(bh / 2), 0, dl.c.green, 256);
    pic_disc(&p, bx + bw * 0.18, by + bh * 0.95, bh * 0.38, dl.c.green, 256);
    pic_disc(&p, bx + bw * 0.82, by + bh * 0.95, bh * 0.38, dl.c.green, 256);
    pic_fill(&p, (int)(bx + bw * 0.14), (int)(by + bh * 0.42), (int)(bw * 0.16), (int)(bh * 0.16) + 1, dl.c.ground);
    pic_fill(&p, (int)(bx + bw * 0.2), (int)(by + bh * 0.22), (int)(bh * 0.16) + 1, (int)(bw * 0.16), dl.c.ground);
    pic_disc(&p, bx + bw * 0.72, by + bh * 0.38, bh * 0.1 + 0.6, dl.c.ground, 256);
    pic_disc(&p, bx + bw * 0.82, by + bh * 0.58, bh * 0.1 + 0.6, dl.c.ground, 256);
    {                                           /* (connected: two arcs at its top right) */
        int i, k;
        for (k = 1; k <= 2; k++)
            for (i = -40; i <= 40; i++) {
                double a = (i - 45) * M_PI / 180, rr = ch * 0.17 * k;
                pic_blend(&p, (int)(cw * 0.8 + cos(a) * rr), (int)(ch * 0.3 + sin(a) * rr), dl.c.green, 256);
                pic_blend(&p, (int)(cw * 0.8 + cos(a) * rr) + 1, (int)(ch * 0.3 + sin(a) * rr), dl.c.green, 200);
            }
    }
    look_out(s, w, &p);
}

struct gui_widget *look_pad_mark(struct gui_widget *parent)
{
    return gui_canvas(parent, look_s(40), look_s(30), pad_draw, NULL);
}

static void net_draw(struct gui_widget *w, struct gfx_surface *s)      /* (its user: 1 up, else down) */
{
    struct pic p = look_ground_of(w, GFX_NONE);
    double cx = w->r.w / 2.0, cy = w->r.h * 0.78, u = w->r.h * 0.2;
    unsigned ink = w->user ? dl.c.text : dl.c.dim;
    int i, j, k;
    for (j = 0; j < p.h; j++)
        for (i = 0; i < p.w; i++) {
            double dx = i + 0.5 - cx, dy = j + 0.5 - cy, d = sqrt(dx * dx + dy * dy);
            if (dy > 0 || fabs(dx) > -dy)
                continue;                       /* (the quarter above, a right angle wide) */
            for (k = 1; k <= 3; k++)
                pic_blend(&p, i, j, ink, (int)(clamp01(u * 0.28 + 0.5 - fabs(d - k * u)) * 256));
        }
    pic_disc(&p, cx, cy, u * 0.32, ink, 256);
    if (!w->user) {                             /* (no link: struck through) */
        pic_line(&p, w->r.w * 0.15, w->r.h * 0.15, w->r.w * 0.85, w->r.h * 0.85, dl.c.red, 256);
        pic_line(&p, w->r.w * 0.15 + 1, w->r.h * 0.15, w->r.w * 0.85 + 1, w->r.h * 0.85, dl.c.red, 256);
    }
    look_out(s, w, &p);
}

struct gui_widget *look_net_mark(struct gui_widget *parent, int up)
{
    struct gui_widget *c = gui_canvas(parent, look_s(28), look_s(28), net_draw, NULL);
    c->user = up ? (void *)1 : NULL;
    return c;
}

static void hint_draw(struct gui_widget *w, struct gfx_surface *s)
{
    const struct look_hint *h = w->user;
    struct pic p = look_ground_of(w, GFX_NONE);
    const struct gfx_font *f = look_font(look_fs(15, 11), 1);
    double r = dmin(w->r.w, w->r.h) / 2.0 - 1;
    pic_ring(&p, w->r.w / 2.0, w->r.h / 2.0, r - 1, look_s(2) < 1 ? 1 : look_s(2), h->rgb, 256);
    look_out(s, w, &p);
    gui_draw_text(s, w->r.x + (w->r.w - gui_text_w(f, h->letter)) / 2 + 1, w->r.y + (w->r.h - f->height) / 2, f,
                  h->letter, h->rgb);
}

struct gui_widget *look_hint_mark(struct gui_widget *parent, const struct look_hint *h)
{
    int side = look_fs(26, 15);
    struct gui_widget *c = gui_canvas(parent, side, side, hint_draw, NULL);
    c->user = (void *)h;
    return c;
}

unsigned *look_button_pic(int side, unsigned face, unsigned ring_rgb, const char *letter, unsigned ink)
{
    struct pic p = pic_new(side, side, face);
    int i;
    pic_disc(&p, side / 2.0, side / 2.0, side / 2.0 - 0.5, ring_rgb, 256);
    if (letter) {
        const struct gfx_font *f = look_font(side * 2 / 3 < 9 ? 9 : side * 2 / 3, 1);
        pic_text(&p, (side - gui_text_w(f, letter)) / 2 + 1, (side - f->height) / 2, f, letter, ink);
    }
    for (i = 0; i < side * side; i++)           /* (outside the disc: clear) */
        if (sqrt(((i % side) + 0.5 - side / 2.0) * ((i % side) + 0.5 - side / 2.0)
                 + ((i / side) + 0.5 - side / 2.0) * ((i / side) + 0.5 - side / 2.0)) > side / 2.0 + 0.5)
            p.px[i] = GFX_NONE;
    return keep(p.px);
}

static void rule_draw(struct gui_widget *w, struct gfx_surface *s)
{
    gfx_fill(s, w->r.x, w->r.y, w->r.w, w->r.h, dl.c.line);
}

struct gui_widget *look_rule(struct gui_widget *parent, int w)
{
    return gui_canvas(parent, w, 1, rule_draw, NULL);
}

struct gui_widget *look_pill(struct gui_widget *parent, const char *text, int bold)
{
    unsigned face = dl.full ? 0x161B20 : 0x000000;
    int dot = look_fs(10, 7);
    struct gui_style *s = look_btn_style(face, dl.c.text, dl.c.line, look_fs(15, 11), bold, look_s(14), look_s(5));
    struct gui_widget *b;
    gui_style_button_pictures(s, look_button_pic(dot, face, dl.c.green, NULL, 0), NULL, NULL, NULL, dot, dot);
    b = look_button(parent, text, s);
    b->flags |= GUI_NOTAB;                      /* (it says, it does nothing: out of the keys' way) */
    return b;
}

void look_header(struct gui_widget *root, const char *const *names, int n, int chosen, int pad, int net_up,
                 const char *clock, int clock_w, struct look_header *out)
{
    struct gui_widget *h, *v;
    memset(out, 0, sizeof *out);
    gui_space(root, 0, look_s(18));
    h = gui_hbox(root, 0, 0);
    gui_space(h, look_s(36), 0);
    look_wordmark(h);
    gui_space(h, 0, 0);
    look_tabs(h, names, n < 8 ? n : 8, chosen, out->tab);
    gui_space(h, 0, 0);
    out->pad_box = gui_hbox(h, 0, 0);           /* (the mark and the space after it: hidden together) */
    v = look_middle(out->pad_box);
    look_pad_mark(v);
    look_end_middle(v);
    gui_space(out->pad_box, look_s(14), 0);
    gui_visible(out->pad_box, pad);
    v = look_middle(h);
    out->net = look_net_mark(v, net_up);
    look_end_middle(v);
    gui_space(h, look_s(14), 0);
    out->clock = look_label(h, clock, look_fs(22, 12), 1, dl.c.text, 1);
    if (clock_w)
        gui_size(out->clock, clock_w, 0);
    gui_space(h, look_s(36), 0);
}

void look_footer_hints(struct gui_widget *box, const struct look_hint *hints, const char *const *says, int n)
{
    struct gui_widget *v;
    int i;
    gui_clear(box);
    for (i = 0; i < n; i++) {
        v = look_middle(box);
        look_hint_mark(v, &hints[i]);
        look_end_middle(v);
        gui_space(box, look_s(9), 0);
        look_label(box, says[i], look_fs(19, 11), 0, dl.c.text, -1);
        gui_space(box, look_s(30), 0);
    }
}

struct gui_widget *look_footer(struct gui_widget *root, const struct look_hint *hints, const char *const *says, int n,
                               const char *cpu, const char *audio)
{
    struct gui_widget *f, *v, *box;
    look_rule(root, dl.w);
    gui_space(root, 0, look_s(10));
    f = gui_hbox(root, 0, 0);
    gui_space(root, 0, look_s(10));
    gui_space(f, look_s(36), 0);
    box = gui_hbox(f, 0, 0);
    look_footer_hints(box, hints, says, n);
    gui_space(f, 0, 0);
    v = look_middle(f);
    look_pill(v, cpu, 0);
    look_end_middle(v);
    gui_space(f, look_s(14), 0);
    v = look_middle(f);
    look_pill(v, audio, 1);
    look_end_middle(v);
    gui_space(f, look_s(14), 0);
    gui_space(f, look_s(22), 0);
    return box;
}
