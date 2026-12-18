/* Host test for Help's guide file (apps/help/helpdat.c; the parity plan's S9): what tools/mkhelp.py writes, read back.
 *
 *   helpdat_test DIR [HELP.DAT]
 *
 * DIR is tests/host/helpdat_cases.py's: a test guide's HELP.DAT, each picture's pixels as mkhelp.py read them
 * (NAME.RGB), a guide whose pictures' rows have each of PNG's filters in turn (FILTERS.DAT), and a guide of the first
 * form (HELP1.DAT). Its pages and titles; every picture unpacked into a surface at 32, 16 and 8 bits, each pixel the
 * format's own value of its colour (dithered at 8), a name in either case, none for a name it hasn't; what pictures
 * hold back to nothing once their surfaces are let go of, and on the way no more than the inflater's window, its state
 * and two rows; every filter undone, in RGB rows and a palette's; a line's words (a picture's too); the tour's steps
 * from its TOUR.MD (headings, places, pictures, words, paragraphs; the place's and picture's lines left out of the
 * words); the first form read; the file cut short at every length and its pictures' bytes changed: never read past, a
 * damaged picture refused (and not tried again), never a crash. Then the real guide (build/apps/HELP.DAT, when given):
 * its tour's seven steps, four at the shell's parts, each with a picture that unpacks; what the tour's pictures hold
 * at most one at a time at each depth, against all seven kept (S9's first form); and how long the largest takes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <glos/gfx.h>

#include "../../apps/help/helpdat.h"

static int fails;
#define CHECK(c) do { if (!(c)) { if (fails++ < 30) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static const struct gfx_fmt *const fmts[3] = { &gfx_fmt888, &gfx_fmt565, &gfx_fmt8 };

static char *slurp(const char *dir, const char *name, long *size)
{
    char path[512];
    FILE *f;
    char *b;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (!(f = fopen(path, "rb")))
        return NULL;
    fseek(f, 0, SEEK_END);
    *size = ftell(f);
    rewind(f);
    b = malloc((size_t)*size + 1);
    if (fread(b, 1, (size_t)*size, f) != (size_t)*size)
        *size = -1;
    fclose(f);
    return b;
}

/* A picture unpacked into surfaces of the three depths against its NAME.RGB: each pixel the format's own value of its
   colour (at 8 bits, the cube's dithered colour for its place in the picture); its pixels alone held while it is kept,
   nothing once it is let go of; on the way, at most the window, the inflater's state and two rows more. */
static void same_picture(struct helpdat *h, const char *dir, const char *name)
{
    char rgbname[32];
    long n = 0;
    unsigned char *e;
    int f, x, y, differ = 0;
    snprintf(rgbname, sizeof rgbname, "%.*s.RGB", (int)(strlen(name) - 4), name);
    e = (unsigned char *)slurp(dir, rgbname, &n);
    CHECK(e && n > 4);
    if (!e || n <= 4)
        return;
    for (f = 0; f < 3; f++) {
        struct gfx_surface s;
        unsigned long before = helpdat_held();
        helpdat_peak_reset();
        CHECK(helpdat_surface(h, name, fmts[f], &s) == 0);
        CHECK(s.w == (e[0] | e[1] << 8) && s.h == (e[2] | e[3] << 8) && s.fmt.bpp == fmts[f]->bpp
              && n == 4 + (long)s.w * s.h * 3);
        CHECK(helpdat_held() == before + (unsigned long)s.pitch * (unsigned long)s.h);
        CHECK(helpdat_peak() <= helpdat_held() + 32768 + 8192 + 2 * (1 + 3ul * (unsigned long)s.w));
        for (y = 0; s.pix && y < s.h; y++)
            for (x = 0; x < s.w; x++) {
                const unsigned char *c = e + 4 + 3 * (y * s.w + x);
                unsigned rgb = (unsigned)c[0] << 16 | (unsigned)c[1] << 8 | c[2];
                differ += gfx_get(&s, x, y) != (fmts[f]->bpp == 8 ? gfx_pal_dither(rgb, x, y) : gfx_px(fmts[f], rgb));
            }
        helpdat_surface_free(&s);
        CHECK(s.pix == NULL && helpdat_held() == before);
    }
    CHECK(differ == 0);
    if (differ)
        printf("  %s: %d pixels differ\n", name, differ);
    free(e);
}

