/* EDIT.EXE (docs/v1/edit.md, C2): GLOS's text editor, run by GLOS's shell at a terminal (API 2.1's
 * GLOS_INIT_TERMINAL, as SSH.EXE is): the PC's own console, the Terminal app, or an SSH login. The editor itself
 * is ed.c; this is the terminal round it: its bytes both ways, its size, and the code page the session has.
 *
 * EDIT [/N] [file]   (/N: nano's shortcuts at the bottom, from E4) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glos/glos.h>
#include <glos/cp.h>

#include "ed.h"

static int gone;

/* The folder Open and Save As show as "here": DOS's, in capitals, with backslashes. */
static void here(void *ctx, char *buf, int room)
{
    char *p;
    (void)ctx;
    if (!getcwd(buf, (size_t)room))
        buf[0] = 0;
    for (p = buf; *p; p++)
        *p = *p == '/' ? '\\' : *p >= 'a' && *p <= 'z' ? (char)(*p - 32) : *p;
}

static void to_term(void *ctx, const char *d, int n)
{
    int k;
    (void)ctx;
    while (n > 0 && !gone) {
        if ((k = glos_terminal_write(d, (unsigned)n)) < 0) {
            gone = 1;                           /* (the terminal is nobody's any more) */
            return;
        }
        d += k, n -= k;
        if (n)                                  /* (its reader is behind: a moment) */
            glos_sleep(10);
    }
}

/* GLOS's clipboard (text, UTF-8): shared with Notepad and the other apps. */
static int clip_put(void *ctx, const char *utf8, int n)
{
    (void)ctx;
    return glos_clip_put(GLOS_CLIP_TEXT, utf8, (unsigned)n) == 0 ? 0 : -1;
}

static char *clip_get(void *ctx, int *n)
{
    unsigned len = 0, got = 0;
    char *t;
    (void)ctx;
    glos_clip_get(GLOS_CLIP_TEXT, 0, 0, &len);  /* (its length: all of it "cut") */
    if (!len || !(t = malloc(len + 1)))
        return 0;
    if (glos_clip_get(GLOS_CLIP_TEXT, t, len, &got) != 0 || got > len) {
        free(t);
        return 0;
    }
    t[got] = 0;
    *n = (int)got;
    return t;
}

/* (API 2.39) What GLOS is about to do, as the question says it: "Save changes to NOTES.TXT before GLOS restarts?" */
static const char *end_what(unsigned why)
{
    switch (why) {
    case GLOS_END_RESTART: return "restarts";
    case GLOS_END_POWEROFF: return "shuts down";
    case GLOS_END_EXIT: return "leaves for DOS";
    case GLOS_END_UPDATE: return "restarts to install an update";
    }
    return "ends";
}

int main(int argc, char **argv)
{
    static struct ed ed;
    static union {
        struct glos_ev h;
        struct glos_ev_query_end q;
        struct glos_ev_end_cancelled c;
        unsigned char room[GLOS_EV_MAX];
    } ev;
    unsigned char b[512];
    unsigned end_ask = 0;
    int end_on = 0;                             /* (2.39) GLOS's asking is on, the user being asked: end_ask's */
    int wait_ms = 50;
    unsigned cols = 80, rows = 25, c2, r2;
    const char *path = 0;
    int i, k, quiet = 0, nano = 0, tabs = 0, set = 0;
    char v[16];
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '/' || (argv[i][0] == '-' && argv[i][1])) {
            if (strchr("nN", argv[i][1]) && !argv[i][2]) {
                nano = 1;                       /* (/N: nano's shortcut bar, E4) */
                continue;
            }
            if (argv[i][1] == '?' || argv[i][1] == 'h' || argv[i][1] == 'H') {
                printf("EDIT [/N] [file]: GLOS's text editor.\n");
                return 0;
            }
            printf("EDIT: Invalid switch - %s\n", argv[i]);
            return 1;
        }
        if (path) {
            printf("EDIT: one file at a time\n");
            return 1;
        }
        path = argv[i];
    }
    if (glos_init_as("Editor", "", "", GLOS_INIT_TERMINAL) != 0) {
        printf("EDIT runs under GLOS.\n");
        return 2;
    }
    if (glos_terminal_size(&cols, &rows) != 0 || !cols || !rows) {
        printf("EDIT needs a terminal: GLOS's shell at the PC, the Terminal app, or an SSH login with one\n");
        return 1;
    }
    if (ed_start(&ed, (int)cols, (int)rows, cp_active(), path, to_term, 0) != 0) {
        printf("EDIT: %s\n", ed.msg);
        ed_free(&ed);
        return 1;
    }
    ed.where = here;
    ed.clip_put = clip_put, ed.clip_get = clip_get;
    if (glos_setting_get("edit", "tabs", v, sizeof v, &set) == 0)        /* (E4: [edit] in GLOS.CFG) */
        tabs = atoi(v);
    if (!nano && glos_setting_get("edit", "shortcuts", v, sizeof v, &set) == 0)
        nano = !strcmp(v, "on");
    ed_settings(&ed, tabs, nano);
    {                                           /* (2.35: GLOS_EV_TERMINAL comes as keys are typed and as the size
                                                   changes: waited for, a second at most; before, never sent: the
                                                   terminal looked at every 50 ms) */
        struct glos_version gv;
        memset(&gv, 0, sizeof gv);
        gv.size = sizeof gv;
        if (glos_version(&gv) == 0 && (gv.major > 2 || (gv.major == 2 && gv.minor >= 35)))
            wait_ms = 1000;
    }
    while (!ed.done && !gone) {
        ed_draw(&ed);
        if (glos_event(&ev, sizeof ev, wait_ms, 0) > 0) {     /* (any area's: the clipboard's are taken and left) */
            if (ev.h.kind == GLOS_EV_QUERY_END && ev.h.size >= sizeof ev.q) {
                end_ask = ev.q.ask;         /* (2.39: GLOS asks whether it may end: yes, or the user asked) */
                end_on = ed_query_end(&ed, end_what(ev.q.why)) == ED_END_ASKING;
                glos_end_reply(end_ask, end_on ? GLOS_END_ASKING : GLOS_END_YES);
            } else if (ev.h.kind == GLOS_EV_END_CANCELLED && end_on
                       && (ev.h.size < sizeof ev.c || ev.c.ask == end_ask)) {
                end_on = 0;                 /* (another app said no: the question gone) */
                ed_end_cancelled(&ed);
            }
        }
        if (glos_terminal_size(&c2, &r2) == 0 && c2 && r2 && (c2 != cols || r2 != rows)) {
            cols = c2, rows = r2;
            ed_resize(&ed, (int)cols, (int)rows);
        }
        quiet = 1;
        k = 0;
        while (!ed.done && (k = glos_terminal_read(b, sizeof b)) > 0) {
            ed_input(&ed, b, k);
            quiet = 0;
        }
        if (k < 0)
            gone = 1;
        if (quiet)
            ed_idle(&ed);
        if (end_on && ed.end_answer != ED_END_NONE) {  /* (the user has answered GLOS's question) */
            glos_end_reply(end_ask, ed.end_answer == ED_END_YES ? GLOS_END_YES : GLOS_END_NO);
            ed.end_answer = ED_END_NONE;
            end_on = 0;
        }
    }
    if (!gone)
        ed_end(&ed);
    ed_free(&ed);
    return 0;
}
