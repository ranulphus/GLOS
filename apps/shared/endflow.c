/* GLOS asked to end as the Start menu asks it (endflow.h; API 2.40: docs/v1/end-session.md, GLOS's): the Start menu's
 * Power (FILES, apps/files/power.c: Exit GLOS, Restart GLOS, Restart the PC, Shut down the PC) and the Control Panel's
 * update restart (apps/control/status.c: glos reboot --update). The Start menu's own until 2026-12-19, shared then
 * (Desktop: an update's Restart as the Start menu's).
 *
 * Each is a line of GLOS's own shell (API 2.1's GLOS_RUN_SHELL: glos exit, glos restart, glos reboot, glos poweroff;
 * an update's glos reboot --update), run as a job and watched to its end, never waited for: the program goes on
 * meanwhile. glos poweroff (power management's step 3, 2026-12-21) is glos reboot's flow (--check, --end-dos, --force)
 * with the PC turned off at its end (ACPI's S5; a PC without one stopped as glos exit stops it): its asking's why
 * GLOS_END_POWEROFF, "Shutting down...", "Shut down anyway?", "Notepad cancelled the shutdown."; GLOS's own line as it
 * ends ("GLOS ends and turns the PC off (ACPI's S5).", "GLOS ends; this PC can't be turned off by GLOS ...") said as
 * the asking's lines are. A GLOS without it ("glos: no such command") is refused in the shell's words, as any refusal
 * is.
 *
 *   1. `glos COMMAND --check` first (`glos reboot --update --check`): the DOS programs that would be ended unasked, a
 *      line each (exit 1; 0: none): "glos reboot: running: WAITSEC.COM in machine 1" (a machine's program: its name
 *      alone) or "glos reboot: running: C:\WP\WP.EXE (job 3)" (the system VM's job). Some: "These DOS programs will
 *      be ended: WAITSEC.COM, WP.EXE (C:\WP). Restart anyway?" (an update's: "Restart to install GLOS V anyway?")
 *      [Restart anyway] [Cancel]. Restart anyway: glos exit and glos restart run as in 2 (they end DOS programs
 *      unasked, the apps still asked); glos reboot (and glos poweroff) refuses while they run, so `glos reboot
 *      --end-dos` (`glos reboot --update --end-dos`, `glos poweroff --end-dos`: no refusal, the apps asked as in 2, the
 *      DOS programs ended after). A GLOS whose reboot rejects --end-dos (an early 2.40 build: "no such command",
 *      exit 127, or "unknown option"): `glos reboot --force`, asked about again first, "Unsaved work in open
 *      programs will be lost.", while another program has a window (nobody is asked then). --check lists only DOS
 *      programs that can't answer (GLOS skips its apps).
 *   2. Then `glos COMMAND` (`glos reboot --update`): GLOS asks its apps whether it may end, saying how that goes on
 *      the job's output as it goes ("glos reboot: asking 3 programs", "waiting for NOTEPAD.EXE (asking its user)",
 *      "NOTEPAD.EXE said yes" ...). Still asking half a second on: a small window, "Restarting...", lists it live,
 *      the programs by their titles where the program knows them ("Waiting for Notepad: it's asking you about unsaved
 *      work"), with End anyway (this job closed, which calls the asking off, and `--force` run) and Cancel (the job
 *      closed: the asking is dropped, the apps told END_CANCELLED). Shown, it leaves the keyboard where it was if
 *      another program had it (an asked app's question: point 6 of the plan lets it take the keyboard first).
 *   3. "glos reboot: refused by NOTEPAD.EXE" (exit 2): "Notepad cancelled the restart." Another refusal (a soft
 *      restart that can't be on this PC, "already asking", a DOS program started since the check): the shell's own
 *      words, under the action's title, as before.
 *
 * A GLOS before 2.40 knows no --check ("glos: no such command", exit 127) and says nothing while it ends: the line is
 * run as it always was, no window, its refusal said (an update's: glos reboot --update). "LOG power..." and "LOG shell
 * LINE" lines on stdout say what it did (the suites'; LOG the program's word, "FILES"). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <glos/glos.h>

#include "endflow.h"

enum { PW_IDLE, PW_CHECK, PW_DOS, PW_ASK, PW_FORCE };          /* what is under way */
enum { PS_ASKING = 1, PS_YES, PS_NO, PS_ENDED, PS_SILENT };     /* an asked program, as the lines say */
#define PROGS 8
#define DOS_PROGS 6

