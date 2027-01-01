/* DASHMOCK: the games dashboard's mock screens (docs/v1/apps/dashboard-plan.md, step D0), for the owner's review
 * before anything is built. The Library and the Store drawn by GLOS's own toolkit (sdk/gui) on the host's shim
 * (tests/host/glosshim.c), from made-up data, in the plan's two looks:
 *
 *   flat   8 bits, or a PC that doesn't rate (a 486): plain grounds, square corners, no glow, no gradients in the
 *          ground; covers made at their size (pre-scaled), dithered into the palette's cube by gfx_image;
 *   full   16 and 32 bits on a rated PC (the desktop's effects' rule: kernel/wm/desk.c's FX_RATING): the ground's
 *          gradient and lines, rounded and smoothed corners, the focus's glow.
 *
 * What the toolkit draws by itself today: the labels (scaled TrueType faces, gui_font_scaled), the buttons (styles:
 * flat, rounded, a picture beside the text: Play, the chips, the Quick Launch tiles, the status pills), the boxes,
 * the ground's picture (gui_style_picture). What it can't yet, drawn here in canvases as stand-ins for what the plan
 * adds: the carousel and the Store's rows (the plan's shelf widget), the focus's frame and glow, the wordmark's
 * glow, the pad, network and button icons. Each canvas below says which.
 *
 * (2027-01-01, D1) The frame (header, tabs, footer), the looks, the ground and the pictures in memory are DASH.EXE's
 * own now, apps/dash/look.c, moved there from here as they drew: this prototype draws the Library and the Store
 * inside that frame, with its made-up figures.
 *
 * Covers: nobody's box art. Each is a gradient and a few shapes made here (a motif), with the title written over
 * it; the titles are GLOS's own games and ports' and made-up ones.
 *
 * Host-only: built by `make dash-mock` against the shim, never for GLOS, never in GLOS's image (no APPS entry, no
 * DJGPP rule). Its scripts: tests/host/dashmock/, library.txt and store.txt.
 *
 *   DASHMOCK -screen library|store [-tier flat|full]     (no -tier: the screen's depth and the CPU's rating say)
 *
 * "DASHMOCK ..." lines on stdout (the scripts'). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/glos.h>
#include <glos/gui.h>

#include "../../apps/dash/look.h"

/* (The screen, the look and its colours are the dashboard's own, apps/dash/look.c's dl: by the names this prototype
   first had for them.) */
#define W (dl.w)
#define H (dl.h)
#define full (dl.full)
#define L (dl.c)

static struct gui_window *win;
static int store;                       /* the Store's screen (else the Library's) */

static unsigned rnd_state;
static unsigned rnd(unsigned n)
{
    rnd_state = rnd_state * 1103515245u + 12345u;
    return n ? (rnd_state >> 8) % n : 0;
}

/* ---- covers: a motif each (no game's art) */

enum { M_MOUNTAIN, M_SPACE, M_GRID, M_ISLANDS, M_ROAD, M_ARENA, M_CAVE, M_CIRCUIT, M_SEA, M_MOON, M_DISC };

