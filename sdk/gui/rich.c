/* The rich-text view (toolkit 2, step C8; docs/v1/toolkit-2.md, Widgets): Help's pages, the Web browser's, the Chat's
 * lines, the IDE's conversation; (the parity plan's step R3) and a gui_rtext shown (rtview.c).
 *
 * The view wraps the blocks to its width and scrolls (the bar, the wheel, the arrows and pages); the mouse chooses
 * text (Ctrl+C copies it, as plain text: a line a block, a tab between cells); a link pressed, or reached by Tab and
 * Enter, is the app's (GUI_ON_ACTIVATE, gui_richview_link); a block that opens and closes does so when its summary
 * is pressed. Italic is drawn as plain text in another colour until the toolkit has an italic font.
 *
 * (R3) The document (rdoc.c) and the layout (rlay.c) are files of their own (richint.h). A change no longer lays the
 * whole document out again: gui_richview_changed (a gui_rdoc's marks: blocks added, changed, taken from the start)
 * and a gui_rtext's own word (gui_rtext_watch's, rtview.c) owe a comparison before the window is next drawn (core.c's
 * gui_owe); then the blocks marked are laid out again alone, and what of them looks otherwise is damaged: a line
 * whose look (richint.h) or place changed, or, where a block's height changed, everything under its first changed
 * line on the screen; the bar if the height of it all did; all of it if the view scrolled (a chat kept at its end).
 * A change of width lays it all out again, as before. */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "richint.h"

#define MARGIN RL_MARGIN
#define INDENT RL_INDENT

unsigned rv_tint_colour(void)           /* (a match not chosen: a third of the way from the field to the chosen) */
{
    unsigned a = GUI_FIELD, b = GUI_CHOSEN, out = 0;
    int sh;
    for (sh = 0; sh < 24; sh += 8)
        out |= ((((a >> sh) & 0xFF) * 2 + ((b >> sh) & 0xFF)) / 3) << sh;
    return out;
}

char *rv_buf(struct rview *v, int n)
{
    if (n + 1 > v->buf_room) {
        int room = n + 1 > 256 ? n + 1 + n / 2 : 256;
        char *b = realloc(v->buf, (size_t)room);
        if (!b)
            return NULL;
        v->buf = b, v->buf_room = room;
    }
    return v->buf;
}

static int blocks(struct rview *v)      /* (a gui_rtext's: as laid out, the view placed first) */
{
    return v->src ? v->L.n : v->doc ? v->doc->n : 0;
}

static int has_doc(const struct rview *v) { return v->doc || v->src; }

/* ---- the layout: all of it, or what changed */
static void layout_all(struct rview *v)
{
    struct rlay *L = &v->L;
    int i;
    L->width = v->w.r.w;
    if (v->src) {
        v->src->lay(v, -1);                     /* (-1: its blocks counted, L sized) */
        for (i = 0; i < L->n; i++)
            v->src->lay(v, i);
    } else if (v->doc) {
        struct gui_rdoc *d = v->doc;
        if (rl_resize(L, d->n))
            rl_resize(L, 0);
        for (i = 0; i < d->n; i++)
            d->b[i].changed = 0;
        d->lo = d->hi = 0, d->dropped = 0;
        if (L->n)
            rv_lay_rdoc(v, 0, L->n);
    } else {
        rl_resize(L, 0);
    }
    for (i = 0; i < L->n; i++)
        L->b[i].todo = 0;
    L->lo = L->hi = 0, L->yvalid = 0;
    v->total = rl_total(L);
    if (v->link_b >= L->n || (v->link_b >= 0 && v->link_p >= L->b[v->link_b].np))
        v->link_b = v->link_p = -1;
}

static int pending(const struct rview *v)
{
    const struct gui_rdoc *d = v->doc;
    return v->L.lo < v->L.hi || (d && (d->dropped || d->lo < d->hi || d->n != v->L.n));
}

#define BANDS 8
struct dmg {                            /* what a change damages, in the document's pixels */
    int whole;                          /* all of it */
    int moved;                          /* everything from here down (INT_MAX: nothing) */
    int nb;
    struct { int y0, y1; } b[BANDS];
};

static void band(struct dmg *g, int y0, int y1)
{
    int k;
    for (k = 0; k < g->nb; k++)                 /* (one touching it: joined) */
        if (y0 <= g->b[k].y1 && y1 >= g->b[k].y0) {
            g->b[k].y0 = y0 < g->b[k].y0 ? y0 : g->b[k].y0, g->b[k].y1 = y1 > g->b[k].y1 ? y1 : g->b[k].y1;
            return;
        }
    if (g->nb == BANDS) {                       /* (no room: the last one stretched over it) */
        k = BANDS - 1;
        g->b[k].y0 = y0 < g->b[k].y0 ? y0 : g->b[k].y0, g->b[k].y1 = y1 > g->b[k].y1 ? y1 : g->b[k].y1;
        return;
    }
    g->b[g->nb].y0 = y0, g->b[g->nb].y1 = y1, g->nb++;
}

static void sel_range(struct rview *v, int *b0, int *a0, int *b1, int *a1);

static int ats_matter(struct rview *v, int bi)  /* what is drawn by its bytes' places: the choice, the tints */
{
    int b0, a0, b1, a1, t;
    if (v->sel_on) {
        sel_range(v, &b0, &a0, &b1, &a1);
        if (bi >= b0 && bi <= b1)
            return 1;
    }
    for (t = 0; t < v->ntint; t++)
        if (v->tint[t].block == bi)
            return 1;
    return 0;
}

static int line_bottom(const struct rl_line *l) { return l->y + (l->cell_box > l->h ? l->cell_box : l->h); }

/* Block bi laid out again (its old lines `ol`, its old advance oh, its top `top`): what of it looks otherwise
   damaged (lines drawn 3 pixels above their top at most, and 4 under their bottom: code's shading, a heading's rule,
   a picture's frame). */
