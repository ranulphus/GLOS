/* The system VM's monitor (supervisor.md §9). The loader comes back from
 * pm_enter in virtual-8086 mode at IOPL 0, and from then on the kernel runs
 * only in traps from it:
 *   #GP     CLI, STI, PUSHF, POPF, INT n, IRET, HLT and I/O to trapped ports,
 *           emulated against the virtual interrupt flag and the virtual devices;
 *   #UD     ARPL: the loader's calls (glos_call) and its XMS entry point;
 *           otherwise reflected as INT 06h, like the other exceptions a
 *           real-mode CPU raises;
 *   IRQs    the physical line is masked and passed to the virtual PIC, and
 *           unmasked when the program's EOI ends it there.
 * Before every IRET to V86 mode, vm_return() delivers the highest pending
 * virtual IRQ when the virtual IF allows, and carries out a kill. The VM is
 * a thread (core/sched.c): its V86 frame always sits at the top of its
 * stack, and its waits (HLT, INT 15h 86h) block it until vm_kick(). */
#include "glos/bootinfo.h"
#include "agent.h"
#include "app.h"
#include "bdisk.h"
#include "cache.h"
#include "cmdcom.h"
#include "dev.h"
#include "display.h"
#include "dos.h"
#include "dpmi.h"
#include "slip.h"
#include "session.h"
#include "io.h"
#include "kcfg.h"
#include "lcon.h"
#include "kprintf.h"
#include "power.h"
#include "mgadisp.h"
#include "mixer.h"
#include "mm.h"
#include "nic.h"
#include "usb.h"
#include "pci.h"
#include "sched.h"
#include "shot.h"
#include "timer.h"
#include "umapage.h"
#include "v86dec.h"
#include "ndm.h"
#include "ndscreen.h"
#include "vm.h"
#include "../drv/ide.h"
#include "vdos.h"
#include "vsbdev.h"
#include "../drv/pcicard.h"

/* The kernel's lines: keyboard, cascade, clock, AUX, and any it claims later
   (the network card); kernel_masked holds those a driver has masked. */
static u16 kernel_lines = (1u << 1) | (1u << 2) | (1u << 8) | (1u << 12);
static u16 kernel_masked;
static u16 dos_lines, storm_lines;             /* (step D2: lines a DOS device shares; lines a storm masked: below) */
static u16 deaf_lines;                          /* (D4: DOS's own lines masked for good, nobody serving them: below) */
static u16 level_lines, up_lines;               /* (D4: the ELCR's level lines; those up when DOS last ended them) */
static u8 level_read;
static u32 still_n[16], still_since[16];
static u16 held_lines, held_tried;              /* (D4: masked while DOS has them masked; held long and quieting tried) */
static u32 held_since[16];
static u32 claimed_n[16], passed_n[16];         /* (D4, glos irq: interrupts GLOS's drivers claimed; those given DOS) */
static u32 passed_at[16];                       /* (2026-12-24, glos irq: the tick the last was given DOS) */

struct vm vm;
static struct trapframe start_frame;
static u32 reset_reqs;

extern void vm_enter(struct trapframe *tf) __attribute__((noreturn));

/* ---- the V86 stack (16-bit SP, wrapping within SS) */

static void push16(struct trapframe *tf, u32 v)
{
    u32 sp = (tf->esp - 2) & 0xFFFF;
    vm_wr8(vm_lin(tf->ss, sp), (u8)v);
    vm_wr8(vm_lin(tf->ss, sp + 1), (u8)(v >> 8));
    SET16(tf->esp, sp);
}

static void push32(struct trapframe *tf, u32 v)
{
    push16(tf, v >> 16);
    push16(tf, v);
}

static u32 pop16(struct trapframe *tf)
{
    u32 sp = tf->esp & 0xFFFF;
    u32 v = vm_rd8(vm_lin(tf->ss, sp)) | ((u32)vm_rd8(vm_lin(tf->ss, sp + 1)) << 8);
    SET16(tf->esp, sp + 2);
    return v;
}

static u32 pop32(struct trapframe *tf)
{
    u32 lo = pop16(tf);
    return lo | (pop16(tf) << 16);
}

/* ---- FLAGS as the program sees them: the real arithmetic flags, TF, AC and
   ID; the virtual IF; NT as last written; IOPL 3, as VME's PUSHF shows it
   (and an IOPL-3 host's real mode), so V86 code sees the same FLAGS on every
   profile (HDPMI's I3103022 on the 486DX2, M4c). CPU detection still finds a
   386 or later: bits 12-14 neither all clear nor all set after a POPF of 0.
   VM, IF and IOPL 0 stay real.
   ID only where the CPU has CPUID (the loader found it toggling): 86Box's
   IRET to V86 mode loads EFLAGS unmasked, so a 486DX2 there "kept" an ID a
   POPFD had set, and lDebugX's probe then ran CPUID into #UD (M4c). */

static u32 flags_wide(void)
{
    return FL_ARITH | FL_TF | FL_AC | (vm.bi->cpuid_edx ? FL_ID : 0);
}

static u32 flags_image(const struct trapframe *tf)
{
    return (tf->eflags & flags_wide()) | (current->vif ? FL_IF : 0) | (vm.vflags_hi & FL_NT) | FL_IOPL3 | 2;
}

static void flags_apply(struct trapframe *tf, u32 f, int wide)
{
    u32 keep = wide ? flags_wide() : (FL_ARITH | FL_TF);
    tf->eflags = (tf->eflags & ~keep) | (f & keep);
    current->vif = (f & FL_IF) != 0;
    vm.vflags_hi = f & FL_NT;
}

/* ---- interrupts */

void vm_int(struct trapframe *tf, u8 n, u32 ret_ip)
{
    u32 v = vm_rd32(n * 4u);
    push16(tf, flags_image(tf));
    push16(tf, tf->cs);
    push16(tf, ret_ip);
    current->vif = 0;
    tf->eflags &= ~(FL_TF | FL_AC);
    tf->cs = v >> 16;
    tf->eip = v & 0xFFFF;
}

/* ---- work posted to the VM thread (vm.h): a piece at a time in each of two slots, the second for work that may run
   inside a call the VM thread is in (inline_ok: a native machine's disk work, which that thread may be waiting
   behind for a volume's lock: N6a). Kept apart, the one never waits behind the other (a capture posted, the VM
   thread in a call: the machine's work would have had no slot). One slot's work never runs inside the other's
   (its real-mode calls return to user mode, where vm_work_turn is): only inside a call's lock wait. */

static struct vm_work *volatile slots[2];

static int slot_of(const struct vm_work *w) { return w->inline_ok ? 1 : 0; }

int vm_post(struct vm_work *w)
{
    u32 f = irq_save();
    int s = slot_of(w);
    if (slots[s]) {
        irq_restore(f);
        return -1;
    }
    w->posted = timer_ticks();
    w->state = VW_POSTED;
    slots[s] = w;
    vm_kick();                                  /* (halted: it goes round to its return; in a lock's wait: kmutex.c) */
    irq_restore(f);
    return 0;
}

int vm_unpost(struct vm_work *w)
{
    u32 f = irq_save();
    int s = slot_of(w), got = slots[s] == w && w->state == VW_POSTED;
    if (got) {
        slots[s] = 0;
        w->state = VW_IDLE;
    }
    irq_restore(f);
    return got;
}

/* Work runs where the VM's code could take an interrupt: its IF on and no level in service (not inside a handler
   before its EOI, which would hold back the IRQs the work's own BIOS calls wait for: vpic_hold), or once it has
   waited its patience; never inside an INT 13h the disk cache makes (§17.2). */
static int due(const struct vm_work *w)
{
    return w && w->state == VW_POSTED
           && ((vm.thread->vif && !vpic_isr(&vm.pic)) || timer_ticks() - w->posted >= w->patience)
           && !cache_busy();
}

int vm_work_due(void) { return due(slots[0]) || due(slots[1]); }

int vm_work_running(void)
{
    return (slots[0] && slots[0]->state == VW_RUNNING) || (slots[1] && slots[1]->state == VW_RUNNING);
}

/* Slot s's work, if it is posted: run (tf 0 inside a call). 1 if it ran. */
static int run_slot(int s, struct trapframe *tf)
{
    u32 f = irq_save();
    struct vm_work *w = slots[s];
    struct vpic_held h;
    int held, again;

    if (!w || w->state != VW_POSTED) {
        irq_restore(f);
        return 0;
    }
    w->state = VW_RUNNING;                      /* (its real-mode calls return to user mode too) */
    held = vpic_hold(&vm.pic, &h);              /* (inside a handler before its EOI: past patience, or a lock's wait) */
    if (held)
        vm_sync_mask();
    irq_restore(f);
    again = w->fn(w, tf);
    f = irq_save();
    if (held) {
        vpic_unhold(&vm.pic, &h);
        vm_sync_mask();
    }
    if (again) {
        w->state = VW_POSTED;                   /* (not done: again later) */
        irq_restore(f);
        return 1;
    }
    slots[s] = 0;
    w->state = VW_DONE;
    if (w->done)
        w->done();
    irq_restore(f);
    return 1;
}

void vm_work_turn(struct trapframe *tf)
{
    int s;
    if (vm_work_running())                      /* (a return from inside a piece's own real-mode call) */
        return;
    for (s = 0; s < 2; s++)
        if (due(slots[s]))
            run_slot(s, tf);
}

int vm_work_inline(void)
{
    if (current != vm.thread || cache_busy())
        return 0;
    return run_slot(1, 0);
}

/* The VM thread waits, interrupts off, until an IRQ it can take, a kill,
   posted work or the tick `until` (0: no deadline). Other threads run
   meanwhile. */
void vm_idle(u32 until)
{
    vm.wait_deadline = until;
    vm.waiting = 1;
    while (!vm.kill_req && !(current->vif && vpic_pending(&vm.pic)) && !vm_work_due()
           && !(until && (s32)(timer_ticks() - until) >= 0)
           && !(vm.idle_agent && ((vm.notice_due && vm_idle_headless()) || vm.reboot_req))
           && !(vm.idle_agent && (agent_vm_wake_pending() || app_vm_pending() || display_vm_pending()
                                  || bdisk_vm_pending() || nds_vm_pending()))
           && !(vm.idle_cmd && cmdcom_pending()))
        thread_block(&vm.waitq);
    vm.waiting = 0;
    vm.wait_deadline = 0;
}

/* Something the VM may be waiting for happened (an IRQ raised, a kill, a
   deadline): wake it, and it takes the CPU from bulk work and from apps
   (a front thread, core/sched.c). */
/* (2026-12-20, gate15's native-1: GLOS-PANIC why=thread_wake-with-interrupts-on thread=ndos) From any context: its
   own interrupts off around the wake. A machine's thread serves its app's API calls with interrupts on (the system
   VM's apps' calls have them off), so a caller there that kicked without irq_save panicked: agent_app_type, a shared
   TERM in a desktop machine typing into the job in its window. */
void vm_kick(void)
{
    u32 f = irq_save();
    if (!thread_wake(&vm.waitq) && vm.thread)
        sched_front(vm.thread);
    irq_restore(f);
}

struct trapframe *vm_frame(void) { return (struct trapframe *)(vm.thread->stack_top - sizeof(struct trapframe)); }

/* ---- every entry from user mode, and every way out

   With VME the virtual IF lives in EFLAGS.VIF while V86 code runs: it is
   read at every trap from V86 mode and written back by vm_return(), with
   VIP set while an IRQ waits for it (so the STI or POPF that sets it traps).

   In a direct-mode session (supervisor.md §9.7) the program runs at IOPL 3:
   its CLI, STI, POPF and IRET act on the real IF, which is the virtual IF
   while it runs. It is read at every entry and written back on the way out
   (trap_exit). The program's protected-mode code also reaches the PIC and
   the RTC: at every entry GLOS takes a mask the program wrote into the
   virtual PIC and puts its own lines back, and puts the RTC's periodic
   interrupt back (checked at every 16th entry). The virtual PIC ends each
   IRQ it delivers at once, since the program's EOI goes to the real PIC
   (which GLOS ended when the IRQ came). */
static u32 direct_imr, direct_rtc;              /* what the session took back: for its end line */

void vm_user_entry(struct trapframe *tf)
{
    u16 m, phys, own;
    u8 a, b;
    if (!vm.direct || current != vm.thread) {   /* (an app's thread: never direct) */
        if (vm.vme && (tf->eflags & FL_VM))
            current->vif = (tf->eflags & FL_VIF) != 0;
        return;
    }
    current->vif = (tf->eflags & FL_IF) != 0;
    phys = (u16)(inb(0x21) | (inb(0xA1) << 8));
    if (phys != vm.phys_mask) {                 /* the program's (the kernel's lines and those in flight */
        own = (u16)(kernel_lines | vm.pic.inflight);    /* are GLOS's) */
        m = (u16)((vpic_imr(&vm.pic) & own) | (phys & ~own));
        vm.pic.p[0].imr = (u8)m;
        vm.pic.p[1].imr = (u8)(m >> 8);
        vm.phys_mask = phys;                    /* (what the chip holds: vm_sync_mask() puts GLOS's back) */
        vm_sync_mask();
        direct_imr++;
    }
    if (!(vm.direct_rtc++ & 15) && timer_reclaim(&a, &b)) {
        vm.rtc_a = a;                           /* what it wrote: its own (virtual) RTC */
        vm.rtc_b = b;
        direct_rtc++;
    }
}

void vm_user_exit(struct trapframe *tf)
{
    if (!(tf->eflags & FL_VM) && !(tf->cs & 3))
        return;
    if (vm.direct && current == vm.thread)
        tf->eflags = (tf->eflags & ~(FL_IF | FL_VIF | FL_VIP)) | FL_IOPL3 | (current->vif ? FL_IF : 0);
    else if (tf->eflags & FL_IOPL3)             /* a frame from a direct-mode session that has ended */
        tf->eflags = (tf->eflags & ~FL_IOPL3) | FL_IF;
}

/* A direct-mode session begins or ends (session.c). At the end the physical
   IMR is GLOS's again, and the RTC's rate and PIE. */
