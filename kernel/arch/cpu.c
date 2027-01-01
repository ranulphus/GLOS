/* GDT, IDT, TSS and the #DF task; trap dispatch and panic (supervisor.md §3,
 * §6). Exceptions and the physical IRQs have DPL-0 gates (INT3 and INTO
 * DPL 3); the other vectors are DPL-3 "fast gates" for DPMI clients' software
 * interrupts (M4a), so INT 21h and INT 31h from ring 3 arrive directly. */
#include "arch.h"
#include "../drv/ide.h"
#include "io.h"
#include "../include/pci.h"
#include "timer.h"
#include "kprintf.h"
#include "panicsave.h"
#include "mm.h"
#include "random.h"
#include "sched.h"
#include "pmc.h"
#include "dpmi.h"

struct tss {
    u32 link, esp0, ss0, esp1, ss1, esp2, ss2, cr3, eip, eflags, eax, ecx, edx, ebx;
    u32 esp, ebp, esi, edi, es, cs, ss, ds, fs, gs, ldt;
    u16 trap, iomap;
} __attribute__((packed));

extern char stub_base[];
extern void df_entry(void);
extern u32 fixup_eip, fixup_vec;
extern struct { u32 off; u16 sel; } __attribute__((packed)) ret_farptr;
extern u32 espfix_pending;
extern struct { u32 esp; u16 sel; } __attribute__((packed)) espfix_ptr;
static const u32 *ldt_base;
static u32 ldt_limit;

static u32 gdt[2 * 13] __attribute__((aligned(8)));     /* selectors 00h-60h */
static u32 idt[2 * 256] __attribute__((aligned(8)));
static u32 gdt_copy[ARRAY_SIZE(gdt)];                   /* for the #DF report */
/* The TSS's fixed part, the 32-byte VME redirection bitmap, the 8 KB I/O
   permission bitmap and its mandatory trailing FFh byte: three pages
   (supervisor.md §3.3). */
static u8 tss_area[3 * 4096] __attribute__((aligned(4096)));
#define TSS ((struct tss *)tss_area)
#define TSS_REDIR (tss_area + 104)
#define TSS_IOPB  (tss_area + 136)
#define TSS_LIMIT (136 + 8192)
/* The machines' and apps' map (iomap here: TSS_LIMIT + 1, as before it was): ports 0-3DFh, every one trapped but
   3DAh and 3BAh while a full-screen machine runs (cpu_io_status), then its own trailing FFh; a port past it is past
   the TSS's limit, trapped as every port was. (DOS-GL, 2026-12-16: a full-screen machine's polls of 3DAh for the
   retrace, a trap each, missed the 64 us retrace on the 486.) */
#define TSS_MACH (TSS_LIMIT + 1)
#define TSS_MACH_LEN (0x3E0 / 8 + 1)
#define TSS_END (TSS_MACH + TSS_MACH_LEN - 1)
_Static_assert(104 + 32 == 136, "the redirection bitmap ends where the I/O map starts");
_Static_assert(TSS_END + 1 <= sizeof tss_area, "the machines' map and its trailing FFh byte are inside the TSS area");
static struct tss dftss __attribute__((aligned(16)));
static u8 df_stack[4096] __attribute__((aligned(16)));
static u8 trap_stack[8192] __attribute__((aligned(16)));

#define EFLAGS_VM 0x00020000u

static void (*irq_fn[16])(struct trapframe *);
static int (*trap_fn[32])(struct trapframe *);

u32 cpu_cr4_bits;
int cpu_has_cr4;
int cpu_fxsr;                                   /* CR4.OSFXSR on: FXSAVE's FPU state (SSE) */

static void set_desc(int sel, u32 base, u32 limit, u8 access, u8 flags)
{
    u32 *e = &gdt[sel / 4];
    e[0] = (limit & 0xFFFF) | (base << 16);
    e[1] = ((base >> 16) & 0xFF) | ((u32)access << 8) | (limit & 0xF0000) | ((u32)(flags & 0xF0) << 16)
         | (base & 0xFF000000);
}

/* DPL 3 for INT3, INTO and the software-interrupt vectors (20h-4Fh,
   60h-FFh); DPL 0 for exceptions and the IRQs at 50h-5Fh, so INT 0-1Fh or
   50h-5Fh from ring 3 is a #GP the host decodes (supervisor.md §3.2). */
static u8 gate_type(int v)
{
    if (v == 3 || v == 4 || (v >= 0x20 && v < 0x50) || v >= 0x60)
        return 0xEE;
    return 0x8E;
}

static void set_gate(int v, u32 off, u16 sel, u8 type)
{
    idt[v * 2] = (off & 0xFFFF) | ((u32)sel << 16);
    idt[v * 2 + 1] = (off & 0xFFFF0000) | ((u32)type << 8);
}

