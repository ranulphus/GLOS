/* The rich-text view's layout (the parity plan's step R3: rich.c's split; richint.h says how it is kept): the blocks'
 * records, their tops made again lazily, and a gui_rdoc's blocks wrapped into lines of pieces (what rich.c's layout()
 * did for the whole document at every change: now a block at a time, a table's rows together).
 *
 * A line is measured as it is filled by adding each character's advance to what was measured before it (the text's
 * width is the sum of its characters' advances: gfx_text_width's), where rich.c measured the line's text from its
 * start again at each character: the same breaks, a line's work its length and not its square. */
#include <stdlib.h>
#include <string.h>

#include "richint.h"

/* ---- the records */
static void block_free(struct rl_block *b)
{
    free(b->l), free(b->p);
    memset(b, 0, sizeof *b);
}

void rl_free(struct rlay *L)
{
    int i;
    for (i = 0; i < L->n; i++)
        block_free(&L->b[i]);
    free(L->b);
    memset(L, 0, sizeof *L);
}

static int room_for(struct rlay *L, int n)
{
    if (n > L->room) {
        int room = n + n / 2 + 16;
        struct rl_block *b = realloc(L->b, (size_t)room * sizeof *b);
        if (!b)
            return -1;
        L->b = b, L->room = room;
    }
    return 0;
}

void rl_mark(struct rlay *L, int i)
{
    if (i < 0 || i >= L->n)
        return;
    L->b[i].todo = 1;
    if (L->lo >= L->hi)
        L->lo = i, L->hi = i + 1;
    else if (i < L->lo)
        L->lo = i;
    else if (i >= L->hi)
        L->hi = i + 1;
}

void rl_moved(struct rlay *L, int i)
{
    if (L->yvalid > i + 1)
        L->yvalid = i + 1;
}

int rl_resize(struct rlay *L, int n)
{
    int i;
    if (n < L->n) {
        for (i = n; i < L->n; i++)
            block_free(&L->b[i]);
        L->n = n;
        if (L->hi > n)
            L->hi = n;
        if (L->yvalid > n)
            L->yvalid = n;
        return 0;
    }
    if (room_for(L, n))
        return -1;
    memset(&L->b[L->n], 0, (size_t)(n - L->n) * sizeof *L->b);
    for (i = L->n, L->n = n; i < n; i++)
        rl_mark(L, i);
    return 0;
}

void rl_splice(struct rlay *L, int at, int gone, int made)
{
    int keep = gone < made ? gone : made, i;
    if (at < 0 || at > L->n || gone < 0 || made < 0 || at + gone > L->n)
        return;
    for (i = 0; i < keep; i++)
        rl_mark(L, at + i);
    if (made != gone) {
        if (made > gone && room_for(L, L->n + made - gone)) {
            for (i = 0; i < L->n; i++)          /* (no room: what there is laid out again, the count as it was) */
                rl_mark(L, i);
            return;
        }
        for (i = at + keep; i < at + gone; i++)
            block_free(&L->b[i]);
        memmove(&L->b[at + made], &L->b[at + gone], (size_t)(L->n - at - gone) * sizeof *L->b);
        if (made > gone)
            memset(&L->b[at + gone], 0, (size_t)(made - gone) * sizeof *L->b);
        L->n += made - gone;
        if (L->lo < L->hi) {                    /* (the marks after it moved with their blocks) */
            if (L->lo >= at + gone)
                L->lo += made - gone;
            if (L->hi >= at + gone)
                L->hi += made - gone;
            if (L->hi > L->n)
                L->hi = L->n;
        }
        for (i = at + keep; i < at + made; i++)
            rl_mark(L, i);
        if (L->yvalid > at)                     /* (the tops from it on: summed again) */
            L->yvalid = at;
    }
}

void rl_drop_front(struct rlay *L, int n)
{
    int i;
    n = n > L->n ? L->n : n;
    if (n <= 0)
        return;
    for (i = 0; i < n; i++)
        block_free(&L->b[i]);
    memmove(L->b, L->b + n, (size_t)(L->n - n) * sizeof *L->b);
    L->n -= n;
    L->lo = L->lo > n ? L->lo - n : 0, L->hi = L->hi > n ? L->hi - n : 0;
    L->yvalid = 0;
}

