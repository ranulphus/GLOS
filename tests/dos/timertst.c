/* TIMERTST: a program's own timer (docs/v1/native-dos.md, N6b): it sets PIT channel 0 to a rate, counts its own
 * INT 08h over two whole seconds of DOS's clock, and puts the PIT back. Two of it at once, each in a native machine
 * of its own, each sees its own rate.
 *     TIMERTST hz      "TIMERTST hz=N per-second=N count=ok|stuck c1=N c2=N"   (count: port 40h's count moves between reads;
 *                      c1, c2: the two reads, 2,000 port 61h reads apart)
 * Its handler ends the interrupt itself (OUT 20h) and doesn't chain: the BIOS's tick stops meanwhile, as a game's
 * does. Open Watcom, real mode. */
#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static volatile unsigned long ticks;
static void (__interrupt __far *old8)(void);

static void __interrupt __far isr(void)
{
    ticks++;
    outp(0x20, 0x20);
}

static void set_divisor(unsigned d)
{
    _disable();
    outp(0x43, 0x36);
    outp(0x40, d & 0xFF);
    outp(0x40, d >> 8);
    _enable();
}

static unsigned count(void)
{
    unsigned lo;

    _disable();
    outp(0x43, 0x00);                           /* (latch) */
    lo = inp(0x40);
    lo |= (unsigned)inp(0x40) << 8;
    _enable();
    return lo;
}

int main(int argc, char **argv)
{
    unsigned hz = argc > 1 ? (unsigned)atoi(argv[1]) : 1000, c1, c2, k;
    unsigned long n0, n;
    time_t t;

    if (hz < 19 || hz > 10000) {
        printf("TIMERTST hz (19-10000)\r\n");
        return 2;
    }
    old8 = _dos_getvect(8);
    _dos_setvect(8, isr);
    set_divisor((unsigned)(1193182UL / hz));
    t = time(NULL);
    while (time(NULL) == t)                     /* (from a second's start) */
        ;
    n0 = ticks;
    t = time(NULL);
    while (time(NULL) < t + 2)
        ;
    n = ticks - n0;
    c1 = count();
    for (k = 0; k < 2000; k++)
        inp(0x61);
    c2 = count();
    set_divisor(0);
    _dos_setvect(8, old8);
    printf("TIMERTST hz=%u per-second=%lu count=%s c1=%u c2=%u\r\n", hz, n / 2, c1 != c2 ? "ok" : "stuck", c1, c2);
    return 0;
}
