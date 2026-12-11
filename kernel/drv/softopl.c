/* The soft OPL3 (docs/v1/soft-fm-plan.md, SF1): a YMF262 in software, for a card with no FM chip, so that GLOS's
 * MIDI port FM (midi.c, fm.c) and DOS programs' AdLib music still play.
 *
 * This is a C port of the YMF262 path of Aaron Giles's ymfm (ymfm.h, ymfm_fm.h, ymfm_fm.ipp, ymfm_opl.h and
 * ymfm_opl.cpp at commit 7c14828; third_party/ymfm keeps them for the host's test), with its OPL2 compatibility
 * (the NEW bit clear), and nothing of the other chips. It is meant to make the same samples and status bytes as
 * ymfm's ymf262: tests/host/softopl_test.c renders register scripts through both, built from those files by g++,
 * and wants every sample the same. ymfm's names are kept (its functions as comments where they are folded in), and
 * its arithmetic as it is, types and all: an unsigned product where ymfm's is unsigned, a 16-bit store where its
 * is. Its OPL core has no floating point, and neither has this: the mixer's period, where it renders, must not
 * touch the FPU.
 *
 * What is GLOS's: one struct softopl a chip (no globals, no allocation); ymfm's generated waveform tables (8 x 1024
 * words a chip) worked out from its quarter sine as they are read; the timers, which ymfm leaves to its host
 * (ymfm_interface's ymfm_set_timer), counted in the chip's samples: a timer set for N clocks fires after N / 288
 * samples have been rendered (checked after each sample). The busy and IRQ lines ymfm signals to its host are not
 * wanted (the YMF262 has no busy flag; its IRQ is the status's bit 7).
 *
 * ymfm's licence:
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
#include <string.h>

#include "softopl.h"

#define CHANNELS     18
#define OPERATORS    36
#define ALL_CHANNELS ((1u << CHANNELS) - 1)
#define REG_MODE     0x04

#define EG_ATTACK    1
#define EG_DECAY     2
#define EG_SUSTAIN   3
#define EG_RELEASE   4
#define EG_MAX       0x3FFu
#define EG_QUIET     0x380u                     /* quieter than this: silent */
#define EG_ATTACK_FULL 62u                      /* an attack rate this fast is at once */

#define KEYON_NORMAL 0
#define KEYON_RHYTHM 1
#define KEYON_CSM    2
#define RHYTHM_CHANNEL 0xFFu
#define STEP_DYNAMIC 1u                         /* opdata_cache::PHASE_STEP_DYNAMIC */

#define STATUS_TIMERA 0x40
#define STATUS_TIMERB 0x20
#define STATUS_IRQ    0x80
#define IRQ_MASK      (STATUS_TIMERA | STATUS_TIMERB)   /* (fm_engine_base's m_irq_mask: the YMF262 never sets it) */

/* ---- ymfm's tables (ymfm_fm.ipp, ymfm_opl.cpp) */

/* abs_sin_attenuation: a quarter of a sine as 4.8 attenuation, from the die (OPN's) */
static const u16 sin_table[256] = {
    0x859,0x6c3,0x607,0x58b,0x52e,0x4e4,0x4a6,0x471,0x443,0x41a,0x3f5,0x3d3,0x3b5,0x398,0x37e,0x365,
    0x34e,0x339,0x324,0x311,0x2ff,0x2ed,0x2dc,0x2cd,0x2bd,0x2af,0x2a0,0x293,0x286,0x279,0x26d,0x261,
    0x256,0x24b,0x240,0x236,0x22c,0x222,0x218,0x20f,0x206,0x1fd,0x1f5,0x1ec,0x1e4,0x1dc,0x1d4,0x1cd,
    0x1c5,0x1be,0x1b7,0x1b0,0x1a9,0x1a2,0x19b,0x195,0x18f,0x188,0x182,0x17c,0x177,0x171,0x16b,0x166,
    0x160,0x15b,0x155,0x150,0x14b,0x146,0x141,0x13c,0x137,0x133,0x12e,0x129,0x125,0x121,0x11c,0x118,
    0x114,0x10f,0x10b,0x107,0x103,0x0ff,0x0fb,0x0f8,0x0f4,0x0f0,0x0ec,0x0e9,0x0e5,0x0e2,0x0de,0x0db,
    0x0d7,0x0d4,0x0d1,0x0cd,0x0ca,0x0c7,0x0c4,0x0c1,0x0be,0x0bb,0x0b8,0x0b5,0x0b2,0x0af,0x0ac,0x0a9,
    0x0a7,0x0a4,0x0a1,0x09f,0x09c,0x099,0x097,0x094,0x092,0x08f,0x08d,0x08a,0x088,0x086,0x083,0x081,
    0x07f,0x07d,0x07a,0x078,0x076,0x074,0x072,0x070,0x06e,0x06c,0x06a,0x068,0x066,0x064,0x062,0x060,
    0x05e,0x05c,0x05b,0x059,0x057,0x055,0x053,0x052,0x050,0x04e,0x04d,0x04b,0x04a,0x048,0x046,0x045,
    0x043,0x042,0x040,0x03f,0x03e,0x03c,0x03b,0x039,0x038,0x037,0x035,0x034,0x033,0x031,0x030,0x02f,
    0x02e,0x02d,0x02b,0x02a,0x029,0x028,0x027,0x026,0x025,0x024,0x023,0x022,0x021,0x020,0x01f,0x01e,
    0x01d,0x01c,0x01b,0x01a,0x019,0x018,0x017,0x017,0x016,0x015,0x014,0x014,0x013,0x012,0x011,0x011,
    0x010,0x00f,0x00f,0x00e,0x00d,0x00d,0x00c,0x00c,0x00b,0x00a,0x00a,0x009,0x009,0x008,0x008,0x007,
    0x007,0x007,0x006,0x006,0x005,0x005,0x005,0x004,0x004,0x004,0x003,0x003,0x003,0x002,0x002,0x002,
    0x002,0x001,0x001,0x001,0x001,0x001,0x001,0x001,0x000,0x000,0x000,0x000,0x000,0x000,0x000,0x000
};

