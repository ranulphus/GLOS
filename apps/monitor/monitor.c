/* MONITOR: what GLOS is doing (PRD §10.6; docs/milestones-m9.md step G), from SYS's STAT and PROGRAMS, again every
 * second; growing into the task manager of docs/v1/apps/task-manager.md (its "As built" says how far):
 *
 *   Programs      the apps and the jobs: the processor's share each has now (over the last look's second) and the
 *                 time each has had, its memory and windows, sorted by any column (its head pressed, again: the
 *                 other way); End ends one (SYS's KILL); Switch To puts its window in front, with the keyboard
 *                 (Enter too); Details shows its figures. The three are a row's context menu as well.
 *                 Ctrl+Alt+Del's task list (MONITOR -tasks).
 *   Performance   the processor's use and the network's frames in and out, over the last minute (a point a
 *                 second) or the last hour (a point each ten seconds); memory in its parts: GLOS's own image, its
 *                 heap, the programs', the disk cache's (given back the moment anything needs it), free
 *   System        GLOS, the machine, the screen, the sound, the network
 *   Log           GLOS's log, followed as it grows: every line or the warnings, those with a word; Find, Copy
 *                 (monlog.c)
 *   Services      the background apps ([services] run): each one's state and how often it was started again; Stop
 *                 and Start (the shell's SERVICES, run for it)
 *   Windows       the apps' windows, front to back: each one's program, its state and size; Go To puts one in
 *                 front, with the keyboard
 *   Startup       the programs started with the desktop ([desktop] start), each ticked or not (monstart.c)
 *   Devices       the PCI functions and who keeps each, the parallel ports and their printers (mondev.c)
 *
 * "MONITOR ..." lines on stdout (the suite's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "monitor.h"

#define SAMPLES 60                      /* the last minute: a point a second */
#define HOUR_POINTS 360                 /* the last hour: a point ... */
#define HOUR_STEP 10000                 /* ... each ten seconds */

enum { T_PROGRAMS, T_PERFORMANCE, T_SYSTEM, T_LOG, T_SERVICES, T_WINDOWS, T_STARTUP, T_DEVICES };
enum { C_SWITCH = 1, C_END, C_DETAILS };        /* (a program's context menu: the window's commands) */

static struct gui_window *win;
static struct gui_widget *tabs, *list, *status;
static struct gui_menu *prog_menu;
static struct gui_widget *cpu_graph[2], *net_graph[2], *mem_view, *mem_text, *net_text;  /* (the minute's, the hour's) */
static struct gui_widget *sysval[12];
static struct gui_widget *svc_list, *svc_note;
static char svc_name[16][16];                   /* the services listed, by row */
static int nsvc;
static struct gui_widget *win_list;
static unsigned win_ids[32];
static char win_titles[32][64];
static int nwins;
static struct glos_sys_system sys, last;
static struct glos_sys_memory mem;
static struct glos_version ver;
static int have_last;
static struct { unsigned at, busy, idle, rx, tx; int have; } hour0;    /* where the hour's point being gathered began */
static struct glos_program progs[96];
static unsigned shares[96];                     /* each program's share of the processor now (its place in progs) */
static unsigned nprogs;                         /* (how many progs has) */
static int napps;
static char seen[32][16];                       /* the programs it has said it saw (stdout, for the suite) */
static int nseen;

static const char *const kinds[] = { GUI_N("App"), GUI_N("Job") };
static const char *const job_states[] = { GUI_N("Waiting"), GUI_N("Running"), GUI_N("Full-screen"), GUI_N("App"),
    GUI_N("Done") };

static void line_text(char *b, size_t room, unsigned kb)
{
    if (kb >= 10240)
        snprintf(b, room, GUI_T("%u MB"), kb / 1024);
    else
        snprintf(b, room, GUI_T("%u KB"), kb);
}

/* ---- Programs */

static const char *state_text(const struct glos_program *a)
{
    return a->kind == GLOS_PROG_JOB ? GUI_T(job_states[a->state < 5 ? a->state : 4])
                                    : a->state ? GUI_T("Paused") : GUI_T("Running");
}

/* The list's order: by a column's figures (a head pressed; the toolkit sorts the rows by this), else GLOS's own
   (col -1). Rows that are the same by the column keep GLOS's order. */
