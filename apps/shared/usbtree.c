/* USB's controllers and devices from SYS STAT's USB_LIST (usbtree.h): read, named and put in words, for the Devices
 * pages of the Control Panel and the Task Manager. A device's strings are its own (2.37: what it says of itself):
 * taken as text, cut to their arrays, never trusted to end. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>
#include "devname.h"
#include "usbtree.h"

/* A device's other interface (a receiver's mouse beside its keyboard) is an entry of its own, its id its device's
   and ":its number" ("usb0:1.7:1"), at the device's port: its number, or -1 for a device. */
static int iface_of(const char *id)
{
    const char *c = strchr(id, ':');
    return c && (c = strchr(c + 1, ':')) != NULL ? atoi(c + 1) : -1;
}

int usbt_iface(const struct glos_sys_usb *u)
{
    return iface_of(u->id);
}

/* Where a record hangs in the tree: an interface under its device (its id without ":its number"), the rest by their
   parents. */
static void tree_parent(const struct glos_sys_usb *u, char *out, size_t room)
{
    const char *c = strrchr(u->id, ':');
    if (iface_of(u->id) >= 0 && c && (size_t)(c - u->id) < room)
        memcpy(out, u->id, (size_t)(c - u->id)), out[c - u->id] = 0;
    else
        snprintf(out, room, "%s", u->parent);
}

static const struct pci_name *name_of(const struct usbt *t, unsigned vendor, unsigned product)
{
    int i;
    for (i = 0; i < t->nnames; i++)
        if (t->names[i].vendor == vendor && t->names[i].device == product)
            return &t->names[i];
    return NULL;
}

/* USBIDS.DAT's names for the devices not looked up yet, in one pass through the list (all the names kept are filled
   again by it). */
static void find_names(struct usbt *t)
{
    int i, more = 0;
    t->looked = 0;
    for (i = 0; i < t->n; i++) {
        const struct glos_sys_usb *u = &t->r[i];
        if (u->kind != GLOS_USBR_DEVICE || !u->vendor || name_of(t, u->vendor, u->product) || t->nnames == USBT_NAMES)
            continue;
        t->names[t->nnames].vendor = (unsigned short)u->vendor, t->names[t->nnames].device = (unsigned short)u->product;
        t->nnames++, more = 1;
    }
    if (!more)
        return;
    t->looked = t->nnames;
    t->found = pciids_lookup_file(gui_open_beside("USBIDS.DAT"), t->names, t->nnames);
}

/* A device's name: USBIDS.DAT's (its vendor's short name before it), else its own (its maker's words before its
   name unless the name begins with them), else what GLOS made of it with the vendor's name or numbers. */
static void label_of(struct usbt *t, int i)
{
    const struct glos_sys_usb *u = &t->r[i];
    const struct pci_name *n = name_of(t, u->vendor, u->product);
    size_t m = strlen(u->maker);
    t->own[i] = 0;
    if (u->kind != GLOS_USBR_DEVICE) {
        t->label[i][0] = 0;
    } else if (iface_of(u->id) >= 0) {          /* (its device's other interface: by its number) */
        snprintf(t->label[i], sizeof t->label[i], GUI_T("Interface %d"), iface_of(u->id));
        t->own[i] = 1;                          /* (its words are its device's) */
    } else if (n && n->device_name[0]) {
        pciids_label(n, devname_usb(u->is), u->vendor, u->product, t->label[i], sizeof t->label[i]);
    } else if (u->name[0]) {
        if (m && strncmp(u->name, u->maker, m))
            snprintf(t->label[i], sizeof t->label[i], "%s %s", u->maker, u->name);
        else
            snprintf(t->label[i], sizeof t->label[i], "%s", u->name);
        t->own[i] = 1;
    } else {
        pciids_label(n, devname_usb(u->is), u->vendor, u->product, t->label[i], sizeof t->label[i]);
    }
}

