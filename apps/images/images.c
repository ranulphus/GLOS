/* IMAGES: GLOS's image viewer (PRD §10.6; docs/milestones-m9.md step D).
 * PNG, JPEG, BMP, GIF (its first frame), TGA and PNM through stb_image
 * (third_party/stb: a parser, in ring 3, as PRD D19 has it), and PCX, the
 * DOS era's own, here, shown in the toolkit's image view (toolkit 2, C10).
 * Fitted to the window (never enlarged) or at a zoom,
 * the next and the previous picture in the folder a key away; dithered to
 * the palette on an 8-bit desktop by the 2D library.
 *
 *   IMAGES [FILE]
 *
 * Keys: PgDn, PgUp the next, previous; F fitted; 1 actual size; + and -
 * zoom; the arrows move about a picture bigger than the window; T the
 * filmstrip (the folder's pictures along the bottom, small).
 *
 * Several pictures at once (the toolkit's MDI, docs/v1/toolkit-parity-plan.md 5, step M5): each is a child window in
 * the MDI area (struct idoc: its picture, its fit and zoom, its slideshow, its place in the filmstrip), the first one
 * maximised, so that one picture is Images' window as before ("A.PNG - Images"). Open, a file dropped on the window
 * and one handed over (gui_on_open: Files' Open of a picture) each make a child; a picture already open is shown;
 * PgDn, PgUp, the filmstrip and the slideshow change the picture of the child they act in. The toolbar, the menus,
 * the status bar, the filmstrip (the window's own, along its foot) and full screen act on the active one. Ctrl+F6 and
 * Ctrl+Tab the next picture, Ctrl+F4 (File's Close) closes one, the Window menu arranges them; the last one closed
 * leaves the window empty. View's Keep Session keeps the pictures open at the end and their places (gui_mdi_save) in
 * IMAGES.CFG beside the program: started with no file, Images opens them again.
 * "IMAGES ..." lines on stdout (the suite's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <glos/gui.h>

#include "../shared/glosabout.h"
#include "../shared/picfile.h"
#include "../shared/thumbs.h"

enum { C_OPEN = 1, C_NEXT, C_PREV, C_EXIT, C_FIT, C_ACTUAL, C_IN, C_OUT, C_LEFT, C_RIGHT, C_ACROSS, C_OVER,
       C_DETAILS, C_SLIDES, C_FULL, C_EDIT, C_STRIP, C_CLOSE, C_SESSION };

static const int zooms[] = { 125, 250, 500, 1000, 2000, 4000, 8000 };   /* tenths of a per cent */

#define DOCS_MAX 16                     /* the pictures open at most (fewer on a PC with less memory: docs_allowed) */

/* A picture open: an MDI child (its window's user). What was Images' one picture before M5. */
struct idoc {
    struct gui_window *win;
    struct gui_widget *view;
    unsigned *px;                       /* 00RRGGBBh */
    int w, h;
    int turned;                         /* turned or flipped since it was read (turn) */
    char path[260], kind[8];
    int fit, zoom;                      /* zoom: an index into zooms when not fitted */
    int sliding;                        /* its slideshow runs (slideshow) */
    int strip_first;                    /* its place in the filmstrip (the row's leftmost) */
};

static struct gui_window *win;
static struct gui_widget *area, *status;        /* (M5: the MDI area, where the pictures are) */
static struct idoc *P;                  /* the active picture (the area's active child), or NULL: none open */
static struct idoc *docs[DOCS_MAX];     /* the pictures open, in the order opened */
static int ndocs, docs_max = DOCS_MAX, nsliding;
static struct gui_window *full;         /* the picture alone on the whole screen (fullscreen), or NULL */
static struct gui_widget *full_view;
static char home[260];                  /* where IMAGES.EXE is: PAINT.EXE is beside it, and IMAGES.CFG */
static int session;                     /* View's Keep Session */
static struct gui_menu *view_menu;

static void status_line(void);
static void strip_sync(void);
static void cfg_save(void);

static void say_pic(const char *what, const struct idoc *d)
{
    char name[128];
    printf("IMAGES %s %s %d\n", what, d ? gui_dos_text(gui_path_name(d->path), name, sizeof name) : "none", ndocs);
    fflush(stdout);
}

/* The file read and made pixels: 0, or -1 (said why). */
static int decode(const char *path, unsigned **px, int *w, int *h, char *kind, int room)
{
    unsigned char *d;
    size_t n = 0;
    *px = NULL;
    if (!(d = pic_read_all(path, &n))) {
        gui_message(win, GUI_T("Images"), GUI_T("The file isn't there."), GUI_MB_OK);
        return -1;
    }
    *px = pic_decode(d, n, path, w, h, kind, room, GUI_DARK);
    free(d);
    if (!*px) {
        char t[300], name[128];
        snprintf(t, sizeof t, GUI_T("%s isn't a picture Images can show."),
                 gui_dos_text(gui_path_name(path), name, sizeof name));
        gui_message(win, GUI_T("Images"), t, GUI_MB_OK);
        return -1;
    }
    return 0;
}

/* d shows the picture px read from path (taken over). */
static void show_pic(struct idoc *d, unsigned *px, int w, int h, const char *kind, const char *path)
{
    char name[128];
    free(d->px);
    d->px = px, d->w = w, d->h = h;
    d->turned = 0;
    snprintf(d->kind, sizeof d->kind, "%s", kind);
    snprintf(d->path, sizeof d->path, "%s", path);
    gui_image_view_set(d->view, d->px, d->w, d->h, d->w);      /* (the view shows the new one from its corner) */
    gui_cview_scroll(d->view, 0, 0);
    if (full_view && d == P) {
        gui_image_view_set(full_view, d->px, d->w, d->h, d->w);
        gui_cview_zoom(full_view, 0);
        gui_damage(full_view);
    }
    gui_title(d->win, gui_dos_text(gui_path_name(path), name, sizeof name));       /* ("A.PNG - Images" maximised) */
    printf("IMAGES open %s %dx%d %s\n", path, w, h, d->kind);
    fflush(stdout);
    gui_damage(d->view);
    if (d == P) {
        status_line();
        strip_sync();
    }
}

static int load(struct idoc *d, const char *path)       /* another picture in d (the next, the strip's) */
{
    unsigned *px;
    int w = 0, h = 0;
    char kind[8] = "";
    if (decode(path, &px, &w, &h, kind, sizeof kind) != 0)
        return -1;
    show_pic(d, px, w, h, kind, path);
    return 0;
}

