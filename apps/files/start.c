/* FILES: the Start menu (phase D, docs/v1/phase-d.md D3; docs/v1/desktop.md).
 *
 * A pop-up of the shell's own at the task bar's edge (the task bar's mark, Ctrl+Esc, the Windows key:
 * GLOS_SHELL_LAUNCH). On the left a search field over one list: with nothing typed, the entries started most,
 * then every entry under its first letter; typing filters it to the programs, the Control Panel's pages and the
 * recent documents that match, files on the hard drives by their names, and "Run" for what was typed as it
 * stands. On the right the pinned entries as tiles (the toolkit's gui_tiles), in groups the user names, each small
 * or medium (2026-12-11). Under them: Settings, Files, More (the current row's or tile's own page: open, pin or
 * unpin, its tile's size, its place in its group, a new group for it, its group's name (typed in the search field:
 * a page of its own, as a dialog would take the menu away), its tasks, its recent documents) and Power (exit GLOS,
 * restart GLOS, restart the PC, shut it down). A tile dragged moves before another, to a group's end, or below the last group (a
 * new one, "Group N"); a group left empty goes.
 *
 * The entries are SHELL's ENTRY list (the programs whose profiles ask to be listed) and GLOS's own apps beside
 * FILES.EXE. The Terminal's tasks are its saved sessions (phase F: each starts the Terminal on that session). The
 * groups and their pins in their order (a `group` line, then its `pin` lines with the tile's size; an old file's
 * pins with no group are one group, medium), how often each entry was started and when each was first seen are
 * kept in START.CFG there: an entry first seen in the last fortnight and not yet started is "Recently added" (the first
 * START.CFG takes everything there is for old).
 * Everything is by keys: type to search, Down into the list, Enter, Tab to the tiles, Esc (back a page, then
 * away); a press elsewhere takes the menu away. "FILES start ..." lines on stdout say what it did. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "files.h"
#include "site.h"

#define ENTS 64
#define ROWS 160
#define DOCS 32
#define START_W 440
#define START_H 356

struct ent {
    char name[48];                      /* a profile's program name, or one of GLOS's own apps' command */
    char title[40], dir[100], args[100], tasks[420];
    int kind;                           /* IC_ */
    int own;                            /* one of GLOS's own apps (run from FILES.EXE's folder) */
    int uses;
    unsigned seen;                      /* when it was first seen (seconds since 1970; 1: there from the first) */
};

enum { R_HEAD, R_ENT, R_PAGE, R_DOC, R_RUN, R_ACT, R_TASK, R_FILE };
enum { A_OPEN = 1, A_PIN, A_EARLIER, A_LATER, A_BACK, A_EXIT, A_RESTART, A_REBOOT, A_SMALL, A_MEDIUM, A_NEWGROUP,
       A_NAMEGROUP, A_POWEROFF };
#define P_MAIN  -1                      /* the list's page: the entries (or what the search found) ... */
#define P_POWER -2                      /* ... Power's ... (0 and up: that entry's own page) */
#define P_NAME  -3                      /* ... a group's name typed in the search field (its entry: name_ent) */
#define GROUPS 12

struct row {
    int kind, idx;                      /* R_; an entry, a page, a document, an action */
    char text[80];
};

/* The Control Panel's pages (apps/control: its sections and their titles). */
static const struct { const char *section, *title; } pages[] = {
    { "display", "Display" }, { "input", "Input" }, { "joystick", "Joystick" }, { "usb", "USB" }, { "sound", "Sound" },
    { "net", "Network" }, { "time", "Date and Time" }, { "region", "Region" }, { "cache", "Disk Cache" },
    { "memory", "Memory" }, { "vnc", "Remote Desktop" }, { "desktop", "Desktop" }, { "saver", "Saver" }, { "services", "Services" },
    { "shell", "Shell" }, { "open", "File Types" }, { "program", "Programs" } };
#define NPAGES ((int)(sizeof pages / sizeof *pages))

static struct ent ents[ENTS];
static int nents, pins[ENTS], npins;
static int pin_group[ENTS], pin_size[ENTS];     /* each pin's group (the pins in their groups' order) and GUI_TILE_ */
static char gname[GROUPS][40];                  /* the tiles' groups' names ("": none shown) */
static int ngroups = 1, name_ent = -1;
static struct row rows[ROWS];
static int nrows, page = P_MAIN;
static char docs[DOCS][140], doc_prog[DOCS][20];
static int ndocs;
static struct gui_window *start;         /* made once (and again if the task bar's edge moves), hidden between */
static struct gui_widget *search, *list, *tiles;
static int up, start_x, start_y;        /* on the screen now; where it was made */
static unsigned down_at;                /* when a press elsewhere took it away (glos_ticks; 0: not so) */

static void say(const char *what, const char *a)
{
    printf("FILES start %s %s\n", what, a);
    fflush(stdout);
}

/* ---- the entries, and what is kept of them */