/* attenuation_to_volume: 10-bit mantissas, the implied 400h in, shifted up 2, in reverse order */
#define X(a) (((a) | 0x400) << 2)
static const u16 power_table[256] = {
    X(0x3fa),X(0x3f5),X(0x3ef),X(0x3ea),X(0x3e4),X(0x3df),X(0x3da),X(0x3d4),
    X(0x3cf),X(0x3c9),X(0x3c4),X(0x3bf),X(0x3b9),X(0x3b4),X(0x3ae),X(0x3a9),
    X(0x3a4),X(0x39f),X(0x399),X(0x394),X(0x38f),X(0x38a),X(0x384),X(0x37f),
    X(0x37a),X(0x375),X(0x370),X(0x36a),X(0x365),X(0x360),X(0x35b),X(0x356),
    X(0x351),X(0x34c),X(0x347),X(0x342),X(0x33d),X(0x338),X(0x333),X(0x32e),
    X(0x329),X(0x324),X(0x31f),X(0x31a),X(0x315),X(0x310),X(0x30b),X(0x306),
    X(0x302),X(0x2fd),X(0x2f8),X(0x2f3),X(0x2ee),X(0x2e9),X(0x2e5),X(0x2e0),
    X(0x2db),X(0x2d6),X(0x2d2),X(0x2cd),X(0x2c8),X(0x2c4),X(0x2bf),X(0x2ba),
    X(0x2b5),X(0x2b1),X(0x2ac),X(0x2a8),X(0x2a3),X(0x29e),X(0x29a),X(0x295),
    X(0x291),X(0x28c),X(0x288),X(0x283),X(0x27f),X(0x27a),X(0x276),X(0x271),
    X(0x26d),X(0x268),X(0x264),X(0x25f),X(0x25b),X(0x257),X(0x252),X(0x24e),
    X(0x249),X(0x245),X(0x241),X(0x23c),X(0x238),X(0x234),X(0x230),X(0x22b),
    X(0x227),X(0x223),X(0x21e),X(0x21a),X(0x216),X(0x212),X(0x20e),X(0x209),
    X(0x205),X(0x201),X(0x1fd),X(0x1f9),X(0x1f5),X(0x1f0),X(0x1ec),X(0x1e8),
    X(0x1e4),X(0x1e0),X(0x1dc),X(0x1d8),X(0x1d4),X(0x1d0),X(0x1cc),X(0x1c8),
    X(0x1c4),X(0x1c0),X(0x1bc),X(0x1b8),X(0x1b4),X(0x1b0),X(0x1ac),X(0x1a8),
    X(0x1a4),X(0x1a0),X(0x19c),X(0x199),X(0x195),X(0x191),X(0x18d),X(0x189),
    X(0x185),X(0x181),X(0x17e),X(0x17a),X(0x176),X(0x172),X(0x16f),X(0x16b),
    X(0x167),X(0x163),X(0x160),X(0x15c),X(0x158),X(0x154),X(0x151),X(0x14d),
    X(0x149),X(0x146),X(0x142),X(0x13e),X(0x13b),X(0x137),X(0x134),X(0x130),
    X(0x12c),X(0x129),X(0x125),X(0x122),X(0x11e),X(0x11b),X(0x117),X(0x114),
    X(0x110),X(0x10c),X(0x109),X(0x106),X(0x102),X(0x0ff),X(0x0fb),X(0x0f8),
    X(0x0f4),X(0x0f1),X(0x0ed),X(0x0ea),X(0x0e7),X(0x0e3),X(0x0e0),X(0x0dc),
    X(0x0d9),X(0x0d6),X(0x0d2),X(0x0cf),X(0x0cc),X(0x0c8),X(0x0c5),X(0x0c2),
    X(0x0be),X(0x0bb),X(0x0b8),X(0x0b5),X(0x0b1),X(0x0ae),X(0x0ab),X(0x0a8),
    X(0x0a4),X(0x0a1),X(0x09e),X(0x09b),X(0x098),X(0x094),X(0x091),X(0x08e),
    X(0x08b),X(0x088),X(0x085),X(0x082),X(0x07e),X(0x07b),X(0x078),X(0x075),
    X(0x072),X(0x06f),X(0x06c),X(0x069),X(0x066),X(0x063),X(0x060),X(0x05d),
    X(0x05a),X(0x057),X(0x054),X(0x051),X(0x04e),X(0x04b),X(0x048),X(0x045),
    X(0x042),X(0x03f),X(0x03c),X(0x039),X(0x036),X(0x033),X(0x030),X(0x02d),
    X(0x02a),X(0x028),X(0x025),X(0x022),X(0x01f),X(0x01c),X(0x019),X(0x016),
    X(0x014),X(0x011),X(0x00e),X(0x00b),X(0x008),X(0x006),X(0x003),X(0x000)
};
#undef X

/* attenuation_increment: a rate's eight steps, four bits each */
static const u32 increment_table[64] = {
    0x00000000, 0x00000000, 0x10101010, 0x10101010,
    0x10101010, 0x10101010, 0x11101110, 0x11101110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x11111111, 0x21112111, 0x21212121, 0x22212221,
    0x22222222, 0x42224222, 0x42424242, 0x44424442,
    0x44444444, 0x84448444, 0x84848484, 0x88848884,
    0x88888888, 0x88888888, 0x88888888, 0x88888888
};

