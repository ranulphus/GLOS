/* The DPMI host (supervisor.md §12-§15; M4a). A DOS program in the system
 * VM switches to protected mode through INT 2Fh 1687h's entry and then runs
 * at ring 3 on the VM thread, in a context of its own: an address space, an
 * LDT and a virtual IDT. Its software interrupts arrive through DPL-3 gates
 * (as #GP for vectors 0-1Fh and 50h-5Fh), INT 31h is the API, and its
 * real-mode calls and reflected interrupts run nested on the same thread.
 *   host.c    contexts, the mode switch and the end, traps from ring 3,
 *             the virtual IDT and the trampolines
 *   deliver.c handlers the host calls: IRQs, INTs passed up, exceptions,
 *             real-mode callbacks, on the locked stack (M4b)
 *   level.c   client levels: a child program's own mode switch shares its
 *             parent's context (M4c)
 *   ldt.c     descriptors and selectors
 *   mem.c     linear and physical memory, DOS memory
 *   rmcall.c  nested real-mode execution, 0300h-0302h, the raw switch
 *   int31.c   the INT 31h functions */
#ifndef K_DPMI_H
#define K_DPMI_H
#include "arch.h"

#define LDT_ENTRIES    8192                     /* the most an LDT grows to */
#define LDT_FIRST_CAP  512                      /* what it starts at: a page (the memory diet, 2026-11-20) */
#define SEL_FIRST      16               /* 0000h's first index: selectors 04h-7Ch stay free for 000Dh */
#define RM_STACK_PARAS 0x100            /* 1687h's SI: the host's real-mode stack, 4 KB of the client's: an
                                           RM_SLICE for each of the real-mode calls that can nest (rmcall.c) */
#define RM_SLICE       512
#define RM_SLOTS       2                /* such stacks in pages of GLOS's in upper memory, one a page (docs/upper-memory.md U3) */
#define NRMCB          32               /* the stub's ARPLs: for every context together (M6) */
#define NSEGSEL        64               /* 0002h's selectors */
#define USER_BASE      0x00400000u      /* the user region (supervisor.md §4) */
#define USER_END       0xC0000000u
#define PHYS_WINDOW    0xE0000000u      /* 0800h: linear = physical from here to FFBFFFFFh */
#define LSTACK_SIZE    0x4000u          /* the locked host stack (§14.2) ... */
#define LSTACK_LIN     (USER_END - 0x10000u)    /* ... at the top of the user region, a hole below it */
#define LDT_ALIAS_LIN  (LSTACK_LIN - 0x20000u)  /* the LDT, read-only, for "MS-DOS" 0100h (M4d), a hole above */
#define NENTRY         32               /* handlers the host has called and not seen return */
#define NLEVEL         6                /* client levels: a client's children's own mode switches (M4c) */
#define EXC_NEST_MAX   5                /* exceptions inside exception handlers (CWSDPMI's rule) */

/* The trampoline page (SEL_TRAMP:offset), each entry a HLT that faults. */
#define TR_VEC       0x000u             /* + vector: the host's default PM handler for it */
#define TR_EXC       0x100u             /* + exception: the host's default exception handler */
#define TR_RAW       0x120u             /* 0306h: raw switch to real mode */
#define TR_SAVE      0x121u             /* 0305h: protected-mode state save/restore */
#define TR_VENDOR    0x122u             /* 0A00h "GLOS": the vendor API entry */
#define TR_MSDOS     0x123u             /* 168Ah "MS-DOS": Windows' extension entry (0100h: the LDT's selector) */
#define TR_RET       0x140u             /* + entry: a handler the host called returns (deliver.c) */
#define TR_RET10     (TR_RET + NENTRY)  /* + entry: an exception handler returns through the 1.0 frame's address */
#define TR_COUNT     (TR_RET10 + NENTRY)

struct farptr {
    u32 off;
    u16 sel;
    u8 b32;                             /* a handler: its client's bitness, which its frames follow (M4d) */
};

enum { BK_MEM, BK_PHYS, BK_HOST };

