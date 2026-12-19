/* MONITOR's Devices page (docs/v1/apps/task-manager.md, "Devices"): every device GLOS lists (SYS's STAT DEVICE_LIST,
 * API 2.33: what glos devices lists) under its kind, each with its name, who serves it (one of GLOS's drivers, DOS,
 * or nobody: D70's keepers), its interrupt and its first port; one with a problem (no driver, failed, turned off)
 * has a mark on its kind's icon. The parallel ports with their printers (STAT PRINTERS, API 2.25): what each says
 * and who holds the port. What the chosen one is, in words, under the tree.
 *
 * A device GLOS names has its own name; a PCI function's is found as the Control Panel finds it: its vendor's and
 * device's numbers (STAT PCI, at the same place) in PCIIDS.DAT beside the program (apps/shared/pciids.c), else its
 * class in words; an ISA card's and a USB device's are the Control Panel's words for them (apps/shared/devname.c).
 * Read again every two seconds while the page shows; the tree is made again only when something in it changed,
 * the one chosen kept (a device by its id).
 *
 * (U7, API 2.35) Each drive GLOS's DOS has (STAT DRIVES) hangs under the device it is on (DRIVES' `device` is the
 * list's id): its letter, kind and size; chosen, what it is (apps/shared/drives.c's words).
 *
 * (Stat kinds stage two, API 2.36) USB is a tree from STAT USB_LIST (apps/shared/usbtree.c, the Control Panel's too):
 * each controller GLOS drives, the hubs and devices under it by their parents and ports, each named by USBIDS.DAT
 * beside the program, else by its own words (2.37's maker and name), else by what GLOS made of it and its numbers;
 * chosen, where it is, what serves it, its counts, drive or COM port, its numbers and class. On a GLOS without
 * USB_LIST the USB devices are DEVICE_LIST's, by the words for their drivers, as before.
 *
 * (API 2.40) DEVICE_LIST's records say more: why a device isn't working, or is off (its driver's word, in a sentence:
 * apps/shared/devname.c's devname_why), whether [devices] off names it now (it is off from GLOS's next start: marked
 * so in the tree) or can, the device it is on, all its port and memory ranges and DMA channels, and what feeds the game
 * port. The one chosen is said in five lines then (two more under the tree); on an older GLOS, whose records haven't
 * these, in three, as before.
 *
 * "MONITOR devices ..." and "MONITOR has kind ..." lines on stdout (the suite's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "monitor.h"
#include "../shared/devname.h"
#include "../shared/drives.h"
#include "../shared/pciids.h"
#include "../shared/usbtree.h"

#define DEV_MAX 128
#define PCI_MAX 64
#define NAMES 48
#define KEY_DEV 1                       /* (a node's key: this + n for device n, ... */
#define KEY_PORT 0x10000                /* ... this + n for LPTn that DEVICE_LIST hasn't, ... */
#define KEY_KIND 0x20000                /* ... this + k for kind k's node, ... */
#define KEY_DRIVE 0x30000               /* ... this + k for drive k (U7), ... */
#define KEY_USB 0x40000                 /* ... this + k for USB_LIST's record k that DEVICE_LIST hasn't (2.36)) */

static struct glos_sys_device dev[DEV_MAX];
static struct glos_sys_pci pci[PCI_MAX];
static struct glos_sys_printer lpt[3];
static int ndev, npci, nlpt;
static struct drv_list drives;          /* (U7) the drives, each under its device */
static struct usbt usb;                 /* (2.36) USB_LIST's controllers and devices, named */
static char label[DEV_MAX][96];         /* each device's name as shown */
static int lpt_of[DEV_MAX];             /* a parallel port's printer (its place in lpt), or -1 */
static struct pci_name names[NAMES];    /* PCIIDS.DAT's names, looked up for the PCI functions seen */
static int nnames;
#define INFO 5                          /* (the lines under the tree: the last two only with 2.40's records) */
static struct gui_widget *tree, *info[INFO];
static int has40 = -1;                  /* (2.40) DEVICE_LIST's records have its details (-1: not read yet) */
static char sig[DEV_MAX * 128 + PCI_MAX * 24 + 3 * 40 + DRV_MAX * 64 + USBT_MAX * 160];
static unsigned polled;
static unsigned said;                   /* the kinds it has said it saw (stdout, for the suite): a bit each */

/* The kinds, in the tree's order; the last has any kind GLOS gives that isn't here (an enumeration is open). */
static const struct { unsigned kind; const char *title, *icon; } kinds[] = {
    { GLOS_DEV_DISPLAY, GUI_N("Display"), "display" }, { GLOS_DEV_NET, GUI_N("Network"), "network" },
    { GLOS_DEV_SOUND, GUI_N("Sound"), "sound" }, { GLOS_DEV_STORAGE, GUI_N("Storage"), "drive" },
    { GLOS_DEV_INPUT, GUI_N("Input"), "keyboard" }, { GLOS_DEV_USB, GUI_N("USB"), "computer" },
    { GLOS_DEV_GAMEPORT, GUI_N("Game ports"), "joystick" }, { GLOS_DEV_SERIAL, GUI_N("Serial ports"), "app-terminal" },
    { GLOS_DEV_PARALLEL, GUI_N("Parallel ports"), "printer" }, { GLOS_DEV_BRIDGE, GUI_N("Bridges"), "settings" },
    { GLOS_DEV_OTHER, GUI_N("System and other"), "settings" } };
#define NKINDS (int)(sizeof kinds / sizeof kinds[0])
#define K_USB 5
#define K_PARALLEL 8

