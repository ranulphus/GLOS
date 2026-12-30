/* The Permedia 2's 2D as a loadable graphics driver (docs/v1/desktop-2d-plan.md; K5's follow-up, 2026-12-18): RetroGPU's
 * 3dlabs attach (DOS-GL's hal/src/rg/3dlabs_attach.c with the Permedia 2 layer's chip.c, wait.c, fifo.c, dma.c, width.c,
 * engine2d.c and cursor.c: the Makefile's KMOD_3DLABS_SRCS, RetroGPU's own list, built here with the kernel's flags)
 * behind a KMOD_GFX module's struct gfx_mod. Its start says by PCI ids alone whether the PC's card is one the attach
 * takes (TI's TVP4020 104C:3D07, 3Dlabs' own 3D3D:0007; not the Permedia 2v); attach hands it the screen GLOS set (the
 * attach calls no BIOS, sets no mode, writes no PCI configuration; its DMA is refused in the kernel and the FIFO used
 * instead); detach leaves its engine idle. The engine's rules for a surface (DOS-GL's 3dlabs_dev.h): its first pixel
 * 8-byte aligned and a whole pixel from the card's memory's start, its width one of TI's table of 32 sums of three of
 * 0, 32, 64, ..., 1024 (pitch_ok: rg_3dlabs_pitch_ok), at most 2048 by 2048: this module's limits for rgdesk.c. */
#include <string.h>

#include "gfxmod.h"
#include "kmod.h"
#include "kprintf.h"
#include "pci.h"
#include "rg/3dlabs_dev.h"
#include "3dlabs/pm2.h"

static int start(void)
{
    struct pci_dev *p;
    int i;
    for (i = 0; (p = pci_at(i)) != 0; i++)
        if (p->class == 0x03 && rg_3dlabs_pci_match(p->vendor, p->device))
            return 0;
    return -1;
}

static const rg_device *attach(const struct gfx_attach *s)
{
    rg_attach a;
    const struct rg_device *d;
    memset(&a, 0, sizeof a);
    a.size = sizeof a;
    a.phys = s->phys, a.fb = s->fb, a.pitch_bytes = s->pitch;
    a.width = s->width, a.height = s->height, a.bpp = s->bpp, a.vram_bytes = s->vram_bytes;
    if (!(d = rg_3dlabs_attach(&a)))
        kprintf("GLOS-DISPLAY 3dlabs attach refused why=%s\n", rg_3dlabs_attach_why());
    return d;
}

static void detach(void)
{
    u32 calls = 0, targets = 0;
    rg_3dlabs_attach_skips(&calls, &targets);
    if (calls)                                  /* (drawing the engine couldn't address: rgdesk's limits missed one) */
        kprintf("GLOS-DISPLAY 3dlabs skipped calls=%u targets=%u\n", calls, targets);
    rg_3dlabs_detach();
}

static int pitch_ok(u32 pitch_bytes, u32 bpp) { return rg_3dlabs_pitch_ok(pitch_bytes, bpp); }

/* (2026-12-21) GLOS's own modes on DOS-GL's pm2_own_set (hal/src/3dlabs/mode.c and mclk.c, linked here as RetroGPU's
   kmod-3dlabs-modes does): the card found and mapped once (pm2_find, pm2_map: reads only), then the checks or the set,
   from the kernel's own path alone (never a machine's: its VGA ports would be virtual ones). The set turns the
   RAMDAC's cursor off: rgdesk's attach after the mode set loads it again. */
/* (2026-12-24, the Tualatin's second own-mode set, 640x480 to 800x600: refused, "the card not mapped", and the text
   return after it did nothing) Not "mapped once": the 2D attach shares pm2's maps and its detach (a mode change's
   rgdesk_down) unmaps them, and its next probe maps them afresh whatever is there. So each call here maps the card
   only if it isn't, and unmaps it again if it did (mine): the maps left as found, none lost to a second map. */
static int own_map(const char **why, int *mine)
{
    *mine = 0;
    if (pm2.r0 && pm2.fb)
        return 0;
    if (pm2_find() != 0) {
        *why = "no Permedia 2 (pm2_find)";
        return -1;
    }
    if (pm2_map() != 0) {
        *why = pm2_map_why();
        return -1;
    }
    *mine = 1;
    return 0;
}

static void own_unmap(int mine)
{
    if (mine)
        pm2_unmap();
}

#define PM2_OWN_MAX_KHZ 230000u

/* (K5a: own.c's F_PM2 branch as it was, here) No zoom: pm2_own_set sets a whole mode, from text mode. */
static int own_set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz)
{
    uint32_t k = 0;
    const char *why = "";
    int r, mine;
    if (zoom > 1)
        return -1;
    if (own_map(&why, &mine) != 0)
        r = -1;
    else {
        r = pm2_own_set(t, bpp, pitch_px, &k, &why);
        own_unmap(mine);
    }
    if (r != 0) {
        kprintf("GLOS-OWN 3dlabs refused %ux%u bpp=%u pitch=%u pclk=%u why=%s\n", t->h_active, t->v_active, bpp,
                pitch_px, t->pclk_khz, why ? why : "?");
        return -1;
    }
    *pclk_khz = k;
    return 0;
}

static int own_found(void) { return 1; }       /* (the start found the card by its ids) */
static u32 own_max(void) { return PM2_OWN_MAX_KHZ; }
static int own_depth(u32 bpp) { return bpp == 16 || bpp == 32; }  /* (DOS-GL: its desktop's, and windowed GL's) */
static int own_clock(u32 pclk_khz, u32 bpp, u32 zoom) { (void)bpp; return zoom <= 1 && pclk_khz <= PM2_OWN_MAX_KHZ; }

static u32 own_width(u32 px, u32 bpp)          /* (TI's widths: sums of three of 0, 32, 64 ... 1024) */
{
    uint32_t pp;
    (void)bpp;
    return pm2_width_pp(px, &pp);
}

/* (12-23) The screen's aperture: pm2_find's BAR2, the card found first (no map needed). Its own modes need no BIOS
   mode beneath (own_nobase). */
static int own_nobase(u32 *fb_phys)
{
    if (fb_phys)
        *fb_phys = pm2.fb_phys || pm2_find() == 0 ? pm2.fb_phys : 0;
    return 1;
}

static void own_start(u32 off)
{
    const char *why;
    int mine;
    if (own_map(&why, &mine) == 0) {
        pm2_set_start(off);
        own_unmap(mine);
    }
}

static void own_text(void)                      /* (its restore list; the BIOS's mode 3 after, its fonts) */
{
    const char *why;
    int mine;
    if (own_map(&why, &mine) == 0) {
        pm2_text_mode_ex(0);
        own_unmap(mine);
    } else {
        kprintf("GLOS-OWN 3dlabs text refused why=%s\n", why);
    }
}

static const struct own_ops own = { sizeof own, "3dlabs", own_found, own_max, own_depth, own_clock, own_width,
                                    own_set, own_start, own_nobase, own_text, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

static const struct gfx_mod ops = { sizeof ops, attach, detach, 8, 0, 0, 2048, pitch_ok, 0, &own, 0 };

const struct kmod glos_kmod = { KMOD_MAGIC, KMOD_ABI, KMOD_GFX, 2, 0, "3dlabs", start, &ops };
