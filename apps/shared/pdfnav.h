/* Ways about a PDF, for the PDF Viewer (phase F; docs/v1/apps/pdf-viewer.md): its outline ("bookmarks": a tree of
   titles, each leading to a page) and the destinations those and links name. On apps/shared/pdf.c. */
#ifndef PDFNAV_H
#define PDFNAV_H

#include "pdf.h"

struct pdf_mark {
    char *title;                        /* UTF-8 */
    int depth;                          /* 0: one of the outline's top entries; an entry is before those under it */
    int open;                           /* the file would have those under it shown from the start */
    long page;                          /* from 0; -1: it leads nowhere in this file (to another file, to the web) */
};

/* The file's outline, in its order: malloc'd (pdf_marks_free), *count entries (0: it has none). PDF_OK or
   PDF_E_MEMORY. At most 4000 entries, 16 deep. */
int pdf_outline(struct pdf *d, struct pdf_mark **marks, unsigned *count);
void pdf_marks_free(struct pdf_mark *m, unsigned count);

/* The page a destination leads to: written out (an array that begins with a page), or the name of one in the
   file's lists of them (the catalog's Dests, or its tree of names). -1: none. */
long pdf_dest_page(struct pdf *d, struct pdf_obj *dest);

/* (2026-12-11) A page's links (its annotations of the kind Link): each a rectangle on the page as shown at one pixel
   to the point (pdf_page_matrix: as pdf_letter's), and where it leads: a page of this file's (a destination, a
   GoTo, or a named NextPage, PrevPage, FirstPage or LastPage), or an address elsewhere (a URI action). One that
   leads nowhere the reader can go (another file, a program, JavaScript) is left out. */
struct pdf_link {
    float x0, y0, x1, y1;               /* x0 <= x1, y0 <= y1 */
    long page;                          /* from 0; -1: elsewhere (uri) */
    char *uri;                          /* the address (malloc'd), or NULL */
};
/* Page n's: malloc'd (pdf_links_free), *count of them, in the page's order; at most 500. PDF_OK, PDF_E_MEMORY, or
   PDF_E_DAMAGED: no such page. */
int pdf_links(struct pdf *d, unsigned n, struct pdf_link **links, unsigned *count);
void pdf_links_free(struct pdf_link *l, unsigned count);

#endif