static int kind_of(unsigned kind)
{
    int k;
    for (k = 0; k < NKINDS - 1 && kinds[k].kind != kind; k++)
        ;
    return k;
}

/* ---- names */

static const struct glos_sys_pci *pci_at(unsigned place)
{
    int i;
    for (i = 0; i < npci; i++)
        if (((unsigned)pci[i].bus << 8 | (unsigned)pci[i].dev << 3 | pci[i].fn) == place)
            return &pci[i];
    return NULL;
}

/* What a function is, from its class and subclass (and a USB controller's interface: which kind it is). */
static void class_name(const struct glos_sys_pci *p, char *out, size_t room)
{
    static const struct { unsigned short c; const char *n; } t[] = {
        { 0x0001, GUI_N("VGA-compatible device") }, { 0x0100, GUI_N("SCSI controller") },
        { 0x0101, GUI_N("IDE controller") }, { 0x0102, GUI_N("Floppy controller") }, { 0x0104, GUI_N("RAID controller") },
        { 0x0105, GUI_N("ATA controller") }, { 0x0106, GUI_N("SATA controller") },
        { 0x0200, GUI_N("Ethernet controller") }, { 0x0201, GUI_N("Token Ring controller") },
        { 0x0300, GUI_N("VGA graphics card") }, { 0x0301, GUI_N("XGA graphics card") },
        { 0x0302, GUI_N("3D controller") }, { 0x0400, GUI_N("Video device") }, { 0x0401, GUI_N("Sound card") },
        { 0x0402, GUI_N("Telephony device") }, { 0x0403, GUI_N("HD Audio controller") },
        { 0x0500, GUI_N("RAM controller") }, { 0x0501, GUI_N("Flash controller") }, { 0x0600, GUI_N("Host bridge") },
        { 0x0601, GUI_N("ISA bridge") }, { 0x0602, GUI_N("EISA bridge") }, { 0x0604, GUI_N("PCI bridge") },
        { 0x0607, GUI_N("CardBus bridge") }, { 0x0700, GUI_N("Serial port") }, { 0x0701, GUI_N("Parallel port") },
        { 0x0703, GUI_N("Modem") }, { 0x0800, GUI_N("Interrupt controller") }, { 0x0801, GUI_N("DMA controller") },
        { 0x0802, GUI_N("Timer") }, { 0x0803, GUI_N("Real-time clock") }, { 0x0900, GUI_N("Keyboard controller") },
        { 0x0902, GUI_N("Mouse controller") }, { 0x0904, GUI_N("Game port") }, { 0x0C00, GUI_N("FireWire controller") },
        { 0x0C03, GUI_N("USB controller") }, { 0x0C05, GUI_N("SMBus controller") }, { 0, NULL } };
    static const char *const base[] = { GUI_N("Device"), GUI_N("Storage controller"), GUI_N("Network controller"),
        GUI_N("Display controller"), GUI_N("Multimedia device"), GUI_N("Memory controller"), GUI_N("Bridge"),
        GUI_N("Communication controller"), GUI_N("System device"), GUI_N("Input controller"), GUI_N("Docking station"),
        GUI_N("Processor"), GUI_N("Bus controller") };
    static const char *const usb[] = { "UHCI", "OHCI", "EHCI", "xHCI" };
    unsigned c = (unsigned)p->class_code << 8 | p->subclass;
    int i;
    for (i = 0; t[i].n && t[i].c != c; i++)
        ;
    if (t[i].n && c == 0x0C03 && p->progif % 16 == 0 && p->progif / 16 < 4)
        snprintf(out, room, "%s (%s)", GUI_T(t[i].n), usb[p->progif / 16]);
    else
        snprintf(out, room, "%s", t[i].n ? GUI_T(t[i].n)
                                         : GUI_T(base[p->class_code < sizeof base / sizeof base[0] ? p->class_code : 0]));
}

static const struct pci_name *name_of(const struct glos_sys_pci *p)
{
    int i;
    for (i = 0; i < nnames; i++)
        if (names[i].vendor == p->vendor && names[i].device == p->device)
            return &names[i];
    return NULL;
}

/* The PCI functions' names, in one pass through the list, when a function not looked up yet is seen. */
static void find_names(void)
{
    int i, k, more = 0;
    for (i = 0; i < npci; i++)
        if (!name_of(&pci[i]) && nnames < NAMES) {
            names[nnames].vendor = pci[i].vendor, names[nnames].device = pci[i].device;
            nnames++, more = 1;
        }
    if (!more)
        return;
    k = pciids_lookup_file(gui_open_beside("PCIIDS.DAT"), names, nnames);
    printf("MONITOR devices names=%d of %d\n", k, nnames);
    fflush(stdout);
}

/* A device's name: its own; a PCI function's from PCIIDS.DAT (else its class in words, and its numbers); an ISA
   card's or a USB device's from the Control Panel's words; else its id. */
static void name_device(int i)
{
    const struct glos_sys_device *d = &dev[i];
    const struct glos_sys_pci *p = d->pci != 0xFFFF ? pci_at(d->pci) : NULL;
    char c[48];
    if (d->name[0] && d->kind == GLOS_DEV_SERIAL)
        snprintf(label[i], sizeof label[i], GUI_T("Serial port (%s)"), d->name);
    else if (d->name[0] && d->kind == GLOS_DEV_PARALLEL)
        snprintf(label[i], sizeof label[i], GUI_T("Printer port (%s)"), d->name);
    else if (d->name[0])
        snprintf(label[i], sizeof label[i], "%s", GUI_T(d->name));
    else if (p) {
        class_name(p, c, sizeof c);
        pciids_label(name_of(p), c, p->vendor, p->device, label[i], sizeof label[i]);
    } else if (devname_isa(d->id))
        snprintf(label[i], sizeof label[i], "%s", devname_isa(d->id));
    else if (d->kind == GLOS_DEV_USB && d->driver[0])
        snprintf(label[i], sizeof label[i], "%s", devname_usb(d->driver));
    else
        snprintf(label[i], sizeof label[i], "%s", d->id);
}