static void compare(struct rview *v, struct dmg *g, int bi, const struct rl_line *ol, int on, int oh, int top)
{
    struct rl_block *b = &v->L.b[bi];
    int ats = ats_matter(v, bi), j, n = on < b->nl ? on : b->nl;
    if (bi == v->link_b)                        /* (the ring round the link reached by Tab: where its piece is now) */
        band(g, top - 3, top + (oh > b->h ? oh : b->h) + 4);
    for (j = 0; j < n; j++) {
        const struct rl_line *a = &ol[j], *c = &b->l[j];
        if (a->y != c->y || a->h != c->h || a->cell_box != c->cell_box || a->look != c->look || (ats && a->at != c->at))
            break;
    }
    if (oh != b->h) {                           /* (a height changed: everything under it moved) */
        int y = j < on ? ol[j].y : j < b->nl ? b->l[j].y : oh < b->h ? oh : b->h;
        if (j < b->nl && b->l[j].y < y)
            y = b->l[j].y;
        if (top + y - 3 < g->moved)
            g->moved = top + y - 3;
        rl_moved(&v->L, bi);
        return;
    }
    if (on != b->nl) {                          /* (as high, its lines otherwise: from the first that differs) */
        int y = j < on ? ol[j].y : b->l[j].y;
        if (j < b->nl && b->l[j].y < y)
            y = b->l[j].y;
        band(g, top + y - 3, top + oh + 4);
        return;
    }
    for (; j < n; j++) {
        const struct rl_line *a = &ol[j], *c = &b->l[j];
        int y0, y1;
        if (a->y == c->y && a->h == c->h && a->cell_box == c->cell_box && a->look == c->look && (!ats || a->at == c->at))
            continue;
        y0 = a->y < c->y ? a->y : c->y;
        y1 = line_bottom(a) > line_bottom(c) ? line_bottom(a) : line_bottom(c);
        band(g, top + y0 - 3, top + y1 + 4);
    }
}

/* The blocks marked laid out again (a gui_rdoc's marks read first), what of them looks otherwise in g. */
static void sync(struct rview *v, struct dmg *g)
{
    struct rlay *L = &v->L;
    int i;
    if (v->doc) {
        struct gui_rdoc *d = v->doc;
        if (d->dropped) {                       /* (the chat's oldest lines gone: everything moved up) */
            rl_drop_front(L, d->dropped);
            d->dropped = 0, g->whole = 1;
        }
        if (L->n > d->n) {                      /* (blocks gone from the end: from where they were down) */
            int t = rl_top(L, d->n) - 3;
            g->moved = t < g->moved ? t : g->moved;
        }
        if (L->n != d->n && rl_resize(L, d->n)) {
            L->width = 0;                       /* (no memory: laid out whole next time) */
            g->whole = 1;
            return;
        }
        for (i = d->lo; i < d->hi && i < d->n; i++)
            if (d->b[i].changed)
                d->b[i].changed = 0, rl_mark(L, i);
        d->lo = d->hi = 0;
    }
    for (i = L->lo; i < L->hi && i < L->n;) {
        int lo = i, hi = i + 1, k, top;
        struct old { struct rl_line *l; int nl, h, top; unsigned key; } one, *old = &one;
        if (!L->b[i].todo) {
            i++;
            continue;
        }
        if (v->doc)
            rv_rdoc_unit(v, &lo, &hi);
        if (hi - lo > 1 && !(old = malloc((size_t)(hi - lo) * sizeof *old))) {
            old = &one;                         /* (no memory: its blocks laid out as they were, all damaged) */
            g->whole = 1, hi = lo + 1;
        }
        for (k = lo; k < hi; k++) {             /* (their lines kept aside, to compare) */
            struct rl_block *b = &L->b[k];
            old[k - lo].l = b->l, old[k - lo].nl = b->nl, old[k - lo].h = b->h, old[k - lo].key = b->key;
            old[k - lo].top = rl_top(L, k);
            b->l = NULL, b->nl = b->lroom = 0;
        }
        if (v->src)
            for (k = lo; k < hi; k++)
                v->src->lay(v, k);
        else
            rv_lay_rdoc(v, lo, hi);
        for (k = lo; k < hi; k++) {
            top = old[k - lo].top;
            compare(v, g, k, old[k - lo].l, old[k - lo].nl, old[k - lo].h, top);
            if (v->src && v->src->number_changed && v->src->number_changed(v, k, old[k - lo].key) && top - 3 < g->moved)
                g->moved = top - 3;             /* (its list's numbers after it: drawn again) */
            free(old[k - lo].l);
            L->b[k].todo = 0;
        }
        if (old != &one)
            free(old);
        i = hi;
    }
    L->lo = L->hi = 0;
    v->total = rl_total(L);
    if (v->link_b >= L->n || (v->link_b >= 0 && v->link_p >= L->b[v->link_b].np))
        v->link_b = v->link_p = -1;
}

static void text_area(struct rview *v, struct gfx_rect *in)
{
    in->x = v->w.r.x + 1, in->y = v->w.r.y + 1, in->w = v->w.r.w - GUI_SB - 1, in->h = v->w.r.h - 2;
}

/* Laid out (all of it if the width changed, else what changed), the bar placed. damage: what the change made look
   otherwise is damaged (not while it is drawn: what is drawn then was damaged by the change, or is all of it). */
static void place(struct rview *v, int damage)
{
    struct dmg g;
    int was_pos = v->sb.pos, was_total = v->sb.total, was_page = v->sb.page, did = 0;
    g.whole = 0, g.moved = INT_MAX, g.nb = 0;
    if (v->L.width != v->w.r.w)
        layout_all(v);
    else if (pending(v))
        sync(v, &g), did = 1;
    v->sb.r.x = v->w.r.x + v->w.r.w - GUI_SB, v->sb.r.y = v->w.r.y, v->sb.r.w = GUI_SB, v->sb.r.h = v->w.r.h;
    v->sb.total = v->total, v->sb.page = v->w.r.h;
    if (v->follow && v->at_end)
        v->sb.pos = v->total;
    gui_sb_clamp(&v->sb);
    if (!damage || !did || !v->w.win)
        return;
    if (g.whole || v->sb.pos != was_pos) {
        gui_damage(&v->w);
        return;
    }
    {
        struct gfx_rect in, r;
        int oy = v->w.r.y - v->sb.pos, k;
        text_area(v, &in);
        for (k = 0; k < g.nb; k++) {
            r.x = in.x, r.w = in.w, r.y = oy + g.b[k].y0, r.h = g.b[k].y1 - g.b[k].y0;
            if (gfx_rect_cut(&r, &in))
                gui_damage_rect(v->w.win, &r);
        }
        if (g.moved != INT_MAX && oy + g.moved < in.y + in.h) {
            r = in;
            if (oy + g.moved > in.y)
                r.y = oy + g.moved, r.h = in.y + in.h - r.y;
            gui_damage_rect(v->w.win, &r);
        }
        if (v->sb.total != was_total || v->sb.page != was_page)
            gui_damage_rect(v->w.win, &v->sb.r);
    }
}

