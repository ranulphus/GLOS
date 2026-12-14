/* kernel/drv/hwmchip.c on the host: each chip told by its ID registers as its data sheet gives them, each one's
 * temperatures from known register values, chips whose IDs don't match left unknown, and the CPUs' thermal
 * registers: Intel's digital readout and thermal monitor, AMD's family 0Fh F3xE4 (BKDG 32559's encodings), which
 * CPU has which (the benches': the Pentium II of bench A and 86Box's bf6, the Pentium M of the T42 and the nc6000,
 * the Pentium 4 of p4cuda, the Athlon 64 X2 5200+ of athlon64). Every register read is counted, and no test chip
 * is ever written (the reading function has no way to). */
#include <stdio.h>
#include <string.h>

#include "../../kernel/drv/hwmchip.h"

static int fails;

static void check(int ok, const char *what)
{
    if (!ok) {
        printf("hwmon_test: FAIL %s\n", what);
        fails++;
    }
}

/* A bus of test chips: each an address, three banks of 256 registers (-1: no answer). */
struct dev {
    u8 addr;
    short reg[3][256];
};

static struct dev devs[8];
static int ndevs, reads;

static struct dev *dev_new(u8 addr, int fill)
{
    struct dev *d = &devs[ndevs++];
    int b, r;
    d->addr = addr;
    for (b = 0; b < 3; b++)
        for (r = 0; r < 256; r++)
            d->reg[b][r] = (short)fill;
    return d;
}

static void bus_clear(void) { ndevs = 0; reads = 0; }

static int rd(void *ctx, u8 addr, u16 reg)
{
    int k;
    (void)ctx;
    reads++;
    for (k = 0; k < ndevs; k++)
        if (devs[k].addr == addr)
            return (reg >> 8) < 3 ? devs[k].reg[reg >> 8][reg & 0xFF] : -1;
    return -1;
}

static const char *name(const struct hwm_chip *c) { return c ? c->name : "(none)"; }

static int same_t(const s32 *t, s32 a, s32 b, s32 c)
{
    return t[0] == a && t[1] == b && t[2] == c;
}

/* The W83781D's power-on values (its data sheet's register list): bank register 4Eh 80h (HBACS set, bank 0), the
   vendor ID's high byte 5Ch at 4Fh, chip ID 10h at 58h, its address at 48h, the sub-addresses 4Ah 01h (temp2's at
   49h, temp3's at 48h). */
static struct dev *w83781d_at(u8 addr, u8 chipid)
{
    struct dev *d = dev_new(addr, 0);
    d->reg[0][0x4E] = 0x80;
    d->reg[0][0x4F] = 0x5C;
    d->reg[0][0x58] = chipid;
    d->reg[0][0x48] = addr;
    d->reg[0][0x4A] = 0x01;
    return d;
}

