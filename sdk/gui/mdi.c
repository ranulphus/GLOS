/* MDI (include/glos/gui.h's "MDI"; docs/v1/toolkit-parity-plan.md 5, step M2): an area in a window's layout whose
 * children are windows of the toolkit's own (GUI_W_CHILD: no GLOS window), each with its widgets, focus and back
 * buffer as any window, framed by the window manager's own frame code (kernel/wm/frame.c, linked into the toolkit as
 * the host shim links kernel/wm/theme.c) and drawn into the parent's pixels, clipped to the area.
 *
 * Reached through gui_mdi_ops (guiint.h), which gui_mdi sets: core.c and menu.c name only the pointer, so a program
 * with no area links none of this file, frame.c or theme.c. Where core.c would ask GLOS something for a window, a
 * child's question comes here and the area does it:
 *   - present: a child's damage is drawn into its back buffer as its parent is drawn (children), and the parent is
 *     damaged where the child shows; the area's drawing copies the buffer in under the frames;
 *   - the pointer: the area hit-tests the children from the front; a frame's parts are its own (moved and sized
 *     live, the boxes acted on as they are let go of, as the window manager's), the client's events go to the child
 *     in its own coordinates, as GLOS gives a window's (gui_win_mouse); its shape over a frame's edge is the area's;
 *   - the keyboard: the parent's, given to the active child while the area has it (gui_win_key); what the child's
 *     widgets don't take goes back to the parent;
 *   - the title and icon: the frame's, and the parent's title joined to a maximised child's;
 *   - the origin, the size, showing and closing: in the area.
 * The frames' look is the window manager's for the theme in force: wm_look_default, then frame_look with the theme's
 * (theme_find of the theme's name, theme_look), its box's side the API's (2.31 THEME's box) when GLOS says one. */
#include <stdio.h>

#include "guiint.h"
#include "../../kernel/include/frame.h"

#define ICON_W   160                    /* a minimised child's title bar: so wide */
#define CLIENT_W 80                     /* the least client area the user sizes one to (the window manager's) */
#define CLIENT_H 40
#define KEEP     48                     /* across, this much of a title bar stays inside the area */
#define MORE     9                      /* children in the Window menu before More Windows... */
#define LEAD     (GUI_ICON_W + 6)       /* a maximised child's icon's room at the menu bar's left */
#define KEY_F6    0x40
#define KEY_MINUS 0x0C

enum { W_CASCADE = 1, W_DOWN, W_ACROSS, W_ICONS, W_MORE = 99, W_CHILD = 100 };      /* the Window menu's items */
enum { C_RESTORE = 1, C_MIN, C_MAX, C_CLOSE, C_NEXT };                              /* a child's menu's */

struct mdi_area;

struct gui_mdi {                        /* (gui.h's opaque gui_mdi) a child's record; an area's own, its window's */
    struct mdi_area *area;
    struct gui_window *win;             /* the child (NULL: the area's own record) */
    struct gfx_rect p;                  /* shown normal: its frame's corner in the area (x, y), its client area's size
                                           (w, h): the corner stays as a theme's frame sizes change, as the size does */
    int placed;                         /* given its place (once the area has a size) */
    int min;                            /* minimised: its title bar alone ... */
    int slot;                           /* ... in this place along the area's foot from the left, or -1: at ix, iy
                                           (moved there by the user) */
    int ix, iy;
    char icon_name[24];                 /* the icon its frame shows (its window's gui_window_icon), as ARGB */
    unsigned icon[GUI_ICON_W * GUI_ICON_W];
    int has_icon;
};

struct mdi_area {
    struct gui_widget w;
    struct gui_mdi rec;                 /* its window's mdi */
    struct gui_mdi **kids, **z;         /* the children in the order they were made; from the back to the front */
    int n, room;
    struct gui_mdi *active;
    int maxed;                          /* the active child maximised (and the next one made active, as Windows) */
    struct gui_menu *menu;              /* the app's Window menu (gui_mdi_menu), or NULL */
    int menu_stale;                     /* (it was showing when the children changed) */
    struct gui_menu *cmenu;             /* a child's own menu (Restore ... Next) */
    struct gui_mdi *cmenu_for;
    struct gui_mdi *cap;                /* the child a press in its client went to, while a button is down */
    struct gui_mdi *hover;              /* the child whose client the pointer is over */
    struct gui_mdi *drag_k;             /* the child being moved or sized, or whose box is held ... */
    int drag;                           /* ... WH_TITLE, WH_SIZE | WD_, WH_CLOSE, WH_MAX or WH_MIN (0: none) */
    int px, py;                         /* where the press was (the area's coordinates) */
    struct gfx_rect from;               /* the frame then */
    int cursor;                         /* the pointer's shape the area gave it (-1: none of its own) */
    int bar_box;                        /* a maximised child's box held in the menu bar (WH_), 0 */
    char said[160];                     /* the parent's title as GLOS was last given it */
    int dying;                          /* its window or itself going: the children close telling nothing */
    int style;                          /* GUI_MDI_ flags (gui_mdi_style; parity plan M3) */
};

static const struct gui_class area_class;

static struct mdi_area *area_of(struct gui_widget *w)
{
    return w && w->cls == &area_class ? (struct mdi_area *)w : NULL;
}

static struct gui_mdi *kid_of(struct gui_window *w)
{
    return w && w->flags & GUI_W_CHILD ? w->mdi : NULL;
}

/* ---- the look: the window manager's, for the theme in force */

static void look(struct wm_look *l)
{
    const struct glos_theme *g = gui_theme_base();
    const struct theme *t = theme_find(g->name);
    struct theme_look tl;
    if (t) {
        theme_look(t, &tl);
    } else {                                    /* (a theme this toolkit doesn't know: what GLOS said of it, as
                                                   theme_look takes a theme's) */
        memset(&tl, 0, sizeof tl);
        tl.desk = g->colour[GLOS_ROLE_DESK], tl.edge = g->colour[GLOS_ROLE_FRAME];
        tl.face = g->colour[GLOS_ROLE_TITLE], tl.text = g->colour[GLOS_ROLE_TITLE_TEXT];
        tl.face_off = g->colour[GLOS_ROLE_TITLE_OFF], tl.text_off = g->colour[GLOS_ROLE_TITLE_OFF_TEXT];
        tl.mark = g->colour[GLOS_ROLE_CLOSE], tl.bar = g->colour[GLOS_ROLE_BAR];
        tl.bar_text = g->colour[GLOS_ROLE_BAR_TEXT], tl.bar_on = g->colour[GLOS_ROLE_BAR_ON];
        tl.bar_on_text = g->colour[GLOS_ROLE_BAR_ON_TEXT], tl.ground = g->colour[GLOS_ROLE_FACE];
        tl.light = g->colour2[GLOS_ROLE2_LIGHT], tl.shade = g->colour[GLOS_ROLE_SHADE];
        tl.title2 = g->colour2[GLOS_ROLE2_TITLE2], tl.desk2 = g->colour2[GLOS_ROLE2_DESK2];
        tl.glow = g->colour2[GLOS_ROLE2_GLOW], tl.shadow = g->colour2[GLOS_ROLE2_SHADOW];
        tl.style.frame = (u8)g->frame, tl.style.fill = (u8)g->title_fill, tl.style.centre = (u8)g->title_align;
        tl.style.bevel = (u8)g->bevel, tl.style.corner = (u8)g->corner, tl.style.shadow = (u8)g->shadow;
        tl.style.face = (u8)g->face;
        tl.border = g->border, tl.title = g->title, tl.box = 10;
        tl.accent = g->colour[GLOS_ROLE_MARK], tl.bar_dim = tl.bar_text;      /* (the task bar's: not a child's) */
    }
    if (g->box > 0)                             /* (2.31: GLOS's own side for the boxes) */
        tl.box = g->box;
    *l = wm_look_default;
    frame_look(l, &tl);
}

/* ---- where things are (the area's coordinates) */

