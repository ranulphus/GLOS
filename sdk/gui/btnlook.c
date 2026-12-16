/* A styled button's look (docs/v1/toolkit-parity-plan.md 6, step S4; include/glos/gui.h's gui_style_button): its
 * look (the theme's bevel, flat, pop-up, a toggle held in, the picture alone), its shape (the rectangle, rounded
 * corners, an ellipse, its picture's pixels) and its pictures beside, above or in place of its text. The button
 * class (basic.c) keeps its state and asks here only for a button whose style has one of these (gui_style_btn);
 * every other button is drawn and measured as it always was. Shapes are spans of rows (gui_shape_span), which the
 * mouse's hit-testing shares (style.c's gui_style_in), so a press is the button's exactly where it is drawn.
 *
 * Kept out of basic.c and core.c, so that the plain button's and the tree's code stay where they were (the parity
 * plan's As built (S3): where new code goes moves the hot code after it). */
#include "guiint.h"

#define GAP_BESIDE 4                    /* between a picture and its text beside it ... */
#define GAP_ABOVE  2                    /* ... and below it */
#define CLEAR(p)   ((p) & 0x80000000u)  /* a picture's clear pixel (GFX_NONE's top bit) */

/* ---- shapes */

static int corner_r(int w, int h)       /* a rounded rectangle's corners' radius */
{
    int r = (w < h ? w : h) / 4;
    return r > 8 ? 8 : r;
}

/* Row y's span [*a, *b) of the shape in a w by h rectangle: the pixels whose middles are inside it. */
void gui_shape_span(int shape, int w, int h, int y, int *a, int *b)
{
    *a = 0, *b = w > 0 ? w : 0;
    if (y < 0 || y >= h || w <= 0) {
        *a = *b = 0;
        return;
    }
    if (shape == GUI_SHAPE_ROUNDED) {           /* (a quarter circle of radius r in each corner) */
        int r = corner_r(w, h), d, x;
        if (r < 1)
            return;
        if (y >= h - r)
            y = h - 1 - y;
        if (y >= r)
            return;
        d = 2 * y + 1 - 2 * r;
        for (x = 0; x < r; x++) {
            int k = 2 * x + 1 - 2 * r;
            if (k * k + d * d <= 4 * r * r)
                break;
        }
        *a = x, *b = w - x;
    } else if (shape == GUI_SHAPE_ROUND) {      /* (the ellipse in it: (2x+1-w)^2 h^2 + (2y+1-h)^2 w^2 <= w^2 h^2) */
        long long W = w, H = h, dy = 2 * y + 1 - h, lim = W * W * H * H - dy * dy * W * W, k;
        int lo = 0, hi = (w - 1) / 2;
        k = 2 * hi + 1 - w;
        if (k * k * H * H > lim) {              /* (a row too thin for even its middle pixel) */
            *a = *b = 0;
            return;
        }
        while (lo < hi) {                       /* (the first pixel from the left inside it) */
            int mid = (lo + hi) / 2;
            k = 2 * mid + 1 - w;
            if (k * k * H * H <= lim)
                hi = mid;
            else
                lo = mid + 1;
        }
        *a = lo, *b = w - lo;
    }
}

/* A shape's rows in a rectangle, to draw it: each row's span, and the shape worn away a pixel at a time (its edge
   taken off), so that rings drawn one inside the other meet with no gap. */
#define FAR (1 << 20)                   /* (an empty row's span: [FAR, -FAR)) */
struct rows {
    struct gfx_rect r;
    int *a, *b;
    int small[2][64];
};

static int rows_make(struct rows *p, int shape, const struct gfx_rect *r)
{
    int j;
    p->r = *r;
    if (r->w <= 0 || r->h <= 0)
        return 0;
    if (r->h <= 64) {
        p->a = p->small[0], p->b = p->small[1];
    } else {
        if (!(p->a = malloc(2 * sizeof(int) * (size_t)r->h)))
            return 0;
        p->b = p->a + r->h;
    }
    for (j = 0; j < r->h; j++) {
        gui_shape_span(shape, r->w, r->h, j, &p->a[j], &p->b[j]);
        if (p->a[j] >= p->b[j])
            p->a[j] = FAR, p->b[j] = -FAR;
    }
    return 1;
}

