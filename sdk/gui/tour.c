/* The tour (toolkit 2, step C8; docs/v1/toolkit-2.md, Widgets): Help's pages that point at a place on the screen,
 * one after another: a part of GLOS's shell (SHELL's POINT: the Start button, the task bar, the tray, the clock)
 * or a widget of the app's.
 *
 * Each step is a bubble beside its place (under it if there is room, else over it, else beside it), with a tab on
 * its edge towards the place, a heading, a few lines of text, "2 of 5", and Back, Next (Done on the last) and Close;
 * the place itself is framed in the accent colour. A step with no place has its bubble in the middle of the screen.
 * Enter is Next, Esc closes. The app hears how it ended (all of it, or closed at a step). A step may have a "Show
 * Me" button (2026-11-23: its `show`, the app's, opens the real thing; the tour stays where it is).
 *
 * (Parity plan S9) gui_tour2's steps have a picture each, under the heading. The bubble is laid out by the text's
 * size, not in pixels: its text wraps at two alphabets of the UI's font (some fifty characters), wider when the
 * picture or the buttons are, within the screen; its heading is a band in the accent's colours (a style by roles: it
 * follows the theme), bold and a size larger. Both forms' steps are read as the second's (`step_at`).
 *
 * A step's picture is the app's pixels (px), or one its `picture` function gives as the step is shown, in the screen's
 * own format if it likes (a 16-bit desktop's picture half a true-colour one's): asked for again at each showing, and
 * the app's to let go of at the next asking or when done is told, so an app keeps one picture at a time (Help: a
 * guide's pictures unpacked one by one). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "guiint.h"

#define TAB 10                          /* the tab's depth */
#define RING 3                          /* the frame round the place */
#define PAD 10                          /* round the bubble's text, picture and buttons */
#define EDGE 2                          /* the bubble's frame: two lines in the accent */

static struct {
    struct gui_window *owner, *bubble, *ring[4];
    const char *steps;                  /* the app's array (NULL: no tour showing), its elements stride bytes apart */
    unsigned stride;
    int v2;                             /* gui_tour2's steps (else gui_tour's) */
    int n, at, side;                    /* side: where the place is from the bubble: 0 above, 1 below, 2 left, 3 right,
                                           -1 none */
    struct gfx_rect place;
    int tab_at;                         /* the tab's middle, along the bubble's edge */
    void (*done)(int step, int finished);
    struct gui_widget *count, *back, *next;
    struct gui_tour_step2 st;           /* the step shown, as the second form */
    const unsigned *pic;                /* its picture as drawn (the app's, or fit), pw by ph; NULL: none ... */
    const struct gfx_surface *surf;     /* ... or the one its picture function gave (the app's), pw by ph of it */
    int pw, ph;
    unsigned *fit;                      /* the app's picture made smaller to fit the screen (malloc'd), or NULL */
    int wrap;                           /* where its text wraps */
} T;

static void finish(int finished);

/* Step i, as the second form (gui_tour's steps have no picture). */
static void step_at(int i, struct gui_tour_step2 *o)
{
    const char *p = T.steps + (size_t)i * T.stride;
    if (T.v2) {
        memcpy(o, p, sizeof *o);
        return;
    }
    {
        const struct gui_tour_step *s = (const struct gui_tour_step *)(const void *)p;
        memset(o, 0, sizeof *o);
        o->size = sizeof *o;
        o->title = s->title, o->text = s->text, o->point = s->point, o->at = s->at, o->show = s->show;
    }
}

/* The bytes the character at p takes, as gfx's UTF-8 reader takes them (kernel/gfx/font.c's utf8: a byte that
   begins no whole sequence is a character of its own; p ends with a 0, which no sequence holds). */
static int char_bytes(const unsigned char *p)
{
    unsigned c = p[0], need = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0, k;
    if (c < 0xC2 || c > 0xF4)
        return 1;
    for (k = 1; k <= need; k++)
        if ((p[k] & 0xC0) != 0x80)
            return 1;
    return (int)need + 1;
}