static int ent_by_name(const char *name)
{
    int i;
    for (i = 0; i < nents; i++)
        if (!strcmp(ents[i].name, name))
            return i;
    return -1;
}

static int pin_at(int e)
{
    int i;
    for (i = 0; i < npins; i++)
        if (pins[i] == e)
            return i;
    return -1;
}

/* The pins in their groups: pins[] is kept in the groups' order, each group's pins in the order shown. */
static void pin_remove(int at)
{
    int n = npins - at - 1;
    memmove(&pins[at], &pins[at + 1], (size_t)n * sizeof *pins);
    memmove(&pin_group[at], &pin_group[at + 1], (size_t)n * sizeof *pin_group);
    memmove(&pin_size[at], &pin_size[at + 1], (size_t)n * sizeof *pin_size);
    npins--;
}

static void pin_insert(int at, int e, int g, int size)
{
    int n = npins - at;
    if (npins >= ENTS)
        return;
    memmove(&pins[at + 1], &pins[at], (size_t)n * sizeof *pins);
    memmove(&pin_group[at + 1], &pin_group[at], (size_t)n * sizeof *pin_group);
    memmove(&pin_size[at + 1], &pin_size[at], (size_t)n * sizeof *pin_size);
    pins[at] = e, pin_group[at] = g, pin_size[at] = size;
    npins++;
}

/* Where group g's k-th pin is in pins[] (its count: just after its last; none: where the group would begin). */
static int pin_pos(int g, int k)
{
    int i;
    for (i = 0; i < npins && pin_group[i] < g; i++)
        ;
    for (; i < npins && pin_group[i] == g && k > 0; i++, k--)
        ;
    return i;
}

static int group_count(int g)
{
    int i, n = 0;
    for (i = 0; i < npins; i++)
        n += pin_group[i] == g;
    return n;
}

static int group_new(void)                      /* a group at the end, named "Group N": its number, or -1 */
{
    if (ngroups >= GROUPS)
        return -1;
    snprintf(gname[ngroups], sizeof gname[0], GUI_T("Group %d"), ngroups + 1);
    return ngroups++;
}

static void groups_tidy(void)                   /* empty groups gone (one is always there) */
{
    int g, i;
    for (g = ngroups - 1; g >= 0 && ngroups > 1; g--) {
        if (group_count(g))
            continue;
        memmove(gname[g], gname[g + 1], (size_t)(ngroups - g - 1) * sizeof gname[0]);
        for (i = 0; i < npins; i++)
            if (pin_group[i] > g)
                pin_group[i]--;
        ngroups--;
    }
}

static void state_save(void)
{
    char p[300];
    FILE *f;
    int i;
    snprintf(p, sizeof p, "%s\\START.CFG", files_home);
    if (!(f = gui_fopen(p, "w")))
        return;
    {                                           /* each group, then its pins with their sizes */
        int g;
        for (g = 0; g < ngroups; g++) {
            fprintf(f, "group\t%s\n", gname[g]);
            for (i = 0; i < npins; i++)
                if (pin_group[i] == g)
                    fprintf(f, "pin\t%s\t%s\n", ents[pins[i]].name, pin_size[i] == GUI_TILE_SMALL ? "small" : "medium");
        }
    }
    for (i = 0; i < nents; i++)
        if (ents[i].uses)
            fprintf(f, "use\t%d\t%s\n", ents[i].uses, ents[i].name);
    for (i = 0; i < nents; i++)
        fprintf(f, "seen\t%u\t%s\n", ents[i].seen, ents[i].name);
    fclose(f);
}

static unsigned now_utc(void)
{
    struct glos_time t;
    memset(&t, 0, sizeof t);
    t.size = sizeof t;
    return glos_time(&t) == 0 ? t.utc : 0;
}

/* The entries not seen before are stamped: with now where START.CFG already had stamps (they are new), as old
   where it had none (the first one, or one of before there were stamps). 1 if any was. */
static int stamp(int had)
{
    unsigned now = now_utc();
    int i, any = 0;
    for (i = 0; i < nents; i++)
        if (!ents[i].seen) {
            ents[i].seen = had ? (now > 2 ? now : 2) : 1;
            any = 1;
        }
    return any;
}

