/* Soft FM (docs/v1/soft-fm-plan.md, SF2): the soft OPL3 (softopl.c) as port FM where the card has no FM chip, a
 * source of the mixer's as the virtual Sound Blaster is.
 *
 * Out of the card's interrupt. Rendering the chip costs far more than mixing (on 86Box's Pentium II 350, 3 ms of
 * every 11.6 ms period for one voice: SF2's first cut rendered in the period, interrupts off throughout). So a
 * renderer, midi.c's kernel thread (urgent, as the CD's audio reader is), keeps the chip's samples `want` ahead of
 * the mixer (two of its periods and a chunk) in a ring, a chunk at a time with interrupts off between them; the
 * mixer's period takes them from the ring, resamples them to its rate and wakes the renderer when the ring has room.
 * A ring run dry while the renderer is awake is said (short_periods): silence, the position held.
 *
 * Writes. fm.c writes the registers from the kernel tick (midi_tick plays what is due, a millisecond at a time)
 * and from an app's calls. Each waits in a queue with its place among the chip's samples: the mixer's position at
 * its last period, the ticks since then at the chip's rate, and `lead` (want and a chunk) after that, so it is never
 * behind what has been rendered. Its spacing from the other writes is kept to the tick, a constant lead later (made
 * straight into the chip, a note begun and ended between two renders would never sound: a drum's hit is often a few
 * milliseconds). A key on right after the same channel's key off (from on) gets a sample between them, as a real
 * chip's sample clock sees one between fm.c's writes (a stolen voice starts its note from the attack). A full queue
 * makes its oldest write at once (counted: early); one made a chunk or more after its place is counted too (late).
 *
 * Resampling: the mixer's frames are taken between two of the chip's samples, a step of 16.16 apart (linear, as the
 * mixer's streams are: what the chip makes above half the mixer's rate folds back, faintly). The FM channel's level
 * and mute (the Mixer's FM slider, where the card has no FM of its own) scale what is added.
 *
 * Sleep. When softopl_quiet says the chip is silent until written (every voice released and below -84 dB: the
 * chip's own rule for what it adds) and no write waits, the renderer stops (asleep); the mixer plays out the ring,
 * then counts its periods as silence (slept), moving the position on with the time; the next write wakes the
 * renderer, which fills silence up to the write's place without clocking the chip. Off the bit-exact path while it
 * sleeps or fills silence: the chip's clocks stand still, so its LFO's phase (tremolo and vibrato), its noise, its
 * envelope clock and its operators' phases are not where a real chip's would be when it wakes, and its timers do
 * not count (fm.c uses none; a program's AdLib detection will need its time counted another way: SF3). Nothing to
 * hear: a real chip's phases at a key on are as good as random. (The chip runs in softopl's fast mode, which is
 * bit-exact: idle channels are not clocked, and nothing of theirs is heard.)
 *
 * Programs (SF3). A DOS program writes the chip's address port and then its data port, and reads its status: its
 * writes join the same queue (softfm_port_out keeps its address latch, folded as an OPL2's while NEW is clear), but
 * the timers (02h-04h) are its alone and are counted here by the microsecond the caller gives (t_*), not by the
 * chip's samples: AdLib's detection starts timer 1 at its shortest and reads the status about 80 us later, while a
 * write reaches the chip a lead (~25 ms) after it is made. The chip's own timers, which only rendering moves, never
 * hear of them, and no sound depends on them (the YMF262 has no CSM mode). */
#include <string.h>

#include "softfm.h"

#define MASK (SOFTFM_RING - 1)

static void pop(struct softfm *f)
{
    f->q_h = (f->q_h + 1) % SOFTFM_QUEUE;
    f->q_n--;
}

/* A write's register as the chip takes it (an OPL2's, its NEW bit clear: the second set is the first, but 105h) */
static u32 reg_of(const struct softfm *f, u32 e)
{
    u32 reg = e & 0x1FF;
    return (f->chip.regs[0x105] & 1) || reg == 0x105 ? reg : reg & 0xFF;
}

