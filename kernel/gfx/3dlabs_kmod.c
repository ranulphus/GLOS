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

static const struct gfx_mod ops = { sizeof ops, attach, detach, 8, 0, 0, 2048, pitch_ok, 0 };

const struct kmod glos_kmod = { KMOD_MAGIC, KMOD_ABI, KMOD_GFX, 2, 0, "3dlabs", start, &ops };
