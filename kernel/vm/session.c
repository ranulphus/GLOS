/* Exclusive sessions (supervisor.md §11; M4e).
 *
 * A session is a top-level program: what the loader's stub EXECs (an agent
 * job). Its own EXECs belong to it. It begins at that INT 21h 4B00h (of a
 * file that is there) and ends when its parent asks for its exit code (INT
 * 21h 4Dh, which the stub calls), or at the parent's next EXEC or the stub's
 * next NEXT when the EXEC failed.
 *
 * At the end GLOS puts back what a program leaves behind: the video mode it
 * began in, the virtual PIC's masks, PIT channel 0 (mode 2, FFFFh), the
 * virtual RTC's A and B, the 8042's command byte and the keyboard LEDs; it
 * stops Sound Blaster DMA; it puts back interrupt vectors the session
 * changed that now point into free memory, or still point where a program
 * left them in its own memory when it ended (a TSR's hooks stay, with its
 * memory); and it puts the BIOS clock right if a program that sped up the
 * PIT has run it fast: to where the kernel's own clock says it should be
 * by now (to the RTC's time only when that can't be told). A clock that is
 * right is left alone, to the tick: GLOS apps running beside read it (M6),
 * and a step back is a day to DJGPP's uclock().
 *
 * GLOS apps wait while a session has the machine (PRD §6.9). A program that
 * says it is an app itself is no such session while it starts: its file is
 * marked ("GLOSAPP1" at 1Ch, in its MZ header's padding: tools/glosmark.py,
 * and so every program built with libglos), or it was started with glos run
 * --app. The others run on beside it for up to two seconds, unless it shows
 * first that it is a session after all (it sets a video mode, or was
 * started as one: --exclusive, direct mode).
 *
 * A session takes the profile (GLOS.CFG's [program NAME.EXT], §11.2) of the
 * program that begins it: its env lines go into that EXEC's environment (a
 * copy GLOS makes in DOS memory the parent owns, freed at the end), and its
 * memory caps the DPMI context the session makes; direct = 1 (or the loader's
 * /DIRECT) runs the session in direct mode, at IOPL 3 (§9.7, v86.c). */
#include <string.h>

#include "glos/bootinfo.h"
#include "kcfg.h"
#include "agent.h"
#include "app.h"
#include "cmdcom.h"
#include "display.h"
#include "desk.h"
#include "cpurate.h"
#include "dpmi.h"
#include "gdbprog.h"
#include "io.h"
#include "joy.h"
#include "kprintf.h"
#include "../ndos/started.h"
#include "lcon.h"
#include "midi.h"
#include "mixer.h"
#include "mm.h"
#include "vsbdev.h"
#include "session.h"
#include "ndm.h"
#include "shot.h"
#include "timer.h"
#include "vdos.h"
#include "vm.h"

static struct session {
    u8 active;
    u16 parent;                                 /* the PSP that EXECed it */
    char prog[13];                              /* its file name */
    u8 mode, leds, rtc_a, rtc_b, kbc_cmd;
    u8 imr[2];
    u32 ivt[256];
    u32 dangle[256];                            /* what the program left pointing into its own memory, or 0 */
    const struct bi_profile *prof;              /* its profile, or 0 */
    struct bi_profile prof_copy;                /* ... read from GLOS.CFG as the kernel has it (M9) */
    u8 direct;                                  /* glos run --direct */
    u8 prof_direct;                             /* its profile gives it direct mode (the user's 1, or GLOS's own
                                                   learned or library where no soft FM plays: session_direct_value) */
    u8 learn;                                   /* (2026-12-09) the vif-stuck watchdog's: direct mode learned at the end */
    char learn_prog[13];                        /* ... for this program (the one whose code was stuck) */
    char line_prog[13];                         /* the line's first program, whose profile the session has (a batch
                                                   file's, run by COMMAND.COM: 2026-12-09) */
    u8 exclusive;                               /* glos run --exclusive: not to become an app */
    u8 app;                                     /* glos run --app: an app without asking */
    u8 hint;                                    /* its file is marked as a GLOS app's, or glos run --app */
    u8 glw;                                     /* (12-22) DOS-GL's mark alone, begun with the desktop up: the screen
                                                   stays the desktop's until it sets a mode (display_quiet) */
    u8 grab;                                    /* it set a video mode: a session for sure */
    u8 ending;                                  /* its end's work is under way */
    u8 console;                                 /* a console job's (M9): in its app's window, the desktop up ... */
    u8 full;                                    /* ... until it wanted the screen */
    u8 graphic;                                 /* ... and the BIOS's mode byte says a graphics mode meanwhile
                                                   (console_graphic) */
    u32 bios0;                                  /* the BIOS's tick count when it began */
    u32 irq0;                                   /* the PC's timer's interrupts until then */
    u16 env_seg, env_old;                       /* the environment GLOS made, and the EXEC block's own */
    u32 env_pb;                                 /* the EXEC block (linear) */
    u32 t0;
    u32 n;
    u32 cap_kb;                                 /* its memory's cap (session_cap_kb): KB, 0 none */
} ses;

static int is_session_parent(u16 psp)
{
    return psp && psp == vm.loader_psp;         /* the stub: agent jobs */
}

/* A real-mode INT on the stub's spare stack (the kill stub's, 256 bytes),
   from a trap in V86 mode: 0, or -1 if it couldn't be made. */
static int bios(struct rmregs *r, u8 vec)
{
    r->ss = (u16)vm.loader_cs;
    r->sp = (u16)vm.bi->kill_sp;
    r->flags = 2;
    return rm_call(0, r, RM_INT, vec, 0, 0);
}

static u32 bcd(u8 v) { return (v >> 4) * 10u + (v & 15); }

/* The owner of the DOS block a real-mode vector points into: its PSP, 0 for
   a free block, or FFFFh for none (below the arena or past its end: DOS,
   drivers, ROM). */
static u16 owner(u32 vec)
{
    u32 lin = ((vec >> 16) << 4) + (vec & 0xFFFF), mcb, n;
    if (!vm.bi->lol)
        return 0xFFFF;
    mcb = (u32)vm_rd16(vm.bi->lol - 2) << 4;
    if (lin < mcb)
        return 0xFFFF;
    for (n = 0; n < 4096; n++) {
        u8 type = vm_rd8(mcb);
        u16 own = vm_rd16(mcb + 1);
        u32 size = (u32)vm_rd16(mcb + 3) << 4;
        if (type != 'M' && type != 'Z')
            return 0xFFFF;                      /* (a broken chain: leave the vector be) */
        if (lin >= mcb + 16 && lin < mcb + 16 + size)
            return own;
        if (type == 'Z')
            return 0xFFFF;
        mcb += 16 + size;
    }
    return 0xFFFF;
}

/* The BIOS video mode back to mode (INT 10h, and so the palette) if the
   program left another: 1 if it did. */
static int remode_to(u8 mode)
{
    struct rmregs r;
    int dirty = display_card_dirty();           /* (a guard put the card back just before: a Permedia 2's SVGA, a
                                                   SiS's registers; the program may have driven the chip itself with
                                                   the BIOS's mode byte untouched, so the mode set is made anyway) */
    if (!dirty && (session_bios_mode() & 0x7F) == (mode & 0x7F))
        return 0;
    if (display_card_settle() != 0)             /* (a program's stuck engine would hold the BIOS's writes: radeon.c) */
        return 0;
    (void)display_card_dirty();
    memset(&r, 0, sizeof r);
    r.eax = mode & 0x7F;
    if (display_card_watched())                 /* (a card a freeze has been seen on: the BIOS's mode set said, before
                                                   and after, so that a freeze there says so) */
        kprintf("GLOS-SESSION mode-back %02x by the BIOS\n", (u32)(mode & 0x7F));
    bios(&r, 0x10);
    display_card_unblank();                     /* (a Permedia 2 its guard blanked: shown again, the BIOS's mode set) */
    if (display_card_watched())
        kprintf("GLOS-SESSION mode-back done\n");
    return 1;
}

