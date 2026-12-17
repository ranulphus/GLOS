/* grid_test.c - the grid (make host-test; docs/v1/toolkit-parity-plan.md 2, steps G1-G3): its model's calls. G1: ten
 * thousand rows of twenty columns, one hidden: drawn, only the rows on show and the columns on show are asked for
 * (the hidden one never; columns past eight as any other); the first two frozen and asked for wherever the rest are
 * scrolled; End along the current row scrolls across to the last column (the first scrolled ones no longer asked);
 * without GUI_GRID_CELLS, Right scrolls across a column. gui_grid_go makes a far cell the current one and shows it;
 * gui_vlist_columns and _set_columns keep twenty columns' order and widths; a press on a sorting head asks the app
 * (GUI_ON_SORT, the model's column); a model or columns without their size are refused, and gui_vlist_grid takes only
 * a plain virtual list (a plain one keeps its class).
 * G2, editing (the keys given as GLOS's loop gives them: the editor's keys function first): gui_grid_edit and F2 keep
 * the text, typing replaces it; Enter commits (set asked, GUI_ON_CHANGE with the cell changed, down a row, the
 * keyboard back to the grid); a refusal keeps the editor with its mark (gui_errors) until Esc leaves the cell as it
 * was; numbers parsed in their decimals, more places and out of range refused before set; a template partly filled
 * refused, whole given as its value; a check turned by Space; a column without GUI_COL_EDIT and a locked cell not
 * editable; the edit follows its row when the rows move and is given up when its row goes; leaving the grid commits;
 * the model's mark and the app's (gui_grid_cell_error) drawn in the error colour.
 * G3, rows: GUI_GRID_ADD's new row after the model's rows, its cells never asked for; typing in it asks add, then set
 * on the row added; Del asks del for the rows chosen (refused: nothing changes; done: the current place's row the
 * current one); Ctrl+C copies the rows chosen in their order, the shown columns' cells as shown, a tab between.
 * G4: a virtual list made a grid, without GUI_GRID_CELLS: F2's text chosen whole and replaced, Enter staying on the
 * row, Tab on along the row (an editor, a check's cell framed and turned by Space, Shift alone not ending it, Shift+Tab
 * back); an empty cell neither edited nor drawn; a column hidden (not asked for, the current column moved off it) and
 * shown again; a drag's drop place drawn; a slow second press editing after a double click's time, a double click and
 * a first press not; an icon view's name edited over the icon's name, the view changed committing it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "../../sdk/gui/guiint.h"

#define ROWS 10000
#define COLS 20

void glosshim_unit(int bpp);

static int fails, sorts;
static int nasks, rmin, rmax, hidden_asked;
static unsigned char colseen[COLS];

#define CHECK(c, ...) do { if (!(c)) { printf("grid_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static int m_count(void *ctx) { (void)ctx; return ROWS; }
static unsigned long m_id(void *ctx, int row) { (void)ctx; return (unsigned long)row + 1; }
static int m_find(void *ctx, unsigned long id) { (void)ctx; return id >= 1 && id <= ROWS ? (int)id - 1 : -1; }

static void m_cell(void *ctx, int row, int col, struct gui_cell *out)
{
    static char t[24];
    (void)ctx;
    nasks++;
    if (row < rmin)
        rmin = row;
    if (row > rmax)
        rmax = row;
    if (col >= 0 && col < COLS)
        colseen[col] = 1;
    hidden_asked += col == 5;
    snprintf(t, sizeof t, "%d.%d", row, col);
    out->text = t;
}

static void on_grid(struct gui_widget *w, int what) { (void)w; sorts += what == GUI_ON_SORT; }

/* ---- (G2) an editable model: 50 rows; text, a number with two places (0 to 1000.00), a check, a choice, a text with
   a template, a text not editable. Its order reversed by `flip`; its row 7's text locked, row 9's number marked. */
#define EROWS 50
static struct erow { unsigned long id; char text[32], code[8]; long long num; int on, item; } er[EROWS];
static int nrows = EROWS, flip, sets, set_row, set_col, changes, crow, ccol, adds, dels, del_n, del_no, beyond;
static unsigned long del_ids[8], next_id = EROWS + 1;
static struct gui_cell last_in;
static char last_text[32];
static const char *const abc[] = { "A", "B", "C", NULL };

static int empty_row = -1;               /* (G4: its number and check empty) */

static int e_place(int row) { return flip ? nrows - 1 - row : row; }
static int e_count(void *ctx) { (void)ctx; return nrows; }
static unsigned long e_id(void *ctx, int row) { (void)ctx; return er[e_place(row)].id; }

static int e_find(void *ctx, unsigned long id)
{
    int i;
    (void)ctx;
    for (i = 0; i < nrows; i++)
        if (er[i].id == id)
            return flip ? nrows - 1 - i : i;
    return -1;
}

