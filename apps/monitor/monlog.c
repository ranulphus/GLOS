/* MONITOR's Log page (docs/v1/apps/task-manager.md, "The log"): GLOS's log as it grows.
 *
 * While the page shows, Monitor follows the log (SYS's LOG with follow 1): GLOS_EV_LOG says there is more, and what
 * came is read and shown at once. While another page shows, what comes is read once (the following stopped) and
 * shown when the page is next in front. The last 16 KB of lines are kept.
 *
 * Shown: every line, or the warnings alone (the lines with WARN), and of those only the lines with a word typed
 * beside them (a driver's name: "usb", "radeon"), case not mattering. The view keeps to the log's end as lines
 * come, unless its caret was moved off the end; then it stays on its line. Find is the toolkit's Find dialog over
 * the code editor's own finding (gui_code_find_ex: case, whole words, expressions), as Notepad's; Copy puts the
 * lines shown on the clipboard.
 *
 * "MONITOR log ...", "MONITOR find ..." and "MONITOR copied ..." lines on stdout (the suite's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "monitor.h"

#define LOG_KEEP 16384

static struct gui_window *owner;
static char kept[LOG_KEEP];             /* the log's last lines, as read */
static unsigned have, from;             /* the bytes kept; the log's place LOG goes on from */
static int stale;                       /* lines kept that the view doesn't show yet */
static struct gui_widget *view, *show, *word, *counts;
static struct gui_find fr;

/* Bytes read: kept after those before, the oldest lines going, from a line's start, when the room is full. */
static void keep(const char *p, unsigned n)
{
    if (n > LOG_KEEP / 2) {                     /* (more than half the room at once: its later half) */
        p += n - LOG_KEEP / 2;
        n = LOG_KEEP / 2;
    }
    if (have + n > LOG_KEEP) {
        unsigned need = have + n - LOG_KEEP;
        const char *q = need < have ? memchr(kept + need, '\n', have - need) : NULL;
        unsigned cut = q ? (unsigned)(q + 1 - kept) : have;
        memmove(kept, kept + cut, have - cut);
        have -= cut;
    }
    memcpy(kept + have, p, n);
    have += n;
}

/* What the log has had since the last read, kept; follow: GLOS_EV_LOG when it has more (0: no more of those).
   The bytes read. */
