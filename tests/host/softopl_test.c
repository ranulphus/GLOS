/* The soft OPL3 (kernel/drv/softopl.c) against what it was ported from: ymfm's ymf262 (third_party/ymfm, built by
 * g++; tests/host/softopl_oracle.cpp). Each script writes the same registers to both and renders at least two
 * seconds of the chip's samples in chunks between its writes: every sample (left and right) and every status read
 * must be the same. A line each: PASS or FAIL, the frames compared, the loudest sample (a script meant to sound
 * that made none fails too). */
#include <stdio.h>
#include <string.h>

#include "fm.h"
#include "softopl.h"

void *oracle_new(void);
void oracle_free(void *o);
void oracle_write(void *o, unsigned port, unsigned char data);
unsigned char oracle_status(void *o);
void oracle_render(void *o, short *stereo, unsigned frames);
int oracle_odd(void *o);

#define RATE  (SOFTOPL_CLOCK / SOFTOPL_DIV)     /* 49,715 samples a second */
#define CHUNK 512

static struct softopl chip;
static void *ref;
static const char *name;
static u32 frames, differ, first_frame, reads, bad_reads, loud, clipped, fails;
static s16 first_soft[2], first_ref[2];
static u8 first_status[2];

/* ---- both chips */

static void port(u32 p, u8 v)
{
    softopl_write(&chip, p, v);
    oracle_write(ref, p, v);
}

static void w(u32 reg, u8 v)                    /* a register, through the address and data ports */
{
    u32 p = (reg & 0x100) ? 2 : 0;
    port(p, (u8)reg);
    port(p + 1, v);
}

static void render(u32 n)
{
    static s16 a[2 * CHUNK], b[2 * CHUNK];
    while (n) {
        u32 k = n < CHUNK ? n : CHUNK, i;
        softopl_render(&chip, a, k);
        oracle_render(ref, b, k);
        for (i = 0; i < 2 * k; i++) {
            u32 m = (u32)(a[i] < 0 ? -a[i] : a[i]);
            if (m > loud)
                loud = m;
            clipped += m >= 32767;
            if (a[i] != b[i] && differ++ == 0) {
                first_frame = frames + i / 2;
                first_soft[0] = a[i & ~1u], first_soft[1] = a[i | 1];
                first_ref[0] = b[i & ~1u], first_ref[1] = b[i | 1];
            }
        }
        frames += k;
        n -= k;
    }
}

static void ms(u32 t) { render(t * RATE / 1000); }

static u8 status(void)
{
    u8 a = softopl_status(&chip), b = oracle_status(ref);
    if (a != b && bad_reads++ == 0)
        first_status[0] = a, first_status[1] = b;
    reads++;
    return a;
}

static int fast;                                /* (SF2b) the port in fast mode: still every sample ymfm's */

static void begin(const char *n)
{
    static char named[32];
    snprintf(named, sizeof named, "%s%s", n, fast ? " fast" : "");
    name = named;
    frames = differ = first_frame = reads = bad_reads = loud = clipped = 0;
    softopl_reset(&chip);
    if (fast)
        softopl_fast(&chip, 1);
    ref = oracle_new();
}

static void end(u32 min_frames, int sounds)
{
    int ok = differ == 0 && bad_reads == 0 && frames >= min_frames && (!sounds || loud > 0) && !oracle_odd(ref);
    printf("softopl_test: %-19s %s: %u frames (%u ms), %u status reads, loudest %u (%u at the rails)", name,
           ok ? "PASS" : "FAIL", frames, frames * 1000 / RATE, reads, loud, clipped);
    if (differ)
        printf("; %u samples differ, the first at frame %u: %d,%d, ymfm %d,%d", differ, first_frame,
               first_soft[0], first_soft[1], first_ref[0], first_ref[1]);
    if (bad_reads)
        printf("; %u status reads differ, the first %02X, ymfm %02X", bad_reads, first_status[0], first_status[1]);
    if (frames < min_frames)
        printf("; too short");
    if (sounds && loud == 0)
        printf("; silent");
    if (oracle_odd(ref))
        printf("; ymfm set a timer of no whole samples");
    printf("\n");
    fails += !ok;
    oracle_free(ref);
}

