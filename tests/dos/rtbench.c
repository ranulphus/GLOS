/* RTBENCH: the toolkit-parity plan's step R3 measured first (docs/v1/toolkit-parity-plan.md: "the incremental
 * layout is the part to measure first", on the 486 bench). Linked static with libgui.a, so it measures this tree's
 * toolkit on any GLOS 2.x kernel (no GUI.SHL needed). One line a measurement on stdout and in the log file:
 *
 *     RTBENCH name value unit [notes]
 *
 * A value "a/b" is best/median of the samples (time: min/median; a rate: from the min and the median time).
 *
 *   RTBENCH [nodesk]     no desktop needed: everything drawn into memory
 *       1. scaled glyphs (gui_font_scaled, Sans and Mono at 14, 18, 22 px): rasterised at first use, drawn from
 *          the cache, an 80-character line drawn and measured
 *       2. rich.c's layout of a generated ~300 KB document (Help-like blocks) at a 600 px text width: the whole
 *          (what every change pays today), per block, one paragraph alone (what an incremental layout would pay);
 *          the page drawn; "typing" without a screen (insert + whole layout + the page drawn)
 *       3. gui_rtext (R2's document) holding the same document as GRT: loaded; gui_rtext_para_of at the start,
 *          middle and end of the one-piece loaded text; the first insert after a load and steady typing (with its
 *          undo grouping and a watch) at the start, middle and end
 *       4. (R3) the incremental path, offscreen: the same gui_rtext shown in a rich view (gui_richview_set_rtext),
 *          laid out whole once; then keys typed at the start, middle and end of it, each: the insert (the document
 *          tells the view), its paragraph laid out again and what of it changed damaged (rv_settle_now: what the
 *          view does before its window is next drawn), and only the damage drawn; the layout's part, the drawing's,
 *          and the pixels drawn. And the gui_rdoc's (a character added to its last block, gui_richview_changed),
 *          the same way
 *   RTBENCH typing       needs the desktop: a window with the rich view of the same document, keys typed at its
 *                        end: insert + gui_richview_changed + gui_step (laid out, drawn, presented), ms a key; then
 *                        the same with a one-screen document. (R3) Then the view showing the gui_rtext itself:
 *                        gui_rtext_insert + gui_step (the paragraph laid out again, its damage drawn, presented) at
 *                        the end and at the start of the whole document, and in the one-screen one
 *   RTBENCH all          nodesk, then typing
 *
 *   Options: -f PATH  PDFFONTS.DAT (else beside RTBENCH.EXE, else GLOS's folder)
 *            -s KB    the document's text (300)        -n N    samples (5)
 *            -t MS    a sample's least time (200)       -k N    keys typed (50; nodesk's offscreen typing: 10)
 *            -b S     a typing pass's budget in seconds (60: stops after it, at least 5 keys; nodesk's half)
 *            -o FILE  the log (RTBENCH.TXT; "-": none)
 *
 * Timing: batches by glos_ticks() (GLOS's RTC clock, 1024 Hz shown in ms: ~1 ms steps), a batch repeated until it
 * lasts -t ms; one-shot events (a first insert) by DJGPP's uclock() (the PIT, 0.84 us). On the host: CLOCK_MONOTONIC. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <unistd.h>
#include <time.h>
#ifndef __DJGPP__
#include <malloc.h>
#endif

#include <glos/glos.h>
#include <glos/gui.h>
#include <glos/gfx.h>

void gui_fonts_start(const char *argv0);        /* (fonts.c's, linked static: the fonts without gui_init) */
unsigned gui_scaled_filled(void);               /* (scaled.c's) the glyph cache's bytes in use */
void rv_settle_now(struct gui_widget *w);       /* (rich.c's, R3) what a view does before its window is drawn: laid out
                                                   where it changed, that damaged */

static int samples = 5, min_ms = 200, keys = 50, doc_kb = 300, budget_s = 60;
static long reps_cap;                           /* (measure's batches no longer than this: 0, no limit) */
static const char *font_path;
static FILE *logf;

/* ---- PDFFONTS.DAT from -f, beside the program, or GLOS's folder (linked with --wrap=gui_open_beside) */
void *__real_gui_open_beside(const char *name);
void *__wrap_gui_open_beside(const char *name)
{
    void *f = NULL;
    int fonts = !strcasecmp(name, "PDFFONTS.DAT");
    if (fonts && font_path && (f = fopen(font_path, "rb")) != NULL)
        return f;
    if ((f = __real_gui_open_beside(name)) != NULL || !fonts)
        return f;
#ifdef __DJGPP__
    if (glos_running() && glos_home()) {
        char path[300];
        snprintf(path, sizeof path, "%s\\PDFFONTS.DAT", glos_home());
        f = fopen(path, "rb");
    }
#endif
    return f;
}

/* ---- clocks */
static int ticks_ok;
static double us_now(void)
{
#ifdef __DJGPP__
    return (double)uclock() * 1e6 / UCLOCKS_PER_SEC;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e6 + ts.tv_nsec / 1e3;
#endif
}
static double ms_now(void)
{
#ifdef __DJGPP__
    if (ticks_ok)
        return (double)glos_ticks();
#endif
    return us_now() / 1000.0;
}

