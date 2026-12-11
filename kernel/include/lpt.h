/* The parallel ports' printers (kernel/drv/lpt.c; 2026-12-11, for Notepad's printing, GLOS's design): bytes out of
 * LPT1-3 as the BIOS counted them (its data area, 408h), a byte at a time with the standard port's handshake, for
 * GLOS's DOS (PRN, LPT1-3) and a machine's INT 17h. One owner a port: PLIP's cable link (plip.c) or printing; the
 * other is refused, and told who has it. */
#ifndef LPT_H
#define LPT_H

#include "types.h"

/* Why a printer took no more (as MS-DOS's critical errors say it, INT 21h 59h's codes). */
enum {
    LPT_OK = 0,
    LPT_E_NONE = 0x0F,                  /* no such port (an invalid drive's code: DOS has none better) */
    LPT_E_NOT_READY = 0x02,             /* offline, or busy longer than the wait */
    LPT_E_PAPER = 0x09,                 /* out of paper */
    LPT_E_FAULT = 0x0A,                 /* the printer says it failed (its ERROR line) */
    LPT_E_HELD = 0x20                   /* another of GLOS's has the port (a sharing violation's code) */
};

/* The port of LPT n (1 to 3), as the BIOS has it; 0: none. */
u16 lpt_base(u32 n);

/* The port taken for `who` ("plip", "printing"): 0; LPT_E_HELD if another has it (lpt_holder says who), LPT_E_NONE
   if there is no such port. Printing takes it for each write and lets it go after; PLIP while its link is up. */
int lpt_claim(u32 n, const char *who);
void lpt_release(u32 n, const char *who);
const char *lpt_holder(u32 n);          /* "" when nobody has it */

/* The printer reset (INIT pulsed low) and selected. LPT_OK, or why not. */
int lpt_init(u32 n);

/* Its state as INT 17h's AH: 80h not busy, 40h acknowledge, 20h out of paper, 10h selected, 08h I/O error (01h, a
   timeout, is the writer's). 0 with no such port. */
u8 lpt_status(u32 n);

/* `len` bytes printed, in the caller's thread: before each, the printer's state is looked at (paper, selected, its
   ERROR line) and its BUSY line waited for, up to `wait_ms` (a few looks, then a tick's sleep at a time: a slow
   printer holds only its writer). *done: how many went. LPT_OK, or why it stopped. */
int lpt_write(u32 n, const u8 *b, u32 len, u32 *done, u32 wait_ms);

/* GLOS's DOS's printer hook (kernel/ndos/dos21.h: print): 0, or a critical error's code (02h, 09h, 0Ah; 20h). */
int lpt_print(void *ctx, unsigned n, const unsigned char *b, unsigned long len, unsigned long *did);

#endif
