/* rtext_test.c - the toolkit's rich text (make host-test; docs/v1/toolkit-parity-plan.md 1). Step R1's part: the
 * scaled fonts (sdk/gui/scaled.c, sdk/gui/ttf.c) against the PDF Viewer's own drawing.
 *
 * The twelve faces come from PDFFONTS.DAT beside the program (gui_font_face), and are the files apps/pdf/fonts packs.
 * A font's height and ascent are the face's ascender and descender at its size, rounded up. For four faces at sizes
 * from 9 to 32 pixels, a row of letters (A, g, an e acute, &, @, W, %) is drawn twice: by the PDF Viewer's code
 * (apps/shared/pdfdraw.c: a page whose standard fonts, Helvetica, Times and Courier, are drawn in the same faces, each
 * letter placed on a whole pixel) and by gfx_text in the scaled font at the same places. Each pixel's coverage is the
 * viewer's to within a sixteenth (both quantised), smoothed; in 1 bit, the pixels at least half covered; and each
 * letter's advance is the viewer's step rounded. The cache: a budget refused outside its bounds and above the size
 * it was made, the glyphs used least recently dropped when it is full (never those of the text being drawn), glyphs
 * moved by packing drawn the same, a text larger than the cache drawn in part with nothing broken, and the smoothing
 * turned off and on making them again. Styles: a size in pixels and a scaled face put scaled fonts in the UI's slots
 * (the face, its bold, mono), drawn as the font itself draws them.
 *
 *     rtext_test             (GLOS_HOST_DRIVES: C:\GLOS with PDFFONTS.DAT, FONTS.DAT and SMOOTH.DAT)
 *     rtext_test nofaces     (... without PDFFONTS.DAT: no scaled font, a style falls back to the bitmap faces)
 *
 * It prints the time a glyph takes to rasterise on this machine, at four sizes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <glos/gui.h>
#include <glos/ttf.h>

#include "../../sdk/gui/guiint.h"
#include "../../apps/shared/pdfdraw.h"
#include "../../apps/shared/pdffont.h"

void glosshim_unit(int bpp);

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { printf("rtext_test: FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); \
                                                printf("\n"); fails++; } } while (0)

/* ---- a PDF page made here: letters of one standard font, each placed on a whole pixel */

static char pdf[16384];
static unsigned long pdf_len;

static unsigned long mem_read(void *ctx, unsigned long at, void *buf, unsigned long n)
{
    (void)ctx;
    if (at >= pdf_len)
        return 0;
    if (n > pdf_len - at)
        n = pdf_len - at;
    memcpy(buf, pdf + at, n);
    return n;
}

/* A page w by h points with the codes (WinAnsiEncoding) of `text` in font `base` at size px, letter i's origin at
   (x0 + i * step, the baseline at `base_y` from the top). */
static void make_pdf(const char *font, int px, const unsigned char *text, int n, int x0, int step, int base_y, int w, int h)
{
    unsigned long at[6];
    char content[4096];
    int k = 0, i, o;
    for (i = 0; i < n; i++)
        k += snprintf(content + k, sizeof content - (size_t)k, "BT /F1 %d Tf 1 0 0 1 %d %d Tm <%02X> Tj ET\n", px,
                      x0 + i * step, h - base_y, text[i]);
    pdf_len = (unsigned long)snprintf(pdf, sizeof pdf, "%%PDF-1.4\n");
    for (o = 1; o <= 5; o++) {
        at[o] = pdf_len;
        if (o == 1)
            pdf_len += (unsigned long)sprintf(pdf + pdf_len, "1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n");
        else if (o == 2)
            pdf_len += (unsigned long)sprintf(pdf + pdf_len, "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 >> endobj\n");
        else if (o == 3)
            pdf_len += (unsigned long)sprintf(pdf + pdf_len, "3 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 %d %d] "
                                              "/Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >> endobj\n", w, h);
        else if (o == 4)
            pdf_len += (unsigned long)sprintf(pdf + pdf_len, "4 0 obj << /Length %d >> stream\n%sendstream endobj\n", k,
                                              content);
        else
            pdf_len += (unsigned long)sprintf(pdf + pdf_len, "5 0 obj << /Type /Font /Subtype /Type1 /BaseFont /%s "
                                              "/Encoding /WinAnsiEncoding >> endobj\n", font);
    }
    k = (int)pdf_len;
    pdf_len += (unsigned long)sprintf(pdf + pdf_len, "xref\n0 6\n0000000000 65535 f \n");
    for (o = 1; o <= 5; o++)
        pdf_len += (unsigned long)sprintf(pdf + pdf_len, "%010lu 00000 n \n", at[o]);
    pdf_len += (unsigned long)sprintf(pdf + pdf_len, "trailer << /Size 6 /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n", k);
}

