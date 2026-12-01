/* A DOS machine's picture from its video memory (glos/vgapix.h; docs/v1/native-dos.md, N6e). */
#include "glos/vgapix.h"

const unsigned vga_rgbi[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF,
};

/* CGA's four-colour palettes (3D9h bit 5: 1; mode 5's, by 3D8h bit 2: cyan, red, grey), bit 4 their bright ones. */
static unsigned cga4(const struct vga_state *st, unsigned c)
{
    static const unsigned char pal[3][3] = { { 2, 4, 6 }, { 3, 5, 7 }, { 3, 4, 7 } };
    unsigned which = (st->cga_mode & 0x04) ? 2 : (st->cga_colour & 0x20) ? 1 : 0;

    if (!c)
        return vga_rgbi[st->cga_colour & 0x0F];         /* (the background) */
    return vga_rgbi[pal[which][c - 1] | (st->cga_colour & 0x10 ? 8 : 0)];
}

static unsigned six(unsigned v) { return (v & 63) << 2 | (v & 63) >> 4; }

int vga_pixels(const struct vga_state *st, const unsigned char *mem, unsigned *out)
{
    unsigned x, y;

    if (!st || st->magic != VGA_MAGIC)
        return -1;
    switch (st->kind) {
    case VGA_13H:                       /* a byte a pixel, through the DAC (its mask on the index) */
        for (y = 0; y < 200; y++)
            for (x = 0; x < 320; x++) {
                const unsigned char *d = st->dac[mem[y * 320 + x] & st->dac_mask];

                out[y * 320 + x] = six(d[0]) << 16 | six(d[1]) << 8 | six(d[2]);
            }
        return 0;
    case VGA_CGA4:                      /* two bits a pixel; even rows at 0, odd at 2000h, 80 bytes a row */
        for (y = 0; y < 200; y++)
            for (x = 0; x < 320; x++) {
                unsigned b = mem[(y & 1) * 0x2000 + (y >> 1) * 80 + (x >> 2)];

                out[y * 320 + x] = cga4(st, (b >> (6 - 2 * (x & 3))) & 3);
            }
        return 0;
    case VGA_CGA2:                      /* a bit a pixel, the foreground 3D9h's colour on black */
        for (y = 0; y < 200; y++)
            for (x = 0; x < 640; x++) {
                unsigned b = mem[(y & 1) * 0x2000 + (y >> 1) * 80 + (x >> 3)];

                out[y * 640 + x] = (b >> (7 - (x & 7))) & 1 ? vga_rgbi[st->cga_colour & 0x0F] : 0;
            }
        return 0;
    case VGA_HGC:                       /* a bit a pixel; four banks 2000h apart, 90 bytes a row; grey on black */
        for (y = 0; y < 348; y++)
            for (x = 0; x < 720; x++) {
                unsigned b = mem[(y & 3) * 0x2000 + (y >> 2) * 90 + (x >> 3)];

                out[y * 720 + x] = (b >> (7 - (x & 7))) & 1 ? 0xE5E5E5 : 0;
            }
        return 0;
    }
    return -1;
}
