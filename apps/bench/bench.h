/* bench.h - GLOS Bench (apps/bench): the tests GLBENCH has, the runs the app keeps, and their records.
 *
 * A run is a folder of its own under the bench folder's RUNS (GLOS's folder's BENCH\RUNS): RUN.TXT, the app's
 * (when it was started, the preset, the tests asked for, the CPU then, and the job's end and exit code), and
 * RESULTS.TXT, GLBENCH's (its H, T and S lines: DOSBench's docs/glosbench.md), and GLBENCH.LOG, what GLBENCH
 * wrote to its standard output and error. benchrec.c reads them and has no toolkit in it: the host test
 * (tests/host/bench_test.c) reads the suite's fixture with it. */
#ifndef BENCH_H
#define BENCH_H
#include <stdio.h>

/* ---- the tests (DOSBench's src/core/tests.json, GLBENCH's rows but the smoke tests, in its run order) */
struct bench_def {
    const char *id, *title;
    const char *group;                  /* "game" (a scene: scored) or "feature" */
    const char *tier;                   /* the tier it is written for: base, dx6, dx7, dx9 */
    const char *metric, *unit;          /* the T line's key it is judged by, and how that is shown */
};
extern const struct bench_def bench_defs[];
extern const int bench_ndefs;
const struct bench_def *bench_def(const char *id);
const char *bench_tier_name(const char *tier);         /* "Base", "DX6", "DX7", "DX9", "Software" */

/* The four scenes, one a tier: each has a pack of its own (GCANY.PAK ...) in the bench folder. */
#define BENCH_SCENES 4
extern const char *const bench_scene[BENCH_SCENES];

/* ---- a run */
#define BENCH_TESTS 72
#define BENCH_RUNS 64
struct bench_t {                        /* a T line */
    char id[8], status[8], tier[6];
    char why[100];                      /* why= (a skip's or a failure's), as written */
    double fps, value;                  /* value: the test's metric (its fps for a scene) */
};

struct bench_run {
    char id[12];                        /* its folder's name */
    /* RUN.TXT */
    char started[20];                   /* "2026-12-10 15:30:12" */
    char preset[12], tests[200];
    char cpu[48], cpu_ref[16];
    unsigned mhz, cpu_rating;
    int ended, code;                    /* the job's end (1) and its exit code */
    int stopped;                        /* Stop was pressed (its job ended, 255) */
    /* RESULTS.TXT */
    int have_h;
    char card[48], tier[6], tier_card[6], mode[16], caps[96];
    int colour, samples, aniso;
    int have_s;
    double score;                       /* 0: none (the S line gave none) */
    int scorever;                       /* the S line's scorever (GLBENCH's scoring's version): 0 unknown */
    char s_status[16], missing[128];
    int scenes_ok, scenes_n;
    struct bench_t t[BENCH_TESTS];
    int nt;
};

/* How files are opened (gui_fopen in the app, so that the host's tests have their drives; fopen by default). */
extern void *(*bench_fopen)(const char *path, const char *mode);

void bench_clear(struct bench_run *r, const char *id);
int bench_read_info(const char *path, struct bench_run *r);    /* RUN.TXT: 0, or -1 if there is none */
int bench_read_results(const char *path, struct bench_run *r); /* RESULTS.TXT: 0, or -1 if there is none */
int bench_parse_line(const char *line, struct bench_run *r);   /* one record (H, T or S) taken in: 1 if it was one */
const struct bench_t *bench_find(const struct bench_run *r, const char *id);
const char *bench_field(const char *line, const char *key, char *out, int room);       /* key=value's value */

/* What a run came to: BENCH_OK (it ended with an S line, every test ok or skipped), or why not. */
enum { BENCH_OK, BENCH_RUNNING, BENCH_NO_START, BENCH_EXIT, BENCH_NO_RECORDS, BENCH_NO_SCORE_LINE, BENCH_TEST_FAILED,
       BENCH_ABORTED };
int bench_verdict(const struct bench_run *r, char *why, int room);
const char *bench_status_text(const struct bench_run *r, char *out, int room);  /* "Score 12345", "No score" ... */

/* A card's name as GLBENCH writes it (blanks as _) to show; a skip's why= as words ("needs DX9"). */
void bench_card_text(const char *card, char *out, int room);
void bench_why_text(const char *why, char *out, int room);
void bench_caps_text(const char *caps, char *out, int room);

/* ---- the app's own (bench.c, benchcard.c) */
struct gui_widget;
struct gfx_surface;
struct gui_viewport;
void card_draw(struct gui_widget *w, struct gfx_surface *s, const struct gui_viewport *v);
int card_height(const struct bench_run *r);
#define BENCH_CARD_W 540                /* the cards' width, in pixels */
void card_set(const struct bench_run *r);
void card_set_log(const char *text);    /* GLBENCH's last lines, shown on a failed run's card */
void cmp_draw(struct gui_widget *w, struct gfx_surface *s, const struct gui_viewport *v);
int cmp_height(const struct bench_run *a, const struct bench_run *b);
void cmp_set(const struct bench_run *a, const struct bench_run *b);
#endif
