/* The file manager's folders (files.h): a folder's window of its own
 * (spatial, PRD D33: one window a folder, opened again where it was left),
 * and the browser (a tree of the drives' folders beside a list with
 * columns). In both: open, a new folder, rename, delete, cut, copy and
 * paste (folders with all in them), large icons or details, up a folder.
 * Each window watches its folder (FS's WATCH): a change made anywhere,
 * by any program, the agent or SFTP, shows without a refresh.
 *
 * Where folders' windows were is kept in FOLDERS.CFG beside FILES.EXE. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __DJGPP__
#include <fcntl.h>
#endif

#include "files.h"
#include "site.h"
#include "../shared/remote.h"
#include "../shared/arc.h"
#include "../shared/fatimg.h"
#include "../shared/thumbs.h"
#include "../shared/drives.h"
#include "../shared/glosabout.h"

/* (parity plan S7) About's: the third-party code Files uses (THIRD_PARTY.md) */
static const char *const help_credits[] = {
    GUI_N("stb_image 2.30 by Sean Barrett: pictures read (thumbnails, the wallpaper); MIT or public domain"),
    GUI_N("LZMA SDK 26.06 by Igor Pavlov, its 7z reader: 7z archives; public domain"),
    GUI_N("TinySSH 20260906 by Jan Moj\xC5\xBEi\xC5\xA1, its cryptography (X25519, Ed25519, SHA-2, "
          "ChaCha20-Poly1305): folders over SFTP; CC0, 0BSD, MIT-0 or MIT"),
    GUI_N("ML-KEM-768 from CRYSTALS-Kyber's reference code: SSH's post-quantum key exchange; "
          "CC0 or Apache 2.0"),
    NULL };
static struct gui_about2 help_about;   /* (every folder window's Help menu's About: kept) */

#define HIST 16

struct view {
    struct view *next;
    struct gui_window *win;
    struct gui_widget *list, *tree, *status;
    struct gui_widget *address;         /* the browser's address bar (phase E): the folder's path, to type into */
    struct gui_menu *context;           /* the list's context menu (phase E) */
    int following;                      /* the tree is being taken to the folder shown (tree_follow) */
    int tree_again;                     /* a node of it is asked for its folders again (tree_refresh) */
    struct gui_menu *view_menu;
    char dir[260];
    char hist[HIST][260];               /* the browser's way here: Back and Forward go along it */
    int nhist, at, moving;              /* at: where in it the folder shown is; moving: go() by Back or Forward */
    int browser, view;                  /* view: the list's (GUI_VIEW_) */
    glos_handle watch;
    struct gui_dirent *ents;
    int n;
    struct gui_task *ltask;             /* the rest of a big folder being read (list_rest, below), or NULL */
    int lgen;                           /* which reading: a piece of an older one is nobody's */
    struct tpic *tp;                    /* the thumbnail view: one for each of ents (thumbnails, below) */
    int tp_n;                           /* ... as many as there were entries when they were last fitted */
    char tp_dir[260];                   /* ... of that folder */
    /* The folder shown is in an archive (phase E: archives as folders; apps/shared/arc.c): */
    struct arc *arc;                    /* it, open */
    char arc_file[260], arc_in[520];    /* its file, and the folder inside ('/' between its parts; "" its top) */
    char **arc_row;                     /* each of ents' own name there (ents' keep 63 characters of it) */
    struct gui_dirent arc_was;          /* the file as it was when it was opened (changed: opened again) */
    int stale;                          /* its folder changed while a job was at work: to be listed again */
    /* The folder shown is on another computer (phase F: site.c). dir is its address (sftp://...); ents are what
       its last listing gave, each one's whole name in arc_row (as an archive's). */
    int site;
    unsigned site_gen;                  /* which asking: an answer to an older one is nobody's */
    /* (parity plan G4) The list is the virtual list over Files' own model (the rows below), its details the grid's. */
    unsigned long *ids;                 /* each of ents' row id, kept by its name from one listing to the next */
    int *ord;                           /* the rows: ents' places in the order shown (sorted by the header) */
    int rows_room;                      /* (ids' and ord's) */
    unsigned long next_id;
    int sort_col, sort_down;            /* the header's sorting: the model's column, downward or not */
    struct kept *kept;                  /* the names and ids of the last listing, for the next */
    int nkept, kept_at;
    char pend[200];                     /* a folder just made, its name edited in place when it shows (New Folder) */
    struct gui_menu *col_menu;          /* View > Columns */
    struct gui_menu *tree_menu;         /* (U7) the browser's tree's context menu: Eject, New Folder, Refresh */
    int eject_was;                      /* (U7) Eject as last set: its drive's letter and kind of words; -1 none */
};

struct kept {
    char name[64];
    unsigned long id;
};

struct tpic {                           /* (a thumbnail: thumbnails, below) */
    unsigned *px;
    short w, h;
    char state;                         /* 0 not looked at; 1 being made; 2 made (px); 3 none (no picture) */
    char name[64];                      /* whose it is: the entry as it was then */
    unsigned long size;
    unsigned short date, time;
};

/* The details' columns (the grid's model's numbers). Modified is two columns, the date and its time (the grid's kinds);
   View > Columns shows and hides them together, as it does the four attributes. */
enum { COL_NAME, COL_SIZE, COL_TYPE, COL_DATE, COL_TIME, COL_R, COL_H, COL_S, COL_A, NCOLS };
#define SHOW_SIZE  (1 << COL_SIZE)
#define SHOW_TYPE  (1 << COL_TYPE)
#define SHOW_DATE  (1 << COL_DATE | 1 << COL_TIME)
#define SHOW_ATTR  (1 << COL_R | 1 << COL_H | 1 << COL_S | 1 << COL_A)
#define SHOW_FIRST (SHOW_SIZE | SHOW_TYPE | SHOW_DATE)  /* (the attributes hidden until View > Columns shows them) */

static struct view *views;
static struct drv_list drives;          /* (U7) the drives as DRIVES last said (none: a GLOS before 2.35) */
static void eject_state(struct view *v);
static void eject_drive(struct view *v);
static void views_reap(void);
static struct {                         /* the files cut or copied */
    char paths[64][260];
    int n, cut;
} clip;

static struct {                         /* where folders' windows were, and how each showed its folder */
    char path[64][100];
    int x[64], y[64], w[64], h[64], view[64], n;
} places;
static struct {                         /* the browser's view and the details' columns, as they last were */
    int set, view, shown;               /* (set: to be written to FOLDERS.CFG; shown: SHOW_ bits) */
    int widths[NCOLS], order[NCOLS];
} bview = { 0, GUI_VIEW_DETAIL, SHOW_FIRST, { 112, 52, 60, 78, 45, 22, 22, 22, 22 }, { 0, 1, 2, 3, 4, 5, 6, 7, 8 } };

enum { C_OPEN = 1, C_NEWDIR, C_RENAME, C_DELETE, C_CLOSE, C_CUT, C_COPY, C_PASTE, C_ALL, C_BIG, C_DETAILS, C_REFRESH,
       C_UP, C_BROWSER, C_BACK, C_FORWARD, C_ADDRESS, C_PROPS, C_FIND, C_EXTRACT, C_ZIP, C_DELETE_NOW, C_RECYCLE,
       C_SMALL, C_THUMBS, C_OPENWITH, C_EXTRACT_TO, C_CONNECT, C_COL_SIZE, C_COL_TYPE, C_COL_DATE, C_COL_ATTR, C_EJECT };

static void say(const char *what, const char *a)
{
    printf("FILES %s %s\n", what, a);
    fflush(stdout);
}

static struct view *view_of(struct gui_window *w)
{
    struct view *v;
    for (v = views; v; v = v->next)
        if (v->win == w)
            return v;
    return NULL;
}

/* ---- (parity plan G4) the rows: the view's entries in the order the header sorts them (ord), each with an id that
   follows it by its name from one listing to the next (so the row chosen, and a name being edited, stay with it as the
   folder is listed again). The virtual list's model (its icon views, typing's search) and the grid's are over them. */

static int row_chosen(struct view *v, int row)
{
    return row >= 0 && row < v->n && gui_vlist_is_chosen(v->list, v->ids[v->ord[row]]);
}

static int cur_row(struct view *v)              /* the current row, if it is chosen; else -1 */
{
    int r = gui_vlist_get(v->list);
    return r >= 0 && r < v->n && row_chosen(v, r) ? r : -1;
}

static int same_name(const struct view *v, const char *a, const char *b)
{
    return v->site ? !strcmp(a, b) : !strcasecmp(a, b);     /* (DOS's names in either case; another computer's not) */
}

/* A kind of file's name, the Type column's (Files' own kinds, icons.c's: [open] names programs, not kinds). */
static const char *type_name(const struct gui_dirent *e, char *buf, int room)
{
    const char *dot;
    switch (icon_for_file(e->name, e->dir)) {
    case IC_FOLDER: return GUI_T("Folder");
    case IC_ARCHIVE: return GUI_T("Archive");
    case IC_TEXT: return GUI_T("Text");
    case IC_PICTURE: return GUI_T("Picture");
    case IC_SOUND: return GUI_T("Sound");
    case IC_PROGRAM: return GUI_T("Program");
    case IC_BATCH: return GUI_T("Batch file");
    }
    dot = strrchr(e->name, '.');
    if (!dot || !dot[1])
        return GUI_T("File");
    snprintf(buf, (size_t)room, GUI_T("%.4s file"), dot + 1);
    return buf;
}

static int by_column(struct view *v, int a, int b, int col)    /* two entries, as the column sorts them */
{
    const struct gui_dirent *x = &v->ents[a], *y = &v->ents[b];
    char ta[24], tb[24];
    int d;
    if (x->dir != y->dir)
        return x->dir ? -1 : 1;
    if (col == COL_SIZE)
        return x->size < y->size ? -1 : x->size > y->size;
    if (col == COL_DATE || col == COL_TIME)
        return x->date != y->date ? (x->date < y->date ? -1 : 1) : (x->time < y->time ? -1 : x->time > y->time);
    if (col == COL_TYPE && (d = strcmp(type_name(x, ta, sizeof ta), type_name(y, tb, sizeof tb))) != 0)
        return d;
    return strcmp(x->name, y->name);
}

/* The rows put in the header's order: a merge sort of ord (stable: what compares equal keeps its order). */
static void rows_sort(struct view *v)
{
    int n = v->n, width, i, *buf;
    if (n < 2 || !(buf = malloc((size_t)n * sizeof *buf)))
        return;
    for (width = 1; width < n; width *= 2) {
        for (i = 0; i < n; i += 2 * width) {
            int a = i, am = i + width < n ? i + width : n, b = am, bm = i + 2 * width < n ? i + 2 * width : n, k = i;
            while (a < am || b < bm) {
                int take_a = b >= bm;
                if (!take_a && a < am) {
                    int d = by_column(v, v->ord[a], v->ord[b], v->sort_col);
                    take_a = (v->sort_down ? -d : d) <= 0;
                }
                buf[k++] = take_a ? v->ord[a++] : v->ord[b++];
            }
        }
        memcpy(v->ord, buf, (size_t)n * sizeof *buf);
    }
    free(buf);
}

/* What the view shows is about to be listed again: its entries' names and ids kept, for the new ones of those names. */
static void kept_save(struct view *v)
{
    int i;
    free(v->kept);
    v->kept = NULL, v->nkept = v->kept_at = 0;
    if (!v->n || !v->ids || !(v->kept = malloc((size_t)v->n * sizeof *v->kept)))
        return;
    for (i = 0; i < v->n; i++) {
        snprintf(v->kept[i].name, sizeof v->kept[i].name, "%s", v->ents[i].name);
        v->kept[i].id = v->ids[i];
    }
    v->nkept = v->n;
}

static unsigned long kept_id(struct view *v, const char *name)
{
    int j;
    for (j = 0; j < v->nkept; j++) {            /* (in the same order as a rule: each looked for from the last) */
        struct kept *k = &v->kept[(v->kept_at + j) % v->nkept];
        if (k->name[0] && same_name(v, k->name, name)) {
            v->kept_at = (v->kept_at + j + 1) % v->nkept;
            k->name[0] = 0;
            return k->id;
        }
    }
    return ++v->next_id;
}

/* ents[from..n) have come (from 0: all of them are new): their ids, their rows at the end, all sorted again. */
static void rows_made(struct view *v, int from)
{
    int i;
    if (v->n > v->rows_room) {
        int room = v->n + 64;
        unsigned long *ids = realloc(v->ids, (size_t)room * sizeof *ids);
        int *ord;
        if (!ids)
            abort();
        v->ids = ids;
        if (!(ord = realloc(v->ord, (size_t)room * sizeof *ord)))
            abort();
        v->ord = ord, v->rows_room = room;
    }
    if (from < 0 || from > v->n)
        from = 0;
    for (i = from; i < v->n; i++)
        v->ids[i] = kept_id(v, v->ents[i].name), v->ord[i] = i;
    rows_sort(v);
    gui_vlist_changed(v->list);
}

/* The models. */
static int m_count(void *ctx) { return ((struct view *)ctx)->n; }

static unsigned long m_id(void *ctx, int row)
{
    struct view *v = ctx;
    return row >= 0 && row < v->n ? v->ids[v->ord[row]] : 0;
}

static int m_find(void *ctx, unsigned long id)
{
    struct view *v = ctx;
    int r;
    for (r = 0; r < v->n; r++)
        if (v->ids[v->ord[r]] == id)
            return r;
    return -1;
}

static void m_row(void *ctx, int row, struct gui_vrow *out)    /* (the icon views') */
{
    struct view *v = ctx;
    const struct gui_dirent *e;
    int i;
    if (row < 0 || row >= v->n)
        return;
    i = v->ord[row], e = &v->ents[i];
    out->cell[0] = e->text;
    out->icon = icon(icon_for_file(e->name, e->dir), 0);
    out->big = icon(icon_for_file(e->name, e->dir), 1);
    out->id = v->ids[i];
    if (v->tp && i < v->tp_n && v->tp[i].px)
        out->thumb = v->tp[i].px, out->thumb_w = v->tp[i].w, out->thumb_h = v->tp[i].h;
    out->dim = (e->attr & GUI_ATTR_HIDDEN) != 0;        /* (a hidden file, as Explorer shows one) */
}

static int m_match(void *ctx, const char *typed, int from)    /* typing: the row whose name begins so */
{
    struct view *v = ctx;
    size_t n = strlen(typed);
    int i;
    for (i = 0; i < v->n; i++) {
        int k = ((from < 0 ? 0 : from) + i) % v->n;
        if (!strncasecmp(v->ents[v->ord[k]].text, typed, n))
            return k;
    }
    return -1;
}

static int in_zip(const struct view *v);
static int in_img(const struct view *v);

static int can_rename(const struct view *v) { return !v->arc || in_zip(v) || in_img(v); }

static const unsigned attr_bits[4] = { GUI_ATTR_READONLY, GUI_ATTR_HIDDEN, GUI_ATTR_SYSTEM, GUI_ATTR_ARCHIVE };

static void m_cell(void *ctx, int row, int col, struct gui_cell *out)
{
    static char type[24];
    struct view *v = ctx;
    const struct gui_dirent *e;
    int here;
    if (row < 0 || row >= v->n)
        return;
    e = &v->ents[v->ord[row]];
    here = !v->arc && !v->site;                 /* (this PC's: its dates and attributes can be set) */
    switch (col) {
    case COL_NAME:
        out->text = e->text;
        out->icon = icon(icon_for_file(e->name, e->dir), 0);
        if (e->attr & GUI_ATTR_HIDDEN)
            out->rgb = GUI_STYLE_ROLE(GLOS_ROLE_DIM);
        if (!can_rename(v))
            out->flags = GUI_CELL_LOCKED;
        return;
    case COL_SIZE:
        if (e->dir)
            out->flags = GUI_CELL_EMPTY;
        out->number = (long long)e->size;
        return;
    case COL_TYPE:
        out->text = type_name(e, type, sizeof type);
        return;
    case COL_DATE:
    case COL_TIME:
        if (!e->date) {                         /* (a folder only in an archive's names has none) */
            out->flags = GUI_CELL_EMPTY;
            return;
        }
        out->date = ((e->date >> 9) + 1980) * 10000 + ((e->date >> 5) & 15) * 100 + (e->date & 31);
        out->time = (e->time >> 11) * 10000 + ((e->time >> 5) & 63) * 100 + (e->time & 31) * 2;
        if (!here || e->dir)                    /* (DOS sets no folder's time) */
            out->flags = GUI_CELL_LOCKED;
        return;
    }
    if (col < COL_R || col > COL_A || !here) {  /* (an archive's, another computer's: none told) */
        out->flags = GUI_CELL_EMPTY;
        return;
    }
    out->on = (e->attr & attr_bits[col - COL_R]) != 0;
}

static int m_set(void *ctx, int row, int col, const struct gui_cell *in, char *why, int room);

/* ---- Connect to a Computer (phase F): an address typed as for ssh, or one of the Terminal's saved sessions,
   which the line's list holds (apps/shared/sessions.h; site.c reads them). */
static struct gui_window *cn_win;
static struct gui_widget *cn_line;
static char cn_text[200];

static void cn_done(int ok)
{
    const char *t = gui_get_text(cn_line);
    while (*t == ' ')
        t++;
    snprintf(cn_text, sizeof cn_text, "%s", ok ? t : "");
    while (cn_text[0] && cn_text[strlen(cn_text) - 1] == ' ')
        cn_text[strlen(cn_text) - 1] = 0;
    gui_end_modal(cn_win, ok);
}

static void cn_button(struct gui_widget *b, int what)
{
    (void)what;
    cn_done(b->id == 1);
}

/* (parity plan V4) The line's check, run as the keyboard leaves it changed and at OK (the default button, Enter in the
   line too), which is held back while it is wrong: the line marked, its reason on the dialog's status bar. Right: one
   of the saved sessions its list holds, or an address as for ssh, [user@]computer[:port][/folder] (sftp:// before it
   or not), the computer a name or an address (gui_check_server), the port 1 to 65535, the user a word. */
static int cn_check(struct gui_widget *w, const char *text, char *why, int room, void *ctx)
{
    char t[200], url[220], user[40], host[80], path[200];
    const char *colon, *slash, *at, *end;
    unsigned port;
    int i;
    (void)ctx;
    while (*text == ' ')
        text++;
    snprintf(t, sizeof t, "%s", text);
    while (t[0] && t[strlen(t) - 1] == ' ')
        t[strlen(t) - 1] = 0;
    if (!t[0]) {
        snprintf(why, (size_t)room, "%s", GUI_T("Can't be empty"));
        return -1;
    }
    for (i = 0; i < gui_combo_count(w); i++)    /* (a saved session's name: its computer) */
        if (!strcmp(t, gui_combo_item(w, i)))
            return 0;
    snprintf(url, sizeof url, "%s%s", site_is(t) ? "" : "sftp://", t);
    end = (slash = strchr(url + 7, '/')) != NULL ? slash : url + strlen(url);
    at = memchr(url + 7, '@', (size_t)(end - (url + 7)));
    colon = memchr(at ? at + 1 : url + 7, ':', (size_t)(end - (at ? at + 1 : url + 7)));
    if (colon) {                                /* (its own reason; site_parse takes its digits as far as they go) */
        char p[12];
        snprintf(p, sizeof p, "%.*s", (int)(end - colon - 1), colon + 1);
        if (gui_check_port(w, p, why, room, NULL) != 0)
            return -1;
    }
    if (site_parse(url, user, sizeof user, host, sizeof host, &port, path, sizeof path) != 0 || strpbrk(user, " \t:")) {
        snprintf(why, (size_t)room, "%s", GUI_T("An address as for ssh: user@computer:port/folder"));
        return -1;
    }
    return gui_check_server(w, host, why, room, NULL);
}

static int connect_ask(struct gui_window *owner, char *out, int room)
{
    const char *names[32];
    struct gui_widget *box, *row;
    int n = site_sessions(names, 32, 0), i, r;
    cn_win = gui_window(GUI_T("Connect to a Computer"), 430, 140 + gui_font->height + 5, GUI_W_DIALOG);  /* (V4: a
                                                   status bar's line more, gui_status's height, for the line's reason) */
    cn_win->owner = owner;
    box = gui_vbox(cn_win->root, 6, 10);
    gui_grow(box, 1);
    gui_label(box, GUI_T("Its name or address, as for ssh (user@computer, with :port and /folder if"));
    gui_label(box, GUI_T("need be), or one of the Terminal's saved sessions:"));
    cn_line = gui_combo(box, 44);
    for (i = 0; i < n; i++)
        gui_combo_add(cn_line, names[i]);
    gui_set_check(cn_line, cn_check, NULL);     /* (V4; its Enter is the default button's now, so checked first) */
    gui_space(box, 0, 0);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), cn_button, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), cn_button, 2)->flags |= GUI_CANCEL;
    gui_status(cn_win);
    cn_text[0] = 0;
    gui_focus(cn_line);
    r = gui_modal(cn_win);                      /* (which closes it) */
    cn_win = NULL;
    if (r != 1 || !cn_text[0])
        return 0;
    snprintf(out, (size_t)room, "%s", cn_text);
    return 1;
}

/* ---- archives as folders (phase E; docs/v1/apps/files.md). An archive's file in a path is gone into as a
   folder is: C:\DOCS\PACK.ZIP\TEXT is the folder TEXT inside PACK.ZIP. What is in it is listed from the archive
   (arc_list), a file of it is opened from a copy unpacked beside FILES.EXE (ARCTEMP), and what is copied out of
   it is unpacked by a paste's job. A ZIP is changed from here too: files and folders pasted into it, a folder
   made in it, things deleted from it, and a new one made of what is chosen (Add to ZIP); the other kinds are
   only read. */

static int in_zip(const struct view *v) { return v->arc && !strcmp(arc_kind(v->arc), "ZIP"); }
static int in_img(const struct view *v) { return v->arc && !strcmp(arc_kind(v->arc), "IMG"); }    /* (a disk's image:
                                                   written to as a ZIP is, 2026-11-23) */

/* The archive in a path: its file, and what follows as the folder inside. 1 if there is one. */
static int arc_split(const char *path, char *file, size_t froom, char *inner, size_t iroom)
{
    size_t i, n = strlen(path), o = 0;
    struct gui_dirent st;
    for (i = 3; i <= n; i++) {
        if (path[i] && path[i] != '\\')
            continue;
        if (i >= froom)
            return 0;
        memcpy(file, path, i);
        file[i] = 0;
        if (gui_is_dir(file))
            continue;
        if (!arc_name_is(file) || gui_stat(file, &st) != 0)
            return 0;
        for (i += path[i] != 0; path[i] && o + 1 < iroom; i++)
            inner[o++] = path[i] == '\\' ? '/' : path[i];
        while (o && inner[o - 1] == '/')
            o--;
        inner[o] = 0;
        return 1;
    }
    return 0;
}

static int utf8_ok(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        int more = *p < 0x80 ? 0 : (*p & 0xE0) == 0xC0 ? 1 : (*p & 0xF0) == 0xE0 ? 2 : (*p & 0xF8) == 0xF0 ? 3 : -1;
        if (more < 0)
            return 0;
        for (p++; more; more--, p++)
            if ((*p & 0xC0) != 0x80)
                return 0;
    }
    return 1;
}

/* A name in an archive as text to show: UTF-8 as it is (the archives of today), DOS's bytes otherwise. */
static void arc_text(const char *name, char *out, int room)
{
    if (utf8_ok(name))
        snprintf(out, (size_t)room, "%s", name);
    else
        gui_dos_text(name, out, room);
}

static void arc_rows_free(struct view *v)
{
    int i;
    for (i = 0; v->arc_row && i < v->n; i++)
        free(v->arc_row[i]);
    free(v->arc_row);
    v->arc_row = NULL;
}

/* An archive's file has been written again by Files itself: whoever shows it reads its list anew at the next
   listing, whatever the file's size and time say (a file put in over itself leaves the archive the size it
   was, and within DOS's two seconds the time it was: but nothing in it is where it was). */
static void arc_changed(const char *file)
{
    struct view *v;
    for (v = views; v; v = v->next)
        if (v->arc && !strcmp(v->arc_file, file))
            v->arc_was.size = 0xFFFFFFFFul;
}

static void arc_leave(struct view *v)
{
    arc_rows_free(v);
    arc_close(v->arc);
    v->arc = NULL;
    v->arc_file[0] = v->arc_in[0] = 0;
}

struct arc_rows {
    struct view *v;
    int room, dirs;                     /* dirs: this pass takes the folders (the files come after them) */
};

