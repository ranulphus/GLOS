/* The virtual list (toolkit 2, step C3; docs/v1/toolkit-2.md 2): a list that keeps no rows. It asks the app's
 * model how many rows there are and, for the rows on the screen alone, what is in them, when it draws; so a
 * folder of ten thousand files shows its first screen at once, and rows may go on arriving while it shows
 * (gui_vlist_changed).
 *
 * What is chosen is kept by the rows' ids, which the model gives, so it survives sorting and rows arriving or
 * going. Sorting is the app's, since only the app has all the rows: a press on a column's head asks for it
 * (GUI_ON_SORT; gui_vlist_sort says which column and which way), and the app sorts and says the list changed.
 * A column's edge in the header is dragged to make it wider or narrower, and a column's head dragged sideways
 * moves the column (the order is the widget's: the model's cells keep their numbers).
 *
 * Views of the same rows: the detail view (rows of cells under a header), and three grids: big icons with the
 * name under each, small icons with the name beside each, and thumbnails (the app's pictures, GUI_THUMB square
 * at most) with the name under each. gui_list (list.c) stays for short lists that are simplest kept in the
 * widget. */
#include <stdio.h>

#include "guiint.h"

#include "vlistint.h"

#define CELL_W  76                      /* a big icon's place in the grid (as gui_list's big icons) */
#define SMALL_W 150                     /* a small icon's, its name beside it */
#define THUMB_W (GUI_THUMB + 16)        /* a thumbnail's */
#define ICON_GAP 4

#define VL(w) ((struct vlist *)(w))

static void owe(struct vlist *l);
static void seen_drawn(struct vlist *l, const struct gfx_rect *clip);

static int count(struct vlist *l) { int n = l->m.count ? l->m.count(l->m.ctx) : 0; return n > 0 ? n : 0; }
static int head_h(struct vlist *l) { return l->heads ? GUI_ROW_H + 3 : 0; }      /* (a grid's: heads made) */

static int icons(struct vlist *l) { return l->view != GUI_VIEW_DETAIL; }      /* a grid */
/* (S5) Its rows the app's (the detail view of a list that isn't a grid): their heights the app's measure's, each placed
   and drawn by owner.c (gui_own_ops, set by gui_owner_draw before any list is owned). */
#define OWNED(l) ((l)->owned && !(l)->grid && (l)->view == GUI_VIEW_DETAIL)
static int pic(struct vlist *l) { return l->view == GUI_VIEW_THUMBS ? GUI_THUMB : GUI_BIG_W; } /* its picture's side */
static int cell_w(struct vlist *l) { return l->view == GUI_VIEW_SMALL ? SMALL_W : l->view == GUI_VIEW_THUMBS ? THUMB_W : CELL_W; }
static int cell_h(struct vlist *l)
{
    return l->view == GUI_VIEW_SMALL ? GUI_ROW_H : pic(l) + ICON_GAP + gui_font->height + 6;
}

static int per_line(struct vlist *l)            /* rows a line of the screen: one, or the cells that fit across */
{
    int n = icons(l) ? (l->w.r.w - GUI_SB - 4) / cell_w(l) : 1;
    return n > 0 ? n : 1;
}

static int lines_of(struct vlist *l, int n) { return (n + per_line(l) - 1) / per_line(l); }

static int shown(struct vlist *l)               /* lines of the screen */
{
    int h = l->w.r.h - 2 - (icons(l) ? 0 : head_h(l)) - l->foot, unit = icons(l) ? cell_h(l) : GUI_ROW_H;
    if (OWNED(l))
        return gui_own_ops->vl_fit(&l->w, count(l));    /* (S5: the rows from the first shown that fit) */
    return h / unit > 1 ? h / unit : 1;
}

static int page_lines(struct vlist *l)          /* what Page Up and Page Down move by: a screen less a line, and a
                                                   line at least (one line of thumbnails may be all that fits) */
{
    return shown(l) > 1 ? shown(l) - 1 : 1;
}

static int col_x(struct vlist *l, int p)       /* (p a place, left to right) */
{
    int x = l->w.r.x + 1, i;
    for (i = 0; i < p; i++)
        x += l->widths[l->order[i]];
    return x;
}

static int col_w(struct vlist *l, int p)
{
    if (p == l->cols - 1) {
        int w = l->w.r.x + l->w.r.w - GUI_SB - col_x(l, p);
        return w > 0 ? w : 0;
    }
    return l->widths[l->order[p]];
}

static int place_at(struct vlist *l, int x)     /* the place a column's head at x has */
{
    int p;
    for (p = 0; p < l->cols - 1 && x >= col_x(l, p) + col_w(l, p); p++)
        ;
    return p;
}

static void place(struct vlist *l, int n)       /* (top is a line of the screen: a row, or a line of icons) */
{
    int lines = lines_of(l, n);
    if (OWNED(l)) {
        gui_own_ops->vl_place(&l->w, n);
        return;
    }
    if (l->top > lines - shown(l))
        l->top = lines - shown(l);
    if (l->top < 0)
        l->top = 0;
    l->sb.r.x = l->w.r.x + l->w.r.w - GUI_SB, l->sb.r.y = l->w.r.y, l->sb.r.w = GUI_SB, l->sb.r.h = l->w.r.h - l->foot;
    l->sb.total = lines, l->sb.page = shown(l), l->sb.pos = l->top;
}

static int is_chosen(struct vlist *l, unsigned long id)
{
    int i;
    for (i = 0; i < l->nchosen; i++)
        if (l->chosen[i] == id)
            return 1;
    return 0;
}

static void choose(struct vlist *l, unsigned long id, int on)
{
    int i;
    for (i = 0; i < l->nchosen; i++)
        if (l->chosen[i] == id) {
            if (!on)
                l->chosen[i] = l->chosen[--l->nchosen];
            return;
        }
    if (!on)
        return;
    if (l->nchosen == l->room) {
        int room = l->room * 2 + 16;
        unsigned long *n = realloc(l->chosen, (size_t)room * sizeof *n);
        if (!n)
            abort();
        l->chosen = n, l->room = room;
    }
    l->chosen[l->nchosen++] = id;
}

static unsigned long id_of(struct vlist *l, int row)
{
    struct gui_vrow r;
    memset(&r, 0, sizeof r);
    l->m.row(l->m.ctx, row, &r);
    return r.id;
}

static void see(struct vlist *l, int row)
{
    int line = row / per_line(l);
    if (row < 0)
        return;
    if (OWNED(l)) {
        gui_own_ops->vl_see(&l->w, row);
        return;
    }
    if (line < l->top)
        l->top = line;
    if (line >= l->top + shown(l))
        l->top = line - shown(l) + 1;
    if (l->top < 0)
        l->top = 0;
}

/* A grid: a row's cell (its place in the window), and the row at a place (-1: none). */
static void cell_at(struct vlist *l, int row, int *x, int *y)
{
    *x = l->w.r.x + 2 + (row % per_line(l)) * cell_w(l);
    *y = l->w.r.y + 1 + (row / per_line(l) - l->top) * cell_h(l) + 2;
}

