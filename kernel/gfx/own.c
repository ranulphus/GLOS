/* GLOS's own mode setter, whichever family the card is (own.h; display modes M8, docs/v1/display-modes.md). */
#include "own.h"
#include "arch.h"
#include "gfxmod.h"
#include "kmod.h"
#include "io.h"
#include "kprintf.h"
#include "mgadisp.h"
#include "pci.h"
#include "mm.h"
#include "vm.h"
#include "mga/sys.h"
#include "rage/mode.h"
#include "radeon/mode.h"
#include "nvidia/mode.h"
#include "s3/mode.h"

enum { F_UNKNOWN, F_NONE, F_MATROX, F_VIRGE, F_NV, F_RADEON, F_R128, F_PM2 };

static u8 fam;
static u16 virge_device;
static u32 virge_bar0;                          /* its PCI window (64 MB): the framebuffer at its start */
static u32 virge_vram;
static u8 virge_window;                         /* its BIOS has no linear framebuffer: GLOS opens the window */
/* (2026-12-17, the owner's choice: the ViRGE/DX's true colour GLOS's own 24-bit packed mode, through its streams
   processor, so that its 2D engine draws it: RetroGPU's virge_mode_set24) Its new MMIO window, BAR 0 + 16 MB. */
static volatile u8 *virge_mmio;
static u8 virge_24;                             /* the mode set is a 24-bit one: its start the streams processor's */
/* (M8) NVIDIA's TNT and TNT2 (arch 4) and the NV34 (arch 30): the registers the setter writes, BAR0's first
   6.5 MB (PRMVIO 0C0000h to PRAMDAC 680000h), and the card's clocks. The NV11 (arch 10) has none: docs/nv10.md. */
static u16 nv_device;
static int nv_arch;
static volatile u8 *nv_regs;
static struct tnt2_mem nv_mem;
/* (M8) ATI's R100 family (the R100, RV100, RV200): CRTC 1, its registers (BAR2, 64 KB), its BIOS's PLL table. */
static u16 rd_device;
static unsigned rd_flags;
static u8 rd_lvds;                              /* (m7-lvds) a Mobility's panel: every mode through its scaler */
static struct hal_timing rd_panel;              /* ... its own size and timing, from the BIOS's LCD table */
static volatile u8 *rd_mmio;
static struct radeon_pll_info rd_pi;
static struct radeon_mem rd_mem;
static u8 rd_htotal;                            /* HTOTAL_CNTL as GLOS's last own mode left it */
/* (M8) ATI's Rage 128 (and Pro): CRTC 1, its registers (BAR2, 16 KB), the BIOS's PLL table (the Radeon's layout:
   its mclk is the Rage 128's XCLK), its RAM's timings. */
static volatile u8 *r128_mmio;
static struct radeon_pll_info r128_pi;
static struct r128_ram r128_ramt;
#define NV_REGS_BYTES 0x682000u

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

/* A Rage 128 (RetroGPU's r128 layer's IDs): its registers mapped, the video BIOS's PLL table, its RAM's timings
   (MEM_CNTL and the chip, as X.org's table). */
