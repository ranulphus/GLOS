/* Controls' Owner-drawn items page (docs/v1/toolkit-parity-plan.md 6, step S5; WinForms' DrawMode, DrawItem and
 * MeasureItem): items the app draws itself, the toolkit telling it each item with its rectangle, state, colours and
 * font. A list of colours with swatches (one height for every row, measured once; Draw It All draws the chosen row's
 * ground and the focus too: GUI_OWN_ALL), a virtual list of GLOS's scaled faces each in itself and its own height
 * (GUI_OWN_VARIABLE: only the rows on the screen measured), a grid whose Level cells are bars and whose Colour cells
 * swatches (GUI_COL_OWN: still edited as a number and a choice), a choice of line widths each drawn (its dropped list's
 * items as tall as their line, its closed box the toolkit's height), a combo box of colours, tabs whose titles carry a
 * count, and a pop-up menu with swatches, a tall item and the toolkit's own drawing of a ticked one and one that can't
 * be chosen. The page's code between its marks is what the page shows (tools/mksnips.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "controls.h"

/* CONTROLS: owner */
static const struct { const char *name; unsigned rgb; } colours[] = {
    { "Brick", 0x993333 }, { "Sun", 0xFFCC33 }, { "Grass", 0x339933 }, { "Sea", 0x336699 },
    { "Plum", 0x663399 }, { "Sand", 0xCC9966 }, { "Snow", 0xFFFFFF }, { "Coal", 0x333333 } };
#define NCOLOURS ((int)(sizeof colours / sizeof colours[0]))
static struct gui_widget *colour_list, *draw_all;

static int colour_at(const char *name)          /* a colour's place by its name, or -1 */
{
    int k;
    for (k = 0; name && k < NCOLOURS; k++)
        if (!strcmp(name, colours[k].name))
            return k;
    return -1;
}

static void swatch(struct gfx_surface *s, int x, int y, int w, int h, unsigned rgb, unsigned line)
{
    gfx_fill(s, x, y, w, h, rgb);
    gfx_frame(s, x, y, w, h, line);
}

/* A colour: its swatch and its name, in the item's colours (the toolkit drew the chosen row's ground first). Drawn
   whole (GUI_OWN_ALL): a chosen row framed in the accent, the focus's dots of its own. */
static int colours_draw(struct gui_item *it)
{
    int k = colour_at(it->text), all = gui_checked(draw_all), ty = it->r.y + (it->r.h - it->font->height) / 2;
    unsigned fg = all ? GUI_FIELD_TEXT : it->fg;
    char hex[8];
    if (k < 0)
        return 0;                               /* (not one of ours: the toolkit's own drawing) */
    if (all && (it->state & GUI_IS_CHOSEN)) {
        gfx_frame(it->s, it->r.x, it->r.y, it->r.w, it->r.h, GUI_MARK);
        gfx_frame(it->s, it->r.x + 1, it->r.y + 1, it->r.w - 2, it->r.h - 2, GUI_MARK);
    }
    if (all && (it->state & GUI_IS_FOCUS)) {
        struct gfx_rect f = { it->r.x + 3, it->r.y + 3, it->r.w - 6, it->r.h - 6 };
        gui_draw_focus(it->s, &f);
    }
    if (it->state & GUI_IS_DISABLED)
        fg = GUI_DIM;
    swatch(it->s, it->r.x + 5, it->r.y + 4, 24, it->r.h - 8, colours[k].rgb,
           it->state & GUI_IS_DISABLED ? GUI_DIM : GUI_LINE);
    gfx_text(it->s, it->r.x + 35, ty, it->font, it->text, -1, fg);
    snprintf(hex, sizeof hex, "%06X", colours[k].rgb);
    gfx_text(it->s, it->r.x + it->r.w - 6 - gfx_text_width(it->font, hex, -1), ty, it->font, hex, -1,
             (it->state & GUI_IS_CHOSEN) && !all ? fg : GUI_DIM);
    return 1;
}

static void colours_measure(struct gui_item *it) { it->height += 8; }  /* (told once: every row as tall) */

