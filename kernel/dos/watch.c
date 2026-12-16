/* Watches of directories (GLOS_FN_WATCH; docs/milestones-m9.md step C): an
 * app is told when a file in a directory it watches is made, removed,
 * renamed or written, by anyone: a program in the system VM, an app, the
 * agent, SFTP.
 *
 * Every DOS call passes the V86 monitor or the DPMI host's reflection of it
 * (agent_vm_int21 sees both), so the calls that change a directory are
 * seen there before DOS makes them: 39h, 3Ah, 3Ch, 41h, 43h (setting), 56h,
 * 5Bh, 6Ch when it may create or truncate, and 3Eh of a handle written to (40h
 * with bytes, to a file, not a device). Their paths are as the
 * program gave them: one with a drive and a full path marks the watches of
 * its directory; any other (relative, or a handle's) marks every watch,
 * which costs the watcher a look at a directory that may not have changed.
 * A watch marked is told once, at most eight times a second. */
#include <string.h>

#include "kapi.h"
#include "agent.h"
#include "app.h"
#include "io.h"
#include "kprintf.h"
#include "timer.h"
#include "vm.h"
#include "watch.h"

#define WATCHES 32

static struct {
    void *app;                                  /* 0: free */
    u32 id;
    char dir[68];                               /* upper case, "C:\GAMES" (a root: "C:\") */
    char file[13];                              /* "": everything in dir; or the one file there that is watched */
    u8 due;
} w[WATCHES];
static u32 next_id = 1, last_told;
static u32 written;                             /* handles below 32 written to, of files: their close is a change */
static u8 any_due;

static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c == '/' ? '\\' : c; }

/* A path into dir form: upper case, backslashes, no trailing one but a root's. */
static void norm(const char *in, char *out, u32 room)
{
    u32 n = 0;
    while (*in && n < room - 1)
        out[n++] = up(*in++);
    while (n > 3 && out[n - 1] == '\\')
        n--;
    out[n] = 0;
}

int watch_add(void *app, const char *dir, u32 *id) { return watch_add_file(app, dir, "", id); }

/* ... or of one file in it (API 2.0's WATCH: "" every file). */
int watch_add_file(void *app, const char *dir, const char *file, u32 *id)
{
    u32 i, f;
    char d[68], n[13];
    norm(dir, d, sizeof d);
    norm(file, n, sizeof n);
    if (d[0] < 'A' || d[0] > 'Z' || d[1] != ':' || d[2] != '\\')
        return GLOS_E_ARGUMENT;
    f = irq_save();
    for (i = 0; i < WATCHES; i++)
        if (!w[i].app) {
            w[i].app = app;
            w[i].id = next_id++;
            memcpy(w[i].dir, d, sizeof d);
            memcpy(w[i].file, n, sizeof n);
            w[i].due = 0;
            *id = w[i].id;
            irq_restore(f);
            return 0;
        }
    irq_restore(f);
    return GLOS_E_MEMORY;
}

/* (2.35, U7) A watch of the removable drives coming and going (WATCH's "*:"): told by watch_drive_event, never by
   the folders' marks. */
int watch_add_drives(void *app, u32 *id)
{
    u32 i, f = irq_save();
    for (i = 0; i < WATCHES; i++)
        if (!w[i].app) {
            w[i].app = app;
            w[i].id = next_id++;
            memset(w[i].dir, 0, sizeof w[i].dir);
            w[i].dir[0] = '*', w[i].dir[1] = ':';
            w[i].file[0] = 0;
            w[i].due = 0;
            *id = w[i].id;
            irq_restore(f);
            return 0;
        }
    irq_restore(f);
    return GLOS_E_MEMORY;
}

/* (2.35, U7) The desktop's notices ("safe to remove", "not put away cleanly"): told of every drive event before the
   watches (kernel/wm's desk_drive_event, which only queues). 0: no desktop. */
void (*watch_drive_notice)(const struct glos_ev_drive *e);

/* (2.35, U7) A removable drive came, went or was put away (kernel/vm/vdos.c): the desktop told, then every "*:"
   watch at once. */