static void clock_start(void)
{
#ifdef __DJGPP__
    if (glos_running() && glos_ticks()) {
        double t0 = us_now();
        unsigned a = glos_ticks();
        while (glos_ticks() == a && us_now() - t0 < 200000)
            ;
        ticks_ok = glos_ticks() != a;
    }
#endif
}

/* ---- output */
static void say(const char *fmt, ...)
{
    char line[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    printf("RTBENCH %s\n", line);
    fflush(stdout);
    if (logf) {
        fprintf(logf, "RTBENCH %s\n", line);
        fflush(logf);
    }
}

static long heap_kb(void)
{
#ifdef __DJGPP__
    static char *base;
    if (!base)
        base = sbrk(0);
    return (long)((char *)sbrk(0) - base) / 1024;
#else
    struct mallinfo2 m = mallinfo2();
    return (long)((m.uordblks + m.hblkhd) / 1024);
#endif
}

/* ---- a measurement: fn run in batches of `reps` (doubled until a batch lasts min_ms), `samples` batches; the time
   of one call, min and median, in ms */
struct res {
    double min, med, max;
    int n;
    long reps;
};

static int cmpd(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static struct res stats(double *t, int n)
{
    struct res r;
    qsort(t, (size_t)n, sizeof *t, cmpd);
    r.min = t[0], r.max = t[n - 1], r.n = n, r.reps = 1;
    r.med = n & 1 ? t[n / 2] : (t[n / 2 - 1] + t[n / 2]) / 2;
    return r;
}

static struct res measure(void (*fn)(void *), void *ctx)
{
    double t[32], el = 0, t0;
    long reps = 1, i;
    int n = samples > 32 ? 32 : samples, s;
    struct res r;
    for (;;) {                                  /* (the first batch long enough is the first sample) */
        t0 = ms_now();
        for (i = 0; i < reps; i++)
            fn(ctx);
        el = ms_now() - t0;
        if (el >= min_ms || (reps_cap && reps >= reps_cap))
            break;
        reps *= el < min_ms / 16.0 ? 8 : 2;
        if (reps_cap && reps > reps_cap)
            reps = reps_cap;
    }
    t[0] = el / reps;
    if (t[0] > 1500 && n > 3)                   /* (a slow one: three samples) */
        n = 3;
    for (s = 1; s < n; s++) {
        t0 = ms_now();
        for (i = 0; i < reps; i++)
            fn(ctx);
        t[s] = (ms_now() - t0) / reps;
    }
    r = stats(t, n);
    r.reps = reps;
    return r;
}

/* the result as a time per call (scale 1: ms, 1000: us) */
static void say_time(const char *name, struct res r, double scale, const char *unit)
{
    say("%s %.3f/%.3f %s (n=%d x %ld)", name, r.min * scale, r.med * scale, unit, r.n, r.reps);
}

/* ... as a rate: `per` things a call, a second */
static void say_rate(const char *name, struct res r, double per, const char *unit)
{
    say("%s %.0f/%.0f %s (n=%d x %ld)", name, per * 1000.0 / r.min, per * 1000.0 / r.med, unit, r.n, r.reps);
}

/* ---- the machine */
static int has_cpuid(void)
{
    unsigned a, b;
    __asm__ volatile("pushfl\n\tpushfl\n\tpopl %0\n\tmovl %0, %1\n\txorl $0x200000, %0\n\tpushl %0\n\tpopfl\n\t"
                     "pushfl\n\tpopl %0\n\tpopfl" : "=&r"(a), "=&r"(b) : : "cc");
    return ((a ^ b) & 0x200000) != 0;
}

static void cpuid(unsigned leaf, unsigned r[4])
{
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(0));
}

static void machine(void)
{
    char vendor[13] = "none", brand[49] = "";
    unsigned r[4], fam = 0, model = 0, step = 0, rating = 0;
    struct glos_version v;
    if (has_cpuid()) {
        cpuid(0, r);
        memcpy(vendor, &r[1], 4), memcpy(vendor + 4, &r[3], 4), memcpy(vendor + 8, &r[2], 4), vendor[12] = 0;
        if (r[0] >= 1) {
            cpuid(1, r);
            fam = (r[0] >> 8) & 15, model = (r[0] >> 4) & 15, step = r[0] & 15;
        }
        cpuid(0x80000000u, r);
        if (r[0] >= 0x80000004u && r[0] < 0x80000100u) {
            unsigned k;
            for (k = 0; k < 3; k++)
                cpuid(0x80000002u + k, (unsigned *)(void *)(brand + 16 * k));
            brand[48] = 0;
        }
    }
    say("cpu %s family %u model %u stepping %u%s%s", vendor, fam, model, step, brand[0] ? " " : "", brand);
    memset(&v, 0, sizeof v);
    v.size = sizeof v;
    if (glos_running() && glos_version(&v) == 0)
        say("glos api %u.%u build %s cpu_rating %u", v.major, v.minor, v.build, (rating = glos_cpu_rating(NULL)));
    else
        say("glos none");
#ifdef __DJGPP__
    say("clock batches %s; one-shots uclock (0.84 us)", ticks_ok ? "glos_ticks (RTC 1024 Hz, ~1 ms steps)"
                                                                 : "uclock (glos_ticks not moving)");
#else
    say("clock CLOCK_MONOTONIC (host)%s", ticks_ok ? "" : "");
#endif
    say("settings samples %d min_ms %d keys %d budget_s %d doc_kb %d", samples, min_ms, keys, budget_s, doc_kb);
}

/* ---- the document: Help-like blocks, made the same each run, as a gui_rdoc and as GRT for gui_rtext */
static unsigned seed;
static unsigned rnd(unsigned n)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 16) % n;
}

