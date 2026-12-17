/* Owner-drawn items (docs/v1/toolkit-parity-plan.md 6, step S5; WinForms' DrawMode, DrawItem and MeasureItem):
 * gui_owner_draw puts an app's hooks in a widget's extension record, gui_menu_owner_draw in a menu, and both set
 * gui_own_ops, through which the classes with items (vlist.c's lists, grid.c's cells, field.c's combo box, menu.c's
 * menus and choice, basic.c's tabs) come here for each item of a widget or a menu with hooks: so a program that draws
 * no item of its own links none of this file (as a program with no grid links none of grid.c).
 *
 * One order for every class (paint): without GUI_OWN_ALL the item's ground (the class's), the hook, the class's content
 * if the hook drew nothing, the focus's dots (the class's); with it the hook alone, or the class's whole drawing if the
 * hook drew nothing. A class's own drawing of an item's parts is the call record's dflt, which gui_item_default reaches
 * for a hook that adds to it. Sizes (size) are the app's measure's, bounded. */
#include "vlistint.h"
#include "menuint.h"

#define SIZE_MAX_PX 4096                /* (an item's measured height or width at most) */

/* An item told to a hook: the app's part first, then the class's own drawing of its parts (GUI_DRAW_: in it->r, with
   it->fg and it->font) and what that needs (a, b, p: a menu's text column, a grid's kind ...). */
struct gui_item_call {
    struct gui_item it;
    void (*dflt)(struct gui_item *it, unsigned parts);
    const void *p;
    int a, b;
};

/* c's item (s, r, what it is, its state, colours and font filled; its dflt set) drawn in order, clipped to it->r
   within s's clip, which is as it was after. */
static void paint(const struct gui_owner *o, struct gui_item_call *c)
{
    struct gfx_surface *s = c->it.s;
    struct gfx_rect was = s->clip, in = c->it.r;
    struct gui_item told;
    int all, drew = 0;
    if (!o || in.w <= 0 || in.h <= 0 || !gfx_rect_cut(&in, &was))
        return;                                 /* (no hooks any more, or not among what is drawn again) */
    all = (o->flags & GUI_OWN_ALL) != 0;
    c->it.ctx = o->ctx;
    c->it.width = c->it.r.w, c->it.height = c->it.r.h;
    gfx_clip(s, &in);
    if (!all) {
        c->dflt(&c->it, GUI_DRAW_GROUND);
        gfx_clip(s, &in);
    }
    if (o->draw) {
        told = c->it;                           /* (what the hook changes of it isn't the class's to draw by) */
        drew = o->draw(&c->it) != 0;
        c->it = told;
        gfx_clip(s, &in);
    }
    if (!drew) {
        c->dflt(&c->it, all ? GUI_DRAW_GROUND | GUI_DRAW_CONTENT | GUI_DRAW_FOCUS : GUI_DRAW_CONTENT);
        gfx_clip(s, &in);
    }
    if (!all)
        c->dflt(&c->it, GUI_DRAW_FOCUS);
    gfx_clip(s, &was);
}

/* it (what it is filled, it->width and it->height the toolkit's) measured by o's measure, if it has one: its size kept
   within 1 to 4096 pixels. 1 if a measure was told. */
static int size(const struct gui_owner *o, struct gui_item *it)
{
    if (!o || !o->measure)
        return 0;
    it->ctx = o->ctx;
    it->s = NULL;
    o->measure(it);
    if (it->height < 1)
        it->height = 1;
    if (it->height > SIZE_MAX_PX)
        it->height = SIZE_MAX_PX;
    if (it->width < 1)
        it->width = 1;
    if (it->width > SIZE_MAX_PX)
        it->width = SIZE_MAX_PX;
    return 1;
}

/* ---- a list's rows (vlist.c's, gui_list's): each row its own height, asked of its measure for the rows on the screen
   alone (or once for every row), scrolling by rows as ever. vlist.c tests its `owned` where its rows are placed and
   drawn and comes here through gui_own_ops. */

#define VL(w) ((struct vlist *)(w))

static void own_item(struct vlist *l, int i, const struct gui_vrow *r, struct gui_item_call *c)
{
    memset(c, 0, sizeof *c);
    c->it.w = &l->w;
    c->it.part = GUI_PART_ROW;
    c->it.index = i;
    c->it.id = r ? r->id : 0;
    c->it.text = r ? r->cell[0] : NULL;
    c->it.icon = r ? r->icon : NULL;
    c->it.row = r;
    c->it.font = gui_font;
}