static int icon_row(struct vlist *l, int x, int y, int n)
{
    int col = (x - l->w.r.x - 2) / cell_w(l), line = (y - l->w.r.y - 1) / cell_h(l) + l->top, r;
    if (x < l->w.r.x + 2 || y < l->w.r.y + 1 || col >= per_line(l) || x >= l->w.r.x + l->w.r.w - GUI_SB)
        return -1;
    r = line * per_line(l) + col;
    return r >= 0 && r < n ? r : -1;
}

static void vl_measure(struct gui_widget *w, int *pw, int *ph)
{
    struct vlist *l = VL(w);
    int i, tw = 0;
    if (l->grid) {                              /* (G1: a grid's columns) */
        gui_grid_ops->measure(w, pw, ph);
        return;
    }
    if (l->owned || GUI_OWNER(w))
        gui_own_ops->vl_sync(w);                /* (S5: the hooks as they are now, the rows' height asked) */
    for (i = 0; i < l->cols; i++)
        tw += l->widths[i];
    *pw = (tw > 120 ? tw : 120) + GUI_SB + 2;
    *ph = head_h(l) + 6 * (l->rowh > 0 ? l->rowh : GUI_ROW_H) + 2;
}

static void grid_draw(struct gui_widget *w, struct gfx_surface *s);

static void vl_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct vlist *l = VL(w);
    int on = !(w->flags & GUI_DISABLED), focus = gui_is_focus(w), i, c, p, y0 = w->r.y + 1 + head_h(l), n = count(l);
    struct gfx_rect frame = { w->r.x, w->r.y, w->r.w - GUI_SB + 1, w->r.h };
    struct gfx_rect clip = s->clip, in = { w->r.x + 1, y0, w->r.w - GUI_SB - 1, w->r.h - 2 - head_h(l) };
    if (l->grid && !icons(l)) {                 /* (G1: a grid's detail view, out of line) */
        grid_draw(w, s);
        return;
    }
    place(l, n);
    gui_field_edge(w, s, &frame, on, 0);        /* (its frame, or a style's border round it: S2) */
    if (icons(l)) {                             /* a grid: the lines on the screen alone */
        struct gfx_rect all = { w->r.x + 1, w->r.y + 1, w->r.w - GUI_SB - 1, w->r.h - 2 };
        int per = per_line(l), cw = cell_w(l), ch = cell_h(l), side = pic(l);
        gfx_rect_cut(&all, &clip);
        gfx_clip(s, &all);
        for (i = l->top * per; i < n && i < (l->top + shown(l) + 1) * per; i++) {
            struct gui_vrow r;
            int x, y, chosen, tw, lw, lx, ly, ix;
            unsigned fg;
            cell_at(l, i, &x, &y);
            if (y >= s->clip.y + s->clip.h || y + ch <= s->clip.y)
                continue;
            memset(&r, 0, sizeof r);
            l->m.row(l->m.ctx, i, &r);
            chosen = is_chosen(l, r.id);
            fg = chosen ? GUI_CHOSEN_TEXT : on && !r.dim ? GUI_FIELD_TEXT : GUI_DIM;
            tw = r.cell[0] ? gfx_text_width(gui_font, r.cell[0], -1) : 0;
            if (l->view == GUI_VIEW_SMALL) {    /* a small icon, its name beside it */
                int tx = x + 2 + GUI_ICON_W + 3, room = cw - GUI_ICON_W - 9;
                if (r.icon)
                    gui_draw_icon_ink(s, x + 2, y + (GUI_ROW_H - GUI_ICON_W) / 2, r.icon, GUI_ICON_W,
                                      on && !r.dim ? GUI_FIELD_TEXT : GUI_DIM);
                lw = tw < room ? tw : room;
                if (chosen)
                    gfx_fill(s, tx - 2, y, lw + 4, GUI_ROW_H, GUI_CHOSEN);
                if (r.cell[0])
                    gui_text_fit(s, tx, y + 1, room, gui_font, r.cell[0], fg);
                if (focus && i == l->cur) {
                    struct gfx_rect f = { tx - 2, y, lw + 4, GUI_ROW_H };
                    gui_draw_focus(s, &f);
                }
                continue;
            }
            ix = x + (cw - side) / 2;           /* a picture (a big icon, or a thumbnail), the name under it */
            if (l->view == GUI_VIEW_THUMBS && r.thumb && r.thumb_w > 0 && r.thumb_h > 0) {
                int pw = r.thumb_w < side ? r.thumb_w : side, ph = r.thumb_h < side ? r.thumb_h : side;
                int px = ix + (side - pw) / 2, py = y + (side - ph) / 2;
                gfx_image(s, px, py, r.thumb, pw, ph, (unsigned)r.thumb_w);
                gfx_frame(s, px - 1, py - 1, pw + 2, ph + 2, GUI_LINE);
            } else if (r.big) {
                gui_draw_icon(s, ix + (side - GUI_BIG_W) / 2, y + (side - GUI_BIG_W) / 2, r.big, GUI_BIG_W);
            } else if (r.icon) {
                gui_draw_icon_ink(s, ix + (side - GUI_ICON_W) / 2, y + (side - GUI_ICON_W) / 2, r.icon,
                                  GUI_ICON_W, on && !r.dim ? GUI_FIELD_TEXT : GUI_DIM);
            }
            if (chosen)
                gfx_frame(s, ix - 2, y - 2, side + 4, side + 4, GUI_CHOSEN);
            lw = tw < cw - 4 ? tw : cw - 4, lx = x + (cw - lw) / 2, ly = y + side + ICON_GAP;
            if (chosen)
                gfx_fill(s, lx - 2, ly - 1, lw + 4, gui_font->height + 2, GUI_CHOSEN);
            if (r.cell[0])
                gui_text_fit(s, lx, ly, cw - 4, gui_font, r.cell[0], fg);
            if (focus && i == l->cur) {
                struct gfx_rect f = { lx - 2, ly - 1, lw + 4, gui_font->height + 2 };
                gui_draw_focus(s, &f);
            }
        }
        if (l->drop_at >= 0 && l->drop_at < n) {       /* a drop on that one */
            int x, y;
            cell_at(l, l->drop_at, &x, &y);
            gfx_frame(s, x, y - 2, cw, ch, GUI_MARK);
        }
        if (l->grid)                            /* (G4: a name being edited, over its icon's name) */
            gui_grid_ops->layout(w);
        if (l->band) {                          /* the rubber band */
            int x0 = l->bx0 < l->bx1 ? l->bx0 : l->bx1, x1 = l->bx0 < l->bx1 ? l->bx1 : l->bx0;
            int y0b = l->by0 < l->by1 ? l->by0 : l->by1, y1 = l->by0 < l->by1 ? l->by1 : l->by0;
            struct gfx_rect b = { x0, y0b, x1 - x0 + 1, y1 - y0b + 1 };
            gui_draw_focus(s, &b);
        }
        gfx_clip(s, &clip);
        gui_sb_draw(s, &l->sb, on);
        return;
    }
    if (l->heads) {
        gfx_fill(s, w->r.x + 1, w->r.y + 1, w->r.w - GUI_SB - 1, head_h(l) - 1, GUI_FACE);
        gfx_fill(s, w->r.x + 1, w->r.y + head_h(l), w->r.w - GUI_SB - 1, 1, GUI_LINE);
        for (p = 0; p < l->cols; p++) {
            int x = col_x(l, p), cw = col_w(l, p);
            struct gfx_rect hc = { x, w->r.y + 1, cw, head_h(l) - 1 };
            c = l->order[p];
            gfx_rect_cut(&hc, &clip);
            gfx_clip(s, &hc);
            if (l->hmoving && p == l->hpress)   /* the head being moved */
                gfx_fill(s, x, w->r.y + 1, cw, head_h(l) - 1, GUI_SHADE);
            gui_text_fit(s, x + 4, w->r.y + 2, cw - 8 - (c == l->sort_col ? 10 : 0), c == l->sort_col ? gui_bold : gui_font,
                         l->heads[c], GUI_TEXT);
            if (c == l->sort_col && cw > 20)    /* which way it is sorted */
                gui_draw_arrow(s, x + cw - 9, w->r.y + 1 + head_h(l) / 2, l->sort_down ? 1 : 0, GUI_TEXT);
            gfx_clip(s, &clip);
            if (p > 0)
                gfx_fill(s, x - 1, w->r.y + 1, 1, head_h(l) - 1, GUI_DIM);
        }
        if (l->hmoving && l->htarget != l->hpress) {    /* where it would go: a bar at that place's edge */
            int bx = l->htarget < l->hpress ? col_x(l, l->htarget) : col_x(l, l->htarget) + col_w(l, l->htarget);
            gfx_fill(s, bx - 2, w->r.y + 1, 3, head_h(l) - 1, GUI_MARK);
        }
    }
    gfx_rect_cut(&in, &clip);
    gfx_clip(s, &in);
    if (OWNED(l) && GUI_OWNER(w)) {             /* (S5: the rows the app's, each its own height: out of line) */
        gui_own_ops->vl_rows(w, s, y0, n, on, focus);
        gfx_clip(s, &clip);
        gui_sb_draw(s, &l->sb, on);
        return;
    }
    for (i = l->top; i < n && i < l->top + shown(l) + 1; i++) {        /* the rows on the screen, asked for now */
        struct gui_vrow r;
        int y = y0 + (i - l->top) * GUI_ROW_H, chosen;
        unsigned fg;
        if (y >= s->clip.y + s->clip.h || y + GUI_ROW_H <= s->clip.y)
            continue;                           /* (not among what is drawn again: not asked for) */
        memset(&r, 0, sizeof r);
        l->m.row(l->m.ctx, i, &r);
        chosen = is_chosen(l, r.id);
        fg = chosen ? GUI_CHOSEN_TEXT : on && !r.dim ? GUI_FIELD_TEXT : GUI_DIM;
        if (chosen)
            gfx_fill(s, w->r.x + 1, y, w->r.w - GUI_SB - 1, GUI_ROW_H, GUI_CHOSEN);
        for (p = 0; p < l->cols; p++) {
            int x = col_x(l, p) + 3, cw = col_w(l, p) - 6;
            struct gfx_rect cc = { col_x(l, p), y, col_w(l, p), GUI_ROW_H };
            c = l->order[p];
            gfx_rect_cut(&cc, &in);
            gfx_clip(s, &cc);
            if (c == 0 && r.icon) {
                gui_draw_icon_ink(s, x, y + (GUI_ROW_H - GUI_ICON_W) / 2, r.icon, GUI_ICON_W, fg);
                x += GUI_ICON_W + 3, cw -= GUI_ICON_W + 3;
            }
            if (r.cell[c])
                gui_text_fit(s, x, y + 1, cw, gui_font, r.cell[c], fg);
        }
        gfx_clip(s, &in);
        if (focus && i == l->cur) {
            struct gfx_rect f = { w->r.x + 1, y, w->r.w - GUI_SB - 1, GUI_ROW_H };
            gui_draw_focus(s, &f);
        }
    }
    if (l->drop_at >= 0 && l->drop_at >= l->top && l->drop_at <= l->top + shown(l)) {     /* where a drop would go */
        int y = y0 + (l->drop_at - l->top) * GUI_ROW_H;
        gfx_fill(s, w->r.x + 1, y > y0 ? y - 1 : y, w->r.w - GUI_SB - 1, 2, GUI_MARK);
    }
    gfx_clip(s, &clip);
    gui_sb_draw(s, &l->sb, on);
    if (l->seen)
        seen_drawn(l, &clip);
}

