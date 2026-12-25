/* The DPMI host's core (supervisor.md §12, §14; M4a).
 *
 * The mode switch: INT 2Fh 1687h (from V86 mode) offers the stub's ARPL as
 * the entry; a program far-calls it with AX bit 0 for a 32-bit client and
 * ES = the block of RM_STACK_PARAS paragraphs it allocated for the host.
 * The host makes a context (an address space with the kernel's PDEs, an
 * LDT, a virtual IDT) and the selectors of [DPMI0.9 §4]: CS for the code it
 * came from, DS and SS (Big for a 32-bit client; one selector when DS ==
 * SS), ES for the PSP (limit FFFFh, as CWSDPMI), and an environment
 * selector put in PSP:2Ch. The VM thread then carries on at ring 3.
 *
 * At ring 3, IOPL is 0: CLI, STI, HLT and I/O to trapped ports fault and
 * are emulated against the virtual IF and the virtual devices, as in V86
 * mode. Software interrupts arrive through DPL-3 gates (vectors 0-1Fh and
 * 50h-5Fh as #GP) and go through the virtual IDT: to the client's handler,
 * or to the host's, which runs INT 31h, ends the client on INT 21h 4Ch and
 * reflects the rest to real mode. The host's handlers are HLTs in the
 * trampoline page (SEL_TRAMP), so a client that chains to the "previous
 * handler" 0204h gave it reaches them too.
 *
 * Interrupts: IRQs go to the virtual PIC as always; when the virtual IF
 * lets one through, a client's protected-mode handler gets it first, in
 * either mode (deliver.c), and the end of its chain, the host's handler,
 * runs the real-mode one nested. Exceptions go to the client's handlers
 * (deliver.c), and those it has none for end it with a crash report.
 *
 * The end: INT 21h 4Ch in protected mode frees the context and goes on in
 * V86 mode, as the program, at the stub's INT 21h with AX as it was; DOS
 * then ends the program. A program that ends from real mode (after a raw
 * switch, or inside a nested call) frees the context when DOS sees its
 * 4Ch. Any other way DOS ends it (a Ctrl-C or critical-error abort) is
 * caught at its terminate address, PSP:0Ah, which the mode switch points at
 * the stub's term ARPL (M4b). A program a client starts that switches to
 * protected mode itself joins the context as a client level (level.c, M4c),
 * and its end ends only that level.
 *
 * Contexts (M6). A session's client runs on the VM thread; a GLOS app's
 * context has a thread of its own (kernel/app/app.c), and there may be
 * several. dctx is the one loaded: the running thread's own, with its page
 * directory in CR3, its LDT and its watchpoints. The scheduler's switch
 * hook (user_switch) loads what a thread that runs user-mode code needs
 * when it gets the CPU; kernel threads run on with whatever was there, and
 * must not look at dctx. The FPU's state follows the same threads, saved
 * and loaded at the switch. */
#include "glos/bootinfo.h"
#include "app.h"
#include "arch.h"
#include "display.h"
#include "dpmi.h"
#include "pmc.h"
#include "gdbprog.h"
#include "io.h"
#include "gpu.h"
#include "kprintf.h"
#include "mm.h"
#include "ndm.h"
#include "sched.h"
#include "session.h"
#include "v86dec.h"
#include "vm.h"
#include "vpic.h"

struct dpmi_ctx *dctx;

/* ---- whose: the system VM's, or a native machine's (N6d: a machine's client runs on its machine's thread) */

static int mach(void) { return current && current->user == TU_NDOS; }

/* The client the running thread has (a machine's, or the context loaded: the VM thread's or an app's). */
static struct dpmi_ctx *own(void) { return mach() ? ndm_dpmi(current->ctx) : dctx; }

/* DOS's current program: the machine's own DOS's, or the system VM's. */
static u16 cur_psp(void) { return mach() ? ndm_psp(current->ctx) : vm_current_psp(); }

/* INT n in V86 mode, coming back at next: the machine's (through its table, as the CPU makes one), or the VM's. */
static void v86_int(struct trapframe *tf, u8 n, u32 next)
{
    if (mach())
        ndm_int(tf, n, next);
    else
        vm_int(tf, n, next);
}

static struct dpmi_stub vm_stub;

const struct dpmi_stub *dpmi_stub(void)
{
    const struct dpmi_stub *s;

    if (mach() && (s = ndm_stub()) != 0)
        return s;
    vm_stub.cs = vm.loader_cs;
    vm_stub.dpmi = (u16)vm.bi->bp_dpmi_off, vm_stub.nest = (u16)vm.bi->bp_nest_off;
    vm_stub.raw = (u16)vm.bi->bp_raw_off, vm_stub.term = (u16)vm.bi->bp_term_off;
    vm_stub.rmcb = (u16)vm.bi->rmcb_off, vm_stub.retf = (u16)vm.bi->retf_off, vm_stub.int21 = (u16)vm.bi->int21_off;
    vm_stub.end_ss = vm.loader_cs, vm_stub.end_sp = (u16)vm.bi->kill_sp;
    return &vm_stub;
}

/* ---- the client's real-mode memory (dpmi.h; N6d) */

/* (the running thread's machine's memory: its window; 0 for the system VM's, as vm_ptr has it) */
static u8 *mach_low(void)
{
    if (!current)
        return 0;
    if (current->user == TU_NDOS)
        return ndm_low(current->ctx);
    if (current->user == TU_APP && current->ctx && ((struct dpmi_ctx *)current->ctx)->machine)
        return ndm_low(((struct dpmi_ctx *)current->ctx)->machine);     /* (N6g.6b: another thread of a machine's
                                                   app: its machine's memory too, as its first thread's) */
    return 0;
}

/* (a machine's address past its memory: nothing of anyone's, 64 KB: kmalloc'd at dpmi_init, not the kernel's image,
   near its ceiling, 2026-12-09; the small one if that failed) */
static u8 *sink;
static u32 sink_n;

u8 *dl_ptr(u32 lin)
{
    static u8 small[4096];
    u8 *m = mach_low();

    if (m) {
        if (ndm_low_ok(lin))
            return m + lin;
        if (!sink)
            sink = small, sink_n = sizeof small;
        memset(sink, 0, sink_n);                /* (read through: zeros, as dl_rd* give; GLOS's review) */
        return sink;
    }
    return vm_ptr(lin);
}

u32 dl_rd8(u32 lin)
{
    u8 *m = mach_low();

    if (m)
        return ndm_low_ok(lin) ? m[lin] : 0;
    return vm_rd8(lin);
}

u32 dl_rd16(u32 lin) { return dl_rd8(lin) | dl_rd8(lin + 1) << 8; }
u32 dl_rd32(u32 lin) { return dl_rd16(lin) | dl_rd16(lin + 2) << 16; }

void dl_wr8(u32 lin, u32 v)
{
    u8 *m = mach_low();

    if (m) {
        if (ndm_low_ok(lin))
            m[lin] = (u8)v;
        return;
    }
    vm_wr8(lin, (u8)v);
}

void dl_wr16(u32 lin, u32 v)
{
    dl_wr8(lin, v);
    dl_wr8(lin + 1, v >> 8);
}

/* CR0.MP and EM for the code that runs next: a client's own (0E01h), or DOS's
   as GLOS found them. Written only when they change. */
u32 fpu_msw_dos = ~0u;
static u32 fpu_msw_now = ~0u;