/* ---- the problems' marks */

/* Each kind's icon with a problem's mark at its foot, on the right (the icon's 8 by 8 there): GLOS's warning for
   a device with no driver, its error for one that failed, an arrow down for one turned off. Made when first
   wanted, kept for the tree. */
enum { M_NONE, M_WARNING, M_ERROR, M_OFF };
static unsigned char marked[NKINDS][3][GUI_ICON_W * GUI_ICON_W];
static unsigned char made[NKINDS][3];

static int mark_of(unsigned state)
{
    return state == GLOS_DEVS_NO_DRIVER ? M_WARNING : state == GLOS_DEVS_FAILED ? M_ERROR
         : state == GLOS_DEVS_OFF ? M_OFF : M_NONE;
}

/* The 8-bit palette's darkest (0) or lightest (1) colour past its 16 text colours (an icon's 0 is no colour). */
static unsigned char pal_end(int light)
{
    int i, best = 16, at = light ? -1 : 1000;
    for (i = 16; i < 256; i++) {
        int v = gfx_palette[i][0] + gfx_palette[i][1] + gfx_palette[i][2];
        if (light ? v > at : v < at)
            at = v, best = i;
    }
    return (unsigned char)best;
}

static const unsigned char *icon_of(int k, int m)
{
    static const char arrow[8][9] = { "  .##.  ", "  .##.  ", "  .##.  ", ".######.", " .####. ", "  .##.  ",
                                      "   ..   ", "        " };
    const unsigned char *base = gui_icon(kinds[k].icon, 0), *sign;
    unsigned char *o = marked[k][m ? m - 1 : 0], ink[2];
    int x, y;
    if (m == M_NONE || !base)
        return base;
    if (made[k][m - 1])
        return o;
    made[k][m - 1] = 1;
    memcpy(o, base, sizeof marked[0][0]);
    sign = m == M_OFF ? NULL : gui_icon(m == M_WARNING ? "warning" : "error", 0);
    ink[0] = pal_end(0), ink[1] = pal_end(1);
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++) {
            unsigned char px = 0;
            if (sign) {                         /* (the sign at half its size: of each two by two, a pixel it has) */
                const unsigned char *s = sign + 2 * y * GUI_ICON_W + 2 * x;
                px = s[0] ? s[0] : s[1] ? s[1] : s[GUI_ICON_W] ? s[GUI_ICON_W] : s[GUI_ICON_W + 1];
            } else if (arrow[y][x] != ' ') {
                px = ink[arrow[y][x] == '.'];
            }
            if (px)
                o[(8 + y) * GUI_ICON_W + 8 + x] = px;
        }
    return o;
}

/* ---- the tree */

static const char *keeper_word(unsigned k)
{
    return k == GLOS_KEEPER_GLOS ? "GLOS" : k == GLOS_KEEPER_DOS ? "DOS" : k == GLOS_KEEPER_QUIET ? GUI_T("quiet")
         : GUI_T("other");
}

/* Who serves it, in a word or two: "GLOS's mga", "DOS", "no driver", "turned off". */
static void who(const struct glos_sys_device *d, char *out, size_t room)
{
    if (d->state == GLOS_DEVS_OK && d->keeper == GLOS_KEEPER_GLOS && d->driver[0] && strcmp(d->driver, "glos"))
        snprintf(out, room, GUI_T("GLOS's %s"), d->driver);       /* ("glos": GLOS's own code, no driver of its own) */
    else if (d->state == GLOS_DEVS_OK)
        snprintf(out, room, "%s", keeper_word(d->keeper));
    else if (d->state == GLOS_DEVS_NO_DRIVER)
        snprintf(out, room, "%s", d->keeper == GLOS_KEEPER_QUIET ? GUI_T("no driver, kept quiet") : GUI_T("no driver"));
    else if (d->state == GLOS_DEVS_FAILED && d->driver[0])
        snprintf(out, room, GUI_T("%s failed"), d->driver);
    else if (d->state == GLOS_DEVS_FAILED)
        snprintf(out, room, "%s", GUI_T("failed"));
    else if (d->state == GLOS_DEVS_OFF)
        snprintf(out, room, "%s", GUI_T("turned off"));
    else
        snprintf(out, room, GUI_T("state %u"), d->state);
}

/* A parallel port's text, from its printer: "LPT1 (378h): ready, printing". */
static void port_text(const struct glos_sys_printer *l, char *t, size_t room)
{
    char words[64];
    gui_printer_state(l->port, words, sizeof words);
    snprintf(t, room, "LPT%u (%Xh): %s%s", l->port, l->io, words, l->printing ? GUI_T(", printing") : "");
}

static struct gui_node *kind_node(int k, size_t chosen, struct gui_node **keep)
{
    struct gui_node *g = gui_tree_add(tree, NULL, GUI_T(kinds[k].title), gui_icon(kinds[k].icon, 0),
                                      (void *)(size_t)(KEY_KIND + k), 1);
    if (chosen == KEY_KIND + (size_t)k)
        *keep = g;
    if (!(said & 1u << k)) {
        said |= 1u << k;
        printf("MONITOR has kind %s\n", kinds[k].title);
    }
    return g;
}

/* (U7) A drive's line: "E: USB stick, 7.4 GB"; one unmounted: "USB stick (not mounted), 3.7 GB". */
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

