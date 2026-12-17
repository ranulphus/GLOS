/* check_test.c - checks and their marks (make host-test; docs/v1/toolkit-parity-plan.md 3, step V3). The toolkit's
 * checks (a port, a host's name, a host and port, a server (V4), an address, a DOS name, a path, a setting as SET
 * checks it, a setting of lines in an editor line by line), each
 * with an empty value wanted or optional. Then a window's: a field the keyboard only passes through isn't marked; one
 * changed and left is (its reason its tooltip, and on the status bar while it has the keyboard, the bar's text put
 * back after); a default button and one with GUI_CHECKS held back while anything is wrong, the first wrong widget
 * given the keyboard (one on a page of tabs not shown: the page chosen), a cancel button and a plain one never, a
 * button on a page of tabs checking that page and one under the pages the whole window; a
 * marked widget checked again as it changes; a template partly filled wrong, empty right; a spin box's check given
 * its number; the app's own mark (gui_error) shown, holding nothing back, gone with a change; widgets disabled or
 * hidden by the app not checked; a check taken away takes its mark. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/config.h>
#include <glos/gui.h>

#include "../../sdk/gui/guiint.h"

static int fails, clicks[8];

#define CHECK(c, ...) do { if (!(c)) { printf("check_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static void on_button(struct gui_widget *w, int what) { if (what == GUI_ON_CLICK) clicks[w->id]++; }

static int even(struct gui_widget *w, const char *text, char *why, int room, void *ctx)
{
    (void)w, (void)ctx;
    if (atoi(text) % 2 == 0)
        return 0;
    snprintf(why, (size_t)room, "odd: %s", text);
    return -1;
}

static int is(gui_check_fn fn, const char *text, void *ctx)      /* 0 right, -1 wrong with a reason */
{
    char why[160];
    int r;
    why[0] = 0;
    r = fn(NULL, text, why, sizeof why, ctx);
    if (r && !why[0])
        return -2;                              /* (wrong with no reason: a failure of its own) */
    return r;
}

static void typed(struct gui_widget *w, const char *text)      /* as the user changes it */
{
    gui_set_text(w, text);
    gui_send(w, GUI_ON_CHANGE);
}

