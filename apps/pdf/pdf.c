/* PDF: the PDF Viewer (GLOS v1, phase F; docs/v1/apps/pdf-viewer.md): its first part. A PDF's pages drawn one
 * at a time by GLOS's own reader and renderer (apps/shared/pdf.c, pdfdraw.c, pdffont.c, psfont.c; the toolkit's
 * TrueType reader, sdk/gui/ttf.c): text in the fonts the file carries (TrueType, Type 1, CFF) or in stand-ins
 * (PDFFONTS.DAT, beside the program: the toolkit reads it), paths, pictures.
 *
 *   the page      in a view that scrolls (the bars, the wheel, the arrows; the left button moves it)
 *   pages         Ctrl+PgDn and Ctrl+PgUp, Ctrl+Home and Ctrl+End, Go to Page... (Ctrl+G)
 *   zoom          Ctrl++ and Ctrl+-, Actual Size (Ctrl+1: a point a pixel), Fit Width (Ctrl+2: as it opens)
 *   text          Find... (Ctrl+F), Find Next (F3) and Find Previous (Shift+F3) through the whole file, what is
 *                 found tinted on its page; Copy Page Text (Ctrl+C)
 *   the outline   a file's own list of its chapters ("bookmarks"), in a pane at the left that a file with one
 *                 opens (View, Outline: F9): an entry chosen shows its page
 *   locked files  most open as they are (they are locked only against printing or copying); one that wants a
 *                 password asks for it
 *
 * The file is read a piece at a time as its objects are wanted, never whole; what was read for a page is let go
 * when the next is drawn. A page is drawn whole into a picture of its own (no larger than three million
 * pixels: the zoom stops there).
 *
 * Several files at once (the toolkit's MDI, docs/v1/toolkit-parity-plan.md 5, step M4): each file is a child window
 * in the MDI area (struct pdoc: its file and reader, its page, zoom and way of showing them, its outline pane, what
 * was found and chosen, its links), the first one maximised, so that one file is the viewer's window as before. Open,
 * a file dropped on the window and one handed over (gui_on_open: Files' Open, a link's OPEN) each make a child; a
 * file already open is shown. The toolbar, the menus and the status bar act on the active one; the window's title
 * stays "PDF Viewer" (the status bar names the file). Ctrl+F6 and Ctrl+Tab the next file, Ctrl+F4 (File's Close)
 * closes one, the Window menu arranges them; the last one closed leaves the window empty. The pages drawn are one
 * cache for all the files; each file shows its own page, and the file read ahead is the active one. View's Keep
 * Session keeps the files open at the end and their places (gui_mdi_save) in PDF.CFG beside the program: started
 * with no file, the viewer opens them again.
 *
 * PDF FILE opens the file (Files' "open").
 *
 * "PDF ..." lines on stdout (the suite's). */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <glos/assoc.h>
#include <glos/gui.h>

#include "../shared/pdfdraw.h"
#include "../shared/pdffont.h"
#include "../shared/pdfnav.h"
#include "../shared/picfile.h"
#include "../shared/glosabout.h"

/* (parity plan S7) About's: the third-party code it uses (THIRD_PARTY.md) */
static const char *const help_credits[] = {
    GUI_N("Liberation fonts 2.1.5, changed (PDFFONTS.DAT): the stand-ins for fonts a file doesn't carry; "
          "SIL Open Font License 1.1"),
    GUI_N("BearSSL 0.6 by Thomas Pornin: a locked file's MD5, SHA-2 and AES; MIT"),
    GUI_N("stb_image 2.30 by Sean Barrett: JPEG pictures read; MIT or public domain"),
    NULL };
static struct gui_about2 help_about;   /* (its Help menu's About: kept while the menu bar lasts) */

enum { C_OPEN = 1, C_EXIT, C_PREV, C_NEXT, C_FIRST, C_LAST, C_GOTO, C_ZOOMIN, C_ZOOMOUT, C_ACTUAL, C_FITW, C_COPY, C_FIND, C_FINDNEXT,
       C_FINDPREV, C_OUTLINE , C_SELECT, C_CONT, C_TWO, C_CLOSE, C_SESSION };

#define MAX_PIXELS 3000000l
#define KEEP (2ul << 20)                /* the file's objects kept between pages (the active file's): bytes */
#define CONT_GAP 12
#define DOCS_MAX 16                     /* the files open at most (fewer on a PC with less memory: docs_allowed) */

/* A file open: an MDI child (its window's user). What was the viewer's one file before M4. */
struct pdoc {
    struct gui_window *win;
    struct gui_widget *split, *tree, *view;     /* the outline | the page */
    unsigned serial;                    /* which file (a page drawn ahead names it, and the cache's pages) */
    FILE *file;
    unsigned long file_size;
    struct pdf *doc;
    char path[260];
    unsigned page;                      /* from 0 */
    int zoom, fit;                      /* percent (100: a point a pixel); fit: the zoom follows the view's width */
    int ready;                          /* its first page drawn: a change of its size fits it again */
    int refit;                          /* its size changed: fitted again once sizes settle (refit_tick), or, out of
                                           sight, when it is next the active one */
    unsigned *bitmap;                   /* the page shown: one of the cache's pictures (continuous: comp) */
    int bw, bh;
    /* (2026-11-23) Continuous pages: the page shown with the next under it, one picture (comp), the next's top at
       split_y; once the view's top is in the next, it is the page shown (and the one after it goes under it); Up,
       Page Up or the wheel at the very top go back a page. Two pages' pictures at a time, whatever the file's length. */
    int cont, two, split_y;             /* (two: two pages side by side, the next at the right; split_y 0 then) */
    unsigned *comp;
    int keep_x, keep_y;                 /* (draw_page: where the view goes; -1: the page's top) */
    struct pdf_mark *toc;               /* the file's outline */
    unsigned ntoc;
    struct pdf_letter *letters;         /* a page's text (page `lpage`), read when first wanted */
    unsigned nletters, lpage;
    int have_letters;
    long hit;                           /* what was found on this page: its first letter, and how many */
    unsigned hit_len;
    long sel_a, sel_b;                  /* Select Text: where the choosing began and where it is (-1: none) */
    int choosing;                       /* the button is down choosing */
    struct { int x, y, w, h; unsigned *was; } marks[24];       /* the parts of the picture tinted for it */
    int nmarks;
    unsigned dbl_ms;                    /* (a double click's time and place: a third click chooses the line) */
    int dbl_x, dbl_y;
    struct pdf_link *plinks[2];         /* the page shown's links, and the next's (continuous, two pages) */
    unsigned nplinks[2];
    int first_w, first_h;               /* the page shown's picture (the next's beside it, or under it at split_y) */
    int link_k;                         /* the link of the page shown Tab has marked, or -1 */
    const struct pdf_link *pressed;     /* a press on a link: followed if let go on it */
    int over_link;                      /* the pointer is over one: the hand */
};

static struct gui_window *win;
static struct gui_widget *area, *status;        /* (M4: the MDI area, where the files are) */
static struct pdoc *P;                  /* the active file (the area's active child), or NULL: none open */
static struct pdoc *docs[DOCS_MAX];     /* the files open, in the order opened (changed under `reader`: the page
                                           drawn ahead finds its file here) */
static int ndocs, docs_max = DOCS_MAX;
static unsigned serials;
static int toc_filling;                 /* (a tree is being filled: what it says of its choice is not the user's) */
static char needle[100];                /* what was last looked for (in any file) */
static int text_tool;                   /* Select Text: the left button chooses the page's text (else it moves the page) */
static int last_cont, last_two;         /* the way of showing pages last chosen: a file opened is shown so */
static int session;                     /* View's Keep Session */
static char home[200];                  /* the program's folder: PDF.CFG is there (none known: nothing kept) */

static void draw_page(struct pdoc *d);

/* (phase F) The pages drawn are kept (the cache), by file, page and zoom: going back to one is at once. After a page
   of the active file is shown, the next is drawn ahead on a worker's thread (the toolkit's tasks). The reader is one
   thread's at a time: every call into it is under `reader` (the window's thread waits, at worst, for the page being
   drawn ahead, which is the one it is likely to want). A page drawn ahead names its file by its serial: one for a
   file that has gone is dropped.
   (M4) One cache for every file: CACHE_FREE pages besides each file's page shown (which never goes), and
   CACHE_PIXELS in all (pages shown past it only), the one used least recently going first: with one file open, the
   four pages and the pixels it always had. */
#define CACHE_FREE 3
#define CACHE_SLOTS (DOCS_MAX + CACHE_FREE)
#define CACHE_PIXELS 4500000ul
static struct cached { unsigned serial, page; int zoom; unsigned *px; int w, h; unsigned long ink, used; } cache[CACHE_SLOTS];
static unsigned long cache_clock;
static glos_handle reader;
static struct gui_task *ahead;          /* the page being drawn ahead, or NULL */
static unsigned ahead_serial;           /* ... of that file */

static void lock(void) { if (reader) glos_take(reader, 0xFFFFFFFFu); }
static void unlock(void) { if (reader) glos_give(reader); }

static struct pdoc *by_serial(unsigned serial) /* (under the lock, or on the window's thread) */
{
    int i;
    for (i = 0; i < ndocs; i++)
        if (docs[i]->serial == serial)
            return docs[i];
    return NULL;
}

static int cache_find(const struct pdoc *d, unsigned pg, int z)
{
    int i;
    for (i = 0; i < CACHE_SLOTS; i++)
        if (cache[i].px && cache[i].serial == d->serial && cache[i].page == pg && cache[i].zoom == z)
            return i;
    return -1;
}

