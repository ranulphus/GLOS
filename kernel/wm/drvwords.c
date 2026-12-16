/* The desktop's words for removable drives (drvwords.h; U7). */
#include <string.h>

#include "drvwords.h"
#include "kprintf.h"

int drvw_tray(const struct glos_sys_drive *d)
{
    return d->letter >= 'A' && d->letter <= 'Z' && d->slot && (d->flags & GLOS_DRVS_REMOVABLE)
        && (d->flags & GLOS_DRVS_MOUNTED);
}

const char *drvw_kind(const struct glos_sys_drive *d)
{
    switch (d->kind) {
    case GLOS_DRIVE_FLOPPY: return "Floppy drive";
    case GLOS_DRIVE_CD: return "CD drive";
    case GLOS_DRIVE_NET: return "Network drive";
    case GLOS_DRIVE_RAM: return "RAM disk";
    }
    return d->bus == GLOS_BUS_USB ? "USB stick" : d->slot ? "Removable disk" : "Hard disk";
}

void drvw_item(const struct glos_sys_drive *d, char *out, u32 room)
{
    ksnprintf(out, room, "%s %s (%c:)", d->flags & GLOS_DRVS_EJECTABLE ? "Eject" : "Unmount", drvw_kind(d),
              (char)d->letter);
}

void drvw_tip(const struct glos_sys_drive *list, u32 n, char *out, u32 room)
{
    u32 i, k = 0, at;
    const struct glos_sys_drive *one = 0;
    for (i = 0; i < n; i++)
        if (drvw_tray(&list[i]))
            k++, one = one ? one : &list[i];
    if (k == 1) {
        ksnprintf(out, room, "Safely remove %s (%c:)", drvw_kind(one), (char)one->letter);
        return;
    }
    at = (u32)ksnprintf(out, room, "Safely remove a drive:");
    for (i = 0; i < n && at + 4 < room; i++)
        if (drvw_tray(&list[i]))
            at += (u32)ksnprintf(out + at, room - at, " %c:", (char)list[i].letter);
}

/* The drive an event is of, as it was known: by its letter, else its slot. */
static const struct glos_sys_drive *known_of(const struct glos_ev_drive *e, const struct glos_sys_drive *known, u32 n)
{
    u32 i;
    for (i = 0; e->letter && i < n; i++)
        if (known[i].letter == e->letter)
            return &known[i];
    for (i = 0; e->slot && i < n; i++)
        if (known[i].slot == e->slot)
            return &known[i];
    return 0;
}

int drvw_notice(const struct glos_ev_drive *e, const struct glos_sys_drive *known, u32 n, char *title, u32 troom,
                char *text, u32 room)
{
    const struct glos_sys_drive *d = known_of(e, known, n);
    const char *kind = d ? drvw_kind(d) : e->slot ? "USB stick" : "Drive";
    char l = e->letter >= 'A' && e->letter <= 'Z' ? (char)e->letter : 0;
    switch (e->what) {
    case GLOS_DRV_CAME:
        if (!l)
            return 0;
        ksnprintf(title, troom, "%s", kind);
        ksnprintf(text, room, "%s (%c:) is ready.", kind, l);
        return 1;
    case GLOS_DRV_SAFE:
        ksnprintf(title, troom, "Safe to remove");
        if (l)
            ksnprintf(text, room, "%s (%c:) can be removed.", kind, l);
        else
            ksnprintf(text, room, "The %s can be removed.", d && d->bus == GLOS_BUS_USB ? "USB stick" : "disk");
        return 1;
    case GLOS_DRV_UNCLEAN:
        if (!l)
            return 0;
        ksnprintf(title, troom, "Check %c:", l);
        ksnprintf(text, room, "%c: wasn't put away last time: CHKDSK /F checks it.", l);
        return 1;
    case GLOS_DRV_PULLED:
        if (!l)
            return 0;                           /* (an unmounted disk taken out: nothing was there to lose) */
        if (e->lost) {
            ksnprintf(title, troom, "%c: removed too soon", l);
            ksnprintf(text, room, "%c: was removed while it was being written: some changes were lost.", l);
        } else {
            ksnprintf(title, troom, "%s", kind);
            ksnprintf(text, room, "%s (%c:) was removed.", kind, l);
        }
        return 1;
    }
    return 0;                                   /* (WENT: SAFE said it; an unknown kind of news: nothing) */
}

void drvw_busy(int letter, u32 letters, const struct glos_sys_open *open, u32 n, const char *msg, char *title,
               u32 troom, char *text, u32 room)
{
    const struct glos_sys_open *first = 0;
    u32 i, k = 0, at;
    ksnprintf(title, troom, "%c: can't be removed", (char)letter);
    for (i = 0; i < n; i++)
        if (open[i].drive >= 'A' && open[i].drive <= 'Z' && (letters >> (open[i].drive - 'A') & 1))
            k++, first = first ? first : &open[i];
    if (first) {
        char who[20], path[64];
        u32 m = (u32)strlen(first->path);
        ksnprintf(who, sizeof who, "%s", "A program");     /* (ksnprintf has no "%.15s": the holder's 15 bytes) */
        for (i = 0; first->holder[0] && i < 15 && first->holder[i]; i++)
            who[i] = first->holder[i];
        if (first->holder[0])
            who[i] = 0;
        if (m < sizeof path)                    /* (a long path: its end, where the file's name is) */
            ksnprintf(path, sizeof path, "%s", first->path);
        else
            ksnprintf(path, sizeof path, "...%s", first->path + m - (sizeof path - 4));
        if (k == 1)
            ksnprintf(text, room, "%s has %s open: close it, then try again.", who, path);
        else
            ksnprintf(text, room, "%s has %s open, and %u more files are: close them, then try again.", who, path,
                      k - 1);
        return;
    }
    if (!msg || !msg[0]) {
        ksnprintf(text, room, "A program has a file open there: close it, then try again.");
        return;
    }
    at = (u32)ksnprintf(text, room, "%s", msg);         /* (GLOS's own words, as the shell's EJECT says them) */
    if (at >= room)
        at = room - 1;
    while (at && (text[at - 1] == '\n' || text[at - 1] == ' '))
        text[--at] = 0;
}
