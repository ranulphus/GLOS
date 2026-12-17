/* MONITOR's Threads page (docs/v1/apps/task-manager.md, stage two): GLOS's own threads, SYS STAT's THREAD_LIST (API
 * 2.38), in a grid: each one's name; its kind, with whose it is (the kernel's, the system VM's, an app's or a native
 * machine's, by PROGRAMS' names); its scheduling class and state; its share of the processor and its switches a
 * second since the look before (from its `ms` and `switches`); the deepest it has gone in its stack, of its size; and
 * what it waits on (a waiting or sleeping thread's wait queue's word, or the kernel function waiting: GLOS's `wait`,
 * statk2 01eb60a1). Its id isn't a column (nine didn't fit 640 by 480): the grid keeps the row chosen by it. Sorted by
 * a column's head (again: the other way), the row chosen kept by the thread's id as the grid is filled again. Read
 * each second while the page shows, and only then (a 486's time matters); on a GLOS without THREAD_LIST, a line says
 * so.
 *
 * "MONITOR threads ..." lines on stdout (the suite's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "monitor.h"

#define THR_MAX 128                     /* (GLOS's most in one answer: api2sys.c's room) */
enum { C_NAME, C_KIND, C_CLASS, C_STATE, C_CPU, C_SWITCHES, C_STACK, C_WAIT, COLS };

static struct glos_sys_thread thr[THR_MAX], was[THR_MAX];      /* as read now, and at the look before */
static int nthr, nwas, known = -1;      /* known: THREAD_LIST answered (-1: not asked yet) */
static unsigned at, was_at;             /* when they were read (glos_ticks) */
static int rate_of[THR_MAX];            /* each thread's place in was (-1: new since) */
static unsigned cpu[THR_MAX], sw[THR_MAX];     /* its share of the processor in percent, its switches a second */
static int order[THR_MAX];              /* the rows: their threads' places in thr, in the order shown */
static int sort_col = -1, sort_down;    /* GLOS's order until a head is pressed */
static struct gui_widget *grid, *note;
static int said = -1;                   /* the count last said on stdout */

static const char *class_word(unsigned c)
{
    return c == GLOS_THRC_URGENT ? GUI_T("Urgent") : c == GLOS_THRC_NORMAL ? GUI_T("Normal")
         : c == GLOS_THRC_BULK ? GUI_T("Bulk") : c == GLOS_THRC_IDLE ? GUI_T("Idle") : GUI_T("Other");
}

static const char *state_word(unsigned s)
{
    return s == GLOS_THRS_RUNNING ? GUI_T("Running") : s == GLOS_THRS_READY ? GUI_T("Ready")
         : s == GLOS_THRS_SLEEPING ? GUI_T("Sleeping") : s == GLOS_THRS_WAITING ? GUI_T("Waiting") : GUI_T("Other");
}

/* Its kind and whose: "Kernel", "System VM", "App: NOTEPAD.EXE", "Machine 3: WP.EXE" (or the number alone). */
static void kind_text(const struct glos_sys_thread *t, char *b, size_t room)
{
    const char *n;
    if (t->kind == GLOS_THR_KERNEL)
        snprintf(b, room, "%s", GUI_T("Kernel"));
    else if (t->kind == GLOS_THR_VM)
        snprintf(b, room, "%s", GUI_T("System VM"));
    else if (t->kind == GLOS_THR_APP && (n = mon_app_name(t->app)) != NULL)
        snprintf(b, room, GUI_T("App: %s"), n);
    else if (t->kind == GLOS_THR_APP)
        snprintf(b, room, GUI_T("App %u"), t->app);
    else if (t->kind == GLOS_THR_MACHINE && (n = mon_machine_name(t->app)) != NULL)
        snprintf(b, room, GUI_T("Machine %u: %s"), t->app, n);
    else if (t->kind == GLOS_THR_MACHINE)
        snprintf(b, room, GUI_T("Machine %u"), t->app);
    else
        snprintf(b, room, "%s", GUI_T("Other"));
}

/* Its stack: "3 of 16 KB" (the deepest it has gone, of its size), "16 KB" where the deepest isn't known. */
static void stack_text(const struct glos_sys_thread *t, char *b, size_t room)
{
    if (t->stack_used_kb)
        snprintf(b, room, GUI_T("%u of %u KB"), t->stack_used_kb, t->stack_kb);
    else
        snprintf(b, room, GUI_T("%u KB"), t->stack_kb);
}

