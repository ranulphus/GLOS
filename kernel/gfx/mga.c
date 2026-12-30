/* The Matrox card's drawing engine (PRD §9.1; docs/milestones-m7.md step
 * C): RetroGPU's HAL (its checkout, RETROGPU: the FPU-free part, with the
 * port hal/port/glos.c), brought up on the desktop's mode.
 *
 * The mode is still set through the video BIOS, as on any card
 * (display.c). When the framebuffer it gives is a G100, G200, G400 or
 * G450's, the card's registers and all of its memory are mapped into the
 * kernel (mm_dev_map), its memory is sized once (the G200's BIOS tells VBE
 * 2 MB whatever it has), and the engine is set up on the screen as its
 * target, the screen's bytes kept in the VRAM manager. Before a session
 * takes the screen, and when the desktop ends, the engine is drained and
 * let go of: from then on the card is the session's. GLOS.CFG's [display]
 * accel = off keeps it out of use.
 *
 * The screen's surface then has a device (gfx.h's struct gfx_dev, step D):
 * fills, copies between VRAM and from memory, and 1-bit pictures go to the
 * engine, each exactly what the software would draw; the software waits
 * for the engine before touching the pixels itself. The HAL is one
 * thread's at a time (its FIFO count is a variable of its own), and from M8
 * the engine is shared with apps that have a HAL of their own: the GPU lock
 * (gpu.c) covers every use, each draw on its own. The cursor's registers and
 * the VRAM manager's table are not the engine's: they are kept with
 * interrupts off for a moment instead, so the pointer moves while an app
 * has the engine. */
#include <string.h>

#include "glos/bootinfo.h"
#include "app.h"
#include "io.h"
#include "gpu.h"
#include "kcfg.h"
#include "kprintf.h"
#include "gfxmod.h"
#include "mgadisp.h"
#include "mm.h"
#include "gpucard.h"
#include "present.h"
#include "sched.h"

#include "mga/hal.h"
#include "mga/mmio.h"
#include "mga/regs_mga.h"
#include "mga/crtc.h"
#include "mga/sys.h"
#include "rg/settle.h"
#include "rg/vramres.h"
#include "pci.h"
#include "ndm.h"
#include "kmod.h"
#include "mgamod.h"

#define OWN_SCREEN 1u                           /* (VRAM owners) */
#define OWN_CURSOR 2u
#define OWN_STORE  3u                           /* the desktop's windows' pixels (step E) */
#define OWN_APP    0x100u                       /* + an app's id: its blocks (M8) */
#define APP_BLOCKS 64

static struct {
    u8 off;                                     /* [display] accel = off */
    u8 found, mapped, up;
    u8 desk;                                    /* the last desktop mode was on the card (up() worked) */
    u32 ups;                                    /* desktops brought up on the card: one more each time it was another's
                                                   (a session, a mode set) and is the desktop's again (present.c) */
    u32 vram;                                   /* bytes, sized at the first desktop */
    mga_vram heap;
    mga_target screen;
    mga_target cur;                             /* the engine's target now */
    u8 *screen_pix;                             /* the screen's pixels in display.c's mapping */
    u32 screen_bytes;
    u32 scan;                                   /* where the display begins: the screen's own offset, or a block of
                                                   an app's (mga_scanout) */
    u32 scan_pitch;                             /* the CRTC's row length in bytes: the screen's, or that of a mode
                                                   set for a full-screen window of another size (mga_mode_end) */
    s32 org_x, org_y;                           /* the desktop's point that is the display's corner then (the
                                                   cursor is placed from it) */
    u8 busy;                                    /* drawn since the last sync */
    u32 ops;                                    /* draws the engine has had */
    u32 store_max;                              /* bytes of VRAM the desktop's windows may have (glos display vram) */
    mga_card_info info;                         /* (for apps: gpu.c) */
    /* The hardware cursor (step F): the desktop's pointer, its image loaded
       into VRAM on each desktop mode. */
    u8 cur_and[512], cur_xor[512];
    u8 cur_have, cur_loaded, cur_shown;
    u8 cur_placed;                              /* its image has its place in VRAM (cur_off) in this mode */
    u32 cur_off;
    s32 cur_x, cur_y;
} m;
static volatile u32 lent;                       /* (W1b) the app whose windowed GL has the engine, or 0 */
static volatile u8 agp_owed;                    /* (W1b) an owned claim ended: the system VM's AGP record to drop at the
                                                   next handover from an app, once its engine is settled */
static u32 row_buf[4096];                       /* an image's row, padded to dwords */

/* Apps' blocks (M8 step C): at the same offsets for the app's life, so they
   are kept here as well as in the VRAM manager's table, which each desktop
   mode begins afresh; while the card is another's, their contents are in
   frames of the system's memory. */
static struct ablk {
    u32 id;                                     /* the app's (0: a free entry) */
    u32 off, bytes;
    u32 *saved;                                 /* its pages' frames while the card is another's, or 0 */
} ab[APP_BLOCKS];

static void scan_home(void);

static void ab_drop(struct ablk *b)
{
    u32 i;
    if (m.up && m.scan != m.screen.color_off && m.scan >= b->off && m.scan - b->off < b->bytes)
        scan_home();                            /* (the display never stays on memory that is nobody's) */
    if (b->saved) {
        for (i = 0; i < b->bytes >> 12; i++)
            if (b->saved[i])
                pmm_free(b->saved[i]);
        kfree(b->saved);
    }
    memset(b, 0, sizeof *b);
}

/* Their contents into the system's memory (the engine drained): an app whose
   blocks don't fit there is ended. */
