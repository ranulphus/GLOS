/* The window manager's core (kernel/include/wm.h; PRD §9.4; docs/graphics.md
 * §3).
 *
 * A window keeps its client area's pixels in a surface of its own, in the
 * screen's format: whoever owns the window draws there, and says where it
 * drew (wm_damage). The manager draws the rest, the title bar and border of
 * a framed window, straight onto the screen.
 *
 * The screen is made from the windows by the composer. `dirty` is what of
 * the screen is out of date: a region, added to by everything that changes
 * what is seen. wm_compose() draws each part of it once, from the top
 * window down: what a window covers of the region is drawn from that
 * window and taken out of the region, and what is left at the bottom is
 * desktop. Nothing is drawn and then drawn over, so nothing flickers,
 * though the manager draws on the screen itself. (If the region runs out of
 * room for its rectangles it can only say too much: that one time
 * everything in its bounds is drawn from the bottom up instead.) The
 * pointer goes on last, wherever the parts drawn touch it.
 *
 * Windows are in one list from the bottom up; those marked topmost (the
 * task bar) stay above the rest. The focus is one window or none: its title
 * bar shows it, and the task bar's button for it.
 *
 * The task bar is a window of the manager's own along the bottom: GLOS's
 * name, a button for every framed window, a note and the clock. */
#include "wm.h"
#include "wmmenu.h"


/* "Slate" (PRD Q5, the owner's choice of four): dark title bars and a dark
   task bar on a grey desktop, and orange for the window in front: its close
   box and its task-bar button. Every colour is one of the palette's cube. */
const struct wm_look wm_look_default = {
    1, 18, 10,
    0x666666,
    0x000000, 0x333333, 0xFFFFFF,
    0x999999, 0x333333,
    0xCC6633,
    0x333333, 0xFFFFFF, 0xCC6633, 0xFFFFFF,
    &gfx_font_ui, &gfx_font_bold,
    &gfx_font_small, 13,                /* (2026-12-14: a tool window's title: 9 px, 12 rows, and a row) */
    0xCCCCCC, 0xFFFFFF, 0x666666, 0x333333, 0x666666, GFX_NONE, 0x000000,  /* (the core's own, before a theme:
                                                   the host's tests') */
    { THEME_FRAME_FLAT, THEME_FILL_SOLID, 0, THEME_BEVEL_RAISED, 0, 0, THEME_FACE_SANS },
    0,
};

#define BAR_H     20                    /* the task bar's height */
#define BAR_NAME  bar_name(m)           /* its buttons start here, after the Start menu's button */
struct wm;
static s32 bar_name(const struct wm *m);
#define BAR_BTN   120                   /* a button's width at most */
#define BAR_RIGHT 110                   /* room for the note and the clock */
#define ICON_W    11
#define TRAY_W    20                    /* a tray icon's place: its 16 pixels and the gap */
#define TRAY_SHOWN 4                    /* tray icons on the bar at most: the rest behind its ^ (phase D, D1) */

/* The task bar's pictures, one bit a pixel: the Start menu's (three bars: a menu's mark, the owner's choice of
   2026-12-12; GLOS's mark of two windows until then), a window (a button's), and a line in use (beside the note). */
static const u8 ico_menu[11][2] = {
    { 0x00, 0x00 }, { 0xFF, 0xE0 }, { 0xFF, 0xE0 }, { 0x00, 0x00 }, { 0x00, 0x00 }, { 0xFF, 0xE0 },
    { 0xFF, 0xE0 }, { 0x00, 0x00 }, { 0x00, 0x00 }, { 0xFF, 0xE0 }, { 0xFF, 0xE0 },
};
static const u8 ico_win[9][2] = {
    { 0xFF, 0xE0 }, { 0xFF, 0xE0 }, { 0x80, 0x20 }, { 0x80, 0x20 }, { 0x80, 0x20 }, { 0x80, 0x20 },
    { 0x80, 0x20 }, { 0x80, 0x20 }, { 0xFF, 0xE0 },
};
static const u8 ico_link[7][2] = {
    { 0x01, 0x00 }, { 0xFF, 0x80 }, { 0x01, 0x00 }, { 0x00, 0x00 }, { 0x10, 0x00 }, { 0x3F, 0xE0 }, { 0x10, 0x00 },
};
/* The close box's cross, 10 by 10. */
static const u8 ico_cross[10][2] = {
    { 0x00, 0x00 }, { 0x00, 0x00 }, { 0x21, 0x00 }, { 0x12, 0x00 }, { 0x0C, 0x00 }, { 0x0C, 0x00 }, { 0x12, 0x00 },
    { 0x21, 0x00 }, { 0x00, 0x00 }, { 0x00, 0x00 },
};
#define PTR_W     12
#define PTR_H     19

/* The pointer: an arrow, its outline and its inside. */
static const u8 ptr_edge[PTR_H][2] = {
    { 0x80, 0x00 }, { 0xC0, 0x00 }, { 0xA0, 0x00 }, { 0x90, 0x00 }, { 0x88, 0x00 }, { 0x84, 0x00 }, { 0x82, 0x00 },
    { 0x81, 0x00 }, { 0x80, 0x80 }, { 0x80, 0x40 }, { 0x80, 0x20 }, { 0x83, 0xF0 }, { 0x92, 0x00 }, { 0xA9, 0x00 },
    { 0xC9, 0x00 }, { 0x84, 0x80 }, { 0x04, 0x80 }, { 0x02, 0x40 }, { 0x03, 0xC0 },
};
static const u8 ptr_fill[PTR_H][2] = {
    { 0x00, 0x00 }, { 0x00, 0x00 }, { 0x40, 0x00 }, { 0x60, 0x00 }, { 0x70, 0x00 }, { 0x78, 0x00 }, { 0x7C, 0x00 },
    { 0x7E, 0x00 }, { 0x7F, 0x00 }, { 0x7F, 0x80 }, { 0x7F, 0xC0 }, { 0x7C, 0x00 }, { 0x6C, 0x00 }, { 0x46, 0x00 },
    { 0x06, 0x00 }, { 0x03, 0x00 }, { 0x03, 0x00 }, { 0x01, 0x80 }, { 0x00, 0x00 },
};

/* The pointer's other shapes, drawn: X black, o white. (The up-and-down and the two slanted the other way are
   made from these; the four-way one is the two straight ones together.) */
static const char *const art_busy[] = {
    "XXXXXXXXXXXXX", "XXXXXXXXXXXXX", " XoooooooooX ", " XoooooooooX ", " XooXoXoXooX ", "  XooXoXooX  ", "   XooXooX   ",
    "    XoooX    ", "     XoX     ", "    XoooX    ", "   XoooooX   ", "  XoooXoooX  ", " XoooXoXoooX ", " XooXoXoXooX ",
    " XoXoXoXoXoX ", "XXXXXXXXXXXXX", "XXXXXXXXXXXXX",
};
static const char *const art_text[] = {
    "oooo oooo", "oXXXoXXXo", "ooooXoooo", "   oXo   ", "   oXo   ", "   oXo   ", "   oXo   ", "   oXo   ", "   oXo   ",
    "   oXo   ", "   oXo   ", "   oXo   ", "   oXo   ", "   oXo   ", "   oXo   ", "ooooXoooo", "oXXXoXXXo", "oooo oooo",
};
static const char *const art_hand[] = {
    "     XX          ", "    XooX         ", "    XooX         ", "    XooX         ", "    XooX         ",
    "    XooXXX       ", "    XooXooXXX    ", "    XooXooXooXX  ", "    XooXooXooXoX ", "XXX XooXooXooXooX",
    "XooXXoooooooooooX", "XoooXoooooooooooX", " XooXoooooooooooX", "  XoooooooooooooX", "  XoooooooooooooX",
    "   XooooooooooooX", "   XoooooooooooX ", "    XooooooooooX ", "    XooooooooooX ", "     XooooooooX  ",
    "     XooooooooX  ", "     XXXXXXXXXX  ",
};
static const char *const art_cross[] = {
    "       oXo       ", "       oXo       ", "       oXo       ", "       oXo       ", "       oXo       ",
    "       oXo       ", "       oXo       ", "ooooooooXoooooooo", "XXXXXXXXXXXXXXXXX", "ooooooooXoooooooo",
    "       oXo       ", "       oXo       ", "       oXo       ", "       oXo       ", "       oXo       ",
    "       oXo       ", "       oXo       ",
};
static const char *const art_ew[] = {
    "    oo     oo    ", "   oXo     oXo   ", "  oXXo     oXXo  ", " oXXXoooooooXXXo ", "oXXXXXXXXXXXXXXXo",
    " oXXXoooooooXXXo ", "  oXXo     oXXo  ", "   oXo     oXo   ", "    oo     oo    ",
};
static const char *const art_nwse[] = {
    "ooooooo        ", "oXXXXXo        ", "oXXXXo         ", "oXXXXXo        ", "oXXoXXXo       ", "oXo oXXXo      ",
    "ooo  oXXXo     ", "     oXXXo     ", "     oXXXo  ooo", "      oXXXo oXo", "       oXXXoXXo", "        oXXXXXo",
    "         oXXXXo", "        oXXXXXo", "        ooooooo",
};

static struct wm_cursor cursors[WC_ALL];
static u8 cursors_made;

static void cur_set(struct wm_cursor *c, int x, int y, int ch)
{
    u8 bit = (u8)(0x80 >> (x & 7));
    if (x < 0 || y < 0 || x > 31 || y > 31)
        return;
    c->edge[y][x / 8] &= (u8)~bit;
    c->fill[y][x / 8] &= (u8)~bit;
    if (ch == 'X')
        c->edge[y][x / 8] |= bit;
    else if (ch == 'o')
        c->fill[y][x / 8] |= bit;
    if (ch == 'X' || ch == 'o') {
        if (x + 1 > c->w) c->w = (u8)(x + 1);
        if (y + 1 > c->h) c->h = (u8)(y + 1);
    }
}

static int cur_get(const struct wm_cursor *c, int x, int y)
{
    u8 bit = (u8)(0x80 >> (x & 7));
    return c->edge[y][x / 8] & bit ? 'X' : c->fill[y][x / 8] & bit ? 'o' : ' ';
}

static void cur_art(struct wm_cursor *c, const char *const *rows, int n, int hx, int hy)
{
    int x, y;
    for (y = 0; y < n; y++)
        for (x = 0; rows[y][x]; x++)
            cur_set(c, x, y, rows[y][x]);
    c->hx = (u8)hx, c->hy = (u8)hy;
}

/* A drag's pointers: the arrow with a mark below and to its right (a plus: copied; an arrow: moved; a chain's
   link: linked), and a barred circle where nothing can be dropped. */
static const char *const art_plus[] = {
    "XXXXXXXXX", "XoooooooX", "XoooXoooX", "XoooXoooX", "XoXXXXXoX", "XoooXoooX", "XoooXoooX", "XoooooooX", "XXXXXXXXX",
};
static const char *const art_to[] = {
    "XXXXXXXXX", "XoooooooX", "XoooXoooX", "XooooXooX", "XoXXXXXoX", "XooooXooX", "XoooXoooX", "XoooooooX", "XXXXXXXXX",
};
static const char *const art_link[] = {
    "XXXXXXXXX", "XoooooooX", "XooXXXXoX", "XooooXXoX", "XoooXoXoX", "XooXooXoX", "XoXoooooX", "XoooooooX", "XXXXXXXXX",
};
static const char *const art_none[] = {
    "     XXXXXXX     ", "   XXoooooooXX   ", "  XooXXXXXXXooX  ", " XoXX       XooX ", " XoX       XoooX ",
    "XoX       XooXXoX", "XoX      XooX XoX", "XoX     XooX  XoX", "XoX    XooX   XoX", "XoX   XooX    XoX",
    "XoX  XooX     XoX", "XoX XooX      XoX", " XoooX       XoX ", " XooX       XXoX ", "  XooXXXXXXXooX  ",
    "   XXoooooooXX   ", "     XXXXXXX     ",
};

static void cur_marked(struct wm_cursor *c, const char *const *mark)
{
    int x, y;
    *c = cursors[WC_ARROW];
    for (y = 0; y < 9; y++)
        for (x = 0; x < 9; x++)
            cur_set(c, 12 + x, 14 + y, mark[y][x]);
}