static int pinned(const unsigned *px)          /* a file's page shown */
{
    int i;
    for (i = 0; i < ndocs; i++)
        if (docs[i]->bitmap == px)
            return 1;
    return 0;
}

/* Page pg of d at z into the cache: 1, it is the cache's now; 0, no room (px is still the caller's). `shown`: the
   page d is about to show, kept whatever the pixels. */
static int cache_put(const struct pdoc *d, unsigned pg, int z, unsigned *px, int w, int h, unsigned long ink, int shown)
{
    unsigned long total = (unsigned long)w * (unsigned long)h;
    int i, k = -1, used = 0, room = ndocs + CACHE_FREE;
    for (i = 0; i < CACHE_SLOTS; i++)
        if (cache[i].px)
            total += (unsigned long)cache[i].w * (unsigned long)cache[i].h, used++;
    for (;;) {                                  /* the oldest let go (never a page shown) until it fits */
        int old = -1, empty = -1;
        for (i = 0; i < CACHE_SLOTS; i++) {
            if (!cache[i].px) {
                empty = i;
                continue;
            }
            if (!pinned(cache[i].px) && (old < 0 || cache[i].used < cache[old].used))
                old = i;
        }
        if (empty >= 0 && used < room && total <= CACHE_PIXELS) {
            k = empty;
            break;
        }
        if (old < 0) {                          /* (nothing more to let go: a page to be shown is kept anyway) */
            if (shown)
                k = empty;
            break;
        }
        total -= (unsigned long)cache[old].w * (unsigned long)cache[old].h;
        free(cache[old].px);
        cache[old].px = NULL;
        used--;
    }
    if (k < 0)
        return 0;
    cache[k].serial = d->serial, cache[k].page = pg, cache[k].zoom = z, cache[k].px = px, cache[k].w = w, cache[k].h = h;
    cache[k].ink = ink, cache[k].used = ++cache_clock;
    return 1;
}

static void cache_drop(const struct pdoc *d)   /* a file's pages let go (it is closing) */
{
    int i;
    for (i = 0; i < CACHE_SLOTS; i++)
        if (cache[i].px && cache[i].serial == d->serial)
            free(cache[i].px), cache[i].px = NULL;
}

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap;
    printf("PDF ");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

/* ---- what the reader and the renderer ask of the program */

static unsigned long file_read(void *ctx, unsigned long at, void *buf, unsigned long n)     /* (ctx: its pdoc) */
{
    struct pdoc *d = ctx;
    if (!d || !d->file || fseek(d->file, (long)at, SEEK_SET) != 0)
        return 0;
    return (unsigned long)fread(buf, 1, n, d->file);
}

static unsigned *a_jpeg(const unsigned char *bytes, unsigned long n, int *w, int *h)
{
    char kind[8];
    return pic_decode(bytes, n, "x.jpg", w, h, kind, sizeof kind, 0xFFFFFF);
}

/* The stand-in fonts: PDFFONTS.DAT's, read by the toolkit (gui_font_face: each face when it is first wanted, and
   kept; the toolkit's scaled fonts are the same faces, parity plan R1). Called from the page drawn ahead too: the
   toolkit reads them under the C library's lock. */
static const unsigned char *a_face(int family, int bold, int italic, unsigned long *len)
{
    if (family < 0 || family > 2)
        return NULL;
    return gui_font_face(GUI_FAMILY_SANS + family * (GUI_FAMILY_SERIF - GUI_FAMILY_SANS),
                         (bold ? GUI_FS_BOLD : 0) | (italic ? GUI_FS_ITALIC : 0), len);
}

/* ---- what is found, tinted in the page's picture (what was there is kept, and put back) */

static void marks_forget(struct pdoc *d)        /* (the picture they were in is gone) */
{
    while (d->nmarks)
        free(d->marks[--d->nmarks].was);
}

static void unmark(struct pdoc *d)
{
    int i, y;
    for (i = d->nmarks - 1; i >= 0; i--)
        for (y = 0; y < d->marks[i].h; y++)
            memcpy(d->bitmap + (size_t)(d->marks[i].y + y) * (size_t)d->bw + d->marks[i].x,
                   d->marks[i].was + (size_t)y * (size_t)d->marks[i].w, (size_t)d->marks[i].w * sizeof *d->bitmap);
    marks_forget(d);
}

static void mark(struct pdoc *d, int x0, int y0, int x1, int y1)
{
    unsigned *was;
    int x, y;
    x0 = x0 < 0 ? 0 : x0, y0 = y0 < 0 ? 0 : y0, x1 = x1 > d->bw ? d->bw : x1, y1 = y1 > d->bh ? d->bh : y1;
    if (!d->bitmap || d->nmarks == 24 || x1 <= x0 || y1 <= y0
        || !(was = malloc((size_t)(x1 - x0) * (size_t)(y1 - y0) * sizeof *was)))
        return;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            unsigned px = d->bitmap[(size_t)y * (size_t)d->bw + x];
            was[(size_t)(y - y0) * (size_t)(x1 - x0) + (x - x0)] = px;
            d->bitmap[(size_t)y * (size_t)d->bw + x] = (px & 0xFFFF00) | ((px & 0xFF) * 3 / 8);  /* (yellow where it was white) */
        }
    d->marks[d->nmarks].x = x0, d->marks[d->nmarks].y = y0, d->marks[d->nmarks].w = x1 - x0, d->marks[d->nmarks].h = y1 - y0;
    d->marks[d->nmarks].was = was;
    d->nmarks++;
}

/* The box round a letter in the picture: from a quarter of its size under its baseline to four fifths over it,
   however the line lies. */
static void letter_box(const struct pdf_letter *l, double scale, int *x0, int *y0, int *x1, int *y1)
{
    double len = sqrt((double)l->dx * l->dx + (double)l->dy * l->dy), ux = len > 1e-6 ? l->dx / len : 1, uy = len > 1e-6 ? l->dy / len : 0;
    double lo_x = 1e9, lo_y = 1e9, hi_x = -1e9, hi_y = -1e9;
    int i;
    for (i = 0; i < 4; i++) {
        double along = i & 1 ? 1 : 0, up = i & 2 ? 0.8 * l->size : -0.25 * l->size;
        double x = (l->x + l->dx * along + uy * up) * scale, y = (l->y + l->dy * along - ux * up) * scale;
        lo_x = x < lo_x ? x : lo_x, hi_x = x > hi_x ? x : hi_x, lo_y = y < lo_y ? y : lo_y, hi_y = y > hi_y ? y : hi_y;
    }
    *x0 = (int)floor(lo_x), *y0 = (int)floor(lo_y), *x1 = (int)ceil(hi_x), *y1 = (int)ceil(hi_y);
}

static void show_hit_at(struct pdoc *d, int scroll);
static void show_hit(struct pdoc *d) { show_hit_at(d, 1); }

static void show_hit_at(struct pdoc *d, int scroll)    /* what was found (or chosen): tinted, a mark a line of it, and
                                                   scrolled into sight */
{
    int rx0 = 0, ry0 = 0, rx1 = 0, ry1 = 0, have = 0, fx = 0, fy = 0, first = 1;
    unsigned i;
    unmark(d);
    if (d->hit < 0 || !d->have_letters || d->lpage != d->page || !d->bitmap)
        return;
    for (i = 0; i < d->hit_len && (unsigned long)d->hit + i < d->nletters; i++) {
        const struct pdf_letter *l = &d->letters[d->hit + i];
        int x0, y0, x1, y1;
        if (l->u == '\n')
            continue;
        letter_box(l, d->zoom / 100.0, &x0, &y0, &x1, &y1);
        if (have && y0 < ry1 && y1 > ry0 && x0 <= rx1 + 2 && x1 >= rx0 - 2) {  /* (on with the line) */
            rx0 = x0 < rx0 ? x0 : rx0, ry0 = y0 < ry0 ? y0 : ry0, rx1 = x1 > rx1 ? x1 : rx1, ry1 = y1 > ry1 ? y1 : ry1;
        } else {
            if (have)
                mark(d, rx0, ry0, rx1, ry1);
            rx0 = x0, ry0 = y0, rx1 = x1, ry1 = y1, have = 1;
        }
        if (first)
            fx = x0, fy = y0, first = 0;
    }
    if (have)
        mark(d, rx0, ry0, rx1, ry1);
    if (scroll)
        gui_cview_scroll(d->view, fx > d->view->r.w - 80 ? fx - 40 : 0, fy > d->view->r.h / 3 ? fy - d->view->r.h / 3 : 0);
    gui_damage(d->view);
}

/* ---- text chosen with the mouse (Select Text): the letters from where the button went down to where it is, in
   the order the page's words show them, tinted as what is found is; Copy takes them. */

/* The page's letter at the picture's point, or the nearest; (above, below: only those wholly above the line y, or
   wholly below it: Shift and the arrows' line up or down) */
static long letter_near_in(struct pdoc *d, int x, int y, int above, int below, int line)
{
    long best = -1;
    double best_d = 1e18;
    unsigned i;
    for (i = 0; i < d->nletters; i++) {
        int x0, y0, x1, y1;
        double cx, cy, dd;
        if (d->letters[i].u == '\n')
            continue;
        letter_box(&d->letters[i], d->zoom / 100.0, &x0, &y0, &x1, &y1);
        if ((above && y1 > line) || (below && y0 < line))
            continue;
        if (x >= x0 && x < x1 && y >= y0 && y < y1)
            return (long)i;
        cx = x < x0 ? x0 - x : x >= x1 ? x - x1 + 1 : 0;
        cy = y < y0 ? y0 - y : y >= y1 ? y - y1 + 1 : 0;
        dd = cx * cx + cy * cy * 4;             /* (the line below is further than a letter beside) */
        if (dd < best_d)
            best_d = dd, best = (long)i;
    }
    return best;
}

