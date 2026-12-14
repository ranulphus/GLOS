/* Pictures read and written: the viewer's and the editor's (picfile.h). Reading: PNG, JPEG, BMP, GIF (its first
 * frame), TGA and PNM through stb_image (third_party/stb: a parser, in ring 3, as PRD D19 has it), and PCX, the DOS
 * era's own, here. Writing: PNG, BMP and JPEG through stb_image_write, into a file opened by the toolkit (its
 * names are DOS's; the host's stand-in has them elsewhere). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_PSD
#define STBI_NO_PIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#define STBI_ONLY_TGA
#define STBI_ONLY_PNM
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

#include <glos/gui.h>

#include "picfile.h"

/* ---- PCX (ZSoft): 8 bits with a 256-colour palette at the end, 24 bits as three planes, 4 bits as four planes
   (the header's 16 colours), 1 bit (black and white) */

static unsigned *pcx(const unsigned char *d, size_t n, int *pw, int *ph)
{
    int bpp, planes, bpl, w, h, x, y, p;
    unsigned *out;
    unsigned char *line;
    size_t at = 128;
    if (n < 128 || d[0] != 0x0A || d[2] != 1)
        return NULL;
    bpp = d[3];
    w = (d[8] | d[9] << 8) - (d[4] | d[5] << 8) + 1;
    h = (d[10] | d[11] << 8) - (d[6] | d[7] << 8) + 1;
    planes = d[65];
    bpl = d[66] | d[67] << 8;
    if (w < 1 || h < 1 || w > 8192 || h > 8192 || bpl < 1 || !((bpp == 8 && (planes == 1 || planes == 3))
                                                              || (bpp == 1 && (planes == 1 || planes == 4))))
        return NULL;
    out = malloc((size_t)w * (size_t)h * sizeof *out);
    line = malloc((size_t)bpl * (size_t)planes);
    if (!out || !line) {
        free(out);
        free(line);
        return NULL;
    }
    for (y = 0; y < h; y++) {
        int k = 0, total = bpl * planes;
        while (k < total && at < n) {           /* a scanline's bytes, run-length coded */
            unsigned char c = d[at++], run = 1;
            if ((c & 0xC0) == 0xC0 && at < n) {
                run = c & 0x3F;
                c = d[at++];
            }
            while (run-- && k < total)
                line[k++] = c;
        }
        for (x = 0; x < w; x++) {
            unsigned rgb = 0;
            if (bpp == 8 && planes == 1) {
                const unsigned char *pal = d + n - 768;
                unsigned i = line[x];
                if (n >= 128 + 769 && d[n - 769] == 0x0C)
                    rgb = (unsigned)pal[i * 3] << 16 | (unsigned)pal[i * 3 + 1] << 8 | pal[i * 3 + 2];
                else
                    rgb = i * 0x010101u;
            } else if (bpp == 8) {
                rgb = (unsigned)line[x] << 16 | (unsigned)line[bpl + x] << 8 | line[2 * bpl + x];
            } else if (planes == 4) {
                unsigned i = 0;
                for (p = 0; p < 4; p++)
                    i |= (unsigned)((line[p * bpl + x / 8] >> (7 - x % 8)) & 1) << p;
                rgb = (unsigned)d[16 + i * 3] << 16 | (unsigned)d[17 + i * 3] << 8 | d[18 + i * 3];
            } else {
                rgb = (line[x / 8] >> (7 - x % 8)) & 1 ? 0xFFFFFF : 0;
            }
            out[(size_t)y * (size_t)w + (size_t)x] = rgb;
        }
    }
    free(line);
    *pw = w, *ph = h;
    return out;
}

/* ---- loading */

const char *pic_ext(const char *path)
{
    const char *d = strrchr(path, '.');
    return d && !strchr(d, '\\') ? d + 1 : "";
}