static const unsigned char *faces(int family, int bold, int italic, unsigned long *len)
{
    return gui_font_face(GUI_FAMILY_SANS + family * (GUI_FAMILY_SERIF - GUI_FAMILY_SANS),
                         (bold ? GUI_FS_BOLD : 0) | (italic ? GUI_FS_ITALIC : 0), len);
}

/* ---- the comparison */

static unsigned *ours;                  /* gfx_text's page: 00RRGGBBh, w a row */
static struct gfx_surface surf;
static struct pdf_canvas cv;            /* the viewer's */

static void pages(int w, int h)
{
    free(ours), free(cv.px);
    ours = malloc((size_t)w * (size_t)h * 4), cv.px = malloc((size_t)w * (size_t)h * 4);
    memset(ours, 0xFF, (size_t)w * (size_t)h * 4), memset(cv.px, 0xFF, (size_t)w * (size_t)h * 4);
    cv.w = w, cv.h = h;
    gfx_init(&surf, ours, w, h, (unsigned)w * 4, &gfx_fmt888);
}

/* The viewer's coverage at a pixel, in 256ths (pdfdraw.c's blend of black over white: 255 - ceil(255 a / 256)). */
static int pdf_a(unsigned px)
{
    int v = (int)(px >> 8 & 255), a;
    for (a = 0; a <= 256; a++)
        if (255 - (255 * a + 255) / 256 == v)
            return a;
    return -1;
}

/* Ours in fifteenths (gfx's blend of black over white: (255 (15 - c) + 7) / 15). */
static int our_c(unsigned px)
{
    int v = (int)(px >> 8 & 255), c;
    for (c = 0; c <= 15; c++)
        if ((255 * (15 - c) + 7) / 15 == v)
            return c;
    return -1;
}

struct face_case {
    const char *pdf_name;               /* the standard font the viewer stands the face in for */
    int family;
    unsigned style;
    int px;
};

