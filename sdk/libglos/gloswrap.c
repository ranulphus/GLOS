/* libglos: one lock round DJGPP's C library, for programs with threads
 * (include/glos/glos.h; docs/supervisor.md 12.7).
 *
 * The program is linked with --wrap for each function in wrap.list, so that
 * every call of one, the library's own included, comes here first: the lock
 * is taken, the library's function called, the lock given. The lock is the
 * caller's as often as it takes it (the library calls itself: fopen calls
 * malloc). Until the program makes a thread (glos_thread) nothing is locked.
 *
 * The lock: a word swapped for 1 by whoever takes it (one instruction: a
 * thread can lose the processor anywhere else). A thread that finds it
 * taken counts itself among the waiters and waits for a signal of GLOS's
 * that lets one waiter go; the holder sets the signal when it gives the
 * lock and anyone waits. A set that comes before the wait stays for it, and
 * the wait is never longer than a tenth of a second, so no order of the two
 * can leave a waiter asleep with the lock free. The holder that woke a
 * waiter gives up the rest of its turn, so that the waiter gets the lock
 * before the holder is back for it. Without contention no call is made to
 * GLOS at all. */
#include <dir.h>
#include <dirent.h>
#include <dpmi.h>
#include <fcntl.h>
#include <io.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/exceptn.h>
#include <sys/nearptr.h>
#include <sys/segments.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

#include <glos/glos.h>

extern int __glos_threaded;
unsigned __glos_self(void);
int __glos_open_limits(void);           /* (sdk/gui/stub.c's too) */

static volatile unsigned held, waiters;
static unsigned owner, depth;           /* owner: the holder (__glos_self() plus 1), written by the holder alone */
static glos_handle sig;

extern void (*__glos_lock_hook)(int take);     /* (glos.c) */
static void lock_hook(int take);

static inline unsigned swap(volatile unsigned *p, unsigned v)
{
    __asm__ __volatile__("xchgl %0, %1" : "+r"(v), "+m"(*p));
    return v;
}

/* The limits of the code segment, the data segment and DJGPP's alias of it opened as far as they go (4 GB less the
   base; the data selectors to 4 GB if near pointers are on already), and sbrk() told so (__djgpp_selector_limit).
   For a program about to have threads (__glos_lock_start, below), and for the shared toolkit's stub before MAP, whose
   window is above the program's own memory (docs/v1/shared-toolkit-plan.md 4.3, sdk/gui/stub.c). 0, or -1 when a
   limit was refused (sbrk() is then told nothing). */
int __glos_open_limits(void)
{
    unsigned long limit = 0xFFFFFFFFul - (unsigned long)__djgpp_base_address, data = limit;
    if (__dpmi_get_segment_limit(_my_ds()) > data)
        data = 0xFFFFFFFFul;            /* (near pointers are on, glos_ptr's: the data selectors reach everywhere) */
    if (__dpmi_set_segment_limit(_my_cs(), limit) == 0 && __dpmi_set_segment_limit(__djgpp_app_DS, data) == 0
        && __dpmi_set_segment_limit(__djgpp_ds_alias, data) == 0) {
        __djgpp_selector_limit = (int)limit;
        return 0;
    }
    return -1;
}

/* The program is about to have threads (glos_thread, the first time; the first thread). Two things of DJGPP's
   are the first thread's alone, and are seen to here:
   - DJGPP turns an interrupt into a signal by shrinking the limit of the program's data segment in its interrupt
     handler; the next touch of memory faults, and its exception handler puts the limit back and raises the
     signal. A thread using that selector would take the fault instead. So the others run on DJGPP's second data
     selector (__djgpp_ds_alias, which its interrupt handlers use, and which is never shrunk).
   - sbrk() raises the limits of the selectors of the thread it runs in, and of no other. So the limits of the
     code segment and both data selectors are opened once, here, as far as they go, and sbrk() told so
     (__djgpp_selector_limit): it never has to raise one again (__glos_open_limits). A stray pointer is still a
     fault: no page is there. */
void __glos_lock_start(void)
{
    __glos_open_limits();
    sig = glos_signal(GLOS_SIGNAL_ONE);
    __glos_lock_hook = lock_hook;
    __glos_threaded = 1;
}

void glos_libc_lock(void)
{
    unsigned me;
    if (!__glos_threaded)
        return;
    me = __glos_self() + 1;
    if (owner == me) {                  /* (only its holder can read its own number there) */
        depth++;
        return;
    }
    while (swap(&held, 1)) {
        __asm__ __volatile__("incl %0" : "+m"(waiters));
        if (!swap(&held, 1)) {
            __asm__ __volatile__("decl %0" : "+m"(waiters));
            break;
        }
        if (sig)
            glos_wait(&sig, 1, 100, 0);
        else
            glos_sleep(1);
        __asm__ __volatile__("decl %0" : "+m"(waiters));
    }
    owner = me;
    depth = 1;
}

void glos_libc_unlock(void)
{
    if (!__glos_threaded || owner != __glos_self() + 1)
        return;                         /* (taken before the program had threads: nothing was) */
    if (--depth)
        return;
    owner = 0;
    held = 0;
    if (waiters && sig) {
        glos_signal_set(sig, 1);
        glos_yield();                   /* (the waiter's turn: or this thread takes the lock again before the waiter
                                           has run, time after time) */
    }
}

static void lock_hook(int take)
{
    if (take)
        glos_libc_lock();
    else
        glos_libc_unlock();
}

/* ---- the wrapped functions: one object each (sdk/libglos/gwone.c and gwfns.h, 2026-12-20) */

/* DJGPP's last step of exit() and of every other end of the program (after atexit's functions, the files' close
   and its handlers' removal): crt0's __exit, which frees the program's selectors and memory and then ends it.
   The threads the program made run on one of those selectors, so in a program with threads that step is left
   out: the program ends by DOS's function at once, from whichever thread got here, and GLOS stops the other
   threads and drops the selectors and the memory with the program's whole context (as it does for a kill). */
void __real___exit(int status) __attribute__((noreturn));
void __wrap___exit(int status) __attribute__((noreturn));
void __wrap___exit(int status)
{
    if (__glos_threaded)
        for (;;)
            __asm__ __volatile__("int $0x21" : : "a"(0x4C00u | ((unsigned)status & 0xFFu)));
    __real___exit(status);
}