void vm_direct(int on)
{
    u8 a, b;
    if (on == vm.direct)
        return;
    if (on) {
        direct_imr = direct_rtc = 0;
        vm.direct_rtc = 0;
    } else {
        vm.phys_mask = (u16)(inb(0x21) | (inb(0xA1) << 8));
        if (timer_reclaim(&a, &b))
            direct_rtc++;
        kprintf("GLOS-SESSION direct-end imr=%u rtc=%u\n", direct_imr, direct_rtc);
    }
    vm.direct = (u8)on;
    kprintf_whole = (u8)on;                     /* (#90: its program writes COM1 unseen: the log's lines whole) */
    vm_int16_route();                           /* (#87: a direct session's INT 16h the BIOS's, redirected) */
    vm.pic.auto_eoi = (u8)on;
    cache_direct(on);                           /* (its protected-mode code reaches the IDE ports untrapped) */
    vkbc_direct(on);
    vm_sync_mask();
}

/* The PC's timer interrupt as the system VM has it, for app.c's note of an app whose timer has all but stopped:
   the interrupts taken so far, the VM's mask, the lines raised and not yet answered by the VM's program, what
   the chip is given, whether the VM would take one now, and where it is. */
u32 vm_phys0;
u32 vm_timer_state(char *buf, u32 max)
{
    struct trapframe *tf = vm_frame();
    return (u32)ksnprintf(buf, max, "phys0=%u vmimr=%04x inflight=%04x physmask=%04x vif=%u waiting=%u idle_agent=%u "
                          "at=%04x:%04x vm86=%u", vm_phys0, vpic_imr(&vm.pic), vm.pic.inflight, vm.phys_mask,
                          vm.thread->vif, vm.waiting, vm.idle_agent, (u32)tf->cs & 0xFFFF, (u32)tf->eip & 0xFFFF,
                          (tf->eflags & FL_VM) != 0);
}

void vm_sync_mask(void)
{
    u16 m;
    held_lines &= vpic_imr(&vm.pic);            /* (D4: DOS has opened it: no longer held) */
    held_tried &= held_lines;
    m = (u16)(((vpic_imr(&vm.pic) | vm.pic.inflight) & ~kernel_lines) | (kernel_masked & kernel_lines)
              | (dos_lines & kernel_lines & vm.pic.inflight) | (storm_lines & kernel_lines) | deaf_lines | held_lines);
    if (m != vm.phys_mask) {
        vm.phys_mask = m;
        pic_set_mask(m);
    }
}

int dev_line_heard(int irq) { return !(vpic_imr(&vm.pic) >> irq & 1); }

/* A line becomes the kernel's: the VM never sees it again (supervisor.md §10). */
/* A line becomes the kernel's: the VM never sees it again (supervisor.md §10). A second driver's claim of a line
   that has one (docs/devices.md, step D2: two PCI functions of GLOS's on one line, a network card and a sound
   chip, say) makes a chain: each handler is called at every interrupt of the line and looks at its own device,
   which every one of GLOS's does (the network's wakes its thread, which finds nothing if it was not its card's).
   With one driver on a line nothing differs from before: its handler is the line's. */
#define CHAIN 4
static void (*chain[16][CHAIN])(struct trapframe *);

/* Step D2's second half (2026-11-25): a line of GLOS's that a device DOS's drivers have shares too (a sound card's
   DOS TSR beside GLOS's network card, say). Every interrupt of it goes to GLOS's handlers and to the VM alike, as
   PCI drivers on a shared line must take it: each looks at its own device. The line stays masked until both have
   done: GLOS's handlers have returned (a driver that masks its line while its thread works keeps it so), and the
   VM's program has ended it on the virtual PIC (in flight until then). A VM that masks the line on its PIC (no
   handler of DOS's for it) is not given it. Two guards:
   - a storm (STORM interrupts in about a second: no device of the time makes that many) masks the line for good,
     and GLOS's handlers on it are called from the tick instead;
   - while the VM holds it in flight for STALL ticks (interrupts off, a program stopped), GLOS's handlers are
     called from the tick too, so that GLOS's own devices on it go on. */
#define STORM 20000
#define STALL 64
static u32 line_n[16], line_since, flight_since[16];

/* (bench H, 2026-12-01) This interrupt of the line was a device of GLOS's: its handler found its own device asking
   (vm_irq_mine). Not given to the VM then: a BIOS's disk handler takes any interrupt of its line for its transfer's
   end, and bench H's (its SATA on IRQ 10, with GLOS's network card and HD Audio) then gave back sectors it had not
   read yet, without an error: every volume mounted by its calls failed. */
static volatile u16 mine_lines;
void vm_irq_mine(int irq)
{
    if (irq >= 0 && irq < 16)
        mine_lines |= (u16)(1u << irq);
}

static void still(int irq);
static int line_up(int irq);

/* (D4) The VM's vector for the line, for the log. */
static void vector_of(int irq, u32 *seg, u32 *off)
{
    u32 v = irq < 8 ? 8u + (u32)irq : 0x70u + (u32)irq - 8;
    *seg = vm_rd16(v * 4 + 2), *off = vm_rd16(v * 4);
}

static void chained(struct trapframe *tf)
{
    u32 irq = (tf->vec - IRQ_BASE_MASTER) & 15, k;
    mine_lines &= (u16)~(1u << irq);
    for (k = 0; k < CHAIN && chain[irq][k]; k++)
        chain[irq][k](tf);
    if (mine_lines & (1u << irq)) {
        claimed_n[irq]++;
        up_lines &= (u16)~(1u << irq);          /* (D4: GLOS's device it was) */
        still_n[irq] = 0;
    } else if (dos_lines & (1u << irq)) {
        still((int)irq);
    }
    if (!(dos_lines & (1u << irq)) || (storm_lines & (1u << irq)) || (mine_lines & (1u << irq)))
        return;
    if (++line_n[irq] >= STORM) {
        if (dev_quiet_line((int)irq, line_up)) {
            line_n[irq] = 0;                    /* (D4: the storm's device of DOS's quieted, the line down again) */
            kprintf("GLOS-DEV line irq=%u down again: a storm's device quieted\n", irq);
            return;
        }
        storm_lines |= (u16)(1u << irq);
        kprintf("GLOS-WARN irq-storm irq=%u in=%u ticks: masked, its GLOS drivers polled\n", irq,
                timer_ticks() - line_since);
        vm_sync_mask();
        return;
    }
    if (!(vpic_imr(&vm.pic) >> irq & 1)) {      /* (DOS has it: its handler's turn) */
        if (!(vm.pic.inflight >> irq & 1))
            flight_since[irq] = timer_ticks();
        passed_n[irq]++;
        passed_at[irq] = timer_ticks();
        vpic_raise_hw(&vm.pic, irq);
        vm_sync_mask();
        vm_kick();
    } else {                                    /* (D4: DOS has it masked. Not passed, as before, but held masked
                                                   until DOS opens it again, GLOS's drivers on it called from the
                                                   tick: a level line a device of DOS's holds up otherwise fires
                                                   without end, a storm masking it for good, DOS's devices on it
                                                   lost; 86Box's BIOS masks a line at its first unexpected
                                                   interrupt) */
        if (!(held_lines & (1u << irq)))
            held_since[irq] = timer_ticks();
        held_lines |= (u16)(1u << irq);
        vm_sync_mask();
    }
}

/* D4 (2026-12-04; the owner: "Other operating systems don't crash or lose devices just because something else
   decides to share their IRQ"). A level-triggered line (the chipset's ELCR says which: PCI's) that DOS's handler
   ends while it stays up, and whose next interrupt no driver of GLOS's claims, is a device asserting it with nobody
   serving it: the nc6000's IRQ 11 that night, about a thousand a second, each passed to the VM and ended there at
   once by the BIOS's handler, with GLOS's network card on the line. Today's storm guard (STORM a second) never sees
   that rate. A DOS driver ends its device's interrupt before its EOI, so its line is down by then; a driver of
   GLOS's holding its line masked for its thread's work (kernel_masked) may have its own device up: not counted
   then. After STILL_N of them in a row over a second at least: dev.c finds the device by its status, or by trying
   each of DOS's on the line in turn, and quiets it by PCI 2.3's Interrupt Disable, if the line's vector is still
   the BIOS's (no DOS driver hooked it). The line come down, all is as before. Else, a line of GLOS's drivers is
   masked for DOS (the storm's way: its drivers called from the tick), or keeps going to DOS with GLOS's drivers
   called from the tick too (a DOS driver hooked it); a line of DOS's alone is masked for good if its vector is
   the BIOS's. Edge-triggered lines (ISA's, the ELCR's 0s, every line of a PC with no ELCR) are left to their
   own watches (rtc_watch, uart's). */
#define STILL_N 500

static void elcr_init(void)
{
    u8 lo = inb(0x4D0), hi = inb(0x4D1);
    level_read = 1;
    if (lo == 0xFF && hi == 0xFF)
        return;                                 /* (no ELCR: an ISA PC, every line edge-triggered) */
    level_lines = (u16)((lo | hi << 8) & ~0x2107u);     /* (0, 1, 2, 8 and 13 are edge-triggered on any PC) */
    kprintf("GLOS-DEV elcr level=%04x\n", level_lines);
}

/* The line's level now at the real PIC: its request register (a masked line's request shows too). */
static int line_up(int irq)
{
    u16 port = irq < 8 ? 0x20 : 0xA0;
    u32 f = irq_save();
    u8 v;
    outb(port, 0x0A);
    v = inb(port);
    irq_restore(f);
    return v >> (irq & 7) & 1;
}

/* (from the tick) A line being counted, or held, seen down: served after all (a DOS driver that ends the interrupt
   before it answers its device, as some packet drivers do: its line is up at the EOI, down a moment later). A line
   nobody serves is never down. */
static void lines_sample(u32 now)
{
    u32 irq;
    for (irq = 3; irq < 16; irq++)
        if ((still_n[irq] || (held_lines >> irq & 1)) && !line_up((int)irq)) {
            still_n[irq] = 0;
            up_lines &= (u16)~(1u << irq);
            held_since[irq] = now;
        }
}

/* (vdev.c) DOS's EOIs: the lines no longer in flight. */
void vm_lines_ended(u16 ended)
{
    u32 irq;
    u16 w;
    if (!level_read)
        elcr_init();
    w = (u16)(ended & level_lines & ~storm_lines & ~deaf_lines);
    for (irq = 3; w && irq < 16; irq++) {
        if (!(w >> irq & 1))
            continue;
        if ((kernel_masked >> irq & 1) || !line_up((int)irq)) {
            up_lines &= (u16)~(1u << irq);
            still_n[irq] = 0;
        } else {
            up_lines |= (u16)(1u << irq);
        }
    }
}

static void nobody(int irq)
{
    u32 seg, off;
    int mine = (kernel_lines >> irq & 1) != 0;
    u16 bit = (u16)(1u << irq);
    vector_of(irq, &seg, &off);
    kprintf("GLOS-WARN irq-nobody irq=%d times=%u ticks=%u vector=%04x:%04x: the line stays up after DOS ends it, "
            "nobody serving the device that asserts it\n", irq, still_n[irq], timer_ticks() - still_since[irq], seg, off);
    still_n[irq] = 0;
    up_lines &= (u16)~bit;
    if (dev_quiet_line(irq, line_up)) {
        kprintf("GLOS-DEV line irq=%d down again\n", irq);
        return;
    }
    if (mine)                                   /* (Linux's "nobody cared": the line off for DOS, whose handler ends */
        storm_lines |= bit;                     /* it with the line up every time; GLOS's drivers on it polled) */
    else
        deaf_lines |= bit;
    kprintf("GLOS-WARN irq-nobody irq=%d not quieted: masked for DOS%s\n", irq, mine ? ", GLOS's drivers on it polled" : "");
    vm_sync_mask();
}

/* An interrupt of the line nobody of GLOS's claimed: after DOS ended the last with the line up, one more of a row. */
static void still(int irq)
{
    u32 now = timer_ticks();
    if (!(up_lines >> irq & 1))
        return;
    up_lines &= (u16)~(1u << irq);
    if (still_n[irq]++ == 0)
        still_since[irq] = now;
    if (still_n[irq] >= STILL_N && now - still_since[irq] >= 1024)
        nobody(irq);
}

/* (D4) glos irq: each line taken since the start, how, whose, what with it. One line of text each:
     irq=11 level glos+dos n=1234 claimed=1200 dos=34 state=ok|held|storm|masked devices=00:08.0:13f6:0111:dos,...
   state: held (DOS has it masked, GLOS's drivers polled), storm (masked for DOS: a storm or nobody serving it,
   GLOS's drivers polled), masked (a line of DOS's alone, nobody serving it: masked for good). */
