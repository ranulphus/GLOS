/* Hardware monitors and the CPUs' own thermal readouts, decoded (hwmchip.h). The registers, from the makers' data
 * sheets:
 *   Winbond W83781D/W83782D/W83783S/W83627HF (and Asus's AS99127F, a W83781D made for Asus): the bank register
 *     4Eh (bits 2:0 the bank, bit 7 HBACS: which byte of the vendor ID 4Fh gives, 1 the high one), the vendor ID
 *     5CA3h (Asus's 12C3h), the chip ID 58h (W83781D 10h or 11h, W83782D 30h, W83783S 40h, W83627HF 21h,
 *     AS99127F 31h), the SMBus address register 48h, the sub-addresses 4Ah (bits 2:0 temp2's, bit 3 off; bits
 *     6:4 temp3's, bit 7 off: at 48h plus those), temp1 27h; temp2 and temp3 in banks 1 and 2 at 50h (whole
 *     degrees) and 51h (bit 7: half a degree), which over the SMBus are those LM75-like sub-addresses' instead.
 *   The Winbond Super-I/Os (W83627HF 52h, W83627THF 82h, W83637HF 70h, W83687THF 85h, W83697HF 60h, W83627EHF
 *     88h, W83627DHG A0h, W83627DHG-P B0h, W83667HG A5h/B3h at register 20h): the monitor is logical device 0Bh;
 *     its registers as the W83781D's through its ports base+5 (index) and base+6 (data).
 *   ITE IT8705F-IT8728F (register 20h 87h, 21h the model): the environment controller is logical device 04h; its
 *     vendor ID 58h is 90h; TMPIN1-3 at 29h-2Bh, whole degrees; 51h the inputs' sensor types (bits 2:0 a diode
 *     at TMPIN1-3, bits 5:3 a thermistor; neither: the input is off and reads whatever its pin floats to). From
 *     the IT8718F on, PECI can feed an input with both bits clear, so 51h is heeded on the three before it only.
 *   National LM78/LM79: the address register 48h, configuration 40h (bit 7 INITIALIZATION: 0), chip ID 49h (LM78
 *     00h or 20h, LM78-J 40h, LM79 C0h or C1h), the temperature 27h.
 *   Genesys GL518SM: chip ID 00h 80h, revision 01h 00h or 80h; the temperature 04h, 119 counts at 0 C.
 *   The company ID at 3Eh and stepping at 3Fh: LM85 (National 01h, stepping 6xh), ADM1027/ADT7463 and kin
 *     (Analog Devices 41h, 6xh), EMC6D100-102 (SMSC 5Ch, 6xh): remote 1 25h, local 26h, remote 2 27h, 80h a diode
 *     missing; LM87 (02h; stepping from 1): internal 27h, external 1 26h; ADM9240 (23h) and DS1780 (DAh): 27h.
 *   LM90 class at 4Ch/4Dh: manufacturer FEh (National 01h, Analog Devices 41h), die revision FFh (LM90 2xh, LM86
 *     11h, LM89/LM99 3xh, ADM1032 4xh, ADT7461 51h/57h), configuration 03h (LM90: bits 5, 3, 1 not defined, 0),
 *     conversion rate 04h (at most 09h; ADM1032 0Ah); local 00h, remote 01h and 10h (bits 7:5, eighths); the
 *     ADT7461 in its extended range (configuration bit 2) 64 above.
 *   LM75: the temperature's first byte, whole degrees in two's complement.
 * The CPUs':
 *   Intel's IA32_THERM_STATUS (MSR 19Ch): bit 0 the thermal monitor active now, bit 1 its log, bits 22:16 the
 *     digital readout (degrees below TjMax) where CPUID 06h EAX bit 0 says there is one (a Core and later; not a
 *     Pentium M or a Pentium 4), bit 31 the reading valid; IA32_TEMPERATURE_TARGET (MSR 1A2h, from the Core i's
 *     on) bits 23:16 TjMax. The MSRs at all where CPUID 1's EDX bit 22 (ACPI) is set.
 *   AMD's family 0Fh (BKDG 32559, NPT: revisions F and G; revision guide 33610 for which models): F3xE4 Thermtrip
 *     Status: ThermSenseCoreSel bit 2 (1 CPU0, 0 CPU1), ThermSenseSel bit 6 (sensor 0 or 1), CurTmp bits 23:14
 *     (revision F: 23:16, whole degrees; G: quarters), 49 below 0 at 0, TjOffset bits 28:24 (Tcontrol = CurTmp -
 *     TjOffset * 2 - 49, never below 0), SwThermtp bit 31 (a 1 written trips the CPU off: never). Revisions before
 *     F have no CurTmp there (BKDG 26094's F3xE4: bits 23:14 reserved). CPUID 8000_0007h EDX bit 0: the sensor. */
