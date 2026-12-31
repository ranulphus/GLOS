/* GLOS rich text, GRT (the parity plan's item 1, step R2; docs/v1/grt.md, which this follows): a rich-text document
 * (rtext.c) as UTF-8 text, a line a paragraph, and back the same; and plain UTF-8 text.
 *
 * Writing: a header, the base (the character format most of the text has, which the marks are told against: the one
 * the file had, while some text still has it), the lines a later version wrote that this one doesn't know, a line a
 * paragraph ("p", its format's attributes, "|", its text with marks where the format changes: the format in force at
 * the line's end is its '\n''s), then the pictures (numbered as they first come, their bytes in base64).
 *
 * Reading builds a new document (rt_new) and puts it in the old one's place only when the whole file was read: a
 * wrong file leaves the document as it was. Every number is checked against its range; what this version doesn't know
 * is kept, written back as it came. */
#include <stdio.h>

#include "rtint.h"

static const char *const ROLE[GLOS_ROLES] = {
    "face", "face_text", "field", "field_text", "line", "dim", "shade", "dark", "mark", "mark_text", "chosen",
    "chosen_text", "link", "desk", "frame", "title", "title_text", "title_off", "title_off_text", "close", "bar",
    "bar_text", "bar_on", "bar_on_text", "code_keyword", "code_string", "code_comment", "code_number", "code_type",
    "code_directive", "error", "good"
};
static const char *const FAMILY[3] = { "sans", "serif", "mono" };      /* GUI_FAMILY_SANS (10h), _SERIF, _MONO */
static const struct { unsigned bit; const char *name; } FLAG[6] = {
    { GUI_RF_BOLD, "b" }, { GUI_RF_ITALIC, "i" }, { GUI_RF_UNDERLINE, "u" }, { GUI_RF_STRIKE, "s" },
    { GUI_RF_RAISED, "sup" }, { GUI_RF_LOWERED, "sub" }
};
static const char *const KIND[8] = { "para", "h1", "h2", "h3", NULL, NULL, "quote", "code" };  /* GUI_RB_'s */
static const char *const LIST[7] = { "none", "bullet", "1", "a", "A", "i", "I" };             /* GUI_RL_'s */
static const char *const ALIGN[4] = { "left", "centre", "right", "justify" };                 /* GUI_RA_'s */
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/* ---- out: a growing text */
struct out {
    char *b;
    unsigned long n, room;
    int bad;                            /* (no memory) */
};

static void put(struct out *o, const char *s, unsigned long n)
{
    if (o->bad)
        return;
    if (o->n + n + 1 > o->room) {
        unsigned long room = (o->n + n + 1) * 2 + 256;
        char *b = realloc(o->b, room);
        if (!b) {
            o->bad = 1;
            return;
        }
        o->b = b, o->room = room;
    }
    memcpy(o->b + o->n, s, n);
    o->n += n;
    o->b[o->n] = 0;
}

static void puts0(struct out *o, const char *s) { put(o, s, strlen(s)); }

static void putn(struct out *o, const char *pre, long v)       /* pre and a number */
{
    char b[32];
    snprintf(b, sizeof b, "%s%ld", pre, v);
    puts0(o, b);
}

/* ---- writing */
static void put_colour(struct out *o, const char *pre, unsigned c)
{
    char b[16];
    puts0(o, pre);
    if (c == GFX_NONE)
        puts0(o, "none");
    else if ((c & 0xFF000000u) == 0xFD000000u)
        puts0(o, ROLE[c & 0xFFu]);
    else {
        snprintf(b, sizeof b, "#%06x", c & 0xFFFFFFu);
        puts0(o, b);
    }
}

static int is_base(const struct rt_cval *v, const struct rt_cval *b)   /* (a base has no picture and nothing kept) */
{
    return !v->pic && !v->extra && v->family == b->family && v->px == b->px && v->flags == b->flags
           && v->rgb == b->rgb && v->back == b->back;
}

/* v's attributes that differ from base, a space between each. */
static void put_ctoks(struct out *o, const struct rt_cval *v, const struct rt_cval *base)
{
    const char *sep = "";
    int i;
    if (v->family != base->family)
        puts0(o, FAMILY[(v->family >> 4) - 1]), sep = " ";
    if (v->px != base->px)
        putn(o, sep, v->px), sep = " ";
    for (i = 0; i < 6; i++)
        if ((v->flags ^ base->flags) & FLAG[i].bit) {
            puts0(o, sep), puts0(o, v->flags & FLAG[i].bit ? "" : "-"), puts0(o, FLAG[i].name);
            sep = " ";
        }
    if (v->rgb != base->rgb)
        puts0(o, sep), put_colour(o, "c=", v->rgb), sep = " ";
    if (v->back != base->back)
        puts0(o, sep), put_colour(o, "hl=", v->back), sep = " ";
    if (v->pic)
        puts0(o, sep), putn(o, "pic=", v->pic->num), sep = " ";
    if (v->extra)
        puts0(o, sep), puts0(o, v->extra);
}

