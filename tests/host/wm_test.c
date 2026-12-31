/* Host test for the window manager's core (kernel/wm/wm.c).
 *
 * The composer against a model, with windows as rectangles of colour: after
 * each of thousands of random things done to a set of frameless windows
 * (made, shown, hidden, moved, resized, raised, given the focus, drawn in,
 * removed), the screen as wm_compose() has brought it up to date, one
 * damaged part at a time, must be the picture the model paints from
 * nothing: for every pixel, the topmost shown window that covers it, or the
 * desktop. Then the same with framed windows, the task bar and the pointer
 * against the composer's own picture of everything drawn afresh: nothing
 * that changed may have gone undamaged. Then where a point is in a window,
 * who is next for the focus, the task bar's buttons, and that the memory
 * taken was given back. Last, the demonstration desktop (kernel/wm/demo.c)
 * at each depth, written to build/host/wm-desk-N.png. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glos/api.h"
#include "wm.h"
#include "qdev.h"
#include "png.h"

#include "../../kernel/wm/trayart.h"

void wm_demo(struct wm *m);

static int fails;
#define CHECK(c) do { if (!(c)) { if (fails++ < 20) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static u32 rnd_state = 4711;
static u32 rnd(void) { rnd_state = rnd_state * 1664525u + 1013904223u; return rnd_state >> 8; }
static s32 rin(s32 lo, s32 hi) { return lo + (s32)(rnd() % (u32)(hi - lo + 1)); }

static long held, allocs;
/* With an engine (dev_stores), the desktop's windows' pixels are its, as
   in a card's memory; WM_MEM_RAM's are not. */
static int dev_stores;
static void *dev_mem[64];

static void *h_alloc(u32 n, int kind)
{
    void *p = calloc(1, n ? n : 1);
    u32 i;
    held += n;
    allocs++;
    if (dev_stores && kind == WM_MEM_DESK)
        for (i = 0; i < 64; i++)
            if (!dev_mem[i]) {
                dev_mem[i] = p;
                break;
            }
    return p;
}

static void h_free(void *p, u32 n, int kind)
{
    u32 i;
    (void)kind;
    for (i = 0; i < 64; i++)
        if (dev_mem[i] == p)
            dev_mem[i] = 0;
    held -= n;
    allocs--;
    free(p);
}

static const struct gfx_dev *h_dev(const void *p)
{
    u32 i;
    for (i = 0; i < 64; i++)
        if (p && dev_mem[i] == p)
            return &qdev;
    return 0;
}

static const struct wm_host host = { h_alloc, h_free, h_dev, NULL };

#define SW 160
#define SH 120

static void screen_new(struct gfx_surface *s, const struct gfx_fmt *f, s32 w, s32 h)
{
    u32 pitch = (u32)w * (f->bpp / 8u);
    gfx_init(s, calloc(pitch, (size_t)h), w, h, pitch, f);
}

static int screens_same(const struct gfx_surface *a, const struct gfx_surface *b)
{
    return !memcmp(a->pix, b->pix, a->pitch * (u32)a->h);
}

/* The model's picture: each pixel from the topmost shown window over it. */
static void model(const struct wm *m, struct gfx_surface *out)
{
    struct gfx_rect c;
    s32 x, y;
    for (y = 0; y < m->h; y++)
        for (x = 0; x < m->w; x++) {
            const struct wm_window *w;
            u32 px = gfx_px(&m->fmt, m->look.desk);
            for (w = m->top; w; w = w->below) {
                if (!(w->flags & WF_SHOWN))
                    continue;
                wm_client(m, w, &c);
                if (x >= c.x && y >= c.y && x < c.x + c.w && y < c.y + c.h) {
                    px = gfx_get(&w->store, x - c.x, y - c.y);
                    break;
                }
            }
            if (out->fmt.bpp == 8) out->pix[(u32)y * out->pitch + (u32)x] = (u8)px;
            else if (out->fmt.bpp == 16) *(u16 *)(out->pix + (u32)y * out->pitch + (u32)x * 2) = (u16)px;
            else *(u32 *)(out->pix + (u32)y * out->pitch + (u32)x * 4) = px;
        }
}

static void list_check(const struct wm *m)
{
    const struct wm_window *w;
    u32 n = 0;
    int seen_top = 0;
    for (w = m->bottom; w; w = w->above, n++) {
        CHECK(!w->above || w->above->below == w);
        if (w->flags & WF_TOPMOST)
            seen_top = 1;
        else
            CHECK(!seen_top);                   /* nothing ordinary above a topmost one */
    }
    CHECK(n == m->count && (!m->focus || (m->focus->flags & WF_SHOWN)));
}

/* Random things done to up to 12 windows; framed: with frames, the bar and
   the pointer, and judged against a fresh composition instead of the model.
   theme (2026-12-13): in that built-in theme (its frame, title bar, bevels; fx: with its corners and shadows), not
   the window manager's own look, so that a part drawn again is drawn as the whole would be (Classic's centred
   title was centred in the part being drawn, a second title at the left on Loop A's desktops). */
static void churn_in(const struct gfx_fmt *f, const char *name, int framed, u32 rounds, int dev, const char *theme,
                     int fx)
{
    struct gfx_surface scr, ref;
    struct wm m, *mp = &m;
    struct wm_window *win[12] = { 0 };
    u32 n, bad = 0, composed = 0;
    long before = held;

    screen_new(&scr, f, SW, SH);
    screen_new(&ref, f, SW, SH);
    dev_stores = dev;
    if (dev)
        scr.dev = &qdev;
    wm_init(mp, &host, SW, SH, f);
    if (theme) {
        struct theme_look c;
        theme_look(theme_find(theme), &c);
        wm_theme(mp, &c);
        mp->look.effects = fx;
    }
    if (framed)
        wm_bar(mp, 1);
    for (n = 0; n < rounds && bad < 5; n++) {
        u32 k = rnd() % 12, op = rnd() % 14;
        struct wm_window *w = win[k];
        if (!w) {
            u32 flags = framed ? (rnd() & 1 ? WF_FRAME : 0) | (rnd() % 4 ? 0 : WF_FIXED) | (rnd() % 9 ? 0 : WF_TOPMOST)
                                 | (rnd() % 5 ? 0 : WF_TOOL) : 0;     /* (2026-12-14: tool windows' slim frames) */
            w = win[k] = wm_create(mp, rin(-30, SW - 10), rin(-30, SH - 10), rin(1, 90), rin(1, 70), "A window", flags, 0);
            CHECK(w != 0);
            gfx_fill(&w->store, 0, 0, w->store.w, w->store.h, rnd() & 0xFFFFFF);
            if (rnd() % 4)
                wm_show(mp, w, 1);
        } else switch (op) {
        case 0:
            wm_destroy(mp, w);
            win[k] = 0;
            break;
        case 1:
            wm_show(mp, w, rnd() & 1);
            break;
        case 2: case 3:
            wm_move(mp, w, rin(-40, SW), rin(-40, SH));
            break;
        case 4:
            CHECK(wm_resize(mp, w, rin(1, 100), rin(1, 80)) == 0);
            break;
        case 5:
            wm_raise(mp, w);
            break;
        case 6:
            wm_set_focus(mp, rnd() % 5 ? w : 0);
            break;
        case 7: case 8: {                       /* its owner draws, and says where */
            struct gfx_rect r = { rin(-5, w->store.w), rin(-5, w->store.h), rin(1, 40), rin(1, 30) };
            gfx_fill(&w->store, r.x, r.y, r.w, r.h, rnd() & 0xFFFFFF);
            wm_damage(mp, w, rnd() % 6 ? &r : 0);
            if (!(rnd() % 6))                   /* (all of it: so whatever it drew before is covered too) */
                wm_damage(mp, w, 0);
            break;
        }
        case 9:
            if (framed)
                wm_title(mp, w, rnd() & 1 ? "Another name for it" : "x");
            break;
        case 12:                                /* its state: minimised, maximised, full screen, snapped, back */
            CHECK(wm_state(mp, w, (int)(rnd() % 7)) == 0);
            break;
        case 13:
            if (framed)
                wm_cursor(mp, (int)(rnd() % WC_COUNT), 0);
            break;
        case 10:
            if (framed && (rnd() & 1)) {
                wm_pointer(mp, rin(-5, SW + 5), rin(-5, SH + 5), rnd() % 4 != 0);
            } else if (framed) {                /* the outline of a move or a new size */
                struct gfx_rect g = { rin(-40, SW), rin(-40, SH), rin(1, 150), rin(1, 120) };
                int sized = rnd() % 3;          /* (2.18: with its size in steps in its middle, or none) */
                wm_ghost_sized(mp, rnd() % 3 ? &g : 0, sized == 0 ? "" : sized == 1 ? "80x25" : "132x43");
            }
            break;
        default:
            if (framed)
                wm_bar_text(mp, rnd() & 1 ? "09:15" : "23:59", rnd() & 1 ? "ssh" : "");
            if (dev && rnd() % 3 == 0)          /* (into the system's memory and back: the pixels go with it) */
                CHECK(wm_store_again(mp, w, rnd() & 1 ? WM_MEM_RAM : WM_MEM_DESK) == 0);
        }
        list_check(mp);
        if (rnd() % 3)                          /* (not after every one: damage adds up) */
            continue;
        composed += (u32)wm_compose(mp, &scr);
        if (dev)
            qdev_sync();
        CHECK(mp->dirty.n == 0);
        if (framed) {
            struct gfx_region none = mp->dirty;
            wm_damage_all(mp);
            mp->bottom_up = 1;                  /* (2026-12-31) with effects: bottom up alone, as before the top-down
                                                   pass, the picture that pass must come to */
            wm_compose(mp, &ref);
            mp->bottom_up = 0;
            mp->dirty = none;
        } else {
            model(mp, &ref);
        }
        if (!screens_same(&scr, &ref)) {
            s32 x, y;
            for (y = 0; y < SH; y++)
                for (x = 0; x < SW; x++)
                    if (gfx_get(&scr, x, y) != gfx_get(&ref, x, y)) {
                        printf("FAIL wm %s%s%s%s%s%s: after %u things (the last: %u on window %u) pixel %d,%d is %x, should be %x\n",
                               name, framed ? " framed" : "", dev ? " engine" : "", theme ? " " : "", theme ? theme : "",
                               fx ? " effects" : "", n + 1, op, k, x, y, gfx_get(&scr, x, y), gfx_get(&ref, x, y));
                        y = SH;
                        break;
                    }
            memcpy(scr.pix, ref.pix, scr.pitch * (u32)scr.h);
            bad++;
            fails++;
        }
    }
    for (n = 0; n < 12; n++)
        if (win[n])
            wm_destroy(mp, win[n]);
    wm_bar(mp, 0);
    dev_stores = 0;
    CHECK(mp->count == 0 && held == before);
    printf("wm %s%s%s: %u things, %u compositions\n", name, framed ? " framed" : "", dev ? " engine" : "", rounds,
           composed);
    free(scr.pix), free(ref.pix);
}