/* (U7) Device i's drives, under its node n; the one chosen (by its key) kept. 1 if it has any. */
static int drive_nodes(int i, struct gui_node *n, size_t chosen, struct gui_node **keep)
{
    int k, any = 0;
    for (k = 0; k < drives.n; k++)
        if (drives.d[k].device[0] && !strcmp(drives.d[k].device, dev[i].id)) {
            char t[80];
            struct gui_node *c;
            drive_label(&drives.d[k], t, sizeof t);
            c = gui_tree_add(tree, n, t, gui_icon(drives.d[k].kind == GLOS_DRIVE_CD ? "drive-cd" : "drive", 0),
                             (void *)(size_t)(KEY_DRIVE + k), 0);
            if (chosen == KEY_DRIVE + (size_t)k)
                *keep = c;
            any = 1;
        }
    return any;
}

/* Device i's node: its name, who serves it, its interrupt and first port ("Matrox G400: GLOS's mga, IRQ 9"); a
   parallel port's, its printer's state. */
static void dev_text(int i, char *t, size_t room)
{
    const struct glos_sys_device *d = &dev[i];
    char w[48], r[32];
    if (lpt_of[i] >= 0) {
        port_text(&lpt[lpt_of[i]], t, room);
        return;
    }
    who(d, w, sizeof w);
    r[0] = 0;
    if (d->irq != 0xFF && d->io)
        snprintf(r, sizeof r, GUI_T(", IRQ %u, %Xh"), d->irq, d->io);
    else if (d->irq != 0xFF)
        snprintf(r, sizeof r, GUI_T(", IRQ %u"), d->irq);
    else if (d->io)
        snprintf(r, sizeof r, ", %Xh", d->io);
    snprintf(t, room, "%s: %s%s%s", label[i], w, r, (d->flags & GLOS_DEVF_LISTED) && d->state != GLOS_DEVS_OFF
             ? GUI_T(", off from the next start") : "");       /* (2.40: [devices] off names it now) */
}

/* (2.36) DEVICE_LIST's record with that id (USB_LIST's ids are its), or -1. */
static int dev_with(const char *id)
{
    int i;
    for (i = 0; i < ndev; i++)
        if (!strcmp(dev[i].id, id))
            return i;
    return -1;
}

#define OPEN_MAX (16 + USBT_MAX)
static struct gui_node *open[OPEN_MAX];         /* nodes to open once those above them are, in that order */
static int nopen;
static unsigned char placed[USBT_MAX];          /* (2.36) USB_LIST's records in the tree */

/* (2.36) Under node n, the hubs and devices on `parent` (a controller's id or a hub's), in their ports' order, each
   named with who serves it, and those on a hub under it (USB's tiers, seven at most); the one chosen kept (by its
   key, or its device's id). A device's drives under it (U7). */
static void usb_nodes(struct gui_node *n, const char *parent, size_t chosen, const char *chosen_id,
                      struct gui_node **keep, int depth)
{
    int kids[USBT_MAX], w_kids[1], nk = usbt_children(&usb, parent, kids, USBT_MAX), j;
    for (j = 0; j < nk; j++) {
        const struct glos_sys_usb *u = &usb.r[kids[j]];
        int i = dev_with(u->id), opened = 0;
        size_t key = i >= 0 ? KEY_DEV + (size_t)i : KEY_USB + (size_t)kids[j];
        struct gui_node *c;
        char t[160], w[48];
        if (placed[kids[j]])
            continue;
        placed[kids[j]] = 1;
        usbt_who(u, w, sizeof w);
        snprintf(t, sizeof t, "%s: %s", usb.label[kids[j]], w);
        c = gui_tree_add(tree, n, t, icon_of(K_USB, mark_of(u->state)), (void *)key, 0);
        if (chosen_id[0] && !strcmp(u->id, chosen_id))     /* (by its id: the places may have changed) */
            *keep = c;
        if (depth < 7 && nopen < OPEN_MAX && usbt_children(&usb, u->id, w_kids, 1))
            open[nopen++] = c, opened = 1;      /* (a hub with devices on it: open, as its controller is) */
        if (depth < 7)
            usb_nodes(c, u->id, chosen, chosen_id, keep, depth + 1);
        if (i >= 0 && drive_nodes(i, c, chosen, keep) && !opened && nopen < OPEN_MAX)
            open[nopen++] = c;
    }
}

/* (2.36) The USB kind's top: each controller USB_LIST has (DEVICE_LIST's record for it, named as any PCI function),
   the devices under it; a controller DEVICE_LIST hasn't by its kind and place; any device no controller has, at the
   top; DEVICE_LIST's USB records USB_LIST hasn't (a controller GLOS doesn't drive) as before. */
static int usb_tree(struct gui_node **g, size_t chosen, const char *chosen_id, struct gui_node **keep)
{
    int i, k, any = 0;
    char t[200];
    memset(placed, 0, sizeof placed);
    for (k = 0; k < usb.n; k++) {
        const struct glos_sys_usb *u = &usb.r[k];
        struct gui_node *n;
        size_t key;
        if (u->kind != GLOS_USBR_CONTROLLER)
            continue;
        if (!*g)
            *g = kind_node(K_USB, chosen, keep);
        placed[k] = 1;
        if ((i = dev_with(u->id)) >= 0) {
            dev_text(i, t, sizeof t);
            key = KEY_DEV + (size_t)i;
        } else {
            snprintf(t, sizeof t, GUI_T("USB controller (%s) %s: GLOS's %s"), usbt_hc_word(u->hc), u->id, u->is);
            key = KEY_USB + (size_t)k;
        }
        n = gui_tree_add(tree, *g, t, icon_of(K_USB, i >= 0 ? mark_of(dev[i].state) : M_NONE), (void *)key, 0);
        if (chosen_id[0] && !strcmp(u->id, chosen_id))
            *keep = n;
        if (nopen < OPEN_MAX)
            open[nopen++] = n;
        usb_nodes(n, u->id, chosen, chosen_id, keep, 1);
        any = 1;
    }
    for (k = 0; k < usb.n; k++)                 /* (a device whose parent isn't in the list: at the top) */
        if (!placed[k] && usb.r[k].kind == GLOS_USBR_DEVICE) {
            if (!*g)
                *g = kind_node(K_USB, chosen, keep);
            usb_nodes(*g, usb.r[k].parent, chosen, chosen_id, keep, 1);
            any = 1;
        }
    return any;
}

