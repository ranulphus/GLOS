/* The Matrox card's drawing engine under the desktop (kernel/gfx/mga.c;
 * docs/milestones-m7.md step C). */
#ifndef K_MGADISP_H
#define K_MGADISP_H
#include "gfx.h"

struct bootinfo;

void mga_display_init(const struct bootinfo *bi);       /* the card on the PCI bus, unless [display] accel = off */
struct hal_timing;
u32 mga_own_max_khz(void);                      /* (display modes M3) the card takes modes GLOS times: its most pixel
                                                   clock (kHz), or 0 */
int mga_own_mode(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 ref_khz, u32 *pclk_khz);
void mga_dos_start(u32 off);
int mga_zoomed(void);                           /* (M7) a zoom of GLOS's is on the card */
void mga_zoom_reset(void);                      /* (M7) ... off again, after a mode set of the BIOS's */                    /* (display modes M7) a DPMI program's own mode: the CRTC's start */
                                                /* ... one set (after a BIOS mode of that depth): 0, or -1 (said) */
int mga_own_read(u32 *pclk_mul, u32 *pclk_div, u32 *htotal, u32 *vtotal, u32 *misc);    /* the BIOS's mode's PLL
                                                   (Fo = Fref x mul / div) and totals, MISC: the reference's measure */
int mga_display_up(u8 *pix, u32 lfb, u32 pitch, u32 bpp, u32 h);   /* the VM thread, after the desktop's mode set (pix:
                                                   the screen's pixels): 1 if the engine is up on that framebuffer (the
                                                   card's), and the screen's surface may have mga_dev; 0 if not */
void mga_clocks_config(void);                   /* a G400's clocks raised to Matrox's own, once the settings are read
                                                   ([display] clocks; nothing may be drawing) ... */
void mga_clocks_leave(void);                    /* ... and the BIOS's back as GLOS leaves */
const char *mga_clocks_now(void);               /* "fast" or "bios"; 0: no G400 */
int mga_engine_quiet(void);                     /* (N6g.6c) the engine idle before AGP goes off: 0, -1 reset */
void mga_display_down(void);                    /* drained and let go of: a session has the screen, or no desktop */
int mga_display_on(void);
void mga_display_sync(void);                    /* the engine finished: the CPU may read the screen */
void mga_cursor_image(const u8 *and_mask, const u8 *xor_mask);  /* the pointer's (64 x 64 AND/XOR, wm_pointer_masks) */
int mga_cursor(int on, s32 x, s32 y);           /* the hardware cursor shown (or not) there: 1, or 0 if the card
                                                   can't (no engine up), and the pointer is software's */
int mga_cursor_state(s32 *x, s32 *y, const u8 **and_mask, const u8 **xor_mask);   /* 1 while it shows */
void *mga_store_alloc(u32 bytes);               /* VRAM for the desktop's windows' pixels (64-byte aligned), or NULL */
int mga_store_free(void *p);                    /* 1 if p was such */
const struct gfx_dev *mga_store_dev(const void *p);     /* mga_dev for such pixels, else NULL */
void mga_store_limit(u32 bytes);                /* at most this much of VRAM for them (0: no limit) */
extern const struct gfx_dev mga_dev;

/* For the GPU lock (gpu.c) and apps (M8). */
typedef struct {
    u32 device, revision, vram, bpp, fb_phys, regs_phys, option, subsys;
} mga_card_info;
const mga_card_info *mga_card(void);            /* the card while its engine draws the desktop, else NULL */
int mga_desktop_card(void);                     /* the desktop's last mode was on the card (a session may have it now) */
u32 mga_regs_phys(void);
void mga_engine_lend(u32 app);                  /* (W1b) app's windowed GL has the engine: the desktop the CPU's (0:
                                                   the engine's again, through the lock's next handover) */
u32 mga_engine_lent(void);
int mga_handover(int kernel, int reset, int from_app);  /* the engine changes hands: drained (reset: reset first);
                                                   kernel: the kernel's HAL resynchronised; from_app: an app had it,
                                                   its ring and WARPs settled (W1b). -1 if it had hung (reset) */
u32 mga_display_stat(char *buf, u32 max);       /* glos display: a line */
/* (M10) The pixel PLL's set C at khz and MISC (misc: select 3, the syncs' polarities), in VGA mode: a text mode at
   a monitor's own timing. The clock made in got. 0, or -1. */
int mga_text_clock(u32 khz, u8 misc, u32 ref_khz, u32 *got);
int mga_is(u32 bus, u32 dev, u32 fn);   /* 1 if that PCI function is the Matrox card GLOS's engine drives */


/* Apps' blocks of VRAM (M8 step C), at the same offsets for their lives: kept in the system's memory while the
   card is another's (mga_display_down) and put back after (mga_display_up), or the app is ended. */
int mga_app_vram(u32 id, u32 min, u32 max, u32 align, u32 *off, u32 *bytes);   /* from the top: 0, or -1 */
u32 mga_app_vram_free(u32 id, u32 off);         /* its size, or 0 if it was no block of the app's */
int mga_app_block(u32 id, u32 off, u32 len, u32 *start, u32 *bytes);   /* [off, off + len) in a block of the app's:
                                                   1 (and the block), or 0 */
void mga_app_gone(u32 id);
void *mga_vram_ptr(u32 off);                    /* the kernel's address of a VRAM offset */
#define MGA_SCAN_SCREEN 0xFFFFFFFFu
int mga_scanout(u32 off, u32 pitch);            /* the display begins at this offset (a block with the screen's row
                                                   length), or MGA_SCAN_SCREEN: the screen's own again; 1 if so */
u32 mga_scanout_phys(void);                     /* the first pixel shown while it is on a block; else 0 */
void mga_mode_begin(void);                      /* the BIOS is about to set the card's mode again, its memory kept ... */
void mga_mode_end(u32 pitch, s32 org_x, s32 org_y);     /* ... and has: the CRTC's row length now, and the desktop's
                                                   point at the display's corner */
u32 mga_vram_size(void);
int mga_app_next(u32 id, u32 from, u32 *start, u32 *bytes);    /* the app's first block at or after from: 1, or 0 */

#endif
