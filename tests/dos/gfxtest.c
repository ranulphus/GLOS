/* GFXTEST: a machine's graphics as DOS programs draw them (docs/v1/native-dos.md, N6e), a known picture in each of
 * the modes a native machine shows in a window, held for some seconds, then text again.
 *     GFXTEST 13 [secs]   mode 13h; DAC entry 1 red by the ports (3C8h, 3C9h), 2 green by INT 10h 1010h; pixel
 *                         (x, y) = (x + 3y) & FFh in A0000h, then (5, 5) = 1 by INT 10h 0Ch
 *     GFXTEST 4 [secs]    mode 4; palette 0 and a blue background by INT 10h 0Bh; B8000h's byte i = 13i & FFh
 *     GFXTEST 6 [secs]    mode 6; B8000h's byte i = 13i & FFh
 *     GFXTEST h [secs]    Hercules' graphics by its ports (3BFh 1, 3B8h 0Ah); B0000h's byte i = 7i & FFh
 *     GFXTEST 12 [secs]   mode 12h (a mode not windowed: the machine takes the PC's card, N6f): plane p's byte i
 *                         = (i (2p + 3) + 7p) & FFh, written through the sequencer's map mask
 *     GFXTEST x [secs]    unchained 256 colours (13h, then chain-4 and the CRTC's dword mode off: "mode Y"): pixel
 *                         (x, y) = (x + 3y) & FFh, plane x & 3, offset 80y + x / 4
 *     GFXTEST k           full-screen keys and mouse (N6f): mode 12h; INT 33h reset; three keys read by INT 16h
 *                         00h; the mouse's place and buttons (INT 33h 03h); then text: "GFXTEST keys=AAAA BBBB CCCC
 *                         shift=FF mouse=X,Y,B"
 *     GFXTEST v [secs]    VESA, banked (N6f.4): 4F00h ("VBE2": the signature, mode 101h listed), 4F01h for 101h
 *                         (its window's granularity and segment, the window function), 4F02h 101h (640 x 480 x 8);
 *                         pixel (x, y) = (x ^ y) & FFh, the window moved by INT 10h 4F05h for even banks and by the
 *                         window function (a far call: DX the place, BX 0) for odd ones; then text: "GFXTEST vesa
 *                         ver=V modes=N has101=1 gran=G seg=S fn=1"
 *     GFXTEST t           text in graphics as the BIOS draws it, checked by its own INT 10h 08h (so whatever the
 *                         card's 8x8 font): 13h's 09h, 0Eh's scroll, DOS's 02h; mode 4's XOR (twice: blank again)
 *                         and 06h; mode 6's 0Ah. "GFXTEST text fails=N" (each failure before it), ends with 0 or 1
 * Says "GFXTEST mode=M ready" before the mode is set and "GFXTEST end" once text is back; ends with 0. secs: 5.
 * Open Watcom, real mode. */
#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static char fail_text[8][48];
static unsigned fails;

static void fail(const char *what, unsigned got)
{
    if (fails < 8)
        sprintf(fail_text[fails], "GFXTEST text FAIL %s got=%04x", what, got);
    fails++;
}

static void at(unsigned x, unsigned y)
{
    union REGS r;

    r.h.ah = 0x02, r.h.bh = 0, r.h.dl = (unsigned char)x, r.h.dh = (unsigned char)y;
    int86(0x10, &r, &r);
}

static unsigned read_at(unsigned x, unsigned y)
{
    union REGS r;

    at(x, y);
    r.h.ah = 0x08, r.h.bh = 0;
    int86(0x10, &r, &r);
    return r.h.al;
}

static void put(unsigned ah, unsigned c, unsigned col, unsigned n)
{
    union REGS r;

    r.h.ah = (unsigned char)ah, r.h.al = (unsigned char)c, r.h.bh = 0, r.h.bl = (unsigned char)col, r.x.cx = n;
    int86(0x10, &r, &r);
}

/* 13h: 'A' by 09h in 14 at (0, 0): read back, its cell's pixels 14 or 0 (some 14), the next cell's 0; a line by
   0Eh at the bottom scrolls (row 0's 'A' gone, row 23's 'X'); DOS's 02h draws ('D' read back, its colour 7).
   Mode 4: 'B' XORed in colour 3 once (read back) and twice (blank: 0); 06h moves row 5's 'E' to row 4. Mode 6:
   'C' by 0Ah. */
