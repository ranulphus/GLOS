/* SETUP's typed fields' checks (setup/fields.h). The PC's name is checked by sdk/config's cfg_check against the schema's
 * [net] hostname (1 to 15 characters of the host class), the check the kernel's SET makes and the Control Panel's field
 * makes (gui_check_setting): SETUP links a copy of cfg.c whose schema keeps that row alone (tools/cfgstrip.py --keep,
 * the Makefile's SETUP_CFG_KEEP), built for its large model. No DOS call and no other part of SETUP: the host's test
 * (tests/host/setupfld_test.c) builds this file with cfg.c and with that copy. */
#include "glos/config.h"
#include "fields.h"

#define PASSWORD_LEAST 6                /* (GLOS's SSH server takes any length: SETUP's own floor) */

/* why = s, as much as fits; -1 */
static int put(char *why, unsigned room, const char *s)
{
    unsigned n = 0;

    if (!room)
        return -1;
    while (s[n] && n + 1 < room)
        why[n] = s[n], n++;
    why[n] = 0;
    return -1;
}

int field_name(const char *value, char *why, unsigned room)
{
    const struct cfg_key *k = cfg_find("net", "hostname");

    if (!k)
        return put(why, room, "No such setting as [net] hostname");
    if (cfg_check(k, value, why, (int)room) == 0)
        return 0;
    if (room && why[0] >= 'a' && why[0] <= 'z')     /* (begun with a capital, as sdk/gui/checks.c's marks show it) */
        why[0] = (char)(why[0] - 0x20);
    return -1;
}

int field_password(const char *value, char *why, unsigned room)
{
    unsigned n = 0;

    while (value[n])
        n++;
    return n >= PASSWORD_LEAST ? 0 : put(why, room, "Too short: at least 6 characters");
}