static void winbond_smbus(void)
{
    const struct hwm_chip *c;
    const char *why;
    struct dev *d, *t2, *t3;
    s32 t[HWM_TEMPS];
    u8 sub[2];

    bus_clear();
    d = w83781d_at(0x2D, 0x10);
    d->reg[0][0x27] = 0x26;                     /* temp1 38 C */
    t2 = dev_new(0x49, 0);                      /* its LM75-like temp2: 45 C (the first byte, whole degrees) */
    t2->reg[0][0x00] = 0x2D;
    t3 = dev_new(0x48, 0);                      /* ... temp3: -5 C (FBh) */
    t3->reg[0][0x00] = 0xFB;
    c = hwm_smbus_chip(rd, 0, 0x2D, &why);
    check(c && !strcmp(c->name, "w83781d") && c->family == HWF_WINBOND, "W83781D at 2Dh");
    check(c && hwm_chip_temps(c, rd, 0, 0x2D, t) == 3 && same_t(t, 38000, 45000, -5000),
          "W83781D's temp1 at 27h and its sub-addresses' temp2 and temp3");
    d->reg[0][0x4E] = 0x00;                     /* HBACS clear: 4Fh gives the low byte */
    d->reg[0][0x4F] = 0xA3;
    check(hwm_smbus_chip(rd, 0, 0x2D, 0) == c, "W83781D by its vendor ID's low byte");
    d->reg[0][0x4E] = 0x81;                     /* bank 1: its chip ID isn't readable without a write */
    d->reg[0][0x4F] = 0x5C;
    check(!hwm_smbus_chip(rd, 0, 0x2D, &why) && why && strstr(why, "bank"), "a Winbond in bank 1 left alone");
    d->reg[0][0x4E] = 0x80;
    d->reg[0][0x48] = 0x2E;
    check(!hwm_smbus_chip(rd, 0, 0x2D, &why) && why && strstr(why, "address"), "a Winbond whose 48h isn't 2Dh");
    d->reg[0][0x48] = 0x2D;
    d->reg[0][0x58] = 0x11;
    check(hwm_smbus_chip(rd, 0, 0x2D, 0) == c, "W83781D's second chip ID (11h)");
    d->reg[0][0x58] = 0x30;
    check(!strcmp(name(hwm_smbus_chip(rd, 0, 0x2D, 0)), "w83782d"), "W83782D (30h)");
    d->reg[0][0x58] = 0x21;
    check(!strcmp(name(hwm_smbus_chip(rd, 0, 0x2D, 0)), "w83627hf"), "W83627HF over the SMBus (21h)");
    d->reg[0][0x58] = 0x40;
    check(!strcmp(name(hwm_smbus_chip(rd, 0, 0x2D, 0)), "w83783s"), "W83783S at 2Dh (40h)");
    d->reg[0][0x58] = 0x71;
    check(!hwm_smbus_chip(rd, 0, 0x2D, &why) && why && strstr(why, "not known"), "a Winbond chip ID not known");

    /* the W83783S: one sub-address (temp2), and only at 2Dh */
    bus_clear();
    d = w83781d_at(0x2C, 0x40);
    check(!hwm_smbus_chip(rd, 0, 0x2C, 0), "no W83783S at 2Ch");
    bus_clear();
    d = w83781d_at(0x2D, 0x40);
    d->reg[0][0x27] = 0x1E;
    d->reg[0][0x4A] = 0x82;                     /* temp2 at 4Ah; bit 7 (temp3 off) its own business */
    t2 = dev_new(0x4A, 0);
    t2->reg[0][0x00] = 0x32;
    c = hwm_smbus_chip(rd, 0, 0x2D, 0);
    check(c && hwm_chip_temps(c, rd, 0, 0x2D, t) == 2 && same_t(t, 30000, 50000, HWM_NONE), "W83783S's two");

    /* sub-addresses from 4Ah */
    c = hwm_smbus_chip(rd, 0, 0x2D, 0);
    check(c && hwm_winbond_subs(c, 0x01, sub) == 1 && sub[0] == 0x49, "W83783S: temp2's sub-address alone");
    bus_clear();
    d = w83781d_at(0x2D, 0x10);
    c = hwm_smbus_chip(rd, 0, 0x2D, 0);
    check(c && hwm_winbond_subs(c, 0x01, sub) == 2 && sub[0] == 0x49 && sub[1] == 0x48, "4Ah 01h: 49h and 48h");
    check(c && hwm_winbond_subs(c, 0x88, sub) == 2 && !sub[0] && !sub[1], "4Ah 88h: both switched off");
    check(c && hwm_winbond_subs(c, 0x5A, sub) == 2 && !sub[0] && sub[1] == 0x4D, "4Ah 5Ah: temp2 off, temp3 at 4Dh");
    d->reg[0][0x4A] = 0x88;
    d->reg[0][0x27] = 0x80;                     /* (80h: nothing read) */
    check(c && hwm_chip_temps(c, rd, 0, 0x2D, t) == 3 && same_t(t, HWM_NONE, HWM_NONE, HWM_NONE),
          "no sub-addresses, temp1 80h: none read");

    /* Asus's AS99127F: vendor 12C3h (its second revision Winbond's), chip ID 31h; no address register check */
    bus_clear();
    d = w83781d_at(0x2D, 0x31);
    d->reg[0][0x4F] = 0x12;
    d->reg[0][0x48] = 0x00;
    check(!strcmp(name(hwm_smbus_chip(rd, 0, 0x2D, 0)), "as99127f"), "AS99127F (12C3h, 31h)");
    d->reg[0][0x4E] = 0x00;
    d->reg[0][0x4F] = 0xC3;
    check(!strcmp(name(hwm_smbus_chip(rd, 0, 0x2D, 0)), "as99127f"), "AS99127F by its low byte");
    d->reg[0][0x4E] = 0x80;
    d->reg[0][0x4F] = 0x5C;
    check(!strcmp(name(hwm_smbus_chip(rd, 0, 0x2D, 0)), "as99127f"), "AS99127F's second revision (5CA3h, 31h)");
    d->reg[0][0x4F] = 0x12;
    d->reg[0][0x58] = 0x10;
    check(!hwm_smbus_chip(rd, 0, 0x2D, 0), "an Asus vendor ID with another chip ID");
}

