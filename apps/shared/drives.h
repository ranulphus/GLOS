/* Removable drives for the apps (U7, API 2.35; docs/v1/usb-plan.md): SYS STAT's DRIVES read, the words for a drive,
 * and a drive put away (FS DRIVE's EJECT or UNMOUNT) or brought back (MOUNT) with what the user is told. A drive
 * that is busy (GLOS_E_BUSY) gets a dialog of who holds which file (OPEN_FILES): an app among them can be asked to
 * close, and the eject tried again. Files, Disk Tools, the Control Panel's Devices page and the Task Manager's.
 *
 * On a GLOS without 2.35 DRIVES isn't there (drv_read's `known` stays 0): none of this is offered. */
#ifndef APPS_DRIVES_H
#define APPS_DRIVES_H
#include <stddef.h>

#include <glos/glos.h>
#include <glos/gui.h>

#define DRV_MAX 32
struct drv_list {
    struct glos_sys_drive d[DRV_MAX];
    int n;
    int known;                          /* 1: this GLOS has DRIVES (2.35) */
};

/* The drives read again: 1 if they are not as they were at the last read (the first read: 1 if there are any). */
int drv_read(struct drv_list *l);
const struct glos_sys_drive *drv_at(const struct drv_list *l, int letter);     /* the drive at 'E' (or 'e'), or NULL */

int drv_can_put_away(const struct glos_sys_drive *d);  /* a removable drive, mounted, that EJECT or UNMOUNT takes: a
                                                           disk that comes and goes (a USB stick), or a CD drive */
int drv_ejectable(const struct glos_sys_drive *d);     /* EJECT tells the device too (the words: Eject, not Unmount) */
const char *drv_kind(const struct glos_sys_drive *d);  /* "USB stick", "CD drive", "Floppy drive", "Hard disk" ... */
void drv_name(const struct glos_sys_drive *d, char *out, size_t room);     /* "USB stick (E:)"; unmounted: "USB
                                                           stick (not mounted)" */
void drv_kb(unsigned kb, char *out, size_t room);      /* "7.4 GB", "960 MB"; FFFFFFFFh: "" (not known) */
void drv_about(const struct glos_sys_drive *d, char *out, size_t room);    /* "TRAVEL; 5.7 GB free of 7.4 GB; files
                                                           open: 1" and the like */

/* EJECT (eject 1) or UNMOUNT of letter, asked in owner's window: 0 done; else not, and the user was told why (the
   busy drive's dialog first, which may end in its being done after all: 0). "WHO drive ..." lines on stdout (WHO:
   the app's own word, "FILES"). */
int drv_put_away(struct gui_window *owner, int letter, int eject, const char *who);
/* MOUNT of the disk in slot: 0 and *letters (bit 0 A:), or not, the user told why. */
int drv_mount(struct gui_window *owner, unsigned slot, unsigned *letters, const char *who);
int drv_dialog_up(void);                /* the busy drive's dialog is up (what a drive's going would close waits) */

/* Who holds a file open, in words: the app's program ("NOTEPAD.EXE"), a DOS program's in its machine ("WP.EXE, in
   machine 3"), or GLOS's own ("SFTP"). */
void drv_holder(const struct glos_sys_open *o, char *out, size_t room);

#endif
