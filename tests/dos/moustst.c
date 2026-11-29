/* MOUSTST: a program's mouse through INT 33h (docs/v1/native-dos.md, N6b): reset, an event routine for every event
 * (0Ch), then what came until the right button is let go (a minute at most: on the 486 each move given it over
 * SSH takes seconds): the position (03h), the left button's presses (05h), the events its routine saw and the last
 * one's mask. Two of it at once, each in a machine of its own, each sees its own mouse.
 *     MOUSTST          "MOUSTST ready", then "MOUSTST reset=FFFF pos=X,Y events=N last=XX presses=N"
 * Open Watcom, real mode; the routine is a far one with its arguments in AX-DX, as the driver gives them. */
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <time.h>

static volatile unsigned events, last_ev, ended;

#pragma aux mhandler parm [ax] [bx] [cx] [dx];
static void __far __loadds mhandler(unsigned ev, unsigned bx, unsigned cx, unsigned dx)
{
    (void)bx, (void)cx, (void)dx;
    events++;
    last_ev = ev;
    if (ev & 16)                                /* (the right button let go) */
        ended = 1;
}

int main(void)
{
    union REGS r;
    struct SREGS sr;
    unsigned reset, x, y, presses;
    time_t t0;

    r.x.ax = 0;
    int86(0x33, &r, &r);
    reset = r.x.ax;
    segread(&sr);
    r.x.ax = 0x0C, r.x.cx = 0x7F;
    r.x.dx = FP_OFF(mhandler);
    sr.es = FP_SEG(mhandler);
    int86x(0x33, &r, &r, &sr);
    printf("MOUSTST ready\r\n");
    fflush(stdout);
    t0 = time(NULL);
    while (!ended && time(NULL) - t0 < 60)
        ;
    r.x.ax = 3;
    int86(0x33, &r, &r);
    x = r.x.cx, y = r.x.dx;
    r.x.ax = 5, r.x.bx = 0;
    int86(0x33, &r, &r);
    presses = r.x.bx;
    r.x.ax = 0x0C, r.x.cx = 0;                  /* (no routine any more) */
    int86x(0x33, &r, &r, &sr);
    printf("MOUSTST reset=%04X pos=%u,%u events=%u last=%02X presses=%u\r\n", reset, x, y, events, last_ev, presses);
    return 0;
}