static void cursors_make(void)
{
    struct wm_cursor *c;
    int x, y, ch;
    if (cursors_made)
        return;
    cursors_made = 1;
    c = &cursors[WC_ARROW];                     /* (the arrow: its bits as they always were) */
    for (y = 0; y < PTR_H; y++)
        for (x = 0; x < PTR_W; x++) {
            u8 bit = (u8)(0x80 >> (x & 7));
            cur_set(c, x, y, ptr_edge[y][x / 8] & bit ? 'X' : ptr_fill[y][x / 8] & bit ? 'o' : ' ');
        }
    c->w = PTR_W, c->h = PTR_H;
    cur_art(&cursors[WC_BUSY], art_busy, 17, 6, 8);
    cur_art(&cursors[WC_TEXT], art_text, 18, 4, 9);
    cur_art(&cursors[WC_HAND], art_hand, 22, 5, 0);
    cur_art(&cursors[WC_CROSS], art_cross, 17, 8, 8);
    cur_art(&cursors[WC_SIZE_EW], art_ew, 9, 8, 4);
    cur_art(&cursors[WC_SIZE_NWSE], art_nwse, 15, 7, 7);
    for (y = 0; y < 17; y++)                    /* up and down: left and right, turned */
        for (x = 0; x < 9; x++)
            cur_set(&cursors[WC_SIZE_NS], x, y, cur_get(&cursors[WC_SIZE_EW], y, x));
    cursors[WC_SIZE_NS].hx = 4, cursors[WC_SIZE_NS].hy = 8;
    for (y = 0; y < 15; y++)                    /* the other slant: mirrored */
        for (x = 0; x < 15; x++)
            cur_set(&cursors[WC_SIZE_NESW], x, y, cur_get(&cursors[WC_SIZE_NWSE], 14 - x, y));
    cursors[WC_SIZE_NESW].hx = 7, cursors[WC_SIZE_NESW].hy = 7;
    c = &cursors[WC_MOVE];                      /* four ways: both straight ones, crossed at their middles */
    for (y = 0; y < 17; y++)
        for (x = 0; x < 17; x++) {
            int a = y >= 4 && y < 13 ? cur_get(&cursors[WC_SIZE_EW], x, y - 4) : ' ';
            int b = x >= 4 && x < 13 ? cur_get(&cursors[WC_SIZE_NS], x - 4, y) : ' ';
            ch = a == 'X' || b == 'X' ? 'X' : a == 'o' || b == 'o' ? 'o' : ' ';
            cur_set(c, x, y, ch);
        }
    c->hx = 8, c->hy = 8;
    cur_marked(&cursors[WC_DROP_COPY], art_plus);
    cur_marked(&cursors[WC_DROP_MOVE], art_to);
    cur_marked(&cursors[WC_DROP_LINK], art_link);
    cur_art(&cursors[WC_DROP_NONE], art_none, 17, 8, 8);
}

const struct wm_cursor *wm_cursor_shape(int shape)
{
    cursors_make();
    return &cursors[shape >= 0 && shape < WC_COUNT ? shape : WC_ARROW];
}

static void copy_title(char *d, const char *s)
{
    u32 i;
    for (i = 0; s && s[i] && i < WM_TITLE_MAX - 1; i++)
        d[i] = s[i];
    d[i] = 0;
}

/* (2026-12-12, the theme overhaul) With effects on, a window's shadow and rounded corners reach past its frame:
   every damage grows by that much, so a window's move, resize, raise or close draws its old shadow's place again
   (GLOS's review: else shadows smear). */
static s32 fx_margin(const struct wm *m)
{
    s32 k = (s32)m->look.style.shadow + (s32)m->look.style.corner;
    return m->look.effects && k ? k + 1 : 0;
}

static void damage(struct wm *m, const struct gfx_rect *r)
{
    struct gfx_rect all = { 0, 0, m->w, m->h }, c = *r;
    s32 k = fx_margin(m);
    c.x -= k, c.y -= k, c.w += 2 * k, c.h += 2 * k;
    if (gfx_rect_cut(&c, &all))
        gfx_region_add(&m->dirty, &c);
}

void wm_damage_all(struct wm *m)
{
    struct gfx_rect all = { 0, 0, m->w, m->h };
    gfx_region_set(&m->dirty, &all);
}

/* ---- geometry */

/* A framed window, top to bottom: border, title bar, a line, the client
   area, border. */
static int framed(const struct wm_window *w) { return (w->flags & (WF_FRAME | WF_FULL)) == WF_FRAME; }

/* (2026-12-14) A tool window's title: the small font (ASCII and Latin-1), or, with a character past it, the UI font,
   clipped by its bar rather than drawn as missing glyphs. */
static const struct gfx_font *tool_font(const struct wm_look *l, const char *title)
{
    const unsigned char *p;
    if (!l->small)
        return l->font;
    for (p = (const unsigned char *)title; *p; p++)
        if (*p >= 0xC4)                         /* (UTF-8 past U+00FF: a lead byte of C4h or more) */
            return l->font;
    return l->small;
}

/* (2026-12-14, the owner's) A window's frame in a look: its border, its title bar's height, its boxes' side. A tool
   window's is slim in every theme: a line, a bar of the small font's height and a row, its close box as tall as
   the bar allows (the box it is pressed in is the bar's square, 13 by 13: GLOS's 10 at least). A window whose size
   isn't the user's has half the theme's border (Ninety-Eight 2, Synthwave 1; a line stays a line). What is pressed
   to resize is still the border and WM_GRAB outside it (part_at), 4 pixels with a line's border. */
static void frame_sizes(const struct wm_look *l, const struct wm_window *w, s32 *b, s32 *th, s32 *bx)
{
    if (w->flags & WF_TOOL) {
        *b = 1, *th = l->tool_title;
        *bx = l->box < l->tool_title - 4 ? l->box : l->tool_title - 4;
    } else {
        *b = (w->flags & WF_FIXED) && l->border > 1 ? l->border / 2 : l->border;
        *th = l->title_h, *bx = l->box;
    }
}

static s32 top_h(const struct wm *m, const struct wm_window *w)
{
    s32 b, th, bx;
    if (!framed(w))
        return 0;
    frame_sizes(&m->look, w, &b, &th, &bx);
    return 2 * b + th;
}

static s32 side(const struct wm *m, const struct wm_window *w)
{
    s32 b, th, bx;
    if (!framed(w))
        return 0;
    frame_sizes(&m->look, w, &b, &th, &bx);
    return b;
}

int wm_can(const struct wm_window *w, int part)
{
    if (!framed(w))
        return 0;
    if (part == WH_SIZE)
        return !(w->flags & (WF_FIXED | WF_MAX));
    if (part == WH_MAX)
        return !(w->flags & (WF_FIXED | WF_TOOL));     /* (a tool window: a close box alone) */
    if (part == WH_MIN)
        return !(w->flags & WF_NOMIN);
    return 0;
}

/* The title bar's boxes, from the right: close, maximise (or restore), minimise, each a square of the bar's
   height. 0 if the window hasn't that one. */
static int title_box(const struct wm *m, const struct wm_window *w, int part, struct gfx_rect *r)
{
    s32 b, cell, bx, x;
    if (!framed(w))
        return 0;
    frame_sizes(&m->look, w, &b, &cell, &bx);
    x = w->frame.x + w->frame.w - b - cell;
    r->y = w->frame.y + b;
    r->w = r->h = cell;
    r->x = x;
    if (part == WH_CLOSE)
        return 1;
    if (wm_can(w, WH_MAX)) {
        r->x = x -= cell;
        if (part == WH_MAX)
            return 1;
    } else if (part == WH_MAX)
        return 0;
    r->x = x - cell;
    return part == WH_MIN && wm_can(w, WH_MIN);
}

void wm_work(const struct wm *m, struct gfx_rect *out)
{
    s32 bh = m->bar && !m->bar_hide ? m->bar->frame.h : 0;    /* (a bar that hides takes nothing from it) */
    out->x = 0;
    out->y = m->bar_top ? bh : 0;
    out->w = m->w;
    out->h = m->h - bh;
}

#define WM_MIN_W 80                             /* the smallest client area the user can make */
#define WM_MIN_H 40

void wm_limits(const struct wm *m, const struct wm_window *w, s32 *min_w, s32 *min_h, s32 *max_w, s32 *max_h)
{
    (void)m;
    *min_w = w->min_w > 0 ? w->min_w : WM_MIN_W;
    *min_h = w->min_h > 0 ? w->min_h : WM_MIN_H;
    *max_w = w->max_w > 0 ? w->max_w : 4096;
    *max_h = w->max_h > 0 ? w->max_h : 4096;
    if (*max_w < *min_w) *max_w = *min_w;
    if (*max_h < *min_h) *max_h = *min_h;
}

/* Full screen at a size of its own (WF_OWNMODE): the frame is the whole screen, the client area the size it
   was, in the middle. */
static int ownmode(const struct wm_window *w) { return (w->flags & (WF_FULL | WF_OWNMODE)) == (WF_FULL | WF_OWNMODE); }

void wm_client(const struct wm *m, const struct wm_window *w, struct gfx_rect *out)
{
    out->x = w->frame.x + side(m, w);
    out->y = w->frame.y + top_h(m, w);
    out->w = w->store.w;
    out->h = w->store.h;
    if (ownmode(w)) {
        out->x = w->frame.x + (w->frame.w - w->store.w) / 2;
        out->y = w->frame.y + (w->frame.h - w->store.h) / 2;
    }
}

static void set_frame(const struct wm *m, struct wm_window *w, s32 x, s32 y)
{
    w->frame.x = x;
    w->frame.y = y;
    w->frame.w = w->store.w + 2 * side(m, w);
    w->frame.h = w->store.h + top_h(m, w) + side(m, w);
}

static int shown(const struct wm_window *w) { return (w->flags & WF_SHOWN) != 0; }

/* ---- the list */

static void unlink(struct wm *m, struct wm_window *w)
{
    if (w->below) w->below->above = w->above; else m->bottom = w->above;
    if (w->above) w->above->below = w->below; else m->top = w->below;
    w->above = w->below = 0;
}

/* Onto the top of its kind: above everything, or just below the topmost ones. */
static void link_top(struct wm *m, struct wm_window *w)
{
    struct wm_window *over = 0, *under = m->top;        /* w goes between `under` and `over` */
    if (w->flags & WF_DESKTOP)                  /* (the desktop's: at the bottom) */
        over = m->bottom, under = 0;
    else if (!(w->flags & WF_TOPMOST))
        while (under && (under->flags & WF_TOPMOST)) {
            over = under;
            under = under->below;
        }
    w->below = under;
    w->above = over;
    if (under) under->above = w; else m->bottom = w;
    if (over) over->below = w; else m->top = w;
}

struct wm_window *wm_find(const struct wm *m, u32 id)
{
    struct wm_window *w;
    for (w = m->bottom; w && w->id != id; w = w->above) ;
    return w;
}

/* ---- the task bar */

static int on_bar(const struct wm_window *w)
{
    return (w->flags & (WF_FRAME | WF_NOBAR)) == WF_FRAME && (w->flags & (WF_SHOWN | WF_MIN));
}

int wm_on_bar(const struct wm_window *w) { return on_bar(w); }

/* The task bar goes while a full-screen window, or another window of the same owner's, has the focus. */
static void bar_fit(struct wm *m)
{
    struct wm_window *w, *f = m->focus;
    int hide = 0;
    if (!m->bar)
        return;
    if (m->bar_hide && !m->bar_out)
        hide = 1;                               /* (hidden until the pointer reaches its edge) */
    else if (f && (f->flags & WF_FULL))
        hide = 1;
    else if (f && f->owner)
        for (w = m->bottom; w; w = w->above)
            if (w->owner == f->owner && (w->flags & (WF_FULL | WF_SHOWN)) == (WF_FULL | WF_SHOWN))
                hide = 1;
    if (((m->bar->flags & WF_SHOWN) != 0) == !hide)
        return;
    m->bar->flags ^= WF_SHOWN;
    damage(m, &m->bar->frame);
}

static s32 held_w(const struct wm *m);
static s32 tray_slots(const struct wm *m);

