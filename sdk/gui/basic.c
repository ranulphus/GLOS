/* The toolkit's simple widgets (include/glos/gui.h): labels, buttons, check
 * boxes, radio buttons, forms, groups, progress bars, canvases, images, the
 * status bar, separators, spin boxes, sliders, tabs and the scrolling area. */
#include <stdio.h>

#include "guiint.h"

/* ---- labels */

struct label {
    struct gui_widget w;
    const struct gfx_font *font;
    unsigned rgb;
    int align, boxed;
    int fit;                            /* (gui_label_fit, 2026-12-20) the smallest size, in pixels to the em, its text
                                           is drawn a step smaller to fit in; 0: in its font, always. (The label is the
                                           toolkit's to allocate, gui_label's: its own fields grow freely, 5.4) */
};

static void label_measure(struct gui_widget *w, int *pw, int *ph)
{
    struct label *l = (struct label *)w;
    *pw = gui_text_w(l->font, gui_get_text(w));
    *ph = l->font->height;
}

/* (gui_label_fit) The font a label's text is drawn in now: its own while the text fits its width (inside a box's
   6 pixels each side), else its face a step smaller at a time (gui_font_smaller), none smaller than its fit; *cut 1
   when even the last is too wide (the text cut with "..."). Its own font, never cut, without a fit or before it is
   laid out. */
const struct gfx_font *gui_label_font_now(struct gui_widget *w, int *cut)
{
    struct label *l = (struct label *)w;
    const struct gfx_font *f, *g;
    const char *t = gui_get_text(w);
    int room;
    *cut = 0;
    if (w->cls != &gui_label_class)
        return gui_font;
    f = l->font, room = w->r.w - (l->boxed ? 12 : 0);
    if (!l->fit || room <= 0 || gui_text_w(f, t) <= room)
        return f;
    while ((g = gui_font_smaller(f, l->fit)) != NULL) {
        f = g;
        if (gui_text_w(f, t) <= room)
            return f;
    }
    *cut = 1;
    return f;
}

/* (gui_label_fit) Too wide at its smallest: cut with "...", at its start for a label aligned right (its end kept, as
   a number's last digits are), else at its end; the text as it reads, without its "&". */
static void label_cut(struct label *l, struct gfx_surface *s, const struct gfx_font *f, int y, unsigned rgb)
{
    struct gui_widget *w = &l->w;
    char t[256];
    int pad = l->boxed ? 6 : 0, room = w->r.w - 2 * pad, dots = gfx_text_width(f, "...", 3), n, i = 0, x;
    gui_strip_amp(t, gui_get_text(w), sizeof t);
    if (l->align <= 0) {
        gui_text_fit(s, w->r.x + pad, y, room, f, t, rgb);
        return;
    }
    n = (int)strlen(t);
    while (i < n) {                             /* (the fewest whole characters off its start) */
        i++;
        while (i < n && ((unsigned char)t[i] & 0xC0) == 0x80)
            i++;
        if (dots + gfx_text_width(f, t + i, n - i) <= room)
            break;
    }
    x = gfx_text(s, w->r.x + w->r.w - pad - dots - gfx_text_width(f, t + i, n - i), y, f, "...", 3, rgb);
    gfx_text(s, x, y, f, t + i, n - i, rgb);
}

static void label_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct label *l = (struct label *)w;
    int cut = 0;
    const struct gfx_font *f = l->fit ? gui_label_font_now(w, &cut) : l->font;
    int tw = gui_text_w(f, gui_get_text(w)), x = w->r.x, pad = l->boxed ? 6 : 0;
    unsigned rgb;
    if (l->boxed)
        gui_field_edge(w, s, &w->r, 1, 1);
    rgb = w->flags & GUI_DISABLED ? GUI_DIM : l->rgb != GFX_NONE ? l->rgb : l->boxed ? GUI_FIELD_TEXT : GUI_TEXT;
    if (cut) {
        label_cut(l, s, f, w->r.y + (w->r.h - f->height) / 2, rgb);
        return;
    }
    if (l->align == 0)
        x += (w->r.w - tw) / 2;
    else if (l->align > 0)
        x += w->r.w - tw - pad;
    else
        x += pad;
    gui_draw_text(s, x, w->r.y + (w->r.h - f->height) / 2, f, gui_get_text(w), rgb);
}

const struct gui_class gui_label_class = { "label", 0, label_draw, NULL, label_measure, NULL, NULL };

struct gui_widget *gui_label(struct gui_widget *parent, const char *text)
{
    struct label *l = (struct label *)gui_new(parent, &gui_label_class, sizeof *l);
    l->font = gui_font;
    l->rgb = GFX_NONE;                  /* (the theme's text, whatever the theme is when it is drawn) */
    l->align = -1;
    gui_set_text(&l->w, text);
    return &l->w;
}

void gui_label_box(struct gui_widget *w, int on)
{
    ((struct label *)w)->boxed = on;
    gui_damage(w);
}

void gui_label_style(struct gui_widget *w, const struct gfx_font *font, unsigned rgb, int align)
{
    struct label *l = (struct label *)w;
    if (font)
        l->font = font;
    l->rgb = rgb;
    l->align = align;
    gui_damage(w);
    if (w->win)
        gui_relayout(w->win);
}

void gui_label_fit(struct gui_widget *w, int min_px)
{
    if (!w || w->cls != &gui_label_class)
        return;
    ((struct label *)w)->fit = min_px <= 0 ? 0 : min_px < GUI_FONT_PX_MIN ? GUI_FONT_PX_MIN : min_px;
    gui_damage(w);
}

/* ---- (2026-12-21) A line of text changed in place: what of it can differ (gui_text_damage: a label's, a status
   bar's own text). The Task Manager's status line, told each second, drew all of its 620 by 19 pixels for a figure or
   two; Notepad's at each key, Paint's as the pointer moves. */

struct line {
    const struct gfx_font *f;
    int amp;                            /* drawn by gui_draw_text ("&": a mnemonic's mark); else by gfx_text as it is */
    int right;                          /* aligned right: x is where it ends (gui_text_w's width before it); else
                                           where it starts */
    int x, y;
    struct gfx_rect in;                 /* what it is drawn in (clipped to) */
};

/* Places in a text where its drawing can be cut whatever is on either side: the end of a part before (its last byte
   ASCII, so never a part of another character's UTF-8, gfx_text's or gui_draw_text's, and with amp not a "&", which
   takes what follows it), and the start of a part after (its first byte ASCII, with amp neither a "&" nor after one). */
static int cut_after(const char *t, int i, int amp)
{
    unsigned char c = i > 0 ? (unsigned char)t[i - 1] : 0;
    return i == 0 || (c < 0x80 && !(amp && c == '&'));
}

static int cut_before(const char *t, int i, int len, int amp)
{
    unsigned char c = (unsigned char)t[i];
    return i == len || (c < 0x80 && !(amp && (c == '&' || (i > 0 && t[i - 1] == '&'))));
}

/* The change of a line's text from was to now damaged (in w's window) where it can differ: from the first character
   that differs to the last, where the text before them and after them stays where it was (aligned left, the part
   before them; the part after them where what differs is as wide as it was); else from the start of the text that
   moves, or to its end. Each end widened by the most a glyph's ink reaches past its pen and advance in the font (and a
   pixel more), down the rows its glyphs take. Measured as it is drawn (gui_text_pen: gui_draw_text's pieces; gfx_text
   whole). 0, nothing done, if the font's reach isn't known (a scaled font), the text ends in a lone "&" (which
   gui_draw_text reads past), or a text aligned right isn't drawn as wide as it is measured to place it. */
static int line_damage(struct gui_widget *w, const struct line *l, const char *was, const char *now)
{
    int lw = (int)strlen(was), ln = (int)strlen(now), k = 0, b, e, s = 0, most, before, after;
    int p, qw, qn, dw, dn, xw, xn, x0, x1, h;
    struct gfx_rect r;
    if (gui_font_overhang(l->f, &before, &after) != 0)
        return 0;
    if (l->amp && ((lw && was[lw - 1] == '&') || (ln && now[ln - 1] == '&')))
        return 0;
    while (k < lw && k < ln && was[k] == now[k])        /* (the same from the start: to b) */
        k++;
    for (b = k; !cut_after(was, b, l->amp); b--)
        ;
    most = (lw < ln ? lw : ln) - b;                     /* (the same to the end: e bytes, not into the start's) */
    while (s < most && was[lw - 1 - s] == now[ln - 1 - s])
        s++;
    for (e = s; e > 0 && !(cut_before(was, lw - e, lw, l->amp) && cut_before(now, ln - e, ln, l->amp)); e--)
        ;
    if (l->amp) {
        p = gui_text_pen(l->f, was, b);
        qw = gui_text_pen(l->f, was, lw - e), qn = gui_text_pen(l->f, now, ln - e);
        dw = gui_text_pen(l->f, was, -1), dn = gui_text_pen(l->f, now, -1);
    } else {
        p = gfx_text_width(l->f, was, b);
        qw = gfx_text_width(l->f, was, lw - e), qn = gfx_text_width(l->f, now, ln - e);
        dw = gfx_text_width(l->f, was, lw), dn = gfx_text_width(l->f, now, ln);
    }
    if (l->right) {                             /* (placed by its measured width: drawn so wide, or not known) */
        if (dw != (l->amp ? gui_text_w(l->f, was) : dw) || dn != (l->amp ? gui_text_w(l->f, now) : dn))
            return 0;
        xw = l->x - dw, xn = l->x - dn;
    } else {
        xw = xn = l->x;
    }
    x0 = (xw == xn ? xw + p : xw < xn ? xw : xn) - before - 1;
    x1 = (xw + qw == xn + qn ? xw + qw : xw + dw > xn + dn ? xw + dw : xn + dn) + after + 1;
    h = l->f->height > l->f->ascent + 2 ? l->f->height : l->f->ascent + 2;     /* (a mnemonic's line too) */
    r.x = x0, r.y = l->y, r.w = x1 - x0, r.h = h;
    if (gfx_rect_cut(&r, &l->in))
        gui_damage_rect(w->win, &r);
    return 1;
}

/* Drawn in the theme's look, as it is now: no style of its own (a border, padding, picture, colours or fonts), none
   in force round it (a styled parent's scope, whose fonts it would be drawn in), no mark (V3). */
static int plain_look(struct gui_widget *w)
{
    struct gui_widget *p;
    if (w->ext && (w->ext->style || w->ext->edged || w->ext->why))
        return 0;
    if (!gui_style_live)
        return 1;
    if (!gui_scope_is_base())
        return 0;
    for (p = w->parent; p; p = p->parent)
        if (p->ext && p->ext->style)
            return 0;
    return 1;
}

/* A label's line, aligned left or right in the theme's look; not one centred, or fitted to its width (gui_label_fit:
   its font a step smaller, or cut with "...", by its text). */
static int label_text_damage(struct gui_widget *w, const char *was, const char *now)
{
    struct label *l = (struct label *)w;
    struct line ln;
    int pad = l->boxed ? 6 : 0;
    if (l->fit || l->align == 0 || !plain_look(w))
        return 0;
    ln.f = l->font, ln.amp = 1, ln.right = l->align > 0;
    ln.x = l->align > 0 ? w->r.x + w->r.w - pad : w->r.x + pad;
    ln.y = w->r.y + (w->r.h - l->font->height) / 2;     /* (label_draw's) */
    ln.in = w->r;
    return line_damage(w, &ln, was, now);
}

/* ---- buttons */

struct button {
    struct gui_widget w;
    int down, inside;
    int hot;                            /* (parity plan S4) the pointer over it */
    int checked;                        /* (S4) a toggle's state (gui_set_checked; turned over by a click while its
                                           style's look is GUI_BTN_TOGGLE) */
};