/* GLOS's scaled faces, each drawn in itself: a virtual list's rows, each as tall as its face (GUI_OWN_VARIABLE). */
static const struct { const char *name; int family; unsigned style; int px; } faces[] = {
    { "Sans 9", GUI_FAMILY_SANS, 0, 9 }, { "Sans 12", GUI_FAMILY_SANS, 0, 12 },
    { "Serif 14", GUI_FAMILY_SERIF, 0, 14 }, { "Serif italic 16", GUI_FAMILY_SERIF, GUI_FS_ITALIC, 16 },
    { "Mono 13", GUI_FAMILY_MONO, 0, 13 }, { "Sans bold 20", GUI_FAMILY_SANS, GUI_FS_BOLD, 20 },
    { "Serif bold 24", GUI_FAMILY_SERIF, GUI_FS_BOLD, 24 }, { "Mono bold 11", GUI_FAMILY_MONO, GUI_FS_BOLD, 11 },
    { "Sans italic 30", GUI_FAMILY_SANS, GUI_FS_ITALIC, 30 }, { "Serif 40", GUI_FAMILY_SERIF, 0, 40 } };
#define NFACES ((int)(sizeof faces / sizeof faces[0]))

static const struct gfx_font *face_font(int row, const struct gfx_font *or_this)
{
    const struct gfx_font *f = row >= 0 && row < NFACES ? gui_font_scaled(faces[row].family, faces[row].style,
                                                                           faces[row].px) : NULL;
    return f ? f : or_this;                     /* (without PDFFONTS.DAT: the UI's own) */
}

static int faces_count(void *ctx) { (void)ctx; return NFACES; }

static void faces_row(void *ctx, int row, struct gui_vrow *out)
{
    (void)ctx;
    out->cell[0] = faces[row].name;             /* (still the row's text: typing's search finds it) */
    out->id = (unsigned long)row + 1;
}

static int faces_find(void *ctx, unsigned long id) { (void)ctx; return id >= 1 && id <= NFACES ? (int)id - 1 : -1; }

static int faces_match(void *ctx, const char *typed, int from)
{
    int i, n = (int)strlen(typed);
    (void)ctx;
    for (i = 0; i < NFACES; i++)
        if (!strncasecmp(faces[(from + i) % NFACES].name, typed, (size_t)n))
            return (from + i) % NFACES;
    return -1;
}

static int faces_draw(struct gui_item *it)
{
    const struct gfx_font *f = face_font(it->index, it->font);
    gfx_text(it->s, it->r.x + 4, it->r.y + (it->r.h - f->height) / 2, f, it->text, -1, it->fg);
    return 1;
}

static void faces_measure(struct gui_item *it) { it->height = face_font(it->index, it->font)->height + 4; }

/* A grid whose Level cells are bars in the row's colour and whose Colour cells are swatches (GUI_COL_OWN): F2 still
   edits a level as a number, and a colour by its choice's list; Ctrl+C copies them as their kinds. */
static struct part { const char *name; long long level; int colour; } parts[] = {
    { "Processor", 35, 3 }, { "Memory", 62, 2 }, { "Disk", 18, 0 }, { "Network", 80, 4 }, { "Sound", 50, 1 } };
#define NPARTS ((int)(sizeof parts / sizeof parts[0]))
static const char *const colour_names[] = { "Brick", "Sun", "Grass", "Sea", "Plum", "Sand", "Snow", "Coal", NULL };

static int parts_count(void *ctx) { (void)ctx; return NPARTS; }
static unsigned long parts_id(void *ctx, int row) { (void)ctx; return (unsigned long)row + 1; }

static void parts_cell(void *ctx, int row, int col, struct gui_cell *out)
{
    (void)ctx;
    if (col == 0)
        out->text = parts[row].name;
    else if (col == 1)
        out->number = parts[row].level;
    else
        out->item = parts[row].colour;
}

static int parts_set(void *ctx, int row, int col, const struct gui_cell *in, char *why, int room)
{
    (void)ctx, (void)why, (void)room;
    if (col == 1)
        parts[row].level = in->number;          /* (the grid's range, 0 to 100, checked before) */
    else if (col == 2)
        parts[row].colour = in->item;
    return 0;
}

static int parts_draw(struct gui_item *it)
{
    const struct part *p = &parts[it->index];
    int x = it->r.x + 4, y = it->r.y + 3, h = it->r.h - 6;
    if (it->col == 1) {                         /* a bar of the level, its number after it */
        int w = it->r.w - 40, tw = gfx_text_width(it->font, it->text, -1);
        swatch(it->s, x, y, w, h, GUI_FIELD, GUI_LINE);
        gfx_fill(it->s, x + 1, y + 1, (int)((w - 2) * it->cell->number / 100), h - 2, colours[p->colour].rgb);
        gfx_text(it->s, it->r.x + it->r.w - 4 - tw, it->r.y + (it->r.h - it->font->height) / 2, it->font, it->text, -1,
                 it->fg);
        return 1;
    }
    swatch(it->s, x, y, 18, h, colours[it->cell->item].rgb, GUI_LINE);
    gfx_text(it->s, x + 24, it->r.y + (it->r.h - it->font->height) / 2, it->font, it->text, -1, it->fg);
    return 1;
}

