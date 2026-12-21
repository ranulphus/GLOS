/* GLOS asked to end as the Start menu asks it (API 2.40's "May we end?": docs/v1/end-session.md, GLOS's): a line of
 * GLOS's shell (glos exit, glos restart, glos reboot, glos poweroff) watched as a job, the DOS programs it would end
 * asked about first, GLOS's asking of its apps shown as it goes ("Restarting...", End anyway, Cancel), a refusal said.
 * The Start menu's Power (FILES: apps/files/power.c) and the Control Panel's update restart (apps/control/status.c:
 * glos reboot --update, so that the apps' questions say "restart to install an update"). One at a time in a program. */
#ifndef APPS_ENDFLOW_H
#define APPS_ENDFLOW_H
#include <stddef.h>

#include <glos/gui.h>

/* glos exit, glos restart, glos reboot, glos poweroff (power management's step 3, 2026-12-21: the asking's why
   GLOS_END_POWEROFF, then the PC off by ACPI's S5, or stopped as glos exit stops it where there is none) */
enum { ENDF_EXIT, ENDF_RESTART, ENDF_REBOOT, ENDF_POWEROFF };

struct endf_how {
    int what;                           /* ENDF_ */
    int update;                         /* (ENDF_REBOOT) an update's restart: glos reboot --update, --update --check,
                                           --update --end-dos (the asking's why GLOS_END_UPDATE) */
    const char *log;                    /* the first word of its lines on stdout ("FILES": "FILES power-line ...") */
    const char *title;                  /* its messages' title (NULL: "Exit GLOS", "Restart GLOS", "Restart the PC",
                                           "Shut down the PC") */
    const char *anyway;                 /* the DOS programs' question's last words (NULL: "Restart anyway?", "Exit GLOS
                                           anyway?", "Shut down anyway?") */
    struct gui_window *owner;           /* its windows' owner (NULL: none) */
    /* A program as the user knows it, by GLOS's name for it ("NOTEPAD.EXE"): 1 and its words, or 0 (then a profile's
       title, [program NAME] title, else the name: as GLOS gives it, or as a word with `plain`). NULL: none of the app's
       own. */
    int (*own_name)(const char *name, char *out, size_t room);
    int plain;                          /* a name not known otherwise as a word: "NOTEPAD.EXE" is "Notepad" (a program
                                           without a list of GLOS's own apps' titles) */
};

/* Begun (0: its --check is run), or one under way shown again (1); -1: GLOS ran no job (said as "LOG shell LINE"). */
int endf_start(const struct endf_how *how);

#endif