static unsigned read_more(int follow)
{
    static char chunk[2048];
    unsigned next = from, got = 0;
    int n, turns = 0;
    do {                                        /* (at most 64 KB at a go: a log written faster than read stops) */
        next = from;
        n = glos_sys_log(from, chunk, sizeof chunk, &next, follow);
        if (n < 0)
            break;
        from = next;
        if (n > 0)
            keep(chunk, (unsigned)n);
        got += (unsigned)(n > 0 ? n : 0);
    } while (n > 0 && ++turns < 32);
    return got;
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* Whether a line (n bytes) has `what` in it (any case, unless match_case); "" is in every line. */
static int has(const char *line, size_t n, const char *what, int match_case)
{
    size_t k = strlen(what), i, j;
    for (i = 0; i + k <= n; i++) {
        for (j = 0; j < k; j++) {
            int a = (unsigned char)line[i + j], b = (unsigned char)what[j];
            if (match_case ? a != b : lower(a) != lower(b))
                break;
        }
        if (j == k)
            return 1;
    }
    return !k;
}

/* The view filled again with the kept lines that are wanted. */
static void fill(void)
{
    const char *w = gui_get_text(word);
    int warn = gui_value(show) == 1, lines = 0, shown = 0, line = 1, col = 1, at_end;
    size_t a = 0, b = 0, n = 0, i, s;
    char *text = malloc(have + 1), t[64];
    if (!text)
        return;
    gui_code_sel(view, &a, &b);
    at_end = b >= gui_code_length(view);        /* (following the end, or the first fill) */
    gui_code_where(view, &line, &col);
    for (s = i = 0; i <= have; i++)
        if (i == have || kept[i] == '\n') {
            size_t len = i - s;
            if (len || i < have) {
                lines++;
                if ((!warn || has(kept + s, len, "WARN", 1)) && has(kept + s, len, w, 0)) {
                    memcpy(text + n, kept + s, len);
                    n += len;
                    if (i < have)
                        text[n++] = '\n';
                    shown++;
                }
            }
            s = i + 1;
        }
    if (gui_code_set(view, text, n) != 0)
        free(text);
    if (at_end)
        gui_code_command(view, GUI_CMD_END);
    else
        gui_code_goto(view, line, col);
    if (shown == lines)
        snprintf(t, sizeof t, GUI_T("%d lines"), lines);
    else
        snprintf(t, sizeof t, GUI_T("%d of %d lines"), shown, lines);
    gui_set_text(counts, t);
    stale = 0;
    printf("MONITOR log %d of %d\n", shown, lines);
    fflush(stdout);
}

void log_shown(void)
{
    read_more(1);                               /* (followed from now on) */
    fill();
}

void log_event(int shown)
{
    if (read_more(shown) || stale) {            /* (not shown: read once and the following stopped) */
        if (shown)
            fill();
        else
            stale = 1;
    }
}

/* Show's choice, or the word typed: the view filled again. */
static void filter(struct gui_widget *w, int what)
{
    (void)w;
    if (what == GUI_ON_SELECT || what == GUI_ON_CHANGE)
        fill();
}

/* ---- Find: the next or the one before, from what is chosen, round the end once */

static void find_on(struct gui_find *f, int todo)
{
    unsigned flags = f->flags | (todo == GUI_FIND_PREV ? GUI_FIND_BACK : 0);
    char t[200];
    int r;
    if ((todo != GUI_FIND_NEXT && todo != GUI_FIND_PREV) || !f->what[0])
        return;
    r = gui_code_find_ex(view, f->what, flags, NULL);
    if (r == 0) {                               /* round the end once (the view keeps to the end as the log grows) */
        size_t a, b, end = gui_code_length(view);
        gui_code_sel(view, &a, &b);
        gui_code_select(view, flags & GUI_FIND_BACK ? end : 0, flags & GUI_FIND_BACK ? end : 0);
        if ((r = gui_code_find_ex(view, f->what, flags, NULL)) != 1)
            gui_code_select(view, a, b);
    }
    if (r == 1)
        t[0] = 0;
    else if (r < 0)
        snprintf(t, sizeof t, "%s", GUI_T("That expression is wrong."));
    else
        snprintf(t, sizeof t, GUI_T("\"%s\" isn't there."), f->what);
    gui_find_say(f, t);
    printf("MONITOR find %s %s\n", f->what, r == 1 ? "found" : r < 0 ? "wrong" : "none");
    fflush(stdout);
}

static void find_open(struct gui_widget *b, int what)
{
    (void)b, (void)what;
    fr.replace = 0;
    fr.on_find = find_on;
    gui_find(owner, &fr);
}

/* Copy: every line shown, to the clipboard. */
static void copy_lines(struct gui_widget *b, int what)
{
    size_t n = 0, i;
    int lines = 0;
    char *text = gui_code_text(view, &n), t[64];
    (void)b, (void)what;
    if (!text)
        return;
    for (i = 0; i < n; i++)
        lines += text[i] == '\n';
    if (n && text[n - 1] != '\n')
        lines++;
    if (gui_clip_set(text, n) != 0) {
        gui_message(owner, GUI_T("Copy"), GUI_T("The clipboard didn't take the lines."), GUI_MB_OK);
    } else {
        snprintf(t, sizeof t, GUI_T("%d lines copied"), lines);
        gui_set_text(counts, t);
        printf("MONITOR copied %d lines\n", lines);
        fflush(stdout);
    }
    free(text);
}

void log_page(struct gui_window *win, struct gui_widget *page)
{
    struct gui_widget *row;
    owner = win;
    row = gui_hbox(page, 6, 0);
    gui_label(row, GUI_T("S&how:"));
    show = gui_choice(row, 10);
    gui_choice_add(show, GUI_T("All lines"));
    gui_choice_add(show, GUI_T("Warnings"));
    gui_set_value(show, 0);
    gui_on(show, filter, 0);
    gui_label(row, GUI_T("&Lines with:"));
    word = gui_field(row, 16);
    gui_grow(word, 1);
    gui_on(word, filter, 0);
    view = gui_code(page);
    gui_code_style(view, GUI_CODE_PLAIN);
    gui_grow(view, 1);
    row = gui_hbox(page, 6, 0);
    counts = gui_label(row, "");
    gui_grow(counts, 1);
    gui_button(row, GUI_T("&Find..."), find_open, 0);
    gui_button(row, GUI_T("&Copy"), copy_lines, 0);
}
