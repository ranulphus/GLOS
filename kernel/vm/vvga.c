/* A native machine's video beyond text (vvga.h; docs/v1/native-dos.md, N6e). */
#include "vvga.h"

/* The VGA BIOS's 256 colours: EGA's 16, 16 greys, then nine rings of 24 hues (three brightnesses, three
   saturations each), the last 8 black. */
void vvga_default_dac(unsigned char dac[256][3])
{
    static const unsigned char grey[16] = { 0, 5, 8, 11, 14, 17, 20, 24, 28, 32, 36, 40, 45, 50, 56, 63 };
    static const unsigned char lv[9][5] = {
        { 0, 16, 31, 47, 63 }, { 31, 39, 47, 55, 63 }, { 45, 49, 54, 58, 63 },
        { 0, 7, 14, 21, 28 }, { 14, 17, 21, 24, 28 }, { 20, 22, 24, 26, 28 },
        { 0, 4, 8, 12, 16 }, { 8, 10, 12, 14, 16 }, { 11, 12, 13, 15, 16 },
    };
    /* (each hue's red, green, blue as steps 0-4 of its ring's levels: blue to magenta, red, yellow, green, cyan) */
    static const unsigned char hue[24][3] = {
        { 0, 0, 4 }, { 1, 0, 4 }, { 2, 0, 4 }, { 3, 0, 4 }, { 4, 0, 4 }, { 4, 0, 3 }, { 4, 0, 2 }, { 4, 0, 1 },
        { 4, 0, 0 }, { 4, 1, 0 }, { 4, 2, 0 }, { 4, 3, 0 }, { 4, 4, 0 }, { 3, 4, 0 }, { 2, 4, 0 }, { 1, 4, 0 },
        { 0, 4, 0 }, { 0, 4, 1 }, { 0, 4, 2 }, { 0, 4, 3 }, { 0, 4, 4 }, { 0, 3, 4 }, { 0, 2, 4 }, { 0, 1, 4 },
    };
    unsigned i, r, h, c;

    for (i = 0; i < 16; i++)
        for (c = 0; c < 3; c++)
            dac[i][c] = (unsigned char)((vga_rgbi[i] >> (16 - 8 * c) & 0xFF) >> 2);
    for (i = 0; i < 16; i++)
        dac[16 + i][0] = dac[16 + i][1] = dac[16 + i][2] = grey[i];
    for (r = 0; r < 9; r++)
        for (h = 0; h < 24; h++)
            for (c = 0; c < 3; c++)
                dac[32 + r * 24 + h][c] = lv[r][hue[h][c]];
    for (i = 248; i < 256; i++)
        dac[i][0] = dac[i][1] = dac[i][2] = 0;
}

/* The kind CGA's mode register and Hercules' say, the picture's size and its memory with it. */
static void settle(struct vvga *v)
{
    struct vga_state *s = &v->st;
    unsigned kind = s->kind;

    if ((s->hgc_conf & 1) && (s->hgc_mode & 2))
        kind = VGA_HGC;
    else if (s->kind == VGA_HGC)
        kind = VGA_TEXT;
    else if (s->kind != VGA_13H && s->kind != VGA_OTHER && (s->cga_mode & 0x02))
        kind = (s->cga_mode & 0x10) ? VGA_CGA2 : VGA_CGA4;
    else if (s->kind == VGA_CGA2 || s->kind == VGA_CGA4)
        kind = VGA_TEXT;
    s->kind = kind;
    switch (kind) {
    case VGA_13H:
        s->w = 320, s->h = 200, s->base = 0xA0000, s->bytes = 64000;
        break;
    case VGA_CGA4:
        s->w = 320, s->h = 200, s->base = 0xB8000, s->bytes = 0x4000;
        break;
    case VGA_CGA2:
        s->w = 640, s->h = 200, s->base = 0xB8000, s->bytes = 0x4000;
        break;
    case VGA_HGC:
        s->w = 720, s->h = 348, s->base = (s->hgc_mode & 0x80) && (s->hgc_conf & 2) ? 0xB8000 : 0xB0000;
        s->bytes = 0x8000;
        break;
    default:
        s->w = s->h = 0, s->base = 0xB8000, s->bytes = 0;
    }
}