static int by_column(struct gui_widget *w, int ra, int rb, int col)
{
    size_t ia = (size_t)gui_list_user(w, ra), ib = (size_t)gui_list_user(w, rb);
    const struct glos_program *a = &progs[ia], *b = &progs[ib];
    unsigned x, y;
    switch (col) {
    case 0: return strcmp(a->name, b->name);
    case 1: x = a->kind, y = b->kind; break;
    case 2: x = a->id, y = b->id; break;
    case 3: x = shares[ia], y = shares[ib]; break;
    case 4: x = a->busy_ms, y = b->busy_ms; break;
    case 5: x = a->mem_kb, y = b->mem_kb; break;
    case 6: x = a->windows, y = b->windows; break;
    case 7: return strcmp(state_text(a), state_text(b));
    default: x = (unsigned)ia, y = (unsigned)ib; break;
    }
    return (x > y) - (x < y);
}

/* What each app had of the processor at the last look, for its share since (a look within half a second of the
   last one, a tab's change, shows the shares again as they were). */
static struct { unsigned id, busy, share; } was[96];
static int nwas;
static unsigned was_at;

static void fill_programs(void)
{
    int o, r = gui_list_get(list), k;
    unsigned n = 0, now = glos_ticks(), dt = now - was_at, keep_kind = 2, keep_id = 0;
    int again = was_at && dt < 500;
    if (r >= 0) {                               /* (the one chosen stays chosen, wherever it is now) */
        keep_kind = progs[(size_t)gui_list_user(list, r)].kind;
        keep_id = progs[(size_t)gui_list_user(list, r)].id;
    }
    r = glos_programs(progs, sizeof progs, &n);
    if (r != 0 && r != GLOS_E_ROOM)
        n = 0;
    nprogs = n < 96 ? n : 96;
    gui_list_clear(list);
    napps = 0;
    for (o = 0; o < (int)n; o++) {
        const struct glos_program *a = &progs[o];
        char id[12], use[8], cpu[16], mem_t[16], wins[8], state[16];
        const char *cells[8];
        unsigned share = 0;
        shares[o] = 0;
        if (a->kind == GLOS_PROG_JOB && a->state == GLOS_JS_APP)
            continue;                           /* (a job whose program is an app: the app's row is it) */
        use[0] = 0;
        if (a->kind != GLOS_PROG_JOB) {
            for (k = 0; k < nwas && was[k].id != a->id; k++)
                ;
            if (k < nwas)
                share = again ? was[k].share : was_at && dt && a->busy_ms >= was[k].busy
                                                   ? (a->busy_ms - was[k].busy) * 100 / dt : 0;
            if (share > 100)
                share = 100;
            snprintf(use, sizeof use, "%u%%", share);
        }
        snprintf(id, sizeof id, "%u", a->id);
        snprintf(cpu, sizeof cpu, "%u.%u s", a->busy_ms / 1000, a->busy_ms % 1000 / 100);
        line_text(mem_t, sizeof mem_t, a->mem_kb);
        snprintf(wins, sizeof wins, "%u", a->windows);
        snprintf(state, sizeof state, "%s", state_text(a));
        cells[0] = a->name, cells[1] = GUI_T(kinds[a->kind == GLOS_PROG_JOB]), cells[2] = id, cells[3] = use;
        cells[4] = cpu, cells[5] = mem_t, cells[6] = wins, cells[7] = state;
        gui_list_add(list, cells, NULL, (void *)(size_t)o);
        napps++;
        shares[o] = share;
        for (k = 0; k < nseen && strcmp(seen[k], a->name); k++)
            ;
        if (k == nseen && nseen < 32) {
            snprintf(seen[nseen++], sizeof *seen, "%s", a->name);
            printf("MONITOR has %s\n", a->name);
            fflush(stdout);
        }
    }
    gui_list_resort(list);                      /* (by the column chosen, if one is) */
    for (r = 0; r < napps; r++)
        if (progs[(size_t)gui_list_user(list, r)].kind == keep_kind && progs[(size_t)gui_list_user(list, r)].id == keep_id)
            gui_list_set(list, r);
    if (!again) {                               /* what each has had by now, for the next look */
        nwas = 0;
        for (o = 0; o < (int)n && nwas < 96; o++)
            if (progs[o].kind != GLOS_PROG_JOB)
                was[nwas].id = progs[o].id, was[nwas].busy = progs[o].busy_ms, was[nwas++].share = shares[o];
        was_at = now ? now : 1;
    }
}

/* The program chosen in the list (a copy: the list is filled again while a question is up): 0, or -1 if none. */
static int chosen_program(struct glos_program *a, unsigned *share)
{
    int r = gui_list_get(list);
    if (r < 0)
        return -1;
    *a = progs[(size_t)gui_list_user(list, r)];
    if (share)
        *share = shares[(size_t)gui_list_user(list, r)];
    return 0;
}

