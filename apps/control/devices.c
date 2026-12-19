/* CONTROL's Devices page (phase F; the owner asked for it, 2026-11-21): every device GLOS finds, as a tree by
 * kind, read from SYS's STAT GLOS_STAT_DEVICES (API 2.12; kernel/drv/devlist.c says how its lines are written)
 * every two seconds. A PCI device's name is found in PCIIDS.DAT beside the program (the PCI ID Project's list;
 * a USB device's in USBIDS.DAT, the list of USB IDs, in the same form:
 * tools/mkpciids.py, apps/shared/pciids.c; the names made of them and the words for the rest are the Task
 * Manager's too: apps/shared/devname.c); USB devices hang under their controller. Under the tree, the chosen
 * one: its name, where it is, what serves it in plain words, its resources, its numbers and what its driver
 * says of it.
 *
 * Turn off / Turn on: a device one of GLOS's drivers can have is named in the page's setting ([devices] off) or
 * taken out of it; the Control Panel's Apply writes it, and it takes effect when GLOS next starts (the drivers
 * look as GLOS starts). Turning off the network card GLOS uses, or a USB controller, is asked about first. The
 * chosen one's lines follow the setting's field as it changes and the tree's choice (parity plan B4: told, not
 * polled; the devices themselves are read every two seconds).
 *
 * "CONTROL usb devices=N" on stdout when the USB devices plugged in change (the suite's), as the USB page said
 * it before the tree moved here.
 *
 * (U7, API 2.35) Each drive GLOS's DOS has (SYS STAT's DRIVES) hangs under the device it is on (its `device`, the
 * list's id: a USB stick's under its USB device): its letter, its kind and size; chosen, its lines, and Eject (or
 * Unmount) for a removable one (apps/shared/drives.c, a busy drive's dialog). "CONTROL drives=N" when they change.
 *
 * (Stat kinds stage two, API 2.36) USB's devices are a tree from SYS STAT's USB_LIST (apps/shared/usbtree.c, the Task
 * Manager's too): under each controller its hubs and devices by their parents and ports, each named by USBIDS.DAT,
 * else by its own words (2.37's maker and name), else by what GLOS made of it and its numbers; chosen, where it is,
 * what serves it, its counts, drive or COM port, its kind, numbers and own words. On a GLOS without USB_LIST, as
 * before: the list's usbdev lines under their controllers.
 *
 * (API 2.41) Where SYS STAT's DEVICE_LIST records have their details (why, flags, parent, every range, DMA, source),
 * each device's are taken from its record (by its id): why it isn't working, or is off, in a sentence of its own
 * (apps/shared/devname.c, the Task Manager's words too); its resources as ranges; what it is on; what feeds the game
 * port. GLOS_DEVF_CAN_OFF's devices have Leave to DOS (Give back to GLOS for one the field names), which edits
 * [devices] off as Turn off did, Apply writing it for GLOS's next start; one [devices] off names now
 * (GLOS_DEVF_LISTED) is marked so in the tree. On an older GLOS, as before (Turn off, Turn on). */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "control.h"
#include "../shared/devname.h"
#include "../shared/drives.h"
#include "../shared/pciids.h"
#include "../shared/usbtree.h"

#define DEVS 64
#define DETAILS 4
#define INFO 10

struct dev {
    char id[16], kind[10], state[10], driver[16], why[32], name[48], parent[16], speed[6];
    unsigned vendor, device, cls, rev, subv, subd;
    int pci, usb, listed, can, irq;
    char dma[12], io[72], mem[96];
    char det[DETAILS][100];
    int ndet;
    char label[120];
    struct gui_node *node;
    char source[16];                    /* (2.41) what feeds the game port */
    int has41;                          /* (2.41) its DEVICE_LIST record's details below, and in why, listed, can */
    struct glos_sys_device rec;
};

static struct dev dv[DEVS];
static int ndv;
static struct drv_list d_drives;        /* (U7) the drives, each under its device (node user: KEY_DRIVE + its place) */
#define KEY_DRIVE 1000
static struct usbt d_ul;                /* (2.36) USB_LIST's controllers and devices, named (a record DEVICES hasn't:
                                           node user KEY_USB + its place) */
#define KEY_USB 2000
static struct gui_widget *d_eject;
static struct gui_window *d_win;
static struct gui_widget *d_tree, *d_info, *d_button, *d_field, *d_set;
static char d_sig[4096], d_shown[INFO * 120];
static char d_followed[1024] = "\1";    /* ([devices] off's field as info() last showed it) */
static struct pci_name names[40], unames[24];   /* (PCI's from PCIIDS.DAT; USB's from USBIDS.DAT, in the same form) */
static int nnames, names_read, nunames, d_usb = -1, d_btn = -1;      /* d_btn: the button as last set */
static int d_v40;                       /* (2.41) DEVICE_LIST's records have their details: the new words */
#define RECS 128
static struct glos_sys_device recs[RECS];

/* The button: Turn off or Turn on (2.41: Leave to DOS or Give back to GLOS), usable or not (set only when that
   changes: no drawing for nothing). */
static void button(int listed, int can)
{
    int b = (listed ? 2 : 0) | (can ? 1 : 0) | (d_v40 ? 4 : 0);
    if (b == d_btn)
        return;
    d_btn = b;
    if (d_v40)                                  /* (2.41: what [devices] off does, in its words) */
        gui_set_text(d_button, listed ? GUI_T("Give back t&o GLOS") : GUI_T("Leave t&o DOS"));
    else
        gui_set_text(d_button, listed ? GUI_T("Turn &on") : GUI_T("Turn &off"));
    gui_enable(d_button, can);
}

/* (2.41) Each device's DEVICE_LIST record (by its id) where the records have their details: why, [devices] off's
   flags, parent and source from it (the same as the list's words, from structures). */
