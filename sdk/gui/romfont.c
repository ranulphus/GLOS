/* A font from a VGA card's ROM (include/glos/gui.h, gui_font_rom; docs/v1/native-dos.md, N6c): the text of a DOS
 * program's screen as the PC showed it, in the Terminal. The ROM's glyphs (INT 10h 1130h: 8x16, 8x14, 8x8) are in
 * code page 437's order, so its characters are 437's: ASCII as itself, 80h-FFh as their Unicode, and 01h-1Fh and
 * 7Fh as the pictures 437 draws there (U+263A ..., U+2302), which is how GLOS's machines send them (kernel/vm/
 * vtext.c). The font is a gfx_font of the 2D library's: 00h-7Eh its first range, each of the others a range of
 * one, in order, every glyph's index the ROM's byte. The table is here, not code page 437's of sdk/config (whose page may be another): the ROM's
 * order is 437 whatever DOS's code page is. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

/* 437's 01h-1Fh, then 7Fh, then 80h-FFh, as Unicode */
static const unsigned short low[31] = {
    0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022, 0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640, 0x266A, 0x266B,
    0x263C, 0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8, 0x2191, 0x2193, 0x2192, 0x2190, 0x221F,
    0x2194, 0x25B2, 0x25BC };
static const unsigned short high[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC,
    0x00C4, 0x00C5, 0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, 0x00FF, 0x00D6, 0x00DC, 0x00A2,
    0x00A3, 0x00A5, 0x20A7, 0x0192, 0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA, 0x00BF, 0x2310,
    0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB, 0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510, 0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C,
    0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567, 0x2568, 0x2564, 0x2565, 0x2559,
    0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580, 0x03B1, 0x00DF,
    0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2,
    0x25A0, 0x00A0 };

struct rom_font {                               /* (one block: freed whole) */
    struct gfx_font f;
    struct gfx_glyph glyph[256];
    struct gfx_range more[160];
    char name[24];
    unsigned char bits[1];                      /* 256 * height */
};

static int by_first(const void *a, const void *b)
{
    return (int)((const struct gfx_range *)a)->first - (int)((const struct gfx_range *)b)->first;
}

struct gfx_font *gui_font_rom(const unsigned char *bits, int height, const char *name)
{
    struct rom_font *r;
    int i, n = 0;
    if (height < 1 || height > 32 || !bits)
        return NULL;
    if (!(r = malloc(sizeof *r + 256u * (unsigned)height)))
        return NULL;
    memset(r, 0, sizeof *r);
    memcpy(r->bits, bits, 256u * (unsigned)height);
    for (i = 0; i < 256; i++) {                 /* glyph i is the ROM's byte i */
        r->glyph[i].at = (unsigned)(i * height);
        r->glyph[i].width = 8;
        r->glyph[i].advance = 8;
        r->glyph[i].left = 0;
    }
    for (i = 0; i < 31; i++) {                  /* the others, a range of one each */
        r->more[n].first = low[i], r->more[n].count = 1, r->more[n].at = (unsigned short)(i + 1);
        n++;
    }
    r->more[n].first = 0x2302, r->more[n].count = 1, r->more[n].at = 0x7F;
    n++;
    for (i = 0; i < 128; i++) {
        r->more[n].first = high[i], r->more[n].count = 1, r->more[n].at = (unsigned short)(0x80 + i);
        n++;
    }
    qsort(r->more, (size_t)n, sizeof r->more[0], by_first);
    snprintf(r->name, sizeof r->name, "%s", name ? name : "ROM");
    r->f.name = r->name;
    r->f.height = (unsigned char)height;
    r->f.ascent = (unsigned char)(height - height / 4);
    r->f.first = 0;                             /* ASCII (and 00h-1Fh as the ROM draws them): glyph[cp] */
    r->f.count = 0x7F;
    r->f.glyph = r->glyph;                      /* (the ranges' `at` is the ROM's byte too) */
    r->f.bits = r->bits;
    r->f.missing = '?';
    r->f.more = r->more;
    r->f.nmore = (unsigned short)n;
    return &r->f;
}

void gui_font_rom_free(struct gfx_font *f)
{
    free(f);                                    /* (the block's first member) */
}
