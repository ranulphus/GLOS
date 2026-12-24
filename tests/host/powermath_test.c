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
        printf("powermath_test: 9 checks, 0 failures\n");
    return fails != 0;
}
