/* Apps' windows (kernel/include/desk.h; PRD §10; the API's WIN and DRAW): the
 * window functions of the API, on the app's own thread, and what the
 * desktop does to an app's window.
 *
 * A window's pixels are the manager's memory (whole pages: mm_win_alloc),
 * mapped into the app as well, so it draws in them itself and says where
 * (GLOS_FN_PRESENT). The mapping is made and undone on the app's thread, in
 * its own address space, and only there. The manager may give a window new
 * pixels behind the app's back: the user gave it another size, the screen
 * got another format. The app is told (KEV_RESIZE) and asks where they
 * are now; until it has, it draws in the old ones, which nothing shows any
 * more, but which stay its own to write on: memory an app has mapped is
 * never given to anyone else (`pins`). It lets go of them at its next call
 * here, and at its end. */
#include <string.h>

#include "kapi.h"
#include "app.h"
#include "deskint.h"
#include "dpmi.h"
#include "io.h"
#include "display.h"
#include "kcfg.h"
#include "keymap.h"
#include "kprintf.h"
#include "mgadisp.h"
#include "mm.h"
#include "present.h"
#include "timer.h"

/* Pixels an app has mapped. */
struct pin {
    void *mem;                                  /* 0: free */
    u32 bytes;
    struct app *a;
    u32 lin;                                    /* where, in the app */
    u8 stale;                                   /* no window's any more: to be let go of and freed */
};
static struct pin pins[96];

static struct pin *pin_of(const void *mem)
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(pins); i++)
        if (pins[i].mem == mem)
            return &pins[i];
    return 0;
}

int deskapp_keep(void *mem)
{
    struct pin *p = pin_of(mem);
    if (p)
        p->stale = 1;
    return p != 0;
}

/* On the app's thread: what it has mapped and no window has. */
static void let_go(struct app *a)
{
    u32 i;
    for (i = 0; i < ARRAY_SIZE(pins); i++)
        if (pins[i].mem && pins[i].a == a && pins[i].stale) {
            phys_unmap(pins[i].lin);
            mm_win_free(pins[i].mem, pins[i].bytes);
            pins[i].mem = 0;
        }
}

/* On the app's thread: where it has the window's pixels, mapped now if they
   weren't. 0, or a GLOS_E_. */
static int map(struct app *a, const struct wm_window *w, u32 *lin)
{
    struct pin *p = pin_of(w->mem);
    u32 bytes = w->store.pitch * (u32)w->store.h;
    if (p) {
        *lin = p->lin;
        return 0;
    }
    if (!(p = pin_of(0)) || win_map(w->mem, bytes, lin) != 0)
        return GLOS_E_MEMORY;
    p->mem = w->mem;
    p->bytes = bytes;
    p->a = a;
    p->lin = *lin;
    p->stale = 0;
    return 0;
}

static struct wm_window *own(struct wm *m, const struct app *a, u32 id)
{
    struct wm_window *w = wm_find(m, id);
    return w && w->owner == a ? w : 0;
}

static void describe(const struct wm *m, const struct wm_window *w, u32 lin, struct kwindow *g)
{
    memset(g, 0, sizeof *g);
    g->size = sizeof *g;
    g->bpp = m->fmt.bpp;
    g->rpos = m->fmt.rpos, g->rsize = m->fmt.rsize;
    g->gpos = m->fmt.gpos, g->gsize = m->fmt.gsize;
    g->bpos = m->fmt.bpos, g->bsize = m->fmt.bsize;
    if (!w) {
        g->w = m->w;
        g->h = m->h;
        return;
    }
    g->id = w->id;
    {                                           /* (1.2: the client area's corner) */
        struct gfx_rect c;
        wm_client(m, w, &c);
        g->x = c.x;
        g->y = c.y;
    }
    g->w = w->store.w;
    g->h = w->store.h;
    g->flags = (w->flags & WF_FIXED ? KWIN_FIXED : 0u) | (w->flags & WF_FRAME ? 0u : KWIN_BARE)
             | (w->flags & WF_POPUP ? KWIN_POPUP : 0u) | (w->flags & WF_DESKTOP ? KWIN_DESKTOP : 0u);
    memcpy(g->title, w->title, sizeof g->title < sizeof w->title ? sizeof g->title : sizeof w->title);
    g->title[sizeof g->title - 1] = 0;
    g->pixels = lin;
    g->pitch = w->store.pitch;
}

/* ---- the API's functions (app/api.c): 0, or a GLOS_E_ */

