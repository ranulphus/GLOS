/* Controls' Grids page (docs/v1/toolkit-parity-plan.md 2, steps G1-G3; WinForms' DataGridView in its virtual mode):
 * a grid of ten thousand rows that keeps none, thirteen columns across, the first three frozen while the other ten
 * scroll under a bar across; sorted by its first column (the app's doing). The page's code between its marks is what
 * the page shows (tools/mksnips.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"

/* CONTROLS: grid */
/* A times table of ten thousand rows: the grid keeps no cells, its model says what is in those on the screen. */
static int table_down;                          /* sorted by Row, downward */

static int table_count(void *ctx) { (void)ctx; return 10000; }

static int table_n(int row) { return table_down ? 10000 - row : row + 1; }     /* the row's number */

static unsigned long table_id(void *ctx, int row) { (void)ctx; return (unsigned long)table_n(row); }

static int table_find(void *ctx, unsigned long id)
{
    (void)ctx;
    return id >= 1 && id <= 10000 ? (table_down ? 10000 - (int)id : (int)id - 1) : -1;
}

static void table_cell(void *ctx, int row, int col, struct gui_cell *out)
{
    static char text[13][24];                   /* (the model's to keep until it is next asked) */
    long long n = table_n(row);
    (void)ctx;
    if (col == 1)
        snprintf(text[col], sizeof text[col], "%04Xh", (unsigned)n);
    else
        snprintf(text[col], sizeof text[col], "%lld", col == 0 ? n : col == 2 ? n * n : n * col);
    out->text = text[col];
    if (col == 0 && n % 100 == 0)
        out->rgb = GUI_STYLE_ROLE(GLOS_ROLE_LINK);     /* (a cell's own colour: a role's, or GUI_CELL_RGB) */
}

static void table_on(struct gui_widget *w, int what)
{
    char t[32];
    int row, col, down;
    if (what == GUI_ON_SORT) {                  /* the Row head pressed: sorted again, the current row kept */
        gui_vlist_sort(w, &col, &down);
        table_down = down;
        gui_vlist_changed(w);
    }
    gui_grid_cell(w, &row, &col);
    snprintf(t, sizeof t, "%d,%d", row, col);
    page_told(w, what, t);
}

void page_grid(void)
{
    static const char *const heads[13] = { GUI_N("Row"), GUI_N("Hex"), GUI_N("Square"), "\xC3\x97" " 3",
        "\xC3\x97" " 4", "\xC3\x97" " 5", "\xC3\x97" " 6", "\xC3\x97" " 7", "\xC3\x97" " 8", "\xC3\x97" " 9",
        "\xC3\x97" " 10", "\xC3\x97" " 11", "\xC3\x97" " 12" };
    struct gui_column cols[13];
    struct gui_grid_model m;
    struct gui_widget *live = page_new("grid", GUI_N("Grids"), "app-calc", 1);
    struct gui_widget *w;
    int i;

    memset(cols, 0, sizeof cols);               /* (each column's size first: the toolkit steps by it) */
    for (i = 0; i < 13; i++) {
        cols[i].size = sizeof cols[i];
        cols[i].head = heads[i];
        cols[i].kind = GUI_CELL_TEXT;
        cols[i].width = i == 2 ? 80 : 56;
        cols[i].flags = GUI_COL_RIGHT;
    }
    cols[0].flags |= GUI_COL_SORT;              /* (a press on its head: GUI_ON_SORT) */
    memset(&m, 0, sizeof m);
    m.size = sizeof m;
    m.count = table_count, m.id = table_id, m.cell = table_cell, m.find = table_find;
    w = page_add(gui_grid(live, cols, 13, &m), GUI_N("Times table"));
    gui_grid_flags(w, GUI_GRID_CELLS | GUI_GRID_LINES);        /* (the current cell; lines between) */
    gui_grid_frozen(w, 3);                      /* (Row, Hex and Square stay; the ten scroll across) */
    gui_vlist_multi(w, 1);
    gui_size(w, 0, 140);
    gui_on(w, table_on, 0);
}
/* CONTROLS: end */