static int arc_row_each(void *ctx, const char *name, int is_dir, const struct arc_entry *e)
{
    struct arc_rows *r = ctx;
    struct view *v = r->v;
    struct gui_dirent *d;
    if (!is_dir != !r->dirs)
        return 0;
    if (v->n == r->room) {
        int room = r->room ? r->room * 2 : 64;
        struct gui_dirent *m = realloc(v->ents, (size_t)room * sizeof *m);
        char **rows = m ? realloc(v->arc_row, (size_t)room * sizeof *rows) : NULL;
        if (m)
            v->ents = m;
        if (rows)
            v->arc_row = rows;
        if (!m || !rows)
            return 1;
        r->room = room;
    }
    if (!(v->arc_row[v->n] = strdup(name)))
        return 1;
    d = &v->ents[v->n++];
    memset(d, 0, sizeof *d);
    snprintf(d->name, sizeof d->name, "%s", name);
    arc_text(name, d->text, sizeof d->text);
    d->dir = (unsigned char)(is_dir != 0);
    if (e) {
        d->size = is_dir ? 0 : e->size;
        d->date = e->date, d->time = e->time;
    }
    return 0;
}

/* The archive's folder read into ents. If its file has changed since it was opened it is opened again; 0 if
   it is no longer there to be shown (the caller shows the folder it was in). */
static int arc_read(struct view *v)
{
    struct gui_dirent st;
    struct arc_rows r;
    arc_rows_free(v);
    free(v->ents);
    v->ents = NULL;
    v->n = 0;
    if (gui_stat(v->arc_file, &st) != 0)
        return 0;
    if (st.size != v->arc_was.size || st.date != v->arc_was.date || st.time != v->arc_was.time) {
        struct arc *a = arc_open(v->arc_file, NULL);
        if (!a)
            return 0;
        arc_close(v->arc);
        v->arc = a;
        v->arc_was = st;
        if (!arc_has_folder(a, v->arc_in))
            v->arc_in[0] = 0;
    }
    r.v = v, r.room = 0;
    for (r.dirs = 1; r.dirs >= 0; r.dirs--)
        arc_list(v->arc, v->arc_in, arc_row_each, &r);
    return 1;
}

/* A row's path as the address bar would have it: the folder shown and the row's own name. */
static int row_path(struct view *v, int row, char *out, size_t room)
{
    size_t idx = (size_t)v->ord[row];
    const char *name = v->arc || v->site ? v->arc_row[idx] : v->ents[idx].name;
    if (strlen(v->dir) + strlen(name) + 2 > room)
        return -1;
    if (v->site)
        site_join(out, (int)room, v->dir, name);
    else
        gui_path_join(out, (int)room, v->dir, name);
    return 0;
}

static void arc_temp(char *out, size_t room) { snprintf(out, room, "%s\\ARCTEMP", files_home); }

/* What was unpacked to be opened is taken away when Files starts (the programs that opened it are gone then). */
static void arc_temp_clean(void)
{
    struct gui_dirent *e;
    char dir[260], p[260];
    int n, i;
    arc_temp(dir, sizeof dir);
    if ((n = gui_dir_read(dir, &e)) < 0)
        return;
    for (i = 0; i < n; i++)
        if (!e[i].dir) {
            gui_path_join(p, sizeof p, dir, e[i].name);
            gui_unlink(p);
        }
    free(e);
}

static int to_file(void *ctx, const void *p, unsigned n) { return fwrite(p, 1, n, ctx) != n; }

/* A file of the archive shown is opened: unpacked into ARCTEMP under the name DOS can have, and that opened. */
static void arc_open_row(struct view *v, int row)
{
    char dir[260], to[260], t[200];
    const char *dos;
    FILE *f;
    int i, r;
    snprintf(t, sizeof t, "%s%s%s", v->arc_in, v->arc_in[0] ? "/" : "", v->arc_row[v->ord[row]]);
    if ((i = arc_find(v->arc, t)) < 0 || !(dos = arc_dos_path(v->arc, (unsigned)i)))
        return;
    arc_temp(dir, sizeof dir);
    gui_mkdir(dir);
    gui_path_join(to, sizeof to, dir, strrchr(dos, '\\') ? strrchr(dos, '\\') + 1 : dos);
    if (!(f = gui_fopen(to, "wb"))) {
        gui_message(v->win, GUI_T("Files"), GUI_T("The file couldn't be unpacked: there is nowhere to put it."), GUI_MB_OK);
        return;
    }
    r = arc_extract(v->arc, (unsigned)i, to_file, f);
    if (fclose(f) != 0 && r == ARC_OK)
        r = ARC_E_OPEN;
    if (r != ARC_OK) {
        gui_unlink(to);
        snprintf(t, sizeof t, GUI_T("The file couldn't be unpacked: %s."), GUI_T(arc_error(r)));
        gui_message(v->win, GUI_T("Files"), t, GUI_MB_OK);
        return;
    }
    say("unpacked", gui_path_name(to));
    files_open(to);
}

/* ---- what a folder shows */

static void status_text(struct view *v)
{
    char t[160];
    int i, files = 0, dirs = 0, chosen = gui_vlist_chosen(v->list, NULL, 0);
    unsigned long bytes = 0;
    for (i = 0; i < v->n; i++) {
        if (v->ents[i].dir)
            dirs++;
        else
            files++, bytes += v->ents[i].size;
    }
    if (chosen)
        snprintf(t, sizeof t, GUI_T("%d of %d chosen"), chosen, v->n);
    else
        snprintf(t, sizeof t, GUI_T("%d folder%s, %d file%s, %lu bytes"), dirs, dirs == 1 ? "" : "s", files,
                 files == 1 ? "" : "s", bytes);
    if (v->arc && !chosen)
        snprintf(t + strlen(t), sizeof t - strlen(t), GUI_T(" (in a %s archive)"), arc_kind(v->arc));
    if (v->ltask && !chosen)                    /* (a big folder's rest is still being read) */
        snprintf(t + strlen(t), sizeof t - strlen(t), GUI_T(" so far: reading more..."));
    gui_set_text(v->status, t);
}

static void retitle(struct view *v);
static void way(struct view *v);
static void thumbs_fit(struct view *v);

/* ---- a folder's listing. A folder is read a piece at a time (the toolkit's gui_dir_*): the first LIST_FIRST
   entries at once, sorted and shown, which is all of nearly every folder; a bigger one's rest on a worker's
   thread, each piece put in its place in the list as it comes (the rows keep the order the list shows: folders
   first and by name, or as its header says), the status bar saying so until the end. The window answers
   meanwhile: what is listed can be opened, chosen, copied. Another listing of the view (it goes elsewhere, the
   folder changes) ends the one under way. */
#define LIST_FIRST 256
static int list_first = LIST_FIRST;     /* (FILES -listfirst N: the tests' way to a "big" folder of six files) */

void folder_list_first(int n) { list_first = n > 0 ? n : LIST_FIRST; }

struct lmore {                          /* the rest of a folder being read */
    struct view *v;
    int gen;
    struct gui_dir *d;
};

struct lpiece {                         /* a piece of it, for the window's thread */
    struct view *v;
    int gen, n;
    struct gui_dirent e[64];
};

static void pend_check(struct view *v);

static void list_stop(struct view *v)   /* a reading under way is no longer wanted */
{
    if (v->ltask)
        gui_task_cancel(v->ltask);
    v->ltask = NULL;
    v->lgen++;
}

/* Entries more for the view's folder (not its drive's Recycle folder, which is Files' own): at the end of ents.
   0, or -1: no memory. */
static int list_append(struct view *v, const struct gui_dirent *e, int n)
{
    struct gui_dirent *ne = realloc(v->ents, (size_t)(v->n + n + 1) * sizeof *ne);
    int i;
    if (!ne)
        return -1;
    v->ents = ne;
    for (i = 0; i < n; i++)
        if (!recycle_is(v->dir, e[i].name))
            v->ents[v->n++] = e[i];
    return 0;
}

static void list_piece(void *data)      /* (the window's thread) a piece of the rest: its rows, in their places */
{
    struct lpiece *p = data;
    struct view *v;
    int was;
    for (v = views; v && v != p->v; v = v->next)
        ;
    if (v && v->ltask && v->lgen == p->gen && !v->arc) {
        int top = cur_row(v) == 0;              /* (the first row chosen, as a folder just gone to has it: the
                                                   first row is chosen after too, whichever entry that is now;
                                                   a row the user went to stays the chosen one; but the last
                                                   row End went to stays the last, whichever entry that is now:
                                                   gui_vlist_follow_end, 2026-12-15) */
        was = v->n;
        if (list_append(v, p->e, p->n) == 0) {
            rows_made(v, was);                  /* (in their places: the header's order) */
            if (!gui_vlist_follow_end(v->list) && top)
                gui_vlist_set(v->list, 0);
            thumbs_fit(v);
            status_text(v);
            pend_check(v);
        }
    }
    free(p);
}

static void list_work(struct gui_task *t, void *arg)
{
    struct lmore *m = arg;
    for (;;) {
        struct lpiece *p = malloc(sizeof *p);
        if (!p)
            break;
        p->v = m->v, p->gen = m->gen;
        p->n = gui_task_cancelled(t) ? 0 : gui_dir_next(m->d, p->e, 64);
        if (p->n <= 0) {
            free(p);
            break;
        }
        gui_task_post(t, list_piece, p);
    }
    gui_dir_close(m->d);
}

static void list_done(struct gui_window *owner, void *arg, int cancelled)
{
    struct lmore *m = arg;
    struct view *v;
    (void)owner, (void)cancelled;
    for (v = views; v && v != m->v; v = v->next)
        ;
    if (v && v->ltask && v->lgen == m->gen) {
        char t[24];
        v->ltask = NULL;
        status_text(v);
        snprintf(t, sizeof t, "%d", v->n);
        say("listed", t);
    }
    free(m);
}

/* The view's folder read: its first entries here, in ents, sorted; the rest, if there are more, begun. */
static void list_read(struct view *v)
{
    struct gui_dir *d = gui_dir_open(v->dir);
    struct gui_dirent piece[64];
    struct lmore *m;
    int k = 0, more = d != NULL, first = 0;
    while (more && first < list_first) {
        k = gui_dir_next(d, piece, list_first - first < 64 ? list_first - first : 64);
        if (k <= 0 || list_append(v, piece, k) != 0)
            more = 0;
        else
            first += k;
    }
    gui_dir_sort(v->ents, v->n);
    if (!more) {
        gui_dir_close(d);
        return;
    }
    if ((m = calloc(1, sizeof *m)) != NULL) {
        m->v = v, m->gen = v->lgen, m->d = d;
        if ((v->ltask = gui_task_start(NULL, NULL, list_work, m, list_done, 0)) != NULL)
            return;
        free(m);
    }
    while ((k = gui_dir_next(d, piece, 64)) > 0 && list_append(v, piece, k) == 0)      /* (no threads: all of it here) */
        ;
    gui_dir_close(d);
    gui_dir_sort(v->ents, v->n);
}

/* The row chosen before a listing chosen alone after it, if it is still there (else none). */
static void chosen_again(struct view *v, unsigned long id)
{
    gui_vlist_set(v->list, id ? m_find(v, id) : -1);
}

/* The view's rows made again from what it shows: this PC's folder read again, an archive's listed again, another
   computer's last listing (site_listed's; Refresh asks for a new one). The ids are kept by the names. */
static void fill(struct view *v)
{
    int keep = cur_row(v);
    unsigned long keep_id = keep >= 0 ? v->ids[v->ord[keep]] : 0;
    list_stop(v);
    if (v->site) {                              /* on another computer: what its last listing gave (its names and ids
                                                   kept by site_listed, before it took them) */
        rows_made(v, 0);
        chosen_again(v, keep_id);
        status_text(v);
        pend_check(v);
        return;
    }
    kept_save(v);
    if (v->arc && !arc_read(v)) {               /* the archive has gone: the folder it was in */
        snprintf(v->dir, sizeof v->dir, "%s", v->arc_file);
        gui_path_up(v->dir);
        arc_leave(v);
        retitle(v);
        way(v);
    }
    if (!v->arc) {
        free(v->ents);
        v->ents = NULL;
        v->n = 0;
        list_read(v);
    }
    rows_made(v, 0);                            /* (as the header has them sorted) */
    chosen_again(v, keep_id);
    thumbs_fit(v);
    status_text(v);
    pend_check(v);
}

/* ---- thumbnails (phase E: the thumbnail view; apps/shared/thumbs.c makes one)

   A view that shows thumbnails has one place for each of its folder's entries (tp, beside ents). Pictures' are
   made one at a time on a worker's thread, those on the screen first and then a screenful after them
   (thumb_next, four times a second and at each one's end; none while a job is at work, which has the worker
   first). Their pixels are the view's: the list's row has only their address. All the views' together are kept
   under THUMB_ROOM, but for what is on the screen: when more would be needed, those farthest from what their view
   shows go, and are made again (from thumbs.c's kept files, quickly) when they are scrolled to. A folder listed
   again keeps the thumbnails of the files that have not changed. */
#define THUMB_ROOM (3ul << 20)

struct tmake {                          /* one being made */
    struct view *v;
    char dir[260], path[300];
    struct gui_dirent e;
    unsigned *px;
    int w, h, made;
};

static struct {
    int busy, ticking, trimmed;
    unsigned long bytes;                /* all the views' thumbnails */
} thumbs;

static int jobs_running(void);
static void thumb_next(void *arg);

static int tp_is(const struct tpic *t, const struct gui_dirent *e)
{
    return !strcmp(t->name, e->name) && t->size == e->size && t->date == e->date && t->time == e->time;
}

static void tp_free(struct tpic *t)
{
    if (t->px)
        thumbs.bytes -= (unsigned long)t->w * (unsigned long)t->h * sizeof *t->px;
    free(t->px);
    t->px = NULL;
}

static void thumbs_drop(struct view *v)         /* the view's all go (it shows another view, or it is closing) */
{
    int i;
    for (i = 0; v->tp && i < v->tp_n; i++)
        tp_free(&v->tp[i]);
    free(v->tp);
    v->tp = NULL, v->tp_n = 0;
    if (v->list)
        gui_damage(v->list);                    /* (the model's rows have no thumbnails now) */
}

/* The view's folder has been listed (fill): the thumbnails' places made for what is there now, those of entries
   that are as they were taken over. (The old places are in the old entries' order, which is mostly the new:
   each is looked for from where the last was found.) */
static void thumbs_fit(struct view *v)
{
    struct tpic *old = v->tp, *tp;
    int old_n = v->tp_n, i, j, at = 0, same;
    if (v->view != GUI_VIEW_THUMBS) {
        for (i = 0; old && i < old_n; i++)      /* (the list has been filled again: no row has their addresses) */
            tp_free(&old[i]);
        free(old);
        v->tp = NULL, v->tp_n = 0;
        return;
    }
    same = old && old_n && !v->arc && !strcmp(v->tp_dir, v->dir);
    if (!(tp = calloc((size_t)v->n + 1, sizeof *tp)))
        abort();
    for (i = 0; i < v->n; i++) {
        const struct gui_dirent *e = &v->ents[i];
        snprintf(tp[i].name, sizeof tp[i].name, "%s", e->name);
        tp[i].size = e->size, tp[i].date = e->date, tp[i].time = e->time;
        tp[i].state = e->dir || v->arc || !thumb_is_picture(e->name) ? 3 : 0;
        for (j = 0; same && !tp[i].state && j < old_n; j++) {
            struct tpic *o = &old[(at + j) % old_n];
            if (tp_is(o, e)) {
                tp[i].px = o->px, tp[i].w = o->w, tp[i].h = o->h, tp[i].state = o->state;
                o->px = NULL, o->name[0] = 0;
                at = (at + j + 1) % old_n;
                break;
            }
        }
    }
    gui_damage(v->list);
    for (j = 0; old && j < old_n; j++)
        tp_free(&old[j]);
    free(old);
    v->tp = tp, v->tp_n = v->n;
    snprintf(v->tp_dir, sizeof v->tp_dir, "%s", v->arc ? "" : v->dir);
    if (!thumbs.ticking) {
        thumbs.ticking = 1;
        gui_idle(thumb_next, NULL, 250);
    }
    thumb_next(NULL);                           /* (the first of them at once) */
}

static void thumb_work(struct gui_task *t, void *arg)
{
    struct tmake *m = arg;
    (void)t;
    if (!thumbs.trimmed) {                      /* (once a run of Files, before the first is made) */
        thumbs.trimmed = 1;
        thumb_trim();
    }
    m->px = thumb_make(m->path, &m->e, &m->w, &m->h, &m->made);
}

static void thumb_done(struct gui_window *owner, void *arg, int cancelled)
{
    struct tmake *m = arg;
    struct view *v;
    int i;
    (void)owner, (void)cancelled;
    thumbs.busy = 0;
    for (v = views; v && v != m->v; v = v->next)
        ;
    if (v && v->tp && !v->arc && !strcmp(v->tp_dir, m->dir))
        for (i = 0; i < v->tp_n; i++)
            if (v->tp[i].state == 1 && tp_is(&v->tp[i], &m->e)) {
                struct tpic *t = &v->tp[i];
                if (m->px) {
                    char line[120];
                    t->px = m->px, t->w = (short)m->w, t->h = (short)m->h, t->state = 2;
                    thumbs.bytes += (unsigned long)t->w * (unsigned long)t->h * sizeof *t->px;
                    m->px = NULL;
                    gui_damage(v->list);
                    snprintf(line, sizeof line, "%s %dx%d %s", m->e.name, t->w, t->h, m->made ? "made" : "kept");
                    say("thumb", line);
                } else {
                    t->state = 3;
                    say("thumb none", m->e.name);
                }
                break;
            }
    free(m->px);
    free(m);
    thumb_next(NULL);
}

/* Room made for one more, which is `than` rows from what its view shows (0: on the screen): the thumbnail
   farthest from what its own view shows goes, if that is farther. 0: none is. (Only farther ones: two rows as far
   as each other would take each other's room in turn for ever.) */
static int thumb_evict(int than)
{
    struct view *v, *bv = NULL;
    int best = -1, far = than;
    for (v = views; v; v = v->next) {
        int first = 0, n, r, rows;
        if (!v->tp || v->view != GUI_VIEW_THUMBS)
            continue;
        n = gui_vlist_shown(v->list, &first);
        rows = v->n;
        for (r = 0; r < rows; r++) {
            int ent = v->ord[r], d = r < first ? first - r : r >= first + n ? r - (first + n) + 1 : 0;
            if (ent < v->tp_n && v->tp[ent].state == 2 && d > far)
                far = d, best = ent, bv = v;
        }
    }
    if (!bv)
        return 0;
    gui_damage(bv->list);
    tp_free(&bv->tp[best]);
    bv->tp[best].state = 0;
    return 1;
}

static void thumb_next(void *arg)
{
    struct view *v;
    int any = 0;
    (void)arg;
    for (v = views; v; v = v->next)
        any |= v->tp != NULL;
    if (!any) {                                 /* (no view shows thumbnails any more) */
        if (thumbs.ticking)
            gui_idle(thumb_next, NULL, 0);
        thumbs.ticking = 0;
        return;
    }
    if (thumbs.busy || jobs_running())
        return;
    for (v = views; v; v = v->next) {
        int first = 0, n, r, rows;
        if (!v->tp || v->view != GUI_VIEW_THUMBS)
            continue;
        n = gui_vlist_shown(v->list, &first);
        rows = v->n;
        for (r = first; r < rows && r < first + 2 * n; r++) {  /* (what is shown, then as much after it) */
            int ent = v->ord[r];
            struct tmake *m;
            if (ent >= v->n || ent >= v->tp_n || v->tp[ent].state != 0 || !tp_is(&v->tp[ent], &v->ents[ent]))
                continue;
            while (thumbs.bytes + GUI_THUMB * GUI_THUMB * sizeof(unsigned) > THUMB_ROOM)
                if (!thumb_evict(r < first + n ? 0 : r - (first + n) + 1)) {
                    if (r < first + n)
                        break;                  /* (what is on the screen is made, whatever the room) */
                    return;                     /* (no room for those after the screen's) */
                }
            if (!(m = calloc(1, sizeof *m)))
                return;
            m->v = v, m->e = v->ents[ent];
            snprintf(m->dir, sizeof m->dir, "%s", v->dir);
            gui_path_join(m->path, sizeof m->path, v->dir, v->ents[ent].name);
            v->tp[ent].state = 1;
            thumbs.busy = 1;
            if (!gui_task_start(NULL, NULL, thumb_work, m, thumb_done, 0)) {   /* (no threads: made here) */
                thumb_work(NULL, m);
                thumb_done(NULL, m, 0);
            }
            return;
        }
    }
}

static void set_view(struct view *v, int view)
{
    v->view = view;
    gui_vlist_view(v->list, view);
    if (v->view_menu) {
        gui_menu_check(v->view_menu, C_BIG, view == GUI_VIEW_ICONS);
        gui_menu_check(v->view_menu, C_SMALL, view == GUI_VIEW_SMALL);
        gui_menu_check(v->view_menu, C_THUMBS, view == GUI_VIEW_THUMBS);
        gui_menu_check(v->view_menu, C_DETAILS, view == GUI_VIEW_DETAIL);
    }
    if (v->browser)
        bview.view = view;
}

static void retitle(struct view *v)
{
    char t[400], dir[300];
    snprintf(t, sizeof t, "%s%s", gui_dos_text(v->dir, dir, sizeof dir), v->browser ? " - Files" : "");
    gui_title(v->win, t);
}

/* The browser's way: a folder gone to joins it after the one shown (what lay ahead is forgotten); Back and
   Forward move along it. The address bar says the folder, and keeps the ones typed or gone to. */
static void way(struct view *v)
{
    if (!v->browser)
        return;
    if (!v->moving && (!v->nhist || strcmp(v->hist[v->at], v->dir))) {
        if (v->nhist && v->at == HIST - 1) {
            memmove(v->hist[0], v->hist[1], sizeof v->hist[0] * (HIST - 1));
            v->at--;
        }
        if (v->nhist)
            v->at++;
        snprintf(v->hist[v->at], sizeof v->hist[0], "%s", v->dir);
        v->nhist = v->at + 1;
    }
    gui_command_enable(v->win, C_BACK, v->at > 0);
    gui_command_enable(v->win, C_FORWARD, v->at + 1 < v->nhist);
    gui_command_enable(v->win, C_UP, v->site ? strchr(v->dir + 7, '/') && strchr(v->dir + 7, '/')[1] : strlen(v->dir) > 3);
    {                                           /* in an archive: what a ZIP can have done to it, and no more; on
                                                   another computer: the first five, and no properties or pictures */
        static const int changes[] = { C_NEWDIR, C_DELETE, C_PASTE, C_DELETE_NOW, C_RENAME, C_CUT, C_FIND, C_EXTRACT,
                                       C_ZIP, C_EXTRACT_TO, C_OPENWITH, C_PROPS, C_THUMBS };
        size_t k;
        for (k = 0; k < sizeof changes / sizeof changes[0]; k++)
            gui_command_enable(v->win, changes[k], v->site ? k < 5 : !v->arc ? 1 : k < 5 ? in_zip(v) || in_img(v) : k >= 11);
    }
    if (v->address) {
        gui_set_text(v->address, v->dir);
        gui_combo_add_top(v->address, v->dir);
    }
}

/* A folder's node in the browser's tree: down from its drive's, each folder on the way opened first (open), or not.
   One on the way not there: the last one found (open), or NULL (not: a folder above it was never opened). */
static struct gui_node *tree_walk(struct view *v, const char *dir, int open)
{
    char root[4], part[64], shown[128];
    const char *rest, *e;
    struct gui_node *n, *c;
    size_t k;
    snprintf(root, sizeof root, "%c:", toupper((unsigned char)dir[0]));
    if (!(n = gui_tree_child(v->tree, NULL, root)))
        return NULL;
    for (rest = strlen(dir) > 3 ? dir + 3 : ""; *rest; rest += k + (e ? 1 : 0)) {
        e = strchr(rest, '\\');
        k = e ? (size_t)(e - rest) : strlen(rest);
        snprintf(part, sizeof part, "%.*s", (int)k, rest);
        if (open)
            gui_tree_expand(v->tree, n, 1);
        if (!(c = gui_tree_child(v->tree, n, gui_dos_text(part, shown, sizeof shown))))
            return open ? n : NULL;
        n = c;
    }
    return n;
}

/* The browser's tree follows the folder shown (phase E), however it was gone to (the address bar, Back, Up, a
   folder opened in the list, Find's Go To): down from its drive, each folder on the way opened. */
static void tree_follow(struct view *v)
{
    struct gui_node *n;
    if (!v->tree || !v->dir[0] || v->site)      /* (another computer's folders are not in the tree) */
        return;
    v->following = 1;                           /* (what the tree tells on the way is no going) */
    if ((n = tree_walk(v, v->dir, 1)) != NULL && gui_tree_get(v->tree) != n)
        gui_tree_set(v->tree, n);
    v->following = 0;
}

/* (2026-12-16) The tree after a change made here (a folder made, renamed, deleted, pasted or put back; Refresh),
   once the folder shown has been listed: its node's folders asked for again (gui_tree_refresh: those still there
   stay as they were, open or shut), opening and choosing nothing. The folder shown gone itself (renamed or deleted
   from another window): the nearest one above it that is still there, so that its node goes, with all under it.
   (An archive shown: the folder it is in.) Nothing if the folder's node isn't in the tree, or was never opened. */
