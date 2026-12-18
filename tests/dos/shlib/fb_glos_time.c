/* The test library 1.(n+1)'s fallback for its new import, glos_time (docs/v1/shared-toolkit-plan.md 4.3 and its
 * "As built (S1)", step S5; next.list's `import glos_time libglos`): what the library puts in glos_time's slot for an
 * app built for 1.n, whose stub's import table ends before it. A libglos fallback is the library's own code over
 * glos_call, the app's (imports.list's reserved 1.0 import): libglos's own glos_time is TIME through the same entry
 * (sdk/libglos/glos.c), so this does what it does. Linked into build/sdk/next/GUI.SHL (make shlib-next);
 * tools/mkshlib.py --link finds it by its name, __gui_fb_NAME. (glos_time, not glos_version as first written: the
 * toolkit imports glos_version itself since the parity plan's S7, for gui_about2's version line.) */
#include <glos/glos.h>

int __gui_fb_glos_time(struct glos_time *t);

int __gui_fb_glos_time(struct glos_time *t)
{
    return glos_call(GLOS_CORE_TIME, t);
}
