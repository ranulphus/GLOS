/* owner_test.c - owner-drawn items (make host-test; docs/v1/toolkit-parity-plan.md 6, step S5): gui_owner_draw refused
 * for a widget with no items, taken for a list, a grid, a combo box, a choice and tabs. A virtual list of rows each its
 * own height (GUI_OWN_VARIABLE): the rows on the screen drawn (no row between them and the last screen measured), each
 * at the sum of the heights before
 * it, the chosen row's ground the toolkit's and the focus's state on the current one; Down, End and Home scroll by the
 * heights (the current row whole on the screen), PgDn moves by the rows that fit, a press finds its row by them, and
 * the scroll bar's page is the rows that end the list. A hook that draws nothing (0) gets the toolkit's content; one
 * that adds to it calls gui_item_default; with GUI_OWN_ALL the toolkit draws no ground. One height for every row (no
 * GUI_OWN_VARIABLE): measured once (index -1). A grid's GUI_COL_OWN column alone told, part CELL with its column and
 * state, still edited by F2. A choice measured wider by its measure, its box told its item; tabs' titles their width;
 * a menu's items their heights (the pop-up's height their sum), its separator not told; a combo box's dropped list as
 * tall as its items. Hooks taken away: the toolkit's rows again. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "../../sdk/gui/guiint.h"

void glosshim_unit(int bpp);

static int fails;

#define CHECK(c, ...) do { if (!(c)) { printf("owner_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

#define ROWS 40
#define PAINT 0x00CC66u                         /* (the hooks' own colour, of the palette's cube) */

static int heights(int row) { return 12 + (row % 5) * 6; }      /* 12, 18, 24, 30, 36 ... */

/* What the hooks were told. */
static int drawn[ROWS], measured[ROWS], measured_once, draws, nmeasures, part_seen, ret0;
static struct gfx_rect rect[ROWS];
static unsigned state[ROWS];

static void reset(void)
{
    memset(drawn, 0, sizeof drawn);
    memset(measured, 0, sizeof measured);
    memset(rect, 0, sizeof rect);
    memset(state, 0, sizeof state);
    measured_once = draws = nmeasures = part_seen = 0;
}

static int v_count(void *ctx) { (void)ctx; return ROWS; }

static void v_row(void *ctx, int row, struct gui_vrow *out)
{
    static char t[16];
    (void)ctx;
    snprintf(t, sizeof t, "Row %d", row);
    out->cell[0] = t;
    out->id = (unsigned long)row + 1;
}

static int v_find(void *ctx, unsigned long id) { (void)ctx; return id >= 1 && id <= ROWS ? (int)id - 1 : -1; }

static int v_draw(struct gui_item *it)
{
    draws++;
    part_seen = it->part;
    if (it->index >= 0 && it->index < ROWS) {
        drawn[it->index]++;
        rect[it->index] = it->r;
        state[it->index] = it->state;
    }
    if (ret0 && it->index % 2)                  /* (odd rows: the toolkit's own content) */
        return 0;
    gfx_fill(it->s, it->r.x + 2, it->r.y + 2, 6, 4, PAINT);
    return 1;
}

static void v_measure(struct gui_item *it)
{
    nmeasures++;
    if (it->index < 0) {
        measured_once++;
        it->height = 20;
        return;
    }
    if (it->index < ROWS)
        measured[it->index]++;
    it->height = heights(it->index);
}

static unsigned pixel(struct gui_window *win, int x, int y)
{
    return gfx_rgb(&win->back.fmt, gfx_get(&win->back, x, y));
}

static void redraw_all(struct gui_window *win)
{
    struct gfx_rect all = { 0, 0, win->w, win->h };
    reset();
    gui_damage_rect(win, &all);
    gui_step(0);
}

static void key_to(struct gui_widget *w, unsigned key)
{
    struct gui_ev e;
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_KEY, e.key = key;
    gui_event_to(w, &e);
}

static void press_at(struct gui_widget *w, int x, int y)
{
    struct gui_ev e;
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_PRESS, e.x = x, e.y = y, e.button = 1, e.buttons = 1, e.clicks = 1;
    gui_event_to(w, &e);
    e.type = GUI_EV_RELEASE, e.buttons = 0;
    gui_event_to(w, &e);
}

static int first_drawn(void)
{
    int i;
    for (i = 0; i < ROWS && !drawn[i]; i++)
        ;
    return i;
}

