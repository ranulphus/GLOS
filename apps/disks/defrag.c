/* Disk Tools' Defragment window (docs/v1/defrag.md, D3): a drive of GLOS's own DOS (a native start) defragmented
 * by FS's DEFRAG (API 2.16), the engine the shell's DEFRAG runs:
 *   - the drive chosen (the hard disks GLOS's DOS has), and looked at: its map drawn (a block a share of its
 *     clusters, coloured by what they are), the files in pieces, and the way it wants chosen for it;
 *   - Unfragment files only, or Full optimization (hidden files moved too, if asked); Start, and Stop (after the
 *     move under way: the drive is whole at every stop);
 *   - the map as the run changes it (the blocks being read and written lit), how far it has come, the moves;
 *   - at its end a notification, and the figures;
 *   - a block clicked names the file there.
 * Where GLOS refuses (a drive its own DOS hasn't, no memory), the window says why.
 *
 * The suite's lines (tests/gui/disks-defrag.txt): "DISKS defrag ..." on the output. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <glos/glos.h>
#include <glos/gui.h>

#include "defrag.h"

#define COLS 66                                 /* the map: COLS by ROWS blocks of CW by CH pixels */
#define ROWS 18
#define CW 8
#define CH 10
#define POLL_MS 250

static const unsigned colour[7] = {             /* GLOS_DEFRAG_C_: free (the field's: drawn apart), in use, in
                                                   pieces, staying, bad, being read, being written */
    0, 0x2F5FA8, 0xC8402B, 0x7A7A7A, 0x1A1A1A, 0x2E9E3E, 0xE0B020 };
static const char *const legend[7] = { GUI_N("Free"), GUI_N("In use"), GUI_N("In pieces"), GUI_N("Stays"),
                                       GUI_N("Bad"), GUI_N("Reading"), GUI_N("Writing") };

static struct {
    struct gui_window *w;
    struct gui_widget *drive, *map, *figures, *advice, *files, *full, *hidden, *progress, *named;
    struct gui_widget *look_b, *start_b, *stop_b;
    char letters[26];
    int nletters;
    struct glos_fs_defrag q;                    /* the run shown (q.handle 0: none) */
    unsigned char cells[COLS * ROWS];
    int have;                                   /* cells has a map */
    int going;                                  /* the run shown hasn't ended */
    int stop_asked;
} df;

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap;
    printf("DISKS defrag ");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

int defrag_running(void)
{
    return df.w && df.going && df.q.way != GLOS_DEFRAG_LOOK;
}

static void buttons(void)
{
    int moving = defrag_running();
    gui_enable(df.look_b, df.nletters && !df.going);
    gui_enable(df.start_b, df.nletters && !df.going);
    gui_enable(df.stop_b, moving && !df.stop_asked);
    gui_enable(df.drive, df.nletters && !df.going);
    gui_enable(df.files, !df.going);
    gui_enable(df.full, !df.going);
    gui_enable(df.hidden, !df.going);
}

static const char *way_text(unsigned way)
{
    return way == GLOS_DEFRAG_FULL ? GUI_T("Full optimization") : way == GLOS_DEFRAG_FILES
        ? GUI_T("Unfragment files only") : GUI_T("Analysis");
}

static void kb_text(unsigned kb, char *out, size_t room)        /* 8,424 KB; 12.3 MB */
{
    if (kb >= 10240)
        snprintf(out, room, "%u.%u MB", kb / 1024, kb % 1024 * 10 / 1024);
    else if (kb >= 1000)
        snprintf(out, room, "%u,%03u KB", kb / 1000, kb % 1000);
    else
        snprintf(out, room, "%u KB", kb);
}

