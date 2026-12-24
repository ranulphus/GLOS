/* GLOS apps (PRD §5.4, §6.8; docs/milestones-m6.md step A).
 *
 * An app is a DPMI client with a thread of its own. It starts as any DOS
 * program does: the resident stub EXECs it, its own stub switches to
 * protected mode, and it runs as a session on the VM thread. When it calls
 * the GLOS API's init (api.c) its context moves to a new thread, which goes
 * on from that call's return; the VM thread goes back to the stub, which
 * asks for its next job as if the program had ended. DOS still has the
 * program as a process, the stub's child.
 *
 * On its thread the app runs its protected-mode code, preempted like any
 * thread, and the DPMI host serves what needs no real mode there: memory,
 * descriptors, handlers, exceptions. What needs real mode needs the system
 * VM: every real-mode call the host would make for it (rm_call(): a DOS or
 * BIOS call reflected or through 0300h, a DOS memory block) is made by the
 * VM thread instead, when the stub asks for its next job: nothing else is
 * in DOS then. The app's thread waits. For the length of the call the VM
 * thread is the app's (it "adopts" it): the app's context is loaded, so its
 * real-mode callbacks and whatever they call run as they would in a
 * session, and DOS is given the app's state:
 *   - its PSP and DTA, in DOS's swappable data area;
 *   - its current drive and directory, set only when DOS has another;
 *   - the real-mode vectors it changed: the table is the system's while the
 *     app is out of the VM, compared with it when the app leaves and its
 *     changes put back when it returns;
 *   - a parent's stack frame for DOS to end it through. DOS ends a process
 *     by going back into its parent's last INT 21h frame, kept in the
 *     parent's PSP; the parent is the stub, which has made other calls
 *     since, so for the call that frame is a spare one on the stub's kill
 *     stack, and DOS goes on at the program's terminate address, which the
 *     mode switch pointed at the host (host.c terminated()).
 *
 * An app's end (INT 21h 4Ch, a kill, a crash) frees its context on its own
 * thread, which then has the VM thread make one last call for it, INT 21h
 * 4Ch as the program; an end inside a call the VM thread is making (in a
 * callback, in real mode, DOS's own abort) ends that call. Either way DOS
 * has ended the process when the VM thread sees the terminate address, and
 * the thread ends.
 *
 * While a session runs (a DOS command, a program that has yet to become an
 * app, an app's own child program) every app is paused at its next trap:
 * the session owns the machine (PRD §6.9), and calls into the VM wait for
 * the stub anyway.
 *
 * An app reaches no port (the TSS's I/O map is out of reach while its
 * thread runs): dev.c answers, with a timer and a PIC of the app's own. Its
 * interrupts are raised there and given to its protected-mode handlers
 * here, at a return to its code with its virtual interrupt flag on; a wait
 * in the kernel for it (its sleep, the BIOS's wait) ends early for one, and
 * the call is made again when the handler has returned.
 *
 * glos run --app makes an app of a program that never asks: at its first
 * return to its own protected-mode code where init would be allowed. */
#include <string.h>

#include "kapi.h"
#include "glos/bootinfo.h"
#include "agent.h"
#include "gdbprog.h"
#include "app.h"
#include "appint.h"
#include "desk.h"
#include "dpmi.h"
#include "io.h"
#include "kprintf.h"
#include "midi.h"
#include "mixer.h"
#include "mm.h"
#include "ndm.h"
#include "present.h"
#include "session.h"
#include "sock.h"
#include "timer.h"
#include "vm.h"
#include "watch.h"
#include "gpucard.h"

static struct app *apps, *pending;
static struct app *callq, *callq_tail;
static struct app *adopted;                     /* the VM thread is making a call for it ... */
static int base;                                /* ... which is the nested call at this depth ... */
static u8 ending;                               /* ... its last */
static u8 exclusive;                            /* ... or one that runs a program: the other apps wait */
static struct waitq pauseq = WAITQ("paused");
static u32 next_id = 1, napps;
static struct cwd dos_has, sys_cwd;             /* DOS's drive and directory now; the system VM's own */
static struct {                                 /* the system VM's own, while the VM thread is an app's */
    u8 vif;
    void *job;
    void *ctx;                                  /* (a console job's DPMI program's, at INT 28h: M9) */
    u16 psp;
    u32 dta, ps_stack;
    u32 ivt[256];
} sys;

struct app *app_cur(void) { return current->user == TU_APP ? current->arg : 0; }
struct app *app_pending(void) { return pending; }

void app_each(void (*fn)(struct app *a, void *arg), void *arg)
{
    u32 f = irq_save();
    struct app *a;
    for (a = apps; a; a = a->next)
        if (a->ctx && !a->kill)
            fn(a, arg);
    irq_restore(f);
}

/* ---- an app's own threads (supervisor.md 12.7)
 *
 * Threads the app made (API 2.0's THREAD) are kernel threads in its context, as its first is: app_cur() is the
 * app for each. Kernel work for an app's thread is never preempted (a trap's path runs with interrupts off), so
 * its threads are in the kernel one at a time unless one waits. Two waits need a lock an app: a DOS or BIOS call
 * (the one slot the VM thread serves: dos_lock), and a GLOS call that waits midway (app_api_lock). What the DPMI
 * host keeps one of a context (the locked stack, its handlers' entries) is the first thread's, or the VM
 * thread's while it makes a call for the app: the first thread is given no interrupt and no exception while
 * another's call is under way, and another's call waits while a handler of the first's runs.
 *
 * The end: `kill` is set whatever ends the app, every wait of its threads ends on it, and each thread but the
 * first leaves at its next return to its code (app_return). The context is freed only when they have: by the
 * first thread (app_stop_threads), or by the VM thread, in a call it made for one of them (DOS ended the program:
 * app_ctx_ending), with every other thread gone and the first parked. */

int app_first(void) { return current->user == TU_APP && ((struct app *)current->arg)->thread == current; }

struct app_thr *app_thr_cur(struct app *a)
{
    u32 i;
    if (current == a->thread)
        return 0;
    for (i = 0; i < APP_THREADS; i++)
        if (a->thr[i].live && a->thr[i].t == current)
            return &a->thr[i];
    return 0;
}

u32 app_thr_number(struct app *a)
{
    struct app_thr *r = app_thr_cur(a);
    return r ? (u32)(r - a->thr) + 1 : 0;
}

u32 app_thread_number(void)
{
    struct app *a = app_cur();
    return a ? app_thr_number(a) : 0;
}

static void wake_all(struct app *a)
{
    thread_wake(&a->wq);
    thread_wake(&a->tq);
    thread_wake(&pauseq);
}

/* The running thread, one the app made, ends (interrupts off from here). */
void app_thread_exit(struct app *a, u32 code)
{
    struct app_thr *r;
    cli();
    r = app_thr_cur(a);
    if (!r)
        panic("app-thread-exit", NULL);
    r->code = code;
    r->ticks = current->ticks;
    r->live = 0;
    r->t = 0;
    if (!r->handle)
        r->used = 0;                            /* (its handle was closed while it ran) */
    if (a->dos_owner == current)
        a->dos_owner = 0;
    if (a->api_owner == current)
        a->api_owner = 0;
    if (a->v2)
        api2_thread_gone(a, (u32)(r - a->thr) + 1);
    fpu_drop(current);
    current->ctx = 0;
    current->user = TU_NONE;
    current->name = "app-thread-gone";          /* (its own name is the app's memory) */
    dpmi_ctx_load(0);
    a->nthr--;
    wake_all(a);                                /* (whoever joins it; the app's end, waiting for it) */
    thread_exit();
}

static void thr_main(void *arg)
{
    struct app *a = arg;
    struct app_thr *r = app_thr_cur(a);
    cli();
    current->esp0 = current->stack_top - 16;
    cpu_set_esp0(current->esp0);
    dpmi_return(&r->start);                     /* (its wait for a session; the app's end, if that came first) */
    frame_start(&r->start, current->stack_top);
}

int app_thread_start(struct app *a, struct app_thr *r, const struct trapframe *from, u32 cs, u32 data, u32 entry,
                     u32 arg, u32 stack, int bulk)
{
    u32 w[2] = { 0, arg }, n = (u32)(r - a->thr) + 1, ss = data ? data : from->ss;
    struct thread *t;
    if (a->kill || !a->ctx)
        return -3;
    if (stack < 8 || user_wr((u16)ss, stack - 8, w, 8) != 0)   /* (no return address, and its argument) */
        return -2;
    ksnprintf(r->name, sizeof r->name, "app%u.%u", a->id, n);
    if (!(t = thread_new(r->name, bulk ? PRIO_BULK : PRIO_NORMAL, thr_main, a, TU_APP)))
        return -1;
    r->start = *from;
    r->start.eax = r->start.ebx = r->start.ecx = r->start.edx = 0;
    r->start.esi = r->start.edi = r->start.ebp = 0;
    r->start.cs = cs;
    if (data)
        r->start.ds = r->start.es = r->start.ss = data;
    r->start.eip = entry;
    r->start.esp = stack - 8;
    r->start.eflags &= ~(FL_CF | 0x400u);       /* (the direction flag clear, as C has it) */
    r->code = 0;
    r->ticks = 0;
    r->fpu_err = 0;
    r->bulk = bulk != 0;
    r->t = t;
    t->vif = 1;
    t->ctx = a->ctx;
    fpu_fork(t);
    r->live = 1;
    a->nthr++;
    thread_go(t);
    return 0;
}

/* The context's one stack for handlers is another thread's now (a callback of a DOS call the VM thread makes for
   another of the app's threads is on it): the first thread stays out of handlers until it is free. */