static void rv_settle(struct gui_widget *w)    /* (the comparison owed, core.c's, before the window is drawn) */
{
    if (gui_visible_in(w))                      /* (not shown: what shows it again draws it whole) */
        place(RV(w), 1);
}

void rv_settle_now(struct gui_widget *w) { place(RV(w), 1); }     /* (RTBENCH's: what the owed comparison does) */

void rv_changed(struct rview *v)
{
    if (!v->w.win || gui_owe(&v->w, rv_settle) != 0)
        gui_damage(&v->w);
}

void rv_reset(struct rview *v)
{
    rl_resize(&v->L, 0);
    v->L.lo = v->L.hi = 0;
    v->L.width = 0, v->sel_on = 0, v->link_b = v->link_p = -1, v->sb.pos = 0;
    v->act_block = v->act_run = -1;
    free(v->tint), v->tint = NULL, v->ntint = 0;
}

/* ---- drawing */
static int before(int ab, int aa, int bb, int ba) { return ab < bb || (ab == bb && aa < ba); }

static void sel_range(struct rview *v, int *b0, int *a0, int *b1, int *a1)
{
    if (before(v->sb_block, v->sb_at, v->sa_block, v->sa_at))
        *b0 = v->sb_block, *a0 = v->sb_at, *b1 = v->sa_block, *a1 = v->sa_at;
    else
        *b0 = v->sa_block, *a0 = v->sa_at, *b1 = v->sb_block, *a1 = v->sb_at;
}

/* A gui_rdoc's line li of block bi, its top at y. */
static void draw_rdoc_line(struct rview *v, struct gfx_surface *s, int bi, int li, int ox, int y, int sel, int b0,
                           int a0, int b1, int a1)
{
    struct rblock *b = &v->doc->b[bi];
    struct rl_block *lb = &v->L.b[bi];
    struct rl_line *ln = &lb->l[li];
    int k;
    if (b->kind == GUI_RB_CODE) {               /* the block's ground (3 more above its first line and below its
                                                   last), a quote's bar, a row's frame */
        int top = li == 0 ? 3 : 0, bottom = li + 1 == lb->nl ? 3 : 0;
        gfx_fill(s, ox + ln->x0, y - top, ln->x1 - ln->x0, ln->h + top + bottom, GUI_FACE);
    }
    if (b->kind == GUI_RB_QUOTE)
        gfx_fill(s, ox + ln->x0 - 12, y, 3, ln->h, GUI_LINE);
    if (b->kind == GUI_RB_ROW && ln->cell_box)
        gfx_frame(s, ox + ln->x0, y, ln->x1 - ln->x0, ln->cell_box, GUI_LINE);
    if (b->kind == GUI_RB_IMAGE && !b->px && li == 0)
        gfx_frame(s, ox + ln->x0 - 4, y - 2, ln->x1 - ln->x0 + 4, ln->h + 4, GUI_LINE);
    if (ln->mark == P_BULLET)
        gfx_fill(s, ox + ln->mark_x + 6, y + ln->h / 2 - 2, 4 - (b->depth & 1), 4 - (b->depth & 1), GUI_FIELD_TEXT);
    else if (ln->mark == P_NUMBER) {
        char t[12];
        snprintf(t, sizeof t, "%d.", b->number);
        gfx_text(s, ox + ln->mark_x + INDENT - 4 - gfx_text_width(gui_font, t, -1), y + ln->h - gui_font->height - 1,
                 gui_font, t, -1, GUI_FIELD_TEXT);
    } else if (ln->mark == P_ARROW) {
        gui_draw_arrow(s, ox + ln->mark_x + 6, y + ln->h / 2, b->open ? 1 : 3, GUI_FIELD_TEXT);
    }
    for (k = ln->first; k < ln->first + ln->n; k++) {
        struct rl_piece *p = &lb->p[k];
        int x = ox + p->x;
        switch (p->kind) {
        case P_RULE:
            gfx_fill(s, x, y + 4, p->w, 1, GUI_LINE);
            break;
        case P_CELL:
            gfx_fill(s, x, y, 1, ln->cell_box, GUI_LINE);
            break;
        case P_IMAGE:
            gfx_image(s, x, y, b->px, b->iw, b->ih, (unsigned)b->iw);
            break;
        default: {
            struct rrun *r = &b->run[p->run];
            const struct gfx_font *f = rv_font_of(b->kind, r->style);
            unsigned fg = r->link ? GUI_LINK : r->rgb != GFX_NONE ? r->rgb : r->style & GUI_RS_ITALIC ? GUI_DIM
                          : GUI_FIELD_TEXT;
            int ty = y + ln->h - f->height - 1, s0 = 0, s1 = 0;
            if (r->style & GUI_RS_CODE && b->kind != GUI_RB_CODE)
                gfx_fill(s, x - 1, ty, p->w + 2, f->height, GUI_FACE);
            if (v->ntint) {                     /* (every match tinted: the first of its block found by halves) */
                int lo = 0, hi = v->ntint, t;
                while (lo < hi) {
                    int mid = (lo + hi) / 2;
                    if (v->tint[mid].block < bi)
                        lo = mid + 1;
                    else
                        hi = mid;
                }
                for (t = lo; t < v->ntint && v->tint[t].block == bi; t++) {
                    int ta = v->tint[t].a - p->at, tb = v->tint[t].b - p->at;
                    if (tb <= 0 || ta >= p->len)
                        continue;
                    ta = ta < 0 ? 0 : ta, tb = tb > p->len ? p->len : tb;
                    gfx_fill(s, x + gfx_text_width(f, r->text + p->off, ta), ty,
                             gfx_text_width(f, r->text + p->off + ta, tb - ta), f->height, rv_tint_colour());
                }
            }
            if (sel && before(b0, a0, bi, p->at + p->len) && before(bi, p->at, b1, a1)) {
                s0 = bi == b0 && a0 > p->at ? a0 - p->at : 0;      /* (the part of it chosen) */
                s1 = bi == b1 && a1 < p->at + p->len ? a1 - p->at : p->len;
                gfx_fill(s, x + gfx_text_width(f, r->text + p->off, s0), ty,
                         gfx_text_width(f, r->text + p->off + s0, s1 - s0), f->height, GUI_CHOSEN);
            }
            if (s1 > s0) {
                gfx_text(s, x, ty, f, r->text + p->off, s0, fg);
                gfx_text(s, x + gfx_text_width(f, r->text + p->off, s0), ty, f, r->text + p->off + s0, s1 - s0,
                         GUI_CHOSEN_TEXT);
                gfx_text(s, x + gfx_text_width(f, r->text + p->off, s1), ty, f, r->text + p->off + s1, p->len - s1, fg);
            } else {
                gfx_text(s, x, ty, f, r->text + p->off, p->len, fg);
            }
            if (r->link || r->style & GUI_RS_STRIKE)
                gfx_fill(s, x, r->link ? ty + f->height - 1 : ty + f->height / 2, p->w, 1, fg);
            if (b->kind == GUI_RB_HEAD1 && k == ln->first + ln->n - 1 && li + 1 == lb->nl)
                gfx_fill(s, ox + ln->x0, y + ln->h + 2, ln->x1 - ln->x0, 1, GUI_LINE);
            if (bi == v->link_b && k == v->link_p && gui_is_focus(&v->w)) {
                struct gfx_rect fr = { x - 1, ty, p->w + 2, f->height };
                gui_draw_focus(s, &fr);
            }
            break;
        }
        }
    }
}

