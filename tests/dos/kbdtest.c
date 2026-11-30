/* KBDTEST: a program's own keyboard handler (docs/v1/native-dos.md, N6b): it hooks INT 09h, takes each byte from
 * port 60h as a game's handler does, and chains to the BIOS's (GLOS's own in a native machine), then reads a line
 * through INT 16h up to Enter. Two of it at once, each in a machine of its own, each gets its own keys.
 *     KBDTEST          "KBDTEST line=TEXT scans=1E 9E ..."   (the bytes its handler saw, the line INT 16h gave)
 * After Enter it waits half a second (the BIOS's ticks) for the last bytes. Open Watcom, real mode. */
#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <string.h>

static volatile unsigned char seen[96];
static volatile unsigned nseen;
static void (__interrupt __far *old9)(void);

static void __interrupt __far isr(void)
{
    unsigned char b = (unsigned char)inp(0x60);

    if (nseen < sizeof seen)
        seen[nseen++] = b;
    _chain_intr(old9);
}

static unsigned long bios_ticks(void) { return *(volatile unsigned long __far *)MK_FP(0x40, 0x6C); }

int main(void)
{
    char line[64], out[400];
    unsigned n = 0, k;
    unsigned long t;
    union REGS r;

    old9 = _dos_getvect(9);
    _dos_setvect(9, isr);
    for (;;) {
        r.h.ah = 0;
        int86(0x16, &r, &r);
        if (r.h.al == '\r')
            break;
        if (n < sizeof line - 1)
            line[n++] = (char)r.h.al;
    }
    line[n] = 0;
    t = bios_ticks();
    while (bios_ticks() - t < 9)
        ;
    _dos_setvect(9, old9);
    sprintf(out, "KBDTEST line=%s scans=", line);
    for (k = 0; k < nseen; k++)
        sprintf(out + strlen(out), k ? " %02X" : "%02X", seen[k]);
    printf("%s\r\n", out);
    return 0;
}
