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
 * than its room together; while everything fits the last shown takes what is left, as in a list.
 *
 * Cells by their column's kind (step G2): text (through its template if it has one), a number in its decimals with the
 * region's mark, a check box, a choice's item, a date as the region writes it, a time. Editing in place: the toolkit's
 * own widget for the kind put over the cell, a child of the list (a field with no border, a choice with its list
 * dropped, a date field, a time field; a check needs none: Space or a press on its box turns it), kept by the row's id
 * and the model's column so that it follows scrolling, the columns' widths and order and rows arriving; placed where
 * the cell shows, out of sight while it doesn't. Its value goes to the model's set, which takes it (GUI_ON_CHANGE) or
 * refuses it with a reason: the editor stays and shows the reason as a check's mark (V3: gui_error), as do a number
 * that isn't one or is out of its column's range and a template partly filled. A cell the model marks wrong
 * (GUI_CELL_ERROR) or the app does (gui_grid_cell_error) is framed in the error colour with the glyph, its reason the
 * tooltip.
 *
 * Rows (step G3): with GUI_GRID_ADD a gui_grid's own list has a row more at its end, marked "*", whose id is NEW_ID
 * and whose cells are never asked for: an edit begun in it asks the model's add first, then goes on in the row added.
 * With GUI_GRID_DELETE, Del asks the model's del for the rows chosen. Ctrl+C copies the rows chosen as text, a line
 * each, their cells as shown, a tab between. */
#include <stdio.h>

#include "glos/config.h"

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
    /* (G2) the edit under way */
    int editing;
    unsigned long ed_id;                /* its row's id ... */
    int ed_col;                         /* ... and its column (the model's) */
    struct gui_widget *ed;              /* the editor over the cell: one of eds[] */
    struct gui_widget *eds[4];          /* made when first wanted: a field (text, a number), a choice, a date field, a
                                           time field */
    int ed_secs;                        /* (the time field made with its seconds) */
    int ed_step;                        /* the choice stepped by a key (Up, Down ...): its GUI_ON_SELECT isn't an item
                                           chosen in its dropped list, which commits */
    struct gui_cell was;                /* the cell when the edit began (its text was_text, a copy) */
    char *was_text;
    struct cerr *errs;                  /* the app's marks (gui_grid_cell_error) */
    int nerrs;
    int own;                            /* (G3) made by gui_grid: its list's model is this file's (the new row's) */
    int cellshow;                       /* (G4, without GUI_GRID_CELLS) a check's cell framed (an edit's Tab to it) */
    int slow;                           /* (G4, GUI_GRID_SLOW) 1 a slow second press held, 2 let go: its timer runs */
    unsigned long slow_id;              /* ... on that row ... */
    int slow_col, slow_x, slow_y;       /* ... in that column (the model's), there */
};

#define NEW_ID (~0ul)                   /* (G3, GUI_GRID_ADD) the new row's id */

struct cerr {                           /* a cell the app marked wrong */
    unsigned long id;
    int col;
    char *why;
};

enum { ED_FIELD, ED_CHOICE, ED_DATE, ED_TIME };

#define HEAD_H (GUI_ROW_H + 3)
#define MIN_W  16

static struct gui_grid *G(struct gui_widget *w) { return gui_vl_grid(w); }
static int x0_of(struct gui_grid *g) { return g->w->r.x + 1; }

static int rows_of(struct gui_grid *g)        /* the model's rows (the new row not among them) */
{
    int n = g->m.count(g->m.ctx);
    return n > 0 ? n : 0;
}

static int has_new(struct gui_grid *g) { return g->own && (g->flags & GUI_GRID_ADD) && g->m.add; }

static unsigned long id_at(struct gui_grid *g, int row) { return row >= rows_of(g) ? NEW_ID : g->m.id(g->m.ctx, row); }

/* ---- across: the places fitted, found, shown */

/* Each place's x and width now; the bar across (when the columns shown are wider than the room together), and the
   list's foot with it. */
