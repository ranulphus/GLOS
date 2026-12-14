/* A libglos fallback as the library's own code (docs/v1/shared-toolkit-plan.md 4.3 and its "As built (S1)"): what
 * the library would put in glos_notify's slot for an app built before the toolkit imported glos_notify. Written over
 * glos_call, the app's own (imports.list's reserved 1.0 import): in the library its call is the import stub's
 * `jmp *___imp_glos_call`, the app's libglos with its entry and state. A real one is sdk/gui/fb/NAME.c, built by make
 * shlib; this one is built and linked by tests/host/shlib/shlib_test.py (fallback-libglos, with
 * `glos_notify 1.1 libglos` appended to a copy of imports.list). Only imports, libgcc and the toolkit may be called:
 * no memset (not an import), so the structure is filled by its initialiser. libglos's glos_notify also keeps the
 * error for glos_error; a fallback can't reach libglos's state, so it says 0 alone. */
#include <glos/glos.h>

glos_handle __gui_fb_glos_notify(const char *title, const char *text, const char *action1, const char *action2,
                                 const unsigned *icon, unsigned seconds);

glos_handle __gui_fb_glos_notify(const char *title, const char *text, const char *action1, const char *action2,
                                 const unsigned *icon, unsigned seconds)
{
    struct glos_notify q = { sizeof q, (unsigned)title, (unsigned)text, { (unsigned)action1, (unsigned)action2 },
                             (unsigned)icon, seconds, 0 };
    return glos_call(GLOS_SHELL_NOTIFY, &q) == 0 ? q.handle : 0;
}
