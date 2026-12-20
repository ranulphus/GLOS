/* PKG's window (M10 step E): what can be installed and what is, with
 * Install, Remove, Upgrade and Refresh; each message on the status line (and
 * on stdout, as the command has them).
 *
 * The work (the sources read, a package downloaded, checked and written, one
 * removed, the upgrades) runs on a worker's thread, a toolkit task (gui_task),
 * one piece at a time, while the window's thread goes on taking events: the
 * window shows the work's messages, a bar for a download and Cancel. The work
 * tells the window's thread things by gui_task_post alone and touches no
 * widget; the window's thread reads PKG's list (pkg_row) only between two
 * pieces of work. A button pressed while work runs is done after it (the last
 * one pressed, if more). Closing the window while work runs cancels it: the
 * window says so and goes once the work has ended (a download let go of, an
 * install stopped between two files and what it wrote taken away again; a
 * removal, and an upgrade's new version once its old one is removed, go to
 * their end). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "pkg.h"

enum { A_INSTALL, A_REMOVE, A_UPGRADE, A_REFRESH };

static struct gui_window *win;
static struct gui_widget *list, *status, *bar, *cancel, *button[4];
static const char *const heads[] = { GUI_N("Name"), GUI_N("Version"), GUI_N("Installed"), GUI_N("From"),
                                     GUI_N("Summary") };
static const int widths[] = { 70, 70, 70, 70, 260 };

struct job {                            /* a piece of work (its worker's while it runs) */
    int what;                           /* A_ */
    char name[16];                      /* the package Install and Remove are for */
    int rc;
};
static struct gui_task *task;           /* the work under way, or NULL (the window's thread's) */
static int waiting = -1;                /* a button pressed while it ran (A_), done after it */
static int closing;                     /* the window closed while it ran: it goes when the work has ended */

/* ---- on the worker's thread: what pkg.c tells the window */

static struct gui_task *working;        /* the task whose work runs (its worker's own; NULL: none, or the work runs on
                                           the window's thread, for want of threads) */

struct note {                           /* posted to the window's thread */
    int pct;                            /* the bar (0-100), or -1: text */
    char text[200];
};

static void noted(void *data)           /* (the window's thread) */
{
    struct note *n = data;
    if (status) {                       /* (the window there still: it goes only once the work has ended) */
        if (n->pct >= 0)
            gui_progress_set(bar, n->pct, 100);
        else
            gui_set_text(status, n->text);
    }
    free(n);
}

static void tell(int pct, const char *text)
{
    struct note *n;
    if (!working) {                     /* (no worker: the window's own thread, which shows it when the work ends) */
        if (status && pct < 0)
            gui_set_text(status, text);
        return;
    }
    if (!(n = malloc(sizeof *n)))
        return;
    n->pct = pct;
    snprintf(n->text, sizeof n->text, "%s", text ? text : "");
    gui_task_post(working, noted, n);
}

void pkg_status(const char *text) { tell(-1, text); }

int pkg_cancelled(void) { return working && gui_task_cancelled(working); }

void pkg_progress(unsigned long done, unsigned long total)
{
    static int last = -1;               /* (the worker's) the bar as last told */
    int pct = total ? (int)((unsigned long long)done * 100 / total) : 0;
    if (pct > 100)
        pct = 100;
    if (!done)                          /* (a download begins: the bar empty again) */
        last = -1;
    if (pct != last) {
        last = pct;
        tell(pct, NULL);
    }
}

static void work(struct gui_task *t, void *arg)
{
    struct job *j = arg;
    working = t;
    switch (j->what) {
    case A_INSTALL: j->rc = pkg_install(j->name); break;
    case A_REMOVE: j->rc = pkg_remove(j->name); break;
    case A_UPGRADE: j->rc = pkg_upgrade_all(); break;
    case A_REFRESH: j->rc = pkg_reload(); break;
    }
    working = NULL;
}

/* ---- the window's thread */

/* The list from PKG's, the package chosen kept chosen (by its name, where its row has moved), else the first. */
static void fill(void)
{
    int i, n = pkg_count(), r = gui_list_get(list), at = -1;
    char was[16] = "";
    if (r >= 0)
        snprintf(was, sizeof was, "%s", gui_list_cell(list, r, 0));
    gui_list_clear(list);
    for (i = 0; i < n; i++) {
        const char *cells[5];
        char inst[32];
        pkg_row(i, cells, inst, sizeof inst);
        if (was[0] && !strcmp(cells[0], was) && (at < 0 || i == r))
            at = i;
        cells[3] = GUI_T(cells[3]);             /* (where it is from: "local", "FreeDOS", "signed") */
        gui_list_add(list, cells, NULL, (void *)(size_t)i);
    }
    if (n)
        gui_list_set(list, at >= 0 ? at : 0);
}

