/* Soft FM (kernel/drv/softfm.c; docs/v1/soft-fm-plan.md, SF2): the soft OPL3 as the mixer's source, rendered ahead
 * by a renderer (here: softfm_render called until it has nothing to do, whenever the kernel would wake midi.c's
 * thread). At the chip's own rate the mixer's frames are softopl's samples (after the lead); fm.c's flute at 22,050
 * Hz is 370 Hz; two writes keep their ticks' spacing in the output; a note of a millisecond is heard; a key on right
 * after the same channel's key off starts the note again; a quiet chip sleeps (not clocked, nothing out) and a write
 * wakes it; the FM channel's level and mute; a full queue; a renderer that is late. Then softopl's fast mode against
 * its exact mode at the level the ear hears (and the comparison's own teeth), and what each costs here (said, not
 * checked). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "fm.h"
#include "softfm.h"
#include "../../kernel/drv/softopl.c"
#include "../../kernel/drv/fm.c"
#include "../../kernel/drv/fmbank.c"
#include "../../kernel/drv/fmtab.c"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("softfm_test: line %d: %s\n", __LINE__, #c); fails++; } } while (0)

#define MIX 22050u
#define PERIOD 256u

static struct softfm sf;
static u32 tick;                                /* the kernel's tick (1024 a second) */
static u32 base, done;                          /* the card's clock: its first period's tick, its frames since */
static int woken;                               /* the renderer would be woken */
static s32 acc[PERIOD * 2];

static void pump(void)                          /* the renderer's thread, woken: until it has nothing to do */
{
    if (woken)
        while (softfm_render(&sf))
            ;
    woken = 0;
}

static void wr(u16 reg, u8 v) { woken |= softfm_write(&sf, reg, v, tick); pump(); }

static u32 peak(void)
{
    u32 i, m = 0;
    for (i = 0; i < PERIOD * 2; i++)
        if ((u32)abs(acc[i]) > m)
            m = (u32)abs(acc[i]);
    return m;
}

/* periods at 22,050 Hz, each at the tick the card's clock has it; the loudest sample of all */
static u32 run(u32 periods)
{
    u32 m = 0;
    while (periods--) {
        done += PERIOD;
        tick = base + (u32)((unsigned long long)done * 1024 / MIX);
        memset(acc, 0, sizeof acc);
        woken |= softfm_mix(&sf, acc, PERIOD, MIX, tick);
        pump();
        if (peak() > m)
            m = peak();
    }
    return m;
}

static void until(u32 t)                        /* the periods due by tick t, then the tick t (for writes) */
{
    while (base + (u32)((unsigned long long)(done + PERIOD) * 1024 / MIX) <= t)
        run(1);
    tick = t;
}

static void start(void)
{
    softfm_init(&sf);
    tick = base = 1000, done = 0, woken = 0;
    run(1);
}

static double now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e9 + t.tv_nsec;
}

/* A plain sine on channel ch (the modulator silent), sustained at sustain level sl, decaying at dr; sides: C0h's
   bits 4 and 5 (left, right) */
static void sine(u32 ch, u32 sl, u32 dr, u8 sides)
{
    static const u8 slot[9] = { 0, 1, 2, 8, 9, 10, 16, 17, 18 };
    u8 m = slot[ch], c = (u8)(slot[ch] + 3);
    wr(0x20 + m, 0x21), wr(0x40 + m, 0x3F), wr(0x60 + m, 0xFF), wr(0x80 + m, 0x0F), wr(0xE0 + m, 0);
    wr(0x20 + c, 0x21), wr(0x40 + c, 0x00), wr((u16)(0x60 + c), (u8)(0xF0 | dr));
    wr((u16)(0x80 + c), (u8)(sl << 4 | 4));
    wr(0xE0 + c, 0), wr((u16)(0xC0 + ch), (u8)(sides | 1));
    wr((u16)(0xA0 + ch), 0x44);                 /* (580, block 4: A 440) */
}

static void key(u32 ch, int on) { wr((u16)(0xB0 + ch), (u8)((on ? 0x20 : 0) | 4 << 2 | 2)); }

/* ---- softopl's fast mode against its exact mode, at the level the ear hears */

#define SR SOFTFM_RATE
#define SONG (12 * SR)                          /* the notes one after another, for the samples and the clicks */
#define ONE (3 * SR / 2)                        /* a note by itself, for the ear: on at 0.1 s, off at 0.6 s */
#define NOTES 10