void fpu_msw_set(u32 msw)
{
    u32 cr0;
    if (fpu_msw_dos == ~0u)
        fpu_msw_dos = fpu_msw_now = (read_cr0() >> 1) & 3;
    if (msw == fpu_msw_now)
        return;
    cr0 = read_cr0();
    write_cr0((cr0 & ~6u) | (msw & 3) << 1);
    fpu_msw_now = msw;
}
/* ---- what a thread that runs user-mode code has of the CPU (M6) */

static struct thread *fpu_owner;                /* whose state the FPU holds */
static u8 has_fpu;

/* The FPU usable by the kernel for a moment: no emulation, no task-switched
   trap (the code that runs next gets its own CR0 bits at its return). */
static void fpu_open(void)
{
    fpu_msw_set((fpu_msw_dos == ~0u ? (read_cr0() >> 1) & 3 : fpu_msw_now) & ~2u);
    __asm__ volatile("clts");
}

/* The state saved and loaded: FNSAVE's 108 bytes, or with CR4.OSFXSR (cpu_fxsr: a Pentium II or later, an Athlon)
   FXSAVE's 512, the x87's and SSE's together (XMM0-7, MXCSR), in a 16-byte aligned area (kmalloc's blocks are:
   kernel/mm/heap.c). FXSAVE leaves the FPU as it was; FNSAVE initialises it, hence its FRSTOR in fpu_fork. */
static void fpu_save(u8 *a)
{
    if (cpu_fxsr)
        __asm__ volatile("fxsave (%0)" :: "r"(a) : "memory");
    else
        __asm__ volatile("fnsave (%0)" :: "r"(a) : "memory");
}

static void fpu_load(const u8 *a)
{
    if (cpu_fxsr)
        __asm__ volatile("fxrstor (%0)" :: "r"(a) : "memory");
    else
        __asm__ volatile("frstor (%0)" :: "r"(a) : "memory");
}

/* A new user thread's area before its first state is saved in it: the FPU as FNINIT leaves it (control word 037Fh,
   every register empty) and, for FXRSTOR, MXCSR as the processor's reset (1F80h: every SIMD exception masked).
   Never garbage: FXRSTOR of an MXCSR with a reserved bit set is a #GP in the kernel. */
void fpu_area_init(u8 *a)
{
    memset(a, 0, FPU_AREA);
    *(u16 *)a = 0x037F;
    if (cpu_fxsr)
        *(u32 *)(a + 24) = 0x1F80;              /* (FXSAVE: FTW abridged at 4 is 0, every register empty) */
    else
        *(u16 *)(a + 8) = 0xFFFF;               /* (FNSAVE: the full tag word, 3 for each register: empty) */
}

static void fpu_switch(struct thread *next)
{
    if (!has_fpu || fpu_owner == next)
        return;
    fpu_open();
    if (fpu_owner)
        fpu_save(fpu_owner->fpu);
    else
        __asm__ volatile("fninit");
    fpu_load(next->fpu);
    fpu_owner = next;
}

/* A new thread starts with the FPU as the running one has it (an app with
   its program's, as it was when it became one). */
void fpu_fork(struct thread *t)
{
    if (!has_fpu)
        return;
    fpu_open();
    fpu_save(t->fpu);
    if (!cpu_fxsr)
        fpu_load(t->fpu);
}

/* The thread is ending. */
void fpu_drop(struct thread *t)
{
    if (fpu_owner == t)
        fpu_owner = 0;
}

/* A native machine's space loaded (TU_NDOS: kernel/vm/ndm.c): its own first MB at 0. While it is, every switch
   to another thread loads that thread's space, or the kernel's for a kernel thread, which reach the system VM's
   first MB at 0 too (vm_ptr's alias aside). native.cr3 is the loaded machine's; it has no LDT, no watchpoints. */
static struct dpmi_ctx native;
static u8 native_loaded;

void dpmi_ctx_load(struct dpmi_ctx *c)
{
    if (c == dctx && !native_loaded)
        return;
    dctx = c;
    native_loaded = 0;
    mm_space_enter(c ? c->cr3 : 0);
    cpu_set_ldt(c ? c->ldt : 0, c && c->ldt_cap ? c->ldt_cap * 8 - 1 : 0);    /* (its backed entries: ldt.c's ldt_grow) */
    wp_load();
}

/* (#94, 2026-12-15) What is loaded (CR3, the LDT, dctx / the native space) against what the running thread's own
   context wants, for a panic's or a machine fault's report: an app in a machine starting a desktop app's job
   sometimes went back to user mode with another context's LDT (the 486dx2: trap_exit's popl %es, ES=8d7ch past
   the LDT's limit) or space (NOTEPAD's vec 6). */
void dpmi_ctx_say(const char *where)
{
    const struct dpmi_ctx *want = 0;
    u32 want_cr3 = 0, lim = 0;
    const void *ldt = cpu_ldt_now(&lim);

    if (current && current->user == TU_NDOS) {
        want = ndm_dpmi(current->ctx);
        want_cr3 = want ? want->cr3 : current->space;
    } else if (current && current->user) {
        want = current->ctx;
        want_cr3 = want ? want->cr3 : 0;
    }
    kprintf("GLOS-CTX %s cr3=%x dctx=%p d_cr3=%x d_ldt=%p native=%u n_cr3=%x want=%p w_cr3=%x w_ldt=%p ldt=%p/%x\n",
            where, read_cr3(), dctx, dctx ? dctx->cr3 : 0u, dctx ? dctx->ldt : 0, native_loaded, native.cr3, want,
            want_cr3, want ? want->ldt : 0, ldt, lim);
}

static void native_load(u32 space)
{
    if (native_loaded && native.cr3 == space)
        return;
    native.cr3 = space;
    dctx = &native;
    native_loaded = 1;
    mm_space_enter(space);
    cpu_set_ldt(0, 0);
    wp_load();
}

/* The kernel's own space back, if a native machine's is loaded (its thread, before it frees that space), or its
   client's (whose PDE 0 is the machine's too: a kernel thread reaches the system VM's first MB at 0; N6d). */
void dpmi_native_leave(void)
{
    if (native_loaded || (dctx && dctx->machine))
        dpmi_ctx_load(0);
}

static void user_switch(struct thread *next)
{
    if (next->user == TU_NDOS) {
        struct dpmi_ctx *c = ndm_dpmi(next->ctx);

        if (c)
            dpmi_ctx_load(c);                   /* (its client's: PDE 0 its machine's, N6d) */
        else
            native_load(next->space);
        cpu_io_reach(0);                        /* no port is a native machine's: every IN and OUT traps ... */
        cpu_io_status(ndm_status_own(next->ctx));       /* ... but the VGA's status, a full-screen machine's */
        cpu_io_fm(ndm_fm_own(next->ctx));       /* ... and the FM chip's, the machine that has it (12-24) */
        fpu_switch(next);
        return;
    }
    if (!next->user) {
        dpmi_native_leave();                    /* (a kernel thread: never a native machine's memory at 0) */
        return;
    }
    dpmi_ctx_load(next->ctx);
    cpu_io_status(0);                           /* (the machines' map is an app's too) */
    cpu_io_fm(0);
    cpu_io_reach(next->user != TU_APP);         /* an app reaches no port: every IN and OUT traps */
    fpu_switch(next);
}

/* The first thread that runs user-mode code, the VM's: the FPU is its. */
void dpmi_user_init(struct thread *t)
{
    u16 sw = 0x5A5A;
    if (!(read_cr0() & 4)) {                    /* (EM: no FPU, or DOS has an emulator's) */
        __asm__ volatile("clts; fninit; fnstsw %0" : "+m"(sw));
        has_fpu = (sw & 0xFF) == 0;
    }
    fpu_owner = has_fpu ? t : 0;
    sched_switch = user_switch;
}

