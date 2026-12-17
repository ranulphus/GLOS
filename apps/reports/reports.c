/* REPORTS: the desktop's side of GLOS's error reports (docs/v1/update-plan.md 5, the owner's choices of 2026-12-16:
 * crash reports asked about each time, reports sent by hand; "As built: the desktop's side").
 *
 *   REPORTS /CRASH FILE [FILE ...]    "A program crashed": the crash report shown as it will be sent (its program
 *                                     named from its first line), Send or Don't Send, and "Do the same next time,
 *                                     without asking" ([report] send = always or never). FILE: a path, or a name in
 *                                     GLOS's CRASH folder (CRASH003.TXT). Several (the desktop's start offers up to
 *                                     three): one after another. The desktop starts it (kernel/wm/deskcrash.c) when
 *                                     [report] send = ask, the default.
 *   REPORTS [/SEND]                   "Send a Report": the user's note, what goes with it (three ticks: the log, the
 *                                     PC's devices, the settings), Preview..., Send, or Save Without Sending; the
 *                                     report's id shown to copy. The Control Panel's Updates page and the Start menu
 *                                     start it.
 *
 * GLOS's REPORT (apps/report) does the work, run as a line of GLOS's shell (as the Control Panel runs CLOCK), its
 * words read as it goes, the window never waiting. REPORT /? first: what this REPORT takes, by its usage. Each of
 * its newer words is used only when the usage names it, so that main's REPORT keeps today's behaviour (it would
 * take an option it doesn't know for a hand report's note, and send it):
 *   /PREVIEW     REPORT /QUIET /CRASH FILE /PREVIEW (or a hand report's /PREVIEW): exactly what Send would send,
 *                nothing kept or sent; the crash dialog shows it (else the crash file alone), Send a Report's
 *                Preview... in a window of its own;
 *   /DECLINE     REPORT /DECLINE FILE: Don't Send's (the crash file to CRASH\KEPT, never offered again; else it is
 *                left where it is, REPORT's rules deciding what becomes of it);
 *   /NOLOG /NODEVICES /NOSETTINGS   the ticks (else shown ticked and greyed: all three go).
 * Send: REPORT /CRASH FILE (on success REPORT moves the file to CRASH\SENT); REPORT [/NO...] [/SAVE] "NOTE" for a
 * hand report.
 *
 * Lines on stdout: "REPORTS start crash N" or "start send", "REPORTS run ARGS", "REPORTS can WORDS" (what REPORT /?
 * named of preview, decline, parts), "REPORTS preview BYTES", "REPORTS sent ID", "REPORTS saved FILE", "REPORTS failed
 * WHY", "REPORTS declined NAME" or "dont-send NAME" (no /DECLINE), "REPORTS setting send = always|never", "REPORTS
 * parts chosen|all", "REPORTS end". */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <glos/glos.h>
#include <glos/gui.h>

#define MAX_CRASH 8
#define NOTE_MAX 380                    /* REPORT's note: 400 bytes, the header's one line */
#define SHOW_MAX (32 * 1024)            /* a crash file's text shown (REPORT sends its first 32 KB) */
#define PREVIEW_MAX (1100 * 1024)       /* a preview's words kept (a hand report is 1 MB at most) */

static char home[128];
static struct gui_window *win;
static int crash_mode;
static int can_preview, can_decline, can_parts; /* (REPORT /?'s usage named /PREVIEW, /DECLINE, /NOLOG ...) */

/* ---- REPORT, a line of GLOS's shell: one at a time, read as it goes */

enum { JK_PROBE = 1, JK_PREVIEW, JK_SEND, JK_DECLINE };
static glos_handle job;
static int job_kind;
static char job_out[4096];                      /* its last words (REPORT's line is its last) */
static unsigned job_n;
static char *job_all;                           /* a preview's: all of them (malloc'd; the done function's then) */
static size_t job_all_n, job_all_room;
static void (*job_done)(int code, const char *text);
static void (*job_said)(const char *what);      /* REPORT's own progress ("glos cpu", "sending 4182 bytes") */
static char said_line[160];
static unsigned said_n;

static void job_line(void)                      /* a line of REPORT's: its progress said */
{
    char what[120];
    unsigned n;
    said_line[said_n] = 0;
    if (said_n && said_line[said_n - 1] == '\r')
        said_line[said_n - 1] = 0;
    said_n = 0;
    if (strncmp(said_line, "REPORT: ", 8) || !job_said)
        return;
    if (!strncmp(said_line + 8, "sending ", 8)) {
        unsigned long bytes = strtoul(said_line + 16, NULL, 10);
        snprintf(what, sizeof what, GUI_T("Sending %lu bytes to GLOS's server..."), bytes);
    } else {
        for (n = 0; said_line[8 + n] && said_line[8 + n] != '(' && n < 60; n++)
            ;
        snprintf(what, sizeof what, GUI_T("Gathering: %.*s..."), (int)(n && said_line[8 + n - 1] == ' ' ? n - 1 : n),
                 said_line + 8);
    }
    job_said(what);
}

