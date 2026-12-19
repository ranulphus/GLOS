/* A window's frame: its sizes, its parts and its drawing (kernel/include/frame.h; 2026-12-14, step M1 of
 * docs/v1/toolkit-parity-plan.md). Moved out of wm.c as it was, so that the toolkit's MDI children are framed by the
 * same code: a framed window, top to bottom, is its border, its title bar, a line, the client area and its border. */
#include "frame.h"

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
    0xCC6633, 0x999999,                 /* (the task bar's accent and minimised titles: Slate's orange and grey) */
};

/* The close box's cross, 10 by 10. */
static const u8 ico_cross[10][2] = {
    { 0x00, 0x00 }, { 0x00, 0x00 }, { 0x21, 0x00 }, { 0x12, 0x00 }, { 0x0C, 0x00 }, { 0x0C, 0x00 }, { 0x12, 0x00 },
    { 0x21, 0x00 }, { 0x00, 0x00 }, { 0x00, 0x00 },
};

void frame_look(struct wm_look *l, const struct theme_look *c)
{
    l->desk = c->desk, l->edge = c->edge, l->face = c->face, l->text = c->text, l->face_off = c->face_off;
    l->text_off = c->text_off, l->mark = c->mark, l->bar = c->bar, l->bar_text = c->bar_text, l->bar_on = c->bar_on;
    l->bar_on_text = c->bar_on_text;
    l->ground = c->ground, l->light = c->light, l->shade = c->shade, l->title2 = c->title2, l->desk2 = c->desk2;
    l->glow = c->glow, l->shadow = c->shadow, l->style = c->style;
    l->font = c->style.face == THEME_FACE_MONO ? &gfx_font_mono : &gfx_font_ui;
    l->bold = c->style.face == THEME_FACE_MONO ? &gfx_font_mono : &gfx_font_bold;
    l->small = &gfx_font_small, l->tool_title = wm_look_default.tool_title;
    l->border = c->border, l->title_h = c->title, l->box = c->box;
    l->accent = c->accent, l->bar_dim = c->bar_dim;
}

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
   to resize is still the border and WM_GRAB outside it (frame_part), 4 pixels with a line's border. */
void frame_sizes(const struct wm_look *l, u32 flags, s32 *b, s32 *th, s32 *bx)
{
    if (flags & WF_TOOL) {
        *b = 1, *th = l->tool_title;
        *bx = l->box < l->tool_title - 4 ? l->box : l->tool_title - 4;
    } else {
        *b = (flags & WF_FIXED) && l->border > 1 ? l->border / 2 : l->border;
        *th = l->title_h, *bx = l->box;
    }
}

int frame_can(u32 flags, int part)
{
    if (part == WH_SIZE)
        return !(flags & (WF_FIXED | WF_MAX));
    if (part == WH_MAX)
        return !(flags & (WF_FIXED | WF_TOOL));        /* (a tool window: a close box alone) */
    if (part == WH_MIN)
        return !(flags & WF_NOMIN);
    return 0;
}

/* The title bar's boxes, from the right: close, maximise (or restore), minimise, each a square of the bar's
   height. 0 if the frame hasn't that one. */
int frame_box(const struct wm_look *l, const struct frame *f, int part, struct gfx_rect *r)
{
    s32 b, cell, bx, x;
    frame_sizes(l, f->flags, &b, &cell, &bx);
    x = f->r.x + f->r.w - b - cell;
    r->y = f->r.y + b;
    r->w = r->h = cell;
    r->x = x;
    if (part == WH_CLOSE)
        return 1;
    if (frame_can(f->flags, WH_MAX)) {
        r->x = x -= cell;
        if (part == WH_MAX)
            return 1;
    } else if (part == WH_MAX)
        return 0;
    r->x = x - cell;
    return part == WH_MIN && frame_can(f->flags, WH_MIN);
}

void frame_client(const struct wm_look *l, const struct frame *f, struct gfx_rect *c)
{
    s32 b, th, bx;
    frame_sizes(l, f->flags, &b, &th, &bx);
    c->x = f->r.x + b;
    c->y = f->r.y + 2 * b + th;
    c->w = f->r.w - 2 * b;
    c->h = f->r.h - 3 * b - th;
}

