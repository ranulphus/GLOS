/* Controls' first pages: buttons and checks; text fields; numbers, dates and times. Each page's code between its
 * marks is what the page shows (tools/mksnips.py). */
#include <stdio.h>
#include <string.h>

#include "controls.h"

/* CONTROLS: buttons */
static void buttons_on(struct gui_widget *w, int what)     /* a button pressed, a box ticked (its `on`) */
{
    page_told(w, what, what == GUI_ON_CHANGE ? (gui_checked(w) ? "on" : "off") : NULL);
}

void page_buttons(void)
{
    struct gui_widget *live = page_new("buttons", GUI_N("Buttons and checks"), "ok", 1);
    struct gui_widget *row, *group, *first, *w;

    row = gui_hbox(live, 6, 0);                 /* pressed by the mouse, Space, Enter or Alt and its letter */
    page_add(gui_button(row, GUI_T("&Press Me"), buttons_on, 1), GUI_N("Button"));
    w = page_add(gui_button(row, GUI_T("&Default"), buttons_on, 2), GUI_N("Default button"));
    w->flags |= GUI_DEFAULT;                    /* (Enter in its window presses it) */
    w = page_add(gui_button(row, GUI_T("Not Now"), buttons_on, 3), GUI_N("Disabled button"));
    gui_enable(w, 0);
    w = page_add(gui_button(row, GUI_T("&Tip"), buttons_on, 4), GUI_N("Button with a tip"));
    gui_tip(w, GUI_T("A tooltip: shown once the pointer rests here."));

    row = gui_hbox(live, 16, 0);
    group = gui_group(row, GUI_T("Checks"));    /* a frame with a title, and a box in it */
    page_add(group->parent, GUI_N("Group"));
    gui_on(page_add(gui_check(group, GUI_T("&Bold"), 1), GUI_N("Check box")), buttons_on, 10);
    gui_on(gui_check(group, GUI_T("&Italic"), 0), buttons_on, 11);
    gui_enable(gui_check(group, GUI_T("Underlined"), 1), 0);
    group = gui_group(row, GUI_T("Size"));
    first = page_add(gui_radio(group, GUI_T("&Small"), NULL), GUI_N("Radio buttons"));  /* one group: the first ... */
    gui_on(first, buttons_on, 20);
    gui_on(gui_radio(group, GUI_T("&Medium"), first), buttons_on, 21);              /* ... named by the others */
    gui_on(gui_radio(group, GUI_T("&Large"), first), buttons_on, 22);
    gui_set_checked(first, 1);

    gui_sep(live);                              /* a line across */
    page_add(gui_label(live, GUI_T("A label says what is near it.")), GUI_N("Label"));
    w = page_add(gui_label(live, GUI_T("A display: a label in a field's box")), GUI_N("Display"));
    gui_label_box(w, 1);
    w = page_add(gui_label(live, GUI_T("A label in bold, at the right")), GUI_N("Styled label"));
    gui_label_style(w, gui_bold, GFX_NONE, 1);  /* (GFX_NONE: the theme's text colour, whatever the theme) */
}
/* CONTROLS: end */

/* CONTROLS: text */
static void text_on(struct gui_widget *w, int what)        /* a field's text changed, or Enter in it */
{
    page_told(w, what, what == GUI_ON_CHANGE || what == GUI_ON_ACTIVATE ? gui_get_text(w) : NULL);
}

static void kind_on(struct gui_widget *w, int what)        /* another of a choice's items taken */
{
    static const char *const kinds[] = { "letter", "list", "note" };
    page_told(w, what, kinds[gui_value(w)]);
}

static void notes_on(struct gui_widget *w, int what)       /* the editor's text changed */
{
    char n[24];
    snprintf(n, sizeof n, "%u bytes", (unsigned)gui_editor_length(w));
    page_told(w, what, n);
}

