/* The desktop's 2D on any card family (docs/v1/desktop-2d-plan.md): gfx.h's struct gfx_dev over RetroGPU's
 * rg_device, a family's 2D attached to GLOS's screen by its loadable module (gfxmod.h).
 *
 * gfx.c calls a hook with the rectangle already cut to the clip and to the surfaces; a hook that draws returns 1,
 * one that can't returns 0 and the software draws (gfx.h). So: a surface is the device's when its pixels lie in the
 * framebuffer this module was given (its offset there is the rg_surface's), any other surface is memory; fills,
 * copies within the device (copy, or copy_from between two of its surfaces), copies from memory (image) and 1-bit
 * pictures (mono, RG_MONO_TRANSPARENT for GFX_NONE's clear bits) go to the engine, each with the target set and the
 * clip the rectangle; anything else returns 0. sync waits for the engine. The module's limits (gfx_mod's align,
 * pitch_mult, pitch_max, coord_max): a surface's start moved back by whole pixels to the alignment, its x
 * coordinates moved on by as many (always possible: 1, 2, 3 or 4 bytes a pixel against a power of two); a pitch
 * or a coordinate past the rest, the CPU's. */
#include <stddef.h>
#include <string.h>

#include "gfxmod.h"

#ifndef RGDESK_HOST_TEST
#include "io.h"
#include "kmod.h"
#include "kprintf.h"
#include "sched.h"
#include "timer.h"
#endif

static const rg_device *dev;
static u8 *fb;
static u32 fb_phys, fb_bytes;
static u32 l_align, l_pmult, l_pmax, l_coord;   /* the module's limits (0: none) */
static int (*l_pitch_ok)(u32 pitch_bytes, u32 bpp);     /* (2026-12-18) its own pitch rule (0: none) */
static volatile u32 lent;                       /* (W2 G6) the engine lent to windowed GL's claimant (its app's id): the
                                                   CPU draws the desktop from the claim's start to its end */

void rgdesk_use(const rg_device *d, void *f, u32 phys, u32 bytes, const struct gfx_mod *m)
{
    dev = d, fb = f, fb_phys = phys, fb_bytes = bytes;
    l_align = l_pmult = l_pmax = l_coord = 0;
    l_pitch_ok = 0;
    if (m && m->size >= offsetof(struct gfx_mod, pitch_ok))    /* (K5's struct: the four limits) */
        l_align = m->align, l_pmult = m->pitch_mult, l_pmax = m->pitch_max, l_coord = m->coord_max;
    if (m && m->size >= sizeof *m)
        l_pitch_ok = m->pitch_ok;
}

static int bpp_of(const struct gfx_surface *s)
{
    return s->fmt.bpp == 16 && s->fmt.gsize == 5 ? 15 : s->fmt.bpp;
}

/* s's rg_surface, if its pixels are the device's and the engine takes its pitch: 0, *dx the pixels its start was
   moved back by to the module's alignment (its x coordinates' move); -1 (memory, or a device's of no use here) */
static int surf(const struct gfx_surface *s, rg_surface *r, int *dx)
{
    const u8 *p = s->pix;
    u32 off, b, k = 0;
    if (!dev || lent || !fb || p < fb || p >= fb + fb_bytes
        || (s->fmt.bpp != 8 && s->fmt.bpp != 16 && s->fmt.bpp != 24 && s->fmt.bpp != 32))
        return -1;
    if ((l_pmult && s->pitch % l_pmult) || (l_pmax && s->pitch > l_pmax)
        || (l_pitch_ok && !l_pitch_ok(s->pitch, (u32)bpp_of(s))))
        return -1;
    off = (u32)(p - fb);
    b = s->fmt.bpp / 8u;
    while (l_align && (fb_phys + off) % l_align) {
        if (off < b || ++k > l_align)           /* (before the screen's first pixel: the screen itself unaligned) */
            return -1;
        off -= b;
    }
    r->off = off;
    r->pitch_bytes = (int)s->pitch;
    r->bpp = bpp_of(s);
    r->width = s->w + (int)k;
    r->height = s->h;
    *dx = (int)k;
    return 0;
}

