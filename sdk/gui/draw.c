/* The toolkit's drawing (docs/gui.md): the Slate look's pieces, on the 2D
 * library. Lines a pixel wide in black, faces in the palette cube's greys;
 * nothing shaded or bevelled. */
#include "guiint.h"

void gui_fill(struct gfx_surface *s, const struct gfx_rect *r, unsigned rgb) { gfx_fill(s, r->x, r->y, r->w, r->h, rgb); }
void gui_frame(struct gfx_surface *s, const struct gfx_rect *r, unsigned rgb) { gfx_frame(s, r->x, r->y, r->w, r->h, rgb); }

/* ---- text */

/* One UTF-8 character's code point and length (a stray byte is itself). */
static unsigned utf8(const char *p, int *len)
{
    const unsigned char *u = (const unsigned char *)p;
    if (u[0] < 0x80 || !u[1]) {
        *len = 1;
        return u[0];
    }
    if ((u[0] & 0xE0) == 0xC0 && (u[1] & 0xC0) == 0x80) {
        *len = 2;
        return ((u[0] & 0x1Fu) << 6) | (u[1] & 0x3Fu);
    }
    if ((u[0] & 0xF0) == 0xE0 && (u[1] & 0xC0) == 0x80 && (u[2] & 0xC0) == 0x80) {
        *len = 3;
        return ((u[0] & 0x0Fu) << 12) | ((u[1] & 0x3Fu) << 6) | (u[2] & 0x3Fu);
    }
    *len = 1;
    return u[0];
}

int gui_char_w(const struct gfx_font *f, unsigned c)
{
    char b[4];
    int n;
    if (c < 0x80) {
        b[0] = (char)c;
        n = 1;
    } else {
        b[0] = (char)(0xC0 | (c >> 6));
        b[1] = (char)(0x80 | (c & 0x3F));
        n = 2;
    }
    return gfx_text_width(gui_font_or_ui(f), b, n);
}

void gui_strip_amp(char *out, const char *in, int room)
{
    int n = 0;
    for (; *in && n < room - 1; in++) {
        if (*in == '&') {
            if (in[1] == '&')
                in++;
            else
                continue;
        }
        out[n++] = *in;
    }
    out[n] = 0;
}

int gui_text_w(const struct gfx_font *f, const char *text)
{
    char buf[256];
    gui_strip_amp(buf, text ? text : "", sizeof buf);
    return gfx_text_width(gui_font_or_ui(f), buf, -1);
}

void gui_draw_text(struct gfx_surface *s, int x, int y, const struct gfx_font *f, const char *text, unsigned rgb)
{
    const char *p;
    int pen = x;
    if (!text)
        return;
    f = gui_font_or_ui(f);
    for (p = text; *p; ) {
        int len;
        unsigned c;
        if (*p == '&' && p[1] && p[1] != '&') {
            int at = pen;
            utf8(p + 1, &len);
            pen = gfx_text(s, pen, y, f, p + 1, len, rgb);
            gfx_fill(s, at, y + f->ascent + 1, pen - at - 1 > 0 ? pen - at - 1 : 1, 1, rgb);
            p += 1 + len;
            continue;
        }
        if (*p == '&')                          /* "&&" */
            p++;
        c = utf8(p, &len);
        (void)c;
        pen = gfx_text(s, pen, y, f, p, len, rgb);
        p += len;
    }
}

int gui_text_pen(const struct gfx_font *f, const char *text, int upto)
{
    const char *p = text;
    int pen = 0, len;
    f = gui_font_or_ui(f);
    while (*p && (upto < 0 || p - text < upto)) {      /* (gui_draw_text's pieces, measured as gfx_text moves) */
        if (*p == '&' && p[1] && p[1] != '&') {
            utf8(p + 1, &len);
            pen += gfx_text_width(f, p + 1, len);
            p += 1 + len;
            continue;
        }
        if (*p == '&')
            p++;
        utf8(p, &len);
        pen += gfx_text_width(f, p, len);
        p += len;
    }
    return pen;
}