int desk_win_create(struct app *a, struct kwindow *g)
{
    struct wm *m;
    struct wm_window *w;
    u32 lin, flags = (g->flags & (KWIN_BARE | KWIN_POPUP | KWIN_DESKTOP) ? 0u : WF_FRAME)
                   | (g->flags & KWIN_FIXED ? WF_FIXED : 0u) | (g->flags & KWIN_POPUP ? WF_POPUP | WF_TOPMOST : 0u)
                   | (g->flags & KWIN_DESKTOP ? WF_DESKTOP | WF_FIXED : 0u);
    s32 x = g->x, y = g->y;
    int r;
    if (g->w < 1 || g->h < 1 || g->w > 4096 || g->h > 4096)
        return GLOS_E_ARGUMENT;
    g->title[sizeof g->title - 1] = 0;
    m = desk_lock();
    let_go(a);
    if (g->flags & KWIN_DESKTOP) {          /* the shell's desktop (M9): the screen less the task bar, one */
        struct wm_window *o;
        for (o = m->top; o; o = o->below)
            if (o->flags & WF_DESKTOP) {
                desk_unlock();
                return GLOS_E_ARGUMENT;
            }
        x = 0, y = 0;
        g->w = m->w;
        g->h = m->h - (m->bar ? m->bar->frame.h : 0);
    } else if (g->flags & KWIN_ANYWHERE) {         /* down and right of the last, a few times, then from the top again; */
        s32 fw = g->w + (flags & WF_FRAME ? 2 * m->look.border : 0);    /* up and left as far as it takes to be */
        s32 fh = g->h + (flags & WF_FRAME ? 3 * m->look.border + m->look.title_h : 0);     /* on the screen (M9) */
        s32 room = m->h - (m->bar ? m->bar->frame.h : 0);
        x = 24 + (s32)(m->next_id % 8) * 24;
        y = 16 + (s32)(m->next_id % 8) * 24;
        if (x + fw > m->w)
            x = m->w - fw > 0 ? m->w - fw : 0;
        if (y + fh > room)
            y = room - fh > 0 ? room - fh : 0;
    }
    if (!(w = wm_create(m, x, y, g->w, g->h, g->title, flags, a))) {
        desk_unlock();
        return GLOS_E_MEMORY;
    }
    if ((r = map(a, w, &lin)) != 0)
        wm_destroy(m, w);
    else
        describe(m, w, lin, g);
    desk_unlock();
    return r;
}

int desk_win_close(struct app *a, u32 id)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    if (w) {
        wm_destroy(m, w);
        desk_refocus(m);
    }
    let_go(a);                                  /* (its pixels, which wm_destroy() left to this) */
    desk_unlock();
    return w ? 0 : GLOS_E_HANDLE;
}

int desk_win_title(struct app *a, u32 id, const char *title)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    if (w)
        wm_title(m, w, title);
    desk_unlock();
    return w ? 0 : GLOS_E_HANDLE;
}

int desk_win_pixels(struct app *a, u32 id, struct kwindow *g)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    u32 lin;
    int r = GLOS_E_HANDLE;
    let_go(a);
    if (w && (r = map(a, w, &lin)) == 0)
        describe(m, w, lin, g);
    desk_unlock();
    return r;
}

int desk_win_present(struct app *a, u32 id, const struct krect *r)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    struct gfx_rect part;
    if (w && r) {
        part.x = r->x, part.y = r->y, part.w = r->w, part.h = r->h;
        wm_damage(m, w, &part);
    } else if (w) {
        wm_damage(m, w, 0);
    }
    desk_unlock();
    return w ? 0 : GLOS_E_HANDLE;
}

/* (2.43) Several rectangles at once (PRESENT_RECTS): one lock, one unlock, so one composer turn for them all. n 0: the
   window's checked, nothing damaged. */
int desk_win_present_rects(struct app *a, u32 id, const struct krect *r, u32 n)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    struct gfx_rect part;
    u32 i;
    for (i = 0; w && i < n; i++) {
        part.x = r[i].x, part.y = r[i].y, part.w = r[i].w, part.h = r[i].h;
        wm_damage(m, w, &part);
    }
    desk_unlock();
    return w ? 0 : GLOS_E_HANDLE;
}

int desk_win_vram(struct app *a, u32 id, u32 off, u32 pitch, int *shown)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    struct gfx_surface s;
    u32 bpp_b = m->fmt.bpp / 8u;
    int r = 0;
    if (!w) {
        r = GLOS_E_HANDLE;
    } else if (off == 0xFFFFFFFFu) {
        wm_ext(m, w, 0);
    } else if (m->fmt.bpp != 16 || m->fmt.gsize != 6 || !mga_desktop_card()) {
        r = GLOS_E_NO_GPU;                      /* (GLOS_CAP_GLWIN: the app's pixels are RGB565; the desktop's card,
                                                   also while another program's session has it, as the capability) */
    } else if ((off & 63) || (pitch & 63) || pitch < (u32)w->store.w * bpp_b
               || !mga_app_block(app_id(a), off, pitch * (u32)(w->store.h - 1) + (u32)w->store.w * bpp_b, 0, 0)) {
        r = GLOS_E_ARGUMENT;                    /* (only its own blocks) */
    } else {
        gfx_init(&s, mga_vram_ptr(off), w->store.w, w->store.h, pitch, &m->fmt);
        s.dev = display_vram_dev(s.pix);
        wm_ext(m, w, &s);
        *shown = desk_scan_swap(m, w);          /* (a full-screen window shown by the display itself: at once) */
    }
    desk_unlock();
    return r;
}

