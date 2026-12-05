/* HOLDOPEN (U7, 2026-12-05): a file held open for a while, so that UNMOUNT and EJECT can be seen refusing its drive.
 *     HOLDOPEN FILE SECONDS
 *     HX-HOLDOPEN open FILE        (on COM1, as soon as it is open)
 *     HX-HOLDOPEN closed           (after SECONDS)
 * Open Watcom, real mode: DOS 3Dh to open, the BIOS's tick count to wait, 3Eh to close. */
#include <conio.h>
#include <dos.h>
#include <stdio.h>
#include <stdlib.h>

static void ser(const char *s)
{
    for (; *s; s++) {
        unsigned n = 0;
        while (!(inp(0x3FD) & 0x20) && ++n < 60000u)
            ;
        outp(0x3F8, *s);
    }
}

int main(int argc, char **argv)
{
    int h;
    unsigned long start, want;
    volatile unsigned long far *ticks = (volatile unsigned long far *)MK_FP(0x40, 0x6C);
    char out[160];

    if (argc < 3) {
        puts("HOLDOPEN FILE SECONDS");
        return 2;
    }
    if (_dos_open(argv[1], 0, &h) != 0) {
        printf("HX-HOLDOPEN cannot open %s\n", argv[1]);
        return 1;
    }
    sprintf(out, "HX-HOLDOPEN open %s\r\n", argv[1]);
    ser(out);
    fputs(out, stdout);
    want = (unsigned long)atoi(argv[2]) * 182UL / 10UL;
    start = *ticks;
    while (*ticks - start < want)
        ;
    _dos_close(h);
    ser("HX-HOLDOPEN closed\r\n");
    puts("HX-HOLDOPEN closed");
    return 0;
}
