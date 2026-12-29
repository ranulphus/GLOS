/* The display (kernel/gfx/display.c; PRD §9.1): the screen as a surface for
 * the 2D library. */
#ifndef K_DISPLAY_H
#define K_DISPLAY_H
#include "gfx.h"

struct bootinfo;

enum { DISPLAY_OFF, DISPLAY_ON, DISPLAY_CARD };

void display_init(const struct bootinfo *bi);   /* GLOS.CFG's [display] mode: asked for at the start */
void display_pci_ready(void);          /* after pci_scan: a Radeon dead-card word from before this start cleared */
int display_card_settle(void);           /* a stuck Radeon engine reset before a BIOS mode set (gfx/radeon.c): 0, or
                                           -1 (stuck past two resets: no mode set may be made) */
int display_radeon_leave(int end, int owner, u32 mark[4]);  /* (2026-12-18) a full-screen machine leaving a
                                           Radeon: switched away (end 0) its ring drained and its CP marked; ended (1)
                                           its CP and write-backs off if it is still its (owner, or as mark has it) */
int display_card_drain(void);            /* (2026-12-18) display_card_settle for a machine switched away from: a
                                           Radeon's or Rage 128's CP kept (drained, settled only if still busy) */
int display_card_dirty(void);           /* a guard put the card back: the mode set after it not to be skipped (once) */
void display_card_unblank(void);        /* after that mode set: a Permedia 2 its guard blanked shown again */
int display_card_watched(void);         /* a Radeon is there: the session's end says each step it takes */
void display_refresh_changed(void);
void display_quarter_changed(void);             /* (M6) [display] quarter changed: the modes listed again */
/* (M6) The desktop has drawn these rectangles of display_fb(): a quarter mode drawn doubled copies them, twice as
   large, to the screen (r NULL: all of it). Nothing to do otherwise. */
struct gfx_region;
void display_present(const struct gfx_region *r);
u32 display_measure_hz(void);            /* the refresh the card makes, measured: hundredths of a Hz (0: none seen) */      /* [display] refresh: the desktop's mode set again at the new rate */
int display_ask(int what, u32 w, u32 h, u32 bpp);       /* from any thread: DISPLAY_ (w 0: the mode as it is, or
                                                   the configured one); done by the VM thread when the stub
                                                   next asks. -1: one is waiting already */
int display_vm_pending(void);
void display_vm_turn(void);                     /* the VM thread, at the stub's NEXT */
void display_session(int begin);                /* the VM thread: a session takes the screen (text mode), or has
                                                   ended (the desktop's mode again, and its picture) */
struct gfx_surface *display_fb(void);           /* the screen, or NULL while it isn't the desktop's */
struct gfx_surface *display_desktop_fb(void);   /* (2.28) the desktop's, also while a session holds the screen */
void display_painter(void (*paint)(struct gfx_surface *fb));    /* who draws the whole screen when it comes (back) */
u32 display_stat(char *buf, u32 max);
/* (M10) display_text's cols for the monitor's native size in characters of 8x16 (rows then ignored). */
#define DISPLAY_TEXT_NATIVE 0xFFFFu
int display_own_now(u32 *w, u32 *h, u32 *pitch);   /* (display modes M3) the desktop in a mode GLOS times itself:
                                                   its size and pitch (glos shot's: the BIOS knows only its base) */
u32 display_own_bpp(void);                      /* (2026-12-17) the own mode's depth (24: packed), else 0 */
u32 display_phys_now(void);                     /* (2026-12-17) the desktop's framebuffer while it has the screen */
u32 display_monitor(char *buf, u32 max);        /* (M1) the monitor as its EDID says: lines; 0 if none read */
u32 display_edid_text(char *buf, u32 max);      /* (M1) its EDID's bytes in hex, 16 a line; 0 if none */
/* (M5) The EDID in use (own 0), or the monitor's own (own 1): its bytes (the first room of them) and their count;
   *from 0 none, 1 the monitor's, 2 an override's. maker/product: the monitor's own (the override's file name), file:
   that file's path. */
u32 display_edid_get(int own, u8 *out, u32 room, u32 *from, char maker[4], u32 *product, char *file, u32 file_room);
/* (M5) An override written (len 0: taken away), the EDID read again and the modes listed again, by the VM thread
   (any thread that may wait): 0; -1 not a good EDID, -2 the file couldn't be written, -3 the VM thread didn't come
   (a session has it). *changed 1 if the desktop's mode was set again (its timing changed). */
int display_edid_set(const u8 *bytes, u32 len, u32 *changed);           /* glos display: a line */
void display_sync(void);                        /* a drawing engine's work on the screen finished: before reading it */
void display_cursor_image(const u8 *and_mask, const u8 *xor_mask);      /* the pointer, for a hardware cursor */
int display_cursor(int on, s32 x, s32 y);       /* the pointer by the card's cursor: 1, or 0 if it must be drawn */
int display_cursor_state(s32 *x, s32 *y, const u8 **and_mask, const u8 **xor_mask);   /* (2026-12-20) as shown */
int display_scanout(const struct gfx_surface *s);       /* the display on these pixels in the card's memory instead of
                                                           the screen's own (NULL: the screen's again); 1 if so */
u32 display_scanout_phys(void);                 /* the first pixel shown while it is so (physical); else 0 */
int display_app_mode(u32 w, u32 h, s32 x, s32 y, void (*done)(void), const void *who);  /* the card in the mode of w by h, its memory
                                                   kept, for a full-screen window of that size at (x, y) on the
                                                   desktop (w 0: the desktop's mode again): 1 it is so, 0 asked for
                                                   (done() when it is), -1 it cannot be */