static int has_bar(const struct mdi_area *a)
{
    return a->w.win && a->w.win->menubar && !(((struct gui_widget *)a->w.win->menubar)->flags & GUI_HIDDEN);
}

static int maxed_k(const struct mdi_area *a, const struct gui_mdi *k) { return a->maxed && k == a->active; }

static int shows(const struct mdi_area *a, const struct gui_mdi *k)  /* on the area (not behind a maximised one) */
{
    if (!k->win->shown || k->win->closing || !k->placed)
        return 0;
    return !a->maxed || !a->active || !a->active->win->shown || k == a->active;
}

/* An icon by its name made ARGB, as GLOS's window's is given it (icons.c's gui_window_icon): 1, or 0: no such icon. */
static int icon_px(const char *name, u32 *px)
{
    const unsigned char *ic = name[0] ? gui_icon(name, 0) : NULL;
    int i;
    for (i = 0; ic && i < GUI_ICON_W * GUI_ICON_W; i++)
        px[i] = ic[i] ? 0xFF000000u | (u32)gfx_palette[ic[i]][0] << 16 | (u32)gfx_palette[ic[i]][1] << 8
                            | gfx_palette[ic[i]][2]
                      : 0;
    return ic != NULL;
}

static const u32 *icon_of(struct gui_mdi *k)  /* its window's (gui_window_icon), kept made */
{
    if (strcmp(k->icon_name, k->win->icon)) {
        snprintf(k->icon_name, sizeof k->icon_name, "%s", k->win->icon);
        k->has_icon = icon_px(k->icon_name, k->icon);
    }
    return k->has_icon ? k->icon : 0;
}

static s32 icon_h(const struct wm_look *l)     /* a minimised child's frame: its title bar alone */
{
    s32 b, th, bx;
    frame_sizes(l, WF_MAX | WF_NOMIN, &b, &th, &bx);
    return 3 * b + th;
}

static void icon_place(const struct mdi_area *a, const struct gui_mdi *k, const struct wm_look *l, struct gfx_rect *r)
{
    int across = a->w.r.w / ICON_W > 0 ? a->w.r.w / ICON_W : 1;
    r->w = ICON_W, r->h = icon_h(l);
    if (k->slot >= 0)
        r->x = k->slot % across * ICON_W, r->y = a->w.r.h - (k->slot / across + 1) * r->h;
    else
        r->x = k->ix, r->y = k->iy;
}

/* A frame at r (the area's): its title bar kept inside (its height wholly, KEEP of it across), so that it can always
   be taken back: where it shows, and where the user moves it. The place kept is the child's own (the area may grow
   again). */
static void keep_in(const struct mdi_area *a, struct gfx_rect *r, s32 bar)
{
    if (r->x + r->w < KEEP)
        r->x = KEEP - r->w;
    if (r->x > a->w.r.w - KEEP)
        r->x = a->w.r.w - KEEP;
    if (r->y > a->w.r.h - bar)
        r->y = a->w.r.h - bar;
    if (r->y < 0)
        r->y = 0;
}

/* k's frame (the area's coordinates) and its WF_ flags: 0 if it has none (maximised under a menu bar). */
static int frame_at(struct mdi_area *a, struct gui_mdi *k, const struct wm_look *l, struct frame *f)
{
    s32 b, th, bx;
    u32 flags = k->win->flags & GUI_W_FIXED ? WF_FIXED : 0;
    memset(f, 0, sizeof *f);
    if (maxed_k(a, k)) {
        if (has_bar(a))
            return 0;
        flags |= WF_MAX;                        /* (no menu bar for its boxes: its title bar stays, its border out
                                                   of sight) */
        frame_sizes(l, flags, &b, &th, &bx);
        f->r.x = -b, f->r.y = -b, f->r.w = a->w.r.w + 2 * b, f->r.h = a->w.r.h + 2 * b;
    } else if (k->min) {
        flags |= WF_MAX | WF_NOMIN;             /* (its boxes: restore and close) */
        icon_place(a, k, l, &f->r);
        frame_sizes(l, flags, &b, &th, &bx);
        keep_in(a, &f->r, 2 * b + th);
    } else {
        frame_sizes(l, flags, &b, &th, &bx);
        f->r.x = k->p.x, f->r.y = k->p.y, f->r.w = k->p.w + 2 * b, f->r.h = k->p.h + 3 * b + th;
        keep_in(a, &f->r, 2 * b + th);
    }
    f->flags = flags;
    f->focus = k == a->active && a->w.win && a->w.win->active;
    f->title = k->win->gw.title;
    f->icon = icon_of(k);
    return 1;
}

static int client_at(struct mdi_area *a, struct gui_mdi *k, const struct wm_look *l, struct gfx_rect *c)
{
    struct frame f;
    if (k->min)
        return 0;
    if (!frame_at(a, k, l, &f)) {
        c->x = 0, c->y = 0, c->w = a->w.r.w, c->h = a->w.r.h;
        return 1;
    }
    frame_client(l, &f, c);
    return 1;
}

/* ---- damage and changes */

static void damage_all(struct mdi_area *a) { gui_damage(&a->w); }

static void damage_at(struct mdi_area *a, const struct gfx_rect *r)
{
    struct gfx_rect d = *r;
    d.x += a->w.r.x, d.y += a->w.r.y;
    if (a->w.win && gfx_rect_cut(&d, &a->w.r))
        gui_damage_rect(a->w.win, &d);
}

static void damage_kid(struct mdi_area *a, struct gui_mdi *k)
{
    struct wm_look l;
    struct frame f;
    struct gfx_rect c;
    look(&l);
    if (frame_at(a, k, &l, &f))
        damage_at(a, &f.r);
    else if (client_at(a, k, &l, &c))
        damage_at(a, &c);
}

static void bar_changed(struct mdi_area *a)
{
    if (a->w.win && a->w.win->menubar)
        gui_damage((struct gui_widget *)a->w.win->menubar);    /* (its titles move over for an icon, or back) */
}

static void title_join(struct mdi_area *a)     /* the parent's title, joined to its maximised child's */
{
    struct gui_window *p = a->w.win;
    char t[160];
    if (!p || !p->id)
        return;
    if (a->style & GUI_MDI_OWN_TITLE)           /* (M4: the parent's own, whatever is maximised) */
        snprintf(t, sizeof t, "%s", p->gw.title);
    else if (a->maxed && a->active && a->active->win->shown && a->style & GUI_MDI_DOC_TITLE)
        snprintf(t, sizeof t, "%s - %s", a->active->win->gw.title, p->gw.title);        /* (GLOS's apps' order) */
    else if (a->maxed && a->active && a->active->win->shown)
        snprintf(t, sizeof t, "%s - [%s]", p->gw.title, a->active->win->gw.title);
    else
        snprintf(t, sizeof t, "%s", p->gw.title);
    if (!strcmp(t, a->said))
        return;
    snprintf(a->said, sizeof a->said, "%s", t);
    glos_set_text(p->id, GLOS_PROP_WIN_TITLE, t);
}

static void menu_build(struct mdi_area *a);

/* The children's `active` (their widgets' focus shown): the active one's while the area has its parent's keyboard. */
static void sync(struct mdi_area *a)
{
    struct gui_window *p = a->w.win;
    int i, has = p && p->active && p->focus == &a->w;
    for (i = 0; i < a->n; i++) {
        struct gui_mdi *k = a->kids[i];
        int on = has && k == a->active && !k->min && k->win->shown;
        if (k->win->active != on) {
            k->win->active = on;
            gui_active_changed(k->win);
        }
    }
}

/* k's window the size its client area shows at (maximised: the area's), and told so (tell) if that changed. */
static void set_size(struct gui_mdi *k, int w, int h, int tell)
{
    struct gui_window *win = k->win;
    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;
    if (win->w == w && win->h == h)
        return;
    win->w = w, win->h = h;
    win->relayout = 1;
    if (tell && win->on_resize)
        win->on_resize(win);
}