static void build(size_t chosen, const char *chosen_id)
{
    struct gui_node *g, *n, *keep = NULL;
    char t[200];
    int k, i, j, used[3] = { 0, 0, 0 };
    gui_tree_clear(tree, NULL);
    for (k = 0; k < NKINDS; k++) {
        nopen = 0;
        g = NULL;
        if (k == K_USB && usb.known)            /* (2.36: USB_LIST's tree first) */
            usb_tree(&g, chosen, chosen_id, &keep);
        for (i = 0; i < ndev; i++) {
            const struct glos_sys_device *d = &dev[i];
            if (kind_of(d->kind) != k)
                continue;
            if (k == K_USB && usb.known && usbt_find(&usb, d->id) >= 0)
                continue;                       /* (in USB_LIST's tree, above) */
            if (!g)
                g = kind_node(k, chosen, &keep);
            if (lpt_of[i] >= 0)                 /* (a parallel port: its printer's state) */
                used[lpt_of[i]] = 1;
            dev_text(i, t, sizeof t);
            n = gui_tree_add(tree, g, t, icon_of(k, mark_of(d->state)), (void *)(size_t)(KEY_DEV + i), 0);
            if (chosen_id[0] && !strcmp(d->id, chosen_id))
                keep = n;
            if (drive_nodes(i, n, chosen, &keep) && nopen < OPEN_MAX)       /* (U7: its drives under it, open) */
                open[nopen++] = n;
        }
        if (k == K_PARALLEL)                    /* (the ports PRINTERS has and DEVICE_LIST hasn't) */
            for (j = 0; j < nlpt; j++) {
                if (used[j])
                    continue;
                if (!g)
                    g = kind_node(k, chosen, &keep);
                port_text(&lpt[j], t, sizeof t);
                n = gui_tree_add(tree, g, t, icon_of(k, M_NONE), (void *)(size_t)(KEY_PORT + lpt[j].port), 0);
                if (KEY_PORT + lpt[j].port == chosen)
                    keep = n;
            }
        if (g)
            gui_tree_expand(tree, g, 1);
        for (j = 0; j < nopen; j++)             /* (once its kind is open: a node is opened only in sight) */
            gui_tree_expand(tree, open[j], 1);
    }
    if (keep)
        gui_tree_set(tree, keep);
}

/* ---- what the chosen one is */

/* A printer's lines: its registers, its state, who holds it. */
static void port_info(const struct glos_sys_printer *l, char t[INFO][200])
{
    char words[64];
    gui_printer_state(l->port, words, sizeof words);
    snprintf(t[0], sizeof t[0], GUI_T("LPT%u, its registers at %Xh"), l->port, l->io);
    snprintf(t[1], sizeof t[1], GUI_T("Its printer: %s (status %02Xh)"), words, l->status);
    snprintf(t[2], sizeof t[2], "%s", !strcmp(l->holder, "plip") ? GUI_T("GLOS's PLIP network has its lines.")
             : l->printing ? GUI_T("A program is printing on it.") : GUI_T("Nobody is printing on it."));
}

/* A device's lines: where it is and what; who serves it, in words; its interrupt, ports and numbers. With 2.40's
   records: what it is on; why it isn't working or is off, in a sentence of its own; every range and DMA channel; its
   numbers, or what feeds the game port; what [devices] off does with it. */