static void apps_out(void)
{
    u32 i, p;
    for (i = 0; i < APP_BLOCKS; i++) {
        struct ablk *b = &ab[i];
        u32 n = b->bytes >> 12;
        if (!b->id || b->saved)
            continue;
        if (!(b->saved = kmalloc(n * sizeof *b->saved))) {
            app_kill_id(b->id, "vram-lost");
            continue;
        }
        memset(b->saved, 0, n * sizeof *b->saved);
        for (p = 0; p < n; p++) {
            u8 *k;
            if (!(b->saved[p] = pmm_alloc()))
                break;
            k = kmap(b->saved[p]);
            memcpy(k, (const u8 *)mga_fb + b->off + (p << 12), 4096);
            kunmap(k);
        }
        if (p < n)
            app_kill_id(b->id, "vram-lost");
        kprintf("GLOS-MGA vram-out app=%u at=%x bytes=%u%s\n", b->id, b->off, b->bytes, p < n ? " lost=1" : "");
    }
}

/* ... and back, at the same offsets, beside the new screen. */
static void apps_in(void)
{
    u32 i, p;
    for (i = 0; i < APP_BLOCKS; i++) {
        struct ablk *b = &ab[i];
        if (!b->id)
            continue;
        if (vram_reserve(&m.heap, b->off, b->bytes, OWN_APP + b->id) != 0) {
            kprintf("GLOS-MGA vram-in app=%u at=%x bytes=%u lost=1\n", b->id, b->off, b->bytes);
            app_kill_id(b->id, "vram-lost");
            ab_drop(b);
            continue;
        }
        if (!b->saved)
            continue;
        for (p = 0; p < b->bytes >> 12 && b->saved[p]; p++) {
            u8 *k = kmap(b->saved[p]);
            memcpy((u8 *)mga_fb + b->off + (p << 12), k, 4096);
            kunmap(k);
            pmm_free(b->saved[p]);
        }
        kfree(b->saved);
        b->saved = 0;
        kprintf("GLOS-MGA vram-in app=%u at=%x bytes=%u\n", b->id, b->off, b->bytes);
    }
}

static int up(u8 *pix, u32 lfb, u32 pitch, u32 bpp, u32 h, u32 bytes);

/* The engine finished (within a second: on a card, microseconds), or reset
   by the HAL, which is worth saying. */
static void drain(const char *when)
{
    if (engine_sync(1000000) != 0)
        kprintf("GLOS-WARN mga-reset when=%s resets=%u\n", when, engine_resets);
}

/* (N6g.6c) the engine idle, a machine's WARP stopped, before AGP is turned off under it (a fetch in flight with
   AGP off may hang the bus): 0, or -1 (it had to be reset) */
int mga_engine_quiet(void)
{
    int r;

    if (!m.found)
        return 0;
    gpu_take();
    r = engine_sync(100000) != 0 ? -1 : 0;
    gpu_give();
    return r;
}

static void take(void) { gpu_take(); }
static void give(void) { gpu_give(); }

void mga_display_init(const struct bootinfo *bi)
{
#ifdef GLOS_RG_MGA_HOOKS
    rg_settle_mga_install();                    /* (RetroGPU a30547b's split: the Matrox's settle and VRAM measure */
    rg_vram_mga_install();                      /* behind settle.c's and vramres.c's hooks, the kernel's Matrox's) */
#endif
    m.off = (bi->display_flags & BI_DISPLAY_NOACCEL) != 0;
    if (m.off || mga_find(&mga) != 0 || mga.family == MGA_FAMILY_G200E)
        return;
    /* A card whose ranges the BIOS left unplaced (0: bench C's PCI G450 beside its ViRGE, which the BIOS started)
       isn't GLOS's to touch: its registers "at" 0 are the first page of memory, and the clocks' look (an indexed
       register's writes, at 3C00h and on) wrote into DOS's own, so that DOS came back from GLOS broken (a restart
       hung; once DOS's prompt had no keyboard). [display] card places a card's ranges before this (pcicard.c). */
    mga.fb_size = mga.family == MGA_FAMILY_G400 ? 32u << 20 : 16u << 20;   /* (the apertures: the G400's and
                                                   G450's are 32 MB, the others' 16; the HAL would assume 16) */
    if (!mga.fb_phys || !mga.mmio_phys
        || (mga.mmio_phys >= mga.fb_phys && mga.mmio_phys - mga.fb_phys < mga.fb_size)
        || (mga.fb_phys >= mga.mmio_phys && mga.fb_phys - mga.mmio_phys < 0x4000)) {
        /* (or placed on one another: bench C's G450 in slot 1, at some power-ons, its frame buffer FC000000 for 32 MB
           and its registers at FD000000 inside it; touching them hung GLOS's leave) */
        kprintf("GLOS-MGA refused %s at %u:%u.%u fb=%08x mmio=%08x why=%s\n", mga.name, mga.bus, mga.dev, mga.fn,
                mga.fb_phys, mga.mmio_phys, !mga.fb_phys || !mga.mmio_phys ? "unplaced" : "overlap");
        return;
    }
    m.found = 1;
    kprintf("GLOS-MGA found %s id=%04x rev=%02x at %u:%u.%u fb=%08x mmio=%08x\n", mga.name, mga.device_id,
            mga.revision, mga.bus, mga.dev, mga.fn, mga.fb_phys, mga.mmio_phys);
}

/* ---- the G400's clocks (the owner's decision, 2026-11-16; RetroGPU's gl/docs/g4path.md, C)
 *
 * DOS leaves a G400 on the first record of its BIOS's table (PInS: system PLL 164.7 MHz); Matrox's own driver
 * runs it on the second (252 MHz), where the card draws half as fast again. GLOS owns that: it raises the clocks
 * once, when it has read its settings and before anything draws, for its desktop and every program, and puts
 * the BIOS's back when it leaves. A program that raised them itself and was killed would leave nobody to lower
 * them; so under GLOS the HAL's devices leave the clocks alone. The HAL's routine changes nothing unless the
 * card's table and the clocks it runs on are the ones this was tried with (mga_clocks_why says which it found).
 * [display] clocks = bios keeps the BIOS's. */
static mga_clocks clocks_were;
static const char *clocks_say = "bios";

