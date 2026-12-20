/* CONTROL: the desktop's look (phase D, docs/v1/phase-d.md D5): beside the Desktop page's settings, a small
 * picture of the desktop as the wallpaper, its style and the desktop's colour in the page would make it (not yet
 * applied: what the fields and the list say), a button that chooses the picture with the file dialog, and one
 * that picks the colour with the colour dialog.
 *
 * The picture is made as FILES makes the real one (apps/files/wallmake.h: the toolkit's gui_picture_fit), for the
 * screen's own work area, then made small (80 by 60, stretched by the same); the task bar and a window are drawn on it
 * in the theme's colours. It follows the fields and the list as they change (parity plan B4: told by the Control
 * Panel as the user changes one and as one changes elsewhere, not polled): made again at once for the list, a picture
 * chosen or a colour picked, and for what is typed once the typing stops a moment. Made on a worker's thread (a
 * toolkit task, 2026-12-20: a big JPEG's decoding held the window seconds), the picture before it shown till then, one
 * still being made for what the page said before called off. */
#include "../files/wallmake.h"

#include <strings.h>

#include <glos/config.h>
#include "control.h"
#include "../shared/startup.h"

#define PW 80                           /* (what the Desktop page has room for beside its settings at 640x480) */
#define PH 60

static struct gui_window *owner;
static char su_home[100];               /* this program's folder (GLOS's own programs are beside it) */
static struct gui_widget *field, *choice, *view, *colour;
static const char *const *styles;       /* the choice's values, as the schema has them */
static unsigned small[PW * PH];
static int have;                        /* small[] is a wallpaper's (else the desktop's colour) */
static char seen_path[200], seen_style[16], seen_colour[8];

#define STILL_MS 200                    /* (what is typed: the picture made again once the keys stop this long) */

static const char *style_now(void)
{
    int v = gui_value(choice), i;
    for (i = 0; i < v && styles && styles[i]; i++)     /* (the words NULL-ended: past them, the default) */
        ;
    return v >= 0 && i == v && styles && styles[v] ? styles[v] : "fill";
}

/* The desktop's colour as the page says it now: its field's, or (theme, or not a colour yet) the theme's. */
static unsigned back(void)
{
    unsigned rgb;
    return colour && cfg_colour(gui_get_text(colour), &rgb) == 0 ? rgb : GUI_ROLE(GLOS_ROLE_DESK);
}

/* (2026-12-20) A picture is made on a worker's thread (the toolkit's tasks), not the window's: a big JPEG took
   seconds to decode there (a 486's, a P3's with a camera's picture), the Control Panel deaf meanwhile, and again at
   each pause in the typing. The record of one asked for: what it was asked for, and what it made. */
struct lookjob {
    char path[200], style[16];
    int w, h;
    unsigned back;                      /* (the desktop's colour as the page said it: the theme read here, not there) */
    unsigned *small;                    /* made: PW by PH pixels (NULL: no picture) */
};

static struct gui_task *job;            /* the picture being made (NULL: none) ... */
static struct lookjob *job_arg;         /* ... and its record: a picture made for any other came too late */

/* The work: the picture read, decoded and put on the work area as FILES would (wallmake.h), then made small (each
   place the mean of the pixels it stands for: the toolkit's scaling). Given up between the steps once another is
   wanted (the decoding itself runs to its end). t NULL: on the window's thread (no threads). */
static void look_work(struct gui_task *t, void *arg)
{
    struct lookjob *j = arg;
    unsigned *full;
    if (t && gui_task_cancelled(t))
        return;
    if ((full = wallmake(j->path, j->style, j->w, j->h, j->back)) != NULL) {
        if (!t || !gui_task_cancelled(t))
            j->small = gui_picture_fit(full, j->w, j->h, GUI_PIC_STRETCH, PW, PH, 0);
        free(full);
    }
}

/* ... shown (the picture till then stayed); said ("CONTROL look picture=1 fill C:\FM\PICTURE.PNG": 0 for none, the
   desktop's colour alone), what a script waits for once what it typed or chose is shown (control-find: on the 486
   the picture came after a pause's end, gate11). */
static void look_shown(const struct lookjob *j)
{
    have = j->small != NULL;
    if (have)
        memcpy(small, j->small, sizeof small);
    gui_damage(view);
    printf("CONTROL look picture=%d %s%s%s\n", have, j->style, j->path[0] ? " " : "", j->path);
    fflush(stdout);
}