struct dpmi_ctx;
int dpmi_phys_maps(const struct dpmi_ctx *c, u32 phys, u32 size);      /* (12-25) an 0800h mapping of c's covers it */
struct block {                          /* 0501h, 0800h mappings and the host's own */
    u32 handle, lin, size;              /* size: a whole number of pages */
    u32 phys;                           /* (12-25) a BK_PHYS mapping's first page, physical (its frames: phys on) */
    u8 kind;                            /* BK_PHYS: not ours to free; BK_HOST: no handle */
    u8 level;                           /* the client level that made it (1: the first client) */
    struct block *next;
};

struct dosblk {                         /* 0100h */
    u16 seg, sel, nsel;
    u8 level;
    struct dosblk *next;
};

struct rmcb {                           /* 0303h */
    u8 used;                            /* the level that made it, 0 free */
    u16 stack_sel;                      /* DS for the handler: the real-mode stack */
    struct farptr pm, regs;
};

/* A handler the host called (deliver.c), until it returns to TR_RET + its
   index: what it interrupted, and how to go back. */
enum { PE_IRQ, PE_INT, PE_EXC, PE_RMCB };
struct pmentry {
    u8 kind;
    u8 switched;                        /* it moved to the locked stack */
    u8 vif;                             /* the virtual IF it interrupted */
    u8 frame10;                         /* PE_EXC: a 0212h handler, which returns through the 1.0 frame */
    u8 b32;                             /* the handler's bitness: its frame's */
    struct trapframe *at;               /* the frame it ran in (the same for every trap meanwhile) */
    struct trapframe saved;             /* what it interrupted */
};

/* A client level (level.c): a program's own mode switch inside a context
   that exists already (its parent's). It keeps what the level's end needs:
   its own identity while a child runs above it, where it started, and the
   parent's handler tables to put back. */
struct dpmi_level {
    u16 psp, env_seg, env_sel, psp_sel, rm_seg;
    u32 rm_sp, lin_floor, term_vec;
    u8 bits32;
    int depth;                          /* rm_nesting() at its mode switch ... */
    struct trapframe *frame;            /* ... and the frame it switched in */
    u32 npe;                            /* entries live when it began */
    struct farptr vidt[256], exc[32];   /* the parent's, back at the end (level 2 up) */
    u8 exc10[32];
};