static long letter_near(struct pdoc *d, int x, int y) { return letter_near_in(d, x, y, 0, 0, 0); }

static void show_sel(struct pdoc *d)
{
    if (d->sel_a < 0 || d->sel_b < 0)
        return;
    d->hit = d->sel_a < d->sel_b ? d->sel_a : d->sel_b;
    d->hit_len = (unsigned)((d->sel_a < d->sel_b ? d->sel_b - d->sel_a : d->sel_a - d->sel_b) + 1);
    show_hit_at(d, 0);
}

static int page_letters(struct pdoc *d, unsigned n);

static void say_chosen(struct pdoc *d)
{
    unsigned long n = 0;
    char *t = d->hit >= 0 ? pdf_text_utf8(d->letters, (unsigned)d->hit, (unsigned)d->hit + d->hit_len, &n) : NULL, *c;
    for (c = t; c && *c; c++)                   /* (a line's end said as a space: one line said) */
        if (*c == '\n' || *c == '\r')
            *c = ' ';
    say("chose %u letters: %.60s", d->hit_len, t ? t : "");    /* (the suite's: what was chosen, its start) */
    free(t);
}

/* (2026-11-23) A double click chooses the word there, a third click the line; Shift and the arrows move the
   chosen text's end a letter, or a line up or down. */
static int word_letter(unsigned long u) { return u != ' ' && u != '\n' && u != '\t'; }

static void choose_span(struct pdoc *d, long k, int line)
{
    long a = k, b = k;
    if (line) {
        while (a > 0 && d->letters[a - 1].u != '\n')
            a--;
        while (b + 1 < (long)d->nletters && d->letters[b + 1].u != '\n')
            b++;
    } else if (word_letter(d->letters[k].u)) {
        while (a > 0 && word_letter(d->letters[a - 1].u))
            a--;
        while (b + 1 < (long)d->nletters && word_letter(d->letters[b + 1].u))
            b++;
    }
    d->sel_a = a, d->sel_b = b;
    show_sel(d);
    say_chosen(d);
}

/* (continuous) The view's top in the next page: it is the page shown now, the same place in sight (each file in
   continuous pages). */
static void cont_tick(void *arg)
{
    int i, x, y;
    (void)arg;
    for (i = 0; i < ndocs; i++) {
        struct pdoc *d = docs[i];
        if (!d->cont || !d->doc || !d->split_y || d->choosing)
            continue;
        gui_cview_get_scroll(d->view, &x, &y, NULL);
        if (y >= d->split_y && d->page + 1 < pdf_pages(d->doc)) {
            d->page++;
            d->hit = -1, d->sel_a = d->sel_b = -1;
            d->keep_x = x, d->keep_y = y - d->split_y;
            draw_page(d);
        }
    }
}

/* ---- (2026-12-11) links: the page shown's (and in continuous or two-page view the next's), read with its picture.
   The pointer over one is a hand and the status bar says where it leads; a press and its release on one follow it
   (the moving tool's: Select Text's left button chooses text, as ever). Tab and Shift+Tab mark the page shown's one
   after another as found words are, Enter follows the one marked, Esc leaves it; past the last, Tab goes on to the
   next widget. A page of the file is shown; an address elsewhere GLOS opens (SHELL's OPEN: the Web Reader, by API
   2.24's own apps where [open] says nothing). */
static void links_forget(struct pdoc *d)
{
    int i;
    for (i = 0; i < 2; i++) {
        pdf_links_free(d->plinks[i], d->nplinks[i]);
        d->plinks[i] = NULL, d->nplinks[i] = 0;
    }
    d->link_k = -1, d->pressed = NULL;
}

static void links_read(struct pdoc *d)  /* (the pictures made: their pages' links) */
{
    unsigned i;
    links_forget(d);
    if (!d->doc)
        return;
    lock();
    for (i = 0; i < 2; i++)
        if (i == 0 || (d->comp && d->page + 1 < pdf_pages(d->doc)))
            pdf_links(d->doc, d->page + i, &d->plinks[i], &d->nplinks[i]);
    unlock();
    if (d->nplinks[0] || d->nplinks[1])
        say("links %u and %u", d->nplinks[0], d->nplinks[1]);
}

/* The link at the picture's point x, y (on the page shown, or the next beside or under it), or NULL. */
static const struct pdf_link *link_at(struct pdoc *d, int x, int y)
{
    double s = d->zoom / 100.0, px, py;
    unsigned i, k;
    for (k = 0; k < 2; k++) {
        if (k == 0) {
            if (x < 0 || y < 0 || x >= d->first_w || y >= d->first_h)
                continue;
            px = x / s, py = y / s;
        } else if (d->two) {
            if (x < d->first_w + CONT_GAP)
                continue;
            px = (x - d->first_w - CONT_GAP) / s, py = y / s;
        } else {
            if (!d->split_y || y < d->split_y)
                continue;
            px = x / s, py = (y - d->split_y) / s;
        }
        for (i = 0; i < d->nplinks[k]; i++)
            if (px >= d->plinks[k][i].x0 && px < d->plinks[k][i].x1 && py >= d->plinks[k][i].y0 && py < d->plinks[k][i].y1)
                return &d->plinks[k][i];
    }
    return NULL;
}

static void link_say(const struct pdf_link *l)  /* where it leads, in the status bar */
{
    char t[300];
    if (l->uri)
        snprintf(t, sizeof t, GUI_T("Link: %.250s"), l->uri);
    else
        snprintf(t, sizeof t, GUI_T("Link: page %ld"), l->page + 1);
    gui_set_text(status, t);
}

static void go(struct pdoc *d, long to);

static void link_follow(struct pdoc *d, const struct pdf_link *l)
{
    char uri[300], t[320];
    long to = l->page;
    if (!l->uri) {
        say("link to page %ld", to + 1);
        go(d, to);                              /* (the page's links are read again: l is gone) */
        return;
    }
    snprintf(uri, sizeof uri, "%s", l->uri);
    if (!assoc_link(uri)) {                     /* (mailto:, file:, javascript: ... not GLOS's to open) */
        say("link not opened %s", uri);
        snprintf(t, sizeof t, GUI_T("Not opened here: %.240s"), uri);
        gui_set_text(status, t);
    } else if (glos_open(uri, NULL, NULL) < 0) {
        say("link refused %s", uri);
        snprintf(t, sizeof t, GUI_T("Nothing opens links: %.240s"), uri);
        gui_set_text(status, t);
    } else {
        say("link opened %s", uri);
    }
}

static void show_status(void);

static void link_mark(struct pdoc *d)   /* the link Tab chose: marked (what was found is unmarked), and in sight */
{
    const struct pdf_link *l = &d->plinks[0][d->link_k];
    double s = d->zoom / 100.0;
    int x0 = (int)floor(l->x0 * s), y0 = (int)floor(l->y0 * s), x1 = (int)ceil(l->x1 * s), y1 = (int)ceil(l->y1 * s);
    d->hit = -1, d->sel_a = d->sel_b = -1;
    unmark(d);
    mark(d, x0, y0, x1, y1);
    gui_cview_scroll(d->view, x0 > d->view->r.w - 80 ? x0 - 40 : 0, y0 > d->view->r.h / 3 ? y0 - d->view->r.h / 3 : 0);
    gui_damage(d->view);
    link_say(l);
    say("link %d of %u marked", d->link_k + 1, d->nplinks[0]);
}

static void link_unmark(struct pdoc *d)
{
    d->link_k = -1;
    unmark(d);
    gui_damage(d->view);
    show_status();
}

static void pointer_shape(struct pdoc *d)
{
    gui_cview_cursor(d->view, d->over_link ? GLOS_CURSOR_HAND : text_tool ? GLOS_CURSOR_TEXT : GLOS_CURSOR_MOVE);
}

/* The links' share of the view's events: 1 taken. */
static int link_event(struct pdoc *d, struct gui_ev *e, int x, int y)
{
    const struct pdf_link *l;
    if (!d->doc)
        return 0;
    if (e->type == GUI_EV_KEY && e->key == GUI_K_TAB && !(e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT))) {
        int back = (e->mods & GLOS_MOD_SHIFT) != 0;
        if (!d->nplinks[0])
            return 0;
        d->link_k = d->link_k < 0 ? (back ? (int)d->nplinks[0] - 1 : 0) : d->link_k + (back ? -1 : 1);
        if (d->link_k < 0 || d->link_k >= (int)d->nplinks[0]) {
            link_unmark(d);                     /* (past the page's last: on to the next widget) */
            return 0;
        }
        link_mark(d);
        return 1;
    }
    if (e->type == GUI_EV_KEY && d->link_k >= 0 && !e->mods && (e->key == GUI_K_ENTER || e->key == GUI_K_KPENTER)) {
        link_follow(d, &d->plinks[0][d->link_k]);
        return 1;
    }
    if (e->type == GUI_EV_KEY && d->link_k >= 0 && e->key == GUI_K_ESC) {
        link_unmark(d);
        return 1;
    }
    if (text_tool)                              /* (Select Text: the left button chooses text) */
        return 0;
    if (e->type == GUI_EV_MOVE) {
        l = link_at(d, x, y);
        if ((l != NULL) != d->over_link) {
            d->over_link = l != NULL;
            pointer_shape(d);
            if (l) {
                link_say(l);
                if (l->uri)
                    say("over a link to %s", l->uri);
                else
                    say("over a link to page %ld", l->page + 1);
            } else {
                show_status();
            }
        }
        return 0;
    }
    if (e->type == GUI_EV_PRESS && e->button == 1 && (l = link_at(d, x, y)) != NULL) {
        d->pressed = l;                         /* (taken: the picture isn't moved) */
        return 1;
    }
    if (e->type == GUI_EV_RELEASE && d->pressed) {
        const struct pdf_link *p = d->pressed;
        d->pressed = NULL;
        if ((l = link_at(d, x, y)) == p)
            link_follow(d, l);
        return 1;
    }
    return 0;
}