/* Line widths, each drawn: its dropped list's items as tall as their line needs (GUI_OWN_VARIABLE), wider by the line;
   the closed box draws the one chosen in the toolkit's height. */
static const int line_px[] = { 1, 3, 6, 12 };

static int lines_draw(struct gui_item *it)
{
    int k = it->index;
    if (k < 0 || k > 3)
        return 0;                               /* (none chosen: the toolkit's) */
    gfx_fill(it->s, it->r.x + 6, it->r.y + it->r.h / 2 - line_px[k] / 2, 32, line_px[k], it->fg);
    gfx_text(it->s, it->r.x + 46, it->r.y + (it->r.h - it->font->height) / 2, it->font, it->text, -1, it->fg);
    return 1;
}

static void lines_measure(struct gui_item *it)
{
    it->width += 40;                            /* (room for the line before its name) */
    if (it->index >= 0 && it->part == GUI_PART_LIST && line_px[it->index] + 12 > it->height)
        it->height = line_px[it->index] + 12;
}

/* A combo box's colours: each with its swatch in the dropped list; the field typed in stays the toolkit's. */
static int combo_draw(struct gui_item *it)
{
    int k = colour_at(it->text);
    if (k < 0)
        return 0;
    swatch(it->s, it->r.x + 3, it->r.y + 2, 16, it->r.h - 4, colours[k].rgb, GUI_LINE);
    gfx_text(it->s, it->r.x + 24, it->r.y + (it->r.h - it->font->height) / 2, it->font, it->text, -1, it->fg);
    return 1;
}

static void combo_measure(struct gui_item *it) { it->height += 2; }

/* Tabs whose titles carry a count in a badge: the toolkit's own title (gui_item_default), the badge after it; each
   measured wider by its badge (GUI_OWN_VARIABLE). */
static const int counts[] = { 12, 0, 3 };

static int tabs_draw(struct gui_item *it)
{
    char n[8];
    int x = it->r.x + 11 + gfx_text_width(it->font, it->text, -1), y = it->r.y + (it->r.h - gui_font->height) / 2;
    gui_item_default(it, GUI_DRAW_CONTENT);
    if (counts[it->index]) {
        snprintf(n, sizeof n, "%d", counts[it->index]);
        gfx_fill(it->s, x, y, gfx_text_width(gui_font, n, -1) + 8, gui_font->height, GUI_MARK);
        gfx_text(it->s, x + 4, y, gui_font, n, -1, GUI_MARK_TEXT);
    }
    return 1;
}

static void tabs_measure(struct gui_item *it)
{
    char n[8];
    if (it->index >= 0 && counts[it->index]) {
        snprintf(n, sizeof n, "%d", counts[it->index]);
        it->width += gfx_text_width(gui_font, n, -1) + 12;
    }
}

/* A pop-up menu: swatches before three items, a tall one of two lines, and the toolkit's own drawing of the rest (a
   ticked one, one that can't be chosen): draw says 0 for them. */
enum { M_BRICK = 401, M_SEA, M_GRASS, M_LARGE, M_TICKED, M_OFF };
static struct gui_menu *menu;
static void (*menus_command)(int id);           /* (the Menus page's: the window's commands of 100 and more) */

static int menu_draw(struct gui_item *it)
{
    static const int sw[] = { 0, 3, 2 };        /* (Brick, Sea, Grass: their colours' places) */
    int ty = it->r.y + (it->r.h - it->font->height) / 2;
    if (it->id >= M_BRICK && it->id <= M_GRASS) {
        swatch(it->s, it->r.x + 3, it->r.y + 3, 16, it->r.h - 6, colours[sw[it->id - M_BRICK]].rgb, GUI_LINE);
        gui_draw_text(it->s, it->r.x + 26, ty, it->font, it->text, it->fg);    /* (its letter underlined) */
        return 1;
    }
    if (it->id == M_LARGE) {
        gui_draw_text(it->s, it->r.x + 26, it->r.y + 3, gui_bold, it->text, it->fg);
        gfx_text(it->s, it->r.x + 26, it->r.y + 3 + gui_bold->height, it->font, GUI_T("Two lines of its own"), -1,
                 it->state & GUI_IS_HOT ? it->fg : GUI_DIM);
        return 1;
    }
    return 0;                                   /* (the toolkit's: its tick, its dimmed text) */
}