/* The next (1) or previous (-1) picture in d's folder, by name. */
static void step(struct idoc *d, int by)
{
    char dir[260], next[260];
    struct gui_dirent *e;
    int n, i, at = -1, k;
    if (!d || !d->path[0])
        return;
    snprintf(dir, sizeof dir, "%s", d->path);
    gui_path_up(dir);
    if ((n = gui_dir_read(dir, &e)) <= 0)
        return;
    for (i = 0; i < n; i++)
        if (!e[i].dir && !strcmp(e[i].name, gui_path_name(d->path)))
            at = i;
    for (k = 1; k <= n; k++) {
        i = ((at < 0 ? 0 : at) + by * k + n * 2) % n;
        if (!e[i].dir && pic_is_picture(e[i].name)) {
            gui_path_join(next, sizeof next, dir, e[i].name);
            free(e);
            load(d, next);
            return;
        }
    }
    free(e);
}

/* ---- Open's preview: the chosen picture made small, its size and type under it. A picture of more than 512 K
   pixels is only described (decoding one at each step down the list would keep a 486 waiting). */

#define THUMB_MAX (512L * 1024)

static struct {
    char path[260];
    unsigned *px;                       /* the small copy (NULL: none) */
    int w, h;                           /* its size */
    int iw, ih;                         /* the picture's (0: not a picture) */
    char kind[8];
} thumb;

static void make_thumb(const char *path, int room_w, int room_h)
{
    unsigned char *d;
    size_t n = 0;
    int w = 0, h = 0, x, y;
    unsigned *px;
    free(thumb.px);
    memset(&thumb, 0, sizeof thumb);
    snprintf(thumb.path, sizeof thumb.path, "%s", path);
    if (!(d = pic_read_all(path, &n)))
        return;
    if (strcmp(pic_ext(path), "PCX") && pic_info(d, n, &w, &h)) {
        thumb.iw = w, thumb.ih = h;
        snprintf(thumb.kind, sizeof thumb.kind, "%s", pic_ext(path));
        if ((long)w * h > THUMB_MAX) {
            free(d);
            return;
        }
    }
    px = pic_decode(d, n, path, &w, &h, thumb.kind, sizeof thumb.kind, GUI_DARK);
    free(d);
    if (!px)
        return;
    thumb.iw = w, thumb.ih = h;
    thumb.w = w, thumb.h = h;                   /* (made smaller to fit, never larger) */
    if (thumb.w > room_w)
        thumb.h = (int)((long)thumb.h * room_w / thumb.w), thumb.w = room_w;
    if (thumb.h > room_h)
        thumb.w = (int)((long)thumb.w * room_h / thumb.h), thumb.h = room_h;
    if (thumb.w < 1)
        thumb.w = 1;
    if (thumb.h < 1)
        thumb.h = 1;
    thumb.px = malloc((size_t)thumb.w * (size_t)thumb.h * sizeof *thumb.px);
    for (y = 0; thumb.px && y < thumb.h; y++)   /* (each pixel the mean of the ones it covers) */
        for (x = 0; x < thumb.w; x++) {
            int y0 = (int)((long)y * h / thumb.h), y1 = (int)((long)(y + 1) * h / thumb.h);
            int x0 = (int)((long)x * w / thumb.w), x1 = (int)((long)(x + 1) * w / thumb.w), i, j;
            unsigned long r = 0, g = 0, b = 0, k;
            if (y1 <= y0)
                y1 = y0 + 1;
            if (x1 <= x0)
                x1 = x0 + 1;
            for (j = y0; j < y1; j++)
                for (i = x0; i < x1; i++) {
                    unsigned c = px[(size_t)j * (size_t)w + (size_t)i];
                    r += c >> 16 & 255, g += c >> 8 & 255, b += c & 255;
                }
            k = (unsigned long)(y1 - y0) * (unsigned long)(x1 - x0);
            thumb.px[(size_t)y * (size_t)thumb.w + (size_t)x] = (unsigned)(r / k << 16 | g / k << 8 | b / k);
        }
    free(px);
}

static void preview(struct gui_widget *pane, struct gfx_surface *s, const char *path, void *ctx)
{
    int room_h = pane->r.h - 30;
    char t[48];
    (void)ctx;
    if (!pic_is_picture(gui_path_name(path)))
        return;
    if (strcmp(thumb.path, path) != 0)
        make_thumb(path, pane->r.w - 8, room_h);
    if (thumb.px)
        gfx_image(s, pane->r.x + (pane->r.w - thumb.w) / 2, pane->r.y + 4 + (room_h - thumb.h) / 2, thumb.px, thumb.w,
                  thumb.h, (unsigned)thumb.w);
    if (thumb.iw) {
        snprintf(t, sizeof t, "%d x %d %s", thumb.iw, thumb.ih, thumb.kind);
        gui_draw_text(s, pane->r.x + 6, pane->r.y + pane->r.h - 20, gui_font, t, GUI_FIELD_TEXT);
    }
}

static const char *const filters[] = { GUI_N("Pictures|*.PNG;*.JPG;*.BMP;*.GIF;*.TGA;*.PNM;*.PPM;*.PGM;*.PCX"),
                                        GUI_N("All files|*.*"), NULL };
static struct gui_file_opts file_opts = { filters, 0, NULL, 0, NULL, 0, preview, NULL };

/* ---- showing */

static int scale_of(const struct idoc *d)       /* the size shown, in tenths of a per cent */
{
    int num, den;
    if (!d || !d->px)
        return 1000;
    if (!d->fit)
        return zooms[d->zoom];
    gui_cview_get_scale(d->view, &num, &den);
    return den > 0 ? (int)((long)num * 1000 / den) : 1000;
}

static void status_line(void)           /* the active picture's */
{
    char t[200], name[128];
    if (!P || !P->px) {
        gui_set_text(status, GUI_T("No picture"));
        return;
    }
    snprintf(t, sizeof t, "%s   %d x %d   %s   %d%%%s", gui_dos_text(gui_path_name(P->path), name, sizeof name), P->w,
             P->h, P->kind,
             (scale_of(P) + 5) / 10, P->fit ? " (fitted)" : "");
    if (P->sliding)
        snprintf(t + strlen(t), sizeof t - strlen(t), "   %s", GUI_T("Slideshow"));
    gui_set_text(status, t);
}

/* (M5) The status line again once the windows have been drawn: a picture's window new, or of another size, is laid
   out only as it is drawn, and a fitted picture's scale is known only then. */
static void status_tick(void *arg)
{
    (void)arg;
    gui_idle(status_tick, NULL, 0);
    status_line();
}

static void status_soon(void) { gui_idle(status_tick, NULL, 10); }