static void keep_all(const char *b, int r)
{
    if (!job_all || job_all_n + (size_t)r + 1 > PREVIEW_MAX)
        return;
    if (job_all_n + (size_t)r + 1 > job_all_room) {
        size_t room = job_all_room * 2;
        char *p;
        while (room < job_all_n + (size_t)r + 1)
            room *= 2;
        if (!(p = realloc(job_all, room)))
            return;
        job_all = p, job_all_room = room;
    }
    memcpy(job_all + job_all_n, b, (size_t)r);
    job_all_n += (size_t)r;
    job_all[job_all_n] = 0;
}

static void job_tick(void *arg)
{
    struct glos_job_status st;
    char b[512];
    int r, s, k;
    void (*done)(int, const char *);
    (void)arg;
    for (s = 0; s < 2; s++)
        while ((r = glos_job_read(job, s ? GLOS_JOB_ERR : GLOS_JOB_OUT, b, sizeof b)) > 0) {
            keep_all(b, r);
            for (k = 0; k < r; k++) {
                if (job_n == sizeof job_out - 1) {
                    memmove(job_out, job_out + sizeof job_out / 2, job_n - sizeof job_out / 2);
                    job_n -= sizeof job_out / 2;
                }
                job_out[job_n++] = b[k];
                if (b[k] == '\n')
                    job_line();
                else if (said_n < sizeof said_line - 1)
                    said_line[said_n++] = b[k];
            }
        }
    job_out[job_n] = 0;
    memset(&st, 0, sizeof st);
    st.size = sizeof st;
    if (glos_job_status(job, &st) == 0 && st.state != GLOS_JS_DONE)
        return;
    gui_idle(job_tick, NULL, 0);
    glos_close(job);
    job = 0;
    job_kind = 0;
    done = job_done;
    job_done = NULL;
    if (done)
        done(st.state == GLOS_JS_DONE ? (int)st.code : 126, job_all ? job_all : job_out);
    free(job_all);
    job_all = NULL;
}

/* REPORT with args, a job of kind JK_ (a preview's words kept whole): 0, or -1 (GLOS refused the line: done isn't
   called) */
static int report(int kind, const char *args, void (*done)(int code, const char *text), void (*said)(const char *what))
{
    char line[1024];
    if (job)
        return -1;
    snprintf(line, sizeof line, "%s\\REPORT.EXE %s", home, args);
    job_n = said_n = 0;
    job_out[0] = 0;
    job_all_n = 0;
    job_all_room = 65536;
    if (kind == JK_PREVIEW && (job_all = malloc(job_all_room)) != NULL)
        job_all[0] = 0;
    if (!(job = glos_job_run(line, home, NULL, GLOS_RUN_SHELL, 0, NULL))) {
        free(job_all);
        job_all = NULL;
        return -1;
    }
    job_kind = kind;
    job_done = done;
    job_said = said;
    gui_idle(job_tick, NULL, 150);
    printf("REPORTS run %s\n", args);
    fflush(stdout);
    return 0;
}

/* REPORT /?'s usage: what this REPORT takes (main's names none of these) */
static void usage_read(const char *text)
{
    can_preview = strstr(text, "/PREVIEW") != NULL;
    can_decline = strstr(text, "/DECLINE") != NULL;
    can_parts = strstr(text, "/NOLOG") && strstr(text, "/NOSETTINGS") && strstr(text, "/NODEVICES");
    printf("REPORTS can%s%s%s%s\n", can_preview ? " preview" : "", can_decline ? " decline" : "",
           can_parts ? " parts" : "", can_preview || can_decline || can_parts ? "" : " none");
    fflush(stdout);
}

/* text's last line that begins with head, copied whole (its end gone) into out: 1, or 0 none */
static int last_line(const char *text, const char *head, char *out, size_t room)
{
    const char *p, *found = NULL;
    size_t n = strlen(head), k;
    for (p = text; *p; ) {
        if (!strncmp(p, head, n))
            found = p;
        while (*p && *p != '\n')
            p++;
        if (*p)
            p++;
    }
    if (!found)
        return 0;
    for (k = 0; found[k] && found[k] != '\n' && found[k] != '\r' && k + 1 < room; k++)
        out[k] = found[k];
    out[k] = 0;
    return 1;
}