#include "hwmchip.h"

#define T3(a, b, c) { a, b, c }

static const struct hwm_chip w83781d = { "w83781d", "Winbond W83781D", HWF_WINBOND, 3, T3(0, 0, 0),
                                         T3("temp1", "temp2", "temp3"), 0, 0 };
static const struct hwm_chip w83782d = { "w83782d", "Winbond W83782D", HWF_WINBOND, 3, T3(0, 0, 0),
                                         T3("temp1", "temp2", "temp3"), 0, 0 };
static const struct hwm_chip w83783s = { "w83783s", "Winbond W83783S", HWF_WINBOND, 2, T3(0, 0, 0),
                                         T3("temp1", "temp2", 0), 0, 0 };
static const struct hwm_chip w83627hf_smb = { "w83627hf", "Winbond W83627HF", HWF_WINBOND, 3, T3(0, 0, 0),
                                              T3("temp1", "temp2", "temp3"), 0, 0 };
static const struct hwm_chip as99127f = { "as99127f", "Asus AS99127F", HWF_WINBOND, 3, T3(0, 0, 0),
                                          T3("temp1", "temp2", "temp3"), 0, 0 };
static const struct hwm_chip lm78 = { "lm78", "National LM78", HWF_LM78, 1, T3(0x27, 0, 0), T3("temp", 0, 0), 0, 0 };
static const struct hwm_chip lm79 = { "lm79", "National LM79", HWF_LM78, 1, T3(0x27, 0, 0), T3("temp", 0, 0), 0, 0 };
static const struct hwm_chip gl518sm = { "gl518sm", "Genesys GL518SM", HWF_GL518, 1, T3(0x04, 0, 0), T3("temp", 0, 0),
                                         0, 0 };
static const struct hwm_chip lm85 = { "lm85", "National LM85", HWF_ID3E, 3, T3(0x25, 0x26, 0x27),
                                      T3("remote1", "local", "remote2"), 0, 0 };
static const struct hwm_chip adt746x = { "adt746x", "Analog Devices ADM1027/ADT746x", HWF_ID3E, 3, T3(0x25, 0x26, 0x27),
                                         T3("remote1", "local", "remote2"), 0, 0 };
static const struct hwm_chip emc6d10x = { "emc6d10x", "SMSC EMC6D10x", HWF_ID3E, 3, T3(0x25, 0x26, 0x27),
                                          T3("remote1", "local", "remote2"), 0, 0 };
static const struct hwm_chip lm87 = { "lm87", "National LM87", HWF_ID3E, 2, T3(0x27, 0x26, 0), T3("internal", "remote", 0),
                                      0, 0 };
static const struct hwm_chip adm9240 = { "adm9240", "Analog Devices ADM9240", HWF_ID3E, 1, T3(0x27, 0, 0),
                                         T3("temp", 0, 0), 0, 0 };
static const struct hwm_chip ds1780 = { "ds1780", "Dallas DS1780", HWF_ID3E, 1, T3(0x27, 0, 0), T3("temp", 0, 0), 0, 0 };
static const struct hwm_chip lm90 = { "lm90", "National LM90", HWF_LM90, 2, T3(0, 0, 0), T3("local", "remote", 0), 0, 0 };
static const struct hwm_chip lm86 = { "lm86", "National LM86", HWF_LM90, 2, T3(0, 0, 0), T3("local", "remote", 0), 0, 0 };
static const struct hwm_chip lm99 = { "lm99", "National LM89/LM99", HWF_LM90, 2, T3(0, 0, 0), T3("local", "remote", 0),
                                      0, 0 };