static void fit(struct mdi_area *a, struct gui_mdi *k, const struct wm_look *l)
{
    struct gfx_rect c;
    if (k->placed && client_at(a, k, l, &c))
        set_size(k, c.w, c.h, 1);
}

/* Everything again: sizes, the parent's title, the bar, the drawing, the keyboard, the Window menu. */
static void again(struct mdi_area *a)
{
    struct wm_look l;
    int i;
    look(&l);
    for (i = 0; i < a->n; i++)
        fit(a, a->kids[i], &l);
    title_join(a);
    bar_changed(a);
    damage_all(a);
    sync(a);
    menu_build(a);
}

static void raise(struct mdi_area *a, struct gui_mdi *k)
{
    int i;
    for (i = 0; i < a->n && a->z[i] != k; i++)
        ;
    if (i == a->n)
        return;
    for (; i + 1 < a->n; i++)
        a->z[i] = a->z[i + 1];
    a->z[a->n - 1] = k;
}

static void activate(struct mdi_area *a, struct gui_mdi *k)
{
    struct gui_mdi *was = a->active;
    if (k) {
        raise(a, k);
        if (a->maxed)
            k->min = 0;                         /* (while maximised, as Windows: the next is maximised too) */
    }
    a->active = k;
    if (!k)
        a->maxed = 0;
    again(a);
    if (k != was && !a->dying)
        gui_send(&a->w, GUI_ON_SELECT);
}

/* The front-most shown child but k, one not minimised first; NULL: none. */
static struct gui_mdi *next_front(struct mdi_area *a, struct gui_mdi *k)
{
    struct gui_mdi *any = NULL;
    int i;
    for (i = a->n - 1; i >= 0; i--) {
        struct gui_mdi *o = a->z[i];
        if (o == k || !o->win->shown || o->win->closing)
            continue;
        if (!o->min)
            return o;
        if (!any)
            any = o;
    }
    return any;
}

/* Its place: below and right of the one made before it (by a title bar and a border), back to the corner when it
   wouldn't fit. */
static void place(struct mdi_area *a, struct gui_mdi *k, const struct wm_look *l)
{
    s32 b, th, bx;
    struct gui_mdi *last = NULL;
    int i, x = 0, y = 0, fw, fh;
    frame_sizes(l, 0, &b, &th, &bx);
    for (i = 0; i < a->n && a->kids[i] != k; i++)
        if (a->kids[i]->placed && !a->kids[i]->min)
            last = a->kids[i];
    fw = k->win->w + 2 * b, fh = k->win->h + 3 * b + th;
    if (last) {                                 /* (its frame's corner and a step: a title bar and a border) */
        x = last->p.x + th + b, y = last->p.y + th + b;
        if (x + fw > a->w.r.w || y + fh > a->w.r.h)
            x = y = 0;
    }
    k->p.x = x, k->p.y = y, k->p.w = k->win->w, k->p.h = k->win->h;
    k->placed = 1;
}

static void set_frame(struct mdi_area *a, struct gui_mdi *k, const struct gfx_rect *fr, const struct wm_look *l, int tell)
{
    s32 b, th, bx;
    frame_sizes(l, k->win->flags & GUI_W_FIXED ? WF_FIXED : 0, &b, &th, &bx);
    k->p.x = fr->x, k->p.y = fr->y;
    k->p.w = fr->w - 2 * b > 1 ? fr->w - 2 * b : 1;
    k->p.h = fr->h - 3 * b - th > 1 ? fr->h - 3 * b - th : 1;
    if (!k->min && !maxed_k(a, k))
        set_size(k, k->p.w, k->p.h, tell);
}

static int free_slot(struct mdi_area *a, struct gui_mdi *k)
{
    int s, i, used;
    for (s = 0;; s++) {
        for (used = 0, i = 0; i < a->n && !used; i++)
            used = a->kids[i] != k && a->kids[i]->min && a->kids[i]->slot == s;
        if (!used)
            return s;
    }
}

static void set_state(struct mdi_area *a, struct gui_mdi *k, int state)
{
    if (!k->win->shown) {                       /* (not shown yet: so when it is; maximised, the children are) */
        if (state == GLOS_WS_MIN && !k->min)
            k->min = 1, k->slot = free_slot(a, k);
        else if (state != GLOS_WS_MIN)
            k->min = 0;
        if (state == GLOS_WS_MAX) {
            a->maxed = 1;
            again(a);
        }
        return;
    }
    if (state == GLOS_WS_MAX) {
        k->min = 0;
        a->maxed = 1;
        if (a->active != k)
            activate(a, k);
        else
            again(a);
    } else if (state == GLOS_WS_NORMAL) {
        if (k->min) {
            k->min = 0;
            if (a->maxed && a->active != k) {
                activate(a, k);
                return;
            }
        } else if (maxed_k(a, k)) {
            a->maxed = 0;
        }
        again(a);
    } else if (state == GLOS_WS_MIN && !k->min) {
        if (maxed_k(a, k))
            a->maxed = 0;
        k->min = 1;
        k->slot = free_slot(a, k);
        if (a->active == k) {                   /* (the next one up active, if any isn't minimised) */
            struct gui_mdi *o = next_front(a, k);
            if (o && !o->min) {
                activate(a, o);
                return;
            }
        }
        again(a);
    }
}

static void ask_close(struct gui_mdi *k)
{
    struct gui_window *w = k->win;
    if (w->on_close)
        w->on_close(w);
    else
        gui_close(w);
}

static void step(struct mdi_area *a, int by)    /* Ctrl+F6, Ctrl+Tab: the next shown child, in the order made */
{
    int at = -1, i, k;
    for (i = 0; i < a->n; i++)
        if (a->kids[i] == a->active)
            at = i;
    if (at < 0)
        at = by > 0 ? a->n - 1 : 0;
    for (i = 1; i <= a->n; i++) {
        k = ((at + by * i) % a->n + a->n) % a->n;
        if (a->kids[k]->win->shown && !a->kids[k]->win->closing) {
            if (a->kids[k] != a->active)
                activate(a, a->kids[k]);
            return;
        }
    }
}

/* ---- a child's menu (its icon in the menu bar while maximised, Alt+minus, the right button on its title) */

static void cmenu_pick(struct gui_widget *w, int id)
{
    struct mdi_area *a = area_of(w);
    struct gui_mdi *k = a ? a->cmenu_for : NULL;
    int i;
    for (i = 0; a && k && i < a->n && a->kids[i] != k; i++)
        ;
    if (!a || !k || i == a->n)
        return;
    switch (id) {
    case C_RESTORE: set_state(a, k, GLOS_WS_NORMAL); break;
    case C_MIN: set_state(a, k, GLOS_WS_MIN); break;
    case C_MAX: set_state(a, k, GLOS_WS_MAX); break;
    case C_CLOSE: ask_close(k); break;
    case C_NEXT: step(a, 1); break;
    }
}

static void child_menu(struct mdi_area *a, struct gui_mdi *k, int x, int y)    /* at x, y of the parent */
{
    int st = k->min ? GLOS_WS_MIN : maxed_k(a, k) ? GLOS_WS_MAX : GLOS_WS_NORMAL;
    if (!a->cmenu) {
        a->cmenu = gui_menu_new();
        gui_menu_item(a->cmenu, GUI_T("&Restore"), C_RESTORE, NULL);
        gui_menu_item(a->cmenu, GUI_T("Mi&nimise"), C_MIN, NULL);
        gui_menu_item(a->cmenu, GUI_T("Ma&ximise"), C_MAX, NULL);
        gui_menu_sep(a->cmenu);
        gui_menu_item(a->cmenu, GUI_T("&Close"), C_CLOSE, "Ctrl+F4");
        gui_menu_sep(a->cmenu);
        gui_menu_item(a->cmenu, GUI_T("Nex&t"), C_NEXT, "Ctrl+F6");
        gui_menu_to(a->cmenu, &a->w, cmenu_pick);
    }
    a->cmenu_for = k;
    gui_menu_enable(a->cmenu, C_RESTORE, st != GLOS_WS_NORMAL);
    gui_menu_enable(a->cmenu, C_MIN, st != GLOS_WS_MIN);
    gui_menu_enable(a->cmenu, C_MAX, st != GLOS_WS_MAX && !(k->win->flags & GUI_W_FIXED));
    gui_popup_menu(a->w.win, a->cmenu, x, y);
}