static void tree_refresh(struct view *v)
{
    char dir[260];
    struct gui_node *n;
    if (!v->tree || !v->dir[0] || v->site)
        return;
    snprintf(dir, sizeof dir, "%s", v->arc ? v->arc_file : v->dir);
    if (v->arc)
        gui_path_up(dir);
    while (strlen(dir) > 3 && !gui_is_dir(dir))
        gui_path_up(dir);
    if ((n = tree_walk(v, dir, 0)) != NULL) {
        v->tree_again = 1;
        gui_tree_refresh(v->tree, n);
        v->tree_again = 0;
    }
}

/* ---- a folder on another computer (phase F; site.c): asked for, and shown when the answer has come */

struct site_ask {
    struct view *v;
    unsigned gen;
};

static void site_open(struct view *v, const char *url);
static int site_command(struct view *v, int id, int r);

static void site_leave(struct view *v)
{
    if (v->site) {
        arc_rows_free(v);
        v->site = 0;
    }
    v->site_gen++;                              /* (an answer still on its way is nobody's) */
}

static void go(struct view *v, const char *dir);

static void site_listed(void *ctx, int err, const char *why, const char *url, struct site_ent *ents, int n)
{
    struct site_ask *a = ctx;
    struct view *v, *asked = a->v;
    unsigned gen = a->gen;
    char t[500];
    int i, same, pending;
    free(a);
    for (v = views; v && v != asked; v = v->next)
        ;
    if (!v || gen != v->site_gen) {             /* its window has gone, or it has gone elsewhere since */
        free(ents);
        return;
    }
    if (err) {
        snprintf(t, sizeof t, GUI_T("The other computer's folder can't be shown: %s."),
                 why && why[0] ? why : GUI_T(remote_error(err)));
        say("site", "refused");
        gui_message(v->win, GUI_T("Files"), t, GUI_MB_OK);
        if (!v->dir[0])                         /* (a window opened for it: the boot drive's top instead) */
            go(v, "C:\\");
        else
            status_text(v);
        return;
    }
    if (v->arc)
        arc_leave(v);
    kept_save(v);                               /* (the names and ids as they were: the rows follow them) */
    arc_rows_free(v);
    free(v->ents);
    v->ents = calloc((size_t)(n ? n : 1), sizeof *v->ents);
    v->arc_row = calloc((size_t)(n ? n : 1), sizeof *v->arc_row);
    v->n = 0;
    for (i = 0; v->ents && v->arc_row && i < n; i++) {
        struct gui_dirent *d = &v->ents[v->n];
        if (!(v->arc_row[v->n] = malloc(strlen(ents[i].name) + 1)))
            break;
        strcpy(v->arc_row[v->n], ents[i].name);
        snprintf(d->name, sizeof d->name, "%s", ents[i].name);
        arc_text(ents[i].name, d->text, sizeof d->text);
        d->dir = ents[i].dir;
        d->size = ents[i].size > 0xFFFFFFFFull ? 0xFFFFFFFFul : (unsigned long)ents[i].size;
        d->date = ents[i].date, d->time = ents[i].time;
        v->n++;
    }
    free(ents);
    same = v->site && !strcmp(v->dir, url);     /* (the folder shown again: a Refresh, a change made here) */
    v->site = 1;
    snprintf(v->dir, sizeof v->dir, "%s", url);
    if (v->watch)
        glos_close(v->watch);
    v->watch = 0;
    thumbs_drop(v);
    way(v);
    retitle(v);
    pending = v->pend[0] != 0;
    fill(v);                                    /* (the row chosen kept by its id; a new folder's name edited) */
    if (!(pending && !v->pend[0]) && v->n && (!same || cur_row(v) < 0))
        gui_vlist_set(v->list, 0);              /* (a folder gone to: its first row, as before) */
    status_text(v);
    snprintf(t, sizeof t, "%d %s", v->n, url);
    say("site listed", t);
}

static void site_go(struct view *v, const char *url)
{
    struct site_ask *a = calloc(1, sizeof *a);
    if (!a)
        return;
    a->v = v, a->gen = ++v->site_gen;
    gui_set_text(v->status, GUI_T("Asking the other computer..."));
    if (site_list(v->win, url, site_listed, a) != 0) {
        free(a);
        gui_message(v->win, GUI_T("Files"), GUI_T("There is no memory for that."), GUI_MB_OK);
    }
}

static void go(struct view *v, const char *dir)
{
    char file[260], in[520], t[300];
    int in_arc;
    v->pend[0] = 0;                             /* (a folder just made elsewhere is no longer named here) */
    if (site_is(dir)) {                         /* on another computer: shown when it has answered */
        site_go(v, dir);
        return;
    }
    site_leave(v);
    in_arc = arc_split(dir, file, sizeof file, in, sizeof in);
    if (in_arc && (!v->arc || strcmp(v->arc_file, file))) {     /* into an archive: opened first */
        int err;
        struct arc *a = arc_open(file, &err);
        if (!a) {
            snprintf(t, sizeof t, GUI_T("%s can't be opened: %s."), gui_path_name(file), GUI_T(arc_error(err)));
            gui_message(v->win, GUI_T("Files"), t, GUI_MB_OK);
            say("archive", "refused");
            if (v->dir[0])
                return;                         /* (the folder shown stays) */
            gui_path_up(file);                  /* (a window opened for it: the folder it is in) */
            dir = file;
            in_arc = 0;
        } else {
            arc_leave(v);
            v->arc = a;
            snprintf(v->arc_file, sizeof v->arc_file, "%s", file);
            gui_stat(file, &v->arc_was);
            say("archive", arc_kind(a));
        }
    }
    if (in_arc) {                               /* about in an archive */
        if (!arc_has_folder(v->arc, in))
            in[0] = 0;
        snprintf(v->arc_in, sizeof v->arc_in, "%s", in);
        snprintf(v->dir, sizeof v->dir, "%s%s%s", file, in[0] ? "\\" : "", in);
        {
            char *q;
            for (q = v->dir + strlen(file); *q; q++)
                if (*q == '/')
                    *q = '\\';
        }
    } else {
        if (v->arc)
            arc_leave(v);
        snprintf(v->dir, sizeof v->dir, "%s", dir);
    }
    tree_follow(v);
    way(v);
    if (v->watch)
        glos_close(v->watch);
    if (v->arc) {                               /* (the archive's own folder is watched: the file may change) */
        snprintf(file, sizeof file, "%s", v->arc_file);
        gui_path_up(file);
    }
    v->watch = glos_fs_watch(v->arc ? file : v->dir);
    retitle(v);
    fill(v);
    if (v->n) {
        gui_vlist_set(v->list, 0);
        status_text(v);                         /* (the first chosen: as a refresh would say it) */
    }
    drv_read(&drives);                          /* (U7) Eject for the drive shown, if it can be put away */
    eject_state(v);
}

static int jobs_running(void);

/* A watched folder has changed. While a job is at work its own writing changes folders a file at a time: a
   folder shown is listed again once a second at most then (job_tick), and at the job's end; a paste of a
   hundred files was a hundred listings, each longer than the last, and the job waited for every one of them
   (a second and more for two small files on a 486). */
void folder_changed(unsigned watch)
{
    struct view *v;
    for (v = views; v; v = v->next)
        if (v->watch == watch) {
            if (jobs_running()) {
                v->stale = 1;
                continue;
            }
            fill(v);
            say("refreshed", v->dir);
        }
}

/* ---- the files chosen */

static int chosen_paths(struct view *v, char (*out)[260], int room)
{
    int i, n = 0;
    for (i = 0; i < v->n && n < room; i++)
        if (row_chosen(v, i) && row_path(v, i, out[n], 260) == 0)
            n++;
    return n;
}

/* ---- copying, moving, removing: folders with what is in them */

/* A paste's work is done in the background (phase E; docs/v1/apps/files.md, File operations): on a thread of
   the toolkit's (gui_task), so that Files' windows, the desktop among them, go on answering. What there is to
   copy is counted first (in kilobytes), for a bar and the time left. A job that has run a second has a window
   of its own, no dialog over anything: its folder may be closed and the work goes on, and Files stays until it
   is done. Cancel stops it after the piece of a file in hand; the file cut short is taken away.

   The functions down to job_work run on the work's thread: nothing of a window is touched there. What the
   window's thread shows it reads from the job's counts (job_tick). */

#define JOB_ITEMS 64
#define JOB_BUF 16384

struct job {
    struct job *next;
    struct gui_task *task;              /* (NULL: no threads to be had, done at once on the window's thread) */
    struct gui_window *win;             /* its progress: made with it, shown when it has run a second */
    struct gui_widget *line, *left, *bar;
    char *buf;
    unsigned began;
    unsigned t_work, t_count, t_end;    /* when the work's thread took it up, had counted, had done (job_done says
                                           how long each took: where a job's time goes on a slow PC) */
    int n, cut, del, shown;             /* (del: a delete: `from` alone, and the counts are of files and folders) */
    int ext;                            /* an archive unpacked whole (Extract Here): said so */
    int bin;                            /* a delete that goes to the Recycle folder (recycle.c) */
    int site;                           /* to or from another computer (site.c): `from` or `to` are addresses
                                           (a delete there: arc[] says which are folders) */
    unsigned site_kb;                   /* ... the kilobytes of the files done before the one in hand */
    int zip;                            /* a ZIP changed (zfile): 1: each `from` put into it under the name `to`
                                           (with what is in it, a folder); 2: the `to`s and all under them taken
                                           out of it; 3: as 1, a new ZIP (Add to ZIP): said so */
    char zfile[260];
    int img;                            /* a disk's image changed (zfile), as zip 1 and 2 (put in; taken out) */
    char why[120];                      /* (img) why it was not changed */
    unsigned char arc[JOB_ITEMS];       /* the item is a thing of an archive: `from` is its path there */
    volatile int at, ok, counted;       /* the item in hand, the items done well, the count is whole */
    volatile unsigned total_kb, done_kb;
    unsigned char well[JOB_ITEMS];      /* the items done well, each */
    char from[JOB_ITEMS][260], to[JOB_ITEMS][260];
};

static struct job *jobs;
static int jobs_running(void) { return jobs != NULL; }
int folder_slow;                        /* -slowcopy (the suites'): ten seconds before each file, to cancel in */

static int job_stopped(struct job *j) { return j->task && gui_task_cancelled(j->task); }

static int copy_file(struct job *j, const char *from, const char *to)
{
    FILE *a, *b;
    size_t n;
    unsigned part = 0;
    int bad = 0, k;
    for (k = 0; folder_slow && k < 200 && !job_stopped(j); k++)
        glos_sleep(50);
    if (job_stopped(j) || !(a = gui_fopen(from, "rb")))
        return -1;
    if (!(b = gui_fopen(to, "wb"))) {
        fclose(a);
        return -1;
    }
    while (!bad && (n = fread(j->buf, 1, JOB_BUF, a)) > 0) {
        if (fwrite(j->buf, 1, n, b) != n)
            bad = 1;
        part += (unsigned)n;
        j->done_kb += part >> 10;
        part &= 1023;
        if (job_stopped(j))
            bad = 1;
    }
    fclose(a);
    if (fclose(b) != 0)
        bad = 1;
    if (bad) {
        gui_unlink(to);                         /* (a piece of a file is no copy) */
    } else {
        struct gui_dirent st;                   /* the copy is as old as what it was copied from, as DOS's COPY */
        if (gui_stat(from, &st) == 0)           /* leaves it */
            gui_set_time(to, st.date, st.time);
    }
    return bad ? -1 : 0;
}

/* A thing of an archive unpacked to `to` (phase E): a file, or a folder with all that is in it (inner "": the
   whole archive), in one pass through the archive. Each gets the name DOS can have (arc_dos_path). */
struct unpack {
    struct job *j;
    struct arc *a;
    const char *inner;
    size_t ilen, skip;                  /* skip: the item's own DOS path's length, which `to` stands for */
    const char *to;
    FILE *f;
    char path[260];
    unsigned part;
    int bad, wrote;
};

static void make_folders(const char *path, int itself)
{
    char p[260];
    size_t i;
    snprintf(p, sizeof p, "%s", path);
    for (i = 3; p[i]; i++)
        if (p[i] == '\\') {
            p[i] = 0;
            if (!gui_is_dir(p))
                gui_mkdir(p);
            p[i] = '\\';
        }
    if (itself && !gui_is_dir(p))
        gui_mkdir(p);
}

static int unpack_begin(void *ctx, unsigned i, const struct arc_entry *e)
{
    struct unpack *u = ctx;
    const char *dos, *rel;
    int k;
    if (job_stopped(u->j))
        return -1;
    if (u->ilen && (strncmp(e->name, u->inner, u->ilen) != 0 || (e->name[u->ilen] && e->name[u->ilen] != '/')))
        return 0;
    if (!(dos = arc_dos_path(u->a, i))) {
        u->bad = 1;
        return 0;
    }
    rel = strlen(dos) > u->skip ? dos + u->skip + (u->skip != 0) : "";
    if (strlen(u->to) + strlen(rel) + 2 > sizeof u->path) {
        u->bad = 1;                     /* (a path longer than DOS has) */
        return 0;
    }
    snprintf(u->path, sizeof u->path, "%s%s%s", u->to, rel[0] ? "\\" : "", rel);
    make_folders(u->path, e->dir);
    if (e->dir)
        return 0;
    for (k = 0; folder_slow && k < 200 && !job_stopped(u->j); k++)
        glos_sleep(50);
    if (job_stopped(u->j))
        return -1;
    if (e->how != ARC_OK || !(u->f = gui_fopen(u->path, "wb"))) {
        u->bad = 1;
        return 0;
    }
    u->wrote = 0;
    return 1;
}

static int unpack_data(void *ctx, const void *p, unsigned n)
{
    struct unpack *u = ctx;
    if (fwrite(p, 1, n, u->f) != n) {
        u->wrote = -1;
        return 1;
    }
    u->part += n;
    u->j->done_kb += u->part >> 10;
    u->part &= 1023;
    return job_stopped(u->j);
}

static void unpack_end(void *ctx, unsigned i, int err)
{
    struct unpack *u = ctx;
    const struct arc_entry *e = arc_at(u->a, i);
    if (!u->f)
        return;                         /* (a folder's) */
    if (fclose(u->f) != 0 || u->wrote < 0)
        err = ARC_E_OPEN;
    u->f = NULL;
    if (err != ARC_OK) {
        gui_unlink(u->path);            /* (a piece of a file is no file) */
        u->bad = 1;
    } else if (e && e->date) {
        gui_set_time(u->path, e->date, e->time);
    }
}

static int unpack_tree(struct job *j, const char *file, const char *inner, const char *to)
{
    static const struct arc_sink sink = { unpack_begin, unpack_data, unpack_end };
    struct unpack u;
    char base[260];
    int r;
    memset(&u, 0, sizeof u);
    if (!(u.a = arc_open(file, NULL)))
        return -1;
    if (arc_dos_of(u.a, inner, base, sizeof base) != 0) {
        arc_close(u.a);
        return -1;
    }
    u.j = j, u.inner = inner, u.ilen = strlen(inner), u.skip = strlen(base), u.to = to;
    if (!inner[0])
        make_folders(to, 1);            /* (the whole archive: into a folder of its own) */
    r = arc_walk(u.a, &sink, &u);
    arc_close(u.a);
    return r != ARC_OK || u.bad || job_stopped(j) ? -1 : 0;
}

/* What a thing of an archive comes to unpacked, in kilobytes (a job's count). */
static unsigned unpack_count(const char *file, const char *inner)
{
    struct arc *a = arc_open(file, NULL);
    size_t n = strlen(inner);
    unsigned i, kb = 0;
    for (i = 0; a && i < arc_count(a); i++) {
        const struct arc_entry *e = arc_at(a, i);
        if (!e->dir && (!n || (!strncmp(e->name, inner, n) && (!e->name[n] || e->name[n] == '/'))))
            kb += (unsigned)((e->size + 1023) >> 10);
    }
    arc_close(a);
    return kb;
}

static int copy_tree(struct job *j, const char *from, const char *to)
{
    struct gui_dirent *e;
    int n, i, bad = 0;
    char a[260], b[520];
    if (j->arc[j->at] && arc_split(from, a, sizeof a, b, sizeof b))
        return unpack_tree(j, a, b, to);
    if (!gui_is_dir(from))
        return copy_file(j, from, to);
    if (gui_mkdir(to) != 0 && !gui_is_dir(to))
        return -1;
    if ((n = gui_dir_read(from, &e)) < 0)
        return -1;
    for (i = 0; i < n && !job_stopped(j); i++) {
        gui_path_join(a, sizeof a, from, e[i].name);
        gui_path_join(b, 260, to, e[i].name);
        bad |= copy_tree(j, a, b) != 0;
    }
    free(e);
    return bad || job_stopped(j) ? -1 : 0;
}

static int remove_tree(struct job *j, const char *path)
{
    struct gui_dirent *e;
    int n, i, bad = 0;
    char a[260];
    if (j->del)
        j->done_kb++;
    if (!gui_is_dir(path))
        return gui_unlink(path);
    if ((n = gui_dir_read(path, &e)) < 0)
        return -1;
    for (i = 0; i < n && !(j->del && job_stopped(j)); i++) {    /* (a move's taking away is not cut short: what
                                                                   was copied whole goes) */
        gui_path_join(a, sizeof a, path, e[i].name);
        bad |= remove_tree(j, a) != 0;
    }
    free(e);
    return bad || (j->del && job_stopped(j)) ? -1 : gui_rmdir(path);
}

/* What there is to copy, in kilobytes (a file's rounded up); to delete: how many files and folders. */
static void job_count(struct job *j, const char *path, int depth)
{
    struct gui_dirent st, *e;
    int n, i;
    char p[260];
    if (job_stopped(j))
        return;
    if (!gui_is_dir(path)) {
        if (j->del)
            j->total_kb++;
        else if (gui_stat(path, &st) == 0)
            j->total_kb += (st.size + 1023) >> 10;
        return;
    }
    if (j->del)
        j->total_kb++;
    if (depth > 24 || (n = gui_dir_read(path, &e)) < 0)
        return;
    for (i = 0; i < n; i++)
        if (e[i].dir) {
            gui_path_join(p, sizeof p, path, e[i].name);
            job_count(j, p, depth + 1);
        } else {
            j->total_kb += j->del ? 1 : (e[i].size + 1023) >> 10;
        }
    free(e);
}

/* ---- a ZIP changed (phase E): on the work's thread, as the rest */

struct znames {                         /* names in the archive, sorted once all are there */
    char **name;
    unsigned char *seen;
    int n, room;
};

static int znames_add(struct znames *z, const char *name)
{
    if (z->n == z->room) {
        int room = z->room ? z->room * 2 : 64;
        char **m = realloc(z->name, (size_t)room * sizeof *m);
        if (!m)
            return -1;
        z->name = m, z->room = room;
    }
    if (!(z->name[z->n] = strdup(name)))
        return -1;
    z->n++;
    return 0;
}

static int znames_cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void znames_free(struct znames *z)
{
    int i;
    for (i = 0; i < z->n; i++)
        free(z->name[i]);
    free(z->name);
    free(z->seen);
}

/* The names a thing gets in the archive, itself and (a folder) all in it. */
static void zip_names(struct znames *z, const char *from, const char *name, int depth)
{
    struct gui_dirent *e;
    char a[260], b[520];
    int n, i;
    znames_add(z, name);
    if (depth > 24 || !gui_is_dir(from) || (n = gui_dir_read(from, &e)) < 0)
        return;
    for (i = 0; i < n; i++) {
        gui_path_join(a, sizeof a, from, e[i].name);
        snprintf(b, sizeof b, "%s/%s", name, e[i].name);
        zip_names(z, a, b, depth + 1);
    }
    free(e);
}

/* An entry that was there under a name now put in again: the old one (the first of the two) goes. seen: 0 for
   a name the archive had before (its first entry is the old one), anything else for the rest. */
static int zip_drop_old(void *ctx, const char *name)
{
    struct znames *z = ctx;
    char **hit = bsearch(&name, z->name, (size_t)z->n, sizeof *z->name, znames_cmp);
    if (!hit || z->seen[hit - z->name])
        return 0;
    z->seen[hit - z->name] = 1;
    return 1;
}

/* An entry that is one of the names, or under one. */
static int zip_drop_under(void *ctx, const char *name)
{
    struct job *j = ctx;
    int i;
    for (i = 0; i < j->n; i++) {
        size_t n = strlen(j->to[i]);
        if (!strncmp(name, j->to[i], n) && (!name[n] || name[n] == '/')) {
            j->well[i] = 1;
            return 1;
        }
    }
    return 0;
}

static int zip_add(struct job *j, struct arcw *w, const char *from, const char *name, int depth)
{
    struct gui_dirent st, *e;
    char a[260], b[520];
    int n, i, bad = 0;
    FILE *f;
    size_t got;
    unsigned part = 0;
    if (job_stopped(j) || gui_stat(from, &st) != 0)
        return -1;
    if (st.dir) {
        if (arcw_folder(w, name, st.date, st.time) != 0 || depth > 24 || (n = gui_dir_read(from, &e)) < 0)
            return -1;
        for (i = 0; i < n && !bad; i++) {
            gui_path_join(a, sizeof a, from, e[i].name);
            snprintf(b, sizeof b, "%s/%s", name, e[i].name);
            bad = zip_add(j, w, a, b, depth + 1) != 0;
        }
        free(e);
        return bad ? -1 : 0;
    }
    for (i = 0; folder_slow && i < 200 && !job_stopped(j); i++)
        glos_sleep(50);
    if (job_stopped(j) || !(f = gui_fopen(from, "rb")))
        return -1;
    bad = arcw_begin(w, name, st.date, st.time) != 0;
    while (!bad && (got = fread(j->buf, 1, JOB_BUF, f)) > 0) {
        bad = arcw_data(w, j->buf, (unsigned)got) != 0 || job_stopped(j);
        part += (unsigned)got;
        j->done_kb += part >> 10;
        part &= 1023;
    }
    fclose(f);
    if (!bad)
        bad = arcw_end(w) != 0;
    return bad ? -1 : 0;
}

static void zip_work(struct job *j)
{
    struct znames z;
    struct gui_dirent st;
    struct arcw *w;
    int i, bad = 0, olds = 0, there = gui_stat(j->zfile, &st) == 0;
    memset(&z, 0, sizeof z);
    if (j->zip == 2) {                          /* taken out */
        j->counted = 1;
        if (arc_zip_remove(j->zfile, zip_drop_under, j) > 0)
            for (i = 0; i < j->n; i++)
                j->ok += j->well[i];
        else
            memset(j->well, 0, sizeof j->well);
        return;
    }
    for (i = 0; i < j->n; i++) {
        job_count(j, j->from[i], 0);
        zip_names(&z, j->from[i], j->to[i], 0);
    }
    j->counted = 1;
    /* Which of those names the archive has already (a paste that replaces: asked about before): their old
       entries go once the new are in. */
    if (there && z.n && (z.seen = malloc((size_t)z.n)) != NULL) {
        struct arc *old = arc_open(j->zfile, NULL);
        qsort(z.name, (size_t)z.n, sizeof *z.name, znames_cmp);
        for (i = 0; i < z.n; i++) {
            z.seen[i] = (unsigned char)(old && arc_find(old, z.name[i]) >= 0 ? 0 : 2);
            olds += !z.seen[i];
        }
        arc_close(old);
    }
    if (!(w = arcw_open(j->zfile, 1, 2, NULL))) {
        znames_free(&z);
        return;
    }
    for (i = 0; i < j->n && !bad && !job_stopped(j); i++) {
        j->at = i;
        bad = zip_add(j, w, j->from[i], j->to[i], 0) != 0;
    }
    /* All or nothing: a ZIP half added to is the ZIP as it was (a new one: none). */
    if (arcw_close(w, !bad && !job_stopped(j)) != ARC_OK) {
        znames_free(&z);
        return;
    }
    for (i = 0; i < j->n; i++)
        j->well[i] = 1, j->ok++;
    if (olds)                                   /* (now that the new are in) */
        arc_zip_remove(j->zfile, zip_drop_old, &z);
    znames_free(&z);
    for (i = 0; j->cut && i < j->n; i++)        /* (a move: what was put in is taken away where it was) */
        remove_tree(j, j->from[i]);
}

/* ---- ... into a disk's image shown (2026-11-23: apps/shared/fatimg.c). What is put in or taken out is done to a
   copy of the image beside it (NAME.$$$), which takes the image's place only once all of it is done: an image half
   written to (no room, a name that is not DOS's) is the image as it was. A new folder and a rename are done to
   the image itself: one entry each. */

static int img_io(void *ctx, unsigned long lba, unsigned char *data, unsigned count, int write)
{
    FILE *f = ctx;
    if (fseek(f, (long)(lba * 512), SEEK_SET) != 0)
        return -1;
    return (write ? fwrite(data, 512, count, f) : fread(data, 512, count, f)) == count ? 0 : -1;
}