static void rows_free(struct rows *p)
{
    if (p->a != p->small[0])
        free(p->a);
}

static int max3(int x, int y, int z) { return x > y ? (x > z ? x : z) : (y > z ? y : z); }
static int min3(int x, int y, int z) { return x < y ? (x < z ? x : z) : (y < z ? y : z); }

/* Its edge taken off: the pixels whose four neighbours are all in it kept. */
static void rows_wear(struct rows *p)
{
    int j, pa = FAR, pb = -FAR;
    for (j = 0; j < p->r.h; j++) {
        int ca = p->a[j], cb = p->b[j];
        int na = j + 1 < p->r.h ? p->a[j + 1] : FAR, nb = j + 1 < p->r.h ? p->b[j + 1] : -FAR;
        int x0 = max3(ca + 1, pa, na), x1 = min3(cb - 1, pb, nb);
        pa = ca, pb = cb;
        p->a[j] = x0 < x1 ? x0 : FAR, p->b[j] = x0 < x1 ? x1 : -FAR;
    }
}

static void rows_fill(struct gfx_surface *s, const struct rows *p, unsigned rgb)
{
    int j;
    for (j = 0; j < p->r.h; j++)
        if (p->a[j] < p->b[j])
            gfx_fill(s, p->r.x + p->a[j], p->r.y + j, p->b[j] - p->a[j], 1, rgb);
}

/* Its edge: its pixels with a neighbour (left, right, up, down) outside it. Those with the one below or the one to
   the right outside in dk, the rest in lt (as a bevel: light above and left, dark below and right); GFX_NONE leaves
   them. dots: every other pixel alone (the focus's). */
static void rows_ring(struct gfx_surface *s, const struct rows *p, unsigned lt, unsigned dk, int dots)
{
    int j, x;
    for (j = 0; j < p->r.h; j++) {
        int a = p->a[j], b = p->b[j];
        int a0 = j > 0 ? p->a[j - 1] : FAR, b0 = j > 0 ? p->b[j - 1] : -FAR;
        int a2 = j + 1 < p->r.h ? p->a[j + 1] : FAR, b2 = j + 1 < p->r.h ? p->b[j + 1] : -FAR;
        for (x = a; x < b; x++) {
            int up = x < a0 || x >= b0, down = x < a2 || x >= b2;
            unsigned c;
            if (!(up || down || x == a || x == b - 1))
                continue;                       /* (inside: its four neighbours are in it) */
            if (dots && (p->r.x + x + p->r.y + j) & 1)
                continue;
            c = down || x == b - 1 ? dk : lt;
            if (c != GFX_NONE)
                gfx_fill(s, p->r.x + x, p->r.y + j, 1, 1, c);
        }
    }
}

static void inset(struct gfx_rect *r, int by)
{
    r->x += by, r->y += by, r->w -= 2 * by, r->h -= 2 * by;
}

/* A rounded or round face and edge, as draw.c's box draws a rectangle's for each of the theme's bevels: its face
   (unless clear), then its rings, the shape worn by each (left worn past them). */
static void shape_box(struct gfx_surface *s, struct rows *p, int bevel, int pressed, int clear)
{
    unsigned lt = gui_theme.colour2[GLOS_ROLE2_LIGHT];
    if (!clear)
        rows_fill(s, p, pressed ? GUI_DIM : GUI_FACE);
    if (bevel == GLOS_BEVEL_DEEP) {
        rows_ring(s, p, pressed ? GUI_LINE : lt, pressed ? lt : GUI_LINE, 0);
        rows_wear(p);
        rows_ring(s, p, pressed ? GUI_SHADE : GUI_FACE, pressed ? GUI_FACE : GUI_SHADE, 0);
    } else {
        rows_ring(s, p, GUI_LINE, GUI_LINE, 0);
        rows_wear(p);
        if (bevel == GLOS_BEVEL_SOFT)
            rows_ring(s, p, pressed ? GUI_SHADE : lt, pressed ? lt : GUI_DIM, 0);
        else if (bevel == GLOS_BEVEL_RAISED && !pressed)   /* (a shadow along the bottom and right) */
            rows_ring(s, p, GFX_NONE, GUI_DIM, 0);
    }
    rows_wear(p);
}