static void state_load(void)
{
    static const char *const first[] = { "FILES.EXE -browse", "NOTEPAD.EXE", "TERM.EXE", "CONTROL.EXE" };
    char p[300], line[200];
    FILE *f;
    int i, e, had = 0, g = 0, grouped = 0;
    npins = 0, ngroups = 1, gname[0][0] = 0;
    snprintf(p, sizeof p, "%s\\START.CFG", files_home);
    if (!(f = gui_fopen(p, "r"))) {             /* (never kept: the first four of GLOS's own, pinned) */
        for (i = 0; i < 4; i++)
            if ((e = ent_by_name(first[i])) >= 0)
                pin_insert(npins, e, 0, GUI_TILE_MEDIUM);
        stamp(0);                               /* (and everything there is, old: kept now, so that what */
        state_save();                           /* comes later is new) */
        return;
    }
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "group\t", 6)) {      /* (before the first, an old START.CFG's pins: one group) */
            if (grouped++ || npins)
                g = group_new() >= 0 ? ngroups - 1 : g;
            snprintf(gname[g], sizeof gname[0], "%s", line + 6);
        } else if (!strncmp(line, "pin\t", 4)) {
            char *t = strchr(line + 4, '\t');   /* (its size after a tab: an old one's has none) */
            if (t)
                *t++ = 0;
            if ((e = ent_by_name(line + 4)) >= 0 && pin_at(e) < 0 && npins < ENTS)
                pin_insert(npins, e, g, t && !strcmp(t, "small") ? GUI_TILE_SMALL : GUI_TILE_MEDIUM);
        } else if (!strncmp(line, "use\t", 4)) {
            char *t = strchr(line + 4, '\t');
            if (t && (e = ent_by_name(t + 1)) >= 0)
                ents[e].uses = atoi(line + 4);
        } else if (!strncmp(line, "seen\t", 5)) {
            char *t = strchr(line + 5, '\t');
            had = 1;
            if (t && (e = ent_by_name(t + 1)) >= 0)
                ents[e].seen = (unsigned)strtoul(line + 5, NULL, 10);
        }
    }
    fclose(f);
    groups_tidy();
    if (stamp(had))
        state_save();                           /* (a new entry's stamp is kept at once: it is new only once) */
}

/* A line's next part, to its tab (or its end). */
static char *part(char **at)
{
    char *s = *at, *t = strchr(s, '\t');
    if (t) {
        *t = 0;
        *at = t + 1;
    } else {
        *at = s + strlen(s);
    }
    return s;
}

/* The Terminal's saved sessions as its tasks (phase F; site.c reads SESSIONS.CFG): "NAME=-session NAME;" each,
   as many as there is room for. */
static void session_tasks(struct ent *e)
{
    const char *names[32];
    int n = site_sessions(names, 32, 1), i;
    size_t at = 0;
    for (i = 0; i < n; i++) {
        int k = snprintf(e->tasks + at, sizeof e->tasks - at, "%s=-session %s;", names[i], names[i]);
        if (k < 0 || (size_t)k >= sizeof e->tasks - at) {
            e->tasks[at] = 0;
            break;
        }
        at += (size_t)k;
    }
}

static void entries_load(void)
{
    static char buf[8192];
    const char *title, *exe;
    unsigned len = 0;
    char *line, *next;
    int i, kind;
    nents = 0;
    for (i = 0; files_app(i, &title, &exe, &kind) && nents < ENTS; i++) {
        struct ent *e = &ents[nents++];
        memset(e, 0, sizeof *e);
        snprintf(e->name, sizeof e->name, "%s", exe);
        snprintf(e->title, sizeof e->title, "%s", title);
        e->kind = kind;
        e->own = 1;
        if (!strncasecmp(exe, "TERM.EXE", 8))
            session_tasks(e);
    }
    buf[0] = 0;
    if (glos_entry_list(buf, sizeof buf - 1, &len) == 0)
        buf[len < sizeof buf - 1 ? len : sizeof buf - 1] = 0;
    for (line = buf; *line && nents < ENTS; line = next) {     /* name, title, group, icon, folder, arguments, tasks */
        struct ent *e = &ents[nents];
        char *at = line, *name, *t, *icon_name;
        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        else
            next = line + strlen(line);
        name = part(&at);
        if (!name[0] || ent_by_name(name) >= 0)
            continue;
        memset(e, 0, sizeof *e);
        snprintf(e->name, sizeof e->name, "%s", name);
        t = part(&at);
        snprintf(e->title, sizeof e->title, "%s", t[0] ? t : name);
        part(&at);                              /* (its group: tiles' groups are a later step) */
        icon_name = part(&at);
        e->kind = icon_name[0] ? icon_by_name(icon_name) : IC_PROGRAM;
        snprintf(e->dir, sizeof e->dir, "%s", part(&at));
        snprintf(e->args, sizeof e->args, "%s", part(&at));
        snprintf(e->tasks, sizeof e->tasks, "%s", part(&at));
        nents++;
    }
    state_load();
}

static void docs_load(void)
{
    static char buf[6000];
    unsigned len = 0;
    char *line, *next;
    ndocs = 0;
    buf[0] = 0;
    if (glos_recent_list(NULL, buf, sizeof buf - 1, &len) == 0)
        buf[len < sizeof buf - 1 ? len : sizeof buf - 1] = 0;
    for (line = buf; *line && ndocs < DOCS; line = next) {     /* "PATH\tPROGRAM" */
        char *at = line;
        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        else
            next = line + strlen(line);
        snprintf(docs[ndocs], sizeof docs[ndocs], "%s", part(&at));
        snprintf(doc_prog[ndocs], sizeof doc_prog[ndocs], "%s", part(&at));
        if (docs[ndocs][0])
            ndocs++;
    }
}

