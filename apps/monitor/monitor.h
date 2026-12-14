/* MONITOR's pages in files of their own (apps/monitor): what monitor.c calls in them. Each page is made in the
 * tab monitor.c gives it, and told when it is shown and on each second's look while it shows. */
#ifndef MONITOR_H
#define MONITOR_H
#include <glos/gui.h>

/* The Log page (monlog.c): GLOS's log, followed while the page shows. */
void log_page(struct gui_window *win, struct gui_widget *page);
void log_shown(void);                   /* the page has just been shown */
void log_event(int shown);              /* GLOS_EV_LOG: the log has more (shown: the page is the one in front) */

/* The Startup page (monstart.c): [desktop] start, each program ticked or not. */
void startup_page(struct gui_window *win, struct gui_widget *page);
void startup_fill(void);                /* the setting read again (the page shown) */

/* The Devices page (mondev.c): the PCI functions and the parallel ports. */
void devices_page(struct gui_widget *page);
void devices_poll(int now);             /* each second while the page shows; now: read at once (just shown) */

#endif
