/* EDIT's core (docs/v1/edit.md, C2 step E1): the text a line at a time, the keys a terminal sends (xterm's), and
 * the screen in EDIT.COM's look, sent to the terminal by difference. Plain C and the C library's files: built for
 * DJGPP (EDIT.EXE) and for the host's tests. */
#include <dirent.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "glos/cp.h"
#include "ed.h"

/* (the PC's colours) */
enum { BLACK, BLUE, GREEN, CYAN, RED, MAGENTA, BROWN, GREY, DGREY, LBLUE, LGREEN, LCYAN, LRED, LMAGENTA, YELLOW, WHITE };

#define TEXT_FG GREY
#define TEXT_BG BLUE
#define TAB 8

/* CP437's glyphs for the control characters, as the PC's text screen shows them */
static const unsigned short ctrl_glyph[32] = {
    0x0020, 0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022, 0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640,
    0x266A, 0x266B, 0x263C, 0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8, 0x2191, 0x2193,
    0x2192, 0x2190, 0x221F, 0x2194, 0x25B2, 0x25BC,
};

/* ---- the text */

static int room_for(struct ed_line *l, int n)
{
    char *t;
    int r;
    if (n <= l->room)
        return 0;
    r = l->room ? l->room : 16;
    while (r < n)
        r *= 2;
    if (!(t = realloc(l->t, (size_t)r)))
        return -1;
    l->t = t, l->room = r;
    return 0;
}

static int lines_room(struct ed *e, int n)
{
    struct ed_line *l;
    int r;
    if (n <= e->nroom)
        return 0;
    r = e->nroom ? e->nroom : 64;
    while (r < n)
        r *= 2;
    if (!(l = realloc(e->l, (size_t)r * sizeof *l)))
        return -1;
    e->l = l, e->nroom = r;
    return 0;
}

/* A new empty line at `at` (the ones from there move down). */
static int line_new(struct ed *e, int at)
{
    if (lines_room(e, e->nl + 1) != 0)
        return -1;
    memmove(e->l + at + 1, e->l + at, (size_t)(e->nl - at) * sizeof *e->l);
    memset(&e->l[at], 0, sizeof e->l[at]);
    e->nl++;
    return 0;
}

static void line_gone(struct ed *e, int at)
{
    free(e->l[at].t);
    memmove(e->l + at, e->l + at + 1, (size_t)(e->nl - at - 1) * sizeof *e->l);
    e->nl--;
}

static int put_bytes(struct ed_line *l, int x, const char *b, int n)
{
    if (room_for(l, l->n + n) != 0)
        return -1;
    memmove(l->t + x + n, l->t + x, (size_t)(l->n - x));
    memcpy(l->t + x, b, (size_t)n);
    l->n += n;
    return 0;
}

static void cut_bytes(struct ed_line *l, int x, int n)
{
    memmove(l->t + x, l->t + x + n, (size_t)(l->n - x - n));
    l->n -= n;
}

static void text_free(struct ed *e)
{
    int i;
    for (i = 0; i < e->nl; i++)
        free(e->l[i].t);
    free(e->l);
    e->l = 0, e->nl = e->nroom = 0;
}

static int tab_of(const struct ed *e) { return e->tab >= 1 && e->tab <= 16 ? e->tab : TAB; }

/* The column a byte of a line is shown at (tabs to the next multiple of the tab width: eight, or [edit] tabs),
   and the byte at a column. */
static int col_of(const struct ed *e, const struct ed_line *l, int x)
{
    int i, c = 0, t = tab_of(e);
    for (i = 0; i < x && i < l->n; i++)
        c = l->t[i] == '\t' ? (c / t + 1) * t : c + 1;
    return c;
}

static int x_at(const struct ed *e, const struct ed_line *l, int col)
{
    int i, c = 0, next, t = tab_of(e);
    for (i = 0; i < l->n; i++) {
        next = l->t[i] == '\t' ? (c / t + 1) * t : c + 1;
        if (next > col)
            return i;
        c = next;
    }
    return l->n;
}

static const char *base_name(const char *p)
{
    const char *b = p, *q;
    for (q = p; *q; q++)
        if (*q == '\\' || *q == '/' || *q == ':')
            b = q + 1;
    return b;
}

/* ---- files */

static int load(struct ed *e, const char *path)
{
    FILE *f = fopen(path, "rb");
    char *buf = 0, *nb;
    long n = 0, room = 0, i, from;
    size_t got;
    text_free(e);
    e->crlf = 1, e->eofz = 0, e->ro = 0;
    if (!f) {
        if (errno != ENOENT) {
            snprintf(e->msg, sizeof e->msg, "Can't read %s: %s", base_name(path), strerror(errno));
            return -1;
        }
        snprintf(e->msg, sizeof e->msg, "New file");
        return line_new(e, 0);
    }
    for (;;) {
        if (n + 4096 > room) {
            room = room ? room * 2 : 16384;
            if (!(nb = realloc(buf, (size_t)room))) {
                free(buf);
                fclose(f);
                snprintf(e->msg, sizeof e->msg, "%s is too big for the memory there is", base_name(path));
                return -1;
            }
            buf = nb;
        }
        if ((got = fread(buf + n, 1, 4096, f)) == 0)
            break;
        n += (long)got;
    }
    fclose(f);
    if ((f = fopen(path, "r+b")) != 0)          /* (a file DOS says is read-only can't be opened to write) */
        fclose(f);
    else
        e->ro = 1;
    if (n && buf[n - 1] == 0x1A)
        e->eofz = 1, n--;
    for (i = 0; i < n && buf[i] != '\n'; i++)
        ;
    e->crlf = i == n || (i > 0 && buf[i - 1] == '\r');
    for (from = 0, i = 0;; i++) {
        if (i == n || buf[i] == '\n') {
            long end = i;
            if (e->crlf && i < n && end > from && buf[end - 1] == '\r')
                end--;
            if (line_new(e, e->nl) != 0 || put_bytes(&e->l[e->nl - 1], 0, buf + from, (int)(end - from)) != 0) {
                free(buf);
                snprintf(e->msg, sizeof e->msg, "%s is too big for the memory there is", base_name(path));
                return -1;
            }
            from = i + 1;
            if (i == n)
                break;
        }
    }
    free(buf);
    if (e->ro)
        snprintf(e->msg, sizeof e->msg, "%s is read-only", base_name(path));
    return 0;
}

/* Written to a file beside it first, then put in its place: a full disk leaves the old one as it was. */
static int save(struct ed *e, const char *path)
{
    char tmp[300];
    const char *b = base_name(path);
    FILE *f;
    int i, bad = 0;
    snprintf(tmp, sizeof tmp, "%.*sEDIT$$$$.TMP", (int)(b - path), path);
    if (!(f = fopen(tmp, "wb"))) {
        snprintf(e->msg, sizeof e->msg, "Can't write %s: %s", b, strerror(errno));
        return -1;
    }
    for (i = 0; i < e->nl && !bad; i++) {
        if (e->l[i].n && fwrite(e->l[i].t, 1, (size_t)e->l[i].n, f) != (size_t)e->l[i].n)
            bad = 1;
        if (i + 1 < e->nl && fputs(e->crlf ? "\r\n" : "\n", f) == EOF)
            bad = 1;
    }
    if (e->eofz && fputc(0x1A, f) == EOF)
        bad = 1;
    if (fclose(f) != 0)
        bad = 1;
    if (bad) {
        snprintf(e->msg, sizeof e->msg, "Can't write %s: %s", b, strerror(errno ? errno : ENOSPC));
        remove(tmp);
        return -1;
    }
    if (remove(path) != 0 && errno != ENOENT) {
        snprintf(e->msg, sizeof e->msg, "Can't replace %s: %s", b, strerror(errno));
        remove(tmp);
        return -1;
    }
    if (rename(tmp, path) != 0) {
        snprintf(e->msg, sizeof e->msg, "Can't write %s: %s (it is %s now)", b, strerror(errno), base_name(tmp));
        return -1;
    }
    if (path != e->path)
        snprintf(e->path, sizeof e->path, "%s", path);
    e->changed = 0, e->ro = 0;
    snprintf(e->msg, sizeof e->msg, "Wrote %d line%s to %s", e->nl, e->nl == 1 ? "" : "s", b);
    return 0;
}

/* ---- the view */

static int bar_rows(const struct ed *e) { return e->bar && e->rows >= 10 ? 2 : 0; }    /* (E4: nano's bar) */
static int text_rows(const struct ed *e) { return e->rows - 4 - bar_rows(e) > 1 ? e->rows - 4 - bar_rows(e) : 1; }
static int text_cols(const struct ed *e) { return e->cols - 2 > 1 ? e->cols - 2 : 1; }

static void show_cursor(struct ed *e)
{
    int h = text_rows(e), w = text_cols(e), c = col_of(e, &e->l[e->cy], e->cx);
    if (e->cy < e->top)
        e->top = e->cy;
    if (e->cy >= e->top + h)
        e->top = e->cy - h + 1;
    if (c < e->left)
        e->left = c;
    if (c >= e->left + w)
        e->left = c - w + 1;
}

/* ---- editing */

static void changed(struct ed *e) { e->changed = 1; }

static void type_byte(struct ed *e, char ch)
{
    struct ed_line *l = &e->l[e->cy];
    if (e->overwrite && e->cx < l->n) {
        l->t[e->cx++] = ch;
    } else if (put_bytes(l, e->cx, &ch, 1) == 0) {
        e->cx++;
    } else {
        snprintf(e->msg, sizeof e->msg, "Out of memory");
        return;
    }
    changed(e);
}

/* Enter: the line parted at the cursor, the new one indented as this one is (EDIT.COM's). */
static void enter(struct ed *e)
{
    struct ed_line *l;
    int ind = 0, rest;
    if (line_new(e, e->cy + 1) != 0) {
        snprintf(e->msg, sizeof e->msg, "Out of memory");
        return;
    }
    l = &e->l[e->cy];
    while (ind < l->n && ind < e->cx && (l->t[ind] == ' ' || l->t[ind] == '\t'))
        ind++;
    rest = l->n - e->cx;
    if (put_bytes(&e->l[e->cy + 1], 0, l->t, ind) != 0
        || put_bytes(&e->l[e->cy + 1], ind, l->t + e->cx, rest) != 0) {
        line_gone(e, e->cy + 1);
        snprintf(e->msg, sizeof e->msg, "Out of memory");
        return;
    }
    l->n = e->cx;
    e->cy++, e->cx = ind;
    changed(e);
}

/* This line and the next one, one line. */
static int join(struct ed *e, int y)
{
    struct ed_line *a = &e->l[y], *b = &e->l[y + 1];
    if (put_bytes(a, a->n, b->t, b->n) != 0) {
        snprintf(e->msg, sizeof e->msg, "Out of memory");
        return -1;
    }
    line_gone(e, y + 1);
    changed(e);
    return 0;
}

static void backspace(struct ed *e)
{
    if (e->cx > 0) {
        cut_bytes(&e->l[e->cy], --e->cx, 1);
        changed(e);
    } else if (e->cy > 0) {
        int at = e->l[e->cy - 1].n;
        if (join(e, e->cy - 1) == 0)
            e->cy--, e->cx = at;
    }
}

static void del(struct ed *e)
{
    if (e->cx < e->l[e->cy].n) {
        cut_bytes(&e->l[e->cy], e->cx, 1);
        changed(e);
    } else if (e->cy + 1 < e->nl) {
        join(e, e->cy);
    }
}

static int is_word(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'
           || (unsigned char)c >= 0x80;
}

static void word_left(struct ed *e)
{
    const struct ed_line *l;
    if (e->cx == 0) {
        if (e->cy > 0)
            e->cy--, e->cx = e->l[e->cy].n;
        return;
    }
    l = &e->l[e->cy];
    while (e->cx > 0 && !is_word(l->t[e->cx - 1]))
        e->cx--;
    while (e->cx > 0 && is_word(l->t[e->cx - 1]))
        e->cx--;
}

static void word_right(struct ed *e)
{
    const struct ed_line *l = &e->l[e->cy];
    if (e->cx >= l->n) {
        if (e->cy + 1 < e->nl)
            e->cy++, e->cx = 0;
        return;
    }
    while (e->cx < l->n && is_word(l->t[e->cx]))
        e->cx++;
    while (e->cx < l->n && !is_word(l->t[e->cx]))
        e->cx++;
}