static int hs_other(const struct app *a)
{
    return a->ctx && a->ctx->npe && a->ctx->hs_owner && a->ctx->hs_owner != current;
}

static int irq_due(const struct app *a);

/* A thread's wait for another's doing (api2thr.c): on the app's queue, which every change wakes. */
int app_thread_wait(struct app *a, u32 until)
{
    if (a->kill)
        return 2;
    if (a->machine && current == a->thread)
        ndm_serve_in_wait(a->machine);          /* (N6g.6b: its other threads' DOS calls, while it waits) */
    if (current == a->thread && (a->machine ? irq_due(a)     /* (N6g.6b: its machine's interrupts) */
                                 : current->vif && vpic_pending(&a->pic) && !hs_other(a)))
        return 3;
    if (until && (s32)(until - timer_ticks()) <= 0)
        return 1;
    if (a->machine && current == a->thread && current->vif) {  /* (N6g.6b) at most to its machine's timer's next
                                                   period: its interrupts on time (its BIOS's tick, DJGPP's uclock
                                                   in its other threads), as app_sleep's */
        u32 slice = timer_ticks() + ndm_wait_slice(a->machine);
        if (!until || (s32)(slice - until) < 0) {
            thread_wait(waitq_named(&a->wq, "app"), slice);
            return 0;
        }
    }
    thread_wait(waitq_named(&a->wq, "app"), until);
    return 0;
}

void app_thread_news(struct app *a) { thread_wake(&a->wq); }

/* The app's GLOS calls one at a time (api2.c), but for those that wait. */
int app_api_lock(struct app *a)
{
    while (a->api_owner && !a->kill)
        thread_block(waitq_named(&a->tq, "app"));
    if (a->api_owner)
        return -1;
    a->api_owner = current;
    return 0;
}

void app_api_unlock(struct app *a)
{
    if (a->api_owner == current) {
        a->api_owner = 0;
        if (a->tq.head)
            thread_wake(&a->tq);
    }
}

/* The app's DOS and BIOS calls one at a time: the VM thread serves one call an app. (Until 2026-11-26 not while
   a handler of the first thread's ran either, and the first thread's handlers not during another thread's call,
   for the context's one stack for handlers: now that stack alone is kept one thread's at a time, by its entries,
   deliver.c's hs_turn, so a call's callback waits for a handler and not the other way round.) A handler of the
   first thread's that waits here for another thread's call says so: that call's callbacks don't wait for it
   (hs_owner_dos_wait), which would wait for ever. -1: the app is ending. */
static int dos_lock(struct app *a)
{
    int first = current == a->thread, mark = first && a->ctx && a->ctx->npe && a->ctx->hs_owner == current;
    if (mark && a->dos_owner)
        a->ctx->hs_owner_dos_wait = 1;
    while (!a->kill && a->dos_owner)
        thread_wait(waitq_named(&a->tq, "app"), timer_ticks() + 2);
    if (mark && a->ctx)
        a->ctx->hs_owner_dos_wait = 0;
    if (a->dos_owner || !a->ctx || (a->kill && !first))
        return -1;
    a->dos_owner = current;
    return 0;
}

static void dos_unlock(struct app *a)
{
    a->dos_owner = 0;
    thread_wake(&a->tq);
    if (vpic_pending(&a->pic))
        thread_wake(&a->wq);                    /* (the first thread's interrupts waited for the call) */
}


/* An exception in an app's code, with a handler of the app's to go to (deliver.c): 1 to give it. In a thread the
   app made it is the app's end (a crash report: no return). In the first, not while another thread's DOS call
   is under way; 0 if the app is ending. */
int app_exception(struct trapframe *tf)
{
    struct app *a = app_cur();
    if (current != a->thread) {
        crash_report(tf, "thread-exception");
        return 0;
    }
    while (!a->kill && hs_other(a))
        thread_wait(waitq_named(&a->tq, "app"), timer_ticks() + 2);
    return !a->kill;
}

/* The first thread, before its context goes (its exit, its kill, a crash): every other thread leaves. One in a
   DOS call that doesn't come back (a key waited for) has it ended as a kill ends it, after two seconds. If DOS
   ended the program in that call, the VM thread freed the context (app_ctx_ending): the thread ends here. */
static void app_thread_end(struct app *a) __attribute__((noreturn));
void app_stop_threads(struct app *a)
{
    u32 f, t0 = timer_ticks();
    if (!a->nthr && !a->dead)
        return;                                 /* (it made none, or they have all ended) */
    f = irq_save();
    a->kill = 1;
    a->parked = 1;
    wake_all(a);
    while (a->nthr) {
        if (a->adopted && !a->dead && !vm.kill_req && timer_ticks() - t0 > 2 * 1024u) {
            vm.kill_req = 1;
            vm.kill_reason = "app-end";
            vm.kill_since = timer_ticks();
            vm_kick();
        }
        thread_wait(waitq_named(&a->tq, "app"), timer_ticks() + 32);
    }
    irq_restore(f);
    if (a->dead)
        app_thread_end(a);
}

/* The first thread, where the VM thread is about to free the context under another thread's call. */
static void app_park(struct app *a) __attribute__((noreturn));
static void app_park(struct app *a)
{
    cli();
    a->parked = 1;
    current->ctx = 0;
    dpmi_ctx_load(0);
    thread_wake(&a->tq);
    while (!a->dead || a->nthr)
        thread_block(waitq_named(&a->tq, "app"));
    app_thread_end(a);
}

/* An app's context is about to be freed (host.c). By the VM thread, in the call it is making for one of the
   app's threads: every other thread of the app's must be out of it first. */
void app_ctx_ending(struct app *a)
{
    if (a->machine) {                           /* (N6g.6b) a machine's app: its client's end is the app's, on its
                                                   machine's thread (host.c's end_level): its other threads out of
                                                   the context first (they faulted in its freed LDT), then the rest */
        if (current == a->thread) {
            u32 fl = irq_save();
            sti();
            app_machine_gone(a);
            cli();                              /* (irq_restore only turns them on: the trap path had them off, and
                                                   its exit switched threads with them on, the next thread's
                                                   thread_block panicked) */
            irq_restore(fl);
        }
        return;
    }
    if (current != vm.thread)
        return;                                 /* (its first thread's own end: app_stop_threads saw to it) */
    for (;;) {
        u32 n = a->nthr;
        int first_calls = !a->dos_owner || a->dos_owner == a->thread;
        if (!first_calls)
            n--;                                /* (the thread whose call this is waits for it) */
        if (!n && (first_calls || a->parked))
            break;
        a->kill = 1;
        a->parking = 1;
        wake_all(a);
        thread_wait(waitq_named(&a->tq, "app"), timer_ticks() + 32);
    }
}

static void wr16(u32 lin, u32 v)
{
    vm_wr8(lin, (u8)v);
    vm_wr8(lin + 1, (u8)(v >> 8));
}

static void wr32(u32 lin, u32 v)
{
    wr16(lin, v);
    wr16(lin + 2, v >> 16);
}

static int mine(const struct app *a, u32 v) { return (a->ivt_mine[v >> 3] >> (v & 7)) & 1; }

static u32 ivt_in[256];                 /* the vectors as adopt() gave them to the call in hand */

/* Two tables of 256 vectors the same: compared a dword at a time (the library's memcmp goes by bytes: a
   thousand turns of its loop after every call of every app). */
static int ivt_same(const void *a, const void *b)
{
    u32 n = 256;
    int same;
    __asm__ volatile("repe cmpsl; sete %b0" : "=a"(same), "+S"(a), "+D"(b), "+c"(n) : : "cc", "memory");
    return same & 1;
}

/* ---- DOS's current drive and directory (the VM thread, as the system) */

static int dos21(struct rmregs *r)
{
    r->ss = vm.loader_cs;
    r->sp = (u16)vm.bi->kill_sp;
    r->flags = 2;
    return rm_call(0, r, RM_INT, 0x21, 0, 0);
}

/* (The stub's EXEC path is free between the stub's jobs: 80 bytes.) */
static u32 scratch(void) { return ((u32)vm.loader_cs << 4) + __builtin_offsetof(struct stub_data, path); }

static void cwd_read(struct cwd *c)
{
    struct rmregs r;
    u32 buf = scratch(), i;
    memset(&r, 0, sizeof r);
    r.eax = 0x1900;
    dos21(&r);
    c->drive = (u8)r.eax;
    memset(&r, 0, sizeof r);
    r.eax = 0x4700;
    r.ds = vm.loader_cs;
    r.esi = __builtin_offsetof(struct stub_data, path);
    vm_wr8(buf, 0);
    dos21(&r);
    for (i = 0; i < sizeof c->dir - 1 && vm_rd8(buf + i); i++)
        c->dir[i] = (char)vm_rd8(buf + i);
    c->dir[i] = 0;
    c->known = 1;
}

static void cwd_want(const struct cwd *w)
{
    struct rmregs r;
    u32 buf = scratch(), i;
    if (!dos_has.known)
        cwd_read(&dos_has);
    if (dos_has.drive == w->drive && !strcmp(dos_has.dir, w->dir))
        return;
    if (dos_has.drive != w->drive) {
        memset(&r, 0, sizeof r);
        r.eax = 0x0E00;
        r.edx = w->drive;
        dos21(&r);
    }
    vm_wr8(buf, '\\');
    for (i = 0; w->dir[i]; i++)
        vm_wr8(buf + 1 + i, (u8)w->dir[i]);
    vm_wr8(buf + 1 + i, 0);
    memset(&r, 0, sizeof r);
    r.eax = 0x3B00;
    r.ds = vm.loader_cs;
    r.edx = __builtin_offsetof(struct stub_data, path);
    if (dos21(&r) != 0 || (r.flags & FL_CF))
        kprintf("GLOS-APP warn=directory-gone drive=%c dir=\\%s\n", 'A' + w->drive, w->dir);
    dos_has = *w;
}