/* opl_key_scale_atten: the top 4 bits of the F-number at block 7, 0.75 dB steps */
static const u8 fnum_to_atten[16] = { 0,24,32,37,40,43,45,47,48,50,51,52,53,54,55,56 };

/* opl_clock_noise_and_lfo: the vibrato's eight parts, 1.3 */
static const signed char pm_scale[8] = { 8, 4, 0, -4, -8, -4, 0, 4 };

/* output_4op's s_algorithm_ops, the OPL3's four (8-11): bit 0 operator 2's input, 1-3 operator 3's, 4-6 operator
 * 4's (indexes into its opout), 7-9 operators 1, 2, 3 summed into the output */
#define ALGORITHM(op2in, op3in, op4in, op1out, op2out, op3out) \
    ((op2in) | ((op3in) << 1) | ((op4in) << 4) | ((op1out) << 7) | ((op2out) << 8) | ((op3out) << 9))
static const u16 algorithm_ops[4] = {
    ALGORITHM(1,2,3, 0,0,0),                    /*  8: O1 -> O2 -> O3 -> O4 -> out (O4) */
    ALGORITHM(0,2,3, 1,0,0),                    /*  9: (O1 + (O2 -> O3 -> O4)) -> out (O1+O4) */
    ALGORITHM(1,0,3, 0,1,0),                    /* 10: ((O1 -> O2) + (O3 -> O4)) -> out (O2+O4) */
    ALGORITHM(0,2,0, 1,0,1)                     /* 11: (O1 + (O2 -> O3) + O4) -> out (O1+O3+O4) */
};
#undef ALGORITHM

/* ---- helpers (ymfm.h) and the registers (opl_registers_base<3>) */

static u32 bitfield(u32 value, u32 start, u32 length) { return (value >> start) & ((1u << length) - 1); }

static s32 clamp(s32 value, s32 minval, s32 maxval)
{
    if (value < minval)
        return minval;
    if (value > maxval)
        return maxval;
    return value;
}

static u32 newflag(const struct softopl *s) { return s->regs[0x105] & 1; }

static u32 output_any(const struct softopl *s, u32 choffs)     /* ch_output_any */
{
    return newflag(s) ? bitfield(s->regs[0xC0 + choffs], 4, 4) : 1;
}

/* add_to_output: A (ch_output_0) left, B (ch_output_1) right; with NEW clear both */
static void add_to_output(const struct softopl *s, u32 choffs, s32 *out, s32 value)
{
    u32 c0 = s->regs[0xC0 + choffs], n = newflag(s);
    if (!n || (c0 & 0x10))
        out[0] += value;
    if (!n || (c0 & 0x20))
        out[1] += value;
}

static u32 ch_algorithm(const struct softopl *s, u32 choffs)
{
    return bitfield(s->regs[0xC0 + choffs], 0, 1) | 8 | (bitfield(s->regs[0xC3 + choffs], 0, 1) << 1);
}

/* The waveforms opl_registers_base's constructor makes (m_waveform), entry by entry: the sign in bit 15, 4.8
 * attenuation below it. */
static u32 wave0(u32 index)
{
    u32 i = (index & 0x100) ? ~index : index;   /* (abs_sin_attenuation: the second quarter a mirror) */
    return sin_table[i & 0xFF] | (bitfield(index, 9, 1) << 15);
}

static u32 waveform(u32 wf, u32 index)
{
    const u32 zeroval = 0x859;                  /* wf0[0] */
    switch (wf) {
    case 0: return wave0(index);
    case 1: return bitfield(index, 9, 1) ? zeroval : wave0(index);
    case 2: return wave0(index) & 0x7FFF;
    case 3: return bitfield(index, 8, 1) ? zeroval : (wave0(index) & 0x7FFF);
    case 4: return bitfield(index, 9, 1) ? zeroval : wave0(index * 2);
    case 5: return bitfield(index, 9, 1) ? zeroval : wave0((index * 2) & 0x1FF);
    case 6: return bitfield(index, 9, 1) << 15;
    default: return (u16)((bitfield(index, 9, 1) ? (index ^ 0x13FF) : index) << 3);
    }
}

/* ---- the timers: ymfm_interface's, which ymfm leaves to its host (ymfm_set_timer), in samples */

static void set_timer(struct softopl *s, u32 tnum, s32 duration_in_clocks)
{
    if (duration_in_clocks < 0) {
        s->timer_armed[tnum] = 0;
        return;
    }
    s->timer_armed[tnum] = 1;
    s->timer_left[tnum] = (u32)duration_in_clocks / SOFTOPL_DIV;
}

/* ---- the operator (fm_operator) */

static u32 compute_phase_step(u32 block_freq, u32 multiple, s32 lfo_raw_pm)    /* opl_compute_phase_step */
{
    u32 fnum = bitfield(block_freq, 0, 10) << 2, block, phase_step;
    fnum += ((u32)lfo_raw_pm * bitfield(block_freq, 7, 3)) >> 1;
    fnum &= 0xFFF;
    block = bitfield(block_freq, 10, 3);
    phase_step = (fnum << block) >> 2;
    return (phase_step * multiple) >> 1;
}

static u32 key_scale_atten(u32 block, u32 fnum_4msb)   /* opl_key_scale_atten */
{
    s32 result = (s32)fnum_to_atten[fnum_4msb] - (s32)(8 * (block ^ 7));
    return result < 0 ? 0 : (u32)result;
}

