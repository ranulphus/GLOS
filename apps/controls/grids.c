/* Controls' Grids page (docs/v1/toolkit-parity-plan.md 2, steps G1-G3; WinForms' DataGridView in its virtual mode):
 * a grid of parts whose cells are edited in place, a column of each kind (a text with a template, a text, a number, a
 * number with two places, a check, a choice, a date, a time, a note), the model's set refusing what it won't take
 * (the editor stays, the reason its mark) and marking a cell it finds wrong; a new row at its end (the model's add),
 * Del (its del, which asks first), Ctrl+C. Then a times table of ten thousand rows that keeps none, thirteen columns
 * across, the first three frozen while the other ten scroll under a bar across, sorted by its first column (the
 * app's doing); how many cells it was asked for; the clipboard said. The page's code between its marks is what the
 * page shows (tools/mksnips.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"

/* CONTROLS: grid */
/* The parts: the app's rows, which the grid asks for and gives back edited (its model's cell and set). */
struct part {
    unsigned long id;
    char code[8], name[24], note[32];
    long long qty, price;               /* (price in cents: its column has two places) */
    int stock, colour, added, at;
};
static struct part parts[32] = {
    { 1, "AB0012", "Bolt", "", 120, 25, 1, 3, 20261201, 93000 },
    { 2, "AB0013", "Nut", "", 300, 10, 1, 3, 20261201, 93500 },
    { 3, "CD0100", "Washer", "Discontinued", 0, 5, 1, 1, 20260514, 141500 },
    { 4, "EF2201", "Hinge", "", 12, 450, 1, 2, 20261110, 80000 },
    { 5, "GH0007", "Spring", "", 0, 75, 0, 0, 20261212, 170000 },
};
static int nparts = 5;
static unsigned long next_part = 6;
static const char *const colours[] = { GUI_N("Red"), GUI_N("Green"), GUI_N("Blue"), GUI_N("Black"), NULL };

static int parts_count(void *ctx) { (void)ctx; return nparts; }
static unsigned long parts_id(void *ctx, int row) { (void)ctx; return parts[row].id; }

static void parts_cell(void *ctx, int row, int col, struct gui_cell *out)
{
    const struct part *p = &parts[row];
    (void)ctx;
    switch (col) {
    case 0: out->text = p->code; break;         /* (the value: the template shows it AB-0012) */
    case 1: out->text = p->name; break;
    case 2:
        out->number = p->qty;
        if (p->stock && !p->qty) {              /* (the model's own mark: a cell it finds wrong) */
            out->flags = GUI_CELL_ERROR;
            out->why = GUI_T("In stock, but none counted");
        }
        break;
    case 3: out->number = p->price; break;
    case 4: out->on = p->stock; break;
    case 5: out->item = p->colour; break;
    case 6: out->date = p->added; break;
    case 7: out->time = p->at; break;
    default:
        out->text = p->note;
        if (!strcmp(p->note, "Discontinued"))
            out->flags = GUI_CELL_LOCKED;       /* (not to be edited, in an editable column) */
    }
}

static int parts_set(void *ctx, int row, int col, const struct gui_cell *in, char *why, int room)
{
    struct part *p = &parts[row];
    int i;
    (void)ctx;
    switch (col) {
    case 0:
        for (i = 0; i < nparts; i++)
            if (i != row && !strcmp(parts[i].code, in->text)) {
                snprintf(why, (size_t)room, GUI_T("%s has that code"), parts[i].name);
                return -1;                      /* (refused: the editor stays, the reason its mark) */
            }
        snprintf(p->code, sizeof p->code, "%s", in->text);
        break;
    case 1:
        if (!in->text[0]) {
            snprintf(why, (size_t)room, "%s", GUI_T("A name, please"));
            return -1;
        }
        snprintf(p->name, sizeof p->name, "%s", in->text);
        break;
    case 2: p->qty = in->number; break;
    case 3: p->price = in->number; break;
    case 4: p->stock = in->on; break;
    case 5: p->colour = in->item; break;
    case 6: p->added = in->date; break;
    case 7: p->at = in->time; break;
    default: snprintf(p->note, sizeof p->note, "%s", in->text);
    }
    return 0;
}

static int parts_find(void *ctx, unsigned long id)
{
    int i;
    (void)ctx;
    for (i = 0; i < nparts; i++)
        if (parts[i].id == id)
            return i;
    return -1;
}

static int parts_add(void *ctx, int at)         /* the new row edited: an empty part first */
{
    struct part *p = &parts[nparts];
    (void)ctx, (void)at;
    if (nparts == (int)(sizeof parts / sizeof *parts))
        return -1;
    memset(p, 0, sizeof *p);
    p->id = next_part++;
    p->added = controls_today > 0 ? controls_today : 20261214;
    return nparts++;                            /* (its place: at the end) */
}

static int parts_del(void *ctx, const unsigned long *ids, int n)       /* Del: the user asked first */
{
    char q[64];
    int i, k, kept = 0;
    (void)ctx;
    snprintf(q, sizeof q, n == 1 ? GUI_T("Delete %d part?") : GUI_T("Delete %d parts?"), n);
    if (gui_message(controls_win, GUI_T("Delete Parts"), q, GUI_MB_YESNO) != GUI_YES)
        return -1;
    for (i = 0; i < nparts; i++) {
        for (k = 0; k < n && ids[k] != parts[i].id; k++)
            ;
        if (k == n)
            parts[kept++] = parts[i];
    }
    nparts = kept;
    controls_say("Parts deleted %d", n);
    return 0;
}