void cpu_init(u32 cs16_base, u32 ds16_base, u32 ret_off)
{
    struct { u16 limit; u32 base; } __attribute__((packed)) d;
    int v;

    set_desc(SEL_KCODE, 0, 0xFFFFF, 0x9A, 0xC0);
    set_desc(SEL_KDATA, 0, 0xFFFFF, 0x92, 0xC0);
    set_desc(SEL_TSS, (u32)tss_area, TSS_END, 0x89, 0x00);
    set_desc(SEL_DFTSS, (u32)&dftss, sizeof dftss - 1, 0x89, 0x00);
    set_desc(SEL_CODE16, cs16_base, 0xFFFF, 0x9A, 0x00);
    set_desc(SEL_DATA16, ds16_base, 0xFFFF, 0x92, 0x00);
    d.limit = sizeof gdt - 1;
    d.base = (u32)gdt;
    __asm__ volatile("lgdt %0\n"
                     "ljmp $0x08, $1f\n"
                     "1: movw $0x10, %%ax\n movw %%ax, %%ds\n movw %%ax, %%es\n movw %%ax, %%ss\n"
                     "movw %%ax, %%fs\n movw %%ax, %%gs" :: "m"(d) : "eax", "memory");

    set_desc(SEL_ESPFIX, 0, 0xFFFFF, 0x92, 0xC0);       /* flat; the base moves for each espfix return */
    set_desc(SEL_TRAMP & ~3, TRAMP_LIN, 0xFFF, 0xFA, 0x40);     /* ring-3 code, 32-bit */
    set_desc(SEL_TRAMPD & ~3, TRAMP_LIN, 0xFFF, 0xF2, 0x40);
    set_desc(SEL_BIOS, 0x400, 0xFFFF, 0xF2, 0x00);
    set_desc(SEL_BIOS5B & ~3, 0x400, 0xFFFF, 0xF2, 0x00);
    for (v = 0; v < 256; v++)
        set_gate(v, (u32)stub_base + v * 16, SEL_KCODE, gate_type(v));
    set_gate(8, 0, SEL_DFTSS, 0x85);                    /* #DF: a task gate */
    d.limit = sizeof idt - 1;
    d.base = (u32)idt;
    __asm__ volatile("lidt %0" :: "m"(d));

    TSS->ss0 = SEL_KDATA;
    TSS->esp0 = (u32)trap_stack + sizeof trap_stack;
    TSS->iomap = 136;
    memset(TSS_REDIR, 0xFF, 32);                        /* no software INT redirected (VME is off) */
    memset(TSS_IOPB, 0x00, 8192);                       /* every port passed through ... */
    TSS_IOPB[8192] = 0xFF;                              /* ... then the trailing byte */
    memset(tss_area + TSS_MACH, 0xFF, TSS_MACH_LEN);    /* the machines' map: every port trapped */
    dftss.cr3 = read_cr3();
    dftss.eip = (u32)df_entry;
    dftss.esp = (u32)df_stack + sizeof df_stack;
    dftss.eflags = 2;
    dftss.cs = SEL_KCODE;
    dftss.ds = dftss.es = dftss.ss = dftss.fs = dftss.gs = SEL_KDATA;
    dftss.iomap = sizeof dftss;
    __asm__ volatile("ltr %w0" :: "r"(SEL_TSS));
    memcpy(gdt_copy, gdt, sizeof gdt);
    /* FPU errors as IRQ13 (CR0.NE clear, the PC's way), as DOS programs, DJGPP's
       INT 75h handler and CWSDPMI expect: the FPU has one user, the system VM,
       until GLOS apps (supervisor.md §14.7). */
    write_cr0(read_cr0() & ~0x20u);
    /* CR0.WP (every 486 has it; GLOS refuses anything older, loader/main.c): the kernel's own writes obey a page's
       read-only bit too, so a buffer a program hands GLOS inside read-only memory (a 0507h page, a kernel page
       shown to it, the shared toolkit's code: docs/v1/shared-toolkit-plan.md's review) is never written through
       behind its back. What the kernel still writes there goes through lin_ro_write (kernel/dpmi/mem.c). */
    write_cr0(read_cr0() | 0x10000u);

    ret_farptr.off = ret_off;
    ret_farptr.sel = SEL_CODE16;
}

/* 38h follows the loader's resident stub when it moves (supervisor.md §2.2). */
void cpu_set_code16_base(u32 base)
{
    set_desc(SEL_CODE16, base, 0xFFFF, 0x9A, 0x00);
    memcpy(gdt_copy, gdt, sizeof gdt);
}

/* The #DF task must use the kernel's own page directory once there is one. */
void cpu_set_df_cr3(u32 cr3) { dftss.cr3 = cr3; }

/* CR4 and the features it switches on. A processor has CR4 if CPUID names a feature that lives there (VME, DE,
   PSE, TSC's TSD, PAE, MCE, PGE): only then is it read, and each bit tried. A processor that names none is
   never asked: reading a register a chip hasn't got is left to fault, and what the 486s that are not Intel's
   do with that instruction is nobody's promise. (Not a fault seen: the 486 bench's first boot reported CR4
   with VME and its later ones none, and the likely reason is that an IntelDX4, which has both, was in the
   socket before the ST 486DX4 that is there now: the owner, 2026-11-12.) */