static void button_measure(struct gui_widget *w, int *pw, int *ph)
{
    int tw = gui_text_w(gui_font, gui_get_text(w)) + 20;
    struct gui_btnlook l;
    if (w->ext && w->ext->style && gui_style_btn(w, &l)) {     /* (S4: a look, shape or picture: btnlook.c's) */
        gui_btnlook_measure(w, &l, pw, ph);
        return;
    }
    *pw = tw > GUI_BTN_W ? tw : GUI_BTN_W;
    *ph = GUI_BTN_H;
}

static void button_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct button *b = (struct button *)w;
    struct gfx_rect r = w->r, f = w->r;        /* (its text's; its ground's and bevel's, over its padding: S2) */
    int pressed = b->down && b->inside, on = !(w->flags & GUI_DISABLED), clear = GUI_CLEAR(w);
    int tw = gui_text_w(gui_font, gui_get_text(w));
    struct gui_btnlook l;
    if (w->ext && w->ext->style && gui_style_btn(w, &l)) {     /* (S4: a look, shape or picture: btnlook.c's) */
        gui_btnlook_draw(w, s, &l, (pressed ? GUI_BS_PRESSED : 0) | (b->hot ? GUI_BS_HOT : 0)
                                       | (b->checked ? GUI_BS_CHECKED : 0));
        return;
    }
    gui_own_edge(w, s, &f);                     /* (a style's border is round its bevel: its look is its own) */
    if (!clear)                                 /* (transparent: its bevel on its parent's ground) */
        gfx_fill(s, f.x, f.y, f.w, f.h, GUI_FACE);
    if (w->flags & GUI_DEFAULT) {               /* (the default: a second line round it) */
        gui_frame(s, &f, GUI_LINE);
        r.x++, r.y++, r.w -= 2, r.h -= 2;
        f.x++, f.y++, f.w -= 2, f.h -= 2;
    }
    if (clear)
        gui_draw_box_edge(s, &f, pressed);
    else
        gui_draw_box(s, &f, GUI_FACE, pressed);
    gui_draw_text(s, r.x + (r.w - tw) / 2 + pressed, r.y + (r.h - gui_font->height) / 2 + pressed, gui_font,
                  gui_get_text(w), on ? GUI_TEXT : GUI_DIM);
    if (gui_is_focus(w)) {
        struct gfx_rect f = { r.x + 3, r.y + 3, r.w - 6, r.h - 6 };
        gui_draw_focus(s, &f);
    }
}

static int inside(struct gui_widget *w, int x, int y)
{
    return x >= w->r.x && y >= w->r.y && x < w->r.x + w->r.w && y < w->r.y + w->r.h;
}

/* (S2, S4) A button's own: its padding too, and only its shape (as the mouse hits it: core.c's hit_edged). */
static int button_in(struct gui_widget *w, int x, int y)
{
    return w->ext && w->ext->edged ? gui_style_in(w, x, y) : inside(w, x, y);
}

/* (S4) The pointer came or went: drawn again if its look shows it (the pop-up look, a picture for it). */
static void button_hot(struct gui_widget *w, int hot)
{
    struct gui_btnlook l;
    ((struct button *)w)->hot = hot;
    if (w->ext && w->ext->style && gui_style_btn(w, &l) && gui_btnlook_hot(&l))
        gui_damage(w);
}

/* Clicked (the mouse, Space, Enter): (S4) a toggle turned over first, so that its `on` reads it with gui_checked. */
static void button_click(struct gui_widget *w)
{
    struct gui_btnlook l;
    if (w->ext && w->ext->style && gui_style_btn(w, &l) && l.look == GUI_BTN_TOGGLE) {
        ((struct button *)w)->checked = !((struct button *)w)->checked;
        gui_damage(w);
    }
    gui_send(w, GUI_ON_CLICK);
}

static int button_event(struct gui_widget *w, struct gui_ev *e)
{
    struct button *b = (struct button *)w;
    int in;
    switch (e->type) {
    case GUI_EV_PRESS:
        if (e->button != 1)
            return 0;
        b->down = b->inside = 1;
        gui_damage(w);
        return 1;
    case GUI_EV_MOVE:
        in = button_in(w, e->x, e->y);
        if (b->down && in != b->inside) {
            b->inside = !b->inside;
            gui_damage(w);
        }
        if (in != b->hot)
            button_hot(w, in);
        return 1;
    case GUI_EV_LEAVE:                          /* (S4: the pop-up look flat again) */
        if (b->hot)
            button_hot(w, 0);
        return 1;
    case GUI_EV_RELEASE:
        if (!b->down)
            return 0;
        b->down = 0;
        gui_damage(w);
        if (b->inside)
            button_click(w);
        return 1;
    case GUI_EV_KEY:
        if ((e->key == GUI_K_SPACE || e->key == GUI_K_ENTER || e->key == GUI_K_KPENTER) && !e->mods) {
            button_click(w);
            return 1;
        }
        return 0;
    }
    return 0;
}

const struct gui_class gui_button_class = { "button", GUI_C_FOCUS, button_draw, button_event, button_measure, NULL, NULL };

struct gui_widget *gui_button(struct gui_widget *parent, const char *text, void (*on)(struct gui_widget *, int), int id)
{
    struct gui_widget *w = gui_new(parent, &gui_button_class, sizeof(struct button));
    gui_set_text(w, text);
    gui_on(w, on, id);
    return w;
}

/* ---- check boxes and radio buttons */

struct check {
    struct gui_widget w;
    int on, radio;
    struct gui_widget *group;           /* a radio button's group: its first */
};

static void check_measure(struct gui_widget *w, int *pw, int *ph)
{
    *pw = 13 + 6 + gui_text_w(gui_font, gui_get_text(w)) + 2;
    *ph = gui_font->height > 15 ? gui_font->height : 15;
}

static void check_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct check *c = (struct check *)w;
    int on = !(w->flags & GUI_DISABLED), y = w->r.y + (w->r.h - 13) / 2, tw;
    if (c->radio)
        gui_draw_radio(s, w->r.x, y, c->on, on);
    else
        gui_draw_check(s, w->r.x, y, c->on, on);
    gui_draw_text(s, w->r.x + 19, w->r.y + (w->r.h - gui_font->height) / 2, gui_font, gui_get_text(w),
                  on ? GUI_TEXT : GUI_DIM);
    if (gui_is_focus(w)) {
        struct gfx_rect f;
        tw = gui_text_w(gui_font, gui_get_text(w));
        f.x = w->r.x + 17, f.y = w->r.y + (w->r.h - gui_font->height) / 2 - 1, f.w = tw + 4, f.h = gui_font->height + 2;
        gui_draw_focus(s, &f);
    }
}

static void radio_choose(struct check *c)
{
    struct gui_widget *k;
    if (c->on)
        return;
    for (k = c->w.parent ? c->w.parent->first : NULL; k; k = k->next) {
        struct check *o = (struct check *)k;
        if (k->cls == c->w.cls && o->radio && o->group == c->group && o->on) {
            o->on = 0;
            gui_damage(k);
        }
    }
    c->on = 1;
    gui_damage(&c->w);
    gui_send(&c->w, GUI_ON_CHANGE);
}

/* The next (by 1) or previous (-1) radio button of c's group among its siblings. */
static struct check *radio_step(struct check *c, int by)
{
    struct gui_widget *k = &c->w;
    for (;;) {
        k = by > 0 ? k->next : k->prev;
        if (!k)
            return NULL;
        if (k->cls == c->w.cls && ((struct check *)k)->radio && ((struct check *)k)->group == c->group
            && !(k->flags & (GUI_HIDDEN | GUI_DISABLED)))
            return (struct check *)k;
    }
}

static int check_event(struct gui_widget *w, struct gui_ev *e)
{
    struct check *c = (struct check *)w;
    if (e->type == GUI_EV_RELEASE && e->button == 1 && inside(w, e->x, e->y))
        goto toggle;
    if (e->type == GUI_EV_PRESS && e->button == 1)
        return 1;
    if (e->type != GUI_EV_KEY || e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT)) {
        if (e->type == GUI_EV_KEY && e->mods & GLOS_MOD_ALT && w->mnemonic && e->key != GUI_K_TAB)
            return 0;
        return 0;
    }
    if (e->key == GUI_K_SPACE)
        goto toggle;
    if (c->radio && (e->key == GUI_K_DOWN || e->key == GUI_K_RIGHT || e->key == GUI_K_UP || e->key == GUI_K_LEFT)) {
        struct check *n = radio_step(c, e->key == GUI_K_DOWN || e->key == GUI_K_RIGHT ? 1 : -1);
        if (n) {
            gui_focus(&n->w);
            radio_choose(n);
        }
        return 1;
    }
    return 0;
toggle:
    if (c->radio) {
        radio_choose(c);
    } else {
        c->on = !c->on;
        gui_damage(w);
        gui_send(w, GUI_ON_CHANGE);
    }
    return 1;
}

static const struct gui_class check_class = { "check", GUI_C_FOCUS, check_draw, check_event, check_measure, NULL, NULL };

struct gui_widget *gui_check(struct gui_widget *parent, const char *text, int on)
{
    struct check *c = (struct check *)gui_new(parent, &check_class, sizeof *c);
    gui_set_text(&c->w, text);
    c->on = on != 0;
    return &c->w;
}

struct gui_widget *gui_radio(struct gui_widget *parent, const char *text, struct gui_widget *first)
{
    struct check *c = (struct check *)gui_new(parent, &check_class, sizeof *c);
    gui_set_text(&c->w, text);
    c->radio = 1;
    c->group = first ? first : &c->w;
    c->on = !first;
    if (first)
        c->w.flags |= GUI_NOTAB;                /* (Tab goes to the group's chosen one: arrows within it) */
    return &c->w;
}

int gui_checked(struct gui_widget *w)
{
    if (w->cls == &gui_button_class)            /* (S4: a toggle's) */
        return ((struct button *)w)->checked;
    return w->cls == &check_class && ((struct check *)w)->on;
}

void gui_set_checked(struct gui_widget *w, int on)
{
    struct check *c = (struct check *)w;
    if (w->cls == &gui_button_class) {          /* (S4: a toggle held in, or out; nothing said) */
        struct button *b = (struct button *)w;
        if (b->checked != (on != 0)) {
            b->checked = on != 0;
            gui_damage(w);
        }
        return;
    }
    if (w->cls != &check_class)
        return;
    if (c->radio && on)
        radio_choose(c);
    else if (!c->radio && c->on != (on != 0)) {
        c->on = on != 0;
        gui_damage(w);
    }
    if (c->radio) {                             /* (Tab's stop: the chosen one) */
        struct gui_widget *k;
        for (k = w->parent ? w->parent->first : NULL; k; k = k->next)
            if (k->cls == &check_class && ((struct check *)k)->radio && ((struct check *)k)->group == c->group)
                k->flags = ((struct check *)k)->on ? k->flags & ~GUI_NOTAB : k->flags | GUI_NOTAB;
    }
}

/* ---- forms: rows of a label and a box */

/* (parity plan S2) A cell's margins round it, as a box adds them: its column as wide as its widest with them, its row
   as tall; the cell placed inside them. */
static void cell_margins(struct gui_widget *c, int m[4])
{
    if (!GUI_MARGINS(c, m))
        m[0] = m[1] = m[2] = m[3] = 0;
}

static void form_measure(struct gui_widget *w, int *pw, int *ph)
{
    struct gui_widget *c;
    int lw = 0, fw = 0, h = 0, n = 0, a, b, ml[4], mf[4];
    for (c = w->first; c && c->next; c = c->next->next) {
        if (c->next->flags & GUI_HIDDEN)
            continue;
        cell_margins(c, ml);
        cell_margins(c->next, mf);
        gui_measure(c, &a, &b);
        if (a + ml[0] + ml[2] > lw)
            lw = a + ml[0] + ml[2];
        gui_measure(c->next, &a, &b);
        if (a + mf[0] + mf[2] > fw)
            fw = a + mf[0] + mf[2];
        b += mf[1] + mf[3];
        h += b > gui_font->height + ml[1] + ml[3] ? b : gui_font->height + ml[1] + ml[3];
        n++;
    }
    *pw = lw + GUI_GAP * 2 + fw;
    *ph = h + (n > 1 ? (n - 1) * GUI_GAP : 0);
}