static int view_mouse(struct gui_widget *w, struct gui_ev *e, int x, int y)
{
    struct pdoc *d = w->win ? w->win->user : NULL;
    long k;
    if (!d)
        return 0;
    if (link_event(d, e, x, y))
        return 1;
    if (d->cont && d->doc && d->page > 0 && !(e->type == GUI_EV_KEY && e->mods)
        && ((e->type == GUI_EV_KEY && (e->key == GUI_K_UP || e->key == GUI_K_PGUP)) || (e->type == GUI_EV_WHEEL && e->wheel > 0))) {
        int sx, sy, vh;
        gui_cview_get_scroll(d->view, &sx, &sy, &vh);
        if (sy <= 0) {                          /* (at the very top: the page before, its end in sight) */
            int step = e->type == GUI_EV_KEY && e->key == GUI_K_PGUP ? vh : 40;
            d->page--;
            d->hit = -1, d->sel_a = d->sel_b = -1;
            d->keep_x = sx, d->keep_y = 0;      /* (put right once the picture is made: below) */
            {
                int sp;
                draw_page(d);
                sp = d->split_y;                /* (the page that was shown starts there now) */
                gui_cview_scroll(d->view, sx, sp - step > 0 ? sp - step : 0);
            }
            return 1;
        }
    }
    if (!text_tool || !d->doc)
        return 0;                               /* (the button moves the page, as ever) */
    if (e->type == GUI_EV_KEY && (e->mods & GLOS_MOD_SHIFT) && d->sel_a >= 0 && d->sel_b >= 0 && d->nletters
        && (e->key == GUI_K_LEFT || e->key == GUI_K_RIGHT || e->key == GUI_K_UP || e->key == GUI_K_DOWN)) {
        k = d->sel_b;
        if (e->key == GUI_K_LEFT)
            k = k > 0 ? k - 1 : 0;
        else if (e->key == GUI_K_RIGHT)
            k = k + 1 < (long)d->nletters ? k + 1 : k;
        else {                                  /* (the nearest letter a line above or below the end's) */
            int x0, y0, x1, y1;
            letter_box(&d->letters[d->sel_b], d->zoom / 100.0, &x0, &y0, &x1, &y1);
            k = e->key == GUI_K_UP ? letter_near_in(d, (x0 + x1) / 2, y0, 1, 0, y0) : letter_near_in(d, (x0 + x1) / 2, y1, 0, 1, y1);
            if (k < 0)
                k = d->sel_b;
        }
        d->sel_b = k;
        show_sel(d);
        say_chosen(d);
        return 1;
    }
    if (e->type == GUI_EV_PRESS && e->button == 1) {
        unsigned now = glos_ticks();
        if (page_letters(d, d->page) != 0 || !d->nletters)
            return 1;
        k = letter_near(d, x, y);
        if (k >= 0 && d->dbl_ms && now - d->dbl_ms < 500 && abs(x - d->dbl_x) < 5 && abs(y - d->dbl_y) < 5) {
            d->dbl_ms = 0, d->choosing = 0;     /* the third: the line */
            choose_span(d, k, 1);
            return 1;
        }
        if (k >= 0 && e->clicks >= 2) {         /* the second: the word */
            d->dbl_ms = now ? now : 1, d->dbl_x = x, d->dbl_y = y, d->choosing = 0;
            choose_span(d, k, 0);
            return 1;
        }
        d->dbl_ms = 0;
        d->sel_a = d->sel_b = k;
        d->choosing = k >= 0;
        show_sel(d);
        return 1;
    }
    if (e->type == GUI_EV_MOVE && d->choosing) {
        k = letter_near(d, x, y);
        if (k >= 0 && k != d->sel_b) {
            d->sel_b = k;
            show_sel(d);
        }
        return 1;
    }
    if (e->type == GUI_EV_RELEASE && d->choosing) {
        d->choosing = 0;
        say_chosen(d);
        return 1;
    }
    return e->type == GUI_EV_PRESS || e->type == GUI_EV_RELEASE || e->type == GUI_EV_MOVE;
}

/* ---- the page shown */

static void show_status(void)           /* the active file's */
{
    char t[200];
    if (P && P->doc)
        snprintf(t, sizeof t, GUI_T("%s: page %u of %u, %d%%"), gui_path_name(P->path), P->page + 1, pdf_pages(P->doc), P->zoom);
    else
        snprintf(t, sizeof t, "%s", GUI_T("No file is open. File, Open..."));
    gui_set_text(status, t);
}

/* The view's width as the file's window is laid out, or is about to be: its size changed, or a pane folded or
   unfolded, is laid out only before the next drawing, and the page is drawn to fit before that (the split fills the
   child's client area; its bar is 6 pixels). */
static int view_width(struct pdoc *d)
{
    int w = (d->win->w > 0 ? d->win->w : d->split->r.w) - 6;
    if (gui_split_folded(d->split) != 1)
        w -= gui_split_get(d->split);
    return w > 0 ? w : d->view->r.w;
}

/* The zoom page pg is drawn at: the view's width (fit) or the user's, within MAX_PIXELS. (Under the lock.) */
static int zoom_for(struct pdoc *d, unsigned pg, double *w, double *h)
{
    int z = d->zoom;
    *w = 612, *h = 792;
    pdf_page_size(d->doc, pg, w, h);
    if (d->fit) {                               /* as wide as the view (less its bar), 25% to 400% */
        int room = view_width(d) - GUI_SB - 4;
        if (d->two)                             /* (two pages: each half of it) */
            room = (room - CONT_GAP) / 2;
        z = (int)((room > 100 ? room : 100) * 100 / *w);
        z = z < 25 ? 25 : z > 400 ? 400 : z;
    }
    while (z > 25 && (long)(*w * z / 100 + 1) * (long)(*h * z / 100 + 1) > MAX_PIXELS)
        z -= 5;
    return z;
}

/* Page pg of d drawn at z into a new picture (under the lock): it, or NULL (no memory). */
static unsigned *draw(struct pdoc *d, unsigned pg, int z, double w, double h, int *pw, int *ph, unsigned long *ink)
{
    struct pdf_canvas cv;
    double scale = z / 100.0;
    unsigned *px;
    unsigned long i;
    cv.w = (int)(w * scale + 0.999), cv.h = (int)(h * scale + 0.999);
    if (cv.w < 1 || cv.h < 1 || !(px = malloc((size_t)cv.w * (size_t)cv.h * sizeof *px)))
        return NULL;
    memset(px, 0xFF, (size_t)cv.w * (size_t)cv.h * sizeof *px);
    cv.px = px;
    pdf_draw(d->doc, pg, scale, 0, 0, &cv);
    pdf_trim(d->doc, KEEP);
    *ink = 0;
    for (i = 0; i < (unsigned long)cv.w * (unsigned long)cv.h; i++)
        px[i] &= 0xFFFFFF, *ink += (px[i] & 0xFF) < 128;
    *pw = cv.w, *ph = cv.h;
    return px;
}

struct ahead_job { unsigned serial, page; int zoom; double w, h; unsigned *px; int pw, ph; unsigned long ink; };

static void ahead_work(struct gui_task *t, void *arg)  /* (a worker's thread) */
{
    struct ahead_job *a = arg;
    struct pdoc *d;
    lock();
    if ((d = by_serial(a->serial)) != NULL && d->doc && !gui_task_cancelled(t))
        a->px = draw(d, a->page, a->zoom, a->w, a->h, &a->pw, &a->ph, &a->ink);
    unlock();
}

static void draw_ahead(struct pdoc *d);

static void ahead_done(struct gui_window *owner, void *arg, int cancelled)
{
    struct ahead_job *a = arg;
    struct pdoc *d = by_serial(a->serial);
    (void)owner;
    ahead = NULL;
    if (a->px && !cancelled && d && cache_find(d, a->page, a->zoom) < 0) {
        if (cache_put(d, a->page, a->zoom, a->px, a->pw, a->ph, a->ink, 0))
            a->px = NULL;
        say("ahead page %u", a->page + 1);
    }
    free(a->px);
    free(a);
    if (!cancelled && P)
        draw_ahead(P);                          /* (the next is kept: the one before, if it is not) */
}

static void draw_ahead(struct pdoc *d)  /* the active file's next page, then the one before, if not kept already and
                                           nothing is being drawn */
{
    struct ahead_job *a;
    int k;
    if (d != P || !d->doc || !d->ready || ahead)        /* (not before its first page: its pane and size not yet
                                                   settled) */
        return;
    for (k = 0; k < 2; k++) {
        unsigned pg = k == 0 ? d->page + 1 : d->page - 1;
        if ((k == 0 && d->page + 1 >= pdf_pages(d->doc)) || (k == 1 && d->page == 0) || !(a = calloc(1, sizeof *a)))
            continue;
        a->page = pg, a->serial = d->serial;
        lock();
        a->zoom = zoom_for(d, a->page, &a->w, &a->h);
        unlock();
        if (cache_find(d, a->page, a->zoom) >= 0) {
            free(a);
            continue;
        }
        if ((ahead = gui_task_start(win, NULL, ahead_work, a, ahead_done, 0)) != NULL)
            ahead_serial = d->serial;
        else
            free(a);
        return;
    }
}


