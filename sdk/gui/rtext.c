/* The rich-text document (the parity plan's item 1, step R2; include/glos/gui.h's gui_rtext_*; docs/v1/toolkit-2.md,
 * "Rich text documents"). GRT, its file, is rtfile.c's.
 *
 * The text is a piece table (piece.h): a paragraph is a line of it. Each byte has a character format, and so has the
 * document's end (a paragraph mark of its own, one byte past the text): the runs, sorted by where they start, cover
 * the length and 1, neighbours differing. Each paragraph has a paragraph format. Formats are interned, counted, in the
 * document (rtint.h), so a run or a paragraph holds a pointer and two formats are the same when the pointers are.
 *
 * Every change is an operation of three kinds, each of which can be done and undone:
 *   - a splice: bytes put in at an offset or taken out (the bytes, their formats, the formats of the paragraphs they
 *     touch while they are there, and the one paragraph's format while they aren't);
 *   - runs: the formats of a range replaced (the old and the new);
 *   - paragraphs: the formats of some paragraphs replaced (the old and the new).
 * A step of the toolkit's undo (undo.c) is a list of operations: one change, or those between gui_rtext_begin and
 * _end. A character typed (or deleted) is a step with a merge key, which gui_undo folds into the step before when it
 * goes on from where that one stopped within a second; a word begun after a space isn't folded (rtext_merge). */
#include <stdio.h>

#include "rtint.h"

#define KEY_TYPE 0x52540001u            /* gui_undo's merge keys: a character typed ... */
#define KEY_DEL  0x52540002u            /* ... and one deleted */
#define RF_FIELDS (GUI_RF_FAMILY | GUI_RF_SIZE | GUI_RF_RGB | GUI_RF_BACK | GUI_RF_LINK)
#define RP_ALL   0xFFFu
#define PIC_MAX  16384
#define START_MAX 32767

const struct rt_cval rt_default_cval = { GUI_FAMILY_SANS, 13, 0, GUI_STYLE_ROLE(GLOS_ROLE_FIELD_TEXT), GFX_NONE, NULL,
                                         NULL };
const struct rt_pval rt_default_pval = { GUI_RB_PARA, GUI_RL_NONE, 0, GUI_RA_LEFT, 0, 0, 0, 0, 0, 0, 0, 100, { 0 },
                                         NULL };

enum { OP_SPLICE, OP_RUNS, OP_PARAS };
struct rt_op {
    int kind;
    int ins;                            /* (a splice) 1: it put the bytes in; 0: it took them out */
    unsigned key;                       /* KEY_TYPE or KEY_DEL: one character typed or deleted; else 0 */
    unsigned long at, n;                /* a splice's bytes; runs: the range (the end's byte may be in it) */
    char *text;                         /* (a splice) the bytes */
    struct rt_list runs;                /* a splice: the bytes' formats; runs: the old ones */
    struct rt_list runs2;               /* runs: the new ones */
    long para, np;                      /* a splice: the paragraph it is in, and how many it makes while it is
                                           there; paragraphs: the first, how many */
    struct rt_pf **pres;                /* a splice: those np paragraphs' formats; paragraphs: the old ones */
    struct rt_pf **pnew;                /* paragraphs: the new ones */
    struct rt_pf *abs;                  /* a splice: the paragraph's format while the bytes aren't there */
};
struct rt_step {
    struct gui_rtext *d;
    int n, room;
    struct rt_op *ops;
    unsigned before, after;             /* the states before and after it */
};

/* ---- UTF-8 */
int rt_utf8_ok(const unsigned char *s, unsigned long n)
{
    unsigned long i = 0;
    while (i < n) {
        unsigned c = s[i], need, cp, k;
        if (c == 0)
            return 0;
        if (c < 0x80) {
            i++;
            continue;
        }
        if (c >= 0xC2 && c <= 0xDF)
            need = 1, cp = c & 0x1F;
        else if (c >= 0xE0 && c <= 0xEF)
            need = 2, cp = c & 0x0F;
        else if (c >= 0xF0 && c <= 0xF4)
            need = 3, cp = c & 0x07;
        else
            return 0;
        if (n - i <= need)
            return 0;
        for (k = 1; k <= need; k++) {
            if ((s[i + k] & 0xC0) != 0x80)
                return 0;
            cp = cp << 6 | (s[i + k] & 0x3F);
        }
        if ((need == 2 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF)))
            || (need == 3 && (cp < 0x10000 || cp > 0x10FFFF)))
            return 0;
        i += need + 1;
    }
    return 1;
}

static int one_char(const char *s, unsigned long n)    /* (valid UTF-8) one character */
{
    unsigned c = (unsigned char)s[0];
    return n == (c < 0x80 ? 1u : c < 0xE0 ? 2u : c < 0xF0 ? 3u : 4u);
}

/* ---- formats and pictures */
static int str_same(const char *a, const char *b) { return a == b || (a && b && !strcmp(a, b)); }

int rt_cval_same(const struct rt_cval *a, const struct rt_cval *b)
{
    return a->family == b->family && a->px == b->px && a->flags == b->flags && a->rgb == b->rgb && a->back == b->back
           && a->pic == b->pic && str_same(a->extra, b->extra);
}

int rt_pval_same(const struct rt_pval *a, const struct rt_pval *b)
{
    int i;
    if (a->kind != b->kind || a->list != b->list || a->depth != b->depth || a->align != b->align
        || a->start != b->start || a->ntabs != b->ntabs || a->left != b->left || a->right != b->right
        || a->first != b->first || a->before != b->before || a->after != b->after || a->line != b->line
        || !str_same(a->extra, b->extra))
        return 0;
    for (i = 0; i < a->ntabs; i++)
        if (a->tabs[i] != b->tabs[i])
            return 0;
    return 1;
}

struct rt_blob *rt_blob_new(const void *b, unsigned long len)
{
    struct rt_blob *x;
    if (len > 0x7FFFFFF0ul - sizeof *x || !(x = malloc(sizeof *x + len)))
        return NULL;
    x->refs = 1, x->len = len;
    if (b && len)
        memcpy(x->b, b, len);
    return x;
}

void rt_blob_unref(struct rt_blob *b)
{
    if (b && !--b->refs)
        free(b);
}

struct rt_pic *rt_pic_new(void)
{
    struct rt_pic *p = calloc(1, sizeof *p);
    if (p)
        p->refs = 1;
    return p;
}

void rt_pic_unref(struct rt_pic *p)
{
    if (p && !--p->refs) {
        rt_blob_unref(p->data), rt_blob_unref(p->px);
        free(p->extra);
        free(p);
    }
}

struct rt_cf *rt_cf_get(struct gui_rtext *d, const struct rt_cval *v)
{
    struct rt_cf *f;
    int i;
    for (i = 0; i < d->ncf; i++)
        if (rt_cval_same(&d->cfs[i]->v, v)) {
            d->cfs[i]->refs++;
            return d->cfs[i];
        }
    if (d->ncf == d->cfroom) {
        int room = d->cfroom * 2 + 16;
        struct rt_cf **n = realloc(d->cfs, (size_t)room * sizeof *n);
        if (!n)
            return NULL;
        d->cfs = n, d->cfroom = room;
    }
    if (!(f = malloc(sizeof *f)))
        return NULL;
    f->refs = 1, f->v = *v;
    if (v->extra && !(f->v.extra = strdup(v->extra))) {
        free(f);
        return NULL;
    }
    if (f->v.pic)
        f->v.pic->refs++;
    d->cfs[d->ncf++] = f;
    return f;
}

static void cf_free(struct rt_cf *f)
{
    rt_pic_unref(f->v.pic);
    free(f->v.extra);
    free(f);
}

void rt_cf_put(struct gui_rtext *d, struct rt_cf *f)
{
    int i;
    if (!f || --f->refs)
        return;
    for (i = 0; i < d->ncf; i++)
        if (d->cfs[i] == f) {
            d->cfs[i] = d->cfs[--d->ncf];
            break;
        }
    cf_free(f);
}

