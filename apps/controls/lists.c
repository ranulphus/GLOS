/* Controls' pages of lists and trees, and of tabs, splitters and docking. Each page's code between its marks is
 * what the page shows (tools/mksnips.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"

/* CONTROLS: lists */
static int list_order(struct gui_widget *w, int a, int b, int col)      /* the list's sorting: sizes as numbers */
{
    if (col == 1)
        return atoi(gui_list_cell(w, a, 1)) - atoi(gui_list_cell(w, b, 1));
    return strcmp(gui_list_cell(w, a, col), gui_list_cell(w, b, col));
}

static void list_on(struct gui_widget *w, int what)
{
    char n[16];
    snprintf(n, sizeof n, "%d", gui_list_get(w));
    page_told(w, what, n);
}

static void tree_on(struct gui_widget *w, int what)     /* a node chosen; GUI_ON_CHANGE: one about to open */
{
    struct gui_node *n = what == GUI_ON_CHANGE ? gui_tree_opening(w) : gui_tree_get(w);
    if (what == GUI_ON_CHANGE && n && !strcmp(gui_node_text(n), "GAMES") && !gui_tree_child(w, n, "DOOM")) {
        gui_tree_add(w, n, "DOOM", gui_icon("folder", 0), NULL, 0);    /* (its children made as it opens) */
        gui_tree_add(w, n, "QUAKE", gui_icon("folder", 0), NULL, 0);
    }
    page_told(w, what, n ? gui_node_text(n) : NULL);
}

/* The virtual list keeps no rows: its model says how many there are, and what is in those on the screen. */
static int rows_count(void *ctx) { (void)ctx; return 1000; }

static void rows_row(void *ctx, int row, struct gui_vrow *out)
{
    static char name[16], square[16];           /* (the model's to keep until it is next asked) */
    (void)ctx;
    snprintf(name, sizeof name, "Row %d", row + 1);
    snprintf(square, sizeof square, "%d", (row + 1) * (row + 1));
    out->cell[0] = name, out->cell[1] = square, out->cell[2] = row % 2 ? "Odd" : "Even";
    out->icon = gui_icon(row % 10 ? "file-text" : "folder", 0);
    out->id = (unsigned long)row + 1;           /* (what is chosen is kept by the rows' ids) */
}

static int rows_find(void *ctx, unsigned long id) { (void)ctx; return id >= 1 && id <= 1000 ? (int)id - 1 : -1; }

static void rows_on(struct gui_widget *w, int what)
{
    char n[16];
    snprintf(n, sizeof n, "%d", gui_vlist_get(w));
    page_told(w, what, n);
}

/* Tiles: an app's things in groups, small (a cell) or medium (two by two). */
static const char *const tile_names[] = { "Files", "Terminal", "Notepad", "Calculator", "Paint", "Images" };
static const char *const tile_icons[] = { "app-files", "app-terminal", "app-notepad", "app-calc", "app-paint",
                                          "app-images" };

static int tiles_count(void *ctx) { (void)ctx; return 6; }

static void tiles_tile(void *ctx, int i, struct gui_tile *out)
{
    (void)ctx;
    out->text = tile_names[i];
    out->icon = gui_icon(tile_icons[i], 0);
    out->big = gui_icon(tile_icons[i], 1);
    out->group = i < 3 ? 0 : 1;
    out->size = i == 0 || i == 3 ? GUI_TILE_MEDIUM : GUI_TILE_SMALL;
    out->id = (unsigned long)i + 1;
}

static int tiles_groups(void *ctx) { (void)ctx; return 2; }
static const char *tiles_group(void *ctx, int g) { (void)ctx; return g ? "Pictures and sums" : "Everyday"; }

static void tiles_on(struct gui_widget *w, int what)
{
    int i = gui_tiles_get(w);
    page_told(w, what, i >= 0 ? tile_names[i] : NULL);
}

