/* The rich-text view's insides (the parity plan's step R3, rich.c's split): sdk/gui/rdoc.c, the document of blocks
 * (struct gui_rdoc); sdk/gui/rich.c, the view. include/glos/gui.h has the app's side. */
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
};

struct gui_rdoc {
    struct rblock *b;
    int n, room;
    int in;                             /* the block that opens and closes the next blocks are in, or -1 */
    int tables;
    int numbers[8];                     /* the next number at each depth of a numbered list */
    unsigned rgb;                       /* the colour of the text added next (GFX_NONE: its style's) */
};

#endif
