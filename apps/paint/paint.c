/* PAINT: GLOS's picture editor (docs/v1/apps/paint.md; phase E). Its first part: a picture drawn on with a
 * pencil, a brush, an eraser, lines, rectangles, ellipses, a flood fill and a colour picker, in two colours from
 * a palette; every step undone and done again; pictures opened (what Images shows) and saved as PNG, BMP or
 * JPEG. The picture and the tools are paintdoc.c (tested on the host by themselves); reading and writing files
 * is Images' own code (apps/shared/picfile.c).
 *
 *   PAINT [FILE]
 *
 * The left button draws in the first colour, the right in the second (the eraser always in the second: the
 * paper's). Keys: P pencil, B brush, E eraser, L line, R rectangle, Shift+R rounded rectangle, O ellipse, F fill,
 * G gradient, I picker, S select, Shift+S ellipse select, W magic wand, T text; [ and ] a thinner and a wider tip
 * (for the fill and the wand, five per cent less and more tolerance); Ctrl+Z, Ctrl+Y; + and - zoom, 0 fits,
 * 1 actual size (the view's own); the middle button moves the picture about; F6 the History panel (every step,
 * a row chosen undoes or redoes to it). The tools change only what is selected, when something is (a
 * rectangle, an ellipse or the wand's shape).
 *
 * Several pictures at once (the toolkit's MDI, docs/v1/toolkit-parity-plan.md 5, step M3): each picture is a child
 * window in the MDI area (struct pic: its document, its undo, its file, its selection, its view and zoom); the
 * tools, the colours, the palette and what was copied are Paint's. The toolbar, the status bar, the layers' list, the
 * History panel and Undo follow the active picture. New, Open, Paste as New Picture and a file handed over (M6:
 * gui_on_open, SHELL's OPEN of a picture with PAINT.EXE, as Images' Edit in Paint and Files' Open do) each make a
 * picture, unless the active one is the untitled one Paint starts with, unchanged: that one is replaced. The first
 * picture is maximised, so that one picture is Paint's window as before; Ctrl+F6 and Ctrl+Tab the next picture,
 * Ctrl+F4 (File's Close) closes one, the Window menu arranges them. Exit asks about each changed picture. View's
 * Keep Session keeps the pictures open at the end, their places and states (gui_mdi_save), in PAINT.CFG beside the
 * program: Paint started with no file opens them again.
 * "PAINT ..." lines on stdout (the suite's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "../shared/arc.h"
#include "../shared/glosabout.h"
#include "../shared/picfile.h"
#include "paintdoc.h"
#include "paintora.h"

enum { C_NEW = 1, C_OPEN, C_SAVE, C_SAVEAS, C_EXIT, C_UNDO, C_REDO, C_IN, C_OUT, C_ACTUAL, C_FIT, C_FILLED,
       C_RESIZE, C_CANVAS, C_CUT, C_COPY, C_PASTE, C_ALL, C_CROP, C_LADD, C_LCOPY, C_LDELETE, C_LUP, C_LDOWN, C_LMERGE, C_LSHOWN, C_LPROPS, C_FLATTEN, C_REDUCE, C_RADIAL, C_GLOBAL, C_HISTORY, C_CURVES,
       C_CLOSE, C_PASTE_NEW, C_SESSION,         /* (M3: File's Close, Paste as New Picture, Keep Session) */
       C_TURN = 50,                     /* + PD_RIGHT, PD_LEFT, PD_ACROSS, PD_OVER */
       C_ADJUST = 60,                   /* + PD_INVERT ... PD_POSTERIZE */
       C_EFFECT = 70,                   /* + PD_BLUR ... PD_RELIEF */
       C_TOOL = 100 };
enum { T_PENCIL, T_BRUSH, T_ERASER, T_LINE, T_RECT, T_RRECT, T_ELLIPSE, T_FILL, T_GRADIENT, T_PICK, T_SELECT,
       T_OVALSEL, T_WAND, T_TEXT, T_COUNT };

static const struct {
    const char *name, *text, *glyph, *tip, *step;
    int key, shift;                     /* its key (shift: with Shift) */
} tools[T_COUNT] = {
    { "pencil", GUI_N("&Pencil"), "pencil", GUI_N("Pencil (P)"), GUI_N("Pencil"), 'p', 0 },
    { "brush", GUI_N("&Brush"), "brush", GUI_N("Brush (B)"), GUI_N("Brush"), 'b', 0 },
    { "eraser", GUI_N("&Eraser"), "eraser", GUI_N("Eraser (E)"), GUI_N("Eraser"), 'e', 0 },
    { "line", GUI_N("&Line"), "line", GUI_N("Line (L)"), GUI_N("Line"), 'l', 0 },
    { "rectangle", GUI_N("&Rectangle"), "rectangle", GUI_N("Rectangle (R)"), GUI_N("Rectangle"), 'r', 0 },
    { "rounded", GUI_N("R&ounded Rectangle"), "rounded-rect", GUI_N("Rounded rectangle (Shift+R)"),
      GUI_N("Rounded Rectangle"), 'r', 1 },
    { "ellipse", GUI_N("Ellip&se"), "ellipse", GUI_N("Ellipse (O)"), GUI_N("Ellipse"), 'o', 0 },
    { "fill", GUI_N("&Fill"), "fill", GUI_N("Fill (F)"), GUI_N("Fill"), 'f', 0 },
    { "gradient", GUI_N("&Gradient"), "gradient", GUI_N("Gradient (G)"), GUI_N("Gradient"), 'g', 0 },
    { "picker", GUI_N("Colour P&icker"), "picker", GUI_N("Colour picker (I)"), NULL, 'i', 0 },
    { "select", GUI_N("Selec&t"), "select", GUI_N("Select (S)"), NULL, 's', 0 },
    { "ellipse-select", GUI_N("Ellipse Sele&ct"), "select-ellipse", GUI_N("Ellipse select (Shift+S)"), NULL, 's', 1 },
    { "wand", GUI_N("Magic &Wand"), "wand", GUI_N("Magic wand (W)"), NULL, 'w', 0 },
    { "text", GUI_N("Te&xt"), "underline", GUI_N("Text (T)"), NULL, 't', 0 },
};
#define RRECT_RADIUS 10                 /* the rounded rectangle's corners */

/* The palette: strong colours along the top, lighter ones under them; black first and white last, which are the
   two the palette itself starts with (its first and its last swatch). */
static const unsigned swatches[28] = {
    0x000000, 0x404040, 0x808080, 0x800000, 0xFF0000, 0x808000, 0xFFFF00, 0x008000, 0x00FF00, 0x008080,
    0x00FFFF, 0x000080, 0x0000FF, 0x800080, 0xFF00FF, 0x804000, 0xFF8000, 0x804040, 0xFF8080, 0x408040,
    0x80FF80, 0x404080, 0x8080FF, 0x008040, 0xFFC080, 0xC0C0C0, 0xE0E0E0, 0xFFFFFF,
};

static struct gui_window *win;
static struct gui_widget *area;         /* the MDI area: the pictures (M3) */
static struct gui_widget *status, *pal, *first, *second, *tip_label, *tip_spin, *tol_label, *tol_spin, *layers;
static struct gui_widget *history;      /* the History panel under the layers (View's History, F6): hidden at first */
static struct gui_widget *history_list; /* (the active picture's history: gui_undo_list_set) */
static struct gui_menu *layers_menu, *tools_menu, *view_menu, *window_menu;
static int filling;                     /* the layers' list is being filled: its tellings are not the user's */
static struct {                         /* what was copied or cut (a layer's pixels there) */
    unsigned *px;
    int w, h;
} clip;

/* A picture: an MDI child of the area (its window's user), and what was Paint's one document before M3. */
struct pic {
    struct gui_window *win;
    struct gui_widget *view;            /* the picture shown, the tools' (gui_image_view) */
    struct pd_doc *doc;
    struct gui_undo *undo;
    char path[260];                     /* the file it is ("": never saved) */
    int dirty;                          /* changed since it was saved or opened */
    struct {                            /* the part of the picture selected (the Select tools, the Magic Wand,
                                           Select All): none, w 0; a shape in that rectangle, or NULL: all of it */
        int x, y, w, h;
        unsigned char *mask;
    } sel;
};
static struct pic *P;                   /* the active picture (the area's active child), or NULL: none open */
static struct gui_undo *no_undo;        /* (Undo's and the History panel's while no picture is open: empty) */
static char home[200];                  /* the program's folder: PAINT.CFG is there (none known: nothing kept) */

static void deselect(void);
static int tool = T_PENCIL, filled;
static int radial, global;              /* the Gradient tool's kind; the Fill's and the Magic Wand's flood mode */
static int history_on;
static int session;                     /* View's Keep Session */
static int sec_size, sec_zoom;
static unsigned prev0, prev1;           /* the palette's two colours when last looked at */
static struct {
    int on;
    struct pic *pic;                    /* the picture it is on (the active one) */
    unsigned button, colour, other;
    int x0, y0, lx, ly;
    unsigned *before;
} drag;

/* A picture changed since it was saved or opened (1), or not (0): and its child window marked so (API 2.40: GLOS
   told, and the toolkit asks about it as GLOS ends: Save, Don't Save, Cancel). */
static void pic_dirty(struct pic *p, int on)
{
    p->dirty = on;
    gui_window_modified(p->win, on);
}

/* The selection's rectangle, or the whole picture's with none: what a command acts on. */
static void target(int *x, int *y, int *w, int *h)
{
    *x = P->sel.w ? P->sel.x : 0, *y = P->sel.w ? P->sel.y : 0;
    *w = P->sel.w ? P->sel.w : P->doc->w, *h = P->sel.w ? P->sel.h : P->doc->h;
}

/* ---- what the window says */

static const char *pic_name(const struct pic *p, char *name, unsigned room)     /* its file's name, or Untitled */
{
    return p->path[0] ? gui_dos_text(gui_path_name(p->path), name, room) : GUI_T("Untitled");
}

/* A picture's title: its child's ("house.bmp"), and so the window's while it is maximised ("house.bmp - Paint": the
   area's GUI_MDI_DOC_TITLE). */
static void retitle(struct pic *p)
{
    char name[128];
    gui_title(p->win, pic_name(p, name, sizeof name));
}

static void status_parts(void)
{
    char t[40];
    if (!P) {                                   /* (no picture open) */
        gui_status_set(status, sec_size, "", NULL);
        gui_status_set(status, sec_zoom, "", NULL);
        return;
    }
    snprintf(t, sizeof t, "%d x %d", P->doc->w, P->doc->h);
    gui_status_set(status, sec_size, t, NULL);
    snprintf(t, sizeof t, "%d%%", gui_cview_get_zoom(P->view));
    gui_status_set(status, sec_zoom, t, NULL);
}

static void show(int x0, int y0, int x1, int y1)        /* that part of the picture made again, and drawn */
{
    pd_flatten(P->doc, x0, y0, x1, y1);
    if (gui_cview_get_zoom(P->view) < 100)      /* (shown smaller, the view keeps a small copy: made anew) */
        gui_image_view_set(P->view, P->doc->flat, P->doc->w, P->doc->h, P->doc->w);
    gui_damage(P->view);
}

/* ---- undo: a step is the pixels a tool changed, before and after (paintdoc.c) */

static void step_undo(void *p)
{
    pd_apply(P->doc, p, 0);
    gui_damage(P->view);
    pic_dirty(P, 1);
    printf("PAINT undone\n");
    fflush(stdout);
}

static void step_redo(void *p)
{
    pd_apply(P->doc, p, 1);
    gui_damage(P->view);
    pic_dirty(P, 1);
    printf("PAINT redone\n");
    fflush(stdout);
}

static void step_drop(void *p) { pd_step_free(p); }

/* What the tools changed since `before` was taken becomes a step (none if nothing did). */
static void commit(const char *name, unsigned *before)
{
    struct pd_step *s = pd_step(P->doc, before);
    pd_clean(P->doc);
    if (!s)
        return;
    pic_dirty(P, 1);
    gui_undo_push(P->undo, name, step_undo, step_redo, s, pd_step_bytes(s), step_drop, NULL, 0);
}

/* ---- the whole picture turned or flipped (Image's menu): undone by the turn the other way, with no pixels kept */

static void turned(int how)                     /* (the picture is another size: the view's, and what the bar says) */
{
    static const char *const names[] = { "", "right", "left", "across", "over" };
    deselect();
    gui_image_view_set(P->view, P->doc->flat, P->doc->w, P->doc->h, P->doc->w);
    status_parts();
    gui_damage(P->view);
    pic_dirty(P, 1);
    printf("PAINT turned %s %dx%d\n", names[how], P->doc->w, P->doc->h);
    fflush(stdout);
}

