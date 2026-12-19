/* Pictures laid out (docs/v1/toolkit-parity-plan.md 6, step S3; include/glos/gui.h's gui_style_picture and
 * gui_picture_fit): a picture (00RRGGBBh pixels) put on a rectangle side by side (tile), in its middle at its own size
 * (centre), made the rectangle's size (stretch), as large as fits with its shape kept (zoom), or as large as covers it
 * with what is over cut away (cover).
 *
 * The scaling and the layouts were FILES' wallpaper code (apps/files/wallmake.h, phase D's D4), which made the
 * desktop's picture and the Control Panel's small one of it; they are the toolkit's now, by the same arithmetic, so
 * those two pictures are what they were: gui_picture_fit makes a whole picture (the wallpaper), and a style's
 * background picture (gui_style_picture) is drawn by the same code into a widget's ground (gui_picture_draw, core.c's
 * draw_styled). A stretched, zoomed or covering picture is scaled once for the widget's ground and kept in its record
 * (`pic`) until the ground's size or the picture changes; a centred one is drawn from the app's pixels as they are,
 * and a tiled one too unless it is small (then repeated once into a block, kept). Reading a picture's file is the
 * app's (the toolkit has no decoders: apps/shared/picfile.c, stb_image). */
#include <stdint.h>

#include "guiint.h"

/* A place p in a side d long made from a source's side n long: the source's places [*a, *b) it stands for (those it
   covers when the side is made shorter, the nearest when longer). */
static void span(int p, int n, int d, int *a, int *b)
{
    *a = (int)((long)p * n / d), *b = (int)((long)(p + 1) * n / d);
    if (*b <= *a)
        *b = *a + 1;
    if (*b > n)
        *b = n;
}

/* The mean of the source's pixels (sw a row) in [x0, x1) by [y0, y1): one pixel as it is, with no sum to divide. */
static unsigned mean(const unsigned *src, int sw, int x0, int x1, int y0, int y1)
{
    unsigned long r = 0, g = 0, b = 0, k;
    int i, j;
    if (x1 - x0 == 1 && y1 - y0 == 1)
        return src[(size_t)y0 * (size_t)sw + (size_t)x0] & 0xFFFFFF;
    for (j = y0; j < y1; j++)
        for (i = x0; i < x1; i++) {
            unsigned c = src[(size_t)j * (size_t)sw + (size_t)i];
            r += c >> 16 & 255, g += c >> 8 & 255, b += c & 255;
        }
    k = (unsigned long)(x1 - x0) * (unsigned long)(y1 - y0);
    return k ? (unsigned)(r / k << 16 | g / k << 8 | b / k) : 0;
}

/* dst (`stride` pixels a row), w by h: the part at ox, oy of the source made dw by dh. Each place the mean of the
   source's pixels it stands for (span), the nearest when made larger. (2026-12-19) The columns' spans are worked out
   once, not at each pixel, and a row whose span is the one before's is a copy of it: the same pixels, without the
   seven divisions a pixel (by their count alone some two seconds on a 486DX2-66 for the Control Panel's picture of
   a 160 by 120 wallpaper made 640 by 460, which froze its window long enough to be called not answering: gate11). */
static void scale(unsigned *dst, size_t stride, int w, int h, const unsigned *src, int sw, int sh, int dw, int dh,
                  int ox, int oy)
{
    int *xs = malloc((size_t)w * 2 * sizeof(int)), x, y, y0, y1, was0 = -1, was1 = -1, x0, x1;
    for (x = 0; xs && x < w; x++)
        span(x + ox, sw, dw, &xs[2 * x], &xs[2 * x + 1]);
    for (y = 0; y < h; y++) {
        unsigned *row = dst + (size_t)y * stride;
        span(y + oy, sh, dh, &y0, &y1);
        if (y0 == was0 && y1 == was1) {
            memcpy(row, row - stride, (size_t)w * sizeof *row);
            continue;
        }
        was0 = y0, was1 = y1;
        for (x = 0; x < w; x++) {
            if (xs)
                x0 = xs[2 * x], x1 = xs[2 * x + 1];
            else                                /* (no memory for the columns': each pixel's own) */
                span(x + ox, sw, dw, &x0, &x1);
            row[x] = mean(src, sw, x0, x1, y0, y1);
        }
    }
    free(xs);
}

/* A picture pw by ph zoomed (fitted whole) or covering (cut) w by h: its size *dw by *dh (at most 32767 a side, so that
   span's products of a place and a source's side, 65535 at most, stay within a 32-bit long: a covering picture of
   a shape that thin is cut short). */
