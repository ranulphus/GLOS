/* Controls (CONTROLS.EXE): what controls.c gives the pages (basic.c, lists.c, views.c, dialogs.c, styles.c,
 * masks.c, grids.c, binding.c, mdi.c, owner.c). The app:
 * docs/v1/toolkit-parity-plan.md 7, docs/v1/apps/controls.md. */
#ifndef CONTROLS_H
#define CONTROLS_H
#include <glos/gui.h>

extern struct gui_window *controls_win;
extern int controls_today;              /* the calendar's today (yyyymmdd): -today's, else 0 (the machine's) */

/* A page of its own down the window's left: its live widgets in the box returned (in a scrolling area if
   `scrolls`), over a property grid and the page's code. `key` names its snippet (its sources' marks) and the command
   line's page; `icon` is a colour icon's name (gui_icon). */
struct gui_widget *page_new(const char *key, const char *title, const char *icon, int scrolls);
/* w one of the page's widgets on show: named after its title (gui_set_name: the grid's Name), in the page's
   "Properties of" list and found by the window's Find. w itself is returned. */
struct gui_widget *page_add(struct gui_widget *w, const char *title);
/* (parity plan S6) The same for the page `key` once the pages are made (a widget of another window: its name kept if
   it has one); its widgets counted; widget k's properties shown; the widgets after the first n taken off its list (the
   first's properties shown if the one shown went). */
struct gui_widget *page_add_to(const char *key, struct gui_widget *w, const char *title);
int page_count(const char *key);
void page_show(const char *key, int k);
void page_drop(const char *key, int n);
/* A widget told the app something (its `on`'s what): said on the status bar, and as a line for the scripts,
   "CONTROLS Name what[ detail]". */
void page_told(struct gui_widget *w, int what, const char *detail);
void controls_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
extern void (*controls_command)(int id);        /* the window's commands of 100 and more (a page's menus) */
void controls_status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* The pages, in the order they are listed. */
void page_buttons(void);                /* basic.c */
void page_text(void);
void page_numbers(void);
void page_lists(void);                  /* lists.c */
void page_tabs(void);
void page_rich(void);                   /* views.c */
void page_code(void);
void page_terminal(void);
void page_canvas(void);
void page_meters(void);
void page_calendar(void);
void page_props(void);
void page_wizard(void);
void page_dialogs(void);                /* dialogs.c */
void page_menus(void);
void page_styles(void);                 /* styles.c */
void page_masks(void);                  /* masks.c */
void page_grid(void);                   /* grids.c */
void page_binding(void);                /* binding.c */
void page_mdi(void);                    /* mdi.c */
void page_owner(void);                  /* owner.c */

#endif