static void rv_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct rview *v = RV(w);
    struct rlay *L = &v->L;
    struct gfx_rect clip = s->clip, in = { w->r.x + 1, w->r.y + 1, w->r.w - GUI_SB - 1, w->r.h - 2 };
    struct gfx_rect frame = { w->r.x, w->r.y, w->r.w - GUI_SB + 1, w->r.h };
    int bi, li, ox = w->r.x, oy, b0 = 0, a0 = 0, b1 = 0, a1 = 0;
    place(v, 0);
    oy = w->r.y - v->sb.pos;
    gui_draw_field(s, &frame, 1);
    gfx_rect_cut(&in, &clip);
    gfx_clip(s, &in);
    if (v->sel_on)
        sel_range(v, &b0, &a0, &b1, &a1);
    if (has_doc(v) && L->n) {
        bi = rl_block_at(L, in.y - oy);         /* (from the block before the first shown: a row's frame reaches 2
                                                   pixels into the next block) */
        bi = bi < 0 ? 0 : rl_prev(L, bi) >= 0 ? rl_prev(L, bi) : bi;
        for (; bi < L->n && rl_top(L, bi) + oy <= in.y + in.h; bi++) {
            struct rl_block *lb = &L->b[bi];
            for (li = 0; li < lb->nl; li++) {
                struct rl_line *ln = &lb->l[li];
                int y = oy + lb->y + ln->y;
                if (y > in.y + in.h || (y + ln->h + ln->cell_box < in.y))
                    continue;
                if (v->src)
                    v->src->draw_line(v, s, bi, li, ox, y, &in);
                else
                    draw_rdoc_line(v, s, bi, li, ox, y, v->sel_on, b0, a0, b1, a1);
            }
        }
    }
    gfx_clip(s, &clip);
    gui_sb_draw(s, &v->sb, 1);
}

/* ---- the mouse and the keys */
static const struct gfx_font *piece_font(struct rview *v, int bi, const struct rl_piece *p)
{
    return v->src ? v->src->font(v, p) : rv_font_of(v->doc->b[bi].kind, v->doc->b[bi].run[p->run].style);
}

static const char *piece_text(struct rview *v, int bi, const struct rl_piece *p)       /* its bytes */
{
    char *t;
    if (!v->src)
        return v->doc->b[bi].run[p->run].text + p->off;
    if (!(t = rv_buf(v, p->len)) || v->src->bytes(v, bi, p->at, p->len, t) != p->len)
        return NULL;
    return t;
}

static int piece_link(struct rview *v, int bi, int k)  /* a piece of a link's words */
{
    const struct rl_piece *p = &v->L.b[bi].p[k];
    return !v->src && p->kind == P_TEXT && v->doc->b[bi].run[p->run].link;
}

/* The place under the pointer: the line as rich.c found it in the document's lines in turn (the last whose top is
   above the pointer, not passed over for one under it), from the block before the last with its top above it: the
   lines before those can't be the one, nor stop the search. */
static int hit(struct rview *v, int ex, int ey, int *block, int *at, int *bk, int *piece)
{
    struct rlay *L = &v->L;
    int x = ex - v->w.r.x, y = ey - v->w.r.y + v->sb.pos, bi, li, best_b = -1, best_l = -1, k;
    *piece = -1, *bk = -1;
    if (!L->n)
        return 0;
    bi = rl_block_at(L, y);
    bi = bi < 0 ? rl_next(L, -1) : rl_prev(L, bi) >= 0 ? rl_prev(L, bi) : bi;
    for (li = 0; bi < L->n;) {
        struct rl_block *lb = &L->b[bi];
        struct rl_line *ln = &lb->l[li];
        int ly = lb->y + ln->y, nb = li + 1 < lb->nl ? bi : rl_next(L, bi), nl = li + 1 < lb->nl ? li + 1 : 0;
        if (y < ly)
            break;
        if (!(y >= ly + ln->h && nb < L->n && y >= rl_top(L, nb) + L->b[nb].l[nl].y)) {
            best_b = bi, best_l = li;
            if (y < ly + ln->h)
                break;
        }
        bi = nb, li = nl;
        if (bi < L->n)
            rl_top(L, bi);
    }
    if (best_b < 0)
        return 0;
    {
        struct rl_block *lb = &L->b[best_b];
        struct rl_line *ln = &lb->l[best_l];
        int lastp = -1;
        for (k = ln->first; k < ln->first + ln->n; k++) {
            struct rl_piece *p = &lb->p[k];
            if (p->kind != P_TEXT) {
                if (x >= p->x && x < p->x + p->w)
                    *bk = best_b, *piece = k;
                continue;
            }
            lastp = k;
            if (x < p->x + p->w) {
                const struct gfx_font *f = piece_font(v, best_b, p);
                const char *t = piece_text(v, best_b, p);
                int n = 0;
                while (t && n < p->len && p->x + gfx_text_width(f, t, n + 1) - gui_char_w(f, (unsigned char)t[n]) / 2 <= x)
                    n++;
                *block = best_b, *at = p->at + n;
                if (x >= p->x)
                    *bk = best_b, *piece = k;
                return 1;
            }
        }
        if (lastp >= 0) {
            *block = best_b, *at = lb->p[lastp].at + lb->p[lastp].len;
            return 1;
        }
        *block = best_b, *at = 0;
        return 1;
    }
}

static void activate(struct rview *v, int bi, int k)
{
    struct rblock *b;
    struct rrun *r;
    if (v->src)
        return;
    b = &v->doc->b[bi];
    r = &b->run[v->L.b[bi].p[k].run];
    if (!r->link)
        return;
    free(v->link_text);
    v->link_text = strdup(r->link);
    v->act_block = bi, v->act_run = v->L.b[bi].p[k].run;
    gui_send(&v->w, GUI_ON_ACTIVATE);
}

