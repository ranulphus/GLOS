/* A gui_rtext shown in the rich-text view (the parity plan's step R3; include/glos/gui.h's gui_richview_set_rtext):
 * its paragraphs laid out with their formats, a block of the view's each (richint.h), and laid out again as the
 * document says they changed (its view's hook, rtint.h's lay_fn: told after each change, undone and redone ones too,
 * as gui_rtext_watch is). Read-only here: the editor (R4) adds the caret, the keys and the mouse's editing.
 *
 * A file of its own, linked only by a program that shows a gui_rtext: rich.c reaches it through the view's rv_src.
 *
 * A paragraph: its text cut into atoms (a word's part in one format, spaces, a tab, a picture), lines filled with them
 * a word at a time (broken after spaces; a word wider than the line by its characters), each line as high as its
 * tallest format (times the paragraph's line spacing), its baseline its tallest ascent; aligned left, centred,
 * right or justified (the space spread over the line's spaces, but on the paragraph's last line). Indents and the
 * space above and below in pixels; a list's mark (a bullet, or its number: 1. a. A. i. I.) in the room before its
 * first line; a quote's bar and code's shading as a gui_rdoc's. Characters at their format's family, size, bold and
 * italic (gui_font_scaled; without PDFFONTS.DAT the UI's bitmap faces), its colour and highlight, underlined, struck,
 * raised or lowered (two thirds the size, above or below the line). A picture is its shown size on the baseline:
 * its pixels where it has them at that size, else its frame (who decodes and scales it is R7's). Tabs go to the
 * paragraph's next stop, else the next of every 48 pixels from its left indent. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "richint.h"
#include "rtint.h"

#define TAB_EVERY 48

static struct gui_rtext *doc_of(struct rview *v) { return (struct gui_rtext *)v->sdoc; }

static long para_end(struct gui_rtext *d, long p)       /* past its last byte (its '\n' not in it) */
{
    return p + 1 < d->npara ? rt_para_start(d, p + 1) - 1 : (long)d->t.length;
}

static int shift_of(const struct rt_cval *c, const struct gfx_font *f)        /* raised: up; lowered: down */
{
    return c->flags & GUI_RF_RAISED ? -(f->height / 2) : c->flags & GUI_RF_LOWERED ? f->height / 4 : 0;
}

static const struct gfx_font *cf_font(const struct rt_cval *c)
{
    unsigned st = c->flags & (GUI_RF_BOLD | GUI_RF_ITALIC);
    int px = c->px, face, size;
    const struct gfx_font *f;
    if (c->flags & (GUI_RF_RAISED | GUI_RF_LOWERED))
        px = px * 2 / 3 < GUI_FONT_PX_MIN ? GUI_FONT_PX_MIN : px * 2 / 3;
    if ((f = gui_font_scaled(c->family, st, px)) != NULL)
        return f;
    face = c->family == GUI_FAMILY_MONO ? GUI_FONT_MONO : st & GUI_RF_BOLD ? GUI_FONT_BOLD : GUI_FONT_SANS;
    size = px <= 10 ? 0 : px <= 13 ? 1 : 2;
    if ((f = gui_font_get(face, size)) != NULL)
        return f;
    return face == GUI_FONT_MONO ? gui_mono : face == GUI_FONT_BOLD ? gui_bold : gui_font;
}

static unsigned colour(unsigned c) { return (c & 0xFF000000u) == 0xFD000000u ? GUI_ROLE(c & 0xFFu) : c & 0xFFFFFFu; }

static int numbered(int list) { return list >= GUI_RL_DECIMAL && list <= GUI_RL_UROMAN; }

static unsigned list_key(const struct rt_pval *pv)     /* what a paragraph's and the next ones' numbers follow (never 0:
                                                   a block not yet laid out has 0) */
{
    return 1u | (unsigned)pv->list << 1 | (unsigned)pv->depth << 4 | (unsigned)pv->start << 8;
}

/* ---- atoms */
enum { A_WORD, A_SPACE, A_TAB, A_PIC };
struct atom {
    int at, len, w;
    const struct rt_cf *cf;
    const struct gfx_font *f;
    unsigned char kind;
};
static struct atom *atoms;              /* (the layout's, a paragraph at a time: the window's thread's) */
static int natoms, atoms_room;