static const char *const command[] = { "glos exit", "glos restart", "glos reboot", "glos poweroff" };  /* ENDF_ */
static const char *const word[] = { "exit", "restart", "reboot", "poweroff" };

static struct {
    struct endf_how how;                /* the one under way's (its words copied below) */
    char log[16], title[48], anyway[120];
    int state;                          /* PW_ */
    int newer;                          /* GLOS has --check (2.40): it says how the asking goes; the window */
    int enddos_no;                      /* GLOS's reboot rejected --end-dos (kept: GLOS changes only by a restart) */
    int enddos_run;                     /* the line under way is glos reboot --end-dos */
    glos_handle job;
    unsigned began;                     /* when the asking's line was started (glos_ticks) */
    char part[200];                     /* a line of the job's output being read */
    int npart;
    char out[400], err[400];            /* the first of each stream: a refusal's words */
    int nout, nerr;
    char dos[DOS_PROGS][120];           /* --check's: "WP.EXE (C:\WP)" */
    int ndos;
    unsigned asked;                     /* "asking N programs" */
    struct prog { char name[16]; int state; struct gui_widget *line; } progs[PROGS];
    int nprogs;
    struct gui_window *win, *box;       /* "Restarting..."; the DOS programs' question */
    struct gui_widget *head, *list;
} P;

static void say(const char *what, const char *a)
{
    printf("%s %s %s\n", P.log, what, a);
    fflush(stdout);
}

static const char *title_of(void)
{
    return P.title[0] ? P.title : P.how.what == ENDF_EXIT ? GUI_T("Exit GLOS")
                                : P.how.what == ENDF_RESTART ? GUI_T("Restart GLOS")
                                : P.how.what == ENDF_POWEROFF ? GUI_T("Shut down the PC") : GUI_T("Restart the PC");
}

/* glos reboot and glos poweroff refuse while DOS programs run (--end-dos: ended after the asking); glos exit and glos
   restart end them unasked */
static int refuses_dos(void) { return P.how.what == ENDF_REBOOT || P.how.what == ENDF_POWEROFF; }

/* A program as the user knows it: the program's own words (Files: GLOS's own apps' titles), a profile's title
   ([program NAME] title), else its name as GLOS gives it ("NOTEPAD.EXE"), or as a word ("Notepad": how.plain). */
static void shown_name(const char *name, char *out, size_t room)
{
    char sec[48], v[64];
    size_t i;
    int set = 0;
    if (P.how.own_name && P.how.own_name(name, out, room))
        return;
    snprintf(sec, sizeof sec, "program %s", name);
    if (glos_setting_get(sec, "title", v, sizeof v, &set) == 0 && set && v[0]) {
        snprintf(out, room, "%s", v);
        return;
    }
    snprintf(out, room, "%s", name);
    for (i = 0; P.how.plain && out[i]; i++) {
        if (out[i] == '.') {
            out[i] = 0;
            break;
        }
        if (i && out[i] >= 'A' && out[i] <= 'Z')
            out[i] = (char)(out[i] + 32);
        else if (!i && out[i] >= 'a' && out[i] <= 'z')
            out[i] = (char)(out[i] - 32);
    }
}

/* ---- the window: "Restarting..." while GLOS asks */

