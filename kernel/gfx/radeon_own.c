/* ATI's R100-family Radeons' own modes (display modes M8, m7-lvds; loadable-drivers-plan.md K5a): own.c's Radeon
 * part, in the radeon module with RetroGPU's hal/src/radeon/mode.c (the R100, RV100 and RV200's CRTC 1, PLL and
 * memory bandwidth; the Mobility M6/M7's LVDS scaler, the T42's 4C57). own.c dispatches own.h's calls to
 * radeon_own_ops. */
#include <string.h>

#include "gfxmod.h"
#include "kprintf.h"
#include "mm.h"
#include "pci.h"
#include "vm.h"
#include "mga/sys.h"
#include "mode/timing.h"
#include "radeon/mode.h"

/* (M8) ATI's R100 family (the R100, RV100, RV200): CRTC 1, its registers (BAR2, 64 KB), its BIOS's PLL table. */
static u16 rd_device;
static unsigned rd_flags;
static u8 rd_lvds;                              /* (m7-lvds) a Mobility's panel: every mode through its scaler */
static struct hal_timing rd_panel;              /* ... its own size and timing, from the BIOS's LCD table */
static volatile u8 *rd_mmio;
static struct radeon_pll_info rd_pi;
static struct radeon_mem rd_mem;
static u8 rd_htotal;                            /* HTOTAL_CNTL as GLOS's last own mode left it */

/* An R100-family Radeon: its registers mapped, the video BIOS's PLL table (C000:0000, the shadow the system VM
   sees), its memory read. */
static int radeon_found(struct pci_dev *p)
{
    unsigned rv100, small;
    u32 len;
    switch (p->device) {
    case 0x5144: case 0x5145: case 0x5146: case 0x5147:
        rd_flags = 0, rv100 = 0, small = 0;
        break;
    case 0x5157: case 0x5158:
        rd_flags = 8, rv100 = 0, small = 1;     /* (RV200: two dummy reads after the PLL's index) */
        break;
    case 0x5159: case 0x515A:
        rd_flags = 4, rv100 = 1, small = 1;     /* (RV100: 5 ms after a PLL access) */
        break;
    case 0x4C57: case 0x4C58:                   /* (the Mobility M7: an RV200 with an LVDS panel, the T42's 4C57) */
        rd_flags = 8, rv100 = 0, small = 1;
        break;
    case 0x4C59: case 0x4C5A:                   /* (the Mobility M6: an RV100's) */
        rd_flags = 4, rv100 = 1, small = 1;
        break;
    default:
        return 0;
    }
    if ((p->bar[2] & 1) || !(p->bar[2] & ~0xFu))
        return 0;
    len = vm_rd8(0xC0002) * 512u;
    if (radeon_bios_pll(vm_ptr(0xC0000), len > 0x10000 ? 0x10000 : len, &rd_pi) != 0) {
        kprintf("GLOS-OWN radeon device=%04x refused=bios-pll\n", p->device);
        return 0;
    }
    if (!(rd_mmio = mm_dev_map(p->bar[2] & ~0xFu, 0x10000)))
        return 0;
    rd_device = p->device;
    if (p->device >= 0x4C57 && p->device <= 0x4C5A) {
        /* (a Mobility: GLOS's modes on its panel alone, the one the BIOS lit (LVDS_GEN_CNTL's LVDS_ON), at the size
           and timing its LCD table gives; none else) */
        if (!(*(volatile u32 *)(rd_mmio + 0x2D0) & 1u)
            || radeon_bios_lcd(vm_ptr(0xC0000), len > 0x10000 ? 0x10000 : len, &rd_panel) != 0) {
            kprintf("GLOS-OWN radeon device=%04x refused=no-panel lvds=%08x\n", p->device,
                    *(volatile u32 *)(rd_mmio + 0x2D0));
            rd_mmio = 0;                        /* (not GLOS's: own.c's Radeon none; own_regs maps it anew) */
            return 0;
        }
        rd_lvds = 1;
        kprintf("GLOS-OWN radeon panel=%ux%u pclk=%u total=%ux%u\n", rd_panel.h_active, rd_panel.v_active,
                rd_panel.pclk_khz, hal_timing_htotal(&rd_panel), hal_timing_vtotal(&rd_panel));
    }
    radeon_mem_read(rd_mmio, &rd_pi, rv100, small, &rd_mem);
    kprintf("GLOS-OWN radeon device=%04x ref=%u refdiv=%u vco=%u-%u sclk=%u mclk=%u width=%u ddr=%u\n", p->device,
            rd_pi.ref_10khz * 10u, rd_pi.ref_div, rd_pi.out_min * 10u, rd_pi.out_max * 10u, rd_pi.sclk * 10u,
            rd_pi.mclk * 10u, rd_mem.width, rd_mem.ddr);
    return 1;
}

