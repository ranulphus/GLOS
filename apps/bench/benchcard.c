/* benchcard.c - GLOS Bench's pictures (apps/bench): a run's score card (the Results page) and two runs side by
 * side (the Compare page), each drawn in a canvas view as a card, a document unit a pixel (the view's zoom kept
 * at 100: bench.c takes its zoom keys). One pass lays each out: with a surface it draws, without one it measures.
 *
 *   the card       the score as GLBENCH wrote it (its S line), what ran (the preset, the screen, the card and its
 *                  tier, the CPU and its rating then); each scene's frames a second with its tier's badge (a
 *                  scene above the card's tier: "needs DX9: 0"); each feature test's rate as a bar against the
 *                  best of its unit in the run; for a run that failed, why, and GLBENCH's last lines
 *   compare        the scores, and each test of either run: a bar each, and the second against the first in
 *                  per cent */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "bench.h"

#define CARD_W BENCH_CARD_W
#define PAD 12
#define NAME_X (PAD + 40)
#define BAR_X 250
#define BAR_W 190
#define VALUE_X (BAR_X + BAR_W + 8)

/* The tiers' badges' colours, and the second run's bars (the first's: the theme's accent): of the 8-bit
   palette's cube, so that every depth draws the same picture. */
static unsigned tier_rgb(const char *tier)
{
    return !strcmp(tier, "base") ? 0x336699u : !strcmp(tier, "dx6") ? 0x339933u : !strcmp(tier, "dx7") ? 0xCC6600u
        : !strcmp(tier, "dx9") ? 0x993399u : 0x666666u;
}
#define SECOND_RGB GUI_LINK              /* (a blue in every theme, beside the accent's orange) */
#define CMP_BAR_W 150

static const struct gfx_font *small_font(void)
{
    const struct gfx_font *f = gui_font_get(GUI_FONT_SANS, 0);
    return f ? f : gui_font;
}

static const struct gfx_font *big_font(void)
{
    const struct gfx_font *f = gui_font_get(GUI_FONT_BOLD, 2);
    return f ? f : gui_bold;
}

static int row_h(void) { return gui_font->height + 5; }

/* (Each draws only with a surface: without one the layout is measured.) */
static void text(struct gfx_surface *s, int x, int y, const struct gfx_font *f, const char *t, unsigned rgb)
{
    if (s)
        gui_draw_text(s, x, y, f, t, rgb);
}

static void fit(struct gfx_surface *s, int x, int y, int w, const struct gfx_font *f, const char *t, unsigned rgb)
{
    if (s)
        gui_text_fit(s, x, y, w, f, t, rgb);
}

static void fill(struct gfx_surface *s, int x, int y, int w, int h, unsigned rgb)
{
    if (s)
        gfx_fill(s, x, y, w, h, rgb);
}

static void badge(struct gfx_surface *s, int x, int y, const char *tier)
{
    const struct gfx_font *f = small_font();
    const char *t = bench_tier_name(tier);
    int bw = 34, bh = gui_font->height;
    fill(s, x, y, bw, bh, tier_rgb(tier));
    text(s, x + (bw - gui_text_w(f, t)) / 2, y + (bh - f->height) / 2, f, t, 0xFFFFFFu);
}

static void bar(struct gfx_surface *s, int x, int y, int w, int h, double v, double max, unsigned rgb)
{
    int n = max > 0 && v > 0 ? (int)(v / max * w + 0.5) : 0;
    fill(s, x, y, w, h, GUI_FACE);
    if (n > w)
        n = w;
    if (n < 1 && v > 0)
        n = 1;
    if (n)
        fill(s, x, y, n, h, rgb);
}

static void rate_text(char *out, int room, double v, const char *unit)
{
    snprintf(out, room, v >= 1000 ? "%.0f %s" : v >= 100 ? "%.1f %s" : "%.2f %s", v, unit);
}

/* The families of feature tests, by their IDs' first three letters. */
static const struct { const char *prefix, *title; } families[] = {
    { "GF1", GUI_N("Fill rate") }, { "GF2", GUI_N("Triangles") }, { "GF3", GUI_N("Textures") },
    { "GF4", GUI_N("State changes") }, { "GF5", GUI_N("Card features") } };