struct dpmi_ctx {
    u32 cr3;                            /* its page directory */
    u32 *ldt;                           /* LDT_ENTRIES descriptors (two dwords each): a sparse window (mm_win_sparse) ... */
    u32 ldt_cap;                        /* ... whose first ldt_cap entries have frames: LDT_FIRST_CAP, doubled as its
                                           clients want more; the rest read as zeros (not present) */
    u16 ldt_alias;                      /* "MS-DOS" 0100h: a selector for it, read-only; 0 until asked */
    u8 tsr_pending;                     /* the client's program called INT 21h 31h: it goes resident ... */
    u16 resident_parent;                /* ... and its context with it, until this program (its parent) ends */
    u16 xbuf_seg;                       /* dosx.c: DOS memory for 16-bit clients' INT 21h buffers */
    u16 xret_ds, xret_es, xret_si;      /* the segments (and SI) its last DOS call returned */
    u16 dta_sel, dta_off;               /* the client's DTA (1Ah), 0: its PSP's */
    u8 *ldt_used;                       /* ldt_cap bytes */
    u8 bits32;                          /* a 32-bit client */
    void *machine;                      /* a native machine's client (N6d): its machine (struct ndm), whose
                                           memory dl_* reach; 0: the system VM's or an app's */
    u16 psp, env_seg;                   /* real-mode segments */
    u16 psp_sel, env_sel;
    u16 rm_seg;                         /* the host's real-mode stack: the client's 1687h block */
    u32 rm_sp;
    struct farptr vidt[256];            /* 0204h/0205h; sel 0: the host's own handler */
    struct farptr exc[32];              /* 0202h/0203h, 0210h/0211h; sel 0: the host's own */
    u8 exc10[32];                       /* set by 0212h: the handler returns through the 1.0 frame */
    u32 rm_prev[256];                   /* the real-mode vector that a PM hook or an RMCB took over (§14.5) */
    struct rmcb rmcb[NRMCB];
    u16 lsel[2];                        /* the locked stack, 16- and 32-bit (the other made when needed) */
    struct dpmi_level lv[NLEVEL];       /* lv[nlv - 1]: the client running now */
    u32 nlv;
    u32 term_vec;                       /* the running client's own terminate address (PSP:0Ah) */
    u32 lstack_use;                     /* entries that moved onto it */
    struct pmentry pe[NENTRY];
    u32 npe, exc_depth;
    struct thread *hs_owner;            /* whose entries pe[] holds (while npe): one thread's at a time (deliver.c) */
    u8 hs_owner_dos_wait;               /* that thread waits for another's DOS call (app.c): no entry waits for it */
    u32 cr2;                            /* the last page fault's address */
    struct { u8 level, rw, hit; u32 lin; } wp[4];       /* 0B00h watchpoints: DR0-DR3 */
    u32 db_rf;                          /* an execute watchpoint fired here: resume past it (RF) */
    u8 fpu_msw;                         /* 0E01h: bit 0 MP, bit 1 EM, in CR0 while the client runs */
    u8 ending;                          /* a crash report is being written: no more handlers */
    struct { u16 seg, sel; } segsel[NSEGSEL];   /* 0002h */
    struct block *blocks;
    u32 next_handle;
    u32 lin_floor;                      /* the first 0501h block: the rest go above it (§12.3) */
    u32 frames;                         /* physical frames held */
    u32 lazy;                           /* pages of its blocks still to be backed when first touched */
    u32 frame_cap;                      /* the most it may hold (the session's profile's memory), 0 none */
    struct dosblk *dosblks;
    struct app *app;                    /* a GLOS app's context (kernel/app/app.c), or 0: a session's */
    u8 no_app;                          /* glos run --app was refused for it: not asked again */
    u8 oom_warned;                      /* GLOS-WARN dpmi-no-memory said once for it (mem.c lin_fault) */
    u8 refused_said;                    /* mem.c reserve's refusals said once each for it: 1 capped, 2 overcommit,
                                           4 filled (GLOS-DPMI ...) */
    struct shlib *shlib;                /* the shared library it maps (shlib.c), or the copy its MAP is loading */
    u32 shlib_lin;                      /* where: its window's linear address (CS base + GLOS_MOD_AT); 0 until mapped */
};

struct app;
struct thread;
/* (deliver.c) The handler entries' owner gone: npe back to 0 (wakes an entry that waited for the stack). */
void dpmi_hs_freed(void);
extern struct dpmi_ctx *dctx;           /* the context loaded: the running thread's own (VM and app threads), or 0 */
void dpmi_ctx_load(struct dpmi_ctx *c); /* another one (or none) loaded: page directory, LDT, watchpoints */
void dpmi_user_init(struct thread *vm); /* the switch hook, and the FPU as the VM thread's */
void dpmi_native_leave(void);           /* the kernel's space back if a native machine's is loaded (kernel/vm/ndm.c) */
void dpmi_ctx_say(const char *where);   /* (#94) the loaded space and LDT against the thread's own, to the log */
void fpu_fork(struct thread *t);        /* a new thread's FPU state: the running one's, as it is */
void fpu_area_init(u8 *a);              /* a clean FPU state (FNINIT's, MXCSR 1F80h) in a new thread's area */
void fpu_drop(struct thread *t);        /* the thread is ending */
u32 dpmi_stat(char *buf, u32 max);      /* glos stat: the context as a JSON object, or null */