static void device_info(int i, char t[INFO][200])
{
    const struct glos_sys_device *d = &dev[i];
    const struct glos_sys_pci *p = d->pci != 0xFFFF ? pci_at(d->pci) : NULL;
    const char *kind = GUI_T(kinds[kind_of(d->kind)].title);
    char why[120];
    size_t m;
    int j;
    if (d->pci != 0xFFFF)
        snprintf(t[0], sizeof t[0], GUI_T("PCI %02x:%02x.%u, %s: %s"), d->pci >> 8 & 255, d->pci >> 3 & 31, d->pci & 7,
                 kind, label[i]);
    else
        snprintf(t[0], sizeof t[0], "%s, %s: %s", d->id, kind, label[i]);
    m = strlen(t[0]);
    if (has40 > 0 && d->parent[0] && m < sizeof t[0]) {        /* (2.40: on a controller, a hub) */
        j = dev_with(d->parent);
        if (j >= 0)
            snprintf(t[0] + m, sizeof t[0] - m, GUI_T(", on %s (%s)"), label[j], d->parent);
        else
            snprintf(t[0] + m, sizeof t[0] - m, GUI_T(", on %s"), d->parent);
    }
    why[0] = 0;
    if (has40 > 0 && d->why[0])
        devname_why(d->why, why, sizeof why);
    if (d->state == GLOS_DEVS_OK && d->keeper == GLOS_KEEPER_GLOS && d->driver[0] && strcmp(d->driver, "glos"))
        snprintf(t[1], sizeof t[1], GUI_T("Working: GLOS's %s driver (%s) has it."), devname_driver(d->driver), d->driver);
    else if (d->state == GLOS_DEVS_OK && d->keeper == GLOS_KEEPER_GLOS)
        snprintf(t[1], sizeof t[1], "%s", GUI_T("Working: GLOS has it."));
    else if (d->state == GLOS_DEVS_OK)
        snprintf(t[1], sizeof t[1], "%s", GUI_T("Left to DOS, as the BIOS set it up."));
    else if (d->state == GLOS_DEVS_NO_DRIVER)
        snprintf(t[1], sizeof t[1], "%s", d->keeper == GLOS_KEEPER_QUIET
                 ? GUI_T("No driver: nobody drives it, and GLOS keeps its interrupts off.")
                 : GUI_T("No driver: nothing serves it."));
    else if (d->state == GLOS_DEVS_FAILED && why[0] && d->driver[0])   /* (2.40: why, in its own sentence below) */
        snprintf(t[1], sizeof t[1], GUI_T("Not working: GLOS's %s driver refused it."), devname_driver(d->driver));
    else if (d->state == GLOS_DEVS_FAILED && why[0])
        snprintf(t[1], sizeof t[1], "%s", GUI_T("Not working: its driver refused it."));
    else if (d->state == GLOS_DEVS_FAILED && d->driver[0])
        snprintf(t[1], sizeof t[1], GUI_T("Not working: GLOS's %s driver refused it, or it stopped answering (GLOS's log "
                 "says why)."), devname_driver(d->driver));
    else if (d->state == GLOS_DEVS_FAILED)
        snprintf(t[1], sizeof t[1], "%s", GUI_T("Not working: its driver refused it, or it stopped answering (GLOS's log "
                 "says why)."));
    else if (d->state == GLOS_DEVS_OFF && (!why[0] || !strcmp(d->why, "setting"))) {
        why[0] = 0;                             /* (the setting's word: this sentence says it) */
        snprintf(t[1], sizeof t[1], "%s", GUI_T("Turned off by a setting ([devices] off): GLOS leaves it to DOS."));
    } else if (d->state == GLOS_DEVS_OFF)
        snprintf(t[1], sizeof t[1], "%s", GUI_T("Turned off: GLOS leaves it to DOS."));
    else
        snprintf(t[1], sizeof t[1], GUI_T("In a state this Monitor doesn't know (%u)."), d->state);
    m = strlen(t[1]);
    if (why[0] && m < sizeof t[1])
        snprintf(t[1] + m, sizeof t[1] - m, " %s", why);
    if (has40 > 0) {                            /* (2.40: every range; the numbers on a line of their own) */
        const char *w = NULL;
        devname_resources(d, t[2], sizeof t[2], NULL, 0);
        if (p)
            snprintf(t[3], sizeof t[3], GUI_T("Vendor %04x, device %04x; class %02x, subclass %02x, interface %02x"),
                     p->vendor, p->device, p->class_code, p->subclass, p->progif);
        else if (d->kind == GLOS_DEV_GAMEPORT && (d->source[0] || !strcmp(d->driver, "vjoy"))) {
            int k = usb.known && d->source[0] ? usbt_find(&usb, d->source) : -1;
            char src[160];
            devname_source(d->source, k >= 0 ? usb.label[k] : NULL, src, sizeof src);
            snprintf(t[3], sizeof t[3], GUI_T("Fed by: %s"), src);
        }
        if ((d->flags & GLOS_DEVF_LISTED) && d->state == GLOS_DEVS_OFF)
            w = GUI_T("[devices] off names it: it stays DOS's from GLOS's next start too.");
        else if (d->flags & GLOS_DEVF_LISTED)
            w = GUI_T("Off from GLOS's next start: [devices] off names it.");
        else if ((d->flags & GLOS_DEVF_CAN_OFF) && d->state == GLOS_DEVS_OFF && !d->why[0])
            w = GUI_T("GLOS has it again from its next start: [devices] off no longer names it.");
        else if (d->flags & GLOS_DEVF_CAN_OFF)
            w = GUI_T("The Control Panel's Devices page can leave it to DOS ([devices] off).");
        snprintf(t[4], sizeof t[4], "%s", w ? w : "");
        return;
    }
    if (d->irq != 0xFF)
        m = (size_t)snprintf(t[2], sizeof t[2], GUI_T("IRQ %u"), d->irq);
    else
        m = (size_t)snprintf(t[2], sizeof t[2], "%s", GUI_T("No IRQ"));
    if (d->io && m < sizeof t[2])
        m += (size_t)snprintf(t[2] + m, sizeof t[2] - m, GUI_T("; its ports from %Xh"), d->io);
    if (p && m < sizeof t[2])
        snprintf(t[2] + m, sizeof t[2] - m, GUI_T("; vendor %04x, device %04x; class %02x, subclass %02x, interface %02x"),
                 p->vendor, p->device, p->class_code, p->subclass, p->progif);
}

/* (2.36) USB_LIST's device k in words: its name and where it is; what serves it, its counts, its drive or COM port;
   its numbers and class. A controller: as any device, its kind and ports said too. */