u32 vm_irq_report(char *b, u32 max)
{
    static const char *const keep[] = { "dos", "glos", "quiet" };
    u32 n = 0, irq;
    int i;
    if (!level_read)
        elcr_init();
    for (irq = 0; irq < 16 && n + 160 < max; irq++) {
        struct pci_dev *d;
        u16 bit = (u16)(1u << irq);
        u32 first = 1;
        if (!cpu_irq_count((int)irq) && !(kernel_lines & bit) && !(dos_lines & bit))
            continue;
        n += (u32)ksnprintf(b + n, max - n, "irq=%u %s %s n=%u claimed=%u dos=%u state=%s devices=", irq,
                            level_lines & bit ? "level" : "edge",
                            (kernel_lines & bit) ? ((dos_lines & bit) ? "glos+dos" : "glos") : "dos",
                            cpu_irq_count((int)irq), claimed_n[irq], passed_n[irq],
                            held_lines & bit ? "held" : storm_lines & bit ? "storm" : deaf_lines & bit ? "masked" : "ok");
        for (i = 0; (d = pci_at(i)) != NULL && n + 40 < max; i++)
            if (pci_uses_line(d) && d->irq == irq) {
                n += (u32)ksnprintf(b + n, max - n, "%s%02x:%02x.%u:%04x:%04x:%s", first ? "" : ",", d->bus, d->dev,
                                    d->fn, d->vendor, d->device, d->keeper < 3 ? keep[d->keeper] : "?");
                first = 0;
            }
        n += (u32)ksnprintf(b + n, max - n, "%s", first ? "-" : "");
        if (irq == 7 || irq == 15)              /* (12-31: the 8259's spurious ones, counted in n, never passed on) */
            n += (u32)ksnprintf(b + n, max - n, " spurious=%u", irq_spurious_count((int)irq));
        n += (u32)ksnprintf(b + n, max - n, "\n");
    }
    /* (2026-12-24, athlon64's stuck system VM: IRQ 10's deliveries to DOS stopped, its SATA's BIOS waiting) What the
       lines above can't say, on lines of their own (a suite reads the irq= lines as they were): when each line DOS
       has last got one, the virtual PIC's registers and GLOS's own line sets, and each IDE controller of DOS's: its
       drives' alternate status (read: unlike the status register, it doesn't clear the drive's interrupt) and its
       bus master's status (read only). */
    if (n + 120 < max) {
        u32 now = timer_ticks();
        n += (u32)ksnprintf(b + n, max - n, "dos-last");
        for (irq = 0; irq < 16; irq++)
            if (passed_n[irq])
                n += (u32)ksnprintf(b + n, max - n, " %u=%ums", irq, (now - passed_at[irq]) * 1000u / 1024u);
        n += (u32)ksnprintf(b + n, max - n, "\n");
    }
    if (n + 200 < max)
        n += (u32)ksnprintf(b + n, max - n, "vpic irr=%04x isr=%04x imr=%04x inflight=%04x held=%04x storm=%04x deaf=%04x "
                            "up=%04x mine=%04x phys_mask=%04x kernel_masked=%04x\n",
                            vm.pic.p[0].irr | vm.pic.p[1].irr << 8, vpic_isr(&vm.pic), vpic_imr(&vm.pic),
                            vm.pic.inflight, held_lines, storm_lines, deaf_lines, up_lines, mine_lines, vm.phys_mask,
                            kernel_masked);
    {
        struct pci_dev *d;
        for (i = 0; (d = pci_at(i)) != NULL && n + 100 < max; i++) {
            u32 cmd[2], ctl[2], bm, ch;
            u8 alt[2], bms[2];
            if (d->class != 0x01 || d->subclass != 0x01 || d->keeper != 0)
                continue;                       /* (an IDE controller of DOS's) */
            for (ch = 0; ch < 2; ch++) {
                int native = (d->progif >> (ch * 2)) & 1;
                cmd[ch] = native ? d->bar[ch * 2] & ~3u : ch ? 0x170 : 0x1F0;
                ctl[ch] = native ? (d->bar[ch * 2 + 1] & ~3u) + 2 : ch ? 0x376 : 0x3F6;
                alt[ch] = cmd[ch] && ctl[ch] > 2 ? inb((u16)ctl[ch]) : 0xFF;
            }
            bm = (d->progif & 0x80) && (d->bar[4] & 1) ? d->bar[4] & ~3u : 0;
            bms[0] = bm ? inb((u16)(bm + 2)) : 0xFF, bms[1] = bm ? inb((u16)(bm + 10)) : 0xFF;
            n += (u32)ksnprintf(b + n, max - n, "ide %02x:%02x.%u alt=%02x/%02x bm=%02x/%02x ports=%x/%x bm_at=%x",
                                d->bus, d->dev, d->fn, alt[0], alt[1], bms[0], bms[1], cmd[0], cmd[1], bm);
            /* (12-30, athlon64's fourth stall: BSY with the bus master idle, a DMA command whose transfer never ran)
               The controller's PCI command and status (Bus Master Enable; INTx disable; status: interrupt, a received
               master or target abort, a parity error: a failed bus-master transaction) and each channel's PRD table
               pointer as the BIOS last gave it */
            {
                u32 cs = pci_read32(d->bus, d->dev, d->fn, 0x04);
                n += (u32)ksnprintf(b + n, max - n, " pci_cmd=%04x pci_sts=%04x prd=%08x/%08x", cs & 0xFFFF, cs >> 16,
                                    bm ? inl((u16)(bm + 4)) : 0, bm ? inl((u16)(bm + 12)) : 0);
            }
            /* (12-30) A drive left busy: its task file as the last command left it, error, count, LBA 0-7, 8-15,
               16-23, device (reads with no side effect: not the status register, which clears its interrupt) */
            for (ch = 0; ch < 2 && n + 60 < max; ch++)
                if (cmd[ch] && alt[ch] != 0xFF && alt[ch] != 0x7F)
                    n += (u32)ksnprintf(b + n, max - n, " tf%u=%02x/%02x/%02x/%02x/%02x/%02x", ch, inb((u16)(cmd[ch] + 1)),
                                        inb((u16)(cmd[ch] + 2)), inb((u16)(cmd[ch] + 3)), inb((u16)(cmd[ch] + 4)),
                                        inb((u16)(cmd[ch] + 5)), inb((u16)(cmd[ch] + 6)));
            n += (u32)ksnprintf(b + n, max - n, "\n");
        }
    }
    if (n + 160 < max) {                        /* (12-30) where the system VM is, the cache's BIOS call, the IDE hold */
        struct trapframe *tf = vm_frame();
        n += (u32)ksnprintf(b + n, max - n, "vm at=%04x:%04x vm86=%u vif=%u ", (u32)tf->cs & 0xFFFF, (u32)tf->eip & 0xFFFF,
                            (tf->eflags & FL_VM) != 0, vm.thread ? vm.thread->vif : 0);
        n += cache_irq_line(b + n, max - n);
        n += (u32)ksnprintf(b + n, max - n, " ide_hold=%u holder=%s\n", ide_hold_depth() & 0x7FFFFFFFu, ide_holder());
    }
    return n;
}

/* A line of GLOS's is a DOS device's too (dev.c: at the line rule, or a quiet device given back to DOS). */
void vm_line_dos(int irq)
{
    if (irq < 1 || irq > 15 || (dos_lines & (1u << irq)))
        return;
    dos_lines |= (u16)(1u << irq);
    if (chain[irq][0])
        set_irq_handler(irq, chained);
    kprintf("GLOS-DEV line irq=%d dos=1\n", irq);
}

/* The tick (vdev.c): the storm count's second; GLOS's handlers on a line masked by a storm, or held by the VM. */
void vm_lines_tick(void)
{
    u32 now = timer_ticks(), irq, k;
    struct trapframe f;
    if (level_lines)
        lines_sample(now);                      /* (D4) */
    if (!dos_lines)
        return;
    memset(&f, 0, sizeof f);
    if (now - line_since >= 1024) {
        line_since = now;
        for (irq = 0; irq < 16; irq++)
            line_n[irq] = 0;
    }
    for (irq = 1; irq < 16; irq++) {
        if (!(dos_lines & kernel_lines & (1u << irq)))
            continue;
        if ((held_lines & (1u << irq)) && !(held_tried & (1u << irq)) && now - held_since[irq] >= 1024
            && line_up((int)irq)) {             /* (D4: held a second, the line up all along: nobody serves it) */
            held_tried |= (u16)(1u << irq);
            kprintf("GLOS-WARN irq-held irq=%u: up a second while DOS has it masked; its GLOS drivers polled\n", irq);
            if (dev_quiet_line((int)irq, line_up)) {
                kprintf("GLOS-DEV line irq=%u down again\n", irq);
                held_lines &= (u16)~(1u << irq);
                vm_sync_mask();
            }
        }
        if (!(storm_lines & (1u << irq)) && !(held_lines & (1u << irq))
            && !((vm.pic.inflight >> irq & 1) && now - flight_since[irq] >= STALL))
            continue;
        f.vec = IRQ_BASE_MASTER + irq;
        for (k = 0; k < CHAIN && chain[irq][k]; k++)
            chain[irq][k](&f);
    }
}

/* (D4, 2026-12-07: GLOS's U8 found it) The lines whose handlers are GLOS's own, installed straight (not through
   the chain): the keyboard controller's 1 and 12 (vkbc_irq), the timer's 0, the cascade's 2, the RTC's 8 (timer.c).
   A driver's claim of 1 or 12 (86Box's bf6 has its UHCI on 12, bench G its VIA sound and a UHCI) puts vkbc_irq in
   the chain first, so the keyboard and the PS/2 mouse go on beside it; a claim of 0, 2 or 8 is refused (the
   kernel's clock lost otherwise): its driver polls. */
static int kbc_line(int irq) { return irq == 1 || irq == 12; }

/* vkbc_irq in a line's chain: its interrupt GLOS's when it took the chip's bytes (not passed on to DOS's handler as
   well, on a line a DOS device shares: vkbc gives the VM its keys and mouse bytes itself). */
static void kbc_chained(struct trapframe *tf)
{
    u32 n = vkbc_drained();
    vkbc_irq(tf);
    if (vkbc_drained() != n)
        vm_irq_mine((int)((tf->vec - IRQ_BASE_MASTER) & 15));
}

void vm_claim_irq(int irq, void (*fn)(struct trapframe *))
{
    u32 k;
    if (irq == 0 || irq == 2 || irq == 8) {
        kprintf("GLOS-WARN irq=%d is the kernel's own (timer, cascade, RTC): a driver's claim refused, it polls\n", irq);
        return;
    }
    if (kbc_line(irq) && !chain[irq][0] && fn != vkbc_irq)
        chain[irq][0] = kbc_chained;            /* (the keyboard controller's, first: it stays on its line) */
    for (k = 0; k < CHAIN && chain[irq][k]; k++)
        if (chain[irq][k] == fn)
            return;                             /* (its own already) */
    if (k == CHAIN) {
        kprintf("GLOS-WARN irq=%d has %u drivers already: another refused\n", irq, k);
        return;
    }
    chain[irq][k] = fn;
    kernel_lines |= (u16)(1u << irq);
    set_irq_handler(irq, k || (dos_lines & (1u << irq)) ? chained : fn);
    if (k)
        kprintf("GLOS-DEV line irq=%d drivers=%u\n", irq, k + 1);
    vm_sync_mask();
}

static void vm_irq_line(struct trapframe *tf);

/* (bench H, 2026-12-01) Before a reset: every bus master of GLOS's stopped. cpu_reboot's first way, the keyboard
   controller's pulse, resets the CPU alone, not the PCI bus: a network card left receiving, a sound stream left
   running or a USB controller left walking its lists went on writing memory the next system was loading into
   (bench H's USB stick then started garbled and hung). */
void vm_quiet_for_reset(void)
{
    nic_leave();
    mixer_card_leave();
    usb_leave();
}

void vm_unclaim_irq(int irq)                    /* (every driver's claim of it: an ISA card's line, given back) */
{
    u32 k;
    for (k = 0; k < CHAIN; k++)
        chain[irq][k] = 0;
    kernel_lines &= (u16)~(1u << irq);
    kernel_masked &= (u16)~(1u << irq);
    set_irq_handler(irq, kbc_line(irq) ? vkbc_irq : vm_irq_line);     /* (1 and 12: the keyboard controller's again) */
    vm_sync_mask();
}

/* A kernel driver masks its line while its thread works (interrupts off). */
void vm_kmask(int irq, int masked)
{
    if (masked)
        kernel_masked |= (u16)(1u << irq);
    else
        kernel_masked &= (u16)~(1u << irq);
    vm_sync_mask();
}

/* A physical IRQ for the VM: masked until the program's EOI (so a level-
   triggered device cannot storm), then raised on the virtual PIC. */
static void vm_irq_line(struct trapframe *tf)
{
    int irq = (int)(tf->vec - IRQ_BASE_MASTER);
    if (irq == 13 && app_cur()) {               /* an FPU error in an app's code: the app's own (app/dev.c) */
        app_fpu_irq(app_cur());
        return;
    }
    if (irq == 13 && current->user == TU_NDOS) {        /* ... in a native machine's: its own (ndm.c, N6d) */
        ndm_fpu_irq();
        return;
    }
    if (irq == 0) {
        vm_phys0++;
        timer_pit_irq(!session_active() && !app_vm_psp());      /* (the kernel's tick is checked against it,
                                                   core/timer.c: when no program has the timer's ports) */
        app_irq0();                             /* (apps whose timer is the PC's count it too) */
    }
    if (irq >= 3)
        still(irq);                             /* (D4: a line of DOS's alone, nobody serving its device) */
    passed_n[irq]++;
    passed_at[irq] = timer_ticks();
    vm.phys_mask |= (u16)(1u << irq);
    pic_set_mask(vm.phys_mask);
    vpic_raise_hw(&vm.pic, irq);
    vm_kick();
}

void vm_set_a20(int on)
{
    vm.a20 = on ? 1 : 0;
    mm_set_a20(vm.a20);
}

/* The idle screen: GLOS with no desktop and nothing running, the stub waiting for a command. The screen says
   so (vcon_notice) and Ctrl-Alt-Del restarts the PC, as it would under DOS, so that a PC in that state is not
   taken for one that has stopped (the 486 bench, 2026-11-12). A temporary rule: GLOS's shell has that screen
   and keyboard from its step S2 (docs/v1/shell.md). */
int vm_idle_headless(void)
{
    return vm.idle_agent && !agent_busy() && !app_count() && !display_desktop_bpp() && !display_fb();
}

void vm_reset_req(const char *source)
{
    if (reset_reqs++ < 8)
        kprintf("GLOS-RESET-REQ source=%s\n", source);
}

/* ---- DOS: the current program, and what it found when it started */

u16 vm_current_psp(void) { return vm.sda ? vm_rd16(vm.sda + 0x10) : 0; }

/* A program's end (INT 20h, INT 21h 4Ch or 00h) asked from V86 code while DOS's current program is GLOS's own
   (the loader's, which every job is a child of; GLOS's own DOS adopted it as its first program): DOS would end
   the stub's program itself. Seen as GLOS gone without a word (the gui suite on the 486 in a gate, 2026-11-19;
   bench C the day before, by its look). What asked for it is not known yet: it is said at once here, the log's
   held lines with it, so that the next time leaves something. */
