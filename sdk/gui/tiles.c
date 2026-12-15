/* Tiles (gui.h's gui_tiles; 2026-12-11, the Start menu's groups and sizes: docs/v1/phase-d.md D3). An app's things
 * as tiles in groups, each group under its name: a small tile is one cell (its big icon, or its small one), a medium
 * one two cells by two (its big icon over its name). The cells are as many across as the widget is wide (an even
 * number, two at least); a group's tiles are placed in the model's order, each at the first free place after the
 * one before it that it fits (a medium one at an even column), so small ones fill in beside medium ones.
 *
 * Keys: the arrows go to the nearest tile that way (across groups), Home and End to the first and last, PgUp and
 * PgDn a page; Enter, or a double press: GUI_ON_ACTIVATE; the current tile changed: GUI_ON_SELECT. A tile pressed
 * and dragged past a few pixels is moved where it is let go: before the tile there, at a group's end (its empty
 * part, or its name), or below the last group (a new group); the model's move says where, the app moves it and
 * calls gui_tiles_changed. Esc while dragging, or a release where it was, moves nothing. A vertical scroll bar when
 * they are taller than the widget. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "guiint.h"

#define CELL (GUI_BIG_W + 10)           /* a cell's side, the gap between tiles in it */
#define GAP  4                          /* between two tiles */
#define DRAG 4                          /* pixels a press moves before it is a drag */

struct place {
    int x, y, w, h;                     /* in the tiles' own space (0, 0: the first group's top left) */
};

struct tiles {
    struct gui_widget w;
    struct gui_tiles_model m;
    int n, ng, cols;                    /* tiles, groups, cells across (laid out for these) */
    int lay_w;                          /* the width they were laid out for (-1: lay out again) */
    struct place *at;                   /* each tile's place */
    int *ord;                           /* the tiles in the order shown (by group, then the model's) */
    int *gtop, *gbot;                   /* each group's top (its name's) and bottom, in the tiles' space */
    int height;                         /* all of them */
    int cur;                            /* the current tile, or -1 */
    unsigned long cur_id;               /* ... its id (kept across a change of the model's) */
    struct gui_sb sb;                   /* pos: the first row of pixels shown */
    int press, px, py, dragging;        /* a tile pressed (-1 none), where, and whether it is being dragged */
    int drop_g, drop_at;                /* while dragging: the group (ng: a new one) and the place in it */
};

#define TL(w) ((struct tiles *)(w))

static int count(struct tiles *t) { int n = t->m.count ? t->m.count(t->m.ctx) : 0; return n > 0 ? n : 0; }
static int groups(struct tiles *t) { int n = t->m.groups ? t->m.groups(t->m.ctx) : 1; return n > 0 ? n : 1; }

static void tile(struct tiles *t, int i, struct gui_tile *out)
{
    memset(out, 0, sizeof *out);
    if (i >= 0 && i < t->n && t->m.tile)
        t->m.tile(t->m.ctx, i, out);
    if (out->group < 0 || out->group >= t->ng)
        out->group = t->ng - 1;
}

static const char *group_name(struct tiles *t, int g)
{
    const char *s = g < t->ng && t->m.group ? t->m.group(t->m.ctx, g) : NULL;
    return s ? s : "";
}

static int head_h(void) { return gui_bold->height + 6; }
static int inner_w(struct tiles *t) { return t->w.r.w - 2 - (t->sb.r.w ? GUI_SB : 0); }