int rl_top(struct rlay *L, int i)
{
    if (i > L->n)
        i = L->n;
    if (L->yvalid <= 0) {
        if (!L->n)
            return RL_MARGIN;
        L->b[0].y = RL_MARGIN;
        L->yvalid = 1;
    }
    if (i == L->n)
        return i ? rl_top(L, i - 1) + L->b[i - 1].h : RL_MARGIN;
    while (L->yvalid <= i) {
        L->b[L->yvalid].y = L->b[L->yvalid - 1].y + L->b[L->yvalid - 1].h;
        L->yvalid++;
    }
    return L->b[i].y;
}

int rl_total(struct rlay *L) { return rl_top(L, L->n) + RL_MARGIN; }

int rl_next(const struct rlay *L, int i)
{
    for (i++; i < L->n && !L->b[i].nl; i++)
        ;
    return i;
}

int rl_prev(const struct rlay *L, int i)
{
    for (i--; i >= 0 && !L->b[i].nl; i--)
        ;
    return i;
}

int rl_block_at(struct rlay *L, int y)
{
    int lo = 0, hi = L->n;                      /* (the first block whose top is below y: halved) */
    if (!L->n)
        return -1;
    rl_top(L, L->n - 1);
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (L->b[mid].y <= y)
            lo = mid + 1;
        else
            hi = mid;
    }
    lo--;
    while (lo >= 0 && !L->b[lo].nl)
        lo--;
    return lo;
}

void rl_clear(struct rl_block *b) { b->nl = b->np = 0; }

struct rl_line *rl_add_line(struct rl_block *b, int y)
{
    if (b->nl == b->lroom) {
        int room = b->lroom * 2 + 4;
        struct rl_line *l = realloc(b->l, (size_t)room * sizeof *l);
        if (!l)
            return NULL;
        b->l = l, b->lroom = room;
    }
    memset(&b->l[b->nl], 0, sizeof b->l[0]);
    b->l[b->nl].y = y, b->l[b->nl].first = b->np;
    return &b->l[b->nl++];
}

struct rl_piece *rl_add_piece(struct rl_block *b)
{
    if (b->np == b->proom) {
        int room = b->proom * 2 + 8;
        struct rl_piece *p = realloc(b->p, (size_t)room * sizeof *p);
        if (!p)
            return NULL;
        b->p = p, b->proom = room;
    }
    memset(&b->p[b->np], 0, sizeof b->p[0]);
    return &b->p[b->np++];
}

unsigned rl_line_look(const struct rl_block *b, int li, unsigned h)
{
    const struct rl_line *ln = &b->l[li];
    int k;
    h = gui_look(h, (unsigned)ln->h), h = gui_look(h, (unsigned)ln->x0), h = gui_look(h, (unsigned)ln->x1);
    h = gui_look(h, (unsigned)ln->mark), h = gui_look(h, (unsigned)ln->mark_x), h = gui_look(h, (unsigned)ln->cell_box);
    h = gui_look(h, (unsigned)ln->base), h = gui_look(h, (unsigned)ln->n);
    h = gui_look(h, (li == 0) | (li + 1 == b->nl) << 1);       /* (a code block's shading, a heading's rule, a
                                                   picture's frame: by its first and last lines) */
    for (k = ln->first; k < ln->first + ln->n; k++) {
        const struct rl_piece *p = &b->p[k];
        h = gui_look(h, p->kind), h = gui_look(h, (unsigned)p->x), h = gui_look(h, (unsigned)p->w);
        h = gui_look(h, (unsigned)p->len), h = gui_look(h, (unsigned)p->run);
    }
    return h;
}

/* ---- a gui_rdoc's blocks */
static int hidden(const struct gui_rdoc *d, int i)     /* inside a closed block */
{
    for (i = d->b[i].parent; i >= 0; i = d->b[i].parent)
        if (!d->b[i].open)
            return 1;
    return 0;
}

const struct gfx_font *rv_font_of(int kind, unsigned style)
{
    if (style & GUI_RS_CODE || kind == GUI_RB_CODE)
        return gui_mono;
    if (kind == GUI_RB_HEAD1 || kind == GUI_RB_HEAD2) {
        const struct gfx_font *f = gui_font_get(GUI_FONT_BOLD, 2);
        return f ? f : gui_bold;
    }
    if (kind == GUI_RB_HEAD3 || style & GUI_RS_BOLD)
        return gui_bold;
    return gui_font;
}

/* The runs of block bi from run r0 up to (not with) run r1, wrapped into x0 .. x1 from y (from its top): the lines'
   height. */
