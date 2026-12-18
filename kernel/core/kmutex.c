/* A lock threads sleep on (kmutex.h; docs/v1/native-dos.md, N6a). */
#include "io.h"
#include "kmutex.h"
#include "timer.h"
#include "vm.h"

int kmutex_mine(const struct kmutex *m) { return m->holder == current; }

void kmutex_lock(struct kmutex *m)
{
    u32 f = irq_save();

    if (m->holder && m->holder != current) {
        m->waits++;
        if (vm.thread && current == vm.thread)
            vm.lock_wait = 1;                   /* (the vif-stuck watchdog's: a wait of the kernel's, not the program's) */
    }
    while (m->holder && m->holder != current) {
        if (vm.thread && current == vm.thread) {
            /* The system VM's thread: the holder may be waiting for it (a BIOS disk's sectors, posted). That
               work runs here, inside the call this thread is in; then it sleeps where vm_kick wakes it (a
               post, or the lock given: kmutex_unlock), a tick at most. */
            irq_restore(f);
            if (vm_work_inline())
                f = irq_save();
            else {
                f = irq_save();
                if (m->holder && m->holder != current) {
                    m->vm_waits = 1;
                    thread_wait(&vm.waitq, timer_ticks() + 1);
                    m->vm_waits = 0;
                }
            }
            continue;
        }
        thread_block(waitq_named(&m->q, "lock"));
    }
    if (vm.thread && current == vm.thread)
        vm.lock_wait = 0;
    m->holder = current;
    m->depth++;
    irq_restore(f);
}

void kmutex_unlock(struct kmutex *m)
{
    u32 f = irq_save();

    if (m->holder == current && m->depth && !--m->depth) {
        m->holder = 0;
        thread_wake(&m->q);
        if (m->vm_waits)
            vm_kick();
    }
    irq_restore(f);
}

void kguard(int on)
{
    static u32 f;

    if (on)
        f = irq_save();
    else
        irq_restore(f);
}
