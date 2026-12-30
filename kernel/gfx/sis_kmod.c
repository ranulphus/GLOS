/* The SiS 6326's 2D as a loadable graphics driver (docs/v1/desktop-2d-plan.md; the fourth family, 2026-12-19, DOS-GL's
 * RetroGPU 532f60a): RetroGPU's sis attach (DOS-GL's hal/src/rg/sis_attach.c with the SiS layer's chip.c, queue.c,
 * engine2d.c, cursor.c, recover.c and no3d.c: the Makefile's KMOD_SIS_SRCS, RetroGPU's own list, built here with the
 * kernel's flags) behind a KMOD_GFX module's struct gfx_mod. Its start says by PCI ids alone whether the PC's card is
 * the 6326 (1039:6326, the only SiS chip the layer knows); attach hands it the screen GLOS set (no BIOS, no mode set,
 * no PCI configuration written; it opens the register window, SR0B and SR27, as the s3 attach turns CR53 on, and puts
 * them back at detach); detach leaves its engine idle. The engine's rules for a surface (DOS-GL's docs/sis.md, "The
 * attach"): a pitch a multiple of 8 bytes up to 4088 (pitch_ok: rg_sis_pitch_ok, the same rule), all of it below
 * 3E0000h (the layer's own area above), at most 4096 by 4096; 8, 15, 16 and 24 bits (no 32-bit pixels in its engine).
 * At 24 bits a surface's first byte and pitch are multiples of 3 bytes from the card's memory's start: the attach
 * skips a target that isn't (rg_sis_attach_skips), and rgdesk.c's limits keep to the pitch's. */
#include <string.h>

#include "gfxmod.h"
#include "kmod.h"
#include "kprintf.h"
#include "pci.h"
#include "rg/sis_dev.h"

static int start(void)
{
    struct pci_dev *p;
    int i;
    for (i = 0; (p = pci_at(i)) != 0; i++)
        if (p->class == 0x03 && rg_sis_pci_match(p->vendor, p->device))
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
    if (!(d = rg_sis_attach(&a)))
        kprintf("GLOS-DISPLAY sis attach refused why=%s\n", rg_sis_attach_why());
    return d;
}

static void detach(void)
{
    u32 calls = 0, targets = 0;
    rg_sis_attach_skips(&calls, &targets);
    if (calls)                                  /* (drawing the engine couldn't address: rgdesk's limits missed one) */
        kprintf("GLOS-DISPLAY sis skipped calls=%u targets=%u\n", calls, targets);
    rg_sis_detach();
}

static int pitch_ok(u32 pitch_bytes, u32 bpp) { return rg_sis_pitch_ok(pitch_bytes, bpp); }

/* (align 1: its addresses are bytes; pitch a multiple of 8 up to 4088; coordinates below 4096; 8, 16 and 24 bits: the
   BIOS's 24-bit modes listed for the desktop, its engine having no 32-bit pixels) */
static const struct gfx_mod ops = { sizeof ops, attach, detach, 1, 8, 4088, 4096, pitch_ok,
                                    1u << 1 | 1u << 2 | 1u << 3, 0, 0 };    /* (no own modes: the BIOS's) */

const struct kmod glos_kmod = { KMOD_MAGIC, KMOD_ABI, KMOD_GFX, 4, 0, "sis", start, &ops };