/* Every tile's place: group by group, each tile at the first free place from the last one's that it fits. */
static void lay_out(struct tiles *t)
{
    int g, i, k = 0, y = 0, cols, rows_max;
    unsigned char *busy;
    t->n = count(t), t->ng = groups(t);
    free(t->at), free(t->ord), free(t->gtop), free(t->gbot);
    t->at = calloc((size_t)t->n + 1, sizeof *t->at);
    t->ord = calloc((size_t)t->n + 1, sizeof *t->ord);
    t->gtop = calloc((size_t)t->ng + 1, sizeof *t->gtop);
    t->gbot = calloc((size_t)t->ng + 1, sizeof *t->gbot);
    cols = (inner_w(t) - GAP) / CELL;
    cols = cols < 2 ? 2 : cols & ~1;
    t->cols = cols;
    rows_max = 2 * t->n + 2;
    busy = calloc((size_t)rows_max * (size_t)cols, 1);
    if (!t->at || !t->ord || !t->gtop || !t->gbot || !busy) {
        free(busy);
        t->n = 0;
        return;
    }
    for (g = 0; g < t->ng; g++) {
        int from = 0, used = 0;                 /* (the cell to look from; the rows used) */
        memset(busy, 0, (size_t)rows_max * (size_t)cols);
        t->gtop[g] = y;
        y += group_name(t, g)[0] ? head_h() : GAP;
        for (i = 0; i < t->n; i++) {
            struct gui_tile d;
            int c, s;
            tile(t, i, &d);
            if (d.group != g)
                continue;
            s = d.size == GUI_TILE_MEDIUM ? 2 : 1;
            for (c = from; c < rows_max * cols; c++) {     /* (the first place it fits) */
                int r = c / cols, col = c % cols, ok = 1, a, b;
                if ((s == 2 && (col & 1)) || col + s > cols || r + s > rows_max)
                    continue;
                for (a = 0; a < s && ok; a++)
                    for (b = 0; b < s; b++)
                        ok = ok && !busy[(r + a) * cols + col + b];
                if (!ok)
                    continue;
                for (a = 0; a < s; a++)
                    for (b = 0; b < s; b++)
                        busy[(r + a) * cols + col + b] = 1;
                t->at[i].x = col * CELL + GAP, t->at[i].y = y + r * CELL;
                t->at[i].w = s * CELL - GAP, t->at[i].h = s * CELL - GAP;
                if (r + s > used)
                    used = r + s;
                from = s == 2 ? c : c + 1;      /* (small ones may fill in beside it) */
                break;
            }
            t->ord[k++] = i;
        }
        y += used * CELL;
        t->gbot[g] = y;
        y += GAP;
    }
    free(busy);
    t->height = y;
    t->lay_w = t->w.r.w;
}

static void sb_fit(struct tiles *t)              /* the scroll bar there if they are taller than it */
{
    int h = t->w.r.h - 2;
    t->sb.r.w = 0;
    t->lay_w = -1;
    lay_out(t);
    if (t->height > h) {                         /* (narrower now: laid out again for that) */
        t->sb.r.w = GUI_SB;
        lay_out(t);
    }
    t->sb.r = (struct gfx_rect){ t->w.r.x + t->w.r.w - GUI_SB - 1, t->w.r.y + 1, t->height > h ? GUI_SB : 0, h };
    t->sb.page = h, t->sb.total = t->height;
    gui_sb_clamp(&t->sb);
}

static void show(struct tiles *t, int i);

static void fit(struct tiles *t)
{
    if (t->lay_w != t->w.r.w || !t->at) {
        sb_fit(t);
        show(t, t->cur);
    }
}

/* A tile's rectangle on the window. */
static struct gfx_rect rect(struct tiles *t, int i)
{
    struct gfx_rect r = { t->w.r.x + 1 + t->at[i].x, t->w.r.y + 1 + t->at[i].y - t->sb.pos, t->at[i].w, t->at[i].h };
    return r;
}

static void show(struct tiles *t, int i)        /* scrolled so that tile i is all there */
{
    int top, bot, h = t->w.r.h - 2;
    if (i < 0 || i >= t->n || !t->at || t->lay_w < 0)
        return;                                 /* (not laid out yet: fit() shows it once it is) */
    top = t->at[i].y, bot = top + t->at[i].h;
    {                                           /* (its group's name with the first row) */
        struct gui_tile d;
        tile(t, i, &d);
        if (top - t->gtop[d.group] <= CELL)
            top = t->gtop[d.group];
    }
    if (top < t->sb.pos)
        t->sb.pos = top;
    else if (bot > t->sb.pos + h)
        t->sb.pos = bot - h;
    gui_sb_clamp(&t->sb);
}

static void set_cur(struct tiles *t, int i, int tell)
{
    struct gui_tile d;
    if (i == t->cur)
        return;
    t->cur = i;
    tile(t, i, &d);
    t->cur_id = i >= 0 ? d.id : 0;
    show(t, i);
    gui_damage(&t->w);
    if (tell && t->w.on)
        t->w.on(&t->w, GUI_ON_SELECT);
}