static int own_h(struct vlist *l, int i)        /* row i's height (i a row there is) */
{
    const struct gui_owner *o = GUI_OWNER(&l->w);
    struct gui_vrow r;
    struct gui_item_call c;
    if (!o || !o->measure)
        return GUI_ROW_H;
    if (!(o->flags & GUI_OWN_VARIABLE))
        return l->rowh > 0 ? l->rowh : GUI_ROW_H;
    memset(&r, 0, sizeof r);
    l->m.row(l->m.ctx, i, &r);
    own_item(l, i, &r, &c);
    c.it.width = l->w.r.w - GUI_SB - 1, c.it.height = GUI_ROW_H;
    size(o, &c.it);
    return c.it.height;
}

static int rows_room(struct vlist *l) { return l->w.r.h - 2 - (l->heads ? GUI_ROW_H + 3 : 0) - l->foot; }

static void own_sync(struct vlist *l)          /* (its measure) the hooks as they are now; one height asked once */
{
    const struct gui_owner *o = GUI_OWNER(&l->w);
    struct gui_item_call c;
    l->owned = o != NULL && !l->grid;
    l->rowh = 0;
    if (l->owned && o->measure && !(o->flags & GUI_OWN_VARIABLE)) {
        own_item(l, -1, NULL, &c);
        c.it.width = l->w.r.w > GUI_SB ? l->w.r.w - GUI_SB - 1 : 0, c.it.height = GUI_ROW_H;
        size(o, &c.it);
        l->rowh = c.it.height;
    }
}

static int own_fit(struct vlist *l, int n)     /* the rows from the first shown whole in the room (one at least) */
{
    int room = rows_room(l), y = 0, k;
    for (k = l->top; k < n; k++) {
        int h = own_h(l, k);
        if (y + h > room)
            break;
        y += h;
    }
    return k - l->top > 1 ? k - l->top : 1;
}

static int own_last(struct vlist *l, int n)     /* the first row shown with the last at the foot */
{
    int room = rows_room(l), y = 0, t = n;
    while (t > 0) {
        int h = own_h(l, t - 1);
        if (y + h > room)
            break;
        y += h;
        t--;
    }
    return t < n ? t : n > 1 ? n - 1 : 0;
}

static void own_place(struct vlist *l, int n)  /* place()'s: the bar's page the rows that end the list */
{
    int last = own_last(l, n);
    if (l->top > last)
        l->top = last;
    if (l->top < 0)
        l->top = 0;
    l->sb.r.x = l->w.r.x + l->w.r.w - GUI_SB, l->sb.r.y = l->w.r.y, l->sb.r.w = GUI_SB, l->sb.r.h = l->w.r.h - l->foot;
    l->sb.total = n, l->sb.page = n - last > 1 ? n - last : 1, l->sb.pos = l->top;
}

static void own_see(struct vlist *l, int row)  /* see()'s: row whole on the screen */
{
    int room = rows_room(l), y = 0, k;
    if (row < l->top) {
        l->top = row;
        return;
    }
    for (k = l->top; k <= row && y <= room; k++)
        y += own_h(l, k);
    if (k > row && y <= room)
        return;                                 /* (whole on the screen already) */
    y = own_h(l, row);                          /* at the foot: the rows before it that fit with it */
    for (k = row; k > 0 && y + own_h(l, k - 1) <= room; k--)
        y += own_h(l, k - 1);
    l->top = k;
}

static int own_y(struct vlist *l, int row)      /* row's top under the first row shown (as far as the room goes) */
{
    int room = rows_room(l), y = 0, k;
    for (k = l->top; k < row && y <= room; k++)
        y += own_h(l, k);
    return y;
}

static int own_at(struct vlist *l, int y, int n, int edge)     /* the row at y under the first row shown, or -1;
                                                   edge: the row whose top is the nearer edge (a drop's), n past the
                                                   last */
{
    int room = rows_room(l), at = 0, k;
    if (y < 0)
        return edge ? l->top : -1;
    for (k = l->top; k < n && at <= room; k++) {
        int h = own_h(l, k);
        if (y < at + (edge ? h / 2 : h))
            return k;
        at += h;
    }
    return edge ? k : -1;
}

