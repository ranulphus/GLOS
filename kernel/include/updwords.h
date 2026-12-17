/* The desktop's words for GLOS's updates (kernel/wm/updwords.c; docs/v1/update-plan.md 3, "As built: the desktop's
 * side, updates"): UPDATE's files read (PENDING.TXT, a release's MANIFEST.TXT, INSTALLED.TXT, FAILED.TXT), what the
 * desktop has told already (UPDATE\TOLD.TXT) and what is news, the tray icon's tooltip and menu, the notices, the
 * update service's notification known, glos reboot's refusal said, when to look. Pure: built for the host too
 * (tests/host/updwords_test.c). kernel/wm/deskupd.c does the work with them. */
#ifndef K_UPDWORDS_H
#define K_UPDWORDS_H
#include "types.h"

#define UPDW_VER   32                   /* a version's bytes, with its NUL (apps/update's version[32]) */
#define UPDW_NOTES 120                  /* a release's notes ("notes:", a line for the desktop: apps/update's) */
#define UPDW_WHY   64                   /* FAILED.TXT's why */

/* A header field ("name: value", before the first blank line): 1 and its value in out (its spaces after the colon
   gone), 0 if the header has none. */
int updw_field(const char *text, const char *name, char *out, u32 room);
/* A version as a release names one: letters, digits, '.', '-', '_' and '+', 1 to UPDW_VER - 1 of them (a folder's
   name under UPDATE, and safe in words). */
int updw_version_ok(const char *v);
/* PENDING.TXT ("GLOS-PENDING 1", "version: V"): 1 and V; 0 if it isn't one (another kind, no version, a bad one). */
int updw_pending(const char *text, char *ver, u32 room);
/* A release's MANIFEST.TXT ("GLOS-RELEASE 1"): 1 and its notes; 0 none. */
int updw_notes(const char *text, char *out, u32 room);
/* INSTALLED.TXT ("GLOS-INSTALLED 1"): 1 and its version; 0 if it isn't one. */
int updw_installed(const char *text, char *ver, u32 room);
/* FAILED.TXT ("GLOS-FAILED 1"): 1, its version, why ("" none) and back (the version GLOS went back to, "" not said:
   kernel/core/update.c's roll_back writes none yet). */
int updw_failed(const char *text, char *ver, u32 vroom, char *why, u32 wroom, char *back, u32 broom);

/* What the desktop has told already (UPDATE\TOLD.TXT: "GLOS-TOLD 1", then "ready:", "installed:", "failed:"), each
   notice's last version: each is said once. */
struct updw_told {
    char ready[UPDW_VER], installed[UPDW_VER], failed[UPDW_VER];
};
void updw_told_read(const char *text, struct updw_told *t);    /* (nothing, or not one: all "") */
u32 updw_told_make(const struct updw_told *t, char *out, u32 room);    /* its bytes */

/* What a look found in UPDATE. */
struct updw_state {
    char pending[UPDW_VER];             /* staged, installed at the next start ("" none) */
    char installed[UPDW_VER];           /* INSTALLED.TXT's: the last one installed ("" none) */
    u8 trial;                           /* KEEP.TXT: its kernel on trial, not kept yet */
    char failed[UPDW_VER];              /* FAILED.TXT's: put back ("" none) */
};
enum { UPDW_TELL_READY = 1, UPDW_TELL_INSTALLED = 2, UPDW_TELL_FAILED = 4 };
/* What is news in s (UPDW_TELL_ bits), t updated to say it is told: a version staged not told ready; one installed
   and kept (not on its trial) not told installed; one put back, with none installed since (a later install leaves
   FAILED.TXT: INSTALLED.TXT says it is old), not told failed. */
u32 updw_decide(const struct updw_state *s, struct updw_told *t);

/* The icon's tooltip, "GLOS V is ready: restart to install"; its menu's first item, "&Restart to install GLOS V". */
void updw_tip(const char *ver, char *out, u32 room);
void updw_menu_restart(const char *ver, char *out, u32 room);
/* The notices: ready (its button "Restart"), installed, put back (W the version GLOS went back to: FAILED.TXT's back,
   or the running build; why FAILED.TXT's, left out when the words don't fit room), the notes ("What's new"). */
void updw_ready_notice(const char *ver, char *title, u32 troom, char *text, u32 room);
void updw_installed_notice(const char *ver, char *title, u32 troom, char *text, u32 room);
void updw_failed_notice(const char *ver, const char *back, const char *why, char *title, u32 troom, char *text,
                        u32 room);
void updw_news_notice(const char *ver, const char *notes, char *title, u32 troom, char *text, u32 room);
/* The confirmation's line for a program open (a window's title, cut to fit room with "..."), and its last ("and N
   more"). */
void updw_program_line(const char *title, char *out, u32 room);
void updw_more_line(u32 more, char *out, u32 room);
/* glos reboot refused (its words, "glos reboot: WHY (HINT)"): the notice's text. */
void updw_refused(const char *words, char *out, u32 room);

/* The update service's notification (apps/update's SERVICE: "GLOS V is ready", from UPDATE.EXE in GLOS's folder):
   1 and V, the desktop's own notice in its place; 0 any other. prog: the app's program's name ("" for one not in
   GLOS's own folder). */
int updw_service_note(const char *prog, const char *title, char *ver, u32 room);

/* When the desktop looks at UPDATE (ticks: 1024 a second): the service's notification heard, at once; else the
   first look `first` after the desktop's first turn, then every `every`. last: the last look's end (0 none). */
int updw_look_due(u32 now, u32 first_turn, u32 last, int heard, u32 first, u32 every);

#endif