static void the_tour(const struct helpdat *h)
{
    struct helpdat_step st[8];
    int k = helpdat_page(h, "TOUR", 4), n;
    CHECK(k >= 0);
    if (k < 0)
        return;
    n = helpdat_tour(h->page[k].text, h->page[k].len, st, 8);
    CHECK(n == 4);
    CHECK(!strcmp(st[0].title, "First") && st[0].place == 0 && !strcmp(st[0].picture, "FEW.PNG"));
    CHECK(!strcmp(st[0].text, "Its words, on two lines.\nAnother paragraph."));
    CHECK(!strcmp(st[1].title, "Second") && st[1].place == 1 && !strcmp(st[1].picture, "MANY.PNG"));
    CHECK(!strcmp(st[1].text, "Bold and a link."));
    CHECK(!strcmp(st[2].title, "Third") && st[2].place == 4 && !st[2].picture[0] && !strcmp(st[2].text, "No picture."));
    CHECK(!strcmp(st[3].title, "Fourth") && st[3].place == 2 && !strcmp(st[3].picture, "GREY.PNG"));
    CHECK(!strcmp(st[3].text, "Last."));
    CHECK(helpdat_tour(h->page[k].text, h->page[k].len, st, 2) == 2);          /* (at most max) */
    if (n >= 1)
        printf("helpdat: tour step 1 \"%s\" place %d picture %s: \"%s\"\n", st[0].title, st[0].place, st[0].picture,
               st[0].text);
}