/* The k-th of an entry's tasks ("Label=ARGUMENTS;..."): its label and its arguments. 1; 0 if that part isn't
   one; -1 past the last. */
static int task_at(const char *tasks, int k, char *label, size_t lroom, char *args, size_t aroom)
{
    const char *p = tasks;
    int i;
    for (i = 0; *p; i++) {
        const char *e = strchr(p, ';'), *eq;
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (i == k) {
            if (!(eq = memchr(p, '=', n)))
                return 0;
            snprintf(label, lroom, "%.*s", (int)(eq - p), p);
            snprintf(args, aroom, "%.*s", (int)(n - (size_t)(eq - p) - 1), eq + 1);
            return 1;
        }
        p += n + (e ? 1 : 0);
    }
    return -1;
}

/* ---- the names of the files on the hard drives, for the search. Walked a folder at a time in the shell's idle
   moments (no thread: one folder's read is short), 4000 names at most, six folders deep; walked again when the
   menu comes up five minutes or more after the last walk ended. */

#define NAMES 4000
#define DEPTH 6
#define WALK_AGAIN 300000u              /* milliseconds */

static char *found[NAMES];
static int nfound;
static struct { char *dir; int depth; } *todo;
static int ntodo, todo_room, walking;
static unsigned walked_at;              /* when the last walk ended (glos_ticks; 0: never) */

static void todo_add(const char *dir, int depth)
{
    if (ntodo == todo_room) {
        void *n = realloc(todo, (size_t)(todo_room * 2 + 32) * sizeof *todo);
        if (!n)
            return;
        todo = n, todo_room = todo_room * 2 + 32;
    }
    if ((todo[ntodo].dir = strdup(dir)) != NULL)
        todo[ntodo++].depth = depth;
}

static void walk_tick(void *arg)
{
    struct gui_dirent *e = NULL;
    char path[260], *dir;
    int n, i, depth;
    (void)arg;
    if (!ntodo) {                               /* done */
        walking = 0;
        walked_at = glos_ticks() | 1;
        gui_idle(walk_tick, NULL, 0);
        return;
    }
    dir = todo[0].dir, depth = todo[0].depth;   /* (the oldest first: the folders nearest the root before the deep) */
    memmove(&todo[0], &todo[1], (size_t)(--ntodo) * sizeof *todo);
    n = gui_dir_read(dir, &e);
    for (i = 0; i < n; i++) {
        gui_path_join(path, sizeof path, dir, e[i].name);
        if (recycle_is(dir, e[i].name))
            continue;                           /* (what was deleted is not found) */
        if (e[i].dir) {
            if (depth < DEPTH)
                todo_add(path, depth + 1);
        } else if (nfound < NAMES && (found[nfound] = strdup(path)) != NULL) {
            nfound++;
        }
    }
    free(e);
    free(dir);
}

static void walk_start(void)
{
    char letters[27], root[4];
    int i;
    if (walking || (walked_at && glos_ticks() - walked_at < WALK_AGAIN))
        return;
    for (i = 0; i < nfound; i++)
        free(found[i]);
    nfound = 0;
    gui_drives(letters);
    for (i = 0; letters[i]; i++)
        if (letters[i] >= 'C') {
            snprintf(root, sizeof root, "%c:\\", letters[i]);
            todo_add(root, 0);
        }
    walking = 1;
    gui_idle(walk_tick, NULL, 30);
}

/* ---- the list's rows */

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int has(const char *text, const char *typed)    /* typed is in text, whatever the case */
{
    size_t n = strlen(typed), i;
    for (; *text; text++) {
        for (i = 0; i < n && lower((unsigned char)text[i]) == lower((unsigned char)typed[i]); i++)
            ;
        if (i == n)
            return 1;
    }
    return !n;
}

static void add(int kind, int idx, const char *text)
{
    if (nrows == ROWS)
        return;
    rows[nrows].kind = kind, rows[nrows].idx = idx;
    snprintf(rows[nrows].text, sizeof rows[nrows].text, "%s", text);
    nrows++;
}

static int by_title(const void *a, const void *b)
{
    const char *s = ents[*(const int *)a].title, *t = ents[*(const int *)b].title;
    for (; *s && lower((unsigned char)*s) == lower((unsigned char)*t); s++, t++)
        ;
    return lower((unsigned char)*s) - lower((unsigned char)*t);
}

static int by_uses(const void *a, const void *b)
{
    int d = ents[*(const int *)b].uses - ents[*(const int *)a].uses;
    return d ? d : by_title(a, b);
}

/* An entry's program, as the recent documents name it: its name to the first space. */
static void prog_of(const struct ent *e, char *out, size_t room)
{
    snprintf(out, room, "%s", e->name);
    out[strcspn(out, " ")] = 0;
}