static void draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct tiles *t = TL(w);
    int on = !(w->flags & GUI_DISABLED), focus = gui_is_focus(w), g, k;
    struct gfx_rect frame = w->r, in = { w->r.x + 1, w->r.y + 1, inner_w(t), w->r.h - 2 }, clip = s->clip;
    fit(t);
    gui_field_edge(w, s, &frame, on, 0);        /* (its frame, or a style's border round it: S2) */
    gfx_rect_cut(&in, &clip);
    gfx_clip(s, &in);
    for (g = 0; g < t->ng; g++) {               /* the groups' names */
        const char *name = group_name(t, g);
        int y = w->r.y + 1 + t->gtop[g] - t->sb.pos;
        if (name[0] && y + head_h() > in.y && y < in.y + in.h)
            gui_text_fit(s, w->r.x + 1 + GAP, y + 2, inner_w(t) - 2 * GAP, gui_bold, name, on ? GUI_FIELD_TEXT : GUI_DIM);
    }
    for (k = 0; k < t->n; k++) {
        int i = t->ord[k], side;
        struct gfx_rect r = rect(t, i);
        struct gui_tile d;
        unsigned fg, bg;
        if (r.y >= in.y + in.h || r.y + r.h <= in.y)
            continue;
        tile(t, i, &d);
        bg = i == t->cur ? GUI_CHOSEN : GUI_FACE;
        fg = i == t->cur ? GUI_CHOSEN_TEXT : on ? GUI_TEXT : GUI_DIM;
        if (t->dragging && i == t->press)
            bg = GUI_DIM;                       /* (the one being dragged) */
        gfx_fill(s, r.x, r.y, r.w, r.h, bg);
        gfx_frame(s, r.x, r.y, r.w, r.h, GUI_LINE);
        side = d.big ? GUI_BIG_W : GUI_ICON_W;
        if (d.size == GUI_TILE_MEDIUM) {        /* its big icon, its name under it */
            int iy = r.y + (r.h - side - gui_font->height - 4) / 2;
            if (d.big)
                gui_draw_icon(s, r.x + (r.w - side) / 2, iy, d.big, side);
            else if (d.icon)
                gui_draw_icon_ink(s, r.x + (r.w - side) / 2, iy, d.icon, side, fg);
            if (d.text) {
                int tw = gfx_text_width(gui_font, d.text, -1), room = r.w - 6;
                gui_text_fit(s, r.x + 3 + (tw < room ? (room - tw) / 2 : 0), iy + side + 4, room, gui_font, d.text, fg);
            }
        } else if (d.big) {                     /* a small one: its icon alone (its name is its tooltip) */
            gui_draw_icon(s, r.x + (r.w - side) / 2, r.y + (r.h - side) / 2, d.big, side);
        } else if (d.icon) {
            gui_draw_icon_ink(s, r.x + (r.w - side) / 2, r.y + (r.h - side) / 2, d.icon, side, fg);
        }
        if (focus && i == t->cur) {
            struct gfx_rect f = { r.x + 2, r.y + 2, r.w - 4, r.h - 4 };
            gui_draw_focus(s, &f);
        }
    }
    if (t->dragging && t->drop_g >= 0) {        /* where it would go: a bar before that tile, or after the last */
        int k2, seen = 0, before = -1, last = -1;
        for (k2 = 0; k2 < t->n && before < 0; k2++) {   /* (the target group's drop_at-th tile, or its last) */
            int i = t->ord[k2];
            struct gui_tile d;
            if (i == t->press)
                continue;
            tile(t, i, &d);
            if (d.group != t->drop_g)
                continue;
            if (seen++ == t->drop_at)
                before = i;
            else
                last = i;
        }
        if (before >= 0) {
            struct gfx_rect r = rect(t, before);
            gfx_fill(s, r.x - GAP / 2 - 1, r.y, 2, r.h, GUI_MARK);
        } else if (last >= 0) {
            struct gfx_rect r = rect(t, last);
            gfx_fill(s, r.x + r.w + GAP / 2 - 1, r.y, 2, r.h, GUI_MARK);
        } else {                                /* (an empty group, or a new one: a line across) */
            int y = w->r.y + 1 + (t->drop_g < t->ng ? t->gbot[t->drop_g] : t->height) - t->sb.pos;
            gfx_fill(s, w->r.x + 1 + GAP, y, inner_w(t) - 2 * GAP, 2, GUI_MARK);
        }
    }
    s->clip = clip;
    if (t->sb.r.w)
        gui_sb_draw(s, &t->sb, on);
}

/* The tile at x, y on the window, or -1. */
static int hit(struct tiles *t, int x, int y)
{
    int i;
    for (i = 0; i < t->n; i++) {
        struct gfx_rect r = rect(t, i);
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h)
            return i;
    }
    return -1;
}

/* Where a tile let go at x, y would go: the group (ng: a new one) and its place there (that group's tiles, the
   dragged one not counted, before which). */
