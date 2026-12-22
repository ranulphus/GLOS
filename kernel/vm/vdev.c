/* The system VM's trapped ports (supervisor.md §10) other than the 8042:
 *   20h/21h, A0h/A1h   the virtual PIC (vpic.c); the physical IMR follows it
 *   70h/71h            the RTC: a virtual index and NMI bit, virtual registers
 *                      A, B and C; the time and CMOS bytes from the chip
 *   92h                A20 (virtual) and the fast reset (a reset request)
 *   201h               the game port, while a joystick source is on (vjoy.c)
 *   CF8h-CFFh          PCI mechanism 1 with a shadow address latch; CF9h's
 *                      reset bit is a reset request
 * Wider accesses to byte devices are split into bytes. Each kernel tick also
 * drives the virtual RTC's flags, the 8042's queue, INT 15h's waits and the
 * vif-stuck watchdog. */
#include "agent.h"
#include "app.h"
#include "cache.h"
#include "dev.h"
#include "display.h"
#include "dpmi.h"
#include "io.h"
#include "joy.h"
#include "pmc.h"
#include "gdbprog.h"
#include "kprintf.h"
#include "midi.h"
#include "mixer.h"
#include "pci.h"
#include "session.h"
#include "timer.h"
#include "uart.h"
#include "vm.h"
#include "vsbdev.h"
#include "ndm.h"

static struct { u16 base, len; u8 said; } hidden[16];  /* (a NIC, cable ports, UHCI controllers, an MPU-401...) */
static int nhidden;

/* COM1's data port, trapped: whether a program is part-way through a line,
   so the kernel's lines wait for it (lib/kprintf.c). A PC with no UART at 3F8h
   (bench F: its line control register reads FFh) has COM1's line control kept
   here (3FBh trapped too), so that a program's divisor writes are still told
   from its characters, and its lines still reach the log. */
static u8 com1_mid;
static u32 com1_since;
static u8 com1_none, com1_lcr;

static u8 com1_setup;                   /* (#90) a program has written COM1's FIFO or line control and not yet a
                                           character: the log holds still until it does (or 100 ticks pass) */

static int com1_hold(void) { return com1_mid || com1_setup; }

/* (#90, 2026-12-14) A program's write to COM1's FIFO control (3FAh) or line control (3FBh) waits until the UART has
   sent all it holds (LSR bit 6, TEMT): the kernel's log goes to its FIFO 16 characters at a time without waiting
   (kprintf_pump_nowait), and a FIFO reset (SERSAY's FCR C7h) dropped what was still in it, a rate change (its DLAB
   and divisor) garbled it - Loop A's HX-DONE then landed mid-line and the run never ended (the gate's sess cases).
   Bounded as serial_putc is. */
static void com1_settle(void)
{
    u32 n = 0;
    u8 lsr;
    while (!((lsr = inb(0x3FD)) & 0x40) && lsr != 0xFF && ++n < 1000000) ;
}

/* (#90) Before a program's FIFO or line control write: what the log has in COM1 sent first (com1_settle), and from
   then on the log holds (com1_hold) until the program writes its first character - SERSAY sets the rate, then the
   format (DLAB off: the trap's exit would pump the log into the FIFO again), then resets the FIFO, then writes; its
   first character flushes the kernel's lines ahead of its own (com1_out), as ever. */
static void com1_ctl(u16 port, u8 v)
{
    com1_settle();
    if (!com1_setup)
        com1_since = timer_ticks();
    com1_setup = 1;
    outb(port, v);
}

