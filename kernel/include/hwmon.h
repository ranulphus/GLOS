/* The CPU's and the board's temperatures (kernel/drv/hwmon.c; CPU power management's first step, docs/v1-route.md):
   `glos temp`, `glos stat`'s "temp", and the Devices page's monitor chips. Found once as GLOS starts, read only when
   asked. */
#ifndef K_HWMON_H
#define K_HWMON_H

#include "types.h"

void hwmon_start(void);                 /* at boot, after the PCI scan (main.c): what there is, logged (GLOS-HWMON) */
u32 hwmon_text(char *b, u32 room);      /* glos temp: a line a sensor, read now, each saying where from; "none ..." */
u32 hwmon_json(char *b, u32 room);      /* glos stat's "temp": the cheap ones (no SMBus transfers), an object */
u32 hwmon_detail(const char *id, char *b, u32 room);   /* the Devices page's details of a monitor chip of its notes */

#endif