/* ---- the Window menu */

static void more_on(struct gui_widget *w, int what)
{
    if (what == GUI_ON_CLICK || what == GUI_ON_ACTIVATE)
        gui_end_modal(w->win, w->id);
}

static int more_row;                            /* (the row chosen in More Windows..., read before the dialog goes) */

static void more_list_on(struct gui_widget *w, int what)
{
    if (what == GUI_ON_SELECT)
        more_row = gui_list_get(w);
    else if (what == GUI_ON_ACTIVATE)
        gui_end_modal(w->win, GUI_OK);
}

static void more_choose(struct mdi_area *a)
{
    struct gui_window *d = gui_window(GUI_T("Select Window"), 0, 0, GUI_W_DIALOG);
    struct gui_widget *box, *list, *row;
    struct gui_window *shown[256];
    int i, n = 0, at = 0;
    d->owner = a->w.win;
    box = gui_vbox(d->root, 6, 8);
    gui_label(box, GUI_T("&Windows:"));
    list = gui_list(box, 1, NULL, NULL);
    gui_size(list, 280, 160);
    for (i = 0; i < a->n && n < 256; i++)
        if (a->kids[i]->win->shown && !a->kids[i]->win->closing) {
            const char *cell[1];
            cell[0] = a->kids[i]->win->gw.title;
            if (a->kids[i] == a->active)
                at = n;
            shown[n++] = a->kids[i]->win;
            gui_list_add(list, cell, NULL, NULL);
        }
    gui_list_set(list, at);
    more_row = at;
    gui_on(list, more_list_on, 0);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), more_on, GUI_OK)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), more_on, GUI_CANCEL_R)->flags |= GUI_CANCEL;
    d->focus = list;
    if (gui_modal(d) == GUI_OK && more_row >= 0 && more_row < n) {
        struct gui_mdi *k = kid_of(shown[more_row]);    /* (still a child of this area: closed meanwhile, not) */
        for (i = 0; k && i < a->n && a->kids[i] != k; i++)
            ;
        if (k && i < a->n) {
            if (k->min)
                set_state(a, k, GLOS_WS_NORMAL);
            activate(a, k);
            if (a->w.win && a->w.win->focus != &a->w)
                gui_focus(&a->w);
        }
    }
}

static void wmenu_pick(struct gui_widget *w, int id)
{
    struct mdi_area *a = area_of(w);
    if (!a)
        return;
    if (id == W_CASCADE)
        gui_mdi_arrange(w, GUI_MDI_CASCADE);
    else if (id == W_DOWN)
        gui_mdi_arrange(w, GUI_MDI_TILE_DOWN);
    else if (id == W_ACROSS)
        gui_mdi_arrange(w, GUI_MDI_TILE_ACROSS);
    else if (id == W_ICONS)
        gui_mdi_arrange(w, GUI_MDI_ICONS);
    else if (id == W_MORE)
        more_choose(a);
    else if (id >= W_CHILD && id - W_CHILD < a->n) {    /* (chosen from the list: shown, restored if minimised) */
        struct gui_mdi *k = a->kids[id - W_CHILD];
        if (k->min)
            set_state(a, k, GLOS_WS_NORMAL);
        if (a->active != k)
            activate(a, k);
        if (a->w.win && a->w.win->focus != &a->w)
            gui_focus(&a->w);
    }
}

static void menu_build(struct mdi_area *a)
{
    char t[96];
    int i, j = 0, n;
    if (!a->menu)
        return;
    if (gui_menu_open_now(a->menu)) {           /* (showing: made again when it has gone) */
        a->menu_stale = 1;
        return;
    }
    a->menu_stale = 0;
    gui_menu_clear(a->menu);
    gui_menu_item(a->menu, GUI_T("&Cascade"), W_CASCADE, NULL);
    gui_menu_item(a->menu, GUI_T("Tile &Horizontally"), W_DOWN, NULL);
    gui_menu_item(a->menu, GUI_T("Tile &Vertically"), W_ACROSS, NULL);
    gui_menu_item(a->menu, GUI_T("&Arrange Icons"), W_ICONS, NULL);
    for (i = 0; i < a->n; i++) {
        struct gui_mdi *k = a->kids[i];
        const char *s;
        if (!k->win->shown || k->win->closing)
            continue;
        if (!j)
            gui_menu_sep(a->menu);
        if (j++ >= MORE)
            continue;
        n = snprintf(t, sizeof t, "&%d ", j);
        for (s = k->win->gw.title; *s && n < (int)sizeof t - 2; s++) {    /* (its own "&"s are no letters) */
            if (*s == '&')
                t[n++] = '&';
            t[n++] = *s;
        }
        t[n] = 0;
        gui_menu_item(a->menu, t, W_CHILD + i, NULL);
        if (k == a->active)
            gui_menu_check(a->menu, W_CHILD + i, 1);
    }
    if (j > MORE)
        gui_menu_item(a->menu, GUI_T("&More Windows..."), W_MORE, NULL);
}

/* ---- the pointer */

/* The child at x, y (the area's) from the front, and the part of it there (WH_). */
static struct gui_mdi *hit(struct mdi_area *a, const struct wm_look *l, int x, int y, int *part)
{
    int i;
    for (i = a->n - 1; i >= 0; i--) {
        struct gui_mdi *k = a->z[i];
        struct frame f;
        s32 g;
        if (!shows(a, k))
            continue;
        if (!frame_at(a, k, l, &f)) {
            *part = WH_CLIENT;
            return k;
        }
        g = frame_can(f.flags, WH_SIZE) ? WM_GRAB : 0;
        if (x >= f.r.x - g && y >= f.r.y - g && x < f.r.x + f.r.w + g && y < f.r.y + f.r.h + g) {
            *part = frame_part(l, &f, x, y);
            if (k->min && *part == WH_CLIENT)  /* (no client area: its title bar's line) */
                *part = WH_TITLE;
            return k;
        }
    }
    *part = WH_NONE;
    return NULL;
}

static int shape_of(int part)                   /* the pointer's shape over a frame's part (the window manager's) */
{
    int d = part & 15;
    if (!(part & WH_SIZE))
        return GLOS_CURSOR_ARROW;
    if (d == WD_N || d == WD_S)
        return GLOS_CURSOR_NS;
    if (d == WD_W || d == WD_E)
        return GLOS_CURSOR_EW;
    return d == (WD_N | WD_W) || d == (WD_S | WD_E) ? GLOS_CURSOR_NWSE : GLOS_CURSOR_NESW;
}

static void set_cursor(struct mdi_area *a, int part)
{
    int shape = part == WH_CLIENT ? -1 : shape_of(part);
    if (shape == GLOS_CURSOR_ARROW)
        shape = -1;
    if (shape == a->cursor)
        return;
    gui_win_cursor(a->w.win, shape < 0 ? GLOS_CURSOR_ARROW : shape);    /* (over a client: arrow, its widgets'
                                                   own as they say) */
    a->cursor = shape;
}

static void forward(struct mdi_area *a, struct gui_mdi *k, const struct gui_ev *e, const struct wm_look *l)
{
    struct gfx_rect c;
    struct gui_ev f = *e;
    struct gui_scope sc;
    if (!client_at(a, k, l, &c))
        return;
    f.x = e->x - a->w.r.x - c.x, f.y = e->y - a->w.r.y - c.y;
    gui_scope_base(&sc);                        /* (the child's widgets in their own look, not the area's style) */
    gui_win_mouse(k->win, &f);
    gui_scope_leave(&sc);
}