static void com1_out(u8 v)
{
    if (uart_is_open(0x3F8))                    /* (the cable link's: nothing of a program's goes into it) */
        return;
    if (!((com1_none ? com1_lcr : inb(0x3FB)) & 0x80)) {      /* not the divisor latch: a character */
        com1_setup = 0;                         /* (#90: its set-up done; the log's lines go first, just below) */
        if (!com1_mid)
            kprintf_flush(1);                   /* the kernel's lines made before this one go before it */
        if (!com1_mid && v != '\n')
            com1_since = timer_ticks();
        com1_mid = v != '\n';
        klog_put((const char *)&v, 1);
    }
    if (!com1_none) {
        u32 spin = 0;
        u8 lsr;
        while (!((lsr = inb(0x3FD)) & 0x20) && lsr != 0xFF && ++spin < 100000) ;
        outb(0x3F8, v);                         /* (#90's gate: after THRE - the trap exits' pump may have left 16 of
                                                   the log's characters in the FIFO, and one more on top was lost:
                                                   ndual-bf6's "LOS-CONSOLE", DOS's console on COM1 beside it) */
    }
    if (!com1_mid)
        kprintf_flush(0);
}

void vdev_hide(u16 base, u16 len)
{
    u32 p;
    if (nhidden == ARRAY_SIZE(hidden)) {        /* (the VM keeps reaching them: worse, but no reason to stop GLOS) */
        kprintf("GLOS-WARN vdev-hide-full port=%x len=%u: a session still reaches it\n", base, len);
        return;
    }
    hidden[nhidden].base = base;
    hidden[nhidden].said = 0;
    hidden[nhidden++].len = len;
    for (p = base; p < (u32)base + len; p++)
        cpu_io_trap(p, 1);
}

/* ... and the VM's again (a serial port whose cable link has ended). COM1's data port stays trapped: what a
   program writes there is the log's (com1_out). */
void vdev_unhide(u16 base)
{
    u32 p;
    int i;
    for (i = 0; i < nhidden; i++)
        if (hidden[i].base == base) {
            for (p = base; p < (u32)base + hidden[i].len; p++)
                if (p != 0x3F8)
                    cpu_io_trap(p, 0);
            hidden[i] = hidden[--nhidden];
            return;
        }
}

/* A port of a device GLOS's drivers own. The first write a session makes to each range is logged (a program
   probing for a card GLOS drives: the P3's MPU-401, 2026-11-26). */
static int is_hidden(u16 port)
{
    int i;
    for (i = 0; i < nhidden; i++)
        if (port >= hidden[i].base && port < hidden[i].base + hidden[i].len)
            return i + 1;
    return 0;
}

static int hidden_write(u16 port, u8 v)
{
    int i = is_hidden(port);
    if (i && !hidden[i - 1].said++)
        kprintf("GLOS-DEV hidden-port-write port=%x val=%02x: GLOS's driver's, dropped\n", port, v);
    return i;
}

void vdev_init(void)
{
    vm.rtc_a = timer_found_a();
    vm.rtc_b = timer_found_b();
    vm.rtc_c = 0;
    vm.rtc_index = 0x0D;
    cpu_io_trap(0x3F8, 1);
    com1_none = inb(0x3FB) == 0xFF && inb(0x3FD) == 0xFF;     /* (no UART there: nothing answers) */
    com1_lcr = 0x03;
    cpu_io_trap(0x3FB, 1);                      /* (#90: a program's line control waits for the log's bytes to
                                                   leave first, and holds it until its own first character:
                                                   com1_ctl. Not 3FAh: an interrupt handler reads IIR there on
                                                   every interrupt; set-up writes LCR before FCR) */
    if (com1_none)
        kprintf("GLOS-SERIAL com1 none: programs' COM1 lines kept in the log alone\n");
    kprintf_hold = com1_hold;
    outb(0x43, 0x34);                           /* PIT channel 0: mode 2, count FFFFh (§8.2) */
    outb(0x40, 0xFF);
    outb(0x40, 0xFF);
    timer_set_hook(vdev_tick);
}