static const char *prog_text(const struct prog *p, char *t, size_t room)
{
    char n[64];
    shown_name(p->name, n, sizeof n);
    switch (p->state) {
    case PS_ASKING: snprintf(t, room, GUI_T("Waiting for %s: it's asking you about unsaved work"), n); break;
    case PS_YES: snprintf(t, room, GUI_T("%s is ready"), n); break;
    case PS_NO: snprintf(t, room, GUI_T("%s said no"), n); break;
    case PS_ENDED: snprintf(t, room, GUI_T("%s has ended"), n); break;
    default: snprintf(t, room, GUI_T("%s didn't answer: taken as ready"), n); break;
    }
    return t;
}

static void head_text(char *t, size_t room)
{
    if (P.asked == 1)
        snprintf(t, room, "%s", GUI_T("Asking 1 program whether GLOS may end."));
    else if (P.asked)
        snprintf(t, room, GUI_T("Asking %u programs whether GLOS may end."), P.asked);
    else
        snprintf(t, room, "%s", GUI_T("Asking the programs whether GLOS may end."));
}

/* A line of the window said: as wide as its words need (380 pixels at least), the window fitted to its lines */
static void line_set(struct gui_widget *l, const char *t)
{
    int w = gfx_text_width(gui_font, t, -1) + 4;
    gui_set_text(l, t);
    gui_size(l, w > 380 ? w : 380, 0);
    gui_fit(P.win);
}

static void prog_line(struct prog *p)          /* (the window's line for it: made, or said anew) */
{
    char t[160];
    prog_text(p, t, sizeof t);
    if (!P.win)
        return;
    if (!p->line)
        p->line = gui_label(P.list, " ");
    line_set(p->line, t);
}

static void tick(void *arg);

static void stop_job(void)
{
    gui_idle(tick, NULL, 0);
    if (P.job) {
        glos_close(P.job);                      /* (an asking under way: dropped, the apps told END_CANCELLED) */
        P.job = 0;
    }
    P.state = PW_IDLE;
}

static void window_gone(void)
{
    int i;
    if (P.win)
        gui_close_later(P.win);
    P.win = NULL;
    for (i = 0; i < P.nprogs; i++)
        P.progs[i].line = NULL;
}

static int run(const char *args);

static void anyway(struct gui_widget *b, int what)     /* End anyway: the asking called off, the line run --force */
{
    (void)b, (void)what;
    stop_job();
    window_gone();
    say("power-force", word[P.how.what]);
    run("--force");
}

static void cancel(struct gui_widget *b, int what)      /* Cancel: the asking dropped; GLOS goes on */
{
    (void)b, (void)what;
    stop_job();
    window_gone();
    say("power-cancelled", word[P.how.what]);
}

static void win_closed(struct gui_window *w) { (void)w; cancel(NULL, 0); }    /* (its close box: Cancel) */

/* The window that has the keyboard if it is another program's (its number), else 0: given it back once this window
   shows, so that an asked app's question, up already, keeps it. */
static unsigned keyboard_elsewhere(void)
{
    struct glos_win_info all[24], own[24];
    unsigned n = 0, m = 0, i, k;
    int r = glos_windows(GLOS_ENUM_ALL, all, 24, &n);
    if (r != 0 && r != GLOS_E_ROOM)
        return 0;
    for (i = 0; i < n && i < 24 && !all[i].focus; i++)
        ;
    if (i == n || i == 24)
        return 0;
    r = glos_windows(0, own, 24, &m);
    if (r != 0 && r != GLOS_E_ROOM)
        return 0;
    for (k = 0; k < m && k < 24; k++)
        if (own[k].id == all[i].id)
            return 0;
    return all[i].id;
}

/* The window's title while GLOS asks (as the suites read it: GUI_T'd where it is shown) */
static const char *asking_title(void)
{
    return P.how.what == ENDF_EXIT ? GUI_N("Exiting GLOS...") : P.how.what == ENDF_POWEROFF ? GUI_N("Shutting down...")
                                                               : GUI_N("Restarting...");
}

