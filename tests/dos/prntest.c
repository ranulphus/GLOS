/* PRNTEST (2026-12-11, GLOS's printing: kernel/drv/lpt.c): a DOS program printing, as old ones do.
 *
 *   PRNTEST INT17 TEXT     the BIOS's way: INT 17h 01h (the printer started), then each byte of TEXT and a CR LF
 *                          by 00h on LPT1; "PRNTEST int17 sent=N status=XX" (AH after the last; 01h a time-out)
 *   PRNTEST STATUS         INT 17h 02h: "PRNTEST status=XX"
 *   PRNTEST FEED           a form feed by INT 17h 00h (the page ends): "PRNTEST feed status=XX"
 *   PRNTEST SLOW TEXT      as INT17, a byte every half second (a program printing for a while: another's writes are
 *                          refused meanwhile): "PRNTEST slow sent=N status=XX"
 *   PRNTEST DOS DEV TEXT   DOS's way: DEV (PRN, LPT1, LPT2) opened by 3Dh, TEXT and a CR LF written by 40h, closed;
 *                          "PRNTEST dos DEV wrote=N err=XX ext=XX" (err 0 if it went; ext: 59h's after a failure)
 *
 * The exit code is 0 when every byte went, else 1. */
#include <dos.h>
#include <stdio.h>
#include <string.h>

static unsigned long ticks(void) { return *(volatile unsigned long __far *)MK_FP(0x40, 0x6C); }

static unsigned char int17(unsigned char ah, unsigned char al)
{
    union REGS r;
    r.h.ah = ah, r.h.al = al;
    r.x.dx = 0;
    int86(0x17, &r, &r);
    return r.h.ah;
}

int main(int argc, char **argv)
{
    union REGS r;
    struct SREGS s;
    char text[200];
    unsigned i, n, sent = 0;
    unsigned char st = 0;
    if (argc >= 3 && !stricmp(argv[1], "INT17")) {
        snprintf(text, sizeof text, "%s\r\n", argv[2]);
        int17(0x01, 0);
        for (i = 0, n = (unsigned)strlen(text); i < n; i++) {
            st = int17(0x00, (unsigned char)text[i]);
            if (st & 0x29)                      /* (a time-out, an I/O error, no paper) */
                break;
            sent++;
        }
        printf("PRNTEST int17 sent=%u status=%02X\n", sent, st);
        return sent == n ? 0 : 1;
    }
    if (argc >= 3 && !stricmp(argv[1], "SLOW")) {
        snprintf(text, sizeof text, "%s\r\n", argv[2]);
        for (i = 0, n = (unsigned)strlen(text); i < n; i++) {
            unsigned long t0 = ticks();
            st = int17(0x00, (unsigned char)text[i]);
            if (st & 0x29)
                break;
            sent++;
            while (ticks() - t0 < 9)            /* (half a second: 9 of the BIOS's 18.2 a second) */
                ;
        }
        printf("PRNTEST slow sent=%u status=%02X\n", sent, st);
        return sent == n ? 0 : 1;
    }
    if (argc >= 2 && !stricmp(argv[1], "FEED")) {
        st = int17(0x00, 0x0C);
        printf("PRNTEST feed status=%02X\n", st);
        return (st & 0x29) != 0;
    }
    if (argc >= 2 && !stricmp(argv[1], "STATUS")) {
        printf("PRNTEST status=%02X\n", int17(0x02, 0));
        return 0;
    }
    if (argc >= 4 && !stricmp(argv[1], "DOS")) {
        unsigned h, err = 0, ext = 0, wrote = 0;
        snprintf(text, sizeof text, "%s\r\n", argv[3]);
        segread(&s);
        r.x.ax = 0x3D01;                        /* open, to write */
        r.x.dx = (unsigned)argv[2];
        intdosx(&r, &r, &s);
        if (r.x.cflag) {
            printf("PRNTEST dos %s wrote=0 err=%02X ext=00\n", argv[2], r.x.ax);
            return 1;
        }
        h = r.x.ax;
        r.h.ah = 0x40;
        r.x.bx = h, r.x.cx = (unsigned)strlen(text), r.x.dx = (unsigned)text;
        intdosx(&r, &r, &s);
        if (r.x.cflag) {
            err = r.x.ax;
            r.h.ah = 0x59;
            r.x.bx = 0;
            intdosx(&r, &r, &s);
            ext = r.x.ax;
        } else {
            wrote = r.x.ax;
        }
        r.h.ah = 0x3E;
        r.x.bx = h;
        intdosx(&r, &r, &s);
        printf("PRNTEST dos %s wrote=%u err=%02X ext=%02X\n", argv[2], wrote, err, ext);
        return err || wrote != strlen(text);
    }
    printf("PRNTEST INT17 TEXT | STATUS | DOS DEV TEXT\n");
    return 2;
}
