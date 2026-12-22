/* The card an app's windowed GL claims through the GPU lock (kernel/gfx/gpu.c; docs/v1/glwin-api.md): what the lock
 * and DRAW_GPU need of it, apart from its family. The Matrox's is in kernel/gfx/mga.c; W2 (RetroGPU's
 * docs/glwin-w2.md, agreed 2026-12-18) adds the Radeon's. One at a time: the desktop's card's (gpu_card). */
#ifndef K_GPUCARD_H
#define K_GPUCARD_H

#include "types.h"
#include "rg/vramres.h"

struct gpu_card_info {
    u32 vendor, device, revision;               /* PCI's */
    u32 vram;                                   /* its memory's size (the app's view is as large) */
    u32 bpp;                                    /* the desktop's */
    u32 fb_phys, regs_phys, regs_bytes;         /* its memory's and its registers' BARs (regs_bytes: mapped into the app
                                                   while it holds the lock) */
    u32 option, subsys;                         /* (the Matrox's OPTION and its subsystem's ids; 0 for others) */
    u32 view_wc;                                /* (W3) the app's view of its memory write-combining (NVIDIA's: its ring
                                                   and vertex writes 2.8 times as fast as uncached, DOS-GL's C5) */
};

struct gpu_card {
    const struct gpu_card_info *(*info)(void);  /* while its engine draws the desktop (the lock's), else 0 */
    int (*desktop)(void);                       /* the desktop's last mode was on it (a session may have it now) */
    int (*handover)(int kernel, int reset, int from_app);  /* the engine changes hands: settled; -1 if it had hung */
    int (*vram)(u32 id, u32 min, u32 max, u32 align, int screen, u32 *off, u32 *bytes);    /* an app's block: 0, or
                                                   -1; screen (2.44's DRAW_VRAM op 2): one the card's 2D engine and
                                                   display reach (the SiS 6326's low 4 MB; any block elsewhere) */
    u32 (*vram_free)(u32 id, u32 off);          /* its size, or 0 if it was no block of the app's */
    int (*block)(u32 id, u32 off, u32 len, u32 *start, u32 *bytes);   /* [off, off + len) in one block: 1, or 0 */
    int (*next)(u32 id, u32 from, u32 *start, u32 *bytes);  /* the app's first block at or after from: 1, or 0 */
    void (*gone)(u32 id);                       /* the app's blocks freed */
    u32 (*vram_size)(void);
    void (*release)(u32 id, int was_owner, int final);  /* (W2 G6) an app lets the card go or ends, before its blocks
                                                   are freed (was_owner: it had the engine last; final 0: its program
                                                   ending, a trap's context: the engine settled alone); 0: nothing */
    int (*extra)(u32 id, u32 k, u32 *start, u32 *bytes);   /* (W2, DOS-GL's review) the k-th range of the card's
                                                   memory mapped into that app's view besides its blocks (a Radeon's
                                                   reserved ranges, for its claimant: the PCIe GART table); 0: none;
                                                   2: read-only (W3: NVIDIA's first 4 KB, read before each PUT) */
};

extern const struct gpu_card mga_gpu_card;
const struct gpu_card *gpu_card(void);          /* the desktop's card's (the Matrox's until W2's Radeon) */

/* (W2 G2/G4) A Radeon's part: kernel/gfx/radeon_gpu.c. display.c describes the card it found (ati_map, vram_report)
   at each desktop mode on it (radeon_gpu_up) and before the card is another's (radeon_gpu_down). */
struct radeon_gpu_desc {
    u16 vendor;                                 /* (W5, 2026-12-21) 0: a Radeon's (1002h); also the SiS 6326's (1039h)
                                                   and the Permedia 2's (104Ch, 3D3Dh): the card a windowed GL app
                                                   claims, whichever RetroGPU family drew the desktop */
    u16 device;
    u8 revision;
    u32 bar0, bar0_bytes;                       /* its memory's BAR (the CPU's window onto it) */
    u32 regs_phys, regs_bytes;                  /* its registers' BAR, as mapped (32 KB R300/R400, 64 KB R500) */
    volatile u32 *regs;                         /* ... in the kernel */
    u32 vram;                                   /* rg_vram_measure's */
    const rg_range *res;                        /* rg_vram_reserved's */
    int nres;
    void (*bus_master)(int on);                 /* rg_engine_settle's */
};
extern const struct gpu_card radeon_gpu_card;
void radeon_gpu_up(const struct radeon_gpu_desc *c, u32 phys, u32 pitch, u32 bpp, u32 height);
void radeon_gpu_down(void);                     /* its blocks out to the system's memory */
u32 radeon_gpu_rbbm(void);
int radeon_gpu_ring_claimant(u32 id);
void radeon_gpu_kill_note(u32 id, const char *how);    /* (12-24) a deferred kill's how, for the release line */          /* (12-24) id holds a Radeon's ring (its kill deferred to an END) */
int radeon_gpu_end_only(void);                  /* (W5) the SiS 6326's claimant: taken at BEGIN/END/kill/end only */                      /* (W2) RBBM_STATUS now, a read (0: no registers) */
void radeon_gpu_gone(void);                     /* the desktop on another card, or GLOS leaving */
int radeon_gpu_desk(void);

#endif
