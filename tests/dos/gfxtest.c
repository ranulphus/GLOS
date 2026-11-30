/* GFXTEST: a machine's graphics as DOS programs draw them (docs/v1/native-dos.md, N6e), a known picture in each of
 * the modes a native machine shows in a window, held for some seconds, then text again.
 *     GFXTEST 13 [secs]   mode 13h; DAC entry 1 red by the ports (3C8h, 3C9h), 2 green by INT 10h 1010h; pixel
 *                         (x, y) = (x + 3y) & FFh in A0000h, then (5, 5) = 1 by INT 10h 0Ch
 *     GFXTEST 4 [secs]    mode 4; palette 0 and a blue background by INT 10h 0Bh; B8000h's byte i = 13i & FFh
 *     GFXTEST 6 [secs]    mode 6; B8000h's byte i = 13i & FFh
 *     GFXTEST h [secs]    Hercules' graphics by its ports (3BFh 1, 3B8h 0Ah); B0000h's byte i = 7i & FFh
 * Says "GFXTEST mode=M ready" before the mode is set and "GFXTEST end" once text is back; ends with 0. secs: 5.
 * Open Watcom, real mode. */
#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>

static void wait_secs(unsigned secs)
{
    volatile unsigned long far *ticks = (volatile unsigned long far *)MK_FP(0x40, 0x6C);
    unsigned long t = *ticks;

    while (*ticks - t < (unsigned long)secs * 18)
        ;
}

static void mode(unsigned m)
{
    union REGS r;

    r.x.ax = m;
    int86(0x10, &r, &r);
}

int main(int argc, char **argv)
{
    unsigned secs = argc > 2 ? (unsigned)atoi(argv[2]) : 5, i, x, y;
    char m = argc > 1 ? argv[1][0] : '1';
    union REGS r;

    printf("GFXTEST mode=%s ready\n", argc > 1 ? argv[1] : "13");
    if (m == '1') {
        unsigned char far *a = (unsigned char far *)MK_FP(0xA000, 0);

        mode(0x13);
        outp(0x3C8, 1), outp(0x3C9, 63), outp(0x3C9, 0), outp(0x3C9, 0);
        r.x.ax = 0x1010, r.x.bx = 2, r.h.dh = 0, r.h.ch = 63, r.h.cl = 0;
        int86(0x10, &r, &r);
        for (y = 0; y < 200; y++)
            for (x = 0; x < 320; x++)
                a[y * 320 + x] = (unsigned char)(x + 3 * y);
        r.x.ax = 0x0C01, r.h.bh = 0, r.x.cx = 5, r.x.dx = 5;
        int86(0x10, &r, &r);
    } else if (m == '4' || m == '6') {
        unsigned char far *b = (unsigned char far *)MK_FP(0xB800, 0);

        mode(m == '4' ? 4 : 6);
        if (m == '4') {
            r.h.ah = 0x0B, r.h.bh = 1, r.h.bl = 0;
            int86(0x10, &r, &r);
            r.h.ah = 0x0B, r.h.bh = 0, r.h.bl = 1;
            int86(0x10, &r, &r);
        }
        for (i = 0; i < 0x4000; i++)
            b[i] = (unsigned char)(13 * i);
    } else {
        unsigned char far *h = (unsigned char far *)MK_FP(0xB000, 0);

        outp(0x3BF, 1), outp(0x3B8, 0x0A);
        for (i = 0; i < 0x8000; i++)
            h[i] = (unsigned char)(7 * i);
    }
    wait_secs(secs);
    if (m == 'h' || m == 'H')
        outp(0x3B8, 0x28), outp(0x3BF, 0);
    mode(3);
    printf("GFXTEST end\n");
    return 0;
}
