/* vlist.c's list (the toolkit's own: sdk/gui), shared with owner.c, whose owner-drawn rows (parity plan S5) are
 * drawn and placed by its fields. */
#ifndef VLISTINT_H
#define VLISTINT_H
#include "guiint.h"

struct vlist {
    struct gui_widget w;
    struct gui_model m;
    int cols;
    char **heads;
    int widths[GUI_VCOLS];              /* by the model's column (the last shown has what is left) */
    int order[GUI_VCOLS];               /* the model's column shown at each place, left to right */
    int hpress, hpress_x, hmoving, htarget;     /* a head pressed (its place; -1: none), and moved sideways to */
    int top;                            /* the first row shown */
    int cur;                            /* the current row (-1: none), kept in step with cur_id */
    unsigned long cur_id, anchor_id;
    int anchor;
    unsigned long *chosen;              /* the ids chosen */
    int nchosen, room;
    int multi;
    int sort_col, sort_down;            /* what the header last asked for (sort_col -1: nothing) */
    int drag_col;                       /* the place whose right edge is dragged (-1: none) */
    char typed[32];                     /* letters typed, a second apart at most: the row that begins so */
    unsigned typed_at;
    int view;                           /* GUI_VIEW_: DETAIL, or a grid (ICONS, SMALL, THUMBS) */
    int dpress, dpx, dpy, defer;        /* (toolkit 2, C7) a press on a chosen row: a drag if it moves (dnd.c);
                                           defer: the row to choose at the release if it didn't (-1: none) */
    int drop_at;                        /* a drag over it: where a drop would go (-1: none) */
    int band, bx0, by0, bx1, by1;       /* a grid's rubber band: held, and its corners (the window's
                                           coordinates; by0 moves with the scrolling) */
    struct gui_sb sb;
    struct gui_grid *grid;              /* (parity plan G1) its detail view a grid's (grid.c), or NULL */
    int foot;                           /* (G1) what its rows leave at its foot: a grid's bar across (pixels) */
    void (*sort_hook)(struct gui_widget *w, int col, int down);       /* (gui_list's: it sorts its own rows) */
    void (*drop_hook)(void *ctx);       /* (... and frees them with the widget) */
    int at_end;                         /* (2026-12-15) End or Ctrl+End made the last row the current one, and no
                                           key, press or wheel's turn has come to the list since: as rows come,
                                           gui_vlist_follow_end keeps the last one current */
    int owned;                          /* (parity plan S5) its rows drawn by the app (gui_owner_draw), as it was last
                                           measured: each its own height (OWNED) */
    int rowh;                           /* (S5, owned) every row's height, measured once (0: the toolkit's, or each
                                           row's own: GUI_OWN_VARIABLE) */
    /* (2026-12-20) Finer damage (vlist.c's "what its cells show"): a change to its rows (gui_vlist_changed, a row
       chosen) is compared, before its window is next drawn, with what each cell showed when it was last drawn there,
       and the cells that differ alone are damaged */
    unsigned *seen;                     /* each cell's look as last drawn, by its line on the screen and its place (0:
                                           not known) */
    int seen_lines, seen_places;        /* (its size) */
    unsigned seen_key;                  /* the look of the whole they were drawn in: its place, its columns, its top
                                           row ... (0: none) */
    unsigned seen_bar;                  /* the bar's state as drawn (0: not known) */
};

/* (vlist.c's) a column's place: its x and its width (the last shown has what is left) */
int gui_vl_col(struct gui_widget *w, int p, int *x);

#endif
