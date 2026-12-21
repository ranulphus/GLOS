/* The UI's fonts in three sizes (toolkit 2, step C1b; docs/v1/toolkit-2.md 6) and their smoothing (M10 step G;
 * include/glos/gfx.h struct gfx_aa).
 *
 * The normal size is built into the program (kernel/gfx/fonts: DejaVu at 11 pixels). The small and the large one
 * (9 and 14 pixels) are in FONTS.DAT beside the program (tools/mkfont.py --chunk, `make fonts`), read when the
 * theme's text size asks for them; without the file the normal size stays.
 *
 * gui_font, gui_bold and gui_mono point at three slots of this file's, the same three from gui_init on: the UI's
 * face, the UI's bold and the mono face. What the theme's text size and face (2.27: a mono theme's UI is the mono
 * font, its bold too), or a style's scope, change is the slots' contents: a font struct copied in (its glyphs and
 * bitmaps are pointers, shared). A widget or an app that keeps one of the pointers keeps "the UI's font", whatever
 * size and face it comes to be.
 *
 * With [display] font_smoothing on, SMOOTH.DAT (--smooth) gives the fonts in force their glyphs' coverage, which
 * the 2D library blends at 16 and 32 bits. It matches a list's entry by the font's address: the list has one for
 * each slot, with the coverage of the font the slot holds, made again when the contents change. A file that
 * doesn't match the fonts the program has (another build's) is left alone: text stays 1-bit.
 *
 * (Parity plan S1, docs/v1/toolkit-parity-plan.md 6) A style's scope (style.c) writes another face and size into
 * the slots while a styled widget is drawn, measured or sent an event, and puts them back after: gui_fonts_style,
 * gui_fonts_save and gui_fonts_load. The smoothing list follows it: the coverage of each size a style asks for is
 * read once (cov[]) and kept, and a scope gives the 2D library a list of its own (a pointer switched).
 *
 * (Parity plan R1) A style with a size in pixels, or a scaled font's face, puts scaled fonts in the slots (scaled.c,
 * through gui_scaled_ops: the face, its bold, mono in the same style, at the size); their smoothing is their own
 * coverage, which scaled.c makes with their glyphs. Every smoothing list ends with gui_aa_scaled, after which scaled.c
 * links each scaled font's coverage by its own address, so a scaled font an app or a label holds is smoothed whatever
 * list is in force. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "guiint.h"

static struct gfx_font slot[3];         /* the UI's face, its bold, mono: gui_font, gui_bold and gui_mono (fixed);
                                           their contents the fonts in force */
static struct gfx_font other[3][3];     /* [size][which], from FONTS.DAT (sizes 0 and 2); name NULL: not read */
static const char *const which[3] = { "ui", "bold", "mono" };
static char folder[280];                /* the program's, to its last backslash */
static struct gfx_aa aa[3];             /* the smoothing of the slots as the theme has them (the base) */
static const struct gfx_aa *aa_on;      /* the list the 2D library has now (aa's, a scope's, or NULL) */
static int base_size = 1;               /* the size in force without a scope: gui_theme.text's, or 1 */
static int base_kind[3] = { 0, 1, 2 };  /* what each slot holds without a scope (0 sans, 1 bold, 2 mono): the
                                           theme's face's (a mono theme's: mono in all three) */
static int smoothing;                   /* [display] font_smoothing on (when the theme last changed) */
static struct {                         /* SMOOTH.DAT's coverage by [size][which], read once a size is wanted */
    const struct gfx_aa_glyph *glyph;
    const unsigned char *bits;
    void *raw;
    int tried;
} cov[3][3];
static struct gui_fontstate base_fs;    /* the fonts as the theme has them (a base scope's: style.c) */
struct gfx_aa gui_aa_scaled;            /* (R1) every smoothing list's end: its own font NULL (never matched); the scaled
                                           fonts' coverage linked after it (scaled.c) */
const struct gui_scaled_ops *gui_scaled_ops;    /* (R1) scaled.c's, once a program uses scaled fonts; NULL before */

int gui_fonts_smoothing(void) { return smoothing; }

const struct gfx_aa *gui_fonts_aa(void) { return aa_on; }