void vvga_reset(struct vvga *v)
{
    unsigned i;
    unsigned char *p = (unsigned char *)v;

    for (i = 0; i < sizeof *v; i++)
        p[i] = 0;
    v->st.magic = VGA_MAGIC;
    vvga_mode(v, 3);
}

unsigned vvga_mode(struct vvga *v, unsigned mode)
{
    struct vga_state *s = &v->st;

    mode &= 0x7F;
    s->mode = mode;
    s->hgc_mode = s->hgc_conf = 0;
    s->dac_mask = 0xFF;
    switch (mode) {
    case 0x00: case 0x01: case 0x02: case 0x03: case 0x07:
        s->kind = VGA_TEXT;
        s->cga_mode = mode <= 1 ? 0x28 : 0x29, s->cga_colour = 0x30;
        break;
    case 0x04: case 0x05:
        s->kind = VGA_CGA4;
        s->cga_mode = mode == 4 ? 0x2A : 0x2E, s->cga_colour = 0x30;
        break;
    case 0x06:
        s->kind = VGA_CGA2;
        s->cga_mode = 0x1E, s->cga_colour = 0x3F;
        break;
    case 0x13:
        s->kind = VGA_13H;
        s->cga_mode = 0, s->cga_colour = 0;
        break;
    default:
        s->kind = VGA_OTHER;
    }
    vvga_default_dac(s->dac);
    v->w_index = v->w_comp = v->r_index = v->r_comp = v->reading = 0;
    settle(v);
    s->changes++;
    return s->kind;
}

int vvga_in(struct vvga *v, unsigned port, unsigned *val)
{
    struct vga_state *s = &v->st;

    switch (port) {
    case 0x3C6:
        *val = s->dac_mask;
        return 1;
    case 0x3C7:                         /* the DAC's state: 3 while reading, 0 while writing */
        *val = v->reading ? 3 : 0;
        return 1;
    case 0x3C8:
        *val = v->w_index;
        return 1;
    case 0x3C9:
        *val = s->dac[v->r_index][v->r_comp];
        if (++v->r_comp == 3)
            v->r_comp = 0, v->r_index++;
        return 1;
    case 0x3D9:                         /* (write-only on a CGA; a VGA reads back what it was given) */
        *val = s->cga_colour;
        return 1;
    }
    return 0;
}

int vvga_out(struct vvga *v, unsigned port, unsigned val)
{
    struct vga_state *s = &v->st;

    val &= 0xFF;
    switch (port) {
    case 0x3C6:
        s->dac_mask = (unsigned char)val;
        s->changes++;
        return 1;
    case 0x3C7:
        v->r_index = (unsigned char)val, v->r_comp = 0, v->reading = 1;
        return 1;
    case 0x3C8:
        v->w_index = (unsigned char)val, v->w_comp = 0, v->reading = 0;
        return 1;
    case 0x3C9:
        v->latch[v->w_comp++] = (unsigned char)(val & 63);
        if (v->w_comp == 3) {
            s->dac[v->w_index][0] = v->latch[0], s->dac[v->w_index][1] = v->latch[1];
            s->dac[v->w_index][2] = v->latch[2];
            v->w_comp = 0, v->w_index++;
            s->changes++;
        }
        return 1;
    case 0x3D8:
        s->cga_mode = (unsigned char)val;
        settle(v);
        s->changes++;
        return 1;
    case 0x3D9:
        s->cga_colour = (unsigned char)val;
        s->changes++;
        return 1;
    case 0x3B8:
        s->hgc_mode = (unsigned char)val;
        settle(v);
        s->changes++;
        return 1;
    case 0x3BF:
        s->hgc_conf = (unsigned char)val;
        settle(v);
        s->changes++;
        return 1;
    }
    return 0;
}