void cpu_features(u32 cpuid_edx)
{
    static const u32 bits[] = { 0x001, 0x002, 0x004, 0x008, 0x010, 0x040, 0x080, 0x100, 0x200, 0x400 };
    u32 base, got, i;
    if (!(cpuid_edx & 0x20DEu))                 /* (bits 1-4, 6, 7 and 13) */
        return;
    cpu_has_cr4 = try_rd_cr4(&base) == 0;
    if (!cpu_has_cr4)
        return;
    for (i = 0; i < ARRAY_SIZE(bits); i++) {
        if (try_wr_cr4(base | bits[i]) == 0 && try_rd_cr4(&got) == 0 && (got & bits[i]))
            cpu_cr4_bits |= bits[i];
        try_wr_cr4(base);
    }
    /* SSE (2026-12-11): a program's SSE instructions are #UD until the OS says it saves their registers
       (CR4.OSFXSR, bit 9), and its unmasked SIMD exceptions #UD too until it says it takes #XM (OSXMMEXCPT,
       bit 10). Both on where CPUID has FXSR (bit 24; SSE, bit 25, for the second) and the bit sticks: the FPU's
       switch then saves with FXSAVE (dpmi/host.c), the x87's state and the XMM registers and MXCSR together.
       Without them every DPMI program's SSE was a SIGILL on a Pentium III or later (Quake 3's QVM compiler,
       found by DOS-Ports on p4cuda), where plain DOS's DPMI hosts (CWSDPMI r7, HDPMI) switch them on. */
    if ((cpuid_edx & (1u << 24)) && (cpu_cr4_bits & 0x200)) {
        cpu_set_cr4(0x200 | ((cpuid_edx & (1u << 25)) ? cpu_cr4_bits & 0x400 : 0), 0);
        cpu_fxsr = 1;
    }
}

/* Trap (1) or pass through (0) a port for V86 code and ring-3 code below IOPL. */
void cpu_io_trap(u32 port, int trap)
{
    if (trap) TSS_IOPB[port >> 3] |= (u8)(1u << (port & 7));
    else TSS_IOPB[port >> 3] &= (u8)~(1u << (port & 7));
}

/* The I/O map within the TSS's limit (1), or past it: every port then traps
   for ring-3 code below IOPL, whatever the map says (a GLOS app's thread). */
void cpu_io_reach(int on) { TSS->iomap = on ? 136 : TSS_MACH; }

void cpu_io_status(int pass)
{
    static u8 passed;
    u8 *m = tss_area + TSS_MACH;
    if ((u8)(pass != 0) == passed)
        return;
    passed = (u8)(pass != 0);
    if (passed)
        m[0x3DA >> 3] &= (u8)~(1u << (0x3DA & 7)), m[0x3BA >> 3] &= (u8)~(1u << (0x3BA & 7));
    else
        m[0x3DA >> 3] |= (u8)(1u << (0x3DA & 7)), m[0x3BA >> 3] |= (u8)(1u << (0x3BA & 7));
}

/* (2026-12-24) The FM chip's ports, 388h-38Bh, in the machines' map: passed while the machine that has the PC's own
   chip there runs (host.c's switches, ndm.c's chip_mine). Its program's every read of the chip's status, an AdLib
   delay loop's thousands a frame, trapped: Car & Driver's ~1,300 a frame on bench A, ~5 ms of a 76 ms frame. GLOS's
   answer for the machine that has the chip was the port's own, IN and OUT as they are. */
void cpu_io_fm(int pass)
{
    static u8 passed;
    u8 *m = tss_area + TSS_MACH;
    u32 p;
    if ((u8)(pass != 0) == passed)
        return;
    passed = (u8)(pass != 0);
    for (p = 0x388; p <= 0x38B; p++)
        if (passed)
            m[p >> 3] &= (u8)~(1u << (p & 7));
        else
            m[p >> 3] |= (u8)(1u << (p & 7));
}

void cpu_set_esp0(u32 esp0) { TSS->esp0 = esp0; }

void cpu_set_ldt(const void *base, u32 limit)
{
    ldt_base = base;
    ldt_limit = limit;
    if (!limit) {
        __asm__ volatile("lldt %w0" :: "r"(0));
        return;
    }
    set_desc(SEL_LDT, (u32)base, limit, 0x82, 0x00);
    __asm__ volatile("lldt %w0" :: "r"(SEL_LDT));
}

/* (#94) The LDT last loaded (cpu_set_ldt), for a report of what is loaded against what should be. */
const void *cpu_ldt_now(u32 *limit)
{
    if (limit)
        *limit = ldt_limit;
    return ldt_base;
}

u32 cpu_desc_hi(u32 sel)
{
    u32 i = (sel & 0xFFFF) >> 3;
    if (sel & 4)
        return ldt_base && i * 8 + 7 <= ldt_limit ? ldt_base[i * 2 + 1] : 0;
    return i < ARRAY_SIZE(gdt) / 2 ? gdt[i * 2 + 1] : 0;
}