static void national_genesys(void)
{
    const struct hwm_chip *c;
    struct dev *d;
    s32 t[HWM_TEMPS];

    /* LM78: no Winbond's vendor ID; 48h its address, 40h 01h (START set, INITIALIZATION clear), 49h 00h */
    bus_clear();
    d = dev_new(0x2D, 0);
    d->reg[0][0x48] = 0x2D;
    d->reg[0][0x40] = 0x01;
    d->reg[0][0x27] = 0xE7;                     /* -25 C */
    c = hwm_smbus_chip(rd, 0, 0x2D, 0);
    check(!strcmp(name(c), "lm78") && c && hwm_chip_temps(c, rd, 0, 0x2D, t) == 1 && t[0] == -25000,
          "LM78 at 2Dh, -25 C");
    d->reg[0][0x49] = 0x40;
    check(!strcmp(name(hwm_smbus_chip(rd, 0, 0x2D, 0)), "lm78"), "LM78-J (49h 40h)");
    d->reg[0][0x49] = 0xC1;
    check(!strcmp(name(hwm_smbus_chip(rd, 0, 0x2D, 0)), "lm79"), "LM79 (49h C1h)");
    d->reg[0][0x49] = 0x60;
    check(!hwm_smbus_chip(rd, 0, 0x2D, 0), "49h 60h: no LM78");
    d->reg[0][0x49] = 0x00;
    d->reg[0][0x40] = 0x81;
    check(!hwm_smbus_chip(rd, 0, 0x2D, 0), "40h with INITIALIZATION set: no LM78");
    d->reg[0][0x40] = 0x01;
    d->reg[0][0x48] = 0x2C;
    check(!hwm_smbus_chip(rd, 0, 0x2D, 0), "48h another address: no LM78");

    /* GL518SM: chip ID 80h, revision 80h; 04h 119 at 0 C */
    bus_clear();
    d = dev_new(0x2C, 0);
    d->reg[0][0x00] = 0x80;
    d->reg[0][0x01] = 0x80;
    d->reg[0][0x04] = 119 + 40;
    c = hwm_smbus_chip(rd, 0, 0x2C, 0);
    check(!strcmp(name(c), "gl518sm") && c && hwm_chip_temps(c, rd, 0, 0x2C, t) == 1 && t[0] == 40000,
          "GL518SM at 2Ch, 40 C");
    d->reg[0][0x01] = 0x00;
    check(!strcmp(name(hwm_smbus_chip(rd, 0, 0x2C, 0)), "gl518sm"), "GL518SM revision 00h");
    d->reg[0][0x01] = 0x42;
    check(!hwm_smbus_chip(rd, 0, 0x2C, 0), "00h 80h, 01h 42h: no GL518SM");
    d->reg[0][0x01] = 0x80;
    d->addr = 0x2E;
    check(!hwm_smbus_chip(rd, 0, 0x2E, 0), "no GL518SM at 2Eh");
}