/* ---- voices by hand */

struct opdef { u8 r20, r40, r60, r80, re0; };

static u32 half(u32 ch) { return ch >= 9 ? 0x100 : 0; }
static u32 mod_off(u32 ch) { u32 k = ch % 9; return half(ch) + k % 3 + 8 * (k / 3); }
static u32 car_off(u32 ch) { return mod_off(ch) + 3; }

static void op_set(u32 off, const struct opdef *d)
{
    w(0x20 + off, d->r20);
    w(0x40 + off, d->r40);
    w(0x60 + off, d->r60);
    w(0x80 + off, d->r80);
    w(0xE0 + off, d->re0);
}

static void voice(u32 ch, struct opdef m, struct opdef c, u8 c0)
{
    op_set(mod_off(ch), &m);
    op_set(car_off(ch), &c);
    w(half(ch) + 0xC0 + ch % 9, c0);
}

static void key(u32 ch, u32 block, u32 fnum, int on)
{
    w(half(ch) + 0xA0 + ch % 9, (u8)fnum);
    w(half(ch) + 0xB0 + ch % 9, (u8)((on ? 0x20 : 0) | block << 2 | (fnum >> 8 & 3)));
}

static void opl3(int on) { w(0x105, on ? 1 : 0); }

/* ---- the scripts */

/* GLOS's FM driver's own writes (kernel/drv/fm.c, the GENMIDI bank of kernel/drv/fmbank.c): a bar of a band */
static void fm_wr(u16 reg, u8 v) { w(reg, v); }
static void midi(u32 t, u8 st, u8 d1, u8 d2) { ms(t); fm_message(st, d1, d2); }

static void s_genmidi(int is_opl3)
{
    static const u8 melody[8] = { 72, 74, 76, 79, 77, 76, 74, 72 };
    u32 beat;
    fm_reset(fm_wr, is_opl3);
    midi(0, 0xC0, 0, 0);                        /* piano */
    midi(0, 0xC1, 2, 0);                        /* electric grand: two voices (on an OPL3) */
    midi(0, 0xC2, 73, 0);                       /* flute */
    midi(0, 0xC3, 19, 0);                       /* church organ: two voices */
    midi(0, 0xC4, 33, 0);                       /* bass */
    midi(0, 0xB1, 10, 0);                       /* the grand on the left, the flute on the right */
    midi(0, 0xB2, 10, 127);
    midi(0, 0xB3, 7, 70);
    for (beat = 0; beat < 16; beat++) {
        u8 root = beat < 8 ? 60 : 65;
        if (beat % 8 == 0) {
            midi(0, 0x90, root, 100), midi(0, 0x90, (u8)(root + 4), 90), midi(0, 0x90, (u8)(root + 7), 80);
            midi(0, 0x91, (u8)(root - 12), 100), midi(0, 0x93, (u8)(root + 12), 70);
            midi(0, 0xB1, 64, 127);             /* the grand's pedal down */
            midi(0, 0x81, (u8)(root - 12), 0);  /* (held by it) */
        }
        if (beat % 4 == 0)
            midi(0, 0x99, 35, 127);             /* bass drum */
        if (beat % 8 == 4)
            midi(0, 0x99, 38, 120);             /* snare */
        midi(0, 0x99, beat % 2 ? 42 : 46, 90);  /* hi-hats */
        if (beat == 0 || beat == 8)
            midi(0, 0x99, 49, 100);             /* crash */
        midi(0, 0x94, (u8)((beat % 2 ? 43 : 36) + (beat < 8 ? 0 : 5)), 110);
        midi(0, 0x92, melody[beat % 8], (u8)(80 + beat * 2));
        midi(60, 0xE2, 0, (u8)(64 + (beat % 4) * 8));  /* the flute bent up */
        midi(30, 0xE2, 0, 64);
        midi(20, 0x84, (u8)((beat % 2 ? 43 : 36) + (beat < 8 ? 0 : 5)), 0);
        midi(15, 0x82, melody[beat % 8], 0);
        if (beat == 7) {
            midi(0, 0x80, 60, 0), midi(0, 0x80, 64, 0), midi(0, 0x80, 67, 0), midi(0, 0x83, 72, 0);
            midi(0, 0xB1, 64, 0);               /* the pedal up: the held note released */
            midi(0, 0xB0, 11, 60);              /* the piano's expression down */
            midi(0, 0xB3, 7, 127);
        }
    }
    midi(0, 0xB0, 123, 0);                      /* all notes off on the piano */
    midi(200, 0xB0, 121, 0);
    fm_silence();
    if (is_opl3) {
        ms(300);
        fm_leave();                             /* a program's for a while: an OPL2's registers, silent */
        ms(200);
        fm_back();
        midi(0, 0x92, 81, 127);
        midi(300, 0x82, 81, 0);
    }
    ms(1000);                                   /* the release tails */
    fm_end();
}