/* What presents' ENDs left (kernel/wm/present.c), applied by the next holder of the manager: a window's pixels
   the block its app named, in the format its fronts have (another than the screen's after a depth change: the
   composer converts; quiet: the screen shows them already, nothing to compose), a window or the pointer to be
   drawn again (a present ended other than by END). */
void deskapp_fronts(struct wm *m)
{
    struct present_front e;
    while (present_front_take(&e)) {
        struct wm_window *w = wm_find(m, e.win);
        if (!w || !w->owner || app_id(w->owner) != e.app)
            continue;
        if (e.how & PF_SET) {
            void *p = present_front_ptr(e.app, e.off, e.pitch, w->store.w, w->store.h, e.bpp);
            struct gfx_surface s;
            if (p) {
                gfx_init(&s, p, w->store.w, w->store.h, e.pitch, e.bpp == 16 ? &gfx_fmt565 : &gfx_fmt888);
                s.dev = display_vram_dev(s.pix);
                if (e.how & PF_QUIET)
                    wm_ext_shown(m, w, &s);
                else
                    wm_ext(m, w, &s);
                w->presents = 1;
            } else {
                e.how |= PF_DAMAGE;             /* (its size changed meanwhile, or the block went: as it is) */
            }
        }
        if (e.how & PF_DAMAGE)
            wm_damage(m, w, 0);
        if (e.how & PF_POINTER)
            wm_pointer_again(m);
    }
}

void desk_app_vram_gone(struct app *a, u32 off, u32 bytes)
{
    struct wm *m = desk_lock();
    struct wm_window *w;
    for (w = m->bottom; w; w = w->above)
        if (w->owner == a && w->has_ext) {
            /* (12-31: by the present card's own mapping, which a front's pixels are in, present_front_ptr: the
               Matrox's base was 0 on any other card, so no window let go of a block given back) */
            u32 at = (u32)((u8 *)w->ext.pix - (u8 *)present_vram_ptr(0));
            if (at >= off && at - off < bytes)
                wm_ext(m, w, 0);
        }
    desk_unlock();
}

int desk_win_focus(struct app *a, u32 id)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    if (w)
        wm_set_focus(m, w);
    desk_unlock();
    return w ? 0 : GLOS_E_HANDLE;
}

void desk_screen(struct kwindow *g)
{
    struct wm *m = desk_lock();
    describe(m, 0, 0, g);
    desk_unlock();
}

/* ---- what the desktop does to an app's window */

static void told(struct wm_window *w, u32 type)
{
    struct kevent e;
    memset(&e, 0, sizeof e);
    e.type = type;
    e.window = w->id;
    e.x = w->store.w;
    e.y = w->store.h;
    app_event(w->owner, &e);
}

int deskapp_resize(struct wm *m, struct wm_window *w, s32 cw, s32 ch)
{
    if (cw == w->store.w && ch == w->store.h)
        return 0;
    if (wm_resize(m, w, cw, ch) != 0)
        return -1;
    if (wm_state_of(w) == WS_NORMAL && !(w->flags & (WF_EMBED | WF_POPUP | WF_DESKTOP))) {
        /* (2026-11-30, N6e: the Terminal refitted for a Hercules picture ran off the screen's right edge) a window
           an app grows past the work area's right or bottom edge is moved back onto it, as far as it fits; and
           where it was before, once it fits there again (its app's size given back: the same box as before),
           unless it has been moved since */
        struct gfx_rect a;
        s32 x = w->frame.x, y = w->frame.y;
        wm_work(m, &a);
        if (w->pulled && (x != w->pulled_to_x || y != w->pulled_to_y))
            w->pulled = 0;                      /* (moved since: where it is now is its own) */
        if (w->pulled && w->pulled_from_x + w->frame.w <= a.x + a.w && w->pulled_from_y + w->frame.h <= a.y + a.h) {
            x = w->pulled_from_x, y = w->pulled_from_y;
            w->pulled = 0;
        }
        if (x + w->frame.w > a.x + a.w)
            x = a.x + a.w - w->frame.w;
        if (y + w->frame.h > a.y + a.h)
            y = a.y + a.h - w->frame.h;
        x = x < a.x ? a.x : x;
        y = y < a.y ? a.y : y;
        if (x != w->frame.x || y != w->frame.y) {
            if (!w->pulled && (x < w->frame.x || y < w->frame.y))
                w->pulled_from_x = w->frame.x, w->pulled_from_y = w->frame.y, w->pulled = 1;
            wm_move(m, w, x, y);
            if (w->pulled)
                w->pulled_to_x = x, w->pulled_to_y = y;
        }
    }
    if (w->owner)
        told(w, KEV_RESIZE);
    return 0;
}

int deskapp_state(struct wm *m, struct wm_window *w, int state)
{
    s32 cw = w->store.w, ch = w->store.h;
    int was = wm_state_of(w);
    if (wm_state(m, w, state) != 0)
        return -1;
    if (w->owner && (cw != w->store.w || ch != w->store.h))
        told(w, KEV_RESIZE);
    if (w->owner && wm_state_of(w) != was) {
        struct kevent e;
        memset(&e, 0, sizeof e);
        e.type = DESK_EV_STATE;
        e.window = w->id;
        e.key = (unsigned)wm_state_of(w);
        app_event(w->owner, &e);
    }
    return 0;
}