static void put_ptoks(struct out *o, const struct rt_pval *v)
{
    int i;
    if (v->kind != GUI_RB_PARA)
        puts0(o, " kind="), puts0(o, KIND[(int)v->kind]);
    if (v->list != GUI_RL_NONE)
        puts0(o, " list="), puts0(o, LIST[(int)v->list]);
    if (v->depth)
        putn(o, " depth=", v->depth);
    if (v->start)
        putn(o, " start=", v->start);
    if (v->align != GUI_RA_LEFT)
        puts0(o, " align="), puts0(o, ALIGN[(int)v->align]);
    if (v->left)
        putn(o, " left=", v->left);
    if (v->first)
        putn(o, " first=", v->first);
    if (v->right)
        putn(o, " right=", v->right);
    if (v->before)
        putn(o, " before=", v->before);
    if (v->after)
        putn(o, " after=", v->after);
    if (v->line != 100)
        putn(o, " line=", v->line);
    for (i = 0; i < v->ntabs; i++)
        putn(o, i ? "," : " tabs=", v->tabs[i]);
    if (v->extra)
        puts0(o, " "), puts0(o, v->extra);
}

/* A paragraph's text: '{' doubled; control characters, U+0085, U+2028 and U+2029 (which some programs take for line
   ends) and a space ending the paragraph (which editors take away) as {#n}. */
static void put_text(struct out *o, const unsigned char *s, unsigned long n, int ends)
{
    unsigned long i, from = 0;
    char b[16];
    for (i = 0; i < n; i++) {
        unsigned c = s[i], skip = 1;
        long esc = -1;
        if (c == '{') {
            put(o, (const char *)s + from, i + 1 - from);
            put(o, "{", 1);
            from = i + 1;
            continue;
        }
        if (c < 0x20 || c == 0x7F)
            esc = (long)c;
        else if (c == 0xC2 && i + 1 < n && s[i + 1] == 0x85)
            esc = 0x85, skip = 2;
        else if (c == 0xE2 && i + 2 < n && s[i + 1] == 0x80 && (s[i + 2] == 0xA8 || s[i + 2] == 0xA9))
            esc = 0x2000 + (s[i + 2] & 0x3F), skip = 3;
        else if (c == ' ' && ends && i == n - 1)
            esc = ' ';
        if (esc >= 0) {
            put(o, (const char *)s + from, i - from);
            snprintf(b, sizeof b, "{#%ld}", esc);
            puts0(o, b);
            i += skip - 1;
            from = i + 1;
        }
    }
    put(o, (const char *)s + from, n - from);
}

/* The base: the file's while some text has it; else the format most of the text has (the first, of two as much),
   pictures' and those with attributes kept left out; else the default. */
static void choose_base(struct gui_rtext *d, struct rt_cval *base)
{
    struct { struct rt_cf *f; unsigned long n; } *c;
    unsigned long len = (unsigned long)d->t.length;
    int i, k, nc = 0, best = -1;
    *base = rt_default_cval;
    if (d->have_base)
        for (i = 0; i < d->nruns; i++)
            if (is_base(&d->runs[i].f->v, &d->base)) {
                *base = d->base;
                return;
            }
    if (!(c = malloc((size_t)d->ncf * sizeof *c)))
        return;
    for (i = 0; i < d->nruns; i++) {
        struct rt_cf *f = d->runs[i].f;
        unsigned long n = (i + 1 < d->nruns ? rt_run_at(d, i + 1) : len + 1) - rt_run_at(d, i);
        if (f->v.pic || f->v.extra)
            continue;
        for (k = 0; k < nc && c[k].f != f; k++)
            ;
        if (k == nc)
            c[nc].f = f, c[nc++].n = 0;
        c[k].n += n;
        if (best < 0 || c[k].n > c[best].n)
            best = k;
    }
    for (k = 0; k < nc; k++)                    /* (of two as much, the first) */
        if (c[k].n == c[best].n) {
            best = k;
            break;
        }
    if (best >= 0)
        *base = c[best].f->v;
    free(c);
}

/* The format from here f's: a mark, unless it is so already (cur: the one in force; NULL the base). */
static void mark_to(struct out *o, struct rt_cf *f, struct rt_cf **cur, const struct rt_cval *base)
{
    if (*cur ? f == *cur : is_base(&f->v, base))
        return;
    if (is_base(&f->v, base))
        puts0(o, "{}"), *cur = NULL;
    else {
        puts0(o, "{"), put_ctoks(o, &f->v, base), puts0(o, "}");
        *cur = f;
    }
}

static void put_base64(struct out *o, const unsigned char *b, unsigned long n)
{
    char line[80];
    unsigned long i;
    int k = 0;
    line[k++] = ' ';
    for (i = 0; i < n; i += 3) {
        unsigned v = (unsigned)b[i] << 16 | (i + 1 < n ? (unsigned)b[i + 1] << 8 : 0) | (i + 2 < n ? b[i + 2] : 0);
        line[k++] = B64[v >> 18 & 63], line[k++] = B64[v >> 12 & 63];
        line[k++] = i + 1 < n ? B64[v >> 6 & 63] : '=';
        line[k++] = i + 2 < n ? B64[v & 63] : '=';
        if (k == 77 || i + 3 >= n) {
            line[k++] = '\n';
            put(o, line, (unsigned long)k);
            k = 0;
            line[k++] = ' ';
        }
    }
}