#define FAMILIES ((int)(sizeof families / sizeof families[0]))

static int family_of(const char *id)
{
    int k;
    for (k = 0; k < FAMILIES; k++)
        if (!strncmp(id, families[k].prefix, 3))
            return k;
    return -1;
}

static const char *what_ran(const struct bench_run *r, char *out, int room)
{
    char why[160];
    int v = bench_verdict(r, why, sizeof why);
    if (v == BENCH_OK && r->score > 0)
        snprintf(out, room, "%.0f", r->score);
    else if (v == BENCH_OK)
        snprintf(out, room, "%s", GUI_T("No score"));
    else
        bench_status_text(r, out, room);
    return out;
}

/* ---- the score card */

static const struct bench_run *cr;      /* the run shown (bench.c's, kept while it shows) */
static char card_log[1024];             /* GLBENCH's last lines, for a run that failed */

void card_set(const struct bench_run *r) { cr = r; }
void card_set_log(const char *t) { snprintf(card_log, sizeof card_log, "%s", t ? t : ""); }

/* The best of a unit among the run's tests (its bars' scale). */
static double best_of(const struct bench_run *r, const char *unit)
{
    double m = 0;
    int i;
    for (i = 0; i < r->nt; i++) {
        const struct bench_def *d = bench_def(r->t[i].id);
        if (d && !strcmp(d->unit, unit) && !strcmp(r->t[i].status, "ok") && r->t[i].value > m)
            m = r->t[i].value;
    }
    return m;
}

/* A test's row: its tier's badge, its title, a bar and the figure (or why there is none). */
static void test_row(struct gfx_surface *s, int ox, int y, const struct bench_def *d, const struct bench_t *t,
                     double max)
{
    char v[120], w[100];
    badge(s, ox + PAD, y, d->tier);
    fit(s, ox + NAME_X, y, BAR_X - NAME_X - 6, gui_font, GUI_T(d->title), GUI_FIELD_TEXT);
    if (!t) {
        text(s, ox + BAR_X, y, gui_font, GUI_T("not run"), GUI_DIM);
        return;
    }
    if (!strcmp(t->status, "ok")) {
        bar(s, ox + BAR_X, y + 2, BAR_W, gui_font->height - 4, t->value, max, GUI_MARK);
        rate_text(v, sizeof v, t->value, d->unit);
        text(s, ox + VALUE_X, y, gui_font, v, GUI_FIELD_TEXT);
        return;
    }
    bench_why_text(t->why, w, sizeof w);
    if (!strcmp(t->status, "skip"))
        snprintf(v, sizeof v, "%s%s", w[0] ? w : GUI_T("skipped"), !strcmp(d->group, "game") ? ": 0" : "");
    else
        snprintf(v, sizeof v, "%s%s%s", GUI_T("failed"), w[0] ? ": " : "", w);
    fit(s, ox + BAR_X, y, CARD_W - BAR_X - PAD, gui_font, v, !strcmp(t->status, "skip") ? GUI_DIM : GUI_FIELD_TEXT);
}