/* ---- for API 2.0 (app/api2win.c): on the app's thread; 0, or a GLOS_E_ */

int desk_win_new(struct app *a, const struct desk_new *n, u32 *id)
{
    struct wm *m;
    struct wm_window *w, *o;
    s32 x = n->x, y = n->y, cw = n->w, ch = n->h;
    u32 lin;
    int r;
    if (cw < 1 || ch < 1 || cw > 4096 || ch > 4096)
        return GLOS_E_ARGUMENT;
    m = desk_lock();
    let_go(a);
    if (n->parent && !own(m, a, n->parent)) {
        desk_unlock();
        return GLOS_E_ARGUMENT;
    }
    if (n->desktop) {                           /* the shell's: the work area, one */
        struct gfx_rect work;
        for (o = m->top; o; o = o->below)
            if (o->flags & WF_DESKTOP) {
                desk_unlock();
                return GLOS_E_ARGUMENT;
            }
        wm_work(m, &work);
        x = y = 0, cw = work.w, ch = work.h;
    } else if (n->anywhere) {                   /* (as desk_win_create) */
        struct gfx_rect work;
        s32 fw = cw + (n->wf & WF_FRAME ? 2 * m->look.border : 0);
        s32 fh = ch + (n->wf & WF_FRAME ? 3 * m->look.border + m->look.title_h : 0);
        wm_work(m, &work);
        x = 24 + (s32)(m->next_id % 8) * 24;
        y = 16 + (s32)(m->next_id % 8) * 24;
        if (x + fw > m->w)
            x = m->w - fw > 0 ? m->w - fw : 0;
        if (y + fh > work.h)
            y = work.h - fh > 0 ? work.h - fh : 0;
    }
    if (!(w = wm_create(m, x, y, cw, ch, n->title, n->wf, a))) {
        desk_unlock();
        return GLOS_E_MEMORY;
    }
    w->tag = n->tag;
    w->parent = n->parent;
    if ((r = map(a, w, &lin)) != 0)
        wm_destroy(m, w);
    else
        *id = w->id;
    desk_unlock();
    return r;
}

/* (A window shown inside another's does not take the keyboard by being shown: its host has it until the user
   presses inside. A program slow to draw shows its window after its host took it in and took the keyboard back,
   and the host's keys were then the program's: gate 24's "preview" on the 486's profile, 2026-11-20.) */
int desk_win_state(struct app *a, u32 id, int state, int focus)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    int r = 0;
    if (!w) {
        r = GLOS_E_HANDLE;
    } else if (state == -1) {
        int was = wm_state_of(w);
        wm_show(m, w, 0);
        desk_refocus(m);
        (void)was;
    } else {
        if (state == -2) {                      /* as it last was */
            if (w->flags & WF_MIN)
                r = deskapp_state(m, w, WS_UNMIN);
            else
                wm_show(m, w, 1);
        } else if (state == WS_MIN) {
            wm_show(m, w, 1);                   /* (a hidden one minimised: its button is there) */
            r = deskapp_state(m, w, WS_MIN);
        } else {
            if (!(w->flags & (WF_SHOWN | WF_MIN)))
                wm_show(m, w, 1);
            r = deskapp_state(m, w, state);
        }
        if (r)
            r = GLOS_E_MEMORY;
        else if (state == WS_MIN)
            desk_refocus(m);
        else if (focus && !(w->flags & WF_EMBED))
            wm_set_focus(m, w);
    }
    /* The pixels of its old size are not let go of here: the app learns of its new size by an event, and may
       draw into the old ones until then (Fall Line's View, Full Screen, 2026-11-23: a page fault in Loop A, the
       old pixels unmapped before its next frame). They go when it asks where its pixels are (desk_win_pixels),
       or makes or closes a window, or ends. */
    desk_unlock();
    return r;
}

int desk_win_place(struct app *a, u32 id, int move, s32 x, s32 y, int size, s32 cw, s32 ch)
{
    struct wm *m;
    struct wm_window *w;
    int r = 0;
    if (size && (cw < 1 || ch < 1 || cw > 4096 || ch > 4096))
        return GLOS_E_ARGUMENT;
    m = desk_lock();
    if (!(w = own(m, a, id))) {
        r = GLOS_E_HANDLE;
    } else if (w->flags & WF_PLACED) {          /* the manager has it somewhere: this is where it goes back to */
        if (move)
            w->normal.x = x, w->normal.y = y;
        if (size)
            w->normal.w = cw, w->normal.h = ch;
    } else {
        if (size && deskapp_resize(m, w, cw, ch) != 0)
            r = GLOS_E_MEMORY;
        if (!r && move)
            wm_move(m, w, x, y);
    }
    let_go(a);
    desk_unlock();
    return r;
}

