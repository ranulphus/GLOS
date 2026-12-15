/* Controls' Binding page (docs/v1/toolkit-parity-plan.md 4, steps B1-B3; WinForms' Binding and BindingSource): a form
 * bound to a record of the app's (a text, an int in a spin box and in a field that follow each other at once, a flag,
 * a date in a date field and as a label's text, a sum with two places, a size, a time, a colour of the app's own with
 * its format, parse and check); Apply enabled only while something changed (gui_bind_enable), Apply and Revert, a
 * value changed in code (gui_bind_changed). Then (B2) GLOS.CFG's settings bound by the schema (a choice's items, a
 * spin box's and a slider's range, a check box of off|on, a field's length, cfg_check's refusals), followed as another
 * program changes them. The page's code between its marks is what the page shows (tools/mksnips.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"

/* CONTROLS: binding */
/* The app's record: the form's widgets are bound to its fields, and nothing copies them by hand. */
struct record {
    char name[20];
    int age;
    unsigned flags;                     /* 1: a member */
    int joined;                         /* yyyymmdd */
    int fee;                            /* in cents: shown with two places */
    int quota;                          /* bytes: shown as a size */
    int at;                             /* hhmmss */
};
static struct record rec = { "Ada Lovelace", 36, 1, 20261201, 1250, 1572864, 93000 };
static unsigned colour = 0x336699;      /* a value of the app's own: shown as #RRGGBB */
static struct gui_binder *form;
static struct gui_widget *state;

static void colour_get(void *ctx, char *out, int room) { (void)ctx; snprintf(out, (size_t)room, "%06X", colour); }

static int colour_set(void *ctx, const char *v, char *why, int room)
{
    (void)ctx, (void)why, (void)room;
    colour = (unsigned)strtoul(v, NULL, 16);
    return 0;
}

static void colour_format(void *ctx, const char *v, char *out, int room)
{
    (void)ctx;
    snprintf(out, (size_t)room, "#%s", v);
}

static int colour_parse(void *ctx, const char *shown, char *out, int room, char *why, int wroom)
{
    int i;
    (void)ctx;
    shown += *shown == '#';
    for (i = 0; i < 6 && strchr("0123456789ABCDEFabcdef", shown[i]) && shown[i]; i++)
        out[i] = (char)(shown[i] >= 'a' ? shown[i] - 32 : shown[i]);
    if (i < 6 || shown[6] || room < 7) {
        snprintf(why, (size_t)wroom, "%s", GUI_T("Six hexadecimal digits: #RRGGBB"));
        return -1;
    }
    out[6] = 0;
    return 0;
}

static int colour_check(void *ctx, const char *v, char *why, int room)
{
    (void)ctx;
    if (strcmp(v, "FFFFFF"))
        return 0;
    snprintf(why, (size_t)room, "%s", GUI_T("Not white: it wouldn't show on the page"));
    return -1;
}

static const struct gui_value colour_value = { sizeof colour_value, colour_get, colour_set, colour_format,
                                               colour_parse, colour_check, NULL };

static void say_state(void)
{
    gui_set_text(state, gui_bind_dirty(form) ? GUI_T("Changed: not written yet") : GUI_T("As the record has it"));
}

static void bound_on(struct gui_widget *w, int what)   /* told after the binder has the value */
{
    char v[16];
    say_state();
    if (!strcmp(w->cls->name, "check"))
        page_told(w, what, gui_checked(w) ? "on" : "off");
    else if (!strcmp(w->cls->name, "number") || !strcmp(w->cls->name, "choice"))
        snprintf(v, sizeof v, "%d", gui_value(w)), page_told(w, what, v);
    else if (!strcmp(w->cls->name, "datetime"))
        snprintf(v, sizeof v, "%d", gui_datetime_get(w)), page_told(w, what, v);
    else
        page_told(w, what, gui_get_text(w));
}

static struct gui_widget *bound(struct gui_widget *w, const char *title)
{
    gui_on(w, bound_on, 0);
    return page_add(w, title);
}

static void form_on(struct gui_widget *w, int what)    /* Apply, Revert, Birthday, Show Values */
{
    if (what != GUI_ON_CLICK)
        return;
    if (w->id == 1 && gui_bind_apply(form) != 0) {    /* (refused: the first wrong widget revealed, marked) */
        page_told(w, what, "refused");
        return;
    }
    if (w->id == 2)
        gui_bind_revert(form);
    if (w->id == 3) {                           /* changed in code: the binder is told, the widgets follow */
        rec.age++;
        gui_bind_changed(form, &rec.age);
    }
    say_state();
    if (w->id == 4)
        controls_say("record name=\"%s\" age=%d member=%u joined=%d fee=%d quota=%d at=%d colour=%06X", rec.name,
                     rec.age, rec.flags & 1, rec.joined, rec.fee, rec.quota, rec.at, colour);
    else
        page_told(w, what, NULL);
}

