/* reveal_test.c - gui_reveal (make host-test; docs/v1/toolkit-parity-plan.md, "Shared ground", step P1), and the
 * extension record's life. A field on the second page of tabs, in a split's second pane folded away, at the bottom
 * of a scrolling area taller than its room, revealed while the first page shows and another field has the keyboard:
 * the page chosen (the tabs' GUI_ON_SELECT told), the pane unfolded (the split's GUI_ON_CHANGE), the area scrolled
 * to it, the keyboard given it. Then a group revealed gives the first field in it the keyboard; a field the app hid
 * is left hidden (0, the keyboard kept where it was, and no scrolling area scrolled for it); a widget in another
 * page's group, revealed, has its page chosen again. Last, gui_widget's ext: NULL until wanted, made once, the same again, gone with its widget. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "../../sdk/gui/guiint.h"

static int fails, selects, changes;

#define CHECK(c, ...) do { if (!(c)) { printf("reveal_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static void on_tabs(struct gui_widget *w, int what) { (void)w; selects += what == GUI_ON_SELECT; }
static void on_split(struct gui_widget *w, int what) { (void)w; changes += what == GUI_ON_CHANGE; }

static int inside(struct gui_widget *w, struct gui_widget *area)       /* w's rectangle within the area's */
{
    return w->r.y >= area->r.y && w->r.y + w->r.h <= area->r.y + area->r.h && w->r.h > 0;
}

int main(void)
{
    struct gui_window *win = gui_window("reveal", 320, 200, 0);
    struct gui_widget *tabs, *page0, *page1, *split, *scroll, *box, *first, *target = NULL, *group, *g1, *g2, *hid;
    struct gui_ext *e;
    int i, r;

    tabs = gui_tabs(win->root);
    gui_grow(tabs, 1);
    gui_on(tabs, on_tabs, 0);
    page0 = gui_tab(tabs, "One");
    first = gui_field(page0, 10);
    group = gui_group(page0, "Group");                  /* (a label, then two fields: the first field is revealed) */
    gui_label(group, "Not a field");
    g1 = gui_field(group, 10);
    g2 = gui_field(group, 10);
    hid = gui_field(page0, 10);
    gui_visible(hid, 0);
    page1 = gui_tab(tabs, "Two");
    split = gui_split(page1, 1, 60);
    gui_grow(split, 1);
    gui_on(split, on_split, 0);
    gui_label(split, "The first pane");
    box = gui_vbox(split, 0, 0);                        /* the second pane: a scrolling area of thirty fields */
    gui_grow(box, 1);
    scroll = gui_scroll(box);
    for (i = 0; i < 30; i++)
        target = gui_field(scroll, 8);
    scroll = scroll->parent;                            /* (gui_scroll gives the box inside the area) */
    gui_split_fold(split, 2);

    gui_place(win->root, 0, 0, win->w, win->h);         /* (as the window is first drawn) */
    gui_focus(first);
    CHECK(gui_tabs_get(tabs) == 0, "the first page shows at first");
    CHECK(target->flags & GUI_HIDDEN || !gui_visible_in(target), "the target hidden at first");

    selects = changes = 0;
    r = gui_reveal(target);
    CHECK(r == 1, "reveal: %d", r);
    CHECK(gui_tabs_get(tabs) == 1, "reveal: page %d, want 1", gui_tabs_get(tabs));
    CHECK(selects == 1, "reveal: GUI_ON_SELECT told %d times", selects);
    CHECK(gui_split_folded(split) == 0, "reveal: the split still folded (%d)", gui_split_folded(split));
    CHECK(changes == 1, "reveal: GUI_ON_CHANGE told %d times", changes);
    CHECK(gui_visible_in(target), "reveal: the target still hidden");
    CHECK(inside(target, scroll), "reveal: the target at %d+%d, the area %d+%d", target->r.y, target->r.h,
          scroll->r.y, scroll->r.h);
    CHECK(win->focus == target, "reveal: the focus elsewhere");

    selects = changes = 0;
    r = gui_reveal(target);                             /* again: nothing to change, the same answer */
    CHECK(r == 1 && selects == 0 && changes == 0, "again: %d, %d selects, %d changes", r, selects, changes);

    r = gui_reveal(group->parent);                      /* a group (its frame): the first field in it */
    CHECK(r == 1 && gui_tabs_get(tabs) == 0, "group: %d, page %d", r, gui_tabs_get(tabs));
    CHECK(win->focus == g1, "group: the focus not on its first field");

    r = gui_reveal(hid);                                /* the app's own hiding stays */
    CHECK(r == 0, "hidden: %d", r);
    CHECK(win->focus == g1, "hidden: the focus moved");
    CHECK(hid->flags & GUI_HIDDEN, "hidden: shown");
    {                                                   /* ... and nothing is scrolled for it: a field hidden at the
                                                           foot of the scrolling area, revealed from its top */
        struct gui_widget *top = scroll->first->first, *foot = target;
        gui_reveal(top);
        gui_visible(foot, 0);
        r = gui_reveal(foot);
        CHECK(r == 0 && inside(top, scroll), "hidden in the area: %d, the area scrolled", r);
        gui_visible(foot, 1);
    }

    gui_reveal(target);                                 /* back to the second page, then g2 on the first */
    r = gui_reveal(g2);
    CHECK(r == 1 && gui_tabs_get(tabs) == 0 && win->focus == g2, "g2: %d, page %d", r, gui_tabs_get(tabs));
    CHECK(gui_reveal(NULL) == 0, "NULL: not 0");

    CHECK(g2->ext == NULL, "ext: not NULL before it is wanted");
    e = gui_ext_of(g2);
    CHECK(e != NULL && g2->ext == e, "ext: not made");
    CHECK(gui_ext_of(g2) == e, "ext: made again");
    gui_remove(g2);                                     /* (freed with it: valgrind's or ASan's to see) */
    gui_close(win);

    printf("reveal_test: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