static void doc_resized(struct gui_window *w)  /* (arranged, maximised, restored; the filmstrip shown or hidden) */
{
    if (w->user && w->user == P && P->fit)
        status_soon();
}

static void changed(struct idoc *d)     /* the view at the scale asked for, from its corner; the status line */
{
    if (d->fit)
        gui_cview_zoom(d->view, 0);
    else
        gui_cview_scale(d->view, zooms[d->zoom], 1000);
    gui_cview_scroll(d->view, 0, 0);
    if (d == P)
        status_line();
    gui_damage(d->view);
}

/* ---- turned and flipped (phase E): the picture in memory, a quarter turn right (1) or left (-1), flipped left to
   right (2) or top to bottom (3). What is shown, not the file: saving a picture is Paint's (docs/v1/apps/paint.md). */
static void turn(struct idoc *d, int how)
{
    int w, h, nw, nh, x, y;
    unsigned *n;
    if (!d || !d->px)
        return;
    w = d->w, h = d->h, nw = how == 1 || how == -1 ? h : w, nh = how == 1 || how == -1 ? w : h;
    if (!(n = malloc((size_t)nw * (size_t)nh * sizeof *n))) {
        gui_message(win, GUI_T("Images"), GUI_T("There isn't the memory to turn this picture."), GUI_MB_OK);
        return;
    }
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            unsigned c = d->px[(size_t)y * w + x];
            switch (how) {
            case 1: n[(size_t)x * nw + (h - 1 - y)] = c; break;
            case -1: n[(size_t)(w - 1 - x) * nw + y] = c; break;
            case 2: n[(size_t)y * nw + (w - 1 - x)] = c; break;
            default: n[(size_t)(h - 1 - y) * nw + x] = c; break;
            }
        }
    gui_image_view_set(d->view, n, nw, nh, nw);
    if (full_view && d == P) {
        gui_image_view_set(full_view, n, nw, nh, nw);
        gui_cview_zoom(full_view, 0);
        gui_damage(full_view);
    }
    free(d->px);
    d->px = n, d->w = nw, d->h = nh;
    d->turned = 1;
    printf("IMAGES turned %s %dx%d\n", how == 1 ? "right" : how == -1 ? "left" : how == 2 ? "across" : "over", nw, nh);
    fflush(stdout);
    changed(d);
}

/* ---- the picture's details (phase E): what it is and where, its size in pixels and in bytes, when it was
   last written, how large it is shown. */
static void details_ok(struct gui_widget *b, int what)
{
    (void)what;
    gui_end_modal(b->win, 1);
}

static void details(struct idoc *pd)
{
    struct gui_window *d;
    struct gui_widget *box, *form, *row;
    struct gui_dirent e;
    char t[160], name[128], dir[260];
    if (!pd || !pd->px)
        return;
    d = gui_window(GUI_T("Details"), 300, 0, GUI_W_DIALOG);
    d->owner = win;
    box = gui_vbox(d->root, 6, 8);
    form = gui_form(box);
    gui_label(gui_row(form, GUI_T("Name:"), NULL), gui_dos_text(gui_path_name(pd->path), name, sizeof name));
    snprintf(dir, sizeof dir, "%s", pd->path);
    gui_path_up(dir);
    gui_label(gui_row(form, GUI_T("Where:"), NULL), dir);
    gui_label(gui_row(form, GUI_T("Kind:"), NULL), pd->kind);
    snprintf(t, sizeof t, pd->turned ? GUI_T("%d x %d pixels (turned here)") : GUI_T("%d x %d pixels"), pd->w, pd->h);
    gui_label(gui_row(form, GUI_T("Size:"), NULL), t);
    if (gui_stat(pd->path, &e) == 0) {
        snprintf(t, sizeof t, GUI_T("%lu bytes"), e.size);
        gui_label(gui_row(form, GUI_T("File:"), NULL), t);
        snprintf(t, sizeof t, "%04u-%02u-%02u %02u:%02u", (e.date >> 9) + 1980, (e.date >> 5) & 15, e.date & 31,
                 e.time >> 11, (e.time >> 5) & 63);
        gui_label(gui_row(form, GUI_T("Modified:"), NULL), t);
    }
    snprintf(t, sizeof t, pd->fit ? GUI_T("%d%% (fitted)") : "%d%%", (scale_of(pd) + 5) / 10);
    gui_label(gui_row(form, GUI_T("Shown at:"), NULL), t);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), details_ok, 1)->flags |= GUI_DEFAULT | GUI_CANCEL;
    printf("IMAGES details %s\n", pd->path);
    fflush(stdout);
    gui_modal(d);                               /* (which closes it) */
}

/* ---- the slideshow (phase E): the folder's next picture every few seconds, round and round, until it is
   turned off (S again, Esc) or another picture is asked for by hand. (M5: each picture's own; one clock steps
   every picture whose slideshow runs.) */
#define SLIDE_MS 4000

static void slide_tick(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < ndocs; i++)
        if (docs[i]->sliding)
            step(docs[i], 1);
}

static void slideshow(struct idoc *d, int on)
{
    if (!d || on == d->sliding)
        return;
    d->sliding = on;
    nsliding += on ? 1 : -1;
    if (nsliding == (on ? 1 : 0))               /* (the clock: on with the first, off with the last) */
        gui_idle(slide_tick, NULL, on ? SLIDE_MS : 0);
    printf("IMAGES slideshow %s\n", on ? "on" : "off");
    fflush(stdout);
    if (d == P) {
        gui_command_check(win, C_SLIDES, on);
        status_line();
    }
}

/* ---- full screen (phase E): the picture alone on the whole screen, fitted: a second window, bare, shown full
   (GLOS takes its task bar away while that window has the keyboard). Esc, F11 or Enter comes back; the keys
   that go to the next picture, turn it and run the slideshow are the same there (the active picture's). */
#define K_F11 0x57                      /* (the menu's own shortcut in the main window: sdk/gui/menu.c) */

static int key(struct gui_window *w, struct gui_ev *e);
static int full_event(struct gui_widget *w, struct gui_ev *e, int x, int y);
static void full_closed(struct gui_window *w);