/* Sound Blaster DMA stopped: channels 1 and 3, 5 to 7 masked, and the DSP
   reset at BLASTER's A, or at the SB Pro of a Crystal chip GLOS set up. */
static void sb_stop(void)
{
    u16 port = vm.bi->sb_port ? (u16)vm.bi->sb_port : mixer_card_sb();
    outb(0x0A, 0x05);
    outb(0x0A, 0x07);
    outb(0xD4, 0x05);
    outb(0xD4, 0x06);
    outb(0xD4, 0x07);
    if (port) {
        u32 i;
        outb((u16)(port + 6), 1);
        for (i = 0; i < 100; i++)
            inb(0x80);
        outb((u16)(port + 6), 0);
    }
}

/* The BIOS clock put right, if the session's program has run it wrong (it
   sped the PIT up): the tick count set, or 0 when the clock was right and
   is left as it is. Where it should be: the count the session began with
   and the BIOS ticks (65535 PIT counts each, §8.2) in the kernel's ticks
   since. If the RTC's time (INT 1Ah 02h, good to a second) agrees with
   that, that is what is set, to the tick; if it doesn't (the time was set
   on purpose, midnight passed, or there is no session to go by), the
   RTC's. */
#define DAY_TICKS 0x1800B0u

static u32 clock_right(void)
{
    struct rmregs r;
    u32 now = vm_rd32(0x46C), s, ticks, want = 0, d;
    if (ses.t0) {                               /* 1193182 / (1024 * 65535) BIOS ticks to a kernel tick, << 32 */
        want = ses.bios0 + (u32)(((unsigned long long)(timer_ticks() - ses.t0) * 76363801ull) >> 32);
        d = now > want ? now - want : want - now;
        if (want < DAY_TICKS && d <= 2)
            return 0;
    }
    memset(&r, 0, sizeof r);
    r.eax = 0x0200;
    if (bios(&r, 0x1A) != 0 || (r.flags & FL_CF))
        return 0;
    s = bcd((u8)(r.ecx >> 8)) * 3600 + bcd((u8)r.ecx) * 60 + bcd((u8)(r.edx >> 8));
    ticks = (u32)(((unsigned long long)(s * 2 + 1) * 1193180ull) >> 17);   /* (the middle of that second) */
    d = ticks > want ? ticks - want : want - ticks;
    if (ses.t0 && want < DAY_TICKS && d <= 28)  /* (a second and a half) */
        ticks = want;
    memset(&r, 0, sizeof r);
    r.eax = 0x0100;
    r.ecx = ticks >> 16;
    r.edx = ticks & 0xFFFF;
    bios(&r, 0x1A);
    return ticks;
}

/* A GLOS call of a full-screen program that waited (NET's: api2sess.c), the program's interrupts held meanwhile:
   the BIOS clock given the timer's ticks it missed. IRQ 0 stays masked from the first tick in the wait until the
   VM's EOI after it, so of the n periods the wait took one tick comes, late, and n - 1 were lost: added to 40:6Ch
   (the day's end passed as INT 08h passes it: 40:70h set). DJGPP's uclock and select's timeouts, DOS's time of day
   and a game's own clock by them go on as if the call hadn't stopped them (Echoes' EV11 b, 2026-12-15: dgk's network
   timed by uclock, about a second lost to each long wait). Only past two periods (~110 ms): a shorter wait loses
   none. A program's own IRQ 0 handler isn't called for them (its count of the timer's interrupts stays behind). */
void session_wait_ticks(u32 t0)
{
    u32 n = (u32)(((unsigned long long)(timer_ticks() - t0) * 76363801ull + 0x80000000ull) >> 32), now;
    if (n < 2 || current != vm.thread)          /* (the system VM's clock: its own thread's calls alone) */
        return;
    now = vm_rd32(0x46C) + n - 1;
    if (now >= DAY_TICKS) {
        now -= DAY_TICKS;
        vm_wr8(0x470, 1);
    }
    vm_wr16(0x46C, (u16)now);
    vm_wr16(0x46E, (u16)(now >> 16));
}

/* A kill (or an abort) has put back what the killed program found at its
   EXEC (v86.c snap_restore): also the video mode and lock bits it found, Sound
   Blaster DMA and the BIOS clock, as a session's end does (E5). */
void session_kill(u8 mode, u8 leds)
{
    int remode;
    vmouse_session_end();                       /* (GLOS's INT 33h: the killed program's routine forgotten now, not at
                                                   the session's end a moment later: a move meanwhile would call it) */
    display_card_settle();                      /* (as at a session's end) */
    remode = remode_to(mode);
    vm_wr8(0x417, (u8)((vm_rd8(0x417) & ~0x70) | leds));
    vkbc_leds((u8)(leds >> 4 & 7));             /* (their lights by GLOS, now: vkbc.c says why) */
    sb_stop();
    kprintf("GLOS-SESSION kill-restore mode=%02x%s ticks=%u\n", mode, remode ? " remode=1" : "", clock_right());
}

/* What VECCHK compares, after the restoration: IRQ 0, 1, 5, 7 and 12's
   vectors and mask bits as the session found them ("ok"), or which not
   (a TSR's hooks stay). For the gate (tools/gate/run.py). */
static const char *irq_left(void)
{
    static const u8 vec[] = { 0x08, 0x09, 0x0D, 0x0F, 0x74 };
    static char buf[24];
    u32 i, n = 0;
    for (i = 0; i < sizeof vec; i++)
        if (vm_rd32(vec[i] * 4u) != ses.ivt[vec[i]])
            n += (u32)ksnprintf(buf + n, sizeof buf - n, "%s%02x", n ? "," : "", vec[i]);
    if (((vm.pic.p[0].imr ^ ses.imr[0]) & 0xA3) || ((vm.pic.p[1].imr ^ ses.imr[1]) & 0x10))
        n += (u32)ksnprintf(buf + n, sizeof buf - n, "%spic", n ? "," : "");
    return n ? buf : "ok";
}

/* The session's program left PIT channel 0 other than GLOS keeps it: in
   another mode (the 8254's read-back of its status), or it interrupted at
   another rate while the session ran. Setting it again starts its period
   again, which costs the BIOS clock up to a tick: not done for nothing
   (M6: apps running beside read both). */
static int pit_moved(void)
{
    u32 n = cpu_irq_count(0) - ses.irq0;
    u32 want = (u32)(((unsigned long long)(timer_ticks() - ses.t0) * 76363801ull) >> 32);
    outb(0x43, 0xE2);
    return (inb(0x40) & 0x3F) != 0x34 || n > want + 2 || n + 2 < want;
}

