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
 *     rtext_test nofonts     (... with none of the three: the built-in size alone, and a NULL font in the text calls;
 *                             2027-01-01, nofonts_tests)
 *
 * It prints the time a glyph takes to rasterise on this machine, at four sizes.
 *
 * (2026-12-20) A label that fits its text (gui_label_fit): fit_tests, below, in both runs (the bitmap faces' part alone
 * without the faces).
 *
 * Step R2's part: the document (sdk/gui/rtext.c) and its file, GRT (sdk/gui/rtfile.c), below ("Step R2"), run first;
 * (R3) with the paragraphs' index checked against the text at each step of the fixed cases and the fuzz (every
 * paragraph's start, and offsets anywhere found in their paragraph as the model finds them by reading its bytes);
 *
 *     rtext_test doc         ... that part alone (no faces needed: for AddressSanitizer's runs) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <glos/gui.h>
#include <glos/ttf.h>

#include "../../sdk/gui/guiint.h"
#include "../../sdk/gui/rtint.h"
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

/* ==== Step R2: the document (sdk/gui/rtext.c) and GRT (sdk/gui/rtfile.c, docs/v1/grt.md) ====
 *
 * Fixed cases first: inserts and deletes across runs and paragraphs, formats split and joined, typing's format, the
 * paragraphs' rules, the refusals, undo and redo (a word typed one step, a burst broken by a second, groups), the
 * state and the changes told, pictures, copy and paste, GRT (exact round trips with pictures, Unicode, empty
 * documents; what a later version wrote kept; wrong files refused, the document as it was) and text. Then a fuzz:
 * random edits, formats, pictures, pastes, groups, undo and redo, each checked against a reference model (a byte
 * array with a format a byte and a paragraph array: nothing shared with rtext.c's runs), the undo's states against
 * the model's history, GRT round trips on the way, and the formats' counts when it ends. */

#define MAXPIC 8192
struct mf { int family, px; unsigned flags, rgb, back; int pic; };      /* a byte's format (pic: mpic's, 0 none) */
struct mp { int kind, list, depth, start, align, left, right, first, before, after, line, ntabs, tabs[GUI_RTABS]; };
struct model { char *t; long n; struct mf *f; struct mp *p; long np; };
struct mpic { unsigned char data[24]; int len, w, h, sw, sh; };
static struct mpic mpics[MAXPIC];
static int nmpics = 1;

static const struct mf MF0 = { GUI_FAMILY_SANS, 13, 0, GUI_STYLE_ROLE(GLOS_ROLE_FIELD_TEXT), GFX_NONE, 0 };
static const struct mp MP0 = { GUI_RB_PARA, GUI_RL_NONE, 0, 0, GUI_RA_LEFT, 0, 0, 0, 0, 0, 100, 0, { 0 } };

static unsigned rnd_state = 1;
static unsigned rnd(void)
{
    rnd_state ^= rnd_state << 13, rnd_state ^= rnd_state >> 17, rnd_state ^= rnd_state << 5;
    return rnd_state;
}
static int rn(int n) { return (int)(rnd() % (unsigned)n); }

static void m_init(struct model *m)
{
    m->t = malloc(1), m->n = 0;
    m->f = malloc(sizeof *m->f), m->f[0] = MF0;
    m->p = malloc(sizeof *m->p), m->p[0] = MP0, m->np = 1;
}

static void m_free(struct model *m) { free(m->t), free(m->f), free(m->p); }

static void m_copy(struct model *to, const struct model *m)
{
    to->n = m->n, to->np = m->np;
    to->t = malloc((size_t)m->n + 1), memcpy(to->t, m->t, (size_t)m->n);
    to->f = malloc(((size_t)m->n + 1) * sizeof *m->f), memcpy(to->f, m->f, ((size_t)m->n + 1) * sizeof *m->f);
    to->p = malloc((size_t)m->np * sizeof *m->p), memcpy(to->p, m->p, (size_t)m->np * sizeof *m->p);
}

static long m_para_of(const struct model *m, long at)
{
    long i, k = 0;
    for (i = 0; i < at; i++)
        k += m->t[i] == '\n';
    return k;
}

static long m_para_start(const struct model *m, long p)
{
    long i;
    for (i = 0; p && i < m->n; i++)
        if (m->t[i] == '\n' && !--p)
            return i + 1;
    return p ? m->n : 0;
}

static void m_apply_f(struct mf *v, const struct gui_rformat *f)
{
    unsigned fl = f->set & (GUI_RF_BOLD | GUI_RF_ITALIC | GUI_RF_UNDERLINE | GUI_RF_STRIKE | GUI_RF_RAISED | GUI_RF_LOWERED);
    if (f->set & GUI_RF_FAMILY)
        v->family = f->family;
    if (f->set & GUI_RF_SIZE)
        v->px = f->px;
    if (f->set & GUI_RF_RGB)
        v->rgb = f->rgb;
    if (f->set & GUI_RF_BACK)
        v->back = f->back;
    v->flags = (v->flags & ~fl) | (f->flags & fl);
    if (f->set & f->flags & GUI_RF_RAISED)
        v->flags &= ~(unsigned)GUI_RF_LOWERED;
    if (f->set & f->flags & GUI_RF_LOWERED)
        v->flags &= ~(unsigned)GUI_RF_RAISED;
}

static void m_apply_p(struct mp *v, const struct gui_rpara *p)
{
    int i;
    if (p->set & GUI_RP_KIND) v->kind = p->kind;
    if (p->set & GUI_RP_LIST) v->list = p->list;
    if (p->set & GUI_RP_DEPTH) v->depth = p->depth;
    if (p->set & GUI_RP_START) v->start = p->start;
    if (p->set & GUI_RP_ALIGN) v->align = p->align;
    if (p->set & GUI_RP_LEFT) v->left = p->left;
    if (p->set & GUI_RP_RIGHT) v->right = p->right;
    if (p->set & GUI_RP_FIRST) v->first = p->first;
    if (p->set & GUI_RP_BEFORE) v->before = p->before;
    if (p->set & GUI_RP_AFTER) v->after = p->after;
    if (p->set & GUI_RP_LINE) v->line = p->line;
    if (p->set & GUI_RP_TABS) {
        v->ntabs = p->ntabs;
        for (i = 0; i < GUI_RTABS; i++)
            v->tabs[i] = i < p->ntabs ? p->tabs[i] : 0;
    }
    if (v->first < -v->left)
        v->first = -v->left;
}

/* bytes s in at `at`, each in fs's format (fs NULL: typing's, f over it, pic its picture) */
static void m_put(struct model *m, long at, const char *s, long n, const struct mf *fs, const struct gui_rformat *f, int pic)
{
    struct mf v = at > 0 && m->t[at - 1] != '\n' ? m->f[at - 1] : m->f[at];
    long i, k = 0, p = m_para_of(m, at);
    v.pic = 0;
    if (f)
        m_apply_f(&v, f);
    if (pic)
        v.pic = pic;
    m->t = realloc(m->t, (size_t)(m->n + n) + 1);
    m->f = realloc(m->f, ((size_t)(m->n + n) + 1) * sizeof *m->f);
    memmove(m->t + at + n, m->t + at, (size_t)(m->n - at));
    memmove(m->f + at + n, m->f + at, ((size_t)(m->n - at) + 1) * sizeof *m->f);
    for (i = 0; i < n; i++) {
        m->t[at + i] = s[i], m->f[at + i] = fs ? fs[i] : v;
        k += s[i] == '\n';
    }
    m->n += n;
    m->p = realloc(m->p, (size_t)(m->np + k) * sizeof *m->p);
    memmove(m->p + p + 1 + k, m->p + p + 1, (size_t)(m->np - p - 1) * sizeof *m->p);
    for (i = 1; i <= k; i++)
        m->p[p + i] = m->p[p];
    m->np += k;
}

static void m_delete(struct model *m, long from, long to)
{
    long a = m_para_of(m, from), b = m_para_of(m, to);
    struct mp abs = from == m_para_start(m, a) ? m->p[b] : m->p[a];
    memmove(m->t + from, m->t + to, (size_t)(m->n - to));
    memmove(m->f + from, m->f + to, ((size_t)(m->n - to) + 1) * sizeof *m->f);
    m->n -= to - from;
    m->p[a] = abs;
    memmove(m->p + a + 1, m->p + b + 1, (size_t)(m->np - b - 1) * sizeof *m->p);
    m->np -= b - a;
}

static void m_format(struct model *m, long from, long to, const struct gui_rformat *f)
{
    long i, end = to == m->n ? m->n + 1 : to;
    for (i = from; i < end; i++)
        m_apply_f(&m->f[i], f);
}

static void m_paras_of(const struct model *m, long from, long to, long *a, long *b)
{
    *a = m_para_of(m, from), *b = m_para_of(m, to);
    if (to > from && *b > *a && m_para_start(m, *b) == to)
        (*b)--;
}

static void m_para(struct model *m, long from, long to, const struct gui_rpara *p)
{
    long a, b, i;
    m_paras_of(m, from, to, &a, &b);
    for (i = a; i <= b; i++)
        m_apply_p(&m->p[i], p);
}

static void m_sub(struct model *out, const struct model *m, long from, long to)       /* gui_rtext_copy's */
{
    long a = m_para_of(m, from), b = m_para_of(m, to);
    out->n = to - from, out->np = b - a + 1;
    out->t = malloc((size_t)out->n + 1), memcpy(out->t, m->t + from, (size_t)out->n);
    out->f = malloc(((size_t)out->n + 1) * sizeof *out->f), memcpy(out->f, m->f + from, (size_t)out->n * sizeof *out->f);
    out->f[out->n] = m->f[to], out->f[out->n].pic = 0;
    out->p = malloc((size_t)out->np * sizeof *out->p), memcpy(out->p, m->p + a, (size_t)out->np * sizeof *out->p);
}

static void m_paste(struct model *m, long at, const struct model *src)
{
    long p = m_para_of(m, at), start = m_para_start(m, p), k = src->np - 1, i;
    struct mp f = m->p[p];
    if (!src->n)
        return;
    m_put(m, at, src->t, src->n, src->f, NULL, 0);
    for (i = 0; i <= k; i++)
        m->p[p + i] = i == k || (i == 0 && at != start) ? f : src->p[i];
}

/* ---- the document against the model */
static int runs_sound(struct gui_rtext *d)     /* (rtint.h's insides) sorted, covering, neighbours differing */
{
    int i;
    if (!d->nruns || rt_run_at(d, 0) != 0 || rt_run_at(d, d->nruns - 1) > (unsigned long)d->t.length
        || d->npara != (long)pt_lines(&d->t))
        return 0;
    for (i = 1; i < d->nruns; i++)
        if (rt_run_at(d, i) <= rt_run_at(d, i - 1) || d->runs[i].f == d->runs[i - 1].f)
            return 0;
    return 1;
}

static int doc_is(struct gui_rtext *d, const struct model *m, const char *where)
{
    struct gui_rformat f;
    struct gui_rpara p;
    struct gui_rpic pc;
    char *t = gui_rtext_text(d, 0, gui_rtext_length(d));
    long at, end, i;
    int ok = 1;
#define DOC(c, ...) do { if (!(c)) { CHECK(0, __VA_ARGS__); ok = 0; goto out; } } while (0)
    f.size = sizeof f, p.size = sizeof p, pc.size = sizeof pc;
    DOC(t && gui_rtext_length(d) == m->n && !memcmp(t, m->t, (size_t)m->n), "%s: the text (%ld bytes, the model's %ld)",
        where, gui_rtext_length(d), m->n);
    DOC(runs_sound(d), "%s: the runs", where);
    DOC(gui_rtext_paras(d) == m->np, "%s: %ld paragraphs, the model's %ld", where, gui_rtext_paras(d), m->np);
    DOC(rt_index_sound(d), "%s: the paragraphs' index (R3) isn't the text's", where);
    for (i = 0; i < 18; i++) {                  /* (R3: offsets anywhere, the index's paragraph the model's, found by
                                                   reading the text; the ends, and a fixed spread, so the fuzz's own
                                                   draws stay as they were) */
        at = i == 0 ? 0 : i == 1 ? m->n : (long)(((unsigned long)i * 2654435761u + (unsigned long)m->n) % (unsigned long)(m->n + 1));
        DOC(gui_rtext_para_of(d, at) == m_para_of(m, at), "%s: offset %ld's paragraph %ld, the model's %ld", where, at,
            gui_rtext_para_of(d, at), m_para_of(m, at));
    }
    for (at = 0; at <= m->n; at = end > at ? end : at + 1) {
        long s = gui_rtext_run(d, at, &end, &f);
        DOC(s == at && (at == m->n ? end == at : end > at && end <= m->n), "%s: the run at %ld: %ld to %ld", where, at, s, end);
        for (i = at; i < (at == m->n ? at + 1 : end); i++)
            DOC(f.family == m->f[i].family && f.px == m->f[i].px && f.flags == m->f[i].flags && f.rgb == m->f[i].rgb
                && f.back == m->f[i].back, "%s: byte %ld's format (%x %d %x %x %x, the model's %x %d %x %x %x)", where, i,
                f.family, f.px, f.flags, f.rgb, f.back, m->f[i].family, m->f[i].px, m->f[i].flags, m->f[i].rgb, m->f[i].back);
    }
    for (i = 0; i < m->n; i++) {
        int k = i + 3 <= m->n && !memcmp(m->t + i, "\xEF\xBF\xBC", 3), got = gui_rtext_get_picture(d, i, &pc), j, in = 0;
        const struct mpic *q = &mpics[m->f[i].pic];
        for (j = 0; j < 3; j++)
            in |= i >= j && i - j + 3 <= m->n && !memcmp(m->t + i - j, "\xEF\xBF\xBC", 3);
        DOC(in || !m->f[i].pic, "%s: the model's picture on byte %ld", where, i);
        DOC(got == (k && m->f[i].pic), "%s: a picture at %ld: %d", where, i, got);
        DOC(!got || ((int)pc.len == q->len && !memcmp(pc.data, q->data, pc.len) && pc.w == q->w && pc.h == q->h
                     && pc.show_w == q->sw && pc.show_h == q->sh && !strcmp(pc.type, "png")), "%s: the picture at %ld", where, i);
    }
    for (i = 0; i < m->np; i++) {
        const struct mp *q = &m->p[i];
        long st = gui_rtext_para_start(d, i);
        int k;
        DOC(st == m_para_start(m, i) && gui_rtext_para_of(d, st) == i, "%s: paragraph %ld starts at %ld", where, i, st);
        DOC(gui_rtext_get_para(d, st, st, &p, NULL) == 0 && p.kind == q->kind && p.list == q->list && p.depth == q->depth
            && p.start == q->start && p.align == q->align && p.left == q->left && p.right == q->right && p.first == q->first
            && p.before == q->before && p.after == q->after && p.line == q->line && p.ntabs == q->ntabs,
            "%s: paragraph %ld's format", where, i);
        for (k = 0; k < q->ntabs; k++)
            DOC(p.tabs[k] == q->tabs[k], "%s: paragraph %ld's tabs", where, i);
    }
out:
    free(t);
    return ok;
#undef DOC
}

/* Each format's and paragraph format's count the runs and paragraphs holding it (the undo cleared first). */
static int counts_sound(struct gui_rtext *d)
{
    int i, k, n;
    long p;
    for (i = 0; i < d->ncf; i++) {
        for (n = 0, k = 0; k < d->nruns; k++)
            n += d->runs[k].f == d->cfs[i];
        if (!n || (unsigned)n != d->cfs[i]->refs)
            return 0;
    }
    for (i = 0; i < d->npf; i++) {
        for (n = 0, p = 0; p < d->npara; p++)
            n += d->paras[p] == d->pfs[i];
        if (!n || (unsigned)n != d->pfs[i]->refs)
            return 0;
    }
    return 1;
}

static char *grt_of(struct gui_rtext *d, long *n)
{
    char *s = gui_rtext_save(d, GUI_RT_GRT, n);
    CHECK(s != NULL, "GRT not saved");
    return s;
}

/* d saved as GRT, loaded into a new document, which must be the model and save the same bytes. */
static void grt_round(struct gui_rtext *d, const struct model *m, const char *where)
{
    long n1 = 0, n2 = 0;
    char err[160] = "", *s1 = grt_of(d, &n1), *s2;
    struct gui_rtext *e = gui_rtext_new();
    CHECK(s1 && gui_rtext_load(e, s1, n1, GUI_RT_GRT, err, sizeof err) == 0, "%s: GRT not loaded: %s", where, err);
    doc_is(e, m, where);
    s2 = grt_of(e, &n2);
    CHECK(s1 && s2 && n1 == n2 && !memcmp(s1, s2, (size_t)n1), "%s: GRT saved again differs:\n%s\n----\n%s", where,
          s1 ? s1 : "", s2 ? s2 : "");
    free(s1), free(s2);
    gui_rtext_free(e);
}

static struct gui_rformat rf(unsigned set, int family, int px, unsigned flags, unsigned rgb, unsigned back)
{
    struct gui_rformat f;
    memset(&f, 0, sizeof f);
    f.size = sizeof f, f.set = set, f.family = family, f.px = px, f.flags = flags, f.rgb = rgb, f.back = back;
    return f;
}

static struct gui_rpara rp(unsigned set)
{
    struct gui_rpara p;
    memset(&p, 0, sizeof p);
    p.size = sizeof p, p.set = set, p.line = 100;
    return p;
}

static long snap(const struct model *m, long at)        /* back to a character's start */
{
    if (at > m->n)
        at = m->n;
    while (at > 0 && at < m->n && (m->t[at] & 0xC0) == 0x80)
        at--;
    return at;
}

static int pic_new(struct gui_rpic *pc, int sw, int sh)        /* a picture of the model's, given */
{
    struct mpic *q = &mpics[nmpics];
    int i;
    q->len = 1 + rn(20), q->w = 1 + rn(40), q->h = 1 + rn(40), q->sw = sw ? sw : q->w, q->sh = sh ? sh : q->h;
    for (i = 0; i < q->len; i++)
        q->data[i] = (unsigned char)rnd();
    memset(pc, 0, sizeof *pc);
    pc->size = sizeof *pc, pc->type = "png", pc->data = q->data, pc->len = (unsigned long)q->len;
    pc->w = q->w, pc->h = q->h, pc->show_w = sw, pc->show_h = sh;
    return nmpics < MAXPIC - 1 ? nmpics++ : nmpics;
}

struct told_rec { long para, gone, made; int n; };
static void on_told(void *ctx, long para, long gone, long made)
{
    struct told_rec *t = ctx;
    t->para = para, t->gone = gone, t->made = made, t->n++;
}

static void type_chars(struct gui_rtext *d, struct model *m, long at, const char *s)    /* a key at a time */
{
    while (*s) {
        unsigned c = (unsigned char)*s;
        long n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        CHECK(gui_rtext_insert(d, at, s, n, NULL) == 0, "typing at %ld", at);
        if (m)
            m_put(m, at, s, n, NULL, NULL, 0);
        at += n, s += n;
    }
}

static void doc_fixed(void)
{
    struct gui_rtext *d = gui_rtext_new(), *e, *c;
    struct gui_undo *u = gui_rtext_undo(d);
    struct gui_rformat f, g;
    struct gui_rpara p, q;
    struct gui_rpic pc;
    struct model m, m2;
    struct told_rec tr;
    unsigned mixed, st[4], ch;
    long end, n;
    char *s, err[160];
    int i, id;

    /* an empty document */
    g.size = sizeof g, q.size = sizeof q;
    CHECK(d && u && gui_rtext_length(d) == 0 && gui_rtext_paras(d) == 1 && gui_rtext_state(d) == 0, "an empty document");
    CHECK(gui_rtext_get_format(d, 0, 0, &g, &mixed) == 0 && g.family == GUI_FAMILY_SANS && g.px == 13 && !g.flags
          && g.rgb == GUI_STYLE_ROLE(GLOS_ROLE_FIELD_TEXT) && g.back == GFX_NONE && !mixed && !g.link, "the default format");
    CHECK(gui_rtext_run(d, 0, &end, NULL) == 0 && end == 0 && gui_rtext_run(d, 1, &end, NULL) == -1, "an empty run");
    m_init(&m);
    doc_is(d, &m, "empty");

    /* inserts, formats split and joined, typing's format */
    gui_rtext_watch(d, on_told, &tr);
    memset(&tr, 0, sizeof tr);
    CHECK(gui_rtext_insert(d, 0, "Hello world", -1, NULL) == 0 && tr.n == 1 && tr.para == 0 && tr.gone == 1 && tr.made == 1,
          "inserted, told");
    m_put(&m, 0, "Hello world", 11, NULL, NULL, 0);
    CHECK(gui_rtext_insert(d, 11, "\nSecond line", -1, NULL) == 0 && tr.para == 0 && tr.gone == 1 && tr.made == 2,
          "a paragraph made, told");
    m_put(&m, 11, "\nSecond line", 12, NULL, NULL, 0);
    f = rf(GUI_RF_BOLD, 0, 0, GUI_RF_BOLD, 0, 0);
    CHECK(gui_rtext_format(d, 6, 11, &f) == 0, "world bold");
    m_format(&m, 6, 11, &f);
    CHECK(gui_rtext_run(d, 0, &end, &g) == 0 && end == 6 && !g.flags && gui_rtext_run(d, 7, &end, &g) == 6 && end == 11
          && g.flags == GUI_RF_BOLD && gui_rtext_run(d, 11, &end, &g) == 11 && end == 23 && !g.flags, "three runs");
    CHECK(gui_rtext_insert(d, 11, "!", 1, NULL) == 0 && gui_rtext_insert(d, 13, ">", 1, NULL) == 0, "typed at the ends");
    m_put(&m, 11, "!", 1, NULL, NULL, 0), m_put(&m, 13, ">", 1, NULL, NULL, 0);
    CHECK(gui_rtext_get_format(d, 12, 12, &g, NULL) == 0 && g.flags == GUI_RF_BOLD
          && gui_rtext_get_format(d, 13, 13, &g, NULL) == 0 && !g.flags, "typing's format: before, or at a paragraph's start after");
    doc_is(d, &m, "typed");
    CHECK(gui_rtext_format(d, 0, 6, &f) == 0, "Hello bold");
    m_format(&m, 0, 6, &f);
    CHECK(gui_rtext_run(d, 3, &end, &g) == 0 && end == 12 && g.flags == GUI_RF_BOLD, "joined: one run of 12");
    g = rf(GUI_RF_ITALIC | GUI_RF_SIZE | GUI_RF_RGB, 0, 20, GUI_RF_ITALIC, 0xFF0000, 0);
    CHECK(gui_rtext_format(d, 2, 4, &g) == 0, "split");
    m_format(&m, 2, 4, &g);
    CHECK(gui_rtext_run(d, 2, &end, &f) == 2 && end == 4 && f.flags == (GUI_RF_BOLD | GUI_RF_ITALIC) && f.px == 20
          && f.rgb == 0xFF0000 && gui_rtext_run(d, 5, &end, NULL) == 4 && end == 12, "split in three");
    doc_is(d, &m, "split");
    CHECK(gui_rtext_get_format(d, 0, 13, &g, &mixed) == 0 && g.flags == GUI_RF_BOLD
          && mixed == (GUI_RF_ITALIC | GUI_RF_SIZE | GUI_RF_RGB), "mixed over the range: %x", mixed);
    CHECK(gui_rtext_get_format(d, 6, 13, &g, &mixed) == 0 && !mixed && g.flags == GUI_RF_BOLD,
          "a paragraph's end not counted: %x", mixed);
    f = rf(GUI_RF_RAISED, 0, 0, GUI_RF_RAISED, 0, 0);
    g = rf(GUI_RF_LOWERED, 0, 0, GUI_RF_LOWERED, 0, 0);
    CHECK(gui_rtext_format(d, 0, 1, &f) == 0 && gui_rtext_format(d, 0, 1, &g) == 0, "raised, then lowered");
    m_format(&m, 0, 1, &f), m_format(&m, 0, 1, &g);
    CHECK(gui_rtext_run(d, 0, NULL, &f) == 0 && (f.flags & (GUI_RF_RAISED | GUI_RF_LOWERED)) == GUI_RF_LOWERED,
          "lowered turned raised off");
    doc_is(d, &m, "raised");
    n = gui_rtext_changes(d);
    f = rf(GUI_RF_BOLD, 0, 0, GUI_RF_BOLD, 0, 0);
    CHECK(gui_rtext_format(d, 6, 11, &f) == 0 && gui_rtext_changes(d) == (unsigned)n, "a format already there: no change");
    e = gui_rtext_new();                        /* (a paragraph's '\n' in its own format: what is typed after it isn't) */
    CHECK(gui_rtext_insert(e, 0, "ab\ncd", -1, NULL) == 0 && gui_rtext_format(e, 1, 3, &f) == 0
          && gui_rtext_insert(e, 3, "x", 1, NULL) == 0 && gui_rtext_insert(e, 2, "y", 1, NULL) == 0, "typed by a '\\n'");
    CHECK(gui_rtext_run(e, 0, &end, &g) == 0 && end == 1 && !g.flags && gui_rtext_run(e, 1, &end, &g) == 1 && end == 4
          && g.flags == GUI_RF_BOLD && gui_rtext_run(e, 4, &end, &g) == 4 && end == 7 && !g.flags,
          "typed after a bold '\\n': not bold; before it: bold");
    gui_rtext_free(e);

    /* deletes across runs and paragraphs; the paragraphs' rules */
    p = rp(GUI_RP_ALIGN), p.align = GUI_RA_CENTRE;
    CHECK(gui_rtext_para(d, 3, 3, &p) == 0, "the first paragraph centred");
    m_para(&m, 3, 3, &p);
    p = rp(GUI_RP_KIND), p.kind = GUI_RB_HEAD1;
    CHECK(gui_rtext_para(d, 13, 14, &p) == 0, "the second a heading");
    m_para(&m, 13, 14, &p);
    CHECK(gui_rtext_get_para(d, 0, 13, &q, &mixed) == 0 && q.align == GUI_RA_CENTRE && !mixed,
          "[0, 13): the second paragraph not touched");
    CHECK(gui_rtext_get_para(d, 0, 14, &q, &mixed) == 0 && mixed == (GUI_RP_KIND | GUI_RP_ALIGN), "[0, 14): both");
    doc_is(d, &m, "paragraphs");
    CHECK(gui_rtext_delete(d, 3, 9) == 0, "across runs");
    m_delete(&m, 3, 9);
    doc_is(d, &m, "deleted across runs");
    st[0] = gui_rtext_state(d);
    m_copy(&m2, &m);
    CHECK(gui_rtext_delete(d, 4, 10) == 0 && gui_rtext_paras(d) == 1, "across paragraphs (from inside the first)");
    m_delete(&m, 4, 10);
    doc_is(d, &m, "joined in the first's format");
    CHECK(gui_rtext_get_para(d, 0, 0, &q, NULL) == 0 && q.align == GUI_RA_CENTRE && q.kind == GUI_RB_PARA, "the first's");
    CHECK(gui_undo(u) == 1 && gui_rtext_state(d) == st[0], "undone");
    doc_is(d, &m2, "the join undone");
    m_free(&m), m_copy(&m, &m2);
    CHECK(gui_rtext_delete(d, 0, 10) == 0, "across paragraphs (the first whole)");
    m_delete(&m, 0, 10);
    CHECK(gui_rtext_get_para(d, 0, 0, &q, NULL) == 0 && q.kind == GUI_RB_HEAD1 && q.align == GUI_RA_LEFT, "the last's");
    doc_is(d, &m, "joined in the last's format");
    CHECK(gui_undo(u) == 1, "undone again");
    doc_is(d, &m2, "undone again");
    m_free(&m), m_copy(&m, &m2), m_free(&m2);
    p = rp(GUI_RP_FIRST | GUI_RP_LEFT | GUI_RP_TABS), p.left = 10, p.first = -30, p.ntabs = 2, p.tabs[0] = 40, p.tabs[1] = 80;
    CHECK(gui_rtext_para(d, 0, gui_rtext_length(d), &p) == 0, "indents and tabs");
    m_para(&m, 0, m.n, &p);
    CHECK(gui_rtext_get_para(d, 0, 0, &q, NULL) == 0 && q.first == -10 && q.left == 10 && q.ntabs == 2 && q.tabs[1] == 80,
          "the first line held to the left edge: %d", q.first);
    doc_is(d, &m, "tabs");

    /* refusals */
    CHECK(gui_rtext_insert(d, 0, "\xC3\xA9", 2, NULL) == 0, "an e acute");
    m_put(&m, 0, "\xC3\xA9", 2, NULL, NULL, 0);
    n = gui_rtext_changes(d);
    f = rf(GUI_RF_SIZE, 0, 3, 0, 0, 0);
    CHECK(gui_rtext_insert(d, 1, "x", 1, NULL) == -1 && gui_rtext_delete(d, 0, 1) == -1 && gui_rtext_format(d, 1, 2, &f) == -1
          && gui_rtext_insert(d, 0, "\xC3", 1, NULL) == -1 && gui_rtext_insert(d, 0, "a\0b", 3, NULL) == -1
          && gui_rtext_insert(d, 0, "\xED\xA0\x80", 3, NULL) == -1 && gui_rtext_insert(d, 0, "\xC0\xAF", 2, NULL) == -1
          && gui_rtext_insert(d, -1, "x", 1, NULL) == -1 && gui_rtext_insert(d, 999, "x", 1, NULL) == -1
          && gui_rtext_delete(d, 3, 2) == -1, "a character cut, not UTF-8, a NUL, out of range");
    f = rf(GUI_RF_SIZE, 0, 3, 0, 0, 0); CHECK(gui_rtext_format(d, 0, 2, &f) == -1, "3 pixels");
    f = rf(GUI_RF_FAMILY, 0x40, 0, 0, 0, 0); CHECK(gui_rtext_format(d, 0, 2, &f) == -1, "family 40h");
    f = rf(GUI_RF_RGB, 0, 0, 0, GFX_NONE, 0); CHECK(gui_rtext_format(d, 0, 2, &f) == -1, "no colour");
    f = rf(GUI_RF_RGB, 0, 0, 0, GUI_STYLE_ROLE(GLOS_ROLES), 0); CHECK(gui_rtext_format(d, 0, 2, &f) == -1, "role 32");
    f = rf(GUI_RF_RAISED | GUI_RF_LOWERED, 0, 0, GUI_RF_RAISED | GUI_RF_LOWERED, 0, 0);
    CHECK(gui_rtext_format(d, 0, 2, &f) == -1, "raised and lowered");
    f = rf(GUI_RF_LINK, 0, 0, 0, 0, 0), f.link = "x"; CHECK(gui_rtext_format(d, 0, 2, &f) == -1, "a link (R7)");
    f = rf(0x80000, 0, 0, 0, 0, 0); CHECK(gui_rtext_format(d, 0, 2, &f) == -1, "a bit not known");
    f = rf(GUI_RF_BOLD, 0, 0, GUI_RF_BOLD, 0, 0), f.size = 8; CHECK(gui_rtext_format(d, 0, 2, &f) == -1, "a size too small");
    CHECK(gui_rtext_insert(d, 0, "x", 1, &f) == -1 && gui_rtext_get_format(d, 0, 0, &f, NULL) == -1, "... given or read");
    p = rp(GUI_RP_DEPTH), p.depth = 9; CHECK(gui_rtext_para(d, 0, 0, &p) == -1, "depth 9");
    p = rp(GUI_RP_KIND), p.kind = GUI_RB_BULLET; CHECK(gui_rtext_para(d, 0, 0, &p) == -1, "a bullet as a kind");
    p = rp(GUI_RP_LINE), p.line = 600; CHECK(gui_rtext_para(d, 0, 0, &p) == -1, "line 600");
    p = rp(GUI_RP_TABS), p.ntabs = 2, p.tabs[0] = 80, p.tabs[1] = 40; CHECK(gui_rtext_para(d, 0, 0, &p) == -1, "tabs falling");
    p = rp(GUI_RP_LEFT), p.left = GUI_RLEN_MAX + 1; CHECK(gui_rtext_para(d, 0, 0, &p) == -1, "too far");
    CHECK(gui_rtext_changes(d) == (unsigned)n, "a refusal changed the document");
    doc_is(d, &m, "refusals");
    gui_rtext_free(d), m_free(&m);

    /* undo: a word typed one step, a burst broken by a second, Backspace, groups; the state */
    d = gui_rtext_new(), u = gui_rtext_undo(d);
    st[0] = gui_rtext_state(d);
    type_chars(d, NULL, 0, "hello wor");
    st[1] = gui_rtext_state(d);
    glos_sleep(1500);                           /* (a second between keys: a new step) */
    type_chars(d, NULL, 9, "ld\nnext");
    CHECK(gui_undo_steps(u, NULL) == 4 && !strcmp(gui_undo_name(u, 0), "Typing"), "four steps: %d",
          gui_undo_steps(u, NULL));
    s = gui_rtext_text(d, 0, gui_rtext_length(d));
    CHECK(s && !strcmp(s, "hello world\nnext"), "typed: %s", s ? s : "");
    free(s);
    CHECK(gui_undo(u) == 1 && gui_rtext_length(d) == 12, "undone: the word after the line's end");
    CHECK(gui_undo(u) == 1 && gui_rtext_length(d) == 9 && gui_rtext_state(d) == st[1], "undone: the burst after the second");
    CHECK(gui_undo(u) == 1 && gui_rtext_length(d) == 6, "undone: wor");
    CHECK(gui_undo(u) == 1 && gui_rtext_length(d) == 0 && gui_rtext_state(d) == st[0] && gui_undo(u) == 0,
          "undone: hello and its space");
    CHECK(gui_redo(u) == 1 && gui_redo(u) == 1 && gui_rtext_state(d) == st[1], "redone");
    CHECK(gui_redo(u) == 1 && gui_redo(u) == 1 && gui_redo(u) == 0 && gui_rtext_length(d) == 16, "redone all");
    for (i = 0; i < 6; i++)                     /* (Backspace from the end: one step) */
        CHECK(gui_rtext_delete(d, gui_rtext_length(d) - 1, gui_rtext_length(d)) == 0, "Backspace");
    CHECK(gui_undo_steps(u, NULL) == 5 && !strcmp(gui_undo_name(u, 0), "Delete"), "Backspace: one step");
    for (i = 0; i < 3; i++)                     /* (Delete at 0: one more) */
        CHECK(gui_rtext_delete(d, 0, 1) == 0, "Delete");
    CHECK(gui_undo_steps(u, NULL) == 6, "Delete: one step");
    s = gui_rtext_text(d, 0, gui_rtext_length(d));
    CHECK(s && !strcmp(s, "lo worl"), "deleted: %s", s ? s : "");
    free(s);
    CHECK(gui_undo(u) == 1 && gui_undo(u) == 1 && gui_rtext_length(d) == 16, "both undone");
    st[2] = gui_rtext_state(d);
    gui_rtext_begin(d, "Replace");              /* (typing over a choice: one step, and typing on goes into it) */
    gui_rtext_begin(d, "inner");
    CHECK(gui_rtext_delete(d, 6, 11) == 0 && gui_rtext_insert(d, 6, "t", 1, NULL) == 0, "replaced");
    gui_rtext_end(d);
    gui_rtext_end(d);
    type_chars(d, NULL, 7, "here");
    CHECK(gui_undo_steps(u, &i) == 5 && i == 5 && !strcmp(gui_undo_name(u, 0), "Replace"), "the group: one step, typed into");
    s = gui_rtext_text(d, 0, gui_rtext_length(d));
    CHECK(s && !strcmp(s, "hello there\nnext"), "replaced: %s", s ? s : "");
    free(s);
    CHECK(gui_undo(u) == 1 && gui_rtext_state(d) == st[2] && gui_rtext_length(d) == 16, "the group undone");
    ch = gui_rtext_changes(d);
    gui_rtext_begin(d, "Nothing");
    gui_rtext_end(d);
    CHECK(gui_undo_steps(u, NULL) == 5 && gui_rtext_changes(d) == ch, "an empty group: no step");
    gui_rtext_free(d);

    /* Delete and Backspace over empty paragraphs of their own formats: the steps joined, undone and redone */
    d = gui_rtext_new(), u = gui_rtext_undo(d);
    m_init(&m);
    CHECK(gui_rtext_insert(d, 0, "A\n\n\n\nB", -1, NULL) == 0, "empty paragraphs");
    m_put(&m, 0, "A\n\n\n\nB", 6, NULL, NULL, 0);
    for (i = 0; i < 5; i++) {
        p = rp(GUI_RP_KIND | GUI_RP_LEFT), p.kind = (int[]){ GUI_RB_PARA, GUI_RB_HEAD1, GUI_RB_HEAD2, GUI_RB_QUOTE,
                                                            GUI_RB_CODE }[i], p.left = i * 10;
        CHECK(gui_rtext_para(d, i + (i > 0), i + (i > 0), &p) == 0, "paragraph %d", i);
        m_para(&m, i + (i > 0), i + (i > 0), &p);
    }
    glos_sleep(1500);
    m_copy(&m2, &m);
    n = gui_undo_steps(u, NULL);
    CHECK(gui_rtext_delete(d, 2, 3) == 0 && gui_rtext_delete(d, 2, 3) == 0 && gui_undo_steps(u, NULL) == n + 1,
          "Delete twice: one step");
    m_delete(&m, 2, 3), m_delete(&m, 2, 3);
    doc_is(d, &m, "Delete twice");
    CHECK(gui_undo(u) == 1, "undone");
    doc_is(d, &m2, "Delete twice undone");
    CHECK(gui_redo(u) == 1, "redone");
    doc_is(d, &m, "Delete twice redone");
    CHECK(gui_undo(u) == 1, "undone again");
    m_free(&m), m_copy(&m, &m2), m_free(&m2);
    glos_sleep(1500);
    CHECK(gui_rtext_delete(d, 4, 5) == 0 && gui_rtext_delete(d, 3, 4) == 0 && gui_rtext_delete(d, 2, 3) == 0
          && gui_undo_steps(u, NULL) == n + 1, "Backspace three times: one step");
    m_copy(&m2, &m);
    m_delete(&m, 4, 5), m_delete(&m, 3, 4), m_delete(&m, 2, 3);
    doc_is(d, &m, "Backspace thrice");
    CHECK(gui_undo(u) == 1 && gui_redo(u) == 1, "undone, redone");
    doc_is(d, &m, "Backspace thrice redone");
    CHECK(gui_undo(u) == 1, "undone");
    doc_is(d, &m2, "Backspace thrice undone");
    m_free(&m), m_free(&m2);
    gui_rtext_free(d);

    /* pictures: put in, read, shown at another size, deleted and back; text typed after one has none */
    d = gui_rtext_new(), u = gui_rtext_undo(d);
    m_init(&m);
    CHECK(gui_rtext_insert(d, 0, "ab", 2, NULL) == 0, "text");
    m_put(&m, 0, "ab", 2, NULL, NULL, 0);
    id = pic_new(&pc, 0, 0);
    CHECK(gui_rtext_picture(d, 1, &pc) == 0, "a picture");
    m_put(&m, 1, "\xEF\xBF\xBC", 3, NULL, NULL, id);
    CHECK(gui_rtext_insert(d, 4, "c", 1, NULL) == 0, "typed after it");
    m_put(&m, 4, "c", 1, NULL, NULL, 0);
    doc_is(d, &m, "a picture");
    CHECK(gui_rtext_get_picture(d, 0, &pc) == 0 && gui_rtext_get_picture(d, 2, &pc) == 0, "no picture there");
    CHECK(gui_rtext_picture_size(d, 1, 7, 9) == 0, "shown smaller");
    mpics[nmpics] = mpics[id], mpics[nmpics].sw = 7, mpics[nmpics].sh = 9;
    for (i = 1; i < 4; i++)
        m.f[i].pic = nmpics;
    nmpics++;
    doc_is(d, &m, "shown smaller");
    CHECK(gui_rtext_picture_size(d, 0, 7, 9) == -1 && gui_rtext_picture_size(d, 1, 0, 9) == -1, "sizes refused");
    CHECK(gui_rtext_delete(d, 1, 4) == 0 && gui_undo(u) == 1, "deleted, back");
    doc_is(d, &m, "the picture back");
    CHECK(gui_undo(u) == 1, "the size undone");
    for (i = 1; i < 4; i++)
        m.f[i].pic = id;
    doc_is(d, &m, "its size undone");
    pc.type = "PNG"; CHECK(gui_rtext_picture(d, 0, &pc) == -1, "a type in capitals");
    pc.type = "png", pc.w = 0; CHECK(gui_rtext_picture(d, 0, &pc) == -1, "no width");

    /* copy and paste: the copy's formats, paragraphs and pictures; pasted at a paragraph's start and inside one */
    p = rp(GUI_RP_KIND), p.kind = GUI_RB_QUOTE;
    CHECK(gui_rtext_insert(d, 5, "\nquoted\ntail", -1, NULL) == 0 && gui_rtext_para(d, 6, 6, &p) == 0, "three paragraphs");
    m_put(&m, 5, "\nquoted\ntail", 12, NULL, NULL, 0), m_para(&m, 6, 6, &p);
    f = rf(GUI_RF_UNDERLINE, 0, 0, GUI_RF_UNDERLINE, 0, 0);
    CHECK(gui_rtext_format(d, 8, 10, &f) == 0, "underlined");
    m_format(&m, 8, 10, &f);
    c = gui_rtext_copy(d, 1, 10);
    m_sub(&m2, &m, 1, 10);
    CHECK(c != NULL && gui_rtext_changes(c) == 0, "copied");
    doc_is(c, &m2, "the copy");
    e = gui_rtext_new();
    CHECK(gui_rtext_paste(e, 0, c) == 0, "pasted into another");
    {
        struct model me;
        m_init(&me), m_paste(&me, 0, &m2);
        doc_is(e, &me, "pasted at a paragraph's start");
        CHECK(gui_rtext_paste(e, 4, c) == 0 && gui_rtext_paste(e, 2, c) == -1, "pasted inside a paragraph (not a character)");
        m_paste(&me, 4, &m2);
        doc_is(e, &me, "pasted inside one");
        CHECK(gui_undo(gui_rtext_undo(e)) == 1, "the paste undone");
        m_free(&me), m_init(&me), m_paste(&me, 0, &m2);
        doc_is(e, &me, "the paste undone");
        m_free(&me);
    }
    CHECK(gui_rtext_paste(d, gui_rtext_length(d), c) == 0, "pasted into itself");
    m_paste(&m, m.n, &m2);
    doc_is(d, &m, "pasted into itself");
    gui_rtext_free(c), m_free(&m2), gui_rtext_free(e);

    /* GRT: this document, exactly */
    grt_round(d, &m, "GRT of a picture and paragraphs");
    s = grt_of(d, &n);
    CHECK(s && strstr(s, "\npicture 1 type=png ") && !strstr(s, "\npicture 2") && strstr(s, "a{pic=1}\xEF\xBF\xBC{}c")
          && strstr(s, "\np | tailb{pic=1}\xEF\xBF\xBC{}c\n"), "GRT's picture, named twice:\n%s", s ? s : "");
    free(s);
    gui_rtext_free(d), m_free(&m);

    /* GRT of nothing; of everything a format can say; Unicode and the characters escaped */
    d = gui_rtext_new();
    m_init(&m);
    s = grt_of(d, &n);
    CHECK(s && !strcmp(s, "GRT 1\n# GLOS rich text: docs/v1/grt.md\nbase sans 13 c=field_text\np |\n"), "an empty GRT:\n%s",
          s ? s : "");
    free(s);
    grt_round(d, &m, "an empty document");
    {
        static const char text[] = "{braces} and #{#9}\ttab, \xC3\xA9t\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\x98\x80 "
                                   "\xE2\x80\xA8 \xC2\x85 \x01 \x7F end  \n\n\xEF\xBF\xBC no picture\n|p | x}{ ";
        CHECK(gui_rtext_insert(d, 0, text, -1, NULL) == 0, "Unicode");
        m_put(&m, 0, text, (long)strlen(text), NULL, NULL, 0);
    }
    s = grt_of(d, &n);
    CHECK(s && strstr(s, "\np | {{braces} and #{{#9}{#9}tab,") && strstr(s, "{#8232} {#133} {#1} {#127} end {#32}\np |\n")
          && strstr(s, "\np | |p | x}{{{#32}\n"), "GRT's escapes:\n%s", s ? s : "");
    free(s);
    for (i = 0; i < 12; i++) {                  /* (formats of every kind on the way) */
        static const unsigned sets[12] = { GUI_RF_BOLD, GUI_RF_ITALIC, GUI_RF_UNDERLINE, GUI_RF_STRIKE, GUI_RF_RAISED,
                                           GUI_RF_LOWERED, GUI_RF_FAMILY, GUI_RF_SIZE, GUI_RF_RGB, GUI_RF_BACK,
                                           GUI_RF_RGB, GUI_RF_BACK };
        long a = snap(&m, i * 3), b = snap(&m, a + 5);
        f = rf(sets[i], i & 1 ? GUI_FAMILY_SERIF : GUI_FAMILY_MONO, 4 + i * 15, sets[i], i < 10 ? GUI_STYLE_ROLE(i * 3)
               : 0x123456, i < 10 ? 0xABCDEF : GUI_STYLE_ROLE(GLOS_ROLE_GOOD));
        CHECK(gui_rtext_format(d, a, b, &f) == 0, "format %d", i);
        m_format(&m, a, b, &f);
    }
    f = rf(GUI_RF_SIZE | GUI_RF_BOLD, 0, 30, GUI_RF_BOLD, 0, 0);
    CHECK(gui_rtext_format(d, snap(&m, 70), gui_rtext_length(d), &f) == 0, "to the end, and the end's");
    m_format(&m, snap(&m, 70), m.n, &f);
    for (i = 0; i < gui_rtext_paras(d); i++) {
        p = rp(0xFFF), p.kind = (int[]){ GUI_RB_HEAD1, GUI_RB_CODE, GUI_RB_QUOTE, GUI_RB_PARA }[i % 4];
        p.list = i % 7, p.depth = i, p.start = i * 3, p.align = i % 4, p.left = i * 10, p.right = i * 7, p.first = -i * 5;
        p.before = i, p.after = i * 2, p.line = 100 + 50 * i, p.ntabs = i, p.tabs[0] = 11, p.tabs[1] = 22, p.tabs[2] = 4000;
        CHECK(gui_rtext_para(d, gui_rtext_para_start(d, i), gui_rtext_para_start(d, i), &p) == 0, "paragraph %d", i);
        m_para(&m, m_para_start(&m, i), m_para_start(&m, i), &p);
    }
    doc_is(d, &m, "everything");
    grt_round(d, &m, "everything");
    s = grt_of(d, &n);
    CHECK(s && strstr(s, "\np kind=h1 |") && strstr(s, "tabs=11,22,4000"), "GRT's paragraphs:\n%s", s ? s : "");
    free(s);
    gui_rtext_free(d), m_free(&m);

    /* what a later version wrote: kept, written back */
    d = gui_rtext_new();
    {
        static const char later[] = "\xEF\xBB\xBFGRT 1 minor=7\r\n# a comment\r\nbase serif 16 c=#102030 hl=mark sup\r\n"
            "meta author=\"Ann | {B}\" when=2027\n more of it\n"
            "p kind=h2 glow=3 | Title {b x=\"a b}\" -sup}bold{} {#123}{wave=on}x{}\n"
            "p |\n\n"
            "p | {pic=2}\xEF\xBF\xBC{}\n"
            "picture 2 type=jpeg size=2x1 shown=4x2 bytes=3 note=\"kept\"\n QUJD\n";
        static const char again[] = "GRT 1\n# GLOS rich text: docs/v1/grt.md\nbase serif 16 sup c=#102030 hl=mark\n"
            "meta author=\"Ann | {B}\" when=2027\n more of it\n"
            "p kind=h2 glow=3 | Title {b -sup x=\"a b}\"}bold{} {{{wave=on}x{}\n"
            "p |\n"
            "p | {pic=1}\xEF\xBF\xBC{}\n"
            "picture 1 type=jpeg size=2x1 shown=4x2 bytes=3 note=\"kept\"\n QUJD\n";
        CHECK(gui_rtext_load(d, later, (long)sizeof later - 1, GUI_RT_GRT, err, sizeof err) == 0, "a later GRT: %s", err);
        s = grt_of(d, &n);
        CHECK(s && !strcmp(s, again), "a later GRT written back:\n%s", s ? s : "");
        CHECK(gui_rtext_get_picture(d, gui_rtext_para_start(d, 2), &pc) == 1 && pc.len == 3 && !memcmp(pc.data, "ABC", 3)
              && !strcmp(pc.type, "jpeg") && pc.show_w == 4, "its picture");
        CHECK(gui_rtext_get_format(d, 0, 0, &f, NULL) == 0 && f.family == GUI_FAMILY_SERIF && f.px == 16
              && f.flags == GUI_RF_RAISED && f.rgb == 0x102030 && f.back == GUI_STYLE_ROLE(GLOS_ROLE_MARK), "the base read");
        e = gui_rtext_new();
        CHECK(gui_rtext_load(e, s, n, GUI_RT_GRT, err, sizeof err) == 0, "loaded again: %s", err);
        free(s);
        s = grt_of(e, &n);
        CHECK(s && !strcmp(s, again), "written back again:\n%s", s ? s : "");
        free(s);
        gui_rtext_free(e);
    }

    /* wrong files: refused, saying why, the document as it was */
    {
        static const struct { const char *file, *why; } wrong[] = {
            { "", "not GLOS rich text" }, { "GRT\n", "not GLOS rich text" }, { "RTF 1\n", "not GLOS rich text" },
            { "GRT 2\np | x\n", "a later version of GLOS rich text (2)" },
            { "GRT 1\np | {300}x\n", "line 2: a format it can't have: 300" },
            { "GRT 1\np | {c=#12345}x\n", "line 2: a format it can't have: c=#12345" },
            { "GRT 1\np | {b x\n", "line 2: a { not closed" }, { "GRT 1\np | {x=\"y}\n", "line 2: a quote not closed" },
            { "GRT 1\np x\n", "line 2: a paragraph without its |" },
            { "GRT 1\np depth=9 |\n", "line 2: a paragraph's format it can't have: depth=9" },
            { "GRT 1\np tabs=8,4 |\n", "line 2: a paragraph's format it can't have: tabs=8,4" },
            { "GRT 1\np left=5 first=-6 |\n", "line 2: a first line left of the left edge" },
            { "GRT 1\np | a{#10}b\n", "line 2: a character it can't have" },
            { "GRT 1\np | a{#55296}b\n", "line 2: a character it can't have" },
            { "GRT 1\np | \xC3\n", "line 2: not UTF-8 text" },
            { "GRT 1\np | {pic=1}x\npicture 1 type=png size=1x1 bytes=1\n QQ==\n", "line 2: a picture's format on text" },
            { "GRT 1\np | {pic=1}\xEF\xBF\xBC\n", "line 2: a picture's format on a paragraph's end" },
            { "GRT 1\np | {pic=3}\xEF\xBF\xBC{}\n", "picture 3 is missing" },
            { "GRT 1\np |\nbase mono 9\n", "line 3: the base after the text" },
            { "GRT 1\nbase pic=1\n", "line 2: a picture in the base" },
            { "GRT 1\n more\n", "line 2: a line going on from nothing" },
            { "GRT 1\npicture 1 type=png size=1x1 bytes=2\n QQ==\n", "line 2: a picture's bytes aren't what it says" },
            { "GRT 1\npicture 1 type=png size=1x1 bytes=1\n Q=Q=\n", "line 2: a picture's bytes aren't what it says" },
            { "GRT 1\npicture 1 type=PNG size=1x1 bytes=1\n QQ==\n", "line 2: a picture's attribute it can't have" },
            { "GRT 1\npicture 1 size=1x1 bytes=1\n QQ==\n", "line 2: a picture without its type, size or bytes" },
            { "GRT 1\npicture 1 type=png size=1x1 bytes=1\n QQ==\npicture 1 type=png size=1x1 bytes=1\n QQ==\n",
              "line 4: a picture's number twice" },
        };
        char *before = grt_of(d, &n);
        ch = gui_rtext_changes(d);
        for (i = 0; i < (int)(sizeof wrong / sizeof wrong[0]); i++) {
            err[0] = 0;
            CHECK(gui_rtext_load(d, wrong[i].file, (long)strlen(wrong[i].file), GUI_RT_GRT, err, sizeof err) == -1
                  && !strncmp(err, wrong[i].why, strlen(wrong[i].why)), "wrong file %d: \"%s\", not \"%s\"", i, err,
                  wrong[i].why);
        }
        s = grt_of(d, &n);
        CHECK(before && s && !strcmp(before, s) && gui_rtext_changes(d) == ch, "a wrong file changed the document");
        free(before), free(s);
        CHECK(gui_rtext_load(d, "GRT 1\n", 6, GUI_RT_GRT, err, sizeof err) == 0 && gui_rtext_length(d) == 0
              && gui_rtext_paras(d) == 1 && gui_rtext_changes(d) == ch + 1 && gui_undo_steps(gui_rtext_undo(d), NULL) == 0,
              "a header alone: empty");
        CHECK(gui_rtext_load(d, "x", 1, GUI_RT_RTF, err, sizeof err) == -1, "RTF (R5)");
    }

    /* text: CR LF and CR, what isn't UTF-8 */
    CHECK(gui_rtext_load(d, "a\r\nb\rc\xC3(\0d\n", 11, GUI_RT_TEXT, err, sizeof err) == 0, "text loaded");
    s = gui_rtext_save(d, GUI_RT_TEXT, &n);
    CHECK(s && n == 14 && !memcmp(s, "a\nb\nc\xEF\xBF\xBD(\xEF\xBF\xBD" "d\n", 14) && gui_rtext_paras(d) == 4, "text: %s", s);
    free(s);
    gui_rtext_free(d);
}

/* ---- the fuzz */
struct hist { struct model m; unsigned state; };

static const char *const BITS[] = { "a", "b", "c", " ", " ", "\n", "\xC3\xA9", "\xE6\x97\xA5", "\xF0\x9F\x98\x80", "{", "\t",
                                    "\xEF\xBF\xBC", "}", "#", "|", "\xE2\x80\xA8", "z", "y" };

static int bound(const struct model *m, long at)       /* on a character's boundary */
{
    return at >= 0 && at <= m->n && (at == m->n || (m->t[at] & 0xC0) != 0x80);
}

static long rpos(const struct model *m)        /* an offset on a character's boundary */
{
    long at = rn((int)m->n + 1);
    while (at > 0 && at < m->n && (m->t[at] & 0xC0) == 0x80)
        at--;
    return at;
}

static struct gui_rformat rand_format(void)
{
    static const int px[3] = { 10, 13, 22 };
    static const unsigned rgb[3] = { GUI_STYLE_ROLE(GLOS_ROLE_FIELD_TEXT), GUI_STYLE_ROLE(GLOS_ROLE_LINK), 0xFF0000 };
    static const unsigned back[3] = { GFX_NONE, 0xFFFF00, GUI_STYLE_ROLE(GLOS_ROLE_MARK) };
    unsigned set = (unsigned)rn(16) | ((unsigned)rn(64) << 8), flags = (unsigned)rn(64) << 8;
    if ((set & flags & (GUI_RF_RAISED | GUI_RF_LOWERED)) == (GUI_RF_RAISED | GUI_RF_LOWERED))
        flags &= ~(unsigned)GUI_RF_LOWERED;
    return rf(set, GUI_FAMILY_SANS + 0x10 * rn(3), px[rn(3)], flags, rgb[rn(3)], back[rn(3)]);
}

static struct gui_rpara rand_para(void)
{
    struct gui_rpara p = rp((unsigned)rn(0x1000));
    static const int kinds[4] = { GUI_RB_PARA, GUI_RB_HEAD2, GUI_RB_QUOTE, GUI_RB_CODE };
    p.kind = kinds[rn(4)], p.list = rn(7), p.depth = rn(3), p.start = rn(3), p.align = rn(4), p.left = rn(3) * 20;
    p.right = rn(2) * 5, p.first = rn(3) * 15 - 15, p.before = rn(2) * 6, p.after = rn(2) * 6, p.line = 100 + 50 * rn(3);
    p.ntabs = rn(3), p.tabs[0] = 30, p.tabs[1] = 60;
    return p;
}

static long last_at;                           /* where typing goes on (merges) */

static void push_hist(struct hist *h, int *nh, int *cur, struct gui_rtext *d, const struct model *m, unsigned before)
{
    if (gui_rtext_state(d) == before)          /* (no change: no step, the history as it was) */
        return;
    while (*nh > *cur + 1)
        m_free(&h[--*nh].m);
    m_copy(&h[*nh].m, m), h[*nh].state = gui_rtext_state(d);
    *cur = (*nh)++;
}

static void fuzz_edit(struct gui_rtext *d, struct model *m, struct hist *h, int *nh, int *cur)
{
    unsigned before = gui_rtext_state(d);
    int what = rn(100), ok = 0;
    char where[64];
    if (m->n > 400 && what < 50)
        what = 40;
    if (what < 35) {                            /* typing, or a few characters */
        char s[40];
        long at = rn(10) < 6 && bound(m, last_at) ? last_at : rpos(m), n = 0;
        int k = rn(3) ? 1 : 1 + rn(5);
        while (k--) {
            const char *b = BITS[rn((int)(sizeof BITS / sizeof BITS[0]))];
            memcpy(s + n, b, strlen(b)), n += (long)strlen(b);
        }
        if (rn(6) == 0) {
            struct gui_rformat f = rand_format();
            ok = gui_rtext_insert(d, at, s, n, &f) == 0;
            m_put(m, at, s, n, NULL, &f, 0);
        } else {
            ok = gui_rtext_insert(d, at, s, n, NULL) == 0;
            m_put(m, at, s, n, NULL, NULL, 0);
        }
        last_at = at + n;
        snprintf(where, sizeof where, "insert %ld at %ld", n, at);
    } else if (what < 55 && m->n) {             /* deleting: a range, or Backspace and Delete */
        long a = rpos(m), b = rpos(m), t;
        if (rn(2) && bound(m, last_at)) {
            a = last_at;
            if (rn(2) && a > 0)
                for (b = a--; a > 0 && (m->t[a] & 0xC0) == 0x80; a--)
                    ;
            else
                for (b = a < m->n ? a + 1 : a; b < m->n && (m->t[b] & 0xC0) == 0x80; b++)
                    ;
        }
        if (a > b)
            t = a, a = b, b = t;
        ok = gui_rtext_delete(d, a, b) == 0;
        m_delete(m, a, b);
        last_at = a;
        snprintf(where, sizeof where, "delete %ld to %ld", a, b);
    } else if (what < 70) {                     /* a format */
        long a = rpos(m), b = rpos(m), t;
        struct gui_rformat f = rand_format();
        if (a > b)
            t = a, a = b, b = t;
        ok = gui_rtext_format(d, a, b, &f) == 0;
        m_format(m, a, b, &f);
        snprintf(where, sizeof where, "format %ld to %ld (%x)", a, b, f.set);
    } else if (what < 80) {                     /* a paragraph format */
        long a = rpos(m), b = rpos(m), t;
        struct gui_rpara p = rand_para();
        if (a > b)
            t = a, a = b, b = t;
        ok = gui_rtext_para(d, a, b, &p) == 0;
        m_para(m, a, b, &p);
        snprintf(where, sizeof where, "paragraphs %ld to %ld (%x)", a, b, p.set);
    } else if (what < 86) {                     /* a picture */
        struct gui_rpic pc;
        long at = rpos(m);
        int id = pic_new(&pc, rn(2) ? 0 : 1 + rn(50), rn(2) ? 0 : 1 + rn(50));
        ok = gui_rtext_picture(d, at, &pc) == 0;
        m_put(m, at, "\xEF\xBF\xBC", 3, NULL, NULL, id);
        snprintf(where, sizeof where, "picture at %ld", at);
    } else if (what < 90) {                     /* a picture shown at another size */
        long at, i;
        if (!m->n)
            return;
        for (at = rpos(m), i = 0; i < m->n && !(m->f[(at + i) % m->n].pic && (m->t[(at + i) % m->n] & 0xC0) != 0x80); i++)
            ;
        if (i == m->n)
            return;
        at = (at + i) % m->n;
        {
            int w = 1 + rn(60), hh = 1 + rn(60), id = m->f[at].pic;
            ok = gui_rtext_picture_size(d, at, w, hh) == 0;
            if (w != mpics[id].sw || hh != mpics[id].sh) {
                mpics[nmpics] = mpics[id], mpics[nmpics].sw = w, mpics[nmpics].sh = hh;
                for (i = 0; i < 3; i++)
                    m->f[at + i].pic = nmpics;
                nmpics += nmpics < MAXPIC - 1;
            }
            snprintf(where, sizeof where, "picture at %ld shown %dx%d", at, w, hh);
        }
    } else {                                    /* a copy pasted */
        long a = rpos(m), b = rpos(m), t, at;
        struct gui_rtext *c;
        struct model mc;
        if (a > b)
            t = a, a = b, b = t;
        c = gui_rtext_copy(d, a, b);
        m_sub(&mc, m, a, b);
        CHECK(c != NULL, "a copy");
        if (!c) {
            m_free(&mc);
            return;
        }
        doc_is(c, &mc, "a copy");
        at = rpos(m);
        ok = gui_rtext_paste(d, at, c) == 0;
        m_paste(m, at, &mc);
        m_free(&mc), gui_rtext_free(c);
        snprintf(where, sizeof where, "paste %ld to %ld at %ld", a, b, at);
    }
    CHECK(ok, "refused: %s", where);
    if (doc_is(d, m, where))
        push_hist(h, nh, cur, d, m, before);
}

struct fz {                              /* the fuzz's state */
    unsigned seed;
    struct gui_rtext *d;
    struct gui_undo *u;
    struct model m;
    struct hist *h;
    int nh, cur, undos, redos;
};

static void fz_undo(struct fz *z, int op, int redo)   /* to a state of the history before this one (after it) */
{
    int r = redo ? gui_redo(z->u) : gui_undo(z->u), j;
    unsigned s = gui_rtext_state(z->d);
    if (redo)
        for (j = z->cur + 1; j < z->nh && z->h[j].state != s; j++)
            ;
    else
        for (j = z->cur - 1; j >= 0 && z->h[j].state != s; j--)
            ;
    CHECK(r ? j >= 0 && j < z->nh : z->cur == (redo ? z->nh - 1 : 0), "seed %u op %d: %s to state %u (the history at %d of %d)",
          z->seed, op, redo ? "redo" : "undo", s, z->cur, z->nh);
    if (r && j >= 0 && j < z->nh) {
        z->cur = j;
        if (redo)
            z->redos++;
        else
            z->undos++;
        m_free(&z->m), m_copy(&z->m, &z->h[j].m);
        doc_is(z->d, &z->m, redo ? "redone" : "undone");
    }
    last_at = rpos(&z->m);
}

static int fuzz(unsigned seed, int ops)
{
    struct fz z;
    int i, k, f0 = fails;
    long most = 0;
    memset(&z, 0, sizeof z);
    z.seed = seed, z.d = gui_rtext_new(), z.u = gui_rtext_undo(z.d), z.nh = 1;
    z.h = malloc((size_t)(ops * 3 + 2) * sizeof *z.h);
    nmpics = 1;                                 /* (the model's pictures each run's own: a long run by hand made more
                                                   than MAXPIC, and shared the last) */
    rnd_state = seed;
    last_at = 0;
    m_init(&z.m);
    m_copy(&z.h[0].m, &z.m), z.h[0].state = gui_rtext_state(z.d);
    for (i = 0; i < ops && fails < f0 + 5; i++) {
        int what = rn(100);
        if (rn(8) == 0)
            glos_sleep(1100);                   /* (a pause: typing's step ends) */
        if (what < 12) {                        /* undone some steps, then some of them redone */
            int n = 1 + rn(5), back = rn(n + 1);
            for (k = 0; k < n; k++)
                fz_undo(&z, i, 0);
            for (k = 0; k < back; k++)
                fz_undo(&z, i, 1);
            continue;
        }
        if (what < 16) {                        /* a group: one step (the states between stay in the history:
                                                   undo and redo pass them, looking for theirs) */
            k = 2 + rn(2);
            gui_rtext_begin(z.d, "Group");
            while (k--)
                fuzz_edit(z.d, &z.m, z.h, &z.nh, &z.cur);
            gui_rtext_end(z.d);
        } else
            fuzz_edit(z.d, &z.m, z.h, &z.nh, &z.cur);
        if (z.m.n > most)
            most = z.m.n;
        if (i % 37 == 36)
            grt_round(z.d, &z.m, "the fuzz's GRT");
    }
    while (gui_undo(z.u))                       /* all undone: the start; all redone: the history's end */
        ;
    CHECK(gui_rtext_state(z.d) == z.h[0].state, "seed %u: all undone, state %u", seed, gui_rtext_state(z.d));
    doc_is(z.d, &z.h[0].m, "all undone");
    while (gui_redo(z.u))
        ;
    CHECK(gui_rtext_state(z.d) == z.h[z.nh - 1].state, "seed %u: all redone", seed);
    doc_is(z.d, &z.h[z.nh - 1].m, "all redone");
    gui_undo_clear(z.u);
    CHECK(counts_sound(z.d), "seed %u: the formats' counts", seed);
    grt_round(z.d, &z.h[z.nh - 1].m, "the fuzz's end");
    for (i = 0; i < z.nh; i++)
        m_free(&z.h[i].m);
    m_free(&z.m), free(z.h);
    gui_rtext_free(z.d);
    printf("rtext_test: fuzz seed %u: %d operations, %d steps undone, %d redone, %ld bytes at most\n", seed, ops, z.undos,
           z.redos, most);
    return fails == f0;
}

static void doc_tests(void)
{
    unsigned seed;
    int f0 = fails, c0 = checks;
    unsigned seeds = getenv("RTEXT_FUZZ_SEEDS") ? (unsigned)atoi(getenv("RTEXT_FUZZ_SEEDS")) : 12;
    int ops = getenv("RTEXT_FUZZ_OPS") ? atoi(getenv("RTEXT_FUZZ_OPS")) : 400;
    doc_fixed();
    for (seed = 1; seed <= seeds && fails == f0; seed++)   /* (RTEXT_FUZZ_SEEDS and _OPS: a longer run by hand) */
        fuzz(seed * 2654435761u, ops);
    printf("rtext_test: the document: %d checks, %d failed\n", checks - c0, fails - f0);
}

/* ---- (2026-12-20) A label that fits its text (gui_label_fit, sdk/gui/basic.c and fonts.c's gui_font_smaller): its
   face a step smaller at a time while the text is too wide (a scaled font's steps 22, 18, 14, 11; a size between
   steps to the step below; a bitmap face's 14, 11, 9; a style's scaled font in the UI's slot known by its glyphs),
   none smaller than its least; too wide still, cut with "...", drawn inside the label (aligned right: cut at its
   start; left: at its end); a box's 6 pixels each side; off, its font always. Without PDFFONTS.DAT the bitmap faces'
   part alone. */

static int fit_cut;

static const struct gfx_font *fit_font(struct gui_widget *l, int w, const char *text)   /* l w wide: its font now */
{
    l->r.x = 10, l->r.y = 2, l->r.w = w, l->r.h = 30;
    gui_set_text(l, text);
    return gui_label_font_now(l, &fit_cut);
}

static int fit_inside(struct gui_widget *l, int *left, int *right)     /* drawn on white: 1 if something was drawn
                                                   and nothing outside it; the leftmost and rightmost columns inked */
{
    static unsigned px[320 * 34];
    struct gfx_surface s;
    int x, y, in = 0;
    for (x = 0; x < 320 * 34; x++)
        px[x] = 0xFFFFFF;
    gfx_init(&s, px, 320, 34, 320 * 4, &gfx_fmt888);
    l->cls->draw(l, &s);
    *left = 320, *right = -1;
    for (y = 0; y < 34; y++)
        for (x = 0; x < 320; x++)
            if (px[y * 320 + x] != 0xFFFFFF) {
                if (x < l->r.x || x >= l->r.x + l->r.w || y < l->r.y || y >= l->r.y + l->r.h)
                    return 0;
                in = 1;
                *left = x < *left ? x : *left, *right = x > *right ? x : *right;
            }
    return in;
}

static void fit_tests(int nofaces)
{
    static const char t[] = "The quick brown fox jumps";
    struct gui_window *win = gui_window("Fit", 320, 60, 0);
    struct gui_widget *l = gui_label(win->root, "");
    const struct gfx_font *s9 = gui_font_get(GUI_FONT_SANS, 0), *s11 = gui_font_get(GUI_FONT_SANS, 1);
    const struct gfx_font *m9 = gui_font_get(GUI_FONT_MONO, 0), *m11 = gui_font_get(GUI_FONT_MONO, 1);
    const struct gfx_font *m14 = gui_font_get(GUI_FONT_MONO, 2), *f;
    struct gfx_aa list[3];
    struct gui_fontstate theirs;
    int c0 = checks, f0 = fails, left, right;
#define W(font) gfx_text_width(font, t, -1)
    CHECK(s9 && s11 && m9 && m11 && m14, "fit: the bitmap faces (FONTS.DAT)");
    if (!s9 || !s11 || !m9 || !m11 || !m14)
        return;
    /* off: its own font, never cut */
    gui_label_style(l, s11, GFX_NONE, -1);
    CHECK(fit_font(l, W(s9), t) == s11 && !fit_cut, "fit: off, its own font");
    /* the bitmap Sans: 11, then 9; too wide at 9, cut at its end, inside the label */
    gui_label_fit(l, 9);
    CHECK(fit_font(l, 300, t) == s11 && !fit_cut, "fit: fits in its own");
    CHECK(fit_font(l, W(s11), t) == s11 && !fit_cut, "fit: just fits in its own");
    CHECK(fit_font(l, W(s11) - 1, t) == s9 && !fit_cut, "fit: a step smaller: %s", fit_font(l, W(s11) - 1, t)->name);
    CHECK(fit_font(l, W(s9) - 1, t) == s9 && fit_cut, "fit: cut at the smallest");
    CHECK(fit_inside(l, &left, &right) && left <= l->r.x + 2 && right >= l->r.x + l->r.w - 4, "fit: cut, drawn inside "
          "it, all its width (%d..%d of %d..%d)", left, right, l->r.x, l->r.x + l->r.w - 1);
    gui_label_fit(l, 10);                       /* (9 below the least: none smaller) */
    CHECK(fit_font(l, W(s11) - 1, t) == s11 && fit_cut, "fit: no step below its least");
    /* the bitmap Mono at 14, right-aligned: 11, 9, then cut at its start (its end at the label's right) */
    gui_label_style(l, m14, GFX_NONE, 1);
    gui_label_fit(l, 9);
    CHECK(fit_font(l, W(m11), t) == m11 && !fit_cut, "fit: mono 14 to 11");
    CHECK(fit_font(l, W(m11) - 1, t) == m9 && !fit_cut, "fit: mono 14 to 9");
    CHECK(fit_font(l, W(m9) - 1, t) == m9 && fit_cut, "fit: mono cut");
    CHECK(fit_inside(l, &left, &right) && right >= l->r.x + l->r.w - 3, "fit: cut at its start, drawn inside it to its "
          "right (%d..%d of %d..%d)", left, right, l->r.x, l->r.x + l->r.w - 1);
    gui_label_box(l, 1);                        /* (in a box: 6 pixels each side less) */
    CHECK(fit_font(l, W(m11) + 12, t) == m11 && !fit_cut, "fit: boxed, to 11");
    CHECK(fit_font(l, W(m11) + 11, t) == m9 && !fit_cut, "fit: boxed, to 9");
    CHECK(fit_font(l, W(m9) + 11, t) == m9 && fit_cut && fit_inside(l, &left, &right), "fit: boxed, cut inside it");
    gui_label_box(l, 0);
    /* the UI's slot as the theme has it (the bitmap Sans at its size) */
    if (gui_font->glyph == s11->glyph) {
        gui_label_style(l, gui_font, GFX_NONE, -1);
        CHECK(fit_font(l, W(s11) - 1, t) == s9 && !fit_cut, "fit: the UI's font to the small one");
    }
    if (!nofaces) {
        const struct gfx_font *b22 = gui_font_scaled(GUI_FAMILY_SANS, GUI_FS_BOLD, 22);
        const struct gfx_font *b18 = gui_font_scaled(GUI_FAMILY_SANS, GUI_FS_BOLD, 18);
        const struct gfx_font *b14 = gui_font_scaled(GUI_FAMILY_SANS, GUI_FS_BOLD, 14);
        const struct gfx_font *b11 = gui_font_scaled(GUI_FAMILY_SANS, GUI_FS_BOLD, 11);
        const struct gfx_font *b16 = gui_font_scaled(GUI_FAMILY_SANS, GUI_FS_BOLD, 16);
        gui_label_style(l, b22, GFX_NONE, 1);
        gui_label_fit(l, 11);
        CHECK(fit_font(l, W(b22), t) == b22 && !fit_cut, "fit: scaled 22 fits");
        CHECK(fit_font(l, W(b22) - 1, t) == b18 && !fit_cut, "fit: scaled 22 to 18");
        CHECK(fit_font(l, W(b14), t) == b14 && !fit_cut, "fit: scaled 22 to 14");
        CHECK(fit_font(l, W(b11), t) == b11 && !fit_cut, "fit: scaled 22 to 11");
        CHECK(fit_font(l, W(b11) - 1, t) == b11 && fit_cut && fit_inside(l, &left, &right), "fit: scaled, cut");
        gui_label_style(l, b16, GFX_NONE, 1);   /* (between steps: to the step below) */
        CHECK(fit_font(l, W(b16) - 1, t) == b14 && !fit_cut, "fit: scaled 16 to 14");
        gui_fonts_save(&theirs);
        gui_fonts_style(GUI_FAMILY_SERIF, 0, 18, list);        /* (a style's Serif 18 in the UI's slot) */
        gui_label_style(l, gui_font, GFX_NONE, -1);
        f = gui_font_scaled(GUI_FAMILY_SERIF, 0, 14);
        CHECK(fit_font(l, W(gui_font) - 1, t) == f, "fit: the slot's Serif 18 to 14");
        gui_fonts_load(&theirs);
    }
#undef W
    gui_close(win);
    printf("rtext_test: labels that fit: %d checks, %d failed\n", checks - c0, fails - f0);
}

/* ---- (2027-01-01) No font file at all beside the program: no FONTS.DAT, SMOOTH.DAT or PDFFONTS.DAT (a program copied
   alone, as the Loop A desk suite's dashboard case had DASH.EXE, which faulted in gfx_text_width with the NULL font
   gui_font_get gave it for the large size). The normal size alone, built in; gui_font_get NULL for the small and the
   large one (gui.h's contract). A NULL font given to the toolkit's text calls draws and measures as the UI's font,
   gui_font, whatever it holds (a style's mono here); given to gfx_text and gfx_text_width, as gfx_font_ui; an editor
   given none keeps its own, the mono face. */

static unsigned nf_a[320 * 34], nf_b[320 * 34];

static void nf_two(struct gfx_surface *a, struct gfx_surface *b)      /* both white */
{
    int i;
    for (i = 0; i < 320 * 34; i++)
        nf_a[i] = nf_b[i] = 0xFFFFFF;
    gfx_init(a, nf_a, 320, 34, 320 * 4, &gfx_fmt888);
    gfx_init(b, nf_b, 320, 34, 320 * 4, &gfx_fmt888);
}

static int nf_inked(void)                       /* something drawn, the same in both */
{
    int i;
    for (i = 0; i < 320 * 34 && nf_a[i] == 0xFFFFFF; i++) ;
    return i < 320 * 34 && !memcmp(nf_a, nf_b, sizeof nf_a);
}

static struct gui_window *nf_editor(int none, const char *text)       /* a window of an editor, drawn */
{
    struct gui_window *win = gui_window("No fonts", 300, 120, 0);
    struct gui_widget *e = gui_editor(win->root);
    gui_grow(e, 1);
    if (none)
        gui_editor_font(e, NULL);
    gui_editor_set(e, text, strlen(text));
    gui_show(win, 1);
    gui_step(0);
    return win;
}

static void nofonts_tests(void)
{
    static const char t[] = "The quick brown fox jumps", amp[] = "&Open the file \xC3\xA9";
    struct gfx_surface a, b;
    struct gfx_aa list[3];
    struct gui_fontstate theirs;
    struct gui_window *w1, *w2;
    unsigned long len;
    int i, x1, x2, c0 = checks, f0 = fails;
    CHECK(!gui_font_face(GUI_FAMILY_SANS, 0, &len) && !gui_font_scaled(GUI_FAMILY_SANS, GUI_FS_BOLD, 22),
          "nofonts: a scaled font without PDFFONTS.DAT");
    for (i = 0; i < 3; i++)
        CHECK(!gui_font_get(i, 0) && !gui_font_get(i, 2) && gui_font_get(i, 1), "nofonts: face %d's sizes", i);
    CHECK(gui_font_get(GUI_FONT_SANS, 1) == &gfx_font_ui && gui_font_get(GUI_FONT_BOLD, 1) == &gfx_font_bold
          && gui_font_get(GUI_FONT_MONO, 1) == &gfx_font_mono, "nofonts: the normal size, built in");
    CHECK(!gui_font_get(3, 1) && !gui_font_get(-1, 1) && !gui_font_get(GUI_FONT_SANS, 3), "nofonts: out of range");
    CHECK(gui_font->glyph == gfx_font_ui.glyph, "nofonts: the UI's font %s", gui_font->name);
    /* the 2D library: NULL is gfx_font_ui */
    CHECK(gfx_text_width(NULL, t, -1) == gfx_text_width(&gfx_font_ui, t, -1) && gfx_text_width(NULL, t, -1) > 0,
          "nofonts: gfx_text_width's NULL %d", gfx_text_width(NULL, t, -1));
    nf_two(&a, &b);
    x1 = gfx_text(&a, 2, 2, NULL, t, -1, 0);
    x2 = gfx_text(&b, 2, 2, &gfx_font_ui, t, -1, 0);
    CHECK(x1 == x2 && nf_inked(), "nofonts: gfx_text's NULL (the pen at %d, %d)", x1, x2);
    /* the toolkit: NULL is gui_font, whatever the slot holds (a style's mono: not gfx_font_ui) */
    gui_fonts_save(&theirs);
    gui_fonts_style(GUI_FONT_MONO, 0, 0, list);
    CHECK(gui_font->glyph == gfx_font_mono.glyph, "nofonts: the style's mono in the UI's slot: %s", gui_font->name);
    CHECK(gui_text_w(NULL, amp) == gui_text_w(gui_font, amp) && gui_text_w(NULL, amp) != gui_text_w(&gfx_font_ui, amp),
          "nofonts: gui_text_w's NULL %d (the slot's %d)", gui_text_w(NULL, amp), gui_text_w(gui_font, amp));
    CHECK(gui_text_w(NULL, NULL) == 0, "nofonts: gui_text_w of no text");
    CHECK(gui_char_w(NULL, 'W') == gui_char_w(gui_font, 'W') && gui_char_w(NULL, 0xE9) == gui_char_w(gui_font, 0xE9),
          "nofonts: gui_char_w's NULL");
    nf_two(&a, &b);
    gui_draw_text(&a, 2, 2, NULL, amp, 0);
    gui_draw_text(&b, 2, 2, gui_font, amp, 0);
    CHECK(nf_inked(), "nofonts: gui_draw_text's NULL (\"&O\" underlined)");
    nf_two(&a, &b);
    gui_text_fit(&a, 2, 2, 90, NULL, t, 0);
    gui_text_fit(&b, 2, 2, 90, gui_font, t, 0);
    CHECK(nf_inked(), "nofonts: gui_text_fit's NULL (cut with \"...\")");
    gui_fonts_load(&theirs);
    CHECK(gui_font->glyph == gfx_font_ui.glyph, "nofonts: the theme's fonts back: %s", gui_font->name);
    /* an editor given no font: its own (gui_mono), drawn as one never given a font */
    w1 = nf_editor(1, "Some text\n\tand a tab");
    w2 = nf_editor(0, "Some text\n\tand a tab");
    CHECK(w1->w == w2->w && w1->h == w2->h && !memcmp(w1->back_mem, w2->back_mem, (size_t)w1->w * w1->h * 4),
          "nofonts: an editor given no font");
    gui_close(w1);
    gui_close(w2);
    printf("rtext_test: no font files: %d checks, %d failed\n", checks - c0, fails - f0);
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

    if (argc > 1 && !strcmp(argv[1], "doc")) {         /* (the document alone) */
        doc_tests();
        printf("rtext_test (the document): %d checks, %d failed\n", checks, fails);
        return fails != 0;
    }
    if (argc > 1 && !strcmp(argv[1], "nofonts")) {     /* (no font file at all) */
        nofonts_tests();
        printf("rtext_test (no font files): %d checks, %d failed\n", checks, fails);
        return fails != 0;
    }
    if (!nofaces)
        doc_tests();

    if (nofaces) {                              /* no PDFFONTS.DAT: no face, no scaled font; styles fall back */
        CHECK(!gui_font_face(GUI_FAMILY_SERIF, 0, &len) && !len, "a face without PDFFONTS.DAT");
        CHECK(!gui_font_scaled(GUI_FAMILY_SANS, 0, 20), "a scaled font without PDFFONTS.DAT");
        gui_fonts_style(GUI_FAMILY_SERIF | GUI_FS_ITALIC, 0, 20, list);         /* (the bitmap sans, large) */
        CHECK(!strcmp(gui_font->name, gui_font_get(GUI_FONT_SANS, 2)->name), "the fallback: %s", gui_font->name);
        gui_fonts_style(GUI_FAMILY_MONO | GUI_FS_BOLD, 0, 9, list);             /* (mono, small) */
        CHECK(!strcmp(gui_font->name, gui_font_get(GUI_FONT_MONO, 0)->name), "the mono fallback: %s", gui_font->name);
        gui_fonts_apply();
        fit_tests(1);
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

    fit_tests(0);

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