static const struct rl_line *line_of(struct rview *v, int bi, int k)   /* the line piece k of block bi is on */
{
    const struct rl_block *lb = &v->L.b[bi];
    int i;
    for (i = 0; i < lb->nl; i++)
        if (k >= lb->l[i].first && k < lb->l[i].first + lb->l[i].n)
            return &lb->l[i];
    return NULL;
}

static void scroll_to_piece(struct rview *v, int bi, int k)
{
    const struct rl_line *ln = line_of(v, bi, k);
    int y;
    if (!ln)
        return;
    y = rl_top(&v->L, bi) + ln->y;
    if (y < v->sb.pos)
        v->sb.pos = y;
    else if (y + ln->h > v->sb.pos + v->sb.page)
        v->sb.pos = y + ln->h - v->sb.page;
    gui_sb_clamp(&v->sb);
}

static int link_ok(const struct rview *v)
{
    return v->link_b >= 0 && v->link_b < v->L.n && v->link_p >= 0 && v->link_p < v->L.b[v->link_b].np;
}

/* The next link's first piece after the link reached (back: before it), as rich.c went through its pieces: 1, or 0
   none left (the link then none). */
static int next_link(struct rview *v, int back)
{
    struct rlay *L = &v->L;
    int bi = v->link_b, k = v->link_p;
    if (bi < 0) {                               /* (none reached: from the start, or nothing back) */
        if (back)
            return 0;
        bi = 0, k = -1;
    }
    for (;;) {
        k += back ? -1 : 1;
        while (bi >= 0 && bi < L->n && (k < 0 || k >= L->b[bi].np)) {
            bi += back ? -1 : 1;
            if (bi >= 0 && bi < L->n)
                k = back ? L->b[bi].np - 1 : 0;
        }
        if (bi < 0 || bi >= L->n)
            return 0;
        if (piece_link(v, bi, k) && (k == 0 || L->b[bi].p[k - 1].run != L->b[bi].p[k].run)) {
            v->link_b = bi, v->link_p = k;
            return 1;
        }
    }
}

static int rv_event(struct gui_widget *w, struct gui_ev *e)
{
    struct rview *v = RV(w);
    int block, at, bk, k;
    place(v, 1);
    if (e->type != GUI_EV_KEY && gui_sb_event(w, &v->sb, e, 16)) {
        v->at_end = v->sb.pos + v->sb.page >= v->total;
        gui_damage(w);
        return 1;
    }
    switch (e->type) {
    case GUI_EV_PRESS:
        if (e->button != 1 || !has_doc(v))
            return 1;
        gui_focus(w);
        if (!hit(v, e->x, e->y, &block, &at, &bk, &k)) {
            v->sel_on = 0;
            gui_damage(w);
            return 1;
        }
        if (k >= 0 && piece_link(v, bk, k)) {
            v->link_b = bk, v->link_p = k;
            activate(v, bk, k);
            gui_damage(w);
            return 1;
        }
        if (v->doc && v->doc->b[block].kind == GUI_RB_DETAILS) {
            v->doc->b[block].open = !v->doc->b[block].open;   /* the summary pressed: open or closed */
            rdoc_mark_held(v->doc, block);
            v->sel_on = 0;
            gui_damage(w);
            return 1;
        }
        v->sel_on = 1, v->dragging = 1;
        v->sa_block = v->sb_block = block, v->sa_at = v->sb_at = at;
        gui_damage(w);
        return 1;
    case GUI_EV_MOVE:
        if (v->dragging && hit(v, e->x, e->y, &block, &at, &bk, &k)) {
            v->sb_block = block, v->sb_at = at;
            gui_damage(w);
        }
        return 1;
    case GUI_EV_RELEASE:
        v->dragging = 0;
        if (v->sel_on && v->sa_block == v->sb_block && v->sa_at == v->sb_at)
            v->sel_on = 0;
        gui_damage(w);
        return 1;
    case GUI_EV_WHEEL:
        v->sb.pos -= e->wheel * 48;
        gui_sb_clamp(&v->sb);
        v->at_end = v->sb.pos + v->sb.page >= v->total;
        gui_damage(w);
        return 1;
    case GUI_EV_FOCUS:
    case GUI_EV_BLUR:
        gui_damage_focus(w);                    /* (its link's ring: 2026-12-19) */
        return 1;
    case GUI_EV_KEY:
        break;
    default:
        return 0;
    }
    if (e->mods & GLOS_MOD_ALT)
        return 0;
    if (e->mods & GLOS_MOD_CTRL) {
        if (e->ch == 3) {                       /* Ctrl+C */
            char *t = gui_richview_text(w, 1);
            if (t) {
                gui_clip_set(t, strlen(t));
                free(t);
            }
            return 1;
        }
        if ((e->key == GUI_K_ENTER || e->key == GUI_K_KPENTER) && link_ok(v)) {
            activate(v, v->link_b, v->link_p);  /* (Ctrl+Enter: the link the app's, with Ctrl held: the Web Reader's
                                                   new tab, 2026-12-11) */
            return 1;
        }
        if (e->ch == 1 && blocks(v)) {          /* Ctrl+A */
            v->sel_on = 1, v->sa_block = 0, v->sa_at = 0, v->sb_block = blocks(v) - 1, v->sb_at = 1 << 30;
            gui_damage(w);
            return 1;
        }
        return 0;
    }
    switch (e->key) {
    case GUI_K_UP: v->sb.pos -= 16; break;
    case GUI_K_DOWN: v->sb.pos += 16; break;
    case GUI_K_PGUP: v->sb.pos -= v->sb.page - 16; break;
    case GUI_K_PGDN: v->sb.pos += v->sb.page - 16; break;
    case GUI_K_HOME: v->sb.pos = 0; break;
    case GUI_K_END: v->sb.pos = v->total; break;
    case GUI_K_TAB:                             /* the next link (Shift: the one before); none left: on to the next
                                                   widget */
        if (next_link(v, (e->mods & GLOS_MOD_SHIFT) != 0)) {
            scroll_to_piece(v, v->link_b, v->link_p);
            gui_damage(w);
            return 1;
        }
        v->link_b = v->link_p = -1;
        gui_damage(w);
        return 0;
    case GUI_K_ENTER:
    case GUI_K_KPENTER:
        if (link_ok(v)) {
            activate(v, v->link_b, v->link_p);
            return 1;
        }
        return 0;
    default:
        return 0;
    }
    gui_sb_clamp(&v->sb);
    v->at_end = v->sb.pos + v->sb.page >= v->total;
    gui_damage(w);
    return 1;
}

