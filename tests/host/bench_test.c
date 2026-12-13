/* bench_test.c - GLOS Bench's records (apps/bench/benchrec.c) on the host: the GUI suite's fixture's two runs read
 * (tests/gui/drives/C/GLOS/BENCH/RUNS: a DX9 card's with every scene and a score; a DX6 card's, its DX7 and DX9
 * scenes skipped, so no score), GLBENCH's records as they come (keys matched whole, a second mode's left out), and
 * what a run came to: the verdict BENCH -quit's exit code is (0 only for BENCH_OK). Run from the repository's root. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../apps/bench/bench.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("bench_test: line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define FIX "tests/gui/drives/C/GLOS/BENCH/RUNS/"

static void read_run(struct bench_run *r, const char *id)
{
    char p[160];
    bench_clear(r, id);
    snprintf(p, sizeof p, FIX "%s/RUN.TXT", id);
    CHECK(bench_read_info(p, r) == 0);
    snprintf(p, sizeof p, FIX "%s/RESULTS.TXT", id);
    CHECK(bench_read_results(p, r) == 0);
}

static int verdict(const struct bench_run *r)
{
    char why[160];
    return bench_verdict(r, why, sizeof why);
}

static void line(struct bench_run *r, const char *l) { CHECK(bench_parse_line(l, r) == 1); }

int main(void)
{
    static struct bench_run r;
    const struct bench_t *t;
    char s[200];

    /* the DX9 card's run: every scene, the S line's score */
    read_run(&r, "26120901");
    CHECK(!strcmp(r.started, "2026-12-09 14:05:31") && !strcmp(r.preset, "default") && r.ended && r.code == 0);
    CHECK(r.mhz == 2211 && r.cpu_rating == 41 && !strcmp(r.cpu_ref, "provisional"));
    CHECK(r.have_h && !strcmp(r.card, "GeForce_7600_GT_rev161_256MB") && !strcmp(r.tier, "dx9")
          && !strcmp(r.tier_card, "dx9") && !strcmp(r.mode, "640x480") && r.colour == 16 && r.samples == 0);
    CHECK(r.have_s && fabs(r.score - 15139) < 0.5 && r.scenes_ok == 4 && r.scenes_n == 4 && !strcmp(r.s_status, "ok"));
    CHECK(r.nt == 16);
    CHECK((t = bench_find(&r, "GFORS")) != NULL && !strcmp(t->status, "ok") && fabs(t->value - 38.92) < 0.005
          && !strcmp(t->tier, "dx9"));
    CHECK((t = bench_find(&r, "GF1FLT")) != NULL && fabs(t->value - 1702.4) < 0.005);   /* (its metric, mpix_s) */
    CHECK((t = bench_find(&r, "GF5OCC")) != NULL && fabs(t->value - 412.8) < 0.005);    /* (kquery_s) */
    CHECK(verdict(&r) == BENCH_OK && !strcmp(bench_status_text(&r, s, sizeof s), "15139"));
    bench_card_text(r.card, s, sizeof s);
    CHECK(!strcmp(s, "GeForce 7600 GT rev161 256MB"));

    /* the DX6 card's: its DX7 and DX9 scenes skipped, no score (GLBENCH's rule) but a run that ended well */
    read_run(&r, "26120902");
    CHECK(r.have_s && r.score == 0 && r.scenes_ok == 2 && r.scenes_n == 4 && !strcmp(r.s_status, "incomplete")
          && !strcmp(r.missing, "GHARB:skip,GFORS:skip"));
    CHECK((t = bench_find(&r, "GHARB")) != NULL && !strcmp(t->status, "skip")
          && !strcmp(t->why, "needs_dx7:GL_ARB_texture_env_dot3,GL_ARB_texture_cube_map"));
    bench_why_text(t->why, s, sizeof s);
    CHECK(!strcmp(s, "needs DX7"));
    CHECK(verdict(&r) == BENCH_OK && !strcmp(bench_status_text(&r, s, sizeof s), "No score (2 of 4 scenes)"));
    bench_caps_text(r.caps, s, sizeof s);
    CHECK(!strcmp(s, "2 texture units, vertex buffers, S3TC"));

    /* records as they come: keys whole (tier and tier_card, score and scorever), a second mode's left out */
    bench_clear(&r, "x");
    r.ended = 1, r.code = 0;
    line(&r, "H run=1 prog=GLBENCH tag=B card=Software_renderer mode=320x240 tier_card=dx9 tier=sw colour=16 "
             "caps=mt8,vbo,af16");
    line(&r, "T run=1 prog=GLBENCH tag=B mode=320x240 test=GCANY group=game status=ok fps=12.50 tier=base");
    line(&r, "S run=1 prog=GLBENCH tag=B mode=320x240 scorever=1 status=incomplete scenes=1/4 GCANY=12.50");
    line(&r, "H run=1 prog=GLBENCH tag=B card=Software_renderer mode=640x480 tier=sw");
    line(&r, "T run=1 prog=GLBENCH tag=B mode=640x480 test=GTOWN group=game status=fail fps=0.00 tier=dx6");
    CHECK(!bench_parse_line("T run=1 prog=BENCHGL tag=G mode=320x240 test=G1ARNA status=ok", &r));
    CHECK(!bench_parse_line("GB-WARN nothing of ours", &r));
    CHECK(!strcmp(r.tier, "sw") && !strcmp(r.tier_card, "dx9") && !strcmp(r.mode, "320x240") && r.nt == 1
          && r.score == 0 && r.scenes_ok == 1 && r.scorever == 1);
    bench_caps_text(r.caps, s, sizeof s);
    CHECK(!strcmp(s, "8 texture units, vertex buffers, 16x anisotropic"));
    CHECK(verdict(&r) == BENCH_OK);

    /* what a run came to: -quit's 0 only for BENCH_OK */
    r.ended = 0;
    CHECK(verdict(&r) == BENCH_RUNNING);
    r.ended = 1, r.code = 126;
    CHECK(verdict(&r) == BENCH_NO_START);
    r.code = 3;
    CHECK(verdict(&r) == BENCH_EXIT && !strcmp(bench_status_text(&r, s, sizeof s), "Failed"));
    r.code = 255, r.stopped = 1;                        /* (Stop pressed: its job ended) */
    CHECK(verdict(&r) == BENCH_ABORTED && !strcmp(bench_status_text(&r, s, sizeof s), "Stopped"));
    r.stopped = 0;
    r.code = 0;
    line(&r, "T run=1 prog=GLBENCH tag=B mode=320x240 test=GHARB group=game status=fail fps=0.00 tier=dx7 "
             "why=no_GHARB.PAK");
    CHECK(verdict(&r) == BENCH_TEST_FAILED);
    bench_why_text("no_GHARB.PAK", s, sizeof s);
    CHECK(!strcmp(s, "no GHARB.PAK"));
    bench_why_text("needs_GL_EXT_texture_filter_anisotropic", s, sizeof s);
    CHECK(!strcmp(s, "needs GL_EXT_texture_filter_anisotropic"));
    bench_why_text("needs_samples:asked_4_got_0", s, sizeof s);
    CHECK(!strcmp(s, "needs samples (asked 4, got 0)"));
    bench_clear(&r, "y");
    r.ended = 1, r.code = 0;
    line(&r, "H run=2 prog=GLBENCH tag=B card=x mode=640x480 tier=dx6");
    line(&r, "T run=2 prog=GLBENCH tag=B mode=640x480 test=GF1FLT group=feature status=ok fps=40.00 mpix_s=99.50 "
             "tier=base");
    CHECK(verdict(&r) == BENCH_NO_SCORE_LINE);         /* (feature tests alone: no S line) */
    line(&r, "S run=2 prog=GLBENCH tag=B mode=640x480 scorever=1 status=aborted scenes=0/4 missing=GCANY:notrun");
    CHECK(verdict(&r) == BENCH_ABORTED && !strcmp(bench_status_text(&r, s, sizeof s), "Stopped"));
    bench_clear(&r, "z");
    r.ended = 1, r.code = 0;
    CHECK(verdict(&r) == BENCH_NO_RECORDS);

    /* the table: GLBENCH's scored scenes and its feature tests, by their tiers */
    CHECK(bench_ndefs == 55 && bench_def("GCANY") && !strcmp(bench_def("GFORS")->tier, "dx9")
          && !strcmp(bench_def("GF5OCC")->metric, "kquery_s") && !bench_def("GB0SMK"));
    printf("bench_test: %d failures\n", fails);
    return fails != 0;
}