static void parts_on(struct gui_widget *w, int what)
{
    char t[32];
    int row, col;
    gui_grid_cell(w, &row, &col);               /* (GUI_ON_CHANGE: the cell changed) */
    snprintf(t, sizeof t, "%d,%d", row, col);
    page_told(w, what, t);
}

static void parts_grid(struct gui_widget *live)
{
    static const struct gui_column cols[9] = {  /* (each column's size first: the toolkit steps by it) */
        { sizeof(struct gui_column), GUI_N("Code"), GUI_CELL_TEXT, 66, GUI_COL_EDIT, 0, 0, 0, NULL, ">LL-0000" },
        { sizeof(struct gui_column), GUI_N("Name"), GUI_CELL_TEXT, 70, GUI_COL_EDIT, 0, 0, 0, NULL, NULL },
        { sizeof(struct gui_column), GUI_N("Qty"), GUI_CELL_NUMBER, 44, GUI_COL_EDIT | GUI_COL_RIGHT, 0, 9999, 0,
          NULL, NULL },
        { sizeof(struct gui_column), GUI_N("Price"), GUI_CELL_NUMBER, 60, GUI_COL_EDIT | GUI_COL_RIGHT, 0, 999999, 2,
          NULL, NULL },
        { sizeof(struct gui_column), GUI_N("Stock"), GUI_CELL_CHECK, 44, GUI_COL_EDIT, 0, 0, 0, NULL, NULL },
        { sizeof(struct gui_column), GUI_N("Colour"), GUI_CELL_CHOICE, 60, GUI_COL_EDIT, 0, 0, 0, colours, NULL },
        { sizeof(struct gui_column), GUI_N("Added"), GUI_CELL_DATE, 92, GUI_COL_EDIT, 0, 0, 0, NULL, NULL },
        { sizeof(struct gui_column), GUI_N("At"), GUI_CELL_TIME, 56, GUI_COL_EDIT, 0, 0, 0, NULL, NULL },
        { sizeof(struct gui_column), GUI_N("Note"), GUI_CELL_TEXT, 110, GUI_COL_EDIT, 0, 0, 0, NULL, NULL } };
    struct gui_grid_model m;
    struct gui_widget *w;

    memset(&m, 0, sizeof m);
    m.size = sizeof m;
    m.count = parts_count, m.id = parts_id, m.cell = parts_cell, m.set = parts_set, m.find = parts_find;
    m.add = parts_add, m.del = parts_del;
    w = page_add(gui_grid(live, cols, 9, &m), GUI_N("Parts"));
    gui_grid_flags(w, GUI_GRID_CELLS | GUI_GRID_LINES | GUI_GRID_ADD | GUI_GRID_DELETE);
    gui_vlist_multi(w, 1);                      /* (Shift and Ctrl choose more: Del and Ctrl+C take them all) */
    gui_grid_frozen(w, 1);                      /* (the code stays as the rest scroll across) */
    gui_size(w, 0, 136);
    gui_on(w, parts_on, 0);
}

/* A times table of ten thousand rows: the grid keeps no cells, its model says what is in those on the screen. */
static int table_down;                          /* sorted by Row, downward */
static long table_asked;                        /* cells asked for since the last Cells Asked */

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
    table_asked++;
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

static void asked_on(struct gui_widget *w, int what)   /* how many cells the grid asked for: a few screens' */
{
    if (what != GUI_ON_CLICK)
        return;
    if (table_asked < 10000 * 13 / 10)
        controls_say("TimesTable asked for a few screens of cells, not the table");
    else
        controls_say("TimesTable asked for %ld cells!", table_asked);
    controls_status(GUI_T("%ld cells asked for"), table_asked);
    table_asked = 0;
    (void)w;
}

static void clip_on(struct gui_widget *w, int what)    /* the clipboard said (Ctrl+C's rows: a tab between cells) */
{
    size_t n = 0, i;
    char *t = what == GUI_ON_CLICK ? gui_clip_get(&n) : NULL, line[400];
    int k = 0;
    for (i = 0; t && i < n && k < (int)sizeof line - 4; i++)
        if (t[i] == '\t')
            k += snprintf(line + k, sizeof line - (size_t)k, " | ");
        else if (t[i] == '\n')
            k += snprintf(line + k, sizeof line - (size_t)k, " / ");
        else if (t[i] != '\r')
            line[k++] = t[i];
    while (k > 0 && (line[k - 1] == ' ' || line[k - 1] == '/'))
        k--;                                    /* (the last line's end) */
    line[k] = 0;
    if (t)
        controls_say("clipboard %s", line);
    free(t);
    (void)w;
}

void page_grid(void)
{
    static const char *const heads[13] = { GUI_N("Row"), GUI_N("Hex"), GUI_N("Square"), "\xC3\x97" " 3",
        "\xC3\x97" " 4", "\xC3\x97" " 5", "\xC3\x97" " 6", "\xC3\x97" " 7", "\xC3\x97" " 8", "\xC3\x97" " 9",
        "\xC3\x97" " 10", "\xC3\x97" " 11", "\xC3\x97" " 12" };
    struct gui_column cols[13];
    struct gui_grid_model m;
    struct gui_widget *live = page_new("grid", GUI_N("Grids"), "app-calc", 1);
    struct gui_widget *w, *row;
    int i;

    parts_grid(live);
    memset(cols, 0, sizeof cols);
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
    row = gui_hbox(live, 6, 0);
    gui_button(row, GUI_T("Cells As&ked"), asked_on, 0);
    gui_button(row, GUI_T("Show the C&lipboard"), clip_on, 0);
}
/* CONTROLS: end */