void mga_clocks_config(void)
{
    char v[8];
    int r;
    if (!m.found || mga.family != MGA_FAMILY_G400 || clocks_were.valid)
        return;
    v[0] = 0;
    kcfg_get("display", "clocks", v, sizeof v);
    if (!strcmp(v, "bios")) {
        kprintf("GLOS-DISPLAY clocks=bios why=setting\n");
        return;
    }
    if (!m.mapped) {
        if (mga_map(&mga) != 0) {
            kprintf("GLOS-DISPLAY clocks=bios why=map\n");
            return;
        }
        m.mapped = 1;
    }
    r = mga_clocks_fast(&clocks_were);
    if (r == 0)
        clocks_say = "fast";
    {                                           /* (the HAL's reason as one word of the log's line) */
        char why[64];
        u32 i;
        ksnprintf(why, sizeof why, "%s", r == 0 ? "pins" : r < 0 ? "no-lock" : mga_clocks_why ? mga_clocks_why : "?");
        for (i = 0; why[i]; i++)
            if (why[i] == ' ')
                why[i] = '-';
        kprintf("GLOS-DISPLAY clocks=%s why=%s\n", clocks_say, why);
    }
}

void mga_clocks_leave(void)                     /* GLOS leaves: the card as the BIOS had it */
{
    if (!clocks_were.valid)
        return;
    mga_clocks_restore(&clocks_were);
    clocks_say = "bios";
    kprintf("GLOS-DISPLAY clocks=bios why=leaving\n");
}

const char *mga_clocks_now(void) { return m.found && mga.family == MGA_FAMILY_G400 ? clocks_say : 0; }

int mga_display_up(u8 *pix, u32 lfb, u32 pitch, u32 bpp, u32 h)
{
    u32 bytes = pitch * h;
    int r;
    gpu_take_force();                           /* (an app's turn ends wherever it is: the mode is new) */
    r = up(pix, lfb, pitch, bpp, h, bytes);
    if (!r) {
        u32 i;
        for (i = 0; i < APP_BLOCKS; i++)        /* (apps' blocks kept for a desktop on the card: none now) */
            if (ab[i].id) {
                app_kill_id(ab[i].id, "vram-lost");
                ab_drop(&ab[i]);
            }
    }
    gpu_give();
    return r;
}

static int up(u8 *pix, u32 lfb, u32 pitch, u32 bpp, u32 h, u32 bytes)
{
    m.up = m.desk = 0;
    if (!m.found)
        return 0;
    if (lfb < mga.fb_phys || lfb - mga.fb_phys >= mga.fb_size) {
        kprintf("GLOS-MGA other lfb=%08x\n", lfb);  /* (not the card's framebuffer: VBE alone) */
        return 0;
    }
    if (!m.mapped) {
        if (mga_map(&mga) != 0) {
            kprintf("GLOS-MGA error=map\n");
            m.found = 0;
            return 0;
        }
        m.mapped = 1;
    }
    if (!m.vram)                                /* (before anything is drawn: it writes a word a megabyte) */
        mga.vram_bytes = m.vram = mga_probe_vram();
    memset(&m.screen, 0, sizeof m.screen);
    m.screen.color_off = lfb - mga.fb_phys;
    m.screen.pitch_px = (int)(pitch / (bpp / 8));
    m.screen.bpp = (int)bpp;
    m.screen.zbits = 16;
    engine_init(m.screen.pitch_px, m.screen.bpp);
    crtc_set_start(m.screen.color_off);         /* (the screen where the VRAM manager has it, whatever ran before) */
    m.scan = m.screen.color_off;
    m.scan_pitch = pitch;
    m.org_x = m.org_y = 0;
    engine_set_target(&m.screen);
    engine_set_clip(0, 0, m.screen.pitch_px, (int)h);
    if (engine_sync(1000000) != 0) {
        kprintf("GLOS-MGA error=engine resets=%u\n", engine_resets);
        return 0;
    }
    vram_init(&m.heap, 0, m.vram);
    vram_reserve(&m.heap, m.screen.color_off, bytes, OWN_SCREEN);
    apps_in();
    m.cur = m.screen;
    m.cur_loaded = m.cur_shown = m.cur_placed = 0;      /* (the image again, in this mode's VRAM) */
    m.screen_pix = pix;
    m.screen_bytes = bytes;
    m.busy = 0;
    m.info.device = mga.device_id;
    m.info.revision = mga.revision;
    m.info.vram = m.vram;
    m.info.bpp = bpp;
    m.info.fb_phys = mga.fb_phys;
    m.info.regs_phys = mga.mmio_phys;
    m.info.option = mga.option;
    m.info.subsys = mga.subsys;
    m.up = m.desk = 1;
    m.ups++;
    kprintf("GLOS-MGA up %s vram=%u screen=%x+%u pitch=%u bpp=%u\n", mga.name, m.vram, m.screen.color_off, bytes,
            m.screen.pitch_px, bpp);
    return 1;
}

/* ---- (display modes M3) modes GLOS times itself: RetroGPU's hal/src/crtc.c on the card */

/* The G100, G200 and G400 (not the G450 or G550: their PLL is another, not yet measured): the most their pixel
   clock goes to (kHz; the G400's DAC 300 MHz, its specification; the G200's and G100's inferred, to check against
   their specifications before silicon). 0: no own modes. */
u32 mga_own_max_khz(void)
{
    if (!m.found || (mga.device_id == 0x0525 && mga.revision >= 0x80) || mga.device_id == 0x2527)
        return 0;
    return mga.family == MGA_FAMILY_G400 ? 300000 : mga.family == MGA_FAMILY_G200 ? 250000
        : mga.family == MGA_FAMILY_G100 ? 220000 : 0;
}

static int mapped(void)
{
    if (!m.mapped) {
        if (mga_map(&mga) != 0)
            return 0;
        m.mapped = 1;
    }
    return 1;
}

static u8 zoomed;                               /* a mode of GLOS's with a zoom is on the card (or was, last) */