/* ---- becoming an app (the VM thread, in the program's trap) */

static void app_main(void *arg);

/* Is the program one of GLOS's own: its file in GLOS's folder (where GLOS.CFG is)? Its path is after
   its environment's strings (dl_*: the system VM's, or on a machine's thread its machine's, N6g.6b). Such
   programs may be the shell and act on other apps' windows (SHELL, WIN). */
static int own_program(const struct dpmi_ctx *c, char *folder, u32 room)
{
    const char *cfg = vm.bi->cfg_path;
    u32 a, end, i, n = 0, k = 0;
    folder[0] = 0;
    for (i = 0; cfg[i]; i++)
        if (cfg[i] == '\\')
            n = i + 1;                          /* the folder's length, with its last backslash */
    if (!c->env_seg)
        return 0;
    a = c->env_seg * 16u;
    end = a + 0x8000;
    while (a + 1 < end && (dl_rd8(a) || dl_rd8(a + 1)))
        a++;
    if (a + 1 >= end || dl_rd16(a + 2) == 0)
        return 0;
    a += 4;
    for (i = 0; dl_rd8(a + i); i++)             /* its folder, without the last backslash (the Start menu's entry) */
        if (dl_rd8(a + i) == '\\' || dl_rd8(a + i) == '/')
            k = i;
    for (i = 0; i < k && i < room - 1; i++)
        folder[i] = (char)dl_rd8(a + i);
    folder[i] = 0;
    if (!n)
        return 0;
    for (i = 0; i < n; i++)
        if (((u8)dl_rd8(a + i) & ~0x20) != (cfg[i] & ~0x20) && (u8)dl_rd8(a + i) != (u8)cfg[i])
            return 0;
    for (; dl_rd8(a + i); i++)                  /* (in the folder itself, not one below it) */
        if (dl_rd8(a + i) == '\\' || dl_rd8(a + i) == '/')
            return 0;
    return 1;
}

int app_own(const struct app *a) { return a->own; }

int app_init(struct trapframe *tf, int asked, u32 *id)
{
    struct dpmi_ctx *c = dctx;
    struct app *a;
    u16 psp = vm_current_psp();
    u32 i;
    (void)tf;
    if (app_cur() || c->app)
        return GLOS_WHY_ALREADY;
    if (c->nlv != 1 || c->npe || c->lstack_use || rm_nesting())
        return GLOS_WHY_NESTED;                /* a child program's, or from a handler or a callback */
    if (!c->bits32)
        return GLOS_WHY_16BIT;
    if (session_exclusive() || vm.direct)
        return GLOS_WHY_EXCLUSIVE;             /* glos run --exclusive or --direct, a direct-mode profile */
    if (!vm.sda || !vm.bi->detached_off || !session_active() || psp != c->psp
        || vm_rd16(psp * 16u + 0x16) != vm.loader_psp)
        return GLOS_WHY_PARENT;                /* GLOS itself didn't start it (a program's child, a batch file's) */
    if (napps >= MAX_APPS || !(a = kmalloc(sizeof *a)))
        return GLOS_WHY_MEMORY;
    memset(a, 0, sizeof *a);
    if (asked && api2_app_new(a) != 0) {        /* (its handles and events first: a thread can't be taken back) */
        kfree(a);
        return GLOS_WHY_MEMORY;
    }
    a->id = next_id++;
    ksnprintf(a->tname, sizeof a->tname, "app%u", a->id);
    if (!(a->thread = thread_new(a->tname, PRIO_NORMAL, app_main, a, TU_APP))) {
        if (a->v2)
            api2_app_gone(a);
        kfree(a);
        return GLOS_WHY_MEMORY;
    }
    a->ctx = c;
    a->psp = psp;
    a->own = (u8)own_program(c, a->folder, sizeof a->folder);
    for (i = 0; i < sizeof a->prog - 1 && session_prog()[i]; i++)
        a->prog[i] = session_prog()[i];
    pending = a;
    *id = a->id;
    return 0;
}

void app_detach(struct trapframe *tf)
{
    struct app *a = pending;
    struct dpmi_ctx *c = a->ctx;
    const u32 *sivt = session_ivt();
    u32 v, nvec = 0;

    pending = 0;
    c->app = a;
    a->start = *tf;
    a->thread->vif = current->vif;
    a->thread->ctx = c;
    fpu_fork(a->thread);
    current->ctx = 0;                           /* the VM thread has no client any more */
    dpmi_ctx_load(0);
    a->dta = vm_rd32(vm.sda + 0x0C);
    for (v = 0; v < 256; v++) {                 /* its vectors out of the table: as its session found it */
        u32 cur = vm_rd32(v * 4);
        if (cur != sivt[v] && (cur >> 16) != vm.loader_cs) {   /* (one into the stub is GLOS's own, never a
                                                   program's: a console job's INT 10h hook, armed after its session
                                                   noted the vectors, taken for TERM's own on bench A, 2026-12-14,
                                                   came back at its first call with the hook gone: v86.c's loop) */
            a->ivt[v] = cur;
            a->ivt_mine[v >> 3] |= (u8)(1u << (v & 7));
            wr32(v * 4, sivt[v]);
            nvec++;
        }
    }
    wr16(vm.sda + 0x10, vm.loader_psp);         /* DOS's current program: the stub again */
    wr32(vm.sda + 0x0C, (u32)vm.loader_psp << 16 | 0x80);
    cwd_read(&dos_has);                         /* where it is, it stays; so does the system VM */
    sys_cwd = a->cwd = dos_has;
    a->job = agent_vm_job();
    a->t0 = timer_ticks();
    appdev_init(a);
    a->next = apps;
    apps = a;
    napps++;
    dpmi_to_v86(tf, vm.loader_cs, vm.bi->detached_off, vm.loader_cs, vm.bi->kill_sp, vm.loader_cs, vm.loader_cs);
    current->vif = 0;
    kprintf("GLOS-APP start id=%u prog=%s psp=%04x thread=%s vectors=%u\n", a->id, a->prog, a->psp, a->tname, nvec);
    gdbp_became_app(a->thread, a, agent_job_seq(a->job));       /* (its debugger's stops are this thread's now) */
    thread_go(a->thread);
}

/* The app's thread: its frame to the top of the stack, where a trap from
   its code would have left it, and out through the trap's way back. */
static void app_main(void *arg)
{
    struct app *a = arg;
    cli();
    current->esp0 = current->stack_top - 16;    /* a ring-3 frame's (arch/cpu.c trap_dispatch) */
    cpu_set_esp0(current->esp0);
    dpmi_return(&a->start);                     /* (its wait for the session it began in to end) */
    frame_start(&a->start, current->stack_top);
}

/* (N6g.6b) A native machine's client made an app on the machine's own thread (app.h) */
int app_init_machine(void *machine, const char *prog, u32 *id)
{
    struct dpmi_ctx *c = dctx;
    struct app *a;
    u32 i, f;
    if (!c || c->app || ndm_app(machine))
        return GLOS_WHY_ALREADY;
    if (c->nlv != 1 || c->npe || c->lstack_use || rm_nesting())
        return GLOS_WHY_NESTED;
    if (!c->bits32)
        return GLOS_WHY_16BIT;
    if (napps >= MAX_APPS || !(a = kmalloc(sizeof *a)))
        return GLOS_WHY_MEMORY;
    memset(a, 0, sizeof *a);
    if (api2_app_new(a) != 0) {
        kfree(a);
        return GLOS_WHY_MEMORY;
    }
    a->id = next_id++;
    ksnprintf(a->tname, sizeof a->tname, "app%u", a->id);
    a->thread = current;                        /* (its machine's: TU_NDOS still, its ports and DOS the machine's) */
    a->ctx = c;
    a->psp = c->psp;
    a->machine = machine;
    if (ndm_on_dos_drives(machine))             /* (its path in its machine's memory: GLOS's own, and its folder
                                                   for the Start menu, as a system VM app's; only on the system VM's
                                                   drives: on the native volume's (glos ndos run N:\...) its C: is
                                                   not the one GLOS's folder is on, GLOS's review) */
        a->own = (u8)own_program(c, a->folder, sizeof a->folder);
    for (i = 0; prog && i < sizeof a->prog - 1 && prog[i]; i++)
        a->prog[i] = prog[i];
    f = irq_save();
    a->next = apps;
    apps = a;
    napps++;
    irq_restore(f);
    c->app = a;
    ndm_app_set(machine, a);
    *id = a->id;
    kprintf("GLOS-APP start id=%u prog=%s machine=%u\n", a->id, a->prog, ndm_id(machine));
    return 0;
}

int app_machine_client(const struct app *a) { return a->ctx && dctx == a->ctx; }

/* (N6g.6b) A wait of a machine's app's first thread that may be made again (RECEIVE, RECVFROM, ACCEPT, DEBUG's
   READ): cut short when its machine's interrupt is due (the call then answers "again after its handler"), and slept
   at most to its timer's next period meanwhile. Not for the system VM's apps: their waits are as they were. */
int app_wait_cut(struct app *a)
{
    if (!a->machine || current != a->thread || !irq_due(a))
        return 0;
    a->m_cut++;
    return 1;
}

u32 app_wait_cap(struct app *a, u32 until)
{
    u32 slice;
    if (!a->machine || current != a->thread || !current->vif)
        return until;
    slice = timer_ticks() + ndm_wait_slice(a->machine);
    return !until || (s32)(slice - until) < 0 ? slice : until;
}
int app_in_machine(const struct app *a) { return a && a->machine != 0; }