/* The text in lines no wider than width (drawn when s is given); the height it takes. (perf11, 2026-12-19) Each
   line's width as it grows is the whole characters' so far plus what the bytes of the one under way measure (a
   sequence cut short is measured as gfx_text_width would measure the line cut there): the same breaks as measuring
   the line from its start at each byte, which cost the square of its length (the tour's text at two alphabets'
   width: some 1,300 characters measured a line, again at each layout and drawing). */
static int wrap(struct gfx_surface *s, int x, int y, int width, const char *text, unsigned rgb)
{
    const char *p = text;
    int h = 0;
    while (p && *p) {
        int n = 0, cut = -1, at = 0, whole = 0, len = char_bytes((const unsigned char *)p);
        while (p[n] && p[n] != '\n') {
            if (p[n] == ' ')
                cut = n;
            if (whole + gfx_text_width(gui_font, p + at, n + 1 - at) > width && cut > 0)
                break;
            n++;
            if (n == at + len) {                /* (the character done: its width kept, the next begun) */
                whole += gfx_text_width(gui_font, p + at, len);
                at = n;
                len = p[n] ? char_bytes((const unsigned char *)p + n) : 1;
            }
        }
        if (p[n] && p[n] != '\n' && cut > 0)
            n = cut;
        if (s)
            gfx_text(s, x, y + h, gui_font, p, n, rgb);
        h += gui_font->height + 2;
        p += n;
        while (*p == ' ' || *p == '\n')
            p++;
    }
    return h;
}

/* ---- the bubble's own drawing: its frame, the tab, the text and the picture (the heading and the buttons are
   widgets) */
static void text_draw(struct gui_widget *w, struct gfx_surface *s)
{
    wrap(s, w->r.x, w->r.y, T.wrap, T.st.text, GUI_TEXT);
}

static void text_measure(struct gui_widget *w, int *pw, int *ph)
{
    (void)w;
    *pw = T.wrap;
    *ph = wrap(NULL, 0, 0, T.wrap, T.st.text, 0);
}

static const struct gui_class text_class = { "tourtext", 0, text_draw, NULL, text_measure, NULL, NULL };

/* A picture function's surface: copied as it is when it is in the surface's format, else a row at a time through
   its colours (gfx_image dithers them at 8 bits). */
static void surf_draw(struct gfx_surface *s, int x, int y)
{
    unsigned row[256];
    int i, j, k, n;
    if (!memcmp(&s->fmt, &T.surf->fmt, sizeof s->fmt)) {
        gfx_blit(s, x, y, T.surf, 0, 0, T.pw, T.ph);
        return;
    }
    for (j = 0; j < T.ph; j++)
        for (i = 0; i < T.pw; i += n) {
            n = T.pw - i < 256 ? T.pw - i : 256;
            for (k = 0; k < n; k++)
                row[k] = gfx_rgb(&T.surf->fmt, gfx_get(T.surf, i + k, j));
            gfx_image(s, x + i, y + j, row, n, 1, (unsigned)n);
        }
}

static void pic_draw(struct gui_widget *w, struct gfx_surface *s)      /* framed, in the middle of its row */
{
    int x = w->r.x + (w->r.w - T.pw - 2) / 2;
    if (!T.pic && !T.surf)
        return;
    gfx_frame(s, x, w->r.y, T.pw + 2, T.ph + 2, GUI_LINE);
    if (T.surf)
        surf_draw(s, x + 1, w->r.y + 1);
    else
        gfx_image(s, x + 1, w->r.y + 1, T.pic, T.pw, T.ph, (unsigned)T.pw);
}

static void pic_measure(struct gui_widget *w, int *pw, int *ph)
{
    (void)w;
    *pw = T.pw + 2;
    *ph = T.ph + 2;
}