int mga_own_mode(const struct hal_timing *t, u32 bpp, u32 pitch_px, u32 zoom, u32 ref_khz, u32 *pclk_khz)
{
    struct mga_crtc_set s;
    struct mga_pll p;
    u32 max = mga_own_max_khz();
    if (!max || !mapped() || t->pclk_khz > max)
        return -1;
    if (mga_crtc_compute(t, bpp, pitch_px, zoom, 0, &s) != 0) {
        kprintf("GLOS-MGA own refused=crtc %ux%u total=%ux%u bpp=%u pitch=%u zoom=%u\n", t->h_active, t->v_active,
                hal_timing_htotal(t), hal_timing_vtotal(t), bpp, pitch_px, zoom);
        return -1;
    }
    if (mga_pll_compute(t->pclk_khz, ref_khz, mga.family == MGA_FAMILY_G400 ? 310000 : max,
                        mga.family == MGA_FAMILY_G400, &p) != 0) {
        kprintf("GLOS-MGA own refused=pll pclk=%u ref=%u\n", t->pclk_khz, ref_khz);
        return -1;
    }
    if (mga_mode_set(&s, &p) != 0) {
        kprintf("GLOS-MGA own failed=pll-lock m=%u n=%u ps=%x\n", p.m, p.n, p.ps);
        return -1;
    }
    zoomed = zoom > 1;
    *pclk_khz = p.khz;
    return 0;
}

/* (display modes M7) The card's BIOS leaves XZOOMCTRL as it was at a mode set of its own (86Box's G400 BIOS, seen
   2026-12-01: the desktop's 800x600 shown zoomed after a DOS program's quarter mode): after a mode a zoom of GLOS's
   had, every mode set through the BIOS is followed by this. */
int mga_zoomed(void) { return zoomed; }

static u8 dac_rd(u8 i)
{
    MGA_WR8(MGAREG_PALWTADD, i);
    return MGA_RD8(MGAREG_X_DATAREG);
}

static void dac_wr(u8 i, u8 v)
{
    MGA_WR8(MGAREG_PALWTADD, i);
    MGA_WR8(MGAREG_X_DATAREG, v);
}

int mga_text_clock(u32 khz, u8 misc, u32 ref_khz, u32 *got)
{
    struct mga_pll p;
    u32 max = mga_own_max_khz(), t0;
    u8 clk;
    if (!max || !mapped() || khz > max)
        return -1;
    if (mga_pll_compute(khz, ref_khz, mga.family == MGA_FAMILY_G400 ? 310000 : max, mga.family == MGA_FAMILY_G400,
                        &p) != 0)
        return -1;
    /* (as mga_mode_set's: the clock stopped, set C written, MISC's select 3, the lock waited for, started again;
       XPIXCLKCTRL 1Ah, XPIXPLLCM-CP 4Ch-4Eh, XPIXPLLSTAT 4Fh) */
    clk = dac_rd(0x1A);
    dac_wr(0x1A, (u8)(clk | 0x04 | 0x08));
    dac_wr(0x4C, p.m), dac_wr(0x4D, p.n), dac_wr(0x4E, p.ps);
    MGA_WR8(0x1FC2, misc);                      /* (VGA 3C2h, MISC's write, in the MMIO's VGA window) */
    t0 = sys_time_us();
    while (!(dac_rd(0x4F) & 0x40))
        if ((u32)(sys_time_us() - t0) > 10000u)
            return -1;
    dac_wr(0x1A, (u8)((clk & ~0x07) | 0x08 | 0x01));
    *got = p.khz;
    return 0;
}

void mga_zoom_reset(void)
{
    u8 i;
    if (!zoomed || !m.found || !mapped())
        return;
    i = MGA_RD8(MGAREG_PALWTADD);
    MGA_WR8(MGAREG_PALWTADD, 0x38);             /* (XZOOMCTRL, the DAC's indexed register 38h) */
    MGA_WR8(MGAREG_X_DATAREG, 0);
    MGA_WR8(MGAREG_PALWTADD, i);
    zoomed = 0;
}

int mga_own_read(u32 *pclk_mul, u32 *pclk_div, u32 *htotal, u32 *vtotal, u32 *misc)
{
    struct mga_pll p;
    if (!m.found || !mapped())
        return -1;
    mga_mode_read(&p, htotal, vtotal);
    *pclk_mul = (p.n & 0x7Fu) + 1;              /* (Fo = Fref x mul / div) */
    *pclk_div = ((p.m & 0x1Fu) + 1) * ((p.ps & 7u) + 1);
    *misc = MGA_RD8(0x1FCC);
    return 0;
}

void mga_display_down(void)
{
    gpu_take();                                 /* (an app with the engine is paused only at its next safe point:
                                                   app.c app_return) */
    if (m.up) {
        drain("down");
        gpu_views_out();                        /* (apps touching their blocks now wait for the next desktop) */
        apps_out();
        if (m.cur_shown)
            cursor_show(0);
        m.up = m.busy = m.cur_shown = m.cur_loaded = m.cur_placed = 0;
        kprintf("GLOS-MGA down\n");
    }
    gpu_give();
}

/* ---- the display on a block of an app's (docs/v1/fullscreen-apps.md, F1) */

static int scan_set(u32 off);

/* (display modes M7) A DPMI program in a mode GLOS set for it (display.c display_vbe, its 4F07h): the CRTC's
   start, in bytes. Not the desktop's: it is down while the program has the screen. */
void mga_dos_start(u32 off)
{
    u32 f;
    if (!m.found || !mapped())
        return;
    f = irq_save();
    scan_set(off);
    irq_restore(f);
}

/* The CRTC's start address, with its two index registers left as they were: this comes at any moment (an app's
   swap, the desktop's thread), and the card's BIOS may be half-way through an index and its data in the system
   VM (a power state, a mode's list). Callers have interrupts off. */