static void turn_undo(void *p)
{
    int how = pd_turn_back(*(int *)p);
    if (pd_turn(P->doc, how) == 0)
        turned(how);
}

static void turn_redo(void *p)
{
    if (pd_turn(P->doc, *(int *)p) == 0)
        turned(*(int *)p);
}

static void turn(int how)
{
    static const char *const names[] = { "", GUI_N("Turn Right"), GUI_N("Turn Left"), GUI_N("Flip Across"),
                                         GUI_N("Flip Over") };
    int *h = malloc(sizeof *h);
    if (!h || pd_turn(P->doc, how) != 0) {
        free(h);
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory to turn this picture."), GUI_MB_OK);
        return;
    }
    *h = how;
    turned(how);
    gui_undo_push(P->undo, GUI_T(names[how]), turn_undo, turn_redo, h, sizeof *h, free, NULL, 0);
}

/* ---- the whole picture another size (Image's Resize and Canvas Size): the picture before is kept whole, and
   undo and redo change the kept one and the shown one over */

/* ---- the selection: a rectangle of the picture, marked by the view (dashes round it) */

static void deselect(void)
{
    P->sel.w = P->sel.h = 0;
    gui_image_view_mark(P->view, 0, 0, 0, 0);
    pd_clip(P->doc, 0, 0, 0, 0, NULL);
    free(P->sel.mask);
    P->sel.mask = NULL;
}

/* A shape selected (the Ellipse Select tool's, the Magic Wand's): its rectangle, and the shape in it (taken over). */
static void select_shape(int x, int y, int w, int h, unsigned char *mask)
{
    deselect();
    if (!mask)
        return;
    P->sel.x = x, P->sel.y = y, P->sel.w = w, P->sel.h = h, P->sel.mask = mask;
    gui_image_view_mask(P->view, mask, x, y, w, h);
    pd_clip(P->doc, x, y, w, h, mask);
}

static void select_rect(int ax, int ay, int bx, int by)         /* two corners, either way round; clipped */
{
    int t;
    if (ax > bx)
        t = ax, ax = bx, bx = t;
    if (ay > by)
        t = ay, ay = by, by = t;
    ax = ax < 0 ? 0 : ax, ay = ay < 0 ? 0 : ay;
    bx = bx >= P->doc->w ? P->doc->w - 1 : bx, by = by >= P->doc->h ? P->doc->h - 1 : by;
    if (bx <= ax || by <= ay) {                 /* (a click, or all of it outside: nothing selected) */
        deselect();
        return;
    }
    free(P->sel.mask);
    P->sel.mask = NULL;
    P->sel.x = ax, P->sel.y = ay, P->sel.w = bx - ax + 1, P->sel.h = by - ay + 1;
    gui_image_view_mark(P->view, P->sel.x, P->sel.y, P->sel.w, P->sel.h);
    pd_clip(P->doc, P->sel.x, P->sel.y, P->sel.w, P->sel.h, NULL);
}

static void select_oval(int ax, int ay, int bx, int by)       /* two corners: the ellipse in that box */
{
    int t;
    if (ax > bx)
        t = ax, ax = bx, bx = t;
    if (ay > by)
        t = ay, ay = by, by = t;
    if (bx <= ax || by <= ay) {
        deselect();
        return;
    }
    select_shape(ax, ay, bx - ax + 1, by - ay + 1, pd_oval_mask(bx - ax + 1, by - ay + 1));
}

static const char *const mode_names[PD_MODES] = { GUI_N("Normal"), GUI_N("Multiply"), GUI_N("Additive"),
                                                  GUI_N("Screen"), GUI_N("Overlay"), GUI_N("Difference"),
                                                  GUI_N("Lighten"), GUI_N("Darken") };

/* The layers' list beside the picture: the top one first, the current one chosen; one not shown says so, and one
   in a blend mode other than normal says which. */
static void layers_fill(void)
{
    int i;
    filling = 1;
    gui_list_clear(layers);
    for (i = P ? P->doc->n - 1 : -1; i >= 0; i--) { /* (no picture open: none) */
        char t[48];
        const char *cells[1];
        snprintf(t, sizeof t, P->doc->layer[i].visible ? "%s" : GUI_T("%s (hidden)"), P->doc->layer[i].name);
        if (P->doc->layer[i].mode)              /* (a blend mode other than normal: said, as the hidden are) */
            snprintf(t + strlen(t), sizeof t - strlen(t), " (%s)", GUI_T(mode_names[P->doc->layer[i].mode]));
        cells[0] = t;
        gui_list_add(layers, cells, NULL, NULL);
    }
    if (P)
        gui_list_set(layers, P->doc->n - 1 - P->doc->cur);
    filling = 0;
    gui_menu_check(layers_menu, C_LSHOWN, P && P->doc->layer[P->doc->cur].visible);
}

static void layers_on(struct gui_widget *w, int what)
{
    int r = gui_list_get(w);
    if (!P)
        return;
    if (what == GUI_ON_ACTIVATE && !filling && !drag.on) {     /* (Enter, a double click: the layer's properties) */
        gui_post_command(win, C_LPROPS);
        return;
    }
    if (what != GUI_ON_SELECT || filling || drag.on || r < 0 || r >= P->doc->n)
        return;
    P->doc->cur = P->doc->n - 1 - r;
    gui_menu_check(layers_menu, C_LSHOWN, P->doc->layer[P->doc->cur].visible);
    printf("PAINT layer %d\n", P->doc->cur + 1);
    fflush(stdout);
}

static void kept_swap(void *p)
{
    if (pd_swap(P->doc, p) != 0)
        return;
    deselect();
    gui_image_view_set(P->view, P->doc->flat, P->doc->w, P->doc->h, P->doc->w);
    layers_fill();
    status_parts();
    gui_damage(P->view);
    pic_dirty(P, 1);
    printf("PAINT size %dx%d layers %d\n", P->doc->w, P->doc->h, P->doc->n);
    fflush(stdout);
}

static void kept_drop(void *p) { pd_kept_free(p); }

/* Edit's Cut, Copy and Paste, and Image's Crop: of the selection, or of the whole picture with none. What is
   copied is the current layer's pixels there, put on the desktop's clipboard as a picture (GLOS_CLIP_IMAGE: any
   program that takes pictures can paste it, and Paint pastes what any program put there). A picture the
   clipboard would not take (no memory for it) stays Paint's own, and is what Paint pastes until the next copy.
   A paste is a new layer, its corner at the selection's (the picture's, with none). */
static void edit_command(int id)
{
    int x, y, w, h;
    struct pd_kept *k;
    unsigned *before;
    target(&x, &y, &w, &h);
    switch (id) {
    case C_ALL:
        select_rect(0, 0, P->doc->w - 1, P->doc->h - 1);
        printf("PAINT select %d,%d %dx%d\n", P->sel.x, P->sel.y, P->sel.w, P->sel.h);
        break;
    case C_COPY:
    case C_CUT: {
        unsigned *px = pd_copy(P->doc, x, y, &w, &h);
        if (!px)
            return;
        free(clip.px);
        clip.px = NULL;
        if (gui_clip_set_image(px, w, h) == 0)
            free(px);                           /* (the desktop's clipboard has it) */
        else
            clip.px = px, clip.w = w, clip.h = h;       /* (Paint's own) */
        printf("PAINT %s %dx%d%s\n", id == C_CUT ? "cut" : "copy", w, h, clip.px ? " kept here" : "");
        if (id == C_COPY || !(before = pd_before(P->doc)))
            break;
        pd_clean(P->doc);                       /* cut: clear there (the paper's colour on the bottom layer) */
        pd_rect(P->doc, x, y, x + w - 1, y + h - 1, 0, 0, P->doc->cur ? PD_CLEAR : gui_colour_get(second));
        show(P->doc->x0, P->doc->y0, P->doc->x1, P->doc->y1);
        commit(GUI_T("Cut"), before);
        break;
    }
    case C_PASTE: {
        unsigned *got = clip.px ? NULL : gui_clip_get_image(&w, &h);   /* the desktop's picture (or Paint's own) */
        const unsigned *px = clip.px ? clip.px : got;
        if (clip.px)
            w = clip.w, h = clip.h;
        if (!px) {
            printf("PAINT paste none\n");
            break;
        }
        if (!(k = pd_keep(P->doc))) {
            free(got);
            return;
        }
        if (pd_paste(P->doc, px, w, h, x, y) != 0) {
            pd_kept_free(k);
            free(got);
            gui_message(win, GUI_T("Paint"), GUI_T("There is no room for another layer."), GUI_MB_OK);
            return;
        }
        free(got);
        layers_fill();
        gui_damage(P->view);
        pic_dirty(P, 1);
        printf("PAINT paste %dx%d at %d,%d\n", w, h, x, y);
        gui_undo_push(P->undo, GUI_T("Paste"), kept_swap, kept_swap, k, pd_kept_bytes(k), kept_drop, NULL, 0);
        break;
    }
    case C_CROP:
        if (!P->sel.w || !(k = pd_keep(P->doc)))
            return;
        if (P->sel.mask)                        /* (a shape: what is outside it clear) */
            pd_mask_clear(P->doc, x, y, w, h, P->sel.mask);
        if (pd_crop(P->doc, x, y, w, h) != 0) {
            pd_kept_free(k);
            return;
        }
        deselect();
        gui_image_view_set(P->view, P->doc->flat, P->doc->w, P->doc->h, P->doc->w);
        status_parts();
        gui_damage(P->view);
        pic_dirty(P, 1);
        printf("PAINT crop %dx%d\n", P->doc->w, P->doc->h);
        gui_undo_push(P->undo, GUI_T("Crop"), kept_swap, kept_swap, k, pd_kept_bytes(k), kept_drop, NULL, 0);
        break;
    }
    fflush(stdout);
}

/* An adjustment (Adjustments' menu): the current layer's colours changed, in the selection or all of it; a step
   as a tool's stroke is. */
static struct {
    struct gui_widget *a, *b;
    int va, vb;
} bc;

static void bright_button(struct gui_widget *w, int what)
{
    (void)what;
    bc.va = gui_value(bc.a), bc.vb = gui_value(bc.b);   /* (read while the dialog is there) */
    gui_end_modal(w->win, w->id);
}

static int bright_ask(void)
{
    struct gui_window *d = gui_window(GUI_T("Brightness and Contrast"), 240, 0, GUI_W_DIALOG);
    struct gui_widget *box = gui_vbox(d->root, 6, 8), *form = gui_form(box), *row;
    d->owner = win;
    bc.a = gui_spin(gui_row(form, GUI_T("&Brightness:"), NULL), -100, 100, 0);
    bc.b = gui_spin(gui_row(form, GUI_T("&Contrast:"), NULL), -100, 100, 0);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), bright_button, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), bright_button, 0)->flags |= GUI_CANCEL;
    return gui_modal(d) == 1;                   /* (which closes it) */
}

/* A command's values asked for in a dialog of spins (an adjustment's, an effect's): each its label, its least
   and most, and the value it had the last time (kept for the next). 1: OK. */
struct ask_value {
    const char *label;
    int lo, hi, value;
};
static struct {
    struct gui_widget *spin[4];
    struct ask_value *q;
    int n;
} va;

static void values_button(struct gui_widget *b, int what)
{
    int i;
    (void)what;
    for (i = 0; b->id == 1 && i < va.n; i++)    /* (read while the dialog is there: gui_modal closes it) */
        va.q[i].value = gui_value(va.spin[i]);
    gui_end_modal(b->win, b->id);
}

static int ask_values(const char *title, struct ask_value *q, int n)
{
    struct gui_window *d = gui_window(title, 260, 0, GUI_W_DIALOG);
    struct gui_widget *box = gui_vbox(d->root, 6, 8), *form = gui_form(box), *row;
    d->owner = win;
    va.q = q;
    for (va.n = 0; va.n < n && va.n < 4; va.n++)
        va.spin[va.n] = gui_spin(gui_row(form, GUI_T(q[va.n].label), NULL), q[va.n].lo, q[va.n].hi, q[va.n].value);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), values_button, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), values_button, 0)->flags |= GUI_CANCEL;
    return gui_modal(d) == 1;                   /* (which closes it) */
}