static void end_task(struct gui_widget *w, int what)
{
    struct glos_program a;
    char q[120];
    (void)w, (void)what;
    if (chosen_program(&a, NULL) != 0)
        return;
    snprintf(q, sizeof q, GUI_T("End %s? What it hasn't saved is lost."), a.name);
    if (gui_message(win, GUI_T("End Program"), q, GUI_MB_YESNO) != GUI_YES)
        return;
    if (glos_sys_kill(a.kind == GLOS_PROG_JOB ? GLOS_KILL_JOB : GLOS_KILL_APP, a.id) != 0)
        gui_message(win, GUI_T("End Program"), GUI_T("It couldn't be ended."), GUI_MB_OK);
    else
        printf("MONITOR ended %s\n", a.name);
    fflush(stdout);
    fill_programs();
}

/* Switch To: the chosen program's window (its first, front to back) in front, with the keyboard. */
static void switch_to(struct gui_widget *w, int what)
{
    static struct glos_win_info wins[8];
    struct glos_program a;
    unsigned n = 0;
    char t[96];
    (void)w, (void)what;
    if (chosen_program(&a, NULL) != 0)
        return;
    memset(wins, 0, sizeof wins);
    if (a.kind == GLOS_PROG_JOB || (glos_windows(a.id, wins, 8, &n) != 0 && glos_error() != GLOS_E_ROOM) || !n) {
        snprintf(t, sizeof t, GUI_T("%s has no window to switch to."), a.name);
        gui_set_text(status, t);
        return;
    }
    if (glos_focus_id(wins[0].id) != 0) {
        gui_message(win, GUI_T("Switch To"), GUI_T("GLOS couldn't bring its window forward."), GUI_MB_OK);
        return;
    }
    printf("MONITOR switched %s\n", a.name);
    fflush(stdout);
}

static void details_ok(struct gui_widget *w, int what)
{
    (void)what;
    gui_end_modal(w->win, GUI_OK);
}

/* Details: the chosen program's figures, as they were when asked for, in a dialog of their own. */
static void details(struct gui_widget *w, int what)
{
    static struct glos_win_info wins[4];
    struct glos_program a;
    struct gui_window *d;
    struct gui_widget *box, *form, *row;
    unsigned share = 0, n = 0, i;
    char t[10][80], by[24];
    const char *labels[10];
    int k = 0;
    (void)w, (void)what;
    if (chosen_program(&a, &share) != 0)
        return;
    snprintf(by, sizeof by, "%s", a.by ? "" : GUI_T("GLOS itself"));
    for (i = 0; a.by && i < nprogs; i++)
        if (progs[i].kind == GLOS_PROG_APP && progs[i].id == a.by)
            snprintf(by, sizeof by, "%s", progs[i].name);
    if (a.by && !by[0])
        snprintf(by, sizeof by, GUI_T("app %u (ended)"), a.by);
    labels[k] = GUI_T("Program:"), snprintf(t[k++], 80, "%s", a.name);
    labels[k] = GUI_T("Kind:"), snprintf(t[k++], 80, "%s", a.kind == GLOS_PROG_JOB ? GUI_T("a job (a DOS program)")
                                                                                  : GUI_T("an app"));
    labels[k] = a.kind == GLOS_PROG_JOB ? GUI_T("Job:") : GUI_T("Id:"), snprintf(t[k++], 80, "%u", a.id);
    labels[k] = GUI_T("Started by:"), snprintf(t[k++], 80, "%s", by);
    if (a.kind != GLOS_PROG_JOB && a.job)
        labels[k] = GUI_T("Began as:"), snprintf(t[k++], 80, GUI_T("job %u"), a.job);
    labels[k] = GUI_T("State:"), snprintf(t[k++], 80, "%s", state_text(&a));
    if (a.kind != GLOS_PROG_JOB) {
        char m[16];
        labels[k] = GUI_T("Processor:"), snprintf(t[k++], 80, GUI_T("%u.%u s in all, %u%% now"), a.busy_ms / 1000,
                                                    a.busy_ms % 1000 / 100, share);
        line_text(m, sizeof m, a.mem_kb);
        labels[k] = GUI_T("Memory:"), snprintf(t[k++], 80, "%s", m);
        memset(wins, 0, sizeof wins);
        if (glos_windows(a.id, wins, 4, &n) != 0 && glos_error() != GLOS_E_ROOM)
            n = 0;
        labels[k] = GUI_T("Windows:"), snprintf(t[k++], 80, "%u", a.windows);
    }
    d = gui_window(GUI_T("Program Details"), 300, 200, GUI_W_DIALOG);
    d->owner = win;
    box = gui_vbox(d->root, 8, 10);
    form = gui_form(box);
    for (i = 0; i < (unsigned)k; i++)
        gui_label(gui_row(form, labels[i], NULL), t[i]);
    for (i = 0; i < n && i < 4; i++)            /* (its windows' titles, front to back) */
        gui_label(gui_row(form, "", NULL), wins[i].title);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), details_ok, 0)->flags |= GUI_DEFAULT | GUI_CANCEL;
    printf("MONITOR details %s\n", a.name);
    fflush(stdout);
    gui_modal(d);
}

