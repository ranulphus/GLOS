/* Host test for a DOS text screen as an xterm sees it (kernel/vm/vtext.c, N6c): what it sends is played into a
 * small terminal of the test's own (CSI H, m, J, t and ?25; UTF-8), and that terminal's cells must be the screen's:
 * a first screen whole, a change sending its run alone, a screen too big for the room sent over several calls, a
 * new size asked for, blink as SGR 5 against a bright background without it, CP437's glyphs for the control
 * characters, and the cursor where the program's is. */
#include <stdio.h>
#include <string.h>
#include "vtext.h"
#include "glos/cp.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* The test's terminal: cells as the VGA has them (character in CP437, attribute), the cursor, its size. */
static unsigned char term[VTEXT_ROWS * VTEXT_COLS * 2];
static unsigned tx, ty, tcols = 80, trows = 25, tattr = 0x07, shown;
static const unsigned char vga[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };    /* ANSI's colour order as the VGA's */

static unsigned back(unsigned u)
{
    static const unsigned short low[32] = {
        0x0020, 0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022, 0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640,
        0x266A, 0x266B, 0x263C, 0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8, 0x2191, 0x2193,
        0x2192, 0x2190, 0x221F, 0x2194, 0x25B2, 0x25BC,
    };
    unsigned k;
    int b;

    for (k = 1; k < 32; k++)
        if (low[k] == u)
            return k;
    if (u == 0x2302)
        return 0x7F;
    b = cp_byte(437, u);
    return b < 0 ? '?' : (unsigned)b;
}

static void play(const char *s, unsigned n)
{
    const char *end = s + n;

    while (s < end) {
        if (*s == 0x1B && s + 1 < end && s[1] == '[') {
            unsigned p[8], np = 0, v = 0, k;
            int have = 0, q = 0;

            s += 2;
            if (*s == '?')
                q = 1, s++;
            while (s < end && ((*s >= '0' && *s <= '9') || *s == ';')) {
                if (*s == ';') {
                    if (np < 8)
                        p[np++] = v;
                    v = 0, have = 0;
                } else
                    v = v * 10 + (unsigned)(*s - '0'), have = 1;
                s++;
            }
            if (have || np)
                if (np < 8)
                    p[np++] = v;
            switch (*s++) {
            case 'H':
                ty = np > 0 ? p[0] - 1 : 0, tx = np > 1 ? p[1] - 1 : 0;
                break;
            case 'J':
                for (k = 0; k < sizeof term; k += 2)
                    term[k] = ' ', term[k + 1] = 0x07;
                break;
            case 't':
                if (np == 3 && p[0] == 8)
                    trows = p[1], tcols = p[2];
                break;
            case 'l': case 'h':
                if (q && np == 1 && p[0] == 25)
                    shown = s[-1] == 'h';
                break;
            case 'm': {
                unsigned fg = 7, bg = 0, blink = 0;

                for (k = 0; k < np; k++)
                    if (p[k] == 5)
                        blink = 1;
                    else if (p[k] >= 30 && p[k] <= 37)
                        fg = vga[p[k] - 30];
                    else if (p[k] >= 90 && p[k] <= 97)
                        fg = vga[p[k] - 90] | 8;
                    else if (p[k] >= 40 && p[k] <= 47)
                        bg = vga[p[k] - 40];
                    else if (p[k] >= 100 && p[k] <= 107)
                        bg = vga[p[k] - 100] | 8;
                tattr = fg | (bg | (blink ? 8 : 0)) << 4;
                break;
            }
            }
            continue;
        }
        {
            const char *t = s;
            unsigned u = cp_utf8_next(&t);

            s = t;
            if (ty < trows && tx < tcols) {
                term[(ty * tcols + tx) * 2] = (unsigned char)back(u);
                term[(ty * tcols + tx) * 2 + 1] = (unsigned char)tattr;
            }
            tx++;
        }
    }
}

static int same(const unsigned char *cells, unsigned cols, unsigned rows)
{
    return tcols == cols && trows == rows && !memcmp(term, cells, cols * rows * 2);
}

int main(void)
{
    static unsigned char scr[VTEXT_ROWS * VTEXT_COLS * 2];
    static struct vtext v;
    char out[16384];
    unsigned n, k, calls;

    memset(&v, 0, sizeof v);
    vtext_reset(&v);
    for (k = 0; k < 80 * 25; k++)
        scr[k * 2] = (unsigned char)(k % 223 + 1), scr[k * 2 + 1] = (unsigned char)(k * 7 % 256);
    scr[0] = 0x01, scr[2] = 0x7F, scr[4] = 0xDB;         /* (a smiley, a house, a full block) */
    /* A first screen, whole (every cell its own attribute: more than one call's room), blink on: the terminal's
       cells are the screen's, the size asked for first; then nothing more to send. */
    n = vtext_render(&v, scr, 80, 25, 16, 5, 7, 1, 1, 437, out, sizeof out);
    CHECK(n > 0 && !strncmp(out, "\x1b[8;25;80t\x1b[4;400;640t", 21));
    for (calls = 0; n && calls < 20; calls++) {
        play(out, n);
        n = vtext_render(&v, scr, 80, 25, 16, 5, 7, 1, 1, 437, out, sizeof out);
    }
    CHECK(n == 0 && same(scr, 80, 25));
    CHECK(tx == 5 && ty == 7 && shown);
    /* A change: its run alone (one CUP, a few bytes), the cursor back where it is. */
    scr[(10 * 80 + 40) * 2] = 'Z', scr[(10 * 80 + 40) * 2 + 1] = 0x1E;
    n = vtext_render(&v, scr, 80, 25, 16, 5, 7, 1, 1, 437, out, sizeof out);
    play(out, n);
    CHECK(n > 0 && n < 64 && same(scr, 80, 25));
    /* Blink off: bit 7 a bright background (100-107), the whole screen again. */
    n = vtext_render(&v, scr, 80, 25, 16, 0, 0, 0, 0, 437, out, sizeof out);
    CHECK(strstr(out, ";5;") == NULL && strstr(out, ";10") != NULL);
    for (calls = 0; n && calls < 20; calls++) {
        play(out, n);
        n = vtext_render(&v, scr, 80, 25, 16, 0, 0, 0, 0, 437, out, sizeof out);
    }
    CHECK(same(scr, 80, 25) && !shown);
    /* 50 rows in little room: several calls, the size asked for once, the screen whole at the end. */
    for (k = 0; k < 80 * 50; k++)
        scr[k * 2] = (unsigned char)('A' + k % 26), scr[k * 2 + 1] = (unsigned char)(k % 128);
    for (calls = 0; calls < 100; calls++) {
        n = vtext_render(&v, scr, 80, 50, 16, 79, 49, 1, 1, 437, out, 3000);
        if (!n)
            break;
        play(out, n);
    }
    CHECK(calls > 1 && calls < 100 && same(scr, 80, 50));
    CHECK(tx == 79 && ty == 49);
    printf("vtext_test: %d failures\n", fails);
    return fails != 0;
}