static void id3e(void)
{
    const struct hwm_chip *c;
    struct dev *d;
    s32 t[HWM_TEMPS];

    /* LM85 class: company 01h (National), stepping 6xh; 25h-27h, 80h a diode missing */
    bus_clear();
    d = dev_new(0x2E, 0);
    d->reg[0][0x3E] = 0x01;
    d->reg[0][0x3F] = 0x60;
    d->reg[0][0x25] = 0x32;
    d->reg[0][0x26] = 0x1E;
    d->reg[0][0x27] = 0x80;
    c = hwm_smbus_chip(rd, 0, 0x2E, 0);
    check(!strcmp(name(c), "lm85") && c && hwm_chip_temps(c, rd, 0, 0x2E, t) == 3 && same_t(t, 50000, 30000, HWM_NONE)
          && !strcmp(c->label[0], "remote1"), "LM85: remote1 50, local 30, remote2 missing");
    d->reg[0][0x3E] = 0x41;
    d->reg[0][0x3F] = 0x62;
    check(!strcmp(name(hwm_smbus_chip(rd, 0, 0x2E, 0)), "adt746x"), "ADT7463 (41h, 62h)");
    d->reg[0][0x3E] = 0x5C;
    d->reg[0][0x3F] = 0x65;
    check(!strcmp(name(hwm_smbus_chip(rd, 0, 0x2E, 0)), "emc6d10x"), "EMC6D102 (5Ch, 65h)");
    d->reg[0][0x3F] = 0x75;
    check(!hwm_smbus_chip(rd, 0, 0x2E, 0), "SMSC, stepping 75h: not known");

    /* LM87 (its data sheet: 3Eh 02h, 3Fh 06h; internal 27h, external 26h) */
    d->reg[0][0x3E] = 0x02;
    d->reg[0][0x3F] = 0x06;
    d->reg[0][0x27] = 0x19;
    d->reg[0][0x26] = 0x37;
    c = hwm_smbus_chip(rd, 0, 0x2E, 0);
    check(!strcmp(name(c), "lm87") && c && hwm_chip_temps(c, rd, 0, 0x2E, t) == 2 && same_t(t, 25000, 55000, HWM_NONE),
          "LM87: internal 25, remote 55");
    d->reg[0][0x3E] = 0x23;
    d->reg[0][0x27] = 0xFF;
    c = hwm_smbus_chip(rd, 0, 0x2E, 0);
    check(!strcmp(name(c), "adm9240") && c && hwm_chip_temps(c, rd, 0, 0x2E, t) == 1 && t[0] == -1000,
          "ADM9240 (23h): -1 C");
    d->reg[0][0x3E] = 0xDA;
    check(!strcmp(name(hwm_smbus_chip(rd, 0, 0x2E, 0)), "ds1780"), "DS1780 (DAh)");
}

static void lm90_class(void)
{
    const struct hwm_chip *c;
    const char *why;
    struct dev *d;
    s32 t[HWM_TEMPS];

    /* LM90 (its data sheet: FEh 01h, FFh 21h, 03h 00h, 04h 08h; +25 C 19h; the remote's low byte, eighths) */
    bus_clear();
    d = dev_new(0x4C, 0);
    d->reg[0][0xFE] = 0x01;
    d->reg[0][0xFF] = 0x21;
    d->reg[0][0x04] = 0x08;
    d->reg[0][0x00] = 0x19;
    d->reg[0][0x01] = 0x3C;
    d->reg[0][0x10] = 0x60;                     /* .375 */
    c = hwm_smbus_lm90(rd, 0, 0x4C, 0);
    check(!strcmp(name(c), "lm90") && c && hwm_chip_temps(c, rd, 0, 0x4C, t) == 2 && same_t(t, 25000, 60375, HWM_NONE),
          "LM90 at 4Ch: local 25, remote 60.375");
    d->reg[0][0x01] = 0xC9;                     /* -55 C */
    d->reg[0][0x10] = 0x00;
    check(c && hwm_chip_temps(c, rd, 0, 0x4C, t) == 2 && t[1] == -55000, "LM90: remote -55 (C9h)");
    d->reg[0][0x04] = 0x0A;
    check(!hwm_smbus_lm90(rd, 0, 0x4C, &why) && why, "LM90 with a conversion rate past 09h: not known");
    d->reg[0][0x04] = 0x08;
    d->reg[0][0x03] = 0x08;
    check(!hwm_smbus_lm90(rd, 0, 0x4C, 0), "LM90 with a configuration bit not defined set: not known");
    d->reg[0][0x03] = 0x80;                     /* (ALERT masked: fine) */
    check(hwm_smbus_lm90(rd, 0, 0x4C, 0) == c, "LM90 with ALERT masked");
    d->reg[0][0xFF] = 0x11;
    check(!strcmp(name(hwm_smbus_lm90(rd, 0, 0x4C, 0)), "lm86"), "LM86 (11h)");
    d->reg[0][0xFF] = 0x31;
    check(!strcmp(name(hwm_smbus_lm90(rd, 0, 0x4C, 0)), "lm99"), "LM99 (31h)");
    d->reg[0][0xFE] = 0x41;
    d->reg[0][0xFF] = 0x42;
    d->reg[0][0x03] = 0x00;
    check(!strcmp(name(hwm_smbus_lm90(rd, 0, 0x4C, 0)), "adm1032"), "ADM1032 (41h, 42h)");
    /* ADT7461 in its extended range: offset binary, 64 at 0 C */
    d->reg[0][0xFF] = 0x51;
    d->reg[0][0x03] = 0x04;
    d->reg[0][0x00] = 0x40 + 25;
    d->reg[0][0x01] = 0x40 + 70;
    d->reg[0][0x10] = 0x80;
    c = hwm_smbus_lm90(rd, 0, 0x4C, 0);
    check(!strcmp(name(c), "adt7461") && c && hwm_chip_temps(c, rd, 0, 0x4C, t) == 2 && same_t(t, 25000, 70500, HWM_NONE),
          "ADT7461 extended: 25 and 70.5");
    /* an LM75 at 4Ch answers FEh with its Thyst (4Bh): no ID, left alone */
    d->reg[0][0xFE] = 0x4B;
    d->reg[0][0xFF] = 0x50;
    check(!hwm_smbus_lm90(rd, 0, 0x4C, &why) && why && !strcmp(why, "unknown"), "an LM75-like at 4Ch: unknown");
    check(!hwm_smbus_lm90(rd, 0, 0x4D, &why) && why && !strcmp(why, "no answer"), "nobody at 4Dh");
    check(hwm_lm75_mdeg(0x19) == 25000 && hwm_lm75_mdeg(0xE7) == -25000 && hwm_lm75_mdeg(-1) == HWM_NONE,
          "LM75's first byte: +25 19h, -25 E7h");
}

