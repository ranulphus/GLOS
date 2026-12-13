/* BENCH: GLOS Bench (the owner's plan of 2026-12-09, its step G6): the 3DMark-like front end of GLBENCH.EXE,
 * DOSBench's benchmark for DOS-GL (its docs/glosbench.md). Four pages:
 *
 *   Run        a preset (Default: 640x480, 16-bit; High: 1024x768, 32-bit, 4x MSAA, 16x anisotropic; Smoke: one
 *              scene for a few frames, a check that it all works), the tests (the four scenes, each written for a
 *              feature tier; the feature tests by family) with what each needs (a scene whose pack isn't in the
 *              bench folder greyed, with what to copy there), Start and Stop, and what each test came to
 *   Results    the runs, newest first (when, the preset, the card, the score), and the chosen one's score card
 *   System     the card and its feature tier (the last run's), the CPU, its clock and rating, GLOS, where runs run
 *   Compare    two runs side by side, test by test
 *
 * A run is one job: GLBENCH.EXE from GLOS's folder as an exclusive session (GLOS_RUN_EXCLUSIVE: the system VM's,
 * where write-combining and AGP are), full-screen (DGL_FULLSCREEN=1, SDL_VIDEO_DRIVER=vesa), in the bench folder (where GLBENCH finds the
 * scenes' packs), its records in the run's own folder, BENCH\RUNS\<run> (benchrec.c, bench.h): GLBENCH's
 * RESULTS.TXT, what it wrote to its output (GLBENCH.LOG), and the app's RUN.TXT. A run's name is the day it was
 * started and a count (26121001: the first of 2026-12-10), as DOS names a folder. GLOS's apps wait while the
 * session has the PC: the app reads what the run came to when it has ended (and, should it be given time while
 * the run goes on, as it goes).
 *
 * The score is GLBENCH's own (its S line, with its scorever): the app shows it and makes none of its own; Compare
 * shows no difference between two runs of different scorevers (GLOSBench ffc810a's scorever 2, 2026-12-13).
 *
 *   BENCH [-dir FOLDER] [-run default|high|smoke [-quit]]
 *
 * -dir: another bench folder (the suite's fixture: its runs and packs; GLBENCH.EXE from the folder above it).
 * -run: a run started at once with that preset's tests. -quit: the app ends when the run has: 0 if it ended with a
 * score line and every test ok or skipped, 1 if not, 2 if it couldn't be started.
 *
 * "BENCH ..." lines on stdout (the suite's). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/glos.h>
#include <glos/gui.h>

#include "bench.h"

#define CARD_W BENCH_CARD_W

enum { P_DEFAULT, P_HIGH, P_SMOKE, PRESETS };
static const char *const preset_id[PRESETS] = { "default", "high", "smoke" };
static const char *const preset_label[PRESETS] = { GUI_N("&Default"), GUI_N("&High"), GUI_N("S&moke") };
static const char *const preset_says[PRESETS] = { GUI_N("640x480, 16-bit colour"),
    GUI_N("1024x768, 32-bit, 4x MSAA, 16x anisotropic"), GUI_N("Canyon for 5 frames: a quick check") };
#define SMOKE_TESTS "GCANY"
#define SMOKE_FRAMES "5"

/* The Run page's rows: the four scenes, then the feature tests' families. */
static const struct { const char *id, *label, *tiers, *needs; } rows[] = {
    { "GCANY", GUI_N("Canyon (GCANY)"), "Base", GUI_N("a scene for any card: one texture unit") },
    { "GTOWN", GUI_N("Toy Town (GTOWN)"), "DX6", GUI_N("two texture units (one draws it in two passes)") },
    { "GHARB", GUI_N("Harbour (GHARB)"), "DX7", GUI_N("dot3, and cube maps or the card's own transform") },
    { "GFORS", GUI_N("Forest (GFORS)"), "DX9", GUI_N("vertex and fragment programs, render targets") },
    { "GF1", GUI_N("Fill rate"), "Base, DX6", GUI_N("pixels a second: plain, textured, blended, fogged") },
    { "GF2", GUI_N("Triangles"), "Base, DX7", GUI_N("triangles a second, small to large, sent every way") },
    { "GF3", GUI_N("Textures"), "Base", GUI_N("texels uploaded a second, and working sets") },
    { "GF4", GUI_N("State changes"), "Base", GUI_N("a draw, a texture or a blend change a triangle") },
    { "GF5", GUI_N("Card features"), "Base to DX9", GUI_N("S3TC, filtering, bump maps, programs, MSAA") } };
#define ROWS ((int)(sizeof rows / sizeof rows[0]))

static struct gui_window *win;
static struct gui_widget *tabs, *status;
static struct gui_widget *preset[PRESETS], *preset_note, *check[ROWS], *needs[ROWS], *b_start, *b_stop, *progress,
    *run_line, *run_list;
static struct gui_widget *hist, *card_view;
static struct gui_widget *sysval[8];
static struct gui_widget *cmp_a, *cmp_b, *cmp_view;

static char bench_dir[100], glos_dir[100];
static struct bench_run *runs;          /* newest first */
static int nruns, shown = -1, cmp_i[2] = { -1, -1 };
static int packs[ROWS];                 /* (scenes) its pack is there */
static int have_glbench;
static glos_handle job;
static char job_run[12], job_tests[200];
static int quit_after, quit_code;
static struct bench_run live;           /* the run under way, as far as its records go */

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap;
    printf("BENCH ");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