/* VME's interrupt redirection bitmap: with CR4.VME, INT n in V86 mode goes
   straight through the IVT when its bit is clear, and traps when set. */
void cpu_int_redirect(u32 vec, int redirect)
{
    if (redirect) TSS_REDIR[vec >> 3] &= (u8)~(1u << (vec & 7));
    else TSS_REDIR[vec >> 3] |= (u8)(1u << (vec & 7));
}

void cpu_set_cr4(u32 set, u32 clear)
{
    u32 v;
    __asm__ volatile("mov %%cr4, %0" : "=r"(v));
    __asm__ volatile("mov %0, %%cr4" :: "r"((v & ~clear) | set) : "memory");
}

void set_irq_handler(int irq, void (*fn)(struct trapframe *)) { irq_fn[irq] = fn; }

/* (12-31) IRQ 7's and IRQ 15's spurious ones since the start, dropped (glos irq) */
static u32 irq_spurious[2];
u32 irq_spurious_count(int irq) { return irq == 7 ? irq_spurious[0] : irq == 15 ? irq_spurious[1] : 0; }
void set_trap_handler(int vec, int (*fn)(struct trapframe *)) { trap_fn[vec] = fn; }

/* (2026-12-23, t42pro: two idle panics, vec 2, on two kernels) An NMI's reason: port 61h's bits (7: a PCI SERR# or
   memory parity, 6: an IOCHK), on an Intel ICH (an LPC bridge at 00:1F.0 whose PMBASE is set) the TCO block's
   TCO1_STS and TCO2_STS (the watchdog, an SMI's NMI, a thermal trip: the ICH's datasheet's bits), and each PCI
   function whose status (or a bridge's secondary status) has Signaled System Error or Detected Parity Error
   (DOS-GL's addition). clear: each cause reset after it is said (port 61h's latch by its enable bit, 2 or 3, set
   and cleared again, its speaker bits as they were; the PCI error bits and the TCO bits written back as ones). */
static void nmi_reason(int clear, int say)
{
    u32 id = pci_read32(0, 0x1F, 0, 0), pm = 0, tco1 = 0xFFFF, tco2 = 0xFFFF;
    u8 p61 = inb(0x61);
    struct pci_dev *d;
    int j, n = 0;
    if ((id & 0xFFFF) == 0x8086) {
        pm = pci_read32(0, 0x1F, 0, 0x40) & 0xFF80u;
        if (pm) {
            tco1 = inw((u16)(pm + 0x60 + 0x04));
            tco2 = inw((u16)(pm + 0x60 + 0x06));
        }
    }
    if (say)
        kprintf("GLOS-NMI port61=%02x serr=%u iochk=%u lpc=%08x pmbase=%04x tco1_sts=%04x tco2_sts=%04x\n", p61,
                (p61 >> 7) & 1, (p61 >> 6) & 1, id, pm, tco1, tco2);
    for (j = 0; (d = pci_at(j)) != 0; j++) {
        u32 cmd = pci_read32(d->bus, d->dev, d->fn, 0x04), st = cmd >> 16, sec = 0, sreg = 0;
        if (d->hdr == 1)
            sec = (sreg = pci_read32(d->bus, d->dev, d->fn, 0x1C)) >> 16;
        if ((st | sec) & 0xC000) {
            if (say)
                kprintf("GLOS-NMI signalled %02x:%02x.%u %04x:%04x status=%04x sec_status=%04x\n", d->bus, d->dev,
                        d->fn, d->vendor, d->device, st, sec);
            n++;
            if (clear) {                        /* (the error bits 11-15, written as ones: cleared) */
                if (st & 0xF800)
                    pci_write32(d->bus, d->dev, d->fn, 0x04, (cmd & 0xFFFFu) | ((st & 0xF800u) << 16));
                if (sec & 0xF800)
                    pci_write32(d->bus, d->dev, d->fn, 0x1C, (sreg & 0xFFFFu) | ((sec & 0xF800u) << 16));
            }
        }
    }
    if (!n && say)
        kprintf("GLOS-NMI signalled none (no function's status has SERR# or a parity error)\n");
    if (!clear)
        return;
    if (p61 & 0x80) {                           /* SERR#'s latch: its enable (bit 2) set, then clear again */
        outb(0x61, (u8)((p61 & 0x0F) | 0x04));
        outb(0x61, (u8)(p61 & 0x0B));
    }
    if (p61 & 0x40) {                           /* IOCHK's: bit 3 */
        outb(0x61, (u8)((p61 & 0x0F) | 0x08));
        outb(0x61, (u8)(p61 & 0x07));
    }
    if (pm && tco1 != 0xFFFF && tco1)
        outw((u16)(pm + 0x60 + 0x04), (u16)tco1);
    if (pm && tco2 != 0xFFFF && tco2)
        outw((u16)(pm + 0x60 + 0x06), (u16)tco2);
}

/* (The owner's choice, 2026-12-23: as Linux) An NMI is said, its cause cleared, and GLOS goes on; five within ten
   seconds are a storm, and that is a panic (nmi-storm). Said in full for the first three of a run, then one in 64. */