void app_machine_gone(struct app *a)
{
    struct app **pp;
    u32 f = irq_save();
    a->kill = 1;                                /* (N6g.6b) its other threads first: each leaves at its next return
                                                   (app_return); a call one of them posted, not served, fails */
    while (a->nthr || a->call != AC_NONE) {
        if (a->call != AC_NONE) {
            a->result = -1;
            a->call = AC_NONE;
        }
        wake_all(a);
        thread_wake(&a->wq);
        if (a->nthr)
            thread_wait(waitq_named(&a->tq, "app"), timer_ticks() + 32);
    }
    for (pp = &apps; *pp && *pp != a; pp = &(*pp)->next) ;
    if (*pp) {
        *pp = a->next;
        napps--;
    }
    irq_restore(f);
    kprintf("GLOS-APP end id=%u prog=%s machine=%u sleeps=%u cut=%u\n", a->id, a->prog, ndm_id(a->machine),
            a->m_sleeps, a->m_cut);
    present_app_gone(a);
    desk_app_gone(a);
    gpu_app_gone(a);
    mixer_app_gone(a);
    midi_app_gone(a);
    agent_app_gone(a);
    watch_app_gone(a);
    sock_app_gone(a);
    desk_shell(a, 0);
    if (a->v2)
        api2_app_gone(a);
    if (a->ctx && a->ctx->app == a)
        a->ctx->app = 0;
    ndm_app_set(a->machine, 0);
    kfree(a);
    f = irq_save();                             /* (glos exit / restart may be waiting for the last app to go:
                                                   v86.c's app_count() wait, as app_thread_end's; a wake wants
                                                   interrupts off, and ndm's end() has them on) */
    vm_kick();
    irq_restore(f);
}

/* ---- on the app's thread */

static void app_thread_end(struct app *a)
{
    struct app **pp;
    for (pp = &apps; *pp && *pp != a; pp = &(*pp)->next) ;
    if (*pp)
        *pp = a->next;
    napps--;
    fpu_drop(current);
    present_app_gone(a);                        /* (a present it had open: closed, the engine settled, 2.28) */
    desk_app_gone(a);                           /* (its windows; none may point at it after this) */
    gpu_app_gone(a);                            /* (the engine, if it had it; its blocks of VRAM) */
    mixer_app_gone(a);                          /* (its streams) */
    midi_app_gone(a);                           /* (its MIDI ports) */
    agent_app_gone(a);                          /* (its jobs, M9: those in its console with it) */
    watch_app_gone(a);
    sock_app_gone(a);                           /* (its connections: what they had to send still goes) */
    desk_shell(a, 0);
    if (a->v2)
        api2_app_gone(a);                       /* (its handles and events, API 2.0) */
    current->user = TU_NONE;
    current->name = "app-gone";
    kfree(a);
    vm_kick();                                  /* (the stub may be waiting for the last app to go) */
    thread_exit();
}

/* The call waits for the VM thread, and the thread for the call. */
static int app_wait(struct app *a, int what)
{
    a->call = (u8)what;
    a->qnext = 0;
    if (callq_tail)
        callq_tail->qnext = a;
    else
        callq = a;
    callq_tail = a;
    vm_kick();
    while (a->call)
        thread_block(waitq_named(&a->wq, "app"));
    if (a->dead) {                              /* DOS ended the program in the call: the context is gone */
        if (current != a->thread)
            app_thread_exit(a, 0xFF);           /* (the first thread, parked, ends the app) */
        while (a->nthr)
            thread_block(waitq_named(&a->tq, "app"));
        app_thread_end(a);
    }
    return a->result;
}

/* (N6g.6b) A call of another thread of a machine's app: to the machine's own thread, which runs its V86 code and
   serves it on its way back to the app's code, or in its DOS's console wait (app_machine_turn); its end fails it.
   Until then the call's registers are on this thread's stack: it waits for AC_NONE, never less. */
static int app_wait_machine(struct app *a, int what)
{
    u32 f = irq_save();
    a->result = -1;
    a->call = (u8)what;
    ndm_post_wake(a->machine);
    thread_wake(&a->wq);                        /* (its first thread in a GLOS wait: that wait ends for it) */
    while (a->call != AC_NONE)
        thread_block(waitq_named(&a->wq, "app"));
    irq_restore(f);
    return a->result;
}

/* (N6g.6b) On a machine's thread: its app's other thread's posted call, if one is there and this is a place for it.
   in_dos: from its DOS's console wait (NDOS's call open: DOS's INT 28h rule, a file's call, above 0Ch, or a batch);
   else on a return to the app's own protected-mode code (its context, no nested client or handler, no real-mode
   call open; the caller has seen its DOS's depth 0). Either way the program DOS has as running is the app (not a
   child it started: that one's calls are its own). */
/* (N6g.6b) In its DOS's console wait: a file's call (above 0Ch, DOS's INT 28h rule), never a program's start or end
   (00h is below; 31h, 4Bh, 4Ch): run inside the console's open call they would start or end the program nested in
   it, its DOS's depth left at 1 if the machine went on (GLOS's review). */
static int dos_ok_in_console(const struct rmregs *r)
{
    u32 ah = (r->eax >> 8) & 0xFF;
    return ah > 0x0C && ah != 0x31 && ah != 0x4B && ah != 0x4C;
}

void app_machine_turn(struct app *a, int in_dos, unsigned cur_psp)
{
    u32 f;
    if (!a || a->call == AC_NONE)
        return;
    if (cur_psp != a->psp || !a->ctx || dctx != a->ctx
        || (in_dos == 1 ? a->call == AC_RM && !(a->c.vec == 0x21 && a->c.kind != RM_FAR && dos_ok_in_console(a->c.r))
            : in_dos == 2 ? a->ctx->nlv != 1      /* (2: in a GLOS wait of its first thread: in the kernel, in its own
                                                   call, a handler's or not; its DOS's depth 0, the caller's look) */
            : a->ctx->nlv != 1 || a->ctx->npe || rm_nesting()))
        return;
    a->ncalls++;
    f = irq_save();                             /* (the caller's interrupt flag, kept: from the trap path's return
                                                   they are off, and the call's own DOS turns them on, sti in ndm's
                                                   dos(); left on, the trap's exit switched threads with them on,
                                                   and the next thread ran so: the VM thread's thread_block panic) */
    if (a->call == AC_RM)
        a->result = rm_call(a->c.from, a->c.r, a->c.kind, a->c.vec, a->c.words, a->c.nwords);
    else {
        a->c.batch(a, a->c.batch_arg);
        a->result = 0;
    }
    cli();
    a->call = AC_NONE;
    thread_wake(&a->wq);
    irq_restore(f);
}

static int rm_call_app(struct app *a, struct trapframe *from, struct rmregs *r, int kind, u8 vec, const u16 *words,
                       u32 nwords);

int app_rm_call(struct trapframe *from, struct rmregs *r, int kind, u8 vec, const u16 *words, u32 nwords)
{
    struct app *a = app_cur();
    int res;
    if (!a)
        return -1;                              /* (a kernel thread: only the VM's and apps' make them) */
    if (current != a->thread)                   /* (the engine is the first thread's alone) */
        return rm_call_app(a, from, r, kind, vec, words, nwords);
    gpu_safe_begin(a);                          /* (a DOS or BIOS call: its turn with the engine may end) */
    res = rm_call_app(a, from, r, kind, vec, words, nwords);
    gpu_safe_end(a);
    return res;
}

static int rm_call_app(struct app *a, struct trapframe *from, struct rmregs *r, int kind, u8 vec, const u16 *words,
                       u32 nwords)
{
    if (vec == 0x15 && kind != RM_FAR && ((r->eax >> 8) & 0xFF) == 0x86) {
        /* The BIOS's wait (DJGPP's delay()): a sleep on its own thread, not the system VM held for as long. An
           interrupt of its own ends it early: the handler runs, and the INT is made again for what is left. */
        u32 us = (r->ecx & 0xFFFF) << 16 | (r->edx & 0xFFFF), left;
        left = app_sleep(a, us / 977 + 1);
        if (left && from && (from->cs & 0xFFFF) != SEL_TRAMP) {
            us = left * 977;
            r->ecx = (r->ecx & ~0xFFFFu) | us >> 16;
            r->edx = (r->edx & ~0xFFFFu) | (us & 0xFFFF);
            from->eip -= 2;                     /* (INT 31h or INT 15h: two bytes either way) */
        }
        r->flags &= (u16)~FL_CF;
        return 0;
    }
    if (a->gui && !a->machine && vec == 0x16 && kind != RM_FAR && appdev_int16(a, from, r))
        return 0;                               /* an app with a window: its own keyboard (dev.c; a machine's app's
                                                   are its machine's, N6g.6b) */
    if (a->gui && !a->machine && vec == 0x33 && kind != RM_FAR && appdev_int33(a, r))
        return 0;                               /* ... and its own mouse */
    if (vec == 0x21 && kind != RM_FAR && ((r->eax >> 8) & 0xFF) == 0x4D && a->child_have) {
        a->child_have = 0;                      /* how its child ended: asked of DOS when the child did */
        r->eax = (r->eax & ~0xFFFFu) | a->child;
        r->flags &= (u16)~FL_CF;
        return 0;
    }
    if (dos_lock(a) != 0)
        return -1;
    a->c.from = from;
    a->c.r = r;
    a->c.kind = kind;
    a->c.vec = vec;
    a->c.words = words;
    a->c.nwords = nwords;
    {
        int res = a->machine ? app_wait_machine(a, AC_RM) : app_wait(a, AC_RM);
        dos_unlock(a);
        return res;
    }
}