/* (continuous) The page shown and the next one in one picture, the next's top at split_y: 0, or -1 (none made:
   the last page, or no memory) */
static int compose(struct pdoc *d, const unsigned *px, int pw, int ph, int z)
{
    double w, h;
    unsigned *nx;
    unsigned long ink = 0;
    int nw = 0, nh = 0, k, cw, ch, y, kept = 1;
    free(d->comp), d->comp = NULL, d->split_y = 0;
    if ((!d->cont && !d->two) || d->page + 1 >= pdf_pages(d->doc))
        return -1;
    if ((k = cache_find(d, d->page + 1, z)) >= 0) {
        nx = cache[k].px, nw = cache[k].w, nh = cache[k].h;
        cache[k].used = ++cache_clock;
    } else {
        lock();
        w = 612, h = 792;
        pdf_page_size(d->doc, d->page + 1, &w, &h);
        nx = draw(d, d->page + 1, z, w, h, &nw, &nh, &ink);
        unlock();
        if (!nx)
            return -1;
        kept = cache_put(d, d->page + 1, z, nx, nw, nh, ink, 0);
    }
    if (d->two)                                 /* side by side: the next at the right */
        cw = pw + CONT_GAP + nw, ch = ph > nh ? ph : nh;
    else                                        /* one under the other */
        cw = pw > nw ? pw : nw, ch = ph + CONT_GAP + nh;
    if (!(d->comp = malloc((size_t)cw * (size_t)ch * sizeof *d->comp))) {
        if (!kept)
            free(nx);
        return -1;
    }
    for (y = 0; y < ch; y++)                    /* (grey round and between them, the page shown at the corner) */
        for (k = 0; k < cw; k++)
            d->comp[(size_t)y * cw + k] = 0x808080;
    for (y = 0; y < ph; y++)
        memcpy(d->comp + (size_t)y * cw, px + (size_t)y * pw, (size_t)pw * sizeof *px);
    for (y = 0; y < nh; y++)
        if (d->two)
            memcpy(d->comp + (size_t)y * cw + pw + CONT_GAP, nx + (size_t)y * nw, (size_t)nw * sizeof *nx);
        else
            memcpy(d->comp + (size_t)(ph + CONT_GAP + y) * cw, nx + (size_t)y * nw, (size_t)nw * sizeof *nx);
    if (!kept)
        free(nx);
    d->split_y = d->two ? 0 : ph + CONT_GAP;
    gui_image_view_set(d->view, d->comp, cw, ch, cw);
    d->bitmap = d->comp, d->bw = cw, d->bh = ch;
    say("%s %u and %u", d->two ? "two pages" : "continuous", d->page + 1, d->page + 2);
    return 0;
}

static void draw_page(struct pdoc *d)   /* the page into its picture, at the zoom (or the view's width) */
{
    double w, h;
    unsigned *px;
    unsigned long ink = 0;
    int k, pw = 0, ph = 0, z;
    if (!d || !d->doc)
        return;
    lock();
    z = zoom_for(d, d->page, &w, &h);
    unlock();
    unmark(d);                                  /* (the picture shown as it was drawn: it is kept) */
    if ((k = cache_find(d, d->page, z)) >= 0) {
        px = cache[k].px, pw = cache[k].w, ph = cache[k].h, ink = cache[k].ink;
        cache[k].used = ++cache_clock;
        say("cached %u", d->page + 1);
    } else {
        gui_cview_cursor(d->view, GLOS_CURSOR_BUSY);
        lock();
        px = draw(d, d->page, z, w, h, &pw, &ph, &ink);
        unlock();
        gui_cview_cursor(d->view, GLOS_CURSOR_ARROW);
        if (!px || !cache_put(d, d->page, z, px, pw, ph, ink, 1)) {
            free(px);
            gui_message(win, GUI_T("PDF Viewer"), GUI_T("There is not enough memory to draw the page at this size."), GUI_MB_OK);
            say("refused memory");
            return;
        }
    }
    d->zoom = z;
    d->ready = 1, d->refit = 0;
    if (compose(d, px, pw, ph, z) != 0) {       /* (one page: its own picture) */
        free(d->comp), d->comp = NULL, d->split_y = 0;
        gui_image_view_set(d->view, px, pw, ph, pw);
        d->bitmap = px, d->bw = pw, d->bh = ph;
    }
    d->first_w = pw, d->first_h = ph;           /* (2026-12-11: its links, as they lie on the pictures) */
    links_read(d);
    gui_cview_zoom(d->view, 100);
    gui_cview_scroll(d->view, d->keep_x > 0 ? d->keep_x : 0, d->keep_y > 0 ? d->keep_y : 0);
    d->keep_x = d->keep_y = -1;
    show_hit(d);                                /* (what was found on this page: marked at this size too) */
    gui_damage(d->view);
    show_status();
    say("page %u of %u %dx%d at %d%%", d->page + 1, pdf_pages(d->doc), pw, ph, d->zoom);
    say("ink %lu", ink / 100);                  /* (hundreds of dark pixels: for a look at the log, not for a test: the
                                                   drawing's sums are floating point, and a shade's last step is the
                                                   compiler's) */
    draw_ahead(d);
}

static void forget(struct pdoc *d)      /* the file and its pictures let go (its view is not touched) */
{
    int i;
    free(d->comp), d->comp = NULL, d->split_y = 0;
    marks_forget(d);
    links_forget(d);
    free(d->letters);
    d->letters = NULL, d->nletters = 0, d->have_letters = 0, d->hit = -1, d->sel_a = d->sel_b = -1;
    pdf_marks_free(d->toc, d->ntoc);
    d->toc = NULL, d->ntoc = 0;
    if (ahead && ahead_serial == d->serial)
        gui_task_cancel(ahead);                 /* (its page is dropped when it is done: its file has gone) */
    lock();
    for (i = 0; i < ndocs && docs[i] != d; i++)
        ;
    if (i < ndocs) {
        memmove(docs + i, docs + i + 1, (size_t)(ndocs - i - 1) * sizeof *docs);
        ndocs--;
    }
    d->bitmap = NULL;
    cache_drop(d);
    pdf_close(d->doc);
    d->doc = NULL;
    if (d->file)
        fclose(d->file);
    d->file = NULL;
    unlock();
}

/* The file's outline into its pane's tree, each entry under the one it belongs to (its number, and one, kept
   with it); the pane opened if there is one, folded away if not. */
static void load_outline(struct pdoc *d)
{
    struct gui_node *at[17], **nodes;
    unsigned i;
    lock();
    if (pdf_outline(d->doc, &d->toc, &d->ntoc) != PDF_OK)
        d->toc = NULL, d->ntoc = 0;
    unlock();
    if (d->ntoc && (nodes = malloc(d->ntoc * sizeof *nodes)) != NULL) {
        toc_filling = 1;
        for (i = 0; i < d->ntoc; i++) {
            int depth = d->toc[i].depth < 0 ? 0 : d->toc[i].depth > 15 ? 15 : d->toc[i].depth;
            nodes[i] = at[depth] = gui_tree_add(d->tree, depth ? at[depth - 1] : NULL, d->toc[i].title[0] ? d->toc[i].title : "?",
                                                NULL, (void *)(unsigned long)(i + 1),
                                                i + 1 < d->ntoc && d->toc[i + 1].depth > d->toc[i].depth);
        }
        for (i = 0; i + 1 < d->ntoc; i++)       /* (opened as the file says, now that they have what is under them) */
            if (d->toc[i].open && d->toc[i + 1].depth > d->toc[i].depth)
                gui_tree_expand(d->tree, nodes[i], 1);
        toc_filling = 0;
        free(nodes);
    }
    gui_split_fold(d->split, d->ntoc ? 0 : 1);
    if (d->ntoc)
        say("outline %u", d->ntoc);
}

static void go(struct pdoc *d, long to)
{
    if (!d || !d->doc || !pdf_pages(d->doc))
        return;
    to = to < 0 ? 0 : to >= (long)pdf_pages(d->doc) ? (long)pdf_pages(d->doc) - 1 : to;
    if ((unsigned)to != d->page) {
        d->page = (unsigned)to;
        d->hit = -1, d->sel_a = d->sel_b = -1;
        draw_page(d);
    }
}

/* ---- the files: each an MDI child; one opened, the active one, one closed */

static void outline_on(struct gui_widget *w, int what);
static void doc_closing(struct gui_window *w);

/* Another file is the active one (the area's GUI_ON_SELECT; NULL: the last has gone): the toolbar, the menus and the
   status bar are its from now on. The file left keeps its page shown, and lets go of what the reader had loaded for
   it (read again when it is wanted). */
static void point_at(struct pdoc *n)
{
    struct pdoc *was = P;
    P = n;
    if (was && was != n && was->doc) {
        lock();
        pdf_trim(was->doc, 0);
        unlock();
    }
    if (n && n->refit && n->fit)                /* (its size changed out of sight: fitted to it now) */
        draw_page(n);
    else if (n)
        draw_ahead(n);
    show_status();
    say("file %s %d", n ? gui_path_name(n->path) : "none", ndocs);
}

static void area_on(struct gui_widget *w, int what)
{
    struct gui_window *c = gui_mdi_active(w);
    struct pdoc *n = c ? c->user : NULL;
    if (what == GUI_ON_SELECT && n != P)
        point_at(n);
}

/* A file's window has another size (the viewer's resized, the files arranged, maximised or restored): a page fitted to
   the width is fitted again once the sizes have settled (an arrangement restores a maximised file first, then places
   it: one drawing, not two), and one out of sight (behind a maximised one) when it is next the active one. */
