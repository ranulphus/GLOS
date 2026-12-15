/* bind_test.c - data binding (make host-test; docs/v1/toolkit-parity-plan.md 4, steps B1-B3). B1: an int bound to a
 * spin box and to a field follow each other at once; a text and a flag; the formats both ways (the region's numbers,
 * sizes, dates, times) and their refusals; apply (checks first: nothing written while anything is wrong; the widget's
 * own check before the value's), revert, dirty and an Apply button enabled only then; a value of the app's own
 * (format, parse, check, a set that refuses); GUI_BIND_NOW written as the widget is left (and not while wrong);
 * gui_bind_changed and gui_bind_refresh; bound widgets removed, and a window with binders closed. B2: settings
 * bound by the schema (a choice's items, a spin box's range, a check box of two words, a field's length, the
 * tooltip); written by apply, refused by cfg_check's reason; a check box keeping a setting's other word; the section
 * watched; a setting changed elsewhere shown at once in a widget the user hasn't changed, and not in one the user has
 * (the status bar says so). */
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

int main(void)
{
    values();
    now();
    settings();
    printf("bind_test: %s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
