/* The serial console (kernel/shell/scon.c): GLOS's shell as a plain terminal on a COM port (the native rescue). */
#ifndef K_SCON_H
#define K_SCON_H

#include "types.h"

int scon_start(u32 com);                /* COMn at 115,200 8N1: 0; -1 no such port, -2 in use (or a console is on),
                                           -3 a frame it can't have, -4 no memory */
void scon_stop(void);                   /* the session ended, the port given back (its thread's, a moment later) */
u32 scon_com(void);                     /* the console's COM number, 0: none */
struct bootinfo;
u32 scon_rescue(struct bootinfo *bi);   /* a safe start's: the cable link set if none, the console's port (0: none) */

#endif
