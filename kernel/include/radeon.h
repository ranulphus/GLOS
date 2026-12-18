/* An ATI Radeon (R100 family) settled before the BIOS sets a mode (kernel/gfx/radeon.c). */
#ifndef K_RADEON_H
#define K_RADEON_H
#include "types.h"

enum {
    RADEON_IDLE,                /* idle at once */
    RADEON_SETTLED,             /* idle after a wait */
    RADEON_WEDGED,              /* busy and still: the engine reset */
    RADEON_NEVER_IDLE,          /* busy, moving, never idle: the engine reset */
    RADEON_DEAD                 /* reset twice, and its FIFO still full: no BIOS mode set may be made */
};

/* r: the card's registers (BAR 2, 16 KB mapped); wait: about 55 ms; bm: bus mastering off (0) and on (1) at the
   PCI command register (may be 0). surfaces: SURFACE0's registers cleared too. */
int radeon_settle_regs(volatile u32 *r, void (*wait)(void), void (*bm)(int on), int surfaces);
/* At a session's end or a kill, after a settle that left the card alive: the CP stopped and no write-back to host
   memory (bus mastering left alone). */
void radeon_quiet_regs(volatile u32 *r);
/* (2026-12-18) The CP as a program leaves it: m[0] its ring's base, m[1] the read pointer's write-back address, m[2]
   the write pointer, m[3] CP_CSQ_CNTL (0: the CP off). A program that takes the CP after rewrites the first three:
   the same four later say the CP is still the leaver's (display_radeon_leave). */
void radeon_cp_mark(volatile u32 *r, u32 m[4]);
/* (2026-12-18) SURFACE0's tiling off, before a BIOS mode set (radeon_settle_regs' surfaces: display.c now settles by
   RetroGPU's rg_engine_settle, and clears these after it). */
void radeon_surfaces_clear(volatile u32 *r);

#endif
