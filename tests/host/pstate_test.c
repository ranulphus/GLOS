/* Host test for the present state, the generations and the visible rectangles (kernel/wm/pstate.c; API 2.28's
   DRAW_PRESENT_BEGIN and END, docs/v1/glwin-api.md §4-5). The rectangles are checked against the pixels: random
   windows over a window, on a small screen, each pixel of the content seen or not by brute force; the rectangles
   cover exactly those, overlap nowhere and come top to bottom. */
#include <stdio.h>
#include <string.h>
#include "pstate.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static struct pstate ps;
static unsigned seed = 12345;
static unsigned rnd(unsigned n) { seed = seed * 1103515245u + 12345u; return (seed >> 16) % n; }

static struct pstate_rect R(s32 x, s32 y, s32 w, s32 h) { struct pstate_rect r = { x, y, w, h }; return r; }

static int in(const struct pstate_rect *r, s32 x, s32 y) { return x >= r->x && y >= r->y && x < r->x + r->w && y < r->y + r->h; }

/* The rectangles against the pixels: exactly the visible ones (or, conservative, none that isn't), each once, in
   order. 1 if right. */
#define GW 96
#define GH 72
static int verify(const struct pstate_rect *content, const struct pstate_rect *screen, const struct pstate_rect *over,
                  u32 n, const struct pstate_rect *out, u32 count, int exact)
{
    static unsigned char hits[GH + 64][GW + 64];
    s32 x, y;
    u32 i, j;
    memset(hits, 0, sizeof hits);
    for (i = 0; i < count; i++) {
        if (out[i].w <= 0 || out[i].h <= 0)
            return 0;
        if (i && (out[i].y < out[i - 1].y || (out[i].y == out[i - 1].y && out[i].x <= out[i - 1].x)))
            return 0;                           /* (top to bottom, left to right within a band) */
        for (y = out[i].y; y < out[i].y + out[i].h; y++)
            for (x = out[i].x; x < out[i].x + out[i].w; x++) {
                if (x < -32 || y < -32 || x >= GW + 32 || y >= GH + 32)
                    return 0;
                if (hits[y + 32][x + 32]++)
                    return 0;                   /* (overlap) */
            }
    }
    for (y = -32; y < GH + 32; y++)
        for (x = -32; x < GW + 32; x++) {
            int vis = in(content, x, y) && in(screen, x, y);
            for (j = 0; j < n && vis; j++)
                vis = !in(&over[j], x, y);
            if (hits[y + 32][x + 32] && !vis)
                return 0;                       /* (said to show, and doesn't: never) */
            if (exact && vis && !hits[y + 32][x + 32])
                return 0;
        }
    return 1;
}