static int flow(struct rview *v, int bi, int r0, int r1, int x0, int x1, int y, int first_x)
{
    struct rblock *b = &v->doc->b[bi];
    struct rl_block *lb = &v->L.b[bi];
    struct rl_line *ln = rl_add_line(lb, y);
    int x = first_x, top = y, r, at = 0, code = b->kind == GUI_RB_CODE;
    if (!ln)
        return 0;
    ln->x0 = x0, ln->x1 = x1;
    for (r = 0; r < r0; r++)
        at += b->run[r].len;
    for (r = r0; r < r1; r++) {
        struct rrun *rr = &b->run[r];
        const struct gfx_font *f = rv_font_of(b->kind, rr->style);
        const char *t = rr->text;
        int off = 0;
        while (off < rr->len) {
            int n = 0, cut = -1, wd, wn = 0;
            if (t[off] == '\n') {               /* a line's end within the block (code, a hard break) */
                ln->h = ln->h ? ln->h : f->height + 2;
                y += ln->h;
                ln->n = lb->np - ln->first;
                if (!(ln = rl_add_line(lb, y)))
                    return y - top;
                ln->x0 = x0, ln->x1 = x1;
                x = x0, off++;
                continue;
            }
            while (off + n < rr->len && t[off + n] != '\n') {
                int k = n + 1, cw;
                while (off + k < rr->len && (t[off + k] & 0xC0) == 0x80)
                    k++;                        /* (whole UTF-8 characters) */
                if (t[off + n] == ' ' && !code)
                    cut = k;
                cw = gfx_text_width(f, t + off + n, k - n);     /* (the line so far's width, and this character's) */
                if (x + wn + cw > x1 && (cut > 0 || x > x0 || n > 0))
                    break;
                n = k, wn += cw;
            }
            if (off + n < rr->len && t[off + n] != '\n' && cut <= 0 && x > x0 && !code)
                n = 0;                          /* (a word that doesn't fit after what is on the line: all of it to
                                                   the next; split only if it is wider than a line) */
            if (off + n < rr->len && t[off + n] != '\n' && cut > 0 && !code)
                n = cut;                        /* (at the last space that fits) */
            if (n == 0 && x > x0) {             /* nothing fits after what is on the line: the next line */
                ln->h = ln->h ? ln->h : f->height + 2;
                y += ln->h;
                ln->n = lb->np - ln->first;
                if (!(ln = rl_add_line(lb, y)))
                    return y - top;
                ln->x0 = x0, ln->x1 = x1;
                x = x0;
                while (off < rr->len && t[off] == ' ')
                    off++, at++;
                continue;
            }
            if (n == 0)
                n = 1;
            wd = gfx_text_width(f, t + off, n);
            {
                struct rl_piece *p = rl_add_piece(lb);
                if (!p)
                    return y - top;
                p->kind = P_TEXT, p->run = r, p->off = off, p->len = n, p->at = at + off;
                p->x = x, p->w = wd;
            }
            if (ln->h < f->height + 2)
                ln->h = f->height + 2;
            x += wd, off += n;
            if (off < rr->len && t[off] != '\n') {      /* (wrapped: the rest on the next line) */
                y += ln->h;
                ln->n = lb->np - ln->first;
                if (!(ln = rl_add_line(lb, y)))
                    return y - top;
                ln->x0 = x0, ln->x1 = x1;
                x = x0;
                while (off < rr->len && t[off] == ' ' && !code)
                    off++;
            }
        }
        at += rr->len;
    }
    if (!ln->h)
        ln->h = rv_font_of(b->kind, 0)->height + 2;
    ln->n = lb->np - ln->first;
    return y + ln->h - top;
}

/* A table: rows from block bi on with the same table: columns as wide as their widest cell, shared out if they
   don't fit; each row laid out from its own top, its advance its height. The block after it. */
