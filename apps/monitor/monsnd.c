/* MONITOR's Sound page (docs/v1/apps/task-manager.md, stage two): each sound stream open, SYS STAT's STREAM_LIST (API
 * 2.38), in a grid: its level in the period played last as a small meter before whose it is (an icon made here, green,
 * yellow past 70%, red past 90%, as the toolkit's meters; whose: its app, or the DOS program in its machine, a Sound
 * Blaster machine's stream), its rate, sample size and channels, its latency (what it has written and not yet played,
 * at its own rate, and the mixer's period at the mixer's rate, SYSTEM's), its periods a second (0: paused, or held)
 * and its underruns since the look before (the cell in the error's colour, with GLOS's warning, while they rise and
 * for a few seconds after), and its volume. The row chosen kept by the stream's id. "Nothing is playing" when none is open. Read each second while the page shows, and only then; on a GLOS without
 * STREAM_LIST, a line says so.
 *
 * "MONITOR streams ..." and "MONITOR stream N ..." lines on stdout (the suite's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "monitor.h"

#define STR_MAX 16                      /* (GLOS's mixer has 8) */
#define RISING_MS 5000                  /* underruns shown rising so long after the last */
enum { C_WHOSE, C_FORMAT, C_LATENCY, C_PERIODS, C_UNDERRUNS, C_VOLUME, COLS };

static struct glos_sys_stream st[STR_MAX], was[STR_MAX];
static int nst, nwas, known = -1;
static unsigned at, was_at, mixer_rate;
static int have_rate[STR_MAX];          /* periods a second known (it was there at the look before) */
static unsigned per_s[STR_MAX];
static struct { unsigned id, count, rose_at; int rising; } runs[STR_MAX];      /* each stream's underruns, by id */
static int nruns;
static unsigned char meter[STR_MAX][GUI_ICON_W * GUI_ICON_W];  /* each row's level, drawn */
static struct gui_widget *grid, *note;
static int said = -1;

/* ---- the level's meter: fourteen columns, lit to the peak (of 255), in a frame */

static unsigned char nearest(unsigned rgb)      /* the 8-bit palette's colour nearest rgb (past its 16 text colours) */
{
    int i, best = 16;
    long bd = -1;
    for (i = 16; i < 256; i++) {
        long dr = (long)gfx_palette[i][0] - (long)(rgb >> 16 & 255), dg = (long)gfx_palette[i][1] - (long)(rgb >> 8 & 255);
        long db = (long)gfx_palette[i][2] - (long)(rgb & 255), d = dr * dr + dg * dg + db * db;
        if (bd < 0 || d < bd)
            bd = d, best = i;
    }
    return (unsigned char)best;
}

static void draw_meter(unsigned char *o, unsigned peak)
{
    static unsigned char ink[5];                /* frame, unlit, green, yellow, red */
    static int have;
    int x, y, lit = (int)((peak * 14 + 254) / 255);     /* (any sound lights one) */
    if (!have) {
        ink[0] = nearest(0x404040), ink[1] = nearest(0xC0C0C0), ink[2] = nearest(0x20B040);
        ink[3] = nearest(0xE0C020), ink[4] = nearest(0xE03020), have = 1;
    }
    memset(o, 0, GUI_ICON_W * GUI_ICON_W);
    for (y = 3; y <= 12; y++)
        for (x = 0; x < 16; x++) {
            unsigned char px;
            if (y == 3 || y == 12 || x == 0 || x == 15)
                px = ink[0];
            else if (y == 4 || y == 11)
                px = ink[1];                    /* (a light line inside the frame) */
            else if (x - 1 >= lit)
                px = ink[1];
            else
                px = ink[x - 1 < 10 ? 2 : x - 1 < 13 ? 3 : 4];
            o[y * GUI_ICON_W + x] = px;
        }
}

/* ---- each stream's underruns: rising, or not */