/* The figures' line, and what the run's end says. */
static void show(void)
{
    struct glos_fs_defrag *q = &df.q;
    char text[300], kb[24];
    const char *advice = "";
    char d = (char)('A' + q->drive);
    unsigned s = q->seconds;
    kb_text(q->moved_kb, kb, sizeof kb);
    switch (q->state) {
    case GLOS_DEFRAG_ST_STARTING:
        snprintf(text, sizeof text, GUI_T("Checking %c: and looking at it..."), d);
        break;
    case GLOS_DEFRAG_ST_RUNNING:
        snprintf(text, sizeof text, GUI_T("%s, %c:  %u%%, %u moves, %s moved, %u:%02u"), way_text(q->way), d,
                 q->permille / 10, q->moves, kb, s / 60, s % 60);
        advice = GUI_T("Stop stops it after the move under way; the drive is whole at every stop.");
        break;
    case GLOS_DEFRAG_ST_DONE:
        if (q->way == GLOS_DEFRAG_LOOK) {
            snprintf(text, sizeof text, GUI_T("%c: has %u of %u files in pieces; its free space is in %u %s."), d,
                     q->in_pieces, q->files, q->free_runs, q->free_runs == 1 ? GUI_T("run") : GUI_T("runs"));
            advice = q->advice == GLOS_DEFRAG_LOOK ? GUI_T("It needs no defragmenting.")
                : q->advice == GLOS_DEFRAG_FULL ? GUI_T("Full optimization is recommended.")
                : GUI_T("Unfragment files only is recommended.");
        } else
        {
            static char more[160];
            snprintf(text, sizeof text, GUI_T("Done: %u files were in pieces, %u are; the free space is in %u runs. "
                     "%u moves (%s) in %u:%02u."), q->in_pieces_before, q->in_pieces, q->free_runs, q->moves, kb,
                     s / 60, s % 60);
            if (q->open_left || q->relooks) {   /* (D3: open files left be; the drive changed under it) */
                snprintf(more, sizeof more, GUI_T("%u open files were left as they were; it looked again %u times, "
                         "the drive having changed."), q->open_left, q->relooks);
                advice = more;
            }
        }
        break;
    case GLOS_DEFRAG_ST_STOPPED:
        snprintf(text, sizeof text, GUI_T("Stopped, the drive whole: %u files in pieces; %u moves (%s)."),
                 q->in_pieces, q->moves, kb);
        break;
    default:
        snprintf(text, sizeof text, "%s", q->text[0] ? q->text : GUI_T("GLOS couldn't do it."));
        break;
    }
    gui_set_text(df.figures, text);
    gui_set_text(df.advice, advice);
    gui_progress_set(df.progress, q->state == GLOS_DEFRAG_ST_DONE ? 1000 : (int)q->permille, 1000);
}

/* A run's look in: its state, figures and map. At its end: the line, the notification. */
static void poll(void)
{
    struct glos_fs_defrag *q = &df.q;
    char d = (char)('A' + q->drive);
    int r;
    if (!q->handle)
        return;
    q->map = (unsigned)df.cells, q->cells = sizeof df.cells;
    q->flags = df.stop_asked ? GLOS_DEFRAG_STOP : 0;
    r = glos_fs_defrag(q);
    q->map = 0;
    if (r != 0) {
        say("poll %c: error %d", d, r);
        df.going = 0;
        gui_timer(df.map, 0);
        buttons();
        return;
    }
    df.have = q->state != GLOS_DEFRAG_ST_STARTING && q->clusters;
    gui_damage(df.map);
    show();
    if (q->state == GLOS_DEFRAG_ST_STARTING || q->state == GLOS_DEFRAG_ST_RUNNING)
        return;
    df.going = 0;                               /* (ended: the handle kept, for a block's name) */
    gui_timer(df.map, 0);
    if (q->state == GLOS_DEFRAG_ST_DONE && q->way == GLOS_DEFRAG_LOOK) {
        gui_set_checked(q->advice == GLOS_DEFRAG_FILES ? df.files : df.full, 1);
        say("looked %c: advice=%u", d, q->advice);  /* (the script's line; the figures the case's, apart) */
        say("figures files=%u pieces=%u runs=%u", q->files, q->in_pieces, q->free_runs);
    } else if (q->state == GLOS_DEFRAG_ST_DONE || q->state == GLOS_DEFRAG_ST_STOPPED) {
        char text[160];
        int stopped = q->state == GLOS_DEFRAG_ST_STOPPED;
        say("%s %c: way=%u", stopped ? "stopped" : "done", d, q->way);
        say("figures moves=%u pieces=%u was=%u runs=%u open=%u relooks=%u", q->moves, q->in_pieces,
            q->in_pieces_before, q->free_runs, q->open_left, q->relooks);
        snprintf(text, sizeof text, stopped ? GUI_T("Stopped on %c:. The drive is whole; %u files are in pieces.")
                 : GUI_T("%c: is defragmented: %u files are in pieces, the free space in %u runs."), d, q->in_pieces,
                 q->free_runs);
        glos_notify(GUI_T("Disk Tools"), text, 0, 0, 0, 0);
    } else {
        say("refused %c: %s", d, q->text);
    }
    df.stop_asked = 0;
    buttons();
}