static void rects_cases(void)
{
    static struct pstate_rect over[200], out[4096], out2[4096];
    struct pstate_rect screen = R(0, 0, GW, GH), content;
    u64 h = PSTATE_HASH0, h2;
    u32 n, i, t, m;

    /* nothing over it: itself, clipped to the screen */
    content = R(10, 12, 30, 20);
    n = pstate_rects(&ps.sc, &content, &screen, 0, 0, out, 16, &h);
    CHECK(n == 1 && out[0].x == 10 && out[0].y == 12 && out[0].w == 30 && out[0].h == 20);
    content = R(-5, 60, 30, 20);                /* (off the screen's left and bottom) */
    n = pstate_rects(&ps.sc, &content, &screen, 0, 0, out, 16, &h);
    CHECK(n == 1 && out[0].x == 0 && out[0].y == 60 && out[0].w == 25 && out[0].h == 12);
    /* OBSCURED: all of it covered, or off the screen */
    content = R(10, 12, 30, 20);
    over[0] = R(0, 0, 50, 40);
    CHECK(pstate_rects(&ps.sc, &content, &screen, over, 1, out, 16, &h) == 0);
    over[0] = R(10, 12, 15, 20), over[1] = R(25, 12, 15, 20);   /* (by two, edge to edge) */
    CHECK(pstate_rects(&ps.sc, &content, &screen, over, 2, out, 16, &h) == 0);
    content = R(GW, 0, 20, 20);
    CHECK(pstate_rects(&ps.sc, &content, &screen, 0, 0, out, 16, &h) == 0);
    content = R(0, 0, 0, 20);
    CHECK(pstate_rects(&ps.sc, &content, &screen, 0, 0, out, 16, &h) == 0);
    /* a window over the middle: four, top to bottom (above, left, right, below) */
    content = R(10, 10, 40, 30);
    over[0] = R(20, 20, 10, 10);
    n = pstate_rects(&ps.sc, &content, &screen, over, 1, out, 16, &h);
    CHECK(n == 4 && verify(&content, &screen, over, 1, out, n, 1));
    CHECK(out[0].y == 10 && out[0].h == 10 && out[0].w == 40 && out[1].y == 20 && out[1].x == 10 && out[2].x == 30
          && out[3].y == 30 && out[3].h == 10);
    /* over a corner: two (the band beside it, the band below) */
    over[0] = R(40, 0, 30, 20);
    n = pstate_rects(&ps.sc, &content, &screen, over, 1, out, 16, &h);
    CHECK(n == 2 && verify(&content, &screen, over, 1, out, n, 1) && out[0].w == 30 && out[1].w == 40);
    /* ROOM: the count is the same, the first `room` the same rectangles */
    over[0] = R(20, 20, 10, 10);
    h = PSTATE_HASH0;
    n = pstate_rects(&ps.sc, &content, &screen, over, 1, out, 16, &h);
    h2 = PSTATE_HASH0;
    memset(out2, 0x55, sizeof out2[0] * 4);
    m = pstate_rects(&ps.sc, &content, &screen, over, 1, out2, 2, &h2);
    CHECK(m == n && h2 == h && !memcmp(out, out2, 2 * sizeof out[0]) && out2[2].x == 0x55555555);
    m = pstate_rects(&ps.sc, &content, &screen, over, 1, 0, 0, &h2);
    CHECK(m == n);

    /* random: exact against the pixels */
    for (t = 0; t < 3000; t++) {
        u32 no = rnd(12);
        content = R((s32)rnd(GW + 20) - 10, (s32)rnd(GH + 20) - 10, (s32)rnd(70) + 1, (s32)rnd(50) + 1);
        for (i = 0; i < no; i++)
            over[i] = R((s32)rnd(GW + 20) - 10, (s32)rnd(GH + 20) - 10, (s32)rnd(40), (s32)rnd(30));
        h = PSTATE_HASH0;
        n = pstate_rects(&ps.sc, &content, &screen, over, no, out, 4096, &h);
        if (!verify(&content, &screen, over, no, out, n, 1)) {
            printf("FAIL random case %u: content %d,%d %dx%d, %u over, %u rectangles\n", t, content.x, content.y, content.w,
                   content.h, no, n);
            fails++;
            break;
        }
    }
    /* more over it than are taken one by one: never more said to show than does */
    for (t = 0; t < 200; t++) {
        u32 no = PSTATE_OVER + 1 + rnd(100);
        content = R(0, 0, GW, GH);
        for (i = 0; i < no; i++)
            over[i] = R((s32)rnd(GW), (s32)rnd(GH), (s32)rnd(6) + 1, (s32)rnd(6) + 1);
        h = PSTATE_HASH0;
        n = pstate_rects(&ps.sc, &content, &screen, over, no, out, 4096, &h);
        if (!verify(&content, &screen, over, no, out, n, 0)) {
            printf("FAIL many-over case %u: %u over, %u rectangles\n", t, no, n);
            fails++;
            break;
        }
    }
}

/* A generation as BEGIN computes it, for a window with content c under over[0..n) on the view v. */
static u32 gen_of(struct pstate_win *pw, struct pstate_view *v, const struct pstate_rect *over, u32 n)
{
    static struct pstate_rect out[256];
    struct pstate_rect screen = R(0, 0, v->surf_w, v->surf_h);
    u64 h = PSTATE_HASH0;
    u32 k = v->shown ? pstate_rects(&ps.sc, &v->content, &screen, over, n, out, 256, &h) : 0;
    return pstate_gen(pw, pstate_hash(v, k, h));
}

