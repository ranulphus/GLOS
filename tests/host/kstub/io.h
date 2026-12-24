/* kstub/io.h - the kernel's io.h for host tests of kernel code that only locks
 * (cfg_test.c): interrupts are nothing to turn off in a host process; rdtsc as the kernel has it. */
#ifndef K_IO_H
#define K_IO_H
#include "types.h"
static inline u32 irq_save(void) { return 0; }
static inline void irq_restore(u32 f) { (void)f; }
/* (power.h's ktsc(), for config.c's power_config: the TSC as the kernel reads it, which a host process may) */
static inline u64 rdtsc(void) { u32 lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((u64)hi << 32) | lo; }
#endif
