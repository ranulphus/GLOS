/* The system VM's 8042 (supervisor.md §10). The kernel reads every byte the
 * controller receives (IRQ 1, IRQ 12, each tick and each status read) into
 * one queue, keyboard and AUX bytes in order, and presents them to the
 * program one at a time through a virtual output buffer: the next byte
 * arrives a tick after the last was read, as on the real part, where a
 * second read of port 60h returns the same byte.
 *
 * Kept from the program: Ctrl-Alt-Del (a reset request) and Ctrl-Alt-Shift-
 * Esc (the kill), A20 and reset through the output port (D1h, DDh/DFh,
 * pulses), and anything that would stop the kernel hearing the keyboard:
 * the command byte's IRQ 1 enable and keyboard clock stay on in the chip,
 * whatever the program's own copy says. Other commands go to the chip;
 * those that answer are answered at once.
 *
 * In a direct-mode session (supervisor.md §9.7) the program's protected-
 * mode code reads the chip itself, so its bytes can't wait in a virtual
 * buffer: GLOS still reads each byte first (the kill hotkey) and puts it
 * back into the chip's output buffer (D2h, or D3h for AUX), and the IRQ the
 * chip raises for it is the program's. Reads from V86 code go to the chip
 * too; its writes are handled as always (A20 and resets stay GLOS's).
 *
 * Injected input (glos key, type and mouse; PRD §7.6) takes the keyboard's
 * and the mouse's way in: bytes into the same queue, the hotkeys watched
 * as for a real key; in a direct-mode session they wait in a queue of
 * their own and go into the chip when its output buffer is free. A mouse
 * packet has the form the program asked the mouse for: GLOS reads the
 * commands that pass to the AUX device (enable, disable, reset, and the
 * sample rates 200, 100, 80 that turn a wheel mouse's fourth byte on).
 *
 * While the desktop has the screen (M6; vkbc_desk()), the keyboard and the
 * mouse are the desktop's: every byte from either, real or injected, goes
 * to kernel/wm/desk.c and not to the queue, so DOS and the BIOS see no
 * keys meanwhile; the kill hotkey is the desktop's to carry out. A mouse no
 * DOS driver has turned on is turned on for the desktop (the AUX port, IRQ
 * 12, the mouse's reporting) and off again after, where the controller has
 * an AUX port at all: an AT keyboard controller takes the byte after D4h
 * for the keyboard's own, and F5h there turns the keyboard off. */
#include "desk.h"
#include "io.h"
#include "joy.h"
#include "lcon.h"
#include "kprintf.h"
#include "timer.h"
#include "usb.h"
#include "ndm.h"
#include "../ssh/sshd.h"
#include "vm.h"

#define QSIZE 64                                /* a power of two: the indices wrap */
#define AUX   0x100
#define REPLY 0x200                             /* the keyboard's answer to a byte the program sent it */

static u16 q[QSIZE];
static u32 qh, qt;
static u8 out, out_aux, obf;                    /* the virtual output buffer */
static u8 cmd;                                  /* the program's command byte */
static u8 pending;                              /* a command waiting for its byte at 60h */
static u8 a2;                                   /* the last write was to 64h */
static u8 to_aux;                               /* D4h passed: the next byte at 60h goes to the AUX device */
static u8 mods, e0, swallow;                    /* hotkey tracking */
static u8 reinjected;                           /* direct mode: the chip holds a byte GLOS put back */
static u8 replies;                              /* bytes the program sent the keyboard, still to be answered */
static u32 reply_since;
static u32 acks_made;                           /* ACKs GLOS gave for a keyboard that didn't */
static u32 made_at;                             /* ... and the tick of the last one (0: none yet) */
static u16 inj[QSIZE];                          /* direct mode: injected bytes waiting for the chip */
static u32 injh, injt;
static u8 aux_on, aux_wheel, aux_rate[3], aux_arg, aux_buttons;        /* the mouse, as the program set it */
static u8 desk_on;                              /* the desktop has the keyboard and the mouse */
static u8 vm_mouse;                             /* GLOS's INT 33h has the mouse (vmouse.c: native boots) */
static u8 aux_port;                             /* the controller has an AUX port */
static u8 desk_acks;                            /* the mouse's answers to the desktop's own commands, to drop */
static u8 kbd_acks;                             /* ... and the keyboard's (the desktop's key repeat, M9) */
static u8 typematic = 0x2C;                     /* [input] repeat_delay and repeat_rate as F3h's byte: 500 ms, 10.0 */

enum { M_CTRL = 1, M_ALT = 2, M_LSHIFT = 4, M_RSHIFT = 8, M_WIN = 16, M_GUIDE = 32 };   /* (M_GUIDE: Win+G's G held) */

/* The last things that passed through here, for the log when the program
   sits with its interrupts off (GLOS-WARN vif-stuck: the BIOS waiting for
   the keyboard, as a rule). k: a byte from the chip (and its status); f: a
   byte put before the program; r: its read of 60h; w, c: its writes to 60h
   and 64h; C, D: GLOS's own writes to the chip's 64h and 60h (and the status
   before each); h: a hotkey's byte kept back; x: an answer given up on; p:
   the chip's status as the program polls it, when it changes. */
#define NTRACE 64
static struct { u32 t; char what; u8 a, b; } tr[NTRACE];
static u32 trn;

