/* The rich-text view's insides (the parity plan's step R3, rich.c's split): sdk/gui/rdoc.c, the document of blocks
 * (struct gui_rdoc) and what of it changed; sdk/gui/rlay.c, the layout model (each block's lines kept, the blocks'
 * tops a running total made again lazily) and a gui_rdoc's blocks laid out; sdk/gui/rich.c, the view (drawing, the
 * mouse and the keys, what a change damages); sdk/gui/rtview.c, a gui_rtext shown in the view (its paragraphs laid
 * out with their formats, told by the document which changed). include/glos/gui.h has the app's side.
 *
 * The layout is per block: each block keeps its own lines and pieces, their places from its top, and its advance
 * (what it adds to the height, its gaps in it). A block's top is the sum of the advances before it, kept for the
 * blocks before `yvalid` and summed on from there when asked. A change marks the blocks it touched; the view lays
 * out those alone (a table's rows together) when it is next placed, and damages what of them looks otherwise, and
 * what is under them on the screen if their height changed. A change of width lays out every block again. */
#ifndef RICHINT_H
#define RICHINT_H

#include "guiint.h"

/* ---- the document (rdoc.c) */
struct rrun {
    char *text;
    int len;
    unsigned style;
    char *link;
    unsigned rgb;                       /* its own colour (gui_rdoc_colour), or GFX_NONE: its style's */
};

struct rblock {
    int kind, depth, number;
    struct rrun *run;
    int nrun, room;
    int table;                          /* (GUI_RB_ROW) the table it is a row of (rows of one table follow on) */
    int parent;                         /* the block that opens and closes round it, or -1 */
    int open;                           /* (GUI_RB_DETAILS) */
    const unsigned *px;                 /* (GUI_RB_IMAGE) its picture, kept, not copied; or NULL: its text */
    int iw, ih;
    int changed;                        /* (R3) changed since the view last laid it out */
};

struct gui_rdoc {
    struct rblock *b;
    int n, room;
    int in;                             /* the block that opens and closes the next blocks are in, or -1 */
    int tables;
    int numbers[8];                     /* the next number at each depth of a numbered list */
    unsigned rgb;                       /* the colour of the text added next (GFX_NONE: its style's) */
    /* (R3) What changed since the view last laid it out (it reads and clears these): */
    int dropped;                        /* blocks taken from its start */
    int lo, hi;                         /* the blocks marked changed lie in [lo, hi) (lo >= hi: none) */
};

void rdoc_mark(struct gui_rdoc *d, int i);      /* block i changed */
void rdoc_mark_held(struct gui_rdoc *d, int i); /* ... and every block it holds (opened or closed) */

/* ---- the layout (rlay.c) */
enum { P_TEXT, P_BULLET, P_NUMBER, P_IMAGE, P_RULE, P_ARROW, P_CELL, P_TAB };  /* (P_CELL: the line between two of a
                                                   row's cells, as tall as the row; P_TAB: a gui_rtext's tab, blank) */

struct rl_piece {
    int run, off, len;                  /* (P_TEXT) a gui_rdoc's: the run's bytes it shows */
    int at;                             /* its first byte's place in the block's text (selection; a gui_rtext's
                                           piece: its bytes) */
    int x, w;
    const void *fmt;                    /* (a gui_rtext's) its format (struct rt_cf; P_IMAGE: the picture's); NULL in
                                           a gui_rdoc */
    unsigned char kind;
};

struct rl_line {
    int y, h;                           /* from its block's top */
    int first, n;                       /* its pieces, its block's */
    int x0, x1;                         /* the block's extent on this line (code's shading, a quote's bar) */
    int mark, mark_x;                   /* a list's mark or a summary's arrow before it (P_), at mark_x */
    int cell_box;                       /* (a table's row) its cells' frames are drawn with its first line */
    int base;                           /* (a gui_rtext's) its baseline, from its top */
    int at;                             /* its first piece's byte in the block's text */
    unsigned look;                      /* what draws it, but `at` (a hash: the finer damage's comparison) */
};

struct rl_block {
    int y, h;                           /* its top (known below the layout's yvalid), and its advance */
    struct rl_line *l;
    struct rl_piece *p;
    int nl, np, lroom, proom;
    int todo;                           /* to lay out again */
    int number;                         /* (a gui_rtext's) its list's number, its mark's (0: none) */
    unsigned key;                       /* (a gui_rtext's) its list as it was laid out (its kind, depth, start) */
};

struct rlay {
    struct rl_block *b;
    int n, room;
    int width;                          /* the view's width it is laid out for (0: every block to lay out) */
    int yvalid;                         /* the tops of b[0 .. yvalid) are known */
    int lo, hi;                         /* the blocks marked todo lie in [lo, hi) */
};

#define RL_MARGIN 6
#define RL_INDENT 20

