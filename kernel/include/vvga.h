/* A native machine's video beyond text (docs/v1/native-dos.md, N6e): the modes whose memory holds the pixels (CGA
 * 4/5/6, Hercules' graphics, 13h), their registers and the DAC, as a program sets them by INT 10h or its ports.
 * The picture itself: glos/vgapix.h's vga_pixels, here and in the Terminal. Pure C: tests/host/vvga_test.c runs
 * it. Its memory (A0000h's frames, B0000h's) and INT 10h are the machine's (kernel/vm/ndm.c). */
#ifndef K_VVGA_H
#define K_VVGA_H
#include "glos/vgapix.h"

struct vvga {
    struct vga_state st;
    unsigned char w_index, w_comp, r_index, r_comp, reading, latch[3];
};

void vvga_reset(struct vvga *v);                /* text, 80 x 25 (mode 3); the BIOS's DAC */
/* INT 10h 00h's mode (bit 7, keep the memory, aside): its kind (VGA_TEXT for 2, 3 and 7; VGA_OTHER for a mode
   not windowed); the registers and DAC as the BIOS leaves them. */
unsigned vvga_mode(struct vvga *v, unsigned mode);
/* Its ports (3C6h-3C9h, 3D8h, 3D9h, 3B8h, 3BFh): 1 if port is one (*val its byte), else 0. */
int vvga_in(struct vvga *v, unsigned port, unsigned *val);
int vvga_out(struct vvga *v, unsigned port, unsigned val);
void vvga_default_dac(unsigned char dac[256][3]);      /* the VGA BIOS's 256 colours */

#endif