int frame_part(const struct wm_look *l, const struct frame *f, s32 x, s32 y)
{
    s32 fx = f->r.x, fy = f->r.y, fw = f->r.w, fh = f->r.h, b, th, bx;
    struct gfx_rect c, box;
    frame_sizes(l, f->flags, &b, &th, &bx);
    frame_client(l, f, &c);
    if (frame_can(f->flags, WH_SIZE)) {         /* its edges: the border, the title bar's top two rows, and outside */
        int n = y < fy + b + 2, so = y >= fy + fh - b, we = x < fx + b, e = x >= fx + fw - b;
        int nn = y < fy + FRAME_CORNER, ns = y >= fy + fh - FRAME_CORNER, nw = x < fx + FRAME_CORNER;
        int ne = x >= fx + fw - FRAME_CORNER;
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
        if (frame_box(l, f, WH_CLOSE, &box) && x >= box.x && x < box.x + box.w)
            return WH_CLOSE;
        if (frame_box(l, f, WH_MAX, &box) && x >= box.x && x < box.x + box.w)
            return WH_MAX;
        if (frame_box(l, f, WH_MIN, &box) && x >= box.x && x < box.x + box.w)
            return WH_MIN;
        return WH_TITLE;
    }
    return WH_BORDER;
}

/* ---- drawing, by the theme's style (2026-12-12, the theme overhaul) */

/* A window's picture, 16 by 16, its pixels with alpha of 80h or more. */
void frame_icon(struct gfx_surface *s, s32 x, s32 y, const u32 *icon)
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

