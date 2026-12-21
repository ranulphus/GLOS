/* Styles (include/glos/gui.h's "styles"; docs/v1/toolkit-parity-plan.md 6, steps S1-S3; docs/v1/toolkit-2.md,
 * "Styles"): a partial theme a widget is given, put in force by a scope; (S2) its edges and ground; (S3) its
 * background picture.
 *
 * A style holds only what it overrides: colours by role (another role, followed as the theme changes, or a colour
 * of its own) and the font (a face, and a step from the theme's text size; or, R1, a scaled font's face and size in
 * pixels, scaled.c's, put in fonts.c's slots as the bitmap ones are). While the toolkit draws, measures, lays
 * out or sends an event to a styled widget (core.c's draw_tree, gui_measure, gui_place, gui_event_to), a scope
 * writes the style's overrides into gui_theme and the fonts in force (the contents of fonts.c's slots, which
 * gui_font, gui_bold and gui_mono point at) and puts them back after, so every class's code and every app's canvas
 * draws the styled look with no change to them, and so does a widget that kept gui_font or gui_bold when it was made
 * (a label): the same code a theme change uses decides it. Its children inherit the ambient part: the font and the
 * face's colours (FACE, FACE_TEXT, DIM), as WinForms' ambient properties.
 *
 * GLOS's review's conditions, as met here:
 *   1. A scope saves only the fields it writes (and the fonts' slots) in a stack of fixed depth (DEPTH entries, POOL
 *      colours, FONTS fonts) and restores them in reverse. A scope past the depth gets the base look (a base entry),
 *      and the toolkit says so once on its output.
 *   2. The app's boundaries see the base look exactly: gui_send (its `on` functions), gui_step and gui_modal enter
 *      a base entry (gui_scope_base) and the scope is the same again when they return. A canvas's draw function
 *      (an app drawing a widget's content) is called inside the widget's scope and sees the styled look.
 *   3. gui_theme holds a scope's look only on the window's thread: other threads have gui_theme_base(). Scopes are
 *      written under the toolkit's lock (gui_libc_hook, in a program with tasks), and the host's build checks that
 *      no other thread enters one.
 *   4. Styles are counted (gui_style_ref, gui_style_unref); a change bumps the style's generation and the epoch; a
 *      window is swept before it is next laid out and drawn (redraw), each widget whose recorded generation differs
 *      damaged and laid out again; gui_measure and draw_tree compare them too.
 *   5. A tree with no style costs one test a widget: draw_tree's `ext` (NULL, or without a style); gui_measure,
 *      gui_place and gui_event_to test gui_style_live (no styled widget and no scope: nothing to do).
 *
 * A contrast theme (GLOS_THEME_CONTRAST, Synthwave): a style's colours of its own give way to the theme's roles (the
 * owner's decision 4); roles named by a style still apply, as do fonts and edges.
 *
 * (S2) The edges: a border in place of the class's own frame, padding inside it, margins outside (a box's and a form's
 * layout), transparency (the classes that fill their ground leave it). They are the widget's own and not inherited, so
 * no scope writes them: core.c reads them from the widget's own style as it measures (gui_style_grow), places
 * (gui_style_inset: w->r inside them, the whole kept in ext), lays out a box (gui_style_margins) and draws
 * (gui_style_border_draw, in the widget's scope: a style's line colour); a class asks gui_own_edge (core.c) for the
 * ground over its padding and GUI_CLEAR for transparency. A change to them lays the widgets out again (the style's
 * lgen), as a font's does.
 *
 * (S3) A background picture: the app's pixels (kept) and a layout, the widget's own as the edges are. core.c's
 * draw_styled draws it in the ground before the class (picture.c: gui_picture_draw, a scaled copy kept in the
 * widget's record), and GUI_CLEAR tells the class to leave its ground to it. A contrast theme gives it way. A change
 * draws again only: a picture sizes nothing.
 *
 * (S4) The bevel, a theme's field, is written by a scope as the colours are and inherited as the font is (a panel's
 * buttons flat). A button's look, shape and pictures are the widget's own: the button class reads them here
 * (gui_style_btn) and btnlook.c draws them. A shape is hit-testing too: gui_style_inset marks a shaped widget edged
 * (its whole kept, its border given way to the shape), so core.c's hit_edged asks gui_style_in, and struct gui_class
 * is untouched. */
#include <stdio.h>

#include "guiint.h"