/* (2026-12-12, the theme overhaul; GLOS's review) With effects on, a window's rounded-off corner and its shadow show
   what is beneath, and a press there is that's: hit-testing on the frame's rectangle less the cut-off corners. The
   damage grows by the shadow and the corner; the shadow is drawn beside the frame, never on it. */
static void churn(const struct gfx_fmt *f, const char *name, int framed, u32 rounds, int dev)
{
    churn_in(f, name, framed, rounds, dev, 0, 0);
}

/* (2026-12-14, the owner's) A tool window's slim frame and a fixed window's thinner border, in each theme: the
   client where the frame says, the close box alone, a press on the bar's left its title, the border and WM_GRAB
   outside it a resize (4 pixels with a line), a fixed one never. */
static void tool_frames(void)
{
    unsigned t;
    for (t = 0; t < themes_n; t++) {
        struct wm m;
        struct theme_look c;
        struct wm_window *tool, *fixed;
        struct gfx_rect cl, box;
        int part;
        wm_init(&m, &host, 640, 480, &gfx_fmt565);
        theme_look(&themes[t], &c);
        wm_theme(&m, &c);
        tool = wm_create(&m, 100, 100, 120, 80, "Palette", WF_FRAME | WF_TOOL | WF_NOBAR | WF_NOMIN, 0);
        fixed = wm_create(&m, 300, 100, 120, 80, "Fixed", WF_FRAME | WF_FIXED, 0);
        wm_show(&m, tool, 1), wm_show(&m, fixed, 1);
        wm_client(&m, tool, &cl);
        CHECK(cl.x - tool->frame.x == 1 && cl.y - tool->frame.y == 2 + m.look.tool_title && m.look.tool_title == 13);
        CHECK(wm_hit(&m, tool->frame.x + tool->frame.w - 3, tool->frame.y + 4, &part) == tool && part == WH_CLOSE);
        CHECK(wm_hit(&m, tool->frame.x + tool->frame.w - 3 - 13, tool->frame.y + 4, &part) == tool && part == WH_TITLE);
        CHECK(!wm_can(tool, WH_MAX) && !wm_can(tool, WH_MIN));
        CHECK(wm_hit(&m, tool->frame.x - 3, tool->frame.y + 40, &part) == tool && (part & WH_SIZE));
        wm_client(&m, fixed, &cl);
        CHECK(cl.x - fixed->frame.x == (themes[t].border > 1 ? themes[t].border / 2 : themes[t].border));
        CHECK(wm_hit(&m, fixed->frame.x - 2, fixed->frame.y + 40, &part) != fixed || !(part & WH_SIZE));
        (void)box;
        {   /* a picture of the three in this theme (build/host/wm-tool-NAME.png, to look at: not compared) */
            struct gfx_surface scr;
            struct wm_window *plain = wm_create(&m, 40, 220, 160, 90, "Ordinary", WF_FRAME, 0);
            u32 row = 1 + 480 * 3, n;
            u8 *rgb = malloc(row * 340), *out = malloc(PNG_ROWS_MAX(PNG_BLOCK) + PNG_HEAD_MAX);
            struct png png;
            char path[80];
            FILE *fp;
            s32 x, y;
            wm_show(&m, plain, 1);
            wm_move(&m, tool, 230, 230), wm_move(&m, fixed, 40, 30);
            screen_new(&scr, &gfx_fmt565, 640, 480);
            wm_compose(&m, &scr);
            for (y = 0; y < 340; y++) {
                rgb[(u32)y * row] = 0;
                for (x = 0; x < 480; x++) {
                    u32 cc = gfx_rgb(&gfx_fmt565, gfx_get(&scr, x, y));
                    u8 *q = rgb + (u32)y * row + 1 + (u32)x * 3;
                    q[0] = (u8)(cc >> 16), q[1] = (u8)(cc >> 8), q[2] = (u8)cc;
                }
            }
            snprintf(path, sizeof path, "build/host/wm-tool-%s.png", themes[t].name);
            if ((fp = fopen(path, "wb"))) {
                n = png_begin(&png, 480, 340, 24, 0, 0, out);
                fwrite(out, 1, n, fp);
                for (y = 0; y < 340; y += (s32)(PNG_BLOCK / row)) {    /* (PNG_BLOCK's bytes a call) */
                    s32 k = 340 - y < (s32)(PNG_BLOCK / row) ? 340 - y : (s32)(PNG_BLOCK / row);
                    n = png_rows(&png, rgb + (u32)y * row, (u32)k, out);
                    fwrite(out, 1, n, fp);
                }
                fclose(fp);
            }
            free(rgb), free(out), free(scr.pix);
            wm_destroy(&m, plain);
        }
        wm_destroy(&m, fixed), wm_destroy(&m, tool);
    }
}

static void effects(void)
{
    struct wm m;
    struct wm_window *under, *top;
    struct gfx_surface scr;
    int part;
    wm_init(&m, &host, 320, 240, &gfx_fmt565);
    under = wm_create(&m, 0, 0, 300, 200, "Under", WF_FRAME, 0);
    top = wm_create(&m, 40, 40, 100, 60, "Top", WF_FRAME, 0);
    wm_show(&m, under, 1), wm_show(&m, top, 1);
    m.look.style.corner = 4, m.look.style.shadow = 4;
    CHECK(wm_hit(&m, top->frame.x, top->frame.y, &part) == top);          /* (effects off: the rectangle) */
    m.look.effects = 1;
    CHECK(wm_hit(&m, top->frame.x, top->frame.y, &part) == under);        /* the corner's first pixel: beneath */
    CHECK(wm_hit(&m, top->frame.x + top->frame.w - 1, top->frame.y + top->frame.h - 1, &part) == under);
    CHECK(wm_hit(&m, top->frame.x + 4, top->frame.y, &part) == top);      /* (past the arc: its own) */
    CHECK(wm_hit(&m, top->frame.x, top->frame.y + 4, &part) == top);
    CHECK(wm_hit(&m, top->frame.x + top->frame.w / 2, top->frame.y + 1, &part) == top);
    /* its shadow: a resizable window's grab beside its frame first (a press there sizes it, as ever); past that,
       and beside a fixed window, what is beneath */
    CHECK(wm_hit(&m, top->frame.x + 20, top->frame.y + top->frame.h + 1, &part) == top && (part & WH_SIZE));
    top->flags |= WF_FIXED;
    CHECK(wm_hit(&m, top->frame.x + top->frame.w + 2, top->frame.y + 20, &part) == under);
    CHECK(wm_hit(&m, top->frame.x + 20, top->frame.y + top->frame.h + 2, &part) == under);
    top->flags &= ~WF_FIXED;
    wm_state(&m, top, WS_MAX);                  /* (maximised: no corners) */
    CHECK(wm_hit(&m, top->frame.x, top->frame.y, &part) == top);
    wm_state(&m, top, WS_NORMAL);
    {                                           /* composed, the shadow darkens beside the frame only */
        struct gfx_rect all = { 0, 0, 320, 240 };
        u32 base, shaded, inside;
        screen_new(&scr, &gfx_fmt565, 320, 240);
        wm_damage_all(&m);
        wm_compose(&m, &scr);
        base = gfx_get(&scr, top->frame.x + top->frame.w + 20, top->frame.y + 20);     /* (the window beneath) */
        shaded = gfx_get(&scr, top->frame.x + top->frame.w, top->frame.y + 20);
        inside = gfx_get(&scr, top->frame.x + top->frame.w - 1, top->frame.y + 20);
        CHECK(shaded != base && inside != shaded);
        (void)all;
        free(scr.pix);
    }
    wm_destroy(&m, top), wm_destroy(&m, under);
}

/* (2026-12-31, p4cuda: Notepad shown over TEXCUBE's presented window, listed and on the task bar but undrawn for
   seconds, while the composer, bottom up with effects on, read TEXCUBE's pixels back from the card's memory first) A
   window shown whose app hasn't drawn in it is in the very next composition: its frame as the theme draws it, its
   client area its own pixels (white, a new window's), never what the screen had there (an app's frames presented
   straight to it: here a colour of none of theirs). It is drawn before the window beneath it, whose client area was
   damaged whole in the same turn (TEXCUBE's END outside a present), and nothing of that one is drawn under the new
   window's solid part (its frame less its corners). Each theme, two depths, effects on and off. The window beneath
   keeps its pixels where a spy engine sees each read of them (its sync), and looks at the screen then. */
static struct wm *sf_m;
static struct gfx_surface *sf_scr;
static struct wm_window *sf_new, *sf_under_w;
static int sf_drawn, sf_early, sf_under;

static int spy_fill(struct gfx_surface *s, const struct gfx_rect *r, unsigned px)
{
    (void)s, (void)r, (void)px;
    return 0;
}

static int spy_copy(struct gfx_surface *d, const struct gfx_rect *r, const struct gfx_surface *s, int sx, int sy)
{
    (void)d, (void)r, (void)s, (void)sx, (void)sy;
    return 0;
}

static int spy_mono(struct gfx_surface *s, const struct gfx_rect *r, int x, int y, const unsigned char *bits, int w,
                    int h, unsigned stride, unsigned fg, unsigned bg)
{
    (void)s, (void)r, (void)x, (void)y, (void)bits, (void)w, (void)h, (void)stride, (void)fg, (void)bg;
    return 0;
}

