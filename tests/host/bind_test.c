/* bind_test.c - data binding (make host-test; docs/v1/toolkit-parity-plan.md 4, steps B1-B3). B1: an int bound to a
 * spin box and to a field follow each other at once; a text and a flag; the formats both ways (the region's numbers,
 * sizes, dates, times) and their refusals; apply (checks first: nothing written while anything is wrong; the widget's
 * own check before the value's), revert, dirty and an Apply button enabled only then; a value of the app's own
 * (format, parse, check, a set that refuses); GUI_BIND_NOW written as the widget is left (and not while wrong);
 * gui_bind_changed and gui_bind_refresh; bound widgets removed, and a window with binders closed. B2: settings
 * bound by the schema (a choice's items, a spin box's range, a check box of two words, a field's length, the
 * tooltip); written by apply, refused by cfg_check's reason; a check box keeping a setting's other word; the section
 * watched; a setting changed elsewhere shown at once in a widget the user hasn't changed, and not in one the user has
 * (the status bar says so). B3: a table of the app's in a grid, a list's, a choice's and a combo box's items and a form
 * of its current element: the list's choice moving the grid's row and the form; the form's change written as another
 * element is chosen, a wrong one holding the move back; a cell edited in the grid (its member's range and check, the
 * form and the list following); the grid sorted by the toolkit, the current element kept; rows added through the new
 * row and deleted by Del (the table's add and del), the index kept; elements added in code (gui_bind_changed). B4:
 * values written in the order bound; the app's own changes making a binder dirty (gui_bind_touch); Apply greyed with
 * the keyboard giving it to OK; a window told the keyboard moved (on_focus); every section watched past the eighth; an
 * empty setting of lines right. Cards (2026-12-18): a combo box bound to a text setting of a class, its items' values. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/config.h>
#include <glos/gui.h>

#include "../../sdk/gui/guiint.h"

static int fails;

#define CHECK(c, ...) do { if (!(c)) { printf("bind_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static void typed(struct gui_widget *w, const char *text)      /* as the user changes it */
{
    gui_set_text(w, text);
    gui_send(w, GUI_ON_CHANGE);
}

static void turned(struct gui_widget *w, int value)            /* a spin box, a choice or a check box, by the user */
{
    if (!strcmp(w->cls->name, "check")) {
        gui_set_checked(w, value);
        gui_send(w, GUI_ON_CHANGE);
    } else {
        gui_set_value(w, value);
        gui_send(w, !strcmp(w->cls->name, "choice") ? GUI_ON_SELECT : GUI_ON_CHANGE);
    }
}

static int text_is(struct gui_widget *w, const char *t) { return !strcmp(gui_get_text(w), t); }

/* ---- a value of the app's own: a colour, 00RRGGBBh, shown as #RRGGBB */
static unsigned colour = 0x336699;
static int colour_sets;

static void col_get(void *ctx, char *out, int room) { (void)ctx; snprintf(out, (size_t)room, "%06X", colour); }

static int col_set(void *ctx, const char *v, char *why, int room)
{
    (void)ctx;
    if (!strcmp(v, "000000")) {                 /* (the app refuses black when it is written) */
        snprintf(why, (size_t)room, "No black");
        return -1;
    }
    colour = (unsigned)strtoul(v, NULL, 16);
    colour_sets++;
    return 0;
}

static void col_format(void *ctx, const char *v, char *out, int room) { (void)ctx; snprintf(out, (size_t)room, "#%s", v); }

static int col_parse(void *ctx, const char *shown, char *out, int room, char *why, int wroom)
{
    int i;
    (void)ctx;
    if (*shown == '#')
        shown++;
    for (i = 0; i < 6; i++)
        if (!((shown[i] >= '0' && shown[i] <= '9') || (shown[i] >= 'A' && shown[i] <= 'F')))
            break;
    if (i < 6 || shown[6]) {
        snprintf(why, (size_t)wroom, "Six hexadecimal digits");
        return -1;
    }
    snprintf(out, (size_t)room, "%s", shown);
    return 0;
}

static int col_check(void *ctx, const char *v, char *why, int room)
{
    (void)ctx;
    if (strcmp(v, "FFFFFF"))
        return 0;
    snprintf(why, (size_t)room, "Not white");
    return -1;
}

static int no_sevens(struct gui_widget *w, const char *text, char *why, int room, void *ctx)   /* a widget's own */
{
    (void)w, (void)ctx;
    if (!strchr(text, '7'))
        return 0;
    snprintf(why, (size_t)room, "No sevens");
    return -1;
}