/* A program's context menu (the right button on its row, the Menu key): Switch To for an app alone. Enter, or a
   double click: Switch To. */
static void list_on(struct gui_widget *w, int what)
{
    struct glos_program a;
    int ok = chosen_program(&a, NULL) == 0;
    (void)w;
    if (what == GUI_ON_CONTEXT) {
        gui_menu_enable(prog_menu, C_SWITCH, ok && a.kind != GLOS_PROG_JOB);
        gui_menu_enable(prog_menu, C_END, ok);
        gui_menu_enable(prog_menu, C_DETAILS, ok);
    } else if (what == GUI_ON_ACTIVATE) {
        switch_to(NULL, 0);
    }
}

static void command(struct gui_window *w, int id)
{
    (void)w;
    if (id == C_SWITCH)
        switch_to(NULL, 0);
    else if (id == C_END)
        end_task(NULL, 0);
    else if (id == C_DETAILS)
        details(NULL, 0);
}

/* ---- Performance */

static int per_second(unsigned d, unsigned ms)
{
    return ms ? (int)(((unsigned long long)d * 1000 + ms / 2) / ms) : (int)d;
}

/* The hour's graphs: a point once ten seconds have passed since the last, the processor's use and the frames a
   second over those seconds. */
static void hour_point(void)
{
    unsigned dt = sys.uptime_ms - hour0.at;
    if (hour0.have && dt < HOUR_STEP)
        return;
    if (hour0.have) {
        unsigned b = sys.busy_ms - hour0.busy, i = sys.idle_ms - hour0.idle;
        int pct = b + i ? (int)((unsigned long long)b * 100 / (b + i)) : 0, fr[2];
        fr[0] = per_second(sys.net_rx - hour0.rx, dt), fr[1] = per_second(sys.net_tx - hour0.tx, dt);
        gui_graph_add(cpu_graph[1], &pct);
        gui_graph_add(net_graph[1], fr);
    }
    hour0.at = sys.uptime_ms, hour0.busy = sys.busy_ms, hour0.idle = sys.idle_ms;
    hour0.rx = sys.net_rx, hour0.tx = sys.net_tx, hour0.have = 1;
}

static void span_changed(struct gui_widget *w, int what)
{
    int h = gui_value(w) == 1, k;
    if (what != GUI_ON_SELECT)
        return;
    for (k = 0; k < 2; k++) {
        gui_visible(cpu_graph[k], k == h);
        gui_visible(net_graph[k], k == h);
    }
    printf("MONITOR span %s\n", h ? "hour" : "minute");
    fflush(stdout);
}

/* Memory in its parts: GLOS's image, its heap, the programs' (the rest of what is used), the disk cache's (of what
   is free: it gives its own back) and the free. */
static const struct { const char *name; unsigned rgb; } parts[5] = {
    { GUI_N("Kernel"), 0x9030B0u }, { GUI_N("Heap"), 0xD04020u }, { GUI_N("Programs"), 0x2060D0u },
    { GUI_N("Cache"), 0x20A040u }, { GUI_N("Free"), GFX_NONE } };

static void mem_parts(unsigned kb[5])
{
    unsigned used = mem.total_kb > mem.free_kb ? mem.total_kb - mem.free_kb : 0, own = mem.kernel_kb + mem.heap_kb;
    kb[0] = mem.kernel_kb, kb[1] = mem.heap_kb;
    kb[2] = used > own ? used - own : 0;
    kb[3] = mem.cache_kb < mem.free_kb ? mem.cache_kb : mem.free_kb;
    kb[4] = mem.free_kb - kb[3];
}

/* Under the bar, each part named with its size, as many to a line as fit the width w from x0 (drawn when s isn't
   NULL): the lines they take. */
