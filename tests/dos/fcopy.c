/* FCOPY (N6g.2, 2026-12-07): a file copied through DOS's own calls, for loopa's ndos drives case, whose program
 * runs in a native machine: its DOS's floppy, CD and USB drives.
 *     FCOPY SRC DST
 *     FCOPY bytes=N sum=XXXXXXXX        (the bytes copied and their sum, each byte times its place + 1)
 * Exit code 0, or 1 with "FCOPY failed AT ERR" (AT: open, create, read, write, close; ERR DOS's error).
 * Open Watcom, real mode: 3Dh to open, 3Ch to create, 3Fh and 40h in 4 KB pieces, 3Eh to close. */
#include <dos.h>
#include <stdio.h>

static char buf[4096];

static int fail(const char *at, unsigned err)
{
    printf("FCOPY failed %s %u\n", at, err);
    return 1;
}

int main(int argc, char **argv)
{
    int in, out;
    unsigned got, put, e, k;
    unsigned long bytes = 0, sum = 0;

    if (argc < 3) {
        puts("FCOPY SRC DST");
        return 2;
    }
    if ((e = _dos_open(argv[1], 0, &in)) != 0)
        return fail("open", e);
    if ((e = _dos_creat(argv[2], _A_NORMAL, &out)) != 0)
        return fail("create", e);
    for (;;) {
        if ((e = _dos_read(in, buf, sizeof buf, &got)) != 0)
            return fail("read", e);
        if (!got)
            break;
        for (k = 0; k < got; k++)
            sum += (unsigned long)(unsigned char)buf[k] * (bytes + k + 1);
        if ((e = _dos_write(out, buf, got, &put)) != 0 || put != got)
            return fail("write", e ? e : 0xFFFF);
        bytes += got;
    }
    if ((e = _dos_close(in)) != 0 || (e = _dos_close(out)) != 0)
        return fail("close", e);
    printf("FCOPY bytes=%lu sum=%08lX\n", bytes, sum);
    return 0;
}