void vdev_leave(void)
{
    kprintf_hold = NULL;
    kprintf_flush(1);
    cpu_io_trap(0x3F8, 0);
    cpu_io_trap(0x3FB, 0);
    timer_set_hook(NULL);
    timer_stop_to(vm.rtc_a, vm.rtc_b);          /* the chip as the program set it */
    outb(0x43, 0x36);                           /* PIT channel 0 as the BIOS sets it at POST: */
    outb(0x40, 0x00);                           /* mode 3, count 0 (supervisor.md §2) */
    outb(0x40, 0x00);
}

/* ---- RTC */

static u8 rtc_in(void)
{
    u8 v;
    switch (vm.rtc_index) {
    case 0x0A:
        return (u8)((rtc_read(0x0A) & 0x80) | (vm.rtc_a & 0x7F));   /* UIP from the chip */
    case 0x0B:
        return vm.rtc_b;
    case 0x0C:
        v = vm.rtc_c;
        vm.rtc_c = 0;
        return v;
    default:
        return rtc_read(vm.rtc_index);
    }
}

static void rtc_out(u8 v)
{
    switch (vm.rtc_index) {
    case 0x0A:
        vm.rtc_a = (u8)(v & 0x7F);
        vm.rtc_acc = 0;
        return;
    case 0x0B:
        vm.rtc_b = v;
        timer_write_b(v);
        return;
    case 0x0C:
    case 0x0D:
        return;
    default:
        rtc_write(vm.rtc_index, v);
    }
}

/* ---- PCI */

static u32 pci_in(u16 port, int w)
{
    if (port == 0xCF8 && w == 4)
        return vm.pci_addr;
    if (port == 0xCF9 && w == 1)
        return vm.cf9;
    if (port >= 0xCFC) {
        if (!(vm.pci_addr & 0x80000000u) || pci_owned_addr(vm.pci_addr))
            return w == 4 ? 0xFFFFFFFFu : w == 2 ? 0xFFFFu : 0xFFu;   /* nothing, or GLOS's card */
        outl(0xCF8, vm.pci_addr);
    }
    return w == 4 ? inl(port) : w == 2 ? inw(port) : inb(port);
}

static void pci_out(u16 port, u32 v, int w)
{
    if (port == 0xCF8 && w == 4) {
        vm.pci_addr = v;
        return;
    }
    if (port == 0xCF9 && w == 1) {
        vm.cf9 = (u8)(v & ~4u);
        if (v & 4)
            vm_reset_req("cf9");
        return;
    }
    if (port >= 0xCFC) {
        if (!(vm.pci_addr & 0x80000000u) || pci_owned_addr(vm.pci_addr))
            return;
        if (ndm_agp_sysvm(vm.pci_addr, port, v, w))
            return;                             /* (W1b: an AGP command, the bridge's or the card's: recorded) */
        dev_dos_wrote(vm.pci_addr);             /* (a quiet device DOS writes to is DOS's again: drv/dev.c) */
        outl(0xCF8, vm.pci_addr);
    }
    if (w == 4)
        outl(port, v);
    else if (w == 2)
        outw(port, (u16)v);
    else
        outb(port, (u8)v);
    if (port >= 0xCFC)
        dev_dos_wrote_done(vm.pci_addr);        /* (D4: Interrupt Disable given back after DOS's own write) */
}

/* ---- byte devices */

static u8 dev_inb(u16 port)
{
    u8 v;
    switch (port) {
    case 0x20: case 0x21: case 0xA0: case 0xA1:
        v = vpic_read(&vm.pic, port);
        vm_sync_mask();                         /* a poll acknowledges */
        return v;
    case 0x60: case 0x64:
        return vkbc_in(port);
    case 0x70:
        return (u8)(vm.rtc_index | vm.rtc_nmi);
    case 0x71:
        return rtc_in();
    case 0x92:
        return (u8)((inb(0x92) & ~3u) | (vm.a20 << 1));
    case 0x201:                                 /* the game port: GLOS's while a joystick source is on (vjoy.c) */
        return joy_virtual() ? joy_in() : inb(0x201);
    case 0x3FB:
        return is_hidden(port) ? 0xFF : com1_none ? com1_lcr : inb(0x3FB);
    default:
        if (vsbdev_port(port))                  /* the virtual Sound Blaster's, and the DMA controllers' under it */
            return vsbdev_in(port);
        if (port >= 0x388 && port <= 0x38B && midi_soft_on())
            return midi_soft_in(port - 0x388u); /* (SF3: no FM chip, soft FM's: midi.c) */
        return is_hidden(port) ? 0xFF : inb(port);
    }
}