static const char *const words[] = {
    "the", "window", "drive", "program", "settings", "a", "of", "to", "menu", "network", "printer", "is", "and",
    "folder", "desktop", "memory", "choose", "press", "file", "shows", "in", "when", "card", "sound", "with", "each",
    "its", "font", "screen", "Enter", "list", "opens", "GLOS", "document", "page", "copy", "that", "for", "what",
    "driver", "keyboard", "mouse", "on", "from", "it", "line", "text", "size", "colour", "picture", "configuration",
    "an", "be", "or", "as", "by", "machine", "resolution", "background"
};
#define NWORDS (int)(sizeof words / sizeof words[0])

struct sbuf {
    char *p;
    long n, room;
};

static void sb_put(struct sbuf *b, const char *s, long n)
{
    if (n < 0)
        n = (long)strlen(s);
    if (b->n + n + 1 > b->room) {
        long room = (b->n + n + 1) * 2 > 4096 ? (b->n + n + 1) * 2 : 4096;
        char *p = realloc(b->p, (size_t)room);
        if (!p) {
            printf("RTBENCH no memory\n");
            exit(3);
        }
        b->p = p, b->room = room;
    }
    memcpy(b->p + b->n, s, (size_t)n);
    b->n += n;
    b->p[b->n] = 0;
}

struct gen {
    struct gui_rdoc *d;                 /* (or NULL) */
    struct sbuf grt;                    /* GRT */
    long text;                          /* the text's bytes (as gui_rtext holds them, '\n's too) */
    long blocks;
    char run[4096];                     /* the rdoc's run being gathered */
    int nrun;
    unsigned style;
    const char *link;
};

static void run_flush(struct gen *g)
{
    if (g->nrun && g->d)
        gui_rdoc_text(g->d, g->run, g->nrun, g->style, g->link);
    g->nrun = 0;
}

/* text in a style (0, GUI_RS_BOLD, _ITALIC, _CODE; link: a link) */
static void put(struct gen *g, const char *s, unsigned style, const char *link)
{
    int n = (int)strlen(s);
    if (style != g->style || link != g->link) {
        run_flush(g);
        g->style = style, g->link = link;
        sb_put(&g->grt, style & GUI_RS_BOLD ? "{b}" : style & GUI_RS_ITALIC ? "{i}" : style & GUI_RS_CODE ? "{mono}"
                        : link ? "{u c=link}" : "{}", -1);
    }
    if (g->nrun + n > (int)sizeof g->run)
        run_flush(g);
    memcpy(g->run + g->nrun, s, (size_t)n);
    g->nrun += n;
    sb_put(&g->grt, s, n);
    g->text += n;
}

static void block(struct gen *g, int kind, const char *grt_head)
{
    run_flush(g);
    if (g->d)
        gui_rdoc_block(g->d, kind, 0);
    if (g->blocks)
        g->text++;                              /* (the '\n' before it) */
    sb_put(&g->grt, grt_head, -1);
    g->style = 0, g->link = NULL;
    g->blocks++;
}

static void block_end(struct gen *g)
{
    run_flush(g);
    sb_put(&g->grt, "\n", 1);
}

/* n words in mixed styles, sentences */
static void words_in(struct gen *g, int n, int mixed)
{
    int i, left = 0, first = 0;
    unsigned style = 0;
    const char *link = NULL;
    for (i = 0; i < n; i++) {
        const char *w = words[rnd(NWORDS)];
        char cap[32];
        if (mixed && !left && rnd(10) == 0) {   /* a run of another style, 1 to 3 words */
            unsigned k = rnd(4);
            style = k == 0 ? GUI_RS_BOLD : k == 1 ? GUI_RS_ITALIC : k == 2 ? GUI_RS_CODE : 0;
            link = k == 3 ? "help:page" : NULL;
            left = 1 + (int)rnd(3);
            first = 1;
        }
        if (i)                                  /* (the space before a run's first word is plain) */
            put(g, " ", left && !first ? style : 0, left && !first ? link : NULL);
        first = 0;
        if (i == 0 || rnd(12) == 0) {
            snprintf(cap, sizeof cap, "%s", w);
            cap[0] = (char)(cap[0] >= 'a' && cap[0] <= 'z' ? cap[0] - 32 : cap[0]);
            w = cap;
        }
        put(g, w, left ? style : 0, left ? link : NULL);
        if (left && --left == 0)
            style = 0, link = NULL;
        if (i + 1 < n && rnd(11) == 0)
            put(g, rnd(3) ? "." : ",", 0, NULL);
    }
    put(g, ".", 0, NULL);
}