struct gui_style {
    unsigned refs, gen;
    unsigned lgen;                      /* the generation its font or its edges last changed at (its widgets laid out
                                           again) */
    unsigned mask;                      /* the roles it sets */
    unsigned colour[GLOS_ROLES];        /* by role: a colour (00RRGGBBh), or GUI_STYLE_ROLE(r) */
    int font;                           /* 1: face and step below are its */
    int face, step;
    int fpx;                            /* (R1) its size in pixels, a scaled font's (0: by the step) */
    unsigned char border;               /* (S2) GUI_BORDER_ */
    unsigned char clear;                /* (S2) 1: transparent (its ground left) */
    unsigned char pad[4], margin[4];    /* (S2) left, top, right, bottom */
    const unsigned *px;                 /* (S3) its background picture (the app's pixels, kept), or NULL */
    int pw, ph;                         /* (S3) its size */
    int layout;                         /* (S3) GUI_PIC_ */
    unsigned pkey;                      /* (S3) the key its gui_style_picture was given (copies made from it) */
    signed char bevel;                  /* (S4) GLOS_BEVEL_, or GUI_BEVEL_THEME (-1): the theme's. Inherited */
    unsigned char look, shape, place;   /* (S4) a button's: GUI_BTN_, GUI_SHAPE_, GUI_PLACE_ */
    const unsigned *bpic[4];            /* (S4) its pictures (the app's, kept): normal, pointed at, pressed, off */
    int bpw, bph;                       /* (S4) their size */
    char *name;                         /* (S6) its name in resource files (a style section's: gui_style_name), or
                                           NULL */
};

#define INHERITED ((1u << GLOS_ROLE_FACE) | (1u << GLOS_ROLE_FACE_TEXT) | (1u << GLOS_ROLE_DIM))
#define IS_ROLE(v) (((v) & 0xFF000000u) == 0xFD000000u)
#define DEPTH 16                        /* entries (the last one kept for a base entry) */
#define POOL  256                       /* colours saved (GLOS_ROLES kept for a base entry) */
#define FONTS 8                         /* fonts saved (the last kept for a base entry) */

enum { E_FULL, E_AMBIENT, E_BASE };

static struct {
    struct {
        const struct gui_widget *w;     /* whose (compared, never followed: it may be gone); NULL for a base entry */
        unsigned char kind, font;       /* E_; 1: the fonts saved, fsave[] */
        signed char bevel;              /* (S4) the bevel it wrote over (GLOS_BEVEL_), or -1: none written */
        unsigned short at;              /* its saved colours: pool[at ...], one per bit of mask */
        unsigned mask;
    } e[DEPTH];
    unsigned n;
    unsigned pool[POOL], np;
    struct gui_fontstate fsave[FONTS];
    struct gfx_aa list[FONTS][3];       /* each font entry's smoothing list, kept while it is in force */
    unsigned nf;
    struct gui_widget *at;              /* the innermost widget whose scope is in force (NULL: the base look) */
    unsigned styled;                    /* widgets with a style */
    int said, restale;
} S;

unsigned gui_style_live;                /* S.styled + S.n: 0, nothing for a scope to do */
unsigned gui_style_epoch;               /* (each change to a style) */
struct gui_style_stats gui_style_stats;
static struct glos_theme base;          /* gui_theme as the theme has it (gui_theme_base) */
static int base_set;

static void live(void) { gui_style_live = S.styled + S.n; }

static int bits(unsigned m)
{
    int n = 0;
    for (; m; m &= m - 1)
        n++;
    return n;
}

const struct glos_theme *gui_theme_base(void) { return base_set ? &base : &gui_theme; }

int gui_scope_depth(void) { return (int)S.n; }

static void lock(int on)
{
    if (gui_libc_hook)
        gui_libc_hook(on);
}

static void first_thread(void)
{
#ifndef __DJGPP__
    if (glos_self() != 0) {                     /* (the host's check, condition 3: scopes are the window's thread's) */
        printf("GUI style scope entered on thread %u: only the window's thread may\n", glos_self());
        fflush(stdout);
        abort();
    }
#endif
}

/* ---- the stack */

/* What s writes as an entry of `kind`: its roles (less its own colours under a contrast theme). */
static unsigned mask_of(const struct gui_style *s, int kind)
{
    unsigned m = s->mask, r;
    if (kind == E_AMBIENT)
        m &= INHERITED;
    if (gui_theme_base()->flags & GLOS_THEME_CONTRAST)
        for (r = 0; r < GLOS_ROLES; r++)
            if (m & 1u << r && !IS_ROLE(s->colour[r]))
                m &= ~(1u << r);
    return m;
}

