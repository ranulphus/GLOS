/* Printing (gui.h; 2026-12-11, GLOS's printing: kernel/drv/lpt.c, API 2.25's STAT PRINTERS): the Print dialog, the
 * printers' state in words, and a job written on a worker's thread.
 *
 * The dialog: Printer, a choice of the PC's parallel ports (each with its state: "LPT1 (ready)") and "A file"; under
 * it the chosen printer's state, or the file's name with Browse; Copies; All or the Selection (when the app has
 * one); the page (lines on it, characters on a line, the left margin) and the header. The app's struct gui_print
 * is what it starts with and what it gets back.
 *
 * The job: the text copied, laid out (prtfmt.c) and written to the port's DOS device or the file by DOS, unbuffered,
 * 32 bytes at a time (the system VM's DOS is every app's, one call at a time), on a worker's thread (a printer that is slow, or waits for paper, holds only that);
 * the owner shows the page and Cancel while it lasts (GUI_TASK_DIALOG). A cancelled job's page is ended (CR LF FF)
 * so the paper isn't left half way. A write that fails is explained by the port's state (gui_printer_state). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/glos.h>

#include "guiint.h"

#define CHUNK 32                        /* (bytes a DOS write: the system VM's DOS calls are made one at a time, every
                                           app's, and a write to a busy printer holds them while it waits) */

static int printers(struct glos_sys_printer *lp, int room)
{
    unsigned len = 0, count = 0;
    if (glos_sys_stat(GLOS_STAT_PRINTERS, lp, (unsigned)(room * (int)sizeof lp[0]), &len, &count) != 0
        && count == 0)
        return 0;                               /* (a GLOS before 2.25: none known) */
    return (int)count;
}

static const char *state_words(const struct glos_sys_printer *p)
{
    switch (p->state) {
    case GLOS_PRINTER_READY: return GUI_T("ready");
    case GLOS_PRINTER_BUSY: return GUI_T("busy");
    case GLOS_PRINTER_PAPER: return GUI_T("out of paper, or not connected");
    case GLOS_PRINTER_OFFLINE: return GUI_T("off line, or switched off");
    case GLOS_PRINTER_FAULT: return GUI_T("reporting an error");
    case GLOS_PRINTER_HELD: return !strcmp(p->holder, "plip") ? GUI_T("in use by the PLIP network") : GUI_T("in use");
    }
    return GUI_T("in a state GLOS doesn't know");
}

int gui_printer_state(unsigned port, char *text, int room)
{
    struct glos_sys_printer lp[3];
    int i, n = printers(lp, 3);
    for (i = 0; i < n; i++)
        if (lp[i].port == port) {
            if (text && room > 0)
                snprintf(text, (size_t)room, "%s", state_words(&lp[i]));
            return (int)lp[i].state;
        }
    if (text && room > 0)
        text[0] = 0;
    return -1;
}

void gui_print_defaults(struct gui_print *p)
{
    struct glos_sys_printer lp[3];
    memset(p, 0, sizeof *p);
    if (printers(lp, 3) > 0)
        snprintf(p->to, sizeof p->to, "LPT%u", lp[0].port);
    else
        snprintf(p->to, sizeof p->to, "%sPRINT.TXT", glos_boot_root());
    p->copies = 1, p->lines = 66, p->columns = 80, p->header = 1, p->selection = -1;
}

/* ---- the dialog */

static struct {
    struct gui_window *win;
    struct gui_widget *where, *state, *file, *browse, *copies, *all, *sel, *lines, *cols, *margin, *header;
    struct glos_sys_printer lp[3];
    int n;                                      /* the printers: the choice's first n; then "A file" */
    struct gui_print *p;
} D;

static void where_changed(void)
{
    int k = gui_value(D.where), file = k >= D.n;
    char t[120];
    if (!file) {                                /* (looked at again: it may have changed since the dialog came) */
        int st = gui_printer_state(D.lp[k].port, t, sizeof t);
        if (st < 0)
            snprintf(t, sizeof t, "%s", GUI_T("not there now"));
        {
            char line[160];
            snprintf(line, sizeof line, GUI_T("LPT%u is %s."), D.lp[k].port, t);
            gui_set_text(D.state, line);
        }
    } else {
        gui_set_text(D.state, GUI_T("The printer's bytes are kept in the file, to print later."));
    }
    gui_enable(D.file, file);
    gui_enable(D.browse, file);
}

static void on_where(struct gui_widget *w, int ev)
{
    (void)w;
    if (ev == GUI_ON_CHANGE || ev == GUI_ON_SELECT)
        where_changed();
}

