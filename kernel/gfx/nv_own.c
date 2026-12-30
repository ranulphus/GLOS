/* NVIDIA's own modes (display modes M8; loadable-drivers-plan.md K5a): own.c's NV part, in the nvidia module with
 * RetroGPU's hal/src/nvidia/mode.c: the TNT and TNT2 (arch 4) and the NV34 (arch 30): the registers the setter
 * writes, BAR0's first 6.5 MB (PRMVIO 0C0000h to PRAMDAC 680000h), and the card's clocks. The NV11 (arch 10) has
 * none: docs/nv10.md. No 2D yet (DOS-GL's attach to come): the module's attach is 0, the CPU draws the desktop. */
#include "gfxmod.h"
#include "kmod.h"
#include "kprintf.h"
#include "mm.h"
#include "pci.h"
#include "mode/timing.h"
#include "nvidia/mode.h"

#define NV_REGS_BYTES 0x682000u

static u16 nv_device;
static int nv_arch;
static volatile u8 *nv_regs;
static struct tnt2_mem nv_mem;

static int nv_arch_of(u16 dev)
{
    switch (dev) {
    case 0x0020: case 0x0028: case 0x0029: case 0x002C: case 0x002D: case 0x00A0:
        return 4;
    }
    return (dev & 0xFFF0) == 0x0320 ? 30 : 0;
}

/* An NV card GLOS times modes for: its registers mapped, its clocks read. */
static int nv_found(struct pci_dev *p)
{
    nv_arch = nv_arch_of(p->device);
    if (!nv_arch || (p->bar[0] & 1) || !(p->bar[0] & ~0xFu))
        return 0;
    if (!(nv_regs = mm_dev_map(p->bar[0] & ~0xFu, NV_REGS_BYTES)))
        return 0;
    nv_device = p->device;
    if (tnt2_mem_read(nv_regs, nv_arch, &nv_mem) != 0) {
        kprintf("GLOS-OWN nv device=%04x arch=%d refused=clocks\n", p->device, nv_arch);
        return 0;
    }
    kprintf("GLOS-OWN nv device=%04x arch=%d ref=%u mclk=%u nvclk=%u width=%u cas=%u miss=%u\n", p->device, nv_arch,
            nv_mem.ref_khz, nv_mem.mclk_khz, nv_mem.nvclk_khz, nv_mem.width, nv_mem.cas, nv_mem.page_miss);
    return 1;
}

static int found(void)
{
    struct pci_dev *p;
    int i;
    for (i = 0; (p = pci_at(i)) != 0; i++)
        if (p->class == 0x03 && p->vendor == 0x10DE && nv_found(p))
            return 1;
    return 0;
}

static u32 max_khz(void) { return tnt2_vclk_max(nv_arch, nv_device); }

static int depth_ok(u32 bpp) { return bpp == 8 || bpp == 16 || bpp == 32; }

static int clock_ok(u32 pclk_khz, u32 bpp, u32 zoom)
{
    struct tnt2_arb a;                          /* (and the FIFO's arbitration can feed it) */
    u32 k = pclk_khz / (zoom ? zoom : 1u);
    return k <= tnt2_vclk_max(nv_arch, nv_device) && tnt2_arb_compute(nv_arch, k, bpp, &nv_mem, &a) == 0;
}

static u32 pitch_px(u32 w, u32 bpp)            /* (64 bytes: its CRTC takes 8, its engine's surfaces 64) */
{
    u32 per = 64u / (bpp / 8u ? bpp / 8u : 1u);
    return (w + per - 1) / per * per;
}

static int set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz)
{
    struct tnt2_crtc_set s;
    struct tnt2_pll p;
    struct tnt2_arb a;
    if (tnt2_crtc_compute(t, bpp, pitch_px, zoom, nv_arch, &s) != 0) {
        kprintf("GLOS-NV own refused=crtc %ux%u total=%ux%u bpp=%u pitch=%u zoom=%u\n", t->h_active, t->v_active,
                hal_timing_htotal(t), hal_timing_vtotal(t), bpp, pitch_px, zoom);
        return -1;
    }
    if (s.vclk_khz > tnt2_vclk_max(nv_arch, nv_device) || tnt2_vpll_compute(s.vclk_khz, nv_mem.ref_khz, &p) != 0
        || tnt2_arb_compute(nv_arch, p.khz, bpp, &nv_mem, &a) != 0) {
        kprintf("GLOS-NV own refused=clock vclk=%u\n", s.vclk_khz);
        return -1;
    }
    kprintf("GLOS-NV own %ux%ux%u vclk=%u m=%u n=%u p=%u burst=%u lwm=%u zoom=%u\n", t->h_active / (zoom ? zoom : 1u),
            t->v_active / (zoom ? zoom : 1u), bpp, p.khz, p.m, p.n, p.p, a.burst, a.lwm, zoom);
    tnt2_mode_write(nv_regs, nv_arch, &s, &p, &a);
    *pclk_khz = p.khz * (zoom ? zoom : 1u);
    return 0;
}

static void start(u32 off) { *(volatile u32 *)(nv_regs + 0x600800) = off & ~3u; }  /* (PCRTC's start, 4-aligned) */

static u32 ref_khz(void) { return nv_mem.ref_khz; }

/* (W3) BAR0 as mapped here (its first 6.5 MB) for the card of device dev, or 0: windowed GL's kernel side reads
   PFIFO and PGRAPH there (display.c's w5_desc) rather than map the same registers twice. */
static volatile u8 *regs_of(u16 dev) { return nv_regs && nv_device == dev ? nv_regs : 0; }

static const struct own_ops own = { sizeof own, "nvidia", found, max_khz, depth_ok, clock_ok, pitch_px, set, start,
                                    0, 0, 0, ref_khz, 0, 0, 0, 0, 0, 0, regs_of };

/* The module (K5a): claimed where a display controller is an NV card GLOS times modes for. */
static int kstart(void)
{
    struct pci_dev *p;
    int i;
    for (i = 0; (p = pci_at(i)) != 0; i++)
        if (p->class == 0x03 && p->vendor == 0x10DE && nv_arch_of(p->device))
            return 0;
    return -1;
}

static const struct gfx_mod ops = { sizeof ops, 0, 0, 0, 0, 0, 0, 0, 0, &own, 0 };

const struct kmod glos_kmod = { KMOD_MAGIC, KMOD_ABI, KMOD_GFX, 5, 0, "nvidia", kstart, &ops };
