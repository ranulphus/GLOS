/* The games dashboard's looks and the drawing they share (docs/v1/apps/dashboard-plan.md 2.1 and 7): DASH.EXE's and
 * the mock screens' (tests/host/dashmock.c, the plan's step D0, which drew them first). Two looks, the layout the
 * same in both:
 *
 *   flat   a plain ground, square corners, no glow, no gradient in the ground; its colours the 8-bit palette's cube's
 *          own, so that fills and pictures agree (pal.c); shapes at a half's threshold (no smoothing);
 *   full   a picture for the ground (a gradient, a grid, a few lines as a circuit board's), rounded and smoothed
 *          corners, the glow round the wordmark and the focus.
 *
 * Sizes are 1024x768's times the screen's height / 768 (look_s), text never below a size (look_fs). What the toolkit
 * can't draw yet is drawn here into pictures in memory (00RRGGBBh, with coverage) and put in canvases: the wordmark's
 * glow, the pad's and the network's marks, a pad button's ring, a button's picture (the pad's A, a status dot). The
 * plan's section 8 gives each to the toolkit (shelf, focus's look, shapes for boxes); till then, here. */
#ifndef DASH_LOOK_H
#define DASH_LOOK_H

#include <glos/gui.h>

struct dash_colours {
    unsigned ground, ground2, panel, panel2, line, text, dim, green, amber, cyan, white, dark, blue, red, ink;
};

struct dash_look {
    int w, h, bpp;                      /* the screen */
    int full;                           /* the full look (else the flat one) */
    double k;                           /* sizes: 1024x768's times k (the screen's height / 768) */
    unsigned *bg;                       /* (full) the ground's picture, w by h (look_ground's), or NULL */
    struct dash_colours c;
};
extern struct dash_look dl;

void look_init(int w, int h, int bpp, int full);       /* dl for this screen and look (the ground's picture freed) */
int look_s(double v);                   /* a size at this screen (at least 1 when v is more than 0) */
int look_fs(double px, int least);      /* a font's size: never below least */
const struct gfx_font *look_font(int px, int bold);    /* the scaled Sans at px (a bitmap face without PDFFONTS.DAT):
                                                          never NULL */
unsigned rgb_mix(unsigned a, unsigned b, int t);        /* t 0 (a) to 256 (b) */

/* ---- pictures in memory: drawn into with coverage (the full look's edges smoothed; the flat look's at a half's
   threshold, so they stay the cube's colours) */
struct pic {
    unsigned *px;
    int w, h;
};
struct pic pic_new(int w, int h, unsigned rgb);        /* (malloc'd: free(p.px)) */
void pic_blend(struct pic *p, int x, int y, unsigned rgb, int a);      /* a 0 to 256 */
void pic_fill(struct pic *p, int x, int y, int w, int h, unsigned rgb);
void pic_grad(struct pic *p, int x, int y, int w, int h, unsigned top, unsigned bottom);
void pic_rrect(struct pic *p, int x, int y, int w, int h, int r, int thick, unsigned rgb, int alpha);  /* thick 0:
                                           filled; else a ring that wide inside its edge; the flat look's square */
void pic_glow(struct pic *p, int x, int y, int w, int h, int r, int size, unsigned rgb, int alpha);    /* (full) */
void pic_disc(struct pic *p, double cx, double cy, double rad, unsigned rgb, int alpha);
void pic_ring(struct pic *p, double cx, double cy, double rad, double thick, unsigned rgb, int alpha);
void pic_ellipse(struct pic *p, double cx, double cy, double rx, double ry, unsigned rgb, int alpha);
void pic_tri(struct pic *p, double x0, double y0, double x1, double y1, double x2, double y2, unsigned rgb, int alpha);
void pic_line(struct pic *p, double x0, double y0, double x1, double y1, unsigned rgb, int alpha);
void pic_paste(struct pic *p, const struct pic *src, int x, int y, int r);     /* its corners rounded (r) */
void pic_text(struct pic *p, int x, int y, const struct gfx_font *f, const char *t, unsigned rgb);