/* A console job's program on a PC in a text mode (no desktop: a login's): the BIOS's mode byte (0040:0049)
   says a graphics mode while it runs in its terminal. MS-DOS 7.1's console driver writes characters straight
   into the text screen's memory while that byte says a text mode, and calls the BIOS's teletype only at a row's
   end and for the control characters: at a login on bench-g400 the first 79 characters any program wrote after
   GLOS's start went to the PC's bottom row, and the terminal had the rest (2026-11-13). In a graphics mode a
   console driver has only the BIOS to write with, which is GLOS's to answer (display_quiet); with the desktop
   up the byte says the desktop's mode, and that is how it always worked there. The program asking the BIOS
   for the mode is told 3, as under the desktop. session_bios_mode() is the byte as it really is. */
static void console_graphic(int on)
{
    if (on && !ses.graphic && !display_desktop_bpp() && (ses.mode <= 3 || ses.mode == 7)) {
        ses.graphic = 1;
        vm_wr8(0x449, 0x12);
    } else if (!on && ses.graphic) {
        ses.graphic = 0;
        if (vm_rd8(0x449) == 0x12)              /* (not a mode the program has set since) */
            vm_wr8(0x449, ses.mode);
    }
}

u8 session_bios_mode(void) { return ses.graphic ? ses.mode : vm_rd8(0x449); }

/* (soft FM, 2026-12-11, the owner's "Music wins") A program's line said once a boot (a few names kept; one more goes
   round them): whether GLOS's own direct mode was given up for it, or its learning. */
static int said_once(const char *prog, u32 what)
{
    static char said[8][14];
    static u32 next;
    u32 f = irq_save(), k;
    int first = 1;
    for (k = 0; k < 8 && first; k++)
        if (said[k][0] == (char)('0' + what) && !strcmp(said[k] + 1, prog))
            first = 0;
    if (first && strlen(prog) < sizeof said[0] - 1) {
        said[next][0] = (char)('0' + what);
        memcpy(said[next] + 1, prog, strlen(prog) + 1);
        next = (next + 1) % 8;
    }
    irq_restore(f);
    return first;
}

/* (soft FM, 2026-12-11, the owner's "Music wins") Whether a profile's direct value v gives prog direct mode: the
   user's 1 always; GLOS's own (learned: its watchdog's; library: the Games library's, for a game known to need it)
   unless soft FM plays the music: a program in direct mode has the PC's ports, and there is no FM chip there, so
   its music would be silent. Where soft FM plays (no FM chip, [sound] soft_fm allowing it) it runs trapped, at
   IOPL 0, and its AdLib music is the soft chip's (Duke Nukem 3D's: Apogee's POPF then leaves its interrupts off for
   a while, GLOS-WARN vif-stuck, and it plays on). Said once a boot for each program. Where a real FM chip is,
   direct mode is as it always was. */
int session_direct_value(const char *prog, const char *v)
{
    int how = kcfg_direct_auto(v);
    if (v[0] == '1' && !v[1])
        return 1;
    if (!how)
        return 0;
    if (!midi_soft_on())
        return 1;
    if (said_once(prog, 1))
        kprintf("GLOS-SESSION direct skipped prog=%s direct=%s: soft FM plays its music, so it runs trapped (direct "
                "mode's ports have no FM chip)\n", prog, how == 1 ? "learned" : "library");
    return 0;
}

/* (2026-12-09, the owner's choice: "Learn, then direct mode") A protected-mode program's code ran with its
   virtual interrupt flag clear past 50 ms while an interrupt waited (vdev.c's watchdog): as a rule a POPF meant to
   turn interrupts back on, which at IOPL 0 changes nothing (supervisor.md 9.3; Duke Nukem 3D v1.5's sound and timer
   library, its demo's clock 20 s behind). direct = learned written into its profile, and said: from its next start
   it runs in direct mode (IOPL 3: its CLI, STI and POPF the real flag's), in the system VM (GLOS's shell sends a
   direct profile's program there). A profile that says direct itself is left as it is. Direct mode is for a
   line's first program: one stuck inside another's session (a batch file's) is named, so the line's can be
   given it too. A machine's program (N6g.5: ndm.c's watchdog, its DPMI client's code) learns it the same way at
   its machine's end, unless its profile keeps it in a machine (machine = 1): there is no direct mode there.
   (soft FM, 2026-12-11, the owner's "Music wins") It is written as learned, not 1, so that it can be told from the
   user's own (session_direct_value: given up where soft FM plays the music; an older learning's 1 stays the
   user's); and where soft FM plays, nothing is learned (said once a boot for each program). */
void session_learn_direct(const char *prog, const char *top_prog)
{
    struct { char sec[24], why[80], v[12], note[220]; } *b = kmalloc(sizeof *b);    /* (the heap's: a VM thread's
                                                   or a machine's, and their stacks are spent at an end; the
                                                   shell threads' 16 KB overflowed, 2026-12-09) */
    int top = !strcmp(prog, top_prog), have;

    if (!b) {
        kprintf("GLOS-WARN direct-learn prog=%s why=no-memory\n", prog);
        return;
    }
    have = kcfg_profile_key(prog, "direct", b->v, sizeof b->v) > 0;
    if (!(have && !kcfg_direct_auto(b->v)) && midi_soft_on()) {     /* (the user's own 0 or 1 aside: as below) */
        if (said_once(prog, 2))
            kprintf("GLOS-SESSION direct-learn skipped: soft FM prog=%s (direct mode's ports have no FM chip: it runs "
                    "trapped, its music the soft chip's)\n", prog);
    } else if (have) {
        if ((b->v[0] == '1' || kcfg_direct_auto(b->v)) && !top)   /* (direct already, but inside another's session) */
            kprintf("GLOS-SESSION vif-stuck prog=%s direct=%s inside=%s: direct mode is a line's first program's: "
                    "that one needs it\n", prog, b->v, top_prog);
        else
            kprintf("GLOS-SESSION vif-stuck prog=%s direct=%s: its profile's own choice, left as it is\n", prog,
                    b->v);
    } else if (kcfg_profile_key(prog, "machine", b->v, sizeof b->v) > 0 && b->v[0] == '1') {
        kprintf("GLOS-SESSION vif-stuck prog=%s machine=1: its profile keeps it in a machine, which has no direct "
                "mode: left as it is\n", prog);
    } else {
        ksnprintf(b->sec, sizeof b->sec, "program %s", prog);
        if (kcfg_set(b->sec, "direct", "learned", b->why, sizeof b->why) < 0) {
            kprintf("GLOS-WARN direct-learn prog=%s why=%s\n", prog, b->why);
        } else {
            kprintf("GLOS-SESSION direct-learned prog=%s%s%s: its interrupts stayed off past 50 ms (a POPF at IOPL "
                    "0 turns none on): direct = learned in its profile from its next start\n", prog,
                    top ? "" : " inside=", top ? "" : top_prog);
            ksnprintf(b->note, sizeof b->note, "%s kept its interrupts off too long. GLOS runs it in direct mode "
                      "from its next start (its profile's Direct mode)%s.", prog,
                      top ? "" : "; it was started by another program, which needs Direct mode too");
            desk_notify_own("Direct mode", b->note);
            lcon_note(b->note);
        }
    }
    kfree(b);
}

static void learn_direct(void)
{
    ses.learn = 0;
    session_learn_direct(ses.learn_prog, ses.line_prog[0] ? ses.line_prog : ses.prog);     /* (inside a batch line:
                                                   named, its batch file left as it is, for the user to pin) */
}

