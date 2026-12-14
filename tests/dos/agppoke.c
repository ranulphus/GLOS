/* AGPPOKE (W1b, 2026-12-14: tests/loopa/jobs.py agpsys_case): the host bridge's AGP command (0:0.0, its AGP
 * capability's dword at +8), written by CF8h/CFCh as DOS-GL's agp_enable writes it.
 *     AGPPOKE read          the command as it reads
 *     AGPPOKE on            301h (AGP on, 1x) written and read back; left on at the exit (a crash's leaving)
 *     AGPPOKE off           0 written
 *     AGPPOKE hold SECS     mode 12h first (a machine takes the screen: only a full-screen machine is lent AGP), on,
 *                           SECS of the BIOS's clock (default 20), off, mode 3
 * A line each to COM1 and stdout: "HX-AGPPOKE <what> cap=CC before=XXXXXXXX after=XXXXXXXX" (cap=00: no AGP; the
 * rest not done). Open Watcom, real mode, 386 instructions for the 32-bit ports. */
#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern unsigned long in32(unsigned short port);
#pragma aux in32 = \
    "in eax, dx" \
    "mov edx, eax" \
    "shr edx, 16" \
    parm [dx] value [dx ax] modify [ax dx];

extern void out32(unsigned short port, unsigned short hi, unsigned short lo);
#pragma aux out32 = \
    "mov ax, cx" \
    "shl eax, 16" \
    "mov ax, bx" \
    "out dx, eax" \
    parm [dx] [cx] [bx] modify [ax];

static void at(unsigned reg)
{
    unsigned long a = 0x80000000UL | reg;               /* (bus 0, device 0, function 0) */
    out32(0xCF8, (unsigned short)(a >> 16), (unsigned short)a);
}

static unsigned long rd(unsigned reg)
{
    at(reg);
    return in32(0xCFC);
}

static void wr(unsigned reg, unsigned long v)
{
    at(reg);
    out32(0xCFC, (unsigned short)(v >> 16), (unsigned short)v);
}

static unsigned agp_cap(void)
{
    unsigned cap, k;
    if (!((rd(0x04) >> 16) & 0x10))
        return 0;
    cap = (unsigned)rd(0x34) & 0xFC;
    for (k = 0; k < 16 && cap; k++) {
        unsigned long v = rd(cap);
        if ((v & 0xFF) == 2)
            return cap;
        cap = (unsigned)(v >> 8) & 0xFC;
    }
    return 0;
}

static void ser(const char *s)
{
    for (; *s; s++) {
        unsigned n = 0;
        while (!(inp(0x3FD) & 0x20) && ++n < 60000u) ;
        outp(0x3F8, *s);
    }
}

static void say(const char *what, unsigned cap, unsigned long before, unsigned long after)
{
    char m[96];
    sprintf(m, "HX-AGPPOKE %s cap=%02x before=%08lx after=%08lx\r\n", what, cap, before, after);
    ser(m);
    fputs(m, stdout);
}

static void mode(unsigned char md)
{
    union REGS r;
    r.h.ah = 0;
    r.h.al = md;
    int86(0x10, &r, &r);
}

int main(int argc, char **argv)
{
    const char *what = argc > 1 ? argv[1] : "read";
    unsigned cap = agp_cap();
    unsigned long before, t0, want;
    volatile unsigned long __far *ticks = (volatile unsigned long __far *)MK_FP(0x40, 0x6C);

    if (!cap) {
        say(what, 0, 0, 0);
        return 1;
    }
    before = rd(cap + 8);
    if (!strcmp(what, "on"))
        wr(cap + 8, 0x301);
    else if (!strcmp(what, "off"))
        wr(cap + 8, 0);
    else if (!strcmp(what, "hold")) {
        mode(0x12);
        wr(cap + 8, 0x301);
        say("held", cap, before, rd(cap + 8));          /* (to COM1 at once: the case waits for it) */
        want = (unsigned long)(argc > 2 ? atoi(argv[2]) : 20) * 182 / 10;
        t0 = *ticks;
        while (*ticks - t0 < want)
            ;
        wr(cap + 8, 0);
        mode(3);
    }
    say(what, cap, before, rd(cap + 8));
    return 0;
}
