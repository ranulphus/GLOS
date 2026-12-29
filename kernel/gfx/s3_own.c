/* The S3 ViRGE family's own modes (display modes M8; loadable-drivers-plan.md K5a): own.c's ViRGE part, in the s3
 * module with RetroGPU's hal/src/s3/mode.c (the ViRGE and ViRGE/DX's CRTC and PLL, and the ViRGE/DX's 24-bit packed
 * mode through its streams processor, 2026-12-17). own.c dispatches own.h's calls to s3_own_ops. */
#include <string.h>

#include "gfxmod.h"
#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "pci.h"
#include "mode/timing.h"
#include "s3/mode.h"

static u16 virge_device;
static u32 virge_bar0;                          /* its PCI window (64 MB): the framebuffer at its start (the BIOS's modes'
                                                   window, when it has no linear one: own.c's, the kernel's) */
/* (2026-12-17, the owner's choice: the ViRGE/DX's true colour GLOS's own 24-bit packed mode, through its streams
   processor, so that its 2D engine draws it: RetroGPU's virge_mode_set24) Its new MMIO window, BAR 0 + 16 MB. */
static volatile u8 *virge_mmio;
static u8 virge_24;                             /* the mode set is a 24-bit one: its start the streams processor's */

/* The ViRGE's DCLK: 135 MHz (S3's usual figure for the ViRGE and ViRGE/DX: to confirm on bench C). At 16 bits the
   CRTC counts two clocks a pixel: the pixel clock is held to half of it there (the RAMDAC's own rate, cautiously),
   half the clock for a quarter. */
#define VIRGE_DCLK_MAX 135000u
/* At 8 bits, past 80 MHz the ViRGE/DX's DAC wants its pixel multiplexing (CR67, SR15, SR18 bit 7: X.org's s3virge),
   which a BIOS mode GLOS writes over sets only if it is fast itself: refused without it (DOS-GL's review). */
#define VIRGE_DCLK_8 80000u

/* An S3 ViRGE (5631h) or ViRGE/DX/GX (8A01h) on the PCI bus */
static int found(void)
{
    struct pci_dev *p;
    if ((p = pci_find(0x5333, 0x8A01, 0)) == 0 && (p = pci_find(0x5333, 0x5631, 0)) == 0)
        return 0;
    virge_device = p->device;
    virge_bar0 = p->bar[0] & 0xFC000000u;
    if (virge_device == 0x8A01 && virge_bar0)  /* (the ViRGE/DX/GX: its 24 bits proven, CR67 DCh) */
        virge_mmio = mm_dev_map(virge_bar0 + 0x1000000u, 0x10000);
    return 1;
}

static u32 max_khz(void) { return VIRGE_DCLK_MAX; }

static int depth_ok(u32 bpp) { return bpp == 8 || bpp == 16 || (bpp == 24 && virge_mmio); }

static int clock_ok(u32 pclk_khz, u32 bpp, u32 zoom)
{
    /* (8 bits: 80 MHz without the DAC's pixel multiplexing, below; 24: a clock a pixel, through the streams
       processor, unzoomed) */
    if (bpp == 24)
        return zoom <= 1 && pclk_khz <= VIRGE_DCLK_MAX;
    return pclk_khz * (bpp == 16 ? 2u : 1u) / (zoom ? zoom : 1u) <= (bpp == 8 ? VIRGE_DCLK_8 : VIRGE_DCLK_MAX);
}

static u32 pitch_px(u32 w, u32 bpp)            /* (the CRTC's 8 bytes; 24: the streams' stride, 8 pixels) */
{
    u32 per = bpp == 8 || bpp == 24 ? 8 : 4;
    return (w + per - 1) / per * per;
}

static int set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz)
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

static void start(u32 off)
{
    /* (CR0C, CR0D and CR69 <4:0>: 4-byte units; S3's registers unlocked by the mode's set. At 24 bits the streams
       processor shows the screen: its start, 8-byte aligned) */
    u32 f, w = off >> 2;
    u8 ci;
    if (virge_24 && virge_mmio) {
        virge_stream24_start(virge_mmio, off & ~7u);
        return;
    }
    f = irq_save();
    ci = inb(0x3D4);
    outb(0x3D4, 0x0D), outb(0x3D5, (u8)w);
    outb(0x3D4, 0x0C), outb(0x3D5, (u8)(w >> 8));
    outb(0x3D4, 0x69), outb(0x3D5, (u8)((w >> 16) & 0x1F));
    outb(0x3D4, ci);
    irq_restore(f);
}

static int text_clock(u32 khz, u8 misc, u32 *got)
{
    /* (the DCLK: text's 8-dot characters at the pixel clock; past 80 MHz the DAC would want its pixel multiplexing,
       a graphics mode's: refused) */
    struct virge_pll p;
    u8 sr15;
    if (khz > VIRGE_DCLK_8 || virge_pll_compute(khz, 14318, 270000, virge_device == 0x8A01 ? 7 : 3, &p) != 0)
        return -1;
    outb(0x3C4, 0x08), outb(0x3C5, 0x06);       /* (S3's sequencer registers unlocked) */
    outb(0x3C4, 0x12), outb(0x3C5, (u8)(p.n | p.r << 5));
    outb(0x3C4, 0x13), outb(0x3C5, p.m);
    outb(0x3C4, 0x15), sr15 = (u8)(inb(0x3C5) & ~0x21);
    outb(0x3C5, (u8)(sr15 | 0x02)), outb(0x3C5, (u8)(sr15 | 0x22)), outb(0x3C5, (u8)(sr15 | 0x02)), outb(0x3C5, sr15);
    outb(0x3C2, misc);
    *got = p.khz;
    return 0;
}

static u32 ref_khz(void) { return 14318; }

/* Before any BIOS mode set (own.c has filtered: 4F02h, or AH 00h): the ViRGE's streams processor off if a 24-bit
   mode had it on (X.org's s3virge and DOS-GL: a BIOS mode set over it can lock the card up). */
static void bios_mode_before(u32 ax)
{
    (void)ax;
    if (virge_mmio && virge_streams_on())
        virge_streams_off(virge_mmio);
    virge_24 = 0;
}

const struct own_ops s3_own_ops = { sizeof s3_own_ops, "s3", found, max_khz, depth_ok, clock_ok, pitch_px, set,
                                    start, 0, 0, text_clock, ref_khz, 0, 0, 0, 0, bios_mode_before, 0, 0 };
