/* Templates (include/glos/config.h; docs/v1/toolkit-parity-plan.md 3): WinForms' MaskedTextBox's masks, GLOS's
 * hexadecimal places added, for the toolkit's fields (gui_field_template) and SETUP's.
 *
 * Shared by the toolkit (DJGPP, the host) and SETUP (Open Watcom, 16-bit; built by the loader's compiler in the
 * ordinary build), so it uses nothing of a C library, as cfg.c. The places are fixed, as a form's boxes on paper: a
 * character typed overwrites its place, a place deleted is left empty, and nothing after it moves. */
#include "glos/config.h"

/* A position of the template: a place (kind: its character, 0 9 # L ? A a & C H h; how: '<', '>' or 0, its case)
   or a literal (kind 0; how: the character shown). */
struct pos {
    unsigned char kind, how;
};

static int sep(const char *seps, int i, int dflt)
{
    int n;
    if (!seps)
        return dflt;
    for (n = 0; n <= i; n++)                    /* (a shorter string: the rest as they are by default) */
        if (!seps[n])
            return dflt;
    return (unsigned char)seps[i];
}

/* The template's positions into p (MASK_MAX of them): how many, or -1 (a \ at its end, too many). */
static int parse(const char *mask, const char *seps, struct pos *p)
{
    int n = 0, how = 0;
    if (!mask)
        return -1;
    for (; *mask; mask++) {
        int c = (unsigned char)*mask, kind = 0, ch;
        switch (c) {
        case '<':
        case '>':
            how = c;
            continue;
        case '|':
            how = 0;
            continue;
        case '\\':
            if (!mask[1])
                return -1;
            ch = (unsigned char)*++mask;
            break;
        case '0': case '9': case '#': case 'L': case '?': case 'A': case 'a': case '&': case 'C': case 'H': case 'h':
            kind = c;
            ch = how;
            break;
        case '.':
            ch = sep(seps, 0, '.');
            break;
        case ',':
            ch = sep(seps, 1, ',');
            break;
        case ':':
            ch = sep(seps, 2, ':');
            break;
        case '/':
            ch = sep(seps, 3, '/');
            break;
        default:
            ch = c;
        }
        if (n == MASK_MAX)
            return -1;
        p[n].kind = (unsigned char)kind;
        p[n].how = (unsigned char)ch;
        n++;
    }
    return n;
}

static int optional(int kind)
{
    return kind == '9' || kind == '#' || kind == '?' || kind == 'a' || kind == 'C' || kind == 'h';
}

/* c as a place of that kind and case keeps it (its case shifted), or -1 if it doesn't fit. */
static int fit(const struct pos *p, int c)
{
    int digit = c >= '0' && c <= '9', letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'), ok;
    switch (p->kind) {
    case '0':
    case '9':
        ok = digit;
        break;
    case '#':
        ok = digit || c == '+' || c == '-';
        break;
    case 'L':
    case '?':
        ok = letter;
        break;
    case 'A':
    case 'a':
        ok = letter || digit;
        break;
    case 'H':
    case 'h':
        ok = digit || ((c | 0x20) >= 'a' && (c | 0x20) <= 'f');
        break;
    default:                                    /* & C: any character of ASCII that prints, but the empty mark */
        ok = c >= 0x20 && c < 0x7F && c != MASK_EMPTY;
    }
    if (!ok)
        return -1;
    if (p->how == '<' && c >= 'A' && c <= 'Z')
        c += 0x20;
    else if (p->how == '>' && c >= 'a' && c <= 'z')
        c -= 0x20;
    return c;
}

/* The first place at or after at, or n (none). */
static int place_from(const struct pos *p, int n, int at)
{
    while (at < n && !p[at].kind)
        at++;
    return at;
}

int mask_length(const char *mask)
{
    struct pos p[MASK_MAX];
    return parse(mask, 0, p);
}

int mask_place(const char *mask, int at)
{
    struct pos p[MASK_MAX];
    int n = parse(mask, 0, p);
    if (at < 0 || at >= n)
        return -1;
    return p[at].kind != 0;
}

/* The text's character at position i: what is there, or MASK_EMPTY for a text shorter than the template. */
static int text_at(const char *text, int i)
{
    int k;
    for (k = 0; k < i; k++)
        if (!text[k])
            return MASK_EMPTY;
    return (unsigned char)text[i] ? (unsigned char)text[i] : MASK_EMPTY;
}

