/* The Terminal's SFTP pane (rpane.h). One piece of work at a time on a worker's thread (connect, list, fetch, send,
 * rename, delete, make a folder): the connection is only ever that thread's. What the user is asked (a password, a
 * key's passphrase) is put on the window's thread while the work waits, naming the user, the computer, its port
 * and its key, and whom it is for. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <glos/glos.h>
#include <glos/gui.h>
#include "rpane.h"
#include "remote.h"
#include "arc.h"

struct ent {
    char name[256];
    unsigned long long size;
    unsigned long mtime;
    int dir;
};

struct rpane {
    struct gui_window *win;
    struct gui_widget *box, *path, *list, *status, *cancel;
    struct gui_menu *menu;
    struct gui_model model;
    char keys[260], host[80], user[64], key[260], pin[64], for_whom[80];
    unsigned port;
    struct remote *r;                   /* (the worker's alone) */
    struct gui_task *task;              /* the work under way, or NULL */
    char cwd[520], follow[520];
    int following, gone;
    struct ent *ents;
    int n;
    char cells[3][64];
    char (*queue)[260];                 /* (2026-12-14) files dropped on it from this PC, sent one after another */
    int nq, qi;
};

/* ---- what the work asks the user, on the window's thread */

struct ask {
    struct rpane *p;
    int again, answer;
    const char *user, *host;
    char *out;
    unsigned room;
    glos_handle sig;
};

static void ask_ui(void *data)
{
    struct ask *a = data;
    char t[600];
    snprintf(t, sizeof t, a->again ? GUI_T("That was not it. The password of %s on %s (port %u, key %s), for %s:")
             : GUI_T("The password of %s on %s (port %u, key %s), for %s:"), a->user, a->host, a->p->port,
             a->p->pin[0] ? a->p->pin : GUI_T("not pinned"), a->p->for_whom);
    a->out[0] = 0;
    a->answer = gui_ask_secret(a->p->win, GUI_T("Password"), t, a->out, (int)a->room);
    glos_signal_set(a->sig, 1);
}

static int ask_host(void *ctx, const char *host, const char *fingerprint)
{
    struct rpane *p = ctx;
    (void)host, (void)fingerprint;
    return p->pin[0] != 0;              /* (pinned: never asked, remote.c checks it; else refused: the pane connects
                                           only where SSH.EXE has been, whose known hosts it shares) */
}

static int ask_password(void *ctx, const char *user, const char *host, int again, char *out, unsigned room)
{
    struct rpane *p = ctx;
    struct ask a;
    int which;
    memset(&a, 0, sizeof a);
    a.p = p, a.again = again, a.user = user, a.host = host, a.out = out, a.room = room;
    if (!p->task || !(a.sig = glos_signal(0)))
        return 0;
    printf("RPANE password %s\n", again ? "again" : "asked");
    fflush(stdout);
    gui_task_post(p->task, ask_ui, &a);
    glos_wait(&a.sig, 1, 0xFFFFFFFFu, &which);
    glos_close(a.sig);
    return a.answer;
}

static const struct remote_ui ui = { ask_host, ask_password };

/* ---- the list */

static int m_count(void *ctx) { return ((struct rpane *)ctx)->n; }

static void m_row(void *ctx, int row, struct gui_vrow *out)
{
    struct rpane *p = ctx;
    const struct ent *e = &p->ents[row];
    struct tm *tm;
    time_t t = (time_t)e->mtime;
    out->cell[0] = e->name;
    if (e->dir)
        snprintf(p->cells[0], sizeof p->cells[0], "%s", GUI_T("Folder"));
    else if (e->size < 10240)
        snprintf(p->cells[0], sizeof p->cells[0], "%llu B", e->size);
    else
        snprintf(p->cells[0], sizeof p->cells[0], "%llu KB", (e->size + 1023) / 1024);
    tm = gmtime(&t);
    if (tm)
        strftime(p->cells[1], sizeof p->cells[1], "%Y-%m-%d %H:%M", tm);
    else
        p->cells[1][0] = 0;
    out->cell[1] = p->cells[0], out->cell[2] = p->cells[1];
    out->icon = gui_icon(e->dir ? "folder" : "file", 0);
    out->id = (unsigned long)row + 1;
}

