/* The desktop's words for its shell (kernel/wm/shellwords.c; the Desktop session, 2026-12-20): which of [desktop]
 * start's programs is the shell, what the desktop does when the shell isn't running (wait, start it once more, or
 * say so), and the notice that says why. Pure: built for the host too (tests/host/shellwords_test.c).
 * kernel/wm/desknoshell.c does the work with them. (2027-01-01, the dashboard's D1) The shell may be DASH.EXE too
 * (dashboard mode), and the one watched is the registered shell: a hand-over's next shell (SHELL HANDOVER) is
 * watched from its registering, as the posted one was. */
#ifndef K_SHELLWORDS_H
#define K_SHELLWORDS_H
#include "types.h"

/* A program of [desktop] start's (its command: a path, maybe with arguments) is the desktop's shell: FILES.EXE (1) or
   DASH.EXE (2, the games dashboard's shell), in any folder, any case; 0 not. */
int shellw_is_shell(const char *cmd);

/* The shell started with the desktop, as the desktop knows it (ticks, 1024 a second; each 0 for "not yet"). */
struct shellw {
    u32 posted;                         /* started (|1); 0: no shell expected ([desktop] start has none) */
    u32 up;                             /* first seen as the shell (registered: glos_shell), |1 */
    u32 ended;                          /* its program ended (|1): its job's end, told by the agent */
    u32 code;                           /* ... with this exit code (126: it couldn't be run; 255: crashed or ended) */
    u8 retried;                         /* the one automatic start again used (this desktop's start) */
    u8 told;                            /* its end said (the notice put up, or the automatic start) */
    u8 dash;                            /* (D1) the shell watched is DASH.EXE: its words, and the notice's Desktop */
};
#define SHELLW_RAN (30u * 1024u)        /* ticks it must have run as the shell for a crash to be started again */
enum { SW_WAIT, SW_RETRY, SW_TELL };
/* The next thing to do: SW_WAIT (no shell expected, a shell there, its program still running though not registered
   yet, its end said already, or GLOS leaving: the apps asked to end), SW_RETRY (it crashed after running a while as
   the shell: started once more, at most once), or SW_TELL (the notice). shell: a shell is registered now; leaving:
   GLOS is ending its apps (glos exit, restart, reboot), or (D1) a hand-over is under way (api2_shell_handing). */
int shellw_next(const struct shellw *s, int shell, int leaving);
/* (D1) Another program registered as the shell (a hand-over's next one, or one started by hand) at now: watched from
   here on in the place of the one that was (its end, not the old one's, is what counts; dash: it is DASH.EXE). */
void shellw_adopt(struct shellw *s, u32 now, int dash);
/* The notice's text for an ended shell, and a word for the log (gui: GUI.SHL's last map refused since the shell was
   started, 1 missing or damaged, 2 too old; crashed: a crash report came as it ended). */
const char *shellw_text(const struct shellw *s, int gui, int crashed, char *text, u32 room);
/* (D1) The notice's second button: "Text console", or for the dashboard "Desktop" (Files as the shell this time; the
   text console then by Ctrl+Alt+Del, as the text says: a notice's two buttons are all its width holds). */
const char *shellw_second(const struct shellw *s);
/* (API 2.42) The notice when GLOS mapped NAME.PRV, the library an update kept, for NAME.SHL (why: NAME.SHL's,
   shlib.c's: "no-file" missing, anything else damaged). */
void shellw_prv_text(const char *name, const char *why, char *text, u32 room);

#endif