static void stub_end_watch(const struct trapframe *tf, u32 ax)
{
    if (!vm.loader_psp || vm_current_psp() != vm.loader_psp)
        return;
    kprintf("GLOS-VM stub-end ax=%04x from=%04x:%04x app-psp=%04x indos=%u: GLOS's own DOS program is being ended\n", ax,
            tf->cs & 0xFFFF, tf->eip & 0xFFFF, app_vm_psp(), vm.indos ? vm_rd8(vm.indos) : 0);
    /* (2026-11-30: who asked, by the vectors DOS would have gone through: INT 23h's and 24h's now, and those
       the loader's PSP keeps for its parent's; and the stack the INT 21h came from) */
    {
        u32 st = vm_lin(tf->ss, tf->esp & 0xFFFF), p = (u32)vm.loader_psp * 16u;
        kprintf("GLOS-VM stub-end vectors int23=%04x:%04x int24=%04x:%04x psp22=%04x:%04x psp23=%04x:%04x"
                " psp24=%04x:%04x stack=%04x %04x %04x %04x %04x %04x\n", vm_rd16(0x23 * 4 + 2), vm_rd16(0x23 * 4),
                vm_rd16(0x24 * 4 + 2), vm_rd16(0x24 * 4), vm_rd16(p + 0x0C), vm_rd16(p + 0x0A), vm_rd16(p + 0x10),
                vm_rd16(p + 0x0E), vm_rd16(p + 0x14), vm_rd16(p + 0x12), vm_rd16(st), vm_rd16(st + 2), vm_rd16(st + 4),
                vm_rd16(st + 6), vm_rd16(st + 8), vm_rd16(st + 10));
    }
    kprintf_flush(1);
}

/* INT 21h 4B00h/4B01h: the snapshot a kill of the coming child restores. A
   parent has one child at a time, so an older snapshot taken for the same
   parent (and any above it) belongs to programs that have ended. */
static void vm_exec_snap(void)
{
    u16 p = vm_current_psp();
    struct vm_snap *s;
    int i, j;

    if (!p)
        return;
    for (i = 0; i < SNAP_LEVELS && vm.snap[i].parent_psp; i++)
        if (vm.snap[i].parent_psp == p)
            break;
    for (j = i; j < SNAP_LEVELS; j++)
        vm.snap[j].parent_psp = 0;
    if (i == SNAP_LEVELS) {                     /* full: forget the oldest */
        memcpy(&vm.snap[0], &vm.snap[1], sizeof vm.snap[0] * (SNAP_LEVELS - 1));
        i = SNAP_LEVELS - 1;
    }
    s = &vm.snap[i];
    s->parent_psp = p;
    memcpy(s->ivt, vm_ptr(0), sizeof s->ivt);
    s->pic = vm.pic;
    s->a20 = vm.a20;
    s->rtc_a = vm.rtc_a;
    s->rtc_b = vm.rtc_b;
    s->kbc_cmd = vkbc_cmd();
    s->mode = session_bios_mode();
    s->leds = vm_rd8(0x417) & 0x70;
}

/* The kill (Ctrl-Alt-Shift-Esc): the current program's interrupt vectors
   and virtual devices as it found them, then INT 21h 4CFFh as that program
   from the loader's stub, so DOS ends it and its parent carries on. Not while
   it is inside DOS, unless it stays there for two seconds (or force).
   1 when it did. */
/* The vectors and virtual devices as parent's child found them (the
   snapshot of its EXEC), and the PIT as GLOS keeps it: 1, or 0 if there is
   no snapshot. */
static int snap_restore(u16 parent)
{
    struct vm_snap *s;
    u8 irr[2];
    int i;

    for (i = SNAP_LEVELS - 1; i >= 0; i--)
        if (vm.snap[i].parent_psp && vm.snap[i].parent_psp == parent)
            break;
    if (i < 0)
        return 0;
    s = &vm.snap[i];
    memcpy(vm_ptr(0), s->ivt, sizeof s->ivt);
    irr[0] = vm.pic.p[0].irr;
    irr[1] = vm.pic.p[1].irr;
    vm.pic = s->pic;
    vm.pic.p[0].irr = irr[0];
    vm.pic.p[1].irr = irr[1];
    vm.pic.p[0].isr = vm.pic.p[1].isr = 0;
    vm.pic.inflight = 0;
    vm_sync_mask();
    vm_set_a20(s->a20);
    vm.rtc_a = s->rtc_a;
    vm.rtc_b = s->rtc_b;
    timer_write_b(vm.rtc_b);
    vkbc_restore(s->kbc_cmd);
    outb(0x43, 0x34);                           /* PIT channel 0: mode 2, count FFFFh (§8.2) */
    outb(0x40, 0xFF);
    outb(0x40, 0xFF);
    session_kill(s->mode, s->leds);             /* and what a session's end puts back (M4e) */
    for (; i < SNAP_LEVELS; i++)
        vm.snap[i].parent_psp = 0;
    reset_reqs = 0;
    return 1;
}

/* A program DOS has just ended without its INT 21h 4Ch (an abort): its
   parent is current again; what the program changed goes, as on a kill. */
int vm_restore_child(void) { return snap_restore(vm_current_psp()); }

static int vm_try_kill(struct trapframe *tf, int force)
{
    u16 psp = vm_current_psp(), parent = 0;
    u32 at_cs = tf->cs, at_ip = tf->eip & 0xFFFF;
    u32 tf_ss = tf->ss & 0xFFFF, tf_sp = tf->esp & 0xFFFF;     /* (as found: the kill's frame replaces them) */
    u8 isr0 = vm.pic.p[0].isr, isr1 = vm.pic.p[1].isr;

    if (!force && vm.indos && vm_rd8(vm.indos) && timer_ticks() - vm.kill_since < 2048)
        return 0;
    vm.kill_req = 0;
    if (psp)
        parent = vm_rd16(psp * 16u + 0x16);
    if (!psp || psp == vm.loader_psp || (psp != app_vm_psp() && !snap_restore(parent))) {
                                                /* (an app, in the call the VM thread makes for it, changed no
                                                   device of the system's, and its vectors go with it: app.c) */
        u32 st = vm_lin(tf->ss, tf->esp & 0xFFFF);
        kprintf("GLOS-KILL none psp=%04x at=%04x:%04x ss:sp=%04x:%04x stack=%04x %04x %04x %04x %04x %04x %04x %04x"
                " reason=%s\n", psp, at_cs, at_ip, tf->ss & 0xFFFF, tf->esp & 0xFFFF, vm_rd16(st), vm_rd16(st + 2),
                vm_rd16(st + 4), vm_rd16(st + 6), vm_rd16(st + 8), vm_rd16(st + 10), vm_rd16(st + 12),
                vm_rd16(st + 14), vm.kill_reason ? vm.kill_reason : "crash");
        vm.kill_reason = 0;
                                                /* (where the stub itself was, if it hung) */
        return 0;
    }

    if (psp == app_vm_psp()) {
        /* An app, in the call the VM thread makes for it: nothing of the system's devices is its to put back
           (snap_restore, which a session's program has, is not for it), but one thing is cut short with the
           call all the same: an interrupt's handler that was running in it. A timer tick's, say, the BIOS's own:
           it will never send its EOI, the virtual controller has the line "in service" for ever, and no line
           below it is given to the VM again: the tick stops, and the first write to the disc that the cache
           cannot answer waits for an interrupt that cannot come, until the BIOS gives up and DOS says the
           drive is not ready (the twenty-third gate, 2026-11-20, and one run in 128 of a soak after it: the
           kill had found the VM at F000:C104). Nothing is in service after a kill, as after a session's.
           And the app's own real-mode vectors go at once (app.c), as a session's program's do: DOS's ending
           of it, which follows, takes interrupts, and a handler of the app's own that never returns (which
           may be why it is being killed) would be gone into again at the next one. */
        vm.pic.p[0].isr = vm.pic.p[1].isr = 0;
        vm.pic.inflight = 0;
        vm_sync_mask();
        app_vm_killed();
    }
    current->vif = 1;
    vm.vflags_hi = 0;
    tf->eflags = (tf->eflags & FL_ARITH & ~0x400u) | FL_VM | FL_IF | 2;
    tf->cs = vm.loader_cs;
    tf->eip = vm.bi->kill_off;
    tf->ss = vm.loader_cs;
    tf->esp = vm.bi->kill_sp;
    tf->v86_ds = tf->v86_es = vm.loader_cs;
    /* Where it was, and how it got there: the stack's top (return addresses: an INT's, a CALL's), the real-mode
       calls nested in the trap (a DOS call's window, N7) and the lines in service in the virtual PIC. The P3's
       T01 was killed at C000:8E26, the video BIOS's retrace wait, inside a native file write (2026-12-05): with
       no stack, nothing said who had called INT 10h. */
    {
        u32 st = vm_lin(tf_ss, tf_sp);
        kprintf("GLOS-KILL psp=%04x at=%04x:%04x ticks=%u reason=%s ss:sp=%04x:%04x stack=%04x %04x %04x %04x %04x %04x"
                " %04x %04x nest=%d isr=%02x/%02x\n", psp, at_cs, at_ip, timer_ticks(),
                vm.kill_reason ? vm.kill_reason : "crash", tf_ss, tf_sp, vm_rd16(st), vm_rd16(st + 2), vm_rd16(st + 4),
                vm_rd16(st + 6), vm_rd16(st + 8), vm_rd16(st + 10), vm_rd16(st + 12), vm_rd16(st + 14), rm_nesting(),
                isr0, isr1);
    }
    cmdcom_killed();                            /* (a batch file GLOS's COMMAND.COM runs it from goes no further) */
    vm.kill_reason = 0;
    return 1;
}

/* A kill now, wherever the program is (the DPMI host's end of a client). */
void vm_kill_now(struct trapframe *tf) { vm_try_kill(tf, 1); }

/* A kill asked for while GLOS's own DOS has a call's window open (vdos.c: pending interrupts' handlers run nested
   in the call, on this thread): the window's nested call ends first, with all inside it (a handler that never
   returns, an app's tick: N7's tickhang, 2026-11-29), and DOS gives the call up, so the kill lands where the call
   was made, with DOS's own state put right (InDOS, the disk's patience, its call frame). Killed into the window
   instead, the 4Ch from the stub was refused there, DOS being in a call, for ever. Doesn't return when it ends
   one: the window's rm_call does (vd_window). Before every other kill path, real mode's (vm_return) and protected
   mode's (dpmi_return): the DPMI host's own end of a client unwinds past DOS's call without its ends tied. */
void vm_kill_window(void)
{
    int d;

    if (!vm.kill_req || current != vm.thread || !(d = vdos_window_depth()) || rm_nesting() < d)
        return;
    kprintf("GLOS-KILL window depth=%d nesting=%d: DOS's call is given up first\n", d, rm_nesting());
    rm_nest_end(d);
}

void vm_return(struct trapframe *tf)
{
    int vec;
    if (fpu_msw_dos != ~0u)
        fpu_msw_set(fpu_msw_dos);               /* a client's 0E01h EM is its own */
    vm_kill_window();                           /* (DOS's open window first: its call given up, then the kill) */
    if (vm.kill_req && !vm_work_running() && !cache_busy())    /* (not into the work's real-mode call: it would never
                                                   return; nor into the BIOS in the middle of a disk write) */
        vm_try_kill(tf, 0);
    if (slots[0] || slots[1])
        vm_work_turn(tf);
    if (current->vif && vpic_pending(&vm.pic)) {
        vec = vpic_ack(&vm.pic);
        if (vm.direct)
            vm_sync_mask();                     /* (ended at once: the line is unmasked again) */
        if (vec >= 0) {
            vm.n_irq++;
            if (dctx && dpmi_irq(tf, (u8)vec)) {    /* a DPMI client's handler first, in protected mode (§14.1) */
                dpmi_return(tf);
                return;
            }
            vm_int(tf, (u8)vec, tf->eip & 0xFFFF);
        }
    }
    if (vm.vme && !vm.direct) {
        tf->eflags &= ~(FL_VIF | FL_VIP);
        if (current->vif)
            tf->eflags |= FL_VIF;
        else if (vpic_pending(&vm.pic))
            tf->eflags |= FL_VIP;
    }
}

/* ---- the loader's calls and leaving */

/* The stub's spare stack (loader/stub.asm: 320 words under _glos_kill_top, bootinfo's kill_sp), which the kernel's
   real-mode calls run on: filled once the stub is resident, and at GLOS's way out how deep anything went said (a
   video BIOS took more than its 256 bytes then: the PCI G450's on the 486, 2026-11-26). */
#define KILL_STACK 640u
#define KILL_FILL  0x5Au

static void kill_stack_fill(void)
{
    memset(vm_ptr(vm_lin(vm.loader_cs, vm.bi->kill_sp - KILL_STACK)), KILL_FILL, KILL_STACK);
}

static void kill_stack_say(void)
{
    const u8 *p = vm_ptr(vm_lin(vm.loader_cs, vm.bi->kill_sp - KILL_STACK));
    u32 untouched = 0;
    while (untouched < KILL_STACK && p[untouched] == KILL_FILL)
        untouched++;
    kprintf("%s kill-stack deepest=%u of %u\n", KILL_STACK - untouched > KILL_STACK - 128 ? "GLOS-WARN" : "GLOS-VM",
            KILL_STACK - untouched, KILL_STACK);
}

/* A native start's real-mode vectors and BIOS data (0000h-04FFh) as GLOS found them, before its own DOS set any:
   put back as GLOS leaves for a soft restart (glos restart natively: the stub then starts GLOS's own boot sector
   again, without the BIOS, so that a PC whose boot manager starts another system by default, p4cuda's GRUB, comes
   back to GLOS; the owner's choice, 2026-12-10). */
static u8 bios_low[0x500];