/* The engine takes a rectangle at (x, y), w by h, of a surface so moved: 1 */
static int fits(int x, int y, int w, int h)
{
    return !l_coord || (x >= 0 && y >= 0 && (u32)x + (u32)w <= l_coord && (u32)y + (u32)h <= l_coord);
}

static void aim(const rg_surface *t, const struct gfx_rect *r, int dx)
{
    dev->target(t);
    dev->clip(r->x + dx, r->y, r->x + dx + r->w, r->y + r->h);
}

static int r_fill_now(struct gfx_surface *s, const struct gfx_rect *r, unsigned px)
{
    rg_surface t;
    int dx;
    if (surf(s, &t, &dx) != 0 || !dev->fill || !fits(r->x + dx, r->y, r->w, r->h))
        return 0;
    aim(&t, r, dx);
    dev->fill(r->x + dx, r->y, r->w, r->h, px);
    return 1;
}

static int r_copy_now(struct gfx_surface *d, const struct gfx_rect *r, const struct gfx_surface *s, int sx, int sy)
{
    rg_surface t, f;
    int dx, fdx;
    if (surf(d, &t, &dx) != 0 || !fits(r->x + dx, r->y, r->w, r->h))
        return 0;
    if (surf(s, &f, &fdx) != 0) {               /* (from memory: its pixels in the screen's format) */
        if (!dev->image || memcmp(&s->fmt, &d->fmt, sizeof s->fmt))   /* (the same pixels, fields and all) */
            return 0;
        if ((dev->flags & RG_DEV_IMAGE_SCREEN_ONLY)     /* (2026-12-18, the Radeon's: image() into the attached
                                                   screen alone, which every surface of surf()'s is inside, fb_bytes
                                                   the screen's; kept so, should that ever change) */
            && t.off + (u32)t.pitch_bytes * (u32)(r->y + r->h) > fb_bytes)
            return 0;
        aim(&t, r, dx);
        dev->image(r->x + dx, r->y, r->w, r->h, s->pix + (u32)sy * s->pitch + (u32)sx * (s->fmt.bpp / 8u),
                   (int)s->pitch);
        return 1;
    }
    if (f.bpp != t.bpp || !fits(sx + fdx, sy, r->w, r->h))
        return 0;
    if (f.off == t.off && f.pitch_bytes == t.pitch_bytes) {   /* (one surface of the engine's, each its own move) */
        if (!dev->copy)
            return 0;
        aim(&t, r, dx);
        dev->copy(sx + fdx, sy, r->x + dx, r->y, r->w, r->h);
        return 1;
    }
    if (!dev->copy_from)
        return 0;
    aim(&t, r, dx);
    dev->copy_from(&f, sx + fdx, sy, r->x + dx, r->y, r->w, r->h);
    return 1;
}

static int r_mono_now(struct gfx_surface *s, const struct gfx_rect *r, int x, int y, const unsigned char *bits, int w, int h,
                  unsigned stride, unsigned fg, unsigned bg)
{
    rg_surface t;
    int dx;
    if (surf(s, &t, &dx) != 0 || !dev->mono || (bg == GFX_NONE && (dev->flags & RG_DEV_NO_MONO_TRANSPARENT))
        || !fits(r->x + dx, r->y, r->w, r->h) || !fits(x + dx, y, w, h))
        return 0;
    aim(&t, r, dx);                             /* (the picture whole at (x, y), clipped to r: what gfx.c wants) */
    dev->mono(x + dx, y, w, h, bits, (int)stride, fg, bg == GFX_NONE ? 0 : bg, bg == GFX_NONE ? RG_MONO_TRANSPARENT : 0);
    return 1;
}

static void r_sync_now(const struct gfx_surface *s)
{
    (void)s;
    if (dev && !lent && dev->sync)
        dev->sync();
}