static char *save_grt(struct gui_rtext *d, long *len)
{
    struct out o = { NULL, 0, 0, 0 };
    struct rt_cval base, none = { 0, 0, 0, 0xFFFFFFFFu, GFX_NONE, NULL, NULL };
    struct rt_pic **pics = NULL;
    unsigned char *buf = NULL;
    unsigned long tl = (unsigned long)d->t.length, broom = 0;
    long p, npic = 0;
    int i;
    choose_base(d, &base);
    for (i = 0; i < d->nruns; i++)              /* (the pictures numbered as they first come) */
        if (d->runs[i].f->v.pic)
            d->runs[i].f->v.pic->num = 0;
    for (i = 0; i < d->nruns; i++) {
        struct rt_pic *q = d->runs[i].f->v.pic;
        if (q && !q->num) {
            struct rt_pic **n = realloc(pics, (size_t)(npic + 1) * sizeof *n);
            if (!n)
                goto fail;
            pics = n, pics[npic++] = q, q->num = npic;
        }
    }
    puts0(&o, "GRT 1\n# GLOS rich text: docs/v1/grt.md\nbase ");
    put_ctoks(&o, &base, &none);
    puts0(&o, "\n");
    if (d->lines)
        puts0(&o, d->lines);
    for (p = 0; p < d->npara; p++) {
        unsigned long s = (unsigned long)gui_rtext_para_start(d, p), at = s;
        unsigned long e = p + 1 < d->npara ? (unsigned long)gui_rtext_para_start(d, p + 1) - 1 : tl;
        struct rt_cf *cur = NULL;               /* (NULL: the base) */
        int r = rt_run_index(d, s);
        if (e - s > broom) {
            unsigned char *nb = realloc(buf, e - s);
            if (!nb)
                goto fail;
            buf = nb, broom = e - s;
        }
        pt_read(&d->t, s, (char *)buf, e - s);
        puts0(&o, "p");
        put_ptoks(&o, &d->paras[p]->v);
        puts0(&o, " |");
        if (e > s || !is_base(&d->runs[rt_run_index(d, e)].f->v, &base))
            puts0(&o, " ");
        while (at < e) {                        /* (its runs, a mark where the format changes) */
            unsigned long re = r + 1 < d->nruns && rt_run_at(d, r + 1) < e ? rt_run_at(d, r + 1) : e;
            mark_to(&o, d->runs[r].f, &cur, &base);
            put_text(&o, buf + (at - s), re - at, re == e);
            at = re, r++;
        }
        mark_to(&o, d->runs[rt_run_index(d, e)].f, &cur, &base);       /* (its end's) */
        puts0(&o, "\n");
    }
    for (p = 0; p < npic; p++) {
        struct rt_pic *q = pics[p];
        putn(&o, "picture ", p + 1);
        puts0(&o, " type="), puts0(&o, q->type);
        putn(&o, " size=", q->w), putn(&o, "x", q->h), putn(&o, " shown=", q->show_w), putn(&o, "x", q->show_h);
        putn(&o, " bytes=", (long)q->data->len);
        if (q->extra)
            puts0(&o, " "), puts0(&o, q->extra);
        puts0(&o, "\n");
        put_base64(&o, q->data->b, q->data->len);
    }
    if (o.bad)
        goto fail;
    free(pics), free(buf);
    *len = (long)o.n;
    return o.b;
fail:
    free(pics), free(buf), free(o.b);
    return NULL;
}

/* ---- reading */
struct rd {
    const char *p, *e;                  /* the file left to read */
    long line;
    char *err;
    int room;
    struct gui_rtext *d;                /* the document made (rt_new's) */
    struct rt_cval base;                /* (its extra the reader's, malloc'd) */
    struct rt_cf *basecf;               /* ... interned */
    struct out text;
    struct rt_span *sp;
    int nsp, sroom;
    struct rt_pf **pf;
    long npf, proom;
    struct rt_pic **pic;                /* the pictures named so far (a reference each), by their numbers */
    int npic, picroom;
    struct out lines;                   /* lines this version doesn't know */
    int seen_p;
};

static int bad(struct rd *r, const char *why)
{
    if (r->err && r->room > 0 && r->line)
        snprintf(r->err, (size_t)r->room, GUI_T("line %ld: %s"), r->line, why);
    else if (r->err && r->room > 0)
        snprintf(r->err, (size_t)r->room, "%s", why);
    return -1;
}

static int next_line(struct rd *r, const char **ls, const char **le)
{
    const char *nl;
    if (r->p >= r->e)
        return 0;
    *ls = r->p;
    nl = memchr(r->p, '\n', (size_t)(r->e - r->p));
    *le = nl ? nl : r->e;
    r->p = nl ? nl + 1 : r->e;
    if (*le > *ls && (*le)[-1] == '\r')
        (*le)--;
    r->line++;
    return 1;
}

/* (strncmp, not memcmp, which the shared toolkit doesn't import: the lines hold no NUL, as they are UTF-8 checked) */
static int is(const char *s, const char *e, const char *w)
{
    size_t n = strlen(w);
    return (size_t)(e - s) == n && !strncmp(s, w, n);
}

static const char *val(const char *s, const char *e, const char *key)  /* after "key=", or NULL */
{
    size_t n = strlen(key);
    return (size_t)(e - s) > n && !strncmp(s, key, n) ? s + n : NULL;
}