static void gen_cases(void)
{
    struct pstate_view v, base;
    struct pstate_rect over[4];
    struct pstate_win *pw, *pw2;
    u32 g, g2;

    memset(&ps, 0, sizeof ps);
    pw = pstate_win(&ps, 7, 3, 1);
    CHECK(pw && pw->gen == 0 && pstate_win(&ps, 7, 3, 0) == pw);
    CHECK(pstate_win(&ps, 7, 4, 1) == 0);       /* (another app's window by that number: not this record) */
    CHECK(pstate_win(&ps, 8, 3, 0) == 0);
    memset(&base, 0, sizeof base);
    base.content = R(10, 10, 40, 30);
    base.shown = 1;
    base.surf_offset = 0, base.surf_pitch = 2 * 96, base.surf_w = GW, base.surf_h = GH;
    base.surf_format = 16 | 11 << 8 | 5 << 16;
    base.taken = 1;
    over[0] = R(70, 50, 10, 10);                /* (a window elsewhere) */
    v = base;
    g = gen_of(pw, &v, over, 1);
    CHECK(g == 1);
    CHECK(gen_of(pw, &v, over, 1) == g);        /* nothing changed: the same */
    over[0] = R(60, 45, 20, 10);                /* a window moved, but not over this one: the same */
    CHECK(gen_of(pw, &v, over, 1) == g);
    over[0] = R(45, 35, 20, 10);                /* ... over it now: bumped */
    CHECK((g2 = gen_of(pw, &v, over, 1)) == g + 1);
    g = g2;
    over[0] = R(46, 35, 20, 10);                /* ... moved a pixel over it: bumped */
    CHECK((g2 = gen_of(pw, &v, over, 1)) == g + 1);
    g = g2;
    CHECK(gen_of(pw, &v, over, 2 - 1) == g);
    over[1] = R(0, 0, 5, 5);                    /* a second, not over it: the same */
    CHECK(gen_of(pw, &v, over, 2) == g);
#define BUMPS(change) do { v = base; change; g2 = gen_of(pw, &v, over, 1); CHECK(g2 == g + 1); g = g2; \
                           v = base; g2 = gen_of(pw, &v, over, 1); CHECK(g2 == g + 1); g = g2; \
                           CHECK(gen_of(pw, &v, over, 1) == g); } while (0)
    BUMPS(v.content.x++);                       /* moved */
    BUMPS(v.content.y--);
    BUMPS(v.content.w += 8);                    /* resized */
    BUMPS(v.content.h -= 3);
    BUMPS(v.shown = 0);                         /* minimised */
    BUMPS(v.surf_offset = 0x10000);             /* the screen moved in the card's memory */
    BUMPS(v.surf_pitch = 4 * 96);               /* ... its rows, its size, its pixels */
    BUMPS(v.surf_w = GW - 16);
    BUMPS(v.surf_h = GH - 8);
    BUMPS(v.surf_format = 32 | 16 << 8 | 8 << 16);
    BUMPS(v.taken++);                           /* the card taken and given back */
    BUMPS(v.content.x = GW - 20);               /* half off the screen (its rectangles, clipped) */
    /* two windows' generations are their own */
    pw2 = pstate_win(&ps, 9, 3, 1);
    CHECK(pw2 && pw2 != pw && gen_of(pw2, &v, over, 1) == 1 && gen_of(pw, &v, over, 1) == g);
    /* AGAIN: none presented yet; then whether it was drawn since its last END */
    CHECK(pstate_again(pw, 5));
    CHECK(pstate_begin(&ps, 3, 7, g, 5, 100) == 0 && pstate_end(&ps, 3, 7, g) == 0);
    CHECK(!pstate_again(pw, 5) && pstate_again(pw, 6) && pstate_again(pw2, 5));
    /* SAME only for a generation whose rectangles an opened present gave: GLOS_E_ROOM's gen, retried with more
       room, gets them; so does OBSCURED's when the window shows again */
    g2 = gen_of(pw, &v, over, 1);
    CHECK(g2 == g && !pstate_same(pw, g) && !pstate_same(pw, 0));     /* (never given yet) */
    pstate_sent(pw);                            /* (a present opened for it) */
    CHECK(pstate_same(pw, g) && !pstate_same(pw, g + 1) && !pstate_same(pw, 0));
    over[0] = R(20, 15, 10, 10);                /* a window over it: ROOM answered with the new gen ... */
    g2 = gen_of(pw, &v, over, 1);
    CHECK(g2 == g + 1 && !pstate_same(pw, g2) && !pstate_same(pw, g));
    CHECK(gen_of(pw, &v, over, 1) == g2 && !pstate_same(pw, g2));   /* ... retried with it: not SAME, the rectangles */
    pstate_sent(pw);
    CHECK(pstate_same(pw, g2));
    v.shown = 0;                                /* minimised: OBSCURED's gen, nothing given */
    g = gen_of(pw, &v, over, 1);
    CHECK(g == g2 + 1 && !pstate_same(pw, g));
    v.shown = 1;                                /* shown again: neither the OBSCURED gen nor the last given is SAME */
    g2 = gen_of(pw, &v, over, 1);
    CHECK(g2 == g + 1 && !pstate_same(pw, g) && !pstate_same(pw, g2) && !pstate_same(pw, g - 1));
    g = g2;
    /* the front's format: the first END's, kept; a screen of another format after it keeps the app from presenting */
    CHECK(pw->fmt == 0 && pstate_fmt_ok(&ps, 3, 16) && pstate_fmt_ok(&ps, 3, 32));
    CHECK(pstate_fmt(pw, 16) == 16 && pstate_fmt(pw, 32) == 16 && pw->fmt == 16);
    CHECK(pstate_fmt_ok(&ps, 3, 16) && !pstate_fmt_ok(&ps, 3, 32) && pstate_fmt_ok(&ps, 4, 32));
    /* records: the app's go with it; a full table makes no more */
    pstate_win_gone(&ps, 9);
    CHECK(pstate_win(&ps, 9, 3, 0) == 0);
    pstate_app_gone(&ps, 3);
    CHECK(pstate_win(&ps, 7, 3, 0) == 0 && pstate_fmt_ok(&ps, 3, 32));
    for (g = 1; g <= PSTATE_WINDOWS; g++)
        CHECK(pstate_win(&ps, 100 + g, 5, 1) != 0);
    CHECK(pstate_win(&ps, 999, 5, 1) == 0 && pstate_win(&ps, 0, 5, 1) == 0);
    pstate_app_gone(&ps, 5);
    CHECK(pstate_win(&ps, 999, 5, 1) != 0);
}

