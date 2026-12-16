/* Removable drives for the apps (drives.h; U7, API 2.35). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "drives.h"

int drv_read(struct drv_list *l)
{
    struct glos_sys_drive d[DRV_MAX];
    int n = glos_sys_drives(d, DRV_MAX), i;
    if (n < 0) {                                /* (a GLOS before 2.35: nothing of this offered) */
        int was = l->known && l->n;
        l->known = 0, l->n = 0;
        return was;
    }
    for (i = 0; i < n; i++) {                   /* (strings ended, whatever GLOS gave) */
        d[i].label[sizeof d[i].label - 1] = 0;
        d[i].device[sizeof d[i].device - 1] = 0;
    }
    if (l->known && n == l->n && !memcmp(d, l->d, (size_t)n * sizeof d[0]))
        return 0;
    memcpy(l->d, d, (size_t)n * sizeof d[0]);
    l->n = n;
    l->known = 1;
    return 1;
}

const struct glos_sys_drive *drv_at(const struct drv_list *l, int letter)
{
    int i;
    if (letter >= 'a' && letter <= 'z')
        letter -= 32;
    for (i = 0; i < l->n; i++)
        if (l->d[i].letter && (int)l->d[i].letter == letter)
            return &l->d[i];
    return NULL;
}

int drv_can_put_away(const struct glos_sys_drive *d)
{
    return d && d->letter && (d->flags & GLOS_DRVS_REMOVABLE) && (d->flags & GLOS_DRVS_MOUNTED)
        && (d->slot || d->kind == GLOS_DRIVE_CD);
}

int drv_ejectable(const struct glos_sys_drive *d) { return d && (d->flags & GLOS_DRVS_EJECTABLE) != 0; }

const char *drv_kind(const struct glos_sys_drive *d)
{
    switch (d->kind) {
    case GLOS_DRIVE_FLOPPY: return GUI_T("Floppy drive");
    case GLOS_DRIVE_CD: return GUI_T("CD drive");
    case GLOS_DRIVE_NET: return GUI_T("Network drive");
    case GLOS_DRIVE_RAM: return GUI_T("RAM disk");
    }
    return d->bus == GLOS_BUS_USB ? GUI_T("USB stick") : d->slot ? GUI_T("Removable disk") : GUI_T("Hard disk");
}

void drv_name(const struct glos_sys_drive *d, char *out, size_t room)
{
    if (d->letter)
        snprintf(out, room, "%s (%c:)", drv_kind(d), (char)d->letter);
    else
        snprintf(out, room, GUI_T("%s (not mounted)"), drv_kind(d));
}

void drv_kb(unsigned kb, char *out, size_t room)
{
    if (kb == 0xFFFFFFFFu)
        snprintf(out, room, "%s", "");
    else if (kb >= 1048576u)
        snprintf(out, room, GUI_T("%u.%u GB"), kb >> 20, ((kb >> 10) & 1023) * 10 / 1024);
    else if (kb >= 10240)
        snprintf(out, room, GUI_T("%u MB"), kb >> 10);
    else if (kb >= 1024)
        snprintf(out, room, GUI_T("%u.%u MB"), kb >> 10, (kb & 1023) * 10 / 1024);
    else
        snprintf(out, room, GUI_T("%u KB"), kb);
}

void drv_about(const struct glos_sys_drive *d, char *out, size_t room)
{
    char total[24], free_t[24];
    size_t m = 0;
    out[0] = 0;
    drv_kb(d->total_kb, total, sizeof total);
    drv_kb(d->free_kb, free_t, sizeof free_t);
    if (d->label[0])
        m += (size_t)snprintf(out + m, room - m, "%s", d->label);
    if (!d->letter && (d->flags & GLOS_DRVS_REMOVABLE) && m < room)
        m += (size_t)snprintf(out + m, room - m, GUI_T("%sdisk %u, not mounted: Mount brings it back"), m ? "; " : "",
                              d->slot);
    else if (d->kind == GLOS_DRIVE_CD && !(d->flags & GLOS_DRVS_MOUNTED) && m < room)
        m += (size_t)snprintf(out + m, room - m, "%s%s", m ? "; " : "", GUI_T("no disc"));
    else if (free_t[0] && total[0] && m < room)
        m += (size_t)snprintf(out + m, room - m, GUI_T("%s%s free of %s"), m ? "; " : "", free_t, total);
    else if (total[0] && m < room)
        m += (size_t)snprintf(out + m, room - m, "%s%s", m ? "; " : "", total);
    if ((d->flags & GLOS_DRVS_UNCLEAN) && m < room)
        m += (size_t)snprintf(out + m, room - m, "%s%s", m ? "; " : "",
                              GUI_T("not put away last time: CHKDSK /F checks it"));
    if (d->open_files && m < room)
        snprintf(out + m, room - m, GUI_T("%sfiles open: %u"), m ? "; " : "", d->open_files);
}