/* A folder `path` made in the image `file` (name NULL), or the thing at `path` given the name `name`. 0, or -1. */
static int img_edit(const char *file, const char *path, const char *name)
{
    FILE *f = gui_fopen(file, "r+b");
    char why[80];
    struct fatimg *v = f ? fatimg_open(img_io, f, why, sizeof why) : NULL;
    int r;
    if (!v) {
        if (f)
            fclose(f);
        return -1;
    }
    {
        time_t now = time(NULL);                /* (a new folder dated now, as DOS dates them) */
        struct tm *t = localtime(&now);
        unsigned short date = t ? (unsigned short)((t->tm_year - 80) << 9 | (t->tm_mon + 1) << 5 | t->tm_mday) : 0;
        unsigned short tim = t ? (unsigned short)(t->tm_hour << 11 | t->tm_min << 5 | t->tm_sec / 2) : 0;
        r = name ? fatimg_rename(v, path, name) : fatimg_mkdir(v, path, date, tim);
    }
    r |= fatimg_close(v);
    fclose(f);
    return r ? -1 : 0;
}

static int img_put(struct job *j, struct fatimg *v, const char *from, const char *name, int depth)
{
    struct gui_dirent st, *e;
    char a[260], b[520];
    int n, i, r;
    unsigned char *data;
    FILE *f;
    if (job_stopped(j) || gui_stat(from, &st) != 0)
        return -1;
    if (st.dir) {
        struct fatimg_entry *x = NULL;
        int there = fatimg_list(v, name, &x) >= 0;
        free(x);
        if (!there && fatimg_mkdir(v, name, st.date, st.time) != 0) {
            snprintf(j->why, sizeof j->why, GUI_T("the folder %s couldn't be made there (no room, or not a DOS name)"),
                     gui_path_name(name));
            return -1;
        }
        if (depth > 24 || (n = gui_dir_read(from, &e)) < 0)
            return -1;
        for (i = 0, r = 0; i < n && !r; i++) {
            gui_path_join(a, sizeof a, from, e[i].name);
            snprintf(b, sizeof b, "%s/%s", name, e[i].name);
            r = img_put(j, v, a, b, depth + 1);
        }
        free(e);
        return r;
    }
    for (i = 0; folder_slow && i < 200 && !job_stopped(j); i++)
        glos_sleep(50);
    if (st.size > (32ul << 20) || !(data = malloc(st.size ? st.size : 1)))     /* (it goes in whole) */
        return snprintf(j->why, sizeof j->why, GUI_T("%s is too large"), gui_path_name(from)), -1;
    if (!(f = gui_fopen(from, "rb")) || fread(data, 1, st.size, f) != st.size) {
        if (f)
            fclose(f);
        free(data);
        return snprintf(j->why, sizeof j->why, GUI_T("%s couldn't be read"), gui_path_name(from)), -1;
    }
    fclose(f);
    r = fatimg_add(v, name, data, st.size, st.date, st.time);
    if (r == -1 && fatimg_remove(v, name) == 0)         /* one of its name there: put in its place (as asked) */
        r = fatimg_add(v, name, data, st.size, st.date, st.time);
    free(data);
    j->done_kb += (unsigned)(st.size >> 10);
    if (r == -2)
        snprintf(j->why, sizeof j->why, GUI_T("there is no room in it for %s"), gui_path_name(from));
    else if (r)
        snprintf(j->why, sizeof j->why, GUI_T("%s is not a DOS name"), gui_path_name(name));
    return r ? -1 : 0;
}

static int img_take(struct fatimg *v, const char *name, int depth)     /* a file, or a folder with all in it */
{
    struct fatimg_entry *e = NULL;
    char b[520];
    int n = fatimg_list(v, name, &e), i, r = 0;
    if (n < 0) {
        free(e);
        return fatimg_remove(v, name);
    }
    for (i = 0; i < n && !r; i++) {
        snprintf(b, sizeof b, "%s/%s", name, e[i].dos);
        r = depth < 24 ? img_take(v, b, depth + 1) : -1;
    }
    free(e);
    return r ? -1 : fatimg_remove(v, name);
}

static void img_work(struct job *j)
{
    char tmp[270], bak[270], why[80] = "";
    const char *dot = strrchr(gui_path_name(j->zfile), '.');
    size_t stem = dot ? (size_t)(dot - j->zfile) : strlen(j->zfile);
    struct fatimg *v = NULL;
    FILE *a, *b = NULL, *rw = NULL;
    size_t got;
    int i, bad = 0;
    for (i = 0; j->img == 1 && i < j->n; i++)
        job_count(j, j->from[i], 0);
    j->counted = 1;
    snprintf(tmp, sizeof tmp, "%.*s.$$$", (int)stem, j->zfile);
    snprintf(bak, sizeof bak, "%.*s.BAK", (int)stem, j->zfile);
    if (!j->buf && !(j->buf = malloc(JOB_BUF))) {        /* (a delete's job has none of its own) */
        snprintf(j->why, sizeof j->why, "%s", GUI_T("there is not enough memory"));
        return;
    }
    if (!(a = gui_fopen(j->zfile, "rb")) || !(b = gui_fopen(tmp, "wb"))) {    /* the copy written to */
        snprintf(j->why, sizeof j->why, "%s", GUI_T("there is no room for a copy of it beside it"));
        bad = 1;
    }
    while (!bad && (got = fread(j->buf, 1, JOB_BUF, a)) > 0)
        bad = fwrite(j->buf, 1, got, b) != got;
    if (a)
        fclose(a);
    if (b && fclose(b) != 0)
        bad = 1;
    if (!bad && (!(rw = gui_fopen(tmp, "r+b")) || !(v = fatimg_open(img_io, rw, why, sizeof why)))) {
        snprintf(j->why, sizeof j->why, "%s", rw ? why : GUI_T("its copy couldn't be opened"));
        bad = 1;
    }
    for (i = 0; !bad && i < j->n && !job_stopped(j); i++) {
        j->at = i;
        bad = (j->img == 1 ? img_put(j, v, j->from[i], j->to[i], 0) : img_take(v, j->to[i], 0)) != 0;
        if (bad && !j->why[0])
            snprintf(j->why, sizeof j->why, GUI_T("%s couldn't be taken out"), gui_path_name(j->to[i]));
    }
    if (v && fatimg_close(v) != 0 && !bad) {
        snprintf(j->why, sizeof j->why, "%s", GUI_T("its tables couldn't be written"));
        bad = 1;
    }
    if (rw && fclose(rw) != 0 && !bad) {
        snprintf(j->why, sizeof j->why, "%s", GUI_T("the copy couldn't be written"));
        bad = 1;
    }
    if (bad || job_stopped(j)) {
        gui_unlink(tmp);
        return;
    }
    gui_unlink(bak);                            /* the copy in the image's place: the image kept until it is */
    if (gui_rename(j->zfile, bak) != 0 || gui_rename(tmp, j->zfile) != 0) {
        gui_rename(bak, j->zfile);
        gui_unlink(tmp);
        snprintf(j->why, sizeof j->why, "%s", GUI_T("the new image couldn't take its place"));
        return;
    }
    gui_unlink(bak);
    for (i = 0; i < j->n; i++)
        j->well[i] = 1, j->ok++;
    for (i = 0; j->cut && j->img == 1 && i < j->n; i++)        /* (a move: what was put in is taken away where it was) */
        remove_tree(j, j->from[i]);
}

/* ---- ... to and from another computer (phase F; site.c). A folder goes with what is in it. What is fetched gets
   names DOS can have (one that is there already: the next number); what is sent keeps the names it has. */

static void site_moved(void *ctx, unsigned long long done, unsigned long long total)
{
    struct job *j = ctx;
    (void)total;
    j->done_kb = j->site_kb + (unsigned)(done >> 10);
}

static int site_fetch(struct job *j, const char *from, int dir, const char *to)
{
    struct site_ent *e = NULL;
    int n = 0, i, bad = 0, r;
    if (job_stopped(j))
        return -1;
    if (!dir) {
        r = site_get(from, to, site_moved, j);
        j->site_kb = j->done_kb;
        if (r != REMOTE_OK)
            gui_unlink(to);
        return r == REMOTE_OK ? 0 : -1;
    }
    gui_mkdir(to);
    if (site_read(from, &e, &n) != REMOTE_OK)
        return -1;
    for (i = 0; i < n && !job_stopped(j); i++) {
        struct gui_dirent st;
        char a[260], b[260], dos[16];
        unsigned k = 0;
        if (strlen(from) + strlen(e[i].name) + 2 > sizeof a) {
            bad = 1;
            continue;
        }
        site_join(a, sizeof a, from, e[i].name);
        do {                                    /* (two long names that DOS would have alike: numbered) */
            arc_dos_part(e[i].name, (unsigned)strlen(e[i].name), k, dos);
            gui_path_join(b, sizeof b, to, dos);
        } while (++k < 100 && (gui_is_dir(b) || gui_stat(b, &st) == 0));
        if (site_fetch(j, a, e[i].dir, b) != 0)
            bad = 1;
    }
    free(e);
    return bad || job_stopped(j) ? -1 : 0;
}

static int site_send(struct job *j, const char *from, const char *to)
{
    struct gui_dirent *e;
    int n, i, bad = 0, r;
    if (job_stopped(j))
        return -1;
    if (!gui_is_dir(from)) {
        r = site_put(from, to, site_moved, j);
        j->site_kb = j->done_kb;
        return r == REMOTE_OK ? 0 : -1;
    }
    if (site_exists(to, NULL) != 1 && site_mkdir(to) != REMOTE_OK)
        return -1;
    if ((n = gui_dir_read(from, &e)) < 0)
        return -1;
    for (i = 0; i < n && !job_stopped(j); i++) {
        char a[260], b[260];
        if (strlen(to) + strlen(e[i].name) + 2 > sizeof b) {
            bad = 1;
            continue;
        }
        gui_path_join(a, sizeof a, from, e[i].name);
        site_join(b, sizeof b, to, e[i].name);
        if (site_send(j, a, b) != 0)
            bad = 1;
    }
    free(e);
    return bad || job_stopped(j) ? -1 : 0;
}

static int site_delete(struct job *j, const char *url, int dir)
{
    struct site_ent *e = NULL;
    int n = 0, i, bad = 0;
    if (job_stopped(j))
        return -1;
    if (dir) {
        if (site_read(url, &e, &n) != REMOTE_OK)
            return -1;
        for (i = 0; i < n && !job_stopped(j); i++) {
            char a[260];
            if (strlen(url) + strlen(e[i].name) + 2 > sizeof a) {
                bad = 1;
                continue;
            }
            site_join(a, sizeof a, url, e[i].name);
            if (site_delete(j, a, e[i].dir) != 0)
                bad = 1;
        }
        free(e);
        if (bad || job_stopped(j))
            return -1;
    }
    j->done_kb++;
    return site_remove(url, dir) == REMOTE_OK ? 0 : -1;
}

static void site_work(struct job *j)
{
    int i, dir;
    j->counted = 1;                             /* (what there is on the other side is not counted first) */
    j->t_count = glos_ticks();
    for (i = 0; i < j->n && !job_stopped(j); i++) {
        int ok;
        j->at = i;
        if (j->del)
            ok = site_delete(j, j->from[i], j->arc[i]) == 0;
        else if (site_is(j->from[i]))           /* (connected first: an address from the Terminal's pane may be
                                                   of a computer no folder of Files' has shown) */
            ok = site_connect(j->task, j->win, j->from[i]) == REMOTE_OK && site_exists(j->from[i], &dir) == 1
                 && site_fetch(j, j->from[i], dir, j->to[i]) == 0;
        else
            ok = site_send(j, j->from[i], j->to[i]) == 0;
        if (ok) {
            j->well[i] = 1;
            j->ok++;
        }
    }
}

static void job_work(struct gui_task *t, void *arg)
{
    struct job *j = arg;
    int i;
    (void)t;
    j->t_work = j->t_count = glos_ticks();
    if (j->site) {
        site_work(j);
        j->t_end = glos_ticks();
        return;
    }
    if (j->zip) {
        zip_work(j);
        j->t_end = glos_ticks();
        return;
    }
    if (j->img) {
        img_work(j);
        j->t_end = glos_ticks();
        return;
    }
    for (i = 0; i < j->n; i++) {
        char file[260], in[520];
        if (j->arc[i] && arc_split(j->from[i], file, sizeof file, in, sizeof in))
            j->total_kb += unpack_count(file, in);
        else
            job_count(j, j->from[i], 0);
    }
    j->counted = 1;
    j->t_count = glos_ticks();
    for (i = 0; i < j->n && !job_stopped(j); i++) {
        j->at = i;
        if (j->del ? (j->bin ? recycle_put(j->from[i]) == 0 : remove_tree(j, j->from[i]) == 0)
            : j->cut ? (gui_rename(j->from[i], j->to[i]) == 0
                        || (copy_tree(j, j->from[i], j->to[i]) == 0 && remove_tree(j, j->from[i]) == 0))
            : copy_tree(j, j->from[i], j->to[i]) == 0) {
            j->well[i] = 1;
            j->ok++;
        }
    }
    j->t_end = glos_ticks();
}

/* ---- ... and on the window's thread: its progress, and its end */

/* A view inside a ZIP or a disk's image that a job is changing. Such a job writes a copy and then renames the copy
   into the file's place, and between the two renames there is no such file: a listing then found none, took the
   archive for gone and left for the folder it was in, where the keys after the job went (files-img natively, the
   view in C:\IMG after the Delete in C:\IMG\WORK.IMG, 2026-12-07). It is listed at the job's end (job_done). */
static int arc_busy(const struct view *v)
{
    const struct job *j;
    for (j = jobs; v->arc && j; j = j->next)
        if ((j->zip || j->img) && !strcasecmp(j->zfile, v->arc_file))
            return 1;
    return 0;
}

static void job_tick(void *arg)                 /* four times a second while there are jobs */
{
    struct job *j;
    static unsigned ticks;
    (void)arg;
    if (!(++ticks & 3)) {                       /* once a second: the folders that changed meanwhile */
        struct view *v;
        for (v = views; v; v = v->next)
            if (v->stale && !arc_busy(v)) {
                v->stale = 0;
                fill(v);
                say("refreshed", v->dir);
            }
    }
    for (j = jobs; j; j = j->next) {
        unsigned run = glos_ticks() - j->began, total = j->total_kb, done = j->done_kb;
        char t[200], name[128];
        int at = j->at;
        if (!j->shown) {
            if (run < 1000)
                continue;
            j->shown = 1;
            gui_show(j->win, 1);
            say("progress", j->del ? "deleting" : j->cut ? "moving" : "copying");
        }
        if (done > total)
            done = total;
        snprintf(t, sizeof t, GUI_T("%s (%d of %d)"), gui_dos_text(gui_path_name(j->from[at]), name, sizeof name),
                 at + 1, j->n);
        gui_set_text(j->line, t);
        if (job_stopped(j)) {
            snprintf(t, sizeof t, "%s", GUI_T("Stopping..."));
        } else if (!j->counted || !done || run < 3000) {
            snprintf(t, sizeof t, "%s", GUI_T("Working out how long it takes..."));
        } else {
            unsigned left = (unsigned)((unsigned long long)run * (total - done) / done / 1000);
            if (left < 90)
                snprintf(t, sizeof t, GUI_T("About %u seconds left"), left < 5 ? 5 : (left + 4) / 5 * 5);
            else
                snprintf(t, sizeof t, GUI_T("About %u minutes left"), (left + 30) / 60);
        }
        gui_set_text(j->left, t);
        gui_progress_set(j->bar, (int)(done >> 2), (total >> 2) ? (int)(total >> 2) : 1);
    }
}

static void job_cancel(struct gui_widget *b, int what)
{
    struct job *j = b->win->user;
    (void)what;
    if (j->task)
        gui_task_cancel(j->task);
}

static void job_close(struct gui_window *w)     /* (its close box: Cancel; it goes when the work has stopped) */
{
    struct job *j = w->user;
    if (j->task)
        gui_task_cancel(j->task);
}

static void job_done(struct gui_window *owner, void *arg, int cancelled)
{
    struct job *j = arg, **p;
    struct view *v;
    char t[80];
    (void)owner;
    for (p = &jobs; *p; p = &(*p)->next)
        if (*p == j) {
            *p = j->next;
            break;
        }
    if (!jobs)
        gui_idle(job_tick, NULL, 0);
    if (j->task) {                              /* its time, in milliseconds: until the work's thread took it up, the
                                                   counting, the work, and until this was told of its end */
        snprintf(t, sizeof t, "start=%u count=%u work=%u told=%u", j->t_work - j->began, j->t_count - j->t_work,
                 j->t_end - j->t_count, glos_ticks() - j->t_end);
        say("job", t);
    }
    if (j->del) {
        int i;
        for (i = 0; i < j->n; i++)
            if (j->well[i]) {
                if (j->bin)
                    say("recycled", j->from[i]);
                say("deleted", j->from[i]);
            }
    } else if (j->zip == 3) {
        say("zipped", j->ok == j->n ? gui_path_name(j->zfile) : "nothing");
    } else {
        snprintf(t, sizeof t, "%d %s%s", j->ok, j->ext ? "unpacked" : j->cut ? "moved" : "copied", cancelled ? " stopped" : "");
        say(j->ext ? "extracted" : "pasted", t);
    }
    if (j->zip || j->img)
        arc_changed(j->zfile);
    if (j->img && j->ok < j->n && !cancelled && j->why[0]) {   /* (all or nothing: nothing of it went in) */
        char m[220];
        snprintf(m, sizeof m, GUI_T("The image was not changed: %s."), j->why);
        say("image unchanged", j->why);
        gui_message(owner, GUI_T("Files"), m, GUI_MB_OK);
    }
    for (v = views; v; v = v->next) {           /* (where it wrote and what it took from, shown as they are now) */
        v->stale = 0;
        if (v->site && j->site) {
            site_go(v, v->dir);
        } else {
            fill(v);
            tree_refresh(v);                    /* (the folders made, moved or deleted in the tree too) */
        }
    }
    gui_close(j->win);
    free(j->buf);
    free(j);
}

static void job_start(struct job *j)
{
    struct gui_widget *box, *row;
    j->began = glos_ticks();
    j->win = gui_window(j->del ? GUI_T("Deleting") : j->ext ? GUI_T("Unpacking") : j->zip == 3 ? GUI_T("Packing")
                        : j->cut ? GUI_T("Moving") : GUI_T("Copying"), 320, 0, GUI_W_DIALOG);
    j->win->user = j;
    j->win->on_close = job_close;
    box = gui_vbox(j->win->root, 6, 8);
    j->line = gui_label(box, " ");
    gui_size(j->line, 300, 0);
    j->bar = gui_progress(box, 100);
    gui_size(j->bar, 300, 0);
    j->left = gui_label(box, " ");
    gui_size(j->left, 300, 0);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("Cancel"), job_cancel, 0)->flags |= GUI_CANCEL;
    j->next = jobs;
    jobs = j;
    if (!(j->task = gui_task_start(NULL, NULL, job_work, j, job_done, 0))) {
        job_work(NULL, j);                      /* (no threads to be had: done here, the window waiting) */
        job_done(NULL, j, 0);
        return;
    }
    gui_idle(job_tick, NULL, 250);
}

/* A paste onto a name that is there already (phase E) is asked about: Replace (a file: written over; a folder:
   what is copied goes into it, over its files of the same names), Skip, Keep Both (the copy gets a name that
   is free: LETTER~1.TXT), or Cancel, with which nothing of the paste is done; "for all" answers for the rest
   of this paste. All of it is asked before any of it is done (the work is a job's, below). Before this a paste
   wrote over what was there without a word. */
enum { CLASH_REPLACE = 1, CLASH_SKIP, CLASH_BOTH, CLASH_STOP };

static struct {
    struct gui_widget *all;
    int for_all;
} clash;

static void clash_button(struct gui_widget *b, int what)
{
    (void)what;
    clash.for_all = gui_checked(clash.all);     /* (read while the dialog is there) */
    gui_end_modal(b->win, b->id);
}

static int clash_ask(struct view *v, const char *name, int dir)
{
    struct gui_window *d = gui_window(GUI_T("Paste"), 340, 0, GUI_W_DIALOG);
    struct gui_widget *box, *row;
    char t[200], shown[128];
    int r;
    d->owner = v->win;
    box = gui_vbox(d->root, 6, 8);
    snprintf(t, sizeof t, dir ? GUI_T("A folder named %s is here already.") : GUI_T("A file named %s is here already."),
             gui_dos_text(name, shown, sizeof shown));
    gui_label(box, t);
    gui_label(box, dir ? GUI_T("Replace copies into it, over files of the same names.")
                       : GUI_T("Replace writes over it. Keep Both names the copy anew."));
    clash.all = gui_check(box, GUI_T("Do this for &all that are here already"), 0);
    clash.for_all = 0;
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("&Replace"), clash_button, CLASH_REPLACE);
    gui_button(row, GUI_T("&Skip"), clash_button, CLASH_SKIP)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("&Keep Both"), clash_button, CLASH_BOTH);
    gui_button(row, GUI_T("Cancel"), clash_button, CLASH_STOP)->flags |= GUI_CANCEL;
    r = gui_modal(d);                           /* (which closes it) */
    return r >= CLASH_REPLACE && r <= CLASH_BOTH ? r : CLASH_STOP;     /* (its close box: Cancel) */
}

/* A name that is free in dir, made from name as DOS makes its short ones: LETTER~1.TXT, ~2 ... (six of its
   letters kept, five from ~10 on). */
static int free_name(const char *dir, const char *name, char *out, int room)
{
    const char *dot = strrchr(name, '.');
    int stem = dot && dot > name ? (int)(dot - name) : (int)strlen(name), k;
    char leaf[24];
    struct gui_dirent e;
    if (!dot || dot == name)
        dot = "";
    for (k = 1; k < 100; k++) {
        int keep = k < 10 ? 6 : 5;
        snprintf(leaf, sizeof leaf, "%.*s~%d%.4s", stem < keep ? stem : keep, name, k, dot);
        gui_path_join(out, room, dir, leaf);
        if (gui_stat(out, &e) != 0)
            return 0;
    }
    return -1;
}

/* Is `to` the folder `from`, or under it? */
static int inside(const char *from, const char *to)
{
    size_t n = strlen(from);
    return !strncasecmp(from, to, n) && (!to[n] || to[n] == '\\');
}

/* A name in the ZIP shown that nothing there has: NAME~1.EXT, as free_name's on a disc. */
static int zip_free_name(struct view *v, const char *name, char *out, size_t room)
{
    const char *dot = strrchr(name, '.');
    int stem = dot && dot > name ? (int)(dot - name) : (int)strlen(name), k;
    if (!dot || dot == name)
        dot = "";
    for (k = 1; k < 100; k++) {
        int keep = k < 10 ? 6 : 5;
        snprintf(out, room, "%s%s%.*s~%d%.4s", v->arc_in, v->arc_in[0] ? "/" : "", stem < keep ? stem : keep, name, k, dot);
        if (arc_find(v->arc, out) < 0 && !arc_has_folder(v->arc, out))
            return 0;
    }
    return -1;
}

/* A paste into the ZIP shown: what was cut or copied is put into it (a job's work: zip_work), under its own
   names in the folder shown. One of that name there already is asked about as on a disc. */
static void paste_zip(struct view *v)
{
    struct job *j = NULL;
    int i, all = 0;
    char to[520], file[260], in[520];
    if (!clip.n || !(j = calloc(1, sizeof *j)) || !(j->buf = malloc(JOB_BUF))) {
        free(j);
        say("pasted", clip.cut ? "0 moved" : "0 copied");
        return;
    }
    j->cut = clip.cut;
    if (in_img(v))
        j->img = 1;
    else
        j->zip = 1;
    snprintf(j->zfile, sizeof j->zfile, "%s", v->arc_file);
    for (i = 0; i < clip.n && j->n < JOB_ITEMS; i++) {
        const char *name = gui_path_name(clip.paths[i]);
        int dir = gui_is_dir(clip.paths[i]), a;
        if (arc_split(clip.paths[i], file, sizeof file, in, sizeof in) || !strcasecmp(clip.paths[i], v->arc_file)) {
            gui_message(v->win, GUI_T("Files"), GUI_T("An archive's own things are unpacked to a folder first; "
                                                    "and an archive is not put into itself."), GUI_MB_OK);
            continue;
        }
        snprintf(to, sizeof to, "%s%s%s", v->arc_in, v->arc_in[0] ? "/" : "", name);
        if (strlen(to) >= sizeof j->to[0])
            continue;
        if (arc_find(v->arc, to) >= 0 || arc_has_folder(v->arc, to)) {  /* one of that name is there already */
            a = all ? all : clash_ask(v, name, dir && arc_has_folder(v->arc, to));
            if (a == CLASH_STOP) {
                free(j->buf);
                free(j);
                say("pasted", "cancelled");
                return;
            }
            if (!all && clash.for_all)
                all = a;
            if (a == CLASH_SKIP || (a == CLASH_BOTH && zip_free_name(v, name, to, sizeof j->to[0]) != 0))
                continue;
        }
        snprintf(j->from[j->n], sizeof j->from[0], "%s", clip.paths[i]);
        snprintf(j->to[j->n++], sizeof j->to[0], "%s", to);
    }
    if (clip.cut)
        clip.n = 0;
    if (!j->n) {
        say("pasted", j->cut ? "0 moved" : "0 copied");
        free(j->buf);
        free(j);
        return;
    }
    job_start(j);
}