static void state_cases(void)
{
    memset(&ps, 0, sizeof ps);
    CHECK(!pstate_shut(&ps) && !pstate_holds(&ps, 3));
    /* open, refused calls, closed */
    CHECK(pstate_begin(&ps, 3, 7, 4, 0, 1000) == 0);
    CHECK(pstate_shut(&ps) && pstate_holds(&ps, 3) && !pstate_holds(&ps, 4));
    CHECK(pstate_begin(&ps, 3, 7, 4, 0, 1001) == PS_E_SHUT);    /* a second, by the same app */
    CHECK(pstate_begin(&ps, 4, 9, 1, 0, 1001) == PS_E_SHUT);    /* ... or anyone */
    CHECK(pstate_end(&ps, 3, 7, 5) == PS_E_GEN && pstate_holds(&ps, 3));        /* wrong generation: still open */
    CHECK(pstate_end(&ps, 3, 8, 4) == PS_E_OTHER && pstate_holds(&ps, 3));      /* another window of the app's */
    CHECK(pstate_end(&ps, 4, 7, 4) == PS_E_NONE && pstate_holds(&ps, 3));       /* another app */
    CHECK(pstate_end(&ps, 3, 7, 4) == 0 && !pstate_shut(&ps));
    CHECK(pstate_end(&ps, 3, 7, 4) == PS_E_NONE);                              /* (after OBSCURED: nothing open) */
    /* the limit: 100 ms of ticks, from BEGIN; the tick count wraps */
    CHECK(pstate_begin(&ps, 3, 7, 4, 0, 0xFFFFFFF0u) == 0);
    CHECK(!pstate_expired(&ps, 0xFFFFFFF0u) && !pstate_expired(&ps, 0xFFFFFFF0u + PSTATE_LIMIT - 1));
    CHECK(pstate_expired(&ps, 0xFFFFFFF0u + PSTATE_LIMIT) && pstate_expired(&ps, 0xFFFFFFF0u + 5000));
    CHECK(!pstate_expired(&ps, 0xFFFFFFF0u - 1));                              /* (a stamp a tick ahead) */
    /* ended by the limit (or the app's end): settling, still shut, then done */
    CHECK(pstate_abort(&ps, 4) == 0 && ps.state == PS_OPEN);                   /* (another app's: not this) */
    CHECK(pstate_abort(&ps, 3) == 1 && ps.state == PS_SETTLING);
    CHECK(pstate_shut(&ps) && pstate_holds(&ps, 3) && !pstate_expired(&ps, 0xFFFFFFF0u + 5000));
    CHECK(pstate_begin(&ps, 4, 9, 1, 0, 0) == PS_E_SHUT);
    CHECK(pstate_end(&ps, 3, 7, 4) == PS_E_OTHER);                             /* (END too late: not taken) */
    CHECK(pstate_abort(&ps, 0) == 0);
    pstate_settled(&ps);
    CHECK(!pstate_shut(&ps) && ps.state == PS_NONE);
    pstate_settled(&ps);
    CHECK(ps.state == PS_NONE);
    CHECK(pstate_begin(&ps, 4, 9, 1, 0, 0) == 0 && pstate_abort(&ps, 0) == 1);  /* (0: anyone's) */
}

int main(void)
{
    rects_cases();
    gen_cases();
    state_cases();
    if (fails)
        printf("pstate_test: %d FAILED\n", fails);
    else
        printf("pstate_test: ok\n");
    return fails != 0;
}