/* (gui_font_overhang's: the last fonts asked, as they were then, with the coverage they had. Their glyph tables, and
   SMOOTH.DAT's coverage, are kept for the program's life; a scaled font's, made and dropped as drawn, aren't asked.) */
static struct overhang {
    const struct gfx_glyph *glyph;
    const struct gfx_aa_glyph *aa;
    const unsigned char *bits;
    unsigned count, missing, nmore, height;
    int before, after;
} overhangs[4];
static unsigned overhang_next;

int gui_font_overhang(const struct gfx_font *f, int *before, int *after)
{
    const struct gfx_aa *a;
    const struct gfx_aa_glyph *ag = NULL;
    struct overhang *o;
    unsigned n, i;
    int b = 0, e = 0;
    *before = *after = 0;
    if (!f || f->need || !f->glyph)
        return -1;
    for (a = gui_fonts_aa(); a; a = a->next)   /* (the coverage gfx_text blends for f: matched as it matches it) */
        if (a->font == f) {
            ag = a->glyph;
            break;
        }
    for (i = 0; i < sizeof overhangs / sizeof overhangs[0]; i++) {
        o = &overhangs[i];
        if (o->glyph == f->glyph && o->aa == ag && o->bits == f->bits && o->count == f->count
            && o->missing == f->missing && o->nmore == f->nmore && o->height == f->height) {
            *before = o->before, *after = o->after;
            return 0;
        }
    }
    n = f->count > f->missing + 1u ? f->count : f->missing + 1u;      /* (all its glyphs: its ranges' too) */
    for (i = 0; i < f->nmore; i++)
        if (f->more[i].at + (unsigned)f->more[i].count > n)
            n = f->more[i].at + (unsigned)f->more[i].count;
    for (i = 0; i < n; i++) {
        const struct gfx_glyph *g = &f->glyph[i];
        if (g->width) {
            if (-g->left > b)
                b = -g->left;
            if (g->left + g->width - g->advance > e)
                e = g->left + g->width - g->advance;
        }
        if (ag && i <= f->missing && ag[i].width) {     /* (SMOOTH.DAT's: one for each glyph, the box the last) */
            if (-ag[i].left > b)
                b = -ag[i].left;
            if (ag[i].left + ag[i].width - g->advance > e)
                e = ag[i].left + ag[i].width - g->advance;
        }
    }
    o = &overhangs[overhang_next++ % (sizeof overhangs / sizeof overhangs[0])];
    o->glyph = f->glyph, o->aa = ag, o->bits = f->bits, o->count = f->count, o->missing = f->missing;
    o->nmore = f->nmore, o->height = f->height, o->before = b, o->after = e;
    *before = b, *after = e;
    return 0;
}

/* Bytes as Latin-1 (a file's text, M9: one byte, one character), in UTF-8 pieces. */
void gui_text_latin1(struct gfx_surface *s, int x, int y, const struct gfx_font *f, const char *bytes, int n,
                     unsigned rgb)
{
    char buf[256];
    int i = 0;
    f = gui_font_or_ui(f);
    while (i < n) {
        int o = 0;
        while (i < n && o < (int)sizeof buf - 2) {
            unsigned char c = (unsigned char)bytes[i++];
            if (c < 0x20)
                c = ' ';
            if (c < 0x80) {
                buf[o++] = (char)c;
            } else {
                buf[o++] = (char)(0xC0 | (c >> 6));
                buf[o++] = (char)(0x80 | (c & 0x3F));
            }
        }
        x = gfx_text(s, x, y, f, buf, o, rgb);
    }
}

int gui_latin1_w(const struct gfx_font *f, const char *bytes, int n)
{
    int w = 0, i;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)bytes[i];
        w += gui_char_w(f, c < 0x20 ? ' ' : c);
    }
    return w;
}

