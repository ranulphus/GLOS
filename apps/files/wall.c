/* FILES: the desktop's wallpaper (phase D, docs/v1/phase-d.md D4).
 *
 * [desktop] wallpaper names a picture; [desktop] wallpaper_style says how it is put on the desktop (wallmake.h:
 * fill, stretch, centre or tile). The shell makes it once into a picture the desktop's size, draws that under the
 * icons, and makes it again when either setting or the screen changes. With none, or one that can't be read, the
 * desktop is its theme's colour. The 2D library dithers it on an 8-bit desktop.
 *
 * (2026-12-20) The picture is made by a toolkit task, on a worker's thread: read, decoded and fitted to the desktop
 * on the desktop's window thread, a big JPEG held the Start menu, the icons and the folder windows for seconds (more
 * on a 486), at the shell's start, a change of either setting, of the theme and of the mode. What was shown stays
 * until the new picture is ready (at the start, the desktop's colour; after a mode change too, the picture before
 * being made for another size), then it is put in and the desktop drawn once. A newer change calls off one still
 * being made (given up between reading, decoding and fitting; one called off is dropped at its end, whatever it
 * made). With no threads to be had it is made here on the window's thread, as before. A picture of more pixels than
 * wallmake_most allows (4 megapixels; fewer on a PC of less than 64 MB) is refused from its header, nothing decoded,
 * and a notification says so. Its lines on stdout: "FILES wallpaper ready STYLE PATH" (shown: what a script waits
 * for before a picture of the desktop), "FILES wallpaper refused WxH PATH", "FILES wallpaper unreadable PATH" and
 * "FILES wallpaper dropped STYLE PATH" (one called off). No wallpaper set is the desktop's colour at once, unsaid. */
#define WALLMAKE_STB_ELSEWHERE          /* (the decoders' code is picfile.c's here: thumbs.c) */
#include "wallmake.h"

#include "files.h"

static unsigned *wall;                  /* the desktop's picture, 00RRGGBBh, wall_w by wall_h (NULL: none) */
static int wall_w, wall_h;
static struct gui_widget *wall_on;      /* the desktop's area: drawn again when a picture is put in */

struct walljob {                        /* a picture asked for: what for, and what was made of it */
    char path[200], style[16];
    int w, h;                           /* the desktop's size */
    unsigned back;                      /* round a centred picture: the theme's colour (read on the window's thread) */
    unsigned long most;                 /* the most pixels it may have (wallmake_most, asked on the window's thread) */
    unsigned *made;                     /* w by h (NULL: none) */
    int pw, ph, why;                    /* the picture's own size (from its header); why none was made */
};

static struct gui_task *job;            /* the picture being made (NULL: none) ... */
static struct walljob *job_arg;         /* ... and its record: a picture made for any other came too late */
static glos_handle note;                /* the last notification of a picture refused (let go at the next) */

/* The work, on a worker's thread (t NULL: the window's, no threads to be had): the picture's header read, then the
   rest of it, decoded, put on the desktop; given up between the steps once it is called off. */
static void wall_work(struct gui_task *t, void *arg)
{
    struct walljob *j = arg;
    unsigned char *d;
    unsigned *px;
    size_t n;
    if (t && gui_task_cancelled(t))
        return;
    if (!(d = wallmake_load(j->path, j->most, &n, &j->pw, &j->ph, &j->why)))
        return;
    if (t && gui_task_cancelled(t)) {
        free(d);
        return;
    }
    if (!(px = wallmake_decode(d, n, &j->pw, &j->ph)))
        return;
    if (t && gui_task_cancelled(t)) {
        stbi_image_free(px);
        return;
    }
    j->made = wallmake_fit(px, j->pw, j->ph, j->style, j->w, j->h, j->back);
}

static const char *style_name(const char *style)       /* (as wallmake_layout takes it: the default is fill) */
{
    int k = wallmake_layout(style);
    return k == GUI_PIC_STRETCH ? "stretch" : k == GUI_PIC_TILE ? "tile" : k == GUI_PIC_CENTRE ? "centre" : "fill";
}