static const struct opdef plain = { 0x01, 0x10, 0xF2, 0x24, 0 }, pcar = { 0x01, 0x00, 0xF4, 0x25, 0 };

/* every waveform: as a carrier alone (algorithm 1, the modulator silent) and modulated */
static void s_waveforms(int is_opl3)
{
    u32 wf;
    opl3(is_opl3);
    w(0x01, 0x20);
    for (wf = 0; wf < 8; wf++) {
        struct opdef m = { 0x21, (u8)(0x18 + wf), 0xF3, 0x13, (u8)((wf + 3) % 8) };
        struct opdef c = { 0x21, 0x10, 0xF2, 0x14, (u8)wf };
        struct opdef silent = { 0x21, 0x3F, 0xF0, 0x0F, 0 };
        voice(wf, m, c, (u8)(0x30 | (wf % 8) << 1));                    /* modulated, feedback as wf */
        voice(9 + wf, silent, c, 0x31);                                 /* alone */
        key(wf, 3 + wf % 3, 0x200 + wf * 37, 1);
        key(9 + wf, 4, 0x158 + wf * 53, 1);
        ms(40);
    }
    ms(2200);
    for (wf = 0; wf < 8; wf++)
        key(wf, 3 + wf % 3, 0x200 + wf * 37, 0), key(9 + wf, 4, 0x158 + wf * 53, 0);
    ms(600);
}

/* four-operator voices: the OPL3's four algorithms, 104h changed under sounding notes, keys on a channel whose
 * operators its partner has, a key on in the same sample as 104h's write */
static void s_fourop(void)
{
    static const u8 chans[6] = { 0, 1, 2, 9, 10, 11 };
    u32 i, j;
    opl3(1);
    w(0x104, 0x3F);
    for (i = 0; i < 6; i++) {
        u32 ch = chans[i];
        struct opdef o[4] = {
            { (u8)(0x20 | (i + 1)), (u8)(0x10 + 2 * i), 0xF4, 0x23, (u8)(i % 4) },
            { 0x21, (u8)(0x08 + i), 0xD3, 0x34, 0 },
            { (u8)(0x22 + i % 2), 0x14, 0xE2, 0x45, (u8)((i + 2) % 8) },
            { 0x21, 0x00, 0xF2, 0x26, 0 },
        };
        u32 c0 = 0x30 | ((i + 3) % 8) << 1 | (i & 1), c3 = 0x30 | (i >> 1 & 1);
        op_set(mod_off(ch), &o[0]), op_set(car_off(ch), &o[1]);
        op_set(mod_off(ch + 3), &o[2]), op_set(car_off(ch + 3), &o[3]);
        w(half(ch) + 0xC0 + ch % 9, (u8)c0);
        w(half(ch) + 0xC3 + ch % 9, (u8)c3);
    }
    for (i = 0; i < 6; i++) {
        key(chans[i], 3 + i % 3, 0x181 + i * 41, 1);
        ms(80);
    }
    key(3, 4, 0x200, 1);                        /* (no operators of its own: nothing) */
    ms(700);
    w(0x104, 0x05);                             /* channels 1 and 10-11 two-operator again, under their notes */
    voice(4, plain, pcar, 0x31);
    key(4, 5, 0x1C0, 1);
    ms(400);
    key(10, 3, 0x2A0, 0);
    w(0x104, 0x3F);                             /* and back, with a key in the same sample */
    key(1, 4, 0x150, 1);
    ms(500);
    w(0x104, 0x00);
    for (j = 0; j < 6; j++)
        key(j, 4, 0x120 + j * 30, 1);
    ms(300);
    for (i = 0; i < 18; i++)
        w(half(i) + 0xB0 + i % 9, 0);
    ms(700);
}