static const struct hwm_chip adm1032 = { "adm1032", "Analog Devices ADM1032", HWF_LM90, 2, T3(0, 0, 0),
                                         T3("local", "remote", 0), 0, 0 };
static const struct hwm_chip adt7461 = { "adt7461", "Analog Devices ADT7461", HWF_LM90, 2, T3(0, 0, 0),
                                         T3("local", "remote", 0), 0, 0 };

/* The Super-I/Os' (their monitors through their own ports). */
static const struct hwm_chip sio_winbond[] = {
    { "w83627hf", "Winbond W83627HF", HWF_WINBOND, 3, T3(0, 0, 0), T3("temp1", "temp2", "temp3"), 0x0B, HWK_WINBOND },
    { "w83627thf", "Winbond W83627THF", HWF_WINBOND, 3, T3(0, 0, 0), T3("temp1", "temp2", "temp3"), 0x0B, HWK_WINBOND },
    { "w83637hf", "Winbond W83637HF", HWF_WINBOND, 3, T3(0, 0, 0), T3("temp1", "temp2", "temp3"), 0x0B, HWK_WINBOND },
    { "w83687thf", "Winbond W83687THF", HWF_WINBOND, 3, T3(0, 0, 0), T3("temp1", "temp2", "temp3"), 0x0B, HWK_WINBOND },
    { "w83697hf", "Winbond W83697HF", HWF_WINBOND, 2, T3(0, 0, 0), T3("temp1", "temp2", 0), 0x0B, HWK_WINBOND },
    { "w83627ehf", "Winbond W83627EHF", HWF_WINBOND, 3, T3(0, 0, 0), T3("systin", "cputin", "auxtin"), 0x0B, HWK_WINBOND },
    { "w83627dhg", "Winbond W83627DHG", HWF_WINBOND, 3, T3(0, 0, 0), T3("systin", "cputin", "auxtin"), 0x0B, HWK_WINBOND },
    { "w83627dhg-p", "Winbond W83627DHG-P", HWF_WINBOND, 3, T3(0, 0, 0), T3("systin", "cputin", "auxtin"), 0x0B,
      HWK_WINBOND },
    { "w83667hg", "Winbond W83667HG", HWF_WINBOND, 3, T3(0, 0, 0), T3("systin", "cputin", "auxtin"), 0x0B, HWK_WINBOND },
};
static const u8 sio_winbond_id[] = { 0x52, 0x82, 0x70, 0x85, 0x60, 0x88, 0xA0, 0xB0, 0xA5 };

static const struct hwm_chip sio_ite[] = {
    { "it8705f", "ITE IT8705F", HWF_IT87, 3, T3(0x29, 0x2A, 0x2B), T3("temp1", "temp2", "temp3"), 0x04, HWK_ITE },
    { "it8712f", "ITE IT8712F", HWF_IT87, 3, T3(0x29, 0x2A, 0x2B), T3("temp1", "temp2", "temp3"), 0x04, HWK_ITE },
    { "it8716f", "ITE IT8716F", HWF_IT87, 3, T3(0x29, 0x2A, 0x2B), T3("temp1", "temp2", "temp3"), 0x04, HWK_ITE },
    { "it8718f", "ITE IT8718F", HWF_IT87, 3, T3(0x29, 0x2A, 0x2B), T3("temp1", "temp2", "temp3"), 0x04, HWK_ITE },
    { "it8720f", "ITE IT8720F", HWF_IT87, 3, T3(0x29, 0x2A, 0x2B), T3("temp1", "temp2", "temp3"), 0x04, HWK_ITE },
    { "it8721f", "ITE IT8721F", HWF_IT87, 3, T3(0x29, 0x2A, 0x2B), T3("temp1", "temp2", "temp3"), 0x04, HWK_ITE },
    { "it8726f", "ITE IT8726F", HWF_IT87, 3, T3(0x29, 0x2A, 0x2B), T3("temp1", "temp2", "temp3"), 0x04, HWK_ITE },
    { "it8728f", "ITE IT8728F", HWF_IT87, 3, T3(0x29, 0x2A, 0x2B), T3("temp1", "temp2", "temp3"), 0x04, HWK_ITE },
};
/* 1 for the ITE chips whose 51h says which inputs are on: those without PECI (IT8705F, IT8712F, IT8716F). */
int hwm_it87_typed(const struct hwm_chip *c)
{
    return c == &sio_ite[0] || c == &sio_ite[1] || c == &sio_ite[2];
}

