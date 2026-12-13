/* POLL16 (#87, 2026-12-13): a program idling on the keyboard, as many DOS programs wait (INT 16h AH=01h, no key,
 * again and again) for SECONDS of the BIOS's clock (default 3), then:
 *     HX-POLL16 polls=N ticks=T
 * N the INT 16h looks made. In the system VM GLOS lets the CPU rest after 8 empty looks in one of its ticks (v86.c's
 * idle_poll), so N is about 8 a millisecond there; without the rule it is as many as the CPU manages. Open Watcom,
 * real mode. */
#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>

static void ser(const char *s)
{
    for (; *s; s++) {
        unsigned n = 0;
        while (!(inp(0x3FD) & 0x20) && ++n < 60000u) ;
        outp(0x3F8, *s);
    }
}

int main(int argc, char **argv)
{
    union REGS r;
    unsigned long polls = 0, t0, t;
    volatile unsigned long __far *ticks = (volatile unsigned long __far *)MK_FP(0x40, 0x6C);
    unsigned secs = argc > 1 ? (unsigned)atoi(argv[1]) : 3;
    unsigned long want = (unsigned long)(secs ? secs : 3) * 182 / 10;
    char m[80];

    t0 = *ticks;
    do {
        r.h.ah = 0x01;
        int86(0x16, &r, &r);
        polls++;
        t = *ticks;
    } while (t - t0 < want);
    sprintf(m, "HX-POLL16 polls=%lu ticks=%lu\r\n", polls, t - t0);
    ser(m);
    fputs(m, stdout);
    return 0;
}
