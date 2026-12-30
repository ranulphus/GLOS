/* The TSC against ACPI's PM timer (power management's clock, 2026-12-24): the arithmetic alone, for
   tests/host/powermath_test.c as for kernel/drv/power.c. */
#include "powermath.h"

/* (edx:eax) / d with the quotient in 32 bits: the kernel has no libgcc for u64 / u32; 0 where it wouldn't fit. */
u32 power_div64(u64 n, u32 d)
{
    if (!d || (u32)(n >> 32) >= d)
        return 0;
#if defined(__i386__)
    {
        u32 q, r;
        __asm__("divl %4" : "=a"(q), "=d"(r) : "a"((u32)n), "d"((u32)(n >> 32)), "rm"(d));
        (void)r;
        return q;
    }
#else
    return (u32)(n / d);
#endif
}

u32 power_tsc_q16(u64 tsc_el, u32 pm_el)
{
    if (!pm_el || tsc_el >> 47)
        return 0;
    return power_div64(tsc_el << 16, pm_el);
}

u64 power_tsc_lost(u32 pm_el, u64 tsc_el, u32 q16)
{
    return power_tsc_lost64(pm_el, tsc_el, q16);
}

/* (12-30: a P-state's low time is seconds to hours, its PM ticks summed past the 24-bit timer's 4.68 s wrap, bench
   H's first live test's "72 s low, 0 ms lost") The same over a 64-bit count of PM ticks: pm_el x q16 >> 16 in two
   halves, so that days of ticks don't overflow. */
u64 power_tsc_lost64(u64 pm_el, u64 tsc_el, u32 q16)
{
    u64 real = (pm_el >> 16) * q16 + (((pm_el & 0xFFFFu) * q16) >> 16), lost,
        floor = ((u64)POWER_LOST_FLOOR_TICKS * q16) >> 16;
    if (!q16 || real <= tsc_el)
        return 0;
    lost = real - tsc_el;
    if (lost <= floor || lost <= real >> 3)     /* (the reads' own time, a rate's rounding: the TSC ran) */
        return 0;
    return lost;
}