static int number(const char *s, const char *e, long lo, long hi, long *out)
{
    long v = 0;
    int neg = s < e && *s == '-';
    s += neg;
    if (s >= e || e - s > 9)
        return 0;
    for (; s < e; s++) {
        if (*s < '0' || *s > '9')
            return 0;
        v = v * 10 + (*s - '0');
    }
    v = neg ? -v : v;
    if (v < lo || v > hi)
        return 0;
    *out = v;
    return 1;
}

/* The next token of [*p, e): spaces skipped; to a space or `stop`, neither inside "..." (with \" and \\). 1; 0 at
   the end or at `stop`; -1 a quote not closed. */
static int token(const char **p, const char *e, char stop, const char **ts, const char **te)
{
    const char *s = *p;
    int q = 0;
    while (s < e && *s == ' ')
        s++;
    if (s >= e || (stop && *s == stop)) {
        *p = s;
        return 0;
    }
    *ts = s;
    for (; s < e; s++)
        if (q) {
            if (*s == '\\' && s + 1 < e)
                s++;
            else if (*s == '"')
                q = 0;
        } else if (*s == '"')
            q = 1;
        else if (*s == ' ' || (stop && *s == stop))
            break;
    *te = *p = s;
    return q ? -1 : 1;
}

static void keep(struct out *o, const char *s, const char *e)  /* an attribute not known, kept */
{
    if (o->n)
        put(o, " ", 1);
    put(o, s, (unsigned long)(e - s));
}

static int colour(const char *s, const char *e, int none_ok, unsigned *out)
{
    int i;
    if (none_ok && is(s, e, "none")) {
        *out = GFX_NONE;
        return 1;
    }
    if (e - s == 7 && *s == '#') {
        unsigned v = 0;
        for (s++; s < e; s++) {
            int c = *s, h = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                            : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (h < 0)
                return 0;
            v = v << 4 | (unsigned)h;
        }
        *out = v;
        return 1;
    }
    for (i = 0; i < GLOS_ROLES; i++)
        if (is(s, e, ROLE[i])) {
            *out = GUI_STYLE_ROLE(i);
            return 1;
        }
    return 0;
}

static struct rt_pic *pic_named(struct rd *r, long num)        /* the picture of that number (made empty) */
{
    struct rt_pic *q;
    int i;
    for (i = 0; i < r->npic; i++)
        if (r->pic[i]->num == num)
            return r->pic[i];
    if (r->npic == r->picroom) {
        int room = r->picroom * 2 + 8;
        struct rt_pic **n = realloc(r->pic, (size_t)room * sizeof *n);
        if (!n)
            return NULL;
        r->pic = n, r->picroom = room;
    }
    if (!(q = rt_pic_new()))
        return NULL;
    q->num = num;
    return r->pic[r->npic++] = q;
}

/* A character attribute over v: 1; 0 not one this version knows; -1 a value it can't have; -2 no memory. */
static int ctok(struct rd *r, const char *s, const char *e, struct rt_cval *v)
{
    const char *x;
    long n;
    int i, off = *s == '-';
    for (i = 0; i < 3; i++)
        if (is(s, e, FAMILY[i])) {
            v->family = (i + 1) << 4;
            return 1;
        }
    if (*s >= '0' && *s <= '9') {
        if (!number(s, e, GUI_FONT_PX_MIN, GUI_FONT_PX_MAX, &n))
            return -1;
        v->px = (int)n;
        return 1;
    }
    for (i = 0; i < 6; i++)
        if (is(s + off, e, FLAG[i].name)) {
            if (off)
                v->flags &= ~FLAG[i].bit;
            else                                /* (raised turns lowered off, and the other way) */
                v->flags = (v->flags | FLAG[i].bit) & ~(FLAG[i].bit == GUI_RF_RAISED ? GUI_RF_LOWERED
                                                        : FLAG[i].bit == GUI_RF_LOWERED ? GUI_RF_RAISED : 0);
            return 1;
        }
    if ((x = val(s, e, "c=")) != NULL)
        return colour(x, e, 0, &v->rgb) ? 1 : -1;
    if ((x = val(s, e, "hl=")) != NULL)
        return colour(x, e, 1, &v->back) ? 1 : -1;
    if ((x = val(s, e, "pic=")) != NULL) {
        if (!number(x, e, 1, 999999, &n))
            return -1;
        return (v->pic = pic_named(r, n)) != NULL ? 1 : -2;
    }
    return 0;
}

/* Attributes up to `stop` (or the line's end) over v, those not known kept in *extra (malloc'd, or NULL). */
static int ctoks(struct rd *r, const char **p, const char *e, char stop, struct rt_cval *v, char **extra)
{
    struct out x = { NULL, 0, 0, 0 };
    const char *ts, *te;
    char why[96];
    int k;
    if (v->extra)
        puts0(&x, v->extra);
    while ((k = token(p, e, stop, &ts, &te)) != 0) {
        if (k < 0) {
            free(x.b);
            return bad(r, GUI_T("a quote not closed"));
        }
        switch (ctok(r, ts, te, v)) {
        case 0:
            keep(&x, ts, te);
            break;
        case -1:
            free(x.b);
            snprintf(why, sizeof why, GUI_T("a format it can't have: %.*s"), (int)(te - ts > 40 ? 40 : te - ts), ts);
            return bad(r, why);
        case -2:
            free(x.b);
            return bad(r, GUI_T("no memory"));
        }
    }
    if (x.bad) {
        free(x.b);
        return bad(r, GUI_T("no memory"));
    }
    *extra = x.b;
    return 0;
}

