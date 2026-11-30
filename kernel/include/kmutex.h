/* A lock threads sleep on (docs/v1/native-dos.md, N6a): one holder, who may take it again (each take given back
 * once), the others asleep until it is free. A thread's lock, never an interrupt's: taken and given with
 * interrupts as the caller has them.
 *
 * The system VM's thread waits for one as no other thread does: on its own queue (vm.waitq, which vm_kick wakes),
 * running meanwhile the work posted to it that may run inside a call (vm_work's inline_ok): a native machine that
 * holds a volume's lock may be waiting for that thread to read its BIOS disk's sectors. */
#ifndef K_KMUTEX_H
#define K_KMUTEX_H

#include "sched.h"

struct kmutex {
    struct thread *holder;
    u32 depth;                          /* the holder's takes not yet given back */
    struct waitq q;
    volatile u8 vm_waits;               /* the system VM's thread waits for it (on vm.waitq) */
    u32 waits;                          /* takes that had to wait (glos ps's reports, the tests) */
};

void kmutex_lock(struct kmutex *m);
void kmutex_unlock(struct kmutex *m);
int kmutex_mine(const struct kmutex *m);        /* held by the caller */

/* A guard for a few steps no other thread may come between (on: interrupts off; off: as they were): GLOS's DOS's
   tables shared by every machine (kernel/ndos/files.c's dos_files_guard). Not nested. */
void kguard(int on);

#endif