static int room(unsigned entries, unsigned colours, unsigned fonts)  /* (the base entry's room kept) */
{
    return S.n + entries <= DEPTH - 1 && S.np + colours <= POOL - GLOS_ROLES && S.nf + fonts <= FONTS - 1;
}

static void push(const struct gui_widget *w, const struct gui_style *s, int kind, unsigned mask, int bevel)
{
    unsigned v[GLOS_ROLES], r;
    int font = kind != E_BASE ? s->font : S.nf > 0;
    if (!mask && !font && bevel < 0)
        return;
    first_thread();
    if (!base_set && !S.n) {                    /* (the first scope: gui_theme is the theme's until it is written) */
        base = gui_theme;
        base_set = 1;
    }
    if (kind == E_BASE) {
        for (r = 0; r < GLOS_ROLES; r++)
            v[r] = base.colour[r];
    } else {                                    /* (every value first, by the look in force: a style may swap two) */
        for (r = 0; r < GLOS_ROLES; r++)
            if (mask & 1u << r)
                v[r] = IS_ROLE(s->colour[r]) ? gui_theme.colour[s->colour[r] & 0xFFu] : s->colour[r];
        gui_style_stats.pushed++;
        if (kind == E_FULL)
            gui_style_stats.entered++;
    }
    lock(1);
    S.e[S.n].w = w, S.e[S.n].kind = (unsigned char)kind, S.e[S.n].font = (unsigned char)font;
    S.e[S.n].at = (unsigned short)S.np, S.e[S.n].mask = mask;
    S.e[S.n].bevel = (signed char)(bevel >= 0 ? gui_theme.bevel : -1);
    if (bevel >= 0)
        gui_theme.bevel = bevel;
    for (r = 0; r < GLOS_ROLES; r++)
        if (mask & 1u << r) {
            S.pool[S.np++] = gui_theme.colour[r];
            gui_theme.colour[r] = v[r];
        }
    if (font) {
        gui_fonts_save(&S.fsave[S.nf]);
        if (kind == E_BASE) {
            struct gui_fontstate b;
            if (!gui_fonts_base(&b))            /* (no theme's fonts kept: a program without gui_init) */
                b = S.fsave[0];
            gui_fonts_load(&b);
        } else {
            gui_fonts_style(s->face, s->step, s->fpx, S.list[S.nf]);
        }
        S.nf++;
    }
    S.n++;
    live();
    lock(0);
}

static void pop(void)
{
    unsigned r, k;
    lock(1);
    S.n--;
    if (S.e[S.n].font)
        gui_fonts_load(&S.fsave[--S.nf]);
    if (S.e[S.n].bevel >= 0)
        gui_theme.bevel = S.e[S.n].bevel;
    for (r = 0, k = S.e[S.n].at; r < GLOS_ROLES; r++)
        if (S.e[S.n].mask & 1u << r)
            gui_theme.colour[r] = S.pool[k++];
    S.np = S.e[S.n].at;
    live();
    lock(0);
}

static int base_on_top(void) { return !S.n || S.e[S.n - 1].kind == E_BASE; }

int gui_scope_is_base(void) { return base_on_top(); }

/* The base look written over every field the entries below wrote (gui_theme.colour's, the fonts, the bevel). */
static void push_base(void)
{
    unsigned m = 0, i;
    int bevel = -1;
    if (base_on_top())
        return;
    for (i = 0; i < S.n; i++) {
        m |= S.e[i].mask;
        if (S.e[i].bevel >= 0)
            bevel = base.bevel;
    }
    gui_style_stats.base++;
    push(NULL, NULL, E_BASE, m, bevel);
    if (S.n && S.e[S.n - 1].kind != E_BASE) {   /* (nothing to write: an empty entry all the same, so that the base
                                                   is known to be in force) */
        S.e[S.n].w = NULL, S.e[S.n].kind = E_BASE, S.e[S.n].font = 0, S.e[S.n].at = (unsigned short)S.np;
        S.e[S.n].mask = 0, S.e[S.n].bevel = -1;
        S.n++;
        live();
    }
}

static void past_depth(void)
{
    gui_style_stats.overflow++;
    if (!S.said) {                              /* (on the app's output, which GLOS keeps: once) */
        S.said = 1;
        puts("GUI styles: scopes nested past their stack (15 entries, 224 colours, 7 fonts): the base look there");
    }
}

/* ---- scopes (guiint.h) */