static void rv_measure(struct gui_widget *w, int *pw, int *ph) { (void)w, *pw = 300, *ph = 200; }

static void rv_destroy(struct gui_widget *w)
{
    struct rview *v = RV(w);
    if (v->src)
        v->src->drop(v);
    gui_rdoc_free(v->doc);
    rl_free(&v->L);
    free(v->link_text), free(v->tint), free(v->buf);
}

static const struct gui_class rv_class = { "richview", GUI_C_FOCUS, rv_draw, rv_event, rv_measure, NULL, rv_destroy };

/* (2026-12-19, gui_damage_focus) A rich text view's look by the focus: the ring round the link Tab reached (rv_draw's
   one use of the focus), as its lines are laid out now; none: nothing. Damaged whole, the Help viewer's and the Web
   Reader's page was drawn again, every line of it, at each menu or dialog opened and closed and as Tab came into it
   or left it. */
static int rv_focus_damage(struct gui_widget *w)
{
    struct rview *v = RV(w);
    const struct rl_line *ln;
    const struct rl_piece *p;
    if (w->cls != &rv_class)                    /* (another class: none of v read) */
        return 0;
    if (!w->win || !has_doc(v) || !link_ok(v) || v->L.b[v->link_b].p[v->link_p].kind != P_TEXT)
        return 1;
    p = &v->L.b[v->link_b].p[v->link_p];
    if ((ln = line_of(v, v->link_b, v->link_p)) != NULL) {
        const struct gfx_font *f = piece_font(v, v->link_b, p);
        struct gfx_rect fr = { w->r.x + p->x - 1, w->r.y - v->sb.pos + rl_top(&v->L, v->link_b) + ln->y + ln->h - f->height - 1,
                               p->w + 2, f->height };
        struct gfx_rect in = { w->r.x + 1, w->r.y + 1, w->r.w - GUI_SB - 1, w->r.h - 2 };
        if (gfx_rect_cut(&fr, &in))
            gui_damage_rect(w->win, &fr);
    }
    return 1;
}

struct gui_widget *gui_richview(struct gui_widget *parent)
{
    struct rview *v = (struct rview *)gui_new(parent, &rv_class, sizeof *v);
    gui_focus_damage_add(rv_focus_damage);
    v->link_b = v->link_p = -1;
    v->act_block = v->act_run = -1;
    return &v->w;
}

void gui_richview_set(struct gui_widget *w, struct gui_rdoc *doc)
{
    struct rview *v = RV(w);
    if (v->src)
        v->src->drop(v);
    if (v->doc != doc)
        gui_rdoc_free(v->doc);
    v->doc = doc;
    rv_reset(v);
    gui_damage(w);
}

struct gui_rdoc *gui_richview_doc(struct gui_widget *w) { return RV(w)->doc; }

/* The document grew or changed: what changed laid out again (rdoc.c's marks) before it is next drawn, what of it
   looks otherwise damaged. */
void gui_richview_changed(struct gui_widget *w)
{
    struct rview *v = RV(w);
    if (!link_ok(v))
        v->link_b = v->link_p = -1;
    rv_changed(v);
}

void gui_richview_tight(struct gui_widget *w, int on)   /* its blocks a pixel apart: lines of a log, not paragraphs */
{
    RV(w)->tight = on != 0;
    RV(w)->L.width = 0;
    gui_damage(w);
}

void gui_richview_follow(struct gui_widget *w, int on)  /* kept at the end as the document grows */
{
    RV(w)->follow = on != 0;
    RV(w)->at_end = 1;
    gui_damage(w);
}

const char *gui_richview_link(struct gui_widget *w) { return RV(w)->link_text ? RV(w)->link_text : ""; }

/* (2026-11-23) The link last activated: where its words are in the window (its first piece shown, scrolled
   into the view if it was out of it). */
int gui_richview_link_place(struct gui_widget *w, struct gfx_rect *r)
{
    struct rview *v = RV(w);
    struct rl_block *lb;
    int i, k;
    if (!v->doc || v->act_block < 0 || v->act_block >= v->doc->n)
        return 0;
    place(v, 1);
    if (v->act_block >= v->L.n)
        return 0;
    lb = &v->L.b[v->act_block];
    for (i = 0; i < lb->nl; i++)
        for (k = lb->l[i].first; k < lb->l[i].first + lb->l[i].n; k++)
            if (lb->p[k].kind == P_TEXT && lb->p[k].run == v->act_run) {
                scroll_to_piece(v, v->act_block, k);
                r->x = v->w.r.x + lb->p[k].x, r->y = v->w.r.y + rl_top(&v->L, v->act_block) + lb->l[i].y - v->sb.pos;
                r->w = lb->p[k].w, r->h = lb->l[i].h;
                gui_damage(w);
                return 1;
            }
    return 0;
}

/* ... its words (out: room bytes at most, with the 0): their length, 0 if none */
int gui_richview_link_words(struct gui_widget *w, char *out, int room)
{
    struct rview *v = RV(w);
    struct rrun *r;
    if (room <= 0)
        return 0;
    out[0] = 0;
    if (!v->doc || v->act_block < 0 || v->act_block >= v->doc->n || v->act_run < 0 || v->act_run >= v->doc->b[v->act_block].nrun)
        return 0;
    r = &v->doc->b[v->act_block].run[v->act_run];
    snprintf(out, (size_t)room, "%.*s", r->len, r->text ? r->text : "");
    return (int)strlen(out);
}

/* Every link to `link`: its words replaced (a page made again: its fields show what was typed in them): how many. */
int gui_richview_set_words_of(struct gui_widget *w, const char *link, const char *text)
{
    struct rview *v = RV(w);
    int i, k, n = 0;
    if (!v->doc || !link)
        return 0;
    for (i = 0; i < v->doc->n; i++)
        for (k = 0; k < v->doc->b[i].nrun; k++) {
            struct rrun *r = &v->doc->b[i].run[k];
            char *t;
            if (!r->link || strcmp(r->link, link) || !(t = strdup(text ? text : "")))
                continue;
            free(r->text);
            r->text = t, r->len = (int)strlen(t);
            rdoc_mark(v->doc, i);
            n++;
        }
    if (n) {
        v->sel_on = 0;
        gui_damage(w);
    }
    return n;
}