static void nothing_known(void)
{
    const char *why;
    bus_clear();
    check(!hwm_smbus_chip(rd, 0, 0x2C, &why) && why && !strcmp(why, "no answer") && reads == 1,
          "nobody at 2Ch: one read, then left");
    bus_clear();
    dev_new(0x2F, 0x00);                        /* something, all zero */
    check(!hwm_smbus_chip(rd, 0, 0x2F, &why) && why && !strcmp(why, "unknown"), "zeros at 2Fh: unknown");
    bus_clear();
    dev_new(0x2E, 0xFF);                        /* something, all ones */
    check(!hwm_smbus_chip(rd, 0, 0x2E, &why) && why && !strcmp(why, "unknown"), "ones at 2Eh: unknown");
}

static void superio(void)
{
    const struct hwm_chip *c;
    struct dev *d;
    s32 t[HWM_TEMPS];

    check(!strcmp(name(hwm_sio_chip(HWK_WINBOND, 0x52, 0x41)), "w83627hf"), "W83627HF (52h)");
    check(hwm_sio_chip(HWK_WINBOND, 0x52, 0x41)->ldn == 0x0B, "W83627HF's monitor: logical device 0Bh");
    check(!strcmp(name(hwm_sio_chip(HWK_WINBOND, 0x82, 0x83)), "w83627thf"), "W83627THF (82h)");
    check(!strcmp(name(hwm_sio_chip(HWK_WINBOND, 0x88, 0x60)), "w83627ehf"), "W83627EHG (88h)");
    check(!strcmp(name(hwm_sio_chip(HWK_WINBOND, 0xA0, 0x25)), "w83627dhg"), "W83627DHG (A0h)");
    check(!strcmp(name(hwm_sio_chip(HWK_WINBOND, 0xB0, 0x73)), "w83627dhg-p"), "W83627DHG-P (B0h)");
    check(!strcmp(name(hwm_sio_chip(HWK_WINBOND, 0xB3, 0x50)), "w83667hg"), "W83667HG-B (B3h)");
    check(!strcmp(name(hwm_sio_chip(HWK_WINBOND, 0x60, 0x10)), "w83697hf"), "W83697HF (60h)");
    check(!hwm_sio_chip(HWK_WINBOND, 0x97, 0x73), "a W83977 (97h): no monitor");
    check(!hwm_sio_chip(HWK_WINBOND, 0x87, 0x12), "ITE's ID under Winbond's key: nothing");
    check(!hwm_sio_chip(HWK_WINBOND, 0xFF, 0xFF), "nothing there (FFh): nothing");
    check(!strcmp(name(hwm_sio_chip(HWK_ITE, 0x87, 0x12)), "it8712f"), "IT8712F (87h 12h)");
    check(hwm_sio_chip(HWK_ITE, 0x87, 0x12)->ldn == 0x04, "IT8712F's environment controller: logical device 04h");
    check(!strcmp(name(hwm_sio_chip(HWK_ITE, 0x87, 0x05)), "it8705f"), "IT8705F (87h 05h)");
    check(!hwm_sio_chip(HWK_ITE, 0x87, 0x99), "ITE, a model not known");
    check(!hwm_sio_chip(HWK_ITE, 0x52, 0x41), "Winbond's ID under ITE's key: nothing");

    /* the W83627HF's monitor through its ports: the vendor ID, temp1, temp2 and temp3 in banks 1 and 2 */
    bus_clear();
    d = dev_new(0, 0);
    c = hwm_sio_chip(HWK_WINBOND, 0x52, 0x41);
    d->reg[0][0x4E] = 0x80;
    d->reg[0][0x4F] = 0x5C;
    check(hwm_isa_confirm(c, rd, 0), "W83627HF's monitor: Winbond's vendor ID");
    d->reg[0][0x4F] = 0x12;
    check(!hwm_isa_confirm(c, rd, 0), "W83627HF's monitor: another vendor ID");
    d->reg[0][0x27] = 0x26;
    d->reg[1][0x50] = 0x2D;
    d->reg[1][0x51] = 0x80;                     /* + half a degree */
    d->reg[2][0x50] = 0x1F;
    d->reg[2][0x51] = 0x00;
    check(hwm_chip_temps(c, rd, 0, 0, t) == 3 && same_t(t, 38000, 45500, 31000), "W83627HF: 38, 45.5, 31");
    c = hwm_sio_chip(HWK_WINBOND, 0x88, 0x60);
    check(hwm_chip_temps(c, rd, 0, 0, t) == 3 && same_t(t, 38000, 45500, 31000) && !strcmp(c->label[1], "cputin"),
          "W83627EHF: SYSTIN, CPUTIN, AUXTIN as the W83627HF's");
    c = hwm_sio_chip(HWK_WINBOND, 0x60, 0x10);
    check(hwm_chip_temps(c, rd, 0, 0, t) == 2 && same_t(t, 38000, 45500, HWM_NONE), "W83697HF: two");

    /* IT8712F: vendor 90h at 58h; 29h-2Bh, 7Fh and 80h nothing there */
    bus_clear();
    d = dev_new(0, 0);
    c = hwm_sio_chip(HWK_ITE, 0x87, 0x12);
    d->reg[0][0x58] = 0x90;
    d->reg[0][0x29] = 0x28;
    d->reg[0][0x2A] = 0x7F;
    d->reg[0][0x2B] = 0x80;
    d->reg[0][0x51] = 0x3F;
    check(hwm_isa_confirm(c, rd, 0), "IT8712F's vendor ID 90h");
    check(hwm_chip_temps(c, rd, 0, 0, t) == 3 && same_t(t, 40000, HWM_NONE, HWM_NONE), "IT8712F: 40, none, none");
    /* 51h: inputs with neither the diode nor the thermistor bit are off */
    d->reg[0][0x29] = 0xC9;
    d->reg[0][0x2A] = 0xFE;
    d->reg[0][0x2B] = 0x2D;
    d->reg[0][0x51] = 0x20;
    check(hwm_chip_temps(c, rd, 0, 0, t) == 3 && same_t(t, HWM_NONE, HWM_NONE, 45000),
          "IT8712F, 51h 20h (TMPIN3 a thermistor): none, none, 45");
    d->reg[0][0x51] = 0x04;
    check(hwm_chip_temps(c, rd, 0, 0, t) == 3 && same_t(t, HWM_NONE, HWM_NONE, 45000),
          "IT8712F, 51h 04h (TMPIN3 a diode): none, none, 45");
    d->reg[0][0x51] = 0x09;
    check(hwm_chip_temps(c, rd, 0, 0, t) == 3 && same_t(t, -55000, HWM_NONE, HWM_NONE),
          "IT8712F, 51h 09h (TMPIN1 both): -55, none, none");
    check(hwm_chip_temps(hwm_sio_chip(HWK_ITE, 0x87, 0x18), rd, 0, 0, t) == 3 && same_t(t, -55000, -2000, 45000),
          "IT8718F (PECI): 51h not heeded");
    check(hwm_it87_typed(hwm_sio_chip(HWK_ITE, 0x87, 0x16)) && !hwm_it87_typed(hwm_sio_chip(HWK_ITE, 0x87, 0x18)),
          "51h heeded on the IT8716F, not the IT8718F");
    d->reg[0][0x29] = 0x28;
    d->reg[0][0x2A] = 0x7F;
    d->reg[0][0x2B] = 0x80;
    d->reg[0][0x58] = 0x00;
    check(!hwm_isa_confirm(c, rd, 0), "IT8712F's vendor ID not 90h");
}

