/* Printing's page layout (gui.h's gui_print_format; 2026-12-11): text as a plain printer's bytes, as DOS's programs
 * send them. Each page: `top` empty lines, the header (the name on the left, "Page N" on the right, an empty line
 * under it) when asked, the text's lines, then a form feed (FF, 0Ch), which every printer takes as the page's end;
 * `bottom` is room the printer keeps at the foot, so it only shortens a page's text. A line is CR LF; `margin` spaces
 * before each; a line longer than the room is broken at its last space that fits (else where it reaches the edge);
 * tabs every 8 columns. A form feed in the text starts a new page; other control characters are left out. Characters
 * are the code page's bytes (`page`; 0: DOS's own, cp_active), '?' for one it hasn't got. Copies one after another,
 * each numbered from page 1.
 *
 * Only glos/cp.h's functions are used: the host's tests link this file alone (tests/host/prtfmt_test.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/cp.h>
#include <glos/gui.h>

struct out {
    char *b;
    size_t n, room;
    int ok;
};

static void put(struct out *o, const char *s, size_t n)
{
    if (!o->ok)
        return;
    if (o->n + n > o->room) {
        size_t room = o->room ? o->room : 4096;
        char *b;
        while (room < o->n + n)
            room *= 2;
        if (!(b = realloc(o->b, room))) {
            o->ok = 0;
            return;
        }
        o->b = b, o->room = room;
    }
    memcpy(o->b + o->n, s, n);
    o->n += n;
}

static void spaces(struct out *o, int n)
{
    static const char sp[] = "                                                                ";
    while (n > 0) {
        int k = n < (int)sizeof sp - 1 ? n : (int)sizeof sp - 1;
        put(o, sp, (size_t)k);
        n -= k;
    }
}

/* One page's frame around its text, said line by line. */
struct pager {
    const struct gui_print *p;
    struct out *o;
    int page_cp;
    int width;                  /* the text's room on a line */
    int body;                   /* the text's lines on a page */
    int line;                   /* lines of text put on this page; -1: no page begun */
    int pages;                  /* pages all told */
    int first;                  /* pages before this copy's: its own are numbered from 1 */
};

static void text_bytes(struct pager *g, const char *s, char *out, int room)
{
    const char *q = s;
    int n = 0;
    while (*q && n < room - 1) {
        unsigned u = cp_utf8_next(&q);
        int b = u < 0x80 ? (int)u : cp_byte(g->page_cp, u);
        out[n++] = (char)(b < 0 ? '?' : b);
    }
    out[n] = 0;
}

static void page_begin(struct pager *g)
{
    const struct gui_print *p = g->p;
    int i;
    for (i = 0; i < p->top; i++)
        put(g->o, "\r\n", 2);
    if (p->header) {                    /* the name, and the page's number at the right edge */
        char name[96], num[24];
        int nl, ml;
        text_bytes(g, p->title, name, sizeof name);
        snprintf(num, sizeof num, "Page %d", g->pages - g->first + 1);
        ml = (int)strlen(num);
        nl = (int)strlen(name);
        if (nl > g->width - ml - 2)
            nl = g->width - ml - 2 > 0 ? g->width - ml - 2 : 0;
        spaces(g->o, p->margin);
        put(g->o, name, (size_t)nl);
        spaces(g->o, g->width - nl - ml);
        put(g->o, num, (size_t)ml);
        put(g->o, "\r\n\r\n", 4);
    }
    g->line = 0;
}

static void page_end(struct pager *g)
{
    if (g->line < 0)
        return;
    put(g->o, "\f", 1);
    g->pages++;
    g->line = -1;
}

static void line_out(struct pager *g, const char *b, size_t n)
{
    if (g->line < 0)
        page_begin(g);
    spaces(g->o, g->p->margin);
    while (n && b[n - 1] == ' ')        /* (no spaces left at a line's end) */
        n--;
    put(g->o, b, n);
    put(g->o, "\r\n", 2);
    if (++g->line >= g->body)
        page_end(g);
}