static void form_layout(struct gui_widget *w)
{
    struct gui_widget *c;
    int lw = 0, a, b, y = w->r.y, ml[4], mf[4];
    for (c = w->first; c && c->next; c = c->next->next) {
        cell_margins(c, ml);
        gui_measure(c, &a, &b);
        if (a + ml[0] + ml[2] > lw)
            lw = a + ml[0] + ml[2];
    }
    for (c = w->first; c && c->next; c = c->next->next) {
        int h, fh;
        if (c->next->flags & GUI_HIDDEN) {
            c->flags |= GUI_HIDDEN;
            continue;
        }
        c->flags &= ~GUI_HIDDEN;
        cell_margins(c, ml);
        cell_margins(c->next, mf);
        gui_measure(c->next, &a, &b);
        fh = b + mf[1] + mf[3];
        h = fh > gui_font->height + ml[1] + ml[3] ? fh : gui_font->height + ml[1] + ml[3];
        gui_place(c, w->r.x + ml[0], y + ml[1], lw - ml[0] - ml[2], h - ml[1] - ml[3]);
        gui_place(c->next, w->r.x + lw + GUI_GAP * 2 + mf[0], y + mf[1], w->r.w - lw - GUI_GAP * 2 - mf[0] - mf[2],
                  h - mf[1] - mf[3]);
        y += h + GUI_GAP;
    }
}

static const struct gui_class form_class = { "form", 0, NULL, NULL, form_measure, form_layout, NULL };

struct gui_widget *gui_form(struct gui_widget *parent) { return gui_new(parent, &form_class, sizeof(struct gui_widget)); }

struct gui_widget *gui_row(struct gui_widget *form, const char *label, struct gui_widget **label_out)
{
    struct gui_widget *l = gui_label(form, label), *b = gui_hbox(form, GUI_GAP, 0);
    if (label_out)
        *label_out = l;
    return b;
}

/* ---- groups: a frame with a title, a box in it */

static void group_measure(struct gui_widget *w, int *pw, int *ph)
{
    int a = 0, b = 0, tw = gui_text_w(gui_bold, gui_get_text(w)) + 16;
    if (w->first)
        gui_measure(w->first, &a, &b);
    *pw = (a > tw ? a : tw) + 2;
    *ph = b + gui_bold->height + 2;
}

static void group_layout(struct gui_widget *w)
{
    if (w->first)
        gui_place(w->first, w->r.x + 1, w->r.y + gui_bold->height + 1, w->r.w - 2, w->r.h - gui_bold->height - 2);
}

static void group_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct gfx_rect g = w->r;
    int own = gui_own_edge(w, s, &g), top, tw = gui_text_w(gui_bold, gui_get_text(w));
    top = g.y + gui_bold->height / 2;
    if (!own) {                                 /* (S2: a style's border round it, in place of its frame) */
        gui_draw_text(s, g.x + 9, g.y, gui_bold, gui_get_text(w), GUI_TEXT);
        return;
    }
    if (GUI_CLEAR(w)) {                         /* (transparent: the frame's top stops either side of the title) */
        int x0 = g.x + 6, x1 = g.x + 12 + tw;
        gfx_fill(s, g.x, top, x0 - g.x, 1, GUI_LINE);
        gfx_fill(s, x1, top, g.x + g.w - x1, 1, GUI_LINE);
        gfx_fill(s, g.x, top, 1, g.h - (top - g.y), GUI_LINE);
        gfx_fill(s, g.x + g.w - 1, top, 1, g.h - (top - g.y), GUI_LINE);
        gfx_fill(s, g.x, g.y + g.h - 1, g.w, 1, GUI_LINE);
    } else {
        gfx_frame(s, g.x, top, g.w, g.h - (top - g.y), GUI_LINE);
        gfx_fill(s, g.x + 6, g.y, tw + 6, gui_bold->height, GUI_FACE);
    }
    gui_draw_text(s, g.x + 9, g.y, gui_bold, gui_get_text(w), GUI_TEXT);
}

static const struct gui_class group_class = { "group", 0, group_draw, NULL, group_measure, group_layout, NULL };

struct gui_widget *gui_group(struct gui_widget *parent, const char *title)
{
    struct gui_widget *g = gui_new(parent, &group_class, sizeof *g);
    gui_set_text(g, title);
    return gui_vbox(g, GUI_GAP, GUI_PAD);
}

/* ---- progress bars */

struct progress {
    struct gui_widget w;
    int value, max;
};

static void progress_measure(struct gui_widget *w, int *pw, int *ph) { (void)w, *pw = 120, *ph = 14; }

static void progress_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct progress *p = (struct progress *)w;
    int fill = p->max > 0 ? (int)((long long)(w->r.w - 2) * p->value / p->max) : 0;
    gui_draw_field(s, &w->r, 1);
    if (fill > 0)
        gfx_fill(s, w->r.x + 1, w->r.y + 1, fill, w->r.h - 2, GUI_DARK);
}

static const struct gui_class progress_class = { "progress", 0, progress_draw, NULL, progress_measure, NULL, NULL };

struct gui_widget *gui_progress(struct gui_widget *parent, int max)
{
    struct progress *p = (struct progress *)gui_new(parent, &progress_class, sizeof *p);
    p->max = max;
    return &p->w;
}

void gui_progress_set(struct gui_widget *w, int value, int max)
{
    struct progress *p = (struct progress *)w;
    if (value < 0)
        value = 0;
    if (value > max)
        value = max;
    if (p->value != value || p->max != max) {
        p->value = value, p->max = max;
        gui_damage(w);
    }
}

/* ---- canvases: the app draws, and has the events */

struct canvas {
    struct gui_widget w;
    int cw, ch;
    void (*draw)(struct gui_widget *, struct gfx_surface *);
    int (*event)(struct gui_widget *, struct gui_ev *);
};

static void canvas_measure(struct gui_widget *w, int *pw, int *ph)
{
    struct canvas *c = (struct canvas *)w;
    *pw = c->cw, *ph = c->ch;
}

static void canvas_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct canvas *c = (struct canvas *)w;
    if (c->draw)
        c->draw(w, s);
}

static int canvas_event(struct gui_widget *w, struct gui_ev *e)
{
    struct canvas *c = (struct canvas *)w;
    return c->event ? c->event(w, e) : 0;
}

static const struct gui_class canvas_class = { "canvas", 0, canvas_draw, canvas_event, canvas_measure, NULL, NULL };
static const struct gui_class canvas_focus_class = { "canvas", GUI_C_FOCUS, canvas_draw, canvas_event, canvas_measure,
                                                     NULL, NULL };

struct gui_widget *gui_canvas(struct gui_widget *parent, int w, int h,
                              void (*draw)(struct gui_widget *, struct gfx_surface *),
                              int (*event)(struct gui_widget *, struct gui_ev *))
{
    struct canvas *c = (struct canvas *)gui_new(parent, event ? &canvas_focus_class : &canvas_class, sizeof *c);
    c->cw = w, c->ch = h;
    c->draw = draw;
    c->event = event;
    return &c->w;
}

/* ---- images */

struct image {
    struct gui_widget w;
    const unsigned *rgb;
    int iw, ih;
};

static void image_measure(struct gui_widget *w, int *pw, int *ph)
{
    struct image *i = (struct image *)w;
    *pw = i->iw, *ph = i->ih;
}

static void image_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct image *i = (struct image *)w;
    if (i->rgb)
        gfx_image(s, w->r.x + (w->r.w - i->iw) / 2, w->r.y + (w->r.h - i->ih) / 2, i->rgb, i->iw, i->ih, (unsigned)i->iw);
}

static const struct gui_class image_class = { "image", 0, image_draw, NULL, image_measure, NULL, NULL };

struct gui_widget *gui_image(struct gui_widget *parent, const unsigned *rgb, int w, int h)
{
    struct image *i = (struct image *)gui_new(parent, &image_class, sizeof *i);
    i->rgb = rgb, i->iw = w, i->ih = h;
    return &i->w;
}

/* ---- the status bar */

/* Sections (toolkit 2, step C2): section 0 is the bar's own text, with what the others leave; the others are at
   the right end, each as wide as it was made, with a text, an icon before it, or a small progress bar. */
#define STATUS_MAX 8

struct status {
    struct gui_widget w;
    struct {
        int width;
        char *text;
        const unsigned char *icon;
        int value, max;
    } sec[STATUS_MAX];
    int n;                              /* sections after the first */
};

static void status_measure(struct gui_widget *w, int *pw, int *ph)
{
    struct status *t = (struct status *)w;
    int h = gui_font->height + 5;
    *pw = 0;
    *ph = t->n && h < GUI_ICON_W + 4 ? GUI_ICON_W + 4 : h;
}

static void status_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct status *t = (struct status *)w;
    struct gfx_rect room = w->r;
    int right, i, ty = w->r.y + 1 + (w->r.h - 1 - gui_font->height) / 2;
    gui_grip_cut(w->win, &room);                /* (its sections short of the window's size grip) */
    right = room.x + room.w;
    if (!GUI_CLEAR(w))                          /* (transparent: its parent's ground, S2) */
        gfx_fill(s, w->r.x, w->r.y, w->r.w, w->r.h, GUI_FACE);
    gfx_fill(s, w->r.x, w->r.y, w->r.w, 1, GUI_LINE);
    for (i = t->n; i >= 1; i--) {               /* from the right end */
        int x = right - t->sec[i].width, tx = x + 6;
        if (x < w->r.x + 40)                    /* (a narrow window: the sections that fit) */
            break;
        gfx_fill(s, x, w->r.y + 3, 1, w->r.h - 5, GUI_DIM);
        if (t->sec[i].max > 0) {
            int bw = t->sec[i].width - 12, v = t->sec[i].value < 0 ? 0 : t->sec[i].value;
            if (v > t->sec[i].max)
                v = t->sec[i].max;
            gfx_frame(s, tx, w->r.y + 4, bw, w->r.h - 7, GUI_LINE);
            gfx_fill(s, tx + 1, w->r.y + 5, (bw - 2) * v / t->sec[i].max, w->r.h - 9, GUI_DARK);
        } else {
            if (t->sec[i].icon) {
                gui_draw_icon(s, tx, w->r.y + 1 + (w->r.h - 1 - GUI_ICON_W) / 2, t->sec[i].icon, GUI_ICON_W);
                tx += GUI_ICON_W + 4;
            }
            if (t->sec[i].text)
                gui_text_fit(s, tx, ty, right - tx - 4, gui_font, t->sec[i].text, GUI_TEXT);
        }
        right = x;
    }
    gui_text_fit(s, w->r.x + 6, t->n ? ty : w->r.y + 3, right - w->r.x - 12, gui_font, gui_get_text(w), GUI_TEXT);
}

static void status_destroy(struct gui_widget *w)
{
    struct status *t = (struct status *)w;
    int i;
    for (i = 1; i <= t->n; i++)
        free(t->sec[i].text);
}

const struct gui_class gui_status_class = { "status", 0, status_draw, NULL, status_measure, NULL, status_destroy };

/* (2026-12-31) Where status_draw puts section i: from its line, *x, to where the section after it begins, *right (the
   bar's end, short of the size grip, for the last); section 0's from the bar's start to the first drawn section's line.
   0 for a section not drawn (a narrow window: the sections that fit, from the right end). */
