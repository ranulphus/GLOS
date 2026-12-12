/* The present state, windows' generations and their visible rectangles (pstate.h). */
#include "pstate.h"

#define FNV_PRIME 0x100000001B3ull

static u64 fold(u64 h, u32 v)
{
    u32 i;
    for (i = 0; i < 4; i++, v >>= 8) {
        h ^= v & 0xFF;
        h *= FNV_PRIME;
    }
    return h;
}

static int cut(struct pstate_rect *r, const struct pstate_rect *by)
{
    s32 x0, y0, x1, y1;
    if (r->w <= 0 || r->h <= 0 || by->w <= 0 || by->h <= 0)
        return 0;
    x0 = r->x > by->x ? r->x : by->x;
    y0 = r->y > by->y ? r->y : by->y;
    x1 = r->x + r->w < by->x + by->w ? r->x + r->w : by->x + by->w;
    y1 = r->y + r->h < by->y + by->h ? r->y + r->h : by->y + by->h;
    if (x1 <= x0 || y1 <= y0)
        return 0;
    r->x = x0, r->y = y0, r->w = x1 - x0, r->h = y1 - y0;
    return 1;
}

static void grow(struct pstate_rect *r, const struct pstate_rect *by)  /* r becomes the bounding box of both */
{
    s32 x1 = r->x + r->w > by->x + by->w ? r->x + r->w : by->x + by->w;
    s32 y1 = r->y + r->h > by->y + by->h ? r->y + r->h : by->y + by->h;
    r->x = r->x < by->x ? r->x : by->x;
    r->y = r->y < by->y ? r->y : by->y;
    r->w = x1 - r->x, r->h = y1 - r->y;
}

struct emit {
    struct pstate_rect *out;
    u32 room, n;
    u64 *hash;
};

static void put(struct emit *e, s32 x, s32 y, s32 w, s32 h)
{
    if (e->n < e->room) {
        e->out[e->n].x = x, e->out[e->n].y = y, e->out[e->n].w = w, e->out[e->n].h = h;
    }
    e->n++;
    *e->hash = fold(fold(fold(fold(*e->hash, (u32)x), (u32)y), (u32)w), (u32)h);
}

u32 pstate_rects(struct pstate_scratch *sc, const struct pstate_rect *content, const struct pstate_rect *screen,
                 const struct pstate_rect *over, u32 n, struct pstate_rect *out, u32 room, u64 *hash)
{
    struct pstate_rect r = *content;
    struct emit e = { out, room, 0, hash };
    u32 i, j, k, no = 0, ny = 0, nspan, npend = 0;
    s32 py0 = 0, py1 = 0;

    if (!cut(&r, screen))
        return 0;
    for (i = 0; i < n; i++) {                   /* what lies over it, within it */
        struct pstate_rect o = over[i];
        if (!cut(&o, &r))
            continue;
        if (no < PSTATE_OVER)
            sc->over[no++] = o;
        else
            grow(&sc->over[PSTATE_OVER - 1], &o);
    }
    /* The bands: between each two of the rows where something begins or ends. */
    sc->ys[ny++] = r.y;
    sc->ys[ny++] = r.y + r.h;
    for (i = 0; i < no; i++) {
        sc->ys[ny++] = sc->over[i].y;
        sc->ys[ny++] = sc->over[i].y + sc->over[i].h;
    }
    for (i = 1; i < ny; i++) {                  /* (sorted, a few dozen at most) */
        s32 v = sc->ys[i];
        for (j = i; j > 0 && sc->ys[j - 1] > v; j--)
            sc->ys[j] = sc->ys[j - 1];
        sc->ys[j] = v;
    }
    for (i = j = 0; i < ny; i++)
        if (!j || sc->ys[i] != sc->ys[j - 1])
            sc->ys[j++] = sc->ys[i];
    ny = j;
    for (k = 0; k + 1 < ny; k++) {
        s32 y0 = sc->ys[k], y1 = sc->ys[k + 1], at = r.x;
        u32 ncut = 0, same;
        for (i = 0; i < no; i++) {              /* what covers the band (all of its rows: every edge is a band's) */
            const struct pstate_rect *o = &sc->over[i];
            if (o->y <= y0 && o->y + o->h >= y1) {
                s32 a = o->x, b = o->x + o->w;
                for (j = ncut; j > 0 && sc->cut[j - 1][0] > a; j--)
                    sc->cut[j][0] = sc->cut[j - 1][0], sc->cut[j][1] = sc->cut[j - 1][1];
                sc->cut[j][0] = a, sc->cut[j][1] = b;
                ncut++;
            }
        }
        for (i = nspan = 0; i < ncut; i++) {    /* the gaps between them */
            if (sc->cut[i][0] > at) {
                sc->span[nspan][0] = at, sc->span[nspan][1] = sc->cut[i][0];
                nspan++;
            }
            if (sc->cut[i][1] > at)
                at = sc->cut[i][1];
        }
        if (at < r.x + r.w) {
            sc->span[nspan][0] = at, sc->span[nspan][1] = r.x + r.w;
            nspan++;
        }
        same = npend == nspan && py1 == y0;
        for (i = 0; i < nspan && same; i++)
            same = sc->span[i][0] == sc->pend[i][0] && sc->span[i][1] == sc->pend[i][1];
        if (same) {                             /* the band above's spans: one rectangle with it */
            py1 = y1;
            continue;
        }
        for (i = 0; i < npend; i++)
            put(&e, sc->pend[i][0], py0, sc->pend[i][1] - sc->pend[i][0], py1 - py0);
        for (i = 0; i < nspan; i++)
            sc->pend[i][0] = sc->span[i][0], sc->pend[i][1] = sc->span[i][1];
        npend = nspan, py0 = y0, py1 = y1;
    }
    for (i = 0; i < npend; i++)
        put(&e, sc->pend[i][0], py0, sc->pend[i][1] - sc->pend[i][0], py1 - py0);
    return e.n;
}