static void cover(struct pic *p, int motif, unsigned seed)
{
    double w = p->w, h = p->h;
    int i, j;
    rnd_state = seed * 2654435761u + 7;
    switch (motif) {
    case M_MOUNTAIN:                    /* Fall Line: a sky, peaks, a slope of snow, firs, a skier's tracks */
        pic_grad(p, 0, 0, p->w, p->h, 0x2A64C8, 0xB4DCFF);
        pic_tri(p, -0.1 * w, 0.62 * h, 0.3 * w, 0.18 * h, 0.7 * w, 0.62 * h, 0xC4D2E6, 256);
        pic_tri(p, 0.35 * w, 0.62 * h, 0.78 * w, 0.1 * h, 1.2 * w, 0.62 * h, 0xD8E2F0, 256);
        pic_tri(p, 0.22 * w, 0.28 * h, 0.3 * w, 0.18 * h, 0.38 * w, 0.28 * h, 0xFFFFFF, 256);
        pic_tri(p, 0.7 * w, 0.2 * h, 0.78 * w, 0.1 * h, 0.86 * w, 0.2 * h, 0xFFFFFF, 256);
        pic_grad(p, 0, (int)(0.55 * h), p->w, p->h - (int)(0.55 * h), 0xEEF4FF, 0xFFFFFF);
        for (i = 0; i < 14; i++) {
            double x = rnd(1000) / 1000.0 * w, y = (0.6 + rnd(300) / 1000.0) * h, s = (0.05 + rnd(40) / 1000.0) * w;
            pic_tri(p, x - s, y, x, y - 2.2 * s, x + s, y, 0x1E6B3A, 256);
            pic_tri(p, x - 0.8 * s, y - 0.9 * s, x, y - 3 * s, x + 0.8 * s, y - 0.9 * s, 0x2A8048, 256);
        }
        for (j = 0; j < 40; j++)
            pic_blend(p, (int)(0.5 * w + sin(j / 6.0) * 0.12 * w), (int)(0.58 * h + j * 0.008 * h), 0x9DB4D6, 200);
        pic_disc(p, 0.5 * w + sin(40 / 6.0) * 0.12 * w, 0.58 * h + 0.32 * h, 0.025 * w + 1, 0xE0302A, 256);
        break;
    case M_SPACE:                       /* Echoes of the Void: stars, a nebula, a ringed planet */
        pic_grad(p, 0, 0, p->w, p->h, 0x05060F, 0x1C1250);
        for (i = 0; i < 6; i++)
            pic_disc(p, rnd(1000) / 1000.0 * w, rnd(1000) / 1000.0 * h, (0.15 + rnd(200) / 1000.0) * w,
                 i & 1 ? 0x6A2DB8 : 0x1B8FB0, 40);
        for (i = 0; i < (int)(w * h / 90); i++)
            pic_blend(p, (int)rnd((unsigned)p->w), (int)rnd((unsigned)p->h), 0xFFFFFF, 80 + (int)rnd(176));
        pic_disc(p, 0.7 * w, 0.32 * h, 0.2 * w, 0xE07A34, 256);
        pic_disc(p, 0.66 * w, 0.28 * h, 0.14 * w, 0xF4A65A, 160);
        for (j = 0; j < 360; j++) {
            double a = j * M_PI / 180;
            if (sin(a) < 0 && fabs(cos(a)) < 0.55)
                continue;           /* (behind the planet) */
            pic_blend(p, (int)(0.7 * w + cos(a) * 0.34 * w), (int)(0.32 * h + sin(a) * 0.06 * w), 0xF0D6A8, 220);
        }
        break;
    case M_GRID:                        /* Star Patrol: a sunset, a striped sun, a grid to the horizon */
        pic_grad(p, 0, 0, p->w, (int)(0.58 * h), 0x14062E, 0xFF7038);
        pic_disc(p, 0.5 * w, 0.5 * h, 0.26 * w, 0xFFD24A, 256);
        for (j = 0; j < 5; j++)
            pic_fill(p, 0, (int)((0.4 + j * 0.035) * h), p->w, (int)(j * 0.004 * h) + 1,
                 rgb_mix(0x14062E, 0xFF7038, (int)((0.4 + j * 0.035) / 0.58 * 256)));
        pic_grad(p, 0, (int)(0.58 * h), p->w, p->h - (int)(0.58 * h), 0x1A0630, 0x2A0B44);
        for (i = 0; i < 9; i++) {
            double y = 0.58 * h + (h * 0.42) * (i * i) / 64.0;
            pic_line(p, 0, y, w, y, 0xFF3DD2, 200);
        }
        for (i = -8; i <= 8; i++)
            pic_line(p, 0.5 * w + i * 0.04 * w, 0.58 * h, 0.5 * w + i * 0.3 * w, h, 0xFF3DD2, 200);
        pic_tri(p, 0.42 * w, 0.32 * h, 0.5 * w, 0.18 * h, 0.58 * w, 0.32 * h, 0xD8E6F0, 256);
        break;
    case M_ISLANDS:                     /* Pilot Islands: a sky, the sea, islands, a small plane */
        pic_grad(p, 0, 0, p->w, (int)(0.48 * h), 0x3AA4F2, 0xD0EEFF);
        pic_grad(p, 0, (int)(0.48 * h), p->w, p->h - (int)(0.48 * h), 0x1A86C4, 0x0A4878);
        pic_ellipse(p, 0.3 * w, 0.62 * h, 0.26 * w, 0.07 * h, 0xF0D9A0, 256);
        pic_ellipse(p, 0.3 * w, 0.615 * h, 0.23 * w, 0.055 * h, 0x3AA655, 256);
        pic_tri(p, 0.18 * w, 0.62 * h, 0.3 * w, 0.48 * h, 0.42 * w, 0.62 * h, 0x2C8A46, 256);
        pic_ellipse(p, 0.78 * w, 0.78 * h, 0.2 * w, 0.06 * h, 0xF0D9A0, 256);
        pic_ellipse(p, 0.78 * w, 0.775 * h, 0.17 * w, 0.045 * h, 0x46B062, 256);
        pic_ellipse(p, 0.7 * w, 0.55 * h, 0.08 * w, 0.02 * h, 0xF0D9A0, 256);
        pic_tri(p, 0.52 * w, 0.24 * h, 0.82 * w, 0.27 * h, 0.52 * w, 0.29 * h, 0xFFFFFF, 256);
        pic_tri(p, 0.62 * w, 0.27 * h, 0.66 * w, 0.18 * h, 0.7 * w, 0.27 * h, 0xF0F4F8, 256);
        pic_tri(p, 0.62 * w, 0.27 * h, 0.66 * w, 0.36 * h, 0.7 * w, 0.27 * h, 0xC8D4E0, 256);
        pic_disc(p, 0.88 * w, 0.13 * h, 0.06 * w, 0xFFF6C8, 230);
        break;
    case M_ROAD:                        /* Fifth Wheel: fields, a road to the horizon, a lorry */
        pic_grad(p, 0, 0, p->w, (int)(0.36 * h), 0x86CEFF, 0xE0F4FF);
        pic_grad(p, 0, (int)(0.36 * h), p->w, p->h - (int)(0.36 * h), 0x62C04E, 0x2E8A3A);
        pic_tri(p, 0.1 * w, h, 0.47 * w, 0.36 * h, 0.9 * w, h, 0x50565C, 256);
        pic_tri(p, 0.47 * w, 0.36 * h, 0.53 * w, 0.36 * h, 0.9 * w, h, 0x50565C, 256);
        for (j = 0; j < 6; j++) {
            double y0 = 0.4 * h + j * j * 0.018 * h, y1 = y0 + 0.02 * h + j * 0.008 * h;
            pic_tri(p, 0.5 * w - 0.004 * w * (j + 1), y0, 0.5 * w + 0.004 * w * (j + 1), y0, 0.5 * w, y1, 0xF4F4E8, 256);
        }
        for (i = 0; i < 10; i++)
            pic_disc(p, (i & 1 ? 0.85 + rnd(120) / 1000.0 : 0.03 + rnd(120) / 1000.0) * w, (0.42 + rnd(500) / 1000.0) * h,
                 (0.03 + rnd(30) / 1000.0) * w, 0x1F6B2A, 256);
        pic_fill(p, (int)(0.36 * w), (int)(0.62 * h), (int)(0.2 * w), (int)(0.2 * h), 0xF2F2F2);
        pic_fill(p, (int)(0.56 * w), (int)(0.7 * h), (int)(0.1 * w), (int)(0.12 * h), 0xE0302A);
        pic_fill(p, (int)(0.58 * w), (int)(0.72 * h), (int)(0.06 * w), (int)(0.04 * h), 0x9CD6FF);
        pic_disc(p, 0.41 * w, 0.83 * h, 0.03 * w, 0x202020, 256);
        pic_disc(p, 0.52 * w, 0.83 * h, 0.03 * w, 0x202020, 256);
        pic_disc(p, 0.62 * w, 0.83 * h, 0.03 * w, 0x202020, 256);
        break;
    case M_ARENA:                       /* Cushion: an arena's walls, a craft on its cushion */
        pic_grad(p, 0, 0, p->w, p->h, 0x08363C, 0x021418);
        for (i = 0; i < 4; i++) {
            int m = (int)((0.08 + i * 0.09) * w);
            pic_rrect(p, m, m + (int)(0.1 * h), p->w - 2 * m, p->h - 2 * m - (int)(0.2 * h), 6, 2, 0x22D8E8, 200 - i * 40);
        }
        pic_ellipse(p, 0.5 * w, 0.56 * h, 0.17 * w, 0.075 * h, 0x101418, 256);
        pic_ellipse(p, 0.5 * w, 0.52 * h, 0.15 * w, 0.065 * h, 0xF08A28, 256);
        pic_ellipse(p, 0.5 * w, 0.5 * h, 0.06 * w, 0.03 * h, 0xFFE0A0, 256);
        for (i = 0; i < 3; i++)
            pic_fill(p, (int)((0.2 + i * 0.25) * w), (int)(0.78 * h), (int)(0.08 * w), (int)(0.03 * h), 0xFFD84A);
        break;
    case M_CAVE:                        /* Cave Runner (made up): bricks, gems, a lamp */
        pic_grad(p, 0, 0, p->w, p->h, 0x2E1C10, 0x100804);
        for (j = 0; j < 12; j++)
            for (i = -1; i < 8; i++)
                pic_rrect(p, (int)((i + (j & 1) * 0.5) * w / 6), (int)(j * h / 11), (int)(w / 6) - 2, (int)(h / 11) - 2,
                      2, 0, (j + i) % 3 ? 0x40281A : 0x4C3020, 256);
        pic_disc(p, 0.3 * w, 0.4 * h, 0.22 * w, 0xFFB040, 50);
        pic_disc(p, 0.3 * w, 0.4 * h, 0.05 * w, 0xFFE08A, 256);
        for (i = 0; i < 6; i++) {
            double x = (0.15 + rnd(700) / 1000.0) * w, y = (0.5 + rnd(350) / 1000.0) * h, s = 0.04 * w;
            unsigned c = i & 1 ? 0x40E0FF : 0xFFE040;
            pic_tri(p, x - s, y, x, y - s, x + s, y, c, 256);
            pic_tri(p, x - s, y, x, y + 1.4 * s, x + s, y, rgb_mix(c, 0x000000, 70), 256);
        }
        break;
    case M_CIRCUIT:                     /* Robot Factory (made up): traces and a chip */
        pic_grad(p, 0, 0, p->w, p->h, 0x062018, 0x020806);
        for (i = 0; i < 18; i++) {
            double x = rnd(1000) / 1000.0 * w, y = rnd(1000) / 1000.0 * h, x2 = x + (rnd(600) / 1000.0 - 0.3) * w;
            pic_line(p, x, y, x2, y, 0x2EE86F, 170);
            pic_line(p, x2, y, x2, y + (rnd(500) / 1000.0 - 0.25) * h, 0x2EE86F, 170);
            pic_disc(p, x, y, 0.015 * w + 1, 0x7CFFAA, 256);
        }
        pic_fill(p, (int)(0.35 * w), (int)(0.35 * h), (int)(0.3 * w), (int)(0.3 * h), 0x14181C);
        for (i = 0; i < 5; i++) {
            pic_fill(p, (int)((0.37 + i * 0.06) * w), (int)(0.31 * h), (int)(0.02 * w) + 1, (int)(0.04 * h), 0xC8CCD0);
            pic_fill(p, (int)((0.37 + i * 0.06) * w), (int)(0.65 * h), (int)(0.02 * w) + 1, (int)(0.04 * h), 0xC8CCD0);
        }
        break;
    case M_SEA:                         /* Deep Dive (made up): light from above, bubbles, a submarine */
        pic_grad(p, 0, 0, p->w, p->h, 0x0C6CAC, 0x021A30);
        for (i = 0; i < 4; i++)
            pic_tri(p, (0.1 + i * 0.25) * w, 0, (0.2 + i * 0.25) * w, 0, (0.05 + i * 0.3) * w, h, 0xFFFFFF, 22);
        for (i = 0; i < 12; i++)
            pic_ring(p, rnd(1000) / 1000.0 * w, rnd(1000) / 1000.0 * h, (0.01 + rnd(30) / 1000.0) * w + 1, 1, 0xBFEFFF, 180);
        pic_ellipse(p, 0.52 * w, 0.62 * h, 0.26 * w, 0.08 * h, 0xF2C230, 256);
        pic_fill(p, (int)(0.46 * w), (int)(0.5 * h), (int)(0.1 * w), (int)(0.07 * h), 0xF2C230);
        for (i = 0; i < 3; i++)
            pic_disc(p, (0.4 + i * 0.1) * w, 0.62 * h, 0.022 * w + 1, 0x1C4C70, 256);
        break;
    case M_MOON:                        /* Moon Base (made up): a grey world, craters, a dome, the Earth */
        pic_grad(p, 0, 0, p->w, p->h, 0x000000, 0x1C2230);
        for (i = 0; i < (int)(w * h / 120); i++)
            pic_blend(p, (int)rnd((unsigned)p->w), (int)rnd((unsigned)(p->h / 2)), 0xFFFFFF, 60 + (int)rnd(196));
        pic_disc(p, 0.5 * w, 1.55 * h, 1.0 * h, 0x8A909A, 256);
        for (i = 0; i < 6; i++)
            pic_ellipse(p, (0.1 + rnd(800) / 1000.0) * w, (0.66 + rnd(280) / 1000.0) * h, (0.03 + rnd(50) / 1000.0) * w,
                    (0.012 + rnd(20) / 1000.0) * w, 0x6A707A, 256);
        pic_disc(p, 0.62 * w, 0.62 * h, 0.13 * w, 0x7FE0FF, 120);
        pic_disc(p, 0.8 * w, 0.2 * h, 0.09 * w, 0x2C7FD8, 256);
        pic_disc(p, 0.78 * w, 0.18 * h, 0.04 * w, 0x3CB05A, 256);
        break;
    case M_DISC:                        /* Add a game I own: a disc */
        pic_grad(p, 0, 0, p->w, p->h, 0x252C33, 0x14181C);
        pic_disc(p, 0.5 * w, 0.46 * h, 0.3 * fmin(w, h * 1.4), 0xC8D2DC, 256);
        for (i = 0; i < 5; i++)
            pic_ring(p, 0.5 * w, 0.46 * h, (0.1 + i * 0.04) * fmin(w, h * 1.4), 2,
                 (unsigned[]){ 0xFF6A6A, 0xFFD24A, 0x6AFF8A, 0x6AC8FF, 0xC86AFF }[i], 90);
        pic_disc(p, 0.5 * w, 0.46 * h, 0.06 * fmin(w, h * 1.4), 0x14181C, 256);
        pic_disc(p, 0.8 * w, 0.22 * h, 0.09 * fmin(w, h * 1.4), 0x2EE86F, 256);
        pic_fill(p, (int)(0.8 * w - 0.05 * fmin(w, h * 1.4)), (int)(0.22 * h) - 1, (int)(0.1 * fmin(w, h * 1.4)), 3,
             0x0B0E10);
        pic_fill(p, (int)(0.8 * w) - 1, (int)(0.22 * h - 0.05 * fmin(w, h * 1.4)), 3, (int)(0.1 * fmin(w, h * 1.4)),
             0x0B0E10);
        break;
    }
}