static void trace(char what, u8 a, u8 b)
{
    tr[trn % NTRACE].t = timer_ticks();
    tr[trn % NTRACE].what = what;
    tr[trn % NTRACE].a = a;
    tr[trn % NTRACE].b = b;
    trn++;
}

void vkbc_note(char what, u8 a, u8 b) { u32 f = irq_save(); trace(what, a, b); irq_restore(f); }

/* (bench H, 2026-12-01) The same as text, for glos kbc: what the keyboard sent and where each byte went (k: from
   the chip, with its status; l: to the console's terminal; h: a hotkey of GLOS's; r/p: read by the program). */
u32 vkbc_trace_text(char *buf, u32 max)
{
    u32 i = trn > NTRACE ? trn - NTRACE : 0, n;
    n = (u32)ksnprintf(buf, max, "kbc cmd=%02x obf=%u out=%02x queued=%u replies=%u now=%u\n", cmd, obf, out, qt - qh,
                       replies, timer_ticks());
    for (; i < trn && n + 24 < max; i++)
        n += (u32)ksnprintf(buf + n, max - n, "%u %c %02x %02x\n", tr[i % NTRACE].t, tr[i % NTRACE].what,
                            tr[i % NTRACE].a, tr[i % NTRACE].b);
    return n;
}

void vkbc_trace(void)
{
    u32 i = trn > NTRACE ? trn - NTRACE : 0;
    kprintf("GLOS-KBC cmd=%02x obf=%u out=%02x queued=%u replies=%u now=%u\n", cmd, obf, out, qt - qh, replies,
            timer_ticks());
    for (; i < trn; i += 8) {
        u32 k;
        kprintf("GLOS-KBC");
        for (k = i; k < i + 8 && k < trn; k++)
            kprintf(" %u:%c%02x/%02x", tr[k % NTRACE].t, tr[k % NTRACE].what, tr[k % NTRACE].a, tr[k % NTRACE].b);
        kprintf("\n");
    }
}

static void trace(char what, u8 a, u8 b);

static void wait_write(void)
{
    u32 n = 0;
    while ((inb(0x64) & 2) && ++n < 100000) ;
}

static void chip_cmd(u8 c)
{
    wait_write();
    trace('C', c, inb(0x64));
    outb(0x64, c);
}

static void chip_data(u8 d)
{
    wait_write();
    trace('D', d, inb(0x64));
    outb(0x60, d);
}

/* The chip's command byte: the program's, with IRQ 1 on and the keyboard
   enabled. Written only when it changes (a kill puts the killed program's
   byte back, as a rule the one the chip has). */
static u16 chip_byte = 0x100;                   /* what the chip was given last; 100h: not known */

static void write_cmd_byte(void)
{
    u8 v = (u8)((cmd | 0x01) & ~0x10);
    if ((desk_on || vm_mouse) && aux_port)
        v = (u8)((v | 0x02) & ~0x20);           /* the desktop's mouse, or GLOS's INT 33h's: IRQ 12, its clock */
    if (v == chip_byte)
        return;
    chip_cmd(0x60);
    chip_data(v);
    chip_byte = v;
}

static void raise(int aux)
{
    if (aux ? (cmd & 0x02) : (cmd & 0x01)) {
        vpic_raise(&vm.pic, aux ? 12 : 1);
        vm_kick();
    }
}