static void dev_outb(u16 port, u8 v)
{
    switch (port) {
    case 0x20: case 0x21: case 0xA0: case 0xA1: {
        u16 was = vm.pic.inflight;
        vpic_write(&vm.pic, port, v);
        if (was & ~vm.pic.inflight)
            vm_lines_ended((u16)(was & ~vm.pic.inflight));     /* (D4: a line DOS ends that stays up) */
        vm_sync_mask();
        return;
    }
    case 0x60: case 0x64:
        vkbc_out(port, v);
        return;
    case 0x70:
        vm.rtc_index = v & 0x7F;
        vm.rtc_nmi = v & 0x80;
        return;
    case 0x71:
        rtc_out(v);
        return;
    case 0x92:
        if (v & 1)
            vm_reset_req("port92");
        vm_set_a20((v >> 1) & 1);
        return;
    case 0x3F8:
        com1_out(v);
        return;
    case 0x3FB:
        if (is_hidden(port))
            return;
        if (com1_none)
            com1_lcr = v;
        else
            com1_ctl(0x3FB, v);                 /* (#90: the log's bytes out before a rate or format change, and
                                                   held through the FIFO reset that follows: SERSAY's FCR C7h) */
        return;
    case 0x201:
        if (joy_virtual())
            joy_out();
        else
            outb(0x201, v);
        return;
    default:
        if (vsbdev_port(port)) {
            vsbdev_out(port, v);
            return;
        }
        if (port >= 0x388 && port <= 0x38B && midi_soft_on()) {
            midi_soft_out(port - 0x388u, v);    /* (SF3: no FM chip, soft FM's: midi.c) */
            return;
        }
        cache_port_out(port, v);                /* an IDE command the disk cache must see (when it watches) */
        if (!hidden_write(port, v))
            outb(port, v);
    }
}

const struct trapframe *vdev_from;      /* the frame of the instruction that made the port access under way (for
                                           the log's "wants-screen": who touched the VGA) */

u32 vdev_in(u16 port, int width)
{
    u32 v = 0;
    int i;
    if (port >= 0xCF8 && port <= 0xCFF)
        return pci_in(port, width);
    display_vga_port(port);                     /* (a console job's program at the VGA: full-screen first, M9) */
    for (i = 0; i < width; i++)
        v |= (u32)dev_inb((u16)(port + i)) << (8 * i);
    return v;
}

void vdev_out(u16 port, u32 val, int width)
{
    int i;
    if (port >= 0xCF8 && port <= 0xCFF) {
        pci_out(port, val, width);
        return;
    }
    display_vga_port(port);                     /* (a console job's program at the VGA: full-screen first, M9) */
    for (i = 0; i < width; i++)
        dev_outb((u16)(port + i), (u8)(val >> (8 * i)));
}

/* ---- every kernel tick (1024 Hz) */

/* The virtual RTC's periodic flag at the rate in its register A (at most
   once per tick), AF and UF from the chip's register C; IRQ 8 when IRQF
   rises, as the chip holds its line until C is read. */