static struct atom *add_atom(void)
{
    if (natoms == atoms_room) {
        int room = atoms_room * 2 + 64;
        struct atom *a = realloc(atoms, (size_t)room * sizeof *a);
        if (!a)
            return NULL;
        atoms = a, atoms_room = room;
    }
    return &atoms[natoms++];
}

/* The paragraph's text t (n bytes, from start) cut into atoms by d's runs. 0, or -1 no memory. */
static int cut(struct gui_rtext *d, long start, const char *t, int n)
{
    int ri = rt_run_index(d, (unsigned long)start), i = 0;
    natoms = 0;
    while (i < n) {
        unsigned long re;
        const struct rt_cf *cf;
        const struct gfx_font *f;
        int e;
        while (ri + 1 < d->nruns && rt_run_at(d, ri + 1) <= (unsigned long)(start + i))
            ri++;
        re = ri + 1 < d->nruns ? rt_run_at(d, ri + 1) : d->t.length + 1;
        e = re - (unsigned long)start < (unsigned long)n ? (int)(re - (unsigned long)start) : n;
        cf = d->runs[ri].f, f = cf_font(&cf->v);
        while (i < e) {
            struct atom *a = add_atom();
            int k = i;
            if (!a)
                return -1;
            a->cf = cf, a->f = f, a->at = i;
            if (t[i] == ' ') {
                while (k < e && t[k] == ' ')
                    k++;
                a->kind = A_SPACE;
            } else if (t[i] == '\t') {
                k++, a->kind = A_TAB;
            } else if (cf->v.pic && k + 3 <= e && !memcmp(t + k, "\xEF\xBF\xBC", 3)) {
                k += 3, a->kind = A_PIC;
            } else {
                while (k < e && t[k] != ' ' && t[k] != '\t' && !(cf->v.pic && k + 3 <= e && !memcmp(t + k, "\xEF\xBF\xBC", 3)))
                    k++;
                a->kind = A_WORD;
            }
            a->len = k - i;
            a->w = a->kind == A_PIC ? cf->v.pic->show_w : a->kind == A_TAB ? 0 : gfx_text_width(f, t + i, a->len);
            i = k;
        }
    }
    return 0;
}

static int split_atom(int k, int m, const char *t)     /* atom k's first m bytes one atom, the rest the next */
{
    struct atom *a;
    if (!add_atom())
        return -1;
    memmove(&atoms[k + 1], &atoms[k], (size_t)(natoms - 1 - k) * sizeof *atoms);
    a = &atoms[k];
    atoms[k + 1].at = a->at + m, atoms[k + 1].len = a->len - m;
    atoms[k + 1].w = gfx_text_width(a->f, t + a->at + m, a->len - m);
    a->len = m, a->w = gfx_text_width(a->f, t + a->at, m);
    return 0;
}

/* How many bytes of atom k fit in `room` pixels (whole characters; at least one if `one`). */
static int fit(const struct atom *a, const char *t, int room, int one)
{
    int n = 0, w = 0;
    while (n < a->len) {
        int k = n + 1, cw;
        while (k < a->len && (t[a->at + k] & 0xC0) == 0x80)
            k++;
        cw = gfx_text_width(a->f, t + a->at + n, k - n);
        if (w + cw > room && (n > 0 || !one))
            break;
        n = k, w += cw;
    }
    return n;
}

static int tab_to(const struct rt_pval *pv, int xl, int x)    /* the next stop after x */
{
    int i;
    for (i = 0; i < pv->ntabs; i++)
        if (xl + pv->tabs[i] > x)
            return xl + pv->tabs[i];
    return xl + ((x - xl) / TAB_EVERY + 1) * TAB_EVERY;
}

static unsigned atom_look(unsigned h, const struct rt_cf *cf)
{
    const struct rt_cval *c = &cf->v;
    h = gui_look(h, (unsigned)c->family), h = gui_look(h, (unsigned)c->px), h = gui_look(h, c->flags);
    h = gui_look(h, c->rgb), h = gui_look(h, c->back);
    if (c->pic)
        h = gui_look(h, (unsigned)(size_t)c->pic->data), h = gui_look(h, (unsigned)(size_t)c->pic->px),
        h = gui_look(h, (unsigned)c->pic->show_w), h = gui_look(h, (unsigned)c->pic->show_h);
    return h;
}

