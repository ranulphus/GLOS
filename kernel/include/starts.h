/* The start count (kernel/core/starts.c; the loader's read_starts): the native rescue's fallback to GLOSK.PRV. */
#ifndef K_STARTS_H
#define K_STARTS_H

#include "types.h"

void starts_start(void);                /* its thread, at a native start (main.c) */
void starts_deliberate(void);           /* (owner 12-20) a deliberate end: the count set to 0 (sshd.c's end_go) */
int starts_usual(void);                 /* the count set to 0: the next start is GLOSK.BIN's again (glos boot usual) */
u32 starts_stat(char *b, u32 room);     /* glos boot's line */
int kernel_try(const char *name, const char *opt, char *why, u32 room);  /* BOOTNEXT: NAME (GLOS's folder) once: 0/-1 */
int kernel_keep(const char *name, char *why, u32 room); /* NAME the usual GLOSK.BIN, the one before GLOSK.PRV: 0/-1 */

#endif
