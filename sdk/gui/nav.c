/* A television's keys (docs/v1/apps/dashboard-plan.md 8.1 and 8.2; include/glos/gui.h's gui_window_spatial and
 * gui_pads): the focus moved by direction, and GLOS's pads as keys. Each is a window's to ask for (its `nav` bits); a
 * window that doesn't is as it was, Tab's order and no pad. core.c calls in here through two hooks, set as a window
 * first asks: key_in with a key no widget took (gui_nav_hook), gui_step with GLOS_EV_PAD (gui_pad_hook).
 *
 * The focus by direction: from the widget with the focus to the best of the others that take it in Tab's order (not
 * hidden, not disabled, not GUI_NOTAB, not of no size) that way. A candidate lies that way (its near edge past the
 * focus's, or it reaches further that way than the focus does); one overlapping the focus across the way (in its
 * "beam") beats one that doesn't, always left and right, up and down while its near edge is nearer than the other's
 * far edge; else the nearer by 13 times the gap along the way squared and the centres' distance across it squared.
 * (Android's FocusFinder has this rule: a tab over a page reaches what is under it, a row's neighbour is the one
 * beside it, a wide widget below a narrow one is reached from any of its side.) Ties: the first in Tab's order.
 *
 * Pads as keys: each pad's buttons, its left stick (and D-pad, which GLOS gives as the stick) and its right stick
 * kept as they were last told, so that a change makes a key's press or release (a button held as the window asks
 * doesn't press). The stick's way is the axis pushed further, past half (64 of 127), let go under 48. The way held
 * last repeats, after 400 ms and then every 80 (gui_idle), as the plan's table has it. Keys go to the window with
 * the keyboard when it, or the window it belongs to (a dialog's, a pop-up's owner), asked (gui_key_as: as GLOS's
 * own key events go). */
#include <stdlib.h>
#include <string.h>

#include "guiint.h"

#define K_F2 0x3C
#define K_F3 0x3D

/* ---- the focus by direction */

enum { D_LEFT, D_RIGHT, D_UP, D_DOWN };

struct box {
    int l, t, r, b;                     /* right and bottom outside it */
};

static struct box box_of(const struct gui_widget *w)
{
    struct box x = { w->r.x, w->r.y, w->r.x + w->r.w, w->r.y + w->r.h };
    return x;
}

/* c lies that way from s: its near edge past s's, or it reaches further that way (and starts beyond s's start) */
static int candidate(int d, const struct box *s, const struct box *c)
{
    switch (d) {
    case D_LEFT:  return (s->r > c->r || s->l >= c->r) && s->l > c->l;
    case D_RIGHT: return (s->l < c->l || s->r <= c->l) && s->r < c->r;
    case D_UP:    return (s->b > c->b || s->t >= c->b) && s->t > c->t;
    default:      return (s->t < c->t || s->b <= c->t) && s->b < c->b;
    }
}

static int in_beam(int d, const struct box *s, const struct box *c)    /* c overlaps s across the way */
{
    return d == D_LEFT || d == D_RIGHT ? c->b > s->t && c->t < s->b : c->r > s->l && c->l < s->r;
}

static int wholly_that_way(int d, const struct box *s, const struct box *c)
{
    switch (d) {
    case D_LEFT:  return s->l >= c->r;
    case D_RIGHT: return s->r <= c->l;
    case D_UP:    return s->t >= c->b;
    default:      return s->b <= c->t;
    }
}

static int gap(int d, const struct box *s, const struct box *c)        /* along the way, to c's near edge */
{
    int g = d == D_LEFT ? s->l - c->r : d == D_RIGHT ? c->l - s->r : d == D_UP ? s->t - c->b : c->t - s->b;
    return g > 0 ? g : 0;
}

static int far_gap(int d, const struct box *s, const struct box *c)    /* ... to its far edge */
{
    int g = d == D_LEFT ? s->l - c->l : d == D_RIGHT ? c->r - s->r : d == D_UP ? s->t - c->t : c->b - s->b;
    return g > 1 ? g : 1;
}

static long across(int d, const struct box *s, const struct box *c)    /* the centres' distance across the way */
{
    long v = d == D_LEFT || d == D_RIGHT ? (long)(c->t + c->b) - (s->t + s->b) : (long)(c->l + c->r) - (s->l + s->r);
    return (v < 0 ? -v : v) / 2;
}