static int r128_found(struct pci_dev *p)
{
    u16 id = p->device;
    u32 len;
    if (!((id >= 0x5041 && id <= 0x5058) || (id >= 0x5245 && id <= 0x524C) || (id >= 0x5345 && id <= 0x534E)
          || (id >= 0x5446 && id <= 0x5455) || id == 0x4C45 || id == 0x4C46 || id == 0x4D46 || id == 0x4D4C))
        return 0;
    if ((p->bar[2] & 1) || !(p->bar[2] & ~0xFu))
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

/* The family, found once: a Matrox card the kernel drives (gfx/mga.c, the G100-G400), an S3 ViRGE (5631h) or
   ViRGE/DX/GX (8A01h), an NVIDIA TNT, TNT2 or FX 5200, or an R100-family Radeon on the PCI bus (the first display
   controller of them). */
/* (2026-12-21, K5's first own modes) The Permedia 2's: its 3dlabs module's own_set (DOS-GL's pm2_own_set), the module
   linked with those fields, else 0 */
static const struct gfx_mod *pm2_mod(void)
{
    const struct gfx_mod *m = kmod_ops(KMOD_GFX);
    if (!m || m->size < __builtin_offsetof(struct gfx_mod, own_max_khz) + sizeof m->own_max_khz || !m->own_set
        || !m->own_width || !m->own_fb)
        return 0;
    return m;
}

static int pm2_here(void)
{
    struct pci_dev *p;
    int i;
    for (i = 0; (p = pci_at(i)) != 0; i++)
        if (p->class == 0x03 && ((p->vendor == 0x104C && p->device == 0x3D07) || (p->vendor == 0x3D3D && p->device == 0x0007)))
            return 1;
    return 0;
}

static int family(void)
{
    if (fam == F_NONE && pm2_here() && pm2_mod())
        fam = F_PM2;                            /* (found before the drivers' pack's graphics turn: the module now) */
    if (fam == F_UNKNOWN) {
        struct pci_dev *p;
        int i;
        fam = F_NONE;
        if (mga_own_max_khz()) {
            fam = F_MATROX;
        } else if ((p = pci_find(0x5333, 0x8A01, 0)) != 0 || (p = pci_find(0x5333, 0x5631, 0)) != 0) {
            fam = F_VIRGE;
            virge_device = p->device;
            virge_bar0 = p->bar[0] & 0xFC000000u;
            if (virge_device == 0x8A01 && virge_bar0)  /* (the ViRGE/DX/GX: its 24 bits proven, CR67 DCh) */
                virge_mmio = mm_dev_map(virge_bar0 + 0x1000000u, 0x10000);
        } else {
            for (i = 0; (p = pci_at(i)) != 0 && fam == F_NONE; i++) {
                if (p->class != 0x03)
                    continue;
                if (p->vendor == 0x10DE && nv_found(p))
                    fam = F_NV;
                else if (p->vendor == 0x1002 && radeon_found(p))
                    fam = F_RADEON;
                else if (p->vendor == 0x1002 && r128_found(p))
                    fam = F_R128;
            }
            if (fam == F_NONE && pm2_here() && pm2_mod())
                fam = F_PM2;                    /* (the Permedia 2, whose BIOS has no linear mode: its module's own
                                                   modes, from text mode; 2026-12-21) */
        }
    }
    return fam;
}

/* (M8) The Rage 128's largest pixel clock: the BIOS's VCO range's top (250 MHz on the cards X.org knows). */
static u32 r128_max_khz(void)
{
    u32 hi = r128_pi.out_max * 10u;
    return hi && hi < 250000u ? hi : 250000u;
}

/* (M8) The Radeon's largest pixel clock: its DAC's 350 MHz, or less where the BIOS's VCO range ends lower. */
static u32 radeon_max_khz(void)
{
    u32 hi = rd_pi.out_max * 10u;
    return hi && hi < 350000u ? hi : 350000u;
}

const char *own_family(void)
{
    switch (family()) {
    case F_MATROX: return "matrox";
    case F_VIRGE: return "s3";
    case F_NV: return "nvidia";
    case F_RADEON: return "radeon";
    case F_R128: return "rage";
    case F_PM2: return "3dlabs";
    }
    return 0;
}

/* The ViRGE's DCLK: 135 MHz (S3's usual figure for the ViRGE and ViRGE/DX: to confirm on bench C). At 16 bits the
   CRTC counts two clocks a pixel: the pixel clock is held to half of it there (the RAMDAC's own rate, cautiously),
   half the clock for a quarter. */
#define VIRGE_DCLK_MAX 135000u
/* At 8 bits, past 80 MHz the ViRGE/DX's DAC wants its pixel multiplexing (CR67, SR15, SR18 bit 7: X.org's s3virge),
   which a BIOS mode GLOS writes over sets only if it is fast itself: refused without it (DOS-GL's review). */
#define VIRGE_DCLK_8 80000u

u32 own_max_khz(void)
{
    switch (family()) {
    case F_MATROX: return mga_own_max_khz();
    case F_VIRGE: return VIRGE_DCLK_MAX;
    case F_NV: return tnt2_vclk_max(nv_arch, nv_device);
    case F_RADEON: return radeon_max_khz();
    case F_R128: return r128_max_khz();
    case F_PM2: return pm2_mod() ? pm2_mod()->own_max_khz : 0;
    }
    return 0;
}

int own_depth_ok(u32 bpp)
{
    switch (family()) {
    case F_MATROX: return bpp == 8 || bpp == 16 || bpp == 32;
    case F_VIRGE: return bpp == 8 || bpp == 16 || (bpp == 24 && virge_mmio);
    case F_NV:
    case F_RADEON:
    case F_R128: return bpp == 8 || bpp == 16 || bpp == 32;
    case F_PM2: return bpp == 16 || bpp == 32;  /* (DOS-GL: its desktop's, and windowed GL's, depths) */
    }
    return 0;
}

int own_clock_ok(u32 pclk_khz, u32 bpp, u32 zoom)
{
    if (!own_depth_ok(bpp))
        return 0;
    switch (family()) {
    case F_MATROX: return pclk_khz <= mga_own_max_khz();       /* (the zoom repeats pixels at t's clock) */
    case F_VIRGE:                               /* (8 bits: 80 MHz without the DAC's pixel multiplexing, below; 24: a
                                                   clock a pixel, through the streams processor, unzoomed) */
        if (bpp == 24)
            return zoom <= 1 && pclk_khz <= VIRGE_DCLK_MAX;
        return pclk_khz * (bpp == 16 ? 2u : 1u) / (zoom ? zoom : 1u) <= (bpp == 8 ? VIRGE_DCLK_8 : VIRGE_DCLK_MAX);
    case F_NV: {                                /* (and the FIFO's arbitration can feed it) */
        struct tnt2_arb a;
        u32 k = pclk_khz / (zoom ? zoom : 1u);
        return k <= tnt2_vclk_max(nv_arch, nv_device) && tnt2_arb_compute(nv_arch, k, bpp, &nv_mem, &a) == 0;
    }
    case F_RADEON: {
        /* (and the memory can feed it: the levels' width, 640 here, doesn't change whether it can. A panel's
           modes all run at its own clock, none zoomed) */
        u32 k = rd_lvds ? rd_panel.pclk_khz : pclk_khz / (zoom ? zoom : 1u), g;
        if (rd_lvds && zoom > 1)
            return 0;
        return k <= radeon_max_khz() && radeon_bw_compute(&rd_mem, k, 640, bpp / 8u, 0, &g) == 0;
    }
    case F_R128: {                              /* (and the DDA can keep its FIFO fed) */
        u32 k = pclk_khz / (zoom ? zoom : 1u), a, b;
        return k <= r128_max_khz() && r128_dda_compute(r128_pi.mclk, (k + 5) / 10, bpp, &r128_ramt, &a, &b) == 0;
    }
    case F_PM2:                                 /* (no zoom: pm2_own_set sets a whole mode) */
        return zoom <= 1 && pm2_mod() && pclk_khz <= pm2_mod()->own_max_khz;
    }
    return 0;
}

u32 own_pitch_px(u32 w, u32 bpp)
{
    /* Matrox: the CRTC's offset counts 128 bits (16, 8, 4 pixels at 8, 16, 32 bits); the ViRGE's 8 bytes; NV and
       the Radeon 64 bytes (their CRTCs take 8, their engines' surfaces 64). */
    if (family() == F_PM2 && pm2_mod())         /* (TI's widths: sums of three of 0, 32, 64 ... 1024) */
        return pm2_mod()->own_width(w);
    u32 per = family() == F_VIRGE ? (bpp == 8 || bpp == 24 ? 8 : 4)    /* (24: the streams' stride, 8 pixels) */
              : family() == F_NV || family() == F_RADEON || family() == F_R128 ? 64u / (bpp / 8u ? bpp / 8u : 1u)
              : (bpp == 8 ? 16 : bpp == 16 ? 8 : 4);
    return (w + per - 1) / per * per;
}

static int virge_set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz)
{
    struct virge_crtc_set s;
    struct virge_pll p;
    u8 sr18;
    outb(0x3C4, 0x08), outb(0x3C5, 0x06);       /* (S3's sequencer registers unlocked: SR18 read) */
    outb(0x3C4, 0x18), sr18 = inb(0x3C5);
    if (virge_crtc_compute(t, bpp, pitch_px, zoom, &s) != 0) {
        kprintf("GLOS-VIRGE own refused=crtc %ux%u total=%ux%u bpp=%u pitch=%u zoom=%u\n", t->h_active, t->v_active,
                hal_timing_htotal(t), hal_timing_vtotal(t), bpp, pitch_px, zoom);
        return -1;
    }
    if (s.dclk_khz > VIRGE_DCLK_MAX || (bpp == 8 && s.dclk_khz > VIRGE_DCLK_8 && !(sr18 & 0x80))
        || virge_pll_compute(s.dclk_khz, 14318, 270000, virge_device == 0x8A01 ? 7 : 3, &p) != 0) {
        kprintf("GLOS-VIRGE own refused=dclk dclk=%u\n", s.dclk_khz);
        return -1;
    }
    if (bpp == 24) {                            /* (the streams processor's primary stream: the screen at 3 bytes) */
        struct virge_stream24 st;
        if (!virge_mmio || pitch_px * 3u > 4088u || virge_stream24_compute(t, 0, pitch_px, &st) != 0
            || virge_mode_set24(&s, &p, &st, virge_mmio, virge_device) != 0) {
            kprintf("GLOS-VIRGE own refused=stream24 %ux%u pitch=%u\n", t->h_active, t->v_active, pitch_px);
            return -1;
        }
        virge_24 = 1;
        *pclk_khz = p.khz;
        return 0;
    }
    virge_24 = 0;
    virge_mode_set(&s, &p);
    /* (the pixel clock t's pixels run at: the DCLK is the pixel clock at both depths, halved for a quarter) */
    *pclk_khz = p.khz * (zoom ? zoom : 1u);
    return 0;
}