static void values(void)
{
    struct gui_window *win = gui_window("values", 400, 300, 0);
    struct gui_widget *root = win->root, *spin, *num, *name, *flag, *money, *size, *date, *time, *dt, *apply, *hex,
        *status;
    struct gui_binder *b = gui_binder(win, 0);
    static const struct gui_value cv = { sizeof cv, col_get, col_set, col_format, col_parse, col_check, NULL };
    int age = 42, cents = 1234567, bytes = 1536, day = 20261215, at = 140500, born = 19990101;
    char who[8] = "Ada";
    unsigned flags = 4;

    spin = gui_spin(root, 0, 200, 0);
    num = gui_field(root, 10);
    name = gui_field(root, 10);
    flag = gui_check(root, "Flag", 0);
    money = gui_field(root, 12);
    size = gui_field(root, 12);
    date = gui_label(root, "");
    time = gui_field(root, 8);
    dt = gui_date_field(root, 20000101);
    hex = gui_field(root, 8);
    apply = gui_button(root, "Apply", NULL, 0);
    status = gui_status(win);
    gui_set_text(status, "Ready");
    gui_place(root, 0, 0, win->w, win->h);
    CHECK(b != NULL, "no binder");

    /* Bound: each shows its value at once; an int in a spin box and a field. */
    CHECK(gui_bind_int(b, spin, &age) == 0 && gui_bind_int(b, num, &age) == 0, "an int not bound");
    CHECK(gui_value(spin) == 42 && text_is(num, "42"), "shown: %d, \"%s\"", gui_value(spin), gui_get_text(num));
    CHECK(gui_bind_text(b, name, who, sizeof who) == 0 && text_is(name, "Ada"), "a text: \"%s\"", gui_get_text(name));
    CHECK(gui_bind_flag(b, flag, &flags, 4) == 0 && gui_checked(flag), "a flag");
    CHECK(gui_bind_flag(b, num, &flags, 4) == -1, "a flag bound to a field");
    CHECK(gui_bind_int(b, gui_sep(root), &age) == -1, "an int bound to a line");
    CHECK(!gui_bind_dirty(b), "dirty before anything changed");
    gui_bind_enable(b, apply);
    CHECK(apply->flags & GUI_DISABLED, "Apply enabled with nothing changed");

    /* Formats. */
    CHECK(gui_bind_int(b, money, &cents) == 0 && gui_bind_format(b, money, GUI_FMT_NUMBER, 2) == 0
          && text_is(money, "12,345.67"), "a number's format: \"%s\"", gui_get_text(money));
    CHECK(gui_bind_int(b, size, &bytes) == 0 && gui_bind_format(b, size, GUI_FMT_SIZE, 0) == 0 && text_is(size, "1.5 KB"),
          "a size: \"%s\"", gui_get_text(size));
    CHECK(gui_bind_format(b, date, GUI_FMT_DATE, 0) == -1, "a format for a widget not bound");
    CHECK(gui_bind_int(b, date, &day) == 0 && gui_bind_format(b, date, GUI_FMT_DATE, 0) == 0
          && text_is(date, "2026-12-15"), "a date in a label: \"%s\"", gui_get_text(date));
    CHECK(gui_bind_int(b, time, &at) == 0 && gui_bind_format(b, time, GUI_FMT_TIME, 0) == 0 && text_is(time, "14:05"),
          "a time: \"%s\"", gui_get_text(time));
    CHECK(gui_bind_int(b, dt, &born) == 0 && gui_datetime_get(dt) == 19990101, "a date field: %d", gui_datetime_get(dt));

    /* Two widgets on one value follow each other at once; the value written only by apply. */
    turned(spin, 43);
    CHECK(text_is(num, "43") && age == 42 && gui_bind_dirty(b) && !(apply->flags & GUI_DISABLED),
          "the spin box: the field \"%s\", age %d, dirty %d", gui_get_text(num), age, gui_bind_dirty(b));
    typed(num, "50");
    CHECK(gui_value(spin) == 50 && age == 42, "the field: the spin %d", gui_value(spin));
    typed(num, "42");
    CHECK(!gui_bind_dirty(b) && apply->flags & GUI_DISABLED, "back to its value: still dirty");
    typed(num, "44");
    typed(name, "Grace");
    turned(flag, 0);
    CHECK(gui_bind_apply(b) == 0 && age == 44 && !strcmp(who, "Grace") && flags == 0 && !gui_bind_dirty(b)
          && apply->flags & GUI_DISABLED, "applied: %d \"%s\" %u", age, who, flags);

    /* What isn't a value: dirty, nothing written while it is wrong, marked and revealed; then reverted. */
    typed(num, "12x");
    CHECK(gui_bind_dirty(b) && gui_value(spin) == 44, "a field's text that isn't a number");
    typed(money, "1,000.5");
    CHECK(gui_bind_apply(b) == -1 && age == 44 && cents == 1234567 && gui_marked(num) && win->focus == num
          && !strcmp(gui_tip_of(num), "A number, please"), "applied with a wrong one: %d %d", age, cents);
    CHECK(!strcmp(gui_get_text(status), "A number, please"), "the status bar: %s", gui_get_text(status));
    typed(num, "45");
    CHECK(!gui_marked(num), "put right: still marked");
    CHECK(gui_bind_apply(b) == 0 && age == 45 && cents == 100050 && text_is(money, "1,000.50"), "applied: %d %d \"%s\"",
          age, cents, gui_get_text(money));
    typed(money, "1.234");
    CHECK(gui_bind_apply(b) == -1 && !strcmp(gui_tip_of(money), "At most 2 places after the mark"), "three places: %s",
          gui_tip_of(money) ? gui_tip_of(money) : "(none)");
    gui_bind_revert(b);
    CHECK(text_is(money, "1,000.50") && !gui_marked(money) && !gui_bind_dirty(b), "reverted: \"%s\"",
          gui_get_text(money));
    typed(num, "99999999999");
    CHECK(gui_bind_apply(b) == -1 && !strcmp(gui_tip_of(num), "Too large a number"), "past an int: %s",
          gui_tip_of(num) ? gui_tip_of(num) : "(none)");
    gui_bind_revert(b);

    /* Sizes, dates and times read back; a text past its room. */
    typed(size, "2 MB");
    CHECK(gui_bind_apply(b) == 0 && bytes == 2097152 && text_is(size, "2.0 MB"), "2 MB: %d \"%s\"", bytes,
          gui_get_text(size));
    typed(size, "640");
    CHECK(gui_bind_apply(b) == 0 && bytes == 640 && text_is(size, "640 bytes"), "640: %d", bytes);
    typed(size, "1.5 parsecs");
    CHECK(gui_bind_apply(b) == -1 && bytes == 640, "a size's unit");
    gui_bind_revert(b);
    typed(time, "9:30");
    CHECK(gui_bind_apply(b) == 0 && at == 93000 && text_is(time, "09:30"), "a time: %d", at);
    typed(time, "25:00");
    CHECK(gui_bind_apply(b) == -1, "25 o'clock");
    gui_bind_revert(b);
    typed(name, "Margaret");
    CHECK(gui_bind_apply(b) == -1 && !strcmp(gui_tip_of(name), "At most 7 characters") && !strcmp(who, "Grace"),
          "past its room: %s", who);
    gui_bind_revert(b);

    /* The widget's own check first, then the value's. */
    gui_set_check(num, no_sevens, NULL);
    typed(num, "47");
    CHECK(gui_bind_apply(b) == -1 && !strcmp(gui_tip_of(num), "No sevens") && age == 45, "its own check");
    gui_bind_revert(b);
    gui_set_check(num, NULL, NULL);

    /* A value of the app's own: shown by its format, read by its parse, its check, its set's refusal. */
    CHECK(gui_bind_value(b, hex, &cv) == 0 && text_is(hex, "#336699"), "a value: \"%s\"", gui_get_text(hex));
    typed(hex, "#12345");
    CHECK(gui_bind_apply(b) == -1 && !strcmp(gui_tip_of(hex), "Six hexadecimal digits"), "its parse");
    typed(hex, "FFFFFF");
    CHECK(gui_bind_apply(b) == -1 && !strcmp(gui_tip_of(hex), "Not white") && colour == 0x336699, "its check");
    typed(hex, "#000000");
    CHECK(gui_bind_apply(b) == -1 && !strcmp(gui_tip_of(hex), "No black") && colour == 0x336699, "its set's refusal");
    typed(hex, "00FF00");
    CHECK(gui_bind_apply(b) == 0 && colour == 0x00FF00 && text_is(hex, "#00FF00") && !gui_marked(hex),
          "written: %06X", colour);

    /* Changed in code: shown when the app says so (a change of the user's given up); refresh keeps the user's. */
    age = 60;
    CHECK(gui_value(spin) == 45, "shown before it was said");
    gui_bind_changed(b, &age);
    CHECK(gui_value(spin) == 60 && text_is(num, "60"), "changed: %d", gui_value(spin));
    typed(name, "Ann");
    cents = 5;
    strcpy(who, "Bob");
    gui_bind_refresh(b);
    CHECK(text_is(money, "0.05") && text_is(name, "Ann"), "refreshed: \"%s\" \"%s\"", gui_get_text(money),
          gui_get_text(name));
    gui_bind_revert(b);
    CHECK(text_is(name, "Bob"), "reverted to the code's: \"%s\"", gui_get_text(name));

    /* Removed: its binding gone with it, the other widget on the value still bound. */
    gui_remove(num);
    turned(spin, 61);
    CHECK(gui_bind_apply(b) == 0 && age == 61, "after a widget went: %d", age);
    gui_remove(apply);
    typed(name, "Cy");
    CHECK(gui_bind_dirty(b), "dirty after the Apply button went");
    gui_close(win);
}