static void info(const struct wm *m, const struct wm_window *w, struct desk_info *o)
{
    struct gfx_rect c;
    memset(o, 0, sizeof *o);
    wm_client(m, w, &c);
    o->id = w->id, o->tag = w->tag, o->wf = w->flags, o->parent = w->parent;
    o->owner = w->owner;
    o->state = (w->flags & (WF_SHOWN | WF_MIN)) ? wm_state_of(w) : -1;
    o->focus = w == m->focus;
    o->x = w->frame.x, o->y = w->frame.y, o->w = w->store.w, o->h = w->store.h;
    o->cx = c.x, o->cy = c.y;
    o->min_w = w->min_w, o->min_h = w->min_h, o->max_w = w->max_w, o->max_h = w->max_h;
    o->step_w = w->step_w, o->step_h = w->step_h, o->base_w = w->base_w, o->base_h = w->base_h;
    o->cursor = w->cursor;
    o->flash = w->flash;
    o->progress = w->progress ? w->progress - 1 : -1;
    o->modified = w->modified;
    memcpy(o->help, w->help, sizeof o->help);
    memcpy(o->title, w->title, sizeof o->title);
}

int desk_win_info(struct app *a, u32 id, struct desk_info *out)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    if (w)
        info(m, w, out);
    desk_unlock();
    return w ? 0 : GLOS_E_HANDLE;
}

/* (2.40, "May we end?": kernel/app/endsess.c) The apps with a window, each once: those asked. */
u32 desk_owners(void **out, u32 max)
{
    struct wm *m = desk_lock();
    const struct wm_window *w;
    u32 n = 0, i;
    for (w = m->top; w; w = w->below) {
        if (w == m->bar || !w->owner)
            continue;
        for (i = 0; i < n && out[i] != w->owner; i++) ;
        if (i == n && n < max)
            out[n++] = w->owner;
    }
    desk_unlock();
    return n;
}

/* ... and whether one of an app's windows has a document not saved (WIN MODIFIED): silent, it's ASKING, not YES.
   (owner compared, not followed: an app ended meanwhile has no windows left) */
int desk_owner_modified(const void *owner)
{
    struct wm *m = desk_lock();
    const struct wm_window *w;
    int r = 0;
    for (w = m->top; w && !r; w = w->below)
        r = owner && w->owner == owner && w->modified;
    desk_unlock();
    return r;
}

u32 desk_win_list(struct desk_info *out, u32 max)
{
    struct wm *m = desk_lock();
    const struct wm_window *w;
    u32 n = 0;
    for (w = m->top; w; w = w->below) {
        if (w == m->bar)
            continue;
        if (n < max)
            info(m, w, &out[n]);
        n++;
    }
    desk_unlock();
    return n;
}

int desk_win_limit(struct app *a, u32 id, int which, s32 v)
{
    struct wm *m;
    struct wm_window *w;
    if (v < 0 || v > 4096)
        return GLOS_E_ARGUMENT;
    m = desk_lock();
    if ((w = own(m, a, id)) != 0) {
        if (which == 0) w->min_w = v;
        else if (which == 1) w->min_h = v;
        else if (which == 2) w->max_w = v;
        else if (which == 3) w->max_h = v;
        else if (which == 4) w->step_w = v;
        else if (which == 5) w->step_h = v;
        else if (which == 6) w->base_w = v;
        else w->base_h = v;
    }
    desk_unlock();
    return w ? 0 : GLOS_E_HANDLE;
}

int desk_win_cursor(struct app *a, u32 id, int shape)
{
    struct wm *m;
    struct wm_window *w;
    if (shape < 0 || shape > WC_CUSTOM)
        return GLOS_E_ARGUMENT;
    m = desk_lock();
    if ((w = own(m, a, id)) != 0) {
        if (shape == WC_CUSTOM && !w->cursor_img.w) {   /* (no picture of its own given yet) */
            desk_unlock();
            return GLOS_E_ARGUMENT;
        }
        w->cursor = (u8)shape;
    }
    desk_unlock();                              /* (the composer's turn gives the pointer its shape) */
    return w ? 0 : GLOS_E_HANDLE;
}

