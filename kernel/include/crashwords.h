/* The desktop's words for crash reports (kernel/wm/crashwords.c; docs/v1/update-plan.md 5, "As built: the desktop's
 * side"): [report] send read, REPORT's lines read (its usage, /LIST's crash files, a send's last line), the notice
 * after a report sent unasked, the newest crash files picked at the start. Pure: built for the host too
 * (tests/host/crashwords_test.c). kernel/wm/deskcrash.c does the work with them. */
#ifndef K_CRASHWORDS_H
#define K_CRASHWORDS_H
#include "types.h"

enum { CW_ASK, CW_ALWAYS, CW_NEVER };
int crashw_mode(const char *setting);           /* [report] send's value: CW_ (anything else: ask, its default) */

int crashw_is_name(const char *name);           /* CRASHnnn.TXT's kind: CRASH*.TXT, any case (not PANIC.DAT) */
int crashw_same(const char *a, const char *b);  /* the same path, case aside */
/* What REPORTS.EXE /CRASH is given for path: its name alone when it is in home's CRASH folder (REPORTS finds it
   there: a shorter line), else the path. */
const char *crashw_arg(const char *path, const char *home);

/* REPORT /?'s words (its usage, on its error stream) name option ("/LIST", "/NOLOG"): 1. main's REPORT has neither;
   a REPORT that takes /LIST lists the crash reports not sent (GLOS's branch uprep). */
int crashw_usage_has(const char *usage, const char *option);
/* A line of REPORT /LIST's (its end gone): a crash report not sent ("  CRASH003.TXT  crash, not sent  ..."): 1 and
   its name in out; 0 any other line (a kept report, one already waiting in the outbox, the counts). */
int crashw_list_line(const char *line, char *out, u32 room);
/* REPORT's words after a send: its last "REPORT sent id=ID ..." (1, the id) or "REPORT failed: WHY ..." (0, why:
   the words before " (kept"); -1 neither (it didn't run, or said nothing). */
int crashw_result(const char *text, char *id, u32 idroom, char *why, u32 whyroom);
/* The notice after a crash report sent unasked ([report] send = always): sent (its id), or kept (why). */
void crashw_notice(int sent, const char *id, const char *why, char *title, u32 troom, char *text, u32 room);

/* Crash files found at the desktop's start: the newest `max` of n first (when: DOS's date << 16 | its time; the
   same: the higher name first, a later number). How many are kept. */
struct crashw_file {
    char name[13];
    u32 when;
};
u32 crashw_newest(struct crashw_file *f, u32 n, u32 max);

#endif
