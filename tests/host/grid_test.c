/* grid_test.c - the grid (make host-test; docs/v1/toolkit-parity-plan.md 2, steps G1-G3): its model's calls. Ten
 * thousand rows of twenty columns, one hidden: drawn, only the rows on show and the columns on show are asked for
 * (the hidden one never; columns past eight as any other); the first two frozen and asked for wherever the rest are
 * scrolled; End along the current row scrolls across to the last column (the first scrolled ones no longer asked);
 * without GUI_GRID_CELLS, Right scrolls across a column. gui_grid_go makes a far cell the current one and shows it;
 * gui_vlist_columns and _set_columns keep twenty columns' order and widths; a press on a sorting head asks the app
 * (GUI_ON_SORT, the model's column); a model or columns without their size are refused, and gui_vlist_grid takes only
 * a plain virtual list (a plain one keeps its class). */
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

    glosshim_unit(16);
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
    if (fails) {
        printf("grid_test: %d failed\n", fails);
        return 1;
    }
    printf("grid_test: ok\n");
    return 0;
}