static void refit_tick(void *arg)
{
    struct gui_window *act = gui_mdi_active(area);
    int i, hidden = act && gui_mdi_get_state(act) == GLOS_WS_MAX;
    (void)arg;
    gui_idle(refit_tick, NULL, 0);
    for (i = 0; i < ndocs; i++)
        if (docs[i]->refit && docs[i]->fit && (!hidden || docs[i]->win == act))
            draw_page(docs[i]);
}

static void doc_resized(struct gui_window *w)
{
    struct pdoc *d = w->user;
    if (!d || !d->ready || !d->fit)
        return;
    d->refit = 1;
    gui_idle(refit_tick, NULL, 10);
}

/* The file's child: the outline's pane and the page's view in it, shown as the active one (maximised if it is the
   only one: the viewer's window as before M4). */
static void doc_child(struct pdoc *d)
{
    char name[128];
    int cw = area->r.w * 3 / 4, ch = area->r.h * 3 / 4;
    d->win = gui_mdi_child(area, gui_dos_text(gui_path_name(d->path), name, sizeof name), cw > 240 ? cw : 240,
                           ch > 160 ? ch : 160);
    d->win->user = d;
    d->win->on_close = doc_closing;
    d->win->on_resize = doc_resized;
    d->split = gui_split(d->win->root, 0, 170); /* the outline | the page */
    gui_grow(d->split, 1);
    d->tree = gui_tree(d->split);
    gui_on(d->tree, outline_on, 0);
    d->view = gui_image_view(d->split);
    gui_cview_on_event(d->view, view_mouse);    /* (Select Text: the mouse chooses text there) */
    if (text_tool) {
        gui_cview_style(d->view, GUI_CV_CENTRE | GUI_CV_RING | GUI_CV_TOOLS, 0);
        pointer_shape(d);
    }
    gui_split_fold(d->split, 1);                /* (no outline until the file has one) */
    d->win->focus = d->view;
    if (!gui_mdi_active(area))
        gui_mdi_state(d->win, GLOS_WS_MAX);
    gui_show(d->win, 1);                        /* (made the active one: point_at) */
}

/* The PC's memory: one file for each 4 MB of it, 2 to DOCS_MAX (a file's page shown, its window's pixels and its
   reader's own: 1 to 3 MB; an 8 MB 486 has two). */
static int docs_allowed(void)
{
    struct glos_sys_memory m;
    unsigned n;
    memset(&m, 0, sizeof m);
    m.size = sizeof m;
    if (glos_sys_stat(GLOS_STAT_MEMORY, &m, sizeof m, NULL, NULL) != 0 || !m.total_kb)
        return DOCS_MAX / 2;
    n = (m.total_kb + 2047) / 4096;
    return n < 2 ? 2 : n > DOCS_MAX ? DOCS_MAX : (int)n;
}

static int open_file(const char *name)
{
    char t[300];
    FILE *f;
    struct pdoc *d = NULL;
    struct pdf *doc = NULL;
    long size;
    int err = PDF_E_READ, asked = 0, gave_up = 0, i;
    for (i = 0; i < ndocs; i++)                 /* (open already: that one shown) */
        if (!strcasecmp(docs[i]->path, name)) {
            gui_mdi_activate(docs[i]->win);
            say("shown %s", gui_path_name(name));
            return 0;
        }
    if (ndocs >= docs_max) {
        snprintf(t, sizeof t, GUI_T("%d files are open, as many as this PC's memory allows. Close one to open %s."), ndocs,
                 gui_path_name(name));
        say("refused %s full", gui_path_name(name));
        gui_message(win, GUI_T("PDF Viewer"), t, GUI_MB_OK);
        return -1;
    }
    f = gui_fopen(name, "rb");
    if (f && fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) > 0 && (d = calloc(1, sizeof *d)) != NULL) {
        d->file = f, d->file_size = (unsigned long)size;        /* (the reader reads through it: file_read) */
        lock();
        doc = pdf_open(file_read, d, d->file_size, &err);
        unlock();
        while (!doc && err == PDF_E_LOCKED) {           /* it wants a password: asked for until it is right, or given up */
            char pw[128] = "";
            snprintf(t, sizeof t, asked ? GUI_T("That is not its password. The password of %s:") : GUI_T("%s is locked. Its password:"),
                     gui_path_name(name));
            if (!gui_ask_secret(win, GUI_T("Password"), t, pw, sizeof pw)) {
                gave_up = 1;
                break;
            }
            asked = 1;
            lock();
            doc = pdf_open_password(file_read, d, d->file_size, pw, &err);
            unlock();
            memset(pw, 0, sizeof pw);
            if (!doc && err == PDF_E_LOCKED)
                say("wrong password %s", gui_path_name(name));
        }
        if (doc) {
            d->doc = doc;
            d->serial = ++serials;
            snprintf(d->path, sizeof d->path, "%s", name);
            d->page = 0, d->zoom = 100, d->fit = 1;
            d->cont = last_cont, d->two = last_two;
            d->keep_x = d->keep_y = -1, d->hit = -1, d->sel_a = d->sel_b = -1, d->link_k = -1;
            lock();
            docs[ndocs++] = d;
            unlock();
            doc_child(d);
            say("opened %s pages=%u", gui_path_name(name), pdf_pages(d->doc));
            load_outline(d);
            draw_page(d);
            return 0;
        }
        free(d);
    }
    if (f)
        fclose(f);
    say("refused %s %d", gui_path_name(name), err);
    if (gave_up)                                /* (the password was not given: nothing more to say) */
        return -1;
    snprintf(t, sizeof t, err == PDF_E_KIND ? GUI_T("%s is no PDF file.") : err == PDF_E_READ ? GUI_T("%s couldn't be read.")
             : err == PDF_E_MEMORY ? GUI_T("There is not enough memory to open %s.")
             : GUI_T("%s is damaged: nothing of it could be made out."), gui_path_name(name));
    gui_message(win, GUI_T("PDF Viewer"), t, GUI_MB_OK);
    return -1;
}

/* A file's close box, Ctrl+F4, File's Close, the Window menu's, Exit (gui_mdi_close_all): nothing to ask. */
static void doc_closing(struct gui_window *w)
{
    struct pdoc *d = w->user;
    if (!d)
        return;
    say("closed %s", gui_path_name(d->path));
    gui_image_view_set(d->view, NULL, 0, 0, 0);
    forget(d);
    w->user = NULL;
    gui_close(w);                               /* (another file the active one, or none: point_at) */
    if (P == d)
        P = NULL;
    free(d);
}

/* (M4) A file handed to this viewer while it runs (gui_on_open: SHELL's OPEN of a PDF, Files' Open): a child of its
   own. */
static void handed(const char *path, const char *verb)
{
    say("handed %s %s", path, verb);
    open_file(path);
}

/* (M4) Files dropped on the window (another app's: Files'): each opened. */
static void dropped(struct gui_widget *w, int where, glos_handle data, unsigned effect)
{
    size_t len = 0, at;
    char *b = gui_drop_read(data, GLOS_CLIP_FILES, &len);
    (void)w, (void)where, (void)effect;
    glos_close(data);
    for (at = 0; b && at < len; at += strlen(b + at) + 1)
        if (b[at] && !gui_is_dir(b + at)) {
            say("dropped %s", b + at);
            if (open_file(b + at) != 0 && ndocs >= docs_max)
                break;
        }
    free(b);
}

/* ---- the text: found, and copied */

static int page_letters(struct pdoc *d, unsigned n)     /* page n's letters, read (and kept until another page's are
                                                   wanted) */
{
    if (d->have_letters && d->lpage == n)
        return 0;
    free(d->letters);
    d->letters = NULL, d->nletters = 0, d->have_letters = 0;
    lock();
    if (pdf_text(d->doc, n, &d->letters, &d->nletters) != PDF_OK) {
        unlock();
        return -1;
    }
    pdf_trim(d->doc, KEEP);
    unlock();
    d->have_letters = 1, d->lpage = n;
    return 0;
}

/* The next place the text is (or the one before): on this page after what was last found, then page after
   page, round the file's end to where the search began. */
static void find_next(struct pdoc *d, int back)
{
    unsigned pages, tried, p, len = 0;
    char t[200];
    if (!d || !d->doc || !needle[0] || !(pages = pdf_pages(d->doc)))
        return;
    gui_cview_cursor(d->view, GLOS_CURSOR_BUSY);
    for (tried = 0, p = d->page; tried <= pages; tried++) {
        if (page_letters(d, p) == 0) {
            long from = tried == 0 && d->hit >= 0 ? (back ? d->hit - 1 : d->hit + 1) : back ? (long)d->nletters : 0, at = -1;
            if (from >= 0)
                at = pdf_text_find(d->letters, d->nletters, needle, (unsigned)from, back, &len);
            if (at >= 0) {
                d->hit = at, d->hit_len = len;
                gui_cview_cursor(d->view, GLOS_CURSOR_ARROW);
                if (p != d->page) {
                    d->page = p;
                    draw_page(d);               /* (which marks it) */
                } else {
                    show_hit(d);
                }
                show_status();
                say("found %s page %u marks=%d", needle, p + 1, d->nmarks);
                return;
            }
        }
        if (tried == 0)
            d->hit = -1, d->sel_a = d->sel_b = -1;
        p = back ? (p ? p - 1 : pages - 1) : (p + 1 < pages ? p + 1 : 0);
    }
    gui_cview_cursor(d->view, GLOS_CURSOR_ARROW);
    d->hit = -1, d->sel_a = d->sel_b = -1;
    unmark(d);
    gui_damage(d->view);
    say("not found %s", needle);
    snprintf(t, sizeof t, GUI_T("\"%s\" was not found in this file."), needle);
    gui_message(win, GUI_T("Find"), t, GUI_MB_OK);
}