/* GUI_BIND_NOW: written as the widget is left, if right; not while wrong. */
static void now(void)
{
    struct gui_window *win = gui_window("now", 300, 200, 0);
    struct gui_widget *a = gui_field(win->root, 8), *c = gui_field(win->root, 8);
    struct gui_binder *b = gui_binder(win, GUI_BIND_NOW), *b2 = gui_binder(win, 0);
    int n = 1, m = 2;
    gui_bind_int(b, a, &n);
    CHECK(gui_bind_int(b2, a, &m) == -1, "bound in a second binder too");
    CHECK(gui_bind_int(b2, c, &m) == 0, "a second binder");
    gui_focus(a);
    typed(a, "7");
    CHECK(n == 1, "written before it was left");
    gui_focus(c);
    CHECK(n == 7 && !gui_bind_dirty(b), "left: not written (%d)", n);
    gui_focus(a);
    typed(a, "x");
    gui_focus(c);
    CHECK(n == 7 && gui_marked(a) && gui_bind_dirty(b), "left wrong: %d", n);
    gui_close(win);
}

int shim_watched(const char *section);          /* (glosshim.c's) */

static void told(const char *section, const char *key)  /* GLOS_EV_SETTING, as GLOS gives it to the app */
{
    struct glos_ev_setting ev;
    memset(&ev, 0, sizeof ev);
    ev.ev.size = sizeof ev;
    ev.ev.kind = GLOS_EV_SETTING;
    snprintf(ev.section, sizeof ev.section, "%s", section);
    snprintf(ev.key, sizeof ev.key, "%s", key);
    gui_bind_ops->setting(&ev.ev);
}