static int paste(const struct pos *p, int n, char *text, int at, const char *s, int len)
{
    int i, took = 0;
    if (at < 0)
        at = 0;
    for (i = 0; i < len && at < n; i++) {
        int c = (unsigned char)s[i], f;
        if (!p[at].kind) {                      /* a literal: the same character steps over it */
            if (c == p[at].how) {
                at++;
                continue;
            }
            if ((at = place_from(p, n, at)) == n)
                break;
        }
        if (c == MASK_EMPTY || (c == ' ' && p[at].kind != '&' && p[at].kind != 'C')) {
            text[at++] = MASK_EMPTY;            /* (the mark, or a space as mask_strip writes an empty place) */
            took = 1;
        } else if ((f = fit(&p[at], c)) >= 0) {
            text[at++] = (char)f;
            took = 1;
        }                                       /* (else dropped: the next character tried in the same place) */
    }
    return took ? place_from(p, n, at) : -1;
}

int mask_show(const char *mask, const char *seps, const char *value, char *text, int room)
{
    struct pos p[MASK_MAX];
    int n = parse(mask, seps, p), i, len = 0;
    if (n < 0 || !text || room < n + 1)
        return -1;
    for (i = 0; i < n; i++)
        text[i] = (char)(p[i].kind ? MASK_EMPTY : p[i].how);
    text[n] = 0;
    if (value)
        while (value[len])
            len++;
    if (len)
        paste(p, n, text, 0, value, len);
    return n;
}

int mask_put(const char *mask, const char *seps, char *text, int at, int c)
{
    struct pos p[MASK_MAX];
    int n = parse(mask, seps, p), f, q;
    if (n < 0 || at > n)
        return -1;
    if (at < 0)
        at = 0;
    for (q = at - 1; q >= 0 && !p[q].kind; q--) /* a literal the caret was just moved past, typed: taken, nothing
                                                   more ("(555) 1" typed as shown) */
        if (c == p[q].how)
            return place_from(p, n, at);
    for (; at < n && !p[at].kind; at++)         /* literals: one typed is stepped over */
        if (c == p[at].how)
            return place_from(p, n, at + 1);
    if (at == n)
        return -1;
    if (c == ' ' && p[at].kind != '&' && p[at].kind != 'C') {
        text[at] = MASK_EMPTY;                  /* (a space empties a place that takes none: WinForms' ResetOnSpace) */
        return place_from(p, n, at + 1);
    }
    if ((f = fit(&p[at], c)) >= 0) {
        text[at] = (char)f;
        return place_from(p, n, at + 1);
    }
    for (q = at + 1; q < n && p[q].kind; q++)   /* the next literal typed where a place is: past it ("1/" in
                                                   "90/90/0000", the day's place left as it was) */
        ;
    if (q < n && c == p[q].how)
        return place_from(p, n, q + 1);
    return -1;
}

int mask_paste(const char *mask, const char *seps, char *text, int at, const char *s, int len)
{
    struct pos p[MASK_MAX];
    int n = parse(mask, seps, p);
    if (n < 0 || !s || len <= 0)
        return -1;
    return paste(p, n, text, at, s, len);
}

int mask_delete(const char *mask, char *text, int from, int to)
{
    struct pos p[MASK_MAX];
    int n = parse(mask, 0, p), i, k = 0;
    if (n < 0)
        return 0;
    if (from < 0)
        from = 0;
    for (i = from; i < to && i < n; i++)
        if (p[i].kind && text_at(text, i) != MASK_EMPTY) {
            text[i] = MASK_EMPTY;
            k++;
        }
    return k;
}

int mask_complete(const char *mask, const char *text)
{
    struct pos p[MASK_MAX];
    int n = parse(mask, 0, p), i;
    if (n < 0)
        return 0;
    for (i = 0; i < n; i++)
        if (p[i].kind && !optional(p[i].kind) && text_at(text, i) == MASK_EMPTY)
            return 0;
    return 1;
}

int mask_strip(const char *mask, const char *text, char *out, int room)
{
    struct pos p[MASK_MAX];
    int n = parse(mask, 0, p), i, k = 0, end = 0;
    if (!out || room <= 0)
        return -1;
    for (i = 0; i < n && k < room - 1; i++)
        if (p[i].kind) {
            int c = text_at(text, i);
            out[k++] = (char)(c == MASK_EMPTY ? ' ' : c);
            if (c != MASK_EMPTY && c != ' ')
                end = k;
        }
    out[end] = 0;                               /* (empty places at the end left out) */
    return end;
}