/* ... and its words replaced (a form's field showing what was typed in it): laid out again. */
void gui_richview_set_link_words(struct gui_widget *w, const char *text)
{
    struct rview *v = RV(w);
    struct rrun *r;
    char *t;
    if (!v->doc || v->act_block < 0 || v->act_block >= v->doc->n || v->act_run < 0
        || v->act_run >= v->doc->b[v->act_block].nrun || !(t = strdup(text ? text : "")))
        return;
    r = &v->doc->b[v->act_block].run[v->act_run];
    free(r->text);
    r->text = t, r->len = (int)strlen(t);
    rdoc_mark(v->doc, v->act_block);
    v->sel_on = 0;
    gui_damage(w);
}

/* ---- (phase F) a place shown: a block (a link's #name), or what is found */

static void open_round(struct rview *v, int block)     /* a closed block round it opened (laid out again) */
{
    int p;
    if (!v->doc)
        return;
    for (p = v->doc->b[block].parent; p >= 0; p = v->doc->b[p].parent)
        if (!v->doc->b[p].open)
            v->doc->b[p].open = 1, rdoc_mark_held(v->doc, p);
}

/* The line block's byte at is on (the block's first where none is), its top put `above` pixels under the view's;
   or, with above -1, scrolled only as far as it takes to show it. */
static void scroll_to_at(struct rview *v, int block, int at, int above)
{
    struct rl_block *lb;
    int i, k, best = -1, y;
    place(v, 1);
    if (block < 0 || block >= v->L.n)
        return;
    lb = &v->L.b[block];
    for (i = 0; i < lb->nl; i++) {
        if (best < 0)
            best = i;
        for (k = lb->l[i].first; k < lb->l[i].first + lb->l[i].n; k++)
            if (lb->p[k].kind == P_TEXT && lb->p[k].at <= at)
                best = i;
    }
    if (best < 0)
        return;
    y = rl_top(&v->L, block) + lb->l[best].y;
    if (above >= 0)
        v->sb.pos = y - above;
    else if (y < v->sb.pos)
        v->sb.pos = y - 16;
    else if (y + lb->l[best].h > v->sb.pos + v->sb.page)
        v->sb.pos = y + lb->l[best].h - v->sb.page + 16;
    gui_sb_clamp(&v->sb);
    v->at_end = v->sb.pos + v->sb.page >= v->total;
    gui_damage(&v->w);
}

int gui_richview_show(struct gui_widget *w, int block)
{
    struct rview *v = RV(w);
    if (v->src)
        place(v, 1);
    if (!has_doc(v) || block < 0 || block >= blocks(v))
        return -1;
    open_round(v, block);
    scroll_to_at(v, block, 0, MARGIN);
    return 0;
}

static char *block_text(const struct rblock *b, int *len)     /* a block's runs as one text (malloc'd) */
{
    int r, n = 0;
    char *t;
    for (r = 0; r < b->nrun; r++)
        n += b->run[r].len;
    if (!(t = malloc((size_t)n + 1)))
        return NULL;
    for (n = 0, r = 0; r < b->nrun; r++)
        memcpy(t + n, b->run[r].text, (size_t)b->run[r].len), n += b->run[r].len;
    t[n] = 0;
    *len = n;
    return t;
}

static int searched(struct rview *v, int bi)   /* (a picture's block isn't: its words aren't shown) */
{
    return v->src || !(v->doc->b[bi].kind == GUI_RB_IMAGE && v->doc->b[bi].px);
}

static char *text_of(struct rview *v, int bi, int *len)
{
    return v->src ? v->src->text(v, bi, len) : block_text(&v->doc->b[bi], len);
}

int gui_richview_pos(struct gui_widget *w) { return RV(w)->sb.pos; }

int gui_richview_tint(struct gui_widget *w, const char *what, unsigned flags)
{
    struct rview *v = RV(w);
    int bi, room = 0, n = 0, nb;
    free(v->tint), v->tint = NULL, v->ntint = 0;
    gui_damage(w);
    if (v->src)
        place(v, 1);
    if (!has_doc(v) || !what || !*what)
        return 0;
    for (bi = 0, nb = blocks(v); bi < nb && n < 2000; bi++) {
        int len = 0, from = 0, r;
        char *t;
        struct gui_found f;
        if (!searched(v, bi))
            continue;
        if (!(t = text_of(v, bi, &len)))
            break;
        while (from <= len && n < 2000 && (r = gui_match(what, flags, t, len, from, &f)) != 0) {
            if (r < 0) {
                free(t), free(v->tint), v->tint = NULL;
                return -1;
            }
            if (n == room) {
                int more = room ? room * 2 : 32;
                struct rtint *m = realloc(v->tint, (size_t)more * sizeof *m);
                if (!m) {                       /* (no memory: those found so far, and no more) */
                    free(t);
                    v->ntint = n;
                    return n;
                }
                v->tint = m, room = more;
            }
            v->tint[n].block = bi, v->tint[n].a = f.start, v->tint[n].b = f.end, n++;
            from = f.end > f.start ? f.end : f.start + 1;
        }
        free(t);
    }
    v->ntint = n;
    return n;
}

void gui_richview_set_pos(struct gui_widget *w, int pos)
{
    struct rview *v = RV(w);
    place(v, 1);
    v->sb.pos = pos;
    gui_sb_clamp(&v->sb);
    v->at_end = v->sb.pos + v->sb.page >= v->total;
    gui_damage(w);
}

int gui_richview_chosen(struct gui_widget *w, int *from, int *to)
{
    struct rview *v = RV(w);
    int b0, a0, b1, a1;
    if (!has_doc(v) || !v->sel_on)
        return -1;
    sel_range(v, &b0, &a0, &b1, &a1);
    if (from)
        *from = a0;
    if (to)
        *to = a1;
    return b0;
}

