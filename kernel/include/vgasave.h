/* The PC's VGA's whole state, kept while a full-screen machine is switched away from and put back when it comes
 * back (docs/v1/native-dos.md, N6f.2): the miscellaneous output and feature control, the sequencer's 5, the CRTC's
 * 25, the graphics controller's 9 and the attribute controller's 21 registers with the index registers, the DAC's
 * 256 entries with its mask and index, and the 256 KB of the four planes. The card's memory is reached at A0000h
 * through the system VM's view (vm_ptr: shown while a machine has the screen). The standard VGA's alone: a VESA
 * mode's own registers are its BIOS's to make again (N6f.4); the caller sets the mode by the BIOS first, then
 * vga_restore puts the rest back. */
#ifndef K_VGASAVE_H
#define K_VGASAVE_H
#include "types.h"

struct vga_saved {
    u8 misc, feat, seq[5], crtc[0x19], gc[9], atc[0x15];
    u8 crt_i, seq_i, gc_i, atc_i;
    u8 dac[256][3], dac_mask, dac_idx, dac_reading;
    u8 *planes;                                 /* 4 x 64 KB (kmalloc), NULL when nothing is kept */
};

int vga_save(struct vga_saved *s);              /* 0, or -1 (no memory for the planes) */
void vga_restore(const struct vga_saved *s);
void vga_saved_free(struct vga_saved *s);

#endif