static int exists(const char *path)
{
    struct gui_dirent e;
    return gui_stat(path, &e) == 0;
}

/* ---- the runs */

static int newest_first(const void *x, const void *y)
{
    const struct bench_run *a = x, *b = y;
    int c = strcmp(b->started, a->started);
    return c ? c : strcmp(b->id, a->id);
}

static void read_run(const char *id, struct bench_run *r)
{
    char p[160];
    bench_clear(r, id);
    snprintf(p, sizeof p, "%s\\RUNS\\%s\\RUN.TXT", bench_dir, id);
    bench_read_info(p, r);
    snprintf(p, sizeof p, "%s\\RUNS\\%s\\RESULTS.TXT", bench_dir, id);
    bench_read_results(p, r);
}

/* GLBENCH.LOG's last lines (at most 8), for a run that failed. */
static void read_log(const char *id, char *out, int room)
{
    char p[160], line[200], last[8][120];
    int n = 0, i, k = 0;
    FILE *f;
    snprintf(p, sizeof p, "%s\\RUNS\\%s\\GLBENCH.LOG", bench_dir, id);
    out[0] = 0;
    if (!(f = (FILE *)gui_fopen(p, "r")))
        return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0])
            snprintf(last[n++ % 8], sizeof last[0], "%s", line);
    }
    fclose(f);
    for (i = n > 8 ? n - 8 : 0; i < n; i++) {
        int w = snprintf(out + k, (size_t)(room - k), "%s\n", last[i % 8]);
        if (w < 0 || w >= room - k)
            break;
        k += w;
    }
}

static void load_runs(void)
{
    struct gui_dirent *e = NULL;
    char p[120];
    int n, i;
    snprintf(p, sizeof p, "%s\\RUNS", bench_dir);
    nruns = 0;
    n = gui_dir_read(p, &e);
    for (i = 0; i < n; i++) {
        struct bench_run *r = &runs[nruns < BENCH_RUNS ? nruns : BENCH_RUNS];
        if (!e[i].dir || strlen(e[i].name) >= sizeof r->id)
            continue;
        read_run(e[i].name, r);
        if (!r->started[0] && !r->have_h)       /* (a folder of something else's) */
            continue;
        if (nruns < BENCH_RUNS)
            nruns++;
        else {                                  /* (more than are kept: the oldest goes) */
            qsort(runs, BENCH_RUNS + 1, sizeof *runs, newest_first);
        }
    }
    free(e);
    qsort(runs, (size_t)nruns, sizeof *runs, newest_first);
}

static int run_index(const char *id)
{
    int i;
    for (i = 0; i < nruns; i++)
        if (!strcmp(runs[i].id, id))
            return i;
    return -1;
}

/* A run's date and time as the region writes them. */
static void when_text(const struct bench_run *r, char *out, int room)
{
    int y, m, d, hh, mm;
    char date[24];
    if (sscanf(r->started, "%d-%d-%d %d:%d", &y, &m, &d, &hh, &mm) != 5) {
        snprintf(out, room, "%s", r->id);
        return;
    }
    if (gui_date_text(y * 10000 + m * 100 + d, date, sizeof date) <= 0)
        snprintf(date, sizeof date, "%04d-%02d-%02d", y, m, d);
    snprintf(out, room, "%s %02d:%02d", date, hh, mm);
}

static const char *preset_name(const char *id)
{
    return !strcmp(id, "default") ? GUI_T("Default") : !strcmp(id, "high") ? GUI_T("High") : !strcmp(id, "smoke")
        ? GUI_T("Smoke") : id;
}

static void show_card(int i);
static void fill_compare(void);

static void fill_history(void)
{
    static char cells[BENCH_RUNS][3][64];
    int i;
    gui_list_clear(hist);
    for (i = 0; i < nruns; i++) {
        const char *c[4];
        char score[64];
        when_text(&runs[i], cells[i][0], sizeof cells[i][0]);
        bench_card_text(runs[i].card, cells[i][1], sizeof cells[i][1]);
        bench_status_text(&runs[i], score, sizeof score);
        snprintf(cells[i][2], sizeof cells[i][2], "%s", score);
        c[0] = cells[i][0], c[1] = preset_name(runs[i].preset), c[2] = runs[i].have_h ? cells[i][1] : "-";
        c[3] = cells[i][2];
        gui_list_add(hist, c, NULL, NULL);
    }
}

/* ---- the System page */

static const char *tier_says(const char *tier)
{
    return !strcmp(tier, "base") ? GUI_T("Base (DX5): one texture unit") : !strcmp(tier, "dx6")
        ? GUI_T("DX6: two or more texture units") : !strcmp(tier, "dx7")
        ? GUI_T("DX7: dot3 bump maps, and cube maps or the card's own transform") : !strcmp(tier, "dx9")
        ? GUI_T("DX9: vertex and fragment programs, render targets") : !strcmp(tier, "sw")
        ? GUI_T("Software: DOS-GL draws with the processor alone") : GUI_T("not known");
}