static void row_default(struct gui_item *it, unsigned parts)   /* a row as the toolkit draws it, in it->r */
{
    struct vlist *l = VL(it->w);
    const struct gui_vrow *r = it->row;
    struct gfx_surface *s = it->s;
    struct gfx_rect clip = s->clip;
    int p, c;
    if ((parts & GUI_DRAW_GROUND) && (it->state & GUI_IS_CHOSEN))
        gfx_fill(s, it->r.x, it->r.y, it->r.w, it->r.h, GUI_CHOSEN);
    if ((parts & GUI_DRAW_CONTENT) && r) {
        int ty = it->r.y + (it->r.h - it->font->height) / 2;
        for (p = 0; p < l->cols; p++) {
            int x0, w0 = gui_vl_col(it->w, p, &x0), x = x0 + 3, cw = w0 - 6;
            struct gfx_rect cc = { x0, it->r.y, w0, it->r.h };
            c = l->order[p];
            if (!gfx_rect_cut(&cc, &clip))
                continue;
            gfx_clip(s, &cc);
            if (c == 0 && r->icon) {
                gui_draw_icon_ink(s, x, it->r.y + (it->r.h - GUI_ICON_W) / 2, r->icon, GUI_ICON_W, it->fg);
                x += GUI_ICON_W + 3, cw -= GUI_ICON_W + 3;
            }
            if (r->cell[c])
                gui_text_fit(s, x, ty, cw, it->font, r->cell[c], it->fg);
        }
        gfx_clip(s, &clip);
    }
    if ((parts & GUI_DRAW_FOCUS) && (it->state & GUI_IS_FOCUS))
        gui_draw_focus(s, &it->r);
}

/* The rows on the screen, each told to the app's hook (in s clipped to the rows' room), and a drop's place. */
static void own_rows(struct vlist *l, struct gfx_surface *s, int y0, int n, int on, int focus)
{
    const struct gui_owner *o = GUI_OWNER(&l->w);
    int i, y = y0, bottom = y0 + rows_room(l);
    for (i = l->top; i < n && y < bottom; i++) {
        struct gui_vrow r;
        struct gui_item_call c;
        int h = own_h(l, i), chosen;
        if (y >= s->clip.y + s->clip.h || y + h <= s->clip.y) {
            y += h;
            continue;                           /* (not among what is drawn again: not asked for) */
        }
        memset(&r, 0, sizeof r);
        l->m.row(l->m.ctx, i, &r);
        own_item(l, i, &r, &c);
        chosen = gui_vlist_is_chosen(&l->w, r.id);
        c.it.s = s;
        c.it.r.x = l->w.r.x + 1, c.it.r.y = y, c.it.r.w = l->w.r.w - GUI_SB - 1, c.it.r.h = h;
        c.it.state = (chosen ? GUI_IS_CHOSEN : 0) | (focus && i == l->cur ? GUI_IS_FOCUS : 0)
                     | (!on || r.dim ? GUI_IS_DISABLED : 0);
        c.it.fg = chosen ? GUI_CHOSEN_TEXT : on && !r.dim ? GUI_FIELD_TEXT : GUI_DIM;
        c.it.bg = chosen ? GUI_CHOSEN : GUI_FIELD;
        c.dflt = row_default;
        paint(o, &c);
        y += h;
    }
    if (l->drop_at >= l->top && l->drop_at <= n) {     /* where a drop would go */
        y = y0 + own_y(l, l->drop_at);
        if (y <= bottom)
            gfx_fill(s, l->w.r.x + 1, y > y0 ? y - 1 : y, l->w.r.w - GUI_SB - 1, 2, GUI_MARK);
    }
}

/* (gui_own_ops's, for vlist.c) */
static void vl_sync(struct gui_widget *w) { own_sync(VL(w)); }
static int vl_fit(struct gui_widget *w, int n) { return own_fit(VL(w), n); }
static void vl_place(struct gui_widget *w, int n) { own_place(VL(w), n); }
static void vl_see(struct gui_widget *w, int row) { own_see(VL(w), row); }
static int vl_y(struct gui_widget *w, int row) { return own_y(VL(w), row); }
static int vl_h(struct gui_widget *w, int row) { return own_h(VL(w), row); }
static int vl_at(struct gui_widget *w, int y, int n, int edge) { return own_at(VL(w), y, n, edge); }
static void vl_rows(struct gui_widget *w, struct gfx_surface *s, int y0, int n, int on, int focus)
{
    own_rows(VL(w), s, y0, n, on, focus);
}

/* ---- a grid's cells in a column with GUI_COL_OWN (grid.c's): the kind and the column's flags in the call record (a,
   b). Its ground the current cell's frame (the row's chosen colour is the grid's, drawn under every cell); the mark of
   a wrong value the toolkit's, over it; its content the kind's drawing, as grid.c's draw_cell's. */

