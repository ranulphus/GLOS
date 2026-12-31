/* CPU tables, traps and the way back to the loader (supervisor.md §3, §6). */
#ifndef K_ARCH_H
#define K_ARCH_H
#include "types.h"

/* Selectors, fixed (supervisor.md §3.1). */
#define SEL_KCODE    0x08
#define SEL_KDATA    0x10
#define SEL_TSS      0x18
#define SEL_DFTSS    0x20
#define SEL_LDT      0x28
#define SEL_ESPFIX   0x30
#define SEL_CODE16   0x38
#define SEL_BIOS     0x40       /* ring-3 data at 400h: the 0040h that Windows-era code loads (GTA, M4c) */
#define SEL_TRAMP    0x4B       /* ring-3 code: the host's trampolines (kernel/dpmi) */
#define SEL_TRAMPD   0x53       /* its data alias */
#define SEL_BIOS5B   0x5B       /* the same as 40h (M1-M4b's BIOS selector) */
#define SEL_DATA16   0x60       /* 16-bit data at the resident stub, to leave protected mode */
#define TRAMP_LIN    0x3FF000u  /* the trampoline page, in PDE 0's table, so in every address space */

/* The physical PIC's vectors (supervisor.md §3.2). */
#define IRQ_BASE_MASTER 0x50
#define IRQ_BASE_SLAVE  0x58

struct trapframe {
    u32 edi, esi, ebp, kesp, ebx, edx, ecx, eax;        /* pushal */
    u32 gs, fs, es, ds;
    u32 vec, err;
    u32 eip, cs, eflags;
    u32 esp, ss;                                        /* privilege change only */
    u32 v86_es, v86_ds, v86_fs, v86_gs;                 /* from V86 only */
};

void cpu_init(u32 cs16_base, u32 ds16_base, u32 ret_off);
void cpu_features(u32 cpuid_edx);
void set_irq_handler(int irq, void (*fn)(struct trapframe *));
u32 irq_spurious_count(int irq);              /* (12-31) IRQ 7's or 15's spurious ones dropped */
void cpu_io_trap(u32 port, int trap);
void cpu_io_fm(int pass);               /* (12-24) 388h-38Bh in the machines' map: passed (the FM chip's machine's turn) */
void cpu_io_status(int pass);            /* 3DAh and 3BAh in the machines' map: passed (a full-screen machine's turn)
                                           or trapped */
void cpu_io_reach(int on);               /* the I/O map in reach (the system VM), or every port trapped (an app) */
void cpu_set_esp0(u32 esp0);
void cpu_set_code16_base(u32 base);
void cpu_int_redirect(u32 vec, int redirect);
u32 cpu_irq_count(int irq);             /* interrupts taken on a line since the start */
void cpu_reboot(void) __attribute__((noreturn));        /* the machine reset */
void cpu_set_cr4(u32 set, u32 clear);   /* only when cpu_has_cr4 */
void cpu_set_ldt(const void *base, u32 limit);  /* the current context's LDT (selector 28h); 0 limit: none */
const void *cpu_ldt_now(u32 *limit);    /* (#94) the LDT last loaded, and its limit */
u32 cpu_desc_hi(u32 sel);               /* the high dword of a GDT or LDT descriptor (0 if out of range) */
void set_trap_handler(int vec, int (*fn)(struct trapframe *));    /* returns 1 if handled */
void panic(const char *why, struct trapframe *tf) __attribute__((noreturn));

/* vm/v86.c: traps from the system VM (EFLAGS.VM set in the frame) */
void vm_user_entry(struct trapframe *tf);       /* every entry from V86 mode or ring 3 */
void vm_user_exit(struct trapframe *tf);        /* every way out (trap_exit), to any ring */
void vm_exception(struct trapframe *tf);
int vm_gp_fast(struct trapframe *tf);           /* a #GP from V86 code that needs only its instruction done: 1, done */
void vm_return(struct trapframe *tf);
void ndm_exception(struct trapframe *tf);       /* a native machine's (kernel/vm/ndm.c) */
void ndm_return(struct trapframe *tf);

