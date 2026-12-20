/* A picture made into a desktop's wallpaper (phase D, docs/v1/phase-d.md D4): read (PNG, JPEG, BMP, GIF or TGA:
 * stb_image, third_party/stb, as Images has it) and put on a desktop w by h in one of four styles by the toolkit's
 * gui_picture_fit (sdk/gui/picture.c, the parity plan's S3: this header's own code until then): in its middle at its
 * own size (centre), made the desktop's size (stretch), made as big as covers it with what is over cut away (fill:
 * the toolkit's cover), or side by side (tile).
 *
 * (2026-12-20) In three steps, so that a worker's thread can be called off between them (FILES' wall.c): the file
 * read (wallmake_load), decoded (wallmake_decode), put on the desktop (wallmake_fit); wallmake does all three. A
 * picture of more pixels than wallmake_most allows is refused from its header alone, before the rest of the file is
 * read or a pixel decoded: a camera's 12-megapixel JPEG would want 48 MB decoded, more with the decoder's own planes.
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

/* Why there is no picture (wallmake_load's *why). */
#define WALLMAKE_NONE 1                 /* no such file, not a picture, no memory */
#define WALLMAKE_BIG  2                 /* more pixels than it may have (wallmake_most): its header read alone */

/* The most pixels a wallpaper's picture may have (2026-12-20): 4 megapixels (2048 by 2048; 16 MB decoded, four bytes
   a pixel), fewer on a PC of less than 64 MB, a quarter of its memory's worth (1 megapixel, 4 MB, at the desktop's
   16 MB). Why: PRD's budget for a 16 MB desktop leaves 9 to 12 MB for every app, and GLOS has no paging, so what
   the shell takes for a moment is taken from every app and DOS program at once; decoding needs more than the
   picture itself (a JPEG's planes, a PNG's inflated rows: some 7 bytes a pixel at the peak), and the picture made the
   desktop's size comes on top (3 MB at 1024 by 768). 4 megapixels holds any picture made for a screen up to 2560 by
   1600; a camera's 12 at 48 MB never fits. */
#define WALLMAKE_MOST (4UL << 20)

static inline unsigned long wallmake_most(void)
{
    struct glos_sys_memory m;
    memset(&m, 0, sizeof m);
    m.size = sizeof m;
    if (glos_sys_stat(GLOS_STAT_MEMORY, &m, sizeof m, NULL, NULL) == 0 && m.total_kb
        && m.total_kb < (WALLMAKE_MOST >> 6))
        return (unsigned long)m.total_kb << 6;  /* (a quarter of total_kb * 1024 bytes at four bytes a pixel) */
    return WALLMAKE_MOST;
}

/* (stb_image's reading by callbacks: its header read from the file, as much as it needs) */
static inline int wallmake_cb_read(void *f, char *d, int n) { return (int)fread(d, 1, (size_t)n, (FILE *)f); }
static inline void wallmake_cb_skip(void *f, int n) { fseek((FILE *)f, n, SEEK_CUR); }
static inline int wallmake_cb_eof(void *f) { return feof((FILE *)f); }

/* The bytes of the picture at `path` (as the user wrote it), as the file has them (*pn of them, to be freed), its
   size from its header in *pw, *ph; or NULL, *why saying why: WALLMAKE_BIG for more than `most` pixels (nothing
   more read: *pw, *ph its size), else WALLMAKE_NONE. */
static inline unsigned char *wallmake_load(const char *path, unsigned long most, size_t *pn, int *pw, int *ph,
                                           int *why)
{
    stbi_io_callbacks cb;
    char dos[200];
    FILE *f;
    unsigned char *d = NULL;
    size_t n = 0, room = 0, k;
    int sw = 0, sh = 0, comp = 0;
    *pn = 0, *pw = *ph = 0, *why = WALLMAKE_NONE;
    if (!path[0] || gui_text_dos(path, dos, sizeof dos) != 0 || !(f = gui_fopen(dos, "rb")))
        return NULL;
    cb.read = wallmake_cb_read, cb.skip = wallmake_cb_skip, cb.eof = wallmake_cb_eof;
    if (!stbi_info_from_callbacks(&cb, f, &sw, &sh, &comp) || sw < 1 || sh < 1) {
        fclose(f);
        return NULL;
    }
    *pw = sw, *ph = sh;
    if ((unsigned long)sw > most || (unsigned long)sh > most / (unsigned long)sw) {
        fclose(f);
        *why = WALLMAKE_BIG;
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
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

/* Those bytes decoded (and freed): *pw by *ph pixels, 00RRGGBBh, to be freed by stbi_image_free (wallmake_fit
   does), or NULL (not a picture, no memory). */
static inline unsigned *wallmake_decode(unsigned char *d, size_t n, int *pw, int *ph)
{
    unsigned char *src;
    unsigned *px;
    size_t i;
    int sw = 0, sh = 0, comp;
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
    *pw = sw, *ph = sh;
    return px;
}

/* The setting's style as the toolkit's layout (fill, and any other, covers). */
static inline int wallmake_layout(const char *style)
{
    return !strcmp(style, "stretch") ? GUI_PIC_STRETCH : !strcmp(style, "tile") ? GUI_PIC_TILE
           : !strcmp(style, "centre") ? GUI_PIC_CENTRE : GUI_PIC_COVER;
}

/* The decoded picture (sw by sh, freed) put on a desktop w by h in `style`, `back` round a centred one: w * h
   pixels (00RRGGBBh) to be freed, or NULL (no memory). */
static inline unsigned *wallmake_fit(unsigned *px, int sw, int sh, const char *style, int w, int h, unsigned back)
{
    unsigned *wall = w < 1 || h < 1 ? NULL : gui_picture_fit(px, sw, sh, wallmake_layout(style), w, h, back);
    stbi_image_free(px);
    return wall;
}

/* The wallpaper for a desktop w by h from the picture at `path` (as the user wrote it) in `style`, `back` round a
   centred one: w * h pixels (00RRGGBBh) to be freed, or NULL (no such picture, not one, too big, no memory). */
static inline unsigned *wallmake(const char *path, const char *style, int w, int h, unsigned back)
{
    unsigned char *d;
    unsigned *px;
    size_t n;
    int sw, sh, why;
    if (w < 1 || h < 1 || !(d = wallmake_load(path, wallmake_most(), &n, &sw, &sh, &why))
        || !(px = wallmake_decode(d, n, &sw, &sh)))
        return NULL;
    return wallmake_fit(px, sw, sh, style, w, h, back);
}

#endif
