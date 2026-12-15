/* Styles (include/glos/gui.h's "styles"; docs/v1/toolkit-parity-plan.md 6, step S1; docs/v1/toolkit-2.md, "Styles"):
 * a partial theme a widget is given, put in force by a scope.
 *
 * A style holds only what it overrides: colours by role (another role, followed as the theme changes, or a colour
 * of its own) and the font (a face, and a step from the theme's text size). While the toolkit draws, measures, lays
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
 * owner's decision 4); roles named by a style still apply, as do fonts. */
#include <stdio.h>

#include "guiint.h"

struct gui_style {
    unsigned refs, gen;
    unsigned fgen;                      /* the generation its font last changed at (its widgets laid out again) */
    unsigned mask;                      /* the roles it sets */
    unsigned colour[GLOS_ROLES];        /* by role: a colour (00RRGGBBh), or GUI_STYLE_ROLE(r) */
    int font;                           /* 1: face and step below are its */
    int face, step;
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

static void push(const struct gui_widget *w, const struct gui_style *s, int kind, unsigned mask)
{
    unsigned v[GLOS_ROLES], r;
    int font = kind != E_BASE ? s->font : S.nf > 0;
    if (!mask && !font)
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
            gui_fonts_style(s->face, s->step, S.list[S.nf]);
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
    for (r = 0, k = S.e[S.n].at; r < GLOS_ROLES; r++)
        if (S.e[S.n].mask & 1u << r)
            gui_theme.colour[r] = S.pool[k++];
    S.np = S.e[S.n].at;
    live();
    lock(0);
}

static int base_on_top(void) { return !S.n || S.e[S.n - 1].kind == E_BASE; }

/* The base look written over every field the entries below wrote (gui_theme.colour's, the fonts). */
static void push_base(void)
{
    unsigned m = 0, i;
    if (base_on_top())
        return;
    for (i = 0; i < S.n; i++)
        m |= S.e[i].mask;
    gui_style_stats.base++;
    push(NULL, NULL, E_BASE, m);
    if (S.n && S.e[S.n - 1].kind != E_BASE) {   /* (nothing to write: an empty entry all the same, so that the base
                                                   is known to be in force) */
        S.e[S.n].w = NULL, S.e[S.n].kind = E_BASE, S.e[S.n].font = 0, S.e[S.n].at = (unsigned short)S.np;
        S.e[S.n].mask = 0;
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
            if (p->ext && p->ext->style && mask_of(p->ext->style, E_AMBIENT) | p->ext->style->font) {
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
        push(chain[nc], chain[nc]->ext->style, E_AMBIENT, mask_of(chain[nc]->ext->style, E_AMBIENT));
    if (s)
        push(w, s, E_FULL, mask_of(s, E_FULL));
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
    push(w, s, E_AMBIENT, mask_of(s, E_AMBIENT));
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
    lock(0);
    if (S.n)                                    /* (laid out and drawn again in the new theme by gui_step; styles that
                                                   name roles follow it) */
        gui_style_epoch++;
}

/* ---- styles */

struct gui_style *gui_style_new(void)
{
    struct gui_style *s = calloc(1, sizeof *s);
    if (s) {
        s->refs = 1;
        s->face = GUI_FONT_THEME;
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
    if (s && !--s->refs)
        free(s);
}

static void changed(struct gui_style *s, int font)
{
    s->gen++;
    if (font)
        s->fgen = s->gen;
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

int gui_style_font(struct gui_style *s, int face, int size)
{
    int step = size - GUI_SIZE_STEP(0);
    if (!s || face < GUI_FONT_THEME || face > GUI_FONT_MONO || step < -1 || step > 2)
        return -1;                              /* (pixels: with scaled fonts, the plan's R1) */
    s->face = face, s->step = step;
    s->font = face != GUI_FONT_THEME || step != 0;
    changed(s, 1);
    return 0;
}

void gui_set_style(struct gui_widget *w, struct gui_style *s)
{
    struct gui_ext *e = s || w->ext ? gui_ext_of(w) : NULL;
    if (!e || e->style == s)
        return;
    gui_style_ref(s);
    S.styled += (s != NULL) - (e->style != NULL);
    gui_style_unref(e->style);
    e->style = s;
    e->gen = s ? s->gen : 0;
    live();
    gui_damage(w);
    if (w->win)
        gui_relayout(w->win);
}

struct gui_style *gui_own_style(struct gui_widget *w)
{
    struct gui_ext *e = gui_ext_of(w);
    struct gui_style *s;
    if (!e)
        return NULL;
    if (e->style && e->style->refs == 1)        /* (its alone already) */
        return e->style;
    if (!(s = gui_style_new()))
        return NULL;
    if (e->style) {                             /* (a copy of the one it shares, to change for itself) */
        unsigned refs = s->refs;
        *s = *e->style;
        s->refs = refs, s->gen = s->fgen = 0;
    }
    gui_set_style(w, s);
    gui_style_unref(s);                         /* (the widget's alone) */
    return s;
}

/* (core.c's destroy) w's style let go of. */
void gui_style_drop(struct gui_widget *w)
{
    if (w->ext && w->ext->style) {
        gui_style_unref(w->ext->style);
        w->ext->style = NULL;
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
    if (s && w->ext->gen != s->gen) {           /* (a colour: drawn again; a font: laid out again too) */
        if ((int)(s->fgen - w->ext->gen) > 0)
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