static void gen_doc(struct gen *g, struct gui_rdoc *d, long target, int blocks_max)
{
    long i;
    memset(g, 0, sizeof *g);
    g->d = d;
    seed = 12345;
    sb_put(&g->grt, "GRT 1\n# RTBENCH\nbase sans 13 c=field_text\n", -1);
    for (i = 0; g->text < target && (blocks_max <= 0 || g->blocks < blocks_max); i++) {
        if (i % 40 == 0) {
            block(g, GUI_RB_HEAD1, "p kind=h1 | {sans 24 b}");      /* (its words plain: no mark after it) */
            words_in(g, 3 + (int)rnd(4), 0);
            block_end(g);
        } else if (i % 8 == 0) {
            block(g, GUI_RB_HEAD2, "p kind=h2 | {sans 18 b}");
            words_in(g, 3 + (int)rnd(4), 0);
            block_end(g);
        } else if (i % 13 == 5) {
            int k, n = 3 + (int)rnd(3);
            for (k = 0; k < n; k++) {
                block(g, GUI_RB_BULLET, "p list=bullet left=20 first=-12 | ");
                words_in(g, 8 + (int)rnd(13), 1);
                block_end(g);
            }
        } else if (i % 23 == 11) {
            int k, n = 4 + (int)rnd(5);
            run_flush(g);
            if (g->d)
                gui_rdoc_block(g->d, GUI_RB_CODE, 0);
            g->blocks++;
            for (k = 0; k < n; k++) {           /* (rdoc: one block, lines by '\n'; GRT: a paragraph a line) */
                char line[96];
                int m = snprintf(line, sizeof line, "    %s = %s(%s, %u);  /* %s %s */", words[rnd(NWORDS)],
                                 words[rnd(NWORDS)], words[rnd(NWORDS)], rnd(1000), words[rnd(NWORDS)],
                                 words[rnd(NWORDS)]);
                if (g->d) {
                    if (k)
                        gui_rdoc_text(g->d, "\n", 1, 0, NULL);
                    gui_rdoc_text(g->d, line, m, 0, NULL);
                }
                sb_put(&g->grt, "p kind=code | {mono}", -1);
                sb_put(&g->grt, line, m);
                sb_put(&g->grt, "\n", 1);
                g->text += m + (g->blocks > 1 || k);
            }
        } else {
            block(g, GUI_RB_PARA, "p | ");
            words_in(g, 40 + (int)rnd(61), 1);
            block_end(g);
        }
    }
    run_flush(g);
}

/* ---- 1. scaled glyphs */
static unsigned char *spix;
static struct gfx_surface surf;
static char glyph[200][4];
static int glyph_len[200], nglyph;
static const struct gfx_font *gfont;
static char line80[96] = "The quick brown fox jumps over the lazy dog; GLOS draws text at any size: 0123";

static void draw_glyphs(void *c)
{
    int i;
    (void)c;
    for (i = 0; i < nglyph; i++)
        gfx_text(&surf, 8, 4, gfont, glyph[i], glyph_len[i], 0xFFFFFF);
}

static void draw_line(void *c)
{
    (void)c;
    gfx_text(&surf, 0, 4, gfont, line80, 80, 0xFFFFFF);
}

static volatile int sink;
static void measure_line(void *c)
{
    (void)c;
    sink += gfx_text_width(gfont, line80, 80);
}

static void sect_glyphs(void)
{
    static const int fam[2] = { GUI_FAMILY_SANS, GUI_FAMILY_MONO }, px[3] = { 14, 18, 22 };
    static const char *const fname[2] = { "sans", "mono" };
    struct gfx_fmt f8;
    int a, b, c;
    memset(&f8, 0, sizeof f8);
    f8.bpp = 8;
    spix = calloc(640, 64);
    gfx_init(&surf, spix, 640, 64, 640, &f8);
    for (c = 32, nglyph = 0; c < 256; c++) {    /* ASCII and Latin-1's printing characters, UTF-8 */
        if (c >= 127 && c < 0xA1)
            continue;
        if (c < 128)
            glyph[nglyph][0] = (char)c, glyph_len[nglyph] = 1;
        else
            glyph[nglyph][0] = (char)(0xC0 | c >> 6), glyph[nglyph][1] = (char)(0x80 | (c & 63)), glyph_len[nglyph] = 2;
        nglyph++;
    }
    while (strlen(line80) < 80)
        strcat(line80, ".");
    say("glyphs set %d (ASCII 32-126, Latin-1 A1-FF) into an 8-bit surface in memory", nglyph);
    for (a = 0; a < 2; a++)
        for (b = 0; b < 3; b++) {
            char name[48];
            double t0 = us_now(), el;
            gfont = gui_font_scaled(fam[a], 0, px[b]);
            el = us_now() - t0;
            if (!gfont) {
                say("glyphs skipped: no scaled font (PDFFONTS.DAT not found: give it with -f PATH)");
                return;
            }
            snprintf(name, sizeof name, "font_open_%s%d", fname[a], px[b]);
            say("%s %.2f ms (gui_font_scaled: the face read once a family, its tables)", name, el / 1000);
            t0 = ms_now();
            draw_glyphs(NULL);                  /* (first use: each glyph rasterised) */
            el = ms_now() - t0;
            snprintf(name, sizeof name, "glyph_cold_%s%d", fname[a], px[b]);
            say("%s %.0f glyphs/s %.3f ms/glyph (first use, %d glyphs, n=1)", name, el > 0 ? nglyph * 1000.0 / el : 0.0,
                el / nglyph, nglyph);
            snprintf(name, sizeof name, "glyph_warm_%s%d", fname[a], px[b]);
            say_rate(name, measure(draw_glyphs, NULL), nglyph, "glyphs/s");
            snprintf(name, sizeof name, "line80_draw_%s%d", fname[a], px[b]);
            say_rate(name, measure(draw_line, NULL), 1, "lines/s");
            snprintf(name, sizeof name, "line80_width_%s%d", fname[a], px[b]);
            say_rate(name, measure(measure_line, NULL), 1, "lines/s");
        }
    say("glyph_cache %u bytes in use", gui_scaled_filled());
    say("mem_heap %ld KB after glyphs", heap_kb());
}