static void fullscreen(int on)
{
    struct gui_window *f = full;
    int sw = 640, sh = 480;
    if (on == (full != NULL) || (on && (!P || !P->px)))
        return;
    printf("IMAGES full %s\n", on ? "on" : "off");
    fflush(stdout);
    if (!on) {
        full = NULL, full_view = NULL;
        gui_close_later(f);                     /* (its own key may be what closes it) */
        return;
    }
    gui_screen_size(&sw, &sh);
    full = gui_window(GUI_T("Images"), sw, sh, GUI_W_BARE);
    full_view = gui_image_view(gui_vbox(full->root, 0, 0));
    gui_grow(full_view->parent, 1);
    gui_grow(full_view, 1);
    full->focus = full_view;
    full->on_close = full_closed;
    gui_cview_on_event(full_view, full_event);
    gui_image_view_set(full_view, P->px, P->w, P->h, P->w);
    gui_show(full, 1);
    glos_show(full->id, GLOS_WS_FULL);
}

static int full_event(struct gui_widget *w, struct gui_ev *e, int x, int y)
{
    (void)w, (void)x, (void)y;
    if (e->type != GUI_EV_KEY)
        return 0;
    if ((e->key == GUI_K_ESC && !(P && P->sliding)) || e->key == K_F11 || e->key == GUI_K_ENTER) {
        fullscreen(0);
        return 1;
    }
    return key(win, e);
}

static void full_closed(struct gui_window *w)   /* (closed by GLOS: Alt+F4, the task list) */
{
    (void)w;
    fullscreen(0);
}

/* ---- the filmstrip (phase E; docs/v1/apps/paint.md): the folder's pictures in a row along the window's bottom
   edge, each half the size of a kept thumbnail (apps/shared/thumbs.c: Files' own, so a folder Files has shown as
   thumbnails is here at once, and the other way). The one shown is framed; a press on another shows it; the wheel
   moves the row. They are made one at a time on a worker's thread, those in the row first, then those beside it;
   STRIP_KEEP of them are kept in memory, the farthest from the one shown going first. View's Filmstrip (T)
   shows and hides it, and IMAGES.CFG beside the program keeps which. (M5: the window's one strip, the active
   picture's folder: its thumbnails kept once whatever is open; each picture keeps its own place in it.) */
#define STRIP_PIC (GUI_THUMB / 2)
#define STRIP_CELL (STRIP_PIC + 8)
#define STRIP_H (STRIP_PIC + 11)
#define STRIP_KEEP 160

struct spic {
    unsigned *px;
    short w, h;
    char state;                         /* 0 not looked at; 1 being made; 2 made; 3 none (not a picture after all) */
};

static struct {
    struct gui_widget *w;
    struct gui_menu *menu;              /* View, for the item's mark */
    int on;
    char dir[260];
    struct gui_dirent *e;               /* the folder's pictures (by their names' ends), in the folder's order */
    struct spic *t;
    int n, cur, first, kept;            /* cur: the one shown (-1: none of them); first: the leftmost in the row */
    int gen;                            /* which listing: one made for an older listing is nobody's */
    int busy, ticking, trimmed;
} strip;
static int strip_want = -1;             /* (M5) the place the active picture had in the row, given back once its folder
                                           is listed (strip_sync); -1: none */

struct smake {
    int gen, i, w, h, made;
    char path[300];
    struct gui_dirent e;
    unsigned *px;
};

static void strip_next(void *arg);

/* How many are whole in the row. (By the window's width, which the strip has all of: its own is not known until
   the window has been laid out again, and the first is made before that.) */
static int strip_fits(void) { return win && win->w >= 8 + STRIP_CELL ? (win->w - 8) / STRIP_CELL : 1; }

static void strip_free(void)
{
    int i;
    for (i = 0; i < strip.n; i++)
        free(strip.t[i].px);
    free(strip.t);
    free(strip.e);
    strip.t = NULL, strip.e = NULL;
    strip.n = strip.kept = strip.first = 0;
    strip.cur = -1;
    strip.dir[0] = 0;
    strip.gen++;
}

static void strip_show_cur(void)        /* the row moved so that the one shown is in it, with one either side */
{
    int fits = strip_fits();
    if (strip.cur >= 0) {
        if (strip.cur - 1 < strip.first)
            strip.first = strip.cur - 1;
        if (strip.cur + 1 >= strip.first + fits)
            strip.first = strip.cur + 2 - fits;
    }
    if (strip.first > strip.n - fits)
        strip.first = strip.n - fits;
    if (strip.first < 0)
        strip.first = 0;
}

/* The picture shown has changed (load), another picture is the active one, or the strip has just been shown: its
   folder listed if it is another, the picture found in it. */
static void strip_sync(void)
{
    char dir[260];
    struct gui_dirent *e = NULL;
    int n, i, k = 0;
    if (!strip.on || !strip.w || !P || !P->path[0])
        return;
    snprintf(dir, sizeof dir, "%s", P->path);
    gui_path_up(dir);
    if (strcmp(dir, strip.dir) != 0) {
        strip_free();
        n = gui_dir_read(dir, &e);
        for (i = 0; i < n; i++)
            if (!e[i].dir && pic_is_picture(e[i].name))
                e[k++] = e[i];
        strip.e = e, strip.n = k;
        if (!(strip.t = calloc((size_t)k + 1, sizeof *strip.t)))
            abort();
        snprintf(strip.dir, sizeof strip.dir, "%s", dir);
    }
    if (strip_want >= 0)
        strip.first = strip_want, strip_want = -1;
    strip.cur = -1;
    for (i = 0; i < strip.n; i++)
        if (!strcmp(strip.e[i].name, gui_path_name(P->path)))
            strip.cur = i;
    strip_show_cur();
    gui_damage(strip.w);
    if (!strip.ticking) {
        strip.ticking = 1;
        gui_idle(strip_next, NULL, 250);
    }
    strip_next(NULL);
}

static unsigned *halve(const unsigned *px, int w, int h, int *pw, int *ph)     /* each pixel the mean of four */
{
    int hw = (w + 1) / 2, hh = (h + 1) / 2, x, y;
    unsigned *out = malloc((size_t)hw * (size_t)hh * sizeof *out);
    for (y = 0; out && y < hh; y++)
        for (x = 0; x < hw; x++) {
            unsigned r = 0, g = 0, b = 0, k = 0;
            int i, j;
            for (j = y * 2; j < y * 2 + 2 && j < h; j++)
                for (i = x * 2; i < x * 2 + 2 && i < w; i++) {
                    unsigned c = px[j * w + i];
                    r += c >> 16 & 255, g += c >> 8 & 255, b += c & 255, k++;
                }
            out[y * hw + x] = r / k << 16 | g / k << 8 | b / k;
        }
    *pw = hw, *ph = hh;
    return out;
}

