/* Threads and the scheduler (supervisor.md §7). Every thread has its own
 * kernel stack; the system VM is one of them, entered and left through
 * traps on its stack. A switch happens only in schedule(), with interrupts
 * off: from a thread that blocks, sleeps or yields, or on the way out of an
 * interrupt or a trap from V86 mode when a reschedule is due. Kernel
 * threads run with interrupts on and are preemptible unless they raise the
 * preempt count; the trap paths of the system VM run with interrupts off
 * and are never preempted midway.
 *
 * Threads that run user-mode code (M6): the system VM's, and one for each
 * GLOS app (kernel/app/app.c). Each has a virtual interrupt flag, may have a
 * DPMI context (an address space, an LDT), and has the FPU's state while
 * another of them has the FPU. The switch hook loads what the next one
 * needs (kernel/dpmi/host.c). */
#ifndef K_SCHED_H
#define K_SCHED_H
#include "types.h"

struct trapframe;

#define FPU_AREA 512u                       /* a user thread's FPU state: FXSAVE's 512 bytes (FNSAVE uses 108 of them) */
#define THREAD_STACK 16384u                 /* the ssh thread peaked at 5,420 bytes of 8 KB, and IRQs nest on it */

enum { PRIO_URGENT, PRIO_NORMAL, PRIO_BULK, PRIO_IDLE };
enum { T_READY, T_RUNNING, T_BLOCKED, T_DEAD };

struct thread {
    u32 esp;                            /* saved by switch_to */
    u8 *stack;                          /* the lowest address; a canary lives there */
    u32 stack_top;
    u8 state, prio;
    u16 slice;                          /* ticks left in this turn */
    const char *name;
    struct thread *next;                /* in a run queue or a wait queue */
    struct thread *snext;               /* in the sleepers (thread_sleep_until, thread_wait) */
    struct waitq *waiting_on;           /* thread_wait: the queue it may be woken from */
    u8 timed_out;
    struct thread *all;                 /* every thread, for reports */
    void (*fn)(void *);
    void *arg;
    u32 wake_at;                        /* sleeping: the tick to wake at */
    u32 ticks;                          /* ticks spent running */
    u32 esp0;                           /* where a trap from user mode builds its frame (TSS.ESP0) */
    u8 user;                            /* TU_: it runs user-mode code */
    u8 vif;                             /* ... whose virtual interrupt flag this is (EFLAGS.VIF in V86 mode with VME) */
    u8 front;                           /* woken, it goes first in its class, whatever it has run (the VM thread) */
    u8 ahead;                           /* in a run queue: it goes first */
    u8 patient_io;                      /* its disk waits run with interrupts on and nap (ide.c's k_ms): a kernel
                                           thread that does long disk work (DEFRAG's run) and leaves the CPU to the
                                           others meanwhile, as the VM's DOS calls do (ide_patient) */
    u32 vrun;                           /* the normal class: ticks it has run, from the class's floor when it began */
    void *ctx;                          /* ... in this DPMI context (struct dpmi_ctx), or 0; TU_NDOS: its machine */
    u32 space;                          /* TU_NDOS: its machine's address space (a page directory) */
    u8 *fpu;                            /* ... and its FPU state (FPU_AREA) while it isn't in the FPU */
    u32 prof_runs;                      /* glos pmc prof (branch prof-diag): times switched to, and TSC cycles run */
    u64 prof_cyc;
    u8 stack_warned;                    /* (2026-12-09) its stack ran low once: said (cpu.c's trap path) */
    u8 painted;                         /* (2.38) its stack painted when made (STACK_PAINT): THREAD_LIST's high-water */
    u32 id, switches;                   /* (2.38) its own number (the idle thread's 0); times switched to */
    const char *wait_why;               /* (2.38) the function that last waited or slept (THREAD_LIST's wait, where
                                           its queue has no name): thread_wait's and the others' __func__ */
};
void sched_prof_reset(void);
struct glos_sys_thread;
u32 sched_thread_records(struct glos_sys_thread *r, u32 max);   /* (2.38) THREAD_LIST's: how many in all */
u32 sched_prof_dump(char *buf, u32 max);