/* 1: the byte is the kernel's (a hotkey). Set 1 codes, as translated. */
static int hotkey(u8 b)
{
    int ext = e0, brk = b & 0x80;
    u8 code = b & 0x7F;

    if (b == 0xE0) {
        e0 = 1;
        return 0;
    }
    e0 = 0;
    if (swallow && b == swallow) {
        swallow = 0;
        return 1;
    }
    switch (code) {
    case 0x1D: mods = (u8)(brk ? mods & ~M_CTRL : mods | M_CTRL); return 0;
    case 0x38: mods = (u8)(brk ? mods & ~M_ALT : mods | M_ALT); return 0;
    case 0x2A: if (!ext) mods = (u8)(brk ? mods & ~M_LSHIFT : mods | M_LSHIFT); return 0;
    case 0x36: if (!ext) mods = (u8)(brk ? mods & ~M_RSHIFT : mods | M_RSHIFT); return 0;
    case 0x5B: case 0x5C: if (ext) mods = (u8)(brk ? mods & ~M_WIN : mods | M_WIN); return 0;
    case 0x22:                                  /* (2.46, the dashboard's D1) Win+G: the Guide, as a pad's (deskin.c),
                                                   wherever the keys go; its G nobody's, once a press */
        if (ext || !(mods & (M_WIN | M_GUIDE)))
            return 0;
        if (!brk && !(mods & M_GUIDE))
            deskin_guide((u32)-1);
        mods = (u8)(brk ? mods & ~M_GUIDE : mods | M_GUIDE);
        return 1;
    case 0x01:
        if (!brk && (mods & M_CTRL) && (mods & M_ALT) && (mods & (M_LSHIFT | M_RSHIFT))) {
            static u32 last_kill;               /* (one kill a press: an Esc made again within a second, by the
                                                   keyboard's repeat or its resending round the kill's LED command,
                                                   killed the batch's COMMAND.COM too: gate 3's sess-kill on the
                                                   bf6, two kills 11 ms apart) */
            if (last_kill && timer_ticks() - last_kill < 1024) {
                swallow = 0x81;
                return 1;
            }
            last_kill = timer_ticks() | 1;
            if (desk_on) {                      /* the app in front, not DOS's program */
                desk_in(DESK_KILL, 0, 0, 0);
            } else if (ndm_screen_kill()) {     /* (a full-screen machine's: it ends, N6f) */
            } else {
                vm.kill_req = 1;
                vm.kill_reason = "hotkey";
                vm.kill_since = timer_ticks();
                vm_kick();
            }
            swallow = 0x81;
            return 1;
        }
        return 0;
    case 0x1F:                                  /* Ctrl+Alt+Shift+S: every SSH connection closed, its jobs killed
                                                   (the owner, 2026-12-05: the console's `glos ssh reset`, which a
                                                   wedged program holding the keyboard can't keep from it) */
        if (!brk && (mods & M_CTRL) && (mods & M_ALT) && (mods & (M_LSHIFT | M_RSHIFT))) {
            sshd_reset_hotkey();
            swallow = 0x9F;
            return 1;
        }
        return 0;
    case 0x1C:                                  /* Alt+Enter on a full-screen machine: back to its window (N6f.3) */
        if (!brk && (mods & M_ALT) && !(mods & M_CTRL) && !desk_on && ndm_screen_window()) {
            swallow = 0x9C;
            return 1;
        }
        return 0;
    case 0x0F:                                  /* Ctrl+Alt+Tab: a full-screen machine switched away from, or
                                                   back (N6f.2; Alt+Tab is the desktop's) */
        if (!brk && (mods & M_CTRL) && (mods & M_ALT) && ndm_screen_switch()) {
            swallow = 0x8F;
            return 1;
        }
        return 0;
    case 0x53:
        if (!brk && (mods & M_CTRL) && (mods & M_ALT)) {
            if (!desk_on && vm_idle_headless() && !ndm_busy()) {       /* (N6g.5: a machine's job runs: not idle) */
                vm.reboot_req = 1;              /* the idle screen: the PC restarts (v86.c) */
                vm_kick();
            } else {
                vm_reset_req("cad");
            }
            if (desk_on)
                desk_in(DESK_SYSKEY, 0, 0, 0);  /* the task list: the shell's (M9) */
            if (ext && qt != qh && q[(qt - 1) % QSIZE] == 0xE0)
                qt--;                           /* the E0 before it */
            swallow = 0xD3;
            return 1;
        }
        return 0;
    }
    return 0;
}

static void enqueue(u8 b, int aux)
{
    if (qt - qh < QSIZE)
        q[qt++ % QSIZE] = (u16)(b | (aux ? AUX : 0));
}

/* Everything the chip holds, into the queue. */
static u32 drained;                             /* the chip's bytes taken (v86.c's chain on a shared IRQ 12) */
u32 vkbc_drained(void) { return drained; }

static void drain(void)
{
    u32 n = 0;
    u8 s, b;
    while (((s = inb(0x64)) & 1) && ++n < 32) {
        b = inb(0x60);
        drained++;
        trace('k', b, s);
        if ((s & 0x20) && desk_acks && (b == 0xFA || b == 0xFE)) {
            desk_acks--;                        /* (the mouse's answer to the desktop's own command, an ACK or a
                                                   NAK: unread before a program whose IRQ 12 is masked, a NAK
                                                   held every key behind it, M9) */
        } else if (!(s & 0x20) && kbd_acks && b == 0xFA) {
            kbd_acks--;                         /* (the keyboard's, to the desktop's key repeat) */
        } else if (s & 0x20) {
            if (desk_on)
                desk_in(DESK_AUX, b, aux_wheel, 0);
            else if (ndm_screen_aux(b))         /* (a full-screen machine's mouse, N6f) */
                ;
            else if (vm_mouse)
                vmouse_aux(b, aux_wheel);       /* (GLOS's INT 33h: the packets its own) */
            else
                enqueue(b, 1);
        } else if (replies && (b == 0xFA || b == 0xFE)) {       /* its ACK or "resend": ahead of the keys */
            replies--;                                          /* that wait, as a keyboard sends it */
            if (qt - qh < QSIZE)
                q[--qh % QSIZE] = (u16)(b | REPLY);
        } else if (!hotkey(b)) {
            if (desk_on)
                desk_in(DESK_KEY, b, 0, 0);
            else if (ndm_screen_key(b))         /* (a full-screen machine's keyboard, N6f) */
                ;
            else if (lcon_key(b))               /* (the prompt on the PC's own screen, while no program has it) */
                trace('l', b, 0);
            else
                enqueue(b, 0);
        } else {
            trace('h', b, mods);
        }
    }
}

/* The next byte into the empty output buffer: not a keyboard byte while the
   program has the keyboard disabled (it waits, as in the keyboard), and not
   a key while the keyboard owes the program an answer: the BIOS sends the
   LED command from its INT 09h and polls for the ACK with interrupts off,
   and takes whatever byte comes next for it. A key released at that moment
   (the kill hotkey's three at once) made it wait out its time-out, seconds
   long (M4e's open item; found in M5). */