static void spy_sync(const struct gfx_surface *s)
{
    struct gfx_rect c, at, core;
    s32 r;
    (void)s;
    if (!sf_new)
        return;                                 /* (not looking) */
    sf_drawn++;
    wm_client(sf_m, sf_new, &c);
    if (gfx_get(sf_scr, c.x + c.w / 2, c.y + c.h / 2) != gfx_px(&sf_scr->fmt, 0xFFFFFF))
        sf_early++;                             /* the window beneath drawn before the new one */
    wm_client(sf_m, sf_under_w, &at);           /* (where its pixels land now: its client area in the clip) */
    r = sf_m->look.effects ? sf_m->look.style.corner : 0;
    core = sf_new->frame;
    core.x += r, core.y += r, core.w -= 2 * r, core.h -= 2 * r;
    if (gfx_rect_cut(&at, &sf_scr->clip) && gfx_rect_cut(&at, &core))
        sf_under++;                             /* ... under the new one's solid part */
}

static const struct gfx_dev spy = { spy_fill, spy_copy, spy_mono, spy_sync };

static void shown_first(void)
{
    static const struct gfx_fmt *const fmts[2] = { &gfx_fmt565, &gfx_fmt888 };
    unsigned t, f, fx;
    for (t = 0; t < themes_n; t++)
        for (f = 0; f < 2; f++)
            for (fx = 0; fx < 2; fx++) {
                struct gfx_surface scr, ref;
                struct theme_look c;
                struct wm_window *under, *fresh;
                struct gfx_rect cl;
                struct wm m;
                s32 x, y, r;
                int white = 1;
                wm_init(&m, &host, 320, 240, fmts[f]);
                theme_look(&themes[t], &c);
                wm_theme(&m, &c);
                m.look.effects = (int)fx;
                wm_bar(&m, 1);
                screen_new(&scr, fmts[f], 320, 240);
                screen_new(&ref, fmts[f], 320, 240);
                under = wm_create(&m, 10, 8, 280, 170, "TEXCUBE", WF_FRAME, 0);
                gfx_fill(&under->store, 0, 0, under->store.w, under->store.h, 0xCC2222);
                under->store.dev = &spy;
                wm_show(&m, under, 1);
                wm_set_focus(&m, under);
                wm_compose(&m, &scr);
                fresh = wm_create(&m, 60, 40, 160, 100, "Notepad", WF_FRAME, 0);
                wm_client(&m, fresh, &cl);
                gfx_fill(&scr, fresh->frame.x, fresh->frame.y, fresh->frame.w, fresh->frame.h, 0x22CC22);  /* (frames) */
                wm_show(&m, fresh, 1);                  /* (as desk_win_state: shown, the focus) */
                wm_set_focus(&m, fresh);
                wm_damage(&m, under, 0);
                sf_m = &m, sf_scr = &scr, sf_new = fresh, sf_under_w = under;
                sf_drawn = sf_early = sf_under = 0;
                wm_compose(&m, &scr);
                sf_new = 0;
                r = fx ? m.look.style.corner : 0;      /* (a rounded corner may cut into the client area's own) */
                for (y = 0; y < cl.h; y++)
                    for (x = 0; x < cl.w; x++)
                        if (white && gfx_get(&scr, cl.x + x, cl.y + y) != gfx_px(fmts[f], 0xFFFFFF)
                            && ((cl.x + x >= fresh->frame.x + r && cl.x + x < fresh->frame.x + fresh->frame.w - r)
                                || (cl.y + y >= fresh->frame.y + r && cl.y + y < fresh->frame.y + fresh->frame.h - r))) {
                            printf("shown-first: client %d,%d is %06x\n", x, y,
                                   gfx_rgb(fmts[f], gfx_get(&scr, cl.x + x, cl.y + y)));
                            white = 0;
                        }
                wm_damage_all(&m);
                m.bottom_up = 1;                        /* (bottom up alone: the whole picture, as ever) */
                wm_compose(&m, &ref);
                CHECK(white && screens_same(&scr, &ref));
                CHECK(sf_drawn > 0 && !sf_early && !sf_under);
                if (!white || !screens_same(&scr, &ref) || sf_early || sf_under)
                    printf("FAIL shown-first %s %u bits%s: white %d same %d early %d under %d of %d\n", themes[t].name,
                           fmts[f]->bpp, fx ? " effects" : "", white, screens_same(&scr, &ref), sf_early, sf_under,
                           sf_drawn);
                wm_destroy(&m, fresh), wm_destroy(&m, under);
                wm_bar(&m, 0);
                free(scr.pix), free(ref.pix);
            }
}