void gui_scope_enter(struct gui_widget *w, struct gui_scope *f)
{
    const struct gui_widget *chain[DEPTH];
    struct gui_widget *p;
    const struct gui_style *s;
    unsigned nc = 0, entries = 0, colours = 0, fonts = 0, i;
    int base_needed = 0;
    f->depth = S.n, f->at = S.at;
    if (!gui_style_live)
        return;
    s = w->ext ? w->ext->style : NULL;
    if (s && w->ext->gen != s->gen)             /* (a style changed since it was laid out: again) */
        S.restale = 1;
    if (S.at != w->parent) {                    /* entered afresh (an event, the app's own measuring): the styled
                                                   parents' ambient parts first, up to the scope in force if it is
                                                   one of them; else from the base */
        for (p = w->parent; p && p != S.at; p = p->parent)
            if (p->ext && p->ext->style
                && (mask_of(p->ext->style, E_AMBIENT) | p->ext->style->font || p->ext->style->bevel >= 0)) {
                if (nc == DEPTH) {
                    nc = DEPTH + 1;
                    break;
                }
                chain[nc++] = p;
            }
        if (!p && !base_on_top())
            base_needed = 1;
        if (nc <= DEPTH)
            for (i = 0; i < nc; i++) {
                entries++, colours += bits(mask_of(chain[i]->ext->style, E_AMBIENT));
                fonts += chain[i]->ext->style->font;
            }
    }
    if (s)
        entries++, colours += bits(mask_of(s, E_FULL)), fonts += s->font;
    if (nc > DEPTH || !room(entries, colours, fonts)) {
        past_depth();
        push_base();
        S.at = NULL;
        return;
    }
    if (base_needed)
        push_base();
    while (nc--)
        push(chain[nc], chain[nc]->ext->style, E_AMBIENT, mask_of(chain[nc]->ext->style, E_AMBIENT),
             chain[nc]->ext->style->bevel);
    if (s)
        push(w, s, E_FULL, mask_of(s, E_FULL), s->bevel);
    S.at = w;
}

void gui_scope_children(struct gui_widget *w, struct gui_scope *f)
{
    const struct gui_style *s = w->ext ? w->ext->style : NULL;
    unsigned m;
    if (!s || S.n <= f->depth || S.e[S.n - 1].w != w || S.e[S.n - 1].kind != E_FULL)
        return;
    m = mask_of(s, E_FULL);
    if (!(m & ~INHERITED))                      /* (all of it inherited: as it is) */
        return;
    pop();
    push(w, s, E_AMBIENT, mask_of(s, E_AMBIENT), s->bevel);
}

void gui_scope_base(struct gui_scope *f)
{
    f->depth = S.n, f->at = S.at;
    if (!gui_style_live)
        return;
    push_base();
    S.at = NULL;
}

void gui_scope_leave(struct gui_scope *f)
{
    while (S.n > f->depth)
        pop();
    S.at = f->at;
}

/* The theme was read again (gui_init, gui_step's GLOS_EV_THEME, with no scope or a base entry on top): the base kept
   again, and the entries' saved fields that held the old base (each role's lowest, the lowest font entry's) given the
   new one, so that the look is the new theme's once the scopes are left. */
void gui_style_rebase(void)
{
    unsigned i, r, k, done = 0;
    lock(1);
    base = gui_theme;
    base_set = 1;
    for (i = 0; i < S.n; i++)
        for (r = 0, k = S.e[i].at; r < GLOS_ROLES; r++)
            if (S.e[i].mask & 1u << r) {
                if (!(done & 1u << r))
                    S.pool[k] = base.colour[r];
                done |= 1u << r;
                k++;
            }
    if (S.nf)
        gui_fonts_base(&S.fsave[0]);            /* (none kept: left as it was) */
    for (i = 0; i < S.n; i++)                   /* (S4: the lowest bevel saved) */
        if (S.e[i].bevel >= 0) {
            S.e[i].bevel = (signed char)base.bevel;
            break;
        }
    lock(0);
    if (S.n)                                    /* (laid out and drawn again in the new theme by gui_step; styles that
                                                   name roles follow it) */
        gui_style_epoch++;
}

/* ---- styles */

/* (S6) gui_style_new's and gui_own_style's work: theirs (stylenew.c) also put resource files' style properties to use
   (resstyle.c), the toolkit's own (a grid's editors) don't. */
struct gui_style *gui_style_make(void)
{
    struct gui_style *s = calloc(1, sizeof *s);
    if (s) {
        s->refs = 1;
        s->face = GUI_FONT_THEME;
        s->bevel = GUI_BEVEL_THEME;
    }
    return s;
}

struct gui_style *gui_style_ref(struct gui_style *s)
{
    if (s)
        s->refs++;
    return s;
}