/* Terminate addresses DOS is about to go to: each client the host has seen
   end leaves its own here, for the term ARPL (they outlive the context).
   TERM_APP: the client was an app, and its process's end is the end of the
   call the VM thread was making for it (app.c). */
#define TERM_APP 0xFFFFFFFFu
/* (rm_state's: the running thread's, the system VM's or a machine's, N6d) */

void dpmi_init(void)
{
    mm_tramp_page(TRAMP_LIN, 0xF4);             /* HLT: every entry faults at ring 3 */
    if ((sink = kmalloc(65536)) != 0)
        sink_n = 65536;
}

void dpmi_unimpl(struct trapframe *tf, const char *what)
{
    kprintf("GLOS-DPMI-UNIMPL %s ax=%04x\n", what, tf->eax & 0xFFFF);
}

/* ---- frames */

void dpmi_to_pm(struct trapframe *tf, u16 cs, u32 eip, u16 ss, u32 esp, u16 ds, u16 es)
{
    tf->cs = cs;
    tf->eip = eip;
    tf->ss = ss;
    tf->esp = esp;
    tf->ds = ds;
    tf->es = es;
    tf->fs = tf->gs = 0;
    tf->eflags = (tf->eflags & (FL_ARITH | FL_TF | FL_AC)) | FL_IF | 2;
}

void dpmi_to_v86(struct trapframe *tf, u16 cs, u32 ip, u16 ss, u32 sp, u16 ds, u16 es)
{
    tf->cs = cs;
    tf->eip = ip;
    tf->ss = ss;
    tf->esp = sp;
    tf->v86_ds = ds;
    tf->v86_es = es;
    tf->v86_fs = tf->v86_gs = 0;
    tf->ds = tf->es = tf->fs = tf->gs = 0;     /* the ring-0 pops before IRET: nothing of the LDT */
    tf->eflags = (tf->eflags & (FL_ARITH | FL_TF | FL_AC)) | FL_VM | FL_IF | 2;
}

u32 sp_of(const struct trapframe *tf)
{
    return (cpu_desc_hi(tf->ss) & (1u << 22)) ? tf->esp : tf->esp & 0xFFFF;
}

void set_sp(struct trapframe *tf, u32 sp)
{
    if (cpu_desc_hi(tf->ss) & (1u << 22))
        tf->esp = sp;
    else
        SET16(tf->esp, sp);
}

/* Push an interrupt frame (FLAGS, CS, IP: 32-bit for a 32-bit handler) on
   the client's stack; -1 if the stack isn't writable there. */
static int push_frame(struct trapframe *tf, u32 eip, int b32)
{
    u32 f = (tf->eflags & (FL_ARITH | FL_TF | FL_AC)) | (current->vif ? FL_IF : 0) | 2, sp = sp_of(tf);
    if (b32) {
        u32 v[3] = { eip, tf->cs, f };
        if (user_wr((u16)tf->ss, sp - 12, v, 12) != 0)
            return -1;
        set_sp(tf, sp - 12);
    } else {
        u16 v[3] = { (u16)eip, (u16)tf->cs, (u16)f };
        if (user_wr((u16)tf->ss, sp - 6, v, 6) != 0)
            return -1;
        set_sp(tf, sp - 6);
    }
    return 0;
}

/* IRET for the client, as its handler would: EIP, CS, FLAGS off its stack.
   keep: the arithmetic flags stay as the host's work left them (a host
   handler's result in CF, which the client's chained handler returns). */
static void iret_frame(struct trapframe *tf, int keep, int b32)
{
    u32 sp = sp_of(tf), eip, cs, f;
    if (b32) {
        u32 v[3];
        if (user_rd((u16)tf->ss, sp, v, 12) != 0)
            return;
        eip = v[0], cs = v[1] & 0xFFFF, f = v[2];
        set_sp(tf, sp + 12);
    } else {
        u16 v[3];
        if (user_rd((u16)tf->ss, sp, v, 6) != 0)
            return;
        eip = v[0], cs = v[1], f = v[2];
        set_sp(tf, sp + 6);
    }
    tf->eip = eip;
    tf->cs = cs;
    if (keep)
        f = (f & ~FL_ARITH) | (tf->eflags & FL_ARITH);
    tf->eflags = (f & (FL_ARITH | FL_TF | FL_AC)) | FL_IF | 2;
    current->vif = (f & FL_IF) != 0;
}

void dpmi_iret(struct trapframe *tf) { iret_frame(tf, 0, dctx->bits32); }

/* A far return (RETF), for the trampolines that are far-called. */
static int retf(struct trapframe *tf)            /* 0, or -1: the return address can't be read */
{
    u32 sp = sp_of(tf);
    if (dctx->bits32) {
        u32 v[2];
        if (user_rd((u16)tf->ss, sp, v, 8) != 0)
            return -1;
        tf->eip = v[0];
        tf->cs = v[1] & 0xFFFF;
        set_sp(tf, sp + 8);
    } else {
        u16 v[2];
        if (user_rd((u16)tf->ss, sp, v, 4) != 0)
            return -1;
        tf->eip = v[0];
        tf->cs = v[1];
        set_sp(tf, sp + 4);
    }
    return 0;
}

/* ---- contexts */

/* psp: the PSP is still the program's (not when DOS has ended it). */
static void ctx_destroy(int psp)
{
    struct dpmi_ctx *c = dctx;
    if (!c)
        return;
    if (psp) {
        dl_wr8(c->psp * 16u + 0x2C, (u8)c->env_seg);   /* PSP:2Ch as it was */
        dl_wr8(c->psp * 16u + 0x2D, (u8)(c->env_seg >> 8));
    }
    if (!c->machine)
        dpmi_rm_slot_free(c->rm_seg);
    else
        ndm_cache_client_end(c->machine, c);    /* (N6g.6c: its WC rings given back, before DOS frees its blocks) */
    lin_free_all(c);
    shlib_drop(c);                              /* (after its window's pages: the copy's code may go with it) */
    while (c->dosblks) {                        /* DOS frees the blocks with the program */
        struct dosblk *d = c->dosblks;
        c->dosblks = d->next;
        kfree(d);
    }
    wp_clear_level(1);
    rmcb_vectors_back(c);                       /* (12-24: no vector left on a callback about to go) */
    rmcb_free_ctx(c);
    mtrr_release(c);
    api2_session_gone(c);                       /* (a full-screen program's connections and ports: api2sess.c) */
    if (c->machine) {                           /* (its machine's space back: PDE 0 was the machine's, N6d) */
        ndm_dpmi_set(current->ctx, 0);
        native_load(current->space);
    } else {
        current->ctx = 0;
        dpmi_ctx_load(0);
    }
    mm_space_free(c->cr3);
    mm_win_free_sparse(c->ldt, LDT_ENTRIES * 8);
    kfree(c->ldt_used);
    kfree(c);
}

static void switch_fail(struct trapframe *tf, u32 ret_cs, u32 ret_ip, u32 err)
{
    tf->cs = ret_cs;
    tf->eip = ret_ip;
    SET16(tf->eax, err);
    tf->eflags |= FL_CF;
}

/* The far call to the mode-switch entry, from V86 mode: a new context, or,
   from a program a client started, a new level in that client's (M4c). */
static u16 rm_slot_get(u16 psp, int take);

