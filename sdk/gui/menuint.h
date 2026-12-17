/* menu.c's menus and their items (the toolkit's own: sdk/gui), shared with owner.c, whose owner-drawn items (parity
 * plan S5) are measured, placed and drawn by them. */
#ifndef MENUINT_H
#define MENUINT_H
#include "guiint.h"

struct item {
    char *text;                         /* with "&" */
    int id;
    char *shortcut;
    unsigned key, mods;                 /* the shortcut's */
    int sep, off, checked;
    unsigned mnemonic;
    int bound;                          /* it shows the owner's command of its id (gui_menu_command): the rest is
                                           the command's, looked up when the menu opens */
    int radio;                          /* checked: a dot (one of a group) */
    struct gui_menu *sub;               /* a submenu it opens (gui_menu_sub), or NULL */
    const unsigned char *icon;          /* the command's (GUI_ICON_W), or NULL */
    int oh, ow;                         /* (parity plan S5) its height and its text's width as the app's measure said
                                           when its menu last opened (0: the toolkit's) */
};

struct gui_menu {
    char *title;
    struct item *items;
    int n, room;
    unsigned mnemonic;
    struct gui_widget *to;              /* a widget's own menu (gui_menu_to): the chosen id goes to its function */
    void (*to_fn)(struct gui_widget *w, int id);
    struct gui_owner *own;              /* (parity plan S5) its items drawn by the app (gui_menu_owner_draw), or NULL */
    int sized;                          /* (S5) its items' oh and ow are a measure's */
    int tail;                           /* (parity plan S7) its last items that stay last: those added go before
                                           them (the standard Help menu's line, Send a Report and About) */
};

#define SEP_H 7

static inline int item_h(const struct item *it) { return it->sep ? SEP_H : it->oh ? it->oh : GUI_ROW_H + 2; }

static inline int item_y(struct gui_menu *m, int i)
{
    int y = 2, k;
    for (k = 0; k < i; k++)
        y += item_h(&m->items[k]);
    return y;
}

static inline int indent(const struct gui_menu *m)     /* where the items' text starts: past the ticks, or the icons */
{
    int i;
    for (i = 0; i < m->n; i++)
        if (m->items[i].icon)
            return GUI_ICON_W + 8;
    return 18;
}

#endif