/* Atoms [a0, a1) a line of block lb from its top y, its text from x (xs its start, xr its edge); justified: the
   room left spread over its spaces. The line's height. */
static int line_of(struct rl_block *lb, const char *t, int a0, int a1, int y, int xs, int xr, int xl, int x1, int align,
                   int last, int line_pc, const struct rt_cf *mark_cf)
{
    struct rl_line *ln = rl_add_line(lb, y);
    int asc = 0, desc = 0, k, w = 0, end = a1, spaces = 0, extra = 0, x, sh, lh;
    unsigned h = GUI_LOOK0;
    if (!ln)
        return 0;
    ln->x0 = xl, ln->x1 = x1;
    for (k = a0; k < a1; k++) {
        const struct atom *a = &atoms[k];
        const struct gfx_font *f = a->f;
        int up = shift_of(&a->cf->v, f);
        if (a->kind == A_PIC) {
            asc = a->cf->v.pic->show_h > asc ? a->cf->v.pic->show_h : asc;
        } else {
            asc = f->ascent - up > asc ? f->ascent - up : asc;
            desc = f->height - f->ascent + up > desc ? f->height - f->ascent + up : desc;
        }
    }
    if (a0 == a1 && mark_cf) {                  /* (an empty paragraph: its mark's format's height) */
        const struct gfx_font *f = cf_font(&mark_cf->v);
        asc = f->ascent, desc = f->height - f->ascent;
    }
    while (end > a0 && atoms[end - 1].kind == A_SPACE)
        end--;                                  /* (spaces at its end hang past its edge) */
    for (k = a0; k < end; k++)
        w += atoms[k].w, spaces += atoms[k].kind == A_SPACE;
    x = xs;
    if (align == GUI_RA_CENTRE && xr - xs > w)
        x += (xr - xs - w) / 2;
    else if (align == GUI_RA_RIGHT && xr - xs > w)
        x += xr - xs - w;
    else if (align == GUI_RA_JUSTIFY && !last && spaces && xr - xs > w)
        extra = xr - xs - w;
    sh = spaces;
    for (k = a0; k < a1; k++) {
        const struct atom *a = &atoms[k];
        struct rl_piece *p = lb->np > ln->first ? &lb->p[lb->np - 1] : NULL;
        int aw = a->w;
        if (extra && a->kind == A_SPACE && k < end) {
            int e = extra / sh;
            aw += e, extra -= e, sh--;
        }
        if (p && p->kind == P_TEXT && a->kind != A_TAB && a->kind != A_PIC && p->fmt == a->cf
            && p->at + p->len == a->at && !(align == GUI_RA_JUSTIFY && !last)) {
            p->len += a->len, p->w += aw;       /* (one piece while its format and its bytes go on) */
        } else {
            if (!(p = rl_add_piece(lb)))
                break;
            p->kind = a->kind == A_TAB ? P_TAB : a->kind == A_PIC ? P_IMAGE : P_TEXT;
            p->at = a->at, p->len = a->len, p->x = x, p->w = aw, p->fmt = a->cf;
        }
        x += aw;
    }
    ln = &lb->l[lb->nl - 1];
    ln->n = lb->np - ln->first;
    lh = asc + desc;
    ln->h = lh * line_pc / 100 > 0 ? lh * line_pc / 100 : 1;
    ln->base = asc;
    ln->at = ln->n ? lb->p[ln->first].at : a0 < natoms ? atoms[a0].at : 0;
    for (k = ln->first; k < ln->first + ln->n; k++) {
        const struct rl_piece *p = &lb->p[k];
        int i;
        h = atom_look(h, p->fmt);
        for (i = 0; i < p->len; i++)
            h = (h ^ (unsigned char)t[p->at + i]) * 16777619u;
    }
    ln->look = h;
    return ln->h;
}