static void mode_switch(struct trapframe *tf)
{
    struct dpmi_ctx *c = dctx;
    u32 sp = tf->esp & 0xFFFF, ret_ip, ret_cs, env_size, e;
    u16 ds = (u16)tf->v86_ds, ss = (u16)tf->ss, cs_sel, ds_sel, ss_sel, rm;
    u8 data_flags;
    int m = mach(), child = own() != 0;

    ret_ip = dl_rd16(vm_lin(tf->ss, sp));
    ret_cs = dl_rd16(vm_lin(tf->ss, sp + 2));
    SET16(tf->esp, sp + 4);
    if (child) {
        if ((e = (u32)level_push(tf)) != 0) {
            switch_fail(tf, ret_cs, ret_ip, e);
            return;
        }
    } else {
        if (!(c = kmalloc(sizeof *c))) {
            switch_fail(tf, ret_cs, ret_ip, 0x8011);    /* descriptor unavailable */
            return;
        }
        memset(c, 0, sizeof *c);
        c->ldt_cap = LDT_FIRST_CAP;
        c->ldt = mm_win_sparse(LDT_ENTRIES * 8);
        if (c->ldt && mm_win_back(c->ldt, LDT_FIRST_CAP * 8) != 0) {
            mm_win_free_sparse(c->ldt, LDT_ENTRIES * 8);
            c->ldt = 0;
        }
        c->ldt_used = kmalloc(LDT_FIRST_CAP);
        c->cr3 = m ? mm_space_new_beside(current->space) : mm_space_new();     /* (a machine's: its first MB) */
        if (!c->ldt || !c->ldt_used || !c->cr3) {
            if (c->ldt) mm_win_free_sparse(c->ldt, LDT_ENTRIES * 8);
            if (c->ldt_used) kfree(c->ldt_used);
            if (c->cr3) mm_space_free(c->cr3);
            kfree(c);
            switch_fail(tf, ret_cs, ret_ip, 0x8011);
            return;
        }
        if (m) {
            c->machine = current->ctx;
            ndm_dpmi_set(current->ctx, c);
        } else {
            current->ctx = c;
        }
        dpmi_ctx_load(c);
        level_init(tf);
        ldt_init(c);
        c->bits32 = tf->eax & 1;
        c->next_handle = 0x1000;
        c->frame_cap = (m ? ndm_memory_kb(current->ctx) : session_memory_kb()) / 4;    /* (in pages) */
        fpu_msw_set(fpu_msw_dos == ~0u ? (read_cr0() >> 1) & 3 : fpu_msw_dos);   /* (learns DOS's first) */
        c->fpu_msw = (u8)(fpu_msw_dos & ~2u);   /* the FPU, not enabled for it until 0E01h ([DPMI0.9]) */
    }
    c->psp = cur_psp();
    c->env_seg = dl_rd16(c->psp * 16u + 0x2C);
    rm = m ? 0 : rm_slot_get(c->psp, 1);        /* (its reservation; else ES, its own block; a machine's: ES) */
    c->rm_seg = rm ? rm : (u16)tf->v86_es;
    c->rm_sp = RM_STACK_PARAS * 16;

    data_flags = c->bits32 ? 0x40 : 0x00;       /* Big for a 32-bit client */
    cs_sel = ldt_new(ret_cs * 16u, 0xFFFF, 0xFA, 0x00);
    ds_sel = ldt_new(ds * 16u, 0xFFFF, 0xF2, data_flags);
    ss_sel = ss == ds ? ds_sel : ldt_new(ss * 16u, 0xFFFF, 0xF2, data_flags);
    c->psp_sel = ldt_new(c->psp * 16u, 0xFFFF, 0xF2, 0x00);
    env_size = c->env_seg ? (u32)dl_rd16((c->env_seg - 1) * 16u + 3) * 16 : 16;
    c->env_sel = c->env_seg ? ldt_new(c->env_seg * 16u, env_size - 1, 0xF2, 0x00) : 0;
    if (!child) {
        if (lin_host(LSTACK_LIN, LSTACK_SIZE) != 0) {   /* the locked stack (§14.2), for every level */
            kprintf("GLOS-DPMI start failed why=memory\n");
            ctx_destroy(1);
            switch_fail(tf, ret_cs, ret_ip, 0x8013);
            return;
        }
        c->lsel[c->bits32] = ldt_new(LSTACK_LIN, LSTACK_SIZE - 1, 0xF2, data_flags);
    }
    dl_wr8(c->psp * 16u + 0x2C, (u8)c->env_sel);
    dl_wr8(c->psp * 16u + 0x2D, (u8)(c->env_sel >> 8));
    c->term_vec = dl_rd32(c->psp * 16u + 0x0A);    /* DOS goes there when the program ends, however it ends */
    dl_wr16(c->psp * 16u + 0x0A, dpmi_stub()->term);
    dl_wr16(c->psp * 16u + 0x0C, dpmi_stub()->cs);

    dpmi_to_pm(tf, cs_sel, ret_ip, ss_sel, sp + 4, ds_sel, c->psp_sel);
    tf->eflags &= ~FL_CF;
    kprintf("GLOS-DPMI start bits=%u psp=%04x cs=%04x ds=%04x ss=%04x level=%u term=%08x parent=%04x rm=%s\n",
            c->bits32 ? 32 : 16, c->psp, cs_sel, ds_sel, ss_sel, c->nlv, c->term_vec, dl_rd16(c->psp * 16u + 0x16),
            rm ? "page" : "own");
}

/* ---- the host's real-mode stacks in upper memory (docs/upper-memory.md U3): RM_SLOTS of RM_STACK_PARAS (4 KB)
   each, a page of GLOS's apiece beside the stub's. 1687h reserves one for the program asking, and answers SI = 0: it
   gives none of its own. Its mode switch takes the slot, and its level's end gives it back. A reservation is
   anyone's once its program has gone (DOS's block at its PSP is no longer its own); while it lives, it holds
   the slot, so a program between 1687h and its switch never loses the stack it was promised. With no slot,
   SI = RM_STACK_PARAS: the client's own memory, as without the page. */

enum { SLOT_FREE, SLOT_RESERVED, SLOT_USED };
static struct { u16 seg, psp; u8 state; } rm_slot[RM_SLOTS];
static u32 rm_nslots;

void dpmi_rm_slot_add(u16 seg)
{
    if (rm_nslots < RM_SLOTS) {
        rm_slot[rm_nslots].seg = seg;
        rm_slot[rm_nslots++].state = SLOT_FREE;
    }
}

void dpmi_rm_slots_clear(void) { rm_nslots = 0; }

static int psp_alive(u16 psp) { return psp && vm_rd16(((u32)psp - 1) * 16 + 1) == psp; }

/* A slot for psp: its own reservation, or one free (or whose program has gone). take: in use from now. */
static u16 rm_slot_get(u16 psp, int take)
{
    u32 i;
    for (i = 0; i < rm_nslots; i++)
        if (rm_slot[i].state == SLOT_RESERVED && rm_slot[i].psp == psp)
            goto got;
    for (i = 0; i < rm_nslots; i++)
        if (rm_slot[i].state == SLOT_FREE || (rm_slot[i].state == SLOT_RESERVED && !psp_alive(rm_slot[i].psp)))
            goto got;
    return 0;
got:
    rm_slot[i].psp = psp;
    rm_slot[i].state = take ? SLOT_USED : SLOT_RESERVED;
    return rm_slot[i].seg;
}

void dpmi_rm_slot_free(u16 seg)
{
    u32 i;
    for (i = 0; i < rm_nslots; i++)
        if (rm_slot[i].state == SLOT_USED && rm_slot[i].seg == seg)
            rm_slot[i].state = SLOT_FREE;
}