#define CHECK_W 13                      /* gui_draw_check's box */

static void cell_default(struct gui_item *it, unsigned parts)
{
    struct gui_item_call *c = (struct gui_item_call *)it;
    const struct gui_cell *k = it->cell;
    struct gfx_surface *s = it->s;
    int x = it->r.x, y = it->r.y, cw = it->r.w, h = it->r.h;
    if ((parts & GUI_DRAW_GROUND) && (it->state & GUI_IS_FOCUS)) {     /* (the current cell: framed, the field's
                                                   ground) */
        gfx_frame(s, x, y, cw, h, GUI_CHOSEN);
        gfx_frame(s, x + 1, y + 1, cw - 2, h - 2, GUI_CHOSEN);
        gfx_fill(s, x + 2, y + 2, cw - 4, h - 4, GUI_FIELD);
    }
    if (!(parts & GUI_DRAW_CONTENT))
        return;
    if (c->a == GUI_CELL_CHECK) {
        gui_draw_check(s, x + (cw - CHECK_W) / 2, y + (h - CHECK_W) / 2, k->on != 0,
                       !(it->state & GUI_IS_DISABLED) && !(k->flags & GUI_CELL_LOCKED));
        return;
    }
    x += 3, cw -= 6;
    if (k->icon) {
        gui_draw_icon_ink(s, x, y + (h - GUI_ICON_W) / 2, k->icon, GUI_ICON_W, it->fg);
        x += GUI_ICON_W + 3, cw -= GUI_ICON_W + 3;
    }
    if ((unsigned)c->b & GUI_COL_RIGHT) {
        int tw = gfx_text_width(it->font, it->text, -1);
        if (tw < cw)
            x += cw - tw, cw = tw;
    }
    if (it->text[0] && cw > 0)
        gui_text_fit(s, x, y + (h - it->font->height) / 2, cw, it->font, it->text, it->fg);
}

static void own_cell(struct gui_widget *grid, struct gfx_surface *s, int row, unsigned long id, int col, int kind,
                     unsigned flags, const struct gfx_rect *r, unsigned state, unsigned fg, const struct gui_cell *k,
                     const char *text, const char *why)
{
    struct gui_item_call ic;
    memset(&ic, 0, sizeof ic);
    ic.it.s = s;
    ic.it.r = *r;
    if (why)
        ic.it.r.w -= GUI_MARK_W;
    ic.it.w = grid;
    ic.it.part = GUI_PART_CELL;
    ic.it.index = row, ic.it.col = col, ic.it.id = id;
    ic.it.state = state;
    ic.it.text = text;
    ic.it.icon = k->icon;
    ic.it.cell = k;
    ic.it.fg = fg;
    ic.it.bg = state & GUI_IS_CHOSEN ? GUI_CHOSEN : GUI_FIELD;
    ic.it.font = gui_font;
    ic.dflt = cell_default;
    ic.a = kind, ic.b = (int)flags;
    if (!(k->flags & GUI_CELL_EMPTY))
        paint(GUI_OWNER(grid), &ic);
    else if (state & GUI_IS_FOCUS)              /* (G4: nothing to show, nor the hook told; the current cell framed) */
        cell_default(&ic.it, GUI_DRAW_GROUND);
    if (why) {                                  /* (V3's mark, the toolkit's: framed in the error colour, the glyph) */
        gui_frame(s, r, GUI_ROLE(GLOS_ROLE_ERROR));
        if (r->w > GUI_ICON_W + 8)
            gui_draw_icon_ink(s, r->x + r->w - GUI_ICON_W - 1, r->y + (r->h - GUI_ICON_W) / 2, gui_glyph("error"),
                              GUI_ICON_W, GUI_ROLE(GLOS_ROLE_ERROR));
    }
}

/* ---- a combo box's dropped list (field.c's, GUI_PART_LIST): its items (their places in the combo box's, match), the
   hot one, each its own height (hs, asked as it drops). */

static void own_list_item(struct gui_widget *combo, char *const *items, const int *match, int i,
                          struct gui_item_call *ic)
{
    memset(ic, 0, sizeof *ic);
    ic->it.w = combo;
    ic->it.part = GUI_PART_LIST;
    ic->it.index = i < 0 ? -1 : match[i];       /* (the item's place among the combo box's) */
    ic->it.text = i < 0 ? NULL : items[match[i]];
    ic->it.font = gui_font;
}