static int setting_is(const char *section, const char *key, const char *v)
{
    char t[200];
    return glos_setting_get(section, key, t, sizeof t, NULL) == 0 && !strcmp(t, v);
}

static void settings(void)
{
    struct gui_window *win = gui_window("settings", 400, 300, 0);
    struct gui_widget *root = win->root, *saver, *word, *vol, *vol2, *usb, *host, *direct, *status;
    struct gui_binder *b = gui_binder(win, 0);
    const char *items[16];
    char why[160];
    int chars;

    saver = gui_choice(root, 10);
    word = gui_field(root, 14);
    vol = gui_spin(root, 0, 0, 0);
    vol2 = gui_slider(root, 0, 0, 0);
    usb = gui_check(root, "USB 2.0", 0);
    host = gui_field(root, 16);
    direct = gui_check(root, "Direct", 0);
    status = gui_status(win);
    gui_set_text(status, "Ready");
    gui_place(root, 0, 0, win->w, win->h);
    glos_setting_set("program GAME.EXE", "direct", "learned", NULL, why, sizeof why);

    /* Made to fit by the schema, showing the setting. */
    CHECK(gui_bind_setting(b, saver, "saver", "saver") == 0 && gui_res_choice(saver, &chars, items, 16) == 6
          && !strcmp(items[1], "stars") && gui_value(saver) == 0, "a choice's items from the schema");
    CHECK(gui_bind_setting(b, word, "saver", "text") == 0 && !strcmp(gui_get_text(word), "GLOS") && word->ext->limit == 12,
          "a field: \"%s\", limit %d", gui_get_text(word), word->ext->limit);
    CHECK(gui_bind_setting(b, vol, "sound", "volume") == 0 && gui_value(vol) == 100, "a spin box: %d", gui_value(vol));
    gui_set_value(vol, 500);
    CHECK(gui_value(vol) == 100, "the spin box's range not the schema's: %d", gui_value(vol));
    CHECK(gui_bind_setting(b, vol2, "sound", "volume") == 0 && gui_value(vol2) == 100, "a slider");
    CHECK(gui_bind_setting(b, usb, "usb", "ehci") == 0 && !gui_checked(usb), "a check box of off|on");
    CHECK(gui_bind_setting(b, host, "net", "hostname") == 0 && !strcmp(gui_get_text(host), "glos"), "the host's name");
    CHECK(gui_bind_setting(b, direct, "program GAME.EXE", "direct") == 0 && gui_checked(direct), "learned: ticked");
    CHECK(gui_bind_setting(b, gui_check(root, "x", 0), "saver", "saver") == -1, "a check box for a choice of six");
    CHECK(gui_bind_setting(b, gui_field(root, 4), "saver", "nosuch") == -1, "no such setting");
    CHECK(gui_bind_setting(b, gui_spin(root, 0, 9, 0), "saver", "text") == -1, "a spin box for a text");
    CHECK(gui_tip_of(usb) && strstr(gui_tip_of(usb), "Takes effect when GLOS next starts."), "the tooltip: %s",
          gui_tip_of(usb) ? gui_tip_of(usb) : "(none)");
    CHECK(shim_watched("saver") && shim_watched("sound") && shim_watched("usb") && shim_watched("net"),
          "the sections not watched");

    /* Written by apply, in the setting's words; two widgets on one setting; a refusal is cfg_check's reason. */
    turned(saver, 1);
    turned(vol, 30);
    CHECK(gui_value(vol2) == 30, "the slider didn't follow: %d", gui_value(vol2));
    turned(usb, 1);
    typed(host, "bad name");
    CHECK(gui_bind_apply(b) == -1 && gui_marked(host) && !strcmp(gui_tip_of(host), "Letters, digits and hyphens only")
          && setting_is("saver", "saver", "blank"), "a wrong host's name: %s", gui_tip_of(host) ? gui_tip_of(host) : "");
    typed(host, "glos-pc");
    CHECK(gui_bind_apply(b) == 0 && setting_is("saver", "saver", "stars") && setting_is("sound", "volume", "30")
          && setting_is("usb", "ehci", "on") && setting_is("net", "hostname", "glos-pc") && !gui_bind_dirty(b),
          "applied");
    turned(vol, 40);                            /* (direct untouched: its word kept as the rest is written) */
    CHECK(gui_bind_apply(b) == 0 && setting_is("program GAME.EXE", "direct", "learned"), "learned kept");
    turned(direct, 0);
    CHECK(gui_bind_apply(b) == 0 && setting_is("program GAME.EXE", "direct", "0"), "direct off");

    /* Changed elsewhere: shown at once where the user changed nothing; the user's kept where they did. */
    glos_setting_set("saver", "saver", "pipes", NULL, why, sizeof why);
    told("saver", "saver");
    CHECK(gui_value(saver) == 2 && !gui_bind_dirty(b), "changed elsewhere: %d", gui_value(saver));
    typed(word, "HELLO");
    glos_setting_set("saver", "text", "OTHER", NULL, why, sizeof why);
    told("saver", "text");
    CHECK(!strcmp(gui_get_text(word), "HELLO") && gui_bind_dirty(b)
          && strstr(gui_get_text(status), "changed elsewhere meanwhile"), "the user's kept: \"%s\", %s",
          gui_get_text(word), gui_get_text(status));
    gui_bind_revert(b);
    CHECK(!strcmp(gui_get_text(word), "OTHER"), "reverted to the other's: \"%s\"", gui_get_text(word));
    glos_setting_set("sound", "volume", "70", NULL, why, sizeof why);
    told("SOUND", "VOLUME");                    /* (whatever their case) */
    CHECK(gui_value(vol) == 70 && gui_value(vol2) == 70, "both followed: %d %d", gui_value(vol), gui_value(vol2));
    gui_close(win);
}