int pic_is_picture(const char *name)
{
    static const char *const known[] = { "PNG", "JPG", "JPEG", "BMP", "GIF", "TGA", "PNM", "PPM", "PGM", "PCX", 0 };
    const char *e = pic_ext(name);
    int i, k;
    for (i = 0; known[i]; i++) {
        for (k = 0; e[k] && known[i][k] && (e[k] & ~0x20) == known[i][k]; k++)
            ;
        if (!e[k] && !known[i][k])
            return 1;
    }
    return 0;
}

/* The file's bytes (NULL: not read). */
unsigned char *pic_read_all(const char *path, size_t *pn)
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

/* A picture's pixels from its file's bytes (00RRGGBBh; NULL: not one Images can show); kind: its type. */
unsigned *pic_decode(const unsigned char *d, size_t n, const char *path, int *pw, int *ph, char *kind, size_t room,
                     unsigned back)
{
    unsigned *px = NULL;
    int w = 0, h = 0, comp;
    if (!strcmp(pic_ext(path), "PCX")) {
        px = pcx(d, n, &w, &h);
        snprintf(kind, room, "PCX");
    } else {
        unsigned char *rgba = stbi_load_from_memory(d, (int)n, &w, &h, &comp, 4);
        if (rgba) {
            size_t i, all = (size_t)w * (size_t)h;
            unsigned br = back >> 16 & 255, bg = back >> 8 & 255, bb = back & 255;
            px = malloc(all * sizeof *px);
            for (i = 0; px && i < all; i++) {   /* (alpha: over the view's backdrop) */
                unsigned a = rgba[i * 4 + 3], r = rgba[i * 4], g = rgba[i * 4 + 1], b = rgba[i * 4 + 2];
                r = (r * a + br * (255 - a)) / 255, g = (g * a + bg * (255 - a)) / 255, b = (b * a + bb * (255 - a)) / 255;
                px[i] = r << 16 | g << 8 | b;
            }
            stbi_image_free(rgba);
        }
        snprintf(kind, room, "%s", pic_ext(path));
    }
    *pw = w, *ph = h;
    return px;
}

unsigned *pic_decode_argb(const unsigned char *d, size_t n, int *pw, int *ph)
{
    int w = 0, h = 0, comp;
    unsigned char *rgba = stbi_load_from_memory(d, (int)n, &w, &h, &comp, 4);
    unsigned *px;
    size_t i, all;
    if (!rgba)
        return NULL;
    all = (size_t)w * (size_t)h;
    if ((px = malloc(all * sizeof *px)) != NULL)
        for (i = 0; i < all; i++)
            px[i] = (unsigned)rgba[i * 4 + 3] << 24 | (unsigned)rgba[i * 4] << 16 | (unsigned)rgba[i * 4 + 1] << 8 | rgba[i * 4 + 2];
    stbi_image_free(rgba);
    *pw = w, *ph = h;
    return px;
}

unsigned char *pic_png_argb(const unsigned *px, int w, int h, int *len)
{
    unsigned char *rgba = malloc((size_t)w * (size_t)h * 4), *png;
    size_t i, all = (size_t)w * (size_t)h;
    if (!rgba)
        return NULL;
    for (i = 0; i < all; i++)
        rgba[i * 4] = (unsigned char)(px[i] >> 16), rgba[i * 4 + 1] = (unsigned char)(px[i] >> 8),
        rgba[i * 4 + 2] = (unsigned char)px[i], rgba[i * 4 + 3] = (unsigned char)(px[i] >> 24);
    png = stbi_write_png_to_mem(rgba, w * 4, w, h, 4, len);
    free(rgba);
    return png;
}

int pic_info(const unsigned char *d, size_t n, int *pw, int *ph)
{
    int comp;
    return stbi_info_from_memory(d, (int)n, pw, ph, &comp);
}

/* ---- writing */

static void put(void *ctx, void *data, int size)
{
    FILE **f = ctx;
    if (*f && fwrite(data, 1, (size_t)size, *f) != (size_t)size) {
        fclose(*f);                             /* (a full disk: no more is written, and the file is no picture) */
        *f = NULL;
    }
}