#define GROUP_W 72                      /* buttons narrower than this are grouped by app (WG_AUTO) */

/* The first of its owner's windows on the bar (the one with the lowest id): it stands for the others when the
   bar's buttons are grouped. A window of the kernel's own (no owner) is never grouped. */
static int first_of_owner(const struct wm *m, const struct wm_window *w, u32 *count)
{
    const struct wm_window *v;
    int first = 1;
    *count = 1;
    if (!w->owner)
        return 1;
    *count = 0;
    for (v = m->bottom; v; v = v->above)
        if (on_bar(v) && v->owner == w->owner) {
            (*count)++;
            if (v->id < w->id)
                first = 0;
        }
    return first;
}

/* The bar's buttons are the framed windows that are shown, in the order they were made, or (grouped) the first
   window of each app's: the k-th's window, how wide a button is, and how many windows it stands for. */
static struct wm_window *bar_entry(const struct wm *m, u32 k, s32 *width, u32 *count)
{
    struct wm_window *w, *best;
    u32 n = 0, nwin = 0, last = 0, i, c;
    s32 room = m->w - BAR_NAME - BAR_RIGHT - tray_slots(m) * TRAY_W - held_w(m);
    int grouped;
    for (w = m->bottom; w; w = w->above)
        nwin += on_bar(w);
    grouped = m->bar_group == WG_ALWAYS || (m->bar_group == WG_AUTO && nwin && room / (s32)nwin < GROUP_W);
    for (w = m->bottom; w; w = w->above)
        n += on_bar(w) && (!grouped || first_of_owner(m, w, &c));
    *width = n && room / (s32)n < BAR_BTN ? room / (s32)n : BAR_BTN;
    if (*width < 8)
        *width = 8;
    *count = 1;
    for (i = 0; i <= k; i++) {                  /* the entry with the (k+1)-th lowest id */
        best = 0;
        for (w = m->bottom; w; w = w->above)
            if (on_bar(w) && w->id > last && (!best || w->id < best->id) && (!grouped || first_of_owner(m, w, &c)))
                best = w;
        if (!best)
            return 0;
        last = best->id;
    }
    if (grouped)
        first_of_owner(m, best, count);
    return best;
}

/* A group's button's words: what its windows' titles end in after " - " if they all do ("Notepad"), else the first
   one's title; and how many. */
static void group_label(const struct wm *m, const struct wm_window *w, u32 count, char *out, u32 room)
{
    const char *t = w->title, *tail = 0, *p;
    const struct wm_window *v;
    u32 n = 0, i, tl;
    for (p = t; p[0] && p[1] && p[2]; p++)
        if (p[0] == ' ' && p[1] == '-' && p[2] == ' ')
            tail = p + 3;
    if (tail) {
        for (tl = 0; tail[tl]; tl++) ;
        for (v = m->bottom; v && tail; v = v->above) {
            u32 vl;
            if (!on_bar(v) || v->owner != w->owner)
                continue;
            for (vl = 0; v->title[vl]; vl++) ;
            if (vl < tl + 3)
                tail = 0;
            else
                for (i = 0; i < tl + 3 && tail; i++)
                    if (v->title[vl - tl - 3 + i] != (i < 3 ? " - "[i] : tail[i - 3]))
                        tail = 0;
        }
    }
    for (p = tail ? tail : t; *p && n + 1 < room; p++)
        out[n++] = *p;
    if (n + 8 < room) {                         /* " (3)" */
        out[n++] = ' ', out[n++] = '(';
        if (count >= 10)
            out[n++] = (char)('0' + count / 10 % 10);
        out[n++] = (char)('0' + count % 10), out[n++] = ')';
    }
    out[n] = 0;
}

/* A window's picture, 16 by 16, its pixels with alpha of 80h or more. */
static void draw_icon(struct gfx_surface *s, s32 x, s32 y, const u32 *icon)
{
    s32 i, j, run;
    for (j = 0; j < 16; j++)
        for (i = 0; i < 16; i += run) {         /* (runs of one colour at a time) */
            u32 c = icon[j * 16 + i];
            for (run = 1; i + run < 16 && icon[j * 16 + i + run] == c; run++) ;
            if (c >> 24 >= 0x80)
                gfx_fill(s, x + i, y + j, run, 1, c & 0xFFFFFF);
        }
}

/* The tray's right end: 8 pixels left of the note, or of the clock; and left of that, the count of notifications
   held back (phase D), when there are any. */
static char held_text[8];

static s32 held_w(const struct wm *m)
{
    return m->held ? gfx_text_width(m->look.bold, held_text, -1) + 10 : 0;
}

static s32 tray_right(const struct wm *m)
{
    const struct wm_look *l = &m->look;
    s32 right = m->w - 6 - gfx_text_width(l->font, m->clock, -1) - 8;
    if (m->note[0])
        right -= 8 + gfx_text_width(l->bold, m->note, -1) + ICON_W + 4;
    return right - held_w(m);
}

/* Where the bar's window buttons start: after the Start menu's button (its icon, its word in the bar's bold font,
   a gap), as wide as the word is in the font of the moment. */
static s32 bar_name(const struct wm *m)
{
    return wm_menu_w(m->look.bold);             /* (wmmenu.h: the host's shim measures it alike) */
}

s32 wm_bar_name(const struct wm *m) { return bar_name(m); }

/* The icons on the bar (the first ones added: GLOS's own come first), and whether the rest are behind a ^. */
static u32 tray_shown(const struct wm *m) { return m->ntray > TRAY_SHOWN ? TRAY_SHOWN : m->ntray; }
static int tray_more(const struct wm *m) { return m->ntray > TRAY_SHOWN; }
static s32 tray_slots(const struct wm *m) { return (s32)tray_shown(m) + tray_more(m); }

/* Where the k-th tray icon on the bar is; the ^'s place is left of them. */
static s32 tray_x(const struct wm *m, u32 k)
{
    return tray_right(m) - (s32)(tray_shown(m) - k) * TRAY_W + (TRAY_W - 16);
}

static s32 more_x(const struct wm *m) { return tray_right(m) - (s32)(tray_shown(m) + 1) * TRAY_W + (TRAY_W - 16); }

static void bevel(struct gfx_surface *s, s32 x, s32 y, s32 w, s32 h, u32 lt, u32 dk);

static void bar_paint(struct wm *m)
{
    const struct wm_look *l = &m->look;
    struct gfx_surface *s = &m->bar->store;
    struct gfx_rect clip;
    struct wm_window *w;
    s32 bw, x, ty = (BAR_H - l->font->height) / 2 + 1, tw;
    u32 k, count;

    gfx_clip(s, 0);
    gfx_fill(s, 0, 0, s->w, s->h, l->bar);
    gfx_fill(s, 0, 0, s->w, 1, l->edge);
    if (l->style.frame != THEME_FRAME_FLAT)     /* (a bevelled theme's bar: a light line under its edge) */
        gfx_fill(s, 0, 1, s->w, 1, l->light);
    if (l->style.frame != THEME_FRAME_FLAT)     /* (... and the Start menu's button raised, as its others are) */
        bevel(s, 2, 3, bar_name(m) - 6, s->h - 5, l->light, l->shade);
    gfx_mono(s, 6, (BAR_H - 11) / 2 + 1, &ico_menu[0][0], ICON_W, 11, 2, l->bar_text, GFX_NONE);
    gfx_text(s, 6 + WM_MENU_ICON_W + 5, ty, l->bold, WM_MENU_TEXT, -1, l->bar_text);
    for (k = 0; (w = bar_entry(m, k, &bw, &count)); k++) {
        struct wm_window *v;
        int front = w == m->focus, flash = w->flash;
        char label[WM_TITLE_MAX + 8];
        const char *title = w->title;
        u32 ink;
        if (count > 1) {                        /* a group: in front if any of its windows is; flashing if any does */
            for (v = m->bottom; v; v = v->above)
                if (on_bar(v) && v->owner == w->owner) {
                    front |= v == m->focus;
                    flash |= v->flash;
                }
            group_label(m, w, count, label, sizeof label);
            title = label;
        }
        ink = front ? l->bar_on_text : w->flags & WF_MIN && count == 1 ? l->face_off : l->bar_text;
        x = BAR_NAME + (s32)k * bw;
        clip.x = x, clip.y = 1, clip.w = bw - 2, clip.h = s->h - 1;
        gfx_clip(s, &clip);
        if (front)
            gfx_fill(s, x, 3, bw - 2, s->h - 5, l->bar_on);
        if (l->style.frame != THEME_FRAME_FLAT) {       /* (2026-12-12: a bevelled theme's buttons raised, the
                                                   focus's sunk in) */
            if (front)
                bevel(s, x, 3, bw - 2, s->h - 5, l->shade, l->light);
            else
                bevel(s, x, 3, bw - 2, s->h - 5, l->light, flash && l->mark != GFX_NONE ? l->mark : l->shade);
        } else if (!front)
            gfx_frame(s, x, 3, bw - 2, s->h - 5, flash && l->mark != GFX_NONE ? l->mark : l->edge);
        if (flash && !front && l->mark != GFX_NONE)
            ink = l->mark;                      /* it asks for attention: the mark's colour */
        if (w->progress)                        /* how far its work is: along the button's bottom */
            gfx_fill(s, x + 1, s->h - 4, (bw - 4) * (s32)(w->progress - 1) / 100, 2, front ? l->bar_on_text : l->mark);
        clip.x += 4, clip.w -= 8;
        gfx_clip(s, &clip);
        if (w->has_icon) {
            draw_icon(s, x + 3, (BAR_H - 16) / 2 + 1, w->icon);
            gfx_text(s, x + 3 + 16 + 4, ty, l->font, title, -1, ink);
        } else {
            gfx_mono(s, x + 5, (BAR_H - 9) / 2 + 1, &ico_win[0][0], ICON_W, 9, 2, ink, GFX_NONE);
            gfx_text(s, x + 5 + ICON_W + 4, ty, l->font, title, -1, ink);
        }
    }
    gfx_clip(s, 0);
    tw = gfx_text_width(l->font, m->clock, -1);
    gfx_text(s, s->w - 6 - tw, ty, l->font, m->clock, -1, l->bar_text);
    if (m->note[0]) {                           /* someone is connected: the sign, and what by */
        x = s->w - 14 - tw - gfx_text_width(l->bold, m->note, -1);
        gfx_text(s, x, ty, l->bold, m->note, -1, l->bar_text);
        gfx_mono(s, x - ICON_W - 4, (BAR_H - 7) / 2 + 1, &ico_link[0][0], ICON_W, 7, 2, l->bar_text, GFX_NONE);
    }
    for (k = 0; k < tray_shown(m); k++)         /* the tray's icons, left of those */
        draw_icon(s, tray_x(m, k), (BAR_H - 16) / 2 + 1, m->tray[k].icon);
    if (tray_more(m)) {                         /* the rest behind a ^ */
        x = more_x(m) + 4;
        gfx_fill(s, x + 3, 7, 2, 1, l->bar_text);
        gfx_fill(s, x + 2, 8, 4, 1, l->bar_text);
        gfx_fill(s, x + 1, 9, 2, 1, l->bar_text), gfx_fill(s, x + 5, 9, 2, 1, l->bar_text);
        gfx_fill(s, x, 10, 2, 1, l->bar_text), gfx_fill(s, x + 6, 10, 2, 1, l->bar_text);
    }
    if (m->held) {                              /* notifications held back: how many, in the mark's colour */
        x = tray_right(m) + 2;
        gfx_fill(s, x, 4, held_w(m) - 4, BAR_H - 7, l->mark != GFX_NONE ? l->mark : l->bar_on);
        gfx_text(s, x + 3, ty, l->bold, held_text, -1, l->bar_on_text);
    }
    damage(m, &m->bar->frame);
}

static void bar_stale(struct wm *m)
{
    if (m->bar)
        bar_paint(m);
}

int wm_bar_mark(const struct wm *m, s32 x, s32 y)
{
    return m->bar && (m->bar->flags & WF_SHOWN) && y >= m->bar->frame.y && y < m->bar->frame.y + BAR_H && x < BAR_NAME;
}