void watch_drive_event(unsigned what, unsigned letter, unsigned slot, unsigned lost, unsigned letters)
{
    struct { void *app; u32 id; } to[WATCHES];
    u32 i, n = 0, f;
    if (watch_drive_notice) {
        struct glos_ev_drive d;
        memset(&d, 0, sizeof d);
        d.ev.size = sizeof d, d.ev.kind = GLOS_EV_DRIVE;
        d.what = what, d.letter = letter, d.slot = slot, d.lost = lost, d.letters = letters;
        watch_drive_notice(&d);
    }
    f = irq_save();
    for (i = 0; i < WATCHES; i++)
        if (w[i].app && w[i].dir[0] == '*') {
            to[n].app = w[i].app;
            to[n++].id = w[i].id;
        }
    irq_restore(f);
    for (i = 0; i < n; i++) {
        struct kevent e;
        memset(&e, 0, sizeof e);
        e.type = KEV_DRIVE;
        e.key = to[i].id;
        e.ch = what, e.x = (int)letter, e.y = (int)slot, e.down = lost, e.mods = letters;
        app_event(to[i].app, &e);
    }
}

int watch_remove(void *app, u32 id)
{
    u32 i, f = irq_save();
    int r = GLOS_E_ARGUMENT;
    for (i = 0; i < WATCHES; i++)
        if (w[i].app == app && w[i].id == id) {
            w[i].app = 0;
            r = 0;
        }
    irq_restore(f);
    return r;
}

void watch_app_gone(void *app)
{
    u32 i, f = irq_save();
    for (i = 0; i < WATCHES; i++)
        if (w[i].app == app)
            w[i].app = 0;
    irq_restore(f);
}

/* A change at path (NULL: somewhere unknown). */
/* Every watch on a drive (0: on any). A change made through DOS's long-name calls: its path may name the folder
   another way than the watcher did. */
void watch_drive(char letter)
{
    u32 i, f = irq_save();
    letter = up(letter);
    for (i = 0; i < WATCHES; i++)
        if (w[i].app && w[i].dir[0] != '*' && (!letter || w[i].dir[0] == letter)) {
            w[i].due = 1;
            any_due = 1;
        }
    irq_restore(f);
}

void watch_path(const char *path)
{
    char p[80], name[80], *slash;
    u32 i, f;
    int all = !path;
    name[0] = 0;
    if (path) {
        norm(path, p, sizeof p);
        slash = 0;
        for (i = 0; p[i]; i++)
            if (p[i] == '\\')
                slash = &p[i];
        if (p[0] < 'A' || p[0] > 'Z' || p[1] != ':' || p[2] != '\\' || !slash) {
            all = 1;
        } else {
            strcpy(name, slash + 1);
            if (slash == &p[2])
                p[3] = 0;                       /* (in the root) */
            else
                *slash = 0;
        }
    }
    f = irq_save();
    for (i = 0; i < WATCHES; i++)
        if (w[i].app && w[i].dir[0] != '*' && (all || (!strcmp(w[i].dir, p) && (!w[i].file[0] || !strcmp(w[i].file, name))))) {
            w[i].due = 1;
            any_due = 1;
        }
    irq_restore(f);
}

/* (N6g.6b) A change GLOS's own DOS made (kernel/ndos: dos_changed), a machine's or the system VM's: its folder's
   watches, or its drive's where the path isn't a whole short one. Every DOS program in a machine (N6g.5), Games'
   folder watch heard nothing of a game installed in one (the native suite with apps_in_machines on: gameswatch). */
void watch_dos_change(unsigned drive, const char *path)
{
    char full[80];
    u32 n;

    if (drive >= 26)
        return;
    if (!path || (n = (u32)strlen(path)) + 3 > sizeof full || path[0] != '\\') {
        watch_drive((char)('A' + drive));
        return;
    }
    full[0] = (char)('A' + drive), full[1] = ':';
    memcpy(full + 2, path, n + 1);
    watch_path(full);
}

/* Whether path (as a DOS call has it) is a whole one, "X:\..." with every part a short name (8.3, no wildcard):
   then it names its folder as the watches' (TRUENAME's) do, long-name call or not. */
static int short_whole(u32 lin)
{
    u32 i, part = 0, ext = 0, dot = 0;
    char c;

    if (!vm_rd8(lin) || vm_rd8(lin + 1) != ':' || (vm_rd8(lin + 2) != '\\' && vm_rd8(lin + 2) != '/'))
        return 0;
    for (i = 3; i < 79 && (c = (char)vm_rd8(lin + i)) != 0; i++) {
        if (c == '\\' || c == '/') {
            if (!part)
                return 0;
            part = ext = dot = 0;
        } else if (c == '.') {
            if (dot++ || !part)
                return 0;               /* (two dots, or a part that begins with one: not a short name) */
        } else if (c == ' ' || c == '*' || c == '?' || c == '+' || c == ',' || c == ';' || c == '=' || c == '['
                   || c == ']' || (unsigned char)c < 0x20) {
            return 0;
        } else if (dot ? ++ext > 3 : ++part > 8) {
            return 0;
        }
    }
    return i < 79 && part;
}