static void leave_kid(struct mdi_area *a)
{
    if (a->hover)
        gui_win_leave(a->hover->win);
    a->hover = NULL;
}

static void drag_to(struct mdi_area *a, const struct wm_look *l, int x, int y)
{
    struct gui_mdi *k = a->drag_k;
    struct gfx_rect g = a->from, old;
    struct frame f;
    s32 b, th, bx, dx = x - a->px, dy = y - a->py;
    if (!frame_at(a, k, l, &f))
        return;
    old = f.r;
    frame_sizes(l, f.flags, &b, &th, &bx);
    if (a->drag == WH_TITLE) {
        g.x += dx, g.y += dy;
        keep_in(a, &g, 2 * b + th);
        if (k->min)
            k->slot = -1, k->ix = g.x, k->iy = g.y;
        else
            k->p.x = g.x, k->p.y = g.y;
    } else {
        int d = a->drag & 15;
        s32 mw = CLIENT_W + 2 * b, mh = CLIENT_H + 3 * b + th;
        if (d & WD_E)
            g.w += dx;
        if (d & WD_S)
            g.h += dy;
        if (d & WD_W) {
            if (g.w - dx < mw)
                dx = g.w - mw;
            g.x += dx, g.w -= dx;
        }
        if (d & WD_N) {
            if (g.y + dy < 0)
                dy = -g.y;
            if (g.h - dy < mh)
                dy = g.h - mh;
            g.y += dy, g.h -= dy;
        }
        if (g.w < mw)
            g.w = mw;
        if (g.h < mh)
            g.h = mh;
        set_frame(a, k, &g, l, 1);
    }
    damage_at(a, &old);
    if (frame_at(a, k, l, &f))
        damage_at(a, &f.r);
}

static void box_act(struct mdi_area *a, struct gui_mdi *k, int part)
{
    if (part == WH_CLOSE)
        ask_close(k);
    else if (part == WH_MIN)
        set_state(a, k, GLOS_WS_MIN);
    else if (part == WH_MAX)                    /* (maximise, or restore where it shows the restore box) */
        set_state(a, k, k->min || maxed_k(a, k) ? GLOS_WS_NORMAL : GLOS_WS_MAX);
}

static int area_press(struct mdi_area *a, struct gui_ev *e, const struct wm_look *l)
{
    int x = e->x - a->w.r.x, y = e->y - a->w.r.y, part;
    struct gui_mdi *k;
    if (a->cap) {                               /* (another button while one is down in a child) */
        forward(a, a->cap, e, l);
        return 1;
    }
    if (!(k = hit(a, l, x, y, &part)))
        return 1;
    if (a->active != k)
        activate(a, k);
    else
        raise(a, k);
    if (part == WH_CLIENT) {
        a->cap = k;
        forward(a, k, e, l);
        return 1;
    }
    if (e->button == 2 && (part == WH_TITLE || part == WH_BORDER)) {
        child_menu(a, k, e->x, e->y);           /* (the right button on its title: its menu) */
        return 1;
    }
    if (e->button != 1)
        return 1;
    if (part == WH_TITLE && e->clicks == 2) {   /* (a double click on its title: maximised, or back) */
        set_state(a, k, k->min || maxed_k(a, k) ? GLOS_WS_NORMAL : GLOS_WS_MAX);
        return 1;
    }
    if (part == WH_TITLE || part & WH_SIZE || part == WH_CLOSE || part == WH_MAX || part == WH_MIN) {
        struct frame f;
        if (!frame_at(a, k, l, &f) || (part & WH_SIZE && !frame_can(f.flags, WH_SIZE))
            || (part == WH_TITLE && maxed_k(a, k)))     /* (a maximised one stays put) */
            return 1;
        a->drag = part, a->drag_k = k, a->px = x, a->py = y, a->from = f.r;
    }
    return 1;
}

static int area_event(struct gui_widget *w, struct gui_ev *e)
{
    struct mdi_area *a = (struct mdi_area *)w;
    struct wm_look l;
    int part;
    switch (e->type) {
    case GUI_EV_KEY: {
        struct gui_mdi *k = a->active;
        unsigned mods = e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT | GLOS_MOD_SHIFT);
        if (k && k->win->shown && !k->min) {    /* the active child's keys first, in their own look */
            struct gui_scope sc;
            int r;
            gui_scope_base(&sc);
            r = gui_win_key(k->win, e);
            gui_scope_leave(&sc);
            if (r)
                return 1;
        }
        if (!k)
            return 0;
        if ((e->key == KEY_F6 || e->key == GUI_K_TAB) && (mods & ~GLOS_MOD_SHIFT) == GLOS_MOD_CTRL) {
            step(a, mods & GLOS_MOD_SHIFT ? -1 : 1);
            return 1;
        }
        if (e->key == GUI_K_F4 && mods == GLOS_MOD_CTRL) {
            ask_close(k);
            return 1;
        }
        if (e->key == KEY_MINUS && mods == GLOS_MOD_ALT) {     /* its menu, under its icon or its title bar */
            struct frame f;
            look(&l);
            if (!frame_at(a, k, &l, &f)) {
                struct gui_widget *bar = (struct gui_widget *)a->w.win->menubar;
                child_menu(a, k, bar->r.x + 2, bar->r.y + bar->r.h);
            } else {
                struct gfx_rect c;
                frame_client(&l, &f, &c);
                child_menu(a, k, a->w.r.x + f.r.x, a->w.r.y + (k->min ? f.r.y + f.r.h : c.y));
            }
            return 1;
        }
        if (k->min && (e->key == GUI_K_ENTER || e->key == GUI_K_KPENTER) && !mods) {
            set_state(a, k, GLOS_WS_NORMAL);
            return 1;
        }
        return 0;
    }
    case GUI_EV_FOCUS:
    case GUI_EV_BLUR:
        sync(a);
        return 1;
    case GUI_EV_PRESS:
        look(&l);
        return area_press(a, e, &l);
    case GUI_EV_RELEASE:
        look(&l);
        if (a->cap) {
            struct gui_mdi *k = a->cap;
            if (!e->buttons)
                a->cap = NULL;
            forward(a, k, e, &l);
        } else if (a->drag && !(a->drag & WH_SIZE) && a->drag != WH_TITLE) {
            struct gui_mdi *k = a->drag_k;      /* (a box: acted on if let go on it) */
            int was = a->drag;
            a->drag = 0;
            if (hit(a, &l, e->x - a->w.r.x, e->y - a->w.r.y, &part) == k && part == was)
                box_act(a, k, was);
        }
        if (!e->buttons)
            a->drag = 0, a->drag_k = NULL;
        return 1;
    case GUI_EV_MOVE: {
        struct gui_mdi *k;
        look(&l);
        if (a->cap) {
            forward(a, a->cap, e, &l);
            return 1;
        }
        if (a->drag == WH_TITLE || a->drag & WH_SIZE) {
            drag_to(a, &l, e->x - a->w.r.x, e->y - a->w.r.y);
            return 1;
        }
        if (a->drag)
            return 1;
        k = hit(a, &l, e->x - a->w.r.x, e->y - a->w.r.y, &part);
        set_cursor(a, k ? part : WH_NONE);
        if (k && part == WH_CLIENT) {
            if (a->hover != k)
                leave_kid(a);
            a->hover = k;
            forward(a, k, e, &l);
        } else {
            leave_kid(a);
        }
        return 1;
    }
    case GUI_EV_LEAVE:
        leave_kid(a);
        if (a->cursor >= 0)
            gui_win_cursor(a->w.win, GLOS_CURSOR_ARROW);
        a->cursor = -1;
        return 1;
    case GUI_EV_WHEEL: {
        struct gui_mdi *k;
        struct gfx_rect c;
        look(&l);
        k = hit(a, &l, e->x - a->w.r.x, e->y - a->w.r.y, &part);
        if (k && part == WH_CLIENT && client_at(a, k, &l, &c)) {
            struct gui_ev f = *e;
            struct gui_scope sc;
            int r;
            f.x = e->x - a->w.r.x - c.x, f.y = e->y - a->w.r.y - c.y;
            gui_scope_base(&sc);
            r = gui_win_wheel(k->win, &f);
            gui_scope_leave(&sc);
            return r;
        }
        return 0;
    }
    }
    return 0;
}