static void places(void)
{
    struct wm m;
    struct wm_window *a, *b, *c, *t;
    struct gfx_rect r;
    int part;
    wm_init(&m, &host, 320, 240, &gfx_fmt8);
    wm_bar(&m, 1);
    a = wm_create(&m, 10, 10, 100, 60, "A", WF_FRAME, 0);
    b = wm_create(&m, 60, 40, 100, 60, "B", WF_FRAME | WF_FIXED, 0);
    c = wm_create(&m, 200, 10, 50, 50, "C", 0, 0);
    wm_show(&m, a, 1), wm_show(&m, b, 1), wm_show(&m, c, 1);
    wm_client(&m, a, &r);
    CHECK(r.x == 11 && r.y == 10 + 2 + 18 && r.w == 100 && r.h == 60 && a->frame.w == 102 && a->frame.h == 60 + 20 + 1);
    CHECK(wm_hit(&m, 5, 5, &part) == 0 && part == WH_NONE);
    CHECK(wm_hit(&m, 12, 32, &part) == a && part == WH_CLIENT);
    CHECK(wm_hit(&m, 50, 15, &part) == a && part == WH_TITLE);
    CHECK(wm_hit(&m, 100, 20, &part) == a && part == WH_CLOSE);         /* its boxes, from the right */
    CHECK(wm_hit(&m, 80, 20, &part) == a && part == WH_MAX);
    CHECK(wm_hit(&m, 60, 20, &part) == a && part == WH_MIN);
    CHECK(wm_hit(&m, 10, 50, &part) == a && part == (WH_SIZE | WD_W));  /* its edges, and 3 pixels outside them */
    CHECK(wm_hit(&m, 7, 50, &part) == a && part == (WH_SIZE | WD_W) && wm_hit(&m, 6, 50, &part) == 0);
    CHECK(wm_hit(&m, 10, 10, &part) == a && part == (WH_SIZE | WD_N | WD_W));
    CHECK(wm_hit(&m, 50, 12, &part) == a && part == (WH_SIZE | WD_N) && wm_hit(&m, 50, 13, &part) == a && part == WH_TITLE);
    CHECK(wm_hit(&m, 40, 92, &part) == a && part == (WH_SIZE | WD_S));
    CHECK(wm_cursor_for(a, WH_SIZE | WD_W) == WC_SIZE_EW && wm_cursor_for(a, WH_SIZE | WD_N) == WC_SIZE_NS
          && wm_cursor_for(a, WH_SIZE | WD_N | WD_W) == WC_SIZE_NWSE && wm_cursor_for(a, WH_GROW) == WC_SIZE_NWSE
          && wm_cursor_for(a, WH_SIZE | WD_N | WD_E) == WC_SIZE_NESW && wm_cursor_for(a, WH_TITLE) == WC_ARROW
          && wm_cursor_for(a, WH_CLIENT) == WC_ARROW);
    CHECK(wm_hit(&m, 100, 50, &part) == b && part == WH_TITLE);         /* b is above a there */
    CHECK(wm_hit(&m, 70, 59, &part) == b && part == WH_BORDER);         /* (the line under its title) */
    CHECK(wm_hit(&m, 62, 70, &part) == b && part == WH_CLIENT);
    wm_raise(&m, a);
    CHECK(wm_hit(&m, 70, 60, &part) == a && part == WH_CLIENT);
    CHECK(wm_hit(&m, 110, 89, &part) == a && part == WH_GROW);
    CHECK(wm_hit(&m, 158, 118, &part) == b && part != WH_GROW);         /* b's size is fixed */
    CHECK(wm_hit(&m, 161, 100, &part) == b && part == WH_BORDER && wm_hit(&m, 163, 100, &part) == 0);
    CHECK(wm_hit(&m, 150, 50, &part) == b && part == WH_CLOSE);         /* (no box to maximise it by) */
    CHECK(wm_hit(&m, 130, 50, &part) == b && part == WH_MIN && !wm_can(b, WH_MAX) && wm_can(a, WH_MAX));
    CHECK(wm_hit(&m, 210, 20, &part) == c && part == WH_CLIENT);
    CHECK(wm_hit(&m, 100, 230, &part) == m.bar && part == WH_CLIENT);
    wm_set_focus(&m, a);                        /* the focus goes round in the order they were made */
    CHECK(m.focus == a && wm_next(&m, a) == b && wm_next(&m, b) == c && wm_next(&m, c) == a && wm_next(&m, 0) == a);
    wm_set_focus(&m, m.bar);
    CHECK(m.focus == a);                        /* (the bar never has it) */
    wm_show(&m, b, 0);
    CHECK(wm_next(&m, a) == c);
    wm_show(&m, b, 1);
    {   /* (two buttons after the Start menu's, half the room each; c has no frame: no button) */
        s32 n = wm_bar_name(&m), half = (320 - n - 110) / 2;
        CHECK(wm_bar_hit(&m, n + 8, 230) == a && wm_bar_hit(&m, n + 8 + half, 230) == b && wm_bar_hit(&m, 20, 230) == 0
              && wm_bar_hit(&m, n + 8 + 2 * half, 230) == 0 && wm_bar_hit(&m, n + 8, 100) == 0);
    }
    /* States. Maximised: the work area, no edges to size it by; back where and as it was. */
    CHECK(wm_state(&m, a, WS_MAX) == 0 && wm_state_of(a) == WS_MAX);
    CHECK(a->frame.x == 0 && a->frame.y == 0 && a->frame.w == 320 && a->frame.h == 220 && a->store.w == 318
          && a->store.h == 220 - 20 - 1 && !wm_can(a, WH_SIZE));
    CHECK(wm_hit(&m, 0, 100, &part) == a && part == WH_BORDER);
    CHECK(wm_state(&m, a, WS_NORMAL) == 0 && a->frame.x == 10 && a->frame.y == 10 && a->store.w == 100 && a->store.h == 60);
    /* Minimised: off the screen, its button still there; the focus's order still has it; back as it was. */
    wm_set_focus(&m, a);
    CHECK(wm_state(&m, a, WS_MAX) == 0 && wm_state(&m, a, WS_MIN) == 0 && wm_state_of(a) == WS_MIN);
    CHECK(!(a->flags & WF_SHOWN) && m.focus == 0 && wm_bar_hit(&m, 70, 230) == a && wm_next(&m, c) == a);
    wm_set_focus(&m, a);
    CHECK(m.focus == 0);                        /* (not while it is minimised) */
    CHECK(wm_state(&m, a, WS_UNMIN) == 0 && wm_state_of(a) == WS_MAX && (a->flags & WF_SHOWN) && a->frame.w == 320);
    CHECK(wm_state(&m, a, WS_MIN) == 0);
    wm_show(&m, a, 0);                          /* hidden while minimised: no button either */
    CHECK(wm_bar_hit(&m, 70, 230) == b && wm_state_of(a) == WS_MAX);
    wm_show(&m, a, 1);
    /* Snapped: half the work area. */
    CHECK(wm_state(&m, a, WS_SNAP_L) == 0 && a->frame.x == 0 && a->frame.w == 160 && a->frame.h == 220);
    CHECK(wm_state(&m, a, WS_SNAP_R) == 0 && a->frame.x == 160 && a->frame.w == 160 && wm_can(a, WH_SIZE));
    /* Full screen: the whole screen, no frame; the bar goes while it has the focus, or another of its owner's. */
    a->owner = &m, c->owner = &m;
    wm_set_focus(&m, b);
    CHECK(wm_state(&m, a, WS_FULL) == 0 && a->frame.w == 320 && a->frame.h == 240 && a->store.w == 320 && a->store.h == 240);
    CHECK((m.bar->flags & WF_SHOWN) && wm_hit(&m, 100, 230, &part) == m.bar);
    wm_set_focus(&m, a);
    CHECK(!(m.bar->flags & WF_SHOWN) && wm_hit(&m, 100, 230, &part) == a && part == WH_CLIENT && !wm_bar_hit(&m, 70, 230));
    wm_set_focus(&m, c);
    CHECK(!(m.bar->flags & WF_SHOWN));
    wm_set_focus(&m, b);
    CHECK(m.bar->flags & WF_SHOWN);
    wm_set_focus(&m, a);
    {   /* Shown as it is (docs/v1/fullscreen-apps.md, F1): full screen and in front, in pixels of its owner's own of
           the screen's size, with nothing of the manager's drawn over the windows. */
        static u8 px[320 * 240], small_px[100 * 60];
        struct gfx_surface ext, small;
        struct gfx_rect g = { 5, 5, 50, 50 };
        u8 hw = m.hw_pointer, ptr = m.pointer;
        s32 px0 = m.px, py0 = m.py;
        gfx_init(&ext, px, 320, 240, 320, &gfx_fmt8);
        gfx_init(&small, small_px, 100, 60, 100, &gfx_fmt8);
        wm_raise(&m, a);
        wm_hw_pointer(&m, 1);
        CHECK(!wm_scanout(&m));                 /* (its pixels are the manager's own) */
        wm_ext(&m, a, &small);                  /* (not of its size: not taken at all) */
        CHECK(!a->has_ext && !wm_scanout(&m));
        wm_ext(&m, a, &ext);
        CHECK(wm_scanout(&m) == a);
        wm_hw_pointer(&m, 0);                   /* the pointer drawn by the manager, over it */
        wm_pointer(&m, 10, 10, 1);
        CHECK(!wm_scanout(&m));
        wm_pointer(&m, 10, 10, 0);              /* ... hidden: nothing is drawn */
        CHECK(wm_scanout(&m) == a);
        wm_pointer(&m, 10, 10, 1);
        wm_hw_pointer(&m, 1);                   /* ... or the card's own */
        CHECK(wm_scanout(&m) == a);
        wm_ghost(&m, &g);                       /* the outline of a move */
        CHECK(!wm_scanout(&m));
        wm_ghost(&m, 0);
        CHECK(wm_scanout(&m) == a);
        wm_set_focus(&m, b);                    /* the bar is back, over it */
        CHECK(!wm_scanout(&m));
        wm_set_focus(&m, a);
        CHECK(wm_scanout(&m) == a);
        wm_raise(&m, b);                        /* another window in front of it */
        CHECK(!wm_scanout(&m));
        wm_raise(&m, a);
        CHECK(wm_scanout(&m) == a);
        wm_show(&m, a, 0);                      /* not shown */
        CHECK(!wm_scanout(&m));
        wm_show(&m, a, 1);
        wm_raise(&m, a);
        wm_set_focus(&m, a);
        CHECK(wm_scanout(&m) == a);
        wm_ext(&m, a, 0);                       /* its own pixels again */
        CHECK(!wm_scanout(&m));
        wm_pointer(&m, px0, py0, ptr);
        wm_hw_pointer(&m, hw);
    }
    {   /* Full screen at a size of its own (WF_OWNMODE; docs/v1/fullscreen-apps.md, F3): the frame is the screen,
           its pixels keep their size, in the middle, black round them; the black is nothing's to a click; with
           pixels of its owner's own it is the window to show as it is (in a mode of its size: the caller's). */
        static u8 scr_px[320 * 240], own_px[100 * 60];
        struct gfx_surface scr, ext;
        struct gfx_rect cl;
        struct wm_window *o = wm_create(&m, 20, 20, 100, 60, "O", WF_OWNMODE, &m);
        u8 hw = m.hw_pointer;
        int x, y, bad = 0;
        CHECK(o != 0);
        gfx_init(&scr, scr_px, 320, 240, 320, &gfx_fmt8);
        gfx_init(&ext, own_px, 100, 60, 100, &gfx_fmt8);
        memset(o->store.pix, 0x55, (size_t)o->store.pitch * 60);
        wm_show(&m, o, 1);
        wm_raise(&m, o);
        wm_set_focus(&m, o);
        wm_hw_pointer(&m, 1);
        CHECK(wm_state(&m, o, WS_FULL) == 0 && o->frame.x == 0 && o->frame.y == 0 && o->frame.w == 320 && o->frame.h == 240
              && o->store.w == 100 && o->store.h == 60);
        wm_client(&m, o, &cl);
        CHECK(cl.x == 110 && cl.y == 90 && cl.w == 100 && cl.h == 60);
        CHECK(wm_hit(&m, 5, 5, &part) == o && part == WH_NONE && wm_hit(&m, 160, 120, &part) == o && part == WH_CLIENT
              && wm_hit(&m, 215, 100, &part) == o && part == WH_NONE);
        wm_damage_all(&m);
        wm_compose(&m, &scr);
        for (y = 0; y < 240; y++)
            for (x = 0; x < 320; x++) {
                int in = x >= 110 && x < 210 && y >= 90 && y < 150;
                if (scr_px[y * 320 + x] != (in ? 0x55 : (u8)gfx_px(&scr.fmt, 0x000000)))
                    bad++;
            }
        CHECK(bad == 0);
        CHECK(!wm_scanout(&m));                 /* (its pixels are the manager's) */
        wm_ext(&m, o, &ext);
        CHECK(o->has_ext && wm_scanout(&m) == o);
        CHECK(wm_state(&m, o, WS_NORMAL) == 0 && o->frame.x == 20 && o->frame.y == 20 && o->store.w == 100 && o->store.h == 60);
        wm_client(&m, o, &cl);
        CHECK(cl.x == 20 && cl.y == 20 && !wm_scanout(&m));
        wm_hw_pointer(&m, hw);
        wm_destroy(&m, o);
        wm_set_focus(&m, a);
    }
    wm_screen(&m, 400, 300, &gfx_fmt8);         /* another screen: it fills that one */
    CHECK(a->frame.w == 400 && a->store.h == 300 && !(m.bar->flags & WF_SHOWN));
    wm_screen(&m, 320, 240, &gfx_fmt8);
    CHECK(wm_state(&m, a, WS_NORMAL) == 0 && a->frame.x == 10 && a->store.w == 100 && (m.bar->flags & WF_SHOWN));
    a->owner = 0, c->owner = 0;
    /* Limits. */
    {
        s32 lw, lh, hw, hh;
        wm_limits(&m, a, &lw, &lh, &hw, &hh);
        CHECK(lw == 80 && lh == 40 && hw == 4096 && hh == 4096);
        a->min_w = 120, a->max_h = 30;
        wm_limits(&m, a, &lw, &lh, &hw, &hh);
        CHECK(lw == 120 && hh == 40);           /* (never below the least) */
    }
    /* Families: a window in front of the one it belongs to, raised and minimised with it; a modal one keeps its
       parent from the focus. */
    {
        struct wm_window *d = wm_create(&m, 30, 30, 60, 40, "D", WF_FRAME | WF_NOBAR | WF_NOMIN, 0), *v;
        int da = 0, seen_a = 0;
        d->parent = a->id;
        wm_show(&m, d, 1);
        wm_set_focus(&m, b);
        wm_set_focus(&m, a);                    /* a comes to the front: d with it, in front of a */
        for (v = m.bottom; v; v = v->above) {
            if (v == a) seen_a = 1;
            if (v == d) da = seen_a;
        }
        CHECK(da && m.focus == a && d->above == m.bar);
        CHECK(wm_modal_for(&m, a) == 0);
        d->flags |= WF_MODAL;
        CHECK(wm_modal_for(&m, a) == d && wm_modal_for(&m, b) == 0);
        wm_set_focus(&m, b);
        wm_set_focus(&m, a);                    /* the focus asked for a: d has it */
        CHECK(m.focus == d);
        wm_raise(&m, d);                        /* (d's family: a under it, both over b) */
        for (v = m.bottom, seen_a = da = 0; v; v = v->above) {
            if (v == b) da = seen_a;            /* (b seen after a: wrong) */
            if (v == a) seen_a = 1;
        }
        CHECK(!da);
        CHECK(wm_state(&m, a, WS_MIN) == 0 && !(d->flags & WF_SHOWN) && (d->flags & WF_WITH) && !wm_modal_for(&m, a));
        CHECK(wm_state(&m, a, WS_UNMIN) == 0 && (d->flags & WF_SHOWN) && !(d->flags & WF_WITH));
        CHECK(wm_state(&m, a, WS_MIN) == 0);
        wm_show(&m, d, 1);                      /* shown by its owner meanwhile: not hidden-with any more */
        CHECK(wm_state(&m, a, WS_UNMIN) == 0 && (d->flags & WF_SHOWN));
        wm_destroy(&m, d);
        d = wm_create(&m, 30, 30, 60, 40, "D", WF_FRAME, 0);
        d->parent = a->id;
        wm_destroy(&m, a);                      /* the parent gone: its own */
        CHECK(d->parent == 0);
        a = d;
        wm_show(&m, a, 1);
    }
    /* On top: above the ordinary ones, and back among them. */
    wm_topmost(&m, c, 1);
    wm_raise(&m, a);
    CHECK(c->above == 0 || (c->above->flags & WF_TOPMOST));
    {
        struct wm_window *v;
        int over = 0;
        for (v = a->above; v; v = v->above)
            over |= v == c;
        CHECK(over);
        wm_topmost(&m, c, 0);
        wm_raise(&m, a);
        for (v = a->above, over = 0; v; v = v->above)
            over |= v == c;
        CHECK(!over);
    }
    /* A button that asks for attention, until its window has the focus. */
    wm_set_focus(&m, b);
    a->flash = 1, a->progress = 51;
    wm_bar_again(&m);
    wm_set_focus(&m, a);
    CHECK(!a->flash && a->progress == 51);
    CHECK(wm_cursor_for(a, WH_CLIENT) == WC_ARROW);
    a->flags |= WF_HUNG;
    CHECK(wm_cursor_for(a, WH_CLIENT) == WC_BUSY);
    a->flags &= ~(u32)WF_HUNG;
    t = wm_create(&m, 0, 0, 20, 20, "T", WF_TOPMOST, 0);
    wm_show(&m, t, 1);
    wm_raise(&m, a);
    CHECK(wm_hit(&m, 5, 5, &part) == t && m.top == t && a->above == m.bar);  /* (a: as high as an ordinary one goes) */
    CHECK(wm_find(&m, a->id) == a && wm_find(&m, 9999) == 0);
    wm_destroy(&m, a), wm_destroy(&m, b), wm_destroy(&m, c), wm_destroy(&m, t);
    wm_bar(&m, 0);
    CHECK(m.count == 0 && m.focus == 0);
}