static void int2f_hook(void);
static void int2f_unhook(void);
static void vm_leave(u32 code) __attribute__((noreturn));
static void vm_leave(u32 code)
{
    if (code == 0 || code == AGENT_RESTART || code == AGENT_POWEROFF)   /* (glos exit, restart, poweroff: the volumes'
                                                   writes and the disks' caches out while GLOS's interrupts are
                                                   still its own: power.c) */
        power_flush(code == AGENT_POWEROFF ? "poweroff" : code == AGENT_RESTART ? "restart" : "exit");
    kprintf_direct();                           /* (no more traps to write the log from) */
    vsbdev_leave();                             /* (the virtual Sound Blaster off: the mixer stops the real card below) */
    display_leave();
    pcicard_leave();                            /* ([display] card's: DOS's INT 10h and VGA as its BIOS had them) */
    mga_clocks_leave();                         /* (a G400's clocks as the BIOS had them: gfx/mga.c) */
    int2f_unhook();
    slip_leave();                               /* the cable link's port as it was found, and its interrupt line
                                                   given back: before the PICs are DOS's again below (giving a line
                                                   back sets the masks as GLOS has them, and after that the PS/2
                                                   mouse's line was left open on a PC with a cable and no network
                                                   card: VECCHK, 2026-11-15) */
    vkbc_leave();
    vdev_leave();
    pic_init(vm.pic.p[0].base, vm.pic.p[1].base, vpic_imr(&vm.pic));
    if (vm.vme)
        cpu_set_cr4(0, 1);
    if (cpu_fxsr)
        cpu_set_cr4(0, 0x600);                  /* (OSFXSR, OSXMMEXCPT: DOS's as it had them, off; cpu.c) */
    sched_report();
    net_report();
    lcon_leave();                               /* (the prompt on the PC's own screen: DOS's again) */
    mtrr_leave();                               /* (a write-combining range of GLOS's: off) */
    nic_leave();
    mixer_card_leave();                         /* (a bus master's channels stopped before DOS has its memory back;
                                                   the claimed card's: K4, its driver maybe a loadable one) */
    ess_leave();
    usb_leave();                                /* (its controllers stopped, reset, given back) */
    cache_end();
    if (vm.bi->flags & BI_F_SELFTEST)
        selftest_report();
    kill_stack_say();
    kprintf("GLOS-VM leave code=%u ticks=%u gp=%u int=%u irq=%u spurious=%u%s\n", code, timer_ticks(), vm.n_gp,
            vm.n_int, vm.n_irq, timer_spurious(), code == 200 ? " soft=1" : "");
    if (code == AGENT_POWEROFF) {               /* (glos poweroff: S5, every device left; if the PC is still on,
                                                   the stub's stop as glos exit's) */
        power_off();
        code = 0;
    }
    vm.bi->result = code;
    if (code == 200) {                          /* (a soft restart: the BIOS's own again for the stub,
                                                   which reads GLOS's boot sector by INT 13h and starts it) */
        ide_release();                          /* (the drives' interrupts the BIOS's, as cpu_reboot gives them) */
        memcpy(vm_ptr(0), bios_low, sizeof bios_low);
    }
    leave_to_loader(code, mm_cr3());
}

static void uma_read(u32 phys, u8 *out, u32 n) { memcpy(out, vm_ptr(phys), n); }

/* With the stub's page, more for the DPMI host's real-mode stacks (docs/upper-memory.md U3), RM_SLOTS of them, a
   4 KB stack each: the next pages after it that qualify by the same rules, below E0000h unless the stub's own is
   above. Without them, clients give their own memory for it (1687h's SI), as before. */
_Static_assert(VM_STACK_PAGES == RM_SLOTS, "a page for each slot");

static void stack_pages(const struct upage_env *e, u32 stub_at)
{
    u32 at = stub_at, end = stub_at < UP_AUTO_END ? UP_AUTO_END : UP_END, f;
    char pages[RM_SLOTS * 5 + 1] = "none";
    int n = 0;
    while (vm.nstk < RM_SLOTS && (at = upage_next(e, at + 4096, end)) != 0 && (f = pmm_alloc()) != 0) {
        mm_low_page(at, f);
        memset(vm_ptr(at), 0, 4096);
        vm.stk_seg[vm.nstk] = (u16)(at >> 4);
        vm.stk_frame[vm.nstk] = f;
        dpmi_rm_slot_add(vm.stk_seg[vm.nstk]);
        n += ksnprintf(pages + n, sizeof pages - n, "%s%04x", vm.nstk ? "," : "", vm.stk_seg[vm.nstk]);
        vm.nstk++;
    }
    kprintf("GLOS-VM rm-stacks pages=%s slots=%u\n", pages, vm.nstk);
}

/* The page of upper memory [memory] stub_page names, or auto's (docs/upper-
   memory.md, Which page): a frame of GLOS's is mapped there and the stub
   copied in from seg:0. Its segment, or 0 when the stub stays after the PSP
   (off, or refused: GLOS starts either way). */
static u16 stub_page(u16 seg)
{
    u32 claims[32], at, f;
    int r;
    struct upage_env e = { uma_read, claims, 0 };
    if (vm.bi->stub_page == BI_PAGE_OFF)
        return 0;
    e.nclaims = pci_low_claims(claims, 32);
    if (vm.bi->stub_page == BI_PAGE_AUTO) {
        at = upage_auto(&e);
        r = at ? UP_OK : -1;
    } else {
        at = vm.bi->stub_page << 4;
        r = upage_check(&e, at);
    }
    if (r == UP_OK && !(f = pmm_alloc()))
        r = -2;
    if (r != UP_OK) {
        char named[8];
        ksnprintf(named, sizeof named, vm.bi->stub_page == BI_PAGE_AUTO ? "auto" : "%04x", vm.bi->stub_page);
        kprintf("GLOS-VM stub-page refused reason=%s segment=%s\n", r == -1 ? "none" : r == -2 ? "memory"
                : upage_why(r), named);
        return 0;
    }
    mm_low_page(at, f);
    memcpy(vm_ptr(at), vm_ptr((u32)seg << 4), vm.bi->stub_paras * 16);
    memset(vm_ptr(at + vm.bi->stub_paras * 16), 0, 4096 - vm.bi->stub_paras * 16);
    vm.page_seg = (u16)(at >> 4);
    vm.page_frame = f;
    stack_pages(&e, at);
    return vm.page_seg;
}

/* The loader's stub moved to seg:0, just above its PSP, and from there to its
   page of upper memory if it has one (EAX back: the page's segment, where it
   goes on; or 0); the rest of the loader goes back to GLOS's own DOS, and with
   a page the copy after the PSP too, the block buffer taking its place. (No
   vector can point into what is freed: GLOSLDR.SYS has its own start-up,
   nstart.asm, and never runs the C library's, which hooks some.) */
static u32 vm_resident(u16 seg)
{
    u16 psp = (u16)(seg - 0x10), page = stub_page(seg);
    u32 keep = page ? 0 : vm.bi->stub_paras;    /* the stub's paragraphs after the PSP */
    u32 end = psp + vm_rd16(((u32)psp - 1) * 16 + 3), lo = (u32)(seg + keep) << 4;
    char at[8];

    vm.loader_cs = page ? page : seg;           /* (INT 2Fh's entry is in the PSP: it stays) */
    vm.loader_psp = psp;
    vm.bi->cs_base = (u32)vm.loader_cs << 4;
    cpu_set_code16_base(vm.bi->cs_base);
    ksnprintf(at, sizeof at, page ? "%04x" : "none", page);
    kprintf("GLOS-VM resident psp=%04x stub=%u freed=%u page=%s%s\n", psp, (keep + 0x10) * 16,
            (end - psp - keep - vm.bi->cache_paras - 0x10) * 16, at, vm.bi->cache_paras ? " buffer=4112" : "");
    if (vm.bi->cache_paras)                     /* the disk cache's block buffer, kept after the stub (or PSP) */
        cache_resident(lo);
    kill_stack_fill();
    return page;
}

/* Leave with code: at once, or, with the stub in a page, once it has copied
   itself down (NEXT 4, then DOWN). */
static void vm_go(struct trapframe *tf, u32 code)
{
    if (!vm.page_seg)
        vm_leave(code);
    vm.leave_code = code;
    tf->eax = 4;
}

/* DOWN: the stub copied itself back to seg:0 in conventional memory, where
   _pm_ret goes on once paging is off (docs/upper-memory.md, The way out);
   everything that follows the stub moves there, the page is DOS's again, and
   GLOS leaves. seg 0: DOS had nowhere for it, and GLOS stays. */
static void vm_down(struct trapframe *tf, u16 seg)
{
    if (!seg) {
        kprintf("GLOS-EXIT refused reason=stub-memory bytes=%u\n", vm.bi->stub_paras * 16);
        agent_exit_cancel();                    /* (the agent's next glos exit tries again) */
        tf->eax = 0;
        return;
    }
    vm.loader_cs = seg;                         /* (INT 2Fh's entry is in the PSP: nothing to move) */
    vm.bi->cs_base = (u32)seg << 4;
    cpu_set_code16_base(vm.bi->cs_base);
    mm_low_page((u32)vm.page_seg << 4, 0);
    pmm_free(vm.page_frame);
    dpmi_rm_slots_clear();                      /* (no client is left to use a stack) */
    while (vm.nstk) {
        vm.nstk--;
        mm_low_page((u32)vm.stk_seg[vm.nstk] << 4, 0);
        pmm_free(vm.stk_frame[vm.nstk]);
    }
    kprintf("GLOS-VM stub-down seg=%04x page=%04x\n", seg, vm.page_seg);
    vm.page_seg = 0;
    vm_leave(vm.leave_code);
}

/* The stub's EXEC buffers (struct stub_data at offset 0 of its segment):
   path, and the tail t1 t2 as length, text, CR. */
static void stub_exec(const char *path, const char *t1, const char *t2, int longtail)
{
    u32 p = ((u32)vm.loader_cs << 4) + __builtin_offsetof(struct stub_data, path);
    u32 t = ((u32)vm.loader_cs << 4) + __builtin_offsetof(struct stub_data, tail), i, n = 0;
    for (i = 0; path[i] && i < 79; i++)
        vm_wr8(p + i, (u8)path[i]);
    vm_wr8(p + i, 0);
    for (i = 0; t1[i] && n < 126; i++)
        vm_wr8(t + 1 + n++, (u8)t1[i]);
    for (i = 0; t2[i] && n < 126; i++)
        vm_wr8(t + 1 + n++, (u8)t2[i]);
    vm_wr8(t, (u8)(longtail ? 127 : n));        /* (127: the rest is in the environment's CMDLINE, agent.c) */
    vm_wr8(t + 1 + n, 0x0D);
}

/* Headless: between jobs, the DOS server's calls (kernel/dos/dos.c, EAX =
   3); then the agent's next command (kernel/dos/agent.c), or a halt until
   one comes (EAX = 2), or glos exit. INT 29h traps only while a command
   runs, for the capture. */
static void vm_agent_next(struct trapframe *tf, u32 result)
{
    struct agent_exec x;
    int r;
    if (!agent_vm_capturing()) {
        u32 regs = ((u32)vm.loader_cs << 4) + __builtin_offsetof(struct stub_data, dregs);
        if (dos_vm_next(result == 0xFFFFFFFEu, regs)) {
            tf->eax = 3;
            return;
        }
        result = 0xFFFFFFFFu;
        /* No job before GLOS.CFG's first read is over: the DOS server's transfer buffer is still DOS's block
           till then, and a program started meanwhile loads 32 KB higher; a TSR among them is left above a
           32 KB hole once the buffer goes (mempage's ag-refused, 2026-11-09, under host load). The settings
           thread's release kicks the stub, which frees the buffer above (dos_vm_next) before the job. At
           most 10 s after the start, or after DOS's last answer, in case DOS never answers: the settings may
           set a mode between their reads, and a video BIOS's mode set may take seconds (it clears the card's
           memory: 86Box's G400, display modes M6), which isn't DOS failing to answer. */
        if (!kcfg_settled()) {
            static u8 warned;
            u32 now = timer_ticks(), from = dos_answered_at();
            /* (10 s of the 1024 Hz tick; from may be a tick ahead of now, its low bit set: a signed difference) */
            if (now < 10240u || (from && (s32)(now - from) < 10240)) {
                tf->eax = 2;
                return;
            }
            if (!warned) {                      /* (once: a counter's wrap said it again every 256 asks) */
                warned = 1;
                kprintf("GLOS-WARN agent-start cfg=unsettled\n");
            }
        }
    }
    if (result == 0xFFFFFFFEu) {                /* (a call the agent asked for: what DOS said) */
        u32 regs = ((u32)vm.loader_cs << 4) + __builtin_offsetof(struct stub_data, dregs);
        agent_vm_answer(vm_rd16(regs), vm_rd16(regs + 16) & 1);
    }
    r = agent_vm_next(result, cmdcom_path() ? cmdcom_path() : vm.bi->comspec, &x);
    if (r == 3) {                               /* a job's drive or folder, before its EXEC (M9) */
        u32 sd = (u32)vm.loader_cs << 4, regs = sd + __builtin_offsetof(struct stub_data, dregs), i;
        u16 v[8];
        if (x.dos_path) {                       /* (in the stub's path buffer, which its EXEC fills after) */
            for (i = 0; x.dos_path[i] && i < 79; i++)
                vm_wr8(sd + __builtin_offsetof(struct stub_data, path) + i, (u8)x.dos_path[i]);
            vm_wr8(sd + __builtin_offsetof(struct stub_data, path) + i, 0);
            x.dos.ds = vm.loader_cs;
            x.dos.dx = (u16)__builtin_offsetof(struct stub_data, path);
        }
        v[0] = x.dos.ax, v[1] = x.dos.bx, v[2] = x.dos.cx, v[3] = x.dos.dx;
        v[4] = x.dos.si, v[5] = x.dos.di, v[6] = x.dos.ds, v[7] = x.dos.es;
        for (i = 0; i < 8; i++) {
            vm_wr8(regs + i * 2, (u8)v[i]);
            vm_wr8(regs + i * 2 + 1, (u8)(v[i] >> 8));
        }
        tf->eax = 3;
        return;
    }
    if (vm.vme)
        agent_vm_traps();
    if (r < 0 && app_count()) {                 /* glos exit: the apps end first (asked to, then ended: app.c) */
        app_exit_turn();
        r = 0;
    }
    if (r < 0 && ndm_ending_wait()) {           /* (#89) then the machines they ended, their own ends done (lent
                                                   ranges, VDS locks, the app's end): asked again a little later */
        vm_idle(timer_ticks() + 8);
        r = 0;
    }
    if (r < 0) {
        vm_go(tf, agent_exit_code());           /* (glos restart: AGENT_RESTART, the stub's soft restart) */
        return;
    }
    if (r > 0)
        stub_exec(x.path, x.t1, x.t2, x.longtail);
    tf->eax = r > 0 ? 1 : 2;
}