/* (GUI_TRACE: core.c's gui_trace) "GUI row N X Y W H": the row chosen, its line or its cell in a grid. */
static void trace_row(struct vlist *l, int row)
{
    char t[24];
    int x = l->w.r.x + 1, y = l->w.r.y + 1 + head_h(l) + (row - l->top) * GUI_ROW_H, w = l->w.r.w - GUI_SB - 1;
    int h = GUI_ROW_H;
    if (icons(l)) {
        cell_at(l, row, &x, &y);
        y -= 2, w = cell_w(l), h = cell_h(l);
    } else if (OWNED(l)) {                      /* (S5: each row its own height) */
        y = l->w.r.y + 1 + head_h(l) + gui_own_ops->vl_y(&l->w, row), h = gui_own_ops->vl_h(&l->w, row);
    }
    snprintf(t, sizeof t, "row %d", row);
    gui_trace(l->w.win, t, x, y, w, h);
}

/* The current row: row, chosen alone, or with Shift (multi) the rows from the anchor to it, or with Ctrl its
   choice turned over. */
static void go(struct vlist *l, int row, int extend, int toggle)
{
    int n = count(l), i;
    if (!n)
        return;
    if (row < 0)
        row = 0;
    if (row >= n)
        row = n - 1;
    l->cur = row;
    l->cur_id = id_of(l, row);
    if (toggle && l->multi) {
        choose(l, l->cur_id, !is_chosen(l, l->cur_id));
        l->anchor = row, l->anchor_id = l->cur_id;
    } else if (extend && l->multi && l->anchor >= 0 && l->anchor < n) {
        int a = l->anchor < row ? l->anchor : row, b = l->anchor < row ? row : l->anchor;
        l->nchosen = 0;
        for (i = a; i <= b; i++)                /* (the rows between are asked for their ids: the user's own act) */
            choose(l, id_of(l, i), 1);
    } else {
        l->nchosen = 0;
        choose(l, l->cur_id, 1);
        l->anchor = row, l->anchor_id = l->cur_id;
    }
    see(l, row);
    if (gui_tracing)
        trace_row(l, row);
    owe(l);                                     /* (the rows whose choice or ring changed) */
    gui_send(&l->w, GUI_ON_SELECT);
}

/* A press on row r with the left button, in a list that offers drags: if r is chosen already, nothing changes yet
   (several chosen rows are dragged together; at the release without a drag, r alone is chosen); else r is chosen
   now and may be dragged. 1 if the press was taken so. */
static int drag_press(struct vlist *l, int r, const struct gui_ev *e, int shift, int ctrl)
{
    if (e->button != 1 || !l->w.dnd || shift || ctrl)
        return 0;
    l->dpress = 1, l->dpx = e->x, l->dpy = e->y;
    if (is_chosen(l, id_of(l, r))) {
        l->defer = r;
        l->cur = r, l->cur_id = id_of(l, r);
        gui_damage(&l->w);
        return 1;
    }
    l->defer = -1;
    go(l, r, 0, 0);
    return 1;
}