void gui_style_unref(struct gui_style *s)
{
    if (s && !--s->refs) {
        free(s->name);
        free(s);
    }
}

static void changed(struct gui_style *s, int layout)
{
    s->gen++;
    if (layout)
        s->lgen = s->gen;
    gui_style_epoch++;
}

int gui_style_colour(struct gui_style *s, int role, unsigned value)
{
    if (!s || role < 0 || role >= GLOS_ROLES || (IS_ROLE(value) && (value & 0xFFu) >= GLOS_ROLES)
        || (value != GFX_NONE && !IS_ROLE(value) && value & 0xFF000000u))
        return -1;
    if (value == GFX_NONE) {
        s->mask &= ~(1u << role);
        s->colour[role] = 0;
    } else {
        s->mask |= 1u << role;
        s->colour[role] = value;
    }
    changed(s, 0);
    return 0;
}

/* stylefont.c's gui_style_font, its face and size checked (R1: in a file of its own, so that a program not giving a
   style a scaled font doesn't link the scaled fonts). */
int gui_style_font_set(struct gui_style *s, int face, int step, int px)
{
    s->face = face, s->step = step, s->fpx = px;
    s->font = face != GUI_FONT_THEME || step != 0 || px;
    changed(s, 1);
    return 0;
}

/* (S2) The edges: a border, padding, margins; transparency. A widget's own, read by core.c from its own style (they
   are geometry and its ground, which nothing inherits: no scope writes them). */
int gui_style_border(struct gui_style *s, int kind)
{
    if (!s || kind < GUI_BORDER_THEME || kind > GUI_BORDER_RAISED)
        return -1;
    s->border = (unsigned char)kind;
    changed(s, 1);
    return 0;
}

static int sides(unsigned char to[4], int l, int t, int r, int b)
{
    if ((unsigned)l > 255 || (unsigned)t > 255 || (unsigned)r > 255 || (unsigned)b > 255)
        return -1;
    to[0] = (unsigned char)l, to[1] = (unsigned char)t, to[2] = (unsigned char)r, to[3] = (unsigned char)b;
    return 0;
}

int gui_style_padding(struct gui_style *s, int left, int top, int right, int bottom)
{
    if (!s || sides(s->pad, left, top, right, bottom))
        return -1;
    changed(s, 1);
    return 0;
}

int gui_style_margin(struct gui_style *s, int left, int top, int right, int bottom)
{
    if (!s || sides(s->margin, left, top, right, bottom))
        return -1;
    changed(s, 1);
    return 0;
}

int gui_style_transparent(struct gui_style *s, int on)
{
    if (!s)
        return -1;
    s->clear = on != 0;
    changed(s, 0);
    return 0;
}

/* Its border's width: (S4) none for a shape other than the rectangle, whose edge is the shape's. */
static int border_w(const struct gui_style *s)
{
    if (s->shape != GUI_SHAPE_RECT)
        return 0;
    return s->border == GUI_BORDER_LINE ? 1 : s->border >= GUI_BORDER_SUNKEN ? 2 : 0;
}

/* (core.c's gui_measure) w's border and padding added to its class's size. */
void gui_style_grow(const struct gui_widget *w, int *pw, int *ph)
{
    const struct gui_style *s = w->ext->style;
    int bw = border_w(s);
    *pw += 2 * bw + s->pad[0] + s->pad[2];
    *ph += 2 * bw + s->pad[1] + s->pad[3];
}

/* (core.c's gui_place, w->r just placed) w->r made what is inside w's border and padding, its whole kept in ext
   (`edged`); or nothing, w having neither. (S4) A shaped widget is edged too, its whole its own and hit by its shape
   (hit_edged asks gui_style_in); its border gives way to the shape. */
void gui_style_inset(struct gui_widget *w)
{
    const struct gui_style *s = w->ext->style;
    struct gui_ext *e = w->ext;
    int bw = border_w(s);
    int l = bw + s->pad[0], t = bw + s->pad[1], r = bw + s->pad[2], b = bw + s->pad[3];
    e->shape = s->shape;
    e->edged = s->shape || s->border != GUI_BORDER_THEME || l || t || r || b;
    if (!e->edged)
        return;
    e->outer = w->r;
    e->border = s->shape ? GUI_BORDER_THEME : s->border, e->bw = (unsigned char)bw;
    w->r.x += l, w->r.y += t;
    w->r.w = w->r.w - l - r > 0 ? w->r.w - l - r : 0;
    w->r.h = w->r.h - t - b > 0 ? w->r.h - t - b : 0;
}

