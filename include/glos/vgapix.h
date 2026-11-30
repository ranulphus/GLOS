/* A DOS machine's picture in the modes whose memory holds the pixels themselves (docs/v1/native-dos.md, N6e: the
 * owner's choice of 2026-11-30, such a program's graphics in the Terminal's tab): CGA's 4 and 5 (320x200, four
 * colours), 6 (640x200, two), Hercules' graphics (720x348) and VGA's 13h (320x200, 256 colours), from the machine's
 * video memory and the state its video registers hold. The kernel's machines keep the state (kernel/vm/vvga.c);
 * a viewer (the Terminal) is given a copy of both when they have changed (the API's machine frame: ndm_frame), and
 * both sides turn them into pixels with vga_pixels. Pure C: tests/host/vvga_test.c runs it. */
#ifndef GLOS_VGAPIX_H
#define GLOS_VGAPIX_H

#define VGA_MAGIC 0x31303837u           /* "7801": the layout below */

enum { VGA_TEXT, VGA_CGA4, VGA_CGA2, VGA_HGC, VGA_13H, VGA_OTHER };

#define VGA_MEM_MAX 65536u              /* the most a mode's memory takes (13h: 64000 bytes) */

/* The state a frame comes with. */
struct vga_state {
    unsigned magic;                     /* VGA_MAGIC */
    unsigned kind;                      /* VGA_*: VGA_OTHER, a mode not windowed (N6f's: planar, mode X, VESA) */
    unsigned mode;                      /* the BIOS's mode number (Hercules: 07h, its graphics by hgc_mode) */
    unsigned w, h;                      /* the picture's size in pixels (text: 0) */
    unsigned base, bytes;               /* the mode's memory: its linear address (A0000h, B0000h or B8000h) and size */
    unsigned changes;                   /* the counter: a mode, a colour or (the frames' dirty bits) a pixel changed */
    unsigned retrace;                   /* the retrace's phase now, 0-65535 of a 70 Hz frame */
    unsigned char cga_mode, cga_colour; /* 3D8h, 3D9h */
    unsigned char hgc_mode, hgc_conf;   /* 3B8h, 3BFh */
    unsigned char dac_mask, pad[3];     /* 3C6h */
    unsigned char dac[256][3];          /* the DAC, 6 bits a component */
};

/* The picture, w x h pixels into out (0x00RRGGBB, w a row), from mem: the mode's memory from its base (st->bytes of
   it: 13h, A0000h's 64000 bytes; CGA, B8000h's 16 KB; Hercules, its page's 32 KB). 0, or -1 for a mode with no
   picture here (text, VGA_OTHER). */
int vga_pixels(const struct vga_state *st, const unsigned char *mem, unsigned *out);

/* The 16 colours of CGA's RGBI (EGA's defaults too), 0x00RRGGBB. */
extern const unsigned vga_rgbi[16];

#endif