static const struct gui_class pic_class = { "tourpicture", 0, pic_draw, NULL, pic_measure, NULL, NULL };

static void frame_draw(struct gui_widget *w, struct gfx_surface *s)     /* the bubble's root: border and tab */
{
    struct gfx_rect r = w->r;
    int i, m = T.tab_at;
    if (!GUI_CLEAR(w))                          /* (transparent: what is beneath, parity plan S2) */
        gfx_fill(s, r.x, r.y, r.w, r.h, GUI_FACE);
    if (T.side == 0)
        r.y += TAB, r.h -= TAB;
    else if (T.side == 1)
        r.h -= TAB;
    else if (T.side == 2)
        r.x += TAB, r.w -= TAB;
    else if (T.side == 3)
        r.w -= TAB;
    gfx_frame(s, r.x, r.y, r.w, r.h, GUI_MARK);
    gfx_frame(s, r.x + 1, r.y + 1, r.w - 2, r.h - 2, GUI_MARK);
    for (i = 0; i < TAB; i++) {                 /* the tab: a triangle in the accent from the edge to the place */
        switch (T.side) {
        case 0: gfx_fill(s, w->r.x + m - i, w->r.y + TAB - i, 2 * i + 1, 1, GUI_MARK); break;
        case 1: gfx_fill(s, w->r.x + m - i, w->r.y + w->r.h - TAB + i - 1, 2 * i + 1, 1, GUI_MARK); break;
        case 2: gfx_fill(s, w->r.x + TAB - i, w->r.y + m - i, 1, 2 * i + 1, GUI_MARK); break;
        case 3: gfx_fill(s, w->r.x + w->r.w - TAB + i - 1, w->r.y + m - i, 1, 2 * i + 1, GUI_MARK); break;
        }
    }
}

static struct gfx_rect inner(struct gui_widget *w)    /* inside the border, less the tab */
{
    struct gfx_rect r = { w->r.x + EDGE, w->r.y + EDGE, w->r.w - 2 * EDGE, w->r.h - 2 * EDGE };
    if (T.side == 0)
        r.y += TAB, r.h -= TAB;
    else if (T.side == 1)
        r.h -= TAB;
    else if (T.side == 2)
        r.x += TAB, r.w -= TAB;
    else if (T.side == 3)
        r.w -= TAB;
    return r;
}

static void frame_layout(struct gui_widget *w)
{
    struct gfx_rect r = inner(w);
    if (w->first)
        gui_place(w->first, r.x, r.y, r.w, r.h);
}

static const struct gui_class frame_class = { "tourframe", 0, frame_draw, NULL, NULL, frame_layout, NULL };

/* The heading's band: the accent's colours by role (so it follows the theme, and a contrast theme keeps it), bold and
   a size larger, padded; the toolkit's own style (style.c's, which links no resources' styles), kept. */
static struct gui_style *band_style(void)
{
    static struct gui_style *s;
    if (!s && (s = gui_style_make()) != NULL) {
        gui_style_colour(s, GLOS_ROLE_FACE, GUI_STYLE_ROLE(GLOS_ROLE_MARK));
        gui_style_colour(s, GLOS_ROLE_FACE_TEXT, GUI_STYLE_ROLE(GLOS_ROLE_MARK_TEXT));
        gui_style_font_set(s, GUI_FONT_BOLD, 1, 0);
        gui_style_padding(s, PAD, 3, PAD, 3);
    }
    return s;
}

/* ---- where the step's place is */
static int place_of(const struct gui_tour_step2 *st, struct gfx_rect *r)
{
    struct glos_point p;
    int ox, oy;
    if (st->point) {
        memset(&p, 0, sizeof p);
        if (glos_point((unsigned)st->point, &p) != 0 || p.w <= 0)
            return 0;
        r->x = p.x, r->y = p.y, r->w = p.w, r->h = p.h;
        return 1;
    }
    if (st->at && st->at->win && gui_origin(st->at->win, &ox, &oy) == 0 && !(st->at->flags & GUI_HIDDEN)) {
        r->x = ox + st->at->r.x, r->y = oy + st->at->r.y, r->w = st->at->r.w, r->h = st->at->r.h;
        return 1;
    }
    return 0;
}