static u32 chan_bit(u32 reg) { return 1u << ((reg & 0x100 ? 9 : 0) + (reg & 0x0F)); }
static int key_reg(u32 reg) { return (reg & 0xF0) == 0xB0 && (reg & 0x0F) < 9; }

static void apply(struct softfm *f, u32 e)
{
    u32 reg = reg_of(f, e), hi = (e & 0x100) ? 2 : 0;
    u8 v = (u8)(e >> 9);
    if (key_reg(reg) && !(v & 0x20) && (f->chip.regs[reg] & 0x20))
        f->off |= chan_bit(reg);                /* (keyed off since the last sample, from on) */
    softopl_write(&f->chip, hi, (u8)e);
    softopl_write(&f->chip, hi + 1, v);
}

/* A key on for a channel keyed off since the last sample: one is made between them first. */
static int rekey(const struct softfm *f, u32 e)
{
    u32 reg = reg_of(f, e);
    return key_reg(reg) && ((e >> 9) & 0x20) && (f->off & chan_bit(reg));
}

/* The mixer's rate or period changed: its step, and how far ahead to keep the chip (two periods and a chunk, as the
   ring has room for). */
static void set_rate(struct softfm *f, u32 rate, u32 frames)
{
    f->rate = rate, f->frames = frames;
    f->step = (SOFTFM_RATE << 16) / rate;       /* (49,716 << 16 fits in 32 bits) */
    f->want = 2 * ((frames * f->step) >> 16) + SOFTFM_CHUNK;
    if (f->want > SOFTFM_RING - SOFTFM_CHUNK)
        f->want = SOFTFM_RING - SOFTFM_CHUNK;
    f->lead = f->want + SOFTFM_CHUNK;
    f->stale = 2 * frames * 1024 / rate + 4;    /* (ticks: two periods and some) */
}

void softfm_init(struct softfm *f)
{
    s16 one[2];
    memset(f, 0, sizeof *f);
    softopl_reset(&f->chip);
    softopl_fast(&f->chip, 1);
    softopl_render(&f->chip, one, 1);           /* (the reset's voices looked at once: quiet from here) */
    f->left = f->right = 255;
    f->asleep = 1;
    set_rate(f, 22050, 256);                    /* (until the mixer's first period says) */
}

int softfm_write(struct softfm *f, u16 reg, u8 v, u32 tick)
{
    u32 d = tick - f->t_last, k;
    int wake = f->asleep;
    if ((reg & 0x1FF) == 0x105)
        f->nw = v & 1;                          /* (as the next writes' addresses will be folded) */
    if (d > f->stale) {                         /* (no period for two and more: the card is stopped, or not started.
                                                   The places from here and now, the position where it stopped: one
                                                   from the old period, as far on as its ticks say, would come after
                                                   the writes once the card plays again, and hold them up behind it:
                                                   a session's FMTEST, its card idle, 2026-12-11) */
        f->t_last = tick, f->u_last = f->used;
        d = 0;
    }
    if (f->q_n == SOFTFM_QUEUE) {               /* full: the oldest made now, before its place */
        apply(f, f->q[f->q_h]);
        pop(f);
        f->early++;
    }
    k = (f->q_h + f->q_n++) % SOFTFM_QUEUE;
    f->q[k] = (reg & 0x1FFu) | (u32)v << 9;
    f->q_at[k] = f->u_last + d * SOFTFM_RATE / 1024 + f->lead;
    f->asleep = 0;
    return wake;
}

