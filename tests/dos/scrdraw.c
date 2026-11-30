/* SCRDRAW: a text screen drawn the ways DOS programs draw one (docs/v1/native-dos.md, N6c), for a native machine
 * whose screen goes to a terminal as xterm has it. It sets mode 3, then: "Hello, screen" by INT 10h 13h at row 2,
 * column 5, yellow on blue (1Eh); a box's top (C9h CDh CDh BBh, green 0Ah) and a blinking smiley (01h, 8Ch)
 * written straight into B8000h on rows 4 and 5; "DOS says hi" by INT 21h 09h at row 7; "one", "two" and "three"
 * on rows 10-12, then those rows scrolled up one by INT 10h 06h; the cursor left at row 20, column 30. Then it
 * waits a second (the BIOS's ticks) and ends with 0.
 *     SCRDRAW late     "plain line" by INT 21h 09h first, then the box and the smiley straight into B8000h alone:
 *                      a seamless machine's stream until that write takes the screen (N6c's /S).
 *     SCRDRAW wait N   the screen as above, then N seconds before it ends, not one (a Terminal's shot of it).
 * Open Watcom, real mode. */
#include <dos.h>
#include <i86.h>
#include <stdlib.h>
#include <string.h>

static void at(unsigned row, unsigned col)
{
    union REGS r;

    r.h.ah = 2, r.h.bh = 0, r.h.dh = (unsigned char)row, r.h.dl = (unsigned char)col;
    int86(0x10, &r, &r);
}

static void tty(const char *s)
{
    union REGS r;

    for (; *s; s++) {
        r.h.ah = 0x0E, r.h.al = (unsigned char)*s, r.h.bh = 0, r.h.bl = 7;
        int86(0x10, &r, &r);
    }
}

int main(int argc, char **argv)
{
    unsigned long secs = 1;
    static char hello[] = "Hello, screen";
    static char dos[] = "DOS says hi$";
    unsigned char far *scr = (unsigned char far *)MK_FP(0xB800, 0);
    volatile unsigned long far *ticks = (volatile unsigned long far *)MK_FP(0x40, 0x6C);
    unsigned long t;
    union REGS r;
    struct SREGS sr;

    if (argc > 2 && (argv[1][0] == 'w' || argv[1][0] == 'W'))
        secs = (unsigned long)atoi(argv[2]);
    if (argc > 1 && (argv[1][0] == 'l' || argv[1][0] == 'L')) {
        static char plain[] = "plain line\r\n$";

        segread(&sr);
        r.h.ah = 0x09, r.x.dx = FP_OFF(plain);
        sr.ds = FP_SEG(plain);
        intdosx(&r, &r, &sr);
        scr[(4 * 80 + 0) * 2] = 0xC9, scr[(4 * 80 + 0) * 2 + 1] = 0x0A;
        scr[(4 * 80 + 1) * 2] = 0xCD, scr[(4 * 80 + 1) * 2 + 1] = 0x0A;
        scr[(4 * 80 + 2) * 2] = 0xCD, scr[(4 * 80 + 2) * 2 + 1] = 0x0A;
        scr[(4 * 80 + 3) * 2] = 0xBB, scr[(4 * 80 + 3) * 2 + 1] = 0x0A;
        scr[(5 * 80 + 10) * 2] = 0x01, scr[(5 * 80 + 10) * 2 + 1] = 0x8C;
        t = *ticks;
        while (*ticks - t < 18)
            ;
        return 0;
    }
    r.x.ax = 0x0003;
    int86(0x10, &r, &r);
    segread(&sr);
    {                                           /* (13h wants ES:BP: a REGPACK has BP) */
        union REGPACK rp;

        _fmemset(&rp, 0, sizeof rp);
        rp.w.ax = 0x1301, rp.h.bh = 0, rp.h.bl = 0x1E, rp.w.cx = sizeof hello - 1, rp.h.dh = 2, rp.h.dl = 5;
        rp.w.bp = FP_OFF(hello);
        rp.w.es = FP_SEG(hello);
        intr(0x10, &rp);
    }
    scr[(4 * 80 + 0) * 2] = 0xC9, scr[(4 * 80 + 0) * 2 + 1] = 0x0A;
    scr[(4 * 80 + 1) * 2] = 0xCD, scr[(4 * 80 + 1) * 2 + 1] = 0x0A;
    scr[(4 * 80 + 2) * 2] = 0xCD, scr[(4 * 80 + 2) * 2 + 1] = 0x0A;
    scr[(4 * 80 + 3) * 2] = 0xBB, scr[(4 * 80 + 3) * 2 + 1] = 0x0A;
    scr[(5 * 80 + 10) * 2] = 0x01, scr[(5 * 80 + 10) * 2 + 1] = 0x8C;
    at(7, 0);
    r.h.ah = 0x09, r.x.dx = FP_OFF(dos);
    sr.ds = FP_SEG(dos);
    intdosx(&r, &r, &sr);
    at(10, 0);
    tty("one");
    at(11, 0);
    tty("two");
    at(12, 0);
    tty("three");
    r.x.ax = 0x0601, r.h.bh = 0x07, r.x.cx = 10 << 8, r.x.dx = 12 << 8 | 79;     /* (rows 10-12 up one) */
    int86(0x10, &r, &r);
    at(20, 30);
    t = *ticks;
    while (*ticks - t < secs * 18)
        ;
    return 0;
}