void frame_bevel(struct gfx_surface *s, s32 x, s32 y, s32 w, s32 h, u32 lt, u32 dk)   /* a ring: lt above and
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
        frame_bevel(s, x, y, w, h, l->ground, l->edge);
    else
        gfx_frame(s, x, y, w, h, l->edge);
    for (i = 1; i < b; i++) {
        s32 rx = x + i, ry = y + i, rw = w - 2 * i, rh = h - 2 * i;
        if (i == 1 && l->glow != GFX_NONE)
            gfx_frame(s, rx, ry, rw, rh, l->glow);
        else if (l->style.frame == THEME_FRAME_FLAT)
            gfx_frame(s, rx, ry, rw, rh, l->edge);
        else if (i == 1)
            frame_bevel(s, rx, ry, rw, rh, l->light, l->shade);
        else if (i == 2 && l->style.frame == THEME_FRAME_RIDGE)
            frame_bevel(s, rx, ry, rw, rh, l->shade, l->light);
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

void frame_draw(const struct wm_look *l, struct gfx_surface *scr, const struct frame *f)
{
    struct gfx_rect c, in = scr->clip, bar, whole, keep = scr->clip;
    s32 b, th, bx, x = f->r.x, y = f->r.y, fw = f->r.w, fh = f->r.h;
    const struct gfx_font *tf;
    int focus = f->focus;

    frame_client(l, f, &c);
    if (in.x >= c.x && in.y >= c.y && in.x + in.w <= c.x + c.w && in.y + in.h <= c.y + c.h)
        return;                                 /* (only the client area is being drawn) */
    tf = f->flags & WF_TOOL ? tool_font(l, f->title) : 0;     /* (a tool window's title) */
    frame_sizes(l, f->flags, &b, &th, &bx);
    frame_rings(l, scr, x, y, fw, fh, b);       /* (the theme's style: a line, a bevel, a ridge; a glow) */
    if (l->style.frame == THEME_FRAME_FLAT || b < 2)
        gfx_fill(scr, x + b, y + b + th, fw - 2 * b, b, l->edge);
    else {                                      /* (between the title bar and the client area: the face, a line) */
        gfx_fill(scr, x + b, y + b + th, fw - 2 * b, b, l->ground);
        gfx_fill(scr, x + b, y + 2 * b + th - 1, fw - 2 * b, 1, l->shade);
    }
    bar.x = x + b, bar.y = y + b, bar.w = fw - 2 * b, bar.h = th;
    whole = bar;                                /* (the whole bar: bar is cut next to what is being drawn) */
    title_fill(l, scr, &bar, focus);
    if (gfx_rect_cut(&bar, &keep)) {            /* its boxes and the title, inside the bar and what is being drawn */
        u32 ink = focus ? l->text : l->text_off, back = focus ? l->face : l->face_off;
        s32 o = (th - bx) / 2, left = x + fw - b;
        struct gfx_rect r;
        gfx_clip(scr, &bar);
        if (l->style.frame != THEME_FRAME_FLAT) {   /* (the boxes on plain ground, not on ribs or lines) */
            struct gfx_rect k;
            s32 kx = x + fw - b;
            if (frame_box(l, f, WH_MIN, &k) || frame_box(l, f, WH_MAX, &k) || frame_box(l, f, WH_CLOSE, &k))
                kx = k.x;
            gfx_fill(scr, kx, bar.y, x + fw - b - kx, bar.h, back);
        }
        if (frame_box(l, f, WH_CLOSE, &r)) {    /* a box, the mark's colour in front, with a cross */
            if (focus && l->mark != GFX_NONE)
                gfx_fill(scr, r.x + o, r.y + o, bx, bx, l->mark);
            if (l->style.frame != THEME_FRAME_FLAT)
                frame_bevel(scr, r.x + o, r.y + o, bx, bx, l->light, l->shade);
            gfx_frame(scr, r.x + o, r.y + o, bx, bx, ink);
            gfx_mono(scr, r.x + o, r.y + o, &ico_cross[0][0], 10, 10, 2, ink, GFX_NONE);
            left = r.x;
        }
        if (frame_box(l, f, WH_MAX, &r)) {
            if (f->flags & WF_MAX) {            /* restore: one box in front of another */
                gfx_frame(scr, r.x + o + 3, r.y + o, bx - 3, bx - 3, ink);
                gfx_fill(scr, r.x + o, r.y + o + 3, bx - 3, bx - 3, back);
                gfx_frame(scr, r.x + o, r.y + o + 3, bx - 3, bx - 3, ink);
            } else {                            /* maximise: a box with a title bar of its own */
                gfx_frame(scr, r.x + o, r.y + o, bx, bx, ink);
                gfx_fill(scr, r.x + o, r.y + o + 1, bx, 1, ink);
            }
            left = r.x;
        }
        if (frame_box(l, f, WH_MIN, &r)) {      /* minimise: a line along the bottom */
            gfx_fill(scr, r.x + o, r.y + o + bx - 2, bx, 2, ink);
            left = r.x;
        }
        r = bar;
        r.x = x + b, r.w = left - r.x - 2;
        if (r.w > 0 && gfx_rect_cut(&r, &bar)) {
            const struct gfx_font *fn = tf ? tf : focus ? l->bold : l->font;
            s32 tx = x + b + (tf ? 3 : 6), ty = y + b + (th - (tf ? tf->height : l->bold->height)) / 2 + (tf ? 0 : 1);
            gfx_clip(scr, &r);
            if (l->style.centre) {              /* (centred in the whole bar, on a plate of plain ground over ribs:
                                                   not in the part being drawn, which put a second title at the left
                                                   where only part of a bar was drawn again, 2026-12-13) */
                s32 tw = gfx_text_width(fn, f->title, -1) + (f->icon && !tf ? 20 : 0);
                s32 cx = whole.x + (whole.w - tw) / 2;
                if (cx < tx)
                    cx = tx;
                if (focus && l->style.fill == THEME_FILL_STRIPES)
                    gfx_fill(scr, cx - 6, whole.y + 1, tw + 12, whole.h - 2, back);
                tx = cx;
            }
            if (f->icon && !tf) {               /* (no icon in a tool window's slim bar) */
                frame_icon(scr, tx - 4, y + b + (th - 16) / 2, f->icon);
                tx += 16;
            }
            tx = gfx_text(scr, tx, ty, fn, f->title, -1, f->flags & WF_HUNG ? l->text_off : ink);
            if (f->flags & WF_HUNG)             /* its owner isn't answering */
                gfx_text(scr, tx, ty, fn, " (not answering)", -1, l->text_off);
        }
        gfx_clip(scr, &keep);
    }
}