static int mem_names(struct gfx_surface *s, int x0, int y, int w)
{
    struct gfx_rect sw;
    unsigned kb[5];
    int k, lx = x0, lines = 1;
    char t[48], v[16];
    mem_parts(kb);
    for (k = 0; k < 5; k++) {
        int iw;
        line_text(v, sizeof v, kb[k]);
        snprintf(t, sizeof t, "%s %s", GUI_T(parts[k].name), v);
        iw = 11 + gui_text_w(gui_font, t);
        if (lx > x0 && lx + iw > x0 + w)        /* (the large text, a narrow window: the rest on another line) */
            lx = x0, y += gui_font->height, lines++;
        if (s) {
            sw.x = lx, sw.y = y + (gui_font->height - 8) / 2, sw.w = 8, sw.h = 8;
            if (parts[k].rgb != GFX_NONE)
                gfx_fill(s, sw.x, sw.y, sw.w, sw.h, parts[k].rgb);
            else
                gui_draw_field(s, &sw, 1);
            gfx_text(s, lx + 11, y, gui_font, t, -1, GUI_TEXT);
        }
        lx += iw + 14;
    }
    return lines;
}

/* A bar of the parts, each in its colour (the free one the bar's own ground), and their names under it. */
static void mem_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct gfx_rect bar = w->r;
    unsigned kb[5], all;
    int k, x;
    mem_parts(kb);
    all = kb[0] + kb[1] + kb[2] + kb[3] + kb[4];
    bar.h = 14;
    gui_draw_field(s, &bar, 1);
    for (k = 0, x = bar.x + 1; k < 4 && all; k++) {
        int wk = (int)((unsigned long long)kb[k] * (unsigned)(bar.w - 2) / all);
        gfx_fill(s, x, bar.y + 1, wk, bar.h - 2, parts[k].rgb);
        x += wk;
    }
    mem_names(s, w->r.x, bar.y + bar.h + 3, w->r.w);
}

/* The bar's height and its names' lines, for the width it has now (a look each second: a theme's text, the window
   sized). */
static void mem_height(void)
{
    int h = 14 + 3 + mem_names(NULL, 0, 0, mem_view->r.w > 0 ? mem_view->r.w : 10000) * gui_font->height;
    if (mem_view->ph != h)
        gui_size(mem_view, 0, h);
}

/* ---- System */

static void fill_system(void)
{
    char t[12][64];
    unsigned up = sys.uptime_ms / 1000;
    int i;
    snprintf(t[0], 64, GUI_T("GLOS %s, its API %u.%u"), ver.build, ver.major, ver.minor);
    snprintf(t[1], 64, "%u:%02u:%02u", up / 3600, up / 60 % 60, up % 60);
    snprintf(t[2], 64, "%s", sys.cpu_family == 4 ? "486" : sys.cpu_family == 5 ? "Pentium" : "Pentium Pro or later");
    snprintf(t[3], 64, GUI_T("%u KB, %u KB free"), mem.total_kb, mem.free_kb);
    snprintf(t[4], 64, GUI_T("%u threads, %u apps, %u windows"), sys.threads, sys.apps, sys.windows);
    if (sys.screen_w)
        snprintf(t[5], 64, GUI_T("%ux%u, %u bits, %s%s"), sys.screen_w, sys.screen_h, sys.screen_bpp, sys.card,
                 sys.accel ? " (its engine)" : "");
    else
        snprintf(t[5], 64, GUI_T("text mode"));
    if (mem.vram_kb)
        snprintf(t[6], 64, GUI_T("%u KB"), mem.vram_kb);
    else
        snprintf(t[6], 64, "-");
    if (sys.mixer_rate)
        snprintf(t[7], 64, GUI_T("%u Hz, %u streams, %u underruns"), sys.mixer_rate, sys.streams, sys.underruns);
    else
        snprintf(t[7], 64, GUI_T("off"));
    if (sys.nic[0])
        snprintf(t[8], 64, "%s, %u.%u.%u.%u", sys.nic, sys.ip[0], sys.ip[1], sys.ip[2], sys.ip[3]);
    else
        snprintf(t[8], 64, GUI_T("none"));
    snprintf(t[9], 64, "%s", sys.hostname);
    snprintf(t[10], 64, "%s", sys.session[0] ? sys.session : "none");
    for (i = 0; i < 11; i++)
        gui_set_text(sysval[i], t[i]);
}

static void fill_services(void);
static void fill_windows(void);