static void fitted(int layout, int pw, int ph, int w, int h, int *dw, int *dh)
{
    *dw = w, *dh = (int)((long)ph * w / pw);
    if (layout == GUI_PIC_ZOOM ? *dh > h : *dh < h)
        *dh = h, *dw = (int)((long)pw * h / ph);
    *dw = *dw < 1 ? 1 : *dw > 32767 ? 32767 : *dw;
    *dh = *dh < 1 ? 1 : *dh > 32767 ? 32767 : *dh;
}

static unsigned *pixels(int w, int h)           /* (w * h of them, or NULL) */
{
    if (w < 1 || h < 1 || (size_t)h > SIZE_MAX / sizeof(unsigned) / (size_t)w)
        return NULL;
    return malloc((size_t)w * (size_t)h * sizeof(unsigned));
}

unsigned *gui_picture_fit(const unsigned *px, int pw, int ph, int layout, int w, int h, unsigned back)
{
    unsigned *out;
    int x, y, ox, oy, dw, dh;
    if (!px || pw < 1 || ph < 1 || pw > 65535 || ph > 65535 || layout < GUI_PIC_TILE || layout > GUI_PIC_COVER
        || w > 16384 || h > 16384 || !(out = pixels(w, h)))
        return NULL;
    switch (layout) {
    case GUI_PIC_TILE:                          /* (a row of the picture copied along, not two divisions a pixel) */
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x += pw)
                memcpy(out + (size_t)y * (size_t)w + (size_t)x, px + (size_t)(y % ph) * (size_t)pw,
                       (size_t)(w - x < pw ? w - x : pw) * sizeof *out);
        break;
    case GUI_PIC_CENTRE:
        ox = (w - pw) / 2, oy = (h - ph) / 2;
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                int sx = x - ox, sy = y - oy;
                out[(size_t)y * (size_t)w + (size_t)x] = sx < 0 || sy < 0 || sx >= pw || sy >= ph ? back
                    : px[(size_t)sy * (size_t)pw + (size_t)sx];
            }
        break;
    case GUI_PIC_STRETCH:
        scale(out, (size_t)w, w, h, px, pw, ph, w, h, 0, 0);
        break;
    case GUI_PIC_ZOOM:                          /* (its bars back) */
        fitted(layout, pw, ph, w, h, &dw, &dh);
        ox = (w - dw) / 2, oy = (h - dh) / 2;
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++)
                if (x < ox || y < oy || x >= ox + dw || y >= oy + dh)
                    out[(size_t)y * (size_t)w + (size_t)x] = back;
        scale(out + (size_t)oy * (size_t)w + (size_t)ox, (size_t)w, dw, dh, px, pw, ph, dw, dh, 0, 0);
        break;
    default:                                    /* cover: its middle kept */
        fitted(layout, pw, ph, w, h, &dw, &dh);
        scale(out, (size_t)w, w, h, px, pw, ph, dw, dh, (dw - w) / 2, (dh - h) / 2);
        break;
    }
    return out;
}

void gui_picture_forget(struct gui_widget *w)
{
    free(w->ext->pic);
    w->ext->pic = NULL;
    w->ext->pic_key = 0;
}

/* f less the rectangle `at`, in the colour back: the four sides' strips (within f). */
static void around(struct gfx_surface *s, const struct gfx_rect *f, const struct gfx_rect *at, unsigned back)
{
    int top = at->y > f->y ? at->y - f->y : 0, bottom = f->y + f->h - (at->y + at->h);
    int y0 = f->y + top, y1 = at->y + at->h < f->y + f->h ? at->y + at->h : f->y + f->h;
    if (top > 0)
        gfx_fill(s, f->x, f->y, f->w, top > f->h ? f->h : top, back);
    if (bottom > 0)
        gfx_fill(s, f->x, f->y + f->h - bottom, f->w, bottom > f->h ? f->h : bottom, back);
    if (y1 > y0) {
        if (at->x > f->x)
            gfx_fill(s, f->x, y0, at->x - f->x < f->w ? at->x - f->x : f->w, y1 - y0, back);
        if (at->x + at->w < f->x + f->w) {
            int x0 = at->x + at->w > f->x ? at->x + at->w : f->x;
            gfx_fill(s, x0, y0, f->x + f->w - x0, y1 - y0, back);
        }
    }
}

/* The picture p in w's ground g within the piece's clip, back where it doesn't reach (GFX_NONE: left, transparent);
   a scaled copy (or a small tile's block) made for g's size and kept in w's record. */