static void paste(struct view *v)
{
    struct job *j;
    int i, all = 0;
    char to[260];
    struct gui_dirent e;
    if (v->arc) {
        paste_zip(v);
        return;
    }
    if (clip.n && (v->site || site_is(clip.paths[0]))) {       /* to or from another computer: no asking, as it is */
        if (v->site && site_is(clip.paths[0])) {
            gui_message(v->win, GUI_T("Files"),
                        GUI_T("From one computer's folder to another's: copy it to a folder of this PC first."), GUI_MB_OK);
            return;
        }
        if (!(j = calloc(1, sizeof *j)) || !(j->buf = malloc(JOB_BUF))) {
            free(j);
            return;
        }
        j->site = 1;
        if (!v->site)                           /* (fetched: the sessions' keys as they are now, for site_connect) */
            site_sessions(NULL, 0, 1);
        for (i = 0; i < clip.n && j->n < JOB_ITEMS; i++) {
            const char *name = v->site ? gui_path_name(clip.paths[i]) : site_last(clip.paths[i]);
            char dos[16];
            if (v->site) {
                if (strlen(v->dir) + strlen(name) + 2 > sizeof to)
                    continue;
                site_join(to, sizeof to, v->dir, name);
            } else {
                arc_dos_part(name, (unsigned)strlen(name), 0, dos);
                gui_path_join(to, sizeof to, v->dir, dos);
            }
            snprintf(j->from[j->n], sizeof j->from[0], "%s", clip.paths[i]);
            snprintf(j->to[j->n++], sizeof j->to[0], "%s", to);
        }
        if (!j->n) {
            free(j->buf);
            free(j);
            return;
        }
        job_start(j);
        return;
    }
    if (!clip.n || !(j = calloc(1, sizeof *j)) || !(j->buf = malloc(JOB_BUF))) {
        say("pasted", clip.cut ? "0 moved" : "0 copied");
        return;
    }
    j->cut = clip.cut;
    for (i = 0; i < clip.n && j->n < JOB_ITEMS; i++) {
        const char *name = gui_path_name(clip.paths[i]);
        int dir = gui_is_dir(clip.paths[i]), in_arc;
        char file[260], in[520], dos[260];
        if ((in_arc = arc_split(clip.paths[i], file, sizeof file, in, sizeof in)) != 0) {
            struct arc *a = arc_open(file, NULL);       /* a thing of an archive: under the name DOS can have */
            int ok = a && in[0] && arc_dos_of(a, in, dos, sizeof dos) == 0;
            dir = ok && arc_has_folder(a, in);
            arc_close(a);
            if (!ok)
                continue;
            name = strrchr(dos, '\\') ? strrchr(dos, '\\') + 1 : dos;
            j->cut = 0;                         /* (never moved out of one) */
        }
        gui_path_join(to, sizeof to, v->dir, name);
        if (!strcmp(to, clip.paths[i])) {       /* into its own folder: a copy beside it; a move: it is there */
            if (clip.cut || free_name(v->dir, name, to, sizeof to) != 0)
                continue;
        } else if (dir && inside(clip.paths[i], to)) {
            gui_message(v->win, GUI_T("Files"), GUI_T("A folder can't be put into itself."), GUI_MB_OK);
            continue;
        } else if (gui_stat(to, &e) == 0) {     /* one of that name is here already */
            int a = all ? all : clash_ask(v, name, dir && e.dir);
            if (a == CLASH_STOP) {              /* Cancel: nothing of this paste is done */
                free(j->buf);
                free(j);
                say("pasted", "cancelled");
                return;
            }
            if (!all && clash.for_all)
                all = a;
            if (a == CLASH_SKIP || (a == CLASH_BOTH && free_name(v->dir, name, to, sizeof to) != 0))
                continue;
        }
        j->arc[j->n] = (unsigned char)in_arc;
        snprintf(j->from[j->n], sizeof j->from[0], "%s", clip.paths[i]);
        snprintf(j->to[j->n++], sizeof j->to[0], "%s", to);
    }
    if (clip.cut)
        clip.n = 0;
    if (!j->n) {
        say("pasted", j->cut ? "0 moved" : "0 copied");
        free(j->buf);
        free(j);
        return;
    }
    job_start(j);                               /* (its end says what was pasted, and shows the folders anew) */
}

/* (2026-12-14, the owner's: dragging between Files and the Terminal's SFTP pane) A folder's list is a drag's source
   (its chosen things: this PC's as files, another computer's as their sftp:// addresses) and a drop's target (files,
   or sftp:// addresses: "sftp-urls", a line each, the SFTP pane's), copied in as Paste copies them (the far side's
   names made DOS's). Files' own clipboard is as it was after. */
static unsigned sftp_urls(void)
{
    static unsigned f;
    if (!f)
        f = glos_clip_format("sftp-urls");
    return f;
}

static int drag_offer(struct gui_widget *w, glos_handle t)
{
    struct view *v = view_of(w->win);
    static char paths[64][260];
    const char *p[64];
    int n, i;
    if (!v || v->arc || (n = chosen_paths(v, paths, 64)) <= 0)
        return -1;
    if (v->site) {
        static char urls[64 * 262];
        size_t k = 0;
        for (i = 0; i < n; i++)
            k += (size_t)snprintf(urls + k, sizeof urls - k, "%s\n", paths[i]);
        if (!sftp_urls() || gui_clip_put(t, sftp_urls(), urls, k) != 0)
            return -1;
        gui_clip_put_text(t, urls, k);
    } else {
        for (i = 0; i < n; i++)
            p[i] = paths[i];
        if (gui_clip_put_files(t, p, n) != 0)
            return -1;
    }
    printf("FILES drag %d\n", n);
    fflush(stdout);
    return 0;
}

static void drop_in(struct gui_widget *w, int where, glos_handle data, unsigned effect)
{
    static char keep[sizeof clip.paths];
    struct view *v = view_of(w->win);
    int keep_n = clip.n, keep_cut = clip.cut, n = 0;
    size_t len = 0, at;
    char *b;
    (void)where, (void)effect;
    if (!v || gui_drag_from() == w) {           /* (within its own list: nothing to copy) */
        glos_close(data);
        return;
    }
    memcpy(keep, clip.paths, sizeof keep);
    if ((b = gui_drop_read(data, GLOS_CLIP_FILES, &len)) != NULL) {
        for (at = 0; at < len && n < 64; at += strlen(b + at) + 1)
            if (b[at])
                snprintf(clip.paths[n++], sizeof clip.paths[0], "%s", b + at);
    } else if (sftp_urls() && (b = gui_drop_read(data, sftp_urls(), &len)) != NULL) {
        char *line, *e, *grown = realloc(b, len + 1);
        if (grown)
            b = grown, b[len] = 0;
        line = grown ? b : NULL;
        for (; line && *line && n < 64; line = e ? e + 1 : NULL) {
            if ((e = strchr(line, '\n')) != NULL)
                *e = 0;
            if (site_is(line))
                snprintf(clip.paths[n++], sizeof clip.paths[0], "%s", line);
        }
    }
    glos_close(data);
    free(b);
    printf("FILES dropped %d\n", n);
    fflush(stdout);
    if (n) {
        clip.n = n, clip.cut = 0;
        paste(v);
    }
    memcpy(clip.paths, keep, sizeof keep);
    clip.n = keep_n, clip.cut = keep_cut;
}

/* ---- the commands */

static void closing(struct gui_window *w);
static void properties(struct view *v);
static void find_files(struct view *v);
static void open_with(struct view *v, const char *path);
static void columns_show(struct view *v);

/* ---- (parity plan G4) names, dates and attributes changed in place: the grid's model's set, and New Folder */

/* A name typed (text, UTF-8) as DOS can have it: its bytes in DOS's code page into out. 0, or -1 with the reason: a
   letter the code page hasn't got, a character DOS's names never have, a device's name (CON, PRN, AUX, NUL, COM1-9,
   LPT1-9, CLOCK$: DOS opens the device, whatever the folder), or, without long names, more than 8.3 or one of the
   characters only long names may have. */
static int name_refused(const struct view *v, const char *text, char *out, int room, char *why, int wroom)
{
    static const char *const devices[] = { "CON", "PRN", "AUX", "NUL", "CLOCK$", 0 };
    const unsigned char *p;
    char base[16];
    int lfn = 0, stem = 0, ext = -1, k;
#ifdef __DJGPP__
    lfn = _use_lfn(v->dir) != 0;
#else
    (void)v;
#endif
    if (gui_text_dos(text, out, room) != 0) {
        snprintf(why, (size_t)wroom, "%s", GUI_T("DOS's code page hasn't got all of its letters"));
        return -1;
    }
    if (!strcmp(out, ".") || !strcmp(out, "..")) {
        snprintf(why, (size_t)wroom, "%s", GUI_T("That is a folder's way up, not a name"));
        return -1;
    }
    for (p = (const unsigned char *)out; *p; p++) {
        if (*p < 0x20 || strchr("\"*/:<>?\\|", *p)) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("A name has none of \" * / : < > ? \\ |"));
            return -1;
        }
        if (!lfn && strchr("+,;=[] ", *p)) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("Without long names a name has no space, nor + , ; = [ ]"));
            return -1;
        }
        if (*p == '.' && ext < 0 && p != (const unsigned char *)out)
            ext = 0;
        else if (ext >= 0)
            ext += *p == '.' ? 9 : 1;
        else
            stem++;
    }
    if (!lfn && (stem < 1 || stem > 8 || ext > 3)) {
        snprintf(why, (size_t)wroom, "%s", GUI_T("A DOS name: up to 8 letters or digits, a dot and 3 (NOTES.TXT)"));
        return -1;
    }
    for (k = 0; out[k] && out[k] != '.' && k < (int)sizeof base - 1; k++)
        base[k] = (char)toupper((unsigned char)out[k]);
    base[k] = 0;
    for (k = 0; devices[k] && strcmp(devices[k], base); k++)
        ;
    if (devices[k] || ((!strncmp(base, "COM", 3) || !strncmp(base, "LPT", 3)) && base[3] >= '1' && base[3] <= '9'
                       && !base[4])) {
        snprintf(why, (size_t)wroom, GUI_T("%s is a device's name: DOS has no file of it"), base);
        return -1;
    }
    return 0;
}

static void clean_name(const char *in, char *out, int room)    /* (spaces at its ends left out) */
{
    size_t n;
    while (*in == ' ')
        in++;
    snprintf(out, (size_t)room, "%s", in);
    for (n = strlen(out); n && out[n - 1] == ' '; n--)
        out[n - 1] = 0;
}

static int name_taken(const struct view *v, int i, const char *name)    /* another of the entries has that name */
{
    int k;
    for (k = 0; k < v->n; k++)
        if (k != i && same_name(v, v->ents[k].name, name))
            return 1;
    return 0;
}

/* The entry i renamed, wherever it is (this PC, the ZIP or disk image shown, another computer): 0, its new name in it
   (its id kept: the rows follow it when listed again), or -1 with the reason. */
static int rename_ent(struct view *v, int i, const char *typed, char *why, int wroom)
{
    struct gui_dirent *e = &v->ents[i];
    char name[260], dos[260], was[600], now[600];
    int k;
    clean_name(typed, name, sizeof name);
    if (!name[0]) {
        snprintf(why, (size_t)wroom, "%s", GUI_T("A name can't be empty"));
        return -1;
    }
    if (v->site) {                              /* another computer's: its own names, by the site's rename */
        if (strchr(name, '/') || !strcmp(name, ".") || !strcmp(name, "..")) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("A name has no / in it"));
            return -1;
        }
        if (!strcmp(name, v->arc_row[i]))
            return 0;
        if (strlen(v->dir) + strlen(name) + 2 > sizeof now) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("The name is too long"));
            return -1;
        }
        site_join(was, sizeof was, v->dir, v->arc_row[i]);
        site_join(now, sizeof now, v->dir, name);
        if (name_taken(v, i, name) || site_exists(now, NULL) == 1) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("There is one of that name there already"));
            return -1;
        }
        if ((k = site_rename(was, now)) != REMOTE_OK) {
            snprintf(why, (size_t)wroom, GUI_T("It couldn't be renamed: %s"), GUI_T(remote_error(k)));
            return -1;
        }
        say("site renamed", name);
    } else if (v->arc && !in_img(v)) {          /* the ZIP shown: the entry, or the folder and all under it */
        if (strpbrk(name, "/\\:") || !strcmp(name, ".") || !strcmp(name, "..")) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("A name has no \\, / or : in it"));
            return -1;
        }
        snprintf(was, sizeof was, "%s%s%s", v->arc_in, v->arc_in[0] ? "/" : "", v->arc_row[i]);
        snprintf(now, sizeof now, "%s%s%s", v->arc_in, v->arc_in[0] ? "/" : "", name);
        if (!strcmp(was, now))
            return 0;
        if (arc_find(v->arc, now) >= 0 || arc_has_folder(v->arc, now)) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("There is one of that name there already"));
            return -1;
        }
        if ((k = arc_zip_rename(v->arc_file, was, now)) <= 0) {
            snprintf(why, (size_t)wroom, "%s", k < 0 ? GUI_T(arc_error(k)) : GUI_T("It couldn't be renamed"));
            return -1;
        }
        say("renamed", now);
        arc_changed(v->arc_file);
    } else {                                    /* DOS's names: this PC's, or the disk image's */
        if (name_refused(v, name, dos, sizeof dos, why, wroom))
            return -1;
        if (!strcmp(dos, e->name))
            return 0;
        if (!same_name(v, dos, e->name) && name_taken(v, i, dos)) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("There is one of that name here already"));
            return -1;
        }
        if (in_img(v)) {
            snprintf(was, sizeof was, "%s%s%s", v->arc_in, v->arc_in[0] ? "/" : "", v->arc_row[i]);
            if (img_edit(v->arc_file, was, dos) != 0) {
                snprintf(why, (size_t)wroom, "%s", GUI_T("It couldn't be renamed"));
                return -1;
            }
            say("renamed", dos);
            arc_changed(v->arc_file);
        } else {
            struct gui_dirent st;
            gui_path_join(was, sizeof was, v->dir, e->name);
            gui_path_join(now, sizeof now, v->dir, dos);
            if (!same_name(v, dos, e->name) && (gui_stat(now, &st) == 0 || gui_is_dir(now))) {
                snprintf(why, (size_t)wroom, "%s", GUI_T("There is one of that name here already"));
                return -1;
            }
            if (gui_rename(was, now) != 0) {
                snprintf(why, (size_t)wroom, "%s", GUI_T("It couldn't be renamed: is it open in a program?"));
                return -1;
            }
            say("renamed", now);
        }
        snprintf(name, sizeof name, "%s", dos);
    }
    if (v->arc_row && (v->arc || v->site)) {    /* (the entry as it is now, its id kept) */
        char *keep = malloc(strlen(name) + 1);
        if (keep) {
            strcpy(keep, name);
            free(v->arc_row[i]);
            v->arc_row[i] = keep;
        }
    }
    snprintf(e->name, sizeof e->name, "%s", name);
    if (v->arc || v->site)
        arc_text(name, e->text, sizeof e->text);
    else
        gui_dos_text(name, e->text, sizeof e->text);
    return 0;
}

/* The entry i's date or time (the column's) set, or one of its attributes (this PC's alone). */
static int stamp_ent(struct view *v, int i, int col, const struct gui_cell *in, char *why, int wroom)
{
    struct gui_dirent *e = &v->ents[i];
    char path[300], line[340];
    if (v->arc || v->site) {                    /* (locked there: a set asked all the same) */
        snprintf(why, (size_t)wroom, "%s", GUI_T("Only this PC's files have dates and attributes to change"));
        return -1;
    }
    gui_path_join(path, sizeof path, v->dir, e->name);
    if (col == COL_DATE || col == COL_TIME) {
        int d = ((e->date >> 9) + 1980) * 10000 + ((e->date >> 5) & 15) * 100 + (e->date & 31);
        int t = (e->time >> 11) * 10000 + ((e->time >> 5) & 63) * 100 + (e->time & 31) * 2;
        unsigned short dd, tt;
        if (col == COL_DATE)
            d = in->date;
        else
            t = in->time;
        if (d / 10000 < 1980 || d / 10000 > 2107) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("DOS's dates run from 1980 to 2107"));
            return -1;
        }
        if (e->attr & GUI_ATTR_READONLY) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("It is read-only: DOS won't change its date"));
            return -1;
        }
        dd = (unsigned short)((d / 10000 - 1980) << 9 | (d / 100 % 100) << 5 | d % 100);
        tt = (unsigned short)((t / 10000) << 11 | (t / 100 % 100) << 5 | (t % 100) / 2);
        if (gui_set_time(path, dd, tt) != 0) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("Its date couldn't be changed: is it open in a program?"));
            return -1;
        }
        e->date = dd, e->time = tt;
        snprintf(line, sizeof line, "%s %04d-%02d-%02d %02d:%02d", path, d / 10000, d / 100 % 100, d % 100, t / 10000,
                 t / 100 % 100);
        say("dated", line);
        return 0;
    }
    {
        unsigned bit = attr_bits[col - COL_R], a = in->on ? e->attr | bit : e->attr & ~bit;
        if (gui_set_attr(path, a) != 0) {
            snprintf(why, (size_t)wroom, "%s", GUI_T("Its attributes couldn't be changed"));
            return -1;
        }
        e->attr = (unsigned char)a;
        snprintf(line, sizeof line, "%s %c%c%c%c", path, a & GUI_ATTR_READONLY ? 'R' : '-',
                 a & GUI_ATTR_HIDDEN ? 'H' : '-', a & GUI_ATTR_SYSTEM ? 'S' : '-', a & GUI_ATTR_ARCHIVE ? 'A' : '-');
        say("attributes", line);
    }
    return 0;
}

static int m_set(void *ctx, int row, int col, const struct gui_cell *in, char *why, int room)
{
    struct view *v = ctx;
    if (row < 0 || row >= v->n)
        return -1;
    if (col == COL_NAME)
        return rename_ent(v, v->ord[row], in->text ? in->text : "", why, room);
    return stamp_ent(v, v->ord[row], col, in, why, room);
}

/* An edit of the row's name begun in place (F2, Rename, a folder just made). */
static void rename_start(struct view *v, int r)
{
    if (r < 0)
        return;
    if (gui_grid_edit(v->list, r, COL_NAME) != 0) {
        if (v->arc && !can_rename(v))
            gui_message(v->win, GUI_T("Files"), GUI_T("Only what is in a ZIP can be renamed."), GUI_MB_OK);
        return;
    }
    say("naming", v->ents[v->ord[r]].text);
}

/* (New Folder) the folder just made shows: chosen, its name edited in place. */
static void pend_check(struct view *v)
{
    int r;
    if (!v->pend[0])
        return;
    for (r = 0; r < v->n && !same_name(v, v->ents[v->ord[r]].name, v->pend); r++)
        ;
    if (r == v->n)
        return;                                 /* (not yet: a big folder's later piece, another computer's answer) */
    v->pend[0] = 0;
    gui_vlist_set(v->list, r);
    status_text(v);
    rename_start(v, r);
}

/* New Folder: one made at once under a name nothing there has (NEWDIR, NEWDIR~1 ...; newfolder, newfolder2 ... on
   another computer), then its name edited in place (Esc keeps that one). */
static void new_folder(struct view *v)
{
    char name[64], to[600];
    int k;
    if (v->site) {
        for (k = 1; k < 100; k++) {
            snprintf(name, sizeof name, k > 1 ? "newfolder%d" : "newfolder", k);
            if (!name_taken(v, -1, name))
                break;
        }
        site_join(to, sizeof to, v->dir, name);
        if (strlen(v->dir) + strlen(name) + 2 > sizeof to || site_mkdir(to) != REMOTE_OK) {
            gui_message(v->win, GUI_T("Files"), GUI_T("The folder couldn't be made."), GUI_MB_OK);
            return;
        }
        say("site made", name);
        snprintf(v->pend, sizeof v->pend, "%s", name);
        site_go(v, v->dir);                     /* (its name edited when the listing shows it: pend_check) */
        return;
    }
    snprintf(name, sizeof name, "NEWDIR");
    for (k = 1; k < 100 && name_taken(v, -1, name); k++)
        snprintf(name, sizeof name, "NEWDIR~%d", k);
    if (v->arc) {                               /* in the ZIP or the disk image shown */
        snprintf(to, sizeof to, "%s%s%s", v->arc_in, v->arc_in[0] ? "/" : "", name);
        if (in_img(v)) {
            k = img_edit(v->arc_file, to, NULL);
        } else {
            struct arcw *z;
            k = arc_find(v->arc, to) >= 0 || arc_has_folder(v->arc, to) || !(z = arcw_open(v->arc_file, 1, 2, NULL))
                || (arcw_folder(z, to, 0, 0), arcw_close(z, 1)) != ARC_OK ? -1 : 0;
        }
        arc_changed(v->arc_file);
    } else {
        struct gui_dirent st;
        gui_path_join(to, sizeof to, v->dir, name);
        if (gui_stat(to, &st) == 0 && free_name(v->dir, name, to, sizeof to) != 0)
            k = -1;
        else
            k = gui_mkdir(to);
        snprintf(name, sizeof name, "%s", gui_path_name(to));
    }
    if (k != 0) {
        gui_message(v->win, GUI_T("Files"), GUI_T("The folder couldn't be made."), GUI_MB_OK);
    } else {
        say("made", to);
        snprintf(v->pend, sizeof v->pend, "%s", name);
    }
    fill(v);                                    /* (its name edited now: pend_check) */
    tree_refresh(v);
}

/* A command in a view of another computer's folder: 1 if the rest of command() is to do it as for any folder
   (what only looks at the list and the window), 0 if it was done here or is not done there at all. */
static int site_command(struct view *v, int id, int r)
{
    struct gui_window *w = v->win;
    char t[300], to[260];
    struct job *j;
    int i, k;
    switch (id) {
    case C_OPEN: case C_CLOSE: case C_COPY: case C_PASTE: case C_ALL: case C_BIG: case C_SMALL: case C_DETAILS:
    case C_BACK: case C_FORWARD: case C_ADDRESS: case C_RECYCLE: case C_CONNECT: case C_NEWDIR: case C_RENAME:
    case C_COL_SIZE: case C_COL_TYPE: case C_COL_DATE: case C_COL_ATTR:
        return 1;
    case C_REFRESH:
        site_go(v, v->dir);
        return 0;
    case C_UP:
        snprintf(to, sizeof to, "%s", v->dir);
        if (site_up(to) == 0)
            go(v, to);
        return 0;
    case C_DELETE:
    case C_DELETE_NOW:
        for (i = k = 0; i < v->n; i++)
            k += row_chosen(v, i);
        if (!k)
            return 0;
        if (k == 1)
            snprintf(t, sizeof t, GUI_T("Delete %s from the other computer? It can't be had back."),
                     v->arc_row[v->ord[r >= 0 ? r : 0]]);
        else
            snprintf(t, sizeof t, GUI_T("Delete these %d things from the other computer? They can't be had back."), k);
        if (gui_message(w, GUI_T("Files"), t, GUI_MB_YESNO) != GUI_YES)
            return 0;
        if (!(j = calloc(1, sizeof *j)) || !(j->buf = malloc(JOB_BUF))) {
            free(j);
            return 0;
        }
        j->site = j->del = 1;
        for (i = 0; i < v->n && j->n < JOB_ITEMS; i++)
            if (row_chosen(v, i) && row_path(v, i, j->from[j->n], sizeof j->from[0]) == 0) {
                j->arc[j->n] = v->ents[v->ord[i]].dir;
                j->n++;
            }
        job_start(j);
        return 0;
    }
    return 0;
}

