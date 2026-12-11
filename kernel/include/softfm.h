/* Soft FM (kernel/drv/softfm.c; docs/v1/soft-fm-plan.md, SF2): the soft OPL3 (softopl.c) as a source of the mixer's,
 * for a card with no FM chip. fm.c's register writes wait in a queue with the kernel tick they were made at; the
 * mixer's period applies them at their places among the chip's samples, renders the chip at its own rate and
 * resamples it to the mixer's, at the Mixer's FM level. A chip that has gone quiet is not rendered at all until it
 * is written to again. No globals and no locking of its own: midi.c has the one chip and calls with interrupts off
 * (tests/host/softfm_test.c drives it on the host). */
#ifndef K_SOFTFM_H
#define K_SOFTFM_H
#include "types.h"
#include "softopl.h"

#define SOFTFM_RATE  49716u                     /* the chip's samples a second (SOFTOPL_CLOCK / SOFTOPL_DIV, rounded) */
#define SOFTFM_QUEUE 512                        /* register writes waiting for the mixer */
#define SOFTFM_CHUNK 32                         /* the chip's samples rendered at a time */

struct softfm {
    struct softopl chip;
    u32 q[SOFTFM_QUEUE];                        /* a write: its register (bits 0-8), its value (9-16) and the low 15
                                                   bits of the tick it was made at (17-31) */
    u32 q_h, q_n;
    u32 last;                                   /* the tick of the period before */
    u32 rate, step;                             /* the mixer's rate; the chip's samples a mixer frame, 16.16 */
    u32 frac;                                   /* 16.16: where the next mixer frame is, from prev towards cur */
    s16 prev[2], cur[2];                        /* the chip's two samples it is between */
    s16 buf[SOFTFM_CHUNK * 2];                  /* the chip's samples rendered and not yet used */
    u32 buf_at, buf_n;
    u32 p_base, p_from, p_span, p_n;            /* this period's places for the writes (place()) */
    u32 off;                                    /* channels keyed off since the chip's last sample (rekey()) */
    u8 left, right, mute;                       /* the Mixer's FM channel: 0 to 255 each, and its mute */
    u8 asleep;
    u32 made;                                   /* the chip's samples rendered, all told (it wraps) */
    u32 periods, slept, early;                  /* periods rendered; periods asleep; writes made before their place
                                                   (the queue full) */
};

void softfm_init(struct softfm *f);             /* the chip reset, asleep, its level full */
void softfm_write(struct softfm *f, u16 reg, u8 v, u32 tick);  /* a register (0-FFh, 100h-1FFh the second set) at
                                                                   the kernel tick `tick` */
void softfm_mix(struct softfm *f, s32 *acc, u32 frames, u32 rate, u32 tick);   /* the mixer's period (frames of
                                                   stereo into acc, at rate) as the tick is `tick` */
void softfm_level(struct softfm *f, int set, u8 *left, u8 *right, u8 *mute);   /* the FM channel's level read, or
                                                                                   set and read back */

#endif
