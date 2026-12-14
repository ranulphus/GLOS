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
    /* (2026-12-14) Mode 2 at 65536: the caller's fine measure past the period's end before vpit_tick counts it: the
       period given early, once (vpit_due: the caller's interrupt, raised at once), the count wrapped as a PIT's,
       and the tick that catches up doesn't give it again. (2026-12-10 to 12-14 it read the end, 1, until the tick.) */
    vpit_reset(&p, t);
    vpit_tick(&p, t += 50);                     /* 50 ms in: about 58,250 counts of 65,536 */
    vpit_fine(&p, VPIT_HZ / 1024 * 8);          /* and 8 ms more measured (9,320): past the end */
    CHECK(vpit_wraps(&p));
    CHECK(vpit_due(&p) == 1);
    CHECK(!vpit_wraps(&p) && vpit_due(&p) == 0);
    vpit_control(&p, 0x00);
    c1 = vpit_read(&p);
    c1 |= (unsigned)vpit_read(&p) << 8;
    CHECK(c1 > 60000 && c1 < 65000);            /* about 2,000 counts into the next period */
    n = vpit_tick(&p, t += 8);
    CHECK(n == 0);
    /* The hold (another of its app's threads' read while an interrupt is owed: N6g.6b): the period's end. */
    vpit_hold(&p);
    CHECK(!vpit_wraps(&p) && vpit_due(&p) == 0);
    vpit_control(&p, 0x00);
    c1 = vpit_read(&p);
    c1 |= (unsigned)vpit_read(&p) << 8;
    CHECK(c1 == 1);
    /* TIMERTST's 1000 Hz (divisor 1193, mode 3: a period a little over a kernel tick), read four times a tick with
       the measure moving: 1000 interrupts a second still, ticks and early ones together, and the end's value (2,
       by twos) read rarely, not half the time (the 486's nddev count=stuck). */
    program(&p, 1193, t);
    {
        unsigned total = 0, reads = 0, at_end = 0, k, f, c;
        for (k = 0; k < 2048; k++) {
            total += vpit_tick(&p, ++t);
            for (f = 100; f < 1165; f += 300) {
                vpit_fine(&p, f);
                total += vpit_due(&p);
                vpit_control(&p, 0x00);
                c = vpit_read(&p);
                c |= (unsigned)vpit_read(&p) << 8;
                reads++;
                at_end += c <= 2;
            }
        }
        CHECK(total >= 1995 && total <= 2005);
        CHECK(at_end * 50 < reads);
        printf("vpit_test: 1000 Hz: %u interrupts in 2 s, %u of %u reads at the end\n", total, at_end, reads);
    }
    /* (ROSS, 2026-12-14) A measure 8% ahead of the tick's own counting (the 486's, by channel 2), mode 2 at 1193:
       the BIOS's tick count (every interrupt, early or the tick's) and the count together - uclock's view - never
       go back, and the interrupts stay 1000 a second. Before given() a period given early was given again, or read
       as still to come after the tick, and uclock stepped back (CLOCKMON in a 486's machine: 11 to 15 in 30 s). */
    vpit_control(&p, 0x34);
    vpit_write(&p, 1193 & 0xFF, t);
    vpit_write(&p, 1193 >> 8, t);
    {
        unsigned long bios = 0, last = 0, v;
        unsigned k, f, c, backs = 0;
        for (k = 0; k < 2048; k++) {
            bios += vpit_tick(&p, ++t);
            for (f = 100; f < 1165; f += 200) {
                vpit_fine(&p, f * 108 / 100);
                bios += vpit_due(&p);
                vpit_control(&p, 0x00);
                c = vpit_read(&p);
                c |= (unsigned)vpit_read(&p) << 8;
                v = bios * 1193 + (1193 - c);
                backs += v < last;
                last = v;
            }
        }
        CHECK(backs == 0);
        CHECK(bios >= 1995 && bios <= 2005);
        printf("vpit_test: measure 8%% ahead: %lu interrupts in 2 s, %u steps back\n", bios, backs);
    }
    printf("vpit_test: %d failures\n", fails);
    return fails != 0;
}