static int found(void)
{
    struct pci_dev *p;
    int i;
    for (i = 0; (p = pci_at(i)) != 0; i++)
        if (p->class == 0x03 && p->vendor == 0x1002 && radeon_found(p))
            return 1;
    return 0;
}

/* (M8) The Radeon's largest pixel clock: its DAC's 350 MHz, or less where the BIOS's VCO range ends lower. */
static u32 max_khz(void)
{
    u32 hi = rd_pi.out_max * 10u;
    return hi && hi < 350000u ? hi : 350000u;
}

static int depth_ok(u32 bpp) { return bpp == 8 || bpp == 16 || bpp == 32; }

static int clock_ok(u32 pclk_khz, u32 bpp, u32 zoom)
{
    /* (and the memory can feed it: the levels' width, 640 here, doesn't change whether it can. A panel's modes all
       run at its own clock, none zoomed) */
    u32 k = rd_lvds ? rd_panel.pclk_khz : pclk_khz / (zoom ? zoom : 1u), g;
    if (rd_lvds && zoom > 1)
        return 0;
    return k <= max_khz() && radeon_bw_compute(&rd_mem, k, 640, bpp / 8u, 0, &g) == 0;
}

static u32 pitch_px(u32 w, u32 bpp)            /* (64 bytes: its CRTC takes 8, its engine's surfaces 64) */
{
    u32 per = 64u / (bpp / 8u ? bpp / 8u : 1u);
    return (w + per - 1) / per * per;
}