static void fill_system(void)
{
    struct glos_sys_system y;
    struct glos_version v;
    const struct bench_run *r = NULL;
    unsigned n = 0, c = 0, rating, when = 0;
    char t[160], u[100];
    int i;
    for (i = 0; i < nruns && !r; i++)           /* (the newest run that says what the card is) */
        if (runs[i].have_h)
            r = &runs[i];
    memset(&y, 0, sizeof y);
    if (glos_sys_stat(GLOS_STAT_SYSTEM, &y, sizeof y, &n, &c) != 0)
        memset(&y, 0, sizeof y);
    if (r) {
        bench_card_text(r->card, u, sizeof u);
        snprintf(t, sizeof t, GUI_T("%s (run %s)"), u, r->id);
    } else
        snprintf(t, sizeof t, GUI_T("%s (no run yet: its tier is found by a run)"), y.card[0] ? y.card : "?");
    gui_set_text(sysval[0], t);
    gui_set_text(sysval[1], r ? tier_says(r->tier_card[0] ? r->tier_card : r->tier) : GUI_T("not known yet"));
    if (r)
        bench_caps_text(r->caps, t, sizeof t);
    gui_set_text(sysval[2], r ? t : "-");
    gui_set_text(sysval[3], y.cpu_name[0] ? y.cpu_name : GUI_T("not known"));
    if (y.cpu_mhz)
        snprintf(t, sizeof t, GUI_T("%u MHz"), y.cpu_mhz);
    gui_set_text(sysval[4], y.cpu_mhz ? t : GUI_T("not known (no time stamp counter)"));
    rating = glos_cpu_rating(&when);
    if (rating)
        snprintf(t, sizeof t, GUI_T("%u (100 is the reference PC%s)"), rating,
                 !strcmp(y.cpu_rating_ref, "provisional") ? GUI_T("; the reference is provisional") : "");
    else
        snprintf(t, sizeof t, "%s", GUI_T("not measured yet (GLOS measures it when it first starts)"));
    gui_set_text(sysval[5], t);
    memset(&v, 0, sizeof v);
    v.size = sizeof v;
    if (glos_version(&v) == 0)
        snprintf(t, sizeof t, GUI_T("API %u.%u, build %s"), v.major, v.minor, v.build);
    else
        snprintf(t, sizeof t, "?");
    gui_set_text(sysval[6], t);
    if (y.machine)
        snprintf(t, sizeof t, GUI_T("this app in machine %u; the runs in the system VM, the PC theirs alone"), y.machine);
    else
        snprintf(t, sizeof t, "%s", GUI_T("the system VM: the whole PC the run's while it runs"));
    gui_set_text(sysval[7], t);
}

/* ---- the Run page */

static void find_packs(void)
{
    char p[160];
    int i;
    for (i = 0; i < ROWS; i++) {
        packs[i] = 1;
        if (i < BENCH_SCENES) {
            snprintf(p, sizeof p, "%s\\%s.PAK", bench_dir, rows[i].id);
            packs[i] = exists(p);
        }
    }
    snprintf(p, sizeof p, "%s\\GLBENCH.EXE", glos_dir);
    have_glbench = exists(p);
}

static int family_count(const char *prefix)
{
    int i, n = 0;
    for (i = 0; i < bench_ndefs; i++)
        n += !strncmp(bench_defs[i].id, prefix, 3);
    return n;
}

/* The tests a run of the preset asks for, as GLBENCH's --tests (IDs and three-letter prefixes). */
static void tests_of(int p, char *out, int room)
{
    int i, n = 0;
    out[0] = 0;
    if (p == P_SMOKE) {
        snprintf(out, room, "%s", SMOKE_TESTS);
        return;
    }
    for (i = 0; i < ROWS && n < room - 1; i++)
        if (packs[i] && gui_checked(check[i]))
            n += snprintf(out + n, (size_t)(room - n), "%s%s", n ? "," : "", rows[i].id);
}

static int chosen_preset(void)
{
    int i;
    for (i = 0; i < PRESETS; i++)
        if (gui_checked(preset[i]))
            return i;
    return P_DEFAULT;
}

static void buttons(void)
{
    int i, smoke = chosen_preset() == P_SMOKE;
    gui_enable(b_start, !job && have_glbench);
    gui_enable(b_stop, job != 0);
    for (i = 0; i < PRESETS; i++)
        gui_enable(preset[i], !job);
    for (i = 0; i < ROWS; i++)
        gui_enable(check[i], !job && !smoke && packs[i]);
}

/* Whether --tests's list (IDs and three-letter prefixes) has a test. */
static int asked(const char *tests, const char *id)
{
    const char *p = tests;
    while (*p) {
        size_t n = strcspn(p, ",");
        if (n && n <= strlen(id) && !strncmp(p, id, n) && (n == 3 || n == strlen(id)))
            return 1;
        p += n + (p[n] == ',');
    }
    return 0;
}

