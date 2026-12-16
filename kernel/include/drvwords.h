/* The desktop's words for removable drives (U7, docs/v1/usb-plan.md; kernel/wm/drvwords.c): the task bar's "Safely
 * remove" icon (kernel/wm/deskdrv.c) and the notices it gives as drives come and go. Pure: built for the host too
 * (tests/host/drvwords_test.c). The records are API 2.35's (SYS STAT DRIVES, OPEN_FILES; GLOS_EV_DRIVE). */
#ifndef K_DRVWORDS_H
#define K_DRVWORDS_H
#include "types.h"
#include "glos/api.h"

/* The icon's drives: mounted, on a disk that comes and goes (a USB stick; slot): 1 if d is one. */
int drvw_tray(const struct glos_sys_drive *d);
const char *drvw_kind(const struct glos_sys_drive *d);  /* "USB stick", "CD drive", "Removable disk" ... */
/* The icon's menu's item for d: "Eject USB stick (E:)", or "Unmount ..." when its device has no eject of its own. */
void drvw_item(const struct glos_sys_drive *d, char *out, u32 room);
/* The icon's tooltip for the n drives of list that are the icon's: "Safely remove USB stick (E:)", or "Safely remove
   a drive: E: F:". */
void drvw_tip(const struct glos_sys_drive *list, u32 n, char *out, u32 room);
/* A notice for a drive's event, the drives as they were known before it (n of them; its kind found there by its
   letter, else its slot): 1 and its title and text, or 0 (nothing to say: WENT, after SAFE said it). */
int drvw_notice(const struct glos_ev_drive *e, const struct glos_sys_drive *known, u32 n, char *title, u32 troom,
                char *text, u32 room);
/* The notice of an eject refused, letter's drive busy: who holds what there (open, n of them, any drive's: those of
   letters, the drive's disk's letters, A: bit 0), else GLOS's own words (msg, its line's end dropped). */
void drvw_busy(int letter, u32 letters, const struct glos_sys_open *open, u32 n, const char *msg, char *title,
               u32 troom, char *text, u32 room);

#endif
