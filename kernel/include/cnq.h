/* AMD family 0Fh P-states, switched: Cool'n'Quiet (kernel/drv/cnq.c; the owner's plan "Cool'n'Quiet plan for
 * bench H", 2026-12-29, steps 3-6). [power] pstates = low, off by default: the lowest P-state while no DOS program
 * or machine runs and the CPU is nearly idle; full speed (the BIOS's own boot state, never AMD's P[Max]: DOS-GL
 * times itself by the TSC rate measured at boot) before any program starts, when the CPU gets busy, and at every
 * end. */
#ifndef K_CNQ_H
#define K_CNQ_H
#include "types.h"

void cnq_config(void);                          /* [power] pstates, once GLOS.CFG is read (power_config) */
/* Full speed now, before the caller goes on (a job or a machine about to start, GLOS ending): why for the log.
   With interrupts on or off; nothing when P-states are off or already full. */
void cnq_full(const char *why);
u32 cnq_text(char *b, u32 room);                /* glos power's lines */
#endif