/* (2026-12-19, termfull on the ViRGE: the desk thread's wm_compose in r_copy faulted on the s3 module's registers,
   which a session's rgdesk_down on the system VM's thread had just unmapped) Each op counted in and out; a detach
   refuses new ones and waits for those under way (detach_now), so the module is never let go under a draw. An op
   refused draws by the CPU (0), as with no device. */
static volatile u32 in_op;
static volatile u8 going;
#ifndef RGDESK_HOST_TEST
static u8 cur_and[512], cur_xor[512];         /* (2026-12-20) the hardware cursor's image and state: below */
static u8 cur_have, cur_loaded, cur_shown;
static s32 cur_x, cur_y;
#endif

static int op_in(void)
{
#ifndef RGDESK_HOST_TEST
    u32 f = irq_save();
#endif
    int ok = !going;
    if (ok)
        in_op++;
#ifndef RGDESK_HOST_TEST
    irq_restore(f);
#endif
    return ok;
}

static void op_out(void)
{
#ifndef RGDESK_HOST_TEST
    u32 f = irq_save();
#endif
    in_op--;
#ifndef RGDESK_HOST_TEST
    irq_restore(f);
#endif
}

static int r_fill(struct gfx_surface *s, const struct gfx_rect *r, unsigned px)
{
    int k;
    if (!op_in())
        return 0;
    k = r_fill_now(s, r, px);
    op_out();
    return k;
}

static int r_copy(struct gfx_surface *d, const struct gfx_rect *r, const struct gfx_surface *s, int sx, int sy)
{
    int k;
    if (!op_in())
        return 0;
    k = r_copy_now(d, r, s, sx, sy);
    op_out();
    return k;
}

static int r_mono(struct gfx_surface *s, const struct gfx_rect *r, int x, int y, const unsigned char *bits, int w, int h,
                  unsigned stride, unsigned fg, unsigned bg)
{
    int k;
    if (!op_in())
        return 0;
    k = r_mono_now(s, r, x, y, bits, w, h, stride, fg, bg);
    op_out();
    return k;
}

static void r_sync(const struct gfx_surface *s)
{
    if (!op_in())
        return;
    r_sync_now(s);
    op_out();
}

const struct gfx_dev rgdesk_dev = { r_fill, r_copy, r_mono, r_sync };

#ifndef RGDESK_HOST_TEST
static const struct gfx_mod *mod;
static struct { void *f; u32 phys, pitch, bpp, width, height; u8 valid; } last;    /* (W2 G6) the screen asked for */

/* (2026-12-20, athlon64's X1650 hung whole at a windowed GLQuake's kill on the lend step's test kernel) The module
   kept attached through a claim: synced at its start (rgdesk_lent_sync), its 2D refused since, so nothing of its own
   is queued. Its engine was the claimant's meanwhile, settled (or found stuck) by the claim's release: detach_now
   doesn't sync it then (a_sync's radeon_sync writes the 2D cache flush, and a write behind a stuck FIFO can hang the
   bus), and the attach again refuses a busy engine as ever. */
static u32 kept;

static void detach_now(void)
{
    u32 f = irq_save(), t0 = timer_ticks();
    going = 1;                                  /* (no op begins from here: rgdesk_dev's op_in) */
    while (in_op && timer_ticks() - t0 < 1024) {        /* (the ones under way end: a draw is short) */
        irq_restore(f);
        thread_sleep_until(timer_ticks() + 1);
        f = irq_save();
    }
    irq_restore(f);
    if (in_op)
        kprintf("GLOS-WARN rgdesk-detach ops=%u still under way after 1 s\n", in_op);
    if (dev && dev->sync && !kept)              /* (kept through a claim: the claim's settle's, not a sync's) */
        dev->sync();
    kept = 0;
    if (dev && cur_shown && dev->cursor_show)
        dev->cursor_show(0);
    cur_shown = cur_loaded = 0;                 /* (the next attach loads its image again) */
    if (mod && mod->detach)
        mod->detach();
    rgdesk_use(0, 0, 0, 0, 0);
    going = 0;
}

