/* Native machines (ndm.h; docs/v1/native-dos.md, native-DOS sessions, NS1-NS2): GLOS's second kind of V86
 * machine, with no DOS and no BIOS under it.
 *
 * Its memory is its own: 640 KB of fresh frames from address 0 behind a page table of its own in its own address
 * space (mm_space_new_low), loaded while its thread runs (TU_NDOS: dpmi/host.c's user_switch). Nothing is at
 * A0000h and above: a program that reaches there faults and its machine ends, said in the log. The kernel reaches
 * that memory through the machine's window (mm_ndm_map: NDM_BASE) from any thread, so that a disk's I/O done by
 * the VM thread lands there; vm_ptr stays the system VM's.
 *
 * Every vector of its table points at an ARPL in its DOS area at 0060:0000 (two bytes a vector), so an INT that
 * goes through the table (VME, a vector not trapped) raises #UD at 0060:2n; one that traps (the global bitmap's
 * vectors, or every one without VME) raises #GP at the INT. Either way GLOS answers it here: INT 20h and 21h are
 * GLOS's own DOS's (kernel/ndos/dos21.c: files, folders, searches, memory, EXEC, the machine's clock), answered
 * with interrupts on (a disk's I/O is the VM thread's work, waited for); INT 10h's teletype and mode and INT 1Ah's
 * ticks are the BIOS's few here (NS3 is the rest), INT 2Fh 1680h gives the machine's time slice up; anything else is logged ("GLOS-NDOS unanswered") and answered
 * as MS-DOS 7.1 answers a function it hasn't got. No port is the machine's (IN reads all ones, OUT goes
 * nowhere), no IRQ is delivered to it, and its CLI, STI, PUSHF, POPF and IRET (when they trap) keep a virtual IF
 * of its own. */
#include <string.h>

#include "arch.h"
#include "cnq.h"
#include "dpmi.h"
#include "io.h"
#include "pci.h"
#include "kmutex.h"
#include "kprintf.h"
#include "power.h"
#include "mm.h"
#include "pmc.h"
#include "kcfg.h"
#include "keymap.h"
#include "glos/region.h"
#include "glos/cp.h"
#include "ndm.h"
#include "ndscreen.h"
#include "vgasave.h"
#include "sched.h"
#include "session.h"
#include "v86dec.h"
#include "uart.h"
#include "usbline.h"
#include "vcom.h"
#include "vpic.h"
#include "kfile.h"
#include "../fs/fsv.h"
#include "watch.h"
#include "vpit.h"
#include "vtext.h"
#include "vvga.h"
#include "vsb.h"
#include "vdma.h"
#include "mixer.h"
#include "midi.h"
#include "display.h"
#include "mgadisp.h"
#include "agent.h"
#include "gdbprog.h"
#include "joy.h"
#include "vm.h"
#include "glos/bootinfo.h"
#include "vdos.h"
#include "clock.h"
#include "timer.h"
#include "../ndos/dos21.h"
#include "lpt.h"
#include "../ndos/exe.h"
#include "../ndos/path.h"
#include "ems.h"
#include "vds.h"
#include "line.h"
#include "mscdex.h"
#include "cmdcom.h"
#include "app.h"
#include "cpurate.h"
#include "../ndos/started.h"

#define LOW_PAGES 160                   /* 0-9FFFFh */
#define LOW_END   0xA0000u
#define TEXT_BASE 0xB8000u              /* its text screen (N6c): 32 KB of frames of its own, B8000h-BFFFFh */
#define TEXT_END  0xC0000u
#define TEXT_PAGES 8u
#define STUB_SEG  0x0060u               /* the ARPLs every vector points at: 0060:0000-01FFh */
#define OUT_RING  8192u
#define ERR_RING  4096u
#define EFL_VM    0x00020000u
#define EFL_IF    0x00000200u
#define EFL_CF    0x00000001u
#define EFL_ZF    0x00000040u
#define EFL_TF    0x00000100u
#define EFL_VIF   0x00080000u
#define EFL_VIP   0x00100000u
#define EFL_AC    0x00040000u
#define EFL_ID    0x00200000u
#define C23_SEG   0x005Eu               /* INT 23h's way back to GLOS: an ARPL at 005E:0004 (the layout's misc + 4:
                                           dos21.h) */
#define C23_OFF   0x0004u
#define MEV_OFF   0x0006u               /* the mouse's event routine's way back: an ARPL at 005E:0006 (misc + 6) */
#define END_SP    0x0020u               /* (005E:0020: the stack of its DPMI client's end, misc + 1Ah-1Fh) */
/* Its BIOS page (N6d): F000:F000-FFFF, read-only to it: the DPMI host's real-mode entries as ARPLs (dpmi.h's
   struct dpmi_stub), a RETF, an INT 21h; the BIOS's date and the PC's model byte (FCh, an AT) where programs look */
#define BIOS_LIN  0xFF000u
#define BIOS_DPMI 0xF000u
#define BIOS_NEST 0xF002u
#define BIOS_RAW  0xF004u
#define BIOS_TERM 0xF006u
#define BIOS_RETF 0xF008u
#define BIOS_INT21 0xF00Au
#define BIOS_RMCB 0xF010u               /* NRMCB of them */
#define BIOS_RESET 0xF0F0u              /* FFFF:0000's jump goes here: an ARPL, its end ("reboot") */
#define BIOS_WINFN 0xF0E8u              /* VBE's window function as 4F01h names it (N6f.4): PUSH AX, MOV AX,4F05h,
                                           INT 10h, POP AX, RETF (the card's own is in a ROM it can't reach) */
#define BIOS_XMS  0xF060u               /* its XMS driver's entry (INT 2Fh 4310h): a short jump, three NOPs (as
                                           drivers start, for those that hook them), the ARPL, a RETF */
#define EMM_SEG   0xFF10u               /* its EMM's device header at FF10:0000 (EMMXXXX0 at 0Ah), INT 67h at the
                                           ARPL at 14h */
#define CD_SEG    0xFF14u               /* (N6g.2) its MSCDEX's driver header at FF14:0000 (GLOSCD01 at 0Ah), its
                                           strategy and interrupt routines the ARPLs at 16h and 18h */
#define EMS_LIN   0xD0000u              /* its EMS page frame: 64 KB at D000h, nothing of its own there */
#define EMS_AUTO  512u                  /* its EMS pages at most: 8 MB (and half the PC's free memory) */

void vm_enter(struct trapframe *tf) __attribute__((noreturn));

#define LENT_PAGES 64u                  /* (N6g.6c) a lent WC range at most: DOS-GL's rings, 256 KB */
#define KB_POLLS 8u                     /* (#86) INT 16h AH=1's empty answers in one tick before its slice is given up */

struct ndm {
    u32 space;
    u32 frame[LOW_PAGES];
    u32 tframe[TEXT_PAGES];             /* its text screen's (in its space at B8000h, and in its window) */
    u32 slot;                           /* its memory's window in the kernel (mm_ndm_map) */
    u8 *mem;
    struct dos_m dos;
    struct thread *t;
    struct trapframe start;
    char out[OUT_RING];
    u32 head, tail, lost;
    char eout[ERR_RING];                /* (NDM_SPLIT, N6g.1) what 40h wrote CON by handle 2: its stderr */
    u32 ehead, etail;
    int split;
    struct vcom com[4];                 /* its COM1-COM4: virtual 16550As (U9; N6g.1's lines to the log) */
    struct comlog {                     /* the log's back end: a line written goes to GLOS's log as the system */
        struct ndm *m;                  /* VM's COM1 lines do; nothing comes in. Also each port's interrupt: */
        u8 irq;                         /* (COM1 and COM3 IRQ 4, COM2 and COM4 IRQ 3) */
        u32 n;
        char line[160];
    } comlog[4];
    struct vcom_pipe_end pipe[2];       /* COM3 and COM4 joined by a null-modem cable (glos com pair) */
    u8 com_used;                        /* the ports a program has reached: those the clock runs */
    signed char com_real;               /* (U9) its port (0-3) on the PC's own of that number, -1 none */
    signed char com_usb;                /* (U9 part 2) ... that port a USB adapter's: its line (1-4), 0 the PC's UART */
    volatile int done;
    u8 nonapp;                                  /* (power, 12-24) a program not GLOS's own app has started in it
                                                   (kind 0, 2, 3: one that may read RDTSC): kept to its end */
    volatile int ending;                        /* (#89) its end() begun (killed or by itself): GLOS leaving waits */
    int code, gone;
    void (*kick)(void *ctx);
    void *kick_ctx;
    char name[16];
    int vdos;                           /* on the system VM's drives (ndm_start_dos, N6a): its table brought up to
                                           date before each call (vdos_machine_drives) */
    u32 id;                             /* its number (glos ndos list, kill) */
    u32 pit_tsc;                        /* (N6g.5) the TSC's low half, and the PC's PIT count, at its PIT's last tick
                                           (pit_base): its count read between ticks moves by their measure */
    u16 pit_real;
    u8 pit_how;                         /* ... 1 by the TSC, 2 by the PC's PIT, 0 neither (a tick's steps) */
    u16 vnt;                            /* (N6g.5) its NT flag, kept apart (FLAGS bit 14), as the system VM's
                                           (v86.c's flags_image): PUSHF shows IOPL 3 and it, POPF keeps it */
    u32 job;                            /* (N6g.5) the job number of the shell's line it runs (glos ps, glos kill
                                           N); 0 none (the agent's numbers: agent_new_seq, never 0 here) */
    char job_line[48];                  /* ... that line, as glos ps shows it */
    struct ndm *next;                   /* among the machines running */
    u32 unanswered, ports;
    struct vds vds;                     /* its VDS (INT 4Bh): a bus master's addresses of its memory */
    struct mscdex_vm cd;                /* its MSCDEX (N6g.2): INT 2Fh 15xxh over the PC's CD drives and images */
    struct cmdhost ch;                  /* (N6g.3) where its GLOS COMMAND.COMs run: its memory, its DOS, its wake */
    char *pre;                          /* (N6g.4) its AUTOEXECs' CALLs, for its first COMMAND.COM (ch.pre); 0 none */
    u32 vds_kept;                       /* (its end: frames of regions still locked, kept) */
    u32 wc_lin, wc_bytes;               /* (N6g.6c) its DOS memory made write-combining (ndm_cache): 0 bytes, none */
    u32 kb_poll_tick, kb_polls;         /* (#86) INT 16h AH=1's empty answers in the timer's tick kb_poll_tick */
    u32 agp_bridge, agp_card;           /* (N6g.6c) its AGP commands, the bridge's and its card's, put back on its
                                           return (agp_again) */
    u32 cp_mark[4];                     /* (2026-12-18) a Radeon's CP as it left it (display_radeon_leave): at its end
                                           while away, still its own if these are unchanged */
    u16 lent_seg;                       /* (N6g.6c, no PAT) its WC range on frames the system VM lent: that DOS block
                                           (its segment; 0: none, the PAT's way or no range) */
    u32 lent_at;                        /* ... the range's place in it (its first 64 KB step: physical, below 640 KB) */
    struct dpmi_ctx *wc_ctx;            /* ... the client whose range it is (mtrr_set's owner) */
    u32 lent_old[LENT_PAGES];           /* ... its own frames there, kept for the copy back */
    void *term;                         /* (#84) the shell's session at a terminal that started it (shsess), whose
                                           terminal its GLOS_INIT_TERMINAL app has (SYS TERMINAL); 0 none */
    struct waitq kq;                    /* its keys: a reader waits here for dos_type's */
    volatile int stop, eof;             /* its command has gone (end it); nothing more will be typed */
    int stop_code;                      /* (N6g.6b) the code a stop ends it with: 255, or its app's thread's exit()'s */
    struct dos_regs86 c23;              /* the call Ctrl-C stopped, made again after the program's INT 23h */
    u32 c23_sp;
    /* its devices (N6b): a PIC pair and PIT channel 0 of its own; its timer's interrupts owed it (periods that ended
       while it was in a call, given one at a time as its IRQ 0 is free: the BIOS's tick count kept, 18 at most) */
    struct vpic pic;
    struct vpit pit;
    u32 owed;
    u8 p61;
    u32 pci_addr;                       /* its CF8h (N6g.2): the configuration address it last wrote */
    u8 pci_said;
    struct waitq wq;                    /* its HLT: woken by an interrupt for it, or the next timer period */
    /* its 8042 (N6b): set 1 scan codes from what's typed for it, a byte presented at a time on IRQ 1 (port 60h
       gives it again until the next comes, after that interrupt has ended: a handler that chains to the BIOS's
       reads it twice); the controller's command byte; a command's data byte awaited */
    struct {
        u8 q[128];
        u32 qh, qt;
        u8 out, full, cmd, want;
    } kb;
    /* its mouse (N6b): INT 33h's driver, its own; moves and buttons given it (ndm_mouse: NDOS MOUSE until a window
       has the focus, N6c); a 640 x 200 virtual screen, positions in pixels from mickeys by the ratios; the
       program's event routine (0Ch) called as a driver calls it, its registers kept and put back after */
    struct {
        int installed, shown;
        s32 x, y, minx, maxx, miny, maxy, fx, fy;   /* (fx, fy: mickeys not yet a pixel, by the ratios) */
        s32 mx, my;                     /* mickeys since 0Bh last asked */
        u32 hratio, vratio, buttons, mask, handler, pending, in_handler, speed;
        u32 presses[3], releases[3];
        s32 px[3], py[3], rx[3], ry[3];
        s32 ex, ey;                     /* the motion counters the event routine is given */
        struct trapframe saved;         /* the machine's registers while its event routine runs */
        u8 saved_vif;
        /* (N6g.5) its cursor, drawn on its own screen as a mouse driver draws it (vmouse.c's way): the text cursor's
           masks (0Ah) and the cell under it; the graphics cursor's masks (09h), hot spot and the box under it; 10h's
           area; drawn from its own thread (ms_cursor) once something has changed (dirty) */
        u16 smask, cmask, tc_save, tc_word;
        u32 tc_off;
        u8 tc_drawn, gc_drawn, gc_mode, cmode;
        u16 gs[16], gc[16];
        s32 hot_x, hot_y, gc_ox, gc_oy;
        u8 gc_bg[16][16], gc_fg[16][16];
        u8 area_on;
        s32 ax1, ay1, ax2, ay2;
        volatile u8 dirty;
    } ms;
    /* its Sound Blaster 16 (N6b): A220 I5 D1 H5, vsb.c's DSP and mixer chip, vdma.c's channels 1 and 5; GLOS's
       mixer takes what it plays from its memory (ndm_mix, in the card's interrupt), a block's end raising IRQ 5
       on its PIC. No FM chip (the PC's one at 388h is the system VM's): its ports read all ones. */
    struct vsb sb;
    struct vdma dma;
    struct vsb_host sbh;
    u8 sb_on;
    u32 sb_irqs, sb_said;
    u8 rtc_index;                       /* its RTC's (N6b): the PC's clock read, its CMOS never written */
    /* its text screen (N6c): the cells at B8000h (page 0 from 0), the BIOS's state in its BDA (mode 449h,
       columns 44Ah, the cursor 450h and its shape 460h, rows 484h), the CRTC's registers and the attribute
       controller's mode byte (blink); screen: what it writes goes there alone (a terminal shows the screen),
       else to its stream too, as before (NDOS RUN) */
    int screen;
    /* (NDM_SEAMLESS, N6c, the owner's "as seamless as possible": its output a stream, as plain text scrolling in
       the terminal, until it takes the screen: a mode set, the cursor placed, a scroll or a write by INT 10h or the
       CRTC, a write to B8000h (its pages read-only until then: the fault says so). Then the terminal's alternate
       screen (CSI ?1049h) and its screen there, until it ends (CSI ?1049l: the shell's history back.) */
    int line, alt, alt_done;
    int hist_row, hist_end;             /* (N6g.5) its last text screen's rows given to the shell's history after the
                                           alternate screen, so far; the last that isn't blank (-2: not found yet) */
    u8 crtc_index, crtc[0x19], attr_index, attr_flip, attr_mode;
    struct vtext vt;                    /* (screen: what its reader's terminal has, vtext.c) */
    u32 vt_at;                          /* the tick it was last sent */
    u32 kick_at;                        /* (its reader woken 30 times a second while its screen is shown) */
    u8 last[VTEXT_COLS * VTEXT_ROWS * 2];   /* its screen as it ended (its memory goes then), for the last send */
    u32 last_cols, last_rows, last_cx, last_cy, last_h;
    int last_cursor;
    struct rm_state rmn;                /* its DPMI client's real-mode calls (N6d: rm_call on its thread) */
    struct dpmi_ctx *dpmi;              /* its DPMI client's context (N6d), or 0: loaded while its thread runs */
    u32 bframe;                         /* its BIOS page's frame */
    /* its XMS and EMS (N6d): its own handles over the PC's frames, its program's profile's memory their cap; its
       HMA's frames (taken when its A20 is first on; 100000h-10FFFFh shows its first 64 KB while A20 is off, as
       the 1 MB wrap); its EMS's frames, four a 16 KB page */
    struct xms *xms;
    u32 cap_kb;                         /* its program's memory cap, KB of each kind (session_cap_kb): 0 none */
    u32 hma[16];
    u8 a20;
    struct ems *ems;
    u32 (*emsf)[4];
    u32 ems_slots;
    /* its video beyond text (N6e; the owner's choice of 2026-11-30: in the Terminal's tab): CGA's, Hercules' and
       13h's registers and DAC (vvga.c); A0000h's 64 KB and B0000h's 32 KB of frames of its own, taken the first
       time a mode wants them; the picture's counter for its viewer (ndm_frame) and the mode its stream last
       announced (OSC 7801: 0 text) */
    struct vvga vga;
    u32 aframe[16], hframe[8];
    u32 vga_seen, vga_count, gfx_sent;
    /* what's typed (N6e): an escape sequence held until it's whole (a terminal's bytes come one at a time; a lone
       Esc after 30 ms), xterm's mouse reports its mouse's; the reporting its stream last asked for (0 none, 1 cells,
       2 pixels) and whether its program uses INT 33h */
    u8 seq[24], seq_n, mouse_sent, mouse_used;
    u32 seq_at, mbuttons;
    /* the screen machine (N6f): it has the PC's own card, full-screen (ndscreen.c), its A0000h-BFFFFh the card's
       memory and its VGA's ports the card's; the PS/2 mouse's packet as it comes */
    u8 full, aux[3], aux_n, kext, seq_idx, kseen, mouse_on;
    u32 status_traps;                           /* its reads of 3DAh and 3BAh full-screen that still trapped */
    u8 kaltgr;                          /* (N6g.5) the right Alt held where the layout has AltGr (keymap_altgr) */
    /* switched away from (N6f.2): asked by Ctrl+Alt+Tab (sw_req), paused while away (its thread asleep on pq), the
       card's state kept for its return */
    u16 vesa_mode;                              /* (a VESA mode it has set on the card, 0 none: N6f.4; its linear
                                                   frame buffer and the card's memory, from 4F01h and 4F00h) */
    u8 vesa_lfb;
    u8 vesa_glos;                               /* (N6g.5) vesa_mode is one of GLOS's own (display_dos_mode) */
    u32 lfb_base, vram;
    /* (N6f.4b) a VESA mode's picture kept while it is switched away from: its layout, display start, window, DAC
       and DAC width, and its frame buffer's first pages in frames of the kernel's (vk_frames, vk_n of them) */
    u16 vk_pitch, vk_xres, vk_yres, vk_gran, vk_seg, vk_cx, vk_cy, vk_win;
    u8 vk_dac8, vk_dac[256][3];
    u32 vk_bytes, vk_n, *vk_frames;
    u8 sw_req, away, full_alt;                  /* (sw_req: 1 Ctrl+Alt+Tab, 2 into full-screen, 3 back into its
                                                   window: N6f.3; full_alt: it went full-screen by Alt+Enter, its
                                                   text modes too stay on the card) */
    u32 away_at;
    struct vga_saved vs;
    struct waitq pq;
    /* (2026-12-09) its DPMI client's protected-mode code with its virtual IF clear while an interrupt waits: the
       last tick seen so and how many, its warning said, the program then running (direct mode learned for it at
       its end: stuck_watch) */
    u32 stuck_tick;
    u16 stuck_n;
    u8 stuck_warned;
    char learn_prog[13];
    /* (2026-12-10) its profile when it isn't its program's own (a line run whole by GLOS's COMMAND.COM: the line's
       first program's, a batch file's own too, as the system VM's session has it); and its first program's PSP, the
       top of the chain the learner walks (kernel/ndos/started.c) */
    char profile[13];
    u16 root_psp;
    struct app *app;                    /* (N6g.6b) its DPMI client made an app (app_init_machine), or 0 */
    u8 was_app;                         /* (N6g.6b) ... once, at any time (a desktop job's notification) */
    u32 dos_depth;                      /* (N6g.6b) its DOS's calls open (dos(): dos20/dos21 under way) */
    u32 tick_due;                       /* (N6g.6b) the BIOS's tick (0040:006C) once its timer's last periods are
                                           taken by its handler */
    u32 thr_port_said;
    volatile u8 park_req, parked;       /* (2026-12-11) glos shot's capture of the card it has full-screen: it stands
                                           still meanwhile (ndm_shot_park) */
    u8 exc_said;                        /* (12-24) its CPU exceptions given its own vectors, said (4 at most) */
};

static struct ndm *machine(void) { return current->ctx; }

static u8 kb_data(struct ndm *m);             /* (its keyboard: below) */
static void end(struct ndm *m, int code, const char *why) __attribute__((noreturn));
static void take_screen(struct ndm *m);
static u32 hist_lines(struct ndm *m, char *buf, u32 room);
static int joy_mine(const struct ndm *m);
static u32 port_in(struct ndm *m, u32 port, u32 width);
static void port_out(struct ndm *m, u32 port, u32 v, u32 width);
static void kb_feed(struct ndm *m);
static void mouse_event(struct ndm *m, struct trapframe *tf);
static void extended_end(struct ndm *m);
static void cache_end(struct ndm *m);
static void vds_int(struct ndm *m, struct trapframe *tf);
static void vds_start(struct ndm *m);
static void vds_stop(struct ndm *m);
static void cd_start(struct ndm *m);
static int cd_int(struct ndm *m, struct trapframe *tf);
static void cmd_start(struct ndm *m);
static void seq_due(struct ndm *m);
static void ems_int(struct ndm *m, struct trapframe *tf);
static void video(struct ndm *m, struct trapframe *tf);  /* (its text screen: below) */
static void pci_bios(struct ndm *m, struct trapframe *tf);
static int gfx(const struct ndm *m);
static void g_tty(struct ndm *m, u8 c, u8 col);
static int gfx(const struct ndm *m);
static u32 v_cols(struct ndm *m);
static u32 v_rows(struct ndm *m);
static void v_out(struct ndm *m, const char *s, u32 n);
static void mouse(struct ndm *m, struct trapframe *tf);  /* (its mouse: below) */
static int full_video(struct ndm *m, struct trapframe *tf);
static void full_give(struct ndm *m);
static void vesa_glos_off(struct ndm *m);
static int vesa_glos_call(struct ndm *m, struct rmregs *r, u8 *buf, u32 len);
static void full_switch(struct ndm *m);
static void agp_put_back(struct ndm *m, int end);
static void agp_again(struct ndm *m);
static void screen_req(struct ndm *m);
static int full_from_13h(struct ndm *m);
static void vesa_video(struct ndm *m, struct trapframe *tf);
static int vesa_keep(struct ndm *m);
static void vesa_back(struct ndm *m);
static int vga_save_vm(struct vga_saved *vs);
static void vga_restore_vm(struct vga_saved *vs);
static void vesa_free(struct ndm *m);
unsigned vd_env_seg_of(void *ctx, unsigned psp, unsigned at_2ch);    /* (vdos.c) */

static void kb_put(struct ndm *m, u8 b);
static void ms_at(struct ndm *m, s32 x, s32 y, u32 buttons);

/* ---- its memory, through its window from any thread (what's past A0000h reads 0 and takes no write) */

static int its(u32 lin) { return lin < LOW_END || (lin >= TEXT_BASE && lin < TEXT_END); }

/* (its video frames, once taken: N6e) */
static int vmem(const struct ndm *m, u32 lin)
{
    return (lin >= 0xA0000 && lin < 0xB0000 && m->aframe[0]) || (lin >= 0xB0000 && lin < TEXT_BASE && m->hframe[0]);
}

static u8 rd8(u32 lin)
{
    struct ndm *m = machine();

    return its(lin) || vmem(m, lin) || (lin >= BIOS_LIN && lin < 0x100000u) ? m->mem[lin] : 0;
}

static u32 rd16(u32 lin) { return rd8(lin) | (u32)rd8(lin + 1) << 8; }

static void wr8(u32 lin, u32 v)
{
    struct ndm *m = machine();

    if (its(lin) || vmem(m, lin))
        m->mem[lin] = (u8)v;
}

static void wr16(u32 lin, u32 v)
{
    wr8(lin, v);
    wr8(lin + 1, v >> 8);
}

static u32 lin_of(u32 seg, u32 off) { return ((seg & 0xFFFF) << 4) + (off & 0xFFFF); }

static void push16(struct trapframe *tf, u32 v)
{
    tf->esp = (tf->esp & 0xFFFF0000u) | ((tf->esp - 2) & 0xFFFF);
    wr16(lin_of(tf->ss, tf->esp), v);
}

static u32 pop16(struct trapframe *tf)
{
    u32 v = rd16(lin_of(tf->ss, tf->esp));

    tf->esp = (tf->esp & 0xFFFF0000u) | ((tf->esp + 2) & 0xFFFF);
    return v;
}

/* (N6g.5) PUSHFD's and POPFD's high word, as the system VM's (v86.c's flags_wide): AC (a 486's detection toggles
   it) and ID where the CPU has CPUID; VM, VIF, VIP and RF never shown */
static u32 flags_high(void) { return EFL_AC | (vm.bi->cpuid_edx ? EFL_ID : 0); }

/* ---- its BIOS page (N6d) */

static const struct dpmi_stub bios_stub = {
    NDM_BIOS_SEG, BIOS_DPMI, BIOS_NEST, BIOS_RAW, BIOS_TERM, BIOS_RMCB, BIOS_RETF, BIOS_INT21, C23_SEG, END_SP,
};

/* (a fresh frame, zeroed, read-only to it at FF000h; filled through its window: bios_fill) */
static int bios_take(struct ndm *m)
{
    u32 f = pmm_alloc();
    u8 *p;

    if (!f)
        return -1;
    p = kmap(f);
    memset(p, 0, 4096);
    kunmap(p);
    if (mm_space_set(m->space, BIOS_LIN, f | 1u | MM_U) != 0) {
        pmm_free(f);
        return -1;
    }
    m->bframe = f;
    return 0;
}

/* (N6g.5) The PC's video BIOS (C0000h on, as its header's size says: 32 KB at least, 64 KB at most, below the EMS
   frame) in its space, read-only, as plain DOS and the system VM have it: what a program reads there (DOS-GL's
   Matrox HAL its PInS pointer at C000:7FFC; a font a 1130h pointer gives) is the card's own. Not its frames
   (MM_MAPPED: its end leaves them). Without it, DOS-GL in a machine page-faulted at its first card access on the
   G400 (bench A, 2026-12-09). */
static void rom_map(struct ndm *m)
{
    const u8 *r = vm_ptr(0xC0000);
    u32 size, lin;

    if (r[0] != 0x55 || r[1] != 0xAA)
        return;
    size = (u32)r[2] * 512u;
    if (size < 0x8000u)
        size = 0x8000u;
    if (size > 0x10000u)
        size = 0x10000u;
    for (lin = 0xC0000u; lin < 0xC0000u + size; lin += 0x1000u)
        mm_space_set(m->space, lin, lin | 1u | MM_U | MM_MAPPED);
}

static void bios_fill(struct ndm *m)
{
    u8 *b = m->mem + BIOS_LIN;
    u32 i;
    static const u16 arpl[] = { BIOS_DPMI, BIOS_NEST, BIOS_RAW, BIOS_TERM };

    for (i = 0; i < sizeof arpl / sizeof arpl[0]; i++)
        b[arpl[i] - 0xF000u] = 0x63, b[arpl[i] - 0xF000u + 1] = 0xC0;
    for (i = 0; i < NRMCB; i++)
        b[BIOS_RMCB - 0xF000u + 2 * i] = 0x63, b[BIOS_RMCB - 0xF000u + 2 * i + 1] = 0xC0;
    b[BIOS_RETF - 0xF000u] = 0xCB;
    b[BIOS_INT21 - 0xF000u] = 0xCD, b[BIOS_INT21 - 0xF000u + 1] = 0x21;
    memcpy(b + 0xFF5, "01/01/99", 8);           /* (F000:FFF5: the BIOS's date, a plain past one) */
    b[0xFF0] = 0xEA, b[0xFF1] = (u8)BIOS_RESET, b[0xFF2] = (u8)(BIOS_RESET >> 8), b[0xFF3] = 0x00, b[0xFF4] = 0xF0;
    b[BIOS_RESET - 0xF000u] = 0x63, b[BIOS_RESET - 0xF000u + 1] = 0xC0;
                                                /* (FFFF:0000, the reset: JMP F000:F0F0 as a BIOS's, an ARPL there) */
    b[0xFFE] = 0xFC;                            /* (F000:FFFE: the model, an AT) */
    {
        static const u8 xms[] = { 0xEB, 0x03, 0x90, 0x90, 0x90, 0x63, 0xC0, 0xCB };
        u8 *h = m->mem + EMM_SEG * 16u;

        memcpy(b + (BIOS_XMS - 0xF000u), xms, sizeof xms);
        {
            static const u8 winfn[] = { 0x50, 0xB8, 0x05, 0x4F, 0xCD, 0x10, 0x58, 0xCB };

            memcpy(b + (BIOS_WINFN - 0xF000u), winfn, sizeof winfn);
        }
        memset(h, 0xFF, 4);                     /* (no next driver) */
        h[4] = 0x00, h[5] = 0xC0;               /* (a character device, IOCTL) */
        h[6] = 0x12, h[7] = 0, h[8] = 0x12, h[9] = 0;   /* (its strategy and interrupt: a RETF; nothing calls them) */
        memcpy(h + 10, "EMMXXXX0", 8);
        h[0x12] = 0xCB;
        h[0x14] = 0x63, h[0x15] = 0xC0;
    }
}

/* ---- the windows */

/* Its window in the kernel: its 640 KB, its video frames (once taken: N6e), its text screen's 32 KB, its BIOS
   page; the holes unmapped. */
static void window_map(struct ndm *m)
{
    static u32 all[256];
    u32 k, fl = irq_save();

    memset(all, 0, sizeof all);
    for (k = 0; k < LOW_PAGES; k++)
        all[k] = m->frame[k];
    for (k = 0; k < 16; k++)
        all[(0xA0000 >> 12) + k] = m->aframe[k];
    for (k = 0; k < 8; k++)
        all[(0xB0000 >> 12) + k] = m->hframe[k];
    for (k = 0; k < TEXT_PAGES; k++)
        all[(TEXT_BASE >> 12) + k] = m->tframe[k];
    all[BIOS_LIN >> 12] = m->bframe;
    m->mem = mm_ndm_map(m->slot, all, 256);
    irq_restore(fl);
}

/* n frames of its own at lin (A0000h's for 13h, B0000h's for Hercules: N6e), zeroed, in its space and its window;
   0, or -1 without memory (mm_space_free_low frees them with the rest). */
static int vmem_take(struct ndm *m, u32 *frames, u32 lin, u32 n)
{
    u32 k;

    for (k = 0; k < n; k++) {
        u8 *p;

        if (!(frames[k] = pmm_alloc()) || mm_space_set(m->space, lin + (k << 12), frames[k] | 1u | MM_W | MM_U)) {
            if (frames[k])
                pmm_free(frames[k]);
            while (k--) {
                mm_space_set(m->space, lin + (k << 12), 0);
                pmm_free(frames[k]);
                frames[k] = 0;
            }
            frames[0] = 0;
            return -1;
        }
        p = kmap(frames[k]);
        memset(p, 0, 4096);
        kunmap(p);
        invlpg(lin + (k << 12));                /* (its client's space may be the loaded one: the same table) */
    }
    window_map(m);
    return 0;
}

static u8 slot_used[NDM_SLOTS];

static int slot_take(struct ndm *m)
{
    u32 i, f = irq_save();

    for (i = 0; i < NDM_SLOTS && slot_used[i]; i++)
        ;
    if (i < NDM_SLOTS)
        slot_used[i] = 1;
    irq_restore(f);
    if (i == NDM_SLOTS)
        return -1;
    m->slot = i;
    window_map(m);
    return 0;
}

/* Its text screen's frames, zeroed, in its space at B8000h (mm_space_free_low frees them with the rest); read-only
   to it while it is a seamless one's stream (its first write takes the screen: ndm_exception). */
static int text_take(struct ndm *m)
{
    u32 k;

    for (k = 0; k < TEXT_PAGES; k++) {
        u32 f = pmm_alloc();
        u8 *p;

        if (!f)
            return -1;
        p = kmap(f);
        memset(p, 0, 4096);
        kunmap(p);
        m->tframe[k] = f;
        if (mm_space_set(m->space, TEXT_BASE + (k << 12), f | 1u | (m->line ? 0 : MM_W) | MM_U) != 0) {
            pmm_free(f);
            m->tframe[k] = 0;
            return -1;
        }
    }
    return 0;
}

static void slot_free(struct ndm *m)
{
    if (!m->mem)
        return;
    mm_ndm_unmap(m->slot);
    m->mem = 0;
    slot_used[m->slot] = 0;
}

/* ---- what it writes */

/* (NDM_SPLIT) its stderr: what 40h wrote CON by handle 2, for a reader that keeps the two apart (N6g.1) */
static void say_err(struct ndm *m, const char *s, u32 n)
{
    u32 i;

    for (i = 0; i < n; i++) {
        if (m->ehead - m->etail >= ERR_RING) {
            m->lost++;
            continue;
        }
        m->eout[m->ehead++ % ERR_RING] = s[i];
    }
    if (m->kick)
        m->kick(m->kick_ctx);
}

static void say(struct ndm *m, const char *s, u32 n)
{
    u32 i;

    for (i = 0; i < n; i++) {
        if (m->head - m->tail >= OUT_RING) {
            m->lost++;
            continue;
        }
        m->out[m->head++ % OUT_RING] = s[i];
    }
    if (m->kick)
        m->kick(m->kick_ctx);
}

/* ---- its virtual IF: VIF with VME (its CLI and STI don't trap), GLOS's own without */

/* (its thread's: the one virtual IF of its V86 code and its DPMI client's, N6d; on each entry from V86 mode with
   VME, VIF: vm_user_entry) */
static int vif_of(struct ndm *m, const struct trapframe *tf) { (void)m, (void)tf; return current->vif != 0; }

static void vif_set(struct ndm *m, struct trapframe *tf, int on)
{
    (void)m;
    if (vm.vme)
        tf->eflags = on ? tf->eflags | EFL_VIF : tf->eflags & ~EFL_VIF;
    current->vif = (u8)(on != 0);
}

static int is_stub(u32 n) { return rd16(n * 4) == 2 * n && rd16(n * 4 + 2) == STUB_SEG; }

/* (2026-12-10) A vector nothing of ours answers: at UNUSED_OFF, one IRET they share (the vector table's setup) */
#define UNUSED_OFF 0x1FEu                       /* (vector FFh's ARPL's place in STUB_SEG) */
static int vec_unused(u32 n) { return (n >= 0x60 && n <= 0x6F && n != 0x67) || n >= 0x78; }

/* An interrupt delivered into the machine as the CPU delivers one in real mode: FLAGS, CS and IP pushed, IF and TF
   cleared, its vector's CS:IP. */
static void reflect(struct ndm *m, struct trapframe *tf, u32 n)
{
    u32 f = (tf->eflags & 0xFFFF & ~EFL_IF) | (vif_of(m, tf) ? EFL_IF : 0);

    push16(tf, f);
    push16(tf, tf->cs & 0xFFFF);
    push16(tf, tf->eip & 0xFFFF);
    tf->eip = rd16(n * 4);
    tf->cs = rd16(n * 4 + 2);
    vif_set(m, tf, 0);
    tf->eflags &= ~EFL_TF;
}

/* ---- the machines running (glos ndos list, kill) */

static struct ndm *machines;
static u32 next_id = 1;
static struct ndm *focus;                       /* the machine with the game port (NDOS FOCUS: a window's focus, N6c) */
static struct ndm *fm_owner, *mpu_owner;        /* (N6g.5) the machine with the PC's FM chip, its MPU-401 (chip_mine) */
static struct ndm *joymap_m;                    /* (N6g.5) the machine whose profile's joymap is the port's */
static struct ndm *fg_m;                        /* (N6g.5) the last machine started with no terminal (`ssh pc PROG`):
                                                   the PC's keyboard and mouse its while no machine has the screen and
                                                   no desktop is up, as the system VM's job had them (glos key, glos
                                                   type, glos mouse: the input suite; the kill hotkey too) */

static void listed(struct ndm *m, int in)
{
    struct ndm **p;
    u32 f = irq_save();

    if (in) {
        m->id = next_id++;
        m->next = machines, machines = m;
    } else {
        for (p = &machines; *p && *p != m; p = &(*p)->next)
            ;
        if (*p)
            *p = m->next;
        if (focus == m)
            focus = 0;
        if (fg_m == m)
            fg_m = 0;
        if (joymap_m == m) {                    /* ([joystick] map's again) */
            joymap_m = 0;
            joy_program_map(NULL);
        }
    }
    irq_restore(f);
}

u32 ndm_id(const struct ndm *m) { return m->id; }

/* (N6g.6b) its client's app, the API's (api2_call); its interrupts as an app's wait sees them (app.c's irq_due:
   raised on its PIC, or owed by its timer); and how long such a wait may sleep before its timer's next period */
struct app *ndm_app(const void *m) { return m ? ((const struct ndm *)m)->app : 0; }
void ndm_app_set(void *m, struct app *a)
{
    if (m) {
        ((struct ndm *)m)->app = a;
        ((struct ndm *)m)->was_app |= a != 0;
    }
}

int ndm_was_app(const struct ndm *m) { return m->was_app; }
void ndm_set_term(void *m, void *sess) { if (m) ((struct ndm *)m)->term = sess; }
void *ndm_term(const void *m) { return m ? ((const struct ndm *)m)->term : 0; }
u32 ndm_job_seq(const void *m) { return m && ((const struct ndm *)m)->job ? ((const struct ndm *)m)->job - 1 : 0; }
const char *ndm_prog(const void *m) { return m ? ((const struct ndm *)m)->name : ""; }
int ndm_on_dos_drives(const void *m) { return m && ((const struct ndm *)m)->vdos; }

static void pit_fine(struct ndm *m);
static int period_out(const struct ndm *m);
static u32 bios_tick(const struct ndm *m)       /* (N6g.6b) 0040:006C, from any thread (rd16's is its own's) */
{
    return m->mem ? m->mem[0x46C] | (u32)m->mem[0x46D] << 8 | (u32)m->mem[0x46E] << 16 | (u32)m->mem[0x46F] << 24 : 0;
}

/* (N6g.6b) Its app's other thread posted a DOS call (app.c): its thread out of the waits it may be in (its idle,
   its DOS's console wait; an app's waits end for it themselves). Interrupts off. */
void ndm_post_wake(void *mv)
{
    struct ndm *m = mv;
    thread_wake(&m->wq);
    thread_wake(&m->kq);
}

/* (N6g.6b) The count another thread of its app's reads: held at its period's end (1) while that period's interrupt
   is owed, raised and not yet taken, or not yet counted (its tick comes on its first thread's way back to its
   code), so that the BIOS's tick its handler adds is never behind it: DJGPP's uclock() there went back (67 times in
   a 486's 20,000 reads) where the count began a new period before the tick did. Else as its first thread's. */
static void pit_base(struct ndm *m);

static void thread_pit_fine(struct ndm *m)
{
    if (m->pit.at != timer_ticks()) {           /* (its first thread hasn't counted this kernel tick, being in a wait:
                                                   counted here, as turn() does, its periods owed it; the fine
                                                   measure is only that tick's, and ran back ~1000 counts a tick on
                                                   the 486 while its first thread sat in a JOIN) */
        u32 k = vpit_tick(&m->pit, timer_ticks());

        m->owed += k;
        if (k)
            m->tick_due = bios_tick(m) + k;
        pit_base(m);
    }
    if (m->owed || (m->pic.p[0].irr & 1) || period_out(m) || (s32)(bios_tick(m) - m->tick_due) < 0)
        vpit_hold(&m->pit);                     /* (... or taken and its handler not yet at its count) */
    else {
        pit_fine(m);
        if (vpit_wraps(&m->pit))                /* (2026-12-14: its period ended since the tick, which only its
                                                   first thread's read gives early: held, as before, here) */
            vpit_hold(&m->pit);
    }
}

/* (2026-12-14) Its first thread's read or latch of the count, after pit_fine: a period that ended since the kernel's
   tick counted the last is given now, its interrupt raised on its PIC at once (IRR, as a PIT's would be at the
   wrap), so the count read wraps and the BIOS's tick its handler counts follows as soon as its IF lets it: what
   the 2026-12-10 hold (the count at 1 to the tick's end) kept consistent for DJGPP's uclock, without the hold. */
static void pit_due(struct ndm *m)
{
    u32 d = vpit_due(&m->pit);

    if (!d)
        return;
    m->owed += d;
    if (m->app)
        m->tick_due = bios_tick(m) + d;
    if (m->owed && !(m->pic.p[0].irr & 1) && !(m->pic.p[0].isr & 1)) {
        m->owed--;
        vpic_raise(&m->pic, 0);
    }
}

/* (N6g.6b) In a GLOS wait of its app's first thread (app.c's app_sleep, app_thread_wait): its other threads' DOS
   calls, where its DOS has none open (a call of the first thread's own under way below a handler's wait is not
   one to go into). */
void ndm_serve_in_wait(void *mv)
{
    struct ndm *m = mv;

    if (m->app && !m->dos_depth)
        app_machine_turn(m->app, 2, dos_cur_psp(&m->dos));
}

/* (N6g.6b) A port of another thread of its app's: its PIT read only, as a system VM app's other threads have
   their app's (DJGPP's uclock: 43h's latch command, 40h; 61h's refresh bit), under its lock; any other port reads
   FFh and takes nothing, as an app's unknown ports, said once. */
u32 ndm_thread_port(void *mv, u32 port, int out, u32 v)
{
    struct ndm *m = mv;
    u32 f = irq_save(), r = 0xFF;

    if (!out && port == 0x40) {
        thread_pit_fine(m);
        r = vpit_read(&m->pit);
    } else if (out && port == 0x43 && !(v & 0xF0)) {
        thread_pit_fine(m);
        vpit_control(&m->pit, (u8)v);           /* (channel 0's latch: nothing changed of how it counts) */
    } else if (!out && port == 0x61) {
        m->p61 ^= 0x10;
        r = m->p61;
    } else if (!m->thr_port_said++) {
        kprintf("GLOS-NDOS thread-port id=%u %s port=%x (a thread of its app's: nothing there)\n", m->id,
                out ? "out" : "in", port);
    }
    irq_restore(f);
    return r;
}
/* (N6g.6b) Its timer's period ran out since its last tick (turn()'s vpit_tick, at a return to its code): due, though
   nothing has counted it yet: a wait in its app's first thread ends for it, or its time stands still meanwhile
   (a JOIN of a thread reading uclock() saw none pass) */
static int period_out(const struct ndm *m)
{
    return (s32)(timer_ticks() - m->pit.at) >= (s32)vpit_until(&m->pit);
}

int ndm_irq_pending(const void *mv)
{
    const struct ndm *m = mv;
    return vpic_pending(&m->pic) || m->owed || period_out(m);
}

u32 ndm_wait_slice(const void *mv)
{
    const struct ndm *m = mv;
    s32 t = (s32)vpit_until(&m->pit) - (s32)(timer_ticks() - m->pit.at);
    return t > 55 ? 55 : t > 0 ? (u32)t : 1;
}

/* (a viewer's copy against a machine's end: its window and frames go only when no copy is under way) */
static struct kmutex view_mx;

int ndm_frame(u32 id, u32 since, void *dst, u32 room, struct vga_state *st)
{
    struct ndm *m;
    u32 f, k, n, dirty = 0;
    int r = -1;

    kmutex_lock(&view_mx);
    f = irq_save();
    for (m = machines; m && m->id != id; m = m->next)
        ;
    irq_restore(f);
    if (!m || !m->mem || m->done || m->full || !gfx(m) || m->vga.st.kind == VGA_OTHER || room < m->vga.st.bytes) {
        kmutex_unlock(&view_mx);
        return -1;
    }
    n = (m->vga.st.bytes + 4095) >> 12;
    for (k = 0; k < n; k++) {                   /* (a pixel written: the CPU's dirty bit in its PTE, cleared here;
                                                   its next CR3 load starts its TLB afresh) */
        u32 lin = m->vga.st.base + (k << 12), pte = mm_space_get(m->space, lin);

        if (pte & 0x40) {
            dirty = 1;
            mm_space_set(m->space, lin, pte & ~0x40u);
        }
    }
    if (dirty || m->vga.st.changes != m->vga_seen) {
        m->vga_seen = m->vga.st.changes;
        m->vga_count++;
    }
    if (m->vga_count == since)
        r = (int)since;
    else {
        memcpy(dst, m->mem + m->vga.st.base, m->vga.st.bytes);  /* (no lock against its writes: a torn frame
                                                   is redrawn at the next change) */
        *st = m->vga.st;
        st->changes = m->vga_count;
        st->retrace = timer_ticks() % 15 * 65536 / 15;
        r = (int)m->vga_count;
    }
    kmutex_unlock(&view_mx);
    return r;
}

struct rm_state *ndm_rm(void *thread_ctx) { return thread_ctx ? &((struct ndm *)thread_ctx)->rmn : 0; }

/* ---- for the DPMI host (ndm.h; N6d): a machine's client runs on its thread */

struct dpmi_ctx *ndm_dpmi(void *thread_ctx) { return thread_ctx ? ((struct ndm *)thread_ctx)->dpmi : 0; }
int ndm_status_own(void *thread_ctx) { return thread_ctx && ((struct ndm *)thread_ctx)->full; }
struct xms *ndm_xms(void *m) { return m ? ((struct ndm *)m)->xms : 0; }     /* (12-25: DRAW CACHE's) */
/* (12-24) The machine has the PC's own FM chip (not soft FM), and at 388h, where its program reaches it: GLOS's answer
   for its ports is theirs as they are, so they are passed in its turns (cpu_io_fm) */
int ndm_fm_own(void *thread_ctx) { return thread_ctx && fm_owner == thread_ctx && midi_fm_port() == 0x388; }
void ndm_dpmi_set(void *thread_ctx, struct dpmi_ctx *c) { ((struct ndm *)thread_ctx)->dpmi = c; }
u8 *ndm_low(void *thread_ctx) { return thread_ctx ? ((struct ndm *)thread_ctx)->mem : 0; }
u16 ndm_psp(void *thread_ctx) { return (u16)dos_cur_psp(&((struct ndm *)thread_ctx)->dos); }
const struct dpmi_stub *ndm_stub(void) { return &bios_stub; }
static u32 idle_ticks(struct ndm *m);
static void real_close(struct ndm *m);
static void usb_close(struct ndm *m);

const struct vpic *ndm_pic(void *thread_ctx) { return &((struct ndm *)thread_ctx)->pic; }
u32 ndm_memory_kb(void *thread_ctx) { return ((struct ndm *)thread_ctx)->cap_kb; }

/* (2.33) SYS STAT's MEMORY: what the machines hold, KB: each one's first 640 KB, text screen and BIOS page, its
   video's and HMA's frames once taken, its XMS's and EMS's, a VESA picture kept while it is away, and its DPMI
   client's (but an app's: the apps' figure has that). */
u32 ndm_held_kb(void)
{
    u32 kb = 0, f = irq_save();
    const struct ndm *m;
    for (m = machines; m; m = m->next) {
        kb += LOW_PAGES * 4 + 32 + 4 + (m->aframe[0] ? 64 : 0) + (m->hframe[0] ? 32 : 0) + (m->hma[0] ? 64 : 0);
        kb += xms_held_kb(m->xms) + (m->ems ? (m->ems->total - m->ems->free) * 16 : 0) + m->vk_n * 4;
        if (m->dpmi && !m->app)
            kb += m->dpmi->frames * 4;
    }
    irq_restore(f);
    return kb;
}

/* (memory for DOS programs, the owner's of 2026-12-08: session.c's session_cap_kb) A machine's program's memory cap:
   its profile's memory, else by its kind, read from its file where its DOS finds it (or from its image, a
   program given whole). Found as the machine starts, then again at each EXEC while no DPMI client runs: a
   COMMAND.COM's machine (a plain program's: 64 MB) gives the program it starts that program's own; a DPMI
   client's children share its context, and its cap. */
struct m_kind {
    struct ndm *m;
    const char *path;
    const u8 *image;
    u32 len;
    int kind;
};

static long img_rd(void *ctx, unsigned long off, void *buf, unsigned long n)
{
    struct m_kind *q = ctx;

    if (off >= q->len)
        return 0;
    if (n > q->len - off)
        n = q->len - off;
    memcpy(buf, q->image + off, n);
    return (long)n;
}

static int m_kind_of(void *ctx)
{
    struct m_kind *q = ctx;
    char full[128];
    int d, k = -1;

    if (q->image) {
        unsigned char *buf = kmalloc(DOS_EXE_KIND_BUF);

        if (buf)
            k = dos_exe_glos_kind(img_rd, q, buf, DOS_EXE_KIND_BUF);
        kfree(buf);
    }
    else if (dos_resolve(&q->m->dos.cds, q->m->dos.cp, q->path, &d, full, sizeof full) == 0)
        k = vdos_file_kind(q->m->dos.vol[d], full);
    return q->kind = k < 0 ? 0 : k;
}

/* The name its profile is under: the line's first program's for a line GLOS's COMMAND.COM runs whole (a batch
   file's, 2026-12-10), else its program's own */
static const char *prof_name(const struct ndm *m) { return m->profile[0] ? m->profile : m->name; }

static u32 cap_of(struct ndm *m, const char *path, const u8 *image, u32 len, int *kind, const char *pn)
{
    const char *b = path;
    struct m_kind q;
    u32 i, cap;

    for (i = 0; path[i]; i++)
        if (path[i] == '\\' || path[i] == '/' || path[i] == ':')
            b = path + i + 1;
    if (pn && pn[0])
        b = pn;                                 /* (a profile not its program's own: prof_name) */
    q.m = m, q.path = path, q.image = image, q.len = len, q.kind = -1;
    cap = session_cap_kb(session_profile_memory_kb(b), m_kind_of, &q);
    *kind = q.kind;
    return cap;
}

/* INT 21h 4B00h from its program (DS:DX the file), with no DPMI client in it: the cap the program it starts is
   given (its XMS's from now; its EMS stays as the machine began). */
static void exec_cap(struct ndm *m, const struct dos_regs86 *r)
{
    char path[128];
    u32 lin = ((r->ds & 0xFFFFu) << 4) + (r->dx & 0xFFFFu), i, cap;
    int kind;

    for (i = 0; i < sizeof path - 1 && lin + i < LOW_END && m->mem[lin + i]; i++)
        path[i] = (char)m->mem[lin + i];
    path[i] = 0;
    if (!path[0])
        return;
    cap = cap_of(m, path, 0, 0, &kind, 0);
    if (kind != 1) {
        m->nonapp = 1;                          /* (a program it EXECs: the machine's no longer GLOS's own app's alone) */
        cnq_full("machine");                    /* (full speed before its first instruction: its TSC's rate; this
                                                   is inside the machine's INT 21h 4Bh trap: cnq_full may yield here,
                                                   bounded, if a switch is under way, GLOS's 12-29 review) */
    }
    if (cap != m->cap_kb) {
        m->cap_kb = cap;
        xms_cap(m->xms, cap);
        kprintf("GLOS-NDOS memory prog=%s cap_kb=%u kind=%d id=%u\n", path, cap, kind, m->id);
    }
    {
        /* (2026-12-20, the owner's choice: a child's profile applies) A program the machine's own COMMAND.COM starts
           (a batch file's game, run.py's RUN.BAT on the P3) gets its [program] screen = full as the machine's first
           program does (shsess.c): on the card from its start, at the machine's next safe point. In a window
           DOS-GL's games had no card and drew by its software renderer, slowly. */
        const char *b = path;
        char v[8];
        for (i = 0; path[i]; i++)
            if (path[i] == '\\' || path[i] == '/' || path[i] == ':')
                b = path + i + 1;
        if (!m->full && kcfg_profile_key(b, "screen", v, sizeof v) == 1 && !strcmp(v, "full")) {
            kprintf("GLOS-NDOS full prog=%s id=%u by its profile (a program the machine started)\n", b, m->id);
            m->sw_req = 2;                      /* (as ndm_full: full_enter at its next safe point) */
        }
    }
}

void ndm_int(struct trapframe *tf, u8 n, u32 next)
{
    tf->eip = next & 0xFFFF;
    reflect(machine(), tf, n);
}

void ndm_end_now(int code, const char *why) { end(machine(), code, why); }

u32 ndm_port_in(u32 port, u32 width) { return port_in(machine(), port & 0xFFFF, width); }
void ndm_port_out(u32 port, u32 v, u32 width) { port_out(machine(), port & 0xFFFF, v, width); }

/* The FPU's error (IRQ 13, CR0.NE clear) while its thread ran: its own line 13, the latch cleared as the BIOS's
   handler would (the PC's interrupt, on its thread: v86.c's line handler; N6d). */
void ndm_fpu_irq(void)
{
    struct ndm *m = machine();

    outb(0xF0, 0);
    vpic_raise(&m->pic, 13);
    thread_wake(&m->wq);
}

void ndm_idle(void)
{
    struct ndm *m = machine();

    if (!vpic_pending(&m->pic) && !m->owed && !cmdcom_host_pending(&m->ch))
        thread_wait(waitq_named(&m->wq, "machine"), timer_ticks() + idle_ticks(m));
    if (m->sw_req)
        screen_req(m);
}

int ndm_screen_fault(u32 lin, u32 err)
{
    struct ndm *m = machine();

    if (!m->screen || !m->line || !(err & 2) || lin < TEXT_BASE || lin >= TEXT_END)
        return 0;
    take_screen(m);                             /* (the write is made again) */
    return 1;
}

static void ms_input(struct ndm *m, s32 dx, s32 dy, u32 buttons);

u32 ndm_unread(struct ndm *m, u8 *buf, u32 room)
{
    u32 n = 0, f = irq_save(), k;

    for (k = m->dos.ktail; k != m->dos.khead && n < room; k++) {
        u32 key = m->dos.keys[k % (sizeof m->dos.keys / sizeof m->dos.keys[0])];

        if (key & 0xFF)                         /* (a character's: an arrow or a function key has none) */
            buf[n++] = (u8)key;
    }
    m->dos.ktail = m->dos.khead;
    irq_restore(f);
    return n;
}

/* What the machines play (GLOS's mixer, in its card's interrupt: mixer.c's fill), each machine's into acc. */
void ndm_mix(s32 *acc, u32 frames, u32 rate)
{
    static s32 one[512 * 2];
    struct ndm *m;
    u32 i, n = frames > 512 ? 512 : frames;

    for (m = machines; m; m = m->next) {
        if (!m->sb_on || m->away || !vsb_playing(&m->sb))
            continue;                           /* (switched away from: paused, silent: the owner's, N6f) */
        memset(one, 0, n * 2 * sizeof one[0]);
        if (!vsb_mix(&m->sb, one, n, rate))
            continue;
        for (i = 0; i < n * 2; i++)
            acc[i] += one[i];
    }
}

int ndm_focus(u32 id)
{
    u32 f = irq_save();
    struct ndm *m;

    for (m = machines; m && m->id != id; m = m->next)
        ;
    if (m || !id)
        focus = m;
    irq_restore(f);
    return m || !id ? 0 : -1;
}

int ndm_mouse(u32 id, int dx, int dy, unsigned buttons)
{
    u32 f = irq_save();
    struct ndm *m;

    for (m = machines; m && m->id != id; m = m->next)
        ;
    if (m) {
        ms_input(m, dx, dy, buttons);
        thread_wake(&m->wq);
    }
    irq_restore(f);
    return m ? 0 : -1;
}

/* (2.40, Desktop 12-19) The machines whose program can't be asked "may we end?" (not an app, nor one once), not
   ending: "NAME ID" a line each, for glos reboot/restart/exit --check's "running: NAME in machine ID" (a program the
   desktop or an app started has no job number: ndm_jobs doesn't list it). */
u32 ndm_dos_list(char *buf, u32 room)
{
    u32 n = 0, f = irq_save();
    struct ndm *m;

    for (m = machines; m && n + sizeof m->name + 16 < room; m = m->next)
        if (!m->done && !m->stop && !m->app && !m->was_app)
            n += (u32)ksnprintf(buf + n, room - n, "%s %u\n", m->name, m->id);
    irq_restore(f);
    return n;
}

u32 ndm_list(char *buf, u32 room)
{
    u32 n = 0, f = irq_save();
    struct ndm *m;

    for (m = machines; m && n + 128 < room; m = m->next)        /* (and its clock, screen and PIC: a stuck one's
                                                   state at a glance) */
    {
        const struct trapframe *t = m->t ? (const struct trapframe *)(m->t->esp0 - sizeof *t) : 0;
        /* (2026-12-20) A protected-mode client's frame from ring 3 has no V86 segments: 16 bytes higher. Its
           whole EIP said ("pm"): QDOSDGL's spin in a windowed machine read at=00b7:00b7 from the wrong place. */
        int pm = t && !(t->eflags & 0x20000);
        if (pm)
            t = (const struct trapframe *)(m->t->esp0 - sizeof *t + 16);

        n += (u32)ksnprintf(buf + n, room - n, pm ? "%u %s %s ticks=%u full=%u away=%u irr=%02x isr=%02x imr=%02x "
                            "owed=%u at=%04x:%08x pm fl=%05x sw=%u\n" : "%u %s %s ticks=%u full=%u away=%u irr=%02x "
                            "isr=%02x imr=%02x owed=%u at=%04x:%04x fl=%05x sw=%u\n", m->id, m->name,
                            m->stop ? "ending" : "running",
                            m->mem ? (u32)(m->mem[0x46C] | m->mem[0x46D] << 8 | m->mem[0x46E] << 16) : 0, m->full,
                            m->away, m->pic.p[0].irr, m->pic.p[0].isr, m->pic.p[0].imr, m->owed,
                            t ? t->cs & 0xFFFF : 0, t ? (pm ? t->eip : t->eip & 0xFFFF) : 0,
                            t ? t->eflags & 0xFFFFF : 0, m->sw_req);
    }
    irq_restore(f);
    return n;
}

/* (N6g.6b) Its app's other thread's exit(): the machine ends with that code, as a system VM app's program does. */
int ndm_kill_code(u32 id, u8 code)
{
    u32 f = irq_save();
    struct ndm *m;

    for (m = machines; m && m->id != id; m = m->next)
        ;
    if (m)
        m->stop_code = 0x100 | code;
    irq_restore(f);
    return ndm_kill(id);
}

int ndm_stopping(const void *mv)
{
    const struct ndm *m = mv;
    return m && m->stop;
}

int ndm_kill(u32 id)
{
    u32 f = irq_save();
    struct ndm *m;

    for (m = machines; m && m->id != id; m = m->next)
        ;
    if (m) {
        kprintf("GLOS-NDOS kill id=%u prog=%s\n", m->id, m->name);
        m->stop = 1;
        thread_wake(&m->kq);
        thread_wake(&m->pq);                    /* (switched away from: it ends from there, N6f.2) */
    }
    irq_restore(f);
    return m ? 0 : -1;
}

/* (N6g.5) The shell started it for a line: the job number glos ps shows it by and glos kill N ends it by (the
   system VM's jobs' own count), and the line. */
void ndm_job(struct ndm *m, u32 seq, const char *line)
{
    u32 f = irq_save(), i;

    m->job = seq + 1;                           /* (stored one up: 0 none) */
    for (i = 0; line[i] && i < sizeof m->job_line - 1; i++)
        m->job_line[i] = line[i] < ' ' ? ' ' : line[i];
    m->job_line[i] = 0;
    irq_restore(f);
}

/* glos kill N where N is a machine's: 0, -1 no such running */
int ndm_kill_job(u32 seq)
{
    u32 f = irq_save(), id = 0;
    struct ndm *m;

    for (m = machines; m; m = m->next)
        if (m->job == seq + 1 && !m->done)
            id = m->id;
    irq_restore(f);
    return id ? ndm_kill(id) : -1;
}

/* glos ps: "job N running machine[ killing] LINE" for each machine with a job number, as agent_ps's lines; one
   whose program is an app (N6g.6b) "job N running app[ killing] LINE", as the system VM's apps are listed (the
   suites' settle waits out every job but apps': an app in a machine runs till it is closed) */
u32 ndm_jobs(char *buf, u32 room)
{
    u32 n = 0, f = irq_save();
    struct ndm *m;

    for (m = machines; m && n + sizeof m->job_line + 48 < room; m = m->next)
        if (m->job && !m->done)
            n += (u32)ksnprintf(buf + n, room - n, "job %u running %s%s %s\n", m->job - 1,
                                m->app ? "app" : "machine", m->stop ? " killing" : "", m->job_line);
    irq_restore(f);
    return n;
}

/* (#89, 2026-12-13) GLOS leaving (glos exit, restart): a machine stopped (its app killed by the exit) or ending by
   itself whose thread hasn't finished its end yet: its lent WC range, its VDS locks, its app's end and GLOS-APP end are given back
   there, and GLOS left before them (APITEST machine's held range; THRTEST spin's app's end line, the gate's thrm on
   the 486). 1 while one is still ending and ENDING_WAIT hasn't passed since the first look; then each left said, 0. */
#define ENDING_WAIT (2u * 1024u)                /* (two seconds of the timer's) */

int ndm_ending_wait(void)
{
    static u32 since;
    u32 f = irq_save(), n = 0;
    struct ndm *m;

    for (m = machines; m; m = m->next)
        n += (m->stop || m->ending) && !m->done;
    irq_restore(f);
    if (!n) {
        since = 0;
        return 0;
    }
    if (!since)
        since = timer_ticks() | 1;
    if (timer_ticks() - since < ENDING_WAIT)
        return 1;
    f = irq_save();
    for (m = machines; m; m = m->next)
        if ((m->stop || m->ending) && !m->done)
            kprintf("GLOS-NDOS leave-unended id=%u prog=%s (its end not done in %u ms: GLOS leaves)\n", m->id, m->name,
                    ENDING_WAIT * 1000u / 1024u);
    irq_restore(f);
    since = 0;
    return 0;
}

/* (power management, the owner's 2026-12-24) A machine runs a program not GLOS's own app's, job or not (a shell's
   or a Terminal's DOS program has none): power.c's deep idle waits for its end. */
int ndm_dos_busy(void)
{
    u32 f = irq_save();
    struct ndm *m;

    for (m = machines; m && !(m->nonapp && !m->done); m = m->next)
        ;
    irq_restore(f);
    return m != 0;
}

/* A machine with a job number runs (glos reboot is refused, as for the system VM's jobs: agent_busy) */
int ndm_busy(void)
{
    u32 f = irq_save();
    struct ndm *m;

    for (m = machines; m && !(m->job && !m->done); m = m->next)
        ;
    irq_restore(f);
    return m != 0;
}

/* (N6g.5, glos gdb) A thread is a machine's: 1, and its DPMI client's context (0: none yet) in *ctx; 0 if not. */
int ndm_thread_dpmi(const struct thread *t, struct dpmi_ctx **ctx)
{
    u32 f = irq_save();
    struct ndm *m;

    for (m = machines; m && m->t != t; m = m->next)
        ;
    if (ctx)
        *ctx = m ? m->dpmi : 0;
    irq_restore(f);
    return m != 0;
}

/* ... that machine is ending (or gone): its stopped program let go */
int ndm_thread_ending(const struct thread *t)
{
    u32 f = irq_save();
    struct ndm *m;

    for (m = machines; m && m->t != t; m = m->next)
        ;
    irq_restore(f);
    return !m || m->stop || m->done;
}

/* (N6g.5) `glos kill` with no number while the system VM runs no job (every program in a machine by default): the
   one machine running, killed. 0; -1 none runs; -2 several do (glos kill can't say which: glos ndos kill N). */
int ndm_kill_one(void)
{
    u32 f = irq_save(), n = 0, id = 0;
    struct ndm *m;

    for (m = machines; m; m = m->next)
        if (!m->stop && !m->done)
            n++, id = m->id;
    irq_restore(f);
    if (n != 1)
        return n ? -2 : -1;
    return ndm_kill(id);
}

/* ---- its end: every file it left open closed (that may write, so with interrupts on), its memory freed */

static void end(struct ndm *m, int code, const char *why)
{
    m->ending = 1;
    kprintf("GLOS-NDOS end prog=%s code=%d why=%s unanswered=%u lost=%u id=%u sb_irqs=%u status_traps=%u\n", m->name,
            code, why, m->unanswered, m->lost, m->id, m->sb_irqs, m->status_traps);
    gdbp_thread_end(current, 0);                /* (N6g.5: glos gdb's program in this machine has gone; 0, as the
                                                   system VM's says it: session.c) */
    listed(m, 0);
    if (fm_owner == m) {                        /* (N6g.5: the FM chip and the MPU-401 GLOS's MIDI's again) */
        fm_owner = 0;
        if (current->ctx == m)
            cpu_io_fm(0);                       /* (12-24: its ports trapped again) */
        midi_unlend(MIDI_FM);
    }
    if (mpu_owner == m) {
        mpu_owner = 0;
        midi_unlend(MIDI_MPU);
    }
    if (m->app) {                               /* (N6g.6b) its client's app first, while its context is there:
                                                   its windows, handles, jobs, sockets (app_machine_gone) */
        u32 fl = irq_save();
        sti();
        app_machine_gone(m->app);
        cli();                                  /* (irq_restore turns them on only: off, as they came) */
        irq_restore(fl);
    }
    dpmi_machine_end();                         /* (its DPMI client's context, if it has one: N6d) */
    sti();
    if (m->full)
        full_give(m);                           /* (the desktop back; its own frames in its space again, before
                                                   the space goes: the card's pages are no frames of its) */
    if (m->mouse_on) {                          /* (N6g.5: a foreground machine's, its reset's) */
        vkbc_vmouse(0);
        m->mouse_on = 0;
    }
    vga_saved_free(&m->vs);                     /* (switched away from: the card's state it kept, N6f.2) */
    vesa_free(m);
    dos_m_close(&m->dos);
    real_close(m);                              /* (U9: the PC's port given back) */
    lpt_owner_gone(m, LPT_ANY);                 /* (a printer port its printing held) */
    usb_close(m);                               /* (... or its USB adapter's line) */
    vds_stop(m);                                /* (regions a card may still reach kept from the free pool: VDS) */
    if (m->ch.at)
        cmdcom_host_gone(&m->ch);               /* (its COMMAND.COMs' sessions, and what they owed: N6g.3) */
    if (m->pre) {
        m->ch.pre = 0;
        kfree(m->pre);                          /* (N6g.4: its AUTOEXECs' lines) */
        m->pre = 0;
    }
    if (m->learn_prog[0])                       /* (its code kept its interrupts off: stuck_watch) */
        session_learn_direct(m->learn_prog, prof_name(m));
    cli();
    fpu_drop(current);                          /* (its FPU state goes with its thread) */
    dpmi_native_leave();                        /* (the kernel's space, before its own goes) */
    extended_end(m);                            /* (its XMS's blocks, its EMS's pages, its HMA: N6d) */
    if (m->screen && m->mem && gfx(m))
        m->last_cols = 0;                       /* (a graphics mode's: no text screen to send last, N6e) */
    else if (m->screen && m->mem) {             /* (its screen kept for its reader's last send) */
        m->last_cols = v_cols(m), m->last_rows = v_rows(m), m->last_h = m->mem[0x485] ? m->mem[0x485] : 16;
        m->last_cx = m->mem[0x450], m->last_cy = m->mem[0x451];
        m->last_cursor = !(m->mem[0x461] & 0x20);
        memcpy(m->last, m->mem + TEXT_BASE, m->last_cols * m->last_rows * 2);
    }
    if (m->away)                                /* (2026-12-18: a Radeon's CP it left, off if still its) */
        display_radeon_leave(1, 0, m->cp_mark);
    agp_put_back(m, 1);                         /* (N6g.6c: a machine ended while away: its AGP given back) */
    cache_end(m);                               /* (N6g.6c: its DOS-GL rings write-back again, before its frames go) */
    kmutex_lock(&view_mx);                      /* (its viewer's copy done first: ndm_frame, N6e) */
    slot_free(m);
    mm_space_free_low(m->space);
    m->space = 0;
    kmutex_unlock(&view_mx);
    m->code = code;
    m->done = 1;
    if (m->gone)
        kfree(m);
    else if (m->kick)
        m->kick(m->kick_ctx);
    thread_exit();
}

/* ---- INT n: GLOS's own DOS (kernel/ndos/dos21.c); a little of the BIOS's (NS3 is the rest) */

static void unanswered(struct ndm *m, struct trapframe *tf, u32 n)
{
    if (m->unanswered++ < 20)
        kprintf("GLOS-NDOS unanswered int=%02x ax=%04x prog=%s\n", n, tf->eax & 0xFFFF, m->name);
}

#define LO16(x, v) ((x) = ((x) & 0xFFFF0000u) | ((v) & 0xFFFF))

static void to_regs(const struct trapframe *tf, struct dos_regs86 *r)
{
    r->ax = tf->eax & 0xFFFF, r->bx = tf->ebx & 0xFFFF, r->cx = tf->ecx & 0xFFFF, r->dx = tf->edx & 0xFFFF;
    r->si = tf->esi & 0xFFFF, r->di = tf->edi & 0xFFFF, r->bp = tf->ebp & 0xFFFF;
    r->ds = tf->v86_ds & 0xFFFF, r->es = tf->v86_es & 0xFFFF;
    r->cs = tf->cs & 0xFFFF, r->ip = tf->eip & 0xFFFF, r->ss = tf->ss & 0xFFFF, r->sp = tf->esp & 0xFFFF;
    r->flags = tf->eflags & 0xFFFF;
}

static void from_regs(struct trapframe *tf, const struct dos_regs86 *r)
{
    LO16(tf->eax, r->ax), LO16(tf->ebx, r->bx), LO16(tf->ecx, r->cx), LO16(tf->edx, r->dx);
    LO16(tf->esi, r->si), LO16(tf->edi, r->di), LO16(tf->ebp, r->bp);
    tf->v86_ds = r->ds & 0xFFFF, tf->v86_es = r->es & 0xFFFF;
    tf->cs = r->cs & 0xFFFF, tf->eip = r->ip & 0xFFFF, tf->ss = r->ss & 0xFFFF;
    LO16(tf->esp, r->sp);
    tf->eflags = (tf->eflags & ~0x0FD5u) | (r->flags & 0x0FD5u);
}

static void dos(struct ndm *m, struct trapframe *tf, u32 n)
{
    struct dos_regs86 r;
    u32 ah = (tf->eax >> 8) & 0xFF;
    int res;

    if (m->dpmi && n == 0x21 && (ah == 0x4C || ah == 0x00))
        dpmi_dos_exit(tf, (u8)n, tf->eip & 0xFFFF);     /* its DPMI client's program ending (may not come back) */
    if (m->dpmi && n == 0x21 && ah == 0x31)
        dpmi_tsr_seen();
    to_regs(tf, &r);
    sti();                                      /* (its disk's I/O: from this thread, or the VM thread's work it
                                                   waits for: vdos.c, ndcmd.c) */
    if (m->vdos)
        vdos_machine_all(&m->dos);              /* (the system VM's drives as they are now: N6a, N6g.2) */
    if (n == 0x21 && ah == 0x4B && (tf->eax & 0xFF) == 0x00 && !m->dpmi)
        exec_cap(m, &r);                        /* (the program it starts: its memory's cap) */
    m->dos_depth++;
    res = n == 0x20 ? dos20(&m->dos, &r) : dos21(&m->dos, &r);
    m->dos_depth--;
    cli();
    if (res == DOS21_GONE)
        end(m, 255, "gone");
    if (res == DOS21_CTRLC) {
        if (m->dpmi && is_stub(0x23) && !m->dpmi->ending) {
            /* A DPMI program's, its real-mode vector still DOS's: INT 23h up to its protected-mode handler, or
               ignored where it has none (deliver.c's dpmi_passup); back at GLOS's ARPL, the call made again
               (ctrl_c_back), as vdos.c's VC23 for the system VM. */
            m->c23 = r;
            from_regs(tf, &r);
            m->c23_sp = (tf->esp + 4) & 0xFFFF;     /* (never a RETF's: nothing of GLOS's on its stack) */
            tf->cs = C23_SEG;
            if (dpmi_passup(tf, 0x23, C23_OFF))
                return;
            r = m->c23;
            from_regs(tf, &r);
        }
        if (is_stub(0x23)) {                    /* (no handler of the program's: it ends, as DOS's own does) */
            if (dos_ctrl_c_end(&m->dos, &r) == DOS21_END)
                end(m, (int)(m->dos.exit_code & 0xFF), "ctrl-c");
            from_regs(tf, &r);
            return;
        }
        /* Its INT 23h, with the registers as the call came in, returning to GLOS by an ARPL of its own. */
        m->c23 = r;
        from_regs(tf, &r);
        m->c23_sp = tf->esp & 0xFFFF;
        push16(tf, (tf->eflags & 0xFFFF & ~EFL_IF) | (vif_of(m, tf) ? EFL_IF : 0));
        push16(tf, C23_SEG);
        push16(tf, C23_OFF);
        tf->eip = rd16(0x23 * 4);
        tf->cs = rd16(0x23 * 4 + 2);
        return;
    }
    if (res == DOS21_END)
        end(m, (int)(m->dos.exit_code & 0xFF), n == 0x20 ? "int20" : ah == 0x4C ? "int21-4c" : ah == 0x31 ? "tsr"
                                                                                             : "int21-00");
    if (res == DOS21_UNANSWERED)
        unanswered(m, tf, n);
    if (res == DOS21_SWITCH)
        vif_set(m, tf, 1);
    from_regs(tf, &r);
}

/* Back from the program's INT 23h: by IRET, or RETF with CF clear, the call made again; by RETF with CF set, the
   program ends. */
static void ctrl_c_back(struct ndm *m, struct trapframe *tf)
{
    struct dos_regs86 r;
    u32 sp = tf->esp & 0xFFFF;

    if (sp == ((m->c23_sp - 2) & 0xFFFF) && (pop16(tf) & EFL_CF)) {
        to_regs(tf, &r);
        if (dos_ctrl_c_end(&m->dos, &r) == DOS21_END)
            end(m, (int)(m->dos.exit_code & 0xFF), "ctrl-c");
        from_regs(tf, &r);
        return;
    }
    r = m->c23;
    from_regs(tf, &r);
    dos(m, tf, 0x21);
}

/* INT 16h: the keys dos_type puts in (dos21.c's ring). */
static void keyboard(struct ndm *m, struct trapframe *tf)
{
    u32 ah = (tf->eax >> 8) & 0xFF;
    int k;

    switch (ah) {
    case 0x00:
    case 0x10:
        sti();
        k = dos_key_get(&m->dos);
        cli();
        if (k < 0)
            end(m, 255, "gone");
        LO16(tf->eax, (u32)k);
        return;
    case 0x01:
    case 0x11:
        if ((k = dos_key_peek(&m->dos)) < 0) {
            u32 now = timer_ticks();

            tf->eflags |= EFL_ZF;               /* (none; its time slice given up when it polls hard: KB_POLLS empty
                                                   answers within one of the timer's ticks, a program idling on INT 16h
                                                   AH=1. Not at each look: a game's few looks a frame each slept to the
                                                   next tick, ~2.5 ms a frame, most of Fifth Wheel's 13-17% in a machine
                                                   on bench A, #86, 2026-12-13) */
            if (now != m->kb_poll_tick)
                m->kb_poll_tick = now, m->kb_polls = 0;
            if (++m->kb_polls >= KB_POLLS) {
                sti();
                thread_sleep_until(now + 1);
                cli();
            }
        } else {
            m->kb_polls = 0;                    /* (a key: the count begins again, GLOS's review) */
            tf->eflags &= ~EFL_ZF;
            LO16(tf->eax, (u32)k);
        }
        return;
    case 0x02:                                  /* the shift flags (0040:0017h: the PC's keyboard's while it has
                                                   the screen, N6f; none held otherwise) */
        tf->eax = (tf->eax & 0xFFFFFF00u) | (m->full ? m->mem[0x417] : 0);
        return;
    case 0x12:
        tf->eax &= 0xFFFF0000u;
        return;
    case 0x05:
        tf->eax = (tf->eax & 0xFFFFFF00u) | (u32)dos_key_push(&m->dos, tf->ecx & 0xFFFF);
        return;
    case 0x03:
        return;
    }
    unanswered(m, tf, 0x16);
}

static void com_reg_out(struct ndm *m, int k, unsigned reg, u8 v);
static u8 com_reg_in(struct ndm *m, int k, unsigned reg);
static void com_tick(struct ndm *m);

/* INT 14h's waits (U9): until the port's LSR or MSR has all of `want`, or the port's time-out (BDA 40:7Ch on, in
   seconds as near as the BIOS's loops come; 1 if 0) has gone; its time slice given up meanwhile. */
static int com_wait(struct ndm *m, int k, unsigned reg, u8 want)
{
    u32 until = timer_ticks() + 1024u * (m->mem[0x47C + k] ? m->mem[0x47C + k] : 1u);
    while ((com_reg_in(m, k, reg) & want) != want) {
        if ((s32)(timer_ticks() - until) >= 0)
            return 0;
        if (m->stop)
            end(m, m->stop_code ? m->stop_code & 0xFF : 255, "stopped");
        sti();
        thread_sleep_until(timer_ticks() + 1);
        cli();
        com_tick(m);                            /* (every port's clock: the other end of a cable sends meanwhile,
                                                   as turn() has them run between the program's instructions) */
    }
    return 1;
}

/* INT 14h, the BIOS's serial calls (U9), on the machine's own ports (DX 0-3: COM1-COM4): 00h sets the speed and
   frame from AL as the PC BIOS's table has them, 01h sends AL (DTR and RTS raised, DSR and CTS waited for, then
   the transmitter), 02h receives (DTR raised, DSR waited for, then a byte), 03h the line and modem status; AH the
   line status, bit 7 a time-out. */
static void serial_int(struct ndm *m, struct trapframe *tf)
{
    static const u16 div[8] = {1047, 768, 384, 192, 96, 48, 24, 12};      /* 110 to 9600 baud */
    u32 ah = (tf->eax >> 8) & 0xFF, al = tf->eax & 0xFF, k = tf->edx & 0xFFFF;
    u8 lsr;

    if (k > 3) {
        tf->eax = (tf->eax & 0xFFFF00FFu) | 0x8000u;
        return;
    }
    switch (ah) {
    case 0x00:
        com_reg_out(m, (int)k, 3, 0x80);
        com_reg_out(m, (int)k, 0, (u8)div[al >> 5]);
        com_reg_out(m, (int)k, 1, (u8)(div[al >> 5] >> 8));
        com_reg_out(m, (int)k, 3, (u8)((al & 0x07) | ((al & 0x08) ? ((al & 0x10) ? 0x18 : 0x08) : 0)));
        LO16(tf->eax, (u32)com_reg_in(m, (int)k, 5) << 8 | com_reg_in(m, (int)k, 6));     /* (then the status) */
        return;
    case 0x03:
        LO16(tf->eax, (u32)com_reg_in(m, (int)k, 5) << 8 | com_reg_in(m, (int)k, 6));
        return;
    case 0x01:
        com_reg_out(m, (int)k, 4, (u8)(com_reg_in(m, (int)k, 4) | 0x03));
        if (!com_wait(m, (int)k, 6, 0x30) || !com_wait(m, (int)k, 5, 0x20)) {
            tf->eax = (tf->eax & 0xFFFF00FFu) | (u32)(com_reg_in(m, (int)k, 5) | 0x80) << 8;
            return;
        }
        com_reg_out(m, (int)k, 0, (u8)al);
        tf->eax = (tf->eax & 0xFFFF00FFu) | (u32)com_reg_in(m, (int)k, 5) << 8;
        return;
    case 0x02:
        com_reg_out(m, (int)k, 4, (u8)(com_reg_in(m, (int)k, 4) | 0x01));
        if (!com_wait(m, (int)k, 6, 0x20) || !com_wait(m, (int)k, 5, 0x01)) {
            tf->eax = (tf->eax & 0xFFFF00FFu) | (u32)((com_reg_in(m, (int)k, 5) & 0x1E) | 0x80) << 8;
            return;
        }
        lsr = com_reg_in(m, (int)k, 5);
        LO16(tf->eax, (u32)(lsr & 0x1E) << 8 | com_reg_in(m, (int)k, 0));
        return;
    }
    unanswered(m, tf, 0x14);
}

/* (2026-12-11) INT 17h, the BIOS's printer calls, on the PC's own ports through kernel/drv/lpt.c (DX 0-2: LPT1-LPT3):
   00h prints AL, 01h starts the printer (INIT), 02h its state; AH back the state as the BIOS gives it, 01h (a
   time-out) where the byte couldn't go. Each byte waits as long as the machine's BIOS data area says (40:78h, in
   seconds; 20 if nought), with interrupts on: the machine's own thread waits, nobody else. No such port: 01h. */
static void printer_int(struct ndm *m, struct trapframe *tf)
{
    u32 ah = (tf->eax >> 8) & 0xFF, k = tf->edx & 0xFFFF, n = k + 1, did = 0;
    u8 c = (u8)(tf->eax & 0xFF), st;
    int r = LPT_OK;

    if (ah > 2) {
        unanswered(m, tf, 0x17);
        return;
    }
    if (k > 2 || !lpt_base(n)) {
        tf->eax = (tf->eax & 0xFFFF00FFu) | 0x0100u;
        return;
    }
    sti();
    if (ah == 0)
        r = lpt_write(n, m, 0, &c, 1, &did, 1000u * (m->mem[0x478 + k] ? m->mem[0x478 + k] : 20u));
                                                /* (the machine the owner, as for its DOS's PRN: m->dos.ctx) */
    else if (ah == 1)
        r = lpt_init(n);
    cli();
    st = lpt_status(n);
    if (r != LPT_OK && !(st & 0x29))           /* (the reason, where the state doesn't say it: a time-out) */
        st |= 0x01;
    tf->eax = (tf->eax & 0xFFFF00FFu) | (u32)st << 8;
}

/* INT 08h's end in GLOS's own handler: the BIOS's tick count, then INT 1Ch if the program has one. */
static void timer_int(struct ndm *m, struct trapframe *tf)
{
    u32 t = rd16(0x46C) | rd16(0x46E) << 16;

    if (++t >= 0x1800B0u) {
        t = 0;
        wr8(0x470, 1);
    }
    wr16(0x46C, t & 0xFFFF);
    wr16(0x46E, t >> 16);
    vpic_write(&m->pic, 0x20, 0x20);            /* (the BIOS's EOI: its IRQ 0 may come again) */
    if (m->dpmi && dpmi_passup(tf, 0x1C, tf->eip & 0xFFFF))
        return;                                 /* (its DPMI client's handler first: N6d) */
    if (!is_stub(0x1C))
        reflect(m, tf, 0x1C);
}


static void clock_int(struct ndm *m, struct trapframe *tf)
{
    if (((tf->eax >> 8) & 0xFF) == 0xB1) {      /* (the PCI BIOS, N6g.2) */
        pci_bios(m, tf);
        return;
    }
    if (((tf->eax >> 8) & 0xFF) == 0x00) {      /* ticks since midnight: the BDA's, which its IRQ 0 counts (bda()
                                                   set it from the clock; until 2026-12-02 the clock's seconds
                                                   made into ticks here, a second's steps: PCILIST TIME read 0 ms) */
        LO16(tf->ecx, rd16(0x46E));
        LO16(tf->edx, rd16(0x46C));
        tf->eax = (tf->eax & 0xFFFFFF00u) | m->mem[0x470];
        m->mem[0x470] = 0;                      /* (midnight passed: said once, as the BIOS says it) */
        return;
    }
    if (((tf->eax >> 8) & 0xFF) == 0x02) {      /* the RTC's time, BCD (N6b: the PC's clock, as its ports read it) */
        LO16(tf->ecx, (u32)rtc_read(0x04) << 8 | rtc_read(0x02));
        LO16(tf->edx, (u32)rtc_read(0x00) << 8);
        tf->eflags &= ~EFL_CF;
        return;
    }
    if (((tf->eax >> 8) & 0xFF) == 0x04) {      /* ... and its date: the century (32h), the year, month, day */
        u8 c = rtc_read(0x32);

        LO16(tf->ecx, (u32)(c == 0x19 || c == 0x20 || c == 0x21 ? c : 0x20) << 8 | rtc_read(0x09));
        LO16(tf->edx, (u32)rtc_read(0x08) << 8 | rtc_read(0x07));
        tf->eflags &= ~EFL_CF;
        return;
    }
    unanswered(m, tf, 0x1A);
}

static void answer_(struct ndm *m, struct trapframe *tf, u32 n);

/* (glos pmc prof, #86) each service call of its stub's (INT n answered here) by vector and AH, with its cycles: what
   a machine's program pays for its DOS's and BIOS's calls beside the system VM's */
static void answer(struct ndm *m, struct trapframe *tf, u32 n)
{
    u64 t;
    u32 ah = (tf->eax >> 8) & 0xFF;

    if (!prof_on) {
        answer_(m, tf, n);
        return;
    }
    t = prof_tsc();
    answer_(m, tf, n);
    prof_int_add(n, ah, prof_tsc() - t);
}

static void answer_(struct ndm *m, struct trapframe *tf, u32 n)
{
    char c;

    if (n == 0x20 || n == 0x21)
        dos(m, tf, n);
    else if (n == 0x16)
        keyboard(m, tf);
    else if (n == 0x29) {
        c = (char)(tf->eax & 0xFF);             /* (DOS's fast console output) */
        v_out(m, &c, 1);
    } else if (n == 0x33) {
        mouse(m, tf);
    } else if (n == 0x09) {                     /* (the BIOS's keyboard handler: the byte taken, the IRQ ended; the
                                                   key is in GLOS's DOS's ring already, for INT 16h) */
        if (m->kb.full)
            kb_data(m);
        vpic_write(&m->pic, 0x20, 0x20);
    } else if (n == 0x08)
        timer_int(m, tf);
    else if (n == 0x1C)
        ;                                       /* (the BIOS's own: nothing) */
    else if (n == 0x23) {                       /* (DOS's own Ctrl-C handler, called or chained to: the end) */
        struct dos_regs86 r;

        to_regs(tf, &r);
        if (dos_ctrl_c_end(&m->dos, &r) == DOS21_END)
            end(m, (int)(m->dos.exit_code & 0xFF), "ctrl-c");
        from_regs(tf, &r);
    } else if (n == 0x24)
        tf->eax = (tf->eax & 0xFFFFFF00u) | 3;  /* (a critical error: fail) */
    else if (n == 0x75) {                       /* (the BIOS's FPU error handler, IRQ 13: both PICs' EOI, then
                                                   INT 02h, where old runtimes look for FPU errors; N6d) */
        vpic_write(&m->pic, 0xA0, 0x20);
        vpic_write(&m->pic, 0x20, 0x20);
        if (!is_stub(0x02))
            reflect(m, tf, 0x02);
    } else if (n == 0x02)
        ;                                       /* (the NMI's: nothing of the BIOS's to do) */
    else if (n == 0x10)
        video(m, tf);
    else if (n == 0x1A)
        clock_int(m, tf);
    else if (n == 0x14)
        serial_int(m, tf);
    else if (n == 0x17)                         /* (2026-12-11) the printer */
        printer_int(m, tf);
    else if (n == 0x12)                         /* (the base memory's KB, the BDA's: MS-DOS 7.1's MEM sizes the
                                                   conventional memory by it; unanswered, its AX was left and MEM
                                                   said 25,088K, 2026-12-02) */
        LO16(tf->eax, m->mem[0x413] | (u32)m->mem[0x414] << 8);
    else if (n == 0x2F && (tf->eax & 0xFFFF) == 0x1687)
        dpmi_1687(tf);                          /* (the DPMI host, its entry in its BIOS page: N6d) */
    else if (n == 0x2F && (tf->eax & 0xFFFF) == 0x4300 && m->xms)
        tf->eax = (tf->eax & 0xFFFFFF00u) | 0x80;   /* (its XMS: N6d) */
    else if (n == 0x2F && (tf->eax & 0xFFFF) == 0x4310 && m->xms) {
        tf->v86_es = NDM_BIOS_SEG;
        LO16(tf->ebx, BIOS_XMS);
    } else if (n == 0x67 && m->ems)
        ems_int(m, tf);                         /* (its EMS: N6d) */
    else if (n == 0x4B && ((tf->eax >> 8) & 0xFF) == 0x81)
        vds_int(m, tf);                         /* (VDS: its memory's physical addresses, for a card's DMA) */
    else if (n == 0x2F && ((tf->eax >> 8) & 0xFF) == 0x15 && cd_int(m, tf))
        ;                                       /* (MSCDEX, while the PC has a CD drive or image: N6g.2) */
    else if (n == 0x15 && ((tf->eax >> 8) & 0xFF) == 0x84) {   /* (N6g.5) the BIOS's joystick: the game port's
                                                   machine's, from GLOS's (vjoy.c) while the port is GLOS's; else none
                                                   here (CF), as a BIOS without game-port support says */
        if (!joy_mine(m) || !joy_int15(tf, tf->eip))
            tf->eflags |= EFL_CF;
    } else if (n == 0x15 && ((tf->eax >> 8) & 0xFF) == 0x86) {  /* (N6g.5) the BIOS's wait, CX:DX microseconds:
                                                   slept (unanswered it returned at once: a program's pace too fast) */
        u32 us = (tf->ecx & 0xFFFF) << 16 | (tf->edx & 0xFFFF), t = us / 977 + 1, until = timer_ticks() + t;

        sti();
        while ((s32)(until - timer_ticks()) > 0 && !m->stop)
            thread_wait(waitq_named(&m->wq, "machine"), until);
        cli();
        tf->eflags &= ~EFL_CF;
    } else if (n == 0x2F && (tf->eax & 0xFFFF) == 0x1680) {
        tf->eax &= 0xFFFFFF00u;                 /* (idle: its time slice given up) */
        sti();
        thread_yield();
        cli();
    } else
        unanswered(m, tf, n);                   /* (INT 2Fh's install checks: none installed, as plain DOS) */
}

/* ---- its XMS and EMS (N6d) */

/* (the XMS's handle 0: its memory, the HMA's (or the wrap's) above 1 MB; -1 where it has none) */
static int x_low(void *ctx, u32 lin, u8 *buf, u32 n, int write)
{
    struct ndm *m = ctx;

    while (n) {
        u32 k = 4096 - (lin & 0xFFF);
        u8 *p, *mapped = 0;

        if (k > n)
            k = n;
        if (lin < 0x100000 && its(lin))
            p = m->mem + lin;
        else if (lin >= 0x100000 && lin < 0x110000 && !m->a20)
            p = m->mem + (lin - 0x100000);      /* (the wrap: its first 64 KB) */
        else if (lin >= 0x100000 && lin < 0x110000 && m->hma[(lin - 0x100000) >> 12])
            p = mapped = kmap(m->hma[(lin - 0x100000) >> 12] + (lin & 0xFFF));
        else
            return -1;
        if (write)
            memcpy(p, buf, k);
        else
            memcpy(buf, p, k);
        if (mapped)
            kunmap(mapped);
        lin += k, buf += k, n -= k;
    }
    return 0;
}

/* Its A20: 100000h-10FFFFh its HMA's frames (taken, zeroed, the first time it is on), or its first 64 KB again. */
static void a20_map(struct ndm *m, int on)
{
    u32 k;

    if (on && !m->hma[0])
        for (k = 0; k < 16; k++) {
            u8 *p;

            if (!(m->hma[k] = pmm_alloc())) {
                while (k--)
                    pmm_free(m->hma[k]), m->hma[k] = 0;
                on = 0;
                break;
            }
            p = kmap(m->hma[k]);
            memset(p, 0, 4096);
            kunmap(p);
        }
    m->a20 = (u8)(on != 0);
    for (k = 0; k < 16; k++) {                  /* (MM_MAPPED: freed here, not by mm_space_free_low) */
        mm_space_set(m->space, 0x100000 + (k << 12), (on ? m->hma[k] : m->frame[k]) | 1u | MM_W | MM_U | MM_MAPPED);
        invlpg(0x100000 + (k << 12));           /* (its client's space may be the loaded one: the same table) */
    }
}

static void x_a20_set(void *ctx, int on)
{
    struct ndm *m = ctx;

    if ((on != 0) != m->a20)
        a20_map(m, on);
}

static int x_a20_get(void *ctx) { return ((struct ndm *)ctx)->a20; }

static void em_map(void *ctx, int phys, unsigned long id)
{
    struct ndm *m = ctx;
    int k;

    for (k = 0; k < 4; k++) {
        u32 lin = EMS_LIN + (u32)phys * EMS_PAGE + (u32)k * 4096;

        mm_space_set(m->space, lin, id == EMS_UNMAPPED ? 0 : m->emsf[id][k] | 1u | MM_W | MM_U | MM_MAPPED);
        invlpg(lin);
    }
}

static unsigned long em_alloc(void *ctx)
{
    struct ndm *m = ctx;
    unsigned i;
    int k;

    for (i = 0; i < m->ems_slots && m->emsf[i][0]; i++)
        ;
    if (i == m->ems_slots)
        return EMS_UNMAPPED;
    for (k = 0; k < 4; k++) {
        u8 *p;

        if (!(m->emsf[i][k] = pmm_alloc())) {
            while (k--)
                pmm_free(m->emsf[i][k]), m->emsf[i][k] = 0;
            return EMS_UNMAPPED;
        }
        p = kmap(m->emsf[i][k]);
        memset(p, 0, 4096);                     /* (another program's bytes not seen) */
        kunmap(p);
    }
    return i;
}

static void em_free(void *ctx, unsigned long id)
{
    struct ndm *m = ctx;
    int k;

    for (k = 0; k < 4; k++)
        if (m->emsf[id][k])
            pmm_free(m->emsf[id][k]), m->emsf[id][k] = 0;
}

static unsigned char *em_page_at(void *ctx, unsigned long id, unsigned off)
{
    struct ndm *m = ctx;

    return (unsigned char *)kmap(m->emsf[id][off >> 12]) + (off & 0xFFF);  /* (until em_page_done) */
}

static void em_page_done(void *ctx, unsigned char *p)
{
    (void)ctx;
    kunmap(p);
}

static void *em_grow(void *old, unsigned long bytes)
{
    u32 *o = old ? (u32 *)old - 1 : 0, *n;

    if (!bytes) {
        if (o)
            kfree(o);
        return 0;
    }
    if (!(n = kmalloc(bytes + 4)))
        return 0;
    n[0] = bytes;
    if (o) {
        memcpy(n + 1, o + 1, o[0] < bytes ? o[0] : bytes);
        kfree(o);
    }
    return n + 1;
}

/* (12-25) Its DPMI client maps that (0800h of one of its XMS blocks): xms.c keeps the block (xms_host's mapped) */
static int x_mapped(void *ctx, u32 phys, u32 size)
{
    struct ndm *m = ctx;
    return m && m->dpmi && dpmi_phys_maps(m->dpmi, phys, size);
}

/* Its XMS and EMS, before its program's first instruction (either may be missing: no memory for it). */
static void extended(struct ndm *m)
{
    static const struct ems_ops ops0 = { 0, em_map, em_alloc, em_free, em_page_at, em_page_done };
    struct xms_host h = { 0, x_low, x_a20_set, x_a20_get, x_mapped };
    struct ems_ops ops = ops0;
    u32 cap = m->cap_kb, total = pmm_free_frames() / 8;

    a20_map(m, 0);                              /* (the wrap, as a PC's with A20 off) */
    h.ctx = m;
    m->xms = xms_new(&h, cap);
    if (total > EMS_AUTO)
        total = EMS_AUTO;
    if (cap && total > cap / 16)
        total = cap / 16;
    if (vm.bi->ems_kb == BI_EMS_OFF)            /* (N6g.5: [memory] ems = off, every machine's as the system VM's:
                                                   no EMM; a size, each machine's most) */
        total = 0;
    else if (vm.bi->ems_kb >= 64 && total > vm.bi->ems_kb / 16)
        total = vm.bi->ems_kb / 16;
    ops.ctx = m;
    if (total >= 4 && (m->emsf = kmalloc(sizeof *m->emsf * total)) && (m->ems = kmalloc(sizeof *m->ems))) {
        memset(m->emsf, 0, sizeof *m->emsf * total);
        m->ems_slots = total;
        ems_init(m->ems, &ops, total, EMS_LIN >> 4, m->mem, LOW_END, em_grow);
        m->mem[0x67 * 4] = 0x14, m->mem[0x67 * 4 + 1] = 0;     /* (its INT 67h at the EMM's ARPL, EMMXXXX0 at
                                                   the segment's 0Ah; m's: not the starting thread's machine()) */
        m->mem[0x67 * 4 + 2] = (u8)EMM_SEG, m->mem[0x67 * 4 + 3] = (u8)(EMM_SEG >> 8);
        m->dos.emm_dev = 1;
    } else if (m->emsf) {
        kfree(m->emsf), m->emsf = 0;
    }
}

/* (N6g.6c) Its pages [lin, lin + bytes) given the cache bits `cache` (MM_PAT_WC or none) in its own entries (its
   DPMI client's space shares that table: mm_space_new_ndm_dpmi) and in the kernel's window onto them alike, so
   that no page is both write-combining and write-back. The TLB flushed (no global pages: CR3), then the caches
   written back (a line cached through the old type must not linger beside the new). */
static void wc_pages(struct ndm *m, u32 lin, u32 bytes, u32 cache)
{
    u32 a, pte, f = irq_save();

    for (a = lin; a < lin + bytes; a += 4096) {
        pte = mm_space_get(m->space, a);
        if ((pte & 1) && !(pte & MM_MAPPED))
            mm_space_set(m->space, a, (pte & ~0x18u) | cache);
        mm_ndm_cache(m->slot, a >> 12, cache);
    }
    write_cr3(read_cr3());
    __asm__ volatile("wbinvd" ::: "memory");
    irq_restore(f);
}

/* ---- (N6g.6c, no PAT: a Pentium II, a K6) its range on frames the system VM lends, made WC by the fixed ranges
   (the first 1 MB's, which override the variable ones: a WC variable range over the BIOS's WB one over RAM is
   undefined, SDM 11.11.4.1). GLOS's conditions (docs/v1/n6g6-plan.md): the block got and given back through DOS;
   lent frames never reach the page pool (MM_LENT: mm_space_free_low and vd_held pass them by); swapped while the
   machine is stopped (its own thread asks), a VDS lock already out on its own frames refusing it; mtrr_set's
   protocol and boot values; whole units inside the block, never shared. */

static void lent_put(u16 seg)                   /* (the block back to the system VM's DOS: INT 21h 49h, posted) */
{
    struct rmregs r;

    if (agent_exiting()) {                      /* (GLOS leaving, the system VM with it: the block is moot, and its
                                                   thread won't serve a request before it goes) */
        kprintf("GLOS-NDM lent seg=%04x left: GLOS is leaving\n", seg);
        return;
    }
    memset(&r, 0, sizeof r);
    r.eax = 0x4900, r.es = seg;
    if (nds_int(0x21, &r, NDS_NONE, 0, 0) != 0 || (r.flags & FL_CF))
        kprintf("GLOS-WARN lent-block seg=%04x not given back (the system VM busy): kept\n", seg);
}

/* A block of `paras` from the system VM's DOS: INT 21h 48h posted to it (nds_int: made by its thread while its stub
   is idle between jobs, DOS not in use), its owner GLOS's own PSP (the stub's, current then: 51h said so first, and
   its MCB says so after), so that no program's end frees it. Its segment, or 0 (busy, or no room). */
static u16 lent_get(u32 paras)
{
    struct rmregs r;
    u16 seg;

    memset(&r, 0, sizeof r);
    r.eax = 0x5100;
    if (nds_int(0x21, &r, NDS_NONE, 0, 0) != 0 || (u16)r.ebx != vm.loader_psp)
        return 0;
    memset(&r, 0, sizeof r);
    r.eax = 0x4800, r.ebx = paras;
    if (nds_int(0x21, &r, NDS_NONE, 0, 0) != 0 || (r.flags & FL_CF))
        return 0;
    seg = (u16)r.eax;
    if (vm_rd16((((u32)seg - 1) << 4) + 1) != vm.loader_psp) {
        lent_put(seg);                          /* (a program's PSP current after all: not ours to keep) */
        return 0;
    }
    return seg;
}

/* Its pages [lin, lin + n pages) onto the lent frames at phys (in 1), or back onto its own (in 0): each page's bytes
   copied, its entry, its frame record and the kernel's window pointed at the other frame, interrupts off throughout
   (dma_bytes reads its memory at a card's interrupt time); then the TLB and the caches. A page whose entry its end's
   vd_held took (still locked: pte 0) has its own frame freed here, the lent one being the system VM's. */
static void lent_swap(struct ndm *m, u32 lin, u32 n, u32 phys, int in)
{
    u32 k, f = irq_save();

    for (k = 0; k < n; k++) {
        u32 a = lin + (k << 12), pte = mm_space_get(m->space, a), lent = phys + (k << 12);

        if (in) {
            m->lent_old[k] = pte & ~0xFFFu;
            memcpy(vm_ptr(lent), m->mem + a, 4096);
            mm_space_set(m->space, a, lent | (pte & 0xFE7u) | MM_LENT);
            m->frame[a >> 12] = lent;
            mm_ndm_frame(m->slot, a >> 12, lent);
        } else if (!(pte & 1)) {
            pmm_free(m->lent_old[k]);
        } else {
            mm_ndm_frame(m->slot, a >> 12, m->lent_old[k]);
            memcpy(m->mem + a, vm_ptr(lent), 4096);
            mm_space_set(m->space, a, m->lent_old[k] | (pte & 0xFE7u & ~MM_LENT));
            m->frame[a >> 12] = m->lent_old[k];
        }
    }
    write_cr3(read_cr3());
    __asm__ volatile("wbinvd" ::: "memory");
    irq_restore(f);
}

/* Its WC range given back (end 1: its end; 0: write-back asked, or its client gone): the PAT's bits off, or the lent
   frames' units as at boot, its own frames back under it with their bytes, the block back to the system VM. */
static void cache_drop(struct ndm *m, int end)
{
    if (!m->wc_bytes)
        return;
    if (m->lent_seg) {
        if (end && mga_engine_quiet() != 0)     /* (the WARP only reads its rings: quiet first all the same) */
            kprintf("GLOS-WARN lent quiet machine=%u: the engine reset\n", m->id);
        mtrr_release_range(m->lent_at, m->wc_bytes);
        lent_swap(m, m->wc_lin, m->wc_bytes >> 12, m->lent_at, 0);
        kprintf("GLOS-MTRR fixed-wc off owner=machine-%u phys=%x bytes=%x%s\n", m->id, m->lent_at, m->wc_bytes,
                end ? " end=1" : "");           /* (the memory type and its own frames back: then the block) */
        lent_put(m->lent_seg);
        m->lent_seg = 0;
    } else {
        wc_pages(m, m->wc_lin, m->wc_bytes, 0);
        kprintf("GLOS-NDM wc off machine=%u lin=%x bytes=%x%s\n", m->id, m->wc_lin, m->wc_bytes, end ? " end=1" : "");
    }
    m->wc_lin = m->wc_bytes = 0, m->wc_ctx = 0;
}

/* The fixed ranges' way: 0, or -2 (no fixed ranges, too big, a lock out, the system VM busy or without room, the
   units another's) */
static int cache_lent(struct ndm *m, struct dpmi_ctx *c, u32 lin, u32 bytes)
{
    u32 end = lin + bytes, n = bytes >> 12, at, i;
    u16 seg;

    if (!mtrr_fixed_ok() || n > LENT_PAGES)
        return -2;
    for (i = 0; i < VDS_LOCKS; i++)
        if (m->vds.lock[i].used && m->vds.lock[i].lin < end && lin < m->vds.lock[i].lin + m->vds.lock[i].size) {
            kprintf("GLOS-NDM wc refused machine=%u lin=%x why=vds-lock\n", m->id, lin);
            return -2;
        }
    if (!(seg = lent_get((bytes >> 4) + 0x1000))) {      /* (64 KB more: the range on whole units inside it) */
        kprintf("GLOS-NDM wc refused machine=%u lin=%x bytes=%x why=no-block\n", m->id, lin, bytes);
        return -2;
    }
    at = (((u32)seg << 4) + 0xFFFFu) & ~0xFFFFu;
    lent_swap(m, lin, n, at, 1);
    if (mtrr_set(c, at, bytes, MTRR_WC) != 0) {
        lent_swap(m, lin, n, at, 0);
        lent_put(seg);
        kprintf("GLOS-NDM wc refused machine=%u phys=%x bytes=%x why=units\n", m->id, at, bytes);
        return -2;
    }
    m->lent_seg = seg, m->lent_at = at;
    kprintf("GLOS-MTRR fixed-wc owner=machine-%u prog=%s lin=%x phys=%x bytes=%x units=%x-%x lent=%04x\n", m->id,
            m->name, lin, at, bytes, at, at + bytes - 1, seg);
    return 0;
}

/* (N6g.6c) DRAW's CACHE for a machine's own DOS memory (DOS-GL's rings: warp.c's sys_cache_wc before its VDS lock):
   a range within one of its client's DOS blocks (DPMI 0100h's, by its MCB in the machine's memory), whole pages
   below A0000h, made write-combining (wc 1) or write-back again (wc 0). By the PAT's entry 1 (mtrr_pat_wc), in its
   entries and the kernel's window alike, its frames unchanged; with no PAT, on frames the system VM lends, by the
   fixed ranges (cache_lent). One range a machine: a new one replaces it. Given back when its client ends
   (ndm_cache_client_end) or at its end. 0; -1 not such a range; -2 this CPU or this PC can't now (cached rings). */
int ndm_cache(void *mv, struct dpmi_ctx *c, u32 lin, u32 bytes, int wc)
{
    struct ndm *m = mv;
    const struct dosblk *d;
    u32 end = lin + bytes;
    int r;

    if (!m || !m->mem || !m->space || (lin & 0xFFF) || !bytes || (bytes & 0xFFF) || end > NDM_LOW_END || end < lin)
        return -1;
    for (d = c ? c->dosblks : 0; d; d = d->next) {
        u32 b = (u32)d->seg << 4, e;

        if (b < 16 || b >= NDM_LOW_END)
            continue;
        e = b + ((u32)(m->mem[b - 16 + 3] | m->mem[b - 16 + 4] << 8) << 4);     /* (its MCB's size) */
        if (lin >= b && end <= e)
            break;
    }
    if (!d)
        return -1;
    if (!wc) {
        if (m->wc_bytes && lin <= m->wc_lin && m->wc_lin + m->wc_bytes <= end)
            cache_drop(m, 0);
        return 0;
    }
    cache_drop(m, 0);
    if (!mtrr_pat_wc()) {
        if ((r = cache_lent(m, c, lin, bytes)) != 0)
            return r;
    } else {
        wc_pages(m, lin, bytes, MM_PAT_WC);
        kprintf("GLOS-NDM wc on machine=%u lin=%x bytes=%x by=pat\n", m->id, lin, bytes);
    }
    m->wc_lin = lin, m->wc_bytes = bytes, m->wc_ctx = c;
    return 0;
}

/* (N6g.6c) its client c ends (dpmi/host.c, before DOS frees its blocks): its range given back */
void ndm_cache_client_end(void *mv, struct dpmi_ctx *c)
{
    struct ndm *m = mv;

    if (m && m->wc_bytes && m->wc_ctx == c)
        cache_drop(m, 0);
}

/* (N6g.6c) DRAW CACHE's query (2.19) for its DOS memory: GLOS_CACHE_WC's 1 if every page of the range is in its WC
   range, 0 if none, 2 if some; -1 not its memory */
int ndm_cache_query(void *mv, u32 lin, u32 bytes)
{
    struct ndm *m = mv;
    u32 a, in = 0;

    if (!m || (lin & 0xFFF) || !bytes || (bytes & 0xFFF) || lin + bytes > NDM_LOW_END || lin + bytes < lin)
        return -1;
    for (a = lin; a < lin + bytes; a += 4096)
        in += m->wc_bytes && a >= m->wc_lin && a < m->wc_lin + m->wc_bytes;
    return in == bytes >> 12 ? 1 : in ? 2 : 0;
}

/* (its end) its WC range given back before its frames go */
static void cache_end(struct ndm *m)
{
    if (m->space)
        cache_drop(m, 1);
}

static void extended_end(struct ndm *m)
{
    u32 k;

    xms_free(m->xms), m->xms = 0;
    if (m->ems) {
        ems_done(m->ems);
        kfree(m->ems), m->ems = 0;
    }
    if (m->emsf)
        kfree(m->emsf), m->emsf = 0;
    for (k = 0; k < 16; k++)
        if (m->hma[k])
            pmm_free(m->hma[k]), m->hma[k] = 0;
}

static void ems_int(struct ndm *m, struct trapframe *tf)
{
    struct ems_regs er;

    er.ax = tf->eax & 0xFFFF, er.bx = tf->ebx & 0xFFFF, er.cx = tf->ecx & 0xFFFF, er.dx = tf->edx & 0xFFFF;
    er.si = tf->esi & 0xFFFF, er.di = tf->edi & 0xFFFF, er.ds = tf->v86_ds & 0xFFFF, er.es = tf->v86_es & 0xFFFF;
    ems_call(m->ems, &er);
    LO16(tf->eax, er.ax), LO16(tf->ebx, er.bx), LO16(tf->ecx, er.cx), LO16(tf->edx, er.dx);
    LO16(tf->esi, er.si), LO16(tf->edi, er.di);
    tf->v86_es = er.es & 0xFFFF;
}

/* ---- its VDS (kernel/vm/vds.c; docs/v1/native-dos.md, "VDS")
   A program that gives a bus master an address of its memory (DOS-GL's rings, a card's status page) asks INT 4Bh,
   as under EMM386: segment << 4 is not physical here. What VDS may name is a writable frame of its own below 1 MB
   (its 640 KB, its video frames once taken, its text screen): never its read-only BIOS page, nor a page MM_MAPPED
   (the DPMI host's trampoline, its EMS frames, its HMA, a card's). */

static unsigned long vd_phys(void *ctx, unsigned long lin)
{
    struct ndm *m = ctx;
    u32 pte;

    if (lin >= 0x100000 || !m->space)
        return VDS_NONE;
    pte = mm_space_get(m->space, (u32)lin & ~0xFFFu);
    if (!(pte & 1) || !(pte & MM_W) || (pte & MM_MAPPED))   /* (lent pages, MM_LENT, are its to lock: N6g.6c) */
        return VDS_NONE;
    return (pte & ~0xFFFu) | (lin & 0xFFF);
}

/* (a DDS, a copy's bytes: through its window, where it has a frame: its 640 KB, video frames, text screen, BIOS
   page) */
static unsigned char *vd_at(void *ctx, unsigned long lin)
{
    struct ndm *m = ctx;

    if (!m->mem || lin >= 0x100000)
        return 0;
    return its((u32)lin) || vmem(m, (u32)lin) || (lin >> 12) == (BIOS_LIN >> 12) ? m->mem + lin : 0;
}

/* ---- its MSCDEX (N6g.2): the system VM's CD drives and images, through mscdex.c over its memory

   Its driver header is in its BIOS page (CD_SEG), made at its start whether or not the PC has a CD drive now (an
   image may be mounted later: the header's letters are brought up to date before each call); INT 2Fh 15xxh is
   answered while there is one (else unanswered, as on a DOS without MSCDEX). Its DOS reads the drives' files
   itself (vdos_machine_all: cdrives, cdmedia). */

/* n bytes of its memory at lin, every page of them its own (vd_at's), in one piece through its window */
static u8 *cd_at(void *ctx, u32 lin, u32 n)
{
    struct ndm *m = ctx;
    u32 a;

    if (!m->mem || lin >= 0x100000 || n > 0x100000 - lin)
        return 0;
    for (a = lin & ~0xFFFu; a < lin + n; a += 4096)
        if (!vd_at(m, a))
            return 0;
    return m->mem + lin;
}

static void cd_start(struct ndm *m)
{
    m->cd.at = cd_at, m->cd.ctx = m;
    if (m->vdos)
        mscdex_setup(&m->cd, CD_SEG);
}

static int cd_int(struct ndm *m, struct trapframe *tf)
{
    struct dos_regs86 r;
    int k;

    if (!m->cd.hdr_seg)
        return 0;
    to_regs(tf, &r);
    sti();                                      /* (the drive's packets, cdrom.c's lock: waits with interrupts on) */
    mscdex_header(&m->cd);
    k = mscdex_int2f(&m->cd, &r);
    cli();
    if (k)
        from_regs(tf, &r);
    return k;
}

/* Whether a machine has a file open on CD volume v (vdos.c's eject of an image refuses then, as for the system
   VM's own files). */
int ndm_cd_open(const struct iso_vol *v)
{
    struct ndm *m;
    u32 f = irq_save(), k;
    int open = 0;

    for (m = machines; m && !open; m = m->next)
        for (k = 0; k < m->dos.files.n && k < DOS_SFT_MAX && !open; k++)
            open = m->dos.files.k[k].cd == v;
    irq_restore(f);
    return open;
}

/* ---- (N6g.3) GLOS's COMMAND.COM in a machine: the machine as cmdcom.c's host. A program in it that shells out
   (COMSPEC: GLOS's COMMAND.COM, set at its start) gets a shell session whose programs are COMMAND.COM's children
   and whose DOS calls COMMAND.COM makes, both in this machine's own DOS: batch files, redirection, pipes, FOR,
   CALL and START /WAIT as the system VM's have them, with this machine's files and handles. */

static u16 cmd_psp(void *ctx) { return (u16)dos_cur_psp(&((struct ndm *)ctx)->dos); }

static void cmd_wake(void *ctx)                 /* (interrupts off: its HLT's wait ends) */
{
    thread_wake(&((struct ndm *)ctx)->wq);
}

static void cmd_start(struct ndm *m)
{
    if (!m->vdos)
        return;
    m->ch.at = cd_at, m->ch.psp = cmd_psp, m->ch.wake = cmd_wake, m->ch.ctx = m;
    m->ch.pre = m->pre;
}

/* (a buffer: a run of `pages` frames, not across a multiple of align, cut from a run long enough to hold one) */
static unsigned long vd_buf_alloc(void *ctx, unsigned pages, unsigned long align)
{
    u32 extra = align ? (u32)(align >> 12) - 1 : 0, base, at, end, k;

    (void)ctx;
    if (!pages || !(base = pmm_alloc_run(pages + extra)))
        return 0;
    at = base, end = base + ((pages + extra) << 12);
    if (align && at / align != (at + (pages << 12) - 1) / align)
        at = (u32)((at / align + 1) * align);
    if (at > base)
        pmm_free_run(base, (at - base) >> 12);
    if (end > at + (pages << 12))
        pmm_free_run(at + (pages << 12), (end - at - (pages << 12)) >> 12);
    for (k = 0; k < pages; k++) {
        u8 *p = kmap(at + (k << 12));

        memset(p, 0, 4096);                     /* (another program's bytes not seen) */
        kunmap(p);
    }
    return at;
}

static void vd_buf_free(void *ctx, unsigned long phys, unsigned pages)
{
    (void)ctx;
    pmm_free_run((u32)phys, pages);
}

static unsigned char *vd_buf_at(void *ctx, unsigned long phys)
{
    (void)ctx;
    return kmap((u32)phys);                     /* (until vd_buf_done) */
}

static void vd_buf_done(void *ctx, unsigned char *p)
{
    (void)ctx;
    kunmap(p);
}

static void vds_start(struct ndm *m)
{
    static const struct vds_ops ops0 = { 0, vd_phys, vd_at, vd_buf_alloc, vd_buf_free, vd_buf_at, vd_buf_done };
    struct vds_ops ops = ops0;

    ops.ctx = m;
    vds_init(&m->vds, &ops);
    m->mem[0x47B] |= 0x20;                      /* (the BDA's VDS bit: 0040:007B bit 5) */
}

/* (a region still locked at its end: its own frames there taken out of its space, so that mm_space_free_low keeps
   them from the free pool for good: a card may still be writing there) */
static void vd_held(void *ctx, unsigned long lin, unsigned long size)
{
    struct ndm *m = ctx;
    u32 at = (u32)lin & ~0xFFFu, end = (u32)(lin + (size ? size : 1));

    for (; at < end && at < 0x100000; at += 4096)
        if (vd_phys(m, at) != VDS_NONE && !(mm_space_get(m->space, at) & MM_LENT)) {   /* (lent: cache_end's) */
            mm_space_set(m->space, at, 0);
            m->vds_kept++;
        }
}

/* Its end (its program stopped, the desktop's frames given back, interrupts on): anything still locked or held
   named in the log, its frames kept. (Its space may be the loaded one: the entries cleared matter only to
   mm_space_free_low, after dpmi_native_leave has loaded the kernel's.) */
static void vds_stop(struct ndm *m)
{
    unsigned bufs, locks;
    unsigned long kept;
    u32 f = irq_save();

    m->vds_kept = 0;
    locks = vds_end(&m->vds, vd_held, &bufs, &kept);
    irq_restore(f);
    if (locks || bufs)
        kprintf("GLOS-NDOS vds-held prog=%s locks=%u buffers=%u kept_kb=%u\n", m->name, locks, bufs,
                (m->vds_kept * 4096u + (u32)kept) / 1024u);
}

static void vds_int(struct ndm *m, struct trapframe *tf)
{
    struct vds_regs r;
    u32 f;

    r.ax = tf->eax & 0xFFFF, r.bx = tf->ebx & 0xFFFF, r.cx = tf->ecx & 0xFFFF, r.dx = tf->edx & 0xFFFF;
    r.si = tf->esi & 0xFFFF, r.di = tf->edi & 0xFFFF, r.es = tf->v86_es & 0xFFFF;
    f = irq_save();                             /* (its tables as sb_dma's reads at interrupt time see them) */
    vds_call(&m->vds, &r);
    irq_restore(f);
    LO16(tf->eax, r.ax), LO16(tf->ebx, r.bx), LO16(tf->ecx, r.cx), LO16(tf->edx, r.dx);
    LO16(tf->esi, r.si), LO16(tf->edi, r.di);
    tf->eflags = (tf->eflags & ~(EFL_CF | EFL_ZF)) | (r.cf ? EFL_CF : 0) | (r.zf ? EFL_ZF : 0);
}

/* ---- its keyboard (N6b) */

static void kb_put(struct ndm *m, u8 b)
{
    if (m->kb.qh - m->kb.qt < sizeof m->kb.q)
        m->kb.q[m->kb.qh++ % sizeof m->kb.q] = b;
}

/* The next byte presented, when the last has been read and its interrupt has ended (ndm_return). */
static void kb_feed(struct ndm *m)
{
    if (m->kb.full || m->kb.qh == m->kb.qt || ((m->pic.p[0].irr | m->pic.p[0].isr) & 2))
        return;
    m->kb.out = m->kb.q[m->kb.qt++ % sizeof m->kb.q];
    m->kb.full = 1;
    if (m->kb.cmd & 1)                          /* (the command byte's keyboard interrupt on) */
        vpic_raise(&m->pic, 1);
}

/* A key of GLOS's DOS's ring (scan code << 8 | character) as a keyboard sends it: its make and break codes, the
   shift or control key round it when the character needs one. */
static void kb_key(struct ndm *m, unsigned k)
{
    static const char shifted[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()_+{}|:\"<>?~";
    u8 scan = (u8)(k >> 8), ch = (u8)k, mod = 0;

    if (!scan || scan >= 0x80)
        return;
    if (ch && strchr(shifted, ch))
        mod = 0x2A;                             /* (left shift) */
    else if (ch && ch < 0x20 && ch != 0x0D && ch != 0x08 && ch != 0x09 && ch != 0x1B)
        mod = 0x1D;                             /* (control) */
    if (mod)
        kb_put(m, mod);
    kb_put(m, scan);
    kb_put(m, (u8)(scan | 0x80));
    if (mod)
        kb_put(m, (u8)(mod | 0x80));
}

static u8 kb_status(const struct ndm *m) { return (u8)(0x14 | m->kb.full); }     /* (self-tested, not locked) */

static u8 kb_data(struct ndm *m)
{
    m->kb.full = 0;
    return m->kb.out;
}

static void kb_command(struct ndm *m, u8 v)     /* port 64h */
{
    switch (v) {
    case 0x20:                                  /* the command byte, read */
        m->kb.out = m->kb.cmd, m->kb.full = 1;
        break;
    case 0x60: case 0xD1:                       /* the command byte, written; the output port (A20: not its) */
        m->kb.want = v;
        break;
    case 0xAA:                                  /* the self-test */
        m->kb.out = 0x55, m->kb.full = 1;
        break;
    default:                                    /* (AD/AE, the keyboard off and on, and the rest: taken) */
        break;
    }
}

static void kb_write(struct ndm *m, u8 v)       /* port 60h */
{
    if (m->kb.want) {
        if (m->kb.want == 0x60)
            m->kb.cmd = v;
        m->kb.want = 0;
        return;
    }
    kb_put(m, 0xFA);                            /* (the keyboard's ACK; a reset passes its test) */
    if (v == 0xFF)
        kb_put(m, 0xAA);
    else if (v == 0xF2)
        kb_put(m, 0xAB), kb_put(m, 0x83);
}

/* ---- its mouse (N6b) */

static s32 clampv(s32 v, s32 lo, s32 hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---- (N6g.5) its mouse cursor: vmouse.c's text and graphics cursors, on the machine's own screen (its memory, or
   the card's where it is full-screen: m->mem maps it there), from its own thread. The Microsoft arrow first. */
static const u16 ms_arrow_s[16] = { 0x3FFF, 0x1FFF, 0x0FFF, 0x07FF, 0x03FF, 0x01FF, 0x00FF, 0x007F,
                                    0x003F, 0x001F, 0x01FF, 0x10FF, 0x30FF, 0xF87F, 0xF87F, 0xFC3F };
static const u16 ms_arrow_c[16] = { 0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00, 0x7F00,
                                    0x7F80, 0x7C00, 0x6C00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0000 };
enum { MG_256, MG_CGA4, MG_CGA2, MG_PLANAR };
struct ms_gmode {
    u8 mode, kind, xhalf, white;
    int w, h, bpl;
};
static const struct ms_gmode ms_gmodes[] = {
    { 0x04, MG_CGA4, 1, 3, 320, 200, 80 }, { 0x05, MG_CGA4, 1, 3, 320, 200, 80 }, { 0x06, MG_CGA2, 0, 1, 640, 200, 80 },
    { 0x0D, MG_PLANAR, 1, 15, 320, 200, 40 }, { 0x0E, MG_PLANAR, 0, 15, 640, 200, 80 },
    { 0x10, MG_PLANAR, 0, 15, 640, 350, 80 }, { 0x11, MG_PLANAR, 0, 15, 640, 480, 80 },
    { 0x12, MG_PLANAR, 0, 15, 640, 480, 80 }, { 0x13, MG_256, 1, 15, 320, 200, 320 },
};

static const struct ms_gmode *ms_gmode_of(const struct ndm *m, u8 mode)
{
    u32 i;
    for (i = 0; i < sizeof ms_gmodes / sizeof ms_gmodes[0]; i++)
        if (ms_gmodes[i].mode == mode)
            return ms_gmodes[i].kind == MG_PLANAR && !m->full ? 0 : &ms_gmodes[i];   /* (planar: on the card) */
    return 0;
}

/* Its screen's byte at lin: the card's (the PC's own low window, vm_ptr) where it is full-screen (screen_map), else
   its own memory's. */
static u8 *ms_scr(struct ndm *m, u32 lin)
{
    return m->full && lin >= 0xA0000u && lin < 0xC0000u ? vm_ptr(lin) : m->mem + lin;
}

static u8 ms_rdx(u16 port, u8 i) { outb(port, i); return inb((u16)(port + 1)); }
static void ms_wrx(u16 port, u8 i, u8 v) { outb(port, i); outb((u16)(port + 1), v); }

static u32 ms_gaddr(const struct ndm *m, const struct ms_gmode *g, int x, int y)
{
    u32 page = m->mem[0x44E] | (u32)m->mem[0x44F] << 8;
    if (g->kind == MG_256)
        return 0xA0000u + page + (u32)y * 320u + (u32)x;
    if (g->kind == MG_PLANAR)
        return 0xA0000u + page + (u32)y * (u32)g->bpl + (u32)(x >> 3);
    return 0xB8000u + (u32)(y & 1) * 0x2000u + (u32)(y >> 1) * 80u + (u32)(x >> (g->kind == MG_CGA4 ? 2 : 3));
}

static void ms_box(struct ndm *m, const struct ms_gmode *g, int ox, int oy, int x0, int y0, int x1, int y1,
                   u8 px[16][16], int write, const u16 *which)
{
    int x, y, p;
    if (g->kind == MG_PLANAR) {                 /* (the card's own registers: full-screen only, ms_gmode_of) */
        u8 si = inb(0x3C4), gi = inb(0x3CE), sq2 = ms_rdx(0x3C4, 2), gc1 = ms_rdx(0x3CE, 1), gc3 = ms_rdx(0x3CE, 3);
        u8 gc4 = ms_rdx(0x3CE, 4), gc5 = ms_rdx(0x3CE, 5), gc8 = ms_rdx(0x3CE, 8);
        ms_wrx(0x3C4, 2, 0x0F);                 /* (the latches kept by write mode 1 into the planes' last byte) */
        ms_wrx(0x3CE, 5, (u8)((gc5 & 0x70) | 0x01));
        *ms_scr(m, 0xAFFFF) = 0;
        ms_wrx(0x3CE, 5, (u8)(gc5 & 0x70));
        ms_wrx(0x3CE, 1, 0), ms_wrx(0x3CE, 3, 0), ms_wrx(0x3CE, 8, 0xFF);
        if (!write)
            for (y = y0; y <= y1; y++)
                for (x = x0; x <= x1; x++)
                    px[y - oy][x - ox] = 0;
        for (p = 0; p < 4; p++) {
            ms_wrx(0x3CE, 4, (u8)p);
            ms_wrx(0x3C4, 2, (u8)(1u << p));
            for (y = y0; y <= y1; y++)
                for (x = x0; x <= x1;) {
                    u32 a = ms_gaddr(m, g, x, y);
                    u8 b = *ms_scr(m, a), nb = b;
                    for (; x <= x1 && ms_gaddr(m, g, x, y) == a; x++) {
                        u8 bit = (u8)(0x80u >> (x & 7));
                        if (!write)
                            px[y - oy][x - ox] |= (u8)(((b & bit) ? 1u : 0u) << p);
                        else if (which[y - oy] & (0x8000u >> (x - ox)))
                            nb = (u8)((px[y - oy][x - ox] >> p) & 1 ? nb | bit : nb & ~bit);
                    }
                    if (write && nb != b)
                        *ms_scr(m, a) = nb;
                }
        }
        (void)*(volatile u8 *)ms_scr(m, 0xAFFFF);
        ms_wrx(0x3C4, 2, sq2);
        ms_wrx(0x3CE, 1, gc1), ms_wrx(0x3CE, 3, gc3), ms_wrx(0x3CE, 4, gc4), ms_wrx(0x3CE, 5, gc5), ms_wrx(0x3CE, 8, gc8);
        outb(0x3C4, si), outb(0x3CE, gi);
        return;
    }
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            u32 a = ms_gaddr(m, g, x, y);
            int bits = g->kind == MG_256 ? 8 : g->kind == MG_CGA4 ? 2 : 1;
            int sh = g->kind == MG_256 ? 0 : g->kind == MG_CGA4 ? (3 - (x & 3)) * 2 : 7 - (x & 7);
            u8 fm = (u8)(((1u << bits) - 1) << sh), b = *ms_scr(m, a);
            if (!write)
                px[y - oy][x - ox] = (u8)((b & fm) >> sh);
            else if (which[y - oy] & (0x8000u >> (x - ox)))
                *ms_scr(m, a) = (u8)((b & ~fm) | ((px[y - oy][x - ox] << sh) & fm));
        }
}

static void ms_clip(const struct ms_gmode *g, int ox, int oy, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = ox < 0 ? 0 : ox, *y0 = oy < 0 ? 0 : oy;
    *x1 = ox + 15 >= g->w ? g->w - 1 : ox + 15, *y1 = oy + 15 >= g->h ? g->h - 1 : oy + 15;
}

/* Where it should be now: taken off its old place (put back where that still shows it), drawn at the new one;
   nothing while hidden. vmouse.c's cursor(), on m's screen. */
static void ms_cursor(struct ndm *m)
{
    u8 mode = m->mem ? (u8)(m->mem[0x449] & 0x7F) : 0;
    const struct ms_gmode *g = m->mem ? ms_gmode_of(m, mode) : 0;
    int text = mode <= 3 || mode == 7, want, cellx, celly = 8;
    u32 off = 0;

    m->ms.dirty = 0;
    if (!m->mem)
        return;
    {
        u32 cols = m->mem[0x44A] | (u32)m->mem[0x44B] << 8;
        cellx = text ? 640 / (int)(cols >= 40 && cols <= 132 ? cols : 80) : 1;
        if (!text)
            celly = 1;
    }
    want = m->ms.installed && m->ms.shown >= 0 && (text || g) && mode == m->ms.cmode;
    if (want && m->ms.area_on && m->ms.x >= m->ms.ax1 && m->ms.x <= m->ms.ax2 && m->ms.y >= m->ms.ay1
        && m->ms.y <= m->ms.ay2) {
        m->ms.shown--;                          /* (10h: hidden in its area until the next 01h) */
        m->ms.area_on = 0;
        want = 0;
    }
    if (m->ms.gc_drawn) {
        int ox = 0, oy = 0;
        if (want && g)
            ox = (m->ms.x >> g->xhalf) - m->ms.hot_x, oy = m->ms.y - m->ms.hot_y;
        if (!want || !g || ox != m->ms.gc_ox || oy != m->ms.gc_oy) {
            if (g && m->ms.gc_mode == mode) {
                u8 now[16][16];
                u16 which[16];
                int x0, y0, x1, y1, x, y;
                ms_clip(g, m->ms.gc_ox, m->ms.gc_oy, &x0, &y0, &x1, &y1);
                if (x0 <= x1 && y0 <= y1) {
                    ms_box(m, g, m->ms.gc_ox, m->ms.gc_oy, x0, y0, x1, y1, now, 0, 0);
                    for (y = 0; y < 16; y++) {
                        which[y] = 0;
                        for (x = 0; x < 16; x++)
                            if (now[y][x] == m->ms.gc_fg[y][x])
                                which[y] |= (u16)(0x8000u >> x);
                    }
                    ms_box(m, g, m->ms.gc_ox, m->ms.gc_oy, x0, y0, x1, y1, m->ms.gc_bg, 1, which);
                }
            }
            m->ms.gc_drawn = 0;
        }
    }
    if (want && g && !m->ms.gc_drawn) {
        static const u16 all[16] = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
                                     0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF };
        int ox = (m->ms.x >> g->xhalf) - m->ms.hot_x, oy = m->ms.y - m->ms.hot_y, x0, y0, x1, y1, x, y;
        m->ms.gc_ox = ox, m->ms.gc_oy = oy, m->ms.gc_mode = mode;
        ms_clip(g, ox, oy, &x0, &y0, &x1, &y1);
        if (x0 <= x1 && y0 <= y1) {
            ms_box(m, g, ox, oy, x0, y0, x1, y1, m->ms.gc_bg, 0, 0);
            for (y = 0; y < 16; y++)
                for (x = 0; x < 16; x++) {
                    u16 bit = (u16)(0x8000u >> x);
                    m->ms.gc_fg[y][x] = (u8)((m->ms.gc_bg[y][x] & ((m->ms.gs[y] & bit) ? 0xFF : 0))
                                             ^ ((m->ms.gc[y] & bit) ? g->white : 0));
                }
            ms_box(m, g, ox, oy, x0, y0, x1, y1, m->ms.gc_fg, 1, all);
        }
        m->ms.gc_drawn = 1;
    }
    want = want && text;
    if (want) {
        u32 cols = m->mem[0x44A] | (u32)m->mem[0x44B] << 8, page = m->mem[0x44E] | (u32)m->mem[0x44F] << 8;
        int col = m->ms.x / cellx, row = m->ms.y / celly;
        off = (mode == 7 ? 0xB0000u : 0xB8000u) + page + (u32)(row * (int)(cols ? cols : 80) + col) * 2;
    }
    if (m->ms.tc_drawn && (!want || off != m->ms.tc_off)) {
        u8 *c = ms_scr(m, m->ms.tc_off);
        if (m->ms.cmode == mode && (c[0] | (u32)c[1] << 8) == m->ms.tc_word)
            c[0] = (u8)m->ms.tc_save, c[1] = (u8)(m->ms.tc_save >> 8);
        m->ms.tc_drawn = 0;
    }
    if (want && !m->ms.tc_drawn) {
        u8 *c = ms_scr(m, off);
        m->ms.tc_save = (u16)(c[0] | c[1] << 8);
        m->ms.tc_word = (u16)((m->ms.tc_save & m->ms.smask) ^ m->ms.cmask);
        c[0] = (u8)m->ms.tc_word, c[1] = (u8)(m->ms.tc_word >> 8);
        m->ms.tc_off = off;
        m->ms.tc_drawn = 1;
    }
}

static void ms_reset(struct ndm *m)
{
    if (m->ms.installed) {                      /* (N6g.5: its cursor off the screen first, the old geometry's) */
        m->ms.shown = -1;
        ms_cursor(m);
    }
    memset(&m->ms, 0, sizeof m->ms);
    m->ms.smask = 0x77FF, m->ms.cmask = 0x7700;
    memcpy(m->ms.gs, ms_arrow_s, sizeof m->ms.gs), memcpy(m->ms.gc, ms_arrow_c, sizeof m->ms.gc);
    m->ms.cmode = m->mem ? (u8)(m->mem[0x449] & 0x7F) : 3;
    m->ms.installed = 1;
    m->ms.shown = -1;
    m->ms.maxx = 639, m->ms.maxy = 199;         /* (the mode's height, as Microsoft's driver takes it from the
                                                   BIOS's mode byte: EGA's 350 lines, VGA's 480, N6f) */
    if (m->mem && (m->mem[0x449] == 0x0F || m->mem[0x449] == 0x10))
        m->ms.maxy = 349;
    else if (m->mem && (m->mem[0x449] == 0x11 || m->mem[0x449] == 0x12))
        m->ms.maxy = 479;
    m->ms.x = 320, m->ms.y = (m->ms.maxy + 1) / 2;
    m->ms.hratio = 8, m->ms.vratio = 16;
    m->ms.speed = 64;
}

/* INT 33h, the functions programs use (Microsoft's mouse driver's 0000h-0024h). */
static void mouse(struct ndm *m, struct trapframe *tf)
{
    u32 ax = tf->eax & 0xFFFF, b = tf->ebx & 0xFFFF;

    m->mouse_used = 1;                          /* (its terminal asked for the mouse's reports: N6e) */
    switch (ax) {
    case 0x0000:                                /* reset: installed, two buttons */
    case 0x0021:
        ms_reset(m);
        if (fg_m == m && !m->full && !vkbc_vmouse_on()) {
            vkbc_vmouse(1);                     /* (N6g.5: the foreground machine's, no window: the PS/2 mouse's
                                                   reports on, as vmouse.c's reset turns them on for the system
                                                   VM's program; off again at its end) */
            m->mouse_on = 1;
        }
        LO16(tf->eax, 0xFFFF);
        LO16(tf->ebx, 2);
        return;
    case 0x0001:
        m->ms.area_on = 0;                      /* (and 10h's area forgotten) */
        if (m->ms.shown < 0)
            m->ms.shown++;
        ms_cursor(m);                           /* (N6g.5: drawn on its screen) */
        return;
    case 0x0002:
        m->ms.shown--;
        ms_cursor(m);
        return;
    case 0x0009: {                              /* (N6g.5) the graphics cursor: BX, CX its hot spot, ES:DX its masks */
        u32 a = lin_of(tf->v86_es, tf->edx), i;
        int keep = m->ms.shown;
        m->ms.shown = -1;
        ms_cursor(m);
        for (i = 0; i < 16; i++)
            m->ms.gs[i] = (u16)rd16(a + 2 * i), m->ms.gc[i] = (u16)rd16(a + 32 + 2 * i);
        m->ms.hot_x = (s16)(tf->ebx & 0xFFFF), m->ms.hot_y = (s16)(tf->ecx & 0xFFFF);
        m->ms.shown = keep;
        ms_cursor(m);
        return;
    }
    case 0x000A:                                /* (N6g.5) the text cursor: BX 0 a software one, CX and DX its masks */
        if (!(tf->ebx & 0xFFFF)) {
            u8 was = m->ms.tc_drawn;
            int keep = m->ms.shown;
            m->ms.shown = -1;
            ms_cursor(m);
            m->ms.smask = (u16)tf->ecx, m->ms.cmask = (u16)tf->edx;
            m->ms.shown = keep;
            if (was)
                ms_cursor(m);
        }
        return;
    case 0x0010:                                /* (N6g.5) an area the cursor is hidden in: CX, DX to SI, DI */
        m->ms.ax1 = (s16)(tf->ecx & 0xFFFF), m->ms.ay1 = (s16)(tf->edx & 0xFFFF);
        m->ms.ax2 = (s16)(tf->esi & 0xFFFF), m->ms.ay2 = (s16)(tf->edi & 0xFFFF);
        m->ms.area_on = 1;
        ms_cursor(m);
        return;
    case 0x0003:
        LO16(tf->ebx, m->ms.buttons), LO16(tf->ecx, (u32)m->ms.x), LO16(tf->edx, (u32)m->ms.y);
        return;
    case 0x0004:
        m->ms.x = clampv((s16)(tf->ecx & 0xFFFF), m->ms.minx, m->ms.maxx);
        m->ms.y = clampv((s16)(tf->edx & 0xFFFF), m->ms.miny, m->ms.maxy);
        ms_cursor(m);                           /* (N6g.5) */
        return;
    case 0x0005:                                /* a button's presses since last asked, where the last was */
    case 0x0006:
        if (b < 3) {
            u32 *n = ax == 5 ? &m->ms.presses[b] : &m->ms.releases[b];

            LO16(tf->eax, m->ms.buttons);
            LO16(tf->ebx, *n);
            LO16(tf->ecx, (u32)(ax == 5 ? m->ms.px[b] : m->ms.rx[b]));
            LO16(tf->edx, (u32)(ax == 5 ? m->ms.py[b] : m->ms.ry[b]));
            *n = 0;
        }
        return;
    case 0x0007:
    case 0x0008: {
        s32 lo = (s16)(tf->ecx & 0xFFFF), hi = (s16)(tf->edx & 0xFFFF), t;

        if (lo > hi)
            t = lo, lo = hi, hi = t;
        if (ax == 7)
            m->ms.minx = lo, m->ms.maxx = hi, m->ms.x = clampv(m->ms.x, lo, hi);
        else
            m->ms.miny = lo, m->ms.maxy = hi, m->ms.y = clampv(m->ms.y, lo, hi);
        return;
    }
    case 0x000B:
        LO16(tf->ecx, (u32)m->ms.mx), LO16(tf->edx, (u32)m->ms.my);
        m->ms.mx = m->ms.my = 0;
        return;
    case 0x000C:
        m->ms.mask = tf->ecx & 0xFFFF;
        m->ms.handler = (tf->v86_es & 0xFFFF) << 16 | (tf->edx & 0xFFFF);
        return;
    case 0x000F:
        if (tf->ecx & 0xFFFF)
            m->ms.hratio = tf->ecx & 0xFFFF;
        if (tf->edx & 0xFFFF)
            m->ms.vratio = tf->edx & 0xFFFF;
        return;
    case 0x0014: {                              /* swap the event routine: the old one back in CX, ES:DX */
        u32 mask = m->ms.mask, h = m->ms.handler;

        m->ms.mask = tf->ecx & 0xFFFF;
        m->ms.handler = (tf->v86_es & 0xFFFF) << 16 | (tf->edx & 0xFFFF);
        LO16(tf->ecx, mask);
        tf->v86_es = h >> 16;
        LO16(tf->edx, h & 0xFFFF);
        return;
    }
    case 0x0015:                                /* the state's size (16h, 17h save and restore nothing) */
        LO16(tf->ebx, 16);
        return;
    case 0x0016: case 0x0017: case 0x001D:
        return;
    case 0x001A:
        m->ms.speed = tf->ebx & 0xFFFF;
        return;
    case 0x001B:
        LO16(tf->ebx, m->ms.speed), LO16(tf->ecx, m->ms.speed), LO16(tf->edx, 64);
        return;
    case 0x0024:                                /* 8.05, a PS/2 mouse */
        LO16(tf->ebx, 0x0805);
        LO16(tf->ecx, 0x0400);
        return;
    default:
        unanswered(m, tf, 0x33);
    }
}

/* Moves and buttons for it (another thread's: interrupts off). */
static void ms_input(struct ndm *m, s32 dx, s32 dy, u32 buttons)
{
    u32 ev = 0, k;

    if (dx || dy) {
        m->ms.mx += dx, m->ms.my += dy;
        m->ms.ex += dx, m->ms.ey += dy;
        m->ms.fx += dx * 8, m->ms.fy += dy * 8;
        m->ms.x = clampv(m->ms.x + m->ms.fx / (s32)m->ms.hratio, m->ms.minx, m->ms.maxx);
        m->ms.y = clampv(m->ms.y + m->ms.fy / (s32)m->ms.vratio, m->ms.miny, m->ms.maxy);
        m->ms.fx %= (s32)m->ms.hratio, m->ms.fy %= (s32)m->ms.vratio;
        m->ms.dirty = 1;                        /* (N6g.5: its cursor drawn again by its own thread) */
        ev |= 1;
    }
    for (k = 0; k < 3; k++) {
        u32 bit = 1u << k, was = m->ms.buttons & bit, now = buttons & bit;
        static const u8 down[3] = { 2, 8, 32 };

        if (now && !was)
            m->ms.presses[k]++, m->ms.px[k] = m->ms.x, m->ms.py[k] = m->ms.y, ev |= down[k];
        else if (!now && was)
            m->ms.releases[k]++, m->ms.rx[k] = m->ms.x, m->ms.ry[k] = m->ms.y, ev |= (u32)down[k] << 1;
    }
    m->ms.buttons = buttons & 7;
    m->ms.pending |= ev;
}

/* The event routine called for what came, if it asked for it: a far call as a driver's interrupt makes it,
   interrupts off; its RETF reaches the ARPL at 005E:0006, where the registers are put back (mouse_back). */
static void mouse_event(struct ndm *m, struct trapframe *tf)
{
    u32 ev = m->ms.pending & m->ms.mask;

    if (!ev || !m->ms.handler || m->ms.in_handler || !vif_of(m, tf))
        return;
    m->ms.pending = 0;
    m->ms.saved = *tf;
    m->ms.saved_vif = (u8)vif_of(m, tf);
    m->ms.in_handler = 1;
    push16(tf, C23_SEG);
    push16(tf, MEV_OFF);
    LO16(tf->eax, ev), LO16(tf->ebx, m->ms.buttons);
    LO16(tf->ecx, (u32)m->ms.x), LO16(tf->edx, (u32)m->ms.y);
    LO16(tf->esi, (u32)m->ms.ex), LO16(tf->edi, (u32)m->ms.ey);
    m->ms.ex = m->ms.ey = 0;
    tf->cs = m->ms.handler >> 16;
    tf->eip = m->ms.handler & 0xFFFF;
    vif_set(m, tf, 0);
    tf->eflags &= ~EFL_TF;
}

static void mouse_back(struct ndm *m, struct trapframe *tf)
{
    struct trapframe *s = &m->ms.saved;

    tf->eax = s->eax, tf->ebx = s->ebx, tf->ecx = s->ecx, tf->edx = s->edx;
    tf->esi = s->esi, tf->edi = s->edi, tf->ebp = s->ebp;
    tf->v86_ds = s->v86_ds, tf->v86_es = s->v86_es, tf->v86_fs = s->v86_fs, tf->v86_gs = s->v86_gs;
    tf->cs = s->cs, tf->eip = s->eip, tf->ss = s->ss, tf->esp = s->esp;
    tf->eflags = (tf->eflags & ~0x0FD5u) | (s->eflags & 0x0DD5u) | EFL_IF;
    vif_set(m, tf, m->ms.saved_vif);
    m->ms.in_handler = 0;
}

/* ---- its Sound Blaster (N6b) */

#define SB_BASE  0x220u
#define SB_IRQ   5
#define SB_DMA8  1
#define SB_DMA16 5

/* An address the program gave its DMA controller: below 1 MB its own memory's (as a program without VDS gives it);
   above, a physical address VDS gave it (a frame of its 640 KB, or a VDS buffer's). The bytes there (n at most) into
   buf; silence where it has none. (The card's interrupt time: VDS's tables change with interrupts off, vds_int.) */
static void dma_bytes(struct ndm *m, u32 a, u8 *buf, u32 n)
{
    while (n) {
        u32 k = 4096 - (a & 0xFFF), i;
        const u8 *p = 0;
        u8 *mapped = 0;

        if (k > n)
            k = n;
        if (a < LOW_END && m->mem)
            p = m->mem + a;
        else if (a >= 0x100000) {
            for (i = 0; i < LOW_PAGES && m->frame[i] != (a & ~0xFFFu); i++)
                ;
            if (i < LOW_PAGES && m->mem)
                p = m->mem + (i << 12) + (a & 0xFFF);
            else if (vds_buf_has(&m->vds, a))
                p = mapped = kmap(a);           /* (a page at a time) */
        }
        if (p)
            memcpy(buf, p, k);
        else
            memset(buf, 0, k);
        if (mapped)
            kunmap(mapped);
        a += k, buf += k, n -= k;
    }
}

/* The program's bytes under a DMA channel (the card's interrupt time, any thread): dma_bytes's. */
static u32 sb_dma(void *ctx, int ch, u8 *buf, u32 bytes)
{
    struct ndm *m = ctx;
    u32 got = 0, phys = 0, n;

    while (got < bytes && (n = vdma_take(&m->dma, ch, bytes - got, &phys)) != 0) {
        dma_bytes(m, phys, buf + got, n);
        got += n;
    }
    return got;
}

static void sb_irq(void *ctx)
{
    struct ndm *m = ctx;

    m->sb_irqs++;
    vpic_raise(&m->pic, SB_IRQ);
    thread_wake(&m->wq);
}

static void sb_start(struct ndm *m)
{
    if (!mixer_found())
        return;                                 /* (no card under GLOS's mixer: none for the machine either) */
    m->sbh.ctx = m, m->sbh.dma = sb_dma, m->sbh.irq = sb_irq;
    vdma_reset(&m->dma, (u8)(1u << SB_DMA8 | 1u << SB_DMA16), 0);
    vsb_init(&m->sb, &m->sbh, SB_IRQ, SB_DMA8, SB_DMA16);
    m->sb_on = 1;
    mixer_refresh();                            /* (the real card running for it: ndm_sb_on, mixer.c's card_want) */
}

/* A machine has its virtual Sound Blaster: the mixer keeps the real card running, its periods the machines'
   virtual cards' pace (ndm_mix). Idle or not: machines are few (P1's idle stop is the system VM's, vsbdev.c). */
int ndm_sb_on(void)
{
    struct ndm *m;
    for (m = machines; m; m = m->next)
        if (m->sb_on)
            return 1;
    return 0;
}

static int sb_fm(u32 reg) { return reg <= 3 || reg == 8 || reg == 9; }

/* (N6g.5) The PC's FM chip and MPU-401, as a session's program in the system VM has them (its ports the real chip's):
   the first machine whose program reaches one borrows it from GLOS's MIDI (midi_lend: no app has it open) and keeps
   it to its end; another meanwhile finds none there (FFh), as on a PC without one. Before, a machine had no FM and
   no MPU at all: a game's music silent (FMTEST in the audio suite: found=0). */
static int chip_mine(struct ndm *m, struct ndm **owner, u32 port)
{
    u32 f;
    int got = 0;

    if (*owner == m)
        return 1;
    if (*owner || midi_lend(port) != 0)
        return 0;
    f = irq_save();
    if (!*owner)
        *owner = m, got = 1;
    if (got && owner == &fm_owner && current->ctx == m)
        cpu_io_fm(ndm_fm_own(m));               /* (12-24: its ports passed from now, in its turns) */
    irq_restore(f);
    if (!got) {
        midi_unlend(port);                      /* (another machine was first after all) */
        return 0;
    }
    kprintf("GLOS-NDOS %s prog=%s id=%u lent\n", port == MIDI_FM ? "fm" : "mpu", m->name, m->id);
    return 1;
}

/* The real chip's port for one of the machine's: the AdLib's 388h-38Bh, its Sound Blaster's FM registers (base+0-3,
   +8 and +9, as vsbdev.c's), the MPU-401's 330h and 331h; -1 for none. *which: MIDI_FM or MIDI_MPU. With no FM
   chip but soft FM (SF3), SOFT_FM and the chip's port 0-3: midi_soft_in and midi_soft_out's. */
#define SOFT_FM 0x10000
static int chip_port(struct ndm *m, u32 port, u32 *which)
{
    u32 fm = midi_fm_port(), mpu = midi_mpu_port(), r;

    if (!fm && midi_soft_on())
        fm = SOFT_FM;
    *which = MIDI_FM;
    if (fm && port >= 0x388 && port <= 0x38B)
        return (int)(fm + port - 0x388);
    if (fm && m->sb_on && port >= SB_BASE && port < SB_BASE + 16 && sb_fm(r = port - SB_BASE))
        return (int)(fm + (r <= 3 ? r : r - 8));
    *which = MIDI_MPU;
    if (mpu && (port == 0x330 || port == 0x331))
        return (int)(mpu + port - 0x330);
    return -1;
}

/* Its ports, interrupts off (the mixer's interrupt reads the same state). 1 if the port was the card's. */
static int sb_in(struct ndm *m, u32 port, u8 *v)
{
    u32 f;
    u8 mask = 0;
    int r;

    if (!m->sb_on)
        return 0;
    if (port >= SB_BASE && port < SB_BASE + 16) {
        f = irq_save();
        *v = sb_fm(port - SB_BASE) ? 0xFF : vsb_in(&m->sb, port - SB_BASE);
        irq_restore(f);
        return 1;
    }
    if (!vdma_port((u16)port))
        return 0;
    f = irq_save();
    r = vdma_in(&m->dma, (u16)port, v, &mask);
    irq_restore(f);
    if (r != 1)
        *v = r == 2 ? (u8)(*v & mask) : 0xFF;   /* (another channel's: not its) */
    return 1;
}

static int sb_out(struct ndm *m, u32 port, u8 v)
{
    struct vdma_real real;
    u32 f, began, was;

    if (!m->sb_on)
        return 0;
    if (port >= SB_BASE && port < SB_BASE + 16) {
        if (sb_fm(port - SB_BASE))
            return 1;
        f = irq_save();
        began = m->sb.fresh;
        was = m->sb.begun;
        vsb_out(&m->sb, port - SB_BASE, v);
        began = m->sb.fresh != began;
        irq_restore(f);
        if (m->sb.begun != was)
            mixer_refresh();                    /* (a block begun: the real card running, if idle had stopped it
                                                   before this machine was one: the 486's nddev, 2026-12-05) */
        if (began && m->sb_said++ < 4)
            kprintf("GLOS-NDOS sb play prog=%s id=%u rate=%u bits=%u channels=%u block=%u auto=%u\n", m->name, m->id,
                    m->sb.rate, m->sb.wide ? 16 : 8, m->sb.stereo ? 2 : 1, m->sb.block, m->sb.auto_init);
        return 1;
    }
    if (!vdma_port((u16)port))
        return 0;
    f = irq_save();
    vdma_out(&m->dma, (u16)port, v, &real);     /* (what would be the real chip's: no real chip is a machine's) */
    irq_restore(f);
    return 1;
}

/* ---- its text screen (N6c) */

static u32 v_cols(struct ndm *m) { u32 c = m->mem[0x44A] | (u32)m->mem[0x44B] << 8; return c == 40 ? 40 : 80; }
static u32 v_rows(struct ndm *m) { u32 r = m->mem[0x484] + 1u; return r >= 25 && r <= 50 ? r : 25; }
static u8 *v_cell(struct ndm *m, u32 x, u32 y) { return m->mem + TEXT_BASE + (y * v_cols(m) + x) * 2; }

static void cur_set(struct ndm *m, u32 x, u32 y)
{
    u32 at = y * v_cols(m) + x;

    m->mem[0x450] = (u8)x, m->mem[0x451] = (u8)y;
    m->crtc[0x0E] = (u8)(at >> 8), m->crtc[0x0F] = (u8)at;
}

/* Rows top..bottom, columns left..right, moved up (or down) n rows, the rows that come in attr's blanks; n 0 or
   more than the window's height: all blank (INT 10h 06h, 07h). */
static void v_scroll(struct ndm *m, u32 top, u32 left, u32 bottom, u32 right, u32 n, u8 attr, int up)
{
    u32 cols = v_cols(m), rows = v_rows(m), h, y, x;

    if (right >= cols)
        right = cols - 1;
    if (bottom >= rows)
        bottom = rows - 1;
    if (top > bottom || left > right)
        return;
    h = bottom - top + 1;
    if (!n || n > h)
        n = h;
    for (y = 0; y < h; y++) {
        u32 dst = up ? top + y : bottom - y, src = up ? dst + n : dst - n;
        int blank = y >= h - n;

        for (x = left; x <= right; x++) {
            u8 *d = v_cell(m, x, dst);

            if (blank)
                d[0] = ' ', d[1] = attr;
            else {
                u8 *s = v_cell(m, x, src);

                d[0] = s[0], d[1] = s[1];
            }
        }
    }
}

/* The cursor to (x, y), a scroll first if y is past the bottom (the new row in the attribute of the bottom row's
   cell the cursor was in, as the BIOS takes it; 07h for a blank one). */
static void v_move(struct ndm *m, u32 x, u32 y)
{
    u32 cols = v_cols(m), rows = v_rows(m);

    if (y >= rows) {
        u8 a = v_cell(m, x < cols ? x : 0, rows - 1)[1];

        v_scroll(m, 0, 0, rows - 1, cols - 1, 1, a ? a : 0x07, 1);
        y = rows - 1;
    }
    cur_set(m, x, y);
}

/* A character at the cursor (its attribute given, or the cell's kept: 07h on a blank one), the cursor on. */
static void v_put(struct ndm *m, u8 c, u8 attr, int with_attr)
{
    u32 x = m->mem[0x450], y = m->mem[0x451], cols = v_cols(m);
    u8 *p;

    if (x >= cols)
        x = cols - 1;
    if (y >= v_rows(m))
        y = v_rows(m) - 1;
    p = v_cell(m, x, y);
    p[0] = c;
    if (with_attr)
        p[1] = attr;
    else if (!p[1])
        p[1] = 0x07;
    if (++x >= cols)
        x = 0, y++;
    v_move(m, x, y);
}

/* The BIOS's teletype (INT 10h 0Eh; DOS's console output goes the same way): BEL, BS, CR, LF, the rest put. */
static void v_tty(struct ndm *m, u8 c)
{
    u32 x = m->mem[0x450], y = m->mem[0x451];

    switch (c) {
    case 0x07:
        return;
    case 0x08:
        cur_set(m, x ? x - 1 : 0, y);
        return;
    case 0x0D:
        cur_set(m, 0, y);
        return;
    case 0x0A:
        v_move(m, x, y + 1);
        return;
    default:
        v_put(m, c, 0, 0);
    }
}

/* It takes its screen (NDM_SEAMLESS): its text pages writable from here, the terminal's alternate screen next
   (ndm_read). */
static void take_screen(struct ndm *m)
{
    u32 k;

    if (!m->screen || !m->line)
        return;
    m->line = 0;
    for (k = 0; k < TEXT_PAGES; k++) {
        mm_space_set(m->space, TEXT_BASE + (k << 12), m->tframe[k] | 1u | MM_W | MM_U);
        invlpg(TEXT_BASE + (k << 12));          /* (its DPMI client's space may be the loaded one: the same table) */
    }
}

/* What the program writes on its console: on its screen; to its stream as well while its screen isn't what is
   shown (a stream's machine, or a seamless one's before it takes the screen). */
static void v_out(struct ndm *m, const char *s, u32 n)
{
    u32 i;

    for (i = 0; i < n; i++)                     /* (in a graphics mode: DOS's colour 7, as its CON asks) */
        if (m->full) {                          /* (full-screen: the card's own teletype, N6f) */
            struct rmregs r;

            memset(&r, 0, sizeof r);
            r.eax = 0x0E00 | (u8)s[i], r.ebx = 0x0007;
            nds_int(0x10, &r, NDS_NONE, 0, 0);
        } else if (gfx(m))
            g_tty(m, (u8)s[i], 7);
        else
            v_tty(m, (u8)s[i]);
    if (!m->screen || m->line) {
        if (m->split && m->dos.out_handle == 2)
            say_err(m, s, n);
        else
            say(m, s, n);
    }
}

/* A text mode set (00h): 0 and 1 40 columns, 2, 3 and 7 80 (7 as 3: a colour screen), 25 rows of 8x16, the screen
   cleared unless bit 7 says not. 0: not a text mode (graphics: N6e and N6f's). */
static int v_mode(struct ndm *m, u32 mode)
{
    u32 md = mode & 0x7F, cols, k;
    u8 *b = m->mem + 0x400;

    if (md > 3 && md != 7)
        return 0;
    cols = md <= 1 ? 40 : 80;
    b[0x49] = (u8)md;
    b[0x4A] = (u8)cols, b[0x4B] = 0;
    b[0x4C] = 0, b[0x4D] = cols == 40 ? 0x08 : 0x10;
    b[0x60] = 0x07, b[0x61] = 0x06;
    b[0x84] = 24, b[0x85] = 16;
    b[0x62] = 0;
    cur_set(m, 0, 0);
    if (!(mode & 0x80))
        for (k = 0; k < (TEXT_PAGES << 12); k += 2)
            m->mem[TEXT_BASE + k] = ' ', m->mem[TEXT_BASE + k + 1] = 0x07;
    return 1;
}

/* ---- its graphics (N6e) */

static int gfx(const struct ndm *m) { return m->vga.st.kind != VGA_TEXT; }

/* ---- full-screen (N6f): the PC's own card, its BIOS through the system VM (ndscreen.c) */

static struct ndm *screen_m;                    /* (the machine with the screen: for the keyboard's interrupt) */

/* (N6g.5) Its PIT between the kernel's ticks: at a tick, where the measure starts; at a read or a latch of its
   count, the counts since (the TSC's microseconds, or the PC's own channel 0 as vjoy.c reads it), at most a tick's.
   Before, the count stood still for a tick, a millisecond: JOYTEST timed the joystick's one-shots as 0 or 976 us
   in a machine (the joy suite's v86 case). */
static void pit_base(struct ndm *m)
{
    if (joy_tsc_mhz()) {
        m->pit_tsc = (u32)ktsc();
        m->pit_how = 1;
    } else if (joy_pit_free()) {
        m->pit_real = joy_pit_count();
        m->pit_how = 2;
    } else
        m->pit_how = 0;
}

static void pit_fine(struct ndm *m)
{
    u32 c = 0, mhz = joy_tsc_mhz();

    if (m->pit_how == 1 && mhz)
        c = ((u32)ktsc() - m->pit_tsc) / mhz * 1193u / 1000u;
    else if (m->pit_how == 2 && joy_pit_free())
        c = (u16)(m->pit_real - joy_pit_count());           /* (mode 2 counts down) */
    if (c > VPIT_HZ / 1024 * 16)                /* (2026-12-14: 16 ms, not one tick's 1 ms. A kernel tick late (the
                                                   486 under load) left the measure at its cap, and two reads 2,000
                                                   port reads apart the same, mid-period; the periods it passes are
                                                   given early now and not again at the tick (vpit_due, carry), and
                                                   16 ms is well inside the PC's own count's 55 ms wrap) */
        c = VPIT_HZ / 1024 * 16;
    vpit_fine(&m->pit, c);
}

/* (N6g.5) The machine the PC's keyboard and mouse are (and the kill hotkey's): the one with the screen; else, while
   the system VM runs no job of its own (glos run's: as before), the foreground machine (fg_m) */
static struct ndm *fg_or_screen(void)
{
    return screen_m ? screen_m : fg_m && !agent_busy() ? fg_m : 0;
}

/* (N6g.5) Whose the game port is: the machine a window's focus says (NDOS FOCUS); with none said, the one with the
   PC's screen, or the only machine running (a game started over SSH, or full-screen from the desktop: no window
   focus to say it; the joy suite's v86 case read nothing) */
static int joy_mine(const struct ndm *m)
{
    const struct ndm *k;
    int n = 0;

    if (focus)
        return focus == m;
    if (screen_m)
        return screen_m == m;
    for (k = machines; k; k = k->next)
        if (!k->done && !k->stop)
            n++;
    return n == 1;
}

/* A0000h-BFFFFh in its space: the card's memory (on), or its own frames again (A0000h's and B0000h's if it took
   them, its text screen's), the rest unmapped. */
static void screen_map(struct ndm *m, int on)
{
    u32 lin, k;

    for (lin = 0xA0000; lin < 0xC0000; lin += 0x1000) {
        u32 own = 0;

        k = (lin - 0xA0000) >> 12;
        if (lin < 0xB0000)
            own = m->aframe[k];
        else if (lin < TEXT_BASE)
            own = m->hframe[k - 16];
        else
            own = m->tframe[k - 24];
        mm_space_set(m->space, lin, on ? lin | 1u | MM_W | MM_U : own ? own | 1u | MM_W | MM_U : 0);
        invlpg(lin);                            /* (its client's space may be the loaded one: the same table) */
    }
}

/* The BIOS's video data, as the card's BIOS left it, in its own (programs read the mode, the columns, the
   cursor there). */
static void full_bda(struct ndm *m)
{
    nds_bda(m->mem + 0x449, m->mem + 0x484);
}

/* It takes the screen: 0, or -1 (another has it; a session has it). */
static int full_take(struct ndm *m)
{
    u32 f;

    if (m->full)
        return 0;
    if (nds_take(m->id) != 0)
        return -1;
    screen_map(m, 1);
    f = irq_save();
    m->full = 1, m->aux_n = 0;
    screen_m = m;
    if (current->ctx == m)
        cpu_io_status(1);                       /* (its status port its own now: host.c's switches keep it so) */
    irq_restore(f);
    if (!vkbc_vmouse_on()) {                    /* (the PS/2 mouse's reports on, for its INT 33h, if GLOS's own
                                                   INT 33h hasn't them on already; off again at the end) */
        vkbc_vmouse(1);
        m->mouse_on = 1;
    }
    kprintf("GLOS-NDOS full prog=%s id=%u\n", m->name, m->id);
    return 0;
}

static void full_give(struct ndm *m)
{
    u32 f;

    vesa_glos_off(m);                           /* (N6g.5: GLOS's own mode, and its zoom, off with the screen) */
    f = irq_save();

    if (screen_m == m)
        screen_m = 0;
    m->full = 0, m->full_alt = 0, m->vesa_mode = 0;
    cpu_io_status(0);                           /* (the card the desktop's again: its status read trapped) */
    irq_restore(f);
    if (m->mouse_on) {
        vkbc_vmouse(0);
        m->mouse_on = 0;
    }
    screen_map(m, 0);
    nds_give(m->id);
    if (display_radeon_leave(1, 1, m->cp_mark) != 0)    /* (2026-12-18: a Radeon's CP and write-backs off before
                                                   its memory goes: DOS-GL's rings are in it) */
        kprintf("GLOS-WARN radeon end prog=%s: the engine reset\n", m->name);
    agp_put_back(m, 1);                         /* (N6g.6c) */
}

/* Switched away from (Ctrl+Alt+Tab, on its own thread at a safe point: N6f.2): the card's state kept, the screen
   the desktop's (or text) again, paused until it is brought back (its thread asleep: no ticks, its Sound Blaster
   silent), or ended. Back: the screen taken, the mode set by the card's BIOS (its memory kept: it is all written
   next), the state put back; its clock left behind, as a paused PC's would be. */
static void full_switch(struct ndm *m)
{
    struct rmregs r;
    u32 fl = irq_save(), f;

    sti();                                      /* (each way out cli()s before irq_restore, which turns them on only:
                                                   turn() comes here on the trap path's way back, N6g.6b review) */
    m->sw_req = 0;
    if (!m->full || (m->vesa_mode ? vesa_keep(m) : vga_save_vm(&m->vs)) != 0) {
        if (m->full)
            kprintf("GLOS-NDOS full prog=%s away=refused (no memory)\n", m->name);
        cli();
        irq_restore(fl);
        return;
    }
    f = irq_save();
    if (screen_m == m)
        screen_m = 0;
    m->full = 0, m->away = 1, m->away_at = timer_ticks();
    cpu_io_status(0);
    irq_restore(f);
    if (m->mouse_on) {
        vkbc_vmouse(0);
        m->mouse_on = 0;
    }
    screen_map(m, 0);
    nds_give_away(m->id);                       /* (its CP kept: it comes back, 2026-12-18) */
    if (display_radeon_leave(0, 1, m->cp_mark) != 0)    /* (2026-12-18: a Radeon's ring drained before its AGP goes
                                                   off, its CP marked: at its end while away, off if still its) */
        kprintf("GLOS-WARN radeon away prog=%s: the engine reset\n", m->name);
    agp_put_back(m, 0);                         /* (N6g.6c: its AGP off while it is away, the engine quiet first) */
    kprintf("GLOS-NDOS full prog=%s id=%u away\n", m->name, m->id);
    for (;;) {
        while (!m->sw_req && !m->stop)
            thread_wait(waitq_named(&m->pq, "machine"), 0);
        if (m->stop)
            break;
        m->sw_req = 0;
        if (nds_take(m->id) == 0)
            break;                              /* (another machine has the screen: still away) */
    }
    if (m->stop) {
        cli();
        irq_restore(fl);
        return;                                 /* (turn() ends it; its kept state goes with it) */
    }
    if (m->vesa_mode) {
        vesa_back(m);                           /* (N6f.4b) */
    } else {
        memset(&r, 0, sizeof r);
        r.eax = (m->mem[0x449] & 0x7F) | 0x80;  /* (its mode, the BIOS's data as the card's BIOS left it) */
        nds_int(0x10, &r, NDS_NONE, 0, 0);
        vga_restore_vm(&m->vs);
        vga_saved_free(&m->vs);
    }
    agp_again(m);                               /* (N6g.6c: its AGP as it had it, before it runs) */
    screen_map(m, 1);
    m->mem[0x417] &= (u8)~0x0C;                 /* (Ctrl and Alt: their releases went elsewhere) */
    m->pit.at = timer_ticks(), m->owed = 0;
    f = irq_save();
    m->full = 1, m->away = 0, m->aux_n = 0;
    screen_m = m;
    if (current->ctx == m)
        cpu_io_status(1);
    irq_restore(f);
    if (!vkbc_vmouse_on()) {
        vkbc_vmouse(1);
        m->mouse_on = 1;
    }
    kprintf("GLOS-NDOS full prog=%s id=%u back after=%u\n", m->name, m->id, timer_ticks() - m->away_at);
    cli();
    irq_restore(fl);
}

/* ---- VESA (N6f.4): the card's VBE through the system VM. 4F00h's and 4F01h's blocks carried, their far pointers
   made the machine's (4F00h's mode list and strings copied into its own block's spare room; 4F01h's window function
   GLOS's, in its BIOS page); a VESA mode set takes the screen; a mode under 100h is INT 10h 00h's. */

static void vesa_rm(const struct trapframe *tf, struct rmregs *r)
{
    memset(r, 0, sizeof *r);
    r->eax = tf->eax, r->ebx = tf->ebx, r->ecx = tf->ecx, r->edx = tf->edx;
    r->esi = tf->esi, r->edi = tf->edi, r->ebp = tf->ebp;
    r->es = (u16)tf->v86_es, r->ds = (u16)tf->v86_ds;
}

/* 4F00h's far pointer at buf[at] made the machine's: into its own block (es:di) if the BIOS pointed into the
   system VM's copy of it, else what it points at (a mode list to FFFFh, or a string) copied to buf[*room...]. */
static void vesa_ptr(u8 *buf, u32 at, u32 len, u32 *room, u32 end, u32 es, u32 di, int list)
{
    u32 sys = nds_last_buf(), seg = buf[at + 2] | (u32)buf[at + 3] << 8, off = buf[at] | (u32)buf[at + 1] << 8;
    u32 from = (seg << 4) + off, base = ((sys >> 16) << 4) + (sys & 0xFFFF), n = 0, k;

    if (!seg && !off)
        return;
    if (from >= base && from < base + len) {
        k = di + (from - base);
    } else {
        k = di + *room;
        while (*room + n + (list ? 2 : 1) <= end) {
            u8 c0 = vm_rd8(from + n), c1 = list ? vm_rd8(from + n + 1) : 0;

            buf[*room + n] = c0;
            if (list)
                buf[*room + n + 1] = c1;
            n += list ? 2 : 1;
            if (list ? (c0 == 0xFF && c1 == 0xFF) : !c0)
                break;
        }
        *room += n;
    }
    buf[at] = (u8)k, buf[at + 1] = (u8)(k >> 8), buf[at + 2] = (u8)es, buf[at + 3] = (u8)(es >> 8);
}

static void vesa_video(struct ndm *m, struct trapframe *tf)
{
    u32 al = tf->eax & 0xFF, at, k, len, mode, room;
    struct rmregs r;
    u8 buf[NDS_BIG];

    vesa_rm(tf, &r);
    switch (al) {
    case 0x00:                                  /* the controller's block at ES:DI: 512 bytes asked for by "VBE2" */
        at = lin_of(tf->v86_es, tf->edi);
        len = rd8(at) == 'V' && rd8(at + 1) == 'B' && rd8(at + 2) == 'E' && rd8(at + 3) == '2' ? 512 : 256;
        memset(buf, 0, 512);
        for (k = 0; k < 4; k++)
            buf[k] = rd8(at + k);
        if (nds_int(0x10, &r, NDS_ESDI, buf, 512) != 0 || (r.eax & 0xFFFF) != 0x004F)
            break;
        room = len == 512 ? 0x100 : 0x22;       /* (the spare: VBE 2's OEM data, or 1.2's reserved bytes) */
        vesa_ptr(buf, 0x0E, 512, &room, len, tf->v86_es & 0xFFFF, tf->edi & 0xFFFF, 1);
        if (m->dpmi) {                          /* (N6g.5: GLOS's own numbers after the BIOS's, display modes M7's, for
                                                   a DPMI program; the list made again in the spare room) */
            u16 nums[192], own[64];
            u32 n = 0, no, i, j, off = (u32)(buf[0x0E] | buf[0x0F] << 8) - (tf->edi & 0xFFFF);

            for (i = off; i + 1 < len && n < 127; i += 2) {
                u32 v = buf[i] | (u32)buf[i + 1] << 8;
                if (v == 0xFFFF)
                    break;
                nums[n++] = (u16)v;
            }
            no = display_dos_modes(own, 64);
            for (i = 0; i < no && n < 191; i++) {
                for (j = 0; j < n && nums[j] != own[i]; j++)
                    ;
                if (j == n)
                    nums[n++] = own[i];
            }
            if (no && room + 2 * (n + 1) <= len) {
                for (i = 0; i < n; i++)
                    buf[room + 2 * i] = (u8)nums[i], buf[room + 2 * i + 1] = (u8)(nums[i] >> 8);
                buf[room + 2 * n] = 0xFF, buf[room + 2 * n + 1] = 0xFF;
                k = (tf->edi & 0xFFFF) + room;
                buf[0x0E] = (u8)k, buf[0x0F] = (u8)(k >> 8);
                buf[0x10] = (u8)tf->v86_es, buf[0x11] = (u8)(tf->v86_es >> 8);
                room += 2 * (n + 1);
            }
        }
        vesa_ptr(buf, 0x06, 512, &room, len, tf->v86_es & 0xFFFF, tf->edi & 0xFFFF, 0);
        if (len == 512 && buf[5] >= 2)
            for (k = 0x16; k <= 0x1E; k += 4)
                vesa_ptr(buf, k, 512, &room, len, tf->v86_es & 0xFFFF, tf->edi & 0xFFFF, 0);
        m->vram = (u32)(buf[0x12] | buf[0x13] << 8) << 16;
        for (k = 0; k < len; k++)
            wr8(at + k, buf[k]);
        break;
    case 0x01:                                  /* a mode's block at ES:DI: its window function made GLOS's */
        at = lin_of(tf->v86_es, tf->edi);
        memset(buf, 0, 256);
        if (vesa_glos_call(m, &r, buf, 256) != 0)  /* (N6g.5: GLOS's own modes too) */
            break;
        if (buf[0x0C] | buf[0x0D] | buf[0x0E] | buf[0x0F])
            buf[0x0C] = (u8)BIOS_WINFN, buf[0x0D] = (u8)(BIOS_WINFN >> 8), buf[0x0E] = 0x00, buf[0x0F] = 0xF0;
        if ((buf[0] & 0x80) && (buf[0x28] | buf[0x29] | buf[0x2A] | buf[0x2B]))
            m->lfb_base = buf[0x28] | (u32)buf[0x29] << 8 | (u32)buf[0x2A] << 16 | (u32)buf[0x2B] << 24;
        for (k = 0; k < 256; k++)
            wr8(at + k, buf[k]);
        if (m->lfb_base && !m->vram) {          /* (the card's memory, for DPMI 0800h's limit: 4F00h's, asked here
                                                   when the program didn't) */
            struct rmregs q;

            memset(&q, 0, sizeof q);
            memset(buf, 0, 512);
            memcpy(buf, "VBE2", 4);
            q.eax = 0x4F00;
            if (nds_int(0x10, &q, NDS_ESDI, buf, 512) == 0 && (q.eax & 0xFFFF) == 0x004F)
                m->vram = (u32)(buf[0x12] | buf[0x13] << 8) << 16;
        }
        break;
    case 0x02:                                  /* a mode set: BX's mode (bit 14 its linear frame buffer, bit 15
                                                   its memory kept) */
        mode = tf->ebx & 0x1FF;
        vesa_glos_off(m);                       /* (N6g.5: another mode now; GLOS's set again below if it is one) */
        if (mode < 0x100) {                     /* (a VGA mode: INT 10h 00h's way) */
            tf->eax = (tf->eax & 0xFFFF0000u) | (mode & 0x7F) | ((tf->ebx & 0x8000) ? 0x80 : 0);
            video(m, tf);
            LO16(tf->eax, 0x004F);
            return;
        }
        if (full_take(m) != 0) {
            LO16(tf->eax, 0x014F);
            return;
        }
        vesa_glos_call(m, &r, 0, 0);            /* (N6g.5: one of GLOS's own by its base and its timing) */
        if ((r.eax & 0xFFFF) == 0x004F) {
            m->vesa_mode = (u16)mode;
            m->vesa_lfb = (tf->ebx & 0x4000) != 0;
            vvga_mode(&m->vga, 0x7F);           /* (no window shows it) */
            kprintf("GLOS-NDOS full prog=%s id=%u vesa=%03x%s%s\n", m->name, m->id, mode,
                    (tf->ebx & 0x4000) ? " lfb" : "", m->vesa_glos ? " glos" : "");
        }
        full_bda(m);
        break;
    case 0x03:                                  /* the mode now */
        if (!m->full) {
            LO16(tf->eax, 0x004F), LO16(tf->ebx, m->mem[0x449]);
            return;
        }
        if (m->vesa_mode) {
            LO16(tf->eax, 0x004F), LO16(tf->ebx, m->vesa_mode | (m->vesa_lfb ? 0x4000 : 0));
            return;
        }
        nds_int(0x10, &r, NDS_NONE, 0, 0);
        break;
    case 0x05: case 0x06: case 0x07: case 0x08:  /* the window, the scan line, the display's start, the DAC's width */
        if (!m->full) {
            LO16(tf->eax, 0x014F);
            return;
        }
        vesa_glos_call(m, &r, 0, 0);            /* (N6g.5: GLOS's while its own mode is on) */
        break;
    case 0x09: {                                /* the palette's entries at ES:DI, 4 bytes each, 64 at a time */
        u32 first = tf->edx & 0xFFFF, count = tf->ecx & 0xFFFF, n, get = (tf->ebx & 0xFF) == 1;

        if (!m->full) {
            LO16(tf->eax, 0x014F);
            return;
        }
        at = lin_of(tf->v86_es, tf->edi);
        while (count) {
            n = count > 64 ? 64 : count;
            if (!get)
                for (k = 0; k < n * 4; k++)
                    buf[k] = rd8(at + k);
            r.eax = 0x4F09, r.ecx = n, r.edx = first;
            if (nds_int(0x10, &r, NDS_ESDI, buf, n * 4) != 0 || (r.eax & 0xFFFF) != 0x004F)
                break;
            if (get)
                for (k = 0; k < n * 4; k++)
                    wr8(at + k, buf[k]);
            first += n, count -= n, at += n * 4;
        }
        break;
    }
    default:                                    /* (4F04h's state, 4F0Ah's protected-mode table, DDC, power: not
                                                   carried: "failed") */
        LO16(tf->eax, 0x014F);
        return;
    }
    tf->eax = (tf->eax & 0xFFFF0000u) | (r.eax & 0xFFFF);
    tf->ebx = (tf->ebx & 0xFFFF0000u) | (r.ebx & 0xFFFF);
    tf->ecx = (tf->ecx & 0xFFFF0000u) | (r.ecx & 0xFFFF);
    tf->edx = (tf->edx & 0xFFFF0000u) | (r.edx & 0xFFFF);
}

/* ---- (N6f.4b) a VESA mode switched away from: its frame buffer's first two pages (a program's two buffers, as
   most flip), at most the card's memory and 8 MB, kept in frames of the kernel's; by its linear frame buffer if it
   set the mode with one, else window A's 64 KB at a time. */

static void vesa_free(struct ndm *m)
{
    u32 k;

    for (k = 0; m->vk_frames && k < m->vk_n; k++)
        if (m->vk_frames[k])
            pmm_free(m->vk_frames[k]);
    if (m->vk_frames)
        kfree(m->vk_frames);
    m->vk_frames = 0, m->vk_n = 0;
}

static int vesa_call(struct rmregs *r, u8 *buf, u32 len)
{
    return nds_int(0x10, r, buf ? NDS_ESDI : NDS_NONE, buf, len) == 0 && (r->eax & 0xFFFF) == 0x004F ? 0 : -1;
}

/* (N6g.5) The card's VBE for a machine, GLOS's own modes too (display modes M7's for a machine's DPMI program:
   display_dos_*): 4F01h and 4F02h of one of GLOS's numbers by its base's and GLOS's own timing; 4F03h and 4F05h to
   4F07h while one is on, GLOS's. As vesa_call: 0, or -1. */
static int vesa_glos_call(struct ndm *m, struct rmregs *r, u8 *buf, u32 len)
{
    u32 ax = r->eax & 0xFFFF, num, bx;

    if (ax == 0x4F01 && m->dpmi && display_dos_mode(num = r->ecx & 0xFFFF, 0, 0)) {
        r->ecx = (u32)display_dos_mode(num, 0, 0);
        if (vesa_call(r, buf, len) != 0)
            return -1;
        display_dos_info(num, buf);
        return 0;
    }
    if (ax == 0x4F02 && m->dpmi && display_dos_mode(num = r->ebx & 0x1FF, &bx, r->ebx)) {
        r->ebx = bx;
        if (vesa_call(r, 0, 0) != 0)
            return -1;
        if (display_dos_own(num) != 0) {
            r->eax = (r->eax & 0xFFFF0000u) | 0x014F;
            return -1;
        }
        m->vesa_glos = 1;
        return 0;
    }
    if (m->vesa_glos && display_dos_regs(r))
        return (r->eax & 0xFFFF) == 0x004F ? 0 : -1;
    return vesa_call(r, buf, len);
}

/* (N6g.5) Its mode set by the BIOS, or the screen given back: GLOS's own mode off (the zoom a BIOS leaves taken off) */
static void vesa_glos_off(struct ndm *m)
{
    if (m->vesa_glos) {
        m->vesa_glos = 0;
        display_dos_off();
    }
}

/* (2026-12-11) The switch's card work is the VM thread's (nds_run), in one turn each way, as glos shot's capture is:
   from the machine's thread, a shot in between moved window A's one bank register under its copy (ndswitch v-desk,
   1-2 KB never written back), and shot's GC, sequencer and DAC index writes could split a save's or restore's.
   Its frame buffer copied out of the card (out) or back in: through the LFB's pages, or window A by banks (4F05h
   by nds_vm_int, the VM thread's own). */
static void vesa_copy(struct ndm *m, int out)
{
    u32 off, k;
    struct rmregs r;

    for (k = 0, off = 0; k < m->vk_n; k++, off += 4096) {
        u8 *frame = kmap(m->vk_frames[k]), *card;

        if (m->vesa_lfb && m->lfb_base) {
            card = kmap(m->lfb_base + off);
            memcpy(out ? frame : card, out ? card : frame, 4096);
            kunmap(card);
        } else {
            u32 bank = off >> 16, at = off & 0xFFFF;

            if (!at) {                          /* (a new 64 KB window: its place in the granularity's units) */
                memset(&r, 0, sizeof r);
                r.eax = 0x4F05, r.ebx = 0, r.edx = bank * (64u / (m->vk_gran ? m->vk_gran : 64));
                nds_vm_int(0x10, &r);
            }
            card = vm_ptr(((u32)m->vk_seg << 4) + at);
            memcpy(out ? frame : card, out ? card : frame, 4096);
        }
        kunmap(frame);
    }
}

static void keep_card(void *arg)                /* (nds_run's: the DAC and the frame buffer out) */
{
    struct ndm *m = arg;
    u32 k;

    outb(0x3C7, 0);
    for (k = 0; k < 256; k++)
        m->vk_dac[k][0] = inb(0x3C9), m->vk_dac[k][1] = inb(0x3C9), m->vk_dac[k][2] = inb(0x3C9);
    vesa_copy(m, 1);
}

static void back_card(void *arg)                /* (... and back in, then the DAC) */
{
    struct ndm *m = arg;
    u32 k;

    vesa_copy(m, 0);
    outb(0x3C8, 0);
    for (k = 0; k < 256; k++)
        outb(0x3C9, m->vk_dac[k][0]), outb(0x3C9, m->vk_dac[k][1]), outb(0x3C9, m->vk_dac[k][2]);
}

struct vga_turn { struct vga_saved *vs; int r; };
static void vga_save_turn(void *arg) { struct vga_turn *t = arg; t->r = vga_save(t->vs); }
static void vga_restore_turn(void *arg) { vga_restore(((struct vga_turn *)arg)->vs); }

static int vga_save_vm(struct vga_saved *vs)    /* (a VGA mode's state, kept by the VM thread: 0, or -1) */
{
    struct vga_turn t = { vs, -1 };

    return nds_run(vga_save_turn, &t) == 0 ? t.r : -1;
}

static void vga_restore_vm(struct vga_saved *vs)
{
    struct vga_turn t = { vs, 0 };

    nds_run(vga_restore_turn, &t);
}

static int vesa_keep(struct ndm *m)
{
    struct rmregs r;
    u8 mi[256];
    u32 k;

    memset(&r, 0, sizeof r);
    r.eax = 0x4F01, r.ecx = m->vesa_mode;
    memset(mi, 0, sizeof mi);
    if (vesa_glos_call(m, &r, mi, 256) != 0)    /* (N6g.5: GLOS's own mode's described too) */
        return -1;
    m->vk_gran = (u16)(mi[4] | mi[5] << 8), m->vk_seg = (u16)(mi[8] | mi[9] << 8);
    m->vk_pitch = (u16)(mi[0x10] | mi[0x11] << 8), m->vk_xres = (u16)(mi[0x12] | mi[0x13] << 8);
    m->vk_yres = (u16)(mi[0x14] | mi[0x15] << 8);
    memset(&r, 0, sizeof r);
    r.eax = 0x4F07, r.ebx = 0x0001;             /* (the display's start) */
    vesa_glos_call(m, &r, 0, 0);
    m->vk_cx = (u16)r.ecx, m->vk_cy = (u16)r.edx;
    memset(&r, 0, sizeof r);
    r.eax = 0x4F05, r.ebx = 0x0100;             /* (window A's place) */
    vesa_call(&r, 0, 0);
    m->vk_win = (u16)r.edx;
    memset(&r, 0, sizeof r);
    r.eax = 0x4F08, r.ebx = 0x0001;             /* (the DAC's width) */
    m->vk_dac8 = vesa_call(&r, 0, 0) == 0 && ((r.ebx >> 8) & 0xFF) == 8;
    m->vk_bytes = (u32)m->vk_pitch * m->vk_yres * 2;
    if (m->vram && m->vk_bytes > m->vram)
        m->vk_bytes = m->vram;
    if (m->vk_bytes > 8u << 20)
        m->vk_bytes = 8u << 20;
    m->vk_n = (m->vk_bytes + 4095) / 4096;
    if (!m->vk_n || !(m->vk_frames = kmalloc(m->vk_n * sizeof *m->vk_frames)))
        return -1;
    memset(m->vk_frames, 0, m->vk_n * sizeof *m->vk_frames);
    for (k = 0; k < m->vk_n; k++)
        if (!(m->vk_frames[k] = pmm_alloc())) {
            vesa_free(m);
            return -1;
        }
    if (nds_run(keep_card, m) != 0) {           /* (the DAC and the frame buffer: the VM thread's) */
        vesa_free(m);
        return -1;
    }
    kprintf("GLOS-NDOS full prog=%s vesa=%03x kept=%u KB%s\n", m->name, m->vesa_mode, m->vk_bytes >> 10,
            m->vesa_lfb ? " lfb" : " banked");
    return 0;
}

static void vesa_back(struct ndm *m)
{
    struct rmregs r;

    memset(&r, 0, sizeof r);
    r.eax = 0x4F02, r.ebx = m->vesa_mode | 0x8000 | (m->vesa_lfb ? 0x4000 : 0);   /* (its memory: written next) */
    m->vesa_glos = 0;
    vesa_glos_call(m, &r, 0, 0);                /* (N6g.5: GLOS's own mode by its base and timing again) */
    if (m->vk_dac8) {
        memset(&r, 0, sizeof r);
        r.eax = 0x4F08, r.ebx = 0x0800;
        vesa_call(&r, 0, 0);
    }
    nds_run(back_card, m);                      /* (the frame buffer and the DAC: the VM thread's) */
    memset(&r, 0, sizeof r);
    r.eax = 0x4F07, r.ebx = 0x0000, r.ecx = m->vk_cx, r.edx = m->vk_cy;
    vesa_glos_call(m, &r, 0, 0);
    memset(&r, 0, sizeof r);
    r.eax = 0x4F05, r.ebx = 0x0000, r.edx = m->vk_win;
    vesa_call(&r, 0, 0);
    full_bda(m);
    vesa_free(m);
}

/* (N6g.5) The PC's display card, as pci_lfb_range finds it: found once, as its BARs never move while GLOS runs.
   pci_lfb_range sizes the BARs by writing them (six PCI configuration accesses each, the card's frame buffer off its
   address meanwhile): asked on every port a full-screen machine touched (card_port), mode X's plane writes made
   each shot over SSH take 18 s and not 1.4 (ndswitch x-desk, 2026-12-09). */
static const struct pci_dev *ndm_card(void)
{
    static const struct pci_dev *card;
    static u8 known;
    u32 base;

    if (!known) {
        const struct pci_dev *c = 0;

        if (!pci_lfb_range(&base, &c))
            c = 0;
        card = c;
        known = 1;
    }
    return card;
}

/* DPMI 0800h for a machine's client (dpmi/mem.c): 1 if [phys, phys + size) is its card's linear frame buffer while
   it has the screen (N6f.4). */
int ndm_lfb_ok(u32 phys, u32 size)
{
    struct ndm *m = machine();
    const struct pci_dev *card = 0;
    u32 k;

    if (!m || phys + size <= phys)
        return 0;
    if (m->xms && xms_locked_has(m->xms, phys, size))
        return 1;                               /* (12-25: its own locked XMS block: a card's DMA ring, xms.c) */
    if (m->full && m->lfb_base && m->vram && phys >= m->lfb_base && phys + size <= m->lfb_base + m->vram)
        return 1;
    /* (N6g.2: any memory BAR of that card, its control registers too, as DOS-GL's HAL maps them; no other
       device's) */
    if (!(card = ndm_card()))
        return 0;
    for (k = 0; k < 6; k++) {
        u32 b = card->bar[k] & ~0xFu;

        if (!(card->bar[k] & 1) && b && card->bar_size[k] && phys >= b && phys + size <= b + card->bar_size[k])
            break;
    }
    if (k == 6)
        return 0;
    /* (N6g.5) Reached for before any mode set (DOS-GL maps the card's apertures first: "cannot map the card's
       apertures (DPMI 0800h)" in a machine, the games suite's Fifth Wheel and PrBoom): the program wants the card,
       so the machine takes the screen here, full-screen, as a mode set would have it. Refused if another has it. */
    if (!m->full && full_take(m) != 0)
        return 0;
    return 1;
}

/* A mode a window shows (N6e) that the card has too: text, CGA's 4, 5, 6, chained 13h. */
static int windowable(u32 mode)
{
    mode &= 0x7F;
    return mode <= 7 || mode == 0x13;
}

/* Alt+Enter in its window (N6f.3): its picture onto the card, full-screen. The mode set by the card's BIOS, its
   memory, palette and cursor copied there; 13h's as full_from_13h's. Hercules' (no VGA mode) and a mode no window
   shows: refused, said in the log. */
static void full_enter(struct ndm *m)
{
    u32 kind = m->vga.st.kind, mode = m->vga.st.mode & 0x7F, cx = m->mem[0x450], cy = m->mem[0x451], n;
    u8 shape_lo = m->mem[0x460], shape_hi = m->mem[0x461];
    struct rmregs r;

    if (m->full || m->away)
        return;
    if (kind == VGA_HGC || kind == VGA_OTHER) {
        kprintf("GLOS-NDOS full prog=%s refused (%s)\n", m->name, kind == VGA_HGC ? "hercules" : "mode");
        return;
    }
    if (kind == VGA_13H) {
        if (full_from_13h(m) == 0)
            m->full_alt = 1;
        return;
    }
    n = kind == VGA_TEXT ? v_cols(m) * v_rows(m) * 2 : 0x4000;
    if (full_take(m) != 0)
        return;
    memset(&r, 0, sizeof r);
    r.eax = mode | 0x80;                        /* (its memory: copied next) */
    nds_int(0x10, &r, NDS_NONE, 0, 0);
    memcpy(vm_ptr(0xB8000), m->mem + TEXT_BASE, n);
    if (kind == VGA_CGA4) {                     /* (its background and palette, as INT 10h 0Bh gives them) */
        memset(&r, 0, sizeof r);
        r.eax = 0x0B00, r.ebx = m->vga.st.cga_colour & 0x1F;
        nds_int(0x10, &r, NDS_NONE, 0, 0);
        r.eax = 0x0B00, r.ebx = 0x0100 | ((m->vga.st.cga_colour >> 5) & 1);
        nds_int(0x10, &r, NDS_NONE, 0, 0);
    }
    if (kind == VGA_TEXT) {                     /* (its cursor: its place and shape) */
        memset(&r, 0, sizeof r);
        r.eax = 0x0200, r.edx = cy << 8 | cx;
        nds_int(0x10, &r, NDS_NONE, 0, 0);
        r.eax = 0x0100, r.ecx = (u32)shape_hi << 8 | shape_lo;
        nds_int(0x10, &r, NDS_NONE, 0, 0);
    }
    full_bda(m);
    m->full_alt = 1;
    kprintf("GLOS-NDOS full prog=%s id=%u alt-enter mode=%02x\n", m->name, m->id, mode);
}

/* Alt+Enter on the card (N6f.3): back into its window, the card's memory and palette read into its own (13h's 64 KB
   and DAC, CGA's 16 KB, a text screen's cells and cursor) before the screen goes back. Refused (still full-screen)
   for a mode no window shows, or 13h unchained. */
static void full_window(struct ndm *m)
{
    u32 mode = m->mem[0x449] & 0x7F, k, n;
    u8 seq4;

    if (!m->full)
        return;
    outb(0x3C4, 4);
    seq4 = inb(0x3C5);
    if (!windowable(mode) || (mode == 0x13 && !(seq4 & 0x08))) {
        kprintf("GLOS-NDOS full prog=%s window refused mode=%02x\n", m->name, mode);
        return;
    }
    if (mode == 0x13) {
        if (!m->aframe[0] && vmem_take(m, m->aframe, 0xA0000, 16) != 0)
            return;
        vvga_mode(&m->vga, mode);
        memcpy(m->mem + 0xA0000, vm_ptr(0xA0000), 64000);
        m->vga.st.dac_mask = inb(0x3C6);
        outb(0x3C7, 0);
        for (k = 0; k < 256; k++)
            m->vga.st.dac[k][0] = inb(0x3C9) & 63, m->vga.st.dac[k][1] = inb(0x3C9) & 63,
            m->vga.st.dac[k][2] = inb(0x3C9) & 63;
    } else {
        vvga_mode(&m->vga, mode);
        if (mode == 4 || mode == 5)
            m->vga.st.cga_colour = m->mem[0x466];       /* (the BIOS's copy of CGA's colour register) */
        n = mode >= 4 && mode <= 6 ? 0x4000 : v_cols(m) * v_rows(m) * 2;
        memcpy(m->mem + TEXT_BASE, vm_ptr(0xB8000), n);
    }
    m->vga.st.changes++;
    full_give(m);
    kprintf("GLOS-NDOS full prog=%s id=%u window mode=%02x\n", m->name, m->id, mode);
}

/* A request at a safe point of its own thread (turn, its idle and key waits): N6f.2's switch, N6f.3's two ways. */
static void screen_req(struct ndm *m)
{
    u8 r = m->sw_req;
    u32 fl = irq_save();

    sti();
    m->sw_req = 0;
    if (r == 1)
        full_switch(m);
    else if (r == 2)
        full_enter(m);
    else if (r == 3)
        full_window(m);
    cli();
    irq_restore(fl);
}

/* Machine id full-screen (on) or back in its window (glos ndos full and window; the Terminal's ESC ] 7801 ; full
   BEL): 0, or -1 (no such machine). Made at its next safe point. */
int ndm_full(u32 id, int on)
{
    u32 f = irq_save();
    struct ndm *m;

    for (m = machines; m && m->id != id; m = m->next)
        ;
    if (m) {
        m->sw_req = on ? 2 : 3;
        thread_wake(&m->kq);
        thread_wake(&m->wq);
    }
    irq_restore(f);
    return m ? 0 : -1;
}

/* Alt+Enter on the card (vkbc.c, the keyboard's interrupt): 1 if the machine with the screen is in a mode its
   window shows (it goes back there), else 0 (the key is its program's). */
int ndm_screen_window(void)
{
    struct ndm *m = screen_m;

    if (!m || !windowable(m->mem[0x449]))
        return 0;
    m->sw_req = 3;
    thread_wake(&m->kq);
    thread_wake(&m->wq);
    return 1;
}

/* Ctrl+Alt+Tab (vkbc.c, the keyboard's interrupt): the machine with the screen switched away from, or, with none,
   the one switched away from last brought back. 1 if there was one (the key is then GLOS's). */
int ndm_screen_switch(void)
{
    struct ndm *m = screen_m, *k;
    u32 f = irq_save();

    if (!m)
        for (k = machines; k; k = k->next)
            if (k->away && !k->stop && (!m || (s32)(k->away_at - m->away_at) > 0))
                m = k;
    if (m) {
        m->sw_req = 1;
        thread_wake(&m->kq);
        thread_wake(&m->wq);
        thread_wake(&m->pq);
    }
    irq_restore(f);
    return m != 0;
}

/* A windowed 13h program unchains its memory (mode X: no window can show it): the screen taken, 13h set on the
   card, its 64 KB and its DAC copied there (the card chained still: a byte a pixel as in its own frames). 0, or -1
   (the screen is another's: it stays in its window, the write not made). */
static int full_from_13h(struct ndm *m)
{
    struct rmregs r;
    u32 k;

    if (full_take(m) != 0)
        return -1;
    memset(&r, 0, sizeof r);
    r.eax = 0x0013;
    nds_int(0x10, &r, NDS_NONE, 0, 0);
    full_bda(m);
    memcpy(vm_ptr(0xA0000), m->mem + 0xA0000, 64000);   /* (the system VM's view of the card's memory: shown
                                                   since the desktop went down) */
    outb(0x3C6, m->vga.st.dac_mask);
    outb(0x3C8, 0);
    for (k = 0; k < 256; k++)
        outb(0x3C9, m->vga.st.dac[k][0]), outb(0x3C9, m->vga.st.dac[k][1]), outb(0x3C9, m->vga.st.dac[k][2]);
    kprintf("GLOS-NDOS full prog=%s from=13h\n", m->name);
    return 0;
}

/* INT 10h while it has the screen: 1 if answered (by the card's BIOS, its buffers carried: the DAC's blocks 85
   entries at a time, a font 256 bytes at a time), 0 for its own answer (a text mode set: the screen back first,
   N6f.1's rule that text is windowed; 1130h's fonts, which the machine has no ROM to point at). */
static int full_video(struct ndm *m, struct trapframe *tf)
{
    u32 ah = (tf->eax >> 8) & 0xFF, al = tf->eax & 0xFF, k, n, at;
    struct rmregs r;
    u8 buf[NDS_BUF];
    int where = NDS_NONE;
    u32 len = 0;

    if (ah == 0x00)
        vesa_glos_off(m);                       /* (N6g.5: a BIOS mode now: GLOS's own off, its zoom with it) */
    if (ah == 0x00 && ((al & 0x7F) <= 3 || (al & 0x7F) == 7) && !m->full_alt) {
        full_give(m);                           /* (text: in its window again; not one put full-screen by
                                                   Alt+Enter, N6f.3) */
        return 0;
    }
    if (ah == 0x11 && al == 0x30)
        return 0;
    if (ah == 0x4F)
        return 0;                               /* (VESA: vesa_video, N6f.4) */
    memset(&r, 0, sizeof r);
    r.eax = tf->eax, r.ebx = tf->ebx, r.ecx = tf->ecx, r.edx = tf->edx;
    r.esi = tf->esi, r.edi = tf->edi, r.ebp = tf->ebp;
    r.es = (u16)tf->v86_es, r.ds = (u16)tf->v86_ds;
    if (ah == 0x10 && (al == 0x12 || al == 0x17)) {     /* the DAC's entries, a block at ES:DX */
        u32 first = tf->ebx & 0xFFFF, count = tf->ecx & 0xFFFF;

        at = lin_of(tf->v86_es, tf->edx);
        while (count) {
            n = count > 85 ? 85 : count;
            if (al == 0x12)
                for (k = 0; k < n * 3; k++)
                    buf[k] = rd8(at + k);
            r.eax = tf->eax, r.ebx = first, r.ecx = n;
            if (nds_int(0x10, &r, NDS_ESDX, buf, n * 3) != 0)
                break;
            if (al == 0x17)
                for (k = 0; k < n * 3; k++)
                    wr8(at + k, buf[k]);
            first += n, count -= n, at += n * 3;
        }
        full_bda(m);
        return 1;
    }
    if (ah == 0x11 && (al & 0x0F) == 0x00 && (tf->ebx >> 8 & 0xFF)) {  /* a font loaded from ES:BP, CX characters
                                                   of BH bytes from DX */
        u32 h = (tf->ebx >> 8) & 0xFF, per = NDS_BUF / h, ch = tf->edx & 0xFFFF, count = tf->ecx & 0xFFFF;

        at = lin_of(tf->v86_es, tf->ebp);
        while (count) {
            n = count > per ? per : count;
            for (k = 0; k < n * h; k++)
                buf[k] = rd8(at + k);
            r.eax = tf->eax, r.ebx = tf->ebx, r.ecx = n, r.edx = ch;
            if (nds_int(0x10, &r, NDS_ESBP, buf, n * h) != 0)
                break;
            ch += n, count -= n, at += n * h;
        }
        full_bda(m);
        return 1;
    }
    if (ah == 0x10 && (al == 0x02 || al == 0x09))       /* the 16 palette registers and the border, at ES:DX */
        where = NDS_ESDX, len = 17;
    else if (ah == 0x13)                        /* a string at ES:BP (bit 1: an attribute after each character) */
        where = NDS_ESBP, len = (tf->ecx & 0xFFFF) * (al & 2 ? 2 : 1);
    else if (ah == 0x1B)                        /* the state's 64 bytes, at ES:DI */
        where = NDS_ESDI, len = 64;
    if (len > NDS_BUF)
        len = NDS_BUF;
    at = where == NDS_ESDX ? lin_of(tf->v86_es, tf->edx) : where == NDS_ESBP ? lin_of(tf->v86_es, tf->ebp)
       : lin_of(tf->v86_es, tf->edi);
    if (where != NDS_NONE && !(ah == 0x10 && al == 0x09) && ah != 0x1B)
        for (k = 0; k < len; k++)
            buf[k] = rd8(at + k);
    if (nds_int(0x10, &r, where, buf, len) != 0) {
        kprintf("GLOS-NDOS full prog=%s int10=%04x no-answer\n", m->name, tf->eax & 0xFFFF);
        return 1;
    }
    if (where != NDS_NONE && ((ah == 0x10 && al == 0x09) || ah == 0x1B))
        for (k = 0; k < len; k++)
            wr8(at + k, buf[k]);
    tf->eax = (tf->eax & 0xFFFF0000u) | (r.eax & 0xFFFF);
    tf->ebx = (tf->ebx & 0xFFFF0000u) | (r.ebx & 0xFFFF);
    tf->ecx = (tf->ecx & 0xFFFF0000u) | (r.ecx & 0xFFFF);
    tf->edx = (tf->edx & 0xFFFF0000u) | (r.edx & 0xFFFF);
    tf->eflags = (tf->eflags & ~1u) | (r.flags & 1u);
    full_bda(m);
    return 1;
}

/* A set 1 byte from the PC's keyboard as a BIOS's INT 09h takes it, for INT 16h: the shift flags at 0040:0017h
   and a key with its character ([region] layout's, in its code page) into its DOS's buffer. The function keys with
   Shift, Ctrl or Alt as the BIOS gives them; an Alt key its code alone. */
static void raw_key(struct ndm *m, u8 b)
{
    u8 *f = m->mem + 0x417;
    u32 code = b & 0x7F, ext = m->kext, shift, ctrl, alt, ch;
    int brk = (b & 0x80) != 0, layout = kcfg_layout(), byte;

    if (b == 0xE0 || b == 0xE1) {
        m->kext = 1;
        return;
    }
    m->kext = 0;
    switch (code) {
    case 0x2A: case 0x36:                       /* (the left and right Shift; an E0 one is a fake: none) */
        if (!ext)
            *f = (u8)(brk ? *f & ~(code == 0x2A ? 2 : 1) : *f | (code == 0x2A ? 2 : 1));
        return;
    case 0x1D:
        *f = (u8)(brk ? *f & ~4 : *f | 4);
        return;
    case 0x38:
        if (ext && keymap_altgr(layout)) {      /* (N6g.5: the right Alt is AltGr there, a key of its own, no Alt:
                                                   glos type's "cafe" with its acute on the UK layout, the input suite) */
            m->kaltgr = (u8)!brk;
            return;
        }
        *f = (u8)(brk ? *f & ~8 : *f | 8);
        return;
    case 0x3A: case 0x45: case 0x46:            /* (Caps, Num and Scroll Lock: a press toggles) */
        if (!brk && !(ext && code == 0x46))
            *f ^= (u8)(code == 0x3A ? 0x40 : code == 0x45 ? 0x20 : 0x10);
        return;
    }
    if (brk)
        return;
    shift = (*f & 3) != 0, ctrl = (*f & 4) != 0, alt = (*f & 8) != 0;
    if (code >= 0x3B && code <= 0x44) {         /* F1-F10 */
        dos_key_push(&m->dos, (code + (alt ? 0x2D : ctrl ? 0x23 : shift ? 0x19 : 0)) << 8);
        return;
    }
    if (code == 0x57 || code == 0x58) {         /* F11, F12 */
        dos_key_push(&m->dos, ((code == 0x57 ? 0x85 : 0x86) + (alt ? 6 : ctrl ? 4 : shift ? 2 : 0)) << 8);
        return;
    }
    if (ext && code >= 0x47 && code <= 0x53) {  /* (the grey keys: arrows, Home, End, Insert, Delete) */
        dos_key_push(&m->dos, code << 8);
        return;
    }
    ch = keymap_char_in(layout, ext ? 0x100 | code : code, (int)shift, (int)ctrl, (int)alt, m->kaltgr,
                        (*f & 0x40) != 0, (*f & 0x20) != 0);
    if (alt || !ch) {                           /* (Alt with a key, or a key with no character: its code alone) */
        if (code)
            dos_key_push(&m->dos, code << 8);
        return;
    }
    byte = ch < 0x80 ? (int)ch : cp_byte(kcfg_region()->codepage ? kcfg_region()->codepage : 437, ch);
    if (byte >= 0)
        dos_key_push(&m->dos, code << 8 | (u32)byte);
}

/* A byte from the PC's keyboard while a machine has the screen (vkbc.c, its interrupt): 1 if that machine's. Its
   8042 has it as it came (programs that read port 60h), and INT 16h its key. */
int ndm_screen_key(u8 b)
{
    struct ndm *m = fg_or_screen();             /* (N6g.5: else the foreground machine's, no desktop being up) */

    if (!m)
        return 0;
    if (!m->kseen) {
        m->kseen = 1;
        kprintf("GLOS-NDOS full key=%02x prog=%s\n", b, m->name);     /* (the first: it has the keyboard) */
    }
    kb_put(m, b);
    raw_key(m, b);
    thread_wake(&m->kq);                        /* (INT 16h's wait) */
    thread_wake(&m->wq);
    return 1;
}

/* A byte from the PC's mouse (PS/2: three to a packet, the first with bit 3 set): 1 if a machine with the screen
   took it, as its mouse's moves and buttons (its driver's pixels a count each). */
int ndm_screen_aux(u8 b)
{
    struct ndm *m = fg_or_screen();
    s32 dx, dy;

    if (!m)
        return 0;
    if (!m->aux_n && !(b & 0x08))
        return 1;                               /* (out of step: wait for a first byte) */
    m->aux[m->aux_n++] = b;
    if (m->aux_n < 3)
        return 1;
    m->aux_n = 0;
    dx = (s32)m->aux[1] - ((m->aux[0] & 0x10) ? 256 : 0);
    dy = (s32)m->aux[2] - ((m->aux[0] & 0x20) ? 256 : 0);
    ms_input(m, dx, -dy, m->aux[0] & 7);       /* (N6g.5: mickeys, as a mouse's moves are, the position by the
                                                   ratios; left, right, middle: INT 33h's order too) */
    thread_wake(&m->wq);
    return 1;
}

/* (N6g.5) glos mouse's move for the machine the PC's mouse is (fg_or_screen): 1 if one took it */
int ndm_fg_mouse(int dx, int dy, int buttons)
{
    struct ndm *m = fg_or_screen();

    if (!m)
        return 0;
    ms_input(m, dx, dy, buttons >= 0 ? (u32)buttons : m->ms.buttons);   /* (mickeys, as a mouse's packet) */
    thread_wake(&m->wq);
    return 1;
}

/* The kill hotkey while a machine has the screen (vkbc.c): 1 if one had it (it ends). */
int ndm_screen_kill(void)
{
    struct ndm *m = fg_or_screen();             /* (N6g.5: the foreground machine's too) */

    if (!m)
        return 0;
    kprintf("GLOS-NDOS kill id=%u prog=%s reason=hotkey\n", m->id, m->name);
    return ndm_kill(m->id) == 0;
}

/* INT 10h 00h for a mode that isn't text: the registers and DAC (vvga.c), the memory it draws in (taken the first
   time, cleared unless bit 7), the BIOS's data for it. 1, or 0: no memory for it (text kept). */
static int g_mode(struct ndm *m, u32 mode)
{
    u32 md = mode & 0x7F, kind;
    u8 *b = m->mem + 0x400;

    if (md == 0x13 && !m->aframe[0] && vmem_take(m, m->aframe, 0xA0000, 16) != 0) {
        kprintf("GLOS-NDOS video mode=13 prog=%s no-memory\n", m->name);
        return 0;
    }
    if (md != 0x13 && md != 4 && md != 5 && md != 6 && full_take(m) == 0) {
        struct rmregs r;                        /* (a mode not windowed: full-screen, the card's own, N6f) */

        vvga_mode(&m->vga, md);
        memset(&r, 0, sizeof r);
        r.eax = mode & 0xFF;
        nds_int(0x10, &r, NDS_NONE, 0, 0);
        full_bda(m);
        return 1;
    }
    kind = vvga_mode(&m->vga, md);
    b[0x49] = (u8)md;
    b[0x4A] = md == 6 ? 80 : 40, b[0x4B] = 0;
    b[0x4C] = 0, b[0x4D] = md == 0x13 ? 0xFA : 0x40;
    b[0x84] = 24, b[0x85] = 8;
    b[0x50] = b[0x51] = 0;
    if (!(mode & 0x80) && kind == VGA_13H)
        memset(m->mem + 0xA0000, 0, 0x10000);
    else if (!(mode & 0x80) && (kind == VGA_CGA4 || kind == VGA_CGA2))
        memset(m->mem + TEXT_BASE, 0, 0x4000);
    if (kind == VGA_OTHER)
        kprintf("GLOS-NDOS video mode=%02x prog=%s not windowed (N6f)\n", md, m->name);
    return 1;
}

/* A pixel's byte and its bits' place in the mode's memory: 0, or -1 off the picture. */
static int g_at(struct ndm *m, u32 x, u32 y, u32 *lin, u32 *shift, u32 *mask)
{
    const struct vga_state *st = &m->vga.st;

    if (x >= st->w || y >= st->h)
        return -1;
    switch (st->kind) {
    case VGA_13H:
        *lin = 0xA0000 + y * 320 + x, *shift = 0, *mask = 0xFF;
        return 0;
    case VGA_CGA4:
        *lin = TEXT_BASE + (y & 1) * 0x2000 + (y >> 1) * 80 + (x >> 2), *shift = 6 - 2 * (x & 3), *mask = 3;
        return 0;
    case VGA_CGA2:
        *lin = TEXT_BASE + (y & 1) * 0x2000 + (y >> 1) * 80 + (x >> 3), *shift = 7 - (x & 7), *mask = 1;
        return 0;
    }
    return -1;
}

/* ---- text in its graphics (as the BIOS draws it): cells of 8x8 pixels, 40 or 80 columns by 25 rows, the card's
   own 8x8 font (the loader's INT 10h 1130h: bootinfo's font8 and font8hi, read in the system VM's low memory);
   CGA's modes and 13h, not Hercules' (no BIOS of its own) or a mode not windowed */

/* Pixel row py's first byte in the mode's memory and a cell's bytes in a row: 0, or -1 (no cells in this mode). */
static int g_row(const struct ndm *m, u32 py, u32 *lin, u32 *cell)
{
    switch (m->vga.st.kind) {
    case VGA_13H:
        *lin = 0xA0000 + py * 320, *cell = 8;
        return 0;
    case VGA_CGA4:
    case VGA_CGA2:
        *lin = TEXT_BASE + (py & 1) * 0x2000 + (py >> 1) * 80, *cell = m->vga.st.kind == VGA_CGA4 ? 2 : 1;
        return 0;
    }
    return -1;
}

/* Row gy of character c's glyph (none: blank). */
static u8 g_glyph(u8 c, u32 gy)
{
    u32 at = c < 128 ? vm.bi->font8 : vm.bi->font8hi;

    return at ? vm_rd8(at + (c & 0x7Fu) * 8u + gy) : 0;
}

/* Character c in cell (cx, cy), colour col: 13h's pixels col on 0; CGA's col's low bits on 0, or XORed into what is
   there (bit 7). */
static void g_char(struct ndm *m, u32 cx, u32 cy, u8 c, u8 col)
{
    u32 gy, k, lin, cell, kind = m->vga.st.kind;
    int xor = kind != VGA_13H && (col & 0x80);

    if (cx >= v_cols(m) || cy >= v_rows(m))
        return;
    for (gy = 0; gy < 8; gy++) {
        u8 bits = g_glyph(c, gy), *p;
        u32 v = 0;

        if (g_row(m, cy * 8 + gy, &lin, &cell) != 0)
            return;
        p = m->mem + lin + cx * cell;
        if (kind == VGA_13H) {
            for (k = 0; k < 8; k++)
                p[k] = bits & (0x80 >> k) ? col : 0;
            continue;
        }
        if (kind == VGA_CGA4) {
            for (k = 0; k < 8; k++)
                if (bits & (0x80 >> k))
                    v |= (u32)(col & 3) << (14 - 2 * k);
        } else
            v = col & 1 ? (u32)bits << 8 : 0;
        p[0] = (u8)(xor ? p[0] ^ (v >> 8) : v >> 8);
        if (cell == 2)
            p[1] = (u8)(xor ? p[1] ^ v : v);
    }
    m->vga.st.changes++;                        /* (the kernel's writes set no dirty bit of the machine's PTEs) */
}

/* The character in cell (cx, cy) (INT 10h 08h): the glyph whose pixels are the cell's not 0, or 0. */
static u32 g_read(struct ndm *m, u32 cx, u32 cy)
{
    u8 rows[8];
    u32 gy, k, c, lin, cell, kind = m->vga.st.kind;

    for (gy = 0; gy < 8; gy++) {
        const u8 *p;

        if (g_row(m, cy * 8 + gy, &lin, &cell) != 0 || cx >= v_cols(m))
            return 0;
        p = m->mem + lin + cx * cell;
        rows[gy] = 0;
        for (k = 0; k < 8; k++)
            if (kind == VGA_13H ? p[k] != 0 : kind == VGA_CGA4 ? (p[k >> 2] >> (6 - 2 * (k & 3))) & 3
                                                              : (p[0] >> (7 - k)) & 1)
                rows[gy] |= (u8)(0x80 >> k);
    }
    for (c = 0; c < 256; c++) {
        for (gy = 0; gy < 8 && g_glyph((u8)c, gy) == rows[gy]; gy++)
            ;
        if (gy == 8)
            return c;
    }
    return 0;
}

/* Cell rows top..bottom, columns left..right, moved up (or down) n rows, the rows that come in fill's bytes; n 0 or
   more than the window's height: all fill (INT 10h 06h, 07h; the teletype's scroll with 0). */
static void g_scroll(struct ndm *m, u32 top, u32 left, u32 bottom, u32 right, u32 n, u8 fill, int up)
{
    u32 cols = v_cols(m), rows = v_rows(m), h, y, gy, d, s = 0, cell;

    if (right >= cols)
        right = cols - 1;
    if (bottom >= rows)
        bottom = rows - 1;
    if (top > bottom || left > right || g_row(m, 0, &d, &cell) != 0)
        return;
    h = bottom - top + 1;
    if (!n || n > h)
        n = h;
    for (y = 0; y < h; y++) {
        u32 dst = up ? top + y : bottom - y, src = up ? dst + n : dst - n;

        for (gy = 0; gy < 8; gy++) {
            g_row(m, dst * 8 + gy, &d, &cell);
            d += left * cell;
            if (y >= h - n)
                memset(m->mem + d, fill, (right - left + 1) * cell);
            else {
                g_row(m, src * 8 + gy, &s, &cell);
                memmove(m->mem + d, m->mem + s + left * cell, (right - left + 1) * cell);
            }
        }
    }
    m->vga.st.changes++;
}

/* The teletype in a graphics mode (INT 10h 0Eh, 13h's strings, DOS's console): BEL, BS, CR, LF, the rest drawn in
   col at the cursor and the cursor on; past the bottom the picture scrolls up a row (0 coming in). */
static void g_tty(struct ndm *m, u8 c, u8 col)
{
    u32 x = m->mem[0x450], y = m->mem[0x451], cols = v_cols(m), rows = v_rows(m), lin, cell;

    if (g_row(m, 0, &lin, &cell) != 0)
        return;                                 /* (Hercules', a mode not windowed: not drawn) */
    switch (c) {
    case 0x07:
        return;
    case 0x08:
        cur_set(m, x ? x - 1 : 0, y);
        return;
    case 0x0D:
        cur_set(m, 0, y);
        return;
    case 0x0A:
        y++;
        break;
    default:
        g_char(m, x < cols ? x : cols - 1, y < rows ? y : rows - 1, c, col);
        if (++x >= cols)
            x = 0, y++;
    }
    if (y >= rows) {
        g_scroll(m, 0, 0, rows - 1, cols - 1, 1, 0, 1);
        y = rows - 1;
    }
    cur_set(m, x, y);
}

/* INT 10h's text services in a graphics mode (06h, 07h, 08h, 09h, 0Ah, 0Eh, 13h; in graphics 09h's and 0Ah's
   colour is BL): 1 if ah is one of them (Hercules' and a mode not windowed: taken, not drawn), else 0. */
static int g_text(struct ndm *m, struct trapframe *tf)
{
    u32 ah = (tf->eax >> 8) & 0xFF, al = tf->eax & 0xFF, cols = v_cols(m), rows = v_rows(m), k, n, x, y, lin, cell;
    int drawn = g_row(m, 0, &lin, &cell) == 0;

    switch (ah) {
    case 0x06:
    case 0x07:
        if (drawn)
            g_scroll(m, (tf->ecx >> 8) & 0xFF, tf->ecx & 0xFF, (tf->edx >> 8) & 0xFF, tf->edx & 0xFF, al,
                     (u8)(tf->ebx >> 8), ah == 0x06);
        return 1;
    case 0x08:
        LO16(tf->eax, drawn ? g_read(m, m->mem[0x450], m->mem[0x451]) : 0);
        return 1;
    case 0x09:
    case 0x0A:
        n = tf->ecx & 0xFFFF;
        x = m->mem[0x450], y = m->mem[0x451];
        for (k = 0; drawn && k < n && y < rows; k++) {
            g_char(m, x, y, (u8)al, (u8)tf->ebx);
            if (++x >= cols)
                x = 0, y++;
        }
        return 1;
    case 0x0E:
        g_tty(m, (u8)al, (u8)tf->ebx);
        return 1;
    case 0x13: {
        u32 a = ((tf->v86_es & 0xFFFF) << 4) + (tf->ebp & 0xFFFF), save_x = m->mem[0x450], save_y = m->mem[0x451];

        n = tf->ecx & 0xFFFF;
        cur_set(m, tf->edx & 0xFF, (tf->edx >> 8) & 0xFF);
        for (k = 0; k < n; k++) {
            u8 c = rd8(a++), at = (al & 2) ? rd8(a++) : (u8)tf->ebx;

            g_tty(m, c, at);
        }
        if (!(al & 1))
            cur_set(m, save_x, save_y);
        return 1;
    }
    }
    return 0;
}

/* INT 10h's graphics services: 0Bh CGA's colours, 0Ch and 0Dh a pixel, 10h the DAC; 1, or 0 for one it hasn't. */
static int g_video(struct ndm *m, struct trapframe *tf)
{
    u32 ah = (tf->eax >> 8) & 0xFF, al = tf->eax & 0xFF, lin, shift, mask, k, n, at;
    struct vga_state *st = &m->vga.st;

    switch (ah) {
    case 0x0B:                                  /* BH 0: the background (BL), BH 1: the palette (BL bit 0) */
        if (!((tf->ebx >> 8) & 0xFF))
            st->cga_colour = (u8)((st->cga_colour & 0xF0) | (tf->ebx & 0x0F));
        else
            st->cga_colour = (u8)((st->cga_colour & ~0x20) | (tf->ebx & 1 ? 0x20 : 0));
        st->changes++;
        return 1;
    case 0x0C:                                  /* a pixel: AL its colour (bit 7: XOR, but 13h's), CX, DX */
    case 0x0D:
        if (g_at(m, tf->ecx & 0xFFFF, tf->edx & 0xFFFF, &lin, &shift, &mask) != 0) {
            if (ah == 0x0D)
                tf->eax &= 0xFFFFFF00u;
            return 1;
        }
        if (ah == 0x0D) {
            tf->eax = (tf->eax & 0xFFFFFF00u) | ((m->mem[lin] >> shift) & mask);
            return 1;
        }
        if (st->kind != VGA_13H && (al & 0x80))
            m->mem[lin] ^= (u8)((al & mask) << shift);
        else
            m->mem[lin] = (u8)((m->mem[lin] & ~(mask << shift)) | ((al & mask) << shift));
        st->changes++;                          /* (the window's write sets no dirty bit of its own PTEs) */
        return 1;
    case 0x10:
        switch (al) {
        case 0x10:                              /* one DAC entry: BX, DH red, CH green, CL blue */
            k = tf->ebx & 0xFF;
            st->dac[k][0] = (u8)(((tf->edx >> 8) & 63)), st->dac[k][1] = (u8)((tf->ecx >> 8) & 63);
            st->dac[k][2] = (u8)(tf->ecx & 63);
            st->changes++;
            return 1;
        case 0x12:                              /* CX entries from BX, three bytes each at ES:DX */
        case 0x17:                              /* ... read into ES:DX */
            at = lin_of(tf->v86_es, tf->edx);
            for (k = tf->ebx & 0xFFFF, n = tf->ecx & 0xFFFF; n && k < 256; k++, n--, at += 3) {
                if (al == 0x12) {
                    st->dac[k][0] = (u8)(rd8(at) & 63), st->dac[k][1] = (u8)(rd8(at + 1) & 63);
                    st->dac[k][2] = (u8)(rd8(at + 2) & 63);
                } else
                    wr8(at, st->dac[k][0]), wr8(at + 1, st->dac[k][1]), wr8(at + 2, st->dac[k][2]);
            }
            if (al == 0x12)
                st->changes++;
            return 1;
        case 0x15:                              /* one entry read: DH, CH, CL */
            k = tf->ebx & 0xFF;
            tf->edx = (tf->edx & 0xFFFF00FFu) | (u32)st->dac[k][0] << 8;
            LO16(tf->ecx, (u32)st->dac[k][1] << 8 | st->dac[k][2]);
            return 1;
        }
        return 0;
    }
    return 0;
}

/* INT 10h's text services (N6c): the BIOS's own answers on its own screen. */
static void video(struct ndm *m, struct trapframe *tf)
{
    u32 ah = (tf->eax >> 8) & 0xFF, al = tf->eax & 0xFF, x, y, k, n;
    u8 *p;

    if (ah == 0x00 || ah == 0x02 || ah == 0x06 || ah == 0x07 || ah == 0x09 || ah == 0x0A || ah == 0x13)
        take_screen(m);                         /* (the screen as a screen, not a stream's teletype) */
    if (ah == 0x4F) {
        vesa_video(m, tf);                      /* (VESA, windowed or not: N6f.4) */
        return;
    }
    if (m->full && full_video(m, tf))
        return;                                 /* (full-screen: the card's BIOS, N6f) */
    if (ah == 0x00 && v_mode(m, al)) {
        vvga_mode(&m->vga, al & 0x7F);          /* (text: its registers too, N6e) */
        return;
    }
    if (ah == 0x00) {
        g_mode(m, al);
        if (m->split && !m->full && gfx(m))
            m->sw_req = 2;                      /* (no terminal to show its window, N6g.1: the PC's own screen, as a
                                                   system VM job's graphics have it; Alt+Enter's way, N6f.3) */
        return;
    }
    if (g_video(m, tf))
        return;
    if (gfx(m) && g_text(m, tf))
        return;                                 /* (text in a graphics mode: drawn in its pixels, never as cells) */
    switch (ah) {
    case 0x01:                                  /* the cursor's shape */
        m->mem[0x460] = (u8)tf->ecx, m->mem[0x461] = (u8)(tf->ecx >> 8);
        m->crtc[0x0A] = (u8)(tf->ecx >> 8), m->crtc[0x0B] = (u8)tf->ecx;
        return;
    case 0x02:                                  /* (page 0's: the only one) */
        x = tf->edx & 0xFF, y = (tf->edx >> 8) & 0xFF;
        if (!((tf->ebx >> 8) & 0xFF))
            cur_set(m, x < v_cols(m) ? x : v_cols(m) - 1, y < v_rows(m) ? y : v_rows(m) - 1);
        return;
    case 0x03:
        LO16(tf->ecx, m->mem[0x460] | (u32)m->mem[0x461] << 8);
        LO16(tf->edx, m->mem[0x450] | (u32)m->mem[0x451] << 8);
        return;
    case 0x05:                                  /* page: page 0 alone */
        return;
    case 0x06:
    case 0x07:
        v_scroll(m, (tf->ecx >> 8) & 0xFF, tf->ecx & 0xFF, (tf->edx >> 8) & 0xFF, tf->edx & 0xFF, al,
                 (u8)(tf->ebx >> 8), ah == 0x06);
        return;
    case 0x08:                                  /* the character and attribute at the cursor */
        p = v_cell(m, m->mem[0x450], m->mem[0x451]);
        LO16(tf->eax, p[0] | (u32)p[1] << 8);
        return;
    case 0x09:                                  /* the character (and attribute) CX times, the cursor where it was */
    case 0x0A:
        n = tf->ecx & 0xFFFF;
        x = m->mem[0x450], y = m->mem[0x451];
        for (k = 0; k < n && y < v_rows(m); k++) {
            p = v_cell(m, x, y);
            p[0] = (u8)al;
            if (ah == 0x09)
                p[1] = (u8)tf->ebx;
            if (++x >= v_cols(m))
                x = 0, y++;
        }
        return;
    case 0x0E:
        v_out(m, (const char *)&al, 1);
        return;
    case 0x0F:
        LO16(tf->eax, (u32)v_cols(m) << 8 | m->mem[0x449]);
        tf->ebx &= 0xFFFF00FFu;
        return;
    case 0x10:                                  /* the palette: 1003h the blink bit (BL); the rest taken */
        if (al == 0x03)
            m->attr_mode = (u8)((m->attr_mode & ~0x08) | ((tf->ebx & 0xFF) ? 0x08 : 0));
        return;
    case 0x11:                                  /* fonts: 8x14 28 rows, 8x8 50, 8x16 25; 1130h the font's height */
        if (al == 0x11 || al == 0x01)
            m->mem[0x484] = 27, m->mem[0x485] = 14;
        else if (al == 0x12 || al == 0x02)
            m->mem[0x484] = 49, m->mem[0x485] = 8;
        else if (al == 0x14 || al == 0x04)
            m->mem[0x484] = 24, m->mem[0x485] = 16;
        else if (al == 0x30) {
            LO16(tf->ecx, m->mem[0x485]);
            tf->edx = (tf->edx & ~0xFFu) | m->mem[0x484];
            tf->v86_es = 0;                     /* (no ROM font in it: N6c draws in the terminal's) */
            LO16(tf->ebp, 0);
        }
        return;
    case 0x12:                                  /* 10h: a colour VGA's 256 KB */
        if ((tf->ebx & 0xFF) == 0x10) {
            tf->ebx = (tf->ebx & ~0xFFFFu) | 0x0003;
            LO16(tf->ecx, 0x0009);
        } else if ((tf->ebx & 0xFF) == 0x34)
            tf->eax = (tf->eax & ~0xFFu) | 0x12;
        return;
    case 0x13: {                                /* a string at ES:BP, CX long, at DH:DL; AL bit 0 the cursor moves,
                                                   bit 1 attributes between the characters */
        u32 a = ((tf->v86_es & 0xFFFF) << 4) + (tf->ebp & 0xFFFF), save_x = m->mem[0x450], save_y = m->mem[0x451];

        n = tf->ecx & 0xFFFF;
        cur_set(m, tf->edx & 0xFF, (tf->edx >> 8) & 0xFF);
        for (k = 0; k < n; k++) {
            u8 c = rd8(a++), at = (al & 2) ? rd8(a++) : (u8)tf->ebx;

            if (c == 7 || c == 8 || c == 10 || c == 13)
                v_tty(m, c);
            else
                v_put(m, c, at, 1);
        }
        if (!(al & 1))
            cur_set(m, save_x, save_y);
        return;
    }
    case 0x1A:                                  /* the display combination: a colour VGA */
        if (al == 0x00) {
            tf->eax = (tf->eax & ~0xFFu) | 0x1A;
            LO16(tf->ebx, 0x0008);
        }
        return;
    }
    unanswered(m, tf, 0x10);
}

/* ---- its ports (N6b): the PIC pair, PIT channel 0, port 61h; every other port reads all ones and takes no
   write, said in the log (the first few) */

static void port_note(struct ndm *m, const char *dir, u32 port)
{
    if (m->ports++ < 8)
        kprintf("GLOS-NDOS port %s prog=%s port=%04x\n", dir, m->name, port);
}

/* ---- PCI's configuration (N6g.2): CF8h/CFCh and INT 1Ah's PCI BIOS over the PC's own, as the system VM sees
   it (vdev.c: a function GLOS keeps reads as nothing there); written only where it is the card it has
   full-screen (another machine's devices, and the system VM's, are no machine's to set up). */

static int pci_mine(struct ndm *m, u32 addr)
{
    const struct pci_dev *card = 0, *d = pci_by_addr(addr);

    return m->full && d && (card = ndm_card()) != 0 && card == d;
}

static u32 pci_cfg_in(struct ndm *m, u32 addr, u32 reg, int w)
{
    u32 f, v;

    (void)m;
    addr = (addr & ~0xFFu) | (reg & 0xFC) | 0x80000000u;
    if (pci_owned_addr(addr))
        return w == 4 ? 0xFFFFFFFFu : w == 2 ? 0xFFFFu : 0xFFu;
    f = irq_save();                             /* (the address and the data as one: another thread may want CF8h) */
    outl(0xCF8, addr);
    v = w == 4 ? inl(0xCFC) : w == 2 ? inw((u16)(0xCFC + (reg & 2))) : inb((u16)(0xCFC + (reg & 3)));
    irq_restore(f);
    return v;
}

/* ---- (N6g.6c) AGP for the machine with the card full-screen: the host bridge's AGP command (its AGP capability's
   dword at +8, 0:0.0) lent to it, that dword alone, as its card's own registers are (pci_mine). DOS-GL turns AGP on
   only with write-combining rings (warp.c's agp_enable, after sys_cache_wc and its VDS lock) and reads it back:
   refused, it keeps PCI's. The bridge's and the card's values before its first write kept, and put back when it is
   switched away (the card's engine quiet first: a fetch in flight with AGP off may hang the bus) and at its end;
   written again on its return, before it runs. No GART is touched (none on this path). One owner: another machine
   while it holds it, or the bridge's AGP on already (the system VM's DOS-GL), refused. */
static struct ndm *agp_owner;
static u32 agp_bridge0, agp_card0;      /* (before the owner's first write) */
static u8 agp_cap = 0xFF, agp_ccap;     /* (0:0.0's AGP capability: 0 none, FFh not looked for; the card's) */
static u8 agp_cbus, agp_cdev, agp_cfn;
/* (W1b, 2026-12-14) The system VM's AGP, recorded (ndm_agp_sysvm, from vdev.c's PCI data port): its first write to the
   bridge's AGP command or its card's keeps both as they were (agp_sv_bridge0, agp_sv_card0); the record ends when its
   own write leaves the bridge's AGP off (DOS-GL's agp_disable), or at ndm_agp_sysvm_drop (an owned window's end). */
static u8 agp_sv, agp_sv_said, agp_sv_ccap = 0xFF;      /* (the card's AGP capability: FFh not looked for yet) */
static u32 agp_sv_bridge0, agp_sv_card0;
static u32 agp_sv_ses;                  /* (the system VM's session that opened the record: session_n, 0 none) */

static u8 agp_cap_of(u32 bus, u32 dev, u32 fn)
{
    u32 cap, v, k;

    if (!((pci_read32(bus, dev, fn, 0x04) >> 16) & 0x10))
        return 0;                               /* (no capabilities list) */
    cap = pci_read32(bus, dev, fn, 0x34) & 0xFC;
    for (k = 0; k < 16 && cap; k++) {
        v = pci_read32(bus, dev, fn, cap);
        if ((v & 0xFF) == 2)
            return (u8)cap;
        cap = (v >> 8) & 0xFC;
    }
    return 0;
}

static int agp_bridge_reg(u32 addr)             /* (CF8h's form: bus 0, device 0, function 0, the AGP command) */
{
    if (addr & 0x00FFFF00u)
        return 0;
    if (agp_cap == 0xFF)
        agp_cap = agp_cap_of(0, 0, 0);
    return agp_cap && (addr & 0xFC) == (u32)agp_cap + 8;
}

static int agp_bridge_out(struct ndm *m, u32 v, int w)
{
    const struct pci_dev *card = ndm_card();
    u32 cur;

    if (w != 4 || !m->full || !card) {
        if (!m->pci_said++)
            kprintf("GLOS-NDOS agp refused prog=%s why=%s\n", m->name, w != 4 ? "width" : "not-full-screen");
        return -1;
    }
    if (agp_owner && agp_owner != m) {
        kprintf("GLOS-NDOS agp refused prog=%s why=machine-%u-has-it\n", m->name, agp_owner->id);
        return -1;
    }
    if (!agp_owner) {
        if (agp_sv) {                           /* (W1b: the system VM's, recorded) */
            kprintf("GLOS-NDOS agp refused prog=%s why=system-vm-has-it\n", m->name);
            return -1;
        }
        if ((cur = pci_read32(0, 0, 0, (u32)agp_cap + 8)) & 0x100u) {
            kprintf("GLOS-NDOS agp refused prog=%s why=on-already bridge=%08x\n", m->name, cur);
            return -1;                          /* (on before anyone GLOS saw: the BIOS's, or a loader's) */
        }
        agp_bridge0 = cur;
        agp_cbus = card->bus, agp_cdev = card->dev, agp_cfn = card->fn;
        agp_ccap = agp_cap_of(agp_cbus, agp_cdev, agp_cfn);
        agp_card0 = agp_ccap ? pci_read32(agp_cbus, agp_cdev, agp_cfn, (u32)agp_ccap + 8) : 0;
        agp_owner = m;
    }
    pci_write32(0, 0, 0, (u32)agp_cap + 8, v);
    m->agp_bridge = v;
    kprintf("GLOS-NDOS agp prog=%s id=%u bridge=%08x was=%08x\n", m->name, m->id, v, agp_bridge0);
    if (!(v & 0x100u))
        agp_owner = 0;                          /* (its own agp_disable: the bridge as it was) */
    return 0;
}

/* Switched away (end 0: still its, written again on its return) or ended (end 1): the engine quiet, then its card's
   AGP command and the bridge's as they were before it */
static void agp_put_back(struct ndm *m, int end)
{
    if (agp_owner != m)
        return;
    if (mga_engine_quiet() != 0)
        kprintf("GLOS-WARN agp quiet prog=%s: the engine reset\n", m->name);
    if (agp_ccap) {
        m->agp_card = pci_read32(agp_cbus, agp_cdev, agp_cfn, (u32)agp_ccap + 8);
        pci_write32(agp_cbus, agp_cdev, agp_cfn, (u32)agp_ccap + 8, agp_card0);
    }
    pci_write32(0, 0, 0, (u32)agp_cap + 8, agp_bridge0);
    kprintf("GLOS-NDOS agp prog=%s id=%u back bridge=%08x card=%08x%s\n", m->name, m->id, agp_bridge0, agp_card0,
            end ? " end=1" : " away=1");
    if (end)
        agp_owner = 0;
}

static void agp_again(struct ndm *m)            /* (its return, before it runs: the bridge first, as DOS-GL has it) */
{
    if (agp_owner != m)
        return;
    pci_write32(0, 0, 0, (u32)agp_cap + 8, m->agp_bridge);
    if (agp_ccap)
        pci_write32(agp_cbus, agp_cdev, agp_cfn, (u32)agp_ccap + 8, m->agp_card);
    kprintf("GLOS-NDOS agp prog=%s id=%u again bridge=%08x card=%08x\n", m->name, m->id, m->agp_bridge, m->agp_card);
}

/* (W1b, 2026-12-14) The system VM's write to PCI configuration data (vdev.c's pci_out: port CFCh-CFFh, the address its
   CF8h holds): 1 if it was an AGP command - the host bridge's (0:0.0, its AGP capability + 8) or the card's (ndm_card's,
   its capability + 8) - and is done here, written or refused; 0 for anything else, which vdev.c writes as ever.
   Refused while a machine holds AGP (agp_owner, away or not: its end puts the bridge back as it found it, which would
   be under the system VM's rings): DOS-GL reads AGP back and keeps PCI's then. Written otherwise, the values before
   the first such write kept (agp_sv), and the record ended by its own write leaving the bridge's AGP off. Before a
   GLOS-owned window (W1b) or full-screen DOS-GL in the system VM turned it on, a machine's AGP is refused (why=
   system-vm-has-it). Interrupts off (a trap's path, as vdev.c's). */
int ndm_agp_sysvm(u32 addr, u32 port, u32 v, int w)
{
    const struct pci_dev *card;
    u32 dw = (addr & ~0x80000003u) | 0x80000000u, bus = (addr >> 16) & 0xFF, dev = (addr >> 11) & 0x1F;
    u32 fn = (addr >> 8) & 7, reg = addr & 0xFC;
    u8 ccap;
    int is_bridge, is_card;

    if (!(addr & 0x80000000u))
        return 0;
    is_bridge = agp_bridge_reg(dw);             /* (the bridge's capability looked for once, there) */
    if (!agp_cap)
        return 0;                               /* (no AGP: nothing to keep) */
    card = ndm_card();
    if (agp_sv_ccap == 0xFF)                    /* (once: the BIOS's mode sets write configuration a lot, M7's
                                                   minutes-long 4F02h; a compare a write after this) */
        agp_sv_ccap = card ? agp_cap_of(card->bus, card->dev, card->fn) : 0;
    ccap = agp_sv_ccap;
    is_card = card && ccap && bus == card->bus && dev == card->dev && fn == card->fn && reg == (u32)ccap + 8;
    if (!is_card && !is_bridge)
        return 0;
    if (agp_owner) {
        if (!agp_sv_said++)
            kprintf("GLOS-AGP system-vm refused: machine %u has it (%s)\n", agp_owner->id, is_card ? "card" : "bridge");
        return 1;
    }
    if (!agp_sv) {
        agp_sv_bridge0 = pci_read32(0, 0, 0, (u32)agp_cap + 8);
        agp_sv_card0 = ccap ? pci_read32(card->bus, card->dev, card->fn, (u32)ccap + 8) : 0;
    }
    outl(0xCF8, addr);
    if (w == 4)
        outl((u16)port, v);
    else if (w == 2)
        outw((u16)port, (u16)v);
    else
        outb((u16)port, (u8)v);
    if (pci_read32(0, 0, 0, (u32)agp_cap + 8) & 0x100u) {
        if (!agp_sv) {
            agp_sv_ses = session_n();
            kprintf("GLOS-AGP system-vm on bridge=%08x was=%08x card-was=%08x session=%u\n",
                    pci_read32(0, 0, 0, (u32)agp_cap + 8), agp_sv_bridge0, agp_sv_card0, agp_sv_ses);
        }
        agp_sv = 1;
    } else if (agp_sv) {
        agp_sv = 0;                             /* (its own agp_disable) */
        kprintf("GLOS-AGP system-vm off\n");
    }
    agp_sv_said = 0;
    outl(0xCF8, addr);                          /* (the program's address as it left it: GLOS's review; vdev.c writes
                                                   it again before each data access anyway) */
    return 1;
}

/* (GLOS's review, 2026-12-14) A system-VM session's end, its card settled (session.c, after display_card_settle):
   the AGP record its own program opened and left open - full-screen DOS-GL that crashed, or never turned AGP off -
   dropped as an owned window's is. One another session or an app outside sessions opened is not this one's. */
void ndm_agp_sysvm_session_end(u32 n)
{
    if (!agp_sv || !n || agp_sv_ses != n)
        return;
    kprintf("GLOS-AGP system-vm left-on session=%u: put back\n", n);
    ndm_agp_sysvm_drop();
}

/* (W1b) An owned window's end (present.c's queued drop, on a thread, after gpu.c's handover settled the engine: the
   ring at its end, the WARPs stopped - a fetch in flight with AGP off may hang the bus): the system VM's AGP, if its
   record is still open (the app died, or never turned it off), put back as it was before - the card's command, then
   the bridge's. Nothing recorded: nothing done. Any thread; the engine idle is the caller's. */
void ndm_agp_sysvm_drop(void)
{
    const struct pci_dev *card = ndm_card();
    u32 f = irq_save();
    u8 ccap = agp_sv_ccap == 0xFF ? 0 : agp_sv_ccap;

    if (!agp_sv || !agp_cap || agp_cap == 0xFF) {
        irq_restore(f);
        return;
    }
    if (ccap && card)
        pci_write32(card->bus, card->dev, card->fn, (u32)ccap + 8, agp_sv_card0);
    pci_write32(0, 0, 0, (u32)agp_cap + 8, agp_sv_bridge0);
    agp_sv = 0;
    irq_restore(f);
    kprintf("GLOS-AGP system-vm dropped bridge=%08x card=%08x\n", agp_sv_bridge0, agp_sv_card0);
}

static int pci_cfg_out(struct ndm *m, u32 addr, u32 reg, u32 v, int w)
{
    u32 f;

    addr = (addr & ~0xFFu) | (reg & 0xFC) | 0x80000000u;
    if (!pci_owned_addr(addr) && agp_bridge_reg(addr))
        return agp_bridge_out(m, v, w);
    if (pci_owned_addr(addr) || !pci_mine(m, addr)) {
        if (!m->pci_said++)
            kprintf("GLOS-NDOS pci-write refused prog=%s addr=%08x reg=%02x: not its card\n", m->name, addr, reg);
        return -1;
    }
    f = irq_save();
    outl(0xCF8, addr);
    if (w == 4)
        outl(0xCFC, v);
    else if (w == 2)
        outw((u16)(0xCFC + (reg & 2)), (u16)v);
    else
        outb((u16)(0xCFC + (reg & 3)), (u8)v);
    irq_restore(f);
    return 0;
}

/* INT 1Ah B1xxh (PCI BIOS 2.10): present, find a device or a class, configuration reads and writes. */
static void pci_bios(struct ndm *m, struct trapframe *tf)
{
    u32 al = tf->eax & 0xFF, bus = (tf->ebx >> 8) & 0xFF, df = tf->ebx & 0xFF, reg = tf->edi & 0xFF, k, n, last = 0;
    u32 addr = 0x80000000u | bus << 16 | df << 8;
    struct pci_dev *d;
    int ah = 0;

    switch (al) {
    case 0x01:
        for (k = 0; (d = pci_at((int)k)) != 0; k++)
            if (d->bus > last)
                last = d->bus;
        LO16(tf->eax, 0x0001);                  /* (AH 0: present; AL: configuration mechanism 1) */
        LO16(tf->ebx, 0x0210);
        tf->ecx = (tf->ecx & ~0xFFu) | last;
        tf->edx = 0x20494350u;                  /* "PCI " */
        tf->eflags &= ~EFL_CF;
        return;
    case 0x02:                                  /* a device by vendor (DX) and device (CX), the SI'th */
    case 0x03:                                  /* ... by class code (ECX's low 24 bits) */
        ah = 0x86;
        for (k = 0, n = 0; (d = pci_at((int)k)) != 0; k++) {
            u32 cc = (u32)d->class << 16 | (u32)d->subclass << 8 | d->progif;

            if (d->keeper == DEV_GLOS)
                continue;
            if (al == 0x02 ? (d->vendor == (tf->edx & 0xFFFF) && d->device == (tf->ecx & 0xFFFF))
                           : cc == (tf->ecx & 0xFFFFFF)) {
                if (n++ == (tf->esi & 0xFFFF)) {
                    LO16(tf->ebx, (u32)d->bus << 8 | (u32)d->dev << 3 | d->fn);
                    ah = 0;
                    break;
                }
            }
        }
        break;
    case 0x08: tf->ecx = (tf->ecx & ~0xFFu) | pci_cfg_in(m, addr, reg, 1); break;
    case 0x09: LO16(tf->ecx, pci_cfg_in(m, addr, reg, 2)); break;
    case 0x0A: tf->ecx = pci_cfg_in(m, addr, reg, 4); break;
    case 0x0B: ah = pci_cfg_out(m, addr, reg, tf->ecx & 0xFF, 1) ? 0x87 : 0; break;
    case 0x0C: ah = pci_cfg_out(m, addr, reg, tf->ecx & 0xFFFF, 2) ? 0x87 : 0; break;
    case 0x0D: ah = pci_cfg_out(m, addr, reg, tf->ecx, 4) ? 0x87 : 0; break;
    default:
        ah = 0x81;                              /* (a function it hasn't) */
    }
    tf->eax = (tf->eax & ~0xFF00u) | (u32)ah << 8;
    if (ah)
        tf->eflags |= EFL_CF;
    else
        tf->eflags &= ~EFL_CF;
}

/* ---- its serial ports (N6g.1): COM1-COM4 as 16550As that send at once and never receive. A line written to one
   goes to GLOS's log (and the serial port GLOS writes its own lines to) whole, as the system VM's COM1 lines do
   (vdev.c): DOS-GL's HX lines, Loop A's HX-DONE. */

static int com_of(u32 port, u32 *reg)
{
    static const u16 base[4] = { 0x3F8, 0x2F8, 0x3E8, 0x2E8 };
    int k;

    for (k = 0; k < 4; k++)
        if (port >= base[k] && port < base[k] + 8u) {
            *reg = port - base[k];
            return k;
        }
    return -1;
}

static unsigned log_put(void *ctx, const u8 *b, unsigned n)
{
    struct comlog *u = ctx;
    unsigned i;
    for (i = 0; i < n; i++) {
        if (b[i] == '\n' || u->n == sizeof u->line - 1) {
            if (u->n && u->line[u->n - 1] == '\r')
                u->n--;                         /* (a line's own CR dropped at its end) */
            u->line[u->n] = 0;
            kprintf("%s\n", u->line);
            u->n = 0;
            if (b[i] == '\n')
                continue;
        }
        if (b[i] != '\r' || u->n)
            u->line[u->n++] = (char)b[i];
    }
    return n;
}

static u8 log_modem(void *ctx) { (void)ctx; return 0xB0; }      /* (DCD, DSR, CTS: a cable's other end ready) */

static const struct vcom_ops log_ops = {log_put, 0, 0, 0, 0, log_modem, 0, 0, 0, 0};

int ndm_com_pair;                               /* (glos com pair: machines started from now have COM3-COM4 joined) */
int ndm_com_real;                               /* (glos com real N: the next machines' COMN on the PC's COMN, 1-4) */

/* ---- (U9, 2026-12-06) a machine's port on the PC's own: uart.c's app line (one at a time; the Terminal's serial
   sessions use it too), its calls as vcom.c asks for them. Its bytes go at the speed the program set (paced): the
   line's ring takes them at once, the program's "transmitter empty" a character's time apart as on the chip. */

static struct ndm *real_owner;

static void real_kick(void)                     /* (the interrupt's: bytes have come, or room to send) */
{
    if (real_owner)
        thread_wake(&real_owner->wq);
}

static unsigned real_put(void *ctx, const u8 *b, unsigned n)
{
    u32 room = uart_app_room();
    (void)ctx;
    if (n > room)
        n = room;
    if (n)
        uart_app_write(b, n);
    return n;
}

static unsigned real_get(void *ctx, u8 *b, unsigned n) { (void)ctx; return uart_app_read(b, n); }
static int real_set(void *ctx, u32 baud, u8 lcr, u32 *got) { (void)ctx; return uart_app_speed(baud, lcr, got); }
static void real_brk(void *ctx, int on) { (void)ctx; uart_app_break(on); }
static void real_lines(void *ctx, u8 mcr) { (void)ctx; uart_app_set(mcr & 1, (mcr >> 1) & 1); }
static u8 real_errors(void *ctx) { (void)ctx; return uart_app_errors(); }
static int real_tx_empty(void *ctx) { (void)ctx; return uart_app_idle(); }

static u8 real_modem(void *ctx)                 /* (uart.c's UART_LINE_s, the MSR's bits) */
{
    u32 l = uart_app_lines();
    (void)ctx;
    return (u8)(((l & UART_LINE_CTS) ? 0x10 : 0) | ((l & UART_LINE_DSR) ? 0x20 : 0) | ((l & UART_LINE_RI) ? 0x40 : 0)
                | ((l & UART_LINE_DCD) ? 0x80 : 0));
}

static const struct vcom_ops real_ops = {real_put, real_get, real_set, real_brk, real_lines, real_modem, real_errors,
                                         real_tx_empty, 1, 0};

/* The line opened for port k at 9600 8N1 (the program sets its own speed through the divisor): 0, or uart.c's
   refusal (-1 no such port, -2 the line or the port in use, as the cable link's). */
static int real_open(struct ndm *m, int k)
{
    struct uart_setup su;
    int r;
    if (real_owner)
        return -2;
    memset(&su, 0, sizeof su);
    su.com = (u32)k + 1, su.baud = 9600, su.bits = 8, su.parity = UART_PARITY_NONE, su.stop = 1;
    su.flow = UART_FLOW_NONE;
    real_owner = m;
    if ((r = uart_app_open(&su, real_kick)) != 0) {
        real_owner = 0;
        return r;
    }
    m->com_real = (signed char)k;
    return 0;
}

static void real_close(struct ndm *m)
{
    if (m->com_real < 0 || m->com_usb || real_owner != m)
        return;
    uart_app_close();
    real_owner = 0;
    m->com_real = -1;
}

/* ---- (U9 part 2) ... or on one of GLOS's USB RS232 adapters (usbline.h: USB1-USB4, the app line's calls), the PC's
   COM port of that number when the adapter is given it (the owner's choice, 2026-12-07: as Windows' Device Manager
   maps a USB serial port to a COM number). Opened at the machine's start (its thread: open waits for the adapter's
   first settings), given back at its end; the rest from vcom's poll, non-blocking and fine with interrupts off. Each
   machine's own line; the kick (no context) wakes every owner. */

static struct ndm *usb_owner[USB_LINES];

static void usb_kick(void)                      /* (the USB thread's, interrupts on: bytes have come, or room to
                                                   send; thread_wake wants them off) */
{
    u32 k, f = irq_save();
    for (k = 0; k < USB_LINES; k++)
        if (usb_owner[k])
            thread_wake(&usb_owner[k]->wq);
    irq_restore(f);
}

static u32 usb_n(void *ctx) { return (u32)(unsigned long)ctx; }

static unsigned usb_put(void *ctx, const u8 *b, unsigned n)
{
    u32 room = usb_line_room(usb_n(ctx));
    if (n > room)
        n = room;
    if (n)
        usb_line_write(usb_n(ctx), b, n);
    return n;
}

static unsigned usb_get(void *ctx, u8 *b, unsigned n) { return usb_line_read(usb_n(ctx), b, n); }
static int usb_set(void *ctx, u32 baud, u8 lcr, u32 *got) { return usb_line_speed(usb_n(ctx), baud, lcr, got); }
static void usb_brk(void *ctx, int on) { usb_line_break(usb_n(ctx), on); }
static void usb_lines(void *ctx, u8 mcr) { usb_line_set(usb_n(ctx), mcr & 1, (mcr >> 1) & 1); }
static u8 usb_errors(void *ctx) { return usb_line_errors(usb_n(ctx)); }
static int usb_tx_empty(void *ctx) { return usb_line_idle(usb_n(ctx)); }

static u8 usb_modem(void *ctx)                  /* (the far side's lines as the adapter last said, the MSR's bits) */
{
    u32 l = usb_line_lines(usb_n(ctx));
    return (u8)(((l & UART_LINE_CTS) ? 0x10 : 0) | ((l & UART_LINE_DSR) ? 0x20 : 0) | ((l & UART_LINE_RI) ? 0x40 : 0)
                | ((l & UART_LINE_DCD) ? 0x80 : 0));
}

static const struct vcom_ops usb_ops = {usb_put, usb_get, usb_set, usb_brk, usb_lines, usb_modem, usb_errors,
                                        usb_tx_empty, 1, 0};

/* USB line n (1-4) opened for port k at 9600 8N1: 0, or usb_line_open's refusal (-1 no such adapter, -2 in use). */
static int usb_open(struct ndm *m, int k, u32 n)
{
    struct uart_setup su;
    int r;
    if (n < 1 || n > USB_LINES)
        return -1;
    if (usb_owner[n - 1])
        return -2;
    memset(&su, 0, sizeof su);
    su.com = (u32)k + 1, su.baud = 9600, su.bits = 8, su.parity = UART_PARITY_NONE, su.stop = 1;
    su.flow = UART_FLOW_NONE;
    usb_owner[n - 1] = m;
    if ((r = usb_line_open(n, &su, usb_kick)) != 0) {
        usb_owner[n - 1] = 0;
        return r;
    }
    m->com_usb = (signed char)n, m->com_real = (signed char)k;
    return 0;
}

static void usb_close(struct ndm *m)
{
    u32 n = m->com_usb > 0 ? (u32)m->com_usb : 0;
    if (!n || usb_owner[n - 1] != m)
        return;
    usb_line_close(n);
    usb_owner[n - 1] = 0;
    m->com_usb = 0, m->com_real = -1;
}

static void com_irq(void *owner)
{
    struct comlog *u = owner;
    vpic_raise(&u->m->pic, u->irq);
    thread_wake(&u->m->wq);
}

/* Which line the PC's COM port com (1-4) is: n, USB line n (an adapter given that number); -1 its own UART.
   (Until the line layer's mapping: USB lines given COM numbers by `glos com usb`, the test's switch.) */
int ndm_com_usb[USB_LINES];                     /* (glos com usb N COMk: USBn is the PC's COMk for machines, 0 none) */

static int pc_com_line(u32 com)
{
    u32 k;
    int r;
    for (k = 0; k < USB_LINES; k++)             /* (glos com usb's, a test's, first) */
        if (ndm_com_usb[k] == (int)com && usb_line_present(k + 1))
            return (int)k + 1;
    r = line_com(com);                          /* (line.h: the PC's COMn, its own UART or an adapter's) */
    return r > 0 ? r : -1;                      /* (nothing there: the UART's way, which refuses as before) */
}

static void com_init(struct ndm *m)
{
    int k, r = 0, want = ndm_com_real >= 1 && ndm_com_real <= 4 ? ndm_com_real - 1 : -1;
    char v[8];
    m->com_real = -1;
    if (prof_name(m)[0] && kcfg_profile_key(prof_name(m), "serial", v, sizeof v) > 0     /* ([program X] serial = COM2; */
        && (v[0] == 'C' || v[0] == 'c') && v[3] >= '1' && v[3] <= '4' && !v[4])   /* none: no port of the PC's by */
        want = v[3] - '1';                                                         /* its profile) */
    m->com_usb = 0;
    if (want >= 0) {                            /* (the PC's COMn: its own UART, or the USB adapter given that number) */
        int line = pc_com_line((u32)want + 1);

        r = line > 0 ? usb_open(m, want, (u32)line) : real_open(m, want);
        if (r != 0)
            kprintf("GLOS-NDOS com%d %s refused=%d prog=%s: the log's\n", want + 1, line > 0 ? "usb" : "real", r,
                    m->name);
        else if (line > 0)
            kprintf("GLOS-NDOS com%d on usb%d prog=%s\n", want + 1, line, m->name);
    }
    if (ndm_com_pair)
        vcom_pipe_join(&m->pipe[0], &m->pipe[1]);
    for (k = 0; k < 4; k++) {
        m->comlog[k].m = m;
        m->comlog[k].irq = (u8)((k & 1) ? 3 : 4);
        if (k == m->com_real && m->com_usb)
            vcom_init(&m->com[k], &usb_ops, (void *)(unsigned long)m->com_usb, com_irq, &m->comlog[k], timer_ticks());
        else if (k == m->com_real)
            vcom_init(&m->com[k], &real_ops, 0, com_irq, &m->comlog[k], timer_ticks());
        else if (ndm_com_pair && k >= 2)
            vcom_init(&m->com[k], &vcom_pipe_ops, &m->pipe[k - 2], com_irq, &m->comlog[k], timer_ticks());
        else
            vcom_init(&m->com[k], &log_ops, &m->comlog[k], com_irq, &m->comlog[k], timer_ticks());
    }
}

/* The ports' clock, each turn: bytes out at their speed, in from the back end, the interrupts. */
static void com_tick(struct ndm *m)
{
    int k;
    for (k = 0; k < 4; k++)
        if (m->com_used & (1u << k))
            vcom_poll(&m->com[k], timer_ticks());
}

/* A port's clock wants the next tick (bytes going out, a receive time-out running, bytes waiting for it at the
   other end of its cable). */
static int com_busy(const struct ndm *m)
{
    int k;
    for (k = 0; k < 4; k++)
        if ((m->com_used & (1u << k)) && (vcom_due(&m->com[k])
                                          || (k >= 2 && m->com[k].ops == &vcom_pipe_ops && m->pipe[k - 2].n)
                                          || (k == m->com_real && (m->com[k].ier & 1))))
            return 1;
    return 0;
}

static u32 idle_ticks(struct ndm *m)
{
    return com_busy(m) ? 1 : vpit_until(&m->pit);
}

static void com_reg_out(struct ndm *m, int k, unsigned reg, u8 v)
{
    m->com_used |= (u8)(1u << k);
    vcom_out(&m->com[k], reg, v, timer_ticks());
}

static u8 com_reg_in(struct ndm *m, int k, unsigned reg)
{
    m->com_used |= (u8)(1u << k);
    return vcom_in(&m->com[k], reg, timer_ticks());
}

static int com_out(struct ndm *m, u32 port, u8 v)
{
    u32 reg;
    int k = com_of(port, &reg);

    if (k < 0)
        return 0;
    m->com_used |= (u8)(1u << k);
    vcom_out(&m->com[k], reg, v, timer_ticks());
    return 1;
}

static int com_in(struct ndm *m, u32 port, u8 *v)
{
    u32 reg;
    int k = com_of(port, &reg);

    if (k < 0)
        return 0;
    m->com_used |= (u8)(1u << k);
    *v = vcom_in(&m->com[k], reg, timer_ticks());
    return 1;
}

static u8 in8(struct ndm *m, u32 port)
{
    u8 v;
    unsigned g;

    if (m->full && port >= 0x3B0 && port < 0x3E0) {
        if (port == 0x3DA || port == 0x3BA)
            m->status_traps++;                  /* (passed, not trapped, in its turns: cpu_io_status) */
        return inb(port);                       /* (full-screen: the card's own VGA, N6f) */
    }
    {                                           /* (N6g.5: the PC's FM chip and MPU-401, borrowed) */
        u32 which;
        int real = chip_port(m, port, &which);

        if (real >= 0)
            return !chip_mine(m, which == MIDI_FM ? &fm_owner : &mpu_owner, which) ? 0xFF
                   : real >= SOFT_FM ? midi_soft_in((u32)real - SOFT_FM) : inb((u16)real);
    }
    if (sb_in(m, port, &v))
        return v;
    if (com_in(m, port, &v))
        return v;
    if (vvga_in(&m->vga, port, &g))             /* (its DAC and CGA's colour register: N6e) */
        return (u8)g;
    switch (port) {
    case 0x20: case 0x21: case 0xA0: case 0xA1:
        return vpic_read(&m->pic, (u16)port);
    case 0x40:
        pit_fine(m);                            /* (N6g.5: its count between ticks moves) */
        pit_due(m);
        return vpit_read(&m->pit);
    case 0x60:
        return kb_data(m);
    case 0x64:
        return kb_status(m);
    case 0x71:                                  /* (as an app's: the update flag from the chip, 24-hour BCD, no
                                                   interrupts; the time and the CMOS as the PC's) */
        switch (m->rtc_index) {
        case 0x0A: return (u8)((rtc_read(0x0A) & 0x80) | 0x26);
        case 0x0B: return 0x02;
        case 0x0C: return 0x00;
        case 0x0D: return 0x80;
        default: return rtc_read(m->rtc_index);
        }
    case 0x201:                                 /* the game port: the focused machine's (others: no joystick) */
        if (!joy_mine(m))
            return 0xFF;
        return joy_virtual() ? joy_in() : inb(0x201);
    case 0x3D4: case 0x3B4:                     /* its CRTC (N6c): the index, the registers it has set */
        return m->crtc_index;
    case 0x3D5: case 0x3B5:
        return m->crtc_index < sizeof m->crtc ? m->crtc[m->crtc_index] : 0;
    case 0x3DA: case 0x3BA:                     /* the status: a retrace a millisecond long 70 times a second, as an
                                                   app's (a program's wait for one ends); the attribute flip-flop to
                                                   its index */
        m->attr_flip = 0;
        return timer_ticks() % 15 == 0 ? 0x09 : 0x00;
    case 0x3C0:
        return m->attr_index;
    case 0x3C1:
        return (m->attr_index & 0x1F) == 0x10 ? m->attr_mode : 0;
    case 0x3CC:                                 /* the miscellaneous output: colour, 25 MHz */
        return 0x67;
    case 0x3C2: case 0x3C3: case 0x3C4: case 0x3C5: case 0x3C6: case 0x3C7: case 0x3C8: case 0x3C9:
    case 0x3CA: case 0x3CE: case 0x3CF:         /* (the rest of the VGA's: nothing of it kept yet) */
        return 0;
    case 0x61:                                  /* (the refresh bit toggles, as programs' delay loops wait for) */
        m->p61 ^= 0x10;
        return m->p61;
    default:
        port_note(m, "in", port);
        return 0xFF;
    }
}

static void out8(struct ndm *m, u32 port, u8 v)
{
    if (!m->full && port == 0x3C4)
        m->seq_idx = v;                         /* (the sequencer's index, for mode X below) */
    if (!m->full && port == 0x3C5 && m->seq_idx == 4 && !(v & 0x08) && m->vga.st.kind == VGA_13H
        && full_from_13h(m) == 0) {
        kprintf("GLOS-NDOS full prog=%s unchained\n", m->name);
        outb(0x3C4, m->seq_idx);                /* (chain-4 off: mode X, full-screen, N6f; the write made below) */
    }
    if (m->full && port >= 0x3B0 && port < 0x3E0) {
        outb(port, v);                          /* (full-screen: the card's own VGA, N6f) */
        return;
    }
    {                                           /* (N6g.5: the PC's FM chip and MPU-401, borrowed: chip_mine) */
        u32 which;
        int real = chip_port(m, port, &which);

        if (real >= 0) {
            if (!chip_mine(m, which == MIDI_FM ? &fm_owner : &mpu_owner, which))
                return;
            if (real >= SOFT_FM)
                midi_soft_out((u32)real - SOFT_FM, v);
            else
                outb((u16)real, v);
            return;
        }
    }
    if (sb_out(m, port, v))
        return;
    if (com_out(m, port, v))
        return;
    if ((port == 0x3B8 || port == 0x3BF) && (v & 0x03) && !m->hframe[0] && vmem_take(m, m->hframe, 0xB0000, 8) != 0)
        kprintf("GLOS-NDOS hercules prog=%s no-memory\n", m->name);   /* (Hercules' first page: N6e) */
    if (vvga_out(&m->vga, port, v)) {           /* (its DAC, CGA's and Hercules' registers: N6e) */
        if (m->vga.st.kind != VGA_TEXT)
            take_screen(m);
        return;
    }
    switch (port) {
    case 0x20: case 0x21: case 0xA0: case 0xA1:
        vpic_write(&m->pic, (u16)port, v);
        return;
    case 0x40:
        vpit_write(&m->pit, v, timer_ticks());
        return;
    case 0x43:
        pit_fine(m);
        pit_due(m);
        vpit_control(&m->pit, v);
        return;
    case 0x60:
        kb_write(m, v);
        return;
    case 0x64:
        kb_command(m, v);
        return;
    case 0x70:
        m->rtc_index = v & 0x7F;                /* (NMI's bit not its) */
        return;
    case 0x71:                                  /* (its CMOS is the PC's: not written) */
        return;
    case 0x201:
        if (joy_mine(m)) {
            if (joy_virtual())
                joy_out();
            else
                outb(0x201, v);
        }
        return;
    case 0x3D4: case 0x3B4:
        m->crtc_index = v;
        return;
    case 0x3D5: case 0x3B5:                     /* (the cursor's place, 0Eh/0Fh, and its shape, 0Ah/0Bh, kept in
                                                   the BDA as the BIOS reads them back) */
        if (m->crtc_index < sizeof m->crtc) {
            m->crtc[m->crtc_index] = v;
            if (m->crtc_index == 0x0E || m->crtc_index == 0x0F) {
                u32 at = (u32)m->crtc[0x0E] << 8 | m->crtc[0x0F], cols = v_cols(m);

                take_screen(m);
                m->mem[0x450] = (u8)(at % cols), m->mem[0x451] = (u8)(at / cols);
            } else if (m->crtc_index == 0x0A)
                m->mem[0x461] = v;
            else if (m->crtc_index == 0x0B)
                m->mem[0x460] = v;
        }
        return;
    case 0x3C0:                                 /* the attribute controller: an index, then its data */
        if (!m->attr_flip)
            m->attr_index = v;
        else if ((m->attr_index & 0x1F) == 0x10)
            m->attr_mode = v;
        m->attr_flip ^= 1;
        return;
    case 0x3C2: case 0x3C4: case 0x3C5: case 0x3C6: case 0x3C7: case 0x3C8: case 0x3C9: case 0x3CE: case 0x3CF:
        return;                                 /* (the rest of the VGA's: taken, nothing kept yet) */
    case 0x61:
        m->p61 = (u8)((m->p61 & 0x10) | (v & ~0x10));
        return;
    default:
        port_note(m, "out", port);
    }
}

/* Full-screen: the card's own I/O BARs, as its memory BARs are (ndm_lfb_ok, N6g.2): a Radeon's registers by port, as
   DOS-GL's HAL reaches them while it starts the command processor (DOS-GL's first VDS run in a machine on the P3,
   2026-12-08: the reads came back as all ones there, and its CP never started); no other device's. 1 if
   [port, port + width) is inside one of them. */
static int card_port(struct ndm *m, u32 port, u32 width)
{
    const struct pci_dev *card = 0;
    u32 k;

    if (!m->full || !(card = ndm_card()))
        return 0;
    for (k = 0; k < 6; k++) {
        u32 b = card->bar[k] & ~3u;

        if ((card->bar[k] & 1) && b && card->bar_size[k] && port >= b && port + width <= b + card->bar_size[k])
            return 1;
    }
    return 0;
}

static u32 port_in_(struct ndm *m, u32 port, u32 width);
static void port_out_(struct ndm *m, u32 port, u32 v, u32 width);

/* (glos pmc prof: each port's traps and their cycles, by port and way, 2026-12-13: what a machine's program pays
   for its port I/O beside the system VM's, the PIT's reads first) */
static u32 port_in(struct ndm *m, u32 port, u32 width)
{
    u64 t;
    u32 v;

    if (!prof_on)
        return port_in_(m, port, width);
    t = prof_tsc();
    v = port_in_(m, port, width);
    prof_port_add(port, 0, prof_tsc() - t);
    return v;
}

static void port_out(struct ndm *m, u32 port, u32 v, u32 width)
{
    u64 t;

    if (!prof_on) {
        port_out_(m, port, v, width);
        return;
    }
    t = prof_tsc();
    port_out_(m, port, v, width);
    prof_port_add(port, 1, prof_tsc() - t);
}

static u32 port_in_(struct ndm *m, u32 port, u32 width)
{
    u32 v = 0, i;

    if (card_port(m, port, width))              /* (its own width: a dword register read as one) */
        return width == 4 ? inl((u16)port) : width == 2 ? inw((u16)port) : inb((u16)port);

    if (port == 0xCF8 && width == 4)            /* (PCI's configuration, N6g.2: whole, not a byte at a time) */
        return m->pci_addr;
    if (port >= 0xCFC && port <= 0xCFF)
        return (m->pci_addr & 0x80000000u) ? pci_cfg_in(m, m->pci_addr, (m->pci_addr & 0xFC) | (port & 3), (int)width)
                                           : (width == 4 ? 0xFFFFFFFFu : width == 2 ? 0xFFFFu : 0xFFu);

    for (i = 0; i < width; i++)
        v |= (u32)in8(m, port + i) << (8 * i);
    return v;
}

static void port_out_(struct ndm *m, u32 port, u32 v, u32 width)
{
    u32 i;

    if (card_port(m, port, width)) {
        if (width == 4)
            outl((u16)port, v);
        else if (width == 2)
            outw((u16)port, (u16)v);
        else
            outb((u16)port, (u8)v);
        return;
    }

    if (port == 0xCF8 && width == 4) {
        m->pci_addr = v;
        return;
    }
    if (port >= 0xCFC && port <= 0xCFF) {
        if (m->pci_addr & 0x80000000u)
            pci_cfg_out(m, m->pci_addr, (m->pci_addr & 0xFC) | (port & 3), v, (int)width);
        return;
    }

    for (i = 0; i < width; i++)
        out8(m, port + i, (u8)(v >> (8 * i)));
}

/* INS/OUTS (a REP's count in CX): ES:DI or DS:SI, forward or back by DF. */
static void string_io(struct ndm *m, struct trapframe *tf, const struct v86insn *in)
{
    u32 port = tf->edx & 0xFFFF, n = in->rep ? tf->ecx & 0xFFFF : 1, w = in->width, k;
    int step = (tf->eflags & 0x400) ? -(int)w : (int)w;

    for (k = 0; k < n; k++) {
        if (in->kind == V86_INS) {
            u32 v = port_in(m, port, w), a = lin_of(tf->v86_es, tf->edi), j;

            for (j = 0; j < w; j++)
                wr8(a + j, v >> (8 * j));
            LO16(tf->edi, (tf->edi + (u32)step) & 0xFFFF);
        } else {
            u32 seg = in->seg == 0 ? tf->v86_es : in->seg == 1 ? tf->cs : in->seg == 2 ? tf->ss
                      : in->seg == 4 ? tf->v86_fs : in->seg == 5 ? tf->v86_gs : tf->v86_ds;  /* (v86.c's seg_reg) */
            u32 a = lin_of(seg, tf->esi), v = 0, j;

            for (j = 0; j < w; j++)
                v |= (u32)rd8(a + j) << (8 * j);
            port_out(m, port, v, w);
            LO16(tf->esi, (tf->esi + (u32)step) & 0xFFFF);
        }
    }
    if (in->rep)
        LO16(tf->ecx, 0);
}

/* ---- the traps */

void ndm_exception(struct trapframe *tf)
{
    struct ndm *m = machine();
    struct v86insn in;
    u8 code[V86_MAX_LEN];
    u32 ip = tf->eip & 0xFFFF, i, f, v;

    if (tf->vec == 6 && (tf->cs & 0xFFFF) == STUB_SEG && ip < 512 && !(ip & 1)) {
        /* Through the table: the INT's IP, CS and FLAGS on its stack; the answer's arithmetic flags kept. */
        u32 n = ip / 2;

        tf->eip = pop16(tf);
        tf->cs = pop16(tf);
        f = pop16(tf);
        tf->eflags = (tf->eflags & ~0xFFFu) | (f & 0xFFF & ~EFL_IF) | EFL_IF;
        vif_set(m, tf, (f & EFL_IF) != 0);
        answer(m, tf, n);
        return;
    }
    if (tf->vec == 6 && (tf->cs & 0xFFFF) == NDM_BIOS_SEG && ip == BIOS_XMS + 5 && m->xms) {
        xms_call_in(m->xms, tf);                /* (its XMS driver's far call; the RETF after the ARPL returns) */
        tf->eip = (ip + 2) & 0xFFFF;
        return;
    }
    if (tf->vec == 6 && (tf->cs & 0xFFFF) == EMM_SEG && ip == 0x14 && m->ems) {
        tf->eip = pop16(tf);                    /* (INT 67h through its table: as its vectors' ARPLs) */
        tf->cs = pop16(tf);
        f = pop16(tf);
        tf->eflags = (tf->eflags & ~0xFFFu) | (f & 0xFFF & ~EFL_IF) | EFL_IF;
        vif_set(m, tf, (f & EFL_IF) != 0);
        ems_int(m, tf);
        return;
    }
    if (tf->vec == 6 && (tf->cs & 0xFFFF) == CD_SEG && (ip == 0x16 || ip == 0x18) && m->cd.hdr_seg) {
        u32 es = tf->v86_es & 0xFFFF, bx = tf->ebx & 0xFFFF;

        tf->eip = pop16(tf);                    /* (its CD driver called itself: the far call's RETF) */
        tf->cs = pop16(tf);
        if (ip == 0x16)
            mscdex_strategy(&m->cd, es, bx);
        else {
            sti();
            mscdex_interrupt(&m->cd);
            cli();
        }
        return;
    }
    if (tf->vec == 6 && (tf->cs & 0xFFFF) == NDM_BIOS_SEG && ip == BIOS_RESET)
        end(m, 0, "reboot");                    /* (FFFF:0000: a program that restarts the PC ends its machine) */
    if (tf->vec == 6 && (tf->cs & 0xFFFF) == NDM_BIOS_SEG && (m->dpmi || ip == BIOS_DPMI || ip == BIOS_TERM)
        && dpmi_v86_bp(tf))
        return;                                 /* (the DPMI host's: its mode switch, a nested call's end, the raw
                                                   switch, a client's end, a callback; N6d. BIOS_TERM with no
                                                   client: its context is gone by the time DOS ends the program and
                                                   comes back through PSP:0Ah, to its parent's terminate address
                                                   (the host's term[]): a DPMI program run by COMMAND.COM in a
                                                   machine faulted there, f000:f006, N6g.5's bench A, 2026-12-09) */
    if (tf->vec == 6 && m->ch.at && cmdcom_call_in(&m->ch, tf))
        return;                                 /* (GLOS's COMMAND.COM asks what next: N6g.3. After the DPMI host's
                                                   stops, which a real-mode callback reaches hundreds of times a
                                                   frame: COMMAND.COM's code is never in the BIOS's segment) */
    if (tf->vec == 6 && (tf->cs & 0xFFFF) == C23_SEG && ip == MEV_OFF && m->ms.in_handler) {
        mouse_back(m, tf);                      /* (its event routine's RETF) */
        return;
    }
    if (tf->vec == 6 && (tf->cs & 0xFFFF) == C23_SEG && ip == C23_OFF) {
        ctrl_c_back(m, tf);
        return;
    }
    if (tf->vec == 13) {
        for (i = 0; i < V86_MAX_LEN; i++)
            code[i] = rd8(lin_of(tf->cs, ip + i));
        switch (v86_decode(code, V86_MAX_LEN, &in)) {
        case V86_INT:                           /* (without VME every INT traps: through its vector as the CPU
                                                   would where a resident program hooked it, the 486's TSRs seeing
                                                   their INT 2Fh as the bf6's do through VME; its own stub's
                                                   answered here at once, no second trap: N6g.4) */
            tf->eip = (tf->eip + in.len) & 0xFFFF;
            if (!is_stub(in.imm))
                reflect(m, tf, in.imm);
            else
                answer(m, tf, in.imm);
            return;
        case V86_CLI:
        case V86_STI:
            vif_set(m, tf, in.kind == V86_STI); /* (with VME a STI traps only while an interrupt waits: VIP) */
            tf->eip = (tf->eip + in.len) & 0xFFFF;
            return;
        case V86_PUSHF:                         /* (without VME: IOPL 3 and its own NT in the image, as the system
                                                   VM's and a VME CPU's show it: CPU detection finds a 386, bits
                                                   12-14 neither all clear nor all set. Before, IOPL 0 and NT clear
                                                   read as a 286's: "DOSLFN ... Requires at least a 386" on the 486;
                                                   and PUSHFD/POPFD/IRETD (66h) moved the stack by 2, not 4) */
            f = (tf->eflags & 0x0FD5u & ~EFL_IF) | 0x3002u | m->vnt | (vif_of(m, tf) ? EFL_IF : 0);
            if (in.opsize == 4) {
                push16(tf, (tf->eflags & flags_high()) >> 16);
                push16(tf, f);
            } else
                push16(tf, f);
            tf->eip = (tf->eip + in.len) & 0xFFFF;
            return;
        case V86_POPF:
            f = pop16(tf);
            if (in.opsize == 4)
                tf->eflags = (tf->eflags & ~flags_high()) | ((pop16(tf) << 16) & flags_high());
            tf->eflags = (tf->eflags & ~0x0FD5u) | (f & 0x0FD5u) | EFL_IF;
            m->vnt = (u16)(f & 0x4000u);
            vif_set(m, tf, (f & EFL_IF) != 0);
            tf->eip = (tf->eip + in.len) & 0xFFFF;
            return;
        case V86_IRET:
            if (in.opsize == 4) {               /* (IRETD: EIP, CS and EFLAGS a dword each, IP and CS's low words
                                                   kept: V86 mode) */
                tf->eip = pop16(tf);
                pop16(tf);
                tf->cs = pop16(tf);
                pop16(tf);
                f = pop16(tf);
                tf->eflags = (tf->eflags & ~flags_high()) | ((pop16(tf) << 16) & flags_high());
            } else {
                tf->eip = pop16(tf);
                tf->cs = pop16(tf);
                f = pop16(tf);
            }
            tf->eflags = (tf->eflags & ~0x0FD5u) | (f & 0x0FD5u) | EFL_IF;
            m->vnt = (u16)(f & 0x4000u);
            vif_set(m, tf, (f & EFL_IF) != 0);
            return;
        case V86_HLT:                           /* (until an interrupt for it, or its timer's next period; GLOS's
                                                   COMMAND.COM's wait ends at once when it has something to do) */
            tf->eip = (tf->eip + in.len) & 0xFFFF;
            if (!vpic_pending(&m->pic) && !m->owed && !cmdcom_host_pending(&m->ch))
                thread_wait(waitq_named(&m->wq, "machine"), timer_ticks() + idle_ticks(m));
            return;
        case V86_IN:
            v = port_in(m, in.port_dx ? tf->edx & 0xFFFF : in.imm, in.width);
            if (in.width == 1)
                tf->eax = (tf->eax & ~0xFFu) | v;
            else if (in.width == 2)
                LO16(tf->eax, v);
            else
                tf->eax = v;
            tf->eip = (tf->eip + in.len) & 0xFFFF;
            return;
        case V86_OUT:
            port_out(m, in.port_dx ? tf->edx & 0xFFFF : in.imm, tf->eax, in.width);
            tf->eip = (tf->eip + in.len) & 0xFFFF;
            return;
        case V86_INS:
        case V86_OUTS:
            string_io(m, tf, &in);
            tf->eip = (tf->eip + in.len) & 0xFFFF;
            return;
        default:
            break;
        }
    }
    if (tf->vec == 14 && m->screen && m->line && (tf->err & 2)) {
        u32 a = read_cr2();

        if (a >= TEXT_BASE && a < TEXT_END) {   /* (a write to its screen: it takes it, and the write is made again) */
            take_screen(m);
            return;
        }
    }
    switch (tf->vec) {                          /* (2026-12-24, DOS-Ports' Car & Driver on bench A: its divide error,
                                                   caught by its own INT 0 handler on DOS, its 3D code's recovery from
                                                   an overflowing projection, ended its machine here) */
    case 0: case 1: case 3: case 4: case 5: case 6: case 7: case 12: case 19: {
        u32 n = tf->vec == 19 ? 6 : tf->vec;    /* (#XM as plain DOS's #UD, as the system VM gives it: v86.c) */
        if (!is_stub(n)) {                      /* the program's own handler: through its vector as a real-mode CPU
                                                   delivers it (a fault's IP the instruction's own, as a 286 and up);
                                                   GLOS's own vectors' answers have none, and end it as before */
            if (m->exc_said < 4) {              /* (counted to 4 and no further: a byte that wrapped said 4 more every
                                                   256, 48 lines in Car & Driver's drive on bench A, 12-24) */
                m->exc_said++;
                kprintf("GLOS-NDOS exception prog=%s vec=%u cs:ip=%04x:%04x through its own vector %04x:%04x\n",
                        m->name, tf->vec, tf->cs & 0xFFFF, ip, rd16(n * 4 + 2), rd16(n * 4));
            }
            reflect(m, tf, n);
            return;
        }
        break;
    }
    default:
        break;
    }
    kprintf("GLOS-NDOS fault prog=%s vec=%u cs:ip=%04x:%04x err=%x cr2=%x\n", m->name, tf->vec, tf->cs & 0xFFFF, ip,
            tf->err, tf->vec == 14 ? read_cr2() : 0);
    dpmi_ctx_say("fault");                     /* (#94) */
    end(m, 255, "fault");
}

/* On every way back to its code, either mode: its command gone, it ends; its timer's periods owed it (one at a time:
   the next once the last one's interrupt has ended); its screen's changes to its reader; its keys to its 8042. */
/* (2026-12-11) glos shot's capture (shot.c, on the VM thread) of the card a full-screen machine has: the machine
   stands still at its next turn until the capture is done, so that its program draws nothing while the capture
   moves the card's bank, planes and index registers (they are put back after, as for a system VM program stopped
   between two instructions: ROSS's ndswitch find, the bank register two threads moved at once). At most 2 s,
   whatever the capture does. */
static void park(struct ndm *m)
{
    u32 fl = irq_save(), t0 = timer_ticks();

    sti();
    m->parked = 1;
    while (m->park_req && timer_ticks() - t0 < 2048)
        thread_wait(waitq_named(&m->wq, "machine"), timer_ticks() + 16);
    m->parked = 0;
    cli();
    irq_restore(fl);
}

int ndm_shot_park_ask(void)
{
    struct ndm *m = screen_m;
    u32 f;

    if (!m || !m->full || current == m->t)
        return 0;
    f = irq_save();
    m->park_req = 1;
    thread_wake(&m->wq);
    thread_wake(&m->kq);
    irq_restore(f);
    return 1;
}

int ndm_shot_parked(void)
{
    struct ndm *m = screen_m;

    return !m || !m->park_req || m->parked;
}

void ndm_shot_unpark(void)
{
    struct ndm *m = screen_m;

    if (m && m->park_req) {
        m->park_req = 0;
        thread_wake(&m->wq);
    }
}

static void turn(struct ndm *m)
{
    if (m->park_req)
        park(m);
    if (m->sw_req)
        screen_req(m);                          /* (Ctrl+Alt+Tab, Alt+Enter: between its instructions, N6f) */
    if (m->stop)
        end(m, m->stop_code ? m->stop_code & 0xFF : 255, "stopped");
    seq_due(m);
    {
        u32 was = m->pit.at;

        u32 k = vpit_tick(&m->pit, timer_ticks());

        m->owed += k;
        if (k && m->app)                        /* (N6g.6b: the BIOS's tick its handler will have counted by then,
                                                   for its app's other threads' reads: thread_pit_fine) */
            m->tick_due = bios_tick(m) + k;
        if (m->pit.at != was || !m->pit_how)
            pit_base(m);                        /* (N6g.5: a tick counted: the fine measure from here; within a
                                                   tick it runs on from that tick's base) */
    }
    if (m->ms.dirty)
        ms_cursor(m);                           /* (N6g.5: its mouse cursor where it has moved to) */
    if (m->screen && !m->line && m->kick && timer_ticks() - m->kick_at >= 32) {
        m->kick_at = timer_ticks();             /* (its screen's changes go when its reader reads: ndm_read) */
        m->kick(m->kick_ctx);
    }
    if (m->owed > 18)
        m->owed = 18;
    if (m->owed && !(m->pic.p[0].irr & 1) && !(m->pic.p[0].isr & 1)) {
        m->owed--;
        vpic_raise(&m->pic, 0);
    }
    kb_feed(m);
    com_tick(m);
}

/* (#86, 2026-12-13) Its DPMI client's cheap #GPs, straight from trap_dispatch (host.c's dpmi_gp_fast has the bytes,
   b[1] only for E4h/E6h): CLI; STI with nothing waiting on its PIC (else the general way, which delivers it); its
   PIT's count read, IN AL,40h or IN AL,DX with DX 40h; channel 0's latch, OUT 43h,AL or OUT DX,AL with AL's top
   nibble clear. As in8's and out8's ways for those ports (nothing before their switch answers 40h or 43h). An
   interrupt that falls due meanwhile is delivered at its next general entry (the scheduler's tick's at the latest),
   as the system VM's fast path has it. 1 done, 0 the general way. */
int ndm_gp_fast(struct trapframe *tf, const u8 *b)
{
    struct ndm *m = machine();
    u32 port, v;

    if (!m || m->stop || !m->dpmi)
        return 0;
    switch (b[0]) {
    case 0xFA:
        current->vif = 0;
        tf->eip += 1;
        return 1;
    case 0xFB:
        if (vpic_pending(&m->pic))
            return 0;
        current->vif = 1;
        tf->eip += 1;
        return 1;
    case 0xE4:
    case 0xEC:
        port = b[0] == 0xE4 ? b[1] : (tf->edx & 0xFFFF);
        if (port != 0x40)
            return 0;
        pit_fine(m);
        if (vpit_wraps(&m->pit))                /* (2026-12-14: a period ended: the general way, which gives it and
                                                   delivers its interrupt on the way back) */
            return 0;
        tf->eax = (tf->eax & ~0xFFu) | vpit_read(&m->pit);
        tf->eip += b[0] == 0xE4 ? 2u : 1u;
        if (prof_on)
            prof_port_add(port, 0, 0);
        return 1;
    case 0xE6:
    case 0xEE:
        port = b[0] == 0xE6 ? b[1] : (tf->edx & 0xFFFF);
        v = tf->eax & 0xFF;
        if (port != 0x43 || (v & 0xF0))
            return 0;
        pit_fine(m);
        if (vpit_wraps(&m->pit))                /* (as IN AL,40h's) */
            return 0;
        vpit_control(&m->pit, (u8)v);
        tf->eip += b[0] == 0xE6 ? 2u : 1u;
        if (prof_on)
            prof_port_add(port, 1, 0);
        return 1;
    }
    return 0;
}

/* Back into its V86 code: an interrupt its PIC has for it, while its IF is on, to its DPMI client's protected-mode
   handler first (N6d), else delivered as the CPU delivers one; its mouse's event routine; with VME, VIF as its IF
   and VIP while one waits behind IF off (its STI then traps, and it comes here again). */
void ndm_return(struct trapframe *tf)
{
    struct ndm *m = machine();
    int vec;

    if (!m || !(tf->eflags & EFL_VM))
        return;
    turn(m);
    if (vif_of(m, tf) && vpic_pending(&m->pic) && (vec = vpic_ack(&m->pic)) >= 0) {
        if (m->dpmi && dpmi_irq(tf, (u8)vec)) {
            dpmi_return(tf);                    /* (now in protected mode, in its handler) */
            return;
        }
        reflect(m, tf, (u32)vec);
    } else {
        mouse_event(m, tf);
    }
    if (vm.vme) {
        tf->eflags &= ~(EFL_VIF | EFL_VIP);
        if (current->vif)
            tf->eflags |= EFL_VIF;
        else if (vpic_pending(&m->pic))
            tf->eflags |= EFL_VIP;
    }
}

/* (2026-12-09, the owner's "Learn, then direct mode", in a machine too) Its DPMI client's protected-mode code with
   its virtual IF clear while an interrupt waits on its PIC, past 50 of the timer's ticks seen so: as a rule a POPF
   meant to turn its interrupts back on, which at IOPL 0 changes nothing (vdev.c's watchdog finds the same in the
   system VM: Duke Nukem 3D v1.5's sound and timer library). Said once; the program its user started noted
   (kernel/ndos/started.c, as session.c's: up the PSPs from the one running to the machine's first program, that
   one unless it is COMMAND.COM, else what that started; never a batch file, nor an extender a bound program's stub
   runs: DOS Ports' original Duke learned "DOS4GW", 2026-12-10). At the machine's end direct = 1 goes into its
   profile (session_learn_direct): its next start is the system VM's direct mode (GLOS's shell sends a direct
   profile's program there), where its POPF restores the real flag. Ticks are counted one by one as seen, not by
   the counter's difference (the counter jumps when the clock catches up: vdev.c). */
static unsigned char m_byte(void *ctx, unsigned long lin)
{
    const struct ndm *m = ctx;
    const struct dpmi_ctx *c = m->dpmi;

    if (c && c->env_seg && (lin == (u32)c->psp * 16u + 0x2C || lin == (u32)c->psp * 16u + 0x2D))
        return lin & 1 ? (u8)(c->env_seg >> 8) : (u8)c->env_seg;   /* (its DPMI client's PSP:2Ch is its
                                                   environment's selector while it runs: the segment it had, which
                                                   the host keeps; as session.c's vm_byte) */
    return lin < LOW_PAGES * 4096u ? m->mem[lin] : 0;
}

/* (N6g.6b) Whether the program its client runs is built as a GLOS app: glosmark.py's mark in its file's MZ header
   ("GLOSAPP1", or "GLOSAPPS" at 1Ch), its path from the end of its environment (DOS 3's), read through GLOS's own
   files. An app that skipped INIT (WEB -dump) may be made an app by its first network call; a plain program not. */
int ndm_client_marked(void *mv)
{
    struct ndm *m = mv;
    u32 psp, env, a, i, end;
    char path[128];
    const char *rest;
    struct fsv_vol *v;
    struct fsv_file *f;
    u8 head[0x24];
    long got = -1;

    if (!m)
        return 0;
    psp = dos_cur_psp(&m->dos);
    env = m_byte(m, psp * 16u + 0x2C) | (u32)m_byte(m, psp * 16u + 0x2D) << 8;
    if (!env || (a = env * 16u) >= LOW_END)
        return 0;
    for (end = a + 32768u; a + 1 < end && a + 1 < LOW_END && (m_byte(m, a) || m_byte(m, a + 1)); a++)
        ;
    a += 4;                                     /* (the double NUL, then the count of strings after it: 1) */
    for (i = 0; i < sizeof path - 1 && a + i < LOW_END && (path[i] = (char)m_byte(m, a + i)) != 0; i++)
        ;
    path[i] = 0;
    if (i < 4 || path[1] != ':' || !(v = kfile_volume(path, &rest)) || !(f = kmalloc(sizeof *f)))
        return 0;
    if (fsv_open(v, rest, FSV_READ, FSV_DENY_NONE, f) == 0) {
        got = fsv_read(f, head, sizeof head);
        fsv_close(f);
    }
    kfree(f);
    return got == (long)sizeof head && head[0] == 'M' && head[1] == 'Z' && !memcmp(head + 0x1C, "GLOSAPP", 7)
           && (head[0x23] == '1' || head[0x23] == 'S');
}

static void stuck_watch(struct ndm *m, const struct trapframe *tf)
{
    u32 now, i;
    char n[13];

    if (current->vif || !vpic_pending(&m->pic)) {
        m->stuck_n = 0;
        return;
    }
    now = timer_ticks();
    if (now == m->stuck_tick)
        return;
    m->stuck_tick = now;
    if (++m->stuck_n <= 51 || m->stuck_warned)
        return;
    m->stuck_warned = 1;
    if (!m->root_psp || m->root_psp >= 0xA000
        || dos_started_prog(m_byte, m, dos_cur_psp(&m->dos),
                            m_byte(m, m->root_psp * 16u + 0x16) | (unsigned)m_byte(m, m->root_psp * 16u + 0x17) << 8,
                            n, sizeof n) != 0)
        n[0] = 0;
    for (i = 0; n[i] && n[i] != '.'; i++) ;
    if (n[0] && !n[i] && !strncmp(m->name, n, i) && m->name[i] == '.' && strlen(m->name) < sizeof m->learn_prog)
        memcpy(n, m->name, strlen(m->name) + 1);       /* (a memory block's name: the machine's own, with its
                                                   extension) */
    kprintf("GLOS-WARN vif-stuck at=%04x:%08x pm=1 machine=%u prog=%s\n", tf->cs & 0xFFFF, tf->eip, m->id,
            n[0] ? n : m->name);
    if (n[0])
        memcpy(m->learn_prog, n, sizeof m->learn_prog);
}

/* Back into its DPMI client's protected-mode code (dpmi_return, N6d): as ndm_return, its interrupts to the client's
   handlers or, through the host's, its real-mode ones nested; its mouse's event routine nested too (a real-mode
   one, or the client's callback). */
void ndm_dpmi_return(struct trapframe *tf)
{
    struct ndm *m = machine();
    int vec;

    turn(m);
    if (m->app && !(tf->eflags & EFL_VM) && !m->dos_depth)
        app_machine_turn(m->app, 0, dos_cur_psp(&m->dos));     /* (N6g.6b: its app's other thread's DOS call) */
    if (m->dpmi && !(tf->eflags & EFL_VM))
        stuck_watch(m, tf);
    while (m->dpmi && current->vif && vpic_pending(&m->pic) && (vec = vpic_ack(&m->pic)) >= 0) {
        if (dpmi_irq(tf, (u8)vec))
            return;                             /* (its handler first, its virtual IF off) */
        rm_irq(tf, (u8)vec);
    }
    if (m->dpmi && current->vif && m->ms.handler && !m->ms.in_handler && (m->ms.pending & m->ms.mask)) {
        struct rmregs r;
        u32 ev = m->ms.pending & m->ms.mask;

        m->ms.pending = 0;
        memset(&r, 0, sizeof r);
        r.eax = ev, r.ebx = m->ms.buttons, r.ecx = (u32)m->ms.x & 0xFFFF, r.edx = (u32)m->ms.y & 0xFFFF;
        r.esi = (u32)m->ms.ex & 0xFFFF, r.edi = (u32)m->ms.ey & 0xFFFF;
        m->ms.ex = m->ms.ey = 0;
        r.flags = 2;                            /* (interrupts off, as a driver calls it) */
        r.cs = (u16)(m->ms.handler >> 16), r.ip = (u16)m->ms.handler;
        m->ms.in_handler = 1;
        current->vif = 0;
        rm_call(tf, &r, RM_FAR, 0, 0, 0);
        current->vif = 1;
        m->ms.in_handler = 0;
    }
}

/* ---- what's typed */

static int key_wait(void *ctx)
{
    struct ndm *m = ctx;

    u32 f;

    if (m->stop || m->gone || (m->eof && !m->full))
        return -1;                              /* (full-screen, its keys are the PC's keyboard's: its stream's
                                                   end is no end of its input, N6f) */
    if (m->app && m->dos_depth == 1)            /* (N6g.6b) its app waits for a key: another thread's file call
                                                   (one the console's wait doesn't take waits for its next return);
                                                   the console's call the only one open (not under an INT 24h's) */
        app_machine_turn(m->app, 1, dos_cur_psp(&m->dos));
    thread_wait(waitq_named(&m->kq, "keys"), timer_ticks() + (m->seq_n ? 31 : 1024));
    if (m->sw_req)
        screen_req(m);                          /* (its INT 16h's wait: a safe point too, N6f) */  /* (a second at most: then it looks again; a
                                                   held Esc's key in 30 ms) */
    f = irq_save();
    seq_due(m);
    irq_restore(f);
    return m->stop || m->gone ? -1 : 0;
}

static void key_idle(void *ctx)
{
    (void)ctx;
    thread_sleep_until(timer_ticks() + 1);
}

/* Keys from bytes (GLOS's DOS's: a sequence its key when it comes whole), each to its 8042 too (N6b). */
static void put_keys(struct ndm *m, const u8 *b, u32 n)
{
    u32 h = m->dos.khead, k;

    dos_type(&m->dos, b, n);
    for (k = h; k != m->dos.khead; k++)
        kb_key(m, m->dos.keys[k % (sizeof m->dos.keys / sizeof m->dos.keys[0])]);
}

/* (N6e) An absolute place for its mouse (its driver's 640 x 200 virtual screen) and its buttons now (1 left, 2
   right, 4 middle): the moves, presses and releases its driver says, as ms_input's. */
static void ms_at(struct ndm *m, s32 x, s32 y, u32 buttons)
{
    s32 dx = clampv(x, m->ms.minx, m->ms.maxx) - m->ms.x, dy = clampv(y, m->ms.miny, m->ms.maxy) - m->ms.y;
    u32 k, ev = 0;

    if (dx || dy) {
        s32 mdx = dx * (s32)m->ms.hratio / 8, mdy = dy * (s32)m->ms.vratio / 8;     /* (pixels as mickeys) */

        m->ms.mx += mdx, m->ms.my += mdy, m->ms.ex += mdx, m->ms.ey += mdy;
        m->ms.x += dx, m->ms.y += dy;
        m->ms.dirty = 1;                        /* (N6g.5: its cursor drawn again by its own thread) */
        ev |= 1;
    }
    for (k = 0; k < 3; k++) {
        u32 bit = 1u << k, was = m->ms.buttons & bit, now = buttons & bit;
        static const u8 down[3] = { 2, 8, 32 };

        if (now && !was)
            m->ms.presses[k]++, m->ms.px[k] = m->ms.x, m->ms.py[k] = m->ms.y, ev |= down[k];
        else if (!now && was)
            m->ms.releases[k]++, m->ms.rx[k] = m->ms.x, m->ms.ry[k] = m->ms.y, ev |= (u32)down[k] << 1;
    }
    m->ms.buttons = buttons & 7;
    m->ms.pending |= ev;
}

/* xterm's mouse report (CSI < b ; x ; y M or m: SGR, cells from 1, or pixels with ?1016h) as its mouse: a cell 8
   of its driver's pixels across and down; the Terminal's pixels at 2x (a 320-wide mode's x as the driver's own,
   its rows halved; Hercules' as they are). */
static void mouse_report(struct ndm *m, const u8 *s, u32 n)
{
    u32 v[3] = { 0, 0, 0 }, k = 0, i, bit;
    s32 x, y;

    for (i = 3; i + 1 < n && k < 3; i++) {
        if (s[i] == ';')
            k++;
        else if (s[i] >= '0' && s[i] <= '9')
            v[k] = v[k] * 10 + (u32)(s[i] - '0');
    }
    if (m->mouse_sent == 2) {
        x = (s32)v[1], y = (s32)v[2];
        if (m->vga.st.kind != VGA_HGC)
            y /= 2;
    } else
        x = ((s32)v[1] - 1) * 8, y = ((s32)v[2] - 1) * 8;
    bit = (v[0] & 3) == 0 ? 1 : (v[0] & 3) == 2 ? 2 : (v[0] & 3) == 1 ? 4 : 0;
    if (!(v[0] & 64) && !(v[0] & 32) && bit)    /* (not a wheel's, nor a move's: a press or a release) */
        m->mbuttons = s[n - 1] == 'M' ? m->mbuttons | bit : m->mbuttons & ~bit;
    ms_at(m, x, y, m->mbuttons);
}

/* The held sequence, whole or given up: a mouse report its mouse's, anything else keys. */
static void seq_done(struct ndm *m)
{
    if (m->seq_n >= 6 && m->seq[1] == '[' && m->seq[2] == '<'
        && (m->seq[m->seq_n - 1] == 'M' || m->seq[m->seq_n - 1] == 'm'))
        mouse_report(m, m->seq, m->seq_n);
    else
        put_keys(m, m->seq, m->seq_n);
    m->seq_n = 0;
}

/* (interrupts off) A lone Esc held long enough: its key. */
static void seq_due(struct ndm *m)
{
    if (m->seq_n && timer_ticks() - m->seq_at >= 30)
        seq_done(m);
}

void ndm_type(struct ndm *m, const u8 *b, u32 n)
{
    u32 f = irq_save(), i;

    for (i = 0; i < n; i++) {
        u8 c = b[i];

        if (!m->seq_n && c != 0x1B) {
            put_keys(m, &c, 1);
            continue;
        }
        if (m->seq_n && c == 0x1B)              /* (a new Esc: the old sequence as it is first) */
            seq_done(m);
        m->seq[m->seq_n++] = c, m->seq_at = timer_ticks();
        if (m->seq_n >= 2 && m->seq[1] == ']') {        /* (an OSC, the Terminal's: N6f.3's ESC ] 7801 ; full BEL;
                                                   any other taken and dropped, not typed) */
            if (c == 0x07 || m->seq_n == sizeof m->seq) {
                if (c == 0x07 && m->seq_n == 12 && !memcmp(m->seq + 2, "7801;full", 9) && !m->full)
                    m->sw_req = 2;
                m->seq_n = 0;
            }
            continue;
        }
        if (m->seq_n == 2 && c != '[' && c != 'O') {
            m->seq_n = 1, seq_done(m);          /* (Esc and a key: Esc's own, then that key) */
            put_keys(m, &c, 1);
        } else if (m->seq_n >= 3 && (c >= 0x40 && c <= 0x7E) && !(m->seq_n == 3 && m->seq[1] == '[' && c == '<'))
            seq_done(m);                        /* (its final byte: whole) */
        else if (m->seq_n == 3 && m->seq[1] == 'O')
            seq_done(m);
        else if (m->seq_n == sizeof m->seq)
            seq_done(m);
    }
    thread_wake(&m->kq);
    thread_wake(&m->wq);
    irq_restore(f);
}

void ndm_input_end(struct ndm *m)
{
    u32 f = irq_save();

    m->eof = 1;
    thread_wake(&m->kq);
    irq_restore(f);
}

void ndm_stop(struct ndm *m)
{
    u32 f = irq_save();

    m->stop = 1;
    thread_wake(&m->kq);
    irq_restore(f);
}

/* ---- starting one */

static void ndm_main(void *arg)
{
    struct ndm *m = arg;
    struct trapframe *tf = (struct trapframe *)(current->stack_top - sizeof *tf);

    cli();
    *tf = m->start;
    vm_enter(tf);
}

static void dos_out(void *ctx, const char *s, unsigned n) { v_out(ctx, s, n); }

/* The BIOS's data area as a program finds it: 640 KB, an 80 x 25 colour text screen, an empty keyboard buffer, a
   101-key keyboard, the ticks since midnight. */
static void bda(struct ndm *m)
{
    u8 *b = m->mem + 0x400;
    u32 t = clock_local() % 86400u * 18206u / 1000u;

#define W16(o, v) (b[o] = (u8)(v), b[(o) + 1] = (u8)((v) >> 8))
    W16(0x00, 0x03F8), W16(0x02, 0x02F8), W16(0x04, 0x03E8), W16(0x06, 0x02E8);  /* (its COM1-COM4: U9) */
    W16(0x10, 0x0820 | (vm_rd16(0x410) & 0x00C1));     /* (4 serial ports, 80x25 colour; the PC's floppies, which
                                                   its DOS has, N6g.2: the GUI toolkit's drive lists read them
                                                   here, N6g.6b) */
    W16(0x13, 640);
    W16(0x1A, 0x001E), W16(0x1C, 0x001E), W16(0x80, 0x001E), W16(0x82, 0x003E);
    b[0x49] = 3;
    W16(0x4A, 80);
    W16(0x4C, 4096);
    b[0x7C] = b[0x7D] = b[0x7E] = b[0x7F] = 1;  /* (INT 14h's time-outs: about a second each) */
    W16(0x60, 0x0607);
    W16(0x63, 0x03D4);
    b[0x65] = 0x29;
    W16(0x6C, t & 0xFFFF), W16(0x6E, t >> 16);
    b[0x84] = 24, b[0x85] = 16;
    b[0x96] = 0x10;
#undef W16
}

static unsigned long dos_now(void *ctx)
{
    u32 local = clock_local();

    (void)ctx;
    return local > 315532800u ? local - 315532800u : 0;        /* (seconds since 1980) */
}

static unsigned long dos_now_h(void *ctx, unsigned *hundredths)      /* (2026-12-18: INT 21h 2Ch's DL) */
{
    u32 h, local = clock_local_h(&h);

    (void)ctx;
    *hundredths = h;
    return local > 315532800u ? local - 315532800u : 0;
}

/* A machine on the system VM's drives starts in its program's folder (as the shell runs a program: N6a), the
   path's as given ("C:\TEST\A\NDOSTEST.EXE": "\TEST\A"), upper case; the root if it doesn't fit. */
static void in_its_folder(struct ndm *m, const char *path, int drive)
{
    const char *p = path && path[0] && path[1] == ':' ? path + 2 : path, *last = p ? strrchr(p, '\\') : 0;
    char *cwd = m->dos.cds.cwd[drive];
    u32 n, i;

    if (!last || last == p || *p != '\\')
        return;
    n = (u32)(last - p);
    if (n >= sizeof m->dos.cds.cwd[0])
        return;
    for (i = 0; i < n; i++)
        cwd[i] = (char)(p[i] >= 'a' && p[i] <= 'z' ? p[i] - 32 : p[i]);
    cwd[n] = 0;
}

/* ... or in a folder given ("D:\\WORK": the shell's, N6c), that drive the current one, if it is one of its. */
static void in_folder(struct ndm *m, const char *cwd)
{
    u32 d = (u32)((cwd[0] >= 'a' && cwd[0] <= 'z' ? cwd[0] - 32 : cwd[0]) - 'A'), i;
    char *c;

    if (d >= DOS_DRIVES || !m->dos.vol[d] || strlen(cwd + 2) >= sizeof m->dos.cds.cwd[0])
        return;
    m->dos.cds.current = d;
    c = m->dos.cds.cwd[d];
    for (i = 0; cwd[2 + i]; i++)
        c[i] = (char)(cwd[2 + i] >= 'a' && cwd[2 + i] <= 'z' ? cwd[2 + i] - 32 : cwd[2 + i]);
    c[i] = 0;
    if (i > 1 && c[i - 1] == '\\')
        c[i - 1] = 0;
    m->mem[m->dos.lay.sda + 0x16] = (u8)d;      /* (the SDA's current drive, as dos_m_init set it) */
}

static struct ndm *start(int vdos, struct fsv_vol *v, int drive, const char *path, const u8 *image, u32 len,
                         const char *name, const char *tail, void (*kick)(void *ctx), void *kick_ctx, int flags,
                         const char *cwd, const char *env, int *dos_err, const char *pre, const char *profile)
{
    static char block[1280];                    /* (its environment's own strings: BLASTER, then the caller's: a
                                                   shell's whole environment since N6g.5) */
    static struct kmutex block_mx;
    u32 bn = 0;
    struct dos_regs86 r;
    struct ndm *m;
    u32 i;
    int e;

    *dos_err = 0x08;
    dos_files_guard = kguard;                   /* (5Ch's regions: one table for every machine, N6a) */
    dos_changed = watch_dos_change;             /* (N6g.6b: its DOS's changes to the watches, FS_WATCH) */
    if (!(m = kmalloc(sizeof *m)))
        return 0;
    memset(m, 0, sizeof *m);
    m->kick = kick;
    m->kick_ctx = kick_ctx;
    m->vdos = vdos;
    m->screen = (flags & NDM_SEAMLESS) ? 2 : (flags & NDM_SCREEN) ? 1 : 0;
    m->split = (flags & NDM_SPLIT) != 0;
    m->line = m->screen == 2;
    vtext_reset(&m->vt);
    vvga_reset(&m->vga);
    for (i = 0; name[i] && i < sizeof m->name - 1; i++)
        m->name[i] = name[i];
    for (i = 0; profile && profile[i] && i < sizeof m->profile - 1; i++)
        m->profile[i] = profile[i];             /* (2026-12-10: a line's first program's, not COMMAND.COM's) */
    if (!(m->space = mm_space_new_low(m->frame, LOW_PAGES))) {
        kfree(m);
        return 0;
    }
    if (text_take(m) != 0 || bios_take(m) != 0 || slot_take(m) != 0) {
        mm_space_free_low(m->space);           /* (the text screen's frames mapped so far with the rest) */
        kfree(m);
        return 0;
    }
    rom_map(m);                                 /* (N6g.5: the video BIOS, read-only) */
    com_init(m);                                /* (its ports: after the name, for its profile's serial; after every
                                                   way out above, so that a PC's port it opens is given back) */
    /* The vector table, every vector at its ARPL (ARPL AX, AX: #UD in V86 mode); then DOS. The vectors nothing of
       ours answers (60h-66h, 68h-6Fh, 78h-FFh: none of BIOS's or DOS's, EMS's 67h and the second PIC's 70h-77h
       apart) all at one IRET instead (vector FFh's place), as a PC's BIOS leaves its unused vectors alike:
       DOS/16M, DOS/4GW's loader, looks down the table from BDh for two vectors alike, the value it then takes
       free vectors by, and with each at an ARPL of its own it searched segment 0 for ever (DOS Ports' original
       Duke Nukem 3D v1.5, and every DOS/4GW program, in a machine: 2026-12-10). */
    for (i = 0; i < 256; i++) {
        u32 at = vec_unused(i) ? UNUSED_OFF : 2 * i;

        m->mem[i * 4] = (u8)at, m->mem[i * 4 + 1] = (u8)(at >> 8);
        m->mem[i * 4 + 2] = (u8)STUB_SEG, m->mem[i * 4 + 3] = (u8)(STUB_SEG >> 8);
        m->mem[STUB_SEG * 16 + 2 * i] = 0x63, m->mem[STUB_SEG * 16 + 2 * i + 1] = 0xC0;
    }
    m->mem[STUB_SEG * 16 + UNUSED_OFF] = 0xCF;  /* IRET */
    bda(m);
    kmutex_lock(&block_mx);
    if (mixer_found()) {                        /* (its card's, as DOS's AUTOEXEC has it) */
        memcpy(block, "BLASTER=A220 I5 D1 H5 T6", 25);
        bn = 25;
    }
    if (vdos && cmdcom_path() && bn + 8 + strlen(cmdcom_path()) + 2 < sizeof block) {   /* (N6g.3: GLOS's COMMAND.COM,
                                                   as the system VM's programs have it; the shell's own after it) */
        bn += (u32)ksnprintf((char *)block + bn, sizeof block - bn, "COMSPEC=%s", cmdcom_path()) + 1;
    }
    for (; env && *env; env += strlen(env) + 1) {   /* (the shell's variables: N6c) */
        u32 k = (u32)strlen(env) + 1;

        if (bn + k + 1 > sizeof block)
            break;
        memcpy(block + bn, env, k);
        bn += k;
    }
    {                                           /* (2.21, as session.c's) GLOS_CPURATE=N: the CPU's rating, where
                                                   the shell's variables have none; a profile's own word below */
        struct cpu_rating c;
        u32 at, have = 0;

        cpurate_get(&c);
        for (at = 0; at < bn; at += (u32)strlen((char *)block + at) + 1)
            have |= !strncmp((char *)block + at, "GLOS_CPURATE=", 13);
        if (c.rating && !have && bn + 24 < sizeof block)
            bn += (u32)ksnprintf((char *)block + bn, sizeof block - bn, "GLOS_CPURATE=%u", c.rating) + 1;
    }
    {                                           /* (N6g.5) its profile's variables last, each in place of one of
                                                   the same name, as session.c gives the system VM's programs theirs
                                                   (PATH replaced, GLOSPROF=yes: the config suite's env cases) */
        static struct bi_profile prof;          /* (block_mx held) */
        const char *e;

        if (prof_name(m)[0] && kcfg_profile(prof_name(m), &prof) == 0)
            for (e = prof.env; *e; e += strlen(e) + 1) {
                const char *eq = strchr(e, '=');
                u32 nl = eq ? (u32)(eq - e) + 1 : 0, k = (u32)strlen(e) + 1, at = 0;

                if (!nl)
                    continue;
                while (at < bn) {               /* (the one of that name taken out) */
                    u32 len = (u32)strlen((char *)block + at) + 1;

                    if (len > nl && !memcmp(block + at, e, nl)) {
                        memmove(block + at, block + at + len, bn - at - len);
                        bn -= len;
                    } else
                        at += len;
                }
                if (bn + k + 1 > sizeof block)
                    break;
                memcpy(block + bn, e, k);
                bn += k;
            }
    }
    block[bn] = 0;
    dos_m_init_env(&m->dos, m->mem, LOW_END, &dos_layout_machine, v, drive, 437, bn ? block : 0);
    kmutex_unlock(&block_mx);
    if (vdos) {
        vdos_machine_all(&m->dos);              /* (the system VM's drives, its boot drive's number) */
        m->dos.boot_drive = (unsigned)drive + 1;
        if (cwd && cwd[0] && cwd[1] == ':' && cwd[2] == '\\')  /* (the shell's folder: N6c) */
            in_folder(m, cwd);
        else
            in_its_folder(m, path, drive);
    }
    m->dos.out = dos_out, m->dos.now = dos_now, m->dos.now_h = dos_now_h, m->dos.ctx = m;
    m->dos.print = lpt_print;                   /* (2026-12-11: PRN, LPT1-3 to the ports' printers; the machine
                                                   their owner) */
    m->dos.print_end = lpt_print_end;
    m->dos.wait = key_wait, m->dos.idle = key_idle, m->dos.env_seg_of = vd_env_seg_of;
    m->mem[C23_SEG * 16 + C23_OFF] = 0x63, m->mem[C23_SEG * 16 + C23_OFF + 1] = 0xC0;
    m->mem[C23_SEG * 16 + MEV_OFF] = 0x63, m->mem[C23_SEG * 16 + MEV_OFF + 1] = 0xC0;
    bios_fill(m);
    vds_start(m);                               /* (after bda(): its BDA bit) */
    cd_start(m);                                /* (its MSCDEX's header in its BIOS page: N6g.2) */
    if (pre && (m->pre = kmalloc((u32)strlen(pre) + 1)) != 0)
        strcpy(m->pre, pre);                    /* (N6g.4: its AUTOEXECs' CALLs, its first COMMAND.COM's) */
    cmd_start(m);                               /* (GLOS's COMMAND.COM in it: N6g.3) */
    ms_reset(m);                                /* (its mouse driver there from the start, as MOUSE.COM's) */
    sb_start(m);
    m->attr_mode = 0x08;                        /* (a VGA's text: bit 7 of an attribute is blink) */
    v_mode(m, 3);                               /* (its screen as DOS's prompt leaves it: 80 x 25, blank) */
    vpic_reset(&m->pic, 0x08, 0x70, 0xDFF8);   /* (the BIOS's vectors; IRQ 0, 1 and 2 open, as at a DOS prompt, and
                                                   13, the FPU's, as an AT's BIOS leaves it: N6d) */
    vpit_reset(&m->pit, timer_ticks());
    m->kb.cmd = 0x45;
    m->rtc_index = 0x0D;                           /* (the BIOS's: the keyboard's interrupt on, translation, system flag) */
    e = image ? dos_m_start_image(&m->dos, name, image, len, tail ? tail : "", &r)
              : dos_m_start(&m->dos, path, tail ? tail : "", &r);
    if (e) {
        kprintf("GLOS-NDOS refused prog=%s dos-error=%02x\n", m->name, e);
        *dos_err = e;
        slot_free(m);
        mm_space_free_low(m->space);
        kfree(m);
        return 0;
    }
    {                                           /* (its memory's cap, before its XMS and EMS: extended()) */
        int kind;

        m->cap_kb = cap_of(m, image ? name : path, image, len, &kind, m->profile);
        m->nonapp = (u8)(kind != 1);            /* (not read, -1: a DOS program's for the purpose) */
        if (m->nonapp)
            cnq_full("machine");                /* (full speed before its first instruction: its TSC's rate) */
        kprintf("GLOS-NDOS memory prog=%s cap_kb=%u kind=%d\n", m->name, m->cap_kb, kind);
    }
    memset(&m->start, 0, sizeof m->start);
    m->start.eax = r.ax, m->start.ebx = r.bx, m->start.ecx = r.cx, m->start.edx = r.dx;
    m->start.esi = r.si, m->start.edi = r.di, m->start.ebp = r.bp;
    m->start.eip = r.ip, m->start.cs = r.cs, m->start.esp = r.sp, m->start.ss = r.ss;
    m->start.v86_ds = r.ds, m->start.v86_es = r.es;
    m->start.eflags = EFL_VM | EFL_IF | 2 | (vm.vme ? EFL_VIF : 0);    /* (its IF on, as DOS starts a program: with
                                                   VME the CPU's VIF is its IF, N6d; it began off before) */
    if (!(m->t = thread_new("ndos", PRIO_NORMAL, ndm_main, m, TU_NDOS))) {
        dos_m_close(&m->dos);
        slot_free(m);
        mm_space_free_low(m->space);
        kfree(m);
        return 0;
    }
    m->t->ctx = m;
    m->t->space = m->space;
    m->t->vif = 1;
    extended(m);
    fpu_fork(m->t);
    listed(m, 1);
    if (m->split)
        fg_m = m;                               /* (N6g.5: listed first: its end takes it off again) */
    {                                           /* (N6g.5) its profile's own pad mapping, the virtual game port's while
                                                   it runs, as session.c gives the system VM's program its own */
        char jm[48];
        if (prof_name(m)[0] && kcfg_profile_key(prof_name(m), "joymap", jm, sizeof jm) > 0) {
            joy_program_map(jm);
            joymap_m = m;
        }
    }
    m->root_psp = (u16)dos_cur_psp(&m->dos);
    kprintf("GLOS-NDOS start prog=%s psp=%04x cs:ip=%04x:%04x id=%u drives=%s dir=%c:%s%s%s\n", m->name,
            m->root_psp, r.cs, r.ip, m->id, vdos ? "system" : "own", 'A' + (int)m->dos.cds.current,
            m->dos.cds.cwd[m->dos.cds.current], m->profile[0] ? " profile=" : "", m->profile);  /* (its folder at its
                                                   start: N6g.5's diagnostics; a line's profile, 2026-12-10) */
    {
        u32 fl = irq_save();

        thread_go(m->t);
        irq_restore(fl);
    }
    *dos_err = 0;
    return m;
}

struct ndm *ndm_start(struct fsv_vol *v, const char *path, const u8 *image, u32 len, const char *name,
                      const char *tail, void (*kick)(void *ctx), void *kick_ctx, int *dos_err)
{
    return start(0, v, 2, path, image, len, name, tail, kick, kick_ctx, 0, 0, 0, dos_err, 0, 0);
}

struct ndm *ndm_start_dos(const char *path, const char *name, const char *profile, const char *tail,
                          void (*kick)(void *ctx), void *kick_ctx, int flags, const char *cwd, const char *env,
                          int *dos_err)
{
    const char *pf = profile && profile[0] ? profile : name;
    int drive;
    struct fsv_vol *v;
    char da[80], pa[80], pre[176], ctail[128], dir[80];
    const char *b;
    u32 n = 0;

    /* (N6g.4) Its AUTOEXECs: [dos] autoexec, every machine's, then [program NAME] autoexec, its own. With either,
       the machine's program is GLOS's COMMAND.COM /C PATH TAIL (its name, so its profile, still the program's;
       its folder the program's), whose session CALLs them first: their resident programs this machine's, their
       variables the program's. A tail past DOS's 127 bytes, or no COMMAND.COM of GLOS's: the program alone. */
    da[0] = pa[0] = 0;
    if (kcfg_get("dos", "autoexec", da, sizeof da) < 0)
        da[0] = 0;
    if (pf && pf[0] && kcfg_profile_key(pf, "autoexec", pa, sizeof pa) != 1)
        pa[0] = 0;
    b = strrchr(path, '\\');
    b = b ? b + 1 : path;
    {
        u32 k;

        for (k = 0; b[k] && k < sizeof dir - 1; k++)  /* (its name in capitals, dir as room for it) */
            dir[k] = b[k] >= 'a' && b[k] <= 'z' ? (char)(b[k] - 32) : b[k];
        dir[k] = 0;
    }
    if ((da[0] || pa[0] || !strcmp(dir, "DOSLFN.COM") || !strcmp(dir, "DOSLFN.EXE")) && cmdcom_path()
        && strlen(path) + strlen(tail ? tail : "") + 4 < sizeof ctail) {
        /* (N6g.5: DOSLFN through GLOS's COMMAND.COM too, whose EXEC runs dos21.c's note in its place, "long names are
           built into GLOS", as the system VM's does: alone it loaded above this DOS's own long names in a machine) */
        if (da[0])
            n += (u32)ksnprintf(pre + n, sizeof pre - n, "CALL %s\n", da);
        if (pa[0] && n < sizeof pre)
            n += (u32)ksnprintf(pre + n, sizeof pre - n, "CALL %s\n", pa);
        ksnprintf(ctail, sizeof ctail, " /C %s%s", path, tail ? tail : "");
        if (!cwd || !cwd[0]) {                  /* (its folder: the program's, as a machine started without one has) */
            b = strrchr(path, '\\');
            if (b && (u32)(b - path) < sizeof dir) {
                memcpy(dir, path, (u32)(b - path));
                dir[b - path] = 0;
                if (dir[1] == ':' && !dir[2])
                    dir[2] = '\\', dir[3] = 0;
                cwd = dir;
            }
        }
        if (da[0] || pa[0])
            kprintf("GLOS-NDOS autoexec prog=%s dos=%s own=%s\n", name ? name : path, da[0] ? da : "-",
                    pa[0] ? pa : "-");
        path = cmdcom_path(), tail = ctail;
    } else
        pre[0] = 0;
    if (!(v = vdos_machine_volume(path, &drive))) {
        *dos_err = 0x0F;                        /* (no such drive: DOS's 0Fh, invalid drive) */
        return 0;
    }
    return start(1, v, drive, path, 0, 0, name, tail, kick, kick_ctx, flags, cwd, env, dos_err, pre[0] ? pre : 0,
                 profile);
}

u32 ndm_read_err(struct ndm *m, char *buf, u32 room)
{
    u32 n = 0, f = irq_save();

    while (n < room && m->etail != m->ehead)
        buf[n++] = m->eout[m->etail++ % ERR_RING];
    irq_restore(f);
    return n;
}

u32 ndm_read(struct ndm *m, char *buf, u32 room)
{
    u32 n = 0, f;

    if (m->screen && !m->line) {                /* (its screen: what changed, as xterm has it, 30 times a second at
                                                   most; at its end, whatever is left) */
        u32 now = timer_ticks();

        f = irq_save();                         /* (a seamless one's stream from before it took the screen first) */
        while (n < room && m->tail != m->head)
            buf[n++] = m->out[m->tail++ % OUT_RING];
        irq_restore(f);
        if (n)
            return n;
        if (m->screen == 2 && !m->alt && room >= 32) {
            memcpy(buf, "\x1b[?1049h\x1b]7801;text\x07", 20);     /* (the terminal's alternate screen; a machine's,
                                                   OSC 7801: its Alt+Enter the machine's, N6f.3) */
            m->alt = 1;
            vtext_reset(&m->vt);
            return 20;
        }
        {                                       /* (N6e: its graphics announced, OSC 7801; the pixels its viewer's,
                                                   ndm_frame, not the stream's) */
            u32 key = m->mem && gfx(m) ? m->vga.st.kind << 8 | m->vga.st.mode : 0;

            if (key != m->gfx_sent && room >= 160) {
                if (key)
                    n = (u32)ksnprintf(buf, room, "\x1b]7801;gfx;id=%u;mode=%x;w=%u;h=%u\x07%s", m->id,
                                       m->vga.st.mode, m->vga.st.w, m->vga.st.h,
                                       m->gfx_sent ? "" : "\r\n(graphics: shown in GLOS's Terminal)\r\n");
                else {
                    n = (u32)ksnprintf(buf, room, "\x1b]7801;text\x07");
                    vtext_reset(&m->vt);
                }
                m->gfx_sent = key;
                return n;
            }
            if (key && m->mouse_sent == (m->mouse_used ? 2u : 0u))
                return 0;
        }
        {                                       /* (N6e: the mouse's reports asked for while its program uses INT 33h:
                                                   cells in text, the Terminal's pixels in graphics; none at its end) */
            u32 want = m->mem && m->mouse_used ? (gfx(m) ? 2u : 1u) : 0u;

            if (want != m->mouse_sent && room >= 48) {
                static const char *const ask[3] = { "\x1b[?1003l\x1b[?1006l\x1b[?1016l",
                                                    "\x1b[?1016l\x1b[?1003h\x1b[?1006h",
                                                    "\x1b[?1006l\x1b[?1003h\x1b[?1016h" };

                n = (u32)strlen(ask[want]);
                memcpy(buf, ask[want], n);
                m->mouse_sent = (u8)want;
                return n;
            }
            if (m->mem && gfx(m))
                return 0;
        }
        if (!m->done && now - m->vt_at < 32)
            return 0;
        m->vt_at = now;
        if (!m->mem) {                          /* (it has ended: its screen as it was; then the shell's back) */
            n = m->last_cols ? vtext_render(&m->vt, m->last, m->last_cols, m->last_rows, m->last_h, m->last_cx,
                                            m->last_cy, m->last_cursor, (m->attr_mode & 0x08) != 0, 437, buf, room) : 0;
            if (!n && m->alt && !m->alt_done && room >= 16) {
                memcpy(buf, "\x1b[?1049l", 8);
                m->alt_done = 1;
                m->hist_row = 0, m->hist_end = -2;
                n = 8;
            }
            if (!n && m->alt && m->alt_done && m->last_cols)
                n = hist_lines(m, buf, room);
            return n;
        }
        return vtext_render(&m->vt, m->mem + TEXT_BASE, v_cols(m), v_rows(m), m->mem[0x485] ? m->mem[0x485] : 16,
                            m->mem[0x450], m->mem[0x451], !(m->mem[0x461] & 0x20), (m->attr_mode & 0x08) != 0,
                            m->dos.cp, buf, room);
    }
    f = irq_save();
    while (n < room && m->tail != m->head)
        buf[n++] = m->out[m->tail++ % OUT_RING];
    irq_restore(f);
    return n;
}

/* (N6g.5) A seamless machine that took the screen has ended in a text mode: the screen it left, its rows to the last
   that isn't blank, given to the shell's own screen after the alternate one closes, as DOS leaves a program's last
   screen where it was (a game's exit text, an error after its mode is put back, CONIN's "MODE done": the Terminal's
   term-run). Plain lines, the code page's characters in UTF-8, as many whole rows as room has. */
static u32 hist_lines(struct ndm *m, char *buf, u32 room)
{
    char row[VTEXT_COLS + 1], u[VTEXT_COLS * 3 + 3];
    u32 n = 0, c, w;

    if (m->hist_end == -2) {
        for (m->hist_end = (int)m->last_rows - 1; m->hist_end >= 0; m->hist_end--) {
            for (c = 0; c < m->last_cols && m->last[(m->hist_end * m->last_cols + c) * 2] <= ' '; c++)
                ;
            if (c < m->last_cols)
                break;
        }
    }
    while (m->hist_row <= m->hist_end) {
        for (c = 0; c < m->last_cols && c < VTEXT_COLS; c++) {
            u8 ch = m->last[(m->hist_row * m->last_cols + c) * 2];
            row[c] = (char)(ch < ' ' || ch == 0x7F ? ' ' : ch);     /* (no control characters to the terminal) */
        }
        while (c && row[c - 1] == ' ')
            c--;
        row[c] = 0;
        w = (u32)cp_to_utf8(m->dos.cp ? m->dos.cp : 437, row, u, (int)sizeof u - 2);
        if (n + w + 2 > room)
            break;
        memcpy(buf + n, u, w);
        buf[n + w] = '\r', buf[n + w + 1] = '\n';
        n += w + 2;
        m->hist_row++;
    }
    return n;
}

int ndm_done(const struct ndm *m, int *code)
{
    if (!m->done)
        return 0;
    *code = m->code;
    return 1;
}

void ndm_free(struct ndm *m)
{
    u32 f = irq_save();

    if (m->done) {
        irq_restore(f);
        kfree(m);
        return;
    }
    m->gone = 1;                                /* (its end frees it) */
    m->kick = 0;
    irq_restore(f);
}

/* HELLO: "Hello from GLOS's own DOS", then '!' by 02h, then 30h's version shown as "7.10", then 4Ch with 42. */
const u8 ndm_hello[] = {
    0xB4, 0x09, 0xBA, 0x25, 0x01,               /* mov ah,9; mov dx,msg */
    0xCD, 0x21,                                 /* int 21h */
    0xB4, 0x02, 0xB2, 0x21, 0xCD, 0x21,         /* mov ah,2; mov dl,'!'; int 21h */
    0xB4, 0x30, 0xCD, 0x21,                     /* mov ah,30h; int 21h: AL major, AH minor */
    0x04, 0x30, 0x88, 0xC2, 0xB4, 0x02, 0xCD, 0x21,     /* add al,'0'; mov dl,al; mov ah,2; int 21h */
    0xB4, 0x09, 0xBA, 0x41, 0x01, 0xCD, 0x21,   /* mov ah,9; mov dx,ver; int 21h */
    0xB8, 0x2A, 0x4C, 0xCD, 0x21,               /* mov ax,4C2Ah; int 21h */
    /* 0125h: msg */
    'H', 'e', 'l', 'l', 'o', ' ', 'f', 'r', 'o', 'm', ' ', 'G', 'L', 'O', 'S', '\'', 's', ' ', 'o', 'w', 'n', ' ',
    'D', 'O', 'S', '\r', '\n', '$',
    /* 0141h: ver */
    '.', '1', '0', '\r', '\n', '$',
};
const u32 ndm_hello_len = sizeof ndm_hello;