static int kind_of(const char *name)            /* 1 PNG, 2 BMP, 3 JPEG, 4 PCX, 0 none of them */
{
    static const char *const known[] = { "PNG", "BMP", "JPG", "JPEG", "PCX", 0 };
    static const int kinds[] = { 1, 2, 3, 3, 4 };
    const char *e = pic_ext(name);
    int i, k;
    for (i = 0; known[i]; i++) {
        for (k = 0; e[k] && known[i][k] && (e[k] & ~0x20) == known[i][k]; k++)
            ;
        if (!e[k] && !known[i][k])
            return kinds[i];
    }
    return 0;
}

/* PCX, 24 bits: the header, then each row as three planes (red, green, blue), each run-length coded by itself
   (a count byte C0h + n, then the byte, for a run or for a byte whose top two bits are set). */
static int pcx_write(FILE **f, const unsigned char *rgb, int w, int h)
{
    unsigned char head[128], *line;
    int bpl = (w + 1) & ~1, x, y, p;
    if (!(line = malloc((size_t)bpl * 2 + 2)))
        return 0;
    memset(head, 0, sizeof head);
    head[0] = 0x0A, head[1] = 5, head[2] = 1, head[3] = 8;
    head[8] = (unsigned char)(w - 1), head[9] = (unsigned char)((w - 1) >> 8);
    head[10] = (unsigned char)(h - 1), head[11] = (unsigned char)((h - 1) >> 8);
    head[12] = 72, head[14] = 72;               /* (dots an inch, across and down) */
    head[65] = 3;                               /* planes */
    head[66] = (unsigned char)bpl, head[67] = (unsigned char)(bpl >> 8);
    head[68] = 1;                               /* a colour picture */
    put(f, head, sizeof head);
    for (y = 0; y < h && *f; y++)
        for (p = 0; p < 3; p++) {
            int n = 0;
            for (x = 0; x < bpl;) {
                unsigned char c = x < w ? rgb[((size_t)y * w + x) * 3 + p] : 0;
                int run = 1;
                while (run < 63 && x + run < bpl && (x + run < w ? rgb[((size_t)y * w + x + run) * 3 + p] : 0) == c)
                    run++;
                if (run > 1 || (c & 0xC0) == 0xC0)
                    line[n++] = (unsigned char)(0xC0 | run);
                line[n++] = c;
                x += run;
            }
            put(f, line, n);
        }
    free(line);
    return *f != NULL;
}

int pic_can_write(const char *name) { return kind_of(name) != 0; }

int pic_can_write8(const char *name) { return kind_of(name) == 2 || kind_of(name) == 4; }

/* PCX, 8 bits: one plane of palette places, run-length coded as the 24 bits' are, then 0Ch and the palette's 256
   colours. BMP, 8 bits: its two headers, the colours (blue, green, red, 0), the rows from the bottom up, each
   made a multiple of four bytes. */