static void drop_place(struct tiles *t, int x, int y, int *g_out, int *at_out)
{
    int g, k, yy = y - t->w.r.y - 1 + t->sb.pos, i = hit(t, x, y), at = 0;
    struct gui_tile d;
    *g_out = t->ng, *at_out = 0;
    for (g = 0; g < t->ng; g++)
        if (yy >= t->gtop[g] && yy < t->gbot[g] + GAP)
            break;
    if (g == t->ng)                             /* (below them all: a new group; above, the first) */
        g = yy < 0 ? 0 : t->ng;
    *g_out = g;
    if (g == t->ng)
        return;
    for (k = 0; k < t->n; k++) {
        int j = t->ord[k];
        if (j == t->press)
            continue;
        tile(t, j, &d);
        if (d.group != g)
            continue;
        if (j == i) {                           /* (on a tile: before it, or after it past its middle) */
            struct gfx_rect r = rect(t, j);
            *at_out = at + (x >= r.x + r.w / 2);
            return;
        }
        at++;
    }
    *at_out = at;                               /* (its empty part, or its name: at its end) */
}

static void activate(struct tiles *t)
{
    if (t->cur >= 0 && t->w.on)
        t->w.on(&t->w, GUI_ON_ACTIVATE);
}

/* The nearest tile from the current one that way (dx, dy: -1, 0, 1), or -1. */
static int nearest(struct tiles *t, int dx, int dy)
{
    int i, best = -1;
    long best_d = 0;
    struct place *c;
    if (t->cur < 0)
        return t->n ? t->ord[0] : -1;
    c = &t->at[t->cur];
    for (i = 0; i < t->n; i++) {
        struct place *p = &t->at[i];
        long ax = (p->x + p->w / 2) - (c->x + c->w / 2), ay = (p->y + p->h / 2) - (c->y + c->h / 2), along, across, d;
        if (i == t->cur)
            continue;
        along = dx ? ax * dx : ay * dy;
        across = dx ? ay : ax;
        if (along <= 0)
            continue;
        d = along + 2 * (across < 0 ? -across : across);
        if (best < 0 || d < best_d)
            best = i, best_d = d;
    }
    return best;
}

static int event(struct gui_widget *w, struct gui_ev *e)
{
    struct tiles *t = TL(w);
    int i;
    fit(t);
    if (t->sb.r.w && !t->dragging && gui_sb_event(w, &t->sb, e, CELL)) {
        gui_damage(w);
        return 1;
    }
    switch (e->type) {
    case GUI_EV_KEY: {
        int k = -2, pos;
        if (t->dragging && e->key == GUI_K_ESC) {
            t->dragging = 0, t->press = -1;
            gui_damage(w);
            return 1;
        }
        switch (e->key) {
        case GUI_K_LEFT: k = nearest(t, -1, 0); break;
        case GUI_K_RIGHT: k = nearest(t, 1, 0); break;
        case GUI_K_UP: k = nearest(t, 0, -1); break;
        case GUI_K_DOWN: k = nearest(t, 0, 1); break;
        case GUI_K_HOME: k = t->n ? t->ord[0] : -1; break;
        case GUI_K_END: k = t->n ? t->ord[t->n - 1] : -1; break;
        case GUI_K_PGUP:
        case GUI_K_PGDN:                        /* (the nearest a page that way, as far as there is one) */
            if (t->cur < 0)
                break;
            pos = t->at[t->cur].y + (e->key == GUI_K_PGDN ? 1 : -1) * (w->r.h - CELL);
            for (i = 0, k = t->cur; i < t->n; i++)
                if (e->key == GUI_K_PGDN ? t->at[i].y <= pos && t->at[i].y > t->at[k].y
                                         : t->at[i].y >= pos && t->at[i].y < t->at[k].y)
                    k = i;
            break;
        case GUI_K_ENTER:
            activate(t);
            return 1;
        default:
            return 0;
        }
        if (k >= 0)
            set_cur(t, k, 1);
        return 1;
    }
    case GUI_EV_PRESS:
        if (e->button != 1)
            return 0;
        gui_focus(w);
        if ((i = hit(t, e->x, e->y)) < 0)
            return 1;
        set_cur(t, i, 1);
        if (e->clicks == 2) {
            activate(t);
            return 1;
        }
        t->press = t->m.move ? i : -1, t->px = e->x, t->py = e->y, t->dragging = 0;
        return 1;
    case GUI_EV_MOVE:
        if (t->press < 0 || !(e->buttons & 1)) {        /* (a small tile's name: its tooltip) */
            struct gui_tile d;
            i = hit(t, e->x, e->y);
            tile(t, i, &d);
            gui_tip_at(w, i, i >= 0 && d.size != GUI_TILE_MEDIUM ? d.text : NULL);
            return 0;
        }
        if (!t->dragging && abs(e->x - t->px) + abs(e->y - t->py) < DRAG)
            return 1;
        t->dragging = 1;
        drop_place(t, e->x, e->y, &t->drop_g, &t->drop_at);
        if (e->y < w->r.y + CELL / 2 || e->y > w->r.y + w->r.h - CELL / 2) {     /* (near an edge: scrolled) */
            t->sb.pos += e->y < w->r.y + CELL / 2 ? -CELL / 2 : CELL / 2;
            gui_sb_clamp(&t->sb);
        }
        gui_damage(w);
        return 1;
    case GUI_EV_RELEASE:
        if (e->button != 1 || t->press < 0)
            return 0;
        if (t->dragging) {
            int g, at, from = t->press, k, before = 0, my_g;
            struct gui_tile d;
            drop_place(t, e->x, e->y, &g, &at);
            tile(t, from, &d);
            my_g = d.group;
            for (k = 0; k < t->n && t->ord[k] != from; k++) {  /* (its own place now, to tell a move from none) */
                struct gui_tile o;
                tile(t, t->ord[k], &o);
                before += o.group == my_g;
            }
            t->dragging = 0, t->press = -1;
            gui_damage(w);
            if ((g != my_g || at != before) && t->m.move)
                t->m.move(t->m.ctx, from, g, at);
            return 1;
        }
        t->press = -1;
        return 1;
    case GUI_EV_WHEEL:
        t->sb.pos -= e->wheel * CELL;
        gui_sb_clamp(&t->sb);
        gui_damage(w);
        return 1;
    case GUI_EV_FOCUS:
    case GUI_EV_BLUR:
        if (e->type == GUI_EV_FOCUS && t->cur < 0 && t->n)
            set_cur(t, t->ord[0], 1);
        gui_damage(w);
        return 0;
    }
    return 0;
}