static int set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz)
{
    struct radeon_crtc_set s;
    struct radeon_ppll p;
    struct hal_timing lt;
    u32 g, old = *(volatile u32 *)(rd_mmio + 0x2F0);
    if (rd_lvds) {                              /* (a panel: t's size within the panel's own timing, scaled up) */
        if (zoom > 1 || radeon_lvds_timing(&rd_panel, t->h_active, t->v_active, &lt) != 0) {
            kprintf("GLOS-RADEON own refused=panel %ux%u zoom=%u\n", t->h_active, t->v_active, zoom);
            return -1;
        }
        t = &lt;
    }
    if (radeon_crtc_compute(t, bpp, pitch_px, zoom, &s) != 0) {
        kprintf("GLOS-RADEON own refused=crtc %ux%u total=%ux%u bpp=%u pitch=%u zoom=%u\n", t->h_active,
                t->v_active, hal_timing_htotal(t), hal_timing_vtotal(t), bpp, pitch_px, zoom);
        return -1;
    }
    if (rd_lvds) {
        /* (a panel: the PPLL left as the BIOS keeps it, at the panel's own clock; that clock read back from its
           dividers (PPLL_REF_DIV, PPLL_DIV_3's feedback and post codes) for the FIFO's levels) */
        static const u8 post[8] = { 1, 2, 4, 8, 3, 16, 6, 12 };
        u32 rdiv = radeon_pll_read(rd_mmio, rd_flags, 0x03, sys_delay_us) & 0x3FFu;
        u32 d3 = radeon_pll_read(rd_mmio, rd_flags, 0x07, sys_delay_us);
        memset(&p, 0, sizeof p);
        p.ref_div = (u16)rdiv, p.fb_div = (u16)(d3 & 0x7FFu), p.post_code = (u8)((d3 >> 16) & 7u);
        p.post_div = post[p.post_code];
        p.khz = rdiv ? rd_pi.ref_10khz * 10u * p.fb_div / (rdiv * p.post_div) : 0;
        if (!p.khz || p.khz < s.pclk_khz * 97u / 100u || p.khz > s.pclk_khz * 103u / 100u
            || radeon_bw_compute(&rd_mem, p.khz, s.h_display, bpp / 8u, old, &g) != 0) {
            kprintf("GLOS-RADEON own refused=panel-clock bios=%u panel=%u\n", p.khz, s.pclk_khz);
            return -1;
        }
    } else if (s.pclk_khz > max_khz() || radeon_ppll_compute(s.pclk_khz, &rd_pi, &p) != 0
               || radeon_bw_compute(&rd_mem, p.khz, s.h_display, bpp / 8u, old, &g) != 0) {
        kprintf("GLOS-RADEON own refused=clock pclk=%u\n", s.pclk_khz);
        return -1;
    }
    kprintf("GLOS-RADEON own %ux%ux%u pclk=%u fb=%u ref=%u post=%u grph=%08x was=%08x zoom=%u\n", s.h_display,
            t->v_active / (zoom ? zoom : 1u), bpp, p.khz, p.fb_div, p.ref_div, p.post_div, g, old, zoom);
    if (radeon_mode_write(rd_mmio, rd_flags, &s, rd_lvds ? 0 : &p, g, sys_delay_us) != 0)
        kprintf("GLOS-WARN radeon-pll update not taken\n");
    /* (a panel's scaler; else the DVI's side, where the BIOS has it on: the RV200's TMDS PLL split at 150 MHz, the
       R100 and RV100's 120) */
    if (rd_lvds) {
        if (radeon_lvds_write(rd_mmio, &rd_panel, &s))
            kprintf("GLOS-RADEON own fp=lvds stretch=%08x/%08x\n", *(volatile u32 *)(rd_mmio + 0x28C),
                    *(volatile u32 *)(rd_mmio + 0x290));
    } else if (radeon_fp_write(rd_mmio, &s, rd_device == 0x5157 || rd_device == 0x5158 ? 15000u : 12000u)) {
        kprintf("GLOS-RADEON own fp=dvi\n");
    }
    rd_htotal = s.htotal_cntl;
    *pclk_khz = p.khz * (zoom ? zoom : 1u);
    return 0;
}

static void start(u32 off) { *(volatile u32 *)(rd_mmio + 0x224) = off & ~7u; }   /* (CRTC_OFFSET, 8-aligned) */

static u32 ref_khz(void) { return rd_pi.ref_10khz * 10u; }

static int panel(struct hal_timing *native)
{
    if (!rd_lvds)
        return 0;
    *native = rd_panel;
    return 1;
}

/* (m7-lvds, read only) A Radeon GLOS doesn't drive yet whose registers are wanted: the Mobility M6 and M7
   (1002:4C57-4C5A, the RV100 and RV200 with an LVDS panel: the T42's 4C57), its register window mapped once. */
static volatile u8 *mob_mmio;
static u16 mob_device;

static volatile u8 *mobility(void)
{
    struct pci_dev *p;
    int i;
    if (mob_mmio)
        return mob_mmio;
    for (i = 0; (p = pci_at(i)) != 0; i++)
        if (p->vendor == 0x1002 && p->class == 0x03 && p->device >= 0x4C57 && p->device <= 0x4C5A
            && !(p->bar[2] & 1) && (p->bar[2] & ~0xFu)) {
            if ((mob_mmio = mm_dev_map(p->bar[2] & ~0xFu, 0x10000)) != 0)
                mob_device = p->device;
            break;
        }
    return mob_mmio;
}