static void take_records(void)
{
    int n = glos_sys_records(GLOS_STAT_DEVICE_LIST, recs, sizeof recs[0], RECS), i, j;
    d_v40 = 0;
    for (i = 0; i < n && !d_v40; i++)
        d_v40 = GLOS_REC_HAS(struct glos_sys_device, &recs[i], source);
    for (i = 0; d_v40 && i < n; i++) {
        struct glos_sys_device *r = &recs[i];
        r->id[sizeof r->id - 1] = r->why[sizeof r->why - 1] = r->parent[sizeof r->parent - 1] = 0;
        r->source[sizeof r->source - 1] = 0;
        for (j = 0; j < ndv && strcmp(dv[j].id, r->id); j++)
            ;
        if (j == ndv)
            continue;
        dv[j].has41 = 1;
        dv[j].rec = *r;
        snprintf(dv[j].why, sizeof dv[j].why, "%s", r->why);
        dv[j].listed = (r->flags & GLOS_DEVF_LISTED) != 0;
        dv[j].can = (r->flags & GLOS_DEVF_CAN_OFF) != 0;
        if (r->parent[0])
            snprintf(dv[j].parent, sizeof dv[j].parent, "%s", r->parent);
        snprintf(dv[j].source, sizeof dv[j].source, "%s", r->source);
    }
}

/* ---- the list's lines */

static void word(const char *line, const char *key, char *out, size_t room)
{
    size_t k = strlen(key), n = 0;
    const char *p = line;
    out[0] = 0;
    while ((p = strstr(p, key)) != NULL) {
        if ((p == line || p[-1] == ' ') && p[k] == '=') {
            for (p += k + 1; *p && *p != ' ' && n + 1 < room; p++)
                out[n++] = *p;
            out[n] = 0;
            return;
        }
        p += k;
    }
}

static unsigned hex(const char *line, const char *key)
{
    char v[12];
    word(line, key, v, sizeof v);
    return (unsigned)strtoul(v, NULL, 16);
}

static void parse(char *text)
{
    char *p = text, *e;
    struct dev *d = NULL;
    ndv = 0;
    for (; *p; p = e) {
        if ((e = strchr(p, '\n')) != NULL)
            *e++ = 0;
        else
            e = p + strlen(p);
        if (p[0] == ' ' && p[1] == ' ') {       /* a detail of the device before */
            if (d && d->ndet < DETAILS)
                snprintf(d->det[d->ndet++], sizeof d->det[0], "%.99s", p + 2);
            continue;
        }
        if (!p[0] || ndv == DEVS) {
            d = NULL;
            continue;
        }
        d = &dv[ndv++];
        memset(d, 0, sizeof *d);
        sscanf(p, "%15s", d->id);
        word(p, "kind", d->kind, sizeof d->kind);
        word(p, "state", d->state, sizeof d->state);
        word(p, "driver", d->driver, sizeof d->driver);
        word(p, "why", d->why, sizeof d->why);
        word(p, "name", d->name, sizeof d->name);
        word(p, "parent", d->parent, sizeof d->parent);
        word(p, "speed", d->speed, sizeof d->speed);
        word(p, "dma", d->dma, sizeof d->dma);
        word(p, "io", d->io, sizeof d->io);
        word(p, "mem", d->mem, sizeof d->mem);
        {
            char v[8];
            word(p, "listed", v, sizeof v);
            d->listed = v[0] == '1';
            word(p, "can", v, sizeof v);
            d->can = v[0] == '1';
            word(p, "irq", v, sizeof v);
            d->irq = v[0] ? atoi(v) : -1;
            word(p, "sub", v, sizeof v);
            if (v[0])
                sscanf(v, "%x:%x", &d->subv, &d->subd);
        }
        d->vendor = hex(p, "vendor"), d->device = hex(p, "device"), d->cls = hex(p, "class"), d->rev = hex(p, "rev");
        d->pci = isdigit((unsigned char)d->id[0]) && d->id[2] == ':';
        d->usb = !strcmp(d->kind, "usbdev");
        {
            char *c;
            for (c = d->name; *c; c++)          /* (the list's names have _ for spaces) */
                if (*c == '_')
                    *c = ' ';
        }
    }
}

/* ---- names */

static const char *class_name(unsigned cls)
{
    static const struct { unsigned c; const char *n; } t[] = {
        { 0x0101, "IDE controller" }, { 0x0100, "SCSI controller" }, { 0x0102, "Floppy controller" }, { 0x0104, "RAID controller" },
        { 0x0106, "SATA controller" }, { 0x0180, "Storage controller" }, { 0x0200, "Ethernet controller" }, { 0x0280, "Network controller" },
        { 0x0300, "VGA graphics card" }, { 0x0302, "3D controller" }, { 0x0380, "Display controller" }, { 0x0400, "Video device" },
        { 0x0401, "Sound card" }, { 0x0403, "Audio device" }, { 0x0480, "Multimedia device" }, { 0x0600, "Host bridge" },
        { 0x0601, "ISA bridge" }, { 0x0604, "PCI bridge" }, { 0x0607, "CardBus bridge" }, { 0x0680, "Bridge" },
        { 0x0700, "Serial controller" }, { 0x0701, "Parallel port" }, { 0x0703, "Modem" }, { 0x0880, "System peripheral" },
        { 0x0900, "Keyboard controller" }, { 0x0c00, "FireWire controller" }, { 0x0c03, "USB controller" },
        { 0x0c05, "SMBus controller" }, { 0 , 0 } };
    int i;
    for (i = 0; t[i].n; i++)
        if (t[i].c == cls >> 8)
            return GUI_T(t[i].n);
    for (i = 0; t[i].n; i++)
        if ((t[i].c >> 8) == cls >> 16 && (t[i].c & 0xFF) == 0x80)
            return GUI_T(t[i].n);
    return GUI_T("Device");
}