/* A run begun on the chosen drive: way GLOS_DEFRAG_. */
static void begin(unsigned way)
{
    int i = gui_value(df.drive), r;
    struct glos_fs_defrag *q = &df.q;
    if (i < 0 || i >= df.nletters || df.going)
        return;
    if (q->handle)
        glos_close(q->handle);
    memset(q, 0, sizeof *q);
    q->drive = (unsigned)(df.letters[i] - 'A');
    q->way = way;
    q->flags = way != GLOS_DEFRAG_LOOK && gui_checked(df.hidden) ? GLOS_DEFRAG_HIDDEN : 0;
    df.have = 0, df.stop_asked = 0;
    gui_set_text(df.named, GUI_T("Click a block to see whose it is."));
    gui_damage(df.map);
    r = glos_fs_defrag(q);
    if (r != 0) {
        q->handle = 0;
        q->state = GLOS_DEFRAG_ST_REFUSED;
        if (!q->text[0])
            snprintf(q->text, sizeof q->text, GUI_T("GLOS couldn't begin (error %d)."), r);
        say("refused %c: %s", df.letters[i], q->text);
        show();
        buttons();
        return;
    }
    say("begin %c: way=%u hidden=%u", df.letters[i], way, q->flags & GLOS_DEFRAG_HIDDEN ? 1u : 0u);
    df.going = 1;
    show();
    buttons();
    gui_timer(df.map, POLL_MS);
}

static void map_draw(struct gui_widget *w, struct gfx_surface *s)
{
    int i, x = w->r.x + 2, y = w->r.y + 2, lx;
    unsigned field = GUI_ROLE(GLOS_ROLE_FIELD), line = GUI_ROLE(GLOS_ROLE_LINE);
    gfx_fill(s, w->r.x, w->r.y, COLS * CW + 4, ROWS * CH + 4, field);
    gfx_frame(s, w->r.x, w->r.y, COLS * CW + 4, ROWS * CH + 4, line);
    for (i = 0; df.have && i < COLS * ROWS; i++) {
        int c = df.cells[i] < 7 ? df.cells[i] : 0, bx = x + i % COLS * CW, by = y + i / COLS * CH;
        if (c == GLOS_DEFRAG_C_FREE)
            gfx_frame(s, bx, by, CW - 1, CH - 1, GUI_ROLE(GLOS_ROLE_SHADE));
        else
            gfx_fill(s, bx, by, CW - 1, CH - 1, colour[c]);
    }
    y = w->r.y + ROWS * CH + 10;               /* (the legend under it) */
    gfx_fill(s, w->r.x, y - 2, w->r.w, gui_font->height + 4, GUI_ROLE(GLOS_ROLE_FACE));
    for (i = 0, lx = w->r.x; i < 7; i++) {
        if (i == GLOS_DEFRAG_C_FREE)
            gfx_frame(s, lx, y + 1, CW - 1, CH - 1, GUI_ROLE(GLOS_ROLE_SHADE));
        else
            gfx_fill(s, lx, y + 1, CW - 1, CH - 1, colour[i]);
        gui_draw_text(s, lx + CW + 3, y, gui_font, GUI_T(legend[i]), GUI_ROLE(GLOS_ROLE_FACE_TEXT));
        lx += CW + 3 + gfx_text_width(gui_font, GUI_T(legend[i]), -1) + 12;
    }
}

static int map_event(struct gui_widget *w, struct gui_ev *e)
{
    struct glos_fs_defrag n;
    int col, row;
    if (e->type == GUI_EV_TIMER) {
        poll();
        return 1;
    }
    if (e->type != GUI_EV_PRESS)
        return 0;
    col = (e->x - w->r.x - 2) / CW, row = (e->y - w->r.y - 2) / CH;
    if (!df.have || !df.q.handle || col < 0 || col >= COLS || row < 0 || row >= ROWS)
        return 1;
    memset(&n, 0, sizeof n);                    /* (the run's own figures left as they are) */
    n.handle = df.q.handle;
    n.flags = GLOS_DEFRAG_NAME;
    n.cells = COLS * ROWS, n.cell = (unsigned)(row * COLS + col);
    say("named");
    if (glos_fs_defrag(&n) == 0 && n.text[0]) {
        gui_set_text(df.named, n.text);
        say("name %u %s", n.cell, n.text);
    } else {
        gui_set_text(df.named, df.cells[n.cell] == GLOS_DEFRAG_C_FREE ? GUI_T("Free space")
                     : df.cells[n.cell] == GLOS_DEFRAG_C_BAD ? GUI_T("Bad clusters")
                     : GUI_T("A file that stays where it is (a system file)"));
        say("name %u -", n.cell);
    }
    return 1;
}