/* A stack three quarters used, or more: near its end (its cell in the error's colour). */
static int stack_near(const struct glos_sys_thread *t)
{
    return t->stack_used_kb && t->stack_kb && t->stack_used_kb * 4 >= t->stack_kb * 3;
}

/* ---- the grid's model */

static int m_count(void *ctx) { (void)ctx; return nthr; }

static unsigned long m_id(void *ctx, int row)  /* (the thread's own id, plus 1: the idle thread's is 0) */
{
    (void)ctx;
    return (unsigned long)thr[order[row]].id + 1;
}

static int m_find(void *ctx, unsigned long id)
{
    int r;
    (void)ctx;
    for (r = 0; r < nthr; r++)
        if ((unsigned long)thr[order[r]].id + 1 == id)
            return r;
    return -1;
}

static void m_cell(void *ctx, int row, int col, struct gui_cell *out)
{
    static char text[COLS][48];                 /* (the model's to keep until it is next asked) */
    int i = order[row];
    const struct glos_sys_thread *t = &thr[i];
    char *b = text[col];
    (void)ctx;
    b[0] = 0;
    switch (col) {
    case C_NAME: snprintf(b, sizeof text[0], "%s", t->name); break;
    case C_KIND: kind_text(t, b, sizeof text[0]); break;
    case C_CLASS: snprintf(b, sizeof text[0], "%s", class_word(t->klass)); break;
    case C_STATE: snprintf(b, sizeof text[0], "%s", state_word(t->state)); break;
    case C_CPU:
        if (rate_of[i] >= 0)
            snprintf(b, sizeof text[0], "%u%%", cpu[i]);
        break;
    case C_SWITCHES:
        if (rate_of[i] >= 0)
            snprintf(b, sizeof text[0], "%u", sw[i]);
        break;
    case C_STACK:
        stack_text(t, b, sizeof text[0]);
        if (stack_near(t))
            out->rgb = GUI_STYLE_ROLE(GLOS_ROLE_ERROR);
        break;
    default:                                    /* (what it waits on: GLOS's word, "" when it gives none) */
        if (t->state == GLOS_THRS_WAITING || t->state == GLOS_THRS_SLEEPING)
            snprintf(b, sizeof text[0], "%s", t->wait);
    }
    out->text = b;
}

/* ---- sorting: by a column's figures or words; the same by it, GLOS's order */

static int cmp_col(int a, int b, int col)
{
    const struct glos_sys_thread *x = &thr[a], *y = &thr[b];
    char p[48], q[48];
    long long d = 0;
    switch (col) {
    case C_NAME: return strcmp(x->name, y->name);
    case C_KIND:
        if (x->kind != y->kind)
            return x->kind < y->kind ? -1 : 1;
        kind_text(x, p, sizeof p), kind_text(y, q, sizeof q);
        return strcmp(p, q);
    case C_CLASS: d = (long long)x->klass - y->klass; break;
    case C_STATE: d = (long long)x->state - y->state; break;
    case C_CPU: d = (long long)(rate_of[a] >= 0 ? cpu[a] : 0) - (rate_of[b] >= 0 ? cpu[b] : 0); break;
    case C_SWITCHES: d = (long long)(rate_of[a] >= 0 ? sw[a] : 0) - (rate_of[b] >= 0 ? sw[b] : 0); break;
    case C_STACK:
        d = (long long)x->stack_used_kb - y->stack_used_kb;
        if (!d)
            d = (long long)x->stack_kb - y->stack_kb;
        break;
    case C_WAIT: return strcmp(x->wait, y->wait);
    }
    return d < 0 ? -1 : d > 0;
}

static void sort_rows(void)
{
    int r, k;
    for (r = 0; r < nthr; r++)
        order[r] = r;
    if (sort_col < 0)
        return;
    for (r = 1; r < nthr; r++) {                /* (insertion: few rows, and the same keep GLOS's order) */
        int v = order[r], c;
        for (k = r; k > 0; k--) {
            c = cmp_col(order[k - 1], v, sort_col);
            if (sort_down ? c >= 0 : c <= 0)
                break;
            order[k] = order[k - 1];
        }
        order[k] = v;
    }
}