extern u32 cpu_cr4_bits;        /* CR4 bits that stick (0 without CR4) */
extern int cpu_has_cr4;
extern int cpu_fxsr;            /* CR4.OSFXSR on: the FPU's state is FXSAVE's 512 bytes (SSE's registers too) */

/* arch/mtrr.c: memory types by the MTRRs (GLOS_FN_CACHE) */
#define MTRR_WC 1
#define MTRR_WB 6
struct dpmi_ctx;
void mtrr_init(u32 cpuid_edx);
int mtrr_set(struct dpmi_ctx *c, u32 lin, u32 bytes, u32 type);    /* 0; -1 the CPU can't; -2 a bad range */
void mtrr_release(struct dpmi_ctx *c);  /* its changes undone */
int mtrr_wc(u32 base, u32 bytes, int on);       /* a range write-combining by a variable MTRR, or GLOS's off:
                                                   0; 1 so already; negative: why not (mtrr.c) */
int mtrr_wc_page(struct dpmi_ctx *c, u32 base, u32 bytes, int on);     /* 4 to 64 KB of a card's own write-combining, for
                                                   the program c (0: the MTRR command), or off: as mtrr_wc; -6 another's */
u32 mtrr_dev_flags(u32 phys);           /* the cache bits of a program's mapping of device memory there */
int mtrr_is_wc(u32 phys);               /* the CPU's ranges make it write-combining (DRAW CACHE's query, 2.19) */
u32 mtrr_text(char *out, u32 room);     /* the variable ranges, a line each */
int mtrr_vga(int on);                   /* A0000h-AFFFFh write-combining (a fixed range), or as found: 0; -1 the
                                           CPU can't */
void mtrr_leave(void);                  /* GLOS's ranges off again */
int mtrr_pat_wc(void);
void cpu_caches_flush(void);            /* (12-25) WBINVD: every cache written back and emptied */                  /* (N6g.6c) the PAT's entry 1 write-combining: a page's PWT alone makes it WC */
int mtrr_fixed_ok(void);                /* (N6g.6c) the fixed ranges usable for WC (mtrr_set's) */
void mtrr_release_range(u32 lin, u32 bytes);    /* (N6g.6c) those units as at boot, whoever had them */
#define MM_PAT_WC 0x08u                 /* (... that PWT, in a 4 KB entry: mtrr_pat_wc() first) */
#define MM_PWT 0x08u                    /* (2.45) PWT alone without the PAT: write-through (cache_xms) */

/* kernel/dpmi: traps from a DPMI client (ring 3), and the way back to it */
void dpmi_trap(struct trapframe *tf);
int dpmi_gp_fast(struct trapframe *tf);         /* a DPMI program's CLI or STI done at once (1), or 0: the general way */
int lin_fault(u32 lin);                         /* kernel/dpmi/mem.c: a client page backed on its first touch */
int lin_ro_write(u32 lin, int fixup, u32 eip);  /* kernel/dpmi/mem.c: CR0.WP's fault, settled: 1 if retried */
void dpmi_return(struct trapframe *tf);
int dpmi_db_hit(void);                  /* kernel/dpmi: a #DB was a client watchpoint (noted) */

/* stubs.S */
u32 try_rd_cr4(u32 *v);
u32 try_wr_cr4(u32 v);
u32 try_rd32(u32 addr, u32 *v);
u32 try_wr8(u32 addr, u32 v);
u32 try_rdmsr(u32 msr, u32 v[2]);       /* an MSR read: 0, or 1 + the fault's vector (#GP: no such MSR) */
u32 try_wrmsr(u32 msr, u32 lo, u32 hi); /* an MSR write: 0, or 1 + the fault's vector */
u32 ucopy(void *dst, const void *src, u32 n);   /* 0, or 1 + the vector of a fault */
u32 nest_enter(struct trapframe *f, u32 *save);
void nest_leave(u32 saved_esp, u32 value) __attribute__((noreturn));
void frame_resume(struct trapframe *f) __attribute__((noreturn));
void frame_start(const struct trapframe *f, u32 top) __attribute__((noreturn));
_Static_assert(sizeof(struct trapframe) == 92, "stubs.S frame_start copies 23 dwords");
void leave_to_loader(u32 code, u32 loader_cr3) __attribute__((noreturn));

#endif