int app_batch(struct app *a, void (*fn)(struct app *a, void *arg), void *arg, int bios)
{
    int first = current == a->thread;
    if (a->machine) {                           /* (N6g.6b) a machine's app: its machine's DOS, on its own thread
                                                   (app_batch_int); BIOS batches (FS's sectors, format) are the
                                                   system VM's. No engine to hand back, one thread, no lock */
        if (bios || a->kill)
            return -1;
        if (first) {
            fn(a, arg);
            return 0;
        }
        if (dos_lock(a) != 0)                   /* (another thread's: to its machine's thread, as its DOS calls) */
            return -1;
        a->c.batch = fn;
        a->c.batch_arg = arg;
        a->c.bios = 0;
        {
            int res = app_wait_machine(a, AC_BATCH);
            dos_unlock(a);
            return res < 0 ? -1 : 0;
        }
    }
    if (first)
        gpu_safe_begin(a);                      /* (as a DOS call: its turn with the engine may end) */
    if (dos_lock(a) != 0) {
        if (first)
            gpu_safe_end(a);
        return -1;
    }
    a->c.batch = fn;
    a->c.batch_arg = arg;
    a->c.bios = bios != 0;
    app_wait(a, AC_BATCH);
    dos_unlock(a);
    if (first)
        gpu_safe_end(a);
    return 0;
}

void app_end(struct app *a, u32 code)
{
    present_app_gone(a);                        /* (2.28: a present it had open, before its engine goes) */
    gpu_app_unlock(a);                          /* (its turn with the engine ends with it: nobody waits for an end) */
    a->dos_owner = current;
    a->ctx = 0;
    a->code = code;
    app_wait(a, AC_END);
    panic("app-end", NULL);
}

/* Apps wait: a session has the machine (session.c), or an app's own child
   program does. */
static int paused(void) { return exclusive || session_pauses(); }

int apps_paused(void) { return paused(); }

void app_return(struct app *a, struct trapframe *tf)
{
    int first = current == a->thread;
    for (;;) {
        u32 f = irq_save();                     /* (looked at and waited for in one piece: the session's end clears
                                                   it and wakes whoever waits, once) */
        int wait = !a->kill && paused() && !(first && (gpu_app_holds(a) || gpu_app_turn_radeon(a)));
                                                /* (with the engine: on to its next GLOS or DOS call, where its turn
                                                   ends: gpu.c; a Radeon claimant to its next BEGIN or END, W2) */
        if (wait)
            thread_block(&pauseq);              /* a session has the machine */
        irq_restore(f);
        if (!first) {                           /* a thread the app made: it leaves when the app ends */
            struct app_thr *r = app_thr_cur(a);
            if (r->fpu_err && !a->kill) {
                r->fpu_err = 0;
                tf->vec = 16;
                tf->err = 0;
                crash_report(tf, "thread-fpu"); /* (doesn't come back) */
            }
            if (a->kill)
                app_thread_exit(a, 0xFF);
        } else {
            if (a->parking)
                app_park(a);                    /* (doesn't come back) */
            if (a->kill)                        /* (doesn't come back) */
                dpmi_end(tf, a->end_asked ? a->end_code : 0xFF, a->end_asked ? a->end_killed : 1);
        }
        if (!wait)
            break;
    }
    if (!first)
        return;                                 /* (interrupts are the first thread's) */
    if (hs_other(a))                            /* ... and wait while another's callback has the handlers' stack */
        return;
    while (current->vif && vpic_pending(&a->pic)) {     /* its own interrupts: to its handlers */
        int vec = vpic_ack(&a->pic);
        if (vec < 0)
            break;
        if (dpmi_irq(tf, (u8)vec))
            break;                              /* (its virtual IF is off until the handler returns) */
        app_irq_default(a, (u8)vec);            /* nobody's: ended, as the BIOS would */
        if (vec == 0x08 && dpmi_irq(tf, 0x1C))  /* ... and the timer's goes on to INT 1Ch, as the BIOS's does */
            break;
    }
}

/* The app's end asked for by a thread it made (its exit(), its crash: dpmi_end there): the first thread ends the
   app at its next return to its code, and this one is gone. */
void app_end_from_thread(struct app *a, u8 code, int killed)
{
    u32 f = irq_save();
    if (!a->kill) {
        a->end_asked = 1;
        a->end_code = code;
        a->end_killed = killed != 0;
        a->kill = 1;
    }
    if (a->adopted && killed && a->dos_owner != current) {     /* (the first thread's call: cut short, as a kill's) */
        vm.kill_req = 1;
        vm.kill_reason = "thread-crash";
        vm.kill_since = timer_ticks();
        vm_kick();
    }
    wake_all(a);
    if (a->machine)                             /* (N6g.6b) its first thread is its machine's: the machine ends, with
                                                   this code (a crash's 255, as a kill's) */
        ndm_kill_code(ndm_id(a->machine), code);
    irq_restore(f);
    app_thread_exit(a, code);
}

/* An interrupt of its own that could be given to it now. */
static int irq_due(const struct app *a)
{
    if (a->machine)                             /* (N6g.6b) its machine's interrupts: its PIC (ndm.c), not a->pic
                                                   (its other threads' DOS calls are served in its waits: never a
                                                   reason to leave one, which a handler's wait would make for ever) */
        return current == a->thread && current->vif && ndm_irq_pending(a->machine);
    return current == a->thread && current->vif && vpic_pending(&a->pic) && !hs_other(a);
}

/* Sleeps `ticks`, or until something is there for it: an interrupt of its
   own that is due, an event, a key for INT 16h, its kill. The ticks left
   then (0: slept them all). */
u32 app_sleep(struct app *a, u32 ticks)
{
    u32 until = timer_ticks() + ticks, ev = a->wake, key = a->kb_kt;
    s32 left;
    if (!until)
        until = 1;
    if (a->machine && current == a->thread && current->vif) {  /* (N6g.6b) a machine's app: its timer's next period
                                                   at the latest, so its interrupts come on time (the caller's
                                                   "again after its handler", as for an app's own interrupt) */
        u32 slice = timer_ticks() + ndm_wait_slice(a->machine);
        a->m_sleeps++;
        if (irq_due(a))
            a->m_cut++;
        for (;;) {                              /* (its other threads' DOS calls served meanwhile: N6g.6b) */
            u32 to = (s32)(slice - until) < 0 ? slice : until;
            ndm_serve_in_wait(a->machine);
            if ((left = (s32)(to - timer_ticks())) <= 0 || a->kill || irq_due(a) || a->wake != ev || a->kb_kt != key)
                break;
            thread_wait(waitq_named(&a->wq, "app"), to);            /* (a post wakes it; one it can't serve yet doesn't spin it) */
        }
        left = (s32)(until - timer_ticks());
        return left > 0 ? (u32)left : 0;
    }
    while ((left = (s32)(until - timer_ticks())) > 0 && !a->kill && !irq_due(a) && a->wake == ev && a->kb_kt == key)
        thread_wait(waitq_named(&a->wq, "app"), until);
    return left > 0 ? (u32)left : 0;
}

/* ---- events (the desktop gives them, the API takes them) */

void app_event(struct app *a, const struct kevent *e)
{
    u32 f = irq_save();                         /* its keyboard and mouse, as a DOS program reads them (a machine's
                                                   app: its machine's own, N6g.6b) */
    if (e->type == KEV_KEY && !a->machine)
        appdev_key(a, e->key, (int)e->down, e->ch, e->mods);
    else if (e->type == KEV_MOUSE && !a->machine)
        appdev_mouse(a, e->x, e->y, (s32)e->size, (s32)e->time, e->buttons);    /* (the desktop's: dx, dy there) */
    if (!a->v2 && e->type < DESK_EV_STATE) {    /* (a program made an app without asking has no events: its wait */
        a->wake++;                              /* ends, as for a key of the PC's) */
        thread_wake(&a->wq);
    }
    irq_restore(f);
    if (a->v2)
        api2_event_1x(a, e);                    /* the API's event (api2win.c) */
}

/* "Not answering": an app that reads its events (it has taken one) has had some waiting for 5 seconds. One that
   never reads them (it reads the keyboard another way) is never said to be. */
int app_stalled(const struct app *a)
{
    return !a->asking && a->ev_taken && api2_pending(a) && !a->kill && timer_ticks() - a->ev_since > 5 * 1024u;
}

/* The app waits, in a call, for the user's answer in a dialog of GLOS's own (the secrets' password: deskpass.c):
   its events wait with it, and that is not "not answering"; their five seconds begin again when it is back. */
void app_asking(struct app *a, int on)
{
    a->asking = (u8)(on != 0);
    if (!on)
        a->ev_since = timer_ticks();
}
u32 app_event_backlog(const struct app *a) { return api2_backlog(a); }

/* Its HLT: until an interrupt of its own. */
void app_idle(struct app *a)
{
    if (current != a->thread) {                 /* (no interrupt comes to a thread the app made: a tick's rest) */
        thread_sleep_until(timer_ticks() + 1);
        return;
    }
    gpu_safe_begin(a);
    while (!a->kill && !vpic_pending(&a->pic))
        thread_block(waitq_named(&a->wq, "app"));
    gpu_safe_end(a);
}

/* Every kernel tick, and every interrupt of the PC's timer (interrupts
   off): the apps' own timers. Not while a session has the machine: their
   time stands still with them. */
static void timer_note(void);