/* ---- the made-up data */

struct game {
    const char *title;
    int motif;
    const char *badge;                  /* the Store's: FREE, INSTALLED, DOWNLOAD, IMPORT */
};

/* The Library's carousel (the focus in its middle) and its Quick Launch row: GLOS's own games and ports, and
   made-up titles for the games a user brings from their own disks. */
static const struct game shelf[] = {
    { "Star Patrol", M_GRID, 0 }, { "Cushion", M_ARENA, 0 }, { "Echoes of the Void", M_SPACE, 0 },
    { "Fall Line", M_MOUNTAIN, 0 }, { "Fifth Wheel", M_ROAD, 0 }, { "Pilot Islands", M_ISLANDS, 0 },
    { "Cave Runner", M_CAVE, 0 } };
#define FOCUS 3
static const struct game quick[] = {
    { "Cave Runner", M_CAVE, 0 }, { "Moon Base", M_MOON, 0 }, { "Robot Factory", M_CIRCUIT, 0 },
    { "Deep Dive", M_SEA, 0 }, { "Star Patrol", M_GRID, 0 } };

/* The Store's rows: free first (the owner's decision 2): GLOS's own, ports, freeware and shareware; a game the user
   owns brought in from its disks. No prices: paying is a later step (D7). */
static const struct game row_new[] = {
    { "Fifth Wheel", M_ROAD, "FREE" }, { "Echoes of the Void", M_SPACE, "FREE" }, { "Cushion", M_ARENA, "INSTALLED" },
    { "Fall Line", M_MOUNTAIN, "INSTALLED" }, { "Star Patrol", M_GRID, "FREE" } };