/* host.c */
void dpmi_init(void);
void dpmi_1687(struct trapframe *tf);   /* INT 2Fh AX=1687h from V86 mode */
void dpmi_rm_slot_add(u16 seg);         /* a page of GLOS's for the host's real-mode stack (RM_STACK_PARAS, U3) */
void dpmi_rm_slots_clear(void);         /* (at the leave: no slots)  */
void dpmi_rm_slot_free(u16 seg);        /* a level's stack back, if it was a slot */
int dpmi_v86_bp(struct trapframe *tf);  /* #UD at one of the stub's ARPLs: 1 if it was the host's */
void dpmi_dos_exit(struct trapframe *tf, u8 n, u32 next);       /* V86 INT 21h 4Ch/00h: a client's program may be ending */
void dpmi_to_pm(struct trapframe *tf, u16 cs, u32 eip, u16 ss, u32 esp, u16 ds, u16 es);
void dpmi_to_v86(struct trapframe *tf, u16 cs, u32 ip, u16 ss, u32 sp, u16 ds, u16 es);
void dpmi_iret(struct trapframe *tf);   /* pop an interrupt frame from the client's stack */
void dpmi_unimpl(struct trapframe *tf, const char *what);
void dpmi_end(struct trapframe *tf, u8 code, int killed);       /* the client ends: its context, then DOS */
void dpmi_machine_end(void);            /* a native machine ends: its client's context goes (its thread; N6d) */
u32 sp_of(const struct trapframe *tf);  /* ESP, or SP on a 16-bit stack */
void set_sp(struct trapframe *tf, u32 sp);
void pm_soft_int(struct trapframe *tf, u8 n, u32 next); /* INT n in protected mode, through the virtual IDT */

/* deliver.c */
int dpmi_irq(struct trapframe *tf, u8 vec);     /* an IRQ to the client's PM handler: 1 if it has one */
int dpmi_passup(struct trapframe *tf, u8 n, u32 next);  /* V86 INT 1Ch/23h/24h: 1 if a PM handler takes it */
void dpmi_exception(struct trapframe *tf);      /* a fault in protected mode: the client's handler, or the end */
void dpmi_rmcb(struct trapframe *tf, u32 i);    /* V86 code called RMCB i */
void dpmi_entry_return(struct trapframe *tf, u32 i, int via10);        /* SEL_TRAMP:TR_RET(10) + i */
void dpmi_exc_default(struct trapframe *tf, u32 v);     /* SEL_TRAMP:TR_EXC + v: chained to the host's */
void dpmi_exc_unhandled(struct trapframe *tf, u32 v, u32 err);  /* no client handler: the default action */
u32 rm_vector(u8 vec);                  /* the IVT's vector, past the client's own RMCB (§14.5) */
void crash_report(struct trapframe *tf, const char *why);       /* kernel/dbg/crash.c */

/* level.c */
int level_push(struct trapframe *tf);   /* a child's mode switch: 0, or a DPMI error */
void level_pop(int psp);                /* the running child ends; psp: its PSP is still there */
void level_init(struct trapframe *tf);  /* level 1, at the first client's mode switch */

/* ldt.c */
void ldt_init(struct dpmi_ctx *c);
int ldt_alloc(u32 n);                   /* the first of n free consecutive indices, or -1 */
u16 ldt_new(u32 base, u32 limit, u8 access, u8 flags);  /* 0 if the LDT is full */
int ldt_free(u16 sel);
int ldt_valid(u16 sel);                 /* one of the client's allocated selectors */
u32 sel_base(u16 sel);
void dpmi_vendor_2f(struct trapframe *tf);
void dpmi_tsr_seen(void);
int dosx_int21(struct trapframe *tf);   /* a 16-bit client's INT 21h, translated: 1, or 0 to reflect */
u16 dpmi_seg_sel(u16 seg);              /* 0002h: a selector for a real-mode segment, 0 if none */
int ldt_alias_sel(void);                /* "MS-DOS" 0100h's selector, made the first time; 0 if it can't be */
int lin_alias(u32 lin, const void *kva, u32 size);      /* kernel memory, read-only for the client, at lin */
u32 sel_limit(u16 sel);                 /* in bytes, granularity applied */
void sel_set_base(u16 sel, u32 base);
void sel_set_limit(u16 sel, u32 limit);
int sel_set_desc(u16 sel, u32 lo, u32 hi);      /* validated (DPL 3, code or data) */
void sel_get_desc(u16 sel, u32 *lo, u32 *hi);
int sel_lin(u16 sel, u32 off, u32 len, u32 *lin);       /* sel:off..+len inside the limit: its linear address */
int user_rd(u16 sel, u32 off, void *dst, u32 n);        /* 0, or -1 if outside or not mapped */
int user_wr(u16 sel, u32 off, const void *src, u32 n);