static int vl_event(struct gui_widget *w, struct gui_ev *e)
{
    struct vlist *l = VL(w);
    int shift = (e->mods & GLOS_MOD_SHIFT) != 0, ctrl = (e->mods & GLOS_MOD_CTRL) != 0, n = count(l), c, r;
    if (l->grid && (r = gui_grid_ops->event(w, e)) >= 0)
        return r;                               /* (G1: a grid's detail view, grid.c's first; -1: the list's. G4: its
                                                   icon views too, for editing names there) */
    place(l, n);
    if (e->type == GUI_EV_KEY || e->type == GUI_EV_PRESS || e->type == GUI_EV_WHEEL)
        l->at_end = 0;                          /* (the user's own act: the last row no longer followed; End again
                                                   below) */
    if (e->type == GUI_EV_DRAG || e->type == GUI_EV_DRAG_LEAVE || e->type == GUI_EV_DROP) {
        int at = -1;                            /* a drag over it: where a drop would go */
        if (e->type == GUI_EV_DRAG) {
            if (icons(l)) {
                at = icon_row(l, e->x, e->y, n);
                at = at < 0 ? n : at;
            } else {
                int y = e->y - (w->r.y + 1 + head_h(l));
                at = OWNED(l) ? gui_own_ops->vl_at(w, y, n, 1)
                     : y < 0 ? l->top : l->top + (y + GUI_ROW_H / 2) / GUI_ROW_H;     /* (the nearer edge) */
                at = at > n ? n : at;
            }
        }
        if (e->type == GUI_EV_DROP)
            e->ch = (unsigned)l->drop_at;
        if (at != l->drop_at) {
            l->drop_at = at;
            gui_damage(w);
        }
        return 1;
    }
    if (l->dpress) {                            /* chosen rows pressed: dragged, or (let go where they were) chosen */
        if (e->type == GUI_EV_MOVE && e->buttons & 1) {
            if (abs(e->x - l->dpx) + abs(e->y - l->dpy) > 5) {
                l->dpress = 0;
                if (gui_drag_start(w))
                    l->defer = -1;
            }
            return 1;
        }
        if (e->type == GUI_EV_RELEASE) {
            l->dpress = 0;
            if (l->defer >= 0)
                go(l, l->defer, 0, 0);
            l->defer = -1;
            return 1;
        }
    }
    if (l->hpress >= 0) {                       /* a column's head held: moved sideways, the column goes with it;
                                                   let go where it was, the app is asked to sort by it */
        if (e->type == GUI_EV_MOVE) {
            if (!l->hmoving && (e->x - l->hpress_x > 5 || l->hpress_x - e->x > 5))
                l->hmoving = 1;
            if (l->hmoving) {
                l->htarget = place_at(l, e->x);
                gui_damage(w);
            }
            return 1;
        }
        if (e->type == GUI_EV_RELEASE) {
            int from = l->hpress, to = place_at(l, e->x), i, moved = l->order[from];
            l->hpress = -1;
            if (l->hmoving) {
                l->hmoving = 0;
                if (to != from) {
                    for (i = from; i < to; i++)
                        l->order[i] = l->order[i + 1];
                    for (i = from; i > to; i--)
                        l->order[i] = l->order[i - 1];
                    l->order[to] = moved;
                }
                gui_damage(w);
                return 1;
            }
            l->sort_down = moved == l->sort_col ? !l->sort_down : 0;
            l->sort_col = moved;
            gui_damage(w);
            if (l->sort_hook)                   /* (gui_list's rows: it sorts them itself) */
                l->sort_hook(w, l->sort_col, l->sort_down);
            else
                gui_send(w, GUI_ON_SORT);       /* (the app sorts, and says the list changed) */
            return 1;
        }
    }
    if (l->drag_col >= 0) {                     /* a column's edge held */
        if (e->type == GUI_EV_MOVE) {
            int nw = e->x - col_x(l, l->drag_col);
            l->widths[l->order[l->drag_col]] = nw < 16 ? 16 : nw;
            gui_damage(w);
            return 1;
        }
        if (e->type == GUI_EV_RELEASE) {
            l->drag_col = -1;
            return 1;
        }
    }
    if (l->band) {                              /* the rubber band held: the icons it touches are the ones chosen */
        if (e->type == GUI_EV_MOVE || e->type == GUI_EV_RELEASE) {
            int x0, x1, y0, y1, i, cx, cy, was = l->nchosen;
            l->bx1 = e->x, l->by1 = e->y;
            x0 = l->bx0 < l->bx1 ? l->bx0 : l->bx1, x1 = l->bx0 < l->bx1 ? l->bx1 : l->bx0;
            y0 = l->by0 < l->by1 ? l->by0 : l->by1, y1 = l->by0 < l->by1 ? l->by1 : l->by0;
            l->nchosen = 0;
            for (i = l->top * per_line(l); i < n && i < (l->top + shown(l) + 1) * per_line(l); i++) {
                cell_at(l, i, &cx, &cy);
                if (cx + cell_w(l) > x0 && cx <= x1 && cy + cell_h(l) > y0 && cy <= y1)
                    choose(l, id_of(l, i), 1);
            }
            if (e->type == GUI_EV_RELEASE)
                l->band = 0;
            gui_damage(w);
            if (l->nchosen != was || e->type == GUI_EV_RELEASE)
                gui_send(w, GUI_ON_SELECT);
            return 1;
        }
    }
    if (e->type != GUI_EV_KEY && gui_sb_event(w, &l->sb, e, 1)) {
        l->top = l->sb.pos;
        return 1;
    }
    switch (e->type) {
    case GUI_EV_PRESS:
        if (icons(l)) {
            r = icon_row(l, e->x, e->y, n);
            if (r < 0) {                        /* a press on nothing: nothing chosen; held and moved, a rubber band */
                if (e->x >= w->r.x + w->r.w - GUI_SB)
                    return 1;
                if (!ctrl && !shift && l->nchosen) {
                    l->nchosen = 0;
                    gui_send(w, GUI_ON_SELECT);
                }
                if (l->multi && e->button == 1)
                    l->band = 1, l->bx0 = l->bx1 = e->x, l->by0 = l->by1 = e->y;
                gui_damage(w);
                return 1;
            }
            if (e->clicks == 2 && r == l->cur) {
                gui_send(w, GUI_ON_ACTIVATE);
                return 1;
            }
            if (e->button == 2 && is_chosen(l, id_of(l, r)))
                return 1;
            if (drag_press(l, r, e, shift, ctrl))
                return 1;
            go(l, r, shift, ctrl);
            return 1;
        }
        if (l->heads && e->y < w->r.y + head_h(l)) {
            if (e->button != 1)
                return 1;
            for (c = 0; c < l->cols - 1; c++)   /* near a column's right edge: it is dragged */
                if (e->x >= col_x(l, c) + col_w(l, c) - 3 && e->x <= col_x(l, c) + col_w(l, c) + 2) {
                    l->drag_col = c;
                    return 1;
                }
            l->hpress = place_at(l, e->x), l->hpress_x = e->x, l->hmoving = 0;   /* (sorted at the release, or
                                                   moved if it is dragged first) */
            l->htarget = l->hpress;
            return 1;
        }
        r = e->y < w->r.y + 1 + head_h(l) || e->x >= w->r.x + w->r.w - GUI_SB ? -1
            : OWNED(l) ? gui_own_ops->vl_at(w, e->y - w->r.y - 1 - head_h(l), n, 0)   /* (S5: each row its height) */
            : (e->y - w->r.y - 1 - head_h(l)) / GUI_ROW_H + l->top;
        if (r < 0 || r >= n) {
            if (!ctrl && !shift && l->multi && l->nchosen) {    /* (a press on nothing: nothing chosen) */
                l->nchosen = 0;
                gui_damage(w);
                gui_send(w, GUI_ON_SELECT);
            }
            return 1;
        }
        if (e->clicks == 2 && r == l->cur) {
            gui_send(w, GUI_ON_ACTIVATE);
            return 1;
        }
        if (e->button == 2 && is_chosen(l, id_of(l, r)))        /* (a right press keeps what is chosen: a menu for it) */
            return 1;
        if (drag_press(l, r, e, shift, ctrl))
            return 1;
        go(l, r, shift, ctrl);
        return 1;
    case GUI_EV_FOCUS:
    case GUI_EV_BLUR:
        gui_damage(w);
        return 1;
    case GUI_EV_KEY:
        break;
    default:
        return 0;
    }
    if (e->mods & GLOS_MOD_ALT)
        return 0;
    if (ctrl || e->ch <= 0x20 || e->ch >= 0x100)
        l->typed[0] = 0;                        /* (another key: the next letters are a new name) */
    if (ctrl && l->multi && (e->key == GUI_K_UP || e->key == GUI_K_DOWN) && n) {
        int to = l->cur + (e->key == GUI_K_UP ? -1 : 1);       /* Ctrl and an arrow: the current row moves, what
                                                                   is chosen stays (Ctrl+Space then chooses it too) */
        l->cur = to < 0 ? 0 : to >= n ? n - 1 : to;
        l->cur_id = id_of(l, l->cur);
        see(l, l->cur);
        gui_damage(w);
        return 1;
    }
    if (ctrl && l->multi && e->ch == 1 && n) {
        int i;                                  /* Ctrl+A: every row chosen; the current row stays where it is */
        l->nchosen = 0;
        for (i = 0; i < n; i++)
            choose(l, id_of(l, i), 1);
        gui_damage(w);
        gui_send(w, GUI_ON_SELECT);
        return 1;
    }
    switch (e->key) {
    case GUI_K_UP: go(l, l->cur - per_line(l), shift, 0); return 1;
    case GUI_K_DOWN: go(l, l->cur < 0 ? 0 : l->cur + per_line(l), shift, 0); return 1;
    case GUI_K_LEFT: if (!icons(l)) return 0; go(l, l->cur - 1, shift, 0); return 1;
    case GUI_K_RIGHT: if (!icons(l)) return 0; go(l, l->cur < 0 ? 0 : l->cur + 1, shift, 0); return 1;
    case GUI_K_PGUP: go(l, l->cur - per_line(l) * page_lines(l), shift, 0); return 1;
    case GUI_K_PGDN: go(l, l->cur + per_line(l) * page_lines(l), shift, 0); return 1;
    case GUI_K_HOME: go(l, 0, shift, 0); return 1;
    case GUI_K_END: go(l, n - 1, shift, 0); l->at_end = !shift && n > 0; return 1;    /* (Ctrl+End too) */
    case GUI_K_ENTER:
    case GUI_K_KPENTER:
        if (l->cur >= 0) {
            gui_send(w, GUI_ON_ACTIVATE);
            return 1;
        }
        return 0;
    case GUI_K_SPACE:
        if (ctrl && l->multi && l->cur >= 0) {
            go(l, l->cur, 0, 1);
            return 1;
        }
        break;
    }
    if (!ctrl && e->ch > 0x20 && e->ch < 0x100 && l->m.match && n) {   /* typed: the row whose name begins so (the
                                                                           model's search); the same letter again,
                                                                           the next such row */
        size_t k = strlen(l->typed), i;
        int from, r2, same = 1;
        char one[2];
        if (e->time - l->typed_at > 1000)
            k = 0;
        l->typed_at = e->time;
        if (k < sizeof l->typed - 1) {
            l->typed[k] = (char)e->ch;
            l->typed[k + 1] = 0;
        }
        for (i = 0; l->typed[i]; i++)
            same &= l->typed[i] == l->typed[0];
        one[0] = l->typed[0], one[1] = 0;       /* (one letter, again and again: each time the next row that
                                                   begins with it; other letters after it: the whole of them) */
        from = l->cur < 0 ? 0 : same ? l->cur + 1 : l->cur;
        r2 = l->m.match(l->m.ctx, same ? one : l->typed, from >= n ? 0 : from);
        if (r2 >= 0 && r2 < n)
            go(l, r2, 0, 0);
        return 1;
    }
    return 0;
}