int desk_win_set(struct app *a, u32 id, int what, s32 v, const void *data, u32 len)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    int r = w ? 0 : GLOS_E_HANDLE;
    if (!w) {
        ;
    } else if (what == DW_TOPMOST) {
        wm_topmost(m, w, v != 0);
    } else if (what == DW_TASKBAR) {
        w->flags = v ? w->flags & ~(u32)WF_NOBAR : w->flags | WF_NOBAR;
        wm_bar_again(m);
    } else if (what == DW_FLASH) {
        w->flash = v && w != m->focus;          /* (the one with the focus has the attention) */
        wm_bar_again(m);
    } else if (what == DW_MODIFIED) {           /* (2.40) */
        if (v != 0 && v != 1)
            r = GLOS_E_ARGUMENT;
        else if (w->modified != (u8)v) {
            w->modified = (u8)v;
            wm_bar_again(m);
        }
    } else if (what == DW_PROGRESS) {
        if (v < -1 || v > 100)
            r = GLOS_E_ARGUMENT;
        else {
            w->progress = (u8)(v + 1);
            wm_bar_again(m);
        }
    } else if (what == DW_ICON) {
        if (len != 0 && len != sizeof w->icon)
            r = GLOS_E_ARGUMENT;
        else {
            w->has_icon = len != 0;
            if (len)
                memcpy(w->icon, data, sizeof w->icon);
            wm_frame_again(m, w);
        }
    } else if (what == DW_ICON_BIG) {
        if (len != 0 && len != 4096)
            r = GLOS_E_ARGUMENT;
        else if (len && !w->icon_big && !(w->icon_big = m->host.alloc(4096, WM_MEM_SMALL)))
            r = GLOS_E_MEMORY;
        else if (len)
            memcpy(w->icon_big, data, 4096);
        else if (w->icon_big) {
            m->host.free(w->icon_big, 4096, WM_MEM_SMALL);
            w->icon_big = 0;
        }
    } else if (what == DW_CURSOR_IMG) {
        const struct wm_cursor *c = data;
        if (len != sizeof *c || !c->w || !c->h || c->w > 32 || c->h > 32 || c->hx >= c->w || c->hy >= c->h)
            r = GLOS_E_ARGUMENT;
        else {
            w->cursor_img = *c;
            w->cursor = WC_CUSTOM;
        }
    } else if (what == DW_HELP) {
        if (len >= sizeof w->help)
            r = GLOS_E_ARGUMENT;
        else {
            memcpy(w->help, data, len);
            w->help[len] = 0;
        }
    }
    desk_unlock();
    return r;
}

int desk_win_icon_big(struct app *a, u32 id, u32 *out)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    int r = !w ? -1 : w->icon_big != 0;
    if (r > 0)
        memcpy(out, w->icon_big, 4096);
    desk_unlock();
    return r;
}

int desk_win_icon(struct app *a, u32 id, u32 *out)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    int r = !w ? -1 : w->has_icon;
    if (r > 0)
        memcpy(out, w->icon, sizeof w->icon);
    desk_unlock();
    return r;
}

int desk_win_focus_id(u32 id)
{
    struct wm *m = desk_lock();
    struct wm_window *w = wm_find(m, id);
    if (w && w != m->bar) {
        if (w->flags & WF_MIN)
            deskapp_state(m, w, WS_UNMIN);
        wm_set_focus(m, w);
    }
    desk_unlock();
    return w && w != m->bar ? 0 : GLOS_E_ARGUMENT;
}

int desk_win_drag(struct app *a, u32 id, int part)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    int r = !w ? GLOS_E_HANDLE : deskin_drag(m, w, part) != 0 ? DESK_E_REFUSED : 0;
    desk_unlock();
    return r;
}

void desk_work(s32 *x, s32 *y, s32 *w, s32 *h)
{
    struct wm *m = desk_lock();
    struct gfx_rect r;
    wm_work(m, &r);
    *x = r.x, *y = r.y, *w = r.w, *h = r.h;
    desk_unlock();
}

void deskapp_close(struct wm *m, struct wm_window *w)
{
    if (w->owner) {
        told(w, KEV_CLOSE);
    } else {
        wm_destroy(m, w);
        desk_refocus(m);
    }
}

void deskapp_screen(struct wm *m)
{
    struct wm_window *w;
    for (w = m->bottom; w; w = w->above)
        if (w->owner)
            told(w, KEV_RESIZE);
}

/* An app has ended, its address space gone already: its windows go, and
   the pixels it had mapped are free. On its thread, as it ends. */
void desk_app_gone(struct app *a)
{
    desk_password_gone(a);                      /* (N6g.6b step 7: a cut unlocking's dialog of its) */
    struct wm *m = desk_lock();
    struct wm_window *w, *next;
    u32 i;
    deskin_gone(a);
    for (i = 0; i < ARRAY_SIZE(pins); i++)
        if (pins[i].mem && pins[i].a == a) {
            if (pins[i].stale)
                mm_win_free(pins[i].mem, pins[i].bytes);
            pins[i].mem = 0;                    /* (a window's own: freed with the window, below) */
        }
    for (w = m->bottom; w; w = next) {
        next = w->above;
        if (w->owner == a)
            wm_destroy(m, w);
    }
    desk_refocus(m);
    desk_unlock();
}

/* Each turn of the desktop's thread: the windows of an app that isn't taking its events say so (their title bars,
   the pointer over them), and no longer when it does again. Not while apps are held (a session has the machine),
   nor for 5 seconds after. */
void deskapp_hung(struct wm *m)
{
    static u32 held_at;
    struct wm_window *w;
    u32 now = timer_ticks();
    int quiet = apps_paused();
    if (quiet)
        held_at = now ? now : 1;
    else if (held_at && now - held_at < 5 * 1024u)
        quiet = 1;
    for (w = m->bottom; w; w = w->above) {
        int hung = w->owner && !quiet && app_stalled(w->owner);
        if (hung != ((w->flags & WF_HUNG) != 0)) {
            w->flags ^= WF_HUNG;
            wm_frame_again(m, w);
            kprintf("GLOS-DESK window=%u app=%u %s\n", w->id, w->owner ? app_id(w->owner) : 0,
                    hung ? "not-answering" : "answering");
            if (desk_shell_app() && desk_shell_app() != w->owner)       /* (the shell is told: SHELL's event) */
                api2_shell_hung(desk_shell_app(), w->id, w->owner, hung);
        }
    }
}