/* A paragraph attribute over v: 1; 0 not known; -1 a value it can't have. */
static int ptok(const char *s, const char *e, struct rt_pval *v)
{
    const char *x;
    long n;
    int i;
    if ((x = val(s, e, "kind=")) != NULL) {
        for (i = 0; i < 8; i++)
            if (KIND[i] && is(x, e, KIND[i]))
                return v->kind = (signed char)i, 1;
        return -1;
    }
    if ((x = val(s, e, "list=")) != NULL) {
        for (i = 0; i < 7; i++)
            if (is(x, e, LIST[i]))
                return v->list = (signed char)i, 1;
        return -1;
    }
    if ((x = val(s, e, "align=")) != NULL) {
        for (i = 0; i < 4; i++)
            if (is(x, e, ALIGN[i]))
                return v->align = (signed char)i, 1;
        return -1;
    }
    if ((x = val(s, e, "tabs=")) != NULL) {
        const char *c;
        for (v->ntabs = 0; x < e; x = c + 1) {
            for (c = x; c < e && *c != ','; c++)
                ;
            if (v->ntabs == GUI_RTABS || !number(x, c, v->ntabs ? v->tabs[v->ntabs - 1] + 1 : 1, GUI_RLEN_MAX, &n))
                return -1;
            v->tabs[v->ntabs++] = (short)n;
            if (c == e)
                break;
            if (c + 1 == e)
                return -1;
        }
        return 1;
    }
#define NUM(key, field, lo, hi) \
    if ((x = val(s, e, key)) != NULL) \
        return number(x, e, lo, hi, &n) ? (v->field = (short)n, 1) : -1;
    NUM("depth=", depth, 0, 8)
    NUM("start=", start, 0, 32767)
    NUM("left=", left, 0, GUI_RLEN_MAX)
    NUM("right=", right, 0, GUI_RLEN_MAX)
    NUM("first=", first, -GUI_RLEN_MAX, GUI_RLEN_MAX)
    NUM("before=", before, 0, GUI_RLEN_MAX)
    NUM("after=", after, 0, GUI_RLEN_MAX)
    NUM("line=", line, 50, 500)
#undef NUM
    return 0;
}

static int add_text(struct rd *r, const char *s, unsigned long n, struct rt_cf *f)    /* text in f, appended */
{
    unsigned long i;
    if (!n)
        return 0;
    if (f->v.pic)                               /* (a picture's format: only on U+FFFC) */
        for (i = 0; i < n; i += 3)
            if (n - i < 3 || memcmp(s + i, "\xEF\xBF\xBC", 3))
                return bad(r, GUI_T("a picture's format on text that isn't its U+FFFC"));
    put(&r->text, s, n);
    if (r->nsp && r->sp[r->nsp - 1].f == f) {
        r->sp[r->nsp - 1].len += n;
        return r->text.bad ? bad(r, GUI_T("no memory")) : 0;
    }
    if (r->nsp == r->sroom) {
        int room = r->sroom * 2 + 64;
        struct rt_span *ns = realloc(r->sp, (size_t)room * sizeof *ns);
        if (!ns)
            return bad(r, GUI_T("no memory"));
        r->sp = ns, r->sroom = room;
    }
    r->sp[r->nsp].len = n, r->sp[r->nsp++].f = f;
    f->refs++;
    return r->text.bad ? bad(r, GUI_T("no memory")) : 0;
}

static int read_base(struct rd *r, const char *s, const char *e)
{
    struct rt_cval v = rt_default_cval;
    struct rt_cf *f;
    char *extra = NULL;
    if (r->seen_p)
        return bad(r, GUI_T("the base after the text"));
    if (ctoks(r, &s, e, 0, &v, &extra))
        return -1;
    if (v.pic) {
        free(extra);
        return bad(r, GUI_T("a picture in the base"));
    }
    v.extra = extra;
    if (!(f = rt_cf_get(r->d, &v))) {
        free(extra);
        return bad(r, GUI_T("no memory"));
    }
    rt_cf_put(r->d, r->basecf);
    r->basecf = f;
    free(r->base.extra);
    r->base = v;                                /* (its extra the reader's) */
    return 0;
}