static int status_place(struct gui_widget *w, int i, int *x, int *right)
{
    struct status *t = (struct status *)w;
    struct gfx_rect room = w->r;
    int k, end;
    gui_grip_cut(w->win, &room);
    end = room.x + room.w;
    for (k = t->n; k >= 1; k--) {
        int at = end - t->sec[k].width;
        if (at < w->r.x + 40)
            break;
        if (k == i) {
            *x = at, *right = end;
            return 1;
        }
        end = at;
    }
    if (i)
        return 0;
    *x = w->r.x, *right = end;
    return 1;
}

/* (2026-12-21) A status bar's own text (section 0) in the theme's look, as status_draw draws it: from 6 pixels in, in
   what the sections that fit leave; not when either text is cut there with "..." (gui_text_fit's). */
static int status_text_damage(struct gui_widget *w, const char *was, const char *now)
{
    struct status *t = (struct status *)w;
    struct line ln;
    int x, right, fit;
    if (!plain_look(w))
        return 0;
    status_place(w, 0, &x, &right);
    fit = right - w->r.x - 12;
    if (gfx_text_width(gui_font, was, -1) > fit || gfx_text_width(gui_font, now, -1) > fit)
        return 0;
    ln.f = gui_font, ln.amp = 0, ln.right = 0, ln.x = w->r.x + 6;
    ln.y = t->n ? w->r.y + 1 + (w->r.h - 1 - gui_font->height) / 2 : w->r.y + 3;
    ln.in = w->r;
    return line_damage(w, &ln, was, now);
}

/* (2026-12-31) Section i (from 1) changed (gui_status_set, gui_status_progress) from its text was (NULL: none), its
   icon was_icon, and its progress bar's was_value and was_max (0: none, the text shown) to what it has now: damaged
   where status_draw draws it, not the whole bar (Notepad's encoding and kind, told again at each change of its title;
   Paint's size and zoom, as a picture is drawn on or zoomed). Nothing if the section isn't drawn (a narrow window) or
   shows what it did: the same text and icon (but the icon's square, whose pixels may have changed in place), the same
   bar's fill. A new text with the same icon, what of its line can differ (line_damage, as section 0's: from 6 pixels
   in, after the icon); the whole section (from its line to the next's, and as far as the font's glyphs reach past
   the text's room) where its icon or bar changed or either text is cut there with "...". The whole bar, as before,
   while it has a style or is drawn in a styled scope (plain_look), or the font's reach isn't known (a scaled font).
   Sections are as wide as they were made (gui_status_section), never as their texts: a section's text moves no other
   section, nor the bar's own text's room. */
static void status_sec_damage(struct gui_widget *w, int i, const char *was, const unsigned char *was_icon,
                              int was_value, int was_max)
{
    struct status *t = (struct status *)w;
    const char *now = t->sec[i].text;
    const unsigned char *icon = t->sec[i].icon;
    struct gfx_rect sec, sq;
    struct line ln;
    int x, right, tx, x1, before, after, wv, nv, bw;
    if (!w->win || !gui_visible_in(w) || !plain_look(w) || gui_font_overhang(gui_font, &before, &after) != 0) {
        gui_damage(w);
        return;
    }
    if (!status_place(w, i, &x, &right))
        return;
    tx = x + 6;
    sec.x = tx - before - 1 < x ? tx - before - 1 : x;  /* (a glyph's reach, as line_damage widens its ends) */
    x1 = right - 4 + after + 1 > right ? right - 4 + after + 1 : right;
    sec.y = w->r.y, sec.w = x1 - sec.x, sec.h = w->r.h;
    if (!gfx_rect_cut(&sec, &w->r))
        return;
    if (was_max > 0 || t->sec[i].max > 0) {    /* (a progress bar, before or now: its fill, as status_draw's) */
        if (was_max > 0 && t->sec[i].max > 0) {
            bw = t->sec[i].width - 12 - 2;
            wv = was_value < 0 ? 0 : was_value > was_max ? was_max : was_value;
            nv = t->sec[i].value < 0 ? 0 : t->sec[i].value > t->sec[i].max ? t->sec[i].max : t->sec[i].value;
            if (bw * wv / was_max == bw * nv / t->sec[i].max)
                return;
        }
        gui_damage_rect(w->win, &sec);
        return;
    }
    if (icon != was_icon) {
        gui_damage_rect(w->win, &sec);
        return;
    }
    if (icon) {                                 /* (its pixels, told again: drawn again) */
        sq.x = tx, sq.y = w->r.y + 1 + (w->r.h - 1 - GUI_ICON_W) / 2, sq.w = sq.h = GUI_ICON_W;
        if (gfx_rect_cut(&sq, &sec))
            gui_damage_rect(w->win, &sq);
        tx += GUI_ICON_W + 4;
    }
    if (!was)
        was = "";
    if (!now)
        now = "";
    if (!strcmp(was, now))
        return;
    if (gfx_text_width(gui_font, was, -1) > right - tx - 4 || gfx_text_width(gui_font, now, -1) > right - tx - 4) {
        gui_damage_rect(w->win, &sec);
        return;
    }
    ln.f = gui_font, ln.amp = 0, ln.right = 0, ln.x = tx;
    ln.y = w->r.y + 1 + (w->r.h - 1 - gui_font->height) / 2;
    ln.in = sec;
    if (!line_damage(w, &ln, was, now))
        gui_damage_rect(w->win, &sec);
}

int gui_text_damage(struct gui_widget *w, const char *was, const char *now)
{
    if (!w->win || !gui_visible_in(w))
        return 0;
    if (w->cls == &gui_label_class)
        return label_text_damage(w, was, now);
    if (w->cls == &gui_status_class)
        return status_text_damage(w, was, now);
    return 0;
}

struct gui_widget *gui_status(struct gui_window *win)
{
    struct gui_widget *w = gui_new(win->root, &gui_status_class, sizeof(struct status));
    gui_set_text(w, "");
    return w;
}

int gui_status_section(struct gui_widget *w, int width)
{
    struct status *t = (struct status *)w;
    if (t->n + 1 >= STATUS_MAX)
        return 0;
    t->sec[++t->n].width = width;
    if (w->win)
        gui_relayout(w->win);
    gui_damage(w);
    return t->n;
}

void gui_status_set(struct gui_widget *w, int section, const char *text, const unsigned char *icon)
{
    struct status *t = (struct status *)w;
    const unsigned char *was_icon;
    char *was;
    int was_max;
    if (section == 0) {
        gui_set_text(w, text ? text : "");
        return;
    }
    if (section < 1 || section > t->n)
        return;
    was = t->sec[section].text, was_icon = t->sec[section].icon, was_max = t->sec[section].max;
    t->sec[section].text = text ? strdup(text) : NULL;
    t->sec[section].icon = icon;
    t->sec[section].max = 0;
    status_sec_damage(w, section, was, was_icon, t->sec[section].value, was_max);     /* (2026-12-31: that section's) */
    free(was);
}

void gui_status_progress(struct gui_widget *w, int section, int value, int max)
{
    struct status *t = (struct status *)w;
    int was_value, was_max;
    if (section < 1 || section > t->n)
        return;
    was_value = t->sec[section].value, was_max = t->sec[section].max;
    t->sec[section].value = value, t->sec[section].max = max;
    if (was_max > 0 || max > 0)                 /* (no bar before nor now: its text, as it was) */
        status_sec_damage(w, section, t->sec[section].text, t->sec[section].icon, was_value, was_max);
}

/* ---- separators */

static void sep_measure(struct gui_widget *w, int *pw, int *ph) { (void)w, *pw = 1, *ph = 1; }
static void sep_draw(struct gui_widget *w, struct gfx_surface *s) { gui_fill(s, &w->r, GUI_DIM); }
static const struct gui_class sep_class = { "sep", 0, sep_draw, NULL, sep_measure, NULL, NULL };

struct gui_widget *gui_sep(struct gui_widget *parent) { return gui_new(parent, &sep_class, sizeof(struct gui_widget)); }

/* ---- spin boxes and sliders */

struct number {
    struct gui_widget w;
    int min, max, value, slider, held, drag;
    unsigned char typing, minus;        /* a spin: a number is being typed (the next digit goes on its end; else the
                                           first digit is the number anew); a minus sign came before its digits */
    long typed;                         /* (2026-11-23) the number as typed so far, shown while it is typed: the
                                           value is it held to the limits (9 on the way to 90 in 20 to 400) */
    unsigned style;                     /* (toolkit 2) a slider's GUI_SLIDER_ flags */
    int marks;                          /* ... a mark every so many (0: none) */
    void (*fmt)(int value, char *out, int room);        /* ... its value as text (NULL: the number) */
};

#define VTRACK 140                      /* a vertical slider's length */

static void value_text(const struct number *n, char *out, int room)
{
    if (n->fmt)
        n->fmt(n->value, out, room);
    else
        snprintf(out, (size_t)room, "%d", n->value);
}

static int value_w(const struct number *n)     /* the room the value takes beside (or under) the track */
{
    char a[32], b[32];
    struct number m = *n;
    int wa, wb;
    if (!(n->style & GUI_SLIDER_VALUE))
        return 0;
    m.value = n->min, value_text(&m, a, sizeof a);
    m.value = n->max, value_text(&m, b, sizeof b);
    wa = gfx_text_width(gui_font, a, -1), wb = gfx_text_width(gui_font, b, -1);
    return (wa > wb ? wa : wb) + 6;
}

static void number_measure(struct gui_widget *w, int *pw, int *ph)
{
    struct number *n = (struct number *)w;
    char a[16], b[16];
    int wa, wb;
    if (n->slider) {
        if (n->style & GUI_SLIDER_VERTICAL)     /* (the value under the track) */
            *pw = 20 > value_w(n) ? 20 : value_w(n), *ph = VTRACK + (n->style & GUI_SLIDER_VALUE ? gui_font->height + 4 : 0);
        else
            *pw = 140 + value_w(n), *ph = n->marks ? 26 : 20;
        return;
    }
    sprintf(a, "%d", n->min);
    sprintf(b, "%d", n->max);
    wa = gfx_text_width(gui_font, a, -1);
    wb = gfx_text_width(gui_font, b, -1);
    *pw = (wa > wb ? wa : wb) + 12 + GUI_SB;
    *ph = GUI_FIELD_H;
}

static int track_len(struct number *n)          /* the track's length less the knob's travel margins */
{
    if (n->style & GUI_SLIDER_VERTICAL)
        return VTRACK - 10;
    return n->w.r.w - value_w(n) - 10;
}

static int slider_x(struct number *n)           /* (vertical: its y; the minimum at the bottom) */
{
    int span = n->max - n->min, room = track_len(n), at = span > 0 ? (int)((long long)room * (n->value - n->min) / span) : 0;
    if (n->style & GUI_SLIDER_VERTICAL)
        return n->w.r.y + 5 + room - at;
    return n->w.r.x + 5 + at;
}

