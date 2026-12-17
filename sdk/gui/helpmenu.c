/* The standard Help menu (include/glos/gui.h's gui_help_menu; docs/v1/toolkit-parity-plan.md 6, step S7, and
 * docs/v1/toolkit-2.md, "The standard Help menu"): Help Topics (F1), the app's own items, a line, Send a Report...,
 * About NAME. The toolkit acts on the three itself: core.c's gui_do_command gives their ids here (gui_help_hook, set
 * when a program first makes the menu, so a program with none links none of this) unless the app has made a command
 * of that id, which is then the app's. */
#include <stdio.h>

#include "guiint.h"

/* Send a Report: GLOS's REPORTS.EXE /SEND, from GLOS's own folder (as the Control Panel's Updates page starts it). */
static void report(struct gui_window *w)
{
    const char *home = glos_home();
    char cmd[200];
    size_t n = strlen(home);
    snprintf(cmd, sizeof cmd, "%s%sREPORTS.EXE /SEND", home, n && home[n - 1] == '\\' ? "" : "\\");
    glos_job_run(cmd, home, NULL, GLOS_RUN_HIDDEN, GLOS_RUNF_DETACH, NULL);
    if (glos_error() != 0)
        gui_message(w, GUI_T("Send a Report"), GUI_T("GLOS couldn't start it."), GUI_MB_OK);
}

static int run(struct gui_window *w, int id)
{
    const struct gui_about2 *a;
    struct gui_about2 bare;
    switch (id) {
    case GUI_ID_HELP_TOPICS:
        gui_help(NULL);
        return 1;
    case GUI_ID_REPORT:
        report(w);
        return 1;
    case GUI_ID_ABOUT:
        if (!(a = gui_menubar_about(w->menubar))) {     /* (none given: the window's title for a name) */
            memset(&bare, 0, sizeof bare);
            bare.size = sizeof bare;
            bare.name = w->gw.title[0] ? w->gw.title : GUI_T("this program");
            a = &bare;
        }
        gui_about2(w, a);
        return 1;
    }
    return 0;
}

struct gui_menu *gui_help_menu(struct gui_menubar *bar, const struct gui_about2 *about)
{
    struct gui_menu *m;
    char t[96];
    if (!bar)
        return NULL;
    m = gui_menu(bar, GUI_T("&Help"));
    gui_menu_item(m, GUI_T("&Help Topics"), GUI_ID_HELP_TOPICS, "F1");
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("Send a &Report..."), GUI_ID_REPORT, NULL);
    if (about && about->name)
        snprintf(t, sizeof t, GUI_T("&About %s"), about->name);
    else
        snprintf(t, sizeof t, "%s", GUI_T("&About"));
    gui_menu_item(m, t, GUI_ID_ABOUT, NULL);
    gui_menu_tail(m, 3);                        /* (the app's own items go after Help Topics, before the line) */
    gui_menubar_set_about(bar, about);
    gui_help_hook = run;
    return m;
}