static void text_checks(void)
{
    unsigned char far *a = (unsigned char far *)MK_FP(0xA000, 0);
    unsigned x, y, c, n14 = 0, other = 0, n7 = 0;
    union REGS r;

    mode(0x13);
    at(0, 0);
    put(0x09, 'A', 14, 1);
    if ((c = read_at(0, 0)) != 'A')
        fail("13h-09h-read", c);
    for (y = 0; y < 8; y++)
        for (x = 0; x < 16; x++)
            if (a[y * 320 + x] == 14 && x < 8)
                n14++;
            else if (a[y * 320 + x] != 0)
                other++;
    if (!n14 || other)
        fail("13h-09h-pixels", n14 << 8 | other);
    at(0, 24);
    put(0x0E, 'X', 2, 0), put(0x0E, '\r', 2, 0), put(0x0E, '\n', 2, 0);
    if ((c = read_at(0, 0)) != 0)
        fail("13h-0eh-scrolled", c);
    if ((c = read_at(0, 23)) != 'X')
        fail("13h-0eh-row23", c);
    at(5, 10);
    r.h.ah = 0x02, r.h.dl = 'D';
    int86(0x21, &r, &r);
    if ((c = read_at(5, 10)) != 'D')
        fail("13h-dos-read", c);
    for (y = 80; y < 88; y++)
        for (x = 40; x < 48; x++)
            if (a[y * 320 + x] == 7)
                n7++;
    if (!n7)
        fail("13h-dos-colour", 0);
    mode(4);
    at(3, 3);
    put(0x09, 'B', 0x83, 1);
    if ((c = read_at(3, 3)) != 'B')
        fail("4-xor-once", c);
    put(0x09, 'B', 0x83, 1);
    if ((c = read_at(3, 3)) != 0)
        fail("4-xor-twice", c);
    at(7, 5);
    put(0x09, 'E', 1, 1);
    r.x.ax = 0x0601, r.h.bh = 0, r.x.cx = 0, r.x.dx = 0x1827;
    int86(0x10, &r, &r);
    if ((c = read_at(7, 4)) != 'E' || (c = read_at(7, 5)) != 0)
        fail("4-06h-scroll", c);
    mode(6);
    at(70, 20);
    put(0x0A, 'C', 1, 1);
    if ((c = read_at(70, 20)) != 'C')
        fail("6-0ah-read", c);
}

