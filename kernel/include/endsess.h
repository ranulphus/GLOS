/* "May we end?" (API 2.40, docs/v1/end-session.md): GLOS asks its apps before it ends. kernel/app/endsess.c, with
 * kernel/app/endask.c's state. The askers: sshd's glos reboot, glos restart and glos exit (the console's, the
 * Start menu's Power and the update's restart come there), and later the desk's own. */
#ifndef ENDSESS_H
#define ENDSESS_H

#include "types.h"

struct app;

/* An asking begins (why: GLOS_END_): every app with a window or at a terminal gets GLOS_EV_QUERY_END. Its number, or
   0 if another is on ("already asking"). With no app to ask, the first end_poll says END_ENDING. */
u32 end_ask(u32 why, u32 *asked);       /* asked: how many apps were asked */
/* The asker's look (any thread but an app's, now and then: it turns the deadlines). END_ON: still asking;
   END_ENDING: every app said YES (or was silent, or ended): GLOS may end, and the asking is over; END_REFUSED: an
   app said NO (names: who, ", " between), the asked apps given GLOS_EV_END_CANCELLED, the asking over; END_GONE:
   no such asking now (dropped, or another's). */
enum { END_GONE = -1, END_ON = 0, END_ENDING = 1, END_REFUSED = 2 };
/* news (nroom bytes): what changed since the asker's last look, for its progress lines (the Start menu's "Waiting
   for..."): a line each, '\n' after it: "X.EXE said yes", "X.EXE said no", "X.EXE ended", "X.EXE didn't answer:
   taken as yes", "waiting for X.EXE (asking its user)". */
int end_poll(u32 ask, char *names, u32 room, char *news, u32 nroom);
/* The asker gone (its channel closed, Ctrl+C): nothing ends, the asked apps get GLOS_EV_END_CANCELLED. */
void end_drop(u32 ask);
/* CORE END: an app's answer. 0, or GLOS_E_HANDLE (no asking now, or not its number), GLOS_E_REFUSED (not asked, or
   its YES or NO given already), GLOS_E_ARGUMENT (no such answer). */
int end_answer(struct app *a, u32 ask, u32 answer);
/* An app's end (api2_app_gone): YES, unless it said NO. */
void end_gone(u32 id);
/* For the desk's "Waiting for...": the apps still to answer (names, ", " between): how many. */
u32 end_waiting(char *names, u32 room);
/* The desk's End anyway: every app not NO is YES. */
void end_anyway(void);

#endif