static void busy(int on, int can_cancel)
{
    gui_progress_set(bar, 0, 100);
    gui_visible(bar, on);
    gui_visible(cancel, on);
    gui_enable(cancel, can_cancel);
}

static void start(int what);

static void job_done(struct gui_window *owner, void *arg, int cancelled)
{
    struct job *j = arg;
    int what = j->what, rc = j->rc, next = waiting;
    (void)owner;
    free(j);
    task = NULL;
    waiting = -1;
    if (closing) {                              /* (closed while it worked: now it goes) */
        gui_close(win);
        win = NULL, list = status = bar = cancel = NULL;
        return;
    }
    busy(0, 0);
    fill();
    if (what == A_REFRESH && rc == 0) {
        gui_set_text(status, GUI_T("Ready"));
        printf("PKG listed %d\n", pkg_count());
        fflush(stdout);
    }
    if (next >= 0 && !cancelled)
        start(next);
}

/* A piece of work begun (Install and Remove: for the package chosen now), or, while one runs, to come after it. */
static void start(int what)
{
    static const char *const doing[] = { GUI_N("Installing %s..."), GUI_N("Removing %s..."), GUI_N("Upgrading..."),
                                         GUI_N("Reading the sources...") };
    struct job *j;
    char text[80];
    int r;
    if (closing)
        return;
    if (task) {
        waiting = what;
        return;
    }
    r = gui_list_get(list);
    if ((what == A_INSTALL || what == A_REMOVE) && r < 0)
        return;
    if (!(j = calloc(1, sizeof *j)))
        return;
    j->what = what;
    if (r >= 0)
        snprintf(j->name, sizeof j->name, "%s", gui_list_cell(list, r, 0));
    snprintf(text, sizeof text, GUI_T(doing[what]), j->name);
    gui_set_text(status, text);
    busy(1, what != A_REMOVE);
    if (!(task = gui_task_start(win, NULL, work, j, job_done, 0))) {
        work(NULL, j);                          /* (no threads to be had: done here, the window still meanwhile) */
        job_done(win, j, 0);
    }
}

static void act(struct gui_widget *w, int what)
{
    if (what == GUI_ON_CLICK)                   /* (which button: its id, A_) */
        start(w->id);
}

static void cancel_click(struct gui_widget *w, int what)
{
    (void)w;
    if (what != GUI_ON_CLICK || !task)
        return;
    gui_task_cancel(task);
    waiting = -1;
    gui_set_text(status, GUI_T("Cancelling..."));
    gui_enable(cancel, 0);
}

static void on_close(struct gui_window *w)
{
    int i;
    if (!task) {
        gui_close(w);
        win = NULL, list = status = bar = cancel = NULL;
        return;
    }
    if (closing)
        return;
    closing = 1;                                /* (the work told to stop; job_done closes the window) */
    waiting = -1;
    gui_task_cancel(task);
    gui_set_text(status, GUI_T("Cancelling..."));
    for (i = 0; i < 4; i++)
        gui_enable(button[i], 0);
    gui_enable(cancel, 0);
}

int pkg_window(int argc, char **argv)
{
    struct gui_widget *box, *row;
    if (gui_init(argc, argv) != 0) {
        printf("PKG no GLOS\n");
        return 1;
    }
    win = gui_window(GUI_T("Packages"), 580, 300, 0);
    gui_window_icon(win, "app-pkg");
    win->on_close = on_close;
    box = gui_vbox(win->root, -1, 6);
    gui_grow(box, 1);
    list = gui_list(box, 5, heads, widths);
    gui_grow(list, 1);
    row = gui_hbox(box, -1, 0);
    button[A_INSTALL] = gui_button(row, GUI_T("&Install"), act, A_INSTALL);
    button[A_REMOVE] = gui_button(row, GUI_T("&Remove"), act, A_REMOVE);
    button[A_UPGRADE] = gui_button(row, GUI_T("&Upgrade All"), act, A_UPGRADE);
    gui_space(row, 0, 0);
    bar = gui_progress(row, 100);
    gui_size(bar, 100, 0);
    cancel = gui_button(row, GUI_T("Cancel"), cancel_click, 0);
    cancel->flags |= GUI_CANCEL;
    button[A_REFRESH] = gui_button(row, GUI_T("Re&fresh"), act, A_REFRESH);
    status = gui_status(win);
    busy(0, 0);
    gui_show(win, 1);
    win->focus = list;
    start(A_REFRESH);
    gui_run();
    if (task) {                                 /* (GLOS ended the app while it worked: the work stopped first) */
        closing = 1;
        gui_task_cancel(task);
        while (task)
            gui_step(0xFFFFFFFFu);
    }
    printf("PKG end\n");
    return 0;
}