u64 pstate_hash(const struct pstate_view *v, u32 n_rects, u64 rects_hash)
{
    u64 h = PSTATE_HASH0;
    h = fold(fold(fold(fold(h, (u32)v->content.x), (u32)v->content.y), (u32)v->content.w), (u32)v->content.h);
    h = fold(fold(fold(fold(h, v->shown), v->surf_offset), v->surf_pitch), (u32)v->surf_w);
    h = fold(fold(fold(fold(h, (u32)v->surf_h), v->surf_format), v->taken), n_rects);
    return fold(fold(h, (u32)rects_hash), (u32)(rects_hash >> 32));
}

struct pstate_win *pstate_win(struct pstate *ps, u32 id, u32 app, int make)
{
    struct pstate_win *free_ = 0;
    u32 i;
    for (i = 0; i < PSTATE_WINDOWS; i++) {
        if (ps->w[i].id == id && id)
            return ps->w[i].app == app ? &ps->w[i] : 0;
        if (!ps->w[i].id && !free_)
            free_ = &ps->w[i];
    }
    if (!make || !free_ || !id)
        return 0;
    free_->id = id, free_->app = app;
    free_->gen = 0, free_->hash = 0, free_->drawn = 0, free_->seen = 0, free_->w = free_->h = 0, free_->bpp = 0;
    free_->fmt = 0, free_->sent = 0;
    return free_;
}

u32 pstate_gen(struct pstate_win *pw, u64 hash)
{
    if (!pw->gen || pw->hash != hash) {
        pw->hash = hash;
        if (!++pw->gen)
            pw->gen = 1;
    }
    return pw->gen;
}

int pstate_again(const struct pstate_win *pw, u32 drawn) { return !pw->seen || pw->drawn != drawn; }

int pstate_same(const struct pstate_win *pw, u32 gen_in) { return gen_in && gen_in == pw->gen && gen_in == pw->sent; }

void pstate_sent(struct pstate_win *pw) { pw->sent = pw->gen; }

u32 pstate_fmt(struct pstate_win *pw, u32 now)
{
    if (!pw->fmt)
        pw->fmt = now;
    return pw->fmt;
}

int pstate_fmt_ok(const struct pstate *ps, u32 app, u32 now)
{
    u32 i;
    for (i = 0; i < PSTATE_WINDOWS; i++)
        if (ps->w[i].id && ps->w[i].app == app && ps->w[i].fmt && ps->w[i].fmt != now)
            return 0;
    return 1;
}

void pstate_win_gone(struct pstate *ps, u32 id)
{
    u32 i;
    for (i = 0; i < PSTATE_WINDOWS; i++)
        if (ps->w[i].id == id)
            ps->w[i].id = 0;
}

void pstate_app_gone(struct pstate *ps, u32 app)
{
    u32 i;
    for (i = 0; i < PSTATE_WINDOWS; i++)
        if (ps->w[i].app == app)
            ps->w[i].id = 0, ps->w[i].app = 0;
}

int pstate_begin(struct pstate *ps, u32 app, u32 win, u32 gen, u32 drawn, u32 now)
{
    if (ps->state != PS_NONE)
        return PS_E_SHUT;
    ps->state = PS_OPEN;
    ps->app = app, ps->win = win, ps->gen = gen, ps->start = now, ps->drawn = drawn;
    return 0;
}

int pstate_end(struct pstate *ps, u32 app, u32 win, u32 gen)
{
    struct pstate_win *pw;
    if (ps->state == PS_NONE || ps->app != app)
        return PS_E_NONE;
    if (ps->state != PS_OPEN || ps->win != win)
        return PS_E_OTHER;
    if (ps->gen != gen)
        return PS_E_GEN;
    if ((pw = pstate_win(ps, win, app, 0)) != 0) {
        pw->seen = 1;
        pw->drawn = ps->drawn;              /* (nothing drew it meanwhile: the screen was the app's) */
    }
    ps->state = PS_NONE;
    return 0;
}

int pstate_abort(struct pstate *ps, u32 app)
{
    if (ps->state != PS_OPEN || (app && ps->app != app))
        return 0;
    ps->state = PS_SETTLING;
    return 1;
}

void pstate_settled(struct pstate *ps)
{
    if (ps->state == PS_SETTLING)
        ps->state = PS_NONE;
}

int pstate_expired(const struct pstate *ps, u32 now)
{
    return ps->state == PS_OPEN && (s32)(now - ps->start) >= (s32)PSTATE_LIMIT;
}

int pstate_shut(const struct pstate *ps) { return ps->state != PS_NONE; }

int pstate_holds(const struct pstate *ps, u32 app) { return ps->state != PS_NONE && ps->app == app; }