/* (a box's or a form's layout) w's margins, left, top, right, bottom: 1 if it has any. */
int gui_style_margins(const struct gui_widget *w, int m[4])
{
    const struct gui_style *s = w->ext->style;
    if (!s || !(s->margin[0] | s->margin[1] | s->margin[2] | s->margin[3]))
        return 0;
    m[0] = s->margin[0], m[1] = s->margin[1], m[2] = s->margin[2], m[3] = s->margin[3];
    return 1;
}

/* (S3) A picture in force: one given, and no contrast theme to give it way (the owner's decision 4). */
static int pictured(const struct gui_style *s)
{
    return s->px && !(gui_theme_base()->flags & GLOS_THEME_CONTRAST);
}

/* Its ground left: transparent, or (S3) a picture in it. */
int gui_style_clear(const struct gui_widget *w)
{
    const struct gui_style *s = w->ext->style;
    return s && (s->clear || pictured(s));
}

/* (S3) A style's background picture: the app's pixels, kept. Each call gives it a key of its own, so that the copies
   scaled from the one before are made again (the app's pixels changed in place, given again, are shown so). */
int gui_style_picture(struct gui_style *s, const unsigned *px, int w, int h, int layout)
{
    static unsigned keys;
    if (!s || (px && (w < 1 || h < 1 || w > 16384 || h > 16384 || layout < GUI_PIC_TILE || layout > GUI_PIC_COVER)))
        return -1;
    s->px = px;
    s->pw = px ? w : 0, s->ph = px ? h : 0, s->layout = px ? layout : 0;
    if (!++keys)                                /* (0 is no copy's) */
        keys++;
    s->pkey = keys;
    changed(s, 0);                              /* (drawn again; a picture sizes nothing) */
    return 0;
}

int gui_style_pic(const struct gui_widget *w, struct gui_pic *p)
{
    const struct gui_style *s = w->ext->style;
    if (!s || !pictured(s))
        return 0;
    p->px = s->px, p->w = s->pw, p->h = s->ph, p->layout = s->layout, p->key = s->pkey, p->clear = s->clear;
    return 1;
}

/* (core.c's draw_tree, in w's scope, after its class drew) w's border at its edge, in the colours in force (a style's
   line, face, shade). */
void gui_style_border_draw(const struct gui_widget *w, struct gfx_surface *s)
{
    const struct gfx_rect *o = &w->ext->outer;
    struct gfx_rect in = { o->x + 1, o->y + 1, o->w - 2, o->h - 2 };
    unsigned lt = gui_theme.colour2[GLOS_ROLE2_LIGHT];
    switch (w->ext->border) {
    case GUI_BORDER_LINE:
        gfx_frame(s, o->x, o->y, o->w, o->h, GUI_LINE);
        break;
    case GUI_BORDER_SUNKEN:                     /* (shade and light outside, line and face inside: a well) */
        gui_draw_bevel(s, o, GUI_SHADE, lt);
        gui_draw_bevel(s, &in, GUI_LINE, GUI_FACE);
        break;
    case GUI_BORDER_RAISED:                     /* (light and line outside, face and shade inside: a block) */
        gui_draw_bevel(s, o, lt, GUI_LINE);
        gui_draw_bevel(s, &in, GUI_FACE, GUI_SHADE);
        break;
    }
}

/* (S4) The bevel: the theme's field (GLOS_BEVEL_), written by a scope and inherited (the buttons, spin boxes and
   sliders inside drawn with it); GUI_BEVEL_THEME the theme's again. */
int gui_style_bevel(struct gui_style *s, int bevel)
{
    if (!s || bevel < GUI_BEVEL_THEME || bevel > GLOS_BEVEL_DEEP)
        return -1;
    s->bevel = (signed char)bevel;
    changed(s, 0);                              /* (drawn again: a bevel sizes nothing) */
    return 0;
}

/* (S4) A button's look, shape and its picture's place: the widget's own. Laid out again (a picture look, a round
   shape and the place size it). */
int gui_style_button(struct gui_style *s, int look, int shape, int place)
{
    if (!s || look < GUI_BTN_THEME || look > GUI_BTN_PICTURE || shape < GUI_SHAPE_RECT || shape > GUI_SHAPE_PICTURE
        || place < GUI_PLACE_BESIDE || place > GUI_PLACE_ALONE)
        return -1;
    s->look = (unsigned char)look, s->shape = (unsigned char)shape, s->place = (unsigned char)place;
    changed(s, 1);
    return 0;
}

/* (S4) A button's pictures, the app's (kept): normal (NULL: none), pointed at, pressed, off (NULL: made from
   normal). */