struct wm_window *wm_bar_entry_at(const struct wm *m, s32 x, s32 y, u32 *count, s32 *left)
{
    s32 bw;
    u32 k;
    *count = 0, *left = 0;
    if (!m->bar || !(m->bar->flags & WF_SHOWN) || y < m->bar->frame.y || y >= m->bar->frame.y + BAR_H || x < BAR_NAME)
        return 0;
    if (!bar_entry(m, 0, &bw, count))
        return 0;
    if ((x - BAR_NAME) % bw >= bw - 2)
        return 0;
    k = (u32)((x - BAR_NAME) / bw);
    *left = BAR_NAME + (s32)k * bw;
    return bar_entry(m, k, &bw, count);
}

struct wm_window *wm_bar_hit(const struct wm *m, s32 x, s32 y)
{
    u32 count;
    s32 left;
    return wm_bar_entry_at(m, x, y, &count, &left);
}

void wm_bar_place(struct wm *m, int top, int hide)
{
    if (m->bar_top == (u8)(top != 0) && m->bar_hide == (u8)(hide != 0))
        return;
    m->bar_top = (u8)(top != 0), m->bar_hide = (u8)(hide != 0), m->bar_out = 0;
    wm_screen(m, m->w, m->h, &m->fmt);          /* (the bar made again where it goes; the placed windows follow) */
}

void wm_bar_out(struct wm *m, int out)
{
    if (m->bar_out != (u8)(out != 0)) {
        m->bar_out = (u8)(out != 0);
        bar_fit(m);
    }
}

s32 wm_bar_edge(const struct wm *m, int *below)
{
    *below = m->bar_top;
    if (!m->bar || !(m->bar->flags & WF_SHOWN))
        return m->bar_top ? 0 : m->h;
    return m->bar_top ? m->bar->frame.y + BAR_H : m->bar->frame.y;
}

void wm_bar_group(struct wm *m, int how)
{
    if (m->bar_group != (u8)how) {
        m->bar_group = (u8)how;
        bar_stale(m);
    }
}

u32 wm_tray_add(struct wm *m, const u32 *icon)
{
    u32 i;
    if (m->ntray == WM_TRAY)
        return 0;
    if (!++m->tray_next)
        m->tray_next = 1;
    m->tray[m->ntray].id = m->tray_next;
    for (i = 0; i < 256; i++)
        m->tray[m->ntray].icon[i] = icon ? icon[i] : 0;
    m->ntray++;
    bar_stale(m);
    return m->tray_next;
}

void wm_tray_icon(struct wm *m, u32 id, const u32 *icon)
{
    u32 k, i;
    for (k = 0; k < m->ntray; k++)
        if (m->tray[k].id == id) {
            for (i = 0; i < 256; i++)
                m->tray[k].icon[i] = icon[i];
            bar_stale(m);
        }
}

void wm_tray_remove(struct wm *m, u32 id)
{
    u32 k;
    for (k = 0; k < m->ntray && m->tray[k].id != id; k++) ;
    if (k == m->ntray)
        return;
    for (; k + 1 < m->ntray; k++)
        m->tray[k] = m->tray[k + 1];
    m->ntray--;
    bar_stale(m);
}

u32 wm_tray_hit(const struct wm *m, s32 x, s32 y)
{
    u32 k;
    if (!m->bar || !(m->bar->flags & WF_SHOWN) || y < m->bar->frame.y || y >= m->bar->frame.y + BAR_H)
        return 0;
    for (k = 0; k < tray_shown(m); k++)
        if (x >= tray_x(m, k) - 2 && x < tray_x(m, k) + 18)
            return m->tray[k].id;
    return 0;
}

u32 wm_tray_hidden(const struct wm *m, u32 *ids, u32 room)
{
    u32 k, n = 0;
    for (k = tray_shown(m); k < m->ntray && n < room; k++)
        ids[n++] = m->tray[k].id;
    return n;
}

const u32 *wm_tray_picture(const struct wm *m, u32 id)
{
    u32 k;
    for (k = 0; k < m->ntray; k++)
        if (m->tray[k].id == id)
            return m->tray[k].icon;
    return 0;
}

void wm_bar_held(struct wm *m, u32 n)
{
    u32 i = 0, v = n > 99 ? 99 : n;
    if (m->held == n)
        return;
    m->held = n;
    if (v >= 10)
        held_text[i++] = (char)('0' + v / 10);
    held_text[i++] = (char)('0' + v % 10);
    held_text[i] = 0;
    bar_stale(m);
}

int wm_bar_part(const struct wm *m, int part, u32 tray_id, struct gfx_rect *r)
{
    s32 tw = gfx_text_width(m->look.font, m->clock, -1);
    u32 k;
    r->x = r->y = r->w = r->h = 0;
    if (part == WB_WORK) {
        wm_work(m, r);
        return 1;
    }
    if (!m->bar || !(m->bar->flags & WF_SHOWN))
        return 0;
    r->y = m->bar->frame.y;
    r->h = BAR_H;
    switch (part) {
    case WB_START:
        r->x = 0, r->w = BAR_NAME;
        return 1;
    case WB_BAR:
        r->x = 0, r->w = m->w;
        return 1;
    case WB_CLOCK:
        r->x = m->w - 6 - tw - 2, r->w = tw + 8;
        return 1;
    case WB_MORE:
        if (!tray_more(m))
            break;
        r->x = more_x(m) - 2, r->w = TRAY_W;
        return 1;
    case WB_HELD:
        if (!m->held)
            break;
        r->x = tray_right(m), r->w = held_w(m);
        return 1;
    case WB_TRAY:
        if (!m->ntray)
            break;
        if (!tray_id) {
            r->x = (tray_more(m) ? more_x(m) : tray_x(m, 0)) - 2, r->w = tray_slots(m) * TRAY_W;
            return 1;
        }
        for (k = 0; k < tray_shown(m); k++)     /* (one behind the ^ has no place on the bar) */
            if (m->tray[k].id == tray_id) {
                r->x = tray_x(m, k), r->w = 16;
                r->y += (BAR_H - 16) / 2 + 1, r->h = 16;
                return 1;
            }
        break;
    }
    r->y = r->h = 0;
    return 0;
}

void wm_bar_text(struct wm *m, const char *clock, const char *note)
{
    u32 i;
    for (i = 0; clock && clock[i] && i < sizeof m->clock - 1; i++)
        m->clock[i] = clock[i];
    m->clock[i] = 0;
    for (i = 0; note && note[i] && i < sizeof m->note - 1; i++)
        m->note[i] = note[i];
    m->note[i] = 0;
    bar_stale(m);
}

void wm_bar(struct wm *m, int on)
{
    if (!on) {
        if (m->bar) {
            struct wm_window *b = m->bar;
            m->bar = 0;
            wm_destroy(m, b);
        }
        return;
    }
    if (m->bar)
        return;
    m->bar = wm_create(m, 0, m->bar_top ? 0 : m->h - BAR_H, m->w, BAR_H, "", WF_TOPMOST | WF_NOFOCUS | WF_FIXED, 0);
    if (m->bar) {
        bar_paint(m);
        wm_show(m, m->bar, 1);
    }
}

/* ---- windows */

void wm_init(struct wm *m, const struct wm_host *host, s32 w, s32 h, const struct gfx_fmt *fmt)
{
    u32 i;
    for (i = 0; i < sizeof *m; i++)
        ((u8 *)m)[i] = 0;
    m->host = *host;
    m->look = wm_look_default;
    m->fmt = *fmt;
    m->w = w;
    m->h = h;
    m->next_id = 1;
    m->px = w / 2;
    m->py = h / 2;
    cursors_make();
    wm_damage_all(m);
}

/* The store for a client area of cw x ch: 0, or -1. */
/* A window's pixels: an app's from pages it can map; the desktop's own with
   rows of a multiple of 32 pixels, which a drawing engine can have. */
static int store_new(struct wm *m, struct gfx_surface *s, void **mem, s32 cw, s32 ch, int kind)
{
    u32 pitch = (kind == WM_MEM_APP ? (u32)cw : ((u32)cw + 31) & ~31u) * (m->fmt.bpp / 8u);
    void *p = m->host.alloc(pitch * (u32)ch, kind);
    if (!p)
        return -1;
    gfx_init(s, p, cw, ch, pitch, &m->fmt);
    s->dev = m->host.dev ? m->host.dev(p) : 0;
    gfx_fill(s, 0, 0, cw, ch, 0xFFFFFF);
    *mem = p;
    return 0;
}

static int kind_of(const struct wm_window *w) { return w->owner ? WM_MEM_APP : WM_MEM_DESK; }

static void store_free(struct wm *m, struct wm_window *w)
{
    m->host.free(w->mem, w->store.pitch * (u32)w->store.h, w->owner ? WM_MEM_APP : w->store.dev ? WM_MEM_DESK : WM_MEM_RAM);
}

int wm_store_again(struct wm *m, struct wm_window *w, int kind)
{
    struct gfx_surface s;
    void *mem;
    if (w->owner || store_new(m, &s, &mem, w->store.w, w->store.h, kind) != 0)
        return -1;
    gfx_blit(&s, 0, 0, &w->store, 0, 0, w->store.w, w->store.h);
    if (w->store.dev)
        w->store.dev->sync(&w->store);          /* (the engine had it: done with it before it goes) */
    store_free(m, w);
    w->store = s;
    w->mem = mem;
    return 0;
}

struct wm_window *wm_create(struct wm *m, s32 x, s32 y, s32 cw, s32 ch, const char *title, u32 flags, void *owner)
{
    struct wm_window *w;
    u32 i;
    if (cw < 1 || ch < 1 || cw > 4096 || ch > 4096 || !(w = m->host.alloc(sizeof *w, WM_MEM_SMALL)))
        return 0;
    for (i = 0; i < sizeof *w; i++)
        ((u8 *)w)[i] = 0;
    w->owner = owner;
    if (store_new(m, &w->store, &w->mem, cw, ch, kind_of(w)) != 0) {
        m->host.free(w, sizeof *w, WM_MEM_SMALL);
        return 0;
    }
    w->id = m->next_id++;
    w->flags = flags & ~(u32)(WF_SHOWN | WF_MIN | WF_PLACED);
    copy_title(w->title, title);
    set_frame(m, w, x, y);
    link_top(m, w);
    m->count++;
    return w;
}

void wm_destroy(struct wm *m, struct wm_window *w)
{
    if (shown(w))
        damage(m, &w->frame);
    unlink(m, w);
    m->count--;
    if (m->focus == w)
        m->focus = 0;
    if (m->bar == w)
        m->bar = 0;
    {
        struct wm_window *v;
        for (v = m->bottom; v; v = v->above)
            if (v->parent == w->id)
                v->parent = 0;                  /* (its own now) */
    }
    if (w->store.dev)
        w->store.dev->sync(&w->store);
    store_free(m, w);
    if (w->icon_big)
        m->host.free(w->icon_big, 4096, WM_MEM_SMALL);
    w->flags = 0;
    bar_stale(m);
    bar_fit(m);
    m->host.free(w, sizeof *w, WM_MEM_SMALL);
}

void wm_show(struct wm *m, struct wm_window *w, int on)
{
    w->flags &= ~(u32)WF_WITH;                  /* (its owner's own word now) */
    if (w->flags & WF_MIN) {                    /* (minimised: shown again as it was, or hidden for good) */
        w->flags &= ~(u32)WF_MIN;
        if (!on) {
            bar_stale(m);
            return;
        }
    }
    if (shown(w) == (on != 0))
        return;
    w->flags = on ? w->flags | WF_SHOWN : w->flags & ~(u32)WF_SHOWN;
    damage(m, &w->frame);
    if (!on && m->focus == w)
        m->focus = 0;
    bar_stale(m);
    bar_fit(m);
}

/* ---- states */

int wm_state_of(const struct wm_window *w)
{
    return w->flags & WF_MIN ? WS_MIN : w->flags & WF_FULL ? WS_FULL : w->flags & WF_MAX ? WS_MAX
         : w->flags & WF_SNAP_L ? WS_SNAP_L : w->flags & WF_SNAP_R ? WS_SNAP_R : WS_NORMAL;
}