static u8 effective_rate(u32 rawrate, u32 ksr)
{
    return (u8)(rawrate == 0 ? 0 : (rawrate + ksr < 63 ? rawrate + ksr : 63));
}

/* cache_operator_data */
static void cache_operator_data(const struct softopl *s, struct softopl_op *o)
{
    u32 choffs = o->choffs, opoffs = o->opoffs, r20 = s->regs[0x20 + opoffs], r40 = s->regs[0x40 + opoffs];
    u32 r60 = s->regs[0x60 + opoffs], r80 = s->regs[0x80 + opoffs];
    u32 block_freq, keycode, multiple, ksl, ksrval;

    o->wave = (u8)(bitfield(s->regs[0xE0 + opoffs], 0, newflag(s) ? 3 : 2) % 8);
    block_freq = o->block_freq = (bitfield(s->regs[0xB0 + choffs], 0, 5) << 8) | s->regs[0xA0 + choffs];
    keycode = bitfield(block_freq, 10, 3) << 1;
    keycode |= bitfield(block_freq, 9 - bitfield(s->regs[0x08], 6, 1), 1);       /* (note select, reversed) */
    multiple = bitfield(r20, 0, 4);
    o->multiple = ((multiple & 0xE) | bitfield(0xC2AA, multiple, 1)) * 2;   /* 0.5 1 2 ... 10 10 12 12 15 15 */
    if (o->multiple == 0)
        o->multiple = 1;
    if (bitfield(r20, 6, 1) == 0)
        o->phase_step = compute_phase_step(block_freq, o->multiple, 0);
    else
        o->phase_step = STEP_DYNAMIC;
    o->total_level = bitfield(r40, 0, 6) << 3;
    ksl = bitfield(r40, 7, 1) | (bitfield(r40, 6, 1) << 1);
    if (ksl != 0)
        o->total_level += key_scale_atten(bitfield(block_freq, 10, 3), bitfield(block_freq, 6, 4)) << ksl;
    o->eg_sustain = bitfield(r80, 4, 4);
    o->eg_sustain |= (o->eg_sustain + 1) & 0x10;    /* (15 is 31) */
    o->eg_sustain <<= 5;
    ksrval = keycode >> (2 * (bitfield(r20, 4, 1) ^ 1));
    o->eg_rate[EG_ATTACK] = effective_rate(bitfield(r60, 4, 4) * 4, ksrval);
    o->eg_rate[EG_DECAY] = effective_rate(bitfield(r60, 0, 4) * 4, ksrval);
    o->eg_rate[EG_SUSTAIN] = bitfield(r20, 5, 1) ? 0 : effective_rate(bitfield(r80, 0, 4) * 4, ksrval);
    o->eg_rate[EG_RELEASE] = effective_rate(bitfield(r80, 0, 4) * 4, ksrval);
}

static void start_attack(struct softopl_op *o)
{
    if (o->env_state == EG_ATTACK)
        return;
    o->env_state = EG_ATTACK;
    o->phase = 0;
    if (o->eg_rate[EG_ATTACK] >= EG_ATTACK_FULL)
        o->env_att = 0;
}

static void start_release(struct softopl_op *o)
{
    if (o->env_state >= EG_RELEASE)
        return;
    o->env_state = EG_RELEASE;
}

static void clock_keystate(struct softopl_op *o, u32 keystate)
{
    if ((keystate ^ o->key_state) != 0) {
        o->key_state = (u8)keystate;
        if (keystate != 0)
            start_attack(o);
        else
            start_release(o);
    }
}

/* prepare: the registers read again, the key as it is now; nonzero while it may sound */
static int prepare_op(const struct softopl *s, struct softopl_op *o)
{
    cache_operator_data(s, o);
    clock_keystate(o, o->keyon_live != 0);
    o->keyon_live &= (u8)~(1 << KEYON_CSM);
    return o->env_state != EG_RELEASE || o->env_att < EG_QUIET;
}

static void clock_envelope(struct softopl_op *o, u32 env_counter)
{
    u32 rate, rate_shift, relevant_bits, increment;
    if (o->env_state == EG_ATTACK && o->env_att == 0)
        o->env_state = EG_DECAY;
    if (o->env_state == EG_DECAY && o->env_att >= o->eg_sustain)
        o->env_state = EG_SUSTAIN;
    rate = o->eg_rate[o->env_state];
    rate_shift = rate >> 2;
    env_counter <<= rate_shift;
    if (bitfield(env_counter, 0, 11) != 0)
        return;
    relevant_bits = bitfield(env_counter, rate_shift <= 11 ? 11 : rate_shift, 3);
    increment = bitfield(increment_table[rate], 4 * relevant_bits, 4);
    if (o->env_state == EG_ATTACK) {
        if (rate < EG_ATTACK_FULL)
            o->env_att = (u16)(o->env_att + ((~(u32)o->env_att * increment) >> 4));
    } else {
        o->env_att = (u16)(o->env_att + increment);
        if (o->env_att >= 0x400)
            o->env_att = 0x3FF;
    }
}

static void clock_op(const struct softopl *s, struct softopl_op *o, u32 env_counter, s32 lfo_raw_pm)
{
    u32 phase_step;
    if (bitfield(env_counter, 0, 2) == 0)
        clock_envelope(o, env_counter >> 2);
    phase_step = o->phase_step;                 /* (clock_phase) */
    if (phase_step == STEP_DYNAMIC)
        phase_step = compute_phase_step(o->block_freq, o->multiple,
                                        bitfield(s->regs[0x20 + o->opoffs], 6, 1) ? lfo_raw_pm : 0);
    o->phase += phase_step;
}

static u32 phase(const struct softopl_op *o) { return o->phase >> 10; }