/* ---- (B3) a table: people */
struct person { char name[12]; int age; short vip; int hue; };
static struct person folk[8] = { { "Cy", 30, 0, 0 }, { "Ann", 50, 1, 2 }, { "Bob", 40, 0, 1 } };
static int nfolk = 3, folk_dels, folk_no;
static const char *const hues[] = { "Red", "Green", "Blue", NULL };

static int not_13(void *ctx, const void *element, const char *v, char *why, int room)
{
    (void)ctx, (void)element;
    if (atoi(v) != 13)
        return 0;
    snprintf(why, (size_t)room, "Unlucky");
    return -1;
}

static const struct gui_member folk_m[4] = {
    { "Name", GUI_CELL_TEXT, offsetof(struct person, name), sizeof folk[0].name, 80, GUI_COL_EDIT | GUI_COL_SORT, 0, 0,
      0, NULL, NULL, NULL },
    { "Age", GUI_CELL_NUMBER, offsetof(struct person, age), sizeof folk[0].age, 40, GUI_COL_EDIT | GUI_COL_SORT, 0, 120,
      0, NULL, NULL, not_13 },
    { "VIP", GUI_CELL_CHECK, offsetof(struct person, vip), sizeof folk[0].vip, 40, GUI_COL_EDIT, 0, 0, 0, NULL, NULL,
      NULL },
    { "Hue", GUI_CELL_CHOICE, offsetof(struct person, hue), sizeof folk[0].hue, 60, GUI_COL_EDIT | GUI_COL_SORT, 0, 0, 0,
      hues, NULL, NULL } };

static int folk_add(void *ctx)
{
    (void)ctx;
    if (nfolk == 8)
        return -1;
    memset(&folk[nfolk], 0, sizeof folk[0]);
    folk[nfolk].age = 18;
    return nfolk++;
}

static int folk_del(void *ctx, const int *places, int n)
{
    int i, k, kept = 0;
    (void)ctx;
    if (folk_no)
        return -1;
    for (i = 0; i < nfolk; i++) {
        for (k = 0; k < n && places[k] != i; k++)
            ;
        if (k == n)
            folk[kept++] = folk[i];
    }
    nfolk = kept;
    folk_dels += n;
    return 0;
}

static const struct gui_table folk_t = { sizeof folk_t, folk, NULL, &nfolk, sizeof folk[0], folk_m, 4, sizeof folk_m[0],
                                         folk_add, folk_del, NULL };

static void press_key(struct gui_window *win, unsigned key, unsigned ch, unsigned mods)   /* as GLOS's loop gives it */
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

static void moved(struct gui_widget *w, int row)       /* a grid's or a list's row chosen by the user */
{
    gui_vlist_set(w, row);
    gui_send(w, GUI_ON_SELECT);
}

