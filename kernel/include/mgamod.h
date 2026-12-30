/* (K5c, loadable-drivers-plan.md) The Matrox family as a loadable graphics module: what the module (kernel/gfx/mga.c
 * with RetroGPU's Matrox HAL) gives the kernel. mgadisp.h's calls stay the kernel's (kernel/gfx/mgashim.c), each passed
 * on to this table once the module is linked, "no card" before; mga_dev, mga_gpu_card and mga_present_card are the
 * kernel's objects (one each: the drawing code tells a device by its address), their hooks passed on to dev, gpu and
 * present here. The module refers to the kernel's mga_dev by name (kexports) wherever it means the device. */
#ifndef K_MGAMOD_H
#define K_MGAMOD_H

#include "mgadisp.h"

struct gpu_card;
struct present_card;

struct mga_ops {
    u32 size;                                   /* sizeof (struct mga_ops); the card set up by the module's start
                                                   (mga_display_init's work: found, placed, not refused) */
    u32 (*own_max_khz)(void);
    int (*own_mode)(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 ref_khz, u32 *pclk_khz);
    void (*dos_start)(u32 off);
    int (*zoomed)(void);
    void (*zoom_reset)(void);
    int (*own_read)(u32 *pclk_mul, u32 *pclk_div, u32 *htotal, u32 *vtotal, u32 *misc);
    int (*display_up)(u8 *pix, u32 lfb, u32 pitch, u32 bpp, u32 h);
    void (*clocks_config)(void);
    void (*clocks_leave)(void);
    const char *(*clocks_now)(void);
    int (*engine_quiet)(void);
    void (*display_down)(void);
    int (*display_on)(void);
    void (*display_sync)(void);
    void (*cursor_image)(const u8 *and_mask, const u8 *xor_mask);
    int (*cursor)(int on, s32 x, s32 y);
    int (*cursor_state)(s32 *x, s32 *y, const u8 **and_mask, const u8 **xor_mask);
    void *(*store_alloc)(u32 bytes);
    int (*store_free)(void *p);
    const struct gfx_dev *(*store_dev)(const void *p);
    void (*store_limit)(u32 bytes);
    const mga_card_info *(*card)(void);
    int (*desktop_card)(void);
    u32 (*regs_phys)(void);
    void (*engine_lend)(u32 app);
    u32 (*engine_lent)(void);
    int (*handover)(int kernel, int reset, int from_app);
    u32 (*display_stat)(char *buf, u32 max);
    int (*text_clock)(u32 khz, u8 misc, u32 ref_khz, u32 *got);
    int (*is)(u32 bus, u32 dev, u32 fn);
    int (*app_vram)(u32 id, u32 min, u32 max, u32 align, u32 *off, u32 *bytes);
    u32 (*app_vram_free)(u32 id, u32 off);
    int (*app_block)(u32 id, u32 off, u32 len, u32 *start, u32 *bytes);
    void (*app_gone)(u32 id);
    void *(*vram_ptr)(u32 off);
    int (*scanout)(u32 off, u32 pitch);
    u32 (*scanout_phys)(void);
    void (*mode_begin)(void);
    void (*mode_end)(u32 pitch, s32 org_x, s32 org_y);
    u32 (*vram_size)(void);
    int (*app_next)(u32 id, u32 from, u32 *start, u32 *bytes);
    const struct gfx_dev *dev;                  /* the engine's hooks behind the kernel's mga_dev */
    const struct gpu_card *gpu;                 /* ... behind mga_gpu_card */
    const struct present_card *present;         /* ... behind mga_present_card */
};

/* kmod.c's runner, the graphics turn's module linked: the Matrox's table taken (the module's gfx_mod mga), the
   calls it missed made (config.c's mga_clocks_config, display_vram_limit's mga_store_limit, asked before it came) */
void mga_shim_attach(void);

#endif
