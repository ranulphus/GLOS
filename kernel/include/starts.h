/* The start count (kernel/core/starts.c; the loader's read_starts): the native rescue's fallback to GLOSK.PRV. */
#ifndef K_STARTS_H
#define K_STARTS_H

#include "types.h"

void starts_start(void);                /* its thread, at a native start (main.c) */
int starts_usual(void);                 /* the count set to 0: the next start is GLOSK.BIN's again (glos boot usual) */
u32 starts_stat(char *b, u32 room);     /* glos boot's line */

#endif