static void screen_size(int *w, int *h)
{
    struct glos_point p;
    memset(&p, 0, sizeof p);
    if (glos_point(GLOS_POINT_WORK, &p) == 0 && p.w > 0)
        *w = p.x + p.w, *h = p.y + p.h;
    else
        *w = 640, *h = 480;
    if (glos_point(GLOS_POINT_BAR, &p) == 0 && p.w > 0 && p.y + p.h > *h)
        *h = p.y + p.h;
}

static void close_rings(void)
{
    int i;
    for (i = 0; i < 4; i++)
        if (T.ring[i]) {
            gui_close_later(T.ring[i]);
            T.ring[i] = NULL;
        }
}

static void ring_draw(struct gui_widget *w, struct gfx_surface *s) { gfx_fill(s, w->r.x, w->r.y, w->r.w, w->r.h, GUI_MARK); }
static const struct gui_class ring_class = { "tourring", 0, ring_draw, NULL, NULL, NULL, NULL };

static void ring(int i, int x, int y, int w, int h)
{
    struct gui_widget *c;
    T.ring[i] = gui_window_at("", x, y, w, h, GUI_W_POPUP | GUI_W_BARE);
    T.ring[i]->owner = T.owner;
    c = gui_new(T.ring[i]->root, &ring_class, sizeof *c);
    gui_grow(c, 1);
    gui_show_nofocus(T.ring[i], x, y);
}

/* The format a picture function is asked for: the owner window's pixels' (the screen's), else true colour. */
static const struct gfx_fmt *screen_fmt(void)
{
    const struct gfx_fmt *f = T.owner ? &T.owner->back.fmt : NULL;
    if (f && (f->bpp == 8 || f->bpp == 16 || f->bpp == 32))
        return f;
    f = T.owner ? &T.owner->s.fmt : NULL;
    return f && (f->bpp == 8 || f->bpp == 16 || f->bpp == 32) ? f : &gfx_fmt888;
}

/* The step's picture as it is drawn: its own size, or made smaller (its shape kept) to the screen's width less 64
   and half its height; a picture function's, cut to that room. */
static void picture(int sw, int sh)
{
    int maxw = sw - 64 - 2 * (EDGE + PAD) - 2, maxh = sh / 2 - 2, w = T.st.pw, h = T.st.ph;
    free(T.fit);
    T.fit = NULL;
    T.pic = NULL;
    T.surf = NULL;
    T.pw = T.ph = 0;
    if (maxw < 16)
        maxw = 16;
    if (maxh < 16)
        maxh = 16;
    if (!T.st.px && T.st.picture) {             /* (asked for at each showing: the last one given is let go of) */
        const struct gfx_surface *g = T.st.picture(T.at, screen_fmt());
        if (g && g->pix && g->w > 0 && g->h > 0 && (g->fmt.bpp == 8 || g->fmt.bpp == 16 || g->fmt.bpp == 32)) {
            T.surf = g;
            T.pw = g->w < maxw ? g->w : maxw, T.ph = g->h < maxh ? g->h : maxh;
        }
        return;
    }
    if (!T.st.px || w < 1 || h < 1)
        return;
    if (w > maxw || h > maxh) {
        if ((long long)w * maxh > (long long)h * maxw)
            h = (int)((long long)h * maxw / w), w = maxw;
        else
            w = (int)((long long)w * maxh / h), h = maxh;
        w = w < 1 ? 1 : w, h = h < 1 ? 1 : h;
        if (!(T.fit = gui_picture_fit(T.st.px, T.st.pw, T.st.ph, GUI_PIC_STRETCH, w, h, 0)))
            return;
        T.pic = T.fit;
    } else {
        T.pic = T.st.px;
    }
    T.pw = w, T.ph = h;
}

