/* The display (PRD §9.1; docs/milestones-m6.md step C): the screen as a
 * surface for the 2D library.
 *
 * One screen is driven, through the video BIOS's VBE: a mode with a linear
 * framebuffer, at the size and depth GLOS.CFG's [display] asks for (mode =
 * 640x480x8) or `glos display on WxHxBPP` does. The BIOS calls are nested
 * real-mode calls on the VM thread, made when the stub asks for its next
 * job (nothing else is in the BIOS then) or from a session's own start and
 * end. The mode is found by its description, not its number: the BIOS's
 * mode list (4F00h) if there is room to ask for it, VESA's numbers 100h to
 * 1FFh otherwise, each described by 4F01h. 16 bits means 5-6-5, or 5-5-5
 * where that is all the card has. The framebuffer is mapped into the
 * kernel at FB_BASE.
 *
 * At 8 bits the DAC is loaded with the GLOS palette (gfx/pal.c), 8 bits a
 * colour if the BIOS can switch the DAC to that (4F08h), 6 otherwise.
 *
 * A session has the screen to itself (PRD §6.9): text mode 3 is set before
 * it starts, and the desktop's mode again when it has ended, when the
 * painter draws everything again (the window manager's composer, from the
 * windows' own pixels; until there is one, whatever was shown last). A
 * program marked as a GLOS app (vm/session.c) starts with the desktop on.
 *
 * While the desktop has the screen nothing else may draw on it. A program's
 * video BIOS calls are answered here instead (display_quiet(): an app's
 * console output goes to its job, not to the BIOS's teletype, which on a
 * Matrox card writes into a VBE mode's framebuffer), and the VGA's own
 * memory at A0000h-BFFFFh is out of reach (mm_vga_hide()). A mode set by a
 * program that is still starting, marked as an app, says it is a session
 * after all: it gets the screen.
 *
 * glos shot sees the desktop as any VBE mode (the mode sets go through
 * rm_call(), which tells it). */
#include <string.h>

#include "glos/bootinfo.h"
#include "display.h"
#include "gfxmod.h"
#include "gpu.h"
#include "dpmi.h"
#include "arch.h"
#include "session.h"
#include "agent.h"
#include "io.h"
#include "kcfg.h"
#include "kprintf.h"
#include "mgadisp.h"
#include "own.h"
#include "shot.h"
#include "mixer.h"
#include "mm.h"
#include "pci.h"
#include "present.h"
#include "radeon.h"
#include "timing.h"
#include "mode/edid.h"
#include "mode/timing.h"
#include "sched.h"
#include "timer.h"
#include "vm.h"
#include "rg/settle.h"
#include "rg/vramres.h"
#include "gpucard.h"
#include "rage/r128.h"
#include "radeon/radeon.h"
#include "kmod.h"

void gfx_testcard(struct gfx_surface *s);

static struct {
    u8 on;                              /* the screen is in the desktop's mode */
    u8 held;                            /* ... but for a session, which has it in text mode */
    u8 ask;                             /* 1 + DISPLAY_: what the VM thread is to do */
    u8 turning;                         /* ... and it is doing it now: w, h, bpp and mode are that change's */
    u8 next;                            /* 1 + DISPLAY_: asked for meanwhile, taken up at that one's end ... */
    u16 next_w, next_h, next_bpp;       /* ... with its mode */
    u8 dac;                             /* bits a colour in the DAC, at 8 bits a pixel */
    u16 w, h, bpp;                      /* the mode wanted */
    u16 mode;                           /* its VBE number */
    u32 phys;
    struct gfx_surface fb;
    void (*paint)(struct gfx_surface *fb);      /* who draws the whole screen now ... */
    void (*home)(struct gfx_surface *fb);       /* ... and when it isn't the test card's */
    void (*evict)(void);                        /* ... and whose pixels are to leave the card's memory first */
    u8 trap;                                    /* a console job runs in a window: the VGA out of reach (M9) */
    u8 list_ask, listed;                        /* the modes: to be listed by the VM thread; listed */
    u8 power_ask;                               /* 1 + the DPMS state the VM thread is to set */
    u8 power, power_can, power_known;           /* the screen's power now (DISPLAY_POWER_); what the card can; asked */
    u32 nmodes;
    struct display_mode modes[DISPLAY_MODES];
    struct waitq asked;                         /* whoever waits for the list or the power */
    /* A mode of its own for a full-screen window of another size than the desktop's (display_app_mode): */
    u16 app_w, app_h;                           /* the size the card is in now; 0: the desktop's own mode */
    u16 want_w, want_h;                         /* ... and the one asked for */
    u16 bad_w, bad_h;                           /* a size the card had no mode for, or would not set */
    u8 app_ask;                                 /* the VM thread is to make it so */
    void (*app_done)(void);                     /* ... and tell this when it has */
    /* The refresh rate ([display] refresh, G2): */
    u16 vbe_ver;                                /* the BIOS's VBE (0300h: 3.0, which takes CRTC timings) */
    u8 edid_asked;                              /* the monitor's EDID read (once) ... */
    struct edid_limits edid;                    /* ... and its limits */
    /* The monitor (display modes M1: docs/v1/display-modes.md): its EDID whole, as RetroGPU's mode/edid.c reads it */
    u8 edid_src;                                /* 0 none, 1 the monitor's, 2 an override file's */
    u32 edid_len;
    u8 edid_raw[4 * EDID_BLOCK];                /* the base block and up to three extension blocks */
    struct edid_info mon;
    char edid_file[96];                         /* (2) the override's path */
    /* (M5) The monitor's own EDID, kept beside the one in use (an override's), and an override to be written: */
    u32 mon_len;                                /* (0: the monitor gave none) */
    u8 mon_raw[4 * EDID_BLOCK];
    struct edid_info mon_own;                   /* (its parse: a size only an override lists is a custom one) */
    char mon_maker[4];
    u16 mon_product;
    u8 edid_ask;                                /* 1 write edid_new as the override, 2 take it away */
    int edid_result;                            /* ... 0 done, -2 not written */
    u8 edid_changed;                            /* ... the desktop's mode set again */
    u32 edid_new_len;
    u8 edid_new[4 * EDID_BLOCK];
    /* Modes GLOS times itself (display modes M3: a Matrox G100-G400, RetroGPU's hal/src/crtc.c): the sizes the
       BIOS lacks that the monitor has or takes, each with its timing; the one the desktop is in (-1: a BIOS's) */
    struct own_mode { u16 w, h; u8 zoom, kind, centred; struct hal_timing t; } own[48];
    u32 nown;
    int own_i;
    u32 pll_ref;                                /* the pixel PLL's reference, kHz (measured once; 0: not yet) */
    u32 own_pclk;                               /* the clock the PLL made for the mode now */
    u32 own_pitch;                              /* ... its pitch (bytes) */
    u16 hz;                                     /* the refresh the card was set to, in hundredths of a Hz (0: the
                                                   BIOS's own) */
    /* (M6) Quarter modes drawn doubled, for a card without a mode setter of GLOS's (or [display] quarter = draw):
       the desktop's surface (fb) in memory at the quarter size, each change copied twice as large into the BIOS's
       mode of the whole size (real). */
    struct drawn_mode { u16 w, h, bw, bh; } dm[16];
    u32 ndm;
    u8 drawn;                                   /* the desktop is in one now */
    struct gfx_surface real;
    void *half;
    u32 half_bytes;
    u8 own_live;                                /* GLOS's own timing is on the card now (own_set's), not the BIOS's */
    /* (the presents under way, and a half given back during one: half_free, display_present) */
    volatile u32 presenting;
    void *half_old;
    u32 half_old_bytes;
    /* (M7) GLOS's own modes in a DPMI program's VBE: each own mode (own[]) at each depth the BIOS has a mode of
       with a linear framebuffer (its base: set first, then GLOS's timing), under a number the BIOS doesn't use. */
    struct dos_mode { u16 num, w, h, base; u8 bpp, own; u32 pitch; } dosm[64];
    u32 ndos;
    u16 dos_base[3];                            /* the BIOS's mode of 8, 16 (5-6-5) and 32 bits: 640x480 first */
    u32 vbe_mem;                                /* the card's memory, bytes (4F00h's) */
    u32 dos_cur;                                /* the one a program set, its index + 1 (0: none, or the BIOS's) */
    u32 dos_x, dos_y;                           /* its display start (4F07h) */
    /* (M10) The PC's own text screen at a size of [shell] text_mode's (the console's, with no desktop). */
    volatile u32 text_ask;                      /* columns << 16 | rows asked for (0: none) */
    u8 prelist;                                 /* (M7) list_ask is the start's own, with no desktop: it gives way */
    u8 cfg_settled;                             /* (K5a) GLOS.CFG read: display_cfg_settled has run */
    u8 late_ask;                                /* (K5b) a module came after the desktop's mode set: its engine now */
    u8 fell_back;                               /* (K5c) a mode set before the modules fell back from fell_w x fell_h */
    u8 gfx_followup;                            /* (K5c) the modules came during a mode set: gfx_followup after it */
    u16 fell_w, fell_h, fell_bpp;
    u8 text_have;                               /* (M10) the BIOS's VESA text modes: 132x25 1, 132x43 2, 132x50 4 */
    u8 text_bad;                                /* ... those the monitor refused (their rate measured): the same bits;
                                                   8: native, 16: 80x30 and 80x60 (GLOS's timings) */
    int text_result;
    u8 text_wide;                               /* a text mode GLOS set other than 80x25 is on */
} d;

/* The VGA's memory as the desktop leaves it: hidden behind a spare frame, or not there (a console job's). */
static int hidden(void) { return d.on && !d.held ? (d.trap ? 2 : 1) : 0; }

static u32 le16(const u8 *p) { return p[0] | (u32)p[1] << 8; }
static u32 le32(const u8 *p) { return le16(p) | le16(p + 2) << 16; }

/* INT 10h on the stub's spare stack, with the VGA's memory in reach for it:
   1 if the BIOS answers 004Fh. */
/* (2026-12-22, DOS-GL's P3: GLOS-WARN vif-stuck twice at the SiS video BIOS's mode sets) GLOS's own call into the
   video BIOS under way: the stretch with interrupts off is the BIOS's, even where it began in the stub that called it
   (008ch), outside C000h-C7FFh. vdev.c's watch says it, not warns of it. */
static volatile u8 in_bios_call;
int display_bios_call(void) { return in_bios_call; }

static int vbe(struct rmregs *r)
{
    u32 ax = r->eax & 0xFFFF, bx = r->ebx & 0xFFFF;
    int ok;
    r->ss = vm.loader_cs;
    r->sp = (u16)vm.bi->kill_sp;
    r->flags = 2;
    own_bios_mode_before(ax);                   /* (a ViRGE's 24-bit streams off first: own.c) */
    if (ax == 0x4F02)
        r->ebx = own_bios_bx(r->ebx);           /* (M8: a BIOS with no linear framebuffer isn't asked for one) */
    mm_vga_hide(0);
    in_bios_call = 1;
    ok = rm_call(0, r, RM_INT, 0x10, 0, 0) == 0 && (r->eax & 0xFFFF) == 0x004F;
    in_bios_call = 0;
    own_bios_mode_done(ax, bx);                 /* (Matrox's zoom off, M7; the ViRGE's window, M8) */
    mm_vga_hide(hidden());
    return ok;
}

/* 4F01h's first 64 bytes for a mode, through the stub's EXEC buffers (256
   bytes that nothing reads meanwhile: lent and put back, as glos shot does). */
static int describe_bios(u32 mode, u8 *info);

/* (2026-12-24, athlon64's X1650: every mode set from a running desktop was no-mode, the BIOS describing all 76 modes
   but none fitting, while the same set from text mode worked: an ATI BIOS's 4F01h answers from the card's state,
   which the desktop holds) The BIOS's list and each mode's description as it gave them at the first listing (the VM
   thread, at the start, in text mode), the answers every later lookup takes; a mode not seen then is asked for. */
static struct { u16 num; u8 ok; u8 m[64]; } vbe_cache[160];
static u32 vbe_ncache, vbe_nlist;
static u16 vbe_list[128];
static u8 vbe_frozen;

static int describe(u32 mode, u8 *info)
{
    if (vbe_frozen) {
        u32 i;
        for (i = 0; i < vbe_ncache; i++)
            if (vbe_cache[i].num == mode) {
                if (vbe_cache[i].ok)
                    memcpy(info, vbe_cache[i].m, 64);
                return vbe_cache[i].ok;
            }
    }
    return describe_bios(mode, info);
}

static int describe_bios(u32 mode, u8 *info)
{
    u32 off = __builtin_offsetof(struct stub_data, path), buf = vm_lin(vm.loader_cs, off);
    struct rmregs r;
    u8 keep[256];
    int ok;
    memcpy(keep, vm_ptr(buf), 256);
    memset(vm_ptr(buf), 0, 256);
    memset(&r, 0, sizeof r);
    r.eax = 0x4F01;
    r.ecx = mode;
    r.es = vm.loader_cs;
    r.edi = off;
    ok = vbe(&r);
    if (ok) {
        memcpy(info, vm_ptr(buf), 64);
        own_lfb_fix(info, d.vbe_mem);           /* (M8: a VBE 1.2 ViRGE's modes, the chip's window as their LFB) */
    }
    if (!vbe_frozen && vbe_ncache < ARRAY_SIZE(vbe_cache)) {
        vbe_cache[vbe_ncache].num = (u16)mode, vbe_cache[vbe_ncache].ok = (u8)(ok != 0);
        if (ok)
            memcpy(vbe_cache[vbe_ncache].m, info, 64);
        vbe_ncache++;
    }
    memcpy(vm_ptr(buf), keep, 256);
    return ok;
}

/* VBE 3.0's calls (4F0Bh, 4F02h with CRTC timings, 4F15h) get a block of DOS's memory for the call: their stack
   (the stub's spare 256 bytes, which the older calls fit in, are too few for these: 86Box's G400 BIOS ran past
   them into the stub's code below, and GLOS's way out printed half a line and hung) and their buffers (the CRTC
   block at 0, the EDID at 100h); given back after it. BIG_PARAS 4 KB, the stack's top at its end. */
#define BIG_PARAS 0x100

static u32 big_get(void)                        /* its segment, or 0 */
{
    struct rmregs r;
    memset(&r, 0, sizeof r);
    r.eax = 0x4800;
    r.ebx = BIG_PARAS;
    r.ss = vm.loader_cs;
    r.sp = (u16)vm.bi->kill_sp;
    r.flags = 2;
    if (rm_call(0, &r, RM_INT, 0x21, 0, 0) != 0 || (r.flags & FL_CF))
        return 0;
    return r.eax & 0xFFFF;
}

static void big_put(u32 seg)
{
    struct rmregs r;
    memset(&r, 0, sizeof r);
    r.eax = 0x4900;
    r.es = (u16)seg;
    r.ss = vm.loader_cs;
    r.sp = (u16)vm.bi->kill_sp;
    r.flags = 2;
    rm_call(0, &r, RM_INT, 0x21, 0, 0);
}

static int vbe_big(struct rmregs *r, u32 seg)   /* INT 10h on the block's stack: 1 if the BIOS answers 004Fh */
{
    int ok;
    u32 ax = r->eax & 0xFFFF, bx = r->ebx & 0xFFFF;
    r->ss = (u16)seg;
    r->sp = BIG_PARAS * 16 - 2;
    r->flags = 2;
    own_bios_mode_before(ax);
    if (ax == 0x4F02)
        r->ebx = own_bios_bx(r->ebx);
    mm_vga_hide(0);
    ok = rm_call(0, r, RM_INT, 0x10, 0, 0) == 0 && (r->eax & 0xFFFF) == 0x004F;
    own_bios_mode_done(ax, bx);                 /* (as vbe's) */
    mm_vga_hide(hidden());
    return ok;
}

/* One EDID block (VBE/DDC, 4F15h BL=01h, DX its number) to seg:at. 1 if the BIOS answers 004Fh. */
static int edid_block(u32 seg, u32 n, u32 at)
{
    struct rmregs r;
    int ok;
    memset(&r, 0, sizeof r);
    r.eax = 0x4F15;
    r.ebx = 0x01;
    r.edx = n;
    r.es = (u16)seg;
    r.edi = at;
    vm.bios_slow = 1;                           /* (the BIOS's I2C keeps interrupts off: 86Box's G400, over 50 ms) */
    ok = vbe_big(&r, seg);
    vm.bios_slow = 0;
    return ok;
}

static int dos21(struct rmregs *r, u32 seg)     /* INT 21h on the block's stack: 0, or -1 (CF) */
{
    r->ss = (u16)seg;
    r->sp = BIG_PARAS * 16 - 2;
    r->flags = 2;
    return rm_call(0, r, RM_INT, 0x21, 0, 0) == 0 && !(r->flags & FL_CF) ? 0 : -1;
}

/* An override in place of the monitor's EDID, as CRU's is for Windows (display modes M1; the editor writes it, M5):
   EDID\MMMPPPP.BIN in GLOS's folder (the monitor's maker and product code: CRU's exported .bin files serve), or
   EDID\DEFAULT.BIN for a monitor that says nothing. Read through DOS into the block (its path at 900h, its bytes
   at A00h: four blocks at most). 1 if one was read and is a good EDID. */
static int edid_override(u32 seg)
{
    static struct edid_info o;
    char dir[64];
    u8 *buf = vm_ptr((seg << 4) + 0xA00);
    struct rmregs r;
    u32 got;
    u16 h;
    kcfg_dir(dir, sizeof dir);
    if (d.mon_len)
        ksnprintf(d.edid_file, sizeof d.edid_file, "%s\\EDID\\%s%04x.BIN", dir, d.mon_maker, d.mon_product);
    else
        ksnprintf(d.edid_file, sizeof d.edid_file, "%s\\EDID\\DEFAULT.BIN", dir);
    memcpy(vm_ptr((seg << 4) + 0x900), d.edid_file, strlen(d.edid_file) + 1);
    memset(&r, 0, sizeof r);
    r.eax = 0x3D00, r.ds = (u16)seg, r.edx = 0x900;
    if (dos21(&r, seg) != 0)
        return 0;                               /* (none: the monitor's own) */
    h = (u16)r.eax;
    memset(&r, 0, sizeof r);
    r.eax = 0x3F00, r.ebx = h, r.ecx = sizeof d.edid_raw, r.ds = (u16)seg, r.edx = 0xA00;
    got = dos21(&r, seg) == 0 ? (r.eax & 0xFFFF) : 0;
    memset(&r, 0, sizeof r);
    r.eax = 0x3E00, r.ebx = h;
    dos21(&r, seg);
    if (got < EDID_BLOCK || edid_parse(buf, got, &o) != 0) {
        kprintf("GLOS-DISPLAY edid override=\"%s\" bytes=%u not-a-good-edid\n", d.edid_file, got);
        return 0;
    }
    memcpy(d.edid_raw, buf, got);
    d.edid_len = got;
    d.mon = o;
    d.edid_src = 2;
    kprintf("GLOS-DISPLAY edid override=\"%s\" bytes=%u\n", d.edid_file, got);
    return 1;
}

/* The monitor's EDID (VBE/DDC, 4F15h BL=01h: block 0, then the extension blocks it says follow, three at most)
   into the block at 100h (1 KB filled with A5h first: how far the BIOS wrote is logged if past the 128 bytes),
   parsed whole (RetroGPU's mode/edid.c), or an override's in its place. Asked once, at the first mode set (a
   monitor plugged in later is seen at GLOS's next start). */
static void list_modes(void);
#define MODE_NOBASE 0x7FFFu    /* (12-21) d.mode for GLOS's own mode with no BIOS mode beneath (own_nobase: the Permedia 2) */
static void own_list(void);
static void drawn_list(void);
static void edid_take(u32 seg);
static int own_find(u32 w, u32 h);

static void edid_read(u32 seg)
{
    u8 *b = vm_ptr((seg << 4) + 0x100);
    u32 i, wrote = 0, blocks = 1;
    int ok;
    if (d.edid_asked)
        return;
    d.edid_asked = 1;
    memset(b, 0xA5, 1024);
    ok = edid_block(seg, 0, 0x100);
    for (i = 1024; i > 128; i--)
        if (b[i - 1] != 0xA5) {
            wrote = i;
            break;
        }
    if (wrote)
        kprintf("GLOS-DISPLAY edid bios-wrote=%u\n", wrote);
    memset(&d.mon, 0, sizeof d.mon);
    d.mon.preferred = -1;
    if (ok && edid_parse(b, EDID_BLOCK, &d.mon) == 0) {
        blocks = 1 + (d.mon.blocks < 3 ? d.mon.blocks : 3);
        for (i = 1; i < blocks; i++)
            if (!edid_block(seg, i, 0x100 + EDID_BLOCK * i)) {
                blocks = i;
                break;
            }
        memcpy(d.mon_raw, b, blocks * EDID_BLOCK);
        d.mon_len = blocks * EDID_BLOCK;
    } else if (ok) {
        kprintf("GLOS-DISPLAY edid monitor-block-bad\n");
    }
    edid_take(seg);
}

/* The EDID in use made again (the VM thread, the block at seg): the monitor's own, then an override in its place;
   its limits; the modes listed again if they were. */
static void edid_take(u32 seg)
{
    memset(&d.mon, 0, sizeof d.mon);
    d.mon.preferred = -1;
    d.edid_src = 0;
    d.edid_len = 0;
    memset(&d.edid, 0, sizeof d.edid);
    if (d.mon_len) {
        memcpy(d.edid_raw, d.mon_raw, d.mon_len);
        d.edid_len = d.mon_len;
        edid_parse(d.edid_raw, d.edid_len, &d.mon);
        d.mon_own = d.mon;
        memcpy(d.mon_maker, d.mon.maker, 4);
        d.mon_product = d.mon.product;
        d.edid_src = 1;
    }
    edid_override(seg);
    if (!d.edid_src) {
        struct hal_timing n;
        /* (m7-lvds: a laptop's panel says nothing over DDC; its own size and timing from the video BIOS, as the
           setter has them, stand for the monitor's: its one timed mode, digital, no limits) */
        if (own_panel(&n)) {
            d.mon.nmodes = 1, d.mon.preferred = 0, d.mon.digital = 1;
            d.mon.modes[0].w = n.h_active, d.mon.modes[0].h = n.v_active, d.mon.modes[0].mhz = hal_timing_mhz(&n);
            d.mon.modes[0].source = EDID_SRC_DTD, d.mon.modes[0].flags = EDID_M_TIMED, d.mon.modes[0].t = n;
            memcpy(d.mon.maker, "LCD", 4);
            d.edid_src = 3;
        }
    }
    if (!d.edid_src) {
        kprintf("GLOS-DISPLAY edid none\n");
        if (d.listed)
            list_modes();
        return;
    }
    edid_limits_of(&d.mon, &d.edid);
    if (d.edid.range)
        kprintf("GLOS-DISPLAY edid name=\"%s\" %s v=%u-%u h=%u-%u pclk=%u\n", d.edid.name,
                d.edid.digital ? "digital" : "analogue", d.edid.vmin, d.edid.vmax, d.edid.hmin, d.edid.hmax,
                d.edid.pclk_max);
    else
        kprintf("GLOS-DISPLAY edid name=\"%s\" %s no-range\n", d.edid.name, d.edid.digital ? "digital" : "analogue");
    if (d.listed)                               /* (the list made before the monitor was read: again, with its modes) */
        list_modes();
    if (d.mon.preferred >= 0) {
        const struct edid_mode *m = &d.mon.modes[d.mon.preferred];
        kprintf("GLOS-DISPLAY monitor maker=%s product=%04x native=%ux%u@%u.%03u modes=%u blocks=%u from=%s\n",
                d.mon.maker, d.mon.product, m->w, m->h, m->mhz / 1000, m->mhz % 1000, d.mon.nmodes,
                d.edid_len / EDID_BLOCK, d.edid_src == 2 ? "override" : d.edid_src == 3 ? "panel" : "monitor");
    } else {
        kprintf("GLOS-DISPLAY monitor maker=%s product=%04x native=none modes=%u blocks=%u from=%s\n", d.mon.maker,
                d.mon.product, d.mon.nmodes, d.edid_len / EDID_BLOCK,
                d.edid_src == 2 ? "override" : d.edid_src == 3 ? "panel" : "monitor");
    }
}

static const char *const edid_src_name[] = { "", "detailed", "established", "established-III", "standard",
                                             "CVT-code", "CEA-861", "CEA-861-detailed" };

u32 display_monitor(char *buf, u32 max)
{
    const struct edid_info *e = &d.mon;
    u32 n, i;
    if (!d.edid_src || max < 200)
        return 0;
    n = (u32)ksnprintf(buf, max, "monitor %s maker=%s product=%04x serial=%08x name=\"%s\" %s size=%ux%ucm edid=%u.%u"
                       " blocks=%u cea=%u\n", d.edid_src == 2 ? "override" : "own", e->maker, e->product, e->serial,
                       e->name, e->digital ? "digital" : "analogue", e->width_cm, e->height_cm, e->version,
                       e->revision, d.edid_len / EDID_BLOCK, e->cea_blocks);
    if (d.edid_src == 2)
        n += (u32)ksnprintf(buf + n, max - n, "override %s\n", d.edid_file);
    if (e->has_limits)
        n += (u32)ksnprintf(buf + n, max - n, "limits v=%u-%u Hz h=%u-%u kHz pclk=%u MHz\n", e->vmin, e->vmax,
                            e->hmin, e->hmax, e->max_pclk_khz / 1000);
    for (i = 0; i < e->nmodes && n + 160 < max; i++) {
        const struct edid_mode *m = &e->modes[i];
        n += (u32)ksnprintf(buf + n, max - n, "%s %ux%u%s %u.%03u Hz %s%s%s%s", (int)i == e->preferred ? "native" : "mode",
                            m->w, m->h, (m->flags & EDID_M_INTERLACE) ? "i" : "", m->mhz / 1000, m->mhz % 1000,
                            edid_src_name[m->source < 8 ? m->source : 0], (m->flags & EDID_M_NATIVE) ? " tv-native" : "",
                            (m->flags & EDID_M_RB) ? " reduced-blanking" : "", m->source == EDID_SRC_CEA_VIC ? " vic=" : "");
        if (m->source == EDID_SRC_CEA_VIC)
            n += (u32)ksnprintf(buf + n, max - n, "%u", m->vic);
        if (m->flags & EDID_M_TIMED)
            n += (u32)ksnprintf(buf + n, max - n, " pclk=%u total=%ux%u h=%c v=%c",
                                m->t.pclk_khz, hal_timing_htotal(&m->t), hal_timing_vtotal(&m->t),
                                (m->t.flags & HAL_T_HPOS) ? '+' : '-', (m->t.flags & HAL_T_VPOS) ? '+' : '-');
        n += (u32)ksnprintf(buf + n, max - n, "\n");
    }
    if (e->dropped)
        n += (u32)ksnprintf(buf + n, max - n, "dropped %u\n", e->dropped);
    return n;
}

u32 display_edid_text(char *buf, u32 max)
{
    static const char hex[] = "0123456789ABCDEF";
    u32 n = 0, i;
    if (!d.edid_src)
        return 0;
    for (i = 0; i < d.edid_len && n + 4 < max; i++) {
        buf[n++] = hex[d.edid_raw[i] >> 4];
        buf[n++] = hex[d.edid_raw[i] & 15];
        buf[n++] = (i % 16 == 15 || i + 1 == d.edid_len) ? '\n' : ' ';
    }
    return n;
}

u32 display_edid_get(int own, u8 *out, u32 room, u32 *from, char maker[4], u32 *product, char *file, u32 file_room)
{
    u32 f = irq_save(), n = own ? d.mon_len : d.edid_len;
    if (n > room)
        n = room;
    memcpy(out, own ? d.mon_raw : d.edid_raw, n);
    *from = own ? (d.mon_len ? 1 : 0) : d.edid_src;
    memcpy(maker, d.mon_len ? d.mon_maker : "", d.mon_len ? 4 : 1);
    *product = d.mon_len ? d.mon_product : 0;
    if (file_room) {
        u32 k = strlen(d.edid_file);
        if (!k) {                               /* (not read yet: the name it will have) */
            char dir[64];
            kcfg_dir(dir, sizeof dir);
            ksnprintf(d.edid_file, sizeof d.edid_file, "%s\\EDID\\DEFAULT.BIN", dir);
            k = strlen(d.edid_file);
        }
        if (k >= file_room)
            k = file_room - 1;
        memcpy(file, d.edid_file, k);
        file[k] = 0;
    }
    irq_restore(f);
    return n;
}

