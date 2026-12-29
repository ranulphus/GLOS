/* GLOS's own mode setter, whichever family the card is (display modes M8; kernel/gfx/own.c): Matrox's G100-G400
 * (gfx/mga.c, M3) and S3's ViRGE and ViRGE/DX (RetroGPU's hal/src/virge/mode.c). display.c lists, sets and moves
 * modes of GLOS's own timing through these, not through a family's calls. */
#ifndef GLOS_OWN_H
#define GLOS_OWN_H

#include "types.h"
#include "mode/timing.h"

const char *own_family(void);           /* "matrox", "virge", "nv", "radeon", "r128", or 0: none of GLOS's */
u32 own_max_khz(void);                  /* the largest pixel clock at 8 bits, zoom 1 (0: no setter) */
int own_clock_ok(u32 pclk_khz, u32 bpp, u32 zoom);     /* the card's clock makes t's at this depth and zoom */
int own_depth_ok(u32 bpp);              /* the setter takes this depth (the ViRGE: 8 and 16) */
u32 own_pitch_px(u32 w, u32 bpp);
int own_nobase(u32 *fb_phys);
volatile u8 *own_nv_regs(u16 dev);      /* (W3) own.c's BAR0 mapping of that NV card, or 0 */
void own_text(void);                    /* (12-21) a no-base own mode's way back to text, before the BIOS's mode 3 */           /* (12-21) the family's own modes need no BIOS mode (the Permedia 2's): 1 */       /* a framebuffer row for w pixels, as the CRTC counts it */
/* t (the monitor's timing) on the card, over the BIOS's mode of the depth just set: bpp, a row of pitch_px
   pixels, zoom 1 or 2 (a quarter: Matrox's DAC repeats; the ViRGE halves the clock and scans each line twice).
   The clock made in *pclk_khz (the pixel clock t's pixels run at). 0, or -1. */
int own_set(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 *pclk_khz);
/* (a diagnostic, glos display regs) The family's display registers as text: its length, or 0 (none for it). */
u32 own_regs(char *buf, u32 max);
/* (m7-lvds) A laptop's panel the setter drives (the Radeon Mobility's LVDS): its own size and timing, from the
   BIOS, in native; every own mode is scaled to it. 1, or 0 (none). */
int own_panel(struct hal_timing *native);
/* (M10) A text mode at the monitor's timing: the families whose clock GLOS sets in VGA mode (Matrox, the ViRGE: 1);
   the pixel clock set (MISC's select 3 and its syncs' polarities in misc), the clock made in got. 0, or -1. */
int own_text_ok(void);
int own_text_clock(u32 khz, u8 misc, u32 *got);
/* The pixel PLL's reference: Matrox's measured, the ViRGE's 14318, NV's and the Radeon's crystal. */
u32 own_ref_khz(void);
void own_start(u32 off);                /* the display's start, in bytes, in a mode own_set set */
int own_zoomed(void);                   /* a zoom a BIOS mode set leaves on (Matrox's DAC) */
void own_zoom_reset(void);              /* ... off again */
/* A BIOS whose modes have no linear framebuffer (86Box's ViRGE BIOS, VBE 1.2): GLOS opens the chip's own window
   after each of its graphics mode sets (as RetroGPU's ViRGE layer does). own_lfb_fix gives a 4F01h description
   (64 bytes at least) the window; own_bios_bx is the 4F02h BX to give such a BIOS (no linear framebuffer bit);
   own_bios_mode_done follows every BIOS mode set GLOS makes (the window; Matrox's zoom off). */
void own_lfb_fix(u8 *info, u32 vram_bytes);
u32 own_bios_bx(u32 bx);
void own_bios_mode_before(u32 ax);              /* (2026-12-17) before every BIOS mode set: the ViRGE's 24-bit streams off */
void own_bios_mode_done(u32 ax, u32 bx);

u32 display_pll_ref(void);              /* (display.c) Matrox's pixel PLL's reference, measured once */
void own_gfx_settle(void);              /* (K5a, kmod.c's runner) the linked graphics module's family settled */

#endif