static void compare(const struct face_case *fc, int smoothed)
{
    static const unsigned char text[] = { 'A', 'g', 0xE9, '&', '@', 'W', '%' };
    int n = (int)sizeof text, px = fc->px, step = 2 * px + 10, x0 = 10 + px / 2, base_y = 10 + 2 * px;
    int w = x0 + n * step, h = base_y + px + 10, i, x, y, bad = 0, worst = 0, inked = 0, outside = 0;
    const struct gfx_font *f = gui_font_scaled(fc->family, fc->style, px);
    struct pdf *d;
    struct pdf_letter *letters = NULL;
    unsigned count = 0, j;
    int err = 0;
    CHECK(f != NULL, "%s %d: no scaled font", fc->pdf_name, px);
    if (!f)
        return;
    pages(w, h);
    make_pdf(fc->pdf_name, px, text, n, x0, step, base_y, w, h);
    d = pdf_open(mem_read, NULL, pdf_len, &err);
    CHECK(d != NULL, "%s %d: the page made wasn't read (%d)", fc->pdf_name, px, err);
    if (!d)
        return;
    CHECK(pdf_draw(d, 0, 1.0, 0, 0, &cv) == PDF_OK, "%s %d: not drawn", fc->pdf_name, px);
    CHECK(pdf_text(d, 0, &letters, &count) == PDF_OK && count >= (unsigned)n, "%s %d: %u letters", fc->pdf_name, px, count);
    for (i = 0, j = 0; i < n; i++) {           /* the advance: the viewer's step, rounded */
        char one[4];
        int k = 0, adv;
        while (letters && j < count && (letters[j].u == ' ' || letters[j].u == '\n'))
            j++;                                /* (the spaces the reader puts between letters set apart) */
        if (text[i] >= 0x80)
            one[k++] = (char)(0xC0 | text[i] >> 6), one[k++] = (char)(0x80 | (text[i] & 0x3F));
        else
            one[k++] = (char)text[i];
        adv = gfx_text_width(f, one, k);
        CHECK(j < count && letters[j].u == text[i] && adv - letters[j].dx <= 0.5f + 1e-3f && letters[j].dx - adv <= 0.5f + 1e-3f,
              "%s %d: letter %d's advance %d, the viewer's %g", fc->pdf_name, px, i, adv, j < count ? letters[j].dx : -1.0f);
        j++;
        gfx_text(&surf, x0 + i * step, base_y - f->ascent, f, one, k, 0x000000);
    }
    free(letters);
    pdf_close(d);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            int a = pdf_a(cv.px[y * w + x]), c = our_c(ours[y * w + x]), want, diff;
            if (a < 0 || c < 0) {
                bad++;
                continue;
            }
            if (a > 0)
                inked++;
            if (y < base_y - f->ascent || y >= base_y - f->ascent + f->height) {   /* (outside the font's rows) */
                outside += a > 0;
                continue;
            }
            if (smoothed) {                     /* within a fifteenth: both quantised from the same coverage */
                want = (a * 15 + 128) / 256;
                diff = c > want ? c - want : want - c;
                if (diff > 1)
                    bad++;
                worst = diff > worst ? diff : worst;
            } else if (c != 0 && c != 15) {
                bad++;                          /* (not 1 bit at all) */
            } else if ((c == 15) != (a >= 128) && (a < 126 || a > 130)) {
                bad++;                          /* (on the wrong side of half, and not by a hair) */
            }
        }
    CHECK(inked > n * px / 2, "%s %d: the viewer drew %d pixels", fc->pdf_name, px, inked);
    CHECK(!outside, "%s %d: %d of the viewer's pixels outside the font's rows", fc->pdf_name, px, outside);
    CHECK(!bad, "%s %d %s: %d pixels differ from the viewer's (worst by %d fifteenths)", fc->pdf_name, px,
          smoothed ? "smoothed" : "1-bit", bad, worst);
}

/* ---- the cache */

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void draw(const struct gfx_font *f, const char *s)
{
    gfx_fill(&surf, 0, 0, surf.w, surf.h, 0xFFFFFF);
    gfx_text(&surf, 4, 4, f, s, -1, 0x000000);
}

static unsigned made_was;

static unsigned sum(void)               /* the page's pixels, summed with their places */
{
    unsigned s = 0, i;
    for (i = 0; i < (unsigned)(surf.w * surf.h); i++)
        s = s * 31 + ours[i];
    return s;
}

/* Glyphs moved down the cache by packing drawn the same (smoothed: their coverage moved; or in 1 bit: their bitmaps):
   a text in a small font drawn, then each time before a big font's letters push the oldest glyphs out. */