static void look_done(struct gui_window *w, void *arg, int cancelled)    /* (the window's thread) */
{
    struct lookjob *j = arg;
    (void)w;
    if (j == job_arg) {                         /* (one called off isn't job_arg any more: dropped) */
        job = NULL, job_arg = NULL;
        if (!cancelled)
            look_shown(j);
    }
    free(j->small);
    free(j);
}

/* The picture again, from what the page says now. None: the desktop's colour at once. A picture: made by a task, the
   one shown till then staying; one still being made for what the page said before is called off. */
static void make(void)
{
    struct glos_screen scr;
    struct lookjob *j;
    if (job) {
        gui_task_cancel(job);
        job = NULL, job_arg = NULL;             /* (its end frees its record: look_done) */
    }
    if (!(j = calloc(1, sizeof *j)))
        return;
    snprintf(j->path, sizeof j->path, "%s", seen_path);
    snprintf(j->style, sizeof j->style, "%s", seen_style);
    j->w = 640, j->h = 460, j->back = back();
    memset(&scr, 0, sizeof scr);
    scr.size = sizeof scr;
    if (glos_screen(&scr) == 0 && scr.work_w > 0 && scr.work_h > 0)
        j->w = scr.work_w, j->h = scr.work_h;
    if (j->path[0] && (job = gui_task_start(owner, NULL, look_work, j, look_done, 0)) != NULL) {
        job_arg = j;
        return;
    }
    look_work(NULL, j);                         /* (no picture, or no threads: here) */
    look_shown(j);
    free(j->small);
    free(j);
}

static void draw(struct gui_widget *w, struct gfx_surface *s)
{
    int x = w->r.x + 1, y = w->r.y + 1;         /* (inside the line round it) */
    if (have)
        gfx_image(s, x, y, small, PW, PH, PW);
    else
        gfx_fill(s, x, y, PW, PH, back());
    gfx_fill(s, x + 14, y + 10, 36, 24, GUI_ROLE(GLOS_ROLE_FACE));              /* a window, */
    gfx_fill(s, x + 14, y + 10, 36, 4, GUI_ROLE(GLOS_ROLE_TITLE));
    gfx_frame(s, x + 14, y + 10, 36, 24, GUI_ROLE(GLOS_ROLE_FRAME));
    gfx_fill(s, x, y + PH - 5, PW, 5, GUI_ROLE(GLOS_ROLE_BAR));                 /* the task bar, */
    gfx_frame(s, x - 1, y - 1, PW + 2, PH + 2, GUI_ROLE(GLOS_ROLE_LINE));       /* and the screen's edge */
}

/* Choose a picture...: the file dialog, from the folder of the one the field has; with none, from GLOS's own
   wallpapers' (WALLS beside the programs: tools/mkwalls.py), which is also one of its places. */
static void choose(struct gui_widget *b, int what)
{
    static const char *const filters[] = { "Pictures|*.PNG;*.JPG;*.JPEG;*.BMP;*.GIF;*.TGA", "Every file|*.*", NULL };
    static char walls[120];
    const char *places[2] = { NULL, NULL };
    struct gui_file_opts o;
    char path[200];
    (void)b, (void)what;
    memset(&o, 0, sizeof o);
    o.filters = filters;
    snprintf(walls, sizeof walls, "%s%sWALLS", su_home, su_home[0] ? "\\" : "");
    if (gui_is_dir(walls))
        places[0] = walls;
    o.recent = places;
    snprintf(path, sizeof path, "%s", gui_get_text(field));
    if (!path[0] && places[0])
        snprintf(path, sizeof path, "%s", walls);
    if (gui_file_dialog_ex(owner, GUI_T("Wallpaper"), 0, path, sizeof path, &o) == 1) {
        gui_set_text(field, path);
        gui_send(field, GUI_ON_CHANGE);         /* (as the user's typing: the binder's, Apply's to write; B4) */
        look_sync(1);                           /* (chosen, not typed: shown at once) */
    }
}

/* Pick colour...: the colour dialog, from the field's colour (or the desktop's now); the one picked written in
   the field as the setting has it (RRGGBB). */
static void pick(struct gui_widget *b, int what)
{
    unsigned rgb = back();
    char hex[8];
    (void)b, (void)what;
    if (gui_colour_dialog(owner, GUI_T("Desktop Colour"), &rgb) == 1) {
        snprintf(hex, sizeof hex, "%06X", rgb & 0xFFFFFF);
        gui_set_text(colour, hex);
        gui_send(colour, GUI_ON_CHANGE);        /* (the binder's, as typed) */
        look_sync(1);                           /* (chosen, not typed: shown at once) */
    }
}

static void still_tick(void *arg)       /* the typing stopped: the picture as the fields say */
{
    (void)arg;
    gui_idle(still_tick, NULL, 0);
    look_sync(1);
}