static struct softopl *cut;                     /* the chip fm.c writes to (one render at a time) */
static void wr1(u16 reg, u8 v)
{
    softopl_write(cut, reg & 0x100 ? 2 : 0, (u8)reg);
    softopl_write(cut, reg & 0x100 ? 3 : 1, v);
}

static const struct { u8 ch, prog, key, vel; } notes[NOTES] = {
    { 0, 0, 60, 127 }, { 1, 73, 66, 120 }, { 2, 40, 55, 110 }, { 3, 56, 72, 127 }, { 4, 24, 48, 100 },
    { 9, 0, 38, 127 }, { 9, 0, 42, 127 }, { 5, 19, 43, 127 }, { 6, 11, 79, 90 }, { 7, 80, 64, 127 } };

/* fm.c's notes into a chip in the mode asked, at the chip's rate, its left side: one at a time (note v alone, or
   all of them a second apart: v -1), from a chip reset; the note `late` keyed on three samples late, the note
   `quiet` played at velocity 100 (2.25 dB under 127) */
static void play(s16 *mono, int v, int fast, int late, int quiet)
{
    static struct softopl c;
    static s16 two[2 * 4096];
    u32 at = 0, n, i, len = v < 0 ? SONG : ONE, from = v < 0 ? 0 : (u32)v, to_n = v < 0 ? NOTES : (u32)v + 1;
    cut = &c;
    softopl_reset(cut);
    if (fast)
        softopl_fast(cut, 1);
    fm_reset(wr1, 1);
    for (n = from * 2; n <= to_n * 2; n++) {
        u32 w = n / 2, on = (v < 0 ? w * SR : 0) + SR / 10, t = n == to_n * 2 ? len : n % 2 ? on + SR / 2 : on;
        if (n % 2 == 0 && w == (u32)late)
            t += 3;
        while (at < t) {
            u32 k = t - at < 4096 ? t - at : 4096;
            softopl_render(cut, two, k);
            for (i = 0; i < k; i++)
                mono[at + i] = two[i * 2];
            at += k;
        }
        if (n == to_n * 2)
            break;
        if (n % 2 == 0) {
            if (notes[w].ch != 9)
                fm_message((u8)(0xC0 | notes[w].ch), notes[w].prog, 0);
            fm_message((u8)(0x90 | notes[w].ch), notes[w].key, w == (u32)quiet ? 100 : notes[w].vel);
            if (w == 2)
                fm_message((u8)(0xE0 | notes[w].ch), 0, 0x50);      /* (a bend up while it sounds) */
        } else {
            fm_message((u8)(0x80 | notes[w].ch), notes[w].key, 0);
        }
    }
}

static void fft(double *re, double *im, u32 n)  /* in place, n a power of two */
{
    u32 i, j, len, bit;
    for (i = 1, j = 0; i < n; i++) {
        for (bit = n >> 1; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            double t = re[i];
            re[i] = re[j], re[j] = t;
            t = im[i], im[i] = im[j], im[j] = t;
        }
    }
    for (len = 2; len <= n; len <<= 1)
        for (i = 0; i < n; i += len)
            for (j = 0; j < len / 2; j++) {
                double c = cos(-2 * M_PI * j / len), s = sin(-2 * M_PI * j / len);
                double xr = re[i + j + len / 2] * c - im[i + j + len / 2] * s;
                double xi = re[i + j + len / 2] * s + im[i + j + len / 2] * c;
                re[i + j + len / 2] = re[i + j] - xr, im[i + j + len / 2] = im[i + j] - xi;
                re[i + j] += xr, im[i + j] += xi;
            }
}

struct heard { u32 on, off, bin; double db; };

/* A note by itself as the ear has it: where it starts and stops (the first and last sample above 1/512 of full
   scale), its loudest frequency (a Hann-windowed FFT of 8192 samples from 50 ms in: 6 Hz a bin) and its level (RMS
   from 50 ms in to its key off, dB) */