int softfm_render(struct softfm *f)
{
    u32 ahead = f->made - f->used, k, at;
    s16 *to;
    if (ahead >= f->want)
        return 0;
    if (!f->q_n && softopl_quiet(&f->chip)) {
        f->asleep = 1;                          /* (silent until a write: the mixer plays out what there is) */
        return 0;
    }
    k = f->want - ahead;
    if (k > SOFTFM_CHUNK)
        k = SOFTFM_CHUNK;
    if (k > SOFTFM_RING - (f->made & MASK))
        k = SOFTFM_RING - (f->made & MASK);     /* (not across the ring's end) */
    while (f->q_n) {
        at = f->q_at[f->q_h];
        if ((s32)(at - f->made) > 0) {          /* (later: the chunk stops at it) */
            if (at - f->made < k)
                k = at - f->made;
            break;
        }
        if (rekey(f, f->q[f->q_h])) {
            k = 1;
            break;
        }
        if ((s32)(f->made - at) >= SOFTFM_CHUNK)
            f->late++;
        apply(f, f->q[f->q_h]);
        pop(f);
    }
    to = &f->ring[(f->made & MASK) * 2];
    if (softopl_quiet(&f->chip))                /* (silent up to the next write's place: zeros, the chip not clocked) */
        memset(to, 0, k * 2 * sizeof *to);
    else
        softopl_render(&f->chip, to, k);
    f->made += k;
    f->off = 0;
    return 1;
}

int softfm_mix(struct softfm *f, s32 *acc, u32 frames, u32 rate, u32 tick)
{
    u32 i, gl, gr, dry = 0;
    if (!rate || !frames)
        return 0;
    if (rate != f->rate || frames != f->frames)
        set_rate(f, rate, frames);
    if (f->asleep && f->made == f->used) {      /* nothing rendered, nothing coming: silence, the time moving on */
        f->frac += frames * f->step;
        f->used += f->frac >> 16;
        f->frac &= 0xFFFF;
        f->made = f->used;
        f->prev[0] = f->prev[1] = f->cur[0] = f->cur[1] = 0;
        f->t_last = tick, f->u_last = f->used;
        f->slept++;
        return 0;
    }
    gl = f->mute ? 0 : f->left + (f->left >> 7);       /* (0 to 256) */
    gr = f->mute ? 0 : f->right + (f->right >> 7);
    for (i = 0; i < frames; i++) {
        s32 x = (s32)((f->frac & 0xFFFF) >> 1);        /* (fifteen bits of the way: a whole swing times sixteen
                                                           overflows, as mixer.c's streams found) */
        s32 l = f->prev[0] + (((f->cur[0] - f->prev[0]) * x) >> 15);
        s32 r = f->prev[1] + (((f->cur[1] - f->prev[1]) * x) >> 15);
        acc[i * 2] += (l * (s32)gl) >> 8;
        acc[i * 2 + 1] += (r * (s32)gr) >> 8;
        f->frac += f->step;
        while (f->frac >= 0x10000) {
            f->frac -= 0x10000;
            f->prev[0] = f->cur[0], f->prev[1] = f->cur[1];
            if (f->used != f->made) {
                const s16 *p = &f->ring[(f->used & MASK) * 2];
                f->cur[0] = p[0], f->cur[1] = p[1];
                f->used++;
            } else if (f->asleep || (softopl_quiet(&f->chip)
                                     && (!f->q_n || (s32)(f->q_at[f->q_h] - f->made) > 0))) {
                f->cur[0] = f->cur[1] = 0;      /* (played out, and silent from here: the renderer stopped, or
                                                   about to fill silence up to the next write's place, as just woken
                                                   by it. Silence, time moving on) */
                f->used++, f->made++;
            } else {                            /* (the renderer is late: silence, the position held) */
                f->cur[0] = f->cur[1] = 0;
                dry = 1;
            }
        }
    }
    f->short_periods += dry;
    f->t_last = tick, f->u_last = f->used;
    f->periods++;
    return !f->asleep && f->made - f->used < f->want;
}

/* ---- (SF3) a DOS program at the chip's ports */

/* A timer's period in microseconds: timer 1 counts 4 of the chip's samples a step, timer 2 sixteen (softopl's own
   count: 20.114 us a sample) */
static u32 t_period(const struct softfm *f, u32 t)
{
    return (256u - f->t_reg[t]) * (t ? 16u : 4u) * 20114u / 1000u;
}