static const struct pci_name *name_of(const struct dev *d)
{
    const struct pci_name *t = d->usb ? unames : names;
    int i, n = d->usb ? nunames : nnames;
    for (i = 0; i < n; i++)
        if (t[i].vendor == d->vendor && t[i].device == d->device)
            return &t[i];
    return NULL;
}

/* The PCI devices' names, in one pass through the list, the first time and when a new device comes. */
static void find_names(void)
{
    int i, k, more = 0;
    for (i = 0; i < ndv; i++)
        if (dv[i].pci && !name_of(&dv[i]) && nnames < (int)(sizeof names / sizeof names[0])) {
            names[nnames].vendor = (unsigned short)dv[i].vendor, names[nnames].device = (unsigned short)dv[i].device;
            nnames++, more = 1;
        }
    if (!more && names_read)
        return;
    if (more || !names_read) {
        k = pciids_lookup_file(gui_open_beside("PCIIDS.DAT"), names, nnames);
        names_read = 1;
        printf("CONTROL devices names=%d of %d\n", k, nnames);
        fflush(stdout);
    }
}

/* The USB devices' names (USBIDS.DAT: the list of USB IDs), the same way. */
static void find_usb_names(void)
{
    int i, k, more = 0;
    for (i = 0; i < ndv; i++)
        if (dv[i].usb && dv[i].vendor && !name_of(&dv[i]) && nunames < (int)(sizeof unames / sizeof unames[0])) {
            unames[nunames].vendor = (unsigned short)dv[i].vendor, unames[nunames].device = (unsigned short)dv[i].device;
            nunames++, more = 1;
        }
    if (!more)
        return;
    k = pciids_lookup_file(gui_open_beside("USBIDS.DAT"), unames, nunames);
    printf("CONTROL devices usb-names=%d of %d\n", k, nunames);
    fflush(stdout);
}

static void label_of(struct dev *d)
{
    if (d->pci)                         /* (the list's name, its vendor's shortened; else what it is, and ids) */
        pciids_label(name_of(d), class_name(d->cls), d->vendor, d->device, d->label, sizeof d->label);
    else if (d->usb)
        pciids_label(name_of(d), devname_usb(d->driver), d->vendor, d->device, d->label, sizeof d->label);
    else if (!strncmp(d->id, "com", 3))
        snprintf(d->label, sizeof d->label, GUI_T("Serial port (%s)"), d->name);
    else if (!strncmp(d->id, "lpt", 3))
        snprintf(d->label, sizeof d->label, GUI_T("Printer port (%s)"), d->name);
    else if (devname_isa(d->id))
        snprintf(d->label, sizeof d->label, "%s", devname_isa(d->id));
    else
        snprintf(d->label, sizeof d->label, "%s", d->name[0] ? GUI_T(d->name) : d->id);
}

/* Its node's text: its name; (2.41) one [devices] off names now marked "(off from the next start)", "(left to DOS)"
   when it is off already. */
static const char *node_text(const struct dev *d)
{
    static char t[160];
    if (!d->has41 || !d->listed)
        return d->label;
    snprintf(t, sizeof t, "%s%s", d->label, strcmp(d->state, "off") ? GUI_T(" (off from the next start)")
                                                                    : GUI_T(" (left to DOS)"));
    return t;
}

/* ---- what is said of the chosen one */

static void status_lines(const struct dev *d, char *a, char *b, size_t room)
{
    b[0] = 0;
    if (!strcmp(d->state, "on")) {
        if (!strcmp(d->driver, "vbe"))
            snprintf(a, room, "%s", GUI_T("In use: GLOS draws on it through its VESA BIOS."));
        else
            snprintf(a, room, GUI_T("Working: GLOS's %s driver has it."), devname_driver(d->driver));
    } else if (!strcmp(d->state, "off")) {
        if (!strcmp(d->why, "net-setting"))
            snprintf(a, room, "%s", GUI_T("Off: the Network page's card setting is off."));
        else if (!strcmp(d->why, "not-chosen"))         /* (2026-12-18: [net] card names another PCI card) */
            snprintf(a, room, "%s", GUI_T("Off: the Network page's card setting names another card."));
        else if (!strcmp(d->why, "usb-setting"))
            snprintf(a, room, "%s", GUI_T("Off: the USB page's setting is off."));
        else if (!strcmp(d->why, "bios-disk"))
            snprintf(a, room, "%s", GUI_T("Left to the BIOS, which reads the disk GLOS started from through it."));
        else if (!strcmp(d->why, "packet-driver"))
            snprintf(a, room, "%s", GUI_T("Left to a DOS packet driver, which was there first."));
        else
            snprintf(a, room, "%s", GUI_T("Turned off: GLOS leaves it to DOS."));
    } else if (!strcmp(d->state, "refused")) {
        snprintf(a, room, GUI_T("Not working: GLOS's %s driver can't use it:"), devname_driver(d->driver));
        if (!strcmp(d->why, "no-irq"))
            snprintf(b, room, "%s", GUI_T("it has no interrupt line."));
        else if (!strncmp(d->why, "shared-irq", 10))
            snprintf(b, room, GUI_T("its interrupt line is shared with %s."), d->why[10] ? d->why + 11 : "another device");
        else if (!strcmp(d->why, "not-sb16"))
            snprintf(b, room, "%s", GUI_T("it is an older Sound Blaster."));
        else if (!strcmp(d->why, "no-chip"))
            snprintf(b, room, "%s", GUI_T("nothing answered where the setting says it is."));
        else if (!strcmp(d->why, "conflict"))
            snprintf(b, room, "%s", GUI_T("another device has its ports or line."));
        else
            snprintf(b, room, "%s.", d->why);
    } else if (!strcmp(d->state, "quiet")) {
        snprintf(a, room, "%s", GUI_T("Kept quiet: no driver; GLOS keeps its interrupts off."));
    } else if (!strcmp(d->state, "none") && !strncmp(d->id, "pnp", 3)) {
        snprintf(a, room, "%s", GUI_T("Not in use: nothing has set this Plug and Play device up."));
    } else if (!strcmp(d->state, "none")) {
        snprintf(a, room, "%s", GUI_T("No driver: GLOS has none for this kind yet."));
    } else {
        snprintf(a, room, "%s", GUI_T("DOS's: GLOS has no driver of its own for it."));
    }
    if (d->listed && strcmp(d->state, "off"))
        snprintf(b, room, "%s", GUI_T("It is turned off when GLOS starts again."));
    else if (d->can && !d->listed && !strcmp(d->state, "off") && !d->why[0])
        snprintf(b, room, "%s", GUI_T("It is turned on when GLOS starts again."));
}