static void number_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct number *n = (struct number *)w;
    int on = !(w->flags & GUI_DISABLED);
    if (n->slider && n->style & GUI_SLIDER_VERTICAL) {
        int cx = w->r.x + w->r.w / 2, y = slider_x(n), m;
        struct gfx_rect k = { cx - 8, y - 4, 17, 9 };
        gfx_fill(s, cx - 1, w->r.y + 5, 3, VTRACK - 10, on ? GUI_SHADE : GUI_DIM);
        for (m = n->min; n->marks > 0 && m <= n->max; m += n->marks) {     /* marks beside the track */
            int span = n->max - n->min, my = w->r.y + 5 + track_len(n) - (span ? track_len(n) * (m - n->min) / span : 0);
            gfx_fill(s, cx + 6, my, 4, 1, GUI_DIM);
        }
        gui_draw_box(s, &k, GUI_FACE, n->drag);
        if (n->style & GUI_SLIDER_VALUE) {
            char t[32];
            value_text(n, t, sizeof t);
            gfx_text(s, w->r.x + (w->r.w - gfx_text_width(gui_font, t, -1)) / 2, w->r.y + VTRACK + 2, gui_font, t, -1,
                     on ? GUI_TEXT : GUI_DIM);
        }
        if (gui_is_focus(w)) {
            struct gfx_rect f = { w->r.x, w->r.y, w->r.w, VTRACK };
            gui_draw_focus(s, &f);
        }
    } else if (n->slider) {
        int th = n->marks ? 20 : w->r.h, cy = w->r.y + th / 2, x = slider_x(n), m, tw = w->r.w - value_w(n);
        struct gfx_rect k = { x - 4, w->r.y + 2, 9, th - 4 };
        gfx_fill(s, w->r.x + 5, cy - 1, tw - 10, 3, on ? GUI_SHADE : GUI_DIM);
        for (m = n->min; n->marks > 0 && m <= n->max; m += n->marks) {     /* marks under the track */
            int span = n->max - n->min, mx = w->r.x + 5 + (span ? track_len(n) * (m - n->min) / span : 0);
            gfx_fill(s, mx, w->r.y + th + 1, 1, 4, GUI_DIM);
        }
        gui_draw_box(s, &k, GUI_FACE, n->drag);
        if (n->style & GUI_SLIDER_VALUE) {
            char t[32];
            value_text(n, t, sizeof t);
            gfx_text(s, w->r.x + tw + 4, w->r.y + (th - gui_font->height) / 2, gui_font, t, -1, on ? GUI_TEXT : GUI_DIM);
        }
        if (gui_is_focus(w)) {
            struct gfx_rect f = { w->r.x, w->r.y, tw, th };
            gui_draw_focus(s, &f);
        }
    } else {
        char t[16];
        struct gfx_rect f = { w->r.x, w->r.y, w->r.w - GUI_SB + 1, w->r.h };
        struct gfx_rect up = { w->r.x + w->r.w - GUI_SB, w->r.y, GUI_SB, w->r.h / 2 + 1 };
        struct gfx_rect dn = { w->r.x + w->r.w - GUI_SB, w->r.y + w->r.h / 2, GUI_SB, w->r.h - w->r.h / 2 };
        gui_draw_field(s, &f, on);
        if (n->typing && n->typed != n->value)  /* (the digits typed so far, not yet a value it may have) */
            sprintf(t, "%ld", n->typed);
        else
            sprintf(t, "%d", n->value);
        gfx_text(s, f.x + 4, f.y + (f.h - gui_font->height) / 2, gui_font, t, -1, on ? GUI_FIELD_TEXT : GUI_DIM);
        gui_draw_box(s, &up, GUI_FACE, n->held == 1);
        gui_draw_box(s, &dn, GUI_FACE, n->held == 2);
        gui_draw_arrow(s, up.x + up.w / 2, up.y + up.h / 2, 0, on ? GUI_TEXT : GUI_DIM);
        gui_draw_arrow(s, dn.x + dn.w / 2, dn.y + dn.h / 2, 1, on ? GUI_TEXT : GUI_DIM);
        if (gui_is_focus(w)) {
            struct gfx_rect g = { f.x + 2, f.y + 2, f.w - 4, f.h - 4 };
            gui_draw_focus(s, &g);
        }
        if (gui_marked(w)) {                    /* (V3: the number's box framed; the glyph where the number leaves
                                                   room for it, the box being as wide as its widest number) */
            int right = f.x + f.w - 1;
            gui_mark_draw(w, s, &f, f.x + 4 + gfx_text_width(gui_font, t, -1) + 1 > right - GUI_MARK_W ? 0 : right);
        }
    }
}

static void number_set(struct number *n, int v, int tell)
{
    if (n->typing) {                    /* (any change of the value ends a number being typed: the typing paths
                                           set it again after this; the arrows, the timer, gui_set_value don't) */
        n->typing = n->minus = 0;
        gui_damage(&n->w);
    }
    if (v < n->min)
        v = n->min;
    if (v > n->max)
        v = n->max;
    if (v != n->value) {
        n->value = v;
        gui_damage(&n->w);
        if (tell)
            gui_send(&n->w, GUI_ON_CHANGE);
    }
}

static int number_event(struct gui_widget *w, struct gui_ev *e)
{
    struct number *n = (struct number *)w;
    int step = n->slider ? ((n->max - n->min) / 20 > 1 ? (n->max - n->min) / 20 : 1) : 1;
    switch (e->type) {
    case GUI_EV_FOCUS:
    case GUI_EV_BLUR:
        if (n->typing)
            gui_damage(w);                      /* (the value shown, not the digits typed) */
        n->typing = n->minus = 0;               /* (a number typed is typed from its first digit) */
        return 0;
    case GUI_EV_KEY:
        if (e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT))
            return 0;
        if (!n->slider && e->ch >= '0' && e->ch <= '9') {
            /* A number typed: its first digit is the number anew (as text chosen is typed over), the next ones
               go on its end; a minus sign before them makes it negative. Until 2026-11-19 every digit went on
               the end of the value that was there (5, then "40" typed, was 0), and a minus sign only changed
               the sign of what was there ("-50" over 100 was -100). */
            long d = e->ch - '0', v;
            if (!n->typing) {
                v = n->minus ? -d : d;
            } else {                            /* (from the digits typed, not the value they were held to: a
                                                   number past the far limit, which more digits only take further,
                                                   starts again with this digit) */
                v = n->typed * 10 + (n->typed < 0 || (n->minus && !n->typed) ? -d : d);
                if ((v > 0 && v > n->max) || (v < 0 && v < n->min))
                    v = n->minus ? -d : d;
            }
            {
                unsigned char minus = n->minus;
                number_set(n, v > n->max ? n->max : v < n->min ? n->min : (int)v, 1);
                n->typing = 1, n->typed = v, n->minus = minus;
            }
            gui_damage(w);
            return 1;
        }
        if (!n->slider && e->ch == '-' && n->min < 0) {
            if (n->typing && n->typed) {        /* (among the digits: the sign of what is typed) */
                long t = -n->typed;
                number_set(n, t > n->max ? n->max : t < n->min ? n->min : (int)t, 1);
                n->typing = 1, n->typed = t, n->minus = t < 0;
                gui_damage(w);
            } else {
                n->minus = !n->minus;
            }
            return 1;
        }
        if (!n->slider && e->key == GUI_K_BACK) {
            long t = (n->typing ? n->typed : n->value) / 10;
            unsigned char minus = n->minus;
            number_set(n, t > n->max ? n->max : t < n->min ? n->min : (int)t, 1);
            n->typing = 1, n->typed = t, n->minus = minus;
            gui_damage(w);
            return 1;
        }
        n->typing = n->minus = 0;               /* (any other key: the next digit starts a number) */
        switch (e->key) {
        case GUI_K_UP: case GUI_K_RIGHT: number_set(n, n->value + step, 1); return 1;
        case GUI_K_DOWN: case GUI_K_LEFT: number_set(n, n->value - step, 1); return 1;
        case GUI_K_PGUP: number_set(n, n->value + step * 10, 1); return 1;
        case GUI_K_PGDN: number_set(n, n->value - step * 10, 1); return 1;
        case GUI_K_HOME: number_set(n, n->min, 1); return 1;
        case GUI_K_END: number_set(n, n->max, 1); return 1;
        }
        return 0;
    case GUI_EV_PRESS:
        if (e->button != 1)
            return 0;
        if (n->slider) {
            n->drag = 1;
            goto drag;
        }
        if (e->x >= w->r.x + w->r.w - GUI_SB) {
            n->held = e->y < w->r.y + w->r.h / 2 ? 1 : 2;
            number_set(n, n->value + (n->held == 1 ? 1 : -1), 1);
            gui_timer(w, 400);
            gui_damage(w);
        }
        return 1;
    case GUI_EV_MOVE:
        if (n->slider && n->drag)
            goto drag;
        return n->held != 0;
    case GUI_EV_RELEASE:
        n->drag = 0;
        n->held = 0;
        gui_timer(w, 0);
        gui_damage(w);
        return 1;
    case GUI_EV_TIMER:
        if (n->held) {
            number_set(n, n->value + (n->held == 1 ? 1 : -1), 1);
            gui_timer(w, 80);
        }
        return 1;
    }
    return 0;
drag:
    {
        int span = n->max - n->min, room = track_len(n);
        int along = n->style & GUI_SLIDER_VERTICAL ? room - (e->y - w->r.y - 5) : e->x - w->r.x - 5;
        if (room > 0)
            number_set(n, n->min + (int)(((long long)along * span + room / 2) / room), 1);
        gui_damage(w);
    }
    return 1;
}

static const struct gui_class number_class = { "number", GUI_C_FOCUS, number_draw, number_event, number_measure, NULL,
                                               NULL };

static struct gui_widget *number(struct gui_widget *parent, int min, int max, int value, int slider)
{
    struct number *n = (struct number *)gui_new(parent, &number_class, sizeof *n);
    n->min = min, n->max = max < min ? min : max;
    n->slider = slider;
    n->value = min;
    number_set(n, value, 0);
    return &n->w;
}

struct gui_widget *gui_spin(struct gui_widget *parent, int min, int max, int value) { return number(parent, min, max, value, 0); }
struct gui_widget *gui_slider(struct gui_widget *parent, int min, int max, int value) { return number(parent, min, max, value, 1); }

void gui_slider_style(struct gui_widget *w, unsigned style, int marks, void (*fmt)(int value, char *out, int room))
{
    struct number *n = (struct number *)w;
    n->style = style, n->marks = marks > 0 ? marks : 0, n->fmt = fmt;
    gui_damage(w);
    if (w->win)
        gui_relayout(w->win);
}

/* gui_value and gui_set_value for every kind that has a number. */
int gui_choice_value(struct gui_widget *w, int set, int value);
extern const struct gui_class gui_choice_class;

/* (res.c) what a resource file has of these */
void gui_res_check(struct gui_widget *w, int *radio, struct gui_widget **group)
{
    *radio = ((struct check *)w)->radio, *group = ((struct check *)w)->group;
}

void gui_res_number(struct gui_widget *w, int *slider, int *min, int *max)
{
    struct number *n = (struct number *)w;
    *slider = n->slider, *min = n->min, *max = n->max;
}

void gui_res_number_range(struct gui_widget *w, int min, int max)
{
    struct number *n = (struct number *)w;
    n->min = min, n->max = max < min ? min : max;
    number_set(n, n->value, 0);
    gui_damage(w);
}

int gui_res_progress_max(struct gui_widget *w) { return ((struct progress *)w)->max; }

int gui_value(struct gui_widget *w)
{
    if (w->cls == &number_class)
        return ((struct number *)w)->value;
    if (w->cls == &progress_class)
        return ((struct progress *)w)->value;
    if (w->cls == &gui_choice_class)
        return gui_choice_value(w, 0, 0);
    return 0;
}

void gui_set_value(struct gui_widget *w, int value)
{
    if (w->cls == &number_class)
        number_set((struct number *)w, value, 0);
    else if (w->cls == &progress_class)
        gui_progress_set(w, value, ((struct progress *)w)->max);
    else if (w->cls == &gui_choice_class)
        gui_choice_value(w, 1, value);
}

/* ---- tabs: titles, and the chosen one's page under them (or beside them). Titles that don't fit in a row go
 * into more rows (GUI_TABS_ROWS, the default: in their order, the rows fixed), stay in one row with two arrows
 * that scroll it (GUI_TABS_SCROLL), or are a list down the left (GUI_TABS_LIST). Each is laid out for the width
 * the tabs have, so a wider window takes fewer rows or scrolls less. */

#define TABS_MAX 64                     /* titles placed (more are neither drawn nor clicked) */