static void find(struct pdoc *d)
{
    char what[sizeof needle];
    if (!d || !d->doc)
        return;
    snprintf(what, sizeof what, "%s", needle);
    if (!gui_ask(win, GUI_T("Find"), GUI_T("Find what:"), what, sizeof what) || !what[0] || d != P)
        return;
    if (strcmp(what, needle)) {                 /* (another text: from this page's top) */
        snprintf(needle, sizeof needle, "%s", what);
        d->hit = -1, d->sel_a = d->sel_b = -1;
        unmark(d);
    }
    find_next(d, 0);
}

static void copy_text(struct pdoc *d)
{
    unsigned long n = 0, from = 0, count;
    char *t;
    int some;
    if (!d || !d->doc || page_letters(d, d->page) != 0)
        return;
    if (!d->nletters) {
        gui_set_text(status, GUI_T("This page has no text to copy (it may be a picture of a page)."));
        say("copied 0");
        return;
    }
    some = d->sel_a >= 0 && d->sel_b >= 0 && d->hit >= 0;      /* (the text chosen with the mouse, or the page's) */
    count = d->nletters;
    if (some)
        from = (unsigned long)d->hit, count = d->hit_len;
    if (!(t = pdf_text_utf8(d->letters, (unsigned)from, (unsigned)(from + count), &n)))
        return;
    gui_clip_set(t, n);
    free(t);
    gui_set_text(status, some ? GUI_T("The chosen text was copied.") : GUI_T("The page's text was copied."));
    say("copied %lu", n);
}

/* ---- the outline's pane */

static void outline_on(struct gui_widget *w, int what)
{
    struct pdoc *d = w->win ? w->win->user : NULL;
    struct gui_node *n = gui_tree_get(w);
    unsigned long i = n ? (unsigned long)gui_node_user(n) : 0;
    if (toc_filling || (what != GUI_ON_SELECT && what != GUI_ON_ACTIVATE) || !d || !d->doc || !i || i > d->ntoc)
        return;
    say("outline chose %lu page %ld", i, d->toc[i - 1].page + 1);
    if (d->toc[i - 1].page >= 0)
        go(d, d->toc[i - 1].page);
    else
        gui_set_text(status, GUI_T("This entry leads out of the file."));
}

/* ---- Go to Page */

static struct gui_widget *goto_spin;
static int goto_value;

static void goto_done(struct gui_widget *b, int what)
{
    (void)what;                         /* (the button's own number is b->id) */
    if (b->id == 1)                                /* (read while the dialog is there: gui_modal closes it) */
        goto_value = gui_value(goto_spin);
    gui_end_modal(b->win, b->id == 1 ? GUI_OK : GUI_CANCEL_R);
}

static void go_to(struct pdoc *pd)
{
    struct gui_window *d;
    struct gui_widget *box, *form, *row;
    if (!pd || !pd->doc)
        return;
    d = gui_window(GUI_T("Go to Page"), 220, 0, GUI_W_DIALOG);
    d->owner = win;
    box = gui_vbox(d->root, 6, 8);
    form = gui_form(box);
    goto_spin = gui_spin(gui_row(form, GUI_T("&Page:"), NULL), 1, (int)pdf_pages(pd->doc), (int)pd->page + 1);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), goto_done, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), goto_done, 2)->flags |= GUI_CANCEL;
    gui_focus(goto_spin);
    goto_value = 0;
    if (gui_modal(d) != GUI_OK)
        say("go to left");
    else if (goto_value >= 1 && pd == P)
        go(pd, goto_value - 1);
}

/* ---- View's Keep Session (M4, as Paint's): the files open at the end, in PDF.CFG beside the program: "session 1", a
   file a line ("file PATH", in the order they were opened) and their places ("places " and gui_mdi_save's line); the
   viewer started with no file opens them again, and puts them back in their places if every one was opened. */
static void session_save(void)
{
    char cfg[240], line[1024];
    int i;
    FILE *f;
    snprintf(cfg, sizeof cfg, "%s\\PDF.CFG", home);
    if (!home[0] || !(f = gui_fopen(cfg, "w")))
        return;
    fprintf(f, "session %d\n", session);
    for (i = 0; session && i < gui_mdi_count(area); i++) {
        struct pdoc *d = gui_mdi_at(area, i)->user;
        if (d)
            fprintf(f, "file %s\n", d->path);
    }
    if (session && gui_mdi_count(area) && gui_mdi_save(area, line, sizeof line) > 0)
        fprintf(f, "places %s\n", line);
    fclose(f);
}

static void session_load(int files)
{
    char cfg[240], line[1100], places[1100];
    int want = 0, got = 0;
    FILE *f;
    snprintf(cfg, sizeof cfg, "%s\\PDF.CFG", home);
    if (!home[0] || !(f = gui_fopen(cfg, "r")))
        return;
    places[0] = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "session ", 8))
            session = atoi(line + 8) != 0;
        else if (!strncmp(line, "file ", 5) && files && session && line[5])
            want++, got += open_file(line + 5) == 0;
        else if (!strncmp(line, "places ", 7))
            snprintf(places, sizeof places, "%s", line + 7);
    }
    fclose(f);
    if (files && session && want && got == want && places[0])
        gui_mdi_load(area, places);
    if (files && session && want)
        say("session %d of %d%s", got, want, got == want && places[0] ? " placed" : "");
}

/* ---- commands */

static const char *const kinds[] = { "PDF files|*.PDF", "All files|*.*", NULL };

/* Alt+F4, File's Exit: the session kept (the files open now), then every file closed, the front one first. */
static void closing(struct gui_window *w)
{
    (void)w;
    session_save();
    if (gui_mdi_close_all(area) == 0)
        gui_quit(0);
}

static void command(struct gui_window *w, int id)
{
    static const int steps[] = { 25, 33, 50, 67, 75, 100, 125, 150, 200, 300, 400 };
    struct gui_file_opts o;
    struct pdoc *d = P;
    char p[300];
    int i;
    (void)w;
    switch (id) {
    case C_OPEN:
        memset(&o, 0, sizeof o);
        o.filters = kinds;
        snprintf(p, sizeof p, "%s", d ? d->path : "");
        if (gui_file_dialog_ex(win, GUI_T("Open"), 0, p, sizeof p, &o))
            open_file(p);
        return;
    case C_CLOSE:                               /* (d is gone after these) */
        if (d)
            doc_closing(d->win);
        return;
    case C_EXIT:
        closing(win);
        return;
    case C_SESSION:                             /* View's Keep Session: the files open at the end, opened again */
        session = !session;
        session_save();
        say("session %s", session ? "kept" : "not kept");
        return;
    case C_SELECT:                              /* the mouse chooses text, or moves the page again (in every file) */
        text_tool = !text_tool;
        for (i = 0; i < ndocs; i++) {
            gui_cview_style(docs[i]->view, GUI_CV_CENTRE | GUI_CV_RING | (text_tool ? GUI_CV_TOOLS : 0), 0);   /* (the left
                                                   button: the app's, not the view's pan) */
            docs[i]->over_link = 0;
            pointer_shape(docs[i]);
        }
        say("select text %s", text_tool ? "on" : "off");
        return;
    case C_CONT:                                /* continuous pages, or one at a time */
    case C_TWO:                                 /* ... two side by side (the one or the other: neither) */
        if (d) {
            if (id == C_CONT)
                d->cont = !d->cont, d->two = 0;
            else
                d->two = !d->two, d->cont = 0;
            last_cont = d->cont, last_two = d->two;
        } else if (id == C_CONT) {
            last_cont = !last_cont, last_two = 0;
        } else {
            last_two = !last_two, last_cont = 0;
        }
        say("%s %s", id == C_CONT ? "continuous" : "two pages", (id == C_CONT ? last_cont : last_two) ? "on" : "off");
        if (d && d->doc)
            draw_page(d);
        return;
    }
    if (!d || !d->doc)                          /* (the rest are the active file's) */
        return;
    switch (id) {
    case C_PREV:
        go(d, (long)d->page - (d->two ? 2 : 1));
        break;
    case C_NEXT:
        go(d, (long)d->page + (d->two ? 2 : 1));
        break;
    case C_FIRST:
        go(d, 0);
        break;
    case C_LAST:
        go(d, (long)pdf_pages(d->doc) - 1);
        break;
    case C_GOTO:
        go_to(d);
        break;
    case C_ZOOMIN:
    case C_ZOOMOUT:
        if (id == C_ZOOMIN) {
            for (i = 0; i < 10 && steps[i] <= d->zoom; i++)
                ;
        } else {
            for (i = 10; i > 0 && steps[i] >= d->zoom; i--)
                ;
        }
        d->zoom = steps[i], d->fit = 0;
        draw_page(d);
        break;
    case C_ACTUAL:
        d->zoom = 100, d->fit = 0;
        draw_page(d);
        break;
    case C_FITW:
        d->fit = 1;
        draw_page(d);
        break;
    case C_COPY:
        copy_text(d);
        break;
    case C_FIND:
        find(d);
        break;
    case C_FINDNEXT:
    case C_FINDPREV:
        find_next(d, id == C_FINDPREV);
        break;
    case C_OUTLINE:                             /* the pane folded away, or back (the page fitted again to what is left) */
        gui_split_fold(d->split, gui_split_folded(d->split) == 1 ? 0 : 1);
        if (d->fit)
            draw_page(d);
        break;
    }
}

