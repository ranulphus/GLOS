/* A Radeon's 2D (R100 to R500) as a loadable graphics driver (docs/v1/desktop-2d-plan.md; K5's follow-up, 2026-12-18):
 * RetroGPU's radeon attach (DOS-GL's hal/src/rg/radeon_attach.c with the Radeon layer's chip.c and engine2d.c, and
 * nocp.c in place of cp.c and tri.c: the command processor never runs, no 3D; KMOD_RADEON_SRCS, RetroGPU's own list)
 * behind a KMOD_GFX module's struct gfx_mod. Its start says by PCI ids alone whether the PC's card is one the layer
 * knows (RADEON_CHIP_LIST); attach hands it the screen GLOS set: drawn by register writes, never while a program's
 * command processor is on (the attach refuses then: display.c's settle stops it at a session's end first). 8, 16 and
 * 32 bits (24 refused: the engine's 24-bit 2D is broken, t42pro's RV1). The engine's rules for a surface (DOS-GL's
 * radeon_dev.h): its pitch a multiple of 64 bytes of whole pixels up to 16320 (pitch_ok: rg_radeon_pitch_ok), its
 * start a whole pixel from the card's memory's start, its offset's part below 1 KB counted into x (align 1024: rgdesk
 * moves a surface's start back to it, its x on by as many pixels), x and y below 8191. (K5a) The R100 family's own
 * modes too (radeon_own.c, with RetroGPU's radeon/mode.c): the Mobility M6 (4C59h, 4C5Ah), outside the layer's list,
 * is claimed for them (its 2D refused by the attach: the CPU's), as own.c had it. */
#include <string.h>

#include "gfxmod.h"
#include "kmod.h"
#include "kprintf.h"
#include "pci.h"
#include "rg/radeon_dev.h"

static int start(void)
{
    struct pci_dev *p;
    int i;
    for (i = 0; (p = pci_at(i)) != 0; i++)
        if (p->class == 0x03 && (rg_radeon_pci_match(p->vendor, p->device)
                                 || (p->vendor == 0x1002 && (p->device == 0x4C59 || p->device == 0x4C5A))))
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
    if (!(d = rg_radeon_attach(&a)))
        kprintf("GLOS-DISPLAY radeon attach refused why=%s\n", rg_radeon_attach_why());
    return d;
}

static void detach(void)
{
    rg_radeon_detach();
}

static int pitch_ok(u32 pitch_bytes, u32 bpp) { return rg_radeon_pitch_ok(pitch_bytes, bpp); }

extern const struct own_ops radeon_own_ops;
static const struct gfx_mod ops = { sizeof ops, attach, detach, 1024, 64, 16320, 8191, pitch_ok, 0, &radeon_own_ops, 0 };

const struct kmod glos_kmod = { KMOD_MAGIC, KMOD_ABI, KMOD_GFX, 3, 0, "radeon", start, &ops };