static int by_name(const void *a, const void *b)
{
    const struct ent *x = a, *y = b;
    if (x->dir != y->dir)
        return y->dir - x->dir;         /* (folders first) */
    return strcmp(x->name, y->name);
}

static void say(struct rpane *p, const char *text)
{
    gui_set_text(p->status, text);
    printf("RPANE %s\n", text);
    fflush(stdout);
}

/* ---- the work */

enum { W_CONNECT, W_LIST, W_GET, W_PUT, W_RENAME, W_DELETE, W_MKDIR };

struct work {
    struct rpane *p;
    int what, err, dir;
    char a[520], b[520], why[200], saved[80];
    struct ent *ents;
    int n, room;
};

static int gather(void *ctx, const struct remote_entry *e)
{
    struct work *w = ctx;
    if (w->n == w->room) {
        struct ent *m = realloc(w->ents, (size_t)(w->room ? w->room * 2 : 64) * sizeof *m);
        if (!m)
            return 1;
        w->ents = m, w->room = w->room ? w->room * 2 : 64;
    }
    memset(&w->ents[w->n], 0, sizeof w->ents[0]);
    snprintf(w->ents[w->n].name, sizeof w->ents[0].name, "%s", e->name);
    w->ents[w->n].size = e->size, w->ents[w->n].mtime = e->mtime, w->ents[w->n].dir = e->dir;
    w->n++;
    return 0;
}

static void progress(void *ctx, unsigned long long done, unsigned long long total)
{
    struct work *w = ctx;
    if (w->p->task)
        gui_task_progress(w->p->task, (int)(done >> 10), (int)(total >> 10), NULL);
}

static void work_fn(struct gui_task *t, void *arg)
{
    struct work *w = arg;
    struct rpane *p = w->p;
    (void)t;
    w->err = 0;
    switch (w->what) {
    case W_CONNECT:
        p->r = remote_open_pinned(p->host, p->port, p->user, p->keys, p->key[0] ? p->key : NULL, p->pin, &ui, p, &w->err,
                                  w->why, sizeof w->why);
        if (!p->r)
            return;
        snprintf(w->a, sizeof w->a, "%s", p->follow[0] ? p->follow : remote_home(p->r));   /* (its first folder listed) */
        /* fall through */
    case W_LIST:
        if (!p->r || (w->err = remote_list(p->r, w->a, gather, w)) != REMOTE_OK)
            snprintf(w->why, sizeof w->why, "%s", p->r ? remote_error(w->err) : "");
        break;
    case W_GET:
        w->err = remote_get(p->r, w->a, w->b, progress, w);
        break;
    case W_PUT:
        w->err = remote_put(p->r, w->a, w->b, progress, w);
        break;
    case W_RENAME:
        w->err = remote_rename(p->r, w->a, w->b);
        break;
    case W_DELETE:
        w->err = remote_remove(p->r, w->a, w->dir);
        break;
    case W_MKDIR:
        w->err = remote_mkdir(p->r, w->a);
        break;
    }
    if (w->err && !w->why[0])
        snprintf(w->why, sizeof w->why, "%s", remote_error(w->err));
}

static void start(struct rpane *p, struct work *w);
static void list(struct rpane *p, const char *dir);
static struct work *work(int what);
static void join(char *out, size_t room, const char *dir, const char *name);

