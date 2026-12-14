/* MONITOR's Startup page (docs/v1/apps/task-manager.md, "Startup"): the programs started when the desktop starts,
 * GLOS.CFG's [desktop] start: names with spaces between them, a program in GLOS's folder by its name and another
 * by its path (kernel/core/config.c starts them; the Control Panel's Desktop page edits the same list, Startup...).
 *
 * Each is ticked. One unticked is taken out of the setting at once (SETTINGS' SET, as the Control Panel writes
 * it), and ticked again it goes back in its place; the change takes effect when the desktop next starts. The
 * setting has no way to keep a program that is off: one unticked stays listed here only while Monitor runs (the
 * plan's "As built" proposes a setting for it). The setting is read again each time the page is shown.
 *
 * "MONITOR start ..." lines on stdout (the suite's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "monitor.h"

#define SU_MAX 16
#define SU_LONGEST 120                  /* (the setting's most: sdk/config/cfg.c) */

struct prog {
    char name[80];                      /* as the setting has it */
    int on;
};

static struct gui_window *owner;
static struct prog su[SU_MAX];
static int nsu;
static struct gui_widget *box, *note;
static char said[SU_MAX][80];           /* the programs it has said it saw (stdout, for the suite) */
static int nsaid;

/* The setting's words, each a program. */
static int split(const char *p, struct prog *out, int room)
{
    int n = 0;
    while (*p && n < room) {
        size_t k = 0;
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        for (; *p && *p != ' '; p++)
            if (k < sizeof out[n].name - 1)
                out[n].name[k++] = *p;
        out[n].name[k] = 0;
        out[n++].on = 1;
    }
    return n;
}

/* The setting's value: the ticked ones, in their order. Its length. */
static size_t line_of(char *line, size_t room)
{
    size_t n = 0;
    int i;
    line[0] = 0;
    for (i = 0; i < nsu && n < room; i++)
        if (su[i].on)
            n += (size_t)snprintf(line + n, room - n, "%s%s", n ? " " : "", su[i].name);
    return n < room ? n : room;
}

static void ticked(struct gui_widget *w, int what)
{
    char line[256], why[160], t[240];
    unsigned when = 0;
    size_t n;
    int i = w->id, r;
    if (what != GUI_ON_CHANGE || i < 0 || i >= nsu)
        return;
    su[i].on = gui_checked(w);
    n = line_of(line, sizeof line);
    why[0] = 0;
    if (n > SU_LONGEST)
        r = -1, snprintf(why, sizeof why, "%s", GUI_T("the list would be longer than 120 characters"));
    else
        r = glos_setting_set("desktop", "start", n ? line : NULL, &when, why, sizeof why) != 0 ? -1 : 0;
    if (r < 0) {                                /* (as it was) */
        su[i].on = !su[i].on;
        gui_set_checked(w, su[i].on);
        snprintf(t, sizeof t, GUI_T("[desktop] start couldn't be set: %s"), why[0] ? why : GUI_T("GLOS refused it"));
        gui_message(owner, GUI_T("Startup"), t, GUI_MB_OK);
        return;
    }
    gui_set_text(note, GUI_T("Changed: it takes effect when the desktop next starts."));
    printf("MONITOR start %s %s\n", su[i].on ? "on" : "off", su[i].name);
    printf("MONITOR start = %s\n", line);
    fflush(stdout);
}

void startup_fill(void)
{
    struct prog was[SU_MAX];
    char line[256], shown[170];
    int set = 0, nwas = nsu, i, k, j;
    memcpy(was, su, sizeof su);
    if (glos_setting_get("desktop", "start", line, sizeof line, &set) != 0)
        line[0] = 0;
    nsu = split(line, su, SU_MAX);
    for (k = 0; k < nwas; k++) {                /* those unticked here stay, off, where they were */
        int at = k < nsu ? k : nsu;
        for (i = 0; i < nsu && strcmp(su[i].name, was[k].name); i++)
            ;
        if (was[k].on || i < nsu || nsu == SU_MAX)
            continue;
        memmove(&su[at + 1], &su[at], (size_t)(nsu - at) * sizeof su[0]);
        su[at] = was[k];
        nsu++;
    }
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
        if (k == nsaid && nsaid < SU_MAX) {
            snprintf(said[nsaid++], sizeof said[0], "%s", su[i].name);
            printf("MONITOR start has %s\n", su[i].name);
        }
    }
    gui_set_text(note, nsu ? GUI_T("Unticked: out of the setting (listed here until Monitor closes).")
                           : GUI_T("None: the Control Panel's Desktop page adds them (Startup...)."));
    gui_relayout(owner);
    fflush(stdout);
}

void startup_page(struct gui_window *win, struct gui_widget *page)
{
    owner = win;
    gui_label(page, GUI_T("Programs started with the desktop ([desktop] start):"));
    box = gui_scroll(page);
    gui_grow(box, 1);
    note = gui_label(page, "");
}