static void packing(const struct gfx_font *big, int smoothed)
{
    const struct gfx_font *small = gui_font_scaled(GUI_FAMILY_SERIF, GUI_FS_ITALIC, 30);
    unsigned before, a;
    int k, i;
    gui_scaled_smoothing(smoothed);
    gfx_smooth(smoothed ? &gui_aa_scaled : NULL);
    draw(big, "\xC3\x80\xC3\x89\xC3\x8E\xC3\x95\xC3\x9C");   /* (first in the cache, and not used again: dropped
                                                   first, and the small font's glyphs after them moved down) */
    draw(small, "Packed, and the same?");
    a = sum();
    before = gui_scaled_stats.packed;
    for (k = 0; k < 19 && gui_scaled_stats.packed == before; k++) {    /* (19 times 5 of the printable ASCII) */
        char s[8];
        for (i = 0; i < 5; i++)
            s[i] = (char)(0x21 + (k * 5 + i) % 94);
        s[5] = 0;
        draw(small, "Packed, and the same?");  /* (used each time: kept, and moved) */
        draw(big, s);
    }
    made_was = gui_scaled_stats.made;
    memset((unsigned char *)(size_t)big->bits + gui_scaled_filled(), 0xA5, 64 * 1024 - gui_scaled_filled());
    draw(small, "Packed, and the same?");       /* (the cache's free room scribbled on: a glyph left where it was before
                                                   packing would show it) */
    CHECK(gui_scaled_stats.packed > before && gui_scaled_stats.made == made_was && sum() == a,
          "moved by packing (%s): %u packs, %u made again, the same %d", smoothed ? "smoothed" : "1 bit",
          gui_scaled_stats.packed - before, gui_scaled_stats.made - made_was, sum() == a);
    gui_scaled_smoothing(1);
    gfx_smooth(&gui_aa_scaled);
}