/* key=VALUE's value in a line (to its next space) */
static void field_of(const char *line, const char *key, char *out, size_t room)
{
    const char *p = strstr(line, key);
    size_t n = 0;
    if (p && (p == line || p[-1] == ' '))
        for (p += strlen(key); *p && *p != ' ' && n + 1 < room; p++)
            out[n++] = *p;
    out[n] = 0;
}

/* REPORT's words after a send or a save: what the window says, two lines (1 sent, 2 saved, 0 failed), the id, the
   file */
static int outcome(const char *text, int code, char *id, size_t idroom, char *file, size_t froom, char *says,
                   size_t sroom, char *more, size_t mroom)
{
    char line[400];
    id[0] = file[0] = more[0] = 0;
    if (last_line(text, "REPORT sent id=", line, sizeof line)) {
        field_of(line, "id=", id, idroom);
        field_of(line, "file=", file, froom);
        snprintf(says, sroom, GUI_T("Sent. Its number, for GLOS's makers to find it:"));
        return 1;
    }
    if (last_line(text, "REPORT saved ", line, sizeof line)) {
        field_of(line, "file=", file, froom);
        snprintf(says, sroom, GUI_T("Saved, not sent: %s."), file);
        snprintf(more, mroom, GUI_T("REPORT /SEND sends it later."));
        return 2;
    }
    if (last_line(text, "REPORT failed: ", line, sizeof line)) {
        char *why = line + 15, *kept = strstr(why, " (kept");
        int waiting = kept && !strncmp(kept, " (kept, waiting", 15);
        if (kept)
            *kept = 0;
        snprintf(says, sroom, GUI_T("Not sent: %s."), why);
        if (waiting)
            snprintf(more, mroom, GUI_T("It is kept, and will be sent when the network answers."));
        else if (kept)
            snprintf(more, mroom, GUI_T("It is kept in GLOS's REPORTS folder."));
        return 0;
    }
    if (code == 126)
        snprintf(says, sroom, GUI_T("Not sent: GLOS's REPORT program couldn't be run."));
    else
        snprintf(says, sroom, GUI_T("Not sent: REPORT said nothing (its exit code %d)."), code);
    return 0;
}

/* A preview's words, if they are a report (GLOS-REPORT 1 first; REPORT's shell line may put a line end or two
   before it): where it begins, else NULL */
static const char *preview_text(const char *text)
{
    const char *p = strstr(text, "GLOS-REPORT 1");
    return p && (size_t)(p - text) < 16 ? p : NULL;
}

/* what the window says: two lines */
static void say2(struct gui_widget *a, struct gui_widget *b, const char *one, const char *two)
{
    gui_set_text(a, one);
    gui_set_text(b, two);
    gui_visible(b, two[0] != 0);                /* (no second line: no gap) */
}

/* A field showing text the user may choose and copy, not change: put back if typed in */
static void keep_text(struct gui_widget *w, int ev)
{
    const char *want = w->user;
    (void)ev;
    if (want && strcmp(gui_get_text(w), want))
        gui_set_text(w, want);
}

static char shown_id[32];

static void copy_id(struct gui_widget *b, int ev)
{
    (void)b, (void)ev;
    if (shown_id[0])
        gui_clip_set(shown_id, strlen(shown_id));
}

static struct gui_widget *id_box(struct gui_widget *parent, struct gui_widget **row_out)
{
    struct gui_widget *row = gui_hbox(parent, 6, 0), *f;
    f = gui_field(row, 20);
    f->user = shown_id;
    gui_on(f, keep_text, 0);
    gui_button(row, GUI_T("C&opy"), copy_id, 0);
    gui_space(row, 0, 0);
    gui_visible(row, 0);
    *row_out = row;
    return f;
}

static void show_id(struct gui_widget *field, struct gui_widget *row, const char *id)
{
    snprintf(shown_id, sizeof shown_id, "%s", id);
    gui_set_text(field, shown_id);
    gui_visible(row, id[0] != 0);
}

static void set_mode(const char *mode)          /* [report] send, as the Control Panel's Updates page sets it */
{
    char why[160];
    unsigned when = 0;
    if (glos_setting_set("report", "send", mode, &when, why, sizeof why) != 0)
        gui_message(win, GUI_T("Crash Report"), GUI_T("GLOS didn't take the setting."), GUI_MB_OK);
    printf("REPORTS setting send = %s\n", mode);
    fflush(stdout);
}