static const u8 sio_ite_id[] = { 0x05, 0x12, 0x16, 0x18, 0x20, 0x21, 0x26, 0x28 };

const struct hwm_chip *hwm_smbus_chip(hwm_rd rd, void *ctx, u8 addr, const char **why)
{
    int r00, bank, ven, id, c3e, c3f, r40, r01;
    const char *dummy;
    if (!why)
        why = &dummy;
    *why = 0;
    /* Register 00h first: its index has bits 7:5 clear, which a device that takes its first byte as a command (a
       digital potentiometer's instruction) does nothing with. No answer: nobody there. */
    if ((r00 = rd(ctx, addr, 0x00)) < 0) {
        *why = "no answer";
        return 0;
    }
    bank = rd(ctx, addr, 0x4E);
    ven = rd(ctx, addr, 0x4F);
    if (bank >= 0 && ven >= 0) {
        int hi = bank & 0x80, winbond = hi ? ven == 0x5C : ven == 0xA3, asus = hi ? ven == 0x12 : ven == 0xC3;
        if (winbond || asus) {
            if (bank & 7) {                     /* (its chip ID is bank 0's: not set back here, nothing written) */
                *why = "a Winbond monitor in another bank";
                return 0;
            }
            id = rd(ctx, addr, 0x58);
            if (id == 0x31)                     /* (the AS99127F's second revision has Winbond's vendor ID) */
                return &as99127f;
            if (asus) {
                *why = "an Asus monitor not known";
                return 0;
            }
            if (rd(ctx, addr, 0x48) != addr) {
                *why = "a Winbond monitor at another address";
                return 0;
            }
            if (id == 0x10 || id == 0x11)
                return &w83781d;
            if (id == 0x30)
                return &w83782d;
            if (id == 0x40 && addr == 0x2D)     /* (its only address) */
                return &w83783s;
            if (id == 0x21)
                return &w83627hf_smb;
            *why = "a Winbond monitor not known";
            return 0;
        }
    }
    c3e = rd(ctx, addr, 0x3E);
    c3f = rd(ctx, addr, 0x3F);
    if (c3e >= 0 && c3f >= 0) {
        if ((c3f & 0xF0) == 0x60 && c3e == 0x01)
            return &lm85;
        if ((c3f & 0xF0) == 0x60 && c3e == 0x41)
            return &adt746x;
        if ((c3f & 0xF0) == 0x60 && c3e == 0x5C)
            return &emc6d10x;
        if (c3e == 0x02 && c3f >= 0x01 && c3f <= 0x0F)
            return &lm87;
        if (c3e == 0x23)
            return &adm9240;
        if (c3e == 0xDA)
            return &ds1780;
    }
    if (rd(ctx, addr, 0x48) == addr && (r40 = rd(ctx, addr, 0x40)) >= 0 && !(r40 & 0x80)) {
        id = rd(ctx, addr, 0x49);
        if (id == 0x00 || id == 0x20 || id == 0x40)
            return &lm78;
        if (id >= 0 && (id & 0xFE) == 0xC0)
            return &lm79;
    }
    if ((addr == 0x2C || addr == 0x2D) && r00 == 0x80 && ((r01 = rd(ctx, addr, 0x01)) == 0x00 || r01 == 0x80))
        return &gl518sm;
    *why = "unknown";
    return 0;
}

