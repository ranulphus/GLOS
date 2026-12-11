/* Soft FM (docs/v1/soft-fm-plan.md, SF2): the soft OPL3 (softopl.c) as port FM where the card has no FM chip, a
 * source of the mixer's as the virtual Sound Blaster is.
 *
 * Writes. fm.c writes the registers from the kernel tick (midi_tick plays what is due, a millisecond at a time)
 * and from an app's calls; the mixer renders a period (256 frames: 11.6 ms at 22,050 Hz) in the card's interrupt.
 * Written straight into the chip, every write of a period would take effect at the next period's start: the notes
 * of 11 ms at once, and a note begun and ended within one never heard (its key on and off before a sample saw it:
 * a drum's hit is often a few milliseconds). So each waits in a queue with its tick, and the period places the
 * writes of the ticks since the period before across its own samples in proportion (place()): their spacing is
 * kept to the tick, a period later. A key on right after the same channel's key off gets a sample between the two,
 * as a real chip's sample clock sees one between fm.c's writes (a stolen voice starts its note from the attack).
 * A full queue makes its oldest write at once (counted: early).
 *
 * Rendering. The chip makes SOFTFM_RATE samples a second, in chunks of SOFTFM_CHUNK each cut short at the next
 * write's place; the mixer's frames are taken between two of them, a step of 16.16 apart (linear, as the mixer's
 * streams are: what the chip makes above half the mixer's rate folds back, faintly). The FM channel's level and
 * mute (the Mixer's FM slider, where the card has no FM of its own) scale what is added.
 *
 * Sleep. The chip costs about 240 ns a sample silent and 740 with 18 voices on a 3 GHz Xeon (SF1), 49,716 samples
 * a second, and a P3 pays several times that. Once softopl_quiet says it is silent until written (every voice
 * released and below -84 dB: the chip's own rule for what it adds) and no write waits, a period renders nothing
 * and only counts (slept); the next write wakes it, from silence. Off the bit-exact path while it sleeps: the
 * chip's clocks stand still, so its LFO's phase (tremolo and vibrato), its noise, its envelope clock and its
 * operators' phases are not where a real chip's would be when it wakes, and its timers do not count (fm.c uses
 * none; a program's AdLib detection will need its time counted another way: SF3). Nothing to hear: a real chip's
 * phases at a key on are as good as random. */
#include <string.h>

#include "softfm.h"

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

/* Where among the chip's samples a write goes: its tick's place in the ticks since the period before, spread over
   this period's samples; at the start when there was no such span (the first period, or a gap), or when its tick
   is from before that span (a write left from the period before: made at its last tick, or after its end). */
static u32 place(const struct softfm *f, u32 e)
{
    u32 d = ((e >> 17) - f->p_from) & 0x7FFF;
    if (!f->p_span || d > f->p_span)
        return f->p_base;
    return f->p_base + d * f->p_n / f->p_span;
}

/* The chip's next sample into cur (the one before into prev): the writes due by then made, and a chunk rendered
   when the last is used up. */
static void next(struct softfm *f)
{
    f->prev[0] = f->cur[0], f->prev[1] = f->cur[1];
    if (f->buf_at == f->buf_n) {
        u32 k = SOFTFM_CHUNK;
        while (f->q_n) {
            u32 e = f->q[f->q_h], at = place(f, e);
            if ((s32)(at - f->made) > 0) {      /* (later: the chunk stops at it) */
                if (at - f->made < k)
                    k = at - f->made;
                break;
            }
            if (rekey(f, e)) {
                k = 1;
                break;
            }
            apply(f, e);
            pop(f);
        }
        softopl_render(&f->chip, f->buf, k);
        f->made += k;
        f->off = 0;
        f->buf_at = 0, f->buf_n = k;
    }
    f->cur[0] = f->buf[f->buf_at * 2], f->cur[1] = f->buf[f->buf_at * 2 + 1];
    f->buf_at++;
}

void softfm_init(struct softfm *f)
{
    memset(f, 0, sizeof *f);
    softopl_reset(&f->chip);
    softopl_render(&f->chip, f->buf, 1);        /* (the reset's voices looked at once: quiet from here) */
    f->left = f->right = 255;
    f->asleep = 1;
}

void softfm_write(struct softfm *f, u16 reg, u8 v, u32 tick)
{
    if (f->q_n == SOFTFM_QUEUE) {               /* full: the oldest made now, before its place */
        apply(f, f->q[f->q_h]);
        pop(f);
        f->early++;
    }
    f->q[(f->q_h + f->q_n++) % SOFTFM_QUEUE] = (reg & 0x1FFu) | (u32)v << 9 | (tick & 0x7FFFu) << 17;
}

void softfm_mix(struct softfm *f, s32 *acc, u32 frames, u32 rate, u32 tick)
{
    u32 span = tick - f->last, most, i, gl, gr;
    f->last = tick;
    if (!f->q_n && softopl_quiet(&f->chip)) {
        if (!f->asleep) {                       /* (gone quiet: what is left of a chunk is silence too) */
            f->asleep = 1;
            f->frac = f->buf_at = f->buf_n = 0;
            f->prev[0] = f->prev[1] = f->cur[0] = f->cur[1] = 0;
        }
        f->slept++;
        return;
    }
    if (!rate || !frames)
        return;
    f->asleep = 0;
    if (rate != f->rate) {
        f->rate = rate;
        f->step = (SOFTFM_RATE << 16) / rate;   /* (49,716 << 16 fits in 32 bits) */
    }
    /* The writes' places: the ticks since the period before over this one's samples (from the next one cur takes).
       A span of none (two periods in one tick, as a card's start fills both halves) or of more than two periods
       and a little (the card was stopped, or this is the first): every write at the start. */
    most = frames * 1024 / rate * 2 + 4;
    f->p_base = f->made - (f->buf_n - f->buf_at);
    f->p_from = (tick - span) & 0x7FFF;
    f->p_span = span <= most ? span : 0;
    f->p_n = (f->frac + frames * f->step) >> 16;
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
            next(f);
        }
    }
    f->periods++;                               /* (writes of this period's last tick wait for the next: placed at
                                                   its start) */
}

void softfm_level(struct softfm *f, int set, u8 *left, u8 *right, u8 *mute)
{
    if (set) {
        f->left = *left, f->right = *right;
        f->mute = (u8)(*mute != 0);
    }
    *left = f->left, *right = f->right, *mute = f->mute;
}