void app_tick(void)
{
    struct app *a;
    if (!apps || paused())
        return;
    for (a = apps; a; a = a->next)
        if (a->ctx) {
            if (a->kill_how == 1 && timer_ticks() - a->kill_defer >= 1024u) {
                kprintf("GLOS-APP kill id=%u at=forced (no present's end in a second)\n", a->id);
                radeon_gpu_kill_note(a->id, "forced");
                app_kill(a, a->kill_why);       /* (12-24: a deferred kill's limit) */
            }
            if (!a->machine)                    /* (a machine's app's devices are its machine's: N6g.6b) */
                appdev_tick(a);
            if (a->v2)
                api2_tick(a);
        }
    timer_note();
}

/* An app whose timer is the PC's own has an interrupt from it only when the system VM's program has answered
   the PC's last one (v86.c: the line is masked until then). Once, in a gate on devserver (2026-11-15,
   apps-486dx2's alarm), an app had 3 of them in 3 seconds for 55, and nothing in the log said why; 130 runs
   with a probe never saw it again. So the kernel notes it when it happens: the first app with a handler for
   the timer that had fewer than three of its interrupts in half a second, and the VM's state then. A line
   every half second while it lasts: not a warning (a program may mask the timer itself), but what to read when
   a timer test fails. */
static void timer_note(void)
{
    static u32 at, was, id;
    struct app *a = apps;
    u32 now = timer_ticks();
    char state[160];
    if (!a || !a->ctx || !appdev_timer_real(a))
        return;
    if (a->id == id && now - at < 512)
        return;
    if (a->id == id && now - at < 640 && a->nirq[0] - was < 3) {       /* (a sample of the last half second, not
                                                   one left from before a pause) */
        vm_timer_state(state, sizeof state);
        kprintf("GLOS-APP timer-starved id=%u irq0=%u %s\n", a->id, a->nirq[0], state);
    }
    id = a->id, was = a->nirq[0], at = now;
}

void app_irq0(void)
{
    struct app *a;
    appdev_irq0_at(timer_ticks());
    if (!apps || paused())
        return;
    for (a = apps; a; a = a->next)
        if (a->ctx)
            appdev_irq0(a);
}

/* glos run --app: the session's program becomes an app without asking, at a
   return to its protected-mode code (the VM thread). 1: it has, and the
   frame is the stub's now. */
int app_force(struct trapframe *tf)
{
    u32 id;
    int r;
    if (!session_app() || !dctx || dctx->app || dctx->no_app)
        return 0;
    if ((r = app_init(tf, 0, &id)) == GLOS_WHY_NESTED)
        return 0;                               /* not here: at a later return */
    if (r) {
        dctx->no_app = 1;
        kprintf("GLOS-APP refuse psp=%04x why=%u forced=1\n", dctx->psp, (u32)r);
        return 0;
    }
    app_detach(tf);
    return 1;
}

u32 app_ivt_get(u8 n)
{
    const struct app *a = app_cur();
    return a && mine(a, n) ? a->ivt[n] : dl_rd32(n * 4u);     /* (a machine's client's: its machine's, N6d) */
}

void app_ivt_set(u8 n, u32 v)
{
    struct app *a = app_cur();
    if (a) {                                    /* into the table when the VM thread next makes a call for it */
        a->ivt[n] = v;
        a->ivt_mine[n >> 3] |= (u8)(1u << (n & 7));
    } else {
        dl_wr16(n * 4u, v);
        dl_wr16(n * 4u + 2, v >> 16);
    }
}

/* ---- on the VM thread: the calls */

int app_vm_pending(void) { return callq != 0; }

u16 app_vm_psp(void) { return adopted ? adopted->psp : 0; }

/* The app whose call the VM thread is making is being killed there (v86.c: DOS is about to end it as that
   program). Its own real-mode vectors are out of the table from here, the system's in: what the VM still does
   for it takes interrupts (DOS's ending of it does), and a hook of the app's that was the trouble (the BIOS's
   tick taken by a handler that never returns: APPTEST's tickhang) must not be gone into again. unadopt() puts
   the same table back afterwards, as it always has. */
void app_vm_killed(void)
{
    if (adopted)
        memcpy(vm_ptr(0), sys.ivt, sizeof sys.ivt);
}

int app_is_session(const struct app *a) { return a && a->session; }

int app_vm_ending(void) { return adopted && ending; }

void app_vm_base(int *depth, struct trapframe **f)
{
    if (adopted && current == vm.thread) {
        *depth = base;
        *f = rm_nest_frame(base);
    }
}

/* DOS has ended the app's process and gone to its terminate address, in
   the call under way or one nested in it: that call is over. */
void app_vm_ended(struct trapframe *tf)
{
    u32 i;
    (void)tf;
    adopted->dead = 1;
    adopted->ctx = 0;
    adopted->thread->ctx = 0;                   /* (freed: no thread of the app's loads it again) */
    for (i = 0; i < APP_THREADS; i++)
        if (adopted->thr[i].live)
            adopted->thr[i].t->ctx = 0;
    rm_nest_end(base);
}

static void adopt(struct app *a)
{
    u32 lp = (u32)vm.loader_psp << 4, spare = vm.bi->kill_sp - SPARE, v;

    if (!sys_cwd.known) {                       /* (a session may have left another) */
        cwd_read(&dos_has);
        sys_cwd = dos_has;
    }
    if (a->ctx)
        cwd_want(&a->cwd);
    sys.vif = current->vif;
    sys.ctx = current->ctx;
    sys.psp = vm_current_psp();
    sys.dta = vm_rd32(vm.sda + 0x0C);
    sys.ps_stack = vm_rd32(lp + 0x2E);
    memcpy(sys.ivt, vm_ptr(0), sizeof sys.ivt);
    sys.job = agent_vm_as(a->job);
    for (v = 0; v < 256; v += 8)                /* (its own vectors in: few have any, and those a handful) */
        if (a->ivt_mine[v >> 3]) {
            u32 k;
            for (k = v; k < v + 8; k++)
                if (mine(a, k))
                    wr32(k * 4, a->ivt[k]);
        }
    memcpy(ivt_in, vm_ptr(0), sizeof ivt_in);   /* (the table as the call finds it: unadopt's question) */
    wr16(vm.sda + 0x10, a->psp);
    wr32(vm.sda + 0x0C, a->dta);
    memset(vm_ptr(((u32)vm.loader_cs << 4) + spare), 0, 48);
    wr32(lp + 0x2E, (u32)vm.loader_cs << 16 | spare);
    current->vif = a->ctx ? (a->dos_owner ? a->dos_owner : a->thread)->vif : 1;     /* (the calling thread's) */
    current->ctx = a->ctx;
    dpmi_ctx_load(a->ctx);
    base = rm_nesting() + 1;
    adopted = a;
    a->adopted = 1;
}

/* cwd: the call may have changed the drive or the directory. */
static void unadopt(struct app *a, int cwd)
{
    u32 lp = (u32)vm.loader_psp << 4, v;

    adopted = 0;
    a->adopted = 0;
    vm.kill_req = 0;                            /* (a kill asked for during the call was the app's: its flag has it) */
    agent_vm_as(sys.job);
    if (!a->dead) {
        a->dta = vm_rd32(vm.sda + 0x0C);
        (a->dos_owner ? a->dos_owner : a->thread)->vif = current->vif;
        /* The vectors the call changed are the app's own from now. Nearly every call changes none: the table is
           as it was given, and what is the app's own is as it was (asked first: going through all 256 after
           every call of every app was a good part of what an app's DOS call cost a 486). */
        if (!ivt_same(vm_ptr(0), ivt_in))
            for (v = 0; v < 256; v++) {
                u32 cur = vm_rd32(v * 4);
                if (cur != sys.ivt[v]) {
                    a->ivt[v] = cur;
                    a->ivt_mine[v >> 3] |= (u8)(1u << (v & 7));
                } else {
                    a->ivt_mine[v >> 3] &= (u8)~(1u << (v & 7));
                }
            }
    }
    memcpy(vm_ptr(0), sys.ivt, sizeof sys.ivt);
    wr16(vm.sda + 0x10, sys.psp);
    wr32(vm.sda + 0x0C, sys.dta);
    wr32(lp + 0x2E, sys.ps_stack);
    current->ctx = sys.ctx;
    dpmi_ctx_load(sys.ctx);
    current->vif = sys.vif;
    if (cwd && !a->dead) {
        cwd_read(&dos_has);
        a->cwd = dos_has;
    }
}

static void serve(struct app *a)
{
    struct rmregs r;
    int cwd = 0;

    adopt(a);
    if (a->call == AC_RM) {
        if (a->c.vec == 0x21 && a->c.kind != RM_FAR) {
            u32 ah = (a->c.r->eax >> 8) & 0xFF;
            cwd = ah == 0x0E || ah == 0x3B || ah == 0x4B || ah == 0x71;
            exclusive = ah == 0x4B;             /* its child program is a session of its own (PRD Q6) */
        }
        a->ncalls++;
        a->result = rm_call(a->c.from, a->c.r, a->c.kind, a->c.vec, a->c.words, a->c.nwords);
        if (exclusive) {
            exclusive = 0;
            thread_wake(&pauseq);
            if (!a->dead && a->result == 0 && !(a->c.r->flags & FL_CF)) {
                memset(&r, 0, sizeof r);        /* the child's exit code, before anyone else's end changes it */
                r.eax = 0x4D00;
                if (dos21(&r) == 0) {
                    a->child = (u16)r.eax;
                    a->child_have = 1;
                }
            }
        }
    } else if (a->call == AC_BATCH) {           /* many calls in this one turn (app_batch) */
        a->ncalls++;
        a->c.batch(a, a->c.batch_arg);
        a->result = 0;
    } else {                                    /* its end: INT 21h 4Ch as the program; DOS doesn't come back, */
        memset(&r, 0, sizeof r);                /* terminated() ends the call */
        r.eax = 0x4C00 | (a->code & 0xFF);
        ending = 1;
        dos21(&r);
        ending = 0;
        if (!a->dead) {
            kprintf("GLOS-APP error=end-returned id=%u psp=%04x\n", a->id, a->psp);
            a->dead = 1;
        }
    }
    unadopt(a, cwd);
    if (a->dead) {                              /* how DOS says it ended: AH the way, AL the code */
        memset(&r, 0, sizeof r);
        r.eax = 0x4D00;
        a->code = dos21(&r) == 0 ? r.eax & 0xFFFF : 0xFF;
        kprintf("GLOS-APP end id=%u prog=%s code=%u how=%u calls=%u ticks=%u t=%u irq0=%u irq13=%u\n", a->id, a->prog,
                a->code & 0xFF, a->code >> 8, a->ncalls, a->thread->ticks, timer_ticks() - a->t0, a->nirq[0],
                a->nirq[13]);
        if (a->job)
            agent_app_done(a->job, a->code);
        {
            u32 f = irq_save();
            gdbp_app_end(a, a->code & 0xFF);    /* (its debugger, if it has one: API 2.0's DEBUG) */
            irq_restore(f);
        }
    }
    a->call = AC_NONE;
    thread_wake(&a->wq);
    thread_wake(&a->tq);                        /* (its end: its first thread may be waiting there for it) */
}