int main(int argc, char **argv)
{
    static const struct face_case cases[] = {
        { "Helvetica", GUI_FAMILY_SANS, 0, 9 }, { "Helvetica", GUI_FAMILY_SANS, 0, 13 },
        { "Helvetica-Bold", GUI_FAMILY_SANS, GUI_FS_BOLD, 32 }, { "Times-BoldItalic", GUI_FAMILY_SERIF, GUI_FS_BOLD | GUI_FS_ITALIC, 20 },
        { "Times-Roman", GUI_FAMILY_SERIF, 0, 11 }, { "Courier-Oblique", GUI_FAMILY_MONO, GUI_FS_ITALIC, 13 },
        { "Courier", GUI_FAMILY_MONO, 0, 24 },
    };
    char *args[] = { "C:\\GLOS\\RTEXT.EXE", NULL };
    const struct gfx_font *f, *g;
    struct gfx_aa list[3];
    struct gui_fontstate theirs;
    unsigned long len;
    int i, k, nofaces = argc > 1 && !strcmp(argv[1], "nofaces");
    unsigned made, a1, a2;

    glosshim_unit(32);
    glos_setting_set("display", "font_smoothing", "on", NULL, NULL, 0);
    if (gui_init(1, args) != 0)
        return printf("rtext_test: no gui_init\n"), 1;

    if (nofaces) {                              /* no PDFFONTS.DAT: no face, no scaled font; styles fall back */
        CHECK(!gui_font_face(GUI_FAMILY_SERIF, 0, &len) && !len, "a face without PDFFONTS.DAT");
        CHECK(!gui_font_scaled(GUI_FAMILY_SANS, 0, 20), "a scaled font without PDFFONTS.DAT");
        gui_fonts_style(GUI_FAMILY_SERIF | GUI_FS_ITALIC, 0, 20, list);         /* (the bitmap sans, large) */
        CHECK(!strcmp(gui_font->name, gui_font_get(GUI_FONT_SANS, 2)->name), "the fallback: %s", gui_font->name);
        gui_fonts_style(GUI_FAMILY_MONO | GUI_FS_BOLD, 0, 9, list);             /* (mono, small) */
        CHECK(!strcmp(gui_font->name, gui_font_get(GUI_FONT_MONO, 0)->name), "the mono fallback: %s", gui_font->name);
        gui_fonts_apply();
        printf("rtext_test (no faces): %d checks, %d failed\n", checks, fails);
        return fails != 0;
    }

    /* the budget: its bounds, set before the cache is made */
    CHECK(gui_font_budget(0) == 256 * 1024, "the budget: %d", gui_font_budget(0));
    CHECK(gui_font_budget(1000) == -1 && gui_font_budget(32 * 1024 * 1024) == -1, "a budget out of bounds taken");
    CHECK(gui_font_budget(128 * 1024) == 128 * 1024, "the budget not set");

    /* the faces: PDFFONTS.DAT's, the files apps/pdf/fonts packs */
    for (i = 0; i < 12; i++) {
        static const char *const names[] = { "PDFSANS", "PDFSANSI", "PDFSANSB", "PDFSANSZ", "PDFSERI", "PDFSERII",
                                             "PDFSERIB", "PDFSERIZ", "PDFMONO", "PDFMONOI", "PDFMONOB", "PDFMONOZ" };
        const unsigned char *b = gui_font_face(GUI_FAMILY_SANS + (i / 4) * 0x10, (i & 2 ? GUI_FS_BOLD : 0)
                                                                                   | (i & 1 ? GUI_FS_ITALIC : 0), &len);
        char path[256];
        unsigned char file[64 * 1024];
        size_t got = 0;
        FILE *fp;
        snprintf(path, sizeof path, "apps/pdf/fonts/%s.TTF", names[i]);
        if ((fp = fopen(path, "rb")) != NULL) {
            got = fread(file, 1, sizeof file, fp);
            fclose(fp);
        }
        CHECK(b && got && len == got && !memcmp(b, file, got), "face %d (%s): %lu bytes, the file %lu", i, names[i], len,
              (unsigned long)got);
    }
    CHECK(!gui_font_face(0x40, 0, &len) && !len && !gui_font_face(GUI_FAMILY_SANS, 0x400, NULL), "a face it can't have");

    /* fonts: refused, the same pointer for the same face and size, metrics the face's */
    CHECK(!gui_font_scaled(0x40, 0, 20) && !gui_font_scaled(GUI_FAMILY_SANS, 0x400, 20)
          && !gui_font_scaled(GUI_FAMILY_SANS, 0, GUI_FONT_PX_MIN - 1) && !gui_font_scaled(GUI_FAMILY_SANS, 0, GUI_FONT_PX_MAX + 1),
          "a font it can't have");
    f = gui_font_scaled(GUI_FAMILY_SERIF, 0, 20);
    CHECK(f && f == gui_font_scaled(GUI_FAMILY_SERIF, 0, 20) && f != gui_font_scaled(GUI_FAMILY_SERIF, GUI_FS_ITALIC, 20)
          && f != gui_font_scaled(GUI_FAMILY_SERIF, 0, 21), "the same font twice, or another the same");
    CHECK(gui_font_budget(256 * 1024) == -1 && gui_font_budget(128 * 1024) == 128 * 1024,
          "the budget above the cache made (or its own) wrong");
    for (i = 0; i < 3; i++) {
        struct ttf t;
        const unsigned char *b = gui_font_face(GUI_FAMILY_SANS + i * 0x10, 0, &len);
        int px = 7 + 9 * i, asc, desc;
        g = gui_font_scaled(GUI_FAMILY_SANS + i * 0x10, 0, px);
        if (!g || !b || ttf_open(&t, b, len) != 0) {
            CHECK(0, "family %d: no font", i);
            continue;
        }
        asc = (t.ascent * px + t.em - 1) / (int)t.em, desc = (t.descent * px + t.em - 1) / (int)t.em;
        CHECK(g->ascent == asc && g->height == asc + desc && g->need, "family %d at %d: ascent %d of %d, the face's %d and %d",
              i, px, g->ascent, g->height, asc, desc);
        CHECK(gfx_text_width(g, "x", 1) == (ttf_advance(&t, ttf_by_unicode(&t, 'x')) * px * 2 + (int)t.em) / (2 * (int)t.em),
              "family %d at %d: x's advance %d", i, px, gfx_text_width(g, "x", 1));
    }

    /* the viewer's drawing and ours, smoothed and in 1 bit */
    pdf_font_faces(faces);
    gui_scaled_smoothing(1);
    gfx_smooth(&gui_aa_scaled);
    for (i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++)
        compare(&cases[i], 1);
    gui_scaled_smoothing(0);
    gfx_smooth(NULL);
    for (i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++)
        compare(&cases[i], 0);

    /* the cache: 64 KB; texts at 120 pixels fill it (a glyph some 1.5 to 3 KB, 1 bit and coverage) */
    gui_scaled_smoothing(1);
    gfx_smooth(&gui_aa_scaled);
    CHECK(gui_font_budget(64 * 1024) == 64 * 1024 && gui_scaled_filled() == 0, "a smaller budget: %u bytes kept",
          gui_scaled_filled());
    pages(1600, 200);
    g = gui_font_scaled(GUI_FAMILY_SANS, GUI_FS_BOLD, 120);
    draw(g, "ABCDE");
    a1 = sum();
    made = gui_scaled_stats.made;
    draw(g, "ABCDE");                           /* (all there: none made again) */
    CHECK(gui_scaled_stats.made == made && sum() == a1, "drawn again: %u made", gui_scaled_stats.made - made);
    for (k = 0; k < 6; k++) {                   /* other letters, until the first ones are dropped */
        char s[8];
        for (i = 0; i < 5; i++)
            s[i] = (char)('F' + k * 5 + i);
        s[5] = 0;
        draw(g, s);
    }
    CHECK(gui_scaled_stats.dropped > 0 && gui_scaled_stats.packed > 0 && gui_scaled_filled() <= 64 * 1024,
          "a full cache: %u dropped, %u packs, %u bytes", gui_scaled_stats.dropped, gui_scaled_stats.packed,
          gui_scaled_filled());
    made = gui_scaled_stats.made;
    draw(g, "ABCDE");                           /* (made again, the same) */
    CHECK(gui_scaled_stats.made > made && sum() == a1, "the first letters again: %u made", gui_scaled_stats.made - made);
    made = gui_scaled_stats.made;
    draw(g, "ABCDE");
    CHECK(gui_scaled_stats.made == made, "the first letters a third time: %u made", gui_scaled_stats.made - made);
    for (k = 1; k >= 0; k--)                    /* glyphs moved by packing drawn the same, smoothed and in 1 bit */
        packing(g, k);
    {                                           /* the text being drawn keeps the glyphs it has: those of the text
                                                   before are dropped for its new ones, though used later */
        unsigned dropped;
        char one[2] = { 'F', 0 };
        gui_scaled_smoothing(0);
        gui_scaled_smoothing(1);
        gfx_smooth(&gui_aa_scaled);
        draw(g, "ABCDE");
        for (; one[0] <= 'Z' && gui_scaled_filled() < 56 * 1024; one[0]++)
            draw(g, one);                       /* (the cache all but full, after the text's first letters) */
        made = gui_scaled_stats.made, dropped = gui_scaled_stats.dropped;
        draw(g, "ABCDEjy");
        a2 = sum();
        CHECK(gui_scaled_stats.made == made + 2 && gui_scaled_stats.dropped > dropped, "a text's own glyphs dropped for it: "
              "%u made, %u dropped", gui_scaled_stats.made - made, gui_scaled_stats.dropped - dropped);
        gui_scaled_smoothing(0);
        gui_scaled_smoothing(1);
        draw(g, "ABCDEjy");
        CHECK(sum() == a2, "a text drawn with its own glyphs dropped");
    }
    {                                           /* a text larger than the cache: drawn in part, nothing broken */
        const struct gfx_font *huge = gui_font_scaled(GUI_FAMILY_SERIF, GUI_FS_BOLD, GUI_FONT_PX_MAX);
        unsigned refused = gui_scaled_stats.refused;
        pages(4000, 240);
        draw(huge, "WMQBDHKNOR");               /* (ten glyphs of some 20 KB each) */
        CHECK(gui_scaled_stats.refused > refused && gui_scaled_filled() <= 64 * 1024, "too large: %u refused, %u bytes",
              gui_scaled_stats.refused - refused, gui_scaled_filled());
        pages(1600, 200);
        draw(g, "ABCDE");
        CHECK(sum() == a1, "after it, the first letters not as they were");
    }
    {                                           /* the smoothing off and on: every glyph made again, the same */
        unsigned flushed = gui_scaled_stats.flushed;
        gui_scaled_smoothing(0);
        gfx_smooth(NULL);
        draw(g, "ABCDE");
        CHECK(sum() != a1, "1 bit the same as smoothed");
        gui_scaled_smoothing(1);
        gfx_smooth(&gui_aa_scaled);
        draw(g, "ABCDE");
        CHECK(gui_scaled_stats.flushed == flushed + 2 && sum() == a1, "smoothing off and on: %u flushes",
              gui_scaled_stats.flushed - flushed);
    }

    /* styles: pixels and scaled faces in the slots, drawn as the fonts themselves draw */
    gui_fonts_save(&theirs);
    gui_fonts_style(GUI_FAMILY_SERIF | GUI_FS_ITALIC, 0, 20, list);
    gfx_smooth(&list[2]);
    f = gui_font_scaled(GUI_FAMILY_SERIF, GUI_FS_ITALIC, 20);
    CHECK(gui_font->height == f->height && gui_font->glyph == f->glyph
          && gui_bold->glyph == gui_font_scaled(GUI_FAMILY_SERIF, GUI_FS_ITALIC | GUI_FS_BOLD, 20)->glyph
          && gui_mono->glyph == gui_font_scaled(GUI_FAMILY_MONO, GUI_FS_ITALIC, 20)->glyph, "a scaled style's slots");
    pages(400, 60);
    draw(gui_font, "Styled Serif");             /* (the slot's copy: drawn as the font) */
    a1 = sum();
    gfx_smooth(&gui_aa_scaled);
    draw(f, "Styled Serif");
    CHECK(sum() == a1, "the slot's copy draws otherwise");
    gui_fonts_style(GUI_FONT_BOLD, 0, 32, list);
    CHECK(gui_font->glyph == gui_font_scaled(GUI_FAMILY_SANS, GUI_FS_BOLD, 32)->glyph, "bold at 32: %s", gui_font->name);
    gui_fonts_style(GUI_FAMILY_SERIF, 1, 0, list);      /* (a scaled face by a step: the large size's 14) */
    CHECK(gui_font->glyph == gui_font_scaled(GUI_FAMILY_SERIF, 0, 14)->glyph, "serif a step up: %s", gui_font->name);
    gui_fonts_load(&theirs);
    CHECK(!gui_font->need && gui_font->height == gfx_font_ui.height, "the theme's fonts back: %s", gui_font->name);
    {
        struct gui_style *s = gui_style_new();
        CHECK(gui_style_font(s, GUI_FAMILY_MONO | GUI_FS_ITALIC, 13) == 0 && gui_style_font(s, GUI_FONT_SANS, 32) == 0
              && gui_style_font(s, GUI_FAMILY_SERIF, GUI_SIZE_STEP(2)) == 0 && gui_style_font(s, 0x40, 20) == -1
              && gui_style_font(s, GUI_FAMILY_SANS, 3) == -1, "gui_style_font's faces and sizes");
        gui_style_unref(s);
    }

    /* the time a glyph takes: the printable ASCII made at each size, smoothed (the cache emptied first) */
    gui_font_budget(64 * 1024);
    pages(4000, 240);
    for (i = 0; i < 4; i++) {
        static const int sizes[4] = { 11, 13, 20, 32 };
        char ascii[96];
        double t0, t1;
        int reps = 0;
        for (k = 0; k < 95; k++)
            ascii[k] = (char)(32 + k);
        ascii[95] = 0;
        g = gui_font_scaled(GUI_FAMILY_SERIF, 0, sizes[i]);
        t0 = now_ms();
        do {                                    /* (each time from nothing: the smoothing turned over twice) */
            gui_scaled_smoothing(0);
            gui_scaled_smoothing(1);
            gfx_text(&surf, 0, 0, g, ascii, 95, 0);
            reps++;
            t1 = now_ms();
        } while (t1 - t0 < 200);
        printf("rtext_test: serif at %d pixels: %.1f us a glyph (%d times the 95)\n", sizes[i],
               (t1 - t0) * 1000 / (95.0 * reps), reps);
    }

    printf("rtext_test: %d checks, %d failed (%u fonts, %u glyphs made, %u dropped, %u packs)\n", checks, fails,
           gui_scaled_stats.fonts, gui_scaled_stats.made, gui_scaled_stats.dropped, gui_scaled_stats.packed);
    return fails != 0;
}
