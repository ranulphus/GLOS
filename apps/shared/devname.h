/* Words for the devices GLOS lists (SYS's STAT DEVICES and DEVICE_LIST) where it gives no name of its own: the
   Control Panel's Devices page (apps/control/devices.c) and the Task Manager's (apps/monitor/mondev.c). A PCI
   function's name is PCIIDS.DAT's (pciids.h). */
#ifndef DEVNAME_H
#define DEVNAME_H

/* An ISA card one of GLOS's drivers found, by glos devices' word for it ("sb16", "crystal", "ne2000"): NULL for
   another. */
const char *devname_isa(const char *id);
/* A USB device by the driver that serves it ("hub", "hid-keyboard", "xbox360"; USB_LIST's `is`, 2.36: "hid-pad",
   "serial-pl2303" ...): "USB hub", "USB keyboard", "USB serial adapter" ..., "USB device" for another. */
const char *devname_usb(const char *driver);
/* GLOS's driver by its word ("rtl8139", "mga", "8042"), in a few words ("Realtek RTL8139", "Matrox engine",
   "keyboard and mouse"); the word itself for another. */
const char *devname_driver(const char *driver);

#endif