static void step_on(struct gui_widget *b, int what);

static void show_step(void)
{
    struct gui_widget *box, *body, *band, *row, *frame;
    int has, sw, sh, bw, bh, x, y, mw, mh, most;
    char count[24];
    step_at(T.at, &T.st);
    has = place_of(&T.st, &T.place);
    close_rings();
    screen_size(&sw, &sh);
    picture(sw, sh);
    most = sw - 64 - 2 * (EDGE + PAD);          /* (the text's width: two alphabets, within the screen) */
    T.wrap = 2 * gfx_text_width(gui_font, "abcdefghijklmnopqrstuvwxyz", -1);
    T.wrap = T.wrap > most ? most : T.wrap;
    T.wrap = T.wrap < T.pw + 2 ? T.pw + 2 : T.wrap;
    if (!T.bubble) {                            /* one bubble for the whole tour: the keyboard stays in it */
        T.bubble = gui_window_at(GUI_T("Tour"), 0, 0, T.wrap + 2 * (EDGE + PAD), 100, GUI_W_TOOL | GUI_W_BARE);
        T.bubble->owner = T.owner;
        frame = gui_new(T.bubble->root, &frame_class, sizeof *frame);
        gui_grow(frame, 1);
    } else {
        frame = T.bubble->root->first;
        while (frame->first)
            gui_remove(frame->first);
    }
    box = gui_vbox(frame, 0, 0);
    band = gui_vbox(box, 0, 0);                 /* the heading, on its band */
    gui_set_style(band, band_style());
    gui_label(band, T.st.title ? T.st.title : "");
    body = gui_vbox(box, 8, PAD);
    if (T.pic || T.surf)
        gui_new(body, &pic_class, sizeof(struct gui_widget));
    gui_new(body, &text_class, sizeof(struct gui_widget));
    if (T.st.show) {                            /* (its own row: the buttons' row is full) */
        row = gui_hbox(body, 4, 0);
        gui_button(row, GUI_T("&Show Me"), step_on, 2);
    }
    row = gui_hbox(body, 4, 0);
    snprintf(count, sizeof count, GUI_T("%d of %d"), T.at + 1, T.n);
    T.count = gui_label(row, count);
    gui_space(row, 0, 0);
    T.back = gui_button(row, GUI_T("&Back"), step_on, -1);
    gui_enable(T.back, T.at > 0);
    T.next = gui_button(row, T.at + 1 < T.n ? GUI_T("&Next") : GUI_T("&Done"), step_on, 1);
    T.next->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Close"), step_on, 0)->flags |= GUI_CANCEL;
    gui_measure(box, &mw, &mh);                 /* (as wide as the widest of the text, the picture, the heading and
                                                   the buttons: the text wraps at that; as tall as they are) */
    if (mw - 2 * PAD > T.wrap) {
        T.wrap = mw - 2 * PAD;
        gui_measure(box, &mw, &mh);
    }
    bw = mw + 2 * EDGE, bh = mh + 2 * EDGE;
    T.side = -1;
    if (!has) {                                 /* nowhere to point: the middle */
        x = (sw - bw) / 2, y = (sh - bh) / 2;
    } else {
        int cx = T.place.x + T.place.w / 2, cy = T.place.y + T.place.h / 2;
        if (T.place.y + T.place.h + RING + bh + TAB <= sh)
            T.side = 0, bh += TAB, x = cx - bw / 2, y = T.place.y + T.place.h + RING;
        else if (T.place.y - RING - bh - TAB >= 0)
            T.side = 1, bh += TAB, x = cx - bw / 2, y = T.place.y - RING - bh;
        else if (T.place.x + T.place.w + RING + bw + TAB <= sw)
            T.side = 2, bw += TAB, x = T.place.x + T.place.w + RING, y = cy - bh / 2;
        else
            T.side = 3, bw += TAB, x = T.place.x - RING - bw, y = cy - bh / 2;
        x = x < 0 ? 0 : x + bw > sw ? sw - bw : x;
        y = y < 0 ? 0 : y + bh > sh ? sh - bh : y;
        T.tab_at = T.side <= 1 ? cx - x : cy - y;
        T.tab_at = T.tab_at < TAB + 4 ? TAB + 4 : T.tab_at > (T.side <= 1 ? bw : bh) - TAB - 4
                   ? (T.side <= 1 ? bw : bh) - TAB - 4 : T.tab_at;
        ring(0, T.place.x - RING, T.place.y - RING, T.place.w + 2 * RING, RING);
        ring(1, T.place.x - RING, T.place.y + T.place.h, T.place.w + 2 * RING, RING);
        ring(2, T.place.x - RING, T.place.y, RING, T.place.h);
        ring(3, T.place.x + T.place.w, T.place.y, RING, T.place.h);
    }
    if (!T.bubble->id) {
        T.bubble->gw.x = x, T.bubble->gw.y = y;
        gui_resize(T.bubble, bw, bh);
        T.bubble->focus = T.next;
        gui_show(T.bubble, 1);
    } else {
        gui_resize(T.bubble, bw, bh);
        glos_move(T.bubble->id, x, y);
        gui_relayout(T.bubble);
        gui_damage(T.bubble->root);
        gui_focus(T.next);
    }
}