static const struct game row_archive[] = {
    { "Cave Runner", M_CAVE, "DOWNLOAD" }, { "Moon Base", M_MOON, "DOWNLOAD" }, { "Add a game I own", M_DISC, "IMPORT" },
    { "Robot Factory", M_CIRCUIT, "DOWNLOAD" }, { "Deep Dive", M_SEA, "DOWNLOAD" } };

/* The title on a cover: bold, white, its words broken over two lines at most, from the bottom up. */
static void cover_title(struct gfx_surface *s, int x, int y, int w, const struct gfx_font *f, const char *t, int upper)
{
    char buf[64], l1[64], l2[64];
    int i, n = 0, best = -1;
    snprintf(buf, sizeof buf, "%s", t);
    if (upper)
        for (i = 0; buf[i]; i++)
            if (buf[i] >= 'a' && buf[i] <= 'z')
                buf[i] -= 32;
    if (gui_text_w(f, buf) <= w) {
        gui_draw_text(s, x, y - f->height, f, buf, 0xFFFFFF);
        return;
    }
    for (i = 0; buf[i]; i++)            /* (the space whose lines fit and are the most even) */
        if (buf[i] == ' ') {
            int w1, w2;
            memcpy(l1, buf, (size_t)i);
            l1[i] = 0;
            w1 = gui_text_w(f, l1), w2 = gui_text_w(f, buf + i + 1);
            if (w1 <= w && (w2 <= w || best < 0) && (best < 0 || (w1 > w2 ? w1 : w2) < n))
                best = i, n = w1 > w2 ? w1 : w2;
        }
    if (best < 0) {
        gui_text_fit(s, x, y - f->height, w, f, buf, 0xFFFFFF);
        return;
    }
    memcpy(l1, buf, (size_t)best);
    l1[best] = 0;
    snprintf(l2, sizeof l2, "%s", buf + best + 1);
    n = f->height;
    gui_draw_text(s, x, y - 2 * n, f, l1, 0xFFFFFF);
    gui_text_fit(s, x, y - n, w, f, l2, 0xFFFFFF);
}