static void tables(void)
{
    struct gui_window *win = gui_window("tables", 500, 400, 0);
    struct gui_widget *root = win->root, *grid, *list, *pick, *hue, *name, *age, *agef, *vip, *combo, *lookup;
    struct gui_binder *b = gui_binder(win, 0);
    struct gui_table bad = folk_t;
    const char *items[8];
    int chars, ix = 1;

    CHECK(gui_bind_grid(b, root, NULL) == NULL, "a grid of no table");
    bad.size = 8;
    CHECK(gui_bind_grid(b, root, &bad) == NULL, "a table shorter than the structure");
    grid = gui_bind_grid(b, root, &folk_t);
    gui_size(grid, 0, 120);
    list = gui_list(root, 1, NULL, NULL);
    pick = gui_choice(root, 8);
    combo = gui_combo(root, 8);
    lookup = gui_choice(root, 8);
    hue = gui_choice(root, 8);
    name = gui_field(root, 12);
    age = gui_spin(root, 0, 0, 0);
    agef = gui_field(root, 6);
    vip = gui_check(root, "VIP", 0);
    CHECK(grid && gui_bind_items(b, list, &folk_t, 0) == 0 && gui_bind_items(b, pick, &folk_t, 0) == 0
          && gui_bind_items(b, combo, &folk_t, 0) == 0 && gui_bind_items(b, lookup, &folk_t, 0) == 0
          && gui_bind_int(b, lookup, &ix) == 0 && gui_bind_member(b, hue, &folk_t, 3) == 0
          && gui_bind_member(b, name, &folk_t, 0) == 0 && gui_bind_member(b, age, &folk_t, 1) == 0
          && gui_bind_member(b, agef, &folk_t, 1) == 0 && gui_bind_member(b, vip, &folk_t, 2) == 0, "not bound");
    CHECK(gui_bind_items(b, name, &folk_t, 0) == -1 && gui_bind_member(b, name, &folk_t, 9) == -1, "bound wrongly");
    gui_show(win, 1);
    gui_place(root, 0, 0, win->w, win->h);
    gui_step(0);

    /* The first element current: the form, the list's and the choice's choice, the grid's row; items made. */
    CHECK(gui_bind_current(b, &folk_t) == 0 && !strcmp(gui_get_text(name), "Cy") && gui_value(age) == 30
          && !strcmp(gui_get_text(agef), "30") && !gui_checked(vip) && gui_value(hue) == 0, "the first element shown");
    CHECK(gui_list_count(list) == 3 && !strcmp(gui_list_cell(list, 1, 0), "Ann") && gui_list_get(list) == 0
          && gui_vlist_get(grid) == 0 && gui_value(pick) == 0 && gui_combo_count(combo) == 3, "the items");
    CHECK(gui_res_choice(hue, &chars, items, 8) == 3 && !strcmp(items[2], "Blue") && gui_value(lookup) == 1,
          "a member's choice made to fit; a lookup");

    /* The list's choice moves the form and the others. */
    moved(list, 1);
    CHECK(gui_bind_current(b, &folk_t) == 1 && !strcmp(gui_get_text(name), "Ann") && gui_value(age) == 50
          && gui_checked(vip) && gui_value(hue) == 2 && gui_vlist_get(grid) == 1 && gui_value(pick) == 1
          && gui_value(lookup) == 1, "the list chose Ann: current %d", gui_bind_current(b, &folk_t));
    turned(lookup, 2);                          /* (a lookup: its value, not the current element) */
    CHECK(gui_bind_current(b, &folk_t) == 1 && gui_bind_apply(b) == 0 && ix == 2, "the lookup moved the current one");

    /* The form's change written as another element is chosen; the list's text follows. */
    typed(name, "Anne");
    turned(age, 51);
    CHECK(!strcmp(folk[1].name, "Ann") && !strcmp(gui_get_text(agef), "51"), "written before the move");
    turned(pick, 2);
    CHECK(gui_bind_current(b, &folk_t) == 2 && !strcmp(folk[1].name, "Anne") && folk[1].age == 51
          && !strcmp(gui_get_text(name), "Bob") && !strcmp(gui_list_cell(list, 1, 0), "Anne") && gui_bind_dirty(b),
          "the choice chose Bob: %s %d", folk[1].name, folk[1].age);

    /* A wrong member holds the move back. */
    typed(agef, "13");
    moved(grid, 0);
    CHECK(gui_bind_current(b, &folk_t) == 2 && gui_vlist_get(grid) == 2 && gui_marked(agef) && folk[2].age == 40
          && !strcmp(gui_tip_of(agef), "Unlucky"), "held back: current %d, row %d", gui_bind_current(b, &folk_t),
          gui_vlist_get(grid));
    typed(agef, "130");
    CHECK(gui_bind_apply(b) == -1 && !strcmp(gui_tip_of(agef), "Between 0 and 120"), "out of range: %s",
          gui_tip_of(agef) ? gui_tip_of(agef) : "");
    typed(agef, "41");
    moved(grid, 0);
    CHECK(gui_bind_current(b, &folk_t) == 0 && folk[2].age == 41 && !gui_marked(agef), "moved: age %d", folk[2].age);
    CHECK(gui_bind_apply(b) == 0 && !gui_bind_dirty(b), "dirty after apply");

    /* A cell edited in the grid: written as it is committed (Enter: then a row down, the form following the grid's
       row), the list following; the current element's cell: the form follows; the member's range and check. */
    gui_focus(grid);
    CHECK(gui_grid_edit(grid, 0, 0) == 0, "no edit");
    typing(win, "rus");
    press_key(win, GUI_K_ENTER, 13, 0);
    CHECK(!strcmp(folk[0].name, "Cyrus") && !strcmp(gui_list_cell(list, 0, 0), "Cyrus") && gui_bind_dirty(b)
          && gui_bind_current(b, &folk_t) == 1 && !strcmp(gui_get_text(name), "Anne"), "the grid's edit: %s, %d \"%s\"",
          folk[0].name, gui_bind_current(b, &folk_t), gui_get_text(name));
    gui_grid_edit(grid, 1, 1);
    press_key(win, GUI_K_BACK, 8, 0), press_key(win, GUI_K_BACK, 8, 0);
    typing(win, "52");
    press_key(win, 0x0F, 9, 0);                 /* (Tab: committed, across) */
    CHECK(folk[1].age == 52 && gui_value(age) == 52 && !strcmp(gui_get_text(agef), "52"), "the current one's cell: %d %d",
          folk[1].age, gui_value(age));
    gui_grid_edit(grid, 1, 1);
    press_key(win, GUI_K_BACK, 8, 0), press_key(win, GUI_K_BACK, 8, 0);
    typing(win, "13");
    press_key(win, GUI_K_ENTER, 13, 0);
    CHECK(folk[1].age == 52 && gui_errors(win) >= 1, "the member's check in the grid: %d", folk[1].age);
    press_key(win, GUI_K_ESC, 27, 0);
    CHECK(gui_bind_apply(b) == 0, "apply");

    /* Sorted by the toolkit: the current element kept (Anne: the first by name, then the last downward). */
    gui_vlist_sort_show(grid, 0, 0);
    gui_send(grid, GUI_ON_SORT);
    CHECK(gui_vlist_get(grid) == 0 && gui_bind_current(b, &folk_t) == 1, "sorted by name: row %d, current %d",
          gui_vlist_get(grid), gui_bind_current(b, &folk_t));
    gui_vlist_sort_show(grid, 0, 1);
    gui_send(grid, GUI_ON_SORT);
    CHECK(gui_vlist_get(grid) == 2, "sorted downward: row %d", gui_vlist_get(grid));
    moved(grid, 1);                             /* (downward: Cyrus, Bob, Anne) */
    CHECK(gui_bind_current(b, &folk_t) == 2 && !strcmp(gui_get_text(name), "Bob"), "row 1 downward: %d",
          gui_bind_current(b, &folk_t));

    /* A new row: the table's add, then the edit's set; Del: the table's del, the index kept. */
    gui_focus(grid);
    CHECK(gui_grid_edit(grid, 3, 0) == 0, "no edit in the new row");
    typing(win, "Dee");
    press_key(win, GUI_K_ENTER, 13, 0);
    CHECK(nfolk == 4 && !strcmp(folk[3].name, "Dee") && gui_list_count(list) == 4 && gui_bind_current(b, &folk_t) == 3,
          "added: %d %s, current %d", nfolk, folk[3].name, gui_bind_current(b, &folk_t));
    gui_focus(grid);
    gui_grid_go(grid, 1, 0);                    /* (Bob) */
    folk_no = 1;
    press_key(win, GUI_K_DEL, 0, 0);
    CHECK(nfolk == 4, "deleted though refused");
    folk_no = 0;
    press_key(win, GUI_K_DEL, 0, 0);
    CHECK(nfolk == 3 && folk_dels == 1 && strcmp(folk[1].name, "Bob") && gui_list_count(list) == 3, "Del: %d", nfolk);
    CHECK(gui_bind_current(b, &folk_t) >= 0 && !strcmp(gui_get_text(name), folk[gui_bind_current(b, &folk_t)].name),
          "after Del the form shows %s", gui_get_text(name));

    /* Added in code: shown when the app says so. */
    folk_add(NULL);
    strcpy(folk[3].name, "Eve");
    CHECK(gui_list_count(list) == 3, "shown before it was said");
    gui_bind_changed(b, &nfolk);
    CHECK(gui_list_count(list) == 4 && !strcmp(gui_list_cell(list, 3, 0), "Eve") && gui_bind_go(b, &folk_t, 3) == 0
          && !strcmp(gui_get_text(name), "Eve") && gui_bind_go(b, &folk_t, 9) == -1, "added in code");
    gui_close(win);
}