/* (2.41) The same from DEVICE_LIST's record: its state; why, in a sentence of its own; what [devices] off will do
   (pending: the field names it now, Apply not yet pressed perhaps). Each "" for none. */
static void status_lines40(const struct dev *d, int pending, char *a, char *b, char *c, size_t room)
{
    a[0] = b[0] = c[0] = 0;
    if (!strcmp(d->state, "on") && !strcmp(d->driver, "vbe"))
        snprintf(a, room, "%s", GUI_T("In use: GLOS draws on it through its VESA BIOS."));
    else if (!strcmp(d->state, "on"))
        snprintf(a, room, GUI_T("Working: GLOS's %s driver has it."), devname_driver(d->driver));
    else if (!strcmp(d->state, "off"))
        snprintf(a, room, "%s", GUI_T("Off: GLOS leaves it to DOS."));
    else if (!strcmp(d->state, "refused"))
        snprintf(a, room, GUI_T("Not working: GLOS's %s driver can't use it."), devname_driver(d->driver));
    else if (!strcmp(d->state, "quiet"))
        snprintf(a, room, "%s", GUI_T("Kept quiet: no driver; GLOS keeps its interrupts off."));
    else if (!strcmp(d->state, "none") && !strncmp(d->id, "pnp", 3))
        snprintf(a, room, "%s", GUI_T("Not in use: nothing has set this Plug and Play device up."));
    else if (!strcmp(d->state, "none"))
        snprintf(a, room, "%s", GUI_T("No driver: GLOS has none for this kind yet."));
    else
        snprintf(a, room, "%s", GUI_T("DOS's: GLOS has no driver of its own for it."));
    if (d->why[0])
        devname_why(d->why, b, room);
    if (d->listed && pending && strcmp(d->state, "off"))
        snprintf(c, room, "%s", GUI_T("Off from GLOS's next start: [devices] off names it."));
    else if (d->listed && pending)
        snprintf(c, room, "%s", GUI_T("It stays DOS's from GLOS's next start: [devices] off names it."));
    else if (pending)
        snprintf(c, room, "%s", GUI_T("Apply leaves it to DOS from GLOS's next start."));
    else if (d->listed)
        snprintf(c, room, "%s", GUI_T("Apply gives it back to GLOS from its next start."));
    else if (d->can && !strcmp(d->state, "off") && !d->why[0])
        snprintf(c, room, "%s", GUI_T("GLOS has it again from its next start."));
}

/* The chosen one's lines, in the list under the tree (made again only when they change). */
static void show(char t[][120], int n)
{
    char all[sizeof d_shown];
    size_t m = 0;
    int i;
    for (i = 0; i < n && t[i][0]; i++)
        m += (size_t)snprintf(all + m, sizeof all - m, "%s\n", t[i]);
    all[m < sizeof all ? m : sizeof all - 1] = 0;
    if (!strcmp(all, d_shown))
        return;
    strcpy(d_shown, all);
    gui_list_clear(d_info);
    for (i = 0; i < n && t[i][0]; i++) {
        const char *cells[1] = { t[i] };
        gui_list_add(d_info, cells, NULL, NULL);
    }
}

/* Is it named in the field now (not yet applied, perhaps)? */
static int in_field(const char *id)
{
    const char *p = gui_get_text(d_field);
    size_t n = strlen(id);
    while (*p) {
        while (*p == ' ' || *p == ',')
            p++;
        if (!strncasecmp(p, id, n) && (!p[n] || p[n] == ' ' || p[n] == ','))
            return 1;
        while (*p && *p != ' ' && *p != ',')
            p++;
    }
    return 0;
}

static struct dev *chosen(void)
{
    struct gui_node *n = d_tree ? gui_tree_get(d_tree) : NULL;
    long k = n ? (long)gui_node_user(n) : 0;
    return k > 0 && k <= ndv ? &dv[k - 1] : NULL;
}

static int chosen_usb(void)             /* (2.36) the USB_LIST device chosen: its place there, or -1 */
{
    struct gui_node *n = d_tree ? gui_tree_get(d_tree) : NULL;
    long k = n ? (long)gui_node_user(n) : 0;
    int u;
    if (!d_ul.known)
        return -1;
    if (k >= KEY_USB && k < KEY_USB + d_ul.n)
        return (int)(k - KEY_USB);
    u = k > 0 && k <= ndv && dv[k - 1].usb ? usbt_find(&d_ul, dv[k - 1].id) : -1;
    return u >= 0 && d_ul.r[u].kind == GLOS_USBR_DEVICE ? u : -1;
}

/* (2.36) A USB_LIST device's lines: its name; where it is; what serves it; its counts, drive or COM port; its kind;
   its numbers; its own words where its name isn't them. */
static int usb_lines(int u, char t[][120], int room)
{
    const struct glos_sys_usb *r = &d_ul.r[u];
    char a[160];
    int k = 0;
    snprintf(t[k++], sizeof t[0], "%s", d_ul.label[u]);
    usbt_where(&d_ul, u, a, sizeof a);
    snprintf(t[k++], sizeof t[0], GUI_T("USB %s"), a);
    usbt_what(r, t[k++], sizeof t[0]);
    usbt_counts(r, a, sizeof a);
    if (a[0] && k < room)
        snprintf(t[k++], sizeof t[0], "%s", a);
    usbt_class(r, a, sizeof a);
    if (k < room)
        snprintf(t[k++], sizeof t[0], GUI_T("Its kind: %s"), a);
    if (k < room)
        usbt_ids(r, t[k++], sizeof t[0]);
    usbt_own(&d_ul, u, a, sizeof a);
    if (a[0] && k < room) {
        a[0] = (char)(a[0] >= 'a' && a[0] <= 'z' ? a[0] - 'a' + 'A' : a[0]);
        snprintf(t[k++], sizeof t[0], "%s", a);
    }
    return k;
}