int gui_style_button_pictures(struct gui_style *s, const unsigned *normal, const unsigned *hot, const unsigned *pressed,
                              const unsigned *off, int w, int h)
{
    if (!s || (normal && (w < 1 || h < 1 || w > 16384 || h > 16384)))
        return -1;
    s->bpic[0] = normal;
    s->bpic[1] = normal ? hot : NULL, s->bpic[2] = normal ? pressed : NULL, s->bpic[3] = normal ? off : NULL;
    s->bpw = normal ? w : 0, s->bph = normal ? h : 0;
    changed(s, 1);                              /* (a picture sizes a button) */
    return 0;
}

/* (basic.c's button class, w styled) Its look from its style: 1 if it has one of S4's (a look, a shape, a picture),
   b filled; 0, drawn and measured as without (its colours, font and edges still its style's). */
int gui_style_btn(const struct gui_widget *w, struct gui_btnlook *b)
{
    const struct gui_style *s = w->ext->style;
    int i;
    if (!s || (!s->look && !s->shape && !s->bpic[0]))
        return 0;
    b->look = s->look, b->shape = s->shape, b->place = s->place;
    for (i = 0; i < 4; i++)
        b->pic[i] = s->bpic[i];
    b->pw = s->bpw, b->ph = s->bph;
    return 1;
}

/* (S4) Inside a shape: x, y in the rectangle r's shape (GUI_SHAPE_ROUNDED, _ROUND; the rest: r itself). */
int gui_shape_has(int shape, const struct gfx_rect *r, int x, int y)
{
    int a, b;
    if (x < r->x || y < r->y || x >= r->x + r->w || y >= r->y + r->h)
        return 0;
    if (shape != GUI_SHAPE_ROUNDED && shape != GUI_SHAPE_ROUND)
        return 1;
    gui_shape_span(shape, r->w, r->h, y - r->y, &a, &b);
    return x - r->x >= a && x - r->x < b;
}

/* (core.c's hit_edged, basic.c's button; w edged) x, y in w's whole and, (S4) shaped, in its shape: its rounded
   rectangle or ellipse, or (GUI_SHAPE_PICTURE) a pixel of its picture that isn't clear where its class last drew it
   (ext's `shown`, the picture's size then: a widget no button drew, or with no picture, is its rectangle). */
int gui_style_in(const struct gui_widget *w, int x, int y)
{
    const struct gui_ext *e = w->ext;
    const struct gui_style *s = e->style;
    if (!gui_shape_has(e->shape, &e->outer, x, y))
        return 0;
    if (e->shape != GUI_SHAPE_PICTURE || !s || !s->bpic[0] || e->shown.w != s->bpw || e->shown.h != s->bph)
        return 1;
    if (x < e->shown.x || y < e->shown.y || x >= e->shown.x + e->shown.w || y >= e->shown.y + e->shown.h)
        return 0;
    return !(s->bpic[0][(y - e->shown.y) * s->bpw + (x - e->shown.x)] & 0x80000000u);
}

void gui_set_style(struct gui_widget *w, struct gui_style *s)
{
    struct gui_ext *e = s || w->ext ? gui_ext_of(w) : NULL;
    if (!e || e->style == s)
        return;
    gui_style_ref(s);
    S.styled += (s != NULL) - (e->style != NULL);
    gui_style_unref(e->style);
    gui_damage(w);                              /* (where it was, its edges with it) */
    gui_picture_forget(w);                      /* (S3: a copy of its old style's picture) */
    e->style = s;
    e->gen = s ? s->gen : 0;
    e->edged = e->shape = 0;                    /* (its edges and shape again at the layout: w->r its whole till
                                                   then) */
    live();
    if (w->win)
        gui_relayout(w->win);
}

struct gui_style *gui_style_own(struct gui_widget *w)
{
    struct gui_ext *e = gui_ext_of(w);
    struct gui_style *s;
    if (!e)
        return NULL;
    if (e->style && e->style->refs == 1)        /* (its alone already) */
        return e->style;
    if (!(s = gui_style_make()))
        return NULL;
    if (e->style) {                             /* (a copy of the one it shares, to change for itself) */
        unsigned refs = s->refs;
        *s = *e->style;
        s->refs = refs, s->gen = s->lgen = 0;
        s->name = NULL;                         /* (S6: a copy is no resource's style section) */
    }
    gui_set_style(w, s);
    gui_style_unref(s);                         /* (the widget's alone) */
    return s;
}