static int read_para(struct rd *r, const char *s, const char *e)
{
    struct rt_pval pv = rt_default_pval;
    struct out x = { NULL, 0, 0, 0 };
    struct rt_cf *cur = r->basecf;
    struct rt_pf *pf;
    const char *ts, *te;
    char why[96];
    int k, got = 0;
    while ((k = token(&s, e, 0, &ts, &te)) != 0) {
        if (k < 0) {
            free(x.b);
            return bad(r, GUI_T("a quote not closed"));
        }
        if (is(ts, te, "|")) {
            got = 1;
            break;
        }
        if ((k = ptok(ts, te, &pv)) < 0) {
            free(x.b);
            snprintf(why, sizeof why, GUI_T("a paragraph's format it can't have: %.*s"),
                     (int)(te - ts > 40 ? 40 : te - ts), ts);
            return bad(r, why);
        }
        if (!k)
            keep(&x, ts, te);
    }
    if (!got) {
        free(x.b);
        return bad(r, GUI_T("a paragraph without its |"));
    }
    if (pv.first < -pv.left) {
        free(x.b);
        return bad(r, GUI_T("a first line left of the left edge"));
    }
    pv.extra = x.b;
    pf = rt_pf_get(r->d, &pv);
    free(x.b);
    if (!pf)
        return bad(r, GUI_T("no memory"));
    if (r->npf == r->proom) {
        long room = r->proom * 2 + 64;
        struct rt_pf **np = realloc(r->pf, (size_t)room * sizeof *np);
        if (!np) {
            rt_pf_put(r->d, pf);
            return bad(r, GUI_T("no memory"));
        }
        r->pf = np, r->proom = room;
    }
    r->pf[r->npf++] = pf;
    s = te < e && *te == ' ' ? te + 1 : te;    /* (the text: after "| ") */
    cur->refs++;
    while (s < e) {
        const char *b = s;
        if (*s != '{') {
            while (s < e && *s != '{')
                s++;
            if (add_text(r, b, (unsigned long)(s - b), cur))
                goto fail;
        } else if (s + 1 < e && s[1] == '{') {
            if (add_text(r, "{", 1, cur))
                goto fail;
            s += 2;
        } else if (s + 1 < e && s[1] == '#') {  /* {#n}: a character by its number */
            unsigned char u[4];
            long c;
            int n;
            for (s += 2, b = s; s < e && *s != '}'; s++)
                ;
            if (s >= e || !number(b, s, 1, 0x10FFFF, &c) || c == '\n' || (c >= 0xD800 && c <= 0xDFFF)) {
                bad(r, GUI_T("a character it can't have"));
                goto fail;
            }
            s++;
            if (c < 0x80)
                u[0] = (unsigned char)c, n = 1;
            else if (c < 0x800)
                u[0] = (unsigned char)(0xC0 | c >> 6), u[1] = (unsigned char)(0x80 | (c & 63)), n = 2;
            else if (c < 0x10000)
                u[0] = (unsigned char)(0xE0 | c >> 12), u[1] = (unsigned char)(0x80 | (c >> 6 & 63)),
                u[2] = (unsigned char)(0x80 | (c & 63)), n = 3;
            else
                u[0] = (unsigned char)(0xF0 | c >> 18), u[1] = (unsigned char)(0x80 | (c >> 12 & 63)),
                u[2] = (unsigned char)(0x80 | (c >> 6 & 63)), u[3] = (unsigned char)(0x80 | (c & 63)), n = 4;
            if (add_text(r, (const char *)u, (unsigned long)n, cur))
                goto fail;
        } else {                                /* {...}: the format from here, against the base */
            struct rt_cval v = r->base;
            struct rt_cf *f;
            char *extra = NULL;
            s++;
            v.pic = NULL;
            if (ctoks(r, &s, e, '}', &v, &extra))
                goto fail;
            if (s >= e || *s != '}') {
                free(extra);
                bad(r, GUI_T("a { not closed"));
                goto fail;
            }
            s++;
            v.extra = extra;
            f = rt_cf_get(r->d, &v);
            free(extra);
            if (!f) {
                bad(r, GUI_T("no memory"));
                goto fail;
            }
            rt_cf_put(r->d, cur);
            cur = f;
        }
    }
    if (cur->v.pic) {
        bad(r, GUI_T("a picture's format on a paragraph's end"));
        goto fail;
    }
    if (add_text(r, "\n", 1, cur))              /* (its end, in the format at the line's end) */
        goto fail;
    rt_cf_put(r->d, cur);
    r->seen_p = 1;
    return 0;
fail:
    rt_cf_put(r->d, cur);
    return -1;
}

static long unbase64(const char *s, unsigned long n, unsigned char *out)       /* the bytes, or -1 */
{
    unsigned long i, k = 0;
    if (n % 4)
        return -1;
    for (i = 0; i < n; i += 4) {
        unsigned v = 0;
        int j, pad = 0;
        for (j = 0; j < 4; j++) {
            const char *x;
            if (s[i + j] == '=') {              /* (only at the end, one or two) */
                if (i + 4 < n || j < 2)
                    return -1;
                pad++, v <<= 6;
                continue;
            }
            if (pad || !s[i + j] || !(x = memchr(B64, s[i + j], 64)))
                return -1;
            v = v << 6 | (unsigned)(x - B64);
        }
        out[k++] = (unsigned char)(v >> 16);
        if (pad < 2)
            out[k++] = (unsigned char)(v >> 8);
        if (pad < 1)
            out[k++] = (unsigned char)v;
    }
    return (long)k;
}