/* A card: its panel, its cover, the shade under its title; the focus's frame, corner marks and glow. */
static void card(struct pic *p, int x, int y, int w, int h, int pad, const struct game *g, int focused)
{
    struct pic c = pic_new(w - 2 * pad, h - 2 * pad, 0);
    int r = look_s(12);
    if (focused) {
        pic_glow(p, x, y, w, h, r, look_s(26), L.green, 150);
        pic_rrect(p, x, y, w, h, r, 0, L.panel, 256);
        pic_rrect(p, x, y, w, h, r, look_s(3) < 2 ? 2 : look_s(3), L.green, 256);
        {                               /* the corner marks (amber): outside the frame */
            int m = look_s(9), a = look_s(26), t = look_s(3) < 2 ? 2 : look_s(3);
            pic_fill(p, x - m, y - m, a, t, L.amber), pic_fill(p, x - m, y - m, t, a, L.amber);
            pic_fill(p, x + w + m - a, y - m, a, t, L.amber), pic_fill(p, x + w + m - t, y - m, t, a, L.amber);
            pic_fill(p, x - m, y + h + m - t, a, t, L.amber), pic_fill(p, x - m, y + h + m - a, t, a, L.amber);
            pic_fill(p, x + w + m - a, y + h + m - t, a, t, L.amber), pic_fill(p, x + w + m - t, y + h + m - a, t, a, L.amber);
        }
    } else {
        pic_rrect(p, x, y, w, h, r, 0, L.panel, 256);
        pic_rrect(p, x, y, w, h, r, 1, L.line, 256);
    }
    cover(&c, g->motif, (unsigned)(g->title[0] * 31 + g->title[1]));
    pic_paste(p, &c, x + pad, y + pad, r - pad / 2 > 2 ? r - pad / 2 : 2);
    free(c.px);
}

/* (The shade under a title: drawn over the pasted cover, the full look a gradient, the flat a band.) */
static void title_shade(struct pic *p, int x, int y, int w, int h)
{
    int j, i;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            pic_blend(p, x + i, y + j, 0x000000, full ? 210 * j / h : (j > h / 2 ? 256 : 0));
}

/* ---- the Library's carousel (stand-in for the plan's shelf widget: the cards in a row, the focused one larger and
   framed, the row scrolled to keep it in the middle) */

static struct gui_widget *carousel;
static int car_card_w, car_card_h, car_focus_w, car_focus_h, car_gap, car_margin;

static void car_place(int i, int *x, int *y, int *w, int *h)
{
    int cx = W / 2, d = i - FOCUS, k;
    *y = car_margin;
    if (!d) {
        *w = car_focus_w, *h = car_focus_h, *x = cx - car_focus_w / 2;
        return;
    }
    *w = car_card_w, *h = car_card_h, *y = car_margin + (car_focus_h - car_card_h) / 2;
    if (d > 0) {
        *x = cx + car_focus_w / 2 + car_gap;
        for (k = 1; k < d; k++)
            *x += car_card_w + car_gap;
    } else {
        *x = cx - car_focus_w / 2 - car_gap - car_card_w;
        for (k = -1; k > d; k--)
            *x -= car_card_w + car_gap;
    }
}