/* mem.c */
void lin_free_all(struct dpmi_ctx *c);
void lin_free_level(u32 level);         /* the blocks a client level made */
int lin_alloc(u32 size, struct block **out);    /* 0, or a DPMI error */
int lin_free(u32 handle);
int lin_resize(u32 handle, u32 size, struct block **out);
int lin_resize2(u32 handle, u32 size, int now, struct block **out);     /* 0505h: now, commit what it gains */
int lin_alloc_at(u32 lin, u32 size, int now, struct block **out);      /* 0504h */
int lin_in_block(u32 lin);              /* inside a 0501h/0504h block of the client's */
void lin_info(u32 *out12);              /* 0500h's twelve dwords */
int lin_fault(u32 lin);                 /* a page fault on a page still to be backed: 1 when it now is */
int lin_ro_write(u32 lin, int fixup, u32 eip);  /* (CR0.WP) the kernel's write to a client's read-only page */
u32 lin_private(u32 lin, int *made);    /* (S6) a shared library's code page made the context's own: its frame, or 0 */
int lin_lock(u32 lin, u32 size);        /* 0600h: back what isn't yet; 0, or 0x8013 */
int phys_map(u32 phys, u32 size, u32 *lin);
int phys_unmap(u32 lin);
int win_map(const void *kmem, u32 bytes, u32 *lin);     /* a window's pixels into the context (app/api.c) */
int lin_reserve(u32 bytes, u32 *lin);                   /* addresses with nothing behind them yet (gpu.c) */
int lin_host(u32 lin, u32 size);        /* host memory in the context: committed, no handle */
int lin_is_free(u32 lin, u32 size);     /* 1: in the user region, no block of the context's there */
int lin_shared(u32 lin, const u32 *code, u32 ncode, const u32 *init, u32 ninit, u32 rw);
                                        /* a shared library's window (shlib.c): 0, or a DPMI error */
int page_attr(u32 handle, u32 off, u32 n, u16 *attr, int set, u32 *done);      /* 0506h/0507h */
int page_map(u32 handle, u32 off, u32 n, u32 phys, int device);                 /* 0508h/0509h */

/* shlib.c: shared libraries (docs/v1/shared-toolkit-plan.md; API 2.32's MODULES) */
struct shlib;
int shlib_call(struct trapframe *tf, u32 n);    /* MODULES' function n (MAP, INFO): the call's answer */
void shlib_drop(struct dpmi_ctx *c);    /* its context ends: the copy's user gone (freed at none), or its load's own */
int shlib_name(const struct dpmi_ctx *c, char *out, u32 room); /* "name=GUI ver=1.0 stamp=..." if it maps one: 0 */
int shlib_code(const struct dpmi_ctx *c, u32 *lin, u32 *bytes); /* (S6) its library's code window, linear: 0, or -1 */
u32 shlib_stat_ctx(const struct dpmi_ctx *c, char *buf, u32 max);       /* glos stat: ,"lib":{...}, or nothing */
u32 shlib_stat(char *buf, u32 max);     /* glos stat: the copies in memory, a JSON array */
extern u8 shlib_gui_refused;            /* (Desktop 12-20) GUI's last MAP refused: 1 missing or damaged, 2 too old (the
                                           desktop clears it as it starts its shell: its notice says why) */
void shlib_linger_set(u32 seconds);     /* a copy kept this long after its last user (glos shlib linger; 0: none) */
u32 shlib_linger(void);

/* rmcall.c */
struct rmregs {                         /* 0300h's structure ([DPMI0.9]) */
    u32 edi, esi, ebp, reserved, ebx, edx, ecx, eax;
    u16 flags, es, ds, fs, gs, ip, cs, sp, ss;
} __attribute__((packed));
enum { RM_INT, RM_FAR, RM_IRET };
int rm_call(struct trapframe *from, struct rmregs *r, int kind, u8 vec, const u16 *words, u32 nwords);
                                        /* from: the PM frame that asks (or 0); 0, or -1 */