static void fill(void)
{
    const char *typed = search ? gui_get_text(search) : "";
    int order[ENTS], i, n = 0;
    char t[100], name[64];
    nrows = 0;
    if (page == P_POWER) {
        add(R_ACT, A_EXIT, GUI_T("Exit GLOS"));
        add(R_ACT, A_RESTART, GUI_T("Restart GLOS"));
        add(R_ACT, A_REBOOT, GUI_T("Restart the PC"));
        add(R_ACT, A_POWEROFF, GUI_T("Shut down the PC"));  /* (glos poweroff, 2026-12-21: after the others, so
                                                   that each of theirs is where it was, Home and Downs) */
        add(R_ACT, A_BACK, GUI_T("Back"));
    } else if (page == P_NAME) {                /* a group's name: typed in the search field, Enter keeps it */
        add(R_HEAD, 0, GUI_T("Type its name above, then Enter"));
        add(R_ACT, A_BACK, GUI_T("Back"));
    } else if (page >= 0) {                     /* an entry's own page */
        const struct ent *e = &ents[page];
        char prog[48], label[64], args[100];
        int at = pin_at(page), r, any = 0;
        snprintf(t, sizeof t, GUI_T("Open %s"), e->title);
        add(R_ACT, A_OPEN, t);
        add(R_ACT, A_PIN, at >= 0 ? GUI_T("Unpin from Start") : GUI_T("Pin to Start"));
        if (at >= 0) {                          /* its tile: its size, its place in its group, its group */
            int g = pin_group[at];
            add(R_ACT, pin_size[at] == GUI_TILE_SMALL ? A_MEDIUM : A_SMALL,
                pin_size[at] == GUI_TILE_SMALL ? GUI_T("Make its tile medium") : GUI_T("Make its tile small"));
            if (at > 0 && pin_group[at - 1] == g)
                add(R_ACT, A_EARLIER, GUI_T("Move its tile earlier"));
            if (at + 1 < npins && pin_group[at + 1] == g)
                add(R_ACT, A_LATER, GUI_T("Move its tile later"));
            if (group_count(g) > 1 && ngroups < GROUPS)
                add(R_ACT, A_NEWGROUP, GUI_T("Move its tile to a new group"));
            add(R_ACT, A_NAMEGROUP, gname[g][0] ? GUI_T("Rename its group") : GUI_T("Name its group"));
        }
        for (i = 0; (r = task_at(e->tasks, i, label, sizeof label, args, sizeof args)) >= 0; i++) {
            if (!r)
                continue;
            if (!any++)
                add(R_HEAD, 0, GUI_T("Tasks"));
            add(R_TASK, i, label);
        }
        prog_of(e, prog, sizeof prog);
        for (i = 0, n = 0; i < ndocs; i++)
            if (!strcasecmp(doc_prog[i], prog)) {
                if (!n++)
                    add(R_HEAD, 0, GUI_T("Recent"));
                add(R_DOC, i, gui_dos_text(gui_path_name(docs[i]), name, sizeof name));
            }
        add(R_ACT, A_BACK, GUI_T("Back"));
    } else if (typed[0]) {                      /* what the search finds, by kind */
        for (i = 0; i < nents; i++)
            if (has(ents[i].title, typed))
                order[n++] = i;
        qsort(order, (size_t)n, sizeof *order, by_title);
        if (n)
            add(R_HEAD, 0, GUI_T("Programs"));
        for (i = 0; i < n; i++)
            add(R_ENT, order[i], ents[order[i]].title);
        for (i = 0, n = 0; i < NPAGES; i++)
            if (has(GUI_T(pages[i].title), typed)) {
                if (!n++)
                    add(R_HEAD, 0, GUI_T("Settings"));
                add(R_PAGE, i, GUI_T(pages[i].title));
            }
        for (i = 0, n = 0; i < ndocs; i++)
            if (has(gui_path_name(docs[i]), typed)) {
                if (!n++)
                    add(R_HEAD, 0, GUI_T("Documents"));
                add(R_DOC, i, gui_dos_text(gui_path_name(docs[i]), name, sizeof name));
            }
        for (i = 0, n = 0; strlen(typed) >= 2 && i < nfound && n < 8; i++)   /* files by their names: eight at most */
            if (has(gui_path_name(found[i]), typed)) {
                char dir[200], dname[64];
                if (!n++)
                    add(R_HEAD, 0, GUI_T("Files"));
                snprintf(dir, sizeof dir, "%s", found[i]);
                gui_path_up(dir);
                snprintf(t, sizeof t, "%s  (%s)", gui_dos_text(gui_path_name(found[i]), name, sizeof name),
                         gui_dos_text(dir, dname, sizeof dname));
                add(R_FILE, i, t);
            }
        snprintf(t, sizeof t, GUI_T("Run: %s"), typed);
        add(R_RUN, 0, t);
    } else {                                    /* the new entries, those started most, then all by their letters */
        unsigned now = now_utc();
        int letter = 0, fresh = 0;
        for (i = nents - 1; i >= 0 && fresh < 3; i--)   /* (first seen in the last fortnight, and never started) */
            if (ents[i].seen > 1 && !ents[i].uses && (now < ents[i].seen || now - ents[i].seen < 14u * 86400u)) {
                if (!fresh++)
                    add(R_HEAD, 0, GUI_T("Recently added"));
                add(R_ENT, i, ents[i].title);
                say("recent", ents[i].title);
            }
        for (i = 0; i < nents; i++)
            if (ents[i].uses)
                order[n++] = i;
        qsort(order, (size_t)n, sizeof *order, by_uses);
        if (n)
            add(R_HEAD, 0, GUI_T("Most used"));
        for (i = 0; i < n && i < 5; i++)
            add(R_ENT, order[i], ents[order[i]].title);
        for (i = 0; i < nents; i++)
            order[i] = i;
        qsort(order, (size_t)nents, sizeof *order, by_title);
        for (i = 0; i < nents; i++) {
            int c = lower((unsigned char)ents[order[i]].title[0]);
            if (c != letter) {
                t[0] = (char)(c >= 'a' && c <= 'z' ? c - 32 : c), t[1] = 0;
                add(R_HEAD, 0, t);
                letter = c;
            }
            add(R_ENT, order[i], ents[order[i]].title);
        }
    }
    if (list) {
        gui_vlist_changed(list);
        for (i = 0; i < nrows && rows[i].kind == R_HEAD; i++)   /* (the first row that is something) */
            ;
        gui_vlist_set(list, i < nrows ? i : -1);
    }
}