/* (vdev.c's watchdog, at a tick: any context) The VM's protected-mode code is stuck so: the program the user
   started noted (kernel/ndos/started.c, which machines use too): up the PSPs' parent chain from the one running to
   the session's own program; that one when it isn't COMMAND.COM (a bound DOS/4GW program's code runs in the
   DOS4GW.EXE its stub starts: DOS Ports' original Duke learned "DOS4GW", 2026-12-10), else the one just below it,
   the program a batch file's line started (never the batch file: a runner's RUN.BAT would learn it for all it runs).
   Its name from its environment's trailing path (DUKE3D.EXE), else its memory block's. */
static u8 vm_byte(void *ctx, unsigned long lin)
{
    (void)ctx;
    if (dctx && dctx->env_seg && (lin == (u32)dctx->psp * 16u + 0x2C || lin == (u32)dctx->psp * 16u + 0x2D))
        return lin & 1 ? (u8)(dctx->env_seg >> 8) : (u8)dctx->env_seg;     /* (a DPMI client's PSP:2Ch is its
                                                   environment's selector while it runs: the segment it had, which the
                                                   host keeps) */
    return vm_rd8((u32)lin);
}

void session_vif_stuck(void)
{
    char n[13];
    u32 i;

    if (!ses.active || ses.learn || session_direct())
        return;
    if (dos_started_prog(vm_byte, 0, vm_current_psp(), ses.parent, n, sizeof n) != 0)
        return;
    for (i = 0; n[i] && n[i] != '.'; i++) ;
    if (!n[i] && !strncmp(ses.prog, n, i) && (ses.prog[i] == '.' || !ses.prog[i]))
        memcpy(ses.learn_prog, ses.prog, sizeof ses.learn_prog);     /* (the block's name: the session's, with its
                                                   extension) */
    else
        memcpy(ses.learn_prog, n, sizeof ses.learn_prog);
    ses.learn = 1;
}

static void end(const char *why)
{
    struct rmregs r;
    u32 v, fixed = 0, ticks;
    u8 mode;
    int remode;

    gdbp_program_end(0);                        /* (glos gdb: its program has gone) */
    shot_session_end();
    console_graphic(0);
    if (ses.console && !ses.full)
        display_console_trap(0);                /* (a console job's, still in its window: the desktop's as it was) */
    ses.console = ses.full = 0;
    mode = vm_rd8(0x449);
    ses.active = 0;
    ses.ending = 1;                             /* (apps wait on until this is done) */
    joy_program_map(NULL);                      /* ([joystick] map's again) */
    vm_direct(0);                               /* (before the BIOS calls: they run at IOPL 0) */
    if (ses.env_seg) {                          /* the profile's environment: DOS has copied it */
        if (vm_rd16(ses.env_pb) == ses.env_seg) {
            vm_wr8(ses.env_pb, (u8)ses.env_old);
            vm_wr8(ses.env_pb + 1, (u8)(ses.env_old >> 8));
        }
        memset(&r, 0, sizeof r);
        r.eax = 0x4900;
        r.es = ses.env_seg;
        bios(&r, 0x21);
        ses.env_seg = 0;
    }
    if (display_card_watched())                 /* (the program's own close done: what comes after is GLOS's) */
        kprintf("GLOS-SESSION ending n=%u prog=%s: the card settled next\n", ses.n, ses.prog);
    vmouse_session_end();                       /* (GLOS's INT 33h: its cursor off the program's screen, its routine
                                                   forgotten; before the card is settled for the mode set) */
    display_card_settle();                      /* (a Radeon's engine looked at even with no mode to set: a program
                                                   that set text mode itself could leave it stuck for the next one,
                                                   the P3 at 20:55, 2026-11-25) */
    ndm_agp_sysvm_session_end(ses.n);           /* (its program's AGP, left on: put back now the engine is quiet) */
    remode = remode_to(ses.mode);               /* the mode it began in, and so the palette */
    vsbdev_session_end();                       /* (the virtual Sound Blaster: silent, as after a reset) */
    midi_session_end();                         /* (and soft FM, where its program had it: SF3) */
    if (!mixer_on())
        sb_stop();                              /* (not the mixer's: a program's that started as an app's) */
    mixer_refresh();                            /* (... and the mixer's again, where the virtual Sound Blaster keeps
                                                   it with no desktop) */
    display_session(0);                         /* ... and the desktop's again, if it had the screen (and the mixer
                                                   the Sound Blaster) */
    if (pit_moved()) {
        outb(0x43, 0x34);                       /* PIT channel 0: mode 2, count FFFFh (§8.2) */
        outb(0x40, 0xFF);
        outb(0x40, 0xFF);
    }
    {                                           /* (D4, 2026-12-05) DOS's PIC mask as the session found it, but for a
                                                   line whose vector a resident program still hooks (the same rule
                                                   as the vectors' below): its line as it left it. A resident DOS
                                                   driver loaded in a session lost the line it had opened */
        u16 keep = 0, want = (u16)(ses.imr[0] | ses.imr[1] << 8);
        u16 now = (u16)(vm.pic.p[0].imr | vm.pic.p[1].imr << 8);
        u32 irq;
        for (irq = 0; irq < 16; irq++) {
            u32 v = irq < 8 ? 8u + irq : 0x70u + irq - 8, cur = vm_rd32(v * 4u);
            if (irq != 2 && cur != ses.ivt[v] && owner(cur) != 0 && cur != ses.dangle[v])
                keep |= (u16)(1u << irq);
        }
        if (keep & 0xFF00)
            keep |= 1u << 2;                    /* (the slave's cascade with it) */
        if (keep)
            kprintf("GLOS-SESSION irq-kept lines=%04x imr=%04x: a resident program's handler\n", keep, now & keep);
        want = (u16)((want & ~keep) | (now & keep));
        vm.pic.p[0].imr = (u8)want;
        vm.pic.p[1].imr = (u8)(want >> 8);
    }
    vm_sync_mask();
    vm.rtc_a = ses.rtc_a;
    vm.rtc_b = ses.rtc_b;
    timer_write_b(vm.rtc_b);
    vkbc_restore(ses.kbc_cmd);
    vm_wr8(0x417, (u8)((vm_rd8(0x417) & ~0x70) | ses.leds));
    for (v = 0; v < 256; v++) {                 /* hooks left in memory DOS has taken back (which the */
        u32 cur = vm_rd32(v * 4u);              /* shell may have loaded something into since) */
        if (cur != ses.ivt[v] && (owner(cur) == 0 || cur == ses.dangle[v])) {
            vm_wr8(v * 4u, (u8)ses.ivt[v]);
            vm_wr8(v * 4u + 1, (u8)(ses.ivt[v] >> 8));
            vm_wr8(v * 4u + 2, (u8)(ses.ivt[v] >> 16));
            vm_wr8(v * 4u + 3, (u8)(ses.ivt[v] >> 24));
            fixed++;
        }
    }
    ticks = clock_right();
    kprintf("GLOS-SESSION end n=%u prog=%s why=%s mode=%02x%s vectors=%u ticks=%u t=%u irq=%s\n", ses.n, ses.prog, why,
            mode, remode ? " remode=1" : "", fixed, ticks,
            (s32)(timer_ticks() - ses.t0) > 0 ? timer_ticks() - ses.t0 : 0u,     /* (t0 is |1: a session begun and
                                                   ended within one even tick said t=4294967295, DOS-GL's W3 lines) */
            irq_left());
    if (ses.learn)
        learn_direct();
    ses.ending = 0;
    ses.t0 = 0;
    app_session_end();                          /* (paused apps run on) */
}

/* glos run's options for the session the stub's next EXEC begins (E4). */
static struct { u8 direct, exclusive, app, console, env_base; char profile[16]; char env[1536]; } job;