/* text, its size n, into a read-only view (a copy, malloc'd: the view's from now on) */
static void view_set(struct gui_widget *view, const char *text, size_t n)
{
    char *copy = malloc(n + 1);
    if (!copy)
        return;
    memcpy(copy, text, n);
    copy[n] = 0;
    gui_code_set(view, copy, n);
}

/* Closed while a send (or a decline) is under way: asked first (REPORT is stopped with the window); a look at what
   REPORT takes, or a preview, just goes */
static int may_close(struct gui_window *w, const char *title)
{
    return !job || job_kind == JK_PROBE || job_kind == JK_PREVIEW
        || gui_message(w, title, GUI_T("A report is being sent. Close anyway, and stop it?"), GUI_MB_YESNO) == GUI_YES;
}

/* ---- /CRASH: the dialog */

static char crash_path[MAX_CRASH][160];
static int ncrash, at;
static struct gui_widget *c_head, *c_prog, *c_what, *c_which, *c_intro[2], *c_text, *c_same, *c_says, *c_more, *c_id;
static struct gui_widget *c_idrow, *c_send, *c_dont, *c_next;
static int c_busy;

static const char *name_of(const char *path)
{
    const char *b = strrchr(path, '\\');
    return b ? b + 1 : path;
}

/* "vec=0e": what it was, in words */
static const char *vector_words(unsigned v)
{
    switch (v) {
    case 0x00: return GUI_T("a division by zero");
    case 0x06: return GUI_T("an instruction the processor doesn't have");
    case 0x0C: return GUI_T("a stack fault");
    case 0x0D: return GUI_T("a general protection fault");
    case 0x0E: return GUI_T("a page fault");
    }
    return NULL;
}

static void crash_buttons(int on)               /* Send, Don't Send and the check: usable, or greyed (working) */
{
    gui_enable(c_send, on);
    gui_enable(c_dont, on);
    gui_enable(c_same, on);
}

static void crash_intro(int preview)            /* what the text shown is */
{
    if (preview) {
        gui_set_text(c_intro[0], GUI_T("This is the report exactly as it will be sent: the crash, the PC's processor and"));
        gui_set_text(c_intro[1], GUI_T("devices, the end of GLOS's log; never your files, the PC's name or its addresses."));
    } else {
        gui_set_text(c_intro[0], GUI_T("This is the report as it will be sent. With it go the PC's processor and devices and the"));
        gui_set_text(c_intro[1], GUI_T("end of GLOS's log: never your files, the PC's name or its addresses."));
    }
}

static void crash_said(const char *what) { gui_set_text(c_says, what); }

static void crash_previewed(int code, const char *text)
{
    const char *p = preview_text(text);
    (void)code;
    c_busy = 0;
    if (p) {                                    /* (else the crash file stays: REPORT couldn't gather it now) */
        view_set(c_text, p, strlen(p));
        crash_intro(1);
        printf("REPORTS preview %u\n", (unsigned)strlen(p));
        say2(c_says, c_more, "", "");
    } else {
        say2(c_says, c_more, GUI_T("REPORT gave no preview: shown is the crash report alone."), "");
    }
    fflush(stdout);
    crash_buttons(1);
    gui_focus(c_send);
}

static void crash_preview(void)                 /* REPORT's preview of this report, if it makes one */
{
    char args[220];
    if (!can_preview) {
        crash_buttons(1);
        gui_focus(c_send);
        return;
    }
    snprintf(args, sizeof args, "/QUIET /CRASH %s /PREVIEW", crash_path[at]);
    if (report(JK_PREVIEW, args, crash_previewed, NULL) != 0) {
        crash_buttons(1);
        return;
    }
    c_busy = 1;
    say2(c_says, c_more, GUI_T("Working: gathering the report as it will be sent..."), "");
}