static void refill(void)
{
    u16 e;
    if (obf || qh == qt)
        return;
    e = q[qh % QSIZE];
    if (!(e & AUX) && !(e & REPLY) && ((cmd & 0x10) || replies))
        return;
    if (!(e & AUX) && !(e & REPLY) && (vm.pic.p[0].isr & 0x02))
        return;                                 /* the interrupt for the byte before is still being served: a real
                                                   keyboard's next byte is a millisecond or two away, and the chip
                                                   gives the same byte to every reader until then. A program's own
                                                   handler reads the port and then the BIOS's does: on a slow PC the
                                                   BIOS got the byte after (E0 46 of Ctrl+Break seen as Scroll Lock,
                                                   Ctrl missed before C: the 486, 2026-11-11) */
    qh++;
    out = (u8)e;
    out_aux = (e & AUX) != 0;
    obf = 1;
    trace('f', out, (u8)(e >> 8));
    raise(out_aux);
}

/* Direct mode: a byte into the chip's output buffer for the program (D2h,
   or D3h for AUX), as if the device had sent it; the chip raises its IRQ.
   Back once the chip holds it, so that nothing gets in ahead of it. */
static void direct_put(u8 b, int aux)
{
    u32 n = 0;
    wait_write();
    outb(0x64, aux ? 0xD3 : 0xD2);
    wait_write();
    outb(0x60, b);
    reinjected = 1;
    while (!(inb(0x64) & 1) && ++n < 100000) ;
}

/* A controller's answer goes ahead of anything queued. */
static void respond(u8 b, int aux)
{
    if (vm.direct) {
        direct_put(b, aux);
        return;
    }
    if (obf) {
        qh--;
        q[qh % QSIZE] = (u16)(out | (out_aux ? AUX : 0));
    }
    out = b;
    out_aux = (u8)aux;
    obf = 1;
    raise(aux);
}

static void chip_answer(u8 c)
{
    u32 n = 0;
    drain();
    chip_cmd(c);
    while (!(inb(0x64) & 1))
        if (++n > 200000)
            return;
    respond(inb(0x60), 0);
}

static void command(u8 c)
{
    to_aux = 0;
    switch (c) {
    case 0x20:
        respond(cmd, 0);
        return;
    case 0x60: case 0xD1: case 0xD2: case 0xD3:
        pending = c;
        return;
    case 0xAD:
        cmd |= 0x10;
        return;
    case 0xAE:
        cmd &= (u8)~0x10;
        refill();
        return;
    case 0xA7:
        cmd |= 0x20;
        break;
    case 0xA8:
        cmd &= (u8)~0x20;
        break;
    case 0xD0:
        respond((u8)(0xDD | (vm.a20 << 1)), 0);
        return;
    case 0xDD:
        vm_set_a20(0);
        return;
    case 0xDF:
        vm_set_a20(1);
        return;
    case 0xA9: case 0xAA: case 0xAB: case 0xC0: case 0xE0:
        chip_answer(c);
        if (c == 0xAA) {                        /* (the self-test resets the chip's byte) */
            chip_byte = 0x100;
            write_cmd_byte();
        }
        return;
    default:
        if (c >= 0xF0) {                        /* pulse output lines: bit 0 is reset */
            if (!(c & 1))
                vm_reset_req("kbc");
            return;
        }
    }
    to_aux = c == 0xD4;
    chip_cmd(c);
}

/* A byte on its way to the AUX device: what injected packets must look like. */
static void aux_seen(u8 v)
{
    if (aux_arg == 1) {                         /* a sample rate: 200, 100, 80 in a row is the wheel's knock */
        aux_rate[0] = aux_rate[1];
        aux_rate[1] = aux_rate[2];
        aux_rate[2] = v;
        if (aux_rate[0] == 200 && aux_rate[1] == 100 && aux_rate[2] == 80)
            aux_wheel = 1;
    }
    if (aux_arg) {
        aux_arg = 0;
        return;
    }
    switch (v) {
    case 0xF3: aux_arg = 1; break;
    case 0xE8: aux_arg = 2; break;              /* (the resolution: a byte follows) */
    case 0xF4: aux_on = 1; break;
    case 0xF5: aux_on = 0; break;
    case 0xF6: aux_on = 0; break;
    case 0xFF: aux_on = aux_wheel = 0; aux_rate[2] = 0; break;
    }
}

u8 vkbc_in(u16 port)
{
    if (vm.direct)
        return inb(port);                       /* (the chip holds what the program reads) */
    drain();
    if (port == 0x60) {
        trace('r', out, obf);
        obf = 0;                                /* the next byte comes on the next tick */
        return out;
    }
    {
        static u8 last;
        u8 st = inb(0x64);
        if (st != last)
            trace('p', st, obf);
        last = st;
        return (u8)((st & 0x14) | obf | (obf && out_aux ? 0x20 : 0) | (a2 ? 0x08 : 0));
    }
}

/* The byte the output buffer has, as the data register keeps it after a read too (vkeyb.c's INT 09h may come after
   a program's own handler read it): 0 if it is the mouse's. */
int vkbc_peek(u8 *b)
{
    if (out_aux)
        return 0;
    *b = out;
    return 1;
}

static u8 kbd_last;                     /* the last byte to the keyboard: after EDh, its LEDs come */