static void list_default(struct gui_item *it, unsigned parts)
{
    struct gfx_surface *s = it->s;
    if ((parts & GUI_DRAW_GROUND) && (it->state & GUI_IS_HOT))
        gfx_fill(s, it->r.x, it->r.y, it->r.w, it->r.h, GUI_CHOSEN);
    if ((parts & GUI_DRAW_CONTENT) && it->text)
        gui_text_fit(s, it->r.x + 3, it->r.y + (it->r.h - it->font->height) / 2, it->r.w - 6, it->font, it->text,
                     it->fg);
}

static void combo_list(struct gui_widget *w, struct gfx_surface *s, struct gui_widget *combo, char *const *items,
                       const int *match, int nmatch, int hot, const short *hs)
{
    const struct gui_owner *o = GUI_OWNER(combo);
    const char *now = gui_get_text(combo);
    int i, y = w->r.y + 1;
    for (i = 0; i < nmatch && o; y += hs[i], i++) {
        struct gui_item_call ic;
        own_list_item(combo, items, match, i, &ic);
        ic.it.s = s;
        ic.it.r.x = w->r.x + 1, ic.it.r.y = y, ic.it.r.w = w->r.w - 2, ic.it.r.h = hs[i];
        ic.it.state = (i == hot ? GUI_IS_HOT | GUI_IS_FOCUS : 0) | (!strcmp(ic.it.text, now) ? GUI_IS_CHOSEN : 0);
        ic.it.fg = i == hot ? GUI_CHOSEN_TEXT : GUI_FIELD_TEXT;
        ic.it.bg = i == hot ? GUI_CHOSEN : GUI_FIELD;
        ic.dflt = list_default;
        paint(o, &ic);
    }
}

static void combo_heights(struct gui_widget *combo, char *const *items, const int *match, int nmatch, short *hs,
                          int shown, int *h)
{
    const struct gui_owner *o = GUI_OWNER(combo);
    struct gui_item_call ic;
    int i, one = GUI_ROW_H;
    if (!(o->flags & GUI_OWN_VARIABLE)) {
        own_list_item(combo, items, match, -1, &ic);
        ic.it.width = combo->r.w - 2, ic.it.height = GUI_ROW_H;
        if (size(o, &ic.it))
            one = ic.it.height;
    }
    for (i = 0, *h = 2; i < nmatch; i++) {
        hs[i] = (short)one;
        if (o->flags & GUI_OWN_VARIABLE) {
            own_list_item(combo, items, match, i, &ic);
            ic.it.width = combo->r.w - 2, ic.it.height = GUI_ROW_H;
            if (size(o, &ic.it))
                hs[i] = (short)ic.it.height;
        }
        if (i < shown)
            *h += hs[i];
    }
}

/* ---- menus (menu.c's, gui_menu_owner_draw: GUI_PART_MENU) and a choice's dropped list (its gui_owner_draw:
   GUI_PART_LIST, the choice as it->w): each item its own height and text's width as its measure said when the menu
   opened (an item's oh and ow). Separators and a submenu's arrow stay the toolkit's. */

int gui_choice_value(struct gui_widget *w, int set, int value);

static void own_menu_item(struct gui_menu *m, struct gui_widget *choice, int i, struct gui_item_call *c)
{
    const struct item *it = i >= 0 ? &m->items[i] : NULL;
    memset(c, 0, sizeof *c);
    c->it.w = choice;
    c->it.menu = choice ? NULL : m;
    c->it.part = choice ? GUI_PART_LIST : GUI_PART_MENU;
    c->it.index = i;
    if (it) {
        c->it.id = (unsigned long)it->id;
        c->it.text = it->text;
        c->it.icon = it->icon;
        c->it.shortcut = it->shortcut;
    }
    c->it.font = gui_font;
    c->p = it;
}

/* (open_level's) each item's height and text's width as m's measure (or its choice's) says: the widest. */
static int own_sizes(struct gui_menu *m, struct gui_widget *choice, const struct gui_owner *o)
{
    struct gui_item_call c;
    int i, var = (o->flags & GUI_OWN_VARIABLE) != 0, oh = 0, ow = 0, widest = 0;
    if (!var) {                                 /* (one size for every item) */
        for (i = 0; i < m->n; i++)
            if (!m->items[i].sep && m->items[i].text && gui_text_w(gui_font, m->items[i].text) > widest)
                widest = gui_text_w(gui_font, m->items[i].text);
        own_menu_item(m, choice, -1, &c);
        c.it.width = widest, c.it.height = GUI_ROW_H + 2;
        size(o, &c.it);
        oh = c.it.height, ow = c.it.width;
        widest = 0;
    }
    for (i = 0; i < m->n; i++) {
        struct item *it = &m->items[i];
        it->oh = it->ow = 0;
        if (it->sep)
            continue;
        if (var) {
            own_menu_item(m, choice, i, &c);
            c.it.width = gui_text_w(gui_font, it->text ? it->text : ""), c.it.height = GUI_ROW_H + 2;
            size(o, &c.it);
            it->oh = c.it.height, it->ow = c.it.width;
        } else {
            it->oh = oh, it->ow = ow;
        }
        if (it->ow > widest)
            widest = it->ow;
    }
    m->sized = 1;
    return widest;
}

