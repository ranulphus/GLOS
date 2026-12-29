/* GLOS's own mode setter, whichever family the card is (own.h; display modes M8, docs/v1/display-modes.md). The
 * Matrox's is the kernel's (gfx/mga.c, until K5c); every other family's is its graphics module's own table (struct
 * own_ops, gfxmod.h; loadable-drivers-plan.md K5a, 2026-12-29: the ViRGE's in s3, the Radeon's in radeon, NV's in
 * nvidia, the Rage 128's in rage, the Permedia 2's in 3dlabs since 12-21). */
#include "own.h"
#include "gfxmod.h"
#include "io.h"
#include "kmod.h"
#include "mgadisp.h"
#include "pci.h"

enum { F_UNKNOWN, F_NONE, F_MATROX, F_MOD };

static u8 fam;
static const struct own_ops *mod;               /* the linked graphics module's table, its card found or not */
static const struct own_ops *ops;               /* ... the family's, its card found (F_MOD) */

/* The linked graphics module's family, settled by kmod's thread once its graphics turn is over and before
   kmod_gfx_over says so (kmod.c's runner): its card found (its registers mapped and read) by that thread alone, so
   that no two threads find it at once. fam is written last: a reader sees it whole. */
void own_gfx_settle(void)
{
    const struct gfx_mod *m = kmod_ops(KMOD_GFX);
    const struct own_ops *o = 0;
    if (fam != F_UNKNOWN || mga_own_max_khz())
        return;                                 /* (the Matrox's: the kernel's, family() says so) */
    if (m && m->size >= __builtin_offsetof(struct gfx_mod, own) + sizeof m->own && m->own
        && m->own->size >= __builtin_offsetof(struct own_ops, nv_regs) + sizeof m->own->nv_regs)
        o = m->own;
    mod = o;
    if (o && o->found && o->found()) {
        ops = o;
        fam = F_MOD;
    } else {
        fam = F_NONE;
    }
}

/* The family: a Matrox card the kernel drives (the G100-G400), known from the start; else the module's, once
   own_gfx_settle has run (none till then: a boot desktop's list is made again, display.c's display_gfx_came). */
static int family(void)
{
    if (fam == F_UNKNOWN && mga_own_max_khz())
        fam = F_MATROX;
    return fam == F_UNKNOWN ? F_NONE : fam;
}

const char *own_family(void)
{
    switch (family()) {
    case F_MATROX: return "matrox";
    case F_MOD: return ops->family;
    }
    return 0;
}

u32 own_max_khz(void)
{
    switch (family()) {
    case F_MATROX: return mga_own_max_khz();
    case F_MOD: return ops->max_khz ? ops->max_khz() : 0;
    }
    return 0;
}

int own_depth_ok(u32 bpp)
{
    switch (family()) {
    case F_MATROX: return bpp == 8 || bpp == 16 || bpp == 32;
    case F_MOD: return ops->depth_ok ? ops->depth_ok(bpp) : 0;
    }
    return 0;
}

int own_clock_ok(u32 pclk_khz, u32 bpp, u32 zoom)
{
    if (!own_depth_ok(bpp))
        return 0;
    switch (family()) {
    case F_MATROX: return pclk_khz <= mga_own_max_khz();       /* (the zoom repeats pixels at t's clock) */
    case F_MOD: return ops->clock_ok ? ops->clock_ok(pclk_khz, bpp, zoom) : 0;
    }
    return 0;
}

u32 own_pitch_px(u32 w, u32 bpp)
{
    /* Matrox: the CRTC's offset counts 128 bits (16, 8, 4 pixels at 8, 16, 32 bits); a module's family its own */
    u32 per = bpp == 8 ? 16 : bpp == 16 ? 8 : 4;
    if (family() == F_MOD && ops->pitch_px)
        return ops->pitch_px(w, bpp);
    return (w + per - 1) / per * per;
}

int own_set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz)
{
    switch (family()) {
    case F_MATROX: return mga_own_mode(t, bpp, pitch_px, zoom, display_pll_ref(), pclk_khz);
    case F_MOD: return ops->set ? ops->set(t, bpp, pitch_px, zoom, pclk_khz) : -1;
    }
    return -1;
}

void own_start(u32 off)
{
    switch (family()) {
    case F_MATROX:
        mga_dos_start(off);
        break;
    case F_MOD:
        if (ops->start)
            ops->start(off);
        break;
    }
}

/* (2026-12-21) A family whose own modes need no BIOS mode beneath (the Permedia 2: its set is whole, from text
   mode): 1, with its screen's physical address; and its way back to text before the BIOS's mode 3 */
int own_nobase(u32 *fb_phys) { return family() == F_MOD && ops->nobase ? ops->nobase(fb_phys) : 0; }

void own_text(void)
{
    if (family() == F_MOD && ops->text)
        ops->text();
}

/* (W3) BAR0 as the NV family mapped it for the card of device dev, or 0 */
volatile u8 *own_nv_regs(u16 dev) { return family() == F_MOD && ops->nv_regs ? ops->nv_regs(dev) : 0; }

