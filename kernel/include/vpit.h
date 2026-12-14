/* A virtual 8254's channel 0 for a native machine (docs/v1/native-dos.md, N6b): the rate its program sets, counted
 * on the kernel's clock (1024 Hz), with the count it reads at 40h as the chip's would be. Pure state and no I/O, so
 * tests/host/vpit_test.c runs it on the host. (An app's PIT is kernel/app/dev.c's, beside the PC's own.) */
#ifndef K_VPIT_H
#define K_VPIT_H
#include "types.h"

#define VPIT_HZ 1193182u

struct vpit {
    u8 mode;                            /* 2 or 3 (0, 1, 4 and 5 count as 2) */
    u8 access;                          /* 1 low byte, 2 high, 3 low then high */
    u8 wr_hi, rd_hi;                    /* the byte a write or a read is at */
    u8 latched;                         /* bytes of `latch` still to be read */
    u8 wr_lo;
    u16 latch;
    u32 reload;                         /* 1 to 65536 */
    u32 acc, frac;                      /* counts into the period (and 1024ths of one) ... */
    u32 at;                             /* ... at this kernel tick */
    u32 fine;                           /* (N6g.5) counts since that tick, at most a tick's, as its caller measured
                                           them for a read (vpit_fine): the count read between ticks moves */
    u32 early;                          /* (2026-12-14) periods since that tick already given early (vpit_due) */
    u32 carry;                          /* ... more than the tick then counted: taken from the next ticks' */
    u8 hold;                            /* (vpit_hold) a read sees its period's end until the next tick or measure */
};

void vpit_reset(struct vpit *p, u32 now);       /* 65536 (18.2 Hz), mode 2: as GLOS keeps the PC's own */
/* Brought up to the kernel tick now: the periods that ended (the caller gives an interrupt for each, as many as it
   keeps owed). A pause of more than two seconds (2048 ticks) counts as two. */
u32 vpit_tick(struct vpit *p, u32 now);
u32 vpit_until(const struct vpit *p);           /* kernel ticks to the period's end (1 at least) */
u8 vpit_read(struct vpit *p);                   /* port 40h */
void vpit_write(struct vpit *p, u8 v, u32 now); /* port 40h */
void vpit_control(struct vpit *p, u8 v);        /* port 43h: channel 0's (the others' ignored) */
void vpit_fine(struct vpit *p, u32 counts);     /* (N6g.5) counts since its last tick, for the next read or latch */
void vpit_hold(struct vpit *p);                 /* (N6g.6b) the next read or latch at its period's end (count 1) */
/* (2026-12-14) After a measure (vpit_fine): the periods that ended within it and weren't given yet, given now (the
   caller raises an interrupt for each, as a PIT does when its count wraps; vpit_tick won't count them again), so
   the count read wraps as the real one's does rather than standing at 1 until the tick: 0 if none. */
u32 vpit_due(struct vpit *p);
int vpit_wraps(const struct vpit *p);           /* ... whether vpit_due would give any (nothing changed) */

#endif