static unsigned le32(const unsigned char *p)
{
    return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static unsigned le16(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }

static FILE *open_beside(const char *name)
{
    char path[320];
    snprintf(path, sizeof path, "%s%s", folder[0] ? folder : "C:\\GLOS\\", name);
    return gui_fopen(path, "rb");
}

void *gui_open_beside(const char *name) { return open_beside(name); }

/* FONTS.DAT's fonts of one size: 1 if all three are there. */
static int load_size(int size)
{
    FILE *f = open_beside("FONTS.DAT");
    unsigned char h[64];
    if (!f)
        return 0;
    if (fread(h, 1, 8, f) != 8 || memcmp(h, "GLOSFN1\n", 8)) {
        fclose(f);
        return 0;
    }
    while (fread(h, 1, sizeof h, f) == sizeof h) {
        unsigned nmore = le16(h + 52), nglyphs = le32(h + 56), nbits = le32(h + 60), i;
        unsigned long rest = (unsigned long)nglyphs * 8 + (unsigned long)nmore * 8 + ((nbits + 3) & ~3u);
        struct gfx_font *fn = NULL;
        unsigned char *raw;
        struct gfx_glyph *g;
        struct gfx_range *r;
        char *name;
        h[31] = h[39] = 0;
        if (nglyphs > 65536 || nmore > 256 || nbits > 0x100000)
            break;
        for (i = 0; i < 3; i++)
            if ((int)le32(h + 40) == size && !strcmp((char *)h + 32, which[i]) && !other[size][i].name)
                fn = &other[size][i];
        if (!fn) {
            if (fseek(f, (long)rest, SEEK_CUR) != 0)
                break;
            continue;
        }
        raw = malloc(rest);
        g = malloc(nglyphs * sizeof *g);
        r = malloc((nmore ? nmore : 1) * sizeof *r);
        name = malloc(32);
        if (!raw || !g || !r || !name || fread(raw, 1, rest, f) != rest) {
            free(raw), free(g), free(r), free(name);
            break;
        }
        for (i = 0; i < nglyphs; i++) {
            g[i].at = le32(raw + i * 8), g[i].width = raw[i * 8 + 4], g[i].advance = raw[i * 8 + 5];
            g[i].left = (signed char)raw[i * 8 + 6];
        }
        for (i = 0; i < nmore; i++) {
            const unsigned char *p = raw + nglyphs * 8 + i * 8;
            r[i].first = (unsigned short)le16(p), r[i].count = (unsigned short)le16(p + 2);
            r[i].at = (unsigned short)le16(p + 4);
        }
        memcpy(name, h, 32);
        fn->height = h[44], fn->ascent = h[45];
        fn->first = (unsigned short)le16(h + 46), fn->count = (unsigned short)le16(h + 48);
        fn->missing = (unsigned short)le16(h + 50);
        fn->glyph = g;
        fn->bits = raw + nglyphs * 8 + nmore * 8;       /* (raw is kept: the bitmaps, from now on) */
        fn->more = nmore ? r : NULL, fn->nmore = (unsigned short)nmore;
        if (!nmore)
            free(r);
        fn->name = name;
    }
    fclose(f);
    return other[size][0].name && other[size][1].name && other[size][2].name;
}

static const struct gfx_font *built_of(int which)
{
    static const struct gfx_font *const built[3] = { &gfx_font_ui, &gfx_font_bold, &gfx_font_mono };
    return built[which];
}

/* Size `size`'s three fonts: 1 if they are there (the normal size always; the others from FONTS.DAT). */
static int size_ready(int size)
{
    if (size == 1)
        return 1;
    return (other[size][0].name && other[size][1].name && other[size][2].name) || load_size(size);
}

static const struct gfx_font *font_at(int size, int which) { return size == 1 ? built_of(which) : &other[size][which]; }

static void smooth_set(const struct gfx_aa *list)
{
    aa_on = list;
    gfx_smooth(list);
}

/* SMOOTH.DAT's coverage for size `size`'s three fonts, read once (each matched by its name and glyphs' count; one the
   file doesn't have, or has for another build, stays 1-bit). */
static void cov_load(int size)
{
    unsigned char h[40];
    FILE *f;
    int i, k = 0;
    for (i = 0; i < 3; i++)
        k += cov[size][i].tried;
    if (k == 3)
        return;
    for (i = 0; i < 3; i++)
        cov[size][i].tried = 1;
    if (!size_ready(size) || !(f = open_beside("SMOOTH.DAT")))
        return;
    if (fread(h, 1, 8, f) != 8 || memcmp(h, "GLOSAA1\n", 8)) {
        fclose(f);
        return;
    }
    while (fread(h, 1, sizeof h, f) == sizeof h) {
        unsigned n = le32(h + 32), nbits = le32(h + 36), j;
        unsigned long rest = (unsigned long)n * 8 + nbits;
        const struct gfx_font *fn = NULL;
        unsigned char *raw;
        struct gfx_aa_glyph *g;
        h[31] = 0;
        if (n > 65536 || nbits > 0x400000)
            break;
        for (i = 0; i < 3; i++) {
            fn = font_at(size, i);
            if (!cov[size][i].glyph && !strcmp(fn->name, (char *)h) && fn->missing + 1u == n)
                break;
        }
        if (i == 3) {
            if (fseek(f, (long)rest, SEEK_CUR) != 0)
                break;
            continue;
        }
        raw = malloc(rest);
        g = malloc(n * sizeof *g);
        if (!raw || !g || fread(raw, 1, rest, f) != rest) {
            free(raw), free(g);
            break;
        }
        for (j = 0; j < n; j++) {
            g[j].at = le32(raw + j * 8), g[j].width = raw[j * 8 + 4], g[j].left = (signed char)raw[j * 8 + 5];
            if (g[j].at + (g[j].width + 1u) / 2 * fn->height > nbits)
                break;
        }
        if (j < n) {                            /* (not this font's after all) */
            free(raw), free(g);
            continue;
        }
        cov[size][i].glyph = g, cov[size][i].bits = raw + n * 8, cov[size][i].raw = raw;
    }
    fclose(f);
}

static void cov_free(int size)
{
    int i;
    for (i = 0; i < 3; i++) {
        free(cov[size][i].raw);
        free((void *)cov[size][i].glyph);
        cov[size][i].raw = NULL, cov[size][i].glyph = NULL, cov[size][i].bits = NULL, cov[size][i].tried = 0;
    }
}

/* The smoothing list for the slots holding size `size`'s fonts kind[0..2] (0 sans, 1 bold, 2 mono): in list (the
   caller's room, kept while it is in force), an entry for each slot's address with the coverage of the font it
   holds. The list's head, or NULL (smoothing off, or no coverage). */
static const struct gfx_aa *cov_list(int size, const int kind[3], struct gfx_aa list[3])
{
    int i, k = 0;
    if (!smoothing)
        return NULL;
    cov_load(size);
    for (i = 0; i < 3; i++)
        if (cov[size][kind[i]].glyph) {
            list[k].font = &slot[i], list[k].glyph = cov[size][kind[i]].glyph, list[k].bits = cov[size][kind[i]].bits;
            list[k].next = k ? &list[k - 1] : &gui_aa_scaled;  /* (R1: the scaled fonts' after them) */
            k++;
        }
    return k ? &list[k - 1] : &gui_aa_scaled;
}

/* The slots' contents: size `size`'s fonts kind[0..2]. */
static void fill(int size, const int kind[3])
{
    int i;
    for (i = 0; i < 3; i++)
        slot[i] = *font_at(size, kind[i]);
}

/* SMOOTH.DAT's coverage for the fonts in force, if [display] font_smoothing is on. (Since S1 the coverage of every
   size read is kept, for styles' scopes; a change of the base size drops the others' when no scope is in force.) */
static void smooth(void)
{
    char v[8];
    int s;
    smooth_set(NULL);
    if (!gui_scope_depth())
        for (s = 0; s < 3; s++)
            if (s != base_size)
                cov_free(s);
    smoothing = glos_setting_get("display", "font_smoothing", v, sizeof v, 0) == 0 && !strcmp(v, "on");
    if (gui_scaled_ops)                         /* (R1: the scaled fonts' glyphs made with their coverage, or not) */
        gui_scaled_ops->smoothing(smoothing);
    smooth_set(cov_list(base_size, base_kind, aa));
}

static void snap(void)
{
    gui_fonts_save(&base_fs);
}

/* The fonts of the theme's text size (gui_theme.text: 0 small, 1 normal, 2 large) and face (gui_theme.face) put in
   force: the slots' contents, and their smoothing. gui_font, gui_bold and gui_mono point at the slots from the first
   call on (gui_init's) and never elsewhere. */
void gui_fonts_apply(void)
{
    int size = gui_theme.text == 0 || gui_theme.text == 2 ? gui_theme.text : 1;
    int mono = gui_theme.face == GLOS_FACE_MONO;        /* (2.27: a theme's UI in the mono face: Terminal's) */
    if (size != 1 && !size_ready(size))
        size = 1;                               /* (no FONTS.DAT beside the program: the normal size) */
    if (slot[0].name && size == base_size && (base_kind[0] == 2) == mono) {
        snap();
        return;                                 /* (as they are: neither the size nor the face changed) */
    }
    base_size = size;
    base_kind[0] = mono ? 2 : 0, base_kind[1] = mono ? 2 : 1, base_kind[2] = 2;
    fill(size, base_kind);
    gui_font = &slot[0], gui_bold = &slot[1], gui_mono = &slot[2];
    smooth();
    snap();
}

/* (style.c's: a scope's fonts) The fonts in force (the slots' contents and their smoothing list), kept and put
   back; and the theme's own. */
void gui_fonts_save(struct gui_fontstate *f)
{
    memcpy(f->cur, slot, sizeof slot);
    f->aa = aa_on;
}

void gui_fonts_load(const struct gui_fontstate *f)
{
    memcpy(slot, f->cur, sizeof slot);
    if (aa_on != f->aa)
        smooth_set(f->aa);
}

int gui_fonts_base(struct gui_fontstate *f)
{
    if (!base_fs.cur[0].name)                   /* (none yet: gui_init not called) */
        return 0;
    *f = base_fs;
    return 1;
}

/* (R1) A scaled style's fonts put in force: the face (a bitmap one's counterpart, or a family with style bits) at px
   pixels in the UI's slot, its bold in the bold one, mono in the face's style in mono's; their smoothing (each
   scaled font's coverage, by the slot's address) in `list`. 0: not there (no PDFFONTS.DAT, no memory), nothing
   changed. */
static int scaled_style(int face, int px, struct gfx_aa list[3])
{
    const struct gfx_font *f[3];
    unsigned style = 0;
    int family = GUI_FAMILY_SANS, i;
    if (face == GUI_FONT_THEME)
        family = base_kind[0] == 2 ? GUI_FAMILY_MONO : GUI_FAMILY_SANS;
    else if (face == GUI_FONT_BOLD)
        style = GUI_FS_BOLD;
    else if (face == GUI_FONT_MONO)
        family = GUI_FAMILY_MONO;
    else if (face != GUI_FONT_SANS)
        family = face & ~(GUI_FS_BOLD | GUI_FS_ITALIC), style = (unsigned)face & (GUI_FS_BOLD | GUI_FS_ITALIC);
    if (!gui_scaled_ops)                        /* (none linked: stylefont.c links them for a style that wants them) */
        return 0;
    f[0] = gui_scaled_ops->font(family, style, px);
    f[1] = gui_scaled_ops->font(family, style | GUI_FS_BOLD, px);
    f[2] = gui_scaled_ops->font(GUI_FAMILY_MONO, style, px);
    if (!f[0] || !f[1] || !f[2])
        return 0;
    for (i = 0; i < 3; i++) {
        const struct gfx_aa *a = gui_scaled_ops->aa(f[i]);
        slot[i] = *f[i];
        list[i].font = &slot[i], list[i].glyph = a->glyph, list[i].bits = a->bits;
        list[i].next = i ? &list[i - 1] : &gui_aa_scaled;
    }
    smooth_set(smoothing ? &list[2] : NULL);
    return 1;
}

/* A style's fonts put in force: the face (GUI_FONT_SANS, _BOLD, _MONO; GUI_FONT_THEME: as the theme has it) at the
   theme's text size and `step` more (-1 to +2, kept within the three sizes there are; without FONTS.DAT the size in
   force). The UI's slot holds the face, its bold's the face's bold (mono's is mono), mono's mono, each of the size:
   every widget keeping gui_font or gui_bold (a label made before, or under a mono theme) draws in the face. Their
   smoothing list goes in `list` (the caller's, kept while they are in force). (R1) With px, or a scaled font's face
   (GUI_FAMILY_ with GUI_FS_ bits), scaled fonts: at px pixels, or a step's (9, 11, 14); without them the nearest
   bitmap face (serif is sans) and size. */
void gui_fonts_style(int face, int step, int px, struct gfx_aa list[3])
{
    static const int step_px[3] = { 9, 11, 14 };        /* (the bitmap sizes' pixels to the em: DejaVu's) */
    int size = base_size + step, kind[3];
    if (size < 0)
        size = 0;
    if (size > 2)
        size = 2;
    if (px || face > GUI_FONT_MONO) {
        if (scaled_style(face, px ? px : step_px[size], list))
            return;
        if (px)                                 /* (no scaled fonts: the bitmap size nearest) */
            size = px <= 10 ? 0 : px <= 12 ? 1 : 2;
        if (face > GUI_FONT_MONO)
            face = (face & ~(GUI_FS_BOLD | GUI_FS_ITALIC)) == GUI_FAMILY_MONO ? GUI_FONT_MONO
                   : face & GUI_FS_BOLD ? GUI_FONT_BOLD : GUI_FONT_SANS;
    }
    if (!size_ready(size))
        size = base_size;
    if (face == GUI_FONT_THEME) {
        kind[0] = base_kind[0], kind[1] = base_kind[1];
    } else {
        kind[0] = face == GUI_FONT_BOLD ? 1 : face == GUI_FONT_MONO ? 2 : 0;
        kind[1] = face == GUI_FONT_MONO ? 2 : 1;
    }
    kind[2] = 2;
    fill(size, kind);
    smooth_set(cov_list(size, kind, list));
}

/* (toolkit 2, step C6) A font by face (GUI_FONT_SANS, _BOLD, _MONO) and size (0 small, 1 normal, 2 large), for an
   app's own text: NULL if that size isn't there (no FONTS.DAT beside the program). */
const struct gfx_font *gui_font_get(int face, int size)
{
    if (face < 0 || face > 2 || size < 0 || size > 2)
        return NULL;
    if (size == 1)
        return built_of(face);
    if (!other[size][face].name && !load_size(size))
        return NULL;
    return other[size][face].name ? &other[size][face] : NULL;
}

/* (gui_label_fit, 2026-12-20) The font steps' sizes in pixels to the em: 14 and a quarter more or less a step,
   rounded (round(14 * 1.25^n)): the bitmap sizes' 9, 11 and 14, and the Calculator's display's 18 and 22. */
static const unsigned char steps_px[] = { 4, 5, 6, 7, 9, 11, 14, 18, 22, 27, 34, 43, 53, 67, 83, 104, 130, 163 };

/* f's face a step smaller, none smaller than min pixels to the em: NULL if there is none (at min, no smaller size,
   or a font the toolkit can't tell: an app's own). A scaled font (gui_font_scaled's, or a slot's copy of one: known by
   its glyphs) goes to the same face at the largest step below its size; a bitmap face (gui_font_get's, or a slot's
   copy) to its next smaller size of the three, FONTS.DAT's (9, 11, 14 pixels). */
const struct gfx_font *gui_font_smaller(const struct gfx_font *f, int min)
{
    static const int size_px[3] = { 9, 11, 14 };
    int family, px, size, which, i;
    unsigned style;
    if (!f)
        return NULL;
    if (gui_scaled_ops && gui_scaled_ops->spec(f, &family, &style, &px)) {
        for (i = (int)sizeof steps_px - 1; i >= 0 && steps_px[i] >= px; i--)
            ;
        return i >= 0 && steps_px[i] >= min ? gui_scaled_ops->font(family, style, steps_px[i]) : NULL;
    }
    for (size = 0; size < 3; size++)
        for (which = 0; which < 3; which++) {
            const struct gfx_font *b = size == 1 ? built_of(which) : other[size][which].name ? &other[size][which] : NULL;
            if (b && b->glyph == f->glyph)
                return size && size_px[size - 1] >= min ? gui_font_get(which, size - 1) : NULL;
        }
    return NULL;
}

void gui_fonts_start(const char *argv0)
{
    char *p;
    snprintf(folder, sizeof folder, "%s", argv0 ? argv0 : "");
    for (p = folder; *p; p++)
        if (*p == '/')
            *p = '\\';
    if ((p = strrchr(folder, '\\')) != NULL)
        p[1] = 0;
    else
        snprintf(folder, sizeof folder, "C:\\GLOS\\");  /* (the host's: its drive C) */
    gui_fonts_apply();
}