/* ---- 2. rich.c's layout */
static struct gui_window *win;
static struct gui_widget *rv, *rv1;
static struct gui_rdoc *doc, *doc1;
static struct gen G;
static unsigned char *ppix;
static struct gfx_surface page;

/* (Laid out again unchanged: a character typed changes nothing of the work, the view before R3 laid it all out, and
   the document doesn't grow over thousands of calls. typing_offscreen_* below types for real. Since R3 a change lays
   out only its blocks: the whole is asked for as a change of width asks for it, gui_richview_tight (as it was) laying
   it all out again.) */
static void relayout_whole(void *c)
{
    (void)c;
    gui_richview_tight(rv, 0);
    gui_richview_set_pos(rv, 0);
}

static void relayout_one(void *c)
{
    (void)c;
    gui_richview_tight(rv1, 0);
    gui_richview_set_pos(rv1, 0);
}

static struct gui_widget *draw_w;
static void draw_page(void *c)
{
    (void)c;
    gfx_clip(&page, &draw_w->r);
    draw_w->cls->draw(draw_w, &page);
}

static void view_width(struct gui_widget *w)
{
    w->r.x = 0, w->r.y = 0, w->r.w = 600 + GUI_SB + 12, w->r.h = 400;  /* (rich.c: text 600 = w - bar - 2 margins) */
}

static void sect_layout(void)
{
    struct gfx_fmt f8;
    struct res r;
    double t0, t[64];
    struct gen g1;
    long kb0 = heap_kb();
    int nb;
    t0 = ms_now();
    gen_doc(&G, gui_rdoc_new(), (long)doc_kb * 1024, 0);
    say("doc made %.0f ms: ~%ld bytes of text, %d blocks, GRT %ld bytes; heap +%ld KB", ms_now() - t0, G.text,
        gui_rdoc_blocks(G.d), G.grt.n, heap_kb() - kb0);
    win = gui_window("RTBENCH", 640, 420, 0);
    rv = gui_richview(win->root);
    view_width(rv);
    gui_richview_set(rv, G.d);
    doc = G.d;
    nb = gui_rdoc_blocks(doc);
    kb0 = heap_kb();
    t0 = ms_now();
    gui_richview_set_pos(rv, 0);
    say("layout_first %.1f ms (the first layout, its arrays grown); heap +%ld KB", ms_now() - t0, heap_kb() - kb0);
    r = measure(relayout_whole, NULL);
    say_time("layout_whole", r, 1, "ms (all of it laid out: what every change cost before R3; a change of width now)");
    say("layout_per_block %.4f/%.4f ms (%d blocks)", r.min / nb, r.med / nb, nb);

    memset(&g1, 0, sizeof g1);                  /* one paragraph alone: what an incremental layout lays out */
    seed = 777;
    g1.d = doc1 = gui_rdoc_new();
    block(&g1, GUI_RB_PARA, "p | ");
    words_in(&g1, 70, 1);
    block_end(&g1);
    run_flush(&g1);
    free(g1.grt.p);
    rv1 = gui_richview(win->root);
    view_width(rv1);
    gui_richview_set(rv1, doc1);
    gui_richview_set_pos(rv1, 0);
    {
        struct res r1 = measure(relayout_one, NULL);
        say_time("relayout_one_para", r1, 1000, "us (one 70-word mixed paragraph alone: an incremental key's)");
        say("layout_whole_vs_one_para %.0fx (median)", r.med / r1.med);
    }

    memset(&f8, 0, sizeof f8);                  /* the page drawn into memory, 8 bits */
    f8.bpp = 8;
    ppix = calloc((size_t)rv->r.w, 400);
    gfx_init(&page, ppix, rv->r.w, 400, (unsigned)rv->r.w, &f8);
    gui_richview_show(rv, nb / 2);
    draw_w = rv;
    say_time("page_draw", measure(draw_page, NULL), 1, "ms (the view's 400-line page drawn, 8 bits, in memory)");

    /* typing with no screen: insert into gui_rtext is section 3's; here the view's part */
    {
        int k, nk = keys < 10 ? keys : 10;
        double start = ms_now();
        for (k = 0; k < nk; k++) {
            if (k >= 3 && ms_now() - start > budget_s * 500.0) {
                nk = k;                         /* (half the budget for it: at least 3 keys) */
                break;
            }
            t0 = ms_now();
            gui_rdoc_text(doc, k % 6 == 5 ? " " : "e", 1, 0, NULL);
            gui_richview_changed(rv);
            gui_richview_set_pos(rv, 1 << 30);
            draw_page(NULL);
            t[k] = ms_now() - t0;
        }
        r = stats(t, nk);
        say("typing_offscreen_whole %.1f/%.1f ms max %.1f (n=%d: append + changed + layout (R3: its block) + page drawn "
            "whole)", r.min, r.med, r.max, nk);
        draw_w = rv1;
        nk = keys < 10 ? keys : 10;
        for (k = 0; k < nk; k++) {
            t0 = ms_now();
            gui_rdoc_text(doc1, k % 6 == 5 ? " " : "e", 1, 0, NULL);
            gui_richview_changed(rv1);
            gui_richview_set_pos(rv1, 1 << 30);
            draw_page(NULL);
            t[k] = ms_now() - t0;
        }
        r = stats(t, nk);
        say("typing_offscreen_one_para %.2f/%.2f ms max %.2f (n=%d: the same with a one-paragraph document)", r.min,
            r.med, r.max, nk);
    }
    say("mem_heap %ld KB after layout", heap_kb());
}

