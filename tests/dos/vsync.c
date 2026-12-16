/* VSYNC: the VGA's status port polled as DOS games wait for the vertical retrace (DOS-GL's V4 report, 2026-12-16:
 * a full-screen machine trapped every read of 3DAh, and on the 486 its polls missed the 64 us retrace). For N seconds
 * (the BIOS's ticks; 3 if none given) it reads 3DAh as fast as it can, counting the reads and the retraces begun
 * (bit 3 going from 0 to 1), then writes
 *     HX-VSYNC reads=R retraces=V ticks=T
 * to VSYNC.TXT in the folder it runs in, and ends with 0 (1 if the file couldn't be written).
 *     VSYNC [N]
 * Open Watcom, real mode. */
#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    volatile unsigned long far *ticks = (volatile unsigned long far *)MK_FP(0x40, 0x6C);
    unsigned long secs = argc > 1 ? strtoul(argv[1], 0, 10) : 3, want, t0, reads = 0, retraces = 0;
    unsigned char was = 0, now;
    FILE *f;

    if (!secs || secs > 60)
        secs = 3;
    want = secs * 182 / 10;
    t0 = *ticks;
    while (*ticks - t0 < want) {
        now = (unsigned char)inp(0x3DA);
        reads++;
        if ((now & 8) && !(was & 8))
            retraces++;
        was = now;
    }
    if (!(f = fopen("VSYNC.TXT", "w")))
        return 1;
    fprintf(f, "HX-VSYNC reads=%lu retraces=%lu ticks=%lu\n", reads, retraces, *ticks - t0);
    fclose(f);
    return 0;
}
