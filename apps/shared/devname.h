/* Words for the devices GLOS lists (SYS's STAT DEVICES and DEVICE_LIST) where it gives no name of its own: the
   Control Panel's Devices page (apps/control/devices.c) and the Task Manager's (apps/monitor/mondev.c). A PCI
   function's name is PCIIDS.DAT's (pciids.h). */
#ifndef DEVNAME_H
#define DEVNAME_H
#include <stddef.h>

/* An ISA card one of GLOS's drivers found, by glos devices' word for it ("sb16", "crystal", "ne2000"): NULL for
   another. */
const char *devname_isa(const char *id);
/* A USB device by the driver that serves it ("hub", "hid-keyboard", "xbox360"; USB_LIST's `is`, 2.36: "hid-pad",
   "serial-pl2303" ...): "USB hub", "USB keyboard", "USB serial adapter" ..., "USB device" for another. */
const char *devname_usb(const char *driver);
/* GLOS's driver by its word ("rtl8139", "mga", "8042"), in a few words ("Realtek RTL8139", "Matrox engine",
   "keyboard and mouse"); the word itself for another. */
const char *devname_driver(const char *driver);

/* (API 2.40's DEVICE_LIST details; glos devices' why=, source=, io=, mem=, dma=) */
/* A device's why (a driver's refusal or a setting's word: "no-irq", "conflict", "io-bar", "setting"; "shared-irq:WITH")
   in a sentence: "No IRQ was given to it.", "Its I/O ports conflict with another device.", "Turned off by a setting
   ([devices] off)."; a word not known as it is. "" for "". */
void devname_why(const char *why, char *out, size_t room);
/* What feeds the game port (its source): "A USB pad (usb0:1.3)", with the pad's name if given ("A USB pad, Xbox 360
   Controller (usb0:1.3)"); "SSH (glos joy)"; "The card's own port"; "" nothing: "Nothing feeds it now". */
void devname_source(const char *source, const char *pad_name, char *out, size_t room);
/* Port or memory ranges, each its first and last ({0, 0} unused): "534-537h, 388-38Bh, 60h"; "" none. */
void devname_ranges(const unsigned r[4][2], char *out, size_t room);
/* DMA channels, a bit each: "0, 1"; "" none. */
void devname_dma(unsigned bits, char *out, size_t room);
/* A DEVICE_LIST record's resources (2.40's): "IRQ 5; I/O ports 534-537h, 388-38Bh; DMA 0, 1; memory
   F4000000-F5FFFFFFh" ("No IRQ" without one); its memory in mem instead, if given ("Memory F4000000-F5FFFFFFh"; ""
   none). */
struct glos_sys_device;
void devname_resources(const struct glos_sys_device *d, char *out, size_t room, char *mem, size_t mem_room);

#endif