/* What the stub does next: the agent's (vm_agent_next), with what came of
   the last thing it did. (GLOS is always the shell and the agent in the
   system VM: the loader sets BI_F_AGENT whenever it sets BI_F_VM.) */
static void vm_next(struct trapframe *tf, u32 result)
{
    display_vm_turn();                          /* the desktop's mode set or given up (gfx/display.c) */
    nds_vm_turn();                              /* the screen machine's BIOS calls (ndscreen.c, N6f) */
    app_vm_turn();                              /* apps' calls into the system VM, now that it is idle (M6) */
    bdisk_vm_turn();                            /* disks' sectors read and written (disk/bdisk.c) */
    vm_agent_next(tf, result);
}

static void vm_call(struct trapframe *tf)
{
    u32 fn = tf->eax & 0xFFFF, arg = tf->ebx;
    tf->eip = (tf->eip + 2) & 0xFFFF;
    switch (fn) {
    case GLOS_CALL_LEAVE:
        vm_leave(arg);
    case GLOS_CALL_RESIDENT:
        tf->eax = vm_resident((u16)arg);
        break;
    case GLOS_CALL_DOWN:
        vm_down(tf, (u16)arg);
        break;
    case GLOS_CALL_NEXT:
        if (vm.indos && vm_rd8(vm.indos)) {     /* nothing is in DOS when the stub asks. A program killed inside */
            kprintf("GLOS-VM indos=reset was=%u\n", vm_rd8(vm.indos));  /* DOS leaves the flag set (FreeDOS */
            vm_wr8(vm.indos, 0);                /* counts one call's end; MS-DOS zeroes it itself) */
        }
        session_stub_next();
        cmdcom_stub_asks();                     /* (no COMMAND.COM of GLOS's runs any more) */
        vm_next(tf, arg);
        break;
    default:
        tf->eax = 0xFFFFFFFFu;
    }
}

/* ---- #GP: the instruction at CS:IP */

static u32 *seg_reg(struct trapframe *tf, u8 seg)
{
    switch (seg) {
    case 0: return &tf->v86_es;
    case 1: return &tf->cs;
    case 2: return &tf->ss;
    case 4: return &tf->v86_fs;
    case 5: return &tf->v86_gs;
    default: return &tf->v86_ds;
    }
}

static void step_index(u32 *r, int step, int wide)
{
    if (wide)
        *r += (u32)step;
    else
        SET16(*r, *r + (u32)step);
}

static void string_io(struct trapframe *tf, const struct v86insn *in)
{
    u32 port = tf->edx & 0xFFFF, w = in->width, n = 1, i, j, v;
    int step = (tf->eflags & 0x400) ? -(int)w : (int)w, wide = in->adsize == 4;

    if (in->rep)
        n = wide ? tf->ecx : (tf->ecx & 0xFFFF);
    for (i = 0; i < n; i++) {
        if (in->kind == V86_INS) {
            v = vdev_in((u16)port, (int)w);
            for (j = 0; j < w; j++)
                vm_wr8(vm_lin(tf->v86_es, tf->edi + j), (u8)(v >> (8 * j)));
            step_index(&tf->edi, step, wide);
        } else {
            u32 seg = *seg_reg(tf, in->seg);
            for (v = 0, j = 0; j < w; j++)
                v |= (u32)vm_rd8(vm_lin(seg, tf->esi + j)) << (8 * j);
            vdev_out((u16)port, v, (int)w);
            step_index(&tf->esi, step, wide);
        }
    }
    if (in->rep) {
        if (wide)
            tf->ecx = 0;
        else
            SET16(tf->ecx, 0);
    }
}

/* GLOS's INT 2Fh (M4c): the DPMI host's 1687h, the XMS server's 4300h and
   4310h, a real yield for 1680h, and never Windows (1600h, 160Ah), answered
   at the bottom of the IVT's chain, as a DPMI host or an XMS driver that is
   a TSR answers them. A program that hooks INT 2Fh after GLOS started (a
   debugger wrapping the DPMI entry, lDebugX; DOSLFN) sees these calls first,
   as it would under HDPMI or CWSDPMI; anything else goes on down the chain.
   The vector points at an ARPL in GLOS's own PSP (BI_INT2F_PSP), which stays
   where it is below 640K whether or not the stub moves into a page of upper
   memory, and the leave puts the old vector back (int2f_unhook). */
static u32 int2f_lin(void) { return (vm.bi->int2f_entry >> 16) * 16 + (vm.bi->int2f_entry & 0xFFFF); }

static void int2f_hook(void)
{
    u32 i;
    vm.int2f_prev = vm_rd32(0x2F * 4);
    vm_wr8(int2f_lin(), 0x63);                  /* ARPL: #UD in V86 mode, the kernel's trap */
    vm_wr8(int2f_lin() + 1, 0xC0);
    for (i = 0; i < 4; i++)
        vm_wr8(0x2F * 4 + i, (u8)(vm.bi->int2f_entry >> (i * 8)));
}

/* The old vector back at the leave, where GLOS's is still the vector. Hooked
   over (DOSLFN, loaded under GLOS and resident), the chain is left as it is:
   no DOS runs after GLOS (the stub stops the PC, or a soft restart puts the
   BIOS's vectors back: vm_leave), so nothing calls it again. (GLOS.EXE made
   the ARPL a JMP FAR to the old handler and kept its PSP resident, for the
   DOS it went back to: hosted mode's end, step 7d.) */
static void int2f_unhook(void)
{
    u32 ours = vm.bi->int2f_entry, v = vm.int2f_prev, i;
    if (!v || vm_rd32(0x2F * 4) != ours)
        return;                                 /* (never hooked: GLOS left before RESIDENT; or hooked over) */
    for (i = 0; i < 4; i++)
        vm_wr8(0x2F * 4 + i, (u8)(v >> (i * 8)));
}

static void vm_int2f(struct trapframe *tf)
{
    u32 ax = tf->eax & 0xFFFF, f;
    if (ax == 0x1687) {
        dpmi_1687(tf);
    } else if (ax == 0x4300) {
        SETLO(tf->eax, 0x80);
    } else if (ax == 0x4310) {
        tf->v86_es = vm.loader_cs;
        SET16(tf->ebx, vm.bi->bp_xms_off - 5);
    } else if (ax == 0x1680) {                  /* a real yield (§13): the kernel's threads run. AL */
        thread_yield();                         /* stays 80h, "not supported", as on plain DOS: DJGPP's */
                                                /* uclock() takes AL=0 for Windows 9x and waits for a */
                                                /* BIOS tick, forever if called with interrupts off */
    } else if (ax == 0x1600) {                  /* never Windows (§13); 160Ah: AX as it was */
        SETLO(tf->eax, 0);
    } else if ((ax >> 8) == 0x15 && vdos_mscdex(tf)) {
        ;                                       /* (MSCDEX's, natively with CD drives: mscdex.c) */
    } else if (ax != 0x160A) {
        tf->cs = vm.int2f_prev >> 16;           /* on down the chain, the INT's frame as it is */
        tf->eip = vm.int2f_prev & 0xFFFF;
        return;
    }
    tf->eip = pop16(tf);                        /* IRET */
    tf->cs = pop16(tf);
    f = pop16(tf);
    flags_apply(tf, (f & ~FL_ARITH) | (tf->eflags & FL_ARITH), 0);    /* the answer's flags, the caller's IF */
}

/* INT 10h 00h or 4F02h, a mode set, made for the program as a nested call,
   so that its return and the BIOS's answer are seen (rm_call tells glos
   shot): 1 if made. */
static int vbe_set(struct trapframe *tf, u32 next)
{
    struct rmregs r;
    memset(&r, 0, sizeof r);
    r.eax = tf->eax, r.ebx = tf->ebx, r.ecx = tf->ecx, r.edx = tf->edx;
    r.esi = tf->esi, r.edi = tf->edi, r.ebp = tf->ebp;
    r.ds = (u16)tf->v86_ds, r.es = (u16)tf->v86_es, r.fs = (u16)tf->v86_fs, r.gs = (u16)tf->v86_gs;
    r.ss = (u16)tf->ss;                         /* on the program's stack, as its INT would be */
    r.sp = (u16)tf->esp;
    r.flags = (u16)flags_image(tf);
    if (rm_call(0, &r, RM_INT, 0x10, 0, 0) != 0)
        return 0;
    tf->eax = r.eax, tf->ebx = r.ebx, tf->ecx = r.ecx, tf->edx = r.edx;
    tf->esi = r.esi, tf->edi = r.edi, tf->ebp = r.ebp;
    tf->v86_ds = r.ds, tf->v86_es = r.es, tf->v86_fs = r.fs, tf->v86_gs = r.gs;
    tf->eflags = (tf->eflags & ~FL_ARITH) | (r.flags & FL_ARITH);
    tf->eip = next;
    return 1;
}

/* A console job's program waits for a key at INT 16h (AH 0 or 10h) with none in the BIOS's buffer: apps' calls
   into the system VM are made meanwhile (M9; outside DOS, any but an EXEC or an end), and the INT is done again
   after a moment, so that the VM idles instead of spinning in the BIOS. 1 if so. */
/* INT 13h, the disk cache's while it is on (kernel/drv/cache.c): made as vbe_set makes a mode set, on the
   program's stack; 1 if the cache made it. */
static int int13(struct trapframe *tf, u32 next)
{
    struct rmregs r;
    memset(&r, 0, sizeof r);
    r.eax = tf->eax, r.ebx = tf->ebx, r.ecx = tf->ecx, r.edx = tf->edx;
    r.esi = tf->esi, r.edi = tf->edi, r.ebp = tf->ebp;
    r.ds = (u16)tf->v86_ds, r.es = (u16)tf->v86_es, r.fs = (u16)tf->v86_fs, r.gs = (u16)tf->v86_gs;
    r.ss = (u16)tf->ss;
    r.sp = (u16)tf->esp;
    r.flags = (u16)flags_image(tf);
    if (!cache_int13(0, &r, RM_INT))
        return 0;
    tf->eax = r.eax, tf->ebx = r.ebx, tf->ecx = r.ecx, tf->edx = r.edx;
    tf->esi = r.esi, tf->edi = r.edi, tf->ebp = r.ebp;
    tf->v86_ds = r.ds, tf->v86_es = r.es;
    tf->eflags = (tf->eflags & ~FL_ARITH) | (r.flags & FL_ARITH);
    tf->eip = next;
    return 1;
}

/* A console job's INT 10h, however it is called (session.c arms it, display_console_trap() takes it away).
   MS-DOS 7.1's console driver writes with PUSHF, CALL FAR through the vector at 0040h, which no INT trap sees:
   the character went to the card's BIOS, whose look at the VGA made the job full-screen (bench-g400, the G400's
   BIOS in a VESA mode: 2026-11-11). While such a job runs the vector is GLOS's: INT 10h, IRET in the stub's own
   segment (the end of its COMSPEC buffer). The INT traps there like any other, is answered as the program's
   own would be (soft_int), or goes on to the handler the vector had. */
#define STUB_INT10 ((u32)__builtin_offsetof(struct stub_data, comspec) + 72)
static u32 int10_old;                           /* the vector as it was; 0: not hooked */
static u32 int10_was;                           /* ... the last one it was (kept when unhooked: soft_int's guard) */

void vm_int10_hook(int on)
{
    u32 sd = (u32)vm.loader_cs << 4, ours = (u32)vm.loader_cs << 16 | STUB_INT10, i;
    if (on && !int10_old) {
        for (i = 0; i < 72 && vm_rd8(sd + __builtin_offsetof(struct stub_data, comspec) + i); i++)
            ;
        if (i >= 70)
            return;                             /* (a COMSPEC so long that the buffer has no room: not hooked) */
        vm_wr8(sd + STUB_INT10, 0xCD);
        vm_wr8(sd + STUB_INT10 + 1, 0x10);
        vm_wr8(sd + STUB_INT10 + 2, 0xCF);
        int10_old = int10_was = vm_rd32(0x40);
        for (i = 0; i < 4; i++)
            vm_wr8(0x40 + i, (u8)(ours >> (8 * i)));
    } else if (!on && int10_old) {
        if (vm_rd32(0x40) == ours)              /* (a program that hooked it over GLOS's has put GLOS's back) */
            for (i = 0; i < 4; i++)
                vm_wr8(0x40 + i, (u8)(int10_old >> (8 * i)));
        int10_old = 0;
    }
}

/* (2026-12-14, bench A) The stub's own INT 10h with no console job's hook armed: reached through a vector that still
   points here (one of GLOS's taken for a program's), reflected through the vector it would come back here for ever,
   its frames down the stack over DOS's low memory (TERM's first ROM-font call: the system VM spinning, then "no low
   memory"). On to the BIOS's as it was, or none. Kept out of soft_int, the path every INT takes (cold: its code
   off the hot layout). */
static __attribute__((noinline, cold)) void int10_loop(struct trapframe *tf, u32 next, u32 ax)
{
    static u8 said;
    if (!said++)
        kprintf("GLOS-WARN int10-loop psp=%04x ax=%04x: the stub's INT 10h unhooked, on to %08x\n",
                vm_current_psp(), ax, int10_was);
    if (!int10_was || int10_was == ((u32)vm.loader_cs << 16 | STUB_INT10)) {
        tf->eip = next;                         /* (nothing to go on to: its IRET returns, the call unanswered) */
        return;
    }
    push16(tf, flags_image(tf));
    push16(tf, tf->cs);
    push16(tf, next);
    current->vif = 0;
    tf->eflags &= ~(FL_TF | FL_AC);
    tf->cs = int10_was >> 16;
    tf->eip = int10_was & 0xFFFF;
}