/* The frame a place gives the window (its flags that place's already). */
static void place_frame(const struct wm *m, const struct wm_window *w, struct gfx_rect *f)
{
    wm_work(m, f);
    if (w->flags & WF_FULL) {
        f->y = 0;                               /* (the whole screen, wherever the bar is) */
        f->h = m->h;
    } else if (w->flags & WF_SNAP_L) {
        f->w = f->w / 2;
    } else if (w->flags & WF_SNAP_R) {
        f->x = f->w / 2;
        f->w -= f->x;
    } else if (!(w->flags & WF_MAX)) {          /* its own place again */
        f->x = w->normal.x;
        f->y = w->normal.y;
        f->w = w->normal.w + 2 * side(m, w);
        f->h = w->normal.h + top_h(m, w) + side(m, w);
    }
}

/* The window into frame f: pixels of that client area's size, there. */
static int fit(struct wm *m, struct wm_window *w, const struct gfx_rect *f)
{
    s32 cw = f->w - 2 * side(m, w), ch = f->h - top_h(m, w) - side(m, w);
    if (shown(w))
        damage(m, &w->frame);
    if (ownmode(w) && w->store.w <= f->w && w->store.h <= f->h) {      /* (its pixels stay the size they are) */
        w->frame = *f;
        if (shown(w))
            damage(m, &w->frame);
        return 0;
    }
    if (wm_resize(m, w, cw < 1 ? 1 : cw, ch < 1 ? 1 : ch) != 0)
        return -1;
    set_frame(m, w, f->x, f->y);
    if (shown(w))
        damage(m, &w->frame);
    return 0;
}

int wm_state(struct wm *m, struct wm_window *w, int state)
{
    u32 was = w->flags, place;
    struct gfx_rect f;
    if (state == WS_MIN) {
        struct wm_window *v;
        if (!shown(w))
            return 0;                           /* (minimised already, or hidden: nothing to take away) */
        for (v = m->bottom; v; v = v->above)    /* what belongs to it goes with it */
            if (v->parent == w->id && v != w && shown(v)) {
                wm_show(m, v, 0);
                v->flags |= WF_WITH;
            }
        wm_show(m, w, 0);
        w->flags |= WF_MIN;
        bar_stale(m);
        return 0;
    }
    if (w->flags & WF_MIN) {                    /* any other state brings it back, and what went with it */
        struct wm_window *v;
        wm_show(m, w, 1);
        for (v = m->bottom; v; v = v->above)
            if (v->parent == w->id && (v->flags & WF_WITH)) {
                v->flags &= ~(u32)WF_WITH;
                wm_show(m, v, 1);
            }
    }
    if (state == WS_UNMIN)
        return 0;
    place = state == WS_MAX ? WF_MAX : state == WS_FULL ? WF_FULL : state == WS_SNAP_L ? WF_SNAP_L
          : state == WS_SNAP_R ? WF_SNAP_R : 0;
    if ((w->flags & WF_PLACED) == place)
        return 0;
    if (!(w->flags & WF_PLACED)) {
        w->normal.x = w->frame.x, w->normal.y = w->frame.y;
        w->normal.w = w->store.w, w->normal.h = w->store.h;
    }
    w->flags = (w->flags & ~(u32)WF_PLACED) | place;
    place_frame(m, w, &f);
    if (fit(m, w, &f) != 0) {
        w->flags = (w->flags & ~(u32)WF_PLACED) | (was & WF_PLACED);
        set_frame(m, w, w->frame.x, w->frame.y);
        return -1;
    }
    bar_stale(m);
    bar_fit(m);
    return 0;
}

void wm_move(struct wm *m, struct wm_window *w, s32 x, s32 y)
{
    if (x == w->frame.x && y == w->frame.y)
        return;
    if (shown(w))
        damage(m, &w->frame);
    set_frame(m, w, x, y);
    if (shown(w))
        damage(m, &w->frame);
}

int wm_resize(struct wm *m, struct wm_window *w, s32 cw, s32 ch)
{
    struct gfx_surface s;
    void *mem;
    if (cw < 1 || ch < 1 || cw > 4096 || ch > 4096)
        return -1;
    if (cw == w->store.w && ch == w->store.h)
        return 0;
    if (store_new(m, &s, &mem, cw, ch, kind_of(w)) != 0)
        return -1;
    gfx_blit(&s, 0, 0, &w->store, 0, 0, w->store.w, w->store.h);
    if (w->store.dev)
        w->store.dev->sync(&w->store);
    if (shown(w))
        damage(m, &w->frame);
    store_free(m, w);
    w->store = s;
    w->mem = mem;
    w->has_ext = 0;                             /* (of the old size) */
    set_frame(m, w, w->frame.x, w->frame.y);
    if (shown(w))
        damage(m, &w->frame);
    return 0;
}

/* ---- a window inside another (API 2.0's EMBED) */

#define EMBED_BITS (WF_FRAME | WF_TOPMOST | WF_NOBAR | WF_NOMIN | WF_FIXED)

int wm_embed(struct wm *m, struct wm_window *w, struct wm_window *host, const struct gfx_rect *at)
{
    struct wm_window *v;
    if (w == host || at->w < 1 || at->h < 1 || (host->flags & (WF_EMBED | WF_DESKTOP | WF_POPUP | WF_NOFOCUS))
        || (w->flags & (WF_DESKTOP | WF_POPUP | WF_NOFOCUS | WF_PLACED | WF_MIN)))
        return -1;
    for (v = m->bottom; v; v = v->above)
        if (v->parent == w->id && v != w)
            return -1;                          /* (it has windows of its own) */
    if (!(w->flags & WF_EMBED)) {
        w->embed_flags = w->flags;
        w->embed_x = w->frame.x, w->embed_y = w->frame.y;
        w->embed_w = w->store.w, w->embed_h = w->store.h;
    }
    if (shown(w))
        damage(m, &w->frame);
    w->flags = (w->flags & ~(u32)EMBED_BITS) | WF_EMBED | WF_NOBAR | WF_NOMIN | WF_FIXED;
    w->parent = host->id;
    w->embed_at = *at;
    set_frame(m, w, w->frame.x, w->frame.y);
    if (shown(w))
        damage(m, &w->frame);
    bar_stale(m);
    bar_fit(m);
    wm_raise(m, host);                          /* (the host's family in order: it in front of the host) */
    return 0;
}

void wm_unembed(struct wm *m, struct wm_window *w, s32 *cw, s32 *ch)
{
    *cw = w->store.w, *ch = w->store.h;
    if (!(w->flags & WF_EMBED))
        return;
    if (shown(w))
        damage(m, &w->frame);
    if (w->flags & WF_WITH)                     /* (hidden with its host: its own to show again) */
        w->flags |= WF_SHOWN;
    w->flags = (w->flags & ~(u32)(EMBED_BITS | WF_EMBED | WF_WITH)) | (w->embed_flags & EMBED_BITS);
    w->parent = 0;
    set_frame(m, w, w->embed_x, w->embed_y);
    *cw = w->embed_w, *ch = w->embed_h;
    if (shown(w))
        damage(m, &w->frame);
    bar_stale(m);
    bar_fit(m);
}

int wm_embed_where(const struct wm *m, const struct wm_window *w, struct gfx_rect *out, int *host_shown)
{
    const struct wm_window *h = (w->flags & WF_EMBED) && w->parent ? wm_find(m, w->parent) : 0;
    struct gfx_rect c;
    s32 x0, y0, x1, y1;
    if (!h)
        return 0;
    wm_client(m, h, &c);
    x0 = w->embed_at.x < 0 ? 0 : w->embed_at.x >= c.w ? c.w - 1 : w->embed_at.x;
    y0 = w->embed_at.y < 0 ? 0 : w->embed_at.y >= c.h ? c.h - 1 : w->embed_at.y;
    x1 = w->embed_at.x + w->embed_at.w > c.w ? c.w : w->embed_at.x + w->embed_at.w;
    y1 = w->embed_at.y + w->embed_at.h > c.h ? c.h : w->embed_at.y + w->embed_at.h;
    out->x = c.x + x0, out->y = c.y + y0;
    out->w = x1 > x0 ? x1 - x0 : 1, out->h = y1 > y0 ? y1 - y0 : 1;
    *host_shown = shown(h);
    return 1;
}

static void raise_one(struct wm *m, struct wm_window *w)
{
    struct wm_window *over = w->above;
    if (!over || (!(w->flags & WF_TOPMOST) && (over->flags & WF_TOPMOST)) || (w->flags & WF_DESKTOP))
        return;                                 /* as high as it goes already (the desktop's: never above) */
    unlink(m, w);
    link_top(m, w);
    if (shown(w))
        damage(m, &w->frame);
}

/* w, then the windows that belong to it, in the order they were in: each in front of its parent. */
static void raise_tree(struct wm *m, struct wm_window *w, int depth)
{
    struct wm_window *v, *kids[16];
    u32 n = 0, i;
    raise_one(m, w);
    for (v = m->bottom; v && n < 16; v = v->above)
        if (v->parent == w->id && v != w)
            kids[n++] = v;
    for (i = 0; i < n && depth < 4; i++)
        raise_tree(m, kids[i], depth + 1);
}

void wm_raise(struct wm *m, struct wm_window *w)
{
    struct wm_window *root = w, *p;
    int i;
    for (i = 0; i < 4 && root->parent && (p = wm_find(m, root->parent)) != 0 && p != root; i++)
        root = p;                               /* its family comes with it, the eldest first ... */
    if (root != w)
        raise_tree(m, root, 0);
    raise_tree(m, w, 0);                        /* ... and it in front of its sisters */
}

struct wm_window *wm_modal_for(const struct wm *m, const struct wm_window *w)
{
    struct wm_window *v, *deeper;
    for (v = m->top; v; v = v->below)
        if (v->parent == w->id && v != w && shown(v) && (v->flags & WF_MODAL))
            return (deeper = wm_modal_for(m, v)) != 0 ? deeper : v;
    return 0;
}

void wm_topmost(struct wm *m, struct wm_window *w, int on)
{
    if (((w->flags & WF_TOPMOST) != 0) == (on != 0) || (w->flags & (WF_DESKTOP | WF_POPUP)) || w == m->bar)
        return;
    w->flags ^= WF_TOPMOST;
    unlink(m, w);
    link_top(m, w);
    if (shown(w))
        damage(m, &w->frame);
}

void wm_bar_again(struct wm *m) { bar_stale(m); }

void wm_frame_again(struct wm *m, struct wm_window *w)
{
    if (shown(w))
        damage(m, &w->frame);
    bar_stale(m);
}

void wm_set_focus(struct wm *m, struct wm_window *w)
{
    struct wm_window *was = m->focus, *modal;
    if (w && (modal = wm_modal_for(m, w)) != 0)
        w = modal;                              /* (a modal window of its own has it instead) */
    if (w && (!shown(w) || (w->flags & WF_NOFOCUS)))
        return;
    if (w && w->flash) {
        w->flash = 0;                           /* (it has the attention it asked for) */
        bar_stale(m);
    }
    if (w)
        wm_raise(m, w);
    if (was == w)
        return;
    m->focus = w;
    if (was && shown(was))
        damage(m, &was->frame);
    if (w)
        damage(m, &w->frame);
    bar_stale(m);
    bar_fit(m);
}

void wm_title(struct wm *m, struct wm_window *w, const char *title)
{
    copy_title(w->title, title);
    if (shown(w) && framed(w)) {
        struct gfx_rect r = w->frame;
        r.h = top_h(m, w);
        damage(m, &r);
    }
    bar_stale(m);
}

void wm_damage(struct wm *m, struct wm_window *w, const struct gfx_rect *r)
{
    struct gfx_rect c, part;
    if (!shown(w))
        return;
    wm_client(m, w, &c);
    if (r) {
        part.x = c.x + r->x, part.y = c.y + r->y, part.w = r->w, part.h = r->h;
        if (!gfx_rect_cut(&part, &c))
            return;
        c = part;
    }
    damage(m, &c);
}

#define CORNER 12                               /* this near a corner, an edge sizes both ways */

