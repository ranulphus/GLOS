/* MONITOR's Devices page (docs/v1/apps/task-manager.md, "Devices"): the PCI functions (SYS's STAT PCI, a struct
 * glos_sys_pci each) under their kinds, each with its vendor's and device's numbers, its interrupt and who keeps it
 * (D70: one of GLOS's drivers, DOS, or nobody: quiet); and the parallel ports (STAT PRINTERS, API 2.25) with what
 * their printers say and who holds them. What the chosen one is, in words, under the tree.
 *
 * The PCI's classes are named from a small table here: no list of vendors (the Control Panel's Devices page names
 * the cards, from PCIIDS.DAT). Read again every two seconds while the page shows; the tree is made again only when
 * something in it changed, the one chosen kept.
 *
 * USB's devices, the sound chip, the network card and its address and the game port wait for SYS's structured
 * kinds for them (the plan's "As built").
 *
 * "MONITOR devices ..." and "MONITOR has class ..." lines on stdout (the suite's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "monitor.h"

#define PCI_MAX 64
#define KEY_PORT 0x10000                /* (a node's key: 1 + bus:dev.fn's number for a PCI function, this + n for
                                           LPTn, ... */
#define KEY_KIND 0x20000                /* ... this + k for kind k's node (NKINDS: the ports') */

static struct glos_sys_pci pci[PCI_MAX];
static struct glos_sys_printer lpt[3];
static int npci, nlpt;
static struct gui_widget *tree, *info[3];
static char sig[PCI_MAX * 24 + 3 * 40];
static unsigned polled;
static unsigned said;                   /* the kinds it has said it saw (stdout, for the suite): a bit each */

/* The kinds the functions are listed under, by their class (the PCI's base class); the last has the rest. */
static const struct { unsigned char cls; const char *title, *icon; } kinds[] = {
    { 0x03, GUI_N("Display"), "display" }, { 0x02, GUI_N("Network"), "network" },
    { 0x04, GUI_N("Sound and video"), "sound" }, { 0x0C, GUI_N("USB and other buses"), "computer" },
    { 0x01, GUI_N("Storage"), "drive" }, { 0x07, GUI_N("Communication"), "printer" },
    { 0x09, GUI_N("Input"), "keyboard" }, { 0x08, GUI_N("System"), "settings" },
    { 0x06, GUI_N("Bridges"), "settings" }, { 0xFF, GUI_N("Other"), "question" } };
#define NKINDS (int)(sizeof kinds / sizeof kinds[0])

