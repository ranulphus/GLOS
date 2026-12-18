/* Resource files' properties in a property grid (toolkit 2, step C9; the parity plan's P1 and S6): gui_props_fill and
 * gui_props_apply, the form designer's and the property grid's one description (res.c's classes). A file of its own
 * (the parity plan's S6), so that a program with resources and no property grid links neither this nor the grid. A
 * grid filled shows the widget's style too: gui_props_fill puts the style properties to use (gui_res_styles). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "guiint.h"

/* A widget's properties in a property grid (props.c): the form designer's and the property grid's one
   description. Filled under groups, the class's own, the common ones and (S6) its style's, then its colours by role
   (a group shown closed: 32 of them); the app hands each GUI_ON_CHANGE of the grid to gui_props_apply, which sets the
   widget's property to the grid's value, or refuses it (gui_prop_refuse: the value given back, marked with why). A
   widget of a class no resource file describes (a list, a calendar, a terminal ...) has the common ones and the
   style's (the parity plan's P1: Controls shows every widget's; it had none). A choice (S6: a border, a bevel ...) is
   stepped through its items; colours, fonts and pictures are their text (a role's name or #RRGGBB, "Bold +1", a
   picture's name), checked as they are set. */
static int pk_to_grid(const struct gui_wprop *p)
{
    return p->kind == GUI_PK_BOOL ? GUI_PROP_BOOL : p->kind == GUI_PK_NUMBER || p->kind == GUI_PK_COMMAND
           ? GUI_PROP_NUMBER : p->kind == GUI_PK_CHOICE && p->items ? GUI_PROP_CHOICE : GUI_PROP_TEXT;
}

static void grid_value(const struct gui_wprop *p, const char *v, struct gui_prop *q)
{
    int k;
    memset(q, 0, sizeof *q);
    q->kind = pk_to_grid(p);
    q->text = v;
    q->value = q->kind == GUI_PROP_BOOL ? !strcmp(v, "true") : atoi(v);
    if (q->kind == GUI_PROP_CHOICE)
        for (q->items = p->items, q->value = 0, k = 0; p->items[k]; k++)
            if (!strcmp(p->items[k], v))
                q->value = k;
    q->min = -100000, q->max = 100000;
}

void gui_props_fill(struct gui_widget *grid, struct gui_widget *w)
{
    const struct gui_wclass *c = gui_wclass_of(w);
    int i, own = c ? c->nprops : 0, plain;
    char v[512];
    gui_res_styles();                           /* (S6: a grid shows the widget's style too) */
    plain = gui_wprop_plain(c);
    for (i = 0; i < gui_wprop_count(c); i++) {
        const struct gui_wprop *p = gui_wprop_at(c, i);
        struct gui_prop q;
        if (i == 0 && own)                      /* (a class with none of its own: no empty group) */
            gui_prop_group(grid, c->name);
        if (i == own)
            gui_prop_group(grid, "Common");
        if (i == plain)
            gui_prop_group(grid, "Style");
        if (i == plain + GUI_SP_COLOUR) {
            gui_prop_group(grid, "Colours");
            gui_prop_fold(grid);
        }
        p->get(w, v, sizeof v);
        grid_value(p, v, &q);
        gui_prop_add(grid, p->name, NULL, &q);
    }
}

int gui_props_apply(struct gui_widget *grid, struct gui_widget *w)    /* (on the grid's GUI_ON_CHANGE) */
{
    const struct gui_wclass *c = gui_wclass_of(w);
    int id = gui_prop_changed(grid), r, n = 0;
    const struct gui_wprop *p = gui_wprop_at(c, id);   /* (c NULL: the common ones) */
    const struct gui_prop *q = gui_prop_get(grid, id);
    char v[512];
    if (!p || !q)
        return -1;
    if (q->kind == GUI_PROP_TEXT) {
        r = gui_wprop_set(w, p->name, q->text ? q->text : "");
    } else if (q->kind == GUI_PROP_CHOICE) {
        while (p->items && p->items[n])
            n++;
        r = q->value >= 0 && q->value < n ? gui_wprop_set(w, p->name, p->items[q->value]) : -1;
    } else {
        snprintf(v, sizeof v, q->kind == GUI_PROP_BOOL ? (q->value ? "true" : "false") : "%d", q->value);
        r = gui_wprop_set(w, p->name, v);
    }
    if (r != 0) {                               /* (S6) refused: the grid gives the value back, marked */
        gui_prop_refuse(grid, gui_res_reason[0] ? gui_res_reason : "Not taken");
        return -1;
    }
    for (id = 0; id < gui_wprop_count(c); id++) {      /* (S6) each value as the widget has it now: "#ff8000" is
                                                   #FF8000, and a Style shared brings its font and colours */
        const struct gui_prop *was = gui_prop_get(grid, id);
        struct gui_prop now;
        p = gui_wprop_at(c, id);
        if (!was || p->get(w, v, sizeof v) < 0)
            continue;
        grid_value(p, v, &now);
        if (was->kind != now.kind || (now.kind == GUI_PROP_TEXT ? strcmp(was->text ? was->text : "", v)
                                                                 : was->value != now.value))
            gui_prop_set(grid, id, &now);
    }
    return 0;
}