static void vl_destroy(struct gui_widget *w)
{
    struct vlist *l = VL(w);
    int i;
    free(l->seen);
    if (l->grid)
        gui_grid_ops->free(w);
    for (i = 0; l->heads && i < l->cols; i++)
        free(l->heads[i]);
    free(l->heads);
    free(l->chosen);
    if (l->drop_hook)
        l->drop_hook(l->m.ctx);
}

/* (list.c: gui_list on the virtual list) its hooks; whether a row is chosen; the head's sort shown */
void gui_vlist_hooks(struct gui_widget *w, void (*sort)(struct gui_widget *w, int col, int down), void (*drop)(void *ctx))
{
    VL(w)->sort_hook = sort, VL(w)->drop_hook = drop;
}

void *gui_vlist_ctx(struct gui_widget *w) { return VL(w)->m.ctx; }

void gui_vlist_set_ctx(struct gui_widget *w, void *ctx)        /* (undo.c's: the history list shown another history) */
{
    VL(w)->m.ctx = ctx;
    gui_vlist_changed(w);
}

int gui_vlist_is_chosen(struct gui_widget *w, unsigned long id)
{
    struct vlist *l = VL(w);
    int i;
    for (i = 0; i < l->nchosen; i++)
        if (l->chosen[i] == id)
            return 1;
    return 0;
}

void gui_vlist_sort_show(struct gui_widget *w, int col, int down)
{
    if (VL(w)->sort_col == col && VL(w)->sort_down == down)
        return;                                 /* (gui_list's every sort: its header as it was) */
    VL(w)->sort_col = col, VL(w)->sort_down = down;
    gui_damage(w);
}

static const struct gui_class vlist_class = { "vlist", GUI_C_FOCUS, vl_draw, vl_event, vl_measure, NULL, vl_destroy };