static void fit(struct gui_grid *g)
{
    struct gui_widget *w = g->w;
    int x0 = x0_of(g), p, vis = 0, tw = 0, last = -1, x, sx, bar;
    if (gui_vl_icons(w)) {                      /* (G4: an icon view has no columns, nor a bar across) */
        memset(&g->hsb.r, 0, sizeof g->hsb.r);
        gui_vl_foot(w, 0);
        return;
    }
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

/* (G2: Tab after an edit) the next column shown that way, else the next row's first (or the row before's last). */
static void step_col(struct gui_grid *g, int dir)
{
    int p = first_shown(g, place_of(g, g->ccol) + dir, dir), row = gui_vlist_get(g->w);
    if (p < 0 && row + dir >= 0 && row + dir < rows_of(g) + has_new(g)) {
        p = dir > 0 ? first_shown(g, 0, 1) : first_shown(g, g->n - 1, -1);
        gui_vl_go(g->w, row + dir, 0);
        if (dir > 0)
            g->hx = 0;
    }
    if (p >= 0)
        go_col(g, g->order[p]);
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

static char decimal_mark(void)
{
    const struct glos_region *r = gui_region();
    return (char)(r->decimal ? r->decimal : '.');
}

/* A number in its column's decimals (1234 with 2: "12.34", the region's mark). */
static void number_text(long long v, int dec, char *out, int room)
{
    char d[32];
    int n = 0, k = 0, i;
    unsigned long long u = v < 0 ? 0ull - (unsigned long long)v : (unsigned long long)v;
    do {
        d[n++] = (char)('0' + (int)(u % 10));
        u /= 10;
    } while ((u || n <= dec) && n < (int)sizeof d);
    if (v < 0 && k < room - 1)
        out[k++] = '-';
    for (i = n - 1; i >= 0 && k < room - 2; i--) {
        out[k++] = d[i];
        if (i == dec && dec)
            out[k++] = decimal_mark();
    }
    out[k] = 0;
}

/* And back: 0, or -1 not a number, -2 more places than its decimals. */
static int number_parse(const char *t, int dec, long long *v)
{
    long long x = 0;
    int neg = 0, frac = -1, digits = 0;
    while (*t == ' ')
        t++;
    if (*t == '-')
        neg = 1, t++;
    for (; *t && *t != ' '; t++) {
        if (*t >= '0' && *t <= '9') {
            if (frac >= 0 && frac++ == dec)
                return -2;
            if (x > 99999999999999999LL)
                return -1;
            x = x * 10 + (*t - '0');
            digits++;
        } else if ((*t == decimal_mark() || *t == '.') && frac < 0 && dec > 0) {
            frac = 0;
        } else {
            return -1;
        }
    }
    while (*t == ' ')
        t++;
    if (!digits || *t)
        return -1;
    for (frac = frac < 0 ? 0 : frac; frac < dec; frac++)
        x *= 10;
    *v = neg ? -x : x;
    return 0;
}

static void time_text(int hms, int secs, char *out, int room)  /* as the time field shows it (the region's clock) */
{
    int h = hms / 10000, m = hms / 100 % 100, sec = hms % 100;
    if (gui_region()->clock12)
        snprintf(out, (size_t)room, secs ? "%d:%02d:%02d %s" : "%d:%02d%.0d %s", h % 12 ? h % 12 : 12, m,
                 secs ? sec : 0, h < 12 ? "AM" : "PM");
    else
        snprintf(out, (size_t)room, secs ? "%02d:%02d:%02d" : "%02d:%02d%.0d", h, m, secs ? sec : 0);
}

/* A cell's text as shown, by its column's kind (a check's: none). */
static const char *cell_text(struct gui_grid *g, int c, const struct gui_cell *k, char *buf, int room)
{
    const struct gcol *col = &g->col[c];
    int n = 0;
    switch (col->kind) {
    case GUI_CELL_NUMBER:
        number_text(k->number, col->decimals, buf, room);
        return buf;
    case GUI_CELL_CHECK:
        return "";
    case GUI_CELL_CHOICE:
        while (col->items && col->items[n])
            n++;
        return k->item >= 0 && k->item < n ? GUI_T(col->items[k->item]) : "";
    case GUI_CELL_DATE:
        if (!gui_date_valid(k->date))
            return "";
        gui_date_text(k->date, buf, room);
        return buf;
    case GUI_CELL_TIME:
        if (k->time < 0 || k->time >= 240000)
            return "";
        time_text(k->time, (col->flags & GUI_COL_SECONDS) != 0, buf, room);
        return buf;
    }
    if (col->tmpl && k->text && k->text[0]) {   /* (its value shown through its template: V2's) */
        char seps[5];
        gui_template_seps(seps);
        if (mask_show(col->tmpl, seps, k->text, buf, room) >= 0)
            return buf;
    }
    return k->text ? k->text : "";
}

static const char *app_error(struct gui_grid *g, unsigned long id, int c)     /* the app's mark on a cell, or NULL */
{
    int i;
    for (i = 0; i < g->nerrs; i++)
        if (g->errs[i].id == id && g->errs[i].col == c)
            return g->errs[i].why;
    return NULL;
}

/* A cell that is wrong: why (the model's, or the app's), or NULL. k: its content, asked already. */
static const char *cell_why(struct gui_grid *g, unsigned long id, int c, const struct gui_cell *k)
{
    if (k->flags & GUI_CELL_ERROR)
        return k->why && k->why[0] ? k->why : GUI_T("Wrong");
    return g->nerrs ? app_error(g, id, c) : NULL;
}

#define CHECK_W 13                      /* gui_draw_check's box */

static void own_cell(struct gui_grid *g, struct gfx_surface *s, int row, unsigned long id, int c, int x, int y, int cw,
                     int chosen, int on, int current, const struct gui_cell *k);

static void draw_cell(struct gui_grid *g, struct gfx_surface *s, int row, unsigned long id, int c, int x, int y,
                      int cw, int chosen, int on, int current)
{
    struct gui_cell k;
    char buf[96];
    const char *t, *why;
    unsigned fg;
    memset(&k, 0, sizeof k);
    g->m.cell(g->m.ctx, row, c, &k);
    if ((g->col[c].flags & GUI_COL_OWN) && GUI_OWNER(g->w)) {
        own_cell(g, s, row, id, c, x, y, cw, chosen, on, current, &k);        /* (S5: the app's, out of line) */
        return;
    }
    why = cell_why(g, id, c, &k);
    if (current) {                              /* (the current cell: on the field's ground, framed) */
        gfx_frame(s, x, y, cw, GUI_ROW_H, GUI_CHOSEN);
        gfx_frame(s, x + 1, y + 1, cw - 2, GUI_ROW_H - 2, GUI_CHOSEN);
        gfx_fill(s, x + 2, y + 2, cw - 4, GUI_ROW_H - 4, GUI_FIELD);
        chosen = 0;
    }
    fg = chosen ? GUI_CHOSEN_TEXT : !on ? GUI_DIM : k.rgb ? colour_of(k.rgb) : GUI_FIELD_TEXT;
    if (why) {                                  /* (V3's mark: framed in the error colour, the glyph at its right) */
        struct gfx_rect f = { x, y, cw, GUI_ROW_H };
        gui_frame(s, &f, GUI_ROLE(GLOS_ROLE_ERROR));
        if (cw > GUI_ICON_W + 8)
            gui_draw_icon_ink(s, x + cw - GUI_ICON_W - 1, y + (GUI_ROW_H - GUI_ICON_W) / 2, gui_glyph("error"),
                              GUI_ICON_W, GUI_ROLE(GLOS_ROLE_ERROR));
        cw -= GUI_MARK_W;
    }
    if (k.flags & GUI_CELL_EMPTY)               /* (G4: nothing to show) */
        return;
    if (g->col[c].kind == GUI_CELL_CHECK) {     /* a check box, in the middle */
        gui_draw_check(s, x + (cw - CHECK_W) / 2, y + (GUI_ROW_H - CHECK_W) / 2, k.on != 0,
                       on && !(k.flags & GUI_CELL_LOCKED));
        return;
    }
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

/* (parity plan S5) A cell of a column with GUI_COL_OWN: told to the grid's owner-draw hook by owner.c (through
   gui_own_ops: a grid with no hooks links none of it), with what it shows, its state and its mark's reason. */
static GUI_APART void own_cell(struct gui_grid *g, struct gfx_surface *s, int row, unsigned long id, int c, int x,
                               int y, int cw, int chosen, int on, int current, const struct gui_cell *k)
{
    char buf[96];
    struct gfx_rect r = { x, y, cw, GUI_ROW_H };
    unsigned state = (chosen && !current ? GUI_IS_CHOSEN : 0) | (current ? GUI_IS_FOCUS : 0) | (on ? 0 : GUI_IS_DISABLED)
                     | (g->col[c].kind == GUI_CELL_CHECK && k->on ? GUI_IS_CHECKED : 0);
    unsigned fg = chosen && !current ? GUI_CHOSEN_TEXT : !on ? GUI_DIM : k->rgb ? colour_of(k->rgb) : GUI_FIELD_TEXT;
    gui_own_ops->cell(g->w, s, row, id, c, g->col[c].kind, g->col[c].flags, &r, state, fg, k,
                      cell_text(g, c, k, buf, sizeof buf), cell_why(g, id, c, k));
}

/* (G3) The new row: "*" at its start, its current cell framed, lines between. */
static void draw_new(struct gui_grid *g, struct gfx_surface *s, int y, int chosen, int on, int current,
                     const struct gfx_rect *rr)
{
    int p, first = first_shown(g, 0, 1);
    for (p = 0; p < g->n; p++) {
        struct gfx_rect cc = { g->px[p], y, g->pw[p], GUI_ROW_H }, reg = region(g, p, y, GUI_ROW_H);
        if (!g->pw[p] || !gfx_rect_cut(&cc, &reg) || !gfx_rect_cut(&cc, rr))
            continue;
        gfx_clip(s, &cc);
        if (current && g->order[p] == g->ccol) {
            gfx_frame(s, g->px[p], y, g->pw[p], GUI_ROW_H, GUI_CHOSEN);
            gfx_frame(s, g->px[p] + 1, y + 1, g->pw[p] - 2, GUI_ROW_H - 2, GUI_CHOSEN);
            gfx_fill(s, g->px[p] + 2, y + 2, g->pw[p] - 4, GUI_ROW_H - 4, GUI_FIELD);
        }
        if (p == first)
            gfx_text(s, g->px[p] + 3, y + 1, gui_font, "*", 1,
                     chosen && !(current && g->order[p] == g->ccol) ? GUI_CHOSEN_TEXT : on ? GUI_DIM : GUI_DIM);
        if (g->flags & GUI_GRID_LINES) {
            gfx_fill(s, g->px[p] + g->pw[p] - 1, y, 1, GUI_ROW_H, GUI_SHADE);
            gfx_fill(s, g->px[p], y + GUI_ROW_H - 1, g->pw[p], 1, GUI_SHADE);
        }
    }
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

static void place_editor(struct gui_grid *g);

static void grid_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct gui_grid *g = G(w);
    int on = !(w->flags & GUI_DISABLED), focus = gui_is_focus(w), first, lines, cur, i, p, rows_h;
    int y0 = w->r.y + 1 + HEAD_H, x0;
    struct gfx_rect clip = s->clip, rows;
    fit(g);
    if (g->editing)
        place_editor(g);                        /* (drawn after the list, as its child: where its cell is now) */
    x0 = x0_of(g);
    lines = gui_vlist_shown(w, &first);
    cur = gui_vlist_get(w);
    rows.x = x0, rows.y = y0, rows.w = g->aw, rows.h = w->r.h - 2 - HEAD_H - (g->hsb.r.w ? GUI_SB - 1 : 0);
    rows_h = rows.h;
    draw_head(g, s, &clip);
    gfx_rect_cut(&rows, &clip);
    for (i = first; i < first + lines; i++) {   /* the rows on the screen, their cells on show asked for now */
        int y = y0 + (i - first) * GUI_ROW_H, chosen;
        struct gfx_rect rr = { x0, y, g->aw, GUI_ROW_H };
        if (!gfx_rect_cut(&rr, &rows))
            continue;                           /* (not among what is drawn again: not asked for) */
        unsigned long id = id_at(g, i);
        chosen = gui_vlist_is_chosen(w, id);
        gfx_clip(s, &rr);
        if (chosen)
            gfx_fill(s, x0, y, g->aw, GUI_ROW_H, GUI_CHOSEN);
        if (id == NEW_ID) {                     /* (G3: the new row, its cells asked for by nobody) */
            draw_new(g, s, y, chosen, on, focus && i == cur && (g->flags & GUI_GRID_CELLS), &rr);
            gfx_clip(s, &rows);
            continue;
        }
        for (p = 0; p < g->n; p++) {
            struct gfx_rect cc = { g->px[p], y, g->pw[p], GUI_ROW_H }, reg = region(g, p, y, GUI_ROW_H);
            int c = g->order[p];
            if (!g->pw[p] || !gfx_rect_cut(&cc, &reg) || !gfx_rect_cut(&cc, &rr))
                continue;
            gfx_clip(s, &cc);
            draw_cell(g, s, i, id, c, g->px[p], y, g->pw[p], chosen, on,
                      focus && i == cur && c == g->ccol && ((g->flags & GUI_GRID_CELLS) || g->cellshow));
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
    if ((i = gui_vl_drop_at(w)) >= first && i <= first + lines) {      /* (G4) where a drag's drop would go, as a
                                                   list shows it: a line at the row's nearer edge */
        int y = y0 + (i - first) * GUI_ROW_H;
        gfx_clip(s, &rows);
        gfx_fill(s, x0, y > y0 ? y - 1 : y, g->aw, 2, GUI_MARK);
    }
    if (g->fz && g->hsb.r.w)                    /* (the frozen columns' edge, all of the rows' height: 2026-12-19,
                                                   the rows in the piece drawn had it stop short of the rows below) */
        gfx_fill(s, x0 + g->fw - 1, w->r.y + 1, 1, HEAD_H + rows_h, GUI_LINE);
    gfx_clip(s, &clip);
    if (g->hsb.r.w) {                           /* the bar across, and the corner by the upright one */
        gui_sb_draw(s, &g->hsb, on);
        gfx_fill(s, w->r.x + w->r.w - GUI_SB + 1, w->r.y + w->r.h - GUI_SB + 1, GUI_SB - 1, GUI_SB - 1, GUI_FACE);
    }
}

/* ---- editing */

static int row_of(struct gui_grid *g, unsigned long id)        /* the place of the row with that id, or -1 */
{
    int first, lines, i, n = rows_of(g), cur = gui_vlist_get(g->w);
    if (id == NEW_ID)
        return has_new(g) ? n : -1;
    if (g->m.find)
        return g->m.find(g->m.ctx, id);
    if (cur >= 0 && cur < n && g->m.id(g->m.ctx, cur) == id)
        return cur;
    lines = gui_vlist_shown(g->w, &first);      /* (without find: a screen either side of the rows on show) */
    for (i = first - lines < 0 ? 0 : first - lines; i < first + 2 * lines + 1 && i < n; i++)
        if (g->m.id(g->m.ctx, i) == id)
            return i;
    return -1;
}

/* The cell can be edited: its column's (GUI_COL_EDIT, the model has set) and not locked. k: its content. */
static int editable(struct gui_grid *g, int row, int c, struct gui_cell *k)
{
    if (row < 0 || row > rows_of(g) || c < 0 || c >= g->n || !(g->col[c].flags & GUI_COL_EDIT) || !g->m.set
        || (g->col[c].flags & GUI_COL_HIDDEN) || (row == rows_of(g) && !has_new(g)) || (c && gui_vl_icons(g->w)))
        return 0;                               /* (G4: in an icon view, column 0 alone: the names) */
    memset(k, 0, sizeof *k);
    if (row == rows_of(g))                      /* (G3: the new row, empty until the model adds it) */
        return 1;
    g->m.cell(g->m.ctx, row, c, k);
    return !(k->flags & (GUI_CELL_LOCKED | GUI_CELL_EMPTY));
}

/* The cell's rectangle in the list, if it shows whole there (else 0). */
static int cell_rect(struct gui_grid *g, int row, int c, struct gfx_rect *r)
{
    struct gui_widget *w = g->w;
    int first, lines = gui_vlist_shown(w, &first), p = place_of(g, c), bottom;
    struct gfx_rect reg;
    if (row < first || row >= first + lines || p < 0 || !g->pw[p])
        return 0;
    r->x = g->px[p], r->y = w->r.y + 1 + HEAD_H + (row - first) * GUI_ROW_H, r->w = g->pw[p], r->h = GUI_ROW_H;
    reg = region(g, p, r->y, GUI_ROW_H);
    bottom = w->r.y + w->r.h - 1 - (g->hsb.r.w ? GUI_SB - 1 : 0);
    return r->x >= reg.x && r->x + r->w <= reg.x + reg.w && r->y + r->h <= bottom;
}

static void place_editor(struct gui_grid *g)   /* over its cell, or out of sight while that doesn't show */
{
    struct gfx_rect r;
    int row = row_of(g, g->ed_id);
    if (gui_vl_icons(g->w)) {                   /* (G4: over the icon's name) */
        if (row >= 0 && gui_vl_label(g->w, row, &r))
            gui_place(g->ed, r.x, r.y, r.w, r.h);
        else
            gui_place(g->ed, g->w->r.x, g->w->r.y, 0, 0);
        return;
    }
    if (row >= 0 && cell_rect(g, row, g->ed_col, &r)) {
        struct gui_cell k;                      /* (G4: a cell's icon left showing, the editor after it) */
        int in = 0;
        memset(&k, 0, sizeof k);
        if (row < rows_of(g)) {
            g->m.cell(g->m.ctx, row, g->ed_col, &k);
            in = k.icon && r.w > 2 * (GUI_ICON_W + 3) ? GUI_ICON_W + 3 : 0;
        }
        gui_place(g->ed, r.x - 1 + in, r.y, r.w - in, r.h);    /* (its text where the cell's is) */
    } else {
        gui_place(g->ed, g->w->r.x, g->w->r.y, 0, 0);
    }
}

static void edit_end(struct gui_grid *g, int focus)    /* the editor gone (focus: the keyboard back to the list) */
{
    struct gui_widget *x = g->ed;
    if (!g->editing)
        return;
    g->editing = 0, g->ed = NULL, g->ed_step = 0;
    gui_error(x, NULL);
    x->flags |= GUI_HIDDEN;
    gui_place(x, g->w->r.x, g->w->r.y, 0, 0);
    if (focus && g->w->win && g->w->win->focus == x)
        gui_focus(g->w);
    gui_damage(g->w);
}

/* The editor's value as the model is given it: 0, or -1 with why (not a number, out of range, partly filled). */
static int edited(struct gui_grid *g, struct gui_cell *in, char *text, int room, char *why, int wroom)
{
    const struct gcol *col = &g->col[g->ed_col];
    struct gui_widget *x = g->ed;
    char a[32], b[32];
    int r;
    switch (col->kind) {
    case GUI_CELL_NUMBER:
        r = number_parse(gui_get_text(x), col->decimals, &in->number);
        if (r == -2) {
            snprintf(why, (size_t)wroom, GUI_T("At most %d places after the mark"), col->decimals);
            return -1;
        }
        if (r) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("A number, please"));
            return -1;
        }
        if ((col->min || col->max) && (in->number < col->min || in->number > col->max)) {
            number_text(col->min, col->decimals, a, sizeof a);
            number_text(col->max, col->decimals, b, sizeof b);
            snprintf(why, (size_t)wroom, GUI_T("Between %s and %s"), a, b);
            return -1;
        }
        return 0;
    case GUI_CELL_CHOICE:
        in->item = gui_value(x);
        return 0;
    case GUI_CELL_DATE:
        in->date = gui_datetime_get(x);
        return 0;
    case GUI_CELL_TIME:
        in->time = gui_datetime_get(x);
        return 0;
    }
    if (col->tmpl) {                            /* (a template: its places' characters; partly filled is wrong) */
        if (mask_strip(col->tmpl, gui_get_text(x), text, room) > 0 && !mask_complete(col->tmpl, gui_get_text(x))) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("Not filled in: each _ wants a character"));
            return -1;
        }
    } else {
        snprintf(text, (size_t)room, "%s", gui_get_text(x));
    }
    in->text = text;
    return 0;
}

static int unchanged(struct gui_grid *g, const struct gui_cell *in)
{
    switch (g->col[g->ed_col].kind) {
    case GUI_CELL_NUMBER: return in->number == g->was.number;
    case GUI_CELL_CHOICE: return in->item == g->was.item;
    case GUI_CELL_DATE: return in->date == g->was.date;
    case GUI_CELL_TIME: return in->time == g->was.time;
    }
    return !strcmp(in->text, g->was_text ? g->was_text : "");
}

static void step_col(struct gui_grid *g, int dir);

/* The edit committed: its value to the model's set. Taken (or unchanged): the editor gone, GUI_ON_CHANGE (the
   current cell is the one changed), then the current cell moved by dx, dy (Tab, Enter). Refused: the editor stays,
   marked with the reason (and given the keyboard back, unless it was leaving: left). 0, or -1 refused. */
static int edit_commit(struct gui_grid *g, int dx, int dy, int left)
{
    struct gui_widget *w = g->w;
    struct gui_cell in;
    char why[160], text[256];
    int row, same;
    if (!g->editing)
        return 0;
    if ((row = row_of(g, g->ed_id)) < 0) {      /* (its row gone: given up) */
        edit_end(g, !left);
        return 0;
    }
    memset(&in, 0, sizeof in);
    why[0] = text[0] = 0;
    if (edited(g, &in, text, sizeof text, why, sizeof why) != 0)
        goto refused;
    same = unchanged(g, &in);
    if (!same && g->m.set(g->m.ctx, row, g->ed_col, &in, why, sizeof why) != 0) {
        if (!why[0])
            snprintf(why, sizeof why, "%s", GUI_T("Not taken"));
        goto refused;
    }
    edit_end(g, !left);
    if (!same)
        gui_send(w, GUI_ON_CHANGE);
    if (dy && row + dy >= 0 && row + dy < rows_of(g) + has_new(g))
        gui_vl_go(w, row + dy, 0);
    if (dx)
        step_col(g, dx);
    return 0;
refused:
    gui_error(g->ed, why);
    if (!left)
        gui_focus(g->ed);
    gui_damage(w);
    return -1;
}

/* (G3) An edit begun in the new row: the model's add asked first, the row added chosen alone (GUI_ON_SELECT). Its
   place, or -1 (refused). */
static int add_row(struct gui_grid *g, int at)
{
    int r = g->m.add(g->m.ctx, at);
    if (r < 0 || r >= rows_of(g))
        return -1;
    gui_vlist_changed(g->w);
    gui_vl_go(g->w, r, 0);
    return r;
}

static struct gui_style *ed_style(int line)    /* a field in a row's height: no border (S2); (G4) a list's name being
                                                   edited, a line round it (Explorer's), so that it shows as an edit */
{
    static struct gui_style *st[2];
    if (!st[line] && (st[line] = gui_style_make()) != NULL)
        gui_style_border(st[line], line ? GUI_BORDER_LINE : GUI_BORDER_NONE);
    return st[line];
}

static int ed_keys(struct gui_widget *x, struct gui_ev *e);

static void ed_on(struct gui_widget *x, int what)      /* (the choice's: an item chosen in its dropped list) */
{
    struct gui_grid *g = G(x->parent);
    if (what == GUI_ON_SELECT && g->editing && g->ed == x && !g->ed_step)
        edit_commit(g, 0, 0, 0);
    g->ed_step = 0;
}

static void ed_left(struct gui_widget *x)       /* (V3's gui_check_left: the keyboard went elsewhere) committed */
{
    struct gui_grid *g = G(x->parent);
    if (g->editing && g->ed == x)
        edit_commit(g, 0, 0, 1);
}

static struct gui_widget *editor(struct gui_grid *g, int k, int secs)  /* the kind's editor, made when first wanted */
{
    struct gui_widget *x = g->eds[k];
    if (x && k == ED_TIME && g->ed_secs != secs) {     /* (a time field's seconds are made with it) */
        gui_remove(x);
        x = g->eds[k] = NULL;
    }
    if (x)
        return x;
    switch (k) {
    case ED_FIELD:
        x = gui_field(g->w, 8);
        gui_set_style(x, ed_style(0));
        break;
    case ED_CHOICE:
        x = gui_choice(g->w, 8);
        gui_on(x, ed_on, 0);
        break;
    case ED_DATE:
        x = gui_date_field(g->w, 0);
        break;
    default:
        x = gui_time_field(g->w, 0, secs);
        g->ed_secs = secs;
    }
    gui_keys(x, ed_keys);                       /* (the toolkit's own widget: its keys, its leaving the grid's) */
    if (gui_ext_of(x))
        x->ext->left = ed_left;
    x->id = k;
    x->flags |= GUI_HIDDEN | GUI_NOTAB;
    gui_place(x, g->w->r.x, g->w->r.y, 0, 0);
    return g->eds[k] = x;
}

/* An edit begun in the cell: its value in the editor (typed: the text replaced by the key, which the editor is
   then given; else the text kept, the caret at its end), the editor over it with the keyboard. 0, or -1 (not
   editable, or the edit under way refused). */
static int edit_start(struct gui_grid *g, int row, int c, struct gui_ev *typed)
{
    const struct gcol *col = &g->col[c];
    struct gui_cell k;
    struct gui_widget *x;
    char t[256], allow[16];
    int kind = col->kind, ek = kind == GUI_CELL_CHOICE ? ED_CHOICE : kind == GUI_CELL_DATE ? ED_DATE
                                : kind == GUI_CELL_TIME ? ED_TIME : ED_FIELD, n;
    if (g->editing && edit_commit(g, 0, 0, 0) != 0)
        return -1;
    if (kind == GUI_CELL_CHECK || !editable(g, row, c, &k))
        return -1;
    if (row == rows_of(g) && ((row = add_row(g, row)) < 0 || !editable(g, row, c, &k)))
        return -1;                              /* (the new row: added first) */
    x = editor(g, ek, (col->flags & GUI_COL_SECONDS) != 0);
    g->was = k;
    free(g->was_text);
    g->was_text = strdup(k.text ? k.text : "");
    switch (kind) {
    case GUI_CELL_NUMBER:
        gui_field_template(x, NULL);
        snprintf(allow, sizeof allow, "0123456789-%c", col->decimals ? decimal_mark() : '-');
        gui_field_allow(x, allow);
        number_text(k.number, col->decimals, t, sizeof t);
        gui_set_text(x, typed ? "" : t);
        break;
    case GUI_CELL_CHOICE:
        gui_choice_clear(x);
        for (n = 0; col->items && col->items[n]; n++)
            gui_choice_add(x, GUI_T(col->items[n]));
        gui_set_value(x, k.item);
        break;
    case GUI_CELL_DATE:
        gui_datetime_set(x, gui_date_valid(k.date) ? k.date : gui_today());
        break;
    case GUI_CELL_TIME:
        gui_datetime_set(x, k.time >= 0 && k.time < 240000 ? k.time : 0);
        break;
    default:
        gui_field_allow(x, NULL);
        gui_field_template(x, col->tmpl);
        gui_set_text(x, typed ? "" : k.text ? k.text : "");
    }
    if (ek == ED_FIELD)                         /* (G4: a list's name framed; a cell's editor in its cell's place) */
        gui_set_style(x, ed_style(!(g->flags & GUI_GRID_CELLS) || gui_vl_icons(g->w)));
    gui_error(x, NULL);
    g->editing = 1, g->ed = x, g->ed_id = g->m.id(g->m.ctx, row), g->ed_col = c, g->ed_step = 0;
    x->flags &= ~GUI_HIDDEN;
    fit(g);
    place_editor(g);
    gui_focus(x);
    if (ek == ED_DATE || ek == ED_TIME) {       /* (G4: a date or time typed from its first part, whatever part the
                                                   field was left at the last time) */
        struct gui_ev h;
        memset(&h, 0, sizeof h);
        h.type = GUI_EV_KEY, h.key = GUI_K_HOME;
        gui_event_to(x, &h);
    }
    if (typed && ek != ED_CHOICE) {
        gui_event_to(x, typed);
    } else if (ek == ED_CHOICE || (ek == ED_FIELD && (g->flags & GUI_GRID_CELLS) && !gui_vl_icons(g->w))) {
                                                /* (a choice's list dropped at once; a field's caret at its text's end,
                                                   not all of it chosen as the focus left it. G4: without
                                                   GUI_GRID_CELLS, and in an icon view, a list's names are edited:
                                                   all of it chosen, what is typed taking its place) */
        struct gui_ev d;
        memset(&d, 0, sizeof d);
        d.type = GUI_EV_KEY, d.key = ek == ED_FIELD ? GUI_K_END : GUI_K_DOWN;
        d.mods = ek == ED_FIELD ? 0 : GLOS_MOD_ALT;
        gui_event_to(x, &d);
    }
    gui_damage(g->w);
    return 0;
}

/* (G4, without GUI_GRID_CELLS) Tab after an edit, or from a check's framed cell: the row's next editable cell that way
   (Shift+Tab: back), an edit begun there, or a check's cell framed (Space turns it); none: the row as it was. */
static void tab_on(struct gui_grid *g, int dir)
{
    struct gui_cell k;
    int row = gui_vlist_get(g->w), p;
    g->cellshow = 0;
    gui_damage(g->w);
    if (row < 0 || row >= rows_of(g))
        return;
    for (p = first_shown(g, place_of(g, g->ccol) + dir, dir); p >= 0; p = first_shown(g, p + dir, dir)) {
        int c = g->order[p];
        if (!editable(g, row, c, &k))
            continue;
        go_col(g, c);
        if (g->col[c].kind == GUI_CELL_CHECK)
            g->cellshow = 1;
        else
            edit_start(g, row, c, NULL);
        return;
    }
}

/* The editor's keys, the grid's first (gui_keys): Enter commits and goes down, Tab across (Shift+Tab back), Esc leaves
   the cell as it was; a field's Up and Down commit and go up or down. (The keyboard gone elsewhere commits it: ed_left;
   refused, it stays marked.) */
static int ed_keys(struct gui_widget *x, struct gui_ev *e)
{
    struct gui_grid *g = G(x->parent);
    int k = x->id;
    if (!g->editing || g->ed != x || e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT)
        || (k == ED_DATE && gui_datetime_dropped(x)))
        return 0;
    g->ed_step = k == ED_CHOICE && (e->key == GUI_K_UP || e->key == GUI_K_DOWN || e->key == GUI_K_LEFT
                                    || e->key == GUI_K_RIGHT || e->key == GUI_K_HOME || e->key == GUI_K_END);
    switch (e->key) {
    case GUI_K_ENTER:
    case GUI_K_KPENTER:                         /* (G4: a list's name, without GUI_GRID_CELLS: the row stays) */
        edit_commit(g, 0, (g->flags & GUI_GRID_CELLS) && !gui_vl_icons(g->w), 0);
        return 1;
    case GUI_K_TAB:
        if (gui_vl_icons(g->w))                 /* (G4: an icon's name, nothing beside it) */
            edit_commit(g, 0, 0, 0);
        else if (g->flags & GUI_GRID_CELLS)
            edit_commit(g, e->mods & GLOS_MOD_SHIFT ? -1 : 1, 0, 0);
        else if (edit_commit(g, 0, 0, 0) == 0)  /* (G4: on along the row, to its next editable cell) */
            tab_on(g, e->mods & GLOS_MOD_SHIFT ? -1 : 1);
        return 1;
    case GUI_K_ESC:
        edit_end(g, 1);
        return 1;
    case GUI_K_UP:
    case GUI_K_DOWN:
        if (k == ED_FIELD) {
            edit_commit(g, 0, e->key == GUI_K_UP ? -1 : 1, 0);
            return 1;
        }
        break;
    }
    return 0;
}

