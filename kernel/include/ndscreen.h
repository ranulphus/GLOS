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
u32 nds_owner(void);                            /* the machine with the screen, 0 for none */
/* Interrupt vec in the system VM with r (its ES and the register `where` says set to a buffer holding buf's len
   bytes, given back into buf afterwards): 0, or -1 (not answered in time). For the screen's owner only. */
int nds_int(u8 vec, struct rmregs *r, int where, u8 *buf, u32 len);
/* The BIOS's video data (0040:0049h-0066h, 0084h-008Ah) as the system VM has it, for the owner's own copy. */
void nds_bda(u8 *b49, u8 *b84);
u32 nds_last_buf(void);                         /* where the last call's buffer was in the system VM (seg << 16 | off) */
void nds_vm_turn(void);                         /* the VM thread, at the stub's NEXT */
int nds_vm_pending(void);                       /* a request waits for nds_vm_turn (vm_idle wakes for it) */

#endif