/* In a batch (the VM thread, the app adopted): one real-mode interrupt, on the stub's spare stack. */
int app_batch_int(u8 vec, struct rmregs *r)
{
    if (current->user == TU_NDOS && dctx && dctx->machine) {    /* (N6g.6b) a machine's app's batch, on its own
                                                   thread: into its machine's V86, on its client's real-mode stack
                                                   (as the host's 0300h for it) */
        r->ss = r->sp = 0;
        r->flags = 2;
        return rm_call(0, r, RM_INT, vec, 0, 0);
    }
    if (!adopted || adopted->dead || current != vm.thread)
        return -1;
    r->ss = vm.loader_cs;
    r->sp = (u16)vm.bi->kill_sp;
    r->flags = 2;
    return rm_call(0, r, RM_INT, vec, 0, 0);
}

/* (W2, 2026-12-19) The app waits for the system VM's thread to make a call of its (in callq: a real-mode call, DOS's):
   frozen inside a GLOS or DPMI call, its engine given all it committed. gpu.c's take for a session (the system VM's
   thread itself waiting for a Radeon claimant's turn, which this app can't end until served). */
int app_vm_waiting(const struct app *a)
{
    u32 f = irq_save();
    const struct app *q;
    for (q = callq; q && q != a; q = q->qnext)
        ;
    irq_restore(f);
    return q != 0;
}

void app_vm_turn(void)
{
    u32 t0 = timer_ticks(), n = 0;
    struct app *a;
    if (current != vm.thread || adopted)
        return;
    while ((a = callq) && n++ < 16 && timer_ticks() - t0 < 8) {        /* (then the system VM's own work has a turn) */
        callq = a->qnext;
        if (!callq)
            callq_tail = 0;
        serve(a);
    }
    if (sys_cwd.known)
        cwd_want(&sys_cwd);                     /* DOS's directory is the system VM's again */
    if (!apps)
        sys_cwd.known = dos_has.known = 0;
}

/* A console job's program waits for a key (M9; v86.c): in DOS's idle call (in_dos: INT 28h, inside a console
   function, 01h-0Ch) the apps' DOS calls above 0Ch are made, and BIOS calls; outside DOS (INT 16h), any call but
   one that runs a program or ends one. Apps whose calls can't be made now wait on, in their order. */
static int idle_safe(const struct app *a, int in_dos)
{
    u32 ah;
    if (a->call == AC_BATCH)                    /* (a batch's DOS calls are all above 0Ch; its BIOS calls wait) */
        return !in_dos || !a->c.bios;
    if (a->call != AC_RM)
        return 0;
    ah = (a->c.r->eax >> 8) & 0xFF;
    if (a->c.vec == 0x21 && a->c.kind != RM_FAR)
        return ah != 0x00 && ah != 0x26 && ah != 0x31 && ah != 0x4B && ah != 0x4C && (!in_dos || ah > 0x0C);
    if (!in_dos)
        return a->c.vec != 0x20 && a->c.vec != 0x27;
    return a->c.kind != RM_FAR && (a->c.vec == 0x10 || a->c.vec == 0x11 || a->c.vec == 0x12 || a->c.vec == 0x15
                                   || a->c.vec == 0x16 || a->c.vec == 0x1A || a->c.vec == 0x33);
}

void app_vm_idle_turn(int in_dos)
{
    u32 t0 = timer_ticks(), n = 0;
    struct app *a, *prev = 0;
    struct cwd here, keep = sys_cwd;
    if (current != vm.thread || adopted || exclusive || !callq)
        return;
    if (in_dos && vm.indos && vm_rd8(vm.indos - 1))    /* (DOS's critical error flag, before InDOS in the SDA) */
        return;
    for (a = callq; a && !idle_safe(a, in_dos); a = a->qnext)
        ;
    if (!a)
        return;
    cwd_read(&here);                            /* the job's drive and directory, as they are now: back after */
    dos_has = sys_cwd = here;
    /* (the first call always: the time is counted from before cwd_read, which alone took the 8 ticks natively on
       bf6, and a turn that served nothing left the call queued with the VM thread asleep, nothing to wake it:
       apidbg's debugger, its files read while its program was stopped, 2026-11-29) */
    for (a = callq; a && n < 16 && (!n || timer_ticks() - t0 < 8);) {
        struct app *next = a->qnext;
        if (!idle_safe(a, in_dos)) {
            prev = a;
            a = next;
            continue;
        }
        if (prev)
            prev->qnext = next;
        else
            callq = next;
        if (callq_tail == a)
            callq_tail = prev;
        serve(a);
        n++;
        a = next;
    }
    cwd_want(&here);                            /* DOS's directory is the console job's again */
    sys_cwd = keep;
}

/* ---- from anywhere */

int app_ending(const void *a)
{
    const struct app *p = a;
    return !p || p->kill || p->dead || !p->ctx;
}

/* (2026-12-24, athlon64's X1650: a windowed GLQuake killed mid-frame left the engine stuck, GA busy with the ring all
   fetched, a draw's vertices half written) A Radeon ring's claimant is killed at its next present's end, where the
   engine is between frames, its fence passed: a second at most (app_tick), then at once as before. */
void app_kill(struct app *a, const char *why)
{
    u32 f = irq_save();
    if (!a->kill && !a->kill_how && gpu_kill_at_end(a)) {
        a->kill_how = 1, a->kill_defer = timer_ticks() | 1, a->kill_why = why;
        kprintf("GLOS-APP kill id=%u reason=%s deferred: at its next present's end, a second at most\n", a->id, why);
        irq_restore(f);
        return;
    }
    if (a->kill_how == 1)
        a->kill_how = 3;                        /* (asked again while deferred, or app_tick's second: at once) */
    if (!a->kill) {
        a->kill = 1;
        kprintf("GLOS-APP kill id=%u reason=%s\n", a->id, why);
    }
    if (a->machine)                             /* (N6g.6b) a machine's app: its machine ends (ndm.c), and its end
                                                   the app's (app_machine_gone); a->kill ends its waits meanwhile */
        ndm_kill(ndm_id(a->machine));
    if (a->adopted) {                           /* in the system VM: the kill there (v86.c), which ends its call */
        vm.kill_req = 1;
        vm.kill_reason = why;
        vm.kill_since = timer_ticks();
        vm_kick();
    }
    thread_wake(&a->wq);
    thread_wake(&pauseq);
    gpu_app_killed(a);                          /* (12-21: one waiting in the GPU lock for its card sees it too) */
    irq_restore(f);
}

u32 app_id(const struct app *a) { return a->id; }

/* (12-24) A deferred kill made now, at the app's present's end (api2win.c) */
void app_kill_at_end(struct app *a)
{
    u32 f = irq_save();
    if (a->kill_how == 1) {
        a->kill_how = 2;
        kprintf("GLOS-APP kill id=%u at=end\n", a->id);
        radeon_gpu_kill_note(a->id, "at-end");
        app_kill(a, a->kill_why);
    }
    irq_restore(f);
}

/* (12-24) How the app of id was killed, for the card's release line: "at-end", "forced" or "" */
const char *app_kill_how(u32 id)
{
    u32 f = irq_save();
    struct app *a = app_by_id(id);
    const char *s = !a ? "" : a->kill_how == 2 ? "at-end" : a->kill_how == 3 ? "forced" : "";
    irq_restore(f);
    return s;
}

int app_alive(u32 id)
{
    u32 f = irq_save();
    int r = app_by_id(id) != 0;
    irq_restore(f);
    return r;
}

u32 app_machine_id(const struct app *a) { return a && a->machine ? ndm_id((const struct ndm *)a->machine) : 0; }

u32 app_began_as(u32 id)                        /* the agent's job an app began as (its number), or 0 */
{
    u32 f = irq_save();
    struct app *a = app_by_id(id);
    u32 seq = a && a->job ? agent_job_seq(a->job) : 0;
    irq_restore(f);
    return seq;
}

/* An app is asked to end (GLOS_EV_END): 0, or -1 (no such app, or one made an app without asking: it takes no
   events). */
int app_ask_end(u32 id)
{
    u32 f = irq_save();
    struct app *a = app_by_id(id);
    int r = a && a->v2 ? 0 : -1;
    if (r == 0)
        api2_end_event(a);
    irq_restore(f);
    return r;
}