static int nv_set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz)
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

static int radeon_set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz)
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
    } else if (s.pclk_khz > radeon_max_khz() || radeon_ppll_compute(s.pclk_khz, &rd_pi, &p) != 0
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

static int r128_set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz)
{
    struct r128_crtc_set s;
    struct r128_ppll p;
    u32 cfg, onoff, v10;
    if (r128_crtc_compute(t, bpp, pitch_px, zoom, &s) != 0) {
        kprintf("GLOS-R128 own refused=crtc %ux%u total=%ux%u bpp=%u pitch=%u zoom=%u\n", t->h_active, t->v_active,
                hal_timing_htotal(t), hal_timing_vtotal(t), bpp, pitch_px, zoom);
        return -1;
    }
    if (s.pclk_khz > r128_max_khz() || r128_ppll_compute(s.pclk_khz, &r128_pi, &p) != 0) {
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

int own_set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz)
{
    switch (family()) {
    case F_MATROX: return mga_own_mode(t, bpp, pitch_px, zoom, display_pll_ref(), pclk_khz);
    case F_VIRGE: return virge_set(t, bpp, pitch_px, zoom, pclk_khz);
    case F_NV: return nv_set(t, bpp, pitch_px, zoom, pclk_khz);
    case F_RADEON: return radeon_set(t, bpp, pitch_px, zoom, pclk_khz);
    case F_R128: return r128_set(t, bpp, pitch_px, zoom, pclk_khz);
    case F_PM2: {
        const char *why = "";
        if (zoom > 1 || !pm2_mod())
            return -1;
        if (pm2_mod()->own_set(t, bpp, pitch_px, pclk_khz, &why) != 0) {
            kprintf("GLOS-OWN 3dlabs refused %ux%u bpp=%u pitch=%u pclk=%u why=%s\n", t->h_active, t->v_active, bpp,
                    pitch_px, t->pclk_khz, why ? why : "?");
            return -1;
        }
        return 0;
    }
    }
    return -1;
}

void own_start(u32 off)
{
    switch (family()) {
    case F_MATROX:
        mga_dos_start(off);
        break;
    case F_VIRGE: {
        /* (CR0C, CR0D and CR69 <4:0>: 4-byte units; S3's registers unlocked by the mode's set. At 24 bits the
           streams processor shows the screen: its start, 8-byte aligned) */
        u32 f, w = off >> 2;
        if (virge_24 && virge_mmio) {
            virge_stream24_start(virge_mmio, off & ~7u);
            break;
        }
        f = irq_save();
        u8 ci = inb(0x3D4);
        outb(0x3D4, 0x0D), outb(0x3D5, (u8)w);
        outb(0x3D4, 0x0C), outb(0x3D5, (u8)(w >> 8));
        outb(0x3D4, 0x69), outb(0x3D5, (u8)((w >> 16) & 0x1F));
        outb(0x3D4, ci);
        irq_restore(f);
        break;
    }
    case F_NV:                                  /* (PCRTC's start, in bytes, 4-aligned: X.org's NVAdjustFrame) */
        *(volatile u32 *)(nv_regs + 0x600800) = off & ~3u;
        break;
    case F_RADEON:                              /* (CRTC_OFFSET, 8-aligned: RetroGPU's radeon_set_start) */
        *(volatile u32 *)(rd_mmio + 0x224) = off & ~7u;
        break;
    case F_R128:                                /* (CRTC_OFFSET, as the Radeon's) */
        *(volatile u32 *)(r128_mmio + 0x224) = off & ~7u;
        break;
    case F_PM2:
        if (pm2_mod() && pm2_mod()->own_start)
            pm2_mod()->own_start(off);
        break;
    }
}

/* (2026-12-21) The Permedia 2's own mode needs no BIOS mode beneath it (pm2_own_set sets it whole, from text mode): 1
   for it, with its screen's physical address (BAR 2, offset 0) */
void own_text(void)
{
    const struct gfx_mod *m = family() == F_PM2 ? pm2_mod() : 0;
    if (m && m->size >= __builtin_offsetof(struct gfx_mod, own_text) + sizeof m->own_text && m->own_text)
        m->own_text();
}

/* (W3) BAR0 as own.c mapped it (its first 6.5 MB) for the card of device dev, or 0: windowed GL's kernel side reads
   PFIFO and PGRAPH there (display.c's w5_desc) rather than map the same registers twice. */
volatile u8 *own_nv_regs(u16 dev) { return nv_regs && nv_device == dev ? nv_regs : 0; }

int own_nobase(u32 *fb_phys)
{
    if (family() != F_PM2 || !pm2_mod())
        return 0;
    if (fb_phys)
        *fb_phys = pm2_mod()->own_fb();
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

u32 own_regs(char *buf, u32 max)
{
    /* (the CRTC; the flat panel's timing copies and its stretch (FP_); LVDS_GEN_CNTL and LVDS_PLL_CNTL (2D0h,
       2D4h); the BIOS's scratch registers 0-7, where it says which outputs it set up) */
    static const u16 r[] = { 0x050, 0x054, 0x05C, 0x200, 0x204, 0x208, 0x20C, 0x210, 0x224, 0x228, 0x22C, 0x2F0,
                             0x250, 0x254, 0x2C4, 0x2C8, 0x28C, 0x290, 0x284, 0x2A4, 0x2A8, 0x27C, 0x278, 0x008,
                             0x2D0, 0x2D4, 0x010, 0x014, 0x018, 0x01C, 0x020, 0x024, 0x028, 0x02C };
    static const u8 pl[] = { 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x2D };
    volatile u8 *mm = family() == F_RADEON ? rd_mmio : mobility();
    unsigned fl = family() == F_RADEON ? rd_flags : 8u;   /* (the M6/M7 as the RV200: two reads after the index) */
    const u8 *rom = vm_ptr(0xC0000);
    u32 n = 0, i, hdr, lcd;
    u8 index;
    if (!mm)
        return 0;
    n += (u32)ksnprintf(buf + n, max - n, family() == F_RADEON ? "radeon mmio:" : "radeon %04x (not driven) mmio:",
                        mob_device);
    for (i = 0; i < sizeof r / sizeof r[0] && n < max; i++)
        n += (u32)ksnprintf(buf + n, max - n, "%s%03x=%08x", i % 4 ? " " : "\n ", r[i], *(volatile u32 *)(mm + r[i]));
    index = mm[0x008];                          /* (CLOCK_CNTL_INDEX's index as the BIOS left it: put back) */
    n += (u32)ksnprintf(buf + n, max - n, "\nradeon pll:");
    for (i = 0; i < sizeof pl && n < max; i++)
        n += (u32)ksnprintf(buf + n, max - n, " %02x=%08x", pl[i], radeon_pll_read(mm, fl, pl[i], sys_delay_us));
    mm[0x008] = index;
    /* (the BIOS's LCD table, X.org's legacy layout: the header's word at 48h, its word at +40h; the panel's
       name, size and dividers, then the words at +64 that point at its modes' entries) */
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

int own_text_ok(void) { return family() == F_MATROX || family() == F_VIRGE; }

int own_panel(struct hal_timing *native)
{
    if (family() != F_RADEON || !rd_lvds)
        return 0;
    *native = rd_panel;
    return 1;
}

int own_text_clock(u32 khz, u8 misc, u32 *got)
{
    switch (family()) {
    case F_MATROX:
        return mga_text_clock(khz, misc, display_pll_ref(), got);
    case F_VIRGE: {
        /* (the DCLK: text's 8-dot characters at the pixel clock; past 80 MHz the DAC would want its pixel
           multiplexing, a graphics mode's: refused) */
        struct virge_pll p;
        u8 sr15;
        if (khz > VIRGE_DCLK_8 || virge_pll_compute(khz, 14318, 270000, virge_device == 0x8A01 ? 7 : 3, &p) != 0)
            return -1;
        outb(0x3C4, 0x08), outb(0x3C5, 0x06);   /* (S3's sequencer registers unlocked) */
        outb(0x3C4, 0x12), outb(0x3C5, (u8)(p.n | p.r << 5));
        outb(0x3C4, 0x13), outb(0x3C5, p.m);
        outb(0x3C4, 0x15), sr15 = (u8)(inb(0x3C5) & ~0x21);
        outb(0x3C5, (u8)(sr15 | 0x02)), outb(0x3C5, (u8)(sr15 | 0x22)), outb(0x3C5, (u8)(sr15 | 0x02)), outb(0x3C5, sr15);
        outb(0x3C2, misc);
        *got = p.khz;
        return 0;
    }
    }
    return -1;
}

u32 own_ref_khz(void)
{
    switch (family()) {
    case F_MATROX: return display_pll_ref();
    case F_VIRGE: return 14318;
    case F_NV: return nv_mem.ref_khz;
    case F_RADEON: return rd_pi.ref_10khz * 10u;
    case F_R128: return r128_pi.ref_10khz * 10u;
    }
    return 0;
}

int own_zoomed(void) { return family() == F_MATROX && mga_zoomed(); }

void own_zoom_reset(void)
{
    if (family() == F_MATROX)                   /* (the ViRGE's double scan is CR09's: any BIOS mode set sets it) */
        mga_zoom_reset();
}

static void cr_w(u8 i, u8 v) { outb(0x3D4, i), outb(0x3D5, v); }
static u8 cr_r(u8 i) { outb(0x3D4, i); return inb(0x3D5); }

void own_lfb_fix(u8 *m, u32 vram_bytes)
{
    if (family() != F_VIRGE || !virge_bar0 || (m[0] & 0x80) || !(m[0] & 0x10))
        return;                                 /* (a BIOS with its own, or a text mode) */
    virge_window = 1;
    virge_vram = vram_bytes;
    m[0] |= 0x80;
    m[0x28] = (u8)virge_bar0, m[0x29] = (u8)(virge_bar0 >> 8);
    m[0x2A] = (u8)(virge_bar0 >> 16), m[0x2B] = (u8)(virge_bar0 >> 24);
    if (!(m[0x32] | m[0x33]))                   /* (VBE 3.0's row: the banked one's) */
        m[0x32] = m[0x10], m[0x33] = m[0x11];
}

u32 own_bios_bx(u32 bx) { return family() == F_VIRGE && virge_window ? bx & ~0x4000u : bx; }

/* Before any BIOS mode set (4F02h, or AH 00h: text mode too): the ViRGE's streams processor off if a 24-bit mode
   had it on (X.org's s3virge and DOS-GL: a BIOS mode set over it can lock the card up). */
void own_bios_mode_before(u32 ax)
{
    if ((ax & 0xFFFF) != 0x4F02 && (ax >> 8 & 0xFF))
        return;
    if (family() == F_VIRGE && virge_mmio && virge_streams_on())
        virge_streams_off(virge_mmio);
    virge_24 = 0;
}

void own_bios_mode_done(u32 ax, u32 bx)
{
    if ((ax & 0xFFFF) != 0x4F02 && (ax >> 8 & 0xFF))
        return;
    own_zoom_reset();
    /* (the Radeon's HTOTAL_CNTL, which a BIOS's mode set may leave as GLOS's own mode had it: its pixels past the
       total's last 8) */
    if (family() == F_RADEON && rd_htotal) {
        radeon_pll_write(rd_mmio, rd_flags, 0x09, 0, sys_delay_us);
        rd_htotal = 0;
    }
    if (family() == F_VIRGE && virge_window && (ax & 0xFFFF) == 0x4F02 && (bx & 0x1FF) >= 0x100) {
        /* The ViRGE's linear window over its memory (S3's registers unlocked: CR38, CR39), its enhanced functions
           on; CR58's size 3 for 4 MB, 2 for 2 MB; the position its PCI BAR's (CR59, CR5A). */
        cr_w(0x38, 0x48), cr_w(0x39, 0xA5);
        cr_w(0x66, (u8)(cr_r(0x66) | 0x01));
        cr_w(0x59, (u8)(virge_bar0 >> 24)), cr_w(0x5A, (u8)(virge_bar0 >> 16));
        cr_w(0x58, (u8)((cr_r(0x58) & ~0x13) | 0x10 | (virge_vram > (2u << 20) ? 3 : 2)));
    }
}
