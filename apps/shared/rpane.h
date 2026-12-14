/* The Terminal's SFTP pane (2026-12-14; docs/v1/apps/term.md, "The SFTP pane"): a computer's folders over SFTP, on
 * its own connection (remote.c) and worker thread, in a box of the caller's. The far side's file names are made
 * DOS's before they touch this PC's disks (arc_dos_part: DOS's devices included); the user is told what each was
 * saved as. A connection to a tab's session's computer is pinned to the host key that session checked. */
#ifndef RPANE_H
#define RPANE_H

#include <glos/gui.h>

struct rpane;

/* The pane's widgets in box (a vbox of the caller's), its dialogs over win; keys: the folder of the key (ID_ED25)
   and the known hosts (KNOWNHST.TXT), SSH.EXE's. */
struct rpane *rpane_new(struct gui_widget *box, struct gui_window *win, const char *keys);
/* Connected (on a worker's thread) to host as user, with key (a key's file, or "" for keys' own), the host's key
   pinned when pin is "SHA256:..." (a tab's session's: never another computer, never asked about); for whom: the
   dialogs' words ("the Files pane of tab 2"). Its home listed, or the folder it was told to follow. */
void rpane_connect(struct rpane *p, const char *host, unsigned port, const char *user, const char *key, const char *pin,
                   const char *for_whom);
/* The shell's folder (OSC 7): listed unless the user has gone elsewhere since the last one (Home: following again). */
void rpane_follow(struct rpane *p, const char *path);
int rpane_connected(const struct rpane *p);
/* The pane's context menu's commands come to its window's command handler, as any menu's: ids RPANE_CMD on; 1 if id
   was one of the pane's (done), 0 if not. */
#define RPANE_CMD 0x5200
int rpane_command(struct rpane *p, int id);
void rpane_free(struct rpane *p);       /* (its connection closed once its work has ended) */

#endif