/* A check's cell turned (Space, a press on its box): set at once. */
static void check_turn(struct gui_grid *g, int row, int c)
{
    struct gui_cell k, in;
    char why[160];
    if (g->col[c].kind != GUI_CELL_CHECK || !editable(g, row, c, &k))
        return;
    if (row == rows_of(g) && ((row = add_row(g, row)) < 0 || !editable(g, row, c, &k)))
        return;
    memset(&in, 0, sizeof in);
    in.on = !k.on;
    why[0] = 0;
    if (g->m.set(g->m.ctx, row, c, &in, why, sizeof why) != 0) {
        gui_grid_cell_error(g->w, g->m.id(g->m.ctx, row), c, why[0] ? why : GUI_T("Not taken"));
        return;
    }
    gui_grid_cell_error(g->w, g->m.id(g->m.ctx, row), c, NULL);
    gui_damage(g->w);
    gui_send(g->w, GUI_ON_CHANGE);
}

/* ---- (G3) rows deleted, rows copied */

static void drop_marks(struct gui_grid *g, unsigned long id)   /* the app's marks on a row gone */
{
    int i;
    for (i = 0; i < g->nerrs; i++)
        if (g->errs[i].id == id) {
            free(g->errs[i].why);
            g->errs[i--] = g->errs[--g->nerrs];
        }
}