static const struct glos_sys_drive *chosen_drive(void)        /* (U7) a drive's node chosen: its record */
{
    struct gui_node *n = d_tree ? gui_tree_get(d_tree) : NULL;
    long k = n ? (long)gui_node_user(n) - KEY_DRIVE : -1;
    return k >= 0 && k < d_drives.n ? &d_drives.d[k] : NULL;
}

/* (U7) A drive's line in the tree: "E: USB stick, 7.4 GB"; one unmounted: "USB stick (not mounted), 3.7 GB". */
static void drive_label(const struct glos_sys_drive *r, char *out, size_t room)
{
    char size[24], name[48];
    drv_kb(r->total_kb, size, sizeof size);
    if (r->letter)
        snprintf(name, sizeof name, "%c: %s", (char)r->letter, drv_kind(r));
    else
        drv_name(r, name, sizeof name);
    snprintf(out, room, "%s%s%s", name, size[0] ? ", " : "", size);
}

/* (U7) The drives on dv[i]: nodes under its node. */
static void drive_nodes(int i)
{
    int k;
    for (k = 0; k < d_drives.n; k++)
        if (d_drives.d[k].device[0] && !strcmp(d_drives.d[k].device, dv[i].id)) {
            char t[80];
            drive_label(&d_drives.d[k], t, sizeof t);
            gui_tree_add(d_tree, dv[i].node, t, gui_icon(d_drives.d[k].kind == GLOS_DRIVE_CD ? "drive-cd" : "drive", 0),
                         (void *)(long)(KEY_DRIVE + k), 0);
        }
}

static int has_drives(int i)            /* (U7) dv[i] has drives: open in the tree, as a controller is */
{
    int k;
    for (k = 0; k < d_drives.n; k++)
        if (d_drives.d[k].device[0] && !strcmp(d_drives.d[k].device, dv[i].id))
            return 1;
    return 0;
}

/* (2026-11-23) The Control Panel's page with a device's own settings: the display's (its engine, its mode), the
   sound's (the card, the mixer, the virtual Sound Blaster, MIDI out), the network's, the input's (a USB keyboard
   or mouse too), the joystick's (a pad, the game port), USB's; NULL for one with none. */
static const char *settings_of(const struct dev *d)
{
    static const char *const kinds[] = { "display", "net", "sound", "usb", "input", 0 };
    int k;
    if (!d)
        return NULL;
    for (k = 0; kinds[k]; k++)
        if (!strcmp(d->kind, kinds[k]))
            return kinds[k];
    if (!strcmp(d->kind, "usbdev"))          /* (a USB device: by what serves it) */
        return strstr(d->driver, "xbox") || strstr(d->driver, "pad") || strstr(d->driver, "joy") ? "joystick"
             : strstr(d->driver, "keyboard") || strstr(d->driver, "mouse") ? "input" : "usb";
    if (!strcmp(d->kind, "port") && strstr(d->label, "ame"))      /* (the game port) */
        return "joystick";
    if (!strcmp(d->kind, "virtual") && (strstr(d->label, "Sound Blaster") || strstr(d->name, "Sound Blaster")))
        return "sound";
    return NULL;
}

static void settings_pressed(struct gui_widget *b, int what)
{
    const char *sec = settings_of(chosen());
    (void)b, (void)what;
    if (sec) {
        printf("CONTROL devices settings %s\n", sec);
        control_show_section(sec);
    }
}

