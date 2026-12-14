/* The programs started with the desktop, as the Startup lists show them (the Task Manager's Startup page, apps/monitor;
   the Control Panel's Startup... dialog, apps/control/look.c): GLOS.CFG's [desktop] start, the programs GLOS starts
   (kernel/core/config.c reads it alone), and [desktop] start_off, those the lists keep there switched off. Each is
   names with spaces between them: a program in GLOS's folder by its name, another by its path. A name in both is
   started (start wins); the lists take it out of start_off when they see it. */
#ifndef STARTUP_H
#define STARTUP_H
#include <stddef.h>

#define STARTUP_MAX 16                  /* (programs in a list) */
#define STARTUP_LONGEST 120             /* (each setting's most: sdk/config/cfg.c) */

struct startup_prog {
    char name[80];                      /* as the setting has it */
    int on;                             /* 1: in start; 0: in start_off */
};

/* The two settings' values as one list: start's programs (on) in their order, then start_off's (off) in theirs, less
   any that start has. How many; *both (if not NULL): how many of start_off's start had too. */
int startup_read(const char *start, const char *off, struct startup_prog *out, int room, int *both);
/* The list as the two values again, each in the list's order: the ticked ones (start) and the others (start_off).
   0, or -1 if either would be longer than STARTUP_LONGEST (nothing is written then). */
int startup_write(const struct startup_prog *p, int n, char *start, size_t start_room, char *off, size_t off_room);
/* now (n of them) in the order `was` had its programs, those it hadn't after them in their own order: a list kept as
   the user saw it when the settings are read again. */
void startup_keep_order(struct startup_prog *now, int n, const struct startup_prog *was, int nwas);

#endif
