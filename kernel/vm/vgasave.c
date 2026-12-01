/* The PC's VGA's state, saved and put back (vgasave.h; docs/v1/native-dos.md, N6f.2). As glos shot reads the card
 * (kernel/dos/shot.c): the index registers put back, the attribute controller's flip-flop left at "index", the
 * planes read one at a time with chain-4 and odd/even off. Its latches are not kept: a program switched away from
 * between a latch's read and its write gets that one pixel wrong. */
#include <string.h>

#include "io.h"
#include "mm.h"
#include "vgasave.h"
#include "vm.h"

#define PLANE 0x10000u

static u8 rdx(u16 port, u8 i)
{
    outb(port, i);
    return inb((u16)(port + 1));
}

static void wrx(u16 port, u8 i, u8 v)
{
    outb(port, i);
    outb((u16)(port + 1), v);
}

int vga_save(struct vga_saved *s)
{
    u16 crt, st;
    u32 i, p;

    if (!s->planes && !(s->planes = kmalloc(4 * PLANE)))
        return -1;
    s->misc = inb(0x3CC);
    s->feat = inb(0x3CA);
    crt = (s->misc & 1) ? 0x3D4 : 0x3B4, st = (u16)(crt + 6);
    s->crt_i = inb(crt), s->seq_i = inb(0x3C4), s->gc_i = inb(0x3CE), s->atc_i = inb(0x3C0);
    for (i = 0; i < 5; i++)
        s->seq[i] = rdx(0x3C4, (u8)i);
    for (i = 0; i < 0x19; i++)
        s->crtc[i] = rdx(crt, (u8)i);
    for (i = 0; i < 9; i++)
        s->gc[i] = rdx(0x3CE, (u8)i);
    for (i = 0; i < 0x15; i++) {                /* (the palette's sixteen read with the screen off: bit 5) */
        inb(st);
        outb(0x3C0, (u8)(i < 0x10 ? i : i | 0x20));
        s->atc[i] = inb(0x3C1);
    }
    s->dac_reading = (inb(0x3C7) & 3) == 3, s->dac_idx = inb(0x3C8), s->dac_mask = inb(0x3C6);
    outb(0x3C7, 0);
    for (i = 0; i < 256; i++)
        s->dac[i][0] = inb(0x3C9), s->dac[i][1] = inb(0x3C9), s->dac[i][2] = inb(0x3C9);
    /* the planes: no chain-4, no odd/even, A0000h's 64 KB, read mode 0 */
    wrx(0x3C4, 4, (u8)((s->seq[4] & ~0x08) | 0x06));
    wrx(0x3CE, 6, (u8)((s->gc[6] & 0x01) | 0x04));
    wrx(0x3CE, 5, (u8)(s->gc[5] & 0x60));
    for (p = 0; p < 4; p++) {
        wrx(0x3CE, 4, (u8)p);
        memcpy(s->planes + p * PLANE, vm_ptr(0xA0000), PLANE);
    }
    wrx(0x3C4, 4, s->seq[4]);
    wrx(0x3CE, 4, s->gc[4]);
    wrx(0x3CE, 5, s->gc[5]);
    wrx(0x3CE, 6, s->gc[6]);
    inb(st);
    outb(0x3C0, (u8)(s->atc_i | 0x20));         /* (the screen on again) */
    inb(st);
    outb(crt, s->crt_i), outb(0x3C4, s->seq_i), outb(0x3CE, s->gc_i);
    return 0;
}

void vga_restore(const struct vga_saved *s)
{
    u16 crt = (s->misc & 1) ? 0x3D4 : 0x3B4, st = (u16)(crt + 6);
    u32 i, p;

    if (!s->planes)
        return;
    /* the planes first, plainly: no chain-4, no odd/even, A0000h's 64 KB, write mode 0 with nothing in its way */
    wrx(0x3C4, 4, 0x06);
    wrx(0x3CE, 6, 0x05);
    wrx(0x3CE, 5, 0x00);
    wrx(0x3CE, 1, 0x00);
    wrx(0x3CE, 3, 0x00);
    wrx(0x3CE, 8, 0xFF);
    for (p = 0; p < 4; p++) {
        wrx(0x3C4, 2, (u8)(1u << p));
        memcpy(vm_ptr(0xA0000), s->planes + p * PLANE, PLANE);
    }
    /* the registers, in the VGA's order: the sequencer held in reset round the clock's change */
    wrx(0x3C4, 0, 0x01);
    outb(0x3C2, s->misc);
    for (i = 1; i < 5; i++)
        wrx(0x3C4, (u8)i, s->seq[i]);
    wrx(0x3C4, 0, s->seq[0] | 0x03);
    outb((u16)(crt + 6), s->feat);              /* (feature control: written at 3BAh/3DAh) */
    wrx(crt, 0x11, (u8)(rdx(crt, 0x11) & 0x7F));        /* (registers 0-7 unprotected) */
    for (i = 0; i < 0x19; i++)
        if (i != 0x11)
            wrx(crt, (u8)i, s->crtc[i]);
    wrx(crt, 0x11, s->crtc[0x11]);
    for (i = 0; i < 9; i++)
        wrx(0x3CE, (u8)i, s->gc[i]);
    for (i = 0; i < 0x15; i++) {
        inb(st);
        outb(0x3C0, (u8)i);
        outb(0x3C0, s->atc[i]);
    }
    outb(0x3C6, s->dac_mask);
    outb(0x3C8, 0);
    for (i = 0; i < 256; i++)
        outb(0x3C9, s->dac[i][0]), outb(0x3C9, s->dac[i][1]), outb(0x3C9, s->dac[i][2]);
    outb(s->dac_reading ? 0x3C7 : 0x3C8, s->dac_idx);
    inb(st);
    outb(0x3C0, (u8)(s->atc_i | 0x20));
    inb(st);                                    /* (the flip-flop at "index") */
    outb(crt, s->crt_i), outb(0x3C4, s->seq_i), outb(0x3CE, s->gc_i);
}

void vga_saved_free(struct vga_saved *s)
{
    if (s->planes)
        kfree(s->planes);
    s->planes = 0;
}
