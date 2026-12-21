/* FILES: the Start menu's Power (start.c): Exit GLOS, Restart GLOS, Restart the PC, Shut down the PC (glos poweroff,
 * power management's step 3, 2026-12-21); GLOS's asking before it ends, as the desk shows it (API 2.40:
 * docs/v1/end-session.md, GLOS's).
 *
 * The flow is apps/shared/endflow.c's since 2026-12-19 (the Control Panel's update restart is the same): `glos COMMAND
 * --check` first, the DOS programs it would end asked about ("This DOS program will be ended: WP.EXE (C:\WP). Restart
 * anyway?"), then `glos COMMAND` (or glos reboot --end-dos) watched as GLOS asks its apps ("Restarting...", End
 * anyway, Cancel), a refusal said ("Notepad cancelled the restart."). Here: the programs by GLOS's own apps' titles
 * (files.c's list), the desktop's window the owner, "FILES power..." and "FILES shell LINE" lines on stdout. */
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "files.h"
#include "../shared/endflow.h"

/* GLOS's own apps by their titles (files.c's list): "NOTEPAD.EXE" is "Notepad" */
static int own_name(const char *name, char *out, size_t room)
{
    const char *t, *exe;
    int i, kind;
    size_t n = strlen(name);
    for (i = 0; files_app(i, &t, &exe, &kind); i++)
        if (strcspn(exe, " ") == n && !strncasecmp(exe, name, n)) {
            snprintf(out, room, "%s", t);
            return 1;
        }
    return 0;
}

void files_power(int what)
{
    struct endf_how h;
    memset(&h, 0, sizeof h);
    h.what = what == FILES_EXIT ? ENDF_EXIT : what == FILES_RESTART ? ENDF_RESTART
           : what == FILES_POWEROFF ? ENDF_POWEROFF : ENDF_REBOOT;
    h.log = "FILES";
    h.owner = files_desktop();
    h.own_name = own_name;
    endf_start(&h);
}