void drv_holder(const struct glos_sys_open *o, char *out, size_t room)
{
    char name[20];
    snprintf(name, sizeof name, "%.15s", o->holder);
    if (!name[0] && o->app) {                   /* (an app GLOS named no program for: by PROGRAMS' list) */
        struct glos_program p[32];
        unsigned n = 0, i;
        if (glos_programs(p, sizeof p, &n) == 0 || n)
            for (i = 0; i < n && i < 32; i++)
                if (p[i].kind == GLOS_PROG_APP && p[i].id == o->app)
                    snprintf(name, sizeof name, "%.15s", p[i].name);
    }
    if (!name[0] && o->app)
        snprintf(name, sizeof name, GUI_T("app %u"), o->app);
    else if (!name[0])
        snprintf(name, sizeof name, "%s", "GLOS");
    if (!o->app && o->machine)
        snprintf(out, room, GUI_T("%s (machine %u)"), name, o->machine);
    else
        snprintf(out, room, "%s", name);
}

static void say(const char *who, const char *what, int letter)
{
    printf("%s drive %s %c:\n", who ? who : "APP", what, (char)letter);
    fflush(stdout);
}

/* ---- the busy drive's dialog: who holds which file on it; Close Program asks the chosen one's app to end; Try
   Again puts the drive away if nothing holds it now (the dialog ends: done), else lists them anew. Its list is read
   again every half second while it is up (a program the user closes goes from it). */

static struct {
    struct gui_window *win;
    struct gui_widget *list, *note, *close;
    struct glos_sys_open o[24];
    int n, letter, eject;
    unsigned mates;                     /* the letters of the drive's device: a file open on any of them holds it */
    char sig[24 * 40];
    const char *who;
} bz;

/* (Close Program: an app's, and not this one's: its own file, a copy under way, is the user's to stop here) */
static int closable(int r) { return r >= 0 && r < bz.n && bz.o[r].app && bz.o[r].app != glos_app(); }

static void busy_fill(void)
{
    char sig[sizeof bz.sig];
    size_t m = 0;
    int n = glos_sys_open_files(bz.o, (int)(sizeof bz.o / sizeof bz.o[0])), i, k = 0;
    for (i = 0; i < n; i++) {                   /* (only those on the drive's device) */
        unsigned l = bz.o[i].drive >= 'a' && bz.o[i].drive <= 'z' ? bz.o[i].drive - 32 : bz.o[i].drive;
        if (l >= 'A' && l <= 'Z' && (bz.mates >> (l - 'A') & 1))
            bz.o[k++] = bz.o[i];
    }
    bz.n = k;
    for (i = 0; i < bz.n && m + 40 < sizeof sig; i++)
        m += (size_t)snprintf(sig + m, sizeof sig - m, "%u:%u:%.20s;", bz.o[i].app, bz.o[i].machine, bz.o[i].path);
    sig[m] = 0;
    if (!strcmp(sig, bz.sig) && gui_list_count(bz.list) == bz.n)
        return;
    snprintf(bz.sig, sizeof bz.sig, "%s", sig);
    gui_list_clear(bz.list);
    for (i = 0; i < bz.n; i++) {
        char who[48], path[132];
        const char *cells[3];
        bz.o[i].path[sizeof bz.o[i].path - 1] = 0;
        drv_holder(&bz.o[i], who, sizeof who);
        snprintf(path, sizeof path, "%s", bz.o[i].path);
        cells[0] = who, cells[1] = path;
        cells[2] = bz.o[i].mode == (GLOS_OPEN_READ | GLOS_OPEN_WRITE) ? GUI_T("reading and writing")
                 : bz.o[i].mode & GLOS_OPEN_WRITE ? GUI_T("writing") : GUI_T("reading");
        gui_list_add(bz.list, cells, gui_icon(bz.o[i].app ? "file-program" : "app-terminal", 0), (void *)(size_t)i);
    }
    if (bz.n)
        gui_list_set(bz.list, 0);
    gui_set_text(bz.note, bz.n ? GUI_T("Close them, then try again.")
                               : GUI_T("Nothing holds a file open on it now: Try Again puts it away."));
    gui_enable(bz.close, closable(gui_list_get(bz.list)));
    printf("%s drive held %c: %d\n", bz.who ? bz.who : "APP", (char)bz.letter, bz.n);
    fflush(stdout);
}

