/* The screen machine (docs/v1/native-dos.md, N6f): the one native machine at a time that has the PC's own card,
 * full-screen, the desktop down meanwhile as for a session. Its BIOS calls are made by the system VM's thread, the
 * only one that runs the PC's BIOS (dpmi/rmcall.c), when it is idle (the stub's NEXT: nds_vm_turn), as the
 * desktop's own mode sets are; the machine's thread waits for each. The machine's memory and ports are its own
 * business (kernel/vm/ndm.c): here only the screen's owner and the calls. */
#ifndef K_NDSCREEN_H
#define K_NDSCREEN_H
#include "dpmi.h"

enum { NDS_NONE, NDS_ESDI, NDS_ESDX, NDS_ESBP };        /* where a call's buffer goes (ES and that register) */
#define NDS_BUF 256u                            /* a call's buffer in the stub's EXEC buffers, lent ... */
#define NDS_BIG 1024u                           /* ... or up to this in a DOS block of the system VM's (VBE, N6f.4) */

/* Machine id takes the screen: the desktop down (if it was up) and text mode; 0, or -1 (another machine has it, a
   session has it, or the system VM didn't answer in time). Its own again: 0. */
int nds_take(u32 id);
/* The screen back from machine id (no-op if it hasn't it): the desktop's mode and picture again if it was up when
   the machine took it, text mode 3 otherwise. */
void nds_give(u32 id);
void nds_give_away(u32 id);                     /* (2026-12-18) the same for a machine switched away from: a Radeon's
                                                   CP kept (display_card_drain) */
u32 nds_owner(void);                            /* the machine with the screen, 0 for none */
/* Interrupt vec in the system VM with r (its ES and the register `where` says set to a buffer holding buf's len
   bytes, given back into buf afterwards): 0, or -1 (not answered in time). For the screen's owner only. */
int nds_int(u8 vec, struct rmregs *r, int where, u8 *buf, u32 len);
/* The BIOS's video data (0040:0049h-0066h, 0084h-008Ah) as the system VM has it, for the owner's own copy. */
void nds_bda(u8 *b49, u8 *b84);
/* (2026-12-11) fn(arg) made by the VM thread in one turn: the card's registers and memory then that thread's alone,
   as glos shot's capture is (shot.c moves window A's bank, the GC's and sequencer's registers and reads the DAC
   there). A switch's card work goes this way: from the machine's thread, a shot in between moved the one bank
   register under a machine's copy through window A (ndswitch v-desk: 1-2 KB of the picture never written back, 3
   runs in 8). 0, or -1 (not made in time: fn not run). For the owner only. */
int nds_run(void (*fn)(void *arg), void *arg);
int nds_vm_int(u8 vec, struct rmregs *r);       /* fn's own BIOS call, no buffer (the VM thread, in nds_run): 0, -1 */
u32 nds_last_buf(void);                         /* where the last call's buffer was in the system VM (seg << 16 | off) */
void nds_vm_turn(void);                         /* the VM thread, at the stub's NEXT */
int nds_vm_pending(void);                       /* a request waits for nds_vm_turn (vm_idle wakes for it) */

#endif
