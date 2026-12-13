/* benchrec.c - GLOS Bench's records (apps/bench; bench.h): the tests GLBENCH has, a run's RUN.TXT (the app's) and
 * RESULTS.TXT (GLBENCH's: DOSBench's docs/glosbench.md, "Records"), and what a run came to. No toolkit here: the
 * host test (tests/host/bench_test.c) reads the suite's fixture with it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bench.h"

/* (DOSBench's src/core/tests.json, GLBENCH's rows in its run order, the smoke tests apart: a scored scene a
   tier, then the feature tests. G7 may change GLBENCH's weights; the tests themselves are frozen by the owner.) */
const struct bench_def bench_defs[] = {
    { "GCANY", "Canyon", "game", "base", "fps", "fps" },
    { "GTOWN", "Toy Town", "game", "dx6", "fps", "fps" },
    { "GHARB", "Harbour", "game", "dx7", "fps", "fps" },
    { "GFORS", "Forest", "game", "dx9", "fps", "fps" },
    { "GF1FLT", "Flat fill", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF1GOU", "Gouraud fill", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF1PNT", "Point-sampled fill", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF1FIL", "Textured fill", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF1BLD", "Blended fill", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF1FOG", "Fogged fill", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF1MTX", "Multitexture fill", "feature", "dx6", "mpix_s", "Mpix/s" },
    { "GF1ZON", "Z-only fill, back to front", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF1ZFB", "Z-only fill, front to back", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF1BWD", "Blended fill, bandwidth", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF2L4", "4 px, independent", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF2L16", "16 px, independent", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF2L64", "64 px, independent", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF2M4", "4 px mesh", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF2M16", "16 px mesh", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF2M64", "64 px mesh", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF2T16", "16 px mesh, textured", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF2I16", "16 px mesh, immediate mode", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF2V16", "16 px mesh, vertex buffers", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF2H16", "16 px mesh, card's transform", "feature", "dx7", "ktris_s", "Ktris/s" },
    { "GF2HLT", "16 px mesh, card's lighting", "feature", "dx7", "ktris_s", "Ktris/s" },
    { "GF2HL1", "High polygon count, 1 light", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF2HL8", "High polygon count, 8 lights", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF3UPL", "Texture upload", "feature", "base", "mtexel_s", "Mtex/s" },
    { "GF3SUB", "Lightmap blocks", "feature", "base", "mtexel_s", "Mtex/s" },
    { "GF3SBI", "Lightmap blocks, interleaved", "feature", "base", "mtexel_s", "Mtex/s" },
    { "GF3W8", "Working set, 8 textures", "feature", "base", "mtexel_s", "Mtex/s" },
    { "GF3W24", "Working set, 24 textures", "feature", "base", "mtexel_s", "Mtex/s" },
    { "GF4D1", "A draw a triangle", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF4D16", "A draw a 16 triangles", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF4T1", "Texture change a triangle", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF4T16", "Texture change a 16 triangles", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF4B1", "Blend change a triangle", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF4B16", "Blend change a 16 triangles", "feature", "base", "ktris_s", "Ktris/s" },
    { "GF5RGB", "512x512 fill, uncompressed", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF5S3T", "512x512 fill, DXT1", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF5BIL", "Receding floor, bilinear", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF5TRI", "Receding floor, trilinear", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF5ANI", "Receding floor, 16x anisotropic", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF5DOT", "Dot3 bump fill", "feature", "dx7", "mpix_s", "Mpix/s" },
    { "GF5CUB", "Cube-map reflection fill", "feature", "dx7", "mpix_s", "Mpix/s" },
    { "GF5VP", "Vertex program, lit", "feature", "dx9", "ktris_s", "Ktris/s" },
    { "GF5FP", "Fragment program fill", "feature", "dx9", "mpix_s", "Mpix/s" },
    { "GF5FPS", "Fragment program, 4 ALU", "feature", "dx9", "mpix_s", "Mpix/s" },
    { "GF5FPM", "Fragment program, 16 ALU", "feature", "dx9", "mpix_s", "Mpix/s" },
    { "GF5FPL", "Fragment program, 48 ALU", "feature", "dx9", "mpix_s", "Mpix/s" },
    { "GF5RTT", "Render to texture", "feature", "dx9", "mpix_s", "Mpix/s" },
    { "GF5SHD", "Shadow map", "feature", "dx9", "mpix_s", "Mpix/s" },
    { "GF5MSA", "MSAA cost", "feature", "base", "mpix_s", "Mpix/s" },
    { "GF5SPR", "Point sprites", "feature", "base", "kpoint_s", "Kpoints/s" },
    { "GF5OCC", "Occlusion queries", "feature", "base", "kquery_s", "Kqueries/s" },
};
const int bench_ndefs = (int)(sizeof bench_defs / sizeof bench_defs[0]);
const char *const bench_scene[BENCH_SCENES] = { "GCANY", "GTOWN", "GHARB", "GFORS" };

static void *open_c(const char *path, const char *mode) { return fopen(path, mode); }
void *(*bench_fopen)(const char *path, const char *mode) = open_c;

const struct bench_def *bench_def(const char *id)
{
    int i;
    for (i = 0; i < bench_ndefs; i++)
        if (!strcmp(bench_defs[i].id, id))
            return &bench_defs[i];
    return NULL;
}

const char *bench_tier_name(const char *tier)
{
    return !strcmp(tier, "base") ? "Base" : !strcmp(tier, "dx6") ? "DX6" : !strcmp(tier, "dx7") ? "DX7"
        : !strcmp(tier, "dx9") ? "DX9" : !strcmp(tier, "sw") ? "Software" : tier[0] ? tier : "?";
}

void bench_clear(struct bench_run *r, const char *id)
{
    memset(r, 0, sizeof *r);
    snprintf(r->id, sizeof r->id, "%s", id ? id : "");
    r->code = -1;
}

/* key=value's value in a record (keys are matched whole: " tier=" is not " tier_card="): out, or NULL. */
const char *bench_field(const char *line, const char *key, char *out, int room)
{
    size_t k = strlen(key);
    const char *p = line;
    while ((p = strstr(p, key)) != NULL) {
        if ((p == line || p[-1] == ' ') && p[k] == '=') {
            int n = 0;
            p += k + 1;
            while (*p && *p != ' ' && *p != '\r' && *p != '\n' && n < room - 1)
                out[n++] = *p++;
            out[n] = 0;
            return out;
        }
        p += k;
    }
    if (room > 0)
        out[0] = 0;
    return NULL;
}

static double num(const char *line, const char *key)
{
    char v[32];
    return bench_field(line, key, v, sizeof v) ? atof(v) : 0.0;
}

/* One record of RESULTS.TXT. Only the first mode's are kept (a preset has one; --modes more). */
int bench_parse_line(const char *line, struct bench_run *r)
{
    char v[128], mode[16];
    if (!line[0] || line[1] != ' ' || (line[0] != 'H' && line[0] != 'T' && line[0] != 'S'))
        return 0;
    if (!bench_field(line, "prog", v, sizeof v) || strcmp(v, "GLBENCH"))
        return 0;
    bench_field(line, "mode", mode, sizeof mode);
    if (line[0] == 'H') {
        if (r->have_h)
            return 1;
        r->have_h = 1;
        bench_field(line, "card", r->card, sizeof r->card);
        bench_field(line, "tier", r->tier, sizeof r->tier);
        bench_field(line, "tier_card", r->tier_card, sizeof r->tier_card);
        snprintf(r->mode, sizeof r->mode, "%s", mode);
        bench_field(line, "caps", r->caps, sizeof r->caps);
        r->colour = (int)num(line, "colour"), r->samples = (int)num(line, "samples"), r->aniso = (int)num(line, "aniso");
        return 1;
    }
    if (!r->have_h || strcmp(mode, r->mode))
        return 1;
    if (line[0] == 'T') {
        struct bench_t *t;
        const struct bench_def *d;
        if (r->nt >= BENCH_TESTS)
            return 1;
        t = &r->t[r->nt++];
        memset(t, 0, sizeof *t);
        bench_field(line, "test", t->id, sizeof t->id);
        bench_field(line, "status", t->status, sizeof t->status);
        bench_field(line, "tier", t->tier, sizeof t->tier);
        bench_field(line, "why", t->why, sizeof t->why);
        t->fps = num(line, "fps");
        d = bench_def(t->id);
        t->value = d ? num(line, d->metric) : t->fps;
        return 1;
    }
    if (r->have_s)                              /* (S: one a mode) */
        return 1;
    r->have_s = 1;
    r->score = num(line, "score");
    r->scorever = (int)num(line, "scorever");
    bench_field(line, "status", r->s_status, sizeof r->s_status);
    bench_field(line, "missing", r->missing, sizeof r->missing);
    if (bench_field(line, "scenes", v, sizeof v))
        sscanf(v, "%d/%d", &r->scenes_ok, &r->scenes_n);
    return 1;
}

/* A line of a file into buf, its end (CR LF or LF) taken off: 1, or 0 at the file's end. Longer lines are cut. */
static int get_line(FILE *f, char *buf, int room)
{
    int c, n = 0;
    while ((c = fgetc(f)) != EOF && c != '\n')
        if (c != '\r' && n < room - 1)
            buf[n++] = (char)c;
    buf[n] = 0;
    return c != EOF || n > 0;
}

int bench_read_results(const char *path, struct bench_run *r)
{
    static char line[1024];
    FILE *f = (FILE *)bench_fopen(path, "r");
    if (!f)
        return -1;
    while (get_line(f, line, sizeof line))
        bench_parse_line(line, r);
    fclose(f);
    return 0;
}

int bench_read_info(const char *path, struct bench_run *r)
{
    char line[256];
    FILE *f = (FILE *)bench_fopen(path, "r");
    if (!f)
        return -1;
    while (get_line(f, line, sizeof line)) {
        char *eq = strchr(line, '='), *v;
        if (line[0] == ';' || !eq)
            continue;
        *eq = 0, v = eq + 1;
#define TAKE(key, field) else if (!strcmp(line, key)) snprintf(field, sizeof field, "%s", v)
        if (0)
            ;
        TAKE("started", r->started);
        TAKE("preset", r->preset);
        TAKE("tests", r->tests);
        TAKE("cpu", r->cpu);
        TAKE("cpu_ref", r->cpu_ref);
#undef TAKE
        else if (!strcmp(line, "mhz"))
            r->mhz = (unsigned)strtoul(v, NULL, 10);
        else if (!strcmp(line, "cpu_rating"))
            r->cpu_rating = (unsigned)strtoul(v, NULL, 10);
        else if (!strcmp(line, "ended"))
            r->ended = 1;
        else if (!strcmp(line, "stopped"))
            r->stopped = 1;
        else if (!strcmp(line, "code"))
            r->code = atoi(v);
    }
    fclose(f);
    return 0;
}

const struct bench_t *bench_find(const struct bench_run *r, const char *id)
{
    int i;
    for (i = 0; i < r->nt; i++)
        if (!strcmp(r->t[i].id, id))
            return &r->t[i];
    return NULL;
}

int bench_verdict(const struct bench_run *r, char *why, int room)
{
    int i;
    char w[100];
    if (!r->ended) {
        snprintf(why, room, "%s", "Its end isn't recorded: it may still be running, or the PC was restarted.");
        return BENCH_RUNNING;
    }
    if (r->stopped && r->code != 0) {
        snprintf(why, room, "%s", "It was stopped before its end.");
        return BENCH_ABORTED;
    }
    if (r->code == 126) {
        snprintf(why, room, "%s", "GLBENCH.EXE couldn't be run.");
        return BENCH_NO_START;
    }
    if (r->code != 0) {
        snprintf(why, room, "GLBENCH ended with the code %d.", r->code);
        return BENCH_EXIT;
    }
    if (!r->have_h) {
        snprintf(why, room, "%s", "GLBENCH wrote no records.");
        return BENCH_NO_RECORDS;
    }
    for (i = 0; i < r->nt; i++)
        if (strcmp(r->t[i].status, "ok") && strcmp(r->t[i].status, "skip")) {
            bench_why_text(r->t[i].why, w, sizeof w);
            snprintf(why, room, "%s %s%s%s.", r->t[i].id, r->t[i].status[0] ? "failed" : "has no status",
                     w[0] ? ": " : "", w);
            return BENCH_TEST_FAILED;
        }
    if (!r->have_s) {
        snprintf(why, room, "%s", "No scene ran, so there is no score line.");
        return BENCH_NO_SCORE_LINE;
    }
    if (!strcmp(r->s_status, "aborted")) {
        snprintf(why, room, "%s", "It was stopped (Esc) before its end.");
        return BENCH_ABORTED;
    }
    snprintf(why, room, "%s", "");
    return BENCH_OK;
}

const char *bench_status_text(const struct bench_run *r, char *out, int room)
{
    char why[160];
    int v = bench_verdict(r, why, sizeof why);
    if (v == BENCH_OK && r->score > 0)
        snprintf(out, room, "%.0f", r->score);
    else if (v == BENCH_OK)
        snprintf(out, room, "No score (%d of %d scenes)", r->scenes_ok, r->scenes_n);
    else
        snprintf(out, room, "%s", v == BENCH_RUNNING ? "Not ended" : v == BENCH_ABORTED ? "Stopped" : "Failed");
    return out;
}

void bench_card_text(const char *card, char *out, int room)
{
    int i;
    snprintf(out, room, "%s", card[0] ? card : "?");
    for (i = 0; out[i]; i++)
        if (out[i] == '_')
            out[i] = ' ';
}

/* why= as words: needs_dx9:GL_ARB_... -> "needs DX9"; needs_GL_EXT_x -> "needs GL_EXT_x"; no_GHARB.PAK ->
   "no GHARB.PAK"; needs_samples:asked_4_got_0 -> "needs samples (asked 4, got 0)". */
void bench_why_text(const char *why, char *out, int room)
{
    char w[100];
    char *colon;
    snprintf(w, sizeof w, "%s", why);
    if (!strncmp(w, "needs_dx", 8) || !strncmp(w, "needs_base", 10) || !strncmp(w, "needs_sw", 8)) {
        if ((colon = strchr(w, ':')) != NULL)
            *colon = 0;
        snprintf(out, room, "needs %s", bench_tier_name(w + 6));
    } else if (!strncmp(w, "needs_samples:", 14)) {
        int a = 0, g = 0;
        sscanf(w + 14, "asked_%d_got_%d", &a, &g);
        snprintf(out, room, "needs samples (asked %d, got %d)", a, g);
    } else if (!strncmp(w, "needs_", 6)) {
        snprintf(out, room, "needs %s", w + 6);
    } else if (!strncmp(w, "no_", 3) || !strncmp(w, "bad_", 4)) {
        snprintf(out, room, "%s %s", w[0] == 'n' ? "no" : "a damaged", strchr(w, '_') + 1);
    } else {
        snprintf(out, room, "%s", w);
    }
}

/* The H line's caps as words: mt2,vbo,s3tc -> "2 texture units, vertex buffers, S3TC". */
void bench_caps_text(const char *caps, char *out, int room)
{
    static const struct { const char *cap, *words; } names[] = {
        { "vbo", "vertex buffers" }, { "dot3", "dot3" }, { "cube", "cube maps" }, { "tnl", "the card's transform" },
        { "vp", "vertex programs" }, { "fp", "fragment programs" }, { "fbo", "render targets" },
        { "dtex", "depth textures" }, { "shad", "shadow compares" }, { "s3tc", "S3TC" }, { "npot", "any texture size" },
        { "ms", "multisampling" }, { "occ", "occlusion queries" } };
    char c[96], *p, *e;
    int n = 0;
    snprintf(c, sizeof c, "%s", caps);
    out[0] = 0;
    for (p = c; *p && n < room - 1; p = e) {
        char w[40];
        unsigned i;
        if ((e = strchr(p, ',')) != NULL)
            *e++ = 0;
        else
            e = p + strlen(p);
        if (p[0] == 'm' && p[1] == 't' && p[2] >= '0' && p[2] <= '9')
            snprintf(w, sizeof w, "%s texture unit%s", p + 2, strcmp(p + 2, "1") ? "s" : "");
        else if (p[0] == 'a' && p[1] == 'f' && p[2] >= '0' && p[2] <= '9')
            snprintf(w, sizeof w, "%sx anisotropic", p + 2);
        else {
            snprintf(w, sizeof w, "%s", p);
            for (i = 0; i < sizeof names / sizeof names[0]; i++)
                if (!strcmp(names[i].cap, p))
                    snprintf(w, sizeof w, "%s", names[i].words);
        }
        i = (unsigned)snprintf(out + n, (size_t)(room - n), "%s%s", n ? ", " : "", w);
        if ((int)i >= room - n)
            break;
        n += (int)i;
    }
}