static long weighted(int d, const struct box *s, const struct box *c)
{
    long g = gap(d, s, c), a = across(d, s, c);
    return 13 * g * g + a * a;
}

static int beam_beats(int d, const struct box *s, const struct box *a, const struct box *b)    /* a's beam beats b */
{
    if (in_beam(d, s, b) || !in_beam(d, s, a))
        return 0;
    if (!wholly_that_way(d, s, b) || d == D_LEFT || d == D_RIGHT)
        return 1;
    return gap(d, s, a) < far_gap(d, s, b);
}

static int better(int d, const struct box *s, const struct box *a, const struct box *b)        /* a better than b */
{
    if (beam_beats(d, s, a, b))
        return 1;
    if (beam_beats(d, s, b, a))
        return 0;
    return weighted(d, s, a) < weighted(d, s, b);
}

static void walk(struct gui_widget *w, struct gui_widget *from, int d, const struct box *s, struct gui_widget **best,
                 struct box *bb)
{
    struct gui_widget *c;
    if (w->flags & (GUI_HIDDEN | GUI_DISABLED))
        return;
    if (w != from && w->cls->flags & GUI_C_FOCUS && !(w->flags & GUI_NOTAB) && w->r.w > 0 && w->r.h > 0) {
        struct box x = box_of(w);
        if (candidate(d, s, &x) && (!*best || better(d, s, &x, bb)))
            *best = w, *bb = x;
    }
    for (c = w->first; c; c = c->next)
        walk(c, from, d, s, best, bb);
}

static int usable(struct gui_widget *w)
{
    for (; w; w = w->parent)
        if (w->flags & (GUI_HIDDEN | GUI_DISABLED))
            return 0;
    return 1;
}

static int nav_key(struct gui_window *w, struct gui_ev *e)
{
    struct gui_widget *best = NULL, *f = w->focus;
    struct box s, bb;
    int d;
    if (!(w->nav & GUI_NAV_SPATIAL) || e->mods || !w->root)
        return 0;
    switch (e->key) {
    case GUI_K_LEFT:  d = D_LEFT; break;
    case GUI_K_RIGHT: d = D_RIGHT; break;
    case GUI_K_UP:    d = D_UP; break;
    case GUI_K_DOWN:  d = D_DOWN; break;
    default:          return 0;
    }
    if (!f || !usable(f)) {                     /* (nothing has it: the first in Tab's order) */
        struct gui_widget *was = w->focus;
        gui_focus_next(w, 0);
        return w->focus != was;
    }
    s = box_of(f);
    memset(&bb, 0, sizeof bb);
    walk(w->root, f, d, &s, &best, &bb);
    if (!best)
        return 0;
    gui_focus(best);
    return 1;
}

void gui_window_spatial(struct gui_window *w, int on)
{
    if (!w)
        return;
    if (on)
        w->nav |= GUI_NAV_SPATIAL;
    else
        w->nav &= ~(unsigned)GUI_NAV_SPATIAL;
    gui_nav_hook = nav_key;
}

/* ---- pads as keys */

static struct {
    unsigned present, buttons;
    unsigned dir, rdir;                 /* the arrow (or Page Up, Page Down) its sticks hold down, 0 none */
} pad[GLOS_PADS];
static struct {
    unsigned key;                       /* the way held last, repeating (0: none) */
    unsigned index;                     /* its pad */
    int first;                          /* its first repeat to come (400 ms), then every 80 */
} rep;
static int asked;                       /* GLOS's pad events asked for */

static struct gui_window *pad_window(void)     /* the window with the keyboard, if it or its owner asked */
{
    struct gui_window *w, *o;
    for (w = gui_win_list(); w; w = w->next)
        if (w->active && !w->closing)
            for (o = w; o; o = o->owner)
                if (o->nav & GUI_NAV_PADS)
                    return w;
    return NULL;
}

static void send(unsigned key, unsigned mods, int down, int repeat)
{
    struct gui_window *w = pad_window();
    if (w)
        gui_key_as(w, key, mods, down, repeat);
}