static u32 crc32(const u8 *p, u32 n)
{
    u32 c = ~0u, k;
    while (n--) {
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
    }
    return ~c;
}

static void desk(const struct gfx_fmt *f, const char *name, s32 w, s32 h, int ptr)
{
    struct gfx_surface s;
    struct wm m;
    struct png png;
    char path[64];
    u32 row = 1 + (u32)w * 3, n;
    u8 *rgb = malloc(row * (size_t)h), *out = malloc(PNG_ROWS_MAX(PNG_BLOCK) + PNG_HEAD_MAX);
    s32 x, y, at = 0;
    FILE *fp;
    screen_new(&s, f, w, h);
    wm_init(&m, &host, w, h, f);
    {                                           /* (2026-12-12) in the theme Loop A's desk suite has: Classic, a fresh
                                                   GLOS's (effects off there: Loop A's PCs have no CPURATE.EXE, so none is rated) */
        struct theme_look c;
        theme_look(theme_find(THEME_DEFAULT), &c);
        wm_theme(&m, &c);
    }
    wm_demo(&m);
    {                                           /* GLOS's own network icon, as the PCs of Loop A's desk suite */
        u32 px[256];                            /* have it in the tray (they have an address: desktray.c) */
        trayart_picture(px, art_net, m.look.bar_text);
        wm_tray_add(&m, px);
    }
    if (ptr)                                    /* (wm-desk-ptr-N: with the pointer at 200,150) */
        wm_pointer(&m, 200, 150, 1);
    wm_compose(&m, &s);
    for (y = 0; y < h; y++) {
        rgb[(u32)y * row] = 0;
        for (x = 0; x < w; x++) {
            u32 c = gfx_rgb(f, gfx_get(&s, x, y));
            u8 *p = rgb + (u32)y * row + 1 + (u32)x * 3;
            p[0] = (u8)(c >> 16), p[1] = (u8)(c >> 8), p[2] = (u8)c;
        }
    }
    snprintf(path, sizeof path, "build/host/wm-desk-%s%s.png", ptr ? "ptr-" : "", name);
    if ((fp = fopen(path, "wb"))) {
        n = png_begin(&png, (u32)w, (u32)h, 24, 0, 0, out);
        fwrite(out, 1, n, fp);
        while (at < h) {
            s32 rows = (s32)(PNG_BLOCK / row) < h - at ? (s32)(PNG_BLOCK / row) : h - at;
            n = png_rows(&png, rgb + (u32)at * row, (u32)rows, out);
            fwrite(out, 1, n, fp);
            at += rows;
        }
        fclose(fp);
    }
    printf("wm desk %s%s %dx%d crc=%08x\n", ptr ? "ptr-" : "", name, w, h, crc32(rgb, row * (u32)h));
    free(rgb), free(out), free(s.pix);
}

/* The pointer as the card's cursor shows it (wm_pointer_masks, drawn here
   as the monitor would) is the pointer the composer draws (M7 step F). */
static void cursor_masks(const struct gfx_fmt *f, const char *name)
{
    struct gfx_surface a, b;
    struct wm m;
    u8 and_mask[512], xor_mask[512];
    s32 x, y, px, py, hx, hy;
    int shape;
    screen_new(&a, f, SW, SH);
    screen_new(&b, f, SW, SH);
    wm_init(&m, &host, SW, SH, f);
    wm_bar(&m, 1);
    for (shape = 0; shape < WC_COUNT; shape++) {
        const struct wm_cursor *c = wm_cursor_shape(shape);
        u32 gen = m.cursor_gen;
        wm_hw_pointer(&m, 0);
        wm_cursor(&m, shape, 0);
        CHECK(shape == WC_ARROW || m.cursor_gen == gen + 1);
        CHECK(c->w > 0 && c->h > 0 && c->w <= 32 && c->h <= 32 && c->hx < c->w && c->hy < c->h);
        wm_pointer(&m, SW / 3 + shape, SH / 4, 1);
        wm_damage_all(&m);
        wm_compose(&m, &a);
        wm_hw_pointer(&m, 1);
        wm_damage_all(&m);
        wm_compose(&m, &b);
        CHECK(!screens_same(&a, &b));           /* (the pointer is gone from it) */
        wm_pointer_masks(&m, and_mask, xor_mask, &hx, &hy);
        CHECK(hx == c->hx && hy == c->hy);
        px = m.px - hx, py = m.py - hy;
        for (y = 0; y < 64; y++)
            for (x = 0; x < 64; x++) {
                u8 bit = (u8)(0x80 >> (x & 7));
                if (!(and_mask[y * 8 + x / 8] & bit) && px + x < SW && py + y < SH)
                    gfx_fill(&b, px + x, py + y, 1, 1, xor_mask[y * 8 + x / 8] & bit ? 0xFFFFFF : 0x000000);
                CHECK(!(and_mask[y * 8 + x / 8] & bit) || !(xor_mask[y * 8 + x / 8] & bit));     /* (none inverted) */
            }
        if (!screens_same(&a, &b)) {
            printf("FAIL wm %s: cursor %d's masks are not the pointer drawn\n", name, shape);
            fails++;
        }
    }
    {                                           /* a window's own picture: drawn, and in the masks */
        struct wm_cursor mine;
        memset(&mine, 0, sizeof mine);
        mine.w = 5, mine.h = 3, mine.hx = 2, mine.hy = 1;
        mine.edge[0][0] = 0xF8, mine.edge[2][0] = 0xF8, mine.edge[1][0] = 0x88, mine.fill[1][0] = 0x70;
        wm_hw_pointer(&m, 0);
        wm_cursor(&m, WC_CUSTOM, &mine);
        wm_damage_all(&m);
        wm_compose(&m, &a);
        CHECK(gfx_rgb(f, gfx_get(&a, m.px, m.py)) == gfx_rgb(f, gfx_px(f, 0xFFFFFF)));        /* its hot spot: white */
        CHECK(gfx_rgb(f, gfx_get(&a, m.px - 2, m.py - 1)) == 0);                              /* its corner: black */
        wm_pointer_masks(&m, and_mask, xor_mask, &hx, &hy);
        CHECK(hx == 2 && hy == 1 && and_mask[0] == 0x07 && xor_mask[8] == 0x70);
        wm_cursor(&m, WC_CUSTOM, 0);            /* (none given: the arrow) */
        CHECK(m.cursor == WC_ARROW);
    }
    {                                           /* the made shapes: point-symmetric, mirrored, turned */
        const struct wm_cursor *ew = wm_cursor_shape(WC_SIZE_EW), *ns = wm_cursor_shape(WC_SIZE_NS);
        const struct wm_cursor *d1 = wm_cursor_shape(WC_SIZE_NWSE), *d2 = wm_cursor_shape(WC_SIZE_NESW);
        CHECK(ew->w == 17 && ew->h == 9 && ns->w == 9 && ns->h == 17 && d1->w == 15 && d1->h == 15 && d2->w == 15);
        for (y = 0; y < 15; y++)
            for (x = 0; x < 15; x++) {
                u8 bit = (u8)(0x80 >> (x & 7)), rbit = (u8)(0x80 >> ((14 - x) & 7));
                CHECK(!(d1->edge[y][x / 8] & bit) == !(d1->edge[14 - y][(14 - x) / 8] & rbit));
                CHECK(!(d1->edge[y][x / 8] & bit) == !(d2->edge[y][(14 - x) / 8] & rbit));
            }
    }
    wm_bar(&m, 0);
    free(a.pix), free(b.pix);
}

/* A window shown inside another (wm_embed, API 2.0's EMBED): bare and the host's, where the host's client area
   has it; what the desk's side is told to make of it as the host moves and changes; let go, it is as it was. */