struct tabs {
    struct gui_widget w;
    int at;
    int style;
    int first;                          /* GUI_TABS_SCROLL, GUI_TABS_LIST: the first title shown */
    struct gui_sb sb;                   /* GUI_TABS_LIST taller than its room: its scroll bar */
    unsigned flags;                     /* GUI_TABS_CLOSE, _MOVE, _NEW, _MENU (toolkit 2) */
    int closing;                        /* the page whose close was asked (GUI_ON_CLOSE) */
    int press, press_x, moving, target; /* a title held (-1: none), and, dragged along, where it would go */
    int out, drop_x, drop_y, dropped;   /* GUI_TABS_DRAG: held well out of the strip; where it was let go */
    struct gui_menu *menu;              /* GUI_TABS_MENU: every title, dropped from the strip's end */
    struct { struct gui_widget *page; const unsigned char *icon; } icon[TABS_MAX];     /* (2026-12-11) pages'
                                           icons (gui_tabs_icon), by the page: a moved page keeps its own */
};

#define TAB_H    (gui_font->height + 8)  /* (22 with the normal font) */
#define TAB_LINE (TAB_H - 1)            /* GUI_TABS_LIST: a title's height in the list */
#define CLOSE_W  14                     /* GUI_TABS_CLOSE: a title's close box */
#define BTN_W    (TAB_H - 4)            /* the "+" and the list button at the strip's end */

static const unsigned char *tab_icon(struct tabs *t, struct gui_widget *c)     /* its icon, or NULL */
{
    int i;
    for (i = 0; i < TABS_MAX; i++)
        if (t->icon[i].page == c)
            return t->icon[i].icon;
    return NULL;
}

#define ICON_ROOM (GUI_ICON_W + 4)      /* an icon before a title */

static int own_tab_w(struct tabs *t, struct gui_widget *c, int w);

static int tab_w(struct tabs *t, struct gui_widget *c)  /* (room for the title in bold too, as the chosen tab has it) */
{
    int plain = gui_text_w(gui_font, gui_get_text(c)) + 16, bold = gui_text_w(gui_bold, gui_get_text(c)) + 10;
    int w = plain > bold ? plain : bold;
    if (t->w.ext && t->w.ext->own)
        w = own_tab_w(t, c, w);                 /* (S5: its title's width as the app's measure says) */
    return w + (t->flags & GUI_TABS_CLOSE && t->style != GUI_TABS_LIST ? CLOSE_W : 0)
           + (tab_icon(t, c) ? ICON_ROOM : 0);
}

/* ---- (parity plan S5) tabs' titles drawn by the app (gui_owner_draw: GUI_PART_TAB): owner.c's, through gui_own_ops (tabs
   with no hooks link none of it). A title's shape in the strip (its face and line), its close box and the list's ground
   are the toolkit's; the item is inside the shape. */

static GUI_APART int own_tab_w(struct tabs *t, struct gui_widget *c, int w)    /* w: the toolkit's, its padding in it */
{
    struct gui_widget *k;
    int i = 0;
    for (k = t->w.first; k && k != c; k = k->next)
        i++;
    return gui_own_ops->tab_w(&t->w, c, i, tab_icon(t, c), t->at, w);
}

static GUI_APART void own_head(struct tabs *t, struct gfx_surface *s, struct gui_widget *c, int i,
                               const struct gfx_rect *a, int moved)
{
    gui_own_ops->tab_head(&t->w, s, c, i, tab_icon(t, c), a, t->at, t->style == GUI_TABS_LIST, moved);
}

static int extras(struct tabs *t)               /* the "+" and the list button's room at the strip's right end */
{
    if (t->style == GUI_TABS_LIST)
        return 0;
    return (t->flags & GUI_TABS_NEW ? BTN_W : 0) + (t->flags & GUI_TABS_MENU ? BTN_W : 0);
}

/* GUI_TABS_SCROLL with more than fits: the arrows' room at the strip's right. */
static int tabs_arrows(struct tabs *t, int gw)
{
    struct gui_widget *c;
    int x = 0;
    if (t->style != GUI_TABS_SCROLL)
        return 0;
    for (c = t->w.first; c; c = c->next)
        x += tab_w(t, c) - 1;
    return x + 1 > gw - extras(t) ? 2 * GUI_SB : 0;
}

/* Each title's place for tabs at gx, gy, gw wide and gh high, into r[] (w 0: not shown), and the room the titles
 * take: the strip's height above the page, or GUI_TABS_LIST's width beside it (with its scroll bar, if any). */
static void icons_purge(struct tabs *t)  /* (a page gone: its icon forgotten, not a later page's at its address) */
{
    struct gui_widget *c;
    int i;
    for (i = 0; i < TABS_MAX; i++) {
        if (!t->icon[i].page)
            continue;
        for (c = t->w.first; c && c != t->icon[i].page; c = c->next)
            ;
        if (!c)
            t->icon[i].page = NULL;
    }
}

static int tabs_geom(struct tabs *t, int gx, int gy, int gw, int gh, struct gfx_rect *r)
{
    struct gui_widget *c;
    icons_purge(t);
    int sw = gw - extras(t), i = 0, x = 0, row = 0, room = sw - tabs_arrows(t, gw), first = room < sw ? t->first : 0;
    int lw = 0, n = 0, fit;
    if (t->style == GUI_TABS_LIST) {
        for (c = t->w.first; c; c = c->next, n++)
            if (tab_w(t, c) > lw)
                lw = tab_w(t, c);
        fit = gh > TAB_H ? (gh - 1) / TAB_LINE : 1;
        first = n > fit ? t->first : 0;
        for (c = t->w.first; c && i < TABS_MAX; c = c->next, i++) {
            r[i].x = gx, r[i].y = gy + (i - first) * TAB_LINE, r[i].w = lw, r[i].h = TAB_H;
            if (i < first || i - first >= fit)
                r[i].w = 0;                     /* (scrolled out of the list) */
        }
        return lw + (n > fit ? GUI_SB : 0);
    }
    for (c = t->w.first; c && i < TABS_MAX; c = c->next, i++) {
        int tw = tab_w(t, c);
        r[i].w = 0;
        if (t->style == GUI_TABS_SCROLL) {
            if (i < first || (i > first && x + tw > room))
                continue;                       /* (scrolled out of the strip; the first shown even if too wide) */
        } else if (x > 0 && x + tw > sw) {
            row++;                              /* GUI_TABS_ROWS: the next row */
            x = 0;
        }
        r[i].x = gx + x, r[i].y = gy + row * TAB_H, r[i].w = i == first && tw > room ? room : tw, r[i].h = TAB_H;
        x += tw - 1;
    }
    return (row + 1) * TAB_H;
}

static void tabs_measure(struct gui_widget *w, int *pw, int *ph)
{
    struct tabs *t = (struct tabs *)w;
    struct gfx_rect r[TABS_MAX];
    struct gui_widget *c;
    int mw = 0, mh = 0, a, b, widest = 0, n = 0, room;
    for (c = w->first; c; c = c->next, n++) {
        int saved = c->flags;
        c->flags &= ~GUI_HIDDEN;                /* (the biggest page decides) */
        gui_measure(c, &a, &b);
        c->flags = (unsigned)saved;
        if (a > mw)
            mw = a;
        if (b > mh)
            mh = b;
        if (tab_w(t, c) > widest)
            widest = tab_w(t, c);
    }
    widest += extras(t);
    if (t->style == GUI_TABS_LIST) {
        room = tabs_geom(t, 0, 0, 0, 1 << 20, r);
        *pw = room + GUI_GAP + mw + 2;
        *ph = (mh + 2 > n * TAB_LINE + 1 ? mh + 2 : n * TAB_LINE + 1);
        return;
    }
    if (t->style == GUI_TABS_SCROLL)
        widest += 2 * GUI_SB;
    *pw = (mw > widest ? mw : widest) + 2;      /* (the pages' width: the titles wrap or scroll in it) */
    *ph = mh + tabs_geom(t, 0, 0, *pw, 0, r) + 2;
}

/* GUI_TABS_SCROLL, GUI_TABS_LIST: the chosen title in the strip or the list. */
static void tabs_show(struct tabs *t)
{
    struct gfx_rect r[TABS_MAX];
    if (t->at < t->first)
        t->first = t->at;
    for (;;) {
        tabs_geom(t, t->w.r.x, t->w.r.y, t->w.r.w, t->w.r.h, r);
        if (t->at >= TABS_MAX || r[t->at].w || t->first >= t->at)
            break;
        t->first++;
    }
}

static void tabs_layout(struct gui_widget *w)
{
    struct tabs *t = (struct tabs *)w;
    struct gfx_rect r[TABS_MAX];
    struct gui_widget *c;
    int i = 0, room, n = 0;
    struct gui_sb was = t->sb;
    if (t->style != GUI_TABS_ROWS)
        tabs_show(t);
    room = tabs_geom(t, w->r.x, w->r.y, w->r.w, w->r.h, r);
    t->sb.r.w = 0;
    for (c = w->first; c; c = c->next)
        n++;
    if (t->style == GUI_TABS_LIST && n > (w->r.h - 1) / TAB_LINE) {
        t->sb.total = n, t->sb.page = (w->r.h - 1) / TAB_LINE, t->sb.pos = t->first;
        t->sb.r.x = w->r.x + room - GUI_SB, t->sb.r.y = w->r.y, t->sb.r.w = GUI_SB, t->sb.r.h = w->r.h;
    }
    gui_sb_relaid(w, &was, &t->sb);
    for (c = w->first; c; c = c->next, i++) {
        c->flags = i == t->at ? c->flags & ~GUI_HIDDEN : c->flags | GUI_HIDDEN;
        if (i != t->at)
            continue;
        if (t->style == GUI_TABS_LIST)
            gui_place(c, w->r.x + room + GUI_GAP + 1, w->r.y + 1, w->r.w - room - GUI_GAP - 2, w->r.h - 2);
        else
            gui_place(c, w->r.x + 1, w->r.y + room + 1, w->r.w - 2, w->r.h - room - 2);
    }
}