/* rhythm mode: each of the five, together, the bass drum's two algorithms, the noise; then the OPL2's way */
static void s_rhythm(void)
{
    static const u8 pattern[16] = { 0x11, 0x01, 0x09, 0x01, 0x13, 0x05, 0x09, 0x03,
                                    0x11, 0x01, 0x0B, 0x05, 0x17, 0x01, 0x1F, 0x02 };
    const struct opdef bd_m = { 0x01, 0x0B, 0xF8, 0x47, 0 }, bd_c = { 0x00, 0x08, 0xF6, 0x67, 0 };
    const struct opdef hh = { 0x01, 0x08, 0xF7, 0x07, 0 }, sd = { 0x01, 0x0A, 0xF8, 0x48, 0 };
    const struct opdef tom = { 0x05, 0x08, 0xF7, 0x37, 0 }, tc = { 0x01, 0x0B, 0xF5, 0x35, 0 };
    u32 i, pass;
    for (pass = 0; pass < 2; pass++) {
        opl3(pass == 0);
        voice(6, bd_m, bd_c, (u8)(0x30 | 0x0C | pass));     /* (pass 1: algorithm 1, operator 1 dropped) */
        op_set(mod_off(7), &hh), op_set(car_off(7), &sd), w(0xC7, 0x30);
        op_set(mod_off(8), &tom), op_set(car_off(8), &tc), w(0xC8, 0x20);  /* (with NEW: the right only) */
        key(6, 2, 0x158, 0), key(7, 4, 0x1F0, 0), key(8, 3, 0x2C0, 0);
        for (i = 0; i < 32; i++) {
            w(0xBD, (u8)(0x20 | (i >= 16 ? 0xC0 : 0) | pattern[i % 16]));
            ms(35);
            w(0xBD, (u8)(0x20 | (i >= 16 ? 0xC0 : 0) | (pattern[i % 16] & 0x08)));   /* (the snare held) */
            ms(25);
        }
        w(0xBD, 0x20);
        ms(300);
    }
    w(0xBD, 0x3F);                              /* all five, then rhythm off under them: channels 6-8 melodic */
    ms(200);
    w(0xBD, 0x00);
    key(6, 4, 0x158, 1), key(7, 4, 0x1F0, 1), key(8, 3, 0x2C0, 1);
    ms(400);
    w(0xBD, 0x20);                              /* rhythm again with the channels' keys on */
    ms(300);
    w(0xBD, 0x00);
    key(6, 4, 0x158, 0), key(7, 4, 0x1F0, 0), key(8, 3, 0x2C0, 0);
    ms(500);
}

/* the NEW bit clear: an OPL2's two waveform bits and both sides whatever C0h says, the second set's address
 * folded onto the first (105h aside), and NEW set and cleared under sounding notes */
static void s_opl2(void)
{
    u32 i;
    opl3(0);
    w(0x01, 0x20);
    for (i = 0; i < 9; i++) {
        struct opdef m = { (u8)(0x20 | (i + 1)), (u8)(0x12 + i), 0xF2, 0x24, (u8)(i % 8) };
        struct opdef c = { 0x21, 0x0C, 0xF3, 0x25, (u8)(7 - i % 8) };
        voice(i, m, c, (u8)(i << 4 | (i % 7) << 1 | (i & 1)));          /* (output bits as they come) */
    }
    for (i = 0; i < 9; i++) {
        key(i, 2 + i % 5, 0x170 + i * 29, 1);
        ms(30);
    }
    ms(500);
    w(0x1A0, 0x40);                             /* the second set's channel 0 is the first's now */
    w(0x1B0, 0x2E);
    w(0x1C1, 0x0E);
    ms(300);
    opl3(1);                                    /* NEW: the output bits count, three bits of waveform */
    w(0x1C0, 0x31);
    voice(9, plain, pcar, 0x31);
    key(9, 5, 0x200, 1);
    w(0xE3, 0x06);
    ms(500);
    w(0x105, 0x00);                             /* and back */
    w(0x1B0, 0x00);                             /* (channel 0's key off, not channel 9's) */
    ms(400);
    for (i = 0; i < 9; i++)
        w(0xB0 + i, 0);
    w(0x08, 0x40);
    for (i = 0; i < 9; i += 2)
        key(i, 4, 0x1A0 + i * 11, 1);
    ms(500);
    for (i = 0; i < 9; i++)
        w(0xB0 + i, 0);
    ms(400);
}