static void strip_work(struct gui_task *t, void *arg)
{
    struct smake *m = arg;
    unsigned *px;
    int w = 0, h = 0;
    (void)t;
    if (!strip.trimmed) {                       /* (once a run, before the first is made) */
        strip.trimmed = 1;
        thumb_trim();
    }
    if ((px = thumb_make(m->path, &m->e, &w, &h, &m->made)) != NULL) {
        m->px = halve(px, w, h, &m->w, &m->h);
        free(px);
    }
}

static void strip_done(struct gui_window *owner, void *arg, int cancelled)
{
    struct smake *m = arg;
    (void)owner, (void)cancelled;
    strip.busy = 0;
    if (m->gen == strip.gen && m->i < strip.n && strip.t[m->i].state == 1) {
        struct spic *t = &strip.t[m->i];
        if (m->px) {
            t->px = m->px, t->w = (short)m->w, t->h = (short)m->h, t->state = 2;
            m->px = NULL;
            strip.kept++;
            printf("IMAGES strip %s %dx%d\n", m->e.name, t->w, t->h);  /* (made now or kept from before: Files'
                                                   own script has both; here it depends on who looked first) */
        } else {
            t->state = 3;
            printf("IMAGES strip none %s\n", m->e.name);
        }
        fflush(stdout);
        if (strip.w)
            gui_damage(strip.w);
    }
    free(m->px);
    free(m);
    strip_next(NULL);
}

static void strip_next(void *arg)
{
    int fits, k, i = -1;
    struct smake *m;
    (void)arg;
    if (!strip.on || !strip.n) {
        if (strip.ticking)
            gui_idle(strip_next, NULL, 0);
        strip.ticking = 0;
        return;
    }
    if (strip.busy)
        return;
    fits = strip_fits() + 1;
    for (k = 0; k < fits && i < 0; k++)         /* those in the row, */
        if (strip.first + k < strip.n && !strip.t[strip.first + k].state)
            i = strip.first + k;
    for (k = 1; k <= fits && i < 0; k++) {      /* then a row's worth after it and before it */
        if (strip.first + fits - 1 + k < strip.n && !strip.t[strip.first + fits - 1 + k].state)
            i = strip.first + fits - 1 + k;
        else if (strip.first - k >= 0 && !strip.t[strip.first - k].state)
            i = strip.first - k;
    }
    if (i < 0)
        return;
    while (strip.kept >= STRIP_KEEP) {          /* (room: the farthest from the one to be made goes) */
        int far = -1, j;
        for (j = 0; j < strip.n; j++)
            if (strip.t[j].state == 2 && (far < 0 || abs(j - i) > abs(far - i)))
                far = j;
        if (far < 0 || abs(far - i) <= fits * 2)
            break;
        free(strip.t[far].px);
        strip.t[far].px = NULL, strip.t[far].state = 0;
        strip.kept--;
    }
    if (!(m = calloc(1, sizeof *m)))
        return;
    m->gen = strip.gen, m->i = i, m->e = strip.e[i];
    gui_path_join(m->path, sizeof m->path, strip.dir, strip.e[i].name);
    strip.t[i].state = 1;
    strip.busy = 1;
    if (!gui_task_start(NULL, NULL, strip_work, m, strip_done, 0)) {    /* (no threads: made here) */
        strip_work(NULL, m);
        strip_done(NULL, m, 0);
    }
}

static void strip_draw(struct gui_widget *w, struct gfx_surface *s)
{
    int i, fits = strip_fits() + 1;
    gfx_fill(s, w->r.x, w->r.y, w->r.w, w->r.h, GUI_DARK);
    gfx_fill(s, w->r.x, w->r.y, w->r.w, 1, GUI_LINE);
    for (i = strip.first; i < strip.n && i < strip.first + fits; i++) {
        const struct spic *t = &strip.t[i];
        int x = w->r.x + 4 + (i - strip.first) * STRIP_CELL, y = w->r.y + 5;
        if (t->px)
            gfx_image(s, x + 4 + (STRIP_PIC - t->w) / 2, y + (STRIP_PIC - t->h) / 2, t->px, t->w, t->h, (unsigned)t->w);
        else
            gfx_frame(s, x + 4 + STRIP_PIC / 4, y + STRIP_PIC / 4, STRIP_PIC / 2, STRIP_PIC / 2, GUI_LINE);
        if (i == strip.cur) {                   /* (a light line and the theme's mark: one of them shows on any
                                                   backdrop) */
            gfx_frame(s, x + 1, y - 3, STRIP_PIC + 6, STRIP_PIC + 6, GUI_CHOSEN_TEXT);
            gfx_frame(s, x + 2, y - 2, STRIP_PIC + 4, STRIP_PIC + 4, GUI_CHOSEN);
        }
    }
}

static int strip_event(struct gui_widget *w, struct gui_ev *e)
{
    if (e->type == GUI_EV_PRESS && e->button == 1) {
        int i = strip.first + (e->x - w->r.x - 4) / STRIP_CELL;
        if (P && e->x >= w->r.x + 4 && i >= 0 && i < strip.n && i != strip.cur) {
            char p[300];
            gui_path_join(p, sizeof p, strip.dir, strip.e[i].name);
            slideshow(P, 0);
            load(P, p);
        }
        return 1;
    }
    if (e->type == GUI_EV_WHEEL) {
        int fits = strip_fits();
        strip.first -= e->wheel * 2;
        if (strip.first > strip.n - fits)
            strip.first = strip.n - fits;
        if (strip.first < 0)
            strip.first = 0;
        gui_damage(w);
        strip_next(NULL);
        return 1;
    }
    return 0;
}

static void strip_set(int on)
{
    strip.on = on;
    gui_menu_check(strip.menu, C_STRIP, on);
    gui_visible(strip.w, on);
    gui_relayout(win);
    if (on)
        strip_sync();
    else
        strip_free();
    printf("IMAGES filmstrip %s\n", on ? "on" : "off");
    fflush(stdout);
}

/* ---- the pictures: each an MDI child; one opened, the active one, one closed */

static int view_event(struct gui_widget *w, struct gui_ev *e, int x, int y);
static void doc_closing(struct gui_window *w);

/* Another picture is the active one (the area's GUI_ON_SELECT; NULL: the last has gone): the toolbar, the menus, the
   status bar, the filmstrip and full screen are its from now on. */
static void point_at(struct idoc *n)
{
    struct idoc *was = P;
    if (was)
        was->strip_first = strip.first;
    P = n;
    if (n)                                      /* (its place in the strip, where it was: strip_sync keeps it if the
                                                   one shown is in sight there) */
        strip_want = n->strip_first;
    gui_command_check(win, C_SLIDES, n && n->sliding);
    status_line();
    if (n)
        status_soon();
    strip_sync();
    if (full_view && n && n->px) {
        gui_image_view_set(full_view, n->px, n->w, n->h, n->w);
        gui_cview_zoom(full_view, 0);
        gui_damage(full_view);
    } else if (full && !n) {
        fullscreen(0);
    }
    say_pic("picture", n);
}