/* 1 while the card is changing to or from a mode of the app's (who: display_app_mode's) for it: the app waits on
   GLOS meanwhile, a BIOS's mode set on the system VM's thread, its own sound not fed (the mixer holds its streams:
   mixer.c). Any context. */
int display_app_waits(const void *app);
int display_app_busy(void);                     /* the card is in such a mode, or changing: nothing is drawn on the
                                                   screen */
void display_app_refuse(void);                  /* the mode it is in is no use for the window: not asked for again */
void display_evicter(void (*evict)(void));      /* who moves pixels out of the card's memory before it changes hands */
void *display_vram_alloc(u32 bytes);            /* the card's memory for pixels (a drawing engine's), or NULL */
int display_vram_free(void *p);                 /* 1 if p was such, now free */
const struct gfx_dev *display_vram_dev(const void *p);  /* the engine at such pixels, or NULL */
void display_vram_limit(u32 bytes);             /* at most this much of it for them from now on (0: no limit) */
void display_leave(void);                       /* GLOS is leaving: text mode */
void display_counts(u32 *w, u32 *h, u32 *bpp, u32 *accel, u32 *vram_kb);     /* GLOS_FN_STAT's (M9) */
void display_console_trap(int on);      /* a console job runs in its window: the VGA out of reach (M9) */
int display_vga_fault(u32 linear);       /* 1: a console job touched the VGA's memory (now full-screen) */
int display_vga_port(u32 port);         /* 1: ... or its port */
struct trapframe;
struct rmregs;
int display_vbe(struct trapframe *from, struct rmregs *r);      /* (display modes M7) a DPMI program's INT 10h:
                                                                   GLOS's own modes in its VBE; 1 if answered */
/* (N6g.5) GLOS's modes for a machine's DPMI program (ndm.c): their numbers; a number's base (0: not GLOS's) and the
   base's 4F02h BX; a 4F01h block made a mode's; its timing after its base's set (0, or -1); the register calls
   (4F03h, 4F05h-4F07h) while one is on (1 answered); GLOS's off at another mode set */
u32 display_dos_modes(u16 *nums, u32 max);
int display_dos_mode(u32 num, u32 *base_bx, u32 bx);
void display_dos_info(u32 num, u8 *blk);
int display_dos_own(u32 num);
int display_dos_regs(struct rmregs *r);
void display_dos_off(void);
void display_cfg_settled(void);
void display_gfx_came(void);            /* (K5a) kmod's graphics turn over: the modes listed again */
int display_text(u32 cols, u32 rows);           /* (M10) the PC's text screen at that size (a thread that may wait) */
int display_text_wide(void);                    /* (M10) a text mode GLOS set other than 80x25 is on */
void display_text_session(int keep);            /* (M10) a program's start: 80x25 again unless it keeps the mode */                 /* (M7) GLOS.CFG read: with no desktop, the modes listed once */
int display_quiet(u32 *eax, u32 *ebx, u32 *ecx, u32 *edx, int app);    /* a program's INT 10h while the desktop
                                                   has the screen: 1 if answered here, not by the BIOS */

#define DISPLAY_MODES 128              /* (64 before display modes M3: the monitor's and standard ones too) */
struct display_mode {
    u16 w, h, bits;
    u8 kind;                                    /* (M5) DISPLAY_KIND_: where the size comes from */
    u8 flags;                                   /* DISPLAY_MODE_OWN: GLOS times it; DISPLAY_MODE_ZOOM: pixels 2 x 2 */
    u32 mhz;                                    /* its refresh, thousandths of a hertz (0: the BIOS's, not known) */
};
enum { DISPLAY_KIND_BIOS, DISPLAY_KIND_NATIVE, DISPLAY_KIND_MONITOR, DISPLAY_KIND_CUSTOM, DISPLAY_KIND_STANDARD,
       DISPLAY_KIND_QUARTER };              /* (api.h's GLOS_MODE_ the same) */
#define DISPLAY_MODE_OWN  0x01
#define DISPLAY_MODE_ZOOM 0x02
#define DISPLAY_MODE_DRAWN 0x04                 /* (M6) a quarter mode drawn doubled into a BIOS mode twice its size */
#define DISPLAY_MODE_CENTRED 0x08               /* (M9) in the middle of a wider monitor, black bars round it */
int display_modes(struct display_mode *out, u32 max);   /* the modes the card has (listed by the VM thread the first
                                                   time: may wait); how many, or -1 if not known yet */
enum { DISPLAY_POWER_ON, DISPLAY_POWER_STANDBY, DISPLAY_POWER_SUSPEND, DISPLAY_POWER_OFF };
int display_power(int state, u32 *can);         /* the screen's power (VBE/PM) set (-1: only asked); the state now, and
                                                   in *can the states the card has, a bit each (0: none). May wait */
void display_power_post(int state);             /* ... asked for without waiting */
int display_power_now(void);                    /* ... as it is */

int display_desktop_bpp(void);                  /* the desktop's depth, the screen its or held by a session; 0: none */
void display_sis_seq(int claim);
int display_bios_call(void);            /* (12-22) GLOS's own video BIOS call under way: its ints-off is the BIOS's */
int display_pm2_reset_back(void);
void display_pm2_pcicmd_back(const char *when); /* (12-24) the Permedia 2's PCI command bits 0-2 as found at the start */       /* (W5) after a claimant's settle reset the Permedia 2: its memory set-up back */        /* (W5) the SiS 6326's sequencer for windowed GL: 1 claim/give-back, 0 end */
int display_held(void);                         /* a session has the screen (display_session(1)): N6f */
int display_dac_bits(void);                     /* the DAC's bits a colour at 8 bits a pixel: 8, or 6 (VNC: M10) */

#endif