/* A DOS call about to be made (the VM thread's, trap context): a path at DS:DX (or DS:SI for 6Ch). */
void watch_int21(u16 ax, u16 bx, u16 cx, u16 dx, u32 dx_lin, u32 si_lin)
{
    u32 ah = ax >> 8, i, lin = dx_lin;
    char p[80];
    int info;
    switch (ah) {
    case 0x40:                                  /* a write to a file (not a device: an app's stdout is no change, */
        if (cx && bx < 32 && ((info = agent_vm_handle_info(bx)) < 0 || !(info & 0x80)))  /* or its watcher */
            written |= 1u << bx;                /* would be told of its own printf, and print, and be told...) */
        return;
    case 0x3E:
        if (bx < 32 && (written >> bx & 1)) {
            written &= ~(1u << bx);
            watch_path(NULL);
        }
        return;
    case 0x43:
        if ((ax & 0xFF) != 1)
            return;
        break;
    case 0x6C:                                  /* (DJGPP opens every file so: a change only if it may create the
                                                   file (DL's high nibble 1) or truncate it (low nibble 2)) */
        if ((dx & 0x0F) != 2 && (dx & 0xF0) != 0x10)
            return;
        lin = si_lin;
        break;
    case 0x56:                                  /* (a rename may move it to another directory: all of them) */
        watch_path(NULL);
        return;
    case 0x39: case 0x3A: case 0x3C: case 0x41: case 0x5B:
        break;
    case 0x71: {                                /* DOS's long-name calls: the same changes, by their AL. The path
                                                   may be a long one, the watcher's a short one (or the other way
                                                   about): every watch on its drive is marked */
        u32 al = ax & 0xFF;
        char d = 0;
        if (al == 0x6C) {
            if ((dx & 0x0F) != 2 && (dx & 0xF0) != 0x10)
                return;
            lin = si_lin;
        } else if (al == 0x43) {
            if ((bx & 0xFF) != 1)
                return;
        } else if (al != 0x39 && al != 0x3A && al != 0x41 && al != 0x56) {
            return;
        }
        /* (a whole path of short names, as a DJGPP program gives on a native GLOS, whose own DOS has long names:
           the watches its folder's and file's alone, as for the short-name calls. A pattern (7141h, SI 1) or a
           rename: every watch on the drive, as before.) */
        if (al != 0x56 && short_whole(lin)) {   /* (a pattern has a wildcard: not one) */
            u32 k;

            for (k = 0; k < WATCHES && !w[k].app; k++)
                ;
            if (k == WATCHES)
                return;
            for (i = 0; i < sizeof p - 1; i++) {
                p[i] = (char)vm_rd8(lin + i);
                if (!p[i])
                    break;
            }
            p[i] = 0;
            watch_path(p);
            return;
        }
        if (al != 0x56 && vm_rd8(lin) && vm_rd8(lin + 1) == ':')
            d = (char)vm_rd8(lin);
        watch_drive(d);
        return;
    }
    default:
        return;
    }
    {
        u32 k;
        for (k = 0; k < WATCHES && !w[k].app; k++)
            ;
        if (k == WATCHES)
            return;                             /* (nobody watches: the path isn't even read) */
    }
    for (i = 0; i < sizeof p - 1; i++) {
        p[i] = (char)vm_rd8(lin + i);
        if (!p[i])
            break;
    }
    p[i] = 0;
    watch_path(p);
}

/* Every tick (interrupts off): watches marked told, eight times a second at most. */
void watch_tick(u32 now)
{
    u32 i;
    if (!any_due || now - last_told < 128)
        return;
    last_told = now;
    any_due = 0;
    for (i = 0; i < WATCHES; i++)
        if (w[i].app && w[i].due) {
            struct kevent e;
            w[i].due = 0;
            memset(&e, 0, sizeof e);
            e.type = KEV_FILES;
            e.key = w[i].id;
            app_event(w[i].app, &e);
        }
}