static void adjust(int kind)
{
    static const char *const names[] = { "", GUI_N("Invert"), GUI_N("Black and White"), GUI_N("Sepia"),
                                         GUI_N("Brightness and Contrast"), GUI_N("Auto Level"),
                                         GUI_N("Hue and Saturation"), GUI_N("Levels"), GUI_N("Posterize") };
    static const char *const words[] = { "", "invert", "grey", "sepia", "bright", "autolevel", "hue", "levels",
                                         "posterize" };
    static struct ask_value hue[3] = { { GUI_N("&Hue (degrees):"), -180, 180, 0 },
                                       { GUI_N("&Saturation (per cent):"), 0, 200, 100 },
                                       { GUI_N("&Lightness:"), -100, 100, 0 } };
    static struct ask_value levels[3] = { { GUI_N("&Black (0 to 254):"), 0, 254, 0 },
                                          { GUI_N("&White (1 to 255):"), 1, 255, 255 },
                                          { GUI_N("&Gamma (hundredths):"), 10, 999, 100 } };
    static struct ask_value poster[1] = { { GUI_N("&Levels of each colour:"), 2, 64, 4 } };
    int x, y, w, h;
    int v[3] = { 0, 0, 0 }, i;
    unsigned *before;
    struct ask_value *q = kind == PD_HUESAT ? hue : kind == PD_LEVELS ? levels : kind == PD_POSTERIZE ? poster : NULL;
    target(&x, &y, &w, &h);
    if (kind == PD_BRIGHT) {
        bc.va = bc.vb = 0;
        if (!bright_ask())
            return;
        v[0] = bc.va, v[1] = bc.vb;
    }
    if (q) {
        int n = kind == PD_POSTERIZE ? 1 : 3;
        if (!ask_values(GUI_T(names[kind]), q, n))
            return;
        for (i = 0; i < n; i++)
            v[i] = q[i].value;
    }
    if (!(before = pd_before(P->doc))) {
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory for that."), GUI_MB_OK);
        return;
    }
    pd_clean(P->doc);
    pd_adjust_ex(P->doc, kind, v, x, y, w, h);
    show(P->doc->x0, P->doc->y0, P->doc->x1, P->doc->y1);
    if (kind <= PD_BRIGHT)
        printf("PAINT adjust %s %d %d\n", words[kind], v[0], v[1]);
    else
        printf("PAINT adjust %s %d %d %d\n", words[kind], v[0], v[1], v[2]);
    fflush(stdout);
    commit(GUI_T(names[kind]), before);
}

/* Curves (Adjustments' Curves..., Ctrl+M): the curve each channel's values go through, from black (left) to white
   (right), smooth through its points (paintdoc.c's pd_curve), drawn on a square of 256 by 256 and worked by the
   mouse (a press on a point takes it, elsewhere adds one there; a drag moves it; the right button takes one away)
   or by the keys (Left and Right choose a point; Up and Down move it, Ctrl+Left and Ctrl+Right along, Shift by
   eight; Insert adds one half way to the next, Delete takes it away). The ends stay at the ends. */
static struct {
    int x[16], y[16], n, cur, drag;
} cv;

static void curve_put(int i, int x, int y)      /* point i moved, kept between its neighbours */
{
    if (i == 0 || i == cv.n - 1)
        x = cv.x[i];
    else
        x = x <= cv.x[i - 1] ? cv.x[i - 1] + 1 : x >= cv.x[i + 1] ? cv.x[i + 1] - 1 : x;
    cv.x[i] = x, cv.y[i] = y < 0 ? 0 : y > 255 ? 255 : y;
}

static void curve_add(int at, int x, int y)    /* a point before the at'th */
{
    int i;
    if (cv.n >= 16 || at < 1 || at >= cv.n || x <= cv.x[at - 1] || x >= cv.x[at])
        return;
    for (i = cv.n; i > at; i--)
        cv.x[i] = cv.x[i - 1], cv.y[i] = cv.y[i - 1];
    cv.x[at] = x, cv.y[at] = y;
    cv.n++, cv.cur = at;
}

static void curve_drop(int i)
{
    if (i <= 0 || i >= cv.n - 1)
        return;
    for (; i < cv.n - 1; i++)
        cv.x[i] = cv.x[i + 1], cv.y[i] = cv.y[i + 1];
    cv.n--;
    if (cv.cur >= cv.n - 1)
        cv.cur = cv.n - 2 > 0 ? cv.n - 2 : 0;
}

static void curve_draw(struct gui_widget *w, struct gfx_surface *s)
{
    unsigned char map[256];
    int ox = w->r.x + 1, oy = w->r.y + 1, i;
    gfx_fill(s, w->r.x, w->r.y, w->r.w, w->r.h, GUI_FIELD);
    for (i = 64; i < 256; i += 64) {            /* quarters */
        gfx_fill(s, ox + i, oy, 1, 256, GUI_SHADE);
        gfx_fill(s, ox, oy + 255 - i, 256, 1, GUI_SHADE);
    }
    gfx_line(s, ox, oy + 255, ox + 255, oy, GUI_SHADE);         /* (no change: the diagonal) */
    gfx_frame(s, w->r.x, w->r.y, w->r.w, w->r.h, GUI_LINE);
    pd_curve(cv.x, cv.y, cv.n, map);
    for (i = 0; i < 255; i++)
        gfx_line(s, ox + i, oy + 255 - map[i], ox + i + 1, oy + 255 - map[i + 1], GUI_FIELD_TEXT);
    for (i = 0; i < cv.n; i++) {
        gfx_fill(s, ox + cv.x[i] - 3, oy + 255 - cv.y[i] - 3, 7, 7, i == cv.cur ? GUI_CHOSEN : GUI_FIELD_TEXT);
        gfx_fill(s, ox + cv.x[i] - 1, oy + 255 - cv.y[i] - 1, 3, 3, GUI_FIELD);
    }
    if (gui_is_focus(w))
        gui_draw_focus(s, &w->r);
}

static int curve_event(struct gui_widget *w, struct gui_ev *e)
{
    int px = e->x - (w->r.x + 1), py = 255 - (e->y - (w->r.y + 1)), i, best = -1, bd = 9;
    int step = e->mods & GLOS_MOD_SHIFT ? 8 : 1;
    px = px < 0 ? 0 : px > 255 ? 255 : px, py = py < 0 ? 0 : py > 255 ? 255 : py;
    switch (e->type) {
    case GUI_EV_PRESS:
        gui_focus(w);
        for (i = 0; i < cv.n; i++)              /* (the nearest point, if one is near) */
            if (abs(cv.x[i] - px) + abs(cv.y[i] - py) < bd)
                bd = abs(cv.x[i] - px) + abs(cv.y[i] - py), best = i;
        if (e->button == 2) {
            curve_drop(best);
        } else if (best >= 0) {
            cv.cur = best, cv.drag = 1;
        } else {
            for (i = 1; i < cv.n - 1 && cv.x[i] < px; i++)
                ;
            curve_add(i, px, py);
            cv.drag = cv.x[cv.cur] == px;
        }
        break;
    case GUI_EV_MOVE:
        if (!cv.drag)
            return 0;
        curve_put(cv.cur, px, py);
        break;
    case GUI_EV_RELEASE:
        cv.drag = 0;
        break;
    case GUI_EV_KEY:
        if (e->key == GUI_K_LEFT && e->mods & GLOS_MOD_CTRL)
            curve_put(cv.cur, cv.x[cv.cur] - step, cv.y[cv.cur]);
        else if (e->key == GUI_K_RIGHT && e->mods & GLOS_MOD_CTRL)
            curve_put(cv.cur, cv.x[cv.cur] + step, cv.y[cv.cur]);
        else if (e->key == GUI_K_LEFT && cv.cur > 0)
            cv.cur--;
        else if (e->key == GUI_K_RIGHT && cv.cur < cv.n - 1)
            cv.cur++;
        else if (e->key == GUI_K_UP || e->key == GUI_K_DOWN)
            curve_put(cv.cur, cv.x[cv.cur], cv.y[cv.cur] + (e->key == GUI_K_UP ? step : -step));
        else if (e->key == GUI_K_INS) {
            int at = cv.cur < cv.n - 1 ? cv.cur + 1 : cv.cur, x = (cv.x[at - 1] + cv.x[at]) / 2;
            unsigned char map[256];
            pd_curve(cv.x, cv.y, cv.n, map);
            curve_add(at, x, map[x]);
        } else if (e->key == GUI_K_DEL)
            curve_drop(cv.cur);
        else
            return e->key == GUI_K_LEFT || e->key == GUI_K_RIGHT;
        break;
    default:
        return 0;
    }
    gui_damage(w);
    return 1;
}

static void curves(void)
{
    struct gui_window *d = gui_window(GUI_T("Curves"), 290, 0, GUI_W_DIALOG);
    struct gui_widget *box = gui_vbox(d->root, 6, 8), *row, *c;
    int x, y, w, h, i;
    unsigned char map[256];
    unsigned *before;
    char t[200];
    d->owner = win;
    target(&x, &y, &w, &h);
    cv.n = 2, cv.cur = 0, cv.drag = 0;          /* (each time from no change: a straight line) */
    cv.x[0] = cv.y[0] = 0, cv.x[1] = cv.y[1] = 255;
    c = gui_canvas(box, 258, 258, curve_draw, curve_event);
    gui_label(box, GUI_T("Left and Right choose a point;"));
    gui_label(box, GUI_T("Up and Down move it, and Ctrl with"));
    gui_label(box, GUI_T("Left and Right (Shift: by eight);"));
    gui_label(box, GUI_T("Insert adds one, Delete takes it away."));
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), values_button, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), values_button, 0)->flags |= GUI_CANCEL;
    va.n = 0;                                   /* (values_button reads no spins here) */
    gui_focus(c);
    if (gui_modal(d) != 1)                      /* (which closes it) */
        return;
    pd_curve(cv.x, cv.y, cv.n, map);
    if (!(before = pd_before(P->doc))) {
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory for that."), GUI_MB_OK);
        return;
    }
    pd_clean(P->doc);
    pd_adjust_map(P->doc, map, x, y, w, h);
    show(P->doc->x0, P->doc->y0, P->doc->x1, P->doc->y1);
    snprintf(t, sizeof t, "PAINT adjust curves %d", cv.n);
    for (i = 0; i < cv.n; i++)
        snprintf(t + strlen(t), sizeof t - strlen(t), " %d,%d", cv.x[i], cv.y[i]);
    printf("%s\n", t);
    fflush(stdout);
    commit(GUI_T("Curves"), before);
}

/* An effect (Effects' menu; paintdoc.c): the current layer's pixels made from their neighbours, in the selection
   or all of it; a step to P->undo, as an adjustment is. Blur and Pixelate ask how much in a line; the further ones
   (phase F) ask for their values in a dialog of spins, which keeps them for the next time. */
static void effect(int kind)
{
    static const char *const names[] = { "", GUI_N("Blur"), GUI_N("Sharpen"), GUI_N("Emboss"), GUI_N("Find Edges"),
                                         GUI_N("Pixelate"), GUI_N("Gaussian Blur"), GUI_N("Motion Blur"),
                                         GUI_N("Zoom Blur"), GUI_N("Add Noise"), GUI_N("Reduce Noise"),
                                         GUI_N("Median"), GUI_N("Oil Painting"), GUI_N("Pencil Sketch"),
                                         GUI_N("Twist"), GUI_N("Tile Reflection"), GUI_N("Relief") };
    static const char *const words[] = { "", "blur", "sharpen", "emboss", "edges", "pixelate", "gaussian", "motion",
                                         "zoom", "noise", "denoise", "median", "oil", "sketch", "twist", "tiles",
                                         "relief" };
    static struct ask_value asks[][2] = {
        [PD_GAUSSIAN] = { { GUI_N("&Radius (1 to 100):"), 1, 100, 4 } },
        [PD_MOTION] = { { GUI_N("&Angle (degrees):"), 0, 359, 25 }, { GUI_N("&Distance (1 to 200):"), 1, 200, 10 } },
        [PD_ZOOM] = { { GUI_N("&Amount (per cent):"), 1, 100, 10 } },
        [PD_NOISE] = { { GUI_N("&Intensity (0 to 100):"), 0, 100, 64 },
                       { GUI_N("&Colour saturation (per cent):"), 0, 100, 100 } },
        [PD_DENOISE] = { { GUI_N("&Radius (1 to 10):"), 1, 10, 2 }, { GUI_N("&Strength (per cent):"), 0, 100, 40 } },
        [PD_MEDIAN] = { { GUI_N("&Radius (1 to 10):"), 1, 10, 2 }, { GUI_N("&Percentile:"), 0, 100, 50 } },
        [PD_OIL] = { { GUI_N("&Brush size (1 to 8):"), 1, 8, 3 }, { GUI_N("&Levels (2 to 64):"), 2, 64, 20 } },
        [PD_SKETCH] = { { GUI_N("&Tip size (1 to 20):"), 1, 20, 2 } },
        [PD_TWIST] = { { GUI_N("&Amount (degrees):"), -720, 720, 90 } },
        [PD_TILES] = { { GUI_N("&Tile size (4 to 200):"), 4, 200, 40 }, { GUI_N("&Curvature:"), -100, 100, 50 } },
        [PD_RELIEF] = { { GUI_N("&Angle (degrees):"), 0, 359, 45 } },
    };
    int x, y, w, h;
    int v[2] = { 0, 0 };
    unsigned *before;
    target(&x, &y, &w, &h);
    if (kind == PD_BLUR || kind == PD_PIXELATE) {
        char t[16];
        snprintf(t, sizeof t, "%d", kind == PD_BLUR ? 2 : 8);
        if (!gui_ask(win, GUI_T(names[kind]), kind == PD_BLUR ? GUI_T("How far, in pixels (1 to 12):")
                                                              : GUI_T("A block's side, in pixels (2 to 64):"), t, sizeof t))
            return;
        v[0] = atoi(t);
        if (v[0] < (kind == PD_BLUR ? 1 : 2))
            return;
    } else if (kind >= PD_GAUSSIAN) {
        int n = asks[kind][1].label ? 2 : 1;
        if (!ask_values(GUI_T(names[kind]), asks[kind], n))
            return;
        v[0] = asks[kind][0].value, v[1] = n > 1 ? asks[kind][1].value : 0;
    }
    if (!(before = pd_before(P->doc)) || (pd_clean(P->doc), pd_effect_ex(P->doc, kind, v, x, y, w, h)) != 0) {
        free(before);
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory for that."), GUI_MB_OK);
        return;
    }
    show(P->doc->x0, P->doc->y0, P->doc->x1, P->doc->y1);
    if (kind < PD_GAUSSIAN)
        printf("PAINT effect %s %d\n", words[kind], v[0]);
    else
        printf("PAINT effect %s %d %d\n", words[kind], v[0], v[1]);
    fflush(stdout);
    commit(GUI_T(names[kind]), before);
}