struct gui_widget *gui_vlist(struct gui_widget *parent, int columns, const char *const *heads, const int *widths,
                             const struct gui_model *model)
{
    struct vlist *l = (struct vlist *)gui_new(parent, &vlist_class, sizeof *l);
    int i;
    l->cols = columns < 1 ? 1 : columns > GUI_VCOLS ? GUI_VCOLS : columns;
    l->m = *model;
    if (heads) {
        l->heads = calloc((size_t)l->cols, sizeof *l->heads);
        for (i = 0; l->heads && i < l->cols; i++)
            l->heads[i] = strdup(GUI_T(heads[i]));    /* (a table's: GUI_N in the app) */
    }
    for (i = 0; i < l->cols; i++)
        l->widths[i] = widths ? widths[i] : 100, l->order[i] = i;
    l->cur = l->anchor = -1;
    l->sort_col = l->drag_col = l->hpress = -1;
    l->drop_at = l->defer = -1;
    return &l->w;
}

void gui_vlist_columns(struct gui_widget *w, int *order, int *widths)
{
    struct vlist *l = VL(w);
    int i;
    if (l->grid) {                              /* (G1: a grid's, any number) */
        gui_grid_ops->columns(w, order, widths, 0);
        return;
    }
    for (i = 0; i < l->cols; i++) {
        if (order)
            order[i] = l->order[i];
        if (widths)
            widths[i] = l->widths[i];
    }
}

void gui_vlist_set_columns(struct gui_widget *w, const int *order, const int *widths)
{
    struct vlist *l = VL(w);
    int i, seen = 0;
    if (l->grid) {
        gui_grid_ops->columns(w, (int *)order, (int *)widths, 1);
        return;
    }
    for (i = 0; order && i < l->cols; i++)      /* (an order is used only if it names each column once) */
        if (order[i] >= 0 && order[i] < l->cols)
            seen |= 1 << order[i];
    if (order && seen == (1 << l->cols) - 1)
        for (i = 0; i < l->cols; i++)
            l->order[i] = order[i];
    for (i = 0; widths && i < l->cols; i++)
        l->widths[i] = widths[i] < 16 ? 16 : widths[i];
    gui_damage(w);
}

/* Rows came, went or changed places: the current row is where its id is now. The model's find says where;
   without one it is looked for a screen either side of where it was, and is no row's if it isn't there. */
void gui_vlist_changed(struct gui_widget *w)
{
    struct vlist *l = VL(w);
    int n = count(l), i, at = -1;
    if (l->cur >= 0) {
        if (l->m.find) {
            at = l->m.find(l->m.ctx, l->cur_id);
        } else {
            int a = l->cur - shown(l), b = l->cur + shown(l);
            for (i = a < 0 ? 0 : a; i <= b && i < n && at < 0; i++)
                if (id_of(l, i) == l->cur_id)
                    at = i;
        }
        l->cur = at >= 0 && at < n ? at : -1;
        if (l->cur >= 0 && l->m.find)
            see(l, l->cur);
    }
    l->anchor = l->cur;
    if (l->grid)
        gui_grid_ops->changed(w);               /* (G1: its edit follows its row) */
    place(l, n);
    owe(l);                                     /* (the cells that show something else now) */
}

int gui_vlist_get(struct gui_widget *w) { return VL(w)->cur; }
unsigned long gui_vlist_id(struct gui_widget *w) { return VL(w)->cur >= 0 ? VL(w)->cur_id : 0; }

void gui_vlist_set(struct gui_widget *w, int row)
{
    struct vlist *l = VL(w);
    int n = count(l);
    l->at_end = 0;
    if (row < 0 || row >= n) {
        l->cur = l->anchor = -1;
        l->nchosen = 0;
    } else {
        l->cur = l->anchor = row;
        l->cur_id = l->anchor_id = id_of(l, row);
        l->nchosen = 0;
        choose(l, l->cur_id, 1);
        see(l, row);
    }
    owe(l);                                     /* (the rows whose choice or ring changed) */
}

/* (2026-12-15) Rows came at the end of a list still being filled (Files' folder, a piece at a time): if End or
   Ctrl+End made the last row the current one and no key, press or wheel's turn has come to the list since, the
   last row is the current one again, chosen alone and shown (GUI_ON_SELECT if it moved). 1 if it is followed so.
   End means the last row, and the user can't tell that more are still coming. */
int gui_vlist_follow_end(struct gui_widget *w)
{
    struct vlist *l = VL(w);
    int n = count(l);
    if (!l->at_end || n <= 0)
        return 0;
    if (l->cur != n - 1)
        go(l, n - 1, 0, 0);
    return 1;
}

void gui_vlist_multi(struct gui_widget *w, int on) { VL(w)->multi = on != 0; }

void gui_vlist_view(struct gui_widget *w, int view)
{
    struct vlist *l = VL(w);
    int cur = l->cur;
    if (l->grid)
        gui_grid_ops->view(w);                  /* (G4: an edit committed before its place goes) */
    l->view = view == GUI_VIEW_ICONS || view == GUI_VIEW_SMALL || view == GUI_VIEW_THUMBS ? view : GUI_VIEW_DETAIL;
    l->band = 0;
    l->top = 0;
    l->foot = 0;                                /* (a grid's bar across: its detail view's, fitted again there) */
    if (l->grid && !icons(l))
        gui_grid_ops->layout(w);
    if (cur >= 0)
        see(l, cur);                            /* (the current row stays on the screen) */
    gui_damage(w);
}

int gui_vlist_shown(struct gui_widget *w, int *first)   /* the rows on the screen now (a line more than fits) */
{
    struct vlist *l = VL(w);
    int n = count(l), per = per_line(l), a, b;
    place(l, n);
    a = l->top * per, b = (l->top + shown(l) + 1) * per;
    if (b > n)
        b = n;
    if (first)
        *first = a < b ? a : 0;
    return a < b ? b - a : 0;
}

int gui_vlist_chosen(struct gui_widget *w, unsigned long *ids, int room)
{
    struct vlist *l = VL(w);
    int i;
    for (i = 0; ids && i < l->nchosen && i < room; i++)
        ids[i] = l->chosen[i];
    return l->nchosen;
}

void gui_vlist_sort(struct gui_widget *w, int *col, int *down)
{
    *col = VL(w)->sort_col;
    *down = VL(w)->sort_down;
}

/* ---- (parity plan G1) the grid's (grid.c): a virtual list whose detail view is a grid */

const struct gui_grid_ops *gui_grid_ops;

static void grid_layout(struct gui_widget *w) { gui_grid_ops->layout(w); }

static const struct gui_class grid_class = { "grid", GUI_C_FOCUS, vl_draw, vl_event, vl_measure, grid_layout,
                                             vl_destroy };

/* A grid's detail view: its frame and the vertical bar the list's, the rest grid.c's. (Out of line, so that a plain
   list's vl_draw is as it was but for the one test.) */
static GUI_APART void grid_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct vlist *l = VL(w);
    struct gfx_rect frame = { w->r.x, w->r.y, w->r.w - GUI_SB + 1, w->r.h }, clip = s->clip;
    int on = !(w->flags & GUI_DISABLED);
    place(l, count(l));
    gui_field_edge(w, s, &frame, on, 0);
    gui_grid_ops->draw(w, s);
    gfx_clip(s, &clip);
    gui_sb_draw(s, &l->sb, on);
    if (l->seen)
        seen_drawn(l, &clip);
}