static void tabs_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct tabs *t = (struct tabs *)w;
    struct gfx_rect r[TABS_MAX], sel = { 0, 0, 0, 0 };
    struct gui_widget *c;
    int i = 0, room = tabs_geom(t, w->r.x, w->r.y, w->r.w, w->r.h, r), arrows = tabs_arrows(t, w->r.w), n = 0;
    int close = t->flags & GUI_TABS_CLOSE && t->style != GUI_TABS_LIST ? CLOSE_W : 0;
    int own = GUI_OWNER(w) != NULL;             /* (S5: the titles the app's) */
    if (t->style == GUI_TABS_LIST) {
        struct gfx_rect l = { w->r.x, w->r.y, room - t->sb.r.w + (t->sb.r.w ? 1 : 0), w->r.h };
        int px = w->r.x + room + GUI_GAP;
        gui_draw_field(s, &l, 1);
        if (t->sb.r.w)
            gui_sb_draw(s, &t->sb, 1);
        gfx_fill(s, w->r.x + room, w->r.y, GUI_GAP, w->r.h, GUI_FACE);     /* (the gap past the list and its scroll
                                                   bar: from the field's edge, it painted over the bar's left half) */
        gfx_frame(s, px, w->r.y, w->r.w - (px - w->r.x), w->r.h, GUI_LINE);
        for (c = w->first; c && i < TABS_MAX; c = c->next, i++) {
            int on = i == t->at;
            struct gfx_rect a = { r[i].x + 1, r[i].y + 1, r[i].w - 2, TAB_LINE - 1 };
            if (!r[i].w)
                continue;
            if (own) {
                own_head(t, s, c, i, &a, 0);
                continue;
            }
            if (on) {
                gfx_fill(s, a.x, a.y, a.w, a.h, GUI_CHOSEN);
                sel = a;
            }
            {
                const unsigned char *ic = tab_icon(t, c);
                int tx = a.x + 7;
                if (ic) {
                    gui_draw_icon(s, tx - 2, a.y + (a.h - GUI_ICON_W) / 2, ic, GUI_ICON_W);
                    tx += ICON_ROOM - 2;
                }
                gui_draw_text(s, tx, a.y + (a.h - gui_font->height) / 2, on ? gui_bold : gui_font, gui_get_text(c),
                              on ? GUI_CHOSEN_TEXT : GUI_TEXT);
            }
        }
        if (gui_is_focus(w) && sel.w) {
            struct gfx_rect f = { sel.x + 1, sel.y + 1, sel.w - 2, sel.h - 2 };
            gui_draw_focus(s, &f);
        }
        return;
    }
    if (!GUI_CLEAR(w))                          /* (the strip; transparent: its parent's ground, S2) */
        gfx_fill(s, w->r.x, w->r.y, w->r.w, room, GUI_FACE);
    gfx_frame(s, w->r.x, w->r.y + room - 1, w->r.w, w->r.h - room + 1, GUI_LINE);
    for (c = w->first; c && i < TABS_MAX; c = c->next, i++) {
        int on = i == t->at, y = r[i].y + (on ? 0 : 3);
        if (!r[i].w)
            continue;
        n = i;
        gfx_fill(s, r[i].x, y, r[i].w, r[i].y + TAB_H - y, t->moving && i == t->press ? GUI_SHADE : GUI_FACE);
        gfx_frame(s, r[i].x, y, r[i].w, r[i].y + TAB_H - y, GUI_LINE);
        if (own) {                              /* (inside its shape, left of its close box) */
            struct gfx_rect a = { r[i].x + 1, y + 1, r[i].w - 2 - close, r[i].y + TAB_H - y - 2 };
            own_head(t, s, c, i, &a, t->moving && i == t->press);
        } else {
            const unsigned char *ic = tab_icon(t, c);
            int tx = r[i].x + 8, iw = ic ? ICON_ROOM : 0;
            if (ic)
                gui_draw_icon(s, tx - 2, y + (r[i].y + TAB_H - y - GUI_ICON_W) / 2, ic, GUI_ICON_W);
            if (r[i].w < tab_w(t, c))           /* (GUI_TABS_SCROLL's one title wider than the strip) */
                gui_text_fit(s, tx + iw - (ic ? 2 : 0), y + (r[i].y + TAB_H - y - gui_font->height) / 2,
                             r[i].w - 12 - close - iw, on ? gui_bold : gui_font, gui_get_text(c), GUI_TEXT);
            else
                gui_draw_text(s, tx + iw - (ic ? 2 : 0), y + (r[i].y + TAB_H - y - gui_font->height) / 2,
                              on ? gui_bold : gui_font, gui_get_text(c), GUI_TEXT);
        }
        if (close) {                            /* a small cross at the title's right */
            int bx = r[i].x + r[i].w - CLOSE_W + 1, by = y + (r[i].y + TAB_H - y) / 2 - 3;
            gfx_line(s, bx, by, bx + 6, by + 6, on ? GUI_TEXT : GUI_DIM);
            gfx_line(s, bx + 6, by, bx, by + 6, on ? GUI_TEXT : GUI_DIM);
        }
        if (on)
            sel = r[i];
    }
    if (t->moving && !t->out && t->target != t->press && t->target < TABS_MAX && r[t->target].w) {    /* where it would go */
        int bx = t->target < t->press ? r[t->target].x : r[t->target].x + r[t->target].w - 1;
        gfx_fill(s, bx - 1, r[t->target].y, 3, TAB_H, GUI_MARK);
    }
    if (extras(t)) {                            /* the "+" and the list button */
        int ex = w->r.x + w->r.w - extras(t), ey = w->r.y + 3;
        if (t->flags & GUI_TABS_NEW) {
            struct gfx_rect b = { ex, ey, BTN_W, TAB_H - 4 };
            int cx = ex + BTN_W / 2, cy = ey + (TAB_H - 4) / 2;
            gui_draw_box(s, &b, GUI_FACE, 0);
            gfx_fill(s, cx - 4, cy, 9, 1, GUI_TEXT);
            gfx_fill(s, cx, cy - 4, 1, 9, GUI_TEXT);
            ex += BTN_W;
        }
        if (t->flags & GUI_TABS_MENU) {
            struct gfx_rect b = { ex, ey, BTN_W, TAB_H - 4 };
            gui_draw_box(s, &b, GUI_FACE, 0);
            gui_draw_arrow(s, ex + BTN_W / 2, ey + (TAB_H - 4) / 2, 1, GUI_TEXT);
        }
    }
    if (sel.w && sel.y + TAB_H == w->r.y + room)        /* (the chosen one in the last row opens into its page) */
        gfx_fill(s, sel.x + 1, sel.y + TAB_H - 1, sel.w - 2, 1, GUI_FACE);
    if (arrows) {                               /* GUI_TABS_SCROLL: left and right, dim at either end */
        struct gfx_rect a = { w->r.x + w->r.w - extras(t) - 2 * GUI_SB, w->r.y + 3, GUI_SB, TAB_H - 4 };
        struct gfx_rect b = { a.x + GUI_SB, a.y, GUI_SB, a.h };
        gui_draw_box(s, &a, GUI_FACE, 0);
        gui_draw_box(s, &b, GUI_FACE, 0);
        gui_draw_arrow(s, a.x + a.w / 2, a.y + a.h / 2, 2, t->first > 0 ? GUI_TEXT : GUI_DIM);
        gui_draw_arrow(s, b.x + b.w / 2, b.y + b.h / 2, 3, c || (n + 1 < TABS_MAX && n + 1 < i) ? GUI_TEXT : GUI_DIM);
    }
    if (!own && gui_is_focus(w) && sel.w) {
        struct gfx_rect f = { sel.x + 3, sel.y + 3, sel.w - 6, TAB_H - 6 };
        gui_draw_focus(s, &f);
    }
}

static int tabs_count(struct tabs *t)
{
    struct gui_widget *c;
    int n = 0;
    for (c = t->w.first; c; c = c->next)
        n++;
    return n;
}

static void tabs_go(struct tabs *t, int at)
{
    int n = tabs_count(t);
    if (!n || at < 0 || at >= n || at == t->at)
        return;
    t->at = at;
    gui_damage(&t->w);
    if (t->w.win) {
        struct gui_widget *f = t->w.win->focus, *p;
        gui_relayout(t->w.win);
        for (p = f; p && p->parent != &t->w; p = p->parent)
            ;
        if (p && f != &t->w)                    /* (the focus was on the page that went: the tabs have it) */
            gui_focus(&t->w);
    }
    gui_send(&t->w, GUI_ON_SELECT);
}

void gui_tabs_step(struct gui_widget *w, int by)
{
    struct tabs *t = (struct tabs *)w;
    int n = tabs_count(t);
    if (n)
        tabs_go(t, (t->at + by + n) % n);
}

static struct gui_widget *page_at(struct tabs *t, int i)
{
    struct gui_widget *c;
    for (c = t->w.first; c && i > 0; c = c->next, i--)
        ;
    return i == 0 ? c : NULL;
}

/* GUI_TABS_MOVE: the page at `from` put at `to` (the pages' order is the titles'), and chosen. */
static void tabs_move(struct tabs *t, int from, int to)
{
    struct gui_widget *p = page_at(t, from), *at = page_at(t, to), *w = &t->w;
    if (!p || !at || p == at)
        return;
    if (p->prev)                                /* (out of the list ...) */
        p->prev->next = p->next;
    else
        w->first = p->next;
    if (p->next)
        p->next->prev = p->prev;
    else
        w->last = p->prev;
    if (to < from) {                            /* (... and in again before the page at `to`, or after it) */
        p->prev = at->prev, p->next = at;
        if (at->prev)
            at->prev->next = p;
        else
            w->first = p;
        at->prev = p;
    } else {
        p->prev = at, p->next = at->next;
        if (at->next)
            at->next->prev = p;
        else
            w->last = p;
        at->next = p;
    }
    t->at = to;
    gui_relayout(w->win);
    gui_damage(w);
    gui_send(w, GUI_ON_MOVE);
}

static void tabs_pick(struct gui_widget *w, int id)    /* (the list's choice) */
{
    struct tabs *t = (struct tabs *)w;
    tabs_go(t, id);
    if (t->style != GUI_TABS_ROWS) {
        tabs_show(t);
        gui_damage(w);
    }
}

/* GUI_TABS_MENU: every title in a menu dropped at x, y, the chosen one checked. */
static void tabs_list(struct tabs *t, int x, int y)
{
    struct gui_widget *c;
    int i = 0;
    if (!t->menu) {
        t->menu = gui_menu_new();
        gui_menu_to(t->menu, &t->w, tabs_pick);
    }
    gui_menu_clear(t->menu);
    for (c = t->w.first; c; c = c->next, i++) {
        gui_menu_item(t->menu, gui_get_text(c), i, NULL);
        if (i == t->at)
            gui_menu_check(t->menu, i, 1);
    }
    gui_popup_menu(t->w.win, t->menu, x, y);
}

static int tabs_event(struct gui_widget *w, struct gui_ev *e)
{
    struct tabs *t = (struct tabs *)w;
    if (e->type == GUI_EV_KEY && e->key == GUI_K_F4 && (e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT)) == GLOS_MOD_CTRL
        && t->flags & GUI_TABS_CLOSE && tabs_count(t)) {
        t->closing = t->at;                     /* Ctrl+F4: the chosen page's close asked */
        gui_send(w, GUI_ON_CLOSE);
        return 1;
    }
    if (e->type == GUI_EV_KEY && !(e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT))) {
        int list = t->style == GUI_TABS_LIST;
        if (e->key == GUI_K_LEFT || (list && e->key == GUI_K_UP)) {
            if (t->at > 0)
                tabs_go(t, t->at - 1);
            return 1;
        }
        if (e->key == GUI_K_RIGHT || (list && e->key == GUI_K_DOWN)) {
            tabs_go(t, t->at + 1);
            return 1;
        }
        return 0;
    }
    if (t->style == GUI_TABS_LIST && t->sb.r.w && gui_sb_event(w, &t->sb, e, 1)) {
        if (t->sb.pos != t->first) {
            t->first = t->sb.pos;
            gui_damage(w);
        }
        return 1;
    }
    if (t->press >= 0 && (e->type == GUI_EV_MOVE || e->type == GUI_EV_RELEASE)) {    /* a title held */
        struct gfx_rect r[TABS_MAX];
        int i, n = tabs_count(t), to = t->target;
        tabs_geom(t, w->r.x, w->r.y, w->r.w, w->r.h, r);
        for (i = 0; i < n && i < TABS_MAX; i++)
            if (r[i].w && e->x >= r[i].x && e->x < r[i].x + r[i].w && e->y >= r[i].y && e->y < r[i].y + TAB_H)
                to = i;
        if (t->flags & GUI_TABS_DRAG) {         /* well out of the strip (a pane to dock elsewhere) */
            int out = e->y < w->r.y - 16 || e->y > w->r.y + TAB_H + 16 || e->x < w->r.x - 16
                      || e->x > w->r.x + w->r.w + 16;
            if (out != t->out) {
                t->out = out;
                if (out)
                    t->moving = 1;
                gui_damage(w);
            }
        }
        if (e->type == GUI_EV_MOVE) {
            if (!t->moving && (e->x - t->press_x > 5 || t->press_x - e->x > 5))
                t->moving = 1;
            if (t->moving && to != t->target) {
                t->target = to;
                gui_damage(w);
            }
            return 1;
        }
        if (t->moving && t->out) {              /* let go out there: the app's (GUI_ON_DROP) */
            t->moving = t->out = 0;
            t->dropped = t->press, t->drop_x = e->x, t->drop_y = e->y;
            t->press = -1;
            gui_damage(w);
            gui_send(w, GUI_ON_DROP);
            return 1;
        }
        if (t->moving) {
            t->moving = 0;
            if (to != t->press)
                tabs_move(t, t->press, to);
            gui_damage(w);
        }
        t->press = -1;
        return 1;
    }
    if (e->type == GUI_EV_PRESS && (e->button == 1 || e->button == 4)) {
        struct gfx_rect r[TABS_MAX];
        int i, n = tabs_count(t), room = tabs_geom(t, w->r.x, w->r.y, w->r.w, w->r.h, r);
        int arrows = tabs_arrows(t, w->r.w), ex = w->r.x + w->r.w - extras(t);
        int close = t->flags & GUI_TABS_CLOSE && t->style != GUI_TABS_LIST;
        if (t->style == GUI_TABS_LIST ? e->x >= w->r.x + room : e->y >= w->r.y + room)
            return 0;                           /* (the page's) */
        if (e->button == 1 && extras(t) && e->x >= ex && e->y < w->r.y + TAB_H) {
            if (t->flags & GUI_TABS_NEW && e->x < ex + BTN_W) {
                gui_send(w, GUI_ON_NEW);        /* (the app adds a page) */
                return 1;
            }
            if (t->flags & GUI_TABS_MENU)
                tabs_list(t, w->r.x + w->r.w - BTN_W, w->r.y + TAB_H - 1);
            return 1;
        }
        if (e->button == 1 && arrows && e->x >= ex - arrows && e->x < ex) {
            if (e->x < ex - GUI_SB) {
                if (t->first > 0)
                    t->first--;
            } else {
                for (i = n < TABS_MAX ? n : TABS_MAX; i > 0 && !r[i - 1].w; i--)
                    ;
                if (i < n && t->first < n - 1)
                    t->first++;                 /* (a title after the last shown: one more along) */
            }
            gui_damage(w);
            return 1;
        }
        for (i = 0; i < n && i < TABS_MAX; i++)
            if (r[i].w && e->x >= r[i].x && e->x < r[i].x + r[i].w && e->y >= r[i].y && e->y < r[i].y + TAB_H) {
                if (close && (e->button == 4 || e->x >= r[i].x + r[i].w - CLOSE_W - 1)) {
                    t->closing = i;             /* (the app removes the page if it agrees: gui_tab_remove) */
                    gui_send(w, GUI_ON_CLOSE);
                    return 1;
                }
                if (e->button != 1)
                    return 1;
                tabs_go(t, i);
                if (t->flags & GUI_TABS_MOVE && t->style != GUI_TABS_LIST)
                    t->press = t->target = i, t->press_x = e->x, t->moving = 0;
                break;
            }
        return 1;
    }
    return 0;
}