/* ---- the selection and the clipboard (E3) */

/* The selection's ends in order: 0 if there is none (or it is empty). */
static int sel_bounds(const struct ed *e, int *y0, int *x0, int *y1, int *x1)
{
    if (!e->sel_on || (e->sy == e->cy && e->sx == e->cx))
        return 0;
    if (e->sy < e->cy || (e->sy == e->cy && e->sx < e->cx))
        *y0 = e->sy, *x0 = e->sx, *y1 = e->cy, *x1 = e->cx;
    else
        *y0 = e->cy, *x0 = e->cx, *y1 = e->sy, *x1 = e->sx;
    return 1;
}

static int has_sel(const struct ed *e)
{
    int a, b, c, d;
    return sel_bounds(e, &a, &b, &c, &d);
}

/* What is between two places, with \n between lines: malloc()ed (n its length), or 0. */
static char *range_copy(const struct ed *e, int y0, int x0, int y1, int x1, int *n)
{
    long len = 0;
    int y, at = 0;
    char *t;
    for (y = y0; y <= y1; y++)
        len += (y == y1 ? x1 : e->l[y].n) - (y == y0 ? x0 : 0) + (y < y1);
    if (!(t = malloc((size_t)len + 1)))
        return 0;
    for (y = y0; y <= y1; y++) {
        int from = y == y0 ? x0 : 0, to = y == y1 ? x1 : e->l[y].n;
        memcpy(t + at, e->l[y].t + from, (size_t)(to - from));
        at += to - from;
        if (y < y1)
            t[at++] = '\n';
    }
    t[at] = 0;
    *n = at;
    return t;
}

/* What is between two places taken away: the cursor where it began. */
static void range_cut(struct ed *e, int y0, int x0, int y1, int x1)
{
    struct ed_line *a = &e->l[y0];
    if (y0 == y1) {
        cut_bytes(a, x0, x1 - x0);
    } else {
        struct ed_line *b = &e->l[y1];
        a->n = x0;
        if (put_bytes(a, x0, b->t + x1, b->n - x1) != 0) {
            snprintf(e->msg, sizeof e->msg, "Out of memory");
            return;
        }
        while (y1 > y0)
            line_gone(e, y1--);
    }
    e->cy = y0, e->cx = x0;
    e->sel_on = 0;
    changed(e);
}

static void sel_delete(struct ed *e)
{
    int y0, x0, y1, x1;
    if (sel_bounds(e, &y0, &x0, &y1, &x1))
        range_cut(e, y0, x0, y1, x1);
    e->sel_on = 0;
}

/* Text put in at the cursor (\n or \r\n between lines, the code page's bytes): the cursor after it. */
static void text_in(struct ed *e, const char *t, int n)
{
    int i, from = 0;
    for (i = 0; i <= n; i++) {
        if (i < n && t[i] != '\n')
            continue;
        {
            int end = i > from && t[i - 1] == '\r' && i < n ? i - 1 : i;
            if (put_bytes(&e->l[e->cy], e->cx, t + from, end - from) != 0) {
                snprintf(e->msg, sizeof e->msg, "Out of memory");
                return;
            }
            e->cx += end - from;
        }
        if (i < n) {                            /* (a line's end: the rest of this line goes to a new one) */
            struct ed_line *l;
            if (line_new(e, e->cy + 1) != 0) {
                snprintf(e->msg, sizeof e->msg, "Out of memory");
                return;
            }
            l = &e->l[e->cy];
            if (put_bytes(&e->l[e->cy + 1], 0, l->t + e->cx, l->n - e->cx) != 0)
                return;
            l->n = e->cx;
            e->cy++, e->cx = 0;
        }
        from = i + 1;
    }
    changed(e);
}

/* The clipboard: the host's (GLOS's, shared with Notepad: UTF-8) or the editor's own. */
static void clip_set(struct ed *e, const char *t, int n)
{
    char *u, *c;
    int i;
    free(e->clip);
    e->clip = 0, e->nclip = 0;
    if ((c = malloc((size_t)n + 1)) != 0) {
        memcpy(c, t, (size_t)n);
        c[n] = 0;
        e->clip = c, e->nclip = n;
    }
    if (!e->clip_put || !c)
        return;
    if (!(u = malloc((size_t)n * 3 + 1)))
        return;
    for (i = 0; i < n; i++)                     /* (a NUL can't go through: a space) */
        if (!c[i])
            c[i] = ' ';
    n = cp_to_utf8(e->page, c, u, n * 3 + 1);
    e->clip_put(e->ctx, u, n);
    free(u);
}

static char *clip_take(struct ed *e, int *n)
{
    char *u, *t;
    int got, bad;
    if (!e->clip_get) {
        if (!e->clip)
            return 0;
        if ((t = malloc((size_t)e->nclip + 1)) != 0)
            memcpy(t, e->clip, (size_t)e->nclip + 1);
        *n = e->nclip;
        return t;
    }
    if (!(u = e->clip_get(e->ctx, &got)))
        return 0;
    if (!(t = malloc((size_t)got + 1))) {
        free(u);
        return 0;
    }
    if ((bad = cp_from_utf8(e->page, u, t, got + 1)) > 0)
        snprintf(e->msg, sizeof e->msg, "%d character%s not in code page %d: ?", bad, bad == 1 ? "" : "s", e->page);
    free(u);
    *n = (int)strlen(t);
    return t;
}

static void do_copy(struct ed *e, int cut)
{
    int y0, x0, y1, x1, n;
    char *t;
    if (!sel_bounds(e, &y0, &x0, &y1, &x1))
        return;
    if (!(t = range_copy(e, y0, x0, y1, x1, &n))) {
        snprintf(e->msg, sizeof e->msg, "Out of memory");
        return;
    }
    clip_set(e, t, n);
    free(t);
    if (cut)
        range_cut(e, y0, x0, y1, x1);
}

static void do_paste(struct ed *e)
{
    int n;
    char *t = clip_take(e, &n);
    if (!t) {
        snprintf(e->msg, sizeof e->msg, "The clipboard has no text");
        return;
    }
    sel_delete(e);
    text_in(e, t, n);
    free(t);
}

/* Ctrl+K (nano's): the selection cut, or the line; Ctrl+K again adds the next line to what was cut. */
static void cut_line(struct ed *e, int again)
{
    struct ed_line *l = &e->l[e->cy];
    char *t;
    int n, last = e->cy + 1 == e->nl;
    if (has_sel(e)) {
        do_copy(e, 1);
        return;
    }
    if (last && !l->n)
        return;
    n = (again ? e->nclip : 0) + l->n + !last;
    if (!(t = malloc((size_t)n + 1)))
        return;
    if (again && e->clip)
        memcpy(t, e->clip, (size_t)e->nclip);
    memcpy(t + (again ? e->nclip : 0), l->t, (size_t)l->n);
    if (!last)
        t[n - 1] = '\n';
    clip_set(e, t, n);
    free(t);
    if (last)
        l->n = 0;
    else
        line_gone(e, e->cy);
    e->cx = 0;
    changed(e);
}

/* ---- Find and Change (E3) */