/* ---- the models */

static int l_count(void *ctx) { (void)ctx; return nrows; }

static void l_row(void *ctx, int r, struct gui_vrow *out)
{
    const struct row *w;
    (void)ctx;
    if (r < 0 || r >= nrows)
        return;
    w = &rows[r];
    out->cell[0] = w->text;
    out->id = (unsigned long)r + 1;
    out->icon = w->kind == R_ENT ? icon(ents[w->idx].kind, 0) : w->kind == R_PAGE ? icon(IC_CONTROL, 0)
              : w->kind == R_DOC ? icon(icon_for_file(docs[w->idx], 0), 0) : w->kind == R_RUN ? icon(IC_PROGRAM, 0)
              : w->kind == R_FILE ? icon(icon_for_file(found[w->idx], 0), 0) : NULL;
}

static void say(const char *what, const char *a);
static void state_save(void);

/* The tiles (gui_tiles): the pins, each in its group, small or medium; one dragged to another place is moved. */
static int t_count(void *ctx) { (void)ctx; return npins; }

static void t_tile(void *ctx, int i, struct gui_tile *out)
{
    (void)ctx;
    if (i < 0 || i >= npins)
        return;
    out->text = ents[pins[i]].title;
    out->icon = icon(ents[pins[i]].kind, 0);
    out->big = icon(ents[pins[i]].kind, 1);
    out->group = pin_group[i];
    out->size = pin_size[i];
    out->id = (unsigned long)pins[i] + 1;
}

static int t_groups(void *ctx) { (void)ctx; return ngroups; }
static const char *t_group(void *ctx, int g) { (void)ctx; return g >= 0 && g < ngroups ? gname[g] : ""; }

static void t_move(void *ctx, int i, int g, int at)
{
    int e = pins[i], size = pin_size[i];
    (void)ctx;
    if (g >= ngroups && (g = group_new()) < 0)
        return;
    pin_remove(i);
    pin_insert(pin_pos(g, at), e, g, size);
    groups_tidy();
    state_save();
    gui_tiles_changed(tiles);
    say("moved", ents[e].title);
}

/* ---- what a row does */

static void hide(void)
{
    if (!up)
        return;
    up = 0;
    gui_show(start, 0);
}

static void run_ent(int i, const char *args)
{
    struct ent *e = &ents[i];
    char cmd[320];
    if (e->own)
        snprintf(cmd, sizeof cmd, "%s\\%s%s%s", files_home, e->name, args && args[0] ? " " : "", args ? args : "");
    else
        snprintf(cmd, sizeof cmd, "%s%s%s", e->name, (args ? args : e->args)[0] ? " " : "", args ? args : e->args);
    e->uses++;
    state_save();
    say("run", e->title);
    hide();
    files_run(cmd, e->own ? NULL : e->dir);
}

static void to_page(int p)
{
    page = p;
    if (search && p != P_MAIN)
        gui_set_text(search, "");
    fill();
    if (list)
        gui_focus(list);
}