static void window_show(void)
{
    struct gui_widget *box, *row, *c;
    char t[160];
    unsigned other = keyboard_elsewhere();
    int i;
    P.win = gui_window(GUI_T(asking_title()), 0, 0, GUI_W_DIALOG);
    P.win->owner = P.how.owner;
    P.win->on_close = win_closed;
    box = gui_vbox(P.win->root, 6, 12);
    head_text(t, sizeof t);
    P.head = gui_label(box, " ");
    P.list = gui_vbox(box, 2, 0);
    line_set(P.head, t);
    for (i = 0; i < P.nprogs; i++)
        prog_line(&P.progs[i]);
    gui_space(box, 0, 4);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("&End anyway"), anyway, 0);
    c = gui_button(row, GUI_T("Cancel"), cancel, 0);
    c->flags |= GUI_DEFAULT | GUI_CANCEL;       /* (Enter gives nothing up) */
    P.win->focus = c;
    gui_show(P.win, 1);
    if (other)
        glos_focus_id(other);
    say("power-window", asking_title());
}

/* ---- the job's lines */

static void prog_said(const char *name, size_t n, int state)
{
    struct prog *p;
    char t[160];
    int i;
    if (!n || n >= sizeof P.progs[0].name)
        return;
    for (i = 0; i < P.nprogs && (strlen(P.progs[i].name) != n || strncmp(P.progs[i].name, name, n)); i++)
        ;
    if (i == P.nprogs) {
        if (P.nprogs == PROGS)
            return;
        p = &P.progs[P.nprogs++];
        memcpy(p->name, name, n);
        p->name[n] = 0;
        p->state = 0;                           /* (an earlier asking's record: its state not this one's) */
        p->line = NULL;
    } else {
        p = &P.progs[i];
    }
    if (p->state == state)
        return;
    p->state = state;
    prog_line(p);
    say("power-line", prog_text(p, t, sizeof t));
}

/* "running: C:\WP\WP.EXE /X (job 3)": "WP.EXE (C:\WP)"; "running: WAITSEC.COM in machine 1": "WAITSEC.COM" */
static void dos_said(const char *l)
{
    char cmd[120], *name, *job;
    size_t n;
    if (P.ndos == DOS_PROGS)
        return;
    snprintf(cmd, sizeof cmd, "%s", l);
    if ((job = strstr(cmd, " (job ")) != NULL || (job = strstr(cmd, " in machine ")) != NULL)
        *job = 0;
    cmd[strcspn(cmd, " ")] = 0;                 /* (the program, not its arguments) */
    for (name = cmd + strlen(cmd); name > cmd && name[-1] != '\\' && name[-1] != ':'; name--)
        ;
    if (!*name)
        return;
    if (name == cmd) {
        snprintf(P.dos[P.ndos++], sizeof P.dos[0], "%s", name);
        return;
    }
    n = (size_t)(name - cmd);
    if (n > 1 && cmd[n - 1] == '\\' && cmd[n - 2] != ':')
        n--;                                    /* (C:\WP, but C:\ for the root) */
    snprintf(P.dos[P.ndos++], sizeof P.dos[0], "%s (%.*s)", name, (int)n, cmd);
}

static void line_said(const char *l)
{
    const char *p = strstr(l, ": "), *sp;
    unsigned n;
    if (!strncmp(l, "GLOS ", 5)) {              /* (GLOS's own words as it ends, the asking over: "GLOS ends and turns
                                                   the PC off (ACPI's S5).", "GLOS ends; this PC can't be turned off by
                                                   GLOS (no ACPI \_S5): it stops for you to switch it off.") */
        if (P.win)
            line_set(P.head, l);
        say("power-line", l);
        return;
    }
    if (strncmp(l, "glos ", 5) || !p)
        return;
    p += 2;
    if (!strncmp(p, "running: ", 9)) {
        dos_said(p + 9);
    } else if (sscanf(p, "asking %u program", &n) == 1) {
        char t[160];
        P.asked = n;
        head_text(t, sizeof t);
        if (P.win)
            line_set(P.head, t);
        say("power-line", t);
    } else if (!strncmp(p, "waiting for ", 12) && (sp = strstr(p + 12, " (")) != NULL) {
        prog_said(p + 12, (size_t)(sp - p - 12), PS_ASKING);
    } else if ((sp = strchr(p, ' ')) != NULL) {
        int st = !strcmp(sp, " said yes") ? PS_YES : !strcmp(sp, " said no") ? PS_NO : !strcmp(sp, " ended")
               ? PS_ENDED : !strcmp(sp, " didn't answer: taken as yes") ? PS_SILENT : 0;
        if (st)
            prog_said(p, (size_t)(sp - p), st);
    }
}