static void area_on(struct gui_widget *w, int what)
{
    struct gui_window *c = gui_mdi_active(w);
    struct idoc *n = c ? c->user : NULL;
    if (what == GUI_ON_SELECT && n != P)
        point_at(n);
}

/* The PC's memory: one picture for each 4 MB of it, 2 to DOCS_MAX (a picture's pixels, four bytes each, and its
   window's: a 640x480 photograph is 1.2 MB, its window's some 0.2 to 1 MB more; an 8 MB 486 has two). */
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

/* A picture opened in a child of its own (Open, a drop, a hand-off, the session, IMAGES FILE), maximised if it is the
   only one (Images' window as before M5), else as the others are; one open already is shown. 0, or -1. */
static int open_pic(const char *path)
{
    struct idoc *d;
    unsigned *px;
    int w = 0, h = 0, i, cw, ch;
    char kind[8] = "", t[300], name[128];
    for (i = 0; i < ndocs; i++)                 /* (open already: that one shown) */
        if (!strcasecmp(docs[i]->path, path)) {
            gui_mdi_activate(docs[i]->win);
            printf("IMAGES shown %s\n", path);
            fflush(stdout);
            return 0;
        }
    if (ndocs >= docs_max) {
        snprintf(t, sizeof t, GUI_T("%d pictures are open, as many as this PC's memory allows. Close one to open %s."),
                 ndocs, gui_dos_text(gui_path_name(path), name, sizeof name));
        printf("IMAGES refused %s full\n", path);
        fflush(stdout);
        gui_message(win, GUI_T("Images"), t, GUI_MB_OK);
        return -1;
    }
    if (decode(path, &px, &w, &h, kind, sizeof kind) != 0)
        return -1;
    if (!(d = calloc(1, sizeof *d))) {
        free(px);
        gui_message(win, GUI_T("Images"), GUI_T("There isn't the memory for another picture."), GUI_MB_OK);
        return -1;
    }
    if (P)                                      /* (shown as the active one is, and the strip where it is: as one
                                                   window's one picture was) */
        d->fit = P->fit, d->zoom = P->zoom, d->strip_first = strip.first;
    else
        d->fit = 1, d->zoom = 3;
    cw = w < 160 ? 160 : w > 360 ? 360 : w;     /* (its size when not maximised: the picture's, within bounds) */
    ch = h < 120 ? 120 : h > 260 ? 260 : h;
    d->win = gui_mdi_child(area, gui_dos_text(gui_path_name(path), name, sizeof name), cw, ch);
    d->win->user = d;
    d->win->on_close = doc_closing;
    d->win->on_resize = doc_resized;
    gui_window_icon(d->win, "file-image");
    d->view = gui_image_view(d->win->root);
    gui_grow(d->view, 1);
    gui_cview_on_event(d->view, view_event);
    d->win->focus = d->view;
    docs[ndocs++] = d;
    show_pic(d, px, w, h, kind, path);
    changed(d);
    if (!gui_mdi_active(area))
        gui_mdi_state(d->win, GLOS_WS_MAX);
    gui_show(d->win, 1);                        /* (made the active one: point_at) */
    return 0;
}

/* A picture's close box, Ctrl+F4, File's Close, the Window menu's, Exit (gui_mdi_close_all): nothing to ask (Images
   changes no file). */
static void doc_closing(struct gui_window *w)
{
    struct idoc *d = w->user;
    int i;
    if (!d)
        return;
    printf("IMAGES closed %s\n", d->path);
    fflush(stdout);
    slideshow(d, 0);
    for (i = 0; i < ndocs && docs[i] != d; i++)
        ;
    if (i < ndocs) {
        memmove(docs + i, docs + i + 1, (size_t)(ndocs - i - 1) * sizeof *docs);
        ndocs--;
    }
    gui_image_view_set(d->view, NULL, 0, 0, 0);
    w->user = NULL;
    gui_close(w);                               /* (another picture the active one, or none: point_at) */
    if (P == d)
        P = NULL;
    free(d->px);
    free(d);
}

/* (M5) A file handed to Images while it runs (gui_on_open: Files' Open of a picture, SHELL's OPEN): a picture of its
   own. */
static void handed(const char *path, const char *verb)
{
    printf("IMAGES handed %s %s\n", path, verb);
    fflush(stdout);
    open_pic(path);
}

/* (M5) Files dropped on the window (another app's: Files'): each opened. */
static void dropped(struct gui_widget *w, int where, glos_handle data, unsigned effect)
{
    size_t len = 0, at;
    char *b = gui_drop_read(data, GLOS_CLIP_FILES, &len);
    (void)w, (void)where, (void)effect;
    glos_close(data);
    for (at = 0; b && at < len; at += strlen(b + at) + 1)
        if (b[at] && !gui_is_dir(b + at)) {
            printf("IMAGES dropped %s\n", b + at);
            fflush(stdout);
            if (open_pic(b + at) != 0 && ndocs >= docs_max)
                break;
        }
    free(b);
}

/* ---- IMAGES.CFG beside the program: whether the strip shows; (M5) View's Keep Session, as Paint's: "session 1", a
   picture a line ("file PATH", in the order they were opened) and their places ("places " and gui_mdi_save's line);
   Images started with no file opens them again, and puts them back in their places if every one was opened. */
static void cfg_save(void)
{
    char path[300], line[1024];
    int i;
    FILE *f;
    snprintf(path, sizeof path, "%s\\IMAGES.CFG", home);
    if (!(f = gui_fopen(path, "w")))
        return;
    fprintf(f, "filmstrip=%d\n", strip.on);
    fprintf(f, "session %d\n", session);
    for (i = 0; session && i < gui_mdi_count(area); i++) {
        struct idoc *d = gui_mdi_at(area, i)->user;
        if (d)
            fprintf(f, "file %s\n", d->path);
    }
    if (session && gui_mdi_count(area) && gui_mdi_save(area, line, sizeof line) > 0)
        fprintf(f, "places %s\n", line);
    fclose(f);
}