static int lower_c(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int match_at(const struct ed *e, const struct ed_line *l, int x, const char *w, int n)
{
    int i;
    if (x + n > l->n)
        return 0;
    for (i = 0; i < n; i++)
        if (e->find_case ? l->t[x + i] != w[i] : lower_c((unsigned char)l->t[x + i]) != lower_c((unsigned char)w[i]))
            return 0;
    if (e->find_word && ((x > 0 && is_word(l->t[x - 1])) || (x + n < l->n && is_word(l->t[x + n]))))
        return 0;
    return 1;
}

/* The next match from (y, x) on (wrap: from the top again after the end, up to where it began): 1 and where. */
static int find_from(const struct ed *e, int y, int x, int wrap, int *fy, int *fx)
{
    int n = (int)strlen(e->find), pass, yy, xx;
    if (!n)
        return 0;
    for (pass = 0; pass < (wrap ? 2 : 1); pass++)
        for (yy = pass ? 0 : y; yy < e->nl && (!pass || yy <= y); yy++)
            for (xx = (!pass && yy == y) ? x : 0; xx + n <= e->l[yy].n; xx++) {
                if (pass && yy == y && xx >= x)
                    return 0;
                if (match_at(e, &e->l[yy], xx, e->find, n)) {
                    *fy = yy, *fx = xx;
                    return 1;
                }
            }
    return 0;
}

static int find_next(struct ed *e, int wrap)
{
    int fy, fx;
    if (!find_from(e, e->cy, e->cx, wrap, &fy, &fx))
        return 0;
    e->sel_on = 1, e->sy = fy, e->sx = fx;      /* (the match selected, the cursor at its end) */
    e->cy = fy, e->cx = fx + (int)strlen(e->find);
    e->want = col_of(e, &e->l[e->cy], e->cx);
    show_cursor(e);
    return 1;
}

/* The match selected now changed: the cursor after what went in. */
static void change_one(struct ed *e)
{
    int y0, x0, y1, x1;
    if (!sel_bounds(e, &y0, &x0, &y1, &x1))
        return;
    range_cut(e, y0, x0, y1, x1);
    text_in(e, e->field2, e->nfield2);
    e->changes++;
}

static int change_all(struct ed *e)
{
    int y, x, n = (int)strlen(e->find), m = e->nfield2, count = 0;
    if (!n)
        return 0;
    for (y = 0; y < e->nl; y++)
        for (x = 0; x + n <= e->l[y].n;) {
            if (!match_at(e, &e->l[y], x, e->find, n)) {
                x++;
                continue;
            }
            cut_bytes(&e->l[y], x, n);
            if (put_bytes(&e->l[y], x, e->field2, m) != 0) {
                snprintf(e->msg, sizeof e->msg, "Out of memory");
                return count;
            }
            x += m;
            count++;
        }
    if (count) {
        changed(e);
        e->sel_on = 0;
        if (e->cx > e->l[e->cy].n)
            e->cx = e->l[e->cy].n;
    }
    return count;
}

/* The word at the cursor, for Find's field (as EDIT.COM's). */
static void word_here(const struct ed *e, char *out, int room)
{
    const struct ed_line *l = &e->l[e->cy];
    int a = e->cx, b = e->cx;
    while (a > 0 && is_word(l->t[a - 1]))
        a--;
    while (b < l->n && is_word(l->t[b]))
        b++;
    snprintf(out, (size_t)room, "%.*s", b - a, l->t + a);
}

/* ---- the menus and the dialogs (E2): EDIT.COM's */

enum { CMD_NONE, CMD_NEW, CMD_OPEN, CMD_SAVE, CMD_SAVEAS, CMD_EXIT, CMD_CUT, CMD_COPY, CMD_PASTE, CMD_CLEAR,
       CMD_FIND, CMD_REPEAT, CMD_CHANGE, CMD_SHORTCUTS, CMD_KEYS, CMD_ABOUT };
enum { ACT_NONE, ACT_EXIT, ACT_NEW, ACT_OPEN, ACT_END };     /* (ACT_END, API 2.39: GLOS may end, once saved) */
enum { DLG_NONE, DLG_OPEN, DLG_SAVEAS, DLG_ASK, DLG_MSG, DLG_REPLACE, DLG_FIND, DLG_CHANGE, DLG_VERIFY, DLG_HELP };

struct mitem {
    const char *label;                  /* 0: a line between items */
    char hot;
    const char *keys, *hint;
    int cmd;
};

static const struct mitem file_menu[] = {
    { "New", 'N', "", "Takes the file away, for a new one", CMD_NEW },
    { "Open...", 'O', "", "Loads a file", CMD_OPEN },
    { "Save", 'S', "Ctrl+O", "Saves the file", CMD_SAVE },
    { "Save As...", 'A', "", "Saves the file under a name of its own", CMD_SAVEAS },
    { 0, 0, 0, 0, 0 },
    { "Exit", 'X', "Ctrl+X", "Leaves the editor", CMD_EXIT },
    { 0, 1, 0, 0, 0 } };
static const struct mitem edit_menu[] = {
    { "Cut", 't', "Shift+Del", "Takes the selection to the clipboard", CMD_CUT },
    { "Copy", 'C', "Ctrl+Ins", "Copies the selection to the clipboard", CMD_COPY },
    { "Paste", 'P', "Shift+Ins", "Puts the clipboard's text in", CMD_PASTE },
    { "Clear", 'e', "Del", "Takes the selection away", CMD_CLEAR },
    { 0, 1, 0, 0, 0 } };
static const struct mitem search_menu[] = {
    { "Find...", 'F', "Ctrl+W", "Finds text", CMD_FIND },
    { "Repeat Last Find", 'R', "F3", "Finds the same text again", CMD_REPEAT },
    { "Change...", 'C', "Ctrl+\\", "Finds text and puts other text in its place", CMD_CHANGE },
    { 0, 1, 0, 0, 0 } };
static const struct mitem options_menu[] = {
    { "Shortcut Bar", 'S', "", "nano's keys at the bottom of the screen", CMD_SHORTCUTS },
    { 0, 1, 0, 0, 0 } };
static const struct mitem help_menu[] = {
    { "Keys", 'K', "F1", "The editor's keys", CMD_KEYS },
    { "About...", 'A', "", "The editor's name and version", CMD_ABOUT },
    { 0, 1, 0, 0, 0 } };
static const struct { const char *title; char hot; const struct mitem *items; } menus[] = {
    { "File", 'F', file_menu }, { "Edit", 'E', edit_menu }, { "Search", 'S', search_menu },
    { "Options", 'O', options_menu }, { "Help", 'H', help_menu } };
#define NMENUS 5

static int nitems(int m)
{
    int n = 0;
    while (menus[m].items[n].label || !menus[m].items[n].hot)
        n++;
    return n;
}

/* An item that does something now (Cut and Copy: a selection; Repeat Last Find: a Find before it). */
static int has_sel(const struct ed *e);

static int cmd_ready(const struct ed *e, int cmd)
{
    if (cmd == CMD_CUT || cmd == CMD_COPY || cmd == CMD_CLEAR)
        return has_sel(e);
    if (cmd == CMD_REPEAT)
        return e->find[0] != 0;
    return 1;
}

static int upper_c(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

/* The menu bar's titles: where each one is (its first letter's column) */
static int menu_x(int m)
{
    int i, x = 2;
    for (i = 0; i < m; i++)
        x += (int)strlen(menus[i].title) + 2;
    return x;
}

static void do_cmd(struct ed *e, int cmd);

static void name_free(struct ed *e)
{
    free(e->names);
    e->names = 0, e->nnames = e->sel = e->ltop = 0;
}

static int pat_match(const char *p, const char *n)
{
    for (; *p; p++, n++) {
        if (*p == '*') {
            for (; *n; n++)
                if (pat_match(p + 1, n))
                    return 1;
            return pat_match(p + 1, n);
        }
        if (!*n || (*p != '?' && upper_c((unsigned char)*p) != upper_c((unsigned char)*n)))
            return 0;
    }
    return !*n;
}

static int by_kind_name(const void *a, const void *b)
{
    const struct ed_name *x = a, *y = b;
    if (x->dir != y->dir)
        return y->dir - x->dir;
    if (!strcmp(x->n, ".."))
        return -1;
    if (!strcmp(y->n, ".."))
        return 1;
    {
        const char *p = x->n, *q = y->n;
        for (; *p && upper_c((unsigned char)*p) == upper_c((unsigned char)*q); p++, q++)
            ;
        return upper_c((unsigned char)*p) - upper_c((unsigned char)*q);
    }
}

/* A dialog's folder joined to a name (its separator the folder's own: / on the host, \ or / under DOS). */
static void in_dir(const struct ed *e, const char *name, char *out, int room)
{
    size_t n = strlen(e->ddir);
    char sep = strchr(e->ddir, '\\') ? '\\' : '/';
    if (!n)
        snprintf(out, (size_t)room, "%s", name);
    else
        snprintf(out, (size_t)room, "%s%s%s", e->ddir, e->ddir[n - 1] == '\\' || e->ddir[n - 1] == '/'
                 || e->ddir[n - 1] == ':' ? "" : (char[2]){ sep, 0 }, name);
}

/* Open's list: its folder's subfolders and the files its pattern takes. */
static void list_load(struct ed *e)
{
    DIR *d;
    struct dirent *de;
    struct stat st;
    char p[600];
    int room = 0;
    name_free(e);
    if (!(d = opendir(e->ddir[0] ? e->ddir : ".")))
        return;
    while ((de = readdir(d)) != 0) {
        int isdir;
        if (!strcmp(de->d_name, "."))
            continue;
        in_dir(e, de->d_name, p, sizeof p);
        isdir = stat(p, &st) == 0 && S_ISDIR(st.st_mode);
        if (!isdir && !pat_match(e->filter, de->d_name))
            continue;
        if (e->nnames == room) {
            struct ed_name *nn = realloc(e->names, (size_t)(room = room ? room * 2 : 32) * sizeof *nn);
            if (!nn)
                break;
            e->names = nn;
        }
        snprintf(e->names[e->nnames].n, sizeof e->names[0].n, "%s", de->d_name);
        e->names[e->nnames++].dir = isdir;
    }
    closedir(d);
    if (e->nnames)
        qsort(e->names, (size_t)e->nnames, sizeof *e->names, by_kind_name);
}

/* The folder a dialog shows: the host's "here" with the dialog's relative folder applied, or a whole one. */
static void shown_dir(const struct ed *e, char *out, int room)
{
    char here[300] = "", *s;
    const char *p = e->ddir;
    int whole = p[0] == '/' || p[0] == '\\' || (p[0] && p[1] == ':');
    if (!whole && e->where)
        e->where(e->ctx, here, sizeof here);
    if (whole)
        here[0] = 0;
    while (*p) {
        char part[100];
        int n = 0;
        while (*p && *p != '/' && *p != '\\' && n < (int)sizeof part - 1)
            part[n++] = *p++;
        part[n] = 0;
        if (*p)
            p++;
        if (!strcmp(part, "..")) {
            if ((s = strrchr(here, '\\')) != 0 && s > here && s[-1] != ':')
                *s = 0;
            else if (s)
                s[1] = 0;
        } else if (n) {
            size_t h = strlen(here);
            snprintf(here + h, sizeof here - h, "%s%s", h && here[h - 1] != '\\' ? "\\" : "", part);
        } else if (!here[0]) {
            snprintf(here, sizeof here, "\\");
        }
    }
    for (s = here; *s; s++)
        if (*s == '/')
            *s = '\\';
    snprintf(out, (size_t)room, "%s", here);
}

static void dlg_open(struct ed *e)
{
    e->dlg = DLG_OPEN, e->focus = 0;
    snprintf(e->filter, sizeof e->filter, "*.*");
    snprintf(e->field, sizeof e->field, "%s", e->filter);
    e->nfield = (int)strlen(e->field);
    e->field_new = 1;
    list_load(e);
}

static void dlg_saveas(struct ed *e, int act)
{
    /* (its folder the file's own, or for a new file the one Open was last in; the name typed is in it) */
    const char *b = base_name(e->path);
    e->dlg = DLG_SAVEAS, e->focus = 0, e->act = act;
    if (e->path[0])
        snprintf(e->ddir, sizeof e->ddir, "%.*s", (int)(b - e->path), e->path);
    snprintf(e->field, sizeof e->field, "%s", b);
    e->nfield = (int)strlen(e->field);
    e->field_new = 1;
}

static void dlg_msg(struct ed *e, const char *title, const char *a, const char *b)
{
    e->dlg = DLG_MSG, e->focus = 0;
    snprintf(e->box_title, sizeof e->box_title, "%s", title);
    snprintf(e->box[0], sizeof e->box[0], "%s", a);
    snprintf(e->box[1], sizeof e->box[1], "%s", b ? b : "");
    e->box[2][0] = 0;
}

static void new_file(struct ed *e)
{
    text_free(e);
    line_new(e, 0);
    e->path[0] = 0;
    e->changed = e->eofz = e->ro = 0, e->crlf = 1;
    e->cy = e->cx = e->want = e->top = e->left = 0;
}

/* After a question or a dialog: what was asked for (exit, a new file, another one opened; GLOS may end). */
static void after(struct ed *e, int act)
{
    e->act = ACT_NONE;
    if (act == ACT_EXIT)
        e->done = 1;
    else if (act == ACT_NEW)
        new_file(e);
    else if (act == ACT_OPEN)
        dlg_open(e);
    else if (act == ACT_END)                    /* (2.39: saved, or not wanted: GLOS may end) */
        e->end_answer = ED_END_YES;
}

/* What was asked for given up (Cancel, Esc, a save that failed): GLOS's asking (2.39) told no. */
static void act_drop(struct ed *e)
{
    if (e->act == ACT_END)
        e->end_answer = ED_END_NO;
    e->act = ACT_NONE;
}

/* A changed file, before exit, New or Open: save it? (EDIT.COM's question) */
static void ask_save(struct ed *e, int act)
{
    if (!e->changed) {
        after(e, act);
        return;
    }
    e->dlg = DLG_ASK, e->focus = 0, e->act = act;
}

/* Ctrl+O, Ctrl+S: saved, or Save As (a new file, or one that is read-only). Then, saved, what was asked. */
static void save_key(struct ed *e, int act)
{
    if (!e->path[0] || e->ro) {
        dlg_saveas(e, act);
        return;
    }
    if (save(e, e->path) == 0) {
        after(e, act);
    } else {
        if (act == ACT_END)
            act_drop(e);
        dlg_msg(e, "Error", e->msg, 0);
    }
}

/* A file opened from the Open dialog: the old text kept if it can't be read. */
static void open_file(struct ed *e, const char *path)
{
    struct ed_line *l = e->l;
    int nl = e->nl, nroom = e->nroom, crlf = e->crlf, eofz = e->eofz, ro = e->ro;
    e->l = 0, e->nl = e->nroom = 0;
    if (load(e, path) != 0) {
        char why[160];
        snprintf(why, sizeof why, "%s", e->msg);
        text_free(e);
        e->l = l, e->nl = nl, e->nroom = nroom, e->crlf = crlf, e->eofz = eofz, e->ro = ro;
        dlg_msg(e, "Error", why, 0);
        return;
    }
    while (nl > 0)
        free(l[--nl].t);
    free(l);
    snprintf(e->path, sizeof e->path, "%s", path);
    e->changed = 0;
    e->cy = e->cx = e->want = e->top = e->left = 0;
}

static void do_cmd(struct ed *e, int cmd)
{
    e->menu = -1, e->drop = 0;
    switch (cmd) {
    case CMD_NEW: ask_save(e, ACT_NEW); break;
    case CMD_OPEN: ask_save(e, ACT_OPEN); break;
    case CMD_SAVE: save_key(e, ACT_NONE); break;
    case CMD_SAVEAS: dlg_saveas(e, ACT_NONE); break;
    case CMD_EXIT: ask_save(e, ACT_EXIT); break;
    case CMD_ABOUT:
        dlg_msg(e, "About", "GLOS Editor 1.0: EDIT's look, nano's keys", "For GLOS's console, the Terminal and SSH");
        break;
    case CMD_CUT: do_copy(e, 1); break;
    case CMD_COPY: do_copy(e, 0); break;
    case CMD_PASTE: do_paste(e); break;
    case CMD_CLEAR: sel_delete(e); break;
    case CMD_FIND:
    case CMD_CHANGE:
        e->dlg = cmd == CMD_FIND ? DLG_FIND : DLG_CHANGE, e->focus = 0;
        if (has_sel(e) && e->sy == e->cy) {     /* (a selection on one line, or the word here: what to find) */
            int a = e->sx < e->cx ? e->sx : e->cx, b = e->sx < e->cx ? e->cx : e->sx;
            snprintf(e->field, sizeof e->field, "%.*s", b - a, e->l[e->cy].t + a);
        } else {
            word_here(e, e->field, sizeof e->field);
            if (!e->field[0])
                snprintf(e->field, sizeof e->field, "%s", e->find);
        }
        e->nfield = (int)strlen(e->field);
        e->field_new = 1;
        if (cmd == CMD_CHANGE)
            e->nfield2 = (int)strlen(e->field2);
        break;
    case CMD_REPEAT:
        if (!find_next(e, 1))
            dlg_msg(e, "Find", "Match not found", 0);
        break;
    case CMD_KEYS:
        e->dlg = DLG_HELP, e->focus = 0, e->help_top = 0;
        break;
    case CMD_SHORTCUTS:                         /* (E4) nano's bar, on or off for now ([edit] shortcuts: as it starts) */
        e->bar = !e->bar;
        snprintf(e->msg, sizeof e->msg, e->bar ? "The shortcut bar is on" : "The shortcut bar is off");
        show_cursor(e);
        break;
    default: break;
    }
}

/* -- the keys while the menu bar is in use */
static void menu_key(struct ed *e, int k)
{
    int n = nitems(e->menu), i, kk = k & ~ED_ALT;
    if (k == ED_K_ESC || k == (ED_K_F1 + 9)) {
        if (e->drop && k == ED_K_ESC)
            e->drop = 0;
        else
            e->menu = -1, e->drop = 0;
        return;
    }
    if (k == ED_K_LEFT || k == ED_K_RIGHT) {
        e->menu = (e->menu + (k == ED_K_LEFT ? NMENUS - 1 : 1)) % NMENUS;
        e->mi = 0;
        return;
    }
    if (!e->drop) {
        if (k == 13 || k == ED_K_DOWN || k == ED_K_UP) {
            e->drop = 1, e->mi = 0;
            return;
        }
        for (i = 0; i < NMENUS; i++)            /* (a title's letter, with Alt or without) */
            if (upper_c(kk) == menus[i].hot)
                e->menu = i, e->drop = 1, e->mi = 0;
        return;
    }
    if (k == ED_K_DOWN || k == ED_K_UP) {
        int d = k == ED_K_DOWN ? 1 : n - 1;
        do
            e->mi = (e->mi + d) % n;
        while (!menus[e->menu].items[e->mi].label);
        return;
    }
    if (k == ED_K_HOME || k == ED_K_END) {
        e->mi = k == ED_K_HOME ? 0 : n - 1;
        return;
    }
    if (k == 13) {
        if (cmd_ready(e, menus[e->menu].items[e->mi].cmd))
            do_cmd(e, menus[e->menu].items[e->mi].cmd);
        return;
    }
    if (k & ED_ALT) {                           /* (Alt+another title: its menu) */
        for (i = 0; i < NMENUS; i++)
            if (upper_c(kk) == menus[i].hot)
                e->menu = i, e->mi = 0;
        return;
    }
    for (i = 0; i < n; i++)                     /* (an item's letter) */
        if (menus[e->menu].items[i].label && upper_c(kk) == upper_c(menus[e->menu].items[i].hot)
            && cmd_ready(e, menus[e->menu].items[i].cmd)) {
            do_cmd(e, menus[e->menu].items[i].cmd);
            return;
        }
}

/* -- the keys in a dialog. focus: 0 the field (or the first button), 1 the list, then the buttons */
static int dlg_buttons(const struct ed *e)
{
    return e->dlg == DLG_ASK || e->dlg == DLG_CHANGE || e->dlg == DLG_VERIFY ? 3
           : e->dlg == DLG_MSG || e->dlg == DLG_HELP ? 1 : 2;
}

/* (focus: Open's 0 field, 1 list; Find's 0 field, 1 and 2 its boxes; Change's 0 and 1 fields, 2 and 3 boxes) */
static int dlg_first_button(const struct ed *e)
{
    return e->dlg == DLG_OPEN ? 2 : e->dlg == DLG_SAVEAS ? 1 : e->dlg == DLG_FIND ? 3 : e->dlg == DLG_CHANGE ? 4 : 0;
}

static void field_key(struct ed *e, int k)
{
    if (e->field_new && (k == 8 || (k >= 0x20 && k < 0x100 && k != 0x7F)))
        e->nfield = 0, e->field[0] = 0;
    e->field_new = 0;
    if (k == 8) {
        if (e->nfield)
            e->field[--e->nfield] = 0;
    } else if (k >= 0x20 && k < 0x100 && k != 0x7F && e->nfield < (int)sizeof e->field - 1) {
        e->field[e->nfield++] = (char)k;
        e->field[e->nfield] = 0;
    }
}

static void list_show(struct ed *e, int rows)
{
    if (e->sel < e->ltop)
        e->ltop = e->sel;
    if (e->sel >= e->ltop + rows)
        e->ltop = e->sel - rows + 1;
}

static int list_rows(const struct ed *e)
{
    int h = e->rows - 12;
    return h < 3 ? 3 : h > 12 ? 12 : h;
}

/* Open's Enter: a pattern (the list made again), a folder (gone into), or a file (opened). */
static void open_enter(struct ed *e, const char *name, int isdir)
{
    char p[600];
    struct stat st;
    if (strchr(name, '*') || strchr(name, '?')) {
        const char *b = base_name(name);
        if (b != name) {
            snprintf(p, sizeof p, "%.*s", (int)(b - name), name);
            snprintf(e->ddir, sizeof e->ddir, "%s", p);
        }
        snprintf(e->filter, sizeof e->filter, "%s", b);
        list_load(e);
        snprintf(e->field, sizeof e->field, "%s", e->filter);
        e->nfield = (int)strlen(e->field);
        return;
    }
    if (name[0] == '/' || name[0] == '\\' || (name[0] && name[1] == ':'))
        snprintf(p, sizeof p, "%s", name);
    else
        in_dir(e, name, p, sizeof p);
    if (isdir || (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) || (name[0] && name[1] == ':' && !name[2])) {
        snprintf(e->ddir, sizeof e->ddir, "%s", p);
        list_load(e);
        snprintf(e->field, sizeof e->field, "%s", e->filter);
        e->nfield = (int)strlen(e->field);
        return;
    }
    e->dlg = DLG_NONE;
    name_free(e);
    open_file(e, p);
}

/* Save As's name in its folder (a whole path as it is). */
static void saveas_path(const struct ed *e, char *p, int room)
{
    const char *f = e->field;
    if (f[0] == '/' || f[0] == '\\' || (f[0] && f[1] == ':'))
        snprintf(p, (size_t)room, "%s", f);
    else
        in_dir(e, f, p, room);
}

static void saveas_enter(struct ed *e)
{
    struct stat st;
    char p[600];
    if (!e->nfield)
        return;
    saveas_path(e, p, sizeof p);
    if (e->dlg == DLG_SAVEAS && stat(p, &st) == 0 && strcmp(p, e->path)) {
        e->dlg = DLG_REPLACE, e->focus = 1;     /* ("No" first, as EDIT.COM's) */
        return;
    }
    e->dlg = DLG_NONE;
    if (save(e, p) == 0) {
        after(e, e->act);
    } else {
        if (e->act == ACT_END)
            act_drop(e);
        dlg_msg(e, "Error", e->msg, 0);
    }
}

static const char *const help_text[] = {
    "Moving",
    "  Arrows, Home, End, PgUp, PgDn    by a character, a line's end, a screen",
    "  Ctrl+Left, Ctrl+Right            by a word",
    "  Ctrl+Home, Ctrl+End              to the file's start or end",
    "  Ctrl+C                           where the cursor is",
    "Selecting and the clipboard (GLOS's, shared with Notepad)",
    "  Shift with a moving key          selects",
    "  Shift+Del, Ctrl+Ins, Shift+Ins   cut, copy, paste",
    "  Ctrl+K, Ctrl+U                   cut the line (again: the next one too), paste",
    "  Del, Backspace                   take the selection away",
    "Files",
    "  Ctrl+O, Ctrl+S                   save",
    "  Ctrl+X                           exit (a changed file: save it? asked)",
    "  F10 or Alt+F                     the File menu: New, Open, Save As",
    "Finding",
    "  Ctrl+W                           find",
    "  F3, Alt+W                        find again",
    "  Ctrl+\\                           change (find, and put other text in)",
    "Other keys",
    "  Ins                              overwrite, or put in",
    "  F10, Alt+a menu's letter         the menus",
    "  F1, Ctrl+G                       these keys",
    "  Esc                              a menu or a dialog closed",
    "  Options, Shortcut Bar (EDIT /N)  nano's keys at the bottom",
    "The mouse (where the terminal has one: SSH's)",
    "  Click, drag, Shift+click         the cursor there, a selection",
    "  The wheel                        three lines up or down",
};

static int help_lines(void) { return (int)(sizeof help_text / sizeof help_text[0]); }
static int help_rows(const struct ed *e) { return e->rows - 8 > 3 ? e->rows - 8 : 3; }

/* Find's and Change's buttons: Find's OK (-1: Enter), Change's Find and Verify (0), Change All (1); Cancel. */
static void find_go(struct ed *e, int button)
{
    int cancel = e->dlg == DLG_FIND ? button == 1 : button == 2;
    if (cancel) {
        e->dlg = DLG_NONE;
        return;
    }
    if (!e->nfield)
        return;
    snprintf(e->find, sizeof e->find, "%s", e->field);
    if (e->dlg == DLG_FIND) {
        e->dlg = DLG_NONE;
        if (!find_next(e, 1))
            dlg_msg(e, "Find", "Match not found", 0);
        return;
    }
    e->changes = 0;
    if (button == 1) {                          /* Change All */
        int n = change_all(e);
        char t[60];
        snprintf(t, sizeof t, "Changed %d time%s", n, n == 1 ? "" : "s");
        if (n)
            dlg_msg(e, "Change", "Change complete", t);
        else
            dlg_msg(e, "Change", "Match not found", 0);
        return;
    }
    e->sel_on = 0;                              /* Find and Verify: from the cursor to the end */
    if (!find_next(e, 0)) {
        dlg_msg(e, "Change", "Match not found", 0);
        return;
    }
    e->dlg = DLG_VERIFY, e->focus = 0;
}

static void dlg_key(struct ed *e, int k)
{
    int nb = dlg_buttons(e), fb = dlg_first_button(e), last = fb + nb - 1, button = e->focus - fb;
    if (k == ED_K_ESC || k == 3 || k == 7) {    /* (Esc, Ctrl+C, Ctrl+G: Cancel) */
        int was = e->dlg;
        e->dlg = DLG_NONE;
        name_free(e);
        if (was == DLG_REPLACE)
            e->dlg = DLG_SAVEAS, e->focus = 0;
        if (was != DLG_REPLACE)
            act_drop(e);
        return;
    }
    if (k == 9 || k == (9 | ED_SHIFT)) {        /* Tab, Shift+Tab: the next or last thing */
        e->focus = k == 9 ? (e->focus >= last ? 0 : e->focus + 1) : (e->focus <= 0 ? last : e->focus - 1);
        e->field_new = e->focus == 0;
        e->field2_new = e->dlg == DLG_CHANGE && e->focus == 1;
        return;
    }
    if (e->dlg == DLG_HELP) {
        int n = help_lines(), rows = help_rows(e);
        if (k == ED_K_DOWN && e->help_top + rows < n)
            e->help_top++;
        else if (k == ED_K_UP && e->help_top > 0)
            e->help_top--;
        else if (k == ED_K_PGDN)
            e->help_top = e->help_top + rows < n - rows ? e->help_top + rows : (n > rows ? n - rows : 0);
        else if (k == ED_K_PGUP)
            e->help_top = e->help_top > rows ? e->help_top - rows : 0;
        else if (k == 13 || k == ' ')
            e->dlg = DLG_NONE;
        return;
    }
    if (e->dlg == DLG_VERIFY) {                 /* Change this one? Change, Skip, Cancel */
        int kk = upper_c(k);
        if (k == ED_K_LEFT || k == ED_K_RIGHT) {
            e->focus = (e->focus + (k == ED_K_LEFT ? 2 : 1)) % 3;
            return;
        }
        if (k == 13 || k == ' ')
            kk = "CSN"[e->focus];
        if (kk == 'C')
            change_one(e);
        if (kk == 'C' || kk == 'S') {
            if (!find_next(e, 0)) {
                char t[60];
                snprintf(t, sizeof t, "Changed %d time%s", e->changes, e->changes == 1 ? "" : "s");
                dlg_msg(e, "Change", "Change complete", t);
            }
        } else if (kk == 'N') {
            e->dlg = DLG_NONE;
        }
        return;
    }
    if ((e->dlg == DLG_FIND && (e->focus == 1 || e->focus == 2))
        || (e->dlg == DLG_CHANGE && (e->focus == 2 || e->focus == 3))) {  /* a box: Space ticks it */
        int which = e->focus - (e->dlg == DLG_FIND ? 1 : 2);
        if (k == ' ') {
            if (which)
                e->find_word = !e->find_word;
            else
                e->find_case = !e->find_case;
        } else if (k == 13) {
            find_go(e, e->dlg == DLG_CHANGE ? 0 : -1);
        }
        return;
    }
    if (e->dlg == DLG_FIND || e->dlg == DLG_CHANGE) {
        if (e->focus >= fb) {
            if (k == 13 || k == ' ')
                find_go(e, button);
            else if (k == ED_K_LEFT || k == ED_K_RIGHT)
                e->focus = fb + (button + (k == ED_K_LEFT ? nb - 1 : 1)) % nb;
            return;
        }
        if (k == 13) {
            find_go(e, e->dlg == DLG_CHANGE ? 0 : -1);
            return;
        }
        if (e->dlg == DLG_CHANGE && e->focus == 1) {    /* (Change To's field) */
            if (e->field2_new && (k == 8 || (k >= 0x20 && k < 0x100 && k != 0x7F)))
                e->nfield2 = 0, e->field2[0] = 0;
            e->field2_new = 0;
            if (k == 8) {
                if (e->nfield2)
                    e->field2[--e->nfield2] = 0;
            } else if (k >= 0x20 && k < 0x100 && k != 0x7F && e->nfield2 < (int)sizeof e->field2 - 1) {
                e->field2[e->nfield2++] = (char)k;
                e->field2[e->nfield2] = 0;
            }
            return;
        }
        field_key(e, k);
        return;
    }
    if (e->dlg == DLG_ASK || e->dlg == DLG_REPLACE || e->dlg == DLG_MSG) {
        int kk = upper_c(k);
        if (k == ED_K_LEFT || k == ED_K_RIGHT) {
            e->focus = (e->focus + (k == ED_K_LEFT ? nb - 1 : 1)) % nb;
            return;
        }
        if (k == 13 || k == ' ')
            kk = e->dlg == DLG_MSG ? 'O' : "YNC"[e->focus];
        if (e->dlg == DLG_MSG && kk == 'O') {
            e->dlg = DLG_NONE;
        } else if (e->dlg == DLG_ASK && kk == 'Y') {
            e->dlg = DLG_NONE;
            save_key(e, e->act);
        } else if (e->dlg == DLG_ASK && kk == 'N') {
            e->dlg = DLG_NONE;
            after(e, e->act);
        } else if (e->dlg == DLG_ASK && kk == 'C') {
            e->dlg = DLG_NONE;
            act_drop(e);
        } else if (e->dlg == DLG_REPLACE && kk == 'Y') {
            char p[600];
            saveas_path(e, p, sizeof p);
            e->dlg = DLG_NONE;
            if (save(e, p) == 0) {
                after(e, e->act);
            } else {
                if (e->act == ACT_END)
                    act_drop(e);
                dlg_msg(e, "Error", e->msg, 0);
            }
        } else if (e->dlg == DLG_REPLACE && kk == 'N') {
            e->dlg = DLG_SAVEAS, e->focus = 0;
        }
        return;
    }
    if (e->focus >= fb) {                       /* a button: OK or Cancel */
        if (k == 13 || k == ' ') {
            if (button == 1) {
                e->dlg = DLG_NONE;
                act_drop(e);
                name_free(e);
            } else if (e->dlg == DLG_OPEN) {
                open_enter(e, e->field, 0);
            } else {
                saveas_enter(e);
            }
        } else if (k == ED_K_LEFT || k == ED_K_RIGHT) {
            e->focus = fb + !button;
        }
        return;
    }
    if (e->dlg == DLG_OPEN && e->focus == 1) {  /* the list */
        int rows = list_rows(e);
        if (!e->nnames)
            return;
        if (k == ED_K_UP && e->sel > 0)
            e->sel--;
        else if (k == ED_K_DOWN && e->sel + 1 < e->nnames)
            e->sel++;
        else if (k == ED_K_PGUP)
            e->sel = e->sel > rows ? e->sel - rows : 0;
        else if (k == ED_K_PGDN)
            e->sel = e->sel + rows < e->nnames ? e->sel + rows : e->nnames - 1;
        else if (k == ED_K_HOME)
            e->sel = 0;
        else if (k == ED_K_END)
            e->sel = e->nnames - 1;
        else if (k == 13) {
            open_enter(e, e->names[e->sel].n, e->names[e->sel].dir);
            return;
        }
        list_show(e, rows);
        if (!e->names[e->sel].dir) {            /* (the file chosen is the field's, as EDIT.COM's) */
            snprintf(e->field, sizeof e->field, "%s", e->names[e->sel].n);
            e->nfield = (int)strlen(e->field);
        }
        return;
    }
    if (k == 13) {                              /* the field's Enter */
        if (e->dlg == DLG_OPEN)
            open_enter(e, e->field, 0);
        else
            saveas_enter(e);
        return;
    }
    field_key(e, k);
}

/* ---- the keys */

/* A key that moves the cursor (with Shift: it selects). */
static int moves(int k)
{
    k &= ~(ED_SHIFT | ED_CTRL);
    return k >= ED_K_UP && k <= ED_K_PGDN;
}

void ed_key(struct ed *e, int k)
{
    int h = text_rows(e), moved_v = 0, again = e->last_cut;
    struct ed_line *l;
    e->msg[0] = 0;
    e->last_cut = 0;
    if (e->dlg) {
        dlg_key(e, k);
        return;
    }
    if (e->menu >= 0) {
        menu_key(e, k);
        return;
    }
    if (k == ED_K_F1 + 9) {                     /* F10: the menu bar */
        e->menu = 0, e->drop = 0, e->mi = 0;
        return;
    }
    if ((k & ~0xFF) == ED_ALT) {                /* Alt+a title's letter: its menu */
        int i;
        for (i = 0; i < NMENUS; i++)
            if (upper_c(k & 0xFF) == menus[i].hot) {
                e->menu = i, e->drop = 1, e->mi = 0;
                return;
            }
        if (upper_c(k & 0xFF) != 'W')           /* (Alt+W: find again, nano's) */
            return;
    }
    if (moves(k)) {                             /* (Shift: the selection from where the cursor was) */
        if ((k & ED_SHIFT) && !e->sel_on)
            e->sel_on = 1, e->sy = e->cy, e->sx = e->cx;
        else if (!(k & ED_SHIFT))
            e->sel_on = 0;
    }
    switch (k) {                                /* (the clipboard's, Find's and Help's keys) */
    case ED_K_DEL | ED_SHIFT: do_cmd(e, CMD_CUT); show_cursor(e); return;
    case ED_K_INS | ED_CTRL: do_cmd(e, CMD_COPY); return;
    case ED_K_INS | ED_SHIFT: case 21: do_cmd(e, CMD_PASTE); show_cursor(e); return;     /* (Ctrl+U: nano's) */
    case 11: cut_line(e, again); e->last_cut = 1; show_cursor(e); return;               /* (Ctrl+K: nano's) */
    case 23: do_cmd(e, CMD_FIND); return;                                                /* (Ctrl+W) */
    case 28: do_cmd(e, CMD_CHANGE); return;                                              /* (Ctrl+\) */
    case ED_K_F1 + 2: case ED_ALT | 'W': do_cmd(e, CMD_REPEAT); return;
    case ED_K_F1: case 7: do_cmd(e, CMD_KEYS); return;                                   /* (F1, Ctrl+G) */
    default: break;
    }
    if (has_sel(e) && (k == 8 || k == ED_K_DEL)) {
        sel_delete(e);
        show_cursor(e);
        return;
    }
    if (has_sel(e) && ((k >= 0x20 && k < 0x100) || k == 13 || k == 9))
        sel_delete(e);                          /* (typed over the selection) */
    else if (!moves(k))
        e->sel_on = 0;
    l = &e->l[e->cy];
    switch (k & ~ED_SHIFT) {
    case ED_K_UP:
        if (e->cy > 0)
            e->cy--;
        moved_v = 1;
        break;
    case ED_K_DOWN:
        if (e->cy + 1 < e->nl)
            e->cy++;
        moved_v = 1;
        break;
    case ED_K_LEFT:
        if (e->cx > 0)
            e->cx--;
        else if (e->cy > 0)
            e->cy--, e->cx = e->l[e->cy].n;
        break;
    case ED_K_RIGHT:
        if (e->cx < l->n)
            e->cx++;
        else if (e->cy + 1 < e->nl)
            e->cy++, e->cx = 0;
        break;
    case ED_K_LEFT | ED_CTRL:
        word_left(e);
        break;
    case ED_K_RIGHT | ED_CTRL:
        word_right(e);
        break;
    case ED_K_HOME:
        e->cx = 0;
        break;
    case ED_K_END:
        e->cx = l->n;
        break;
    case ED_K_HOME | ED_CTRL:
        e->cy = e->cx = 0;
        break;
    case ED_K_END | ED_CTRL:
        e->cy = e->nl - 1, e->cx = e->l[e->cy].n;
        break;
    case ED_K_PGUP:
        e->cy = e->cy > h ? e->cy - h : 0;
        e->top = e->top > h ? e->top - h : 0;
        moved_v = 1;
        break;
    case ED_K_PGDN:
        e->cy = e->cy + h < e->nl ? e->cy + h : e->nl - 1;
        e->top = e->top + h < e->nl ? e->top + h : e->top;
        moved_v = 1;
        break;
    case ED_K_INS:
        e->overwrite = !e->overwrite;
        break;
    case ED_K_DEL:
        del(e);
        break;
    case 8:
        backspace(e);
        break;
    case 13:
        enter(e);
        break;
    case 9:
        type_byte(e, '\t');
        break;
    case 15:                                    /* Ctrl+O (nano's), Ctrl+S */
    case 19:
        save_key(e, ACT_NONE);
        break;
    case 24:                                    /* Ctrl+X */
        ask_save(e, ACT_EXIT);
        break;
    case 3:                                     /* Ctrl+C: where the cursor is (nano's) */
        snprintf(e->msg, sizeof e->msg, "line %d/%d (%d%%), column %d", e->cy + 1, e->nl,
                 (e->cy + 1) * 100 / e->nl, col_of(e, l, e->cx) + 1);
        break;
    default:
        if (k >= 0x20 && k < 0x100)
            type_byte(e, (char)k);
        break;
    }
    if (moved_v)
        e->cx = x_at(e, &e->l[e->cy], e->want);
    else
        e->want = col_of(e, &e->l[e->cy], e->cx);
    if (e->cx > e->l[e->cy].n)
        e->cx = e->l[e->cy].n;
    show_cursor(e);
}

/* A typed Unicode character: the code page's byte, or a message. */
static void typed_char(struct ed *e, unsigned u)
{
    int b = u < 0x80 ? (int)u : cp_byte(e->page, u);
    if (b < 0) {
        snprintf(e->msg, sizeof e->msg, "U+%04X is not in code page %d", u, e->page);
        return;
    }
    ed_key(e, b);
}

static int mods(int m) { return m > 1 ? ((m - 1) & 1 ? ED_SHIFT : 0) | ((m - 1) & 2 ? ED_ALT : 0) | ((m - 1) & 4 ? ED_CTRL : 0) : 0; }

/* The bytes in kb: a whole key (its code, kb emptied), 0 while more is to come, -1 for a sequence not known. */
static int decode(struct ed *e)
{
    unsigned char *b = e->kb;
    int n = e->kn, p[4] = { 0, 0, 0, 0 }, np = 0, i;
    unsigned char fin;
    if (n < 2)
        return 0;
    if (b[1] == 'O') {                          /* SS3: ESC O x */
        if (n < 3)
            return 0;
        switch (b[2]) {
        case 'A': return ED_K_UP;
        case 'B': return ED_K_DOWN;
        case 'C': return ED_K_RIGHT;
        case 'D': return ED_K_LEFT;
        case 'H': return ED_K_HOME;
        case 'F': return ED_K_END;
        case 'P': case 'Q': case 'R': case 'S': return ED_K_F1 + (b[2] - 'P');
        default: return -1;
        }
    }
    if (b[1] != '[') {                          /* ESC x: Alt+x */
        if (b[1] >= 'a' && b[1] <= 'z')
            return ED_ALT | (b[1] - 32);
        return ED_ALT | b[1];
    }
    fin = b[n - 1];
    if (n == 2 || fin < 0x40 || fin > 0x7E)
        return n >= (int)sizeof e->kb ? -1 : 0;
    for (i = 2; i < n - 1; i++) {
        if (b[i] >= '0' && b[i] <= '9') {
            if (np == 0)
                np = 1;
            p[np - 1] = p[np - 1] * 10 + (b[i] - '0');
        } else if (b[i] == ';' && np < 4) {
            if (np == 0)
                np = 1;
            np++;
        }
    }
    if (b[2] == '<' && (fin == 'M' || fin == 'm')) {   /* (E5) xterm's mouse report, SGR's: ESC [ < b ; x ; y M/m */
        e->mb = p[0], e->mx = p[1] - 1, e->my = p[2] - 1, e->mup = fin == 'm';
        return ED_K_MOUSE;
    }
    switch (fin) {
    case 'A': return ED_K_UP | mods(p[1]);
    case 'B': return ED_K_DOWN | mods(p[1]);
    case 'C': return ED_K_RIGHT | mods(p[1]);
    case 'D': return ED_K_LEFT | mods(p[1]);
    case 'H': return ED_K_HOME | mods(p[1]);
    case 'F': return ED_K_END | mods(p[1]);
    case 'P': case 'Q': case 'R': case 'S': return (ED_K_F1 + (fin - 'P')) | mods(p[1]);
    case 'Z': return 9 | ED_SHIFT;
    case '~':
        switch (p[0]) {
        case 1: case 7: return ED_K_HOME | mods(p[1]);
        case 2: return ED_K_INS | mods(p[1]);
        case 3: return ED_K_DEL | mods(p[1]);
        case 4: case 8: return ED_K_END | mods(p[1]);
        case 5: return ED_K_PGUP | mods(p[1]);
        case 6: return ED_K_PGDN | mods(p[1]);
        case 11: case 12: case 13: case 14: case 15: return (ED_K_F1 + p[0] - 11) | mods(p[1]);
        case 17: case 18: case 19: case 20: case 21: return (ED_K_F1 + 5 + p[0] - 17) | mods(p[1]);
        case 23: case 24: return (ED_K_F1 + 10 + p[0] - 23) | mods(p[1]);
        default: return -1;
        }
    default:
        return -1;
    }
}

/* (E5) The mouse, where the terminal reports one (xterm's: an SSH login's; the console's and the Terminal's later):
   a click places the cursor in the text, a drag selects from where it went down, Shift+click selects to there,
   the wheel scrolls three lines; on the menu bar a title opens its menu, an item there is chosen, a click
   elsewhere puts the menu away; on nano's bar a key is pressed. A dialog has the keyboard alone. */
static void drop_box(const struct ed *e, int *bx, int *bw);

static void ed_mouse(struct ed *e)
{
    int b = e->mb, x = e->mx, y = e->my, h = text_rows(e), i;
    if (e->dlg)
        return;
    if (b & 64) {                               /* the wheel: 64 up, 65 down */
        int most = e->nl - h > 0 ? e->nl - h : 0;
        if (e->menu >= 0)
            return;
        e->top += b & 1 ? 3 : -3;
        e->top = e->top < 0 ? 0 : e->top > most ? most : e->top;
        if (e->cy < e->top || e->cy >= e->top + h) {
            e->cy = e->cy < e->top ? e->top : e->top + h - 1;
            if (e->cy >= e->nl)
                e->cy = e->nl - 1;
            e->cx = x_at(e, &e->l[e->cy], e->want);
        }
        return;
    }
    if (e->mup) {                               /* a button let go */
        e->mdrag = 0;
        return;
    }
    if ((b & 3) != 0)                           /* (the left button's alone) */
        return;
    if (b & 32) {                               /* a drag: the selection from where it went down to here */
        int line;
        if (!e->mdrag || e->menu >= 0)
            return;
        line = e->top + (y < 2 ? 0 : y - 2 >= h ? h - 1 : y - 2);
        line = line >= e->nl ? e->nl - 1 : line;
        e->cy = line;
        e->cx = x_at(e, &e->l[line], e->left + (x < 1 ? 0 : x - 1));
        e->want = col_of(e, &e->l[e->cy], e->cx);
        e->sel_on = e->cy != e->may || e->cx != e->max;
        e->sy = e->may, e->sx = e->max;
        show_cursor(e);
        return;
    }
    if (y == 0) {                               /* the menu bar: a title's menu */
        for (i = 0; i < NMENUS; i++)
            if (x >= menu_x(i) - 1 && x <= menu_x(i) + (int)strlen(menus[i].title)) {
                e->menu = i, e->drop = 1, e->mi = 0;
                return;
            }
        e->menu = -1, e->drop = 0;
        return;
    }
    if (e->menu >= 0) {                         /* a menu open: one of its items, or the menu away */
        int bx, bw, n = nitems(e->menu);
        if (e->drop && (drop_box(e, &bx, &bw), x > bx && x < bx + bw - 1 && y >= 2 && y < 2 + n)) {
            const struct mitem *m = &menus[e->menu].items[y - 2];
            if (m->label && cmd_ready(e, m->cmd)) {
                e->mi = y - 2;
                do_cmd(e, m->cmd);
            }
            return;
        }
        e->menu = -1, e->drop = 0;
        return;
    }
    if (y >= 2 && y < 2 + h && x >= 1 && x <= e->cols - 2) {   /* the text: the cursor there */
        int line = e->top + y - 2;
        line = line >= e->nl ? e->nl - 1 : line;
        if (b & 4) {                            /* (Shift: the selection from where the cursor was) */
            if (!e->sel_on)
                e->sel_on = 1, e->sy = e->cy, e->sx = e->cx;
        } else {
            e->sel_on = 0;
        }
        e->cy = line;
        e->cx = x_at(e, &e->l[line], e->left + x - 1);
        e->want = col_of(e, &e->l[e->cy], e->cx);
        e->mdrag = 1;
        e->may = e->sel_on ? e->sy : e->cy, e->max = e->sel_on ? e->sx : e->cx;
        e->msg[0] = 0;
        show_cursor(e);
        return;
    }
    if (bar_rows(e) && y >= e->rows - 3 && y < e->rows - 1) {  /* nano's bar: its key */
        static const int keys[2][6] = { { 7, 15, 23, 11, 3, ED_K_F1 + 9 },
                                        { 24, ED_K_F1 + 2, 28, 21, ED_K_INS, ED_K_INS | ED_CTRL } };
        int k = x / (e->cols / 6 > 0 ? e->cols / 6 : 1);
        if (k < 6)
            ed_key(e, keys[y - (e->rows - 3)][k]);
    }
}

void ed_input(struct ed *e, const unsigned char *b, int n)
{
    int i, k;
    for (i = 0; i < n && !e->done; i++) {
        unsigned char c = b[i];
        if (e->kn) {                            /* a sequence after ESC */
            if (c == 0x1B && e->kn == 1) {      /* (ESC ESC: an Esc, and another begun) */
                ed_key(e, ED_K_ESC);
                continue;
            }
            e->kb[e->kn++] = c;
            if ((k = decode(e)) == 0)
                continue;
            e->kn = 0;
            if (k == ED_K_MOUSE)
                ed_mouse(e);
            else if (k > 0)
                ed_key(e, k);
            continue;
        }
        if (e->u8_left) {                       /* a UTF-8 character's following bytes */
            if ((c & 0xC0) != 0x80) {
                e->u8_left = 0;
            } else {
                e->u8 = e->u8 << 6 | (c & 0x3F);
                if (--e->u8_left == 0)
                    typed_char(e, e->u8);
                continue;
            }
        }
        if (c == 0x1B) {
            e->kb[0] = c, e->kn = 1;
        } else if (c >= 0xC0 && c < 0xF8) {
            e->u8 = c & (c >= 0xF0 ? 0x07 : c >= 0xE0 ? 0x0F : 0x1F);
            e->u8_left = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
        } else if (c >= 0x80) {
            typed_char(e, c);                   /* (a stray byte: as Latin-1) */
        } else if (c == 0x7F) {
            ed_key(e, 8);
        } else if (c == '\n') {
            ed_key(e, 13);
        } else {
            ed_key(e, c);
        }
    }
}

void ed_idle(struct ed *e)
{
    if (e->kn == 1)
        ed_key(e, ED_K_ESC);
    else if (e->kn == 2 && (e->kb[1] == '[' || e->kb[1] == 'O'))
        ed_key(e, ED_ALT | (e->kb[1] == 'O' ? 'O' : '['));
    e->kn = 0;
}

/* ---- the screen */

static void cell(struct ed *e, int x, int y, unsigned ch, int fg, int bg)
{
    struct ed_cell *c;
    if (x < 0 || y < 0 || x >= e->cols || y >= e->rows)
        return;
    c = &e->want_scr[y * ED_COLS + x];
    c->ch = (unsigned short)ch, c->fg = (unsigned char)fg, c->bg = (unsigned char)bg;
}

static int text_at(struct ed *e, int x, int y, const char *s, int fg, int bg)   /* (ASCII and UTF-8) */
{
    const char *p = s;
    while (*p && x < e->cols)
        cell(e, x++, y, cp_utf8_next(&p), fg, bg);
    return x;
}

static void text_upto(struct ed *e, int x, int y, const char *s, int fg, int bg, int end)   /* (up to column end) */
{
    const char *p = s;
    while (*p && x < end && x < e->cols)
        cell(e, x++, y, cp_utf8_next(&p), fg, bg);
}

/* -- the menus' and the dialogs' cells */

static void shade(struct ed *e, int x, int y)   /* (EDIT.COM's shadow: what is there, dark) */
{
    struct ed_cell *c;
    if (x < 0 || y < 0 || x >= e->cols || y >= e->rows)
        return;
    c = &e->want_scr[y * ED_COLS + x];
    c->fg = DGREY, c->bg = BLACK;
}

static int utf8_len(const char *s)
{
    int n = 0;
    while (*s)
        cp_utf8_next(&s), n++;
    return n;
}

static void box_at(struct ed *e, int x, int y, int w, int h, const char *title)
{
    int i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            cell(e, x + i, y + j, ' ', BLACK, GREY);
    for (i = 1; i < w - 1; i++)
        cell(e, x + i, y, 0x2500, BLACK, GREY), cell(e, x + i, y + h - 1, 0x2500, BLACK, GREY);
    for (j = 1; j < h - 1; j++)
        cell(e, x, y + j, 0x2502, BLACK, GREY), cell(e, x + w - 1, y + j, 0x2502, BLACK, GREY);
    cell(e, x, y, 0x250C, BLACK, GREY), cell(e, x + w - 1, y, 0x2510, BLACK, GREY);
    cell(e, x, y + h - 1, 0x2514, BLACK, GREY), cell(e, x + w - 1, y + h - 1, 0x2518, BLACK, GREY);
    if (title) {
        char t[64];
        snprintf(t, sizeof t, " %s ", title);
        text_at(e, x + (w - utf8_len(t)) / 2, y, t, BLACK, GREY);
    }
    for (j = 1; j <= h; j++)
        shade(e, x + w, y + j), shade(e, x + w + 1, y + j);
    for (i = 2; i < w + 2; i++)
        shade(e, x + i, y + h);
}

/* An open menu's box: its left column and its width */
static void drop_box(const struct ed *e, int *bx, int *bw)
{
    int i, k, w = 0, x, n = nitems(e->menu);
    for (i = 0; i < n; i++)
        if (menus[e->menu].items[i].label) {
            k = (int)strlen(menus[e->menu].items[i].label) + (int)strlen(menus[e->menu].items[i].keys) + 6;
            w = k > w ? k : w;
        }
    x = menu_x(e->menu) - 2;
    if (x + w + 2 > e->cols)
        x = e->cols - w - 2 > 0 ? e->cols - w - 2 : 0;
    *bx = x, *bw = w;
}

static void draw_menus(struct ed *e)
{
    int i, j, n, w = 0, x;
    char line[120];
    for (i = 0; i < NMENUS; i++) {              /* the bar: the one in use reversed, the letters bright */
        int on = i == e->menu, fg = on ? GREY : BLACK, bg = on ? BLACK : GREY;
        x = menu_x(i);
        cell(e, x - 1, 0, ' ', fg, bg);
        text_at(e, x, 0, menus[i].title, fg, bg);
        cell(e, x, 0, (unsigned char)menus[i].title[0], WHITE, bg);
        cell(e, x + (int)strlen(menus[i].title), 0, ' ', fg, bg);
    }
    if (!e->drop)
        return;
    n = nitems(e->menu);
    drop_box(e, &x, &w);
    box_at(e, x, 1, w, n + 2, 0);
    for (i = 0; i < n; i++) {
        const struct mitem *m = &menus[e->menu].items[i];
        int y = 2 + i, sel = i == e->mi, ok = m->label && cmd_ready(e, m->cmd);
        int fg = !ok ? DGREY : sel ? GREY : BLACK, bg = sel ? BLACK : GREY;
        if (!m->label) {
            cell(e, x, y, 0x251C, BLACK, GREY), cell(e, x + w - 1, y, 0x2524, BLACK, GREY);
            for (j = 1; j < w - 1; j++)
                cell(e, x + j, y, 0x2500, BLACK, GREY);
            continue;
        }
        for (j = 1; j < w - 1; j++)
            cell(e, x + j, y, ' ', fg, bg);
        text_at(e, x + 2, y, m->label, fg, bg);
        text_at(e, x + w - 2 - (int)strlen(m->keys), y, m->keys, fg, bg);
        if (ok)
            for (j = 0; m->label[j]; j++)
                if (upper_c((unsigned char)m->label[j]) == upper_c(m->hot)) {
                    cell(e, x + 2 + j, y, (unsigned char)m->label[j], WHITE, bg);
                    break;
                }
    }
    (void)line;
}

static const char *const btn_open[] = { "OK", "Cancel", 0 }, *const btn_ask[] = { "Yes", "No", "Cancel", 0 },
                         *const btn_yesno[] = { "Yes", "No", 0 }, *const btn_ok[] = { "OK", 0 },
                         *const btn_change[] = { "Find and Verify", "Change All", "Cancel", 0 },
                         *const btn_verify[] = { "Change", "Skip", "Cancel", 0 };

static const char *const *dlg_btns(const struct ed *e)
{
    switch (e->dlg) {
    case DLG_ASK: return btn_ask;
    case DLG_REPLACE: return btn_yesno;
    case DLG_MSG: case DLG_HELP: return btn_ok;
    case DLG_CHANGE: return btn_change;
    case DLG_VERIFY: return btn_verify;
    default: return btn_open;
    }
}

static void dlg_geom(const struct ed *e, int *x, int *y, int *w, int *h)
{
    int ww = e->dlg == DLG_HELP ? 74 : e->dlg == DLG_OPEN || e->dlg == DLG_SAVEAS || e->dlg == DLG_CHANGE ? 60 : 54;
    *w = ww < e->cols - 4 ? ww : e->cols - 4;
    *h = e->dlg == DLG_OPEN ? list_rows(e) + 9 : e->dlg == DLG_SAVEAS || e->dlg == DLG_FIND ? 9
         : e->dlg == DLG_CHANGE ? 10 : e->dlg == DLG_HELP ? help_rows(e) + 4 : 7;
    *x = (e->cols - *w) / 2;
    *y = (e->rows - *h) / 2 > 1 ? (e->rows - *h) / 2 : 1;
    if (e->dlg == DLG_VERIFY)                   /* (low on the screen: the match stays in sight) */
        *y = e->rows - *h - 1 > 1 ? e->rows - *h - 1 : 1;
}

/* Where a dialog's button i is (its "<"). */
static int button_x(const struct ed *e, int i)
{
    const char *const *b = dlg_btns(e);
    int x, y, w, h, all = 0, j, at;
    dlg_geom(e, &x, &y, &w, &h);
    for (j = 0; b[j]; j++)
        all += (int)strlen(b[j]) + 4 + (j ? 3 : 0);
    at = x + (w - all) / 2;
    for (j = 0; j < i; j++)
        at += (int)strlen(b[j]) + 7;
    return at;
}

static void draw_dialog(struct ed *e)
{
    static const char *const titles[] = { "", "Open", "Save As", "Editor", "", "Save As", "Find", "Change", "Change",
                                          "Keys" };
    const char *const *b = dlg_btns(e);
    char t[300], d[300];
    int x, y, w, h, i, fb = dlg_first_button(e), fw;
    dlg_geom(e, &x, &y, &w, &h);
    box_at(e, x, y, w, h, e->dlg == DLG_MSG ? e->box_title : titles[e->dlg]);
    if (e->dlg == DLG_OPEN || e->dlg == DLG_SAVEAS) {
        const char *f = e->field;
        fw = w - 15;
        text_at(e, x + 2, y + 2, "File Name:", BLACK, GREY);
        for (i = 0; i < fw; i++)
            cell(e, x + 13 + i, y + 2, ' ', WHITE, BLUE);
        if (e->nfield > fw - 1)
            f += e->nfield - (fw - 1);
        cp_to_utf8(e->page, f, t, sizeof t);
        text_at(e, x + 13, y + 2, t, WHITE, BLUE);
        shown_dir(e, d, sizeof d);
        if (e->dlg == DLG_OPEN)
            snprintf(t, sizeof t, "%s%s%s", d, d[0] && d[strlen(d) - 1] != '\\' ? "\\" : "", e->filter);
        else
            snprintf(t, sizeof t, "%s", d);
        {
            char u[600];
            const char *p = u;
            int n;
            cp_to_utf8(e->page, t, u, sizeof u);
            n = utf8_len(u);
            while (n > w - 4)                   /* (a long folder: its end) */
                cp_utf8_next(&p), n--;
            text_at(e, x + 2, y + 3, p, BLACK, GREY);
        }
    }
    if (e->dlg == DLG_OPEN) {
        int rows = list_rows(e), lw = w - 4;
        for (i = 0; i < rows; i++) {
            int at = e->ltop + i, sel = at == e->sel, j;
            int fg = sel && e->focus == 1 ? WHITE : BLACK, bg = sel ? (e->focus == 1 ? BLACK : CYAN) : GREY;
            for (j = 0; j < lw; j++)
                cell(e, x + 2 + j, y + 5 + i, ' ', fg, bg);
            if (at < e->nnames) {
                snprintf(t, sizeof t, e->names[at].dir ? "[%s]" : "%s", e->names[at].n);
                cp_to_utf8(e->page, t, d, sizeof d);
                text_at(e, x + 3, y + 5 + i, d, fg, bg);
            }
        }
        for (i = 0; i < lw; i++)
            cell(e, x + 2 + i, y + 4, 0x2500, BLACK, GREY), cell(e, x + 2 + i, y + 5 + rows, 0x2500, BLACK, GREY);
    }
    if (e->dlg == DLG_FIND || e->dlg == DLG_CHANGE) {
        int ch = e->dlg == DLG_CHANGE, j;
        fw = w - 15;
        text_at(e, x + 2, y + 2, "Find What:", BLACK, GREY);
        for (j = 0; j <= ch; j++) {
            const char *f = j ? e->field2 : e->field;
            int nf = j ? e->nfield2 : e->nfield;
            if (j)
                text_at(e, x + 2, y + 3, "Change To:", BLACK, GREY);
            for (i = 0; i < fw; i++)
                cell(e, x + 13 + i, y + 2 + j, ' ', WHITE, BLUE);
            if (nf > fw - 1)
                f += nf - (fw - 1);
            cp_to_utf8(e->page, f, t, sizeof t);
            text_at(e, x + 13, y + 2 + j, t, WHITE, BLUE);
        }
        snprintf(t, sizeof t, "[%c] Match Upper/Lowercase", e->find_case ? 'X' : ' ');
        text_at(e, x + 2, y + 4 + ch, t, e->focus == 1 + ch ? WHITE : BLACK, GREY);
        snprintf(t, sizeof t, "[%c] Whole Word", e->find_word ? 'X' : ' ');
        text_at(e, x + 2, y + 5 + ch, t, e->focus == 2 + ch ? WHITE : BLACK, GREY);
    }
    if (e->dlg == DLG_VERIFY)
        text_at(e, x + (w - 16) / 2, y + 2, "Change this one?", BLACK, GREY);
    if (e->dlg == DLG_HELP) {
        int rows = help_rows(e);
        for (i = 0; i < rows && e->help_top + i < help_lines(); i++)
            text_upto(e, x + 2, y + 1 + i, help_text[e->help_top + i],
                      help_text[e->help_top + i][0] == ' ' ? BLACK : WHITE, GREY, x + w - 1);
        if (help_lines() > rows)
            text_at(e, x + w - 12, y + h - 2, e->help_top + rows < help_lines() ? "PgDn: more" : "PgUp: back", DGREY, GREY);
    }
    if (e->dlg == DLG_SAVEAS)
        text_at(e, x + 2, y + 5, w > 40 ? "A name or a path: Enter saves, Esc cancels" : "Enter saves, Esc cancels",
                DGREY, GREY);
    if (e->dlg == DLG_ASK || e->dlg == DLG_REPLACE || e->dlg == DLG_MSG) {
        const char *l1 = e->dlg == DLG_ASK ? "Loaded file is not saved. Save it now?" : e->box[0];
        const char *l2 = e->dlg == DLG_MSG ? e->box[1] : "";
        char q2[80];
        if (e->dlg == DLG_ASK && e->act == ACT_END) {   /* (2.39: GLOS's asking) one line, or two if it is long */
            snprintf(d, sizeof d, "Save changes to %s before GLOS %s?", e->path[0] ? base_name(e->path) : "Untitled",
                     e->end_what);
            if ((int)strlen(d) > w - 4) {
                snprintf(d, sizeof d, "Save changes to %s", e->path[0] ? base_name(e->path) : "Untitled");
                snprintf(q2, sizeof q2, "before GLOS %s?", e->end_what);
                l2 = q2;
            }
            l1 = d;
        }
        if (e->dlg == DLG_REPLACE) {
            snprintf(d, sizeof d, "%s already exists. Replace it?", base_name(e->field));
            l1 = d;
        }
        cp_to_utf8(e->page, l1, t, sizeof t);
        text_at(e, x + (w - utf8_len(t)) / 2 > x + 1 ? x + (w - utf8_len(t)) / 2 : x + 1, y + 2, t, BLACK, GREY);
        if (l2[0]) {
            cp_to_utf8(e->page, l2, t, sizeof t);
            text_at(e, x + (w - utf8_len(t)) / 2 > x + 1 ? x + (w - utf8_len(t)) / 2 : x + 1, y + 3, t, BLACK, GREY);
        }
    }
    for (i = 0; b[i]; i++) {                    /* the buttons: the one with the keyboard bright */
        int bx = button_x(e, i), on = e->focus == fb + i;
        snprintf(t, sizeof t, "< %s >", b[i]);
        text_at(e, bx, y + h - 2, t, on ? WHITE : BLACK, GREY);
    }
}

/* Where the terminal's cursor goes: 0, and it is hidden (the menus). */
static int cursor_at(const struct ed *e, int *cx, int *cy)
{
    int x, y, w, h;
    if (e->menu >= 0)
        return 0;
    if (e->dlg) {
        dlg_geom(e, &x, &y, &w, &h);
        if ((e->dlg == DLG_OPEN || e->dlg == DLG_SAVEAS || e->dlg == DLG_FIND || e->dlg == DLG_CHANGE)
            && e->focus == 0) {
            int fw = w - 15;
            *cx = x + 13 + (e->nfield < fw - 1 ? e->nfield : fw - 1), *cy = y + 2;
        } else if (e->dlg == DLG_CHANGE && e->focus == 1) {
            int fw = w - 15;
            *cx = x + 13 + (e->nfield2 < fw - 1 ? e->nfield2 : fw - 1), *cy = y + 3;
        } else if (e->dlg == DLG_FIND || e->dlg == DLG_CHANGE) {
            *cx = x + 3, *cy = y + 4 + (e->dlg == DLG_CHANGE) + (e->focus - 1 - (e->dlg == DLG_CHANGE));
            if (e->focus >= dlg_first_button(e))
                *cx = button_x(e, e->focus - dlg_first_button(e)) + 2, *cy = y + h - 2;
        } else if (e->dlg == DLG_OPEN && e->focus == 1) {
            *cx = x + 3, *cy = y + 5 + e->sel - e->ltop;
        } else {
            *cx = button_x(e, e->focus - dlg_first_button(e)) + 2, *cy = y + h - 2;
        }
        return 1;
    }
    *cy = 2 + e->cy - e->top;
    *cx = 1 + col_of(e, &e->l[e->cy], e->cx) - e->left;
    return 1;
}

static void build(struct ed *e)
{
    int x, y, i, w = text_cols(e), h = text_rows(e), sb = e->rows - 1, fb = sb - 1 - bar_rows(e);
    char line[300], right[64];
    const char *title = e->path[0] ? base_name(e->path) : "Untitled";
    for (x = 0; x < e->cols; x++)               /* the menu bar */
        cell(e, x, 0, ' ', BLACK, GREY);
    for (i = 0; i < NMENUS; i++)
        text_at(e, menu_x(i), 0, menus[i].title, BLACK, GREY);
    for (y = 1; y <= fb; y++)                   /* the frame (its bottom above nano's bar, when that is shown) */
        for (x = 0; x < e->cols; x++)
            cell(e, x, y, ' ', TEXT_FG, TEXT_BG);
    for (x = 1; x < e->cols - 1; x++)
        cell(e, x, 1, 0x2500, TEXT_FG, TEXT_BG), cell(e, x, fb, 0x2500, TEXT_FG, TEXT_BG);
    cell(e, 0, 1, 0x250C, TEXT_FG, TEXT_BG), cell(e, e->cols - 1, 1, 0x2510, TEXT_FG, TEXT_BG);
    cell(e, 0, fb, 0x2514, TEXT_FG, TEXT_BG), cell(e, e->cols - 1, fb, 0x2518, TEXT_FG, TEXT_BG);
    for (y = 2; y < fb; y++)
        cell(e, 0, y, 0x2502, TEXT_FG, TEXT_BG), cell(e, e->cols - 1, y, 0x2502, TEXT_FG, TEXT_BG);
    if (bar_rows(e)) {                          /* (E4) nano's shortcut bar: two rows of six, the keys reversed */
        static const char *const keys[2][6][2] = {
            { { "^G", "Help" }, { "^O", "Save" }, { "^W", "Find" }, { "^K", "Cut" }, { "^C", "Location" },
              { "F10", "Menu" } },
            { { "^X", "Exit" }, { "F3", "Again" }, { "^\\", "Replace" }, { "^U", "Paste" }, { "Ins", "Overwrite" },
              { "^Ins", "Copy" } } };
        int r, k, colw = e->cols / 6;
        for (r = 0; r < 2; r++) {
            for (x = 0; x < e->cols; x++)
                cell(e, x, fb + 1 + r, ' ', GREY, BLACK);
            for (k = 0; k < 6; k++) {
                int kx = text_at(e, k * colw, fb + 1 + r, keys[r][k][0], BLACK, GREY);
                text_upto(e, kx + 1, fb + 1 + r, keys[r][k][1], GREY, BLACK, (k + 1) * colw - 1);
            }
        }
    }
    snprintf(line, sizeof line, " %s%s ", title, e->changed ? " *" : "");
    {
        int n = 0;
        const char *p = line;
        while (*p)
            cp_utf8_next(&p), n++;
        text_at(e, (e->cols - n) / 2 > 1 ? (e->cols - n) / 2 : 1, 1, line, BLUE, GREY);
    }
    {
        int y0 = 0, x0 = 0, y1 = -1, x1 = 0, any = sel_bounds(e, &y0, &x0, &y1, &x1);
        for (y = 0; y < h && e->top + y < e->nl; y++) {     /* the text, the selection reversed */
            const struct ed_line *l = &e->l[e->top + y];
            int c = 0, ly = e->top + y;
            for (i = 0; i < l->n && c < e->left + w; i++) {
                unsigned char b = (unsigned char)l->t[i];
                int sel = any && (ly > y0 || (ly == y0 && i >= x0)) && (ly < y1 || (ly == y1 && i < x1));
                int fg = sel ? TEXT_BG : TEXT_FG, bg = sel ? TEXT_FG : TEXT_BG;
                if (b == '\t') {
                    int next = (c / tab_of(e) + 1) * tab_of(e);
                    for (; c < next; c++)
                        if (c >= e->left && c < e->left + w)
                            cell(e, 1 + c - e->left, 2 + y, ' ', fg, bg);
                    continue;
                }
                if (c >= e->left)
                    cell(e, 1 + c - e->left, 2 + y, b < 0x20 ? ctrl_glyph[b] : b == 0x7F ? 0x2302 : cp_char(e->page, b),
                         fg, bg);
                c++;
            }
        }
    }
    for (x = 0; x < e->cols; x++)               /* the status line */
        cell(e, x, sb, ' ', BLACK, CYAN);
    if (e->dlg)
        snprintf(line, sizeof line, " Tab: the next  Enter: %s  Esc: Cancel", e->dlg == DLG_MSG ? "OK" : "that one");
    else if (e->menu >= 0 && e->drop)
        snprintf(line, sizeof line, " %s%s", menus[e->menu].items[e->mi].hint,
                 cmd_ready(e, menus[e->menu].items[e->mi].cmd) ? "" : " (not yet)");
    else if (e->menu >= 0)
        snprintf(line, sizeof line, " Left, Right: a menu  Enter: open it  Esc: back");
    else if (e->msg[0])
        snprintf(line, sizeof line, " %s", e->msg);
    else
        snprintf(line, sizeof line, " F1=Help  F10=Menu  ^O=Save  ^X=Exit  ^W=Find  ^K=Cut  ^U=Paste");
    snprintf(right, sizeof right, "%sLine:%-5d Col:%-4d", e->overwrite ? "Ovr  " : "", e->cy + 1,
             col_of(e, &e->l[e->cy], e->cx) + 1);
    {
        /* (the line's own bytes are the code page's where a name or a message has them; Line and Col win the
           room from the key hints, not from a question or a message) */
        int rx = e->cols - (int)strlen(right) - 1;
        char u[600];
        int quiet = !e->dlg && e->menu < 0;
        if (rx > 0 && quiet && !e->msg[0] && (int)strlen(line) > rx - 1) {
            int cut = rx - 1;                   /* (after the last whole hint: they are two spaces apart) */
            while (cut > 0 && !(line[cut] == ' ' && line[cut + 1] == ' '))
                cut--;
            line[cut] = 0;
        }
        cp_to_utf8(e->page, line, u, sizeof u);
        x = text_at(e, 0, sb, u, BLACK, CYAN);
        if (rx > x && quiet)
            text_at(e, rx, sb, right, BLACK, CYAN);
    }
    if (e->menu >= 0)
        draw_menus(e);
    if (e->dlg)
        draw_dialog(e);
}

static void flush(struct ed *e)
{
    if (e->on)
        e->out(e->ctx, e->obuf, e->on);
    e->on = 0;
}

static void emit(struct ed *e, const char *s, int n)
{
    if (e->on + n > (int)sizeof e->obuf)
        flush(e);
    memcpy(e->obuf + e->on, s, (size_t)n);
    e->on += n;
}

static void emits(struct ed *e, const char *s) { emit(e, s, (int)strlen(s)); }

static void emit_char(struct ed *e, unsigned u)
{
    char b[4];
    int n;
    if (u < 0x80)
        b[0] = (char)u, n = 1;
    else if (u < 0x800)
        b[0] = (char)(0xC0 | u >> 6), b[1] = (char)(0x80 | (u & 0x3F)), n = 2;
    else
        b[0] = (char)(0xE0 | u >> 12), b[1] = (char)(0x80 | ((u >> 6) & 0x3F)), b[2] = (char)(0x80 | (u & 0x3F)), n = 3;
    emit(e, b, n);
}

void ed_draw(struct ed *e)
{
    char t[48];
    int x, y, cx = 0, cy = 0, on, any = e->fresh;
    build(e);
    on = cursor_at(e, &cx, &cy);
    for (y = 0; y < e->rows && !any; y++)       /* (nothing changed and the cursor where it was: nothing sent) */
        any = memcmp(&e->want_scr[y * ED_COLS], &e->shown[y * ED_COLS], (size_t)e->cols * sizeof e->shown[0]) != 0;
    if (!any && on == e->cur_on && (!on || (cx == e->cur_x && cy == e->cur_y)))
        return;
    emits(e, "\x1b[?25l");
    if (e->fresh)
        emits(e, "\x1b[0m\x1b[2J");
    for (y = 0; y < e->rows; y++)
        for (x = 0; x < e->cols; x++) {
            struct ed_cell *w = &e->want_scr[y * ED_COLS + x], *s = &e->shown[y * ED_COLS + x];
            if (!e->fresh && w->ch == s->ch && w->fg == s->fg && w->bg == s->bg)
                continue;
            if (e->ox != x || e->oy != y) {
                snprintf(t, sizeof t, "\x1b[%d;%dH", y + 1, x + 1);
                emits(e, t);
            }
            if (e->ofg != w->fg || e->obg != w->bg) {
                /* (the PC's colours in ANSI's order: blue is 1 on the PC, 4 to a terminal; cyan 3, 6) */
                static const unsigned char ansi[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };
                snprintf(t, sizeof t, "\x1b[0;%d;%dm", w->fg < 8 ? 30 + ansi[w->fg] : 90 + ansi[w->fg - 8],
                         w->bg < 8 ? 40 + ansi[w->bg] : 100 + ansi[w->bg - 8]);
                emits(e, t);
                e->ofg = w->fg, e->obg = w->bg;
            }
            emit_char(e, w->ch);
            *s = *w;
            e->ox = x + 1 < e->cols ? x + 1 : -1, e->oy = y;
        }
    e->fresh = 0;
    if (on) {
        snprintf(t, sizeof t, "\x1b[%d;%dH\x1b[?25h", cy + 1, cx + 1);
        emits(e, t);
        e->ox = cx, e->oy = cy;
    }
    e->cur_on = on, e->cur_x = cx, e->cur_y = cy;
    flush(e);
}

void ed_settings(struct ed *e, int tab, int bar)
{
    e->tab = tab >= 1 && tab <= 16 ? tab : 0;
    e->bar = bar != 0;
    show_cursor(e);
}

void ed_resize(struct ed *e, int cols, int rows)
{
    e->cols = cols > ED_COLS ? ED_COLS : cols < 20 ? 20 : cols;
    e->rows = rows > ED_ROWS ? ED_ROWS : rows < 6 ? 6 : rows;
    e->fresh = 1;
    e->ox = e->oy = e->ofg = e->obg = -1;
    show_cursor(e);
}

int ed_start(struct ed *e, int cols, int rows, int page, const char *path,
             void (*out)(void *ctx, const char *d, int n), void *ctx)
{
    int r;
    memset(e, 0, offsetof(struct ed, want_scr));
    e->out = out, e->ctx = ctx;
    e->menu = -1;
    e->page = cp_table(page) ? page : 437;
    if (path && path[0])
        snprintf(e->path, sizeof e->path, "%s", path);
    r = e->path[0] ? load(e, e->path) : line_new(e, 0);
    if (!e->nl && line_new(e, 0) != 0)
        return -1;
    ed_resize(e, cols, rows);
    emits(e, "\x1b[?1049h");                    /* (the terminal's other screen: the shell's lines stay) */
    emits(e, "\x1b[?1000h\x1b[?1002h\x1b[?1006h");   /* (E5) the mouse's reports, where the terminal has one */
    return r;
}

/* (API 2.39) GLOS asks whether it may end: yes at once with nothing changed; else its question, as Exit's is asked
   (Yes saves: Save As for a new file), over any menu or dialog that was up. */
int ed_query_end(struct ed *e, const char *what)
{
    snprintf(e->end_what, sizeof e->end_what, "%s", what && what[0] ? what : "ends");
    e->end_answer = ED_END_NONE;
    if (!e->changed)
        return ED_END_YES;
    e->menu = -1, e->drop = 0;
    name_free(e);
    e->dlg = DLG_ASK, e->focus = 0, e->act = ACT_END;
    return ED_END_ASKING;
}

void ed_end_cancelled(struct ed *e)
{
    if (e->act == ACT_END) {                    /* (its question gone; a Save As of it stays, a save as any other) */
        if (e->dlg == DLG_ASK)
            e->dlg = DLG_NONE;
        e->act = ACT_NONE;
    }
    e->end_answer = ED_END_NONE;
}

void ed_end(struct ed *e)
{
    emits(e, "\x1b[?1006l\x1b[?1002l\x1b[?1000l\x1b[0m\x1b[2J\x1b[?1049l\x1b[?25h");
    flush(e);
}

void ed_free(struct ed *e)
{
    text_free(e);
    name_free(e);
    free(e->clip);
    e->clip = 0;
}