static void car_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct pic p = look_ground_of(w, GFX_NONE);
    const struct gfx_font *fs = look_font(look_fs(17, 11), 1), *ff = look_font(look_fs(24, 13), 1);
    int i, x, y, cw, ch, pad = look_s(7) < 3 ? 3 : look_s(7);
    for (i = 0; i < (int)(sizeof shelf / sizeof shelf[0]); i++) {
        if (i == FOCUS)
            continue;
        car_place(i, &x, &y, &cw, &ch);
        card(&p, x, y, cw, ch, pad, &shelf[i], 0);
        title_shade(&p, x + pad, y + ch - pad - ch * 2 / 5, cw - 2 * pad, ch * 2 / 5);
    }
    car_place(FOCUS, &x, &y, &cw, &ch);
    card(&p, x, y, cw, ch, pad, &shelf[FOCUS], 1);
    title_shade(&p, x + pad, y + ch - pad - ch * 2 / 5, cw - 2 * pad, ch * 2 / 5);
    look_out(s, w, &p);
    for (i = 0; i < (int)(sizeof shelf / sizeof shelf[0]); i++) {
        const struct gfx_font *f = i == FOCUS ? ff : fs;
        car_place(i, &x, &y, &cw, &ch);
        cover_title(s, w->r.x + x + pad + look_s(12), w->r.y + y + ch - pad - look_s(12), cw - 2 * pad - look_s(20), f,
                    shelf[i].title, 1);
    }
}

static int car_event(struct gui_widget *w, struct gui_ev *e) { return 0; }

/* ---- the Store's rows (the same widget, landscape tiles, a badge each) */

static int tile_w, tile_h, tile_gap, tile_margin;

static void row_draw(struct gui_widget *w, struct gfx_surface *s)
{
    const struct game *row = w->id ? row_archive : row_new;
    int n = 5, i, x, y = tile_margin, r = look_s(10), focus = w->id == 0 ? 0 : -1;
    const struct gfx_font *ft = look_font(look_fs(15, 11), 1), *fb = look_font(look_fs(13, 11), 1);
    struct pic p = look_ground_of(w, GFX_NONE);
    int bw[5], bh = fb->height + look_s(8), top = W < 800;  /* (a small screen's badge at the top: the title has the width) */
    for (i = 0; i < n; i++) {
        struct pic c = pic_new(tile_w, tile_h, 0);
        unsigned col = !strcmp(row[i].badge, "INSTALLED") ? L.white : !strcmp(row[i].badge, "IMPORT") ? L.amber : L.green;
        x = look_s(36) + i * (tile_w + tile_gap);
        if (i == focus)
            pic_glow(&p, x, y, tile_w, tile_h, r, look_s(14), L.green, 150);
        cover(&c, row[i].motif, (unsigned)(row[i].title[0] * 31 + row[i].title[1]));
        pic_paste(&p, &c, x, y, r);
        free(c.px);
        title_shade(&p, x, y + tile_h / 2, tile_w, tile_h / 2);
        pic_rrect(&p, x, y, tile_w, tile_h, r, i == focus ? (look_s(3) < 2 ? 2 : look_s(3)) : 1, i == focus ? L.green : L.line, 256);
        bw[i] = gui_text_w(fb, row[i].badge) + look_s(16);
        pic_rrect(&p, x + tile_w - bw[i] - look_s(10), top ? y + look_s(10) : y + tile_h - bh - look_s(10), bw[i], bh, look_s(5), 0, col, 256);
    }
    look_out(s, w, &p);
    for (i = 0; i < n; i++) {
        x = w->r.x + look_s(36) + i * (tile_w + tile_gap);
        cover_title(s, x + look_s(12), w->r.y + y + tile_h - look_s(12) - (bh - ft->height) / 2,
                    top ? tile_w - look_s(24) : tile_w - bw[i] - look_s(30), ft, row[i].title, 1);
        gui_draw_text(s, x + tile_w - bw[i] - look_s(10) + look_s(8),
                      w->r.y + (top ? y + look_s(10) : y + tile_h - bh - look_s(10)) + (bh - fb->height) / 2, fb, row[i].badge,
                      L.ink);
    }
}

static int row_event(struct gui_widget *w, struct gui_ev *e) { return 0; }

/* ---- the Store's hero picture (its art: a canvas; the panel, its text and buttons: the toolkit's) */

static void hero_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct pic p = pic_new(w->r.w, w->r.h, L.panel), c = pic_new(w->r.w, w->r.h, 0);
    int i, j;
    cover(&c, M_ISLANDS, 77);
    for (j = 0; j < c.h; j++)           /* (its left edge into the panel: the full look fades, the flat cuts) */
        for (i = 0; i < c.w; i++) {
            int a = full ? (i < c.w / 3 ? 256 * i / (c.w / 3) : 256) : 256;
            pic_blend(&p, i, j, c.px[j * c.w + i], a);
        }
    free(c.px);
    look_out(s, w, &p);
}

/* The header and the footer: the dashboard's own (apps/dash/look.c), with made-up figures: the clock's time; the PC's
   processor and sound card by the screen's depth (a 486, a Pentium II, a Pentium III) */
