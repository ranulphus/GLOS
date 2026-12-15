/* The grid (docs/v1/toolkit-parity-plan.md 2; WinForms' DataGridView in its virtual mode): the virtual list's
 * detail view with columns of its own, any number of them. vlist.c keeps the views, the rows on show, what is
 * chosen and the vertical bar; this file the columns, the cells, scrolling across and the frozen columns (step G1).
 *
 * It keeps no cells. The app's model (struct gui_grid_model) says how many rows there are, each row's id, and a cell's
 * content when it is drawn: only the rows and the columns on show are asked for. A list made by gui_grid has a
 * virtual list's model of this file's over the grid's (the ids, the count, the finding); one made a grid by
 * gui_vlist_grid keeps the app's (its icon views and typing's search).
 *
 * Across: the columns in their places (the order is the widget's, the model's numbers stay), the first `frozen`
 * shown at the left, the rest after them scrolled by hx pixels under a bar across the list's foot when they are wider
 * than its room together; while everything fits the last shown takes what is left, as in a list. */
#include <stdio.h>

#include "guiint.h"

struct gcol {                           /* a column as the grid keeps it */
    char *head;
    int kind, width;
    unsigned flags;
    long long min, max;
    int decimals;
    const char *const *items;           /* (the app's) */
    char *tmpl;
};

struct gui_grid {
    struct gui_widget *w;               /* its list */
    struct gui_grid_model m;
    struct gcol *col;                   /* by the model's number */
    int n;
    int *order;                         /* the model's column at each place, left to right */
    int *px, *pw;                       /* each place's x and width as fitted (pw 0: hidden) */
    int frozen;                         /* the columns shown kept at the left ... */
    int fz;                             /* ... the places they take (the first fz) ... */
    int fw;                             /* ... and their width */
    int aw;                             /* the cells' room across */
    unsigned flags;                     /* GUI_GRID_ */
    int ccol;                           /* the current column (the model's) */
    int hx;                             /* pixels scrolled across */
    struct gui_sb hsb;                  /* the bar across (r.w 0: none) */
    int hpress, hpress_x, hmoving, htarget;     /* a head held (its place; -1: none), moved sideways to */
    int drag_col;                       /* the place whose right edge is dragged (-1: none) */
};

#define HEAD_H (GUI_ROW_H + 3)
#define MIN_W  16

static struct gui_grid *G(struct gui_widget *w) { return gui_vl_grid(w); }
static int x0_of(struct gui_grid *g) { return g->w->r.x + 1; }

static int rows_of(struct gui_grid *g)
{
    int n = g->m.count(g->m.ctx);
    return n > 0 ? n : 0;
}

/* ---- across: the places fitted, found, shown */

/* Each place's x and width now; the bar across (when the columns shown are wider than the room together), and the
   list's foot with it. */
static void fit(struct gui_grid *g)
{
    struct gui_widget *w = g->w;
    int x0 = x0_of(g), p, vis = 0, tw = 0, last = -1, x, sx, bar;
    g->aw = w->r.w - GUI_SB - 1;
    g->fw = 0, g->fz = 0;
    for (p = 0; p < g->n; p++) {
        const struct gcol *c = &g->col[g->order[p]];
        if (c->flags & GUI_COL_HIDDEN) {
            g->pw[p] = 0;
            continue;
        }
        g->pw[p] = c->width;
        tw += c->width;
        if (vis++ < g->frozen)
            g->fw += c->width, g->fz = p + 1;
        last = p;
    }
    bar = tw > g->aw && g->aw > 0;
    if (bar) {
        int page = g->aw - g->fw;
        g->hsb.r.x = w->r.x, g->hsb.r.y = w->r.y + w->r.h - GUI_SB, g->hsb.r.w = w->r.w - GUI_SB + 1;
        g->hsb.r.h = GUI_SB;
        g->hsb.total = tw - g->fw, g->hsb.page = page > 1 ? page : 1, g->hsb.pos = g->hx;
        gui_sb_clamp(&g->hsb);
        g->hx = g->hsb.pos;
    } else {
        memset(&g->hsb.r, 0, sizeof g->hsb.r);
        g->hx = 0;
    }
    x = x0, sx = x0 + g->fw - g->hx;
    for (p = 0; p < g->n; p++) {
        if (!g->pw[p])
            continue;
        if (p < g->fz)
            g->px[p] = x, x += g->pw[p];
        else
            g->px[p] = sx, sx += g->pw[p];
    }
    if (!bar && last >= 0 && x0 + g->aw - g->px[last] > g->pw[last])
        g->pw[last] = x0 + g->aw - g->px[last];        /* (the last takes what is left) */
    gui_vl_foot(w, bar ? GUI_SB : 0);
}