/* The ids of the rows chosen (the current row's if none is), the new row's left out: how many (ids malloc'd). */
static int chosen_ids(struct gui_grid *g, unsigned long **ids)
{
    int n = gui_vlist_chosen(g->w, NULL, 0), k = 0, i, cur = gui_vlist_get(g->w);
    unsigned long *a = malloc((size_t)(n + 1) * sizeof *a);
    if (!a)
        return 0;
    gui_vlist_chosen(g->w, a, n);
    for (i = 0; i < n; i++)
        if (a[i] != NEW_ID)
            a[k++] = a[i];
    if (!k && cur >= 0 && cur < rows_of(g))
        a[k++] = id_at(g, cur);
    *ids = a;
    return k;
}

/* Del: the model's del asked for the rows chosen (it may ask the user); deleted, the row at the current place the
   current one, chosen alone. */
static void delete_rows(struct gui_grid *g)
{
    struct gui_widget *w = g->w;
    unsigned long *ids = NULL;
    int n = chosen_ids(g, &ids), cur = gui_vlist_get(w), i, total;
    if (n && g->m.del(g->m.ctx, ids, n) == 0) {
        for (i = 0; i < n; i++)
            drop_marks(g, ids[i]);
        gui_vlist_changed(w);
        total = rows_of(g) + has_new(g);
        if (total > 0)
            gui_vl_go(w, cur < 0 ? 0 : cur < total ? cur : total - 1, 0);
        else
            gui_vlist_set(w, -1);
        gui_damage(w);
    }
    free(ids);
}