static void on_button(struct gui_widget *b, int ev)
{
    struct gui_print *p = D.p;
    int k;
    (void)ev;
    if (b->id == 3) {                           /* Browse: the file chosen in Save's dialog */
        char path[260];
        if (gui_text_dos(gui_get_text(D.file), path, sizeof path) != 0)
            path[0] = 0;
        if (gui_file_dialog(D.win, GUI_T("Print to File"), 1, path, sizeof path)) {
            char shown[400];
            gui_set_text(D.file, gui_dos_text(path, shown, sizeof shown));
        }
        return;
    }
    if (b->id != 1) {
        gui_end_modal(D.win, 0);
        return;
    }
    k = gui_value(D.where);
    if (k < D.n) {
        snprintf(p->to, sizeof p->to, "LPT%u", D.lp[k].port);
    } else {
        char path[260];
        if (!gui_get_text(D.file)[0] || gui_text_dos(gui_get_text(D.file), path, sizeof path) != 0
            || gui_print_port(path)) {          /* (a port's name typed as a file: no, choose the printer) */
            gui_focus(D.file);
            return;
        }
        snprintf(p->to, sizeof p->to, "%s", path);
    }
    p->copies = gui_value(D.copies);
    if (p->selection >= 0)
        p->selection = gui_checked(D.sel);
    p->lines = gui_value(D.lines);
    p->columns = gui_value(D.cols);
    p->margin = gui_value(D.margin);
    p->header = gui_checked(D.header);
    gui_end_modal(D.win, 1);
}

int gui_print_dialog(struct gui_window *owner, struct gui_print *p)
{
    struct gui_widget *box, *form, *row, *g;
    char t[280], shown[400];
    int i, port = gui_print_port(p->to), chosen = -1;
    memset(&D, 0, sizeof D);
    D.p = p;
    D.n = printers(D.lp, 3);
    D.win = gui_window(GUI_T("Print"), 380, 0, GUI_W_DIALOG);
    D.win->owner = owner;
    box = gui_vbox(D.win->root, 6, 8);
    form = gui_form(box);
    D.where = gui_choice(gui_row(form, GUI_T("&Printer:"), NULL), 30);
    for (i = 0; i < D.n; i++) {
        snprintf(t, sizeof t, "LPT%u (%s)", D.lp[i].port, state_words(&D.lp[i]));
        gui_choice_add(D.where, t);
        if (D.lp[i].port == (unsigned)port)
            chosen = i;
    }
    gui_choice_add(D.where, GUI_T("A file"));
    D.state = gui_label(gui_row(form, "", NULL), "");
    row = gui_row(form, GUI_T("&File:"), NULL);
    D.file = gui_field(row, 22);
    D.browse = gui_button(row, GUI_T("&Browse..."), on_button, 3);
    D.copies = gui_spin(gui_row(form, GUI_T("&Copies:"), NULL), 1, 99, p->copies >= 1 && p->copies <= 99 ? p->copies : 1);
    g = gui_group(box, GUI_T("Print"));
    row = gui_hbox(g, 12, 0);
    D.all = gui_radio(row, GUI_T("&All"), NULL);
    D.sel = gui_radio(row, GUI_T("&Selection"), D.all);
    gui_set_checked(p->selection > 0 ? D.sel : D.all, 1);
    gui_enable(D.sel, p->selection >= 0);
    g = gui_group(box, GUI_T("Page"));
    form = gui_form(g);
    D.lines = gui_spin(gui_row(form, GUI_T("&Lines on a page:"), NULL), 10, 200, p->lines >= 10 && p->lines <= 200 ? p->lines : 66);
    D.cols = gui_spin(gui_row(form, GUI_T("C&haracters on a line:"), NULL), 20, 255,
                      p->columns >= 20 && p->columns <= 255 ? p->columns : 80);
    D.margin = gui_spin(gui_row(form, GUI_T("Left &margin:"), NULL), 0, 40, p->margin >= 0 && p->margin <= 40 ? p->margin : 0);
    D.header = gui_check(g, GUI_T("&Header: the name and the page's number"), p->header);
    if (D.n == 0)
        gui_label(box, GUI_T("This PC has no printer ports: what is printed can be kept in a file."));
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("Print"), on_button, 1)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), on_button, 2)->flags |= GUI_CANCEL;
    gui_set_value(D.where, port ? (chosen >= 0 ? chosen : D.n ? 0 : D.n) : D.n);
    if (port || !p->to[0])                      /* (a printer chosen: the file's name ready all the same) */
        snprintf(t, sizeof t, "%sPRINT.TXT", glos_boot_root());
    else
        snprintf(t, sizeof t, "%s", p->to);
    gui_set_text(D.file, gui_dos_text(t, shown, sizeof shown));
    gui_on(D.where, on_where, 0);
    where_changed();
    gui_focus(D.where);
    return gui_modal(D.win) == 1;               /* (which closes it) */
}

/* ---- the job */

struct job {
    struct gui_print p;
    char *text;
    size_t n;
    int pages, done_pages, cancelled;
    char error[200];
    void (*done)(struct gui_window *owner, void *ctx, int pages, const char *error);
    void *ctx;
};

