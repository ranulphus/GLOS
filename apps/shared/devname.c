/* Words for the devices GLOS lists (devname.h), as the Control Panel's Devices page had them. */
#include <stdio.h>
#include <string.h>

#include <glos/gui.h>
#include "devname.h"

const char *devname_isa(const char *id)
{
    return !strcmp(id, "sb16") ? GUI_T("Sound Blaster 16")
         : !strcmp(id, "crystal") ? GUI_T("Crystal CS423x sound chip")
         : !strcmp(id, "ne2000") ? GUI_T("NE2000 network card (ISA)") : NULL;
}

const char *devname_usb(const char *is)
{
    return !strcmp(is, "hub") ? GUI_T("USB hub")
         : !strcmp(is, "hid-keyboard") || !strcmp(is, "keyboard") ? GUI_T("USB keyboard")
         : !strcmp(is, "hid-mouse") || !strcmp(is, "mouse") ? GUI_T("USB mouse")
         : !strcmp(is, "xbox360") || !strcmp(is, "xbox-gip") || !strcmp(is, "hid") || !strncmp(is, "xbox360-", 8)
           || !strncmp(is, "xbox-gip-", 9) || !strcmp(is, "hid-pad") ? GUI_T("USB gamepad")
         : !strcmp(is, "storage") ? GUI_T("USB storage device")     /* (a stick, a card reader: U1's msc.c) */
         : !strncmp(is, "serial-", 7) ? GUI_T("USB serial adapter")   /* (2.36's words: USB_LIST's `is`) */
         : !strncmp(is, "net-", 4) ? GUI_T("USB network adapter")
         : GUI_T("USB device");
}

const char *devname_driver(const char *drv)
{
    static const struct { const char *d, *n; } t[] = {
        { "rtl8139", GUI_N("Realtek RTL8139") }, { "rtl8029", GUI_N("RTL8029 (NE2000)") },
        { "ne2000", GUI_N("NE2000") }, { "i8255x", GUI_N("Intel 8255x") }, { "rhine", GUI_N("VIA Rhine") },
        { "uhci", GUI_N("USB (UHCI)") },
        { "sb16", GUI_N("Sound Blaster 16") }, { "crystal", GUI_N("Crystal") }, { "mga", GUI_N("Matrox engine") },
        { "vbe", GUI_N("VESA BIOS") }, { "8042", GUI_N("keyboard and mouse") }, { "uart", GUI_N("serial line") },
        { "plip", GUI_N("parallel cable") }, { "glos", GUI_N("own") }, { "hid-keyboard", GUI_N("USB keyboard") },
        { "hid-mouse", GUI_N("USB mouse") }, { "hid", GUI_N("USB gamepad") }, { "xbox360", GUI_N("Xbox 360 pad") },
        { "xbox-gip", GUI_N("Xbox One pad") }, { "hub", GUI_N("USB hub") }, { "storage", GUI_N("USB storage") },
        { "hid-pad", GUI_N("USB gamepad") }, { "xbox360-pad", GUI_N("Xbox 360 pad") },  /* (2.36: USB_LIST's words) */
        { "xbox-gip-pad", GUI_N("Xbox One pad") }, { "serial-pl2303", GUI_N("Prolific PL2303 serial") },
        { "serial-ch340", GUI_N("CH340 serial") }, { "serial-cp210x", GUI_N("Silicon Labs CP210x serial") },
        { "serial-ftdi", GUI_N("FTDI serial") }, { "serial-acm", GUI_N("USB serial (CDC ACM)") },
        { "net-ecm", GUI_N("USB network (CDC ECM)") }, { "net-ax88179", GUI_N("ASIX AX88179 network") },
        { "ohci", GUI_N("USB (OHCI)") }, { "ehci", GUI_N("USB 2.0 (EHCI)") },
        { "vjoy", GUI_N("virtual game port") },        /* (2.41: GLOS's own game port, while it answers 201h) */
        { 0, 0 } };
    int i;
    for (i = 0; t[i].d; i++)
        if (!strcmp(t[i].d, drv))
            return GUI_T(t[i].n);
    return drv;
}

/* ---- (2.41) DEVICE_LIST's details: the drivers' words (kernel/drv: their dev_note calls; devlist.c's own) */