static void work_done(struct gui_window *owner, void *arg, int cancelled)
{
    struct work *w = arg;
    struct rpane *p = w->p;
    char t[700];
    (void)owner;
    p->task = NULL;
    if (p->gone) {                              /* (freed while it ran: what is left goes now) */
        if (p->r)
            remote_close(p->r);
        free(w->ents), free(p->ents), free(p->queue), free(p);
        free(w);
        return;
    }
    gui_visible(p->cancel, 0);
    if (cancelled) {
        say(p, GUI_T("Cancelled."));
    } else if (w->err) {
        snprintf(t, sizeof t, w->what == W_CONNECT ? GUI_T("Not connected to %s: %s") : GUI_T("%s: %s"),
                 w->what == W_CONNECT ? p->host : w->a, w->why);
        say(p, t);
    } else if (w->what == W_CONNECT || w->what == W_LIST) {
        free(p->ents);
        p->ents = w->ents, p->n = w->n, w->ents = NULL;
        qsort(p->ents, (size_t)p->n, sizeof *p->ents, by_name);
        snprintf(p->cwd, sizeof p->cwd, "%s", w->a);
        gui_set_text(p->path, p->cwd);
        gui_vlist_changed(p->list);
        snprintf(t, sizeof t, GUI_T("%s: %d items"), p->cwd, p->n);
        say(p, t);
    } else if (w->what == W_PUT && p->qi < p->nq) {      /* (the next file dropped on it) */
        struct work *next = work(W_PUT);
        const char *b = strrchr(p->queue[p->qi], '\\');
        if (next) {
            snprintf(next->a, sizeof next->a, "%s", p->queue[p->qi]);
            join(next->b, sizeof next->b, p->cwd, b ? b + 1 : p->queue[p->qi]);
        }
        p->qi++;
        free(w->ents);
        free(w);
        if (next)
            start(p, next);
        return;
    } else {
        if (w->what == W_PUT)
            p->nq = p->qi = 0;                  /* (the queue sent) */
        if (w->what == W_GET)
            snprintf(t, sizeof t, w->saved[0] ? GUI_T("Saved as %s (its name made one DOS can have).")
                     : GUI_T("Saved."), w->saved);
        else
            snprintf(t, sizeof t, "%s", GUI_T("Done."));
        say(p, t);
        if (w->what != W_GET)
            list(p, p->cwd);                    /* (what the folder has now) */
    }
    free(w->ents);
    free(w);
}

static void start(struct rpane *p, struct work *w)
{
    if (p->task || (w->what != W_CONNECT && !p->r)) {
        say(p, p->task ? GUI_T("Still busy with the last thing.") : GUI_T("Not connected."));
        free(w);
        return;
    }
    w->p = p;
    p->task = gui_task_start(p->win, GUI_T("Files pane"), work_fn, w, work_done, 0);
    if (!p->task) {
        say(p, GUI_T("No thread for the work."));
        free(w);
        return;
    }
    gui_visible(p->cancel, 1);
}

static struct work *work(int what)
{
    struct work *w = calloc(1, sizeof *w);
    if (w)
        w->what = what;
    return w;
}

static void list(struct rpane *p, const char *dir)
{
    struct work *w = work(W_LIST);
    if (!w)
        return;
    snprintf(w->a, sizeof w->a, "%s", dir);
    start(p, w);
}

/* ---- the user's */

enum { C_UP = RPANE_CMD, C_HOME, C_REFRESH, C_CANCEL, C_DOWNLOAD, C_UPLOAD, C_RENAME, C_DELETE, C_MKDIR, C_COPY,
       C_LAST };

static void join(char *out, size_t room, const char *dir, const char *name)
{
    size_t n = strlen(dir);
    snprintf(out, room, "%s%s%s", dir, n && dir[n - 1] == '/' ? "" : "/", name);
}

static const struct ent *chosen(struct rpane *p)
{
    int i = gui_vlist_get(p->list);
    return i >= 0 && i < p->n ? &p->ents[i] : NULL;
}