static void button_key(int n, unsigned *key, unsigned *mods)    /* button n (1 on) as its key */
{
    *mods = 0;
    switch (n) {
    case 1:  *key = GUI_K_ENTER; break;         /* A */
    case 2:  *key = GUI_K_ESC; break;           /* B */
    case 3:  *key = K_F2; break;                /* X */
    case 4:  *key = K_F3; break;                /* Y */
    case 5:  *key = GUI_K_PGUP, *mods = GLOS_MOD_CTRL; break;  /* LB */
    case 6:  *key = GUI_K_PGDN, *mods = GLOS_MOD_CTRL; break;  /* RB */
    case 8:  *key = GUI_K_MENU; break;          /* Menu */
    default: *key = GUI_K_PAD + (unsigned)n; break;    /* View, the sticks' clicks, Guide, ... */
    }
}

static unsigned stick(int x, int y, unsigned was)       /* the left stick's arrow, 0 none */
{
    int ax = abs(x), ay = abs(y), past = was ? 48 : 64;
    if (ax < past && ay < past)
        return 0;
    if (ay >= ax)
        return y < 0 ? GUI_K_UP : GUI_K_DOWN;
    return x < 0 ? GUI_K_LEFT : GUI_K_RIGHT;
}

static unsigned rstick(const struct glos_pad *p, unsigned was)  /* the right stick's Page Up or Down, 0 none */
{
    int past = was ? 48 : 64;
    if (!(p->flags & GLOS_PAD_RIGHT) || abs(p->ry) < past)
        return 0;
    return p->ry < 0 ? GUI_K_PGUP : GUI_K_PGDN;
}

static void pad_repeat(void *arg)
{
    (void)arg;
    if (!rep.key) {
        gui_idle(pad_repeat, NULL, 0);
        return;
    }
    send(rep.key, 0, 1, 1);
    if (rep.first) {
        rep.first = 0;
        gui_idle(pad_repeat, NULL, 80);
    }
}

static void way(unsigned index, unsigned *held, unsigned now)   /* a stick's way changed: let go, pressed, repeated */
{
    if (now == *held)
        return;
    if (*held) {
        send(*held, 0, 0, 0);
        if (rep.key == *held && rep.index == index) {
            rep.key = 0;
            gui_idle(pad_repeat, NULL, 0);
        }
    }
    *held = now;
    if (now) {
        send(now, 0, 1, 0);
        rep.key = now, rep.index = index, rep.first = 1;
        gui_idle(pad_repeat, NULL, 400);
    }
}

static int pad_event(const struct glos_ev *ev)
{
    const struct glos_ev_pad *e = (const struct glos_ev_pad *)ev;
    unsigned i, key, mods, was, now;
    if (e->index >= GLOS_PADS)
        return 0;
    was = pad[e->index].buttons;
    now = e->pad.present ? e->pad.buttons : 0;  /* (taken out: all let go) */
    for (i = 0; i < 32; i++)
        if ((was ^ now) & 1u << i) {
            button_key((int)i + 1, &key, &mods);
            send(key, mods, (now >> i) & 1, 0);
        }
    pad[e->index].buttons = now;
    way(e->index, &pad[e->index].dir, e->pad.present ? stick(e->pad.lx, e->pad.ly, pad[e->index].dir) : 0);
    way(e->index, &pad[e->index].rdir, e->pad.present ? rstick(&e->pad, pad[e->index].rdir) : 0);
    pad[e->index].present = e->pad.present;
    return 1;
}

void gui_pads(struct gui_window *w, int on)
{
    if (!w)
        return;
    if (on)
        w->nav |= GUI_NAV_PADS;
    else
        w->nav &= ~(unsigned)GUI_NAV_PADS;
    gui_pad_hook = pad_event;
    if (on && !asked) {                         /* (GLOS's events from now on; the pads as they are, so that what is
                                                   held now presses nothing) */
        struct glos_pads q;
        int i;
        if (glos_pads(&q, 1) == 0) {
            asked = 1;
            for (i = 0; i < GLOS_PADS; i++) {
                pad[i].present = q.pad[i].present;
                pad[i].buttons = q.pad[i].present ? q.pad[i].buttons : 0;
                pad[i].dir = q.pad[i].present ? stick(q.pad[i].lx, q.pad[i].ly, 0) : 0;
                pad[i].rdir = q.pad[i].present ? rstick(&q.pad[i], 0) : 0;
            }
        }
    }
}