static void command(struct gui_window *w, int id)
{
    struct view *v;
    char name[128], from[260], to[260], t[300];
    static char paths[64][260];
    int r, n, i;
    views_reap();                               /* (U7: a window of a drive gone, freed here: no dialog is up) */
    if (!(v = view_of(w)) || v->eject_was == -2)
        return;
    r = cur_row(v);
    if (v->site && !site_command(v, id, r))
        return;                                 /* (on another computer: done there its own way, or not at all) */
    if (v->arc && (id == C_CUT || id == C_FIND || id == C_EXTRACT || id == C_ZIP || id == C_EXTRACT_TO || id == C_OPENWITH
                   || ((id == C_NEWDIR || id == C_DELETE || id == C_DELETE_NOW || id == C_PASTE || id == C_RENAME)
                       && !in_zip(v) && !in_img(v))))
        return;                                 /* (in an archive: what a ZIP can have done to it, and no more) */
    switch (id) {
    case C_OPEN:
        if (r >= 0)
            gui_send(v->list, GUI_ON_ACTIVATE);
        break;
    case C_OPENWITH:                            /* the chosen file, by a program chosen for it */
        if (r >= 0 && !v->arc && !v->ents[v->ord[r]].dir) {
            char p[260];
            gui_path_join(p, sizeof p, v->dir, v->ents[v->ord[r]].name);
            open_with(v, p);
        }
        break;
    case C_EXTRACT:                             /* the chosen archive unpacked into a folder of its name, here */
    case C_EXTRACT_TO:                          /* ... or in a folder chosen for it */
        if (r < 0)
            break;
        gui_path_join(from, sizeof from, v->dir, v->ents[v->ord[r]].name);
        if (!arc_name_is(from) || gui_is_dir(from)) {
            gui_message(w, GUI_T("Files"), GUI_T("That is no archive Files can unpack."), GUI_MB_OK);
            break;
        }
        {
            struct job *j;
            char *dot, base[260];
            snprintf(base, sizeof base, "%s", v->dir);
            if (id == C_EXTRACT_TO) {
                char *q;
                if (!gui_folder_dialog(w, GUI_T("Extract To"), base, sizeof base))
                    break;
                for (q = base; *q; q++)         /* (a path typed: as DOS has it) */
                    if (*q >= 'a' && *q <= 'z')
                        *q = (char)(*q - 32);
                say("extract to", base);
            }
            snprintf(name, sizeof name, "%s", v->ents[v->ord[r]].name);
            if ((dot = strrchr(name, '.')) != NULL)
                *dot = 0;
            gui_path_join(to, sizeof to, base, name);
            {
                struct gui_dirent st;           /* one of that name is there: a free name beside it */
                if ((gui_stat(to, &st) == 0 || gui_is_dir(to)) && free_name(base, name, to, sizeof to) != 0)
                    break;
            }
            if (!(j = calloc(1, sizeof *j)) || !(j->buf = malloc(JOB_BUF))) {
                free(j);
                break;
            }
            j->ext = 1;
            j->arc[0] = 1;
            snprintf(j->from[0], sizeof j->from[0], "%s", from);
            snprintf(j->to[0], sizeof j->to[0], "%s", to);
            j->n = 1;
            job_start(j);
        }
        break;
    case C_NEWDIR:                              /* (G4) made at once, its name edited in place */
        new_folder(v);
        return;                                 /* (the keyboard the name's editor's) */
    case C_RENAME:                              /* (G4) the name edited in place, in any view */
        rename_start(v, r);
        return;
    case C_COL_SIZE:                            /* (G4) View > Columns: in every window's details */
    case C_COL_TYPE:
    case C_COL_DATE:
    case C_COL_ATTR: {
        struct view *o;
        int bits = id == C_COL_SIZE ? SHOW_SIZE : id == C_COL_TYPE ? SHOW_TYPE
                   : id == C_COL_DATE ? SHOW_DATE : SHOW_ATTR;
        bview.shown ^= bits;
        bview.set = 1;
        for (o = views; o; o = o->next)
            columns_show(o);
        say("columns", id == C_COL_SIZE ? "size" : id == C_COL_TYPE ? "type" : id == C_COL_DATE ? "modified"
                       : "attributes");
        break;
    }
    case C_RECYCLE:
        recycle_window(w);
        for (v = views; v; v = v->next) {       /* (what was put back is shown where it is again) */
            fill(v);
            tree_refresh(v);
        }
        return;
    case C_DELETE:                              /* to the Recycle folder, where the drive has one (recycle.c) ... */
    case C_DELETE_NOW: {                        /* ... or for good: Shift+Del, an archive's things, a floppy's */
        int bin;
        if (!(n = chosen_paths(v, paths, 64)))
            break;
        for (bin = id == C_DELETE && !v->arc, i = 0; i < n && bin; i++)
            bin = recycle_can(paths[i]);
        if (n == 1)
            snprintf(t, sizeof t, bin ? GUI_T("Move %s to the Recycle folder?") : GUI_T("Delete %s for good?"),
                     gui_dos_text(gui_path_name(paths[0]), name, sizeof name));
        else
            snprintf(t, sizeof t, bin ? GUI_T("Move these %d to the Recycle folder?") : GUI_T("Delete these %d for good?"), n);
        if (gui_message(w, GUI_T("Delete"), t, GUI_MB_YESNO) == GUI_YES) {
            struct job *j = calloc(1, sizeof *j);       /* a job's work, as a paste's: its end says what went */
            if (!j)
                break;
            j->del = 1;
            j->bin = bin;
            if (v->arc) {                       /* out of the ZIP (or image) shown: each by its name there */
                if (in_img(v))
                    j->img = 2;
                else
                    j->zip = 2;
                snprintf(j->zfile, sizeof j->zfile, "%s", v->arc_file);
            }
            for (i = 0; i < n && i < JOB_ITEMS; i++) {
                if (v->arc) {
                    char file[260];
                    if (!arc_split(paths[i], file, sizeof file, j->to[j->n], sizeof j->to[0]))
                        continue;
                }
                snprintf(j->from[j->n++], sizeof j->from[0], "%s", paths[i]);
            }
            job_start(j);
        }
        break;
    }
    case C_ZIP:                                 /* a new ZIP of what is chosen, here: named after it (one thing), or
                                                   after the folder (several) */
        if (!(n = chosen_paths(v, paths, 64)))
            break;
        {
            struct job *j;
            struct gui_dirent st;
            char *dot;
            snprintf(name, sizeof name, "%s",
                     n == 1 ? gui_path_name(paths[0]) : strlen(v->dir) > 3 ? gui_path_name(v->dir) : "FILES");
            if ((dot = strrchr(name, '.')) != NULL)
                *dot = 0;
            if (!name[0])
                snprintf(name, sizeof name, "FILES");
            snprintf(t, sizeof t, "%.8s.ZIP", name);
            gui_path_join(to, sizeof to, v->dir, t);
            if (gui_stat(to, &st) == 0 && free_name(v->dir, t, to, sizeof to) != 0)
                break;
            if (!(j = calloc(1, sizeof *j)) || !(j->buf = malloc(JOB_BUF))) {
                free(j);
                break;
            }
            j->zip = 3;
            snprintf(j->zfile, sizeof j->zfile, "%s", to);
            for (i = 0; i < n && i < JOB_ITEMS; i++) {
                snprintf(j->from[j->n], sizeof j->from[0], "%s", paths[i]);
                snprintf(j->to[j->n++], sizeof j->to[0], "%s", gui_path_name(paths[i]));
            }
            job_start(j);
        }
        break;
    case C_CLOSE:
        closing(w);
        return;                                 /* (the window has gone: nothing of it touched again) */
    case C_EJECT:                               /* (U7) the drive shown put away */
        eject_drive(v);
        return;                                 /* (its window may have gone with the drive) */
    case C_CUT:
    case C_COPY:
        clip.n = chosen_paths(v, clip.paths, 64);
        clip.cut = id == C_CUT;
        snprintf(t, sizeof t, "%d %s", clip.n, clip.cut ? "cut" : "copied");
        gui_set_text(v->status, t);
        break;
    case C_PASTE:
        paste(v);
        break;
    case C_ALL:
        for (i = 0; i < v->n; i++)
            if (!row_chosen(v, i)) {
                struct gui_ev e;
                memset(&e, 0, sizeof e);
                e.type = GUI_EV_KEY;
                e.mods = GLOS_MOD_CTRL;
                e.ch = 1;
                v->list->cls->event(v->list, &e);
                break;
            }
        status_text(v);
        break;
    case C_BIG:
    case C_SMALL:
    case C_THUMBS:
    case C_DETAILS:
        set_view(v, id == C_BIG ? GUI_VIEW_ICONS : id == C_SMALL ? GUI_VIEW_SMALL : id == C_THUMBS ? GUI_VIEW_THUMBS
                    : GUI_VIEW_DETAIL);
        if (v->view == GUI_VIEW_THUMBS)
            thumbs_fit(v);                      /* (their places made; the pictures follow) */
        else
            thumbs_drop(v);
        say("view", v->view == GUI_VIEW_ICONS ? "large" : v->view == GUI_VIEW_SMALL ? "small"
                    : v->view == GUI_VIEW_THUMBS ? "thumbnails" : "details");
        break;
    case C_REFRESH:
        fill(v);
        tree_refresh(v);
        break;
    case C_UP:
        if (strlen(v->dir) > 3) {
            snprintf(to, sizeof to, "%s", v->dir);
            gui_path_up(to);
            if (v->browser)
                go(v, to);
            else
                folder_open(to);
        }
        break;
    case C_BROWSER:
        browser_open(v->dir);
        break;
    case C_BACK:
    case C_FORWARD:
        if (id == C_BACK ? v->at > 0 : v->at + 1 < v->nhist) {
            v->at += id == C_BACK ? -1 : 1;
            v->moving = 1;
            go(v, v->hist[v->at]);
            v->moving = 0;
            say(id == C_BACK ? "back" : "forward", v->dir);
        }
        break;
    case C_PROPS:
        properties(v);
        break;
    case C_FIND:
        find_files(v);
        break;
    case C_CONNECT:                             /* another computer's folders: whose, and where; or a saved
                                                   session's name, which stands for its computer */
        if (connect_ask(w, t, (int)sizeof t - 8)) {
            if (site_session(t, to, sizeof to) != 0)
                snprintf(to, sizeof to, "sftp://%s", t);
            say("connect", to);
            if (v->browser)
                go(v, to);
            else
                browser_open(to);
        }
        break;
    case C_ADDRESS:                             /* the keyboard's way to the address bar */
        if (v->address) {                       /* (its text chosen, as its own Ctrl+A does: what is typed takes
                                                   its place; gui_editor_command is the editor's alone) */
            struct gui_ev e;
            memset(&e, 0, sizeof e);
            e.type = GUI_EV_KEY;
            e.key = 0x1E;
            e.ch = 1;
            e.mods = GLOS_MOD_CTRL;
            gui_focus(v->address);
            v->address->cls->event(v->address, &e);
        }
        return;
    }
    if (v->list)
        gui_focus(v->list);
}

/* A file on another computer opened: fetched into ARCTEMP (as an archive's file is unpacked there) under a name
   DOS can have, on a worker's thread, and that opened. */
struct sfetch {
    char url[260], local[260];
    int r;
};

static void sfetch_work(struct gui_task *t, void *arg)
{
    struct sfetch *f = arg;
    (void)t;
    f->r = site_get(f->url, f->local, NULL, NULL);
}

static void sfetch_done(struct gui_window *owner, void *arg, int cancelled)
{
    struct sfetch *f = arg;
    char t[300];
    if (f->r == REMOTE_OK && !cancelled) {
        say("site fetched", gui_path_name(f->local));
        files_open(f->local);
    } else {
        gui_unlink(f->local);
        snprintf(t, sizeof t, GUI_T("The file couldn't be fetched: %s."), GUI_T(remote_error(f->r)));
        gui_message(owner, GUI_T("Files"), t, GUI_MB_OK);
    }
    free(f);
}

static void site_open(struct view *v, const char *url)
{
    struct sfetch *f = calloc(1, sizeof *f);
    char dir[260], dos[16];
    const char *name = site_last(url);
    if (!f)
        return;
    arc_temp(dir, sizeof dir);
    gui_mkdir(dir);
    arc_dos_part(name, (unsigned)strlen(name), 0, dos);
    gui_path_join(f->local, sizeof f->local, dir, dos);
    snprintf(f->url, sizeof f->url, "%s", url);
    if (!gui_task_start(v->win, GUI_T("Fetching"), sfetch_work, f, sfetch_done, GUI_TASK_DIALOG))
        free(f);
}

static void list_on(struct gui_widget *w, int what)
{
    struct view *v = view_of(w->win);
    int r;
    char p[260];
    if (!v)
        return;
    if (what == GUI_ON_SELECT) {
        status_text(v);
        return;
    }
    if (what == GUI_ON_SORT) {                  /* (G4) a head pressed: the rows sorted by its column */
        gui_vlist_sort(w, &v->sort_col, &v->sort_down);
        rows_sort(v);
        gui_vlist_changed(w);
        return;
    }
    if (what == GUI_ON_CHANGE) {                /* (G4) a name, a date or an attribute changed in place: listed again
                                                   (the row kept by its id), what the disk has now shown */
        if (v->site) {
            site_go(v, v->dir);
        } else {
            fill(v);
            tree_refresh(v);                    /* (a folder renamed: in the tree too) */
        }
        return;
    }
    if (what != GUI_ON_ACTIVATE || (r = cur_row(v)) < 0)
        return;
    if (v->site) {                              /* on another computer: its folders gone into, its files fetched */
        if (row_path(v, r, p, sizeof p) != 0)
            return;
        if (v->ents[v->ord[r]].dir)
            go(v, p);
        else
            site_open(v, p);
        return;
    }
    if (v->arc) {                               /* in an archive: its folders gone into, its files opened unpacked */
        if (!v->ents[v->ord[r]].dir)
            arc_open_row(v, r);
        else if (row_path(v, r, p, sizeof p) == 0)
            go(v, p);
        return;
    }
    gui_path_join(p, sizeof p, v->dir, v->ents[v->ord[r]].name);
    if (v->browser && (v->ents[v->ord[r]].dir || arc_name_is(p)))
        go(v, p);                               /* (an archive is gone into as a folder is) */
    else
        files_open(p);
}

/* (G4) F2 is Rename's in any view and whatever cell was pressed last: the name edited (the grid's own F2 would edit
   the column pressed last). */
static int list_keys(struct gui_widget *w, struct gui_ev *e)
{
    if (e->type == GUI_EV_KEY && e->key == GUI_K_F1 + 1
        && !(e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT | GLOS_MOD_SHIFT))) {
        command(w->win, C_RENAME);
        return 1;
    }
    return 0;
}

static void closing(struct gui_window *w)
{
    struct view *v = view_of(w), **p;
    int x, y;
    if (v && v->arc)
        arc_leave(v);
    if (v)
        site_leave(v);
    if (v && !v->browser && gui_origin(w, &x, &y) == 0) {      /* (where it was: for the next time) */
        int i;
        for (i = 0; i < places.n && strcmp(places.path[i], v->dir); i++)
            ;
        if (i == places.n && places.n < 64)
            places.n++;
        if (i < 64) {
            snprintf(places.path[i], sizeof places.path[i], "%s", v->dir);
            places.x[i] = x - 1, places.y[i] = y - 20, places.w[i] = w->w, places.h[i] = w->h;
            places.view[i] = v->view;
        }
        folders_save();
    }
    if (v && v->browser) {                      /* (its view and its columns: the next browser's) */
        bview.set = 1, bview.view = v->view;
        gui_vlist_columns(v->list, bview.order, bview.widths);
        folders_save();
    }
    if (v) {
        list_stop(v);
        thumbs_drop(v);
    }
    for (p = &views; *p; p = &(*p)->next)
        if (*p == v) {
            *p = v->next;
            break;
        }
    if (v) {
        if (v->watch)
            glos_close(v->watch);
        if (v->context) {
            gui_context(v->list, NULL);
            gui_menu_free(v->context);
        }
        if (v->tree_menu) {
            gui_context(v->tree, NULL);
            gui_menu_free(v->tree_menu);
        }
        free(v->ents);
        free(v->ids);
        free(v->ord);
        free(v->kept);
        free(v);
    }
    gui_close_later(w);                         /* (its own event may be what closes it) */
}

static struct gui_menu *menus_cols;     /* (the last menus' View > Columns) */

static struct gui_menu *menus(struct gui_window *w, int browser)
{
    struct gui_menubar *bar = gui_menubar(w);
    struct gui_menu *m = gui_menu(bar, GUI_T("&File"));
    gui_menu_item(m, GUI_T("&Open"), C_OPEN, NULL);
    gui_menu_item(m, GUI_T("Open &With..."), C_OPENWITH, NULL);
    gui_menu_item(m, GUI_T("&New Folder"), C_NEWDIR, GUI_T("Ctrl+Shift+N"));
    gui_menu_item(m, GUI_T("&Rename"), C_RENAME, GUI_T("F2"));
    gui_menu_item(m, GUI_T("&Delete"), C_DELETE, GUI_T("Del"));
    gui_menu_item(m, GUI_T("Delete for &Good"), C_DELETE_NOW, GUI_T("Shift+Del"));
    gui_menu_item(m, GUI_T("&Extract Here"), C_EXTRACT, NULL);
    gui_menu_item(m, GUI_T("E&xtract To..."), C_EXTRACT_TO, NULL);
    gui_menu_item(m, GUI_T("Add to &ZIP"), C_ZIP, NULL);
    gui_menu_item(m, GUI_T("P&roperties"), C_PROPS, GUI_T("Alt+Enter"));
    gui_menu_sep(m);
    gui_menu_command(m, C_EJECT);               /* (U7: Eject, or Unmount, of the drive shown; greyed for another) */
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("&Close"), C_CLOSE, GUI_T("Ctrl+W"));
    m = gui_menu(bar, GUI_T("&Edit"));
    gui_menu_item(m, GUI_T("Cu&t"), C_CUT, GUI_T("Ctrl+X"));
    gui_menu_item(m, GUI_T("&Copy"), C_COPY, GUI_T("Ctrl+C"));
    gui_menu_item(m, GUI_T("&Paste"), C_PASTE, GUI_T("Ctrl+V"));
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("Select &All"), C_ALL, GUI_T("Ctrl+A"));
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("&Find..."), C_FIND, GUI_T("Ctrl+F"));
    m = gui_menu(bar, GUI_T("&View"));
    gui_menu_item(m, GUI_T("&Large icons"), C_BIG, NULL);
    gui_menu_item(m, GUI_T("&Small icons"), C_SMALL, NULL);
    gui_menu_item(m, GUI_T("&Thumbnails"), C_THUMBS, NULL);
    gui_menu_item(m, GUI_T("&Details"), C_DETAILS, NULL);
    {                                           /* (G4) the details' columns shown */
        struct gui_menu *c = menus_cols = gui_menu_sub(m, GUI_T("&Columns"));
        gui_menu_item(c, GUI_T("&Size"), C_COL_SIZE, NULL);
        gui_menu_item(c, GUI_T("&Type"), C_COL_TYPE, NULL);
        gui_menu_item(c, GUI_T("&Modified"), C_COL_DATE, NULL);
        gui_menu_item(c, GUI_T("&Attributes"), C_COL_ATTR, NULL);
    }
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("&Refresh"), C_REFRESH, GUI_T("F5"));
    {
        struct gui_menu *view = m;
        m = gui_menu(bar, GUI_T("&Go"));
        if (browser) {
            gui_menu_item(m, GUI_T("&Back"), C_BACK, GUI_T("Alt+Left"));
            gui_menu_item(m, GUI_T("&Forward"), C_FORWARD, GUI_T("Alt+Right"));
            gui_menu_item(m, GUI_T("&Address bar"), C_ADDRESS, GUI_T("Ctrl+L"));
        }
        gui_menu_item(m, GUI_T("&Up a folder"), C_UP, GUI_T("Backspace"));
        gui_menu_item(m, GUI_T("&Recycle Folder"), C_RECYCLE, NULL);
        gui_menu_item(m, GUI_T("&Connect to a Computer..."), C_CONNECT, NULL);
        if (!browser)
            gui_menu_item(m, GUI_T("&Browser"), C_BROWSER, NULL);
        help_about.size = sizeof help_about;    /* (Help: the toolkit's menu and About box; parity plan S7) */
        help_about.name = GUI_T("Files");
        help_about.description = GUI_T("GLOS's desktop and its folders: files copied, moved, renamed and found; "
                                       "archives and disk images opened; folders on other computers over SFTP.");
        help_about.copyright = GUI_T(GLOS_ABOUT_COPYRIGHT);
        help_about.licence = GUI_T(GLOS_ABOUT_LICENCE);
        help_about.credits = help_credits;
        help_about.icon = gui_icon("app-files", 1);     /* (a folder's window has the folder's picture) */
        gui_help_menu(bar, &help_about);
        return view;
    }
}

/* ---- properties (phase E): what the chosen file or folder is: its name, where it is, its kind, its size, when
   it was last written, its attributes; with nothing chosen, the folder shown, and its drive's room.

   What a folder holds is counted on a worker's thread while the dialog is up (the whole of a drive may be asked
   for): the line says how far the count has got, twice a second or so, and then the whole. Closing the dialog
   ends the count. (Without threads it is counted first, to a limit, as it was.) */

#define COUNT_MAX 5000

static void count(const char *dir, unsigned long *files, unsigned long long *bytes, int depth)
{
    struct gui_dirent *e = NULL;
    int n = gui_dir_read(dir, &e), i;
    char p[260];
    for (i = 0; i < n; i++) {
        if (recycle_is(dir, e[i].name))
            continue;
        if (!e[i].dir) {
            (*files)++;
            *bytes += e[i].size;
        } else if (depth < 8 && *files < COUNT_MAX) {
            gui_path_join(p, sizeof p, dir, e[i].name);
            count(p, files, bytes, depth + 1);
        }
    }
    if (n >= 0)
        free(e);
}

static struct {                         /* the dialog that is up: its "Holds" line, and the count for it */
    struct gui_widget *label;           /* (NULL: none is up) */
    struct gui_task *task;
    int gen;                            /* which dialog: a count's word for an older one is nobody's */
} pshow;

struct pcount {                         /* a count at work */
    char dir[260];
    int gen;
    unsigned long files, told;          /* told: files when the dialog was last told */
    unsigned long long bytes;
    unsigned at;                        /* ... and when */
};

struct pnote {                          /* its word to the window's thread */
    int gen, done;
    unsigned long files, kb;
};

static void pcount_said(void *data)
{
    struct pnote *n = data;
    if (pshow.label && n->gen == pshow.gen) {
        char t[100];
        snprintf(t, sizeof t, n->done ? GUI_T("%lu files, %lu KB") : GUI_T("%lu files, %lu KB so far"), n->files, n->kb);
        gui_set_text(pshow.label, t);
        if (n->done) {
            snprintf(t, sizeof t, "%lu files %lu KB", n->files, n->kb);
            say("counted", t);
        }
    }
    free(n);
}

static void pcount_tell(struct gui_task *t, struct pcount *c, int done)
{
    struct pnote *n = malloc(sizeof *n);
    if (!n)
        return;
    n->gen = c->gen, n->done = done, n->files = c->files, n->kb = (unsigned long)((c->bytes + 1023) / 1024);
    c->told = c->files, c->at = glos_ticks();
    gui_task_post(t, pcount_said, n);
}

static void pcount_walk(struct gui_task *t, struct pcount *c, const char *dir, int depth)
{
    struct gui_dirent *e = NULL;
    int n = gui_dir_read(dir, &e), i;
    char p[260];
    for (i = 0; i < n && !gui_task_cancelled(t); i++) {
        if (recycle_is(dir, e[i].name))
            continue;
        if (!e[i].dir) {
            c->files++;
            c->bytes += e[i].size;
        } else if (depth < 24) {
            gui_path_join(p, sizeof p, dir, e[i].name);
            pcount_walk(t, c, p, depth + 1);
        }
        if (c->files - c->told >= 64 && glos_ticks() - c->at >= 400)
            pcount_tell(t, c, 0);
    }
    if (n >= 0)
        free(e);
}

static void pcount_work(struct gui_task *t, void *arg)
{
    struct pcount *c = arg;
    c->at = glos_ticks();
    pcount_walk(t, c, c->dir, 0);
    if (!gui_task_cancelled(t))
        pcount_tell(t, c, 1);
}

static void pcount_done(struct gui_window *owner, void *arg, int cancelled)
{
    struct pcount *c = arg;
    (void)owner, (void)cancelled;
    if (c->gen == pshow.gen)
        pshow.task = NULL;                      /* (the toolkit frees it after this) */
    free(c);
}

/* The dialog's "Holds" line for the folder at path, its count begun. */
static void props_holds(struct gui_widget *form, const char *path)
{
    struct pcount *c = calloc(1, sizeof *c);
    char t[100];
    pshow.gen++;
    pshow.label = gui_label(gui_row(form, GUI_T("Holds:"), NULL), GUI_T("Counting..."));
    gui_size(pshow.label, 190, 0);              /* (room for what it will say) */
    if (c) {
        snprintf(c->dir, sizeof c->dir, "%s", path);
        c->gen = pshow.gen;
        if ((pshow.task = gui_task_start(NULL, NULL, pcount_work, c, pcount_done, 0)) != NULL)
            return;
        free(c);
    }
    {                                           /* (no threads: counted here, to a limit) */
        unsigned long files = 0;
        unsigned long long bytes = 0;
        count(path, &files, &bytes, 0);
        snprintf(t, sizeof t, files >= COUNT_MAX ? GUI_T("%lu files or more, %lu KB or more") : GUI_T("%lu files, %lu KB"), files,
                 (unsigned long)((bytes + 1023) / 1024));
        gui_set_text(pshow.label, t);
    }
}

static void props_closed(void)          /* the dialog has gone: its count ends, and has nobody to tell */
{
    pshow.label = NULL;
    if (pshow.task)
        gui_task_cancel(pshow.task);
    pshow.task = NULL;
    pshow.gen++;
}

static void props_ok(struct gui_widget *b, int what)
{
    (void)what;
    gui_end_modal(b->win, 1);
}

static void props_row(struct gui_widget *form, const char *label, const char *text)
{
    gui_label(gui_row(form, label, NULL), text);
}