static int scan_set(u32 off)
{
    u8 ci = MGA_RD8(MGAREG_CRTC_INDEX), xi = MGA_RD8(MGAREG_CRTCEXT_INDEX);
    int r = crtc_set_start(off);
    MGA_WR8(MGAREG_CRTCEXT_INDEX, xi);
    MGA_WR8(MGAREG_CRTC_INDEX, ci);
    return r;
}

static void scan_home(void)
{
    u32 f = irq_save();
    scan_set(m.screen.color_off);
    m.scan = m.screen.color_off;
    irq_restore(f);
}

/* The display begins at a block of an app's instead of the screen's own pixels, or (MGA_SCAN_SCREEN) at the
   screen's again: 1 if it is there now. The block has the screen's row length (the CRTC's is left as it is)
   and lies in the card's memory; whose it is, is the caller's to know. The cursor is the card's own and stays. */
int mga_scanout(u32 off, u32 pitch)
{
    u32 f = irq_save();
    int r = 0;
    if (m.up) {
        if (off == MGA_SCAN_SCREEN) {
            if (m.scan != m.screen.color_off)
                scan_home();
            r = 1;
        } else if (pitch == m.scan_pitch && !(off & 7) && off < m.vram) {
            if (off == m.scan || scan_set(off) == 0) {
                m.scan = off;
                r = 1;
            }
        }
    }
    irq_restore(f);
    return r;
}

/* The card's mode set again by its BIOS with its memory kept (display.c: a mode of its own for a full-screen
   window of another size, docs/v1/fullscreen-apps.md F3; or the desktop's mode after one). Around the BIOS's
   call: the engine is the kernel's first (an app's turn ends wherever it is, and it finds the engine was taken
   when it next draws: `lost`), since the BIOS leaves the engine as it likes. After it: the kernel's own state
   for the screen again, the display at the screen's first pixel (the BIOS put it at the card's), the cursor to
   be shown again by its next placing; `pitch` is the row length the CRTC has now, and (org_x, org_y) the
   desktop's point at the display's corner. */
void mga_mode_begin(void)
{
    gpu_take_force();
    if (m.up)
        drain("mode");
}

void mga_mode_end(u32 pitch, s32 org_x, s32 org_y)
{
    if (m.up) {
        u32 f;
        engine_init(m.screen.pitch_px, m.screen.bpp);
        engine_set_target(&m.screen);
        engine_set_clip(0, 0, m.screen.pitch_px, (int)(m.screen_bytes / ((u32)m.screen.pitch_px * (u32)(m.screen.bpp / 8))));
        if (engine_sync(1000000) != 0)
            kprintf("GLOS-MGA error=engine after=mode resets=%u\n", engine_resets);
        m.cur = m.screen;
        f = irq_save();
        scan_set(m.screen.color_off);
        m.scan = m.screen.color_off;
        m.scan_pitch = pitch;
        m.org_x = org_x, m.org_y = org_y;
        m.cur_loaded = m.cur_shown = 0;         /* (its image again, into the place it has) */
        irq_restore(f);
        m.busy = 0;
    }
    gpu_give();
}

/* Where the display begins while it is on an app's block: the physical address of its first pixel (for a
   screenshot, which reads what is shown); 0 while it is on the screen's own. */
u32 mga_scanout_phys(void) { return m.up && m.scan != m.screen.color_off ? mga.fb_phys + m.scan : 0; }

/* ---- the hardware cursor */

void mga_cursor_image(const u8 *and_mask, const u8 *xor_mask)
{
    u32 f = irq_save();
    memcpy(m.cur_and, and_mask, sizeof m.cur_and);
    memcpy(m.cur_xor, xor_mask, sizeof m.cur_xor);
    m.cur_have = 1;
    m.cur_loaded = 0;
    irq_restore(f);
}

/* Its image in VRAM: as high as there is room, within the first 16 MB (8 on
   a G100), which is all the cursor's address reaches. */
static int cursor_place(void)
{
    u32 reach = mga.family == MGA_FAMILY_G100 ? 8u << 20 : 16u << 20, off;
    if (m.cur_placed)                           /* (another shape: into the place it has) */
        return cursor_load(m.cur_off, m.cur_and, m.cur_xor) != 0 ? -1 : 0;
    if (vram_alloc(&m.heap, MGA_CURSOR_BYTES, 1024, MGA_VRAM_TOP, OWN_CURSOR, &off) != 0)
        return -1;
    if (off + MGA_CURSOR_BYTES > reach) {
        vram_free(&m.heap, off);
        off = reach - MGA_CURSOR_BYTES;
        if (vram_reserve(&m.heap, off, MGA_CURSOR_BYTES, OWN_CURSOR) != 0)
            return -1;
    }
    if (cursor_load(off, m.cur_and, m.cur_xor) != 0)
        return -1;
    cursor_colours(0x000000, 0xFFFFFF);
    m.cur_off = off;
    m.cur_placed = 1;
    kprintf("GLOS-MGA cursor at=%x\n", off);
    return 0;
}

int mga_cursor(int on, s32 x, s32 y)
{
    int r = 0;
    u32 f = irq_save();                         /* (the RAMDAC's registers: not the engine's) */
    if (m.up && m.cur_have && (m.cur_loaded || cursor_place() == 0)) {
        m.cur_loaded = 1;
        /* (The display's corner is not the desktop's in a mode of a window's own.) */
        x -= m.org_x, y -= m.org_y;
        if (on && (!m.cur_shown || x != m.cur_x || y != m.cur_y))
            cursor_move(x, y);
        if ((on != 0) != m.cur_shown)
            cursor_show(on);
        m.cur_shown = on != 0, m.cur_x = x, m.cur_y = y;
        r = 1;
    }
    irq_restore(f);
    return r;
}

int mga_cursor_state(s32 *x, s32 *y, const u8 **and_mask, const u8 **xor_mask)
{
    if (!m.up || !m.cur_shown)
        return 0;
    *x = m.cur_x, *y = m.cur_y, *and_mask = m.cur_and, *xor_mask = m.cur_xor;
    return 1;
}

