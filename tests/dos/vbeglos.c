/* VBEGLOS (DJGPP): GLOS's own modes in a DPMI program's VBE (display modes M7; kernel/gfx/display.c display_vbe).
 *
 *   VBEGLOS W H BITS [SECONDS]
 *
 * The mode of that size and depth found in 4F00h's list as a game finds one (each number described by 4F01h, a
 * linear framebuffer wanted), set by 4F02h with its linear framebuffer, mapped by DPMI 0800h and drawn: the left
 * half red, the right half blue, a white frame. Then 4F03h (the mode), 4F06h (the row), 4F07h (the display one
 * row down and back, each read again), SECONDS (5 unless said) for a picture of it, and text mode again. A line a
 * step, flushed:
 *   VBEGLOS list n=… glos=…           the list's numbers, and how many are 160h or above
 *   VBEGLOS mode=… WxHxB pitch=… attr=… lfb=… pages=…
 *   VBEGLOS set ax=004f current=… row=… pixels=… lines=…
 *   VBEGLOS start y=1 got=1 back=0
 *   VBEGLOS drawn
 *   VBEGLOS done
 * Exit code 0, or 1 at the first failure (said: VBEGLOS error=…). */
#include <dpmi.h>
#include <go32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/farptr.h>
#include <sys/movedata.h>
#include <unistd.h>

static unsigned short rd16(const unsigned char *p) { return (unsigned short)(p[0] | p[1] << 8); }
static unsigned long rd32(const unsigned char *p) { return rd16(p) | (unsigned long)rd16(p + 2) << 16; }

static int fail(const char *what, unsigned ax)
{
    printf("VBEGLOS error=%s ax=%04x\n", what, ax);
    return 1;
}

static void text_mode(void)
{
    __dpmi_regs r;
    memset(&r, 0, sizeof r);
    r.x.ax = 0x0003;
    __dpmi_int(0x10, &r);
}

