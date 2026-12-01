/* Host test for a native machine's video beyond text (kernel/vm/vvga.c, sdk/vga/vgapix.c; N6e): mode sets and
 * their kinds, sizes and memory; the DAC by its ports and the BIOS's default colours; CGA's four- and two-colour
 * pictures with their palettes, Hercules' banks and pages, 13h through the DAC and its mask; CGA's and Hercules'
 * mode registers turning graphics on and off; the change counter. */
#include <stdio.h>
#include <string.h>
#include "vvga.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static unsigned char mem[0x10000];
static unsigned out[720 * 348];

int main(void)
{
    static struct vvga v;
    unsigned c, val;

    vvga_reset(&v);
    CHECK(v.st.magic == VGA_MAGIC && v.st.kind == VGA_TEXT && v.st.mode == 3 && v.st.w == 0);
    CHECK(vga_pixels(&v.st, mem, out) == -1);
    /* The BIOS's colours: EGA's blue, a grey, the rings' blue and red, black at the end. */
    CHECK(v.st.dac[1][0] == 0 && v.st.dac[1][1] == 0 && v.st.dac[1][2] == 42);
    CHECK(v.st.dac[31][0] == 63 && v.st.dac[16][0] == 0);
    CHECK(v.st.dac[32][2] == 63 && v.st.dac[32][0] == 0 && v.st.dac[40][0] == 63 && v.st.dac[40][2] == 0);
    CHECK(v.st.dac[104][2] == 28 && v.st.dac[255][0] == 0);
    /* 13h: A0000h's 64000 bytes, a byte a pixel through the DAC (entry 5 made red by its ports), the mask. */
    c = v.st.changes;
    CHECK(vvga_mode(&v, 0x13) == VGA_13H && v.st.base == 0xA0000 && v.st.bytes == 64000 && v.st.w == 320);
    CHECK(v.st.changes != c);
    vvga_out(&v, 0x3C8, 5);
    vvga_out(&v, 0x3C9, 63), vvga_out(&v, 0x3C9, 0), vvga_out(&v, 0x3C9, 0);
    CHECK(v.st.dac[5][0] == 63 && v.st.dac[5][1] == 0);
    memset(mem, 5, 64000);
    mem[321] = 1;
    CHECK(vga_pixels(&v.st, mem, out) == 0 && out[0] == 0xFF0000 && out[63999] == 0xFF0000 && out[321] == 0x0000AA);
    vvga_out(&v, 0x3C7, 5);                     /* (read back, in order) */
    vvga_in(&v, 0x3C9, &val);
    CHECK(val == 63);
    vvga_in(&v, 0x3C9, &val);
    CHECK(val == 0);
    vvga_out(&v, 0x3C6, 0x01);                  /* (the mask: index 5 & 1 = 1, EGA's blue) */
    vga_pixels(&v.st, mem, out);
    CHECK(out[0] == 0x0000AA);
    /* CGA 4: two bits a pixel, odd rows 2000h on; palette 1 bright (the BIOS's 30h): 0 black, 1 cyan, 2 magenta,
       3 white; by 3D9h, palette 0 dim and a blue background. */
    CHECK(vvga_mode(&v, 4) == VGA_CGA4 && v.st.base == 0xB8000 && v.st.w == 320 && v.st.h == 200);
    memset(mem, 0, sizeof mem);
    mem[0] = 0x1B;                              /* (00 01 10 11) */
    mem[0x2000] = 0xC0;                         /* (row 1, pixel 0: colour 3) */
    vga_pixels(&v.st, mem, out);
    CHECK(out[0] == 0x000000 && out[1] == 0x55FFFF && out[2] == 0xFF55FF && out[3] == 0xFFFFFF);
    CHECK(out[320] == 0xFFFFFF && out[4] == 0);
    vvga_out(&v, 0x3D9, 0x01);
    vga_pixels(&v.st, mem, out);
    CHECK(out[0] == 0x0000AA && out[1] == 0x00AA00 && out[2] == 0xAA0000 && out[3] == 0xAA5500);
    /* CGA 6: a bit a pixel, white on black. */
    CHECK(vvga_mode(&v, 6) == VGA_CGA2 && v.st.w == 640);
    memset(mem, 0, sizeof mem);
    mem[0] = 0x80, mem[0x2000 + 1] = 0x01;
    vga_pixels(&v.st, mem, out);
    CHECK(out[0] == 0xFFFFFF && out[1] == 0 && out[640 + 15] == 0xFFFFFF);
    /* 3D8h: text again, then graphics again, by the register alone. */
    vvga_out(&v, 0x3D8, 0x29);
    CHECK(v.st.kind == VGA_TEXT);
    vvga_out(&v, 0x3D8, 0x0A);
    CHECK(v.st.kind == VGA_CGA4);
    /* Hercules: 3BFh allows graphics, 3B8h turns them on; four banks, 90 bytes a row; page 1 at B8000h. */
    vvga_mode(&v, 7);
    CHECK(v.st.kind == VGA_TEXT);
    vvga_out(&v, 0x3BF, 0x03);
    vvga_out(&v, 0x3B8, 0x0A);
    CHECK(v.st.kind == VGA_HGC && v.st.w == 720 && v.st.h == 348 && v.st.base == 0xB0000 && v.st.bytes == 0x8000);
    memset(mem, 0, sizeof mem);
    mem[0x2000] = 0x80, mem[0x6000 + 90] = 0x01;
    vga_pixels(&v.st, mem, out);
    CHECK(out[720] == 0xE5E5E5 && out[0] == 0 && out[720 * 7 + 7] == 0xE5E5E5);
    vvga_out(&v, 0x3B8, 0x8A);
    CHECK(v.st.base == 0xB8000);
    vvga_out(&v, 0x3B8, 0x28);
    CHECK(v.st.kind == VGA_TEXT);
    /* Planar and VESA: not windowed. */
    CHECK(vvga_mode(&v, 0x12) == VGA_OTHER && vga_pixels(&v.st, mem, out) == -1);
    printf("vvga_test: %d failures\n", fails);
    return fails != 0;
}