/* ---- 3. gui_rtext */
static struct gui_rtext *rt;
static long rt_at, rt_k, watched;
static const char typed[] = "the quick brown fox jumps over the lazy dog ";

static void on_watch(void *ctx, long para, long gone, long made)
{
    (void)ctx, (void)para, (void)gone, (void)made;
    watched++;
}

static void para_of(void *c)
{
    sink += (int)gui_rtext_para_of(rt, *(long *)c);
}

static void type_one(void *c)
{
    (void)c;
    if (gui_rtext_insert(rt, rt_at, typed + rt_k % (sizeof typed - 1), 1, NULL) == 0)
        rt_at++;
    rt_k++;
}

static int rt_load(double *ms)
{
    char err[160];
    double t0 = ms_now();
    if (gui_rtext_load(rt, G.grt.p, G.grt.n, GUI_RT_GRT, err, sizeof err) != 0) {
        say("rtext load refused: %s", err);
        return -1;
    }
    if (ms)
        *ms = ms_now() - t0;
    return 0;
}

static void sect_rtext(void)
{
    static const char *const where[3] = { "start", "middle", "end" };
    double tl[16], t1[8], t0;
    long len, paras, at[3], kb0 = heap_kb();
    int w, k, nl = 0;
    struct res r;
    if (!G.grt.p)                               /* (section 2 not run: the document made here) */
        gen_doc(&G, NULL, (long)doc_kb * 1024, 0);
    rt = gui_rtext_new();
    gui_rtext_watch(rt, on_watch, NULL);
    if (rt_load(&tl[nl++]) != 0)
        return;
    len = gui_rtext_length(rt), paras = gui_rtext_paras(rt);
    say("rtext_load %.1f ms (GRT %ld bytes -> %ld bytes, %ld paragraphs); heap +%ld KB", tl[0], G.grt.n, len, paras,
        heap_kb() - kb0);
    at[0] = 10, at[1] = len / 2, at[2] = len - 10;
    for (w = 0; w < 3; w++) {
        char name[48];
        snprintf(name, sizeof name, "rtext_para_of_%s", where[w]);
        say_time(name, measure(para_of, &at[w]), 1000, "us (the loaded text one piece: read from its start)");
    }
    at[0] = 0, at[1] = len / 2, at[2] = len;
    for (w = 0; w < 3; w++) {                   /* the first insert after a load (the one piece split) */
        char name[48];
        for (k = 0; k < 3; k++) {
            if (rt_load(nl < 16 ? &tl[nl] : NULL) != 0)
                return;
            nl += nl < 16;
            t0 = us_now();
            gui_rtext_insert(rt, at[w], "x", 1, NULL);
            t1[k] = us_now() - t0;
        }
        r = stats(t1, 3);
        snprintf(name, sizeof name, "rtext_first_insert_%s", where[w]);
        say("%s %.0f/%.0f us (n=3, each after a fresh load; uclock)", name, r.min, r.med);
    }
    r = stats(tl, nl);
    say("rtext_load_again %.1f/%.1f ms (n=%d)", r.min, r.med, nl);
    for (w = 0; w < 3; w++) {                   /* steady typing: a character at a time, words, undo grouping */
        char name[48];
        if (rt_load(NULL) != 0)
            return;
        rt_at = at[w], rt_k = 0, watched = 0;
        reps_cap = 512;                         /* (the document grows by what is typed: bounded) */
        r = measure(type_one, NULL);
        reps_cap = 0;
        snprintf(name, sizeof name, "rtext_type_%s", where[w]);
        say("%s %.1f/%.1f us/char (n=%d x %ld; %ld typed, %ld watch calls, %d undo steps)", name, r.min * 1000,
            r.med * 1000, r.n, r.reps, rt_k, watched, gui_undo_steps(gui_rtext_undo(rt), NULL));
    }
    say("mem_heap %ld KB after rtext", heap_kb());
}

/* ---- 4. (R3) the incremental path, offscreen: a key typed, its paragraph laid out again, its damage drawn */
static double key_layout[64], key_draw[64];
static unsigned long key_px[64];

/* One key into view w (rtext: typed at *at in rt; else a character added to doc's last block): the work timed in
   two parts, the layout's (to the damage) and the drawing's (the damage alone, into the page in memory). */
