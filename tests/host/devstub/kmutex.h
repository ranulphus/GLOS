/* dev_test's kmutex: one thread, so a count (kernel/include/kmutex.h's is the scheduler's). */
#ifndef DEVSTUB_KMUTEX_H
#define DEVSTUB_KMUTEX_H
struct kmutex { int held; };
static inline void kmutex_lock(struct kmutex *m) { m->held++; }
static inline void kmutex_unlock(struct kmutex *m) { m->held--; }
#endif