static void embeds(void)
{
    struct wm m;
    struct wm_window *h, *c, *o;
    struct gfx_rect at = { 10, 5, 80, 50 }, r;
    long before = held;
    s32 cw = 0, ch = 0;
    int part, hs = 0;
    wm_init(&m, &host, 320, 240, &gfx_fmt8);
    h = wm_create(&m, 20, 20, 200, 120, "H", WF_FRAME, 0);
    c = wm_create(&m, 150, 100, 60, 40, "C", WF_FRAME, 0);
    o = wm_create(&m, 5, 5, 30, 30, "O", WF_FRAME, 0);
    CHECK(h && c && o);
    wm_show(&m, h, 1), wm_show(&m, c, 1), wm_show(&m, o, 1);
    CHECK(!wm_embed_where(&m, c, &r, &hs));
    CHECK(wm_embed(&m, c, c, &at) == -1 && wm_embed(&m, c, h, &at) == 0);
    CHECK((c->flags & (WF_EMBED | WF_FRAME | WF_NOBAR | WF_FIXED)) == (WF_EMBED | WF_NOBAR | WF_FIXED) && c->parent == h->id);
    CHECK(c->frame.w == 60 && c->frame.h == 40);        /* (no frame of its own) */
    CHECK(wm_embed_where(&m, c, &r, &hs) && r.x == 21 + 10 && r.y == 20 + 20 + 5 && r.w == 80 && r.h == 50 && hs);
    wm_move(&m, c, r.x, r.y);
    CHECK(wm_resize(&m, c, r.w, r.h) == 0);
    CHECK(wm_hit(&m, r.x + 1, r.y + 1, &part) == c && part == WH_CLIENT);       /* in front of its host */
    CHECK(wm_hit(&m, 22, 41, &part) == h);
    CHECK(wm_next(&m, h) != c && wm_next(&m, o) != c);  /* (not one of Alt-Tab's) */
    CHECK(wm_embed(&m, h, o, &at) == -1 && wm_embed(&m, o, c, &at) == -1);     /* a host with one inside; into one inside */
    wm_set_focus(&m, o);                                /* another in front of both; the host raised: it comes too */
    wm_move(&m, o, r.x - 5, r.y - 5);
    CHECK(wm_hit(&m, r.x + 1, r.y + 1, &part) == o);
    wm_raise(&m, h);
    CHECK(wm_hit(&m, r.x + 1, r.y + 1, &part) == c);
    list_check(&m);
    wm_move(&m, h, 50, 60);                             /* the host moved, then smaller: what is left of the rectangle */
    CHECK(wm_embed_where(&m, c, &r, &hs) && r.x == 51 + 10 && r.y == 60 + 20 + 5 && r.w == 80 && r.h == 50);
    CHECK(wm_resize(&m, h, 60, 30) == 0);
    CHECK(wm_embed_where(&m, c, &r, &hs) && r.w == 50 && r.h == 25);
    at.x = 500;                                         /* (outside it: a pixel at its edge) */
    CHECK(wm_embed(&m, c, h, &at) == 0 && wm_embed_where(&m, c, &r, &hs) && r.x == 51 + 59 && r.w == 1);
    CHECK(wm_state(&m, h, WS_MIN) == 0 && !(c->flags & WF_SHOWN) && (c->flags & WF_WITH));
    CHECK(wm_embed_where(&m, c, &r, &hs) && !hs);
    CHECK(wm_state(&m, h, WS_UNMIN) == 0 && (c->flags & WF_SHOWN) && !(c->flags & WF_WITH));
    wm_unembed(&m, c, &cw, &ch);                        /* let go: as it was, its old size the caller's to give */
    CHECK(cw == 60 && ch == 40 && (c->flags & (WF_EMBED | WF_FRAME | WF_NOBAR | WF_FIXED)) == WF_FRAME && !c->parent);
    CHECK(c->frame.x == 150 && c->frame.y == 100 && wm_resize(&m, c, cw, ch) == 0 && c->frame.w == 62);
    at.x = 10;
    CHECK(wm_embed(&m, c, h, &at) == 0);                /* the host closed: no host */
    wm_destroy(&m, h);
    CHECK(!wm_embed_where(&m, c, &r, &hs));
    wm_unembed(&m, c, &cw, &ch);
    CHECK(cw == 60 && ch == 40 && (c->flags & WF_FRAME) && !(c->flags & WF_EMBED));
    list_check(&m);
    wm_destroy(&m, c);
    wm_destroy(&m, o);
    CHECK(m.count == 0 && m.focus == 0 && held == before);
}

/* The task bar's buttons grouped by program (phase D, D1): when they would be too narrow (auto), always, never; a
   window of the kernel's own (no owner) never is. */
static void groups(void)
{
    struct wm m;
    struct wm_window *a, *b, *c, *k1, *k2;
    int x = 1, y = 2;                           /* (two apps) */
    u32 count;
    s32 left;
    wm_init(&m, &host, 320, 240, &gfx_fmt8);
    wm_bar(&m, 1);
    a = wm_create(&m, 10, 10, 50, 40, "A.TXT - Notepad", WF_FRAME, 0);
    b = wm_create(&m, 20, 20, 50, 40, "Files", WF_FRAME, 0);
    c = wm_create(&m, 30, 30, 50, 40, "B.TXT - Notepad", WF_FRAME, 0);
    a->owner = &x, b->owner = &y, c->owner = &x;
    wm_show(&m, a, 1), wm_show(&m, b, 1), wm_show(&m, c, 1);
    /* The room after the Start menu's button (its word's width: wm_bar_name) and the clock's 110 for three buttons:
       too narrow (a third, under 50), so grouped: Notepad's two at a, then Files, a half each. */
    {
        s32 n = wm_bar_name(&m), room = 320 - n - 110, half = room / 2, third = room / 3;
        CHECK(n > 40 && n < 90 && third < 50);
        CHECK(m.bar_group == WG_AUTO);
        CHECK(wm_bar_entry_at(&m, n + 8, 230, &count, &left) == a && count == 2 && left == n);
        CHECK(wm_bar_entry_at(&m, n + half + 5, 230, &count, &left) == b && count == 1 && left == n + half);
        CHECK(wm_bar_entry_at(&m, n + 2 * half + 5, 230, &count, &left) == 0);
        CHECK(wm_bar_hit(&m, n + 8, 230) == a);
        CHECK(wm_bar_mark(&m, n - 1, 230) && !wm_bar_mark(&m, n, 230));        /* (the Start menu's button) */
        wm_bar_group(&m, WG_NEVER);             /* each its own, a third wide */
        CHECK(wm_bar_entry_at(&m, n + 8, 230, &count, &left) == a && count == 1);
        CHECK(wm_bar_entry_at(&m, n + third + 5, 230, &count, &left) == b && count == 1 && left == n + third);
        CHECK(wm_bar_entry_at(&m, n + 2 * third + 5, 230, &count, &left) == c && count == 1);
    }
    wm_bar_group(&m, WG_AUTO);
    wm_state(&m, a, WS_MIN);                    /* (a minimised window keeps its place in its group) */
    CHECK(wm_bar_entry_at(&m, wm_bar_name(&m) + 8, 230, &count, &left) == a && count == 2);
    wm_state(&m, a, WS_UNMIN);
    wm_screen(&m, 640, 480, &gfx_fmt8);         /* room enough (156 each): auto doesn't group, always does */
    CHECK(wm_bar_entry_at(&m, wm_bar_name(&m) + 8, 470, &count, &left) == a && count == 1);
    CHECK(wm_bar_entry_at(&m, wm_bar_name(&m) + 120 + 5, 470, &count, &left) == b && count == 1);
    wm_bar_group(&m, WG_ALWAYS);
    CHECK(wm_bar_entry_at(&m, wm_bar_name(&m) + 8, 470, &count, &left) == a && count == 2);
    CHECK(wm_bar_entry_at(&m, wm_bar_name(&m) + 120 + 5, 470, &count, &left) == b && count == 1);
    /* The bar at the top (phase D, D1): the work area under it, a maximised window there, a full-screen one the
       whole screen; things open below it. Hidden: nothing taken from the work area; out and in. */
    {
        struct gfx_rect r;
        int below;
        wm_bar_place(&m, 1, 0);
        wm_work(&m, &r);
        CHECK(m.bar && m.bar->frame.y == 0 && r.y == 20 && r.h == 460 && wm_bar_edge(&m, &below) == 20 && below == 1);
        CHECK(wm_bar_entry_at(&m, 70, 10, &count, &left) == a && wm_bar_entry_at(&m, 70, 470, &count, &left) == 0);
        CHECK(wm_state(&m, b, WS_MAX) == 0 && b->frame.y == 20 && b->frame.h == 460);
        wm_bar_place(&m, 0, 0);                 /* back at the bottom: the maximised window follows */
        wm_work(&m, &r);
        CHECK(m.bar->frame.y == 460 && r.y == 0 && r.h == 460 && b->frame.y == 0 && b->frame.h == 460);
        CHECK(wm_bar_edge(&m, &below) == 460 && below == 0);
        wm_bar_place(&m, 0, 1);                 /* hidden: the whole screen is the work area */
        wm_work(&m, &r);
        CHECK(!(m.bar->flags & WF_SHOWN) && r.h == 480 && b->frame.h == 480 && wm_bar_edge(&m, &below) == 480);
        wm_bar_out(&m, 1);
        CHECK((m.bar->flags & WF_SHOWN) && wm_bar_entry_at(&m, 70, 470, &count, &left) == a && b->frame.h == 480);
        wm_bar_out(&m, 0);
        CHECK(!(m.bar->flags & WF_SHOWN));
        wm_bar_place(&m, 0, 0);
        CHECK((m.bar->flags & WF_SHOWN) && b->frame.h == 460);
        CHECK(wm_state(&m, b, WS_NORMAL) == 0);
    }
    /* The tray (phase D, D1): four icons on the bar at most, the first ones added; the rest behind its ^; and the
       count of notifications held back takes its room to their right. */
    {
        struct gfx_rect r, r4;
        u32 ids[8], hidden[8], i;
        for (i = 0; i < 6; i++)
            ids[i] = wm_tray_add(&m, 0);
        CHECK(wm_bar_part(&m, WB_TRAY, ids[0], &r) && wm_bar_part(&m, WB_TRAY, ids[3], &r4) && r4.x == r.x + 60);
        CHECK(!wm_bar_part(&m, WB_TRAY, ids[4], &r));           /* (behind the ^: no place on the bar) */
        CHECK(wm_tray_hit(&m, r4.x + 8, 470) == ids[3] && wm_tray_hidden(&m, hidden, 8) == 2 && hidden[0] == ids[4]
              && hidden[1] == ids[5]);
        CHECK(wm_bar_part(&m, WB_MORE, 0, &r) && wm_tray_hit(&m, r.x + 8, 470) == 0 && wm_tray_picture(&m, ids[5]) != 0);
        CHECK(!wm_bar_part(&m, WB_HELD, 0, &r));
        wm_bar_held(&m, 3);                     /* (its count: the icons move left by its width) */
        CHECK(wm_bar_part(&m, WB_HELD, 0, &r) && r.w > 0 && wm_bar_part(&m, WB_TRAY, ids[3], &r) && r.x < r4.x);
        wm_bar_held(&m, 0);
        wm_tray_remove(&m, ids[0]);
        wm_tray_remove(&m, ids[1]);             /* four left: all on the bar, no ^ */
        CHECK(!wm_bar_part(&m, WB_MORE, 0, &r) && wm_tray_hidden(&m, hidden, 8) == 0 && wm_bar_part(&m, WB_TRAY, ids[5], &r));
        for (i = 2; i < 6; i++)
            wm_tray_remove(&m, ids[i]);
    }
    k1 = wm_create(&m, 40, 40, 50, 40, "Secrets", WF_FRAME, 0);         /* the kernel's own: never grouped */
    k2 = wm_create(&m, 50, 50, 50, 40, "Secrets 2", WF_FRAME, 0);
    wm_show(&m, k1, 1), wm_show(&m, k2, 1);
    CHECK(wm_bar_entry_at(&m, wm_bar_name(&m) + 240 + 5, 470, &count, &left) == k1 && count == 1);
    CHECK(wm_bar_entry_at(&m, wm_bar_name(&m) + 360 + 5, 470, &count, &left) == k2 && count == 1);
    wm_destroy(&m, k1), wm_destroy(&m, k2);
    wm_destroy(&m, a), wm_destroy(&m, b), wm_destroy(&m, c);
    wm_bar(&m, 0);
}