static int run_of(unsigned id)
{
    int i;
    for (i = 0; i < nruns; i++)
        if (runs[i].id == id)
            return i;
    return -1;
}

/* ---- the grid's model */

static int m_count(void *ctx) { (void)ctx; return nst; }
static unsigned long m_id(void *ctx, int row) { (void)ctx; return (unsigned long)st[row].id + 1; }

static int m_find(void *ctx, unsigned long id)
{
    int r;
    (void)ctx;
    for (r = 0; r < nst; r++)
        if ((unsigned long)st[r].id + 1 == id)
            return r;
    return -1;
}

static void m_cell(void *ctx, int row, int col, struct gui_cell *out)
{
    static char text[COLS][48];
    const struct glos_sys_stream *s = &st[row];
    char *b = text[col];
    unsigned rate = mixer_rate ? mixer_rate : s->rate;
    int k, bits = MON_HAS(struct glos_sys_stream, s, bits) && s->bits;
    (void)ctx;
    b[0] = 0;
    switch (col) {
    case C_WHOSE:                               /* (its level's meter before it) */
        mon_whose(s->app, s->machine, b, sizeof text[0]);
        out->icon = meter[row];
        break;
    case C_FORMAT: {                            /* "44100 Hz, 16-bit, stereo" (its bits: 2.38 as statk2 grew it) */
        char z[16] = "";
        if (bits)
            snprintf(z, sizeof z, GUI_T("%u-bit, "), s->bits);
        if (s->channels == 1)
            snprintf(b, sizeof text[0], GUI_T("%u Hz, %smono"), s->rate, z);
        else if (s->channels == 2)
            snprintf(b, sizeof text[0], GUI_T("%u Hz, %sstereo"), s->rate, z);
        else
            snprintf(b, sizeof text[0], GUI_T("%u Hz, %s%u channels"), s->rate, z, s->channels);
        break;
    }
    case C_LATENCY:                             /* (what it has queued at its own rate, and the mixer's period at the
                                                   mixer's: tenths of a ms) */
        if (rate && s->period_frames) {
            unsigned t = (unsigned)((unsigned long long)s->period_frames * 10000 / rate);
            if (MON_HAS(struct glos_sys_stream, s, queued_frames) && s->rate)
                t += (unsigned)((unsigned long long)s->queued_frames * 10000 / s->rate);
            snprintf(b, sizeof text[0], GUI_T("%u.%u ms"), t / 10, t % 10);
        }
        break;
    case C_PERIODS:
        if (have_rate[row])
            snprintf(b, sizeof text[0], "%u", per_s[row]);
        break;
    case C_UNDERRUNS:
        snprintf(b, sizeof text[0], "%u", s->underruns);
        if ((k = run_of(s->id)) >= 0 && runs[k].rising) {
            out->rgb = GUI_STYLE_ROLE(GLOS_ROLE_ERROR);
            out->icon = gui_icon("warning", 0);
        }
        break;
    default: snprintf(b, sizeof text[0], "%u%%", (s->volume * 100 + 128) / 256); break;
    }
    out->text = b;
}

/* ---- each look */