static void step_on(struct gui_widget *b, int what)
{
    (void)what;
    if (b->id == 2) {                           /* Show Me: the app's, the bubble left as it is */
        if (T.steps && T.st.show)
            T.st.show(T.at);
        if (T.next)                             /* (Enter goes on with the tour again) */
            gui_focus(T.next);
    } else if (b->id == 0) {
        finish(0);
    } else if (b->id > 0 && T.at + 1 >= T.n) {
        finish(1);
    } else {
        T.at += b->id;
        show_step();
    }
}

static void finish(int finished)
{
    int at = T.at;
    void (*done)(int, int) = T.done;
    if (T.bubble)
        gui_close_later(T.bubble);
    T.bubble = NULL;
    close_rings();
    T.steps = NULL;
    free(T.fit);                                /* (the app's pictures are its own again once done is told) */
    T.fit = NULL;
    T.pic = NULL;
    T.surf = NULL;
    if (T.owner && gui_win_handle(T.owner))    /* (an MDI child's: its parent's window) */
        glos_focus(gui_win_handle(T.owner));
    if (done)
        done(at, finished);
}

static void start(struct gui_window *owner, const void *steps, unsigned stride, int v2, int n,
                  void (*done)(int step, int finished))
{
    T.owner = owner, T.steps = steps, T.stride = stride, T.v2 = v2, T.n = n, T.at = 0, T.done = done;
    show_step();
}

void gui_tour(struct gui_window *owner, const struct gui_tour_step *steps, int n, void (*done)(int step, int finished))
{
    if (T.steps)
        finish(0);
    if (!steps || n <= 0)
        return;
    start(owner, steps, sizeof *steps, 0, n, done);
}

int gui_tour2(struct gui_window *owner, const struct gui_tour_step2 *steps, int n, void (*done)(int step, int finished))
{
    int i;
    if (!steps || n <= 0 || steps[0].size < sizeof *steps)
        return -1;
    for (i = 0; i < n; i++) {                   /* (the array stepped through by its first one's size) */
        const struct gui_tour_step2 *s = (const struct gui_tour_step2 *)(const void *)((const char *)steps
                                                                                     + (size_t)i * steps[0].size);
        if (s->px && (s->pw < 1 || s->ph < 1 || s->pw > 16384 || s->ph > 16384))
            return -1;
    }
    if (T.steps)
        finish(0);
    start(owner, steps, steps[0].size, 1, n, done);
    return 0;
}

void gui_tour_end(void)
{
    if (T.steps)
        finish(0);
}