/* ---- the area: drawn, measured, laid out, gone */

static void area_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct mdi_area *a = (struct mdi_area *)w;
    struct wm_look l;
    int i;
    if (!GUI_CLEAR(w))                          /* (its ground; a style's picture or transparency leaves it) */
        gfx_fill(s, w->r.x, w->r.y, w->r.w, w->r.h, GUI_SHADE);
    if (!a->n)
        return;
    look(&l);
    for (i = 0; i < a->n; i++) {                /* from the back: its frame, then its pixels */
        struct gui_mdi *k = a->z[i];
        struct gui_window *cw = k->win;
        struct frame f;
        struct gfx_rect c;
        if (!shows(a, k))
            continue;
        if (frame_at(a, k, &l, &f)) {
            f.r.x += w->r.x, f.r.y += w->r.y;
            frame_draw(&l, s, &f);
        }
        if (!client_at(a, k, &l, &c))
            continue;
        c.x += w->r.x, c.y += w->r.y;
        if (cw->back_mem && cw->back.w == c.w && cw->back.h == c.h && cw->back.fmt.bpp == s->fmt.bpp)
            gfx_blit(s, c.x, c.y, &cw->back, 0, 0, c.w, c.h);
        else                                    /* (not drawn yet: its face) */
            gfx_fill(s, c.x, c.y, c.w, c.h, GUI_FACE);
    }
}

static void area_measure(struct gui_widget *w, int *pw, int *ph)
{
    (void)w;
    *pw = 2 * ICON_W, *ph = 120;
}

static void area_layout(struct gui_widget *w)   /* its size (it may be new): the children placed and fitted */
{
    struct mdi_area *a = (struct mdi_area *)w;
    struct wm_look l;
    int i;
    if (!a->n || w->r.w <= 0 || w->r.h <= 0)
        return;
    look(&l);
    for (i = 0; i < a->n; i++) {
        struct gui_mdi *k = a->kids[i];
        if (!k->win->shown)
            continue;
        if (!k->placed)                         /* (shown before the area had a size: placed now, and fitted, as a
                                                   child maximised before its window was shown fills the area: M3) */
            place(a, k, &l);
        fit(a, k, &l);
    }
    damage_all(a);
}

static void area_destroy(struct gui_widget *w)
{
    struct mdi_area *a = (struct mdi_area *)w;
    a->dying = 1;
    while (a->n)                                /* (the area taken out of a window that stays: its children go) */
        gui_close(a->kids[a->n - 1]->win);
    if (a->w.win && a->w.win->mdi == &a->rec)
        a->w.win->mdi = NULL;
    if (a->menu) {                              /* (the app's menu: emptied, no longer the area's) */
        gui_menu_clear(a->menu);
        gui_menu_to(a->menu, NULL, NULL);
    }
    if (a->cmenu)
        gui_menu_free(a->cmenu);
    free(a->kids);
    free(a->z);
}

static const struct gui_class area_class = { "mdi", GUI_C_FOCUS, area_draw, area_event, area_measure, area_layout,
                                             area_destroy };

/* ---- core.c's questions (gui_mdi_ops) */

static void m_children(struct gui_window *p)
{
    struct mdi_area *a = p->mdi->area;
    struct wm_look l;
    int i, looked = 0;
    if (a->menu_stale)
        menu_build(a);
    for (i = 0; i < a->n; i++) {
        struct gui_mdi *k = a->kids[i];
        struct gfx_rect b[GUI_PAINT_RECTS], c;
        int n, j;
        if (!shows(a, k) || k->min)
            continue;
        if (!(n = gui_win_paint(k->win, &p->back.fmt, b)))
            continue;
        if (!looked)
            look(&l), looked = 1;
        if (!client_at(a, k, &l, &c))
            continue;
        for (j = 0; j < n; j++) {
            b[j].x += c.x, b[j].y += c.y;
            damage_at(a, &b[j]);
        }
    }
}

static void m_shown(struct gui_window *w, int on)
{
    struct gui_mdi *k = w->mdi;
    struct mdi_area *a = k->area;
    if (on) {
        if (!k->placed && a->w.r.w > 0 && a->w.r.h > 0) {
            struct wm_look l;
            look(&l);
            place(a, k, &l);
        }
        activate(a, k);
        if (a->w.win && a->w.win->focus != &a->w)       /* (a child shown has the keyboard, as a window shown does) */
            gui_focus(&a->w);
        return;
    }
    if (a->cap == k)
        a->cap = NULL;
    if (a->hover == k)
        a->hover = NULL;
    if (a->drag_k == k)
        a->drag = 0, a->drag_k = NULL;
    if (a->active == k)
        activate(a, next_front(a, k));
    else
        again(a);
}

static void m_title(struct gui_window *w)
{
    if (w->flags & GUI_W_CHILD) {
        struct gui_mdi *k = w->mdi;
        damage_kid(k->area, k);
        if (maxed_k(k->area, k))
            title_join(k->area);
        menu_build(k->area);
    } else {
        title_join(w->mdi->area);
    }
}

static int m_origin(struct gui_window *w, int *x, int *y)
{
    struct gui_mdi *k = w->mdi;
    struct mdi_area *a = k->area;
    struct wm_look l;
    struct gfx_rect c;
    int ox, oy;
    if (!w->shown || !k->placed || !a->w.win || gui_origin(a->w.win, &ox, &oy) != 0)
        return -1;
    look(&l);
    if (!client_at(a, k, &l, &c))
        return -1;
    *x = ox + a->w.r.x + c.x, *y = oy + a->w.r.y + c.y;
    return 0;
}

static void m_resize(struct gui_window *w, int cw, int ch)
{
    struct gui_mdi *k = w->mdi;
    struct mdi_area *a = k->area;
    k->p.w = cw > 1 ? cw : 1, k->p.h = ch > 1 ? ch : 1;
    if (!k->placed) {
        w->w = k->p.w, w->h = k->p.h;
        return;
    }
    if (k->min || maxed_k(a, k))                /* (its size when it is shown normal again) */
        return;
    damage_kid(a, k);
    set_size(k, k->p.w, k->p.h, 0);
    damage_kid(a, k);
}

static void m_closed(struct gui_window *w)
{
    struct gui_mdi *k;
    struct mdi_area *a;
    int i, was;
    if (!(w->flags & GUI_W_CHILD)) {            /* (the parent: its children go first, telling nothing) */
        w->mdi->area->dying = 1;
        return;
    }
    k = w->mdi, a = k->area;
    for (i = 0; i < a->n && a->kids[i] != k; i++)
        ;
    for (; i + 1 < a->n; i++)
        a->kids[i] = a->kids[i + 1];
    for (i = 0; i < a->n && a->z[i] != k; i++)
        ;
    for (; i + 1 < a->n; i++)
        a->z[i] = a->z[i + 1];
    a->n--;
    if (a->cap == k)
        a->cap = NULL;
    if (a->hover == k)
        a->hover = NULL;
    if (a->drag_k == k)
        a->drag = 0, a->drag_k = NULL;
    if (a->cmenu_for == k)
        a->cmenu_for = NULL;
    was = a->active == k;
    if (was)
        a->active = NULL;
    w->mdi = NULL;
    free(k);
    if (a->dying)
        return;
    if (was) {                                  /* (GUI_ON_SELECT: another active, or none) */
        struct gui_mdi *o = next_front(a, NULL);
        activate(a, o);
        if (!o)
            gui_send(&a->w, GUI_ON_SELECT);
    } else {
        again(a);
    }
    if (!a->n)
        gui_send(&a->w, GUI_ON_CLOSE);
}

