/* (K5c, loadable-drivers-plan.md) The Matrox's calls as the kernel has them (mgadisp.h), the family's code in its
 * graphics module (kernel/gfx/mga.c with RetroGPU's Matrox HAL; mgamod.h's table): each passed on once the module is
 * linked (mga_shim_attach, kmod.c's runner), "no card" before it and on a PC whose card isn't a Matrox. mga_dev,
 * mga_gpu_card and mga_present_card are the kernel's own objects, one each (the drawing code tells a device by its
 * address: the module's mga.c names the kernel's mga_dev), their hooks passed on to the module's. */
#include "glos/bootinfo.h"
#include "gfxmod.h"
#include "gpucard.h"
#include "kprintf.h"
#include "kmod.h"
#include "mgamod.h"
#include "present.h"

static const struct mga_ops *mops;              /* the module's table, once linked (written last: read whole) */
static u8 clocks_asked, limit_asked;            /* (calls made before it came: made again at mga_shim_attach) */
static u32 limit_bytes;
static const struct bootinfo *boot;             /* (mga_display_init's: [display] accel = off, for the stat's line) */
/* The pointer's shape (64 x 64 AND and XOR masks, wm_pointer_masks), kept: the desktop gives it once at its start,
   which may come before the module (desk-*-g400's cursor: no hardware pointer); given to the module when it comes. */
static u8 cur_and[512], cur_xor[512], cur_have;

void mga_shim_attach(void)
{
    const struct gfx_mod *g = kmod_ops(KMOD_GFX);
    if (mops || !g || g->size < __builtin_offsetof(struct gfx_mod, mga) + sizeof g->mga || !g->mga
        || g->mga->size < sizeof *mops)
        return;
    mops = g->mga;
    if (cur_have)
        mops->cursor_image(cur_and, cur_xor);
    if (limit_asked)
        mops->store_limit(limit_bytes);
    if (clocks_asked)
        mops->clocks_config();
}

/* (main.c, at the start: before the drivers' pack. The module's start does its work: mga.c's mga_display_init) */
void mga_display_init(const struct bootinfo *bi) { boot = bi; }

u32 mga_own_max_khz(void) { return mops ? mops->own_max_khz() : 0; }
int mga_own_mode(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 ref_khz, u32 *pclk_khz)
{
    return mops ? mops->own_mode(t, bpp, pitch_px, zoom, ref_khz, pclk_khz) : -1;
}
void mga_dos_start(u32 off)
{
    if (mops)
        mops->dos_start(off);
}
int mga_zoomed(void) { return mops ? mops->zoomed() : 0; }
void mga_zoom_reset(void)
{
    if (mops)
        mops->zoom_reset();
}
int mga_own_read(u32 *pclk_mul, u32 *pclk_div, u32 *htotal, u32 *vtotal, u32 *misc)
{
    return mops ? mops->own_read(pclk_mul, pclk_div, htotal, vtotal, misc) : -1;
}
int mga_display_up(u8 *pix, u32 lfb, u32 pitch, u32 bpp, u32 h)
{
    return mops ? mops->display_up(pix, lfb, pitch, bpp, h) : 0;
}
void mga_clocks_config(void)
{
    if (mops)
        mops->clocks_config();
    else
        clocks_asked = 1;
}
void mga_clocks_leave(void)
{
    if (mops)
        mops->clocks_leave();
}
const char *mga_clocks_now(void) { return mops ? mops->clocks_now() : 0; }
int mga_engine_quiet(void) { return mops ? mops->engine_quiet() : 0; }
void mga_display_down(void)
{
    if (mops)
        mops->display_down();
}
int mga_display_on(void) { return mops ? mops->display_on() : 0; }
void mga_display_sync(void)
{
    if (mops)
        mops->display_sync();
}
void mga_cursor_image(const u8 *and_mask, const u8 *xor_mask)
{
    u32 i;
    for (i = 0; i < sizeof cur_and; i++)
        cur_and[i] = and_mask[i], cur_xor[i] = xor_mask[i];
    cur_have = 1;
    if (mops)
        mops->cursor_image(and_mask, xor_mask);
}
int mga_cursor(int on, s32 x, s32 y) { return mops ? mops->cursor(on, x, y) : 0; }
int mga_cursor_state(s32 *x, s32 *y, const u8 **and_mask, const u8 **xor_mask)
{
    return mops ? mops->cursor_state(x, y, and_mask, xor_mask) : 0;
}
void *mga_store_alloc(u32 bytes) { return mops ? mops->store_alloc(bytes) : 0; }
int mga_store_free(void *p) { return mops ? mops->store_free(p) : 0; }
const struct gfx_dev *mga_store_dev(const void *p) { return mops ? mops->store_dev(p) : 0; }
void mga_store_limit(u32 bytes)
{
    limit_bytes = bytes, limit_asked = 1;
    if (mops)
        mops->store_limit(bytes);
}
const mga_card_info *mga_card(void) { return mops ? mops->card() : 0; }
int mga_desktop_card(void) { return mops ? mops->desktop_card() : 0; }
u32 mga_regs_phys(void) { return mops ? mops->regs_phys() : 0; }
void mga_engine_lend(u32 app)
{
    if (mops)
        mops->engine_lend(app);
}
u32 mga_engine_lent(void) { return mops ? mops->engine_lent() : 0; }
int mga_handover(int kernel, int reset, int from_app) { return mops ? mops->handover(kernel, reset, from_app) : 0; }
/* (with no Matrox module: mga.c's lines for a PC without a Matrox it drives, as before K5c) */
u32 mga_display_stat(char *buf, u32 max)
{
    u32 n;
    if (mops)
        return mops->display_stat(buf, max);
    if (boot && (boot->display_flags & BI_DISPLAY_NOACCEL))
        return (u32)ksnprintf(buf, max, "accel off (GLOS.CFG)\n");
    n = rgdesk_stat(buf, max);                  /* (K5: a loadable family's engine, if one is linked) */
    /* (12-31, p4cuda's 7600 GT: "no Matrox card" read as if a Matrox were wanted, since K5 any family's module may
       draw; none here claimed the card) */
    return n ? n : (u32)ksnprintf(buf, max, "accel none (no 2D driver for this card: the CPU draws)\n");
}
int mga_text_clock(u32 khz, u8 misc, u32 ref_khz, u32 *got) { return mops ? mops->text_clock(khz, misc, ref_khz, got) : -1; }
int mga_is(u32 bus, u32 dev, u32 fn) { return mops ? mops->is(bus, dev, fn) : 0; }
int mga_app_vram(u32 id, u32 min, u32 max, u32 align, u32 *off, u32 *bytes)
{
    return mops ? mops->app_vram(id, min, max, align, off, bytes) : -1;
}
u32 mga_app_vram_free(u32 id, u32 off) { return mops ? mops->app_vram_free(id, off) : 0; }
int mga_app_block(u32 id, u32 off, u32 len, u32 *start, u32 *bytes)
{
    return mops ? mops->app_block(id, off, len, start, bytes) : 0;
}
void mga_app_gone(u32 id)
{
    if (mops)
        mops->app_gone(id);
}
void *mga_vram_ptr(u32 off) { return mops ? mops->vram_ptr(off) : 0; }
int mga_scanout(u32 off, u32 pitch) { return mops ? mops->scanout(off, pitch) : 0; }
u32 mga_scanout_phys(void) { return mops ? mops->scanout_phys() : 0; }
void mga_mode_begin(void)
{
    if (mops)
        mops->mode_begin();
}
void mga_mode_end(u32 pitch, s32 org_x, s32 org_y)
{
    if (mops)
        mops->mode_end(pitch, org_x, org_y);
}
u32 mga_vram_size(void) { return mops ? mops->vram_size() : 0; }
int mga_app_next(u32 id, u32 from, u32 *start, u32 *bytes) { return mops ? mops->app_next(id, from, start, bytes) : 0; }