static struct heard hear(const s16 *m)
{
    static double re[8192], im[8192];
    struct heard h = { ~0u, 0, 0, 0 };
    u32 i, a = SR / 10 + SR / 20, b = SR / 10 + SR / 2;
    double sum = 0, best = 0;
    for (i = 0; i < ONE; i++)
        if (abs(m[i]) > 64) {
            if (h.on == ~0u)
                h.on = i;
            h.off = i;
        }
    for (i = 0; i < 8192; i++)
        re[i] = m[a + i] * (0.5 - 0.5 * cos(2 * M_PI * i / 8191)), im[i] = 0;
    fft(re, im, 8192);
    for (i = 1; i < 4096; i++)
        if (re[i] * re[i] + im[i] * im[i] > best)
            best = re[i] * re[i] + im[i] * im[i], h.bin = i;
    for (i = a; i < b; i++)
        sum += (double)m[i] * m[i];
    h.db = 10 * log10(sum / (b - a) + 1e-9);
    return h;
}

static u32 jump(const s16 *m, u32 n)            /* the largest step from one sample to the next: a click's size */
{
    u32 i, j = 0;
    for (i = 1; i < n; i++)
        if ((u32)abs(m[i] - m[i - 1]) > j)
            j = (u32)abs(m[i] - m[i - 1]);
    return j;
}

/* Every note by itself, in mode `fast` (and the perturbations) against the exact chip: the notes the ear could tell
   apart, said; and the song as a whole for clicks: one more if it has a step larger than the exact song's largest. */
static int compare(const char *what, int fast, int late, int quiet, int say)
{
    static s16 a[ONE], b[ONE];
    s16 *x = malloc(SONG * sizeof *x), *y = malloc(SONG * sizeof *y);
    u32 v, bad = 0;
    for (v = 0; v < NOTES; v++) {
        struct heard p, q;
        int ok;
        play(a, (int)v, 0, -1, -1);
        play(b, (int)v, fast, late, quiet);
        p = hear(a), q = hear(b);
        ok = (p.on == ~0u) == (q.on == ~0u) && abs((int)p.on - (int)q.on) <= 1 && abs((int)p.off - (int)q.off) <= 1
             && abs((int)p.bin - (int)q.bin) <= 1 && fabs(p.db - q.db) <= 0.5 && jump(b, ONE) <= jump(a, ONE);
        if (!ok || say > 1)
            printf("softfm_test: %s, note %u: starts %u/%u stops %u/%u peak %.0f/%.0f Hz level %.2f/%.2f dB step "
                   "%u/%u%s\n", what, v, p.on, q.on, p.off, q.off, p.bin * (double)SR / 8192, q.bin * (double)SR / 8192,
                   p.db, q.db, jump(a, ONE), jump(b, ONE), ok ? "" : ": the ear can tell");
        bad += !ok;
    }
    play(x, -1, 0, -1, -1);
    play(y, -1, fast, late, quiet);
    if (jump(y, SONG) > jump(x, SONG)) {
        if (say)
            printf("softfm_test: %s: a step of %u where the exact song's largest is %u\n", what, jump(y, SONG),
                   jump(x, SONG));
        bad++;
    }
    free(x), free(y);
    return (int)bad;
}