int main(int argc, char **argv)
{
    unsigned w, h, bits, secs, n = 0, glos = 0, i, mode = 0, pitch = 0, x, y;
    unsigned short list[256];
    unsigned char vib[512], info[256];
    unsigned long lfb = 0, red, blue, white;
    __dpmi_regs r;
    __dpmi_meminfo mi;
    int sel;

    if (argc < 4) {
        printf("VBEGLOS W H BITS [SECONDS]\n");
        return 1;
    }
    w = (unsigned)atoi(argv[1]), h = (unsigned)atoi(argv[2]), bits = (unsigned)atoi(argv[3]);
    secs = argc > 4 ? (unsigned)atoi(argv[4]) : 5;

    memset(vib, 0, sizeof vib);                 /* 4F00h: VBE 2.0's block, its list */
    memcpy(vib, "VBE2", 4);
    dosmemput(vib, sizeof vib, __tb);
    memset(&r, 0, sizeof r);
    r.x.ax = 0x4F00;
    r.x.es = (unsigned short)(__tb >> 4);
    r.x.di = (unsigned short)(__tb & 15);
    __dpmi_int(0x10, &r);
    if (r.x.ax != 0x004F)
        return fail("info", r.x.ax);
    dosmemget(__tb, sizeof vib, vib);
    {
        unsigned long p = (unsigned long)rd16(vib + 0x10) * 16 + rd16(vib + 0x0E);
        for (n = 0; n < 255; n++, p += 2) {
            list[n] = _farpeekw(_dos_ds, p);
            if (list[n] == 0xFFFF)
                break;
            if ((list[n] & 0x1FF) >= 0x160)
                glos++;
        }
    }
    printf("VBEGLOS list n=%u glos=%u\n", n, glos);
    fflush(stdout);

    for (i = 0; i < n && !mode; i++) {          /* 4F01h each: the size and depth, a linear framebuffer */
        memset(&r, 0, sizeof r);
        r.x.ax = 0x4F01;
        r.x.cx = list[i];
        r.x.es = (unsigned short)(__tb >> 4);
        r.x.di = (unsigned short)(__tb & 15);
        __dpmi_int(0x10, &r);
        if (r.x.ax != 0x004F)
            continue;
        dosmemget(__tb, sizeof info, info);
        if (rd16(info + 0x12) == w && rd16(info + 0x14) == h && info[0x19] == bits && (rd16(info) & 0x80)
            && rd32(info + 0x28)) {
            mode = list[i];
            pitch = rd16(info + 0x32) ? rd16(info + 0x32) : rd16(info + 0x10);
            lfb = rd32(info + 0x28);
            printf("VBEGLOS mode=%x %ux%ux%u pitch=%u attr=%04x lfb=%08lx pages=%u\n", mode, w, h, bits, pitch,
                   rd16(info), lfb, info[0x1D]);
        }
    }
    if (!mode) {
        printf("VBEGLOS error=no-mode want=%ux%ux%u\n", w, h, bits);
        return 1;
    }
    fflush(stdout);

    memset(&r, 0, sizeof r);                    /* 4F02h with its linear framebuffer */
    r.x.ax = 0x4F02;
    r.x.bx = (unsigned short)(mode | 0x4000);
    __dpmi_int(0x10, &r);
    if (r.x.ax != 0x004F) {
        text_mode();
        return fail("set", r.x.ax);
    }
    {
        unsigned cur, row, px, lines;
        memset(&r, 0, sizeof r);
        r.x.ax = 0x4F03;
        __dpmi_int(0x10, &r);
        cur = r.x.ax == 0x004F ? r.x.bx : 0xFFFF;
        memset(&r, 0, sizeof r);
        r.x.ax = 0x4F06;
        r.x.bx = 0x0001;
        __dpmi_int(0x10, &r);
        row = r.x.bx, px = r.x.cx, lines = r.x.dx;
        mi.address = lfb;
        mi.size = ((unsigned long)pitch * h * 2 + 0xFFF) & ~0xFFFUL;     /* (whole pages: a limit over 1 MB is) */
        if (__dpmi_physical_address_mapping(&mi) != 0 || (sel = __dpmi_allocate_ldt_descriptors(1)) < 0) {
            text_mode();
            return fail("map", 0);
        }
        if (__dpmi_set_segment_base_address(sel, mi.address) != 0 || __dpmi_set_segment_limit(sel, mi.size - 1) != 0) {
            text_mode();
            return fail("selector", 0);
        }
        red = bits == 8 ? 4 : bits == 16 ? 0xF800 : 0xFF0000;
        blue = bits == 8 ? 1 : bits == 16 ? 0x001F : 0x0000FF;
        white = bits == 8 ? 15 : bits == 16 ? 0xFFFF : 0xFFFFFF;
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                unsigned long c = (x == 0 || y == 0 || x == w - 1 || y == h - 1) ? white : x < w / 2 ? red : blue;
                unsigned long at = (unsigned long)y * pitch + x * (bits / 8);
                if (bits == 8)
                    _farpokeb(sel, at, (unsigned char)c);
                else if (bits == 16)
                    _farpokew(sel, at, (unsigned short)c);
                else
                    _farpokel(sel, at, c);
            }
        printf("VBEGLOS set ax=004f current=%x row=%u pixels=%u lines=%u\n", cur, row, px, lines);
        fflush(stdout);
    }
    {
        unsigned got, back;
        memset(&r, 0, sizeof r);                /* 4F07h: a row down, read back; then home */
        r.x.ax = 0x4F07;
        r.x.bx = 0x0000;
        r.x.dx = 1;
        __dpmi_int(0x10, &r);
        memset(&r, 0, sizeof r);
        r.x.ax = 0x4F07;
        r.x.bx = 0x0001;
        __dpmi_int(0x10, &r);
        got = r.x.dx;
        memset(&r, 0, sizeof r);
        r.x.ax = 0x4F07;
        r.x.bx = 0x0080;
        __dpmi_int(0x10, &r);
        memset(&r, 0, sizeof r);
        r.x.ax = 0x4F07;
        r.x.bx = 0x0001;
        __dpmi_int(0x10, &r);
        back = r.x.dx;
        printf("VBEGLOS start y=1 got=%u back=%u\n", got, back);
    }
    printf("VBEGLOS drawn\n");
    fflush(stdout);
    sleep(secs);
    __dpmi_free_ldt_descriptor(sel);
    __dpmi_free_physical_address_mapping(&mi);
    text_mode();
    printf("VBEGLOS done\n");
    return 0;
}