void page_lists(void)
{
    static const char *const heads[3] = { GUI_N("Name"), GUI_N("Size"), GUI_N("Kind") };
    static const int widths[3] = { 110, 60, 60 };
    static const char *const files[][3] = { { "AUTOEXEC.BAT", "412", "Batch" }, { "CONFIG.SYS", "230", "Text" },
        { "GLOS.CFG", "1622", "Settings" }, { "README.TXT", "5120", "Text" }, { "PICTURE.PNG", "20311", "Picture" },
        { "SOUND.WAV", "88244", "Sound" }, { "NOTES.TXT", "77", "Text" } };
    static const struct gui_model rows = { rows_count, rows_row, rows_find, NULL, NULL };
    static const struct gui_tiles_model tm = { tiles_count, tiles_tile, tiles_groups, tiles_group, NULL, NULL };
    struct gui_widget *live = page_new("lists", GUI_N("Lists and trees"), "folder", 1);
    struct gui_widget *row, *w;
    struct gui_node *c;
    int i;

    row = gui_hbox(live, 6, 0);
    w = page_add(gui_list(row, 3, heads, widths), GUI_N("List"));      /* rows it keeps; a press on a head sorts */
    gui_size(w, 270, 110);
    for (i = 0; i < (int)(sizeof files / sizeof *files); i++)
        gui_list_add(w, files[i], gui_icon(i < 3 ? "file-program" : "file-text", 0), NULL);
    gui_list_sort(w, 0, list_order);
    gui_list_multi(w, 1);                       /* (Ctrl and Shift choose more; Ctrl+A all) */
    gui_on(w, list_on, 0);
    w = page_add(gui_tree(row), GUI_N("Tree"));        /* nodes it keeps; Right opens one, Left closes it */
    gui_grow(w, 1);
    c = gui_tree_add(w, NULL, "C:", gui_icon("drive", 0), NULL, 1);
    gui_tree_add(w, gui_tree_add(w, c, "GLOS", gui_icon("folder", 0), NULL, 1), "WALLS", gui_icon("folder", 0),
                 NULL, 0);
    gui_tree_add(w, c, "GAMES", gui_icon("folder", 0), NULL, 1);      /* (may have children: asked when opened) */
    gui_tree_add(w, NULL, "D:", gui_icon("drive-cd", 0), NULL, 0);
    gui_tree_expand(w, c, 1);
    gui_on(w, tree_on, 0);

    w = page_add(gui_vlist(live, 3, heads, widths, &rows), GUI_N("Virtual list"));     /* a thousand rows, none kept */
    gui_size(w, 0, 110);
    gui_on(w, rows_on, 0);

    w = page_add(gui_tiles(live, &tm), GUI_N("Tiles"));
    gui_size(w, 0, 150);
    gui_on(w, tiles_on, 0);
}
/* CONTROLS: end */

/* CONTROLS: tabs */
static int new_pages;

static void tabs_on(struct gui_widget *w, int what)     /* GUI_TABS_CLOSE, _MOVE and _NEW: the app's to do */
{
    char t[24];
    int n;
    if (what == GUI_ON_CLOSE) {
        gui_tab_remove(w, gui_tabs_closing(w));
    } else if (what == GUI_ON_NEW) {
        snprintf(t, sizeof t, "New %d", ++new_pages);
        gui_label(gui_tab(w, t), GUI_T("A page the \"+\" added."));
        for (n = 0; gui_tabs_page(w, n); n++)
            ;
        gui_tabs_set(w, n - 1);                 /* (the new page, the last, chosen) */
    }
    snprintf(t, sizeof t, "%d", gui_tabs_get(w));
    page_told(w, what, t);
}

static void split_on(struct gui_widget *w, int what)    /* the bar moved or a pane folded: kept by the app */
{
    char t[24];
    snprintf(t, sizeof t, "at=%d folded=%d", gui_split_get(w), gui_split_folded(w));
    page_told(w, what, t);
}

static void dock_on(struct gui_widget *w, int what)     /* a pane moved, floated, hidden: the layout to keep */
{
    char t[96];
    if (gui_dock_save(w, t, sizeof t) < 0)
        t[0] = 0;
    page_told(w, what, t);
}

void page_tabs(void)
{
    static const char *const titles[] = { GUI_N("Letters"), GUI_N("Lists"), GUI_N("Sums") };
    struct gui_widget *live = page_new("tabs", GUI_N("Tabs and panes"), "app-files", 1);
    struct gui_widget *row, *w, *page, *pane;
    int i;

    row = gui_hbox(live, 6, 0);
    w = page_add(gui_tabs(row), GUI_N("Tabs"));        /* Ctrl+Tab goes round them; a title dragged moves its page */
    gui_size(w, 220, 90);
    gui_tabs_flags(w, GUI_TABS_CLOSE | GUI_TABS_MOVE | GUI_TABS_NEW);
    for (i = 0; i < 3; i++) {
        page = gui_tab(w, GUI_T(titles[i]));
        gui_label(page, GUI_T(titles[i]));
    }
    gui_on(w, tabs_on, 0);

    w = page_add(gui_split(row, 0, 90), GUI_N("Splitter"));     /* two panes; the bar takes the keyboard between them */
    gui_grow(w, 1);
    gui_label_box(gui_label(w, GUI_T("The first pane")), 1);
    gui_label_box(gui_label(w, GUI_T("The second pane")), 1);
    gui_on(w, split_on, 0);

    w = page_add(gui_dock(live), GUI_N("Docking panes"));      /* the app's own in its centre, panes about it */
    gui_size(w, 0, 150);
    gui_label(gui_dock_centre(w), GUI_T("The centre: the document."));
    pane = gui_pane(w, 1, GUI_T("Outline"), GUI_DOCK_LEFT);
    gui_label(pane, GUI_T("A pane at the left"));
    pane = gui_pane(w, 2, GUI_T("Output"), GUI_DOCK_BOTTOM);
    gui_label(pane, GUI_T("A pane at the bottom"));
    gui_dock_load(w, "dock1 110 -100 -60;1 l 1;2 b 1");  /* (each side's size, each pane's side; a layout kept) */
    gui_on(w, dock_on, 0);
}
/* CONTROLS: end */