static void nmi_survive(struct trapframe *tf)
{
    static u32 n, t0, total;
    u32 now = timer_ticks();
    if (!n || now - t0 > 10 * 1024u)
        t0 = now, n = 0;
    n++, total++;
    if (n >= 5)
        panic("nmi-storm", tf);
    if (n <= 3 || !(total & 63)) {
        kprintf("GLOS-WARN nmi n=%u total=%u eip=%p cs=%x thread=%s: survived, its cause cleared\n", n, total,
                tf->eip, tf->cs, current && current->name ? current->name : "?");
        nmi_reason(1, 1);
    } else {
        nmi_reason(1, 0);                       /* (cleared all the same, unsaid) */
    }
}

static void dump(const char *why, struct trapframe *tf)
{
    kprintf("GLOS-PANIC why=%s", why);
    if (tf)
        kprintf(" vec=%x err=%x eip=%p cs=%x eflags=%x cr2=%p eax=%p ebx=%p ecx=%p edx=%p esi=%p edi=%p ebp=%p",
                tf->vec, tf->err, tf->eip, tf->cs, tf->eflags, read_cr2(), tf->eax, tf->ebx, tf->ecx, tf->edx,
                tf->esi, tf->edi, tf->ebp);
    kprintf(" thread=%s user=%u\n", current && current->name ? current->name : "?", current ? current->user : 0);
    dpmi_ctx_say("panic");                      /* (#94: the space and LDT loaded against the thread's own) */
    if (tf && tf->vec == 2)
        nmi_reason(0, 1);
    if (!tf && current) {                       /* a panic with no frame (thread_block's with interrupts on): what
                                                   on its stack looks like a return into the kernel's code, as a
                                                   fault's below (N6g.6b found where its caller's flag came from) */
        extern char __kernel_start[], __text_end[];
        u32 here, *sp, k, n = 0;
        __asm__ volatile("movl %%esp, %0" : "=r"(here));
        sp = (u32 *)here;
        kprintf("GLOS-PANIC calls-noframe sp=%p top=%p:", here, current->stack_top);
        for (k = 0; n < 16 && (u32)(sp + k) < current->stack_top; k++)
            if (sp[k] >= (u32)__kernel_start && sp[k] < (u32)__text_end) {
                kprintf(" %p", sp[k]);
                n++;
            }
        kprintf("\n");
    }
    if (tf && tf->vec == 14 && !(tf->eflags & EFLAGS_VM) && (tf->cs & 3) == 0) {
        extern char __kernel_start[], __text_end[];
        u32 *sp = (u32 *)&tf->esp, k, n = 0;        /* (a fault in ring 0: the stack goes on where the frame ends) */

        u32 top = current && current->stack_top > (u32)sp && current->stack_top - (u32)sp < 0x10000u
                  ? current->stack_top : ((u32)sp + 0x1000) & ~0xFFFu;
        kprintf("GLOS-PANIC calls sp=%p top=%p:", (u32)sp, top);     /* (what on it looks like a return into the
                                                       kernel's code: no frame pointers, so some are old) */
        for (k = 0; n < 12 && (u32)(sp + k) < top; k++)       /* (to the thread's stack top, which is the
                                                                   kernel's own, never a page beyond: a frame's
                                                                   buffers can hold the first returns far up) */
            if (sp[k] >= (u32)__kernel_start && sp[k] < (u32)__text_end) {
                kprintf(" %p", sp[k]);
                n++;
            }
        kprintf("\n");
        mm_fault_note(read_cr2());
    }
}

/* The last words for someone at the PC, where no cable is on the serial port (the 486 bench stood dead twice
   with nothing to say why, 2026-11-18 and 11-19). The lines go to the screen too if it is a text screen
   (vcon_panic), and the PC's speaker sounds: two notes, every seven seconds for the first minutes, then once a
   minute, then every ten, for as long as the PC stands. A PC that has hung is silent, and one that restarted
   shows its BIOS. The speaker's own counter keeps the time, a half-wave an edge of its output read back (port
   61h, bit 5): interrupts are off, and no clock of the kernel's is left to trust. */
static void last_sound(void)
{
    static const u16 pair[3] = { 528, 352, 528 };       /* 0.3 s on, 0.2 s off, 0.3 s on: half-waves of 880 Hz */
    u32 div = 1193182u / 880u, n, k;
    outb(0x43, 0xB6);                           /* counter 2: a square wave */
    outb(0x42, (u8)div);
    outb(0x42, (u8)(div >> 8));
    for (n = 0;; n++) {
        u32 rest = n < 20 ? 6u : n < 80 ? 59u : 599u;   /* seconds of silence after the pair */
        for (k = 0; k < 3 + rest; k++) {
            u32 edges = 0, tries = 0, want = k < 3 ? pair[k] : 1760;
            u8 was;
            outb(0x61, (u8)((inb(0x61) & 0xFC) | 1 | (k == 0 || k == 2 ? 2 : 0)));     /* the gate open; the
                                                                                          speaker on, or not */
            was = inb(0x61) & 0x20;
            while (edges < want && ++tries < 40000000u) {       /* (no edges: a counter that isn't there) */
                u8 now = inb(0x61) & 0x20;
                if (now != was)
                    was = now, edges++;
            }
        }
    }
}