static int table(struct rview *v, int bi, int x0, int x1)
{
    struct gui_rdoc *d = v->doc;
    int cols = 0, i, r, c, wd[16], need = 0, end = bi;
    memset(wd, 0, sizeof wd);
    for (end = bi; end < d->n && d->b[end].kind == GUI_RB_ROW && d->b[end].table == d->b[bi].table; end++) {
        struct rblock *b = &d->b[end];
        for (r = 0, c = 0; r < b->nrun; r++) {
            if (b->run[r].style & GUI_RS_CELL) {
                c++;
                continue;
            }
            if (c < 16) {
                int t = gfx_text_width(rv_font_of(b->kind, b->run[r].style), b->run[r].text, b->run[r].len) + 12;
                wd[c] = t > wd[c] ? t : wd[c];
            }
        }
        cols = c + 1 > cols ? c + 1 : cols;
    }
    cols = cols > 16 ? 16 : cols;
    for (c = 0; c < cols; c++)
        wd[c] = wd[c] < 24 ? 24 : wd[c], need += wd[c];
    if (need > x1 - x0)                         /* (too wide: each its share, by what it wanted) */
        for (c = 0; c < cols; c++)
            wd[c] = wd[c] * (x1 - x0) / need > 24 ? wd[c] * (x1 - x0) / need : 24;
    for (i = bi; i < end; i++) {
        struct rblock *b = &d->b[i];
        struct rl_block *lb = &v->L.b[i];
        int x = x0, h = 0, r0 = 0;
        rl_clear(lb);
        lb->todo = 0, lb->h = 0;
        if (hidden(d, i))
            continue;
        for (c = 0; c < cols; c++) {
            int r1 = r0, hh;
            while (r1 < b->nrun && !(b->run[r1].style & GUI_RS_CELL))
                r1++;
            hh = flow(v, i, r0, r1, x + 6, x + wd[c] - 6, 2, x + 6);
            h = hh > h ? hh : h;
            x += wd[c];
            r0 = r1 < b->nrun ? r1 + 1 : r1;
        }
        if (lb->nl) {                           /* (the row's frame: its first line carries its height, and the
                                                   lines between its cells) */
            struct rl_line *fl = &lb->l[0];
            int cx = x0, k;
            fl->cell_box = h + 4;
            fl->x0 = x0, fl->x1 = x;
            for (c = 0; c + 1 < cols; c++) {
                struct rl_piece *p;
                cx += wd[c];
                if (!(p = rl_add_piece(lb)))
                    break;
                fl = &lb->l[0];
                p->kind = P_CELL, p->run = 0, p->x = cx, p->w = 1;
                if (fl->first + fl->n != lb->np - 1) {  /* (with the first line's pieces) */
                    struct rl_piece t = *p;
                    memmove(&lb->p[fl->first + fl->n + 1], &lb->p[fl->first + fl->n],
                            (size_t)(lb->np - 1 - (fl->first + fl->n)) * sizeof *p);
                    lb->p[fl->first + fl->n] = t;
                    for (k = 1; k < lb->nl; k++)
                        lb->l[k].first++;
                }
                fl->n++;
            }
        }
        lb->h = h + 4;
    }
    return end;
}

void rv_rdoc_unit(struct rview *v, int *lo, int *hi)   /* (a table's rows are laid out together: all of it) */
{
    const struct gui_rdoc *d = v->doc;
    int t;
    if (d->b[*lo].kind == GUI_RB_ROW)
        for (t = d->b[*lo].table; *lo > 0 && d->b[*lo - 1].kind == GUI_RB_ROW && d->b[*lo - 1].table == t; (*lo)--)
            ;
    if (d->b[*hi - 1].kind == GUI_RB_ROW)
        for (t = d->b[*hi - 1].table; *hi < d->n && d->b[*hi].kind == GUI_RB_ROW && d->b[*hi].table == t; (*hi)++)
            ;
}

static int line_at(const struct rl_block *b, int li)   /* a line's first byte in its block's text */
{
    int k;
    for (k = b->l[li].first; k < b->l[li].first + b->l[li].n; k++)
        if (b->p[k].kind == P_TEXT)
            return b->p[k].at;
    return 0;
}

/* A block's look: what draws its lines beyond their pieces' places (its kind, its runs' styles and words ...). */
static unsigned rdoc_look(const struct rblock *b, const struct rl_block *lb, int li)
{
    const struct rl_line *ln = &lb->l[li];
    unsigned h = gui_look(GUI_LOOK0, (unsigned)b->kind);
    int k;
    h = gui_look(h, (unsigned)b->depth), h = gui_look(h, (unsigned)b->number), h = gui_look(h, (unsigned)b->open);
    h = gui_look(h, (unsigned)(size_t)b->px), h = gui_look(h, (unsigned)b->iw), h = gui_look(h, (unsigned)b->ih);
    for (k = ln->first; k < ln->first + ln->n; k++) {
        const struct rl_piece *p = &lb->p[k];
        const struct rrun *r;
        int i;
        if (p->kind != P_TEXT)
            continue;
        r = &b->run[p->run];
        h = gui_look(h, r->style), h = gui_look(h, r->rgb), h = gui_look(h, r->link != NULL);
        for (i = 0; i < p->len; i++)
            h = (h ^ (unsigned char)r->text[p->off + i]) * 16777619u;
    }
    return rl_line_look(lb, li, h);
}

