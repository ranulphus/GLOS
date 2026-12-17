/* The TrueType faces GLOS installs (docs/v1/toolkit-parity-plan.md 1, step R1): PDFFONTS.DAT beside the program,
 * "GPDF", how many, then where each lies and how long it is, family * 4 + bold * 2 + italic (tools/mkpdffonts.py
 * --pack): Sans, Serif and Mono, each regular, italic, bold and bold italic. A face's bytes are read when first asked
 * for and kept for the program's life, under the C library's lock (gui_libc_hook): the toolkit's scaled fonts
 * (scaled.c) and the PDF Viewer's stand-ins (apps/pdf/pdf.c, its page drawn ahead in a task) share them. A file of
 * its own (not scaled.c's) so that a program that only wants the bytes, the PDF Viewer, doesn't link the scaled
 * fonts. */
#include <stdio.h>

#include "guiint.h"

static struct {
    unsigned char *bytes;
    unsigned long len;
    int tried;
} face[12];

static unsigned le32(const unsigned char *p)
{
    return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

const unsigned char *gui_font_face(int family, unsigned style, unsigned long *len)
{
    int fn = family == GUI_FAMILY_SANS ? 0 : family == GUI_FAMILY_SERIF ? 1 : family == GUI_FAMILY_MONO ? 2 : -1, i;
    const unsigned char *b = NULL;
    unsigned long n = 0;
    if (fn >= 0 && !(style & ~(unsigned)(GUI_FS_BOLD | GUI_FS_ITALIC))) {
        i = fn * 4 + (style & GUI_FS_BOLD ? 2 : 0) + (style & GUI_FS_ITALIC ? 1 : 0);
        if (gui_libc_hook)
            gui_libc_hook(1);
        if (!face[i].tried) {                   /* (once: a face that isn't there isn't looked for again) */
            unsigned char head[8 + 12 * 8], *bytes;
            FILE *f = gui_open_beside("PDFFONTS.DAT");
            face[i].tried = 1;
            if (f) {
                if (fread(head, 1, sizeof head, f) == sizeof head && !memcmp(head, "GPDF", 4) && le32(head + 4) >= 12) {
                    unsigned long at = le32(head + 8 + 8 * i), size = le32(head + 12 + 8 * i);
                    if (size && size < (1ul << 20) && fseek(f, (long)at, SEEK_SET) == 0 && (bytes = malloc(size)) != NULL) {
                        if (fread(bytes, 1, size, f) == size)
                            face[i].bytes = bytes, face[i].len = size;
                        else
                            free(bytes);
                    }
                }
                fclose(f);
            }
        }
        b = face[i].bytes, n = face[i].len;
        if (gui_libc_hook)
            gui_libc_hook(0);
    }
    if (len)
        *len = n;
    return b;
}
