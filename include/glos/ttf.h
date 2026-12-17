/* TrueType fonts read (sdk/gui/ttf.c): a glyph's outline, its advance, and which glyph a character is. GLOS's own
   reader, for the PDF Viewer's text (phase F: the fonts PDFs embed, and the stand-ins GLOS brings, PDFFONTS.DAT from
   apps/pdf/fonts) and, since the parity plan's R1 (docs/v1/toolkit-parity-plan.md 1), the toolkit's scaled fonts
   (gui_font_scaled, which rasterises the stand-ins). A PDF's font is whatever its writer put there, and every number
   in it is checked here against the table it lies in (stb_truetype, which the plan named, says of itself that it is
   not for fonts one cannot trust). Part of the toolkit (libgui.a, GUI.SHL's exports).

   (docs/v1/shared-toolkit-plan.md 5.4) struct ttf and struct ttf_sink are the app's: it allocates them, the reader
   fills and reads them. Frozen, size and layout; more is a new structure and a new function. */
#ifndef GLOS_TTF_H
#define GLOS_TTF_H
#ifdef __cplusplus
extern "C" {
#endif

struct ttf {
    const unsigned char *d;             /* the font's bytes: the caller's, kept as long as this is used */
    unsigned long n;
    unsigned long glyf, glyf_len, loca, loca_len, hmtx, hmtx_len;
    unsigned long map_unicode, map_symbol, map_mac;     /* character maps found (0: not there), their lengths after */
    unsigned long len_unicode, len_symbol, len_mac;
    unsigned glyphs, long_loca, advances, em;
    int ascent, descent, gap;           /* (R1) hhea's, in the font's units: above the baseline, below it (a positive
                                           number) and between lines; all 0 without hhea */
};

/* What draws an outline: its pieces in the font's units (y up). TrueType's curves have one control point; the
   PostScript kinds of font (apps/shared/psfont.c) have two, and a sink that is to draw those has `cubic` too. */
struct ttf_sink {
    void (*move)(void *ctx, double x, double y);
    void (*line)(void *ctx, double x, double y);
    void (*curve)(void *ctx, double cx, double cy, double x, double y);
    void *ctx;
    void (*cubic)(void *ctx, double ax, double ay, double bx, double by, double x, double y);
};

int ttf_open(struct ttf *t, const unsigned char *data, unsigned long n);       /* 0, or -1: no font to be read */
/* The glyph of a character by one of the font's maps: 0 where it has none (glyph 0 is "no such character"). */
unsigned ttf_by_unicode(const struct ttf *t, unsigned long code);
unsigned ttf_by_symbol(const struct ttf *t, unsigned code);     /* (3,0): the code, or F000h and the code */
unsigned ttf_by_mac(const struct ttf *t, unsigned code);        /* (1,0) */
/* (R1) The first character after `after` that the Unicode map gives a glyph (one ttf_by_unicode doesn't answer 0
   for), or 0: none. From 0 on, the font's characters in order. */
unsigned long ttf_next_code(const struct ttf *t, unsigned long after);
int ttf_advance(const struct ttf *t, unsigned glyph);           /* in the font's units (t->em to the em) */
/* A glyph's outline given to the sink, each contour closed by its last piece. 0; -1: no such glyph, damaged (what
   was given before the damage stays given), or no memory for its points. One outline at a time: the points are the
   reader's, kept between calls. */
int ttf_outline(const struct ttf *t, unsigned glyph, const struct ttf_sink *s);

#ifdef __cplusplus
}
#endif
#endif