/* how: 0 as the program asks, 1 --exclusive, 2 --app, 3 a console job's, 4 ... full-screen from the start. */
void session_job(int direct, int how, const char *profile, const char *env, int env_base)
{
    u32 i;
    for (i = 0; i < sizeof job.env - 2 && (env[i] || (i && env[i - 1])); i++)
        job.env[i] = env[i];                    /* (an app's job's own strings, M9: to their double NUL) */
    job.env[i] = 0;
    job.env[i + 1 < sizeof job.env ? i + 1 : i] = 0;
    job.direct = (u8)(direct != 0);
    job.env_base = (u8)(env_base != 0);
    job.exclusive = (u8)(how == 1);
    job.app = (u8)(how == 2);
    job.console = (u8)(how == 3);
    for (i = 0; profile[i] && i < sizeof job.profile - 1; i++)
        job.profile[i] = profile[i] >= 'a' && profile[i] <= 'z' ? (char)(profile[i] - 32) : profile[i];
    job.profile[i] = 0;
}

/* The profile for program file name prog (upper case): the same NAME.EXT,
   or the same NAME when either has no extension. */
static const struct bi_profile *profile_for(const char *prog, struct bi_profile *copy)
{
    const struct bi_profile *p;
    u32 n, m;
    int r = kcfg_profile(prog, copy);           /* (M9: GLOS.CFG as the kernel has it, once it has read it) */
    if (r == 0)
        return copy;
    if (r == -1)
        return 0;
    for (n = 0; prog[n] && prog[n] != '.'; n++) ;
    for (p = vm.bi->profiles; p < vm.bi->profiles + BI_PROFILES; p++) {
        for (m = 0; p->name[m] && p->name[m] != '.'; m++) ;
        if (p->name[0] && (!strcmp(p->name, prog)
                           || (m == n && !strncmp(p->name, prog, n) && (!p->name[m] || !prog[n]))))
            return p;
    }
    return 0;
}

/* Two environment strings set the same variable (case aside). */
static int same_var(const char *a, const char *b)
{
    for (; *a && *a != '=' && *b && *b != '='; a++, b++)
        if (*a != *b && !((*a | 0x20) == (*b | 0x20) && (*a | 0x20) >= 'a' && (*a | 0x20) <= 'z'))
            return 0;
    return *a == '=' && *b == '=';
}

/* The environment the EXEC at tf gives its program (its parameter block's, or the parent's) has var ("NAME="). */
static int env_has(const struct trapframe *tf, u16 psp, const char *var)
{
    u32 pb = vm_lin(tf->v86_es, tf->ebx), src, i;
    u16 seg = vm_rd16(pb);
    src = (u32)(seg ? seg : vm_rd16(psp * 16u + 0x2C)) << 4;
    for (i = 0; src && i < 32768 && vm_rd8(src + i); i += (u32)strlen((const char *)vm_ptr(src + i)) + 1)
        if (same_var((const char *)vm_ptr(src + i), var))
            return 1;
    return 0;
}

/* The profile's env lines into the environment the EXEC at tf gives the
   program: a copy of the one it names (or the parent's), without the
   variables the profile sets, then the profile's lines. */
static void profile_env(const struct trapframe *tf, u16 psp, const char *add)
{
    static char buf[8192];
    struct rmregs r;
    u32 pb = vm_lin(tf->v86_es, tf->ebx), src, n = 0, i, len;
    const char *e;
    u16 seg = vm_rd16(pb);

    src = (u32)(seg ? seg : vm_rd16(psp * 16u + 0x2C)) << 4;
    for (i = 0; src && i < 32768 && vm_rd8(src + i);) {        /* its strings, but those the profile sets */
        const char *s = (const char *)vm_ptr(src + i);
        int keep = 1;
        len = (u32)strlen(s) + 1;
        for (e = add; *e && keep; e += strlen(e) + 1)
            keep = !same_var(s, e);
        if (keep) {
            if (n + len > sizeof buf - (128 + BI_PROF_ENV + sizeof job.env) - 2) {
                kprintf("GLOS-WARN session-env prog=%s why=too-big\n", ses.prog);
                return;
            }
            memcpy(buf + n, s, len);
            n += len;
        }
        i += len;
    }
    for (e = add; *e; e += len) {               /* then the profile's, and the job's */
        len = (u32)strlen(e) + 1;
        memcpy(buf + n, e, len);
        n += len;
    }
    buf[n++] = 0;
    memset(&r, 0, sizeof r);
    r.eax = 0x4800;
    r.ebx = (n + 15) >> 4;
    if (bios(&r, 0x21) != 0 || (r.flags & FL_CF)) {
        kprintf("GLOS-WARN session-env prog=%s why=no-memory\n", ses.prog);
        return;
    }
    ses.env_seg = (u16)r.eax;
    ses.env_pb = pb;
    ses.env_old = seg;
    memcpy(vm_ptr((u32)ses.env_seg << 4), buf, n);
    vm_wr8(pb, (u8)ses.env_seg);
    vm_wr8(pb + 1, (u8)(ses.env_seg >> 8));
}

/* The program about to start (DS:DX in tf) is marked as a GLOS app:
   "GLOSAPP1" at 1Ch of its file. Read into the stub's DOS-server registers,
   which nothing else uses while an EXEC is under way. */
static int marked(const struct trapframe *tf)
{
    struct rmregs r;
    u32 buf = ((u32)vm.loader_cs << 4) + __builtin_offsetof(struct stub_data, dregs), h;
    int ok;
    memset(&r, 0, sizeof r);
    r.eax = 0x3D00;
    r.ds = (u16)tf->v86_ds;
    r.edx = tf->edx & 0xFFFF;
    if (bios(&r, 0x21) != 0 || (r.flags & FL_CF))
        return 0;
    h = r.eax & 0xFFFF;
    memset(&r, 0, sizeof r);
    r.eax = 0x4200;
    r.ebx = h;
    r.edx = 0x1C;
    bios(&r, 0x21);
    memset(&r, 0, sizeof r);
    r.eax = 0x3F00;
    r.ebx = h;
    r.ecx = 8;
    r.ds = vm.loader_cs;
    r.edx = __builtin_offsetof(struct stub_data, dregs);
    ok = bios(&r, 0x21) == 0 && !(r.flags & FL_CF) && (r.eax & 0xFFFF) == 8 && !memcmp(vm_ptr(buf), "GLOSAPP", 7)
         && (((const char *)vm_ptr(buf))[7] == '1' || ((const char *)vm_ptr(buf))[7] == 'S');  /* (S: --system's) */
    memset(&r, 0, sizeof r);
    r.eax = 0x3E00;
    r.ebx = h;
    bios(&r, 0x21);
    return ok;
}

/* A session's program's kind, for its memory's cap: an app's by its mark or glos run --app (hint); the rest by
   its file, read by GLOS's DOS (vdos_exe_kind; a plain program's, 0, where it can't be read). */
struct sys_kind {
    int hint, kind;
    char path[128];
};

static int sys_kind_of(void *ctx)
{
    struct sys_kind *q = ctx;
    int k = q->hint ? 1 : vdos_exe_kind(q->path);
    return q->kind = k < 0 ? 0 : k;
}