int main(void)
{
    struct gui_window *win = gui_window("checks", 320, 240, 0);
    struct gui_window *sw;
    struct gui_widget *a, *b, *c, *d, *ok, *save, *cancel, *plain, *status, *tabs, *page2, *apply, *s;
    char why[160];

    /* ---- the toolkit's checks */
    CHECK(is(gui_check_port, "22", NULL) == 0 && is(gui_check_port, "65535", NULL) == 0, "port: right ones");
    CHECK(is(gui_check_port, "0", NULL) == -1 && is(gui_check_port, "65536", NULL) == -1
          && is(gui_check_port, "22a", NULL) == -1 && is(gui_check_port, "", NULL) == -1, "port: wrong ones");
    CHECK(is(gui_check_port, "", GUI_CHECK_OPTIONAL) == 0, "port: empty and optional");
    CHECK(is(gui_check_host, "glos-pc", NULL) == 0 && is(gui_check_host, "-pc", NULL) == -1
          && is(gui_check_host, "a b", NULL) == -1 && is(gui_check_host, "", NULL) == -1
          && is(gui_check_host, "", GUI_CHECK_OPTIONAL) == 0, "host");
    why[0] = 0;
    gui_check_host(NULL, "a b", why, sizeof why, NULL);
    CHECK(!strcmp(why, "Letters, digits and hyphens only"), "host's reason, begun with a capital: %s", why);
    CHECK(is(gui_check_hostport, "example.com:22", NULL) == 0 && is(gui_check_hostport, "a:0", NULL) == -1, "hostport");
    CHECK(is(gui_check_server, "irc.libera.chat", NULL) == 0 && is(gui_check_server, "127.0.0.1", NULL) == 0
          && is(gui_check_server, "localhost", NULL) == 0 && is(gui_check_server, "a-1.b2", NULL) == 0
          && is(gui_check_server, "1e100.net", NULL) == 0 && is(gui_check_server, "", GUI_CHECK_OPTIONAL) == 0,
          "server: right ones");
    CHECK(is(gui_check_server, "", NULL) == -1 && is(gui_check_server, "a b", NULL) == -1
          && is(gui_check_server, "host:22", NULL) == -1 && is(gui_check_server, "me@host", NULL) == -1
          && is(gui_check_server, "a..b", NULL) == -1 && is(gui_check_server, ".a", NULL) == -1
          && is(gui_check_server, "a.", NULL) == -1 && is(gui_check_server, "-a.b", NULL) == -1
          && is(gui_check_server, "a-.b", NULL) == -1 && is(gui_check_server, "999.0.0.1", NULL) == -1
          && is(gui_check_server, "10.0.0", NULL) == -1, "server: wrong ones");
    CHECK(is(gui_check_ipv4, "10.0.0.1", NULL) == 0 && is(gui_check_ipv4, "10.0.0", NULL) == -1
          && is(gui_check_ipv4, "", GUI_CHECK_OPTIONAL) == 0 && is(gui_check_ipv4, "", NULL) == -1, "ipv4");
    CHECK(is(gui_check_dosname, "NOTES.TXT", NULL) == 0 && is(gui_check_dosname, "NOTES", NULL) == 0
          && is(gui_check_dosname, "A~1.B$", NULL) == 0, "dosname: right ones");
    CHECK(is(gui_check_dosname, "TOOLONGNAME.TXT", NULL) == -1 && is(gui_check_dosname, "A.TEXT", NULL) == -1
          && is(gui_check_dosname, "A B", NULL) == -1 && is(gui_check_dosname, ".", NULL) == -1
          && is(gui_check_dosname, ".TXT", NULL) == -1 && is(gui_check_dosname, "A.B.C", NULL) == -1
          && is(gui_check_dosname, "A*", NULL) == -1, "dosname: wrong ones");
    CHECK(is(gui_check_path, "C:\\GLOS\\NOTES.TXT", NULL) == 0 && is(gui_check_path, "NOTES.TXT", NULL) == 0
          && is(gui_check_path, "..\\X", NULL) == 0 && is(gui_check_path, "C:\\", NULL) == 0
          && is(gui_check_path, "C:\\GLOS\\", NULL) == 0 && is(gui_check_path, "c:", NULL) == 0, "path: right ones");
    CHECK(is(gui_check_path, "C:\\A*B", NULL) == -1 && is(gui_check_path, "C:\\\\A", NULL) == -1
          && is(gui_check_path, "C:\\LONGFILENAME\\X", NULL) == -1 && is(gui_check_path, "1:\\X", NULL) == -1,
          "path: wrong ones");

    /* ---- a setting's, by name (gui_check_setting(w, section, key): the toolkit's own schema, so struct cfg_key never
       crosses its ABI): as SET checks [net] hostname, in a window of its own */
    sw = gui_window("setting", 200, 80, 0);
    s = gui_field(sw->root, 16);
    gui_place(sw->root, 0, 0, sw->w, sw->h);
    CHECK(gui_check_setting(s, "net", "hostname") == 0 && s->ext && s->ext->check, "setting: set");
    CHECK(s->ext && s->ext->check && is(s->ext->check, "glos", s->ext->check_ctx) == 0
          && is(s->ext->check, "", s->ext->check_ctx) == -1 && is(s->ext->check, "a b", s->ext->check_ctx) == -1,
          "setting: as SET checks it");
    gui_set_text(s, "a b");
    CHECK(gui_check_all(sw) == -1 && gui_errors(sw) == 1 && gui_tip_of(s)
          && !strcmp(gui_tip_of(s), "Letters, digits and hyphens only"), "setting: marked, %s",
          gui_tip_of(s) ? gui_tip_of(s) : "(no reason)");
    gui_set_text(s, "glos-pc");
    CHECK(gui_check_all(sw) == 0 && gui_errors(sw) == 0, "setting: put right, %d marks", gui_errors(sw));
    CHECK(gui_check_setting(s, "net", "no_such_key") == -1 && gui_check_setting(s, NULL, "hostname") == -1
          && gui_check_setting(s, "net", NULL) == -1 && gui_check_setting(NULL, "net", "hostname") == -1,
          "setting: no such setting refused");
    CHECK(s->ext && s->ext->check_ctx == (void *)cfg_find("net", "hostname"), "setting: a refusal changed its check");
    gui_close(sw);
    /* (V4) a setting of lines in an editor: line by line, CRs and empty lines left out, as SET is given them */
    sw = gui_window("lines", 200, 80, 0);
    s = gui_editor(sw->root);
    gui_place(sw->root, 0, 0, sw->w, sw->h);
    CHECK(gui_check_setting(s, "program", "env") == 0, "lines: set");
    gui_editor_set(s, "A=1\r\n\r\nPATH=C:\\A;C:\\B\r\n", strlen("A=1\r\n\r\nPATH=C:\\A;C:\\B\r\n"));
    CHECK(gui_check_all(sw) == 0 && gui_errors(sw) == 0, "lines: right, %d marks", gui_errors(sw));
    gui_editor_set(s, "A=1\nNO VALUE\n", strlen("A=1\nNO VALUE\n"));
    CHECK(gui_check_all(sw) == -1 && gui_errors(sw) == 1 && gui_tip_of(s) && !strcmp(gui_tip_of(s), "NAME=VALUE"),
          "lines: the second wrong, %s", gui_tip_of(s) ? gui_tip_of(s) : "(no reason)");
    gui_close(sw);

    /* ---- a window's: two pages of tabs, the second with a field of its own */
    tabs = gui_tabs(win->root);
    gui_grow(tabs, 1);
    a = gui_field(gui_tab(tabs, "One"), 10);
    gui_set_check(a, gui_check_host, NULL);
    b = gui_field(a->parent, 10);
    gui_field_template(b, "00-00");
    c = gui_spin(a->parent, 0, 9, 2);
    gui_set_check(c, even, NULL);
    ok = gui_button(a->parent, "OK", on_button, 1);
    ok->flags |= GUI_DEFAULT;
    save = gui_button(a->parent, "Save", on_button, 2);
    save->flags |= GUI_CHECKS;
    cancel = gui_button(a->parent, "Cancel", on_button, 3);
    cancel->flags |= GUI_CANCEL | GUI_CHECKS;   /* (a cancel button never checks, GUI_CHECKS or not) */
    plain = gui_button(a->parent, "Other", on_button, 4);
    page2 = gui_tab(tabs, "Two");
    d = gui_field(page2, 10);
    gui_set_check(d, gui_check_port, GUI_CHECK_OPTIONAL);
    apply = gui_button(win->root, "Apply", on_button, 5);      /* (under the pages: the whole window's checks) */
    apply->flags |= GUI_CHECKS;
    status = gui_status(win);
    gui_set_text(status, "Ready");
    gui_place(win->root, 0, 0, win->w, win->h);

    /* Passing through: not marked (the window's checks find an empty host later). */
    gui_focus(a);
    gui_focus(b);
    CHECK(gui_errors(win) == 0 && !gui_marked(a), "passed through: %d marks", gui_errors(win));

    /* Changed and left: marked, the reason its tooltip and, while it has the keyboard, on the status bar. */
    gui_focus(a);
    typed(a, "bad name");
    CHECK(!gui_marked(a), "marked before it was left");
    gui_focus(b);
    CHECK(gui_marked(a) && gui_errors(win) == 1, "left wrong: not marked (%d)", gui_errors(win));
    CHECK(gui_tip_of(a) && !strcmp(gui_tip_of(a), "Letters, digits and hyphens only"), "its tooltip: %s",
          gui_tip_of(a) ? gui_tip_of(a) : "(none)");
    CHECK(!strcmp(gui_get_text(status), "Ready"), "the bar while another has the keyboard: %s", gui_get_text(status));
    gui_focus(a);
    CHECK(!strcmp(gui_get_text(status), "Letters, digits and hyphens only"), "the bar: %s", gui_get_text(status));
    gui_focus(b);
    CHECK(!strcmp(gui_get_text(status), "Ready"), "the bar put back: %s", gui_get_text(status));

    /* The buttons: OK and Save held back, the first wrong widget given the keyboard; Cancel and a plain one told. */
    gui_send(ok, GUI_ON_CLICK);
    gui_send(save, GUI_ON_CLICK);
    CHECK(clicks[1] == 0 && clicks[2] == 0, "held back: OK %d, Save %d", clicks[1], clicks[2]);
    CHECK(win->focus == a, "the first wrong one hasn't the keyboard");
    CHECK(!strcmp(gui_get_text(status), "Letters, digits and hyphens only"), "the bar at OK: %s", gui_get_text(status));
    gui_send(cancel, GUI_ON_CLICK);
    gui_send(plain, GUI_ON_CLICK);
    CHECK(clicks[3] == 1 && clicks[4] == 1, "Cancel %d, a plain button %d", clicks[3], clicks[4]);

    /* Marked: checked again as it changes, so the mark goes at once; the bar put back. */
    typed(a, "x y");
    CHECK(gui_marked(a), "still wrong, no longer marked");
    gui_set_text(status, "The app's own words");       /* (the app wrote the bar: not put back over it) */
    typed(a, "glos-pc");
    CHECK(!gui_marked(a) && gui_errors(win) == 0, "right again, still marked");
    CHECK(!strcmp(gui_get_text(status), "The app's own words"), "the app's text on the bar: %s", gui_get_text(status));
    gui_send(ok, GUI_ON_CLICK);
    CHECK(clicks[1] == 1, "OK with nothing wrong: %d", clicks[1]);

    /* A template partly filled: wrong at OK, its reason; empty or complete: right. */
    gui_set_text(b, "1");
    CHECK(gui_check_all(win) == -1 && gui_marked(b) && win->focus == b, "a template partly filled");
    typed(b, "1234");
    CHECK(!gui_marked(b) && gui_check_all(win) == 0, "a template complete");
    typed(b, "");
    CHECK(gui_check_all(win) == 0, "a template empty");

    /* A spin box's check given its number. */
    gui_set_value(c, 3);
    CHECK(gui_check_all(win) == -1 && gui_marked(c) && !strcmp(gui_tip_of(c), "odd: 3"), "a spin box: %s",
          gui_tip_of(c) ? gui_tip_of(c) : "(none)");
    gui_set_value(c, 4);
    gui_send(c, GUI_ON_CHANGE);
    CHECK(!gui_marked(c), "a spin box put right");

    /* A field on the page not shown: checked, its page chosen and the keyboard given it. */
    gui_set_text(d, "99999");
    CHECK(gui_check_all(win) == -1 && gui_tabs_get(tabs) == 1 && win->focus == d, "on a page not shown: page %d",
          gui_tabs_get(tabs));
    typed(d, "");
    CHECK(!gui_marked(d) && gui_check_all(win) == 0, "optional and empty");
    gui_tabs_set(tabs, 0);

    /* A button on a page checks that page; one under the pages, the whole window. */
    gui_set_text(d, "99999");
    gui_send(ok, GUI_ON_CLICK);
    CHECK(clicks[1] == 2 && gui_tabs_get(tabs) == 0, "OK on page One held back by page Two (%d)", clicks[1]);
    gui_send(apply, GUI_ON_CLICK);
    CHECK(clicks[5] == 0 && gui_tabs_get(tabs) == 1 && win->focus == d, "Apply under the pages: %d, page %d",
          clicks[5], gui_tabs_get(tabs));
    typed(d, "8080");
    gui_send(apply, GUI_ON_CLICK);
    CHECK(clicks[5] == 1, "Apply with nothing wrong: %d", clicks[5]);
    gui_tabs_set(tabs, 0);

    /* The app's own mark: shown, nothing held back, gone with the next change. */
    gui_error(a, "The server doesn't know it");
    CHECK(gui_marked(a) && gui_errors(win) == 1 && !strcmp(gui_tip_of(a), "The server doesn't know it"), "gui_error");
    gui_send(save, GUI_ON_CLICK);
    CHECK(clicks[2] == 1 && gui_marked(a), "the app's mark held Save back (%d), or went", clicks[2]);
    typed(a, "another");
    CHECK(!gui_marked(a), "the app's mark stayed through a change");
    gui_error(a, "Again");
    gui_error(a, NULL);
    CHECK(!gui_marked(a), "gui_error(NULL)");

    /* Disabled or hidden by the app: not checked; a check taken away takes its mark. */
    gui_set_text(a, "a b");
    gui_enable(a, 0);
    CHECK(gui_check_all(win) == 0, "a disabled field checked");
    gui_enable(a, 1);
    gui_visible(a, 0);
    CHECK(gui_check_all(win) == 0, "a hidden field checked");
    gui_visible(a, 1);
    CHECK(gui_check_all(win) == -1 && gui_marked(a), "shown again: not checked");
    gui_set_check(a, NULL, NULL);
    CHECK(!gui_marked(a) && gui_check_all(win) == 0, "the check taken away, its mark kept");

    printf("check_test: %s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