static void t_run(struct softfm *f, u32 us)     /* the timers' flags as at `us` (they run on, periodic) */
{
    u32 t, p, d;
    for (t = 0; t < 2; t++) {
        if (!f->t_run[t])
            continue;
        p = t_period(f, t), d = us - f->t_at[t];
        if (d >= p) {
            f->t_status |= t ? 0x20 : 0x40;
            f->t_at[t] += d / p * p;
        }
    }
}

static void t_write(struct softfm *f, u32 reg, u8 v, u32 us)    /* 02h, 03h, 04h (ymfm's engine_mode_write) */
{
    u32 t;
    t_run(f, us);
    if (reg != 4) {
        f->t_reg[reg - 2] = v;
        return;
    }
    if (v & 0x80) {                             /* the flags' reset; the rest of 04h kept */
        f->t_reg[2] |= 0x80;
        f->t_status &= (u8)~0x78;
        return;
    }
    f->t_reg[2] = v;
    f->t_status &= (u8)~(v & 0x60);             /* (a mask bit clears its flag) */
    for (t = 0; t < 2; t++) {
        if (!(v & (1u << t)))
            f->t_run[t] = 0;
        else if (!f->t_run[t]) {
            f->t_run[t] = 1;
            f->t_at[t] = us;
        }
    }
}

int softfm_port_out(struct softfm *f, u32 port, u8 v, u32 tick, u32 us)
{
    u32 reg;
    switch (port & 3) {
    case 0: f->latch = v; return 0;
    case 2: f->latch = (u16)(v | 0x100); return 0;
    }
    reg = f->nw || f->latch == 0x105 ? f->latch : f->latch & 0xFFu;   /* (an OPL2's: one set, but 105h) */
    if (reg >= 2 && reg <= 4) {
        t_write(f, reg, v, us);                 /* (the timers: here, at once; never the chip's) */
        return 0;
    }
    return softfm_write(f, (u16)reg, v, tick);
}

u8 softfm_port_in(struct softfm *f, u32 port, u32 us)
{
    u8 s;
    if (port & 3)
        return 0xFF;                            /* (ymfm's YMF262: the status at its first port alone) */
    t_run(f, us);
    s = (u8)(f->t_status & ~(f->t_reg[2] & 0x78));
    return (u8)(s | (s & 0x60 ? 0x80 : 0));     /* (the interrupt's bit: a flag not masked) */
}

void softfm_timers_stop(struct softfm *f)
{
    f->t_run[0] = f->t_run[1] = 0;
    f->t_status = 0;
    f->t_reg[2] = 0;
}

/* A program's turn with the chip over (its session ended, its machine gave the chip back, killed or not): what it
   left sounding keyed off (both sets), the rhythm's drums off, and the chip an OPL2 again as at power-on (four
   operators off, then NEW clear), queued after its own writes; its timers stopped. A game killed while its music
   ran as an OPL3's leaves NEW set, and the next program, an OPL2's, writes C0h without OPL3's left and right bits:
   with NEW set those channels are heard on neither side (Duke Nukem 3D's AdLib music after its Sound Blaster run
   was killed, 2026-12-11: every note made and none heard). A real OPL3 would keep it so; a program given the chip
   gets it as a PC's start leaves it. */
int softfm_hand_back(struct softfm *f, u32 tick)
{
    u32 k;
    int wake = 0;
    for (k = 0; k < 9; k++) {
        wake |= softfm_write(f, (u16)(0xB0 + k), 0, tick);
        wake |= softfm_write(f, (u16)(0x1B0 + k), 0, tick);
    }
    wake |= softfm_write(f, 0xBD, 0, tick);
    wake |= softfm_write(f, 0x104, 0, tick);   /* (while NEW is still set: the four operators' register) */
    wake |= softfm_write(f, 0x105, 0, tick);
    softfm_timers_stop(f);
    return wake;
}

void softfm_level(struct softfm *f, int set, u8 *left, u8 *right, u8 *mute)
{
    if (set) {
        f->left = *left, f->right = *right;
        f->mute = (u8)(*mute != 0);
    }
    *left = f->left, *right = f->right, *mute = f->mute;
}