const struct hwm_chip *hwm_smbus_lm90(hwm_rd rd, void *ctx, u8 addr, const char **why)
{
    int man, rev, cfg, rate;
    const char *dummy;
    if (!why)
        why = &dummy;
    *why = 0;
    if ((man = rd(ctx, addr, 0xFE)) < 0) {
        *why = "no answer";
        return 0;
    }
    rev = rd(ctx, addr, 0xFF);
    cfg = rd(ctx, addr, 0x03);
    rate = rd(ctx, addr, 0x04);
    if (rev >= 0 && cfg >= 0 && rate >= 0) {
        if (man == 0x01 && !(cfg & 0x2A) && rate <= 0x09) {
            if ((rev & 0xF0) == 0x20)
                return &lm90;
            if (rev == 0x11)
                return &lm86;
            if ((rev & 0xF0) == 0x30)
                return &lm99;
        }
        if (man == 0x41 && rate <= 0x0A) {
            if ((rev & 0xF0) == 0x40 && !(cfg & 0x3F))
                return &adm1032;
            if ((rev == 0x51 || rev == 0x57) && !(cfg & 0x1B))
                return &adt7461;
        }
    }
    *why = "unknown";
    return 0;
}

u32 hwm_winbond_subs(const struct hwm_chip *c, int reg4a, u8 sub[2])
{
    u32 n = c->ntemp > 1 ? c->ntemp - 1u : 0, k;
    sub[0] = sub[1] = 0;
    if (c->family != HWF_WINBOND || reg4a < 0)
        return 0;
    for (k = 0; k < n && k < 2; k++)
        if (!(reg4a & (0x08 << (4 * k))))
            sub[k] = (u8)(0x48 | ((reg4a >> (4 * k)) & 7));
    return n;
}

const struct hwm_chip *hwm_sio_chip(int key, int id20, int id21)
{
    u32 k;
    if (id20 < 0 || id21 < 0)
        return 0;
    if (key == HWK_WINBOND) {
        if (id20 == 0xB3)                       /* (the W83667HG-B) */
            return &sio_winbond[8];
        for (k = 0; k < sizeof sio_winbond_id; k++)
            if (id20 == sio_winbond_id[k])
                return &sio_winbond[k];
    } else if (key == HWK_ITE && id20 == 0x87) {
        for (k = 0; k < sizeof sio_ite_id; k++)
            if (id21 == sio_ite_id[k])
                return &sio_ite[k];
    }
    return 0;
}

int hwm_isa_confirm(const struct hwm_chip *c, hwm_rd rd, void *ctx)
{
    int bank, ven;
    if (c->family == HWF_IT87)
        return rd(ctx, 0, 0x58) == 0x90;
    if (c->family != HWF_WINBOND)
        return 0;
    bank = rd(ctx, 0, 0x4E);
    ven = rd(ctx, 0, 0x4F);
    return bank >= 0 && ((bank & 0x80) ? ven == 0x5C : ven == 0xA3);
}

/* A register's byte as whole degrees in two's complement; 80h (a diode missing, or no input) and 7Fh (an input
   at its top: nothing there) read as none. */
static s32 s8deg(int v)
{
    if (v < 0 || v == 0x80 || v == 0x7F)
        return HWM_NONE;
    return (s32)(v >= 0x80 ? v - 256 : v) * 1000;
}

s32 hwm_lm75_mdeg(int msb)
{
    return s8deg(msb);
}