static void e_cell(void *ctx, int row, int col, struct gui_cell *out)
{
    struct erow *r = &er[e_place(row)];
    (void)ctx;
    beyond += row < 0 || row >= nrows;          /* (the new row's cells: never asked for) */
    if (col >= 0 && col < COLS)
        colseen[col] = 1;
    switch (col) {
    case 0:
        out->text = r->text;
        if (r->id == 8)
            out->flags = GUI_CELL_LOCKED;
        break;
    case 1:
        out->number = r->num;
        if (r->id == 10)
            out->flags = GUI_CELL_ERROR, out->why = "the model's";
        break;
    case 2: out->on = r->on; break;
    case 3: out->item = r->item; break;
    case 4: out->text = r->code; break;
    default: out->text = "fixed";
    }
    if (row == empty_row && (col == 1 || col == 2))
        out->flags |= GUI_CELL_EMPTY;
}

static void l_row(void *ctx, int row, struct gui_vrow *out)    /* (G4: the same rows as a list's, for its icon views) */
{
    (void)ctx;
    out->cell[0] = er[e_place(row)].text;
    out->id = er[e_place(row)].id;
}

static int e_set(void *ctx, int row, int col, const struct gui_cell *in, char *why, int room)
{
    struct erow *r = &er[e_place(row)];
    (void)ctx;
    sets++, set_row = row, set_col = col, last_in = *in;
    snprintf(last_text, sizeof last_text, "%s", in->text ? in->text : "");
    if (col == 0 && !strcmp(in->text, "no")) {
        snprintf(why, (size_t)room, "No 'no'");
        return -1;
    }
    switch (col) {
    case 0: snprintf(r->text, sizeof r->text, "%s", in->text); break;
    case 1: r->num = in->number; break;
    case 2: r->on = in->on; break;
    case 3: r->item = in->item; break;
    case 4: snprintf(r->code, sizeof r->code, "%s", in->text); break;
    }
    return 0;
}

static int e_add(void *ctx, int at)
{
    (void)ctx, (void)at;
    adds++;
    memset(&er[nrows], 0, sizeof er[0]);
    er[nrows].id = next_id++;
    snprintf(er[nrows].code, sizeof er[nrows].code, "%s", "");
    return nrows++;
}

static int e_del(void *ctx, const unsigned long *ids, int n)
{
    int i, k, kept = 0;
    (void)ctx;
    dels++, del_n = n;
    for (i = 0; i < n && i < 8; i++)
        del_ids[i] = ids[i];
    if (del_no)
        return -1;
    for (i = 0; i < nrows; i++) {
        for (k = 0; k < n && ids[k] != er[i].id; k++)
            ;
        if (k == n)
            er[kept++] = er[i];
    }
    nrows = kept;
    return 0;
}

static void on_edit(struct gui_widget *w, int what)
{
    if (what == GUI_ON_CHANGE) {
        changes++;
        gui_grid_cell(w, &crow, &ccol);
    }
}

/* A key as GLOS's loop gives it (core.c's key): the widget's keys function first, then the widget. */
static void press_key(struct gui_window *win, unsigned key, unsigned ch, unsigned mods)
{
    struct gui_ev e;
    struct gui_widget *f = win->focus;
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_KEY, e.key = key, e.ch = ch, e.mods = mods;
    if (f && f->keys && f->keys(f, &e))
        return;
    if (f)
        gui_event_to(f, &e);
}

static void typing(struct gui_window *win, const char *t)
{
    for (; *t; t++)
        press_key(win, 0x10, (unsigned char)*t, 0);
}

static unsigned pixel(struct gui_window *win, int x, int y)
{
    return gfx_rgb(&win->back.fmt, gfx_get(&win->back, x, y));
}

static void reset(void)
{
    nasks = 0, rmin = ROWS, rmax = -1;
    memset(colseen, 0, sizeof colseen);
}

static void redraw_all(struct gui_window *win)
{
    struct gfx_rect all = { 0, 0, win->w, win->h };
    reset();
    gui_damage_rect(win, &all);
    gui_step(0);
}

static void key_to(struct gui_widget *w, unsigned key, unsigned mods)
{
    struct gui_ev e;
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_KEY, e.key = key, e.mods = mods;
    gui_event_to(w, &e);
}

static void mouse_to(struct gui_widget *w, int type, int x, int y)
{
    struct gui_ev e;
    memset(&e, 0, sizeof e);
    e.type = type, e.x = x, e.y = y, e.button = 1, e.buttons = type == GUI_EV_RELEASE ? 0 : 1, e.clicks = 1;
    gui_event_to(w, &e);
}

static int seen(int from, int to)               /* columns from..to (inclusive) all asked for */
{
    int c;
    for (c = from; c <= to; c++)
        if (!colseen[c])
            return 0;
    return 1;
}

