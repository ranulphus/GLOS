/* CONTROL: what its source files share. */
#ifndef CONTROL_H
#define CONTROL_H
#include <glos/gui.h>

/* look.c: the desktop's look beside the Desktop page (the wallpaper's picture, Choose..., Pick colour...), and
   Startup... (the programs started with the desktop and those kept switched off, as one list) */
void look_add(struct gui_widget *side, struct gui_window *win, struct gui_widget *path, struct gui_widget *style,
              const char *const *values, struct gui_widget *start, struct gui_widget *start_off,
              struct gui_widget *colour, const char *argv0);
void look_sync(int now);                /* the picture follows the fields and the list (B4: as they change, not polled;
                                           typing: once it stops a moment; now: at once) */
void look_loaded(void);                 /* the page read: a program in both start fields out of start_off's */

/* status.c: how things are now, under a page's settings */
void status_add_net(struct gui_widget *page);   /* the Network page's lines */
void status_add_pads(struct gui_widget *page);  /* the Joystick page's picture of the pads */
void status_add_input(struct gui_widget *page); /* the Input page's places to try the keys and the mouse */
void status_add_sound(struct gui_widget *page); /* the Sound page's Test sound */
void status_add_display(struct gui_window *win, struct gui_widget *page);  /* the Display page's card, mode,
                                                   monitor and Custom Resolutions... */
void status_add_services(struct gui_window *win, struct gui_widget *page, struct gui_widget *field);   /* its list */
void status_add_time(struct gui_widget *tabs, int page_n, struct gui_widget *page);    /* the Date and Time page's
                                                   clock (page_n, as tabs number it: told only while it is shown) */
void status_add_zone(struct gui_widget *page, struct gui_widget *field);        /* ... and its list of places */
void status_add_saver(struct gui_widget *tabs, int page_n, struct gui_widget *page, struct gui_widget *choice,
                      const char *const *values, const char *argv0);    /* the Saver page's saver, running small */
void status_add_report(struct gui_widget *group);       /* the Updates page's Send a Report... (REPORTS.EXE /SEND) */
void status_add_update(struct gui_widget *tabs, int page_n, struct gui_widget *group);  /* ... the update staged
                                                   (Restart now) or the last one's end, read again while it is shown */
void status_add_secrets(struct gui_widget *page);        /* the Secrets page: the store's state, Unlock, the master password */
void status_poll(void);                 /* the machine's state read again (the network once a second, the pads each
                                           time): none of it a setting */
void status_settings_sync(void);        /* (B4) what follows a setting's widget as it changes: the services' list, the
                                           time zone's place, the saver running small (and the page shown) */
void status_display_changed(void);      /* (M5) the monitor's line read again at the next poll */
void status_page_shown(void);           /* another page shown: what it says of the machine now, before it is drawn */

/* custres.c (display modes M5): the monitor's EDID edited, as CRU edits one, and written as GLOS's override */
void custres_open(struct gui_window *owner);
/* control.c's, for it: a new screen tried for fifteen seconds (1 kept); the modes read again (the Screen list) */
int control_try(struct gui_window *owner);
void control_modes_changed(void);
/* (The owner, 2026-12-02) The choices the card and the monitor take for a setting, from the display's "caps" line
   (GLOS_STAT_DISPLAY): "a|b|c" into out, 1; 0 when GLOS says nothing of it (every choice then). */
int status_caps(const char *section, const char *key, char *out, size_t room);

/* devices.c: the Devices page (phase F): every device, what serves it, Turn off and Turn on */
void devices_add(struct gui_window *win, struct gui_widget *page, struct gui_widget *field, const char *argv0);
/* (2026-11-23) The Devices page's Settings: control.c's, the page of a section shown ("display", "sound" ...). */
void control_show_section(const char *section);
void devices_poll(void);                /* read again every two seconds (the chosen one's lines with them) */
void devices_sync(void);                /* (B4) the chosen one's lines, as the setting's field says now */

/* cards.c (2026-12-18): the settings that name a PCI card ([display] card, class pciaddr; [net] card once it is of class
   netcard), each a combo box of the class's words and the PC's cards of its kind */
struct cfg_key;
int cards_setting(const struct cfg_key *k);     /* 1: k is one (a text setting of the class pciaddr or netcard) */
void cards_fill(struct gui_widget *combo, const struct cfg_key *k, int devices);       /* its list made again: the
                                                   class's words, and (devices) the cards GLOS lists now, read */

/* padmap.c: the Joystick page's "By pressing..." beside the Mapping field (its words found by moving and pressing) */
void padmap_add(struct gui_widget *row, struct gui_widget *field);

#endif
