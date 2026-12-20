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

/* (Desktop 12-20) Whose a crash report is, by its program's path (the report's prog=): CWB_REPORTS (REPORTS.EXE, the
   dialog [report] send = ask starts), CWB_REPORT (REPORT.EXE, which always runs), or CWB_OTHER. A crash of the
   program that deals with crash reports in mode (CW_ASK: REPORTS, CW_ALWAYS: REPORT) isn't dealt with by it again:
   crashw_held_by is 1 (each of its crashes would make another, and start it again). */
enum { CWB_OTHER, CWB_REPORTS, CWB_REPORT };
int crashw_by(const char *prog);
int crashw_held_by(int by, int mode);
/* (Desktop 12-20) REPORTS started at most n times in window ticks: at, the last n starts (|1; 0 none). 1 if it may
   start now (counted), 0 if held. */
int crashw_rate(u32 *at, u32 n, u32 now, u32 window);

/* The desktop's start-up look, a step at a time (the coordinator's order of 2026-12-17: no DOS program on a start
   with nothing to offer, the usual case): CWL_START, then the folder's CRASH*.TXT listed by a thread of the kernel's;
   none (or the folder unread), the end, REPORT never run; else REPORT /? and, if it names /LIST, /LIST (the outbox's
   left out); then those offered. The step after `step`, given [report] send's mode (CW_NEVER: the end at once),
   whether the folder was read, how many crash files it had, and whether REPORT /? named /LIST. */
enum { CWL_START, CWL_FOLDER, CWL_PROBE, CWL_LIST, CWL_OFFER, CWL_DONE };
int crashw_look_next(int step, int mode, int folder_read, u32 found, int has_list);

/* Crash files found at the desktop's start: the newest `max` of n first (when: DOS's date << 16 | its time; the
   same: the higher name first, a later number). How many are kept. */
struct crashw_file {
    char name[13];
    u32 when;
};
u32 crashw_newest(struct crashw_file *f, u32 n, u32 max);
/* ... those of them REPORT /LIST named as not sent (listed: nlisted names) kept, in their order: how many */
u32 crashw_listed_only(struct crashw_file *f, u32 n, const char (*listed)[13], u32 nlisted);

#endif
