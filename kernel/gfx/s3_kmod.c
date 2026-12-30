/* The S3 ViRGE family's 2D as a loadable graphics driver (docs/v1/desktop-2d-plan.md; loadable-drivers-plan.md
 * K5): RetroGPU's s3 attach (DOS-GL's hal/src/rg/s3_attach.c with its family's chip.c, cursor.c and engine2d.c: the
 * Makefile's KMOD_S3_SRCS, built here with the kernel's flags) behind a KMOD_GFX module's struct gfx_mod. Its start
 * says by PCI ids alone whether the PC's card is one the attach takes (the ViRGE/DX 5333:8A01, the Trio3D 8904; not
 * the 5631, which the attach refuses); attach hands it the screen GLOS set (the attach calls no BIOS, sets no mode
 * and writes no PCI configuration); detach leaves its engine idle. The engine's rules for a surface (DOS-GL,
 * 2026-12-17: its first byte 8-byte aligned, its pitch a multiple of 8 and at most 4088, coordinates below 2048),
 * which its hooks can't refuse themselves, are this module's limits for rgdesk.c. (K5a) The family's own modes too
 * (s3_own.c, with RetroGPU's s3/mode.c): the 5631 is claimed for them (its 2D refused by the attach: the CPU's). */
#include <string.h>

#include "gfxmod.h"
#include "kmod.h"
#include "kprintf.h"
#include "pci.h"
#include "rg/s3_dev.h"

static int start(void)
{
    struct pci_dev *p;
    int i;
    for (i = 0; (p = pci_at(i)) != 0; i++)
        if (p->class == 0x03 && (rg_s3_pci_match(p->vendor, p->device) || (p->vendor == 0x5333 && p->device == 0x5631)))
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
    if (!(d = rg_s3_attach(&a)))
        kprintf("GLOS-DISPLAY s3 attach refused why=%s\n", rg_s3_attach_why());
    return d;
}

static void detach(void)
{
    rg_s3_detach();
}

extern const struct own_ops s3_own_ops;
static const struct gfx_mod ops = { sizeof ops, attach, detach, 8, 8, 4088, 2048, 0, 0, &s3_own_ops, 0 };

const struct kmod glos_kmod = { KMOD_MAGIC, KMOD_ABI, KMOD_GFX, 1, 0, "s3", start, &ops };