void mga_display_sync(void)
{
    if (lent && !m.busy)                        /* (W1b: GLOS's own drawing all the CPU's, none of it in flight; the
                                                   app's engine work is its own, inside its presents) */
        return;
    if (!m.up) {                                /* (2026-12-19: no Matrox desktop, nothing of its engine to wait for;
                                                   the GPU lock may be another card's, a W2 Radeon claimant's: a glos
                                                   shot's sync took it from the claimant mid-frame, and its settle met
                                                   a busy R500, DEAD) */
        m.busy = 0;
        return;
    }
    take();
    if (m.up && m.busy)
        drain("sync");
    m.busy = 0;
    give();
}

int mga_display_on(void) { return m.up; }

const mga_card_info *mga_card(void) { return m.up ? &m.info : 0; }

int mga_desktop_card(void) { return m.desk; }

u32 mga_regs_phys(void) { return mga.mmio_phys; }

/* (W2) The GPU lock's view of the card (gpucard.h): DRAW_GPU's numbers while the desktop is on it. */
static struct gpu_card_info mga_gi;

static const struct gpu_card_info *gc_info(void)
{
    if (!m.up)
        return 0;
    mga_gi.vendor = 0x102B;
    mga_gi.device = m.info.device, mga_gi.revision = m.info.revision, mga_gi.vram = m.info.vram;
    mga_gi.bpp = m.info.bpp, mga_gi.fb_phys = m.info.fb_phys, mga_gi.regs_phys = m.info.regs_phys;
    mga_gi.regs_bytes = 0x4000;                 /* (the registers' aperture) */
    mga_gi.option = m.info.option, mga_gi.subsys = m.info.subsys;
    return &mga_gi;
}

/* ---- apps' blocks (M8 step C) */

int mga_app_vram(u32 id, u32 min, u32 max, u32 align, u32 *off, u32 *bytes)
{
    u32 f, largest, n, i;
    int r = -1;
    min = (min + 4095) & ~4095u;
    max = max < min ? min : (max + 4095) & ~4095u;
    if (align < 4096)
        align = 4096;
    if (!min || (align & (align - 1)))
        return -1;
    f = irq_save();
    for (i = 0; i < APP_BLOCKS && ab[i].id; i++) ;
    if (m.up && i < APP_BLOCKS) {
        vram_free_bytes(&m.heap, &largest);
        for (n = max < (largest & ~4095u) ? max : largest & ~4095u; n >= min; n -= 4096)
            if (vram_alloc(&m.heap, n, align, MGA_VRAM_TOP, OWN_APP + id, off) == 0) {
                ab[i].id = id;
                ab[i].off = *off;
                ab[i].bytes = *bytes = n;
                r = 0;
                break;
            }
    }
    irq_restore(f);
    return r;
}

u32 mga_app_vram_free(u32 id, u32 off)
{
    u32 f = irq_save(), i, bytes = 0;
    for (i = 0; i < APP_BLOCKS; i++)
        if (ab[i].id == id && ab[i].off == off) {
            bytes = ab[i].bytes;
            if (m.up && !ab[i].saved)
                vram_free(&m.heap, off);
            ab_drop(&ab[i]);
            break;
        }
    irq_restore(f);
    return bytes;
}

int mga_app_block(u32 id, u32 off, u32 len, u32 *start, u32 *bytes)
{
    u32 i;
    for (i = 0; i < APP_BLOCKS; i++)
        if (ab[i].id == id && off >= ab[i].off && len <= ab[i].bytes && off - ab[i].off <= ab[i].bytes - len) {
            if (start)
                *start = ab[i].off;
            if (bytes)
                *bytes = ab[i].bytes;
            return 1;
        }
    return 0;
}

void mga_app_gone(u32 id)
{
    u32 f = irq_save(), i;
    for (i = 0; i < APP_BLOCKS; i++)
        if (ab[i].id == id) {
            if (m.up && !ab[i].saved)
                vram_free(&m.heap, ab[i].off);
            ab_drop(&ab[i]);
        }
    irq_restore(f);
}

void *mga_vram_ptr(u32 off) { return (u8 *)mga_fb + off; }

u32 mga_vram_size(void) { return m.vram; }

int mga_app_next(u32 id, u32 from, u32 *start, u32 *bytes)
{
    u32 i, best = 0xFFFFFFFFu;
    for (i = 0; i < APP_BLOCKS; i++)
        if (ab[i].id == id && ab[i].off >= from && ab[i].off < best) {
            best = ab[i].off;
            *bytes = ab[i].bytes;
        }
    *start = best;
    return best != 0xFFFFFFFFu;
}

/* (W1b) settle.c's bus master: the card's PCI command register's bit 2 off during a reset that wants it, then back as
   it was (byte 04h alone: a 32-bit write would clear the status register's bits it read as set). */
static u8 bm_was;
static void bus_master(int on)
{
    u8 c = (u8)pci_read32(mga.bus, mga.dev, mga.fn, 0x04);
    if (!on) {
        bm_was = c & 4;
        c &= (u8)~4u;
    } else {
        c = (u8)((c & ~4u) | bm_was);
    }
    pci_write8(mga.bus, mga.dev, mga.fn, 0x04, c);
}