static void rtc_tick(u8 c)
{
    u8 rs = vm.rtc_a & 0x0F, flags = c & 0x30, before = vm.rtc_c;
    if (rs) {
        vm.rtc_acc += rs <= 2 ? (rs == 1 ? 256u : 128u) : (32768u >> (rs - 1));
        if (vm.rtc_acc >= 1024) {
            vm.rtc_acc = vm.rtc_acc >= 2048 ? 0 : vm.rtc_acc - 1024;
            flags |= 0x40;
        }
    }
    if (!flags)
        return;
    vm.rtc_c |= flags;
    if ((vm.rtc_c & vm.rtc_b & 0x70) && !(before & 0x80)) {
        vm.rtc_c |= 0x80;
        vpic_raise(&vm.pic, 8);
        vm_kick();
    }
}

/* An IRQ waiting longer than 50 ms behind a cleared virtual IF: 50 of the timer's interrupts that came while it
   waited, counted one by one. (Not the tick counter's difference: the counter jumps when the clock catches up
   on ticks it missed, with interrupts held off by the kernel itself or a PIT a program set, and a program that
   had its interrupts off for a moment was then charged the whole jump: sess-direct-486dx2, three gates in four
   on devserver, 2026-11-14 and 15.) */
static void watchdog(struct trapframe *tf, u32 now)
{
    if (vm.thread->vif || !vpic_pending(&vm.pic) || vm.direct || gdbp_stopped() || vm.bios_slow
        || vm.lock_wait) {                      /* (direct mode: the real IF, the program's own; glos gdb holds a
                                                   stopped one; the BIOS's DDC for GLOS; the VM thread waiting in
                                                   the kernel for a lock another thread holds (a DOS call on a
                                                   volume DEFRAG's run or CHKDSK /F has: kmutex.c), not a
                                                   program's own stretch: real DOS has its interrupts on there) */
        vm.stuck_since = 0;
        vm.stuck_n = 0;
        vm.stuck_warned = 0;
        return;
    }
    /* Its code is in a stretch it has its interrupts off for, and one waits. If another thread has the CPU
       meanwhile (the composer drawing a whole screen after a session, an app back from its pause), the VM
       thread goes first, as for an interrupt raised while it is ready (vm_kick): the stretch is short, and
       DOS's interrupt waits for nobody else's turn. For these 50 ms only; a program that keeps them off
       longer gets its share and no more, and the warning. */
    if (!vm.stuck_since) {
        /* Where it began, for the warning, and for the learning below: the frame the tick interrupted when that
           was the VM thread's own code, else the VM thread's last. A stretch that began in V86 code a DPMI client
           called into (a card's video BIOS by 0300h: the X1650's mode 3 at DOS-GL's exit, athlon64, 2026-12-11)
           was charged to the client's protected-mode code it returned to, where the warning named the bytes
           after its INT 31h. */
        const struct trapframe *b = current == vm.thread && ((tf->eflags & FL_VM) || (tf->cs & 3) == 3)
                                    ? tf : vm_frame();
        vm.stuck_since = now | 1;               /* (which may be the tick after this one) */
        vm.stuck_n = 0;
        vm.stuck_v86 = (b->eflags & FL_VM) != 0;
        vm.stuck_rm = rm_nesting_vm() > 0;     /* (the VM thread inside a real-mode call: vm_frame() is then the
                                                   client's own frame, its INT 31h's, not the nested code's) */
        vm.stuck_cs = (u16)b->cs;
        vm.stuck_ip = b->eip;
        sched_front(vm.thread);
        return;
    }
    if (++vm.stuck_n <= 51) {
        sched_front(vm.thread);
        return;
    }
    if (!vm.stuck_warned) {
        struct trapframe *f = vm_frame();       /* the same frame as tf when the tick hit V86 code */
        (void)tf;
        vm.stuck_warned = 1;
        if ((vm.stuck_v86 && vm.stuck_cs >= 0xC000 && vm.stuck_cs < 0xC800)
            || ((f->eflags & FL_VM) && (f->cs & 0xFFFF) >= 0xC000 && (f->cs & 0xFFFF) < 0xC800)
            || display_bios_call()) {               /* (12-22: GLOS's own mode set, begun in its stub: the P3's SiS) */
            /* (2026-12-18, bench E's Permedia 2: every return to text) The video BIOS's own code, its interrupts off
               for a mode set it makes: its way, not a program stuck. Said, not warned of (the sessions' checks take
               any GLOS-WARN for a fault); a video BIOS that never comes back still shows here. */
            kprintf("GLOS-VM ints-off in the video BIOS began=%s%04x:%08x at=%04x:%08x\n", vm.stuck_v86 ? "v86 " : "pm ",
                    vm.stuck_cs, vm.stuck_ip, f->cs & 0xFFFF, f->eip);
            return;
        }
        if (f->eflags & FL_VM) {
            kprintf("GLOS-WARN vif-stuck at=%04x:%04x%s state=%u lockw=%u work=%u\n", f->cs, f->eip & 0xFFFF,
                    vm.waiting ? " hlt" : "", vm.thread->state, vm.lock_wait, vm_work_running());
            if ((f->cs & 0xFFFF) >= 0xF000)     /* in the BIOS: as a rule it waits for the keyboard */
                vkbc_trace();
        } else {                                /* (2026-12-09) a protected-mode program's: its whole EIP (the
                                                   low 16 bits alone named nothing in DOS/4GW's flat code, Duke
                                                   v1.5's 0237:ddc6), and its next bytes when its space is the
                                                   one loaded (the VM thread's turn), for what it loops on */
            u8 b[8];
            u32 lin;
            int have = current == vm.thread && sel_lin((u16)f->cs, f->eip, sizeof b, &lin) == 0
                       && ucopy(b, (const void *)lin, sizeof b) == 0;
            if (current == vm.thread && !vm.stuck_rm && rm_nesting_vm() == 0)
                session_vif_stuck();            /* (direct mode learned for it: session.c, the owner's choice; not
                                                   when the stretch began in real-mode code it called: a BIOS's or
                                                   DOS's, not its own, and direct mode wouldn't shorten it) */
            kprintf("GLOS-WARN vif-stuck began=%s%04x:%08x%s\n", vm.stuck_v86 ? "v86 " : "pm ", vm.stuck_cs,
                    vm.stuck_ip, vm.stuck_rm || rm_nesting_vm() ? " in a real-mode call: not learned" : "");
            kprintf("GLOS-WARN vif-stuck at=%04x:%08x pm=1 state=%u lockw=%u work=%u bytes=%s%02x %02x %02x %02x"
                    " %02x %02x %02x %02x\n", f->cs & 0xFFFF, f->eip, vm.thread->state, vm.lock_wait,
                    vm_work_running(), have ? "" : "?", have ? b[0] : 0, have ? b[1] : 0, have ? b[2] : 0,
                    have ? b[3] : 0, have ? b[4] : 0, have ? b[5] : 0, have ? b[6] : 0, have ? b[7] : 0);
        }
    }
}

void vdev_tick(struct trapframe *tf, u8 c)
{
    u32 now = timer_ticks();
    PROF(PS_RTC, rtc_tick(c));
    PROF(PS_VKBC, vkbc_tick());
    PROF(PS_INT15, vm_int15_tick(now));
    PROF(PS_JOY, joy_tick(now));
    PROF(PS_AGENT, agent_vm_tick(now));
    PROF(PS_MIDI, midi_tick());
    PROF(PS_MIXER, mixer_tick());
    PROF(PS_LINES, vm_lines_tick());            /* (a line shared with DOS: its guards, v86.c) */
    PROF(PS_APP, app_tick());
    if (vm.waiting && ((vm.wait_deadline && (s32)(now - vm.wait_deadline) >= 0) || vm_work_due()))
        PROF(PS_KICK, vm_kick());
    if ((com1_mid || com1_setup) && now - com1_since > 100) {  /* a line that never ends, a set-up that never
        com1_mid = com1_setup = 0;                                     writes (#90): ours anyway */
        kprintf_flush(1);
    }
    PROF(PS_WDOG, watchdog(tf, now));
}