void vkbc_out(u16 port, u8 v)
{
    u8 p = pending;
    if (port == 0x64) {
        trace('c', v, cmd);
        a2 = 1;
        pending = 0;
        command(v);
        return;
    }
    trace('w', v, p);
    a2 = 0;
    pending = 0;
    switch (p) {
    case 0x60:
        cmd = v;
        write_cmd_byte();
        refill();
        return;
    case 0xD1:
        vm_set_a20((v >> 1) & 1);
        if (!(v & 1))
            vm_reset_req("kbc");
        return;
    case 0xD2:
    case 0xD3:
        respond(v, p == 0xD3);
        return;
    default:
        if (!to_aux) {                          /* to the keyboard: the 8042 enables its interface (the BIOS */
            cmd &= (u8)~0x10;                   /* sends LED commands between ADh and AEh and waits for */
            if (replies < 4)                    /* the ACK; 86Box's kbc_at does the same), and the answer */
                replies++;                      /* comes before any key (refill) */
            reply_since = timer_ticks();
            if (kbd_last == 0xED)               /* (the LEDs: USB keyboards' follow, docs/gamepad.md) */
                usb_kbd_leds(v);
            kbd_last = kbd_last == 0xED ? 0 : v;
        } else {
            aux_seen(v);
        }
        to_aux = 0;
        chip_data(v);                           /* to the keyboard, or a passed command's byte */
    }
}

/* Direct mode's IRQ 1 and 12: a byte GLOS put back is the program's; any
   other is read (the hotkey) and put back. */
static void direct_irq(void)
{
    u8 s = inb(0x64), b;
    if (!(s & 1)) {                             /* (the program read it before the IRQ came) */
        reinjected = 0;
        return;
    }
    if (reinjected) {
        reinjected = 0;
        vpic_raise(&vm.pic, (s & 0x20) ? 12 : 1);
        vm_kick();
        return;
    }
    chip_cmd(0xAD);                             /* the keyboard held off: its next byte can't get in between */
    b = inb(0x60);
    if ((s & 0x20) || !hotkey(b))
        direct_put(b, (s & 0x20) != 0);
    chip_cmd(0xAE);                             /* (and while the byte waits in the chip, the chip holds it off) */
}

/* Direct mode: the next injected byte into the chip, once the program has
   read what the chip holds. */
static void inject_turn(void)
{
    u16 e;
    if (injh == injt || (inb(0x64) & 1))
        return;
    e = inj[injh++ % QSIZE];
    chip_cmd(0xAD);
    if (!(inb(0x64) & 1))                       /* (no real byte got in ahead) */
        direct_put((u8)e, (e & AUX) != 0);
    else
        injh--;
    chip_cmd(0xAE);
}

/* A byte as from the keyboard (set 1) or the AUX device: 0, or -1 when
   there is no room. Interrupts off. */
static int inject(u8 b, int aux)
{
    if (!aux && hotkey(b))
        return 0;
    if (desk_on) {
        desk_in(aux ? DESK_AUX : DESK_KEY, b, aux_wheel, 0);
        return 0;
    }
    if (aux ? ndm_screen_aux(b) : ndm_screen_key(b))   /* (N6g.5: a machine's, as the keyboard's own path has
                                                   them: the one with the screen, else the foreground one) */
        return 0;
    if (!aux && lcon_key(b))
        return 0;
    if (vm.direct) {
        if (injt - injh >= QSIZE)
            return -1;
        inj[injt++ % QSIZE] = (u16)(b | (aux ? AUX : 0));
        inject_turn();
        return 0;
    }
    if (qt - qh >= QSIZE)
        return -1;
    enqueue(b, aux);
    refill();
    return 0;
}

int vkbc_room(void) { return (int)(QSIZE - (vm.direct ? injt - injh : qt - qh)); }

/* An injected key had better wait a moment: the desktop has the keyboard and the app with it is behind
   (desk_in_busy()). */
int vkbc_key_busy(void) { return desk_on && desk_in_busy(); }

/* A key down (1) or up (0): a set 1 code, 100h and above with the E0 prefix
   (the numbers 86Box's monitor takes). */
int vkbc_key(u32 code, int down)
{
    u32 f = irq_save();
    int r = -1;
    if (vkbc_room() >= 2) {
        if (code & 0x100)
            inject(0xE0, 0);
        r = inject((u8)((code & 0x7F) | (down ? 0 : 0x80)), 0);
    }
    irq_restore(f);
    return r;
}

/* A key for the VM's program whatever has the real keyboard (JOB's SIGNAL: Ctrl+C for a job beside the desktop):
   0, or -1 without room. */
int vkbc_vm_key(u32 code, int down)
{
    u32 f = irq_save();
    u8 b = (u8)((code & 0x7F) | (down ? 0 : 0x80));
    int r = -1;
    if (vm.direct) {
        if (QSIZE - (injt - injh) >= 2) {
            if (code & 0x100)
                inj[injt++ % QSIZE] = 0xE0;
            inj[injt++ % QSIZE] = b;
            inject_turn();
            r = 0;
        }
    } else if (QSIZE - (qt - qh) >= 2) {
        if (code & 0x100)
            enqueue(0xE0, 0);
        enqueue(b, 0);
        refill();
        r = 0;
    }
    irq_restore(f);
    return r;
}

/* The mouse moved by dx, dy (down and right positive, as on the screen),
   its buttons now `buttons` (bit 0 left, 1 right, 2 middle; -1: as they
   were), its wheel by `wheel` notches (positive away from the user): 0; -1
   without room; -2 when no program has the mouse enabled. A program that
   turned the wheel on (200, 100, 80) gets it in each packet's fourth byte,
   as a wheel mouse's Z (negative away, -8 to 7); the desktop, as it is. */
