/* kernel/drv/powermath.c: the TSC's rate by the PM timer, and what a TSC-stopping idle lost. */
#include <stdio.h>
#include "powermath.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("powermath_test: FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    /* 1.8 GHz (a Pentium M): 20 ms of PM ticks = 71591, the TSC 36,000,000 cycles. */
    u32 q = power_tsc_q16(36000000ull, 71591u);
    u64 lost;
    CHECK(q > 0 && q / 65536 == 502, "q16 %u: 1.8 GHz is 502.86 cycles a tick", q);
    /* C2/HLT: the TSC ran; the reads' microsecond and rounding never count */
    lost = power_tsc_lost(3580u, 1800000ull - 500, q);   /* 1 ms, the TSC 0.03% short */
    CHECK(lost == 0, "1 ms with the TSC running: lost %llu", (unsigned long long)lost);
    lost = power_tsc_lost(100u, 50000ull, q);            /* 28 us: below the floor whatever the TSC says */
    CHECK(lost == 0, "28 us idle: lost %llu", (unsigned long long)lost);
    /* C3: the TSC stopped for 0.9 ms of 1 ms */
    lost = power_tsc_lost(3580u, 180000ull, q);
    CHECK(lost > 1600000ull && lost < 1640000ull, "C3 0.9 ms stopped: lost %llu (~1.62e6)", (unsigned long long)lost);
    /* a long one: 4 s (near the 24-bit timer's 4.68 s wrap), TSC stopped throughout but 1 ms */
    lost = power_tsc_lost(14318180u, 1800000ull, q);
    CHECK(lost > 7190000000ull && lost < 7210000000ull, "4 s stopped: lost %llu", (unsigned long long)lost);
    /* nothing measured: no rate, no correction */
    CHECK(power_tsc_lost(3580u, 0, 0) == 0, "no rate");
    CHECK(power_tsc_q16(36000000ull, 0) == 0, "no PM ticks");
    /* 4 GHz, the most a 32-bit quotient needs */
    q = power_tsc_q16(80000000ull, 71591u);
    CHECK(q / 65536 == 1117, "4 GHz q16 %u", q);
    if (!fails)
        /* (12-30) Long low times by a 64-bit PM tick count: bench H, the TSC at 2599 MHz (726.27 a tick) but 72 s at
       1000 MHz (the TSC slows with the clock): 72 s of PM ticks, the TSC counting 1000/2600 of them */
    {
        u32 qh = (u32)(726.27 * 65536.0);
        u64 pm = 72ull * 3579545u, tsc = (u64)(72.0 * 1000e6), want = (u64)(72.0 * 2599e6) - tsc, got;
        got = power_tsc_lost64(pm, tsc, qh);
        CHECK(got > want - want / 200 && got < want + want / 200, "72 s at P[Min]: lost %llu, want ~%llu",
              (unsigned long long)got, (unsigned long long)want);
        /* ten hours low: no overflow (a 32-bit count would have wrapped 7,690 times) */
        pm = 36000ull * 3579545u, tsc = 36000ull * 1000000000ull;
        got = power_tsc_lost64(pm, tsc, qh);
        want = 36000ull * 2599000000ull - tsc;
        CHECK(got > want - want / 200 && got < want + want / 200, "10 h at P[Min]: lost %llu, want ~%llu",
              (unsigned long long)got, (unsigned long long)want);
        /* the 32-bit form is the same on short ones */
        CHECK(power_tsc_lost(3580u, 180000ull, q) == power_tsc_lost64(3580u, 180000ull, q), "32 and 64 agree");
        CHECK(power_tsc_lost64(pm, (u64)(36000.0 * 2599e6), qh) == 0, "TSC at full speed throughout: none");
    }
    printf("powermath_test: 9 checks, 0 failures\n");
    return fails != 0;
}