/* Blocks [lo, hi) laid out as rich.c's layout() did them in turn, from their own tops (the caller widened them to
   whole tables: rv_rdoc_unit). */
void rv_lay_rdoc(struct rview *v, int lo, int hi)
{
    struct gui_rdoc *d = v->doc;
    int width = v->w.r.w - GUI_SB - 2 * RL_MARGIN, i, k;
    for (i = lo; i < hi;) {
        struct rblock *b = &d->b[i];
        struct rl_block *lb = &v->L.b[i];
        int x0 = RL_MARGIN + b->depth * RL_INDENT, x1 = RL_MARGIN + width, gap = v->tight ? 1 : 6, j = i;
        for (k = b->parent; k >= 0; k = d->b[k].parent)
            x0 += 16;                           /* (what a block that opens holds: under its summary's text) */
        rl_clear(lb);
        lb->todo = 0, lb->h = 0;
        if (hidden(d, i)) {
            i++;
            continue;
        }
        switch (b->kind) {
        case GUI_RB_ROW:
            i = table(v, i, x0, x1);
            v->L.b[i - 1].h += gap;
            for (; j < i; j++)
                for (k = 0; k < v->L.b[j].nl; k++) {
                    v->L.b[j].l[k].look = rdoc_look(&d->b[j], &v->L.b[j], k);
                    v->L.b[j].l[k].at = line_at(&v->L.b[j], k);
                }
            continue;
        case GUI_RB_RULE: {
            struct rl_line *ln = rl_add_line(lb, 0);
            if (ln) {
                struct rl_piece *p = rl_add_piece(lb);
                ln = &lb->l[0];
                ln->h = 9, ln->x0 = x0, ln->x1 = x1;
                if (p)
                    p->kind = P_RULE, p->x = x0, p->w = x1 - x0, ln->n = 1;
            }
            lb->h = 9 + gap;
            break;
        }
        case GUI_RB_IMAGE:
            if (b->px && b->iw > 0) {
                struct rl_line *ln = rl_add_line(lb, 0);
                if (ln) {
                    struct rl_piece *p = rl_add_piece(lb);
                    ln = &lb->l[0];
                    ln->h = b->ih, ln->x0 = x0, ln->x1 = x1;
                    if (p)
                        p->kind = P_IMAGE, p->x = x0, p->w = b->iw, ln->n = 1;
                }
                lb->h = b->ih + gap;
            } else {                            /* (no picture: its words, framed) */
                lb->h = flow(v, i, 0, b->nrun, x0 + 4, x1, 2, x0 + 4) + 4 + gap;
            }
            break;
        case GUI_RB_BULLET:
        case GUI_RB_NUMBER: {
            int h = flow(v, i, 0, b->nrun, x0 + RL_INDENT, x1, 0, x0 + RL_INDENT);
            if (lb->nl)                         /* the mark before its first line */
                lb->l[0].mark = b->kind == GUI_RB_BULLET ? P_BULLET : P_NUMBER, lb->l[0].mark_x = x0;
            lb->h = h + 2;
            break;
        }
        case GUI_RB_DETAILS: {
            int h = flow(v, i, 0, b->nrun, x0 + 16, x1, 0, x0 + 16);
            if (lb->nl)
                lb->l[0].mark = P_ARROW, lb->l[0].mark_x = x0;
            lb->h = h + gap;
            break;
        }
        case GUI_RB_QUOTE:
            lb->h = flow(v, i, 0, b->nrun, x0 + 12, x1, 0, x0 + 12) + gap;
            break;
        case GUI_RB_CODE:
            lb->h = 3 + flow(v, i, 0, b->nrun, x0 + 6, x1 - 6, 3, x0 + 6) + 3 + gap;
            break;
        case GUI_RB_HEAD1:
            lb->h = flow(v, i, 0, b->nrun, x0, x1, 0, x0) + 4 + gap;
            break;
        default:
            lb->h = flow(v, i, 0, b->nrun, x0, x1, 0, x0) + (b->kind == GUI_RB_HEAD2 || b->kind == GUI_RB_HEAD3 ? 2 : 0)
                    + gap;
            break;
        }
        for (k = 0; k < lb->nl; k++) {
            lb->l[k].look = rdoc_look(b, lb, k);
            lb->l[k].at = line_at(lb, k);
        }
        i++;
    }
}