static void info(void)
{
    struct dev *d = chosen();
    const struct glos_sys_drive *r = chosen_drive();
    if (d_set)
        gui_enable(d_set, settings_of(d) != NULL);
    char t[INFO][120], a[120], b[120];
    const struct pci_name *n;
    int i, k = 0;
    snprintf(d_followed, sizeof d_followed, "%s", d_field ? gui_get_text(d_field) : "");
    for (i = 0; i < INFO; i++)
        t[i][0] = 0;
    if (d_eject) {                              /* (U7) Eject for a removable drive's node, in its words */
        int on = drv_can_put_away(r);
        gui_set_text(d_eject, on && !drv_ejectable(r) ? GUI_T("&Unmount") : GUI_T("E&ject"));
        gui_enable(d_eject, on);
    }
    if (!r && chosen_usb() >= 0) {              /* (2.36) a USB device: USB_LIST's words for it */
        usb_lines(chosen_usb(), t, INFO);
        button(d ? in_field(d->id) : 0, d ? d->can : 0);
    } else if (r) {                             /* (U7) a drive: what it is, and on what */
        drv_name(r, t[k++], sizeof t[0]);
        drv_about(r, a, sizeof a);
        if (a[0])
            snprintf(t[k++], sizeof t[0], "%s", a);
        snprintf(t[k++], sizeof t[0], GUI_T("On the device %s"), r->device);
        snprintf(t[k++], sizeof t[0], "%s%s%s",
                 r->flags & GLOS_DRVS_REMOVABLE ? GUI_T("Its disk can be taken out") : GUI_T("Fixed"),
                 r->flags & GLOS_DRVS_EJECTABLE ? GUI_T("; Eject tells the device too") : "",
                 r->flags & GLOS_DRVS_DIRTY ? GUI_T("; writes still going out") : "");
        button(0, 0);
    } else if (d) {
        struct dev shown = *d;
        shown.listed = in_field(d->id);         /* (as the field says now: Turn off pressed, not yet applied) */
        n = d->pci ? name_of(d) : NULL;
        if (n && n->vendor_name[0])
            snprintf(t[k++], sizeof t[0], "%.40s, %.70s", n->vendor_name, n->device_name[0] ? n->device_name : class_name(d->cls));
        else
            snprintf(t[k++], sizeof t[0], "%s", d->label);
        if (d->pci)
            snprintf(t[k++], sizeof t[0], GUI_T("PCI %s, %s"), d->id, class_name(d->cls));
        else if (d->usb)
            snprintf(t[k++], sizeof t[0], GUI_T("USB port %s, %s speed, under the controller %s"), strchr(d->id, ':') + 1,
                     !strcmp(d->speed, "low") ? GUI_T("low") : GUI_T("full"), d->parent);
        else if (!strncmp(d->id, "pnp", 3) && strchr(d->id, '.'))   /* (pnpCSN.LDN: devlist.c) */
            snprintf(t[k++], sizeof t[0], GUI_T("ISA Plug and Play card %.*s, its device %s"),
                     (int)(strchr(d->id, '.') - d->id - 3), d->id + 3, strchr(d->id, '.') + 1);
        else
            snprintf(t[k++], sizeof t[0], GUI_T("Built into the PC, or an ISA card (%s)"), d->id);
        if (d->has41 && d->parent[0] && !d->usb) {     /* (2.41: what it is on) */
            size_t m = strlen(t[k - 1]);
            int p;
            for (p = 0; p < ndv && strcmp(dv[p].id, d->parent); p++)
                ;
            if (m < sizeof t[0])
                snprintf(t[k - 1] + m, sizeof t[0] - m, GUI_T(", on %s"), p < ndv ? dv[p].label : d->parent);
        }
        if (d->has41) {                         /* (2.41: why, and [devices] off, in lines of their own) */
            char c[120];
            status_lines40(d, shown.listed, a, b, c, sizeof a);
            snprintf(t[k++], sizeof t[0], "%s", a);
            if (b[0])
                snprintf(t[k++], sizeof t[0], "%s", b);
            if (c[0])
                snprintf(t[k++], sizeof t[0], "%s", c);
            if (d->rec.irq != 0xFF || d->rec.io_ranges[0][1] || d->rec.dma || d->rec.mem_ranges[0][1]) {
                devname_resources(&d->rec, t[k], sizeof t[0], t[k + 1], sizeof t[0]);
                k += t[k + 1][0] ? 2 : 1;       /* (its memory on a line of its own: the list is narrow) */
            }
            if (!strcmp(d->kind, "port") && (d->source[0] || !strcmp(d->driver, "vjoy"))) {
                int u = d_ul.known && d->source[0] ? usbt_find(&d_ul, d->source) : -1;
                char src[100];
                devname_source(d->source, u >= 0 ? d_ul.label[u] : NULL, src, sizeof src);
                snprintf(t[k++], sizeof t[0], GUI_T("Fed by: %s"), src);
            }
        } else {
            size_t m = 0;
            char *r;
            status_lines(&shown, a, b, sizeof a);
            snprintf(t[k++], sizeof t[0], "%s", a);
            if (b[0])
                snprintf(t[k++], sizeof t[0], "%s", b);
            r = t[k];
            if (d->irq >= 0)
                m += (size_t)snprintf(r + m, sizeof t[0] - m, GUI_T("IRQ %d"), d->irq);
            if (d->dma[0] && m < sizeof t[0])
                m += (size_t)snprintf(r + m, sizeof t[0] - m, GUI_T("%sDMA %s"), m ? ", " : "", d->dma);
            if (d->io[0] && m < sizeof t[0])
                m += (size_t)snprintf(r + m, sizeof t[0] - m, GUI_T("%sI/O %s"), m ? ", " : "", d->io);
            if (d->mem[0] && m < sizeof t[0])
                m += (size_t)snprintf(r + m, sizeof t[0] - m, GUI_T("%smemory %s"), m ? ", " : "", d->mem);
            if (m)
                k++;
        }
        if (d->pci || d->usb)
            snprintf(t[k++], sizeof t[0], GUI_T("ID %04x:%04x, class %06x, revision %02x%s"), d->vendor, d->device, d->cls,
                     d->rev, d->subv ? GUI_T(", board's ID given") : "");
        for (i = 0; i < d->ndet && k < INFO; i++)
            snprintf(t[k++], sizeof t[0], "%s", d->det[i]);
        button(shown.listed, d->can);
    } else {
        snprintf(t[0], sizeof t[0], "%s", GUI_T("Choose a device to see what serves it."));
        button(0, 0);
    }
    show(t, INFO);
}

/* ---- the tree */

static const struct { const char *kind, *title, *icon; } groups[] = {
    { "display", "Display", "display" }, { "net", "Network", "network" }, { "sound", "Sound", "sound" },
    { "usb", "USB", "computer" }, { "storage", "Storage", "drive" }, { "port", "Ports", "printer" },
    { "input", "Keyboard and mouse", "keyboard" }, { "virtual", "GLOS's own, for DOS programs", "computer" },
    { "bridge", "Bridges", "settings" }, { "system", "System", "settings" }, { "other", "Other", "question" }, { 0, 0, 0 } };

static struct gui_node *hubs[USBT_MAX];        /* (2.36) the hubs with devices on them, to be opened */
static int nhubs;
static char usb_keep[16];                       /* (2.36) the USB_LIST device chosen DEVICES hasn't, by its id, */
static struct gui_node *usb_kept;               /* ... and its node made again */

static int dv_with(const char *id)              /* (2.36) DEVICES' device with that id, or -1 */
{
    int i;
    for (i = 0; i < ndv; i++)
        if (!strcmp(dv[i].id, id))
            return i;
    return -1;
}

/* (2.36) Under node n, the hubs and devices on `parent` (a controller's id or a hub's), in their ports' order, and
   those on a hub under it (seven tiers at most). A device's node is its DEVICES line's (dv), so that what is said
   of it, Turn off and Its settings go as before; its drives under it (U7). */
