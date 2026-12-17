/* mdi_test.c - the toolkit's MDI (make host-test; docs/v1/toolkit-parity-plan.md 5, step M2), at the depth its
 * argument says. A child's frame is the window manager's: two children (one active, with an icon; one not) drawn into
 * their parent, and two windows framed alike by the window manager itself (kernel/wm/wm.c, linked here: the same
 * frame.c), the same pixels in every theme. Then what core.c asks the area for a child: its origin on the screen, its
 * pixels shown where its client area is, its focus (the parent's keyboard given to it), its title; the states
 * (maximised with no menu bar keeping its title bar, minimised along the foot, restored); arranging (cascade, tiles
 * that fill the area); the keys: Ctrl+F6 and Ctrl+Tab to the next child, tabs taking Ctrl+Tab only while the keyboard
 * is in them (the window's first tabs no longer), Tab within a child, a child with nothing to take it leaving Tab to
 * its parent; Ctrl+F4 asking a child's on_close; Close All stopped by a child that stays; the places saved and loaded
 * back; a child closed, another active; the last gone (GUI_ON_CLOSE); gui_window_of(0) no child's. M3 and M6: the
 * parent's title joined in GLOS's apps' order (gui_mdi_style), the window taking documents (gui_on_open), a child
 * maximised before its window was shown filling the area, a history list pointed at another history. M4: the
 * parent's title kept its own (GUI_MDI_OWN_TITLE). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "../../sdk/gui/guiint.h"
#include "wm.h"

void glosshim_unit(int bpp);

static int fails, selects, closes, asked;
static int stay;                                /* the stubborn child's on_close keeps it */

#define CHECK(c, ...) do { if (!(c)) { printf("mdi_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static void *h_alloc(u32 n, int kind) { (void)kind; return calloc(1, n ? n : 1); }
static void h_free(void *p, u32 n, int kind) { (void)n, (void)kind; free(p); }
static const struct gfx_dev *h_dev(const void *p) { (void)p; return NULL; }
static const struct wm_host host = { h_alloc, h_free, h_dev, NULL };

static void area_on(struct gui_widget *w, int what)
{
    (void)w;
    selects += what == GUI_ON_SELECT;
    closes += what == GUI_ON_CLOSE;
}

static void opened(const char *path, const char *verb) { (void)path, (void)verb; }

static void stubborn(struct gui_window *w)      /* (an on_close that asks: stays while `stay`) */
{
    asked++;
    if (!stay)
        gui_close(w);
}

static void theme(const char *name)             /* (as core.c reads a theme at GLOS_EV_THEME) */
{
    glos_setting_set("desktop", "theme", name, NULL, NULL, 0);
    glos_theme(&gui_theme);
    gui_fonts_apply();
    gui_style_rebase();
}

static void draw(struct gui_window *w)
{
    struct gfx_rect all = { 0, 0, w->w, w->h };
    gui_relayout(w);
    gui_damage_rect(w, &all);
    gui_step(0);
}

static struct gui_ev key(unsigned k, unsigned mods)
{
    struct gui_ev e;
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_KEY, e.key = k, e.mods = mods;
    return e;
}

static int send_key(struct gui_widget *area, unsigned k, unsigned mods)     /* as the parent's focus has it */
{
    struct gui_ev e = key(k, mods);
    return gui_event_to(area, &e);
}