static void crash_show(void)
{
    char head[200], line[200], prog[120], why[40], vec[8], *text;
    size_t n = 0, k;
    void *f;
    const char *path = crash_path[at];
    text = malloc(SHOW_MAX + 64);
    head[0] = prog[0] = why[0] = vec[0] = 0;
    if (text && (f = gui_fopen(path, "rb")) != NULL) {
        n = fread(text, 1, SHOW_MAX, f);
        fclose(f);
        text[n] = 0;
        if (n == SHOW_MAX)
            n += (size_t)sprintf(text + n, "\r\n(the rest isn't sent)\r\n");
    } else if (text) {
        n = (size_t)snprintf(text, SHOW_MAX, GUI_T("(%s can't be read: it may have been sent or removed already.)"),
                             path);
    }
    if (text) {
        for (k = 0; k < n && text[k] != '\n' && k < sizeof head - 1; k++)
            head[k] = text[k];
        head[k] = 0;
        if (k && head[k - 1] == '\r')
            head[k - 1] = 0;
    }
    if (!strncmp(head, "GLOS-CRASH kind=panic", 21)) {
        char said[80];                          /* (its log's GLOS-PANIC line: what GLOS said as it stopped) */
        gui_set_text(c_head, GUI_T("GLOS stopped last time (a panic)"));
        gui_set_text(c_prog, GUI_T("Program: GLOS itself"));
        if (text && last_line(text, "GLOS-PANIC ", said, sizeof said))
            snprintf(line, sizeof line, GUI_T("What: %s"), said + 11);
        else
            snprintf(line, sizeof line, GUI_T("What: the kernel stopped; the report has its last words."));
        gui_set_text(c_what, line);
    } else {
        field_of(head, "prog=", prog, sizeof prog);
        field_of(head, "why=", why, sizeof why);
        field_of(head, "vec=", vec, sizeof vec);
        gui_set_text(c_head, GUI_T("A program crashed"));
        snprintf(line, sizeof line, GUI_T("Program: %s"), prog[0] && strcmp(prog, "?") ? prog : GUI_T("(not named)"));
        gui_set_text(c_prog, line);
        for (k = 0; vec[k]; k++)
            vec[k] = (char)(vec[k] >= 'a' && vec[k] <= 'f' ? vec[k] - 32 : vec[k]);
        if (!strcmp(why, "exception") && vec[0] && vector_words((unsigned)strtoul(vec, NULL, 16)))
            snprintf(line, sizeof line, GUI_T("What: %s (exception %sh)"), vector_words((unsigned)strtoul(vec, NULL, 16)),
                     vec);
        else if (why[0])
            snprintf(line, sizeof line, GUI_T("What: %s%s%s%s"), why, vec[0] ? GUI_T(", exception ") : "", vec,
                     vec[0] ? "h" : "");
        else
            snprintf(line, sizeof line, GUI_T("What: (the report doesn't say)"));
        gui_set_text(c_what, line);
    }
    if (ncrash > 1)
        snprintf(line, sizeof line, GUI_T("Report: %s (%d of %d)"), name_of(path), at + 1, ncrash);
    else
        snprintf(line, sizeof line, GUI_T("Report: %s"), name_of(path));
    gui_set_text(c_which, line);
    if (text)
        gui_code_set(c_text, text, n);         /* (the view's from now on) */
    crash_intro(0);
    say2(c_says, c_more, "", "");
    show_id(c_id, c_idrow, "");
    crash_buttons(0);                           /* (until REPORT /? and the preview have answered) */
    gui_set_checked(c_same, 0);                 /* (each report's own choice) */
    gui_visible(c_send, 1);
    gui_visible(c_dont, 1);
    gui_visible(c_next, 0);
}

static void crash_next(void)                    /* the next report, or the end */
{
    if (++at >= ncrash) {
        gui_close(win);
        return;
    }
    crash_show();
    crash_preview();
}

static void crash_probed(int code, const char *text)
{
    (void)code;
    c_busy = 0;
    usage_read(text);
    say2(c_says, c_more, "", "");
    crash_preview();
}

static void crash_sent(int code, const char *text)
{
    char id[32], file[160], says[300], more[160];
    int r = outcome(text, code, id, sizeof id, file, sizeof file, says, sizeof says, more, sizeof more);
    c_busy = 0;
    say2(c_says, c_more, says, more);
    show_id(c_id, c_idrow, r == 1 ? id : "");
    if (r == 1)
        printf("REPORTS sent %s\n", id);
    else
        printf("REPORTS failed %s%s%s\n", says, more[0] ? " " : "", more);
    fflush(stdout);
    gui_visible(c_send, 0);
    gui_visible(c_dont, 0);
    gui_set_text(c_next, at + 1 < ncrash ? GUI_T("&Next") : GUI_T("&Close"));
    gui_visible(c_next, 1);
    gui_focus(c_next);
}

static void crash_declined(int code, const char *text)
{
    char line[300];
    (void)code;
    c_busy = 0;
    if (last_line(text, "REPORT declined ", line, sizeof line))
        printf("REPORTS declined %s\n", name_of(crash_path[at]));
    else                                        /* (not moved: the file left where it was, as without /DECLINE) */
        printf("REPORTS failed %s\n", last_line(text, "REPORT failed: ", line, sizeof line) ? line + 15 : "no answer");
    fflush(stdout);
    crash_next();
}