static void measure(struct gui_widget *w, int *pw, int *ph)
{
    (void)w;
    *pw = 4 * CELL + GAP + 2 + GUI_SB;
    *ph = 2 * CELL + 2;
}

static void destroy(struct gui_widget *w)
{
    struct tiles *t = TL(w);
    free(t->at), free(t->ord), free(t->gtop), free(t->gbot);
}

static const struct gui_class tiles_class = { "tiles", GUI_C_FOCUS, draw, event, measure, NULL, destroy };

struct gui_widget *gui_tiles(struct gui_widget *parent, const struct gui_tiles_model *m)
{
    struct tiles *t = (struct tiles *)gui_new(parent, &tiles_class, sizeof *t);
    t->m = *m;
    t->cur = -1, t->press = -1, t->lay_w = -1, t->drop_g = -1;
    return &t->w;
}

void gui_tiles_changed(struct gui_widget *w)
{
    struct tiles *t = TL(w);
    unsigned long id = t->cur_id;
    int i;
    t->lay_w = -1;
    if (w->r.w > 0)
        sb_fit(t);
    else {                                      /* (laid out when it is first drawn: fit) */
        t->n = count(t), t->ng = groups(t);
        free(t->at), free(t->ord), free(t->gtop), free(t->gbot);
        t->at = NULL, t->ord = NULL, t->gtop = t->gbot = NULL;
    }
    t->cur = -1, t->cur_id = 0;
    for (i = 0; id && i < t->n; i++) {          /* (the current one kept by its id) */
        struct gui_tile d;
        tile(t, i, &d);
        if (d.id == id) {
            t->cur = i, t->cur_id = id;
            break;
        }
    }
    if (t->cur >= 0 && t->at)
        show(t, t->cur);
    gui_damage(w);
}

int gui_tiles_get(struct gui_widget *w) { return TL(w)->cur; }

unsigned long gui_tiles_id(struct gui_widget *w)
{
    struct tiles *t = TL(w);
    struct gui_tile d;
    if (t->cur < 0 || t->cur >= t->n)
        return 0;
    tile(t, t->cur, &d);
    return d.id;
}

void gui_tiles_set(struct gui_widget *w, int i)
{
    struct tiles *t = TL(w);
    if (t->lay_w != w->r.w && w->r.w > 0)
        sb_fit(t);
    t->cur = -1;
    set_cur(t, i >= 0 && i < t->n ? i : -1, 0);
}