static void menu_default(struct gui_item *it, unsigned parts)  /* a menu's item as the toolkit draws it, in it->r */
{
    struct gui_item_call *c = (struct gui_item_call *)it;
    const struct item *mi = c->p;
    struct gfx_surface *s = it->s;
    int x0 = it->r.x - 1, ww = it->r.w + 2, y = it->r.y + (it->r.h - (GUI_ROW_H + 2)) / 2;
    unsigned fg = it->fg;
    if ((parts & GUI_DRAW_GROUND) && (it->state & GUI_IS_HOT))
        gfx_fill(s, it->r.x, it->r.y, it->r.w, it->r.h, GUI_CHOSEN);
    if (!(parts & GUI_DRAW_CONTENT) || !mi)
        return;
    if (mi->icon) {                             /* the command's icon; checked: framed, as a button held in */
        int iy = y + (GUI_ROW_H + 2 - GUI_ICON_W) / 2;
        if (mi->off)
            gui_draw_icon_dim(s, x0 + 3, iy, mi->icon, GUI_ICON_W);
        else
            gui_draw_icon_ink(s, x0 + 3, iy, mi->icon, GUI_ICON_W, fg);
        if (mi->checked)
            gfx_frame(s, x0 + 1, iy - 2, GUI_ICON_W + 4, GUI_ICON_W + 4, fg);
    } else if (mi->checked && mi->radio) {
        static const unsigned char dot[5] = { 0x70, 0xF8, 0xF8, 0xF8, 0x70 };
        gfx_mono(s, x0 + 6, y + (GUI_ROW_H + 2 - 5) / 2, dot, 5, 5, 1, fg, GFX_NONE);
    } else if (mi->checked) {
        static const unsigned char tick[8] = { 0x01, 0x03, 0x86, 0xCC, 0x78, 0x30, 0x00, 0x00 };
        gfx_fill(s, x0 + 3, y + 2, 12, 12, it->bg);
        gfx_mono(s, x0 + 5, y + 5, tick, 8, 8, 1, fg, GFX_NONE);
    }
    gui_draw_text(s, x0 + c->a, y + 2, it->font, mi->text, fg);
    if (mi->shortcut)
        gfx_text(s, x0 + ww - 10 - c->b, y + 2, it->font, mi->shortcut, -1, fg);
}

static void own_view(struct gui_widget *w, struct gfx_surface *s, struct gui_menu *m, int hot_now,
                     struct gui_widget *choice)
{
    const struct gui_owner *o = choice ? GUI_OWNER(choice) : m->own;
    int i, sc = 0, ind = indent(m), value = choice ? gui_choice_value(choice, 0, 0) : -1;
    for (i = 0; i < m->n; i++)
        if (m->items[i].shortcut) {
            int k = gfx_text_width(gui_font, m->items[i].shortcut, -1);
            if (k > sc)
                sc = k;
        }
    for (i = 0; i < m->n && o; i++) {
        const struct item *it = &m->items[i];
        struct gui_item_call c;
        int y = item_y(m, i), h = item_h(it), hot = i == hot_now;
        if (it->sep) {
            gfx_fill(s, w->r.x + 1, y + SEP_H / 2, w->r.w - 2, 1, GUI_DIM);
            continue;
        }
        own_menu_item(m, choice, i, &c);
        c.it.s = s;
        c.it.r.x = w->r.x + 1, c.it.r.y = y, c.it.r.w = w->r.w - 2, c.it.r.h = h;
        c.it.state = (hot ? GUI_IS_HOT | GUI_IS_FOCUS : 0) | (it->off ? GUI_IS_DISABLED : 0)
                     | (it->checked ? GUI_IS_CHECKED : 0) | (i == value ? GUI_IS_CHOSEN : 0);
        c.it.fg = it->off ? GUI_DIM : hot ? GUI_CHOSEN_TEXT : GUI_FIELD_TEXT;
        c.it.bg = hot ? GUI_CHOSEN : GUI_FIELD;
        c.dflt = menu_default;
        c.a = ind, c.b = sc;
        paint(o, &c);
        if (it->sub)                            /* (the submenu's arrow: the toolkit's) */
            gui_draw_arrow(s, w->r.x + w->r.w - 8, y + h / 2, 3, c.it.fg);
    }
}