/* (memory for DOS programs, 2026-12-10) A program the session's own program starts, with no DPMI client running
   (a DPMI client's children share its context, and its cap): the cap is that program's own, by its profile, else
   its kind, as a machine's EXEC has it (ndm.c's exec_cap). A batch file's DOS-GL game ran under COMMAND.COM's 64 MB
   (kind 0) before: PilotIslands' run.py jobs on p4cuda, GL_OUT_OF_MEMORY; and a [program NAME] memory profile
   never reached a program a batch file started. */
static void nested_cap(u32 path)
{
    struct sys_kind q;
    struct bi_profile tmp;
    const struct bi_profile *p;
    char name[13];
    u32 i, b = 0, cap;

    for (i = 0; i < sizeof q.path - 1 && vm_rd8(path + i); i++)
        q.path[i] = (char)vm_rd8(path + i);
    q.path[i] = 0;
    if (!q.path[0])
        return;
    for (i = 0; q.path[i]; i++)
        if (q.path[i] == '\\' || q.path[i] == ':' || q.path[i] == '/')
            b = i + 1;
    for (i = 0; i < sizeof name - 1 && q.path[b + i]; i++) {
        char c = q.path[b + i];
        name[i] = c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
    }
    name[i] = 0;
    p = profile_for(name, &tmp);
    q.hint = 0, q.kind = -1;
    cap = session_cap_kb(p ? p->memory_kb : 0, sys_kind_of, &q);
    if (cap != ses.cap_kb) {
        ses.cap_kb = cap;
        kprintf("GLOS-SESSION memory prog=%s cap_kb=%u kind=%d nested=1\n", name, cap, q.kind);
    }
}