static void m_active(struct gui_window *p)
{
    struct mdi_area *a = p->mdi->area;
    sync(a);
    damage_all(a);                              /* (the active child's title bar drawn as the focus's, or not) */
    if (a->maxed)
        bar_changed(a);
}

static void m_reveal(struct gui_window *w)
{
    struct gui_mdi *k = w->mdi;
    struct mdi_area *a = k->area;
    if (!w->shown)
        return;
    if (k->min)
        set_state(a, k, GLOS_WS_NORMAL);
    gui_mdi_activate(w);
}

/* The menu bar while a child is maximised: its icon at the left end, its boxes at the right (the window manager's,
   in a frame whose title bar is the bar's row, its title bar's height and boxes no larger than the bar allows). */
static int bar_frame(struct mdi_area *a, struct gui_widget *bar, struct wm_look *l, struct frame *f)
{
    s32 b, th, bx, room = bar->r.h - 3;
    look(l);
    if (l->title_h > room)
        l->title_h = room;
    if (l->box > l->title_h - 4)
        l->box = l->title_h - 4;
    frame_sizes(l, WF_MAX, &b, &th, &bx);
    memset(f, 0, sizeof *f);
    f->flags = WF_MAX | (a->active->win->flags & GUI_W_FIXED ? WF_FIXED : 0);
    f->focus = a->w.win->active;
    f->title = "";
    f->r.w = 3 * th + 2 * b + 8;
    f->r.x = bar->r.x + bar->r.w - 2 - f->r.w + b;
    f->r.y = bar->r.y + (bar->r.h - 1 - th) / 2 - b;
    f->r.h = 3 * b + th;
    return 1;
}

static int bar_shows(struct mdi_area *a) { return a->maxed && a->active && a->active->win->shown && has_bar(a); }

static int m_bar_lead(struct gui_window *p) { return bar_shows(p->mdi->area) ? LEAD : 0; }

static void m_bar_draw(struct gui_widget *bar, struct gfx_surface *s)
{
    struct mdi_area *a = bar->win->mdi->area;
    struct wm_look l;
    struct frame f;
    struct gfx_rect keep = s->clip, r;
    u32 px[GUI_ICON_W * GUI_ICON_W];
    const u32 *ic;
    if (!bar_shows(a))
        return;
    bar_frame(a, bar, &l, &f);
    ic = icon_of(a->active);
    if (!ic && (icon_px(bar->win->icon, px) || icon_px("file", px)))     /* (none of its own: the parent's, else a
                                                   page's) */
        ic = px;
    if (ic)
        frame_icon(s, bar->r.x + 4, bar->r.y + (bar->r.h - 1 - GUI_ICON_W) / 2, ic);
    if (frame_box(&l, &f, WH_MIN, &r) || frame_box(&l, &f, WH_MAX, &r) || frame_box(&l, &f, WH_CLOSE, &r)) {
        r.w = bar->r.x + bar->r.w - 2 - r.x;
        gfx_rect_cut(&r, &keep);
        gfx_clip(s, &r);
        frame_draw(&l, s, &f);
        gfx_clip(s, &keep);
    }
}

static int m_bar_event(struct gui_widget *bar, struct gui_ev *e)
{
    struct mdi_area *a = bar->win->mdi->area;
    struct wm_look l;
    struct frame f;
    int part;
    if (e->type != GUI_EV_PRESS && e->type != GUI_EV_RELEASE)
        return 0;
    if (!bar_shows(a)) {
        a->bar_box = 0;
        return 0;
    }
    bar_frame(a, bar, &l, &f);
    part = frame_part(&l, &f, e->x, e->y);
    if (e->type == GUI_EV_RELEASE) {
        int was = a->bar_box;
        a->bar_box = 0;
        if (was && part == was)
            box_act(a, a->active, was);
        return was != 0;
    }
    if (e->button != 1)
        return 0;
    if (e->x >= bar->r.x && e->x < bar->r.x + LEAD) {   /* its icon: its menu */
        child_menu(a, a->active, bar->r.x + 2, bar->r.y + bar->r.h);
        return 1;
    }
    if (part == WH_CLOSE || part == WH_MAX || part == WH_MIN) {
        a->bar_box = part;
        return 1;
    }
    return 0;
}

static const struct gui_mdi_ops ops = {
    m_children, m_shown, m_title, m_origin, m_resize, m_closed, m_active, m_reveal, m_bar_lead, m_bar_draw,
    m_bar_event,
};

/* ---- the calls */

struct gui_widget *gui_mdi(struct gui_widget *parent)
{
    struct gui_window *win = parent ? parent->win : NULL;
    struct mdi_area *a;
    if (!win || win->flags & GUI_W_CHILD || win->mdi)
        return NULL;
    gui_mdi_ops = &ops;
    a = (struct mdi_area *)gui_new(parent, &area_class, sizeof *a);
    a->rec.area = a;
    a->cursor = -1;
    win->mdi = &a->rec;
    return &a->w;
}

void gui_mdi_style(struct gui_widget *area, int style)
{
    struct mdi_area *a = area_of(area);
    if (!a)
        return;
    a->style = style;
    title_join(a);
}

struct gui_window *gui_mdi_child(struct gui_widget *area, const char *title, int w, int h)
{
    struct mdi_area *a = area_of(area);
    struct gui_window *win;
    struct gui_mdi *k;
    if (!a || !a->w.win)
        return NULL;
    if (a->n == a->room) {
        int room = a->room * 2 + 8;
        struct gui_mdi **kids = realloc(a->kids, (size_t)room * sizeof *kids), **z;
        if (!kids)
            abort();
        a->kids = kids;
        if (!(z = realloc(a->z, (size_t)room * sizeof *z)))
            abort();
        a->z = z;
        a->room = room;
    }
    if (!(k = calloc(1, sizeof *k)))
        abort();
    win = gui_window(title, w, h, GUI_W_CHILD);
    win->owner = a->w.win;                      /* (closed with it; its pop-ups' and dialogs' place) */
    k->area = a, k->win = win, k->slot = -1;
    win->mdi = k;
    a->kids[a->n] = k;
    memmove(a->z + 1, a->z, (size_t)a->n * sizeof *a->z);      /* (at the back until it is shown) */
    a->z[0] = k;
    a->n++;
    return win;
}

struct gui_window *gui_mdi_active(struct gui_widget *area)
{
    struct mdi_area *a = area_of(area);
    return a && a->active ? a->active->win : NULL;
}

void gui_mdi_activate(struct gui_window *child)
{
    struct gui_mdi *k = kid_of(child);
    struct mdi_area *a = k ? k->area : NULL;
    if (!a || !child->shown)
        return;
    if (a->active != k)
        activate(a, k);
    if (a->w.win && a->w.win->focus != &a->w)
        gui_focus(&a->w);
}

/* Cascade and tiles: the shown children that aren't minimised, in the order made (cascaded, the active one last); the
   minimised ones' rows at the foot left to them. */
