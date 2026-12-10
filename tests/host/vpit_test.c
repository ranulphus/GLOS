/* Host test for a native machine's virtual 8254 channel 0 (kernel/vm/vpit.c): the BIOS's 18.2 Hz, a game's 70 Hz
 * and 1 kHz rates programmed as programs do (36h, the low byte, the high), the interrupts per second they give on
 * the kernel's 1024 Hz clock, the count read back latched and unlatched, a long pause counted as two seconds. */
#include <stdio.h>
#include "vpit.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* Interrupts in `secs` seconds of kernel ticks, one tick at a time from tick t. */
static unsigned irqs(struct vpit *p, unsigned *t, unsigned secs)
{
    unsigned n = 0, k;

    for (k = 0; k < secs * 1024; k++)
        n += vpit_tick(p, ++*t);
    return n;
}

static void program(struct vpit *p, unsigned divisor, unsigned t)
{
    vpit_control(p, 0x36);                      /* channel 0, low then high, mode 3 */
    vpit_write(p, (unsigned char)divisor, t);
    vpit_write(p, (unsigned char)(divisor >> 8), t);
}

int main(void)
{
    struct vpit p;
    unsigned t = 1000, n, c1, c2;

    vpit_reset(&p, t);
    n = irqs(&p, &t, 10);
    CHECK(n >= 181 && n <= 183);                /* 18.2 Hz */
    program(&p, 1193182 / 70, t);
    n = irqs(&p, &t, 10);
    CHECK(n >= 698 && n <= 702);                /* 70 Hz */
    program(&p, 1193, t);
    n = irqs(&p, &t, 4);
    CHECK(n >= 3995 && n <= 4006);              /* ~1 kHz (1000.15 Hz) */
    /* The count: it goes down between two reads; a latch holds it for both bytes. */
    program(&p, 0, t);                          /* (0: 65536) */
    vpit_tick(&p, t += 5);
    vpit_control(&p, 0x00);                     /* latch */
    c1 = vpit_read(&p);
    c1 |= (unsigned)vpit_read(&p) << 8;
    vpit_tick(&p, t += 5);
    c2 = vpit_read(&p);
    c2 |= (unsigned)vpit_read(&p) << 8;
    CHECK(c1 != 0 && c2 != 0 && c2 < c1);
    CHECK((c1 & 1) == 0);                       /* (mode 3 counts by twos) */
    /* A pause of a minute: two seconds' worth of periods (36 at 18.2 Hz), not a minute's. */
    n = vpit_tick(&p, t += 61440);
    CHECK(n >= 35 && n <= 37);
    CHECK(vpit_until(&p) >= 1 && vpit_until(&p) <= 57);
    /* (2026-12-10) Mode 2 at 65536: the caller's fine measure past the period's end before vpit_tick counts it reads
       as the end (1), not a new period's start (a tick back to uclock). */
    vpit_reset(&p, t);
    vpit_tick(&p, t += 50);                     /* 50 ms in: about 58,250 counts of 65,536 */
    vpit_fine(&p, VPIT_HZ / 1024 * 8);          /* and 8 ms more measured (9,320): past the end */
    vpit_control(&p, 0x00);
    c1 = vpit_read(&p);
    c1 |= (unsigned)vpit_read(&p) << 8;
    CHECK(c1 == 1);
    printf("vpit_test: %d failures\n", fails);
    return fails != 0;
}
