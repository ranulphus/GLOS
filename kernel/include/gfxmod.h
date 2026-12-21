/* A card family's 2D as a loadable driver (docs/v1/desktop-2d-plan.md; loadable-drivers-plan.md K5): a KMOD_GFX
 * module's ops, and the adapter that draws the desktop through it (kernel/gfx/rgdesk.c). */
#ifndef GFXMOD_H
#define GFXMOD_H

#include "glos/gfx.h"
#include "rg/device.h"
#include "types.h"

/* A family whose engine can't leave a mono picture's clear bits alone (the ViRGE's transparent expansion, broken by
   X.org's account): its rg_device.flags say so, and the CPU draws those (DOS-GL's HAL, 2026-12-16). */
#ifndef RG_DEV_NO_MONO_TRANSPARENT
#define RG_DEV_NO_MONO_TRANSPARENT 2u
#endif

/* The desktop's screen as GLOS has it set: what a family's attach is given (no BIOS, no mode set, no PCI writes:
   the mode is GLOS's, the card already found). */
struct gfx_attach {
    u32 size;                                   /* sizeof (struct gfx_attach): grows at its end */
    u32 phys;                                   /* the framebuffer's physical address */
    void *fb;                                   /* ... mapped in the kernel */
    u32 pitch, width, height, bpp;              /* bpp 8, 15, 16, 24 or 32 */
    u32 vram_bytes;                             /* the card's memory, as GLOS measured it (0: the family's own) */
};

/* A KMOD_GFX module's ops (struct kmod's ops): its start, in kmod's thread at the start, says by PCI ids alone
   whether its family's card is the PC's (0) and stays linked; attach then puts its 2D on the screen. */
struct hal_timing;
struct gfx_mod {
    u32 size;                                   /* sizeof (struct gfx_mod) */
    const rg_device *(*attach)(const struct gfx_attach *screen);   /* the family's device set up there, or 0 */
    void (*detach)(void);                       /* the screen gone (a mode change, GLOS's exit): its engine idle */
    /* What the family's engine takes of a surface (0: anything; the hooks can't refuse one themselves, so rgdesk
       keeps to these): its first byte's physical address a multiple of align (rgdesk moves a surface's start back
       by whole pixels to it, its x coordinates moved on by as many); its pitch a multiple of pitch_mult and at most
       pitch_max; every coordinate, so moved, below coord_max. */
    u32 align, pitch_mult, pitch_max, coord_max;
    /* (2026-12-18, the Permedia 2: its widths are TI's table's, not a multiple) 1 if the engine takes a surface of
       pitch_bytes at bpp (8, 15, 16, 24, 32); 0 (the pointer): pitch_mult's and pitch_max's rule alone. A module
       built with the struct before this field leaves it out (its size says so). */
    int (*pitch_ok)(u32 pitch_bytes, u32 bpp);
    /* (2026-12-19, the SiS 6326) The depths the family's engine draws a desktop at, a bit each (1u << (bpp / 8)): GLOS
       lists a BIOS's 24-bit modes for the desktop only where the linked family's has 24 (rgdesk_takes). 0, or a
       module built before this field (its size says so): 8, 16 and 32. */
    u32 depths;
    /* (2026-12-21, K5's first own modes: the Permedia 2, whose BIOS has no linear mode) GLOS's own mode set by the
       family's code from text mode, no BIOS call (own.c's F_PM2): own_check t at bpp with lines pitch_px wide (0, or
       -1 with *why); own_set the same, *pclk_khz the clock it gave; own_width the CRTC's line width for px pixels;
       own_fb the screen's physical address after a set (offset 0 there); own_start the display start, in bytes;
       own_max_khz its largest pixel clock. 0 (or a module built before these fields: its size says so): none. */
    int (*own_check)(const struct hal_timing *t, u32 bpp, u32 pitch_px, const char **why);
    int (*own_set)(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 *pclk_khz, const char **why);
    u32 (*own_width)(u32 px);
    u32 (*own_fb)(void);
    void (*own_start)(u32 off);
    u32 own_max_khz;
    void (*own_text)(void);                     /* back to text before the BIOS's mode 3 (pm2_text_mode_ex(0)) */
};

/* The adapter (rgdesk.c): struct gfx_dev over an attached rg_device. */
extern const struct gfx_dev rgdesk_dev;
/* The device that draws the screen whose framebuffer is fb (fb_bytes long, at physical address phys), within the
   limits mod gives (0: none): pixels outside it are drawn by the CPU. rgdesk_up's, and a host test's. dev 0: none. */
void rgdesk_use(const rg_device *dev, void *fb, u32 phys, u32 fb_bytes, const struct gfx_mod *mod);
/* display.c, a desktop's mode set (when the Matrox's engine isn't the card's): the linked family's module attached to
   this screen. 1: rgdesk_dev draws there; 0: the CPU alone. */
int rgdesk_up(void *fb, u32 phys, u32 pitch, u32 bpp, u32 width, u32 height);
void rgdesk_down(void);                         /* the screen gone: detached */
void rgdesk_lend(u32 app);                      /* (W2 G6) the engine windowed GL's claimant's: every op refused (any
                                                   context); 0 is rgdesk_unlend's */
u32 rgdesk_lent(void);
void rgdesk_lent_sync(void);                    /* ... the engine idle and the module detached (a context that waits) */
void rgdesk_unlend(void);                       /* ... the claim's end, its engine settled: attached again */
int rgdesk_park(void);                          /* a mode set's BIOS calls next: detached, the screen kept (1: was up) */
void rgdesk_unpark(void);                       /* ... no mode after all: attached again to the screen kept */
u32 rgdesk_stat(char *buf, u32 max);            /* glos display's accel line for it; 0: no graphics module linked */
int rgdesk_takes(u32 bpp);                      /* the linked family's engine draws a desktop at bpp (gfx_mod.depths) */
void rgdesk_cursor_image(const u8 *and_mask, const u8 *xor_mask);  /* (2026-12-20) the pointer by its cursor */
int rgdesk_cursor(int on, s32 x, s32 y);        /* ... 1: shown or hidden by it; 0: the desk thread draws it */
int rgdesk_cursor_state(s32 *x, s32 *y, const u8 **and_mask, const u8 **xor_mask);   /* (for shots, VNC) */

#endif