static u8 parked;                               /* (rgdesk_park: let go for a mode set's BIOS calls, last kept) */

int rgdesk_up(void *f, u32 phys, u32 pitch, u32 bpp, u32 width, u32 height)
{
    struct gfx_attach a;
    const rg_device *d;
    last.f = f, last.phys = phys, last.pitch = pitch, last.bpp = bpp, last.width = width, last.height = height;
    last.valid = 1;
    parked = 0;
    detach_now();
    if (lent) {                                 /* (W2 G6: a mode set or a session's end while a claim holds: the CPU
                                                   draws on until the claim's end, rgdesk_unlend) */
        kprintf("GLOS-DISPLAY 2d lent app=%u: the CPU draws until the claim ends\n", lent);
        return 0;
    }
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
    rgdesk_use(d, f, phys, pitch * height, mod);
    kprintf("GLOS-DISPLAY 2d engine=%s (a loadable module's, rgdesk)\n", d->name ? d->name : "?");
    return 1;
}

/* (2026-12-19, the SiS 6326 on the P3) Before a mode set's BIOS calls: the family's 2D let go, so the card is as the
   BIOS left it (the SiS attach opens its register window, SR0B D[6:5] and SR27 D6, and with it open the BIOS's 4F01h
   gave no mode GLOS could use: every mode change from an attached desktop failed no-mode). 1 if one was attached;
   rgdesk_unpark puts it back on the same screen (a mode set that found no mode), else the mode set's rgdesk_up. */
int rgdesk_park(void)
{
    if (!dev || !mod)
        return 0;
    detach_now();
    parked = 1;
    return 1;
}

void rgdesk_unpark(void)
{
    if (parked && last.valid) {
        parked = 0;
        rgdesk_up(last.f, last.phys, last.pitch, last.bpp, last.width, last.height);
    }
}

/* ---- (2026-12-20) the pointer by the family's hardware cursor (the s3's, the Permedia 2's, the Radeon's, the
   SiS's: rg_device's cursor_*), as mga.c's by the Matrox's; the desk thread drew it otherwise, a turn for every move
   and for every present under it (W2's 32-bit window: 9% with the pointer over it). Its image is the module's to
   place: the s3 at the offset given (the card's last KB, which no desktop reaches), the others at their own. Kept
   while the engine is lent to windowed GL (rgdesk_lent_sync): the cursor's hooks never touch the engine. */
void rgdesk_cursor_image(const u8 *and_mask, const u8 *xor_mask)
{
    u32 f = irq_save();
    memcpy(cur_and, and_mask, sizeof cur_and);
    memcpy(cur_xor, xor_mask, sizeof cur_xor);
    cur_have = 1;
    cur_loaded = 0;
    irq_restore(f);
}

int rgdesk_cursor(int on, s32 x, s32 y)
{
    int r = 0, said = 0;
    u32 f;
    if (!op_in())
        return 0;
    f = irq_save();                             /* (the attaches' cursor hooks are called with interrupts off: DOS-GL,
                                                   docs/s3.md "The cursor"; their registers' index and data pairs) */
    if (dev && dev->caps && dev->cursor_load && dev->cursor_show && dev->cursor_move && cur_have) {
        rg_caps c;
        memset(&c, 0, sizeof c);
        dev->caps(&c);
        if (c.cursor && (cur_loaded || (c.vram_bytes >= 2048
                                        && dev->cursor_load((c.vram_bytes - 1024) & ~1023u, cur_and, cur_xor) == 0))) {
            if (!cur_loaded) {
                if (dev->cursor_colours)
                    dev->cursor_colours(0x000000, 0xFFFFFF);
                said = 1;
            }
            cur_loaded = 1;
            if (on && (!cur_shown || x != cur_x || y != cur_y))
                dev->cursor_move(x, y);
            if ((on != 0) != cur_shown)
                dev->cursor_show(on);
            cur_shown = on != 0, cur_x = x, cur_y = y;
            r = 1;
        }
    }
    irq_restore(f);
    if (said && dev)
        kprintf("GLOS-DISPLAY 2d cursor on %s\n", dev->name ? dev->name : "?");
    op_out();
    return r;
}