static void usb_info(int k, char t[INFO][200])
{
    const struct glos_sys_usb *u = &usb.r[k];
    char a[160], b[100];
    size_t m;
    if (u->kind == GLOS_USBR_CONTROLLER) {
        snprintf(t[0], sizeof t[0], GUI_T("USB controller (%s), %u ports, at %s"), usbt_hc_word(u->hc), u->ports, u->id);
        snprintf(t[1], sizeof t[1], GUI_T("Working: GLOS's %s driver (%s) has it."), devname_driver(u->is), u->is);
        snprintf(t[2], sizeof t[2], GUI_T("Vendor %04x, device %04x"), u->vendor, u->product);
        return;
    }
    usbt_where(&usb, k, a, sizeof a);
    if (usbt_iface(u) >= 0) {                   /* ("Interface 1 of ...": its name is its place) */
        a[0] = (char)(a[0] >= 'a' && a[0] <= 'z' ? a[0] - 'a' + 'A' : a[0]);
        snprintf(t[0], sizeof t[0], "%s", a);
    } else {
        snprintf(t[0], sizeof t[0], "%s: %s", usb.label[k], a);
    }
    usbt_what(u, t[1], sizeof t[1]);
    usbt_counts(u, b, sizeof b);
    m = strlen(t[1]);
    if (b[0] && m < sizeof t[1])
        snprintf(t[1] + m, sizeof t[1] - m, " %s.", b);
    usbt_ids(u, t[2], sizeof t[2]);
    usbt_class(u, a, sizeof a);
    m = strlen(t[2]);
    if (m < sizeof t[2])
        snprintf(t[2] + m, sizeof t[2] - m, "; %s", a);
}

static void show_info(void)
{
    size_t key = (size_t)gui_node_user(gui_tree_get(tree));
    char t[INFO][200];
    int i, k;
    for (i = 0; i < INFO; i++)
        t[i][0] = 0;
    if (key >= KEY_DEV && key < KEY_DEV + (size_t)ndev) {
        i = (int)(key - KEY_DEV);
        k = usb.known && dev[i].kind == GLOS_DEV_USB ? usbt_find(&usb, dev[i].id) : -1;
        if (lpt_of[i] >= 0)
            port_info(&lpt[lpt_of[i]], t);
        else if (k >= 0 && usb.r[k].kind == GLOS_USBR_DEVICE)
            usb_info(k, t);                     /* (2.36: USB_LIST's words for it) */
        else
            device_info(i, t);
        if (k >= 0 && usb.r[k].kind == GLOS_USBR_CONTROLLER) {      /* (its kind and ports, too) */
            size_t m = strlen(t[0]);
            if (m < sizeof t[0])
                snprintf(t[0] + m, sizeof t[0] - m, GUI_T(" (%s, %u ports)"), usbt_hc_word(usb.r[k].hc), usb.r[k].ports);
        }
    } else if (key >= KEY_USB && key < KEY_USB + (size_t)usb.n) {
        usb_info((int)(key - KEY_USB), t);
    } else if (key > KEY_PORT && key <= KEY_PORT + 3) {
        for (i = 0; i < nlpt && KEY_PORT + lpt[i].port != key; i++)
            ;
        if (i < nlpt)
            port_info(&lpt[i], t);
    } else if (key >= KEY_DRIVE && key < KEY_DRIVE + (size_t)drives.n) {  /* (U7) a drive: what, on what */
        const struct glos_sys_drive *r = &drives.d[key - KEY_DRIVE];
        char a[120], name[48];
        drv_name(r, name, sizeof name);
        drv_about(r, a, sizeof a);
        snprintf(t[0], sizeof t[0], GUI_T("%s, on %s"), name, r->device);
        snprintf(t[1], sizeof t[1], "%s", a);
        snprintf(t[2], sizeof t[2], "%s%s%s", r->flags & GLOS_DRVS_REMOVABLE ? GUI_T("Its disk can be taken out")
                 : GUI_T("Fixed"), r->flags & GLOS_DRVS_EJECTABLE ? GUI_T("; Eject tells the device too") : "",
                 r->flags & GLOS_DRVS_DIRTY ? GUI_T("; writes still going out") : "");
    } else if (key >= KEY_KIND && key < KEY_KIND + NKINDS) {      /* a kind: how many, who keeps them, the problems */
        int k = (int)(key - KEY_KIND), of = 0, by[4] = { 0, 0, 0, 0 }, bad = 0, j;
        for (i = 0; i < ndev; i++)
            if (kind_of(dev[i].kind) == k) {
                of++;
                by[dev[i].keeper < 3 ? dev[i].keeper : 3]++;
                bad += mark_of(dev[i].state) != M_NONE;
            }
        if (k == K_PARALLEL)
            for (j = 0; j < nlpt; j++) {
                for (i = 0; i < ndev && lpt_of[i] != j; i++)
                    ;
                of += i == ndev;
            }
        snprintf(t[0], sizeof t[0], of == 1 ? GUI_T("%s: %d device") : GUI_T("%s: %d devices"), GUI_T(kinds[k].title), of);
        snprintf(t[1], sizeof t[1], GUI_T("Kept by GLOS: %d. Left to DOS: %d. Quiet: %d."), by[GLOS_KEEPER_GLOS],
                 by[GLOS_KEEPER_DOS], by[GLOS_KEEPER_QUIET]);
        if (bad)
            snprintf(t[2], sizeof t[2], GUI_T("With a problem (marked): %d."), bad);
    } else {
        snprintf(t[0], sizeof t[0], "%s", ndev || nlpt ? GUI_T("Choose a device to see what it is and who keeps it.")
                                                     : GUI_T("GLOS lists no devices."));
    }
    for (i = 0; i < INFO; i++)
        if (strcmp(gui_get_text(info[i]), t[i]))
            gui_set_text(info[i], t[i]);
}

static void chosen(struct gui_widget *w, int what)
{
    (void)w;
    if (what == GUI_ON_SELECT)
        show_info();
}