/* key scaling: levels 0-3 and rates on and off over the blocks and F-numbers, both note selects */
static void s_keyscale(void)
{
    u32 step, ch;
    opl3(1);
    for (step = 0; step < 48; step++) {
        if (step == 24)
            w(0x08, 0x40);
        for (ch = 0; ch < 8; ch++) {
            u32 ksl = ch % 4, ksr = ch / 4, block = (step + ch) % 8, fnum = 0x40 + (step * 97 + ch * 131) % 0x3C0;
            struct opdef m = { (u8)(ksr << 4 | 0x01), (u8)(ksl << 6 | 0x14), 0xA8, 0x46, 0 };
            struct opdef c = { (u8)(ksr << 4 | 0x01), (u8)(ksl << 6 | 0x04), 0xB6, 0x5A, 0 };
            voice(ch, m, c, 0x32);
            key(ch, block, fnum, 1);
        }
        ms(30);
        for (ch = 0; ch < 8; ch++)
            w(0xB0 + ch, (u8)(chip.regs[0xB0 + ch] & ~0x20));
        ms(20);
    }
    ms(200);
}

/* tremolo and vibrato: each operator's AM and VIB, the four depths (BDh bits 7 and 6), F-numbers whose top bits
 * scale the vibrato */
static void s_lfo(void)
{
    u32 d, ch;
    opl3(1);
    for (ch = 0; ch < 9; ch++) {
        struct opdef m = { (u8)(0x21 | (ch & 1) << 7 | (ch & 2) << 5), 0x1C, 0xF1, 0x03, 0 };
        struct opdef c = { (u8)(0x21 | (ch & 4) << 5 | 0x40), 0x0C, 0xF1, 0x05, (u8)(ch % 3) };
        voice(ch, m, c, (u8)(0x30 | (ch % 4) << 1));
        key(ch, 2 + ch % 6, 0x80 + ch * 0x6F, 1);
    }
    for (d = 0; d < 4; d++) {
        w(0xBD, (u8)(d << 6));
        ms(650);
    }
    for (ch = 0; ch < 9; ch++)
        w(0xB0 + ch, (u8)(chip.regs[0xB0 + ch] & ~0x20));
    ms(300);
}

/* feedback 0-7, both algorithms, on a few waveforms */
static void s_feedback(void)
{
    u32 ch;
    opl3(1);
    for (ch = 0; ch < 16; ch++) {
        u32 c = ch < 8 ? ch : ch + 1;           /* (channels 0-7 and 9-16) */
        struct opdef m = { 0x21, (u8)(ch < 8 ? 0x00 : 0x10), 0xF0, 0x0F, (u8)(ch % 3 ? 0 : ch % 8) };
        struct opdef cr = { 0x21, (u8)(ch < 8 ? 0x12 : 0x3F), 0xF0, 0x0F, 0 };
        voice(c, m, cr, (u8)(0x30 | (ch % 8) << 1 | (ch >= 8)));
        key(c, 4, 0x150 + ch * 23, 1);
    }
    ms(2500);
}

/* the timers: an AdLib card's detection, both timers by the sample, the masks and the interrupt's reset, values
 * changed while counting, stopped, timer 2's short first step, 04h reached through the second set's port with
 * NEW clear */