int rgdesk_cursor_state(s32 *x, s32 *y, const u8 **and_mask, const u8 **xor_mask)
{
    if (!dev || !cur_shown)
        return 0;
    *x = cur_x, *y = cur_y, *and_mask = cur_and, *xor_mask = cur_xor;
    return 1;
}

/* (2026-12-19) The linked family's engine draws a desktop at bpp: its module's depths; one built before the field (or
   saying 0), 8, 16 and 32; no graphics module linked, none (the CPU's depths are display.c's own rule). */
int rgdesk_takes(u32 bpp)
{
    const struct gfx_mod *m = kmod_ops(KMOD_GFX);
    if (!m)
        return 0;
    if (m->size < offsetof(struct gfx_mod, depths) + sizeof m->depths || !m->depths)
        return bpp == 8 || bpp == 16 || bpp == 32;
    return bpp < 64 && ((m->depths >> (bpp / 8)) & 1u);
}

/* glos display's accel line for a loadable family's engine (mga.c's, with no Matrox card): its length; 0, no
   graphics module linked */
u32 rgdesk_stat(char *buf, u32 max)
{
    if (dev && mod)
        return (u32)ksnprintf(buf, max, "accel on %s (a loadable module's, rgdesk)\n", dev->name ? dev->name : "?");
    if (kmod_ops(KMOD_GFX))
        return (u32)ksnprintf(buf, max, "accel idle (a loadable module's: no desktop on its card)\n");
    return 0;
}

void rgdesk_down(void)
{
    last.valid = 0;                             /* (the screen gone: nothing to attach to again at a claim's end) */
    detach_now();
}

/* (W2 G6, DOS-GL's choice of 2026-12-19: lent for the whole claim) The engine lent to windowed GL's claimant from its
   claim's start (rgdesk_lend: any context, interrupts off too: the flag alone, every op refused from then on) to its
   end (rgdesk_unlend: after the claimant's engine was settled, the module attached again on the screen it last had,
   which no mode set or session end could attach meanwhile). rgdesk_lent_sync: its engine idle (the module attached
   for its cursor since 12-20, its 2D refused),
   from a context that may wait, before the claimant's first turn. */
void rgdesk_lend(u32 app) { lent = app; }

u32 rgdesk_lent(void) { return lent; }

static u32 lent_said;                           /* (the claim whose lend was said) */

void rgdesk_lent_sync(void)
{
    /* (2026-12-20) The engine idle; the module stays attached, its 2D refused while lent (surf, r_sync_now), its
       cursor still the pointer: the attaches' cursor hooks write registers and a CPU-written image, never the engine
       or its ring (DOS-GL, the Radeon's, the Permedia 2's, the SiS's), and the image sits in the module's own place,
       outside any block lent. rgdesk_unlend attaches again (the claimant's state over the engine's set-up). */
    if (lent && dev && dev->sync && !kept)
        dev->sync();
    if (lent && dev)
        kept = 1;                               /* (synced once: nothing of the module's queued from here on) */
    if (lent && dev && lent_said != lent) {     /* (2027-01-01: a card with no 2D module's desktop is the CPU's
                                                   all along: nothing to say, DOS-GL's W3 lines on the 7600 GT) */
        lent_said = lent;
        kprintf("GLOS-DISPLAY 2d desktop=cpu app=%u (lent to its windowed GL; the cursor kept)\n", lent);
    }
}

void rgdesk_unlend(void)
{
    u32 was = lent;
    if (!was)
        return;
    lent = 0;
    if (lent_said)                              /* (said only where its lending was: a module's engine) */
        kprintf("GLOS-DISPLAY 2d desktop=engine app=%u (its claim ended)\n", was);
    lent_said = 0;
    if (last.valid)
        rgdesk_up(last.f, last.phys, last.pitch, last.bpp, last.width, last.height);
}
#endif