/* A choice's closed box (menu.c's, GUI_PART_BOX): the item chosen, inside the box; the box, its line and arrow the
   toolkit's round it. */
static void box_default(struct gui_item *it, unsigned parts)
{
    struct gfx_surface *s = it->s;
    if ((parts & GUI_DRAW_CONTENT) && it->text)
        gui_text_fit(s, it->r.x + 3, it->r.y + (it->r.h - it->font->height) / 2, it->r.w - 4, it->font, it->text,
                     it->fg);
    if ((parts & GUI_DRAW_FOCUS) && (it->state & GUI_IS_FOCUS)) {
        struct gfx_rect f = { it->r.x + 1, it->r.y + 1, it->r.w - 2, it->r.h - 2 };
        gui_draw_focus(s, &f);
    }
}

static void own_box(struct gui_widget *w, struct gfx_surface *s, const struct gui_menu *m, int value, int mk)
{
    struct gui_item_call ic;
    int on = !(w->flags & GUI_DISABLED);
    memset(&ic, 0, sizeof ic);
    ic.it.s = s;
    ic.it.r.x = w->r.x + 2, ic.it.r.y = w->r.y + 2, ic.it.r.w = w->r.w - GUI_SB - 4 - mk, ic.it.r.h = w->r.h - 4;
    ic.it.w = w;
    ic.it.part = GUI_PART_BOX;
    ic.it.index = value;
    if (value >= 0 && value < m->n) {
        ic.it.id = (unsigned long)m->items[value].id;
        ic.it.text = m->items[value].text;
    }
    ic.it.state = GUI_IS_CHOSEN | (gui_is_focus(w) ? GUI_IS_FOCUS : 0) | (on ? 0 : GUI_IS_DISABLED);
    ic.it.fg = on ? GUI_TEXT : GUI_DIM;
    ic.it.bg = GUI_FACE;
    ic.it.font = gui_font;
    ic.dflt = box_default;
    paint(GUI_OWNER(w), &ic);
}

/* ---- tabs' titles (basic.c's, GUI_PART_TAB): inside a title's shape in the strip, or a row of GUI_TABS_LIST's list. */

#define ICON_ROOM (GUI_ICON_W + 4)      /* (basic.c's: an icon before a title) */

static void own_tab_item(struct gui_widget *tabs, struct gui_widget *c, int i, const unsigned char *icon, int at,
                         int list, struct gui_item_call *ic)
{
    memset(ic, 0, sizeof *ic);
    ic->it.w = tabs;
    ic->it.part = GUI_PART_TAB;
    ic->it.index = i;
    ic->it.text = c ? gui_get_text(c) : NULL;
    ic->it.icon = c ? icon : NULL;
    ic->it.font = i == at ? gui_bold : gui_font;
    ic->a = list;
}

static int tab_w(struct gui_widget *tabs, struct gui_widget *c, int i, const unsigned char *icon, int at, int w)
{
    const struct gui_owner *o = GUI_OWNER(tabs);
    struct gui_item_call ic;
    if (!o->measure)
        return w;
    if (o->flags & GUI_OWN_VARIABLE)
        own_tab_item(tabs, c, i, icon, at, 0, &ic);
    else
        own_tab_item(tabs, NULL, -1, NULL, at, 0, &ic);
    ic.it.width = w - 16, ic.it.height = gui_font->height + 8;     /* (16: the toolkit's padding; the tabs' height) */
    size(o, &ic.it);
    return ic.it.width + 16;
}