int usbt_read(struct usbt *t)
{
    int n = glos_sys_records(GLOS_STAT_USB_LIST, t->r, sizeof t->r[0], USBT_MAX), i;
    if (n < 0) {                                /* (a GLOS before 2.36: no such kind) */
        t->known = 0, t->n = 0, t->looked = 0;
        return -1;
    }
    t->known = 1, t->n = n;
    for (i = 0; i < n; i++) {                   /* (strings end inside their arrays: made sure of) */
        struct glos_sys_usb *u = &t->r[i];
        u->id[sizeof u->id - 1] = u->parent[sizeof u->parent - 1] = u->is[sizeof u->is - 1] = 0;
        u->drive[sizeof u->drive - 1] = u->maker[sizeof u->maker - 1] = u->name[sizeof u->name - 1] = 0;
    }
    find_names(t);
    for (i = 0; i < n; i++)
        label_of(t, i);
    return n;
}

int usbt_find(const struct usbt *t, const char *id)
{
    int i;
    for (i = 0; id && id[0] && i < t->n; i++)
        if (!strcmp(t->r[i].id, id))
            return i;
    return -1;
}

int usbt_children(const struct usbt *t, const char *parent, int *out, int room)
{
    int i, k, n = 0;
    char up[16];
    for (i = 0; i < t->n && n < room; i++) {
        if (t->r[i].kind != GLOS_USBR_DEVICE)
            continue;
        tree_parent(&t->r[i], up, sizeof up);
        if (strcmp(up, parent))
            continue;
        for (k = n; k > 0 && (t->r[out[k - 1]].port > t->r[i].port || (t->r[out[k - 1]].port == t->r[i].port
                                                                     && iface_of(t->r[out[k - 1]].id) > iface_of(t->r[i].id))); k--)
            out[k] = out[k - 1];                /* (in their ports' order; a device's interfaces in theirs) */
        out[k] = i;
        n++;
    }
    return n;
}

const char *usbt_hc_word(unsigned hc)
{
    return hc == GLOS_USBHC_UHCI ? "UHCI" : hc == GLOS_USBHC_OHCI ? "OHCI" : hc == GLOS_USBHC_EHCI ? "EHCI" : "USB";
}

const char *usbt_speed_word(unsigned speed)
{
    return speed == GLOS_USBSPEED_LOW ? GUI_T("low") : speed == GLOS_USBSPEED_FULL ? GUI_T("full")
         : speed == GLOS_USBSPEED_HIGH ? GUI_T("high") : "";
}

void usbt_where(const struct usbt *t, int i, char *out, size_t room)
{
    const struct glos_sys_usb *u = &t->r[i];
    int p = usbt_find(t, u->parent), f = iface_of(u->id), o;
    const char *speed = usbt_speed_word(u->speed);
    char on[140], up[16];
    tree_parent(u, up, sizeof up);
    if (f >= 0 && (o = usbt_find(t, up)) >= 0)
        snprintf(on, sizeof on, GUI_T("interface %d of %s (%s)"), f, t->label[o], up);
    else if (p >= 0 && t->r[p].kind == GLOS_USBR_DEVICE)
        snprintf(on, sizeof on, GUI_T("port %u of %s (%s)"), u->port, t->label[p], u->parent);
    else
        snprintf(on, sizeof on, GUI_T("port %u of the controller %s"), u->port, u->parent);
    if (speed[0])
        snprintf(out, room, GUI_T("%s, %s speed"), on, speed);
    else
        snprintf(out, room, "%s", on);
}

/* A class's words, by USB's class codes (and a HID's protocol, a keyboard's or a mouse's). */
static const char *class_word(unsigned c, unsigned sub, unsigned proto)
{
    static const struct { unsigned char c; const char *n; } t[] = {
        { 0x01, GUI_N("audio") }, { 0x02, GUI_N("communications") }, { 0x05, GUI_N("physical device") },
        { 0x06, GUI_N("camera") }, { 0x07, GUI_N("printer") }, { 0x08, GUI_N("storage") }, { 0x09, GUI_N("hub") },
        { 0x0A, GUI_N("communications data") }, { 0x0B, GUI_N("smart card reader") }, { 0x0E, GUI_N("video") },
        { 0x0F, GUI_N("health device") }, { 0x10, GUI_N("audio and video") }, { 0xDC, GUI_N("diagnostic device") },
        { 0xE0, GUI_N("wireless controller") }, { 0xEF, GUI_N("device of several kinds") },
        { 0xFE, GUI_N("device of its own kind") }, { 0xFF, GUI_N("the vendor's own kind") }, { 0, NULL } };
    int i;
    if (c == 0x03)
        return sub == 1 && proto == 1 ? GUI_T("keyboard") : sub == 1 && proto == 2 ? GUI_T("mouse")
             : GUI_T("human interface device");
    for (i = 0; t[i].n; i++)
        if (t[i].c == c)
            return GUI_T(t[i].n);
    return GUI_T("device of another kind");
}