static void update(struct gui_window *w)
{
    struct pdoc *d = P && P->doc ? P : NULL;
    unsigned pages = d ? pdf_pages(d->doc) : 0;
    gui_command_enable(w, C_CLOSE, d != NULL);
    gui_command_enable(w, C_PREV, d && d->page > 0);
    gui_command_enable(w, C_FIRST, d && d->page > 0);
    gui_command_enable(w, C_NEXT, d && d->page + 1 < pages);
    gui_command_enable(w, C_LAST, d && d->page + 1 < pages);
    gui_command_enable(w, C_GOTO, pages > 1);
    gui_command_enable(w, C_ZOOMIN, d && d->zoom < 400);
    gui_command_enable(w, C_ZOOMOUT, d && d->zoom > 25);
    gui_command_enable(w, C_ACTUAL, d != NULL);
    gui_command_enable(w, C_FITW, d != NULL);
    gui_command_check(w, C_FITW, d && d->fit);
    gui_command_enable(w, C_COPY, d != NULL);
    gui_command_check(w, C_SELECT, text_tool);
    gui_command_check(w, C_CONT, d ? d->cont : last_cont);
    gui_command_check(w, C_TWO, d ? d->two : last_two);
    gui_command_enable(w, C_FIND, d != NULL);
    gui_command_enable(w, C_FINDNEXT, d && needle[0]);
    gui_command_enable(w, C_FINDPREV, d && needle[0]);
    gui_command_enable(w, C_OUTLINE, d && d->ntoc > 0);
    gui_command_check(w, C_OUTLINE, d && d->ntoc && gui_split_folded(d->split) != 1);
    gui_command_check(w, C_SESSION, session);
}

static void build(void)
{
    static const unsigned files[1] = { GLOS_CLIP_FILES };
    struct gui_menubar *bar;
    struct gui_menu *m;
    struct gui_widget *tb;
    win = gui_window(GUI_T("PDF Viewer"), 620, 440, 0);
    gui_window_icon(win, "app-pdf");
    win->on_command = command;
    win->on_update = update;
    win->on_close = closing;
    gui_command(win, C_OPEN, GUI_T("&Open..."), "Ctrl+O", gui_glyph("open"), GUI_T("Open a PDF file"));
    gui_command(win, C_CLOSE, GUI_T("&Close"), "Ctrl+F4", NULL, NULL);
    gui_command(win, C_EXIT, GUI_T("E&xit"), "Alt+F4", NULL, NULL);
    gui_command(win, C_PREV, GUI_T("&Previous Page"), "Ctrl+PgUp", gui_glyph("back"), GUI_T("The page before"));
    gui_command(win, C_NEXT, GUI_T("&Next Page"), "Ctrl+PgDn", gui_glyph("forward"), GUI_T("The next page"));
    gui_command(win, C_FIRST, GUI_T("&First Page"), "Ctrl+Home", NULL, NULL);
    gui_command(win, C_LAST, GUI_T("&Last Page"), "Ctrl+End", NULL, NULL);
    gui_command(win, C_GOTO, GUI_T("&Go to Page..."), "Ctrl+G", NULL, NULL);
    gui_command(win, C_ZOOMIN, GUI_T("Zoom &In"), "Ctrl++", gui_glyph("zoom-in"), GUI_T("Zoom in"));
    gui_command(win, C_ZOOMOUT, GUI_T("Zoom &Out"), "Ctrl+-", gui_glyph("zoom-out"), GUI_T("Zoom out"));
    gui_command(win, C_ACTUAL, GUI_T("&Actual Size"), "Ctrl+1", NULL, NULL);
    gui_command(win, C_FITW, GUI_T("Fit &Width"), "Ctrl+2", NULL, NULL);
    gui_command(win, C_COPY, GUI_T("&Copy"), "Ctrl+C", gui_glyph("copy"), GUI_T("Copy the text chosen, or the page's"));
    gui_command(win, C_SELECT, GUI_T("&Select Text"), "Ctrl+T", gui_glyph("select"),
                GUI_T("The mouse chooses text to copy (else it moves the page)"));
    gui_command(win, C_FIND, GUI_T("&Find..."), "Ctrl+F", gui_glyph("find"), GUI_T("Find text in the file"));
    gui_command(win, C_FINDNEXT, GUI_T("Find &Next"), "F3", NULL, NULL);
    gui_command(win, C_FINDPREV, GUI_T("Find &Previous"), "Shift+F3", NULL, NULL);
    gui_command(win, C_OUTLINE, GUI_T("&Outline"), "F9", NULL, NULL);
    gui_command(win, C_CONT, GUI_T("&Continuous Pages"), "F7", NULL, GUI_T("The pages one under another, scrolled through"));
    gui_command(win, C_TWO, GUI_T("&Two Pages"), "F8", NULL, GUI_T("Two pages side by side, as a book opens"));
    gui_command(win, C_SESSION, GUI_T("&Keep Session"), NULL, NULL, GUI_T("The files open at the end opened again next time"));
    bar = gui_menubar(win);
    m = gui_menu(bar, GUI_T("&File"));
    gui_menu_command(m, C_OPEN);
    gui_menu_command(m, C_CLOSE);
    gui_menu_sep(m);
    gui_menu_command(m, C_EXIT);
    m = gui_menu(bar, GUI_T("&Edit"));
    gui_menu_command(m, C_COPY), gui_menu_command(m, C_SELECT);
    gui_menu_sep(m);
    gui_menu_command(m, C_FIND), gui_menu_command(m, C_FINDNEXT), gui_menu_command(m, C_FINDPREV);
    m = gui_menu(bar, GUI_T("&View"));
    gui_menu_command(m, C_ZOOMIN), gui_menu_command(m, C_ZOOMOUT);
    gui_menu_sep(m);
    gui_menu_command(m, C_ACTUAL), gui_menu_command(m, C_FITW);
    gui_menu_sep(m);
    gui_menu_command(m, C_CONT), gui_menu_command(m, C_TWO), gui_menu_command(m, C_OUTLINE);
    gui_menu_sep(m);
    gui_menu_command(m, C_SESSION);
    m = gui_menu(bar, GUI_T("&Go"));
    gui_menu_command(m, C_PREV), gui_menu_command(m, C_NEXT);
    gui_menu_sep(m);
    gui_menu_command(m, C_FIRST), gui_menu_command(m, C_LAST), gui_menu_command(m, C_GOTO);
    m = gui_menu(bar, GUI_T("&Window"));        /* (M4: the toolkit's: arranging the files, and their list) */
    help_about.size = sizeof help_about;        /* (Help: the toolkit's menu and About box; parity plan S7) */
    help_about.name = GUI_T("PDF Viewer");
    help_about.description = GUI_T("PDF files read by GLOS's own reader: their pages fitted or zoomed, one under "
                                   "another or two side by side, their outline, their text found and copied.");
    help_about.copyright = GUI_T(GLOS_ABOUT_COPYRIGHT);
    help_about.licence = GUI_T(GLOS_ABOUT_LICENCE);
    help_about.credits = help_credits;
    gui_help_menu(bar, &help_about);
    tb = gui_toolbar(win);
    gui_toolbar_command(tb, C_OPEN);
    gui_toolbar_sep(tb);
    gui_toolbar_command(tb, C_PREV), gui_toolbar_command(tb, C_NEXT);
    gui_toolbar_sep(tb);
    gui_toolbar_command(tb, C_ZOOMOUT), gui_toolbar_command(tb, C_ZOOMIN);
    gui_toolbar_sep(tb);
    gui_toolbar_command(tb, C_FIND);
    area = gui_mdi(win->root);                  /* (M4: each file a child; one maximised: as before M4) */
    gui_grow(area, 1);
    gui_mdi_style(area, GUI_MDI_OWN_TITLE);     /* ("PDF Viewer", as its title always was: the status bar names the
                                                   file) */
    gui_mdi_menu(area, m);
    gui_on(area, area_on, 0);
    gui_drop_target(win->root, files, 1, GLOS_DND_COPY, dropped);
    win->focus = area;
    status = gui_status(win);
}

int main(int argc, char **argv)
{
    const char *first = NULL;
    int i;
    if (gui_init(argc, argv) != 0) {
        printf("PDF no GLOS\n");
        return 1;
    }
    for (i = 1; i < argc; i++)
        if (argv[i][0] != '-')
            first = argv[i];
    {                                           /* its own folder, as DOS writes it: PDF.CFG's place (Paint's) */
        char *q;
        snprintf(home, sizeof home, "%s", argv[0]);
        for (q = home; *q; q++)
            *q = *q == '/' ? '\\' : (*q >= 'a' && *q <= 'z') ? (char)(*q - 32) : *q;
        if ((q = strrchr(home, '\\')) != NULL)
            *q = 0;
        else
            home[0] = 0;
    }
    docs_max = docs_allowed();
    pdf_draw_jpeg(a_jpeg);
    pdf_font_faces(a_face);
    reader = glos_lock();                       /* (the reader's: the window's thread and the one drawing ahead) */
    build();
    gui_idle(cont_tick, NULL, 100);             /* (continuous pages: the page shown follows the scrolling) */
    session_load(0);                            /* (View's Keep Session, as it was left) */
    show_status();
    gui_show(win, 1);
    gui_on_open(handed);                        /* (M4: files handed to this viewer while it runs) */
    if (first)
        open_file(first);
    else
        session_load(1);                        /* (started bare: the session's files, if one is kept) */
    gui_run();
    while (ndocs) {                             /* (any the window's going left: its views are gone by now) */
        struct pdoc *d = docs[ndocs - 1];
        forget(d);
        free(d);
    }
    printf("PDF end\n");
    return 0;
}