static void cfg_load(int files)         /* (files: the session's pictures opened too) */
{
    char path[300], line[1100], places[1100];
    int want = 0, got = 0;
    FILE *f;
    snprintf(path, sizeof path, "%s\\IMAGES.CFG", home);
    if (!(f = gui_fopen(path, "r")))
        return;
    places[0] = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "filmstrip=", 10) && !files)
            strip.on = line[10] == '1';
        else if (!strncmp(line, "session ", 8))
            session = atoi(line + 8) != 0;
        else if (!strncmp(line, "file ", 5) && files && session && line[5])
            want++, got += open_pic(line + 5) == 0;
        else if (!strncmp(line, "places ", 7))
            snprintf(places, sizeof places, "%s", line + 7);
    }
    fclose(f);
    if (files && session && want && got == want && places[0])
        gui_mdi_load(area, places);
    if (files && session && want) {
        printf("IMAGES session %d of %d%s\n", got, want, got == want && places[0] ? " placed" : "");
        fflush(stdout);
    }
}

/* ---- the commands */

/* Alt+F4, File's Exit: the session kept (the pictures open now), then every picture closed, the front one first. */
static void closing(struct gui_window *w)
{
    (void)w;
    if (session)
        cfg_save();
    if (gui_mdi_close_all(area) == 0)
        gui_quit(0);
}

static void command(struct gui_window *w, int id)
{
    struct idoc *d = P;
    char p[260];
    (void)w;
    switch (id) {
    case C_STRIP:
        strip_set(!strip.on);
        cfg_save();
        return;
    case C_SESSION:                             /* View's Keep Session: the pictures open at the end, opened again */
        session = !session;
        gui_menu_check(view_menu, C_SESSION, session);
        cfg_save();
        printf("IMAGES session %s\n", session ? "kept" : "not kept");
        fflush(stdout);
        return;
    case C_OPEN:
        snprintf(p, sizeof p, "%s", d && d->path[0] ? d->path : glos_boot_root());
        if (gui_file_dialog_ex(win, GUI_T("Open"), 0, p, sizeof p, &file_opts))
            open_pic(p);
        free(thumb.px);                         /* (the preview's copy: not wanted until the next Open) */
        memset(&thumb, 0, sizeof thumb);
        return;
    case C_CLOSE:                               /* (d is gone after these) */
        if (d)
            doc_closing(d->win);
        return;
    case C_EXIT:
        closing(win);
        return;
    case C_FULL: fullscreen(!full); return;
    }
    if (!d)                                     /* (the rest are the active picture's) */
        return;
    switch (id) {
    case C_NEXT: slideshow(d, 0); step(d, 1); break;
    case C_PREV: slideshow(d, 0); step(d, -1); break;
    case C_LEFT: turn(d, -1); break;
    case C_RIGHT: turn(d, 1); break;
    case C_ACROSS: turn(d, 2); break;
    case C_OVER: turn(d, 3); break;
    case C_DETAILS: details(d); break;
    case C_SLIDES: slideshow(d, !d->sliding); break;
    case C_EDIT:                                /* the picture's file opened in Paint (the editor: paint.md): SHELL's
                                                   OPEN with PAINT.EXE beside IMAGES.EXE, the program alone, so that a
                                                   Paint already running is handed it as a picture of its own (API
                                                   2.31; parity plan M6), else one is started with it */
        if (d->path[0]) {
            char with[300];
            snprintf(with, sizeof with, "%s\\PAINT.EXE", home);
            if (glos_open(d->path, strlen(with) < 80 ? with : "PAINT.EXE", NULL) < 0)     /* (OPEN's `with` is
                                                   79 bytes at most: else GLOS's folder's) */
                gui_message(win, GUI_T("Images"), GUI_T("Paint couldn't be started."), GUI_MB_OK);
            printf("IMAGES edit %s\n", d->path);
            fflush(stdout);
        }
        break;
    case C_FIT: d->fit = 1; changed(d); break;
    case C_ACTUAL: d->fit = 0, d->zoom = 3; changed(d); break;
    case C_IN:
    case C_OUT: {
        int s = scale_of(d), i;
        d->fit = 0;
        if (id == C_IN) {
            for (i = 0; i < 7 && zooms[i] <= s; i++)
                ;
            d->zoom = i < 7 ? i : 6;
        } else {
            for (i = 6; i > 0 && zooms[i] >= s; i--)
                ;
            d->zoom = i;
        }
        changed(d);
        break;
    }
    }
}

static int key(struct gui_window *w, struct gui_ev *e)      /* (the arrows are the view's own) */
{
    (void)w;
    if (e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT))
        return 0;
    switch (e->key) {
    case GUI_K_PGDN: command(win, C_NEXT); return 1;
    case GUI_K_PGUP: command(win, C_PREV); return 1;
    case GUI_K_ESC:
        if (!P || !P->sliding)
            return 0;
        slideshow(P, 0);
        return 1;
    }
    switch (e->ch) {
    case 'l': case 'L': command(win, C_LEFT); return 1;
    case 'r': case 'R': command(win, C_RIGHT); return 1;
    case 's': case 'S': command(win, C_SLIDES); return 1;
    case 'e': case 'E': command(win, C_EDIT); return 1;
    case 'f': case 'F': command(win, C_FIT); return 1;
    case 't': case 'T': command(win, C_STRIP); return 1;
    case '1': command(win, C_ACTUAL); return 1;
    case '+': case '=': command(win, C_IN); return 1;
    case '-': command(win, C_OUT); return 1;
    }
    return 0;
}

static int view_event(struct gui_widget *w, struct gui_ev *e, int x, int y)   /* Images' keys, before the view's */
{
    (void)w, (void)x, (void)y;
    return e->type == GUI_EV_KEY && key(win, e);
}

static void resized(struct gui_window *w)       /* (the window's size: each picture from its corner again, as
                                                   before M5; the strip's row) */
{
    int i;
    (void)w;
    for (i = 0; i < ndocs; i++)
        changed(docs[i]);
    if (strip.on && strip.n) {                  /* (a wider row has more in it) */
        strip_show_cur();
        gui_damage(strip.w);
        strip_next(NULL);
    }
}

