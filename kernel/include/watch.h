/* Watches of directories (kernel/dos/watch.c; GLOS_FN_WATCH, M9). */
#ifndef K_WATCH_H
#define K_WATCH_H
#include "types.h"

int watch_add(void *app, const char *dir, u32 *id);    /* 0, or a GLOS_E_ */
int watch_add_file(void *app, const char *dir, const char *file, u32 *id);   /* ... or of one file in it ("": all) */
int watch_add_drives(void *app, u32 *id);       /* (2.35, U7) WATCH's "*:": the removable drives coming and going */
void watch_drive_event(unsigned what, unsigned letter, unsigned slot, unsigned lost, unsigned letters);
struct glos_ev_drive;
extern void (*watch_drive_notice)(const struct glos_ev_drive *e);  /* (2.35) the desktop's: set at its start */
void watch_drive(char letter);                  /* a change somewhere on that drive (0: on any) */
int watch_remove(void *app, u32 id);
void watch_app_gone(void *app);
void watch_path(const char *path);              /* a change there (NULL: somewhere) */
void watch_dos_change(unsigned drive, const char *path);   /* (N6g.6b) GLOS's DOS's (ndos dos_changed): drive 0 = A:,
                                                   its volume's path, or NULL: somewhere on that drive */
void watch_int21(u16 ax, u16 bx, u16 cx, u16 dx, u32 dx_lin, u32 si_lin);      /* a DOS call about to be made */
void watch_tick(u32 now);

#endif