void gui_text_fit(struct gfx_surface *s, int x, int y, int w, const struct gfx_font *f, const char *text,
                  unsigned rgb)
{
    int n, dots;
    f = gui_font_or_ui(f);
    n = (int)strlen(text), dots = gfx_text_width(f, "...", 3);
    if (gfx_text_width(f, text, n) <= w) {
        gfx_text(s, x, y, f, text, n, rgb);
        return;
    }
    while (n > 0) {
        n--;
        while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80)       /* (a whole character) */
            n--;
        if (gfx_text_width(f, text, n) + dots <= w)
            break;
    }
    x = gfx_text(s, x, y, f, text, n, rgb);
    gfx_text(s, x, y, f, "...", 3, rgb);
}

/* ---- pieces */

void gui_draw_focus(struct gfx_surface *s, const struct gfx_rect *r)
{
    int i;
    for (i = 0; i < r->w; i += 2) {
        gfx_fill(s, r->x + i, r->y, 1, 1, GUI_LINE);
        gfx_fill(s, r->x + i, r->y + r->h - 1, 1, 1, GUI_LINE);
    }
    for (i = 0; i < r->h; i += 2) {
        gfx_fill(s, r->x, r->y + i, 1, 1, GUI_LINE);
        gfx_fill(s, r->x + r->w - 1, r->y + i, 1, 1, GUI_LINE);
    }
}

/* (2.27) A ring: lt above and left, dk below and right. */
void gui_draw_bevel(struct gfx_surface *s, const struct gfx_rect *r, unsigned lt, unsigned dk)
{
    if (r->w < 2 || r->h < 2)
        return;
    gfx_fill(s, r->x, r->y, r->w - 1, 1, lt);
    gfx_fill(s, r->x, r->y + 1, 1, r->h - 2, lt);
    gfx_fill(s, r->x, r->y + r->h - 1, r->w, 1, dk);
    gfx_fill(s, r->x + r->w - 1, r->y, 1, r->h - 1, dk);
}

/* (fill 0: the edge alone, the ground inside left: a transparent button's, parity plan S2) */
static void box(struct gfx_surface *s, const struct gfx_rect *r, unsigned face, int pressed, int fill)
{
    if (fill)
        gfx_fill(s, r->x + 1, r->y + 1, r->w - 2, r->h - 2, pressed ? GUI_DIM : face);
    if (gui_theme.bevel == GLOS_BEVEL_SOFT && r->w > 4 && r->h > 4) {     /* (2.27) a light edge and a shade one,
                                                   the outline's corners rounded off */
        unsigned lt = gui_theme.colour2[GLOS_ROLE2_LIGHT];
        gfx_fill(s, r->x + 1, r->y, r->w - 2, 1, GUI_LINE);
        gfx_fill(s, r->x + 1, r->y + r->h - 1, r->w - 2, 1, GUI_LINE);
        gfx_fill(s, r->x, r->y + 1, 1, r->h - 2, GUI_LINE);
        gfx_fill(s, r->x + r->w - 1, r->y + 1, 1, r->h - 2, GUI_LINE);
        gfx_fill(s, r->x + 1, r->y + 1, r->w - 3, 1, pressed ? GUI_SHADE : lt);
        gfx_fill(s, r->x + 1, r->y + 2, 1, r->h - 4, pressed ? GUI_SHADE : lt);
        gfx_fill(s, r->x + 2, r->y + r->h - 2, r->w - 3, 1, pressed ? lt : GUI_DIM);
        gfx_fill(s, r->x + r->w - 2, r->y + 1, 1, r->h - 3, pressed ? lt : GUI_DIM);
        return;
    }
    if (gui_theme.bevel == GLOS_BEVEL_DEEP && r->w > 4 && r->h > 4) {     /* (2.27) two rings: light and the line
                                                   outside, lighter and shade inside; sunken when pressed */
        unsigned lt = gui_theme.colour2[GLOS_ROLE2_LIGHT];
        gui_draw_bevel(s, r, pressed ? GUI_LINE : lt, pressed ? lt : GUI_LINE);
        {
            struct gfx_rect in = { r->x + 1, r->y + 1, r->w - 2, r->h - 2 };
            gui_draw_bevel(s, &in, pressed ? GUI_SHADE : face, pressed ? face : GUI_SHADE);
        }
        return;
    }
    gui_frame(s, r, GUI_LINE);
    if (!pressed && gui_theme.bevel != GLOS_BEVEL_FLAT) {      /* (a shadow a pixel deep along the bottom and right) */
        gfx_fill(s, r->x + 1, r->y + r->h - 2, r->w - 2, 1, GUI_DIM);
        gfx_fill(s, r->x + r->w - 2, r->y + 1, 1, r->h - 2, GUI_DIM);
    }
}

