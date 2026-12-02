/* VESALFB: VESA by its linear frame buffer from a DPMI client in a native machine (docs/v1/native-dos.md, N6f.4):
 * 4F01h for mode 101h (its PhysBasePtr and pitch), 4F02h 4101h (the card's, full-screen), the buffer mapped by DPMI
 * 0800h and reached by a descriptor of its own; pixel (x, y) = (x ^ y) & FFh, held [secs] (5) of the BIOS's ticks;
 * then text. Says "VESALFB lfb=XXXXXXXX pitch=P mapped=1" and "VESALFB end"; ends with 1 if it can't (no LFB in
 * 101h, a mode set or 0800h refused). DJGPP. */
#include <dpmi.h>
#include <go32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/farptr.h>
#include <sys/movedata.h>

static void text_mode(void)
{
    __dpmi_regs r;

    memset(&r, 0, sizeof r);
    r.x.ax = 0x0003;
    __dpmi_int(0x10, &r);
}

int main(int argc, char **argv)
{
    unsigned secs = argc > 1 ? (unsigned)atoi(argv[1]) : 5, attr, pitch, x, y;
    unsigned long lfb, t0;
    unsigned char mi[256];
    __dpmi_regs r;
    __dpmi_meminfo mem;
    int sel;

    printf("VESALFB ready\n");
    memset(&r, 0, sizeof r);
    r.x.ax = 0x4F01, r.x.cx = 0x101, r.x.es = __tb >> 4, r.x.di = __tb & 15;
    __dpmi_int(0x10, &r);
    if (r.x.ax != 0x004F) {
        printf("VESALFB 4F01h ax=%04X\n", r.x.ax);
        return 1;
    }
    dosmemget(__tb, sizeof mi, mi);
    attr = mi[0] | mi[1] << 8, pitch = mi[0x10] | mi[0x11] << 8;
    lfb = mi[0x28] | (unsigned long)mi[0x29] << 8 | (unsigned long)mi[0x2A] << 16 | (unsigned long)mi[0x2B] << 24;
    if (!(attr & 0x80) || !lfb || !pitch) {
        printf("VESALFB no-lfb attr=%04X lfb=%08lX\n", attr, lfb);
        return 1;
    }
    memset(&r, 0, sizeof r);
    r.x.ax = 0x4F02, r.x.bx = 0x4101;
    __dpmi_int(0x10, &r);
    if (r.x.ax != 0x004F) {
        printf("VESALFB 4F02h ax=%04X\n", r.x.ax);
        return 1;
    }
    mem.address = lfb, mem.size = ((unsigned long)pitch * 480 + 4095) & ~4095UL;
    if (__dpmi_physical_address_mapping(&mem) != 0 || (sel = __dpmi_allocate_ldt_descriptors(1)) < 0) {
        text_mode();
        printf("VESALFB 0800h refused lfb=%08lX\n", lfb);
        return 1;
    }
    __dpmi_set_segment_base_address(sel, mem.address);
    __dpmi_set_segment_limit(sel, mem.size - 1);
    for (y = 0; y < 480; y++)
        for (x = 0; x < 640; x++)
            _farpokeb(sel, y * pitch + x, (unsigned char)(x ^ y));
    t0 = _farpeekl(_dos_ds, 0x46C);
    while (_farpeekl(_dos_ds, 0x46C) - t0 < (unsigned long)secs * 18)
        ;
    text_mode();
    printf("VESALFB lfb=%08lX pitch=%u mapped=1\n", lfb, pitch);
    printf("VESALFB end\n");
    return 0;
}