/* (#87, 2026-12-13, the power-management plan: an idling DOS program's CPU let rest) An empty INT 16h AH=01h/11h
   (the BIOS's buffer empty: 41Ah = 41Ch): after IDLE_POLLS of them within one of the timer's ticks, a program idling
   on the keyboard, the VM waits for the next tick or anything for it (vm_idle), so that GLOS's idle thread halts the
   CPU meanwhile; then the BIOS answers as ever. A key, or a new tick, begins the count again. The VM's own thread
   alone; not in a direct-mode session (its INT 16h is the BIOS's, redirected: vm_int16_route). A game's few looks a
   frame never reach it (a machine's the same rule: ndm.c's KB_POLLS, #86). */
#define IDLE_POLLS 8u

static void idle_poll(struct trapframe *tf)
{
    static u32 tick, polls;
    u32 ah = (tf->eax >> 8) & 0xFF, now;

    if ((ah != 0x01 && ah != 0x11) || vm.direct || current != vm.thread)
        return;
    if (vm_rd16(0x41A) != vm_rd16(0x41C)) {
        polls = 0;
        return;
    }
    now = timer_ticks();
    if (now != tick)
        tick = now, polls = 0;
    if (++polls >= IDLE_POLLS) {
        vdos_idle_flush();                      /* (U7: a stick's writes out, a second after them) */
        vm_idle(now + 1);
    }
}

/* (#87) INT 16h's way with VME, decided here alone: trapped, so that a program idling on AH=01h/11h reaches GLOS's
   idle (idle_poll) and a console job's key waits are served (key_wait, agent.c); straight through the IVT
   (redirected) only in a direct-mode session with no console job, its INT 16h the BIOS's at full speed (at IOPL 3 a
   trapped one would also take the IDT's gate). Called at the VM's start, by vm_direct and by agent_vm_traps. */
void vm_int16_route(void)
{
    if (vm.vme)
        cpu_int_redirect(0x16, vm.direct && !agent_vm_console_job());
}

static int key_wait(struct trapframe *tf, u32 at)
{
    u32 ah = (tf->eax >> 8) & 0xFF;
    if (!agent_vm_console() || (ah != 0x00 && ah != 0x10) || vm_rd16(0x41A) != vm_rd16(0x41C))
        return 0;
    if (!vm.indos || !vm_rd8(vm.indos))
        app_vm_idle_turn(0);
    if (vm_rd16(0x41A) != vm_rd16(0x41C))
        return 0;                               /* (a key came meanwhile: the BIOS has it for the program) */
    tf->eip = at;
    vm_idle(timer_ticks() + 8);
    return 1;
}

/* DOS's critical error (INT 24h: a disk it can't read, a drive that isn't ready): its shell's handler asks at
   the PC's keyboard, Abort, Retry or Fail, and all of DOS waits for the answer. Where nobody is there to give
   one, the answer is Fail, here and at once: in GLOS's own work with DOS (SFTP, the settings' file, a listing:
   the stub's calls), in an app's DOS calls (its prompt would be under the desktop), and in a job run for SSH
   with its output kept and no console of its own. A program somebody runs at the PC, full-screen or in a
   terminal's window, is asked as ever. 1: answered (AL 3), the handler not called. (2026-11-12: an SFTP read of
   a floppy with a bad sector stopped bench-g400 so; an unformatted partition does the same.) */
/* A hard disc that DOS could not read or write (the twenty-third gate, 2026-11-20: drive C: "not ready" in the
   middle of a write on the 486DX2's profile, the BIOS having waited out its timeout, never explained): how the
   interrupts stood when DOS gave up, for whoever reads the log. The virtual controller's requests, in service
   and masks; the lines a physical interrupt raised that the program has not ended; the physical controller's
   mask as the kernel has it, and its own requests and in service (asked of the chips); the first IDE
   channel's status by its second register, which takes no interrupt back; the BIOS's "the disc has
   interrupted" byte; the virtual interrupt flag. The first few times only. */
static void disk_state(void)
{
    static u8 said;
    u8 irr0, irr1, isr0, isr1;
    if (said >= 4)
        return;
    said++;
    outb(0x20, 0x0A), irr0 = inb(0x20);
    outb(0xA0, 0x0A), irr1 = inb(0xA0);
    outb(0x20, 0x0B), isr0 = inb(0x20);
    outb(0xA0, 0x0B), isr1 = inb(0xA0);
    outb(0x20, 0x0A), outb(0xA0, 0x0A);         /* (requests again: what a read of the chips gives by default) */
    kprintf("GLOS-DISK state virtual irr=%02x%02x isr=%02x%02x imr=%04x inflight=%04x physical mask=%04x chips=%02x%02x"
            " irr=%02x%02x isr=%02x%02x ide=%02x bios=%02x vif=%u\n", vm.pic.p[1].irr, vm.pic.p[0].irr, vm.pic.p[1].isr,
            vm.pic.p[0].isr, vpic_imr(&vm.pic), vm.pic.inflight, vm.phys_mask, inb(0xA1), inb(0x21), irr1, irr0, isr1,
            isr0, inb(0x3F6), vm_rd8(0x48E), current->vif);
}

static int critical_error(struct trapframe *tf)
{
    u32 ah = (tf->eax >> 8) & 0xFF, al = tf->eax & 0xFF;
    u16 psp = vm_current_psp();
    if (psp != vm.loader_psp && !app_vm_psp() && !agent_vm_unattended())
        return 0;
    if (!(ah & 0x08)) {                         /* (Fail isn't offered: DOS would make it Abort, the program's end) */
        kprintf("GLOS-DOS critical ah=%02x al=%02x code=%02x psp=%04x answer=asked\n", ah, al, tf->edi & 0xFF, psp);
        kprintf_flush(1);                       /* (said at once: an Abort answered there ends the program, and if
                                                   that is GLOS's own, GLOS, with the log's held lines unsaid) */
        return 0;
    }
    kprintf("GLOS-DOS critical ah=%02x drive=%c code=%02x psp=%04x answer=fail\n", ah, ah & 0x80 ? '-' : (char)('A' + al),
            tf->edi & 0xFF, psp);
    if (!(ah & 0x80) && al >= 2)
        disk_state();
    tf->eax = (tf->eax & ~0xFFu) | 3;
    return 1;
}

static void soft_int(struct trapframe *tf, u8 n, u32 next, u32 at)
{
    u32 ax = tf->eax & 0xFFFF;
    vm.n_int++;
    switch (n) {
    case 0x16:
        if (key_wait(tf, at))
            return;
        idle_poll(tf);                          /* (#87) */
        break;
    case 0x28:                                  /* DOS idle, waiting for console input (functions 01h-0Ch): an */
        if (agent_vm_console())                 /* app's calls above 0Ch are made meanwhile (M9, console jobs) */
            app_vm_idle_turn(1);
        break;
    case 0x10:
        if (display_quiet(&tf->eax, &tf->ebx, &tf->ecx, &tf->edx, app_vm_psp() != 0)) {
            tf->eip = next;                     /* the desktop has the screen: nothing of the BIOS's on it */
            return;
        }                                       /* a mode set, for glos shot (kernel/dos/shot.c): made for the */
        if (ax == 0x4F02 || !(ax >> 8)) {       /* program, so that its end and its answer are seen */
            u32 v = vm_rd32(0x40);
            if ((v >> 16) >= 0xC000 || v == ((u32)vm.loader_cs << 16 | STUB_INT10)) {
                if (vbe_set(tf, next))
                    return;
            } else {                            /* (2026-12-24, DOS-Ports' Car & Driver host) A program's own hook
                                                   in the vector (a TSR's, a DPMI host's callback): the INT goes
                                                   through it as the CPU makes it, its frame the program's. Made
                                                   by vbe_set, its return was GLOS's stub, as a DPMI client's
                                                   0300h's is, and the host (which hooks INT 10h to keep the game's
                                                   own mode sets off its Glide window, its OVL's own BIOS calls
                                                   passed on) took the game's for its OVL's: mode 12h over 111h */
                session_video();
                shot_int10_unseen();            /* (its end unseen: glos shot asks the BIOS at its next) */
            }
        }
        if (int10_old) {                        /* (a console job's: on to the handler the vector had, not through */
            push16(tf, flags_image(tf));        /* the vector, which is GLOS's stub: vm_int10_hook) */
            push16(tf, tf->cs);
            push16(tf, next);
            current->vif = 0;
            tf->eflags &= ~(FL_TF | FL_AC);
            tf->cs = int10_old >> 16;
            tf->eip = int10_old & 0xFFFF;
            return;
        }
        if ((tf->cs & 0xFFFF) == vm.loader_cs && ((next - 2) & 0xFFFF) == STUB_INT10) {
            int10_loop(tf, next, ax);           /* (rare: out of soft_int's hot path) */
            return;
        }
        break;
    case 0x15:
        if (vm_int15(tf, next))
            return;
        break;
    case 0x13:
        if (int13(tf, next))
            return;
        break;
    case 0x29:
        if (agent_vm_int29(tf)) {
            tf->eip = next;
            return;
        }
        break;
    case 0x24:
        if (critical_error(tf)) {
            tf->eip = next;
            return;
        }
        /* fall through */
    case 0x1C:
    case 0x23:
        if (dpmi_passup(tf, n, next))
            return;
        break;
    case 0x20:
        stub_end_watch(tf, 0x20FF);
        session_terminate();
        break;
    case 0x21:
        if (dctx && (vm.bi->flags & BI_F_DPMITRACE)) {     /* a client's own real-mode code, too */
            static u32 n21;
            if (n21++ < 200)
                kprintf("GLOS-DPMI v86-int21 ax=%04x bx=%04x cx=%04x dx=%04x ds=%04x es=%04x from=%04x:%04x\n", ax,
                        tf->ebx & 0xFFFF, tf->ecx & 0xFFFF, tf->edx & 0xFFFF, tf->v86_ds & 0xFFFF,
                        tf->v86_es & 0xFFFF, tf->cs & 0xFFFF, tf->eip & 0xFFFF);
        }
        switch (agent_vm_stdin(tf)) {           /* a job's console input from its app (API 2.0's JOB) */
        case 1:
            tf->eip = next;
            return;
        case 2:                                 /* nothing written yet: apps' own DOS calls meanwhile, as at a */
            if (!vm.indos || !vm_rd8(vm.indos)) /* console job's wait for a key */
                app_vm_idle_turn(0);
            tf->eip = at;
            vm_idle(timer_ticks() + 8);
            return;
        }
        agent_vm_int21(tf);
        if ((ax >> 8) == 0x31)
            dpmi_tsr_seen();
        if ((ax >> 8) == 0x4B)
            session_exec(tf);
        if ((ax >> 8) == 0x4D)
            session_exit_code();
        if ((ax >> 8) == 0x4B && (ax & 0xFF) <= 1)
            vm_exec_snap();
        if ((ax >> 8) == 0x4C || (ax >> 8) == 0x00)
            stub_end_watch(tf, ax);
        if ((ax >> 8) == 0x4C || (ax >> 8) == 0x00)
            session_terminate();
        if ((ax >> 8) == 0x4C || (ax >> 8) == 0x00)
            dpmi_dos_exit(tf, n, next);         /* a DPMI client's program ending (may not come back) */
        break;
    }
    if ((n == 0x20 || n == 0x21) && vdos_on()) {
        vdos_int(tf, n, next, at, 0);           /* (a native boot: GLOS's own DOS) */
        return;
    }
    vm_int(tf, n, next);
}

/* The short way for what a CPU without VME traps V86 code for all the time: CLI, STI, PUSHF, POPF and IRET
   (16 bits wide, no prefix) with nothing to do but the instruction itself. DOS's own code is full of them: its
   plainest call is sixteen such traps on a 486DX2, each of which went the whole way round (the instruction
   fetched and decoded, the log pumped, the scheduler asked, the VM's return gone through): a DOS call there
   cost a session nine times what it costs on plain DOS (tests/dos/doscalls.c, 2026-11-20). 1: done, straight
   back to the program. 0: the long way, which is taken whenever something waits on it: an interrupt for the
   flag this would set, work or a kill for the VM, direct mode. */
int vm_gp_fast(struct trapframe *tf)
{
    u32 ip = tf->eip & 0xFFFF, sp, f;
    if (vm.vme || vm.direct || slots[0] || slots[1] || vm.kill_req || current != vm.thread)
        return 0;
    switch (vm_rd8(vm_lin(tf->cs, ip))) {
    case 0xFA:
        current->vif = 0;
        break;
    case 0xFB:
        if (vpic_pending(&vm.pic))
            return 0;
        current->vif = 1;
        break;
    case 0x9C:
        push16(tf, flags_image(tf));
        break;
    case 0x9D:
        sp = tf->esp & 0xFFFF;
        f = vm_rd16(vm_lin(tf->ss, sp));
        if ((f & FL_IF) && vpic_pending(&vm.pic))
            return 0;
        flags_apply(tf, pop16(tf), 0);
        break;
    case 0xCF:
        sp = tf->esp & 0xFFFF;
        f = vm_rd16(vm_lin(tf->ss, sp + 4));
        if ((f & FL_IF) && vpic_pending(&vm.pic))
            return 0;
        ip = pop16(tf);
        tf->cs = pop16(tf);
        flags_apply(tf, pop16(tf), 0);
        tf->eip = ip;
        vm.n_gp++;
        return 1;
    default:
        return 0;
    }
    tf->eip = (ip + 1) & 0xFFFF;
    vm.n_gp++;
    return 1;
}

