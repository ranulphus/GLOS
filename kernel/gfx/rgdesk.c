/* The desktop's 2D on any card family (docs/v1/desktop-2d-plan.md): gfx.h's struct gfx_dev over RetroGPU's
 * rg_device, a family's 2D attached to GLOS's screen by its loadable module (gfxmod.h).
 *
 * gfx.c calls a hook with the rectangle already cut to the clip and to the surfaces; a hook that draws returns 1,
 * one that can't returns 0 and the software draws (gfx.h). So: a surface is the device's when its pixels lie in the
 * framebuffer this module was given (its offset there is the rg_surface's), any other surface is memory; fills,
 * copies within the device (copy, or copy_from between two of its surfaces), copies from memory (image) and 1-bit
 * pictures (mono, RG_MONO_TRANSPARENT for GFX_NONE's clear bits) go to the engine, each with the target set and the
 * clip the rectangle; anything else (24-bit: no gfx_fmt has it yet) returns 0. sync waits for the engine. */
#include <string.h>

#include "gfxmod.h"

#ifndef RGDESK_HOST_TEST
#include "kmod.h"
#include "kprintf.h"
#endif

static const rg_device *dev;
static u8 *fb;
static u32 fb_bytes;

void rgdesk_use(const rg_device *d, void *f, u32 bytes)
{
    dev = d, fb = f, fb_bytes = bytes;
}

static int bpp_of(const struct gfx_surface *s)
{
    return s->fmt.bpp == 16 && s->fmt.gsize == 5 ? 15 : s->fmt.bpp;
}

/* s's rg_surface, if its pixels are the device's: 0; -1 (memory, or a device's of no use here) */
static int surf(const struct gfx_surface *s, rg_surface *r)
{
    const u8 *p = s->pix;
    if (!dev || !fb || p < fb || p >= fb + fb_bytes
        || (s->fmt.bpp != 8 && s->fmt.bpp != 16 && s->fmt.bpp != 24 && s->fmt.bpp != 32))
        return -1;
    r->off = (u32)(p - fb);
    r->pitch_bytes = (int)s->pitch;
    r->bpp = bpp_of(s);
    r->width = s->w;
    r->height = s->h;
    return 0;
}

static void aim(const rg_surface *t, const struct gfx_rect *r)
{
    dev->target(t);
    dev->clip(r->x, r->y, r->x + r->w, r->y + r->h);
}

static int r_fill(struct gfx_surface *s, const struct gfx_rect *r, unsigned px)
{
    rg_surface t;
    if (surf(s, &t) != 0 || !dev->fill)
        return 0;
    aim(&t, r);
    dev->fill(r->x, r->y, r->w, r->h, px);
    return 1;
}

static int r_copy(struct gfx_surface *d, const struct gfx_rect *r, const struct gfx_surface *s, int sx, int sy)
{
    rg_surface t, f;
    if (surf(d, &t) != 0)
        return 0;
    if (surf(s, &f) != 0) {                     /* (from memory: its pixels in the screen's format) */
        if (!dev->image || memcmp(&s->fmt, &d->fmt, sizeof s->fmt))   /* (the same pixels, fields and all) */
            return 0;
        aim(&t, r);
        dev->image(r->x, r->y, r->w, r->h, s->pix + (u32)sy * s->pitch + (u32)sx * (s->fmt.bpp / 8u), (int)s->pitch);
        return 1;
    }
    if (f.bpp != t.bpp)
        return 0;
    if (f.off == t.off && f.pitch_bytes == t.pitch_bytes) {
        if (!dev->copy)
            return 0;
        aim(&t, r);
        dev->copy(sx, sy, r->x, r->y, r->w, r->h);
        return 1;
    }
    if (!dev->copy_from)
        return 0;
    aim(&t, r);
    dev->copy_from(&f, sx, sy, r->x, r->y, r->w, r->h);
    return 1;
}

static int r_mono(struct gfx_surface *s, const struct gfx_rect *r, int x, int y, const unsigned char *bits, int w, int h,
                  unsigned stride, unsigned fg, unsigned bg)
{
    rg_surface t;
    if (surf(s, &t) != 0 || !dev->mono || (bg == GFX_NONE && (dev->flags & RG_DEV_NO_MONO_TRANSPARENT)))
        return 0;
    aim(&t, r);                                 /* (the picture whole at (x, y), clipped to r: what gfx.c wants) */
    dev->mono(x, y, w, h, bits, (int)stride, fg, bg == GFX_NONE ? 0 : bg, bg == GFX_NONE ? RG_MONO_TRANSPARENT : 0);
    return 1;
}

static void r_sync(const struct gfx_surface *s)
{
    (void)s;
    if (dev && dev->sync)
        dev->sync();
}

const struct gfx_dev rgdesk_dev = { r_fill, r_copy, r_mono, r_sync };

#ifndef RGDESK_HOST_TEST
static const struct gfx_mod *mod;

int rgdesk_up(void *f, u32 phys, u32 pitch, u32 bpp, u32 width, u32 height)
{
    struct gfx_attach a;
    const rg_device *d;
    rgdesk_down();
    if (!(mod = kmod_ops(KMOD_GFX)) || mod->size < sizeof *mod || !mod->attach) {
        if (!kmod_gfx_over())                   /* (a mode set before the pack's graphics turn: said, not waited
                                                   for, a mode set's context may be a trap's; the next one attaches) */
            kprintf("GLOS-DISPLAY 2d not yet: the drivers' pack not read, the CPU draws until the next mode set\n");
        mod = 0;
        return 0;
    }
    memset(&a, 0, sizeof a);
    a.size = sizeof a;
    a.phys = phys, a.fb = f, a.pitch = pitch, a.width = width, a.height = height, a.bpp = bpp;
    if (!(d = mod->attach(&a))) {
        kprintf("GLOS-DISPLAY 2d attach refused: the CPU draws\n");
        mod = 0;                                /* (nothing attached: nothing to detach) */
        return 0;
    }
    rgdesk_use(d, f, pitch * height);
    kprintf("GLOS-DISPLAY 2d engine=%s (a loadable module's, rgdesk)\n", d->name ? d->name : "?");
    return 1;
}

void rgdesk_down(void)
{
    if (dev && dev->sync)
        dev->sync();
    if (mod && mod->detach)
        mod->detach();
    rgdesk_use(0, 0, 0);
}
#endif