void gui_mdi_arrange(struct gui_widget *area, int how)
{
    struct mdi_area *a = area_of(area);
    struct gui_mdi **list;
    struct wm_look l;
    int i, n = 0, aw, ah, rows = 0, mins = 0;
    s32 b, th, bx;
    if (!a || !a->n || a->w.r.w <= 0)
        return;
    look(&l);
    if (how == GUI_MDI_ICONS) {
        for (i = 0; i < a->n; i++)
            if (a->kids[i]->min && a->kids[i]->win->shown)
                a->kids[i]->slot = mins++;
        again(a);
        return;
    }
    if (how != GUI_MDI_CASCADE && how != GUI_MDI_TILE_ACROSS && how != GUI_MDI_TILE_DOWN)
        return;
    if (!(list = malloc((size_t)a->n * sizeof *list)))
        abort();
    a->maxed = 0;
    for (i = 0; i < a->n; i++) {
        struct gui_mdi *k = a->kids[i];
        if (!k->win->shown || k->win->closing)
            continue;
        if (k->min) {
            mins++;
            continue;
        }
        if (how != GUI_MDI_CASCADE || k != a->active)
            list[n++] = k;
    }
    if (how == GUI_MDI_CASCADE && a->active && !a->active->min && a->active->win->shown)
        list[n++] = a->active;
    if (mins) {                                 /* (the minimised ones' rows kept clear) */
        int across = a->w.r.w / ICON_W > 0 ? a->w.r.w / ICON_W : 1;
        for (i = 0; i < a->n; i++)
            if (a->kids[i]->min && a->kids[i]->slot >= 0 && a->kids[i]->slot / across + 1 > rows)
                rows = a->kids[i]->slot / across + 1;
    }
    aw = a->w.r.w, ah = a->w.r.h - rows * icon_h(&l);
    if (ah < icon_h(&l))
        ah = icon_h(&l);
    frame_sizes(&l, 0, &b, &th, &bx);
    if (how == GUI_MDI_CASCADE) {
        int stepxy = th + b, fw = aw * 3 / 4, fh = ah * 3 / 4, m, mx;
        m = stepxy > 0 ? (ah - fh) / stepxy + 1 : 1;
        mx = stepxy > 0 ? (aw - fw) / stepxy + 1 : 1;
        if (mx < m)
            m = mx;
        if (m < 1)
            m = 1;
        for (i = 0; i < n; i++) {
            struct gfx_rect g;
            g.x = g.y = i % m * stepxy, g.w = fw, g.h = fh;
            set_frame(a, list[i], &g, &l, 1);
            raise(a, list[i]);
        }
    } else {
        int per = 1, lines, line, j, at = 0;
        if (n <= 3)
            per = n;
        else
            while (per * per < n)
                per++;
        lines = n ? (n + per - 1) / per : 0;
        for (line = 0; line < lines; line++) {
            int cnt = line < lines - 1 ? per : n - per * (lines - 1);
            for (j = 0; j < cnt; j++, at++) {
                struct gfx_rect g;
                if (how == GUI_MDI_TILE_ACROSS) {
                    g.x = aw * j / cnt, g.w = aw * (j + 1) / cnt - g.x;
                    g.y = ah * line / lines, g.h = ah * (line + 1) / lines - g.y;
                } else {
                    g.y = ah * j / cnt, g.h = ah * (j + 1) / cnt - g.y;
                    g.x = aw * line / lines, g.w = aw * (line + 1) / lines - g.x;
                }
                set_frame(a, list[at], &g, &l, 1);
            }
        }
        if (a->active)
            raise(a, a->active);
    }
    free(list);
    again(a);
}

int gui_mdi_state(struct gui_window *child, int state)
{
    struct gui_mdi *k = kid_of(child);
    if (!k || (state != GLOS_WS_NORMAL && state != GLOS_WS_MIN && state != GLOS_WS_MAX))
        return -1;
    if (state == GLOS_WS_MAX && child->flags & GUI_W_FIXED)
        return -1;
    set_state(k->area, k, state);
    return 0;
}

int gui_mdi_get_state(struct gui_window *child)
{
    struct gui_mdi *k = kid_of(child);
    if (!k)
        return -1;
    return k->min ? GLOS_WS_MIN : maxed_k(k->area, k) ? GLOS_WS_MAX : GLOS_WS_NORMAL;
}

void gui_mdi_menu(struct gui_widget *area, struct gui_menu *menu)
{
    struct mdi_area *a = area_of(area);
    if (!a)
        return;
    if (a->menu && a->menu != menu)
        gui_menu_to(a->menu, NULL, NULL);
    a->menu = menu;
    if (menu)
        gui_menu_to(menu, &a->w, wmenu_pick);
    menu_build(a);
}

int gui_mdi_count(struct gui_widget *area)
{
    struct mdi_area *a = area_of(area);
    return a ? a->n : 0;
}

struct gui_window *gui_mdi_at(struct gui_widget *area, int i)
{
    struct mdi_area *a = area_of(area);
    return a && i >= 0 && i < a->n ? a->kids[i]->win : NULL;
}

int gui_mdi_close_all(struct gui_widget *area)
{
    struct mdi_area *a = area_of(area);
    if (!a)
        return -1;
    for (;;) {
        struct gui_window *w = NULL;
        int i;
        for (i = a->n - 1; i >= 0 && !w; i--)   /* (the front one first; one closing later already is gone) */
            if (!a->z[i]->win->closing)
                w = a->z[i]->win;
        if (!w)
            return 0;
        ask_close(w->mdi);
        for (i = 0; i < a->n; i++)
            if (a->kids[i]->win == w && !w->closing)
                return -1;
    }
}

/* "mdi1 ACTIVE MAXED", then a child at a time in the order made: ";X Y W H S Z" (shown normal: its frame's corner in
   the area and its client area's size; S n or m; Z its place from the back), a minimised one's place after it (its
   slot, or -1 X Y). */
int gui_mdi_save(struct gui_widget *area, char *buf, int room)
{
    struct mdi_area *a = area_of(area);
    int n, i, at = -1;
    if (!a || room <= 0)
        return -1;
    for (i = 0; i < a->n; i++)
        if (a->kids[i] == a->active)
            at = i;
    n = snprintf(buf, (size_t)room, "mdi1 %d %d", at, a->maxed);
    for (i = 0; i < a->n && n < room; i++) {
        struct gui_mdi *k = a->kids[i];
        int z;
        for (z = 0; z < a->n && a->z[z] != k; z++)
            ;
        n += snprintf(buf + n, (size_t)(room - n), ";%d %d %d %d %c %d", k->p.x, k->p.y, k->p.w, k->p.h,
                      k->min ? 'm' : 'n', z);
        if (k->min && n < room)
            n += k->slot >= 0 ? snprintf(buf + n, (size_t)(room - n), " %d", k->slot)
                              : snprintf(buf + n, (size_t)(room - n), " -1 %d %d", k->ix, k->iy);
    }
    return n < room ? n : -1;
}

int gui_mdi_load(struct gui_widget *area, const char *text)
{
    struct mdi_area *a = area_of(area);
    int at, maxed, i, zs[256];
    const char *q;
    if (!a || sscanf(text, "mdi1 %d %d", &at, &maxed) != 2)
        return -1;
    for (i = 0; i < 256; i++)
        zs[i] = -1;
    for (i = 0, q = strchr(text, ';'); q && i < a->n; i++, q = strchr(q + 1, ';')) {
        struct gui_mdi *k = a->kids[i];
        int x, y, w, h, z, s = -1, ix = 0, iy = 0, got;
        char st;
        got = sscanf(q + 1, "%d %d %d %d %c %d %d %d %d", &x, &y, &w, &h, &st, &z, &s, &ix, &iy);
        if (got < 6 || w < 1 || h < 1 || (st != 'n' && st != 'm'))
            continue;                           /* (nonsense: this child passed over) */
        k->p.x = x, k->p.y = y, k->p.w = w, k->p.h = h, k->placed = 1;
        k->min = st == 'm';
        k->slot = k->min && got >= 7 ? s : -1;
        if (k->min && k->slot < 0)
            k->ix = got >= 9 ? ix : 0, k->iy = got >= 9 ? iy : 0;
        if (k->min && got < 7)
            k->slot = free_slot(a, k);
        if (!k->min)
            set_size(k, w, h, 1);
        if (z >= 0 && z < 256 && i < 256)
            zs[i] = z;
    }
    for (i = 0; i < 256; i++) {                 /* (their order: each raised from the back's up) */
        int k;
        for (k = 0; k < a->n && k < 256; k++)
            if (zs[k] == i)
                raise(a, a->kids[k]);
    }
    a->maxed = 0;
    if (at >= 0 && at < a->n && a->kids[at]->win->shown) {
        a->maxed = maxed != 0 && !a->kids[at]->min;
        if (a->active != a->kids[at])
            activate(a, a->kids[at]);
        else
            again(a);
    } else {
        again(a);
    }
    return 0;
}