static void act(struct rpane *p, int id)
{
    const struct ent *e = chosen(p);
    struct work *w;
    char t[600];
    switch (id) {
    case C_UP: {
        char d[520], *s;
        snprintf(d, sizeof d, "%s", p->cwd);
        if ((s = strrchr(d, '/')) != NULL)
            *(s == d ? s + 1 : s) = 0;
        p->following = 0;
        list(p, d[0] ? d : "/");
        return;
    }
    case C_HOME:
        p->following = 1;               /* (following the shell again, where it says its folder) */
        list(p, p->follow[0] ? p->follow : p->r ? remote_home(p->r) : "/");
        return;
    case C_REFRESH:
        list(p, p->cwd);
        return;
    case C_CANCEL:
        if (p->task)
            gui_task_cancel(p->task);
        return;
    case C_DOWNLOAD: {
        char local[260], dos[13];
        if (!e || e->dir || !(w = work(W_GET)))
            return;
        arc_dos_part(e->name, (unsigned)strlen(e->name), 0, dos);  /* (DOS's devices and the like made a file's
                                                   name: GLOS's review) */
        snprintf(local, sizeof local, "%s", dos);
        if (!gui_file_dialog(p->win, GUI_T("Download to"), 1, local, (int)sizeof local)) {
            free(w);
            return;
        }
        join(w->a, sizeof w->a, p->cwd, e->name);
        snprintf(w->b, sizeof w->b, "%s", local);
        if (strcmp(dos, e->name))
            snprintf(w->saved, sizeof w->saved, "%s", dos);
        start(p, w);
        return;
    }
    case C_UPLOAD: {
        char local[260] = "";
        const char *b;
        if (!gui_file_dialog(p->win, GUI_T("Upload"), 0, local, (int)sizeof local) || !(w = work(W_PUT)))
            return;
        b = strrchr(local, '\\') ? strrchr(local, '\\') + 1 : local;
        snprintf(w->a, sizeof w->a, "%s", local);
        join(w->b, sizeof w->b, p->cwd, b);
        start(p, w);
        return;
    }
    case C_RENAME: {
        char name[256];
        if (!e)
            return;
        snprintf(name, sizeof name, "%s", e->name);
        if (!gui_ask(p->win, GUI_T("Rename"), GUI_T("Its new name:"), name, (int)sizeof name) || !name[0]
            || strchr(name, '/') || !(w = work(W_RENAME)))
            return;
        join(w->a, sizeof w->a, p->cwd, e->name);
        join(w->b, sizeof w->b, p->cwd, name);
        start(p, w);
        return;
    }
    case C_DELETE:
        if (!e)
            return;
        snprintf(t, sizeof t, e->dir ? GUI_T("Delete the folder %s on %s? (Only an empty folder can be deleted.)")
                 : GUI_T("Delete %s on %s?"), e->name, p->host);
        if (gui_message(p->win, GUI_T("Delete"), t, GUI_MB_YESNO) != GUI_YES || !(w = work(W_DELETE)))
            return;
        join(w->a, sizeof w->a, p->cwd, e->name);
        w->dir = e->dir;
        start(p, w);
        return;
    case C_MKDIR: {
        char name[256] = "";
        if (!gui_ask(p->win, GUI_T("New folder"), GUI_T("Its name:"), name, (int)sizeof name) || !name[0]
            || strchr(name, '/') || !(w = work(W_MKDIR)))
            return;
        join(w->a, sizeof w->a, p->cwd, name);
        start(p, w);
        return;
    }
    case C_COPY: {                              /* (the far side's path, for typing into its shell) */
        char path[600];
        glos_handle c;
        join(path, sizeof path, p->cwd, e ? e->name : "");
        if ((c = gui_clip_start()) != 0) {
            gui_clip_put_text(c, path, strlen(path));
            gui_clip_done(c);
        }
        return;
    }
    }
}

static void on_button(struct gui_widget *w, int what) { (void)what; act(w->user, w->id); }  /* (its id: the button's) */