int vkbc_mouse(int dx, int dy, int buttons) { return vkbc_mouse_wheel(dx, dy, 0, buttons); }

int vkbc_mouse_wheel(int dx, int dy, int wheel, int buttons)
{
    u32 f = irq_save();
    int r = 0;
    if (buttons >= 0)
        aux_buttons = (u8)(buttons & 7);
    if (desk_on) {                              /* (no packets: the desktop takes it as it is) */
        if (dx || dy || buttons >= 0)
            desk_in(DESK_MOUSE, dx, dy, aux_buttons);
        if (wheel)
            desk_in(DESK_WHEEL, wheel, 0, 0);
    } else if (ndm_fg_mouse(dx, dy, buttons >= 0 ? buttons & 7 : -1)) {
        ;                                       /* (N6g.5: the machine with the screen's, else the foreground one's) */
    } else if (vm_mouse) {
        vmouse_move(dx, dy, buttons >= 0 ? buttons & 7 : -1);
    } else if (!aux_on || (cmd & 0x20)) {
        r = -2;
    } else {
        do {                                    /* a packet carries 255 at most each way */
            int x = dx > 255 ? 255 : dx < -255 ? -255 : dx, y = dy > 255 ? 255 : dy < -255 ? -255 : dy;
            if (vkbc_room() < 4) {
                r = -1;
                break;
            }
            dx -= x;
            dy -= y;
            y = -y;                             /* the mouse counts up as positive */
            inject((u8)(0x08 | aux_buttons | (x < 0 ? 0x10 : 0) | (y < 0 ? 0x20 : 0)), 1);
            inject((u8)x, 1);
            inject((u8)y, 1);
            if (aux_wheel) {                    /* (the wheel's turn in the first packet only) */
                int z = -wheel < -8 ? -8 : -wheel > 7 ? 7 : -wheel;
                inject((u8)(z & 0xFF), 1);
            }
            wheel = 0;                          /* (and to a program without the wheel on: nothing) */
        } while (dx || dy);
    }
    irq_restore(f);
    return r;
}

void vkbc_irq(struct trapframe *tf)
{
    (void)tf;
    if (vm.direct) {
        direct_irq();
        return;
    }
    drain();
    refill();
}

void vkbc_tick(void)
{
    if (vm.direct) {                            /* (a byte is the program's: no stealing it) */
        inject_turn();
        return;
    }
    /* A keyboard has 20 ms to answer a command. When it hasn't, the program
       gets the ACK from here: the BIOS polls for it with interrupts off and
       would wait out its own time-out, seconds long, the clock standing.
       86Box's keyboard does this now and then when a key is on its way as
       the command comes (the kill hotkey's Esc, then the BIOS's LED update:
       one sess-kill run in 20 on a busy host). A real ACK that still comes
       is then one more byte for INT 09h, which takes it for what it is.
       A keyboard that has just failed to answer one command is given 5 ms
       for the next: the LED update is two bytes, and two waits of 20 ms were
       most of the 50 ms a vif-stuck warning allows. (At the end of a
       direct-mode session on the 486 both go unanswered every time, and the
       warning came in every other gate, 2026-11-11: this makes it rarer, not
       gone. The kernel's tick is 50 ms behind there too, GLOS-TIMER check=off:
       real interrupts are off for that long at a direct session's end, which
       is the thing to find.) */
    if (replies && timer_ticks() - reply_since > (made_at && timer_ticks() - made_at < 200 ? 5u : 20u)) {
        trace('x', replies, 0);
        replies--;
        reply_since = timer_ticks();
        made_at = timer_ticks() | 1;
        if (qt - qh < QSIZE)
            q[--qh % QSIZE] = (u16)(0xFA | REPLY);
        kprintf("GLOS-KBC ack=made-up n=%u\n", ++acks_made);       /* (the keyboard gave none in 20 ms) */
    }
    /* The chip read on every 8th tick, and on every one while an answer is awaited: its interrupts and the program's
       status reads take each byte as it comes, and the tick's read is for a line lost or masked (86Box's IRQ 12, a
       program's own mask). Each is a slow port read, ~900 cycles 1024 times a second: 0.24% of a busy program's
       time on bench A's Pentium II (P1, 2026-12-04) */
    if (replies || !(timer_ticks() & 7))
        drain();
    refill();
}

/* A direct-mode session begins (1) or ends (0): the byte the program would
   have read next goes into the chip; at the end what the chip still holds
   goes into the queue. */
/* The desktop takes the keyboard and the mouse (1), or gives them back (0:
   a session has the screen, or there is no desktop). Interrupts off. */
/* The keyboard's repeat (8042 command F3h) while the desktop has it: [input] repeat_delay (ms) and
   repeat_rate (a second) (M9). Given again whenever the desktop takes the keyboard back. */
static void send_typematic(void)
{
    if (!desk_on)
        return;
    chip_data(0xF3);
    chip_data(typematic);
    kbd_acks += 2;
}

