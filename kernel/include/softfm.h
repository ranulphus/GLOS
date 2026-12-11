/* Soft FM (kernel/drv/softfm.c; docs/v1/soft-fm-plan.md, SF2): the soft OPL3 (softopl.c, in its fast mode) as a
 * source of the mixer's, for a card with no FM chip. A renderer (midi.c's thread) keeps the chip's samples about two
 * of the mixer's periods ahead in a ring; the mixer's period only takes them from it and resamples them to its own
 * rate, at the Mixer's FM level. fm.c's register writes wait in a queue, each with the place among the chip's
 * samples its kernel tick gives it (a constant lead after the mixer's position then), and are made there. A chip
 * that has gone quiet is not rendered at all until it is written to again. No globals and no locking of its own:
 * every call with interrupts off (tests/host/softfm_test.c drives it on the host). */
#ifndef K_SOFTFM_H
#define K_SOFTFM_H
#include "types.h"
#include "softopl.h"

#define SOFTFM_RATE  49716u                     /* the chip's samples a second (SOFTOPL_CLOCK / SOFTOPL_DIV, rounded) */
#define SOFTFM_QUEUE 512                        /* register writes waiting for their place */
#define SOFTFM_CHUNK 32                         /* the chip's samples rendered at a time (interrupts off) */
#define SOFTFM_RING  4096                       /* the chip's samples rendered ahead, at most (a power of two: two
                                                   periods at 11,025 Hz and some) */

struct softfm {
    struct softopl chip;
    u32 q[SOFTFM_QUEUE];                        /* a write: its register (bits 0-8) and value (9-16) */
    u32 q_at[SOFTFM_QUEUE];                     /* ... and its place: the chip's sample it is made before */
    u32 q_h, q_n;
    s16 ring[SOFTFM_RING * 2];                  /* the chip's samples, left and right, by their number */
    u32 made, used;                             /* the chip's samples rendered, and taken by the mixer (they wrap) */
    u32 want;                                   /* samples to keep rendered ahead: two periods and a chunk */
    u32 lead;                                   /* a write's place after the mixer's position: want and a chunk */
    u32 t_last, u_last;                         /* the mixer's last period: its tick, and `used` after it */
    u32 stale;                                  /* ticks with no period after which the card is taken as stopped */
    u32 rate, frames, step;                     /* the mixer's rate and period; the chip's samples a mixer frame,
                                                   16.16 */
    u32 frac;                                   /* 16.16: where the next mixer frame is, from prev towards cur */
    s16 prev[2], cur[2];                        /* the chip's two samples it is between */
    u32 off;                                    /* channels keyed off since the chip's last sample (rekey) */
    u8 left, right, mute;                       /* the Mixer's FM channel: 0 to 255 each, and its mute */
    u8 asleep;                                  /* the renderer has stopped: the chip quiet, no write waiting */
    /* (SF3) A DOS program's view: its address latch, and the timers in real time. Its status read must show timer
       1's flag ~80 us after it started it (AdLib detection), while its writes are made a lead later: so the timers
       (02h-04h) are counted here, by the microsecond, and never reach the chip, whose own count only rendering moves
       and no sound depends on (the YMF262 has no CSM). */
    u16 latch;                                  /* the address written last (100h and up: the second set's) */
    u8 nw;                                      /* 105h's NEW bit as written last (queued or not): an OPL2's address
                                                   folding, as the program sees the chip */
    u8 t_reg[3];                                /* 02h, 03h, 04h as written */
    u8 t_status;                                /* the timers' flags: 40h timer 1, 20h timer 2 */
    u8 t_run[2];
    u32 t_at[2];                                /* when its count began, or it last ran out: microseconds */
    u32 periods, slept;                         /* the mixer's periods with samples; without (all asleep) */
    u32 early, late, short_periods;             /* writes made before their place (the queue full); after it (a
                                                   chunk or more); periods the ring ran dry in, awake */
};

void softfm_init(struct softfm *f);             /* the chip reset (fast mode), asleep, its level full */
int softfm_write(struct softfm *f, u16 reg, u8 v, u32 tick);   /* a register (0-FFh, 100h-1FFh the second set) at
                                                   the kernel tick `tick`: 1 if the renderer is to be woken */
int softfm_render(struct softfm *f);            /* the renderer's step: a chunk rendered (1, call again), or
                                                   nothing to do until it is woken (0) */
int softfm_mix(struct softfm *f, s32 *acc, u32 frames, u32 rate, u32 tick);    /* the mixer's period (frames of
                                                   stereo into acc, at rate) at the tick: 1 if the renderer is to
                                                   be woken */
void softfm_level(struct softfm *f, int set, u8 *left, u8 *right, u8 *mute);   /* the FM channel's level read, or
                                                                                   set and read back */
/* (SF3) A program's port access (port 0-3 as at 388h-38Bh) at the kernel tick and the microsecond `us`: a write (1
   if the renderer is to be woken), a read (the status at port 0, its timers' flags by `us`; FFh elsewhere) */
int softfm_port_out(struct softfm *f, u32 port, u8 v, u32 tick, u32 us);
u8 softfm_port_in(struct softfm *f, u32 port, u32 us);
void softfm_timers_stop(struct softfm *f);      /* its timers stopped and their flags clear (a program has gone) */
int softfm_hand_back(struct softfm *f, u32 tick);    /* a program's turn over: its voices off, the chip an OPL2
                                                   again as at power-on, its timers stopped (1: wake) */

#endif