u32 hwm_chip_temps(const struct hwm_chip *c, hwm_rd rd, void *ctx, u8 addr, s32 t[HWM_TEMPS])
{
    u32 k, n = c->ntemp;
    t[0] = t[1] = t[2] = HWM_NONE;
    switch (c->family) {
    case HWF_WINBOND:
        t[0] = s8deg(rd(ctx, addr, 0x27));
        if (addr) {                             /* the SMBus's: temp2 and temp3 at its sub-addresses */
            u8 sub[2];
            u32 m = hwm_winbond_subs(c, rd(ctx, addr, 0x4A), sub);
            for (k = 0; k < m; k++)
                if (sub[k])
                    t[k + 1] = s8deg(rd(ctx, sub[k], 0x00));
        } else {                                /* its own ports: banks 1 and 2 */
            for (k = 1; k < n; k++) {
                int whole = rd(ctx, 0, (u16)(k << 8 | 0x50)), half = rd(ctx, 0, (u16)(k << 8 | 0x51));
                t[k] = s8deg(whole);
                if (t[k] != HWM_NONE && half >= 0 && (half & 0x80))
                    t[k] += 500;
            }
        }
        break;
    case HWF_GL518: {
        int v = rd(ctx, addr, c->reg[0]);
        t[0] = v < 0 ? HWM_NONE : (v - 119) * 1000;
        break;
    }
    case HWF_LM90: {
        int cfg = rd(ctx, addr, 0x03), loc = rd(ctx, addr, 0x00), hi = rd(ctx, addr, 0x01), lo = rd(ctx, addr, 0x10);
        int ext = c == &adt7461 && cfg >= 0 && (cfg & 0x04);    /* (offset binary, 64 at 0 C) */
        if (ext) {
            t[0] = loc < 0 ? HWM_NONE : (loc - 64) * 1000;
            t[1] = hi < 0 ? HWM_NONE : (hi - 64) * 1000;
        } else {
            t[0] = s8deg(loc);
            t[1] = s8deg(hi);
        }
        if (t[1] != HWM_NONE && lo >= 0)
            t[1] += ((lo >> 5) & 7) * 125;
        break;
    }
    case HWF_IT87: {                            /* (an input off reads whatever its pin floats to) */
        int type = hwm_it87_typed(c) ? rd(ctx, addr, 0x51) : -1;
        for (k = 0; k < n; k++)
            t[k] = type >= 0 && !(type & (0x09 << k)) ? HWM_NONE : s8deg(rd(ctx, addr, c->reg[k]));
        break;
    }
    default:                                    /* LM78 and the 3Eh family: whole degrees */
        for (k = 0; k < n; k++)
            t[k] = s8deg(rd(ctx, addr, c->reg[k]));
        break;
    }
    return n;
}

/* ---- the CPU's own */

static const char *intel_p6(u32 model)
{
    switch (model) {
    case 0x01: return "Pentium Pro";
    case 0x03: case 0x05: case 0x06: return "Pentium II";
    case 0x07: case 0x08: case 0x0A: case 0x0B: return "Pentium III";
    case 0x09: case 0x0D: return "Pentium M";
    case 0x0E: return "Core Duo";
    case 0x0F: case 0x16: case 0x17: case 0x1D: return "Core 2";
    case 0x1C: case 0x26: case 0x27: case 0x35: case 0x36: return "Atom";
    }
    return model > 0x1A ? "Core i" : "P6";
}

static int atom(u32 model)
{
    return model == 0x1C || model == 0x26 || model == 0x27 || model == 0x35 || model == 0x36;
}