int display_edid_set(const u8 *bytes, u32 len, u32 *changed)
{
    struct edid_info *o;
    u32 f, until = timer_ticks() + 10 * 1024u;
    int r;
    *changed = 0;
    if (len) {
        if (len > sizeof d.edid_new || len % EDID_BLOCK || !(o = kmalloc(sizeof *o)))
            return -1;
        r = edid_parse(bytes, len, o);
        kfree(o);
        if (r != 0)
            return -1;
    }
    f = irq_save();
    while (d.edid_ask && thread_wait(waitq_named(&d.asked, "display"), until))
        ;
    if (d.edid_ask) {
        irq_restore(f);
        return -3;
    }
    memcpy(d.edid_new, bytes, len);
    d.edid_new_len = len;
    d.edid_ask = len ? 1 : 2;
    vm_kick();
    while (d.edid_ask && thread_wait(waitq_named(&d.asked, "display"), until))
        ;
    r = d.edid_ask ? -3 : d.edid_result;
    *changed = d.edid_changed;
    irq_restore(f);
    return r;
}

/* (M5, the VM thread) The override written (EDID\ made first) or deleted, through DOS in the block (its path at
   900h, the bytes at A00h, as edid_override reads it); the EDID read again, the modes listed again; the desktop's
   mode set again if GLOS times it and its timing changed. */
static void edid_turn(void)
{
    u32 seg = big_get();
    struct rmregs r;
    struct hal_timing was;
    u8 was_zoom = 0;
    int oi;
    char dir[64];
    d.edid_result = -2, d.edid_changed = 0;
    if (!seg)
        return;
    if (!d.edid_asked)
        edid_read(seg);                         /* (the monitor read first: the override's name is its) */
    kcfg_dir(dir, sizeof dir);
    ksnprintf((char *)vm_ptr((seg << 4) + 0x900), 128, "%s\\EDID", dir);
    memset(&r, 0, sizeof r);
    if (d.edid_ask == 1) {
        r.eax = 0x3900, r.ds = (u16)seg, r.edx = 0x900;
        dos21(&r, seg);                         /* (made; or there already) */
    }
    memcpy(vm_ptr((seg << 4) + 0x900), d.edid_file, strlen(d.edid_file) + 1);
    memset(&r, 0, sizeof r);
    if (d.edid_ask == 2) {
        r.eax = 0x4100, r.ds = (u16)seg, r.edx = 0x900;
        d.edid_result = dos21(&r, seg) == 0 || (r.eax & 0xFFFF) == 2 ? 0 : -2;  /* (none there: as good as gone) */
    } else {
        r.eax = 0x3C00, r.ecx = 0, r.ds = (u16)seg, r.edx = 0x900;
        if (dos21(&r, seg) == 0) {
            u16 h = (u16)r.eax;
            memcpy(vm_ptr((seg << 4) + 0xA00), d.edid_new, d.edid_new_len);
            memset(&r, 0, sizeof r);
            r.eax = 0x4000, r.ebx = h, r.ecx = d.edid_new_len, r.ds = (u16)seg, r.edx = 0xA00;
            d.edid_result = dos21(&r, seg) == 0 && (r.eax & 0xFFFF) == d.edid_new_len ? 0 : -2;
            memset(&r, 0, sizeof r);
            r.eax = 0x3E00, r.ebx = h;
            dos21(&r, seg);
        }
    }
    kprintf("GLOS-DISPLAY edid %s file=\"%s\" bytes=%u%s\n", d.edid_ask == 2 ? "cleared" : "written", d.edid_file,
            d.edid_ask == 2 ? 0 : d.edid_new_len, d.edid_result ? " error=dos" : "");
    if (d.own_i >= 0)
        was = d.own[d.own_i].t, was_zoom = d.own[d.own_i].zoom;
    edid_take(seg);
    if (!d.listed)
        list_modes();
    big_put(seg);
    if (d.own_i >= 0) {                         /* (the desktop's own mode: its place in the new list) */
        oi = own_find(d.w, d.h);
        if (oi >= 0 && d.own[oi].zoom == was_zoom && !memcmp(&d.own[oi].t, &was, sizeof was)) {
            d.own_i = oi;
        } else if (d.on && !d.held && !d.app_w) {
            d.own_i = oi;
            if (oi < 0)
                d.mode = 0;                     /* (gone: the size found anew, the BIOS's or 640x480) */
            d.edid_changed = 1;
            kprintf("GLOS-DISPLAY edid desktop-again %ux%ux%u\n", d.w, d.h, d.bpp);
        } else {
            d.own_i = oi;
            if (oi < 0)
                d.mode = 0;
        }
    }
}

/* [display] refresh: the rate asked for in Hz, 0 for the BIOS's own (auto). */
static u32 refresh_wanted(void)
{
    char v[8];
    u32 hz = 0, i;
    if (kcfg_get("display", "refresh", v, sizeof v) < 0)
        return 0;
    for (i = 0; v[i] >= '0' && v[i] <= '9'; i++)
        hz = hz * 10 + (u32)(v[i] - '0');
    return v[i] ? 0 : hz;
}

/* 4F02h (r: its EAX and EBX as the caller has them), at the refresh asked for where VBE 3.0 and the monitor allow:
   the GTF timings for w x h at that rate, the clock made the card's nearest (4F0Bh), checked against the EDID's
   limits, given as a CRTCInfoBlock (BX bit 11, ES:DI: the block's start), all on the block's stack. Else, or if
   the BIOS refuses them, the BIOS's own timings, said why. 1 if the BIOS answers 004Fh. */
static int vbe_set(struct rmregs *r, u32 w, u32 h)
{
    u32 hz = refresh_wanted(), mode = r->ebx & 0x1FF, bx = r->ebx, seg = 0;
    const char *why = 0;
    struct timing t;
    struct rmregs c;
    int ok;
    d.hz = 0;
    if (!d.edid_asked && (seg = big_get()) != 0) {     /* (the monitor, once: display modes M1) */
        edid_read(seg);
        big_put(seg);
        seg = 0;
    }
    if (!hz)
        return vbe(r);
    if (d.vbe_ver < 0x300)
        why = "the card's BIOS is not VBE 3.0";
    else if (timing_gtf(w, h, hz, &t) != 0)
        why = "no timing for that size and rate";
    else if (!(seg = big_get()))
        why = "no DOS memory for the BIOS's stack";
    else {
        edid_read(seg);
        memset(&c, 0, sizeof c);
        c.eax = 0x4F0B;
        c.ecx = t.pclk;
        c.edx = mode;
        if (vbe_big(&c, seg) && c.ecx >= t.pclk / 2 && c.ecx <= t.pclk * 2)
            timing_clock(&t, c.ecx);            /* (the clock the card can make) */
        why = timing_check(&t, &d.edid);
    }
    if (why) {
        if (seg)
            big_put(seg);
        kprintf("GLOS-DISPLAY refresh=bios want=%u reason=\"%s\"\n", hz, why);
        return vbe(r);
    }
    timing_block(&t, vm_ptr(seg << 4));
    r->ebx = bx | 0x0800;
    r->es = (u16)seg;
    r->edi = 0;
    ok = vbe_big(r, seg);
    big_put(seg);
    if (ok) {
        d.hz = t.refresh;
        kprintf("GLOS-DISPLAY refresh=%u.%02u want=%u total=%ux%u pclk=%u h=%ukHz\n", t.refresh / 100u,
                t.refresh % 100u, hz, t.htotal, t.vtotal, t.pclk, (t.pclk / t.htotal + 500) / 1000);
        return 1;
    }
    kprintf("GLOS-DISPLAY refresh=bios want=%u reason=\"the BIOS refused the timings\" ax=%04x\n", hz, r->eax & 0xFFFF);
    memset(r, 0, sizeof *r);
    r->eax = 0x4F02;
    r->ebx = bx;
    return vbe(r);
}

/* n / d by the CPU's own divide, for a quotient that fits in 32 bits (0 if it wouldn't). */
static u32 div64_32(u64 n, u32 d)
{
    u32 q, r;
    if (!d || (u32)(n >> 32) >= d)
        return 0;
    __asm__("divl %4" : "=a"(q), "=d"(r) : "a"((u32)n), "d"((u32)(n >> 32)), "rm"(d));
    return q;
}

/* The start of the next vertical retrace (the VGA's input status, 3DAh bit 3, set), waited for at most `limit`
   of the TSC's cycles: its TSC, or 0. */
static u64 retrace(u64 limit)
{
    u64 t0 = rdtsc(), t;
    u32 was = inb(0x3DA) & 8, now;
    while ((t = rdtsc()) - t0 < limit) {
        now = inb(0x3DA) & 8;
        if (now && !was)
            return t;
        was = now;
    }
    return 0;
}

/* The refresh the card makes, measured (glos display hz): the TSC's rate against the PIT (channel 2's count of
   FFFFh, 54.925 ms, with interrupts off: the kernel's tick count was no good for it, its interrupts held up
   around a mode change and the rate read 86 Hz for 70), then five frames, each from one retrace's start to the
   next's with interrupts off (a retrace's pulse is a few lines long: a thread switched out meanwhile would miss
   it), the middle one taken. Hundredths of a Hz, or 0 (no TSC: a 486; no retrace seen). Interrupts are off for
   up to 60 ms at a time. (A read of 3DAh also resets the attribute controller's flip-flop: a diagnostic, not for
   while a session programs the VGA.) */
u32 display_measure_hz(void);

/* (M8, DOS-GL's review) A mode of GLOS's own timing on the card: its refresh measured (the TSC against the PIT, the
   middle of five frames) against the timing's, twice before it is given up: more than 3% off, the BIOS's mode goes
   back (a clock or a scale wrong on a card: silicon tells what 86Box doesn't). 1 if right, or not measurable. */
static int own_rate_ok(const struct hal_timing *t)
{
    u32 want = hal_timing_mhz(t), got = 0, i;   /* (thousandths of a Hz; hundredths measured) */
    for (i = 0; i < 2; i++) {
        got = display_measure_hz();
        if (!got || !want)
            return 1;                           /* (no TSC: a 486) */
        if (got * 10u * 100u >= want * 97u && got * 10u * 100u <= want * 103u)
            return 1;
    }
    kprintf("GLOS-DISPLAY own error=rate want=%u.%03u got=%u.%02u\n", want / 1000, want % 1000, got / 100, got % 100);
    return 0;
}

u32 display_measure_hz(void)
{
    u32 f, i, k, c, p[5];
    u64 a, b;
    if (!(vm.bi->cpuid_edx & (1u << 4)))
        return 0;
    f = irq_save();
    a = rdtsc();
    pit2_wait();
    c = (u32)(rdtsc() - a);                     /* (the TSC's cycles in 65535 / 1193182 s) */
    irq_restore(f);
    for (i = 0; i < 5; i++) {
        f = irq_save();
        a = retrace(c);                         /* (55 ms: a frame at 18 Hz) */
        b = a ? retrace(c) : 0;
        irq_restore(f);
        if (!a || !b)
            return 0;
        p[i] = (u32)(b - a);
        for (k = i; k && p[k - 1] > p[k]; k--) {
            u32 t = p[k];
            p[k] = p[k - 1], p[k - 1] = t;
        }
    }
    /* 100 x 1193182 / 65535 = 1820.6943: in ten-thousandths, then the hundredths of a Hz */
    return div64_32((u64)c * 18206943u, p[2]) / 10000u;
}

/* [display] refresh changed (config.c): the desktop's mode set again at the new rate, if the desktop has the
   screen (a session's: at its end). */
void display_refresh_changed(void)
{
    if (d.on && !d.held)
        display_ask(DISPLAY_ON, 0, 0, 0);
}

/* How well a mode's description fits what is wanted: 0 not at all, 2 as
   asked, 1 the 5-5-5 mode for 16 bits. */
static u16 fit_w, fit_h;                        /* (0: the desktop's size) */

static int fits(const u8 *m)
{
    u32 attr = le16(m), bpp = m[0x19], model = m[0x1B];
    if ((attr & 0x91) != 0x91 || le16(m + 0x12) != (fit_w ? fit_w : d.w) || le16(m + 0x14) != (fit_h ? fit_h : d.h)
        || m[0x18] != 1 || !le32(m + 0x28))
        return 0;                               /* (supported, graphics, with a linear framebuffer; one plane) */
    if (d.bpp == 8)
        return bpp == 8 && model == 4 ? 2 : 0;
    if (model != 6 && model != 4)               /* direct colour (some BIOSes say packed for it) */
        return 0;
    if (d.bpp == 16)
        return bpp == 16 && m[0x21] == 6 ? 2 : (bpp == 15 || (bpp == 16 && m[0x21] == 5)) ? 1 : 0;
    return bpp == d.bpp ? 2 : 0;
}

/* The BIOS's list of its modes' numbers (4F00h wants 512 bytes, DOS's for a moment): how many, 0 if it gives
   none (the VESA numbers 100h to 1FFh are then tried). */
static u32 bios_modes_bios(u16 *list, u32 max);

static u32 bios_modes(u16 *list, u32 max)
{
    u32 i, n;
    if (vbe_frozen) {
        for (i = 0; i < vbe_nlist && i < max; i++)
            list[i] = vbe_list[i];
        return i;
    }
    n = bios_modes_bios(list, max);
    for (i = 0; i < n && i < ARRAY_SIZE(vbe_list); i++)
        vbe_list[i] = list[i];
    vbe_nlist = i;
    return n;
}

static u32 bios_modes_bios(u16 *list, u32 max)
{
    struct rmregs r;
    u32 n = 0, seg;
    memset(&r, 0, sizeof r);
    r.eax = 0x4800;
    r.ebx = 0x20;
    r.ss = vm.loader_cs;
    r.sp = (u16)vm.bi->kill_sp;
    r.flags = 2;
    if (rm_call(0, &r, RM_INT, 0x21, 0, 0) == 0 && !(r.flags & FL_CF)) {
        u32 lin;
        seg = r.eax & 0xFFFF;
        lin = seg << 4;
        memset(vm_ptr(lin), 0, 512);
        memcpy(vm_ptr(lin), "VBE2", 4);
        memset(&r, 0, sizeof r);
        r.eax = 0x4F00;
        r.es = (u16)seg;
        if (vbe(&r)) {
            u32 p = vm_lin(le16(vm_ptr(lin + 0x10)), le16(vm_ptr(lin + 0x0E)));
            d.vbe_ver = (u16)le16(vm_ptr(lin + 4));
            d.vbe_mem = le16(vm_ptr(lin + 0x12)) << 16;     /* (64 KB blocks) */
            for (; n < max && p < 0x10FFFE && vm_rd16(p) != 0xFFFF; p += 2)
                list[n++] = vm_rd16(p);
        }
        memset(&r, 0, sizeof r);
        r.eax = 0x4900;
        r.es = (u16)seg;
        r.ss = vm.loader_cs;
        r.sp = (u16)vm.bi->kill_sp;
        r.flags = 2;
        rm_call(0, &r, RM_INT, 0x21, 0, 0);
    }
    return n;
}

/* The mode for d.w x d.h x d.bpp, its description in info: its number, or 0. */
static u32 find(u8 *info)
{
    u16 list[128];
    u8 m[64];
    u32 n = bios_modes(list, ARRAY_SIZE(list)), i, best = 0;
    int score = 0, s;
    for (i = 0; i < (n ? n : 0x100); i++) {
        u32 mode = n ? list[i] : 0x100 + i;
        if (describe(mode, m) && (s = fits(m)) > score) {
            score = s;
            best = mode;
            memcpy(info, m, sizeof m);
        }
    }
    return best;
}

/* Every mode the desktop could have (the VM thread, once): graphics with a linear framebuffer, 8, 16 or 32
   bits (5-5-5 counts as 16, as fits() takes it), within what [display] mode allows; by size, then depth. */
/* (M5) Where a size comes from: the monitor's native one, one it lists (an override's alone: custom), or neither
   (the BIOS's, or a standard one GLOS times). */
static int listed_in(const struct edid_info *e, u32 w, u32 h)
{
    u32 i;
    for (i = 0; i < e->nmodes; i++)
        if (e->modes[i].w == w && e->modes[i].h == h && !(e->modes[i].flags & EDID_M_INTERLACE))
            return 1;
    return 0;
}

static u8 kind_of(u32 w, u32 h, u8 otherwise)
{
    if (!d.edid_src)
        return otherwise;
    if (d.mon.preferred >= 0 && d.mon.modes[d.mon.preferred].w == w && d.mon.modes[d.mon.preferred].h == h)
        return DISPLAY_KIND_NATIVE;
    if (!listed_in(&d.mon, w, h))
        return otherwise;
    return d.edid_src == 2 && (!d.mon_len || !listed_in(&d.mon_own, w, h)) ? DISPLAY_KIND_CUSTOM
                                                                             : DISPLAY_KIND_MONITOR;
}

static void dos_list(const u16 *list, u32 n);
static int bios_has(u32 w, u32 h);

static void list_modes(void)
{
    u16 list[128];
    u8 m[64];
    u32 n = bios_modes(list, ARRAY_SIZE(list)), i, k;
    d.nmodes = 0;
    d.dos_base[0] = d.dos_base[1] = d.dos_base[2] = 0;
    d.text_have = 0;
    for (i = 0; i < (n ? n : 0x100); i++) {
        struct display_mode v, t;
        u32 attr, bpp, model;
        if (!describe(n ? list[i] : 0x100 + i, m))
            continue;
        attr = le16(m), bpp = m[0x19], model = m[0x1B];
        if ((attr & 0x11) == 0x01 && le16(m + 0x12) == 132) {  /* (M10: a text mode, its size in characters) */
            u32 rows = le16(m + 0x14);
            d.text_have |= rows == 25 ? 1 : rows == 43 ? 2 : rows == 50 ? 4 : 0;
        }
        if ((attr & 0x91) != 0x91 || m[0x18] != 1 || !le32(m + 0x28))
            continue;
        k = bpp == 8 && model == 4 ? 0 : bpp == 16 && m[0x21] == 6 ? 1 : bpp == 32 ? 2 : 3;
        if (k < 3 && (attr & 0x80) && (!d.dos_base[k] || (le16(m + 0x12) == 640 && le16(m + 0x14) == 480)))
            d.dos_base[k] = (u16)(n ? list[i] : 0x100 + i);     /* (M7: GLOS's modes' base at this depth) */
        if (!(bpp == 8 && model == 4) && !((model == 6 || model == 4) && (bpp == 15 || bpp == 16 || bpp == 32))
            && !(bpp == 24 && model == 6 && rgdesk_takes(24)))
            continue;                           /* (24 bits packed: where the linked family's engine draws it, the
                                                   SiS 6326, whose BIOS has 24-bit modes and no 32-bit ones) */
        v.w = (u16)le16(m + 0x12), v.h = (u16)le16(m + 0x14), v.bits = bpp == 15 ? 16 : (u16)bpp;
        v.kind = kind_of(v.w, v.h, DISPLAY_KIND_BIOS), v.flags = 0, v.mhz = 0;
        if (v.w < 320 || v.w > 4096 || v.h < 200 || v.h > 4096)     /* (display modes M1: no 1600x1200 cap) */
            continue;
        for (k = 0; k < d.nmodes && (d.modes[k].w != v.w || d.modes[k].h != v.h || d.modes[k].bits != v.bits); k++) ;
        if (k < d.nmodes || d.nmodes == DISPLAY_MODES)
            continue;                           /* (16 bits twice: 5-5-5 and 5-6-5) */
        for (k = d.nmodes++; k && (d.modes[k - 1].w > v.w || (d.modes[k - 1].w == v.w && (d.modes[k - 1].h > v.h
             || (d.modes[k - 1].h == v.h && d.modes[k - 1].bits > v.bits)))); k--) {
            t = d.modes[k - 1];
            d.modes[k] = t;
        }
        d.modes[k] = v;
    }
    own_list();
    drawn_list();
    dos_list(list, n);
    d.listed = 1;
    kprintf("GLOS-DISPLAY modes=%u\n", d.nmodes);
    vbe_frozen = 1;                             /* (12-24: the BIOS's answers as given now kept for every lookup) */
}

/* (M7) GLOS's own modes for DPMI programs' VBE (display_vbe): each own mode at each depth with a base, where its
   framebuffer fits the card's memory, numbered from 160h up past the BIOS's numbers (glos shot keeps nine bits). */
static void dos_list(const u16 *list, u32 n)
{
    static const u8 depths[3] = { 8, 16, 32 };
    u32 i, k, j, num = 0x160;
    d.ndos = 0;
    d.dos_cur = 0;
    if (!own_max_khz())
        return;
    for (i = 0; i < d.nown; i++)
        for (k = 0; k < 3; k++) {
            u32 pitch = own_pitch_px(d.own[i].w, depths[k]) * (depths[k] / 8u);
            if (!d.dos_base[k] || (d.vbe_mem && pitch * d.own[i].h > d.vbe_mem) || d.ndos >= ARRAY_SIZE(d.dosm)
                || !own_clock_ok(d.own[i].t.pclk_khz, depths[k], d.own[i].zoom)
                || (d.own[i].centred && bios_has(d.own[i].w, d.own[i].h)))
                continue;                       /* (M9: no second mode of a size the BIOS's list has) */
            for (;; num++) {                    /* (a number the BIOS hasn't) */
                for (j = 0; j < n && (list[j] & 0x1FFu) != num; j++)
                    ;
                if (j == n)
                    break;
            }
            if (num > 0x1FF)
                return;
            d.dosm[d.ndos].num = (u16)num++, d.dosm[d.ndos].w = d.own[i].w, d.dosm[d.ndos].h = d.own[i].h;
            d.dosm[d.ndos].base = d.dos_base[k], d.dosm[d.ndos].bpp = depths[k], d.dosm[d.ndos].own = (u8)i;
            d.dosm[d.ndos].pitch = pitch;
            d.ndos++;
        }
    if (d.ndos)
        kprintf("GLOS-DISPLAY dos-modes=%u first=%x %ux%ux%u\n", d.ndos, d.dosm[0].num, d.dosm[0].w, d.dosm[0].h,
                d.dosm[0].bpp);
}

/* ---- (display modes M3) modes GLOS times itself */

/* Standard sizes of every shape, timed by DMT where it has them (60 Hz), else CVT (reduced blanking for a digital
   monitor): offered up to the monitor's native size, where its BIOS has no mode of that size. */
static const u16 std_sizes[][2] = { { 1280, 720 }, { 1280, 768 }, { 1280, 800 }, { 1280, 960 }, { 1280, 1024 },
    { 1360, 768 }, { 1366, 768 }, { 1400, 1050 }, { 1440, 900 }, { 1600, 900 }, { 1600, 1200 }, { 1680, 1050 },
    { 1920, 1080 }, { 1920, 1200 }, { 2048, 1152 }, { 2560, 1440 }, { 2560, 1600 } };

static int bios_has(u32 w, u32 h)
{
    u32 k;
    for (k = 0; k < d.nmodes; k++)
        if (d.modes[k].w == w && d.modes[k].h == h)
            return 1;
    return 0;
}

/* (M6) How quarter modes are shown: [display] quarter, and what the card has. */
enum { QW_ZOOM, QW_MONITOR, QW_DRAW };
static int quarter_way(void)
{
    char v[12];
    int setter = own_max_khz() != 0;
    v[0] = 0;
    kcfg_get("display", "quarter", v, sizeof v);
    if (!strcmp(v, "draw") || !setter)
        return QW_DRAW;                         /* (no mode setter of GLOS's: drawn is the one way) */
    if (!strcmp(v, "monitor"))
        return QW_MONITOR;
    return QW_ZOOM;
}

/* t is a mode the card's setter can make (at 8 bits: a depth's own limit is the set's to check) at zoom, and the
   monitor takes it. */
static int own_fits(const struct hal_timing *t, u32 zoom)
{
    const struct edid_info *e = &d.mon;
    u32 khz_line = hal_timing_hz_line(t) / 1000, hz = (hal_timing_mhz(t) + 500) / 1000;
    /* (at the family's least depth: 8 bits, or 16 where it has none of 8, the Permedia 2's own modes; 12-22, the
       Tualatin: every timing was asked at 8 bits there and refused, own-modes=0) */
    if (!own_clock_ok(t->pclk_khz, own_depth_ok(8) ? 8 : 16, zoom) || (t->flags & HAL_T_INTERLACE))
        return 0;
    if (e->has_limits && ((e->max_pclk_khz && t->pclk_khz > e->max_pclk_khz) || khz_line > e->hmax || khz_line < e->hmin
                          || hz > e->vmax || hz < e->vmin))
        return 0;
    return 1;
}

static void own_add(u32 w, u32 h, u32 zoom, u8 kind, const struct hal_timing *t)
{
    u32 k;
    if (d.nown >= ARRAY_SIZE(d.own) || (zoom == 1 && bios_has(w, h)) || w < 320 || h < 200)
        return;
    for (k = 0; k < d.nown; k++)
        if (d.own[k].w == w && d.own[k].h == h)
            return;
    d.own[d.nown].w = (u16)w, d.own[d.nown].h = (u16)h, d.own[d.nown].zoom = (u8)zoom, d.own[d.nown].kind = kind;
    d.own[d.nown].t = *t;
    d.own[d.nown].centred = 0;
    d.nown++;
}

/* (M9) [display] aspect = centre: a mode narrower than the monitor's shape shown in its middle at its own pixels
   (twice as large where that fits), black bars around it. */
static int aspect_centre(void)
{
    char v[12];
    v[0] = 0;
    kcfg_get("display", "aspect", v, sizeof v);
    return !strcmp(v, "centre");
}

/* (M9) One centred: the native timing n, its active part narrowed to the mode (zoomed), the rest of each line and
   frame borders in the porches, which the CRTC blanks (a monitor on VGA sees its native timing, the bars black; a
   digital one sees the narrower active part and may scale it). The borders in whole characters (8 pixels, 16
   zoomed). In place of a BIOS mode of the size, or an own one. */
static void own_centre(const struct hal_timing *n, u32 w, u32 h)
{
    struct hal_timing t = *n;
    u32 z = (2 * w <= n->h_active && 2 * h <= n->v_active) ? 2 : 1, k;
    u32 bx = (n->h_active - w * z) / 2 / (8 * z) * (8 * z), by = (n->v_active - h * z) / 2;
    t.h_active = (u16)(w * z);
    t.h_front = (u16)(n->h_front + (n->h_active - w * z - bx));     /* (the right bar) */
    t.h_back = (u16)(n->h_back + bx);                               /* (the left) */
    t.v_active = (u16)(h * z);
    t.v_front = (u16)(n->v_front + (n->v_active - h * z - by));     /* (the bottom bar) */
    t.v_back = (u16)(n->v_back + by);                               /* (the top) */
    if (!own_fits(&t, z))
        return;
    for (k = 0; k < d.nown && (d.own[k].w != w || d.own[k].h != h); k++)
        ;
    if (k == d.nown) {
        if (d.nown >= ARRAY_SIZE(d.own))
            return;
        d.nown++;
    }
    d.own[k].w = (u16)w, d.own[k].h = (u16)h, d.own[k].zoom = (u8)z, d.own[k].kind = kind_of(w, h, DISPLAY_KIND_STANDARD);
    d.own[k].t = t;
    d.own[k].centred = 1;
}

/* The own modes, and each at the depths the BIOS has (its modes are the base an own one is set from): into the
   list. The VM thread, after the EDID and the BIOS's list. No EDID: none (a monitor that says nothing is asked for
   no size its BIOS hasn't). */