/* The picture follows the page: made again at once for another style (or now), else once the typing stops. */
void look_sync(int now)
{
    const char *p, *st, *co;
    if (!field)
        return;
    p = gui_get_text(field), st = style_now(), co = colour ? gui_get_text(colour) : "";
    if (!strcmp(p, seen_path) && !strcmp(st, seen_style) && !strncmp(co, seen_colour, sizeof seen_colour - 1))
        return;
    if (!now && !strcmp(st, seen_style)) {
        gui_idle(still_tick, NULL, STILL_MS);   /* (again from now at each key) */
        return;
    }
    gui_idle(still_tick, NULL, 0);
    snprintf(seen_path, sizeof seen_path, "%s", p);
    snprintf(seen_style, sizeof seen_style, "%s", st);
    snprintf(seen_colour, sizeof seen_colour, "%s", co);
    make();
}

/* ---- the programs started with the desktop ([desktop] start) and those kept switched off ([desktop] start_off),
   as one list (apps/shared/startup.c: the Task Manager's Startup page has the same)

   Startup...: a dialog with the two fields' programs one a row, each started or switched off. Switch off (or on)
   moves the chosen one between them, keeping its place; Add... chooses one with the file dialog (one beside this
   program is written by its name alone, as the setting has GLOS's own), started; Remove takes the chosen row out.
   OK writes both fields back, Cancel leaves them. A program in both fields is started (start wins): the dialog, and
   the page as it is read (look_loaded), take it out of the second. */

#define SU_ADD    10                   /* (its buttons: not GUI_OK's and GUI_CANCEL_R's numbers) */
#define SU_REMOVE 11
#define SU_SWITCH 12

static struct gui_widget *su_field, *su_off, *su_list, *su_switch;
static struct gui_window *su_win;
static struct startup_prog su[STARTUP_MAX];
static int su_n;

/* Switch off, or Switch on, for the chosen row (usable when one is chosen). */
static void su_button_text(void)
{
    int r = gui_list_get(su_list);
    gui_set_text(su_switch, r >= 0 && r < su_n && !su[r].on ? GUI_T("S&witch on") : GUI_T("S&witch off"));
    gui_enable(su_switch, r >= 0 && r < su_n);
}

static void su_fill(void)
{
    int i, keep = gui_list_get(su_list);
    gui_list_clear(su_list);
    for (i = 0; i < su_n; i++) {
        const char *cells[2];
        cells[0] = su[i].name, cells[1] = su[i].on ? GUI_T("started") : GUI_T("switched off");
        gui_list_add(su_list, cells, NULL, NULL);
    }
    if (su_n)
        gui_list_set(su_list, keep >= 0 && keep < su_n ? keep : su_n - 1);
    su_button_text();
}

static void su_chosen(struct gui_widget *w, int what)
{
    (void)w;
    if (what == GUI_ON_SELECT)
        su_button_text();
}

static void su_button(struct gui_widget *b, int what)
{
    static const char *const filters[] = { "Programs|*.EXE;*.COM;*.BAT", "Every file|*.*", NULL };
    char start[STARTUP_LONGEST + 1], off[STARTUP_LONGEST + 1];
    int r = gui_list_get(su_list), i;
    (void)what;
    if (b->id == SU_SWITCH) {                   /* Switch off, Switch on */
        if (r < 0 || r >= su_n)
            return;
        su[r].on = !su[r].on;
        su_fill();
    } else if (b->id == SU_ADD && su_n < STARTUP_MAX) {        /* Add... */
        struct gui_file_opts o;
        char path[160], *name;
        memset(&o, 0, sizeof o);
        o.filters = filters;
        path[0] = 0;
        if (gui_file_dialog_ex(su_win, GUI_T("Add a Program"), 0, path, sizeof path, &o) != 1 || !path[0])
            return;
        if (strchr(path, ' ')) {
            gui_message(su_win, GUI_T("Start With The Desktop"), GUI_T("A program whose path has a space can't be listed here."),
                        GUI_MB_OK);
            return;
        }
        name = strrchr(path, '\\');
        if (name && su_home[0] && (size_t)(name - path) == strlen(su_home) && !strncasecmp(path, su_home, strlen(su_home)))
            snprintf(su[su_n].name, sizeof su[0].name, "%s", name + 1);      /* (beside GLOS: its name alone) */
        else
            snprintf(su[su_n].name, sizeof su[0].name, "%s", path);
        su[su_n++].on = 1;
        gui_list_set(su_list, su_n - 1);
        su_fill();
    } else if (b->id == SU_REMOVE) {            /* Remove */
        if (r < 0 || r >= su_n)
            return;
        for (i = r; i + 1 < su_n; i++)
            su[i] = su[i + 1];
        su_n--;
        su_fill();
    } else if (b->id == GUI_OK) {
        if (startup_write(su, su_n, start, sizeof start, off, sizeof off) != 0) {
            gui_message(su_win, GUI_T("Start With The Desktop"),
                        GUI_T("Each list may be 120 characters long at most: remove a program."), GUI_MB_OK);
            return;
        }
        gui_set_text(su_field, start);
        gui_send(su_field, GUI_ON_CHANGE);      /* (the binder's, Apply's to write: B4) */
        if (su_off) {
            gui_set_text(su_off, off);
            gui_send(su_off, GUI_ON_CHANGE);
        }
        gui_end_modal(su_win, GUI_OK);
    } else if (b->id == GUI_CANCEL_R) {
        gui_end_modal(su_win, GUI_CANCEL_R);
    }
}

