/* When a USB host controller's schedule stops and starts again (2026-12-31, for C3: kernel/drv/power.c's
 * power_idle_c3). A running controller reads memory every frame (UHCI its frame list, OHCI writes its frame number
 * to the HCCA, EHCI walks its asynchronous list without end) whether or not anything is plugged in, and to the
 * chipset that is a bus master at work: PM1_STS's BM_STS set at every idle, C2 instead of C3 every time (t42pro's
 * ICH4-M, 12-31: 382,823 idles, none in C3). So a controller with nothing on its root ports for a second stops
 * (Linux's uhci-hcd's AUTO_STOPPED, and its OHCI's and EHCI's like it), and the USB thread's look at the ports
 * every 100 ms, by their registers (no memory read: they keep their status stopped), starts it again when
 * something connects, before the port's 100 ms settle and its reset as ever.
 *
 * Pure, so the host test (tests/host/usbidle_test.c) runs it; uhci.c's idle_look gives it what the controller is. */
#ifndef K_USBIDLE_H
#define K_USBIDLE_H

#include "types.h"

#define USB_IDLE_TICKS 1024u            /* (1024 to the second) nothing on its ports this long: it stops */

enum { USB_IDLE_KEEP, USB_IDLE_STOP, USB_IDLE_START };

/* busy: a device on it (a stick, a hub, anything enumerated or failing to be), a root port connected, or a
   transfer of its going; now: timer_ticks(). *stopped and *since are the controller's (since: the tick it was
   last busy, or began). What to do: keep it as it is, stop its schedule, or start it again. */
static inline int usb_idle_step(u8 *stopped, u32 *since, int busy, u32 now)
{
    if (busy) {
        *since = now;
        if (*stopped) {
            *stopped = 0;
            return USB_IDLE_START;
        }
        return USB_IDLE_KEEP;
    }
    if (!*stopped && now - *since >= USB_IDLE_TICKS) {
        *stopped = 1;
        return USB_IDLE_STOP;
    }
    return USB_IDLE_KEEP;
}

#endif
