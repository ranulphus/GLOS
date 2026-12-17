/* helpmenu_test.c - the standard Help menu and About's second form (make host-test; docs/v1/toolkit-parity-plan.md
 * 6, step S7). A window's menu bar given the Help menu: F1 starts the guide at the program's page (HELP.EXE beside
 * it, the program's name); an item the app adds goes after Help Topics and before the line (chosen by the keys:
 * Down from Help Topics reaches it, not Send a Report); Send a Report starts GLOS's REPORTS.EXE /SEND; About opens
 * "About NAME" with the app's lines, GLOS's build for a version, the app's credit and the toolkit's (the scaled
 * fonts' only once the program has used them), its OK the default; an app's own command of a standard id is told
 * instead (no guide started); a cleared menu has no tail; About refused for a short size or no name, and wider at
 * the large text size (it wraps by characters). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "../../sdk/gui/guiint.h"

void glosshim_unit(int bpp);
const char *shim_job_last(void);

static int fails, told[8], ntold, about_seen;
static char texts[64][128];
static int ntexts, about_w;

#define CHECK(c, ...) do { if (!(c)) { printf("helpmenu_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static void on_command(struct gui_window *w, int id)
{
    (void)w;
    if (ntold < 8)
        told[ntold] = id;
    ntold++;
}

static struct gui_window *newest(void)          /* the newest window (the list is the newest first): a probe's next */
{
    struct gui_window *p = gui_window("probe", 10, 10, 0), *n = p->next;
    gui_close(p);
    return n;
}

static void key(struct gui_window *w, unsigned k, unsigned mods)
{
    struct gui_ev e;
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_KEY, e.key = k, e.mods = mods;
    gui_win_key(w, &e);
}

static void collect(struct gui_widget *w)       /* every label's text, in the order made */
{
    struct gui_widget *c;
    if (w->cls == &gui_label_class && ntexts < 64)
        snprintf(texts[ntexts++], sizeof texts[0], "%s", gui_get_text(w));
    for (c = w->first; c; c = c->next)
        collect(c);
}

static int has(const char *t)
{
    int i;
    for (i = 0; i < ntexts; i++)
        if (strstr(texts[i], t))
            return 1;
    return 0;
}

static void in_about(void *arg)                 /* (gui_modal's loop: the About box read, then OK pressed by Enter) */
{
    struct gui_window *a = newest();
    (void)arg;
    gui_idle(in_about, NULL, 0);
    about_seen++;
    ntexts = 0;
    if (!a || strncmp(a->gw.title, "About ", 6)) {
        CHECK(0, "about: the newest window is \"%s\"", a ? a->gw.title : "none");
        if (a)
            gui_end_modal(a, 0);
        return;
    }
    snprintf(texts[ntexts++], sizeof texts[0], "%s", a->gw.title);
    collect(a->root);
    about_w = a->w;
    key(a, GUI_K_ENTER, 0);                     /* (OK, the default button) */
}

static void about_now(struct gui_window *w)     /* About chosen, its box read and closed */
{
    about_seen = 0;
    gui_idle(in_about, NULL, 1);
    gui_post_command(w, GUI_ID_ABOUT);
    gui_step(0);
    gui_idle(in_about, NULL, 0);
}