/* ---- pictures and text */

/* The picture's pixels that aren't clear, each row's runs: as they are, or (dim) its shape in the dim colour. */
static void picture(struct gfx_surface *s, int x, int y, const unsigned *px, int w, int h, int dim)
{
    int i, j, k;
    for (j = 0; j < h; j++) {
        const unsigned *row = px + (long)j * w;
        for (i = 0; i < w; i = k) {
            if (CLEAR(row[i])) {
                k = i + 1;
                continue;
            }
            for (k = i + 1; k < w && !CLEAR(row[k]); k++)
                ;
            if (dim)
                gfx_fill(s, x + i, y + j, k - i, 1, GUI_DIM);
            else
                gfx_image(s, x + i, y + j, row + i, k - i, 1, (unsigned)w);
        }
    }
}

struct content {
    int text;                           /* its text shown */
    int tw, th, cw, ch;                 /* the text's size; the whole content's */
};

static void content_size(struct gui_widget *w, const struct gui_btnlook *b, struct content *c)
{
    const char *t = gui_get_text(w);
    int pic = b->pic[0] != NULL;
    c->text = (!pic || b->place != GUI_PLACE_ALONE) && (*t || !pic);
    c->tw = c->text ? gui_text_w(gui_font, t) : 0;
    c->th = c->text ? gui_font->height : 0;
    if (pic && c->text && b->place == GUI_PLACE_ABOVE) {
        c->cw = b->pw > c->tw ? b->pw : c->tw;
        c->ch = b->ph + GAP_ABOVE + c->th;
    } else if (pic && c->text) {
        c->cw = b->pw + GAP_BESIDE + c->tw;
        c->ch = b->ph > c->th ? b->ph : c->th;
    } else if (pic) {
        c->cw = b->pw, c->ch = b->ph;
    } else {
        c->cw = c->tw, c->ch = c->th;
    }
}

static int bare(const struct gui_btnlook *b)    /* no face, no edge: the picture (and text) alone */
{
    return b->look == GUI_BTN_PICTURE || b->shape == GUI_SHAPE_PICTURE;
}

void gui_btnlook_measure(struct gui_widget *w, const struct gui_btnlook *b, int *pw, int *ph)
{
    struct content c;
    content_size(w, b, &c);
    if (bare(b)) {                              /* (room for the focus's dots round it) */
        *pw = c.cw + 4, *ph = c.ch + 4;
    } else if (!b->pic[0]) {                    /* (its text alone: as the class measures it) */
        *pw = c.tw + 20 > GUI_BTN_W ? c.tw + 20 : GUI_BTN_W;
        *ph = GUI_BTN_H;
    } else {
        *pw = c.cw + (c.text ? 20 : 8);
        if (c.text && *pw < GUI_BTN_W)
            *pw = GUI_BTN_W;
        *ph = c.ch + 8 > GUI_BTN_H ? c.ch + 8 : GUI_BTN_H;
    }
    if (b->shape == GUI_SHAPE_ROUND && !bare(b)) {     /* (the content's rectangle and a little round it inside the
                                                   ellipse: its corners on it at sqrt(2) times its sides) */
        *pw = (c.cw + 6) * 141 / 100 + 4;
        *ph = (c.ch + 6) * 141 / 100 + 4;
    }
}

int gui_btnlook_hot(const struct gui_btnlook *b) { return b->look == GUI_BTN_POPUP || b->pic[1] != NULL; }

