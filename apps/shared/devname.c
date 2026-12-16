/* Words for the devices GLOS lists (devname.h), as the Control Panel's Devices page had them. */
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
         : !strcmp(is, "xbox360") || !strcmp(is, "xbox-gip") || !strcmp(is, "hid") ? GUI_T("USB gamepad")
         : !strcmp(is, "storage") ? GUI_T("USB storage device")     /* (a stick, a card reader: U1's msc.c) */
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
        { 0, 0 } };
    int i;
    for (i = 0; t[i].d; i++)
        if (!strcmp(t[i].d, drv))
            return GUI_T(t[i].n);
    return drv;
}