void dpmi_1687(struct trapframe *tf)
{
    u32 cpu = vm.bi->cpu_family > 6 ? 6 : vm.bi->cpu_family;
    SET16(tf->eax, 0);
    SET16(tf->ebx, 1);                          /* 32-bit programs too */
    SETLO(tf->ecx, cpu);
    SET16(tf->edx, 0x005A);                     /* 0.90 */
    SET16(tf->esi, !mach() && rm_slot_get(cur_psp(), 0) ? 0 : RM_STACK_PARAS);   /* (a machine: no slots) */
    tf->v86_es = dpmi_stub()->cs;
    SET16(tf->edi, dpmi_stub()->dpmi);
}

/* ---- the end */

/* A machine ends with its client still there (its kill, a fault, its DOS's end of the program from real mode
   without the host seeing it): the context goes, on the machine's thread, its space loaded (N6d). */
void dpmi_machine_end(void)
{
    struct dpmi_ctx *c;

    if (!mach() || !(c = ndm_dpmi(current->ctx)))
        return;
    if (dctx != c)
        dpmi_ctx_load(c);
    kprintf("GLOS-DPMI exit machine-end psp=%04x level=%u\n", c->psp, c->nlv);
    while (c->nlv > 1)
        level_pop(0);
    ctx_destroy(0);
    rm_state()->nterm = 0;
}

/* The running client level ends: the level, or with the first client the
   context. *depth and *f: where its V86 code goes on (level.c). seen: DOS
   has yet to end the program, and will go to its terminate address. */
static void end_level(int psp, int seen, int *depth, struct trapframe **f)
{
    struct dpmi_level *l = &dctx->lv[dctx->nlv - 1];
    int app = dctx->app && dctx->nlv == 1 && !app_in_machine(dctx->app);   /* an app's own end, in the call the VM
                                                   thread makes for it (a machine's app's is its machine's: N6g.6b): */
    *depth = l->depth;                          /* that call's frame is where it began, as far as the VM goes */
    *f = l->frame;
    if (app)
        app_vm_base(depth, f);
    if (seen && rm_state()->nterm < NLEVEL)
        rm_state()->term[rm_state()->nterm++] = app ? TERM_APP : dctx->term_vec;
    if (dctx->app && dctx->nlv == 1)
        app_ctx_ending(dctx->app);              /* (threads the app made: out of the context before it goes; a
                                                   machine's app's end, N6g.6b) */
    if (dctx->nlv > 1)
        level_pop(psp);
    else
        ctx_destroy(psp);
}

/* The end from protected mode: INT 21h 4Ch, a kill, a crash. The program
   goes on in V86 mode at the stub's INT 21h 4Ch (or its kill) as itself,
   in the frame it switched in: deeper nested calls (it ended in a handler
   run from V86 mode, or inside its own real-mode call) are dropped. */
void dpmi_end(struct trapframe *tf, u8 code, int killed)
{
    struct trapframe *f;
    struct app *a = app_cur();
    int d, app = dctx->app && dctx->nlv == 1 && !app_in_machine(dctx->app);
    if (a && !app_first())                      /* a thread the app made: its first ends the app */
        app_end_from_thread(a, code, killed);
    if (dctx->app && dctx->nlv == 1)            /* (W2 G6, DOS-GL's review: a Radeon claimant's engine settled before
                                                   DOS frees the memory its ring and write-backs are in) */
        gpu_app_ending(dctx->app);
    kprintf("GLOS-DPMI exit code=%u%s level=%u\n", code, killed ? " killed" : "", dctx->nlv);
    if (mach()) {                               /* a machine's client (N6d): killed, the machine ends (its context
                                                   with it: dpmi_machine_end); else DOS ends the program */
        const struct dpmi_stub *s = dpmi_stub();

        if (killed)
            ndm_end_now(255, "dpmi-killed");
        end_level(1, 1, &d, &f);
        dpmi_to_v86(tf, s->cs, s->int21, s->end_ss, s->end_sp, s->cs, s->cs);
        SET16(tf->eax, 0x4C00 | code);
        current->vif = 1;
        if (rm_nesting() > d) {
            if (vm.vme)
                tf->eflags |= FL_VIF;           /* (frame_resume's IRET skips ndm_return, which sets VIF) */
            rm_unwind_to(d, f, tf);
        }
        return;
    }
    if (a) {                                    /* an app, on its own thread: the context goes here, and the */
        app_stop_threads(a);                    /* VM thread has DOS end the process when it next can */
        end_level(1, 0, &d, &f);
        app_end(a, code);
    }
    end_level(1, 1, &d, &f);
    dpmi_to_v86(tf, vm.loader_cs, killed ? vm.bi->kill_off : vm.bi->int21_off, vm.loader_cs, vm.bi->kill_sp,
                vm.loader_cs, vm.loader_cs);    /* (the system VM's stub: its kill code is its own) */
    SET16(tf->eax, 0x4C00 | code);
    current->vif = 1;
    if (killed && !app)
        vm_kill_now(tf);                        /* vectors and devices as the program found them */
    else if (killed)
        vm.kill_req = 0;                        /* (an app's: its vectors go with it, the devices were never its) */
    if (rm_nesting() > d) {
        vm_return(tf);
        rm_unwind_to(d, f, tf);
    }
}

/* A program's INT 21h 4Ch (or 00h) reaching DOS from V86 mode (n, next: the
   INT about to run): if it is the running client, its level ends; from
   inside its own nested calls, the INT runs in the frame it switched in. */
/* INT 21h 31h from the first client's own program, in either mode: the
   program stays resident, and its context stays with it (Borland's RTM:
   TPX.EXE runs RTM.EXE, which switches to protected mode, sets itself up
   and goes resident; TPX then reaches it through its INT 2Fh, and RTM
   raw-switches back into that context; M4d). */
void dpmi_tsr_seen(void)
{
    struct dpmi_ctx *c = own();

    if (c && !c->app && c->nlv == 1 && cur_psp() == c->psp)
        c->tsr_pending = 1;                  /* (an app that stays resident has ended: terminated()) */
}

void dpmi_dos_exit(struct trapframe *tf, u8 n, u32 next)
{
    struct trapframe *f;
    int d;
    if (!own())
        return;
    if (dctx->resident_parent && dctx->nlv == 1 && cur_psp() == dctx->resident_parent) {
        kprintf("GLOS-DPMI exit resident psp=%04x with=%04x\n", dctx->psp, dctx->resident_parent);
        if (dctx->xbuf_seg) {                   /* (a block of the resident PSP's: DOS keeps it) */
            struct rmregs r;
            memset(&r, 0, sizeof r);
            r.eax = 0x4900;
            r.es = dctx->xbuf_seg;
            r.flags = 2;
            rm_call(tf, &r, RM_INT, 0x21, 0, 0);
        }
        end_level(0, 0, &d, &f);                /* (its PSP may be gone: no PSP:2Ch to put back) */
        if (rm_nesting() > d) {
            v86_int(tf, n, next);
            rm_unwind_to(d, f, tf);
        }
        return;
    }
    if (cur_psp() != dctx->psp)
        return;
    kprintf("GLOS-DPMI exit code=%u real-mode level=%u\n", (tf->eax >> 8) == 0x4C ? tf->eax & 0xFF : 0, dctx->nlv);
    end_level(1, 1, &d, &f);
    if (rm_nesting() > d) {
        v86_int(tf, n, next);
        rm_unwind_to(d, f, tf);
    }
}

/* ---- traps from ring 3 */