static int last_drawn(void)
{
    int i;
    for (i = ROWS - 1; i >= 0 && !drawn[i]; i--)
        ;
    return i;
}

/* ---- a grid: three columns, the second the app's */
static int g_count(void *ctx) { (void)ctx; return 5; }
static unsigned long g_id(void *ctx, int row) { (void)ctx; return (unsigned long)row + 1; }
static long long g_num[5] = { 10, 20, 30, 40, 50 };

static void g_cell(void *ctx, int row, int col, struct gui_cell *out)
{
    (void)ctx;
    if (col == 1)
        out->number = g_num[row];
    else
        out->text = "t";
}

static int g_set(void *ctx, int row, int col, const struct gui_cell *in, char *why, int room)
{
    (void)ctx, (void)why, (void)room;
    if (col == 1)
        g_num[row] = in->number;
    return 0;
}

static int cells_told, other_cols, cur_state, cell_col;

static int g_draw(struct gui_item *it)
{
    cells_told++;
    if (it->part != GUI_PART_CELL || it->col != 1)
        other_cols++;
    cell_col = it->col;
    if (it->state & GUI_IS_FOCUS)
        cur_state = it->index + 1;
    return 0;
}

/* ---- a choice, tabs, a menu, a combo box */
static int box_told, box_index, list_told, tab_told, menu_told, sep_told, combo_told;

static int c_draw(struct gui_item *it)
{
    if (it->part == GUI_PART_BOX)
        box_told++, box_index = it->index;
    if (it->part == GUI_PART_LIST && it->w && !strcmp(it->w->cls->name, "combo"))
        combo_told++;
    else if (it->part == GUI_PART_LIST)
        list_told++;
    if (it->part == GUI_PART_TAB)
        tab_told++;
    if (it->part == GUI_PART_MENU) {
        menu_told++;
        if (!it->text || !it->text[0])
            sep_told++;
    }
    return 0;
}

static void c_measure(struct gui_item *it)
{
    if (it->part == GUI_PART_TAB || it->part == GUI_PART_LIST)
        it->width += 40;
    if (it->part == GUI_PART_MENU || it->part == GUI_PART_LIST)
        it->height = it->index == 1 ? 40 : 20;
}

