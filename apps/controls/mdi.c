/* Controls' MDI page (docs/v1/toolkit-parity-plan.md 5, step M2; WinForms' IsMdiContainer, MdiChildren and
 * LayoutMdi): a window of its own, Documents, whose MDI area (gui_mdi) holds windows of the toolkit's own, framed as
 * the window manager frames a window: a child with a widget of each kind (a field, a combo box, a choice, a check box,
 * a spin box, a slider, a date field, tabs, a default button), a letter that asks to save its changes before it
 * closes, a picture that says where it was pressed, and more by File > New Child. The Window menu is the toolkit's
 * (gui_mdi_menu); File > Places says where each child is (the scripts' expect lines), Save Places keeps the area's
 * line (gui_mdi_save) and Load Places puts it back. The page's code between its marks is what the page shows
 * (tools/mksnips.py). */
#include <stdio.h>
#include <string.h>

#include "controls.h"

/* CONTROLS: mdi */
enum { D_NEW = 1, D_CLOSE, D_CLOSE_ALL, D_PLACES, D_SAVE, D_LOAD, D_EXIT };

static struct gui_window *docs;                 /* the MDI window (NULL: not open) */
static struct gui_widget *area, *docs_status, *letter;
static char places[512];                        /* the area's line, as Save Places kept it */
static int made;                                /* children made by New Child */

static const char *title_of(struct gui_window *c) { return c ? c->gw.title : GUI_T("none"); }

static void area_on(struct gui_widget *w, int what)     /* another child active; the last gone */
{
    if (what == GUI_ON_SELECT) {
        if (docs_status)
            gui_set_text(docs_status, title_of(gui_mdi_active(w)));
        controls_say("mdi active %s", title_of(gui_mdi_active(w)));
    } else if (what == GUI_ON_CLOSE) {
        controls_say("mdi none left");
    }
}

static void say_places(void)                    /* each child's client area in the area, as the toolkit placed it */
{
    static const char *const states[] = { "?", "normal", "min", "max" };
    int i, ox, oy, cx, cy;
    for (i = 0; i < gui_mdi_count(area); i++) {
        struct gui_window *c = gui_mdi_at(area, i);
        const char *st = states[gui_mdi_get_state(c) & 3];
        if (gui_origin(docs, &ox, &oy) == 0 && gui_origin(c, &cx, &cy) == 0)
            controls_say("mdi place %s %s %d %d %d %d", title_of(c), st, cx - ox - area->r.x, cy - oy - area->r.y,
                         c->w, c->h);
        else                                    /* (minimised: no client area shows) */
            controls_say("mdi place %s %s", title_of(c), st);
    }
}

static void tabs_on(struct gui_widget *w, int what)
{
    if (what == GUI_ON_SELECT)
        controls_say("mdi tabs page %d", gui_tabs_get(w));
}

static void say_on(struct gui_widget *w, int what)     /* the Widgets child's default button */
{
    if (what == GUI_ON_CLICK)
        controls_say("mdi said %s", gui_get_text((struct gui_widget *)w->user));
}

static void widgets_child(void)                 /* a widget of each kind, in a child */
{
    struct gui_window *c = gui_mdi_child(area, GUI_T("Widgets"), 250, 196);
    struct gui_widget *box = gui_vbox(c->root, 4, 6), *row, *name, *w, *tabs, *b;
    gui_window_icon(c, "settings");             /* (its frame's icon, and the menu bar's while maximised) */
    row = gui_hbox(box, 6, 0);
    gui_label(row, GUI_T("&Name:"));
    name = gui_field(row, 14);
    gui_set_text(name, GUI_T("Ada"));
    row = gui_hbox(box, 6, 0);
    w = gui_combo(row, 8);
    gui_combo_add(w, GUI_T("Red"));
    gui_combo_add(w, GUI_T("Green"));
    w = gui_choice(row, 8);
    gui_choice_add(w, GUI_T("Small"));
    gui_choice_add(w, GUI_T("Large"));
    row = gui_hbox(box, 6, 0);
    gui_check(row, GUI_T("&Bold"), 1);
    gui_spin(row, 0, 9, 3);
    gui_date_field(row, 20261214);
    gui_slider(box, 0, 100, 40);
    tabs = gui_tabs(box);
    gui_field(gui_tab(tabs, GUI_T("One")), 10);
    gui_check(gui_tab(tabs, GUI_T("Two")), GUI_T("&Second page's"), 0);
    gui_on(tabs, tabs_on, 0);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    b = gui_button(row, GUI_T("&Say"), say_on, 0);
    b->flags |= GUI_DEFAULT;                    /* (Enter in the child: its own default button) */
    b->user = name;
    gui_show(c, 1);
}

static void letter_close(struct gui_window *c)  /* its close box, Ctrl+F4, Close All: its changes first */
{
    if (letter && gui_editor_modified(letter)) {
        int r = gui_message(c, GUI_T("Letter"), GUI_T("Save the changes to the letter?"), GUI_MB_YESNOCANCEL);
        controls_say("mdi letter asked %d", r);
        if (r != GUI_YES && r != GUI_NO)
            return;                             /* (Cancel: it stays, and Close All stops) */
    }
    letter = NULL;
    gui_close(c);
}