static void act(int r)
{
    const struct row *w;
    char t[160];
    int e = page, at;
    if (r < 0 || r >= nrows)
        return;
    w = &rows[r];
    switch (w->kind) {
    case R_ENT:
        run_ent(w->idx, NULL);
        break;
    case R_PAGE:
        say("page", pages[w->idx].section);
        hide();
        files_run_app("CONTROL.EXE", pages[w->idx].section);
        break;
    case R_DOC:
        snprintf(t, sizeof t, "%s", docs[w->idx]);
        say("document", t);
        hide();
        files_open(t);
        break;
    case R_FILE:
        snprintf(t, sizeof t, "%s", found[w->idx]);
        say("file", t);
        hide();
        files_open(t);
        break;
    case R_RUN:
        snprintf(t, sizeof t, "%s", gui_get_text(search));
        say("typed", t);
        hide();
        files_run_typed(t);
        break;
    case R_TASK: {                              /* the entry's task: its arguments */
        char label[64], args[100];
        if (task_at(ents[e].tasks, w->idx, label, sizeof label, args, sizeof args) == 1) {
            say("task", args);
            run_ent(e, args);
        }
        break;
    }
    case R_ACT:
        at = e >= 0 ? pin_at(e) : -1;
        switch (w->idx) {
        case A_OPEN:
            run_ent(e, NULL);
            return;
        case A_PIN:
            if (at >= 0) {
                pin_remove(at);
                groups_tidy();
            } else {                            /* (pinned at the end of the last group, medium) */
                pin_insert(npins, e, ngroups - 1, GUI_TILE_MEDIUM);
            }
            say(at >= 0 ? "unpinned" : "pinned", ents[e].title);
            break;
        case A_EARLIER:
        case A_LATER: {
            int to = at + (w->idx == A_EARLIER ? -1 : 1), was = pins[to], ws = pin_size[to];
            pins[to] = pins[at], pin_size[to] = pin_size[at], pins[at] = was, pin_size[at] = ws;
            say("moved", ents[e].title);
            break;
        }
        case A_SMALL:
        case A_MEDIUM:
            pin_size[at] = w->idx == A_SMALL ? GUI_TILE_SMALL : GUI_TILE_MEDIUM;
            say(w->idx == A_SMALL ? "small" : "medium", ents[e].title);
            break;
        case A_NEWGROUP: {
            int g = group_new();
            if (g >= 0) {
                int size = pin_size[at];
                pin_remove(at);
                pin_insert(npins, e, g, size);
                say("grouped", gname[g]);
            }
            break;
        }
        case A_NAMEGROUP:                       /* (the search field takes the name: a page of its own) */
            name_ent = e;
            to_page(P_NAME);
            gui_set_text(search, gname[pin_group[at]]);
            gui_focus(search);
            return;
        case A_BACK:
            to_page(page == P_NAME && name_ent >= 0 ? name_ent : P_MAIN);
            return;
        case A_EXIT:
        case A_RESTART:
        case A_REBOOT:
        case A_POWEROFF:
            say("power", w->idx == A_EXIT ? "exit" : w->idx == A_RESTART ? "restart" : w->idx == A_POWEROFF
                ? "poweroff" : "reboot");
            hide();
            files_power(w->idx == A_EXIT ? FILES_EXIT : w->idx == A_RESTART ? FILES_RESTART : w->idx == A_POWEROFF
                        ? FILES_POWEROFF : FILES_REBOOT);
            return;
        }
        state_save();
        if (tiles)
            gui_tiles_changed(tiles);
        fill();
        break;
    }
}

/* ---- the widgets' functions */

static void search_on(struct gui_widget *w, int what)
{
    (void)w;
    if (page == P_NAME) {                       /* a group's name: Enter keeps it, back to the entry's page */
        int at = name_ent >= 0 ? pin_at(name_ent) : -1;
        if (what == GUI_ON_ACTIVATE && at >= 0) {
            snprintf(gname[pin_group[at]], sizeof gname[0], "%s", gui_get_text(search));
            state_save();
            gui_tiles_changed(tiles);
            say("named", gname[pin_group[at]]);
            to_page(name_ent);
        }
        return;
    }
    if (what == GUI_ON_CHANGE) {
        page = P_MAIN;
        fill();
    } else if (what == GUI_ON_ACTIVATE) {
        act(gui_vlist_get(list));
    }
}

static void list_on(struct gui_widget *w, int what)
{
    if (what == GUI_ON_ACTIVATE)
        act(gui_vlist_get(w));
}

static void tiles_on(struct gui_widget *w, int what)
{
    int r = gui_tiles_get(w);
    if (what == GUI_ON_ACTIVATE && r >= 0 && r < npins)
        run_ent(pins[r], NULL);
}

static void more(void)                          /* the current row's entry, or the current tile's: its own page */
{
    int r;
    if (!up)
        return;
    if (start->focus == tiles) {
        if ((r = gui_tiles_get(tiles)) >= 0 && r < npins)
            to_page(pins[r]);
    } else if ((r = gui_vlist_get(list)) >= 0 && r < nrows && rows[r].kind == R_ENT) {
        to_page(rows[r].idx);
    }
}