/* (The window's thread) What was made put in, the one before let go, and the desktop drawn again. */
static void wall_shown(struct walljob *j)
{
    free(wall);
    wall = j->made, j->made = NULL;
    wall_w = j->w, wall_h = j->h;
    if (wall) {
        printf("FILES wallpaper ready %s %s\n", style_name(j->style), j->path);
    } else if (j->why == WALLMAKE_BIG) {
        char text[128];
        unsigned long m = (j->most + 50000) / 100000;   /* (in tenths of a million) */
        snprintf(text, sizeof text, GUI_T("%.40s is %d by %d pixels, more than a wallpaper may have on this PC "
                                          "(%lu.%lu million)."), gui_path_name(j->path), j->pw, j->ph, m / 10, m % 10);
        if (note)
            glos_close(note);
        note = glos_notify(GUI_T("Wallpaper not shown"), text, 0, 0, 0, 0);
        printf("FILES wallpaper refused %dx%d %s\n", j->pw, j->ph, j->path);
    } else {
        printf("FILES wallpaper unreadable %s\n", j->path);
    }
    fflush(stdout);
    if (wall_on)
        gui_damage(wall_on);
}

static void wall_done(struct gui_window *w, void *arg, int cancelled)    /* (the window's thread) */
{
    struct walljob *j = arg;
    (void)w;
    if (j == job_arg && !cancelled) {
        job = NULL, job_arg = NULL;
        wall_shown(j);
    } else {                                    /* (called off: a newer one asked for) */
        if (j == job_arg)
            job = NULL, job_arg = NULL;
        printf("FILES wallpaper dropped %s %s\n", style_name(j->style), j->path);
        fflush(stdout);
    }
    free(j->made);
    free(j);
}

/* The wallpaper made for the desktop's area `on`, w by h, from the settings as they are now: by a task, the one shown
   till then staying until it is ready (wall_shown draws `on` again then); no wallpaper set, the desktop's colour at
   once. 1 if there is one, or one being made. */
int wall_load(struct gui_widget *on, int w, int h)
{
    char path[200], style[16];
    struct walljob *j;
    int set = 0;
    wall_on = on;
    if (job) {                                  /* one still being made for what was asked before: called off */
        gui_task_cancel(job);
        job = NULL, job_arg = NULL;             /* (its end frees its record: wall_done) */
    }
    if (wall && (wall_w != w || wall_h != h)) { /* (made for another size, never drawn again: let go before the next
                                                   one's memory is wanted) */
        free(wall);
        wall = NULL;
    }
    path[0] = style[0] = 0;
    if (glos_setting_get("desktop", "wallpaper", path, sizeof path, &set) != 0 || !path[0] || w < 1 || h < 1
        || !(j = calloc(1, sizeof *j))) {
        free(wall);
        wall = NULL;
        return 0;
    }
    glos_setting_get("desktop", "wallpaper_style", style, sizeof style, &set);
    snprintf(j->path, sizeof j->path, "%s", path);
    snprintf(j->style, sizeof j->style, "%s", style);
    j->w = w, j->h = h, j->back = GUI_ROLE(GLOS_ROLE_DESK), j->most = wallmake_most(), j->why = WALLMAKE_NONE;
    if ((job = gui_task_start(files_desktop(), NULL, wall_work, j, wall_done, 0)) != NULL) {
        job_arg = j;
        return 1;
    }
    wall_work(NULL, j);                         /* (no threads to be had: here, the desktop waiting, as before) */
    wall_shown(j);
    free(j->made);
    free(j);
    return wall != NULL;
}

/* The desktop's background in a part of the surface w by h at ox, oy (the desktop's window): the wallpaper, or
   the theme's colour. */
void wall_draw(struct gfx_surface *s, int ox, int oy, int w, int h)
{
    unsigned a = GUI_ROLE(GLOS_ROLE_DESK), b = gui_theme.colour2[GLOS_ROLE2_DESK2];
    int y, k;
    if (wall && wall_w == w && wall_h == h) {
        gfx_image(s, ox, oy, wall, wall_w, wall_h, (unsigned)wall_w);
        return;
    }
    if (b == a || (b >> 24) || h < 2 || gui_theme.title_fill != GLOS_FILL_GRADIENT) {
        gfx_fill(s, ox, oy, w, h, a);           /* (the theme's colour: a gradient only with a theme of gradients,
                                                   synthwave's, 2.27; [desktop] colour makes DESK2 the same) */
        return;
    }
    for (y = 0; y < h; y++) {                   /* from the desktop's colour at the top to DESK2 at the bottom */
        unsigned c = 0;
        for (k = 0; k < 24; k += 8) {
            int ca = (int)(a >> k & 255), cb = (int)(b >> k & 255);
            c |= (unsigned)(ca + (cb - ca) * y / (h - 1)) << k;
        }
        gfx_fill(s, ox, oy + y, w, 1, c);
    }
}