void vkbc_typematic(u32 delay_ms, u32 rate)
{
    static const u8 cps10[32] = { 255, 255, 240, 218, 200, 185, 171, 160, 150, 133, 120, 109, 100, 92, 86, 80,
                                  75, 67, 60, 55, 50, 46, 43, 40, 37, 33, 30, 27, 25, 23, 21, 20 };
    u32 i, best = 0, bd = 1000, want = rate * 10;
    for (i = 0; i < 32; i++) {                  /* the nearest of the keyboard's rates (30.0 to 2.0 a second) */
        u32 have = i == 0 ? 300 : i == 1 ? 267 : cps10[i], d = have > want ? have - want : want - have;
        if (d < bd)
            bd = d, best = i;
    }
    typematic = (u8)(((delay_ms >= 1000 ? 3 : delay_ms >= 750 ? 2 : delay_ms >= 500 ? 1 : 0) << 5) | best);
    kprintf("GLOS-KBC typematic=%02x delay=%u rate=%u\n", typematic, delay_ms, rate);
    send_typematic();
}

void vkbc_desk(int on)
{
    if ((on != 0) == desk_on)
        return;
    if (on) {
        desk_on = 1;
        send_typematic();
        if (aux_port && !aux_on) {              /* a mouse nobody has turned on: for the desktop */
            chip_cmd(0xA8);
            write_cmd_byte();
            chip_cmd(0xD4);
            chip_data(0xF4);
            desk_acks++;
        } else {
            write_cmd_byte();
        }
    } else {
        if (aux_port && !aux_on) {
            chip_cmd(0xD4);
            chip_data(0xF5);
            desk_acks++;
        }
        desk_on = 0;
        write_cmd_byte();
        if (aux_port && !aux_on && !(cmd & 0x02) && (cmd & 0x20))
            chip_cmd(0xA7);                     /* (the port off again, as the program's byte has it) */
        mods = e0 = 0;                          /* (keys held across the change mean nothing to the other side) */
    }
    desk_in(DESK_RESET, 0, 0, 0);
}

/* GLOS's INT 33h (vmouse.c) takes the mouse, from a program's first reset on: the AUX port and the mouse's
   reporting on if no program turned them on, as for the desktop; its bytes vmouse_aux's from then on. */
void vkbc_vmouse(int on)
{
    u32 f = irq_save();

    if ((on != 0) == vm_mouse) {
        irq_restore(f);
        return;
    }
    vm_mouse = (u8)(on != 0);
    if (on && aux_port && !aux_on && !desk_on) {
        chip_cmd(0xA8);
        write_cmd_byte();
        chip_cmd(0xD4);
        chip_data(0xF4);
        desk_acks++;
    } else {
        write_cmd_byte();
    }
    irq_restore(f);
}

int vkbc_vmouse_on(void) { return vm_mouse; }

void vkbc_direct(int on)
{
    if (on) {
        if (obf)
            direct_put(out, out_aux);
        obf = 0;
    } else {
        reinjected = 0;
        injh = injt = 0;
        drain();
        refill();
    }
}

/* The next byte from the AUX device, polled (GLOS's start: interrupts are
   off); -1 if none comes. A keyboard byte meanwhile goes into the queue. */
static int aux_byte(void)
{
    u32 n;
    for (n = 0; n < 100000; n++) {
        u8 s = inb(0x64), b;
        if (!(s & 1))
            continue;
        b = inb(0x60);
        if (s & 0x20)
            return b;
        if (!hotkey(b))
            enqueue(b, 0);
    }
    return -1;
}

/* Is there a mouse for GLOS's AUX side to find? The BIOS looks for a PS/2 mouse at the PC's start and says so in its
   equipment word (0040:0010, bit 2: a pointing device). Without that (or a driver that turned the port on, below)
   GLOS gives the controller no AUX command at all, the desktop's and INT 33h's turning it on included: on bench C's
   AT-class 486 controller a byte sent to the AUX device (D4h then F3h, the knock's first; or F2h, F4h) when there is
   none broke its link to the keyboard until the next power-on (2026-11-27: the keyboard worked in the BIOS and at
   DOS's prompt, and gave nothing once GLOS had started, not even to a program's F2h; ROSS's bisect with the owner:
   A7h and A8h alone were harmless, any D4h after them killed it; A9h answered 00h, so the controller's own "test the
   AUX interface" can't tell). */
static int bios_mouse(void) { return (vm_rd16(0x410) & 0x0004) != 0; }

/* A PS/2 mouse that answered at GLOS's start (vkbc_init): one a driver had set up before GLOS (its port on in the
   command byte) that answers its identify (F2h: FAh), or an AUX port whose device took the knock's first command. Not the BIOS's equipment word alone:
   p4cuda's says a pointing device is there with none (2026-12-11), and its BIOS's INT 15h C2 code then polled the
   virtual 8042 for minutes (int15.c). */
static u8 aux_dev;
int vkbc_aux_device(void) { return aux_dev; }