static int read_picture(struct rd *r, const char *s, const char *e)
{
    struct out x = { NULL, 0, 0, 0 }, b64 = { NULL, 0, 0, 0 };
    const char *ts, *te, *v, *ls, *le;
    struct rt_pic *q;
    unsigned char *data = NULL;
    long num, w = 0, h = 0, sw = 0, sh = 0, len = -1, got, line = r->line, last;
    char type[16] = "";
    int k;
    if (token(&s, e, 0, &ts, &te) != 1 || !number(ts, te, 1, 999999, &num))
        return bad(r, GUI_T("a picture without its number"));
    while ((k = token(&s, e, 0, &ts, &te)) != 0) {
        const char *xx = NULL;
        if (k < 0) {
            free(x.b);
            return bad(r, GUI_T("a quote not closed"));
        }
        if ((v = val(ts, te, "type=")) != NULL) {
            for (xx = v; xx < te && ((*xx >= 'a' && *xx <= 'z') || (*xx >= '0' && *xx <= '9')); xx++)
                ;
            if (xx < te || te - v > 15)
                goto wrong;
            memcpy(type, v, (size_t)(te - v)), type[te - v] = 0;
        } else if ((v = val(ts, te, "size=")) != NULL || (xx = val(ts, te, "shown=")) != NULL) {
            const char *f = v ? v : xx, *c;
            long a, b;
            for (c = f; c < te && *c != 'x'; c++)
                ;
            if (c == te || !number(f, c, 1, 16384, &a) || !number(c + 1, te, 1, 16384, &b))
                goto wrong;
            if (v)
                w = a, h = b;
            else
                sw = a, sh = b;
        } else if ((v = val(ts, te, "bytes=")) != NULL) {
            if (!number(v, te, 1, 999999999, &len))
                goto wrong;
        } else
            keep(&x, ts, te);
    }
    if (!type[0] || !w || len < 0) {
        free(x.b);
        return bad(r, GUI_T("a picture without its type, size or bytes"));
    }
    while (r->p < r->e && *r->p == ' ' && next_line(r, &ls, &le))     /* (its bytes, base64, on lines of their own) */
        put(&b64, ls + 1, (unsigned long)(le - ls - 1));
    last = r->line, r->line = line;             /* (what is wrong now is said of its first line) */
    if (b64.bad || !(data = malloc(b64.n / 4 * 3 + 1))) {
        free(x.b), free(b64.b), free(data);
        return bad(r, GUI_T("no memory"));
    }
    got = unbase64(b64.b ? b64.b : "", b64.n, data);
    free(b64.b);
    if (got != len) {
        free(x.b), free(data);
        return bad(r, GUI_T("a picture's bytes aren't what it says"));
    }
    if (!(q = pic_named(r, num))) {
        free(x.b), free(data);
        return bad(r, GUI_T("no memory"));
    }
    if (q->filled) {
        free(x.b), free(data);
        return bad(r, GUI_T("a picture's number twice"));
    }
    memcpy(q->type, type, sizeof type);
    q->w = (int)w, q->h = (int)h, q->show_w = sw ? (int)sw : (int)w, q->show_h = sh ? (int)sh : (int)h;
    q->extra = x.b, q->filled = 1;
    q->data = rt_blob_new(data, (unsigned long)len);
    free(data);
    if (!q->data)
        return bad(r, GUI_T("no memory"));
    r->line = last;
    return 0;
wrong:
    free(x.b);
    return bad(r, GUI_T("a picture's attribute it can't have"));
}

static void rd_free(struct rd *r)
{
    int i;
    long k;
    for (i = 0; i < r->nsp; i++)
        rt_cf_put(r->d, r->sp[i].f);
    for (k = 0; k < r->npf; k++)
        rt_pf_put(r->d, r->pf[k]);
    rt_cf_put(r->d, r->basecf);
    for (i = 0; i < r->npic; i++)
        rt_pic_unref(r->pic[i]);
    free(r->sp), free(r->pf), free(r->pic), free(r->text.b), free(r->lines.b), free(r->base.extra);
    rt_free(r->d);
}