/* The part of the list a place is drawn in, from y, h high: the frozen columns', or the scrolled ones'. */
static struct gfx_rect region(struct gui_grid *g, int p, int y, int h)
{
    struct gfx_rect r;
    r.x = x0_of(g), r.y = y, r.h = h;
    if (p < g->fz) {
        r.w = g->fw;
    } else {
        r.x += g->fw;
        r.w = g->aw - g->fw;
    }
    if (r.w < 0)
        r.w = 0;
    return r;
}

static int place_of(struct gui_grid *g, int c)
{
    int p;
    for (p = 0; p < g->n; p++)
        if (g->order[p] == c)
            return p;
    return -1;
}

static int place_at(struct gui_grid *g, int x)  /* the place shown at x (-1: none) */
{
    int p, frozen = x < x0_of(g) + g->fw;
    if (x < x0_of(g) || x >= x0_of(g) + g->aw)
        return -1;
    for (p = frozen ? 0 : g->fz; p < (frozen ? g->fz : g->n); p++)
        if (g->pw[p] && x >= g->px[p] && x < g->px[p] + g->pw[p])
            return p;
    return -1;
}

static int shown_col(struct gui_grid *g, int c)
{
    return c >= 0 && c < g->n && !(g->col[c].flags & GUI_COL_HIDDEN);
}

static int first_shown(struct gui_grid *g, int from, int dir)  /* the first place shown from `from` on, that way */
{
    int p;
    for (p = from; p >= 0 && p < g->n; p += dir)
        if (g->pw[p])
            return p;
    return -1;
}

/* Column c scrolled into the room across, whole if it fits. */
static void see_col(struct gui_grid *g, int c)
{
    int p = place_of(g, c), rel, page = g->hsb.page;
    if (p < 0 || p < g->fz || !g->pw[p] || !g->hsb.r.w)
        return;
    rel = g->px[p] - (x0_of(g) + g->fw) + g->hx;
    if (rel + g->pw[p] > g->hx + page)
        g->hx = rel + g->pw[p] - page;
    if (rel < g->hx)
        g->hx = rel;
    fit(g);
}

static void go_col(struct gui_grid *g, int c)
{
    if (!shown_col(g, c))
        return;
    g->ccol = c;
    see_col(g, c);
    gui_damage(g->w);
}

/* Without the current cell: a column further across (dir 1) or back (-1), as Left and Right scroll a list. */
static void scroll_col(struct gui_grid *g, int dir)
{
    int p, rel, to = dir > 0 ? -1 : 0;
    if (!g->hsb.r.w)
        return;
    for (p = g->fz; p < g->n; p++) {
        if (!g->pw[p])
            continue;
        rel = g->px[p] - (x0_of(g) + g->fw) + g->hx;
        if (dir > 0 && rel > g->hx) {
            to = rel;
            break;
        }
        if (dir < 0 && rel < g->hx)
            to = rel;
    }
    if (to < 0)
        to = g->hsb.total;
    g->hx = to;
    fit(g);
    gui_damage(g->w);
}

/* ---- drawing */

static unsigned colour_of(unsigned rgb)          /* a cell's own colour (GUI_STYLE_ROLE, GUI_CELL_RGB) */
{
    if ((rgb & 0xFF000000u) == 0xFD000000u)
        return GUI_ROLE(rgb & 0xFFu);
    return rgb & 0xFFFFFFu;
}

/* A cell's text as shown. */
static const char *cell_text(struct gui_grid *g, int c, const struct gui_cell *k, char *buf, int room)
{
    (void)g, (void)c, (void)buf, (void)room;
    return k->text ? k->text : "";
}