#define BAR_ROWS 20                     /* the task bar's height (wm.c's BAR_H) */

/* (2.40) Where a window's button is on the bar (a group's: its first window's): its first and last pixels across. */
static void button_span(const struct wm *m, const struct wm_window *w, s32 *left, s32 *right)
{
    u32 count;
    s32 x, at;
    *left = *right = -1;
    for (x = 0; x < m->w; x++)
        if (wm_bar_entry_at(m, x, m->bar->frame.y + 10, &count, &at) == w) {
            if (*left < 0)
                *left = x;
            *right = x;
        }
}

/* (2.40) The button of a window whose document isn't saved (WIN MODIFIED): a dot at its right end, in each theme at
   each depth, whatever the button's state: in front (in the focus's text colour), behind, minimised, flashing (in
   the bar's: a minimised button's title has a dimmer colour, a flashing one's the accent), and standing out from
   the button beside it. Nothing else on the screen changes, the bar is damaged where it does, and all of it is as
   it was once saved again. A group's button has the dot if any of its windows has it. And a picture to look at
   (not compared): build/host/wm-bar-unsaved.png, the four themes' bars at 32 bits, every button marked but the
   last. */
static void unsaved(void)
{
    static const struct gfx_fmt *const fmts[3] = { &gfx_fmt8, &gfx_fmt565, &gfx_fmt888 };
    static const char *const titles[5] = { "Notepad - letter.txt", "Paint - sketch.png", "Sound Recorder",
                                           "MIDI Studio - song.mid", "Calculator" };
    u32 row = 1 + 640 * 3;
    u8 *rgb = calloc(row, 4 * BAR_ROWS);
    unsigned t, f, k;
    for (t = 0; t < themes_n; t++)
        for (f = 0; f < 3; f++) {
            struct wm m;
            struct theme_look c;
            struct gfx_surface scr, before, fresh;
            struct wm_window *w[5];
            s32 bar_y, left, right, x, y;
            wm_init(&m, &host, 640, 480, fmts[f]);
            theme_look(&themes[t], &c);
            wm_theme(&m, &c);
            wm_bar(&m, 1);
            wm_bar_group(&m, WG_NEVER);
            for (k = 0; k < 5; k++) {
                w[k] = wm_create(&m, 20 + 30 * (s32)k, 20 + 20 * (s32)k, 160, 100, titles[k], WF_FRAME, 0);
                wm_show(&m, w[k], 1);
            }
            wm_set_focus(&m, w[1]);             /* Paint in front, the recorder minimised, MIDI Studio flashing */
            wm_state(&m, w[2], WS_MIN);
            w[3]->flash = 1;
            wm_bar_again(&m);
            screen_new(&scr, fmts[f], 640, 480);
            screen_new(&before, fmts[f], 640, 480);
            screen_new(&fresh, fmts[f], 640, 480);
            wm_compose(&m, &scr);
            memcpy(before.pix, scr.pix, scr.pitch * 480u);
            bar_y = m.bar->frame.y;
            for (k = 0; k < 4; k++) {
                u32 dot, ink = k == 1 ? m.look.bar_on_text : m.look.bar_text, outside = 0;
                w[k]->modified = 1;
                wm_bar_again(&m);               /* (as the desk does when WIN MODIFIED changes: deskapp.c) */
                wm_compose(&m, &scr);
                button_span(&m, w[k], &left, &right);
                CHECK(left >= 0 && right - left + 3 >= 40);
                for (y = 0; y < 480; y++)
                    for (x = 0; x < 640; x++)
                        if (gfx_get(&scr, x, y) != gfx_get(&before, x, y) && (y < bar_y || x < left || x > right))
                            outside++;
                CHECK(outside == 0);
                dot = gfx_get(&scr, right - 8, bar_y + 10);     /* (its middle: 7 across, 5 in from the edge) */
                if (dot != gfx_px(fmts[f], ink) || gfx_get(&scr, right - 4, bar_y + 10) == dot) {
                    printf("FAIL wm unsaved %s %u bits: button %u's dot %06x (beside it %06x)\n", themes[t].name,
                           fmts[f]->bpp, k, gfx_rgb(fmts[f], dot), gfx_rgb(fmts[f], gfx_get(&scr, right - 4, bar_y + 10)));
                    fails++;
                }
                wm_damage_all(&m);
                wm_compose(&m, &fresh);
                CHECK(screens_same(&scr, &fresh));
                w[k]->modified = 0;
                wm_bar_again(&m);
                wm_compose(&m, &scr);
                CHECK(screens_same(&scr, &before));
            }
            if (fmts[f]->bpp == 32) {           /* the picture: this theme's bar, the first four marked */
                for (k = 0; k < 4; k++)
                    w[k]->modified = 1;
                wm_bar_again(&m);
                wm_compose(&m, &scr);
                for (y = 0; y < BAR_ROWS; y++) {
                    u8 *p = rgb + ((u32)t * BAR_ROWS + (u32)y) * row;
                    p[0] = 0;
                    for (x = 0; x < 640; x++) {
                        u32 cc = gfx_rgb(fmts[f], gfx_get(&scr, x, bar_y + y));
                        p[1 + x * 3] = (u8)(cc >> 16), p[2 + x * 3] = (u8)(cc >> 8), p[3 + x * 3] = (u8)cc;
                    }
                }
            }
            for (k = 0; k < 5; k++)
                wm_destroy(&m, w[k]);
            wm_bar(&m, 0);
            free(scr.pix), free(before.pix), free(fresh.pix);
        }
    {
        u8 *out = malloc(PNG_ROWS_MAX(PNG_BLOCK) + PNG_HEAD_MAX);
        struct png png;
        FILE *fp = fopen("build/host/wm-bar-unsaved.png", "wb");
        s32 y, h = 4 * BAR_ROWS;
        if (fp) {
            u32 n = png_begin(&png, 640, (u32)h, 24, 0, 0, out);
            fwrite(out, 1, n, fp);
            for (y = 0; y < h; y += (s32)(PNG_BLOCK / row)) {
                s32 rows = h - y < (s32)(PNG_BLOCK / row) ? h - y : (s32)(PNG_BLOCK / row);
                n = png_rows(&png, rgb + (u32)y * row, (u32)rows, out);
                fwrite(out, 1, n, fp);
            }
            fclose(fp);
        }
        free(out), free(rgb);
    }
    {                                           /* a group's button (always grouped): the dot while either is marked */
        struct wm m;
        struct gfx_surface scr;
        struct wm_window *a, *b, *o;
        int app;
        s32 left, right, bar_y;
        u32 text;
        wm_init(&m, &host, 640, 480, &gfx_fmt565);
        wm_bar(&m, 1);
        wm_bar_group(&m, WG_ALWAYS);
        a = wm_create(&m, 10, 10, 120, 80, "A.TXT - Notepad", WF_FRAME, 0);
        b = wm_create(&m, 40, 40, 120, 80, "B.TXT - Notepad", WF_FRAME, 0);
        o = wm_create(&m, 70, 70, 120, 80, "Files", WF_FRAME, 0);
        a->owner = b->owner = &app;
        wm_show(&m, a, 1), wm_show(&m, b, 1), wm_show(&m, o, 1);
        wm_set_focus(&m, o);
        screen_new(&scr, &gfx_fmt565, 640, 480);
        wm_compose(&m, &scr);
        button_span(&m, a, &left, &right);
        bar_y = m.bar->frame.y, text = gfx_px(&gfx_fmt565, m.look.bar_text);
        CHECK(left >= 0 && gfx_get(&scr, right - 8, bar_y + 10) != text);      /* ("Notepad (2)" ends short of it) */
        b->modified = 1;
        wm_bar_again(&m);
        wm_compose(&m, &scr);
        CHECK(gfx_get(&scr, right - 8, bar_y + 10) == text);
        a->modified = 1, b->modified = 0;
        wm_bar_again(&m);
        wm_compose(&m, &scr);
        CHECK(gfx_get(&scr, right - 8, bar_y + 10) == text);
        a->modified = 0;
        wm_bar_again(&m);
        wm_compose(&m, &scr);
        CHECK(gfx_get(&scr, right - 8, bar_y + 10) != text);
        wm_destroy(&m, a), wm_destroy(&m, b), wm_destroy(&m, o);
        wm_bar(&m, 0);
        free(scr.pix);
    }
}