static void busy_tick(void *arg)
{
    (void)arg;
    if (bz.win)
        busy_fill();
}

static void busy_list_on(struct gui_widget *w, int what)
{
    int r = gui_list_get(w);
    if (what == GUI_ON_SELECT)
        gui_enable(bz.close, closable(r));
}

static void busy_button(struct gui_widget *b, int what)
{
    (void)what;
    if (b->id == 1) {                           /* Close Program: the chosen one's app asked to end (it saves what
                                                   it must, as when GLOS shuts down) */
        int r = gui_list_get(bz.list);
        char who[48];
        if (!closable(r))
            return;
        drv_holder(&bz.o[r], who, sizeof who);
        if (glos_sys_kill(GLOS_KILL_ASK, bz.o[r].app) == 0)
            printf("%s drive asked %s to close\n", bz.who ? bz.who : "APP", who);
        else
            gui_message(bz.win, GUI_T("Close Program"), GUI_T("GLOS couldn't ask it to close: close it yourself."),
                        GUI_MB_OK);
        fflush(stdout);
        busy_fill();
    } else if (b->id == 2) {                    /* Try Again */
        int r = glos_fs_drive(bz.eject ? GLOS_DRIVE_EJECT : GLOS_DRIVE_UNMOUNT, (unsigned)bz.letter, 0, NULL);
        if (r == 0)
            gui_end_modal(bz.win, 1);
        else if (r == GLOS_E_BUSY)
            busy_fill();
        else
            gui_end_modal(bz.win, 100 + r);
    } else {
        gui_end_modal(bz.win, 0);
    }
}

/* The dialog, the drive busy (the first refusal had): 0 done in the end, 1 not (Cancel), 100 + GLOS_E_ another
   refusal. */
static int busy_dialog(struct gui_window *owner, const struct glos_sys_drive *d, int eject, const char *who)
{
    static const char *const heads[3] = { GUI_N("Program"), GUI_N("File"), GUI_N("Open for") };
    static const int widths[3] = { 110, 210, 150 };
    struct gui_widget *box, *row;
    char name[48], line[160];
    struct drv_list l;
    int r, i;
    memset(&bz, 0, sizeof bz);
    bz.letter = (int)d->letter, bz.eject = eject, bz.who = who;
    bz.mates = 1u << (d->letter - 'A');
    memset(&l, 0, sizeof l);
    drv_read(&l);
    for (i = 0; d->slot && i < l.n; i++)        /* (the device's other volumes: one disk, put away whole) */
        if (l.d[i].slot == d->slot && l.d[i].letter >= 'A' && l.d[i].letter <= 'Z')
            bz.mates |= 1u << (l.d[i].letter - 'A');
    drv_name(d, name, sizeof name);
    bz.win = gui_window(GUI_T("The Drive Is in Use"), 460, 240, GUI_W_DIALOG);
    bz.win->owner = owner;
    box = gui_vbox(bz.win->root, 6, 8);
    gui_grow(box, 1);
    snprintf(line, sizeof line, eject ? GUI_T("%s can't be ejected while these programs have files open on it.")
                                      : GUI_T("%s can't be unmounted while these programs have files open on it."),
             name);
    gui_label(box, line);
    bz.list = gui_list(box, 3, heads, widths);
    gui_size(bz.list, 470, 5 * 16 + 4);
    gui_grow(bz.list, 1);
    gui_on(bz.list, busy_list_on, 0);
    bz.note = gui_label(box, "");
    row = gui_hbox(box, 6, 0);
    bz.close = gui_button(row, GUI_T("&Close Program"), busy_button, 1);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("&Try Again"), busy_button, 2)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), busy_button, 3)->flags |= GUI_CANCEL;
    bz.sig[0] = 1;
    busy_fill();
    gui_focus(bz.list);
    gui_idle(busy_tick, NULL, 500);
    r = gui_modal(bz.win);                      /* (which closes it) */
    gui_idle(busy_tick, NULL, 0);
    bz.win = NULL;
    return r == 1 ? 0 : r >= 100 ? r : 1;
}