/* (core.c's destroy) w's style let go of. */
void gui_style_drop(struct gui_widget *w)
{
    if (w->ext)
        gui_picture_forget(w);
    if (w->ext && w->ext->styles) {             /* (S6, a window's root: its resource's style sections) */
        int i;
        for (i = 0; i < w->ext->nstyles; i++)
            gui_style_unref(w->ext->styles[i]);
        free(w->ext->styles);
        w->ext->styles = NULL;
        w->ext->nstyles = 0;
    }
    if (w->ext && w->ext->style) {
        gui_style_unref(w->ext->style);
        w->ext->style = NULL;
        w->ext->edged = w->ext->shape = 0;
        S.styled--;
        live();
    }
}

int gui_style_sets(const struct gui_widget *w, int role)
{
    return w->ext && w->ext->style && w->ext->style->mask & 1u << role;
}

/* ---- generations: what a changed style's widgets need */

static void sweep(struct gui_widget *w, struct gui_window *win)
{
    struct gui_widget *c;
    const struct gui_style *s = w->ext ? w->ext->style : NULL;
    if (s && w->ext->gen != s->gen) {           /* (a colour: drawn again; a font or an edge: laid out again too) */
        if ((int)(s->lgen - w->ext->gen) > 0)
            gui_relayout(win);
        w->ext->gen = s->gen;
        gui_damage(w);
    }
    for (c = w->first; c; c = c->next)
        sweep(c, win);
}

/* (redraw's, before the layout and the drawing) Each widget drawn with an older generation of its style damaged, and
   the window laid out again if its font changed; once for each epoch. */
void gui_style_sweep(struct gui_window *win)
{
    struct gui_ext *e;
    if (S.restale) {                            /* (a scope met one, the sweep's work then not done: again) */
        S.restale = 0;
        gui_style_epoch++;
    }
    if (!win->root || !(e = gui_ext_of(win->root)) || e->swept == gui_style_epoch)
        return;
    e->swept = gui_style_epoch;
    if (S.styled)
        sweep(win->root, win);
}

/* ---- (S6) resource files (res.c, resstyle.c): a style's name and its parts read back */

/* A name: a letter, then letters, digits and _, 31 at most (a resource's `style Name`). */
int gui_style_name_ok(const char *name)
{
    int n;
    if (!name || !((name[0] >= 'A' && name[0] <= 'Z') || (name[0] >= 'a' && name[0] <= 'z')))
        return 0;
    for (n = 1; name[n]; n++)
        if (n >= 31 || !((name[n] >= 'A' && name[n] <= 'Z') || (name[n] >= 'a' && name[n] <= 'z')
                         || (name[n] >= '0' && name[n] <= '9') || name[n] == '_'))
            return 0;
    return 1;
}

int gui_style_name(struct gui_style *s, const char *name)
{
    char *n = NULL;
    if (!s || (name && name[0] && !gui_style_name_ok(name)) || (name && name[0] && !(n = strdup(name))))
        return -1;
    free(s->name);
    s->name = n;
    return 0;
}

const char *gui_style_name_of(const struct gui_style *s) { return s && s->name ? s->name : NULL; }

unsigned gui_style_refs(const struct gui_style *s) { return s ? s->refs : 0; }

void gui_style_parts(const struct gui_style *s, struct gui_style_parts *p)
{
    int i;
    memset(p, 0, sizeof *p);
    p->face = GUI_FONT_THEME, p->bevel = GUI_BEVEL_THEME;
    if (!s)
        return;
    p->mask = s->mask;
    for (i = 0; i < GLOS_ROLES; i++)
        p->colour[i] = s->colour[i];
    p->font = s->font, p->face = s->face, p->step = s->step, p->px = s->fpx;
    p->border = s->border, p->clear = s->clear;
    for (i = 0; i < 4; i++)
        p->pad[i] = s->pad[i], p->margin[i] = s->margin[i];
    p->pic = s->px, p->pw = s->pw, p->ph = s->ph, p->layout = s->layout;
    p->bevel = s->bevel;
    p->look = s->look, p->shape = s->shape, p->place = s->place;
    for (i = 0; i < 4; i++)
        p->bpic[i] = s->bpic[i];
    p->bpw = s->bpw, p->bph = s->bph;
}

/* A picture's layout kept with no picture (a resource's PictureLayout before its Picture, or its picture taken
   away): the next picture given is laid out so. */
void gui_style_layout_keep(struct gui_style *s, int layout)
{
    if (s && !s->px && layout >= GUI_PIC_TILE && layout <= GUI_PIC_COVER)
        s->layout = layout;
}