/* A parallel port's printer: PRINTERS' record with its registers, or its number (lptN); -1 none. */
static int printer_of(const struct glos_sys_device *d)
{
    int j;
    if (d->kind != GLOS_DEV_PARALLEL)
        return -1;
    for (j = 0; j < nlpt; j++)
        if ((d->io && d->io == lpt[j].io) || (!strncmp(d->id, "lpt", 3) && (unsigned)atoi(d->id + 3) == lpt[j].port))
            return j;
    return -1;
}

void devices_poll(int now)
{
    char s[sizeof sig], id[16] = "";
    unsigned at = glos_ticks();
    size_t n = 0, key;
    int i, k;
    if (!now && polled && at - polled < 2000)
        return;
    polled = at ? at : 1;
    key = (size_t)gui_node_user(gui_tree_get(tree));    /* (the one chosen, by the devices as they were) */
    if (key >= KEY_DEV && key < KEY_DEV + (size_t)ndev)
        snprintf(id, sizeof id, "%s", dev[key - KEY_DEV].id);
    else if (key >= KEY_USB && key < KEY_USB + (size_t)usb.n)
        snprintf(id, sizeof id, "%s", usb.r[key - KEY_USB].id), key = 0;
    ndev = mon_records(GLOS_STAT_DEVICE_LIST, dev, sizeof dev[0], DEV_MAX);
    for (i = 0, k = 0; i < ndev && !k; i++)     /* (2.40: its details there; the two lines more under the tree) */
        k = MON_HAS(struct glos_sys_device, &dev[i], source);
    if (ndev && k != has40) {
        has40 = k;
        for (i = 3; i < INFO; i++)
            gui_visible(info[i], k);
    }
    npci = mon_records(GLOS_STAT_PCI, pci, sizeof pci[0], PCI_MAX);
    nlpt = mon_records(GLOS_STAT_PRINTERS, lpt, sizeof lpt[0], 3);
    s[0] = 0;
    for (i = 0; i < ndev && n + 128 < sizeof s; i++) {
        struct glos_sys_device *d = &dev[i];
        d->id[sizeof d->id - 1] = d->name[sizeof d->name - 1] = d->driver[sizeof d->driver - 1] = 0;
        d->why[sizeof d->why - 1] = d->parent[sizeof d->parent - 1] = d->source[sizeof d->source - 1] = 0;
        n += (size_t)snprintf(s + n, sizeof s - n, "%s:%u:%u:%u:%x:%x:%x:%s:%s;", d->id, d->kind, d->state, d->keeper,
                              d->irq, d->io, d->pci, d->driver, d->name);
        n += (size_t)snprintf(s + n, sizeof s - n, "%s:%x:%s:%s;", d->why, d->flags, d->parent, d->source);
                                                /* (2.40's: [devices] off's mark in the tree follows the flags) */
    }
    for (i = 0; i < npci && n + 24 < sizeof s; i++)
        n += (size_t)snprintf(s + n, sizeof s - n, "%02x%02x%x%04x%04x%02x%02x%02x;", pci[i].bus, pci[i].dev,
                              pci[i].fn, pci[i].vendor, pci[i].device, pci[i].class_code, pci[i].subclass, pci[i].progif);
    for (i = 0; i < nlpt && n + 40 < sizeof s; i++) {
        lpt[i].holder[sizeof lpt[i].holder - 1] = 0;
        n += (size_t)snprintf(s + n, sizeof s - n, "%u:%u:%u:%u:%.11s;", lpt[i].port, lpt[i].io, lpt[i].state,
                              lpt[i].printing, lpt[i].holder);
    }
    drv_read(&drives);                          /* (U7: the drives as well; their lines change the tree) */
    for (i = 0; i < drives.n && n + 64 < sizeof s; i++) {
        char t[80];
        drive_label(&drives.d[i], t, sizeof t);
        n += (size_t)snprintf(s + n, sizeof s - n, "%.15s:%s;", drives.d[i].device, t);
    }
    if (usbt_read(&usb) >= 0 && usb.looked) {   /* (2.36: USB's tree; its new devices' names looked up) */
        printf("MONITOR devices usb-names=%d of %d\n", usb.found, usb.looked);
        fflush(stdout);
    }
    for (i = 0; i < usb.n && n + 160 < sizeof s; i++) {
        const struct glos_sys_usb *u = &usb.r[i];
        n += (size_t)snprintf(s + n, sizeof s - n, "%s<%s:%u:%u:%s:%s:%u:%u;", u->id, u->parent, u->port, u->state,
                              u->is, u->drive, u->com, u->ports);
        n += (size_t)snprintf(s + n, sizeof s - n, "%.95s;", usb.label[i]);
    }
    if (strcmp(s, sig)) {                       /* (what is there changed: the tree again) */
        strcpy(sig, s);
        find_names();
        for (i = 0; i < ndev; i++) {
            name_device(i);
            lpt_of[i] = printer_of(&dev[i]);
        }
        build(key, id);
        printf("MONITOR devices %d pci=%d ports=%d\n", ndev, npci, nlpt);
        if (usb.known)
            printf("MONITOR devices usb=%d\n", usb.n);
        fflush(stdout);
    }
    show_info();
}

void devices_page(struct gui_widget *page)
{
    int i;
    tree = gui_tree(page);
    gui_on(tree, chosen, 0);
    for (i = 0; i < INFO; i++)
        info[i] = gui_label(page, "");
    for (i = 3; i < INFO; i++)                  /* (shown once DEVICE_LIST's records have 2.40's details) */
        gui_visible(info[i], 0);
    sig[0] = 1, sig[1] = 0;                     /* (nothing seen: the first look makes the tree) */
}