static void values(struct gui_widget *live)
{
    struct gui_widget *f = gui_form(gui_group(live, GUI_T("A record of the app's"))), *w, *row, *apply;

    form = gui_binder(controls_win, 0);         /* (written by Apply; GUI_BIND_NOW: as each widget is left) */
    w = bound(gui_field(gui_row(f, GUI_T("&Name:"), NULL), 20), GUI_N("Name field"));
    gui_bind_text(form, w, rec.name, sizeof rec.name);
    w = bound(gui_spin(gui_row(f, GUI_T("&Age:"), NULL), 0, 150, 0), GUI_N("Age spin"));
    gui_bind_int(form, w, &rec.age);
    w = bound(gui_field(gui_row(f, GUI_T("Age a&gain:"), NULL), 6), GUI_N("Age field"));
    gui_bind_int(form, w, &rec.age);            /* (two widgets, one value: each follows the other at once) */
    w = bound(gui_check(gui_row(f, "", NULL), GUI_T("&Member"), 0), GUI_N("Member check"));
    gui_bind_flag(form, w, &rec.flags, 1);
    w = bound(gui_date_field(gui_row(f, GUI_T("&Joined:"), NULL), 0), GUI_N("Joined date"));
    gui_bind_int(form, w, &rec.joined);
    w = page_add(gui_label(gui_row(f, GUI_T("Joined, as text:"), NULL), ""), GUI_N("Joined label"));
    gui_bind_int(form, w, &rec.joined);
    gui_bind_format(form, w, GUI_FMT_DATE, 0);  /* (as the region writes a date) */
    w = bound(gui_field(gui_row(f, GUI_T("F&ee:"), NULL), 12), GUI_N("Fee field"));
    gui_bind_int(form, w, &rec.fee);
    gui_bind_format(form, w, GUI_FMT_NUMBER, 2);        /* (the region's marks, two places: 12.50) */
    w = bound(gui_field(gui_row(f, GUI_T("&Quota:"), NULL), 12), GUI_N("Quota field"));
    gui_bind_int(form, w, &rec.quota);
    gui_bind_format(form, w, GUI_FMT_SIZE, 0);  /* (1.5 MB; read back with or without a unit) */
    w = bound(gui_field(gui_row(f, GUI_T("&Time:"), NULL), 8), GUI_N("Time field"));
    gui_bind_int(form, w, &rec.at);
    gui_bind_format(form, w, GUI_FMT_TIME, 0);
    w = bound(gui_field(gui_row(f, GUI_T("&Colour:"), NULL), 10), GUI_N("Colour field"));
    gui_bind_value(form, w, &colour_value);     /* (the app's own format, parse and check) */

    row = gui_hbox(live, 6, 0);
    apply = page_add(gui_button(row, GUI_T("A&pply"), form_on, 1), GUI_N("Apply button"));
    gui_bind_enable(form, apply);               /* (enabled only while something changed) */
    gui_button(row, GUI_T("&Revert"), form_on, 2);
    gui_button(row, GUI_T("&Birthday"), form_on, 3);
    gui_button(row, GUI_T("Sho&w Values"), form_on, 4);
    state = gui_label(live, "");
    say_state();
}

/* GLOS.CFG's settings: each widget made to fit its setting from the schema, written by Apply Settings (cfg_check's
   refusal its mark), and following a change made elsewhere while the user hasn't changed it. */
static struct gui_binder *cfg;

static void cfg_on(struct gui_widget *w, int what)     /* Apply Settings, Revert Settings */
{
    static const char *const keys[][2] = { { "saver", "saver" }, { "saver", "text" }, { "sound", "volume" },
                                           { "usb", "ehci" }, { "net", "hostname" } };
    char v[5][32];
    int i;
    if (what != GUI_ON_CLICK)
        return;
    if (w->id == 1 && gui_bind_apply(cfg) != 0) {
        page_told(w, what, "refused");
        return;
    }
    if (w->id == 2)
        gui_bind_revert(cfg);
    for (i = 0; i < 5; i++)                     /* (what GLOS.CFG has now) */
        if (glos_setting_get(keys[i][0], keys[i][1], v[i], sizeof v[i], NULL) != 0)
            v[i][0] = 0;
    controls_say("settings saver=%s text=%s volume=%s ehci=%s hostname=%s", v[0], v[1], v[2], v[3], v[4]);
    page_told(w, what, NULL);
}

static void settings(struct gui_widget *live)
{
    struct gui_widget *f = gui_form(gui_group(live, GUI_T("GLOS.CFG's settings"))), *w, *row;

    cfg = gui_binder(controls_win, 0);
    w = bound(gui_choice(gui_row(f, GUI_T("Sa&ver:"), NULL), 10), GUI_N("Saver choice"));
    gui_bind_setting(cfg, w, "saver", "saver");         /* (its items from the schema) */
    w = bound(gui_field(gui_row(f, GUI_T("Saver's wor&d:"), NULL), 14), GUI_N("Word field"));
    gui_bind_setting(cfg, w, "saver", "text");          /* (at most 12 characters, as the schema says) */
    w = bound(gui_spin(gui_row(f, GUI_T("Vo&lume:"), NULL), 0, 0, 0), GUI_N("Volume spin"));
    gui_bind_setting(cfg, w, "sound", "volume");        /* (its range from the schema: 0 to 100) */
    w = bound(gui_slider(gui_row(f, "", NULL), 0, 0, 0), GUI_N("Volume slider"));
    gui_bind_setting(cfg, w, "sound", "volume");        /* (a second widget on the same setting) */
    w = bound(gui_check(gui_row(f, "", NULL), GUI_T("&USB 2.0 speed for disks"), 0), GUI_N("USB check"));
    gui_bind_setting(cfg, w, "usb", "ehci");            /* (off|on; its tooltip: when GLOS next starts) */
    w = bound(gui_field(gui_row(f, GUI_T("Ho&st name:"), NULL), 16), GUI_N("Host name field"));
    gui_bind_setting(cfg, w, "net", "hostname");        /* (cfg_check's refusal: its mark) */
    row = gui_hbox(live, 6, 0);
    w = page_add(gui_button(row, GUI_T("Apply Sett&ings"), cfg_on, 1), GUI_N("Apply settings"));
    gui_bind_enable(cfg, w);
    gui_button(row, GUI_T("Revert Settings"), cfg_on, 2);
}

void page_binding(void)
{
    struct gui_widget *live = page_new("binding", GUI_N("Binding"), "app-notepad", 1);
    values(live);
    settings(live);
}
/* CONTROLS: end */