/* A layer's command (Layers' menu): the picture before is kept whole for undo, as for a resize. Layer Properties
   asks for the current layer's name, whether it is shown, its opacity and its blend mode (paintdoc.h). */
static struct {
    struct gui_widget *name, *shown, *spin, *mode;
    char vname[24];
    int vshown, v, vmode;
} op;

static void props_button(struct gui_widget *b, int what)
{
    (void)what;
    snprintf(op.vname, sizeof op.vname, "%s", gui_get_text(op.name));  /* (read while the dialog is there) */
    op.vshown = gui_checked(op.shown), op.v = gui_value(op.spin), op.vmode = gui_value(op.mode);
    gui_end_modal(b->win, b->id);
}

static int props_ask(void)                      /* 1: OK */
{
    struct gui_window *d = gui_window(GUI_T("Layer Properties"), 260, 0, GUI_W_DIALOG);
    struct gui_widget *box = gui_vbox(d->root, 6, 8), *form = gui_form(box), *row;
    const struct pd_layer *l = &P->doc->layer[P->doc->cur];
    int i;
    d->owner = win;
    op.name = gui_field(gui_row(form, GUI_T("&Name:"), NULL), 20);
    gui_set_text(op.name, l->name);
    op.mode = gui_choice(gui_row(form, GUI_T("&Blend mode:"), NULL), 12);
    for (i = 0; i < PD_MODES; i++)
        gui_choice_add(op.mode, GUI_T(mode_names[i]));
    gui_set_value(op.mode, l->mode);
    op.spin = gui_spin(gui_row(form, GUI_T("&Opacity (per cent):"), NULL), 0, 100, (l->opacity * 100 + 127) / 255);
    op.shown = gui_check(box, GUI_T("&Shown"), l->visible);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), props_button, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), props_button, 0)->flags |= GUI_CANCEL;
    gui_focus(op.name);
    return gui_modal(d) == 1;                   /* (which closes it) */
}

static void layer_command(int id)
{
    static const char *const names[] = { GUI_N("New Layer"), GUI_N("Duplicate Layer"), GUI_N("Delete Layer"),
                                         GUI_N("Move Layer Up"), GUI_N("Move Layer Down"), GUI_N("Merge Down"),
                                         GUI_N("Show Layer"), GUI_N("Layer Properties") };
    static const char *const words[] = { "add", "copy", "delete", "up", "down", "merge", "shown", "properties" };
    struct pd_kept *k;
    int r = 0;
    if (id == C_LPROPS && !props_ask())
        return;
    if (!(k = pd_keep(P->doc))) {
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory for that."), GUI_MB_OK);
        return;
    }
    switch (id) {
    case C_LADD: r = pd_layer_add(P->doc); break;
    case C_LCOPY: r = pd_layer_copy(P->doc); break;
    case C_LDELETE: r = pd_layer_delete(P->doc); break;
    case C_LUP: r = pd_layer_move(P->doc, 1); break;
    case C_LDOWN: r = pd_layer_move(P->doc, 0); break;
    case C_LMERGE: r = pd_layer_merge(P->doc); break;
    case C_LSHOWN: pd_layer_set(P->doc, P->doc->cur, !P->doc->layer[P->doc->cur].visible, -1); break;
    case C_LPROPS:
        if (op.vname[0])
            snprintf(P->doc->layer[P->doc->cur].name, sizeof P->doc->layer[0].name, "%s", op.vname);
        pd_layer_mode(P->doc, P->doc->cur, op.vmode);
        pd_layer_set(P->doc, P->doc->cur, op.vshown, (op.v * 255 + 50) / 100);
        break;
    }
    if (r != 0) {                               /* (the only layer deleted, the top one moved up: nothing done) */
        pd_kept_free(k);
        return;
    }
    layers_fill();
    gui_damage(P->view);
    pic_dirty(P, 1);
    printf("PAINT layer %s %d of %d", words[id - C_LADD], P->doc->cur + 1, P->doc->n);
    if (id == C_LPROPS) {
        const struct pd_layer *l = &P->doc->layer[P->doc->cur];
        printf(" %s %s %d%%%s", l->name, pd_mode_name(l->mode), (l->opacity * 100 + 127) / 255,
               l->visible ? "" : " hidden");
    }
    printf("\n");
    fflush(stdout);
    gui_undo_push(P->undo, GUI_T(names[id - C_LADD]), kept_swap, kept_swap, k, pd_kept_bytes(k), kept_drop, NULL, 0);
}

static struct {
    struct gui_widget *w, *h, *smooth, *where;
    int vw, vh, vsmooth, vwhere;
} sz;

static void size_button(struct gui_widget *b, int what)
{
    (void)what;
    sz.vw = gui_value(sz.w), sz.vh = gui_value(sz.h);   /* (read while the dialog is there) */
    sz.vsmooth = sz.smooth ? gui_checked(sz.smooth) : 0;
    sz.vwhere = sz.where ? gui_value(sz.where) : 0;
    gui_end_modal(b->win, b->id);
}

/* Resize (canvas 0): every layer scaled to the size asked. Canvas Size (1): the picture kept as it is on a
   canvas that size, at one of nine places; the new part is the second colour's. */
static void resize(int canvas)
{
    static const char *const places[9] = { GUI_N("Top left"), GUI_N("Top"), GUI_N("Top right"), GUI_N("Left"),
                                           GUI_N("Middle"), GUI_N("Right"), GUI_N("Bottom left"), GUI_N("Bottom"),
                                           GUI_N("Bottom right") };
    struct gui_window *d = gui_window(canvas ? GUI_T("Canvas Size") : GUI_T("Resize"), 240, 0, GUI_W_DIALOG);
    struct gui_widget *box = gui_vbox(d->root, 6, 8), *form = gui_form(box), *row;
    struct pd_kept *k;
    int r, i;
    d->owner = win;
    sz.w = gui_spin(gui_row(form, GUI_T("&Width:"), NULL), 1, PD_MAX, P->doc->w);
    sz.h = gui_spin(gui_row(form, GUI_T("&Height:"), NULL), 1, PD_MAX, P->doc->h);
    sz.smooth = sz.where = NULL;
    if (canvas) {
        sz.where = gui_choice(gui_row(form, GUI_T("&Picture at:"), NULL), 12);
        for (i = 0; i < 9; i++)
            gui_choice_add(sz.where, GUI_T(places[i]));
        gui_set_value(sz.where, 4);
    } else {
        sz.smooth = gui_check(box, GUI_T("&Smooth"), 1);
    }
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), size_button, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), size_button, 0)->flags |= GUI_CANCEL;
    r = gui_modal(d);                           /* (which closes it) */
    if (r != 1 || (sz.vw == P->doc->w && sz.vh == P->doc->h))
        return;
    if (!(k = pd_keep(P->doc))
        || (canvas ? pd_canvas(P->doc, sz.vw, sz.vh, sz.vwhere % 3, sz.vwhere / 3, gui_colour_get(second))
                   : pd_resize(P->doc, sz.vw, sz.vh, sz.vsmooth)) != 0) {
        pd_kept_free(k);
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory for a picture that large."), GUI_MB_OK);
        return;
    }
    deselect();
    gui_image_view_set(P->view, P->doc->flat, P->doc->w, P->doc->h, P->doc->w);
    status_parts();
    gui_damage(P->view);
    pic_dirty(P, 1);
    printf("PAINT %s %dx%d\n", canvas ? "canvas" : "resized", P->doc->w, P->doc->h);
    fflush(stdout);
    gui_undo_push(P->undo, canvas ? GUI_T("Canvas Size") : GUI_T("Resize"), kept_swap, kept_swap, k, pd_kept_bytes(k),
                  kept_drop, NULL, 0);
}

/* ---- DOS-era pictures (Image's Flatten and Reduce Colours, phase F): the layers merged into one; the picture
   reduced to a palette of 256 or 16 colours (the best for it, the VGA's own, or a palette file's: JASC's or RIFF's
   PAL, or an 8-bit PCX's own colours), dithered or not, which saving as PCX or BMP then writes as 8 bits. Each is
   one step, the picture before kept whole. */

static void whole_step(const char *name, struct pd_kept *k)     /* the picture changed all over: shown, a step */
{
    deselect();
    gui_image_view_set(P->view, P->doc->flat, P->doc->w, P->doc->h, P->doc->w);
    layers_fill();
    status_parts();
    gui_damage(P->view);
    pic_dirty(P, 1);
    gui_undo_push(P->undo, name, kept_swap, kept_swap, k, pd_kept_bytes(k), kept_drop, NULL, 0);
}

static void flatten(void)
{
    struct pd_kept *k;
    if (P->doc->n < 2)
        return;
    if (!(k = pd_keep(P->doc)) || pd_flatten_all(P->doc, PD_NONE) != 0) {
        pd_kept_free(k);
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory for that."), GUI_MB_OK);
        return;
    }
    printf("PAINT flattened\n");
    fflush(stdout);
    whole_step(GUI_T("Flatten"), k);
}

static struct {
    struct gui_widget *count, *from, *dither;
    int vcount, vfrom, vdither;
} rc = { NULL, NULL, NULL, 0, 0, 1 };

static void reduce_button(struct gui_widget *b, int what)
{
    (void)what;
    if (b->id == 1)                             /* (read while the dialog is there: gui_modal closes it) */
        rc.vcount = gui_value(rc.count), rc.vfrom = gui_value(rc.from), rc.vdither = gui_checked(rc.dither);
    gui_end_modal(b->win, b->id);
}

static void reduce(void)
{
    static const char *const words[] = { "optimal", "vga", "file" };
    static const struct gui_file_opts none;
    static const char *const pal_filters[] = { GUI_N("Palettes and 8-bit PCX pictures|*.PAL;*.PCX"),
                                               GUI_N("All files|*.*"), NULL };
    static char pal_path[260];
    struct gui_window *d = gui_window(GUI_T("Reduce Colours"), 280, 0, GUI_W_DIALOG);
    struct gui_widget *box = gui_vbox(d->root, 6, 8), *form = gui_form(box), *row;
    struct pd_kept *k;
    unsigned pal[256];
    int n = 0, want;
    d->owner = win;
    rc.count = gui_choice(gui_row(form, GUI_T("&Colours:"), NULL), 6);
    gui_choice_add(rc.count, GUI_T("256"));
    gui_choice_add(rc.count, GUI_T("16"));
    gui_set_value(rc.count, rc.vcount);
    rc.from = gui_choice(gui_row(form, GUI_T("&Palette:"), NULL), 16);
    gui_choice_add(rc.from, GUI_T("Best for the picture"));
    gui_choice_add(rc.from, GUI_T("The VGA's own"));
    gui_choice_add(rc.from, GUI_T("From a file..."));
    gui_set_value(rc.from, rc.vfrom);
    rc.dither = gui_check(box, GUI_T("&Dithered (Floyd-Steinberg)"), rc.vdither);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), reduce_button, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), reduce_button, 0)->flags |= GUI_CANCEL;
    if (gui_modal(d) != 1)                      /* (which closes it) */
        return;
    want = rc.vcount ? 16 : 256;
    if (rc.vfrom == 2) {                        /* a palette file's */
        struct gui_file_opts o = none;
        unsigned char *data;
        size_t len = 0;
        o.filters = pal_filters;
        if (!pal_path[0])
            snprintf(pal_path, sizeof pal_path, "%s", P->path[0] ? P->path : glos_boot_root());
        if (!gui_file_dialog_ex(win, GUI_T("Palette"), 0, pal_path, sizeof pal_path, &o))
            return;
        data = pic_read_all(pal_path, &len);
        n = data ? pd_palette_read(data, len, pal) : 0;
        free(data);
        if (!n) {
            gui_message(win, GUI_T("Paint"), GUI_T("That is no palette Paint knows: a JASC or RIFF palette (.PAL), or an 8-bit PCX picture."),
                        GUI_MB_OK);
            return;
        }
        n = n < want ? n : want;
    }
    if (!(k = pd_keep(P->doc)) || pd_flatten_all(P->doc, 0xFFFFFF) != 0) {
        pd_kept_free(k);
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory for that."), GUI_MB_OK);
        return;
    }
    if (rc.vfrom == 0)
        n = pd_palette_optimal(P->doc, want, pal);
    else if (rc.vfrom == 1)
        n = pd_palette_vga(pal, want);
    if (pd_reduce(P->doc, pal, n, rc.vdither) != 0) {
        pd_swap(P->doc, k);                     /* (the flattening undone: nothing changed) */
        pd_kept_free(k);
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory for that."), GUI_MB_OK);
        return;
    }
    printf("PAINT reduced %d %s %s\n", n, words[rc.vfrom], rc.vdither ? "dithered" : "plain");
    fflush(stdout);
    whole_step(GUI_T("Reduce Colours"), k);
}