static void key_offscreen(struct gui_widget *w, int k, long *at)
{
    const char *c = typed + k % (sizeof typed - 1);
    struct gfx_rect b;
    double t0;
    win->dirty.n = 0, win->dirty.rough = 0;
    t0 = us_now();
    if (at) {
        if (gui_rtext_insert(rt, *at, c, 1, NULL) == 0)
            ++*at;
    } else {
        gui_rdoc_text(doc, c, 1, 0, NULL);
        gui_richview_changed(w);
    }
    rv_settle_now(w);
    key_layout[k] = (us_now() - t0) / 1000;
    gfx_region_bounds(&win->dirty, &b);
    key_px[k] = b.w > 0 && b.h > 0 ? (unsigned long)b.w * (unsigned long)b.h : 0;
    t0 = us_now();
    if (key_px[k]) {
        gfx_clip(&page, &b);
        w->cls->draw(w, &page);
    }
    key_draw[k] = (us_now() - t0) / 1000;
}

static void say_keys(const char *name, int nk, const char *notes)
{
    struct res a = stats(key_layout, nk), b = stats(key_draw, nk), t, px;
    double tot[64], pix[64];
    int k;
    for (k = 0; k < nk; k++)
        tot[k] = key_layout[k] + key_draw[k], pix[k] = (double)key_px[k];
    t = stats(tot, nk), px = stats(pix, nk);
    say("%s %.3f/%.3f ms max %.3f (n=%d: %s; layout %.3f/%.3f, drawing %.3f/%.3f; pixels drawn %.0f/%.0f, at most %.0f)",
        name, t.min, t.med, t.max, nk, notes, a.min, a.med, b.min, b.med, px.min, px.med, px.max);
}

static void sect_incremental(void)
{
    static const char *const where[3] = { "start", "middle", "end" };
    struct gui_widget *iv;
    double t0;
    long at;
    int w, k, nk = keys < 64 ? keys : 64;
    if (!win || !page.pix) {
        say("incremental skipped: no layout section run");
        return;
    }
    if (!rt) {
        rt = gui_rtext_new();
        gui_rtext_watch(rt, on_watch, NULL);
    }
    if (rt_load(NULL) != 0)
        return;
    iv = gui_richview(win->root);
    view_width(iv);
    t0 = ms_now();
    gui_richview_set_rtext(iv, rt);
    gui_richview_set_pos(iv, 0);
    say("rtview_layout_whole %.1f ms (the gui_rtext's %ld paragraphs laid out with their formats at 600 px, once)",
        ms_now() - t0, gui_rtext_paras(rt));
    for (w = 0; w < 3; w++) {
        char name[48];
        long p = w == 0 ? 1 : w == 1 ? gui_rtext_paras(rt) / 2 : gui_rtext_paras(rt) - 1;
        at = w == 2 ? gui_rtext_length(rt) : gui_rtext_para_start(rt, p) + 2;
        gui_richview_show(iv, (int)p);
        rv_settle_now(iv);
        for (k = 0; k < nk; k++)
            key_offscreen(iv, k, &at);
        snprintf(name, sizeof name, "rtview_key_%s", where[w]);
        say_keys(name, nk, "gui_rtext_insert + its paragraph laid out again + its damage drawn");
    }
    draw_w = rv;
    gui_richview_follow(rv, 1);
    gui_richview_set_pos(rv, 1 << 30);
    rv_settle_now(rv);
    for (k = 0; k < nk; k++)
        key_offscreen(rv, k, NULL);
    say_keys("rdoc_key_end", nk, "a character added to the gui_rdoc's last block + gui_richview_changed + the damage drawn");
    gui_richview_set_rtext(iv, NULL);
    say("mem_heap %ld KB after incremental", heap_kb());
}