static void take(char *buf, int *n, int room, const char *b, int r)
{
    int k;
    for (k = 0; k < r && *n < room - 1; k++)
        buf[(*n)++] = b[k];
    buf[*n] = 0;
}

static void read_job(int last)
{
    char b[256];
    int r, k;
    while ((r = glos_job_read(P.job, GLOS_JOB_OUT, b, sizeof b)) > 0) {
        take(P.out, &P.nout, sizeof P.out, b, r);
        for (k = 0; k < r; k++) {
            if (b[k] == '\n') {
                P.part[P.npart] = 0;
                line_said(P.part);
                P.npart = 0;
            } else if (b[k] != '\r' && P.npart < (int)sizeof P.part - 1) {
                P.part[P.npart++] = b[k];
            }
        }
    }
    while ((r = glos_job_read(P.job, GLOS_JOB_ERR, b, sizeof b)) > 0)
        take(P.err, &P.nerr, sizeof P.err, b, r);
    if (last && P.npart) {                      /* (a last line without its end) */
        P.part[P.npart] = 0;
        line_said(P.part);
        P.npart = 0;
    }
}

/* ---- the outcome */

static void trimmed(char *s)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' '))
        s[--n] = 0;
}

/* "glos reboot: refused by NOTEPAD.EXE, PAINT.EXE": "Notepad and Paint cancelled the restart." (0: no such line) */
static int refused_text(char *t, size_t room)
{
    const char *p = strstr(P.err, ": refused by "), *q;
    char names[300], one[16], shown[64];
    int k = 0, count = 0;
    size_t at = 0;
    if (!p)
        return 0;
    p += 13;
    for (q = p; *q && *q != '\n'; q++)
        count += *q == ',';
    count++;
    names[0] = 0;
    while (*p && *p != '\n' && *p != '\r') {
        size_t n = strcspn(p, ",\r\n");
        snprintf(one, sizeof one, "%.*s", (int)(n < sizeof one ? n : sizeof one - 1), p);
        shown_name(one, shown, sizeof shown);
        k++;
        at += (size_t)snprintf(names + at, at < sizeof names ? sizeof names - at : 0, "%s%s",
                               k == 1 ? "" : k == count ? GUI_T(" and ") : ", ", shown);
        if (at >= sizeof names)
            break;
        p += n;
        while (*p == ',' || *p == ' ')
            p++;
    }
    snprintf(t, room, P.how.what == ENDF_EXIT ? GUI_T("%s cancelled the exit.")
                      : P.how.what == ENDF_POWEROFF ? GUI_T("%s cancelled the shutdown.")
                      : GUI_T("%s cancelled the restart."), names);
    return 1;
}

static void dos_box(void);
static int other_windows(void);

static void ended(int code)
{
    char why[400], title[48];
    int state = P.state;
    P.state = PW_IDLE;
    if (state == PW_CHECK) {
        if (code == 0 || (code == 1 && P.ndos)) {
            P.newer = 1;                        /* (2.40: --check known) */
            if (code) {
                dos_box();
                return;
            }
        } else {
            P.newer = 0;                        /* (an older GLOS: "no such command"; the line as it always was) */
        }
        run("");
        return;
    }
    if (state == PW_ASK && P.enddos_run && (code == 127 || strstr(P.err, "no such command")
                                            || strstr(P.err, "unknown option"))) {
        P.enddos_no = 1;                        /* (an early 2.40: --force alone ends DOS programs, nobody asked) */
        window_gone();
        say("power-enddos", "no");
        if (other_windows())
            dos_box();                          /* (asked again: their unsaved work would be lost) */
        else
            run("--force");
        return;
    }
    window_gone();
    if (!code)
        return;                                 /* (GLOS ends: glos exit and restart end this app first) */
    snprintf(title, sizeof title, "%s", title_of());
    if (state == PW_ASK && refused_text(why, sizeof why)) {
        say("power-refused", why);
        gui_message(P.how.owner, title, why, GUI_MB_OK);
        return;
    }
    snprintf(why, sizeof why, "%s", P.nerr ? P.err : P.out);  /* (the shell's own words, as before) */
    trimmed(why);
    say("power-refused", why);
    gui_message(P.how.owner, title, why[0] ? why : GUI_T("GLOS refused it."), GUI_MB_OK);
}

