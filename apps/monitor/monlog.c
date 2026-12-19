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
 * (API 2.40) Where GLOS lists the kinds of line its log has had (SYS STAT's LOG_KINDS: a GLOS line's first word,
 * "GLOS-NET", and "other" for the rest), they replace the typed word: a grid of them over the lines, each with its
 * lines, warnings and when its last came (read again each second while the page shows), each with a tick. None
 * ticked: every line; some ticked: only theirs, which LOG itself gives (glos_sys_log_with's prefixes: following, GLOS
 * wakes Monitor only for such a line), read again from the log's oldest when the ticks change; Every Kind unticks
 * them all. Monitor looks at each line's first word too, for ticks that don't fit LOG's 63 characters (LOG then gives
 * every line). Show's warnings go with them. On a GLOS without LOG_KINDS, the word typed, as before.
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
static struct gui_widget *view, *show, *word, *word_label, *counts;
static struct gui_find fr;

/* (2.40) The kinds of line (LOG_KINDS), and those ticked, by their prefixes. */
#define KINDS_MAX 64
#define ROOM_PREFIXES 64                /* (struct glos_sys_log's prefixes: 63 characters and the 0) */
static struct glos_sys_log_kind kinds[KINDS_MAX];
static int nkinds, kinds_known = -1;    /* LOG_KINDS answered (1), refused (0: a GLOS before 2.40), not asked (-1) */
static char ticked[KINDS_MAX][16];
static int nticked;
static char prefixes[ROOM_PREFIXES];    /* what LOG is given: the ticked ones, comma-separated ("": every line) */
static struct gui_widget *grid, *summary, *every;
static int said_kinds = -1;             /* the count of kinds last said on stdout */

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
    unsigned next = from, got = 0, at;
    int n, turns = 0;
    do {                                        /* (at most 64 KB at a go: a log written faster than read stops) */
        at = next = from;
        n = kinds_known > 0 ? glos_sys_log_with(from, chunk, sizeof chunk, &next, follow, prefixes)
                            : glos_sys_log(from, chunk, sizeof chunk, &next, follow);
        if (n < 0)
            break;
        from = next;
        if (n > 0)
            keep(chunk, (unsigned)n);
        got += (unsigned)(n > 0 ? n : 0);
    } while ((n > 0 || from != at) && ++turns < 32);   /* (2.40: none given, but lines of other kinds gone past) */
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

/* (2.40) Whether a line (n bytes) is of a kind ticked, as GLOS's LOG looks: its first word one of them ("other": a
   line not GLOS's own); none ticked, every line. */