static void sample(void *arg)
{
    char t[96];
    (void)arg;
    memset(&sys, 0, sizeof sys);
    memset(&mem, 0, sizeof mem);
    if (glos_sys_stat(GLOS_STAT_SYSTEM, &sys, sizeof sys, 0, 0) != 0
        || glos_sys_stat(GLOS_STAT_MEMORY, &mem, sizeof mem, 0, 0) != 0)
        return;
    if (have_last) {
        unsigned b = sys.busy_ms - last.busy_ms, i = sys.idle_ms - last.idle_ms, dt = sys.uptime_ms - last.uptime_ms;
        int pct = b + i ? (int)(b * 100 / (b + i)) : 0, fr[2];
        fr[0] = per_second(sys.net_rx - last.net_rx, dt), fr[1] = per_second(sys.net_tx - last.net_tx, dt);
        gui_graph_add(cpu_graph[0], &pct);
        gui_graph_add(net_graph[0], fr);
        snprintf(t, sizeof t, GUI_T("Processor %d%%   Memory %u KB of %u KB used"), pct, mem.total_kb - mem.free_kb,
                 mem.total_kb);
        gui_set_text(status, t);
        snprintf(t, sizeof t, GUI_T("%d frames in, %d out a second"), fr[0], fr[1]);
        gui_set_text(net_text, t);
    }
    hour_point();
    last = sys;
    have_last = 1;
    {
        char used[16], all[16];
        line_text(used, sizeof used, mem.total_kb - mem.free_kb);
        line_text(all, sizeof all, mem.total_kb);
        snprintf(t, sizeof t, GUI_T("%s of %s used"), used, all);
        gui_set_text(mem_text, t);
    }
    gui_damage(mem_view);
    mem_height();
    fill_system();
    switch (gui_tabs_get(tabs)) {
    case T_PROGRAMS: fill_programs(); break;
    case T_SERVICES: fill_services(); break;
    case T_WINDOWS: fill_windows(); break;
    case T_DEVICES: devices_poll(0); break;
    }
}

/* ---- Services */

/* The background apps, from glos services' lines (SYS's STAT):
   service NAME running|waiting|stopped|refused seq=N restarts=N code=N "command line" */
static void fill_services(void)
{
    static char text[2048];
    unsigned length = 0;
    int keep = gui_list_get(svc_list);
    char *p = text, *e;
    if (glos_sys_stat(GLOS_STAT_SERVICES, text, sizeof text - 1, &length, 0) != 0 && glos_error() != GLOS_E_ROOM)
        length = 0;
    text[length < sizeof text - 1 ? length : sizeof text - 1] = 0;
    gui_list_clear(svc_list);
    nsvc = 0;
    for (; *p && nsvc < 16; p = e) {
        char state[16], restarts[12], *q;
        const char *cells[4];
        unsigned n = 0;
        if ((e = strchr(p, '\n')) != NULL)
            *e++ = 0;
        else
            e = p + strlen(p);
        if (sscanf(p, "service %15s %15s", svc_name[nsvc], state) != 2)
            continue;
        if ((q = strstr(p, "restarts=")) != NULL)
            n = (unsigned)atoi(q + 9);
        snprintf(restarts, sizeof restarts, "%u", n);
        if ((q = strchr(p, '"')) != NULL) {     /* its command line, between the quotes */
            char *end = strrchr(++q, '"');
            if (end)
                *end = 0;
        }
        cells[0] = svc_name[nsvc], cells[1] = !strcmp(state, "running") ? GUI_T("Running") : !strcmp(state, "waiting")
            ? GUI_T("Starting again") : !strcmp(state, "stopped") ? GUI_T("Stopped") : GUI_T("Refused: not an app");
        cells[2] = restarts, cells[3] = q ? q : "";
        gui_list_add(svc_list, cells, NULL, (void *)(size_t)nsvc);
        nsvc++;
    }
    gui_set_text(svc_note, nsvc ? "" : GUI_T("No background apps: [services] run lists them (the Control Panel's Services page)."));
    if (nsvc)                                   /* (one is always chosen: Stop and Start are for it) */
        gui_list_set(svc_list, keep >= 0 && keep < nsvc ? keep : 0);
}

/* Stop (1) or Start (2) the one chosen: the shell's SERVICES, run for it. */
static void svc_ask(struct gui_widget *w, int what)
{
    static glos_handle job;                     /* the last line's job (its handle let go at the next) */
    char line[64];
    int r = gui_list_get(svc_list);
    (void)what;
    if (r < 0 || r >= nsvc)
        return;
    if (job)
        glos_close(job);
    snprintf(line, sizeof line, "SERVICES %s %s", w->id == 1 ? "STOP" : "START", svc_name[r]);
    if (!(job = glos_job_run(line, NULL, NULL, GLOS_RUN_SHELL, 0, NULL)))
        gui_message(win, GUI_T("Services"), GUI_T("GLOS couldn't do it."), GUI_MB_OK);
    else
        printf("MONITOR services %s %s\n", w->id == 1 ? "stop" : "start", svc_name[r]);
    fflush(stdout);
}

/* ---- Windows */

/* The Windows page: the apps' ordinary windows that are shown or minimised, front to back, each its program's
   name (PROGRAMS'), how it is shown and its client area's size. */