static void draw_cell(struct gui_grid *g, struct gfx_surface *s, int row, int c, int x, int y, int cw, int chosen,
                      int on, int current)
{
    struct gui_cell k;
    char buf[96];
    const char *t;
    unsigned fg;
    memset(&k, 0, sizeof k);
    g->m.cell(g->m.ctx, row, c, &k);
    if (current) {                              /* (the current cell: on the field's ground, framed) */
        gfx_frame(s, x, y, cw, GUI_ROW_H, GUI_CHOSEN);
        gfx_frame(s, x + 1, y + 1, cw - 2, GUI_ROW_H - 2, GUI_CHOSEN);
        gfx_fill(s, x + 2, y + 2, cw - 4, GUI_ROW_H - 4, GUI_FIELD);
        chosen = 0;
    }
    fg = chosen ? GUI_CHOSEN_TEXT : !on ? GUI_DIM : k.rgb ? colour_of(k.rgb) : GUI_FIELD_TEXT;
    t = cell_text(g, c, &k, buf, sizeof buf);
    x += 3, cw -= 6;
    if (k.icon) {
        gui_draw_icon_ink(s, x, y + (GUI_ROW_H - GUI_ICON_W) / 2, k.icon, GUI_ICON_W, fg);
        x += GUI_ICON_W + 3, cw -= GUI_ICON_W + 3;
    }
    if (g->col[c].flags & GUI_COL_RIGHT) {
        int tw = gfx_text_width(gui_font, t, -1);
        if (tw < cw)
            x += cw - tw, cw = tw;
    }
    if (t[0] && cw > 0)
        gui_text_fit(s, x, y + 1, cw, gui_font, t, fg);
}

static void draw_head(struct gui_grid *g, struct gfx_surface *s, const struct gfx_rect *clip)
{
    struct gui_widget *w = g->w;
    int x0 = x0_of(g), y = w->r.y + 1, h = HEAD_H - 1, p, sort_col, down;
    gfx_fill(s, x0, y, g->aw, h, GUI_FACE);
    gfx_fill(s, x0, w->r.y + HEAD_H, g->aw, 1, GUI_LINE);
    gui_vlist_sort(w, &sort_col, &down);
    for (p = 0; p < g->n; p++) {
        struct gfx_rect hc = { g->px[p], y, g->pw[p], h }, reg = region(g, p, y, h);
        int c = g->order[p], sorted = c == sort_col, last = first_shown(g, p + 1, 1) < 0;
        if (!g->pw[p] || !gfx_rect_cut(&hc, &reg) || !gfx_rect_cut(&hc, clip))
            continue;
        gfx_clip(s, &hc);
        if (g->hmoving && p == g->hpress)       /* (the head being moved) */
            gfx_fill(s, g->px[p], y, g->pw[p], h, GUI_SHADE);
        gui_text_fit(s, g->px[p] + 4, w->r.y + 2, g->pw[p] - 8 - (sorted ? 10 : 0), sorted ? gui_bold : gui_font,
                     g->col[c].head, GUI_TEXT);
        if (sorted && g->pw[p] > 20)            /* (which way it is sorted) */
            gui_draw_arrow(s, g->px[p] + g->pw[p] - 9, w->r.y + 1 + HEAD_H / 2, down ? 1 : 0, GUI_TEXT);
        if (!last || g->hsb.r.w)
            gfx_fill(s, g->px[p] + g->pw[p] - 1, y, 1, h, GUI_DIM);
    }
    gfx_clip(s, clip);
    if (g->hmoving && g->htarget != g->hpress && g->htarget >= 0) {   /* where it would go: a bar at that edge */
        int bx = g->htarget < g->hpress ? g->px[g->htarget] : g->px[g->htarget] + g->pw[g->htarget];
        gfx_fill(s, bx - 2, y, 3, h, GUI_MARK);
    }
}