static void crash_button(struct gui_widget *b, int ev)
{
    char args[220];
    int what = b->id;                           /* (1 Send, 2 Don't Send, 3 Next or Close) */
    (void)ev;
    if (c_busy)
        return;
    if (what == 3) {
        crash_next();
        return;
    }
    if (gui_checked(c_same))                    /* the same next time, without asking */
        set_mode(what == 1 ? "always" : "never");
    if (what == 2) {                            /* Don't Send: declined (CRASH\KEPT, never offered again), or left */
        if (!can_decline) {
            printf("REPORTS dont-send %s\n", name_of(crash_path[at]));
            fflush(stdout);
            crash_next();
            return;
        }
        snprintf(args, sizeof args, "/DECLINE %s", crash_path[at]);
        if (report(JK_DECLINE, args, crash_declined, NULL) != 0) {
            crash_next();
            return;
        }
        c_busy = 1;
        crash_buttons(0);
        return;
    }
    snprintf(args, sizeof args, "/CRASH %s", crash_path[at]);
    if (report(JK_SEND, args, crash_sent, crash_said) != 0) {
        gui_set_text(c_says, GUI_T("GLOS couldn't run REPORT now: try again."));
        return;
    }
    c_busy = 1;
    say2(c_says, c_more, GUI_T("Working: sending the report..."), "");
    crash_buttons(0);
}

static void crash_close(struct gui_window *w)
{
    if (may_close(w, GUI_T("Crash Report")))
        gui_close(w);
}

static void crash_window(void)
{
    struct gui_widget *box, *row;
    win = gui_window(GUI_T("Crash Report"), 540, 400, 0);
    gui_window_icon(win, "warning");
    win->on_close = crash_close;
    box = gui_vbox(win->root, 4, 10);
    gui_grow(box, 1);
    c_head = gui_label(box, "");
    gui_label_style(c_head, gui_bold, GFX_NONE, -1);
    c_prog = gui_label(box, "");
    c_what = gui_label(box, "");
    c_which = gui_label(box, "");
    c_intro[0] = gui_label(box, "");
    c_intro[1] = gui_label(box, "");
    c_text = gui_code(box);
    gui_code_style(c_text, GUI_CODE_PLAIN | GUI_CODE_READONLY | GUI_CODE_WRAP);
    gui_grow(c_text, 1);
    c_same = gui_check(box, GUI_T("&Do the same next time, without asking"), 0);
    c_says = gui_label(box, "");
    c_more = gui_label(box, "");
    c_id = id_box(box, &c_idrow);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    c_send = gui_button(row, GUI_T("&Send"), crash_button, 1);
    c_send->flags |= GUI_DEFAULT;
    c_dont = gui_button(row, GUI_T("Do&n't Send"), crash_button, 2);
    c_dont->flags |= GUI_CANCEL;
    c_next = gui_button(row, GUI_T("&Close"), crash_button, 3);
    crash_show();
    if (report(JK_PROBE, "/?", crash_probed, NULL) != 0)
        crash_probed(126, "");
    else
        say2(c_says, c_more, GUI_T("Working: asking REPORT what it can do..."), "");
}

/* ---- Send a Report */

static struct gui_widget *s_note, *s_tick[3], *s_ticks_say, *s_says, *s_more, *s_id, *s_idrow, *s_send, *s_save;
static struct gui_widget *s_preview;
static int s_known;                             /* REPORT /? has answered */
static const char *const tick_opt[3] = { "/NOLOG", "/NODEVICES", "/NOSETTINGS" };

static void send_enable(int on)
{
    int i;
    gui_enable(s_send, on && s_known);
    gui_enable(s_save, on && s_known);
    gui_enable(s_preview, on && s_known);
    for (i = 0; i < 3; i++)
        gui_enable(s_tick[i], on && can_parts);
}

static void send_probed(int code, const char *text)
{
    (void)code;
    usage_read(text);
    s_known = 1;
    say2(s_says, s_more, "", "");
    if (!can_parts) {                           /* (no usage at all: REPORT didn't run; Send says why, if so) */
        gui_set_text(s_ticks_say, strstr(text, "usage: REPORT")
                     ? GUI_T("This GLOS's REPORT sends all three: it can't leave one out.")
                     : GUI_T("REPORT didn't say what it can leave out: all three go."));
        gui_visible(s_ticks_say, 1);
    }
    gui_visible(s_preview, can_preview);
    printf("REPORTS parts %s\n", can_parts ? "chosen" : "all");
    fflush(stdout);
    send_enable(1);
}

static void send_said(const char *what) { gui_set_text(s_says, what); }