/* INT 21h 4B00h from V86 code (DS:DX the program). */
void session_exec(const struct trapframe *tf)
{
    struct rmregs r;
    u16 psp = vm_current_psp();
    u32 path = vm_lin(tf->v86_ds, tf->edx), i, b = 0, cap;
    int hint, mark, kind, forced;
    if (ses.active && psp == ses.parent)
        end("next-exec");                       /* the last one's EXEC failed */
    if (ses.active && !dctx && (tf->eax & 0xFF) == 0) {
        nested_cap(path);                       /* (a program the session's own starts: its cap, not the session's) */
        return;
    }
    if (ses.active || !is_session_parent(psp) || (tf->eax & 0xFF) != 0)
        return;
    memset(&r, 0, sizeof r);                    /* no file, no session: the agent looks for a program by */
    r.eax = 0x4300;                             /* trying each place (DOS isn't entered yet: the INT */
    r.ds = (u16)tf->v86_ds;                     /* 21h trapped) */
    r.edx = tf->edx & 0xFFFF;
    if (bios(&r, 0x21) != 0 || (r.flags & FL_CF))
        return;
    for (i = 0; i < 128 && vm_rd8(path + i); i++)
        if (vm_rd8(path + i) == '\\' || vm_rd8(path + i) == ':')
            b = i + 1;
    for (i = 0; i < 12 && vm_rd8(path + b + i); i++) {
        char c = (char)vm_rd8(path + b + i);
        ses.prog[i] = c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
    }
    ses.prog[i] = 0;
    /* Whether it says it is an app is read from its file, with DOS calls that take their time and let other
       threads run: before the session is there for anyone to see. Seen active with no hint and no start time
       yet, it paused the apps (session_pauses()), and an app that looked just then waited for the whole of
       the new program's start, which nothing ends early: a 100 Hz timer of an app's lost 30 interrupts in
       400 on the 486 one time in five when another app started beside it. */
    mark = marked(tf);
    /* (2026-12-30, DOS-GL's run.py on bench A: glos run --app FWHEEL.EXE, the session an app from its start, its
       DOS-GL window's mark (glw) passed over: FW's own asking refused twice as a second (why=already), and DOS-GL
       "no drawing engine for the program") glos run --app makes an app of a plain program, one that never asks. A
       program with libglos's or DOS-GL's mark in its file (kind 1, 2, 3: exe.h) is left to its own way, as one
       with the GLOSAPP mark already is: it asks to be an app itself, or opens its window of the desktop's. */
    forced = psp == vm.loader_psp && job.app && !mark;
    if (forced) {
        char name[128];
        int k;
        for (i = 0; i < sizeof name - 1 && vm_rd8(path + i); i++)
            name[i] = (char)vm_rd8(path + i);
        name[i] = 0;
        if ((k = vdos_exe_kind(name)) > 0) {
            forced = 0;
            kprintf("GLOS-SESSION app-hint off prog=%s kind=%d (it asks itself, or opens its own window)\n", name,
                    k);
        }
    }
    hint = forced || mark;
    {                                           /* (its memory's cap: its profile's, else its kind's, read from its
                                                   file natively: now, as its mark is, for the same reason) */
        struct sys_kind q;
        struct bi_profile tmp;
        const struct bi_profile *p = profile_for(psp == vm.loader_psp && job.profile[0] ? job.profile : ses.prog,
                                                 &tmp);
        q.hint = hint, q.kind = -1;
        for (i = 0; i < sizeof q.path - 1 && vm_rd8(path + i); i++)
            q.path[i] = (char)vm_rd8(path + i);
        q.path[i] = 0;
        cap = session_cap_kb(p ? p->memory_kb : 0, sys_kind_of, &q);
        if (q.kind < 0 && !hint && display_desktop_bpp() && !display_held())
            sys_kind_of(&q);                    /* (its kind for the screen too: a profile's memory left it unread) */
        kind = q.kind;
    }
    if (psp == vm.loader_psp)                   /* (the job's own program: its kind for power's deep idle, agent.c) */
        agent_job_kind(hint ? 1 : kind < 0 ? 0 : kind);
    ses.t0 = timer_ticks() | 1;
    ses.hint = (u8)hint;
    ses.console = (u8)(psp == vm.loader_psp && job.console && !hint);   /* (with no desktop too: a login's program
                                                   at a PC that has none, whose terminal is its console) */
    /* (2026-12-22, DOS-GL's W5 on the P3: each windowed DOS-GL program's start re-moded the desktop, 2.3 s on the SiS
       BIOS, a flash through text mode on every card) A program with DOS-GL's mark alone (kind 2: it may open a
       window of the desktop's, or go full-screen) begun while the desktop has the screen keeps it there, as an
       app's start does: its INT 10h is display_quiet's (the mode read as 3, the teletype and characters dropped,
       VBE's descriptions the BIOS's), and a mode set (00h, 4F02h) makes the session full-screen at that moment.
       What it writes into B800h meanwhile lands on the spare page the desktop's VGA window has (mm_vga_hide). */
    ses.glw = (u8)(!hint && !ses.console && (kind == 2 || kind == 3) && display_desktop_bpp() && !display_held());
                                                /* (12-24, DOS-GL on athlon64: QDOSDGL, with libglos's mark for its UDP
                                                   as well as DOS-GL's, is kind 3 and re-moded at every start: any DOS-GL
                                                   port linked with libglos would) */
    ses.full = 0;
    ses.active = 1;
    ses.parent = psp;
    memset(ses.dangle, 0, sizeof ses.dangle);
    if (ses.console)
        display_console_trap(1);                /* in its app's window until it wants the screen (M9) */
    else if (!ses.hint && !ses.glw)
        display_session(1);                     /* the screen is the session's: text mode (gfx/display.c) */
    ses.mode = vm_rd8(0x449);
    ses.leds = vm_rd8(0x417) & 0x70;
    ses.imr[0] = vm.pic.p[0].imr;
    ses.imr[1] = vm.pic.p[1].imr;
    ses.rtc_a = vm.rtc_a;
    ses.rtc_b = vm.rtc_b;
    ses.kbc_cmd = vkbc_cmd();
    memcpy(ses.ivt, vm_ptr(0), sizeof ses.ivt);
    if (ses.console) {
        vm_int10_hook(1);                       /* (after the vectors are noted: the session's end finds them as they were) */
        console_graphic(1);
    }
    ses.bios0 = vm_rd32(0x46C);
    ses.irq0 = cpu_irq_count(0);
    ses.grab = 0;
    ses.n++;
    ses.prof = profile_for(psp == vm.loader_psp && job.profile[0] ? job.profile : ses.prog, &ses.prof_copy);
    ses.prof_direct = (u8)(ses.prof && ((ses.prof->flags & BI_PROF_DIRECT)
                                        || ((ses.prof->flags & (BI_PROF_LEARNED | BI_PROF_LIBRARY))
                                            && session_direct_value(ses.prof->name, ses.prof->flags & BI_PROF_LEARNED
                                                                                    ? "learned" : "library"))));
    {
        const char *lp = psp == vm.loader_psp && job.profile[0] ? job.profile : ses.prog;
        u32 k;
        for (k = 0; lp[k] && k < sizeof ses.line_prog - 1; k++)
            ses.line_prog[k] = lp[k];
        ses.line_prog[k] = 0;
    }
    ses.cap_kb = cap;
    if (cap)
        kprintf("GLOS-SESSION memory prog=%s cap_kb=%u kind=%d\n", ses.prog, cap, kind);
    /* (display modes M10: 80x25 for it, unless its profile keeps the console's wide text: [program NAME]
       text_mode = keep) */
    if (!ses.console && !ses.hint && !ses.glw) {
        char sec[24], v[8];
        ksnprintf(sec, sizeof sec, "program %s", ses.prog);
        display_text_session(kcfg_get(sec, "text_mode", v, sizeof v) >= 0 && !strcmp(v, "keep"));
        /* (the mode it starts in: 3 now, not the wide one's number, which its end would set again as a plain mode) */
        ses.mode = vm_rd8(0x449);
    }
    {                                           /* (phase F) its own pad mapping: the virtual game port's while it runs */
        char jm[48];
        if (kcfg_profile_key(psp == vm.loader_psp && job.profile[0] ? job.profile : ses.prog, "joymap", jm, sizeof jm) > 0)
            joy_program_map(jm);
    }
    ses.direct = psp == vm.loader_psp && job.direct;
    mixer_refresh();                            /* (a session in direct mode has the real sound card, the virtual
                                                   Sound Blaster or no: its ports are not trapped. mixer.c) */
    ses.exclusive = psp == vm.loader_psp && job.exclusive;
    /* (A program marked as an app asks to be one by itself, with API 2.0's init: made one before it asked, its
       own asking was refused as a second one and it ended. A service is started so, marked or not: services.c.) */
    ses.app = (u8)forced;
    ses.env_seg = 0;
    {                                           /* TZ (M10), the profile's strings, then the job's own (M9) over */
        static char add[128 + BI_PROF_ENV + sizeof job.env];         /* them */
        const char *e;
        u32 n = 0, l;
        if (psp == vm.loader_psp && kcfg_loaded()) {  /* (DJGPP's localtime reads it; DOS keeps local time), */
            int own = 0;                        /* unless the profile or the job sets one */
            for (e = ses.prof ? ses.prof->env : ""; *e; e += strlen(e) + 1)
                own |= same_var(e, "TZ=");
            for (e = job.env; *e; e += strlen(e) + 1)
                own |= same_var(e, "TZ=");
            if (!own) {
                memcpy(add, "TZ=", 3);
                kcfg_get("time", "zone", add + 3, 48);
                n = (u32)strlen(add) + 1;
            }
        }
        if (psp == vm.loader_psp && kcfg_loaded()) {   /* [region] codepage, when it names one: GLOSCP, which GLOS's */
            char cp[8];                         /* programs read before they ask DOS (glos/cp.h) */
            int own = 0;
            for (e = ses.prof ? ses.prof->env : ""; *e; e += strlen(e) + 1)
                own |= same_var(e, "GLOSCP=");
            for (e = job.env; *e; e += strlen(e) + 1)
                own |= same_var(e, "GLOSCP=");
            if (!own && kcfg_get("region", "codepage", cp, sizeof cp) == 1 && cp[0] >= '0' && cp[0] <= '9') {
                memcpy(add + n, "GLOSCP=", 7);
                memcpy(add + n + 7, cp, strlen(cp) + 1);
                n += 7 + (u32)strlen(cp) + 1;
            }
        }
        if (psp == vm.loader_psp && mixer_blaster() && !env_has(tf, psp, "BLASTER=")) {
            int own = 0;                        /* a Crystal chip GLOS set up: BLASTER for its SB Pro, unless the */
            for (e = ses.prof ? ses.prof->env : ""; *e; e += strlen(e) + 1)     /* program's environment, the */
                own |= same_var(e, "BLASTER=");                                 /* profile or the job has one */
            for (e = job.env; *e; e += strlen(e) + 1)
                own |= same_var(e, "BLASTER=");
            if (!own) {
                memcpy(add + n, "BLASTER=", 8);
                memcpy(add + n + 8, mixer_blaster(), strlen(mixer_blaster()) + 1);
                n += 8 + (u32)strlen(mixer_blaster()) + 1;
            }
        }
        if (psp == vm.loader_psp && cmdcom_path()) {     /* COMSPEC: GLOS's own COMMAND.COM (S4c), unless the */
            int own = 0;                        /* profile or the job names one */
            for (e = ses.prof ? ses.prof->env : ""; *e; e += strlen(e) + 1)
                own |= same_var(e, "COMSPEC=");
            for (e = job.env; *e; e += strlen(e) + 1)
                own |= same_var(e, "COMSPEC=");
            if (!own && n + 9 + strlen(cmdcom_path()) < sizeof add - 1) {
                memcpy(add + n, "COMSPEC=", 8);
                memcpy(add + n + 8, cmdcom_path(), strlen(cmdcom_path()) + 1);
                n += 8 + (u32)strlen(cmdcom_path()) + 1;
            }
        }
        /* (the profile's and the job's strings: an app's job's (API RUN) over the profile's, supervisor.md's
           "the profile's, then the app's on top"; a shell's (env_base: what the program inherits, the session's
           whole environment on a native boot) under them, as DOS's own environment is under a profile's: natively
           the profile's PATH= lost to the shell's, the sess suite's native prof case, 2026-12-03) */
        {
            const char *over = job.env_base ? (ses.prof ? ses.prof->env : "") : (psp == vm.loader_psp ? job.env : "");
            const char *under = job.env_base ? (psp == vm.loader_psp ? job.env : "") : (ses.prof ? ses.prof->env : "");
            for (e = under; *e; e += l) {
                const char *j;
                int keep = 1;
                l = (u32)strlen(e) + 1;
                for (j = over; *j && keep; j += strlen(j) + 1)
                    keep = !same_var(e, j);
                if (keep && n + l < sizeof add - 1) {
                    memcpy(add + n, e, l);
                    n += l;
                }
            }
            for (e = over; *e; e += l) {
                l = (u32)strlen(e) + 1;
                if (n + l < sizeof add - 1) {
                    memcpy(add + n, e, l);
                    n += l;
                }
            }
        }
        {                                       /* (2.21) GLOS_CPURATE=N: the CPU's rating (cpurate.c), for any DOS
                                                   program; a profile's or the job's own word for it kept */
            struct cpu_rating c;
            char v[24];
            int have = 0;
            cpurate_get(&c);
            add[n] = 0;                         /* (the strings so far ended: the buffer is static) */
            for (e = add; *e; e += strlen(e) + 1)
                have |= same_var(e, "GLOS_CPURATE=");
            if (c.rating && !have) {
                ksnprintf(v, sizeof v, "GLOS_CPURATE=%u", c.rating);
                l = (u32)strlen(v) + 1;
                if (n + l < sizeof add - 1) {
                    memcpy(add + n, v, l);
                    n += l;
                }
            }
        }
        add[n] = 0;
        if (n)
            profile_env(tf, psp, add);
    }
    kprintf("GLOS-SESSION begin n=%u prog=%s parent=%04x mode=%02x%s%s%s%s%s\n", ses.n, ses.prog, psp, ses.mode,
            ses.prof ? " profile=" : "", ses.prof ? ses.prof->name : "", session_direct() ? " direct=1" : "",
            ses.hint ? " app=1" : "", ses.glw ? " glw=1" : "");
    if (session_direct())
        vm_direct(1);                           /* from the return into DOS's EXEC on */
}

