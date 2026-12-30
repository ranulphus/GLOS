/* The TSC against ACPI's PM timer: the arithmetic (kernel/drv/powermath.c). */
#ifndef K_POWERMATH_H
#define K_POWERMATH_H
#include "types.h"

#define POWER_PM_HZ 3579545u                    /* ACPI's PM timer */
#define POWER_LOST_FLOOR_TICKS 128u             /* (36 us) less lost than this, or than an eighth: the TSC ran */

u32 power_div64(u64 n, u32 d);                  /* n / d for a 32-bit quotient (0 where it wouldn't fit): no libgcc */
/* The TSC's cycles per PM timer tick, times 65536, from a measure of both: 0 if it can't be told. */
u32 power_tsc_q16(u64 tsc_el, u32 pm_el);
/* The TSC's cycles an idle lost (the TSC stopped in it: C3, C1E) by the PM timer's count of it: 0 if it ran. */
u64 power_tsc_lost(u32 pm_el, u64 tsc_el, u32 q16);
u64 power_tsc_lost64(u64 pm_el, u64 tsc_el, u32 q16);   /* ... over a 64-bit count of PM ticks (long low times) */
#endif
