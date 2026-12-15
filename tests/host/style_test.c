/* style_test.c - styles' scopes (make host-test; docs/v1/toolkit-parity-plan.md 6, step S1, and GLOS's review's
 * conditions): counted and put back.
 *
 * A window of 200 widgets with no style anywhere is drawn with no scope entered, and a style elsewhere still leaves
 * it so; a styled subtree enters one scope a styled widget. Canvases (the app's drawing) record the look they are
 * drawn in: a box's colours and font reach what is in it (the face's colours and the font: inherited) but not its
 * other roles; a nested style's font steps from the theme's size, not its parent's; siblings after a nested style
 * have their parent's look again; a role named by a style follows the theme, and a colour of its own gives way to a
 * contrast theme. After every drawing gui_theme and the fonts are the theme's. The app's boundaries: a button's `on`
 * function (gui_send), an idle function in gui_step and in gui_modal opened from a styled canvas's event, all in the
 * theme's own look, the canvas's look back when they return. A theme read again while a scope is set aside leaves
 * the new theme once the scopes are left. Scopes nested past the stack's depth give the base look, once said. A
 * shared style changed is drawn again in both its widgets; a widget's own style is a copy; counts hold it while a
 * widget has it. The smoothing list follows a style's size (the text drawn as the theme's large size draws it).
 * The fonts' slots: gui_font, gui_bold and gui_mono stay the same three objects through a change of the theme's face
 * (Classic's sans, Terminal's mono), their contents following it; a label made under the mono theme follows a switch
 * to Classic; a style's face reaches labels made before it (gui_font's, and gui_bold's by gui_label_style) under
 * either theme; and the UI's text under the mono theme is smoothed as the mono font is.
 * (S2) Edges: a label's padding and border added to its measured size, its class placed inside them (w->r), its
 * whole hit by the mouse and damaged; the border drawn at its edge in the style's line; a field's own frame given way
 * to no border, or reaching over its padding; margins added round a box's child and a form's label, its place inside
 * them, a press in them its parent's; a shared style's padding changed lays out both its widgets again. Transparency's
 * draw order: in a damaged piece the parent's ground is drawn first, a transparent button leaving it (the opaque
 * twin's face its own), and a piece holding only another child draws the parent then that child. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "../../sdk/gui/guiint.h"

void glosshim_unit(int bpp);

static int fails;

#define CHECK(c, ...) do { if (!(c)) { printf("style_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

struct look {
    unsigned face, text, mark, dim;
    int height, draws;
    const char *font;
};
static struct look seen[8], on_seen, idle_seen, ev_seen, after_seen;
static int on_told, idle_ran;
static struct gui_window *dialog;

static void record(struct look *l)
{
    l->face = GUI_FACE, l->text = GUI_TEXT, l->mark = GUI_MARK, l->dim = GUI_DIM;
    l->height = gui_font->height, l->font = gui_font->name;
}

static void probe(struct gui_widget *w, struct gfx_surface *s)        /* (a canvas's draw function) */
{
    (void)s;
    record(&seen[w->id]);
    seen[w->id].draws++;
}

static int is_base(const struct look *l)
{
    const struct glos_theme *b = gui_theme_base();
    return l->face == b->colour[GLOS_ROLE_FACE] && l->text == b->colour[GLOS_ROLE_FACE_TEXT]
           && l->mark == b->colour[GLOS_ROLE_MARK] && l->height == gfx_font_ui.height
           && !strcmp(l->font, gfx_font_ui.name);
}

static int theme_is_base(void)                  /* gui_theme and the fonts as the theme has them */
{
    const struct glos_theme *b = gui_theme_base();
    return !memcmp(gui_theme.colour, b->colour, sizeof b->colour) && gui_font->height == gfx_font_ui.height
           && !strcmp(gui_font->name, gfx_font_ui.name) && !strcmp(gui_bold->name, gfx_font_bold.name)
           && !strcmp(gui_mono->name, gfx_font_mono.name) && gui_scope_depth() == 0;
}

static void on_button(struct gui_widget *w, int what)
{
    (void)w, (void)what;
    record(&on_seen);
    on_told++;
}

static void idle_check(void *arg)               /* (in gui_step, and in gui_modal's loop: then it ends the dialog) */
{
    record(&idle_seen);
    idle_ran++;
    gui_idle(idle_check, arg, 0);
    if (arg)
        gui_end_modal((struct gui_window *)arg, 1);
}

