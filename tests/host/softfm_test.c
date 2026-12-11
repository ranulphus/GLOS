/* Soft FM (kernel/drv/softfm.c; docs/v1/soft-fm-plan.md, SF2): the soft OPL3 as the mixer's source. At the chip's
 * own rate its samples come out as softopl renders them (two frames late); fm.c's flute at 22,050 Hz is 370 Hz;
 * a write lands in the period where its tick says; a note of a millisecond is heard; a key on right after the
 * same channel's key off starts the note again; a quiet chip sleeps (nothing rendered) and a write wakes it; the
 * FM channel's level and mute; a full queue; and what a period costs here (said, not checked). */
#include <stdio.h>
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
static s32 acc[PERIOD * 2];

static void wr(u16 reg, u8 v) { softfm_write(&sf, reg, v, tick); }

static void mix(u32 frames, u32 rate)
{
    memset(acc, 0, sizeof acc);
    softfm_mix(&sf, acc, frames, rate, tick);
}

static u32 peak(u32 frames)
{
    u32 i, m = 0;
    for (i = 0; i < frames * 2; i++)
        if ((u32)(acc[i] < 0 ? -acc[i] : acc[i]) > m)
            m = (u32)(acc[i] < 0 ? -acc[i] : acc[i]);
    return m;
}

/* periods at 22,050 Hz, the tick moving on as the card's clock would have it; the loudest sample of all */
static u32 run(u32 periods)
{
    static u32 rem;                             /* (a tick's part over) */
    u32 m = 0;
    while (periods--) {
        rem += PERIOD * 1024;
        tick += rem / MIX;
        rem %= MIX;
        mix(PERIOD, MIX);
        if (peak(PERIOD) > m)
            m = peak(PERIOD);
    }
    return m;
}

static double now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e9 + t.tv_nsec;
}

/* A plain sine on channel 0 (the modulator silent), sustained at sustain level sl, decaying at dr. */
static void sine(u32 ch, u32 sl, u32 dr)
{
    static const u8 slot[9] = { 0, 1, 2, 8, 9, 10, 16, 17, 18 };
    u8 m = slot[ch], c = (u8)(slot[ch] + 3);
    wr(0x20 + m, 0x21), wr(0x40 + m, 0x3F), wr(0x60 + m, 0xFF), wr(0x80 + m, 0x0F), wr(0xE0 + m, 0);
    wr(0x20 + c, 0x21), wr(0x40 + c, 0x00), wr((u16)(0x60 + c), (u8)(0xF0 | dr)), wr((u16)(0x80 + c), (u8)(sl << 4 | 4));
    wr(0xE0 + c, 0), wr((u16)(0xC0 + ch), 0x31);
    wr((u16)(0xA0 + ch), 0x44);                 /* (580, block 4: A 440) */
}

static void key(u32 ch, int on) { wr((u16)(0xB0 + ch), (u8)((on ? 0x20 : 0) | 4 << 2 | 2)); }