void page_text(void)
{
    static const char notes[] = "An editor: many lines, scrolling.\r\nIt keeps a file's bytes as they are,\r\n"
                                "CR LF and all.\r\nA long line goes on past the right edge, for word wrap to "
                                "have something to wrap.\r\n";
    static const char *const towns[] = { "Aberdeen", "Bristol", "Cardiff", "Derby", "Edinburgh", "York", NULL };
    struct gui_widget *live = page_new("text", GUI_N("Text fields"), "file-text", 1);
    struct gui_widget *form, *w;
    int i;

    form = gui_form(live);                      /* rows of a label and a widget: the label's letter goes to it */
    w = page_add(gui_field(gui_row(form, GUI_T("&Name:"), NULL), 24), GUI_N("Field"));
    gui_set_text(w, GUI_T("GLOS"));
    gui_on(w, text_on, 0);
    w = page_add(gui_field(gui_row(form, GUI_T("Pass&word:"), NULL), 24), GUI_N("Password field"));
    gui_field_mask(w, 1);                       /* (shown as stars) */
    gui_set_text(w, "secret");
    w = page_add(gui_combo(gui_row(form, GUI_T("&Town:"), NULL), 22), GUI_N("Combo box"));
    for (i = 0; towns[i]; i++)                  /* typing drops those that begin so; Alt+Down or F4 drops all */
        gui_combo_add(w, GUI_T(towns[i]));
    gui_combo_history(w, 8);                    /* (a town taken by Enter goes to the top, eight kept) */
    gui_on(w, text_on, 0);
    w = page_add(gui_choice(gui_row(form, GUI_T("&Kind:"), NULL), 12), GUI_N("Choice"));
    gui_choice_add(w, GUI_T("A letter"));
    gui_choice_add(w, GUI_T("A list"));
    gui_choice_add(w, GUI_T("A note"));
    gui_on(w, kind_on, 0);

    gui_label(live, GUI_T("Not&es:"));          /* (a label's letter: the keyboard to the widget after it) */
    w = page_add(gui_editor(live), GUI_N("Editor"));
    gui_size(w, 0, 96);
    gui_editor_set(w, notes, sizeof notes - 1);
    gui_on(w, notes_on, 0);
}
/* CONTROLS: end */

/* CONTROLS: numbers */
static void number_on(struct gui_widget *w, int what)      /* a spin box's or a slider's value changed */
{
    char n[16];
    snprintf(n, sizeof n, "%d", gui_value(w));
    page_told(w, what, n);
}

static void when_on(struct gui_widget *w, int what)        /* a date's or a time's (yyyymmdd, hhmmss) */
{
    char n[16];
    snprintf(n, sizeof n, "%d", gui_datetime_get(w));
    page_told(w, what, n);
}

static void minutes(int value, char *out, int room)        /* a slider's value as text: seconds as "1:23" */
{
    snprintf(out, (size_t)room, "%d:%02d", value / 60, value % 60);
}

void page_numbers(void)
{
    struct gui_widget *live = page_new("numbers", GUI_N("Numbers, dates, times"), "app-calc", 1);
    struct gui_widget *row, *form, *w;
    int today = controls_today ? controls_today : gui_today();

    row = gui_hbox(live, 16, 0);
    form = gui_form(row);
    gui_grow(form, 1);
    w = page_add(gui_spin(gui_row(form, GUI_T("&Count:"), NULL), 0, 99, 7), GUI_N("Spin box"));
    gui_on(w, number_on, 0);
    w = page_add(gui_slider(gui_row(form, GUI_T("Vol&ume:"), NULL), 0, 256, 192), GUI_N("Slider"));
    gui_slider_style(w, GUI_SLIDER_VALUE, 32, NULL);    /* its value beside it, a mark every 32 */
    gui_on(w, number_on, 0);
    w = page_add(gui_slider(gui_row(form, GUI_T("&Length:"), NULL), 0, 300, 83), GUI_N("Slider of times"));
    gui_slider_style(w, GUI_SLIDER_VALUE, 60, minutes);
    gui_on(w, number_on, 0);
    w = page_add(gui_progress(gui_row(form, GUI_T("Progress:"), NULL), 100), GUI_N("Progress bar"));
    gui_progress_set(w, 40, 100);
    w = page_add(gui_date_field(gui_row(form, GUI_T("D&ate:"), NULL), today), GUI_N("Date field"));
    gui_on(w, when_on, 0);                      /* (each part by Up and Down or typed; F4 drops a calendar) */
    w = page_add(gui_time_field(gui_row(form, GUI_T("T&ime:"), NULL), 140500, 1), GUI_N("Time field"));
    gui_on(w, when_on, 0);
    w = page_add(gui_slider(row, 0, 100, 70), GUI_N("Upright slider"));
    gui_slider_style(w, GUI_SLIDER_VERTICAL | GUI_SLIDER_VALUE, 10, NULL);
    gui_size(w, 0, 140);
    gui_on(w, number_on, 0);
}
/* CONTROLS: end */