/* ---- the source */
static void rt_lay(struct rview *v, int bi)
{
    struct gui_rtext *d = doc_of(v);
    struct rl_block *lb;
    const struct rt_pval *pv;
    const struct rt_cf *mark_cf;
    long start, end;
    int n, width, xl, xr, xs, y, a0, k, x, kind, li;
    char *t;
    if (bi < 0) {                               /* (the blocks counted) */
        rl_resize(&v->L, d ? (int)d->npara : 0);
        v->nvalid = 0;
        return;
    }
    lb = &v->L.b[bi];
    rl_clear(lb);
    lb->todo = 0, lb->h = 0;
    if (!d || bi >= d->npara)
        return;
    pv = &d->paras[bi]->v;
    lb->key = list_key(pv);
    start = rt_para_start(d, bi), end = para_end(d, bi), n = (int)(end - start);
    if (!(t = rv_buf(v, n)) || (n && pt_read(&d->t, (size_t)start, t, (size_t)n) != (size_t)n) || cut(d, start, t, n))
        return;
    kind = pv->kind;
    width = v->w.r.w - GUI_SB - 2 * RL_MARGIN;
    xl = RL_MARGIN + pv->left + pv->depth * RL_INDENT + (kind == GUI_RB_QUOTE ? 12 : 0) + (kind == GUI_RB_CODE ? 6 : 0);
    xr = RL_MARGIN + width - pv->right - (kind == GUI_RB_CODE ? 6 : 0);
    if (xr < xl + 16)
        xr = xl + 16;
    xs = pv->list != GUI_RL_NONE && pv->first < 0 ? xl : xl + pv->first;      /* (a list's mark in the room a
                                                   hanging first line leaves) */
    mark_cf = d->runs[rt_run_index(d, (unsigned long)end)].f;   /* (its '\n''s: what an empty one is typed in) */
    y = pv->before + (kind == GUI_RB_CODE ? 3 : 0);
    a0 = 0, x = xs;
    for (k = 0; k <= natoms;) {                 /* (a line at a time: atoms [a0, k) fit) */
        struct atom *a = k < natoms ? &atoms[k] : NULL;
        int brk = -1, j;
        if (a && a->kind == A_SPACE) {
            x += a->w, k++;
            continue;
        }
        if (a && a->kind == A_TAB) {
            int to = tab_to(pv, xl, x);
            if (to > xr && x > xs) {            /* (no stop left on the line: the next) */
                brk = k;
            } else {
                a->w = to - x, x = to, k++;
                continue;
            }
        }
        if (a && brk < 0 && x + a->w <= xr) {
            x += a->w, k++;
            continue;
        }
        if (a && brk < 0) {                     /* (it doesn't fit: break after the last space, before a picture,
                                                   or within the word) */
            for (j = k; j > a0 && atoms[j - 1].kind != A_SPACE && atoms[j - 1].kind != A_TAB
                        && atoms[j - 1].kind != A_PIC && a->kind != A_PIC; j--)
                ;
            if (j > a0)
                brk = j;
            else if (a->kind == A_WORD) {       /* (a word wider than the line: as much of it as fits) */
                int m = fit(a, t, xr - x, x == xs);
                if (m == 0 && k > a0)
                    brk = k;
                else {
                    if (m < a->len && split_atom(k, m, t))
                        return;
                    brk = k + 1;
                }
            } else {
                brk = k > a0 ? k : k + 1;       /* (a picture alone wider than the line: alone on it) */
            }
        }
        if (!a)
            brk = natoms;
        y += line_of(lb, t, a0, brk, y, xs, xr, xl, xr, pv->align, brk >= natoms, pv->line, mark_cf);
        a0 = k = brk;
        x = xs = xl;
        if (brk >= natoms)
            break;
    }
    for (li = 0; li < lb->nl; li++) {           /* (the lines' looks: their marks, the shading's ends too) */
        struct rl_line *ln = &lb->l[li];
        ln->look = gui_look(ln->look, (unsigned)kind);
        if (li == 0 && pv->list != GUI_RL_NONE)
            ln->mark = numbered(pv->list) ? P_NUMBER : P_BULLET, ln->mark_x = (pv->first < 0 ? xl : xl + pv->first) - 4;
        ln->look = rl_line_look(lb, li, ln->look);
    }
    if (lb->nl && lb->l[0].mark)                /* (the mark's look: its list and depth; the number is the view's) */
        lb->l[0].look = gui_look(gui_look(lb->l[0].look, (unsigned)pv->list), (unsigned)pv->depth);
    lb->h = y + (kind == GUI_RB_CODE ? 3 : 0) + pv->after;
}