/* (2026-12-19) A colour's light, WCAG's (0 to 1), each part taken as the nearest of the palette's six levels (as
   theme_test's: a 16-bit screen's parts are near them). And the ratio of two: 1 to 21. */
static double light_of(u32 rgb)
{
    static const double level[6] = { 0.0, 0.03310, 0.13287, 0.31855, 0.60383, 1.0 };
    return 0.2126 * level[((rgb >> 16 & 255) + 25) / 0x33] + 0.7152 * level[((rgb >> 8 & 255) + 25) / 0x33]
         + 0.0722 * level[((rgb & 255) + 25) / 0x33];
}

static double contrast_of(u32 a, u32 b)
{
    double la = light_of(a), lb = light_of(b);
    return la > lb ? (la + 0.05) / (lb + 0.05) : (lb + 0.05) / (la + 0.05);
}

/* (2026-12-19) The task bar's buttons can be read in every theme at each depth: an ordinary one's title, the one in
   front's, a minimised one's (dimmer than an ordinary one's, still 3:1 on the bar; 7:1 in a high-contrast theme,
   as its every text is), a flashing one's (the look's accent), and a progress bar (the accent too) all 3:1 on what
   they are drawn on at least; a flashing title told from an ordinary one at a glance (their parts' differences
   add up to two of the palette's steps, 66h, or more: Synthwave's mark and Terminal's are too near their bar's
   text, so the accent is their chosen colour, their links'). The count of notifications held back: on the
   accent, in the bar's colour. The colours as the screen has them: inside each button, between its edges, there
   are two (its ground, and its title and picture in one ink). The look's bar_dim and accent on the bar, as the
   desk's pop-ups (deskpop.c: what can't be used, separators) and notifications (deskshell.c: the top line) have
   them, kernel code alone. Until then a minimised title was the inactive title bar's colour, the pop-ups' dim
   parts too, and a flashing one, the held count's ground and a notification's line the close box's: the bar's
   own in Classic, Terminal and Ninety-Eight. */
static u32 parts_apart(u32 a, u32 b)            /* (the parts' differences, added up) */
{
    u32 k, d = 0;
    for (k = 0; k < 24; k += 8)
        d += (a >> k & 255) > (b >> k & 255) ? (a >> k & 255) - (b >> k & 255) : (b >> k & 255) - (a >> k & 255);
    return d;
}

static void bar_inks(void)
{
    static const struct gfx_fmt *const fmts[3] = { &gfx_fmt8, &gfx_fmt565, &gfx_fmt888 };
    static const char *const what[5] = { "ordinary", "in front", "minimised", "flashing", "progress" };
    unsigned t, f, k;
    for (t = 0; t < themes_n; t++)
        for (f = 0; f < 3; f++) {
            const struct gfx_fmt *fm = fmts[f];
            struct wm m;
            struct theme_look c;
            struct gfx_surface scr;
            struct wm_window *w[5];
            u32 ink[5], ground[5], accent, bar;
            double floor = themes[t].flags & GLOS_THEME_CONTRAST ? 7.0 : 3.0;
            s32 bar_y, left, right, x, y;
            wm_init(&m, &host, 640, 480, fm);
            theme_look(&themes[t], &c);
            wm_theme(&m, &c);
            wm_bar(&m, 1);
            wm_bar_group(&m, WG_NEVER);
            for (k = 0; k < 5; k++) {
                w[k] = wm_create(&m, 20 + 30 * (s32)k, 20 + 20 * (s32)k, 160, 100, what[k], WF_FRAME, 0);
                wm_show(&m, w[k], 1);
            }
            wm_set_focus(&m, w[1]);
            wm_state(&m, w[2], WS_MIN);
            w[3]->flash = 1, w[4]->progress = 1 + 50;
            wm_bar_again(&m);
            screen_new(&scr, fm, 640, 480);
            wm_compose(&m, &scr);
            bar_y = m.bar->frame.y;
            accent = gfx_rgb(fm, gfx_px(fm, c.accent));
            bar = gfx_rgb(fm, gfx_px(fm, m.look.bar));
            for (k = 0; k < 5; k++) {
                u32 n = 0, others = 0;
                button_span(&m, w[k], &left, &right);
                ground[k] = gfx_rgb(fm, gfx_get(&scr, right - 4, bar_y + 10)), ink[k] = ground[k];
                for (y = bar_y + 5; y < bar_y + 16; y++)
                    for (x = left + 4; x < right - 3; x++) {
                        u32 p = gfx_rgb(fm, gfx_get(&scr, x, y));
                        if (p == ground[k])
                            continue;
                        if (!n++)
                            ink[k] = p;
                        else if (p != ink[k])
                            others++;
                    }
                CHECK(n > 20 && others == 0);
                if (contrast_of(ink[k], ground[k]) < (k == 2 ? floor : 3.0)) {
                    printf("FAIL wm bar %s %u bits: the %s button's title %06x on %06x, %.2f:1\n", themes[t].name,
                           fm->bpp, what[k], ink[k], ground[k], contrast_of(ink[k], ground[k]));
                    fails++;
                }
            }
            CHECK(ground[2] == bar && ground[3] == bar);
            CHECK(contrast_of(ink[2], bar) < contrast_of(ink[0], bar));         /* (dimmer) */
            CHECK(ink[3] == accent);
            if (ink[3] == ink[0] || parts_apart(ink[3], ink[0]) < 0x66) {
                printf("FAIL wm bar %s %u bits: a flashing title %06x too near an ordinary one %06x\n", themes[t].name,
                       fm->bpp, ink[3], ink[0]);
                fails++;
            }
            if (contrast_of(c.bar_dim, c.bar) < floor || contrast_of(c.accent, c.bar) < 3.0)
                printf("FAIL wm bar %s: the pop-ups' dim parts %06x or the accent %06x on the bar %06x\n",
                       themes[t].name, c.bar_dim, c.accent, c.bar), fails++;
            {                                   /* the count held back: the accent, the digits in the bar's colour */
                struct gfx_rect r;
                u32 n = 0, others = 0;
                wm_bar_held(&m, 7);
                wm_compose(&m, &scr);
                CHECK(wm_bar_part(&m, WB_HELD, 0, &r));
                for (y = bar_y + 5; y < bar_y + 16; y++)
                    for (x = r.x + 3; x < r.x + r.w - 3; x++) {
                        u32 p = gfx_rgb(fm, gfx_get(&scr, x, y));
                        n += p == bar, others += p != bar && p != accent;
                    }
                CHECK(gfx_rgb(fm, gfx_get(&scr, r.x + 3, bar_y + 5)) == accent && n > 10 && others == 0);
            }
            button_span(&m, w[4], &left, &right);
            for (y = bar_y + 16; y < bar_y + 18; y++)   /* the progress bar: along the bottom (where the title's
                                                   descenders don't reach: under its picture) */
                CHECK(gfx_rgb(fm, gfx_get(&scr, left + 2, y)) == accent && gfx_rgb(fm, gfx_get(&scr, left + 17, y)) == accent);
            if (contrast_of(accent, bar) < 3.0) {
                printf("FAIL wm bar %s: the accent %06x on the bar %06x, %.2f:1\n", themes[t].name, accent, bar,
                       contrast_of(accent, bar));
                fails++;
            }
            for (k = 0; k < 5; k++)
                wm_destroy(&m, w[k]);
            wm_bar(&m, 0);
            free(scr.pix);
        }
}

/* (2.18) A size in steps: down to the last whole step, up to the least, down to the most. */
static void steps(void)
{
    CHECK(wm_step_fit(100, 20, 8, 0, 4096) == 100);     /* (on a step: as it is) */
    CHECK(wm_step_fit(107, 20, 8, 0, 4096) == 100);     /* (between: the one below) */
    CHECK(wm_step_fit(108, 20, 8, 0, 4096) == 108);
    CHECK(wm_step_fit(10, 20, 8, 0, 4096) == 20);       /* (below the base: none of them) */
    CHECK(wm_step_fit(30, 20, 8, 80, 4096) == 84);      /* (the least: the first step at or above it) */
    CHECK(wm_step_fit(500, 20, 8, 80, 299) == 292);     /* (the most: the last at or below it) */
    CHECK(wm_step_fit(500, 20, 8, 80, 10) == 20);       /* (a most below the base: the base) */
    CHECK(wm_step_fit(77, 20, 0, 0, 4096) == 77);       /* (no steps: any size) */
}

int main(void)
{
    steps();
    churn(&gfx_fmt8, "8", 0, 30000, 0);
    churn(&gfx_fmt565, "16", 0, 30000, 0);
    churn(&gfx_fmt888, "32", 0, 30000, 0);
    churn(&gfx_fmt8, "8", 1, 30000, 0);
    churn(&gfx_fmt565, "16", 1, 20000, 0);
    churn(&gfx_fmt888, "32", 1, 20000, 0);
    qdev_refuse(3);                             /* (M7 step D: the composer on a screen with an engine) */
    churn(&gfx_fmt8, "8", 1, 20000, 1);
    churn(&gfx_fmt565, "16", 1, 20000, 1);
    churn(&gfx_fmt888, "32", 1, 20000, 1);
    churn(&gfx_fmt565, "16", 0, 20000, 1);
    {                                           /* (2026-12-13) framed, in each built-in theme, with and without effects */
        unsigned t;
        for (t = 0; t < themes_n; t++) {
            churn_in(&gfx_fmt565, "16", 1, 6000, 0, themes[t].name, 0);
            churn_in(&gfx_fmt888, "32", 1, 6000, t & 1, themes[t].name, 1);
        }
        churn_in(&gfx_fmt8, "8", 1, 6000, 0, THEME_DEFAULT, 0);
    }
    places();
    effects();
    shown_first();
    tool_frames();
    groups();
    embeds();
    unsaved();
    bar_inks();
    cursor_masks(&gfx_fmt8, "8");
    cursor_masks(&gfx_fmt565, "16");
    cursor_masks(&gfx_fmt888, "32");
    CHECK(held == 0 && allocs == 0);
    desk(&gfx_fmt8, "8", 640, 480, 0);
    desk(&gfx_fmt565, "16", 640, 480, 0);
    desk(&gfx_fmt888, "32", 640, 480, 0);
    desk(&gfx_fmt888, "32", 640, 480, 1);
    printf("wm_test: %s\n", fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