void hwm_cpu_plan(const struct hwm_cpuid *id, struct hwm_cpu_plan *p)
{
    p->kind = HWC_NONE, p->tjmax = 0, p->rev = 0, p->cores = 1, p->misc_enable = 0;
    p->name = "CPU", p->why = "no sensor software can read";
    if (!id->has) {
        p->name = "486", p->why = "no CPUID: a 486 or older, no sensor software can read";
        return;
    }
    if (id->vendor == HWV_INTEL) {
        p->name = id->family == 4 ? "486" : id->family == 5 ? "Pentium" : id->family == 6 ? intel_p6(id->model)
                  : id->family == 0x0F ? "Pentium 4" : "Intel CPU";
        if (id->family != 6 && id->family != 0x0F)
            return;
        p->misc_enable = id->family == 0x0F || id->model >= 0x09;
        if (id->max >= 6 && (id->eax6 & 1) && (id->edx1 & (1u << 22))) {
            p->kind = HWC_DTS;
            /* TjMax: IA32_TEMPERATURE_TARGET's from the Core i's on (not an Atom's); else 100 C, as Intel gives
               it for the Core Duo and the Core 2 mobile parts (a Core 2 desktop part's may be 85 or 90: said so) */
            p->tjmax = id->family == 6 && id->model >= 0x1A && !atom(id->model) ? 0 : 100;
            return;
        }
        if (id->edx1 & (1u << 22)) {
            p->kind = HWC_TM;
            p->why = "no digital readout";
            return;
        }
        p->why = id->family == 6 && id->model < 0x09 ? "no thermal sensor in the CPU for software (its diode is the "
                                                        "board's monitor's)" : "no thermal monitor (CPUID 1 EDX bit 22)";
        return;
    }
    if (id->vendor == HWV_AMD) {
        u32 ext = id->model >> 4;
        p->name = id->family == 5 ? "K5/K6" : id->family == 6 ? "Athlon" : id->family == 0x0F ? "Athlon 64"
                  : id->family >= 0x10 ? "AMD family 10h or later" : "AMD CPU";
        if (id->family >= 0x10) {
            p->why = "family 10h and later: not read yet";
            return;
        }
        if (id->family != 0x0F) {
            if (id->family == 6)
                p->why = "no thermal sensor in the CPU for software (its diode is the board's monitor's)";
            return;
        }
        if (id->max_ext < 0x80000007u || !(id->edx_8007 & 1)) {
            p->why = "no sensor (CPUID 8000_0007h EDX bit 0 clear)";
            return;
        }
        if (ext == 4 || ext == 5 || ext == 0x0C)
            p->rev = 'F';
        else if (ext == 6 || ext == 7)
            p->rev = 'G';
        else {
            p->why = "a revision before F: no CurTmp in F3xE4 (BKDG 26094)";
            return;
        }
        p->kind = HWC_K8;
        p->cores = id->max_ext >= 0x80000008u ? (id->ecx_8008 & 0xFF) + 1 : 1;
        if (p->cores > 2)
            p->cores = 2;
        return;
    }
    p->name = "CPU";
    p->why = "a maker not known";
}

s32 hwm_dts_mdeg(u32 therm_status, u32 tjmax, int *valid)
{
    if (valid)
        *valid = (therm_status >> 31) & 1;
    return ((s32)tjmax - (s32)((therm_status >> 16) & 0x7F)) * 1000;
}

u32 hwm_tjmax_target(u32 temp_target)
{
    u32 t = (temp_target >> 16) & 0xFF;
    return t >= 60 && t <= 130 ? t : 0;
}

const char *hwm_tm_state(u32 therm_status)
{
    return (therm_status & 1) ? "hot now" : (therm_status & 2) ? "was hot" : "ok";
}

s32 hwm_k8_mdeg(u32 e4, u32 rev, s32 *tcontrol)
{
    s32 t = rev == 'G' ? (s32)((e4 >> 14) & 0x3FF) * 250 - 49000 : ((s32)((e4 >> 16) & 0xFF) - 49) * 1000;
    if (tcontrol) {
        *tcontrol = t - (s32)((e4 >> 24) & 0x1F) * 2000;
        if (*tcontrol < 0)
            *tcontrol = 0;
    }
    return t;
}

u32 hwm_k8_select(u32 e4, u32 core)
{
    return (e4 & 0xFFu & ~0x44u) | (core == 0 ? 0x04u : 0x00u);
}

u32 hwm_fmt(char *b, u32 room, s32 mdeg)
{
    char t[16];
    u32 n = 0, k = 0, cents, whole, frac;
    int neg = mdeg < 0;
    cents = (u32)((neg ? -(mdeg + 0LL) : mdeg) + 5) / 10;
    whole = cents / 100, frac = cents % 100;
    if (neg && cents)
        t[k++] = '-';
    {
        char d[12];
        u32 m = 0;
        do
            d[m++] = (char)('0' + whole % 10), whole /= 10;
        while (whole);
        while (m)
            t[k++] = d[--m];
    }
    if (frac) {
        t[k++] = '.';
        t[k++] = (char)('0' + frac / 10);
        if (frac % 10)
            t[k++] = (char)('0' + frac % 10);
    }
    for (; n < k && n + 1 < room; n++)
        b[n] = t[n];
    if (room)
        b[n] = 0;
    return n;
}
