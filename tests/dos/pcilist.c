/* PCILIST (N6g.2: tests/loopa/jobs.py ndjob): the PC's PCI functions as a DOS program finds them, by CF8h/CFCh
 * (buses 0-3) and by the PCI BIOS (INT 1Ah B101h; B102h for each function found, which must give the same place;
 * B109h its vendor again). A line each, "PCILIST vvvv:dddd at bb:dd.f bios=ok" (or bios=bad), then
 * "PCILIST end n=N bad=B". Read only. Open Watcom, real mode, 386 instructions for the 32-bit ports. */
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

int main(void)
{
    union REGS r;
    unsigned bus, dev, fn, n = 0, bad = 0, nfn;
    unsigned long id;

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
            nfn = (cfg(bus, dev, 0, 0x0C) >> 16 & 0x80) ? 8 : 1;     /* (a multi-function device's header) */
            for (fn = 0; fn < nfn; fn++) {
                unsigned ok, k;

                id = cfg(bus, dev, fn, 0);
                if ((id & 0xFFFF) == 0xFFFF)
                    continue;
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