static void header(struct gui_widget *root, int chosen)
{
    static const char *const names[] = { "Library", "Store", "Hardware", "Controllers", "System" };
    struct look_header h;
    look_header(root, names, 5, chosen, 1, 1, "22:42", 0, &h);
}

static void footer(struct gui_widget *root, const char *const *says)
{
    static const char *const cpu[3] = { "CPU: 486DX2 66 MHz", "CPU: Pentium II 350 MHz", "CPU: Pentium III 1.4 GHz" };
    static const char *const audio[3] = { "AUDIO: Sound Blaster 16", "AUDIO: Sound Blaster 16",
                                          "AUDIO: Ensoniq AudioPCI" };
    static struct look_hint hints[3] = { { "A", 0 }, { "X", 0 }, { "B", 0 } };
    int which = dl.bpp == 8 ? 0 : dl.bpp == 16 ? 1 : 2;
    hints[0].rgb = L.green, hints[1].rgb = L.blue, hints[2].rgb = L.red;
    look_footer(root, hints, says, 3, cpu[which], audio[which]);
}

/* A coloured chip (a hardware tag): a flat button, not taken by the keyboard */
static void chip(struct gui_widget *parent, const char *text, unsigned face, unsigned ink)
{
    look_button(parent, text, look_btn_style(face, ink, full ? rgb_mix(face, 0xFFFFFF, 60) : face, look_fs(14, 11), 1, look_s(11), look_s(4)));
}

/* ---- the screens */

static void library(struct gui_widget *root)
{
    struct gui_widget *h;
    int i;
    struct gui_style *ps;
    unsigned *apic;
    int aside = look_fs(26, 15);
    static const char *const says[] = { "Launch", "Config", "Back" };
    header(root, 0);
    gui_space(root, 0, look_s(14));
    car_focus_w = look_s(206), car_focus_h = look_s(292), car_card_w = look_s(150), car_card_h = look_s(214), car_gap = look_s(24);
    car_margin = look_s(18);
    carousel = gui_canvas(root, W, car_focus_h + 2 * car_margin, car_draw, car_event);
    /* Play: a flat rounded button, green, the pad's A beside its text */
    h = gui_hbox(root, 0, 0);
    gui_space(h, 0, 0);
    ps = look_btn_style(L.green, L.ink, L.green, look_fs(22, 12), 1, look_s(28), look_s(9));
    apic = look_button_pic(aside, L.green, L.ink, "A", L.green);
    gui_style_button_pictures(ps, apic, NULL, NULL, NULL, aside, aside);
    look_button(h, "PLAY NATIVE", ps);
    gui_space(h, 0, 0);
    gui_space(root, 0, look_s(16));
    /* the hardware it was made for (the catalogue's tags) */
    h = gui_hbox(root, look_s(10), 0);
    gui_space(h, 0, 0);
    chip(h, "GLOS NATIVE", full ? 0x1E5C34 : 0x336633, L.green);
    chip(h, "VGA 640x480", L.amber, L.ink);
    chip(h, "SOUND BLASTER", L.cyan, L.ink);
    chip(h, "486 OR BETTER", L.white, L.ink);
    chip(h, "32-BIT", L.dark, L.text);
    gui_space(h, 0, 0);
    gui_space(root, 0, look_s(12));
    h = gui_hbox(root, 0, 0);
    gui_space(h, 0, 0);
    look_label(h, "GLOS's own  \xE2\x80\xA2  Sports / Skiing  \xE2\x80\xA2  A GLOS app, full screen  \xE2\x80\xA2  "
          "Played 3 h 20 min", look_fs(17, 11), 0, L.dim, 0);
    gui_space(h, 0, 0);
    gui_space(root, 0, 0);
    /* Quick Launch: the games played last, flat tiles with their covers' small copies beside their titles */
    h = gui_hbox(root, 0, 0);
    gui_space(h, look_s(36), 0);
    look_label(h, "QUICK LAUNCH", look_fs(15, 11), 1, L.dim, -1);
    gui_space(root, 0, look_s(10));
    h = gui_hbox(root, look_s(16), 0);
    gui_space(h, look_s(20), 0);
    for (i = 0; i < (int)(sizeof quick / sizeof quick[0]); i++) {
        int side = look_s(48);
        struct pic c = pic_new(side, side, 0);
        struct gui_style *s = look_btn_style(L.panel, L.text, L.line, look_fs(17, 11), 1, look_s(10), look_s(8));
        struct gui_widget *b;
        cover(&c, quick[i].motif, (unsigned)(quick[i].title[0] * 31 + quick[i].title[1]));
        gui_style_button_pictures(s, c.px, NULL, NULL, NULL, side, side);
        b = look_button(h, quick[i].title, s);
        gui_size(b, look_s(222), look_s(66));
    }
    gui_space(root, 0, look_s(18));
    footer(root, says);
    gui_focus(carousel);
}

