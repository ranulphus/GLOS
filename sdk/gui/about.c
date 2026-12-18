/* About, the second form (include/glos/gui.h's gui_about2; docs/v1/toolkit-parity-plan.md 6, step S7): the app's
 * icon, name and version (GLOS's build when it has none), a line or two of what it is, its copyright and licence,
 * the third-party code it uses and the toolkit's own (the scaled fonts' too once the program has made one), OK.
 * Laid out by the text's size, not in pixels: lines wrap at some fifty characters of the UI's font, so the box is as
 * wide at each text size in characters; a box taller than the screen holds has its credits in a scrolling area. A
 * strip across the top in the app's style (a picture, colours, a font) when it gives one. A file of its own: a
 * program that never shows it links none of it. */
#include <stdio.h>

#include "guiint.h"

static const char *const scaled_credit =
    "Liberation fonts 2.1.5, changed (GLOS's Sans, Serif and Mono): the scaled text, SIL Open Font License 1.1";

static void ok(struct gui_widget *w, int what)
{
    (void)what;
    gui_end_modal(w->win, GUI_OK);
}

static void icon_draw(struct gui_widget *w, struct gfx_surface *s)
{
    if (w->user)
        gui_draw_icon(s, w->r.x, w->r.y, w->user, GUI_BIG_W);
}

/* What the program uses, a block a credit: the app's, the toolkit's, the scaled fonts' once one was made. */
static void credits(struct gui_widget *list, const struct gui_about2 *a, int wrap)
{
    int i;
    for (i = 0; a->credits && a->credits[i]; i++)
        gui_wrapped(gui_vbox(list, 0, 0), a->credits[i], wrap);
    for (i = 0; gui_toolkit_credits[i]; i++)
        gui_wrapped(gui_vbox(list, 0, 0), gui_toolkit_credits[i], wrap);
    if (gui_scaled_ops)                         /* (a scaled font made: the Liberation fonts' changed copies) */
        gui_wrapped(gui_vbox(list, 0, 0), scaled_credit, wrap);
}

/* Where lines wrap: some fifty characters of the UI's font (two alphabets), and within the screen. */
static int wrap_width(void)
{
    int w = 2 * gfx_text_width(gui_font, "abcdefghijklmnopqrstuvwxyz", -1), sw = 0, sh = 0;
    gui_screen_size(&sw, &sh);
    if (sw > 0 && w > sw - 64)
        w = sw - 64;
    return w;
}

int gui_about2(struct gui_window *owner, const struct gui_about2 *a)
{
    char title[96], line[96];
    struct gui_window *w;
    struct gui_widget *box, *head, *id, *l, *list, *row, *b;
    const unsigned char *icon;
    int wrap, bw = 0, bh = 0, lw = 0, lh = 0, sw = 0, sh = 0, room;
    if (!a || a->size < sizeof *a || !a->name)
        return -1;
    snprintf(title, sizeof title, GUI_T("About %s"), a->name);
    w = gui_window(title, 0, 0, GUI_W_DIALOG);
    w->owner = owner;
    wrap = wrap_width();
    if (a->banner) {                            /* the strip in the app's style, the body under it */
        head = gui_hbox(w->root, 10, 12);
        gui_set_style(head, a->banner);
        if (a->banner_h > 0)
            gui_size(head, 0, a->banner_h);
        box = gui_vbox(w->root, GUI_GAP, 12);
    } else {
        box = gui_vbox(w->root, GUI_GAP, 12);
        head = gui_hbox(box, 10, 0);
    }
    icon = a->icon ? a->icon : owner && owner->icon[0] ? gui_icon(owner->icon, 1) : NULL;
    if (icon)
        gui_canvas(head, GUI_BIG_W, GUI_BIG_W, icon_draw, NULL)->user = (void *)icon;
    id = gui_vbox(head, 2, 0);
    gui_grow(id, 1);
    l = gui_label(id, a->name);
    gui_label_style(l, gui_bold, GFX_NONE, -1);
    if (a->version) {
        gui_wrapped(id, a->version, wrap);
    } else {                                    /* (an app of GLOS's own: GLOS's build, git's name for it) */
        struct glos_version v;
        memset(&v, 0, sizeof v);
        v.size = sizeof v;
        if (glos_version(&v) == 0 && v.build[0]) {
            snprintf(line, sizeof line, GUI_T("Part of GLOS, build %.16s"), v.build);
            gui_label(id, line);
        } else {
            gui_label(id, GUI_T("Part of GLOS"));
        }
    }
    if (a->description)
        gui_wrapped(box, a->description, wrap);
    if (a->copyright)
        gui_wrapped(box, a->copyright, wrap);
    if (a->licence)
        gui_wrapped(box, a->licence, wrap);
    gui_label(box, GUI_T("It uses:"));
    list = gui_vbox(box, 5, 0);                 /* (a credit a block, its lines together) */
    credits(list, a, wrap);
    gui_screen_size(&sw, &sh);                  /* taller than the screen holds (a 640 by 480 one, a long list): the
                                                   credits in a scrolling area, as tall as leaves room for the rest */
    gui_measure(w->root, &bw, &bh);
    bh += GUI_BTN_H + GUI_GAP;                  /* (OK's row, to come) */
    room = sh - gui_theme.title - 2 * gui_theme.border - gui_theme.bar - 8;
    if (sh > 0 && bh > room) {
        gui_measure(list, &lw, &lh);
        gui_remove(list);
        list = gui_vbox(gui_scroll(box), 5, 0);
        credits(list, a, wrap);
        gui_size(list->parent->parent, 0, lh - (bh - room) > 3 * GUI_ROW_H ? lh - (bh - room) : 3 * GUI_ROW_H);
    }
    row = gui_hbox(box, GUI_GAP, 0);
    gui_space(row, 0, 0);
    (b = gui_button(row, GUI_T("OK"), ok, GUI_OK))->flags |= GUI_DEFAULT | GUI_CANCEL;
    w->focus = b;
    gui_modal(w);
    return 0;
}