static void own_list(void)
{
    u32 max = own_max_khz(), i, k, b, nw = 0, nh = 0, depths = 0;
    struct hal_timing t;
    int nobase = own_nobase(0);                 /* (12-21: the Permedia 2's: no BIOS mode beneath, nor its depths) */
    d.nown = 0;
    if (!max || (!d.edid_src && !nobase))
        return;
    if (!d.edid_src) {
        /* (2026-12-21, the Tualatin's CT6610 and its monitor: no DDC answer, and a BIOS with no linear mode, so the
           desktop has only GLOS's own modes) VESA's DMT timings at 60 Hz for the sizes every monitor of the time
           takes, nothing larger guessed */
        static const u16 safe[][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 } };
        for (i = 0; i < ARRAY_SIZE(safe); i++)
            if (hal_timing_dmt(safe[i][0], safe[i][1], 60, 0, &t) == 0 && own_fits(&t, 1))
                own_add(safe[i][0], safe[i][1], 1, DISPLAY_KIND_STANDARD, &t);
    } else {
    if (d.mon.preferred >= 0)
        nw = d.mon.modes[d.mon.preferred].w, nh = d.mon.modes[d.mon.preferred].h;
    for (i = 0; i < d.mon.nmodes; i++) {        /* (the monitor's own, at their exact timings) */
        const struct edid_mode *e = &d.mon.modes[i];
        if ((e->flags & EDID_M_TIMED) && own_fits(&e->t, 1))
            own_add(e->w, e->h, 1, kind_of(e->w, e->h, DISPLAY_KIND_MONITOR), &e->t);
    }
    /* Quarter modes (M4): half the width and half the height of the native mode and of the monitor's other
       timed modes 1280 wide or more, at their timing, each pixel shown two by two (the DAC's XZOOMCTRL, CRTC9's
       maxscan): sharp, whether or not the size is a standard one; before the standard sizes, so an exact quarter
       of the native is this, not the monitor's scaling of another timing. */
    for (i = 0; i < d.mon.nmodes && quarter_way() != QW_DRAW; i++) {
        const struct edid_mode *e = &d.mon.modes[i];
        if ((e->flags & EDID_M_TIMED) && e->w >= 1280 && !(e->flags & EDID_M_INTERLACE)
            && own_fits(&e->t, quarter_way() == QW_ZOOM ? 2 : 1)
            && ((int)i == d.mon.preferred || (e->w <= nw && e->h <= nh))) {
            if (quarter_way() == QW_ZOOM) {
                own_add(e->w / 2, e->h / 2, 2, DISPLAY_KIND_QUARTER, &e->t);
            } else {                            /* (M6: a timing of the quarter size's own, which the monitor scales:
                                                   reduced blanking for a digital one) */
                struct hal_timing q;
                if (hal_timing_cvt(e->w / 2, e->h / 2, 60, d.mon.digital ? HAL_CVT_RB : HAL_CVT, &q) == 0
                    && own_fits(&q, 1))
                    own_add(e->w / 2, e->h / 2, 1, DISPLAY_KIND_QUARTER, &q);
            }
        }
    }
    for (i = 0; i < ARRAY_SIZE(std_sizes); i++) {
        u32 w = std_sizes[i][0], h = std_sizes[i][1];
        if (nw && (w > nw || h > nh))
            continue;
        if (hal_timing_dmt(w, h, 60, 0, &t) != 0 || !own_fits(&t, 1))
            if (hal_timing_cvt(w, h, 60, d.mon.digital ? HAL_CVT_RB : HAL_CVT, &t) != 0 || !own_fits(&t, 1))
                if (hal_timing_cvt(w, h, 60, HAL_CVT_RB, &t) != 0 || !own_fits(&t, 1))
                    continue;
        own_add(w, h, 1, kind_of(w, h, DISPLAY_KIND_STANDARD), &t);     /* (a size the monitor lists: its kind) */
    }
    if (aspect_centre() && d.mon.preferred >= 0 && (d.mon.modes[d.mon.preferred].flags & EDID_M_TIMED)) {
        static const u16 narrow[][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1152, 864 }, { 1280, 960 },
                                         { 1280, 1024 }, { 1400, 1050 }, { 1600, 1200 } };
        for (i = 0; i < ARRAY_SIZE(narrow); i++) {      /* (M9: the 4:3 and 5:4 sizes narrower than the native) */
            u32 w = narrow[i][0], h = narrow[i][1];
            if (w <= nw && h <= nh && w * nh * 100u < h * nw * 98u)
                own_centre(&d.mon.modes[d.mon.preferred].t, w, h);
        }
    }
    }
    for (k = 0; k < d.nmodes; k++)
        depths |= 1u << (d.modes[k].bits / 8);
    if (nobase)
        depths = 1u << 2 | 1u << 4;             /* (its own depths, 16 and 32: none from a BIOS mode) */
    for (i = 0; i < d.nown; i++)
        for (b = 8; b <= 32; b *= 2) {
            struct display_mode v, tmp;
            u32 j;
            if (b == 24 || !(depths & (1u << (b / 8))) || d.nmodes == DISPLAY_MODES)
                continue;
            v.w = d.own[i].w, v.h = d.own[i].h, v.bits = (u16)b, v.kind = d.own[i].kind;
            v.flags = (u8)(DISPLAY_MODE_OWN | (d.own[i].zoom > 1 ? DISPLAY_MODE_ZOOM : 0)
                           | (d.own[i].centred ? DISPLAY_MODE_CENTRED : 0));
            v.mhz = hal_timing_mhz(&d.own[i].t);
            for (j = 0; j < d.nmodes && (d.modes[j].w != v.w || d.modes[j].h != v.h || d.modes[j].bits != v.bits); j++) ;
            if (j < d.nmodes) {                 /* (a quarter the BIOS has at that depth too: listed once; a centred
                                                   one is GLOS's in the BIOS's place, M9) */
                if (d.own[i].centred)
                    d.modes[j].flags = v.flags, d.modes[j].mhz = v.mhz;
                continue;
            }
            for (k = d.nmodes++; k && (d.modes[k - 1].w > v.w || (d.modes[k - 1].w == v.w && (d.modes[k - 1].h > v.h
                 || (d.modes[k - 1].h == v.h && d.modes[k - 1].bits > v.bits)))); k--) {
                tmp = d.modes[k - 1];
                d.modes[k] = tmp;
            }
            d.modes[k] = v;
        }
    /* (2026-12-17) 24 bits packed: GLOS's own mode only (no BIOS lists one), where the family can (own_depth_ok: the
       ViRGE/DX, its engine drawing it) and the BIOS has a 32-bit mode for its base; each size whose clock, row and
       framebuffer the card takes (the ViRGE's streams: a row of 4088 bytes at most) */
    if (own_depth_ok(24) && (depths & (1u << 4)))
        for (i = 0; i < d.nown && d.nmodes < DISPLAY_MODES; i++) {
            struct display_mode v, tmp;
            u32 pitch = own_pitch_px(d.own[i].w, 24) * 3u, j;
            if (d.own[i].zoom > 1 || d.own[i].centred || pitch > 4088u || (d.vbe_mem && pitch * d.own[i].h > d.vbe_mem)
                || !own_clock_ok(d.own[i].t.pclk_khz, 24, d.own[i].zoom))
                continue;
            v.w = d.own[i].w, v.h = d.own[i].h, v.bits = 24, v.kind = d.own[i].kind;
            v.flags = DISPLAY_MODE_OWN, v.mhz = hal_timing_mhz(&d.own[i].t);
            for (j = 0; j < d.nmodes && (d.modes[j].w != v.w || d.modes[j].h != v.h || d.modes[j].bits != 24); j++) ;
            if (j < d.nmodes)
                continue;
            for (k = d.nmodes++; k && (d.modes[k - 1].w > v.w || (d.modes[k - 1].w == v.w && (d.modes[k - 1].h > v.h
                 || (d.modes[k - 1].h == v.h && d.modes[k - 1].bits > v.bits)))); k--) {
                tmp = d.modes[k - 1];
                d.modes[k] = tmp;
            }
            d.modes[k] = v;
        }
    kprintf("GLOS-DISPLAY own-modes=%u max-pclk=%u family=%s\n", d.nown, max, own_family() ? own_family() : "none");
}

/* (M6) Quarter modes drawn doubled: half of each mode the monitor lists (1280 wide or more, the native or within
   it) that the BIOS has at its whole size, where neither the BIOS nor GLOS's own modes have the half; listed at
   each depth the BIOS has the whole size in. */
static int bios_has_depth(u32 w, u32 h, u32 bits)
{
    u32 k;
    for (k = 0; k < d.nmodes; k++)
        if (d.modes[k].w == w && d.modes[k].h == h && d.modes[k].bits == bits
            && !(d.modes[k].flags & (DISPLAY_MODE_OWN | DISPLAY_MODE_DRAWN)))
            return 1;
    return 0;
}

/* (bench A, 2026-12-02) A drawn quarter's whole size at a depth: the BIOS's mode, or GLOS's own timing of it (not
   zoomed): on an LCD whose native size GLOS times itself the BIOS's entries of the size give way to the own one
   (the G400's BIOS's 1024x768 out of a 57-63 Hz LCD's range), and the quarter is drawn into that. */
static int whole_has_depth(u32 w, u32 h, u32 bits)
{
    u32 k;
    for (k = 0; k < d.nmodes; k++)
        if (d.modes[k].w == w && d.modes[k].h == h && d.modes[k].bits == bits
            && !(d.modes[k].flags & (DISPLAY_MODE_ZOOM | DISPLAY_MODE_DRAWN)))
            return 1;
    return 0;
}

static void drawn_list(void)
{
    u32 i, k, b, nw = 0, nh = 0;
    d.ndm = 0;
    if (!d.edid_src || quarter_way() != QW_DRAW)
        return;
    if (d.mon.preferred >= 0)
        nw = d.mon.modes[d.mon.preferred].w, nh = d.mon.modes[d.mon.preferred].h;
    for (i = 0; i < d.mon.nmodes && d.ndm < ARRAY_SIZE(d.dm); i++) {
        const struct edid_mode *e = &d.mon.modes[i];
        u32 w = e->w / 2, h = e->h / 2;
        if (e->w < 1024 || (e->flags & EDID_M_INTERLACE) || w < 320 || h < 200
            || ((int)i != d.mon.preferred && (e->w > nw || e->h > nh)) || !bios_has(e->w, e->h) || bios_has(w, h)
            || own_find(w, h) >= 0)
            continue;
        for (k = 0; k < d.ndm && (d.dm[k].w != w || d.dm[k].h != h); k++) ;
        if (k < d.ndm)
            continue;
        d.dm[d.ndm].w = (u16)w, d.dm[d.ndm].h = (u16)h, d.dm[d.ndm].bw = e->w, d.dm[d.ndm].bh = e->h;
        d.ndm++;
    }
    for (i = 0; i < d.ndm; i++)
        for (b = 8; b <= 32; b *= 2) {
            struct display_mode v, tmp;
            if (b == 24 || !whole_has_depth(d.dm[i].bw, d.dm[i].bh, b) || d.nmodes == DISPLAY_MODES)
                continue;
            v.w = d.dm[i].w, v.h = d.dm[i].h, v.bits = (u16)b, v.kind = DISPLAY_KIND_QUARTER;
            v.flags = DISPLAY_MODE_DRAWN, v.mhz = 0;
            for (k = d.nmodes++; k && (d.modes[k - 1].w > v.w || (d.modes[k - 1].w == v.w && (d.modes[k - 1].h > v.h
                 || (d.modes[k - 1].h == v.h && d.modes[k - 1].bits > v.bits)))); k--) {
                tmp = d.modes[k - 1];
                d.modes[k] = tmp;
            }
            d.modes[k] = v;
        }
    if (d.ndm)
        kprintf("GLOS-DISPLAY drawn-quarters=%u first=%ux%u of %ux%u\n", d.ndm, d.dm[0].w, d.dm[0].h, d.dm[0].bw,
                d.dm[0].bh);
}

static int drawn_find(u32 w, u32 h)
{
    u32 i;
    for (i = 0; i < d.ndm; i++)
        if (d.dm[i].w == w && d.dm[i].h == h)
            return (int)i;
    return -1;
}

static int own_find(u32 w, u32 h)
{
    u32 i;
    for (i = 0; i < d.nown; i++)
        if (d.own[i].w == w && d.own[i].h == h)
            return (int)i;
    return -1;
}

/* The pixel PLL's reference (kHz), from the BIOS's own mode just set: its PLL (set C, MISC clksel 11b), its totals,
   the retraces timed: the clock, so the reference. 27 MHz (the G400 specification's; bench A's G400) or 14.318
   MHz (86Box's model, which its BIOS's tables need) when within 3%; 27 MHz if it can't be measured. */
static u32 pll_ref_measure(void)
{
    u32 mul, div, ht, vt, misc, hz, khz, ref;
    if (mga_own_read(&mul, &div, &ht, &vt, &misc) != 0 || (misc & 0x0C) != 0x0C || !(hz = display_measure_hz())) {
        kprintf("GLOS-DISPLAY pll-ref=27000 (not measured)\n");
        return 27000;
    }
    khz = div64_32((u64)ht * vt * hz, 100000u);
    ref = div64_32((u64)khz * div, mul);
    kprintf("GLOS-DISPLAY pll-ref measured=%u pclk=%u total=%ux%u hz=%u.%02u\n", ref, khz, ht, vt, hz / 100, hz % 100);
    if (ref > 14318 * 97 / 100 && ref < 14318 * 103 / 100)
        return 14318;
    if (ref > 27000 * 97 / 100 && ref < 27000 * 103 / 100)
        return 27000;
    return ref;
}

/* (M8) Matrox's pixel PLL's reference for own.c: measured once. */
u32 display_pll_ref(void)
{
    if (!d.pll_ref)
        d.pll_ref = pll_ref_measure();
    return d.pll_ref;
}

/* The screen's power (VBE/PM, 4F10h; the VM thread): what the card can do, asked once; then the state. */
static void power_set(int state)
{
    static const u8 dpms[4] = { 0x00, 0x01, 0x02, 0x04 };       /* on, stand-by, suspend, off */
    struct rmregs r;
    if (!d.power_known) {
        d.power_known = 1;
        memset(&r, 0, sizeof r);
        r.eax = 0x4F10;
        if (vbe(&r)) {
            u32 bh = (r.ebx >> 8) & 0xFF;
            d.power_can = (u8)(1u << DISPLAY_POWER_ON | (bh & 1 ? 1u << DISPLAY_POWER_STANDBY : 0)
                               | (bh & 2 ? 1u << DISPLAY_POWER_SUSPEND : 0) | (bh & 4 ? 1u << DISPLAY_POWER_OFF : 0));
        }
        kprintf("GLOS-DISPLAY power can=%x\n", d.power_can);
    }
    if (state < 0 || !(d.power_can >> state & 1) || state == d.power)
        return;
    memset(&r, 0, sizeof r);
    r.eax = 0x4F10;
    r.ebx = 0x01 | (u32)dpms[state] << 8;
    if (vbe(&r)) {
        d.power = (u8)state;
        kprintf("GLOS-DISPLAY power=%u\n", (u32)state);
    }
}

static int radeon_settle(int surfaces);

static void sis_desk_forget(void);
static void text_mode(void)
{
    struct rmregs r;
    sis_desk_forget();                          /* (W5: the desktop gone: its SiS register note with it) */
    d.power = DISPLAY_POWER_ON;                 /* (a mode set turns the screen on) */
    if (radeon_settle(0) == RADEON_DEAD)
        return;                                 /* (the BIOS's writes would hold the bus: the screen as it is) */
    if (d.own_live && own_nobase(0)) {
        own_text();                             /* (12-21, the Permedia 2: its own mode undone first, its VGA on) */
        display_pm2_pcicmd_back("text");        /* (12-24: its I/O decode too, before the BIOS's mode 3) */
    }
    memset(&r, 0, sizeof r);
    r.eax = 0x0003;
    vbe(&r);
    d.own_live = 0;
}

/* The DAC for an 8-bit mode: the GLOS palette. */
static void palette(void)
{
    struct rmregs r;
    u32 i, k;
    memset(&r, 0, sizeof r);
    r.eax = 0x4F08;
    r.ebx = 0x0800;                             /* set: 8 bits a colour, if it can */
    d.dac = vbe(&r) && ((r.ebx >> 8) & 0xFF) >= 8 ? 8 : 6;
    outb(0x3C6, 0xFF);
    outb(0x3C8, 0);
    for (i = 0; i < 256; i++)
        for (k = 0; k < 3; k++)
            outb(0x3C9, (u8)(gfx_palette[i][k] >> (8 - d.dac)));
}

/* An ATI Radeon of the R100 family (the HAL's: hal/src/radeon/chip.c), settled before every mode set the BIOS
   makes for GLOS (gfx/radeon.c: a stuck engine reset, so that the BIOS's writes to it can't hold the bus), and its
   surfaces cleared before the desktop's. Its register BAR (BAR 2, memory) mapped once. Nothing done without one. */
static struct pci_dev *radeon_pd;

static void radeon_bm(int on)                  /* its bus mastering, at the PCI command register */
{
    u32 c = pci_read32(radeon_pd->bus, radeon_pd->dev, radeon_pd->fn, 0x04);
    pci_write32(radeon_pd->bus, radeon_pd->dev, radeon_pd->fn, 0x04, on ? (c & 0xFFFFu) | 4u : (c & 0xFFFFu) & ~4u);
}

/* A Radeon the guard found dead (its FIFO full past both resets): no program's mode set reaches the BIOS
   from then until the PC is started again (display_quiet), as GLOS's own don't. A program on the card after
   such an end froze the P3 (DOS-GL's GLQuake, 2026-11-26): the BIOS's writes held the bus. */
static u8 card_dead;

static volatile u32 *radeon_regs;              /* (the Radeon's registers, once looked for: radeon_settle) */

/* DOS-GL's word that it gave up on the card (the contract of 2026-12-10, with DOS-GL): when its engine stays stuck
   through a full reset, DOS-GL writes 16 bytes at the end of the card's memory, "DGLD" "RADE", a reason, and the
   CRC-32 of those 12 bytes, and sets no mode itself. GLOS reads them through the frame buffer (BAR 0: never the
   command FIFO, whose writes are what holds the bus on a stuck R100/R200; the memory's size from CONFIG_MEMSIZE,
   below 1000h, read directly) and then treats the card as dead: no CP writes, no BIOS mode set (the P3's freezes of
   2026-12-10: the engine stuck in DOS-GL's draw, its status register reading idle, and the BIOS's mode 3 after the
   program's end held the bus). The bytes are cleared once seen, so a warm restart doesn't find them again; GLOS
   writes nothing there otherwise. */
#define RADEON_CONFIG_MEMSIZE 0x00F8u