static void grid_on(struct gui_widget *w, int what)
{
    static const char *const names[COLS] = { "thread", "kind", "class", "state", "cpu", "switches", "stack", "wait" };
    if (what != GUI_ON_SORT)
        return;
    gui_vlist_sort(w, &sort_col, &sort_down);
    if (sort_col < 0 || sort_col >= COLS)
        sort_col = -1;
    sort_rows();
    gui_vlist_changed(w);
    printf("MONITOR threads sorted %s%s\n", sort_col >= 0 ? names[sort_col] : "none", sort_down ? " down" : "");
    fflush(stdout);
}

/* ---- each look */

static void say_count(void)
{
    char t[120];
    int i, run = 0, sleep = 0, wait = 0;
    if (!known) {
        gui_set_text(note, GUI_T("This GLOS doesn't list its threads (GLOS's API 2.38 does)."));
        return;
    }
    for (i = 0; i < nthr; i++)
        run += thr[i].state == GLOS_THRS_RUNNING || thr[i].state == GLOS_THRS_READY,
        sleep += thr[i].state == GLOS_THRS_SLEEPING, wait += thr[i].state == GLOS_THRS_WAITING;
    snprintf(t, sizeof t, nthr == 1 ? GUI_T("%d thread: %d running or ready, %d sleeping, %d waiting.")
                                    : GUI_T("%d threads: %d running or ready, %d sleeping, %d waiting."),
             nthr, run, sleep, wait);
    if (strcmp(gui_get_text(note), t))
        gui_set_text(note, t);
}

void threads_poll(void)
{
    unsigned now = glos_ticks(), dt;
    int i, k, n;
    if (known >= 0 && at && now - at < 500) {   /* (shown again within half a second of a look: as it was) */
        gui_vlist_changed(grid);
        return;
    }
    memcpy(was, thr, sizeof thr[0] * (size_t)nthr);
    nwas = nthr, was_at = at;
    n = mon_records(GLOS_STAT_THREAD_LIST, thr, sizeof thr[0], THR_MAX);
    known = n > 0;                              /* (none: a GLOS before 2.38, no such kind; it has its idle thread) */
    nthr = n > 0 ? n : 0;
    at = now ? now : 1;
    dt = at - was_at;
    for (i = 0; i < nthr; i++) {
        thr[i].name[sizeof thr[i].name - 1] = thr[i].wait[sizeof thr[i].wait - 1] = 0;
        for (k = 0; k < nwas && was[k].id != thr[i].id; k++)
            ;
        rate_of[i] = k < nwas && was_at && dt ? k : -1;
        cpu[i] = sw[i] = 0;
        if (rate_of[i] >= 0) {                  /* (counters wrap: differences) */
            cpu[i] = (unsigned)((unsigned long long)(thr[i].ms - was[k].ms) * 100 / dt);
            sw[i] = (unsigned)((unsigned long long)(thr[i].switches - was[k].switches) * 1000 / dt);
            if (cpu[i] > 100)
                cpu[i] = 100;
        }
    }
    sort_rows();
    gui_vlist_changed(grid);
    say_count();
    if (nthr != said) {
        said = nthr;
        printf("MONITOR threads %d\n", nthr);
        fflush(stdout);
    }
}

void threads_page(struct gui_widget *page)
{
    static const struct { const char *head; int width; unsigned flags; } c[COLS] = {
        { GUI_N("Thread"), 58, 0 }, { GUI_N("Kind"), 154, 0 }, { GUI_N("Class"), 50, 0 },
        { GUI_N("State"), 56, 0 }, { GUI_N("CPU"), 46, GUI_COL_RIGHT }, { GUI_N("Switches/s"), 70, GUI_COL_RIGHT },
        { GUI_N("Stack"), 74, GUI_COL_RIGHT }, { GUI_N("Waits on"), 68, 0 } };    /* (576 pixels: the page's width
                                           at 620, its scroll bar's off; each its longest words and a sort's mark) */
    struct gui_column cols[COLS];
    struct gui_grid_model m;
    int i;
    memset(cols, 0, sizeof cols);
    for (i = 0; i < COLS; i++) {
        cols[i].size = sizeof cols[i];
        cols[i].head = c[i].head;
        cols[i].kind = GUI_CELL_TEXT;
        cols[i].width = c[i].width;
        cols[i].flags = c[i].flags | GUI_COL_SORT;
    }
    memset(&m, 0, sizeof m);
    m.size = sizeof m;
    m.count = m_count, m.id = m_id, m.cell = m_cell, m.find = m_find;
    grid = gui_grid(page, cols, COLS, &m);
    gui_grow(grid, 1);
    gui_on(grid, grid_on, 0);
    note = gui_label(page, "");
}