void panic(const char *why, struct trapframe *tf)
{
    cli();
    kprintf_com1_off = 0;                       /* (a cable link's port or not: the last words go out there) */
    kprintf_direct();
    vcon_panic();
    dump(why, tf);
    panic_save();                               /* (its report into PANIC.DAT for the next start, UP3) */
    last_sound();
    for (;;)
        hlt();
}

/* The #DF task runs on its own stack and the kernel's page directory, so it
   can report what the fault left: the interrupted context (saved in the
   main TSS by the task switch), ESP0 and the page under it, any gate or
   descriptor that changed since cpu_init, and every thread's stack. */
static u32 pte_of(u32 lin)
{
    u32 pde = *(volatile u32 *)(0xFFFFF000u + (lin >> 22) * 4);
    return (pde & 1) ? *(volatile u32 *)(0xFFC00000u + (lin >> 12) * 4) : 0;
}

void double_fault(void)
{
    u32 v, bad = 0;
    kprintf_com1_off = 0;
    kprintf_direct();
    vcon_panic();
    kprintf("GLOS-PANIC why=double-fault eip=%p esp=%p cs=%x ss=%x eflags=%x cr2=%p esp0=%p ss0=%x pte=%p\n",
            TSS->eip, TSS->esp, TSS->cs, TSS->ss, TSS->eflags, read_cr2(), TSS->esp0, TSS->ss0,
            pte_of(TSS->esp0 - 4));
    for (v = 0; v < 256; v++) {
        u32 off = (u32)stub_base + v * 16;
        u32 lo = (off & 0xFFFF) | ((u32)SEL_KCODE << 16);
        u32 hi = (off & 0xFFFF0000) | ((u32)gate_type((int)v) << 8);
        if (v != 8 && (idt[v * 2] != lo || idt[v * 2 + 1] != hi) && bad++ < 4)
            kprintf("GLOS-PANIC gate=%x is=%p:%p\n", v, idt[v * 2 + 1], idt[v * 2]);
    }
    for (v = 0; v < ARRAY_SIZE(gdt); v++)
        if (gdt[v] != gdt_copy[v] && v / 2 != SEL_TSS / 8 && v / 2 != SEL_DFTSS / 8 && v / 2 != SEL_LDT / 8
            && v / 2 != SEL_ESPFIX / 8 && bad++ < 8)
            kprintf("GLOS-PANIC gdt=%x is=%p was=%p\n", v / 2 * 8, gdt[v], gdt_copy[v]);
    sched_panic_report();
    panic_save();
    last_sound();
    for (;;)
        hlt();
}

/* Back to user mode: the system VM's V86 code, or a DPMI client at ring 3.
   A trap may have turned one into the other (the mode switch, a raw switch,
   INT 21h 4Ch), so the frame says which. */
static void back_to_user(struct trapframe *tf)
{
    if ((tf->eflags & EFLAGS_VM) && current->user == TU_NDOS)
        ndm_return(tf);                         /* (a native machine: kernel/vm/ndm.c) */
    else if (tf->eflags & EFLAGS_VM)
        vm_return(tf);
    else
        dpmi_return(tf);
}

/* Log lines waiting for COM1 (lib/kprintf.c): a line or two of them out on
   every way back to user mode, where the trap's work is done and interrupts
   may come (they are on while a character waits for the UART; what they
   change, back_to_user() then sees). */
#define LOG_TURN 64

static u32 stray_db;                                    /* single steps dropped in ring 0 (86Box) */
static u32 irq_n[16];                                   /* interrupts taken on each line (glos stat) */
/* IRQ handlers under way, their EOIs not yet sent: no thread switch then (sched_urgent_turn), which would leave
   the line and every one below it in service at the PIC while other threads ran: a handler that writes to the
   log (the RTC's tick's, a watchdog's) pumps it, and the pump gives urgent threads their turn per character. A
   net thread waiting for IRQ 10 behind the RTC's IRQ 8 in service waited for the handler's thread (2026-12-04,
   the 486's freeze's first theory: not that freeze, but the same hazard). */
static volatile u32 irq_depth;

int in_irq(void) { return irq_depth != 0; }

u32 cpu_irq_count(int irq) { return irq_n[irq & 15]; }

