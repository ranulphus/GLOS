/* Crash reports written, and who is told of them (docs/v1/update-plan.md 5: asked each time; "As built: the
 * desktop's side"). kernel/dbg/crash.c writes <home>\CRASH\CRASHnnn.TXT when a program crashes, kernel/dbg/panicsave.c
 * one at the start after a kernel panic; each then calls crash_notice with the file's path (as DOS has it). */
#ifndef K_CRASH_H
#define K_CRASH_H

/* (Agreed with GLOS, 2026-12-17) The desktop's (kernel/wm/deskcrash.c's desk_crash_event, set at its first turn as
   watch_drive_notice is), or NULL before it. Called from any thread, interrupts on or off, on a fault's path too:
   the function only copies the path into a small queue (interrupts saved and off) and wakes the desktop; all the
   work (the setting read, a dialog started, REPORT run) is done on the desktop's own turn. (Desktop 12-20) prog: the
   crashed program's path (the report's prog=; "" a panic's): a crash of REPORTS itself isn't offered by REPORTS. */
extern void (*crash_notice)(const char *path, const char *prog);

#endif