static int card_layout(struct gfx_surface *s, int ox, int oy)
{
    const struct bench_run *r = cr;
    int y = oy + PAD, h = row_h(), i, k, verdict;
    char t[200], u[100], why[160];
    if (!r) {
        text(s, ox + PAD, y, gui_font, GUI_T("No run chosen: GLOS Bench's runs are listed above."), GUI_DIM);
        return 2 * PAD + h;
    }
    verdict = bench_verdict(r, why, sizeof why);
    text(s, ox + PAD, y + 6, gui_bold, GUI_T("GLOS Bench score"), GUI_FIELD_TEXT);
    what_ran(r, t, sizeof t);
    text(s, ox + BAR_X, y + 2, big_font(), t, verdict == BENCH_OK && r->score > 0 ? GUI_MARK : GUI_FIELD_TEXT);
    if (verdict == BENCH_OK && r->score <= 0) {         /* (why not: GLBENCH's rule, as its scorever 1 and 2 have it) */
        int tw = gui_text_w(big_font(), t) + 8;
        snprintf(u, sizeof u, GUI_T("it needs all %d scenes: %d ran"), r->scenes_n, r->scenes_ok);
        fit(s, ox + BAR_X + tw, y + 6, CARD_W - BAR_X - PAD - tw, gui_font, u, GUI_DIM);
    }
    y += 30;
    if (r->have_h)
        snprintf(t, sizeof t, GUI_T("Run %s of %s: the %s preset, %s, %d-bit colour%s"), r->id,
                 r->started[0] ? r->started : "?", r->preset[0] ? r->preset : "?", r->mode, r->colour,
                 r->samples > 1 ? GUI_T(", multisampled") : "");
    else
        snprintf(t, sizeof t, GUI_T("Run %s of %s: the %s preset"), r->id, r->started[0] ? r->started : "?",
                 r->preset[0] ? r->preset : "?");
    fit(s, ox + PAD, y, CARD_W - 2 * PAD, gui_font, t, GUI_FIELD_TEXT);
    y += h;
    bench_card_text(r->card, u, sizeof u);
    if (r->have_h)
        snprintf(t, sizeof t, GUI_T("Card: %s, feature tier %s"), u, bench_tier_name(r->tier_card[0] ? r->tier_card : r->tier));
    else
        snprintf(t, sizeof t, "%s", GUI_T("Card: not known (GLBENCH wrote no records)"));
    fit(s, ox + PAD, y, CARD_W - 2 * PAD, gui_font, t, GUI_FIELD_TEXT);
    y += h;
    if (r->cpu_rating)
        snprintf(u, sizeof u, GUI_T("CPU rating %u%s"), r->cpu_rating,
                 !strcmp(r->cpu_ref, "provisional") ? GUI_T(" (provisional)") : "");
    else
        snprintf(u, sizeof u, "%s", GUI_T("no CPU rating"));
    if (r->mhz)
        snprintf(t, sizeof t, GUI_T("Processor: %s, %u MHz, %s"), r->cpu[0] ? r->cpu : "?", r->mhz, u);
    else
        snprintf(t, sizeof t, GUI_T("Processor: %s, %s"), r->cpu[0] ? r->cpu : "?", u);
    fit(s, ox + PAD, y, CARD_W - 2 * PAD, gui_font, t, GUI_FIELD_TEXT);
    y += h + 8;
    if (verdict != BENCH_OK) {                  /* (a run that failed: why, and GLBENCH's last words) */
        const char *p = card_log;
        snprintf(t, sizeof t, "%s %s", verdict == BENCH_RUNNING ? GUI_T("Not ended:") : verdict == BENCH_ABORTED
                 ? GUI_T("Stopped:") : GUI_T("Failed:"), why);
        fit(s, ox + PAD, y, CARD_W - 2 * PAD, gui_bold, t, GUI_FIELD_TEXT);
        y += h;
        if (verdict != BENCH_RUNNING) {
            text(s, ox + PAD, y, gui_font, card_log[0] ? GUI_T("What GLBENCH said last:")
                 : GUI_T("GLBENCH said nothing (GLBENCH.LOG, in the run's folder)."), GUI_DIM);
            y += h;
        }
        while (*p) {
            const char *e = strchr(p, '\n');
            int n = e ? (int)(e - p) : (int)strlen(p);
            snprintf(t, sizeof t, "%.*s", n < (int)sizeof t - 1 ? n : (int)sizeof t - 1, p);
            fit(s, ox + PAD + 8, y, CARD_W - 2 * PAD - 8, gui_mono, t, GUI_FIELD_TEXT);
            y += h;
            p += n + (e ? 1 : 0);
        }
        y += 8;
    }
    text(s, ox + PAD, y, gui_bold, GUI_T("Game scenes, frames a second"), GUI_FIELD_TEXT);
    y += h;
    {
        double max = 0;
        for (i = 0; i < BENCH_SCENES; i++) {
            const struct bench_t *bt = bench_find(r, bench_scene[i]);
            if (bt && !strcmp(bt->status, "ok") && bt->value > max)
                max = bt->value;
        }
        for (i = 0; i < BENCH_SCENES; i++, y += h)
            test_row(s, ox, y, bench_def(bench_scene[i]), bench_find(r, bench_scene[i]), max);
    }
    for (k = 0, i = 0; i < r->nt; i++)
        k += bench_def(r->t[i].id) && !strcmp(bench_def(r->t[i].id)->group, "feature");
    if (!k)
        return y - oy + PAD;
    y += 10;
    text(s, ox + PAD, y, gui_bold, GUI_T("Feature tests, each bar against the best of its unit"), GUI_FIELD_TEXT);
    y += h;
    for (k = 0; k < FAMILIES; k++) {
        int any = 0;
        for (i = 0; i < bench_ndefs; i++) {
            const struct bench_def *d = &bench_defs[i];
            const struct bench_t *bt = bench_find(r, d->id);
            if (family_of(d->id) != k || !bt)
                continue;
            if (!any++) {
                text(s, ox + PAD, y, gui_font, GUI_T(families[k].title), GUI_DIM);
                y += h;
            }
            test_row(s, ox, y, d, bt, best_of(r, d->unit));
            y += h;
        }
    }
    return y - oy + PAD;
}