static void ground(struct gui_widget *w, struct gfx_surface *s, const struct gfx_rect *g, const struct gfx_rect *clip,
                   const struct gui_pic *p, unsigned back)
{
    struct gui_ext *e = w->ext;
    struct gfx_rect c = *g, at;
    int x, y, dw, dh;
    if (g->w < 1 || g->h < 1 || g->w > 16384 || g->h > 16384 || !gfx_rect_cut(&c, clip))
        return;
    gfx_clip(s, &c);
    switch (p->layout) {
    case GUI_PIC_TILE: {                        /* (from the ground's corner, the tiles in the piece alone; a small
                                                   picture first repeated into a block 64 pixels or more a side, kept:
                                                   a few calls, not one a pixel) */
        const unsigned *t = p->px;
        int tw = p->w, th = p->h;
        if (tw < 64 || th < 64) {
            int bw = (63 / tw + 1) * tw, bh = (63 / th + 1) * th;
            if (!e->pic || e->pic_key != p->key || e->pic_w != bw || e->pic_h != bh) {
                gui_picture_forget(w);
                if ((e->pic = gui_picture_fit(p->px, tw, th, GUI_PIC_TILE, bw, bh, 0)) != NULL) {
                    e->pic_key = p->key, e->pic_w = bw, e->pic_h = bh;
                    gui_style_stats.copies++;
                }
            }
            if (e->pic)
                t = e->pic, tw = bw, th = bh;
        }
        for (y = g->y + (c.y - g->y) / th * th; y < c.y + c.h; y += th)
            for (x = g->x + (c.x - g->x) / tw * tw; x < c.x + c.w; x += tw)
                gfx_image(s, x, y, t, tw, th, (unsigned)tw);
        return;
    }
    case GUI_PIC_CENTRE:                        /* (the app's pixels as they are) */
        at.x = g->x + (g->w - p->w) / 2, at.y = g->y + (g->h - p->h) / 2, at.w = p->w, at.h = p->h;
        gfx_image(s, at.x, at.y, p->px, p->w, p->h, (unsigned)p->w);
        break;
    default:                                    /* (scaled once for the ground's size, and kept) */
        if (p->layout == GUI_PIC_STRETCH)
            dw = g->w, dh = g->h;
        else
            fitted(p->layout, p->w, p->h, g->w, g->h, &dw, &dh);
        at.x = g->x, at.y = g->y, at.w = g->w, at.h = g->h;
        if (p->layout == GUI_PIC_ZOOM)
            at.x += (g->w - dw) / 2, at.y += (g->h - dh) / 2, at.w = dw, at.h = dh;
        if (!e->pic || e->pic_key != p->key || e->pic_w != g->w || e->pic_h != g->h) {
            gui_picture_forget(w);
            if ((e->pic = pixels(at.w, at.h)) != NULL) {
                if (p->layout == GUI_PIC_COVER)
                    scale(e->pic, (size_t)at.w, at.w, at.h, p->px, p->w, p->h, dw, dh, (dw - g->w) / 2,
                          (dh - g->h) / 2);
                else
                    scale(e->pic, (size_t)at.w, at.w, at.h, p->px, p->w, p->h, dw, dh, 0, 0);
                e->pic_key = p->key, e->pic_w = g->w, e->pic_h = g->h;
                gui_style_stats.copies++;
            }
        }
        if (!e->pic) {                          /* (no memory: the ground as without a picture) */
            if (back != GFX_NONE)
                gfx_fill(s, c.x, c.y, c.w, c.h, back);
            return;
        }
        gfx_image(s, at.x, at.y, e->pic, at.w, at.h, (unsigned)at.w);
        break;
    }
    if (back != GFX_NONE)                       /* (where it doesn't reach: the widget's ground) */
        around(s, &c, &at, back);
}

/* (core.c's draw_styled, in w's scope, before its class draws) w's style's picture, if it has one in force, in its
   ground: its whole less its border (w->r, with no edges); round a centred or zoomed one its ground's colour (a box's
   background, else its face), or nothing when its style is transparent too. A copy of a picture no longer in force
   (a contrast theme, none given) let go of. */
void gui_picture_draw(struct gui_widget *w, struct gfx_surface *s, const struct gfx_rect *clip)
{
    struct gui_pic pic;
    struct gfx_rect g = w->r;
    unsigned back = GUI_FACE;
    if (!gui_style_pic(w, &pic)) {
        if (w->ext->pic)
            gui_picture_forget(w);
        return;
    }
    if (w->ext->edged) {
        int bw = w->ext->bw;
        g.x = w->ext->outer.x + bw, g.y = w->ext->outer.y + bw;
        g.w = w->ext->outer.w - 2 * bw, g.h = w->ext->outer.h - 2 * bw;
    }
    if (pic.clear)
        back = GFX_NONE;
    else if (w->cls == &gui_box_class && ((struct gui_box *)w)->bg != GFX_NONE)
        back = GUI_BG_RGB(((struct gui_box *)w)->bg);
    ground(w, s, &g, clip, &pic, back);
}