static u32 marker_crc(const u8 *p, u32 n)
{
    u32 c = 0xFFFFFFFFu, k;
    while (n--) {
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static int radeon_marker(volatile u32 *regs, u32 *reason)
{
    static volatile u32 *tail;                  /* (the card's last page, mapped once) */
    static int looked;
    u32 w[4], i;
    if (!looked) {
        u32 mem, bar, size;
        looked = 1;
        if (!radeon_pd)
            return 0;
        bar = radeon_pd->bar[0], size = radeon_pd->bar_size[0];
        mem = regs[RADEON_CONFIG_MEMSIZE / 4] & 0x1FFFFFFFu;
        if ((bar & 1) || !(bar & ~15u) || mem < 0x100000u || mem > 0x10000000u || (size && mem > size))
            return 0;
        tail = mm_dev_map((bar & ~15u) + mem - 0x1000u, 0x1000u);
    }
    if (!tail)
        return 0;
    for (i = 0; i < 4; i++)                     /* (the page's last 16 bytes, 0xFF0: the memory's end less 16,
                                                   DOS-GL's place; 0x3F0 was read before 2026-12-18, so no marker
                                                   was ever seen) */
        w[i] = tail[0xFF0 / 4 + i];
    if (w[0] != 0x444C4744u || w[1] != 0x45444152u || w[3] != marker_crc((const u8 *)w, 12))   /* "DGLD" "RADE" */
        return 0;
    *reason = w[2];
    for (i = 0; i < 4; i++)
        tail[0xFF0 / 4 + i] = 0;
    return 1;
}

/* (2026-12-18, DOS-GL's review: GLOS's own list knew R100/RV200/RV280 alone, and t42pro's RV350 was never settled)
   An ATI display card's register BAR (BAR 2) mapped whole, as RetroGPU's layer wants it: 64 KB on the R100-R200 and
   the R500, 32 KB on the R300/R400 (the RV350's RB3D_DSTCACHE_CTLSTAT at 4E4Ch, which its reset writes), the Rage
   128's 16 KB. The chip known by its ID alone (the layer's own tables, header-only: no register read): a Radeon,
   R100 to R500 (RADEON_CHIP_LIST), for radeon_lookup; a Rage 128 (R128_IS_CHIP) for r128_lookup, kept apart: its
   CCE's registers (PM4_*) aren't the Radeon's CP's, nor its surfaces, so radeon.c's helpers never see it. */
static int radeon_known(u16 dev)
{
    int known = 0;
#define CHIP_KNOWN(id, f, n) if (dev == (id)) known = 1;
    RADEON_CHIP_LIST(CHIP_KNOWN)
#undef CHIP_KNOWN
    return known;
}

/* (W2 G1, RetroGPU's docs/glwin-w2.md) A card's video memory by its family's own means and the ranges RetroGPU's layer
   keeps for itself in it (rg/vramres.c), said once a card: what the VRAM heap a windowed program's blocks come from
   (W2 G2) leaves out. The measured size is kept for it (vram_measured: 0, unknown). */
static u32 vram_measured;
static rg_range vram_res[12];                  /* (rg_vram_reserved's, for radeon_gpu_up) */
static int vram_nres;
static u32 ati_regs_len;                        /* (the register BAR as ati_map mapped it) */

static void vram_report(u16 vendor, u16 device, volatile u32 *regs)
{
    rg_range *rr = vram_res;
    int n, i;
    u32 vram = rg_vram_measure(vendor, device, regs, 0, 0);
    vram_measured = vram;
    n = vram ? rg_vram_reserved(vendor, device, vram, rr, (int)ARRAY_SIZE(vram_res)) : -1;
    vram_nres = n < 0 ? 0 : n > (int)ARRAY_SIZE(vram_res) ? (int)ARRAY_SIZE(vram_res) : n;
    kprintf("GLOS-DISPLAY vram %04x:%04x measured=%uKB reserved=%d\n", vendor, device, vram / 1024, n);
    for (i = 0; i < vram_nres; i++)
        kprintf("GLOS-DISPLAY vram reserved off=%08x bytes=%x %s%s %s\n", rr[i].off, rr[i].bytes,
                rr[i].flags & RG_VRES_LAYER ? "layer" : "", rr[i].flags & RG_VRES_NO_TARGET ? " no-target" : "",
                rr[i].what ? rr[i].what : "");
}

static volatile u32 *ati_map(int r128, const struct pci_dev **out)
{
    struct pci_dev *pd;
    int k;
    for (k = 0; (pd = pci_at(k)) != 0; k++) {
        u32 len = pd->bar_size[2];
        volatile u32 *r;
        if (pd->vendor != 0x1002 || pd->class != 0x03 || (pd->bar[2] & 1) || !(pd->bar[2] & ~15u)
            || (r128 ? !R128_IS_CHIP(pd->device) : !radeon_known(pd->device)))
            continue;
        len = len < 0x4000 ? 0x4000 : len > 0x10000 ? 0x10000 : len;
        if (!(r = mm_dev_map(pd->bar[2] & ~15u, len)))
            continue;
        kprintf("GLOS-DISPLAY %s %04x at %02x:%02x.%u regs=%08x+%xh: settled by RetroGPU's layer\n",
                r128 ? "rage128" : "radeon", pd->device, pd->bus, pd->dev, pd->fn, pd->bar[2] & ~15u, len);
        ati_regs_len = len;
        vram_report(pd->vendor, pd->device, r);
        *out = pd;
        return r;
    }
    return 0;
}

static volatile u32 *radeon_lookup(void)
{
    static volatile u32 *regs;
    static int looked;
    if (!looked) {
        const struct pci_dev *pd = 0;
        looked = 1;
        if ((regs = ati_map(0, &pd)) != 0)
            radeon_pd = (struct pci_dev *)pd;
    }
    return regs;
}

static const struct pci_dev *r128_pd;
static volatile u32 *r128_lookup(void)
{
    static volatile u32 *regs;
    static int looked;
    if (!looked) {
        looked = 1;
        regs = ati_map(1, &r128_pd);
    }
    return regs;
}

static int rg_how(int r)                        /* RetroGPU's settle as radeon.c's words (the callers' and the log's) */
{
    return r == RG_SETTLE_IDLE || r == RG_SETTLE_UNKNOWN ? RADEON_IDLE : r == RG_SETTLE_DRAINED ? RADEON_SETTLED
         : r == RG_SETTLE_RESET ? RADEON_WEDGED : RADEON_DEAD;
}

static int radeon_settle(int surfaces)
{
    volatile u32 *regs = radeon_lookup();
    int how;
    if (!regs)
        return RADEON_IDLE;
    radeon_regs = regs;
    if (card_dead)
        return RADEON_DEAD;
    {
        u32 reason;
        if (radeon_marker(regs, &reason)) {
            kprintf("GLOS-WARN radeon-dead by=program reason=%u: no mode set from now until the PC restarts\n", reason);
            card_dead = 1;
            return RADEON_DEAD;
        }
    }
    how = rg_how(rg_engine_settle(0x1002, radeon_pd->device, regs, radeon_bm));  /* (2026-12-18: RetroGPU's, any
                                                   Radeon or Rage 128: drained, else the family's reset; its CP and
                                                   write-backs off either way) */
    if (surfaces && how != RADEON_DEAD)
        radeon_surfaces_clear(regs);            /* (a BIOS mode set next: SURFACE0's tiling off) */
    if (how == RADEON_DEAD) {
        card_dead = 1;                          /* (for good: until the PC is started again) */
        /* (said: athlon64's RV530 after a kill mid-race, 2026-12-18 22:58, was found dead here with no line, and
           DOS-GL's next program met its engine busy at RBBM_STATUS 94000140 with nothing in the log to say why) */
        const u32 *r5 = rg_settle_r500_status;  /* (an R500's reset, RetroGPU 0d21f4c: RBBM before, after the units'
                                                   soft reset, after the CP's, at its wait's end; 0 if none ran) */
        kprintf("GLOS-WARN radeon-dead by=settle rbbm=%08x r500=%08x,%08x,%08x,%08x: still busy after RetroGPU's "
                "settle, no mode set from now until the PC restarts\n", regs[0x0E40 / 4], r5[0], r5[1], r5[2], r5[3]);
    }
    return how;
}

/* The Savage4 (5333:8A22, DOS-GL's on bench E, 2026-12-06), before a BIOS mode set at a session's end: the engine a
   program left it in stopped and reset, as RetroGPU's Savage layer does it (hal/src/savage: bci.c's stop, chip.c's
   savage_engine_reset, X's SavageGEReset): the extended registers unlocked; the command interface (BCI) and its
   shadow status off, and bus mastering (its command DMA); CR66 bit 1 pulsed, the registers that clears put back;
   CR69 bit 7 off, the CRTC's start its own registers' again. Its status register is never read here: under load
   that read can hold the bus. pit2_wait's 55 ms for each of the layer's 10 ms waits. */
static void savage_cr(u8 i, u8 v) { outb(0x3D4, i); outb(0x3D5, v); }
static u8 savage_cr_get(u8 i) { outb(0x3D4, i); return inb(0x3D5); }

static void savage_settle(void)
{
    static volatile u32 *mmio;
    static struct pci_dev *pd;
    static int looked;
    u32 fifo, miu, st, misc, cmd, cmd0;
    u8 cr66;
    if (!looked) {
        looked = 1;
        if ((pd = pci_find(0x5333, 0x8A22, 0)) != 0 && pd->class == 0x03 && !(pd->bar[0] & 1) && (pd->bar[0] & ~15u))
            mmio = mm_dev_map(pd->bar[0] & ~15u, 0x80000);
    }
    if (!mmio)
        return;
    savage_cr(0x38, 0x48);                      /* (the extended CRs unlocked: CR38, CR39; SR08 for the sequencer's) */
    savage_cr(0x39, 0xA0);
    outb(0x3C4, 0x08);
    outb(0x3C5, 0x06);
    mmio[0x48C18 / 4] &= 0x3FF0;                /* BCI_CNTL: the BCI, COB and shadow status updates off */
    mmio[0x48C0C / 4] = 0;                      /* SHADOW_ADDR: no status written anywhere */
    cmd0 = pci_read32(pd->bus, pd->dev, pd->fn, 4) & 0x0000FFFFu;  /* (the command register as found; the status
                                                   half written as 0s, none of its bits cleared) */
    cmd = cmd0 & ~0x4u;                         /* bus mastering off while the engine is reset */
    pci_write32(pd->bus, pd->dev, pd->fn, 4, cmd);
    cr66 = savage_cr_get(0x66);
    fifo = mmio[0x8200 / 4], miu = mmio[0x8204 / 4], st = mmio[0x8208 / 4], misc = mmio[0x820C / 4];
    pit2_wait();
    savage_cr(0x66, (u8)(cr66 | 0x02));         /* the graphics engine's reset */
    pit2_wait();
    savage_cr(0x66, (u8)(cr66 & ~0x02));
    pit2_wait();
    mmio[0x8200 / 4] = fifo, mmio[0x8204 / 4] = miu, mmio[0x8208 / 4] = st, mmio[0x820C / 4] = misc;
    mmio[0xA4D4 / 4] = 0, mmio[0xA4D8 / 4] = 0;                 /* SRC_BASE, DEST_BASE */
    mmio[0xA4E8 / 4] = ~0u, mmio[0xA4EC / 4] = ~0u;             /* the mono pattern */
    savage_cr(0x69, (u8)(savage_cr_get(0x69) & ~0x80));
    /* The command register as it was found, bus mastering with it: the BCI, its overflow buffer and the shadow
       status are off and the engine reset, so nothing of the killed program's reads or writes memory through it
       now. Left off, the next program's shadow status (a bus-master write) never came and its BCI never started:
       bench E, every Savage program after the guard's first run, 2026-12-06. */
    pci_write32(pd->bus, pd->dev, pd->fn, 4, cmd0);
    kprintf("GLOS-DISPLAY savage4 settled cr66=%02x cmd=%04x\n", cr66, cmd0);
}

/* The SiS 6326 (1039:6326, DOS-GL's in the P3, 2026-12-11): the extended sequencer registers a DOS program's 3D
   left behind put back at its session's end, before the BIOS's mode set. GLOS Bench killed mid-3D by a time limit
   left SR20/21/27/2C at e0/9b/70/7e, and the SiS video BIOS then reported every one of its 44 modes without a linear
   frame buffer (its 4F01h reads them), a power cycle's matter. The values put back are the BIOS's own, read once at
   GLOS's start in text mode (sis_snapshot, from display_pci_ready: before any program and before the desktop's first
   mode set), not constants, so another BIOS's are its own: SR05 = 86h unlocks the extended registers, and is put
   back as found (21h locked). Only SR0B's bits 5-6 are the guard's. DOS-GL's choice of registers and order
   (SISPROBE, read-only, matched on the P3). */
static u8 card_dirty;                           /* a guard put something back: the caller's mode set is not to be skipped */
static struct { u8 taken, sr[5], sr0b, sr07; u8 desk_ok, desk[5], desk0b, desk07; } sis;
static const u8 sis_regs[5] = { 0x20, 0x21, 0x27, 0x2C, 0x39 };

static u8 sr_get(u8 i) { outb(0x3C4, i); return inb(0x3C5); }
static void sr_set(u8 i, u8 v) { outb(0x3C4, i); outb(0x3C5, v); }

/* (2026-12-21, DOS-GL's W5 run on the P3) The guard's registers as GLOS's own desktop has them (its mode set, the sis
   module attached; then each windowed GL claim's sequencer writes, display_sis_seq): a session that leaves them so
   changed nothing, and sis_settle puts no text-mode value back (each windowed program's stub session re-moded the
   desktop, 2.3 s: SR20/21 were the desktop mode's e0/9b, not the text snapshot's). desk_ok 0 once the desktop is
   gone (text_mode). */
static void pm2_desk_note(int on);
static void sis_desk_forget(void) { sis.desk_ok = 0; pm2_desk_note(0); }

static void sis_desk_note(void)
{
    u8 lock, i;
    if (!sis.taken)
        return;
    lock = sr_get(0x05);
    sr_set(0x05, 0x86);
    for (i = 0; i < sizeof sis_regs; i++)
        sis.desk[i] = sr_get(sis_regs[i]);
    sis.desk0b = sr_get(0x0B), sis.desk07 = sr_get(0x07);
    sr_set(0x05, lock);
    sis.desk_ok = 1;
}

/* (W5, RetroGPU's docs/glwin-w5.md section 4) The SiS 6326's sequencer for windowed GL's claimant, which reaches no
   port: claim 1 at the claim and each give-back after a take (SR0B D[6:5] = 11, the registers' window at BAR 1;
   SR27 D6 = 1, the engine's registers; SR27 D7 = 0; SR39 D2 = 1, its 3D), claim 0 at the claim's end after the
   settle (SR39 D2 off: the sis module's attach refuses with 3D on). SR05 opened and put back; interrupts off. */
void display_sis_seq(int claim)
{
    u32 f = irq_save();
    u8 lock = sr_get(0x05);
    sr_set(0x05, 0x86);
    if (claim) {
        sr_set(0x0B, (u8)(sr_get(0x0B) | 0x60));
        sr_set(0x27, (u8)((sr_get(0x27) | 0x40) & ~0x80));
        sr_set(0x39, (u8)(sr_get(0x39) | 0x04));
    } else {
        sr_set(0x39, (u8)(sr_get(0x39) & ~0x04));
    }
    sr_set(0x05, lock);
    if (sis.desk_ok)
        sis_desk_note();                        /* (the desktop's values from here: a session after it sees no change) */
    irq_restore(f);
}

static void sis_snapshot(void)
{
    u8 lock, gr06, i;
    if (!pci_find(0x1039, 0x6326, 0))
        return;
    outb(0x3CE, 0x06);
    gr06 = inb(0x3CF);
    if (gr06 & 1) {                             /* (a graphics mode: a warm start from one; its values aren't the BIOS's) */
        kprintf("GLOS-DISPLAY sis no snapshot: not in text mode (gr06=%02x)\n", gr06);
        return;
    }
    lock = sr_get(0x05);
    sr_set(0x05, 0x86);
    for (i = 0; i < sizeof sis_regs; i++)
        sis.sr[i] = sr_get(sis_regs[i]);
    sis.sr0b = sr_get(0x0B);
    sis.sr07 = sr_get(0x07);
    sr_set(0x05, lock);
    sis.taken = 1;
    kprintf("GLOS-DISPLAY sis snapshot sr20=%02x sr21=%02x sr27=%02x sr2c=%02x sr39=%02x sr0b=%02x sr07=%02x "
            "sr05=%02x\n", sis.sr[0], sis.sr[1], sis.sr[2], sis.sr[3], sis.sr[4], sis.sr0b, sis.sr07, lock);
}

static void sis_settle(void)
{
    u8 lock, got[5], b, g, i, diff = 0;
    if (!sis.taken)
        return;
    if (sis.desk_ok) {                          /* (the desktop's own values, untouched: nothing to put back) */
        /* (2026-12-22, DOS-GL's P3: still "put back" at every windowed start, SR27 00 and SR0B 04 against the note's
           40 and 64) Not the bits the sis module's attach opens and its detach closes (SR27 D[7:6], SR0B D[6:5]:
           RetroGPU's sis_attach.c; the note is taken attached, a session ends detached), nor a claim's 3D (SR39 D2,
           display_sis_seq): the module's own, set again at its next attach. The mode's own registers exactly. */
        static const u8 mode_bits[5] = { 0xFF, 0xFF, 0x3F, 0xFF, 0xFB };     /* (SR20, 21, 27, 2C, 39) */
        int same = 1;
        lock = sr_get(0x05);
        sr_set(0x05, 0x86);
        for (i = 0; i < sizeof sis_regs && same; i++)
            same = ((sr_get(sis_regs[i]) ^ sis.desk[i]) & mode_bits[i]) == 0;
        same = same && ((sr_get(0x0B) ^ sis.desk0b) & ~0x60) == 0 && sr_get(0x07) == sis.desk07;
        sr_set(0x05, lock);
        if (same)
            return;
    }
    lock = sr_get(0x05);
    sr_set(0x05, 0x86);
    for (i = 0; i < sizeof sis_regs; i++) {
        got[i] = sr_get(sis_regs[i]);
        if (got[i] != sis.sr[i]) {
            sr_set(sis_regs[i], sis.sr[i]);
            diff = 1;
        }
    }
    b = sr_get(0x0B);
    if ((b ^ sis.sr0b) & 0x60) {
        sr_set(0x0B, (u8)((b & ~0x60) | (sis.sr0b & 0x60)));
        diff = 1;
    }
    /* SR07 bit 2: clear, the DAC's palette applies to direct-colour modes too, which the SiS layer clears for
       Glide's gamma ramp (DOS-GL, 2026-12-11); the BIOS's value back. (The DAC itself is sis_dac_identity's, after
       GLOS's own direct-colour mode set: here it would be too soon, a program's own mode 3 having loaded the text
       palette with no mode set after this to load it again.) */
    g = sr_get(0x07);
    if ((g ^ sis.sr07) & 0x04) {
        sr_set(0x07, (u8)((g & ~0x04) | (sis.sr07 & 0x04)));
        diff = 1;
    }
    sr_set(0x05, lock);
    card_dirty |= diff;
    if (diff)                                   /* (said only when it put something back: most sessions leave none) */
        kprintf("GLOS-DISPLAY sis settled: sr20=%02x sr21=%02x sr27=%02x sr2c=%02x sr39=%02x sr0b=%02x sr07=%02x put "
                "back\n", got[0], got[1], got[2], got[3], got[4], b, g);
}

/* The Permedia 2 (104C:3D07, TI's, the CT6610 in bench E; 3D3D:0007, 3Dlabs' own), DOS-GL's (2026-12-11): a program
   killed in its own mode leaves the chip's SVGA switched off (ChipConfig 0x70 bits 0x22 cleared: the VGA's ports
   don't answer, so the VBE BIOS lists no mode, and a BIOS call that waits on 3DAh's retrace hangs the PC: bench E,
   17:35), the GP's timing generator on, its own clock and RAMDAC modes. As the SiS's: the values GLOS found at its
   start in text mode (pm2_snapshot, from display_pci_ready), put back at a session's end before the BIOS's mode set
   (pm2_settle), in DOS-GL's tested order (its device's restore, docs/permedia2.md on RetroGPU's pm2): the RAMDAC
   blanked (TVP4020 index 1Eh bit 0, DACPowerDown), VideoControl, VClkCtl, the RAMDAC's 18h, 19h and 06h, ChipConfig's
   two bits, SR05 and GR09, the apertures and BypassWriteMask; the caller's mode set next, forced (display_card_dirty),
   and 1Eh as found after it (display_card_unblank). Region 0 (BAR0) alone, its control registers: never 0x2000-0x2FFF
   (a read takes a word from the output FIFO), nothing from 0x8000 up, no MemConfig, no PLL (20h-22h are write-only
   in effect: the BIOS's mode set sets the VGA's clock). Only when the card is found changed: after a clean close
   (DOS-GL's own restore) nothing is written. The memory clock (DOS-GL's DGL_PM2_MCLK=83, 2026-12-13: the TVP4020's
   MCLK PLL raised from TI's power-on 50.11 MHz to 82.93, with slower SGRAM timings in MemConfig) is put back when
   MemConfig isn't as found at the start: the PLL to its power-on values (indexed 30h = 1Ch, 32h = 0Ah, 31h = 02h,
   then 33h bit 4, its lock, waited for 100 ms at most), BootAddress (1080h) = 20h, then MemConfig (10C0h) as found:
   DOS-GL's order. A stuck engine's exit had left it raised (bench E, 2026-12-13). */
static struct {
    u8 taken, unblank, d1e, d18, d19, d06, sr05, gr09;
    u8 desk_ok;                         /* (12-21) the desktop own mode's values noted: desk_cc .. desk_mem */
    u32 desk_cc, desk_vc, desk_vclk, desk_mem;
    u32 cc, vclk, ap1, ap2, bypass, vc, memcfg;
    u8 bus, dev, fn, bm_was;                    /* (its PCI address: the engine's settle turns bus mastering off) */
    u8 bm_saved;                                /* (12-24) bm_was holds a bus_master(0)'s; else (1) sets the bit */
    u16 vendor, device;
    u16 pcicmd;                                 /* (12-24) its PCI command as found at the start */
} pm2;
static volatile u32 *pm2_r0;                    /* (region 0, mapped whenever the card is there: the settle needs it,
                                                   a snapshot or none) */

static u32 pm2_rd(u32 off) { return pm2_r0[off / 4]; }
static void pm2_wr(u32 off, u32 v) { pm2_r0[off / 4] = v; }
static void pm2_dac_room(void)                  /* (room in the input FIFO first, as X and DOS-GL's layer wait: bounded) */
{
    u32 n;
    for (n = 0; n < 20000 && pm2_rd(0x0018) == 0; n++) ;
}
static u8 pm2_dac_rd(u8 i)
{
    int k;
    pm2_dac_room();
    pm2_wr(0x4000, i);
    for (k = 0; k < 5; k++)                     /* (X's GLINTDACDelay(5): bus reads between the index and the data) */
        (void)pm2_rd(0x0018);
    return (u8)pm2_rd(0x4050);
}
static void pm2_dac_wr(u8 i, u8 v)
{
    pm2_dac_room();
    pm2_wr(0x4000, i);
    pm2_wr(0x4050, v);
}
static u8 gr_get(u8 i) { outb(0x3CE, i); return inb(0x3CF); }
static void gr_set(u8 i, u8 v) { outb(0x3CE, i); outb(0x3CF, v); }

static void pm2_snapshot(void)
{
    struct pci_dev *pd = pci_find(0x104C, 0x3D07, 0);
    u32 bar;
    if (!pd)
        pd = pci_find(0x3D3D, 0x0007, 0);
    if (!pd || pd->class != 0x03 || (pd->bar[0] & 1) || !(bar = pd->bar[0] & ~15u))
        return;
    if (!(pm2_r0 = mm_dev_map(bar, 0x8000)))
        return;
    pm2.bus = (u8)pd->bus, pm2.dev = (u8)pd->dev, pm2.fn = (u8)pd->fn;
    pm2.vendor = pd->vendor, pm2.device = pd->device;
    pm2.pcicmd = (u16)pci_read32(pd->bus, pd->dev, pd->fn, 0x04);
    if (gr_get(0x06) & 1) {                     /* (a graphics mode: a warm start from one; not the BIOS's values) */
        kprintf("GLOS-DISPLAY 3dlabs no snapshot: not in text mode\n");
        return;
    }
    pm2.cc = pm2_rd(0x0070);
    if (!(pm2.cc & 0x02)) {                     /* (the SVGA off already: a start after a kill; nothing to keep) */
        kprintf("GLOS-DISPLAY 3dlabs no snapshot: its VGA off (chipconfig=%08x)\n", pm2.cc);
        return;
    }
    pm2.vclk = pm2_rd(0x0040), pm2.ap1 = pm2_rd(0x0050), pm2.ap2 = pm2_rd(0x0058);
    pm2.bypass = pm2_rd(0x1100), pm2.vc = pm2_rd(0x3058), pm2.memcfg = pm2_rd(0x10C0);
    pm2.d1e = pm2_dac_rd(0x1E), pm2.d18 = pm2_dac_rd(0x18), pm2.d19 = pm2_dac_rd(0x19), pm2.d06 = pm2_dac_rd(0x06);
    pm2.sr05 = sr_get(0x05), pm2.gr09 = gr_get(0x09);
    pm2.taken = 1;
    kprintf("GLOS-DISPLAY 3dlabs snapshot chipconfig=%08x vclk=%08x vc=%08x ap=%08x,%08x bypass=%08x dac=%02x,%02x,%02x,%02x "
            "sr05=%02x gr09=%02x memconfig=%08x\n", pm2.cc, pm2.vclk, pm2.vc, pm2.ap1, pm2.ap2, pm2.bypass, pm2.d1e, pm2.d18,
            pm2.d19, pm2.d06, pm2.sr05, pm2.gr09, pm2.memcfg);
}

/* About us microseconds: port 80h's reads (one an ISA cycle, ~1 us), for the waits shorter than a tick. */
static void pm2_us(u32 us)
{
    while (us--)
        (void)inb(0x80);
}

static void pm2_wait_ms(u32 ms)
{
    u32 until = timer_ticks() + ms + 1, n;       /* (1024 Hz: ms ticks, and one more for the one under way) */
    for (n = 0; n < 4000000 && (s32)(timer_ticks() - until) < 0; n++)
        (void)inb(0x80);
}

/* The power-on clock, then the BIOS's timings (DOS-GL's put_back, hal/src/pm2/mclk.c): the PLL (indexed 30h = 1Ch,
   32h = 0Ah, 31h = 02h), its lock (33h bit 4, 100 ms at most), BootAddress 20h, MemConfig as found at the start, and
   1 ms for the memory controller to start again. 1: the PLL locked. */
static int pm2_put_back(void)
{
    u32 n, until, locked = 0;
    pm2_dac_wr(0x30, 0x1C), pm2_dac_wr(0x32, 0x0A), pm2_dac_wr(0x31, 0x02);
    until = timer_ticks() + 103;
    for (n = 0; n < 200000 && !(locked = (pm2_dac_rd(0x33) & 0x10) != 0) && (s32)(timer_ticks() - until) < 0; n++) ;
    pm2_wr(0x1080, 0x20);
    pm2_wr(0x10C0, pm2.memcfg);
    pm2_wait_ms(1);
    return (int)locked;
}

/* Read back: MemConfig and BootAddress, three times each, all as written. */
static int pm2_held(void)
{
    u32 m[3], b[3], k;
    for (k = 0; k < 3; k++)
        m[k] = pm2_rd(0x10C0), b[k] = pm2_rd(0x1080);
    if (m[0] == pm2.memcfg && m[1] == pm2.memcfg && m[2] == pm2.memcfg && b[0] == 0x20 && b[1] == 0x20 && b[2] == 0x20)
        return 1;
    kprintf("GLOS-WARN 3dlabs memconfig reads %08x %08x %08x bootaddress %x %x %x (wanted %08x, 20)\n", m[0], m[1],
            m[2], b[0], b[1], b[2], pm2.memcfg);
    return 0;
}

/* The display's fetches stopped (VideoControl's enable off, 100 us) around the clock's and the memory's change:
   bench E's kill 4 (2026-12-15) had the program's mode still showing while the PLL relocked and MemConfig was
   written, and the memory controller answered in text cells until a power cycle (DOS-GL's video_off/video_on). */
static u32 pm2_video_off(void)
{
    u32 v = pm2_rd(0x3058);
    if (v & 1) {
        pm2_wr(0x3058, v & ~1u);
        pm2_us(100);
    }
    return v;
}

static void pm2_video_on(u32 v)
{
    if (v & 1)
        pm2_wr(0x3058, v);
}

/* The graphics processor's soft reset ("as a hardware reset" but for PCI: the memory controller too), the display's
   registers it sets to its own values kept (DOS-GL's pm2_soft_reset: VClkCtl, ChipConfig, FIFODiscon with bit 31
   clear, the apertures, BypassWriteMask all ones, the timing generator's 12), MemConfig and BootAddress the BIOS's
   after it. 0, or -1: never out of reset. */
static int pm2_soft_reset(void)
{
    u32 vclk = pm2_rd(0x0040), cc = pm2_rd(0x0070), discon = pm2_rd(0x0068), ap1 = pm2_rd(0x0050);
    u32 ap2 = pm2_rd(0x0058), vtg[12], k, until;
    for (k = 0; k < 12; k++)
        vtg[k] = pm2_rd(0x3000 + 8 * k);
    pm2_wr(0x0000, 0);
    pm2_us(100);
    until = timer_ticks() + 103;
    while (pm2_rd(0x0000) & 0x80000000u)
        if ((s32)(timer_ticks() - until) >= 0)
            return -1;
    pm2_wr(0x1080, 0x20);
    pm2_wr(0x10C0, pm2.memcfg);
    pm2_wait_ms(1);
    pm2_wr(0x0070, cc);
    pm2_wr(0x0068, discon & 0x7FFFFFFFu);
    pm2_wr(0x0050, ap1), pm2_wr(0x0058, ap2);
    pm2_wr(0x1100, 0xFFFFFFFFu);
    pm2_wr(0x0040, vclk);
    for (k = 0; k < 12; k++)
        pm2_wr(0x3000 + 8 * k, vtg[k]);
    return 0;
}

/* The memory clock as at power-on and MemConfig as found, in DOS-GL's tested order (pm2_mclk_restore): the display's
   fetches off, the put-back, on again, read back; failing that, the soft reset and the put-back once more. 0, or -1:
   the memory controller doesn't hold it (a power cycle; no mode set may be made onto it). */
static int pm2_mclk_back(u32 memcfg)
{
    u32 vc = pm2_video_off();
    int locked = pm2_put_back(), again = 0;
    pm2_video_on(vc);
    if (!pm2_held()) {
        again = 1;
        kprintf("GLOS-WARN 3dlabs mclk put-back not held: soft reset and again\n");
        vc = pm2_video_off();
        if (pm2_soft_reset() == 0)
            locked = pm2_put_back();
        pm2_video_on(vc);
        if (!pm2_held()) {
            kprintf("GLOS-WARN 3dlabs memory controller not answering after the soft reset (a power cycle)\n");
            return -1;
        }
    }
    kprintf("GLOS-DISPLAY 3dlabs mclk put back: memconfig=%08x -> %08x lock=%d%s\n", memcfg, pm2.memcfg, locked,
            again ? " (after a soft reset)" : "");
    return 0;
}

/* (12-21) The Permedia 2's registers as GLOS's own desktop mode has them (after mode_set), so that a session's end
   that leaves them so isn't taken for a program's leftovers (each windowed start's stub session, as the SiS's) */
static void pm2_desk_note(int on)
{
    if (!pm2_r0 || !pm2.taken)
        return;
    pm2.desk_ok = (u8)on;
    if (on)
        pm2.desk_cc = pm2_rd(0x0070), pm2.desk_vc = pm2_rd(0x3058), pm2.desk_vclk = pm2_rd(0x0040),
        pm2.desk_mem = pm2_rd(0x10C0);
}

/* (W5, docs/glwin-w5.md "The Permedia 2") After a windowed GL claimant's settle reset the chip (a kill, a take):
   MemConfig, BootAddress and the memory clock as at power-on again (the snapshot's), the desktop shown meanwhile, as
   pm2_settle does after its own reset. 0, or -1 (the memory controller doesn't hold it). */
int display_pm2_reset_back(void)
{
    u32 m;
    if (!pm2_r0 || !pm2.taken)
        return 0;                               /* (no snapshot: nothing known to put back) */
    m = pm2_rd(0x10C0);
    return m != pm2.memcfg ? pm2_mclk_back(m) : 0;
}

/* (pm2-settle, DOS-GL's settle.c) The engine's settle turns bus mastering off during its reset and back as found
   after: byte 04h alone (a 32-bit write would clear the status register's bits it read as set), as mga.c's. */
static void pm2_bus_master(int on)
{
    u8 c = (u8)pci_read32(pm2.bus, pm2.dev, pm2.fn, 0x04);
    if (!on) {
        pm2.bm_was = c & 4;
        pm2.bm_saved = 1;
        c &= (u8)~4u;
    } else {                                    /* (12-24, the Tualatin: a windowed claim's (1) with no (0) before
                                                   took bus mastering off, bm_was being 0: on is on) */
        c = (u8)(pm2.bm_saved ? (c & ~4u) | pm2.bm_was : c | 4u);
        pm2.bm_saved = 0;
    }
    pci_write8(pm2.bus, pm2.dev, pm2.fn, 0x04, c);
}

/* (W5, 2026-12-21: RetroGPU's windowed-GL plan, the SiS 6326 and the Permedia 2) The card a windowed DOS-GL claims when
   their RetroGPU family draws the desktop (rgdesk), described for radeon_gpu_up as a Radeon's is: the memory BAR that
   holds the screen; its registers' BAR (the SiS's 64 KB window at BAR 1, the Permedia 2's region 0), mapped into the
   claimant's view while it holds the lock; its memory as the family measures it, else the BIOS's VBE total; and the
   ranges RetroGPU's layer keeps (the SiS's 3E0000h-400000h). 1, or 0: neither card, or not mapped. */
static volatile u32 *sis_mmio;
static struct pci_dev *sis_w5_pd;
static void sis_bm(int on)                      /* its bus mastering, at the PCI command register (as radeon_bm) */
{
    u32 c = pci_read32(sis_w5_pd->bus, sis_w5_pd->dev, sis_w5_pd->fn, 0x04);
    pci_write32(sis_w5_pd->bus, sis_w5_pd->dev, sis_w5_pd->fn, 0x04, on ? (c & 0xFFFFu) | 4u : (c & 0xFFFFu) & ~4u);
}

static rg_range w5_res[12];

/* (W3, DOS-GL's docs/glwin-w3.md) The NVIDIA cards windowed GL knows: arch 30 (the FX 5200's NV34 and its kin) and
   arch 40 (the 6200, the 7600 GT's G73) */
static int w3_nv_id(u16 dev)
{
    static const u16 ids[] = { 0x0320, 0x0321, 0x0322, 0x0323, 0x0326, 0x0327, 0x032A, 0x032B, 0x0140, 0x0141,
                               0x0142, 0x0143, 0x0145, 0x0147, 0x014A, 0x014D, 0x014E, 0x014F, 0x0390, 0x0391,
                               0x0392, 0x0393, 0x0394, 0x0395 };
    u32 i;
    for (i = 0; i < ARRAY_SIZE(ids); i++)
        if (ids[i] == dev)
            return 1;
    return 0;
}

static volatile u8 *w3_regs;                    /* (W3) BAR0's first 4 MB + 4 KB: PFIFO, PGRAPH 400700h */
static struct pci_dev *w3_pd;

static struct pci_dev *w3_nv(void)
{
    struct pci_dev *pd;
    int j;
    if (w3_pd)
        return w3_pd;
    for (j = 0; (pd = pci_at(j)) != 0; j++)
        if (pd->vendor == 0x10DE && pd->class == 0x03 && w3_nv_id(pd->device) && !(pd->bar[0] & 1)
            && (pd->bar[0] & ~15u))
            break;
    if (!pd)
        return 0;
    if (!(w3_regs = own_nv_regs(pd->device)))
        w3_regs = mm_dev_map(pd->bar[0] & ~15u, 0x401000u);
    return w3_regs ? (w3_pd = pd) : 0;
}

static int w5_desc(struct radeon_gpu_desc *rd, u32 phys)
{
    static u32 said;
    struct pci_dev *pd;
    volatile u32 *regs = 0;
    void (*bm)(int) = 0;
    u32 i, rb = 0, rlen = 0, vram;
    int n;
    if ((pd = pci_find(0x1039, 0x6326, 0)) != 0 && pd->class == 0x03 && !(pd->bar[1] & 1) && (pd->bar[1] & ~15u)) {
        if (!sis_mmio)
            sis_mmio = mm_dev_map(pd->bar[1] & ~15u, 0x10000);
        sis_w5_pd = pd;
        regs = sis_mmio, rb = pd->bar[1] & ~15u, rlen = 0x10000, bm = sis_bm;
    } else if (pm2_r0 && (pd = pci_find(pm2.vendor, pm2.device, 0)) != 0) {
        regs = pm2_r0, rb = pd->bar[0] & ~15u, rlen = pd->bar_size[0] ? pd->bar_size[0] : 0x20000u, bm = pm2_bus_master;
    } else if ((pd = w3_nv()) != 0) {           /* (W3: the app's view BAR0 whole, 16 MB; the kernel's 4 MB + 4 KB) */
        regs = (volatile u32 *)w3_regs, rb = pd->bar[0] & ~15u;
        rlen = pd->bar_size[0] >= 0x1000000u ? 0x1000000u : pd->bar_size[0] >= 0x801000u ? pd->bar_size[0] : 0;
        if (!rlen)
            return 0;
    } else {
        return 0;
    }
    if (!regs)
        return 0;
    memset(rd, 0, sizeof *rd);
    rd->vendor = pd->vendor, rd->device = pd->device, rd->revision = pd->rev;
    for (i = 0; i < 6 && !rd->bar0; i++)        /* (the memory BAR the screen is in) */
        if (!(pd->bar[i] & 1) && (pd->bar[i] & ~15u) && phys >= (pd->bar[i] & ~15u)
            && phys - (pd->bar[i] & ~15u) < pd->bar_size[i])
            rd->bar0 = pd->bar[i] & ~15u, rd->bar0_bytes = pd->bar_size[i];
    if (!rd->bar0)
        return 0;
    rd->regs_phys = rb, rd->regs_bytes = rlen, rd->regs = regs;
    vram = rg_vram_measure(pd->vendor, pd->device, regs, 0, 0);
    if (!vram)
        vram = d.vbe_mem;                       /* (the family's means not in RetroGPU yet: the BIOS's total) */
    if (pd->vendor == 0x1039 && vram > 0x400000u) {
        /* (W5, docs/glwin-w5.md: above 4 MB only with SR21 D7 on (the aperture's upper half) and no other PCI BAR
           in BAR 0 + 4..8 MB, which the card's upper half would alias) */
        struct pci_dev *o;
        u32 lo = rd->bar0 + 0x400000u, hi = rd->bar0 + 0x800000u, k;
        int alias = 0, j;
        u8 lock, sr21;
        lock = sr_get(0x05);
        sr_set(0x05, 0x86);
        sr21 = sr_get(0x21);
        sr_set(0x05, lock);
        for (j = 0; (o = pci_at(j)) != 0 && !alias; j++)
            for (k = 0; k < 6 && o != pd; k++)
                if (!(o->bar[k] & 1) && (o->bar[k] & ~15u) && (o->bar[k] & ~15u) < hi
                    && (o->bar[k] & ~15u) + o->bar_size[k] > lo)
                    alias = 1;
        if (!(sr21 & 0x80) || alias) {
            kprintf("GLOS-DISPLAY w5 sis vram=%uKB kept to 4 MB: %s\n", vram / 1024,
                    !(sr21 & 0x80) ? "SR21 D7 off" : "another device's BAR in its upper 4 MB");
            vram = 0x400000u;
        }
    }
    n = vram ? rg_vram_reserved(pd->vendor, pd->device, vram, w5_res, (int)ARRAY_SIZE(w5_res)) : -1;
    rd->vram = vram, rd->res = w5_res, rd->nres = n < 0 ? 0 : n, rd->bus_master = bm;
    if (said != ((u32)pd->vendor << 16 | pd->device)) {
        said = (u32)pd->vendor << 16 | pd->device;
        for (i = 0; i < 6 && (pd->bar[i] & ~15u) != rd->bar0; i++) ;
        char res[80];                           /* (2027-01-01, DOS-GL's W3 lines: "glwin", every family's since
                                                   W3, not W5's alone; and the reserved ranges themselves) */
        u32 m = 0;
        int j;
        res[0] = 0;
        for (j = 0; j < n && m + 20 < sizeof res; j++)
            m += (u32)ksnprintf(res + m, sizeof res - m, " %x+%x", w5_res[j].off, w5_res[j].bytes);
        kprintf("GLOS-DISPLAY glwin %04x:%04x mem=bar%u %08x+%xh regs=%08x+%xh vram=%uKB%s reserved=%d%s\n",
                pd->vendor, pd->device, i, rd->bar0, rd->bar0_bytes, rb, rlen, vram / 1024,
                rg_vram_measure(pd->vendor, pd->device, regs, 0, 0) ? "" : " (the BIOS's)", n, res);
    }
    return 1;
}

/* The engine's settle, said in one line with what it found (DOS-GL's ask, 2026-12-15: so a check can tell DRAINED
   from IDLE): DMACount (30h), InFIFOSpace (18h), FIFODiscon (68h) and the PCI command byte read before the call. */
static int pm2_engine(void)
{
    u32 dma = pm2_rd(0x0030), fifo = pm2_rd(0x0018), disc = pm2_rd(0x0068);
    u8 cmd = (u8)pci_read32(pm2.bus, pm2.dev, pm2.fn, 0x04);
    int how = rg_engine_settle(pm2.vendor, pm2.device, pm2_r0, pm2_bus_master);
    kprintf("GLOS-DISPLAY 3dlabs settle=%s dmacount=%08x infifo=%u fifodiscon=%08x cmd=%02x\n",
            how == RG_SETTLE_IDLE ? "idle" : how == RG_SETTLE_DRAINED ? "drained" : how == RG_SETTLE_RESET ? "reset"
            : how == RG_SETTLE_DEAD ? "dead" : "unknown", dma, fifo, disc, cmd);
    return how;
}

/* The engine first (DOS-GL's rg_engine_settle, its tested order: a DMA transfer waited for, the FIFO drained, else
   its soft reset, which keeps the display's registers but leaves MemConfig and BootAddress at the chip's reset
   values), then the display as found. 0, or -1: the engine is dead (busy after every reset): nothing more is
   written, bus mastering stays off, and no mode set may be made. */
/* (2026-12-24, the Tualatin: PCI command 0006 after each windowed claim, 02 once, so the VGA's ports no longer reached
   the card and own modes were refused) Its I/O, memory and bus-master bits put back as pm2_snapshot found them:
   at a claim's release and a kernel take (radeon_gpu.c), the text return (text_mode) and each session's end
   (pm2_settle). The chip itself seems to drop its I/O decode while its VGA is off in ChipConfig (an own mode, the
   window's): nothing else writes the command. Said each time it acts, with when. */
void display_pm2_pcicmd_back(const char *when)
{
    u16 pc;
    if (!pm2_r0 || !pm2.pcicmd)
        return;
    pc = (u16)pci_read32(pm2.bus, pm2.dev, pm2.fn, 0x04);
    if ((pc ^ pm2.pcicmd) & 7u) {
        pci_write8(pm2.bus, pm2.dev, pm2.fn, 0x04, (u8)((pc & ~7u) | (pm2.pcicmd & 7u)));
        kprintf("GLOS-DISPLAY 3dlabs pci command %04x put back to %04x's bits at %s\n", pc, pm2.pcicmd, when);
    }
}

static int pm2_settle(void)
{
    u32 cc, vc, vclk, memcfg;
    int how = RG_SETTLE_UNKNOWN;
    if (!pm2_r0)
        return 0;
    if (!pm2.taken) {                           /* (no snapshot: the engine alone) */
        how = pm2_engine();
        if (how == RG_SETTLE_RESET || how == RG_SETTLE_DEAD)
            kprintf("GLOS-WARN 3dlabs engine %s (no snapshot: the display left as it is)\n",
                    how == RG_SETTLE_DEAD ? "dead" : "reset");
        return how == RG_SETTLE_DEAD ? -1 : 0;
    }
    display_pm2_pcicmd_back("session");
    cc = pm2_rd(0x0070), vc = pm2_rd(0x3058), vclk = pm2_rd(0x0040), memcfg = pm2_rd(0x10C0);
    {
        /* (2026-12-14, bench E) Is the chip answering? After a restore's BIOS mode set it answered reads with values
           that changed from read to read (MemConfig 00000768, 00bd0752, 00420741; masks 007e074f, 00000743): nothing
           it said could be trusted, and the guard wrote the PLL and MemConfig onto it. So first: ChipConfig as
           found but for the SVGA bits a program sets itself (22h, put back below; DOS-GL's suggestion), and a
           differing MemConfig the same on three more reads. Else nothing is written: a power cycle is the cure. */
        u32 r1 = pm2_rd(0x10C0), r2 = pm2_rd(0x10C0), r3 = pm2_rd(0x10C0);
        if (((cc ^ pm2.cc) & ~0x22u) || cc == 0xFFFFFFFFu || r1 != memcfg || r2 != memcfg || r3 != memcfg) {
            kprintf("GLOS-WARN 3dlabs not answering: chipconfig=%08x (found %08x) memconfig reads %08x %08x %08x "
                    "%08x (nothing written; a power cycle)\n", cc, pm2.cc, memcfg, r1, r2, r3);
            return 0;
        }
    }
    /* The engine next, after that read-only look (a chip answering nonsense gets no writes, the engine's included) */
    how = pm2_engine();
    if (how != RG_SETTLE_DEAD && how != RG_SETTLE_RESET && pm2.desk_ok && cc == pm2.desk_cc && vc == pm2.desk_vc
        && vclk == pm2.desk_vclk && memcfg == pm2.desk_mem)
        return 0;                               /* (12-21: still the desktop's own mode, untouched: nothing put back) */
    if (how == RG_SETTLE_DEAD) {
        kprintf("GLOS-WARN 3dlabs engine dead: nothing more written, bus mastering off (a power cycle)\n");
        return -1;
    }
    if (how == RG_SETTLE_RESET) {               /* (its reset left MemConfig and BootAddress at the chip's values: the
                                                   BIOS's, and the memory clock they go with, put back below) */
        kprintf("GLOS-WARN 3dlabs engine reset (memconfig now %08x)\n", pm2_rd(0x10C0));
        memcfg = pm2_rd(0x10C0);
        cc = pm2_rd(0x0070), vc = pm2_rd(0x3058), vclk = pm2_rd(0x0040);
    }
    if (memcfg != pm2.memcfg && pm2_mclk_back(memcfg) < 0)    /* (its memory clock raised and not put back, or a
                                                   reset's: first, the display's fetches off around it) */
        return -1;                              /* (not held after a soft reset: no mode set onto it) */
    if (!((cc ^ pm2.cc) & 0x22) && vc == pm2.vc && vclk == pm2.vclk)
        return 0;                               /* (as found: the program's own close restored it) */
    pm2_dac_wr(0x1E, (u8)(pm2_dac_rd(0x1E) | 1));      /* blank, across the hand-over */
    pm2_wr(0x3058, pm2.vc);
    pm2_wr(0x0040, pm2.vclk);
    pm2_dac_wr(0x18, pm2.d18), pm2_dac_wr(0x19, pm2.d19), pm2_dac_wr(0x06, pm2.d06);
    pm2_wr(0x0070, (cc & ~0x22u) | (pm2.cc & 0x22u));  /* the SVGA on again */
    sr_set(0x05, pm2.sr05), gr_set(0x09, pm2.gr09);
    pm2_wr(0x0050, pm2.ap1), pm2_wr(0x0058, pm2.ap2);
    pm2_wr(0x1100, 0xFFFFFFFFu);                /* BypassWriteMask: all ones, nothing masked (TI's HRM 3.3.5: its reset
                                                   value undefined; on bench E it never reads back as the mask, only
                                                   what's on the memory data path, 0762h, so the snapshot of it was
                                                   junk written back, 2026-12-11 to 12-14). FBWriteMask (1140h) is
                                                   the engine's to set (FBHardwareWriteMask through its FIFO): left
                                                   to the next program, as before. */
    pm2.unblank = 1;
    card_dirty = 1;
    kprintf("GLOS-DISPLAY 3dlabs settled: found chipconfig=%08x vc=%08x vclk=%08x; snapshot put back (blank until "
            "the mode set)\n", cc, vc, vclk);   /* (what the program left: DOS-GL read it ambiguously, 2026-12-14) */
    return 0;
}

/* After the BIOS's mode set that follows a session's end, or GLOS's own: the Permedia 2's RAMDAC as found again
   (1Eh, DACPowerDown clear), if its guard blanked it. */
void display_card_unblank(void)
{
    if (pm2.taken && pm2.unblank) {
        pm2.unblank = 0;
        pm2_dac_wr(0x1E, pm2.d1e);
    }
}

/* A guard put the card's state back (display_card_settle): the mode set after it is to be made even when the
   BIOS's mode byte says the mode is already the one wanted (a program that drove the chip itself, not by the BIOS).
   Read once: 1, and cleared. */
int display_card_dirty(void)
{
    int d = card_dirty;
    card_dirty = 0;
    return d;
}

/* After GLOS's own direct-colour mode set on the SiS 6326 (mode_set): the DAC's 256 entries an identity ramp, i in
   each of red, green and blue, the identity however the DAC widens 5- and 6-bit components. A program killed with
   Glide's gamma ramp (1.7) loaded would leave the desktop brightened otherwise: the BIOS's VBE mode set doesn't load
   the DAC for a direct-colour mode (a mode 3's does, the text palette), and with SR07 bit 2 clear the palette
   applies to direct colour. DOS-GL's back end writes the same at its close: after a clean end, no change. Not for an
   8-bit desktop, whose palette is GLOS's own, nor at a session's end into text mode. */
static void sis_dac_identity(void)
{
    u32 k;
    if (!sis.taken)
        return;
    outb(0x3C8, 0);
    for (k = 0; k < 256; k++)
        outb(0x3C9, (u8)k), outb(0x3C9, (u8)k), outb(0x3C9, (u8)k);
}

/* Before a mode set the BIOS makes for GLOS outside this file (a session's end puts its first mode back:
   vm/session.c), which on a PC with no desktop is the only one: the P3's freeze at a kill was there. 0, or -1:
   the card is stuck past two resets, and no mode set may be made. */
int display_card_settle(void)
{
    int how;
    if (gpu_lock_app_held()) {                  /* (2026-12-24, DOS-GL's Tualatin step 8: a session's end over a live
                                                   windowed claim settled the Permedia 2's engine under its claimant,
                                                   infifo=125) The engine an app holds is its own to settle (its
                                                   release, or a kernel take's settle first): not touched here */
        kprintf("GLOS-DISPLAY end settle skipped: a windowed claim holds the engine\n");
        return 0;
    }
    how = radeon_settle(0);
    if (how == RADEON_DEAD) {                   /* (said too: 2026-12-18, a dead end left no line) */
        if (radeon_regs)
            kprintf("GLOS-DISPLAY end radeon settle=%d: dead, no mode set\n", how);
        return -1;
    }
    if (radeon_regs) {                          /* (the program's CP and write-backs off before its memory is freed) */
        /* (each step said, so that a freeze names the one it stopped in: the P3, 2026-12-10, froze at a session's
           end after DOS-GL's engine reset, and the guard, which speaks only when it acts, had said nothing) */
        kprintf("GLOS-DISPLAY end radeon settle=%d gen_int_status=%08x: its CP quieted next\n", how,
                radeon_regs[0x44 / 4]);         /* (GEN_INT_STATUS: the 9200's IRQ held after DOS-GL's reset, 12-10) */
        kprintf("GLOS-DISPLAY end radeon quiet\n");        /* (rg_engine_settle's own, 2026-12-18) */
    }
    savage_settle();
    sis_settle();
    if (pm2_settle() < 0)                       /* (its engine dead: no mode set onto it) */
        return -1;
    return 0;
}

int display_card_watched(void) { return radeon_regs != 0; }

/* (2026-12-18, t42pro's run: a machine switched away from came back to its CP stopped, DOS-GL called the engine stuck)
   A machine switched away from gives the screen back (ndscreen.c's R_GIVE, then GLOS's mode): as display_card_settle,
   but a Radeon's or a Rage 128's command processor kept for the machine's return: left to finish what it has queued,
   nothing written (rg_engine_drain, up to ~1 s), settled only if it's still busy after (it would hold the BIOS's
   mode set's writes). The other cards' settles as display_card_settle's. 0, or -1: stuck past its resets. */
int display_card_drain(void)
{
    volatile u32 *regs = radeon_lookup(), *r128 = regs ? 0 : r128_lookup();
    if (card_dead)
        return -1;
    if (regs || r128) {
        u16 dev = regs ? radeon_pd->device : r128_pd->device;
        int d = RG_SETTLE_IDLE, i;
        for (i = 0; i < 10 && (d = rg_engine_drain(0x1002, dev, regs ? regs : r128)) == RG_SETTLE_DEAD; i++)
            ;
        kprintf("GLOS-DISPLAY away %s drain=%d tries=%d\n", regs ? "radeon" : "rage128", d, i + 1);
        if (d == RG_SETTLE_DEAD) {
            if (regs ? radeon_settle(0) == RADEON_DEAD
                     : rg_engine_settle(0x1002, dev, r128, 0) == RG_SETTLE_DEAD)
                return -1;
        }
    }
    savage_settle();
    sis_settle();
    if (pm2_settle() < 0)
        return -1;
    return 0;
}

/* (2026-12-18, DOS-GL's review) A full-screen machine leaving the card, a Radeon's CP among what it may have left
   running (DOS-GL's rings: in the machine's own memory, a VDS-locked block under its AIC GART, or a block AGP reads
   directly), and the write-backs of its read pointer and scratch registers into that memory. mark: the machine's
   record of its CP (4 words: radeon_cp_mark). No Radeon: nothing.
   - end 0, switched away (still the card's as it leaves): idle waited for (its ring drained, reset only if wedged),
     so that no fetch is in flight when its AGP goes off (ndm.c agp_put_back, after); its CP left on for its
     return, and marked.
   - end 1, ended in front (owner): settled, then its CP and write-backs off, as at a session's end
     (display_card_settle), before its memory goes back.
   - end 1, ended while away (owner 0): the same only if the CP is still the machine's as it left it (the four words
     unchanged, the CP on): nobody has had it since, and the desktop's Radeon glue refuses a CP left on. Another
     program's since (its CP's set-up rewrote them): not touched, neither settled (it may be busy: a settle could
     reset it) nor quieted.
   0, or -1 if the engine had to be reset. */
/* A Rage 128 leaving with its machine (DOS-GL's review): switched away, drained (nothing written, its CCE kept;
   still busy after ~1 s: settled); ended in front, settled (its CCE stopped); ended while away: left alone (no
   check of whose its CCE is now: another program's may be running). */
static int r128_leave(int end, int owner)
{
    volatile u32 *regs = r128_lookup();
    int d = RG_SETTLE_IDLE, i;
    if (!regs || (end && !owner))
        return 0;
    if (!end) {
        for (i = 0; i < 10 && (d = rg_engine_drain(0x1002, r128_pd->device, regs)) == RG_SETTLE_DEAD; i++)
            ;
        if (d != RG_SETTLE_DEAD) {
            kprintf("GLOS-DISPLAY machine away rage128 drain=%d tries=%d\n", d, i + 1);
            return 0;
        }
    }
    d = rg_engine_settle(0x1002, r128_pd->device, regs, 0);
    kprintf("GLOS-DISPLAY machine %s rage128 settle=%d\n", end ? "end" : "away", d);
    return d == RG_SETTLE_IDLE || d == RG_SETTLE_DRAINED ? 0 : -1;
}

int display_radeon_leave(int end, int owner, u32 mark[4])
{
    volatile u32 *regs = radeon_lookup();
    int how;
    if (!regs)
        return r128_leave(end, owner);
    if (!owner) {
        u32 now[4];
        if (!mark[3])
            return 0;                           /* (its CP was off when the machine left) */
        radeon_cp_mark(regs, now);
        mark[3] = 0;
        if (now[0] != mark[0] || now[1] != mark[1] || now[2] != mark[2] || !now[3]) {
            kprintf("GLOS-DISPLAY machine end radeon cp another's since (base=%08x was %08x): left alone\n", now[0],
                    mark[0]);
            return 0;
        }
    }
    if (!end) {                                 /* (switched away: left to finish, nothing written, its CP kept for
                                                   its return; still busy after the wait: settled. UNKNOWN: the
                                                   layer has no drain for it: nothing done, never a settle) */
        int d = RG_SETTLE_IDLE, i;
        for (i = 0; i < 10 && (d = rg_engine_drain(0x1002, radeon_pd->device, regs)) == RG_SETTLE_DEAD; i++)
            ;                                   /* (~1 s: away isn't in a hurry, and a settle stops the CP the machine
                                                   expects back, which DOS-GL then takes for a stuck ring) */
        how = d == RG_SETTLE_UNKNOWN ? RADEON_IDLE : d == RG_SETTLE_DEAD ? radeon_settle(0) : rg_how(d);
        kprintf("GLOS-DISPLAY machine away radeon drain=%d tries=%d how=%d\n", d, i + 1, how);
        if (radeon_regs && how != RADEON_DEAD)
            radeon_cp_mark(radeon_regs, mark);
        return how == RADEON_IDLE || how == RADEON_SETTLED ? 0 : -1;
    }
    how = radeon_settle(0);                     /* (RetroGPU's settle: its CP and write-backs off) */
    if (radeon_regs && how != RADEON_DEAD) {
        u32 after[4];
        radeon_cp_mark(radeon_regs, after);
        mark[3] = 0;
        kprintf("GLOS-DISPLAY machine end radeon settle=%d%s: its CP quiet (csq=%08x)\n", how, owner ? "" : " away=1",
                after[3]);
    }
    return how == RADEON_IDLE || how == RADEON_SETTLED ? 0 : -1;
}

/* (M6) A drawn quarter's surface given back. A display_present under way in the desk thread still reads it: then
   it is parked, and that present gives it back when it ends. */
static void half_free(void)
{
    u32 f;
    if (!d.half)
        return;
    f = irq_save();
    if (d.presenting && !d.half_old) {
        d.half_old = d.half, d.half_old_bytes = d.half_bytes;
        d.half = 0, d.half_bytes = 0;
        irq_restore(f);
        return;
    }
    irq_restore(f);
    mm_win_free(d.half, d.half_bytes);
    d.half = 0, d.half_bytes = 0;
}

/* The desktop's mode set: 0, or -1 with why in the log. */
/* (display modes M3) The BIOS's mode an own timing is written over: any of the BIOS's at d.bpp, 640x480 first.
   Its number (m: its 4F01h block), or 0. d.w and d.h are left as 640x480 or as they were: the caller sets them. */
static u32 own_base(u8 *m)
{
    u16 list[128];
    u32 n, i, mode;
    d.w = 640, d.h = 480;
    if ((mode = find(m)) != 0)
        return mode;
    n = bios_modes(list, ARRAY_SIZE(list));
    for (i = 0; i < n; i++)
        if (describe(list[i], m) && le16(m + 0x12) <= 1600
            && (m[0x19] == d.bpp || (m[0x19] == 15 && d.bpp == 16) || (m[0x19] == 32 && d.bpp == 24)))
            return list[i];                     /* (24: GLOS's own packed mode over a 32-bit one, the ViRGE's) */
    return 0;
}

/* The whole size's timing when it is GLOS's own (a mode set's log line, its whole or a drawn quarter's). */
static void say_own(void)
{
    const struct hal_timing *t;
    u32 mhz;
    if (d.own_i < 0)
        return;
    t = &d.own[d.own_i].t;
    mhz = hal_timing_mhz(t);
    kprintf("GLOS-DISPLAY own %ux%ux%u total=%ux%u pclk=%u got=%u ref=%u refresh=%u.%03u zoom=%u\n", d.w, d.h,
            d.bpp, hal_timing_htotal(t), hal_timing_vtotal(t), t->pclk_khz, d.own_pclk, own_ref_khz(), mhz / 1000,
            mhz % 1000, d.own[d.own_i].zoom);
}

static int mode_set(void)
{
    d.power = DISPLAY_POWER_ON;                 /* (a mode set turns the screen on) */
    struct gfx_fmt f;
    struct rmregs r;
    u8 m[64];
    u32 pitch;
    void *fb;
    int parked = rgdesk_park();                 /* (a family's 2D let go before any BIOS call: the SiS's open register
                                                   window spoilt its 4F01h; put back if no mode is found) */

    if (!d.edid_asked) {                        /* (the monitor and its modes first: the size asked for may be one
                                                   only they have, display modes M3) */
        u32 seg = big_get();
        if (seg) {
            edid_read(seg);
            big_put(seg);
        }
    }
    if (!d.listed)
        list_modes();
    if (!d.mode)
        d.own_i = -1;                           /* (a size found anew; the same again, refresh's: it stays) */
    /* (M6: the last drawn quarter's surface is kept here, and given back below only when the new mode needs another
       size or none. A session's end sets the desktop's mode again from the session's thread, while the desk thread
       may be in display_present still, reading it: freed here, its pages were gone under that read, a kernel page
       fault, loopa-display's quarter draw-lcd case, 2026-12-02.) */
    d.drawn = 0;
    /* (a drawn quarter's mode is the BIOS's of the whole size: kept in d.mode, a set again (a session's end) would
       take it for the quarter's own: found anew) */
    if (d.mode && !bios_has_depth(d.w, d.h, d.bpp) && own_find(d.w, d.h) < 0 && drawn_find(d.w, d.h) >= 0)
        d.mode = 0;
    if (!d.mode && !bios_has_depth(d.w, d.h, d.bpp) && own_find(d.w, d.h) < 0 && drawn_find(d.w, d.h) >= 0) {
        u32 w = d.w, h = d.h;                   /* (a quarter drawn doubled: the BIOS's mode of the whole size) */
        int di = drawn_find(w, h), oi = own_find(d.dm[di].bw, d.dm[di].bh);
        d.w = d.dm[di].bw, d.h = d.dm[di].bh;
        if (oi >= 0 && d.own[oi].zoom == 1 && !d.own[oi].centred) {
            /* (the whole size is GLOS's own timing: its base mode, then the timing, as an own mode's set) */
            d.mode = (u16)own_base(m);
            if (d.mode)
                d.own_i = oi;
        } else {
            d.mode = (u16)find(m);
        }
        d.w = (u16)w, d.h = (u16)h;
        if (d.mode)
            d.drawn = 1;
    }
    if (!d.mode && (own_find(d.w, d.h) < 0 || (d.own[own_find(d.w, d.h)].zoom == 1 && !d.own[own_find(d.w, d.h)].centred)))
        d.mode = (u16)find(m);                  /* (a quarter mode (M4), a centred one (M9): GLOS's before the BIOS's) */
    if (!d.mode) {
        u32 w = d.w, h = d.h;                   /* (display modes M3: one GLOS times, from a BIOS mode of the depth) */
        int oi = own_find(w, h);
        if (oi >= 0) {
            d.mode = (u16)own_base(m);
            d.w = (u16)w, d.h = (u16)h;
            if (d.mode)
                d.own_i = oi;
        }
    }
    {
        /* (2026-12-21, the Tualatin's Permedia 2: a BIOS with no linear mode) GLOS's own mode with no BIOS mode beneath:
           set whole by the family's code from text mode (own_nobase: pm2_own_set), the mode's description made here */
        u32 nb_phys = 0;
        if ((!d.mode || d.mode == MODE_NOBASE) && own_nobase(&nb_phys) && own_find(d.w, d.h) >= 0
            && d.own[own_find(d.w, d.h)].zoom <= 1 && !d.own[own_find(d.w, d.h)].centred)
            d.own_i = own_find(d.w, d.h), d.mode = MODE_NOBASE;
    }
    if (!d.mode) {
        kprintf("GLOS-DISPLAY error=no-mode want=%ux%ux%u\n", d.w, d.h, d.bpp);
        {                                       /* (2026-12-24, athlon64's X1650: after a refused 16-bit set even a
                                                   32-bit BIOS mode set minutes before was no-mode: which step fails) */
            u16 list[128];
            u8 mi[64];
            u32 n = bios_modes(list, ARRAY_SIZE(list)), i, described = 0, depth = 0;
            for (i = 0; i < n; i++)
                if (describe(list[i], mi)) {
                    described++;
                    if (mi[0x19] == d.bpp)
                        depth++;
                }
            kprintf("GLOS-DISPLAY no-mode why bios_modes=%u described=%u at_depth=%u own_i=%d own_find=%d listed=%u\n", n,
                    described, depth, d.own_i, own_find(d.w, d.h), d.nmodes);
        }
        if (parked)
            rgdesk_unpark();
        return -1;
    }
    /* The engine down (drained, apps' views out) before the BIOS sets a mode: the mode set (re)programs the card
       under it, and mode_set brings it up again for a whole mode. (M6, 2026-12-02) Left up, a drawn quarter, which
       has no engine, kept the desktop's windows in its memory after the mode before's screen (a whole one, then
       the EDID's override making the size a drawn quarter), which the doubled screen covers: every present wrote
       over them, and after a DOS session they came back as the desktop's colour (quarter draw-lcd, natively). */
    mga_display_down();
    rgdesk_down();                          /* (K5: a family's 2D let go too) */
    radeon_gpu_down();                      /* (W2: its apps' blocks out of the card's memory) */
    /* From GLOS's own timing, the BIOS's mode set by way of its text mode: started from the own timing's registers
       and clock, the G400 BIOS's 4F02h clear of the card's memory crawled natively in 86Box (8.8 KB in 22 s:
       loopa-display's custom case after an EDID override; its mode sets from text mode, a session's end, were
       quick). */
    if (d.own_live)
        text_mode();
    if (d.mode == MODE_NOBASE) {                /* (no BIOS call: the own mode set from text, its description made) */
        const struct own_mode *o = &d.own[d.own_i];
        u32 px = own_pitch_px(d.w, d.bpp), bytes = d.bpp / 8u, nb_phys = 0;
        d.own_live = 1;
        if (own_set(&o->t, d.bpp, px, 1, &d.own_pclk) != 0 || !own_rate_ok(&o->t) || !own_nobase(&nb_phys)
            || nb_phys < 0x100000u) {
            /* (2026-12-23, the Tualatin's first own-mode set: the screen's base read before the module had found
               the card was 0, and the CPU-drawn desktop went over physical memory from 0, the system VM's IVT and
               DOS with it. The base is read after the set, and one below 1 MB (none) is refused: never drawn) */
            text_mode();
            kprintf("GLOS-DISPLAY error=own-mode %ux%ux%u pclk=%u fb=%08x (no BIOS mode beneath)\n", d.w, d.h, d.bpp,
                    o->t.pclk_khz, nb_phys);
            d.mode = 0, d.own_i = -1;
            return -1;
        }
        memset(m, 0, sizeof m);
        m[0x00] = 0x9B;                         /* (supported, colour, graphics, linear) */
        m[0x10] = (u8)(px * bytes), m[0x11] = (u8)((px * bytes) >> 8);
        m[0x32] = m[0x10], m[0x33] = m[0x11];
        m[0x12] = (u8)d.w, m[0x13] = (u8)(d.w >> 8), m[0x14] = (u8)d.h, m[0x15] = (u8)(d.h >> 8);
        m[0x18] = 1, m[0x19] = (u8)d.bpp, m[0x1B] = 6;
        if (d.bpp == 16)
            m[0x1F] = 5, m[0x20] = 11, m[0x21] = 6, m[0x22] = 5, m[0x23] = 5, m[0x24] = 0;
        else
            m[0x1F] = 8, m[0x20] = 16, m[0x21] = 8, m[0x22] = 8, m[0x23] = 8, m[0x24] = 0;
        memcpy(m + 0x36, m + 0x1F, 6);
        m[0x28] = (u8)nb_phys, m[0x29] = (u8)(nb_phys >> 8), m[0x2A] = (u8)(nb_phys >> 16), m[0x2B] = (u8)(nb_phys >> 24);
        kprintf("GLOS-DISPLAY own %ux%ux%u pclk=%u pitch=%u fb=%08x: no BIOS mode beneath (%s)\n", d.w, d.h, d.bpp,
                d.own_pclk, px * bytes, nb_phys, own_family() ? own_family() : "?");
        goto described;
    }
    if (!describe(d.mode, m))
        return -1;
    if (radeon_settle(1) == RADEON_DEAD) {
        kprintf("GLOS-DISPLAY error=card-stuck mode=%x\n", d.mode);
        return -1;
    }
    memset(&r, 0, sizeof r);
    r.eax = 0x4F02;
    r.ebx = d.mode | 0x4000u;                   /* with its linear framebuffer */
    if (d.own_i >= 0 ? !vbe(&r) : !vbe_set(&r, d.w, d.h)) {
        kprintf("GLOS-DISPLAY error=mode-set mode=%x ax=%04x\n", d.mode, r.eax & 0xFFFF);
        return -1;
    }
    if (d.own_i >= 0) {                         /* (the BIOS's mode the base; then the timing GLOS has for it) */
        const struct own_mode *o = &d.own[d.own_i];
        /* (the framebuffer's: a drawn quarter's screen is the own timing's whole width) */
        u32 px = own_pitch_px(d.drawn ? o->t.h_active : d.w, d.bpp);
        d.own_live = 1;
        if (own_set(&o->t, d.bpp, px, o->zoom, &d.own_pclk) != 0 || !own_rate_ok(&o->t)) {
            memset(&r, 0, sizeof r);            /* (the BIOS's mode again, whole) */
            r.eax = 0x4F02;
            r.ebx = d.mode | 0x4000u;
            vbe(&r);
            text_mode();
            kprintf("GLOS-DISPLAY error=own-mode %ux%ux%u pclk=%u\n", d.w, d.h, d.bpp, o->t.pclk_khz);
            d.mode = 0, d.own_i = -1;
            return -1;
        }
    }
described:
    f.bpp = (u8)(d.bpp == 8 ? 8 : d.bpp == 16 ? 16 : d.bpp == 24 ? 24 : 32);    /* (24: packed, an own mode's) */
    if (f.bpp != 8)
        sis_dac_identity();                     /* (a killed Glide program's gamma ramp: not on the desktop) */
    display_card_unblank();                     /* (a Permedia 2 its guard blanked: shown again) */
    f.rsize = m[0x1F], f.rpos = m[0x20], f.gsize = m[0x21], f.gpos = m[0x22], f.bsize = m[0x23], f.bpos = m[0x24];
    pitch = le16(m + 0x10);
    if (le16(m + 0x32) >= (u32)d.w * (f.bpp / 8u)) {    /* VBE 3: the linear framebuffer's own layout */
        pitch = le16(m + 0x32);
        if (f.bpp != 8 && (m[0x36] | m[0x38] | m[0x3A]))   /* (2026-12-20, DOS-GL's VSCAN: a VBE 1.2 BIOS has no
                                                   36h-3Bh, 86Box's ViRGE's, whose row own_lfb_fix fills in: all its
                                                   15- and 16-bit desktops were drawn with every channel 0, black) */
            f.rsize = m[0x36], f.rpos = m[0x37], f.gsize = m[0x38], f.gpos = m[0x39], f.bsize = m[0x3A], f.bpos = m[0x3B];
    }
    d.phys = le32(m + 0x28);
    if (d.own_i >= 0) {                         /* (its own pitch: as the family's CRTC counts it) */
        pitch = own_pitch_px(d.drawn ? d.own[d.own_i].t.h_active : d.w, d.bpp) * (f.bpp / 8u);
        d.own_pitch = pitch;
    }
    if (d.drawn) {                              /* (M6: the screen is the whole size; the desktop's surface the half,
                                                   in memory, each change copied doubled: display_present) */
        u32 bw = le16(m + 0x12), bh = le16(m + 0x14);
        if (d.own_i >= 0)                       /* (the own timing's size, not its base mode's) */
            bw = d.own[d.own_i].t.h_active, bh = d.own[d.own_i].t.v_active;
        if (!(fb = mm_fb_map(d.phys, pitch * bh))) {
            text_mode();
            kprintf("GLOS-DISPLAY error=too-big bytes=%u\n", pitch * bh);
            return -1;
        }
        gfx_init(&d.real, fb, bw, bh, pitch, &f);
        if (d.half && d.half_bytes != (u32)d.w * d.h * (f.bpp / 8u))
            half_free();                        /* (another size: the surface before given back) */
        if (!d.half) {
            d.half_bytes = (u32)d.w * d.h * (f.bpp / 8u);
            if (!(d.half = mm_win_alloc(d.half_bytes))) {
                text_mode();
                kprintf("GLOS-DISPLAY error=no-memory drawn=%ux%u\n", d.w, d.h);
                d.half_bytes = 0, d.drawn = 0;
                return -1;
            }
        }
        gfx_init(&d.fb, d.half, d.w, d.h, (u32)d.w * (f.bpp / 8u), &f);
        gfx_fill(&d.real, 0, 0, bw, bh, 0x000000);
        if (f.bpp == 8)
            palette();
        d.on = 1;
        mm_vga_hide(hidden());
        vkbc_desk(!d.held);
        kprintf("GLOS-DISPLAY on mode=%x %ux%ux%u drawn of %ux%u pitch=%u lfb=%08x\n", d.mode, d.w, d.h, d.bpp, bw,
                bh, pitch, d.phys);
        say_own();                              /* (the whole size's timing, GLOS's own: said for a drawn quarter
                                                   too, 2026-12-06: GLOS.CFG read before the first mode set, kfile.c,
                                                   left no other mode set to say it) */
        if (!d.held)
            mixer_desktop(1);
        return 0;
    }
    half_free();                                /* (a whole mode: a drawn quarter's surface no longer needed) */
    if (!(fb = mm_fb_map(d.phys, pitch * d.h))) {
        text_mode();
        kprintf("GLOS-DISPLAY error=too-big bytes=%u\n", pitch * d.h);
        return -1;
    }
    gfx_init(&d.fb, fb, d.w, d.h, pitch, &f);
    {
        /* Each line's padding beyond the width black: a width not in 8s (1366) is shown to the next character's end
           (1368), its last columns the padding's, which nothing draws: the FX 5200 showed the card's memory there as
           noise, bench G 2026-12-03. */
        u32 used = (u32)d.w * (f.bpp / 8u), y;
        if (pitch > used)
            for (y = 0; y < d.h; y++)
                memset((u8 *)fb + y * pitch + used, 0, pitch - used);
    }
    if (f.bpp == 8)
        palette();
    if (mga_display_up(d.fb.pix, d.phys, pitch, f.bpp, d.h))
        d.fb.dev = &mga_dev;                    /* (the engine draws on it: M7 step D) */
    else if (rgdesk_up(d.fb.pix, d.phys, pitch, f.bpp == 16 && f.gsize == 5 ? 15 : f.bpp, d.w, d.h))
        d.fb.dev = &rgdesk_dev;                 /* (K5: another family's 2D, its loadable module's: rgdesk.c) */
    if (d.fb.dev != &mga_dev && radeon_pd && radeon_regs) {    /* (W2 G2: a Radeon's VRAM heap for windowed GL) */
        struct radeon_gpu_desc rd;
        memset(&rd, 0, sizeof rd);
        rd.device = radeon_pd->device, rd.revision = radeon_pd->rev;
        rd.bar0 = radeon_pd->bar[0] & ~15u, rd.bar0_bytes = radeon_pd->bar_size[0];
        rd.regs_phys = radeon_pd->bar[2] & ~15u, rd.regs_bytes = ati_regs_len, rd.regs = radeon_regs;
        rd.vram = vram_measured, rd.res = vram_res, rd.nres = vram_nres, rd.bus_master = radeon_bm;
        radeon_gpu_up(&rd, d.phys, pitch, f.bpp, d.h);
    } else if (d.fb.dev != &mga_dev) {         /* (W5: the SiS 6326's or the Permedia 2's, as a Radeon's; 12-21: also
                                                   with the module lent to a claim, the CPU drawing (rgdesk_up 0): a
                                                   session's end under a claim left the card down and its claimant
                                                   waiting at BEGIN for good, the P3) */
        struct radeon_gpu_desc rd;
        static u8 w3_said;
        if (!w5_desc(&rd, d.phys)) {
        } else if (rd.vendor == 0x10DE && (!(f.bpp == 32 || (f.bpp == 16 && f.gsize == 6)) || (pitch & 63)
                                           || ((d.phys - rd.bar0) & 63))) {
            if (!w3_said++)                     /* (W3, DOS-GL: the NV back end's surfaces: 565 or x888, 64 bytes) */
                kprintf("GLOS-DISPLAY w3 no windowed GL on this desktop: %ubpp g%u pitch=%u offset=%x (565 or x888, "
                        "pitch and offset multiples of 64 bytes)\n", f.bpp, f.gsize, pitch, d.phys - rd.bar0);
        } else {
            radeon_gpu_up(&rd, d.phys, pitch, f.bpp, d.h);
        }
    }
    sis_desk_note();                            /* (W5: the guard's registers as this desktop has them) */
    pm2_desk_note(1);
    d.on = 1;
    mm_vga_hide(hidden());
    vkbc_desk(!d.held);
    kprintf("GLOS-DISPLAY on mode=%x %ux%ux%u pitch=%u lfb=%08x rgb=%u.%u.%u dac=%u\n", d.mode, d.w, d.h, d.bpp, pitch,
            d.phys, f.rsize, f.gsize, f.bsize, f.bpp == 8 ? d.dac : 0);
    say_own();
    if (!d.held)
        mixer_desktop(1);                       /* (the mixer is the desktop's: M8) */
    return 0;
}

static void blank(struct gfx_surface *fb) { gfx_fill(fb, 0, 0, fb->w, fb->h, 0x808080); }

int display_own_now(u32 *w, u32 *h, u32 *pitch)
{
    if (!d.on || d.held || d.own_i < 0)
        return 0;
    *w = d.w, *h = d.h, *pitch = d.own_pitch;
    if (d.drawn)                                /* (a quarter drawn into it: the screen is the timing's whole size) */
        *w = d.real.w, *h = d.real.h;
    return 1;
}

/* (2026-12-17) The own mode's depth while one is on, else 0: a 24-bit packed one is GLOS's over a 32-bit BIOS mode
   (the ViRGE's), whose 4F01h block says 32: glos shot reads three bytes a pixel then (kernel/dos/shot.c). */
u32 display_own_bpp(void) { return d.on && !d.held && d.own_i >= 0 ? d.bpp : 0; }

/* (2026-12-17) The desktop's framebuffer, physical, while it has the screen (else 0): glos shot's, where the BIOS
   lists no linear one (the ViRGE's: GLOS opens its window itself, own_lfb_fix), which read through the banked
   window gave black at every depth. */
u32 display_phys_now(void) { return d.on && !d.held ? d.phys : 0; }

void display_painter(void (*paint)(struct gfx_surface *fb)) { d.paint = d.home = paint ? paint : blank; }

/* The screen, while the desktop draws on it: not a session's, not the test card's. */
struct gfx_surface *display_fb(void) { return d.on && !d.held && d.paint != gfx_testcard ? &d.fb : 0; }

/* (2.28) The desktop's screen as it is laid out, also while a session holds the card (what VERSION's GPUWIN and
   DRAW_GPU describe, as GPU and GLWIN are the desktop's even under a session): NULL without a desktop. */
struct gfx_surface *display_desktop_fb(void) { return d.on && d.paint != gfx_testcard ? &d.fb : 0; }

void display_sync(void)
{
    mga_display_sync();
    if (d.fb.dev == &rgdesk_dev)                /* (K5: a loadable family's engine, before the CPU reads or writes) */
        rgdesk_dev.sync(&d.fb);
}

void display_cursor_image(const u8 *and_mask, const u8 *xor_mask)
{
    mga_cursor_image(and_mask, xor_mask);
    rgdesk_cursor_image(and_mask, xor_mask);
}

void display_evicter(void (*evict)(void)) { d.evict = evict; }

static void leaving(void)                       /* the card's memory is about to be another's, or laid out again */
{
    if (d.evict && mga_display_on())
        d.evict();
}

void *display_vram_alloc(u32 bytes) { return mga_store_alloc(bytes); }
int display_vram_free(void *p) { return mga_store_free(p); }
const struct gfx_dev *display_vram_dev(const void *p) { return mga_store_dev(p); }
void display_vram_limit(u32 bytes) { mga_store_limit(bytes); }

int display_cursor(int on, s32 x, s32 y)
{
    return d.on && !d.held && !d.drawn && (mga_cursor(on, x, y) || rgdesk_cursor(on, x, y));
}

/* (2026-12-20) The card's cursor as shown, for shots and VNC: the Matrox's or a family module's. */
int display_cursor_state(s32 *x, s32 *y, const u8 **and_mask, const u8 **xor_mask)
{
    return mga_cursor_state(x, y, and_mask, xor_mask) || rgdesk_cursor_state(x, y, and_mask, xor_mask);
}

/* (M6) What the desktop drew, doubled onto the screen: each pixel of the half (src) two by two of the whole (dst). */
static void present_rect(const struct gfx_surface *src, const struct gfx_surface *dst, s32 x, s32 y, s32 w, s32 h)
{
    u32 bpp = src->fmt.bpp / 8u, r, c;
    if (x < 0)
        w += x, x = 0;
    if (y < 0)
        h += y, y = 0;
    if (x + w > src->w)
        w = src->w - x;
    if (y + h > src->h)
        h = src->h - y;
    if (2 * (x + w) > dst->w)
        w = dst->w / 2 - x;
    if (2 * (y + h) > dst->h)
        h = dst->h / 2 - y;
    if (w <= 0 || h <= 0)
        return;
    for (r = 0; r < (u32)h; r++) {
        const u8 *s = src->pix + (u32)(y + (s32)r) * src->pitch + (u32)x * bpp;
        u8 *t0 = dst->pix + (u32)(2 * (y + (s32)r)) * dst->pitch + (u32)(2 * x) * bpp, *t1 = t0 + dst->pitch;
        if (bpp == 2) {
            const u16 *s16 = (const u16 *)s;
            u32 *a = (u32 *)t0, *b = (u32 *)t1;
            for (c = 0; c < (u32)w; c++) {
                u32 v = s16[c] | (u32)s16[c] << 16;
                a[c] = v, b[c] = v;
            }
        } else if (bpp == 4) {
            const u32 *s32 = (const u32 *)s;
            u32 *a = (u32 *)t0, *b = (u32 *)t1;
            for (c = 0; c < (u32)w; c++)
                a[2 * c] = a[2 * c + 1] = b[2 * c] = b[2 * c + 1] = s32[c];
        } else {
            for (c = 0; c < (u32)w; c++)
                t0[2 * c] = t0[2 * c + 1] = t1[2 * c] = t1[2 * c + 1] = s[c];
        }
    }
}

/* (The surfaces as they are when it starts: a mode set from another thread meanwhile (a session's end, a setting)
   leaves the half it reads mapped, half_free's parking, until it ends.) */
void display_present(const struct gfx_region *rg)
{
    struct gfx_surface src, dst;
    void *old = 0;
    u32 i, bytes = 0, f = irq_save();
    if (!d.drawn || !d.on || d.held) {
        irq_restore(f);
        return;
    }
    src = d.fb, dst = d.real;
    d.presenting++;
    irq_restore(f);
    if (!rg)
        present_rect(&src, &dst, 0, 0, src.w, src.h);
    else
        for (i = 0; i < (u32)rg->n; i++)
            present_rect(&src, &dst, rg->r[i].x, rg->r[i].y, rg->r[i].w, rg->r[i].h);
    f = irq_save();
    if (!--d.presenting && d.half_old)
        old = d.half_old, bytes = d.half_old_bytes, d.half_old = 0, d.half_old_bytes = 0;
    irq_restore(f);
    if (old)
        mm_win_free(old, bytes);
}

void display_quarter_changed(void)
{
    char v[24];
    u32 w = 0, h = 0, b = 0, i = 0;
    if (d.listed) {
        u32 f = irq_save();                     /* (a wake: interrupts off, any thread: the config's here) */
        d.list_ask = 1;                         /* (the VM thread lists them again) */
        vm_kick();
        irq_restore(f);
    }
    if (kcfg_get("display", "mode", v, sizeof v) >= 0) {        /* (WxHxBITS: the mode asked for) */
        for (; v[i] >= '0' && v[i] <= '9'; i++)
            w = w * 10 + (u32)(v[i] - '0');
        for (i += v[i] == 'x'; v[i] >= '0' && v[i] <= '9'; i++)
            h = h * 10 + (u32)(v[i] - '0');
        for (i += v[i] == 'x'; v[i] >= '0' && v[i] <= '9'; i++)
            b = b * 10 + (u32)(v[i] - '0');
    }
    if (d.on && !d.held && w && h && (w != d.w || h != d.h)) {
        display_ask(DISPLAY_ON, w, h, b ? b : d.bpp);   /* (it fell back without the way's modes: again) */
        return;
    }
    if (d.on && !d.held) {                      /* (the desktop's size found anew, the new way: a quarter's, or a
                                                   centred one in the BIOS's place, M9; the VM thread lists first) */
        u32 f = irq_save();
        d.mode = 0;
        irq_restore(f);
        display_ask(DISPLAY_ON, 0, 0, 0);
    }
}

/* The display on a surface in the card's memory that is not the screen's own (a full-screen window's pixels,
   an app's: docs/v1/fullscreen-apps.md), or with NULL on the screen again. 1 if it is there now. */
int display_scanout(const struct gfx_surface *s)
{
    u32 off;
    if (!d.on || d.held || !mga_display_on())
        return 0;
    if (!s)
        return mga_scanout(MGA_SCAN_SCREEN, 0);
    off = (u32)(s->pix - (const u8 *)mga_vram_ptr(0));
    return s->pix >= (const u8 *)mga_vram_ptr(0) && off < mga_vram_size() && mga_scanout(off, s->pitch);
}

u32 display_scanout_phys(void) { return d.on ? mga_scanout_phys() : 0; }

/* A mode of its own for a full-screen window whose pixels are not the desktop's size (docs/v1/fullscreen-apps.md,
   F3): the card set to the mode of w by h at the desktop's depth, its memory kept, so that the display can be
   pointed at the window's pixels (display_scanout); the desktop's own pixels stay as they are, unseen. w 0: the
   desktop's mode again. (x, y): where the window's pixels are on the desktop (the cursor is placed from there).
   The mode is the BIOS's to set, by the system VM's thread: 1 once the card is so, 0 while that is asked for
   (done() is called when it is, or cannot be), -1 if the card has no such mode or there is no desktop on a card
   whose engine GLOS drives. Nothing may be drawn on the screen while the card is in such a mode, or while a
   change is asked for. */
static s32 app_x, app_y;
static const void *volatile app_who;            /* (whose mode change it is: display_app_waits) */
static volatile u8 app_changing;                /* (the VM thread is setting it: app_turn) */

int display_app_waits(const void *app) { return app && app == app_who && (d.app_ask || app_changing); }

int display_app_mode(u32 w, u32 h, s32 x, s32 y, void (*done)(void), const void *who)
{
    u32 f;
    int r;
    if (!d.on || d.held || !mga_display_on())
        return w ? -1 : 1;
    if (w == d.w && h == d.h)
        w = h = 0;
    f = irq_save();
    if (w && w == d.bad_w && h == d.bad_h) {
        r = -1;
    } else if (!d.app_ask && d.app_w == w && d.app_h == h) {
        r = 1;
    } else {
        d.want_w = (u16)w, d.want_h = (u16)h;
        app_x = x, app_y = y;
        d.app_done = done;
        if (who)                                /* (back to the desktop's mode: still the last app's change) */
            app_who = who;
        d.app_ask = 1;
        vm_kick();
        r = 0;
    }
    irq_restore(f);
    return r;
}

/* The mode the card is in for a window is of no use after all (the window's rows are not the mode's length):
   that size is not asked for again. */
void display_app_refuse(void)
{
    u32 f = irq_save();
    if (d.app_w)
        d.bad_w = d.app_w, d.bad_h = d.app_h;
    irq_restore(f);
}

/* 1 while the card is in such a mode, or on its way into or out of one: the screen's own pixels are not what is
   seen, and the engine's state is not the kernel's to draw with. */
int display_app_busy(void) { return d.on && (d.app_w || d.app_ask); }

/* (M4) An own mode on the card from a BIOS mode of its depth (base), the card's memory kept (an app's full-screen
   mode, or the desktop's own one back after it): its pitch in *pitch. 0, or -1. */
static int own_apply(int oi, u32 base, u32 *pitch)
{
    const struct own_mode *o = &d.own[oi];
    u32 px = own_pitch_px(o->w, d.bpp);
    struct rmregs r;
    memset(&r, 0, sizeof r);
    r.eax = 0x4F02;
    r.ebx = base | 0x4000u | 0x8000u;
    if (!vbe(&r))
        return -1;
    d.own_live = 1;
    if (own_set(&o->t, d.bpp, px, o->zoom, &d.own_pclk) != 0)
        return -1;
    *pitch = px * (d.bpp / 8u);
    return 0;
}

static void app_turn(void)                      /* (the VM thread) */
{
    u32 w = d.want_w, h = d.want_h, mode = d.mode, pitch = d.fb.pitch;
    int dead, oi = w ? -1 : d.own_i;            /* (an own mode: the app's, or the desktop's own one back) */
    struct rmregs r;
    u8 m[64];
    d.app_ask = 0;
    if (d.on && !d.held && (w != d.app_w || h != d.app_h)) {
        if (w) {
            oi = own_find(w, h);
            fit_w = (u16)w, fit_h = (u16)h;
            /* (a quarter mode: its sharp way first; a centred one, M9) */
            mode = oi >= 0 && (d.own[oi].zoom > 1 || d.own[oi].centred) ? 0 : find(m);
            fit_w = fit_h = 0;
            if (mode)
                oi = -1;
            pitch = mode ? (le16(m + 0x32) >= w * (d.fb.fmt.bpp / 8u) ? le16(m + 0x32) : le16(m + 0x10)) : 0;
            if (!mode && oi >= 0)
                mode = d.mode;                  /* (an own mode's base: the desktop's BIOS mode, its depth) */
        }
        if (!mode) {
            d.bad_w = (u16)w, d.bad_h = (u16)h;
            kprintf("GLOS-DISPLAY app error=no-mode want=%ux%ux%u\n", w, h, d.bpp);
        } else {
            app_changing = 1;                   /* (the app's streams held until it is done: display_app_waits) */
            mga_mode_begin();
            dead = radeon_settle(0) == RADEON_DEAD;
            memset(&r, 0, sizeof r);
            r.eax = 0x4F02;
            r.ebx = mode | 0x4000u | 0x8000u;   /* its linear framebuffer; the card's memory kept */
            if (dead || (oi >= 0 ? own_apply(oi, mode, &pitch) != 0 : !vbe_set(&r, w ? w : d.w, w ? h : d.h))) {
                if (dead)
                    kprintf("GLOS-DISPLAY app error=card-stuck mode=%x\n", mode);
                else
                    kprintf("GLOS-DISPLAY app error=mode-set mode=%x ax=%04x\n", mode, r.eax & 0xFFFF);
                d.bad_w = (u16)w, d.bad_h = (u16)h;
                if (w && !dead) {               /* (the desktop's again, whatever it left) */
                    memset(&r, 0, sizeof r);
                    r.eax = 0x4F02;
                    r.ebx = d.mode | 0x4000u | 0x8000u;
                    if (d.own_i < 0 || own_apply(d.own_i, d.mode, &pitch) != 0)
                        vbe(&r);
                }
                w = h = 0;
                pitch = d.fb.pitch;
            }
            d.app_w = (u16)w, d.app_h = (u16)h;
            mga_mode_end(pitch, w ? app_x : 0, w ? app_y : 0);
            app_changing = 0;
            if (w)
                kprintf("GLOS-DISPLAY app mode=%x %ux%ux%u pitch=%u%s\n", mode, w, h, d.bpp, pitch,
                        oi >= 0 ? (d.own[oi].zoom > 1 ? " own quarter" : " own") : "");
            else
                kprintf("GLOS-DISPLAY app off\n");
        }
    }
    if (d.app_done)
        d.app_done();
}

/* After the PCI scan (main.c): DOS-GL's dead-card word left from before this start (a warm restart's) cleared, not
   taken, the card having been reset; before the scan the Radeon can't be found, and radeon_lookup looks once. */
void display_pci_ready(void)
{
    volatile u32 *rr;
    u32 why;
    if ((rr = radeon_lookup()) != 0 && radeon_marker(rr, &why))
        kprintf("GLOS-DISPLAY radeon marker from before this start cleared (reason=%u)\n", why);
    sis_snapshot();                             /* (in text mode still: the desktop's first mode set is the VM thread's) */
    pm2_snapshot();
}

void display_init(const struct bootinfo *bi)
{
    if (!d.paint)
        d.paint = d.home = blank;
    mga_display_init(bi);
    gpu_init(!bi->gpu_watchdog_ms ? 500 : bi->gpu_watchdog_ms == 0xFFFFFFFFu ? 0 : bi->gpu_watchdog_ms);
    if (bi->display_w) {
        d.w = (u16)bi->display_w;
        d.h = (u16)bi->display_h;
        d.bpp = (u16)bi->display_bpp;
        d.ask = 1 + DISPLAY_ON;
    }
}

/* (Interrupts off.) A change taken for the VM thread to make. */
static void take(int what, u32 w, u32 h, u32 bpp)
{
    if (w && (w != d.w || h != d.h || bpp != d.bpp)) {
        d.w = (u16)w, d.h = (u16)h, d.bpp = (u16)bpp;
        d.mode = 0;                             /* (to be found) */
    }
    d.ask = (u8)(1 + what);
    vm_kick();
}

/* A change asked for: 0, or -1 (one is asked for already and not yet begun). One asked for while another is
   being made waits for that one's end: its numbers taken at once would be the mode's under the VM thread's
   hands (gate 29: a mode logged as "mode=0 640x480x32 pitch=1280 rgb=5.6.5"). */
int display_ask(int what, u32 w, u32 h, u32 bpp)
{
    u32 f = irq_save();
    int r = -1;
    if (d.turning && !d.ask) {
        d.next = (u8)(1 + what), d.next_w = (u16)w, d.next_h = (u16)h, d.next_bpp = (u16)bpp;
        r = 0;
    } else if (!d.ask) {
        take(what, w, h, bpp);
        r = 0;
    }
    irq_restore(f);
    return r;
}

/* (K5a) The graphics modules' turn under way (kmod's thread linking the PC's family: its own modes, its 2D): a
   listing or a desktop's mode set waits for it, two seconds at most from the first such ask, so that the first list
   has the family's modes (a module's family's card: none known before the turn; centre-bf6-virge-640, its boot
   desktop's 640x480 listed 20 ms after the s3 module's link, before its family was settled). The VM thread goes on
   with DOS meanwhile (the pack's own reads may need it: kfile waits for the system VM's drives) and is kicked when
   the turn ends (display_gfx_came). Never on a Matrox the kernel drives: its family is the kernel's. */
static u32 gfx_since;

static int gfx_deferring(void)
{
    if (kmod_gfx_over() || mga_own_max_khz())
        return 0;
    if (!gfx_since)
        gfx_since = timer_ticks() | 1;
    return timer_ticks() - gfx_since < 2048u;
}

int display_vm_pending(void)
{
    int held = (d.ask || d.list_ask) && gfx_deferring();
    return (!held && (d.ask || d.list_ask)) || d.power_ask || d.app_ask || d.edid_ask || d.text_ask || d.late_ask
        || (d.gfx_followup && !d.turning);
}

/* (display modes M7) GLOS.CFG read (the settings thread): with no desktop, the modes are listed all the same, once
   (by the VM thread, idle), so that DPMI programs' VBE has GLOS's own; a card without GLOS's mode setter has none. */
void display_cfg_settled(void)
{
    u32 own = own_max_khz(), f = irq_save();
    d.cfg_settled = 1;
    if (!d.listed && !d.on && !d.ask && own) {
        d.list_ask = 1;
        d.prelist = 1;
        vm_kick();
    }
    irq_restore(f);
}

/* (K5a) The graphics modules have had their turn (kmod.c's runner, own.c's family settled): a list made before it
   had no own modes of a module's family (a boot desktop's, an early `glos display`): listed again by the VM thread.
   None yet, GLOS.CFG read: the start's own list as display_cfg_settled would have made it, the setter known then. */
static int gfx_followup(void);

void display_gfx_came(void)
{
    u32 own, f;
    int refit = 0;
    if (!kmod_ops(KMOD_GFX))
        return;                                 /* (no module's family: the list as it was; the Matrox's is the kernel's.
                                                   A module may change it without own modes: its depths, 24-bit BIOS
                                                   modes, rgdesk_takes) */
    own = own_max_khz();
    f = irq_save();
    if (d.listed || (d.cfg_settled && !d.on && !d.ask && own)) {
        if (!d.listed)
            d.prelist = 1;
        d.list_ask = 1;
        vm_kick();
    }
    if (d.turning || d.ask) {                   /* (K5c: a mode set under way (its d.on 0 meanwhile: a fallback's,
                                                   virgeown's) or asked: the follow-up after it, display_vm_turn) */
        d.gfx_followup = 1;
        vm_kick();
    } else {
        refit = gfx_followup();
    }
    irq_restore(f);
    if (refit)
        kprintf("GLOS-DISPLAY refit %ux%ux%u (its family's module came)\n", d.fell_w, d.fell_h, d.fell_bpp);
}

/* (K5b, K5c) After the modules came, the desktop as it is: a mode set that fell back for want of the module's modes
   asked again (the mode asked for; its own attach with it): 1; or the module's engine for a desktop the CPU draws
   (late_ask). Interrupts off. */
static int gfx_followup(void)
{
    if (d.on && d.fell_back) {
        d.fell_back = 0;
        take(DISPLAY_ON, d.fell_w, d.fell_h, d.fell_bpp);
        return 1;
    }
    if (d.on && !d.fb.dev) {
        d.late_ask = 1;
        vm_kick();
    }
    return 0;
}

/* (K5b) The family's engine given to a desktop already on, drawn by the CPU since its mode set came before the
   module (gfx_deferring's two seconds past: a slow pack, a 486's): attached to the screen as it is, no mode set
   (rgdesk_up with the mode set's arguments). Not a drawn quarter (its surface is a copy, never an engine's), not a
   held desktop (a session's), not the Matrox's (the kernel's own, mga_dev). The VM thread, the screen held. */
static void late_engine(void)
{
    if (!d.on || d.held || d.fb.dev || (d.half && d.fb.pix == d.half))
        return;
    if (mga_display_up(d.fb.pix, d.phys, d.fb.pitch, d.fb.fmt.bpp, d.h)) {   /* (K5c: the Matrox's, its module's) */
        d.fb.dev = &mga_dev;
        kprintf("GLOS-DISPLAY 2d late: its module came after the mode set; the engine draws from now\n");
        return;
    }
    if (rgdesk_up(d.fb.pix, d.phys, d.fb.pitch, d.fb.fmt.bpp == 16 && d.fb.fmt.gsize == 5 ? 15 : d.fb.fmt.bpp, d.w,
                  d.h)) {
        d.fb.dev = &rgdesk_dev;
        kprintf("GLOS-DISPLAY 2d late: its module came after the mode set; the engine draws from now\n");
    }
}

/* The modes the card has, for DRAW's MODES (any thread that may wait): listed by the VM thread the first time,
   which is waited for (ten seconds at most: a session may have the VM). How many there are (out: the first max
   of them), or -1 if they aren't known yet. */
int display_modes(struct display_mode *out, u32 max)
{
    u32 f = irq_save(), until = timer_ticks() + 10 * 1024u, i;
    int n = -1;
    if (!d.listed) {
        d.list_ask = 1;
        vm_kick();
        while (!d.listed && thread_wait(waitq_named(&d.asked, "display"), until))
            ;
    }
    if (d.listed) {
        for (i = 0; i < d.nmodes && i < max; i++)
            out[i] = d.modes[i];
        n = (int)d.nmodes;
    }
    irq_restore(f);
    return n;
}

/* The screen's power: asked of the VM thread, and waited for (two seconds at most). state -1: only ask what the
   card can. The state now; *can the states the card has (a bit each), 0 if it has no such thing. */
int display_power(int state, u32 *can)
{
    u32 f = irq_save(), until = timer_ticks() + 2 * 1024u;
    if (!d.power_known || (state >= 0 && state != d.power && (d.power_can >> state & 1))) {
        d.power_ask = (u8)(2 + state);
        vm_kick();
        while (d.power_ask && thread_wait(waitq_named(&d.asked, "display"), until))
            ;
    }
    if (can)
        *can = d.power_can;
    irq_restore(f);
    return d.power;
}

int display_power_now(void) { return d.power; }

/* ... asked for without waiting (the desktop's thread, for the saver). */
void display_power_post(int state)
{
    u32 f = irq_save();
    d.power_ask = (u8)(2 + state);
    vm_kick();
    irq_restore(f);
}

static void turn(int what);

/* (M10, bench A 2026-12-02) A BIOS text mode's refresh, measured, against what the monitor takes: within its range
   limits, or a rate one of its listed modes has (bench A's LCD, 57-63 Hz, lists 720x400 at 70: mode 3's). The
   G400's BIOS's 132x43 runs at 80 Hz, which that LCD refuses ("OUT OF RANGE 31.6kHz 80Hz"). 1 if it takes it, or
   nothing is known (no EDID, no TSC). hz: the rate measured, hundredths. */
static int text_rate_ok(u32 *hz)
{
    u32 i;
    *hz = display_measure_hz();
    if (!*hz || !d.edid_src)
        return 1;
    if (d.mon.has_limits && *hz + 50u >= d.mon.vmin * 100u && *hz <= d.mon.vmax * 100u + 50u)
        return 1;
    for (i = 0; i < d.mon.nmodes; i++)
        if (d.mon.modes[i].mhz && *hz * 10u + 1000u >= d.mon.modes[i].mhz && *hz * 10u <= d.mon.modes[i].mhz + 1000u)
            return 1;
    return !d.mon.has_limits && !d.mon.nmodes;
}

/* (M10, the owner 2026-12-02: "Both, in M10") 640x480's timing (VGA's 25.175 MHz, 60 Hz) takes the monitor: no
   EDID, its range, or a 640x480 at 60 it lists. */
static int text_480_fits(void)
{
    u32 i;
    if (!d.edid_src || (!d.mon.has_limits && !d.mon.nmodes))
        return 1;
    if (d.mon.has_limits && d.mon.hmin <= 31 && d.mon.hmax >= 32 && d.mon.vmin <= 60 && d.mon.vmax >= 60)
        return 1;
    for (i = 0; i < d.mon.nmodes; i++)
        if (d.mon.modes[i].w == 640 && d.mon.modes[i].h == 480 && d.mon.modes[i].mhz >= 59000 && d.mon.modes[i].mhz <= 61000)
            return 1;
    return 0;
}

/* (M10) The monitor's native timing as a text mode's: characters of 8x16, the VGA CRTC's own reach (a total of 260
   characters, 1025 lines: 1280x960 and 1024x768, not 1080p), the console's (200 x 100) and the text buffer's (32 KB);
   a card whose clock GLOS sets (own_text_ok). 1 with t, cols and rows (any may be 0), or 0. */
static int text_native_timing(struct hal_timing *out, u32 *cols, u32 *rows)
{
    const struct edid_mode *e;
    u32 c, r;
    if (!own_text_ok() || !d.edid_src || d.mon.preferred < 0)
        return 0;
    e = &d.mon.modes[d.mon.preferred];
    if (!(e->flags & EDID_M_TIMED) || (e->t.flags & (HAL_T_INTERLACE | HAL_T_DBLSCAN)) || e->t.h_active % 8
        || (hal_timing_htotal(&e->t) + 4) / 8 > 260 || hal_timing_vtotal(&e->t) > 1025)
        return 0;
    c = e->t.h_active / 8, r = e->t.v_active / 16;
    if (c < 80 || c > 200 || r < 25 || r > 100 || c * r * 2 > 32768 || !own_clock_ok(e->t.pclk_khz, 8, 1))
        return 0;
    if (out)
        *out = e->t;
    if (cols)
        *cols = c;
    if (rows)
        *rows = r;
    return 1;
}

static void cr_wr(u8 i, u8 v) { outb(0x3D4, i), outb(0x3D5, v); }

/* The attribute controller's horizontal panning 0 (8-dot characters; mode 3's 9-dot ones have 8). */
static void text_8dot(void)
{
    u8 v;
    outb(0x3C4, 0x00), outb(0x3C5, 0x01);       /* (the sequencer held while the clock changes) */
    outb(0x3C4, 0x01), v = inb(0x3C5), outb(0x3C5, (u8)(v | 0x01));
    (void)inb(0x3DA);
    outb(0x3C0, 0x13 | 0x20), outb(0x3C0, 0x00);
}

static void text_bda(u32 cols, u32 rows, u32 cell)
{
    vm_wr16(0x44A, (u16)cols);
    vm_wr8(0x484, (u8)(rows - 1));
    vm_wr16(0x485, (u16)cell);
    vm_wr16(0x44C, (u16)((cols * rows * 2 + 0xFF) & ~0xFFu));
}

/* (M10) 80x30 or 80x60 on 640x480's timing (any VGA: mode 3, then the 25.175 MHz clock, 8-dot characters, mode
   12h's 480 lines; the 8x8 font for 60), the refresh measured (59-61 Hz, or the card didn't take the clock: 80x25).
   0, or -1. */
static int text_480(u32 rows)
{
    static const u8 vregs[][2] = { { 0x06, 0x0B }, { 0x07, 0x3E }, { 0x10, 0xEA },
                                   { 0x11, 0x8C }, { 0x12, 0xDF }, { 0x15, 0xE7 }, { 0x16, 0x04 } };
    /* (the sync as text_native's: 640x480's at 656 (character 82) and 752 (94), each the text pipeline's skew later,
       4 on Matrox, 3 elsewhere. Mode 12h's graphics place, 2 later, left the ViRGE's 80x30 a character and a half
       right on the VW195: 2 columns cut on the right, bench C 2026-12-03, the owner at the monitor) */
    u32 skew = own_family() && !strcmp(own_family(), "matrox") ? 4u : 3u;
    struct rmregs r;
    u32 i, hz;
    u8 v;
    memset(&r, 0, sizeof r);
    r.eax = 0x0003;
    vbe(&r);
    if (rows == 60) {
        memset(&r, 0, sizeof r);
        r.eax = 0x1112;                         /* (the 8x8 font) */
        vbe(&r);
    }
    text_8dot();
    outb(0x3C2, 0xE3);                          /* (25.175 MHz; both syncs negative: 480 lines) */
    outb(0x3C4, 0x00), outb(0x3C5, 0x03);
    outb(0x3D4, 0x11), v = inb(0x3D5), outb(0x3D5, (u8)(v & 0x7F));
    for (i = 0; i < ARRAY_SIZE(vregs); i++)
        cr_wr(vregs[i][0], vregs[i][1]);
    cr_wr(0x04, (u8)(82 + skew));
    cr_wr(0x05, (u8)(0x80 | ((94 + skew) & 0x1F)));     /* (the blank's end's bit 5, as mode 12h's) */
    cr_wr(0x09, rows == 60 ? 0x47 : 0x4F);
    cr_wr(0x0A, rows == 60 ? 0x06 : 0x0E), cr_wr(0x0B, rows == 60 ? 0x07 : 0x0F);
    text_bda(80, rows, rows == 60 ? 8 : 16);
    if (!(hz = display_measure_hz()))
        hz = display_measure_hz();              /* (once more: a first read straight after the set can see none) */
    if (hz && (hz < 5900 || hz > 6100)) {
        d.text_bad |= 16;
        kprintf("GLOS-DISPLAY text 80x%u refused=rate hz=%u.%02u: 80x25\n", rows, hz / 100, hz % 100);
        text_mode();
        return -1;
    }
    d.text_wide = 1;
    kprintf("GLOS-DISPLAY text 80x%u timing=640x480 hz=%u.%02u\n", rows, hz / 100, hz % 100);
    return 0;
}

/* (M10) The monitor's native size as text at its own timing (text_native_timing): mode 3, then 8-dot characters,
   the card's pixel clock (own_text_clock), the VGA CRTC as the timing's (characters of 8, 16 lines each), the
   refresh measured against the timing's (3%: else 80x25, not tried again). 0, or -1. */
static int text_native(void)
{
    struct hal_timing t;
    struct rmregs r;
    u32 cols, rows, HD, HS, HE, HT, hbe, vd, vs, ve, vt, vbs, vbend, got = 0, hz, want;
    u8 v, cr[0x19];
    if ((d.text_bad & 8) || !text_native_timing(&t, &cols, &rows)) {
        kprintf("GLOS-DISPLAY text native none: 80x25\n");
        text_mode();
        return -1;
    }
    /* (bench A, 2026-12-02, the owner at the monitor: the G400's text at 65 MHz shows its characters 4 later than
       the sync places them (a text pipeline's delay: VGA's own mode 3 has its sync 3 characters past a graphics
       mode's place), so the sync goes that much later: 4 on Matrox, measured; 3 elsewhere, VGA's) */
    u32 skew = own_family() && !strcmp(own_family(), "matrox") ? 4u : 3u;
    HD = t.h_active / 8, HS = (t.h_active + t.h_front + 4) / 8 + skew;
    HE = (t.h_active + t.h_front + t.h_sync + 4) / 8 + skew;
    HT = (hal_timing_htotal(&t) + 4) / 8;
    /* (the blank's end at the line's start, 0: bench A's G400 never matched a blank end of 167 in text mode and
       blanked the next line's first 39 characters (its compare isn't VGA's 6 bits there); 0 ends it at the wrap,
       or at once where only 6 or 7 bits are compared, the rest of the line the border's black either way) */
    hbe = 0;
    vd = t.v_active - 1, vs = t.v_active + t.v_front, ve = vs + t.v_sync, vt = hal_timing_vtotal(&t) - 2;
    vbs = t.v_active, vbend = vt + 1 - vbs > 255 ? vbs + 255 : vt + 1;
    if (HE <= HS || HE - HS > 31 || HE >= HT || t.v_sync > 15) {
        kprintf("GLOS-DISPLAY text native refused=timing: 80x25\n");
        text_mode();
        return -1;
    }
    memset(cr, 0, sizeof cr);
    cr[0x00] = (u8)(HT - 5), cr[0x01] = (u8)(HD - 1), cr[0x02] = (u8)HD;
    cr[0x03] = (u8)(0x80 | (hbe & 0x1F)), cr[0x04] = (u8)HS;
    cr[0x05] = (u8)(((hbe & 0x20) << 2) | (HE & 0x1F));
    cr[0x06] = (u8)vt;
    cr[0x07] = (u8)(((vt & 0x100) >> 8) | ((vd & 0x100) >> 7) | ((vs & 0x100) >> 6) | ((vbs & 0x100) >> 5) | 0x10
                    | ((vt & 0x200) >> 4) | ((vd & 0x200) >> 3) | ((vs & 0x200) >> 2));
    cr[0x08] = 0;
    cr[0x09] = (u8)(0x40 | ((vbs & 0x200) >> 4) | 0x0F);
    cr[0x10] = (u8)vs, cr[0x11] = (u8)(0x80 | (ve & 0x0F)), cr[0x12] = (u8)vd;
    cr[0x13] = (u8)(cols / 2), cr[0x15] = (u8)vbs, cr[0x16] = (u8)vbend, cr[0x18] = 0xFF;
    /* (Matrox's PLL reference is measured from a BIOS graphics mode on set C (pll_ref_measure): a text-only start
       has had none, and mode 3 isn't one. The BIOS's base mode once, then; 86Box's G400 is 14.318 MHz, bench A's
       27: a guess half out gave 31.8 Hz for 60) */
    if (!d.pll_ref && own_family() && !strcmp(own_family(), "matrox")) {
        u32 base = d.dos_base[0] ? d.dos_base[0] : d.dos_base[1];
        if (base) {
            memset(&r, 0, sizeof r);
            r.eax = 0x4F02;
            r.ebx = base | 0x4000u;
            if (vbe(&r))
                display_pll_ref();
        }
    }
    memset(&r, 0, sizeof r);
    r.eax = 0x0003;
    vbe(&r);
    text_8dot();
    if (own_text_clock(t.pclk_khz, (u8)(0x2F | ((t.flags & HAL_T_HPOS) ? 0 : 0x40) | ((t.flags & HAL_T_VPOS) ? 0 : 0x80)),
                       &got) != 0) {
        outb(0x3C4, 0x00), outb(0x3C5, 0x03);
        d.text_bad |= 8;
        kprintf("GLOS-DISPLAY text native refused=clock pclk=%u: 80x25\n", t.pclk_khz);
        text_mode();
        return -1;
    }
    outb(0x3C4, 0x00), outb(0x3C5, 0x03);
    outb(0x3D4, 0x11), v = inb(0x3D5), outb(0x3D5, (u8)(v & 0x7F));
    for (v = 0; v < 0x19; v++)
        if (v != 0x0A && v != 0x0B && v != 0x0C && v != 0x0D && v != 0x0E && v != 0x0F && v != 0x11 && v != 0x14
            && v != 0x17)
            cr_wr(v, cr[v]);
    cr_wr(0x11, cr[0x11]);
    text_bda(cols, rows, 16);
    want = hal_timing_mhz(&t);
    if (!(hz = display_measure_hz()))
        hz = display_measure_hz();              /* (once more: a first read straight after the set can see none) */
    if (hz && want && (hz * 1000u < want * 97u || hz * 1000u > want * 103u)) {
        d.text_bad |= 8;
        kprintf("GLOS-DISPLAY text %ux%u native refused=rate want=%u.%03u hz=%u.%02u: 80x25\n", cols, rows,
                want / 1000, want % 1000, hz / 100, hz % 100);
        text_mode();
        return -1;
    }
    d.text_wide = 1;
    kprintf("GLOS-DISPLAY text %ux%u native timing=%ux%u pclk=%u got=%u hz=%u.%02u\n", cols, rows, t.h_active,
            t.v_active, t.pclk_khz, got, hz / 100, hz % 100);
    return 0;
}

/* (M10) The text screen at cols x rows (the VM thread, idle): 80x25 by mode 3; 80x50 by mode 3 and the 8x8 font
   (INT 10h 1112h); 132 columns by the BIOS's VESA text mode of the size (4F01h: a text mode, its size in characters).
   0, or -1 (the BIOS hasn't it: 80x25). */
static int text_set(u32 cols, u32 rows)
{
    struct rmregs r;
    u16 list[128];
    u8 m[64];
    u32 n, i;
    memset(&r, 0, sizeof r);
    if (cols == DISPLAY_TEXT_NATIVE || (cols == 80 && (rows == 30 || rows == 60))) {
        if (!d.edid_asked) {                    /* (the monitor read first: what fits it) */
            u32 seg = big_get();
            if (seg) {
                edid_read(seg);
                big_put(seg);
            }
        }
        if (!d.listed)                          /* (the modes: native's base for a Matrox's reference) */
            list_modes();
        if (cols == DISPLAY_TEXT_NATIVE)
            return text_native();
        if (!text_480_fits() || (d.text_bad & 16)) {
            kprintf("GLOS-DISPLAY text 80x%u none: the monitor takes no 640x480 at 60: 80x25\n", rows);
            text_mode();
            return -1;
        }
        return text_480(rows);
    }
    if (cols == 80) {
        r.eax = 0x0003;
        vbe(&r);
        if (rows == 50) {
            memset(&r, 0, sizeof r);
            r.eax = 0x1112;                     /* (the 8x8 font: 50 rows) */
            vbe(&r);
        }
        d.text_wide = rows != 25;
        kprintf("GLOS-DISPLAY text %ux%u rows=%u\n", cols, rows, vm_rd8(0x484) + 1u);
        return vm_rd8(0x484) + 1u == rows ? 0 : -1;
    }
    char have[64];
    u32 hn = 0;
    have[0] = 0;
    /* (the monitor read first, as the modes' list does: a text-only start sets this before any mode was listed) */
    if (!d.edid_asked) {
        u32 seg = big_get();
        if (seg) {
            edid_read(seg);
            big_put(seg);
        }
    }
    n = bios_modes(list, ARRAY_SIZE(list));
    for (i = 0; i < n; i++) {
        if (!describe(list[i], m) || (le16(m) & 0x11) != 0x01)
            continue;                           /* (a text mode the BIOS supports) */
        if (hn + 10 < sizeof have)
            hn += (u32)ksnprintf(have + hn, sizeof have - hn, " %ux%u", le16(m + 0x12), le16(m + 0x14));
        if (le16(m + 0x12) == cols && le16(m + 0x14) == rows
            && !(d.text_bad & (rows == 25 ? 1 : rows == 43 ? 2 : rows == 50 ? 4 : 0))) {
            /* (a mode the monitor refused once isn't tried again: the console widens after every DOS program) */
            memset(&r, 0, sizeof r);
            r.eax = 0x4F02;
            r.ebx = list[i];
            if (vbe(&r)) {
                u32 hz;
                if (!text_rate_ok(&hz)) {
                    /* (the monitor can't show it: 80x25, and the mode left out of the choices from now on) */
                    d.text_bad |= rows == 25 ? 1 : rows == 43 ? 2 : rows == 50 ? 4 : 0;
                    kprintf("GLOS-DISPLAY text %ux%u mode=%x refused=rate hz=%u.%02u monitor=%u-%u\n", cols, rows,
                            list[i], hz / 100, hz % 100, d.mon.vmin, d.mon.vmax);
                    break;
                }
                d.text_wide = 1;
                kprintf("GLOS-DISPLAY text %ux%u mode=%x bda=%ux%u hz=%u.%02u\n", cols, rows, list[i],
                        vm_rd8(0x44A) | (u32)vm_rd8(0x44B) << 8, vm_rd8(0x484) + 1u, hz / 100, hz % 100);
                return 0;
            }
        }
    }
    memset(&r, 0, sizeof r);
    r.eax = 0x0003;
    vbe(&r);
    d.text_wide = 0;
    kprintf("GLOS-DISPLAY text %ux%u none: 80x25 (the BIOS's text modes:%s)\n", cols, rows, hn ? have : " none");
    return -1;
}

/* (M10) The text screen at cols x rows, made by the VM thread (any thread that may wait: the console's): 0, or -1
   (not made: 80x25 then, or the VM busy ten seconds). */
int display_text(u32 cols, u32 rows)
{
    u32 f, until = timer_ticks() + 10 * 1024u;
    int r;
    if (d.on)                                   /* (the desktop's screen: not the console's to change) */
        return -1;
    f = irq_save();
    d.text_ask = cols << 16 | rows;
    vm_kick();
    while (d.text_ask && thread_wait(waitq_named(&d.asked, "display"), until))
        ;
    r = d.text_ask ? -1 : d.text_result;
    d.text_ask = 0;
    irq_restore(f);
    return r;
}

int display_text_wide(void) { return d.text_wide; }

/* (M10) A program starts with the PC's own text screen (no desktop): 80x25 again, unless its profile keeps the
   wide mode ([program NAME] text_mode = keep). The VM thread. */
void display_text_session(int keep)
{
    if (!d.on && d.text_wide && !keep) {
        text_mode();
        d.text_wide = 0;
    }
}

void display_vm_turn(void)
{
    int what;
    /* (M7: the start's own listing, with no desktop, after the jobs that wait: its EDID read and its descriptions
       take seconds, which a first command shouldn't wait for) */
    int defer = (d.list_ask && d.prelist && agent_vm_wake_pending()) || ((d.list_ask || d.ask) && gfx_deferring());
    if (d.text_ask) {                           /* (M10: the console's text screen) */
        u32 f;
        /* (not over the desktop: going from one of its modes to another passes through text mode 3, where the
           console saw its own screen and asked for its size; the new mode came first. Bench C, 2026-12-03: the
           ViRGE's 1280x800 set, then 80x60 over it, on `glos display on` with [shell] text_mode = 80x60) */
        if (d.on) {
            kprintf("GLOS-DISPLAY text %ux%u refused=desktop\n", d.text_ask >> 16, d.text_ask & 0xFFFF);
            d.text_result = -1;
        } else
            d.text_result = text_set(d.text_ask >> 16, d.text_ask & 0xFFFF);
        f = irq_save();
        d.text_ask = 0;
        thread_wake(&d.asked);
        irq_restore(f);
    }
    if (d.gfx_followup && !d.turning && !d.ask) {      /* (K5c: the modules came as a mode set ended) */
        u32 f = irq_save();
        int refit;
        d.gfx_followup = 0;
        refit = gfx_followup();
        irq_restore(f);
        if (refit)
            kprintf("GLOS-DISPLAY refit %ux%ux%u (its family's module came)\n", d.fell_w, d.fell_h, d.fell_bpp);
    }
    if (d.late_ask) {                           /* (K5b) */
        d.late_ask = 0;
        if (!d.ask) {                           /* (a mode set asked: its own attach) */
            screen_enter();
            late_engine();
            screen_leave();
        }
    }
    if ((d.list_ask && !defer) || d.power_ask || d.edid_ask) {
        u32 f;
        if (d.list_ask && !defer && !d.edid_asked) {    /* (no mode set before it: the monitor first, M7) */
            u32 seg = big_get();
            if (seg) {
                edid_read(seg);
                big_put(seg);
            }
        }
        if (d.list_ask && !defer) {
            list_modes();
            d.prelist = 0;
        }
        if (d.power_ask)
            power_set((int)d.power_ask - 2);
        if (d.edid_ask)
            edid_turn();
        f = irq_save();
        if (d.edid_ask && d.edid_changed && !d.ask)
            take(DISPLAY_ON, 0, 0, 0);          /* (the desktop's mode again, its new timing: below) */
        d.power_ask = d.edid_ask = 0;
        if (!defer)
            d.list_ask = 0;
        thread_wake(&d.asked);
        irq_restore(f);
    }
    what = d.ask - 1;
    if (d.app_ask && !d.ask) {
        screen_enter();                         /* (2.28: never inside an app's present, kernel/wm/present.c) */
        app_turn();
        screen_leave();
    }
    if (!d.ask || gfx_deferring())              /* (K5a: a mode set after the graphics modules' turn) */
        return;
    d.turning = 1;                              /* (set before the asking is taken: never neither) */
    d.ask = 0;
    screen_enter();
    turn(what);
    screen_leave();
    {
        u32 f = irq_save();
        int refit = 0;
        d.turning = 0;
        if (d.next) {                           /* (what was asked for meanwhile: the next turn's) */
            take(d.next - 1, d.next_w, d.next_h, d.next_bpp);
            d.next = 0;
        } else if (d.gfx_followup && !d.ask) {  /* (K5c: the modules came during this mode set) */
            d.gfx_followup = 0;
            refit = gfx_followup();
        }
        irq_restore(f);
        if (refit)
            kprintf("GLOS-DISPLAY refit %ux%ux%u (its family's module came)\n", d.fell_w, d.fell_h, d.fell_bpp);
    }
}

static void turn(int what)
{
    /* (A mode of a window's own goes with the desktop's.) */
    d.app_ask = 0;
    d.app_w = d.app_h = d.want_w = d.want_h = 0;
    leaving();
    if (what == DISPLAY_OFF) {
        mixer_desktop(0);
        mga_display_down();
        rgdesk_down();                      /* (K5: a family's 2D let go too) */
        radeon_gpu_down();                  /* (W2: its apps' blocks out of the card's memory) */
        if (d.on) {
            d.on = 0;
            text_mode();
            kprintf("GLOS-DISPLAY off\n");
        }
        d.on = d.held = 0;
        mm_vga_hide(0);
        vkbc_desk(0);
        return;
    }
    if (!d.w) {                                 /* (no size given, [display] mode none: the desktop's own default,
                                                   800x600x16, the owner's choice of 2026-11-29: room for the
                                                   Terminal's 80x25 in a card's ROM font, N6c) */
        d.w = 800, d.h = 600, d.bpp = 16, d.mode = 0;
        kprintf("GLOS-DISPLAY default 800x600x16\n");
    }
    if (d.on && d.mode && what == DISPLAY_CARD) {       /* (the mode stays) */
        gfx_testcard(&d.fb);
        d.paint = gfx_testcard;
        return;
    }
    {
        int was = d.on;
        d.on = 0;
        if (mode_set() != 0) {
            if (d.mode || (d.w == 640 && d.h == 480))
                return;
            /* (a size the card hasn't, 800x600 on a card of 512 KB, say: 640x480 at the depth asked, as the
               default promised; then at 8 bits) */
            kprintf("GLOS-DISPLAY fallback 640x480 (no %ux%ux%u)\n", d.w, d.h, d.bpp);
            if (!kmod_gfx_over()) {             /* (K5c: perhaps a module's family's mode, its module not come:
                                                   asked again when it has, display_gfx_came) */
                d.fell_back = 1;
                d.fell_w = d.w, d.fell_h = d.h, d.fell_bpp = (u16)d.bpp;
            }
            d.w = 640, d.h = 480;
            if (mode_set() != 0) {
                if (d.mode || d.bpp == 8)
                    return;
                d.bpp = 8;
                if (mode_set() != 0)
                    return;
            }
        }
        d.paint = what == DISPLAY_CARD ? gfx_testcard : d.home;
        d.paint(&d.fb);
        display_present(0);                     /* (M6: a quarter drawn doubled: the whole of it) */
        if (!was && what == DISPLAY_ON)
            kcfg_desktop_started();             /* ([desktop] start: the shell, M9) */
    }
}

int display_desktop_bpp(void) { return d.on ? d.bpp : 0; }

int display_held(void) { return d.held; }

int display_dac_bits(void) { return d.dac == 8 ? 8 : 6; }

static void session(int begin);

void display_session(int begin)
{
    screen_enter();                             /* (2.28: the screen changes hands: never inside an app's present) */
    session(begin);
    screen_leave();
}

static void session(int begin)
{
    if (!begin) {                               /* (M7: a program that ended in a mode of GLOS's, no desktop to come
                                                   back: text mode, the zoom off) */
        if (!d.on && (d.dos_cur || own_zoomed()))
            text_mode();
        d.dos_cur = 0;
    }
    if (!d.on)
        return;
    if (begin && !d.held) {
        /* (A mode of a window's own goes with the screen: the desktop's own mode is set when the session ends.) */
        d.app_ask = 0;
        d.app_w = d.app_h = d.want_w = d.want_h = 0;
        mixer_desktop(0);                       /* (the session's: the Sound Blaster too) */
        leaving();
        mga_display_down();
        rgdesk_down();                      /* (K5: a family's 2D let go too) */
        radeon_gpu_down();                  /* (W2: its apps' blocks out of the card's memory) */
        d.held = 1;
        mm_vga_hide(0);
        vkbc_desk(0);
        text_mode();
    } else if (!begin && d.held) {
        d.held = 0;
        d.on = 0;
        if (mode_set() == 0)
            d.paint(&d.fb);
    }
}

/* A console job's program runs in its window (M9; vm/session.c): the VGA's memory not there, its ports
   trapped, so that a touch of either makes it full-screen (display_vga_fault, display_vga_port). With no
   desktop (a login's program) the ports alone: the memory is the PC's text screen, which GLOS reads and writes
   itself (glos shot, the idle screen's notice), so a program that only writes there is not seen to. */
void display_console_trap(int on)
{
    u32 p;
    if (d.trap == (on != 0))
        return;
    d.trap = (u8)(on != 0);
    if (!on)
        vm_int10_hook(0);                       /* (the INT 10h vector as it was: v86.c) */
    if (d.on && !d.held)
        mm_vga_hide(hidden());
    for (p = 0x3B0; p < 0x3E0; p++)
        cpu_io_trap(p, on);
}

/* A page fault at linear address a: 1 if it was the VGA's memory a console job touched, now in reach. */
int display_vga_fault(u32 a)
{
    if (a < 0xA0000 || a >= 0xC0000 || !d.trap)
        return 0;
    if (session_console()) {
        kprintf("GLOS-SESSION wants-screen vga=%05x\n", a);
        session_console_full();                 /* (the session's now: text mode, the memory the VGA's again) */
    }
    else
        display_console_trap(0);
    return 1;
}

/* A trapped VGA port touched (vdev.c): 1 if it was a console job's, which is full-screen now; the access is then
   made for real. */
int display_vga_port(u32 port)
{
    if (!d.trap || port < 0x3B0 || port >= 0x3E0)
        return 0;
    if (session_console()) {
        kprintf("GLOS-SESSION wants-screen port=%03x at=%04x:%08x %s\n", port, vdev_from ? vdev_from->cs & 0xFFFF : 0,
                vdev_from ? vdev_from->eip : 0, vdev_from && (vdev_from->eflags & FL_VM) ? "v86" : "pm");
        session_console_full();
    } else {
        display_console_trap(0);
    }
    return 1;
}

void display_leave(void)
{
    int was = d.on && !d.held;
    screen_wait();                              /* (2.28: an app's present ends first; GLOS goes) */
    mixer_desktop(0);
    leaving();
    radeon_gpu_gone();                          /* (W2: GLOS leaving: no desktop on it to come back to) */
    mga_display_down();
    rgdesk_down();                          /* (K5: a family's 2D let go too) */
    radeon_gpu_down();                      /* (W2: its apps' blocks out of the card's memory) */
    d.on = 0;
    if (was)
        text_mode();
    mm_vga_hide(0);
    vkbc_desk(0);
}

/* A program's INT 10h (its registers at eax to edx) while the desktop has
   the screen, or a console job's wherever it runs: 1 if it is answered here, and must not reach the BIOS. app:
   the caller is a GLOS app; otherwise it is a program still starting, which
   a mode set shows to be a session: the screen is its from there. */
int display_quiet(u32 *eax, u32 *ebx, u32 *ecx, u32 *edx, int app)
{
    u32 ax = *eax & 0xFFFF, ah = ax >> 8;
    if (current && current->user == TU_NDOS)
        return 0;                               /* (N6g.5: a machine's DPMI program, through the DPMI host's shared
                                                   paths: its own INT 10h is its machine's, which takes the screen by
                                                   ndscreen.c; a mode set here took the desktop down as a session's,
                                                   and its R_TAKE then found the screen held: dosvbe-desk) */
    if (card_dead && (!ah || ax == 0x4F02)) {   /* a dead Radeon: refused, the mode as it is (VBE: failed) */
        static u32 said;
        if (!said++ || !(said & 63))
            kprintf("GLOS-WARN radeon-dead-refused int10=%04x n=%u: the card is stuck; start the PC again\n", ax, said);
        if (ah)
            SET16(*eax, 0x014F);
        return 1;
    }
    if (d.on ? d.held : app || !session_console())
        return 0;                               /* (with no desktop, a console job's alone: a login's program, whose
                                                   console is its terminal and not the PC's screen. MS-DOS 7.1's
                                                   console driver writes with the teletype, and at a login on
                                                   bench-g400, which has no desktop, nothing a program wrote
                                                   reached the terminal: 2026-11-13) */
    if (!app && session_console()) {            /* a console job's program (M9): what a line-by-line one needs */
        switch (ah) {
        case 0x0E:                              /* the teletype: into its window */
            agent_vm_console_char((u8)ax);
            return 1;
        case 0x06:
        case 0x07:                              /* the whole screen scrolled away: CLS */
            if (!(ax & 0xFF) && !(*ecx & 0xFFFF) && (*edx & 0xFF) >= 79 && ((*edx >> 8) & 0xFF) >= 24) {
                agent_vm_console_char('\f');
                return 1;
            }
            break;
        case 0x02: case 0x01: case 0x03: case 0x05: case 0x08: case 0x0F: case 0x11: case 0x12: case 0x1A: case 0x1B:
            goto quiet;                         /* (the cursor, the mode, what the card is: answered as below) */
        }
        kprintf("GLOS-SESSION wants-screen int10=%04x\n", ax);
        session_console_full();                 /* anything else draws: the screen is the program's from here */
        return 0;
    }
quiet:
    if (!ah || ax == 0x4F02) {                  /* a mode set */
        if (!app) {
            display_session(1);
            return 0;
        }
        if (ah)
            SET16(*eax, 0x014F);                /* VBE: it failed */
        return 1;
    }
    switch (ah) {
    case 0x0F:                                  /* the mode: 3, 80 columns, page 0 */
        SET16(*eax, 0x5003);
        SETHI(*ebx, 0);
        return 1;
    case 0x03:                                  /* the cursor: at the top, its usual shape */
        SET16(*ecx, 0x0607);
        SET16(*edx, 0);
        return 1;
    case 0x08:                                  /* the character there: a space */
        SET16(*eax, 0x0720);
        return 1;
    case 0x11: case 0x12: case 0x1A: case 0x1B: /* what the card is and has: the BIOS's to say; nothing is drawn */
        return (ah == 0x11 && (ax & 0xFF) != 0x30) ? 1 : 0;     /* (but no font is loaded) */
    case 0x4F:                                  /* VBE: its descriptions too; the rest fails */
        if (ax == 0x4F00 || ax == 0x4F01 || ax == 0x4F03)
            return 0;
        SET16(*eax, 0x014F);
        return 1;
    default:                                    /* the cursor, scrolling, characters, pixels, the palette */
        return 1;
    }
}

/* ---- (display modes M7) GLOS's own modes in a DPMI program's VBE

   A DPMI program (DOS/4GW's games, DJGPP's, DOS-GL) is shown GLOS's own modes beside the BIOS's: 4F00h's list
   has their numbers too (a list of GLOS's in the stub's memory: the program's buffer may be lent to 4F01h after),
   4F01h describes one (the base's description at GLOS's size, a linear framebuffer only: no window to bank
   through), 4F02h sets the base then GLOS's timing (zoomed for a quarter mode), and 4F03h, 4F06h and 4F07h answer
   for it while it is on. Real-mode programs keep the BIOS's list alone: a framebuffer above 1 MB is not theirs. */

static u8 vbe_inside;                           /* display_vbe's own calls to the BIOS: not its again */

static struct dos_mode *dos_find(u32 num)
{
    u32 i;
    num &= 0x3FFF;                              /* (the linear framebuffer's and the memory's bits off) */
    for (i = 0; i < d.ndos; i++)
        if (d.dosm[i].num == num)
            return &d.dosm[i];
    return 0;
}

/* The BIOS's INT 10h with k, on r's stack (a V86 caller's; a client's real-mode stack where r has none): 1 if it
   answered 004Fh. */
static int vbe_bios(struct trapframe *from, const struct rmregs *r, struct rmregs *k)
{
    int ok;
    k->ss = r->ss, k->sp = r->sp, k->flags = r->flags;
    vbe_inside = 1;
    ok = rm_call(from, k, RM_INT, 0x10, 0, 0) == 0;
    vbe_inside = 0;
    return ok && (k->eax & 0xFFFF) == 0x004F;
}

static void wr16(u32 lin, u32 v) { vm_wr8(lin, (u8)v), vm_wr8(lin + 1, (u8)(v >> 8)); }

static void vbe_back(struct rmregs *r, const struct rmregs *k)  /* (what the BIOS left, the caller's stack kept) */
{
    r->eax = k->eax, r->ebx = k->ebx, r->ecx = k->ecx, r->edx = k->edx, r->esi = k->esi, r->edi = k->edi;
    r->ds = k->ds, r->es = k->es, r->flags = k->flags;
}

static int dos_info(struct trapframe *from, struct rmregs *r)  /* 4F00h */
{
    struct rmregs k = *r;
    u32 blk = vm_lin(r->es, r->edi), out = vm_lin(vm.loader_cs, __builtin_offsetof(struct stub_data, vbe_list));
    u32 p, n = 0, i, j;
    int ok = vbe_bios(from, r, &k);
    vbe_back(r, &k);
    if (!ok)
        return 1;
    p = vm_lin(vm_rd16(blk + 0x10), vm_rd16(blk + 0x0E));
    for (; n < 127 && p < 0x10FFFE && vm_rd16(p) != 0xFFFF; p += 2, n++)
        wr16(out + n * 2, vm_rd16(p));
    for (i = 0; i < d.ndos && n < 127; i++) {
        for (j = 0; j < n && vm_rd16(out + j * 2) != d.dosm[i].num; j++)
            ;
        if (j == n)
            wr16(out + n++ * 2, d.dosm[i].num);
    }
    wr16(out + n * 2, 0xFFFF);
    wr16(blk + 0x0E, __builtin_offsetof(struct stub_data, vbe_list));
    wr16(blk + 0x10, vm.loader_cs);
    return 1;
}

static void p16(u8 *b, u32 at, u32 v) { b[at] = (u8)v, b[at + 1] = (u8)(v >> 8); }

/* A 4F01h block (the base's, as the BIOS answered it) made m's: GLOS's size, row, pages and clock; a linear
   framebuffer only. (N6g.5: on a kernel buffer, for a machine's program as for the system VM's) */
static void dos_info_patch(const struct dos_mode *m, u8 *b)
{
    u32 pages;
    own_lfb_fix(b, d.vbe_mem);                  /* (M8: a VBE 1.2 ViRGE's base, the chip's window as its LFB) */
    pages = d.vbe_mem / (m->pitch * m->h);
    pages = pages ? pages - 1 : 0;
    if (pages > 255)
        pages = 255;
    p16(b, 0x00, (u32)((b[0] | b[1] << 8) | 0x00C0u) & ~0x0300u);  /* (a linear framebuffer, no window; not doubled,
                                                               not interlaced) */
    b[0x02] = 0, b[0x03] = 0;                   /* (no windows: their attributes, granularity, size, */
    p16(b, 0x04, 0), p16(b, 0x06, 0);           /* segments, function) */
    p16(b, 0x08, 0), p16(b, 0x0A, 0), p16(b, 0x0C, 0), p16(b, 0x0E, 0);
    p16(b, 0x10, m->pitch);
    p16(b, 0x12, m->w), p16(b, 0x14, m->h);
    b[0x1D] = (u8)pages;
    p16(b, 0x32, m->pitch);                     /* (VBE 3.0's: the linear framebuffer's row, pages, clock) */
    b[0x34] = (u8)pages, b[0x35] = (u8)pages;
    p16(b, 0x3E, d.own[m->own].t.pclk_khz * 1000u), p16(b, 0x40, (d.own[m->own].t.pclk_khz * 1000u) >> 16);
}

static int dos_mode_info(struct trapframe *from, struct rmregs *r)     /* 4F01h */
{
    struct dos_mode *m = dos_find(r->ecx);
    struct rmregs k = *r;
    u32 blk = vm_lin(r->es, r->edi), pages;
    if (!m)
        return 0;
    k.ecx = m->base;
    if (!vbe_bios(from, r, &k)) {
        vbe_back(r, &k);
        SET16(r->eax, 0x014F);
        return 1;
    }
    vbe_back(r, &k);
    {
        u8 b[256];
        u32 i;
        for (i = 0; i < 256; i++)
            b[i] = vm_rd8(blk + i);
        dos_info_patch(m, b);
        for (i = 0; i < 256; i++)
            vm_wr8(blk + i, b[i]);
    }
    (void)pages;
    SET16(r->eax, 0x004F);
    return 1;
}

static int dos_set(struct trapframe *from, struct rmregs *r)   /* 4F02h, one of GLOS's */
{
    struct dos_mode *m = dos_find(r->ebx);
    const struct own_mode *o = &d.own[m->own];
    struct rmregs k = *r;
    u32 pclk = 0;
    /* (the base, its memory cleared unless the program said) */
    k.ebx = own_bios_bx(m->base | 0x4000u | (r->ebx & 0x8000u));
    d.dos_cur = 0;
    own_bios_mode_before(0x4F02);
    if (!vbe_bios(from, r, &k)) {
        vbe_back(r, &k);
        return 1;
    }
    vbe_back(r, &k);
    own_bios_mode_done(0x4F02, m->base);        /* (the ViRGE's window, M8) */
    if (own_set(&o->t, m->bpp, m->pitch / (m->bpp / 8u), o->zoom, &pclk) != 0) {
        kprintf("GLOS-DISPLAY dos error=mode-set num=%x %ux%ux%u\n", m->num, m->w, m->h, m->bpp);
        SET16(r->eax, 0x014F);                  /* (the base's on the screen: the program is told it failed) */
        return 1;
    }
    d.dos_cur = (u32)(m - d.dosm) + 1;
    d.dos_x = d.dos_y = 0;
    kprintf("GLOS-DISPLAY dos mode=%x %ux%ux%u pitch=%u zoom=%u pclk=%u\n", m->num, m->w, m->h, m->bpp, m->pitch,
            o->zoom, pclk);
    SET16(r->eax, 0x004F);
    return 1;
}

static void retrace_wait(void)                  /* (4F07h's 80h: the next vertical retrace; bounded, interrupts may
                                                   be off) */
{
    u32 n;
    for (n = 0; n < 400000u && (inb(0x3DA) & 8); n++)
        ;
    for (n = 0; n < 400000u && !(inb(0x3DA) & 8); n++)
        ;
}

/* (N6g.5) GLOS's modes for a machine's DPMI program (ndm.c's vesa_video, the BIOS's calls its own, through the
   screen machine): GLOS's numbers; whether a number is one, and its base's 4F02h BX; a 4F01h block made its; its
   timing set after its base; the register calls while one is on; and GLOS's off at another mode set (the zoom a
   BIOS leaves taken off). As display_vbe's for the system VM's, on the machine's own buffers. */
u32 display_dos_modes(u16 *nums, u32 max)
{
    u32 i, n = 0;
    for (i = 0; i < d.ndos && n < max; i++)
        nums[n++] = d.dosm[i].num;
    return n;
}

int display_dos_mode(u32 num, u32 *base_bx, u32 bx)
{
    struct dos_mode *m = dos_find(num);
    if (!m)
        return 0;
    if (base_bx)
        *base_bx = own_bios_bx(m->base | 0x4000u | (bx & 0x8000u));
    return (int)m->base;
}

void display_dos_info(u32 num, u8 *blk)
{
    struct dos_mode *m = dos_find(num);
    if (m)
        dos_info_patch(m, blk);
}

int display_dos_own(u32 num)
{
    struct dos_mode *m = dos_find(num);
    u32 pclk = 0;
    if (!m)
        return -1;
    own_bios_mode_done(0x4F02, m->base);        /* (the ViRGE's window, M8) */
    if (own_set(&d.own[m->own].t, m->bpp, m->pitch / (m->bpp / 8u), d.own[m->own].zoom, &pclk) != 0) {
        kprintf("GLOS-DISPLAY dos error=mode-set num=%x %ux%ux%u machine=1\n", m->num, m->w, m->h, m->bpp);
        return -1;
    }
    d.dos_cur = (u32)(m - d.dosm) + 1;
    d.dos_x = d.dos_y = 0;
    shot_int10_begin();                         /* (glos shot: GLOS's number, its picture described as GLOS's) */
    shot_int10(0x4F02, m->num | 0x4000u, 0x004F);
    kprintf("GLOS-DISPLAY dos mode=%x %ux%ux%u pitch=%u zoom=%u pclk=%u machine=1\n", m->num, m->w, m->h, m->bpp,
            m->pitch, d.own[m->own].zoom, pclk);
    return 0;
}

int display_dos_regs(struct rmregs *r)
{
    u32 ax = r->eax & 0xFFFF;
    if (!d.dos_cur || (ax != 0x4F03 && ax != 0x4F05 && ax != 0x4F06 && ax != 0x4F07))
        return 0;
    return display_vbe(0, r);                   /* (these touch no memory of the caller's) */
}

void display_dos_off(void)
{
    d.dos_cur = 0;
    if (own_zoomed())
        own_zoom_reset();
}

/* A DPMI program's INT 10h (from: its frame; r its registers, as rm_call has them): 1 if answered here, r as the
   BIOS would leave it; 0: the BIOS's to answer. Any other mode set leaves GLOS's (the BIOS sets it whole). */
int display_vbe(struct trapframe *from, struct rmregs *r)
{
    u32 ax = r->eax & 0xFFFF, bl = r->ebx & 0xFF, off;
    struct dos_mode *m = d.dos_cur ? &d.dosm[d.dos_cur - 1] : 0;
    if (vbe_inside)
        return 0;
    if (!(ax >> 8) || (ax == 0x4F02 && !dos_find(r->ebx))) {
        d.dos_cur = 0;
        if (own_zoomed()) {                     /* (the BIOS's mode, made here: the zoom it leaves taken off after) */
            struct rmregs k = *r;
            vbe_bios(from, r, &k);
            vbe_back(r, &k);
            own_zoom_reset();
            return 1;
        }
        return 0;
    }
    if ((ax >> 8) != 0x4F || !d.ndos)
        return 0;
    switch (ax) {
    case 0x4F00:
        return dos_info(from, r);
    case 0x4F01:
        return dos_mode_info(from, r);
    case 0x4F02:
        return dos_set(from, r);
    case 0x4F03:
        if (!m)
            return 0;
        SET16(r->ebx, m->num | 0x4000u);
        break;
    case 0x4F05:                                /* (no window to bank through) */
        if (!m)
            return 0;
        SET16(r->eax, 0x034F);
        return 1;
    case 0x4F06:                                /* the row's length: as it is (GLOS's modes keep theirs) */
        if (!m)
            return 0;
        if (bl == 0x00 || bl == 0x02) {
            u32 want = r->ecx & 0xFFFF;
            if (bl == 0x00 ? want != m->pitch / (m->bpp / 8u) : want != m->pitch) {
                SET16(r->eax, 0x024F);
                return 1;
            }
        } else if (bl != 0x01 && bl != 0x03) {
            SET16(r->eax, 0x014F);
            return 1;
        }
        SET16(r->ebx, m->pitch);
        SET16(r->ecx, m->pitch / (m->bpp / 8u));
        SET16(r->edx, d.vbe_mem / m->pitch > 0xFFFF ? 0xFFFF : d.vbe_mem / m->pitch);
        break;
    case 0x4F07:                                /* the display's start */
        if (!m)
            return 0;
        if (bl == 0x01) {
            SET16(r->ebx, 0);
            SET16(r->ecx, d.dos_x);
            SET16(r->edx, d.dos_y);
            break;
        }
        if (bl == 0x04) {                       /* (a flip scheduled: made at once, so done) */
            SET16(r->ecx, 1);
            break;
        }
        if ((bl & 0x7F) == 0x00) {
            d.dos_x = r->ecx & 0xFFFF, d.dos_y = r->edx & 0xFFFF;
            off = d.dos_y * m->pitch + d.dos_x * (m->bpp / 8u);
        } else if ((bl & 0x7F) == 0x02) {
            off = r->ecx;
            d.dos_y = off / m->pitch, d.dos_x = off % m->pitch / (m->bpp / 8u);
        } else {
            SET16(r->eax, 0x014F);
            return 1;
        }
        if (off + m->pitch * m->h > d.vbe_mem) {
            SET16(r->eax, 0x014F);
            return 1;
        }
        if (bl & 0x80)
            retrace_wait();
        own_start(off & ~7u);
        break;
    default:
        return 0;
    }
    SET16(r->eax, 0x004F);
    return 1;
}

/* The display's state in a line (glos display). While a change asked for waits for the VM thread or is being
   made, it says so and no more: the mode's numbers are already the new ones, and "on" with them would be a
   mode that is not on the screen yet (gate 29: two suites took their pictures by it, a mode too early, when
   the VM thread was a second late: it was still starting the console). */
/* (The owner, 2026-12-02: the Control Panel's lists filtered to what the card and the monitor take.) The choices
   of the settings that depend on them, as "caps SECTION.KEY=A|B ...": the quarter ways and centring with GLOS's
   mode setter alone, the refresh rates with a VBE 3.0 BIOS and within the monitor's range, the clocks' choice on a
   Matrox card, the console's 132-column text modes the BIOS has. Once the modes are listed. */
static u32 caps_line(char *buf, u32 max)
{
    static const u8 rates[4] = { 60, 70, 75, 85 };
    int setter = own_max_khz() != 0;
    const char *fam = own_family();
    char rf[24], tx[64];
    u32 i, rn = 0, tn = 0;
    if (!d.listed)
        return 0;
    rn += (u32)ksnprintf(rf, sizeof rf, "auto");
    for (i = 0; i < 4 && d.vbe_ver >= 0x300; i++)
        if (!d.mon.has_limits || (rates[i] >= d.mon.vmin && rates[i] <= d.mon.vmax))
            rn += (u32)ksnprintf(rf + rn, sizeof rf - rn, "|%u", rates[i]);
    tn += (u32)ksnprintf(tx, sizeof tx, "80x25|80x50");
    if (!(d.text_bad & 16) && text_480_fits())
        tn += (u32)ksnprintf(tx + tn, sizeof tx - tn, "|80x30|80x60");
    if (d.text_have & ~d.text_bad & 1)
        tn += (u32)ksnprintf(tx + tn, sizeof tx - tn, "|132x25");
    if (d.text_have & ~d.text_bad & 2)
        tn += (u32)ksnprintf(tx + tn, sizeof tx - tn, "|132x43");
    if (d.text_have & ~d.text_bad & 4)
        tn += (u32)ksnprintf(tx + tn, sizeof tx - tn, "|132x50");
    if (!(d.text_bad & 8) && text_native_timing(0, 0, 0))
        tn += (u32)ksnprintf(tx + tn, sizeof tx - tn, "|native");
    return (u32)ksnprintf(buf, max, "caps display.quarter=%s display.aspect=%s display.refresh=%s display.clocks=%s "
                          "shell.text_mode=%s\n", setter ? "auto|zoom|monitor|draw" : "auto|draw",
                          setter ? "stretch|centre" : "stretch", rf,
                          fam && !strcmp(fam, "matrox") ? "auto|bios" : "auto", tx);
}

u32 display_stat(char *buf, u32 max)
{
    u32 n;
    if (d.ask || d.turning)
        return (u32)ksnprintf(buf, max, "display changing\n");
    char hz[16];
    if (d.hz)
        ksnprintf(hz, sizeof hz, "%u.%02u", d.hz / 100u, d.hz % 100u);
    else
        ksnprintf(hz, sizeof hz, "bios");
    if (!d.on)
        n = (u32)ksnprintf(buf, max, "display off%s\n", d.w ? "" : " (no mode given)");
    else
        n = (u32)ksnprintf(buf, max, "display %s mode=%x %ux%ux%u pitch=%u lfb=%08x rgb=%u.%u.%u dac=%u refresh=%s\n",
                           d.held ? "held" : "on", d.mode, d.w, d.h, d.bpp, d.fb.pitch, d.phys, d.fb.fmt.rsize,
                           d.fb.fmt.gsize, d.fb.fmt.bsize, d.fb.fmt.bpp == 8 ? d.dac : 0, hz);
    if (d.on && d.app_w && n < max)             /* (a full-screen window's own mode is what the card is in) */
        n += (u32)ksnprintf(buf + n, max - n, "app mode %ux%u\n", d.app_w, d.app_h);
    if (n < max)
        n += caps_line(buf + n, max - n);
    if (n < max)
        n += mga_display_stat(buf + n, max - n);
    if (n < max && (mga_display_on() || radeon_gpu_desk()))    /* (W2: a Radeon's lock too, DOS-GL's bench 12-19) */
        n += gpu_stat(buf + n, max - n);
    return n;
}

/* For GLOS_FN_STAT (M9): the desktop's mode (0 without one), whether a card's engine draws it, its memory. */
void display_counts(u32 *w, u32 *h, u32 *bpp, u32 *accel, u32 *vram_kb)
{
    int on = d.on && !d.held;
    *w = on ? d.w : 0;
    *h = on ? d.h : 0;
    *bpp = on ? d.bpp : 0;
    *accel = on && mga_desktop_card();
    *vram_kb = mga_desktop_card() ? mga_vram_size() >> 10 : 0;
}