static void fill_windows(void)
{
    static const char *const states[8] = { GUI_N("Hidden"), GUI_N("Normal"), GUI_N("Minimised"), GUI_N("Maximised"),
        GUI_N("Full screen"), GUI_N("Normal"), GUI_N("Left half"), GUI_N("Right half") };
    static struct glos_win_info wins[32];
    static struct glos_program pr[96];
    unsigned n = 0, np = 0, i, k;
    int keep = gui_list_get(win_list), r;
    memset(wins, 0, sizeof wins);
    if (glos_windows(GLOS_ENUM_ALL, wins, 32, &n) != 0 && glos_error() != GLOS_E_ROOM)
        n = 0;
    r = glos_programs(pr, sizeof pr, &np);
    if (r != 0 && r != GLOS_E_ROOM)
        np = 0;
    gui_list_clear(win_list);
    nwins = 0;
    for (i = 0; i < n && i < 32; i++) {
        const struct glos_win_info *v = &wins[i];
        const char *cells[4], *prog = "";
        char size[24];
        if (!v->app || v->kind != GLOS_WK_NORMAL || v->state == GLOS_WS_HIDDEN)
            continue;
        for (k = 0; k < np && k < 96; k++)
            if (pr[k].kind != GLOS_PROG_JOB && pr[k].id == v->app)
                prog = pr[k].name;
        snprintf(size, sizeof size, "%d x %d", v->w, v->h);
        snprintf(win_titles[nwins], sizeof win_titles[0], "%s", v->title);
        cells[0] = win_titles[nwins], cells[1] = prog, cells[2] = GUI_T(states[v->state < 8 ? v->state : 1]);
        cells[3] = size;
        gui_list_add(win_list, cells, NULL, NULL);
        win_ids[nwins++] = v->id;
    }
    if (keep >= 0 && keep < nwins)
        gui_list_set(win_list, keep);
}

/* Go To: the chosen window in front, with the keyboard. */
static void win_go(struct gui_widget *w, int what)
{
    int r = gui_list_get(win_list);
    (void)w, (void)what;
    if (r < 0 || r >= nwins)
        return;
    if (glos_focus_id(win_ids[r]) != 0) {
        gui_message(win, GUI_T("Go To"), GUI_T("GLOS couldn't bring the window forward."), GUI_MB_OK);
        fill_windows();
        return;
    }
    printf("MONITOR window %s\n", win_titles[r]);
    fflush(stdout);
}

/* ---- the window */

static void tab_changed(struct gui_widget *w, int what)
{
    (void)what;
    switch (gui_tabs_get(w)) {
    case T_PROGRAMS: fill_programs(); break;
    case T_LOG: log_shown(); break;
    case T_SERVICES: fill_services(); break;
    case T_WINDOWS: fill_windows(); break;
    case T_STARTUP: startup_fill(); break;
    case T_DEVICES: devices_poll(1); break;
    }
}

/* GLOS's events that are not the window's: the log's; the theme's (the memory's names in its text). */
static void events(const struct glos_ev *ev)
{
    if (ev->kind == GLOS_EV_LOG)
        log_event(gui_tabs_get(tabs) == T_LOG);
    else if (ev->kind == GLOS_EV_THEME)
        mem_height();
}