static int printing_on(unsigned port)  /* a program has the port (lpt.c's hold: another's, when ours failed) */
{
    struct glos_sys_printer lp[3];
    int i, n = printers(lp, 3);
    for (i = 0; i < n; i++)
        if (lp[i].port == port)
            return lp[i].printing != 0;
    return 0;
}

static void why(struct job *j, int opening)
{
    int port = gui_print_port(j->p.to), st;
    char words[80], name[300];
    if (!port) {
        snprintf(j->error, sizeof j->error, opening ? GUI_T("%s couldn't be made.") : GUI_T("%s couldn't be written: "
                 "is the disk full?"), gui_dos_text(j->p.to, name, sizeof name));
        return;
    }
    st = gui_printer_state((unsigned)port, words, sizeof words);
    if (st < 0)
        snprintf(j->error, sizeof j->error, GUI_T("This PC has no LPT%d."), port);
    else if ((st == GLOS_PRINTER_READY || st == GLOS_PRINTER_BUSY) && printing_on((unsigned)port))
        snprintf(j->error, sizeof j->error, GUI_T("Another program is printing on LPT%d. Print again when it has "
                 "finished."), port);
    else if (st == GLOS_PRINTER_READY || st == GLOS_PRINTER_BUSY)
        snprintf(j->error, sizeof j->error, GUI_T("The printer on LPT%d stopped taking the text: it is busy, or "
                 "not answering."), port);
    else
        snprintf(j->error, sizeof j->error, GUI_T("The printer on LPT%d is %s."), port, words);
}

static void job_work(struct gui_task *t, void *arg)
{
    struct job *j = arg;
    size_t len = 0, off = 0;
    char *b = gui_print_format(&j->p, j->text, j->n, &len, &j->pages);
    char line[80];
    FILE *f;
    free(j->text);
    j->text = NULL;
    if (!b) {
        snprintf(j->error, sizeof j->error, "%s", GUI_T("There isn't memory enough to lay the pages out."));
        return;
    }
    if (!(f = gui_fopen(j->p.to, "wb"))) {
        why(j, 1);
        free(b);
        return;
    }
    setvbuf(f, NULL, _IONBF, 0);                /* (each write DOS's at once: the page shown is the printer's) */
    while (off < len) {
        size_t n = len - off < CHUNK ? len - off : CHUNK, put, i;
        if (t && gui_task_cancelled(t)) {
            j->cancelled = 1;
            if (gui_print_port(j->p.to) && off && b[off - 1] != '\f')
                fwrite("\r\n\f", 1, 3, f);      /* (the page ended: not left half way in the printer) */
            break;
        }
        if (t) {
            snprintf(line, sizeof line, GUI_T("Page %d of %d"), j->done_pages + 1 > j->pages ? j->pages : j->done_pages + 1,
                     j->pages);
            gui_task_progress(t, j->done_pages, j->pages, line);
        }
        put = fwrite(b + off, 1, n, f);
        for (i = 0; i < put; i++)
            j->done_pages += b[off + i] == '\f';
        off += put;
        if (put < n) {
            why(j, 0);
            break;
        }
    }
    if (fclose(f) != 0 && !j->error[0] && !j->cancelled)
        why(j, 0);
    free(b);
}

static void job_done(struct gui_window *owner, void *arg, int cancelled)
{
    struct job *j = arg;
    if (cancelled)
        j->cancelled = 1;
    if (j->done)
        j->done(owner, j->ctx, j->done_pages, j->cancelled && !j->error[0] ? "" : j->error[0] ? j->error : NULL);
    free(j->text);
    free(j);
}

struct gui_task *gui_print_start(struct gui_window *owner, const struct gui_print *p, const char *text, size_t n,
                                 void (*done)(struct gui_window *owner, void *ctx, int pages, const char *error),
                                 void *ctx)
{
    struct job *j = calloc(1, sizeof *j);
    struct gui_task *t;
    char title[160], name[100];
    if (!j || !(j->text = malloc(n + 1))) {
        free(j);
        if (done)
            done(owner, ctx, 0, GUI_T("There isn't memory enough to print it."));
        return NULL;
    }
    memcpy(j->text, text, n);
    j->text[n] = 0;
    j->n = n, j->p = *p, j->done = done, j->ctx = ctx;
    snprintf(name, sizeof name, "%s", p->title[0] ? p->title : GUI_T("Untitled"));
    snprintf(title, sizeof title, GUI_T("Printing %s"), name);
    if ((t = gui_task_start(owner, title, job_work, j, job_done, GUI_TASK_DIALOG)) != NULL)
        return t;
    job_work(NULL, j);                          /* (no threads: here, now) */
    job_done(owner, j, 0);
    return NULL;
}
