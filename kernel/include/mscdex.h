/* GLOS's MSCDEX (kernel/vm/mscdex.c; docs/v1/native-dos.md, N4's CD-ROM C5, N6g.2): INT 2Fh 15xxh and the CD
 * driver's device requests over cdrom.c's units, for each VM that has the CD drives. */
#ifndef K_MSCDEX_H
#define K_MSCDEX_H

#include "types.h"

struct dos_regs86;

/* A VM's side: its memory, its driver header (at hdr_seg:0000, the strategy and interrupt routines ARPLs at its
   16h and 18h), the request its strategy routine was given. */
struct mscdex_vm {
    u8 *(*at)(void *ctx, u32 lin, u32 n);       /* n bytes of its memory at lin, in one piece, or 0 */
    void *ctx;
    unsigned hdr_seg;
    u32 kept;
};

void mscdex_units(const signed char *letters);  /* the units' letters (4; -1 a unit not in use), every VM's */
void mscdex_setup(struct mscdex_vm *x, unsigned seg);  /* x's header made at seg:0000 */
void mscdex_header(struct mscdex_vm *x);        /* x's header's first letter and units, as they are now */
int  mscdex_int2f(struct mscdex_vm *x, struct dos_regs86 *r);  /* INT 2Fh 15xxh: 1 if answered */
void mscdex_request(struct mscdex_vm *x, u32 r, int unit);
void mscdex_strategy(struct mscdex_vm *x, unsigned es, unsigned bx);
void mscdex_interrupt(struct mscdex_vm *x);

#endif
