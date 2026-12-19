/* viewfocus_test.c - what a window's focused widget has damaged as the window gains or loses the keyboard
 * (gui_damage_focus; make host-test; perf11, 2026-12-19). A picture view (gui_image_view) with its ring: the ring's
 * four edges alone, a line of pixels each, where cv_draw dots it (the picture isn't drawn again for it); without its
 * ring: nothing; scrolled, with bars: the ring inside the bars. A canvas view of the app's own drawing, and any other
 * widget: all of it, as before. Then the picture view drawn whole and again after its ring's edges alone were
 * damaged and redrawn, focused and not: each pixel the same as drawing it whole that way. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "../../sdk/gui/guiint.h"

static int fails;

#define CHECK(c, ...) do { if (!(c)) { printf("viewfocus_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static unsigned area_of(const struct gfx_region *g)
{
    unsigned i, n = 0;
    for (i = 0; i < g->n; i++)
        n += (unsigned)(g->r[i].w * g->r[i].h);
    return n;
}

static void own_draw(struct gui_widget *w, struct gfx_surface *s, const struct gui_viewport *v)
{
    (void)w, (void)v;
    gfx_fill(s, s->clip.x, s->clip.y, s->clip.w, s->clip.h, 0x123456);
}

/* What gui_damage_focus(w) damages in a window with nothing damaged before. */
static void damaged(struct gui_window *win, struct gui_widget *w, struct gfx_rect *bounds, unsigned *area)
{
    gfx_region_set(&win->dirty, NULL);
    gui_damage_focus(w);
    gfx_region_bounds(&win->dirty, bounds);
    *area = area_of(&win->dirty);
    gfx_region_set(&win->dirty, NULL);
}

/* w drawn into s where the window's damage says (its parents' grounds first, as the toolkit draws). */
static void draw_damage(struct gui_window *win, struct gui_widget *w, struct gfx_surface *s)
{
    unsigned i;
    for (i = 0; i < win->dirty.n; i++) {
        struct gfx_rect r = win->dirty.r[i];
        gfx_clip(s, &r);
        w->cls->draw(w, s);
    }
    gfx_clip(s, NULL);
    gfx_region_set(&win->dirty, NULL);
}

int main(void)
{
    static unsigned pic[60 * 40], big[900 * 700], whole_px[320 * 240], part_px[320 * 240];
    struct gui_window *win = gui_window("viewfocus", 320, 240, 0);
    struct gui_widget *view, *own, *label;
    struct gfx_surface whole, part;
    struct gfx_rect b, r;
    unsigned area;
    int i, active;

    for (i = 0; i < 60 * 40; i++)
        pic[i] = (unsigned)(i * 2654435761u) & 0xFFFFFF;
    for (i = 0; i < 900 * 700; i++)
        big[i] = (unsigned)(i * 40503u) & 0xFFFFFF;
    view = gui_image_view(win->root);
    gui_grow(view, 1);
    gui_image_view_set(view, pic, 60, 40, 60);
    own = gui_canvas_view(win->root, 50, 30, own_draw, NULL);
    label = gui_label(win->root, "A label");
    gui_place(win->root, 0, 0, win->w, win->h);
    r = view->r;

    win->focus = view;                          /* the ring: its four edges, inside the view's rectangle by one */
    damaged(win, view, &b, &area);
    CHECK(b.x == r.x + 1 && b.y == r.y + 1 && b.w == r.w - 2 && b.h == r.h - 2,
          "ring's bounds %d,%d %dx%d, want %d,%d %dx%d", b.x, b.y, b.w, b.h, r.x + 1, r.y + 1, r.w - 2, r.h - 2);
    CHECK(area == (unsigned)(2 * (r.w - 2) + 2 * (r.h - 4)), "ring's area %u, want %d", area,
          2 * (r.w - 2) + 2 * (r.h - 4));

    gui_cview_style(view, GUI_CV_CENTRE, 0);    /* no ring: nothing shows the focus */
    damaged(win, view, &b, &area);
    CHECK(area == 0, "no ring: %u pixels damaged", area);

    gui_cview_style(view, GUI_CV_CENTRE | GUI_CV_RING, 0);      /* a larger picture at 100%: bars, the ring inside */
    gui_image_view_set(view, big, 900, 700, 900);
    gui_cview_zoom(view, 100);
    gui_place(win->root, 0, 0, win->w, win->h);
    damaged(win, view, &b, &area);
    CHECK(b.x == r.x + 1 && b.y == r.y + 1 && b.w == r.w - 2 - GUI_SB && b.h == r.h - 2 - GUI_SB,
          "scrolled ring's bounds %d,%d %dx%d", b.x, b.y, b.w, b.h);

    win->focus = own;                           /* the app's canvas: all of it */
    damaged(win, own, &b, &area);
    CHECK(b.x == own->r.x && b.y == own->r.y && b.w == own->r.w && b.h == own->r.h && area == (unsigned)(own->r.w * own->r.h),
          "the app's canvas: %d,%d %dx%d", b.x, b.y, b.w, b.h);
    win->focus = label;
    damaged(win, label, &b, &area);
    CHECK(area == (unsigned)(label->r.w * label->r.h), "a label: %u pixels", area);

    /* The ring's edges redrawn alone over the view drawn the other way: as drawn whole. */
    gfx_init(&whole, whole_px, 320, 240, 320 * 4, &gfx_fmt888);
    gfx_init(&part, part_px, 320, 240, 320 * 4, &gfx_fmt888);
    win->focus = view;
    for (active = 0; active < 2; active++) {
        win->active = !active;                  /* drawn as it was ... */
        gfx_clip(&part, NULL);
        view->cls->draw(view, &part);
        win->active = active;                   /* ... then the focus changed: the edges alone again */
        gfx_region_set(&win->dirty, NULL);
        gui_damage_focus(view);
        draw_damage(win, view, &part);
        gfx_clip(&whole, NULL);
        view->cls->draw(view, &whole);
        CHECK(!memcmp(whole_px, part_px, sizeof whole_px), "%s: the edges redrawn differ from the view drawn whole",
              active ? "focused" : "not focused");
    }
    printf("viewfocus_test: %s\n", fails ? "FAILED" : "a picture view's ring alone damaged");
    return fails != 0;
}