static void on_list(struct gui_widget *w, int what)
{
    struct rpane *p = w->user;
    const struct ent *e;
    char d[520];
    if (what == GUI_ON_ACTIVATE && (e = chosen(p)) && e->dir) {
        join(d, sizeof d, p->cwd, e->name);
        p->following = 0;
        list(p, d);
    }
}

static void on_path(struct gui_widget *w, int what)
{
    struct rpane *p = w->user;
    if (what == GUI_ON_ACTIVATE && gui_get_text(w)[0] == '/') {
        p->following = 0;
        list(p, gui_get_text(w));
    }
}

/* ---- dragging (2026-12-14, the owner's: between Files and the pane): a drop of this PC's files sends them into
   the folder shown, one after another; a drag of the chosen thing offers its sftp:// address ("sftp-urls", a line
   each, as Files' remote folders have them), which Files fetches into a folder (its names made DOS's). */
static unsigned sftp_urls(void)
{
    static unsigned f;
    if (!f)
        f = glos_clip_format("sftp-urls");
    return f;
}

static int drag_offer(struct gui_widget *w, glos_handle t)
{
    struct rpane *p = w->user;
    const struct ent *e = chosen(p);
    char url[700], port[16] = "", path[600];
    if (!p || !p->r || !e || !sftp_urls())
        return -1;
    if (p->port != 22)
        snprintf(port, sizeof port, ":%u", p->port);
    join(path, sizeof path, p->cwd, e->name);
    snprintf(url, sizeof url, "sftp://%s%s%s%s%s\n", p->user, p->user[0] ? "@" : "", p->host, port, path);
    if (gui_clip_put(t, sftp_urls(), url, strlen(url)) != 0)
        return -1;
    gui_clip_put_text(t, url, strlen(url));
    printf("RPANE drag %s", url);
    fflush(stdout);
    return 0;
}

static void drop_in(struct gui_widget *w, int where, glos_handle data, unsigned effect)
{
    struct rpane *p = w->user;
    size_t len = 0, at;
    char *b = gui_drop_read(data, GLOS_CLIP_FILES, &len);
    int n = 0;
    (void)where, (void)effect;
    glos_close(data);
    if (!b || !p || gui_drag_from() == w) {
        free(b);
        return;
    }
    if (p->task || !p->r) {
        say(p, p->task ? GUI_T("Still busy with the last thing.") : GUI_T("Not connected."));
        free(b);
        return;
    }
    free(p->queue);
    if (!(p->queue = malloc(64 * sizeof *p->queue))) {
        free(b);
        return;
    }
    for (at = 0; at < len && n < 64; at += strlen(b + at) + 1)
        if (b[at] && !gui_is_dir(b + at))       /* (files: a folder isn't sent whole) */
            snprintf(p->queue[n++], sizeof p->queue[0], "%s", b + at);
    free(b);
    p->nq = n, p->qi = 0;
    printf("RPANE dropped %d\n", n);
    fflush(stdout);
    if (n) {
        struct work *w0 = work(W_PUT);
        const char *base = strrchr(p->queue[0], '\\');
        if (!w0)
            return;
        snprintf(w0->a, sizeof w0->a, "%s", p->queue[0]);
        join(w0->b, sizeof w0->b, p->cwd, base ? base + 1 : p->queue[0]);
        p->qi = 1;
        start(p, w0);
    }
}

/* ---- the pane */

static void *open_here(const char *path, const char *mode) { return gui_fopen(path, mode); }    /* (this PC's files:
                                           the toolkit's way, which the host's tests map to their folders) */

