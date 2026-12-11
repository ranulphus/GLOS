/* lptstub/sched.h - a sleep is the test's clock moving on (lpt_test.c). */
#ifndef K_SCHED_H
#define K_SCHED_H
#include "types.h"
void thread_sleep_until(u32 tick);
#endif