/* One of the text's lines (UTF-8, no line break in it): as many printed lines as it takes. */
static void text_line(struct pager *g, const char *s, size_t n)
{
    char *buf = malloc((size_t)g->width + 1);
    const char *q = s, *end = s + n;
    int col = 0, cut = -1;
    if (!buf) {
        g->o->ok = 0;
        return;
    }
    while (q < end) {
        unsigned u = cp_utf8_next(&q);
        if (u == '\t') {
            int to = (col / 8 + 1) * 8;
            if (to > g->width)
                to = g->width;
            while (col < to)
                buf[col++] = ' ';
            cut = col;
        } else if (u >= 0x20 && u != 0x7F && !(u >= 0x80 && u < 0xA0)) {
            int b = u < 0x80 ? (int)u : cp_byte(g->page_cp, u);
            if (col >= g->width) {      /* full: broken at the last space (what follows it goes on) */
                if (cut > 0 && cut < col) {
                    char rest[256];
                    int k = col - cut < (int)sizeof rest ? col - cut : (int)sizeof rest;
                    memcpy(rest, buf + cut, (size_t)k);
                    line_out(g, buf, (size_t)cut);
                    memcpy(buf, rest, (size_t)k);
                    col = k;
                } else {
                    line_out(g, buf, (size_t)col);
                    col = 0;
                }
                cut = -1;
            }
            buf[col++] = (char)(b < 0 ? '?' : b);
            if (u == ' ')
                cut = col;
        }
        if (col >= g->width && q < end && *q == ' ') {  /* (a space just past the edge: the break) */
            line_out(g, buf, (size_t)col);
            col = 0, cut = -1;
            while (q < end && *q == ' ')
                q++;
        }
    }
    line_out(g, buf, (size_t)col);
    free(buf);
}

char *gui_print_format(const struct gui_print *p, const char *text, size_t n, size_t *len, int *pages)
{
    struct out o = { NULL, 0, 0, 1 };
    struct pager g;
    int copy, copies = p->copies < 1 ? 1 : p->copies > 99 ? 99 : p->copies;
    memset(&g, 0, sizeof g);
    g.p = p, g.o = &o;
    g.page_cp = p->page ? p->page : cp_active();
    g.width = p->columns - p->margin;
    if (g.width < 10)
        g.width = 10;
    g.body = p->lines - p->top - p->bottom - (p->header ? 2 : 0);
    if (g.body < 1)
        g.body = 1;
    for (copy = 0; copy < copies; copy++) {
        size_t i = 0;
        g.line = -1, g.first = g.pages;
        while (i < n) {
            size_t j = i;
            while (j < n && text[j] != '\n' && text[j] != '\r' && text[j] != '\f')
                j++;
            if (j > i || j >= n || text[j] != '\f')     /* (a form feed alone on its line ends the page only) */
                text_line(&g, text + i, j - i);
            if (j < n && text[j] == '\f') {
                if (g.line < 0)
                    page_begin(&g);             /* (an empty page asked for: a page still) */
                page_end(&g);
                j++;
                if (j < n && text[j] == '\r')
                    j++;
                if (j < n && text[j] == '\n')
                    j++;
            } else if (j < n) {
                j += text[j] == '\r' && j + 1 < n && text[j + 1] == '\n' ? 2 : 1;
            }
            i = j;
        }
        if (!n) {                               /* (nothing: one empty page, its header if any) */
            page_begin(&g);
        }
        page_end(&g);
    }
    if (!o.ok) {
        free(o.b);
        return NULL;
    }
    put(&o, "", 1);                             /* (a NUL after, not counted) */
    if (!o.ok) {
        free(o.b);
        return NULL;
    }
    if (len)
        *len = o.n - 1;
    if (pages)
        *pages = g.pages;
    return o.b;
}

int gui_print_port(const char *to)
{
    char n[8];
    int i;
    for (i = 0; to[i] && to[i] != ':' && i < 5; i++)
        n[i] = (char)(to[i] >= 'a' && to[i] <= 'z' ? to[i] - 32 : to[i]);
    if (to[i] && !(to[i] == ':' && !to[i + 1]))
        return 0;
    n[i] = 0;
    if (!strcmp(n, "PRN"))
        return 1;
    if (!strncmp(n, "LPT", 3) && n[3] >= '1' && n[3] <= '3' && !n[4])
        return n[3] - '0';
    return 0;
}