int main(int argc, char **argv)
{
    static const char *const heads[8] = { GUI_N("Program"), GUI_N("Kind"), GUI_N("Id"), GUI_N("Use"),
        GUI_N("Processor"), GUI_N("Memory"), GUI_N("Windows"), GUI_N("State") };
    static const int widths[8] = { 92, 40, 28, 38, 66, 62, 58, 66 };
    static const char *const labels[11] = { GUI_N("Version:"), GUI_N("Running for:"), GUI_N("Processor:"),
        GUI_N("Memory:"), GUI_N("Work:"), GUI_N("Screen:"), GUI_N("Card's memory:"), GUI_N("Sound:"),
        GUI_N("Network:"), GUI_N("Host name:"), GUI_N("In front:") };
    static const char *const svc_heads[4] = { GUI_N("Service"), GUI_N("State"), GUI_N("Started again"), GUI_N("Command") };
    static const int svc_widths[4] = { 96, 120, 84, 160 };
    static const char *const win_heads[4] = { GUI_N("Window"), GUI_N("Program"), GUI_N("State"), GUI_N("Size") };
    static const int win_widths[4] = { 190, 100, 84, 86 };
    struct gui_widget *page, *row, *form, *box, *col, *span;
    int i, k;
    if (gui_init(argc, argv) != 0) {
        printf("MONITOR no GLOS\n");
        return 1;
    }
    memset(&ver, 0, sizeof ver);
    ver.size = sizeof ver;
    glos_version(&ver);
    win = gui_window(GUI_T("Monitor"), 560, 360, 0);   /* (eight pages' titles in a row) */
    gui_window_icon(win, "app-monitor");
    win->on_command = command;
    tabs = gui_tabs(gui_vbox(win->root, -1, 6));
    gui_grow(tabs, 1);
    gui_grow(tabs->parent, 1);
    gui_on(tabs, tab_changed, 0);

    page = gui_tab(tabs, GUI_T("Programs"));
    list = gui_list(page, 8, heads, widths);
    gui_list_sort(list, -1, by_column);        /* (GLOS's order until a head is pressed) */
    gui_on(list, list_on, 0);
    if ((prog_menu = gui_menu_new()) != NULL) {
        gui_menu_item(prog_menu, GUI_T("S&witch To"), C_SWITCH, NULL);
        gui_menu_item(prog_menu, GUI_T("&End Program"), C_END, NULL);
        gui_menu_sep(prog_menu);
        gui_menu_item(prog_menu, GUI_T("&Details"), C_DETAILS, NULL);
        gui_context(list, prog_menu);
    }
    row = gui_hbox(page, -1, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("&Details"), details, 0);
    gui_button(row, GUI_T("S&witch To"), switch_to, 0);
    gui_button(row, GUI_T("&End Program"), end_task, 0);

    page = gui_tab(tabs, GUI_T("Performance"));
    row = gui_hbox(page, 6, 0);
    gui_label(row, GUI_T("S&how:"));
    span = gui_choice(row, 12);
    gui_choice_add(span, GUI_T("The last minute"));
    gui_choice_add(span, GUI_T("The last hour"));
    gui_set_value(span, 0);
    gui_on(span, span_changed, 0);
    row = gui_hbox(page, 8, 0);
    gui_grow(row, 1);
    for (k = 0; k < 2; k++) {                   /* (the processor's graphs, then the network's) */
        col = gui_vbox(row, 2, 0);
        gui_grow(col, 1);
        gui_label(col, k ? GUI_T("Network frames a second:") : GUI_T("Processor's use:"));
        for (i = 0; i < 2; i++) {
            struct gui_widget *g = gui_graph(col, k ? 2 : 1, i ? HOUR_POINTS : SAMPLES);
            if (k) {
                gui_graph_series(g, 0, GUI_T("In"), GFX_NONE);
                gui_graph_series(g, 1, GUI_T("Out"), GFX_NONE);
                net_graph[i] = g;
            } else {
                gui_graph_series(g, 0, GUI_T("Processor"), 0x20A040u);
                gui_graph_range(g, 0, 100);
                cpu_graph[i] = g;
            }
            gui_size(g, 0, 80);
            gui_grow(g, 1);
            gui_visible(g, !i);
        }
    }
    form = gui_form(page);
    mem_text = gui_label(gui_row(form, GUI_T("Memory:"), NULL), "");
    mem_view = gui_canvas(page, 200, 0, mem_draw, NULL);
    net_text = gui_label(gui_row(gui_form(page), GUI_T("Network:"), NULL), "");

    page = gui_tab(tabs, GUI_T("System"));
    form = gui_form(page);
    for (i = 0; i < 11; i++)
        sysval[i] = gui_label(gui_row(form, GUI_T(labels[i]), NULL), "");

    log_page(win, gui_tab(tabs, GUI_T("Log")));

    page = gui_tab(tabs, GUI_T("Services"));
    svc_list = gui_list(page, 4, svc_heads, svc_widths);
    gui_grow(svc_list, 1);
    svc_note = gui_label(page, "");
    box = gui_hbox(page, 6, 0);
    gui_space(box, 0, 0);
    gui_button(box, GUI_T("S&top"), svc_ask, 1);
    gui_button(box, GUI_T("&Start"), svc_ask, 2);

    page = gui_tab(tabs, GUI_T("Windows"));
    win_list = gui_list(page, 4, win_heads, win_widths);
    gui_grow(win_list, 1);
    box = gui_hbox(page, 6, 0);
    gui_space(box, 0, 0);
    gui_button(box, GUI_T("&Go To"), win_go, 0);

    startup_page(win, gui_tab(tabs, GUI_T("Startup")));
    devices_page(gui_tab(tabs, GUI_T("Devices")));

    status = gui_status(win);
    gui_on_event(events);
    if (argc > 1 && !strcmp(argv[1], "-tasks"))
        gui_title(win, GUI_T("Monitor: Programs"));
    sample(NULL);
    gui_show(win, 1);
    gui_idle(sample, NULL, 1000);
    gui_run();
    printf("MONITOR end\n");
    return 0;
}
