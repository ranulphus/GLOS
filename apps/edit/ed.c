/* EDIT's core (docs/v1/edit.md, C2 step E1): the text a line at a time, the keys a terminal sends (xterm's), and
 * the screen in EDIT.COM's look, sent to the terminal by difference. Plain C and the C library's files: built for
 * DJGPP (EDIT.EXE) and for the host's tests. */
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* The column a byte of a line is shown at (tabs to the next multiple of eight), and the byte at a column. */
static int col_of(const struct ed_line *l, int x)
{
    int i, c = 0;
    for (i = 0; i < x && i < l->n; i++)
        c = l->t[i] == '\t' ? (c / TAB + 1) * TAB : c + 1;
    return c;
}

static int x_at(const struct ed_line *l, int col)
{
    int i, c = 0, next;
    for (i = 0; i < l->n; i++) {
        next = l->t[i] == '\t' ? (c / TAB + 1) * TAB : c + 1;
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

static int text_rows(const struct ed *e) { return e->rows - 4 > 1 ? e->rows - 4 : 1; }
static int text_cols(const struct ed *e) { return e->cols - 2 > 1 ? e->cols - 2 : 1; }

static void show_cursor(struct ed *e)
{
    int h = text_rows(e), w = text_cols(e), c = col_of(&e->l[e->cy], e->cx);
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

/* ---- the questions on the status line */

static void ask_name(struct ed *e, int exit_after)
{
    e->ask = ED_ASK_NAME;
    e->exit_after = exit_after;
    snprintf(e->ans, sizeof e->ans, "%s", e->path);
    e->nans = (int)strlen(e->ans);
}

/* Ctrl+O, Ctrl+S: saved, or its name asked (a new file, or one that is read-only). */
static void save_key(struct ed *e, int exit_after)
{
    if (!e->path[0] || e->ro) {
        ask_name(e, exit_after);
        return;
    }
    if (save(e, e->path) == 0 && exit_after)
        e->done = 1;
}

static void exit_key(struct ed *e)
{
    if (!e->changed) {
        e->done = 1;
        return;
    }
    e->ask = ED_ASK_SAVE;
}

static void answer_key(struct ed *e, int k)
{
    if (e->ask == ED_ASK_SAVE) {
        if (k == 'y' || k == 'Y') {
            e->ask = ED_ASK_NONE;
            save_key(e, 1);
        } else if (k == 'n' || k == 'N') {
            e->ask = ED_ASK_NONE;
            e->done = 1;
        } else if (k == ED_K_ESC || k == 3 || k == 7) {
            e->ask = ED_ASK_NONE;
        }
        return;
    }
    /* ED_ASK_NAME: a line typed */
    if (k == ED_K_ESC || k == 3 || k == 7) {
        e->ask = ED_ASK_NONE;
        snprintf(e->msg, sizeof e->msg, "Not saved");
    } else if (k == 13) {
        if (!e->nans) {
            snprintf(e->msg, sizeof e->msg, "A file name, or Esc");
            return;
        }
        e->ask = ED_ASK_NONE;
        if (save(e, e->ans) == 0 && e->exit_after)
            e->done = 1;
    } else if (k == 8) {
        if (e->nans)
            e->ans[--e->nans] = 0;
    } else if (k >= 0x20 && k < 0x100 && k != 0x7F && e->nans < (int)sizeof e->ans - 1) {
        e->ans[e->nans++] = (char)k;
        e->ans[e->nans] = 0;
    }
}

/* ---- the keys */

void ed_key(struct ed *e, int k)
{
    int h = text_rows(e), moved_v = 0;
    struct ed_line *l;
    e->msg[0] = 0;
    if (e->ask) {
        answer_key(e, k);
        return;
    }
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
        save_key(e, 0);
        break;
    case 24:                                    /* Ctrl+X */
        exit_key(e);
        break;
    case 3:                                     /* Ctrl+C: where the cursor is (nano's) */
        snprintf(e->msg, sizeof e->msg, "line %d/%d (%d%%), column %d", e->cy + 1, e->nl,
                 (e->cy + 1) * 100 / e->nl, col_of(l, e->cx) + 1);
        break;
    default:
        if (k >= 0x20 && k < 0x100)
            type_byte(e, (char)k);
        break;
    }
    if (moved_v)
        e->cx = x_at(&e->l[e->cy], e->want);
    else
        e->want = col_of(&e->l[e->cy], e->cx);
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
            if (k > 0)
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

static void build(struct ed *e)
{
    static const char *const menus[] = { "File", "Edit", "Search", "Options", "Help" };
    int x, y, i, w = text_cols(e), h = text_rows(e), sb = e->rows - 1;
    char line[300], right[64];
    const char *title = e->path[0] ? base_name(e->path) : "Untitled";
    for (x = 0; x < e->cols; x++)               /* the menu bar */
        cell(e, x, 0, ' ', BLACK, GREY);
    for (i = 0, x = 1; i < 5; i++)
        x = text_at(e, x + 1, 0, menus[i], BLACK, GREY) + 1;
    for (y = 1; y < sb; y++)                    /* the frame */
        for (x = 0; x < e->cols; x++)
            cell(e, x, y, ' ', TEXT_FG, TEXT_BG);
    for (x = 1; x < e->cols - 1; x++)
        cell(e, x, 1, 0x2500, TEXT_FG, TEXT_BG), cell(e, x, sb - 1, 0x2500, TEXT_FG, TEXT_BG);
    cell(e, 0, 1, 0x250C, TEXT_FG, TEXT_BG), cell(e, e->cols - 1, 1, 0x2510, TEXT_FG, TEXT_BG);
    cell(e, 0, sb - 1, 0x2514, TEXT_FG, TEXT_BG), cell(e, e->cols - 1, sb - 1, 0x2518, TEXT_FG, TEXT_BG);
    for (y = 2; y < sb - 1; y++)
        cell(e, 0, y, 0x2502, TEXT_FG, TEXT_BG), cell(e, e->cols - 1, y, 0x2502, TEXT_FG, TEXT_BG);
    snprintf(line, sizeof line, " %s%s ", title, e->changed ? " *" : "");
    {
        int n = 0;
        const char *p = line;
        while (*p)
            cp_utf8_next(&p), n++;
        text_at(e, (e->cols - n) / 2 > 1 ? (e->cols - n) / 2 : 1, 1, line, BLUE, GREY);
    }
    for (y = 0; y < h && e->top + y < e->nl; y++) {     /* the text */
        const struct ed_line *l = &e->l[e->top + y];
        int c = 0;
        for (i = 0; i < l->n && c < e->left + w; i++) {
            unsigned char b = (unsigned char)l->t[i];
            if (b == '\t') {
                int next = (c / TAB + 1) * TAB;
                for (; c < next; c++)
                    if (c >= e->left && c < e->left + w)
                        cell(e, 1 + c - e->left, 2 + y, ' ', TEXT_FG, TEXT_BG);
                continue;
            }
            if (c >= e->left)
                cell(e, 1 + c - e->left, 2 + y, b < 0x20 ? ctrl_glyph[b] : b == 0x7F ? 0x2302 : cp_char(e->page, b),
                     TEXT_FG, TEXT_BG);
            c++;
        }
    }
    for (x = 0; x < e->cols; x++)               /* the status line */
        cell(e, x, sb, ' ', BLACK, CYAN);
    if (e->ask == ED_ASK_SAVE)
        snprintf(line, sizeof line, " Save changes to %s? (Y)es  (N)o  (Esc) Cancel", title);
    else if (e->ask == ED_ASK_NAME)
        snprintf(line, sizeof line, " File name to write: %s", e->ans);
    else if (e->msg[0])
        snprintf(line, sizeof line, " %s", e->msg);
    else
        snprintf(line, sizeof line, " ^O=Save  ^X=Exit  ^C=Where  Ins=Overwrite");  /* (F1, F10, ^W: E2, E3) */
    snprintf(right, sizeof right, "%sLine:%-5d Col:%-4d", e->overwrite ? "Ovr  " : "", e->cy + 1,
             col_of(&e->l[e->cy], e->cx) + 1);
    {
        /* (the line's own bytes are the code page's where a name or a message has them; Line and Col win the
           room from the key hints, not from a question or a message) */
        int rx = e->cols - (int)strlen(right) - 1;
        char u[600];
        if (rx > 0 && !e->ask && !e->msg[0] && (int)strlen(line) > rx - 1) {
            int cut = rx - 1;                   /* (after the last whole hint: they are two spaces apart) */
            while (cut > 0 && !(line[cut] == ' ' && line[cut + 1] == ' '))
                cut--;
            line[cut] = 0;
        }
        cp_to_utf8(e->page, line, u, sizeof u);
        x = text_at(e, 0, sb, u, BLACK, CYAN);
        if (rx > x && !e->ask)
            text_at(e, rx, sb, right, BLACK, CYAN);
    }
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
    int x, y, cx, cy;
    build(e);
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
                snprintf(t, sizeof t, "\x1b[0;%d;%dm", w->fg < 8 ? 30 + w->fg : 90 + w->fg - 8,
                         w->bg < 8 ? 40 + w->bg : 100 + w->bg - 8);
                emits(e, t);
                e->ofg = w->fg, e->obg = w->bg;
            }
            emit_char(e, w->ch);
            *s = *w;
            e->ox = x + 1 < e->cols ? x + 1 : -1, e->oy = y;
        }
    e->fresh = 0;
    if (e->ask == ED_ASK_NAME) {                /* (the cursor in the answer) */
        cy = e->rows - 1;
        cx = 21 + e->nans < e->cols ? 21 + e->nans : e->cols - 1;
    } else {
        cy = 2 + e->cy - e->top;
        cx = 1 + col_of(&e->l[e->cy], e->cx) - e->left;
    }
    snprintf(t, sizeof t, "\x1b[%d;%dH\x1b[?25h", cy + 1, cx + 1);
    emits(e, t);
    e->ox = cx, e->oy = cy;
    flush(e);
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
    e->page = cp_table(page) ? page : 437;
    if (path && path[0])
        snprintf(e->path, sizeof e->path, "%s", path);
    r = e->path[0] ? load(e, e->path) : line_new(e, 0);
    if (!e->nl && line_new(e, 0) != 0)
        return -1;
    ed_resize(e, cols, rows);
    emits(e, "\x1b[?1049h");                    /* (the terminal's other screen: the shell's lines stay) */
    return r;
}

void ed_end(struct ed *e)
{
    emits(e, "\x1b[0m\x1b[2J\x1b[?1049l\x1b[?25h");
    flush(e);
}

void ed_free(struct ed *e) { text_free(e); }