/* ---- the tools */

static int tolerant(int t) { return t == T_FILL || t == T_WAND; }

static void choose(int t)
{
    int i;
    tool = t;
    gui_visible(tip_label, !tolerant(t));      /* (the tip's width, or the tolerance: the one this tool has) */
    gui_visible(tip_spin, !tolerant(t));
    gui_visible(tol_label, tolerant(t));
    gui_visible(tol_spin, tolerant(t));
    for (i = 0; i < T_COUNT; i++)
        gui_command_check(win, C_TOOL + i, i == t);
    gui_set_text(status, GUI_T(tools[t].tip));
    printf("PAINT tool %s\n", tools[t].name);
    fflush(stdout);
}

static int tip(void)                    /* the tip's width: the pencil's is a pixel */
{
    return tool == T_PENCIL ? 1 : gui_value(tip_spin);
}

/* The shape being dragged out, from where the button went down to (x, y). */
static void shape(int x, int y)
{
    unsigned fill = filled ? drag.other : PD_NONE;
    if (tool == T_LINE)
        pd_line(P->doc, drag.x0, drag.y0, x, y, drag.colour, tip());
    else if (tool == T_RECT)
        pd_rect(P->doc, drag.x0, drag.y0, x, y, drag.colour, tip(), fill);
    else if (tool == T_RRECT)
        pd_rrect(P->doc, drag.x0, drag.y0, x, y, drag.colour, tip(), fill, RRECT_RADIUS);
    else if (tool == T_GRADIENT)                /* (from the button's colour to the other) */
        pd_gradient(P->doc, drag.x0, drag.y0, x, y, drag.colour, drag.other, radial);
    else
        pd_ellipse(P->doc, drag.x0, drag.y0, x, y, drag.colour, tip(), fill);
    show(P->doc->x0, P->doc->y0, P->doc->x1, P->doc->y1);
}

/* ---- the Text tool (phase E): a press on the picture asks for a line of text and its font (GLOS's own faces and
   sizes: the toolkit's font dialog), and the letters are put on the current layer in the button's colour, their
   top left corner where the press was: one step to P->undo. The letters are drawn by the 2D library into a picture
   of their own, and the pixels they took are stamped on the layer (pd_stamp). */
static struct gui_fontspec text_font = { GUI_FONT_SANS, 1 };
static struct {
    struct gui_window *win;
    struct gui_widget *field;
    char text[160];
} tx;

static void text_button(struct gui_widget *b, int what)
{
    (void)what;
    if (b->id == 1) {                           /* (read while the dialog is there: gui_modal closes it) */
        snprintf(tx.text, sizeof tx.text, "%s", gui_get_text(tx.field));
        gui_end_modal(tx.win, 1);
    } else if (b->id == 2) {
        gui_end_modal(tx.win, 0);
    } else {
        gui_font_dialog(tx.win, GUI_T("Font"), &text_font);
    }
}

static void text_at(int x, int y, unsigned colour)
{
    struct gui_widget *box, *row;
    const struct gfx_font *f;
    struct gfx_surface s;
    unsigned *px, *before;
    unsigned char *mask;
    int w, h, i;
    tx.win = gui_window(GUI_T("Text"), 300, 0, GUI_W_DIALOG);
    tx.win->owner = win;
    box = gui_vbox(tx.win->root, 6, 8);
    gui_label(box, GUI_T("The text to put on the picture:"));
    tx.field = gui_field(box, 36);
    gui_set_text(tx.field, tx.text);
    row = gui_hbox(box, 6, 0);
    gui_button(row, GUI_T("&Font..."), text_button, 3);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), text_button, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), text_button, 2)->flags |= GUI_CANCEL;
    gui_focus(tx.field);
    if (gui_modal(tx.win) != 1 || !tx.text[0])  /* (which closes it) */
        return;
    f = gui_font_get(text_font.face, text_font.size);
    if (!f)
        f = gui_font;
    w = gfx_text_width(f, tx.text, -1) + 2, h = f->height;
    if (w < 1 || h < 1 || !(px = calloc((size_t)w * (size_t)h, sizeof *px)))
        return;
    if (!(mask = malloc((size_t)w * (size_t)h)) || !(before = pd_before(P->doc))) {
        free(px);
        free(mask);
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory to draw on this picture."), GUI_MB_OK);
        return;
    }
    gfx_init(&s, px, w, h, (unsigned)w * sizeof *px, &gfx_fmt888);
    gfx_text(&s, 1, 0, f, tx.text, -1, 0xFFFFFF);
    for (i = 0; i < w * h; i++)
        mask[i] = (px[i] & 0xFFFFFF) != 0;
    pd_clean(P->doc);
    pd_stamp(P->doc, mask, w, h, x, y, colour);
    show(P->doc->x0, P->doc->y0, P->doc->x1, P->doc->y1);
    printf("PAINT text %d,%d %dx%d %06X %s\n", x, y, w, h, colour, tx.text);
    fflush(stdout);
    commit(GUI_T("Text"), before);
    free(px);
    free(mask);
}

static void press(struct gui_ev *e, int x, int y)
{
    unsigned a = gui_colour_get(first), b = gui_colour_get(second);
    unsigned colour = e->button == 1 ? a : b, other = e->button == 1 ? b : a;
    if (tool == T_TEXT) {
        text_at(x, y, colour);
        return;
    }
    if (tool == T_WAND) {                       /* the pixels like the one clicked: the selection */
        int sx = 0, sy = 0, sw = 0, sh = 0;
        unsigned char *m = pd_wand(P->doc, x, y, gui_value(tol_spin) * 255 / 100, global, &sx, &sy, &sw, &sh);
        deselect();
        if (m)
            select_shape(sx, sy, sw, sh, m);
        printf("PAINT select wand %d,%d %dx%d\n", P->sel.x, P->sel.y, P->sel.w, P->sel.h);
        fflush(stdout);
        return;
    }
    if (tool == T_SELECT || tool == T_OVALSEL) {        /* a shape dragged out; a click takes the selection away */
        deselect();
        drag.on = 1, drag.pic = P;
        drag.button = e->button;
        drag.x0 = drag.lx = x, drag.y0 = drag.ly = y;
        return;
    }
    if (tool == T_PICK) {
        if (x >= 0 && y >= 0 && x < P->doc->w && y < P->doc->h) {
            unsigned c = pd_get(P->doc, x, y);
            gui_colour_set(e->button == 1 ? first : second, c);
            printf("PAINT pick %06X\n", c);
            fflush(stdout);
        }
        return;
    }
    if (tool == T_ERASER)                       /* (the paper's colour on the bottom layer; over another, clear) */
        colour = P->doc->cur ? PD_CLEAR : b;
    if (!(drag.before = pd_before(P->doc))) {
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory to draw on this picture."), GUI_MB_OK);
        return;
    }
    pd_clean(P->doc);
    if (tool == T_FILL) {
        long n = pd_fill_ex(P->doc, x, y, colour, gui_value(tol_spin) * 255 / 100, global);
        show(P->doc->x0, P->doc->y0, P->doc->x1, P->doc->y1);
        printf("PAINT fill %ld %06X\n", n, colour);
        fflush(stdout);
        commit(GUI_T(tools[T_FILL].step), drag.before);
        drag.before = NULL;
        return;
    }
    drag.on = 1, drag.pic = P;
    drag.button = e->button, drag.colour = colour, drag.other = other;
    drag.x0 = drag.lx = x, drag.y0 = drag.ly = y;
    if (tool <= T_ERASER) {
        pd_dot(P->doc, x, y, colour, tip());
        show(P->doc->x0, P->doc->y0, P->doc->x1, P->doc->y1);
    } else {
        shape(x, y);
    }
}

static void move(int x, int y)
{
    if (tool == T_SELECT || tool == T_OVALSEL) {
        if (tool == T_SELECT)
            select_rect(drag.x0, drag.y0, x, y);
        else
            select_oval(drag.x0, drag.y0, x, y);
        drag.lx = x, drag.ly = y;
        return;
    }
    if (tool <= T_ERASER) {                     /* a stroke: one more piece of it */
        int s = tip(), ax = x < drag.lx ? x : drag.lx, ay = y < drag.ly ? y : drag.ly;
        int bx = x < drag.lx ? drag.lx : x, by = y < drag.ly ? drag.ly : y;
        pd_line(P->doc, drag.lx, drag.ly, x, y, drag.colour, s);
        show(ax - s, ay - s, bx + s + 1, by + s + 1);
    } else {                                    /* a shape: the last one taken away, this one drawn */
        pd_restore(P->doc, drag.before);
        shape(x, y);
    }
    drag.lx = x, drag.ly = y;
}

static void release(int x, int y)
{
    if (tool == T_SELECT || tool == T_OVALSEL) {
        if (tool == T_SELECT)
            select_rect(drag.x0, drag.y0, x, y);
        else
            select_oval(drag.x0, drag.y0, x, y);
        drag.on = 0;
        printf("PAINT select %s%d,%d %dx%d\n", tool == T_OVALSEL ? "ellipse " : "", P->sel.x, P->sel.y, P->sel.w,
               P->sel.h);
        fflush(stdout);
        return;
    }
    if (x != drag.lx || y != drag.ly)
        move(x, y);
    drag.on = 0;
    printf("PAINT drew %s %d,%d %d,%d %06X\n", tools[tool].name, drag.x0, drag.y0, x, y, drag.colour);
    fflush(stdout);
    commit(GUI_T(tools[tool].step), drag.before);
    drag.before = NULL;
}

static int key(struct gui_window *w, struct gui_ev *e);

/* A stroke or a selection under way, ended where it is: its picture stops being the active one (Ctrl+F6 with the
   button held, a picture closed or handed over). */
static void drag_stop(void)
{
    if (!drag.on || drag.pic != P || !P)
        return;
    if (tool == T_SELECT || tool == T_OVALSEL)
        drag.on = 0;
    else
        release(drag.lx, drag.ly);
}

/* A picture's view's events: the tools' on the active picture; where the pointer is, over any. */
static int tool_event(struct gui_widget *w, struct gui_ev *e, int x, int y)
{
    struct pic *p = w->win ? w->win->user : NULL;
    if (!p)
        return 0;
    switch (e->type) {
    case GUI_EV_KEY:
        return key(win, e);
    case GUI_EV_PRESS:
        if (drag.on || p != P || (e->button != 1 && e->button != 2))
            return drag.on;                     /* (the middle button moves the picture: the view's own) */
        press(e, x, y);
        return 1;
    case GUI_EV_MOVE: {
        char t[40];
        if (x >= 0 && y >= 0 && x < p->doc->w && y < p->doc->h) {
            snprintf(t, sizeof t, "%d, %d", x, y);
            gui_set_text(status, t);
        }
        if (!drag.on || drag.pic != p)
            return 0;
        move(x, y);
        return 1;
    }
    case GUI_EV_RELEASE:
        if (!drag.on || drag.pic != p || e->button != drag.button)
            return drag.on;
        release(x, y);
        return 1;
    }
    return 0;
}

/* ---- the pictures: each an MDI child; a new one, one opened, saved, closed */

static void zoomed(struct gui_widget *w, int what);
static void pic_closing(struct gui_window *w);
static int pic_save(struct gui_window *w);