void vkbc_init(void)
{
    u32 n = 0;
    drain();
    chip_cmd(0x20);
    while (!(inb(0x64) & 1) && ++n < 200000) ;
    cmd = (inb(0x64) & 1) ? inb(0x60) : 0x45;
    write_cmd_byte();
    /* A mouse driver loaded before GLOS has set the mouse up already: its
       port and IRQ 12 are on in the command byte. Injected packets need to
       know whether it is a wheel mouse by now (its ID is 3 or 4 then). */
    aux_on = (cmd & 0x22) == 0x02;
    aux_port = aux_on;
    aux_dev = aux_on;
    if (!aux_on && !bios_mouse())
        kprintf("GLOS-KBC aux none why=no-bios-mouse\n");
    if (!aux_on && bios_mouse()) {              /* is there an AUX port? Its clock's bit follows A7h and A8h then */
        u8 off, on;
        chip_cmd(0xA7);
        chip_cmd(0x20);
        for (n = 0; !(inb(0x64) & 1) && ++n < 200000;) ;
        off = (inb(0x64) & 1) ? inb(0x60) : 0;
        chip_cmd(0xA8);
        chip_cmd(0x20);
        for (n = 0; !(inb(0x64) & 1) && ++n < 200000;) ;
        on = (inb(0x64) & 1) ? inb(0x60) : 0x20;
        aux_port = (off & 0x20) && !(on & 0x20);
        if (aux_port) {                         /* nobody's mouse (the desktop's, when it turns it on): its wheel
                                                   on, if it has one (the knock: rates 200, 100, 80; then its
                                                   ID 3 or 4), and the rate back to 100. A program's reset (FFh)
                                                   turns it off again, and its own knock on (aux_seen) */
            static const u8 knock[8] = { 0xF3, 200, 0xF3, 100, 0xF3, 80, 0xF3, 100 };
            int k, id = -1;
            for (k = 0; k < 6; k++) {
                chip_cmd(0xD4);
                chip_data(knock[k]);
                if (aux_byte() != 0xFA)
                    break;
            }
            if (k == 6) {
                chip_cmd(0xD4);
                chip_data(0xF2);
                if (aux_byte() == 0xFA)
                    id = aux_byte();
                for (k = 6; k < 8; k++) {
                    chip_cmd(0xD4);
                    chip_data(knock[k]);
                    aux_byte();
                }
            }
            aux_wheel = id >= 3;
            aux_dev = k > 0;                    /* (it took the knock's first command: a device is there) */
            kprintf("GLOS-KBC mouse id=%d wheel=%d\n", id, aux_wheel);
        }
        if (cmd & 0x20)
            chip_cmd(0xA7);                     /* off, as it was */
        chip_byte = 0x100;                      /* (whatever those did to the byte: written again below) */
        write_cmd_byte();
    }
    if (aux_on) {
        int a;
        chip_cmd(0xD4);
        chip_data(0xF2);
        a = aux_byte();
        aux_dev = a == 0xFA;                    /* (a mouse answered; FEh or nothing: the port on with none, as
                                                   p4cuda's BIOS leaves its command byte, 47h, 2026-12-11) */
        if (a == 0xFA)
            aux_wheel = aux_byte() >= 3;
        /* ... and whether the mouse reports at all: a driver that was
           unloaded again (CuteMouse's /U) leaves the port and IRQ 12 on and
           the mouse quiet. Its status says (E9h: bit 5 of the first byte). */
        chip_cmd(0xD4);
        chip_data(0xE9);
        if (aux_byte() == 0xFA) {
            int st = aux_byte();
            aux_byte();
            aux_byte();
            if (st >= 0)
                aux_on = (st & 0x20) != 0;
        }
    }
}

u8 vkbc_cmd(void) { return cmd; }

/* After a kill: a byte the killed program never read (its handler took the
   IRQ without reading 60h, as PICREMAP's does) is raised again for the
   handler that is back in charge; otherwise nothing more would come. */
void vkbc_restore(u8 c)
{
    cmd = c;
    pending = 0;
    replies = 0;
    write_cmd_byte();
    if (obf)
        raise(out_aux);
    refill();
}

/* The lock keys' lights as a kill has put the BIOS's flags back (session.c), set here at once and the BIOS told
   they are (0040:0097's bits 0-2; its "update under way" and "error" bits cleared). Left to the BIOS, its INT 09h
   sends the LED command at the next key, which after the kill hotkey is the first of its keys let go, with the
   others on their way: the keyboard drops what it is sending for a command, and a release lost its F0h, so Alt
   let go came as Alt pressed (the 8042's translation of 11h alone: 38h). The BIOS kept Alt down, and the N typed
   next was Alt+N, which nothing answered (N7's sess-kill on the 486DX2, every run, 2026-11-29; the made-up ACKs
   of 2026-11-11 were the same command). Now the hotkey's keys are still held and nothing is on its way. Not in
   direct mode (the chip is the program's), nor when the lights already are as they should be. */
void vkbc_leds(u8 l)
{
    u32 f;
    l &= 7;
    if (vm.direct || (vm_rd8(0x497) & 0xC7) == l)
        return;
    f = irq_save();
    vm_wr8(0x497, (u8)((vm_rd8(0x497) & ~0xC7) | l));
    drain();
    trace('l', l, 0);
    chip_data(0xED);
    chip_data(l);
    kbd_acks += 2;
    irq_restore(f);
}

/* Back to real mode: bytes still queued are dropped, and the chip is left
   empty. A byte left in it would hold IRQ 1 high, and the PIC, initialised
   again, waits for a rising edge that would never come. */
void vkbc_leave(void)
{
    /* The mouse's answer to the desktop's last word to it (stop reporting): taken here, not left for real mode
       to find in the chip. */
    while (desk_acks && aux_byte() >= 0)
        desk_acks--;
    desk_acks = 0;
    drain();
    qh = qt;
    obf = 0;
    chip_cmd(0x60);
    chip_data(cmd);
    drain();
    qh = qt;
}