static void vm_gp(struct trapframe *tf)
{
    struct v86insn in;
    u8 b[V86_MAX_LEN];
    u32 ip = tf->eip & 0xFFFF, next, port, v, i;

    for (i = 0; i < V86_MAX_LEN; i++)
        b[i] = vm_rd8(vm_lin(tf->cs, ip + i));
    v86_decode(b, V86_MAX_LEN, &in);
    next = (ip + in.len) & 0xFFFF;
    port = in.port_dx ? (tf->edx & 0xFFFF) : in.imm;
    vm.n_gp++;

    switch (in.kind) {
    case V86_CLI:
        current->vif = 0;
        break;
    case V86_STI:
        current->vif = 1;
        /* STI; HLT with an IRQ pending: the IRQ wakes the HLT at once. */
        if (vpic_pending(&vm.pic) && vm_rd8(vm_lin(tf->cs, next)) == 0xF4)
            next = (next + 1) & 0xFFFF;
        break;
    case V86_PUSHF:
        if (in.opsize == 4)
            push32(tf, flags_image(tf));
        else
            push16(tf, flags_image(tf));
        break;
    case V86_POPF:
        flags_apply(tf, in.opsize == 4 ? pop32(tf) : pop16(tf), in.opsize == 4);
        break;
    case V86_IRET:
        if (in.opsize == 4) {
            next = pop32(tf) & 0xFFFF;
            tf->cs = pop32(tf) & 0xFFFF;
            flags_apply(tf, pop32(tf), 1);
        } else {
            next = pop16(tf);
            tf->cs = pop16(tf);
            flags_apply(tf, pop16(tf), 0);
        }
        break;
    case V86_HLT:
        tf->eip = next;
        vm.idle_agent = (tf->cs & 0xFFFF) == vm.loader_cs;     /* the stub, waiting for a command */
        vm.idle_cmd = (u8)cmdcom_waits((u16)tf->cs);            /* ... or a COMMAND.COM of GLOS's, for its session */
        /* DOS at its idle: GLOS's shell may start (AUTOEXEC.BAT first, where GLOS is DOS's shell), the desktop up
           or not. Said only with the screen's notice below, a desktop there from the start ([display] mode) held
           AUTOEXEC.BAT back until the desktop went: a native GLOS's PATH and BLASTER, minutes late (loopa-display
           natively, 2026-11-25). */
        if (vm.idle_agent && !agent_busy())
            lcon_ready();
        if (vm_idle_headless()) {
            vm.notice_due = 0;
            vcon_notice();
        }
        /* The stub's wait between jobs. An app's call into the VM wakes it: the call is made from here, and the
           wait goes on, where the stub was sent back to ask what next (to its loop's top, into the kernel for
           the question, out with "nothing", STI, HLT: five trips between V86 code and the kernel for every DOS
           call of an app, a third of what such a call cost a 486 over a program's own; 2026-11-20). Whatever
           else ended the wait goes back to the stub as before. */
        vdos_idle_flush();                      /* (U7: what volumes' writes left for later, out when due: a stick
                                                   taken out a second after its last write is whole) */
        for (;;) {
            vm_idle(0);
            if (!vm.idle_agent || !app_vm_pending() || vm.kill_req || vm.reboot_req || vdos_flush_wanted()
                || (vm.notice_due && vm_idle_headless()) || vm_work_due()
                || (current->vif && vpic_pending(&vm.pic)) || agent_vm_wake_pending() || display_vm_pending()
                || bdisk_vm_pending() || nds_vm_pending())
                break;                          /* (other work for the VM has its turn by the stub's asking, as it had) */
            vm.idle_agent = 0;                  /* (the VM is not idle while it makes the call) */
            vm.idle_cmd = 0;
            app_vm_turn();
            vm.idle_agent = 1;
        }
        if (vm.reboot_req) {
            vm.reboot_req = 0;
            if (vm_idle_headless() && !ndm_busy()) {    /* (still nothing running; N6g.5: no machine's job) */
                kprintf("GLOS-REBOOT source=cad\n");
                power_flush("cad");
                kprintf_flush(1);
                vm_quiet_for_reset();
                cpu_reboot();
            }
        }
        vm.idle_agent = 0;
        vm.idle_cmd = 0;
        return;
    case V86_INT:
        soft_int(tf, in.imm, next, ip);
        return;
    case V86_IN:
        vdev_from = tf;
        v = vdev_in((u16)port, in.width);
        if (in.width == 1)
            SETLO(tf->eax, v);
        else if (in.width == 2)
            SET16(tf->eax, v);
        else
            tf->eax = v;
        break;
    case V86_OUT:
        vdev_from = tf;
        v = in.width == 1 ? (tf->eax & 0xFF) : in.width == 2 ? (tf->eax & 0xFFFF) : tf->eax;
        vdev_out((u16)port, v, in.width);
        break;
    case V86_INS:
    case V86_OUTS:
        string_io(tf, &in);
        break;
    case V86_PRIV:                              /* MOV CRn, LMSW, LGDT...: no way to emulate */
        kprintf("GLOS-WARN v86-priv at=%04x:%04x op=0f%02x\n", tf->cs, ip, in.imm);
        vm.kill_reason = "priv";
        if (!vm_try_kill(tf, 1))
            panic("v86-priv", tf);
        return;
    default:                                    /* a segment limit: a real-mode CPU raises INT 0Dh */
        vm_int(tf, 0x0D, ip);
        return;
    }
    tf->eip = next;
}

/* A CPU exception in V86 code while the loader's stub is DOS's current program, said with the bytes where it
   happened before it goes through the program's vector: DOS's own handler of a divide error or an invalid opcode
   ends the current program, which is then the stub's (stub_end_watch says that next). The 486's stub-end of
   2026-11-30 was one: the timer's vector written over by the kernel (sshd.c's sftp_of). */
static void glos_fault_said(const struct trapframe *tf)
{
    static u32 said;
    u32 at = vm_lin(tf->cs, tf->eip & 0xFFFF);
    if (!vm.loader_psp || vm_current_psp() != vm.loader_psp || said >= 8)
        return;
    said++;
    kprintf("GLOS-VM fault in GLOS's own vec=%u at=%04x:%04x ss:sp=%04x:%04x bytes=%02x %02x %02x %02x %02x %02x %02x %02x"
            " vector=%04x:%04x\n", tf->vec, tf->cs & 0xFFFF, tf->eip & 0xFFFF, tf->ss & 0xFFFF, tf->esp & 0xFFFF,
            vm_rd8(at), vm_rd8(at + 1), vm_rd8(at + 2), vm_rd8(at + 3), vm_rd8(at + 4), vm_rd8(at + 5),
            vm_rd8(at + 6), vm_rd8(at + 7), vm_rd16(tf->vec * 4 + 2), vm_rd16(tf->vec * 4));
    kprintf_flush(1);
}

void vm_exception(struct trapframe *tf)
{
    u32 ip = tf->eip & 0xFFFF;
    if (tf->vec == 0 || tf->vec == 4 || tf->vec == 5 || tf->vec == 7 || tf->vec == 12)
        glos_fault_said(tf);
    switch (tf->vec) {
    case 13:
        vm_gp(tf);
        return;
    case 14:
        if (display_vga_fault(read_cr2()))
            return;                             /* the VGA's memory, a console job's program's: full-screen (M9) */
        panic("v86-exception", tf);
    case 6:
        if (tf->cs == vm.loader_cs && ip == vm.bi->bp_call_off) {
            vm_call(tf);
            return;
        }
        if (tf->cs == vm.loader_cs && ip == vm.bi->bp_xms_off) {
            xms_call(tf);
            tf->eip = (ip + 2) & 0xFFFF;
            return;
        }
        if (tf->cs == vm.bi->int2f_entry >> 16 && ip == (vm.bi->int2f_entry & 0xFFFF)) {
            vm_int2f(tf);
            return;
        }
        if (dpmi_v86_bp(tf))
            return;
        if (cmdcom_call(tf))                    /* (a COMMAND.COM of GLOS's asks what next: shell/cmdcom.c) */
            return;
        if (vdos_arpl(tf))                      /* (a native boot: INT 20h or 21h through its vector) */
            return;
        glos_fault_said(tf);
        vm_int(tf, 6, ip);
        return;
    case 19:                                    /* #XM: an unmasked SIMD exception (CR4.OSXMMEXCPT, cpu.c). Real-mode
                                                   code is given what plain DOS gives it, whose CR4 has the bit clear:
                                                   #UD, INT 6. (Through the vector table as a real-mode CPU would,
                                                   19 would be INT 13h, the disk's.) */
        glos_fault_said(tf);
        vm_int(tf, 6, ip);
        return;
    case 0: case 1: case 3: case 4: case 5: case 7: case 12:
        if (tf->vec == 1)
            dpmi_db_hit();                      /* a client's watchpoint met in V86 code is still a hit */
        vm_int(tf, (u8)tf->vec, ip);            /* as a real-mode CPU would */
        return;
    default:
        if (tf->vec >= 0x20) {                  /* INT n at IOPL 3 (direct mode), through a DPL-3 gate: */
            soft_int(tf, (u8)tf->vec, ip, (ip - 2) & 0xFFFF);  /* EIP is already past it */
            return;
        }
        panic("v86-exception", tf);
    }
}

/* ---- starting: the loader resumes in V86 mode at _vm_resume with SS, SP and
   DS as pm_enter saved them (bootinfo vm_state_off). */

/* Software INTs GLOS handles (supervisor.md §9.3): with VME, the rest go
   straight through the IVT. */
static const u8 trapped_ints[] = { 0x10, 0x15, 0x1C, 0x21, 0x23, 0x24 };       /* 10h: the video mode, for
                                                   glos shot; 1Ch/23h/24h: a DPMI client's (§14.4) */

static const u16 trapped_ports[] = { 0x20, 0x21, 0xA0, 0xA1, 0x60, 0x64, 0x70, 0x71, 0x92,
                                     0xCF8, 0xCF9, 0xCFA, 0xCFB, 0xCFC, 0xCFD, 0xCFE, 0xCFF };

/* The VM thread: the start frame onto the top of its stack, then into V86
   mode; it comes back only through traps. */
static void vm_thread_main(void *arg)
{
    struct trapframe *tf = vm_frame();
    (void)arg;
    cli();
    *tf = start_frame;
    vm_enter(tf);
}

void vm_start(struct bootinfo *bi)
{
    struct trapframe *tf = &start_frame;
    u8 *st = vm_ptr(bi->cs_base + bi->vm_state_off);
    u32 i, f;

    memcpy(bios_low, vm_ptr(0), sizeof bios_low);
    vm.bi = bi;
    agent_tables();                             /* (the agent's jobs, from the heap: before anything posts one) */
    vdos_init(bi);                              /* (no DOS under GLOS: its own answers INT 20h and 21h; vdos.c) */
    vm.indos = bi->indos;
    vm.sda = bi->sda;
    vm.loader_cs = (u16)(bi->cs_base >> 4);
    vm.a20 = bi->a20_initial ? 1 : 0;
    mm_vm_init(vm.a20);
    for (i = 0; i < ARRAY_SIZE(trapped_ports); i++)
        cpu_io_trap(trapped_ports[i], 1);

    dpmi_init();
    int2f_hook();
    vpic_reset(&vm.pic, 0x08, 0x70, (u16)bi->pic_mask);
    for (i = 0; i < 16; i++)
        if (!(kernel_lines & (1u << i)))
            set_irq_handler((int)i, vm_irq_line);
    set_irq_handler(1, vkbc_irq);
    set_irq_handler(12, vkbc_irq);
    vm.phys_mask = 0xFFFF;
    pic_init(IRQ_BASE_MASTER, IRQ_BASE_SLAVE, 0xFFFF);
    timer_start();
    vdev_init();
    vkbc_init();
    xms_init(bi);
    vm_sync_mask();
    if ((cpu_cr4_bits & 1) && !(bi->flags & BI_F_NOVME)) {
        vm.vme = 1;
        for (i = 0; i < 256; i++)
            cpu_int_redirect(i, 1);
        for (i = 0; i < ARRAY_SIZE(trapped_ints); i++)
            cpu_int_redirect(trapped_ints[i], 0);
        vm_int16_route();                       /* (#87: INT 16h trapped, the idle rule's) */
        cpu_set_cr4(1, 0);
    }

    memset(tf, 0, sizeof *tf);
    tf->eip = bi->vm_resume_off;
    tf->cs = vm.loader_cs;
    tf->eflags = FL_VM | FL_IF | 2;
    tf->ss = (u32)(st[0] | (st[1] << 8));
    tf->esp = (u32)(st[2] | (st[3] << 8));
    tf->v86_ds = tf->v86_es = (u32)(st[4] | (st[5] << 8));
    kprintf("GLOS-RING0 step=vm cs=%04x ss:sp=%04x:%04x a20=%u pic=%04x kbc=%02x vme=%u\n", vm.loader_cs,
            tf->ss, tf->esp, vm.a20, vpic_imr(&vm.pic), vkbc_cmd(), vm.vme);
    kprintf("GLOS-VM dos indos=%05x sda=%05x psp=%04x\n", vm.indos, vm.sda, vm_current_psp());
    if (bi->flags & BI_F_VERBOSE)
        vcon_start();                           /* (the log's lines on the text screen from here: vm/vcon.c) */
    vm.thread = thread_new("vm", PRIO_NORMAL, vm_thread_main, NULL, TU_VM);    /* (its virtual IF off: pm_enter's */
    if (!vm.thread)                             /* CLI; _vm_resume's POPF sets it) */
        panic("vm-thread", NULL);
    vm.thread->front = 1;
    dpmi_user_init(vm.thread);
    f = irq_save();
    thread_go(vm.thread);
    irq_restore(f);
}

/* ---- where things are (vm.h) */

static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

void vm_glos_home(char *out, u32 room)
{
    const char *p = vm.bi->cfg_path;
    u32 n = 0, last = 0, i;
    for (i = 0; p[i]; i++)
        if (p[i] == '\\' || p[i] == '/')
            last = i;
    if (p[0] && p[1] == ':' && last >= 2)
        for (; n < last && n + 1 < room; n++)
            out[n] = p[n] == '/' ? '\\' : up(p[n]);
    if (n == 2 && n + 1 < room)                 /* (GLOS.CFG in a drive's root: "C:\") */
        out[n++] = '\\';
    out[n] = 0;
    if (!n)
        ksnprintf(out, room, "%c:\\GLOS", vm_boot_drive());
}

char vm_boot_drive(void)
{
    char l = vm.bi->boot_drive >= 1 && vm.bi->boot_drive <= 26 ? (char)('A' + vm.bi->boot_drive - 1) : 0;
    if (!l && vm.bi->cfg_path[0] && vm.bi->cfg_path[1] == ':')
        l = up(vm.bi->cfg_path[0]);
    return l >= 'A' && l <= 'Z' ? l : 'C';
}