/* (a diagnostic, glos display regs) The family's display registers: its module's, its card driven or not (the
   Radeon Mobility GLOS doesn't drive: "not driven") */
u32 own_regs(char *buf, u32 max)
{
    family();
    return mod && mod->regs ? mod->regs(buf, max) : 0;
}

int own_text_ok(void) { return family() == F_MATROX || (family() == F_MOD && ops->text_clock); }

int own_panel(struct hal_timing *native) { return family() == F_MOD && ops->panel ? ops->panel(native) : 0; }

int own_text_clock(u32 khz, u8 misc, u32 *got)
{
    switch (family()) {
    case F_MATROX: return mga_text_clock(khz, misc, display_pll_ref(), got);
    case F_MOD: return ops->text_clock ? ops->text_clock(khz, misc, got) : -1;
    }
    return -1;
}

u32 own_ref_khz(void)
{
    switch (family()) {
    case F_MATROX: return display_pll_ref();
    case F_MOD: return ops->ref_khz ? ops->ref_khz() : 0;
    }
    return 0;
}

int own_zoomed(void) { return family() == F_MATROX && mga_zoomed(); }

void own_zoom_reset(void)
{
    if (family() == F_MATROX)                   /* (the ViRGE's double scan is CR09's: any BIOS mode set sets it) */
        mga_zoom_reset();
}

/* A BIOS whose modes have no linear framebuffer (86Box's ViRGE BIOS, VBE 1.2): GLOS opens the chip's own window
   after each of its graphics mode sets (as RetroGPU's ViRGE layer does). The kernel's, not the s3 module's (K5a): the
   BIOS's own modes need it, from the first listing on, whether the module has come yet or comes at all (the setup
   media's pack has no graphics modules): an S3 ViRGE (5631h) or ViRGE/DX/GX (8A01h) by PCI, its window BAR 0. */
static u8 vw_known, vw_window;
static u32 vw_bar0, vw_vram;

static u32 virge_bar0(void)
{
    struct pci_dev *p;
    if (!vw_known) {
        if ((p = pci_find(0x5333, 0x8A01, 0)) != 0 || (p = pci_find(0x5333, 0x5631, 0)) != 0)
            vw_bar0 = p->bar[0] & 0xFC000000u;
        vw_known = 1;
    }
    return vw_bar0;
}

void own_lfb_fix(u8 *m, u32 vram_bytes)
{
    if (family() == F_MATROX || !virge_bar0() || (m[0] & 0x80) || !(m[0] & 0x10))
        return;                                 /* (a BIOS with its own, or a text mode) */
    vw_window = 1;
    vw_vram = vram_bytes;
    m[0] |= 0x80;
    m[0x28] = (u8)vw_bar0, m[0x29] = (u8)(vw_bar0 >> 8);
    m[0x2A] = (u8)(vw_bar0 >> 16), m[0x2B] = (u8)(vw_bar0 >> 24);
    if (!(m[0x32] | m[0x33]))                   /* (VBE 3.0's row: the banked one's) */
        m[0x32] = m[0x10], m[0x33] = m[0x11];
}

u32 own_bios_bx(u32 bx) { return vw_window ? bx & ~0x4000u : bx; }

static void cr_w(u8 i, u8 v) { outb(0x3D4, i), outb(0x3D5, v); }
static u8 cr_r(u8 i) { outb(0x3D4, i); return inb(0x3D5); }

/* Before any BIOS mode set (4F02h, or AH 00h: text mode too): the family's (the ViRGE's streams processor off, if a
   24-bit mode had it on) */
void own_bios_mode_before(u32 ax)
{
    if ((ax & 0xFFFF) != 0x4F02 && (ax >> 8 & 0xFF))
        return;
    if (family() == F_MOD && ops->bios_mode_before)
        ops->bios_mode_before(ax);
}

void own_bios_mode_done(u32 ax, u32 bx)
{
    if ((ax & 0xFFFF) != 0x4F02 && (ax >> 8 & 0xFF))
        return;
    own_zoom_reset();
    if (family() == F_MOD && ops->bios_mode_done)  /* (the Radeon's HTOTAL_CNTL) */
        ops->bios_mode_done(ax, bx);
    if (vw_window && (ax & 0xFFFF) == 0x4F02 && (bx & 0x1FF) >= 0x100) {
        /* The ViRGE's linear window over its memory (S3's registers unlocked: CR38, CR39), its enhanced functions
           on; CR58's size 3 for 4 MB, 2 for 2 MB; the position its PCI BAR's (CR59, CR5A). */
        cr_w(0x38, 0x48), cr_w(0x39, 0xA5);
        cr_w(0x66, (u8)(cr_r(0x66) | 0x01));
        cr_w(0x59, (u8)(vw_bar0 >> 24)), cr_w(0x5A, (u8)(vw_bar0 >> 16));
        cr_w(0x58, (u8)((cr_r(0x58) & ~0x13) | 0x10 | (vw_vram > (2u << 20) ? 3 : 2)));
    }
}