int main(int argc, char **argv)
{
    unsigned secs = argc > 2 ? (unsigned)atoi(argv[2]) : 5, i, x, y;
    const char *md = argc > 1 ? argv[1] : "13";
    char m = strcmp(md, "13") == 0 ? '1' : strcmp(md, "12") == 0 ? 'p' : md[0];
    union REGS r;

    printf("GFXTEST mode=%s ready\n", argc > 1 ? argv[1] : "13");
    if (m == 'v' || m == 'V') {
        static unsigned char info[512], mi[256];
        unsigned char far *a;
        unsigned ver = 0, modes = 0, has101 = 0, gran = 0, wseg = 0, fn = 0, bank = 0xFFFF;
        unsigned short far *list;
        typedef void (__far *wfn_t)(unsigned ax, unsigned dx, unsigned bx);   /* (Watcom: AX, DX, BX) */
        wfn_t wf = 0;
        struct SREGS sr;
        unsigned long o, win;

        memcpy(info, "VBE2", 4);
        segread(&sr);
        r.x.ax = 0x4F00, r.x.di = FP_OFF(info), sr.es = FP_SEG(info);
        int86x(0x10, &r, &r, &sr);
        if (r.x.ax == 0x004F && !memcmp(info, "VESA", 4)) {
            ver = info[4] | info[5] << 8;
            list = (unsigned short far *)MK_FP(info[0x10] | info[0x11] << 8, info[0x0E] | info[0x0F] << 8);
            for (; modes < 200 && list[modes] != 0xFFFF; modes++)
                if (list[modes] == 0x101)
                    has101 = 1;
        }
        segread(&sr);
        r.x.ax = 0x4F01, r.x.cx = 0x101, r.x.di = FP_OFF(mi), sr.es = FP_SEG(mi);
        int86x(0x10, &r, &r, &sr);
        if (r.x.ax == 0x004F) {
            gran = mi[4] | mi[5] << 8, wseg = mi[8] | mi[9] << 8;
            if (mi[0x0C] | mi[0x0D] | mi[0x0E] | mi[0x0F]) {
                wf = (wfn_t)MK_FP(mi[0x0E] | mi[0x0F] << 8, mi[0x0C] | mi[0x0D] << 8);
                fn = 1;
            }
        }
        if (!has101 || !gran || !wseg) {
            printf("GFXTEST vesa ver=%04X modes=%u has101=%u gran=%u seg=%04X fn=%u unusable\n", ver, modes, has101,
                   gran, wseg, fn);
            return 1;
        }
        r.x.ax = 0x4F02, r.x.bx = 0x101;
        int86(0x10, &r, &r);
        a = (unsigned char far *)MK_FP(wseg, 0);
        for (y = 0; y < 480; y++)
            for (x = 0; x < 640; x++) {
                o = (unsigned long)y * 640 + x;
                win = o >> 16;                  /* (64 KB windows; granularity units) */
                if (win != bank) {
                    bank = (unsigned)win;
                    if ((bank & 1) && wf)
                        wf(0, (unsigned)(win * (64u / gran)), 0);
                    else {
                        r.x.ax = 0x4F05, r.x.bx = 0, r.x.dx = (unsigned)(win * (64u / gran));
                        int86(0x10, &r, &r);
                    }
                }
                a[(unsigned)(o & 0xFFFF)] = (unsigned char)(x ^ y);
            }
        wait_secs(secs);
        mode(3);
        printf("GFXTEST vesa ver=%04X modes=%u has101=%u gran=%u seg=%04X fn=%u\n", ver, modes, has101, gran, wseg, fn);
        printf("GFXTEST end\n");
        return 0;
    }
    if (m == 'k' || m == 'K') {
        unsigned k[3], shift, mx, my, mb;

        mode(0x12);
        r.x.ax = 0;
        int86(0x33, &r, &r);
        for (i = 0; i < 3; i++) {
            r.h.ah = 0;
            int86(0x16, &r, &r);
            k[i] = r.x.ax;
        }
        r.h.ah = 2;
        int86(0x16, &r, &r);
        shift = r.h.al;
        wait_secs(3);                           /* (the mouse's moves, after the keys) */
        r.x.ax = 3;
        int86(0x33, &r, &r);
        mx = r.x.cx, my = r.x.dx, mb = r.x.bx;
        mode(3);
        printf("GFXTEST keys=%04X %04X %04X shift=%02X mouse=%u,%u,%u\n", k[0], k[1], k[2], shift, mx, my, mb);
        printf("GFXTEST end\n");
        return 0;
    }
    if (m == 't' || m == 'T') {
        text_checks();
        mode(3);
        for (i = 0; i < fails && i < 8; i++)
            printf("%s\n", fail_text[i]);
        printf("GFXTEST text fails=%u\n", fails);
        printf("GFXTEST end\n");
        return fails != 0;
    }
    if (m == 'p') {
        unsigned char far *a = (unsigned char far *)MK_FP(0xA000, 0);
        unsigned p;

        mode(0x12);
        for (p = 0; p < 4; p++) {
            outp(0x3C4, 2), outp(0x3C5, 1 << p);        /* (the map mask: plane p alone) */
            for (i = 0; i < 38400u; i++)
                a[i] = (unsigned char)(i * (2 * p + 3) + 7 * p);
        }
        outp(0x3C4, 2), outp(0x3C5, 0x0F);
    } else if (m == 'x' || m == 'X') {
        unsigned char far *a = (unsigned char far *)MK_FP(0xA000, 0);

        mode(0x13);
        outp(0x3C4, 4), outp(0x3C5, 0x06);              /* (chain-4 off, odd/even off) */
        outp(0x3D4, 0x14), outp(0x3D5, 0x00);           /* (the CRTC's dword mode off) */
        outp(0x3D4, 0x17), outp(0x3D5, 0xE3);           /* (its byte mode on) */
        for (y = 0; y < 200; y++)
            for (x = 0; x < 320; x++) {
                outp(0x3C4, 2), outp(0x3C5, 1 << (x & 3));
                a[y * 80 + (x >> 2)] = (unsigned char)(x + 3 * y);
            }
    } else if (m == '1') {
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