struct rt_pf *rt_pf_get(struct gui_rtext *d, const struct rt_pval *v)
{
    struct rt_pf *f;
    int i;
    for (i = 0; i < d->npf; i++)
        if (rt_pval_same(&d->pfs[i]->v, v)) {
            d->pfs[i]->refs++;
            return d->pfs[i];
        }
    if (d->npf == d->pfroom) {
        int room = d->pfroom * 2 + 8;
        struct rt_pf **n = realloc(d->pfs, (size_t)room * sizeof *n);
        if (!n)
            return NULL;
        d->pfs = n, d->pfroom = room;
    }
    if (!(f = malloc(sizeof *f)))
        return NULL;
    f->refs = 1, f->v = *v;
    for (i = f->v.ntabs; i < GUI_RTABS; i++)    /* (the stops past ntabs: 0, as the comparison doesn't look) */
        f->v.tabs[i] = 0;
    if (v->extra && !(f->v.extra = strdup(v->extra))) {
        free(f);
        return NULL;
    }
    d->pfs[d->npf++] = f;
    return f;
}

void rt_pf_put(struct gui_rtext *d, struct rt_pf *f)
{
    int i;
    if (!f || --f->refs)
        return;
    for (i = 0; i < d->npf; i++)
        if (d->pfs[i] == f) {
            d->pfs[i] = d->pfs[--d->npf];
            break;
        }
    free(f->v.extra);
    free(f);
}

/* ---- the text */
static unsigned long tlen(const struct gui_rtext *d) { return (unsigned long)d->t.length; }

static int boundary(struct gui_rtext *d, unsigned long at)     /* not inside a character */
{
    return at == 0 || at >= tlen(d) || (pt_byte(&d->t, at) & 0xC0) != 0x80;
}

static int range_ok(struct gui_rtext *d, long from, long to)
{
    return from >= 0 && from <= to && (unsigned long)to <= tlen(d) && boundary(d, (unsigned long)from)
           && boundary(d, (unsigned long)to);
}

/* ---- (R3) the paragraphs' index: each paragraph's start kept (rtint.h), so a paragraph's start is read and an
   offset's paragraph found by halves, where the piece table's lines read the text from its piece's start (a loaded
   document is one piece: 41 ms at 300 KB on the 486). A change moves the starts after it by a shift owed from there:
   typing on in one paragraph changes the shift alone; a change elsewhere first settles the starts between. */
long rt_para_start(const struct gui_rtext *d, long p) { return d->pst[p] + (p >= d->from ? d->shift : 0); }

