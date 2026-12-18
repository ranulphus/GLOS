/* CONTROL: the settings that name a PCI card (2026-12-18): [display] card, a text of the class pciaddr (auto, or a
 * PCI address as glos pci lists it, BB:DD.F), and [net] card once GLOS's schema makes it a text of the class netcard
 * (auto, off, usb, or an address; while it is a choice of auto, off and usb it is a list, as every choice is:
 * control.c). Each is a combo box (control.c's setting_widget): typed into as its field was, checked as SET checks it
 * (parity plan V4: marked with the reason when wrong), bound to its setting as before (B4). Its list is the class's
 * words, then each PCI card of the setting's kind the PC has (SYS STAT's DEVICE_LIST, API 2.33: a display card; a
 * network card with a PCI place, a USB adapter, which has none, being the usb word's), by its address and its name,
 * "00:0b.0  Davicom DM9102 Fast Ethernet Controller": the list's own words for it, else PCIIDS.DAT's by STAT PCI's
 * numbers at its place (apps/shared/pciids.c's, as the Devices page names it). A card the setting doesn't name, turned
 * off by it, is listed all the same. Choosing one puts its address alone in the field (gui_combo_add_value), as the
 * file has it. The cards are read as the page is shown (control.c's tabs_on), never polled.
 *
 * "CONTROL cards [SECTION] KEY: auto 01:00.0 ..." on stdout as a list is made (the suites'). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <glos/config.h>

#include "control.h"
#include "../shared/pciids.h"

#define CARDS 16                        /* (a PC's display or network cards: a few) */
#define RECORDS 128                     /* (DEVICE_LIST's most: 128 records of GLOS's 96 bytes) */

static struct pci_name names[CARDS];    /* the cards' names, each looked up in PCIIDS.DAT once */
static int nnames;

static int class_is(const struct cfg_key *k, const char *cls)
{
    return k->type == CFG_TEXT && k->choices && !strcasecmp(k->choices, cls);
}

int cards_setting(const struct cfg_key *k)
{
    return class_is(k, "pciaddr") || class_is(k, "netcard");
}

static const struct pci_name *name_of(unsigned vendor, unsigned device)
{
    int i;
    for (i = 0; i < nnames; i++)
        if (names[i].vendor == vendor && names[i].device == device)
            return &names[i];
    return NULL;
}

/* Each card's numbers (STAT PCI's at its place): the ones not looked up yet, in one pass through PCIIDS.DAT. */
static void find_names(const struct glos_sys_pci *at[], int n)
{
    int i, more = 0;
    for (i = 0; i < n; i++)
        if (at[i] && !name_of(at[i]->vendor, at[i]->device) && nnames < CARDS) {
            memset(&names[nnames], 0, sizeof names[0]);
            names[nnames].vendor = at[i]->vendor, names[nnames].device = at[i]->device;
            nnames++, more = 1;
        }
    if (more)
        pciids_lookup_file(gui_open_beside("PCIIDS.DAT"), names, nnames);
}

void cards_fill(struct gui_widget *combo, const struct cfg_key *k, int devices)
{
    static const char *const words[] = { "auto", "off", "usb" };
    int net = class_is(k, "netcard"), any = !net && strcmp(k->section, "display"), nw = net ? 3 : 1, nd, np, i, j;
    int n = 0;
    unsigned kind = net ? GLOS_DEV_NET : GLOS_DEV_DISPLAY;
    struct glos_sys_device *dv;
    struct glos_sys_pci *pci;
    const struct glos_sys_pci *at[CARDS];
    const struct glos_sys_device *card[CARDS];
    char said[CARDS * 9 + 64];
    size_t m;
    gui_combo_clear(combo);
    m = (size_t)snprintf(said, sizeof said, "CONTROL cards [%s] %s:", k->section, k->key);
    for (i = 0; i < nw; i++) {                  /* (pciaddr's word: auto; netcard's: auto, off, usb) */
        gui_combo_add(combo, words[i]);
        m += (size_t)snprintf(said + m, sizeof said - m, " %s", words[i]);
    }
    if (!devices)
        return;
    dv = malloc(RECORDS * sizeof *dv);
    pci = malloc(RECORDS * sizeof *pci);
    nd = dv ? glos_sys_records(GLOS_STAT_DEVICE_LIST, dv, sizeof *dv, RECORDS) : 0;
    np = pci ? glos_sys_records(GLOS_STAT_PCI, pci, sizeof *pci, RECORDS) : 0;
    for (i = 0; i < nd && n < CARDS; i++) {     /* the cards of its kind with a PCI place (any PCI function's, for a
                                                   setting of addresses that isn't a display's or a network's) */
        if (dv[i].pci == 0xFFFF || (!any && dv[i].kind != kind))
            continue;
        dv[i].id[sizeof dv[i].id - 1] = dv[i].name[sizeof dv[i].name - 1] = 0;
        card[n] = &dv[i];
        for (j = 0, at[n] = NULL; j < np && !at[n]; j++)
            if (pci[j].bus == dv[i].pci >> 8 && pci[j].dev == (dv[i].pci >> 3 & 31) && pci[j].fn == (dv[i].pci & 7))
                at[n] = &pci[j];
        n++;
    }
    find_names(at, n);
    for (i = 0; i < n; i++) {
        const char *what = net ? GUI_T("Network card") : GUI_T("Display card");
        char label[160], name[128];
        if (card[i]->name[0])                   /* (its own words; else the list's name; else what it is, and its
                                                   numbers) */
            snprintf(name, sizeof name, "%s", GUI_T(card[i]->name));
        else if (at[i])
            pciids_label(name_of(at[i]->vendor, at[i]->device), what, at[i]->vendor, at[i]->device, name, sizeof name);
        else
            snprintf(name, sizeof name, "%s", what);
        snprintf(label, sizeof label, "%s  %s", card[i]->id, name);
        gui_combo_add_value(combo, label, card[i]->id);
        if (m < sizeof said)
            m += (size_t)snprintf(said + m, sizeof said - m, " %s", card[i]->id);
    }
    printf("%s\n", said);
    fflush(stdout);
    free(dv);
    free(pci);
}