static int part_at(const struct wm *m, const struct wm_window *w, s32 x, s32 y)
{
    s32 fx = w->frame.x, fy = w->frame.y, fw = w->frame.w, fh = w->frame.h, b = side(m, w);
    struct gfx_rect c, box;
    if (ownmode(w)) {                           /* (the black round its pixels is nothing's) */
        wm_client(m, w, &c);
        return x >= c.x && y >= c.y && x - c.x < c.w && y - c.y < c.h ? WH_CLIENT : WH_NONE;
    }
    if (!framed(w))
        return WH_CLIENT;
    wm_client(m, w, &c);
    if (wm_can(w, WH_SIZE)) {                   /* its edges: the border, the title bar's top two rows, and outside */
        int n = y < fy + b + 2, so = y >= fy + fh - b, we = x < fx + b, e = x >= fx + fw - b;
        int nn = y < fy + CORNER, ns = y >= fy + fh - CORNER, nw = x < fx + CORNER, ne = x >= fx + fw - CORNER;
        if (n || so)
            return WH_SIZE | (n ? WD_N : WD_S) | (nw ? WD_W : ne ? WD_E : 0);
        if (we || e)
            return WH_SIZE | (we ? WD_W : WD_E) | (nn ? WD_N : ns ? WD_S : 0);
        if (ns && ne)
            return WH_GROW;                     /* its bottom right corner, the client's own pixels there too */
    }
    if (x >= c.x && y >= c.y && x - c.x < c.w && y - c.y < c.h)
        return WH_CLIENT;
    if (y < c.y - b && y >= fy + b) {
        if (title_box(m, w, WH_CLOSE, &box) && x >= box.x && x < box.x + box.w)
            return WH_CLOSE;
        if (title_box(m, w, WH_MAX, &box) && x >= box.x && x < box.x + box.w)
            return WH_MAX;
        if (title_box(m, w, WH_MIN, &box) && x >= box.x && x < box.x + box.w)
            return WH_MIN;
        return WH_TITLE;
    }
    return WH_BORDER;
}

static s32 fx_corner(const struct wm *m, const struct wm_window *w);
static s32 isqrt(s32 v);

/* (2026-12-12, GLOS's review of the theme overhaul) A point in a frame's rounded-off corner (with effects on): it
   shows what is beneath, and a press there is that's. Decided here once: the drawing's arc (draw_shaped). */
static int cut_corner(const struct wm *m, const struct wm_window *w, s32 x, s32 y)
{
    s32 r = fx_corner(m, w), dx = x - w->frame.x, dy = y - w->frame.y, row, k;
    if (!r || dx < 0 || dy < 0 || dx >= w->frame.w || dy >= w->frame.h)
        return 0;
    row = dy < r ? dy : w->frame.h - 1 - dy < r ? w->frame.h - 1 - dy : -1;
    if (row < 0)
        return 0;
    k = r - isqrt(r * r - (r - row) * (r - row));
    return dx < k || dx >= w->frame.w - k;
}

struct wm_window *wm_hit(const struct wm *m, s32 x, s32 y, int *part)
{
    struct wm_window *w;
    for (w = m->top; w; w = w->below) {
        s32 g = wm_can(w, WH_SIZE) ? WM_GRAB : 0;
        if (shown(w) && x >= w->frame.x - g && y >= w->frame.y - g && x - w->frame.x < w->frame.w + g
            && y - w->frame.y < w->frame.h + g && !cut_corner(m, w, x, y))
            break;
    }
    if (part)
        *part = w ? part_at(m, w, x, y) : WH_NONE;
    return w;
}

int wm_cursor_for(const struct wm_window *w, int part)
{
    int d = part & 15;
    if (part == WH_CLIENT)
        return w->flags & WF_HUNG ? WC_BUSY : w->cursor;
    if (!(part & WH_SIZE))
        return WC_ARROW;
    if (d == WD_N || d == WD_S)
        return WC_SIZE_NS;
    if (d == WD_W || d == WD_E)
        return WC_SIZE_EW;
    return d == (WD_N | WD_W) || d == (WD_S | WD_E) ? WC_SIZE_NWSE : WC_SIZE_NESW;
}

/* The window to give the focus after w (Alt-Tab): the next one made that can
   have it, round and round; after none, the first. */
struct wm_window *wm_next(const struct wm *m, const struct wm_window *w)
{
    struct wm_window *v, *next = 0, *first = 0;
    for (v = m->bottom; v; v = v->above) {
        if ((!shown(v) && !(v->flags & WF_MIN)) || (v->flags & (WF_NOFOCUS | WF_EMBED)))
            continue;                           /* (a minimised one too: whoever gives it the focus brings it back;
                                                   not one shown inside another: its host is the one in the list) */
        if (!first || v->id < first->id)
            first = v;
        if (w && v->id > w->id && (!next || v->id < next->id))
            next = v;
    }
    return next ? next : first;
}

static const struct wm_cursor *cur_now(const struct wm *m)
{
    return m->cursor == WC_CUSTOM ? &m->custom : &cursors[m->cursor];
}

static void ptr_rect(const struct wm *m, struct gfx_rect *r)
{
    const struct wm_cursor *c = cur_now(m);
    r->x = m->px - c->hx, r->y = m->py - c->hy, r->w = c->w, r->h = c->h;
}

void wm_pointer(struct wm *m, s32 x, s32 y, int on)
{
    struct gfx_rect r;
    if (x == m->px && y == m->py && (on != 0) == m->pointer)
        return;
    ptr_rect(m, &r);
    if (m->pointer && !m->hw_pointer)
        damage(m, &r);
    m->px = x < 0 ? 0 : x >= m->w ? m->w - 1 : x;
    m->py = y < 0 ? 0 : y >= m->h ? m->h - 1 : y;
    m->pointer = on != 0;
    ptr_rect(m, &r);
    if (m->pointer && !m->hw_pointer)
        damage(m, &r);
}

void wm_cursor(struct wm *m, int shape, const struct wm_cursor *custom)
{
    struct gfx_rect r;
    u32 i;
    if (shape < 0 || shape >= WC_ALL || (shape == WC_CUSTOM && !custom))
        shape = WC_ARROW;
    if (shape == m->cursor) {
        if (shape != WC_CUSTOM)
            return;
        for (i = 0; i < sizeof *custom && ((const u8 *)custom)[i] == ((const u8 *)&m->custom)[i]; i++) ;
        if (i == sizeof *custom)
            return;                             /* (the same picture) */
    }
    ptr_rect(m, &r);
    if (m->pointer && !m->hw_pointer)
        damage(m, &r);
    if (shape == WC_CUSTOM)
        m->custom = *custom;
    m->cursor = (u8)shape;
    m->cursor_gen++;
    ptr_rect(m, &r);
    if (m->pointer && !m->hw_pointer)
        damage(m, &r);
}

int wm_pointer_rect(const struct wm *m, struct gfx_rect *r)
{
    if (!m->pointer || m->hw_pointer)
        return 0;
    ptr_rect(m, r);
    return 1;
}

void wm_pointer_again(struct wm *m)
{
    struct gfx_rect r;
    if (wm_pointer_rect(m, &r))
        damage(m, &r);
}

void wm_hw_pointer(struct wm *m, int on)
{
    struct gfx_rect r;
    if ((on != 0) == m->hw_pointer)
        return;
    m->hw_pointer = on != 0;
    ptr_rect(m, &r);
    if (m->pointer)                             /* (drawn now, or no longer) */
        damage(m, &r);
}

/* White where the shape is white (XOR 1), black where it is black (XOR 0), both opaque (AND 0); the rest the
   screen (AND 1, XOR 0): as draw_pointer() draws it, its top left corner the cursor's. */
void wm_pointer_masks(const struct wm *m, u8 and_mask[512], u8 xor_mask[512], s32 *hx, s32 *hy)
{
    const struct wm_cursor *c = cur_now(m);
    s32 x, y;
    for (y = 0; y < 64 * 8; y++)
        and_mask[y] = 0xFF, xor_mask[y] = 0;
    for (y = 0; y < c->h; y++)
        for (x = 0; x < c->w; x++) {
            u8 bit = (u8)(0x80 >> (x & 7));
            int edge = c->edge[y][x / 8] & bit, fill = c->fill[y][x / 8] & bit;
            if (edge || fill) {
                and_mask[y * 8 + x / 8] &= (u8)~bit;
                if (!edge)
                    xor_mask[y * 8 + x / 8] |= bit;
            }
        }
    *hx = c->hx, *hy = c->hy;
}

/* (2.18) The box of the outline's text, in its middle. 0: none. */
static int ghost_label(const struct wm *m, struct gfx_rect *r)
{
    if (!m->ghost_on || !m->ghost_text[0] || !m->look.font)
        return 0;
    r->w = gfx_text_width(m->look.font, m->ghost_text, -1) + 10;
    r->h = m->look.font->height + 6;
    r->x = m->ghost.x + (m->ghost.w - r->w) / 2;
    r->y = m->ghost.y + (m->ghost.h - r->h) / 2;
    return 1;
}

s32 wm_step_fit(s32 v, s32 base, s32 step, s32 lo, s32 hi)
{
    s32 n;
    if (step <= 0)
        return v;
    n = v > base ? (v - base) / step : 0;
    if (base + n * step < lo)
        n = (lo - base + step - 1) / step;
    if (base + n * step > hi)
        n = hi > base ? (hi - base) / step : 0;
    return base + n * step;
}

/* The outline's four sides, and its text. */
static void ghost_damage(struct wm *m)
{
    struct gfx_rect g = m->ghost, r;
    if (!m->ghost_on)
        return;
    if (ghost_label(m, &r))
        damage(m, &r);
    r = g, r.h = 2;
    damage(m, &r);
    r.y = g.y + g.h - 2;
    damage(m, &r);
    r = g, r.w = 2;
    damage(m, &r);
    r.x = g.x + g.w - 2;
    damage(m, &r);
}

void wm_ghost_sized(struct wm *m, const struct gfx_rect *r, const char *text)
{
    u32 i;
    if (!text || !r)
        text = "";
    for (i = 0; i < sizeof m->ghost_text - 1 && text[i] == m->ghost_text[i] && text[i]; i++)
        ;
    if (r && m->ghost_on && r->x == m->ghost.x && r->y == m->ghost.y && r->w == m->ghost.w && r->h == m->ghost.h
        && text[i] == m->ghost_text[i])
        return;
    ghost_damage(m);
    m->ghost_on = r != 0;
    if (r)
        m->ghost = *r;
    for (i = 0; i < sizeof m->ghost_text - 1 && text[i]; i++)
        m->ghost_text[i] = text[i];
    m->ghost_text[i] = 0;
    ghost_damage(m);
}

void wm_ghost(struct wm *m, const struct gfx_rect *r) { wm_ghost_sized(m, r, ""); }

void wm_ext(struct wm *m, struct wm_window *w, const struct gfx_surface *s)
{
    wm_ext_shown(m, w, s);
    wm_damage(m, w, 0);
}

void wm_ext_shown(struct wm *m, struct wm_window *w, const struct gfx_surface *s)
{
    (void)m;
    w->has_ext = s && s->w == w->store.w && s->h == w->store.h;
    if (w->has_ext)
        w->ext = *s;
}

static void over_put(struct gfx_rect *out, u32 room, u32 *n, const struct gfx_rect *r)
{
    if (r->w <= 0 || r->h <= 0 || !room)
        return;
    if (*n < room) {
        out[(*n)++] = *r;
    } else {                                    /* (no room: the last grows over it) */
        struct gfx_rect *l = &out[room - 1];
        s32 x1 = l->x + l->w > r->x + r->w ? l->x + l->w : r->x + r->w;
        s32 y1 = l->y + l->h > r->y + r->h ? l->y + l->h : r->y + r->h;
        l->x = l->x < r->x ? l->x : r->x, l->y = l->y < r->y ? l->y : r->y;
        l->w = x1 - l->x, l->h = y1 - l->y;
    }
}

static int ghost_label(const struct wm *m, struct gfx_rect *r);

u32 wm_over(const struct wm *m, const struct wm_window *w, struct gfx_rect *out, u32 room)
{
    const struct wm_window *v;
    struct gfx_rect g = m->ghost, r;
    u32 n = 0;
    for (v = w->above; v; v = v->above)
        if (shown(v))
            over_put(out, room, &n, &v->frame);
    if (m->ghost_on) {                          /* (its four sides and its text: as ghost_damage) */
        if (ghost_label(m, &r))
            over_put(out, room, &n, &r);
        r = g, r.h = 2;
        over_put(out, room, &n, &r);
        r.y = g.y + g.h - 2;
        over_put(out, room, &n, &r);
        r = g, r.w = 2;
        over_put(out, room, &n, &r);
        r.x = g.x + g.w - 2;
        over_put(out, room, &n, &r);
    }
    return n;
}

