/* USB's controllers and devices as SYS STAT's USB_LIST gives them (API 2.36; 2.37's maker and name): the Devices pages
 * of the Control Panel (apps/control/devices.c) and the Task Manager (apps/monitor/mondev.c) draw the same tree from
 * them, controllers, then hubs and devices by `parent` and `port`, and say the same of each.
 *
 * A device's name: USBIDS.DAT's (the list of USB IDs beside the program: apps/shared/pciids.c reads it), else its own
 * words for itself (2.37's maker and name, its string descriptors), else what GLOS made of it and its numbers.
 *
 * On a GLOS before 2.36 USB_LIST isn't there (usbt_read: -1, `known` 0): the pages keep their older ways. */
#ifndef APPS_USBTREE_H
#define APPS_USBTREE_H
#include <stddef.h>

#include <glos/glos.h>
#include "pciids.h"

#define USBT_MAX 24                     /* (GLOS's most: 8 controllers and 16 devices, every record in one answer) */
#define USBT_NAMES 32                   /* USBIDS.DAT's names kept, for the devices seen since the page began */

struct usbt {
    int known;                          /* 1: this GLOS has USB_LIST (2.36) */
    int n;
    struct glos_sys_usb r[USBT_MAX];    /* as GLOS gave them: the controllers first */
    char label[USBT_MAX][96];           /* each device's name (a controller's ""): its page names it by PCI */
    int own[USBT_MAX];                  /* 1: the name is the device's own words (USBIDS.DAT doesn't know it) */
    struct pci_name names[USBT_NAMES];
    int nnames;
    int looked, found;                  /* the last look in USBIDS.DAT: how many it was asked, how many it knew
                                           (-1 found: no such file); looked 0 when the read wanted none */
};

/* USB_LIST read again, the names of devices not seen before looked up in USBIDS.DAT: how many records, or -1 when
   this GLOS doesn't answer USB_LIST (known 0). */
int usbt_read(struct usbt *t);
int usbt_find(const struct usbt *t, const char *id);   /* the record with that id, or -1 */
int usbt_iface(const struct glos_sys_usb *u);   /* a device's other interface (an entry of its own, "usb0:1.7:1"): its
                                                   number; -1 a device */
/* The records whose parent is `parent` (a controller's id or a hub's), in their ports' order, and a device's other
   interfaces (entries of their own: "usb0:1.7:1") under it, as `parent`: how many (at most room) into out. */
int usbt_children(const struct usbt *t, const char *parent, int *out, int room);

const char *usbt_hc_word(unsigned hc);          /* "UHCI", "OHCI", "EHCI"; "USB" another */
const char *usbt_speed_word(unsigned speed);    /* "low", "full", "high"; "" another */
/* Where device i is: "port 3 of NEC HighSpeed Hub (usb0:1), full speed"; on a root port "port 2 of the controller
   00:02.2, low speed"; another interface of a device "interface 1 of Logitech Unifying Receiver (usb0:1.7), full
   speed" (its name "Interface 1"). */
void usbt_where(const struct usbt *t, int i, char *out, size_t room);
/* What it is by its class: "keyboard (class 03/01/01)"; with the device's class 0 (or EFh, a device of several
   kinds), its first interface's: "keyboard (its interface's class 03/01/01)". */
void usbt_class(const struct glos_sys_usb *u, char *out, size_t room);
/* Who serves it, in a word or two ("GLOS's hid-keyboard", "no driver"), and in a sentence ("Working: GLOS's USB
   keyboard driver (hid-keyboard) has it.", "No driver: GLOS has none for it, so nothing uses it."). */
void usbt_who(const struct glos_sys_usb *u, char *out, size_t room);
void usbt_what(const struct glos_sys_usb *u, char *out, size_t room);
/* Its interrupt pipe's counts, its drive and its COM port, as far as it has them: "340 reports, 0 errors; its drive
   E:"; "" none. */
void usbt_counts(const struct glos_sys_usb *u, char *out, size_t room);
/* Its numbers: "ID 045e:028e, release 1.14"; and, where it has them and its name isn't them, its own words: "it calls
   itself "Logitech", "USB Keyboard"" (else ""). */
void usbt_ids(const struct glos_sys_usb *u, char *out, size_t room);
void usbt_own(const struct usbt *t, int i, char *out, size_t room);

#endif