/* ---- (B4, the Control Panel's needs) values written in the order bound; the app's own changes (gui_bind_touch); Apply
   greyed with the keyboard: the keyboard to the default button; the window told the keyboard moved (on_focus); every
   section watched past GLOS_WATCH_MAX; an empty setting of lines right */
static char order[8];
static int norder;

static void ord_get(void *ctx, char *out, int room) { (void)ctx; snprintf(out, (size_t)room, "%s", "x"); }

static int ord_set(void *ctx, const char *v, char *why, int room)
{
    (void)v, (void)why, (void)room;
    if (norder < (int)sizeof order - 1)
        order[norder++] = *(const char *)ctx;
    return 0;
}

static struct gui_widget *focused;
static void on_focus(struct gui_window *w, struct gui_widget *to) { (void)w; focused = to; }

static void b4(void)
{
    struct gui_window *win = gui_window("b4", 400, 300, 0);
    struct gui_widget *root = win->root, *f[3], *ok, *apply, *env, *other;
    struct gui_binder *b = gui_binder(win, 0);
    static const char names[3] = { 'a', 'b', 'c' };
    static struct gui_value v[3];
    static const char *const nine[][2] = { { "display", "gpu_watchdog" }, { "input", "repeat_rate" },
        { "joystick", "map" }, { "time", "server" }, { "region", "decimal" } };
    int i;
    for (i = 0; i < 3; i++) {
        memset(&v[i], 0, sizeof v[i]);
        v[i].size = sizeof v[i], v[i].get = ord_get, v[i].set = ord_set, v[i].ctx = (void *)&names[i];
        f[i] = gui_field(root, 8);
    }
    env = gui_editor(root);
    other = gui_field(root, 8);
    ok = gui_button(root, "OK", NULL, 0);
    ok->flags |= GUI_DEFAULT;
    apply = gui_button(root, "Apply", NULL, 0);
    gui_place(root, 0, 0, win->w, win->h);

    /* Written in the order bound (c bound first here: the list isn't the newest first). */
    CHECK(gui_bind_value(b, f[2], &v[2]) == 0 && gui_bind_value(b, f[0], &v[0]) == 0 && gui_bind_value(b, f[1], &v[1]) == 0,
          "values not bound");
    typed(f[0], "1"), typed(f[1], "1"), typed(f[2], "1");
    CHECK(gui_bind_apply(b) == 0 && !strcmp(order, "cab"), "written in the order %s, not c a b", order);

    /* The app's own change: dirty, Apply usable, until apply or revert. */
    gui_bind_enable(b, apply);
    CHECK(apply->flags & GUI_DISABLED, "Apply usable with nothing changed");
    gui_bind_touch(b);
    CHECK(gui_bind_dirty(b) && !(apply->flags & GUI_DISABLED), "touched: not dirty, or Apply greyed");
    gui_bind_revert(b);
    CHECK(!gui_bind_dirty(b) && apply->flags & GUI_DISABLED, "touched, reverted: still dirty");

    /* Apply greyed while it has the keyboard: the keyboard to OK; the window told each move. */
    win->on_focus = on_focus;
    gui_bind_touch(b);
    gui_focus(apply);
    CHECK(focused == apply, "on_focus not told");
    CHECK(gui_bind_apply(b) == 0 && apply->flags & GUI_DISABLED && win->focus == ok && focused == ok,
          "greyed with the keyboard: the keyboard to %p, not OK", (void *)win->focus);
    win->on_focus = NULL;

    /* An empty setting of lines (no lines) is right: the binder's check, as gui_check_setting's. */
    CHECK(gui_bind_setting(b, env, "program GAME.EXE", "env") == 0 && gui_check_all(win) == 0 && !gui_marked(env),
          "an empty environment refused: %s", gui_tip_of(env) ? gui_tip_of(env) : "");

    /* Past GLOS_WATCH_MAX sections (five here, five before): every section watched. */
    for (i = 0; i < 5; i++)
        CHECK(gui_bind_setting(b, i ? gui_field(root, 8) : other, nine[i][0], nine[i][1]) == 0, "%s not bound", nine[i][0]);
    CHECK(shim_watched("region") && shim_watched("editor"), "the ninth section and the rest not watched");
    gui_close(win);
}

