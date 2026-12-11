/* The parallel ports' printers (kernel/drv/lpt.c; 2026-12-11, for Notepad's printing, GLOS's design): bytes out of
 * LPT1-3 as the BIOS counted them (its data area, 408h), a byte at a time with the standard port's handshake, for
 * GLOS's DOS (PRN, LPT1-3) and a machine's INT 17h. One owner a port: PLIP's cable link (plip.c) or one program's
 * printing (a machine, or a program of the system VM's, held until 3 s after its last byte); another is refused at
 * once, and told who has it. */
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

/* The port taken for `who` ("plip": while its link is up): 0; LPT_E_HELD if another has it (lpt_holder says who),
   LPT_E_NONE if there is no such port. (Printing's owners take it in lpt_write.) */
int lpt_claim(u32 n, const char *who);
void lpt_release(u32 n, const char *who);
const char *lpt_holder(u32 n);          /* "" when nobody has it */

/* The printer reset (INIT pulsed low) and selected. LPT_OK, or why not. */
int lpt_init(u32 n);

/* Its state as INT 17h's AH: 80h not busy, 40h acknowledge, 20h out of paper, 10h selected, 08h I/O error (01h, a
   timeout, is the writer's). 0 with no such port. */
u8 lpt_status(u32 n);

/* `len` bytes printed for the owner (ctx, tag: a machine's DOS and 0, or the system VM's and a program's PSP), in
   the caller's thread: the port refused at once (LPT_E_HELD) while another owner has it (until its end, or 3 s
   after its last byte); before each byte, the
   printer's state is looked at (paper, selected, its ERROR line) and its BUSY line waited for, up to `wait_ms` (a
   few looks, then a tick's sleep at a time: a slow printer holds only its writer). *done: how many went. LPT_OK,
   or why it stopped. */
int lpt_write(u32 n, const void *ctx, u32 tag, const u8 *b, u32 len, u32 *done, u32 wait_ms);

/* GLOS's DOS's printer hook (kernel/ndos/dos21.h: print): 0, or a critical error's code (02h, 09h, 0Ah; 20h).
   lpt_print: a machine's (the machine is one owner); lpt_print_psp: the system VM's (each program its own). */
int lpt_print(void *ctx, unsigned n, unsigned psp, const unsigned char *b, unsigned long len, unsigned long *did);
int lpt_print_psp(void *ctx, unsigned n, unsigned psp, const unsigned char *b, unsigned long len, unsigned long *did);
/* ... and its end hook (dos21.h: print_end): the program ended, its hold on a port let go at once */
void lpt_print_end(void *ctx, unsigned psp);
void lpt_print_end_psp(void *ctx, unsigned psp);

/* An owner gone (a machine at its end: tag LPT_ANY): its hold on any port let go. */
#define LPT_ANY 0xFFFFFFFFu
void lpt_owner_gone(const void *ctx, u32 tag);

#endif
