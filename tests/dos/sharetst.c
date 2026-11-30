/* SHARETST: DOS's sharing modes and 5Ch's regions between programs running at once (docs/v1/native-dos.md, N6a):
 * two of it, each in a native machine of its own on the same volume, see each other's opens and regions as SHARE
 * has them.
 *     SHARETST HOLD file seconds   the file made (16 bytes), opened read-write denying others writing, its bytes 0-7
 *                                  locked; "SHARETST HOLD ready", then held for the seconds; "SHARETST HOLD done"
 *     SHARETST TRY file            "SHARETST TRY write=XX read=XX locked=XX free=XX": DOS's errors (00: none) for an
 *                                  open of the file for writing, one for reading, and a read there of byte 0 (in
 *                                  the region) and of byte 8 (past it); all four DENY NONE
 *     SHARETST SPIN                a line every second ("SHARETST SPIN n") until it is ended
 * Each call is the program's own INT 21h (intdosx), so the errors are DOS's, not the C library's. Open Watcom, real
 * mode. */
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static unsigned dos(unsigned ax, unsigned bx, unsigned cx, unsigned dx, const void *ds_dx, unsigned *ax_out)
{
    union REGS r;
    struct SREGS sr;

    segread(&sr);
    r.x.ax = ax, r.x.bx = bx, r.x.cx = cx, r.x.dx = ds_dx ? FP_OFF(ds_dx) : dx;
    if (ds_dx)
        sr.ds = FP_SEG(ds_dx);
    intdosx(&r, &r, &sr);
    if (ax_out)
        *ax_out = r.x.ax;
    return r.x.cflag ? r.x.ax : 0;
}

static void say(const char *s)
{
    fputs(s, stdout);
    fflush(stdout);
}

static int hold(const char *file, unsigned seconds)
{
    static const char data[16] = "0123456789ABCDEF";
    unsigned h, e, n;
    time_t end;
    char line[80];

    if ((e = dos(0x3C00, 0, 0x20, 0, file, &h)) != 0 || (e = dos(0x4000, h, 16, 0, data, &n)) != 0
        || (e = dos(0x3E00, h, 0, 0, 0, 0)) != 0) {
        sprintf(line, "SHARETST HOLD make=%02X\r\n", e);
        say(line);
        return 1;
    }
    if ((e = dos(0x3D22, 0, 0, 0, file, &h)) != 0) {    /* (read-write, deny write) */
        sprintf(line, "SHARETST HOLD open=%02X\r\n", e);
        say(line);
        return 1;
    }
    {                                           /* (5Ch: CX:DX offset 0, SI:DI length 8) */
        union REGS r;

        r.x.ax = 0x5C00, r.x.bx = h, r.x.cx = 0, r.x.dx = 0, r.x.si = 0, r.x.di = 8;
        intdos(&r, &r);
        if (r.x.cflag) {
            sprintf(line, "SHARETST HOLD lock=%02X\r\n", r.x.ax);
            say(line);
            return 1;
        }
    }
    say("SHARETST HOLD ready\r\n");
    end = time(NULL) + seconds;
    while (time(NULL) < end)
        ;
    dos(0x3E00, h, 0, 0, 0, 0);                 /* (its region goes with its handle) */
    say("SHARETST HOLD done\r\n");
    return 0;
}

static int try_it(const char *file)
{
    unsigned h, w, rd, at0 = 0xFF, at8 = 0xFF, n, pos;
    char b[4], line[96];

    w = dos(0x3D41, 0, 0, 0, file, &h);         /* (write, deny none) */
    if (!w)
        dos(0x3E00, h, 0, 0, 0, 0);
    rd = dos(0x3D40, 0, 0, 0, file, &h);        /* (read, deny none) */
    if (!rd) {
        at0 = dos(0x3F00, h, 1, 0, b, &n);
        dos(0x4200, h, 0, 8, 0, &pos);          /* (CX:DX 8) */
        at8 = dos(0x3F00, h, 1, 0, b, &n);
        dos(0x3E00, h, 0, 0, 0, 0);
    }
    sprintf(line, "SHARETST TRY write=%02X read=%02X locked=%02X free=%02X\r\n", w, rd, at0, at8);
    say(line);
    return 0;
}

static int spin(void)
{
    unsigned long k = 0;
    time_t t = time(NULL);
    char line[40];

    for (;;) {
        if (time(NULL) != t) {
            t = time(NULL);
            sprintf(line, "SHARETST SPIN %lu\r\n", ++k);
            say(line);
        }
    }
}

int main(int argc, char **argv)
{
    if (argc >= 4 && !strcmp(argv[1], "HOLD"))
        return hold(argv[2], (unsigned)atoi(argv[3]));
    if (argc >= 3 && !strcmp(argv[1], "TRY"))
        return try_it(argv[2]);
    if (argc >= 2 && !strcmp(argv[1], "SPIN"))
        return spin();
    say("SHARETST HOLD file seconds | TRY file | SPIN\r\n");
    return 2;
}