int pic_write8(const char *path, const unsigned char *idx, int w, int h, const unsigned *pal, int n)
{
    int kind = kind_of(path), bpl = kind == 4 ? (w + 1) & ~1 : (w + 3) & ~3, x, y, i, ok = 1;
    unsigned char *line, head[128];
    FILE *f;
    if (kind != 2 && kind != 4)
        return -2;
    if (n < 1 || n > 256 || !(line = malloc((size_t)bpl * 2 + 2)))
        return -3;
    if (!(f = gui_fopen(path, "wb"))) {
        free(line);
        return -1;
    }
    memset(head, 0, sizeof head);
    if (kind == 4) {
        head[0] = 0x0A, head[1] = 5, head[2] = 1, head[3] = 8;
        head[8] = (unsigned char)(w - 1), head[9] = (unsigned char)((w - 1) >> 8);
        head[10] = (unsigned char)(h - 1), head[11] = (unsigned char)((h - 1) >> 8);
        head[12] = 72, head[14] = 72;
        head[65] = 1;
        head[66] = (unsigned char)bpl, head[67] = (unsigned char)(bpl >> 8);
        head[68] = 1;
        put(&f, head, 128);
        for (y = 0; y < h && f; y++) {
            const unsigned char *row = idx + (size_t)y * w;
            int k = 0;
            for (x = 0; x < bpl;) {
                unsigned char c = x < w ? row[x] : 0;
                int run = 1;
                while (run < 63 && x + run < bpl && (x + run < w ? row[x + run] : 0) == c)
                    run++;
                if (run > 1 || (c & 0xC0) == 0xC0)
                    line[k++] = (unsigned char)(0xC0 | run);
                line[k++] = c;
                x += run;
            }
            put(&f, line, k);
        }
        line[0] = 0x0C;
        put(&f, line, 1);
        for (i = 0; i < 256 && f; i++) {
            unsigned c = i < n ? pal[i] : 0;
            head[0] = (unsigned char)(c >> 16), head[1] = (unsigned char)(c >> 8), head[2] = (unsigned char)c;
            put(&f, head, 3);
        }
    } else {
        unsigned long data = 14 + 40 + (unsigned long)n * 4, size = data + (unsigned long)bpl * h;
        static const int at[] = { 2, 10, 14, 18, 22, 26, 34, 46 };      /* (where the header's numbers go) */
        unsigned long v[8];
        v[0] = size, v[1] = data, v[2] = 40, v[3] = (unsigned long)w, v[4] = (unsigned long)h, v[5] = 1 | 8ul << 16;
        v[6] = (unsigned long)bpl * h, v[7] = (unsigned long)n;
        head[0] = 'B', head[1] = 'M';
        for (i = 0; i < 8; i++)
            head[at[i]] = (unsigned char)v[i], head[at[i] + 1] = (unsigned char)(v[i] >> 8),
            head[at[i] + 2] = (unsigned char)(v[i] >> 16), head[at[i] + 3] = (unsigned char)(v[i] >> 24);
        head[38] = head[42] = 0x13, head[39] = head[43] = 0x0B;  /* (2835 dots a metre: 72 an inch) */
        put(&f, head, 54);
        for (i = 0; i < n && f; i++) {
            unsigned char q[4];
            q[0] = (unsigned char)pal[i], q[1] = (unsigned char)(pal[i] >> 8), q[2] = (unsigned char)(pal[i] >> 16), q[3] = 0;
            put(&f, q, 4);
        }
        memset(line, 0, (size_t)bpl);
        for (y = h - 1; y >= 0 && f; y--) {
            memcpy(line, idx + (size_t)y * w, (size_t)w);
            put(&f, line, bpl);
        }
    }
    free(line);
    if (!f || fclose(f) != 0)
        ok = 0;
    if (!ok) {
        gui_unlink(path);
        return -1;
    }
    return 0;
}

int pic_write(const char *path, const unsigned *px, int w, int h, int quality)
{
    int kind = kind_of(path), ok = 0;
    size_t i, all = (size_t)w * (size_t)h;
    unsigned char *rgb;
    FILE *f;
    if (!kind)
        return -2;
    if (!(rgb = malloc(all * 3)))
        return -3;
    for (i = 0; i < all; i++)
        rgb[i * 3] = (unsigned char)(px[i] >> 16), rgb[i * 3 + 1] = (unsigned char)(px[i] >> 8),
        rgb[i * 3 + 2] = (unsigned char)px[i];
    if (!(f = gui_fopen(path, "wb"))) {
        free(rgb);
        return -1;
    }
    if (kind == 1)
        ok = stbi_write_png_to_func(put, &f, w, h, 3, rgb, w * 3);
    else if (kind == 2)
        ok = stbi_write_bmp_to_func(put, &f, w, h, 3, rgb);
    else if (kind == 4)
        ok = pcx_write(&f, rgb, w, h);
    else
        ok = stbi_write_jpg_to_func(put, &f, w, h, 3, rgb, quality > 0 && quality <= 100 ? quality : 90);
    free(rgb);
    if (!f) {                                   /* (cut short: nothing of it is left) */
        gui_unlink(path);
        return -1;
    }
    if (fclose(f) != 0 || !ok) {
        gui_unlink(path);
        return -1;
    }
    return 0;
}
