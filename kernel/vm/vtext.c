/* A DOS text screen as an xterm sees it (vtext.h). */
#include "vtext.h"
#include "glos/cp.h"

/* CP437's glyphs for 00h-1Fh (and 7Fh, below). */
static const unsigned short low[32] = {
    0x0020, 0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022, 0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640, 0x266A,
    0x266B, 0x263C, 0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8, 0x2191, 0x2193, 0x2192, 0x2190,
    0x221F, 0x2194, 0x25B2, 0x25BC,
};

/* The VGA's colour order (blue first) as ANSI's (red first). */
static const unsigned char ansi[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };

struct out {
    char *p;
    unsigned n, room;
};

/* (o->p 0: bytes counted, nothing written: a row's cost, before it is sent) */
static void put(struct out *o, const char *s)
{
    for (; *s && o->n < o->room; s++, o->n++)
        if (o->p)
            o->p[o->n] = *s;
}

static void num(struct out *o, unsigned v)
{
    char b[12];
    int k = 0;

    do
        b[k++] = (char)('0' + v % 10);
    while ((v /= 10) && k < 11);
    while (k && o->n < o->room) {
        --k;
        if (o->p)
            o->p[o->n] = b[k];
        o->n++;
    }
}

static void utf8(struct out *o, unsigned u)
{
    char b[4];
    int k = 0, i;

    if (u < 0x80)
        b[k++] = (char)u;
    else if (u < 0x800)
        b[k++] = (char)(0xC0 | u >> 6), b[k++] = (char)(0x80 | (u & 0x3F));
    else
        b[k++] = (char)(0xE0 | u >> 12), b[k++] = (char)(0x80 | ((u >> 6) & 0x3F)), b[k++] = (char)(0x80 | (u & 0x3F));
    for (i = 0; i < k && o->n < o->room; i++, o->n++)
        if (o->p)
            o->p[o->n] = b[i];
}

static void cup(struct out *o, unsigned y, unsigned x)
{
    put(o, "\x1b[");
    num(o, y + 1);
    put(o, ";");
    num(o, x + 1);
    put(o, "H");
}

static void sgr(struct out *o, unsigned a, int blink)
{
    unsigned fg = a & 0x0F, bg = (a >> 4) & 0x0F;

    put(o, "\x1b[0");
    if (blink && (bg & 8))
        put(o, ";5"), bg &= 7;
    put(o, ";");
    num(o, (fg & 8 ? 90 : 30) + ansi[fg & 7]);
    put(o, ";");
    num(o, (bg & 8 ? 100 : 40) + ansi[bg & 7]);
    put(o, "m");
}

static unsigned glyph(unsigned char c, int cp);

/* Cells first..last of row y: the cursor there, each attribute change, the characters; *attr the SGR on the
   terminal (changed as sent). */
static void row_out(struct out *o, const unsigned char *r, unsigned y, unsigned first, unsigned last, int blink, int cp,
                    int *attr)
{
    unsigned x;

    cup(o, y, first);
    for (x = first; x <= last; x++) {
        unsigned a = r[x * 2 + 1];

        if ((int)a != *attr)
            sgr(o, a, blink), *attr = (int)a;
        utf8(o, glyph(r[x * 2], cp));
    }
}

static unsigned glyph(unsigned char c, int cp)
{
    if (c < 0x20)
        return low[c];
    if (c == 0x7F)
        return 0x2302;
    return cp_char(cp, c);
}

void vtext_reset(struct vtext *v)
{
    unsigned y;

    v->cols = v->rows = v->cell_h = 0;
    for (y = 0; y < VTEXT_ROWS; y++)
        v->dirty[y] = 1;
    v->cursor_known = 0;
    v->attr = -1;
}

unsigned vtext_render(struct vtext *v, const unsigned char *cells, unsigned cols, unsigned rows, unsigned cell_h,
                      unsigned cx, unsigned cy, int cursor_on, int blink, int cp, char *out, unsigned room)
{
    struct out o;
    unsigned y, x, first, last;
    int any = 0;

    o.p = out, o.n = 0, o.room = room;
    if (cols > VTEXT_COLS)
        cols = VTEXT_COLS;
    if (rows > VTEXT_ROWS)
        rows = VTEXT_ROWS;
    if (cols != v->cols || rows != v->rows || blink != v->blink || cell_h != v->cell_h) {
        if (room < 96)
            return 0;
        if (rows != v->rows || cols != v->cols || cell_h != v->cell_h) {
            put(&o, "\x1b[8;");
            num(&o, rows);
            put(&o, ";");
            num(&o, cols);
            put(&o, "t\x1b[4;");
            num(&o, rows * cell_h);
            put(&o, ";");
            num(&o, cols * (cols == 40 ? 16 : 8));
            put(&o, "t");
        }
        v->cell_h = cell_h;
        put(&o, "\x1b[?25l\x1b[0m\x1b[2J");
        v->cols = cols, v->rows = rows, v->blink = blink;
        v->cursor_known = 0, v->attr = -1;
        for (y = 0; y < VTEXT_ROWS; y++)
            v->dirty[y] = 1;
    }
    for (y = 0; y < rows; y++) {
        const unsigned char *r = cells + y * cols * 2, *s = v->shadow + y * cols * 2;

        first = cols, last = 0;
        for (x = 0; x < cols; x++)
            if (v->dirty[y] || r[x * 2] != s[x * 2] || r[x * 2 + 1] != s[x * 2 + 1]) {
                if (first == cols)
                    first = x;
                last = x;
            }
        if (first == cols)
            continue;
        {                                       /* (its cost first: no room, this row and those after it next
                                                   time) */
            struct out c;
            int a = v->attr;

            c.p = 0, c.n = 0, c.room = ~0u;
            if (!any)
                put(&c, "\x1b[?25l");
            row_out(&c, r, y, first, last, blink, cp, &a);
            if (c.n + 32 > room - o.n)          /* (32: the cursor's own at the end) */
                break;
        }
        if (!any)
            put(&o, "\x1b[?25l");
        any = 1;
        row_out(&o, r, y, first, last, blink, cp, &v->attr);
        for (x = first; x <= last; x++)
            v->shadow[(y * cols + x) * 2] = r[x * 2], v->shadow[(y * cols + x) * 2 + 1] = r[x * 2 + 1];
        v->dirty[y] = 0;
    }
    if (any || !v->cursor_known || cx != v->cx || cy != v->cy || cursor_on != v->cursor_on) {
        if (room - o.n >= 24) {
            cup(&o, cy < rows ? cy : rows - 1, cx < cols ? cx : cols - 1);
            put(&o, cursor_on ? "\x1b[?25h" : "\x1b[?25l");
            v->cx = cx, v->cy = cy, v->cursor_on = cursor_on, v->cursor_known = 1;
        }
    }
    return o.n;
}