long rt_para_of(const struct gui_rtext *d, unsigned long at)
{
    long lo = 0, hi = d->npara - 1;
    while (lo < hi) {
        long mid = (lo + hi + 1) / 2;
        if ((unsigned long)rt_para_start(d, mid) <= at)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

static void pst_settle(struct gui_rtext *d)    /* the shift owed applied: none owed */
{
    long i;
    if (d->shift)
        for (i = d->from; i < d->npara; i++)
            d->pst[i] += d->shift;
    d->from = d->npara, d->shift = 0;
}

static void pst_shift(struct gui_rtext *d, long from, long delta)     /* paragraphs from `from` on start delta later */
{
    long i;
    if (!delta || from >= d->npara)
        return;
    if (!d->shift)
        d->from = from;
    else if (from < d->from)                    /* (the starts between moved by delta now, the owed ones with them) */
        for (i = from; i < d->from; i++)
            d->pst[i] += delta;
    else                                        /* (... by the shift owed now: owed from `from` on) */
        for (i = d->from; i < from; i++)
            d->pst[i] += d->shift;
    if (from > d->from || !d->shift)
        d->from = from;
    d->shift += delta;
}

int rt_index_sound(const struct gui_rtext *d)
{
    long p = 1;
    unsigned long at, n = tlen(d);
    char c;
    if (!d->pst || d->npara < 1 || rt_para_start(d, 0) != 0)
        return 0;
    for (at = 0; at < n; at++) {
        c = (char)pt_byte((struct ptable *)&d->t, at);
        if (c == '\n' && (p >= d->npara || rt_para_start(d, p++) != (long)at + 1))
            return 0;
    }
    return p == d->npara;
}

static long para_start(struct gui_rtext *d, long p) { return rt_para_start(d, p); }
static long para_of(struct gui_rtext *d, unsigned long at) { return rt_para_of(d, at); }

static long count_ends(const char *s, unsigned long n)
{
    long k = 0;
    const char *e = s + n;
    while (s < e && (s = memchr(s, '\n', (size_t)(e - s))) != NULL)
        k++, s++;
    return k;
}

/* ---- runs */
int rt_run_index(const struct gui_rtext *d, unsigned long at)
{
    int lo = 0, hi = d->nruns - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (rt_run_at(d, mid) <= at)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

static unsigned long run_end(const struct gui_rtext *d, int i)
{
    return i + 1 < d->nruns ? rt_run_at(d, i + 1) : tlen(d) + 1;
}

/* (R3) The runs' starts moved by a shift owed, as the paragraphs' (pst_shift): a character typed in a run of its
   format, or one deleted inside a run, makes and takes no run, and moved every run after it (19 ms a character at the
   start of a 300 KB document on the 486, its runs' starts written again); now it moves the shift. */
static void runs_settle(struct gui_rtext *d)
{
    int i;
    if (d->rshift)
        for (i = d->rfrom; i < d->nruns; i++)
            d->runs[i].at = (unsigned long)((long)d->runs[i].at + d->rshift);
    d->rfrom = d->nruns, d->rshift = 0;
}

static void runs_shift(struct gui_rtext *d, int from, long delta)
{
    int i;
    if (!delta || from >= d->nruns)
        return;
    if (!d->rshift)
        d->rfrom = from;
    else if (from < d->rfrom)
        for (i = from; i < d->rfrom; i++)
            d->runs[i].at = (unsigned long)((long)d->runs[i].at + delta);
    else
        for (i = d->rfrom; i < from; i++)
            d->runs[i].at = (unsigned long)((long)d->runs[i].at + d->rshift);
    if (from > d->rfrom || !d->rshift)
        d->rfrom = from;
    d->rshift += delta;
}

static struct rt_cf *cf_at(struct gui_rtext *d, unsigned long at) { return d->runs[rt_run_index(d, at)].f; }

static int runs_room(struct gui_rtext *d, int more)
{
    if (d->nruns + more > d->rroom) {
        int room = (d->nruns + more) * 2 + 16;
        struct rt_run *n = realloc(d->runs, (size_t)room * sizeof *n);
        if (!n)
            return -1;
        d->runs = n, d->rroom = room;
    }
    return 0;
}

static int paras_room(struct gui_rtext *d, long more)
{
    if (d->npara + more > d->proom) {
        long room = (d->npara + more) * 2 + 16, *ps;
        struct rt_pf **n = realloc(d->paras, (size_t)room * sizeof *n);
        if (!n)
            return -1;
        d->paras = n;
        if (!(ps = realloc(d->pst, (size_t)room * sizeof *ps)))
            return -1;                          /* (paras the larger: harmless, proom as it was) */
        d->pst = ps, d->proom = room;
    }
    return 0;
}

static int split(struct gui_rtext *d, unsigned long at)        /* a run made to start at `at` (room made first) */
{
    int i;
    if (at == 0)
        return 0;
    i = rt_run_index(d, at);
    if (d->runs[i].at == at)
        return i;
    memmove(&d->runs[i + 2], &d->runs[i + 1], (size_t)(d->nruns - i - 1) * sizeof *d->runs);
    d->runs[i + 1].at = at, d->runs[i + 1].f = d->runs[i].f;
    d->runs[i].f->refs++;
    d->nruns++;
    return i + 1;
}

static void normalize(struct gui_rtext *d, int k, int hi)       /* neighbours in [k, hi] the same: one */
{
    if (hi > d->nruns - 1)
        hi = d->nruns - 1;
    while (k < hi)
        if (d->runs[k].f == d->runs[k + 1].f) {
            rt_cf_put(d, d->runs[k + 1].f);
            memmove(&d->runs[k + 1], &d->runs[k + 2], (size_t)(d->nruns - k - 2) * sizeof *d->runs);
            d->nruns--, hi--;
        } else
            k++;
}

/* The run space's [from, to) made newlen bytes in l's formats (l: NULL for none), its end `end` before (room made for
   l's runs and 2 first). */
static void runs_replace(struct gui_rtext *d, unsigned long from, unsigned long to, unsigned long newlen,
                         const struct rt_list *l, unsigned long end)
{
    int i, j, k, m = l ? l->n : 0, n0;
    long delta = (long)newlen - (long)(to - from);
    unsigned long at;
    if (from == to && m == 1 && l->s[0].len == newlen) {       /* (R3: bytes put in in the format before them, or of
                                                   the run they are in: no run made, those after moved) */
        i = rt_run_index(d, from);
        if (rt_run_at(d, i) == from && i > 0 && d->runs[i - 1].f == l->s[0].f) {
            runs_shift(d, i, delta);
            return;
        }
        if (d->runs[i].f == l->s[0].f) {
            runs_shift(d, i + 1, delta);
            return;
        }
    } else if (!m && !newlen && to > from) {    /* (... bytes taken out of one run, which keeps some) */
        i = rt_run_index(d, from);
        if (to <= run_end(d, i) && !(from == rt_run_at(d, i) && to == run_end(d, i))) {
            runs_shift(d, i + 1, delta);
            return;
        }
    }
    runs_settle(d);                             /* (runs made or taken: the starts written first) */
    j = to >= end ? d->nruns : split(d, to);
    n0 = d->nruns;
    i = split(d, from);
    if (d->nruns > n0)
        j++;
    for (k = i; k < j; k++)
        rt_cf_put(d, d->runs[k].f);
    memmove(&d->runs[i + m], &d->runs[j], (size_t)(d->nruns - j) * sizeof *d->runs);
    d->nruns += m - (j - i);
    for (k = 0, at = from; k < m; k++) {
        d->runs[i + k].at = at, d->runs[i + k].f = l->s[k].f;
        l->s[k].f->refs++;
        at += l->s[k].len;
    }
    for (k = i + m; k < d->nruns; k++)
        d->runs[k].at = (unsigned long)((long)d->runs[k].at + delta);
    normalize(d, i > 0 ? i - 1 : 0, i + m);
}

static void list_free(struct gui_rtext *d, struct rt_list *l)
{
    int i;
    for (i = 0; i < l->n; i++)
        rt_cf_put(d, l->s[i].f);
    free(l->s);
    l->s = NULL, l->n = 0;
}

static int runs_get(struct gui_rtext *d, unsigned long from, unsigned long to, struct rt_list *l)
{
    int i, k, n = 0;
    l->n = 0, l->s = NULL;
    if (from >= to)
        return 0;
    i = rt_run_index(d, from);
    for (k = i; k < d->nruns && rt_run_at(d, k) < to; k++)
        n++;
    if (!(l->s = malloc((size_t)n * sizeof *l->s)))
        return -1;
    for (k = i; k < i + n; k++) {
        unsigned long s = rt_run_at(d, k) > from ? rt_run_at(d, k) : from, e = run_end(d, k) < to ? run_end(d, k) : to;
        l->s[l->n].len = e - s, l->s[l->n++].f = d->runs[k].f;
        d->runs[k].f->refs++;
    }
    return 0;
}

static int list_copy(struct gui_rtext *to, const struct rt_list *from, struct rt_list *l)     /* from's formats,
                                                   another document's, as to's */
{
    int i;
    l->n = 0;
    if (!(l->s = malloc((size_t)(from->n ? from->n : 1) * sizeof *l->s)))
        return -1;
    for (i = 0; i < from->n; i++) {
        struct rt_cf *f = rt_cf_get(to, &from->s[i].f->v);
        if (!f) {
            list_free(to, l);
            return -1;
        }
        l->s[l->n].len = from->s[i].len, l->s[l->n++].f = f;
    }
    return 0;
}

static int lists_same(const struct rt_list *a, const struct rt_list *b)
{
    int i;
    if (a->n != b->n)
        return 0;
    for (i = 0; i < a->n; i++)
        if (a->s[i].len != b->s[i].len || a->s[i].f != b->s[i].f)
            return 0;
    return 1;
}

/* ---- the primitives: the document changed, its watcher told */
static void told(struct gui_rtext *d, long para, long gone, long made)
{
    d->changes++;
    if (d->watch)
        d->watch(d->watch_ctx, para, gone, made);
    if (d->lay_fn)
        d->lay_fn(d->lay_ctx, para, gone, made);
}

static int prim_put(struct gui_rtext *d, const struct rt_op *o)       /* a splice's bytes put in */
{
    unsigned long end = tlen(d) + 1;
    long i, p = o->para;
    struct rt_pf *was = d->paras[p];
    if (runs_room(d, o->runs.n + 2) || paras_room(d, o->np - 1) || pt_insert(&d->t, o->at, o->text, o->n))
        return -1;
    runs_replace(d, o->at, o->at, o->n, &o->runs, end);
    if (o->np > 1) {                            /* (the index: the new paragraphs' starts, those after moved) */
        const char *q = o->text, *e = o->text + o->n;
        long k = p + 1;
        pst_settle(d);
        memmove(&d->paras[p + o->np], &d->paras[p + 1], (size_t)(d->npara - p - 1) * sizeof *d->paras);
        memmove(&d->pst[p + o->np], &d->pst[p + 1], (size_t)(d->npara - p - 1) * sizeof *d->pst);
        while (q < e && (q = memchr(q, '\n', (size_t)(e - q))) != NULL)
            d->pst[k++] = (long)o->at + (long)(++q - o->text);
    }
    for (i = 0; i < o->np; i++) {
        d->paras[p + i] = o->pres[i];
        o->pres[i]->refs++;
    }
    d->npara += o->np - 1;
    if (o->np > 1)
        d->from = d->npara;
    pst_shift(d, p + o->np, (long)o->n);
    rt_pf_put(d, was);
    told(d, p, 1, o->np);
    return 0;
}

static int prim_take(struct gui_rtext *d, const struct rt_op *o)      /* ... taken out */
{
    unsigned long end = tlen(d) + 1;
    long i, p = o->para;
    if (runs_room(d, 2) || pt_delete(&d->t, o->at, o->n))
        return -1;
    runs_replace(d, o->at, o->at + o->n, 0, NULL, end);
    o->abs->refs++;
    for (i = 0; i < o->np; i++)
        rt_pf_put(d, d->paras[p + i]);
    d->paras[p] = o->abs;
    if (o->np > 1) {
        pst_settle(d);
        memmove(&d->paras[p + 1], &d->paras[p + o->np], (size_t)(d->npara - p - o->np) * sizeof *d->paras);
        memmove(&d->pst[p + 1], &d->pst[p + o->np], (size_t)(d->npara - p - o->np) * sizeof *d->pst);
    }
    d->npara -= o->np - 1;
    if (o->np > 1)
        d->from = d->npara;
    pst_shift(d, p + 1, -(long)o->n);
    told(d, p, o->np, 1);
    return 0;
}

static int prim_runs(struct gui_rtext *d, unsigned long from, unsigned long len, const struct rt_list *l)
{
    long a, b;
    if (runs_room(d, l->n + 2))
        return -1;
    a = para_of(d, from), b = para_of(d, from + len - 1);
    runs_replace(d, from, from + len, len, l, tlen(d) + 1);
    told(d, a, b - a + 1, b - a + 1);
    return 0;
}

static void prim_paras(struct gui_rtext *d, long first, long n, struct rt_pf *const *l)
{
    long i;
    for (i = 0; i < n; i++) {
        struct rt_pf *was = d->paras[first + i];
        d->paras[first + i] = l[i];
        l[i]->refs++;
        rt_pf_put(d, was);
    }
    told(d, first, n, n);
}

/* ---- operations and steps (the toolkit's undo's) */
static void op_free(struct gui_rtext *d, struct rt_op *o)
{
    long i;
    free(o->text);
    list_free(d, &o->runs), list_free(d, &o->runs2);
    for (i = 0; o->pres && i < o->np; i++)
        rt_pf_put(d, o->pres[i]);
    for (i = 0; o->pnew && i < o->np; i++)
        rt_pf_put(d, o->pnew[i]);
    free(o->pres), free(o->pnew);
    rt_pf_put(d, o->abs);
    memset(o, 0, sizeof *o);
}

static unsigned op_bytes(const struct rt_op *o)
{
    return (unsigned)(o->n * (o->kind == OP_SPLICE) + (unsigned long)(o->runs.n + o->runs2.n) * 8
                      + (unsigned long)o->np * 8 + 64);
}

static void op_do(struct gui_rtext *d, struct rt_op *o, int redo)
{
    if (o->kind == OP_SPLICE) {
        if (o->ins == redo)
            prim_put(d, o);
        else
            prim_take(d, o);
    } else if (o->kind == OP_RUNS)
        prim_runs(d, o->at, o->n, redo ? &o->runs2 : &o->runs);
    else
        prim_paras(d, o->para, o->np, redo ? o->pnew : o->pres);
}

static void step_undo(void *data)
{
    struct rt_step *s = data;
    int i;
    s->d->busy++;
    for (i = s->n - 1; i >= 0; i--)
        op_do(s->d, &s->ops[i], 0);
    s->d->state = s->before;
    s->d->busy--;
}

static void step_redo(void *data)
{
    struct rt_step *s = data;
    int i;
    s->d->busy++;
    for (i = 0; i < s->n; i++)
        op_do(s->d, &s->ops[i], 1);
    s->d->state = s->after;
    s->d->busy--;
}

static void step_drop(void *data)
{
    struct rt_step *s = data;
    int i;
    for (i = 0; i < s->n; i++)
        op_free(s->d, &s->ops[i]);
    free(s->ops);
    free(s);
}

static int is_space(int c) { return c == ' ' || c == '\t' || c == '\n'; }

/* gui_undo's merge: a character typed after the step's last splice (where it ended, a word not begun after a space),
   or deleted before it (Backspace) or where it was (Delete): folded into it. The joined splice is made anew (its
   formats counted), then the old one's let go of (b's own go with b). */
static int rtext_merge(void *into, void *data)
{
    struct rt_step *a = into, *b = data;
    struct rt_op *x, *y, *first, *second;
    struct rt_pf **p, *abs;
    struct rt_span *s;
    char *t;
    long i, np = 0;
    int k, ns = 0, from_last;
    if (b->n != 1 || !a->n)
        return 0;
    x = &a->ops[a->n - 1], y = &b->ops[0];
    if (x->kind != OP_SPLICE || y->kind != OP_SPLICE || x->ins != y->ins || !y->key)
        return 0;
    if (y->ins) {                               /* typed on: x's paragraphs but its last, then y's */
        if (x->at + x->n != y->at || x->pres[x->np - 1] != y->abs
            || (is_space((unsigned char)x->text[x->n - 1]) && !is_space((unsigned char)y->text[0])))
            return 0;
        first = x, second = y, from_last = 1, abs = x->abs;
    } else if (y->at + y->n == x->at) {         /* Backspace: y's but its last, then x's */
        if (y->pres[y->np - 1] != x->abs)
            return 0;
        first = y, second = x, from_last = 1, abs = y->abs;
    } else if (y->at == x->at) {                /* Delete: x's, then y's but its first */
        if (y->pres[0] != x->abs)
            return 0;
        first = x, second = y, from_last = 0, abs = y->abs;
    } else
        return 0;
    t = malloc(x->n + y->n);
    p = malloc((size_t)(x->np + y->np) * sizeof *p);
    s = malloc((size_t)(x->runs.n + y->runs.n) * sizeof *s);
    if (!t || !p || !s) {
        free(t), free(p), free(s);
        return 0;
    }
    memcpy(t, first->text, first->n), memcpy(t + first->n, second->text, second->n);
    for (i = 0; i < first->np - from_last; i++)
        p[np++] = first->pres[i];
    for (i = 1 - from_last; i < second->np; i++)
        p[np++] = second->pres[i];
    for (k = 0; k < first->runs.n; k++)
        s[ns++] = first->runs.s[k];
    for (k = 0; k < second->runs.n; k++)
        if (k == 0 && s[ns - 1].f == second->runs.s[0].f)
            s[ns - 1].len += second->runs.s[0].len;
        else
            s[ns++] = second->runs.s[k];
    for (i = 0; i < np; i++)                    /* (counted as the joined splice's) */
        p[i]->refs++;
    for (k = 0; k < ns; k++)
        s[k].f->refs++;
    abs->refs++;
    for (i = 0; i < x->np; i++)                 /* (x's own let go of) */
        rt_pf_put(a->d, x->pres[i]);
    list_free(a->d, &x->runs);
    rt_pf_put(a->d, x->abs);
    free(x->pres), free(x->text);
    x->text = t, x->pres = p, x->np = np, x->runs.s = s, x->runs.n = ns, x->abs = abs;
    x->at = first->at, x->para = first->para, x->n += y->n;
    a->after = b->after;
    return 1;
}

/* A change done (o applied): a step of the undo, or of the step gui_rtext_begin gathers. o is the step's now. */
static void record(struct gui_rtext *d, struct rt_op *o, const char *name, unsigned before)
{
    struct rt_step *s = NULL;
    d->state = ++d->serial;
    if (d->group) {
        s = d->pending;
        if (!s && (s = d->pending = calloc(1, sizeof *s)) != NULL)
            s->d = d, s->before = d->gbefore;
        if (s && s->n == s->room) {
            int room = s->room * 2 + 4;
            struct rt_op *n = realloc(s->ops, (size_t)room * sizeof *n);
            if (n)
                s->ops = n, s->room = room;
        }
        if (!s || s->n == s->room) {            /* (no memory: the change stays, its undo doesn't) */
            op_free(d, o);
            return;
        }
        s->ops[s->n++] = *o;
        s->after = d->state;
        return;
    }
    if (!d->undo || !(s = calloc(1, sizeof *s)) || !(s->ops = malloc(sizeof *s->ops))) {
        free(s);
        op_free(d, o);
        return;
    }
    s->d = d, s->n = s->room = 1, s->ops[0] = *o, s->before = before, s->after = d->state;
    gui_undo_push(d->undo, name, step_undo, step_redo, s, op_bytes(o), step_drop, o->key ? rtext_merge : NULL, o->key);
}

/* ---- the document */
struct gui_rtext *rt_new(void)
{
    struct gui_rtext *d = calloc(1, sizeof *d);
    if (!d)
        return NULL;
    pt_init(&d->t, NULL, 0);
    if (runs_room(d, 1) || paras_room(d, 1) || !(d->runs[0].f = rt_cf_get(d, &rt_default_cval))
        || !(d->paras[0] = rt_pf_get(d, &rt_default_pval))) {
        rt_free(d);
        return NULL;
    }
    d->runs[0].at = 0, d->nruns = 1, d->npara = 1;
    d->pst[0] = 0, d->from = 1, d->shift = 0;
    d->rfrom = 1, d->rshift = 0;
    return d;
}

static void contents_free(struct gui_rtext *d)
{
    int i;
    long k;
    for (i = 0; i < d->nruns; i++)
        rt_cf_put(d, d->runs[i].f);
    for (k = 0; k < d->npara; k++)
        rt_pf_put(d, d->paras[k]);
    for (i = 0; i < d->ncf; i++)                /* (none left, unless a count went wrong) */
        cf_free(d->cfs[i]);
    for (i = 0; i < d->npf; i++) {
        free(d->pfs[i]->v.extra);
        free(d->pfs[i]);
    }
    free(d->runs), free(d->paras), free(d->cfs), free(d->pfs), free(d->lines), free(d->pst);
    pt_free(&d->t);
    d->runs = NULL, d->paras = NULL, d->cfs = NULL, d->pfs = NULL, d->lines = NULL, d->pst = NULL;
    d->from = d->shift = 0, d->rfrom = 0, d->rshift = 0;
    d->nruns = d->rroom = d->ncf = d->cfroom = d->npf = d->pfroom = 0, d->npara = d->proom = 0;
}

void rt_free(struct gui_rtext *d)
{
    if (!d)
        return;
    if (d->lay_fn)                              /* (a view showing it shows it no more) */
        d->lay_fn(d->lay_ctx, -1, 0, 0);
    if (d->pending)
        step_drop(d->pending);
    gui_undo_free(d->undo);                     /* (first: its steps hold formats) */
    contents_free(d);
    free(d);
}

int rt_install(struct gui_rtext *d, char *text, unsigned long n, const struct rt_span *spans, int nspans,
               struct rt_pf **paras, long npara)
{
    struct rt_run *runs = malloc((size_t)nspans * sizeof *runs);
    long *ps = malloc((size_t)npara * sizeof *ps), np = 1;
    const char *q = text, *e = text + n;
    unsigned long at = 0;
    int i;
    long k;
    if (!runs || !ps) {
        free(runs), free(ps);
        return -1;
    }
    ps[0] = 0;                                  /* (the index: each '\n''s next byte) */
    while (q < e && np < npara && (q = memchr(q, '\n', (size_t)(e - q))) != NULL)
        ps[np++] = (long)(++q - text);
    for (i = 0; i < d->nruns; i++)
        rt_cf_put(d, d->runs[i].f);
    for (k = 0; k < d->npara; k++)
        rt_pf_put(d, d->paras[k]);
    free(d->runs), free(d->paras);
    for (i = 0; i < nspans; i++) {
        runs[i].at = at, runs[i].f = spans[i].f;
        at += spans[i].len;
    }
    d->runs = runs, d->nruns = d->rroom = nspans, d->rfrom = nspans, d->rshift = 0;
    d->paras = paras, d->npara = d->proom = npara;
    free(d->pst);
    d->pst = ps, d->from = npara, d->shift = 0;
    pt_free(&d->t);
    pt_init(&d->t, text, n);
    return 0;
}

void rt_take(struct gui_rtext *d, struct gui_rtext *from)
{
    long gone = d->npara;
    if (d->pending)
        step_drop(d->pending);
    d->pending = NULL, d->group = 0;
    if (d->undo)
        gui_undo_clear(d->undo);
    contents_free(d);
    d->t = from->t;
    d->runs = from->runs, d->nruns = from->nruns, d->rroom = from->rroom, d->rfrom = from->rfrom, d->rshift = from->rshift;
    d->paras = from->paras, d->npara = from->npara, d->proom = from->proom;
    d->cfs = from->cfs, d->ncf = from->ncf, d->cfroom = from->cfroom;
    d->pfs = from->pfs, d->npf = from->npf, d->pfroom = from->pfroom;
    d->base = from->base, d->have_base = from->have_base, d->lines = from->lines;
    d->pst = from->pst, d->from = from->from, d->shift = from->shift;
    free(from);
    d->state = ++d->serial;
    told(d, 0, gone, d->npara);
}

struct gui_rtext *gui_rtext_new(void)
{
    struct gui_rtext *d = rt_new();
    if (d && !(d->undo = gui_undo_new(1024u * 1024))) {
        rt_free(d);
        return NULL;
    }
    return d;
}

void gui_rtext_free(struct gui_rtext *d) { rt_free(d); }

long gui_rtext_length(struct gui_rtext *d) { return d ? (long)tlen(d) : 0; }

long gui_rtext_read(struct gui_rtext *d, long at, char *out, long n)
{
    if (!d || !out || at < 0 || n <= 0)
        return 0;
    return (long)pt_read(&d->t, (size_t)at, out, (size_t)n);
}

char *gui_rtext_text(struct gui_rtext *d, long from, long to)
{
    char *s;
    if (!d || from < 0 || from > to || (unsigned long)to > tlen(d) || !(s = malloc((size_t)(to - from) + 1)))
        return NULL;
    pt_read(&d->t, (size_t)from, s, (size_t)(to - from));
    s[to - from] = 0;
    return s;
}

long gui_rtext_paras(struct gui_rtext *d) { return d ? d->npara : 0; }

long gui_rtext_para_start(struct gui_rtext *d, long para)
{
    if (!d || para < 0)
        return 0;
    return para >= d->npara ? (long)tlen(d) : para_start(d, para);
}

long gui_rtext_para_of(struct gui_rtext *d, long at)
{
    if (!d || at < 0)
        return 0;
    return para_of(d, (unsigned long)at > tlen(d) ? tlen(d) : (unsigned long)at);
}

/* ---- formats given and read */
static int colour_ok(unsigned c, int none_ok)
{
    return (none_ok && c == GFX_NONE) || (c & 0xFF000000u) == 0
           || ((c & 0xFF000000u) == 0xFD000000u && (c & 0xFFFFFFu) < GLOS_ROLES);
}

static int fmt_ok(const struct gui_rformat *f)
{
    if (f->size < sizeof *f || (f->set & ~(RF_FIELDS | RT_CF_FLAGS)) || (f->set & GUI_RF_LINK))
        return 0;
    if ((f->set & GUI_RF_FAMILY) && f->family != GUI_FAMILY_SANS && f->family != GUI_FAMILY_SERIF
        && f->family != GUI_FAMILY_MONO)
        return 0;
    if ((f->set & GUI_RF_SIZE) && (f->px < GUI_FONT_PX_MIN || f->px > GUI_FONT_PX_MAX))
        return 0;
    if (((f->set & GUI_RF_RGB) && !colour_ok(f->rgb, 0)) || ((f->set & GUI_RF_BACK) && !colour_ok(f->back, 1)))
        return 0;
    return (f->set & f->flags & (GUI_RF_RAISED | GUI_RF_LOWERED)) != (GUI_RF_RAISED | GUI_RF_LOWERED);
}

static void fmt_apply(struct rt_cval *v, const struct gui_rformat *f)
{
    unsigned fl = f->set & RT_CF_FLAGS;
    if (f->set & GUI_RF_FAMILY)
        v->family = f->family;
    if (f->set & GUI_RF_SIZE)
        v->px = f->px;
    if (f->set & GUI_RF_RGB)
        v->rgb = f->rgb;
    if (f->set & GUI_RF_BACK)
        v->back = f->back;
    v->flags = (v->flags & ~fl) | (f->flags & fl);
    if (f->set & f->flags & GUI_RF_RAISED)
        v->flags &= ~GUI_RF_LOWERED;
    if (f->set & f->flags & GUI_RF_LOWERED)
        v->flags &= ~GUI_RF_RAISED;
}

static void fmt_out(struct gui_rformat *out, const struct rt_cval *v)
{
    out->size = sizeof *out, out->set = RF_FIELDS | RT_CF_FLAGS;
    out->family = v->family, out->px = v->px, out->flags = v->flags, out->rgb = v->rgb, out->back = v->back;
    out->link = NULL;
}

static unsigned fmt_diff(const struct rt_cval *a, const struct rt_cval *b)
{
    unsigned m = (a->flags ^ b->flags) & RT_CF_FLAGS;
    if (a->family != b->family)
        m |= GUI_RF_FAMILY;
    if (a->px != b->px)
        m |= GUI_RF_SIZE;
    if (a->rgb != b->rgb)
        m |= GUI_RF_RGB;
    if (a->back != b->back)
        m |= GUI_RF_BACK;
    return m;
}

/* What is typed at `at`: the character before's format, or at a paragraph's start the one after's; no picture. */
static void typing_value(struct gui_rtext *d, unsigned long at, struct rt_cval *v)
{
    *v = (at > 0 && pt_byte(&d->t, at - 1) != '\n' ? cf_at(d, at - 1) : cf_at(d, at))->v;
    v->pic = NULL;
}

static int para_ok(const struct gui_rpara *p)
{
    int i;
    if (p->size < sizeof *p || (p->set & ~RP_ALL))
        return 0;
    if ((p->set & GUI_RP_KIND) && (p->kind < GUI_RB_PARA || p->kind > GUI_RB_CODE || p->kind == GUI_RB_BULLET
                                   || p->kind == GUI_RB_NUMBER))
        return 0;
    if (((p->set & GUI_RP_LIST) && (p->list < GUI_RL_NONE || p->list > GUI_RL_UROMAN))
        || ((p->set & GUI_RP_DEPTH) && (p->depth < 0 || p->depth > 8))
        || ((p->set & GUI_RP_START) && (p->start < 0 || p->start > START_MAX))
        || ((p->set & GUI_RP_ALIGN) && (p->align < GUI_RA_LEFT || p->align > GUI_RA_JUSTIFY))
        || ((p->set & GUI_RP_LEFT) && (p->left < 0 || p->left > GUI_RLEN_MAX))
        || ((p->set & GUI_RP_RIGHT) && (p->right < 0 || p->right > GUI_RLEN_MAX))
        || ((p->set & GUI_RP_FIRST) && (p->first < -GUI_RLEN_MAX || p->first > GUI_RLEN_MAX))
        || ((p->set & GUI_RP_BEFORE) && (p->before < 0 || p->before > GUI_RLEN_MAX))
        || ((p->set & GUI_RP_AFTER) && (p->after < 0 || p->after > GUI_RLEN_MAX))
        || ((p->set & GUI_RP_LINE) && (p->line < 50 || p->line > 500))
        || ((p->set & GUI_RP_TABS) && (p->ntabs < 0 || p->ntabs > GUI_RTABS)))
        return 0;
    for (i = 0; (p->set & GUI_RP_TABS) && i < p->ntabs; i++)
        if (p->tabs[i] < 1 || p->tabs[i] > GUI_RLEN_MAX || (i && p->tabs[i] <= p->tabs[i - 1]))
            return 0;
    return 1;
}

static void para_apply(struct rt_pval *v, const struct gui_rpara *p)
{
    int i;
    if (p->set & GUI_RP_KIND)
        v->kind = (signed char)p->kind;
    if (p->set & GUI_RP_LIST)
        v->list = (signed char)p->list;
    if (p->set & GUI_RP_DEPTH)
        v->depth = (signed char)p->depth;
    if (p->set & GUI_RP_START)
        v->start = (short)p->start;
    if (p->set & GUI_RP_ALIGN)
        v->align = (signed char)p->align;
    if (p->set & GUI_RP_LEFT)
        v->left = (short)p->left;
    if (p->set & GUI_RP_RIGHT)
        v->right = (short)p->right;
    if (p->set & GUI_RP_FIRST)
        v->first = (short)p->first;
    if (p->set & GUI_RP_BEFORE)
        v->before = (short)p->before;
    if (p->set & GUI_RP_AFTER)
        v->after = (short)p->after;
    if (p->set & GUI_RP_LINE)
        v->line = (short)p->line;
    if (p->set & GUI_RP_TABS) {
        v->ntabs = (short)p->ntabs;
        for (i = 0; i < GUI_RTABS; i++)
            v->tabs[i] = (short)(i < p->ntabs ? p->tabs[i] : 0);
    }
    if (v->first < -v->left)                    /* (the first line held to the left edge) */
        v->first = (short)-v->left;
}

static void para_out(struct gui_rpara *out, const struct rt_pval *v)
{
    int i;
    out->size = sizeof *out, out->set = RP_ALL;
    out->kind = v->kind, out->list = v->list, out->depth = v->depth, out->start = v->start, out->align = v->align;
    out->left = v->left, out->right = v->right, out->first = v->first, out->before = v->before, out->after = v->after;
    out->line = v->line, out->ntabs = v->ntabs;
    for (i = 0; i < GUI_RTABS; i++)
        out->tabs[i] = i < v->ntabs ? v->tabs[i] : 0;
}

static unsigned para_diff(const struct rt_pval *a, const struct rt_pval *b)
{
    unsigned m = 0;
    int i;
    m |= a->kind != b->kind ? GUI_RP_KIND : 0, m |= a->list != b->list ? GUI_RP_LIST : 0;
    m |= a->depth != b->depth ? GUI_RP_DEPTH : 0, m |= a->start != b->start ? GUI_RP_START : 0;
    m |= a->align != b->align ? GUI_RP_ALIGN : 0, m |= a->left != b->left ? GUI_RP_LEFT : 0;
    m |= a->right != b->right ? GUI_RP_RIGHT : 0, m |= a->first != b->first ? GUI_RP_FIRST : 0;
    m |= a->before != b->before ? GUI_RP_BEFORE : 0, m |= a->after != b->after ? GUI_RP_AFTER : 0;
    m |= a->line != b->line ? GUI_RP_LINE : 0;
    if (a->ntabs != b->ntabs)
        m |= GUI_RP_TABS;
    for (i = 0; i < a->ntabs && !(m & GUI_RP_TABS); i++)
        if (a->tabs[i] != b->tabs[i])
            m |= GUI_RP_TABS;
    return m;
}

/* The paragraphs [from, to) touches: from == to, the one it is in; `to` at a paragraph's start, not that one. */
static void paras_of(struct gui_rtext *d, long from, long to, long *a, long *b)
{
    *a = para_of(d, (unsigned long)from), *b = para_of(d, (unsigned long)to);
    if (to > from && *b > *a && para_start(d, *b) == to)
        (*b)--;
}

/* ---- changes */
/* A splice putting text in at `at` in a format (cf: a reference, the change's), the paragraphs it makes in the
   format of the one it is in. */
static int put_text(struct gui_rtext *d, unsigned long at, const char *text, unsigned long n, struct rt_cf *cf,
                    unsigned key, const char *name)
{
    struct rt_op o;
    struct rt_pf *f;
    unsigned before = d->state;
    long i;
    memset(&o, 0, sizeof o);
    o.kind = OP_SPLICE, o.ins = 1, o.key = key, o.at = at, o.n = n, o.para = para_of(d, at);
    o.np = count_ends(text, n) + 1;
    f = d->paras[o.para];
    if (!(o.runs.s = malloc(sizeof *o.runs.s))) {
        rt_cf_put(d, cf);
        return -1;
    }
    o.runs.n = 1, o.runs.s[0].len = n, o.runs.s[0].f = cf;
    if (!(o.text = malloc(n)) || !(o.pres = malloc((size_t)o.np * sizeof *o.pres))) {
        op_free(d, &o);
        return -1;
    }
    memcpy(o.text, text, n);
    for (i = 0; i < o.np; i++)
        o.pres[i] = f, f->refs++;
    o.abs = f, f->refs++;
    if (prim_put(d, &o)) {
        op_free(d, &o);
        return -1;
    }
    record(d, &o, name, before);
    return 0;
}

int gui_rtext_insert(struct gui_rtext *d, long at, const char *text, long n, const struct gui_rformat *f)
{
    struct rt_cval v;
    struct rt_cf *cf;
    if (!d || !text)
        return -1;
    if (n < 0)
        n = (long)strlen(text);
    if (!range_ok(d, at, at) || !rt_utf8_ok((const unsigned char *)text, (unsigned long)n) || (f && !fmt_ok(f)))
        return -1;
    if (!n)
        return 0;
    typing_value(d, (unsigned long)at, &v);
    if (f)
        fmt_apply(&v, f);
    if (!(cf = rt_cf_get(d, &v)))
        return -1;
    return put_text(d, (unsigned long)at, text, (unsigned long)n, cf,
                    one_char(text, (unsigned long)n) ? KEY_TYPE : 0, GUI_T("Typing"));
}

int gui_rtext_delete(struct gui_rtext *d, long from, long to)
{
    struct rt_op o;
    unsigned before;
    long a, b, i;
    if (!d || !range_ok(d, from, to))
        return -1;
    if (from == to)
        return 0;
    before = d->state;
    memset(&o, 0, sizeof o);
    o.kind = OP_SPLICE, o.ins = 0, o.at = (unsigned long)from, o.n = (unsigned long)(to - from);
    a = para_of(d, o.at), b = para_of(d, (unsigned long)to);
    o.para = a, o.np = b - a + 1;
    if (runs_get(d, o.at, (unsigned long)to, &o.runs) || !(o.text = malloc(o.n))
        || !(o.pres = malloc((size_t)o.np * sizeof *o.pres))) {
        op_free(d, &o);
        return -1;
    }
    pt_read(&d->t, o.at, o.text, o.n);
    for (i = 0; i < o.np; i++)
        o.pres[i] = d->paras[a + i], o.pres[i]->refs++;
    o.abs = d->paras[from == para_start(d, a) ? b : a], o.abs->refs++;
    o.key = one_char(o.text, o.n) ? KEY_DEL : 0;
    if (prim_take(d, &o)) {
        op_free(d, &o);
        return -1;
    }
    record(d, &o, GUI_T("Delete"), before);
    return 0;
}

/* A runs operation: [from, from + len)'s formats made `l`'s (taken), unless they are already. */
static int set_runs(struct gui_rtext *d, unsigned long from, unsigned long len, struct rt_list *l, const char *name)
{
    struct rt_op o;
    unsigned before = d->state;
    memset(&o, 0, sizeof o);
    o.kind = OP_RUNS, o.at = from, o.n = len, o.runs2 = *l;
    if (runs_get(d, from, from + len, &o.runs)) {
        op_free(d, &o);
        return -1;
    }
    if (lists_same(&o.runs, &o.runs2)) {
        op_free(d, &o);
        return 0;
    }
    if (prim_runs(d, from, len, &o.runs2)) {
        op_free(d, &o);
        return -1;
    }
    record(d, &o, name, before);
    return 0;
}

int gui_rtext_format(struct gui_rtext *d, long from, long to, const struct gui_rformat *f)
{
    struct rt_list old, l;
    unsigned long end;
    int i;
    if (!d || !f || !fmt_ok(f) || !range_ok(d, from, to))
        return -1;
    end = (unsigned long)to == tlen(d) ? tlen(d) + 1 : (unsigned long)to;
    if ((unsigned long)from == end)
        return 0;
    if (runs_get(d, (unsigned long)from, end, &old))
        return -1;
    l.n = 0;
    if (!(l.s = malloc((size_t)old.n * sizeof *l.s))) {
        list_free(d, &old);
        return -1;
    }
    for (i = 0; i < old.n; i++) {
        struct rt_cval v = old.s[i].f->v;
        struct rt_cf *nf;
        fmt_apply(&v, f);
        if (!(nf = rt_cf_get(d, &v))) {
            list_free(d, &old), list_free(d, &l);
            return -1;
        }
        if (l.n && l.s[l.n - 1].f == nf) {
            l.s[l.n - 1].len += old.s[i].len;
            rt_cf_put(d, nf);
        } else
            l.s[l.n].len = old.s[i].len, l.s[l.n++].f = nf;
    }
    list_free(d, &old);
    return set_runs(d, (unsigned long)from, end - (unsigned long)from, &l, GUI_T("Format"));
}

static int only_ends(struct gui_rtext *d, unsigned long from, unsigned long to)     /* [from, to) all '\n's */
{
    char buf[64];
    while (from < to) {
        size_t k = to - from > sizeof buf ? sizeof buf : to - from, i;
        pt_read(&d->t, from, buf, k);
        for (i = 0; i < k; i++)
            if (buf[i] != '\n')
                return 0;
        from += k;
    }
    return 1;
}

int gui_rtext_get_format(struct gui_rtext *d, long from, long to, struct gui_rformat *out, unsigned *mixed)
{
    struct rt_cval first = rt_default_cval;
    unsigned m = 0;
    int i, pass, found = 0;
    if (!d || !out || out->size < sizeof *out || !range_ok(d, from, to))
        return -1;
    if (from == to)
        typing_value(d, (unsigned long)from, &first);
    for (pass = 0; from < to && pass < 2 && !found; pass++)    /* (the characters but '\n's; else the '\n's) */
        for (i = rt_run_index(d, (unsigned long)from); i < d->nruns && rt_run_at(d, i) < (unsigned long)to; i++) {
            unsigned long s = rt_run_at(d, i) > (unsigned long)from ? rt_run_at(d, i) : (unsigned long)from;
            unsigned long e = run_end(d, i) < (unsigned long)to ? run_end(d, i) : (unsigned long)to;
            if (!pass && only_ends(d, s, e))
                continue;
            if (!found)
                first = d->runs[i].f->v, found = 1;
            else
                m |= fmt_diff(&first, &d->runs[i].f->v);
        }
    fmt_out(out, &first);
    if (mixed)
        *mixed = m;
    return 0;
}

int gui_rtext_para(struct gui_rtext *d, long from, long to, const struct gui_rpara *p)
{
    struct rt_op o;
    unsigned before;
    long a, b, i;
    int same = 1;
    if (!d || !p || !para_ok(p) || !range_ok(d, from, to))
        return -1;
    before = d->state;
    paras_of(d, from, to, &a, &b);
    memset(&o, 0, sizeof o);
    o.kind = OP_PARAS, o.para = a, o.np = b - a + 1;
    if (!(o.pres = calloc((size_t)o.np, sizeof *o.pres)) || !(o.pnew = calloc((size_t)o.np, sizeof *o.pnew))) {
        op_free(d, &o);
        return -1;
    }
    for (i = 0; i < o.np; i++) {
        struct rt_pval v = d->paras[a + i]->v;
        o.pres[i] = d->paras[a + i], o.pres[i]->refs++;
        para_apply(&v, p);
        if (!(o.pnew[i] = rt_pf_get(d, &v))) {
            op_free(d, &o);
            return -1;
        }
        same &= o.pnew[i] == o.pres[i];
    }
    if (same) {
        op_free(d, &o);
        return 0;
    }
    prim_paras(d, o.para, o.np, o.pnew);
    record(d, &o, GUI_T("Paragraph"), before);
    return 0;
}

int gui_rtext_get_para(struct gui_rtext *d, long from, long to, struct gui_rpara *out, unsigned *mixed)
{
    unsigned m = 0;
    long a, b, i;
    if (!d || !out || out->size < sizeof *out || !range_ok(d, from, to))
        return -1;
    paras_of(d, from, to, &a, &b);
    for (i = a + 1; i <= b; i++)
        m |= para_diff(&d->paras[a]->v, &d->paras[i]->v);
    para_out(out, &d->paras[a]->v);
    if (mixed)
        *mixed = m;
    return 0;
}

long gui_rtext_run(struct gui_rtext *d, long at, long *end, struct gui_rformat *out)
{
    unsigned long e, len;
    int i;
    if (!d || at < 0 || (unsigned long)at > (len = tlen(d)) || (out && out->size < sizeof *out))
        return -1;
    i = rt_run_index(d, (unsigned long)at);
    if (out)
        fmt_out(out, &d->runs[i].f->v);
    if ((unsigned long)at == len) {
        if (end)
            *end = at;
        return at;
    }
    e = run_end(d, i);
    if (end)
        *end = (long)(e > len ? len : e);
    return (long)rt_run_at(d, i);
}

/* ---- pictures */
static const char OBJ[] = "\xEF\xBF\xBC";      /* U+FFFC */

static struct rt_pic *pic_at(struct gui_rtext *d, long at)
{
    char b[3];
    if (!d || at < 0 || (unsigned long)at + 3 > tlen(d) || pt_read(&d->t, (size_t)at, b, 3) != 3 || memcmp(b, OBJ, 3))
        return NULL;
    return cf_at(d, (unsigned long)at)->v.pic;
}

int gui_rtext_picture(struct gui_rtext *d, long at, const struct gui_rpic *p)
{
    struct rt_pic *pic;
    struct rt_cval v;
    struct rt_cf *cf;
    const char *t;
    int k = 0;
    if (!d || !p || p->size < sizeof *p || !p->type || !p->data || !p->len || !range_ok(d, at, at)
        || p->w < 1 || p->w > PIC_MAX || p->h < 1 || p->h > PIC_MAX || p->show_w < 0 || p->show_w > PIC_MAX
        || p->show_h < 0 || p->show_h > PIC_MAX)
        return -1;
    for (t = p->type; *t; t++)
        if (++k > 15 || !((*t >= 'a' && *t <= 'z') || (*t >= '0' && *t <= '9')))
            return -1;
    if (!k || !(pic = rt_pic_new()))
        return -1;
    memcpy(pic->type, p->type, (size_t)k + 1);
    pic->w = p->w, pic->h = p->h;
    pic->show_w = p->show_w ? p->show_w : p->w, pic->show_h = p->show_h ? p->show_h : p->h;
    if (!(pic->data = rt_blob_new(p->data, p->len))
        || (p->px && !(pic->px = rt_blob_new(p->px, (unsigned long)p->w * (unsigned long)p->h * 4)))) {
        rt_pic_unref(pic);
        return -1;
    }
    typing_value(d, (unsigned long)at, &v);
    v.pic = pic;
    cf = rt_cf_get(d, &v);
    rt_pic_unref(pic);                          /* (the format holds it) */
    if (!cf)
        return -1;
    return put_text(d, (unsigned long)at, OBJ, 3, cf, 0, GUI_T("Picture"));
}

int gui_rtext_get_picture(struct gui_rtext *d, long at, struct gui_rpic *out)
{
    struct rt_pic *p;
    if (!out || out->size < sizeof *out)
        return -1;
    if (!(p = pic_at(d, at)))
        return 0;
    out->size = sizeof *out, out->type = p->type, out->data = p->data->b, out->len = p->data->len;
    out->w = p->w, out->h = p->h, out->show_w = p->show_w, out->show_h = p->show_h;
    out->px = p->px ? (const unsigned *)p->px->b : NULL;
    return 1;
}

int gui_rtext_picture_size(struct gui_rtext *d, long at, int show_w, int show_h)
{
    struct rt_pic *p = pic_at(d, at), *q;
    struct rt_cval v;
    struct rt_list l;
    if (!p || show_w < 1 || show_w > PIC_MAX || show_h < 1 || show_h > PIC_MAX)
        return -1;
    if (show_w == p->show_w && show_h == p->show_h)
        return 0;
    if (!(q = rt_pic_new()) || (p->extra && !(q->extra = strdup(p->extra)))) {
        rt_pic_unref(q);
        return -1;
    }
    memcpy(q->type, p->type, sizeof q->type);
    q->data = p->data, q->data->refs++;
    if ((q->px = p->px) != NULL)
        q->px->refs++;
    q->w = p->w, q->h = p->h, q->show_w = show_w, q->show_h = show_h;
    v = cf_at(d, (unsigned long)at)->v;
    v.pic = q;
    l.n = 1;
    if (!(l.s = malloc(sizeof *l.s)) || !(l.s[0].f = rt_cf_get(d, &v))) {
        free(l.s);
        rt_pic_unref(q);
        return -1;
    }
    rt_pic_unref(q);
    l.s[0].len = 3;
    return set_runs(d, (unsigned long)at, 3, &l, GUI_T("Picture Size"));
}

/* ---- documents to and from documents */
struct gui_rtext *gui_rtext_copy(struct gui_rtext *d, long from, long to)
{
    struct gui_rtext *c;
    struct rt_list l = { 0, NULL }, m = { 0, NULL };
    struct rt_op o;
    struct rt_cval v;
    long a, i;
    if (!d || !range_ok(d, from, to) || !(c = gui_rtext_new()))
        return NULL;
    memset(&o, 0, sizeof o);
    o.kind = OP_SPLICE, o.ins = 1, o.at = 0, o.n = (unsigned long)(to - from), o.para = 0;
    a = para_of(d, (unsigned long)from), o.np = para_of(d, (unsigned long)to) - a + 1;
    if (runs_get(d, (unsigned long)from, (unsigned long)to, &l) || list_copy(c, &l, &o.runs)
        || !(o.text = malloc(o.n + 1)) || !(o.pres = calloc((size_t)o.np, sizeof *o.pres)))
        goto fail;
    pt_read(&d->t, (size_t)from, o.text, o.n);
    for (i = 0; i < o.np; i++)
        if (!(o.pres[i] = rt_pf_get(c, &d->paras[a + i]->v)))
            goto fail;
    o.abs = c->paras[0], o.abs->refs++;
    if (o.n ? prim_put(c, &o) : (prim_paras(c, 0, 1, o.pres), 0))
        goto fail;
    v = cf_at(d, (unsigned long)to)->v;         /* (its end: the format after it) */
    v.pic = NULL;
    if (!(m.s = malloc(sizeof *m.s)) || !(m.s[0].f = rt_cf_get(c, &v)))
        goto fail;
    m.n = 1, m.s[0].len = 1;
    if (prim_runs(c, o.n, 1, &m))
        goto fail;
    list_free(c, &m), op_free(c, &o), list_free(d, &l);
    c->changes = 0;
    return c;
fail:
    list_free(c, &m), op_free(c, &o), list_free(d, &l);
    rt_free(c);
    return NULL;
}

int gui_rtext_paste(struct gui_rtext *d, long at, struct gui_rtext *src)
{
    struct rt_list l = { 0, NULL };
    struct rt_op o;
    struct rt_pf *f;
    unsigned before;
    long i, start;
    if (!d || !src || !range_ok(d, at, at))
        return -1;
    if (!tlen(src))
        return 0;
    before = d->state;
    memset(&o, 0, sizeof o);
    o.kind = OP_SPLICE, o.ins = 1, o.at = (unsigned long)at, o.n = tlen(src), o.para = para_of(d, (unsigned long)at);
    o.np = src->npara;
    f = d->paras[o.para], start = para_start(d, o.para);
    if (runs_get(src, 0, o.n, &l) || list_copy(d, &l, &o.runs) || !(o.text = malloc(o.n))
        || !(o.pres = calloc((size_t)o.np, sizeof *o.pres)))
        goto fail;
    pt_read(&src->t, 0, o.text, o.n);
    for (i = 0; i < o.np; i++)
        if (i == o.np - 1 || (i == 0 && at != start))   /* (the first joins the paragraph's head, the last its tail) */
            o.pres[i] = f, f->refs++;
        else if (!(o.pres[i] = rt_pf_get(d, &src->paras[i]->v)))
            goto fail;
    o.abs = f, f->refs++;
    if (prim_put(d, &o))
        goto fail;
    list_free(src, &l);
    record(d, &o, GUI_T("Paste"), before);
    return 0;
fail:
    list_free(src, &l), op_free(d, &o);
    return -1;
}

/* ---- undo, and what is told */
struct gui_undo *gui_rtext_undo(struct gui_rtext *d) { return d ? d->undo : NULL; }

void gui_rtext_begin(struct gui_rtext *d, const char *name)
{
    if (!d || d->group++)
        return;
    snprintf(d->gname, sizeof d->gname, "%s", name ? name : "");
    d->gbefore = d->state;
    d->pending = NULL;
}

void gui_rtext_end(struct gui_rtext *d)
{
    struct rt_step *s;
    unsigned key, bytes = 0;
    int i;
    if (!d || d->group <= 0 || --d->group || !(s = d->pending))
        return;
    d->pending = NULL;
    for (i = 0; i < s->n; i++)
        bytes += op_bytes(&s->ops[i]);
    key = s->ops[s->n - 1].key == KEY_TYPE ? KEY_TYPE : 0;     /* (typing on after it goes into it) */
    if (!d->undo) {
        step_drop(s);
        return;
    }
    gui_undo_push(d->undo, d->gname, step_undo, step_redo, s, bytes, step_drop, key ? rtext_merge : NULL, key);
}

unsigned gui_rtext_changes(struct gui_rtext *d) { return d ? d->changes : 0; }

unsigned gui_rtext_state(struct gui_rtext *d) { return d ? d->state : 0; }

void gui_rtext_watch(struct gui_rtext *d, void (*fn)(void *ctx, long para, long gone, long made), void *ctx)
{
    if (d)
        d->watch = fn, d->watch_ctx = ctx;
}