void gui_grid_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct gui_grid *g = G(w);
    int on = !(w->flags & GUI_DISABLED), focus = gui_is_focus(w), first, lines, cur, i, p;
    int y0 = w->r.y + 1 + HEAD_H, x0;
    struct gfx_rect clip = s->clip, rows;
    fit(g);
    x0 = x0_of(g);
    lines = gui_vlist_shown(w, &first);
    cur = gui_vlist_get(w);
    rows.x = x0, rows.y = y0, rows.w = g->aw, rows.h = w->r.h - 2 - HEAD_H - (g->hsb.r.w ? GUI_SB - 1 : 0);
    draw_head(g, s, &clip);
    gfx_rect_cut(&rows, &clip);
    for (i = first; i < first + lines; i++) {   /* the rows on the screen, their cells on show asked for now */
        int y = y0 + (i - first) * GUI_ROW_H, chosen;
        struct gfx_rect rr = { x0, y, g->aw, GUI_ROW_H };
        if (!gfx_rect_cut(&rr, &rows))
            continue;                           /* (not among what is drawn again: not asked for) */
        chosen = gui_vlist_is_chosen(w, g->m.id(g->m.ctx, i));
        gfx_clip(s, &rr);
        if (chosen)
            gfx_fill(s, x0, y, g->aw, GUI_ROW_H, GUI_CHOSEN);
        for (p = 0; p < g->n; p++) {
            struct gfx_rect cc = { g->px[p], y, g->pw[p], GUI_ROW_H }, reg = region(g, p, y, GUI_ROW_H);
            int c = g->order[p];
            if (!g->pw[p] || !gfx_rect_cut(&cc, &reg) || !gfx_rect_cut(&cc, &rr))
                continue;
            gfx_clip(s, &cc);
            draw_cell(g, s, i, c, g->px[p], y, g->pw[p], chosen, on,
                      focus && i == cur && c == g->ccol && (g->flags & GUI_GRID_CELLS));
            if (g->flags & GUI_GRID_LINES) {
                gfx_fill(s, g->px[p] + g->pw[p] - 1, y, 1, GUI_ROW_H, GUI_SHADE);
                gfx_fill(s, g->px[p], y + GUI_ROW_H - 1, g->pw[p], 1, GUI_SHADE);
            }
        }
        gfx_clip(s, &rows);
        if (focus && i == cur && !(g->flags & GUI_GRID_CELLS)) {
            struct gfx_rect f = { x0, y, g->aw, GUI_ROW_H };
            gui_draw_focus(s, &f);
        }
    }
    if (g->fz && g->hsb.r.w)                    /* (the frozen columns' edge) */
        gfx_fill(s, x0 + g->fw - 1, w->r.y + 1, 1, HEAD_H + rows.h, GUI_LINE);
    gfx_clip(s, &clip);
    if (g->hsb.r.w) {                           /* the bar across, and the corner by the upright one */
        gui_sb_draw(s, &g->hsb, on);
        gfx_fill(s, w->r.x + w->r.w - GUI_SB + 1, w->r.y + w->r.h - GUI_SB + 1, GUI_SB - 1, GUI_SB - 1, GUI_FACE);
    }
}

/* ---- events */

static int head_event(struct gui_grid *g, struct gui_ev *e)    /* 1 taken, 0 not the header's */
{
    struct gui_widget *w = g->w;
    int p;
    if (g->drag_col >= 0) {                     /* a column's edge held */
        if (e->type == GUI_EV_MOVE) {
            int nw = e->x - g->px[g->drag_col];
            g->col[g->order[g->drag_col]].width = nw < MIN_W ? MIN_W : nw;
            fit(g);
            gui_damage(w);
            return 1;
        }
        if (e->type == GUI_EV_RELEASE) {
            g->drag_col = -1;
            return 1;
        }
    }
    if (g->hpress >= 0) {                       /* a head held: moved sideways, the column goes with it (a frozen
                                                   one among the frozen ones); let go where it was, a sort asked */
        if (e->type == GUI_EV_MOVE) {
            if (!g->hmoving && abs(e->x - g->hpress_x) > 5)
                g->hmoving = 1;
            if (g->hmoving) {
                int to = place_at(g, e->x);
                if (to >= 0 && (to < g->fz) == (g->hpress < g->fz))
                    g->htarget = to;
                gui_damage(w);
            }
            return 1;
        }
        if (e->type == GUI_EV_RELEASE) {
            int from = g->hpress, to = g->htarget, moved = g->order[from], i;
            g->hpress = -1;
            if (g->hmoving) {
                g->hmoving = 0;
                if (to >= 0 && to != from) {
                    for (i = from; i < to; i++)
                        g->order[i] = g->order[i + 1];
                    for (i = from; i > to; i--)
                        g->order[i] = g->order[i - 1];
                    g->order[to] = moved;
                }
                fit(g);
                gui_damage(w);
                return 1;
            }
            if (g->col[moved].flags & GUI_COL_SORT && place_at(g, e->x) == from) {
                int col, down;
                gui_vlist_sort(w, &col, &down);
                gui_vlist_sort_show(w, moved, moved == col ? !down : 0);
                gui_send(w, GUI_ON_SORT);       /* (the app sorts, and says the list changed) */
            }
            return 1;
        }
    }
    if (e->type != GUI_EV_PRESS || e->y >= w->r.y + HEAD_H || e->x >= x0_of(g) + g->aw)
        return 0;
    if (e->button != 1)
        return 1;
    for (p = 0; p < g->n; p++) {                /* near a column's right edge: it is dragged */
        int edge = g->px[p] + g->pw[p];
        struct gfx_rect reg = region(g, p, 0, 1);
        if (!g->pw[p] || (first_shown(g, p + 1, 1) < 0 && !g->hsb.r.w) || edge < reg.x || edge > reg.x + reg.w + 2)
            continue;
        if (e->x >= edge - 3 && e->x <= edge + 2) {
            g->drag_col = p;
            return 1;
        }
    }
    p = place_at(g, e->x);
    if (p >= 0)
        g->hpress = g->htarget = p, g->hpress_x = e->x, g->hmoving = 0;
    return 1;
}