static u32 envelope_attenuation(const struct softopl *s, const struct softopl_op *o, u32 am_offset)
{
    u32 result = o->env_att;
    if (bitfield(s->regs[0x20 + o->opoffs], 7, 1))
        result += am_offset;
    result += o->total_level;
    return result < EG_MAX ? result : EG_MAX;
}

/* compute_volume: 14 bits, signed */
static s32 compute_volume(const struct softopl *s, const struct softopl_op *o, u32 ph, u32 am_offset)
{
    u32 sin_attenuation, env_attenuation, input;
    s32 result;
    if (o->env_att > EG_QUIET)
        return 0;
    sin_attenuation = waveform(o->wave, ph & 0x3FF);
    env_attenuation = envelope_attenuation(s, o, am_offset) << 2;
    input = (sin_attenuation & 0x7FFF) + env_attenuation;
    result = (s32)(power_table[input & 0xFF] >> (input >> 8));      /* (attenuation_to_volume) */
    return bitfield(sin_attenuation, 15, 1) ? -result : result;
}

static void keyonoff(struct softopl_op *o, u32 on, u32 type)
{
    o->keyon_live = (u8)((o->keyon_live & ~(1u << type)) | (bitfield(on, 0, 1) << type));
}

/* ---- the channel (fm_channel) */

static void chan_keyonoff(struct softopl *s, struct softopl_chan *c, u32 states, u32 type)
{
    u32 opnum;
    for (opnum = 0; opnum < 4; opnum++)
        if (c->op[opnum] != 0xFF)
            keyonoff(&s->op[c->op[opnum]], bitfield(states, opnum, 1), type);
}

static int chan_prepare(struct softopl *s, struct softopl_chan *c)
{
    u32 opnum, active_mask = 0;
    for (opnum = 0; opnum < 4; opnum++)
        if (c->op[opnum] != 0xFF && prepare_op(s, &s->op[c->op[opnum]]))
            active_mask |= 1u << opnum;
    return active_mask != 0;
}

static void chan_clock(struct softopl *s, struct softopl_chan *c, u32 env_counter, s32 lfo_raw_pm)
{
    u32 opnum;
    c->feedback[0] = c->feedback[1];
    c->feedback[1] = c->feedback_in;
    for (opnum = 0; opnum < 4; opnum++)
        if (c->op[opnum] != 0xFF)
            clock_op(s, &s->op[c->op[opnum]], env_counter, lfo_raw_pm);
}

/* operator 1 with its feedback; its value is the next sample's feedback */
static s32 op1_value(const struct softopl *s, struct softopl_chan *c, u32 am_offset)
{
    const struct softopl_op *o = &s->op[c->op[0]];
    s32 opmod = 0;
    u32 feedback = bitfield(s->regs[0xC0 + c->choffs], 1, 3);
    if (feedback != 0)
        opmod = (c->feedback[0] + c->feedback[1]) >> (10 - feedback);
    return c->feedback_in = (s16)compute_volume(s, o, phase(o) + (u32)opmod, am_offset);
}

static void output_2op(const struct softopl *s, struct softopl_chan *c, s32 *out)
{
    const struct softopl_op *o2 = &s->op[c->op[1]];
    u32 am_offset = s->lfo_am;
    s32 op1value = op1_value(s, c, am_offset), result;
    if (output_any(s, c->choffs) == 0)
        return;
    if (bitfield(ch_algorithm(s, c->choffs), 0, 1) == 0) {     /* 0: O1 -> O2 -> out */
        result = compute_volume(s, o2, phase(o2) + (u32)(op1value >> 1), am_offset);
    } else {                                    /* 1: (O1 + O2) -> out */
        result = op1value;
        result += compute_volume(s, o2, phase(o2), am_offset);
        result = clamp(result, -32768, 32767);
    }
    add_to_output(s, c->choffs, out, result);
}

static void output_4op(const struct softopl *s, struct softopl_chan *c, s32 *out)
{
    const struct softopl_op *o2 = &s->op[c->op[1]], *o3 = &s->op[c->op[2]], *o4 = &s->op[c->op[3]];
    u32 am_offset = s->lfo_am, ops;
    s32 op1value = op1_value(s, c, am_offset), opmod, result;
    s16 opout[8];
    if (output_any(s, c->choffs) == 0)
        return;
    ops = algorithm_ops[ch_algorithm(s, c->choffs) - 8];
    opout[0] = 0;
    opout[1] = (s16)op1value;
    opmod = opout[bitfield(ops, 0, 1)] >> 1;
    opout[2] = (s16)compute_volume(s, o2, phase(o2) + (u32)opmod, am_offset);
    opout[5] = (s16)(opout[1] + opout[2]);
    opmod = opout[bitfield(ops, 1, 3)] >> 1;
    opout[3] = (s16)compute_volume(s, o3, phase(o3) + (u32)opmod, am_offset);
    opout[6] = (s16)(opout[1] + opout[3]);
    opout[7] = (s16)(opout[2] + opout[3]);
    opmod = opout[bitfield(ops, 4, 3)] >> 1;
    result = compute_volume(s, o4, phase(o4) + (u32)opmod, am_offset);
    if (bitfield(ops, 7, 1) != 0)
        result = clamp(result + opout[1], -32768, 32767);
    if (bitfield(ops, 8, 1) != 0)
        result = clamp(result + opout[2], -32768, 32767);
    if (bitfield(ops, 9, 1) != 0)
        result = clamp(result + opout[3], -32768, 32767);
    add_to_output(s, c->choffs, out, result);
}