static int probe_event(struct gui_widget *w, struct gui_ev *e)  /* (a canvas's event function: the app's, styled) */
{
    (void)w;
    if (e->type != GUI_EV_KEY)
        return 0;
    record(&ev_seen);
    if (e->key == 1) {                          /* gui_step from it */
        idle_ran = 0;
        gui_idle(idle_check, NULL, 1);
        gui_step(5);
    } else if (e->key == 2) {                   /* gui_modal from it */
        idle_ran = 0;
        dialog = gui_window("dialog", 100, 60, GUI_W_DIALOG);
        gui_label(dialog->root, "A dialog");
        gui_idle(idle_check, dialog, 1);
        gui_modal(dialog);
    } else if (e->key == 3) {                   /* the theme read again while the scope is set aside */
        struct gui_scope sc;
        gui_scope_base(&sc);
        gui_theme.colour[GLOS_ROLE_FACE] = 0x445566;
        gui_style_rebase();
        gui_scope_leave(&sc);
    }
    record(&after_seen);
    return 1;
}

static void key_to(struct gui_widget *w, unsigned key)
{
    struct gui_ev e;
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_KEY, e.key = key, e.ch = key == GUI_K_SPACE ? ' ' : 0;
    gui_event_to(w, &e);
}

static void redraw_all(struct gui_window *win)
{
    struct gfx_rect all = { 0, 0, win->w, win->h };
    gui_damage_rect(win, &all);
    gui_step(0);
}

/* Text in a styled canvas drawn as the theme's large size draws it: the smoothing list switched with the font. */
static unsigned char text_px[2][40 * 20 * 4];
static int text_at;

static int text_mono;                           /* (1: drawn with gui_mono, not gui_font) */

static void text_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct gfx_surface t;
    (void)w, (void)s;
    gfx_init(&t, text_px[text_at], 40, 20, 40 * 4, &gfx_fmt888);
    gfx_fill(&t, 0, 0, 40, 20, 0xFFFFFF);
    gfx_text(&t, 1, 1, text_mono ? gui_mono : gui_font, "Ag", -1, 0x000000);
}

static int label_w(struct gui_widget *l)        /* (measured as the toolkit lays it out: in its parents' scope) */
{
    int pw, ph;
    gui_measure(l, &pw, &ph);
    return pw;
}

/* (S2) A parent of the test's own: fills its ground, says when it is drawn ('P'), its children side by side. */
static char order[16];
static int norder;

static void ground_draw(struct gui_widget *w, struct gfx_surface *s)
{
    gfx_fill(s, w->r.x, w->r.y, w->r.w, w->r.h, 0x123456);
    if (norder < 15)
        order[norder++] = 'P', order[norder] = 0;
}

static void ground_measure(struct gui_widget *w, int *pw, int *ph) { (void)w, *pw = 300, *ph = 40; }

static void ground_layout(struct gui_widget *w)
{
    struct gui_widget *c;
    int x = w->r.x + 4, pw, ph;
    for (c = w->first; c; c = c->next) {
        gui_measure(c, &pw, &ph);
        gui_place(c, x, w->r.y + 4, pw, ph);
        x += pw + 4;
    }
}

static const struct gui_class ground_class = { "ground", 0, ground_draw, NULL, ground_measure, ground_layout, NULL };

static void mark_draw(struct gui_widget *w, struct gfx_surface *s)    /* (a canvas's: 'K') */
{
    (void)w, (void)s;
    if (norder < 15)
        order[norder++] = 'K', order[norder] = 0;
}

static unsigned px_at(struct gui_window *win, int x, int y)
{
    return gfx_rgb(&win->back.fmt, gfx_get(&win->back, x, y));
}

static void theme_face(int face)                /* (as core.c reads a theme: the fonts, then the base kept) */
{
    gui_theme.face = face;
    gui_fonts_apply();
    gui_style_rebase();
}