static void tabs_destroy(struct gui_widget *w)
{
    struct tabs *t = (struct tabs *)w;
    if (t->menu)
        gui_menu_free(t->menu);
}

const struct gui_class gui_tabs_class = { "tabs", GUI_C_FOCUS, tabs_draw, tabs_event, tabs_measure, tabs_layout,
                                          tabs_destroy };

struct gui_widget *gui_tabs(struct gui_widget *parent)
{
    struct tabs *t = (struct tabs *)gui_new(parent, &gui_tabs_class, sizeof(struct tabs));
    t->press = -1;
    return &t->w;
}

struct gui_widget *gui_tab(struct gui_widget *tabs, const char *title)
{
    struct gui_widget *page = gui_vbox(tabs, GUI_GAP, GUI_PAD);
    gui_set_text(page, title);
    gui_set_mnemonic(page, "");                 /* (a page's title is no key of its own) */
    if (page != tabs->first)
        page->flags |= GUI_HIDDEN;
    return page;
}

int gui_tabs_get(struct gui_widget *tabs) { return ((struct tabs *)tabs)->at; }
void gui_tabs_set(struct gui_widget *tabs, int page) { tabs_go((struct tabs *)tabs, page); }

void gui_tabs_flags(struct gui_widget *tabs, unsigned flags)
{
    ((struct tabs *)tabs)->flags = flags;
    gui_damage(tabs);
    if (tabs->win)
        gui_relayout(tabs->win);
}

void gui_tabs_icon(struct gui_widget *tabs, int page, const unsigned char *icon)
{
    struct tabs *t = (struct tabs *)tabs;
    struct gui_widget *c = gui_tabs_page(tabs, page);
    int i, free_at = -1;
    if (!c)
        return;
    for (i = 0; i < TABS_MAX; i++) {
        if (t->icon[i].page == c) {
            t->icon[i].icon = icon;
            if (!icon)
                t->icon[i].page = NULL;
            gui_relayout(tabs->win);
            return;
        }
        if (!t->icon[i].page && free_at < 0)
            free_at = i;
    }
    if (icon && free_at >= 0) {
        t->icon[free_at].page = c, t->icon[free_at].icon = icon;
        gui_relayout(tabs->win);
    }
}

int gui_tabs_closing(struct gui_widget *tabs) { return ((struct tabs *)tabs)->closing; }

int gui_tabs_dropped(struct gui_widget *tabs, int *x, int *y)
{
    struct tabs *t = (struct tabs *)tabs;
    *x = t->drop_x, *y = t->drop_y;
    return t->dropped;
}

/* Pages came or went other than by the tabs (a docked pane moved: dock.c): the chosen one among those there. */
void gui_tabs_fix(struct gui_widget *tabs)
{
    struct tabs *t = (struct tabs *)tabs;
    int n = tabs_count(t);
    if (t->at >= n)
        t->at = n > 0 ? n - 1 : 0;
    if (t->first >= n)
        t->first = n > 0 ? n - 1 : 0;
    gui_damage(tabs);
    if (tabs->win)
        gui_relayout(tabs->win);
}

struct gui_widget *gui_tabs_page(struct gui_widget *tabs, int page) { return page_at((struct tabs *)tabs, page); }

void gui_tab_remove(struct gui_widget *tabs, int page)
{
    struct tabs *t = (struct tabs *)tabs;
    struct gui_widget *p = page_at(t, page);
    int was = t->at, n;
    if (!p)
        return;
    gui_remove(p);
    n = tabs_count(t);
    if (t->at > page || t->at >= n)             /* (the one after it, or the last; the chosen's index moves down
                                                   with the pages after the one gone) */
        t->at = t->at > 0 ? t->at - 1 : 0;
    if (t->first > 0 && t->first >= n)
        t->first = n - 1;
    gui_damage(tabs);
    if (tabs->win) {
        gui_relayout(tabs->win);
        if (!tabs->win->focus)                  /* (the focus was in the page that went) */
            gui_focus(tabs);
    }
    if (was == page && n)
        gui_send(tabs, GUI_ON_SELECT);
}

void gui_tabs_style(struct gui_widget *tabs, int style)
{
    struct tabs *t = (struct tabs *)tabs;
    t->style = style;
    t->first = 0;
    gui_damage(tabs);
    if (tabs->win)
        gui_relayout(tabs->win);
}

/* ---- the scrolling area: a vbox taller than the room it has, a bar at its right */

struct scroll {
    struct gui_widget w;
    struct gui_sb sb;
};

static void scroll_measure(struct gui_widget *w, int *pw, int *ph)
{
    int a = 0, b = 0;
    if (w->first)
        gui_measure(w->first, &a, &b);
    *pw = a + GUI_SB;
    *ph = b < 120 ? b : 120;
}

static void scroll_layout(struct gui_widget *w)
{
    struct scroll *s = (struct scroll *)w;
    struct gui_sb was = s->sb;
    int a = 0, b = 0;
    if (!w->first)
        return;
    gui_measure(w->first, &a, &b);
    s->sb.total = b;
    s->sb.page = w->r.h;
    gui_sb_clamp(&s->sb);
    s->sb.r.x = w->r.x + w->r.w - GUI_SB, s->sb.r.y = w->r.y, s->sb.r.w = GUI_SB, s->sb.r.h = w->r.h;
    if (b <= w->r.h)
        s->sb.r.w = 0;
    gui_sb_relaid(w, &was, &s->sb);             /* (its range follows what is in it, which may grow in place) */
    gui_place(w->first, w->r.x, w->r.y - s->sb.pos, w->r.w - (s->sb.r.w ? GUI_SB : 0), b > w->r.h ? b : w->r.h);
}

static void scroll_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct scroll *sc = (struct scroll *)w;
    gui_fill(s, &w->r, GUI_FACE);
    if (sc->sb.r.w)
        gui_sb_draw(s, &sc->sb, 1);
}

static int scroll_event(struct gui_widget *w, struct gui_ev *e)
{
    struct scroll *sc = (struct scroll *)w;
    int old = sc->sb.pos;
    if (gui_sb_event(w, &sc->sb, e, 16)) {
        if (sc->sb.pos != old && w->win)
            gui_relayout(w->win);
        return 1;
    }
    return 0;
}

static const struct gui_class scroll_class = { "scroll", 0, scroll_draw, scroll_event, scroll_measure, scroll_layout,
                                               NULL };

/* The scrolling area p scrolled so that w, inside it, shows (its top, if it is taller than the area): 1 if it moved.
   As laid out now: the window is laid out again before w's new place is known. */
static int scroll_to(struct gui_widget *p, struct gui_widget *w)
{
    struct scroll *s = (struct scroll *)p;
    int top = w->r.y - p->r.y, bottom = top + w->r.h, old = s->sb.pos;
    if (top < 0)
        s->sb.pos += top;
    else if (bottom > p->r.h)
        s->sb.pos += bottom - p->r.h < top ? bottom - p->r.h : top;
    gui_sb_clamp(&s->sb);
    if (s->sb.pos == old)
        return 0;
    if (p->win) {
        gui_damage_rect(p->win, &s->sb.r);      /* (2026-12-19: its bar's thumb; what is in it moves as it is laid
                                                   out, which damages it) */
        gui_relayout(p->win);
    }
    return 1;
}

/* (display modes M9) A widget given the focus inside a scrolling area: scrolled into view (the keyboard reaches
   every row of a page taller than its room). */
void gui_scroll_reveal(struct gui_widget *w)
{
    struct gui_widget *p;
    for (p = w ? w->parent : NULL; p; p = p->parent)
        if (p->cls == &scroll_class) {
            scroll_to(p, w);
            return;
        }
}

/* (gui_reveal's, core.c) area, if it is a scrolling area round w, scrolled so that w shows: 1 if it moved. */
int gui_scroll_show(struct gui_widget *area, struct gui_widget *w)
{
    return area->cls == &scroll_class ? scroll_to(area, w) : 0;
}

/* (gui_reveal's) page, if it is a page of tabs, chosen: 1 if it wasn't (the tabs' GUI_ON_SELECT told, as when the
   user chooses it). */
int gui_tabs_show_page(struct gui_widget *page)
{
    struct gui_widget *t = page->parent, *c;
    int i = 0;
    if (!t || t->cls != &gui_tabs_class)
        return 0;
    for (c = t->first; c && c != page; c = c->next)
        i++;
    if (!c || ((struct tabs *)t)->at == i)
        return 0;
    tabs_go((struct tabs *)t, i);
    return 1;
}

/* (2026-12-19, core.c's gui_set_text) page's title, if it is a page of tabs, changed: the strip of titles damaged (the
   tabs draw it, round the page; the page's own place is the layout's, which damages it if the title moves it). A
   layout damaged the whole window before. */
void gui_tabs_title_damage(struct gui_widget *page)
{
    struct tabs *t = (struct tabs *)page->parent;
    struct gfx_rect r[TABS_MAX], strip;
    int room;
    if (!t || t->w.cls != &gui_tabs_class || !t->w.win)
        return;
    room = tabs_geom(t, t->w.r.x, t->w.r.y, t->w.r.w, t->w.r.h, r);
    strip = t->w.r;
    if (t->style == GUI_TABS_LIST)
        strip.w = room + GUI_GAP + 1;
    else
        strip.h = room + 1;
    gui_damage_rect(t->w.win, &strip);
}

struct gui_widget *gui_scroll(struct gui_widget *parent)
{
    struct gui_widget *s = gui_new(parent, &scroll_class, sizeof(struct scroll));
    s->grow = 1;
    return gui_vbox(s, GUI_GAP, GUI_PAD);
}