static void head_default(struct gui_item *it, unsigned parts)  /* a title as the toolkit draws it, in it->r */
{
    struct gfx_surface *s = it->s;
    int list = ((struct gui_item_call *)it)->a;
    if ((parts & GUI_DRAW_GROUND) && list && (it->state & GUI_IS_CHOSEN))
        gfx_fill(s, it->r.x, it->r.y, it->r.w, it->r.h, GUI_CHOSEN);
    if ((parts & GUI_DRAW_CONTENT) && it->text) {
        int tx = it->r.x + 7;
        if (it->icon) {
            gui_draw_icon(s, tx - 2, it->r.y + (it->r.h - GUI_ICON_W) / 2, it->icon, GUI_ICON_W);
            tx += ICON_ROOM - 2;
        }
        gui_text_fit(s, tx, it->r.y + (it->r.h - it->font->height) / 2, it->r.x + it->r.w - tx - 1, it->font, it->text,
                     it->fg);
    }
    if ((parts & GUI_DRAW_FOCUS) && (it->state & GUI_IS_FOCUS)) {
        struct gfx_rect f = { it->r.x + 1 + !list, it->r.y + 1 + !list, it->r.w - 2 - 2 * !list,
                              it->r.h - 2 - 2 * !list };
        gui_draw_focus(s, &f);
    }
}

static void tab_head(struct gui_widget *tabs, struct gfx_surface *s, struct gui_widget *c, int i,
                     const unsigned char *icon, const struct gfx_rect *a, int at, int list, int moved)
{
    struct gui_item_call ic;
    int on = i == at;
    own_tab_item(tabs, c, i, icon, at, list, &ic);
    ic.it.s = s;
    ic.it.r = *a;
    ic.it.state = (on ? GUI_IS_CHOSEN : 0) | (on && gui_is_focus(tabs) ? GUI_IS_FOCUS : 0)
                  | (tabs->flags & GUI_DISABLED ? GUI_IS_DISABLED : 0);
    ic.it.fg = list && on ? GUI_CHOSEN_TEXT : GUI_TEXT;
    ic.it.bg = list ? (on ? GUI_CHOSEN : GUI_FIELD) : moved ? GUI_SHADE : GUI_FACE;
    ic.dflt = head_default;
    paint(GUI_OWNER(tabs), &ic);
}

static const struct gui_own_ops own_ops = { vl_sync, vl_fit, vl_place, vl_see, vl_y, vl_h, vl_at, vl_rows, own_cell,
                                            combo_list, combo_heights, own_sizes, own_view, own_box, tab_w, tab_head };

int gui_owner_draw(struct gui_widget *w, unsigned flags, int (*draw)(struct gui_item *it),
                   void (*measure)(struct gui_item *it), void *ctx)
{
    static const char *const kinds[] = { "vlist", "grid", "combo", "choice", "tabs" };
    struct gui_ext *e;
    unsigned k;
    if (!w)
        return -1;
    for (k = 0; k < sizeof kinds / sizeof *kinds && strcmp(w->cls->name, kinds[k]); k++)
        ;
    if (k == sizeof kinds / sizeof *kinds)
        return -1;
    gui_own_ops = &own_ops;
    if (!draw && !measure) {                    /* (the toolkit's own drawing again) */
        if (w->ext) {
            free(w->ext->own);
            w->ext->own = NULL;
        }
    } else {
        if (!(e = gui_ext_of(w)) || (!e->own && !(e->own = malloc(sizeof *e->own))))
            return -1;
        e->own->flags = flags & (GUI_OWN_ALL | GUI_OWN_VARIABLE);
        e->own->draw = draw, e->own->measure = measure, e->own->ctx = ctx;
    }
    gui_damage(w);
    if (w->win)
        gui_relayout(w->win);                   /* (its sizes asked again: a list's rows, a choice's width, tabs') */
    return 0;
}

int gui_menu_owner_draw(struct gui_menu *m, unsigned flags, int (*draw)(struct gui_item *it),
                        void (*measure)(struct gui_item *it), void *ctx)
{
    if (!m)
        return -1;
    gui_own_ops = &own_ops;
    if (!draw && !measure) {
        free(m->own);
        m->own = NULL;
        return 0;
    }
    if (!m->own && !(m->own = malloc(sizeof *m->own)))
        return -1;
    m->own->flags = flags & (GUI_OWN_ALL | GUI_OWN_VARIABLE);
    m->own->draw = draw, m->own->measure = measure, m->own->ctx = ctx;
    return 0;
}

void gui_item_default(struct gui_item *it, unsigned parts)
{
    struct gui_item_call *c = (struct gui_item_call *)it;      /* (the item a hook was told is a call record's first) */
    struct gfx_rect was;
    if (!it || !it->s || !c->dflt)
        return;                                 /* (measure has nothing to draw on) */
    was = it->s->clip;
    c->dflt(it, parts & (GUI_DRAW_GROUND | GUI_DRAW_CONTENT | GUI_DRAW_FOCUS));
    gfx_clip(it->s, &was);
}