static void tick(void *arg)
{
    struct glos_job_status st;
    int done, code;
    (void)arg;
    memset(&st, 0, sizeof st);
    st.size = sizeof st;
    done = glos_job_status(P.job, &st) != 0 || st.state == GLOS_JS_DONE;      /* (first: then all it said is there) */
    read_job(done);
    if (!done) {
        if (P.state == PW_ASK && P.newer && !P.win && glos_ticks() - P.began >= 500)
            window_show();                      /* (the asking takes a while: shown, with End anyway) */
        return;
    }
    code = st.state == GLOS_JS_DONE ? (int)st.code : 0;
    glos_close(P.job);                          /* (done with before any message: the loop calls this no more) */
    P.job = 0;
    gui_idle(tick, NULL, 0);
    ended(code);
}

/* `glos COMMAND ARGS` as a job, watched (0), or refused (-1: said as before, nothing more). An update's: glos reboot
   --update ARGS (--force alone: GLOS ends unasked, no why to give) */
static int run(const char *args)
{
    char line[48];
    int update = P.how.update && strcmp(args, "--force");
    snprintf(line, sizeof line, "%s%s%s%s", command[P.how.what], update ? " --update" : "", args[0] ? " " : "", args);
    P.npart = P.nout = P.nerr = 0;
    P.out[0] = P.err[0] = 0;
    P.state = !strcmp(args, "--check") ? PW_CHECK : !strcmp(args, "--force") ? PW_FORCE : PW_ASK;
    P.enddos_run = !strcmp(args, "--end-dos");
    if (P.state == PW_CHECK)
        P.ndos = 0;
    if (P.state == PW_ASK)
        P.asked = 0, P.nprogs = 0;
    P.job = glos_job_run(line, NULL, NULL, GLOS_RUN_SHELL, 0, NULL);
    P.began = glos_ticks();
    say("shell", line);
    if (!P.job) {
        P.state = PW_IDLE;
        return -1;
    }
    gui_idle(tick, NULL, 100);
    return 0;
}

/* ---- the DOS programs' question */

static void box_answer(struct gui_widget *b, int what)
{
    (void)what;
    if (P.box)
        gui_close_later(P.box);
    P.box = NULL;
    P.state = PW_IDLE;
    if (b && b->id) {                           /* (Restart anyway: the apps asked still, as far as GLOS can) */
        say("power-anyway", word[P.how.what]);
        run(!refuses_dos() ? "" : P.enddos_no ? "--force" : "--end-dos");
    } else {
        say("power-cancelled", word[P.how.what]);
    }
}

static void box_closed(struct gui_window *w) { (void)w; box_answer(NULL, 0); }

/* Text in lines no wider than width, at spaces, a label each (as the toolkit's message box has it) */
static void wrapped(struct gui_widget *box, const char *text, int width)
{
    char line[256], esc[512];
    const char *p = text;
    while (*p) {
        int n = 0, last = -1, i, o = 0;
        while (p[n] && n < (int)sizeof line - 1) {
            line[n] = p[n];
            if (p[n] == ' ')
                last = n;
            line[++n] = 0;
            if (gfx_text_width(gui_font, line, n) > width && last > 0) {
                n = last;
                break;
            }
        }
        line[n] = 0;
        for (i = 0; line[i] && o < (int)sizeof esc - 2; i++) {
            if (line[i] == '&')
                esc[o++] = '&';
            esc[o++] = line[i];
        }
        esc[o] = 0;
        gui_label(box, esc);
        p += n;
        if (*p == ' ')
            p++;
    }
}