int card_height(const struct bench_run *r)
{
    const struct bench_run *keep = cr;
    int h;
    cr = r;
    h = card_layout(NULL, 0, 0);
    cr = keep;
    return h;
}

void card_draw(struct gui_widget *w, struct gfx_surface *s, const struct gui_viewport *v)
{
    (void)w;
    gfx_fill(s, v->ox, v->oy, CARD_W, card_height(cr), GUI_FIELD);
    card_layout(s, v->ox, v->oy);
}

/* ---- two runs side by side */

static const struct bench_run *ca, *cb;

void cmp_set(const struct bench_run *a, const struct bench_run *b) { ca = a, cb = b; }

static void percent(char *out, int room, double a, double b)
{
    if (a > 0 && b > 0)
        snprintf(out, room, "%+.0f%%", (b / a - 1.0) * 100.0);
    else
        snprintf(out, room, "%s", "-");
}

static double ok_value(const struct bench_t *t) { return t && !strcmp(t->status, "ok") ? t->value : 0; }

/* One run's half of a test's row: its bar and figure, or why there is none. */
static void half(struct gfx_surface *s, int x, int y, const struct bench_t *t, const char *unit, double max,
                 unsigned rgb)
{
    char v[120], w[100];
    if (ok_value(t) > 0) {
        bar(s, x, y + 3, CMP_BAR_W, gui_font->height - 7, t->value, max, rgb);
        rate_text(v, sizeof v, t->value, unit);
        text(s, x + CMP_BAR_W + 6, y, small_font(), v, GUI_FIELD_TEXT);
        return;
    }
    if (!t)
        snprintf(v, sizeof v, "%s", GUI_T("not run"));
    else {
        bench_why_text(t->why, w, sizeof w);
        snprintf(v, sizeof v, "%s", w[0] ? w : t->status);
    }
    fit(s, x, y, CARD_W - PAD - 40 - x, small_font(), v, GUI_DIM);
}