int mga_handover(int kernel, int reset, int from_app)
{
    int r = 0;
    if (!m.mapped)
        return 0;
    if (from_app) {                             /* (W1b) an app's: its DMA ring run to its end and its WARPs suspended,
                                                   or the family's reset with the WARPs' code to be loaded again
                                                   (DOS-GL's settle.c); the app finds `lost` moved. A dead engine
                                                   is the app's to pay for, as a hang always was. */
        int s = rg_engine_settle(0x102B, mga.device_id, mga_mmio, bus_master);
        if (s == RG_SETTLE_RESET || s == RG_SETTLE_DEAD || s == RG_SETTLE_UNKNOWN)
            kprintf("GLOS-WARN mga-settle when=handover result=%s watchdog=%u\n", s == RG_SETTLE_RESET ? "reset"
                    : s == RG_SETTLE_DEAD ? "dead" : "unknown", reset);
        if (s == RG_SETTLE_UNKNOWN)             /* (not a card settle.c knows: as before) */
            goto plain;
        if (s == RG_SETTLE_DEAD)
            r = -1;
        else if (agp_owed && !lent) {           /* (an owned claim's end: the ring at its end and the WARPs stopped
                                                   now, the system VM's AGP put back if the app left it on; never
                                                   with a dead engine: a fetch in flight with AGP off may hang the
                                                   bus) */
            agp_owed = 0;
            ndm_agp_sysvm_drop();
        }
    } else {
plain:
        if (reset) {
        engine_reset();                         /* (the watchdog's: an app had it, stuck) */
        } else if (engine_take(1000000) != 0) { /* (an app's WARP triangles fenced too: its HAL's, not ours) */
            kprintf("GLOS-WARN mga-reset when=handover resets=%u\n", engine_resets);
            r = -1;
        }
    }
    if (kernel)
        engine_resync();                        /* nothing the kernel's HAL knew of the registers holds */
    m.busy = 0;
    return r;
}

/* ---- app-presented windows (API 2.28; kernel/wm/present.c): the Matrox's part */

static int pc_up(void) { return m.up; }
static int pc_desk(void) { return m.desk; }
static void pc_surface(u32 *offset) { *offset = m.screen.color_off; }
static u32 pc_taken(void) { return m.ups; }
static int pc_block(u32 app, u32 off, u32 len) { return mga_app_block(app, off, len, 0, 0); }

/* (2.44) A Matrox's engine and display reach all of its memory: a screen block is any block */
static int gc_vram(u32 id, u32 min, u32 max, u32 align, int screen, u32 *off, u32 *bytes)
{
    (void)screen;
    return mga_app_vram(id, min, max, align, off, bytes);
}

static const struct gpu_card gpu_tab = { gc_info, mga_desktop_card, mga_handover, gc_vram, mga_app_vram_free,
                                         mga_app_block, mga_app_next, mga_app_gone, mga_vram_size, 0, 0 };

static const struct present_card present_tab = { pc_up, pc_desk, pc_surface, pc_taken, pc_block, mga_vram_ptr, 0x102B,
                                                 0x4000, mga_engine_lend, mga_engine_lent, 1 };

/* ---- the desktop's windows' pixels (step E) */

void *mga_store_alloc(u32 bytes)
{
    void *p = 0;
    u32 off, f = irq_save();
    if (m.up && (!m.store_max || vram_owned_bytes(&m.heap, OWN_STORE) + bytes <= m.store_max)
        && vram_alloc(&m.heap, bytes, 64, 0, OWN_STORE, &off) == 0)
        p = (u8 *)mga_fb + off;
    irq_restore(f);
    return p;
}

static int owns(const void *p) { return mga_fb && (const u8 *)p >= (const u8 *)mga_fb && (const u8 *)p < (const u8 *)mga_fb + m.vram; }

int mga_store_free(void *p)
{
    u32 f;
    if (!owns(p))
        return 0;
    f = irq_save();
    if (m.up)
        vram_free(&m.heap, (u32)((u8 *)p - (u8 *)mga_fb));
    irq_restore(f);
    return 1;
}

const struct gfx_dev *mga_store_dev(const void *p) { return owns(p) ? &mga_dev : 0; }

void mga_store_limit(u32 bytes) { m.store_max = bytes; }

/* The Devices list's (devlist.c): the Matrox card GLOS's engine drives, by its place: 1 if it is that one. */
int mga_is(u32 bus, u32 dev, u32 fn) { return m.found && mga.bus == bus && mga.dev == dev && mga.fn == fn; }

u32 mga_display_stat(char *buf, u32 max)
{
    u32 largest, free_, n;
    if (m.off)
        return (u32)ksnprintf(buf, max, "accel off (GLOS.CFG)\n");
    if (!m.found) {                             /* (K5: a loadable family's engine, if one is linked) */
        n = rgdesk_stat(buf, max);
        return n ? n : (u32)ksnprintf(buf, max, "accel none (no Matrox card)\n");
    }
    if (!m.up) {
        n = (u32)ksnprintf(buf, max, "accel idle %s\n", mga.name);
    } else {
        free_ = vram_free_bytes(&m.heap, &largest);
        n = (u32)ksnprintf(buf, max, "accel on %s vram=%uK free=%uK largest=%uK draws=%u\n", mga.name, m.vram >> 10,
                           free_ >> 10, largest >> 10, m.ops);
    }
    if (n < max && mga_clocks_now())            /* (a G400: the clocks it runs on, the BIOS's or Matrox's own) */
        n += (u32)ksnprintf(buf + n, max - n, "clocks %s\n", mga_clocks_now());
    return n;
}

/* ---- the device behind the screen's surface */

/* Where a surface's pixels are in VRAM, or -1 if they aren't the card's. */
static s32 vram_off(const struct gfx_surface *s)
{
    if (s->pix >= m.screen_pix && s->pix < m.screen_pix + m.screen_bytes)
        return (s32)(m.screen.color_off + (u32)(s->pix - m.screen_pix));
    if (mga_fb && s->pix >= (const u8 *)mga_fb && s->pix < (const u8 *)mga_fb + m.vram)
        return (s32)(s->pix - (const u8 *)mga_fb);
    return -1;
}

/* The engine (taken) set on surface s: 1, or 0 (not taken) if it can't draw
   there: not up, not the card's memory, not a layout the engine has. */
