/* Kernel panics kept for the next start (kernel/dbg/panicsave.c; docs/v1/update-plan.md 5). */
#ifndef PANICSAVE_H
#define PANICSAVE_H

void panic_save_arm(const char *home);  /* (a start, GLOS's files up) the last start's report kept; PANIC.DAT ready */
void panic_save(void);                  /* (a panic: interrupts off) its report written into PANIC.DAT in place */

#endif