int drv_dialog_up(void) { return bz.win != NULL; }

/* A refusal other than a busy drive's, in words. */
static void refused(struct gui_window *owner, const char *title, const char *name, int r)
{
    char t[200];
    snprintf(t, sizeof t, r == GLOS_E_REFUSED ? GUI_T("GLOS can't put %s away: it isn't a removable drive of GLOS's DOS.")
             : r == GLOS_E_ARGUMENT ? GUI_T("%s isn't there any more.")
             : r == GLOS_E_FUNCTION || r < 0 ? GUI_T("This GLOS can't put drives away (%s).")
             : GUI_T("GLOS refused it (%s)."), name);
    gui_message(owner, title, t, GUI_MB_OK);
}

int drv_put_away(struct gui_window *owner, int letter, int eject, const char *who)
{
    const char *title = eject ? GUI_T("Eject") : GUI_T("Unmount");
    struct glos_sys_drive one;
    struct drv_list l;
    const struct glos_sys_drive *d;
    char name[48];
    int r;
    memset(&l, 0, sizeof l);
    drv_read(&l);
    if (letter >= 'a' && letter <= 'z')
        letter -= 32;
    if ((d = drv_at(&l, letter)) != NULL) {
        one = *d;
    } else {                                    /* (not listed: asked all the same, GLOS says why not) */
        memset(&one, 0, sizeof one);
        one.letter = (unsigned)letter, one.kind = GLOS_DRIVE_HARD;
    }
    drv_name(&one, name, sizeof name);
    r = glos_fs_drive(eject ? GLOS_DRIVE_EJECT : GLOS_DRIVE_UNMOUNT, (unsigned)letter, 0, NULL);
    if (r == GLOS_E_BUSY) {
        say(who, "busy", letter);
        r = busy_dialog(owner, &one, eject, who);
        if (r == 1) {
            say(who, "kept", letter);
            return -1;
        }
        if (r >= 100)
            r -= 100;
    }
    if (r == 0) {
        say(who, eject ? "ejected" : "unmounted", letter);
        return 0;
    }
    say(who, "refused", letter);
    refused(owner, title, name, r);
    return -1;
}

int drv_mount(struct gui_window *owner, unsigned slot, unsigned *letters, const char *who)
{
    unsigned got = 0;
    int r = glos_fs_drive(GLOS_DRIVE_MOUNT, 0, slot, &got);
    char t[160];
    if (letters)
        *letters = got;
    if (r == 0) {
        int l;
        for (l = 0; l < 26 && !(got >> l & 1); l++)
            ;
        printf("%s drive mounted %u as %c:\n", who ? who : "APP", slot, l < 26 ? 'A' + l : '?');
        fflush(stdout);
        return 0;
    }
    printf("%s drive mount %u refused\n", who ? who : "APP", slot);
    fflush(stdout);
    snprintf(t, sizeof t, r == GLOS_E_ARGUMENT ? GUI_T("That disk isn't there any more, or it is mounted already.")
             : r == GLOS_E_REFUSED ? GUI_T("GLOS found no FAT volume on that disk to mount.")
             : GUI_T("This GLOS can't mount drives."));
    gui_message(owner, GUI_T("Mount"), t, GUI_MB_OK);
    return -1;
}
