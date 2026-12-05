/* Who keeps each device, and taking an interrupt line that others share
 * (kernel/drv/dev.c; docs/devices.md, step D1). */
#ifndef K_DEV_H
#define K_DEV_H
#include "pci.h"

/* May one of GLOS's drivers take d's IRQ line? Every other function on it must be quiet, or made quiet now by
   its class's quiet driver: 0. Otherwise -1, and with names the function in the way ("00:02.2"). */
int dev_take_line(struct pci_dev *d, char *with, u32 room);
int dev_line_heard(int irq);            /* (kernel/vm/v86.c) the VM's interrupt controller has the line open: a
                                           handler of the BIOS's or DOS's may be listening on it */

/* DOS wrote the configuration space a CF8h address selects (vm/vdev.c): a quiet device it writes to is its again. */
void dev_dos_wrote(u32 cf8);
void dev_dos_wrote_done(u32 cf8);      /* (D4) after that write: a device quieted by Interrupt Disable gets it back */
int dev_quiet_line(int irq, int (*up)(int irq));       /* (D4) the device of DOS's holding a line up nobody serves,
                                                   found and quieted: 1 if the line came down */

#endif