/* INT 20h, or INT 21h 4Ch or 00h, from V86 code: a program ending (the
   session's, or one it started). The vectors it left pointing into its own
   memory are noted: DOS is about to free that memory. */
void session_terminate(void)
{
    u16 psp = vm_current_psp();
    u32 v;
    if (!ses.active || !psp || psp == ses.parent)
        return;
    for (v = 0; v < 256; v++) {
        u32 cur = vm_rd32(v * 4u);
        if (cur != ses.ivt[v] && owner(cur) == psp)
            ses.dangle[v] = cur;
    }
}

/* INT 21h 4Dh from V86 code: the parent of a session asking how it ended. */
void session_exit_code(void)
{
    if (ses.active && vm_current_psp() == ses.parent)
        end("exit");
}

/* The loader's stub asking for the next thing to run: anything it EXECed
   has ended (or never started). */
void session_stub_next(void)
{
    if (ses.active && ses.parent == vm.loader_psp)
        end("stub");
}

int session_active(void) { return ses.active; }

u32 session_n(void) { return ses.active ? ses.n : 0; }      /* (the running session's number: 0 none) */

const char *session_prog(void) { return ses.prog; }

const u32 *session_ivt(void) { return ses.ivt; }

int session_exclusive(void) { return ses.active && ses.exclusive; }

int session_app(void) { return ses.active && ses.app; }

/* A console job's program runs in its window (M9). */
int session_console(void) { return ses.active && ses.console && !ses.full; }

/* ... and wants the screen (a mode set, a drawing BIOS call, the VGA touched): it is a session from here. */
void session_console_full(void)
{
    if (!session_console())
        return;
    ses.full = 1;
    console_graphic(0);
    display_console_trap(0);
    display_session(1);
    agent_vm_console_full();
    kprintf("GLOS-SESSION full prog=%s\n", ses.prog);
}

/* The session's program set a video mode (rmcall.c): it is no app. */
void session_video(void)
{
    if (ses.active && !app_vm_psp())            /* (not an app's own call, made by the VM thread) */
        ses.grab = 1;
}

/* GLOS apps wait: a session has the machine, or its end's work is under way.
   Not for a program that says it is an app, while it starts. */
int session_pauses(void)
{
    if (ses.ending)
        return 1;
    if (ses.active && ses.console && !ses.full)
        return 0;                               /* (a console job's, in its window: no screen, no keyboard) */
    return ses.active && ((!ses.hint && !ses.glw) || ses.exclusive || vm.direct || ses.grab
                          || timer_ticks() - ses.t0 >= 2048);
}

u32 session_memory_kb(void) { return ses.active ? ses.cap_kb : 0; }

/* Memory for DOS programs (the owner's of 2026-12-08: "certain DOS applications don't play well with large amounts
   of RAM and some of the hosts may have 2 or 3 gigabytes"): a plain DOS program, one with neither mark (kind 0),
   is given at most [dos] memory of each kind, 64 MB unless set: a DOS extender's or a game's count of free memory
   in a signed 16 or 32 bits, a buffer sized by it, a table of its pages. GLOS's apps and DOS-GL's programs are
   GLOS's own and take what they need (kind 1, 2). A profile's memory says otherwise for its program: a number,
   or none. Wherever the program runs: a machine's DPMI, XMS and EMS (ndm.c), the system VM's DPMI and XMS while
   its session runs (xms.c). Nothing top-level (no session) keeps no cap, as before. */
#define DOS_MEMORY_KB 65536u

u32 session_cap_kb(u32 prof_kb, int (*kind_of)(void *ctx), void *ctx)
{
    char v[16];
    u32 n = 0;
    const char *q = v;

    if (prof_kb == BI_MEM_NONE)
        return 0;
    if (prof_kb)
        return prof_kb;
    if (kcfg_get("dos", "memory", v, sizeof v) <= 0)
        n = DOS_MEMORY_KB;                      /* (not set, or GLOS.CFG not read yet) */
    else if ((v[0] | 32) == 'n')
        return 0;                               /* (none) */
    else {
        while (*q >= '0' && *q <= '9')
            n = n * 10 + (u32)(*q++ - '0');
        if (!n)
            n = DOS_MEMORY_KB;
    }
    if (pmm_total_frames() <= n / 4)
        return 0;                               /* (a PC with no more than that: no cap, as before, and no file read:
                                                   what it reports can't be more, and lazily backed DPMI memory may
                                                   still go past it as it always could, GLQuake's heap, LAZYCHK's;
                                                   the gate's 64 MB machines, 2026-12-08: dpmi's lazy cases and cache's
                                                   XMSBIG failed with it held to 64 MB) */
    return kind_of && kind_of(ctx) > 0 ? 0 : n;
}

int session_direct(void)
{
    return ses.active && ((vm.bi->flags & BI_F_DIRECT) || ses.direct || (ses.prof && ses.prof_direct));
}

/* The memory a program's profile gives it (a native machine's client's cap, N6d): KB, 0 for none. */
u32 session_profile_memory_kb(const char *name)
{
    char up[16];
    u32 i;
    struct bi_profile tmp;
    const struct bi_profile *p;

    for (i = 0; name[i] && i < sizeof up - 1; i++)
        up[i] = name[i] >= 'a' && name[i] <= 'z' ? (char)(name[i] - 32) : name[i];
    up[i] = 0;
    p = profile_for(up, &tmp);
    return p ? p->memory_kb : 0;
}

int session_profile_known(const char *name)
{
    char up[16];
    u32 i;
    for (i = 0; name[i] && i < sizeof up - 1; i++)
        up[i] = name[i] >= 'a' && name[i] <= 'z' ? (char)(name[i] - 32) : name[i];
    up[i] = 0;
    {
        struct bi_profile tmp;
        return profile_for(up, &tmp) != 0;
    }
}

/* glos stat: the session as a JSON object, or null. */
u32 session_stat(char *buf, u32 max)
{
    if (!ses.active)
        return (u32)ksnprintf(buf, max, "null");
    return (u32)ksnprintf(buf, max, "{\"n\":%u,\"program\":\"%s\",\"direct\":%u,\"mode\":%u,\"ticks\":%u}", ses.n,
                          ses.prog, vm.direct, session_bios_mode() & 0x7Fu, timer_ticks() - ses.t0);
}