static void menu_measure(struct gui_item *it)
{
    int two = gfx_text_width(gui_font, GUI_T("Two lines of its own"), -1);
    it->width += 24;
    if (it->id == M_LARGE) {
        it->height = gui_bold->height + gui_font->height + 8;
        if (it->width < two + 24)
            it->width = two + 24;
    }
}

static void owner_command(int id)               /* the pop-up menu's choices (the rest: the Menus page's) */
{
    if (id < M_BRICK || id > M_OFF) {
        if (menus_command)
            menus_command(id);
        return;
    }
    controls_status(GUI_T("Chose item %d."), id);
    controls_say("owner chose %d", id);
}

static void owner_on(struct gui_widget *w, int what)
{
    char t[32];
    int row, col;
    switch (w->id) {
    case 1:                                     /* the colours */
        row = gui_list_get(w);
        page_told(w, what, row >= 0 ? gui_list_cell(w, row, 0) : NULL);
        return;
    case 2:                                     /* draw it all: the colours' hooks again, with GUI_OWN_ALL or not */
        gui_owner_draw(colour_list, gui_checked(w) ? GUI_OWN_ALL : 0, colours_draw, colours_measure, NULL);
        page_told(w, what, gui_checked(w) ? "on" : "off");
        return;
    case 3:                                     /* enabled */
        gui_enable(colour_list, gui_checked(w));
        page_told(w, what, gui_checked(w) ? "on" : "off");
        return;
    case 4:                                     /* the faces */
        row = gui_vlist_get(w);
        page_told(w, what, row >= 0 ? faces[row].name : NULL);
        return;
    case 5:                                     /* the grid */
        if (gui_grid_cell(w, &row, &col) == 0)
            snprintf(t, sizeof t, "%d,%d", row, col);
        else
            snprintf(t, sizeof t, "-");
        page_told(w, what, t);
        return;
    case 6:                                     /* the lines */
        snprintf(t, sizeof t, "%dpx", line_px[gui_value(w) < 0 ? 0 : gui_value(w)]);
        page_told(w, what, t);
        return;
    case 7:                                     /* the combo box */
        page_told(w, what, gui_get_text(w));
        return;
    case 8:                                     /* the tabs */
        snprintf(t, sizeof t, "%d", gui_tabs_get(w));
        page_told(w, what, t);
        return;
    case 9:                                     /* the menu, at the button's foot */
        page_told(w, what, NULL);
        if (what == GUI_ON_CLICK)
            gui_popup_menu(w->win, menu, w->r.x, w->r.y + w->r.h);
        return;
    }
}