/* ---- the kernel's objects, their hooks the module's */

static int dev_fill(struct gfx_surface *s, const struct gfx_rect *r, unsigned px)
{
    return mops ? mops->dev->fill(s, r, px) : 0;
}
static int dev_copy(struct gfx_surface *d, const struct gfx_rect *r, const struct gfx_surface *s, int sx, int sy)
{
    return mops ? mops->dev->copy(d, r, s, sx, sy) : 0;
}
static int dev_mono(struct gfx_surface *s, const struct gfx_rect *r, int x, int y, const unsigned char *bits, int w,
                    int h, unsigned stride, unsigned fg, unsigned bg)
{
    return mops ? mops->dev->mono(s, r, x, y, bits, w, h, stride, fg, bg) : 0;
}
static void dev_sync(const struct gfx_surface *s)
{
    if (mops)
        mops->dev->sync(s);
}
const struct gfx_dev mga_dev = { dev_fill, dev_copy, dev_mono, dev_sync };

static const struct gpu_card_info *gc_info(void) { return mops ? mops->gpu->info() : 0; }
static int gc_desktop(void) { return mops ? mops->gpu->desktop() : 0; }
static int gc_handover(int kernel, int reset, int from_app) { return mops ? mops->gpu->handover(kernel, reset, from_app) : 0; }
static int gc_vram(u32 id, u32 min, u32 max, u32 align, int screen, u32 *off, u32 *bytes)
{
    return mops ? mops->gpu->vram(id, min, max, align, screen, off, bytes) : -1;
}
static u32 gc_vram_free(u32 id, u32 off) { return mops ? mops->gpu->vram_free(id, off) : 0; }
static int gc_block(u32 id, u32 off, u32 len, u32 *start, u32 *bytes)
{
    return mops ? mops->gpu->block(id, off, len, start, bytes) : 0;
}
static int gc_next(u32 id, u32 from, u32 *start, u32 *bytes) { return mops ? mops->gpu->next(id, from, start, bytes) : 0; }
static void gc_gone(u32 id)
{
    if (mops)
        mops->gpu->gone(id);
}
static u32 gc_vram_size(void) { return mops ? mops->gpu->vram_size() : 0; }
const struct gpu_card mga_gpu_card = { gc_info, gc_desktop, gc_handover, gc_vram, gc_vram_free, gc_block, gc_next,
                                       gc_gone, gc_vram_size, 0, 0 };

static int pc_up(void) { return mops ? mops->present->up() : 0; }
static int pc_desk(void) { return mops ? mops->present->desk() : 0; }
static void pc_surface(u32 *offset)
{
    if (mops)
        mops->present->surface(offset);
    else
        *offset = 0;
}
static u32 pc_taken(void) { return mops ? mops->present->taken() : 0; }
static int pc_block(u32 app, u32 off, u32 len) { return mops ? mops->present->block(app, off, len) : 0; }
static void *pc_ptr(u32 off) { return mops ? mops->present->ptr(off) : 0; }
static void pc_lend(u32 app)
{
    if (mops)
        mops->present->lend(app);
}
static u32 pc_lent(void) { return mops ? mops->present->lent() : 0; }
const struct present_card mga_present_card = { pc_up, pc_desk, pc_surface, pc_taken, pc_block, pc_ptr, 0x102B, 0x4000,
                                               pc_lend, pc_lent, 1 };