void gui_draw_box(struct gfx_surface *s, const struct gfx_rect *r, unsigned face, int pressed)
{
    box(s, r, face, pressed, 1);
}

void gui_draw_box_edge(struct gfx_surface *s, const struct gfx_rect *r, int pressed)
{
    box(s, r, GUI_FACE, pressed, 0);
}

void gui_draw_field(struct gfx_surface *s, const struct gfx_rect *r, int enabled)
{
    gfx_fill(s, r->x + 1, r->y + 1, r->w - 2, r->h - 2, enabled ? GUI_FIELD : GUI_FACE);
    gui_frame(s, r, enabled ? GUI_LINE : GUI_DIM);
}

void gui_field_edge(struct gui_widget *w, struct gfx_surface *s, const struct gfx_rect *r, int enabled, int over)
{
    struct gfx_rect g = *r;
    if (!w->ext || !w->ext->edged) {            /* (a widget with no edges: the one test) */
        gui_draw_field(s, r, enabled);
        return;
    }
    if (over ? gui_own_edge(w, s, &g) : w->ext->border == GUI_BORDER_THEME)
        gui_draw_field(s, &g, enabled);
    else                                        /* (a style's border round it: its ground alone) */
        gfx_fill(s, g.x, g.y, g.w, g.h, enabled ? GUI_FIELD : GUI_FACE);
}

/* A glyph's mask (icons.c) in one colour. */
static void mask(struct gfx_surface *s, int x, int y, const unsigned char *icon, int side, unsigned rgb)
{
    if (side >= GUI_ICON_W)             /* (16 pixels, in the middle of a larger place) */
        gfx_mono(s, x + (side - GUI_ICON_W) / 2, y + (side - GUI_ICON_W) / 2, icon + 4, GUI_ICON_W, GUI_ICON_W, 2, rgb,
                 GFX_NONE);
}

void gui_draw_icon_ink(struct gfx_surface *s, int x, int y, const unsigned char *icon, int side, unsigned ink)
{
    if (icon && GUI_MASK_MAGIC(icon))
        mask(s, x, y, icon, side, ink);
    else
        gui_draw_icon(s, x, y, icon, side);
}

void gui_draw_icon(struct gfx_surface *s, int x, int y, const unsigned char *icon, int side)
{
    int i, j;
    if (!icon)
        return;
    if (GUI_MASK_MAGIC(icon)) {
        mask(s, x, y, icon, side, GUI_TEXT);
        return;
    }
    for (j = 0; j < side; j++)
        for (i = 0; i < side; i++) {
            unsigned c = icon[j * side + i];
            if (c)
                gfx_fill(s, x + i, y + j, 1, 1,
                         (unsigned)gfx_palette[c][0] << 16 | (unsigned)gfx_palette[c][1] << 8 | gfx_palette[c][2]);
        }
}

/* An icon's shape alone, in the colour of what can't be used now. */
void gui_draw_icon_dim(struct gfx_surface *s, int x, int y, const unsigned char *icon, int side)
{
    int i, j;
    if (!icon)
        return;
    if (GUI_MASK_MAGIC(icon)) {
        mask(s, x, y, icon, side, GUI_DIM);
        return;
    }
    for (j = 0; j < side; j++)
        for (i = 0; i < side; i++)
            if (icon[j * side + i])
                gfx_fill(s, x + i, y + j, 1, 1, GUI_DIM);
}