/* The host's own handler for vector n (the default the virtual IDT holds). */
static void host_int(struct trapframe *tf, u8 n)
{
    u32 ax = tf->eax & 0xFFFF;
    if (n == 0x21 && (ax >> 8) == 0x31)
        dpmi_tsr_seen();                        /* (then reflected as any other) */
    if (n == 0x31) {
        int31(tf);
    } else if (n == 0x21 && (ax >> 8) == 0x4C) {
        dpmi_end(tf, (u8)ax, 0);
    } else if (app_cur() && app_irq_default(app_cur(), n)) {
        /* an app's own interrupt, passed on by its handler (or INT 08h-0Fh, 70h-77h): the BIOS's part, on its
           own PIC, and never real mode's handler (app/dev.c) */
    } else if (n == 0x21 && dosx_int21(tf)) {
        /* a 16-bit client's call, translated (dosx.c) */
    } else if (n == 0x41) {
        /* the kernel debugger's notifications (DS_*; HX's loader sends them):
           no debugger, nothing to do. Real mode's 41h is a BIOS disk table. */
    } else if (n == 0x2F && ax == 0x168A) {     /* 1.0's vendor entries: "GLOS", Windows' "MS-DOS" */
        dpmi_vendor_2f(tf);
    } else if (n == 0x2F && ax == 0x1686) {
        SET16(tf->eax, 0);                      /* in protected mode */
    } else if (n == 0x2F && ax == 0x1680) {
        thread_yield();                         /* a real yield: the kernel's threads run; AL stays 80h (§13) */
    } else if (n == 0x2F && (ax == 0x1600 || ax == 0x160A)) {
        if (ax == 0x1600)                       /* never Windows: GLQuake gives up under it */
            SETLO(tf->eax, 0);
    } else {
        rm_reflect(tf, n);
    }
}

void pm_soft_int(struct trapframe *tf, u8 n, u32 next)
{
    struct farptr *h = &dctx->vidt[n];
    tf->eip = next;
    if (h->sel) {                               /* the client's handler, the virtual IF as it was: */
        if (push_frame(tf, next, h->b32) != 0) {        /* its IRET can't give it back at IOPL 0 (§14.3) */
            crash_report(tf, "no-stack");
            return;
        }
        tf->cs = h->sel;
        tf->eip = h->off;
        return;
    }
    host_int(tf, n);
}

/* A host trampoline (a HLT at SEL_TRAMP:off). */
static void trampoline(struct trapframe *tf, u32 off)
{
    if (off < TR_EXC) {                         /* a client chained to the host's handler */
        int ending;
        host_int(tf, (u8)off);
        ending = (tf->eflags & FL_VM) != 0;     /* INT 21h 4Ch: no frame to return through */
        if (!ending)                            /* the frame the chain's first handler got */
            iret_frame(tf, 1, dctx->vidt[off].sel ? dctx->vidt[off].b32 : dctx->bits32);
        return;
    }
    if (off < TR_EXC + 32) {
        dpmi_exc_default(tf, off - TR_EXC);
        return;
    }
    if (off >= TR_RET && off < TR_RET10 + NENTRY) {
        dpmi_entry_return(tf, (off - TR_RET) % NENTRY, off >= TR_RET10);
        return;
    }
    switch (off) {
    case TR_RAW:
        if (app_cur()) {                        /* an app has no real mode of its own to switch to */
            crash_report(tf, "raw-switch");
            return;
        }
        rm_raw_to_rm(tf);
        return;
    case TR_SAVE:
        retf(tf);
        return;
    case TR_MSDOS:                              /* Windows' "MS-DOS" extension: 0100h only */
        if ((tf->eax & 0xFFFF) == 0x0100 && ldt_alias_sel()) {
            SET16(tf->eax, dctx->ldt_alias);
            tf->eflags &= ~FL_CF;
        } else {
            tf->eflags |= FL_CF;
        }
        retf(tf);
        return;
    case TR_VENDOR:                             /* the GLOS API (kernel/app/api.c) */
        {
            u32 ret[2];                         /* The far call's return address can't be read: the stack fault the
                                                   call itself would have been. (DJGPP's handlers shrink the data
                                                   segment to raise a signal: a call made while it is shrunk gets
                                                   this fault, and its exception handler puts the segment right) */
            if (user_rd((u16)tf->ss, sp_of(tf), ret, dctx->bits32 ? 8 : 4) != 0) {
                tf->vec = 12;
                tf->err = 0;
                dpmi_exception(tf);
                return;
            }
        }
        switch (glos_api(tf)) {
        case 1:                                 /* the program becomes an app: on in a thread of its own, */
            retf(tf);                           /* from its call's return; this one back to the stub */
            app_detach(tf);
            break;
        case 2:                                 /* an interrupt of the app's is due: its handler first, */
            break;                              /* then this call again, from the same instruction */
        default:
            if (retf(tf) != 0)                  /* (its stack is gone: the call would be made again for ever) */
                crash_report(tf, "api-return");
        }
        return;
    default:
        crash_report(tf, "trampoline");
    }
}

/* A protected-mode program's CLI or STI (ring 3 under IOPL 0: a #GP each), straight from trap_dispatch: its virtual
   interrupt flag cleared or set and on past it, without the trap's other work (the decoder, the return path's
   checks). DOS/4GW's INT 21h path runs about five a call: a model's load on bench A took 780,000 of them at ~2,400
   cycles each the general way, 30% of the CPU while it loaded (P1, 2026-12-04). The general way still takes: the
   host's trampolines, an app's or a machine's client, direct mode, a kill or VM work due, a single step, an STI
   with an interrupt waiting (delivered on the general way back), and the end of a 16-bit code segment. */
int dpmi_gp_fast(struct trapframe *tf)
{
    u32 lin;
    u8 op, b[2];
    if (!tf->err && dctx && mach() && (tf->cs & 0xFFFF) != SEL_TRAMP && !(tf->eflags & 0x100) && !app_cur()) {
        /* (#86, 2026-12-13) a machine's DPMI client: its CLI and STI, and its PIT's count read and latch (uclock's
           three traps: 790,000 in Fifth Wheel's 600 frames in a machine, 85% of what it paid there), at once
           (ndm_gp_fast). 32-bit code segments only; anything else the general way. */
        if (!(cpu_desc_hi(tf->cs) & (1u << 22)) || sel_lin((u16)tf->cs, tf->eip, 1, &lin) != 0
            || ucopy(b, (const void *)lin, 1))
            return 0;
        if ((b[0] == 0xE4 || b[0] == 0xE6)
            && (sel_lin((u16)tf->cs, tf->eip, 2, &lin) != 0 || ucopy(b, (const void *)lin, 2)))
            return 0;
        return ndm_gp_fast(tf, b);
    }
    if (tf->err || !dctx || current != vm.thread || (tf->cs & 0xFFFF) == SEL_TRAMP || vm.direct || vm.kill_req
        || (tf->eflags & 0x100) || app_cur() || mach() || vm_work_due())
        return 0;
    if (!(cpu_desc_hi(tf->cs) & (1u << 22)) && (tf->eip & 0xFFFF) == 0xFFFF)
        return 0;
    if (sel_lin((u16)tf->cs, tf->eip, 1, &lin) != 0 || ucopy(&op, (const void *)lin, 1))
        return 0;
    if (op == 0xFA)
        current->vif = 0;
    else if (op == 0xFB && !vpic_pending(&vm.pic))
        current->vif = 1;
    else
        return 0;
    tf->eip++;
    return 1;
}

static int at_return(const struct trapframe *tf)
{
    return dctx && !(tf->eflags & FL_VM) && (tf->cs & 0xFFFF) == SEL_TRAMP && tf->eip >= TR_RET
           && tf->eip < TR_RET10 + NENTRY;
}