int desk_win_capture(struct app *a, u32 id, int on)
{
    struct wm *m = desk_lock();
    struct wm_window *w = own(m, a, id);
    int r = !w ? GLOS_E_HANDLE : deskin_capture(m, w, on) != 0 ? DESK_E_REFUSED : 0;
    desk_unlock();
    return r;
}

void desk_keys(u8 down[64], u32 *mods, u32 *locks)
{
    desk_lock();
    deskin_keys(down, mods, locks);
    desk_unlock();
}

/* API 2.0's DRAW BLIT: the app's pixels, in a format of its own, into the window's (the screen's format) and to
   the screen. On the app's thread: its memory is read a row at a time. */
int desk_win_blit(struct app *a, u32 id, const struct desk_blit *b)
{
    static u8 row[4096 * 4];                    /* (the manager's lock is held: one at a time) */
    static u32 pal[256], lut[256];
    struct wm *m;
    struct wm_window *w;
    struct gfx_rect part;
    s32 x0 = b->x, y0 = b->y, sx = 0, sy = 0, cw = b->w, ch = b->h, y;
    u32 sb = b->fmt.bpp / 8u, i;
    int r = 0;
    if (b->fmt.bpp == 24 || !gfx_fmt_ok(&b->fmt) || b->w < 1 || b->h < 1 || b->w > 4096 || b->h > 4096
        || b->pitch < (u32)b->w * sb)           /* (an app's pixels 8, 16 or 32 bits, as the API has them: gfx's packed
                                                   24 is the ViRGE desktop's own since K5, not an app's format) */
        return GLOS_E_ARGUMENT;
    m = desk_lock();
    if (!(w = own(m, a, id))) {
        desk_unlock();
        return GLOS_E_HANDLE;
    }
    if (x0 < 0) sx = -x0, cw += x0, x0 = 0;     /* what of it lies in the client area */
    if (y0 < 0) sy = -y0, ch += y0, y0 = 0;
    if (x0 + cw > w->store.w) cw = w->store.w - x0;
    if (y0 + ch > w->store.h) ch = w->store.h - y0;
    if (cw > 0 && ch > 0) {
        const u32 *table = 0;
        if (b->fmt.bpp == 8 && b->palette) {    /* its own colours: each one's pixel on this screen */
            if (user_rd(b->ds, b->palette, pal, sizeof pal) != 0)
                r = GLOS_E_ARGUMENT;
            for (i = 0; i < 256 && !r; i++)
                lut[i] = m->fmt.bpp == 8 ? gfx_pal_nearest(pal[i] & 0xFFFFFF) : gfx_px(&m->fmt, pal[i] & 0xFFFFFF);
            table = lut;
        }
        if (w->store.dev)
            w->store.dev->sync(&w->store);      /* (an engine's work on these pixels done first) */
        for (y = 0; y < ch && !r; y++) {
            if (user_rd(b->ds, b->src + (u32)(sy + y) * b->pitch + (u32)sx * sb, row, (u32)cw * sb) != 0) {
                r = GLOS_E_ARGUMENT;
                break;
            }
            gfx_convert(&m->fmt, w->store.pix + (u32)(y0 + y) * w->store.pitch + (u32)x0 * (m->fmt.bpp / 8u), &b->fmt, row,
                        cw, table, x0, y0 + y);
        }
        part.x = x0, part.y = y0, part.w = cw, part.h = y;
        if (y > 0)
            wm_damage(m, w, &part);
    }
    desk_unlock();
    return r;
}

/* ---- API 2.0's CAPTURE: a window seen and driven from outside (api2cap.c says who may) */

int desk_win_who(u32 id, u32 *owner, s32 *w, s32 *h)
{
    struct wm *m = desk_lock();
    struct wm_window *win = wm_find(m, id);
    int r = win ? 0 : GLOS_E_HANDLE;
    if (win)
        *owner = win->owner ? app_id(win->owner) : 0, *w = win->store.w, *h = win->store.h;
    desk_unlock();
    return r;
}

int desk_win_rows(u32 id, s32 y, s32 n, s32 w, u8 *rgb)
{
    struct wm *m = desk_lock();
    struct wm_window *win = wm_find(m, id);
    const struct gfx_surface *s;
    s32 x, got = 0;
    u32 bytes;
    if (!win || win->store.w != w) {
        desk_unlock();
        return -1;
    }
    s = win->has_ext ? &win->ext : &win->store;        /* (what it shows: an app's own pixels in the card's memory) */
    bytes = s->fmt.bpp / 8u;                            /* (a presented window's front: its own format, 2.28) */
    if (s->dev)
        s->dev->sync((struct gfx_surface *)s);          /* (an engine's work on them done first) */
    for (; got < n && y + got < s->h; got++) {
        const u8 *p = s->pix + (u32)(y + got) * s->pitch;
        for (x = 0; x < w; x++, p += bytes) {
            u32 px = bytes == 1 ? p[0] : bytes == 2 ? (u32)(p[0] | p[1] << 8) : (u32)(p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24);
            u32 c = gfx_rgb(&s->fmt, px);
            *rgb++ = (u8)(c >> 16), *rgb++ = (u8)(c >> 8), *rgb++ = (u8)c;
        }
    }
    desk_unlock();
    return got;
}