/* A filled triangle 7 wide and 4 high (or 4 wide and 7 high) about cx, cy. */
void gui_draw_arrow(struct gfx_surface *s, int cx, int cy, int dir, unsigned rgb)
{
    int i;
    for (i = 0; i < 4; i++) {
        switch (dir) {
        case 0: gfx_fill(s, cx - i, cy - 2 + i, 2 * i + 1, 1, rgb); break;
        case 1: gfx_fill(s, cx - 3 + i, cy - 2 + i, 7 - 2 * i, 1, rgb); break;
        case 2: gfx_fill(s, cx - 2 + i, cy - i, 1, 2 * i + 1, rgb); break;
        default: gfx_fill(s, cx - 2 + i, cy - 3 + i, 1, 7 - 2 * i, rgb); break;
        }
    }
}

static const unsigned char tick[9] = { 0x01, 0x03, 0x07, 0x8E, 0xDC, 0xF8, 0x70, 0x20, 0x00 };

void gui_draw_check(struct gfx_surface *s, int x, int y, int on, int enabled)
{
    gfx_fill(s, x + 1, y + 1, 11, 11, enabled ? GUI_FIELD : GUI_FACE);
    gfx_frame(s, x, y, 13, 13, enabled ? GUI_LINE : GUI_DIM);
    if (on)
        gfx_mono(s, x + 2, y + 2, tick, 8, 9, 1, enabled ? GUI_FIELD_TEXT : GUI_DIM, GFX_NONE);
}

static const unsigned char ring[13][2] = {
    { 0x0F, 0x80 }, { 0x30, 0x60 }, { 0x40, 0x10 }, { 0x40, 0x10 }, { 0x80, 0x08 }, { 0x80, 0x08 }, { 0x80, 0x08 },
    { 0x80, 0x08 }, { 0x80, 0x08 }, { 0x40, 0x10 }, { 0x40, 0x10 }, { 0x30, 0x60 }, { 0x0F, 0x80 } };
static const unsigned char disc[13][2] = {
    { 0x0F, 0x80 }, { 0x3F, 0xE0 }, { 0x7F, 0xF0 }, { 0x7F, 0xF0 }, { 0xFF, 0xF8 }, { 0xFF, 0xF8 }, { 0xFF, 0xF8 },
    { 0xFF, 0xF8 }, { 0xFF, 0xF8 }, { 0x7F, 0xF0 }, { 0x7F, 0xF0 }, { 0x3F, 0xE0 }, { 0x0F, 0x80 } };
static const unsigned char dot[5] = { 0x70, 0xF8, 0xF8, 0xF8, 0x70 };

void gui_draw_radio(struct gfx_surface *s, int x, int y, int on, int enabled)
{
    gfx_mono(s, x, y, &disc[0][0], 13, 13, 2, enabled ? GUI_FIELD : GUI_FACE, GFX_NONE);
    gfx_mono(s, x, y, &ring[0][0], 13, 13, 2, enabled ? GUI_LINE : GUI_DIM, GFX_NONE);
    if (on)
        gfx_mono(s, x + 4, y + 4, dot, 5, 5, 1, enabled ? GUI_FIELD_TEXT : GUI_DIM, GFX_NONE);
}

/* ---- scroll bars: arrows at the ends, a trough, a thumb its size by what shows */

static void sb_parts(const struct gui_sb *b, int *thumb_at, int *thumb_len)
{
    int vertical = b->r.h > b->r.w, len = (vertical ? b->r.h : b->r.w) - 2 * GUI_SB, span;
    int t = b->total > 0 ? (int)((long long)len * b->page / b->total) : len;
    if (t < 10)
        t = 10;
    if (t > len)
        t = len;
    span = b->total - b->page;
    *thumb_len = t;
    *thumb_at = GUI_SB + (span > 0 ? (int)((long long)(len - t) * b->pos / span) : 0);
}

void gui_sb_clamp(struct gui_sb *b)
{
    if (b->pos > b->total - b->page)
        b->pos = b->total - b->page;
    if (b->pos < 0)
        b->pos = 0;
}

