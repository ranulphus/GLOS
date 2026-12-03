/* PCILIST (N6g.2: tests/loopa/jobs.py ndjob): the PC's PCI functions as a DOS program finds them, by CF8h/CFCh
 * (buses 0-3) and by the PCI BIOS (INT 1Ah B101h; B102h for each function found, which must give the same place;
 * B109h its vendor again). A line each, "PCILIST vvvv:dddd at bb:dd.f bios=ok" (or bios=bad), then
 * "PCILIST end n=N bad=B". Read only. Open Watcom, real mode, 386 instructions for the 32-bit ports.
 * PCILIST TIME: 20000 reads of 00:00.0's ID by CF8h/CFCh, "PCILIST time reads=20000 ms=M" (the BIOS's ticks):
 * what a trapped configuration access costs where it runs (#35: the G400 BIOS's VRAM clear by PCI config). */
#include <dos.h>
#include <stdio.h>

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

static unsigned long cfg(unsigned bus, unsigned dev, unsigned fn, unsigned reg)
{
    unsigned long a = 0x80000000UL | (unsigned long)bus << 16 | (unsigned long)dev << 11 | (unsigned long)fn << 8
                      | reg;

    out32(0xCF8, (unsigned short)(a >> 16), (unsigned short)a);
    return in32(0xCFC);
}

static unsigned long ticks(void)
{
    union REGS r;

    r.h.ah = 0;
    int86(0x1A, &r, &r);
    return (unsigned long)r.x.cx << 16 | r.x.dx;
}

int main(int argc, char **argv)
{
    union REGS r;
    unsigned bus, dev, fn, n = 0, bad = 0, nfn;
    unsigned long id;

    if (argc > 1 && (argv[1][0] == 't' || argv[1][0] == 'T')) {
        unsigned long t0, t1, k, sum = 0;

        for (t0 = ticks(); (t1 = ticks()) == t0;)
            ;                                           /* (from a tick's start) */
        for (k = 0; k < 20000UL; k++)
            sum += cfg(0, 0, 0, 0) & 1;
        t0 = ticks();
        printf("PCILIST time reads=20000 ms=%lu\n", (t0 - t1) * 10000UL / 182UL);
        return (int)(sum & 0);
    }
    r.x.ax = 0xB101;
    r.x.di = 0;
    int86(0x1A, &r, &r);
    if (r.x.cflag || r.h.ah) {
        printf("PCILIST bios none ah=%02x\n", r.h.ah);
        return 1;
    }
    printf("PCILIST bios ver=%04x\n", r.x.bx);
    for (bus = 0; bus < 4; bus++)
        for (dev = 0; dev < 32; dev++) {
            if ((cfg(bus, dev, 0, 0) & 0xFFFF) == 0xFFFF)
                continue;                               /* (no function 0, no device: PCI's rule) */
            nfn = (cfg(bus, dev, 0, 0x0C) >> 16 & 0x80) ? 8 : 1;     /* (a multi-function device's header) */
            for (fn = 0; fn < nfn; fn++) {
                unsigned ok, k;

                id = cfg(bus, dev, fn, 0);
                if ((id & 0xFFFF) == 0xFFFF)
                    continue;
                if (fn && id == cfg(bus, dev, 0, 0) && cfg(bus, dev, fn, 8) == cfg(bus, dev, 0, 8)
                    && cfg(bus, dev, fn, 0x10) == cfg(bus, dev, 0, 0x10))
                    continue;                           /* (function 0 again: a device that ignores the function
                                                           number, its header saying several; 86Box's NE2000 PCI) */
                ok = 0;
                for (k = 0; k < 8 && !ok; k++) {        /* (the k'th of that vendor and device, as B102h counts) */
                    r.x.ax = 0xB102;
                    r.x.cx = (unsigned)(id >> 16);
                    r.x.dx = (unsigned)id;
                    r.x.si = k;
                    int86(0x1A, &r, &r);
                    if (r.x.cflag || r.h.ah)
                        break;
                    if (r.h.bh == bus && r.h.bl == (dev << 3 | fn)) {
                        r.x.ax = 0xB109;
                        r.h.bh = (unsigned char)bus;
                        r.h.bl = (unsigned char)(dev << 3 | fn);
                        r.x.di = 0;
                        int86(0x1A, &r, &r);
                        ok = !r.x.cflag && r.x.cx == (unsigned)id;
                    }
                }
                printf("PCILIST %04x:%04x at %02x:%02x.%u bios=%s\n", (unsigned)id, (unsigned)(id >> 16), bus, dev, fn,
                       ok ? "ok" : "bad");
                n++;
                bad += !ok;
            }
        }
    printf("PCILIST end n=%u bad=%u\n", n, bad);
    return bad ? 2 : 0;
}