/* Another program has a window on the desk (GLOS's own and this program's aside) */
static int other_windows(void)
{
    struct glos_win_info all[24], own[24];
    unsigned n = 0, m = 0, i, k;
    int r = glos_windows(GLOS_ENUM_ALL, all, 24, &n);
    if (r != 0 && r != GLOS_E_ROOM)
        return 0;
    r = glos_windows(0, own, 24, &m);
    if (r != 0 && r != GLOS_E_ROOM)
        m = 0;
    for (i = 0; i < n && i < 24; i++) {
        if (!all[i].app || all[i].state == GLOS_WS_HIDDEN || all[i].kind == GLOS_WK_DESKTOP)
            continue;
        for (k = 0; k < m && k < 24 && own[k].id != all[i].id; k++)
            ;
        if (k == m || k == 24)
            return 1;
    }
    return 0;
}

static void dos_box(void)
{
    struct gui_widget *box, *row, *c;
    char list[600], t[900];
    size_t at = 0;
    int i, lost = refuses_dos() && P.enddos_no && other_windows();     /* (--force: nobody asked) */
    list[0] = 0;
    for (i = 0; i < P.ndos && at < sizeof list; i++)
        at += (size_t)snprintf(list + at, sizeof list - at, "%s%s", i ? ", " : "", P.dos[i]);
    snprintf(t, sizeof t, P.ndos == 1 ? GUI_T("This DOS program will be ended: %s. %s%s")
                                      : GUI_T("These DOS programs will be ended: %s. %s%s"), list,
             lost ? GUI_T("Unsaved work in open programs will be lost. ") : "",
             P.anyway[0] ? P.anyway : P.how.what == ENDF_EXIT ? GUI_T("Exit GLOS anyway?")
                                    : P.how.what == ENDF_POWEROFF ? GUI_T("Shut down anyway?")
                                    : GUI_T("Restart anyway?"));
    P.state = PW_DOS;
    P.box = gui_window(title_of(), 0, 0, GUI_W_DIALOG);
    P.box->owner = P.how.owner;
    P.box->on_close = box_closed;
    box = gui_vbox(P.box->root, 6, 12);
    wrapped(gui_vbox(box, 2, 0), t, 360);
    gui_space(box, 0, 4);
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, P.how.what == ENDF_EXIT ? GUI_T("&Exit anyway") : P.how.what == ENDF_POWEROFF
                    ? GUI_T("&Shut down anyway") : GUI_T("&Restart anyway"), box_answer, 1);
    c = gui_button(row, GUI_T("Cancel"), box_answer, 0);
    c->flags |= GUI_DEFAULT | GUI_CANCEL;       /* (Enter ends nothing) */
    P.box->focus = c;
    gui_show(P.box, 1);
    say("power-dos", list);
    if (lost)
        say("power-lost", word[P.how.what]);
}

int endf_start(const struct endf_how *how)
{
    if (P.state != PW_IDLE) {                   /* (one at a time: the one under way shown again) */
        if (P.box)
            gui_show(P.box, 1);
        else if (P.win)
            gui_show(P.win, 1);
        return 1;
    }
    P.how = *how;
    if (P.how.what < ENDF_EXIT || P.how.what > ENDF_POWEROFF)
        P.how.what = ENDF_REBOOT;
    P.how.update = P.how.update && P.how.what == ENDF_REBOOT;
    snprintf(P.log, sizeof P.log, "%s", how->log ? how->log : "APP");
    snprintf(P.title, sizeof P.title, "%s", how->title ? how->title : "");
    snprintf(P.anyway, sizeof P.anyway, "%s", how->anyway ? how->anyway : "");
    return run("--check");
}