/* The Run page's list: each test the run asks for, and what it came to (as far as the records go). */
static void fill_run_list(const struct bench_run *r, const char *tests)
{
    static char cells[BENCH_TESTS][2][100];
    int i, n = 0;
    gui_list_clear(run_list);
    for (i = 0; i < bench_ndefs && n < BENCH_TESTS; i++) {
        const struct bench_def *d = &bench_defs[i];
        const struct bench_t *t = r ? bench_find(r, d->id) : NULL;
        const char *c[3];
        if (!asked(tests, d->id) && !t)
            continue;
        snprintf(cells[n][0], sizeof cells[n][0], "%s (%s)", GUI_T(d->title), d->id);
        if (!t)
            snprintf(cells[n][1], sizeof cells[n][1], "%s", job ? GUI_T("waiting") : GUI_T("not run"));
        else if (!strcmp(t->status, "ok")) {
            char v[40];
            snprintf(v, sizeof v, t->value >= 100 ? "%.1f" : "%.2f", t->value);
            snprintf(cells[n][1], sizeof cells[n][1], "%s %s", v, d->unit);
        } else {
            char w[100];
            bench_why_text(t->why, w, sizeof w);
            snprintf(cells[n][1], sizeof cells[n][1], "%s%s%s", !strcmp(t->status, "skip") ? GUI_T("skipped")
                     : GUI_T("failed"), w[0] ? ": " : "", w);
        }
        c[0] = cells[n][0], c[1] = bench_tier_name(d->tier), c[2] = cells[n][1];
        gui_list_add(run_list, c, NULL, NULL);
        n++;
    }
}

/* What the Run page says of the last run (or the one under way). */
static void run_summary(const struct bench_run *r)
{
    char t[200], why[160], s[64];
    int v;
    if (!r) {
        gui_set_text(run_line, GUI_T("No run yet. Choose the tests and press Start."));
        fill_run_list(NULL, "");
        return;
    }
    v = bench_verdict(r, why, sizeof why);
    bench_status_text(r, s, sizeof s);
    if (v == BENCH_OK && r->score > 0)
        snprintf(t, sizeof t, GUI_T("The last run, %s: score %s (its score card on the Results page)."), r->id, s);
    else if (v == BENCH_OK)
        snprintf(t, sizeof t, GUI_T("The last run, %s: no score (%d of %d scenes ran); see Results."), r->id,
                 r->scenes_ok, r->scenes_n);
    else
        snprintf(t, sizeof t, GUI_T("The last run, %s: %s %s"), r->id, s, why);
    gui_set_text(run_line, t);
    fill_run_list(r, r->tests);
}

static void ymd_now(int *y, int *mo, int *d, int *h, int *mi, int *sec)
{
    struct glos_time t;
    long z, s;
    unsigned doe, yoe, doy, mp;
    long era;
    memset(&t, 0, sizeof t);
    t.size = sizeof t;
    glos_time(&t);
    s = (long)t.utc + t.offset;
    z = s / 86400, s %= 86400;
    if (s < 0)
        s += 86400, z--;
    *h = (int)(s / 3600), *mi = (int)(s / 60 % 60), *sec = (int)(s % 60);
    z += 719468;                                /* (days to the civil calendar: H. Hinnant's) */
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = (unsigned)(z - era * 146097);
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *mo = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yoe + era * 400 + (*mo <= 2));
}

/* A run of preset p started: its folder and RUN.TXT, then GLBENCH's job. 0, or -1 (said why). */
static int start(int p)
{
    struct glos_job_run q;
    struct glos_sys_system y;
    static char cmd[512], dir[100], out[100], log[100];
    /* (DOS-GL full-screen; and SDL's own driver for the screen, not its GLOS one: that one makes the program an app,
       which an exclusive session refuses, and gives up: "GLOS: the program can't be a GLOS app here") */
    static const char env[] = "DGL_FULLSCREEN=1\0SDL_VIDEO_DRIVER=vesa\0";
    char tests[200], p2[160];
    int yy, mo, d, h, mi, sec, k;
    unsigned n = 0, c = 0, when = 0;
    FILE *f;
    if (job)
        return -1;
    find_packs();
    if (!have_glbench) {
        say("no GLBENCH %s\\GLBENCH.EXE", glos_dir);
        gui_set_text(status, GUI_T("GLBENCH.EXE, the program that runs the tests, isn't in GLOS's folder."));
        return -1;
    }
    tests_of(p, tests, sizeof tests);
    if (!tests[0]) {
        say("no tests");
        gui_set_text(status, GUI_T("No test is chosen."));
        return -1;
    }
    ymd_now(&yy, &mo, &d, &h, &mi, &sec);
    snprintf(dir, sizeof dir, "%s\\RUNS", bench_dir);
    gui_mkdir(bench_dir);
    gui_mkdir(dir);
    for (k = 1; k < 100; k++) {                 /* (the day's next count) */
        snprintf(job_run, sizeof job_run, "%02d%02d%02d%02d", yy % 100, mo, d, k);
        snprintf(out, sizeof out, "%s\\%s", dir, job_run);
        if (!exists(out))
            break;
    }
    if (k == 100 || gui_mkdir(out) != 0) {
        say("refused folder %s", out);
        gui_set_text(status, GUI_T("The run's folder couldn't be made in the bench folder."));
        return -1;
    }
    memset(&y, 0, sizeof y);
    if (glos_sys_stat(GLOS_STAT_SYSTEM, &y, sizeof y, &n, &c) != 0)
        memset(&y, 0, sizeof y);
    snprintf(p2, sizeof p2, "%s\\RUN.TXT", out);
    if (!(f = (FILE *)gui_fopen(p2, "w"))) {
        say("refused file %s", p2);
        gui_set_text(status, GUI_T("The run's folder couldn't be written to."));
        return -1;
    }
    fprintf(f, "; GLOS Bench's run (BENCH.EXE): GLBENCH's records are RESULTS.TXT, its output GLBENCH.LOG\n");
    fprintf(f, "started=%04d-%02d-%02d %02d:%02d:%02d\npreset=%s\ntests=%s\n", yy, mo, d, h, mi, sec, preset_id[p], tests);
    fprintf(f, "cpu=%s\nmhz=%u\ncpu_rating=%u\ncpu_ref=%s\n", y.cpu_name, y.cpu_mhz, glos_cpu_rating(&when),
            y.cpu_rating_ref);
    fclose(f);
    snprintf(log, sizeof log, "%s\\GLBENCH.LOG", out);
    /* (kept short: DOS's 126 bytes hold it, though GLOS gives a longer one in CMDLINE too. The preset default is
       GLBENCH's own, the run's folder is named from the bench folder, where it runs) */
    snprintf(cmd, sizeof cmd, "%s\\GLBENCH.EXE%s --tests %s --out RUNS\\%s --session %s%s", glos_dir,
             p == P_HIGH ? " --preset high" : "", tests, job_run, job_run, p == P_SMOKE ? " --frames " SMOKE_FRAMES : "");
    memset(&q, 0, sizeof q);
    q.command = (unsigned)cmd;
    q.dir = (unsigned)bench_dir;
    q.env = (unsigned)env;
    q.how = GLOS_RUN_EXCLUSIVE;
    q.out = q.err = (unsigned)log;
    say("run %s: %s", job_run, cmd);
    if (!(job = glos_job_start(&q))) {
        int e = glos_error();
        say("refused %d", e);
        gui_unlink(p2);
        gui_rmdir(out);
        gui_set_text(status, GUI_T("GLOS couldn't start the run."));
        return -1;
    }
    snprintf(job_tests, sizeof job_tests, "%s", tests);
    bench_clear(&live, job_run);
    say("started preset=%s tests=%s", preset_id[p], tests);
    gui_set_text(run_line, GUI_T("Running: the screen is GLOS Bench's until it ends (Esc stops it after a test)."));
    gui_progress_set(progress, 0, 1);
    fill_run_list(NULL, tests);
    gui_set_text(status, GUI_T("Running..."));
    buttons();
    return 0;
}