static void s_timers(void)
{
    u8 st0, st1;
    u32 i, k = 0;
    voice(0, plain, pcar, 0x31);
    key(0, 4, 0x200, 1);
    w(0x04, 0x60);                              /* the detection: the flags reset, the interrupt reset */
    w(0x04, 0x80);
    st0 = status();
    w(0x02, 0xFF);                              /* timer 1 at its shortest, timer 2 masked */
    w(0x04, 0x21);
    for (i = 0; i < 6; i++)
        render(1), status();
    st1 = status();
    w(0x04, 0x60);
    w(0x04, 0x80);
    if ((st0 & 0xE0) != 0 || (st1 & 0xE0) != 0xC0) {
        printf("softopl_test: timers: the detection read %02X then %02X (wanted 00, C0)\n", st0, st1);
        fails++;
    }
    status();
    w(0x03, 0xFE);                              /* timer 2: 32 samples, less its first step */
    w(0x04, 0x02);
    for (i = 0; i < 40; i++)
        render(1), status();
    w(0x04, 0x80);
    status();
    w(0x02, 0x80), w(0x03, 0xF0);
    w(0x04, 0x03);
    for (i = 1; i <= 2800; i++) {               /* every sample's status, the flags reset often */
        u8 st;
        render(1);
        st = status();
        if (i < 512 && (st & 0x40))
            k = 1;
        if (i == 512 && !(st & 0x40)) {
            printf("softopl_test: timers: timer 1 at 80h not done after 512 samples\n");
            fails++;
        }
        if (k == 1 && i < 512) {
            printf("softopl_test: timers: timer 1 at 80h done after %u samples (wanted 512)\n", i);
            fails++, k = 0;
        }
        if (i % 300 == 0)
            w(0x04, 0x80);                      /* (the interrupt reset: the timers count on) */
        if (i % 700 == 350)
            w(0x04, (u8)(0x03 | (i / 700 % 4) << 5));  /* masks, which reset their flags too */
        if (i == 1100)
            w(0x02, 0x10), w(0x03, 0x01);       /* (new values: at the next load) */
        if (i == 1900)
            w(0x04, 0x00), w(0x04, 0x03);
    }
    w(0x04, 0x00);                              /* stopped: the flags stay */
    render(500), status();
    for (k = 0; k < 16; k++) {                  /* timer 2's start at each of its 16 phases */
        render(1 + k);
        w(0x03, 0xFF);
        w(0x04, 0x02);
        for (i = 0; i < 18; i++)
            render(1), status();
        w(0x04, 0x60), w(0x04, 0x00);
    }
    opl3(0);
    port(2, 0x04);                              /* (with NEW clear 104h is 04h) */
    port(3, 0x01);
    w(0x02, 0x00);
    for (i = 0; i < 2 * RATE / 100; i++)
        render(100), status();
    key(0, 4, 0x200, 0);
    w(0x04, 0x80);
    render(RATE / 2), status();
}

/* envelopes: release rates, the sustaining and the decaying kind, sustain levels, attacks at once and never, a key
 * off and on again in the same sample (nothing), keys again in the release */
static void s_release(void)
{
    u32 ch, i;
    opl3(1);
    for (ch = 0; ch < 18; ch++) {
        u32 rr = (ch * 7) % 16, sl = (ch * 5) % 16, ar = ch == 3 ? 15 : ch == 4 ? 0 : 8 + ch % 8;
        struct opdef m = { (u8)(0x01 | (ch & 1) << 5), 0x18, (u8)(ar << 4 | 0x4), (u8)(sl << 4 | rr), 0 };
        struct opdef c = { (u8)(0x01 | (ch & 2) << 4), 0x10, (u8)(ar << 4 | (ch % 16)), (u8)(sl << 4 | rr), 0 };
        voice(ch, m, c, (u8)(0x30 | (ch & 1)));
        key(ch, 3 + ch % 4, 0x180 + ch * 17, 1);
    }
    ms(400);
    for (ch = 0; ch < 18; ch++)
        w(half(ch) + 0xB0 + ch % 9, (u8)(chip.regs[half(ch) + 0xB0 + ch % 9] & ~0x20));
    w(0xB5, (u8)(chip.regs[0xB5] | 0x20));      /* channel 5 on again at once: no new attack */
    ms(250);
    for (i = 0; i < 4; i++) {                   /* sustain level 15 (31: the bottom), both kinds, fast decays */
        struct opdef m = { 0x01, 0x3F, 0xF0, 0x0F, 0 };
        struct opdef c = { (u8)(0x01 | (i & 1) << 5), 0x00, (u8)(0xF0 | (0x9 + i)), 0xF3, 0 };
        voice(9 + i, m, c, 0x31);
        key(9 + i, 4, 0x200 + i * 40, 1);
    }
    ms(300);
    for (i = 0; i < 4; i++)
        key(9 + i, 4, 0x200 + i * 40, 0);
    for (i = 0; i < 4; i++) {                   /* again in the release */
        key(2 * i, 5, 0x200, 1);
        ms(100);
        key(2 * i, 5, 0x200, 0);
        ms(50);
    }
    ms(2000);
}