int main(void)
{
    static const struct gui_model vm = { v_count, v_row, v_find, NULL, NULL };
    struct gui_window *win, *pop;
    struct gui_widget *box, *w, *b, *grid, *choice, *tabs, *combo, *plain;
    struct gui_column cols[3];
    struct gui_grid_model gm;
    struct gui_menu *menu;
    char *argv[] = { "C:\\GLOS\\OWNER.EXE", NULL };
    int i, y, pw, ph, pw0, ph0, room, cur, top;

    glosshim_unit(32);
    if (gui_init(1, argv) != 0)
        return printf("owner_test: no gui_init\n"), 1;
    win = gui_window("owner", 400, 300, 0);
    box = gui_vbox(win->root, 4, 4);
    gui_grow(box, 1);

    /* ---- refusals */
    b = gui_button(box, "b", NULL, 0);
    CHECK(gui_owner_draw(b, 0, v_draw, NULL, NULL) == -1, "a button taken");
    CHECK(gui_owner_draw(NULL, 0, v_draw, NULL, NULL) == -1, "NULL taken");

    /* ---- a virtual list, each row its own height */
    w = gui_vlist(box, 1, NULL, NULL, &vm);
    gui_size(w, 200, 100);
    CHECK(gui_owner_draw(w, GUI_OWN_VARIABLE, v_draw, v_measure, NULL) == 0, "a virtual list refused");
    gui_show(win, 1);
    gui_focus(w);
    gui_vlist_set(w, 0);
    redraw_all(win);
    room = w->r.h - 2;
    CHECK(part_seen == GUI_PART_ROW, "the part: %d", part_seen);
    CHECK(first_drawn() == 0, "the first row drawn: %d", first_drawn());
    for (i = 0, y = w->r.y + 1; i < ROWS && drawn[i]; y += heights(i), i++)
        CHECK(rect[i].y == y && rect[i].h == heights(i) && rect[i].x == w->r.x + 1, "row %d at %d %d, not %d %d", i,
              rect[i].y, rect[i].h, y, heights(i));
    CHECK(y - heights(i - 1) < w->r.y + 1 + room && y >= w->r.y + 1 + room, "rows drawn to %d, room to %d", y,
          w->r.y + 1 + room);
    CHECK(!measured[i + 1] && !measured[ROWS / 2], "rows off the screen measured");
    CHECK(state[0] == (GUI_IS_CHOSEN | GUI_IS_FOCUS) && state[1] == 0, "states %X %X", state[0], state[1]);
    CHECK(pixel(win, rect[0].x + 20, rect[0].y + 1) == GUI_CHOSEN, "the chosen row's ground: %06X",
          pixel(win, rect[0].x + 20, rect[0].y + 1));
    CHECK(pixel(win, rect[1].x + 20, rect[1].y + 1) == GUI_FIELD, "a row's ground");
    CHECK(pixel(win, rect[1].x + 3, rect[1].y + 3) == PAINT, "the hook's drawing");

    for (i = 0; i < 6; i++)                     /* Down: the current row kept whole on the screen */
        key_to(w, GUI_K_DOWN);
    redraw_all(win);
    cur = gui_vlist_get(w);
    CHECK(cur == 6, "Down six times: %d", cur);
    CHECK(drawn[6] && rect[6].y + rect[6].h <= w->r.y + 1 + room, "the current row not whole: %d+%d", rect[6].y,
          rect[6].h);
    top = first_drawn();
    for (i = top, y = 0; i <= 6; i++)
        y += heights(i);
    CHECK(top > 0 && y <= room && y + heights(top - 1) > room, "scrolled to %d (rows to 6: %d of %d)", top, y, room);
    key_to(w, GUI_K_END);
    redraw_all(win);
    CHECK(gui_vlist_get(w) == ROWS - 1 && last_drawn() == ROWS - 1, "End: %d, drawn to %d", gui_vlist_get(w),
          last_drawn());
    CHECK(rect[ROWS - 1].y + rect[ROWS - 1].h <= w->r.y + 1 + room, "the last row whole");
    top = first_drawn();
    for (i = top, y = 0; i < ROWS; i++)
        y += heights(i);
    CHECK(y <= room && y + heights(top - 1) > room, "End's first row %d: %d of %d", top, y, room);
    key_to(w, GUI_K_HOME);
    redraw_all(win);
    CHECK(gui_vlist_get(w) == 0 && first_drawn() == 0, "Home");
    key_to(w, GUI_K_PGDN);
    cur = gui_vlist_get(w);
    CHECK(cur >= 2 && cur <= 5, "PgDn by the rows that fit: %d", cur);
    key_to(w, GUI_K_HOME);
    redraw_all(win);
    press_at(w, w->r.x + 30, rect[3].y + rect[3].h - 2);       /* (row 3 by its height, not the toolkit's) */
    CHECK(gui_vlist_get(w) == 3, "a press on row 3: %d", gui_vlist_get(w));

    /* ---- the toolkit's content where the hook draws nothing; gui_item_default; GUI_OWN_ALL */
    ret0 = 1;
    redraw_all(win);
    CHECK(pixel(win, rect[1].x + 3, rect[1].y + 3) != PAINT && pixel(win, rect[2].x + 3, rect[2].y + 3) == PAINT,
          "odd rows the toolkit's");
    ret0 = 0;
    gui_owner_draw(w, GUI_OWN_VARIABLE | GUI_OWN_ALL, v_draw, v_measure, NULL);
    redraw_all(win);
    CHECK(pixel(win, rect[3].x + 20, rect[3].y + 1) == GUI_FIELD, "GUI_OWN_ALL: a ground drawn: %06X",
          pixel(win, rect[3].x + 20, rect[3].y + 1));

    /* ---- one height for every row: measured once */
    gui_owner_draw(w, 0, v_draw, v_measure, NULL);
    redraw_all(win);
    CHECK(measured_once >= 1 && measured_once == nmeasures, "measured once: %d of %d", measured_once, nmeasures);
    CHECK(rect[first_drawn()].h == 20 && rect[first_drawn() + 1].y == rect[first_drawn()].y + 20, "rows of 20");

    /* ---- taken away: the toolkit's rows */
    gui_owner_draw(w, 0, NULL, NULL, NULL);
    redraw_all(win);
    CHECK(draws == 0 && !w->ext->own, "hooks taken away still told");
    gui_vlist_set(w, 0);

    /* ---- a plain list beside it, as it was */
    plain = gui_list(box, 1, NULL, NULL);
    CHECK(gui_owner_draw(plain, 0, v_draw, NULL, NULL) == 0, "gui_list refused");
    gui_owner_draw(plain, 0, NULL, NULL, NULL);
    gui_remove(plain);
    gui_remove(w);

    /* ---- a grid: its GUI_COL_OWN column alone */
    memset(cols, 0, sizeof cols);
    for (i = 0; i < 3; i++)
        cols[i].size = sizeof cols[i], cols[i].head = "C", cols[i].width = 60, cols[i].kind = GUI_CELL_TEXT;
    cols[1].kind = GUI_CELL_NUMBER, cols[1].flags = GUI_COL_OWN | GUI_COL_EDIT;
    memset(&gm, 0, sizeof gm);
    gm.size = sizeof gm, gm.count = g_count, gm.id = g_id, gm.cell = g_cell, gm.set = g_set;
    grid = gui_grid(box, cols, 3, &gm);
    gui_size(grid, 0, 110);
    gui_grid_flags(grid, GUI_GRID_CELLS);
    CHECK(gui_owner_draw(grid, 0, g_draw, NULL, NULL) == 0, "a grid refused");
    gui_focus(grid);
    gui_grid_go(grid, 2, 1);
    redraw_all(win);
    CHECK(cells_told == 5 && !other_cols && cell_col == 1, "cells told %d, others %d", cells_told, other_cols);
    CHECK(cur_state == 3, "the current cell's focus: row %d", cur_state - 1);
    CHECK(gui_grid_edit(grid, 2, 1) == 0, "an owned cell not edited");
    gui_remove(grid);

    /* ---- a choice: wider by its measure, its box told its item */
    choice = gui_choice(box, 1);
    gui_choice_add(choice, "One");
    gui_choice_add(choice, "Two");
    gui_measure(choice, &pw0, &ph0);
    CHECK(gui_owner_draw(choice, GUI_OWN_VARIABLE, c_draw, c_measure, NULL) == 0, "a choice refused");
    gui_measure(choice, &pw, &ph);
    CHECK(pw == pw0 + 40 && ph == ph0, "the choice measured %dx%d, was %dx%d", pw, ph, pw0, ph0);
    gui_set_value(choice, 1);
    redraw_all(win);
    CHECK(box_told == 1 && box_index == 1, "the box told %d, its item %d", box_told, box_index);

    /* ---- tabs: their titles' widths */
    tabs = gui_tabs(box);
    gui_tab(tabs, "A");
    gui_tab(tabs, "B");
    gui_measure(tabs, &pw0, &ph0);
    gui_owner_draw(tabs, GUI_OWN_VARIABLE, c_draw, c_measure, NULL);
    gui_measure(tabs, &pw, &ph);
    CHECK(pw >= pw0 + 40, "tabs measured %d, were %d", pw, pw0);
    redraw_all(win);
    CHECK(tab_told == 2, "titles told: %d", tab_told);

    /* ---- a menu: its items' heights, its separator the toolkit's */
    menu = gui_menu_new();
    gui_menu_item(menu, "&First", 1, NULL);
    gui_menu_item(menu, "&Second", 2, NULL);
    gui_menu_sep(menu);
    gui_menu_item(menu, "&Third", 3, NULL);
    CHECK(gui_menu_owner_draw(menu, GUI_OWN_VARIABLE, c_draw, c_measure, NULL) == 0, "a menu refused");
    gui_popup_menu(win, menu, 10, 10);
    pop = gui_menu_popup_of(win);
    CHECK(pop && pop->h == 4 + 20 + 40 + 7 + 20, "the menu %d high", pop ? pop->h : -1);
    if (pop) {
        menu_told = sep_told = 0;
        redraw_all(pop);
        CHECK(menu_told == 3 && !sep_told, "menu items told %d (separators %d)", menu_told, sep_told);
    }
    gui_popdown_all();
    gui_step(0);
    gui_menu_free(menu);

    /* ---- a combo box's dropped list */
    combo = gui_combo(box, 8);
    gui_combo_add(combo, "red");
    gui_combo_add(combo, "green");
    gui_combo_add(combo, "blue");
    CHECK(gui_owner_draw(combo, GUI_OWN_VARIABLE, c_draw, c_measure, NULL) == 0, "a combo box refused");
    redraw_all(win);
    gui_focus(combo);
    key_to(combo, GUI_K_F4);
    gui_step(0);
    CHECK(combo_told == 3, "the dropped list's items told: %d", combo_told);

    gui_close(win);
    if (fails)
        return printf("owner_test: %d failed\n", fails), 1;
    printf("owner_test: ok\n");
    return 0;
}