int main(void)
{
    struct gui_window *plain, *win;
    struct gui_widget *box, *p, *q, *c0, *c1, *c2, *c3, *b, *row, *x, *deep, *s1, *s2;
    struct gui_style *sp, *sq, *sc2, *shared, *own, *st;
    char *argv[] = { "C:\\GLOS\\STYLE.EXE", NULL };
    int i;
    unsigned face0;

    glosshim_unit(32);
    glos_setting_set("display", "font_smoothing", "on", NULL, NULL, 0);
    if (gui_init(1, argv) != 0)
        return printf("style_test: no gui_init\n"), 1;

    /* 200 widgets, no style anywhere: no scope (and nothing for one to do) */
    plain = gui_window("plain", 600, 440, 0);
    box = gui_vbox(plain->root, 2, 2);
    for (i = 0; i < 50; i++) {
        row = gui_hbox(box, 2, 0);
        gui_label(row, "A label");
        gui_button(row, "Button", NULL, i);
        gui_field(row, 6);
    }
    gui_show(plain, 1);
    redraw_all(plain);
    CHECK(gui_style_live == 0, "no style: live %u", gui_style_live);
    CHECK(gui_style_stats.entered == 0 && gui_style_stats.pushed == 0 && gui_style_stats.base == 0,
          "no style: %u entered, %u pushed, %u base", gui_style_stats.entered, gui_style_stats.pushed,
          gui_style_stats.base);

    /* a styled subtree: p (a face, its text by role, an accent not inherited, bold one size up) holding c1 and q
       (its own text colour) holding c2 (mono a size down: from the theme's size) and, after q, c3 */
    win = gui_window("styled", 400, 300, 0);
    c0 = gui_canvas(win->root, 40, 20, probe, NULL);
    c0->id = 0;
    p = gui_vbox(win->root, 2, 2);
    sp = gui_style_new();
    CHECK(gui_style_colour(sp, GLOS_ROLE_FACE, 0x123456) == 0, "colour refused");
    gui_style_colour(sp, GLOS_ROLE_FACE_TEXT, GUI_STYLE_ROLE(GLOS_ROLE_MARK_TEXT));
    gui_style_colour(sp, GLOS_ROLE_MARK, 0xABCDEF);
    CHECK(gui_style_font(sp, GUI_FONT_BOLD, GUI_SIZE_STEP(1)) == 0, "font refused");
    CHECK(gui_style_colour(sp, GLOS_ROLES, 0) == -1 && gui_style_colour(sp, 0, 0x01000000u) == -1
          && gui_style_font(sp, GUI_FONT_MONO, 12) == -1, "a bad role, colour or size taken");
    gui_set_style(p, sp);
    gui_style_unref(sp);                        /* (p's now) */
    c1 = gui_canvas(p, 40, 20, probe, probe_event);
    c1->id = 1;
    q = gui_vbox(p, 2, 2);
    sq = gui_style_new();
    gui_style_colour(sq, GLOS_ROLE_FACE_TEXT, 0x00FF00);
    gui_set_style(q, sq);
    gui_style_unref(sq);
    c2 = gui_canvas(q, 40, 20, probe, NULL);
    c2->id = 2;
    sc2 = gui_style_new();
    gui_style_font(sc2, GUI_FONT_MONO, GUI_SIZE_STEP(-1));
    gui_set_style(c2, sc2);
    gui_style_unref(sc2);
    c3 = gui_canvas(p, 40, 20, probe, NULL);
    c3->id = 3;
    b = gui_button(p, "Press", on_button, 0);
    gui_show(win, 1);
    face0 = gui_theme_base()->colour[GLOS_ROLE_FACE];
    memset(&gui_style_stats, 0, sizeof gui_style_stats);
    memset(seen, 0, sizeof seen);
    redraw_all(win);
    CHECK(gui_style_stats.entered == 3, "styled: %u scopes entered, want 3 (p, q, c2)", gui_style_stats.entered);
    CHECK(theme_is_base(), "styled: the theme not as it was after drawing");
    CHECK(is_base(&seen[0]), "c0 (no style round it): not the theme's look");
    CHECK(seen[1].face == 0x123456 && seen[1].text == gui_theme_base()->colour[GLOS_ROLE_MARK_TEXT]
          && seen[1].mark == gui_theme_base()->colour[GLOS_ROLE_MARK], "c1: face %06X text %06X mark %06X",
          seen[1].face, seen[1].text, seen[1].mark);
    CHECK(seen[1].height == 17 && !strcmp(seen[1].font, "DejaVu Sans Bold 14"), "c1: font %s %d", seen[1].font,
          seen[1].height);
    CHECK(seen[2].face == 0x123456 && seen[2].text == 0x00FF00, "c2: face %06X text %06X", seen[2].face, seen[2].text);
    CHECK(seen[2].height == 12 && !strcmp(seen[2].font, "DejaVu Sans Mono Book 9"), "c2: font %s %d", seen[2].font,
          seen[2].height);
    CHECK(seen[3].face == 0x123456 && seen[3].text == seen[1].text && seen[3].height == 17,
          "c3 (after q): face %06X text %06X height %d", seen[3].face, seen[3].text, seen[3].height);
    CHECK(seen[0].draws == 1 && seen[1].draws == 1 && seen[2].draws == 1 && seen[3].draws == 1, "draws %d %d %d %d",
          seen[0].draws, seen[1].draws, seen[2].draws, seen[3].draws);

    /* the unstyled window again, a style alive elsewhere: still no scope */
    memset(&gui_style_stats, 0, sizeof gui_style_stats);
    redraw_all(plain);
    CHECK(gui_style_stats.entered == 0 && gui_style_stats.pushed == 0 && gui_style_stats.base == 0,
          "plain with styles elsewhere: %u entered, %u pushed, %u base", gui_style_stats.entered,
          gui_style_stats.pushed, gui_style_stats.base);

    /* the app's boundaries */
    on_told = 0;
    key_to(b, GUI_K_SPACE);                     /* (the button's class in p's look; its `on` in the theme's) */
    CHECK(on_told == 1 && is_base(&on_seen), "gui_send: told %d, face %06X font %s", on_told, on_seen.face,
          on_seen.font);
    CHECK(theme_is_base(), "after the button: not the theme's");
    key_to(c1, 1);                              /* gui_step from c1's event */
    CHECK(ev_seen.face == 0x123456 && ev_seen.height == 17, "c1's event: face %06X height %d", ev_seen.face,
          ev_seen.height);
    CHECK(idle_ran == 1 && is_base(&idle_seen), "gui_step: idle %d, face %06X font %s", idle_ran, idle_seen.face,
          idle_seen.font);
    CHECK(after_seen.face == 0x123456 && after_seen.height == 17, "after gui_step: face %06X height %d",
          after_seen.face, after_seen.height);
    key_to(c1, 2);                              /* gui_modal from c1's event */
    CHECK(idle_ran == 1 && is_base(&idle_seen), "gui_modal: idle %d, face %06X font %s", idle_ran, idle_seen.face,
          idle_seen.font);
    CHECK(after_seen.face == 0x123456 && after_seen.height == 17 && after_seen.text == seen[1].text,
          "after gui_modal: face %06X height %d", after_seen.face, after_seen.height);
    CHECK(theme_is_base(), "after the events: not the theme's");
    key_to(c1, 3);                              /* the theme read again inside it */
    CHECK(after_seen.face == 0x123456, "after the theme: face %06X", after_seen.face);
    CHECK(gui_theme.colour[GLOS_ROLE_FACE] == 0x445566 && gui_theme_base()->colour[GLOS_ROLE_FACE] == 0x445566
          && theme_is_base(), "the theme read inside a scope: face %06X", gui_theme.colour[GLOS_ROLE_FACE]);
    gui_theme.colour[GLOS_ROLE_FACE] = face0;
    gui_style_rebase();

    /* a contrast theme: p's own face gives way, its text by role stays */
    gui_theme.flags |= GLOS_THEME_CONTRAST;
    gui_style_rebase();
    redraw_all(win);
    CHECK(seen[1].face == face0 && seen[1].text == gui_theme_base()->colour[GLOS_ROLE_MARK_TEXT],
          "contrast: c1 face %06X text %06X", seen[1].face, seen[1].text);
    CHECK(seen[2].text == gui_theme_base()->colour[GLOS_ROLE_MARK_TEXT] && seen[2].height == 12,
          "contrast: c2 text %06X (q's own given way: p's by role), height %d", seen[2].text, seen[2].height);
    gui_theme.flags &= ~(unsigned)GLOS_THEME_CONTRAST;
    gui_style_rebase();

    /* a shared style changed: both its widgets drawn again in it; counts; a widget's own style a copy */
    shared = gui_style_new();
    gui_style_colour(shared, GLOS_ROLE_FACE, 0x111111);
    row = gui_hbox(win->root, 2, 2);
    s1 = gui_canvas(row, 30, 20, probe, NULL);
    s1->id = 4;
    s2 = gui_canvas(row, 30, 20, probe, NULL);
    s2->id = 5;
    gui_set_style(s1, shared);
    gui_set_style(s2, shared);
    gui_style_unref(shared);                    /* (the two widgets' counts keep it) */
    gui_step(0);
    CHECK(seen[4].face == 0x111111 && seen[5].face == 0x111111, "shared: %06X %06X", seen[4].face, seen[5].face);
    seen[4].draws = seen[5].draws = 0;
    gui_style_colour(shared, GLOS_ROLE_FACE, 0x222222);
    gui_step(0);                                /* (swept: both damaged and laid out, then drawn) */
    CHECK(seen[4].draws == 1 && seen[5].draws == 1 && seen[4].face == 0x222222 && seen[5].face == 0x222222,
          "shared changed: drawn %d %d, %06X %06X", seen[4].draws, seen[5].draws, seen[4].face, seen[5].face);
    own = gui_own_style(s2);
    CHECK(own && own != shared && gui_own_style(s2) == own, "own: not a style of its own");
    gui_style_colour(own, GLOS_ROLE_FACE, 0x333333);
    gui_step(0);
    CHECK(seen[4].face == 0x222222 && seen[5].face == 0x333333, "own: %06X %06X", seen[4].face, seen[5].face);
    gui_remove(s2);                             /* (its own style freed with it; the shared one kept by s1) */
    gui_style_colour(shared, GLOS_ROLE_FACE, 0x444444);
    gui_step(0);
    CHECK(seen[4].face == 0x444444, "shared, one widget left: %06X", seen[4].face);
    CHECK(theme_is_base(), "after the shared style: not the theme's");

    /* past the depth: nested boxes, a style each (text colours: inherited), a canvas at the bottom */
    x = win->root;
    for (i = 0; i < 20; i++) {
        x = gui_vbox(x, 0, 0);
        st = gui_style_new();
        gui_style_colour(st, GLOS_ROLE_FACE_TEXT, 0x010101u * (unsigned)(i + 1));
        gui_set_style(x, st);
        gui_style_unref(st);
    }
    deep = gui_canvas(x, 20, 10, probe, NULL);
    deep->id = 6;
    memset(&gui_style_stats, 0, sizeof gui_style_stats);
    redraw_all(win);
    CHECK(gui_style_stats.overflow > 0, "deep: no scope past the depth");
    CHECK(seen[6].text == gui_theme_base()->colour[GLOS_ROLE_FACE_TEXT], "deep: text %06X, not the theme's",
          seen[6].text);
    CHECK(theme_is_base(), "after the deep: not the theme's");

    /* the smoothing list with the font: a canvas one size up draws "Ag" as the large size does */
    {
        struct gui_window *t = gui_window("text", 100, 40, 0);
        struct gui_widget *c = gui_canvas(t->root, 40, 20, text_draw, NULL);
        struct gui_style *big = gui_style_new();
        gui_style_font(big, GUI_FONT_THEME, GUI_SIZE_STEP(1));
        gui_set_style(c, big);
        gui_style_unref(big);
        text_at = 0;
        gui_show(t, 1);
        gui_set_style(c, NULL);
        gui_theme.text = 2;                     /* (the theme's large text, no style) */
        gui_fonts_apply();
        text_at = 1;
        redraw_all(t);
        CHECK(!memcmp(text_px[0], text_px[1], sizeof text_px[0]), "smoothing: a style's large text drawn otherwise");
        gui_theme.text = 1;
        gui_fonts_apply();
        {                                       /* (and smoothed at all: not the 1-bit glyphs) */
            int grey = 0;
            for (i = 0; i < 40 * 20; i++)
                grey += text_px[0][i * 4] != 0 && text_px[0][i * 4] != 0xFF;
            CHECK(grey > 0, "smoothing: no blended pixel");
        }
        gui_close(t);
    }

    /* the fonts' slots: the theme's face changed (Classic to Terminal and back), and a style's face, reach labels
       made before either */
    {
        const struct gfx_font *f0 = gui_font, *b0 = gui_bold, *m0 = gui_mono;
        const char *txt = "Fonts in slots";
        int wsans = gui_text_w(&gfx_font_ui, txt), wbold = gui_text_w(&gfx_font_bold, txt);
        int wmono = gui_text_w(&gfx_font_mono, txt), face_was = gui_theme.face, grey;
        struct gui_window *t;
        struct gui_widget *panel, *l1, *l2, *l3;
        struct gui_style *st2;
        CHECK(wsans != wbold && wsans != wmono && wbold != wmono, "slots: widths %d %d %d alike", wsans, wbold, wmono);
        theme_face(GLOS_FACE_MONO);             /* (Terminal's: the UI in the mono face) */
        CHECK(gui_font == f0 && gui_bold == b0 && gui_mono == m0, "mono theme: the pointers moved");
        CHECK(!strcmp(gui_font->name, gfx_font_mono.name) && !strcmp(gui_bold->name, gfx_font_mono.name)
              && !strcmp(gui_mono->name, gfx_font_mono.name), "mono theme: UI %s, bold %s, mono %s", gui_font->name,
              gui_bold->name, gui_mono->name);
        t = gui_window("slots", 300, 120, 0);
        panel = gui_vbox(t->root, 2, 2);
        l1 = gui_label(panel, txt);             /* (gui_font, as a label keeps it) */
        l2 = gui_label(panel, txt);
        gui_label_style(l2, gui_bold, GFX_NONE, -1);
        l3 = gui_label(t->root, txt);           /* (outside the panel) */
        gui_canvas(t->root, 40, 20, text_draw, NULL);
        gui_show(t, 1);
        CHECK(label_w(l1) == wmono && label_w(l2) == wmono, "mono theme: labels %d %d, want mono's %d", label_w(l1),
              label_w(l2), wmono);
        text_at = 0, text_mono = 0;             /* (the UI's text under the mono theme, smoothed as mono's) */
        redraw_all(t);

        st2 = gui_style_new();                  /* a style's sans face reaches labels made before it (mono theme) */
        gui_style_font(st2, GUI_FONT_SANS, GUI_SIZE_STEP(0));
        gui_set_style(panel, st2);
        CHECK(label_w(l1) == wsans && label_w(l2) == wbold && label_w(l3) == wmono,
              "mono theme, a sans style: labels %d %d (want %d %d), outside %d (want %d)", label_w(l1), label_w(l2),
              wsans, wbold, label_w(l3), wmono);
        CHECK(!strcmp(gui_font->name, gfx_font_mono.name) && gui_scope_depth() == 0, "mono theme: after the style %s",
              gui_font->name);
        gui_set_style(panel, NULL);

        theme_face(GLOS_FACE_SANS);             /* back to Classic: the labels made under the mono theme follow */
        CHECK(gui_font == f0 && gui_bold == b0 && gui_mono == m0, "Classic again: the pointers moved");
        CHECK(!strcmp(gui_font->name, gfx_font_ui.name) && !strcmp(gui_bold->name, gfx_font_bold.name),
              "Classic again: UI %s, bold %s", gui_font->name, gui_bold->name);
        CHECK(label_w(l1) == wsans && label_w(l2) == wbold, "Classic again: labels %d %d, want %d %d", label_w(l1),
              label_w(l2), wsans, wbold);
        text_at = 1, text_mono = 1;             /* (the mono font itself, as Classic smooths it) */
        redraw_all(t);
        CHECK(!memcmp(text_px[0], text_px[1], sizeof text_px[0]),
              "slots: the mono theme's UI text drawn otherwise than mono's");
        for (grey = 0, i = 0; i < 40 * 20; i++)
            grey += text_px[0][i * 4] != 0 && text_px[0][i * 4] != 0xFF;
        CHECK(grey > 0, "slots: the mono theme's UI text not smoothed");

        gui_style_font(st2, GUI_FONT_MONO, GUI_SIZE_STEP(0));    /* a mono style under Classic: the same labels */
        gui_set_style(panel, st2);
        gui_style_unref(st2);
        CHECK(label_w(l1) == wmono && label_w(l2) == wmono && label_w(l3) == wsans,
              "Classic, a mono style: labels %d %d (want %d), outside %d (want %d)", label_w(l1), label_w(l2), wmono,
              label_w(l3), wsans);
        text_mono = 0;
        gui_close(t);
        theme_face(face_was);
        CHECK(theme_is_base(), "after the slots: not the theme's");
    }

    /* (S2) edges: padding, borders, margins measured, placed, hit, damaged and drawn */
    {
        struct gui_window *e = gui_window("edges", 420, 400, 0);
        struct gui_widget *col, *a, *mb, *mc, *lab, *fn, *fp, *fplain, *sk, *form, *fl, *gnd, *tb, *ob, *k, *l1, *l2;
        struct gui_style *st3, *sh;
        const struct gfx_rect *o;
        struct gfx_rect bounds;
        unsigned field = gui_theme_base()->colour[GLOS_ROLE_FIELD], line = gui_theme_base()->colour[GLOS_ROLE_LINE];
        int pw, ph, qw, qh, fh = gui_font->height, tw = gui_text_w(gui_font, "Padded"), y;

        col = gui_vbox(e->root, 2, 3);          /* a child with margins in a box */
        a = gui_canvas(col, 40, 20, NULL, NULL);
        mb = gui_canvas(col, 40, 20, NULL, NULL);
        mc = gui_canvas(col, 40, 20, NULL, NULL);
        st3 = gui_own_style(mb);
        CHECK(gui_style_margin(st3, 4, 5, 6, 7) == 0 && gui_style_margin(st3, -1, 0, 0, 0) == -1
              && gui_style_margin(st3, 0, 256, 0, 0) == -1 && gui_style_padding(st3, 0, 0, 300, 0) == -1,
              "margins: a size refused or a bad one taken");
        lab = gui_label(e->root, "Padded");     /* a label with padding and a line */
        st3 = gui_own_style(lab);
        CHECK(gui_style_padding(st3, 3, 4, 5, 6) == 0 && gui_style_border(st3, GUI_BORDER_LINE) == 0
              && gui_style_border(st3, GUI_BORDER_RAISED + 1) == -1 && gui_style_border(st3, -1) == -1,
              "border: a kind refused or a bad one taken");
        gui_style_colour(st3, GLOS_ROLE_LINE, 0xFF0000);
        row = gui_hbox(e->root, 4, 0);          /* fields: no border, the theme's padded, plain; sunken */
        fn = gui_field(row, 6);
        gui_style_border(gui_own_style(fn), GUI_BORDER_NONE);
        fp = gui_field(row, 6);
        gui_style_padding(gui_own_style(fp), 4, 4, 4, 4);
        fplain = gui_field(row, 6);
        sk = gui_field(row, 6);
        gui_style_border(gui_own_style(sk), GUI_BORDER_SUNKEN);
        form = gui_form(e->root);               /* a form's label with margins */
        gui_row(form, "Name", &fl);
        gui_style_margin(gui_own_style(fl), 2, 3, 4, 5);
        gnd = gui_new(e->root, &ground_class, sizeof *gnd);     /* transparency over a parent's ground */
        tb = gui_button(gnd, "Glass", NULL, 0);
        st3 = gui_own_style(tb);
        gui_style_colour(st3, GLOS_ROLE_FACE, 0xABCDEF);
        CHECK(gui_style_transparent(st3, 1) == 0, "transparent refused");
        ob = gui_button(gnd, "Solid", NULL, 0);
        gui_style_colour(gui_own_style(ob), GLOS_ROLE_FACE, 0xABCDEF);
        k = gui_canvas(gnd, 20, 20, mark_draw, NULL);
        row = gui_hbox(e->root, 4, 0);          /* a shared style's padding changed */
        sh = gui_style_new();
        gui_style_padding(sh, 2, 2, 2, 2);
        l1 = gui_label(row, "One");
        l2 = gui_label(row, "Two");
        gui_set_style(l1, sh);
        gui_set_style(l2, sh);
        gui_style_unref(sh);
        gui_show(e, 1);
        redraw_all(e);

        gui_measure(col, &pw, &ph);             /* margins: round mb, in the box's gap and pad */
        CHECK(pw == 40 + 4 + 6 + 2 * 3 && ph == 3 * 20 + 5 + 7 + 2 * 2 + 2 * 3, "margins measured %dx%d, want %dx%d",
              pw, ph, 56, 82);
        CHECK(mb->r.x == col->r.x + 3 + 4 && mb->r.w == col->r.w - 2 * 3 - 4 - 6 && mb->r.y == a->r.y + 20 + 2 + 5
              && mb->r.h == 20 && mc->r.y == mb->r.y + 20 + 7 + 2 && a->r.x == col->r.x + 3,
              "margins placed: a %d,%d mb %d,%d %dx%d mc %d (box %d,%d %d)", a->r.x, a->r.y, mb->r.x, mb->r.y, mb->r.w,
              mb->r.h, mc->r.y, col->r.x, col->r.y, col->r.w);
        CHECK(gui_hit(e->root, mb->r.x - 2, mb->r.y + 5) == col && gui_hit(e->root, mb->r.x + 2, mb->r.y + 5) == mb,
              "margins: a press in them not the box's");

        gui_measure(lab, &pw, &ph);             /* padding and a line, added; w->r inside them */
        CHECK(pw == tw + 3 + 5 + 2 && ph == fh + 4 + 6 + 2, "padded label measured %dx%d, want %dx%d", pw, ph,
              tw + 10, fh + 12);
        o = &lab->ext->outer;
        CHECK(lab->ext->edged && lab->r.x == o->x + 1 + 3 && lab->r.y == o->y + 1 + 4 && lab->r.w == o->w - 10
              && lab->r.h == o->h - 12, "padded label placed %d,%d %dx%d in %d,%d %dx%d", lab->r.x, lab->r.y,
              lab->r.w, lab->r.h, o->x, o->y, o->w, o->h);
        CHECK(gui_hit(e->root, o->x + 2, o->y + 2) == lab && gui_hit(e->root, o->x + o->w - 1, o->y + o->h - 1) == lab,
              "padded label: a press in its padding or border not its");
        gfx_region_set(&e->dirty, NULL);
        gui_damage(lab);
        gfx_region_bounds(&e->dirty, &bounds);
        CHECK(bounds.x == o->x && bounds.y == o->y && bounds.w == o->w && bounds.h == o->h,
              "padded label damaged %d,%d %dx%d, not its whole", bounds.x, bounds.y, bounds.w, bounds.h);
        gfx_region_set(&e->dirty, NULL);
        CHECK(px_at(e, o->x, o->y + o->h / 2) == 0xFF0000 && px_at(e, o->x + o->w - 1, o->y + 1) == 0xFF0000,
              "the line: %06X, not the style's", px_at(e, o->x, o->y + o->h / 2));

        gui_measure(fn, &pw, &ph);              /* fields: no border is the same size, its frame its ground */
        gui_measure(fplain, &qw, &qh);
        CHECK(pw == qw && ph == qh && fn->r.w == fplain->r.w, "no border: %dx%d, the plain field %dx%d", pw, ph, qw,
              qh);
        y = fn->r.y + fn->r.h / 2;
        CHECK(px_at(e, fn->r.x, y) == field && px_at(e, fplain->r.x, y) == line,
              "no border: its edge %06X (want the field's %06X), the plain one's %06X", px_at(e, fn->r.x, y), field,
              px_at(e, fplain->r.x, y));
        o = &fp->ext->outer;                    /* the theme's frame over its padding, at its edge */
        CHECK(px_at(e, o->x, o->y + o->h / 2) == line && px_at(e, o->x + 2, o->y + o->h / 2) == field
              && px_at(e, o->x + o->w - 1, o->y + 2) == line && fp->r.x == o->x + 4,
              "padded field: edge %06X, padding %06X", px_at(e, o->x, o->y + o->h / 2), px_at(e, o->x + 2, o->y + 2));
        gui_measure(sk, &pw, &ph);
        o = &sk->ext->outer;
        CHECK(pw == qw + 4 && ph == qh + 4 && px_at(e, o->x + 3, o->y) == gui_theme_base()->colour[GLOS_ROLE_SHADE]
              && px_at(e, o->x + 3, o->y + 1) == line && px_at(e, o->x + 3, o->y + 2) == field,
              "sunken: %dx%d, its top %06X %06X %06X", pw, ph, px_at(e, o->x + 3, o->y), px_at(e, o->x + 3, o->y + 1),
              px_at(e, o->x + 3, o->y + 2));

        {                                       /* a form's label: its margins round it, the row as tall */
            struct gui_window *t2 = gui_window("form", 300, 100, 0);
            struct gui_widget *f2 = gui_form(t2->root), *fl2;
            int fw2, fh2;
            gui_row(f2, "Name", &fl2);
            gui_show(t2, 1);
            redraw_all(t2);
            gui_measure(form, &pw, &ph);
            gui_measure(f2, &fw2, &fh2);
            CHECK(pw == fw2 + 6 && ph == fh2 + 8 && fl->r.x == form->r.x + 2 && fl->r.y == form->r.y + 3,
                  "form margins: %dx%d (plain %dx%d), label at %d,%d in %d,%d", pw, ph, fw2, fh2, fl->r.x, fl->r.y,
                  form->r.x, form->r.y);
            gui_close(t2);
        }

        y = tb->r.y + tb->r.h / 2;              /* transparency: the parent's ground under Glass, Solid's own face */
        CHECK(px_at(e, tb->r.x + 4, y) == 0x123456 && px_at(e, ob->r.x + 4, y) == 0xABCDEF,
              "transparent: Glass %06X (want the ground's), Solid %06X", px_at(e, tb->r.x + 4, y),
              px_at(e, ob->r.x + 4, y));
        gfx_clip(&e->back, NULL);               /* (the back buffer scribbled on under Glass: drawn again, the
                                                   parent's ground first) */
        gfx_fill(&e->back, tb->r.x, tb->r.y, tb->r.w, tb->r.h, 0x00FF00);
        norder = 0, order[0] = 0;
        gui_damage(tb);
        gui_step(0);
        CHECK(!strcmp(order, "P") && px_at(e, tb->r.x + 4, y) == 0x123456,
              "transparent drawn again: order \"%s\" (want \"P\"), under it %06X", order, px_at(e, tb->r.x + 4, y));
        norder = 0, order[0] = 0;
        gui_damage(k);                          /* (a piece holding only the canvas: its parent, then it) */
        gui_step(0);
        CHECK(!strcmp(order, "PK"), "the canvas's piece: order \"%s\", want \"PK\"", order);
        gui_style_transparent(gui_own_style(tb), 0);  /* (filled again: drawn again by the sweep) */
        gui_step(0);
        CHECK(px_at(e, tb->r.x + 4, y) == 0xABCDEF, "opaque again: %06X", px_at(e, tb->r.x + 4, y));

        o = &l1->ext->outer;                    /* a shared style's padding changed: both laid out again */
        CHECK(l1->r.x == o->x + 2 && l2->r.x == l2->ext->outer.x + 2, "shared padding: %d in %d", l1->r.x, o->x);
        gui_style_padding(sh, 5, 5, 5, 5);
        gui_step(0);
        CHECK(l1->r.x == l1->ext->outer.x + 5 && l2->r.x == l2->ext->outer.x + 5 && l1->ext->outer.w == l1->r.w + 10,
              "shared padding changed: %d in %d, %d in %d", l1->r.x, l1->ext->outer.x, l2->r.x, l2->ext->outer.x);
        gui_set_style(l2, NULL);                /* (none: its whole again) */
        gui_step(0);
        CHECK(!l2->ext->edged && gui_hit(e->root, l2->r.x, l2->r.y) == l2, "unstyled again: still edged");
        CHECK(theme_is_base(), "after the edges: not the theme's");
        gui_close(e);
    }

    gui_close(win);
    gui_close(plain);
    CHECK(gui_style_live == 0 && gui_scope_depth() == 0, "at the end: live %u, depth %d", gui_style_live,
          gui_scope_depth());
    printf("style_test: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