static int of_kind(const char *l, size_t n)
{
    int i;
    if (!nticked)
        return 1;
    for (i = 0; i < nticked; i++) {
        size_t k = strlen(ticked[i]);
        if (!strcmp(ticked[i], "other") ? n < 5 || memcmp(l, "GLOS-", 5)
            : n >= k && !memcmp(l, ticked[i], k) && (n == k || l[k] == ' ' || l[k] == '=' || l[k] == ':'))
            return 1;
    }
    return 0;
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
                if ((!warn || has(kept + s, len, "WARN", 1)) && has(kept + s, len, w, 0) && of_kind(kept + s, len)) {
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
        snprintf(t, sizeof t, lines == 1 ? GUI_T("%d line") : GUI_T("%d lines"), lines);
    else
        snprintf(t, sizeof t, GUI_T("%d of %d lines"), shown, lines);
    gui_set_text(counts, t);
    stale = 0;
    printf("MONITOR log %d of %d\n", shown, lines);
    fflush(stdout);
}

/* ---- (2.40) the kinds */

static int is_ticked(const char *prefix)
{
    int i;
    for (i = 0; i < nticked; i++)
        if (!strcmp(ticked[i], prefix))
            return 1;
    return 0;
}

/* "12 s ago", "3 min ago", "2 h ago": when a kind's last line came. */
static void ago(unsigned last_ms, char *b, size_t room)
{
    unsigned now = glos_ticks(), s = now > last_ms ? (now - last_ms) / 1000 : 0;
    if (s < 60)
        snprintf(b, room, GUI_T("%u s ago"), s);
    else if (s < 3600)
        snprintf(b, room, GUI_T("%u min ago"), s / 60);
    else
        snprintf(b, room, GUI_T("%u h ago"), s / 3600);
}

/* The ticks said above the grid, and LOG's prefixes made of them ("" when none, or when they don't fit: Monitor's
   own look at each line then). */
static void ticks_changed(void)
{
    char t[160];
    size_t m = 0, k = 0;
    int i, fits = 1;
    for (i = 0; i < nticked; i++) {
        size_t n = strlen(ticked[i]);
        if (k + n + (k ? 1 : 0) >= ROOM_PREFIXES)
            fits = 0;
        else
            k += (size_t)snprintf(prefixes + k, sizeof prefixes - k, "%s%s", k ? "," : "", ticked[i]);
        if (m < sizeof t)
            m += (size_t)snprintf(t + m, sizeof t - m, "%s%s", m ? ", " : GUI_T("Shown: "),
                                  strcmp(ticked[i], "other") ? ticked[i] : GUI_T("other lines"));
    }
    prefixes[fits ? k : 0] = 0;
    if (!nticked)
        snprintf(t, sizeof t, "%s", GUI_T("Every kind shown: tick kinds to show theirs alone."));
    gui_set_text(summary, t);
    gui_enable(every, nticked > 0);
    printf("MONITOR log with %s\n", nticked ? (prefixes[0] ? prefixes : "(Monitor's look)") : "every kind");
    fflush(stdout);
}

/* The ticks changed: the log read again from its oldest line, LOG giving only their lines. */
static void read_again(void)
{
    ticks_changed();
    have = from = 0;
    read_more(1);
    fill();
}

/* LOG_KINDS read again; the page made for it, or for a GLOS without it (the word typed), when that changed. */
static void read_kinds(void)
{
    int n = mon_records(GLOS_STAT_LOG_KINDS, kinds, sizeof kinds[0], KINDS_MAX), known = n > 0, i;
    nkinds = n > 0 ? n : 0;
    for (i = 0; i < nkinds; i++)
        kinds[i].prefix[sizeof kinds[i].prefix - 1] = 0;
    if (known != kinds_known) {                 /* (the GLOS's kind: once, unless a test changes it) */
        if (kinds_known > 0 && nticked)         /* (the lines kept were the ticked kinds': all of them again) */
            have = from = 0;
        kinds_known = known;
        gui_visible(word_label, !known);
        gui_visible(word, !known);
        gui_visible(summary, known);
        gui_visible(every, known);
        gui_visible(grid, known);
        if (!known)                             /* (as a GLOS before 2.40: every line, the word typed) */
            nticked = 0, prefixes[0] = 0;
        else
            gui_set_text(word, "");
    }
    if (known)
        gui_vlist_changed(grid);
    if (nkinds != said_kinds) {
        said_kinds = nkinds;
        printf("MONITOR log kinds %d\n", nkinds);
        fflush(stdout);
    }
}

void log_poll(void)
{
    if (kinds_known > 0)
        read_kinds();
}

void log_shown(void)
{
    read_kinds();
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

/* ---- (2.40) the kinds' grid: a tick, the kind, its lines, its warnings, when its last came */
enum { K_TICK, K_KIND, K_LINES, K_WARN, K_LAST, KCOLS };

static int k_count(void *ctx) { (void)ctx; return nkinds; }
static unsigned long k_id(void *ctx, int row) { (void)ctx; return (unsigned long)row + 1; }  /* (GLOS's order: new
                                                   kinds come at the end) */
static int k_find(void *ctx, unsigned long id)
{
    (void)ctx;
    return id >= 1 && id <= (unsigned long)nkinds ? (int)id - 1 : -1;
}

static void k_cell(void *ctx, int row, int col, struct gui_cell *out)
{
    static char text[KCOLS][32];
    const struct glos_sys_log_kind *k = &kinds[row];
    char *b = text[col];
    (void)ctx;
    b[0] = 0;
    switch (col) {
    case K_TICK: out->on = is_ticked(k->prefix); break;
    case K_KIND:
        snprintf(b, sizeof text[0], "%s", strcmp(k->prefix, "other") ? k->prefix : GUI_T("Other lines"));
        break;
    case K_LINES: snprintf(b, sizeof text[0], "%u", k->lines); break;
    case K_WARN: snprintf(b, sizeof text[0], "%u", k->warnings); break;
    default:
        if (k->lines)
            ago(k->last_ms, b, sizeof text[0]);
    }
    out->text = b;
}

static int k_set(void *ctx, int row, int col, const struct gui_cell *in, char *why, int room)
{
    const char *p = kinds[row].prefix;
    int i;
    (void)ctx, (void)why, (void)room;
    if (col != K_TICK)
        return -1;
    if (in->on && !is_ticked(p) && nticked < KINDS_MAX)
        snprintf(ticked[nticked++], sizeof ticked[0], "%s", p);
    else if (!in->on)
        for (i = 0; i < nticked; i++)
            if (!strcmp(ticked[i], p)) {
                memmove(ticked[i], ticked[i + 1], sizeof ticked[0] * (size_t)(nticked - i - 1));
                nticked--;
                break;
            }
    read_again();
    return 0;
}

/* Every Kind: no ticks, every line. */
static void every_kind(struct gui_widget *b, int what)
{
    (void)b, (void)what;
    nticked = 0;
    gui_vlist_changed(grid);
    read_again();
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
    static const struct { const char *head; int kind, width; unsigned flags; } c[KCOLS] = {
        { GUI_N("Show"), GUI_CELL_CHECK, 44, GUI_COL_EDIT }, { GUI_N("Kind"), GUI_CELL_TEXT, 150, 0 },
        { GUI_N("Lines"), GUI_CELL_TEXT, 70, GUI_COL_RIGHT }, { GUI_N("Warnings"), GUI_CELL_TEXT, 70, GUI_COL_RIGHT },
        { GUI_N("Last line"), GUI_CELL_TEXT, 100, 0 } };
    struct gui_column cols[KCOLS];
    struct gui_grid_model m;
    struct gui_widget *row;
    int i;
    owner = win;
    row = gui_hbox(page, 6, 0);
    gui_label(row, GUI_T("S&how:"));
    show = gui_choice(row, 10);
    gui_choice_add(show, GUI_T("All lines"));
    gui_choice_add(show, GUI_T("Warnings"));
    gui_set_value(show, 0);
    gui_on(show, filter, 0);
    word_label = gui_label(row, GUI_T("&Lines with:"));
    word = gui_field(row, 16);
    gui_grow(word, 1);
    gui_on(word, filter, 0);
    summary = gui_label(row, "");               /* (2.40: the kinds ticked, in place of the word) */
    gui_grow(summary, 1);
    every = gui_button(row, GUI_T("&Every Kind"), every_kind, 0);
    memset(cols, 0, sizeof cols);
    for (i = 0; i < KCOLS; i++) {
        cols[i].size = sizeof cols[i];
        cols[i].head = c[i].head;
        cols[i].kind = c[i].kind;
        cols[i].width = c[i].width;
        cols[i].flags = c[i].flags;
    }
    memset(&m, 0, sizeof m);
    m.size = sizeof m;
    m.count = k_count, m.id = k_id, m.cell = k_cell, m.set = k_set, m.find = k_find;
    grid = gui_grid(page, cols, KCOLS, &m);     /* (2.40: the kinds, five rows in sight) */
    gui_size(grid, 0, (gui_font->height + 2) * 6 + 5);
    view = gui_code(page);
    gui_code_style(view, GUI_CODE_PLAIN);
    gui_grow(view, 1);
    row = gui_hbox(page, 6, 0);
    counts = gui_label(row, "");
    gui_grow(counts, 1);
    gui_button(row, GUI_T("&Find..."), find_open, 0);
    gui_button(row, GUI_T("&Copy"), copy_lines, 0);
    read_kinds();                               /* (the page made as this GLOS has it: the kinds, or the word) */
    if (kinds_known > 0)
        ticks_changed();
}