static int by_place(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

/* Ctrl+C: the rows chosen as text, a line each in their order, their cells shown (as drawn, a check's Yes or No) in
   the columns' order, a tab between. */
static void copy_rows(struct gui_grid *g)
{
    unsigned long *ids = NULL;
    int n = chosen_ids(g, &ids), *at = malloc((size_t)(n + 1) * sizeof *at), k = 0, i, p;
    char *out = NULL, buf[96];
    size_t len = 0, room = 0;
    if (!at || !n)
        goto done;
    if (g->m.find) {                            /* (each row's place, then in order) */
        for (i = 0; i < n; i++)
            if ((at[k] = g->m.find(g->m.ctx, ids[i])) >= 0 && at[k] < rows_of(g))
                k++;
        qsort(at, (size_t)k, sizeof *at, by_place);
    } else {
        for (i = 0; i < rows_of(g) && k < n; i++)
            if (gui_vlist_is_chosen(g->w, id_at(g, i)))
                at[k++] = i;
    }
    for (i = 0; i < k; i++) {
        int sep = 0;
        for (p = 0; p < g->n; p++) {
            struct gui_cell c;
            const char *t;
            size_t tl, j;
            if (!g->pw[p] && (g->col[g->order[p]].flags & GUI_COL_HIDDEN))
                continue;
            memset(&c, 0, sizeof c);
            g->m.cell(g->m.ctx, at[i], g->order[p], &c);
            t = c.flags & GUI_CELL_EMPTY ? ""
                : g->col[g->order[p]].kind == GUI_CELL_CHECK ? (c.on ? GUI_T("Yes") : GUI_T("No"))
                : cell_text(g, g->order[p], &c, buf, sizeof buf);
            tl = strlen(t);
            if (len + tl + 4 > room) {
                char *m = realloc(out, room = (len + tl + 4) * 2);
                if (!m)
                    goto done;
                out = m;
            }
            if (sep++)
                out[len++] = '\t';
            for (j = 0; j < tl; j++)            /* (a tab or a line's end in a cell: a space) */
                out[len++] = t[j] == '\t' || t[j] == '\r' || t[j] == '\n' ? ' ' : t[j];
        }
        if (out) {
            out[len++] = '\r';
            out[len++] = '\n';
        }
    }
    if (out)
        gui_clip_set(out, len);
done:
    free(out);
    free(at);
    free(ids);
}

/* (G4) Shift, Ctrl, Alt, the locks, the Windows keys: what comes with a key, not a key of its own. */
static int modifier(const struct gui_ev *e)
{
    switch (e->key) {
    case 0x2A: case 0x36: case 0x1D: case 0x11D: case 0x38: case 0x138: case 0x3A: case 0x45: case 0x46:
    case 0x15B: case 0x15C:
        return 1;
    }
    return 0;
}

/* ---- (G4) a slow second press (GUI_GRID_SLOW: Explorer's rename). A press on the row chosen alone, in a cell that can
   be edited, isn't acted on yet: let go where it was pressed, a timer of the double click's time begins; a second press
   before it ends (a double click: the list's GUI_ON_ACTIVATE), a drag, a key or the keyboard gone elsewhere forget it;
   at its end, the row still the one chosen alone, the edit begins in that cell. */
static void slow_press(struct gui_grid *g, const struct gui_ev *e, int row, int c)
{
    struct gui_cell k;
    unsigned long id;
    g->slow = 0;
    gui_timer(g->w, 0);
    if (!(g->flags & GUI_GRID_SLOW) || e->button != 1 || e->clicks != 1 || e->mods & (GLOS_MOD_SHIFT | GLOS_MOD_CTRL)
        || row < 0 || row >= rows_of(g) || row != gui_vlist_get(g->w) || c < 0 || c >= g->n
        || g->col[c].kind == GUI_CELL_CHECK || gui_vlist_chosen(g->w, NULL, 0) != 1
        || !gui_vlist_is_chosen(g->w, id = g->m.id(g->m.ctx, row)) || !editable(g, row, c, &k))
        return;
    g->slow = 1, g->slow_id = id, g->slow_col = c, g->slow_x = e->x, g->slow_y = e->y;
}

static int slow_event(struct gui_grid *g, const struct gui_ev *e)     /* 1: its timer's (taken) */
{
    int row;
    switch (e->type) {
    case GUI_EV_MOVE:
        if (g->slow == 1 && e->buttons & 1 && abs(e->x - g->slow_x) + abs(e->y - g->slow_y) > 4)
            g->slow = 0;                        /* (a drag) */
        return 0;
    case GUI_EV_RELEASE:
        if (g->slow == 1) {
            g->slow = 2;
            gui_timer(g->w, gui_dblclick_ms() + 10);
        }
        return 0;
    case GUI_EV_TIMER:
        gui_timer(g->w, 0);
        if (g->slow == 2 && !g->editing && gui_is_focus(g->w) && (row = row_of(g, g->slow_id)) >= 0
            && row == gui_vlist_get(g->w) && gui_vlist_chosen(g->w, NULL, 0) == 1
            && gui_vlist_is_chosen(g->w, g->slow_id)) {
            g->slow = 0;
            if (!gui_vl_icons(g->w))
                go_col(g, g->slow_col);
            edit_start(g, row, g->slow_col, NULL);
        }
        g->slow = 0;
        return 1;
    case GUI_EV_KEY:
        if (modifier(e))
            return 0;
        /* fall through */
    case GUI_EV_BLUR:
        if (g->slow) {
            g->slow = 0;
            gui_timer(g->w, 0);
        }
        return 0;
    }
    return 0;
}

/* (G4) An icon view of a list made a grid: the names (column 0) edited there, by F2, the app's gui_grid_edit and a slow
   second press on a name; a press elsewhere commits the edit first. The rest is the list's. */
static int icon_event(struct gui_grid *g, struct gui_ev *e)
{
    struct gui_widget *w = g->w;
    struct gfx_rect r;
    int row, was = g->editing;
    if (slow_event(g, e))
        return 1;
    switch (e->type) {
    case GUI_EV_PRESS:
        if (g->editing && edit_commit(g, 0, 0, 0) != 0)
            return 1;
        row = gui_vl_row_at(w, e->x, e->y);
        if (!was && row >= 0 && gui_vl_label(w, row, &r) && e->x >= r.x && e->x < r.x + r.w && e->y >= r.y
            && e->y < r.y + r.h)
            slow_press(g, e, row, 0);
        else
            slow_press(g, e, -1, -1);
        return -1;
    case GUI_EV_KEY:
        if (e->key == GUI_K_F1 + 1 && !(e->mods & (GLOS_MOD_ALT | GLOS_MOD_CTRL)) && (row = gui_vlist_get(w)) >= 0) {
            edit_start(g, row, 0, NULL);        /* F2: the name kept, all of it chosen */
            return 1;
        }
        return -1;
    }
    return -1;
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

static int grid_event(struct gui_widget *w, struct gui_ev *e)
{
    struct gui_grid *g = G(w);
    int p, was = g->editing;
    if (gui_vl_icons(w))
        return icon_event(g, e);
    if (slow_event(g, e))
        return 1;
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
        g->cellshow = 0;
        if (g->editing && edit_commit(g, 0, 0, 0) != 0)
            return 1;                           /* (an edit refused keeps the keyboard) */
        slow_press(g, e, -1, -1);
        if (e->y >= w->r.y + 1 + HEAD_H && (p = place_at(g, e->x)) >= 0) {
            int c = g->order[p], first, row;
            gui_vlist_shown(w, &first);
            row = first + (e->y - (w->r.y + 1 + HEAD_H)) / GUI_ROW_H;
            if (!was)                           /* (G4: a slow second press on the row, to edit the cell) */
                slow_press(g, e, row, c);
            if (g->ccol != c) {
                g->ccol = c;
                if (g->flags & GUI_GRID_CELLS)
                    see_col(g, c);
                gui_damage(w);
            }
            if (e->button == 1 && row < rows_of(g) && g->col[c].kind == GUI_CELL_CHECK && e->clicks == 1) {
                int bx = g->px[p] + (g->pw[p] - CHECK_W) / 2;  /* (a press on a check's box turns it: the row first) */
                if (e->x >= bx && e->x < bx + CHECK_W) {
                    if (gui_vlist_get(w) != row || !gui_vlist_is_chosen(w, g->m.id(g->m.ctx, row)))
                        gui_vl_go(w, row, 0);
                    check_turn(g, row, c);
                    return 1;
                }
            }
            if (e->clicks == 2 && e->button == 1 && g->flags & GUI_GRID_CELLS && row == gui_vlist_get(w)
                && row < rows_of(g) + has_new(g) && edit_start(g, row, c, NULL) == 0)
                return 1;                       /* (a double click edits the cell) */
        }
        return -1;
    case GUI_EV_MOVE:                           /* over a wrong cell: its reason the tooltip */
        if (e->y >= w->r.y + 1 + HEAD_H && (p = place_at(g, e->x)) >= 0 && !e->buttons) {
            int first, row, c = g->order[p];
            struct gui_cell k;
            const char *why = NULL;
            gui_vlist_shown(w, &first);
            row = first + (e->y - (w->r.y + 1 + HEAD_H)) / GUI_ROW_H;
            if (row < rows_of(g)) {
                unsigned long id = g->m.id(g->m.ctx, row);
                memset(&k, 0, sizeof k);
                g->m.cell(g->m.ctx, row, c, &k);
                why = cell_why(g, id, c, &k);
            }
            gui_tip_at(w, why ? row * (g->n + 1) + c + 1 : 0, why);
        }
        return -1;
    case GUI_EV_KEY:
        if ((e->mods & (GLOS_MOD_ALT | GLOS_MOD_CTRL)) == GLOS_MOD_CTRL && e->ch == 3) {
            copy_rows(g);                       /* (G3) Ctrl+C */
            return 1;
        }
        if (e->mods & (GLOS_MOD_ALT | GLOS_MOD_CTRL))
            return -1;
        if (g->cellshow) {                      /* (G4: a check's cell framed after an edit's Tab: on along the row,
                                                   Space turns it, Esc back to the row; any other key, the row's) */
            if (e->key == GUI_K_TAB) {
                tab_on(g, e->mods & GLOS_MOD_SHIFT ? -1 : 1);
                return 1;
            }
            if (e->key == GUI_K_ESC) {
                g->cellshow = 0;
                gui_damage(w);
                return 1;
            }
            if (e->key != GUI_K_SPACE && !modifier(e)) {
                g->cellshow = 0;
                gui_damage(w);
            }
        }
        if (e->key == GUI_K_DEL && (g->flags & GUI_GRID_DELETE) && g->m.del) {
            delete_rows(g);                     /* (G3) Del */
            return 1;
        }
        {                                       /* (G2) editing begun, a check turned */
            int row = gui_vlist_get(w), cells = (g->flags & GUI_GRID_CELLS) != 0;
            if (row >= 0 && e->key == GUI_K_F1 + 1) {   /* F2: the text kept */
                edit_start(g, row, g->ccol, NULL);
                return 1;
            }
            if (row >= 0 && e->key == GUI_K_SPACE && g->col[g->ccol].kind == GUI_CELL_CHECK) {
                check_turn(g, row, g->ccol);
                return 1;
            }
            if (row >= 0 && cells && (e->key == GUI_K_ENTER || e->key == GUI_K_KPENTER)
                && edit_start(g, row, g->ccol, NULL) == 0)
                return 1;
            if (row >= 0 && cells && e->ch > 0x20 && e->ch != 0x7F && g->col[g->ccol].kind != GUI_CELL_CHECK) {
                struct gui_cell k;                      /* typing: the text replaced */
                if (editable(g, row, g->ccol, &k)) {
                    edit_start(g, row, g->ccol, e);
                    return 1;
                }
            }
        }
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

static void grid_measure(struct gui_widget *w, int *pw, int *ph)
{
    struct gui_grid *g = G(w);
    int c, tw = 0;
    for (c = 0; c < g->n; c++)
        if (!(g->col[c].flags & GUI_COL_HIDDEN))
            tw += g->col[c].width;
    *pw = (tw < 120 ? 120 : tw > 400 ? 400 : tw) + GUI_SB + 2;     /* (wider than that: it scrolls across) */
    *ph = HEAD_H + 6 * GUI_ROW_H + 2;
}

static void grid_layout(struct gui_widget *w)
{
    struct gui_grid *g = G(w);
    if (!gui_vl_icons(w))
        fit(g);
    if (g->editing)
        place_editor(g);
}

static void grid_view(struct gui_widget *w)    /* (G4) the view is changing: the edit committed, or given up; the
                                                   keyboard the list's again */
{
    struct gui_grid *g = G(w);
    if (g->editing && edit_commit(g, 0, 0, 0) != 0)
        edit_end(g, 1);
    g->cellshow = 0;
    if (g->slow) {
        g->slow = 0;
        gui_timer(w, 0);
    }
}

static void grid_changed(struct gui_widget *w) /* rows came, went or moved: the edit follows its row, or is given up */
{
    struct gui_grid *g = G(w);
    if (g->editing && row_of(g, g->ed_id) < 0)
        edit_end(g, 1);
}

static void grid_columns(struct gui_widget *w, int *order, int *widths, int set)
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
    for (i = 0; i < g->nerrs; i++)
        free(g->errs[i].why);
    free(g->errs);
    free(g->was_text);
    free(g->col);
    free(g->order);
    free(g->px);
    free(g->pw);
    free(g);
}

static void grid_free(struct gui_widget *w) { drop(G(w)); }

/* (2026-12-20, vlist.c's finer damage) The grid's part of the whole's look: its columns' places, its scrolling across,
   its flags (fitted first, as its drawing fits them); 0 while an edit is under way (its editor is placed over its cell
   as the list is drawn) or the app draws a column's cells. */
static unsigned grid_key(struct gui_widget *w, unsigned h)
{
    struct gui_grid *g = G(w);
    int p;
    if (g->editing)
        return 0;
    fit(g);
    for (p = 0; p < g->n; p++)
        if ((g->col[p].flags & GUI_COL_OWN) && GUI_OWNER(w))
            return 0;
    h = gui_look(h, (unsigned)g->n), h = gui_look(h, (unsigned)g->aw), h = gui_look(h, (unsigned)g->fw);
    h = gui_look(h, (unsigned)g->fz), h = gui_look(h, (unsigned)g->hx), h = gui_look(h, (unsigned)g->hsb.r.w);
    h = gui_look(h, g->flags & (GUI_GRID_LINES | GUI_GRID_CELLS)), h = gui_look(h, (unsigned)has_new(g));
    for (p = 0; p < g->n; p++) {
        h = gui_look(h, (unsigned)g->order[p]);
        h = gui_look(h, (unsigned)g->px[p]);
        h = gui_look(h, (unsigned)g->pw[p]);
    }
    return h;
}

/* (... and) Row i, on the screen's line `line`: each place's look (what draw_cell draws there: the cell's text as
   shown, its check, icon, colour, flags and mark, with its row's choice, ring and current cell) and rectangle (as
   grid_draw clips it), and the row's rectangle; how many places (i -1: only that). */
static int grid_line(struct gui_widget *w, int i, int line, unsigned *look, struct gfx_rect *r, struct gfx_rect *rr,
                     int room)
{
    struct gui_grid *g = G(w);
    int p, y0 = w->r.y + 1 + HEAD_H, y = y0 + line * GUI_ROW_H, x0 = x0_of(g), cur = gui_vlist_get(w);
    int focus = gui_is_focus(w), exists = i < rows_of(g) + has_new(g);
    struct gfx_rect rows = { x0, y0, g->aw, w->r.h - 2 - HEAD_H - (g->hsb.r.w ? GUI_SB - 1 : 0) };
    unsigned long id = 0;
    unsigned row = GUI_LOOK0;
    if (i < 0 || g->n > room)
        return g->n;
    rr->x = x0, rr->y = y, rr->w = g->aw, rr->h = GUI_ROW_H;
    gfx_rect_cut(rr, &rows);
    if (exists) {
        id = id_at(g, i);
        row = gui_look(row, 1u + (unsigned)gui_vlist_is_chosen(w, id));
        row = gui_look(row, focus && i == cur);
        row = gui_look(row, focus && i == cur && ((g->flags & GUI_GRID_CELLS) || g->cellshow) ? 1u + (unsigned)g->ccol
                                                                                                : 0u);
        row = gui_look(row, id == NEW_ID);
    }
    for (p = 0; p < g->n; p++) {
        struct gfx_rect reg = region(g, p, y, GUI_ROW_H);
        int c = g->order[p];
        r[p].x = g->px[p], r[p].y = y, r[p].w = g->pw[p], r[p].h = GUI_ROW_H;
        if (!g->pw[p] || !gfx_rect_cut(&r[p], &reg) || !gfx_rect_cut(&r[p], rr)) {
            r[p].w = r[p].h = 0;
            look[p] = 0;
        } else if (!exists || id == NEW_ID) {
            look[p] = gui_look(row, (unsigned)p);
        } else {
            struct gui_cell k;
            char buf[96];
            const char *why;
            unsigned h;
            memset(&k, 0, sizeof k);
            g->m.cell(g->m.ctx, i, c, &k);
            why = cell_why(g, id, c, &k);
            h = gui_look_s(gui_look(row, (unsigned)c), cell_text(g, c, &k, buf, sizeof buf));
            h = gui_look(h, (unsigned)k.on), h = gui_look_icon(h, k.icon), h = gui_look(h, k.rgb);
            h = gui_look(h, k.flags), h = gui_look(h, why != NULL);
            look[p] = gui_look_s(h, why);
        }
    }
    return g->n;
}

static const struct gui_grid_ops grid_ops = { grid_draw, grid_event, grid_measure, grid_layout, grid_free,
                                              grid_columns, grid_changed, grid_view, grid_key, grid_line };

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

/* (gui_grid's own list) its virtual list's model, over the grid's: with GUI_GRID_ADD a row more, the new one */
static int gm_count(void *ctx) { return rows_of(ctx) + has_new(ctx); }

static void gm_row(void *ctx, int row, struct gui_vrow *out) { out->id = id_at(ctx, row); }

static int gm_find(void *ctx, unsigned long id)
{
    struct gui_grid *g = ctx;
    return id == NEW_ID ? (has_new(g) ? rows_of(g) : -1) : g->m.find(g->m.ctx, id);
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
    g->own = 1;
    gui_grid_ops = &grid_ops;                   /* (vlist.c's way here) */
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
    gui_grid_ops = &grid_ops;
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
    gui_vlist_changed(w);                       /* (GUI_GRID_ADD: the new row there or not) */
}

void gui_grid_frozen(struct gui_widget *w, int n)
{
    struct gui_grid *g = G(w);
    g->frozen = n < 0 ? 0 : n;
    fit(g);
    gui_damage(w);
}

void gui_grid_show(struct gui_widget *w, int col, int on)
{
    struct gui_grid *g = G(w);
    int p;
    if (col < 0 || col >= g->n || !(g->col[col].flags & GUI_COL_HIDDEN) == (on != 0))
        return;
    if (!on && g->editing && g->ed_col == col && edit_commit(g, 0, 0, 0) != 0)
        edit_end(g, 1);                         /* (its edit committed, or given up: the column goes) */
    if (on)
        g->col[col].flags &= ~GUI_COL_HIDDEN;
    else
        g->col[col].flags |= GUI_COL_HIDDEN;
    if (!on && g->ccol == col) {                /* (the current column moved to the first shown) */
        g->cellshow = 0;
        for (p = 0; p < g->n && (g->col[g->order[p]].flags & GUI_COL_HIDDEN); p++)
            ;
        g->ccol = p < g->n ? g->order[p] : 0;
    }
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

int gui_grid_edit(struct gui_widget *w, int row, int col)
{
    struct gui_grid *g = G(w);
    struct gui_cell k;
    if (col < 0 || col >= g->n || !editable(g, row, col, &k) || g->col[col].kind == GUI_CELL_CHECK)
        return -1;
    if (g->editing && edit_commit(g, 0, 0, 0) != 0)
        return -1;
    if (gui_vlist_get(w) != row)
        gui_vlist_set(w, row);
    fit(g);
    go_col(g, col);
    return edit_start(g, row, col, NULL);
}

void gui_grid_cell_error(struct gui_widget *w, unsigned long id, int col, const char *why)
{
    struct gui_grid *g = G(w);
    int i;
    for (i = 0; i < g->nerrs && (g->errs[i].id != id || g->errs[i].col != col); i++)
        ;
    if (i < g->nerrs) {                         /* (its mark replaced, or gone) */
        free(g->errs[i].why);
        if (why && why[0]) {
            g->errs[i].why = strdup(why);
        } else {
            g->errs[i] = g->errs[--g->nerrs];
            if (!g->nerrs) {
                free(g->errs);
                g->errs = NULL;
            }
        }
    } else if (why && why[0]) {
        struct cerr *e = realloc(g->errs, (size_t)(g->nerrs + 1) * sizeof *e);
        if (!e)
            return;
        g->errs = e;
        e[g->nerrs].id = id, e[g->nerrs].col = col, e[g->nerrs].why = strdup(why);
        g->nerrs++;
    }
    gui_damage(w);
}