/* (2026-12-10) A machine's DPMI client's INS or OUTS, one or a REP's count (ECX or CX by its address size): its
   machine's ports (N6d), ES:EDI or the segment's ESI, forward or back by DF. Original Duke Nukem 3D v1.5's
   VBE_setPalette writes its 768 palette bytes to 3C9h by REP OUTSB, which faulted in a machine (DOS Ports, bench A).
   0; -1 where its memory is outside its segment's limit (its exception then, as the CPU's: the registers as far as
   the instruction got). */
static int pm_string_io(struct trapframe *tf, const struct v86insn *in)
{
    u32 port = tf->edx & 0xFFFF, w = in->width, mask = in->adsize == 4 ? 0xFFFFFFFFu : 0xFFFFu;
    u32 n = in->rep ? tf->ecx & mask : 1, k;
    u32 step = (tf->eflags & 0x400) ? (u32)-(int)w : w;
    u16 sel = in->kind == V86_INS ? (u16)tf->es
              : (u16)(in->seg == 0 ? tf->es : in->seg == 1 ? tf->cs : in->seg == 2 ? tf->ss : in->seg == 4 ? tf->fs
                      : in->seg == 5 ? tf->gs : tf->ds);

    for (k = 0; k < n; k++) {
        u32 v = 0;

        if (in->kind == V86_INS) {
            v = ndm_port_in(port, w);
            if (user_wr(sel, tf->edi & mask, &v, w) != 0)
                return -1;
            tf->edi = (tf->edi & ~mask) | ((tf->edi + step) & mask);
        } else {
            if (user_rd(sel, tf->esi & mask, &v, w) != 0)
                return -1;
            ndm_port_out(port, v, w);
            tf->esi = (tf->esi & ~mask) | ((tf->esi + step) & mask);
        }
        if (in->rep)
            tf->ecx = (tf->ecx & ~mask) | ((tf->ecx - 1) & mask);
    }
    return 0;
}

static void general_protection(struct trapframe *tf)
{
    struct v86insn in;
    u8 b[V86_MAX_LEN];
    u32 lin, n = V86_MAX_LEN, v, port;

    if ((tf->cs & 0xFFFF) == SEL_TRAMP) {
        int k = 0;
        do                                      /* a chain to the host's handler often ends in an entry's return */
            trampoline(tf, tf->eip);
        while (at_return(tf) && ++k < 4);
        return;
    }
    while (n && sel_lin((u16)tf->cs, tf->eip, n, &lin) != 0)
        n--;                                    /* the instruction may end at the segment's limit */
    if (!n || ucopy(b, (const void *)lin, n)) {
        dpmi_exception(tf);
        return;
    }
    if ((tf->err & 3) == 2 && b[0] == 0xCD && b[1] == (tf->err >> 3)) {   /* INT n through a DPL-0 gate */
        pm_soft_int(tf, b[1], tf->eip + 2);
        return;
    }
    v86_decode_size(b, n, &in, (cpu_desc_hi(tf->cs) & (1u << 22)) ? 4 : 2);
    if (prof_on && (u32)in.kind < 13)
        prof_slot_add(PS_GP0 + (u32)in.kind, 0);        /* (a count: what a protected-mode #GP was) */
    port = in.port_dx ? (tf->edx & 0xFFFF) : in.imm;
    switch (in.kind) {
    case V86_CLI:
        current->vif = 0;
        break;
    case V86_STI:
        current->vif = 1;
        break;
    case V86_HLT:
        tf->eip += in.len;
        if (app_cur())
            app_idle(app_cur());
        else if (mach())
            ndm_idle();                         /* (until an interrupt for its machine, or its timer's next period) */
        else
            vm_idle(0);
        return;
    case V86_IN:
        vdev_from = tf;
        v = app_cur() ? app_in(app_cur(), (u16)port, in.width)
            : mach() ? ndm_port_in(port, in.width)     /* (its machine's devices, N6d) */
            : vdev_in((u16)port, in.width);
        if (in.width == 1) SETLO(tf->eax, v);
        else if (in.width == 2) SET16(tf->eax, v);
        else tf->eax = v;
        break;
    case V86_OUT:
        vdev_from = tf;
        if (app_cur())
            app_out(app_cur(), (u16)port, tf->eax, in.width);
        else if (mach())
            ndm_port_out(port, tf->eax, in.width);
        else
            vdev_out((u16)port, tf->eax, in.width);
        break;
    case V86_INS:
    case V86_OUTS:
        if (app_cur() || !mach() || pm_string_io(tf, &in) != 0) {
            dpmi_exception(tf);
            return;
        }
        break;
    default:
        dpmi_exception(tf);
        return;
    }
    tf->eip += in.len;
}

void dpmi_trap(struct trapframe *tf)
{
    u32 v = tf->vec;
    if (!dctx) {                                /* ring 3 without a client: can't happen */
        panic("ring3-without-client", tf);
    }
    if (v == 14 && lin_fault(read_cr2()))
        return;                                 /* a page of its memory backed on its first touch */
    if (v == 14 && mach() && ndm_screen_fault(read_cr2(), tf->err))
        return;                                 /* a seamless machine's screen, written: taken (N6c, N6d) */
    if (v == 14 && !mach() && display_vga_fault(read_cr2()))
        return;                                 /* the VGA's memory, a console job's program's: full-screen now (M9) */
    if (v == 14 && app_first() && gpu_fault(app_cur(), read_cr2()))
        return;                                 /* the card's registers or its VRAM (M8): its own now, and again */
    if (v == 14)
        dctx->cr2 = read_cr2();                 /* before anything else can fault */
    if (v == 1)
        dpmi_db_hit();                          /* a watchpoint's (0B00h), or a single step */
    if ((v == 1 || v == 3) && gdbp_trap(tf))
        return;                                 /* the debugger's step or breakpoint (glos gdb: the session's
                                                   program; API 2.0's DEBUG: a job's, or an app's first thread) */
    if (v == 13)
        general_protection(tf);
    else if (v >= 0x20)
        pm_soft_int(tf, (u8)v, tf->eip);        /* a DPL-3 gate: EIP is past the INT already */
    else
        dpmi_exception(tf);
}

/* ---- back to ring 3 */

/* A selector the IRET or the ring-0 pops can load: 0 (data registers only),
   or present code (CS) or data (the rest) of DPL 3. CS and SS need RPL 3;
   a data register may hold RPL 0, as the BIOS selector 0040h does (M4c). */
enum { SEG_DATA, SEG_CODE, SEG_STACK };

static int loadable(u32 sel, int kind)
{
    u32 hi;
    int code = kind == SEG_CODE;
    sel &= 0xFFFF;
    if (kind == SEG_DATA && sel < 4)
        return 1;
    if ((sel & 3) != 3 && kind != SEG_DATA)
        return 0;
    if ((sel & 4) && !ldt_valid((u16)sel))
        return 0;
    hi = cpu_desc_hi(sel);
    if (!(hi & 0x8000) || !(hi & 0x1000) || ((hi >> 13) & 3) != 3)
        return 0;
    if (code)
        return (hi & 0x0800) != 0;
    if (kind == SEG_STACK)
        return !(hi & 0x0800) && (hi & 0x0200);    /* writable data only: the IRET would fault in ring 0 */
    return !(hi & 0x0800) || (hi & 0x0200);    /* data, or readable code */
}