static int cmp_layout(struct gfx_surface *s, int ox, int oy)
{
    const struct bench_run *a = ca, *b = cb;
    int y = oy + PAD, h = row_h(), sub = h - 4, i, k, fam = -3;
    int apart = a && b && a->scorever && b->scorever && a->scorever != b->scorever;     /* (GLOSBench ffc810a's
                                                   scorever 2, 2026-12-13: every score changed with Canyon's fixes) */
    char t[200], u[100], p[16];
    for (k = 0; k < 2; k++) {                   /* the two runs named, each with its colour */
        const struct bench_run *r = k ? b : a;
        fill(s, ox + PAD, y + 3, 10, gui_font->height - 6, k ? SECOND_RGB : GUI_MARK);
        if (r) {
            bench_card_text(r->card, u, sizeof u);
            snprintf(t, sizeof t, GUI_T("%s: run %s, the %s preset, %s"), k ? GUI_T("Second") : GUI_T("First"), r->id,
                     r->preset[0] ? r->preset : "?", r->have_h ? u : GUI_T("card not known"));
        } else
            snprintf(t, sizeof t, "%s", k ? GUI_T("Second: none chosen") : GUI_T("First: none chosen"));
        fit(s, ox + PAD + 16, y, CARD_W - 2 * PAD - 16, gui_font, t, GUI_FIELD_TEXT);
        y += h;
    }
    text(s, ox + PAD, y, gui_font, GUI_T("At the right: the second's figure against the first's."), GUI_DIM);
    y += h + 8;
    text(s, ox + PAD, y + sub / 2, gui_bold, GUI_T("GLOS Bench score"), GUI_FIELD_TEXT);
    for (k = 0; k < 2; k++) {
        const struct bench_run *r = k ? b : a;
        fill(s, ox + BAR_X, y + k * sub + 3, 10, gui_font->height - 7, k ? SECOND_RGB : GUI_MARK);
        text(s, ox + BAR_X + 16, y + k * sub, gui_bold, r ? what_ran(r, t, sizeof t) : "-", GUI_FIELD_TEXT);
    }
    if (apart) {                                /* (GLBENCH's scoring changed between them: no figure against the
                                                   other, the scores and the game scenes' frames alike) */
        snprintf(p, sizeof p, "-");
        text(s, ox + CARD_W - PAD - gui_text_w(gui_bold, p), y + sub / 2, gui_bold, p, GUI_DIM);
        y += 2 * sub + 2;
        snprintf(t, sizeof t, GUI_T("Not comparable: one score is GLOS Bench %d's, the other GLOS Bench %d's."),
                 a->scorever, b->scorever);
        fit(s, ox + PAD, y, CARD_W - 2 * PAD, gui_font, t, GUI_DIM);
        y += h + 4;
    } else {
        percent(p, sizeof p, a ? a->score : 0, b ? b->score : 0);
        text(s, ox + CARD_W - PAD - gui_text_w(gui_bold, p), y + sub / 2, gui_bold, p, GUI_FIELD_TEXT);
        y += 2 * sub + 6;
    }
    for (i = 0; i < bench_ndefs; i++) {
        const struct bench_def *d = &bench_defs[i];
        const struct bench_t *ta = a ? bench_find(a, d->id) : NULL, *tb = b ? bench_find(b, d->id) : NULL;
        double max = ok_value(ta) > ok_value(tb) ? ok_value(ta) : ok_value(tb);
        int f = !strcmp(d->group, "game") ? -2 : family_of(d->id);
        if (!ta && !tb && f != -2)              /* (every scene listed; a feature test if either run has it) */
            continue;
        if (f != fam) {                         /* a heading for the scenes, and for each family */
            fam = f;
            y += 4;
            text(s, ox + PAD, y, gui_bold, f == -2 ? GUI_T("Game scenes, frames a second")
                 : f >= 0 ? GUI_T(families[f].title) : GUI_T("Other tests"), GUI_FIELD_TEXT);
            y += h;
        }
        badge(s, ox + PAD, y + sub / 2, d->tier);
        fit(s, ox + NAME_X, y + sub / 2, BAR_X - NAME_X - 6, gui_font, GUI_T(d->title), GUI_FIELD_TEXT);
        half(s, ox + BAR_X, y, ta, d->unit, max, GUI_MARK);
        half(s, ox + BAR_X, y + sub, tb, d->unit, max, SECOND_RGB);
        if (apart && f == -2)
            snprintf(p, sizeof p, "-");
        else
            percent(p, sizeof p, ok_value(ta), ok_value(tb));
        text(s, ox + CARD_W - PAD - gui_text_w(gui_font, p), y + sub / 2, gui_font, p,
             strcmp(p, "-") ? GUI_FIELD_TEXT : GUI_DIM);
        y += 2 * sub + 4;
    }
    return y - oy + PAD;
}

int cmp_height(const struct bench_run *a, const struct bench_run *b)
{
    const struct bench_run *ka = ca, *kb = cb;
    int h;
    ca = a, cb = b;
    h = cmp_layout(NULL, 0, 0);
    ca = ka, cb = kb;
    return h;
}

void cmp_draw(struct gui_widget *w, struct gfx_surface *s, const struct gui_viewport *v)
{
    (void)w;
    gfx_fill(s, v->ox, v->oy, CARD_W, cmp_height(ca, cb), GUI_FIELD);
    cmp_layout(s, v->ox, v->oy);
}