void rl_free(struct rlay *L);
int rl_resize(struct rlay *L, int n);   /* n blocks, each one added to lay out (0, or -1: no memory) */
void rl_splice(struct rlay *L, int at, int gone, int made);    /* b[at .. at + gone) made `made` blocks: the first
                                           of each kept and marked todo, those added todo; -1 no memory: all todo */
void rl_drop_front(struct rlay *L, int n);
void rl_mark(struct rlay *L, int i);
void rl_moved(struct rlay *L, int i);   /* block i's advance changed: the tops after it known no more */
int rl_top(struct rlay *L, int i);      /* block i's top (i == n: under the last) */
int rl_total(struct rlay *L);
int rl_block_at(struct rlay *L, int y); /* the last block with lines whose top is y or above, or -1 */
int rl_next(const struct rlay *L, int i);       /* the next block with lines after i (n: none) ... */
int rl_prev(const struct rlay *L, int i);       /* ... the one before (-1: none) */
void rl_clear(struct rl_block *b);      /* its lines and pieces gone (their room kept) */
struct rl_line *rl_add_line(struct rl_block *b, int y);        /* (its pieces from here on its) NULL: no memory */
struct rl_piece *rl_add_piece(struct rl_block *b);
unsigned rl_line_look(const struct rl_block *b, int li, unsigned extra);       /* a line's look, its pieces' text
                                           not in it (the caller hashes that in) */

/* ---- the view (rich.c), and a source of blocks other than a gui_rdoc (rtview.c's) */
struct rview;
struct rv_src {
    void (*lay)(struct rview *v, int i);        /* block i laid out (its lines, pieces, advance) */
    void (*draw_line)(struct rview *v, struct gfx_surface *s, int bi, int li, int ox, int y, const struct gfx_rect *in);
    char *(*text)(struct rview *v, int bi, int *len);  /* block bi's text (malloc'd) */
    const struct gfx_font *(*font)(struct rview *v, const struct rl_piece *p);
    int (*bytes)(struct rview *v, int bi, int at, int n, char *out);     /* bytes [at, at + n) of block bi's text */
    void (*drop)(struct rview *v);      /* the view shows it no more */
    int (*number_changed)(struct rview *v, int bi, unsigned was);      /* its list's numbers after it may differ */
};

struct rview {
    struct gui_widget w;
    struct gui_rdoc *doc;
    const struct rv_src *src;           /* (R3) a document of another kind shown (rtview.c's), or NULL */
    void *sdoc;                         /* ... the document (a struct gui_rtext: the app's) */
    struct rlay L;
    int total;                          /* the height of it all */
    struct gui_sb sb;
    int sel_on, dragging;
    int sa_block, sa_at, sb_block, sb_at;       /* the choice: from (block, byte), to */
    int link_b, link_p;                 /* the piece of the link reached by Tab: its block, its index there (-1: none) */
    char *link_text;                    /* the link GUI_ON_ACTIVATE told of */
    int act_block, act_run;             /* (2026-11-23) ... its run (gui_richview_link_place); -1: none */
    int follow;                         /* (the app's: gui_richview_follow) kept at the end as the document grows ... */
    int at_end;                         /* ... while it is scrolled to the end */
    int limit;                          /* (a chat view) the blocks kept at most (0: no limit) */
    int tight;                          /* (gui_richview_tight) paragraphs close under one another: a log's lines */
    struct rtint { int block, a, b; } *tint;    /* (gui_richview_tint) the matches tinted, in the document's order */
    int ntint;
    int nvalid;                         /* (a gui_rtext's) its blocks' list numbers known below this */
    char *buf;                          /* (a gui_rtext's) a scratch buffer for a line's or a paragraph's bytes */
    int buf_room;
};

#define RV(w) ((struct rview *)(w))

void rv_lay_rdoc(struct rview *v, int lo, int hi);     /* (rlay.c) a gui_rdoc's blocks [lo, hi) laid out (a
                                           table's rows all, as hi and lo widen to them: rv_rdoc_unit) */
void rv_rdoc_unit(struct rview *v, int *lo, int *hi);
void rv_changed(struct rview *v);       /* (rich.c) the document changed: laid out again where it did before it is
                                           next drawn, what looks otherwise damaged */
void rv_settle_now(struct gui_widget *w);       /* (tests/dos/rtbench.c's) laid out where it changed, that damaged:
                                           what is done before its window is next drawn */
void rv_reset(struct rview *v);         /* every block laid out again, the choice, the link and the tints gone */
const struct gfx_font *rv_font_of(int kind, unsigned style);  /* a gui_rdoc's run's font */
char *rv_buf(struct rview *v, int n);   /* the scratch buffer, n bytes at least (NULL: no memory) */
unsigned rv_tint_colour(void);          /* a match tinted (gui_richview_tint), not chosen */

#endif