static void usb_nodes(struct gui_node *n, const char *parent, int depth)
{
    int kids[USBT_MAX], nk = usbt_children(&d_ul, parent, kids, USBT_MAX), j, one[1];
    for (j = 0; j < nk; j++) {
        const struct glos_sys_usb *u = &d_ul.r[kids[j]];
        int i = dv_with(u->id);
        struct gui_node *c = gui_tree_add(d_tree, n, d_ul.label[kids[j]], NULL,
                                          (void *)(long)(i >= 0 ? i + 1 : KEY_USB + kids[j]), 0);
        if (i >= 0)
            dv[i].node = c, drive_nodes(i);
        else if (usb_keep[0] && !strcmp(usb_keep, u->id))
            usb_kept = c;
        if (depth < 7 && usbt_children(&d_ul, u->id, one, 1)) {
            if (nhubs < USBT_MAX)
                hubs[nhubs++] = c;
            usb_nodes(c, u->id, depth + 1);
        }
    }
}

static void build_tree(void)
{
    struct gui_node *g;
    char keep[16];
    struct dev *was = chosen();
    int i, k, j, u = chosen_usb();
    snprintf(keep, sizeof keep, "%s", was ? was->id : "");      /* (a drive chosen: its device's chosen after) */
    snprintf(usb_keep, sizeof usb_keep, "%s", !was && u >= 0 ? d_ul.r[u].id : "");
    nhubs = 0, usb_kept = NULL;
    gui_tree_clear(d_tree, NULL);
    for (i = 0; i < ndv; i++)
        dv[i].node = NULL;
    for (k = 0; groups[k].kind; k++) {
        int any = 0;
        for (i = 0; i < ndv; i++)
            any |= !strcmp(dv[i].kind, groups[k].kind);
        if (!any)
            continue;
        g = gui_tree_add(d_tree, NULL, GUI_T(groups[k].title), gui_icon(groups[k].icon, 0), NULL, 1);
        for (i = 0; i < ndv; i++) {
            if (strcmp(dv[i].kind, groups[k].kind))
                continue;
            dv[i].node = gui_tree_add(d_tree, g, node_text(&dv[i]), NULL, (void *)(long)(i + 1), 0);
            drive_nodes(i);                     /* (U7: its drives under it) */
            if (!strcmp(dv[i].kind, "usb") && d_ul.known)      /* (2.36: USB_LIST's tree under it) */
                usb_nodes(dv[i].node, dv[i].id, 1);
            if (!strcmp(dv[i].kind, "usb"))     /* (a controller's USB devices hang under it: those USB_LIST hasn't) */
                for (j = 0; j < ndv; j++)
                    if (dv[j].usb && !strcmp(dv[j].parent, dv[i].id) && !dv[j].node) {
                        dv[j].node = gui_tree_add(d_tree, dv[i].node, node_text(&dv[j]), NULL, (void *)(long)(j + 1),
                                                  0);
                        drive_nodes(j);
                    }
        }
        gui_tree_expand(d_tree, g, 1);
    }
    for (i = 0; i < ndv; i++) {
        if (!strcmp(dv[i].kind, "usb") && dv[i].node)
            gui_tree_expand(d_tree, dv[i].node, 1);
    }
    for (i = 0; i < nhubs; i++)                 /* (2.36: a hub open too, once its controller is) */
        gui_tree_expand(d_tree, hubs[i], 1);
    for (i = 0; i < ndv; i++) {                 /* (U7: a device with drives open too, once those above it are) */
        if (dv[i].node && has_drives(i))
            gui_tree_expand(d_tree, dv[i].node, 1);
        if (keep[0] && !strcmp(dv[i].id, keep) && dv[i].node)
            gui_tree_set(d_tree, dv[i].node);
    }
    if (usb_kept)
        gui_tree_set(d_tree, usb_kept);
}

static unsigned last;                   /* (when the list was last read) */

void devices_poll(void)
{
    static char text[12288];
    char sig[sizeof d_sig];
    unsigned now = glos_ticks(), length = 0, count = 0;
    size_t n = 0;
    int i, usb = 0;
    if (!d_tree)
        return;
    if (!last || now - last >= 2000) {
        last = now ? now : 1;
        if (glos_sys_stat(GLOS_STAT_DEVICES, text, sizeof text - 1, &length, &count) != 0 && glos_error() != GLOS_E_ROOM)
            length = 0;
        text[length < sizeof text - 1 ? length : sizeof text - 1] = 0;
        parse(text);
        take_records();                         /* (2.41: DEVICE_LIST's details over the list's words) */
        find_names();
        if (usbt_read(&d_ul) < 0)              /* (2.36: USB_LIST names the USB devices; before it, DEVICES' lines) */
            find_usb_names();
        else if (d_ul.looked) {
            printf("CONTROL devices usb-names=%d of %d\n", d_ul.found, d_ul.looked);
            fflush(stdout);
        }
        sig[0] = 0;
        for (i = 0; i < ndv && n + 48 < sizeof sig; i++) {
            label_of(&dv[i]);
            n += (size_t)snprintf(sig + n, sizeof sig - n, "%s:%s:%s:%d;", dv[i].id, dv[i].kind, node_text(&dv[i]),
                                  dv[i].pci);
            usb += dv[i].usb;
        }
        for (i = 0; i < d_ul.n && n + 160 < sizeof sig; i++)   /* (2.36: USB's tree as USB_LIST has it) */
            n += (size_t)snprintf(sig + n, sizeof sig - n, "%s<%s:%u:%.95s;", d_ul.r[i].id, d_ul.r[i].parent,
                                  d_ul.r[i].port, d_ul.label[i]);
        if (drv_read(&d_drives) && d_drives.known) {    /* (U7: the drives as well; their lines change the tree) */
            printf("CONTROL drives=%d\n", d_drives.n);
            fflush(stdout);
        }
        for (i = 0; i < d_drives.n && n + 48 < sizeof sig; i++) {
            char t[80];
            drive_label(&d_drives.d[i], t, sizeof t);
            n += (size_t)snprintf(sig + n, sizeof sig - n, "%s:%s;", d_drives.d[i].device, t);
        }
        if (strcmp(sig, d_sig)) {               /* what is there changed: the tree again */
            strcpy(d_sig, sig);
            build_tree();
            printf("CONTROL devices=%d\n", ndv);
            fflush(stdout);
        } else {                                /* (the same devices: each node's place in dv stays) */
            for (i = 0; i < ndv; i++)
                label_of(&dv[i]);
        }
        if (usb != d_usb) {
            d_usb = usb;
            printf("CONTROL usb devices=%d\n", usb);
            fflush(stdout);
        }
        info();                                 /* (their states read again) */
    }
}

