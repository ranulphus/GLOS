/* The guide's file, HELP.DAT (tools/mkhelp.py makes it): its pages and their pictures, and the tour's steps from a
 * page's "## " parts. Help's (apps/help/help.c), apart from the toolkit so that the host's test reads what mkhelp.py
 * writes (tests/host/helpdat_test.c).
 *
 * The file: a line "GLOSHELP 2" ("GLOSHELP 1": pages alone), then its entries, each a line "=== NAME" and then
 *   - a page (NAME.MD): its text, to the next line beginning "=== ";
 *   - a picture (NAME.PNG W H COLOURS BYTES): BYTES bytes, a deflate stream (RFC 1951), and a line's end. Unpacked:
 *     COLOURS colours (red, green, blue: three bytes each), then H rows from the top, each a filter's byte (PNG's: 0
 *     none, 1 the byte before, 2 the byte above, 3 their mean, 4 Paeth's) and W pixels: a byte each, a colour's
 *     number; or, COLOURS 0, three bytes each (red, green, blue). A PNG's pixels without its chunks: mkhelp.py
 *     makes them from help/NAME.PNG. */
#ifndef HELPDAT_H
#define HELPDAT_H

#include <stddef.h>

#define HELPDAT_PAGES 96
#define HELPDAT_PICTURES 64
#define HELPDAT_PIC_MAX 1024                    /* a picture's side, at most */

struct helpdat_page {
    char name[16];                      /* NAME.MD */
    char title[80];                     /* its first line's, less the "# " */
    const char *text;
    int len;
    void *user;                         /* the app's */
};

struct helpdat_pic {
    char name[16];                      /* NAME.PNG, as the pages name it */
    int w, h, colours;
    const unsigned char *data;          /* its packed bytes, in the file */
    unsigned bytes;
    unsigned *px;                       /* unpacked (00RRGGBBh, malloc'd) once asked for */
    int bad;                            /* it couldn't be unpacked: not tried again */
};

struct helpdat {
    struct helpdat_page page[HELPDAT_PAGES];
    int npages;
    struct helpdat_pic pic[HELPDAT_PICTURES];
    int npics;
};

/* The file's entries (dat holds size bytes, kept: the pages and pictures point into it): 0, or -1 when it is not a
   guide (another first line, an entry's line wrong, a picture's bytes beyond the end, no page). */
int helpdat_read(struct helpdat *h, const char *dat, long size);
/* A page by its name's n bytes, "FILES.MD" or "FILES", in either case: its number, or -1. */
int helpdat_page(const struct helpdat *h, const char *name, size_t n);
/* A picture by its name (in either case), unpacked on the first asking and kept: 0 with its pixels and size; -1 when
   there is none, or it is damaged. (gui_markdown's image function, ctx the helpdat.) */
int helpdat_picture(void *ctx, const char *name, const unsigned **px, int *w, int *h);
void helpdat_free(struct helpdat *h);   /* the pictures' pixels */

/* A line of Markdown as the words it shows (a heading's #s, a list's mark, emphasis, a link's address left out; a
   picture, "![words](NAME.PNG)", its words). */
void helpdat_plain(const char *line, size_t n, char *out, size_t room);

/* The tour (Help's /TOUR): a page's "## " parts, a step each: its heading, the place a line of its own names
   ("*At the Start button.*": place 1; the task bar 2, the notification area 3, the clock 4; 0 none), a picture a line
   of its own names ("![What it shows](START.PNG)": its name; "" none), and the rest of its lines' words, a paragraph
   ending at an empty line. The number of steps (at most max). */
#define HELPDAT_PLACES 4
struct helpdat_step {
    char title[64];
    char text[400];
    int place;
    char picture[16];
};
int helpdat_tour(const char *text, int len, struct helpdat_step *steps, int max);

#endif
