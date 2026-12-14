/* MONITOR's Startup page (docs/v1/apps/task-manager.md, "Startup"): the programs started when the desktop starts,
 * GLOS.CFG's [desktop] start (kernel/core/config.c starts them), and those kept there switched off, [desktop]
 * start_off; both lists as one (apps/shared/startup.c, the Control Panel's Startup... dialog's too).
 *
 * Each program has a tickbox. One unticked moves from start to start_off at once, one ticked goes back to start in
 * its place (SETTINGS' SET, as the Control Panel writes them); the change takes effect when the desktop next
 * starts. The key that gains the program is written first: should the second write fail, the program is in both,
 * and start wins. A program start_off names that start has too is taken out of start_off when the page is shown.
 * The settings are read again each time the page is shown, the programs kept in the order the page had them.
 *
 * "MONITOR start ..." lines on stdout (the suite's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "monitor.h"
#include "../shared/startup.h"

static struct gui_window *owner;
static struct startup_prog su[STARTUP_MAX];
static int nsu;
static struct gui_widget *box, *note;
static char said[STARTUP_MAX][80];      /* the programs it has said it saw (stdout, for the suite) */
static int nsaid;

/* A key of [desktop] written (value "": out of the file): 0, or -1 with why. */
static int set(const char *key, const char *value, char *why, size_t room)
{
    unsigned when = 0;
    why[0] = 0;
    if (glos_setting_set("desktop", key, value[0] ? value : NULL, &when, why, (unsigned)room) != 0) {
        if (!why[0])
            snprintf(why, room, "%s", GUI_T("GLOS refused it"));
        return -1;
    }
    printf("MONITOR %s = %s\n", key, value[0] ? value : "(none)");
    return 0;
}

static void ticked(struct gui_widget *w, int what)
{
    char start[STARTUP_LONGEST + 1], off[STARTUP_LONGEST + 1], why[160], t[240];
    int i = w->id, r;
    if (what != GUI_ON_CHANGE || i < 0 || i >= nsu)
        return;
    su[i].on = gui_checked(w);
    if (startup_write(su, nsu, start, sizeof start, off, sizeof off) != 0)
        r = -1, snprintf(why, sizeof why, "%s", GUI_T("the list would be longer than 120 characters"));
    else if (su[i].on)                          /* (the key that gains it first: start wins if the other fails) */
        r = set("start", start, why, sizeof why) != 0 || set("start_off", off, why, sizeof why) != 0 ? -1 : 0;
    else
        r = set("start_off", off, why, sizeof why) != 0 || set("start", start, why, sizeof why) != 0 ? -1 : 0;
    if (r < 0) {
        snprintf(t, sizeof t, GUI_T("The Startup settings couldn't be written: %s"), why);
        gui_message(owner, GUI_T("Startup"), t, GUI_MB_OK);
        startup_fill();                         /* (as the settings are now) */
        return;
    }
    gui_set_text(note, GUI_T("Changed: it takes effect when the desktop next starts."));
    printf("MONITOR start %s %s\n", su[i].on ? "on" : "off", su[i].name);
    fflush(stdout);
}

void startup_fill(void)
{
    struct startup_prog was[STARTUP_MAX];
    char start[256], off[256], shown[170], why[160];
    int set_ = 0, nwas = nsu, both = 0, i, j, k;
    memcpy(was, su, sizeof su);
    if (glos_setting_get("desktop", "start", start, sizeof start, &set_) != 0)
        start[0] = 0;
    if (glos_setting_get("desktop", "start_off", off, sizeof off, &set_) != 0)
        off[0] = 0;                             /* (a GLOS before start_off: none) */
    nsu = startup_read(start, off, su, STARTUP_MAX, &both);
    startup_keep_order(su, nsu, was, nwas);
    if (both && startup_write(su, nsu, start, sizeof start, off, sizeof off) == 0)
        set("start_off", off, why, sizeof why); /* (one start has too: start wins, out of start_off) */
    gui_clear(box);
    for (i = 0; i < nsu; i++) {
        struct gui_widget *c;
        size_t n = 0;
        for (j = 0; su[i].name[j] && n + 2 < sizeof shown; j++) {      /* ("&" is "&&" in a label) */
            if (su[i].name[j] == '&')
                shown[n++] = '&';
            shown[n++] = su[i].name[j];
        }
        shown[n] = 0;
        c = gui_check(box, shown, su[i].on);
        gui_on(c, ticked, i);
        for (k = 0; k < nsaid && strcmp(said[k], su[i].name); k++)
            ;
        if (k == nsaid && nsaid < STARTUP_MAX) {
            snprintf(said[nsaid++], sizeof said[0], "%s", su[i].name);
            printf("MONITOR start has %s %s\n", su[i].name, su[i].on ? "on" : "off");
        }
    }
    gui_set_text(note, nsu ? GUI_T("Unticked: kept, switched off ([desktop] start_off): GLOS doesn't start it.")
                           : GUI_T("None: the Control Panel's Desktop page adds them (Startup...)."));
    gui_relayout(owner);
    fflush(stdout);
}

void startup_page(struct gui_window *win, struct gui_widget *page)
{
    owner = win;
    gui_label(page, GUI_T("Programs started with the desktop ([desktop] start), or kept switched off:"));
    box = gui_scroll(page);
    gui_grow(box, 1);
    note = gui_label(page, "");
}