/* (B4) A setting's field changed, here or elsewhere: the lines again if it was [devices] off's (they follow it: Turn
   off pressed, not yet applied). A key in another setting's field leaves them as they are (2026-12-19: each key
   anywhere in the Control Panel made them again). */
void devices_sync(void)
{
    if (d_tree && strcmp(gui_get_text(d_field), d_followed))
        info();
}

static void tree_on(struct gui_widget *w, int what)    /* another device chosen: its lines */
{
    (void)w;
    if (what == GUI_ON_SELECT)
        info();
}

/* ---- Turn off, Turn on */

static void toggle(struct gui_widget *b, int what)
{
    struct dev *d = chosen();
    char line[256], one[32];
    const char *p;
    size_t m = 0;
    (void)b, (void)what;
    if (!d || !d->can)
        return;
    if (!in_field(d->id)) {
        const char *ask = !strcmp(d->kind, "net") && !strcmp(d->state, "on")
            ? (d_v40 ? GUI_T("GLOS will have no network through this card after it next starts: no remote session "
                             "(SSH, Remote Desktop) will reach this PC until it is given back to GLOS here. Leave "
                             "it to DOS?")
               : GUI_T("GLOS will have no network through this card after it next starts: no remote session (SSH, "
                       "Remote Desktop) will reach this PC until it is turned on again here. Turn it off?"))
            : !strcmp(d->kind, "usb") && !strcmp(d->state, "on")
            ? (d_v40 ? GUI_T("USB keyboards, mice and pads plugged into it won't work under GLOS after it next "
                             "starts. Leave it to DOS?")
               : GUI_T("USB keyboards, mice and pads plugged into it won't work under GLOS after it next starts. "
                       "Turn it off?"))
            : NULL;
        if (ask && gui_message(d_win, d_v40 ? GUI_T("Leave a Device to DOS") : GUI_T("Turn Off a Device"), ask,
                               GUI_MB_YESNO) != GUI_YES) {
            printf("CONTROL devices kept %s\n", d->id);
            fflush(stdout);
            return;
        }
        snprintf(line, sizeof line, "%s%s%s", gui_get_text(d_field), gui_get_text(d_field)[0] ? " " : "", d->id);
    } else {                                    /* (every word but its own, in their order) */
        line[0] = 0;
        for (p = gui_get_text(d_field); *p; ) {
            size_t k = 0;
            while (*p == ' ' || *p == ',')
                p++;
            while (*p && *p != ' ' && *p != ',' && k + 1 < sizeof one)
                one[k++] = *p++;
            while (*p && *p != ' ' && *p != ',')
                p++;
            one[k] = 0;
            if (k && strcasecmp(one, d->id) && m + k + 2 < sizeof line)
                m += (size_t)snprintf(line + m, sizeof line - m, "%s%s", m ? " " : "", one);
        }
    }
    gui_set_text(d_field, line);
    gui_send(d_field, GUI_ON_CHANGE);           /* (the binder's, Apply's to write, as typed: B4) */
    printf("CONTROL devices off=%s\n", line);
    fflush(stdout);
    info();
}

static void devices_poll_now(void)
{
    last = 0;
    devices_poll();
}

/* (U7) Eject (or Unmount) of the drive chosen: its node goes when it has (the next poll, at once). */
static void eject_pressed(struct gui_widget *b, int what)
{
    const struct glos_sys_drive *r = chosen_drive();
    struct glos_sys_drive one;
    (void)b, (void)what;
    if (!drv_can_put_away(r))
        return;
    one = *r;
    if (drv_put_away(d_win, (int)one.letter, drv_ejectable(&one), "CONTROL") == 0) {
        d_sig[0] = 1, d_sig[1] = 0;             /* (the tree again at the next poll, which is now) */
        devices_poll_now();
    }
}

/* The Devices page: its setting's field (made by control.c), then the tree, the chosen one, and the button. */
void devices_add(struct gui_window *win, struct gui_widget *page, struct gui_widget *field, const char *argv0)
{
    struct gui_widget *row;
    (void)argv0;                                /* (PCIIDS.DAT is found beside the program: gui_open_beside) */
    d_win = win;
    d_field = field;
    d_tree = gui_tree(page);
    gui_grow(d_tree, 1);
    gui_on(d_tree, tree_on, 0);
    d_info = gui_list(page, 1, NULL, NULL);     /* (its lines: read and chosen, never typed into; six in sight) */
    gui_size(d_info, 0, 6 * 16 + 4);
    row = gui_hbox(page, 6, 0);
    gui_space(row, 0, 0);
    d_eject = gui_button(row, GUI_T("E&ject"), eject_pressed, 3);       /* (U7: a removable drive's) */
    gui_enable(d_eject, 0);
    d_set = gui_button(row, GUI_T("Its &settings"), settings_pressed, 2);
    gui_enable(d_set, 0);
    d_button = gui_button(row, GUI_T("Turn &off"), toggle, 1);
    gui_enable(d_button, 0);
}
