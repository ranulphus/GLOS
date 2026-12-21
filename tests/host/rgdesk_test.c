/* rgdesk_test.c - the desktop's 2D adapter (kernel/gfx/rgdesk.c: gfx.h's struct gfx_dev over RetroGPU's rg_device)
 * against gfx.c's software.
 *
 * The device is a fake, its 2D drawn by RetroGPU's tests/hal/sw2d.c: the model every family's xTWOD is proven exact
 * against on its card. So if a family matches sw2d (its TWODTEST) and this test passes, the desktop drawn through that
 * family equals the desktop drawn by the CPU. Two of everything: a screen and a surface beside it in the fake card's
 * memory (the adapter's), and the same pair in plain memory (the CPU's); random fills, copies within the screen
 * (overlapping), between the card's surfaces, from memory, and 1-bit pictures (clear or transparent), under random
 * clips, at 8, 15, 16 and 32 bits; then every pixel compared. The fake declines some calls (as a family without one
 * of the hooks would), for gfx.c's software to do after a sync. Once more with a ViRGE's limits (gfx_mod's: surfaces
 * 8-byte aligned, pitches a multiple of 8, coordinates below LIM_COORD), drawing into windows at any pixel (their
 * starts moved back to the alignment by rgdesk): the fake counts anything it is handed past them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfxmod.h"
#include "sw2d.h"

static uint8_t *vram;
static uint32_t vram_bytes;
static rg_surface tgt;
static int cx0, cy0, cx1, cy1, synced = 1;
static unsigned long calls[6], declines;
static unsigned rnd = 12345;
#define LIM_COORD 150                           /* (inside the screen's 203: the right of it the CPU's) */
static const struct gfx_mod vlim = { sizeof vlim, 0, 0, 8, 8, 4088, LIM_COORD, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
static int limited;                             /* vlim given to rgdesk_use */
/* (2026-12-18) A module's own pitch rule (the Permedia 2's TI widths): here it refuses one pitch, the off-screen
   surface's, whose drawing is then all the CPU's */
static unsigned pok_refuse;
static int pok(uint32_t pitch_bytes, uint32_t bpp) { (void)bpp; return pitch_bytes != pok_refuse; }
static const struct gfx_mod vpok = { sizeof vpok, 0, 0, 0, 0, 0, 0, pok, 0, 0, 0, 0, 0, 0, 0, 0 };
static unsigned long past_limits;               /* the fake handed a surface or a coordinate past them */

static void lim_xy(int x, int y, int w, int h)
{
    if (limited && (x < 0 || y < 0 || x + w > LIM_COORD || y + h > LIM_COORD))
        past_limits++;
}

static unsigned rn(unsigned n)
{
    rnd = rnd * 1103515245u + 12345u;
    return n ? (rnd >> 8) % n : 0;
}

static sw_surf sw_of(const rg_surface *s)
{
    sw_surf w;
    int bytes = s->bpp == 15 ? 2 : s->bpp / 8;
    if (s->off + (uint32_t)s->pitch_bytes * (uint32_t)s->height > vram_bytes || s->pitch_bytes % bytes) {
        fprintf(stderr, "rgdesk_test: a surface outside the card's memory\n");
        exit(1);
    }
    w.mem = vram + s->off;
    w.pitch_px = s->pitch_bytes / bytes;
    w.bpp = bytes * 8;
    w.cx0 = 0, w.cy0 = 0, w.cx1 = s->width, w.cy1 = s->height;
    return w;
}

static sw_surf clipped(void)
{
    sw_surf w = sw_of(&tgt);
    if (cx0 > w.cx0) w.cx0 = cx0;
    if (cy0 > w.cy0) w.cy0 = cy0;
    if (cx1 < w.cx1) w.cx1 = cx1;
    if (cy1 < w.cy1) w.cy1 = cy1;
    synced = 0;
    return w;
}

static void d_target(const rg_surface *s)
{
    if (limited && (s->off % 8 || s->pitch_bytes % 8 || s->pitch_bytes > 4088))
        past_limits++;
    if (pok_refuse && (unsigned)s->pitch_bytes == pok_refuse)
        past_limits++;
    tgt = *s;
    cx0 = 0, cy0 = 0, cx1 = s->width, cy1 = s->height;
}
static void d_clip(int a, int b, int c, int d)
{
    lim_xy(a, b, c - a, d - b);
    cx0 = a, cy0 = b, cx1 = c, cy1 = d;
}
static void d_fill(int x, int y, int w, int h, uint32_t px)
{
    sw_surf s = clipped();
    lim_xy(x, y, w, h);
    calls[0]++;
    sw_fill(&s, x, y, w, h, px);
}
static void d_copy(int sx, int sy, int dx, int dy, int w, int h)
{
    sw_surf s = clipped(), src = sw_of(&tgt);
    lim_xy(sx, sy, w, h), lim_xy(dx, dy, w, h);
    calls[1]++;
    sw_copy(&s, dx, dy, &src, sx, sy, w, h);
}
static void d_copy_from(const rg_surface *from, int sx, int sy, int dx, int dy, int w, int h)
{
    sw_surf s = clipped(), src = sw_of(from);
    if (limited && (from->off % 8 || from->pitch_bytes % 8))
        past_limits++;
    lim_xy(sx, sy, w, h), lim_xy(dx, dy, w, h);
    calls[2]++;
    sw_copy(&s, dx, dy, &src, sx, sy, w, h);
}
static void d_image(int x, int y, int w, int h, const void *px, int stride)
{
    sw_surf s = clipped();
    lim_xy(x, y, w, h);
    calls[3]++;
    sw_image(&s, x, y, w, h, px, stride);
}
static unsigned long transparent_while_refused;
static rg_device fake;

static void d_mono(int x, int y, int w, int h, const uint8_t *bits, int stride, uint32_t fg, uint32_t bg, int flags)
{
    sw_surf s = clipped();
    lim_xy(x, y, w, h);
    calls[4]++;
    if ((flags & RG_MONO_TRANSPARENT) && (fake.flags & RG_DEV_NO_MONO_TRANSPARENT))
        transparent_while_refused++;
    sw_mono(&s, x, y, w, h, bits, stride, fg, bg, flags & RG_MONO_TRANSPARENT);
}
static int d_sync(void)
{
    calls[5]++;
    synced = 1;
    return 0;
}

/* One in `one_in` of the device's hooks taken away for an operation (a family without it): the adapter must say no
   and gfx.c's software draw it. */
static void maybe_decline(unsigned one_in)
{
    fake.fill = d_fill, fake.copy = d_copy, fake.copy_from = d_copy_from, fake.image = d_image, fake.mono = d_mono;
    if (one_in && rn(one_in) == 0) {
        declines++;
        switch (rn(5)) {
        case 0: fake.fill = 0; break;
        case 1: fake.copy = 0; break;
        case 2: fake.copy_from = 0; break;
        case 3: fake.image = 0; break;
        default: fake.mono = 0; break;
        }
    }
}

static const struct gfx_fmt *fmts[] = { &gfx_fmt8, &gfx_fmt555, &gfx_fmt565, &gfx_fmt888, &gfx_fmt24 };
static const char *names[] = { "8", "15", "16", "32", "24" };

static void rand_rect(const struct gfx_surface *s, int *x, int *y, int *w, int *h)
{
    *x = (int)rn((unsigned)s->w + 20) - 10, *y = (int)rn((unsigned)s->h + 20) - 10;
    *w = (int)rn((unsigned)s->w / 2 + 4), *h = (int)rn((unsigned)s->h / 2 + 4);
}

static int compare(const char *what, const char *fmt, const struct gfx_surface *a, const struct gfx_surface *b)
{
    int x, y;
    for (y = 0; y < a->h; y++)
        for (x = 0; x < a->w; x++)
            if (gfx_get(a, x, y) != gfx_get(b, x, y)) {
                printf("rgdesk_test: FAIL %s at %s bits: (%d,%d) cpu %08x engine %08x\n", what, fmt, x, y,
                       gfx_get(a, x, y), gfx_get(b, x, y));
                return 1;
            }
    return 0;
}

static int run(int fi, unsigned decline, int lim)
{
    const struct gfx_fmt *f = fmts[fi];
    int bytes = f->bpp / 8, W = 203, H = 97, OW = 61, OH = 45, i;
    unsigned pitch = (unsigned)((W + 8) * bytes), opitch = (unsigned)((OW + 2) * bytes);   /* (padded by whole pixels:
                                                   a 24-bit pitch a multiple of three, as a card's is) */
    struct gfx_surface cs, co, es, eo, mem, cw, ew;
    uint8_t *cpix, *opix, *mpix;
    unsigned char bits[16 * 40];

    if (lim)                                    /* (whole pixels and the engine's 8: a multiple of 24 bytes) */
        pitch = (pitch + 23) / 24 * 24, opitch = (opitch + 23) / 24 * 24;
    limited = lim == 1;
    vram_bytes = pitch * (unsigned)H + 64 + opitch * (unsigned)OH;
    vram = calloc(1, vram_bytes);
    cpix = calloc(1, pitch * (unsigned)H), opix = calloc(1, opitch * (unsigned)OH);
    mpix = malloc((unsigned)(80 * bytes) * 50u);
    for (i = 0; i < 80 * bytes * 50; i++)
        mpix[i] = (uint8_t)rn(256);
    if (f->bpp == 16 && f->gsize == 5)          /* (555: the top bit clear, as the CPU's own pixels have it) */
        for (i = 1; i < 80 * bytes * 50; i += 2)
            mpix[i] &= 0x7F;
    for (i = 0; i < (int)sizeof bits; i++)
        bits[i] = (unsigned char)rn(256);

    gfx_init(&cs, cpix, W, H, pitch, f);
    gfx_init(&co, opix, OW, OH, opitch, f);
    gfx_init(&es, vram, W, H, pitch, f);
    gfx_init(&eo, vram + pitch * (unsigned)H + 64, OW, OH, opitch, f);
    gfx_init(&mem, mpix, 80, 50, (unsigned)(80 * bytes), f);
    es.dev = eo.dev = &rgdesk_dev;
    pok_refuse = lim == 2 ? opitch : 0;
    rgdesk_use(&fake, vram, 0x10000000u, vram_bytes, lim == 2 ? &vpok : lim ? &vlim : 0);

    for (i = 0; i < 4000; i++) {
        int x, y, w, h, sx = 0, sy = 0, op = (int)rn(7), off = rn(5) == 0;
        struct gfx_surface *c = off ? &co : &cs, *e = off ? &eo : &es;
        if (lim && !off && rn(2)) {             /* (a window at any pixel of the screen: its start not aligned) */
            int ox = (int)rn(13), oy = (int)rn(9);
            gfx_init(&cw, cpix + (unsigned)oy * pitch + (unsigned)(ox * bytes), W - ox, H - oy, pitch, f);
            gfx_init(&ew, vram + (unsigned)oy * pitch + (unsigned)(ox * bytes), W - ox, H - oy, pitch, f);
            ew.dev = &rgdesk_dev;
            c = &cw, e = &ew;
        }
        unsigned rgb = rn(0x1000000);
        maybe_decline(decline);
        if (rn(3) == 0) {                       /* (a clip, the same on both) */
            struct gfx_rect r;
            rand_rect(c, &r.x, &r.y, &r.w, &r.h);
            gfx_clip(c, &r), gfx_clip(e, &r);
        } else
            gfx_clip(c, 0), gfx_clip(e, 0);
        rand_rect(c, &x, &y, &w, &h);
        switch (op) {
        case 0:
        case 1:
            gfx_fill(c, x, y, w, h, rgb), gfx_fill(e, x, y, w, h, rgb);
            break;
        case 2:                                 /* within (overlapping) */
            sx = x + (int)rn(41) - 20, sy = y + (int)rn(41) - 20;
            gfx_blit(c, x, y, c, sx, sy, w, h), gfx_blit(e, x, y, e, sx, sy, w, h);
            break;
        case 3:                                 /* between the card's two surfaces */
            sx = (int)rn(70) - 5, sy = (int)rn(50) - 5;
            if (off)
                gfx_blit(&co, x, y, c == &cw ? &cw : &cs, sx, sy, w, h), gfx_blit(&eo, x, y, e == &ew ? &ew : &es, sx, sy, w, h);
            else
                gfx_blit(c, x, y, &co, sx, sy, w, h), gfx_blit(e, x, y, &eo, sx, sy, w, h);
            break;
        case 4:                                 /* from memory */
            sx = (int)rn(90) - 5, sy = (int)rn(60) - 5;
            gfx_blit(c, x, y, &mem, sx, sy, w, h), gfx_blit(e, x, y, &mem, sx, sy, w, h);
            break;
        default: {                              /* 1-bit, clear or transparent */
            int mw = 1 + (int)rn(120), mh = 1 + (int)rn(40);
            unsigned bg = rn(2) ? GFX_NONE : rn(0x1000000);
            gfx_mono(c, x, y, bits, mw, mh, 16, rgb, bg), gfx_mono(e, x, y, bits, mw, mh, 16, rgb, bg);
            break;
        }
        }
        if (rn(50) == 0) {                      /* (now and then, mid-way: what the engine drew so far) */
            rgdesk_dev.sync(e);
            if (compare("mid-way", names[fi], c, e))
                return 1;
        }
    }
    rgdesk_dev.sync(&es);
    if (compare("screen", names[fi], &cs, &es) || compare("beside it", names[fi], &co, &eo))
        return 1;
    rgdesk_use(0, 0, 0, 0, 0);
    limited = 0;
    pok_refuse = 0;
    free(vram), free(cpix), free(opix), free(mpix);
    return 0;
}

int main(void)
{
    int fi, fail = 0;
    unsigned long before[6];
    fake.name = "fake";
    fake.target = d_target, fake.clip = d_clip, fake.sync = d_sync;
    for (fi = 0; fi < 5; fi++) {
        memcpy(before, calls, sizeof before);
        fake.flags = 0;
        fail |= run(fi, 0, 0);
        fail |= run(fi, 7, 0);
        fail |= run(fi, 0, 1);                  /* (a ViRGE's limits: windows at any pixel) */
        fail |= run(fi, 0, 2);                  /* (a module's pitch rule refusing one surface: the CPU's) */
        fake.flags = RG_DEV_NO_MONO_TRANSPARENT;   /* (a family whose transparent ones the CPU draws) */
        fail |= run(fi, 0, 0);
        if (calls[0] == before[0] || calls[1] == before[1] || calls[2] == before[2] || calls[3] == before[3] ||
            calls[4] == before[4]) {
            printf("rgdesk_test: FAIL at %s bits: a hook never used (fill %lu copy %lu from %lu image %lu mono %lu)\n",
                   names[fi], calls[0] - before[0], calls[1] - before[1], calls[2] - before[2], calls[3] - before[3],
                   calls[4] - before[4]);
            fail = 1;
        }
    }
    if (past_limits) {
        printf("rgdesk_test: FAIL %lu surfaces or coordinates past the module's limits sent to the device\n", past_limits);
        fail = 1;
    }
    if (transparent_while_refused) {
        printf("rgdesk_test: FAIL %lu transparent monos sent to a device that refuses them\n", transparent_while_refused);
        fail = 1;
    }
    if (!synced) {
        printf("rgdesk_test: FAIL the engine's work not synced at the end\n");
        fail = 1;
    }
    if (!fail)
        printf("rgdesk_test: PASS (8/15/16/32/24 bits; fill %lu, copy %lu, copy_from %lu, image %lu, mono %lu; %lu declined)\n",
               calls[0], calls[1], calls[2], calls[3], calls[4], declines);
    return fail;
}