static int number_of(struct rview *v, int bi)   /* its list's number (0: none), the ones before it known first */
{
    struct gui_rtext *d = doc_of(v);
    for (; v->nvalid <= bi && v->nvalid < v->L.n && v->nvalid < d->npara; v->nvalid++) {
        int q = v->nvalid, r, num = 0;
        const struct rt_pval *pv = &d->paras[q]->v;
        if (numbered(pv->list)) {
            num = pv->start > 0 ? pv->start : 1;
            for (r = q - 1; !pv->start && r >= 0; r--) {   /* (on from the list before: deeper items passed over) */
                const struct rt_pval *pr = &d->paras[r]->v;
                if (pr->list == GUI_RL_NONE || pr->depth < pv->depth)
                    break;
                if (pr->depth == pv->depth) {
                    if (numbered(pr->list))
                        num = v->L.b[r].number + 1;
                    break;
                }
            }
        }
        v->L.b[q].number = num;
    }
    return bi < v->L.n ? v->L.b[bi].number : 0;
}

static void number_text(char *t, int room, int list, int n)
{
    static const char *const ones[] = { "", "i", "ii", "iii", "iv", "v", "vi", "vii", "viii", "ix" };
    static const char *const tens[] = { "", "x", "xx", "xxx", "xl", "l", "lx", "lxx", "lxxx", "xc" };
    static const char *const hundreds[] = { "", "c", "cc", "ccc", "cd", "d", "dc", "dcc", "dccc", "cm" };
    char b[40];
    int k = 0, i;
    if (list == GUI_RL_ALPHA || list == GUI_RL_UALPHA) {
        char r[12];
        int m = 0;
        for (; n > 0 && m < 11; n = (n - 1) / 26)
            r[m++] = (char)('a' + (n - 1) % 26);
        while (m)
            b[k++] = r[--m];
        b[k] = 0;
    } else if (list == GUI_RL_ROMAN || list == GUI_RL_UROMAN) {
        char m[9];
        for (i = 0; i < n / 1000 && i < 8; i++)
            m[i] = 'm';
        m[i] = 0;
        snprintf(b, sizeof b, "%s%s%s%s", m, hundreds[n / 100 % 10], tens[n / 10 % 10], ones[n % 10]);
    } else {
        snprintf(b, sizeof b, "%d", n);
    }
    if (list == GUI_RL_UALPHA || list == GUI_RL_UROMAN)
        for (i = 0; b[i]; i++)
            b[i] = (char)(b[i] - 32);
    snprintf(t, (size_t)room, "%s.", b);
}

static int before(int ab, int aa, int bb, int ba) { return ab < bb || (ab == bb && aa < ba); }