/* Another picture is the active one (the area's GUI_ON_SELECT; NULL: the last has gone): the toolbar, the status
   bar, the layers' list, Undo and Redo and the History panel are its from now on. */
static void point_at(struct pic *n)
{
    char name[128];
    struct pic *was = P;
    drag_stop();
    P = n;
    gui_undo_list_set(history_list, n ? n->undo : no_undo);
    if (was)
        gui_undo_commands(was->undo, NULL, 0, 0);
    gui_undo_commands(n ? n->undo : no_undo, win, C_UNDO, C_REDO);
    gui_command_enable(win, C_SAVE, n != NULL);
    gui_command_enable(win, C_IN, n != NULL);
    gui_command_enable(win, C_OUT, n != NULL);
    layers_fill();
    status_parts();
    printf("PAINT picture %s %d\n", n ? pic_name(n, name, sizeof name) : "none", gui_mdi_count(area));
    fflush(stdout);
}

static void area_on(struct gui_widget *w, int what)
{
    struct gui_window *c = gui_mdi_active(w);
    struct pic *n = c ? c->user : NULL;
    if (what == GUI_ON_SELECT && n != P)
        point_at(n);
}

/* A picture made a child of the area, d its document (taken over), shown as the active one: maximised if it is the
   only one (Paint's window as it was before M3), else as the others are (the toolkit's). NULL: no memory. */
static struct pic *pic_new(struct pd_doc *d, const char *path)
{
    struct pic *p = calloc(1, sizeof *p);
    char name[128];
    int cw, ch;
    if (!p || !(p->undo = gui_undo_new(8u << 20))) {
        free(p);
        pd_free(d);
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory for another picture."), GUI_MB_OK);
        return NULL;
    }
    p->doc = d;
    snprintf(p->path, sizeof p->path, "%s", path ? path : "");
    cw = d->w < 160 ? 160 : d->w > 360 ? 360 : d->w;   /* (its size when not maximised: the picture's, within bounds) */
    ch = d->h < 120 ? 120 : d->h > 260 ? 260 : d->h;
    p->win = gui_mdi_child(area, pic_name(p, name, sizeof name), cw, ch);
    p->win->user = p;
    p->win->on_close = pic_closing;
    gui_window_on_save(p->win, pic_save);
    gui_window_icon(p->win, "file-image");
    p->view = gui_image_view(p->win->root);
    gui_grow(p->view, 1);
    gui_cview_on_event(p->view, tool_event);
    gui_cview_style(p->view, GUI_CV_CENTRE | GUI_CV_RING | GUI_CV_TOOLS, 0);    /* (the left button is the tools') */
    gui_cview_cursor(p->view, GLOS_CURSOR_CROSS);
    gui_on(p->view, zoomed, 0);
    p->win->focus = p->view;
    gui_image_view_set(p->view, d->flat, d->w, d->h, d->w);
    gui_cview_zoom(p->view, 100);
    if (!gui_mdi_active(area))
        gui_mdi_state(p->win, GLOS_WS_MAX);
    gui_show(p->win, 1);                        /* (made the active one: point_at) */
    return p;
}

static void pic_free(struct pic *p)
{
    if (drag.pic == p)
        drag.on = 0, drag.pic = NULL;
    free(p->sel.mask);
    pd_free(p->doc);
    gui_undo_free(p->undo);
    free(p);
}

static int pristine(const struct pic *p)       /* untitled and unchanged: the one Paint starts with, or a New one */
{
    return p && !p->path[0] && !p->dirty;
}

/* A document opened or made: the active picture's if that is pristine (replaced: Paint started with a file, Open just
   after New), else a new picture's. 0: no memory for another. */
static int adopt(struct pd_doc *d, const char *p)
{
    drag_stop();                                /* (a stroke under way, a file handed over: the stroke first, so
                                                   the picture it was on is changed, and kept) */
    if (!pristine(P))
        return pic_new(d, p) != NULL;
    pd_free(P->doc);
    P->doc = d;
    snprintf(P->path, sizeof P->path, "%s", p ? p : "");
    pic_dirty(P, 0);
    gui_undo_clear(P->undo);
    deselect();
    gui_image_view_set(P->view, P->doc->flat, P->doc->w, P->doc->h, P->doc->w);
    layers_fill();
    gui_cview_zoom(P->view, 100);
    gui_cview_scroll(P->view, 0, 0);
    retitle(P);
    status_parts();
    gui_damage(P->view);
    return 1;
}

static int save_to(const char *p)
{
    if (ora_is(p)) {                            /* Paint's own layered pictures: OpenRaster, the layers as they are */
        int r = ora_save(p, P->doc);
        if (r != 0) {
            gui_message(win, GUI_T("Paint"), r == -3 ? GUI_T("There isn't the memory to save this picture.")
                                                     : GUI_T("The picture couldn't be written there."), GUI_MB_OK);
            return 0;
        }
        if (p != P->path)                       /* (File's Save gives the picture's own path: not copied over
                                                   itself, which the C library may leave empty) */
            snprintf(P->path, sizeof P->path, "%s", p);
        pic_dirty(P, 0);
        retitle(P);
        printf("PAINT saved %s %dx%d layers %d\n", p, P->doc->w, P->doc->h, P->doc->n);
        fflush(stdout);
        return 1;
    }
    unsigned *out;
    unsigned char *idx = P->doc->npal && pic_can_write8(p) ? pd_indices(P->doc, 0xFFFFFF) : NULL;
    int r = -3, eight = idx != NULL;
    if (idx) {                                  /* (reduced to a palette and not drawn on since: 8 bits, PCX or BMP) */
        r = pic_write8(p, idx, P->doc->w, P->doc->h, P->doc->pal, P->doc->npal);
        free(idx);
    } else if ((out = malloc((size_t)P->doc->w * (size_t)P->doc->h * sizeof *out)) != NULL) {
        pd_render(P->doc, out, 0xFFFFFF);       /* as it shows, what is clear white: not the chequered ground */
        r = pic_write(p, out, P->doc->w, P->doc->h, 0);
        free(out);
    }
    if (r != 0) {
        gui_message(win, GUI_T("Paint"), r == -2 ? GUI_T("Paint saves PNG, BMP, PCX, JPG and ORA (its layers kept) pictures: give the name one of those ends.")
                                         : r == -3 ? GUI_T("There isn't the memory to save this picture.")
                                                   : GUI_T("The picture couldn't be written there."), GUI_MB_OK);
        return 0;
    }
    if (p != P->path)                           /* (as above) */
        snprintf(P->path, sizeof P->path, "%s", p);
    pic_dirty(P, 0);
    retitle(P);
    printf("PAINT saved %s %dx%d%s\n", p, P->doc->w, P->doc->h, eight ? " 8-bit" : "");
    fflush(stdout);
    return 1;
}

static const char *const filters[] = { GUI_N("Pictures|*.PNG;*.JPG;*.BMP;*.GIF;*.TGA;*.PNM;*.PPM;*.PGM;*.PCX;*.ORA"),
                                       GUI_N("All files|*.*"), NULL };
static const char *const save_filters[] = { GUI_N("PNG|*.PNG"), GUI_N("BMP|*.BMP"), GUI_N("JPEG|*.JPG"),
                                            GUI_N("PCX|*.PCX"), GUI_N("OpenRaster, with its layers|*.ORA"), NULL };

static int save_as(void)
{
    static const char *const ends[] = { ".PNG", ".BMP", ".JPG", ".PCX", ".ORA" };
    struct gui_file_opts o;
    char p[260];
    memset(&o, 0, sizeof o);
    o.filters = save_filters;
    snprintf(p, sizeof p, "%s", P->path[0] ? P->path : glos_boot_root());
    if (!gui_file_dialog_ex(win, GUI_T("Save As"), 1, p, sizeof p, &o))
        return 0;
    if (!pic_ext(gui_path_name(p))[0] && strlen(p) + 5 < sizeof p)     /* (no end: the kind chosen's) */
        strcat(p, ends[o.filter >= 0 && o.filter < 5 ? o.filter : 0]);
    return save_to(p);
}

static int save(void)
{
    return P->path[0] && (pic_can_write(P->path) || ora_is(P->path)) ? save_to(P->path) : save_as();
}

/* A picture's changes not saved, before it goes: saved, let go (1), or the going called off (0). The picture asked
   about is made the active one first, so that it is the one shown (and the one saved). */
static int let_go(struct pic *p)
{
    char t[300], name[128];
    int r;
    if (!p->dirty)
        return 1;
    if (p != P)
        gui_mdi_activate(p->win);
    snprintf(t, sizeof t, GUI_T("Save the changes to %s?"), pic_name(p, name, sizeof name));
    r = gui_message(win, GUI_T("Paint"), t, GUI_MB_YESNOCANCEL);
    return r == GUI_YES ? P == p && save() : r == GUI_NO;
}

/* (2.40) The toolkit's Save as GLOS ends (gui_window_on_save): the picture made the active one (the toolkit has
   done so already) and saved as File's Save does it. 0 saved. */
static int pic_save(struct gui_window *w)
{
    struct pic *p = w->user;
    if (p && p != P)
        gui_mdi_activate(w);
    return p && P == p && save() ? 0 : -1;
}

/* A picture's close box, Ctrl+F4, File's Close, the Window menu's, Exit (gui_mdi_close_all): its changes first. */
static void pic_closing(struct gui_window *w)
{
    struct pic *p = w->user;
    char name[128];
    if (p && p != P)                            /* (the one going is the active one: the panels leave it as it goes) */
        gui_mdi_activate(w);
    if (!p || !let_go(p))
        return;                                 /* (Cancel: it stays, and Exit stops there) */
    printf("PAINT closed %s\n", pic_name(p, name, sizeof name));
    fflush(stdout);
    w->user = NULL;
    gui_close(w);                               /* (another picture the active one, or none: point_at) */
    pic_free(p);
}

static int open_file(const char *p)
{
    unsigned char *d;
    unsigned *px;
    struct pd_doc *n;
    size_t len = 0;
    int w = 0, h = 0;
    char kind[8], t[300], name[128];
    if (ora_is(p)) {                            /* (Paint's own: its layers) */
        int err = 0;
        if (!(n = ora_load(p, &err))) {
            snprintf(t, sizeof t, err == -2 ? GUI_T("%s has more layers than Paint takes (16), or is too large.")
                                  : err == -3 ? GUI_T("There isn't the memory to open %s.")
                                              : GUI_T("%s isn't a picture Paint can open."),
                     gui_dos_text(gui_path_name(p), name, sizeof name));
            gui_message(win, GUI_T("Paint"), t, GUI_MB_OK);
            return 0;
        }
        if (!adopt(n, p))
            return 0;
        printf("PAINT open %s %dx%d ORA layers %d\n", p, P->doc->w, P->doc->h, P->doc->n);
        fflush(stdout);
        return 1;
    }
    if (!(d = pic_read_all(p, &len))) {
        gui_message(win, GUI_T("Paint"), GUI_T("The file isn't there."), GUI_MB_OK);
        return 0;
    }
    px = pic_decode(d, len, p, &w, &h, kind, sizeof kind, 0xFFFFFF);
    if (!px || w > PD_MAX || h > PD_MAX || !(n = pd_from(px, w, h))) {
        free(px);
        free(d);
        snprintf(t, sizeof t, GUI_T("%s isn't a picture Paint can open."), gui_dos_text(gui_path_name(p), name, sizeof name));
        gui_message(win, GUI_T("Paint"), t, GUI_MB_OK);
        return 0;
    }
    if (!strcmp(kind, "PCX"))                   /* (an 8-bit PCX's palette is the picture's: saved so again) */
        n->npal = pd_palette_read(d, len, n->pal) == 256 ? 256 : 0;
    free(d);
    if (!adopt(n, p))
        return 0;
    printf("PAINT open %s %dx%d %s%s\n", p, w, h, kind, P->doc->npal ? " 8-bit" : "");
    fflush(stdout);
    return 1;
}

/* (M6) A file handed to this Paint while it runs (SHELL's OPEN with PAINT.EXE: Images' Edit in Paint, Files' Open of
   a kind whose program Paint is; gui_on_open): opened as a picture of its own (the untitled one replaced). */
static void handed(const char *path, const char *verb)
{
    printf("PAINT handed %s %s\n", path, verb);
    fflush(stdout);
    open_file(path);
}