static int load_grt(struct gui_rtext *d, const char *bytes, long n, char *err, int room)
{
    struct rd r;
    const char *ls, *le;
    char why[96];
    int i, cont = 0;                            /* (lines going on with a space: 1 an unknown line's) */
    long v;
    memset(&r, 0, sizeof r);
    r.p = bytes, r.e = bytes + n, r.err = err, r.room = room, r.base = rt_default_cval;
    if (!(r.d = rt_new()) || !(r.basecf = rt_cf_get(r.d, &rt_default_cval))) {
        rd_free(&r);
        return bad(&r, GUI_T("no memory"));
    }
    if (n >= 3 && !memcmp(bytes, "\xEF\xBB\xBF", 3))    /* (a byte order mark) */
        r.p += 3;
    if (!next_line(&r, &ls, &le) || le - ls < 5 || memcmp(ls, "GRT ", 4)) {
        r.line = 0;
        rd_free(&r);
        return bad(&r, GUI_T("not GLOS rich text"));
    }
    for (ls += 4, i = 0; ls + i < le && ls[i] != ' '; i++)
        ;
    if (!number(ls, ls + i, 1, 999999, &v)) {
        rd_free(&r);
        return bad(&r, GUI_T("not GLOS rich text"));
    }
    if (v != 1) {
        snprintf(why, sizeof why, GUI_T("a later version of GLOS rich text (%ld): this GLOS reads version 1"), v);
        r.line = 0;
        rd_free(&r);
        return bad(&r, why);
    }
    while (next_line(&r, &ls, &le)) {
        const char *ts, *te, *s = ls;
        if (!rt_utf8_ok((const unsigned char *)ls, (unsigned long)(le - ls))) {
            rd_free(&r);
            return bad(&r, GUI_T("not UTF-8 text"));
        }
        if (ls < le && *ls == ' ') {            /* (going on from the line before) */
            if (cont != 1) {
                rd_free(&r);
                return bad(&r, GUI_T("a line going on from nothing"));
            }
            put(&r.lines, ls, (unsigned long)(le - ls)), put(&r.lines, "\n", 1);
            continue;
        }
        cont = 0;
        if (ls == le || *ls == '#')
            continue;
        token(&s, le, 0, &ts, &te);
        if ((is(ts, te, "p") ? read_para(&r, s, le) : is(ts, te, "base") ? read_base(&r, s, le)
             : is(ts, te, "picture") ? read_picture(&r, s, le) : (cont = 1, 0)) != 0) {
            rd_free(&r);
            return -1;
        }
        if (cont)                               /* (a line a later version wrote: kept as it is) */
            put(&r.lines, ls, (unsigned long)(le - ls)), put(&r.lines, "\n", 1);
    }
    for (i = 0; i < r.npic; i++)
        if (!r.pic[i]->filled) {
            snprintf(why, sizeof why, GUI_T("picture %ld is missing"), r.pic[i]->num);
            r.line = 0;
            rd_free(&r);
            return bad(&r, why);
        }
    if (!r.npf) {                               /* (no paragraph: one, empty) */
        struct rt_pf *pf = rt_pf_get(r.d, &rt_default_pval);
        if (!pf || !(r.pf = malloc(sizeof *r.pf)) || add_text(&r, "\n", 1, r.basecf)) {
            rt_pf_put(r.d, pf);
            rd_free(&r);
            return bad(&r, GUI_T("no memory"));
        }
        r.pf[r.npf++] = pf;
    }
    if (r.text.bad || r.lines.bad || rt_install(r.d, r.text.b, r.text.n - 1, r.sp, r.nsp, r.pf, r.npf)) {
        rd_free(&r);
        return bad(&r, GUI_T("no memory"));
    }
    r.text.b = NULL, r.nsp = 0, r.pf = NULL, r.npf = 0;        /* (the document's now; its last '\n' its end) */
    if (!r.base.extra)
        r.d->base = r.base, r.d->have_base = 1;
    r.d->lines = r.lines.b, r.lines.b = NULL;
    rt_cf_put(r.d, r.basecf), r.basecf = NULL;
    rt_take(d, r.d);
    r.d = NULL;
    rd_free(&r);
    return 0;
}

/* ---- text */
static int load_text(struct gui_rtext *d, const char *bytes, long n)
{
    struct out o = { NULL, 0, 0, 0 };
    struct gui_rtext *nd = rt_new();
    struct rt_span sp;
    struct rt_pf **pf = NULL;
    long i, k, ends = 0;
    for (i = 0; i < n;) {
        unsigned char c = (unsigned char)bytes[i];
        int len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        if (c == '\r') {
            put(&o, "\n", 1), ends++;
            i += i + 1 < n && bytes[i + 1] == '\n' ? 2 : 1;
        } else if (c && i + len <= n && rt_utf8_ok((const unsigned char *)bytes + i, (unsigned long)len)) {
            put(&o, bytes + i, (unsigned long)len);
            ends += c == '\n';
            i += len;
        } else {
            put(&o, "\xEF\xBF\xBD", 3);         /* (U+FFFD: not UTF-8, or a NUL) */
            i++;
        }
    }
    put(&o, "", 0);
    if (!nd || o.bad || !o.b || !(pf = malloc((size_t)(ends + 1) * sizeof *pf))
        || !(sp.f = rt_cf_get(nd, &rt_default_cval))) {
        free(o.b), free(pf), rt_free(nd);
        return -1;
    }
    for (k = 0; k <= ends; k++)
        if (!(pf[k] = rt_pf_get(nd, &rt_default_pval))) {
            while (k--)
                rt_pf_put(nd, pf[k]);
            rt_cf_put(nd, sp.f);
            free(o.b), free(pf), rt_free(nd);
            return -1;
        }
    sp.len = o.n + 1;
    if (rt_install(nd, o.b, o.n, &sp, 1, pf, ends + 1)) {
        for (k = 0; k <= ends; k++)
            rt_pf_put(nd, pf[k]);
        rt_cf_put(nd, sp.f);
        free(o.b), free(pf), rt_free(nd);
        return -1;
    }
    rt_take(d, nd);
    return 0;
}

int gui_rtext_load(struct gui_rtext *d, const char *bytes, long n, int format, char *err, int room)
{
    if (!d || n < 0 || (n && !bytes)) {
        if (err && room > 0)
            snprintf(err, (size_t)room, "%s", GUI_T("nothing to read"));
        return -1;
    }
    if (format == GUI_RT_GRT)
        return load_grt(d, n ? bytes : "", n, err, room);
    if (format == GUI_RT_TEXT) {
        if (load_text(d, n ? bytes : "", n) == 0)
            return 0;
        if (err && room > 0)
            snprintf(err, (size_t)room, "%s", GUI_T("no memory"));
        return -1;
    }
    if (err && room > 0)
        snprintf(err, (size_t)room, "%s", GUI_T("a kind of file it can't read"));
    return -1;
}

char *gui_rtext_save(struct gui_rtext *d, int format, long *n)
{
    long len = 0;
    char *s = NULL;
    if (!d)
        return NULL;
    if (format == GUI_RT_GRT)
        s = save_grt(d, &len);
    else if (format == GUI_RT_TEXT && (s = gui_rtext_text(d, 0, (long)d->t.length)) != NULL)
        len = (long)d->t.length;
    if (n)
        *n = s ? len : 0;
    return s;
}