int gui_grid_event(struct gui_widget *w, struct gui_ev *e)
{
    struct gui_grid *g = G(w);
    int p;
    fit(g);
    if (e->type != GUI_EV_KEY && g->hsb.r.w && gui_sb_event(w, &g->hsb, e, 16)) {
        if (g->hx != g->hsb.pos) {              /* (scrolled across by its bar) */
            g->hx = g->hsb.pos;
            fit(g);
            gui_damage(w);
        }
        return 1;
    }
    if (head_event(g, e))
        return 1;
    switch (e->type) {
    case GUI_EV_PRESS:                          /* on a cell: its column the current one (the list chooses the row) */
        if (e->y >= w->r.y + 1 + HEAD_H && (p = place_at(g, e->x)) >= 0 && g->ccol != g->order[p]) {
            g->ccol = g->order[p];
            if (g->flags & GUI_GRID_CELLS)
                see_col(g, g->ccol);
            gui_damage(w);
        }
        return -1;
    case GUI_EV_KEY:
        if (e->mods & (GLOS_MOD_ALT | GLOS_MOD_CTRL))
            return -1;
        if (g->flags & GUI_GRID_CELLS) {        /* from cell to cell along the row */
            p = place_of(g, g->ccol);
            switch (e->key) {
            case GUI_K_LEFT:
                if ((p = first_shown(g, p - 1, -1)) >= 0)
                    go_col(g, g->order[p]);
                return 1;
            case GUI_K_RIGHT:
                if ((p = first_shown(g, p + 1, 1)) >= 0)
                    go_col(g, g->order[p]);
                return 1;
            case GUI_K_HOME:                    /* (the scrolled columns back at their start too) */
                g->hx = 0;
                fit(g);
                /* fall through */
            case GUI_K_END:
                if ((p = e->key == GUI_K_HOME ? first_shown(g, 0, 1) : first_shown(g, g->n - 1, -1)) >= 0)
                    go_col(g, g->order[p]);
                gui_damage(w);
                return 1;
            }
        } else if (e->key == GUI_K_LEFT || e->key == GUI_K_RIGHT) {
            scroll_col(g, e->key == GUI_K_LEFT ? -1 : 1);
            return 1;
        }
        return -1;
    }
    return -1;
}

void gui_grid_measure(struct gui_widget *w, int *pw, int *ph)
{
    struct gui_grid *g = G(w);
    int c, tw = 0;
    for (c = 0; c < g->n; c++)
        if (!(g->col[c].flags & GUI_COL_HIDDEN))
            tw += g->col[c].width;
    *pw = (tw < 120 ? 120 : tw > 400 ? 400 : tw) + GUI_SB + 2;     /* (wider than that: it scrolls across) */
    *ph = HEAD_H + 6 * GUI_ROW_H + 2;
}

void gui_grid_layout(struct gui_widget *w) { fit(G(w)); }

void gui_grid_changed(struct gui_widget *w) { (void)w; }

void gui_grid_columns(struct gui_widget *w, int *order, int *widths, int set)
{
    struct gui_grid *g = G(w);
    int i;
    if (!set) {
        for (i = 0; i < g->n; i++) {
            if (order)
                order[i] = g->order[i];
            if (widths)
                widths[i] = g->col[i].width;
        }
        return;
    }
    if (order) {                                /* (used only if it names each column once) */
        char *seen = calloc((size_t)g->n, 1);
        int ok = seen != NULL;
        for (i = 0; ok && i < g->n; i++)
            ok = order[i] >= 0 && order[i] < g->n && !seen[order[i]]++;
        if (ok)
            memcpy(g->order, order, (size_t)g->n * sizeof *order);
        free(seen);
    }
    for (i = 0; widths && i < g->n; i++)
        g->col[i].width = widths[i] < MIN_W ? MIN_W : widths[i];
    fit(g);
    gui_damage(w);
}

static void drop(struct gui_grid *g)
{
    int i;
    for (i = 0; i < g->n; i++) {
        free(g->col[i].head);
        free(g->col[i].tmpl);
    }
    free(g->col);
    free(g->order);
    free(g->px);
    free(g->pw);
    free(g);
}