/* Edit's Paste as New Picture: what Paste would paste, a picture of its own (paint.md's "a new picture"). */
static void paste_new(void)
{
    int w = 0, h = 0;
    unsigned *px = clip.px ? NULL : gui_clip_get_image(&w, &h);       /* (the desktop's picture, or Paint's own) */
    struct pd_doc *n;
    if (clip.px && (px = malloc((size_t)clip.w * (size_t)clip.h * sizeof *px)) != NULL) {
        memcpy(px, clip.px, (size_t)clip.w * (size_t)clip.h * sizeof *px);
        w = clip.w, h = clip.h;
    }
    if (!px) {
        printf("PAINT paste none\n");
        fflush(stdout);
        return;
    }
    if (w > PD_MAX || h > PD_MAX || !(n = pd_from(px, w, h))) {
        free(px);
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory for a picture that large."), GUI_MB_OK);
        return;
    }
    if (!adopt(n, NULL))
        return;
    pic_dirty(P, 1);                            /* (a picture never saved, with something in it) */
    printf("PAINT paste new %dx%d\n", w, h);
    fflush(stdout);
}

/* New's question: how large. */
static struct {
    struct gui_widget *w, *h;
    int vw, vh;
} nd;

static void new_button(struct gui_widget *b, int what)
{
    (void)what;
    nd.vw = gui_value(nd.w), nd.vh = gui_value(nd.h);   /* (read while the dialog is there) */
    gui_end_modal(b->win, b->id);
}

static void new_picture(void)
{
    struct gui_window *d = gui_window(GUI_T("New Picture"), 220, 0, GUI_W_DIALOG);
    struct gui_widget *box = gui_vbox(d->root, 6, 8), *form = gui_form(box), *row;
    struct pd_doc *n;
    int r;
    d->owner = win;
    nd.w = gui_spin(gui_row(form, GUI_T("&Width:"), NULL), 1, PD_MAX, P ? P->doc->w : 320);
    nd.h = gui_spin(gui_row(form, GUI_T("&Height:"), NULL), 1, PD_MAX, P ? P->doc->h : 240);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), new_button, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), new_button, 0)->flags |= GUI_CANCEL;
    r = gui_modal(d);                           /* (which closes it) */
    if (r != 1)
        return;
    if (!(n = pd_new(nd.vw, nd.vh, 0xFFFFFF))) {
        gui_message(win, GUI_T("Paint"), GUI_T("There isn't the memory for a picture that large."), GUI_MB_OK);
        return;
    }
    if (!adopt(n, NULL))
        return;
    printf("PAINT new %dx%d\n", nd.vw, nd.vh);
    fflush(stdout);
}

/* ---- View's Keep Session (M3): the pictures open at the end, as Notepad's session is, in PAINT.CFG beside the
   program: "session 1", a picture's file a line ("file PATH", in the order they were made) and, when every picture
   has a file, their places ("places " and gui_mdi_save's line); Paint started with no file opens them again, and
   puts them back in their places if every one was opened. */
static void session_save(void)
{
    char cfg[240], line[1024];
    int i, all = 1;
    FILE *f;
    snprintf(cfg, sizeof cfg, "%s\\PAINT.CFG", home);
    if (!home[0] || !(f = gui_fopen(cfg, "w")))
        return;
    fprintf(f, "session %d\n", session);
    for (i = 0; session && i < gui_mdi_count(area); i++) {
        struct pic *p = gui_mdi_at(area, i)->user;
        if (p && p->path[0])
            fprintf(f, "file %s\n", p->path);
        else
            all = 0;
    }
    if (session && all && gui_mdi_count(area) && gui_mdi_save(area, line, sizeof line) > 0)
        fprintf(f, "places %s\n", line);
    fclose(f);
}

static void session_load(int files)
{
    char cfg[240], line[1100], places[1100];
    int want = 0, got = 0;
    FILE *f;
    snprintf(cfg, sizeof cfg, "%s\\PAINT.CFG", home);
    if (!home[0] || !(f = gui_fopen(cfg, "r")))
        return;
    places[0] = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "session ", 8))
            session = atoi(line + 8) != 0;
        else if (!strncmp(line, "file ", 5) && files && session && line[5])
            want++, got += open_file(line + 5);
        else if (!strncmp(line, "places ", 7))
            snprintf(places, sizeof places, "%s", line + 7);
    }
    fclose(f);
    if (files && session && want && got == want && places[0])
        gui_mdi_load(area, places);
    if (files && session && want)
        printf("PAINT session %d of %d%s\n", got, want, got == want && places[0] ? " placed" : "");
}

/* ---- the commands */

/* Alt+F4, File's Exit: each picture asked about its changes, the front one first (gui_mdi_close_all); the session
   kept before (the pictures open now). */
static void closing(struct gui_window *w)
{
    (void)w;
    session_save();
    if (gui_mdi_close_all(area) == 0)
        gui_quit(0);
}

static int needs_pic(int id)                    /* a command on the active picture (with none open: nothing done) */
{
    return id != C_NEW && id != C_OPEN && id != C_EXIT && id != C_FILLED && id != C_HISTORY
           && id != C_RADIAL && id != C_GLOBAL && id != C_PASTE_NEW && id != C_SESSION
           && !(id >= C_TOOL && id < C_TOOL + T_COUNT);
}

static void command(struct gui_window *w, int id)
{
    char p[260];
    struct gui_file_opts o;
    (void)w;
    if (drag.on)
        return;                                 /* (a stroke is under way: nothing else until the button is up) */
    if (!P && needs_pic(id))
        return;
    if (id >= C_TOOL && id < C_TOOL + T_COUNT) {
        choose(id - C_TOOL);
        return;
    }
    if (id > C_TURN && id <= C_TURN + PD_OVER) {
        turn(id - C_TURN);
        return;
    }
    if (id >= C_LADD && id <= C_LPROPS) {
        layer_command(id);
        return;
    }
    if (id >= C_CUT && id <= C_CROP) {
        edit_command(id);
        return;
    }
    if (id > C_EFFECT && id <= C_EFFECT + PD_RELIEF) {
        effect(id - C_EFFECT);
        return;
    }
    if (id > C_ADJUST && id <= C_ADJUST + PD_POSTERIZE) {
        adjust(id - C_ADJUST);
        return;
    }
    switch (id) {
    case C_NEW: new_picture(); break;           /* (M3: a picture of its own, the others left open) */
    case C_OPEN:
        memset(&o, 0, sizeof o);
        o.filters = filters;
        snprintf(p, sizeof p, "%s", P && P->path[0] ? P->path : glos_boot_root());
        if (gui_file_dialog_ex(win, GUI_T("Open"), 0, p, sizeof p, &o))
            open_file(p);
        break;
    case C_SAVE: save(); break;
    case C_SAVEAS: save_as(); break;
    case C_CLOSE: pic_closing(P->win); break;   /* (as its close box: its changes asked about) */
    case C_PASTE_NEW: paste_new(); break;
    case C_EXIT: closing(win); break;
    case C_UNDO: gui_undo(P->undo); break;
    case C_REDO: gui_redo(P->undo); break;
    case C_IN: gui_cview_zoom(P->view, gui_cview_get_zoom(P->view) < 800 ? gui_cview_get_zoom(P->view) * 2 : 800);
        break;
    case C_OUT: gui_cview_zoom(P->view, gui_cview_get_zoom(P->view) > 25 ? gui_cview_get_zoom(P->view) / 2 : 25); break;
    case C_SESSION:                             /* View's Keep Session: the pictures open at the end, opened again */
        session = !session;
        gui_menu_check(view_menu, C_SESSION, session);
        session_save();
        printf("PAINT session %s\n", session ? "kept" : "not kept");
        fflush(stdout);
        break;
    case C_ACTUAL: gui_cview_zoom(P->view, 100); break;
    case C_FIT: gui_cview_zoom(P->view, 0); break;
    case C_RESIZE: resize(0); break;
    case C_FLATTEN: flatten(); break;
    case C_CURVES: curves(); break;
    case C_REDUCE: reduce(); break;
    case C_CANVAS: resize(1); break;
    case C_FILLED:
        filled = !filled;
        gui_command_check(win, C_FILLED, filled);
        gui_menu_check(tools_menu, C_FILLED, filled);
        printf("PAINT filled %d\n", filled);
        fflush(stdout);
        break;
    case C_HISTORY:                             /* the History panel shown or hidden: every step, the undone greyed;
                                                   a row chosen (the mouse, the arrows) undoes or redoes to it */
        history_on = !history_on;
        gui_visible(history, history_on);
        gui_menu_check(view_menu, C_HISTORY, history_on);
        gui_relayout(win);
        printf("PAINT history %d\n", history_on);
        fflush(stdout);
        break;
    case C_RADIAL:
        radial = !radial;
        gui_menu_check(tools_menu, C_RADIAL, radial);
        printf("PAINT radial %d\n", radial);
        fflush(stdout);
        break;
    case C_GLOBAL:
        global = !global;
        gui_menu_check(tools_menu, C_GLOBAL, global);
        printf("PAINT global %d\n", global);
        fflush(stdout);
        break;
    }
    status_parts();
    if (P)
        gui_damage(P->view);
}

static int key(struct gui_window *w, struct gui_ev *e)
{
    int i, k, c = (int)e->ch;
    (void)w;
    if (e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT))
        return 0;
    if (c >= 'A' && c <= 'Z')
        c += 32;
    for (k = 0; c && k < 2; k++)                /* (a tool with Shift first, if Shift is down; then by the letter) */
        for (i = 0; i < T_COUNT; i++)
            if (c == tools[i].key && (k || tools[i].shift == ((e->mods & GLOS_MOD_SHIFT) != 0))) {
                command(win, C_TOOL + i);
                return 1;
            }
    if (e->key == GUI_K_ESC && P && P->sel.w) { /* (Esc: the selection taken away) */
        deselect();
        return 1;
    }
    if (c == '[' || c == ']') {                 /* (the tip a pixel thinner or wider; the tolerance by 5 per cent) */
        struct gui_widget *sp = tolerant(tool) ? tol_spin : tip_spin;
        int lo = tolerant(tool) ? 0 : 1, hi = tolerant(tool) ? 100 : 64;
        int v = gui_value(sp) + (c == ']' ? 1 : -1) * (tolerant(tool) ? 5 : 1);
        gui_set_value(sp, v < lo ? lo : v > hi ? hi : v);
        return 1;
    }
    return 0;
}

static void pal_on(struct gui_widget *w, int what)
{
    unsigned a = gui_palette_get(w, 0), b = gui_palette_get(w, 1);
    if (what != GUI_ON_SELECT)
        return;
    if (a != prev0)                             /* (which of the two was taken: the one that is another now) */
        gui_colour_set(first, a);
    if (b != prev1)
        gui_colour_set(second, b);
    if (a == prev0 && b == prev1)               /* (the same swatch again: the first colour's, as a left click) */
        gui_colour_set(first, a);
    prev0 = a, prev1 = b;
    printf("PAINT colours %06X %06X\n", gui_colour_get(first), gui_colour_get(second));
    fflush(stdout);
}

static void resized(struct gui_window *w)
{
    (void)w;
    status_parts();
}

static void zoomed(struct gui_widget *w, int what)
{
    if (what == GUI_ON_CHANGE && P && w == P->view)
        status_parts();
}