/* registers at random, written and rendered in chunks at random, the status read now and then */
static u32 rnd_state;
static u32 rnd(void) { rnd_state = rnd_state * 1103515245u + 12345u; return rnd_state >> 16; }

static void s_random(u32 seed)
{
    static const u16 bases[] = { 0x20, 0x40, 0x60, 0x80, 0xE0 };
    rnd_state = seed;
    opl3(seed & 1);
    while (frames < 2 * RATE + RATE / 4) {
        u32 n = rnd() % 12, r;
        while (n--) {
            u32 kind = rnd() % 100, hi = (rnd() & 1) ? 0x100 : 0;
            if (kind < 45) {
                r = bases[rnd() % 5] + rnd() % 22;
                if ((r & 7) >= 6)
                    r -= 2;                     /* (an operator's: 0-5, 8-13, 16-21) */
            } else if (kind < 80) {
                r = (rnd() % 3 == 0 ? 0xC0 : rnd() % 2 ? 0xA0 : 0xB0) + rnd() % 9;
            } else if (kind < 88) {
                r = 0xBD, hi = 0;
            } else if (kind < 92) {
                r = 0x104, hi = 0;
            } else if (kind < 94) {
                r = 0x105, hi = 0;
            } else if (kind < 97) {
                r = 0x02 + rnd() % 3, hi = 0;   /* the timers */
            } else {
                r = 0x08, hi = 0;
            }
            w(r | hi, (u8)rnd());
        }
        if (rnd() % 4 == 0)
            status();
        if (rnd() % 16 == 0)
            port(rnd() % 4, (u8)rnd());         /* (a stray port write) */
        render(rnd() % 1500);
    }
}

int main(void)
{
    char n[24];
    u32 i;

    for (fast = 0; fast < 2; fast++) {          /* (exact, the reference; then fast mode, which the kernel uses) */
        begin("genmidi opl3"), s_genmidi(1), end(2 * RATE, 1);
        begin("genmidi opl2"), s_genmidi(0), end(2 * RATE, 1);
        begin("waveforms"), s_waveforms(1), end(2 * RATE, 1);
        begin("waveforms opl2"), s_waveforms(0), end(2 * RATE, 1);
        begin("four-op"), s_fourop(), end(2 * RATE, 1);
        begin("rhythm"), s_rhythm(), end(2 * RATE, 1);
        begin("opl2 mode"), s_opl2(), end(2 * RATE, 1);
        begin("key scaling"), s_keyscale(), end(2 * RATE, 1);
        begin("lfo"), s_lfo(), end(2 * RATE, 1);
        begin("feedback"), s_feedback(), end(2 * RATE, 1);
        begin("timers"), s_timers(), end(2 * RATE, 1);
        begin("release"), s_release(), end(2 * RATE, 1);
        for (i = 1; i <= 4; i++) {
            snprintf(n, sizeof n, "random %u", i);
            begin(n), s_random(0x50F7 * i), end(2 * RATE, 1);
        }
    }
    if (fails) {
        printf("softopl_test: %u failed\n", fails);
        return 1;
    }
    printf("softopl_test: ok\n");
    return 0;
}
