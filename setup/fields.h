/* SETUP's typed fields' checks (setup/fields.c; docs/v1/toolkit-parity-plan.md 3, step V5): GLOS's own, sdk/config's,
 * so that SETUP takes what SET and the Control Panel take and says why in their words. tui_ask's check (tui.h): 0, or
 * -1 with the reason (a sentence's start: the toolkit's marks show cfg's reasons so) in why, room bytes at most. */
#ifndef SETUP_FIELDS_H
#define SETUP_FIELDS_H

int field_name(const char *value, char *why, unsigned room);         /* the PC's name: [net] hostname, as SET checks it */
int field_password(const char *value, char *why, unsigned room);     /* the password: 6 characters at least */

#endif