int main(int argc, char **argv)
{
    static const char *const credits[] = {
        GUI_N("stb_image 2.30 by Sean Barrett: PNG, JPEG, BMP, GIF, TGA and PNM read; MIT or public domain"), NULL };
    static struct gui_about2 about;
    static const unsigned files[1] = { GLOS_CLIP_FILES };
    struct gui_menubar *bar;
    struct gui_menu *m;
    struct gui_widget *box;
    if (gui_init(argc, argv) != 0) {
        printf("IMAGES no GLOS\n");
        return 1;
    }
    {                                           /* (DJGPP gives the program's name with / and its case) */
        char *p;
        snprintf(home, sizeof home, "%s", argv[0]);
        for (p = home; *p; p++)
            *p = *p == '/' ? '\\' : (*p >= 'a' && *p <= 'z') ? (char)(*p - 32) : *p;
        if (strrchr(home, '\\'))
            *strrchr(home, '\\') = 0;
        else
            snprintf(home, sizeof home, "%s", glos_home());
    }
    docs_max = docs_allowed();
    win = gui_window(GUI_T("Images"), 480, 360, 0);
    gui_window_icon(win, "app-images");
    win->on_command = command;
    win->on_key = key;
    win->on_resize = resized;
    win->on_close = closing;
    bar = gui_menubar(win);
    m = gui_menu(bar, GUI_T("&File"));
    gui_menu_item(m, GUI_T("&Open..."), C_OPEN, GUI_T("Ctrl+O"));
    gui_menu_item(m, GUI_T("&Close"), C_CLOSE, GUI_T("Ctrl+F4"));
    gui_menu_item(m, GUI_T("&Next"), C_NEXT, GUI_T("PgDn"));
    gui_menu_item(m, GUI_T("&Previous"), C_PREV, GUI_T("PgUp"));
    gui_menu_item(m, GUI_T("&Details"), C_DETAILS, GUI_T("Alt+Enter"));
    gui_menu_item(m, GUI_T("&Edit in Paint"), C_EDIT, "E");
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("E&xit"), C_EXIT, NULL);
    view_menu = m = gui_menu(bar, GUI_T("&View"));
    gui_menu_item(m, GUI_T("&Fit to window"), C_FIT, GUI_T("F"));
    gui_menu_item(m, GUI_T("&Actual size"), C_ACTUAL, "1");
    gui_menu_item(m, GUI_T("Zoom &in"), C_IN, NULL);
    gui_menu_item(m, GUI_T("Zoom &out"), C_OUT, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("&Slideshow"), C_SLIDES, "S");
    gui_menu_item(m, GUI_T("F&ull Screen"), C_FULL, "F11");
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("Film&strip"), C_STRIP, "T");
    gui_menu_item(m, GUI_T("&Keep Session"), C_SESSION, NULL);
    strip.menu = m;
    m = gui_menu(bar, GUI_T("&Image"));
    gui_menu_item(m, GUI_T("Turn &Left"), C_LEFT, "L");
    gui_menu_item(m, GUI_T("Turn &Right"), C_RIGHT, "R");
    gui_menu_item(m, GUI_T("Flip &Across"), C_ACROSS, NULL);
    gui_menu_item(m, GUI_T("Flip &Over"), C_OVER, NULL);
    about.size = sizeof about;                  /* (Help: the toolkit's menu and About box; parity plan S7) */
    about.name = GUI_T("Images");
    about.description = GUI_T("Pictures shown: PNG, JPEG, BMP, GIF, TGA, PNM and PCX, fitted or zoomed, a folder's "
                              "one after another, in a strip, as a slide show or full screen.");
    about.copyright = GUI_T(GLOS_ABOUT_COPYRIGHT);
    about.licence = GUI_T(GLOS_ABOUT_LICENCE);
    about.credits = credits;
    {
        struct gui_menu *wm = gui_menu(bar, GUI_T("&Window"));  /* (M5: the toolkit's: arranging the pictures, and
                                                   their list) */
        gui_help_menu(bar, &about);
        m = wm;
    }
    {                                           /* the toolbar (phase E) */
        static const struct {
            int id;
            const char *text, *glyph, *tip;
        } tools[] = {
            { C_OPEN, GUI_N("&Open..."), "open", GUI_N("Open (Ctrl+O)") },
            { C_PREV, GUI_N("&Previous"), "back", GUI_N("Previous picture (PgUp)") },
            { C_NEXT, GUI_N("&Next"), "forward", GUI_N("Next picture (PgDn)") },
            { 0, NULL, NULL, NULL },
            { C_IN, GUI_N("Zoom &in"), "zoom-in", GUI_N("Zoom in (+)") },
            { C_OUT, GUI_N("Zoom &out"), "zoom-out", GUI_N("Zoom out (-)") },
            { C_FIT, GUI_N("&Fit to window"), "view", GUI_N("Fit to window (F)") },
            { 0, NULL, NULL, NULL },
            { C_LEFT, GUI_N("Turn &Left"), "undo", GUI_N("Turn left (L)") },
            { C_RIGHT, GUI_N("Turn &Right"), "redo", GUI_N("Turn right (R)") },
            { 0, NULL, NULL, NULL },
            { C_SLIDES, GUI_N("&Slideshow"), "play", GUI_N("Slideshow (S)") },
            { C_DETAILS, GUI_N("&Details"), "info", GUI_N("Details (Alt+Enter)") },
            { C_EDIT, GUI_N("&Edit in Paint"), "edit", GUI_N("Edit in Paint (E)") },
        };
        struct gui_widget *tb = gui_toolbar(win);
        size_t k;
        for (k = 0; k < sizeof tools / sizeof tools[0]; k++)
            if (!tools[k].id) {
                gui_toolbar_sep(tb);
            } else {
                gui_command(win, tools[k].id, GUI_T(tools[k].text), NULL, gui_glyph(tools[k].glyph), GUI_T(tools[k].tip));
                gui_toolbar_command(tb, tools[k].id);
            }
    }
    box = gui_vbox(win->root, 0, 0);            /* the pictures, and the filmstrip under them */
    gui_grow(box, 1);
    area = gui_mdi(box);                        /* (M5: each picture a child; one maximised: as before M5) */
    gui_grow(area, 1);
    gui_mdi_style(area, GUI_MDI_DOC_TITLE);     /* ("A.PNG - Images", as Images' title always was) */
    gui_mdi_menu(area, m);
    gui_on(area, area_on, 0);
    gui_drop_target(win->root, files, 1, GLOS_DND_COPY, dropped);
    win->focus = area;
    thumb_home(home);                           /* (thumbnails are kept beside the programs: Files' too) */
    strip.cur = -1;
    strip.w = gui_canvas(box, 0, STRIP_H, strip_draw, strip_event);
    cfg_load(0);
    gui_menu_check(strip.menu, C_STRIP, strip.on);
    gui_menu_check(view_menu, C_SESSION, session);
    gui_visible(strip.w, strip.on);
    status = gui_status(win);
    gui_show(win, 1);
    gui_on_open(handed);                        /* (M5: pictures handed to this Images while it runs) */
    if (argc > 1)
        open_pic(argv[1]);
    else {
        status_line();
        cfg_load(1);                            /* (started bare: the session's pictures, if one is kept) */
    }
    gui_run();
    printf("IMAGES end\n");
    return 0;
}