static void pressed(struct gui_widget *b, int what)
{
    int id = b->id;                             /* (the second argument is what happened: GUI_ON_CLICK) */
    (void)what;
    if (id == 1)
        begin(GLOS_DEFRAG_LOOK);
    else if (id == 2)
        begin(gui_checked(df.files) ? GLOS_DEFRAG_FILES : GLOS_DEFRAG_FULL);
    else if (id == 3 && defrag_running()) {
        df.stop_asked = 1;
        say("stop");
        buttons();
    } else if (id == 4 && df.w->on_close)
        df.w->on_close(df.w);
}

static void drive_chosen(struct gui_widget *w, int what)
{
    int i = gui_value(w);
    if (what == GUI_ON_SELECT && !df.going && i >= 0 && i < df.nletters
        && (!df.q.handle || (unsigned)(df.letters[i] - 'A') != df.q.drive))
        begin(GLOS_DEFRAG_LOOK);                /* (another drive: looked at) */
}

static void closed(struct gui_window *w)
{
    gui_timer(df.map, 0);
    if (df.q.handle)
        glos_close(df.q.handle);                /* (a run still going stops after the move under way) */
    if (df.going)
        say("closed while going");
    memset(&df, 0, sizeof df);
    gui_close(w);
}

static void find_drives(void)
{
    struct glos_fs_drive d[26];
    unsigned i, count = 0;
    char text[64];
    df.nletters = 0;
    if (glos_fs_drives(0, d, 26, &count) != 0)
        count = 0;
    for (i = 0; i < count && i < 26; i++) {
        if (d[i].kind != GLOS_DRIVE_HARD)
            continue;
        df.letters[df.nletters++] = (char)d[i].letter;
        if (d[i].flags & GLOS_DRIVE_DETAILS)
            snprintf(text, sizeof text, "%c:  %s  (%u MB, %s)", d[i].letter, d[i].label[0] ? d[i].label : GUI_T("no label"),
                     d[i].total_kb / 1024, d[i].system);
        else
            snprintf(text, sizeof text, "%c:", d[i].letter);
        gui_choice_add(df.drive, text);
    }
    if (!df.nletters)
        gui_choice_add(df.drive, GUI_T("(no hard disk)"));
    gui_set_value(df.drive, 0);
    say("drives %d", df.nletters);
}

void defrag_open(struct gui_window *owner)
{
    struct gui_widget *box, *line;
    if (df.w) {
        gui_show(df.w, 1);
        return;
    }
    df.w = gui_window(GUI_T("Defragment"), COLS * CW + 4 + 24, 0, 0);
    df.w->owner = owner;
    df.w->on_close = closed;
    gui_window_icon(df.w, "app-disks");
    box = gui_vbox(df.w->root, 6, 10);
    line = gui_hbox(box, 6, 0);
    gui_label(line, GUI_T("&Drive:"));
    df.drive = gui_choice(line, 30);
    gui_on(df.drive, drive_chosen, 0);
    df.look_b = gui_button(line, GUI_T("&Analyse"), pressed, 1);
    df.map = gui_canvas(box, COLS * CW + 4, ROWS * CH + 4 + 8 + gui_font->height + 4, map_draw, map_event);
    df.named = gui_label(box, GUI_T("Click a block to see whose it is."));
    df.figures = gui_label(box, "");
    df.advice = gui_label(box, "");
    df.progress = gui_progress(box, 1000);
    line = gui_hbox(box, 12, 0);
    df.files = gui_radio(line, GUI_T("&Unfragment files only"), NULL);
    df.full = gui_radio(line, GUI_T("&Full optimization"), df.files);
    gui_set_checked(df.full, 1);
    df.hidden = gui_check(line, GUI_T("Move &hidden files too"), 0);
    line = gui_hbox(box, 6, 0);
    gui_space(line, 0, 0);
    df.start_b = gui_button(line, GUI_T("&Start"), pressed, 2);
    df.start_b->flags |= GUI_DEFAULT;
    df.stop_b = gui_button(line, GUI_T("S&top"), pressed, 3);
    gui_button(line, GUI_T("Close"), pressed, 4)->flags |= GUI_CANCEL;
    find_drives();
    buttons();
    gui_show(df.w, 1);
    gui_focus(df.start_b);
    say("open");
    if (df.nletters)
        begin(GLOS_DEFRAG_LOOK);
    else
        gui_set_text(df.figures, GUI_T("GLOS has no hard disk here to defragment."));
}