void dpmi_return(struct trapframe *tf)
{
    struct app *a;
    u64 t_ = prof_on ? prof_tsc() : 0;
    PROF(PS_DR_APP, a = app_cur());
    PROF(PS_DR_KILLWIN, vm_kill_window());      /* (a handler in GLOS's DOS's open window: v86.c) */
    if (a) {
        app_return(a, tf);                      /* its kill, its pause (it has no real mode to return to) */
        gdbp_return(tf);                        /* (API 2.0's DEBUG: a stop its debugger asked for) */
    } else if (mach()) {
        ndm_dpmi_return(tf);                    /* a machine's client (N6d): its stop, its timer's periods, its keys,
                                                   its PIC's interrupts to the client's handlers first (ndm.c) */
        if (tf->eflags & FL_VM) {
            ndm_return(tf);
            return;
        }
        gdbp_return(tf);                        /* (N6g.5) glos gdb: a stop it was asked for, in its 32-bit code */
    } else {
        if (vm.kill_req && !vm_work_running()) {
            dpmi_end(tf, 0xFF, 1);
            vm_return(tf);
            return;
        }
        int forced;
        PROF(PS_DR_FORCE, forced = !(tf->eflags & FL_VM) && app_force(tf));
        if (forced) {                           /* glos run --app: on as an app, this thread at */
            vm_return(tf);                      /* the stub */
            return;
        }
        if (!(tf->eflags & FL_VM)) {
            PROF(PS_DR_WORK, vm_work_turn(tf)); /* (in real mode: vm_return's) */
            PROF(PS_DR_GDB, gdbp_return(tf));   /* glos gdb: a stop it was asked for */
        }
        if (prof_on)
            prof_slot_add(PS_DR_PIC, 0);
        while (current->vif && vpic_pending(&vm.pic) && dctx) {
            int vec = vpic_ack(&vm.pic);
            if (vm.direct)
                vm_sync_mask();                 /* (direct mode: ended at once, v86.c) */
            if (vec < 0)
                break;
            vm.n_irq++;
            if (dpmi_irq(tf, (u8)vec))          /* the client's handler first, its virtual IF off */
                break;
            rm_irq(tf, (u8)vec);
        }
        if (tf->eflags & FL_VM) {
            vm_return(tf);
            return;
        }
    }
    if (!loadable(tf->ds, SEG_DATA)) tf->ds = 0;
    if (!loadable(tf->es, SEG_DATA)) tf->es = 0;
    if (!loadable(tf->fs, SEG_DATA)) tf->fs = 0;
    if (!loadable(tf->gs, SEG_DATA)) tf->gs = 0;
    if (!loadable(tf->cs, SEG_CODE) || !loadable(tf->ss, SEG_STACK)) {
        kprintf("GLOS-DPMI bad-frame cs=%04x ss=%04x\n", tf->cs & 0xFFFF, tf->ss & 0xFFFF);
        crash_report(tf, "bad-frame");
        if (mach())
            ndm_return(tf);
        else
            vm_return(tf);
        return;
    }
    if (prof_on)
        prof_slot_add(PS_DR_TAIL, prof_tsc() - t_);     /* (the whole of a return that gets this far) */
    tf->eflags = (tf->eflags & ~(FL_HI | FL_VM)) | FL_IF;
    fpu_msw_set(dctx->fpu_msw);
    if (dctx->db_rf) {                          /* back at an execute watchpoint that fired: past it once */
        if (sel_base((u16)tf->cs) + tf->eip == dctx->db_rf) {
            tf->eflags |= 0x10000;              /* RF */
            dctx->db_rf = 0;
        } else if (!dctx->npe) {                /* (not into its handler: until that returns) */
            dctx->db_rf = 0;
        }
    }
}

/* ---- the stub's ARPLs from V86 mode */

/* DOS ended a client's program and went to its terminate address (the
   term ARPL): on to the program's own. If the host saw the end coming
   (term_pend), that's all; otherwise it was an abort (a critical error, a
   TSR exit) of the running level, which ends now, its vectors and devices
   as a kill leaves them, from wherever in its nested calls it was. */
static void terminated(struct trapframe *tf)
{
    struct trapframe *f;
    u32 vec;
    int d, app;
    if (own() && dctx->tsr_pending && !dctx->app) {    /* INT 21h 31h: resident, context and all */
        dctx->tsr_pending = 0;
        dctx->resident_parent = cur_psp();      /* DOS made its parent current */
        vec = dctx->term_vec;
        kprintf("GLOS-DPMI resident psp=%04x parent=%04x level=%u\n", dctx->psp, dctx->resident_parent, dctx->nlv);
        tf->cs = vec >> 16;
        tf->eip = vec & 0xFFFF;
        return;
    }
    if (rm_state()->nterm) {
        vec = rm_state()->term[--rm_state()->nterm];
        if (vec == TERM_APP)
            app_vm_ended(tf);                   /* an app's: the VM thread's call for it ends here */
        tf->cs = vec >> 16;
        tf->eip = vec & 0xFFFF;
        return;
    }
    if (!own()) {
        if (!mach() && app_vm_ending())         /* an app that ended on its own thread: DOS has now ended it */
            app_vm_ended(tf);
        kprintf("GLOS-DPMI term-unknown\n");
        return;
    }
    vec = dctx->term_vec;
    app = dctx->app && dctx->nlv == 1 && !app_in_machine(dctx->app);
    kprintf("GLOS-DPMI exit terminated to=%08x psp=%04x restored=%u level=%u\n", vec, cur_psp(),
            app || mach() ? 0 : vm_restore_child(), dctx->nlv);
    end_level(0, 0, &d, &f);
    if (app)
        app_vm_ended(tf);
    tf->cs = vec >> 16;
    tf->eip = vec & 0xFFFF;
    if (rm_nesting() > d)
        rm_unwind_to(d, f, tf);
}

int dpmi_v86_bp(struct trapframe *tf)
{
    u32 ip = tf->eip & 0xFFFF;
    const struct dpmi_stub *s = dpmi_stub();
    if ((tf->cs & 0xFFFF) != s->cs)
        return 0;
    if (ip == s->term) {
        terminated(tf);
        return 1;
    }
    if (ip == s->dpmi) {
        mode_switch(tf);
        return 1;
    }
    if (ip == s->nest)
        return rm_nest_return(tf);
    if (ip == s->raw && own()) {
        rm_raw_to_pm(tf);
        return 1;
    }
    if (ip >= s->rmcb && ip < s->rmcb + 2u * NRMCB && !((ip - s->rmcb) & 1)) {
        u32 i = (ip - s->rmcb) / 2;
        if (own() && rmcb_mine(i) && dctx->rmcb[i].used && !dctx->ending) {
            dpmi_rmcb(tf, i);
            return 1;
        }
        if (!own() || !dctx->ending)            /* a callback since freed, another context's (an app's, */
            dpmi_unimpl(tf, "rmcb-free");       /* reached while it isn't the one in the VM), or one while the
                                                   crash report is written: as if it returned at once */
        tf->eip = dl_rd16(vm_lin(tf->ss, tf->esp & 0xFFFF));
        tf->cs = dl_rd16(vm_lin(tf->ss, (tf->esp + 2) & 0xFFFF));
        SET16(tf->esp, tf->esp + 6);
        return 1;
    }
    return 0;
}

/* glos stat: the context as a JSON object, or null. */
u32 dpmi_stat(char *buf, u32 max)
{
    const struct dpmi_ctx *c = vm.thread->ctx;  /* the session's (an app's while the VM thread works for it) */
    if (!c)
        return (u32)ksnprintf(buf, max, "null");
    return (u32)ksnprintf(buf, max, "{\"bits\":%u,\"psp\":%u,\"held_kb\":%u,\"unbacked_kb\":%u,\"cap_kb\":%u}",
                          c->bits32 ? 32u : 16u, c->psp, c->frames * 4, c->lazy * 4, c->frame_cap * 4);
}
