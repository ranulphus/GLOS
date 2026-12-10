/* The CPU's rating (kernel/core/cpurate.c): DOS-GL's CPURATE.EXE, run by GLOS at the first start and when the CPU
   or CPURATE.EXE is another; kept in GLOS.DAT. */
#ifndef K_CPURATE_H
#define K_CPURATE_H

#include "types.h"

struct cpu_rating {
    u32 rating;                         /* CPURATE's figure (100: the owner's Ryzen 9), 0 not measured */
    u32 time;                           /* when, seconds since 1970 (UTC), 0 not measured */
    u32 signature;                      /* CPUID 1's EAX, 0 without CPUID */
    u32 mhz;                            /* the clock GLOS measured (the TSC's), 0 without a TSC */
    char ref[16];                       /* CPURATE's reference word: "provisional" or "ryzen9" */
    char name[48];                      /* the CPU's brand string, or its maker and family */
};

void cpurate_start(void);               /* its thread: at boot (main.c) */
void cpurate_rerate(void);              /* measured again now (glos cpu rerate) */
void cpurate_get(struct cpu_rating *c); /* what is known: a copy */

#endif