int desk_win_key(u32 id, u32 key, int down, u32 mods)
{
    struct wm *m = desk_lock();
    struct wm_window *win = wm_find(m, id);
    struct kevent e;
    int r = win && win->owner ? 0 : GLOS_E_HANDLE;
    if (!r) {
        memset(&e, 0, sizeof e);
        e.type = KEV_KEY;
        e.window = id;
        e.key = key;
        e.ch = down ? keymap_char_in(kcfg_layout(), key, (mods & GLOS_MOD_SHIFT) != 0, (mods & GLOS_MOD_CTRL) != 0,
                                     (mods & GLOS_MOD_ALT) != 0, 0, 0, 0) : 0;
        e.mods = mods;
        e.down = (unsigned)(down != 0);
        app_event(win->owner, &e);
    }
    desk_unlock();
    return r;
}

int desk_win_mouse(u32 id, s32 x, s32 y, u32 buttons, u32 button, int down, u32 clicks)
{
    struct wm *m = desk_lock();
    struct wm_window *win = wm_find(m, id);
    struct kevent e;
    int r = win && win->owner ? 0 : GLOS_E_HANDLE;
    if (!r) {
        memset(&e, 0, sizeof e);
        e.type = KEV_MOUSE;
        e.window = id;
        e.x = x, e.y = y;
        e.buttons = buttons;
        e.key = button;
        e.down = (unsigned)(down != 0);
        e.ch = button && down ? (clicks ? clicks : 1) : 0;
        app_event(win->owner, &e);
    }
    desk_unlock();
    return r;
}

/* ---- API 2.0's EMBED: a window shown inside another app's (api2win.c says who may) */

/* One such window put where its host has it now, its app told of a new size; hidden while its host is, and its
   own window again once its host is gone. */
static void embed_fit(struct wm *m, struct wm_window *w)
{
    struct gfx_rect r;
    s32 cw, ch;
    int host_shown = 0;
    if (!wm_embed_where(m, w, &r, &host_shown)) {
        wm_unembed(m, w, &cw, &ch);
        deskapp_resize(m, w, cw, ch);
        return;
    }
    wm_move(m, w, r.x, r.y);
    deskapp_resize(m, w, r.w, r.h);
    if (!host_shown && (w->flags & WF_SHOWN)) {
        wm_show(m, w, 0);
        w->flags |= WF_WITH;
    } else if (host_shown && (w->flags & WF_WITH) && !(w->flags & WF_SHOWN)) {
        wm_show(m, w, 1);
    }
}

void deskapp_embeds(struct wm *m)
{
    struct wm_window *w;
    u32 ids[16], n = 0, i;
    for (w = m->bottom; w && n < 16; w = w->above)     /* (their numbers first: showing one changes the order) */
        if (w->flags & WF_EMBED)
            ids[n++] = w->id;
    for (i = 0; i < n; i++)
        if ((w = wm_find(m, ids[i])) != 0)
            embed_fit(m, w);
}

int desk_win_embed(struct app *a, u32 host, u32 child, const struct gfx_rect *at)
{
    struct wm *m = desk_lock();
    struct wm_window *h = own(m, a, host), *w = wm_find(m, child);
    s32 cw, ch;
    int r = 0;
    if (!h || !w || !w->owner) {
        r = GLOS_E_HANDLE;
    } else if (at) {
        int first = !(w->flags & WF_EMBED);
        if (wm_embed(m, w, h, at) != 0) {
            r = DESK_E_REFUSED;
        } else {
            embed_fit(m, w);
            /* (2.23) A window hidden as it is taken in is shown inside its host: at once, or with the host when
               that is next shown (hidden or minimised now: WF_WITH, which embed_fit turns into shown on the first
               desktop turn the host is). So a program whose window is only to be seen inside its host (a saver's
               preview) makes it hidden and leaves it so, and it is never seen at its own place first (the
               preview's flash, 2026-12-11). Not again on a later EMBED (the host's widget moved): a window its
               program has hidden since stays hidden. */
            if (first && !(w->flags & WF_SHOWN)) {
                if (h->flags & WF_SHOWN)
                    wm_show(m, w, 1);
                else
                    w->flags |= WF_WITH;
            }
        }
    } else if ((w->flags & WF_EMBED) && w->parent == h->id) {
        wm_unembed(m, w, &cw, &ch);
        deskapp_resize(m, w, cw, ch);
    } else {
        r = DESK_E_REFUSED;                     /* (not one of this window's) */
    }
    desk_unlock();
    return r;
}
