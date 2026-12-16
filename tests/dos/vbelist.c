/* VBELIST (DJGPP): the video BIOS's VESA modes as it describes them, read only (4F00h and 4F01h: no mode set,
 * nothing drawn), for the 24-bit desktop question (the owner, 2026-12-16: which cards' BIOSes offer 24 bits a
 * pixel). Under GLOS, 4F00h's list is the BIOS's with GLOS's own modes after it (160h and above, never 24-bit:
 * kernel/gfx/display.c), and 4F01h of a BIOS's mode is the BIOS's own answer.
 *
 *   VBELIST [all]
 *
 * One line for VBE's block, then one a graphics mode (all: text modes too), then the summary:
 *   VBELIST vbe=0200 oem="..." mem=4096K modes=34
 *   VBELIST mode=0112 640x480x24 model=6 attr=009b lfb=e0000000 pitch=1920 rgb=8:16,8:8,8:0
 *   VBELIST bpp24=3 640x480 800x600 1024x768 (lfb 3) bpp32=0 bpp16=5 bpp15=5 bpp8=4
 * Exit code 0, or 1 when VBE doesn't answer. */
#include <dpmi.h>
#include <go32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/farptr.h>
#include <sys/movedata.h>

static unsigned short rd16(const unsigned char *p) { return (unsigned short)(p[0] | p[1] << 8); }
static unsigned long rd32(const unsigned char *p)
{
    return p[0] | (unsigned long)p[1] << 8 | (unsigned long)p[2] << 16 | (unsigned long)p[3] << 24;
}

/* A real-mode far pointer's string, at most n characters. */
static void far_str(unsigned long fp, char *out, int n)
{
    unsigned long lin = ((fp >> 16) << 4) + (fp & 0xFFFF);
    int i;
    for (i = 0; i < n - 1; i++) {
        char c = (char)_farpeekb(_dos_ds, lin + (unsigned long)i);
        if (!c)
            break;
        out[i] = c >= 0x20 && c < 0x7F && c != '"' ? c : '.';
    }
    out[i] = 0;
}

int main(int argc, char **argv)
{
    __dpmi_regs r;
    unsigned char vib[512], mi[256];
    unsigned short list[256];
    unsigned long p;
    int n = 0, i, all = argc > 1 && !strcmp(argv[1], "all");
    int c24 = 0, c32 = 0, c16 = 0, c15 = 0, c8 = 0, lfb24 = 0;
    char oem[64], s24[400];

    memset(vib, 0, sizeof vib);
    memcpy(vib, "VBE2", 4);
    dosmemput(vib, sizeof vib, __tb);
    memset(&r, 0, sizeof r);
    r.x.ax = 0x4F00;
    r.x.es = (unsigned short)(__tb >> 4), r.x.di = (unsigned short)(__tb & 15);
    __dpmi_int(0x10, &r);
    if (r.x.ax != 0x004F) {
        printf("VBELIST error=4f00 ax=%04x\n", r.x.ax);
        return 1;
    }
    dosmemget(__tb, sizeof vib, vib);
    far_str(rd32(vib + 6), oem, sizeof oem);
    for (p = ((rd32(vib + 14) >> 16) << 4) + (rd32(vib + 14) & 0xFFFF); n < 256; p += 2) {
        list[n] = _farpeekw(_dos_ds, p);
        if (list[n] == 0xFFFF)
            break;
        n++;
    }
    printf("VBELIST vbe=%04x oem=\"%s\" mem=%uK modes=%d\n", rd16(vib + 4), oem, rd16(vib + 18) * 64u, n);
    s24[0] = 0;
    for (i = 0; i < n; i++) {
        unsigned attr, w, h, bpp, model;
        memset(mi, 0, sizeof mi);
        dosmemput(mi, sizeof mi, __tb);
        memset(&r, 0, sizeof r);
        r.x.ax = 0x4F01;
        r.x.cx = list[i];
        r.x.es = (unsigned short)(__tb >> 4), r.x.di = (unsigned short)(__tb & 15);
        __dpmi_int(0x10, &r);
        if (r.x.ax != 0x004F) {
            printf("VBELIST mode=%04x error=4f01 ax=%04x\n", list[i], r.x.ax);
            continue;
        }
        dosmemget(__tb, sizeof mi, mi);
        attr = rd16(mi), w = rd16(mi + 0x12), h = rd16(mi + 0x14), bpp = mi[0x19], model = mi[0x1B];
        if (!(attr & 0x10) && !all)
            continue;                           /* (a text mode) */
        printf("VBELIST mode=%04x %ux%ux%u model=%u attr=%04x lfb=%08lx pitch=%u rgb=%u:%u,%u:%u,%u:%u\n", list[i],
               w, h, bpp, model, attr, rd32(mi + 0x28), rd16(mi + 0x10), mi[0x1F], mi[0x20], mi[0x21], mi[0x22],
               mi[0x23], mi[0x24]);
        if (!(attr & 0x10))
            continue;
        if (bpp == 24) {
            c24++;
            lfb24 += (attr & 0x80) != 0;
            if (strlen(s24) < sizeof s24 - 16)
                sprintf(s24 + strlen(s24), " %ux%u", w, h);
        } else if (bpp == 32)
            c32++;
        else if (bpp == 16)
            c16++;
        else if (bpp == 15)
            c15++;
        else if (bpp == 8)
            c8++;
    }
    printf("VBELIST bpp24=%d%s (lfb %d) bpp32=%d bpp16=%d bpp15=%d bpp8=%d\n", c24, s24, lfb24, c32, c16, c15, c8);
    return 0;
}