/* output_rhythm_ch6: the bass drum, channel 6 as two operators, but algorithm 1 drops operator 1 */
static void output_rhythm_ch6(const struct softopl *s, struct softopl_chan *c, s32 *out)
{
    const struct softopl_op *o2 = &s->op[c->op[1]];
    u32 am_offset = s->lfo_am;
    s32 opout1 = op1_value(s, c, am_offset), opmod, result;
    opmod = bitfield(ch_algorithm(s, c->choffs), 0, 1) ? 0 : (opout1 >> 1);
    result = compute_volume(s, o2, phase(o2) + (u32)opmod, am_offset);
    add_to_output(s, c->choffs, out, result * 2);
}

/* output_rhythm_ch7: the hi-hat (operator 13's envelope) and the snare (operator 16's), phases from the noise */
static void output_rhythm_ch7(const struct softopl *s, struct softopl_chan *c, u32 phase_select, s32 *out)
{
    const struct softopl_op *o1 = &s->op[c->op[0]], *o2 = &s->op[c->op[1]];
    u32 am_offset = s->lfo_am, noise_state = bitfield(s->noise_lfsr >> 23, 0, 1), ph, op13phase;
    s32 result;
    ph = (phase_select << 9) | (0xD0 >> (2 * (noise_state ^ phase_select)));
    result = compute_volume(s, o1, ph, am_offset);
    op13phase = phase(o1);
    ph = (0x100u << bitfield(op13phase, 8, 1)) ^ (noise_state << 8);
    result += compute_volume(s, o2, ph, am_offset);
    result = clamp(result, -32768, 32767);
    add_to_output(s, c->choffs, out, result * 2);
}

/* output_rhythm_ch8: the tom-tom (one operator) and the top cymbal (operator 17's envelope) */
static void output_rhythm_ch8(const struct softopl *s, struct softopl_chan *c, u32 phase_select, s32 *out)
{
    const struct softopl_op *o1 = &s->op[c->op[0]], *o2 = &s->op[c->op[1]];
    u32 am_offset = s->lfo_am;
    s32 result = compute_volume(s, o1, phase(o1), am_offset);
    result += compute_volume(s, o2, 0x100 | (phase_select << 9), am_offset);
    result = clamp(result, -32768, 32767);
    add_to_output(s, c->choffs, out, result * 2);
}

/* ---- the engine (fm_engine_base) */