static int kind_of(const struct glos_sys_pci *p)
{
    int k;
    for (k = 0; k < NKINDS - 1 && kinds[k].cls != p->class_code; k++)
        ;
    return k;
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

static const char *keeper_word(unsigned k)
{
    return k == GLOS_KEEPER_GLOS ? "GLOS" : k == GLOS_KEEPER_DOS ? "DOS" : k == GLOS_KEEPER_QUIET ? GUI_T("quiet") : "?";
}

/* ---- the tree */

static size_t key_of(const struct glos_sys_pci *p) { return 1 + ((size_t)p->bus << 8 | (size_t)p->dev << 3 | p->fn); }

static void build(void)
{
    struct gui_node *g, *n, *keep = NULL;
    size_t chosen = (size_t)gui_node_user(gui_tree_get(tree));
    char t[160], c[48], irq[16];
    int k, i;
    gui_tree_clear(tree, NULL);
    for (k = 0; k < NKINDS; k++) {
        for (g = NULL, i = 0; i < npci; i++) {
            const struct glos_sys_pci *p = &pci[i];
            if (kind_of(p) != k)
                continue;
            if (!g) {
                g = gui_tree_add(tree, NULL, GUI_T(kinds[k].title), gui_icon(kinds[k].icon, 0),
                                 (void *)(size_t)(KEY_KIND + k), 1);
                if (chosen == KEY_KIND + (size_t)k)
                    keep = g;
                if (!(said & 1u << k)) {
                    said |= 1u << k;
                    printf("MONITOR has class %s\n", kinds[k].title);
                }
            }
            class_name(p, c, sizeof c);
            if (p->irq && p->irq != 0xFF)         /* (FFh: none; 0, the timer's, is no PCI line's either) */
                snprintf(irq, sizeof irq, GUI_T("IRQ %u"), p->irq);
            else
                snprintf(irq, sizeof irq, "%s", GUI_T("no IRQ"));
            snprintf(t, sizeof t, "%s, %04x:%04x, %s: %s", c, p->vendor, p->device, irq, keeper_word(p->keeper));
            n = gui_tree_add(tree, g, t, NULL, (void *)key_of(p), 0);
            if (key_of(p) == chosen)
                keep = n;
        }
        if (g)
            gui_tree_expand(tree, g, 1);
    }
    if (nlpt) {
        g = gui_tree_add(tree, NULL, GUI_T("Parallel ports"), gui_icon("printer", 0), (void *)(size_t)(KEY_KIND + NKINDS), 1);
        if (chosen == KEY_KIND + NKINDS)
            keep = g;
        for (i = 0; i < nlpt; i++) {
            char words[64];
            gui_printer_state(lpt[i].port, words, sizeof words);
            snprintf(t, sizeof t, "LPT%u (%Xh): %s%s", lpt[i].port, lpt[i].io, words,
                     lpt[i].printing ? GUI_T(", printing") : "");
            n = gui_tree_add(tree, g, t, NULL, (void *)(size_t)(KEY_PORT + lpt[i].port), 0);
            if (KEY_PORT + lpt[i].port == chosen)
                keep = n;
        }
        gui_tree_expand(tree, g, 1);
    }
    if (keep)
        gui_tree_set(tree, keep);
}

/* What the one chosen is, in words, under the tree. */
static void show_info(void)
{
    size_t key = (size_t)gui_node_user(gui_tree_get(tree));
    char t[3][160], c[48];
    int i;
    for (i = 0; i < 3; i++)
        t[i][0] = 0;
    for (i = 0; i < npci && key_of(&pci[i]) != key; i++)
        ;
    if (key && i < npci) {
        const struct glos_sys_pci *p = &pci[i];
        class_name(p, c, sizeof c);
        snprintf(t[0], sizeof t[0], GUI_T("PCI %02x:%02x.%u: %s"), p->bus, p->dev, p->fn, c);
        snprintf(t[1], sizeof t[1], GUI_T("Vendor %04x, device %04x; class %02x, subclass %02x, interface %02x"),
                 p->vendor, p->device, p->class_code, p->subclass, p->progif);
        snprintf(t[2], sizeof t[2], "%s%s", p->keeper == GLOS_KEEPER_GLOS ? GUI_T("Kept by GLOS: one of its drivers has it")
                 : p->keeper == GLOS_KEEPER_QUIET ? GUI_T("Quiet: nobody drives it, its interrupts kept off")
                 : GUI_T("Left to DOS, as the BIOS set it up"), ".");
        if (p->irq && p->irq != 0xFF) {
            size_t n = strlen(t[2]) - 1;
            snprintf(t[2] + n, sizeof t[2] - n, GUI_T("; its interrupt IRQ %u."), p->irq);
        }
    } else if (key > KEY_PORT && key <= KEY_PORT + 3) {
        for (i = 0; i < nlpt && KEY_PORT + lpt[i].port != key; i++)
            ;
        if (i < nlpt) {
            const struct glos_sys_printer *l = &lpt[i];
            char words[64];
            gui_printer_state(l->port, words, sizeof words);
            snprintf(t[0], sizeof t[0], GUI_T("LPT%u, its registers at %Xh"), l->port, l->io);
            snprintf(t[1], sizeof t[1], GUI_T("Its printer: %s (status %02Xh)"), words, l->status);
            snprintf(t[2], sizeof t[2], "%s", !strcmp(l->holder, "plip") ? GUI_T("GLOS's PLIP network has its lines.")
                     : l->printing ? GUI_T("A program is printing on it.") : GUI_T("Nobody is printing on it."));
        }
    } else if (key >= KEY_KIND && key < KEY_KIND + NKINDS) {      /* a kind: how many, and who keeps them */
        int k = (int)(key - KEY_KIND), of = 0, by[3] = { 0, 0, 0 };
        for (i = 0; i < npci; i++)
            if (kind_of(&pci[i]) == k) {
                of++;
                by[pci[i].keeper < 3 ? pci[i].keeper : GLOS_KEEPER_DOS]++;
            }
        snprintf(t[0], sizeof t[0], of == 1 ? GUI_T("%s: %d PCI function") : GUI_T("%s: %d PCI functions"),
                 GUI_T(kinds[k].title), of);
        snprintf(t[1], sizeof t[1], GUI_T("Kept by GLOS: %d. Left to DOS: %d. Quiet: %d."), by[GLOS_KEEPER_GLOS],
                 by[GLOS_KEEPER_DOS], by[GLOS_KEEPER_QUIET]);
    } else if (key == KEY_KIND + NKINDS) {
        snprintf(t[0], sizeof t[0], nlpt == 1 ? GUI_T("%d parallel port") : GUI_T("%d parallel ports"), nlpt);
    } else {
        snprintf(t[0], sizeof t[0], "%s", npci || nlpt ? GUI_T("Choose a device to see what it is and who keeps it.")
                                                     : GUI_T("GLOS lists no PCI devices and no parallel ports."));
    }
    for (i = 0; i < 3; i++)
        if (strcmp(gui_get_text(info[i]), t[i]))
            gui_set_text(info[i], t[i]);
}

static void chosen(struct gui_widget *w, int what)
{
    (void)w;
    if (what == GUI_ON_SELECT)
        show_info();
}

/* Records of a kind, each with its size first (a later GLOS's may be longer): as many as fit `room` of ours, each
   cut or zero-filled to our size. How many. */
static int records(unsigned kind, void *out, unsigned size, int room)
{
    static unsigned char raw[PCI_MAX * 32];
    unsigned length = 0, count = 0, off = 0, have;
    int n = 0;
    if (glos_sys_stat(kind, raw, sizeof raw, &length, &count) != 0 && count == 0)
        return 0;
    have = length < sizeof raw ? length : sizeof raw;
    while (n < room && (unsigned)n < count && off + 4 <= have) {
        unsigned s;
        memcpy(&s, raw + off, 4);
        if (s < 4 || off + s > have)
            break;
        memset((char *)out + (size_t)n * size, 0, size);
        memcpy((char *)out + (size_t)n * size, raw + off, s < size ? s : size);
        off += s;
        n++;
    }
    return n;
}

void devices_poll(int now)
{
    char s[sizeof sig];
    unsigned at = glos_ticks();
    size_t n = 0;
    int i;
    if (!now && polled && at - polled < 2000)
        return;
    polled = at ? at : 1;
    npci = records(GLOS_STAT_PCI, pci, sizeof pci[0], PCI_MAX);
    nlpt = records(GLOS_STAT_PRINTERS, lpt, sizeof lpt[0], 3);
    s[0] = 0;
    for (i = 0; i < npci && n + 24 < sizeof s; i++)
        n += (size_t)snprintf(s + n, sizeof s - n, "%02x%02x%x%04x%04x%02x%02x%02x%02x%u;", pci[i].bus, pci[i].dev,
                              pci[i].fn, pci[i].vendor, pci[i].device, pci[i].class_code, pci[i].subclass,
                              pci[i].progif, pci[i].irq, pci[i].keeper);
    for (i = 0; i < nlpt && n + 40 < sizeof s; i++)
        n += (size_t)snprintf(s + n, sizeof s - n, "%u:%u:%u:%u:%.11s;", lpt[i].port, lpt[i].io, lpt[i].state,
                              lpt[i].printing, lpt[i].holder);
    if (strcmp(s, sig)) {                       /* (what is there changed: the tree again) */
        strcpy(sig, s);
        build();
        printf("MONITOR devices pci=%d ports=%d\n", npci, nlpt);
        fflush(stdout);
    }
    show_info();
}

void devices_page(struct gui_widget *page)
{
    int i;
    tree = gui_tree(page);
    gui_on(tree, chosen, 0);
    for (i = 0; i < 3; i++)
        info[i] = gui_label(page, "");
    sig[0] = 1, sig[1] = 0;                     /* (nothing seen: the first look makes the tree) */
}
