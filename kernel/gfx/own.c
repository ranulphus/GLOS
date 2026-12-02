/* GLOS's own mode setter, whichever family the card is (own.h; display modes M8, docs/v1/display-modes.md). */
#include "own.h"
#include "arch.h"
#include "io.h"
#include "kprintf.h"
#include "mgadisp.h"
#include "pci.h"
#include "virge/mode.h"

enum { F_UNKNOWN, F_NONE, F_MATROX, F_VIRGE };

static u8 fam;
static u16 virge_device;
static u32 virge_bar0;                          /* its PCI window (64 MB): the framebuffer at its start */
static u32 virge_vram;
static u8 virge_window;                         /* its BIOS has no linear framebuffer: GLOS opens the window */

/* The family, found once: a Matrox card the kernel drives (gfx/mga.c, the G100-G400), or an S3 ViRGE (5631h) or
   ViRGE/DX/GX (8A01h) on the PCI bus. */
static int family(void)
{
    if (fam == F_UNKNOWN) {
        struct pci_dev *p;
        fam = F_NONE;
        if (mga_own_max_khz()) {
            fam = F_MATROX;
        } else if ((p = pci_find(0x5333, 0x8A01, 0)) != 0 || (p = pci_find(0x5333, 0x5631, 0)) != 0) {
            fam = F_VIRGE;
            virge_device = p->device;
            virge_bar0 = p->bar[0] & 0xFC000000u;
        }
    }
    return fam;
}

const char *own_family(void)
{
    switch (family()) {
    case F_MATROX: return "matrox";
    case F_VIRGE: return "virge";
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
    }
    return 0;
}

int own_depth_ok(u32 bpp)
{
    switch (family()) {
    case F_MATROX: return bpp == 8 || bpp == 16 || bpp == 32;
    case F_VIRGE: return bpp == 8 || bpp == 16;
    }
    return 0;
}

int own_clock_ok(u32 pclk_khz, u32 bpp, u32 zoom)
{
    if (!own_depth_ok(bpp))
        return 0;
    switch (family()) {
    case F_MATROX: return pclk_khz <= mga_own_max_khz();       /* (the zoom repeats pixels at t's clock) */
    case F_VIRGE:                               /* (8 bits: 80 MHz without the DAC's pixel multiplexing, below) */
        return pclk_khz * (bpp == 16 ? 2u : 1u) / (zoom ? zoom : 1u) <= (bpp == 8 ? VIRGE_DCLK_8 : VIRGE_DCLK_MAX);
    }
    return 0;
}

u32 own_pitch_px(u32 w, u32 bpp)
{
    /* Matrox: the CRTC's offset counts 128 bits (16, 8, 4 pixels at 8, 16, 32 bits); the ViRGE's 8 bytes. */
    u32 per = family() == F_VIRGE ? (bpp == 8 ? 8 : 4) : (bpp == 8 ? 16 : bpp == 16 ? 8 : 4);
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
    virge_mode_set(&s, &p);
    /* (the pixel clock t's pixels run at: the DCLK is the pixel clock at both depths, halved for a quarter) */
    *pclk_khz = p.khz * (zoom ? zoom : 1u);
    return 0;
}

int own_set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz)
{
    switch (family()) {
    case F_MATROX: return mga_own_mode(t, bpp, pitch_px, zoom, display_pll_ref(), pclk_khz);
    case F_VIRGE: return virge_set(t, bpp, pitch_px, zoom, pclk_khz);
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
        /* (CR0C, CR0D and CR69 <4:0>: 4-byte units; S3's registers unlocked by the mode's set) */
        u32 f = irq_save(), w = off >> 2;
        u8 ci = inb(0x3D4);
        outb(0x3D4, 0x0D), outb(0x3D5, (u8)w);
        outb(0x3D4, 0x0C), outb(0x3D5, (u8)(w >> 8));
        outb(0x3D4, 0x69), outb(0x3D5, (u8)((w >> 16) & 0x1F));
        outb(0x3D4, ci);
        irq_restore(f);
        break;
    }
    }
}

int own_text_ok(void) { return family() == F_MATROX || family() == F_VIRGE; }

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

void own_bios_mode_done(u32 ax, u32 bx)
{
    if ((ax & 0xFFFF) != 0x4F02 && (ax >> 8 & 0xFF))
        return;
    own_zoom_reset();
    if (family() == F_VIRGE && virge_window && (ax & 0xFFFF) == 0x4F02 && (bx & 0x1FF) >= 0x100) {
        /* The ViRGE's linear window over its memory (S3's registers unlocked: CR38, CR39), its enhanced functions
           on; CR58's size 3 for 4 MB, 2 for 2 MB; the position its PCI BAR's (CR59, CR5A). */
        cr_w(0x38, 0x48), cr_w(0x39, 0xA5);
        cr_w(0x66, (u8)(cr_r(0x66) | 0x01));
        cr_w(0x59, (u8)(virge_bar0 >> 24)), cr_w(0x5A, (u8)(virge_bar0 >> 16));
        cr_w(0x58, (u8)((cr_r(0x58) & ~0x13) | 0x10 | (virge_vram > (2u << 20) ? 3 : 2)));
    }
}
