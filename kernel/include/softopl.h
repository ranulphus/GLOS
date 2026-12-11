/* The soft OPL3 (kernel/drv/softopl.c; docs/v1/soft-fm-plan.md): a YMF262 in software, for a card with no FM chip.
 * A C port of Aaron Giles's ymfm (third_party/ymfm, commit 7c14828), its YMF262 alone, making the same samples and
 * status bytes as ymfm's ymf262 does (tests/host/softopl_test.c compares the two). Integer only: it renders in the
 * mixer's period, which never touches the FPU. No globals: a struct softopl is one chip, as many as wanted.
 *
 * The chip's rate is its clock over 288 (SOFTOPL_CLOCK / SOFTOPL_DIV: about 49,716 Hz). softopl_render makes that
 * many samples a second of the chip's time, and the timers count them, as ymfm's do: timer 1 four samples a step
 * (1024 - 4 x 02h), timer 2 sixteen (16 x (256 - 03h)). They run only while samples are rendered.
 *
 * Of the YMF262's four outputs, a stereo card's two are rendered: A (C0h-C8h bit 4) on the left and B (bit 5) on
 * the right, each clamped to 16 bits as ymfm clamps them. C and D (bits 6 and 7, the chip's second pair, which a
 * card with a second DAC would have) are not. With the NEW bit (105h bit 0) clear the chip is an OPL2 as the
 * YMF262 is one: every channel on both sides, two bits of waveform, 100h-1FFh written to 00h-FFh (but 105h).
 *
 * Derived from ymfm, under its licence:
 *
 * BSD 3-Clause License
 *
 * Copyright (c) 2021, Aaron Giles
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this
 *    list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its
 *    contributors may be used to endorse or promote products derived from
 *    this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. */
#ifndef K_SOFTOPL_H
#define K_SOFTOPL_H
#include "types.h"

#define SOFTOPL_CLOCK 14318180u                 /* the YMF262's clock, Hz */
#define SOFTOPL_DIV   288u                      /* ... over this: its rate (36 operators, 8 clocks each) */

struct softopl_op {                             /* an operator (a slot): ymfm's fm_operator */
    u32 phase;                                  /* 10.10: the wave's place */
    u16 opoffs, choffs;                         /* its registers' offset; its channel's (the channel it is in now) */
    u16 env_att;                                /* the envelope's attenuation, 4.6 */
    u8 env_state;                               /* attack 1, decay 2, sustain 3, release 4 */
    u8 key_state;                               /* keyed on, as last seen */
    u8 keyon_live;                              /* bit 0 the channel's key (B0h), bit 1 the rhythm's (BDh) */
    u8 wave;                                    /* the rest: its registers as last seen (ymfm's opdata_cache) */
    u8 eg_rate[5];                              /* by env_state, with the key's scaling */
    u32 phase_step;                             /* 1: worked out each sample (vibrato) */
    u32 total_level, block_freq, multiple, eg_sustain;
};

struct softopl_chan {                           /* a channel: ymfm's fm_channel */
    s16 feedback[2], feedback_in;               /* the first operator's last two values, and the next */
    u16 choffs;
    u8 op[4];                                   /* its operators (struct softopl's op), FFh none */
};

struct softopl {
    u8 regs[0x200];
    u16 address;                                /* the address latch (100h and up: the second set) */
    u8 status;
    u8 total_clocks;                            /* samples made, the low 8 bits */
    u8 timer_running[2];                        /* the engine's: timer 1, timer 2 counting */
    u8 timer_armed[2];                          /* ... and the count itself, in samples */
    u32 timer_left[2];
    u32 env_counter;                            /* the envelopes' clock, x.2 */
    u32 active, modified;                       /* channels sounding; channels written since the last sample */
    u32 prepare_count;
    u32 noise_lfsr;
    u16 lfo_am_counter, lfo_pm_counter;
    u8 lfo_am;
    u8 fast;                                    /* (SF2b) idle channels not clocked (softopl_fast) */
    u32 floor;                                  /* ... those of them at the floor: not clocked at all */
    struct softopl_chan ch[18];
    struct softopl_op op[36];
};

void softopl_reset(struct softopl *s);          /* the chip as it powers on and is reset: silent, timers stopped */
void softopl_write(struct softopl *s, u32 port, u8 data);      /* port 0-3 as at 388h-38Bh: 0 the address, 1 the
                                                   data, 2 the second set's address, 3 the data */
int softopl_quiet(const struct softopl *s);     /* 1: its samples are zero until the next write (SF2's sleep) */
void softopl_fast(struct softopl *s, int on);   /* (SF2b) fast mode: a channel idle by the chip's own rule is not
                                                   clocked (its operators' phases stand still; its envelopes still
                                                   run until they reach the floor). Every sample and status byte is
                                                   still ymfm's: what stands still is never heard (softopl.c) */
u8 softopl_status(struct softopl *s);           /* the status port: 80h an interrupt, 40h timer 1, 20h timer 2 */
void softopl_render(struct softopl *s, s16 *stereo, u32 frames);   /* frames of left and right, interleaved, at the
                                                   chip's rate; the timers count them */

#endif