void page_owner(void)
{
    static const struct gui_model fm = { faces_count, faces_row, faces_find, faces_match, NULL };
    static const char *const tab_titles[] = { GUI_N("Inbox"), GUI_N("Sent"), GUI_N("Drafts") };
    static struct gui_column cols[3];
    static struct gui_grid_model pm;
    struct gui_widget *live = page_new("owner", GUI_N("Owner-drawn items"), "app-paint", 1);
    struct gui_widget *row, *col, *w, *page;
    int i;

    row = gui_hbox(live, 6, 0);
    col = gui_vbox(row, 2, 0);
    gui_label(col, GUI_T("&Colours:"));
    colour_list = w = page_add(gui_list(col, 1, NULL, NULL), GUI_N("Colour list"));  /* rows it keeps, drawn by us */
    gui_size(w, 170, 116);
    for (i = 0; i < NCOLOURS; i++) {
        const char *cells[1] = { colours[i].name };
        gui_list_add(w, cells, NULL, NULL);     /* (the text stays the row's: typing's search, the scripts') */
    }
    gui_owner_draw(w, 0, colours_draw, colours_measure, NULL);
    gui_on(w, owner_on, 1);
    col = gui_vbox(row, 2, 0);
    gui_grow(col, 1);
    gui_label(col, GUI_T("Font &sizes:"));
    w = page_add(gui_vlist(col, 1, NULL, NULL, &fm), GUI_N("Font sizes"));       /* a virtual list: no rows kept */
    gui_size(w, 0, 116);
    gui_owner_draw(w, GUI_OWN_VARIABLE, faces_draw, faces_measure, NULL);
    gui_on(w, owner_on, 4);
    row = gui_hbox(live, 12, 0);
    draw_all = page_add(gui_check(row, GUI_T("Draw it &all"), 0), GUI_N("Draw it all"));
    gui_on(draw_all, owner_on, 2);
    w = page_add(gui_check(row, GUI_T("&Enabled"), 1), GUI_N("Enabled"));
    gui_on(w, owner_on, 3);

    gui_label(live, GUI_T("Le&vels:"));
    for (i = 0; i < 3; i++)
        cols[i].size = sizeof cols[i];
    cols[0].head = GUI_N("Part"), cols[0].kind = GUI_CELL_TEXT, cols[0].width = 90;
    cols[1].head = GUI_N("Level"), cols[1].kind = GUI_CELL_NUMBER, cols[1].width = 130, cols[1].max = 100;
    cols[1].flags = GUI_COL_EDIT | GUI_COL_RIGHT | GUI_COL_OWN;
    cols[2].head = GUI_N("Colour"), cols[2].kind = GUI_CELL_CHOICE, cols[2].width = 90, cols[2].items = colour_names;
    cols[2].flags = GUI_COL_EDIT | GUI_COL_OWN;
    pm.size = sizeof pm;
    pm.count = parts_count, pm.id = parts_id, pm.cell = parts_cell, pm.set = parts_set;
    w = page_add(gui_grid(live, cols, 3, &pm), GUI_N("Levels"));
    gui_size(w, 0, 104);
    gui_grid_flags(w, GUI_GRID_CELLS | GUI_GRID_LINES);
    gui_owner_draw(w, 0, parts_draw, NULL, NULL);       /* (its columns with GUI_COL_OWN) */
    gui_on(w, owner_on, 5);

    row = gui_hbox(live, 6, 0);
    gui_label(row, GUI_T("&Line:"));
    w = page_add(gui_choice(row, 8), GUI_N("Line widths"));
    gui_choice_add(w, GUI_T("Hairline"));
    gui_choice_add(w, GUI_T("Thin"));
    gui_choice_add(w, GUI_T("Medium"));
    gui_choice_add(w, GUI_T("Thick"));
    gui_owner_draw(w, GUI_OWN_VARIABLE, lines_draw, lines_measure, NULL);
    gui_on(w, owner_on, 6);
    gui_label(row, GUI_T("Colou&r:"));
    w = page_add(gui_combo(row, 10), GUI_N("Colour combo"));
    for (i = 0; i < NCOLOURS; i++)
        gui_combo_add(w, colours[i].name);
    gui_owner_draw(w, 0, combo_draw, combo_measure, NULL);
    gui_on(w, owner_on, 7);

    gui_label(live, GUI_T("Ta&bs:"));
    w = page_add(gui_tabs(live), GUI_N("Tabs with counts"));
    gui_size(w, 0, 60);
    for (i = 0; i < 3; i++) {
        page = gui_tab(w, GUI_T(tab_titles[i]));
        gui_label(page, GUI_T(tab_titles[i]));
    }
    gui_owner_draw(w, GUI_OWN_VARIABLE, tabs_draw, tabs_measure, NULL);
    gui_on(w, owner_on, 8);

    menus_command = controls_command;           /* (the window's commands: ours, then the Menus page's) */
    controls_command = owner_command;
    menu = gui_menu_new();
    gui_menu_item(menu, GUI_T("&Brick"), M_BRICK, NULL);
    gui_menu_item(menu, GUI_T("&Sea"), M_SEA, NULL);
    gui_menu_item(menu, GUI_T("&Grass"), M_GRASS, NULL);
    gui_menu_sep(menu);
    gui_menu_item(menu, GUI_T("&Large Item"), M_LARGE, NULL);
    gui_menu_item(menu, GUI_T("&Ticked"), M_TICKED, NULL);
    gui_menu_check(menu, M_TICKED, 1);
    gui_menu_item(menu, GUI_T("&Off"), M_OFF, NULL);
    gui_menu_enable(menu, M_OFF, 0);
    gui_menu_owner_draw(menu, GUI_OWN_VARIABLE, menu_draw, menu_measure, NULL);
    page_add(gui_button(live, GUI_T("Pop-up &Menu"), owner_on, 9), GUI_N("Owner-drawn menu"));
}
/* CONTROLS: end */
