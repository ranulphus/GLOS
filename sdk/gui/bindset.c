/* Data binding: GLOS.CFG's settings (include/glos/gui.h's gui_bind_setting; docs/v1/toolkit-parity-plan.md 4, step B2),
 * in a file of its own (B4): the schema's lookup and check (sdk/config: cfg.o and tz.o) are linked only by a program
 * that binds a setting (the Control Panel, Controls), not by one that binds its own values alone (the Terminal's
 * Sessions dialog, Chat's settings). The binding itself is bind.c's (gui_bind_setting_k). */
#include "glos/config.h"
#include "guiint.h"

int gui_bind_setting(struct gui_binder *b, struct gui_widget *w, const char *section, const char *key)
{
    gui_bind_cfg_check = cfg_check;             /* (bind.c's check of a bound setting's value, as SET checks it) */
    return gui_bind_setting_k(b, w, section && key ? cfg_find(section, key) : NULL, section, key);
}