static void send_done(int code, const char *text)
{
    char id[32], file[160], says[300], more[160];
    int r = outcome(text, code, id, sizeof id, file, sizeof file, says, sizeof says, more, sizeof more);
    say2(s_says, s_more, says, more);
    show_id(s_id, s_idrow, r == 1 ? id : "");
    if (r == 1 || r == 2)
        printf(r == 1 ? "REPORTS sent %s\n" : "REPORTS saved %s\n", r == 1 ? id : file);
    else
        printf("REPORTS failed %s%s%s\n", says, more[0] ? " " : "", more);
    fflush(stdout);
    send_enable(1);
}

/* Preview...'s window: the report as Send would send it, read-only */
static struct gui_window *pv_win;

static void pv_close(struct gui_widget *b, int ev)
{
    (void)b, (void)ev;
    if (pv_win)
        gui_close(pv_win);
    pv_win = NULL;
}

static void pv_closed(struct gui_window *w)
{
    gui_close(w);
    pv_win = NULL;
}

static void send_previewed(int code, const char *text)
{
    struct gui_widget *box, *row, *view;
    const char *p = preview_text(text);
    (void)code;
    send_enable(1);
    if (!p) {
        say2(s_says, s_more, GUI_T("REPORT gave no preview."), "");
        return;
    }
    say2(s_says, s_more, "", "");
    if (pv_win)
        gui_close(pv_win);
    pv_win = gui_window(GUI_T("Report Preview"), 560, 400, 0);
    pv_win->owner = win;
    pv_win->on_close = pv_closed;
    box = gui_vbox(pv_win->root, 4, 10);
    gui_grow(box, 1);
    gui_label(box, GUI_T("This is the report exactly as Send would send it now (the log goes on growing):"));
    view = gui_code(box);
    gui_code_style(view, GUI_CODE_PLAIN | GUI_CODE_READONLY);
    gui_grow(view, 1);
    view_set(view, p, strlen(p));
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("&Close"), pv_close, 0)->flags |= GUI_DEFAULT | GUI_CANCEL;
    gui_show(pv_win, 1);
    gui_focus(view);
    printf("REPORTS preview %u\n", (unsigned)strlen(p));
    fflush(stdout);
}

/* The note as REPORT's last argument: one line in quotation marks, the shell's own signs (< > | & % ^) and
   quotation marks made harmless; "" for none */
static void note_arg(const char *in, char *out, size_t room)
{
    size_t n = 0, i;
    int space = 1;
    for (i = 0; in[i] && n + 8 < room && n < NOTE_MAX; i++) {
        char c = in[i];
        const char *put = NULL;
        if (c == '\r' || c == '\n' || c == '\t')
            c = ' ';
        if (c == ' ' && space)
            continue;                           /* (spaces together, and at the start: one) */
        space = c == ' ';
        switch (c) {
        case '"': c = '\''; break;
        case '<': c = '('; break;
        case '>': c = ')'; break;
        case '|': c = '/'; break;
        case '&': c = '+'; break;
        case '^': c = ' '; break;
        case '%': put = " pc"; break;
        }
        if (put) {
            for (; *put && n + 8 < room; put++)
                out[1 + n++] = *put;
            continue;
        }
        out[1 + n++] = c;
    }
    while (n && out[n] == ' ')
        n--;
    if (n && out[n] == '\\')                    /* (a backslash before the closing mark would escape it) */
        out[1 + n++] = '.';
    if (!n) {
        out[0] = 0;
        return;
    }
    out[0] = '"';
    out[1 + n] = '"';
    out[2 + n] = 0;
    if (out[1] == '/')                          /* (a note that begins as an option would be taken for one) */
        out[1] = '-';
}

static void send_close(struct gui_window *w)
{
    if (may_close(w, GUI_T("Send a Report")))
        gui_close(w);
}

static void send_button(struct gui_widget *b, int ev)
{
    char args[600], note[NOTE_MAX + 8], arg[NOTE_MAX + 64];
    size_t at_ = 0, len;
    int i, what = b->id, r;                     /* (1 Send, 2 Save Without Sending, 3 Close, 4 Preview...) */
    (void)ev;
    if (what == 3) {
        send_close(win);
        return;
    }
    len = gui_editor_get(s_note, note, sizeof note - 1);       /* (its length: as much as fits copied, no NUL) */
    note[len < sizeof note - 1 ? len : sizeof note - 1] = 0;
    note_arg(note, arg, sizeof arg);
    args[0] = 0;
    if (what == 4)
        at_ += (size_t)snprintf(args + at_, sizeof args - at_, "/QUIET /PREVIEW ");
    for (i = 0; can_parts && i < 3; i++)
        if (!gui_checked(s_tick[i]))
            at_ += (size_t)snprintf(args + at_, sizeof args - at_, "%s ", tick_opt[i]);
    if (what == 2)
        at_ += (size_t)snprintf(args + at_, sizeof args - at_, "/SAVE ");
    snprintf(args + at_, sizeof args - at_, "%s", arg);
    if (at_ && !arg[0])
        args[at_ - 1] = 0;
    r = what == 4 ? report(JK_PREVIEW, args, send_previewed, send_said) : report(JK_SEND, args, send_done, send_said);
    if (r != 0) {
        gui_set_text(s_says, GUI_T("GLOS couldn't run REPORT now: try again."));
        return;
    }
    say2(s_says, s_more, what == 4 ? GUI_T("Working: gathering the report to show it...")
                         : what == 2 ? GUI_T("Working: gathering the report...")
                         : GUI_T("Working: gathering and sending the report..."), "");
    if (what != 4)
        show_id(s_id, s_idrow, "");
    send_enable(0);
}