struct rpane *rpane_new(struct gui_widget *box, struct gui_window *win, const char *keys)
{
    static const char *const heads[3] = { "Name", "Size", "Changed" };
    static const int widths[3] = { 126, 62, 0 };
    struct rpane *p = calloc(1, sizeof *p);
    struct gui_widget *row;
    if (!p)
        return NULL;
    p->win = win, p->box = box, p->following = 1;
    remote_files(open_here);
    snprintf(p->keys, sizeof p->keys, "%s", keys);
    p->model.count = m_count, p->model.row = m_row, p->model.ctx = p;
    row = gui_hbox(box, 2, 0);
    gui_button(row, GUI_T("Up"), on_button, C_UP)->user = p;
    gui_button(row, GUI_T("Home"), on_button, C_HOME)->user = p;
    gui_button(row, GUI_T("Refresh"), on_button, C_REFRESH)->user = p;
    p->path = gui_field(box, 24);
    p->path->user = p;
    gui_on(p->path, on_path, 0);
    p->list = gui_vlist(box, 3, heads, widths, &p->model);
    p->list->user = p;
    gui_grow(p->list, 1);
    gui_on(p->list, on_list, 0);
    {
        static const unsigned files[1] = { GLOS_CLIP_FILES };
        gui_drag_source(p->list, GLOS_DND_COPY, drag_offer, NULL);
        gui_drop_target(p->list, files, 1, GLOS_DND_COPY, drop_in);
    }
    row = gui_hbox(box, 2, 0);
    gui_button(row, GUI_T("Download..."), on_button, C_DOWNLOAD)->user = p;
    gui_button(row, GUI_T("Upload..."), on_button, C_UPLOAD)->user = p;
    p->cancel = gui_button(row, GUI_T("Cancel"), on_button, C_CANCEL);
    p->cancel->user = p;
    gui_visible(p->cancel, 0);
    p->status = gui_label(box, GUI_T("Not connected."));
    if ((p->menu = gui_menu_new()) != NULL) {
        gui_menu_item(p->menu, GUI_T("&Download..."), C_DOWNLOAD, NULL);
        gui_menu_item(p->menu, GUI_T("&Rename..."), C_RENAME, "F2");
        gui_menu_item(p->menu, GUI_T("De&lete"), C_DELETE, "Del");
        gui_menu_sep(p->menu);
        gui_menu_item(p->menu, GUI_T("&New folder..."), C_MKDIR, NULL);
        gui_menu_item(p->menu, GUI_T("&Copy path"), C_COPY, NULL);
        gui_context(p->list, p->menu);          /* (its commands come to the window: rpane_command) */
    }
    return p;
}

int rpane_command(struct rpane *p, int id)
{
    if (!p || id < RPANE_CMD || id >= C_LAST)
        return 0;
    act(p, id);
    return 1;
}

void rpane_connect(struct rpane *p, const char *host, unsigned port, const char *user, const char *key, const char *pin,
                   const char *for_whom)
{
    struct work *w;
    char t[200];
    if (!p || p->r || p->task || !(w = work(W_CONNECT)))
        return;
    snprintf(p->host, sizeof p->host, "%s", host);
    snprintf(p->user, sizeof p->user, "%s", user);
    snprintf(p->key, sizeof p->key, "%s", key ? key : "");
    snprintf(p->pin, sizeof p->pin, "%s", pin ? pin : "");
    snprintf(p->for_whom, sizeof p->for_whom, "%s", for_whom);
    p->port = port ? port : 22;
    snprintf(t, sizeof t, GUI_T("Connecting to %s..."), host);
    say(p, t);
    start(p, w);
}

void rpane_follow(struct rpane *p, const char *path)
{
    if (!p || !path || path[0] != '/')
        return;
    snprintf(p->follow, sizeof p->follow, "%s", path);
    if (p->following && p->r && strcmp(path, p->cwd))
        list(p, path);                          /* (a listing only: nothing fetched or opened by it) */
}

int rpane_connected(const struct rpane *p) { return p && p->r; }

void rpane_free(struct rpane *p)
{
    if (!p)
        return;
    if (p->menu)
        gui_menu_free(p->menu);
    if (p->task) {                              /* (its work ends first: work_done frees the rest) */
        p->gone = 1;
        gui_task_cancel(p->task);
        return;
    }
    if (p->r)
        remote_close(p->r);
    free(p->ents);
    free(p->queue);
    free(p);
}