/* (W1b, 2026-12-14) While an app holds windowed GL's present path (present.c), GLOS draws its desktop with the CPU,
   as on every other card: the engine is the app's alone, so the lock never leaves it at its safe points for GLOS's
   own drawing (DOS-GL's WARP and DMA ring in a window need that). The engine comes back only for a session, a mode
   set, a machine's AGP, another app's turn or the app's end, each through gpu.c's handover (mga_handover). */
void mga_engine_lend(u32 app)
{
    if (app != lent)
        kprintf("GLOS-MGA desktop=%s app=%u\n", app ? "cpu" : "engine", app ? app : lent);
    if (!app && lent)
        agp_owed = 1;                           /* (its AGP, if it left it on: after the settle, mga_handover) */
    lent = app;
}

u32 mga_engine_lent(void) { return lent; }

static int on(const struct gfx_surface *s)
{
    u32 bpp_b = s->fmt.bpp / 8u, pitch_px;
    s32 off;
    if (lent)                                   /* (W1b: the CPU's to draw) */
        return 0;
    take();
    off = m.up ? vram_off(s) : -1;
    pitch_px = s->pitch / bpp_b;
    if (off < 0 || (off & 63) || s->pitch % bpp_b || (pitch_px & 31) || pitch_px > 4096) {
        give();
        return 0;
    }
    if ((u32)off != m.cur.color_off || (int)pitch_px != m.cur.pitch_px || s->fmt.bpp != m.cur.bpp) {
        memset(&m.cur, 0, sizeof m.cur);
        m.cur.color_off = (u32)off;
        m.cur.pitch_px = (int)pitch_px;
        m.cur.bpp = s->fmt.bpp;
        m.cur.zbits = 16;
        engine_set_target(&m.cur);
        engine_set_clip(0, 0, m.cur.pitch_px, s->h);
    }
    m.busy = 1;
    m.ops++;
    return 1;
}

static int dev_fill(struct gfx_surface *s, const struct gfx_rect *r, unsigned px)
{
    if (!on(s))
        return 0;
    engine_fill(r->x, r->y, r->w, r->h, px);
    give();
    return 1;
}

static int dev_copy(struct gfx_surface *d, const struct gfx_rect *r, const struct gfx_surface *s, int sx, int sy)
{
    u32 bytes = (u32)r->w * (d->fmt.bpp / 8u);
    s32 soff;
    int j;
    if (!on(d))
        return 0;
    if (s->dev) {                               /* VRAM to VRAM */
        if ((soff = vram_off(s)) < 0) {
            give();
            return 0;
        }
        engine_copy_from((u32)soff, (int)(s->pitch / (s->fmt.bpp / 8u)), sx, sy, r->x, r->y, r->w, r->h);
    } else {                                    /* memory to VRAM: rows from the CPU */
        if (bytes > sizeof row_buf || !engine_image_begin(r->x, r->y, r->w, r->h)) {
            give();
            return 0;
        }
        for (j = 0; j < r->h; j++) {
            memcpy(row_buf, s->pix + (u32)(sy + j) * s->pitch + (u32)sx * (s->fmt.bpp / 8u), bytes);
            engine_iload_row(row_buf);
        }
        engine_iload_end();
    }
    give();
    return 1;
}

static int dev_mono(struct gfx_surface *s, const struct gfx_rect *r, int x, int y, const unsigned char *bits, int w, int h,
                    unsigned stride, unsigned fg, unsigned bg)
{
    if (w > 4096 || !on(s))                     /* (wider: the HAL's limit, the software's to draw) */
        return 0;
    engine_set_clip(r->x, r->y, r->x + r->w, r->y + r->h);
    engine_mono(x, y, w, h, bits, (int)stride, fg, bg == GFX_NONE ? 0 : bg, bg == GFX_NONE ? MGA_MONO_TRANSPARENT : 0);
    engine_set_clip(0, 0, m.cur.pitch_px, s->h);
    give();
    return 1;
}

static void dev_sync(const struct gfx_surface *s)
{
    (void)s;
    mga_display_sync();
}

static const struct gfx_dev engine_dev = { dev_fill, dev_copy, dev_mono, dev_sync };

/* ---- (K5c, loadable-drivers-plan.md) The family as a loadable graphics module: its table (mgamod.h), whose calls the
   kernel's mgadisp.h passes on (kernel/gfx/mgashim.c); mga_dev, mga_gpu_card and mga_present_card the kernel's objects,
   these the hooks behind them (mga_dev by name above: the kernel's, one device). Its start does mga_display_init's
   work (the card found, placed, not refused: bench C's unplaced PCI G450 beside its ViRGE isn't claimed) and claims
   the PC for the Matrox, first of the graphics modules (order 0: the kernel's Matrox came first before K5c too). */
static const struct mga_ops ops_tab = {
    sizeof ops_tab, mga_own_max_khz, mga_own_mode, mga_dos_start, mga_zoomed, mga_zoom_reset, mga_own_read,
    mga_display_up, mga_clocks_config, mga_clocks_leave, mga_clocks_now, mga_engine_quiet, mga_display_down,
    mga_display_on, mga_display_sync, mga_cursor_image, mga_cursor, mga_cursor_state, mga_store_alloc, mga_store_free,
    mga_store_dev, mga_store_limit, mga_card, mga_desktop_card, mga_regs_phys, mga_engine_lend, mga_engine_lent,
    mga_handover, mga_display_stat, mga_text_clock, mga_is, mga_app_vram, mga_app_vram_free, mga_app_block,
    mga_app_gone, mga_vram_ptr, mga_scanout, mga_scanout_phys, mga_mode_begin, mga_mode_end, mga_vram_size,
    mga_app_next, &engine_dev, &gpu_tab, &present_tab };

static int kstart(void)
{
    mga_display_init(boot_info());
    return m.found ? 0 : -1;
}

static const struct gfx_mod gops = { sizeof gops, 0, 0, 0, 0, 0, 0, 0, 0, 0, &ops_tab };

const struct kmod glos_kmod = { KMOD_MAGIC, KMOD_ABI, KMOD_GFX, 0, 0, "mga", kstart, &gops };