void usbt_class(const struct glos_sys_usb *u, char *out, size_t room)
{
    if (u->dclass && (u->dclass != 0xEF || !u->iclass))        /* (EFh, of several kinds: its first interface says) */
        snprintf(out, room, GUI_T("%s (class %02x/%02x/%02x)"), class_word(u->dclass, u->dsub, u->dproto), u->dclass,
                 u->dsub, u->dproto);
    else
        snprintf(out, room, GUI_T("%s (its interface's class %02x/%02x/%02x)"), class_word(u->iclass, u->isub, u->iproto),
                 u->iclass, u->isub, u->iproto);
}

void usbt_who(const struct glos_sys_usb *u, char *out, size_t room)
{
    if (u->state == GLOS_DEVS_NO_DRIVER)
        snprintf(out, room, "%s", GUI_T("no driver"));
    else if (u->state == GLOS_DEVS_OK && u->is[0])
        snprintf(out, room, GUI_T("GLOS's %s"), u->is);
    else if (u->state == GLOS_DEVS_OK)
        snprintf(out, room, "%s", "GLOS");
    else
        snprintf(out, room, GUI_T("state %u"), u->state);
}

void usbt_what(const struct glos_sys_usb *u, char *out, size_t room)
{
    if (u->state == GLOS_DEVS_NO_DRIVER)
        snprintf(out, room, "%s", GUI_T("No driver: GLOS has none for it, so nothing uses it."));
    else if (u->state == GLOS_DEVS_OK && u->is[0])
        snprintf(out, room, GUI_T("Working: GLOS's %s driver (%s) has it."), devname_driver(u->is), u->is);
    else if (u->state == GLOS_DEVS_OK)
        snprintf(out, room, "%s", GUI_T("Working: GLOS has it."));
    else
        snprintf(out, room, GUI_T("In a state this page doesn't know (%u)."), u->state);
}

void usbt_counts(const struct glos_sys_usb *u, char *out, size_t room)
{
    size_t m = 0;
    out[0] = 0;
    if (u->reports || u->errors)
        m += (size_t)snprintf(out, room, u->reports == 1 ? GUI_T("%u report, %u errors") : GUI_T("%u reports, %u errors"),
                              u->reports, u->errors);
    if (u->drive[0] && m < room)
        m += (size_t)snprintf(out + m, room - m, GUI_T("%sits drive %s"), m ? "; " : "", u->drive);
    if (u->com && m < room)
        snprintf(out + m, room - m, GUI_T("%sits serial line COM%u"), m ? "; " : "", u->com);
    if (out[0] >= 'a' && out[0] <= 'z')         /* (a sentence's start) */
        out[0] = (char)(out[0] - 'a' + 'A');
}

void usbt_ids(const struct glos_sys_usb *u, char *out, size_t room)
{
    if (u->release)
        snprintf(out, room, GUI_T("ID %04x:%04x, release %x.%02x"), u->vendor, u->product, u->release >> 8,
                 u->release & 255);
    else
        snprintf(out, room, GUI_T("ID %04x:%04x"), u->vendor, u->product);
}

void usbt_own(const struct usbt *t, int i, char *out, size_t room)
{
    const struct glos_sys_usb *u = &t->r[i];
    out[0] = 0;
    if (t->own[i] || (!u->maker[0] && !u->name[0]))
        return;
    if (u->maker[0] && u->name[0])
        snprintf(out, room, GUI_T("it calls itself \"%s\", \"%s\""), u->maker, u->name);
    else
        snprintf(out, room, GUI_T("it calls itself \"%s\""), u->maker[0] ? u->maker : u->name);
}
