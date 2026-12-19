/* MONITOR's pages in files of their own (apps/monitor): what monitor.c calls in them, and what they share. Each page
 * is made in the tab monitor.c gives it, and told when it is shown and on each second's look while it shows. */
#ifndef MONITOR_H
#define MONITOR_H
#include <stddef.h>

#include <glos/gui.h>

/* Records (monrec.c): SYS's STAT structure kinds (GLOS_STAT_PCI ...), or PROGRAMS (MON_PROGRAMS), as many as there
   are up to room, each in a structure of `size` bytes of out (GLOS's records stepped over by their own sizes, each
   cut or 0-filled to ours): how many. A field a record hasn't is 0: MON_HAS says whether it has it. */
#define MON_PROGRAMS 0x10000
int mon_records(unsigned kind, void *out, unsigned size, int room);
#define MON_HAS(type, p, field) ((p)->size >= offsetof(type, field) + sizeof (p)->field)
/* Words for figures: KB or MB ("640 KB", "23 MB"); bytes ("512 bytes", "1.2 KB", "35 MB"); a rate ("512 B/s",
   "1.2 KB/s"); an IPv4 address in the network's order ("10.0.2.15"). */
void mon_kb(char *b, size_t room, unsigned kb);
void mon_bytes(char *b, size_t room, unsigned n);
void mon_rate(char *b, size_t room, unsigned bytes_a_second);
void mon_ip(char *b, size_t room, unsigned ip);
/* (Stat kinds stage two) Names from PROGRAMS (read again at most each half second): an app's by its id, a native
   machine's program by the machine's number (a DOS program in it, else an app), NULL not known; and whose a stream or a
   thread is, in words: "NOTEPAD.EXE", "WP.EXE, in machine 3", "Machine 3", "App 7". */
const char *mon_app_name(unsigned id);
const char *mon_machine_name(unsigned machine);
void mon_whose(unsigned app, unsigned machine, char *b, size_t room);

/* The Performance page (monperf.c): the processor, memory, the disk cache and each network interface, each a part
   with its graphs over the last minute or hour. */
void perf_page(struct gui_widget *page);
int perf_sample(const struct glos_sys_system *sys, const struct glos_sys_memory *mem, int shown);      /* each
                                        second (shown: the page is the one in front): the processor's use since the
                                        last, in percent (-1 at the first) */
void perf_shown(void);                  /* the page has just been shown */
void perf_theme(void);                  /* the theme's text changed */

/* The Log page (monlog.c): GLOS's log, followed while the page shows; (2.40) chosen by its kinds of line. */
void log_page(struct gui_window *win, struct gui_widget *page);
void log_shown(void);                   /* the page has just been shown */
void log_poll(void);                    /* each second while the page shows: (2.40) the kinds read again */
void log_event(int shown);              /* GLOS_EV_LOG: the log has more (shown: the page is the one in front) */

/* The Startup page (monstart.c): [desktop] start, each program ticked or not. */
void startup_page(struct gui_window *win, struct gui_widget *page);
void startup_fill(void);                /* the setting read again (the page shown) */

/* The Devices page (mondev.c): every device GLOS lists, by kind, and the parallel ports' printers. */
void devices_page(struct gui_widget *page);
void devices_poll(int now);             /* each second while the page shows; now: read at once (just shown) */

/* The Threads page (monthr.c, API 2.38's THREAD_LIST): GLOS's own threads in a grid. */
void threads_page(struct gui_widget *page);
void threads_poll(void);                /* each second while the page shows, and as it is shown */

/* The Sound page (monsnd.c, API 2.38's STREAM_LIST): each sound stream open, its level. */
void sound_page(struct gui_widget *page);
void sound_poll(const struct glos_sys_system *sys);     /* each second while the page shows, and as it is shown */

#endif