void gui_grid_free(struct gui_widget *w) { drop(G(w)); }

/* ---- making one */

static struct gui_grid *make(const struct gui_column *cols, int n, const struct gui_grid_model *model)
{
    struct gui_grid *g;
    int i;
    if (!cols || n < 1 || !model || model->size < sizeof *model || cols[0].size < sizeof *cols || !model->count
        || !model->id || !model->cell)
        return NULL;
    g = calloc(1, sizeof *g);
    if (!g || !(g->col = calloc((size_t)n, sizeof *g->col)) || !(g->order = calloc((size_t)n, sizeof *g->order))
        || !(g->px = calloc((size_t)n, sizeof *g->px)) || !(g->pw = calloc((size_t)n, sizeof *g->pw)))
        abort();
    memcpy(&g->m, model, sizeof g->m);
    g->n = n;
    for (i = 0; i < n; i++) {                   /* (the array stepped through by its first one's size) */
        const struct gui_column *c = (const struct gui_column *)(const void *)((const char *)cols
                                                                              + (size_t)i * cols[0].size);
        struct gcol *k = &g->col[i];
        k->head = strdup(GUI_T(c->head ? c->head : ""));
        k->kind = c->kind >= GUI_CELL_TEXT && c->kind <= GUI_CELL_TIME ? c->kind : GUI_CELL_TEXT;
        k->width = c->width > 0 ? (c->width < MIN_W ? MIN_W : c->width) : 100;
        k->flags = c->flags;
        k->min = c->min, k->max = c->max;
        k->decimals = c->decimals > 0 && c->decimals < 10 ? c->decimals : 0;
        k->items = c->items;
        k->tmpl = c->tmpl && c->tmpl[0] ? strdup(c->tmpl) : NULL;
        if (!k->head)
            abort();
        g->order[i] = i;
    }
    for (i = 0; i < n && (g->col[i].flags & GUI_COL_HIDDEN); i++)
        ;
    g->ccol = i < n ? i : 0;
    g->hpress = g->drag_col = -1;
    return g;
}

/* (gui_grid's own list) its virtual list's model, over the grid's */
static int gm_count(void *ctx) { return rows_of(ctx); }

static void gm_row(void *ctx, int row, struct gui_vrow *out)
{
    struct gui_grid *g = ctx;
    out->id = g->m.id(g->m.ctx, row);
}

static int gm_find(void *ctx, unsigned long id)
{
    struct gui_grid *g = ctx;
    return g->m.find(g->m.ctx, id);
}

struct gui_widget *gui_grid(struct gui_widget *parent, const struct gui_column *cols, int n,
                            const struct gui_grid_model *model)
{
    struct gui_grid *g = make(cols, n, model);
    struct gui_model gm;
    if (!g)
        return NULL;
    memset(&gm, 0, sizeof gm);
    gm.count = gm_count, gm.row = gm_row, gm.find = g->m.find ? gm_find : NULL, gm.ctx = g;
    g->w = gui_vlist(parent, 1, NULL, NULL, &gm);
    gui_vl_make_grid(g->w, g);
    return g->w;
}

int gui_vlist_grid(struct gui_widget *w, const struct gui_column *cols, int n, const struct gui_grid_model *model)
{
    struct gui_grid *g = w ? make(cols, n, model) : NULL;
    if (!g)
        return -1;
    g->w = w;
    if (gui_vl_make_grid(w, g) != 0) {          /* (not a plain virtual list: nothing changed) */
        drop(g);
        return -1;
    }
    return 0;
}

/* ---- the app's calls */

void gui_grid_flags(struct gui_widget *w, unsigned flags)
{
    G(w)->flags = flags;
    gui_damage(w);
}

void gui_grid_frozen(struct gui_widget *w, int n)
{
    struct gui_grid *g = G(w);
    g->frozen = n < 0 ? 0 : n;
    fit(g);
    gui_damage(w);
}

int gui_grid_cell(struct gui_widget *w, int *row, int *col)
{
    struct gui_grid *g = G(w);
    int r = gui_vlist_get(w);
    if (row)
        *row = r;
    if (col)
        *col = g->ccol;
    return r >= 0 ? 0 : -1;
}

void gui_grid_go(struct gui_widget *w, int row, int col)
{
    struct gui_grid *g = G(w);
    gui_vlist_set(w, row);
    fit(g);
    if (shown_col(g, col))
        go_col(g, col);
    gui_damage(w);
}
