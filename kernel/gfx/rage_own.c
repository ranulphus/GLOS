/* ATI's Rage 128's own modes (display modes M8; loadable-drivers-plan.md K5a): own.c's Rage 128 part, in the rage
 * module with RetroGPU's hal/src/rage/mode.c: CRTC 1, its registers (BAR2, 16 KB), the BIOS's PLL table (the
 * Radeon's layout: its mclk is the Rage 128's XCLK), its RAM's timings. No 2D yet (DOS-GL's attach to come): the
 * module's attach is 0, the CPU draws the desktop. */
#include "gfxmod.h"
#include "kmod.h"
#include "kprintf.h"
#include "mm.h"
#include "pci.h"
#include "vm.h"
#include "mga/sys.h"
#include "mode/timing.h"
#include "radeon/mode.h"
#include "rage/mode.h"

static volatile u8 *r128_mmio;
static struct radeon_pll_info r128_pi;
static struct r128_ram r128_ramt;

/* RetroGPU's r128 layer's IDs */
static int r128_id(u16 id)
{
    return (id >= 0x5041 && id <= 0x5058) || (id >= 0x5245 && id <= 0x524C) || (id >= 0x5345 && id <= 0x534E)
           || (id >= 0x5446 && id <= 0x5455) || id == 0x4C45 || id == 0x4C46 || id == 0x4D46 || id == 0x4D4C;
}

/* A Rage 128: its registers mapped, the video BIOS's PLL table, its RAM's timings (MEM_CNTL and the chip, as X.org's
   table). */
static int r128_found(struct pci_dev *p)
{
    u16 id = p->device;
    u32 len;
    if (!r128_id(id) || (p->bar[2] & 1) || !(p->bar[2] & ~0xFu))
        return 0;
    len = vm_rd8(0xC0002) * 512u;
    if (radeon_bios_pll(vm_ptr(0xC0000), len > 0x10000 ? 0x10000 : len, &r128_pi) != 0) {
        kprintf("GLOS-OWN r128 device=%04x refused=bios-pll\n", id);
        return 0;
    }
    if (!(r128_mmio = mm_dev_map(p->bar[2] & ~0xFu, 0x4000)))
        return 0;
    r128_ram_of(*(volatile u32 *)(r128_mmio + 0x140), id, &r128_ramt);
    kprintf("GLOS-OWN r128 device=%04x ref=%u refdiv=%u vco=%u-%u xclk=%u mem_cntl=%08x\n", id,
            r128_pi.ref_10khz * 10u, r128_pi.ref_div, r128_pi.out_min * 10u, r128_pi.out_max * 10u,
            r128_pi.mclk * 10u, *(volatile u32 *)(r128_mmio + 0x140));
    return 1;
}

static int found(void)
{
    struct pci_dev *p;
    int i;
    for (i = 0; (p = pci_at(i)) != 0; i++)
        if (p->class == 0x03 && p->vendor == 0x1002 && r128_found(p))
            return 1;
    return 0;
}

/* (M8) The Rage 128's largest pixel clock: the BIOS's VCO range's top (250 MHz on the cards X.org knows). */
static u32 max_khz(void)
{
    u32 hi = r128_pi.out_max * 10u;
    return hi && hi < 250000u ? hi : 250000u;
}

static int depth_ok(u32 bpp) { return bpp == 8 || bpp == 16 || bpp == 32; }

static int clock_ok(u32 pclk_khz, u32 bpp, u32 zoom)
{
    u32 k = pclk_khz / (zoom ? zoom : 1u), a, b;    /* (and the DDA can keep its FIFO fed) */
    return k <= max_khz() && r128_dda_compute(r128_pi.mclk, (k + 5) / 10, bpp, &r128_ramt, &a, &b) == 0;
}

static u32 pitch_px(u32 w, u32 bpp)            /* (64 bytes, as the Radeon's) */
{
    u32 per = 64u / (bpp / 8u ? bpp / 8u : 1u);
    return (w + per - 1) / per * per;
}

static int set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz)
{
    struct r128_crtc_set s;
    struct r128_ppll p;
    u32 cfg, onoff, v10;
    if (r128_crtc_compute(t, bpp, pitch_px, zoom, &s) != 0) {
        kprintf("GLOS-R128 own refused=crtc %ux%u total=%ux%u bpp=%u pitch=%u zoom=%u\n", t->h_active, t->v_active,
                hal_timing_htotal(t), hal_timing_vtotal(t), bpp, pitch_px, zoom);
        return -1;
    }
    if (s.pclk_khz > max_khz() || r128_ppll_compute(s.pclk_khz, &r128_pi, &p) != 0) {
        kprintf("GLOS-R128 own refused=clock pclk=%u\n", s.pclk_khz);
        return -1;
    }
    /* (the DDA by the clock as the PLL makes it, in 10 kHz: X.org's VclkFreq) */
    v10 = (r128_pi.ref_10khz * p.fb_div + (u32)p.ref_div * p.post_div / 2) / ((u32)p.ref_div * p.post_div);
    if (r128_dda_compute(r128_pi.mclk, v10, bpp, &r128_ramt, &cfg, &onoff) != 0) {
        kprintf("GLOS-R128 own refused=dda pclk=%u\n", p.khz);
        return -1;
    }
    kprintf("GLOS-R128 own %ux%ux%u pclk=%u fb=%u ref=%u post=%u dda=%08x,%08x zoom=%u\n",
            t->h_active / (zoom ? zoom : 1u), t->v_active / (zoom ? zoom : 1u), bpp, p.khz, p.fb_div, p.ref_div,
            p.post_div, cfg, onoff, zoom);
    if (r128_mode_write(r128_mmio, &s, &p, cfg, onoff, sys_delay_us) != 0)
        kprintf("GLOS-WARN r128-pll update not taken\n");
    *pclk_khz = p.khz * (zoom ? zoom : 1u);
    return 0;
}

static void start(u32 off) { *(volatile u32 *)(r128_mmio + 0x224) = off & ~7u; }  /* (CRTC_OFFSET, as the Radeon's) */

static u32 ref_khz(void) { return r128_pi.ref_10khz * 10u; }

static const struct own_ops own = { sizeof own, "rage", found, max_khz, depth_ok, clock_ok, pitch_px, set, start,
                                    0, 0, 0, ref_khz, 0, 0, 0, 0, 0, 0, 0 };

/* The module (K5a): claimed where a display controller is a Rage 128 with its registers' BAR. */
static int kstart(void)
{
    struct pci_dev *p;
    int i;
    for (i = 0; (p = pci_at(i)) != 0; i++)
        if (p->class == 0x03 && p->vendor == 0x1002 && r128_id(p->device) && !(p->bar[2] & 1) && (p->bar[2] & ~0xFu))
            return 0;
    return -1;
}

static const struct gfx_mod ops = { sizeof ops, 0, 0, 0, 0, 0, 0, 0, 0, &own, 0 };

const struct kmod glos_kmod = { KMOD_MAGIC, KMOD_ABI, KMOD_GFX, 6, 0, "rage", kstart, &ops };