static void startup(struct gui_widget *b, int what)
{
    static const char *const heads[2] = { GUI_N("Program"), GUI_N("At the start") };
    static const int widths[2] = { 200, 100 };
    struct gui_widget *box, *row;
    (void)b, (void)what;
    su_n = startup_read(gui_get_text(su_field), su_off ? gui_get_text(su_off) : "", su, STARTUP_MAX, NULL);
    su_win = gui_window(GUI_T("Start With The Desktop"), 360, 220, GUI_W_DIALOG);
    su_win->owner = owner;
    box = gui_vbox(su_win->root, 6, 8);
    gui_grow(box, 1);
    gui_label(box, GUI_T("Started each time the desktop comes on, or kept switched off:"));
    su_list = gui_list(box, 2, heads, widths);
    gui_grow(su_list, 1);
    gui_on(su_list, su_chosen, 0);
    row = gui_hbox(box, 6, 0);
    su_switch = gui_button(row, GUI_T("S&witch off"), su_button, SU_SWITCH);
    gui_button(row, GUI_T("&Add..."), su_button, SU_ADD);
    gui_button(row, GUI_T("&Remove"), su_button, SU_REMOVE);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), su_button, GUI_OK)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), su_button, GUI_CANCEL_R)->flags |= GUI_CANCEL;
    su_fill();
    gui_modal(su_win);
    su_win = NULL;
}

void look_loaded(void)
{
    char start[STARTUP_LONGEST + 1], off[STARTUP_LONGEST + 1];
    struct startup_prog p[STARTUP_MAX];
    int n, both = 0;
    if (!su_field || !su_off)
        return;
    n = startup_read(gui_get_text(su_field), gui_get_text(su_off), p, STARTUP_MAX, &both);
    if (both && startup_write(p, n, start, sizeof start, off, sizeof off) == 0) {
        gui_set_text(su_off, off);              /* (written by Apply, as any change of the page's: the binder told) */
        gui_send(su_off, GUI_ON_CHANGE);
        printf("CONTROL start_off without start's: %s\n", off);
        fflush(stdout);
    }
}

/* The picture and its button in `side`, for the wallpaper's field and its style's list (whose values are
   `values`, NULL-ended); Pick colour..., for the desktop colour's field (`desk_colour`); and Startup..., for the
   fields of the programs started with the desktop and kept switched off (`start`, `start_off`). */
void look_add(struct gui_widget *side, struct gui_window *win, struct gui_widget *path, struct gui_widget *style,
              const char *const *values, struct gui_widget *start, struct gui_widget *start_off,
              struct gui_widget *desk_colour, const char *argv0)
{
    const char *sl = NULL, *q;
    size_t i;
    for (q = argv0; *q; q++)                    /* this program's folder, as DOS writes it (GLOS's own are there) */
        if (*q == '\\' || *q == '/')
            sl = q;
    snprintf(su_home, sizeof su_home, "%.*s", sl ? (int)(sl - argv0) : 0, argv0);
    for (i = 0; su_home[i]; i++)
        if (su_home[i] == '/')
            su_home[i] = '\\';
    su_field = start;
    su_off = start_off;
    owner = win;
    field = path;
    choice = style;
    styles = values;
    colour = desk_colour;
    view = gui_canvas(side, PW + 2, PH + 2, draw, NULL);
    gui_button(side, GUI_T("&Choose..."), choose, 0);
    if (colour)
        gui_button(side, GUI_T("&Pick colour..."), pick, 0);
    if (start)
        gui_button(side, GUI_T("Start&up..."), startup, 0);
    seen_path[0] = 1, seen_path[1] = 0;         /* (nothing seen: the first look makes it) */
}