/* (2.40, "May we end?": endsess.c; interrupts off) The apps to ask: the API's apps with a window (owners: the desk's
   list, taken before) or at a terminal, not those ending; their ids and programs' names, at most max: how many. */
u32 app_askable(void *const *owners, u32 nowners, u32 *ids, char (*names)[16], u32 max)
{
    struct app *a;
    u32 n = 0, i;
    for (a = apps; a && n < max; a = a->next) {
        if (!a->ctx || a->kill || !a->v2 || a->session)
            continue;
        for (i = 0; i < nowners && owners[i] != a; i++) ;
        if (i == nowners && !a->terminal)
            continue;                           /* (a service: no window, no terminal, nothing of the user's) */
        ids[n] = a->id;
        memset(names[n], 0, 16);
        memcpy(names[n], a->prog, sizeof a->prog < 15 ? sizeof a->prog : 15);
        n++;
    }
    return n;
}

static u32 exit_look;                           /* app_exit_turn's last look (|1) */

int app_exit_asked(void) { return exit_look && timer_ticks() - exit_look < 60 * 1024; }

/* glos exit with apps running (the VM thread, each time it looks): the apps are asked to end and given five
   seconds to begin to (three were too few for two apps on a busy 486); those that have not by then, and
   programs made apps without asking at once, are ended. */
void app_exit_turn(void)
{
    static u32 asked_at;
    struct app *a;
    u32 f = irq_save(), n2 = 0;
    exit_look = timer_ticks() | 1;
    for (a = apps; a; a = a->next)
        if (a->ctx && !a->kill && a->v2)
            n2++;
    if (asked_at && timer_ticks() - asked_at > 30 * 1024)
        asked_at = 0;                           /* (an exit of long ago that was given up: this is another) */
    if (!asked_at && n2) {
        asked_at = timer_ticks() | 1;
        for (a = apps; a; a = a->next) {
            if (!a->ctx || a->kill)
                continue;                       /* (ending already) */
            if (a->v2)
                api2_end_event(a);
            else
                app_kill(a, "exit");
        }
    } else if (!n2 || timer_ticks() - asked_at >= 5 * 1024) {
        asked_at = 0;
        for (a = apps; a; a = a->next)
            if (a->ctx && !a->kill)             /* (not one that is leaving by itself: its exit code is its own) */
                app_kill(a, "exit");
    }
    irq_restore(f);
}

int app_terminal(const struct app *a) { return a->terminal; }

void *app_job_of(const struct app *a) { return a->job; }

struct app *app_of_job(u32 seq)                 /* (interrupts off) the live app that began as that job, or NULL */
{
    struct app *a;
    for (a = apps; a; a = a->next)
        if (a->ctx && !a->kill && a->job && agent_job_seq(a->job) == seq)
            return a;
    return 0;
}

struct app *app_by_id(u32 id)                   /* (interrupts off) the live app with this id, or NULL */
{
    struct app *a;
    for (a = apps; a; a = a->next)
        if (a->id == id && a->ctx && !a->kill)
            return a;
    return 0;
}

void app_kill_id(u32 id, const char *why)
{
    struct app *a;
    u32 f = irq_save();
    for (a = apps; a; a = a->next)
        if (a->id == id)
            app_kill(a, why);
    irq_restore(f);
}

void app_kill_job(void *job)
{
    struct app *a;
    u32 f = irq_save();
    for (a = apps; a; a = a->next)
        if (a->job == job)
            app_kill(a, "agent");
    irq_restore(f);
}

void app_kill_all(const char *why)
{
    struct app *a;
    u32 f = irq_save();
    for (a = apps; a; a = a->next)
        app_kill(a, why);
    irq_restore(f);
}

void app_session_end(void)
{
    sys_cwd.known = dos_has.known = 0;          /* (the session may have left DOS somewhere else) */
    thread_wake(&pauseq);
}

u32 app_count(void) { return napps; }

static const char *state_of(const struct app *a)
{
    return !a->ctx ? "ending" : a->adopted ? "in-dos" : a->call ? "waiting" : a->kill ? "killed" : "running";
}

/* Where a thread of an app's is in its code: the frame its last trap left at the top of its kernel stack (a
   ring-3 frame ends 16 bytes below a V86 one's: arch/cpu.c). 0:0 before it has run. */
static const struct trapframe *user_frame(const struct thread *t)
{
    return (const struct trapframe *)(t->stack_top - sizeof(struct trapframe));
}

/* A line for one thread of an app's: where it is in its code, or, inside a GLOS call (the frame is at the API's
   entry), the call's number and where it was made from. */
static u32 thread_line(char *buf, u32 max, const struct app *a, u32 number, const struct thread *t, const char *more)
{
    const struct trapframe *f = user_frame(t);
    char in[48] = "";
    if ((f->cs & 0xFFFF) == SEL_TRAMP && a->ctx) {
        struct dpmi_ctx *was = dctx;
        u32 ret[2] = { 0, 0 };
        dpmi_ctx_load(a->ctx);                  /* (its stack is its context's memory) */
        user_rd((u16)f->ss, f->esp, ret, 8);
        dpmi_ctx_load(was);
        ksnprintf(in, sizeof in, " call=%x from=%04x:%08x", f->eax, ret[1] & 0xFFFF, ret[0]);
    }
    return (u32)ksnprintf(buf, max, "app-thread %u.%u %s at=%04x:%08x%s%s%s%s\n", a->id, number, t->name, f->cs & 0xFFFF,
                          f->eip, in, more, a->dos_owner == t ? " dos" : "", a->api_owner == t ? " api" : "");
}

u32 app_ps(char *buf, u32 max)
{
    const struct app *a;
    u32 n = 0, i, f = irq_save();
    for (a = apps; a && n < max; a = a->next) {
        n += (u32)ksnprintf(buf + n, max - n, "app %u %s %s psp=%04x thread=%s held_kb=%u calls=%u ticks=%u irq0=%u\n",
                            a->id, a->prog, state_of(a), a->psp, a->tname, a->ctx ? a->ctx->frames * 4 : 0, a->ncalls,
                            a->thread->ticks, a->nirq[0]);
        if (!a->nthr || n >= max)
            continue;                           /* (its own threads, and its first among them: where each is) */
        n += thread_line(buf + n, max - n, a, 0, a->thread, "");
        for (i = 0; i < APP_THREADS && n < max; i++)
            if (a->thr[i].live)
                n += thread_line(buf + n, max - n, a, i + 1, a->thr[i].t, a->thr[i].bulk ? " background" : "");
    }
    irq_restore(f);
    return n < max ? n : max;
}

/* GLOS_FN_STAT's GLOS_STAT_APPS (M9): a struct kprog for each app. */
u32 app_stat_list(void *out, u32 room)
{
    struct app *a;
    const struct app *list[MAX_APPS];
    u32 n = 0, k = 0, i, f = irq_save();
    for (a = apps; a && k < MAX_APPS; a = a->next)
        list[k++] = a;
    irq_restore(f);
    for (i = 0; i < k && n + sizeof(struct kprog) <= room; i++) {
        struct kprog *s = (struct kprog *)((u8 *)out + n);
        memset(s, 0, sizeof *s);
        s->size = sizeof *s;
        s->kind = 0;
        s->id = list[i]->id;
        s->busy_ms = (u32)(((unsigned long long)list[i]->thread->ticks * 125) >> 7);
        s->mem_kb = list[i]->ctx ? list[i]->ctx->frames * 4 : 0;
        s->windows = desk_windows(list[i], &s->hung, 0);
        s->threads = 1u + list[i]->nthr;
        s->machine = list[i]->machine ? ndm_id(list[i]->machine) : 0;
        s->state = session_pauses() ? 1 : 0;
        memcpy(s->name, list[i]->prog, sizeof list[i]->prog < sizeof s->name ? sizeof list[i]->prog : sizeof s->name);
        s->name[sizeof s->name - 1] = 0;
        n += sizeof *s;
    }
    return n;
}

/* (2.33) SYS STAT's MEMORY: the apps' DPMI memory in KB; *vm_kb the system VM's own client's (a session's). */
u32 app_memory_kb(u32 *vm_kb)
{
    const struct app *a;
    const struct dpmi_ctx *c;
    u32 kb = 0, f = irq_save();
    for (a = apps; a; a = a->next)
        kb += a->ctx ? a->ctx->frames * 4 : 0;
    c = adopted ? sys.ctx : vm.thread ? vm.thread->ctx : 0;     /* (the VM thread's, unless it makes an app's call) */
    *vm_kb = c ? c->frames * 4 : 0;
    irq_restore(f);
    return kb;
}

u32 app_stat(char *buf, u32 max)
{
    const struct app *a;
    u32 n = 0, f = irq_save();
    n += (u32)ksnprintf(buf + n, max - n, "[");
    for (a = apps; a && n < max; a = a->next) {
        n += (u32)ksnprintf(buf + n, max - n, "%s{\"id\":%u,\"program\":\"%s\",\"state\":\"%s\",\"psp\":%u,"
                            "\"held_kb\":%u,\"calls\":%u,\"ticks\":%u,\"irq0\":%u,\"irq13\":%u", a == apps ? "" : ",",
                            a->id, a->prog, state_of(a), a->psp, a->ctx ? a->ctx->frames * 4 : 0, a->ncalls,
                            a->thread->ticks, a->nirq[0], a->nirq[13]);
        if (n < max)
            n += shlib_stat_ctx(a->ctx, buf + n, max - n);  /* (its shared library: kernel/dpmi/shlib.c) */
        if (n < max)
            n += (u32)ksnprintf(buf + n, max - n, "}");
    }
    irq_restore(f);
    n += (u32)ksnprintf(buf + n, max > n ? max - n : 0, "]");
    return n < max ? n : max;
}
