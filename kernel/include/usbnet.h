/* USB network adapters as GLOS's card (U10: docs/v1/usb-plan.md; kernel/drv/usbnet.c): CDC-ECM first. One adapter is
 * the network's card at a time (the first one found while no card is claimed); its frames go between the USB thread
 * and the net thread through a ring each way, as usbline.c's bytes do. */
#ifndef K_USBNET_H
#define K_USBNET_H
#include "types.h"

struct usb_dev;

/* (the USB thread's, uhci.c) An ECM adapter configured (d: its device, i its index): its data interface's setting
   with the bulk pair chosen, its MAC address read, its packet filter set, its card given to the network. Its number
   (1), or 0: none taken (a card claimed already, no memory, a request refused). */
int usbnet_attach(int i, const struct usb_dev *d);
void usbnet_detach(int n);              /* pulled out: its card taken from the network */
/* (EHCI's keeps: uhci.c's parse_config's fields read) A network adapter this driver takes: 1 CDC-ECM (its Ethernet
   descriptor and bulk pair found); 0 none */
int usbnet_kind(const struct usb_dev *d);
void usbnet_service(void);              /* frames in and out: the USB thread's every turn */
u32 usbnet_stat(char *b, u32 room);     /* glos usb's line for it */

#endif