/* ---- canvases: the ground under one (the screen's picture, or a colour; GFX_NONE: the ground's own), drawn into,
   then put out (and freed) */
struct pic look_ground_of(struct gui_widget *w, unsigned base);
void look_out(struct gfx_surface *s, struct gui_widget *w, struct pic *p);

/* ---- the widgets, styled */
struct gui_style *look_btn_style(unsigned face, unsigned text, unsigned edge, int px, int bold, int padx, int pady);
struct gui_widget *look_button(struct gui_widget *parent, const char *text, struct gui_style *s);      /* (s taken) */
struct gui_widget *look_label(struct gui_widget *parent, const char *text, int px, int bold, unsigned rgb, int align);
struct gui_widget *look_middle(struct gui_widget *hbox);       /* a vbox for a widget in the middle of hbox's height */
void look_end_middle(struct gui_widget *v);
void look_ground(struct gui_widget *root);      /* the root's ground: the full look's picture (dl.bg), the flat's colour */

/* ---- the frame's parts (the plan's 2.1) */
/* The wordmark: the full look's glow (a canvas), the flat look's label. */
void look_wordmark(struct gui_widget *parent);
/* The tab strip: n flat buttons in a box, the chosen one amber and edged; each button into tab[] (may be NULL). A
   small screen's (below 800 wide) buttons without their padding. */
void look_tabs(struct gui_widget *parent, const char *const *names, int n, int chosen, struct gui_widget **tab);
void look_tab_style(struct gui_widget *tab, int chosen);       /* a tab's look again: chosen or not */
/* The pad's mark (connected), the network's (up: the text's colour; down: dimmed and struck through): canvases. */
struct gui_widget *look_pad_mark(struct gui_widget *parent);
struct gui_widget *look_net_mark(struct gui_widget *parent, int up);
/* A pad's button as the footer says it: a ring in its colour, its letter in it (hint_draw's canvas, its user). */
struct look_hint {
    const char *letter;
    unsigned rgb;
};
struct gui_widget *look_hint_mark(struct gui_widget *parent, const struct look_hint *h);
/* A button's picture (clear pixels: GFX_NONE's top bit): a disc in ring_rgb, letter in it (NULL: none) in ink, made
   against the button's face so that its smoothed edge blends into it. side by side pixels, malloc'd (the style keeps
   it). */
unsigned *look_button_pic(int side, unsigned face, unsigned ring_rgb, const char *letter, unsigned ink);
/* A rule across (1 pixel high, the line's colour): a canvas w wide. */
struct gui_widget *look_rule(struct gui_widget *parent, int w);
/* A status pill: a flat button out of Tab's order, a dot (green) beside its text, bold or not. */
struct gui_widget *look_pill(struct gui_widget *parent, const char *text, int bold);

/* The header: the wordmark; the tab strip in the middle; at the right the pad's mark (in a box gui_visible shows or
   hides: pad_box), the network's, the clock (clock_w wide, right-aligned, so that the strip stays where it is as the
   time changes; 0: its text's width). Its widgets into out. */
struct look_header {
    struct gui_widget *tab[8], *pad_box, *net, *clock;
};
void look_header(struct gui_widget *root, const char *const *names, int n, int chosen, int pad, int net_up,
                 const char *clock, int clock_w, struct look_header *out);
/* The footer: a rule across; the pad's buttons and what they do here (n of hints and says, into a box of their own:
   look_footer_hints fills it again); at the right the pills, the PC's processor and (bold) its sound card. The hints'
   box. */
struct gui_widget *look_footer(struct gui_widget *root, const struct look_hint *hints, const char *const *says, int n,
                               const char *cpu, const char *audio);
void look_footer_hints(struct gui_widget *box, const struct look_hint *hints, const char *const *says, int n);

#endif