static void store_screen(struct gui_widget *root)
{
    struct gui_widget *hero, *left, *h, *v, *c;
    struct gui_style *hs, *ps;
    unsigned *apic;
    int aside = look_fs(24, 15);
    static const char *const says[] = { "Select", "Preview", "Back" };
    header(root, 1);
    gui_space(root, 0, look_s(12));
    /* the featured game: a panel (a styled box) with its text and buttons, and its picture */
    h = gui_hbox(root, 0, 0);
    gui_space(h, look_s(36), 0);
    hero = gui_hbox(h, 0, 0);
    gui_grow(hero, 1);
    gui_space(h, look_s(36), 0);
    hs = gui_style_new();
    gui_style_colour(hs, GLOS_ROLE_FACE, L.panel);
    gui_style_colour(hs, GLOS_ROLE_LINE, L.line);
    gui_style_border(hs, GUI_BORDER_LINE);
    gui_set_style(hero, hs);
    gui_style_unref(hs);
    left = gui_vbox(hero, 0, 0);
    gui_space(left, 0, look_s(16));
    gui_space(left, 0, 0);
    v = gui_hbox(left, 0, 0);
    gui_space(v, look_s(30), 0);
    look_label(v, "PILOT ISLANDS", look_fs(40, 18), 1, L.text, -1);
    gui_space(left, 0, look_s(6));
    v = gui_hbox(left, 0, 0);
    gui_space(v, look_s(32), 0);
    look_label(v, "An open-world flight game  \xE2\x80\xA2  Made for DOS-GL and GLOS", look_fs(17, 11), 0, L.dim, -1);
    gui_space(left, 0, look_s(14));
    v = gui_hbox(left, look_s(8), 0);
    gui_space(v, look_s(32 - 8), 0);
    chip(v, "GLOS NATIVE", full ? 0x1E5C34 : 0x336633, L.green);
    chip(v, "DOS-GL 3D", L.amber, L.ink);
    chip(v, "SB16", L.cyan, L.ink);
    chip(v, "REAL x86", L.dark, L.text);
    gui_space(left, 0, look_s(18));
    v = gui_hbox(left, 0, 0);
    gui_space(v, look_s(32), 0);
    ps = look_btn_style(L.green, L.ink, L.green, look_fs(21, 12), 1, look_s(26), look_s(9));
    apic = look_button_pic(aside, L.green, L.ink, "A", L.green);
    gui_style_button_pictures(ps, apic, NULL, NULL, NULL, aside, aside);
    look_button(v, "GET  \xE2\x80\xA2  FREE", ps);
    if (H >= 600) {                     /* (a small screen leaves the line about its program to the game's page) */
        gui_space(left, 0, look_s(16));
        v = gui_hbox(left, 0, 0);
        gui_space(v, look_s(32), 0);
        look_label(v, "32-bit DOS program (DJGPP)  \xE2\x80\xA2  Pentium II and a Matrox G200 or better", look_fs(15, 11), 0,
              L.dim, -1);
    }
    gui_space(left, 0, 0);
    gui_space(left, 0, look_s(16));
    gui_space(hero, look_s(24), 0);
    gui_grow(gui_canvas(hero, look_s(300), look_s(232), hero_draw, NULL), 1);
    gui_space(root, 0, look_s(16));
    /* the rows */
    tile_w = look_s(206), tile_h = look_s(118), tile_gap = look_s(16), tile_margin = look_s(14);
    h = gui_hbox(root, 0, 0);
    gui_space(h, look_s(36), 0);
    look_label(h, "NEW FOR GLOS && DOS", look_fs(15, 11), 1, L.dim, -1);
    gui_space(root, 0, look_s(2));
    c = gui_canvas(root, W, tile_h + 2 * tile_margin, row_draw, row_event);
    c->id = 0;
    gui_focus(c);
    gui_space(root, 0, look_s(6));
    h = gui_hbox(root, 0, 0);
    gui_space(h, look_s(36), 0);
    look_label(h, "CLASSIC DOS ARCHIVE", look_fs(15, 11), 1, L.dim, -1);
    gui_space(root, 0, look_s(2));
    c = gui_canvas(root, W, tile_h + 2 * tile_margin, row_draw, row_event);
    c->id = 1;
    gui_space(root, 0, 0);
    footer(root, says);
}

int main(int argc, char **argv)
{
    int i, tier = -1;
    if (gui_init(argc, argv) != 0) {
        printf("DASHMOCK no GLOS\n");
        return 1;
    }
    for (i = 1; i < argc; i++)
        if (!strcmp(argv[i], "-screen") && i + 1 < argc)
            store = !strcmp(argv[++i], "store");
        else if (!strcmp(argv[i], "-tier") && i + 1 < argc)
            tier = !strcmp(argv[++i], "full");
    gui_screen_size(&W, &H);
    win = gui_window("Dashboard", W, H, GUI_W_FIXED);
    gui_show(win, 1);
    glos_show(win->id, GLOS_WS_FULL);
    look_init(W, H, (int)win->s.fmt.bpp, tier >= 0 ? tier : win->s.fmt.bpp >= 16 && glos_cpu_rating(NULL) >= 1);
                                        /* (the desktop's effects' rule) */
    look_ground(win->root);
    if (store)
        store_screen(win->root);
    else
        library(win->root);
    gui_step(0);
    printf("DASHMOCK look %dx%dx%d %s\n", W, H, dl.bpp, full ? "full" : "flat");
    printf("DASHMOCK ready %s\n", store ? "store" : "library");
    fflush(stdout);
    gui_run();
    printf("DASHMOCK end\n");
    return 0;
}