/* How many tests the run asks for (the progress bar's whole). */
static int asked_count(const char *tests)
{
    char list[204], *tok, *e;
    int n = 0;
    snprintf(list, sizeof list, "%s", tests);
    for (tok = list; *tok; tok = e) {
        if ((e = strchr(tok, ',')) != NULL)
            *e++ = 0;
        else
            e = tok + strlen(tok);
        n += strlen(tok) == 3 ? family_count(tok) : 1;
    }
    return n;
}

/* The run's records so far (the app has time while it runs only where GLOS gives it some). */
static void poll(void *arg)
{
    char p[160];
    (void)arg;
    if (!job)
        return;
    bench_clear(&live, job_run);
    snprintf(p, sizeof p, "%s\\RUNS\\%s\\RESULTS.TXT", bench_dir, job_run);
    if (bench_read_results(p, &live) != 0 || !live.nt)
        return;
    gui_progress_set(progress, live.nt, asked_count(job_tests));
    fill_run_list(&live, job_tests);
}

/* The run's job has ended (its exit code): its end written to RUN.TXT, the runs read again. */
static void finished(unsigned code)
{
    char p[160], why[160], log[1024];
    struct bench_run *r;
    int i, v;
    FILE *f;
    int yy, mo, d, h, mi, sec;
    ymd_now(&yy, &mo, &d, &h, &mi, &sec);
    snprintf(p, sizeof p, "%s\\RUNS\\%s\\RUN.TXT", bench_dir, job_run);
    if ((f = (FILE *)gui_fopen(p, "a")) != NULL) {
        fprintf(f, "ended=%04d-%02d-%02d %02d:%02d:%02d\ncode=%u\n", yy, mo, d, h, mi, sec, code);
        fclose(f);
    }
    glos_close(job);
    job = 0;
    load_runs();
    fill_history();
    fill_system();
    fill_compare();
    i = run_index(job_run);
    r = i >= 0 ? &runs[i] : NULL;
    if (!r) {                                   /* (its folder gone meanwhile: what the job said alone) */
        bench_clear(&live, job_run);
        live.ended = 1, live.code = (int)code;
        r = &live;
    }
    v = bench_verdict(r, why, sizeof why);
    gui_progress_set(progress, v == BENCH_OK ? 1 : 0, 1);
    run_summary(r);
    if (i >= 0) {
        gui_list_set(hist, i);
        show_card(i);
    }
    read_log(job_run, log, sizeof log);
    say("ended %s code=%u result=%s score=%.0f tests=%d", job_run, code, v == BENCH_OK ? "ok" : "failed", r->score,
        r->nt);
    if (v != BENCH_OK) {
        char *line, *e;
        say("why %s", why);
        for (line = log; *line; line = e) {     /* (GLBENCH's last words, for the suite's log) */
            if ((e = strchr(line, '\n')) != NULL)
                *e++ = 0;
            else
                e = line + strlen(line);
            say("log %s", line);
        }
    }
    gui_set_text(status, v == BENCH_OK ? GUI_T("The run has ended.") : GUI_T("The run failed: see its card."));
    buttons();
    if (quit_after) {
        quit_code = v == BENCH_OK ? 0 : 1;
        say("quit %d", quit_code);
        gui_quit(quit_code);
    }
}