/* assign_operators, from operator_map: channels 0-2 (9-11) take 3-5's (12-14's) operators in four-operator mode */
static void assign_operators(struct softopl *s)
{
    u32 fourop = bitfield(s->regs[0x104], 0, 6), chnum, index;
    for (chnum = 0; chnum < CHANNELS; chnum++) {
        struct softopl_chan *c = &s->ch[chnum];
        u32 k = chnum % 9, half = chnum / 9, base = 18 * half, four = (fourop >> (3 * half)) & 7;
        u32 list[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
        if (k < 3) {
            list[0] = base + k, list[1] = base + k + 3;
            if (bitfield(four, k, 1))
                list[2] = base + k + 6, list[3] = base + k + 9;
        } else if (k < 6) {
            if (!bitfield(four, k - 3, 1))
                list[0] = base + k + 3, list[1] = base + k + 6;
        } else {
            list[0] = base + k + 6, list[1] = base + k + 9;
        }
        for (index = 0; index < 4; index++) {
            c->op[index] = (u8)list[index];
            if (list[index] != 0xFF)
                s->op[list[index]].choffs = c->choffs;
        }
    }
}

static void check_interrupts(struct softopl *s)        /* engine_check_interrupts */
{
    if ((s->status & IRQ_MASK & ~(s->regs[REG_MODE] & 0x78)) != 0)
        s->status |= STATUS_IRQ;
    else
        s->status &= (u8)~STATUS_IRQ;
}

static void set_reset_status(struct softopl *s, u8 set, u8 reset)
{
    s->status = (u8)((s->status | set) & ~reset);
    check_interrupts(s);
}

static void update_timer(struct softopl *s, u32 tnum, u32 enable, s32 delta_clocks)
{
    if (enable && !s->timer_running[tnum]) {
        u32 period = tnum == 0 ? 1024 - s->regs[0x02] * 4u : 16 * (256 - (u32)s->regs[0x03]);
        period += (u32)delta_clocks;
        set_timer(s, tnum, (s32)(period * OPERATORS * 8));
        s->timer_running[tnum] = 1;
    } else if (!enable) {
        set_timer(s, tnum, -1);
        s->timer_running[tnum] = 0;
    }
}

static void timer_expired(struct softopl *s, u32 tnum)        /* engine_timer_expired */
{
    set_reset_status(s, tnum == 0 ? STATUS_TIMERA : STATUS_TIMERB, 0);
    s->timer_running[tnum] = 0;
    update_timer(s, tnum, 1, 0);
}

/* opl_registers_base::write: nonzero with *channel and *opmask for a key's register */
static int regs_write(struct softopl *s, u32 index, u8 data, u32 *channel, u32 *opmask)
{
    if (index == REG_MODE && bitfield(data, 7, 1) != 0)
        s->regs[index] |= 0x80;                 /* (the interrupt's reset: the rest kept) */
    else
        s->regs[index] = data;
    if (index == 0xBD) {
        *channel = RHYTHM_CHANNEL;
        *opmask = bitfield(data, 5, 1) ? bitfield(data, 0, 5) : 0;
        return 1;
    }
    if ((index & 0xF0) == 0xB0) {
        *channel = index & 0x0F;
        if (*channel < 9) {
            *channel += 9 * bitfield(index, 8, 1);
            *opmask = bitfield(data, 5, 1) ? 15 : 0;
            return 1;
        }
    }
    return 0;
}

static void engine_mode_write(struct softopl *s, u8 data)
{
    u32 dummy1, dummy2;
    s->modified = ALL_CHANNELS;
    regs_write(s, REG_MODE, data, &dummy1, &dummy2);
    if (bitfield(s->regs[REG_MODE], 7, 1)) {    /* (irq_reset) */
        set_reset_status(s, 0, 0x78);
    } else {
        u8 reset_mask = 0;
        if (bitfield(s->regs[REG_MODE], 5, 1))
            reset_mask |= STATUS_TIMERB;
        if (bitfield(s->regs[REG_MODE], 6, 1))
            reset_mask |= STATUS_TIMERA;
        set_reset_status(s, 0, reset_mask);
        /* (timer 2's first step is short: its x16 runs free) */
        update_timer(s, 1, bitfield(s->regs[REG_MODE], 1, 1), -(s32)(s->total_clocks & 15));
        update_timer(s, 0, bitfield(s->regs[REG_MODE], 0, 1), 0);
    }
}

static void engine_write(struct softopl *s, u32 regnum, u8 data)
{
    u32 keyon_channel, keyon_opmask;
    if (regnum == REG_MODE) {
        engine_mode_write(s, data);
        return;
    }
    s->modified = ALL_CHANNELS;
    if (regs_write(s, regnum, data, &keyon_channel, &keyon_opmask)) {
        if (keyon_channel < CHANNELS) {
            chan_keyonoff(s, &s->ch[keyon_channel], keyon_opmask, KEYON_NORMAL);
        } else if (keyon_channel == RHYTHM_CHANNEL) {
            chan_keyonoff(s, &s->ch[6], bitfield(keyon_opmask, 4, 1) ? 3 : 0, KEYON_RHYTHM);
            chan_keyonoff(s, &s->ch[7], bitfield(keyon_opmask, 0, 1) | (bitfield(keyon_opmask, 3, 1) << 1), KEYON_RHYTHM);
            chan_keyonoff(s, &s->ch[8], bitfield(keyon_opmask, 2, 1) | (bitfield(keyon_opmask, 1, 1) << 1), KEYON_RHYTHM);
        }
    }
}

/* opl_clock_noise_and_lfo: the rhythm's noise, the tremolo (210 x 64 steps), the vibrato (8192) */
static s32 clock_noise_and_lfo(struct softopl *s)
{
    u32 am_counter, pm_counter, am_depth = bitfield(s->regs[0xBD], 7, 1), pm_depth = bitfield(s->regs[0xBD], 6, 1);
    u32 shift;
    s->noise_lfsr <<= 1;
    s->noise_lfsr |= bitfield(s->noise_lfsr, 23, 1) ^ bitfield(s->noise_lfsr, 9, 1) ^ bitfield(s->noise_lfsr, 8, 1)
                     ^ bitfield(s->noise_lfsr, 1, 1);
    am_counter = s->lfo_am_counter++;
    if (am_counter >= 210 * 64 - 1)
        s->lfo_am_counter = 0;
    shift = 9 - 2 * am_depth;                   /* (depth 0 halved, 1 doubled) */
    s->lfo_am = (u8)(((am_counter < 105 * 64) ? am_counter : (210 * 64 + 63 - am_counter)) >> shift);
    pm_counter = s->lfo_pm_counter++;
    return pm_scale[bitfield(pm_counter, 10, 3)] >> (pm_depth ^ 1);
}

/* (SF2b) Fast mode. A channel the last look found idle (every operator released and quieter than EG_QUIET: not in
   s->active) is not clocked as ymfm clocks it, and nobody can tell:
   - Its operators' phases stand still. An operator at EG_QUIET or quieter makes exactly 0 whatever its phase
     (compute_volume: the attenuation shifts power_table's 13 bits away), an idle channel is not output at all,
     and the only way back to sound is a key on (a write, so a look first), whose attack starts the phase at 0.
     But the rhythm's hi-hat, snare and cymbal read operators 13 and 17's phases (channels 7 and 8's) directly, as
     they are, and rhythm mode may come on at any write: channels 7 and 8 are always clocked (the first fast mode
     let them stand while idle, and two of softopl_test's random scripts heard it after BDh's rhythm bit).
   - Its envelopes still run (every fourth sample, as clock_op runs them) until every operator is at the floor
     (EG_MAX, released): there clocking changes nothing (the release adds and clamps to EG_MAX), so a channel at
     the floor (s->floor) is not clocked at all. An attack later starts from where ymfm's would.
   - Its feedback history moves on as chan_clock moves it (to feedback_in, which nothing changes while the channel
     is not output).
   The look (prepare, after a write and every 4097 samples) decides both masks; a channel it found active is clocked
   in full until the next one, as ymfm clocks it. What differs from ymfm is only state: the idle operators' phases. */
static void chan_clock_idle(struct softopl *s, struct softopl_chan *c, u32 env_counter)
{
    u32 opnum;
    c->feedback[0] = c->feedback[1];
    c->feedback[1] = c->feedback_in;
    if (bitfield(env_counter, 0, 2) == 0)
        for (opnum = 0; opnum < 4; opnum++)
            if (c->op[opnum] != 0xFF)
                clock_envelope(&s->op[c->op[opnum]], env_counter >> 2);
}

static u32 floor_mask(const struct softopl *s)  /* idle channels with every operator at the floor */
{
    u32 chnum, opnum, mask = 0;
    for (chnum = 0; chnum < CHANNELS; chnum++) {
        const struct softopl_chan *c = &s->ch[chnum];
        if (bitfield(s->active, chnum, 1))
            continue;
        for (opnum = 0; opnum < 4; opnum++) {
            const struct softopl_op *o = c->op[opnum] != 0xFF ? &s->op[c->op[opnum]] : 0;
            if (o && (o->env_state != EG_RELEASE || o->env_att != EG_MAX))
                break;
        }
        if (opnum == 4)
            mask |= 1u << chnum;
    }
    return mask;
}

void softopl_fast(struct softopl *s, int on)
{
    s->fast = (u8)(on != 0);
    s->floor = 0;
    s->modified = ALL_CHANNELS;                 /* (the masks from the next sample's look) */
}

static void engine_clock(struct softopl *s)
{
    u32 chnum, idle;
    s32 lfo_raw_pm;
    s->total_clocks++;
    if (s->modified != 0 || s->prepare_count++ >= 4096) {     /* (and every 4097 samples: notes ending) */
        assign_operators(s);
        s->active = 0;
        for (chnum = 0; chnum < CHANNELS; chnum++)
            if (chan_prepare(s, &s->ch[chnum]))
                s->active |= 1u << chnum;
        s->modified = s->prepare_count = 0;
        if (s->fast)
            s->floor = floor_mask(s);
    }
    s->env_counter += 4;
    lfo_raw_pm = clock_noise_and_lfo(s);
    idle = s->fast ? ALL_CHANNELS & ~s->active & ~0x180u : 0;
    for (chnum = 0; chnum < CHANNELS; chnum++) {
        struct softopl_chan *c = &s->ch[chnum];
        if (!bitfield(idle, chnum, 1))
            chan_clock(s, c, s->env_counter, lfo_raw_pm);
        else if (bitfield(s->floor, chnum, 1))
            c->feedback[0] = c->feedback[1] = c->feedback_in;
        else
            chan_clock_idle(s, c, s->env_counter);
    }
}

static void engine_output(struct softopl *s, s32 *out)
{
    u32 chanmask = ALL_CHANNELS & s->active, chnum, phase_select = 0, rhythm = bitfield(s->regs[0xBD], 5, 1);
    if (rhythm) {
        u32 op13phase = phase(&s->op[13]), op17phase = phase(&s->op[17]);
        phase_select = (bitfield(op13phase, 2, 1) ^ bitfield(op13phase, 7, 1)) | bitfield(op13phase, 3, 1)
                       | (bitfield(op17phase, 5, 1) ^ bitfield(op17phase, 3, 1));
    }
    for (chnum = 0; chnum < CHANNELS; chnum++) {
        struct softopl_chan *c = &s->ch[chnum];
        if (!bitfield(chanmask, chnum, 1) || c->op[0] == 0xFF)     /* (an active channel has its operators) */
            continue;
        if (rhythm && chnum == 6)
            output_rhythm_ch6(s, c, out);
        else if (rhythm && chnum == 7)
            output_rhythm_ch7(s, c, phase_select, out);
        else if (rhythm && chnum == 8)
            output_rhythm_ch8(s, c, phase_select, out);
        else if (c->op[2] != 0xFF)              /* (is4op) */
            output_4op(s, c, out);
        else
            output_2op(s, c, out);
    }
}

/* ---- the chip (ymf262) */

void softopl_reset(struct softopl *s)
{
    u32 i;
    /* (the constructors) */
    memset(s, 0, sizeof *s);
    s->noise_lfsr = 1;
    s->active = s->modified = ALL_CHANNELS;
    for (i = 0; i < CHANNELS; i++)
        s->ch[i].choffs = (u16)((i % 9) + 0x100 * (i / 9));
    for (i = 0; i < OPERATORS; i++) {
        s->op[i].opoffs = (u16)((i % 18) + 2 * ((i % 18) / 6) + 0x100 * (i / 18));
        s->op[i].env_att = EG_MAX;
        s->op[i].env_state = EG_RELEASE;
    }
    assign_operators(s);
    /* (fm_engine_base::reset: the status, the registers, the mode register's write; the channels and operators as
       their constructors left them) */
    set_reset_status(s, 0, 0xFF);
    engine_write(s, REG_MODE, 0);
}

void softopl_write(struct softopl *s, u32 port, u8 data)
{
    switch (port & 3) {
    case 0:
        s->address = data;
        break;
    case 2:
        s->address = (u16)(data | 0x100);
        if (newflag(s) == 0 && s->address != 0x105)     /* (an OPL2: one set of registers, and 105h) */
            s->address &= 0xFF;
        break;
    default:
        engine_write(s, s->address, data);
        break;
    }
}

/* (SF2) Silent until the next write: no channel sounds (every operator released and quieter than EG_QUIET, as the
   last look at them found, which engine_clock takes after a write and every 4097 samples) and nothing written since.
   engine_output adds no channel then, and nothing but a write keys one on (the timers set flags, never a key): the
   samples are zero until a write. */
int softopl_quiet(const struct softopl *s) { return s->active == 0 && s->modified == 0; }

u8 softopl_status(struct softopl *s)
{
    return (u8)(s->status & ~(s->regs[REG_MODE] & 0x78));
}

void softopl_render(struct softopl *s, s16 *stereo, u32 frames)
{
    u32 t;
    while (frames--) {
        s32 out[2] = { 0, 0 };
        engine_clock(s);
        engine_output(s, out);
        stereo[0] = (s16)clamp(out[0], -32768, 32767);
        stereo[1] = (s16)clamp(out[1], -32768, 32767);
        stereo += 2;
        for (t = 0; t < 2; t++)                 /* (the host's timers: a sample's worth of clocks gone) */
            if (s->timer_armed[t] && --s->timer_left[t] == 0) {
                s->timer_armed[t] = 0;
                timer_expired(s, t);
            }
    }
}