int main(void)
{
    static const char *const credits[] = { "An example library 1.0: what it does, its licence", NULL };
    struct gui_window *win, *menu;
    struct gui_menubar *bar;
    struct gui_menu *m, *edit;
    struct gui_about2 about, small;
    char *argv[] = { "C:\\GLOS\\HELPT.EXE", NULL };
    int normal_w;

    glosshim_unit(16);
    if (gui_init(1, argv) != 0)
        return printf("helpmenu_test: no gui_init\n"), 1;
    win = gui_window("Help Test", 300, 200, 0);
    win->on_command = on_command;
    gui_window_icon(win, "app-calc");
    bar = gui_menubar(win);
    edit = gui_menu(bar, "&Edit");
    gui_menu_item(edit, "&Copy", 1, "Ctrl+C");
    memset(&about, 0, sizeof about);
    about.size = sizeof about;
    about.name = "Help Test";
    about.description = "A window with the standard Help menu, for the toolkit's host test.";
    about.copyright = "Copyright (c) 2026 the GLOS authors";
    about.licence = "MIT licence.";
    about.credits = credits;
    m = gui_help_menu(bar, &about);
    CHECK(m != NULL, "no Help menu");
    gui_menu_item(m, "&Tour", 7, NULL);         /* (the app's own: after Help Topics, before the line) */
    gui_label(win->root, "Body");
    gui_show(win, 1);
    gui_step(0);

    /* F1: the guide at this program's page */
    key(win, GUI_K_F1, 0);
    CHECK(!strcmp(shim_job_last(), "C:\\GLOS\\HELP.EXE HELPT"), "F1 ran \"%s\"", shim_job_last());
    CHECK(ntold == 0, "F1 told the app %d times", ntold);

    /* the menu by its letter, Down from Help Topics: the app's item (the tail kept last), Enter */
    key(win, 0x23, GLOS_MOD_ALT);               /* (Alt+H) */
    menu = newest();
    CHECK(menu && menu->flags & GUI_W_POPUP, "Alt+H opened no menu");
    if (menu && menu->flags & GUI_W_POPUP) {
        key(menu, GUI_K_DOWN, 0);
        key(menu, GUI_K_ENTER, 0);
        gui_step(0);
    }
    CHECK(ntold == 1 && told[0] == 7, "the second item: told %d, %d", ntold, told[0]);

    /* Send a Report: GLOS's REPORTS.EXE /SEND */
    ntold = 0;
    gui_post_command(win, GUI_ID_REPORT);
    gui_step(0);
    CHECK(!strcmp(shim_job_last(), "C:\\GLOS\\REPORTS.EXE /SEND"), "Send a Report ran \"%s\"", shim_job_last());
    CHECK(ntold == 0, "Send a Report told the app");

    /* About: the app's lines, GLOS's build, the credits; no scaled fonts' line before one is made */
    about_now(win);
    CHECK(about_seen == 1, "About: seen %d times", about_seen);
    CHECK(has("About Help Test"), "About: no title");
    CHECK(has("Part of GLOS, build host"), "About: no build line");
    CHECK(has("A window with the standard Help menu"), "About: no description");
    CHECK(has("Copyright (c) 2026") && has("MIT licence."), "About: no copyright or licence");
    CHECK(has("It uses:") && has("An example library 1.0"), "About: no app credit");
    CHECK(has("DejaVu") && has("FatCow") && has("Font Awesome"), "About: no toolkit credits");
    CHECK(!has("Liberation"), "About: the scaled fonts' credit before any was made");
    CHECK(ntold == 0, "About told the app");
    normal_w = about_w;
    gui_font_budget(0);                         /* (the scaled fonts put to use: their credit) */
    about_now(win);
    CHECK(about_seen == 1 && has("Liberation fonts 2.1.5"), "About: no scaled fonts' credit after their use");

    /* at the large text size the box is wider: it wraps by characters, not pixels */
    gui_theme.text = 2;
    gui_fonts_apply();
    about_now(win);
    CHECK(about_w > normal_w + normal_w / 8, "About at the large size %d wide, %d at the normal", about_w, normal_w);
    gui_theme.text = 1;
    gui_fonts_apply();

    /* an app's own command of a standard id: the app is told, nothing run */
    gui_command(win, GUI_ID_HELP_TOPICS, "&Using Help", "F1", NULL, NULL);
    key(win, GUI_K_F1, 0);
    CHECK(ntold == 1 && told[0] == GUI_ID_HELP_TOPICS, "own Help Topics: told %d, %d", ntold, told[0]);
    ntold = 0;
    gui_post_command(win, GUI_ID_HELP_TOPICS);  /* (as the menu's item posts it) */
    gui_step(0);
    CHECK(ntold == 1 && told[0] == GUI_ID_HELP_TOPICS, "own Help Topics posted: told %d, %d", ntold, told[0]);

    /* refused: a size less than the structure's, no name */
    small = about;
    small.size = sizeof small - 4;
    CHECK(gui_about2(win, &small) == -1, "a short size not refused");
    small = about;
    small.name = NULL;
    CHECK(gui_about2(win, &small) == -1, "no name not refused");

    /* a cleared menu has no tail: items go at its end again */
    gui_menu_clear(m);
    gui_menu_item(m, "&One", 21, NULL);
    gui_menu_item(m, "&Two", 22, NULL);
    ntold = 0;
    key(win, 0x23, GLOS_MOD_ALT);
    menu = newest();
    if (menu && menu->flags & GUI_W_POPUP) {
        key(menu, GUI_K_DOWN, 0);
        key(menu, GUI_K_ENTER, 0);
        gui_step(0);
    }
    CHECK(ntold == 1 && told[0] == 22, "a cleared menu's second item: told %d, %d", ntold, told[0]);

    if (fails)
        return printf("helpmenu_test: %d failed\n", fails), 1;
    printf("helpmenu_test: ok\n");
    return 0;
}