int main(void)
{
    struct gui_window *win;
    struct gui_column cols[COLS];
    struct gui_grid_model m;
    struct gui_widget *w, *plain;
    struct gui_model pm;
    char *argv[] = { "C:\\GLOS\\GRID.EXE", NULL };
    int i, row, col, first, lines, order[COLS], widths[COLS], rorder[COLS];

    glosshim_unit(32);                          /* (32 bits: the marks' colours read back exactly) */
    if (gui_init(1, argv) != 0)
        return printf("grid_test: no gui_init\n"), 1;
    win = gui_window("grid", 400, 220, 0);

    memset(cols, 0, sizeof cols);
    for (i = 0; i < COLS; i++) {
        cols[i].size = sizeof cols[i];
        cols[i].head = "C";
        cols[i].width = 50;
    }
    cols[5].flags = GUI_COL_HIDDEN;
    cols[3].flags = GUI_COL_SORT;
    memset(&m, 0, sizeof m);
    m.size = sizeof m;
    m.count = m_count, m.id = m_id, m.cell = m_cell, m.find = m_find;

    /* ---- refusals */
    m.size = 0;
    CHECK(gui_grid(win->root, cols, COLS, &m) == NULL, "a model without its size taken");
    m.size = sizeof m;
    cols[0].size = 0;
    CHECK(gui_grid(win->root, cols, COLS, &m) == NULL, "columns without their size taken");
    cols[0].size = sizeof cols[0];
    memset(&pm, 0, sizeof pm);
    pm.count = m_count;
    plain = gui_vlist(win->root, 3, NULL, NULL, &pm);
    CHECK(!strcmp(plain->cls->name, "vlist") && gui_vl_grid(plain) == NULL, "a plain virtual list: %s",
          plain->cls->name);
    CHECK(gui_vlist_grid(win->root, cols, COLS, &m) == -1, "a box made a grid");
    gui_remove(plain);

    /* ---- drawn: the rows and the columns on show alone */
    w = gui_grid(win->root, cols, COLS, &m);
    CHECK(w && !strcmp(w->cls->name, "grid"), "gui_grid");
    gui_grow(w, 1);
    gui_on(w, on_grid, 0);
    gui_grid_frozen(w, 2);
    gui_grid_flags(w, GUI_GRID_CELLS);
    gui_show(win, 1);
    redraw_all(win);
    lines = gui_vlist_shown(w, &first);
    CHECK(first == 0 && lines > 3 && lines < 20, "rows shown: %d from %d", lines, first);
    CHECK(rmin == 0 && rmax == lines - 1, "rows asked %d to %d, %d shown", rmin, rmax, lines);
    CHECK(seen(0, 4) && seen(6, 7) && !hidden_asked && !colseen[COLS - 1], "columns asked at first");
    CHECK(nasks <= lines * COLS && nasks >= lines * 6, "cells asked: %d for %d rows", nasks, lines);
    for (i = 8; i < COLS && colseen[i]; i++)
        ;
    CHECK(i < COLS, "every column asked: the grid isn't scrolling across");

    /* ---- End along the row: across to the last column, the frozen kept */
    gui_focus(w);
    gui_vlist_set(w, 0);
    key_to(w, GUI_K_END, 0);
    redraw_all(win);
    CHECK(gui_grid_cell(w, &row, &col) == 0 && row == 0 && col == COLS - 1, "End: cell %d,%d", row, col);
    CHECK(colseen[0] && colseen[1] && colseen[COLS - 1] && !colseen[2] && !colseen[3] && !hidden_asked,
          "End: columns asked 0 %d, 1 %d, %d %d, 2 %d", colseen[0], colseen[1], COLS - 1, colseen[COLS - 1],
          colseen[2]);
    key_to(w, GUI_K_HOME, 0);
    redraw_all(win);
    CHECK(gui_grid_cell(w, &row, &col) == 0 && col == 0 && colseen[2] && !colseen[COLS - 1], "Home: cell %d", col);
    key_to(w, GUI_K_RIGHT, 0);
    key_to(w, GUI_K_RIGHT, 0);
    CHECK(gui_grid_cell(w, &row, &col) == 0 && col == 2, "Right twice: cell %d", col);
    for (i = 0; i < 3; i++)
        key_to(w, GUI_K_RIGHT, 0);
    CHECK(gui_grid_cell(w, &row, &col) == 0 && col == 6, "past the hidden column: cell %d", col);

    /* ---- without the current cell: Right scrolls a column across */
    gui_grid_flags(w, 0);
    key_to(w, GUI_K_HOME, GLOS_MOD_CTRL);
    redraw_all(win);
    CHECK(colseen[2], "back at the start");
    key_to(w, GUI_K_RIGHT, 0);
    redraw_all(win);
    CHECK(!colseen[2] && colseen[3] && colseen[0] && colseen[1], "Right scrolled a column: 2 %d 3 %d", colseen[2],
          colseen[3]);
    key_to(w, GUI_K_LEFT, 0);
    redraw_all(win);
    CHECK(colseen[2], "Left scrolled back");
    gui_grid_flags(w, GUI_GRID_CELLS);

    /* ---- a far cell made the current one, and shown */
    gui_grid_go(w, 5000, 12);
    redraw_all(win);
    CHECK(gui_grid_cell(w, &row, &col) == 0 && row == 5000 && col == 12, "go: %d,%d", row, col);
    CHECK(rmin <= 5000 && rmax >= 5000 && rmax - rmin < 20 && colseen[12], "go: rows %d to %d asked", rmin, rmax);

    /* ---- the columns' order and widths, twenty of them */
    for (i = 0; i < COLS; i++)
        rorder[i] = COLS - 1 - i, widths[i] = 30 + i;
    gui_vlist_set_columns(w, rorder, widths);
    gui_vlist_columns(w, order, widths);
    CHECK(order[0] == COLS - 1 && order[COLS - 1] == 0 && widths[19] == 49 && widths[0] == 30, "columns kept");
    rorder[3] = rorder[4];                      /* (an order naming a column twice: not used) */
    gui_vlist_set_columns(w, rorder, NULL);
    gui_vlist_columns(w, order, NULL);
    CHECK(order[3] == COLS - 4, "an order naming a column twice was used");
    for (i = 0; i < COLS; i++)
        order[i] = i, widths[i] = 50;
    gui_vlist_set_columns(w, order, widths);

    /* ---- a sorting head pressed: the app asked, with the model's column */
    gui_grid_go(w, 0, 0);
    key_to(w, GUI_K_HOME, 0);                   /* (the scrolled columns back at their start) */
    redraw_all(win);
    mouse_to(w, GUI_EV_PRESS, w->r.x + 1 + 3 * 50 + 20, w->r.y + 5);
    mouse_to(w, GUI_EV_RELEASE, w->r.x + 1 + 3 * 50 + 20, w->r.y + 5);
    gui_vlist_sort(w, &col, &i);
    CHECK(sorts == 1 && col == 3 && i == 0, "sort: %d asks, column %d", sorts, col);
    mouse_to(w, GUI_EV_PRESS, w->r.x + 1 + 20, w->r.y + 5);    /* (column 0 doesn't sort) */
    mouse_to(w, GUI_EV_RELEASE, w->r.x + 1 + 20, w->r.y + 5);
    CHECK(sorts == 1, "a head that doesn't sort asked the app");

    gui_close(win);

    /* ==== G2: editing */
    {
        struct gui_column ec[6];
        struct gui_grid_model em;
        struct gui_widget *other, *ed;
        struct gfx_rect r0;
        int k, y_was;
        for (i = 0; i < EROWS; i++) {
            er[i].id = (unsigned long)i + 1;
            snprintf(er[i].text, sizeof er[i].text, "t%d", i);
            snprintf(er[i].code, sizeof er[i].code, "%06d", i);
            er[i].num = i * 100;
        }
        memset(ec, 0, sizeof ec);
        for (i = 0; i < 6; i++)
            ec[i].size = sizeof ec[i], ec[i].head = "E", ec[i].width = 60, ec[i].flags = i < 5 ? GUI_COL_EDIT : 0;
        ec[1].kind = GUI_CELL_NUMBER, ec[1].decimals = 2, ec[1].min = 0, ec[1].max = 100000;
        ec[2].kind = GUI_CELL_CHECK;
        ec[3].kind = GUI_CELL_CHOICE, ec[3].items = abc;
        ec[4].tmpl = "000-000";
        memset(&em, 0, sizeof em);
        em.size = sizeof em;
        em.count = e_count, em.id = e_id, em.cell = e_cell, em.set = e_set, em.find = e_find;
        win = gui_window("edit", 420, 220, 0);
        other = gui_field(win->root, 10);
        w = gui_grid(win->root, ec, 6, &em);
        gui_grow(w, 1);
        gui_on(w, on_edit, 0);
        gui_grid_flags(w, GUI_GRID_CELLS);
        gui_show(win, 1);
        redraw_all(win);
        gui_focus(w);

        CHECK(gui_grid_edit(w, 3, 0) == 0 && (ed = win->focus) != w && !strcmp(gui_get_text(ed), "t3"),
              "gui_grid_edit: the editor has the keyboard with the text");
        typing(win, "x");
        press_key(win, GUI_K_ENTER, 13, 0);
        CHECK(sets == 1 && set_row == 3 && set_col == 0 && !strcmp(last_text, "t3x") && changes == 1 && crow == 3
              && ccol == 0, "Enter: set %d (%d,%d %s), changes %d at %d,%d", sets, set_row, set_col, last_text, changes,
              crow, ccol);
        CHECK(win->focus == w && gui_vlist_get(w) == 4, "Enter: back to the grid, a row down (%d)", gui_vlist_get(w));
        typing(win, "no");                      /* (typing begins an edit, the text replaced) */
        CHECK(win->focus != w && !strcmp(gui_get_text(win->focus), "no"), "typing: %s", gui_get_text(win->focus));
        press_key(win, GUI_K_ENTER, 13, 0);
        CHECK(sets == 2 && changes == 1 && win->focus != w && gui_errors(win) == 1, "refused: sets %d, marks %d",
              sets, gui_errors(win));
        press_key(win, GUI_K_ESC, 27, 0);
        CHECK(win->focus == w && gui_errors(win) == 0 && !strcmp(er[4].text, "t4"), "Esc: marks %d, text %s",
              gui_errors(win), er[4].text);
        press_key(win, GUI_K_ENTER, 13, 0);     /* (Enter begins an edit, the text kept) */
        CHECK(win->focus != w && !strcmp(gui_get_text(win->focus), "t4"), "Enter began an edit");
        press_key(win, GUI_K_ENTER, 13, 0);
        CHECK(sets == 2 && changes == 1 && gui_vlist_get(w) == 5, "unchanged: set asked (%d)", sets);

        /* numbers */
        press_key(win, GUI_K_RIGHT, 0, 0);
        press_key(win, 0x3C, 0, 0);             /* F2 */
        CHECK(!strcmp(gui_get_text(win->focus), "5.00"), "a number's text: %s", gui_get_text(win->focus));
        gui_set_text(win->focus, "12.3");
        press_key(win, GUI_K_ENTER, 13, 0);
        CHECK(sets == 3 && last_in.number == 1230 && er[5].num == 1230, "12.3: %lld", last_in.number);
        press_key(win, 0x3C, 0, 0);
        gui_set_text(win->focus, "12.345");
        press_key(win, GUI_K_ENTER, 13, 0);
        CHECK(sets == 3 && gui_errors(win) == 1, "three places: refused before set (%d)", sets);
        gui_set_text(win->focus, "-5");
        press_key(win, GUI_K_ENTER, 13, 0);
        CHECK(sets == 3 && gui_errors(win) == 1, "out of range: refused before set");
        gui_set_text(win->focus, "1000");
        press_key(win, GUI_K_ENTER, 13, 0);
        CHECK(sets == 4 && last_in.number == 100000 && gui_errors(win) == 0, "1000: %lld", last_in.number);

        /* a check, by Space; a choice; a template */
        press_key(win, GUI_K_RIGHT, 0, 0);
        k = er[7].on;
        press_key(win, GUI_K_SPACE, ' ', 0);
        CHECK(sets == 5 && er[7].on == !k && changes == 4, "Space: check %d", er[7].on);
        press_key(win, GUI_K_RIGHT, 0, 0);
        press_key(win, GUI_K_RIGHT, 0, 0);
        press_key(win, 0x3C, 0, 0);
        gui_set_text(win->focus, "12");
        press_key(win, GUI_K_ENTER, 13, 0);
        CHECK(sets == 5 && gui_errors(win) == 1, "a template partly filled: refused");
        gui_set_text(win->focus, "123456");
        press_key(win, GUI_K_ENTER, 13, 0);
        CHECK(sets == 6 && !strcmp(last_text, "123456") && !strcmp(er[7].code, "123456"), "template: %s", last_text);

        /* not editable */
        CHECK(gui_grid_edit(w, 3, 5) == -1 && gui_grid_edit(w, 7, 0) == -1 && win->focus == w, "not editable");

        /* the edit follows its row, and is given up when it goes */
        CHECK(gui_grid_edit(w, 2, 0) == 0, "edit at 2");
        redraw_all(win);
        ed = win->focus;
        y_was = ed->r.y;
        flip = 1;                               /* (the rows' order reversed: its row the third from the end, the
                                                   list scrolled to it as the current row) */
        gui_vlist_changed(w);
        redraw_all(win);
        gui_vlist_shown(w, &first);
        CHECK(win->focus == ed && ed->r.h > 0
              && ed->r.y == w->r.y + 1 + GUI_ROW_H + 3 + (EROWS - 3 - first) * GUI_ROW_H,
              "moved: over its cell again (%d; first %d)", ed->r.y, first);
        flip = 0;
        gui_vlist_changed(w);
        gui_vlist_set(w, 40);                   /* (the list scrolled away from it: out of sight, still editing) */
        redraw_all(win);
        CHECK(win->focus == ed && ed->r.h == 0, "out of sight: %d", ed->r.h);
        gui_vlist_set(w, 2);
        redraw_all(win);
        CHECK(ed->r.h > 0 && ed->r.y == y_was - 2 * GUI_ROW_H, "back: %d, %d", ed->r.y, y_was);
        nrows = 2;                              /* (its row gone) */
        gui_vlist_changed(w);
        CHECK(win->focus == w && (ed->flags & GUI_HIDDEN), "its row gone: given up");
        nrows = EROWS;
        gui_vlist_changed(w);

        /* leaving the grid commits */
        k = sets;
        gui_grid_edit(w, 1, 0);
        gui_set_text(win->focus, "left");
        gui_focus(other);
        CHECK(sets == k + 1 && !strcmp(er[1].text, "left") && win->focus == other, "leaving: set %d, %s", sets - k,
              er[1].text);

        /* marks: the model's (row 9's number) and the app's */
        gui_grid_go(w, 0, 0);
        gui_grid_cell_error(w, 2, 0, "the app's");
        redraw_all(win);
        r0.x = w->r.x + 1, r0.y = w->r.y + 1 + GUI_ROW_H + 3;  /* (row 0's first cell) */
        CHECK(pixel(win, r0.x, r0.y + GUI_ROW_H) == GUI_ROLE(GLOS_ROLE_ERROR), "the app's mark: %06X",
              pixel(win, r0.x, r0.y + GUI_ROW_H));
        CHECK(pixel(win, r0.x + 60, r0.y + 9 * GUI_ROW_H) == GUI_ROLE(GLOS_ROLE_ERROR), "the model's mark: %06X",
              pixel(win, r0.x + 60, r0.y + 9 * GUI_ROW_H));
        CHECK(pixel(win, r0.x, r0.y + 3 * GUI_ROW_H) != GUI_ROLE(GLOS_ROLE_ERROR), "an unmarked cell framed");
        gui_grid_cell_error(w, 2, 0, NULL);
        redraw_all(win);
        CHECK(pixel(win, r0.x, r0.y + GUI_ROW_H) != GUI_ROLE(GLOS_ROLE_ERROR), "the app's mark taken away");
        gui_close(win);
    }

    /* ==== G3: rows added, deleted, copied */
    {
        struct gui_column ec[6];
        struct gui_grid_model em;
        size_t n;
        char *clip;
        for (i = 0; i < EROWS; i++) {
            memset(&er[i], 0, sizeof er[i]);
            er[i].id = (unsigned long)i + 1;
            snprintf(er[i].text, sizeof er[i].text, "t%d", i);
            snprintf(er[i].code, sizeof er[i].code, "%06d", i);
            er[i].num = i * 100;
        }
        nrows = 10, flip = 0, sets = 0, beyond = 0;
        memset(ec, 0, sizeof ec);
        for (i = 0; i < 6; i++)
            ec[i].size = sizeof ec[i], ec[i].head = "E", ec[i].width = 60, ec[i].flags = GUI_COL_EDIT;
        ec[1].kind = GUI_CELL_NUMBER, ec[1].decimals = 2;
        ec[2].kind = GUI_CELL_CHECK;
        ec[3].kind = GUI_CELL_CHOICE, ec[3].items = abc;
        ec[4].tmpl = "000-000";
        ec[5].flags = GUI_COL_HIDDEN;
        memset(&em, 0, sizeof em);
        em.size = sizeof em;
        em.count = e_count, em.id = e_id, em.cell = e_cell, em.set = e_set, em.find = e_find;
        em.add = e_add, em.del = e_del;
        win = gui_window("rows", 420, 260, 0);
        w = gui_grid(win->root, ec, 6, &em);
        gui_grow(w, 1);
        gui_grid_flags(w, GUI_GRID_CELLS | GUI_GRID_ADD | GUI_GRID_DELETE);
        gui_vlist_multi(w, 1);
        gui_show(win, 1);
        redraw_all(win);
        gui_focus(w);
        CHECK(gui_vlist_shown(w, &first) == 11 && !beyond, "the new row: %d rows shown, %d asked beyond",
              gui_vlist_shown(w, &first), beyond);

        /* typed in the new row: added, then set */
        gui_vlist_set(w, 10);
        CHECK(gui_grid_cell(w, &row, &col) == 0 && row == 10, "the new row current: %d", row);
        press_key(win, 0x2C, 'z', 0);
        CHECK(adds == 1 && nrows == 11 && win->focus != w && !strcmp(gui_get_text(win->focus), "z"), "added: %d, %s",
              adds, win->focus ? gui_get_text(win->focus) : "");
        press_key(win, GUI_K_ENTER, 13, 0);
        CHECK(sets == 1 && set_row == 10 && !strcmp(er[10].text, "z") && gui_vlist_get(w) == 11,
              "set on the row added: %d %d %s, now %d", sets, set_row, er[10].text, gui_vlist_get(w));
        redraw_all(win);
        CHECK(!beyond, "the new row's cells asked for");

        /* Del: refused, then done */
        gui_vlist_set(w, 2);
        press_key(win, GUI_K_DOWN, 0, GLOS_MOD_SHIFT);
        del_no = 1;
        press_key(win, GUI_K_DEL, 0, 0);
        CHECK(dels == 1 && del_n == 2 && nrows == 11 && gui_vlist_get(w) == 3, "Del refused: %d %d", dels, nrows);
        CHECK((del_ids[0] == 3 && del_ids[1] == 4) || (del_ids[0] == 4 && del_ids[1] == 3), "Del's ids %lu %lu",
              del_ids[0], del_ids[1]);

        /* Ctrl+C: rows 2 and 3 (ids 3, 4), the hidden column left out */
        press_key(win, 0x2E, 3, GLOS_MOD_CTRL);
        clip = gui_clip_get(&n);
        CHECK(clip && !strcmp(clip, "t2\t2.00\tNo\tA\t000-002\r\nt3\t3.00\tNo\tA\t000-003\r\n"), "Ctrl+C: %s",
              clip ? clip : "(nothing)");
        free(clip);
        del_no = 0;
        press_key(win, GUI_K_DEL, 0, 0);
        CHECK(dels == 2 && nrows == 9 && er[2].id == 5 && gui_vlist_get(w) == 3 && gui_vlist_chosen(w, NULL, 0) == 1,
              "Del: %d rows, current %d, %d chosen", nrows, gui_vlist_get(w), gui_vlist_chosen(w, NULL, 0));
        gui_close(win);
    }
    /* ==== G4: a list made a grid (gui_vlist_grid) edited as a list's names are (no GUI_GRID_CELLS), its icon views,
       a slow second press, a column shown and hidden, an empty cell, a drop's place */
    {
        struct gui_column ec[6];
        struct gui_grid_model em;
        struct gui_model lm;
        struct gui_widget *ed;
        struct gui_ev ev;
        struct gfx_rect lr;
        int k, y0;
        for (i = 0; i < EROWS; i++) {
            memset(&er[i], 0, sizeof er[i]);
            er[i].id = (unsigned long)i + 1;
            snprintf(er[i].text, sizeof er[i].text, "t%d", i);
            snprintf(er[i].code, sizeof er[i].code, "%06d", i);
            er[i].num = i * 100;
        }
        nrows = 20, flip = 0, sets = 0, changes = 0;
        memset(ec, 0, sizeof ec);
        for (i = 0; i < 6; i++)
            ec[i].size = sizeof ec[i], ec[i].head = "E", ec[i].width = 50, ec[i].flags = GUI_COL_EDIT;
        ec[1].kind = GUI_CELL_NUMBER, ec[1].decimals = 2;
        ec[2].kind = GUI_CELL_CHECK;
        ec[3].kind = GUI_CELL_CHOICE, ec[3].items = abc;
        ec[4].tmpl = "000-000";
        ec[5].flags = 0;                        /* (not editable: "fixed") */
        memset(&em, 0, sizeof em);
        em.size = sizeof em;
        em.count = e_count, em.id = e_id, em.cell = e_cell, em.set = e_set, em.find = e_find;
        memset(&lm, 0, sizeof lm);
        lm.count = e_count, lm.row = l_row, lm.find = e_find;
        win = gui_window("names", 420, 260, 0);
        w = gui_vlist(win->root, 1, NULL, NULL, &lm);
        gui_grow(w, 1);
        CHECK(gui_vlist_grid(w, ec, 6, &em) == 0, "gui_vlist_grid");
        gui_on(w, on_edit, 0);
        gui_grid_flags(w, GUI_GRID_SLOW);
        gui_show(win, 1);
        redraw_all(win);
        gui_focus(w);
        gui_vlist_set(w, 3);
        y0 = w->r.y + 1 + GUI_ROW_H + 3;

        /* F2: the text chosen whole, typing takes its place; Enter commits and stays on the row */
        press_key(win, 0x3C, 0, 0);
        ed = win->focus;
        CHECK(ed != w && !strcmp(gui_get_text(ed), "t3"), "F2 without the current cell: an edit");
        typing(win, "new");
        CHECK(!strcmp(gui_get_text(ed), "new"), "the text chosen whole, replaced: %s", gui_get_text(ed));
        press_key(win, GUI_K_ENTER, 13, 0);
        CHECK(sets == 1 && !strcmp(er[3].text, "new") && win->focus == w && gui_vlist_get(w) == 3,
              "Enter: set, the row kept (%d)", gui_vlist_get(w));

        /* Tab: on along the row, an editor in the next editable cell; a check's cell framed, Space turns it, a
           modifier key alone doesn't end it; past the last editable one, the row */
        press_key(win, 0x3C, 0, 0);
        press_key(win, GUI_K_TAB, 9, 0);
        CHECK(win->focus != w && !strcmp(gui_get_text(win->focus), "3.00") && gui_grid_cell(w, &row, &col) == 0
              && col == 1, "Tab: the number's editor (%d)", col);
        press_key(win, GUI_K_TAB, 9, GLOS_MOD_SHIFT);
        CHECK(win->focus != w && !strcmp(gui_get_text(win->focus), "new") && gui_grid_cell(w, &row, &col) == 0
              && col == 0, "Shift+Tab: back to the name (%d)", col);
        press_key(win, GUI_K_TAB, 9, 0);
        press_key(win, GUI_K_TAB, 9, 0);
        CHECK(win->focus == w && gui_grid_cell(w, &row, &col) == 0 && col == 2, "Tab: a check's cell (%d)", col);
        redraw_all(win);
        CHECK(pixel(win, w->r.x + 1 + 100 + 3, y0 + 3 * GUI_ROW_H + 3) == GUI_ROLE(GLOS_ROLE_FIELD),
              "the check's cell framed: %06X", pixel(win, w->r.x + 1 + 100 + 3, y0 + 3 * GUI_ROW_H + 3));
        press_key(win, 0x2A, 0, 0);             /* (Shift, alone) */
        k = er[3].on;
        press_key(win, GUI_K_SPACE, ' ', 0);
        CHECK(er[3].on == !k && gui_grid_cell(w, &row, &col) == 0 && col == 2, "Space turned it");
        press_key(win, GUI_K_TAB, 9, GLOS_MOD_SHIFT);
        CHECK(win->focus != w && !strcmp(gui_get_text(win->focus), "3.00"), "Shift+Tab: the number's editor again");
        press_key(win, GUI_K_ESC, 27, 0);
        CHECK(win->focus == w, "Esc: the row");
        press_key(win, GUI_K_ESC, 27, 0);
        redraw_all(win);
        CHECK(pixel(win, w->r.x + 1 + 100 + 3, y0 + 3 * GUI_ROW_H + 3) == GUI_ROLE(GLOS_ROLE_CHOSEN),
              "no cell framed: %06X", pixel(win, w->r.x + 1 + 100 + 3, y0 + 3 * GUI_ROW_H + 3));

        /* an empty cell: not editable, nothing drawn */
        nrows = 20;
        er[5].num = 777;
        CHECK(gui_grid_edit(w, 5, 1) == 0, "a number edited");
        press_key(win, GUI_K_ESC, 27, 0);
        empty_row = 5;
        CHECK(gui_grid_edit(w, 5, 1) == -1 && gui_grid_edit(w, 5, 2) == -1, "an empty cell not edited");
        gui_vlist_set(w, 0);
        redraw_all(win);
        CHECK(pixel(win, w->r.x + 1 + 50 + 25, y0 + 5 * GUI_ROW_H + GUI_ROW_H / 2) == GUI_ROLE(GLOS_ROLE_FIELD)
              && pixel(win, w->r.x + 1 + 100 + 25, y0 + 5 * GUI_ROW_H + GUI_ROW_H / 2) == GUI_ROLE(GLOS_ROLE_FIELD),
              "an empty cell drawn as nothing");
        empty_row = -1;

        /* a column hidden and shown again after the grid was made */
        gui_grid_go(w, 2, 1);
        gui_grid_show(w, 1, 0);
        CHECK(gui_grid_cell(w, &row, &col) == 0 && col == 0 && gui_grid_edit(w, 2, 1) == -1,
              "hidden: the current column moved off it (%d), not edited", col);
        reset();
        redraw_all(win);
        CHECK(!colseen[1], "hidden: not asked for");
        gui_grid_show(w, 1, 1);
        redraw_all(win);
        CHECK(colseen[1] && gui_grid_edit(w, 2, 1) == 0, "shown again");
        press_key(win, GUI_K_ESC, 27, 0);

        /* a drag over it: the drop's place, a line at the row's edge */
        memset(&ev, 0, sizeof ev);
        ev.type = GUI_EV_DRAG, ev.x = w->r.x + 40, ev.y = y0 + 4 * GUI_ROW_H + 2;
        gui_event_to(w, &ev);
        redraw_all(win);
        CHECK(pixel(win, w->r.x + 40, y0 + 4 * GUI_ROW_H - 1) == GUI_ROLE(GLOS_ROLE_MARK), "the drop's place: %06X",
              pixel(win, w->r.x + 40, y0 + 4 * GUI_ROW_H - 1));
        ev.type = GUI_EV_DRAG_LEAVE;
        gui_event_to(w, &ev);
        redraw_all(win);
        CHECK(pixel(win, w->r.x + 40, y0 + 4 * GUI_ROW_H - 1) != GUI_ROLE(GLOS_ROLE_MARK), "the drag gone");

        /* a slow second press on the row chosen alone: the edit, once a double click's time has gone by */
        gui_vlist_set(w, 6);
        k = sets;
        memset(&ev, 0, sizeof ev);
        ev.type = GUI_EV_PRESS, ev.x = w->r.x + 20, ev.y = y0 + 6 * GUI_ROW_H + 3, ev.button = 1, ev.buttons = 1;
        ev.clicks = 1;
        gui_event_to(w, &ev);
        ev.type = GUI_EV_RELEASE, ev.buttons = 0;
        gui_event_to(w, &ev);
        CHECK(win->focus == w, "a slow second press: not at once");
        gui_step(gui_dblclick_ms() + 50);
        CHECK(win->focus != w && !strcmp(gui_get_text(win->focus), "t6"), "a slow second press: the edit");
        press_key(win, GUI_K_ESC, 27, 0);
        ev.type = GUI_EV_PRESS, ev.buttons = 1;  /* (a double click: no edit) */
        gui_event_to(w, &ev);
        ev.type = GUI_EV_RELEASE, ev.buttons = 0;
        gui_event_to(w, &ev);
        ev.type = GUI_EV_PRESS, ev.buttons = 1, ev.clicks = 2;
        gui_event_to(w, &ev);
        ev.type = GUI_EV_RELEASE, ev.buttons = 0;
        gui_event_to(w, &ev);
        gui_step(gui_dblclick_ms() + 50);
        CHECK(win->focus == w, "a double click: no edit");
        ev.clicks = 1;                          /* (a press on another row: chosen, no edit) */
        ev.type = GUI_EV_PRESS, ev.buttons = 1, ev.y = y0 + 8 * GUI_ROW_H + 3;
        gui_event_to(w, &ev);
        ev.type = GUI_EV_RELEASE, ev.buttons = 0;
        gui_event_to(w, &ev);
        gui_step(gui_dblclick_ms() + 50);
        CHECK(win->focus == w && gui_vlist_get(w) == 8, "a first press: chosen, no edit");

        /* an icon view: the names (column 0) edited over each icon's name; the view changed commits it */
        gui_vlist_view(w, GUI_VIEW_ICONS);
        redraw_all(win);
        CHECK(gui_grid_edit(w, 8, 1) == -1, "an icon view: only the names");
        CHECK(gui_grid_edit(w, 8, 0) == 0 && (ed = win->focus) != w && !strcmp(gui_get_text(ed), "t8"),
              "an icon view: the name's edit");
        redraw_all(win);
        CHECK(gui_vl_label(w, 8, &lr) && ed->r.x >= lr.x && ed->r.y >= lr.y && ed->r.x + ed->r.w <= lr.x + lr.w
              && ed->r.y + ed->r.h <= lr.y + lr.h && ed->r.w >= lr.w - 2 && ed->r.h >= lr.h - 2,   /* (its frame
                                                   round it: S2's line) */
              "over its name: %d,%d %dx%d (%d,%d %dx%d)", ed->r.x, ed->r.y, ed->r.w, ed->r.h, lr.x, lr.y, lr.w, lr.h);
        typing(win, "icon");
        gui_vlist_view(w, GUI_VIEW_DETAIL);
        CHECK(!strcmp(er[8].text, "icon") && win->focus == w, "the view changed: committed (%s)", er[8].text);
        gui_close(win);
    }

    if (fails) {
        printf("grid_test: %d failed\n", fails);
        return 1;
    }
    printf("grid_test: ok\n");
    return 0;
}