static void events(const struct glos_ev *ev)
{
    const struct glos_ev_job *j = (const struct glos_ev_job *)ev;
    if (ev->kind != GLOS_EV_JOB || !job || ev->handle != job)
        return;
    if (j->state == GLOS_JS_DONE) {
        finished(j->code);
        return;
    }
    say("state %s", j->state == GLOS_JS_QUEUED ? "waiting" : "running");
    gui_set_text(status, j->state == GLOS_JS_QUEUED ? GUI_T("Waiting for the job before it...") : GUI_T("Running..."));
}

static void start_pressed(struct gui_widget *b, int what)
{
    (void)b, (void)what;
    start(chosen_preset());
}

/* The run ended before its end (Stop; the app closed while it waited): said in RUN.TXT, then its job ended. */
static int stop_job(void)
{
    char p[160];
    FILE *f;
    say("stop %s", job_run);
    snprintf(p, sizeof p, "%s\\RUNS\\%s\\RUN.TXT", bench_dir, job_run);
    if ((f = (FILE *)gui_fopen(p, "a")) != NULL) {
        fprintf(f, "stopped=1\n");
        fclose(f);
    }
    return glos_job_signal(job, GLOS_SIGNAL_END);
}

static void stop_pressed(struct gui_widget *b, int what)
{
    (void)b, (void)what;
    if (!job)
        return;
    if (stop_job() != 0)
        gui_set_text(status, GUI_T("The run couldn't be stopped."));
    else
        gui_set_text(status, GUI_T("Stopping..."));
}

static void preset_changed(struct gui_widget *w, int what)
{
    (void)w;
    if (what != GUI_ON_CHANGE)
        return;
    gui_set_text(preset_note, GUI_T(preset_says[chosen_preset()]));
    buttons();
}

/* ---- the Results page */

static void show_card(int i)
{
    char why[160], log[1024];
    if (i < 0 || i >= nruns) {
        shown = -1;
        card_set(NULL);
        card_set_log("");
    } else {
        shown = i;
        card_set(&runs[i]);
        log[0] = 0;
        if (bench_verdict(&runs[i], why, sizeof why) != BENCH_OK)
            read_log(runs[i].id, log, sizeof log);
        card_set_log(log);
    }
    gui_cview_size(card_view, CARD_W, card_height(shown >= 0 ? &runs[shown] : NULL));
    gui_cview_scroll(card_view, 0, 0);
    gui_damage(card_view);
}

static void hist_on(struct gui_widget *w, int what)
{
    int i = gui_list_get(w);
    if (what != GUI_ON_SELECT || i == shown)
        return;
    show_card(i);
    if (i >= 0)
        say("chose %s", runs[i].id);
}

/* (The views' zoom stays at 100: the cards are drawn a unit a pixel.) */
static int no_zoom(struct gui_widget *w, struct gui_ev *e, int x, int y)
{
    (void)w, (void)x, (void)y;
    return (e->type == GUI_EV_WHEEL && e->mods & GLOS_MOD_CTRL)
        || (e->type == GUI_EV_KEY && (e->ch == '+' || e->ch == '=' || e->ch == '-'));
}

/* ---- the Compare page */

static void cmp_show(void)
{
    const struct bench_run *a = cmp_i[0] >= 0 && cmp_i[0] < nruns ? &runs[cmp_i[0]] : NULL;
    const struct bench_run *b = cmp_i[1] >= 0 && cmp_i[1] < nruns ? &runs[cmp_i[1]] : NULL;
    cmp_set(a, b);
    gui_cview_size(cmp_view, CARD_W, cmp_height(a, b));
    gui_cview_scroll(cmp_view, 0, 0);
    gui_damage(cmp_view);
}

static void fill_compare(void)
{
    int k, i;
    for (k = 0; k < 2; k++) {
        struct gui_widget *c = k ? cmp_b : cmp_a;
        gui_choice_clear(c);
        for (i = 0; i < nruns; i++) {
            char t[120], u[48], s[48];
            bench_card_text(runs[i].card, u, sizeof u);
            snprintf(t, sizeof t, "%s: %s, %s", runs[i].id, runs[i].have_h ? u : "?", bench_status_text(&runs[i], s, sizeof s));
            gui_choice_add(c, t);
        }
    }
    cmp_i[1] = nruns > 0 ? 0 : -1;              /* (the newest second, against the one before it) */
    cmp_i[0] = nruns > 1 ? 1 : cmp_i[1];
    if (cmp_i[0] >= 0)
        gui_set_value(cmp_a, cmp_i[0]);
    if (cmp_i[1] >= 0)
        gui_set_value(cmp_b, cmp_i[1]);
    cmp_show();
}

static void cmp_on(struct gui_widget *w, int what)
{
    if (what != GUI_ON_SELECT)
        return;
    cmp_i[w == cmp_b] = gui_value(w);
    say("compare %s %s", cmp_i[0] >= 0 ? runs[cmp_i[0]].id : "-", cmp_i[1] >= 0 ? runs[cmp_i[1]].id : "-");
    cmp_show();
}