static void letter_child(void)
{
    struct gui_window *c = gui_mdi_child(area, GUI_T("Letter"), 220, 110);
    letter = gui_editor(c->root);
    gui_grow(letter, 1);
    gui_editor_set(letter, "Dear reader,\n", 13);
    c->on_close = letter_close;
    gui_window_icon(c, "file-text");
    gui_show(c, 1);
}

static void picture_draw(struct gui_widget *w, struct gfx_surface *s)
{
    gfx_fill(s, w->r.x, w->r.y, w->r.w, w->r.h, GUI_FIELD);
    gfx_fill(s, w->r.x + 20, w->r.y + 20, 40, 40, GUI_MARK);
    gfx_frame(s, w->r.x + 70, w->r.y + 30, 50, 30, GUI_LINE);
}

static int picture_event(struct gui_widget *w, struct gui_ev *e)
{
    if (e->type != GUI_EV_PRESS)
        return 0;
    controls_say("mdi picture pressed %d %d", e->x - w->r.x, e->y - w->r.y);    /* (its own corner's 0, 0) */
    return 1;
}

static void picture_child(void)
{
    struct gui_window *c = gui_mdi_child(area, GUI_T("Picture"), 160, 100);
    gui_grow(gui_canvas(c->root, 160, 100, picture_draw, picture_event), 1);
    gui_window_icon(c, "file-image");
    gui_show(c, 1);
}

static void new_child(void)
{
    char t[32];
    struct gui_window *c;
    snprintf(t, sizeof t, GUI_T("Child %d"), ++made + 3);
    c = gui_mdi_child(area, t, 180, 60);
    gui_label(gui_vbox(c->root, 4, 6), GUI_T("Ctrl+F4 closes it."));
    gui_show(c, 1);
}

static void docs_close(struct gui_window *w)    /* Alt+F4, File > Exit: every child asked first */
{
    if (gui_mdi_close_all(area) != 0) {
        controls_say("mdi stays");
        return;
    }
    gui_close(w);
    docs = NULL, area = docs_status = NULL;
    controls_say("mdi closed");
}

static void docs_command(struct gui_window *w, int id)
{
    struct gui_window *c = gui_mdi_active(area);
    switch (id) {
    case D_NEW: new_child(); break;
    case D_CLOSE:                               /* (as its close box: its on_close asked) */
        if (c && c->on_close)
            c->on_close(c);
        else if (c)
            gui_close(c);
        break;
    case D_CLOSE_ALL: controls_say("mdi close all %d", gui_mdi_close_all(area)); break;
    case D_PLACES: say_places(); break;
    case D_SAVE:
        gui_mdi_save(area, places, sizeof places);
        controls_say("mdi saved %s", places);
        break;
    case D_LOAD: controls_say("mdi loaded %d", gui_mdi_load(area, places)); break;
    case D_EXIT: docs_close(w); break;
    }
}

static void open_docs(void)
{
    struct gui_menubar *bar;
    struct gui_menu *m;
    if (docs)
        return;
    docs = gui_window(GUI_T("Documents"), 560, 360, 0);
    gui_window_icon(docs, "file-program");
    docs->on_command = docs_command;
    docs->on_close = docs_close;
    bar = gui_menubar(docs);
    m = gui_menu(bar, GUI_T("&File"));
    gui_menu_item(m, GUI_T("&New Child"), D_NEW, "Ctrl+N");
    gui_menu_item(m, GUI_T("&Close"), D_CLOSE, NULL);
    gui_menu_item(m, GUI_T("Close &All"), D_CLOSE_ALL, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("&Places"), D_PLACES, "Ctrl+P");
    gui_menu_item(m, GUI_T("&Save Places"), D_SAVE, NULL);
    gui_menu_item(m, GUI_T("&Load Places"), D_LOAD, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("E&xit"), D_EXIT, NULL);
    area = gui_mdi(docs->root);                 /* the area, between the menu bar and the status bar */
    gui_grow(area, 1);
    gui_on(area, area_on, 0);
    gui_mdi_menu(area, gui_menu(bar, GUI_T("&Window")));       /* (the toolkit's: arranging, the children) */
    docs_status = gui_status(docs);
    widgets_child();
    letter_child();
    picture_child();
    gui_show(docs, 1);
}

static void mdi_on(struct gui_widget *w, int what)
{
    if (what != GUI_ON_CLICK)
        return;
    page_told(w, what, NULL);
    open_docs();
}

void page_mdi(void)
{
    struct gui_widget *live = page_new("mdi", GUI_N("MDI"), "file-program", 0);
    gui_label(live, GUI_T("Several documents in one window: its MDI area's children are"));
    gui_label(live, GUI_T("windows of the toolkit's own, framed as GLOS frames a window."));
    gui_label(live, GUI_T("Ctrl+F6 or Ctrl+Tab: the next one; Ctrl+F4 closes it;"));
    gui_label(live, GUI_T("Alt+minus: its menu; the Window menu arranges them."));
    page_add(gui_button(live, GUI_T("Open the &MDI Window"), mdi_on, 0), GUI_N("MDI window button"));
}
/* CONTROLS: end */
