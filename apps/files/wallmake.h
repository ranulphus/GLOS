/* A picture made into a desktop's wallpaper (phase D, docs/v1/phase-d.md D4): read (PNG, JPEG, BMP, GIF or TGA:
 * stb_image, third_party/stb, as Images has it) and put on a desktop w by h in one of four styles by the toolkit's
 * gui_picture_fit (sdk/gui/picture.c, the parity plan's S3: this header's own code until then): in its middle at its
 * own size (centre), made the desktop's size (stretch), made as big as covers it with what is over cut away (fill:
 * the toolkit's cover), or side by side (tile).
 *
 * In a header because two programs have it, each with its own copy: FILES, which draws the desktop (wall.c), and
 * the Control Panel, for its preview (apps/control/look.c). The one source file of a program that includes it has
 * stb_image's code too. */
#ifndef FILES_WALLMAKE_H
#define FILES_WALLMAKE_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#ifndef WALLMAKE_STB_ELSEWHERE          /* (FILES has the decoders' code through apps/shared/picfile.c, for its
                                           thumbnails: one copy a program) */
#define STB_IMAGE_IMPLEMENTATION
#endif
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_PSD
#define STBI_NO_PIC
#define STBI_NO_PNM
#include "stb_image.h"

/* The picture's bytes, as the file has them (NULL: not read). */
static inline unsigned char *wallmake_read(const char *path, size_t *pn)
{
    FILE *f = gui_fopen(path, "rb");
    unsigned char *d = NULL;
    size_t n = 0, room = 0, k;
    if (!f)
        return NULL;
    for (;;) {
        if (n == room) {
            unsigned char *nd = realloc(d, room = room * 2 + 65536);
            if (!nd)
                break;
            d = nd;
        }
        if (!(k = fread(d + n, 1, room - n, f)))
            break;
        n += k;
    }
    fclose(f);
    *pn = n;
    return d;
}

/* The setting's style as the toolkit's layout (fill, and any other, covers). */
static inline int wallmake_layout(const char *style)
{
    return !strcmp(style, "stretch") ? GUI_PIC_STRETCH : !strcmp(style, "tile") ? GUI_PIC_TILE
           : !strcmp(style, "centre") ? GUI_PIC_CENTRE : GUI_PIC_COVER;
}

/* The wallpaper for a desktop w by h from the picture at `path` (as the user wrote it) in `style`, `back` round a
   centred one: w * h pixels (00RRGGBBh) to be freed, or NULL (no such picture, not one, no memory). */
static inline unsigned *wallmake(const char *path, const char *style, int w, int h, unsigned back)
{
    char dos[200];
    unsigned char *d, *src;
    unsigned *px, *wall;
    size_t n = 0, i;
    int sw = 0, sh = 0, comp;
    if (!path[0] || w < 1 || h < 1 || gui_text_dos(path, dos, sizeof dos) != 0 || !(d = wallmake_read(dos, &n)))
        return NULL;
    src = stbi_load_from_memory(d, (int)n, &sw, &sh, &comp, 4);
    free(d);
    if (!src || sw < 1 || sh < 1) {
        stbi_image_free(src);
        return NULL;
    }
    px = (unsigned *)(void *)src;               /* (RGBA bytes made 00RRGGBBh in place, a pixel's four bytes its own:
                                                   what is clear in it as it is, as before) */
    for (i = 0; i < (size_t)sw * (size_t)sh; i++) {
        const unsigned char *p = src + i * 4;
        px[i] = (unsigned)p[0] << 16 | (unsigned)p[1] << 8 | p[2];
    }
    wall = gui_picture_fit(px, sw, sh, wallmake_layout(style), w, h, back);
    stbi_image_free(src);
    return wall;
}

#endif