static struct hwm_cpuid intel(u32 family, u32 model, u32 max, u32 edx1, u32 eax6)
{
    struct hwm_cpuid id;
    memset(&id, 0, sizeof id);
    id.has = 1, id.vendor = HWV_INTEL, id.family = family, id.model = model, id.max = max, id.edx1 = edx1;
    id.eax6 = eax6, id.max_ext = 0x80000008u;
    return id;
}

static void cpus(void)
{
    struct hwm_cpuid id;
    struct hwm_cpu_plan p;
    s32 tc;
    int valid;

    memset(&id, 0, sizeof id);
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_NONE && !strcmp(p.name, "486") && strstr(p.why, "CPUID"), "no CPUID: a 486, nothing");
    /* 86Box's Pentium II Deschutes (CPUID 1 EDX without ACPI, bit 22; leaf 2 its last): nothing; bench A's too */
    id = intel(6, 5, 2, 0x0183FBFFu, 0);
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_NONE && !strcmp(p.name, "Pentium II"), "Pentium II: nothing to read");
    id = intel(6, 8, 3, 0x0383FBFFu, 0);
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_NONE && !strcmp(p.name, "Pentium III"), "Pentium III: nothing to read");
    /* the T42's and the nc6000's Pentium M (Dothan, 6/0Dh: ACPI and TM, leaf 2 its last): the monitor's state */
    id = intel(6, 0x0D, 2, 0xAFE9FBFFu, 0);
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_TM && !strcmp(p.name, "Pentium M") && p.misc_enable, "Pentium M: thermal monitor only");
    /* p4cuda's Pentium 4 (family 0Fh, leaf 2 or 5 its last) */
    id = intel(0x0F, 2, 2, 0xBFEBFBFFu, 0);
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_TM && !strcmp(p.name, "Pentium 4") && p.misc_enable, "Pentium 4: thermal monitor only");
    id = intel(0x0F, 2, 2, 0x3FEBFBFFu & ~(1u << 22), 0);
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_NONE, "a Pentium 4 without ACPI's bit: nothing");
    /* digital readouts: a Core 2 (Merom), TjMax 100 assumed; a Core i (Nehalem), MSR 1A2h's; an Atom 100 */
    id = intel(6, 0x0F, 0x0A, 0xBFEBFBFFu, 0x01);
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_DTS && p.tjmax == 100 && !strcmp(p.name, "Core 2"), "Core 2: digital readout, TjMax 100");
    id = intel(6, 0x1A, 0x0B, 0xBFEBFBFFu, 0x03);
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_DTS && p.tjmax == 0, "Core i7: TjMax from MSR 1A2h");
    id = intel(6, 0x1C, 0x0A, 0xBFE9FBFFu, 0x01);
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_DTS && p.tjmax == 100 && !strcmp(p.name, "Atom"), "Atom: TjMax 100 assumed");
    id = intel(6, 0x0E, 0x0A, 0xBFE9FBFFu, 0x01);
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_DTS && p.tjmax == 100 && !strcmp(p.name, "Core Duo"), "Core Duo: TjMax 100");

    /* athlon64's Athlon 64 X2 5200+ (family 0Fh, model 6Bh: BH-G, revision G; two cores; 8000_0007h's TS) */
    memset(&id, 0, sizeof id);
    id.has = 1, id.vendor = HWV_AMD, id.family = 0x0F, id.model = 0x6B, id.stepping = 2, id.max = 1;
    id.max_ext = 0x80000018u, id.edx_8007 = 0x7F, id.ecx_8008 = 0x01;
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_K8 && p.rev == 'G' && p.cores == 2 && !strcmp(p.name, "Athlon 64"), "Athlon 64 X2 (6Bh): rev G, 2");
    id.model = 0x43, id.ecx_8008 = 0;           /* JH-F2/DH-F2: revision F, one core */
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_K8 && p.rev == 'F' && p.cores == 1, "Athlon 64 (43h): rev F, 1");
    id.model = 0xC1;                            /* JH-F3 (Socket F, 000C0F13h) */
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_K8 && p.rev == 'F', "C1h: rev F");
    id.model = 0x2B;                            /* revision E: no CurTmp in its BKDG */
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_NONE && strstr(p.why, "before F"), "revision E: nothing");
    id.model = 0x6B, id.edx_8007 = 0x7E;        /* TS clear */
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_NONE && strstr(p.why, "8000_0007h"), "no TS: nothing");
    id.family = 6, id.model = 8;                /* an Athlon XP */
    hwm_cpu_plan(&id, &p);
    check(p.kind == HWC_NONE && !strcmp(p.name, "Athlon"), "Athlon XP: nothing");

    /* MSR 19Ch: valid (31), resolution 1 (30:27), readout 57 (22:16): 100 - 57 = 43 */
    check(hwm_dts_mdeg(0x88390000u, 100, &valid) == 43000 && valid, "19Ch 88390000h, TjMax 100: 43 C, valid");
    check(hwm_dts_mdeg(0x08390000u, 100, &valid) == 43000 && !valid, "19Ch without bit 31: not valid");
    check(hwm_dts_mdeg(0x88000000u, 105, 0) == 105000, "readout 0: at TjMax");
    check(hwm_tjmax_target(0x00641400u) == 100 && hwm_tjmax_target(0x00690000u) == 105, "1A2h: TjMax 100, 105");
    check(hwm_tjmax_target(0) == 0 && hwm_tjmax_target(0x00FF0000u) == 0, "1A2h saying nothing usable: 0");
    check(!strcmp(hwm_tm_state(0), "ok") && !strcmp(hwm_tm_state(1), "hot now") && !strcmp(hwm_tm_state(2), "was hot")
          && !strcmp(hwm_tm_state(3), "hot now"), "thermal monitor's bits");

    /* F3xE4, BKDG 32559's encodings: revision G (23:14, quarters) 000h -49, 001h -48.75, 0C4h 0, 3FFh 206.75 */
    check(hwm_k8_mdeg(0x000u << 14, 'G', 0) == -49000, "rev G 000h: -49");
    check(hwm_k8_mdeg(0x001u << 14, 'G', 0) == -48750, "rev G 001h: -48.75");
    check(hwm_k8_mdeg(0x0C4u << 14, 'G', 0) == 0, "rev G 0C4h: 0");
    check(hwm_k8_mdeg(0x3FFu << 14, 'G', 0) == 206750, "rev G 3FFh: 206.75");
    /* revision F (23:16, whole degrees; 15:14 ignored) 00h -49, FFh 206 */
    check(hwm_k8_mdeg(0x0000C000u, 'F', 0) == -49000, "rev F 00h (15:14 set): -49");
    check(hwm_k8_mdeg(0x00FF0000u, 'F', 0) == 206000, "rev F FFh: 206");
    /* Tcontrol = CurTmp - TjOffset * 2 - 49: 14Ch (34 C), TjOffset 3: 28; TjOffset 31: 0 */
    check(hwm_k8_mdeg(0x14Cu << 14 | 3u << 24, 'G', &tc) == 34000 && tc == 28000, "Tcontrol 34 - 6 = 28");
    check(hwm_k8_mdeg(0x14Cu << 14 | 31u << 24, 'G', &tc) == 34000 && tc == 0, "Tcontrol never below 0");
    /* the select bits: core 0 sets bit 2 (1 is CPU0 on revisions F and G), bit 6 cleared; the rest as read */
    check(hwm_k8_select(0x00310044u, 0) == 0x04 && hwm_k8_select(0x00310044u, 1) == 0x00, "core 0 and core 1's bits");
    check(hwm_k8_select(0x8031002Bu, 0) == 0x2F && hwm_k8_select(0x8031002Bu, 1) == 0x2B, "the low byte's other bits");
}

static void fmt(void)
{
    char b[16];
    static const struct { s32 m; const char *t; } cases[] = {
        { 47000, "47" }, { -5000, "-5" }, { 31250, "31.25" }, { 45500, "45.5" }, { 60375, "60.38" },
        { -250, "-0.25" }, { 0, "0" }, { -4, "0" }, { 206750, "206.75" }, { -49000, "-49" },
    };
    u32 k;
    for (k = 0; k < sizeof cases / sizeof cases[0]; k++) {
        hwm_fmt(b, sizeof b, cases[k].m);
        if (strcmp(b, cases[k].t)) {
            printf("hwmon_test: FAIL fmt %d gave %s, not %s\n", (int)cases[k].m, b, cases[k].t);
            fails++;
        }
    }
    check(hwm_fmt(b, 3, 31250) == 2 && !strcmp(b, "31"), "fmt cut to the room");
}

int main(void)
{
    winbond_smbus();
    national_genesys();
    id3e();
    lm90_class();
    nothing_known();
    superio();
    cpus();
    fmt();
    if (fails)
        return 1;
    printf("hwmon_test: PASS\n");
    return 0;
}