int gui_vl_make_grid(struct gui_widget *w, struct gui_grid *g)
{
    struct vlist *l = VL(w);
    if (w->cls != &vlist_class || l->grid)
        return -1;
    if (!l->heads && !(l->heads = calloc((size_t)l->cols, sizeof *l->heads)))     /* (its header: the grid's heads) */
        abort();
    l->grid = g;
    w->cls = &grid_class;                       /* (its layout places the cell's editor) */
    gui_damage(w);
    if (w->win)
        gui_relayout(w->win);
    return 0;
}

struct gui_grid *gui_vl_grid(struct gui_widget *w) { return VL(w)->grid; }

void gui_vl_foot(struct gui_widget *w, int foot)
{
    struct vlist *l = VL(w);
    if (l->foot != foot) {
        l->foot = foot;
        place(l, count(l));
    }
}

void gui_vl_go(struct gui_widget *w, int row, int extend) { go(VL(w), row, extend, 0); }

/* (G4) For grid.c: an icon view shown; a drag's drop place; a row's name in an icon view, where an editor goes over it
   (wider than a big icon's cell, as a name typed may be: centred on it, inside the list); the row at a point there. */
int gui_vl_icons(struct gui_widget *w) { return icons(VL(w)); }

int gui_vl_drop_at(struct gui_widget *w) { return VL(w)->drop_at; }

int gui_vl_label(struct gui_widget *w, int row, struct gfx_rect *r)
{
    struct vlist *l = VL(w);
    int x, y, line = row / per_line(l), lo = w->r.x + 1, hi = w->r.x + w->r.w - GUI_SB - 1;
    if (!icons(l) || row < 0 || row >= count(l) || line < l->top || line >= l->top + shown(l))
        return 0;
    cell_at(l, row, &x, &y);
    if (l->view == GUI_VIEW_SMALL) {            /* (the name beside its icon) */
        r->x = x + 2 + GUI_ICON_W - 1, r->y = y, r->w = cell_w(l) - GUI_ICON_W - 1, r->h = GUI_ROW_H;
    } else {                                    /* (the name under its picture) */
        r->w = cell_w(l) + 40, r->h = GUI_ROW_H;
        r->x = x + (cell_w(l) - r->w) / 2, r->y = y + pic(l) + ICON_GAP - 1;   /* (over the name's ground) */
    }
    if (r->w > hi - lo)
        r->w = hi - lo;
    if (r->x + r->w > hi)
        r->x = hi - r->w;
    if (r->x < lo)
        r->x = lo;
    return r->y + r->h <= w->r.y + w->r.h - 1;
}

int gui_vl_row_at(struct gui_widget *w, int x, int y)
{
    return icons(VL(w)) ? icon_row(VL(w), x, y, count(VL(w))) : -1;
}

int gui_vl_col(struct gui_widget *w, int p, int *x)    /* (S5, owner.c's) */
{
    *x = col_x(VL(w), p);
    return col_w(VL(w), p);
}

/* ---- (2026-12-20) Finer damage: what its cells show
 *
 * A change to the rows (gui_vlist_changed: the app's model changed; a row chosen, gui_vlist_set or a key) damaged the
 * whole list, though one figure in one row was all that changed: the Task Manager's lists, filled again each second
 * (gui_list_clear and gui_list_add), drew all of their rows each second. Now such a change is owed a comparison
 * (owe), made before the window is next drawn, after its layout (core.c's gui_owe): each cell on the screen
 * (its line, its place across) has a look, a hash of what draws it (its text, its icon; its row's choice, dimming and
 * ring), and the look each cell had when it was last drawn into its window is kept (seen_drawn, after each drawing of
 * the list: a cell drawn whole there takes its look, one drawn in part is "not known"). The cells whose look differs are
 * damaged, adjacent ones as one rectangle, a row whole if all of it changed; the bar if its range moved. What the
 * whole is drawn in (the list's place, its columns' places, its top row, its rows on the screen, a grid's scrolling
 * across: its key) changed since: all of it, as before; so too the views that can't be compared (an icon view, rows
 * the app draws, a grid's edit under way), and when no more can be owed. */

#define SEEN_PLACES 64                  /* a grid's columns at most for its cells to be compared */
#define SEEN_RECTS 8                    /* the damage's rectangles at most (adjacent cells joined), else the whole */

static int comparable(struct vlist *l)
{
    return l->view == GUI_VIEW_DETAIL && !l->owned && !GUI_OWNER(&l->w);
}

static int places_of(struct vlist *l)
{
    return l->grid ? gui_grid_ops->line(&l->w, -1, 0, NULL, NULL, NULL, 0) : l->cols;
}

/* The look of the whole the cells are drawn in (after place, and a grid's fit: its key does it): 0, none to compare. */
static unsigned seen_key(struct vlist *l)
{
    unsigned h = GUI_LOOK0;
    int p;
    if (!comparable(l))
        return 0;
    h = gui_look(h, (unsigned)l->w.r.x), h = gui_look(h, (unsigned)l->w.r.y);
    h = gui_look(h, (unsigned)l->w.r.w), h = gui_look(h, (unsigned)l->w.r.h);
    h = gui_look(h, (unsigned)l->top), h = gui_look(h, (unsigned)shown(l)), h = gui_look(h, (unsigned)l->foot);
    h = gui_look(h, (unsigned)head_h(l)), h = gui_look(h, (unsigned)l->drop_at);
    h = gui_look(h, !(l->w.flags & GUI_DISABLED));
    h = gui_look(h, (unsigned)(size_t)gui_font), h = gui_look(h, (unsigned)GUI_ROW_H);     /* (a style's font is the
                                                   one its drawing has, not the comparison's: then all of it) */
    if (l->grid)
        return gui_grid_ops->key(&l->w, h);
    h = gui_look(h, (unsigned)l->cols);
    for (p = 0; p < l->cols; p++) {
        h = gui_look(h, (unsigned)l->order[p]);
        h = gui_look(h, (unsigned)col_w(l, p));
        h = gui_look(h, (unsigned)col_x(l, p));
    }
    return h;
}

/* Line `line` on the screen (row top + line, or none past the last): each place's look and rectangle (empty where
   nothing of it shows), and the row's rectangle. */
static int vl_line(struct vlist *l, int n, int line, unsigned *look, struct gfx_rect *r, struct gfx_rect *rr)
{
    int i = l->top + line, p, y0 = l->w.r.y + 1 + head_h(l), y = y0 + line * GUI_ROW_H;
    struct gfx_rect in = { l->w.r.x + 1, y0, l->w.r.w - GUI_SB - 1, l->w.r.h - 2 - head_h(l) };
    struct gui_vrow v;
    unsigned row = GUI_LOOK0;
    if (l->grid)
        return gui_grid_ops->line(&l->w, i, line, look, r, rr, SEEN_PLACES);
    rr->x = l->w.r.x + 1, rr->y = y, rr->w = l->w.r.w - GUI_SB - 1, rr->h = GUI_ROW_H;
    gfx_rect_cut(rr, &in);
    memset(&v, 0, sizeof v);
    if (i < n) {
        l->m.row(l->m.ctx, i, &v);
        row = gui_look(row, 1u + (unsigned)is_chosen(l, v.id));
        row = gui_look(row, (unsigned)v.dim);
        row = gui_look(row, gui_is_focus(&l->w) && i == l->cur);
    }
    for (p = 0; p < l->cols; p++) {
        int c = l->order[p];
        r[p].x = col_x(l, p), r[p].y = y, r[p].w = col_w(l, p), r[p].h = GUI_ROW_H;
        gfx_rect_cut(&r[p], &in);
        look[p] = i < n ? gui_look_s(c == 0 ? gui_look_icon(row, v.icon) : row, v.cell[c]) : row;
    }
    return l->cols;
}