int main(void)
{
    static s16 ref[2 * 4096];
    static struct softopl chip2;
    u32 i, n, k, first, up, m, a, b;

    /* At the chip's own rate the mixer's frames are softopl's samples (an exact chip's; the soft one is in fast
       mode), two frames late, after the lead: fm.c's reset and a note at the first tick, placed `lead` after the
       mixer's position, silence before. */
    softfm_init(&sf);
    tick = 0, woken = 0;
    softopl_reset(&chip2);
    softopl_render(&chip2, ref, 1);             /* (as softfm_init: the reset looked at once) */
    fm_reset(wr, 1);
    fm_message(0xC0, 73, 0);
    fm_message(0x90, 66, 127);
    a = sf.q_at[sf.q_h];
    for (i = 0; i < sf.q_n; i++) {              /* (the same writes, straight into the exact chip) */
        u32 e = sf.q[(sf.q_h + i) % SOFTFM_QUEUE], r = e & 0x1FF;
        softopl_write(&chip2, r & 0x100 ? 2 : 0, (u8)r);
        softopl_write(&chip2, r & 0x100 ? 3 : 1, (u8)(e >> 9));
    }
    CHECK(a == sf.lead && sf.made == sf.want);
    softopl_render(&chip2, ref, 2048);
    for (k = n = 0, b = 0; k < 16; k++) {
        tick = k * 5;
        memset(acc, 0, sizeof acc);
        woken |= softfm_mix(&sf, acc, PERIOD, SOFTFM_RATE, tick);
        pump();
        for (i = 0; i < PERIOD; i++, n++) {
            s16 l = n >= a + 2 && n < a + 2050 ? ref[(n - a - 2) * 2] : 0;
            s16 r = n >= a + 2 && n < a + 2050 ? ref[(n - a - 2) * 2 + 1] : 0;
            if (n < a + 2050 && (acc[i * 2] != l || acc[i * 2 + 1] != r) && !b++)
                printf("softfm_test: frame %u: %d,%d against %d,%d\n", n, acc[i * 2], acc[i * 2 + 1], l, r);
        }
    }
    CHECK(b == 0 && n >= a + 2050 && sf.short_periods == 0);

    /* fm.c's flute, F sharp (key 66), at the mixer's 22,050 Hz: 370 Hz by its rising crossings over a second. */
    start();
    fm_reset(wr, 1);
    fm_message(0xC0, 73, 0);
    fm_message(0x90, 66, 127);
    run(8);                                     /* (past the lead) */
    for (k = up = 0, first = 1; k < 86; k++) {  /* (86 periods: a second) */
        static s32 last;
        run(1);
        for (i = 0; i < PERIOD; i++) {
            if (!first && last < 0 && acc[i * 2] >= 0)
                up++;
            last = acc[i * 2], first = 0;
        }
    }
    printf("softfm_test: the flute's F sharp: %u rising crossings in %u frames (370 Hz: %u)\n", up, 86 * PERIOD,
           370 * 86 * PERIOD / MIX);
    CHECK(up >= 366 * 86 * PERIOD / MIX && up <= 374 * 86 * PERIOD / MIX && sf.short_periods == 0);

    /* Two writes' ticks: a sine keyed on the left at one tick and on the right 18 ticks later (two periods on) start
       18 ticks apart in the output, 387.6 frames, to a tick (the ticks the writes and the periods are stamped with
       are whole milliseconds); and a lead after their tick. */
    start();
    wr(0x105, 1);                               /* (an OPL3's: C0h's sides) */
    sine(0, 0, 0, 0x10);
    sine(1, 0, 0, 0x20);
    run(8);
    {
        u32 t0 = tick + 3, l = ~0u, r = ~0u, f0;
        until(t0);
        f0 = (u32)((t0 - base) * (unsigned long long)MIX / 1024);
        key(0, 1);
        until(t0 + 18);
        key(1, 1);
        for (k = 0; k < 20 && r == ~0u; k++) {
            run(1);
            for (i = 0; i < PERIOD; i++) {
                if (l == ~0u && acc[i * 2])
                    l = done - PERIOD + i;
                if (r == ~0u && acc[i * 2 + 1])
                    r = done - PERIOD + i;
            }
        }
        printf("softfm_test: keys on 18 ticks apart: sound %d frames apart (387.6); %.1f ms after its tick (lead %u of "
               "the chip's samples: %.1f ms)\n", (int)(r - l), (l - f0) * 1000.0 / MIX, sf.lead,
               sf.lead * 1000.0 / SOFTFM_RATE);
        CHECK(l != ~0u && r != ~0u && r - l >= 387 - 22 && r - l <= 388 + 22);
    }

    /* A note of a millisecond (key on at one tick, off at the next): heard, and its release after. */
    start();
    sine(0, 0, 0, 0x30);
    run(4);
    until(tick + 2);
    key(0, 1);
    until(tick + 1);
    key(0, 0);
    m = run(8);
    printf("softfm_test: a note of one tick: peak %u\n", m);
    CHECK(m > 1000);

    /* Sleep: the note released, the renderer stops (asleep), the mixer plays out the ring and then silence with the
       time moving on, the chip not clocked; a write wakes the renderer, and the note sounds. */
    for (k = 0; k < 400 && !(sf.asleep && sf.made == sf.used); k++)
        run(1);
    printf("softfm_test: asleep and played out after %u periods of release\n", k);
    CHECK(sf.asleep && k > 0 && k < 400);
    n = sf.chip.env_counter, m = sf.slept, a = sf.used;
    for (k = 0; k < 10; k++)
        CHECK(run(1) == 0);
    CHECK(sf.chip.env_counter == n && sf.slept == m + 10 && sf.used > a + 5500 && sf.made == sf.used);
    k = (u32)softfm_write(&sf, 0xB0, 0x32, tick);
    CHECK(k == 1 && !sf.asleep);
    woken = 1;
    m = run(8);
    CHECK(!sf.asleep && sf.chip.env_counter != n && m > 1000 && sf.short_periods == 0);

    /* The level: full is the chip's own; muted nothing; half about half. */
    {
        u8 l = 255, r = 255, mu = 1, l2, r2, mu2;
        u32 full, half;
        run(4);
        full = run(4);
        softfm_level(&sf, 1, &l, &r, &mu);
        CHECK(run(4) == 0 && mu == 1);
        l = r = 128, mu = 0;
        softfm_level(&sf, 1, &l, &r, &mu);
        half = run(4);
        softfm_level(&sf, 0, &l2, &r2, &mu2);
        CHECK(l2 == 128 && r2 == 128 && mu2 == 0);
        printf("softfm_test: level 255: peak %u; 128: %u\n", full, half);
        CHECK(half * 2 >= full * 95 / 100 && half * 2 <= full * 105 / 100);
    }

    /* A key on right after its key off (a voice stolen): a sample between them, so the note starts again. A sine
       that decays to its sustain level 15 while held: a key on alone leaves it there, off and on at once brings it
       back to full. */
    start();
    sine(0, 15, 8, 0x30);
    key(0, 1);
    run(300);                                   /* (three and a half seconds: decayed) */
    m = run(4);
    key(0, 1);                                  /* (on again, as a bend writes it: no new note) */
    n = run(8);
    key(0, 0);
    key(0, 1);
    k = run(8);
    printf("softfm_test: held at its sustain: peak %u; keyed on again %u; off and on %u\n", m, n, k);
    CHECK(m < 600 && n < 600 && k > 2000);

    /* A full queue: its oldest made at once, counted; the rest placed as ever. */
    start();
    for (i = 0; i < SOFTFM_QUEUE + 88; i++)
        woken |= softfm_write(&sf, 0x40, (u8)(i & 0x3F), tick);
    CHECK(sf.early == 88 && sf.q_n == SOFTFM_QUEUE);
    run(8);
    CHECK(sf.q_n == 0 && sf.chip.regs[0x40] == ((SOFTFM_QUEUE + 87) & 0x3F) && sf.late == 0);

    /* The card stopped (no period for 200 ticks): a write is placed from now, a lead after the position where it
       stopped, and the next from there by its ticks, not from the old period (which put them after the writes made
       once the card played again: late). */
    start();
    sine(0, 0, 0, 0x30);
    run(4);
    tick += 200;
    a = sf.used;
    key(0, 1);
    n = sf.q_n ? sf.q_at[(sf.q_h + sf.q_n - 1) % SOFTFM_QUEUE] : 0;
    CHECK(sf.q_n == 0 || n == a + sf.lead);
    tick += 5;
    woken |= softfm_write(&sf, 0x40, 0x00, tick);
    CHECK(sf.q_at[(sf.q_h + sf.q_n - 1) % SOFTFM_QUEUE] == a + 5 * SOFTFM_RATE / 1024 + sf.lead);
    base = tick - (u32)((unsigned long long)done * 1024 / MIX);    /* (the card's clock from here) */
    m = run(8);
    CHECK(m > 1000 && sf.late == 0);

    /* A renderer that is late (not run for four periods): the ring runs dry, said, the position held; then it
       catches up. */
    start();
    sine(0, 0, 0, 0x30);
    key(0, 1);
    run(8);
    a = sf.short_periods;
    for (k = 0; k < 4; k++) {
        tick += 12;
        memset(acc, 0, sizeof acc);
        softfm_mix(&sf, acc, PERIOD, MIX, tick);
    }
    woken = 1;
    m = run(4);
    printf("softfm_test: the renderer late four periods: %u of them short, then a peak of %u\n", sf.short_periods - a,
           m);
    CHECK(sf.short_periods - a >= 1 && m > 1000);

    /* (SF3) A program at the chip's ports (0-3, as at 388h): AdLib's detection as FMTEST makes it (the timers reset,
       timer 1 at its shortest started, its flag up 80 us on and not before, the low bits an OPL3's); the interrupt's
       reset, the flags periodic, a mask, timer 2; 04h through port 2 an OPL2's timers but an OPL3's four-operator
       register; the timers never queued for the chip; a note through the ports sounds. */
    start();
    {
        u32 us = 5000, q;
#define OUT(r, v, t) (softfm_port_out(&sf, 0, (r), tick, (t)), woken |= softfm_port_out(&sf, 1, (v), tick, (t)))
        q = sf.q_n;
        OUT(4, 0x60, us);
        OUT(4, 0x80, us);
        CHECK((softfm_port_in(&sf, 0, us) & 0xE0) == 0);
        OUT(2, 0xFF, us);
        OUT(4, 0x21, us);
        CHECK(softfm_port_in(&sf, 0, us + 79) == 0);
        CHECK(softfm_port_in(&sf, 0, us + 81) == 0xC0);
        CHECK(softfm_port_in(&sf, 1, us + 81) == 0xFF && softfm_port_in(&sf, 2, us + 81) == 0xFF);
        OUT(4, 0x80, us + 100);                 /* (the flags reset; the timer runs on: next out at +160) */
        CHECK(softfm_port_in(&sf, 0, us + 159) == 0 && softfm_port_in(&sf, 0, us + 161) == 0xC0);
        OUT(4, 0x41, us + 200);                 /* (timer 1's flag masked: cleared, and hidden as it runs out) */
        CHECK(softfm_port_in(&sf, 0, us + 400) == 0);
        OUT(4, 0x60, us + 400);
        OUT(4, 0x80, us + 400);
        OUT(3, 0xFE, us + 400);                 /* (timer 2: 2 steps of 16 samples, 643.6 us) */
        OUT(4, 0x02, us + 400);
        CHECK(softfm_port_in(&sf, 0, us + 400 + 642) == 0 && softfm_port_in(&sf, 0, us + 400 + 645) == 0xA0);
        softfm_port_out(&sf, 2, 0x04, tick, us);                /* (04h of the second set, NEW clear: 04h) */
        softfm_port_out(&sf, 3, 0x80, tick, us + 700);
        CHECK(softfm_port_in(&sf, 0, us + 700) == 0 && sf.q_n == q);
        softfm_port_out(&sf, 2, 0x05, tick, us);                /* (NEW set: 104h is the chip's, queued) */
        softfm_port_out(&sf, 3, 0x01, tick, us);
        softfm_port_out(&sf, 2, 0x04, tick, us);
        softfm_port_out(&sf, 3, 0x00, tick, us);
        CHECK(sf.q_n == q + 2 && (sf.q[(sf.q_h + q + 1) % SOFTFM_QUEUE] & 0x1FF) == 0x104);
        OUT(0x20, 0x21, us), OUT(0x40, 0x3F, us), OUT(0x60, 0xF0, us), OUT(0x80, 0x05, us);
        OUT(0x23, 0x21, us), OUT(0x43, 0x00, us), OUT(0x63, 0xF0, us), OUT(0x83, 0x05, us);
        OUT(0xC0, 0x30, us), OUT(0xA0, 0x44, us), OUT(0xB0, 0x32, us);
        pump();
        m = run(8);
        printf("softfm_test: a program's note through the ports: peak %u\n", m);
        CHECK(m > 1000);
        softfm_timers_stop(&sf);
        CHECK(softfm_port_in(&sf, 0, us + 100000) == 0);
#undef OUT
    }

    /* (SF3) A program's turn over (softfm_hand_back, at a session's end and a machine's): one that left the chip an
       OPL3's (NEW set, four operators on, notes on in both sets: Duke Nukem 3D's Sound Blaster music, killed), then
       the next program's OPL2 note (C0h without OPL3's left and right bits). With only its voices keyed off, as
       before, the note is made and heard on neither side; handed back, the chip is an OPL2 again and it is heard. */
    {
        u32 heard[2];
        int h;
        for (h = 0; h < 2; h++) {
            start();
            wr(0x105, 0x01), wr(0x104, 0x3F);
            sine(0, 0, 0, 0x30), key(0, 1), wr(0x1B0, 0x32);
            run(8);
            if (h) {
                woken |= softfm_hand_back(&sf, tick);
                pump();
            } else {
                for (k = 0; k < 9; k++)
                    wr((u16)(0xB0 + k), 0), wr((u16)(0x1B0 + k), 0);
            }
            run(1000);                          /* (released: quiet) */
            CHECK(!(sf.chip.regs[0xB0] & 0x20) && !(sf.chip.regs[0x1B0] & 0x20));
            if (h)
                CHECK(sf.chip.regs[0x105] == 0 && sf.chip.regs[0x104] == 0 && sf.nw == 0);
            sine(1, 0, 0, 0x00), key(1, 1);
            heard[h] = run(8);
        }
        printf("softfm_test: an OPL2 program's note after an OPL3 program's turn: peak %u with its voices keyed off "
               "alone, %u handed back\n", heard[0], heard[1]);
        CHECK(heard[0] < 100 && heard[1] > 1000);
    }

    /* softopl's fast mode against its exact mode (fm.c's notes: eight instruments, two drums, a bend; each by itself
       and all a second apart): sample for sample, and as the ear has them. The comparison is shown its teeth first:
       a note keyed on three samples late, and one 2.25 dB down, must each be told apart, and only they. */
    {
        s16 *ex = malloc(SONG * sizeof *ex), *fa = malloc(SONG * sizeof *fa);
        u32 same = 0;
        CHECK(compare("exact, note 3 three samples late", 0, 3, -1, 1) == 1);
        CHECK(compare("exact, note 9 at velocity 100", 0, -1, 9, 1) == 1);
        play(ex, -1, 0, -1, -1);
        play(fa, -1, 1, -1, -1);
        for (i = 0; i < SONG; i++)
            same += ex[i] == fa[i];
        printf("softfm_test: fast against exact, the song: %u of %u samples the same\n", same, SONG);
        CHECK(same == SONG);
        CHECK(compare("fast against exact", 1, -1, -1, 2) == 0);
        free(ex), free(fa);
    }

    /* What it costs here, at the kernel's rate (fm.c's flute on each voice): the chip a sample, exact and fast;
       and a mixer period's worth (256 frames, 577 of the chip's samples) split as the kernel splits it: the
       renderer (a thread, interrupts on between chunks) and the mixer's part (in the card's interrupt). SF2's first
       cut did both in the interrupt. */
    {
        static struct softopl c;
        static s16 buf[2 * 4096];
        u32 voices[4] = { 0, 1, 9, 18 }, fast, j, reps = 100;
        double t0, t1, t2, chip_ns[4][2], ren[2] = { 0, 0 }, mx[2] = { 0, 0 };
        for (j = 0; j < 4; j++)
            for (fast = 0; fast < 2; fast++) {
                cut = &c;
                softopl_reset(cut);
                if (fast)
                    softopl_fast(cut, 1);
                fm_reset(wr1, 1);
                fm_message(0xC0, 73, 0);
                for (i = 0; i < voices[j]; i++)
                    fm_message((u8)(0x90 | (i % 9)), (u8)(48 + i), 127);
                softopl_render(cut, buf, 4096);
                t0 = now_ns();
                for (i = 0; i < reps; i++)
                    softopl_render(cut, buf, 4096);
                t1 = now_ns();
                chip_ns[j][fast] = (t1 - t0) / (reps * 4096.0);
            }
        printf("softfm_test: the chip a sample, exact/fast: silent %.0f/%.0f ns, one voice %.0f/%.0f, nine %.0f/%.0f, "
               "eighteen %.0f/%.0f\n", chip_ns[0][0], chip_ns[0][1], chip_ns[1][0], chip_ns[1][1], chip_ns[2][0],
               chip_ns[2][1], chip_ns[3][0], chip_ns[3][1]);
        for (j = 0; j < 2; j++) {
            start();
            fm_reset(wr, 1);
            fm_message(0xC0, 73, 0);
            for (i = 0; i < (j ? 18u : 1u); i++)
                fm_message((u8)(0x90 | (i % 9)), (u8)(48 + i), 127);
            run(16);
            for (i = 0; i < 2000; i++) {
                t0 = now_ns();
                while (softfm_render(&sf))
                    ;
                memset(acc, 0, sizeof acc);
                done += PERIOD;
                tick = base + done * 1024 / MIX;
                t1 = now_ns();
                softfm_mix(&sf, acc, PERIOD, MIX, tick);
                t2 = now_ns();
                ren[j] += t1 - t0, mx[j] += t2 - t1;
            }
            CHECK(sf.short_periods == 0);
        }
        printf("softfm_test: a period's worth, one voice: the renderer %.1f us, the mixer's part %.1f us; eighteen: "
               "%.1f us, %.1f us (SF2's first cut: both in the interrupt)\n", ren[0] / 2000 / 1000,
               mx[0] / 2000 / 1000, ren[1] / 2000 / 1000, mx[1] / 2000 / 1000);
    }

    if (fails)
        return 1;
    printf("softfm_test: ok\n");
    return 0;
}