/* ---- the window */

static int keys(struct gui_window *w, struct gui_ev *e)
{
    if (e->key != GUI_K_F1 || e->mods)
        return 0;
    gui_message(w, GUI_T("What is GLOS Bench?"),
                GUI_T("GLOS Bench measures how fast this PC draws 3D with DOS-GL, as 3DMark did on Windows.\n\n"
                      "Four game scenes give the score, one written for each feature tier: Canyon for any card "
                      "(Base), Toy Town for two texture units (DX6), Harbour for bump and cube maps (DX7), Forest "
                      "for programmable cards (DX9). A card runs the scenes of its tier and below; a scene above "
                      "it is skipped and counts 0. The feature tests measure one thing at a time: fill rate, "
                      "triangles, textures, state changes and the card's features.\n\n"
                      "The scenes' packs are in GLOS's BENCH folder, each run in BENCH\\RUNS."), GUI_MB_OK);
    return 1;
}

static void closing(struct gui_window *w)
{
    if (job)                                    /* (a run not yet under way, as a rule: ended with the app) */
        stop_job();
    gui_close(w);
}

static void tab_changed(struct gui_widget *w, int what)
{
    (void)what;
    if (gui_tabs_get(w) == 2)
        fill_system();
}

static struct gui_widget *help_lines(struct gui_widget *page, const char *a, const char *b)
{
    struct gui_widget *box = gui_vbox(page, 0, 0);
    gui_label(box, a);
    if (b)
        gui_label(box, b);
    return box;
}

static void build(void)
{
    static const char *const run_heads[3] = { GUI_N("Test"), GUI_N("Tier"), GUI_N("Result") };
    static const int run_widths[3] = { 230, 60, 200 };
    static const char *const hist_heads[4] = { GUI_N("When"), GUI_N("Preset"), GUI_N("Card"), GUI_N("Score") };
    static const int hist_widths[4] = { 120, 64, 220, 120 };
    static const char *const sys_labels[8] = { GUI_N("Card:"), GUI_N("Feature tier:"), GUI_N("Features:"),
        GUI_N("Processor:"), GUI_N("Clock:"), GUI_N("CPU rating:"), GUI_N("GLOS:"), GUI_N("Runs in:") };
    const char *h[4];
    struct gui_widget *page, *row, *box, *form;
    int i;
    win = gui_window(GUI_T("GLOS Bench"), 600, 420, 0);
    gui_window_icon(win, "display");
    win->on_key = keys;
    win->on_close = closing;
    tabs = gui_tabs(gui_vbox(win->root, -1, 6));
    gui_grow(tabs, 1);
    gui_grow(tabs->parent, 1);
    gui_on(tabs, tab_changed, 0);

    page = gui_tab(tabs, GUI_T("Run"));
    help_lines(page, GUI_T("GLOS Bench times this PC's 3D: four game scenes, one a feature tier, and feature tests (F1: more)."),
               NULL);
    row = gui_hbox(page, 8, 0);
    gui_label(row, GUI_T("Preset:"));
    for (i = 0; i < PRESETS; i++) {
        preset[i] = gui_radio(row, GUI_T(preset_label[i]), i ? preset[0] : NULL);
        gui_on(preset[i], preset_changed, i);
    }
    preset_note = gui_label(row, GUI_T(preset_says[P_DEFAULT]));
    gui_enable(preset_note, 0);                 /* (drawn dim: a note) */
    box = gui_vbox(page, 1, 0);                 /* the tests: a row a scene, a row a family of feature tests */
    for (i = 0; i < ROWS; i++) {
        char t[80];
        struct gui_widget *l;
        row = gui_hbox(box, 6, 0);
        if (i < BENCH_SCENES)
            snprintf(t, sizeof t, "%s", GUI_T(rows[i].label));
        else
            snprintf(t, sizeof t, GUI_T("%s, %d tests"), GUI_T(rows[i].label), family_count(rows[i].id));
        check[i] = gui_check(row, t, 1);
        gui_size(check[i], 152, 0);
        l = gui_label(row, rows[i].tiers);
        gui_size(l, 72, 0);
        needs[i] = gui_label(row, GUI_T(rows[i].needs));
        gui_grow(needs[i], 1);
    }
    row = gui_hbox(page, 8, 0);
    b_start = gui_button(row, GUI_T("&Start"), start_pressed, 0);
    b_start->flags |= GUI_DEFAULT;
    b_stop = gui_button(row, GUI_T("S&top"), stop_pressed, 0);
    progress = gui_progress(row, 1);
    gui_grow(progress, 1);
    run_line = gui_label(page, "");
    for (i = 0; i < 3; i++)
        h[i] = GUI_T(run_heads[i]);
    run_list = gui_list(page, 3, h, run_widths);
    gui_grow(run_list, 1);

    page = gui_tab(tabs, GUI_T("Results"));
    help_lines(page, GUI_T("Every run, newest first, and the chosen one's score card. The score is GLBENCH's own:"),
               GUI_T("it needs all four scenes, so a card below DX9, or a scene not installed, gives none."));
    for (i = 0; i < 4; i++)
        h[i] = GUI_T(hist_heads[i]);
    hist = gui_list(page, 4, h, hist_widths);
    gui_size(hist, 0, 72);
    gui_on(hist, hist_on, 0);
    card_view = gui_canvas_view(page, CARD_W, 100, card_draw, NULL);
    gui_cview_style(card_view, GUI_CV_CENTRE | GUI_CV_RING, 0);
    gui_cview_on_event(card_view, no_zoom);
    gui_grow(card_view, 1);

    page = gui_tab(tabs, GUI_T("System"));
    form = gui_form(page);
    for (i = 0; i < 8; i++)
        sysval[i] = gui_label(gui_row(form, GUI_T(sys_labels[i]), NULL), "");
    gui_space(page, 0, 6);
    box = help_lines(page, GUI_T("The feature tier is what the card's GL can do, as GLBENCH found it in the last run."),
                     GUI_T("Each scene is written for one tier: a card runs those of its tier and below, and a"));
    gui_label(box, GUI_T("scene above it is skipped and counts 0 (\"needs DX9\"). Base: one texture unit; DX6: two;"));
    gui_label(box, GUI_T("DX7: dot3 and cube maps or the card's transform; DX9: vertex and fragment programs."));
    gui_label(box, GUI_T("The CPU rating is GLOS's measure of the processor, made at GLOS's first start."));

    page = gui_tab(tabs, GUI_T("Compare"));
    help_lines(page, GUI_T("Two runs side by side: each test's figures, and how the second did against the first."),
               NULL);
    row = gui_hbox(page, 8, 0);
    gui_label(row, GUI_T("&First:"));
    cmp_a = gui_choice(row, 8);
    gui_grow(cmp_a, 1);
    gui_on(cmp_a, cmp_on, 0);
    gui_label(row, GUI_T("S&econd:"));
    cmp_b = gui_choice(row, 8);
    gui_grow(cmp_b, 1);
    gui_on(cmp_b, cmp_on, 1);
    cmp_view = gui_canvas_view(page, CARD_W, 100, cmp_draw, NULL);
    gui_cview_style(cmp_view, GUI_CV_CENTRE | GUI_CV_RING, 0);
    gui_cview_on_event(cmp_view, no_zoom);
    gui_grow(cmp_view, 1);

    status = gui_status(win);
}