void gui_btnlook_draw(struct gui_widget *w, struct gfx_surface *s, const struct gui_btnlook *b, int state)
{
    struct gfx_rect f = w->r, r = w->r;         /* (its ground's and edge's, over its padding; its content's) */
    struct content c;
    int on = !(w->flags & GUI_DISABLED), clear = GUI_CLEAR(w), x, y, shift, dim = 0;
    int held = state & GUI_BS_PRESSED || (b->look == GUI_BTN_TOGGLE && state & GUI_BS_CHECKED);
    int shape = b->shape == GUI_SHAPE_PICTURE ? GUI_SHAPE_RECT : b->shape;
    const unsigned *px = b->pic[0];
    struct rows sh;                             /* (a rounded or round shape's rows, worn ring by ring) */
    int shaped = 0;
    gui_own_edge(w, s, &f);
    if (!bare(b)) {
        int bevel = gui_theme.bevel, keep = gui_theme.bevel;
        if (b->look == GUI_BTN_FLAT || (b->look == GUI_BTN_POPUP && !(state & (GUI_BS_HOT | GUI_BS_PRESSED))))
            bevel = GLOS_BEVEL_FLAT;
        if (shape == GUI_SHAPE_RECT) {          /* (the plain button's drawing, in the look's bevel) */
            if (!clear)
                gfx_fill(s, f.x, f.y, f.w, f.h, GUI_FACE);
            if (w->flags & GUI_DEFAULT) {
                gui_frame(s, &f, GUI_LINE);
                inset(&r, 1), inset(&f, 1);
            }
            gui_theme.bevel = bevel;
            if (clear)
                gui_draw_box_edge(s, &f, held);
            else
                gui_draw_box(s, &f, GUI_FACE, held);
            gui_theme.bevel = keep;
        } else if ((shaped = rows_make(&sh, shape, &f)) != 0) {
            if (w->flags & GUI_DEFAULT) {       /* (the default: a line round it) */
                rows_ring(s, &sh, GUI_LINE, GUI_LINE, 0);
                rows_wear(&sh);
                inset(&r, 1);
            }
            shape_box(s, &sh, bevel, held, clear);      /* (worn inside its rings) */
        }
    }
    content_size(w, b, &c);
    x = r.x + (r.w - c.cw) / 2, y = r.y + (r.h - c.ch) / 2;
    if (!on) {                                  /* (the picture for each state, or one made from the normal one) */
        if (b->pic[3])
            px = b->pic[3];
        else
            dim = 1;
    } else if (held) {
        if (b->pic[2])
            px = b->pic[2];
    } else if (state & GUI_BS_HOT && b->pic[1]) {
        px = b->pic[1];
    }
    shift = held && (!b->pic[2] || !on);
    if (b->pic[0]) {
        int pxx = x + (c.cw - b->pw) / 2, pxy = y;
        if (c.text && b->place != GUI_PLACE_ABOVE)
            pxx = x, pxy = y + (c.ch - b->ph) / 2;
        w->ext->shown.x = pxx, w->ext->shown.y = pxy, w->ext->shown.w = b->pw, w->ext->shown.h = b->ph;
        picture(s, pxx + shift, pxy + shift, px, b->pw, b->ph, dim);
    }
    if (c.text) {
        int tx = x + (c.cw - c.tw) / 2, ty = y + (c.ch - c.th) / 2;
        if (b->pic[0] && b->place == GUI_PLACE_ABOVE)
            ty = y + b->ph + GAP_ABOVE;
        else if (b->pic[0])
            tx = x + b->pw + GAP_BESIDE;
        gui_draw_text(s, tx + held, ty + held, gui_font, gui_get_text(w), on ? GUI_TEXT : GUI_DIM);
    }
    if (gui_is_focus(w)) {                      /* (the focus's dots: inside its edge, or round a bare one's content) */
        struct gfx_rect d = r;
        if (bare(b)) {
            d.x = x - 2, d.y = y - 2, d.w = c.cw + 4, d.h = c.ch + 4;
            gui_draw_focus(s, &d);
        } else if (shape == GUI_SHAPE_RECT) {
            inset(&d, 3);
            gui_draw_focus(s, &d);
        } else if (shaped) {                    /* (three pixels in from its edge, as a rectangle's) */
            rows_wear(&sh);
            rows_ring(s, &sh, GUI_LINE, GUI_LINE, 1);
        }
    }
    if (shaped)
        rows_free(&sh);
}