void devname_why(const char *why, char *out, size_t room)
{
    static const struct { const char *w, *s; } t[] = {
        { "no-irq", GUI_N("No IRQ was given to it.") }, { "no-io", GUI_N("No I/O ports were given to it.") },
        { "io-bar", GUI_N("Its registers are given as I/O ports, where its kind's are memory.") },
        { "no-mem", GUI_N("Its memory couldn't be reached.") },
        { "no-memory", GUI_N("Its memory couldn't be reached.") },
        { "no-registers", GUI_N("Its registers couldn't be reached.") },
        { "conflict", GUI_N("Its I/O ports conflict with another device.") },
        { "no-chip", GUI_N("Nothing answered where the setting says it is.") },
        { "not-sb16", GUI_N("It is an older Sound Blaster, not a 16.") },
        { "no-codec", GUI_N("No codec answered on it.") },
        { "no-path", GUI_N("Its codec has no way out to a speaker.") },
        { "no-reset", GUI_N("It didn't come out of its reset.") },
        { "setting", GUI_N("Turned off by a setting ([devices] off).") },
        { "net-setting", GUI_N("The Network page's card setting is off.") },
        { "not-chosen", GUI_N("The Network page's card setting names another card.") },
        { "usb-setting", GUI_N("The USB page's setting is off.") },
        { "bios-disk", GUI_N("Left to the BIOS, which reads the disk GLOS started from through it.") },
        { "packet-driver", GUI_N("Left to a DOS packet driver, which was there first.") },
        { "ports-to-companions", GUI_N("Its ports are handed to its companion controllers.") },
        { "driven", GUI_N("GLOS drives its high-speed disks; the rest go to its companion controllers.") },
        { 0, 0 } };
    int i;
    if (!strncmp(why, "shared-irq", 10)) {      /* ("shared-irq:01:00.0": who has its line too) */
        if (why[10] == ':' && why[11])
            snprintf(out, room, GUI_T("Its IRQ is shared with %s."), why + 11);
        else
            snprintf(out, room, "%s", GUI_T("Its IRQ is shared with another device."));
        return;
    }
    for (i = 0; t[i].w && strcmp(t[i].w, why); i++)
        ;
    snprintf(out, room, "%s", t[i].w ? GUI_T(t[i].s) : why);
}

void devname_source(const char *src, const char *pad_name, char *out, size_t room)
{
    if (!src[0])
        snprintf(out, room, "%s", GUI_T("Nothing feeds it now"));
    else if (!strcmp(src, "ssh"))
        snprintf(out, room, "%s", GUI_T("SSH (glos joy)"));
    else if (!strcmp(src, "real"))
        snprintf(out, room, "%s", GUI_T("The card's own port"));
    else if (!strncmp(src, "usb", 3) && pad_name && pad_name[0])
        snprintf(out, room, GUI_T("A USB pad, %s (%s)"), pad_name, src);
    else if (!strncmp(src, "usb", 3))
        snprintf(out, room, GUI_T("A USB pad (%s)"), src);
    else
        snprintf(out, room, "%s", src);
}

void devname_ranges(const unsigned r[4][2], char *out, size_t room)
{
    size_t m = 0;
    int i;
    if (room)
        out[0] = 0;
    for (i = 0; i < 4 && m < room; i++) {
        if (!r[i][0] && !r[i][1])
            continue;
        if (r[i][1] > r[i][0])
            m += (size_t)snprintf(out + m, room - m, "%s%X-%Xh", m ? ", " : "", r[i][0], r[i][1]);
        else
            m += (size_t)snprintf(out + m, room - m, "%s%Xh", m ? ", " : "", r[i][0]);
    }
}

void devname_dma(unsigned bits, char *out, size_t room)
{
    size_t m = 0;
    int i;
    if (room)
        out[0] = 0;
    for (i = 0; i < 32 && m < room; i++)
        if (bits & 1u << i)
            m += (size_t)snprintf(out + m, room - m, "%s%d", m ? ", " : "", i);
}

void devname_resources(const struct glos_sys_device *d, char *t, size_t room, char *mem, size_t mem_room)
{
    char r[120];
    size_t m;
    if (d->irq != 0xFF)
        m = (size_t)snprintf(t, room, GUI_T("IRQ %u"), d->irq);
    else
        m = (size_t)snprintf(t, room, "%s", GUI_T("No IRQ"));
    devname_ranges(d->io_ranges, r, sizeof r);
    if (r[0] && m < room)
        m += (size_t)snprintf(t + m, room - m, GUI_T("; I/O ports %s"), r);
    devname_dma(d->dma, r, sizeof r);
    if (r[0] && m < room)
        m += (size_t)snprintf(t + m, room - m, GUI_T("; DMA %s"), r);
    devname_ranges(d->mem_ranges, r, sizeof r);
    if (mem && mem_room)
        snprintf(mem, mem_room, r[0] ? GUI_T("Memory %s") : "%s", r);
    else if (r[0] && m < room)
        snprintf(t + m, room - m, GUI_T("; memory %s"), r);
}