static void send_window(void)
{
    static const char *const ticks[3] = { GUI_N("GLOS's &log (and the crash reports not sent yet)"),
                                          GUI_N("This PC's &devices (processor, cards, PCI, USB, display, sound)"),
                                          GUI_N("Its se&ttings (GLOS.CFG, without passwords or keys)") };
    struct gui_widget *box, *row, *g;
    int i;
    win = gui_window(GUI_T("Send a Report"), 520, 380, 0);
    gui_window_icon(win, "app-mail");
    win->on_close = send_close;
    box = gui_vbox(win->root, 4, 10);
    gui_grow(box, 1);
    gui_label(box, GUI_T("&What went wrong, or what is this PC (a card GLOS should know)?"));
    s_note = gui_editor(box);
    gui_editor_wrap(s_note, 1);
    gui_grow(s_note, 1);
    g = gui_group(box, GUI_T("What goes with it"));
    for (i = 0; i < 3; i++)
        s_tick[i] = gui_check(g, GUI_T(ticks[i]), 1);
    s_ticks_say = gui_label(g, "");
    gui_visible(s_ticks_say, 0);                /* (main's REPORT: said, once REPORT /? has answered) */
    gui_label(g, GUI_T("Always: your note, GLOS's version and a random number for this PC; never its name"));
    gui_label(g, GUI_T("or its addresses."));
    s_says = gui_label(box, "");
    s_more = gui_label(box, "");
    gui_visible(s_more, 0);
    s_id = id_box(box, &s_idrow);
    row = gui_hbox(box, 6, 0);
    s_preview = gui_button(row, GUI_T("&Preview..."), send_button, 4);
    gui_visible(s_preview, 0);                  /* (a REPORT that names /PREVIEW) */
    gui_space(row, 0, 0);
    s_save = gui_button(row, GUI_T("Sa&ve Without Sending"), send_button, 2);
    s_send = gui_button(row, GUI_T("&Send"), send_button, 1);
    gui_button(row, GUI_T("&Close"), send_button, 3)->flags |= GUI_CANCEL;
    send_enable(0);
    gui_set_text(s_says, GUI_T("Working: asking REPORT what it can leave out..."));
    if (report(JK_PROBE, "/?", send_probed, NULL) != 0)
        send_probed(126, "");
    gui_focus(s_note);
}

int main(int argc, char **argv)
{
    int i;
    if (gui_init(argc, argv) != 0) {
        printf("REPORTS no GLOS\n");
        return 1;
    }
    snprintf(home, sizeof home, "%s", glos_home());
    if (home[0] && home[strlen(home) - 1] == '\\')
        home[strlen(home) - 1] = 0;
    for (i = 1; i < argc; i++) {
        if (!strcasecmp(argv[i], "/CRASH"))
            crash_mode = 1;
        else if (!strcasecmp(argv[i], "/SEND"))
            crash_mode = 0;
        else if (crash_mode && ncrash < MAX_CRASH) {
            if (strchr(argv[i], '\\') || strchr(argv[i], ':'))     /* a path, or a name in GLOS's CRASH folder */
                snprintf(crash_path[ncrash++], sizeof crash_path[0], "%s", argv[i]);
            else
                snprintf(crash_path[ncrash++], sizeof crash_path[0], "%s\\CRASH\\%s", home, argv[i]);
        }
    }
    if (crash_mode && !ncrash) {
        printf("REPORTS: /CRASH needs a crash report's file\n");
        return 2;
    }
    if (crash_mode)
        printf("REPORTS start crash %d\n", ncrash);
    else
        printf("REPORTS start send\n");
    fflush(stdout);
    if (crash_mode)
        crash_window();
    else
        send_window();
    gui_show(win, 1);
    gui_run();
    printf("REPORTS end\n");
    return 0;
}
