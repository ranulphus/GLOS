/* GLOS's updates installed at the start (docs/v1/update-plan.md 3, UP2; kernel/core/update.c). */
#ifndef UPDATE_H
#define UPDATE_H

/* The settings' thread, GLOS.CFG read and nothing started yet (config.c's writer): a staged release installed (or
   an install a power cut stopped carried on); a new kernel's trial watched, or a failed one's release put back. */
void update_install(void);
/* starts.c's two-minute mark: a release's kernel that got there kept (GLOSK.NEW the usual GLOSK.BIN). */
void update_two_minutes(void);

#endif
