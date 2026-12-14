/* The parallel ports' printers and their state in words (gui.h's gui_printer_state; API 2.25's STAT PRINTERS), apart
 * from print.c: an app that shows the ports (Monitor's Devices page) needs neither the Print dialog nor the job's
 * worker thread, which print.c brings with it. */
#include <stdio.h>
#include <string.h>

#include <glos/glos.h>

#include "guiint.h"

int gui_printers_read(struct glos_sys_printer *lp, int room)
{
    unsigned len = 0, count = 0;
    if (glos_sys_stat(GLOS_STAT_PRINTERS, lp, (unsigned)(room * (int)sizeof lp[0]), &len, &count) != 0
        && count == 0)
        return 0;                               /* (a GLOS before 2.25: none known) */
    return (int)count;
}

const char *gui_printer_words(const struct glos_sys_printer *p)
{
    switch (p->state) {
    case GLOS_PRINTER_READY: return GUI_T("ready");
    case GLOS_PRINTER_BUSY: return GUI_T("busy");
    case GLOS_PRINTER_PAPER: return GUI_T("out of paper, or not connected");
    case GLOS_PRINTER_OFFLINE: return GUI_T("off line, or switched off");
    case GLOS_PRINTER_FAULT: return GUI_T("reporting an error");
    case GLOS_PRINTER_HELD: return !strcmp(p->holder, "plip") ? GUI_T("in use by the PLIP network") : GUI_T("in use");
    }
    return GUI_T("in a state GLOS doesn't know");
}

int gui_printer_state(unsigned port, char *text, int room)
{
    struct glos_sys_printer lp[3];
    int i, n = gui_printers_read(lp, 3);
    for (i = 0; i < n; i++)
        if (lp[i].port == port) {
            if (text && room > 0)
                snprintf(text, (size_t)room, "%s", gui_printer_words(&lp[i]));
            return (int)lp[i].state;
        }
    if (text && room > 0)
        text[0] = 0;
    return -1;
}