int main(int argc, char **argv)
{
    const char *run = NULL, *home;
    int i, p = -1;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-dir") && i + 1 < argc)
            snprintf(bench_dir, sizeof bench_dir, "%s", argv[++i]);
        else if (!strcmp(argv[i], "-run") && i + 1 < argc)
            run = argv[++i];
        else if (!strcmp(argv[i], "-quit"))
            quit_after = 1;
    }
    if (run) {
        for (p = 0; p < PRESETS && strcmp(run, preset_id[p]); p++)
            continue;
        if (p == PRESETS) {
            printf("BENCH: -run default, high or smoke\n");
            return 2;
        }
    }
    if (gui_init(argc, argv) != 0) {
        printf("BENCH no GLOS\n");
        return 2;
    }
    bench_fopen = gui_fopen;
    home = glos_home();
    if (!bench_dir[0])
        snprintf(bench_dir, sizeof bench_dir, "%s\\BENCH", home && home[0] ? home : "C:\\GLOS");
    snprintf(glos_dir, sizeof glos_dir, "%s", bench_dir);      /* (GLBENCH.EXE: in the folder above the bench folder,
                                                                   GLOS's own) */
    gui_path_up(glos_dir);
    if (!(runs = calloc(BENCH_RUNS + 1, sizeof *runs))) {
        printf("BENCH no memory\n");
        return 2;
    }
    build();
    find_packs();
    for (i = 0; i < ROWS; i++)
        if (!packs[i]) {
            char t[120];
            snprintf(t, sizeof t, GUI_T("not installed (copy %s.PAK into GLOS's BENCH folder)"), rows[i].id);
            gui_set_text(needs[i], t);
            gui_enable(needs[i], 0);
            gui_set_checked(check[i], 0);
        }
    load_runs();
    {
        char list[80] = "";
        int n = 0;
        for (i = 0; i < BENCH_SCENES; i++)
            if (packs[i])
                n += snprintf(list + n, sizeof list - n, "%s%s", n ? "," : "", rows[i].id);
        say("dir %s runs=%d packs=%s glbench=%d", bench_dir, nruns, n ? list : "none", have_glbench);
    }
    fill_history();
    fill_system();
    fill_compare();
    run_summary(nruns ? &runs[0] : NULL);
    if (nruns) {
        gui_list_set(hist, 0);
        show_card(0);
    } else
        show_card(-1);
    if (!have_glbench)
        gui_set_text(status, GUI_T("GLBENCH.EXE isn't in GLOS's folder: GLOS Bench can't run tests."));
    else
        gui_set_text(status, GUI_T("Ready. A run has the screen to itself: Esc stops it after the test it is on."));
    buttons();
    gui_on_event(events);
    gui_show(win, 1);
    gui_idle(poll, NULL, 1000);
    if (run) {
        gui_set_checked(preset[p], 1);
        if (start(p) != 0 && quit_after) {
            say("quit 2");
            gui_close(win);
            printf("BENCH end\n");
            return 2;
        }
    }
    gui_run();
    printf("BENCH end\n");
    return quit_after ? quit_code : 0;
}