/* ---- 5. typing in a window on the desktop */
static void sect_typing(int argc, char **argv)
{
    struct gui_window *tw;
    struct gui_widget *v;
    struct gen gt;
    double t[256], t0, start;
    struct res r;
    long end;
    int k, nk = keys > 256 ? 256 : keys, pass;
    if (gui_init(argc, argv) != 0) {
        say("typing skipped: gui_init refused (no desktop?)");
        return;
    }
    if (!rt) {
        rt = gui_rtext_new();
        gui_rtext_watch(rt, on_watch, NULL);
    }
    tw = gui_window("RTBENCH typing", 600 + GUI_SB + 12, 400, 0);
    v = gui_richview(tw->root);
    v->grow = 1;
    for (pass = 0; pass < 2; pass++) {
        struct gui_rdoc *d = gui_rdoc_new();    /* the whole document, then one screen of the same kind of text */
        char err[160];
        gen_doc(&gt, d, pass ? 3000 : (long)doc_kb * 1024, 0);
        if (gui_rtext_load(rt, gt.grt.p, gt.grt.n, GUI_RT_GRT, err, sizeof err) != 0)
            say("rtext load refused: %s", err);
        free(gt.grt.p);
        gui_richview_set(v, d);                 /* (the view's now: the one before freed) */
        gui_richview_follow(v, 1);
        if (pass == 0)
            gui_show(tw, 1);
        t0 = ms_now();
        for (k = 0; k < 40; k++)                /* shown, laid out, drawn; GLOS's events taken */
            gui_step(k < 20 ? 0 : 10);
        say("typing_%s window %dx%d at %d bits; shown + 40 turns %.0f ms; %d blocks", pass ? "screen" : "whole", tw->w,
            tw->h, tw->back.fmt.bpp ? tw->back.fmt.bpp : tw->s.fmt.bpp, ms_now() - t0, gui_rdoc_blocks(d));
        end = gui_rtext_length(rt);
        start = ms_now();
        for (k = 0; k < nk; k++) {
            const char *c = typed + k % (sizeof typed - 1);
            if (k >= 5 && ms_now() - start > budget_s * 1000.0)
                break;                          /* (the budget: -b seconds a pass, at least 5 keys) */
            t0 = ms_now();
            gui_rtext_insert(rt, end + k, c, 1, NULL);  /* (the editor's document, R2) */
            gui_rdoc_text(d, c, 1, 0, NULL);    /* (the view's: today's rich.c) */
            gui_richview_changed(v);
            gui_step(0);                        /* laid out, drawn, presented; an event looked for */
            t[k] = ms_now() - t0;
        }
        r = stats(t, k);
        say("%s %.1f/%.1f ms max %.1f (n=%d: rtext insert + rdoc append + changed + gui_step: layout, draw, present)",
            pass ? "typing_screen_doc" : "typing_whole_doc", r.min, r.med, r.max, k);
    }
    for (pass = 0; pass < 3; pass++) {          /* (R3) the view showing the gui_rtext: typed into it alone */
        static const char *const names[3] = { "typing_rtext_whole_end", "typing_rtext_whole_start", "typing_rtext_screen" };
        char err[160];
        long at;
        gen_doc(&gt, NULL, pass == 2 ? 3000 : (long)doc_kb * 1024, 0);
        if (gui_rtext_load(rt, gt.grt.p, gt.grt.n, GUI_RT_GRT, err, sizeof err) != 0)
            say("rtext load refused: %s", err);
        free(gt.grt.p);
        t0 = ms_now();
        gui_richview_set_rtext(v, rt);
        gui_richview_follow(v, pass != 1);
        gui_richview_set_pos(v, pass == 1 ? 0 : 1 << 30);
        for (k = 0; k < 40; k++)
            gui_step(k < 20 ? 0 : 10);
        say("%s window: shown + 40 turns %.0f ms; %ld paragraphs", names[pass], ms_now() - t0, gui_rtext_paras(rt));
        at = pass == 1 ? gui_rtext_para_start(rt, 1) + 2 : gui_rtext_length(rt);
        start = ms_now();
        for (k = 0; k < nk; k++) {
            const char *c = typed + k % (sizeof typed - 1);
            if (k >= 5 && ms_now() - start > budget_s * 1000.0)
                break;
            t0 = ms_now();
            if (gui_rtext_insert(rt, at, c, 1, NULL) == 0)
                at++;
            gui_step(0);                        /* its paragraph laid out again, its damage drawn, presented */
            t[k] = ms_now() - t0;
        }
        r = stats(t, k);
        say("%s %.2f/%.2f ms max %.2f (n=%d: gui_rtext_insert + gui_step: the paragraph laid out, its damage drawn, "
            "presented)", names[pass], r.min, r.med, r.max, k);
    }
    gui_richview_set_rtext(v, NULL);
    say("mem_heap %ld KB after typing", heap_kb());
    gui_close(tw);
}

int main(int argc, char **argv)
{
    const char *what = "nodesk", *logname = "RTBENCH.TXT";
    int i;
    double t0;
    heap_kb();
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-f") && i + 1 < argc)
            font_path = argv[++i];
        else if (!strcmp(argv[i], "-s") && i + 1 < argc)
            doc_kb = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-n") && i + 1 < argc)
            samples = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-t") && i + 1 < argc)
            min_ms = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-k") && i + 1 < argc)
            keys = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-b") && i + 1 < argc)
            budget_s = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-o") && i + 1 < argc)
            logname = argv[++i];
        else if (argv[i][0] != '-')
            what = argv[i];
        else {
            printf("usage: RTBENCH [nodesk|typing|all] [-f PDFFONTS.DAT] [-s KB] [-n samples] [-t ms] [-k keys] "
                   "[-b s] [-o log|-]\n");
            return 2;
        }
    }
    samples = samples < 1 ? 1 : samples > 32 ? 32 : samples;
    min_ms = min_ms < 10 ? 10 : min_ms;
    keys = keys < 1 ? 1 : keys;
    budget_s = budget_s < 1 ? 1 : budget_s;
    doc_kb = doc_kb < 4 ? 4 : doc_kb > 4096 ? 4096 : doc_kb;
    if (strcmp(logname, "-"))
        logf = fopen(logname, "a");
    clock_start();
    say("start %s", what);
    machine();
    t0 = ms_now();
    if (!strcmp(what, "nodesk") || !strcmp(what, "all")) {
        gui_fonts_start(argv[0]);               /* (no gui_init: no app, no desktop needed) */
        sect_glyphs();
        sect_layout();
        sect_rtext();
        sect_incremental();
    }
    if (!strcmp(what, "typing") || !strcmp(what, "all"))
        sect_typing(argc, argv);
    say("done %.1f s; mem_heap %ld KB", (ms_now() - t0) / 1000, heap_kb());
    say("end");                                 /* (a fixed last line: the host script's `said RTBENCH end`) */
    if (logf)
        fclose(logf);
    return 0;
}