int main(void)
{
    static s16 ref[2 * 2048];
    static struct softopl chip2;
    u32 i, n, k, first, up, m;

    /* At the chip's own rate the samples are softopl's, two frames late (the pair the first frame is between
       starts as silence), through the queue: fm.c's reset and a note, all at the first period's start. */
    softfm_init(&sf);
    softopl_reset(&chip2);
    softopl_render(&chip2, ref, 1);             /* (as softfm_init: the reset looked at once) */
    tick = 0;
    fm_reset(wr, 1);
    fm_message(0xC0, 73, 0);
    fm_message(0x90, 66, 127);
    for (i = 0; i < sf.q_n; i++) {              /* (the same writes, straight into the second chip) */
        u32 e = sf.q[(sf.q_h + i) % SOFTFM_QUEUE], r = e & 0x1FF;
        softopl_write(&chip2, r & 0x100 ? 2 : 0, (u8)r);
        softopl_write(&chip2, r & 0x100 ? 3 : 1, (u8)(e >> 9));
    }
    softopl_render(&chip2, ref, 2048);
    for (k = n = 0; k < 8; k++) {
        tick = k * 5;
        mix(PERIOD, SOFTFM_RATE);
        for (i = 0; i < PERIOD; i++, n++) {
            s16 l = n >= 2 ? ref[(n - 2) * 2] : 0, r = n >= 2 ? ref[(n - 2) * 2 + 1] : 0;
            if (acc[i * 2] != l || acc[i * 2 + 1] != r) {
                printf("softfm_test: frame %u: %d,%d against %d,%d\n", n, acc[i * 2], acc[i * 2 + 1], l, r);
                fails++;
                k = 8;
                break;
            }
        }
    }
    CHECK(sf.periods == 8 && sf.slept == 0 && sf.made >= 8 * PERIOD);
    CHECK(peak(PERIOD) > 1000);

    /* fm.c's flute, F sharp (key 66), at the mixer's 22,050 Hz: 370 Hz by its rising crossings over a second. */
    softfm_init(&sf);
    tick = 0;
    fm_reset(wr, 1);
    fm_message(0xC0, 73, 0);
    fm_message(0x90, 66, 127);
    for (k = up = 0, first = 1; k < 86; k++) {  /* (86 periods: a second) */
        static s32 last;
        tick += 12;
        mix(PERIOD, MIX);
        for (i = 0; i < PERIOD; i++) {
            if (!first && last < 0 && acc[i * 2] >= 0)
                up++;
            last = acc[i * 2], first = 0;
        }
    }
    printf("softfm_test: the flute's F sharp: %u rising crossings in %u frames (370 Hz: %u)\n", up, 86 * PERIOD,
           370 * 86 * PERIOD / MIX);
    CHECK(up >= 366 * 86 * PERIOD / MIX && up <= 374 * 86 * PERIOD / MIX);

    /* A write's place: a period asleep, a key on at its sixth tick of twelve, the next period: silent until about
       half way (the chip's samples 288 of 577 is the mixer's frame 128, one or two later for the frames' pair). */
    softfm_init(&sf);
    tick = 100;
    sine(0, 0, 0);
    mix(PERIOD, MIX);                           /* (the set-up: one period, then quiet) */
    tick = 112;
    mix(PERIOD, MIX);
    CHECK(sf.asleep && peak(PERIOD) == 0);
    tick = 118;
    key(0, 1);
    tick = 124;
    mix(PERIOD, MIX);
    for (first = 0; first < PERIOD && acc[first * 2] == 0; first++)
        ;
    printf("softfm_test: a key on at tick 6 of 12: first sound at frame %u of %u\n", first, PERIOD);
    CHECK(first >= 124 && first <= 134);

    /* A note of a millisecond (key on at one tick, off at the next) within a period: heard, and its release after. */
    softfm_init(&sf);
    tick = 200;
    sine(0, 0, 0);
    mix(PERIOD, MIX);
    tick = 212;
    mix(PERIOD, MIX);
    tick = 214;
    key(0, 1);
    tick = 215;
    key(0, 0);
    tick = 224;
    mix(PERIOD, MIX);
    m = peak(PERIOD);
    printf("softfm_test: a note of one tick: peak %u\n", m);
    CHECK(m > 1000);

    /* Sleep: the note released, the chip goes quiet and sleeps; asleep, nothing is rendered and nothing comes out;
       a write wakes it. */
    for (k = 0; k < 400 && !sf.asleep; k++) {
        tick += 12;
        mix(PERIOD, MIX);
    }
    printf("softfm_test: asleep after %u periods of release\n", k);
    CHECK(sf.asleep && k > 0 && k < 400);
    n = sf.made, m = sf.slept;
    for (k = 0; k < 10; k++) {
        tick += 12;
        mix(PERIOD, MIX);
        CHECK(peak(PERIOD) == 0);
    }
    CHECK(sf.made == n && sf.slept == m + 10);
    key(0, 1);
    tick += 12;
    mix(PERIOD, MIX);
    CHECK(!sf.asleep && sf.made > n && peak(PERIOD) > 1000);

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
        l = r = 255;
        softfm_level(&sf, 1, &l, &r, &mu);
    }

    /* A key on right after its key off (a voice stolen): a sample between them, so the note starts again. A sine
       that decays to its sustain level 15 (-45 dB) while held: a key on alone leaves it there, off and on at once
       brings it back to full. */
    softfm_init(&sf);
    tick = 1000;
    sine(0, 15, 8);
    key(0, 1);
    tick += 12;
    mix(PERIOD, MIX);
    m = run(300);                               /* (three and a half seconds: decayed) */
    m = run(4);
    key(0, 1);                                  /* (on again, as a bend writes it: no new note) */
    n = run(4);
    key(0, 0);
    key(0, 1);
    k = run(4);
    printf("softfm_test: held at its sustain: peak %u; keyed on again %u; off and on %u\n", m, n, k);
    CHECK(m < 600 && n < 600 && k > 2000);

    /* A full queue: its oldest made at once, counted; the rest placed as ever. */
    softfm_init(&sf);
    tick = 5000;
    for (i = 0; i < SOFTFM_QUEUE + 88; i++)
        wr(0x40, (u8)(i & 0x3F));
    CHECK(sf.early == 88 && sf.q_n == SOFTFM_QUEUE);
    tick += 12;
    mix(PERIOD, MIX);
    CHECK(sf.q_n == 0 && sf.chip.regs[0x40] == ((SOFTFM_QUEUE + 87) & 0x3F));

    /* What a period costs here: asleep, one voice, eighteen (fm.c's flute on every voice). */
    {
        double t0, t1, t2, t3;
        u32 reps = 2000;
        softfm_init(&sf);
        tick = 10000;
        fm_reset(wr, 1);
        run(200);
        t0 = now_ns();
        run(reps);
        t1 = now_ns();
        fm_message(0xC0, 73, 0);
        fm_message(0x90, 66, 127);
        run(2);
        t2 = now_ns();
        run(reps);
        t3 = now_ns();
        printf("softfm_test: a period (%u frames at %u Hz, %u of the chip's): asleep %.0f ns, one voice %.0f ns",
               PERIOD, MIX, PERIOD * SOFTFM_RATE / MIX, (t1 - t0) / reps, (t3 - t2) / reps);
        for (i = 0; i < 18; i++)
            fm_message((u8)(0x90 | (i % 9)), (u8)(48 + i), 127);
        run(2);
        t0 = now_ns();
        run(reps);
        t1 = now_ns();
        printf(", eighteen %.0f ns\n", (t1 - t0) / reps);
    }

    if (fails)
        return 1;
    printf("softfm_test: ok\n");
    return 0;
}