void sound_poll(const struct glos_sys_system *sys)
{
    unsigned now = glos_ticks(), dt;
    int i, k, n;
    char t[120];
    if (known >= 0 && at && now - at < 500) {   /* (shown again within half a second of a look: as it was) */
        gui_vlist_changed(grid);
        return;
    }
    mixer_rate = sys ? sys->mixer_rate : 0;
    memcpy(was, st, sizeof st[0] * (size_t)nst);
    nwas = nst, was_at = at;
    n = mon_records(GLOS_STAT_STREAM_LIST, st, sizeof st[0], STR_MAX);
    if (n == 0) {                               /* (none open, or a GLOS before 2.38: an empty room says which) */
        unsigned length = 0, count = 0;
        known = glos_sys_stat(GLOS_STAT_STREAM_LIST, st, 0, &length, &count) != GLOS_E_ARGUMENT;
    } else {
        known = 1;
    }
    nst = n > 0 ? n : 0;
    at = now ? now : 1;
    dt = at - was_at;
    for (i = 0; i < nst; i++) {
        const struct glos_sys_stream *s = &st[i];
        for (k = 0; k < nwas && was[k].id != s->id; k++)
            ;
        have_rate[i] = k < nwas && was_at && dt;
        per_s[i] = have_rate[i] ? (unsigned)((unsigned long long)(s->periods - was[k].periods) * 1000 / dt) : 0;
        draw_meter(meter[i], s->peak);
        if ((k = run_of(s->id)) < 0 && nruns < STR_MAX) {      /* (its count as first seen: not rising) */
            k = nruns++;
            runs[k].id = s->id, runs[k].count = s->underruns, runs[k].rising = 0;
        }
        if (k < 0)
            continue;
        if (s->underruns != runs[k].count) {    /* (more since the look before: rising) */
            runs[k].count = s->underruns, runs[k].rose_at = at;
            if (!runs[k].rising) {
                printf("MONITOR stream %u underrunning\n", s->id);
                fflush(stdout);
            }
            runs[k].rising = 1;
        } else if (runs[k].rising && at - runs[k].rose_at >= RISING_MS) {
            runs[k].rising = 0;
            printf("MONITOR stream %u steady\n", s->id);
            fflush(stdout);
        }
    }
    for (k = 0; k < nruns; k++) {               /* (a stream gone: forgotten) */
        for (i = 0; i < nst && st[i].id != runs[k].id; i++)
            ;
        if (i == nst)
            runs[k--] = runs[--nruns];
    }
    gui_vlist_changed(grid);
    if (!known)
        snprintf(t, sizeof t, "%s", GUI_T("This GLOS doesn't list its sound streams (GLOS's API 2.38 does)."));
    else if (!nst)
        snprintf(t, sizeof t, "%s", GUI_T("Nothing is playing."));
    else if (mixer_rate)
        snprintf(t, sizeof t, nst == 1 ? GUI_T("%d stream; the mixer plays them at %u Hz.")
                                       : GUI_T("%d streams; the mixer plays them at %u Hz."), nst, mixer_rate);
    else
        snprintf(t, sizeof t, nst == 1 ? GUI_T("%d stream.") : GUI_T("%d streams."), nst);
    if (strcmp(gui_get_text(note), t))
        gui_set_text(note, t);
    if (nst != said) {
        said = nst;
        printf("MONITOR streams %d\n", nst);
        fflush(stdout);
    }
}

void sound_page(struct gui_widget *page)
{
    static const struct { const char *head; int width; unsigned flags; } c[COLS] = {
        { GUI_N("Stream"), 192, 0 }, { GUI_N("Format"), 146, 0 }, { GUI_N("Latency"), 54, GUI_COL_RIGHT },
        { GUI_N("Periods/s"), 62, GUI_COL_RIGHT }, { GUI_N("Underruns"), 68, GUI_COL_RIGHT },
        { GUI_N("Volume"), 54, GUI_COL_RIGHT } };    /* (576 pixels: the page's width; the meter in the first column, as
                                           a Level column of its own and the format's bits didn't fit) */
    struct gui_column cols[COLS];
    struct gui_grid_model m;
    int i;
    memset(cols, 0, sizeof cols);
    for (i = 0; i < COLS; i++) {
        cols[i].size = sizeof cols[i];
        cols[i].head = c[i].head;
        cols[i].kind = GUI_CELL_TEXT;
        cols[i].width = c[i].width;
        cols[i].flags = c[i].flags;
    }
    memset(&m, 0, sizeof m);
    m.size = sizeof m;
    m.count = m_count, m.id = m_id, m.cell = m_cell, m.find = m_find;
    grid = gui_grid(page, cols, COLS, &m);
    gui_grow(grid, 1);
    note = gui_label(page, "");
}