int gui_richview_find(struct gui_widget *w, const char *what, unsigned flags, int back)
{
    struct rview *v = RV(w);
    int b0, a0, b1, a1, start, k, n;
    if (v->src)
        place(v, 1);
    n = blocks(v);
    if (!has_doc(v) || !n || !what || !*what)
        return 0;
    if (v->sel_on) {
        sel_range(v, &b0, &a0, &b1, &a1);
    } else {
        b0 = b1 = back ? n - 1 : 0;
        a0 = a1 = back ? 0x7FFFFFFF : 0;
        if (!back)
            a0 = a1 = -1;                       /* (nothing chosen: a match at the very start counts) */
    }
    start = back ? b0 : b1;
    for (k = 0; k <= n; k++) {                  /* (round the end once: back to the start block's other part) */
        int bi = back ? ((start - k) % n + n) % n : (start + k) % n, len = 0, from, r;
        char *t;
        struct gui_found f;
        if (!searched(v, bi))
            continue;
        if (!(t = text_of(v, bi, &len)))
            return 0;
        if (back)
            from = k == 0 ? (a0 < len ? a0 : len) : len + 1;
        else
            from = k == 0 ? (a1 < 0 ? 0 : a1 > len ? len : a1) : 0;
        r = gui_match(what, flags | (back ? GUI_FIND_BACK : 0), t, len, from, &f);
        if (r < 0) {
            free(t);
            return -1;
        }
        if (k == n && r > 0 && (back ? f.start < a0 : f.start >= a1))
            r = 0;                              /* (round the end: only what lies before the place it began) */
        free(t);
        if (r > 0) {
            open_round(v, bi);
            v->sel_on = 1, v->dragging = 0;
            v->sa_block = v->sb_block = bi, v->sa_at = f.start, v->sb_at = f.end;
            scroll_to_at(v, bi, f.start, -1);
            return 1;
        }
    }
    return 0;
}

/* The document's text, or what is chosen of it (chosen 1): a line a block, a tab between cells (malloc'd). */
char *gui_richview_text(struct gui_widget *w, int chosen)
{
    struct rview *v = RV(w);
    struct gui_rdoc *d = v->doc;
    size_t room = 256, n = 0;
    char *t = malloc(room);
    int b0 = 0, a0 = 0, b1, a1 = 0, i, r, nb;
    if (v->src)
        place(v, 1);
    nb = blocks(v), b1 = nb;
    if (!t || !has_doc(v))
        return t;
    if (chosen) {
        if (!v->sel_on) {
            t[0] = 0;
            return t;
        }
        sel_range(v, &b0, &a0, &b1, &a1);
    }
    for (i = b0; i < nb && i <= b1; i++) {
        int at = 0, nr = d ? d->b[i].nrun : 1, len = 0;
        char *pt = d ? NULL : v->src->text(v, i, &len);
        if (i == b1 && chosen && a1 == 0) {
            free(pt);
            break;
        }
        for (r = 0; r < nr; r++) {
            const char *rt = d ? d->b[i].run[r].text : pt ? pt : "";
            int rl = d ? d->b[i].run[r].len : pt ? len : 0, s0 = 0, s1 = rl;
            if (chosen && i == b0)
                s0 = a0 - at > 0 ? (a0 - at < rl ? a0 - at : rl) : 0;
            if (chosen && i == b1)
                s1 = a1 - at < rl ? (a1 - at > 0 ? a1 - at : 0) : rl;
            if (n + (size_t)(s1 - s0) + 4 > room) {
                char *nt;
                room = (n + (size_t)(s1 - s0) + 4) * 2;
                if (!(nt = realloc(t, room))) {
                    free(pt);
                    return t[n] = 0, t;
                }
                t = nt;
            }
            if (d && d->b[i].run[r].style & GUI_RS_CELL && r > 0)
                t[n++] = '\t';
            if (s1 > s0)
                memcpy(t + n, rt + s0, (size_t)(s1 - s0)), n += (size_t)(s1 - s0);
            at += rl;
        }
        free(pt);
        if (i < b1 || !chosen) {
            if (n + 3 > room) {
                char *nt = realloc(t, room * 2);
                if (!nt)
                    return t[n] = 0, t;
                t = nt, room *= 2;
            }
            t[n++] = '\r', t[n++] = '\n';
        }
    }
    t[n] = 0;
    return t;
}

/* ---- the chat view: the rich-text view's lines, kept to a limit, kept at the end as they come */
struct gui_widget *gui_chatview(struct gui_widget *parent, int limit)
{
    struct gui_widget *w = gui_richview(parent);
    gui_richview_set(w, gui_rdoc_new());
    gui_richview_follow(w, 1);
    RV(w)->limit = limit > 0 ? limit : 500;
    return w;
}

static void chat_trim(struct gui_widget *w)
{
    struct rview *v = RV(w);
    if (v->doc && v->limit && v->doc->n > v->limit) {
        int k = v->doc->n - v->limit;
        gui_rdoc_drop_first(v->doc, k);
        if (v->sel_on)                          /* (the choice moves with its blocks; gone with them, gone) */
            v->sa_block -= k, v->sb_block -= k, v->sel_on = v->sa_block >= 0 && v->sb_block >= 0;
        free(v->tint), v->tint = NULL, v->ntint = 0;
    }
    gui_richview_changed(w);
}

void gui_chat_line(struct gui_widget *w, const char *who, unsigned rgb, const char *text)
{
    struct rview *v = RV(w);
    struct gui_rdoc *d = v->doc, *m;
    int i;
    if (!d)
        return;
    gui_rdoc_block(d, GUI_RB_PARA, 0);
    if (who && who[0]) {
        gui_rdoc_colour(d, rgb);
        gui_rdoc_text(d, who, -1, GUI_RS_BOLD, NULL);
        gui_rdoc_text(d, ": ", 2, GUI_RS_BOLD, NULL);
        gui_rdoc_colour(d, GFX_NONE);
    }
    m = gui_markdown(text, -1, NULL, NULL);     /* (its text as Markdown's inline: the first block's runs) */
    if (m && m->n) {
        for (i = 0; i < m->b[0].nrun; i++) {
            struct rrun *r = &m->b[0].run[i];
            gui_rdoc_text(d, r->text, r->len, r->style, r->link);
        }
    }
    gui_rdoc_free(m);
    chat_trim(w);
}

void gui_chat_markdown(struct gui_widget *w, const char *md)  /* a message of several blocks */
{
    struct rview *v = RV(w);
    struct gui_rdoc *m = gui_markdown(md, -1, NULL, NULL);
    int i, k;
    if (!v->doc || !m) {
        gui_rdoc_free(m);
        return;
    }
    for (i = 0; i < m->n; i++) {                /* (its blocks, moved over) */
        struct rblock *b = &m->b[i];
        gui_rdoc_block(v->doc, b->kind, b->depth);
        if (b->kind == GUI_RB_IMAGE && v->doc->n)
            v->doc->b[v->doc->n - 1].px = b->px, v->doc->b[v->doc->n - 1].iw = b->iw, v->doc->b[v->doc->n - 1].ih = b->ih;
        for (k = 0; k < b->nrun; k++)
            gui_rdoc_text(v->doc, b->run[k].text, b->run[k].len, b->run[k].style, b->run[k].link);
    }
    gui_rdoc_free(m);
    chat_trim(w);
}