static void rt_draw_line(struct rview *v, struct gfx_surface *s, int bi, int li, int ox, int y, const struct gfx_rect *in)
{
    struct gui_rtext *d = doc_of(v);
    struct rl_block *lb = &v->L.b[bi];
    struct rl_line *ln = &lb->l[li];
    const struct rt_pval *pv = &d->paras[bi]->v;
    long start = rt_para_start(d, bi);
    int k, a = ln->n ? lb->p[ln->first].at : 0, z = a, b0 = 0, a0 = 0, b1 = 0, a1 = 0;
    char *t;
    (void)in;
    for (k = ln->first; k < ln->first + ln->n; k++)
        z = lb->p[k].at + lb->p[k].len > z ? lb->p[k].at + lb->p[k].len : z;
    if (!(t = rv_buf(v, z - a)) || (z > a && pt_read(&d->t, (size_t)(start + a), t, (size_t)(z - a)) != (size_t)(z - a)))
        return;
    if (v->sel_on) {
        if (before(v->sb_block, v->sb_at, v->sa_block, v->sa_at))
            b0 = v->sb_block, a0 = v->sb_at, b1 = v->sa_block, a1 = v->sa_at;
        else
            b0 = v->sa_block, a0 = v->sa_at, b1 = v->sb_block, a1 = v->sb_at;
    }
    if (pv->kind == GUI_RB_CODE) {
        int top = li == 0 ? 3 : 0, bottom = li + 1 == lb->nl ? 3 : 0;
        gfx_fill(s, ox + ln->x0 - 6, y - top, ln->x1 - ln->x0 + 12, ln->h + top + bottom, GUI_FACE);
    }
    if (pv->kind == GUI_RB_QUOTE)
        gfx_fill(s, ox + ln->x0 - 12, y, 3, ln->h, GUI_LINE);
    if (ln->mark == P_BULLET) {
        int sz = ln->base / 3 < 4 ? 4 : ln->base / 3;
        gfx_fill(s, ox + ln->mark_x - sz - 2, y + ln->base - ln->base / 3 - sz / 2, sz, sz, GUI_FIELD_TEXT);
    } else if (ln->mark == P_NUMBER) {
        const struct rt_cf *cf = ln->n ? lb->p[ln->first].fmt : d->runs[rt_run_index(d, (unsigned long)para_end(d, bi))].f;
        const struct gfx_font *f = cf_font(&cf->v);
        char num[48];
        number_text(num, sizeof num, pv->list, number_of(v, bi));
        gfx_text(s, ox + ln->mark_x - gfx_text_width(f, num, -1), y + ln->base - f->ascent, f, num, -1, colour(cf->v.rgb));
    }
    for (k = ln->first; k < ln->first + ln->n; k++) {
        const struct rl_piece *p = &lb->p[k];
        const struct rt_cf *cf = p->fmt;
        const struct gfx_font *f = cf_font(&cf->v);
        const char *pt = t + (p->at - a);
        unsigned fg = colour(cf->v.rgb);
        int x = ox + p->x, ty = y + ln->base - f->ascent + shift_of(&cf->v, f), s0 = 0, s1 = 0;
        if (cf->v.back != GFX_NONE)
            gfx_fill(s, x, y, p->w, ln->h, colour(cf->v.back));
        if (p->kind == P_IMAGE) {
            const struct rt_pic *pic = cf->v.pic;
            int py = y + ln->base - pic->show_h;
            if (pic->px && pic->show_w == pic->w && pic->show_h == pic->h)
                gfx_image(s, x, py, (const unsigned *)pic->px->b, pic->w, pic->h, (unsigned)pic->w);
            else
                gfx_frame(s, x, py, pic->show_w, pic->show_h, GUI_LINE);
        }
        if (v->ntint && p->kind == P_TEXT) {
            int i;
            for (i = 0; i < v->ntint; i++) {
                int ta = v->tint[i].a - p->at, tb = v->tint[i].b - p->at;
                if (v->tint[i].block != bi || tb <= 0 || ta >= p->len)
                    continue;
                ta = ta < 0 ? 0 : ta, tb = tb > p->len ? p->len : tb;
                gfx_fill(s, x + gfx_text_width(f, pt, ta), y, gfx_text_width(f, pt + ta, tb - ta), ln->h, rv_tint_colour());
            }
        }
        if (v->sel_on && before(b0, a0, bi, p->at + p->len) && before(bi, p->at, b1, a1)) {
            s0 = bi == b0 && a0 > p->at ? a0 - p->at : 0;
            s1 = bi == b1 && a1 < p->at + p->len ? a1 - p->at : p->len;
            if (p->kind == P_TEXT)
                gfx_fill(s, x + gfx_text_width(f, pt, s0), y, gfx_text_width(f, pt + s0, s1 - s0), ln->h, GUI_CHOSEN);
            else
                gfx_fill(s, x, y, p->w, ln->h, GUI_CHOSEN);
        }
        if (p->kind != P_TEXT)
            continue;
        if (s1 > s0) {
            gfx_text(s, x, ty, f, pt, s0, fg);
            gfx_text(s, x + gfx_text_width(f, pt, s0), ty, f, pt + s0, s1 - s0, GUI_CHOSEN_TEXT);
            gfx_text(s, x + gfx_text_width(f, pt, s1), ty, f, pt + s1, p->len - s1, fg);
        } else {
            gfx_text(s, x, ty, f, pt, p->len, fg);
        }
        if (cf->v.flags & GUI_RF_UNDERLINE)
            gfx_fill(s, x, ty + f->ascent + 1, p->w, 1, fg);
        if (cf->v.flags & GUI_RF_STRIKE)
            gfx_fill(s, x, ty + f->ascent - f->ascent / 3, p->w, 1, fg);
    }
}