/* The window that is all there is to see, in pixels that are not the manager's (docs/v1/fullscreen-apps.md,
   F1): the topmost shown window that touches the screen, full screen, the whole of the screen its own, showing
   a surface of an app's of that size; and nothing the manager draws over the windows (the pointer, if the
   manager draws it; the outline of a move). Such a window can be shown by pointing the display at its pixels.
   NULL if there is none. */
struct wm_window *wm_scanout(const struct wm *m)
{
    struct wm_window *w;
    if (m->ghost_on || (m->pointer && !m->hw_pointer))
        return 0;
    for (w = m->top; w; w = w->below)
        if (shown(w) && w->frame.x < m->w && w->frame.y < m->h && w->frame.x + w->frame.w > 0
            && w->frame.y + w->frame.h > 0)
            break;
    if (!w || !(w->flags & WF_FULL) || !w->has_ext || w->presents || w->frame.x || w->frame.y || w->frame.w != m->w
        || w->frame.h != m->h || ((w->ext.w != m->w || w->ext.h != m->h) && !ownmode(w)))
        return 0;
    return w;                                   /* (WF_OWNMODE: its pixels may be smaller than the screen: shown as
                                                   they are only in a screen mode of their size, the caller's to
                                                   see to) */
}

void wm_screen(struct wm *m, s32 w, s32 h, const struct gfx_fmt *fmt)
{
    struct wm_window *v;
    int same = fmt->bpp == m->fmt.bpp && fmt->rpos == m->fmt.rpos && fmt->gpos == m->fmt.gpos && fmt->gsize == m->fmt.gsize;
    int bar = m->bar != 0;
    if (bar)
        wm_bar(m, 0);                           /* (its size is the screen's: made again) */
    m->fmt = *fmt;
    m->w = w;
    m->h = h;
    for (v = m->bottom; v && !same; v = v->above) {    /* pixels of another format mean nothing: cleared */
        struct gfx_surface s;
        void *mem;
        if (!v->presents)                       /* (a presented window's front keeps its own: converted, 2.28) */
            v->has_ext = 0;
        if (store_new(m, &s, &mem, v->store.w, v->store.h, kind_of(v)) == 0) {
            if (v->store.dev)
                v->store.dev->sync(&v->store);
            store_free(m, v);
            v->store = s;
            v->mem = mem;
        }
    }
    if (bar)
        wm_bar(m, 1);
    for (v = m->bottom; v; v = v->above)        /* those the manager places: to this screen's size */
        if (v->flags & WF_PLACED) {
            struct gfx_rect f;
            place_frame(m, v, &f);
            fit(m, v, &f);
        }
    bar_fit(m);
    wm_damage_all(m);
}

/* (2026-12-12, the theme overhaul) A theme's frame sizes: every framed window framed again round its client area
   where it is (those the manager places: placed again, as for a new screen); the boxes' side; all drawn again. */
void wm_sizes(struct wm *m, s32 border, s32 title_h, s32 box)
{
    struct wm_window *v;
    struct wm_look old = m->look;
    if (border < 1 || title_h < 8 || box < 4 || (m->look.border == border && m->look.title_h == title_h
                                                 && m->look.box == box))
        return;
    m->look.box = box;
    m->look.border = border, m->look.title_h = title_h;
    for (v = m->bottom; v; v = v->above) {      /* (each by its own frame's change: a tool window's is none) */
        s32 ob, oth, obx, nb, nth, nbx, ds, dt;
        if (!framed(v) || ownmode(v))
            continue;
        frame_sizes(&old, v, &ob, &oth, &obx);
        frame_sizes(&m->look, v, &nb, &nth, &nbx);
        ds = ob - nb, dt = 2 * ob + oth - (2 * nb + nth);
        if (!ds && !dt)
            continue;
        if (v->flags & WF_PLACED) {
            struct gfx_rect f;
            place_frame(m, v, &f);
            fit(m, v, &f);
        } else {
            set_frame(m, v, v->frame.x + ds, v->frame.y + dt);
        }
    }
    bar_fit(m);
    wm_damage_all(m);
}

/* (2026-12-12) A theme in force: its colours, its style, its typeface and its frame sizes (desk.c's, and the host's
   tests', so that both draw a theme alike). */
void wm_theme(struct wm *m, const struct theme_look *c)
{
    struct wm_look *l = &m->look;
    l->desk = c->desk, l->edge = c->edge, l->face = c->face, l->text = c->text, l->face_off = c->face_off;
    l->text_off = c->text_off, l->mark = c->mark, l->bar = c->bar, l->bar_text = c->bar_text, l->bar_on = c->bar_on;
    l->bar_on_text = c->bar_on_text;
    l->ground = c->ground, l->light = c->light, l->shade = c->shade, l->title2 = c->title2, l->desk2 = c->desk2;
    l->glow = c->glow, l->shadow = c->shadow, l->style = c->style;
    l->font = c->style.face == THEME_FACE_MONO ? &gfx_font_mono : &gfx_font_ui;
    l->bold = c->style.face == THEME_FACE_MONO ? &gfx_font_mono : &gfx_font_bold;
    wm_sizes(m, c->border, c->title, c->box);
}

/* ---- the composer */

static int fmt_same(const struct gfx_fmt *a, const struct gfx_fmt *b)
{
    return a->bpp == b->bpp && a->rpos == b->rpos && a->rsize == b->rsize && a->gpos == b->gpos && a->gsize == b->gsize
           && a->bpos == b->bpos && a->bsize == b->bsize;
}

/* Pixels of another format than the screen's (a presented window's front block after a depth change, 2.28): a
   row at a time, converted by the CPU, clipped as gfx_blit clips. */
static void blit_convert(struct gfx_surface *d, s32 dx, s32 dy, const struct gfx_surface *s, s32 w, s32 h)
{
    struct gfx_rect r = { dx, dy, w < s->w ? w : s->w, h < s->h ? h : s->h }, all = { 0, 0, d->w, d->h };
    s32 j;
    if (!gfx_rect_cut(&r, &d->clip) || !gfx_rect_cut(&r, &all))
        return;
    if (d->dev)
        d->dev->sync(d);
    if (s->dev)
        s->dev->sync(s);
    for (j = 0; j < r.h; j++)
        gfx_convert(&d->fmt, d->pix + (u32)(r.y + j) * d->pitch + (u32)r.x * (d->fmt.bpp / 8u), &s->fmt,
                    s->pix + (u32)(r.y - dy + j) * s->pitch + (u32)(r.x - dx) * (s->fmt.bpp / 8u), r.w, 0, r.x, r.y + j);
}

/* What of window w lies in the clip rectangle of the screen, drawn. */
/* ---- (2026-12-12, the theme overhaul) drawing by the theme's style */

static u32 mix(u32 a, u32 b, s32 n, s32 d)      /* a to b, n of d of the way */
{
    u32 out = 0, k;
    if (d <= 0)
        return a;
    for (k = 0; k < 24; k += 8) {
        s32 ca = (s32)(a >> k & 255), cb = (s32)(b >> k & 255);
        out |= (u32)(ca + (cb - ca) * n / d) << k;
    }
    return out;
}

static void bevel(struct gfx_surface *s, s32 x, s32 y, s32 w, s32 h, u32 lt, u32 dk)   /* a ring: lt above and
                                                   left, dk below and right (raised; the other way: sunken) */
{
    if (w < 2 || h < 2)
        return;
    gfx_fill(s, x, y, w - 1, 1, lt);
    gfx_fill(s, x, y + 1, 1, h - 2, lt);
    gfx_fill(s, x, y + h - 1, w, 1, dk);
    gfx_fill(s, x + w - 1, y, 1, h - 1, dk);
}

/* A window's border, b rings of it inside its frame: flat, every ring the edge's colour; bevelled, raised twice
   (the face above and left and the edge below and right outside, then light and shade), the face inside; ridged,
   the edge, a raised ring and a sunken one, the face inside. A neon glow (synthwave's): the ring inside the edge in
   its colour. */
static void frame_rings(const struct wm_look *l, struct gfx_surface *s, s32 x, s32 y, s32 w, s32 h, s32 b)
{
    s32 i;
    if (l->style.frame == THEME_FRAME_BEVEL)
        bevel(s, x, y, w, h, l->ground, l->edge);
    else
        gfx_frame(s, x, y, w, h, l->edge);
    for (i = 1; i < b; i++) {
        s32 rx = x + i, ry = y + i, rw = w - 2 * i, rh = h - 2 * i;
        if (i == 1 && l->glow != GFX_NONE)
            gfx_frame(s, rx, ry, rw, rh, l->glow);
        else if (l->style.frame == THEME_FRAME_FLAT)
            gfx_frame(s, rx, ry, rw, rh, l->edge);
        else if (i == 1)
            bevel(s, rx, ry, rw, rh, l->light, l->shade);
        else if (i == 2 && l->style.frame == THEME_FRAME_RIDGE)
            bevel(s, rx, ry, rw, rh, l->shade, l->light);
        else
            gfx_frame(s, rx, ry, rw, rh, l->ground);
    }
}

/* The title bar's ground: the focus's by the style (ribs, a gradient, scan lines), the others' plain. */
static void title_fill(const struct wm_look *l, struct gfx_surface *s, const struct gfx_rect *r, int focus)
{
    s32 i;
    u32 face = focus ? l->face : l->face_off;
    if (!focus || l->style.fill == THEME_FILL_SOLID) {
        gfx_fill(s, r->x, r->y, r->w, r->h, face);
        return;
    }
    if (l->style.fill == THEME_FILL_GRADIENT) {
        for (i = 0; i < r->h; i++)
            gfx_fill(s, r->x, r->y + i, r->w, 1, mix(face, l->title2, i, r->h - 1));
        return;
    }
    gfx_fill(s, r->x, r->y, r->w, r->h, face);
    if (l->style.fill == THEME_FILL_SCANLINES) {
        for (i = 1; i < r->h; i += 2)
            gfx_fill(s, r->x, r->y + i, r->w, 1, l->title2);
        return;
    }
    for (i = 3; i + 1 < r->h - 2; i += 2) {     /* ribs: a light line and a shade one, a pair every two rows */
        gfx_fill(s, r->x + 3, r->y + i, r->w - 6, 1, l->light);
        gfx_fill(s, r->x + 3, r->y + i + 1, r->w - 6, 1, l->title2);
    }
}