enum { TU_NONE, TU_VM, TU_APP, TU_NDOS };     /* TU_NDOS: a native machine's V86 code (kernel/vm/ndm.c) */

struct waitq {
    struct thread *head;
    const char *name;                   /* (2.38) why a thread waits here, a word (THREAD_LIST's wait): "keys",
                                           "network", "lock"; 0: the waiting function's name is given instead */
};
#define WAITQ(n) { 0, (n) }             /* a named queue's initializer: static struct waitq q = WAITQ("disk"); */
static inline struct waitq *waitq_named(struct waitq *q, const char *n) { q->name = n; return q; }

extern struct thread *current;

void sched_init(void);                  /* the caller becomes the idle thread */
void sched_idle(void) __attribute__((noreturn));
struct thread *thread_create(const char *name, int prio, void (*fn)(void *), void *arg);
/* ... with a stack of its own size (SHELL_STACK: a shell session's, whose lines start machines on it) */
struct thread *thread_create_sized(const char *name, int prio, void (*fn)(void *), void *arg, u32 stack);
#define SHELL_STACK 32768u                  /* (bench A, 2026-12-09: a shell thread's line starting a machine reached
                                               15.7 KB of 16 with the RTC's tick nested on it; past it, the heap's
                                               block below was overwritten, and the heap grew until it was full) */
#define SSH_STACK 32768u                    /* sshd's one thread: ML-KEM's Keccak left it 1.6 KB of 16 in Loop A
                                               (sshc-pq, 2026-12-09: stack_guard's first catch) */
struct thread *thread_new(const char *name, int prio, void (*fn)(void *), void *arg, int user);
                                        /* the same, 0 without memory; user: TU_ (a suspended start: thread_go) */
void thread_go(struct thread *t);       /* a thread_new() thread becomes ready (interrupts off) */
extern void (*sched_switch)(struct thread *next);       /* called before every switch to another thread */
void thread_exit(void) __attribute__((noreturn));

/* With interrupts off. */
void schedule(void);
void thread_block_at(struct waitq *q, const char *why);     /* until thread_wake(q) */
#define thread_block(q) thread_block_at((q), __func__)
int thread_wake(struct waitq *q);       /* every waiter; 1 if any */
void sched_resched(void);               /* switch at the next safe point */
void sched_front(struct thread *t);     /* a ready thread goes first in its class, and gets the CPU soon */
int sched_urgent_turn(void);            /* urgent threads run now, then the caller goes on before anyone else
                                           (none inside an IRQ handler before its EOI: in_irq) */
int in_irq(void);                       /* (kernel/arch/cpu.c) an IRQ's handler is under way, its EOI not sent */
void sched_nudge(struct thread *t);     /* something came for it: the CPU now, if it has run less than the running one */

/* With interrupts on or off; they come back as they were. */
/* (2.38: each a macro passing its caller's name, THREAD_LIST's wait where the queue has none) */
void thread_sleep_until_at(u32 tick, const char *why);
#define thread_sleep_until(tick) thread_sleep_until_at((tick), __func__)
int thread_wait_at(struct waitq *q, u32 tick, const char *why); /* thread_wake(q) (1) or tick reached (0); tick 0:
                                                                   none */
#define thread_wait(q, tick) thread_wait_at((q), (tick), __func__)
void thread_yield(void);
void preempt_disable(void);
void preempt_enable(void);

void sched_tick(void);                  /* every kernel tick, from the clock's IRQ */
void sched_watch(struct trapframe *tf); /* ... and after it: a kernel thread that never lets go is a panic */
void sched_trap_exit(struct trapframe *tf);     /* the end of an IRQ or a trap from V86 */
void sched_report(void);                /* GLOS-SCHED lines */
void sched_panic_report(void);          /* GLOS-PANIC thread= lines */
u32 sched_ps(char *buf, u32 max);       /* glos ps: a line per thread */
u32 sched_stat(char *buf, u32 max);     /* glos stat: "NAME":ticks for each thread */

u32 sched_idle_ticks(void);             /* ticks the processor was halted (M9) */
u32 sched_threads(void);

#endif