int main(int argc, char **argv)
{
    static const char *const themes[] = { "classic", "terminal", "synthwave", "ninety-eight" };
    char *args[] = { "C:\\GLOS\\MDITEST.EXE", NULL };
    int bpp = argc > 1 ? atoi(argv[1]) : 16, t, i, n, x, y, ox, oy, cx, cy;
    struct gui_window *win, *a, *b, *c, *wins[3];
    struct gui_widget *area, *tabs, *in_tabs, *outside, *f;
    struct gfx_fmt fmt;
    char line[512], again[512];
    unsigned icon[GUI_ICON_W * GUI_ICON_W];
    const unsigned char *ic;

    glosshim_unit(bpp);
    if (gui_init(1, args) != 0)
        return printf("mdi_test: no gui_init\n"), 1;
    CHECK(gui_window_of(0) == NULL, "gui_window_of(0): a window");

    win = gui_window_at("parent", 20, 20, 460, 300, 0);
    area = gui_mdi(win->root);
    gui_grow(area, 1);
    gui_on(area, area_on, 0);
    CHECK(area && gui_mdi(win->root) == NULL, "a second area in the window");
    a = gui_mdi_child(area, "Alpha", 140, 70);
    gui_window_icon(a, "file-text");
    f = gui_field(a->root, 10);
    b = gui_mdi_child(area, "Beta", 120, 60);
    gui_label(b->root, "nothing to take the keyboard");
    CHECK(gui_mdi(a->root) == NULL, "an area in a child");
    CHECK(a->flags & GUI_W_CHILD && a->id == 0 && a->mdi, "a child: flags %x id %u", a->flags, a->id);
    gui_show(win, 1);
    gui_show(b, 1);
    gui_show(a, 1);
    CHECK(gui_mdi_active(area) == a, "the last shown not active");
    CHECK(win->focus == area && a->active && !b->active, "the keyboard: %p, %d %d", (void *)win->focus, a->active,
          b->active);
    CHECK(gui_mdi_count(area) == 2 && gui_mdi_at(area, 0) == a && gui_mdi_at(area, 1) == b, "the children's order");
    CHECK(gui_mdi_load(area, "mdi1 0 0;10 10 140 70 n 1;240 40 120 60 n 0") == 0, "load");
    gui_step(0);

    /* the frames, against the window manager's own, in every theme */
    fmt = win->back.fmt;
    ic = gui_icon("file-text", 0);
    CHECK(ic != NULL, "no icon file-text (ICONS.DAT beside the program)");
    for (i = 0; ic && i < GUI_ICON_W * GUI_ICON_W; i++)
        icon[i] = ic[i] ? 0xFF000000u | (unsigned)gfx_palette[ic[i]][0] << 16 | (unsigned)gfx_palette[ic[i]][1] << 8
                              | gfx_palette[ic[i]][2]
                        : 0;
    for (t = 0; t < 4; t++) {
        struct wm m;
        struct gfx_surface scr;
        struct theme_look tl;
        struct wm_window *wa, *wb;
        unsigned pitch = 640u * (fmt.bpp / 8u);
        int bad = 0, k;
        theme(themes[t]);
        draw(win);
        wm_init(&m, &host, 640, 480, &fmt);
        theme_look(theme_find(themes[t]), &tl);
        wm_theme(&m, &tl);
        wa = wm_create(&m, 100 + 10, 100 + 10, 140, 70, "Alpha", WF_FRAME, NULL);
        wb = wm_create(&m, 100 + 240, 100 + 40, 120, 60, "Beta", WF_FRAME, NULL);
        wa->has_icon = 1;
        memcpy(wa->icon, icon, sizeof icon);
        wm_show(&m, wb, 1);
        wm_show(&m, wa, 1);
        wm_set_focus(&m, wa);
        gfx_init(&scr, calloc(pitch, 480), 640, 480, pitch, &fmt);
        wm_compose(&m, &scr);
        for (k = 0; k < 2; k++) {               /* each frame less its client area, pixel by pixel */
            struct wm_window *v = k ? wb : wa;
            struct gfx_rect cl;
            wm_client(&m, v, &cl);
            for (y = v->frame.y; y < v->frame.y + v->frame.h; y++)
                for (x = v->frame.x; x < v->frame.x + v->frame.w; x++) {
                    if (x >= cl.x && y >= cl.y && x < cl.x + cl.w && y < cl.y + cl.h)
                        continue;
                    if (gfx_get(&scr, x, y) != gfx_get(&win->back, area->r.x + x - 100, area->r.y + y - 100)
                        && bad++ < 3)
                        printf("mdi_test: %s %d bits, %s's frame at %d,%d: %06X, the window manager's %06X\n",
                               themes[t], bpp, k ? "Beta" : "Alpha", x - v->frame.x, y - v->frame.y,
                               gfx_rgb(&fmt, gfx_get(&win->back, area->r.x + x - 100, area->r.y + y - 100)),
                               gfx_rgb(&fmt, gfx_get(&scr, x, y)));
                }
            if (k == 0) {                       /* and the child's pixels where its client area is */
                CHECK(a->w == cl.w && a->h == cl.h, "%s: Alpha %dx%d, its client area %dx%d", themes[t], a->w, a->h,
                      cl.w, cl.h);
                CHECK(gfx_get(&win->back, area->r.x + cl.x - 100 + f->r.x + 1, area->r.y + cl.y - 100 + f->r.y + 1)
                          == gfx_get(&a->back, f->r.x + 1, f->r.y + 1),
                      "%s: Alpha's field not where its client area is", themes[t]);
                if (gui_origin(win, &ox, &oy) == 0 && gui_origin(a, &cx, &cy) == 0)
                    CHECK(cx == ox + area->r.x + cl.x - 100 && cy == oy + area->r.y + cl.y - 100,
                          "%s: Alpha's origin %d,%d, want %d,%d", themes[t], cx, cy, ox + area->r.x + cl.x - 100,
                          oy + area->r.y + cl.y - 100);
                else
                    CHECK(0, "%s: no origin", themes[t]);
            }
        }
        CHECK(!bad, "%s at %d bits: %d pixels of the frames differ from the window manager's", themes[t], bpp, bad);
        free(scr.pix);
        wm_destroy(&m, wa);
        wm_destroy(&m, wb);
    }
    theme("classic");
    draw(win);

    /* the title: the frame's; the parent's own (no maximised child) */
    gui_title(a, "Alpha 2");
    CHECK(!strcmp(a->gw.title, "Alpha 2"), "title %s", a->gw.title);

    /* the parent's title joined to its maximised child's: Windows' order, and (M3's gui_mdi_style) GLOS's apps' own;
       the parent's alone again as the child is restored. And (M6's gui_on_open) the parent, the app's first window,
       takes documents (GLOS_PROP_WIN_OPENS) */
    gui_mdi_state(a, GLOS_WS_MAX);
    glos_get_text(win->id, GLOS_PROP_WIN_TITLE, line, sizeof line);
    CHECK(!strcmp(line, "parent - [Alpha 2]"), "joined title %s", line);
    gui_mdi_style(area, GUI_MDI_DOC_TITLE);
    glos_get_text(win->id, GLOS_PROP_WIN_TITLE, line, sizeof line);
    CHECK(!strcmp(line, "Alpha 2 - parent"), "joined title (GUI_MDI_DOC_TITLE) %s", line);
    gui_title(a, "Alpha 3");
    glos_get_text(win->id, GLOS_PROP_WIN_TITLE, line, sizeof line);
    CHECK(!strcmp(line, "Alpha 3 - parent"), "joined title, the child renamed: %s", line);
    gui_mdi_style(area, GUI_MDI_OWN_TITLE);     /* (M4: the PDF Viewer's) */
    glos_get_text(win->id, GLOS_PROP_WIN_TITLE, line, sizeof line);
    CHECK(!strcmp(line, "parent"), "the parent's own title, a child maximised (GUI_MDI_OWN_TITLE): %s", line);
    gui_title(a, "Alpha 4");
    glos_get_text(win->id, GLOS_PROP_WIN_TITLE, line, sizeof line);
    CHECK(!strcmp(line, "parent"), "the parent's own title, the child renamed: %s", line);
    gui_mdi_style(area, GUI_MDI_DOC_TITLE);
    glos_get_text(win->id, GLOS_PROP_WIN_TITLE, line, sizeof line);
    CHECK(!strcmp(line, "Alpha 4 - parent"), "joined again without GUI_MDI_OWN_TITLE: %s", line);
    gui_mdi_state(a, GLOS_WS_NORMAL);
    glos_get_text(win->id, GLOS_PROP_WIN_TITLE, line, sizeof line);
    CHECK(!strcmp(line, "parent"), "the parent's title, the child restored: %s", line);
    gui_mdi_style(area, 0);
    gui_title(a, "Alpha 2");
    x = -1;
    CHECK(glos_get(win->id, GLOS_PROP_WIN_OPENS, &x) == 0 && x == 0, "OPENS before gui_on_open: %d", x);
    gui_on_open(opened);
    CHECK(glos_get(win->id, GLOS_PROP_WIN_OPENS, &x) == 0 && x == 1, "OPENS after gui_on_open: %d", x);
    gui_on_open(NULL);
    CHECK(glos_get(win->id, GLOS_PROP_WIN_OPENS, &x) == 0 && x == 0, "OPENS after gui_on_open(NULL): %d", x);

    /* states: maximised with no menu bar, its title bar kept; minimised; restored */
    selects = 0;
    CHECK(gui_mdi_state(a, GLOS_WS_MAX) == 0 && gui_mdi_get_state(a) == GLOS_WS_MAX, "maximise");
    CHECK(a->w == area->r.w && a->h < area->r.h && a->h > area->r.h - 40, "maximised (no bar): %dx%d in %dx%d", a->w,
          a->h, area->r.w, area->r.h);
    gui_mdi_activate(b);                        /* (another made active: maximised too) */
    CHECK(gui_mdi_get_state(b) == GLOS_WS_MAX && gui_mdi_get_state(a) == GLOS_WS_NORMAL && selects == 1,
          "the next maximised: %d %d, %d selects", gui_mdi_get_state(b), gui_mdi_get_state(a), selects);
    CHECK(a->w == 140 && a->h == 70, "Alpha back to its size: %dx%d", a->w, a->h);
    CHECK(gui_mdi_state(b, GLOS_WS_MIN) == 0 && gui_mdi_get_state(b) == GLOS_WS_MIN && gui_mdi_active(area) == a,
          "minimised: %d, active %s", gui_mdi_get_state(b), gui_mdi_active(area) ? gui_mdi_active(area)->gw.title : "-");
    CHECK(gui_origin(b, &cx, &cy) == -1, "a minimised child has an origin");
    CHECK(gui_mdi_state(b, GLOS_WS_NORMAL) == 0 && gui_mdi_get_state(b) == GLOS_WS_NORMAL && b->w == 120,
          "restored: %d, %dx%d", gui_mdi_get_state(b), b->w, b->h);
    CHECK(gui_mdi_state(b, 99) == -1 && gui_mdi_state(win, GLOS_WS_MAX) == -1, "a bad state or a window not a child");

    /* arranging: tiles fill the area, side by side and one under another */
    gui_mdi_arrange(area, GUI_MDI_TILE_ACROSS);
    gui_step(0);
    CHECK(a->h == b->h && a->w + b->w + 4 == area->r.w, "across: %dx%d and %dx%d in %d", a->w, a->h, b->w, b->h,
          area->r.w);
    gui_mdi_arrange(area, GUI_MDI_TILE_DOWN);
    CHECK(a->w == b->w && a->w + 2 == area->r.w, "down: %dx%d and %dx%d in %d", a->w, a->h, b->w, b->h, area->r.w);
    gui_mdi_arrange(area, GUI_MDI_CASCADE);
    CHECK(a->w == b->w && a->h == b->h && gui_mdi_active(area) == a, "cascade: %dx%d, %dx%d", a->w, a->h, b->w, b->h);

    /* the places saved and loaded back */
    n = gui_mdi_save(area, line, sizeof line);
    CHECK(n > 0 && !strncmp(line, "mdi1 ", 5), "save: %d %s", n, line);
    gui_mdi_arrange(area, GUI_MDI_TILE_ACROSS);
    CHECK(gui_mdi_load(area, line) == 0, "load");
    gui_mdi_save(area, again, sizeof again);
    CHECK(!strcmp(line, again), "load: %s, saved %s", again, line);
    CHECK(gui_mdi_load(area, "nonsense") == -1 && gui_mdi_save(area, line, 8) == -1, "nonsense loaded, or saved short");

    /* the keys: Ctrl+F6 and Ctrl+Tab between children; a child's tabs; Tab within a child */
    c = gui_mdi_child(area, "Gamma", 160, 90);
    outside = gui_field(c->root, 8);
    tabs = gui_tabs(c->root);
    in_tabs = gui_field(gui_tab(tabs, "One"), 8);
    gui_tab(tabs, "Two");
    gui_show(c, 1);
    gui_step(0);
    CHECK(gui_mdi_active(area) == c && c->focus == outside, "Gamma active, its first field");
    CHECK(send_key(area, 0x40, GLOS_MOD_CTRL) && gui_mdi_active(area) == a, "Ctrl+F6: %s",
          gui_mdi_active(area)->gw.title);
    CHECK(send_key(area, GUI_K_TAB, GLOS_MOD_CTRL | GLOS_MOD_SHIFT) && gui_mdi_active(area) == c, "Ctrl+Shift+Tab");
    CHECK(send_key(area, GUI_K_TAB, GLOS_MOD_CTRL) && gui_mdi_active(area) == a && gui_tabs_get(tabs) == 0,
          "Ctrl+Tab outside the tabs: %s, page %d", gui_mdi_active(area)->gw.title, gui_tabs_get(tabs));
    gui_mdi_activate(c);
    gui_focus(in_tabs);
    CHECK(send_key(area, GUI_K_TAB, GLOS_MOD_CTRL) && gui_mdi_active(area) == c && gui_tabs_get(tabs) == 1,
          "Ctrl+Tab in the tabs: %s, page %d", gui_mdi_active(area)->gw.title, gui_tabs_get(tabs));
    gui_tabs_set(tabs, 0);
    gui_focus(outside);
    CHECK(send_key(area, GUI_K_TAB, 0) && c->focus != outside && gui_mdi_active(area) == c, "Tab within Gamma");

    /* the focus moved inside a child that isn't active (gui_focus, gui_enable's) leaves it so; gui_reveal brings it
       forward, restored */
    gui_mdi_activate(a);
    gui_focus(in_tabs);
    gui_enable(in_tabs, 0);
    CHECK(gui_mdi_active(area) == a && c->focus != in_tabs && !c->active, "Gamma's focus moved: %s active",
          gui_mdi_active(area)->gw.title);
    gui_enable(in_tabs, 1);
    gui_mdi_state(c, GLOS_WS_MIN);
    CHECK(gui_reveal(outside) && gui_mdi_active(area) == c && gui_mdi_get_state(c) == GLOS_WS_NORMAL
              && c->focus == outside && c->active && win->focus == area,
          "revealed: %s active, state %d", gui_mdi_active(area)->gw.title, gui_mdi_get_state(c));
    gui_mdi_activate(b);
    CHECK(!send_key(area, GUI_K_TAB, 0), "Tab in a child with nothing to take it: taken");
    CHECK(!send_key(area, GUI_K_F1, 0), "F1 in a child: taken (it is the parent's)");

    /* Ctrl+F4: the child's on_close; Close All stopped by one that stays */
    a->on_close = stubborn;
    gui_mdi_activate(a);
    stay = 1, asked = 0;
    CHECK(send_key(area, GUI_K_F4, GLOS_MOD_CTRL) && asked == 1 && gui_mdi_count(area) == 3, "Ctrl+F4 asked %d, %d left",
          asked, gui_mdi_count(area));
    for (i = 0; i < 3; i++)
        wins[i] = gui_mdi_at(area, i);
    (void)wins;
    asked = 0;
    CHECK(gui_mdi_close_all(area) == -1 && asked == 1 && gui_mdi_count(area) == 3, "Close All: %d asked, %d left",
          asked, gui_mdi_count(area));
    gui_mdi_activate(c);                        /* (the front first: Gamma closes, then Alpha stays) */
    asked = 0;
    CHECK(gui_mdi_close_all(area) == -1 && asked == 1 && gui_mdi_count(area) == 2 && gui_mdi_active(area) == a,
          "Close All with Gamma in front: %d asked, %d left", asked, gui_mdi_count(area));
    stay = 0, closes = 0, selects = 0;
    CHECK(gui_mdi_close_all(area) == 0 && gui_mdi_count(area) == 0 && closes == 1 && gui_mdi_active(area) == NULL,
          "Close All: %d left, %d GUI_ON_CLOSE", gui_mdi_count(area), closes);
    CHECK(selects >= 1, "no GUI_ON_SELECT as the active one went");
    gui_step(0);

    /* (M3) a child maximised and shown before its window was (Paint's first picture) fills the area once the area has
       a size; a history list pointed at another history, and at none */
    {
        struct gui_window *w2 = gui_window_at("second", 40, 40, 300, 200, 0), *only;
        struct gui_widget *a2, *hl;
        struct gui_undo *u1 = gui_undo_new(0), *u2 = gui_undo_new(0);
        gui_menu(gui_menubar(w2), "&File");
        a2 = gui_mdi(w2->root);
        gui_grow(a2, 1);
        only = gui_mdi_child(a2, "Only", 100, 50);
        gui_mdi_state(only, GLOS_WS_MAX);
        gui_show(only, 1);
        hl = gui_undo_list(w2->root, u1);
        gui_show(w2, 1);
        gui_step(0);
        CHECK(only->w == a2->r.w && only->h == a2->r.h && a2->r.w > 100, "maximised before its window was shown: %dx%d in "
              "%dx%d", only->w, only->h, a2->r.w, a2->r.h);
        gui_undo_list_set(hl, u2);
        CHECK(hl->user == u2 && gui_vlist_ctx(hl) == u2, "the history list not pointed at the other history");
        gui_undo_list_set(hl, NULL);
        CHECK(hl->user == NULL && gui_vlist_ctx(hl) == NULL, "the history list pointed at none");
        gui_undo_free(u2);
        gui_undo_list_set(hl, u1);
        CHECK(hl->user == u1 && gui_vlist_ctx(hl) == u1, "the history list back to the first history");
        gui_close(w2);
        gui_undo_free(u1);
    }
    gui_close(win);
    if (fails)
        printf("mdi_test: %d failed at %d bits\n", fails, bpp);
    else
        printf("mdi_test: ok at %d bits\n", bpp);
    return fails != 0;
}
