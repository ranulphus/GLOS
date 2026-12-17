/* The test library 1.(n+1)'s fallback for its new import, glos_version (docs/v1/shared-toolkit-plan.md 4.3 and its
 * "As built (S1)", step S5; next.list's `import glos_version libglos`): what the library puts in glos_version's slot
 * for an app built for 1.n, whose stub's import table ends before it. A libglos fallback is the library's own code
 * over glos_call, the app's (imports.list's reserved 1.0 import): libglos's own glos_version is VERSION through the
 * same entry (sdk/libglos/glos.c), so this does what it does. Linked into build/sdk/next/GUI.SHL (make shlib-next);
 * tools/mkshlib.py --link finds it by its name, __gui_fb_NAME. */
#include <glos/glos.h>

int __gui_fb_glos_version(struct glos_version *v);

int __gui_fb_glos_version(struct glos_version *v)
{
    return glos_call(GLOS_CORE_VERSION, v);
}