/* ---- (2026-12-18, the Control Panel's cards) a combo box bound to a text setting of a class ([display] card,
   pciaddr): the class's name is no item; an item with a value of its own (gui_combo_add_value) shows its text in the
   list and puts its value in the field when chosen, the binder taking the value; typing finds an item by its value's
   beginning too */
static void cards(void)
{
    struct gui_window *win = gui_window("cards", 400, 200, 0);
    struct gui_widget *card = gui_combo(win->root, 30);
    struct gui_binder *b = gui_binder(win, 0);
    char why[160];
    gui_show(win, 1);
    gui_place(win->root, 0, 0, win->w, win->h);
    gui_step(0);
    CHECK(gui_bind_setting(b, card, "display", "card") == 0 && gui_combo_count(card) == 0 && text_is(card, "auto"),
          "a text's class an item: %d items, \"%s\"", gui_combo_count(card), gui_get_text(card));
    gui_combo_add(card, "auto");
    gui_combo_add_value(card, "01:00.0  Matrox MGA G400/G450", "01:00.0");
    gui_combo_add_value(card, "Davicom DM9102", "00:0b.0");    /* (a text that doesn't begin with its value) */
    CHECK(gui_combo_count(card) == 3 && !strcmp(gui_combo_item(card, 1), "01:00.0  Matrox MGA G400/G450"),
          "the items: %d", gui_combo_count(card));
    gui_focus(card);
    press_key(win, GUI_K_F4, 0, 0);             /* (dropped; Down twice: the card; Enter takes it) */
    press_key(win, GUI_K_DOWN, 0, 0), press_key(win, GUI_K_DOWN, 0, 0);
    press_key(win, GUI_K_ENTER, 13, 0);
    CHECK(text_is(card, "01:00.0") && gui_bind_dirty(b) && !gui_marked(card), "chosen: \"%s\"", gui_get_text(card));
    CHECK(gui_bind_apply(b) == 0 && setting_is("display", "card", "01:00.0"), "the card's address not written");
    gui_set_text(card, "");                     /* (typed: the beginning of its value finds it; Down, Enter) */
    typing(win, "00:");
    press_key(win, GUI_K_DOWN, 0, 0);
    press_key(win, GUI_K_ENTER, 13, 0);
    CHECK(text_is(card, "00:0b.0"), "found by its value: \"%s\"", gui_get_text(card));
    glos_setting_set("display", "card", NULL, NULL, why, sizeof why);
    gui_step(0);                                /* (the dropped lists closed: gui_close_later's) */
    gui_close(win);
}

void glosshim_unit(int bpp);                     /* (glosshim.c's: a screen for a unit test's windows) */

int main(void)
{
    char *argv[] = { "C:\\GLOS\\BIND.EXE", NULL };
    glosshim_unit(16);
    if (gui_init(1, argv) != 0)
        return printf("bind_test: no gui_init\n"), 1;
    values();
    now();
    settings();
    tables();
    b4();
    cards();
    printf("bind_test: %s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
