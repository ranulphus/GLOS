/* The desktop's words for GLOS's updates (kernel/wm/updwords.c; docs/v1/update-plan.md 3, "As built: the desktop's
 * side, updates"): UPDATE's files read (PENDING.TXT, a release's MANIFEST.TXT, INSTALLED.TXT, FAILED.TXT), what the
 * desktop has told already (UPDATE\TOLD.TXT) and what is news, the tray icon's tooltip and menu, the notices, glos
 * reboot --update's lines followed (the DOS programs it would end, the apps it asks) and its refusal said, when to
 * look. Pure: built for the host too (tests/host/updwords_test.c). kernel/wm/deskupd.c does the work with them. */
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
/* The restart's DOS programs' question (a pop-up's lines, PM_TEXT's 48 bytes): "These DOS programs will be ended:"
   ("This DOS program ..." for one), the programs, "and N more" after the first few, "Restart to install GLOS V
   anyway?". */
void updw_dos_head(u32 n, char *out, u32 room);
void updw_more_line(u32 more, char *out, u32 room);
void updw_dos_ask(const char *ver, char *out, u32 room);
/* glos reboot refused (its errors: "glos reboot: WHY (HINT)", or the apps' "glos reboot: refused by A.EXE, B.EXE"):
   the notice's text ("Notepad and Paint cancelled the restart. The update is still ready."). */
void updw_refused(const char *words, char *out, u32 room);

/* (Desktop 12-19) The restart as the Start menu's (apps/shared/endflow.c): glos reboot --update --check, then glos
   reboot --update or --update --end-dos, whose lines on stdout (API 2.40, docs/v1/end-session.md "Progress lines")
   are followed here: "glos reboot: running: C:\WP\WP.EXE (job 3)" or "... running: WAITSEC.COM in machine 1" (a DOS
   program it would end: --check's, or the refusal's), "asking 2 programs", "waiting for NOTEPAD.EXE (asking its
   user)", "NOTEPAD.EXE said yes", "said no", "ended", "didn't answer: taken as yes". */
enum { UPDW_L_NONE, UPDW_L_RUNNING, UPDW_L_ASKING, UPDW_L_WAITING, UPDW_L_YES, UPDW_L_NO, UPDW_L_ENDED, UPDW_L_SILENT };
/* A line's kind (UPDW_L_), the program it names in name (RUNNING: the DOS program's file name, "WP.EXE"; cut to
   room), and asking's count in *n. */
int updw_line(const char *line, char *name, u32 room, u32 *n);
#define UPDW_DOS  3                     /* DOS programs named by the question (the rest counted) */
#define UPDW_WAIT 4                     /* programs asking their users kept */
struct updw_ask {
    char part[100];                     /* a line of its output being read */
    u32 npart;
    char dos[UPDW_DOS][16];             /* the DOS programs it named (the first UPDW_DOS) ... */
    u32 ndos;                           /* ... of so many */
    char wait[UPDW_WAIT][16];           /* those asking their users now, in the order they began */
    u32 nwait, asked;                   /* ...; "asking N programs" */
};
/* Bytes of its output (last: it has ended, a last line without its end taken too): 1 if the notice's words change. */
int updw_ask_feed(struct updw_ask *a, const char *b, u32 n, int last);
/* The check's end (its exit code): 1 to ask about its DOS programs (exit 1, some named), 0 to run glos reboot --update
   (none; or a GLOS that knows no --check: --update refuses for DOS programs itself, its words said). */
int updw_check_asks(int code, const struct updw_ask *a);
/* A program as the desk says it: GLOS's name ("NOTEPAD.EXE") as a word, "Notepad". */
void updw_prog_name(const char *name, char *out, u32 room);
/* The notice while GLOS asks: "Restarting to install GLOS V: waiting for Notepad..." (the first still asking its user;
   none: "asking 2 programs...") */
void updw_ask_notice(const char *ver, const struct updw_ask *a, char *text, u32 room);


/* When the desktop looks at UPDATE (ticks: 1024 a second): the service's notification heard, at once; else the
   first look `first` after the desktop's first turn, then every `every`. last: the last look's end (0 none). */
int updw_look_due(u32 now, u32 first_turn, u32 last, int heard, u32 first, u32 every);

#endif