static char *rt_text(struct rview *v, int bi, int *len)
{
    struct gui_rtext *d = doc_of(v);
    long s = rt_para_start(d, bi), e = para_end(d, bi);
    char *t = malloc((size_t)(e - s) + 1);
    if (!t)
        return NULL;
    pt_read(&d->t, (size_t)s, t, (size_t)(e - s));
    t[e - s] = 0;
    *len = (int)(e - s);
    return t;
}

static const struct gfx_font *rt_font(struct rview *v, const struct rl_piece *p)
{
    (void)v;
    return cf_font(&((const struct rt_cf *)p->fmt)->v);
}

static int rt_bytes(struct rview *v, int bi, int at, int n, char *out)
{
    struct gui_rtext *d = doc_of(v);
    return (int)pt_read(&d->t, (size_t)(rt_para_start(d, bi) + at), out, (size_t)n);
}

static void rt_drop(struct rview *v)
{
    struct gui_rtext *d = doc_of(v);
    if (d && d->lay_ctx == v)
        d->lay_fn = NULL, d->lay_ctx = NULL;
    v->src = NULL, v->sdoc = NULL;
    rl_resize(&v->L, 0);
    v->L.width = 0;
}

static int rt_number_changed(struct rview *v, int bi, unsigned was)
{
    if (was == v->L.b[bi].key)
        return 0;
    if (v->nvalid > bi)
        v->nvalid = bi;
    return 1;
}

static const struct rv_src rt_src = { rt_lay, rt_draw_line, rt_text, rt_font, rt_bytes, rt_drop, rt_number_changed };

/* The document's word (rtext.c's told): paragraphs [para, para + gone) are made `made`: those blocks laid out again
   before the window is next drawn. -1: the document is freed. */
static void rt_told(void *ctx, long para, long gone, long made)
{
    struct rview *v = ctx;
    if (para < 0) {
        v->src = NULL, v->sdoc = NULL;
        rl_resize(&v->L, 0);
        v->L.width = 0;
        rv_reset(v);
        gui_damage(&v->w);
        return;
    }
    if (v->nvalid > para)
        v->nvalid = (int)para;
    if (v->sel_on) {                            /* (the choice moves with its paragraphs; one remade, gone) */
        if ((v->sa_block >= para && v->sa_block < para + gone) || (v->sb_block >= para && v->sb_block < para + gone))
            v->sel_on = 0, gui_damage(&v->w);
        else {
            if (v->sa_block >= para + gone)
                v->sa_block += (int)(made - gone);
            if (v->sb_block >= para + gone)
                v->sb_block += (int)(made - gone);
        }
    }
    if (v->ntint) {                             /* (the tints were the document's before: none now) */
        free(v->tint), v->tint = NULL, v->ntint = 0;
        gui_damage(&v->w);
    }
    if (v->L.width)
        rl_splice(&v->L, (int)para, (int)gone, (int)made);
    rv_changed(v);
}

void gui_richview_set_rtext(struct gui_widget *w, struct gui_rtext *d)
{
    struct rview *v = RV(w);
    if (v->src)
        v->src->drop(v);
    gui_rdoc_free(v->doc);
    v->doc = NULL;
    rv_reset(v);
    if (d) {
        if (d->lay_fn && d->lay_ctx != v)       /* (another view showed it: it shows it no more) */
            d->lay_fn(d->lay_ctx, -1, 0, 0);
        d->lay_fn = rt_told, d->lay_ctx = v;
        v->src = &rt_src, v->sdoc = d, v->nvalid = 0;
    }
    gui_damage(w);
}