int main(int argc, char **argv)
{
    static const char *const credits[] = {
        GUI_N("stb_image 2.30 and stb_image_write 1.18 by Sean Barrett: pictures read, and written as PNG, BMP and "
              "JPEG; MIT or public domain"), NULL };
    static struct gui_about2 about;
    struct gui_menubar *bar;
    struct gui_menu *m;
    struct gui_widget *tb, *row;
    int i;
    if (gui_init(argc, argv) != 0) {
        printf("PAINT no GLOS\n");
        return 1;
    }
    {                                           /* its own folder, as DOS writes it: PAINT.CFG's place (Notepad's) */
        char *q;
        snprintf(home, sizeof home, "%s", argv[0]);
        for (q = home; *q; q++)
            *q = *q == '/' ? '\\' : (*q >= 'a' && *q <= 'z') ? (char)(*q - 32) : *q;
        if ((q = strrchr(home, '\\')) != NULL)
            *q = 0;
        else
            home[0] = 0;
    }
    win = gui_window(GUI_T("Paint"), 560, 420, 0);
    gui_window_icon(win, "app-paint");
    win->on_command = command;
    win->on_key = key;
    win->on_close = closing;
    win->on_resize = resized;
    no_undo = gui_undo_new(0);
    arc_files(gui_fopen, gui_unlink, gui_rename);       /* (the toolkit's: they know DOS's paths on the host too) */
    bar = gui_menubar(win);
    m = gui_menu(bar, GUI_T("&File"));
    gui_menu_item(m, GUI_T("&New..."), C_NEW, GUI_T("Ctrl+N"));
    gui_menu_item(m, GUI_T("&Open..."), C_OPEN, GUI_T("Ctrl+O"));
    gui_menu_item(m, GUI_T("&Save"), C_SAVE, GUI_T("Ctrl+S"));
    gui_menu_item(m, GUI_T("Save &As..."), C_SAVEAS, NULL);
    gui_menu_item(m, GUI_T("&Close"), C_CLOSE, GUI_T("Ctrl+F4"));
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("E&xit"), C_EXIT, NULL);
    m = gui_menu(bar, GUI_T("&Edit"));
    gui_menu_item(m, GUI_T("&Undo"), C_UNDO, GUI_T("Ctrl+Z"));
    gui_menu_item(m, GUI_T("&Redo"), C_REDO, GUI_T("Ctrl+Y"));
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("Cu&t"), C_CUT, GUI_T("Ctrl+X"));
    gui_menu_item(m, GUI_T("&Copy"), C_COPY, GUI_T("Ctrl+C"));
    gui_menu_item(m, GUI_T("&Paste"), C_PASTE, GUI_T("Ctrl+V"));
    gui_menu_item(m, GUI_T("Paste as &New Picture"), C_PASTE_NEW, GUI_T("Ctrl+Alt+V"));
    gui_menu_item(m, GUI_T("Select &All"), C_ALL, GUI_T("Ctrl+A"));
    view_menu = m = gui_menu(bar, GUI_T("&View"));
    gui_menu_item(m, GUI_T("Zoom &in"), C_IN, NULL);
    gui_menu_item(m, GUI_T("Zoom &out"), C_OUT, NULL);
    gui_menu_item(m, GUI_T("&Actual size"), C_ACTUAL, NULL);
    gui_menu_item(m, GUI_T("&Fit to window"), C_FIT, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("&History"), C_HISTORY, GUI_T("F6"));
    gui_menu_item(m, GUI_T("&Keep Session"), C_SESSION, NULL);
    m = gui_menu(bar, GUI_T("&Image"));
    gui_menu_item(m, GUI_T("Turn &Left"), C_TURN + PD_LEFT, NULL);
    gui_menu_item(m, GUI_T("Turn &Right"), C_TURN + PD_RIGHT, NULL);
    gui_menu_item(m, GUI_T("Flip &Across"), C_TURN + PD_ACROSS, NULL);
    gui_menu_item(m, GUI_T("Flip &Over"), C_TURN + PD_OVER, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("Re&size..."), C_RESIZE, NULL);
    gui_menu_item(m, GUI_T("&Canvas Size..."), C_CANVAS, NULL);
    gui_menu_item(m, GUI_T("Cro&p to Selection"), C_CROP, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("&Flatten"), C_FLATTEN, GUI_T("Ctrl+Shift+F"));
    gui_menu_item(m, GUI_T("Re&duce Colours..."), C_REDUCE, NULL);
    m = gui_menu(bar, GUI_T("&Adjustments"));
    gui_menu_item(m, GUI_T("&Invert"), C_ADJUST + PD_INVERT, GUI_T("Ctrl+I"));
    gui_menu_item(m, GUI_T("Black and &White"), C_ADJUST + PD_GREY, NULL);
    gui_menu_item(m, GUI_T("&Sepia"), C_ADJUST + PD_SEPIA, NULL);
    gui_menu_item(m, GUI_T("&Brightness and Contrast..."), C_ADJUST + PD_BRIGHT, NULL);
    gui_menu_item(m, GUI_T("&Hue and Saturation..."), C_ADJUST + PD_HUESAT, GUI_T("Ctrl+Shift+U"));
    gui_menu_item(m, GUI_T("&Levels..."), C_ADJUST + PD_LEVELS, GUI_T("Ctrl+L"));
    gui_menu_item(m, GUI_T("&Posterize..."), C_ADJUST + PD_POSTERIZE, GUI_T("Ctrl+Shift+P"));
    gui_menu_item(m, GUI_T("Cur&ves..."), C_CURVES, GUI_T("Ctrl+M"));
    gui_menu_item(m, GUI_T("&Auto Level"), C_ADJUST + PD_AUTOLEVEL, GUI_T("Ctrl+Shift+L"));
    m = gui_menu(bar, GUI_T("Effe&cts"));       /* (in Paint.NET's groups: blurs, noise, artistic, distort, stylize) */
    gui_menu_item(m, GUI_T("&Blur..."), C_EFFECT + PD_BLUR, NULL);
    gui_menu_item(m, GUI_T("&Gaussian Blur..."), C_EFFECT + PD_GAUSSIAN, NULL);
    gui_menu_item(m, GUI_T("&Motion Blur..."), C_EFFECT + PD_MOTION, NULL);
    gui_menu_item(m, GUI_T("&Zoom Blur..."), C_EFFECT + PD_ZOOM, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("Add &Noise..."), C_EFFECT + PD_NOISE, NULL);
    gui_menu_item(m, GUI_T("Re&duce Noise..."), C_EFFECT + PD_DENOISE, NULL);
    gui_menu_item(m, GUI_T("Med&ian..."), C_EFFECT + PD_MEDIAN, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("&Oil Painting..."), C_EFFECT + PD_OIL, NULL);
    gui_menu_item(m, GUI_T("Pencil S&ketch..."), C_EFFECT + PD_SKETCH, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("&Pixelate..."), C_EFFECT + PD_PIXELATE, NULL);
    gui_menu_item(m, GUI_T("&Twist..."), C_EFFECT + PD_TWIST, NULL);
    gui_menu_item(m, GUI_T("Tile Ref&lection..."), C_EFFECT + PD_TILES, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("&Emboss"), C_EFFECT + PD_EMBOSS, NULL);
    gui_menu_item(m, GUI_T("&Relief..."), C_EFFECT + PD_RELIEF, NULL);
    gui_menu_item(m, GUI_T("&Find Edges"), C_EFFECT + PD_EDGES, NULL);
    gui_menu_item(m, GUI_T("&Sharpen"), C_EFFECT + PD_SHARPEN, NULL);
    layers_menu = m = gui_menu(bar, GUI_T("&Layers"));
    gui_menu_item(m, GUI_T("&New Layer"), C_LADD, GUI_T("Ctrl+Shift+N"));
    gui_menu_item(m, GUI_T("&Duplicate"), C_LCOPY, NULL);
    gui_menu_item(m, GUI_T("D&elete"), C_LDELETE, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("Move &Up"), C_LUP, NULL);
    gui_menu_item(m, GUI_T("Move Do&wn"), C_LDOWN, NULL);
    gui_menu_item(m, GUI_T("&Merge Down"), C_LMERGE, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("&Shown"), C_LSHOWN, NULL);
    gui_menu_item(m, GUI_T("&Properties..."), C_LPROPS, GUI_T("F4"));
    tools_menu = m = gui_menu(bar, GUI_T("&Tools"));
    for (i = 0; i < T_COUNT; i++)
        gui_menu_item(m, GUI_T(tools[i].text), C_TOOL + i, NULL);
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("Shapes Fille&d"), C_FILLED, NULL);
    gui_menu_item(m, GUI_T("Radi&al Gradient"), C_RADIAL, NULL);
    gui_menu_item(m, GUI_T("Global Flood &Mode"), C_GLOBAL, NULL);
    m = gui_menu(bar, GUI_T("&Window"));        /* (the toolkit's: arranging the pictures, and their list) */
    window_menu = m;
    about.size = sizeof about;                  /* (Help: the toolkit's menu and About box; parity plan S7) */
    about.name = GUI_T("Paint");
    about.description = GUI_T("Pictures drawn and changed: tools and layers, adjustments and effects, every step "
                              "undone, several pictures at once.");
    about.copyright = GUI_T(GLOS_ABOUT_COPYRIGHT);
    about.licence = GUI_T(GLOS_ABOUT_LICENCE);
    about.credits = credits;
    gui_help_menu(bar, &about);

    tb = gui_toolbar(win);
    gui_command(win, C_NEW, GUI_T("&New..."), NULL, gui_glyph("new"), GUI_T("New (Ctrl+N)"));
    gui_command(win, C_OPEN, GUI_T("&Open..."), NULL, gui_glyph("open"), GUI_T("Open (Ctrl+O)"));
    gui_command(win, C_SAVE, GUI_T("&Save"), NULL, gui_glyph("save"), GUI_T("Save (Ctrl+S)"));
    gui_command(win, C_UNDO, GUI_T("&Undo"), NULL, gui_glyph("undo"), GUI_T("Undo (Ctrl+Z)"));
    gui_command(win, C_REDO, GUI_T("&Redo"), NULL, gui_glyph("redo"), GUI_T("Redo (Ctrl+Y)"));
    gui_toolbar_command(tb, C_NEW);
    gui_toolbar_command(tb, C_OPEN);
    gui_toolbar_command(tb, C_SAVE);
    gui_toolbar_sep(tb);
    gui_toolbar_command(tb, C_UNDO);
    gui_toolbar_command(tb, C_REDO);
    gui_toolbar_sep(tb);
    for (i = 0; i < T_COUNT; i++) {
        gui_command(win, C_TOOL + i, GUI_T(tools[i].text), NULL, gui_glyph(tools[i].glyph), GUI_T(tools[i].tip));
        gui_toolbar_command(tb, C_TOOL + i);
    }
    gui_toolbar_sep(tb);
    gui_command(win, C_FILLED, GUI_T("Shapes Fille&d"), NULL, gui_glyph("star"), GUI_T("Shapes filled with the other colour"));
    gui_toolbar_command(tb, C_FILLED);
    gui_toolbar_sep(tb);
    gui_command(win, C_IN, GUI_T("Zoom &in"), NULL, gui_glyph("zoom-in"), GUI_T("Zoom in (+)"));
    gui_command(win, C_OUT, GUI_T("Zoom &out"), NULL, gui_glyph("zoom-out"), GUI_T("Zoom out (-)"));
    gui_toolbar_command(tb, C_IN);
    gui_toolbar_command(tb, C_OUT);
    gui_undo_commands(no_undo, win, C_UNDO, C_REDO);

    row = gui_hbox(win->root, 0, 0);            /* the pictures, and the layers beside them (the history under them) */
    gui_grow(row, 1);
    area = gui_mdi(row);                        /* (M3: each picture a child; one maximised: as before M3) */
    gui_grow(area, 1);
    gui_mdi_style(area, GUI_MDI_DOC_TITLE);     /* ("house.bmp - Paint", as Paint's title always was) */
    gui_mdi_menu(area, window_menu);
    gui_on(area, area_on, 0);
    {
        static const char *const heads[1] = { GUI_N("Layers") };
        static const int widths[1] = { 100 };
        struct gui_widget *side = gui_vbox(row, 0, 0);
        gui_size(side, 120, 0);
        gui_grow(side, 0);
        layers = gui_list(side, 1, heads, widths);
        gui_grow(layers, 1);
        gui_on(layers, layers_on, 0);
        history = gui_vbox(side, 0, 0);
        gui_grow(history, 1);
        gui_label(history, GUI_T("History"));
        history_list = gui_undo_list(history, no_undo);
        gui_grow(history_list, 1);
        gui_visible(history, 0);
    }
    win->focus = area;

    row = gui_hbox(win->root, 6, 3);            /* the colours: the two in hand, the palette; the tip's width */
    first = gui_colour_button(row, 0x000000, 0);
    second = gui_colour_button(row, 0xFFFFFF, 0);
    pal = gui_palette(row, swatches, 28, 14);
    gui_on(pal, pal_on, 0);
    prev0 = gui_palette_get(pal, 0), prev1 = gui_palette_get(pal, 1);
    tip_label = gui_label(row, GUI_T("Tip:"));
    tip_spin = gui_spin(row, 1, 64, 5);
    tol_label = gui_label(row, GUI_T("Tolerance:"));    /* (in the tip's place for the Fill and the Magic Wand: per
                                                           cent, how far a colour may be from the one pressed) */
    tol_spin = gui_spin(row, 0, 100, 0);
    status = gui_status(win);
    sec_size = gui_status_section(status, 90);
    sec_zoom = gui_status_section(status, 50);

    session_load(0);                            /* (View's Keep Session, as it was left) */
    gui_menu_check(view_menu, C_SESSION, session);
    {                                           /* the picture Paint starts with: untitled, maximised (one picture is
                                                   Paint's window as before M3) */
        struct pd_doc *d = pd_new(320, 240, 0xFFFFFF);
        if (!d || !pic_new(d, NULL)) {
            printf("PAINT no memory\n");
            return 1;
        }
    }
    choose(T_PENCIL);
    gui_show(win, 1);
    status_parts();
    gui_on_open(handed);                        /* (M6: files handed to this Paint while it runs) */
    if (argc > 1)
        open_file(argv[1]);                     /* (in place of the untitled one) */
    else {
        printf("PAINT new %dx%d\n", P->doc->w, P->doc->h);
        fflush(stdout);
        session_load(1);                        /* (started bare: the session's pictures, if one is kept) */
    }
    gui_run();
    printf("PAINT end\n");
    return 0;
}