static u32 regs(char *buf, u32 max)
{
    /* (the CRTC; the flat panel's timing copies and its stretch (FP_); LVDS_GEN_CNTL and LVDS_PLL_CNTL (2D0h,
       2D4h); the BIOS's scratch registers 0-7, where it says which outputs it set up) */
    static const u16 r[] = { 0x050, 0x054, 0x05C, 0x200, 0x204, 0x208, 0x20C, 0x210, 0x224, 0x228, 0x22C, 0x2F0,
                             0x250, 0x254, 0x2C4, 0x2C8, 0x28C, 0x290, 0x284, 0x2A4, 0x2A8, 0x27C, 0x278, 0x008,
                             0x2D0, 0x2D4, 0x010, 0x014, 0x018, 0x01C, 0x020, 0x024, 0x028, 0x02C };
    static const u8 pl[] = { 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x2D };
    volatile u8 *mm = rd_mmio ? rd_mmio : mobility();
    unsigned fl = rd_mmio ? rd_flags : 8u;      /* (the M6/M7 as the RV200: two reads after the index) */
    const u8 *rom = vm_ptr(0xC0000);
    u32 n = 0, i, hdr, lcd;
    u8 index;
    if (!mm)
        return 0;
    n += (u32)ksnprintf(buf + n, max - n, rd_mmio ? "radeon mmio:" : "radeon %04x (not driven) mmio:", mob_device);
    for (i = 0; i < sizeof r / sizeof r[0] && n < max; i++)
        n += (u32)ksnprintf(buf + n, max - n, "%s%03x=%08x", i % 4 ? " " : "\n ", r[i], *(volatile u32 *)(mm + r[i]));
    index = mm[0x008];                          /* (CLOCK_CNTL_INDEX's index as the BIOS left it: put back) */
    n += (u32)ksnprintf(buf + n, max - n, "\nradeon pll:");
    for (i = 0; i < sizeof pl && n < max; i++)
        n += (u32)ksnprintf(buf + n, max - n, " %02x=%08x", pl[i], radeon_pll_read(mm, fl, pl[i], sys_delay_us));
    mm[0x008] = index;
    /* (the BIOS's LCD table, X.org's legacy layout: the header's word at 48h, its word at +40h; the panel's name,
       size and dividers, then the words at +64 that point at its modes' entries) */
    hdr = (u32)(rom[0x48] | rom[0x49] << 8);
    lcd = hdr && hdr < 0xFFC0u ? (u32)(rom[hdr + 0x40] | rom[hdr + 0x41] << 8) : 0;
    n += (u32)ksnprintf(buf + n, max - n, "\nradeon bios header=%04x lcd=%04x", hdr, lcd);
    if (lcd && lcd < 0xFF00u) {
        for (i = 0; i < 96 && n < max; i++)
            n += (u32)ksnprintf(buf + n, max - n, "%s%02x", i % 32 ? " " : "\n ", rom[lcd + i]);
        for (i = 0; i < 16 && n < max; i++) {
            u32 m = (u32)(rom[lcd + 64 + 2 * i] | rom[lcd + 65 + 2 * i] << 8), k;
            if (!m || m >= 0xFFE0u)
                break;
            n += (u32)ksnprintf(buf + n, max - n, "\n mode %04x:", m);
            for (k = 0; k < 32 && n < max; k++)
                n += (u32)ksnprintf(buf + n, max - n, " %02x", rom[m + k]);
        }
    }
    n += (u32)ksnprintf(buf + n, max - n, "\n");
    return n < max ? n : max;
}

/* (the Radeon's HTOTAL_CNTL, which a BIOS's mode set may leave as GLOS's own mode had it: its pixels past the
   total's last 8) */
static void bios_mode_done(u32 ax, u32 bx)
{
    (void)ax, (void)bx;
    if (rd_htotal) {
        radeon_pll_write(rd_mmio, rd_flags, 0x09, 0, sys_delay_us);
        rd_htotal = 0;
    }
}

const struct own_ops radeon_own_ops = { sizeof radeon_own_ops, "radeon", found, max_khz, depth_ok, clock_ok, pitch_px,
                                        set, start, 0, 0, 0, ref_khz, panel, regs, 0, 0, 0, bios_mode_done, 0 };