int main(int argc, char **argv)
{
    static struct helpdat h, g;
    const char *dir = argc > 1 ? argv[1] : "build/host/helpdat";
    static const char *const names[] = { "FEW.PNG", "MANY.PNG", "PAL.PNG", "GREY.PNG", "ALPHA.PNG" };
    struct gfx_surface s;
    int i, cut, refused = 0, unpacked = 0;
    long size = 0, size1 = 0;
    char *dat = slurp(dir, "HELP.DAT", &size), *one = slurp(dir, "HELP1.DAT", &size1), *copy;
    if (!dat || size <= 0 || !one) {
        printf("helpdat_test: no %s/HELP.DAT (tests/host/helpdat_cases.py makes it)\n", dir);
        return 1;
    }
    /* The pages, their titles; the pictures. */
    CHECK(helpdat_read(&h, dat, size) == 0);
    CHECK(h.npages == 3 && h.npics == 5);
    CHECK(!strcmp(h.page[0].name, "INDEX.MD") && !strcmp(h.page[0].title, "Test guide"));
    CHECK(helpdat_page(&h, "pics", 4) == 1 && !strcmp(h.page[1].title, "Pictures"));
    CHECK(helpdat_page(&h, "TOUR.MD", 7) == 2 && helpdat_page(&h, "NONE", 4) < 0);
    CHECK(h.page[2].len > 0 && !memcmp(h.page[2].text, "# The tour\n", 11) && h.page[2].text[h.page[2].len - 1] == '\n'
          && h.page[2].text + h.page[2].len <= dat + size && memcmp(h.page[2].text + h.page[2].len, "=== ", 4) == 0);
    for (i = 0; i < 5; i++)
        same_picture(&h, dir, names[i]);
    for (i = 0; i < h.npics; i++)               /* (a palette in the file for every picture but the gradient's) */
        CHECK(!strcmp(h.pic[i].name, "MANY.PNG") ? h.pic[i].colours == 0 : h.pic[i].colours > 0);
    CHECK(helpdat_surface(&h, "few.png", &gfx_fmt565, &s) == 0 && s.w == 37 && s.h == 11 && s.pitch == 74);   /* (either
                                                   case) */
    helpdat_surface_free(&s);
    CHECK(helpdat_surface(&h, "NONE.PNG", &gfx_fmt565, &s) == -1 && helpdat_surface(&h, NULL, &gfx_fmt565, &s) == -1
          && s.pix == NULL);
    CHECK(helpdat_has(&h, "grey.png") && !helpdat_has(&h, "NONE.PNG") && !helpdat_has(&h, NULL));
    CHECK(helpdat_held() == 0);
    the_tour(&h);
    {                                           /* (search's lines: a picture's words, the marks left out) */
        char t[64];
        helpdat_plain("![The Mixer](TRAY.PNG)", 22, t, sizeof t);
        CHECK(!strcmp(t, "The Mixer"));
        helpdat_plain("## A **bold** [link](X.MD), wow! [it](Y.MD)", 43, t, sizeof t);
        CHECK(!strcmp(t, "A bold link, wow! it"));
        helpdat_plain("- `code` and more", 17, t, 8);
        CHECK(!strcmp(t, "code an"));
    }
    /* Every filter, in both kinds of picture. */
    {
        long fs = 0;
        char *filters = slurp(dir, "FILTERS.DAT", &fs);
        CHECK(filters && helpdat_read(&g, filters, fs) == 0 && g.npages == 1 && g.npics == 2);
        same_picture(&g, dir, "FRGB.PNG");
        same_picture(&g, dir, "FPAL.PNG");
        free(filters);
    }
    /* The first form: pages alone. */
    CHECK(helpdat_read(&g, one, size1) == 0 && g.npages == 2 && g.npics == 0 && !strcmp(g.page[1].title, "Bee"));
    CHECK(helpdat_read(&g, "GLOSHELP 3\n=== A.MD\n# A\n", 22) == -1);
    CHECK(helpdat_read(&g, "GLOSHELP 2\n=== A.PNG 2 2 0 999\nxx\n", 34) == -1);        /* (bytes past the end) */
    CHECK(helpdat_read(&g, "GLOSHELP 2\n=== A.PNG 2000 2 0 1\nx\n=== A.MD\n# A\n", 45) == -1);  /* (too wide) */
    CHECK(helpdat_read(&g, "GLOSHELP 2\n=== A.PNG 2 2 0 x\nx\n=== A.MD\n# A\n", 42) == -1);
    CHECK(helpdat_read(&g, "GLOSHELP 2\n=== A.PNG 2 2\nx\n=== A.MD\n# A\n", 38) == -1);
    /* Cut short at every length: read or refused, nothing past the end (a copy each time, as long as it is). */
    for (cut = 0; cut < size; cut++) {
        copy = malloc((size_t)(cut ? cut : 1));
        memcpy(copy, dat, (size_t)cut);
        if (helpdat_read(&g, copy, cut) == 0)
            for (i = 0; i < g.npics; i++) {
                CHECK(g.pic[i].data + g.pic[i].bytes <= (const unsigned char *)copy + cut);
                if (helpdat_surface(&g, g.pic[i].name, fmts[cut % 3], &s) == 0)
                    unpacked++;
                helpdat_surface_free(&s);
            }
        else
            refused++;
        free(copy);
    }
    CHECK(refused > 0 && unpacked > 0);
    /* Pictures' bytes changed: unpacked or refused, and a refused one not tried again. */
    copy = malloc((size_t)size);
    for (cut = 0, refused = unpacked = 0; cut < 4000; cut++) {
        memcpy(copy, dat, (size_t)size);
        CHECK(helpdat_read(&g, copy, size) == 0);
        for (i = 0; i < g.npics; i++) {
            unsigned char *b = (unsigned char *)(size_t)g.pic[i].data;
            b[(unsigned)(cut * 2654435761u) % g.pic[i].bytes] ^= (unsigned char)(1 + cut % 255);
            if (helpdat_surface(&g, g.pic[i].name, fmts[cut % 3], &s) == 0)
                unpacked++;
            else {
                refused++;
                CHECK(g.pic[i].bad && helpdat_surface(&g, g.pic[i].name, fmts[cut % 3], &s) == -1);
            }
            helpdat_surface_free(&s);
        }
    }
    free(copy);
    CHECK(refused > 0 && helpdat_held() == 0);
    printf("helpdat: cut and changed: %d pictures refused, %d unpacked\n", refused, unpacked);
    /* The real guide's tour. */
    if (argc > 2) {
        static const int places[] = { 0, 1, 2, 3, 4, 0, 0 };
        struct helpdat_step st[12];
        struct gfx_surface kept[7];
        unsigned long most[3], all, held;
        long rs = 0;
        char *real = slurp(".", argv[2], &rs);
        clock_t t0;
        int k, n, f, r, largest = 0, area = 0;
        CHECK(real && rs > 0 && helpdat_read(&g, real, rs) == 0);
        k = helpdat_page(&g, "TOUR", 4);
        n = k >= 0 ? helpdat_tour(g.page[k].text, g.page[k].len, st, 12) : 0;
        CHECK(n == 7);
        for (i = 0; i < n && i < 7; i++) {
            CHECK(st[i].place == places[i] && st[i].picture[0] && st[i].text[0]);
            CHECK(helpdat_surface(&g, st[i].picture, &gfx_fmt565, &s) == 0 && s.w > 0 && s.w <= 300 && s.h > 0
                  && s.h <= 240);
            CHECK(!strchr(st[i].text, '!') || !strstr(st[i].text, "]("));
            if (s.w * s.h > area)
                largest = i, area = s.w * s.h;
            helpdat_surface_free(&s);
        }
        printf("helpdat: %s: %d pages, %d pictures, the tour's %d steps each with its picture\n", argv[2], g.npages,
               g.npics, n);
        for (f = 0; f < 3 && n == 7; f++) {     /* (the tour's pictures one at a time, as Help shows them) */
            memset(&s, 0, sizeof s);
            helpdat_peak_reset();
            for (i = 0; i < 7; i++) {
                helpdat_surface_free(&s);
                CHECK(helpdat_surface(&g, st[i].picture, fmts[f], &s) == 0);
            }
            helpdat_surface_free(&s);
            CHECK(helpdat_held() == 0);
            most[f] = helpdat_peak();
        }
        helpdat_peak_reset();                   /* (all seven kept in true colour, as S9's first form had them) */
        for (i = 0; i < n && i < 7; i++)
            CHECK(helpdat_surface(&g, st[i].picture, &gfx_fmt888, &kept[i]) == 0);
        all = helpdat_peak(), held = helpdat_held();
        for (i = 0; i < n && i < 7; i++)
            helpdat_surface_free(&kept[i]);
        if (n == 7) {
            CHECK(most[1] < all / 3);
            printf("helpdat: the tour's pictures, one at a time: at most %lu bytes at 32 bits, %lu at 16, %lu at 8; "
                   "all seven kept at 32 bits: %lu (%lu held)\n", most[0], most[1], most[2], all, held);
            t0 = clock();
            for (r = 0; r < 100; r++) {
                CHECK(helpdat_surface(&g, st[largest].picture, &gfx_fmt565, &s) == 0);
                helpdat_surface_free(&s);
            }
            printf("helpdat: %s (the largest) unpacked at 16 bits in %.2f ms here\n", st[largest].picture,
                   (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC / 100);
        }
        free(real);
    }
    free(dat);
    free(one);
    if (fails) {
        printf("helpdat_test: %d FAILED\n", fails);
        return 1;
    }
    printf("helpdat_test: ok\n");
    return 0;
}