static void properties(struct view *v)
{
    struct gui_window *d;
    struct gui_widget *box, *form, *row;
    struct gui_dirent ent;
    char path[260], t[160], name[128];
    int r = cur_row(v), item = r >= 0;
    memset(&ent, 0, sizeof ent);
    if (v->arc) {                               /* a thing of an archive, or the archive's folder shown */
        const struct arc_entry *e = NULL;
        unsigned long files = 0, kb = 0;
        unsigned i;
        size_t n;
        if (item) {
            ent = v->ents[v->ord[r]];
            snprintf(path, sizeof path, "%s%s%s", v->arc_in, v->arc_in[0] ? "/" : "", v->arc_row[v->ord[r]]);
        } else {
            snprintf(path, sizeof path, "%s", v->arc_in);
            ent.dir = 1;
            snprintf(ent.text, sizeof ent.text, "%s", gui_path_name(v->dir));
        }
        if (!ent.dir && (r = arc_find(v->arc, path)) >= 0)
            e = arc_at(v->arc, (unsigned)r);
        d = gui_window(GUI_T("Properties"), 300, 0, GUI_W_DIALOG);
        d->owner = v->win;
        box = gui_vbox(d->root, 6, 8);
        form = gui_form(box);
        props_row(form, GUI_T("Name:"), ent.text);
        props_row(form, GUI_T("Where:"), item ? v->dir : v->arc_file);
        snprintf(t, sizeof t, ent.dir ? GUI_T("Folder in a %s archive") : GUI_T("File in a %s archive"), arc_kind(v->arc));
        props_row(form, GUI_T("Kind:"), t);
        if (ent.dir) {
            n = strlen(path);
            for (i = 0; i < arc_count(v->arc); i++) {
                const struct arc_entry *x = arc_at(v->arc, i);
                if (!x->dir && (!n || (!strncmp(x->name, path, n) && x->name[n] == '/')))
                    files++, kb += (x->size + 1023) >> 10;
            }
            snprintf(t, sizeof t, GUI_T("%lu files, %lu KB"), files, kb);
            props_row(form, GUI_T("Holds:"), t);
        } else if (e) {
            snprintf(t, sizeof t, GUI_T("%lu bytes"), e->size);
            props_row(form, GUI_T("Size:"), t);
            if (e->packed != e->size) {         /* (a TAR's file, or one of a 7z's solid block: no size of its own) */
                snprintf(t, sizeof t, GUI_T("%lu bytes"), e->packed);
                props_row(form, GUI_T("Packed:"), t);
            }
            if (e->how != ARC_OK)
                props_row(form, GUI_T("Note:"), GUI_T(arc_error(e->how)));
        }
        if (item && ent.date) {
            snprintf(t, sizeof t, "%04u-%02u-%02u %02u:%02u", (ent.date >> 9) + 1980, (ent.date >> 5) & 15, ent.date & 31,
                     ent.time >> 11, (ent.time >> 5) & 63);
            props_row(form, GUI_T("Modified:"), t);
        }
        row = gui_hbox(box, 6, 0);
        gui_space(row, 0, 0);
        gui_button(row, GUI_T("OK"), props_ok, 1)->flags |= GUI_DEFAULT | GUI_CANCEL;
        say("properties", path);
        gui_modal(d);                           /* (which closes it) */
        return;
    }
    if (item) {
        ent = v->ents[v->ord[r]];
        gui_path_join(path, sizeof path, v->dir, ent.name);
    } else {
        snprintf(path, sizeof path, "%s", v->dir);
        ent.dir = 1;
        snprintf(ent.text, sizeof ent.text, "%s", strlen(path) > 3 ? gui_dos_text(gui_path_name(path), name, sizeof name) : path);
    }
    d = gui_window(GUI_T("Properties"), 300, 0, GUI_W_DIALOG);
    d->owner = v->win;
    box = gui_vbox(d->root, 6, 8);
    form = gui_form(box);
    props_row(form, GUI_T("Name:"), ent.text);
    props_row(form, GUI_T("Where:"), item ? v->dir : path);
    if (ent.dir) {
        props_row(form, GUI_T("Kind:"), GUI_T("Folder"));
        props_holds(form, path);
    } else {
        char kind[24];                          /* (G4: the details' Type column's name for it) */
        props_row(form, GUI_T("Kind:"), type_name(&ent, kind, sizeof kind));
        snprintf(t, sizeof t, GUI_T("%lu bytes"), ent.size);
        props_row(form, GUI_T("Size:"), t);
    }
    if (item) {
        snprintf(t, sizeof t, "%04u-%02u-%02u %02u:%02u", (ent.date >> 9) + 1980, (ent.date >> 5) & 15, ent.date & 31,
                 ent.time >> 11, (ent.time >> 5) & 63);
        props_row(form, GUI_T("Modified:"), t);
        snprintf(t, sizeof t, "%s%s%s%s", ent.attr & 1 ? GUI_T("Read-only ") : "", ent.attr & 2 ? GUI_T("Hidden ") : "",
                 ent.attr & 4 ? GUI_T("System ") : "", ent.attr & 0x20 ? GUI_T("Archive") : "");
        props_row(form, GUI_T("Attributes:"), t[0] ? t : GUI_T("None"));
    } else {                                    /* the folder shown: its drive's room */
        struct glos_fs_drive dr;
        unsigned n = 0;
        memset(&dr, 0, sizeof dr);
        if (glos_fs_drives((unsigned)path[0], &dr, 1, &n) == 0 && n && dr.total_kb && (dr.flags & GLOS_DRIVE_DETAILS)) {
            snprintf(t, sizeof t, GUI_T("%u MB free of %u MB"), dr.free_kb / 1024, dr.total_kb / 1024);
            props_row(form, GUI_T("Drive:"), t);
        }
    }
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), props_ok, 1)->flags |= GUI_DEFAULT | GUI_CANCEL;
    say("properties", path);
    gui_modal(d);                               /* (which closes it) */
    props_closed();
}

/* ---- Open With (phase E): the chosen file opened by a program of the user's choosing, this once or, with the
   box ticked, whenever a file of its kind is opened ([open] .EXT = PROGRAM in GLOS.CFG, which is what Files goes
   by: files.c). The list has GLOS's own programs that take a file, the one [open] names now if it is another,
   and whatever Other finds (any program on the discs). */

static struct {
    struct gui_window *win;
    struct gui_widget *list, *always;
    char prog[8][260];                  /* each row's program: a name beside FILES.EXE, or a path */
    int n, go, keep;                    /* go: the row chosen; keep: the box was ticked */
} ow;

static void ow_add(const char *title, const char *prog, int kind)
{
    const char *cells[1] = { title };
    int i;
    for (i = 0; i < ow.n; i++)
        if (!strcasecmp(ow.prog[i], prog)) {    /* (there already: it is chosen) */
            gui_list_set(ow.list, i);
            return;
        }
    if (ow.n == 8)
        return;
    snprintf(ow.prog[ow.n], sizeof ow.prog[0], "%s", prog);
    gui_list_set(ow.list, gui_list_add(ow.list, cells, icon(kind, 0), NULL));
    ow.n++;
}

static void ow_button(struct gui_widget *b, int what)
{
    static const char *const filters[] = { GUI_N("Programs|*.EXE;*.COM;*.BAT"), NULL };
    (void)what;
    if (b->id == 1) {
        ow.go = gui_list_get(ow.list);
        ow.keep = ow.always && gui_checked(ow.always);  /* (read while the dialog is there: gui_modal closes it) */
        if (ow.go >= 0)
            gui_end_modal(ow.win, 1);
    } else if (b->id == 2) {
        gui_end_modal(ow.win, 0);
    } else if (b->id == 3) {                    /* Other: a program found on the discs */
        struct gui_file_opts o;
        char p[260];
        memset(&o, 0, sizeof o);
        o.filters = filters;
        snprintf(p, sizeof p, "%s", files_home);
        if (gui_file_dialog_ex(ow.win, GUI_T("Choose a Program"), 0, p, sizeof p, &o)) {
            char name[128];
            ow_add(gui_dos_text(gui_path_name(p), name, sizeof name), p, IC_PROGRAM);
        }
    }
}

static void ow_list_on(struct gui_widget *w, int what)
{
    if (what == GUI_ON_ACTIVATE && (ow.go = gui_list_get(w)) >= 0) {
        ow.keep = ow.always && gui_checked(ow.always);
        gui_end_modal(ow.win, 1);
    }
}

static void open_with(struct view *v, const char *path)
{
    static const struct { const char *title, *exe; int kind; } own[] = {
        { GUI_N("Notepad"), "NOTEPAD.EXE", IC_NOTEPAD }, { GUI_N("Images"), "IMAGES.EXE", IC_IMAGES },
        { GUI_N("Paint"), "PAINT.EXE", IC_PAINT }, { GUI_N("Player"), "PLAYER.EXE", IC_SOUND } };
    struct gui_widget *box, *row;
    char t[300], name[128], ext[8] = ".", now[120], cmd[600], dir[260];
    const char *d = strrchr(gui_path_name(path), '.');
    int set = 0, r;
    size_t i;
    ow.win = gui_window(GUI_T("Open With"), 300, 0, GUI_W_DIALOG);
    ow.win->owner = v->win;
    box = gui_vbox(ow.win->root, 6, 8);
    snprintf(t, sizeof t, GUI_T("Open %s with:"), gui_dos_text(gui_path_name(path), name, sizeof name));
    gui_label(box, t);
    ow.list = gui_list(box, 1, NULL, NULL);
    gui_size(ow.list, 280, 110);
    gui_on(ow.list, ow_list_on, 0);
    ow.n = 0;
    for (i = 0; i < sizeof own / sizeof own[0]; i++)
        ow_add(GUI_T(own[i].title), own[i].exe, own[i].kind);
    gui_list_set(ow.list, 0);
    now[0] = 0;
    if (d && d[1] && strlen(d) <= 4) {          /* (the kind's own program, if [open] names one: chosen) */
        snprintf(ext + 1, sizeof ext - 1, "%s", d + 1);
        if (glos_setting_get("open", ext, now, sizeof now, &set) == 0 && set && now[0])
            ow_add(gui_path_name(now), now, IC_PROGRAM);
    }
    if (ext[1]) {
        snprintf(t, sizeof t, GUI_T("&Always open %s files with it"), ext);
        ow.always = gui_check(box, t, 0);
    } else {
        ow.always = NULL;                       /* (a name without a kind: this once only) */
    }
    row = gui_hbox(box, 6, 0);
    gui_button(row, GUI_T("O&ther..."), ow_button, 3);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), ow_button, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), ow_button, 2)->flags |= GUI_CANCEL;
    gui_focus(ow.list);
    ow.go = -1, ow.keep = 0;
    r = gui_modal(ow.win);                      /* (which closes it) */
    ow.win = NULL;
    if (r != 1 || ow.go < 0 || ow.go >= ow.n)
        return;
    snprintf(dir, sizeof dir, "%s", path);
    gui_path_up(dir);
    if (strchr(ow.prog[ow.go], '\\') || strchr(ow.prog[ow.go], ':'))
        snprintf(cmd, sizeof cmd, "%s %s", ow.prog[ow.go], path);
    else
        snprintf(cmd, sizeof cmd, "%s\\%s %s", files_home, ow.prog[ow.go], path);
    snprintf(t, sizeof t, "%s %s", ow.prog[ow.go], path);
    say("open-with", t);
    files_run(cmd, dir);
    if (ow.keep) {
        char why[120] = "";
        if (glos_setting_set("open", ext, ow.prog[ow.go], NULL, why, sizeof why) != 0) {
            gui_message(v->win, GUI_T("Open With"), why[0] ? why : GUI_T("The setting couldn't be written."), GUI_MB_OK);
        } else {
            snprintf(t, sizeof t, "%s %s", ext, ow.prog[ow.go]);
            say("always", t);
        }
    }
}

/* ---- search (phase E): files and folders by name, under the folder shown: a name with DOS's wildcards (* and
   ?), or a piece of a name; and, if text is given too, only the files that have that text in them (letters' case
   apart). The folders are gone through on a worker's thread: what is found is listed as it comes, with its
   folder, and a line says where the search has got to; Find again begins another, and closing the window ends
   it. Go To shows one in its folder. */

#define FOUND_MAX 2000

static struct {
    struct gui_window *win;
    struct gui_widget *what, *text, *list, *note;
    char (*dir)[200], (*name)[64];      /* what was found, in the list's order */
    int n, room, go;
    struct gui_task *task;              /* the search at work (NULL: none) */
    int gen;                            /* which search: an older one's word is nobody's */
} fnd;

struct fsearch {                        /* a search at work */
    int gen;
    char top[260], pattern[80], text[80];       /* text: DOS's bytes, in capitals ("": names alone) */
    int ntext, found, more;             /* more: it stopped at FOUND_MAX */
    unsigned long seen;
    unsigned at;                        /* when the window was last told where it is */
    unsigned char *buf;                 /* a file's bytes, a piece at a time */
};

struct fnote {                          /* its word to the window's thread */
    int gen, kind;                      /* kind: 0 one found (dir, name); 1 where it is (dir); 2 its end */
    int found, more;
    char dir[200], name[64];
};

/* A name against a pattern of * and ?, letters' case apart. */
static int wild(const char *p, const char *s)
{
    for (; *p; p++, s++) {
        if (*p == '*') {
            while (p[1] == '*')
                p++;
            if (!p[1])
                return 1;
            for (; *s; s++)
                if (wild(p + 1, s))
                    return 1;
            return 0;
        }
        if (!*s || (*p != '?' && toupper((unsigned char)*p) != toupper((unsigned char)*s)))
            return 0;
    }
    return !*s;
}

static void find_said(void *data)       /* (the window's thread) */
{
    struct fnote *n = data;
    char t[300];
    if (fnd.win && n->gen == fnd.gen) {
        if (n->kind == 0 && fnd.n < fnd.room) {
            const char *cells[2] = { n->name, n->dir };
            snprintf(fnd.dir[fnd.n], sizeof fnd.dir[0], "%s", n->dir);
            snprintf(fnd.name[fnd.n], sizeof fnd.name[0], "%s", n->name);
            gui_list_add(fnd.list, cells, NULL, (void *)(size_t)fnd.n);
            fnd.n++;
        } else if (n->kind == 1) {
            snprintf(t, sizeof t, GUI_T("%d found so far. Looking in %s"), n->found, n->dir);
            gui_set_text(fnd.note, t);
        } else if (n->kind == 2) {
            snprintf(t, sizeof t, n->more ? GUI_T("%d found, and there may be more.") : GUI_T("%d found."), fnd.n);
            gui_set_text(fnd.note, t);
            if (fnd.n && gui_list_get(fnd.list) < 0) {
                gui_list_set(fnd.list, 0);
                if (fnd.win->focus == fnd.what || fnd.win->focus == fnd.text)
                    gui_focus(fnd.list);
            }
            snprintf(t, sizeof t, "%d %s%s%s", fnd.n, gui_get_text(fnd.what)[0] ? gui_get_text(fnd.what) : "*",
                     gui_get_text(fnd.text)[0] ? " containing " : "", gui_get_text(fnd.text));
            say("found", t);
        }
    }
    free(n);
}

static void find_tell(struct gui_task *t, struct fsearch *q, int kind, const char *dir, const char *name)
{
    struct fnote *n = calloc(1, sizeof *n);
    if (!n)
        return;
    n->gen = q->gen, n->kind = kind, n->found = q->found, n->more = q->more;
    snprintf(n->dir, sizeof n->dir, "%s", dir ? dir : "");
    snprintf(n->name, sizeof n->name, "%s", name ? name : "");
    q->at = glos_ticks();
    gui_task_post(t, find_said, n);
}

/* Whether the file has the text in it: read a piece at a time, each piece begun with the end of the one before
   (the text may lie across two). Letters' case apart (ASCII's: the text is in capitals already). */
#define FIND_PIECE 16384
static int find_inside(struct gui_task *t, struct fsearch *q, const char *path)
{
    FILE *f = gui_fopen(path, "rb");
    size_t have = 0, got, i;
    int hit = 0;
    if (!f)
        return 0;
    while (!hit && !gui_task_cancelled(t) && (got = fread(q->buf + have, 1, FIND_PIECE, f)) > 0) {
        size_t n = have + got;
        for (i = have; i < n; i++)
            if (q->buf[i] >= 'a' && q->buf[i] <= 'z')
                q->buf[i] -= 32;
        for (i = 0; !hit && i + (size_t)q->ntext <= n; i++)
            hit = q->buf[i] == (unsigned char)q->text[0] && !memcmp(q->buf + i, q->text, (size_t)q->ntext);
        have = n < (size_t)q->ntext - 1 ? n : (size_t)q->ntext - 1;
        memmove(q->buf, q->buf + n - have, have);
    }
    fclose(f);
    return hit;
}

static void find_in(struct gui_task *t, struct fsearch *q, const char *dir, int depth)
{
    struct gui_dirent *e = NULL;
    int n = gui_dir_read(dir, &e), i;
    char p[260];
    for (i = 0; i < n && !q->more && !gui_task_cancelled(t); i++) {
        if (recycle_is(dir, e[i].name))
            continue;
        q->seen++;
        if (wild(q->pattern, e[i].name) && (!q->ntext || !e[i].dir)) {
            gui_path_join(p, sizeof p, dir, e[i].name);
            if (!q->ntext || find_inside(t, q, p)) {
                if (q->found == FOUND_MAX) {
                    q->more = 1;
                    break;
                }
                q->found++;
                find_tell(t, q, 0, dir, e[i].name);
            }
        }
        if (e[i].dir && depth < 24) {
            gui_path_join(p, sizeof p, dir, e[i].name);
            find_in(t, q, p, depth + 1);
        }
        if (glos_ticks() - q->at >= 500)
            find_tell(t, q, 1, dir, NULL);
    }
    if (n >= 0)
        free(e);
}

static void find_work(struct gui_task *t, void *arg)
{
    struct fsearch *q = arg;
    q->at = glos_ticks();
    if (!q->ntext || (q->buf = malloc(FIND_PIECE + sizeof q->text)) != NULL)
        find_in(t, q, q->top, 0);
    free(q->buf);
    if (!gui_task_cancelled(t))
        find_tell(t, q, 2, NULL, NULL);
}

static void find_done(struct gui_window *owner, void *arg, int cancelled)
{
    struct fsearch *q = arg;
    (void)owner, (void)cancelled;
    if (q->gen == fnd.gen)
        fnd.task = NULL;                        /* (the toolkit frees it after this) */
    free(q);
}

static void find_stop(void)             /* the search at work, if any, ends, and has nobody to tell */
{
    if (fnd.task)
        gui_task_cancel(fnd.task);
    fnd.task = NULL;
    fnd.gen++;
}

static void find_start(struct view *v)
{
    struct fsearch *q;
    char t[100], dos[80];
    const char *named = gui_get_text(fnd.what), *text = gui_get_text(fnd.text);
    int i;
    if (!named[0] && !text[0])
        return;
    find_stop();
    if (!(q = calloc(1, sizeof *q)))
        return;
    q->gen = fnd.gen;
    snprintf(q->top, sizeof q->top, "%s", v->dir);
    snprintf(q->pattern, sizeof q->pattern, "%s", named[0] ? named : "*");
    if (!strpbrk(q->pattern, "*?")) {           /* (a piece of a name: anywhere in it) */
        snprintf(t, sizeof t, "*%s*", q->pattern);
        snprintf(q->pattern, sizeof q->pattern, "%s", t);
    }
    if (text[0]) {                              /* (as the files have it: DOS's bytes) */
        if (gui_text_dos(text, dos, sizeof dos) != 0)
            snprintf(dos, sizeof dos, "%s", text);
        snprintf(q->text, sizeof q->text, "%s", dos);
        for (i = 0; q->text[i]; i++)
            if (q->text[i] >= 'a' && q->text[i] <= 'z')
                q->text[i] = (char)(q->text[i] - 32);
        q->ntext = i;
    }
    gui_list_clear(fnd.list);
    fnd.n = 0;
    gui_set_text(fnd.note, GUI_T("Looking..."));
    if (!(fnd.task = gui_task_start(NULL, NULL, find_work, q, find_done, 0))) {        /* (no threads: here) */
        gui_message(fnd.win, GUI_T("Find Files"), GUI_T("There is no memory to search with."), GUI_MB_OK);
        free(q);
    }
}

static void find_button(struct gui_widget *b, int what)
{
    struct view *v = b->win->owner ? view_of(b->win->owner) : NULL;
    (void)what;
    if (b->id == 10 && v) {                     /* Find: under the folder shown */
        find_start(v);
    } else if (b->id == 11) {                   /* Go To: the chosen one, in its folder */
        int r = gui_list_get(fnd.list);
        fnd.go = r >= 0 ? (int)(size_t)gui_list_user(fnd.list, r) : -1;
        if (fnd.go >= 0 && fnd.go < fnd.n)
            gui_end_modal(fnd.win, 1);
    } else if (b->id == 12) {
        gui_end_modal(fnd.win, 0);
    }
}

static void find_list_on(struct gui_widget *w, int what)
{
    if (what == GUI_ON_ACTIVATE) {              /* (Enter or a double click on one: Go To) */
        int r = gui_list_get(w);
        fnd.go = r >= 0 ? (int)(size_t)gui_list_user(w, r) : -1;
        if (fnd.go >= 0 && fnd.go < fnd.n)
            gui_end_modal(fnd.win, 1);
    }
}

static void find_files(struct view *v)
{
    static const char *const heads[2] = { GUI_N("Name"), GUI_N("In folder") };
    static const int widths[2] = { 110, 210 };
    struct gui_widget *box, *form, *row;
    char dir[200], name[64];
    int r, i;
    if (!fnd.dir) {                             /* (room for what is found: once) */
        fnd.dir = malloc(FOUND_MAX * sizeof *fnd.dir);
        fnd.name = malloc(FOUND_MAX * sizeof *fnd.name);
        if (!fnd.dir || !fnd.name)
            abort();
        fnd.room = FOUND_MAX;
    }
    fnd.win = gui_window(GUI_T("Find Files"), 360, 290, GUI_W_DIALOG);
    fnd.win->owner = v->win;
    box = gui_vbox(fnd.win->root, 6, 8);
    gui_grow(box, 1);
    row = gui_hbox(box, 6, 0);
    form = gui_form(row);
    gui_grow(form, 1);
    fnd.what = gui_field(gui_row(form, GUI_T("Named:"), NULL), 24);
    fnd.text = gui_field(gui_row(form, GUI_T("Containing:"), NULL), 24);
    {                                           /* (the button at its own height, beside the first field) */
        struct gui_widget *col = gui_vbox(row, 0, 0);
        gui_button(col, GUI_T("&Find"), find_button, 10)->flags |= GUI_DEFAULT;
        gui_space(col, 0, 0);
    }
    fnd.list = gui_list(box, 2, heads, widths);
    gui_grow(fnd.list, 1);
    gui_on(fnd.list, find_list_on, 0);
    fnd.note = gui_label(box, GUI_T("A name, or a piece of one; * and ? stand for any letters."));
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("&Go To"), find_button, 11);
    gui_button(row, GUI_T("Close"), find_button, 12)->flags |= GUI_CANCEL;
    fnd.n = 0;
    gui_focus(fnd.what);
    r = gui_modal(fnd.win);                     /* (which closes it) */
    fnd.win = NULL;
    find_stop();
    if (r != 1 || fnd.go < 0 || fnd.go >= fnd.n)
        return;
    snprintf(dir, sizeof dir, "%s", fnd.dir[fnd.go]);
    snprintf(name, sizeof name, "%s", fnd.name[fnd.go]);
    if (v->browser)                             /* the one chosen, shown in its folder */
        go(v, dir);
    else
        folder_open(dir);
    for (i = 0; v->browser && i < v->n; i++)
        if (!strcmp(v->ents[v->ord[i]].name, name))
            gui_vlist_set(v->list, i);
    say("went", name);
}

/* The address bar: Enter goes to the folder typed (or chosen from the ones kept); what is no folder is said. */
static void address_on(struct gui_widget *w, int what)
{
    struct view *v = view_of(w->win);
    char p[260];
    size_t n;
    if (what != GUI_ON_ACTIVATE || !v)
        return;
    {
        char file[260], in[520], typed[260];
        snprintf(typed, sizeof typed, "%s", gui_get_text(w));
        for (n = strlen(typed); n > 3 && (typed[n - 1] == '\\' || typed[n - 1] == ' '); n--)
            typed[n - 1] = 0;
        if (site_is(typed)) {                   /* another computer's folder: as typed (its names have small
                                                   letters); shown when it has answered */
            say("address", typed);
            go(v, typed);
            gui_focus(v->list);
            return;
        }
        snprintf(p, sizeof p, "%s", typed);
        for (n = 0; p[n]; n++)
            if (p[n] >= 'a' && p[n] <= 'z')
                p[n] = (char)(p[n] - 32);
        if (!gui_is_dir(p)) {
            if (!arc_split(p, file, sizeof file, in, sizeof in)) {
                gui_message(v->win, GUI_T("Files"), GUI_T("There is no such folder."), GUI_MB_OK);
                gui_set_text(w, v->dir);
                return;
            }
            /* Into an archive: its file as DOS has it, in capitals; what is inside it as it was typed (an
               archive's own names have small letters too). */
            snprintf(p, sizeof p, "%s%s", file, typed + strlen(file));
        }
    }
    go(v, p);
    gui_set_text(w, v->dir);                    /* (an archive that would not open: the folder shown still) */
    say("address", v->dir);
    gui_focus(v->list);
}