struct trapframe *rm_pm_caller(void);   /* the PM frame the innermost real-mode call came from, or 0 */
int rm_nest_return(struct trapframe *tf);       /* #UD at the nest breakpoint: 1 if it was one */
void rm_reflect(struct trapframe *tf, u8 vec);  /* a PM software INT to real mode, general registers through */
void rm_irq(struct trapframe *tf, u8 vec);     /* an IRQ while the client runs: its real-mode handler, nested */
void rm_raw_to_pm(struct trapframe *tf);        /* the stub's raw-switch ARPL */
void rm_raw_to_rm(struct trapframe *tf);        /* SEL_TRAMP:TR_RAW */
int rm_nesting(void);
struct trapframe *rm_nest_frame(int d); /* the frame of the nested call at depth d (1: the outermost), or 0 */
void rm_nest_end(int d) __attribute__((noreturn));      /* that call returns from where the code inside it is */
void rm_unwind_to(int depth, struct trapframe *f, struct trapframe *tf) __attribute__((noreturn));
                                        /* a client ended inside nested calls: tf on in f, at that depth */

/* host.c */
void fpu_msw_set(u32 msw);              /* CR0.MP/EM as the code about to run wants them (bit 0 MP, 1 EM) */
extern u32 fpu_msw_dos;                 /* DOS's own, from the start */

/* int31.c */
void int31(struct trapframe *tf);
int dpmi_db_hit(void);                  /* a #DB anywhere: note watchpoints that fired (DR6); 1 if any did */
void wp_load(void);                     /* the loaded context's watchpoints into the debug registers */
int rmcb_mine(u32 i);                   /* callback i is the loaded context's */
void rmcb_vectors_back(const struct dpmi_ctx *c);   /* (12-24) real-mode vectors on its callbacks put back */
void rmcb_free_ctx(const struct dpmi_ctx *c);   /* its callbacks' addresses free again (a level's, or all) */
void wp_clear_level(u32 level);         /* a level's watchpoints go with it */

/* The running client's real-mode memory (N6d): its machine's on a native machine's thread, else the system VM's,
   as vm_ptr and vm_rd* have it. Past a machine's memory: reads 0, writes go nowhere (dl_ptr: a sink). */
u8 *dl_ptr(u32 lin);
u32 dl_rd8(u32 lin);
u32 dl_rd16(u32 lin);
u32 dl_rd32(u32 lin);
void dl_wr8(u32 lin, u32 v);
void dl_wr16(u32 lin, u32 v);

/* A thread's real-mode state (N6d: the system VM's thread's, and each native machine's: a machine's client's
   real-mode calls run on its own thread, in its own memory): rm_call's nested calls, and the terminate addresses
   DOS is about to go to (host.c: each client the host saw end leaves its own, for the term ARPL). */
#define RM_NEST_MAX (RM_STACK_PARAS * 16 / RM_SLICE)
struct rm_state {
    struct {
        u32 save;                       /* nest_enter's stack, for nest_leave */
        struct trapframe *f;
        struct trapframe *from;         /* the protected-mode frame that called, or 0 */
    } n[RM_NEST_MAX];
    int depth;
    u32 term[NLEVEL];
    u32 nterm;
};
struct rm_state *rm_state(void);        /* the running thread's */
int rm_nesting_vm(void);                /* the system VM's thread's nesting (the disk cache's: its BIOS calls) */

/* The real-mode side of the host's entries: the system VM's in the loader's stub (bootinfo's offsets in
   vm.loader_cs), a native machine's in its BIOS page (kernel/vm/ndm.c, N6d). Offsets in cs: the mode switch, the
   nested call's return, the raw switch, a client's terminate address (PSP:0Ah) and NRMCB callbacks (ARPLs), a
   RETF (0305h's real-mode save), an INT 21h (the end's: 4Ch from protected mode) on end_ss:end_sp. */
struct dpmi_stub {
    u16 cs;
    u16 dpmi, nest, raw, term, rmcb;
    u16 retf, int21;
    u16 end_ss, end_sp;
};
const struct dpmi_stub *dpmi_stub(void);        /* the running thread's */

#endif