static void draw_window(const struct wm *m, struct gfx_surface *scr, struct wm_window *w)
{
    const struct wm_look *l = &m->look;
    struct gfx_rect c, in = scr->clip, bar, whole, keep = scr->clip;
    int focus = w == m->focus || (m->focus && (m->focus->flags & WF_EMBED) && m->focus->parent == w->id);   /* (or a
                                                   window shown inside it has it) */

    wm_client(m, w, &c);
    if (framed(w) && !(in.x >= c.x && in.y >= c.y && in.x + in.w <= c.x + c.w && in.y + in.h <= c.y + c.h)) {
        s32 b, th, bx, x = w->frame.x, y = w->frame.y, fw = w->frame.w, fh = w->frame.h;
        const struct gfx_font *tf = w->flags & WF_TOOL ? tool_font(l, w->title) : 0;   /* (a tool window's title) */
        frame_sizes(l, w, &b, &th, &bx);
        frame_rings(l, scr, x, y, fw, fh, b);   /* (the theme's style: a line, a bevel, a ridge; a glow) */
        if (l->style.frame == THEME_FRAME_FLAT || b < 2)
            gfx_fill(scr, x + b, y + b + th, fw - 2 * b, b, l->edge);
        else {                                  /* (between the title bar and the client area: the face, a line) */
            gfx_fill(scr, x + b, y + b + th, fw - 2 * b, b, l->ground);
            gfx_fill(scr, x + b, y + 2 * b + th - 1, fw - 2 * b, 1, l->shade);
        }
        bar.x = x + b, bar.y = y + b, bar.w = fw - 2 * b, bar.h = th;
        whole = bar;                            /* (the whole bar: bar is cut next to what is being drawn) */
        title_fill(l, scr, &bar, focus);
        if (gfx_rect_cut(&bar, &keep)) {        /* its boxes and the title, inside the bar and what is being drawn */
            u32 ink = focus ? l->text : l->text_off, back = focus ? l->face : l->face_off;
            s32 o = (th - bx) / 2, left = x + fw - b;
            struct gfx_rect r;
            gfx_clip(scr, &bar);
            if (l->style.frame != THEME_FRAME_FLAT) {   /* (the boxes on plain ground, not on ribs or lines) */
                struct gfx_rect k;
                s32 kx = x + fw - b;
                if (title_box(m, w, WH_MIN, &k) || title_box(m, w, WH_MAX, &k) || title_box(m, w, WH_CLOSE, &k))
                    kx = k.x;
                gfx_fill(scr, kx, bar.y, x + fw - b - kx, bar.h, back);
            }
            if (title_box(m, w, WH_CLOSE, &r)) {        /* a box, the mark's colour in front, with a cross */
                if (focus && l->mark != GFX_NONE)
                    gfx_fill(scr, r.x + o, r.y + o, bx, bx, l->mark);
                if (l->style.frame != THEME_FRAME_FLAT)
                    bevel(scr, r.x + o, r.y + o, bx, bx, l->light, l->shade);
                gfx_frame(scr, r.x + o, r.y + o, bx, bx, ink);
                gfx_mono(scr, r.x + o, r.y + o, &ico_cross[0][0], 10, 10, 2, ink, GFX_NONE);
                left = r.x;
            }
            if (title_box(m, w, WH_MAX, &r)) {
                if (w->flags & WF_MAX) {                /* restore: one box in front of another */
                    gfx_frame(scr, r.x + o + 3, r.y + o, bx - 3, bx - 3, ink);
                    gfx_fill(scr, r.x + o, r.y + o + 3, bx - 3, bx - 3, back);
                    gfx_frame(scr, r.x + o, r.y + o + 3, bx - 3, bx - 3, ink);
                } else {                                /* maximise: a box with a title bar of its own */
                    gfx_frame(scr, r.x + o, r.y + o, bx, bx, ink);
                    gfx_fill(scr, r.x + o, r.y + o + 1, bx, 1, ink);
                }
                left = r.x;
            }
            if (title_box(m, w, WH_MIN, &r)) {          /* minimise: a line along the bottom */
                gfx_fill(scr, r.x + o, r.y + o + bx - 2, bx, 2, ink);
                left = r.x;
            }
            r = bar;
            r.x = x + b, r.w = left - r.x - 2;
            if (r.w > 0 && gfx_rect_cut(&r, &bar)) {
                const struct gfx_font *f = tf ? tf : focus ? l->bold : l->font;
                s32 tx = x + b + (tf ? 3 : 6), ty = y + b + (th - (tf ? tf->height : l->bold->height)) / 2 + (tf ? 0 : 1);
                gfx_clip(scr, &r);
                if (l->style.centre) {          /* (centred in the whole bar, on a plate of plain ground over ribs:
                                                   not in the part being drawn, which put a second title at the left
                                                   where only part of a bar was drawn again, 2026-12-13) */
                    s32 tw = gfx_text_width(f, w->title, -1) + (w->has_icon && !tf ? 20 : 0);
                    s32 cx = whole.x + (whole.w - tw) / 2;
                    if (cx < tx)
                        cx = tx;
                    if (focus && l->style.fill == THEME_FILL_STRIPES)
                        gfx_fill(scr, cx - 6, whole.y + 1, tw + 12, whole.h - 2, back);
                    tx = cx;
                }
                if (w->has_icon && !tf) {               /* (no icon in a tool window's slim bar) */
                    draw_icon(scr, tx - 4, y + b + (th - 16) / 2, w->icon);
                    tx += 16;
                }
                tx = gfx_text(scr, tx, ty, f, w->title, -1, w->flags & WF_HUNG ? l->text_off : ink);
                if (w->flags & WF_HUNG)         /* its owner isn't answering */
                    gfx_text(scr, tx, ty, f, " (not answering)", -1, l->text_off);
            }
            gfx_clip(scr, &keep);
        }
    }
    if (ownmode(w)) {                           /* black round its pixels, to the screen's edges */
        s32 fx = w->frame.x, fy = w->frame.y, fw = w->frame.w, fh = w->frame.h;
        gfx_fill(scr, fx, fy, fw, c.y - fy, 0x000000);
        gfx_fill(scr, fx, c.y + c.h, fw, fy + fh - c.y - c.h, 0x000000);
        gfx_fill(scr, fx, c.y, c.x - fx, c.h, 0x000000);
        gfx_fill(scr, c.x + c.w, c.y, fx + fw - c.x - c.w, c.h, 0x000000);
    }
    {
        struct gfx_rect part = c;               /* (any of its client area: counted, for an app that presents) */
        if (gfx_rect_cut(&part, &keep))
            w->drawn++;
    }
    if (w->has_ext && !fmt_same(&w->ext.fmt, &scr->fmt))
        blit_convert(scr, c.x, c.y, &w->ext, c.w, c.h);
    else
        gfx_blit(scr, c.x, c.y, w->has_ext ? &w->ext : &w->store, 0, 0, c.w, c.h);
}

/* (2026-12-12) Effects: a window's corners rounded and its shadow, for framed windows that aren't maximised,
   snapped or full screen. Only the drawing: hit-testing stays on the frame's rectangle (a press in a cut-off corner
   or on a shadow is the window's beneath: wm_hit never sees these). */
static int fx_ok(const struct wm *m, const struct wm_window *w)     /* (effects on, and a window that has them) */
{
    return m->look.effects && framed(w) && !(w->flags & (WF_MAX | WF_SNAP_L | WF_SNAP_R));
}

static s32 fx_corner(const struct wm *m, const struct wm_window *w)   /* (a tool window's: half) */
{
    return fx_ok(m, w) ? (w->flags & WF_TOOL ? m->look.style.corner / 2 : m->look.style.corner) : 0;
}

static s32 isqrt(s32 v)
{
    s32 r = 0;
    while ((r + 1) * (r + 1) <= v)
        r++;
    return r;
}

/* The shadow: below and right of the frame, as deep as the style says, darkest by the window. */
static void draw_shadow(const struct wm *m, struct gfx_surface *scr, const struct wm_window *w)
{
    s32 sh = w->flags & WF_TOOL ? m->look.style.shadow / 2 : m->look.style.shadow, d, o;
    const struct gfx_rect *f = &w->frame;
    if (!sh || !fx_ok(m, w))
        return;
    o = sh / 2 + 1;                             /* (it starts a little in from the corners: light from above left) */
    for (d = 0; d < sh; d++) {
        u32 keep = (u32)(256 - 120 * (sh - d) / sh);
        gfx_shade(scr, f->x + f->w + d, f->y + o + d, 1, f->h - o, keep, m->look.shadow);
        gfx_shade(scr, f->x + o + d, f->y + f->h + d, f->w - o + 1, 1, keep, m->look.shadow);
    }
}

/* A window drawn with its corners rounded: its top and bottom rows each clipped in by the arc, the rest whole. */
static void draw_window(const struct wm *m, struct gfx_surface *scr, struct wm_window *w);
static void draw_shaped(const struct wm *m, struct gfx_surface *scr, struct wm_window *w)
{
    s32 r = fx_corner(m, w), i;
    struct gfx_rect keep = scr->clip, band;
    const struct gfx_rect *f = &w->frame;
    if (!r || f->h < 2 * r + 2 || f->w < 2 * r + 2) {
        draw_window(m, scr, w);
        return;
    }
    for (i = 0; i < r; i++) {
        s32 k = r - isqrt(r * r - (r - i) * (r - i)), y;
        for (y = 0; y < 2; y++) {
            band.x = f->x + k, band.w = f->w - 2 * k, band.h = 1;
            band.y = y ? f->y + f->h - 1 - i : f->y + i;
            if (gfx_rect_cut(&band, &keep)) {
                gfx_clip(scr, &band);
                draw_window(m, scr, w);
            }
        }
    }
    band.x = f->x, band.y = f->y + r, band.w = f->w, band.h = f->h - 2 * r;
    if (gfx_rect_cut(&band, &keep)) {
        gfx_clip(scr, &band);
        draw_window(m, scr, w);
    }
    gfx_clip(scr, &keep);
}

/* What is above every window: the outline (black outside, white inside: it
   shows on anything), and the pointer. */
static void draw_pointer(const struct wm *m, struct gfx_surface *scr)
{
    if (m->ghost_on) {
        gfx_frame(scr, m->ghost.x, m->ghost.y, m->ghost.w, m->ghost.h, 0x000000);
        gfx_frame(scr, m->ghost.x + 1, m->ghost.y + 1, m->ghost.w - 2, m->ghost.h - 2, 0xFFFFFF);
    }
    {
        struct gfx_rect r;                      /* (2.18) the size being made, in steps: black on white as the outline */
        if (ghost_label(m, &r)) {
            gfx_fill(scr, r.x, r.y, r.w, r.h, 0xFFFFFF);
            gfx_frame(scr, r.x, r.y, r.w, r.h, 0x000000);
            gfx_text(scr, r.x + 5, r.y + 3, m->look.font, m->ghost_text, -1, 0x000000);
        }
    }
    if (!m->pointer || m->hw_pointer)
        return;
    {
        const struct wm_cursor *c = cur_now(m);
        gfx_mono(scr, m->px - c->hx, m->py - c->hy, &c->fill[0][0], c->w, c->h, 4, 0xFFFFFF, GFX_NONE);
        gfx_mono(scr, m->px - c->hx, m->py - c->hy, &c->edge[0][0], c->w, c->h, 4, 0x000000, GFX_NONE);
    }
}

int wm_compose(struct wm *m, struct gfx_surface *scr)
{
    struct gfx_region todo = m->dirty, vis;
    struct gfx_rect all = { 0, 0, m->w, m->h }, bounds, keep = scr->clip;
    struct wm_window *w;
    u32 i;
    int rough = todo.rough;

    if (!todo.n)
        return 0;
    gfx_region_set(&m->dirty, 0);
    gfx_region_cut(&todo, &all);
    gfx_region_bounds(&todo, &bounds);
    if (m->look.effects) {                      /* (2026-12-12) bottom up in each piece: shadows on what is beneath,
                                                   corners showing it (the damage was grown for them: damage) */
        for (i = 0; i < todo.n; i++) {
            struct gfx_rect r = todo.r[i];
            gfx_clip(scr, &r);
            gfx_fill(scr, r.x, r.y, r.w, r.h, m->look.desk);
            for (w = m->bottom; w; w = w->above) {
                struct gfx_rect reach = w->frame;
                if (!shown(w))
                    continue;
                reach.w += m->look.style.shadow, reach.h += m->look.style.shadow;
                if (!gfx_rect_cut(&reach, &r))
                    continue;
                draw_shadow(m, scr, w);
                draw_shaped(m, scr, w);
            }
            draw_pointer(m, scr);
        }
        gfx_clip(scr, &keep);
        return 1;
    }
    for (w = m->top; w && todo.n && !rough; w = w->below) {
        if (!shown(w))
            continue;
        vis = todo;
        gfx_region_cut(&vis, &w->frame);
        for (i = 0; i < vis.n; i++) {
            gfx_clip(scr, &vis.r[i]);
            draw_window(m, scr, w);
            draw_pointer(m, scr);
        }
        gfx_region_sub(&todo, &w->frame);
        rough = todo.rough;
    }
    if (rough) {                                /* too many pieces: everything in the bounds, from the bottom up */
        gfx_clip(scr, &bounds);
        gfx_fill(scr, bounds.x, bounds.y, bounds.w, bounds.h, m->look.desk);
        for (w = m->bottom; w; w = w->above)
            if (shown(w))
                draw_window(m, scr, w);
        draw_pointer(m, scr);
    } else {
        for (i = 0; i < todo.n; i++) {          /* what no window covers */
            gfx_clip(scr, &todo.r[i]);
            gfx_fill(scr, todo.r[i].x, todo.r[i].y, todo.r[i].w, todo.r[i].h, m->look.desk);
            draw_pointer(m, scr);
        }
    }
    gfx_clip(scr, &keep);
    return 1;
}
