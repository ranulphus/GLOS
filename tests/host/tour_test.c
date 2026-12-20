/* tour_test.c - the tour's text wrapping (make host-test; perf11, 2026-12-19), and since the wizard's (draw.c's
 * gui_wrap_text, which tour.c's wrap() calls). It measures each line as it grows by the whole characters so far plus
 * the bytes of the one under way; before, it measured the line from its start at each byte, which cost the square of
 * the line's length. Both must break the same: 4,000 random texts (letters, spaces, line ends, UTF-8 sequences of two
 * to four bytes, sequences cut short, stray continuation bytes, bytes that begin no sequence, long words with no
 * space) at random widths, each wrapped by the old way kept here and by tour.c's: the same height, and drawn, the
 * same pixels. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../sdk/gui/tour.c"

static int fails;

#define CHECK(c, ...) do { if (!(c)) { printf("tour_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static unsigned seed = 2026;
static unsigned rnd(unsigned n)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) % n;
}

/* tour.c's wrap as it was before perf11 */
static int old_wrap(struct gfx_surface *s, int x, int y, int width, const char *text, unsigned rgb)
{
    const char *p = text;
    int h = 0;
    while (p && *p) {
        int n = 0, cut = -1;
        while (p[n] && p[n] != '\n') {
            if (p[n] == ' ')
                cut = n;
            if (gfx_text_width(gui_font, p, n + 1) > width && cut > 0)
                break;
            n++;
        }
        if (p[n] && p[n] != '\n' && cut > 0)
            n = cut;
        if (s)
            gfx_text(s, x, y + h, gui_font, p, n, rgb);
        h += gui_font->height + 2;
        p += n;
        while (*p == ' ' || *p == '\n')
            p++;
    }
    return h;
}

static void random_text(char *t, size_t room)
{
    static const char *const bits[] = {
        "a", "e", "word", "Ww", "i", " ", " ", " ", "  ", "\n", "\xC3\xA9", "\xE2\x80\x94", "\xF0\x9F\x98\x80",
        "\xCE\xA9", "\xD0\x96", "\xE2\x80", "\xF0\x9F", "\xC3", "\x80", "\xBF", "\xC0\xAF", "\xF5\x80\x80", "\xFF",
        "longwordwithoutanyspaceatall", "\xE2\x82\xAC", "."
    };
    size_t n = 0, k = 1 + rnd(60);
    while (k-- && n + 32 < room) {
        const char *b = bits[rnd(sizeof bits / sizeof bits[0])];
        memcpy(t + n, b, strlen(b));
        n += strlen(b);
    }
    t[n] = 0;
}

int main(void)
{
    static unsigned a_px[400 * 600], b_px[400 * 600];
    struct gfx_surface a, b;
    char text[2048];
    int i;
    gui_window("tour", 300, 200, 0);            /* (the toolkit started: its fonts) */
    gfx_init(&a, a_px, 400, 600, 400 * 4, &gfx_fmt888);
    gfx_init(&b, b_px, 400, 600, 400 * 4, &gfx_fmt888);
    for (i = 0; i < 4000 && fails < 5; i++) {
        int width = 1 + (int)rnd(i % 4 == 0 ? 40 : 320), ha, hb;
        random_text(text, sizeof text);
        ha = old_wrap(NULL, 0, 0, width, text, 0);
        hb = wrap(NULL, 0, 0, width, text, 0);
        CHECK(ha == hb, "text %d at %d: height %d, want %d", i, width, hb, ha);
        memset(a_px, 0, sizeof a_px);
        memset(b_px, 0, sizeof b_px);
        gfx_clip(&a, NULL);
        gfx_clip(&b, NULL);
        old_wrap(&a, 2, 2, width, text, 0xFFFFFF);
        wrap(&b, 2, 2, width, text, 0xFFFFFF);
        CHECK(!memcmp(a_px, b_px, sizeof a_px), "text %d at %d: drawn differently", i, width);
    }
    CHECK(gui_utf8_bytes((const unsigned char *)"\xE2\x80\x94") == 3
          && gui_utf8_bytes((const unsigned char *)"\xE2\x80") == 1
          && gui_utf8_bytes((const unsigned char *)"\xC0\xAF") == 1 && gui_utf8_bytes((const unsigned char *)"a") == 1,
          "gui_utf8_bytes");
    printf("tour_test: %d texts wrapped as before%s\n", i, fails ? ": FAILED" : "");
    return fails != 0;
}