static void dispatch(struct trapframe *tf)
{
    u32 v = tf->vec;
    if ((tf->eflags & EFLAGS_VM) || (tf->cs & 3))
        PROF(PS_UENTRY, vm_user_entry(tf));
    if (v == 2) {                                       /* (12-23) an NMI: said, cleared, survived; a storm panics */
        nmi_survive(tf);
        if ((tf->eflags & EFLAGS_VM) || (tf->cs & 3)) {
            kprintf_pump_nowait(LOG_TURN);
            sched_trap_exit(tf);
            back_to_user(tf);
        }
        return;
    }
    if (v >= IRQ_BASE_MASTER && v < IRQ_BASE_MASTER + 16) {
        int irq = (int)(v - IRQ_BASE_MASTER);
        irq_n[irq]++;
        random_event(v);
        /* An 8259's IRQ 7 or 15 is spurious unless in service (its ISR bit). (2026-12-31, DOS-GL's athlon64 stall test:
           IRQ 7 reached DOS 31,484 times under network load, 1 in 27 minutes without it) Tested whether a handler is
           set or not: the system VM sets vm_irq_line on every line it passes to DOS, so with the test kept to lines
           without one it never ran, and each spurious IRQ 7 went to DOS as a real one (a Sound Blaster's line). The
           chips' read register is put back to the requests after, their default (v86.c's disk_state reads IRR). */
        if (irq == 7 || irq == 15) {
            u16 pic = irq == 7 ? 0x20 : 0xA0;
            u8 isr;
            outb(pic, 0x0B);
            isr = inb(pic);
            outb(pic, 0x0A);
            if (!(isr & 0x80)) {
                irq_spurious[irq == 15]++;
                if (irq == 15)
                    outb(0x20, 0x20);           /* (the master's cascade, IRQ 2, was in service) */
                goto out;
            }
        }
        irq_depth++;
        if (irq_fn[irq])
            PROF(PS_IRQ0 + (u32)irq, irq_fn[irq](tf));
        PROF(PS_EOI, if (irq >= 8) outb(0xA0, 0x20); outb(0x20, 0x20));
        irq_depth--;
    out:
        if ((tf->eflags & EFLAGS_VM) || (tf->cs & 3))
            PROF(PS_PUMP, kprintf_pump_nowait(LOG_TURN));
        PROF(PS_TEXIT, sched_trap_exit(tf));
        if ((tf->eflags & EFLAGS_VM) || (tf->cs & 3))
            PROF(PS_BACK, back_to_user(tf));
        return;
    }
    if ((tf->eflags & EFLAGS_VM) && current->user == TU_NDOS) {     /* from a native machine */
        ndm_exception(tf);
        kprintf_pump_nowait(LOG_TURN);
        sched_trap_exit(tf);
        back_to_user(tf);
        return;
    }
    if (tf->eflags & EFLAGS_VM) {                       /* from the system VM */
        vm_exception(tf);
        kprintf_pump_nowait(LOG_TURN);
        sched_trap_exit(tf);
        back_to_user(tf);
        return;
    }
    if ((tf->cs & 3) == 3) {                            /* from a DPMI client */
        dpmi_trap(tf);
        kprintf_pump_nowait(LOG_TURN);
        sched_trap_exit(tf);
        back_to_user(tf);
        return;
    }
    if (v == 14 && lin_fault(read_cr2()))               /* the kernel touched a client's page still to */
        return;                                         /* be backed (kernel/dpmi/mem.c) */
    if (v == 14 && (tf->err & 7) == 3 && lin_ro_write(read_cr2(), fixup_eip != 0, tf->eip))
        return;                                         /* (CR0.WP) the kernel wrote a client's read-only page */
    if (fixup_eip) {                                    /* a try_* helper or ucopy faulted */
        tf->eip = fixup_eip;
        fixup_eip = 0;
        fixup_vec = v;
        return;
    }
    if (v == 1 && dpmi_db_hit())                        /* the kernel touched a client's watchpoint */
        return;
    if (v < 32 && trap_fn[v] && trap_fn[v](tf))
        return;
    if (v == 1) {                                       /* a #DB in ring 0 no one claims: never the kernel's own */
        u32 dr6 = read_dr6();                           /* (it sets no TF, and its DRs are clients' watchpoints). */
        write_dr6(dr6 & ~0x400Fu);                      /* 86Box keeps the single step of an instruction that */
        if (!stray_db++)                                /* faulted into the kernel pending, and takes it in the */
            kprintf("GLOS-CPU stray-db at=%p dr6=%x\n", tf->eip, dr6);  /* handler (silicon doesn't, SDM 17.3.1.4) */
        return;
    }
    panic(v < 32 ? "exception" : "unexpected-interrupt", tf);
}

/* Every trap. On the way back to user mode, ESP0 goes where the next trap
   from there must build its frame: on this one. A ring-3 entry pushes 16
   bytes fewer than a V86 entry (no ES, DS, FS, GS), so its ESP0 is 16 bytes
   lower and the frame sits at the same place in either mode (nested real-
   mode calls rely on it, kernel/dpmi/rmcall.c). A return to a 16-bit ring-3
   stack goes through espfix (supervisor.md §6.3). */
static void trap_dispatch_body(struct trapframe *tf);

/* (glos pmc prof: the cycles each trap takes here, by vector and by where it came from: a thread switch inside counts
   the threads that ran meanwhile too, which a busy program loses as well) */