/* (G4) View > Columns: a column (or the two of Modified, the four attributes) shown or hidden in the window's details,
   and so in the next window's (FOLDERS.CFG). */
static void columns_show(struct view *v)
{
    int c;
    for (c = COL_SIZE; c < NCOLS; c++)
        gui_grid_show(v->list, c, (bview.shown & (1 << c)) != 0);
    if (v->col_menu) {
        gui_menu_check(v->col_menu, C_COL_SIZE, (bview.shown & SHOW_SIZE) != 0);
        gui_menu_check(v->col_menu, C_COL_TYPE, (bview.shown & SHOW_TYPE) != 0);
        gui_menu_check(v->col_menu, C_COL_DATE, (bview.shown & SHOW_DATE) != 0);
        gui_menu_check(v->col_menu, C_COL_ATTR, (bview.shown & SHOW_ATTR) != 0);
    }
}

/* The details' columns (the grid's): the name edited in place, a size as a number, the kind's name, the date and the
   time (both edited: the file's time set), the attributes as checks (ticked: set). */
#define COLUMN(head, kind, width, flags) { sizeof(struct gui_column), head, kind, width, flags, 0, 0, 0, NULL, NULL }
static const struct gui_column columns[NCOLS] = {
    COLUMN(GUI_N("Name"), GUI_CELL_TEXT, 112, GUI_COL_EDIT | GUI_COL_SORT),
    COLUMN(GUI_N("Size"), GUI_CELL_NUMBER, 52, GUI_COL_RIGHT | GUI_COL_SORT),
    COLUMN(GUI_N("Type"), GUI_CELL_TEXT, 60, GUI_COL_SORT),
    COLUMN(GUI_N("Modified"), GUI_CELL_DATE, 78, GUI_COL_EDIT | GUI_COL_SORT),
    COLUMN(GUI_N("Time"), GUI_CELL_TIME, 45, GUI_COL_EDIT | GUI_COL_SORT),
    COLUMN(GUI_N("R"), GUI_CELL_CHECK, 22, GUI_COL_EDIT | GUI_COL_HIDDEN),
    COLUMN(GUI_N("H"), GUI_CELL_CHECK, 22, GUI_COL_EDIT | GUI_COL_HIDDEN),
    COLUMN(GUI_N("S"), GUI_CELL_CHECK, 22, GUI_COL_EDIT | GUI_COL_HIDDEN),
    COLUMN(GUI_N("A"), GUI_CELL_CHECK, 22, GUI_COL_EDIT | GUI_COL_HIDDEN),
};

static struct view *new_view(const char *dir, int browser)
{
    struct view *v;
    int i, x = -1, y = -1, w = 420, h = 280;
    views_reap();                               /* (U7: a window of a drive gone, freed here) */
    if (!(v = calloc(1, sizeof *v)))
        abort();
    v->browser = browser;
    v->view = browser ? bview.view : GUI_VIEW_ICONS;
    for (i = 0; !browser && i < places.n; i++)
        if (!strcmp(places.path[i], dir))
            x = places.x[i], y = places.y[i], w = places.w[i], h = places.h[i], v->view = places.view[i];
    v->win = gui_window_at(dir, x, y, browser ? 540 : w, browser ? 330 : h, 0);
    if (v->win)
        gui_window_icon(v->win, browser ? "app-files" : "folder");
    v->win->on_command = command;
    v->win->on_close = closing;
    v->eject_was = -1;                          /* (U7: Eject's command, set for the drive shown by go) */
    gui_command(v->win, C_EJECT, GUI_T("E&ject"), NULL, gui_glyph("eject"), NULL);
    v->view_menu = menus(v->win, browser);
    v->col_menu = menus_cols;
    if (browser) {                              /* its toolbar and its address bar (phase E) */
        static const struct { int id; const char *text, *glyph, *tip; } tools[] = {
            { C_BACK, GUI_N("&Back"), "back", GUI_N("Back (Alt+Left)") },
            { C_FORWARD, GUI_N("&Forward"), "forward", GUI_N("Forward (Alt+Right)") },
            { C_UP, GUI_N("&Up a folder"), "up", GUI_N("Up a folder (Backspace)") },
            { C_REFRESH, GUI_N("&Refresh"), "refresh", GUI_N("Refresh (F5)") },
            { 0, NULL, NULL, NULL },
            { C_NEWDIR, GUI_N("&New Folder"), "folder-new", GUI_N("New folder (Ctrl+Shift+N)") },
            { 0, NULL, NULL, NULL },
            { C_CUT, GUI_N("Cu&t"), "cut", GUI_N("Cut (Ctrl+X)") },
            { C_COPY, GUI_N("&Copy"), "copy", GUI_N("Copy (Ctrl+C)") },
            { C_PASTE, GUI_N("&Paste"), "paste", GUI_N("Paste (Ctrl+V)") },
            { C_DELETE, GUI_N("&Delete"), "delete", GUI_N("Delete (Del)") },
            { 0, NULL, NULL, NULL },
            { C_BIG, GUI_N("&Large icons"), "grid", GUI_N("Large icons") },
            { C_DETAILS, GUI_N("&Details"), "list", GUI_N("Details") },
            { 0, NULL, NULL, NULL },
            { C_FIND, GUI_N("&Find..."), "find", GUI_N("Find files (Ctrl+F)") },
            { 0, NULL, NULL, NULL },
            { -C_EJECT, NULL, NULL, NULL },     /* (U7: its own command, made above: go sets its words) */
        };
        struct gui_widget *bar = gui_toolbar(v->win), *row;
        size_t k;
        for (k = 0; k < sizeof tools / sizeof tools[0]; k++)
            if (!tools[k].id) {
                gui_toolbar_sep(bar);
            } else if (tools[k].id < 0) {
                gui_toolbar_command(bar, -tools[k].id);
            } else {
                gui_command(v->win, tools[k].id, GUI_T(tools[k].text), NULL, gui_glyph(tools[k].glyph), GUI_T(tools[k].tip));
                gui_toolbar_command(bar, tools[k].id);
            }
        row = gui_hbox(v->win->root, 6, 3);
        gui_label(row, GUI_T("Address:"));
        v->address = gui_combo(row, 40);
        gui_grow(v->address, 1);
        gui_on(v->address, address_on, 0);
    }
    {
        struct gui_widget *row = gui_hbox(v->win->root, 0, 0);
        gui_grow(row, 1);
        if (browser) {
            v->tree = gui_tree(row);
            gui_size(v->tree, 170, 0);
            gui_grow(v->tree, 0);
            v->tree_menu = gui_menu_new();      /* (U7) a drive's or a folder's menu in the tree: the folder pressed is
                                                   shown first, so these are its own */
            gui_menu_command(v->tree_menu, C_EJECT);
            gui_menu_sep(v->tree_menu);
            gui_menu_item(v->tree_menu, GUI_T("&New Folder"), C_NEWDIR, NULL);
            gui_menu_item(v->tree_menu, GUI_T("&Refresh"), C_REFRESH, GUI_T("F5"));
            gui_context(v->tree, v->tree_menu);
        }
        {                                       /* (G4) the virtual list over Files' rows, its details the grid's */
            struct gui_model m;
            struct gui_grid_model gm;
            memset(&m, 0, sizeof m);
            m.count = m_count, m.row = m_row, m.find = m_find, m.match = m_match, m.ctx = v;
            v->list = gui_vlist(row, 1, NULL, NULL, &m);
            gui_grow(v->list, 1);
            memset(&gm, 0, sizeof gm);
            gm.size = sizeof gm;
            gm.count = m_count, gm.id = m_id, gm.cell = m_cell, gm.set = m_set, gm.find = m_find, gm.ctx = v;
            if (gui_vlist_grid(v->list, columns, NCOLS, &gm) != 0)
                abort();
            gui_grid_flags(v->list, GUI_GRID_SLOW);     /* (a list's keys; a slow second press renames) */
            gui_vlist_sort_show(v->list, COL_NAME, 0);  /* (by name, folders first, from the start) */
            gui_keys(v->list, list_keys);
        }
        gui_vlist_multi(v->list, 1);
        {                                       /* (2026-12-14) a drag's source and a drop's target */
            static unsigned formats[2];
            formats[0] = GLOS_CLIP_FILES, formats[1] = sftp_urls();
            gui_drag_source(v->list, GLOS_DND_COPY, drag_offer, NULL);
            gui_drop_target(v->list, formats, formats[1] ? 2 : 1, GLOS_DND_COPY, drop_in);
        }
        gui_vlist_set_columns(v->list, bview.order, bview.widths);     /* (its columns as they were last left) */
        columns_show(v);
        gui_on(v->list, list_on, 0);
        {                                       /* the list's context menu (the right button, the Menu key) */
            struct gui_menu *c = v->context = gui_menu_new();
            gui_menu_item(c, GUI_T("&Open"), C_OPEN, NULL);
            gui_menu_item(c, GUI_T("Open &With..."), C_OPENWITH, NULL);
            gui_menu_sep(c);
            gui_menu_item(c, GUI_T("Cu&t"), C_CUT, NULL);
            gui_menu_item(c, GUI_T("&Copy"), C_COPY, NULL);
            gui_menu_item(c, GUI_T("&Paste"), C_PASTE, NULL);
            gui_menu_sep(c);
            gui_menu_item(c, GUI_T("&Delete"), C_DELETE, NULL);
            gui_menu_item(c, GUI_T("Rena&me"), C_RENAME, NULL);
            gui_menu_item(c, GUI_T("&Extract Here"), C_EXTRACT, NULL);
            gui_menu_item(c, GUI_T("E&xtract To..."), C_EXTRACT_TO, NULL);
            gui_menu_item(c, GUI_T("Add to &ZIP"), C_ZIP, NULL);
            gui_menu_sep(c);
            gui_menu_item(c, GUI_T("&New Folder"), C_NEWDIR, NULL);
            gui_menu_item(c, GUI_T("P&roperties"), C_PROPS, NULL);
            gui_context(v->list, c);
        }
    }
    v->status = gui_status(v->win);
    set_view(v, v->view);
    v->next = views;
    views = v;
    return v;
}

void folder_open(const char *dir)
{
    struct view *v;
    char d[260];
    snprintf(d, sizeof d, "%s", dir);
    for (v = views; v; v = v->next)             /* (spatial: one window a folder; not one of a drive gone: U7) */
        if (!v->browser && v->eject_was != -2 && !strcmp(v->dir, d)) {
            gui_show(v->win, 1);
            glos_focus(v->win->id);
            return;
        }
    v = new_view(d, 0);
    go(v, d);
    v->win->focus = v->list;
    gui_show(v->win, 1);
    say("folder", d);
}

/* ---- the browser's tree */

/* (U7) The tree's drives, as the toolkit has them (gui_drives): at the browser's start, and asked for again when a
   drive comes or goes (gui_tree_refresh of the top: a drive still there is the node it was, open as it was). */
static void tree_drives(struct view *v)
{
    char letters[27], root[4];
    int i;
    gui_drives(letters);
    for (i = 0; letters[i]; i++) {
        struct gui_node *was;
        char *p;
        snprintf(root, sizeof root, "%c:", letters[i]);
        was = gui_tree_child(v->tree, NULL, root);
        if (!(p = was ? gui_node_user(was) : malloc(4)))
            break;
        snprintf(p, 4, "%c:\\", letters[i]);
        gui_tree_add(v->tree, NULL, root, icon(IC_DRIVE, 0), p, 1);
    }
}

static void tree_on(struct gui_widget *w, int what)
{
    struct view *v = view_of(w->win);
    struct gui_node *n = what == GUI_ON_CHANGE ? gui_tree_opening(w) : gui_tree_get(w);
    char *path;
    if (v && !n && what == GUI_ON_CHANGE) {    /* (U7) the top's again: the drives */
        tree_drives(v);
        return;
    }
    if (!v || !n)
        return;
    path = gui_node_user(n);
    if (what == GUI_ON_CHANGE) {                /* a folder opening: its folders, now (or again: tree_refresh) */
        struct gui_dirent *e;
        int k, i;
        if ((k = gui_dir_read(path, &e)) < 0)
            return;
        for (i = 0; i < k; i++)
            if (e[i].dir && !recycle_is(path, e[i].name)) {
                struct gui_node *was = v->tree_again ? gui_tree_child(w, n, e[i].text) : NULL;
                char to[260], *p = was ? gui_node_user(was) : NULL;
                gui_path_join(to, sizeof to, path, e[i].name);
                if (!p || strcmp(p, to)) {      /* (asked again: the old node's path taken over, so that a refresh
                                                   leaves no paths behind; only gone folders' are) */
                    if (!(p = malloc(260)))
                        break;
                    snprintf(p, 260, "%s", to);
                }
                gui_tree_add(w, n, e[i].text, icon(IC_FOLDER, 0), p, 1);
            }
        free(e);
    } else if (what == GUI_ON_SELECT && !v->following && strcmp(v->dir, path)) {
        go(v, path);
    }
}

void browser_open(const char *dir)
{
    struct view *v = new_view(dir, 1);
    gui_on(v->tree, tree_on, 0);
    tree_drives(v);
    go(v, dir);                                 /* (the tree goes down the folders to dir: tree_follow) */
    v->win->focus = v->list;
    gui_show(v->win, 1);
    say("browser", dir);
    if (v->view != GUI_VIEW_DETAIL)             /* (the view the last browser was left in) */
        say("view kept", v->view == GUI_VIEW_ICONS ? "large" : v->view == GUI_VIEW_SMALL ? "small" : "thumbnails");
}

/* ---- (U7, API 2.35) removable drives: Eject (Unmount where the drive's device has no eject of its own) for the drive
   of the folder shown, in the File menu, the browser's toolbar and its tree's menu, and on the desktop's drive icons
   (files.c); a busy drive's dialog says who holds which file (apps/shared/drives.c). Files follows the drives as
   they come and go (a "*:" watch's GLOS_EV_DRIVE): the trees' drives and the desktop's icons again, a browser on a
   drive that went taken to the boot drive's top, and a folder's window there closed. On a GLOS without DRIVES none
   of it is offered (Eject stays greyed). "FILES drive ..." lines on stdout. */

static unsigned drives_gone_bits;               /* (letters that went, their windows still to close) */

/* The drive of the folder shown (not another computer's), as DRIVES has it; NULL: none. */
static const struct glos_sys_drive *view_drive(const struct view *v)
{
    if (v->site || !v->dir[0] || v->dir[1] != ':')
        return NULL;
    return drv_at(&drives, v->dir[0]);
}

static void eject_state(struct view *v)
{
    const struct glos_sys_drive *d = view_drive(v);
    int on = drv_can_put_away(d), was = on ? (int)d->letter << 1 | drv_ejectable(d) : 0;
    char tip[96], name[48];
    if (was == v->eject_was)
        return;
    v->eject_was = was;
    tip[0] = 0;
    if (on) {
        drv_name(d, name, sizeof name);
        snprintf(tip, sizeof tip, drv_ejectable(d) ? GUI_T("Eject %s: then it can be taken out")
                                                   : GUI_T("Unmount %s: then it can be taken out"), name);
    }
    gui_command(v->win, C_EJECT, on && !drv_ejectable(d) ? GUI_T("&Unmount") : GUI_T("E&ject"), NULL,
                gui_glyph("eject"), on ? tip : GUI_T("Eject a removable drive (its folder shown)"));
    gui_command_enable(v->win, C_EJECT, on);
}

/* A drive's letter and those of the other volumes on its disk (one disk is put away whole): A: bit 0. */
static unsigned drive_mates(const struct glos_sys_drive *d)
{
    unsigned bits = 1u << (d->letter - 'A');
    int i;
    for (i = 0; d->slot && i < drives.n; i++)
        if (drives.d[i].slot == d->slot && drives.d[i].letter >= 'A' && drives.d[i].letter <= 'Z')
            bits |= 1u << (drives.d[i].letter - 'A');
    return bits;
}

static int view_on(const struct view *v, unsigned bits)
{
    int l = v->site || v->dir[1] != ':' ? -1 : toupper((unsigned char)v->dir[0]) - 'A';
    return l >= 0 && l < 26 && (bits >> l & 1);
}

/* A folder's window on a drive that went: hidden now, closed at the next command (a dialog it owns may be up, its
   caller still using the view: it is freed only where no dialog can be). */
static void views_reap(void)
{
    struct view *v;
    for (;;) {                                  /* (closing one changes the list: from its start again) */
        for (v = views; v && v->eject_was != -2; v = v->next)
            ;
        if (!v)
            return;
        closing(v->win);
    }
}

/* The windows of drives gone (bits: A: bit 0): a browser there to the boot drive's top, a folder's hidden and closed
   (views_reap); then every tree's drives and each window's Eject again, and the desktop's icons (files.c). */
static void drives_gone(unsigned bits)
{
    struct view *v;
    for (v = views; v; v = v->next) {
        if (v->eject_was == -2 || !view_on(v, bits))
            continue;
        list_stop(v);
        thumbs_drop(v);
        if (v->arc)
            arc_leave(v);
        if (v->browser) {
            say("drive-gone", v->dir);
            go(v, glos_boot_root());
        } else {
            say("drive-closed", v->dir);
            if (v->watch)
                glos_close(v->watch);
            v->watch = 0;
            v->eject_was = -2;
            gui_show(v->win, 0);
        }
    }
    for (v = views; v; v = v->next)
        if (v->eject_was != -2) {
            if (v->tree)
                gui_tree_refresh(v->tree, NULL);
            eject_state(v);
        }
    files_drives_changed();
}

static void drives_follow(void *arg)
{
    unsigned bits = drives_gone_bits;
    (void)arg;
    if (drv_dialog_up())                        /* (the busy drive's dialog is up: after it) */
        return;
    gui_idle(drives_follow, NULL, 0);
    drives_gone_bits = 0;
    drives_gone(bits);
}

void folder_drives_start(void)
{
    drv_read(&drives);
    if (drives.known)
        glos_fs_watch("*:");                    /* (GLOS_EV_DRIVE from now: folder_drive_event) */
}

void folder_drive_event(const struct glos_ev_drive *e)
{
    static const char *const words[] = { "?", "came", "went", "safe", "unclean", "pulled" };
    unsigned bits = e->letters ? e->letters : e->letter >= 'A' && e->letter <= 'Z' ? 1u << (e->letter - 'A') : 0;
    char t[40];
    snprintf(t, sizeof t, "%s %c:%s", e->what < 6 ? words[e->what] : "?", e->letter ? (char)e->letter : '-',
             e->what == GLOS_DRV_PULLED && e->lost ? " lost" : "");
    say("drive", t);
    drv_read(&drives);
    if (e->what == GLOS_DRV_WENT || e->what == GLOS_DRV_SAFE || e->what == GLOS_DRV_PULLED)
        drives_gone_bits |= bits;
    else if (e->what != GLOS_DRV_CAME)
        return;                                 /* (UNCLEAN: the desktop's notice says it) */
    gui_idle(drives_follow, NULL, 50);          /* (as soon as no busy dialog is up) */
    drives_follow(NULL);
}

/* Eject (or Unmount) of a drive, asked in owner's window: 0 done. What Files itself holds there is let go of first
   (an archive open as a folder, a folder being read, thumbnails being made): else the drive would be busy with Files;
   kept, each window there is listed again as it was. */
int folder_eject(struct gui_window *owner, int letter)
{
    const struct glos_sys_drive *d;
    struct view *o;
    unsigned bits;
    drv_read(&drives);
    if (!(d = drv_at(&drives, letter)) || !drv_can_put_away(d))
        return -1;
    letter = (int)d->letter, bits = drive_mates(d);
    for (o = views; o; o = o->next)
        if (o->eject_was != -2 && view_on(o, bits)) {
            list_stop(o);
            thumbs_drop(o);
            if (o->arc)
                arc_leave(o);                   /* (o->dir still says where in it: go() opens it again) */
        }
    if (drv_put_away(owner, letter, drv_ejectable(d), "FILES") == 0) {
        drv_read(&drives);
        drives_gone(bits);                      /* (GLOS's SAFE says it again: nothing more then) */
        return 0;
    }
    for (o = views; o; o = o->next)
        if (o->eject_was != -2 && view_on(o, bits))
            go(o, o->dir);
    return -1;
}

/* ... the folder shown's, from its window (the File menu, the toolbar, the tree's menu): said in its status bar. */
static void eject_drive(struct view *v)
{
    struct gui_window *win = v->win;
    const struct glos_sys_drive *d;
    struct view *o;
    char name[48], t[120];
    int eject;
    drv_read(&drives);
    if (!(d = view_drive(v)) || !drv_can_put_away(d))
        return;
    eject = drv_ejectable(d);
    drv_name(d, name, sizeof name);
    if (folder_eject(win, (int)d->letter) == 0 && (o = view_of(win)) != NULL && o->eject_was != -2) {
        snprintf(t, sizeof t, eject ? GUI_T("%s was ejected: it can be taken out now.")
                                    : GUI_T("%s was unmounted: it can be taken out now."), name);
        gui_set_text(o->status, t);
    }
}

/* ---- where folders' windows were */

void folders_load(void)
{
    char p[300], line[400];
    FILE *f;
    arc_files(gui_fopen, gui_unlink, gui_rename);       /* (the toolkit's: they know DOS's paths on the host too) */
    arc_temp_clean();                           /* (Files is starting: what was unpacked to be opened goes) */
    thumb_home(files_home);                     /* (thumbnails are kept beside the programs) */
    snprintf(p, sizeof p, "%s\\FOLDERS.CFG", files_home);
    if (!(f = gui_fopen(p, "r")))
        return;
    while (fgets(line, sizeof line, f) && places.n < 64) {
        int n = 0, k = places.n, view = 0, m = 0;
        if (!strncmp(line, "browser2 ", 9)) {  /* (G4) the browser's view, the details' columns shown, their widths
                                                   and their order */
            int b[2 + 2 * NCOLS], k = 0, at = 9, used, seen = 0, i;
            while (k < 2 + 2 * NCOLS && sscanf(line + at, "%d%n", &b[k], &used) == 1)
                k++, at += used;
            for (i = 0; k == 2 + 2 * NCOLS && i < NCOLS; i++)
                if (b[2 + NCOLS + i] >= 0 && b[2 + NCOLS + i] < NCOLS)
                    seen |= 1 << b[2 + NCOLS + i];
            if (k == 2 + 2 * NCOLS && seen == (1 << NCOLS) - 1 && b[0] >= GUI_VIEW_DETAIL && b[0] <= GUI_VIEW_THUMBS) {
                bview.set = 1, bview.view = b[0], bview.shown = b[1] & (SHOW_SIZE | SHOW_TYPE | SHOW_DATE | SHOW_ATTR);
                memcpy(bview.widths, b + 2, sizeof bview.widths);
                memcpy(bview.order, b + 2 + NCOLS, sizeof bview.order);
            }
            continue;
        }
        if (!strncmp(line, "browser ", 8)) {    /* (before G4: three columns) its view; the columns are new */
            int b0;
            if (sscanf(line + 8, "%d", &b0) == 1 && b0 >= GUI_VIEW_DETAIL && b0 <= GUI_VIEW_THUMBS)
                bview.set = 1, bview.view = b0;
            continue;
        }
        if (sscanf(line, "%d %d %d %d %n", &places.x[k], &places.y[k], &places.w[k], &places.h[k], &n) != 4)
            continue;
        places.view[k] = GUI_VIEW_ICONS;
        if (sscanf(line + n, "view=%d %n", &view, &m) == 1 && m && view >= GUI_VIEW_DETAIL && view <= GUI_VIEW_THUMBS)
            places.view[k] = view, n += m;      /* (how it showed its folder: after the four numbers, since phase E) */
        snprintf(places.path[k], sizeof places.path[k], "%s", line + n);
        places.path[k][strcspn(places.path[k], "\r\n")] = 0;
        places.n++;
    }
    fclose(f);
}

void folders_save(void)
{
    char p[300];
    FILE *f;
    int i;
    snprintf(p, sizeof p, "%s\\FOLDERS.CFG", files_home);
    if ((!places.n && !bview.set) || !(f = gui_fopen(p, "w")))
        return;
    if (bview.set) {
        fprintf(f, "browser2 %d %d", bview.view, bview.shown);
        for (i = 0; i < NCOLS; i++)
            fprintf(f, " %d", bview.widths[i]);
        for (i = 0; i < NCOLS; i++)
            fprintf(f, " %d", bview.order[i]);
        fprintf(f, "\n");
    }
    for (i = 0; i < places.n; i++)
        fprintf(f, "%d %d %d %d view=%d %s\n", places.x[i], places.y[i], places.w[i], places.h[i], places.view[i],
                places.path[i]);
    fclose(f);
}