/* (2026-12-19) A widget's own bar laid out again, was as it was before: drawn again where it was and where it is if
   anything of it changed (its place, its range, its page, its place in it). A layout damages only the widgets that
   moved; a bar is drawn by its widget, which may stay where it is while its bar's range follows what is in it. */
void gui_sb_relaid(struct gui_widget *w, const struct gui_sb *was, const struct gui_sb *b)
{
    if (!w->win || (was->pos == b->pos && was->page == b->page && was->total == b->total && was->r.x == b->r.x
                    && was->r.y == b->r.y && was->r.w == b->r.w && was->r.h == b->r.h))
        return;
    gui_damage_rect(w->win, &was->r);
    gui_damage_rect(w->win, &b->r);
}

void gui_sb_draw(struct gfx_surface *s, const struct gui_sb *b0, int enabled)
{
    struct gui_sb cut = *b0;                    /* (short of the window's size grip, if it runs into it) */
    const struct gui_sb *b = &cut;
    int vertical, at, len;
    struct gfx_rect r, a, z, t;
    gui_grip_cut(gui_painting, &cut.r);
    vertical = b->r.h > b->r.w, r = b->r;
    int can = enabled && b->total > b->page;
    if (r.w <= 0 || r.h <= 0)
        return;
    gfx_fill(s, r.x, r.y, r.w, r.h, GUI_FACE);
    gui_frame(s, &r, GUI_LINE);
    if (vertical) {
        a.x = r.x, a.y = r.y, a.w = r.w, a.h = GUI_SB;
        z.x = r.x, z.y = r.y + r.h - GUI_SB, z.w = r.w, z.h = GUI_SB;
    } else {
        a.x = r.x, a.y = r.y, a.w = GUI_SB, a.h = r.h;
        z.x = r.x + r.w - GUI_SB, z.y = r.y, z.w = GUI_SB, z.h = r.h;
    }
    gui_draw_box(s, &a, GUI_FACE, b->held == 1);
    gui_draw_box(s, &z, GUI_FACE, b->held == 2);
    gui_draw_arrow(s, a.x + a.w / 2, a.y + a.h / 2, vertical ? 0 : 2, can ? GUI_TEXT : GUI_DIM);
    gui_draw_arrow(s, z.x + z.w / 2, z.y + z.h / 2, vertical ? 1 : 3, can ? GUI_TEXT : GUI_DIM);
    if (!can)
        return;
    sb_parts(b, &at, &len);
    if (vertical) {
        gfx_fill(s, r.x + 1, r.y + GUI_SB, r.w - 2, r.h - 2 * GUI_SB, GUI_SHADE);
        t.x = r.x, t.y = r.y + at, t.w = r.w, t.h = len;
    } else {
        gfx_fill(s, r.x + GUI_SB, r.y + 1, r.w - 2 * GUI_SB, r.h - 2, GUI_SHADE);
        t.x = r.x + at, t.y = r.y, t.w = len, t.h = r.h;
    }
    gui_draw_box(s, &t, GUI_FACE, 0);
}

static int sb_event(struct gui_widget *w, struct gui_sb *b, struct gui_ev *e, int line);

/* The mouse on a scroll bar: 1 if it was the bar's. `line` units an arrow moves. (Short of the window's size grip, if
   it runs into it, as it is drawn.) */
int gui_sb_event(struct gui_widget *w, struct gui_sb *b, struct gui_ev *e, int line)
{
    struct gfx_rect keep = b->r;
    int r;
    gui_grip_cut(w ? w->win : NULL, &b->r);
    r = sb_event(w, b, e, line);
    b->r = keep;
    return r;
}