/* A thread's stack running low, seen at each trap and interrupt that lands on it: said once for the thread (GLOS-WARN
   stack-low) under 2 KB left, and a panic that says why under 128 bytes, not the heap's block below it overwritten
   in silence, its allocator then growing it until it was full (bench A's "freezes", 2026-12-09: a shell thread at
   16,368 of 16,384 bytes). A frame on another stack (the trap stack, the boot stack) is left alone. */
static void stack_guard(struct trapframe *tf)
{
    struct thread *t = current;
    u32 left;

    if (!t || !t->stack || (u32)tf < (u32)t->stack || (u32)tf >= t->stack_top)
        return;
    left = (u32)tf - (u32)t->stack;
    if (left >= 2048)
        return;
    if (left < 128)
        panic("kernel-stack", tf);
    if (!t->stack_warned) {
        t->stack_warned = 1;
        kprintf("GLOS-WARN stack-low thread=%s left=%u of %u eip=%p vec=%x\n", t->name ? t->name : "?", left,
                t->stack_top - (u32)t->stack, tf->eip, tf->vec);
    }
}

void trap_dispatch(struct trapframe *tf)
{
    stack_guard(tf);
    u64 t0;
    u32 origin, vec;
    if (!prof_on) {
        trap_dispatch_body(tf);
        return;
    }
    origin = (tf->eflags & EFLAGS_VM) ? 1 : (tf->cs & 3) ? 2 : 0;
    vec = tf->vec;
    t0 = prof_tsc();
    trap_dispatch_body(tf);
    prof_vec_add(origin, vec, prof_tsc() - t0);
}

static void trap_dispatch_body(struct trapframe *tf)
{
    u32 top;
    if ((tf->eflags & EFLAGS_VM) && tf->vec == 13 && vm_gp_fast(tf))
        return;                         /* (the system VM's CLI, STI, PUSHF, POPF, IRET on a CPU without VME) */
    if (tf->vec == 13 && !(tf->eflags & EFLAGS_VM) && (tf->cs & 3) == 3 && dpmi_gp_fast(tf))
        goto user;                      /* (a DPMI program's CLI or STI: on through espfix as any way back) */
    dispatch(tf);
    if (!(tf->eflags & EFLAGS_VM) && !(tf->cs & 3))
        return;
user:
    top = (u32)tf + sizeof *tf;
    if (!(tf->eflags & EFLAGS_VM)) {
        top -= 16;
        if (prof_on && !(cpu_desc_hi(tf->ss) & (1u << 22)))
            prof_slot_add(PS_ESPFIX, 0);        /* (a count: the returns through espfix) */
        if (!(cpu_desc_hi(tf->ss) & (1u << 22))) {
            u32 l = (u32)&tf->eip, e = (tf->esp & 0xFFFF0000u) | (l & 0xFFFF);
            set_desc(SEL_ESPFIX, l - e, 0xFFFFF, 0x92, 0xC0);
            espfix_ptr.esp = e;
            espfix_ptr.sel = SEL_ESPFIX;
            espfix_pending = 1;
        }
    }
    current->esp0 = top;
    cpu_set_esp0(top);
}

/* glos reboot: the machine reset, as its reset button would. The 8042's
   pulse first, then the chipset's reset register, then a triple fault. The
   BIOS's warm-boot word spares the memory count. */
void cpu_reboot(void)
{
    static const struct { u16 limit; u32 base; } __attribute__((packed)) none = { 0, 0 };
    volatile u16 *warm;
    u32 n;
    __asm__("" : "=r"(warm) : "0"(0x472));       /* (an address in low memory, not a null pointer's field) */
    cli();
    ide_release();                              /* (the drives' interrupts the BIOS's again: its INT 13h waits on them) */
    /* The interrupt controllers on the BIOS's vectors (08h, 70h) and the timer at 18.2 Hz again, as a PC starts:
       the keyboard controller's pulse resets the CPU alone, and a warm start (472h's 1234h) after GLOS's own
       set-up had no timer tick in the loader's menu, whose count then never ended (nboot's upgrade step 2b, and
       the P3, 2026-12-01) */
    outb(0x20, 0x11), outb(0x21, 0x08), outb(0x21, 0x04), outb(0x21, 0x01);
    outb(0xA0, 0x11), outb(0xA1, 0x70), outb(0xA1, 0x02), outb(0xA1, 0x01);
    outb(0x21, 0xB8), outb(0xA1, 0x8F);         /* (the timer, keyboard, cascade, floppy; the RTC, the disks) */
    outb(0x43, 0x36), outb(0x40, 0x00), outb(0x40, 0x00);
    *warm = 0x1234;
    for (n = 0; n < 100000 && (inb(0x64) & 2); n++) ;
    outb(0x64, 0xFE);
    for (n = 0; n < 2000000; n++)
        inb(0x80);
    outb(0xCF9, 0x02);
    outb(0xCF9, 0x06);
    for (n = 0; n < 2000000; n++)
        inb(0x80);
    __asm__ volatile("lidt %0; int3" :: "m"(none));
    for (;;)
        hlt();
}