static unsigned bar_look(struct vlist *l)
{
    unsigned h = gui_look(GUI_LOOK0, (unsigned)l->sb.total);
    h = gui_look(h, (unsigned)l->sb.page), h = gui_look(h, (unsigned)l->sb.pos);
    h = gui_look(h, (unsigned)l->sb.r.x), h = gui_look(h, (unsigned)l->sb.r.y);
    h = gui_look(h, (unsigned)l->sb.r.w), h = gui_look(h, (unsigned)l->sb.r.h);
    return gui_look(h, !(l->w.flags & GUI_DISABLED));
}

static int inside(const struct gfx_rect *r, const struct gfx_rect *c)
{
    return r->x >= c->x && r->y >= c->y && r->x + r->w <= c->x + c->w && r->y + r->h <= c->y + c->h;
}

static int meets(const struct gfx_rect *r, const struct gfx_rect *c)
{
    return r->x < c->x + c->w && c->x < r->x + r->w && r->y < c->y + c->h && c->y < r->y + r->h;
}

/* The table its size (all "not known" if it changed): 0, or -1 (none: no memory). */
static int seen_size(struct vlist *l, int lines, int places)
{
    if (l->seen && l->seen_lines == lines && l->seen_places == places)
        return 0;
    free(l->seen);
    l->seen = calloc((size_t)lines * (size_t)places, sizeof *l->seen);
    l->seen_lines = l->seen ? lines : 0, l->seen_places = l->seen ? places : 0;
    l->seen_key = l->seen_bar = 0;
    return l->seen ? 0 : -1;
}

/* (after a drawing of the list into its window) What each cell drawn shows now: a cell drawn whole takes its look,
   one drawn in part is not known. clip: what of the list was drawn. */
static void seen_drawn(struct vlist *l, const struct gfx_rect *clip)
{
    unsigned key, look[SEEN_PLACES];
    struct gfx_rect r[SEEN_PLACES], rr;
    int lines, places, line, p, n, y0;
    if (gui_painting != l->w.win || !l->w.win)
        return;
    key = seen_key(l);
    lines = shown(l) + 1, places = places_of(l);
    if (!key || places > SEEN_PLACES || seen_size(l, lines, places) != 0) {
        l->seen_key = 0;
        return;
    }
    if (key != l->seen_key) {                   /* (drawn in another place, other columns ...: nothing known) */
        memset(l->seen, 0, (size_t)lines * (size_t)places * sizeof *l->seen);
        l->seen_bar = 0;
        l->seen_key = key;
    }
    n = count(l), y0 = l->w.r.y + 1 + head_h(l);
    for (line = 0; line < lines; line++) {
        int y = y0 + line * GUI_ROW_H;
        unsigned *s = l->seen + (size_t)line * (size_t)places;
        if (y >= clip->y + clip->h || y + GUI_ROW_H <= clip->y)
            continue;                           /* (not drawn: its row not asked for) */
        vl_line(l, n, line, look, r, &rr);
        for (p = 0; p < places; p++)
            if (r[p].w > 0 && r[p].h > 0)
                s[p] = inside(&r[p], clip) ? look[p] : meets(&r[p], clip) ? 0 : s[p];
    }
    if (inside(&l->sb.r, clip))
        l->seen_bar = bar_look(l);
    else if (meets(&l->sb.r, clip))
        l->seen_bar = 0;
}

/* A rectangle to damage: joined to one above it of the same width; 0, or -1 with no room left. */
static int seen_add(struct gfx_rect *d, int *nd, const struct gfx_rect *r)
{
    int k;
    for (k = 0; k < *nd; k++)
        if (d[k].x == r->x && d[k].w == r->w && d[k].y + d[k].h == r->y) {
            d[k].h += r->h;
            return 0;
        }
    if (*nd == SEEN_RECTS)
        return -1;
    d[(*nd)++] = *r;
    return 0;
}

/* The owed comparison (before the list's window is drawn): what changed damaged. */
static void settle(struct vlist *l)
{
    unsigned key, look[SEEN_PLACES];
    struct gfx_rect r[SEEN_PLACES], rr, d[SEEN_RECTS];
    int n = count(l), lines, places, line, p, nd = 0, full = 0;
    if (!l->w.win || !gui_visible_in(&l->w))
        return;                                 /* (not shown: what shows it again draws it whole) */
    place(l, n);
    key = seen_key(l);
    lines = shown(l) + 1, places = places_of(l);
    if (!key || places > SEEN_PLACES || key != l->seen_key || !l->seen || l->seen_lines != lines
        || l->seen_places != places) {
        if (key && places <= SEEN_PLACES)       /* (its drawing whole fills the table) */
            seen_size(l, lines, places);
        gui_damage(&l->w);
        return;
    }
    for (line = 0; line < lines && !full; line++) {
        unsigned *s = l->seen + (size_t)line * (size_t)places;
        int differ = 0, same = 0;
        vl_line(l, n, line, look, r, &rr);
        for (p = 0; p < places; p++) {
            if (r[p].w <= 0 || r[p].h <= 0)
                continue;
            if (s[p] != look[p])
                differ++;
            else
                same++;
        }
        if (!differ)
            continue;
        if (!same) {                            /* (all of the row: its own rectangle, whatever its cells leave) */
            full = seen_add(d, &nd, &rr) != 0;
            continue;
        }
        for (p = 0; p < places && !full; p++) {         /* (each run of adjacent cells that changed, as one) */
            struct gfx_rect run;
            if (r[p].w <= 0 || r[p].h <= 0 || s[p] == look[p])
                continue;
            run = r[p];
            while (p + 1 < places && r[p + 1].w > 0 && r[p + 1].h > 0 && s[p + 1] != look[p + 1]
                   && r[p + 1].x == run.x + run.w && r[p + 1].y == run.y && r[p + 1].h == run.h)
                run.w += r[++p].w;
            full = seen_add(d, &nd, &run) != 0;
        }
    }
    if (!full && l->sb.r.w > 0 && bar_look(l) != l->seen_bar)
        full = seen_add(d, &nd, &l->sb.r) != 0;
    if (full) {
        gui_damage(&l->w);
        return;
    }
    for (p = 0; p < nd; p++)
        gui_damage_rect(l->w.win, &d[p]);
}

static void settle_w(struct gui_widget *w) { settle(VL(w)); }

/* The rows changed: a comparison owed before its window is next drawn (core.c's gui_owe), or (it can't be compared, no
   room) all of it damaged now. */
static void owe(struct vlist *l)
{
    if (!comparable(l) || !l->w.win || gui_owe(&l->w, settle_w) != 0)
        gui_damage(&l->w);
}

void gui_vl_owe(struct gui_widget *w) { owe(VL(w)); }