static void button(struct gui_widget *w, int what)
{
    (void)what;
    switch (w->id) {
    case 1:
        say("page", "");
        hide();
        files_run_app("CONTROL.EXE", NULL);
        break;
    case 2:
        say("files", "");
        hide();
        files_run_app("FILES.EXE -browse", NULL);
        break;
    case 3:
        more();
        break;
    case 4:
        to_page(P_POWER);
        break;
    }
}

static int key(struct gui_window *w, struct gui_ev *e)
{
    (void)w;
    if (e->type != GUI_EV_KEY)
        return 0;
    if (e->key == GUI_K_ESC) {                  /* back a page, then away */
        if (page == P_NAME && name_ent >= 0)
            to_page(name_ent);
        else if (page != P_MAIN)
            to_page(P_MAIN);
        else
            hide();
        return 1;
    }
    if (e->key == GUI_K_MENU || (e->key == GUI_K_F10 && (e->mods & GLOS_MOD_SHIFT))) {
        more();
        return 1;
    }
    if (e->key == GUI_K_DOWN && start->focus == search) {
        gui_focus(list);
        return 1;
    }
    if (e->ch >= 0x20 && e->ch != 0x7F && !(e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT)) && start->focus != search) {
        char t[80];                             /* typing anywhere else in it: into the search */
        struct gui_ev end;
        snprintf(t, sizeof t, "%s%c", gui_get_text(search), (char)e->ch);
        gui_set_text(search, t);
        gui_focus(search);
        /* (a field given the keyboard chooses its text, and the next letter would take its place: the caret to
           the text's end instead, by the field's own End) */
        memset(&end, 0, sizeof end);
        end.type = GUI_EV_KEY, end.key = GUI_K_END;
        search->cls->event(search, &end);
        if (page != P_NAME) {
            page = P_MAIN;
            fill();
        }
        return 1;
    }
    return 0;
}

static void popdown(struct gui_window *w)
{
    (void)w;
    if (up)
        down_at = glos_ticks() | 1;
    hide();
}

/* The Start menu at x, y: the task bar's edge (above it, or below it when the bar is at the screen's top). The
   window is made the first time, and again if that edge has moved; between times it is hidden, not closed (a
   new window each time could be told of the old one's lost keyboard). */
void start_open(int x, int y)
{
    static const struct gui_model lm = { l_count, l_row, NULL, NULL, NULL };
    static const struct gui_tiles_model tm = { t_count, t_tile, t_groups, t_group, t_move, NULL };
    struct gui_widget *box, *cols, *left, *right, *row;
    int sw, sh;
    if (up) {                                   /* (asked for again while it is up: away) */
        hide();
        return;
    }
    /* A press on the task bar's mark while it was up took it away just now (the press took the keyboard from it,
       then asked for the launcher): it stays away. */
    if (down_at && glos_ticks() - down_at < 300) {
        down_at = 0;
        return;
    }
    down_at = 0;
    gui_screen_size(&sw, &sh);
    if (y > sh / 2)
        y -= START_H;
    if (start && (x != start_x || y != start_y)) {
        gui_close(start);
        start = NULL;
    }
    if (!start) {
        start = gui_window_at(GUI_T("Start"), x, y, START_W, START_H, GUI_W_POPUP | GUI_W_BARE);
        start_x = x, start_y = y;
        start->on_key = key;
        start->on_popdown = popdown;
        box = gui_vbox(start->root, 6, 6);
        gui_grow(box, 1);
        cols = gui_hbox(box, 8, 0);
        gui_grow(cols, 1);
        left = gui_vbox(cols, 4, 0);
        gui_size(left, 190, 0);
        search = gui_field(left, 20);
        gui_on(search, search_on, 0);
        list = gui_vlist(left, 1, NULL, NULL, &lm);
        gui_grow(list, 1);
        gui_on(list, list_on, 0);
        right = gui_vbox(cols, 4, 0);
        gui_grow(right, 1);
        gui_label(right, GUI_T("Pinned"));
        tiles = gui_tiles(right, &tm);
        gui_grow(tiles, 1);
        gui_on(tiles, tiles_on, 0);
        row = gui_hbox(box, 6, 0);
        gui_button(row, GUI_T("&Settings"), button, 1);
        gui_button(row, GUI_T("&Files"), button, 2);
        gui_space(row, 0, 0);
        gui_button(row, GUI_T("&More"), button, 3);
        gui_button(row, GUI_T("&Power"), button, 4);
    }
    entries_load();
    docs_load();
    walk_start();                               /* (the files' names, for the search: in the idle moments from now) */
    page = P_MAIN;
    gui_set_text(search, "");
    fill();
    gui_tiles_changed(tiles);
    gui_tiles_set(tiles, npins ? 0 : -1);
    gui_focus(search);
    gui_show(start, 1);
    up = 1;
    say("up", "");
}

/* The shell is ending (its desktop window closed): the menu's window goes too, hidden as it may be. */
void start_hide(void) { hide(); }             /* (the Guide: the dashboard in front) */

void start_end(void)
{
    if (start)
        gui_close(start);
    start = NULL;
    up = 0;
}