static int sb_event(struct gui_widget *w, struct gui_sb *b, struct gui_ev *e, int line)
{
    int vertical = b->r.h > b->r.w, at, len, p, old = b->pos;
    int in = e->x >= b->r.x && e->y >= b->r.y && e->x < b->r.x + b->r.w && e->y < b->r.y + b->r.h;
    if (b->r.w <= 0 || b->r.h <= 0)
        return 0;
    p = vertical ? e->y - b->r.y : e->x - b->r.x;
    switch (e->type) {
    case GUI_EV_PRESS:
        if (!in || e->button != 1)
            return 0;
        sb_parts(b, &at, &len);
        if (p < GUI_SB) {
            b->held = 1;
            b->pos -= line;
        } else if (p >= (vertical ? b->r.h : b->r.w) - GUI_SB) {
            b->held = 2;
            b->pos += line;
        } else if (p < at) {
            b->held = 3;
            b->pos -= b->page;
        } else if (p >= at + len) {
            b->held = 4;
            b->pos += b->page;
        } else {
            b->drag = 1;
            b->drag_off = p - at;
        }
        if (b->held)
            gui_timer(w, 300);
        break;
    case GUI_EV_MOVE:
        if (!b->drag)
            return b->held != 0;
        sb_parts(b, &at, &len);
        {
            int room = (vertical ? b->r.h : b->r.w) - 2 * GUI_SB - len;
            int span = b->total - b->page;
            if (room > 0 && span > 0)
                b->pos = (int)((long long)(p - b->drag_off - GUI_SB) * span / room);
        }
        break;
    case GUI_EV_RELEASE:
        if (!b->drag && !b->held)
            return 0;
        b->drag = 0;
        b->held = 0;
        gui_timer(w, 0);
        gui_damage(w);
        return 1;
    case GUI_EV_WHEEL:                          /* three lines a notch, up for a turn away */
        if (!vertical)
            return 0;
        b->pos -= e->wheel * 3 * line;
        break;
    case GUI_EV_TIMER:
        if (!b->held)
            return 0;
        gui_timer(w, 60);
        if (b->held == 1)
            b->pos -= line;
        else if (b->held == 2)
            b->pos += line;
        else if (b->held == 3)
            b->pos -= b->page;
        else
            b->pos += b->page;
        break;
    default:
        return 0;
    }
    gui_sb_clamp(b);
    if (b->pos != old || e->type == GUI_EV_PRESS)
        gui_damage(w);
    return 1;
}

/* The bytes the character at p takes, as gfx's UTF-8 reader takes them (kernel/gfx/font.c's utf8: a byte that
   begins no whole sequence is a character of its own; p ends with a 0, which no sequence holds). */
int gui_utf8_bytes(const unsigned char *p)
{
    unsigned c = p[0], need = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0, k;
    if (c < 0xC2 || c > 0xF4)
        return 1;
    for (k = 1; k <= need; k++)
        if ((p[k] & 0xC0) != 0x80)
            return 1;
    return (int)need + 1;
}

/* text in lines no wider than width at its spaces, in gui_font, drawn from x, y on when s is given; the height it
   takes. (perf11, 2026-12-19: the tour's, tour.c's wrap, and the wizard's since) Each line's width as it grows is the
   whole characters' so far plus what the bytes of the one under way measure (a sequence cut short is measured as
   gfx_text_width would measure the line cut there): the same breaks as measuring the line from its start at each
   byte, which cost the square of its length (tests/host/tour_test.c). */
int gui_wrap_text(struct gfx_surface *s, int x, int y, int width, const char *text, unsigned rgb)
{
    const char *p = text;
    int h = 0;
    while (p && *p) {
        int n = 0, cut = -1, at = 0, whole = 0, len = gui_utf8_bytes((const unsigned char *)p);
        while (p[n] && p[n] != '\n') {
            if (p[n] == ' ')
                cut = n;
            if (whole + gfx_text_width(gui_font, p + at, n + 1 - at) > width && cut > 0)
                break;
            n++;
            if (n == at + len) {                /* (the character done: its width kept, the next begun) */
                whole += gfx_text_width(gui_font, p + at, len);
                at = n;
                len = p[n] ? gui_utf8_bytes((const unsigned char *)p + n) : 1;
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
