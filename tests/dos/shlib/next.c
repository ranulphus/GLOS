/* The test library 1.(n+1)'s new export, gui_next_probe (next.h; docs/v1/shared-toolkit-plan.md, step S5), linked into
 * build/sdk/next/GUI.SHL beside the toolkit's objects (make shlib-next). Library code: it may call only imports,
 * libgcc's and the toolkit's (no memset: not an import), and its one call is its new import's, glos_version, through
 * the import stub tools/mkshlib.py generates for it (`jmp *` its slot in the app's own import table). */
#include <glos/glos.h>

#include "next.h"

extern const void *__gui_imp[];                 /* (imps.s) the import table: each app's own, in the data part */
extern const void *const __gui_imp_fallback[];  /* (imps.s) each import's fallback, 0 for those of 1.0 */
extern const unsigned __gui_imp_count;          /* (imps.s) */
extern const unsigned __gui_lib_minor;          /* (imps.s) */
extern unsigned __gui_app_minor;                /* (sdk/gui/shlib.c) the minor the app's stub said it was built for */

int gui_next_probe(struct gui_next_probe *p, struct glos_version *v)
{
    unsigned last = __gui_imp_count - 1;       /* (glos_version: next.list's one import, so the list's last) */

    if (p->size < sizeof *p)
        return -1;
    p->lib_minor = __gui_lib_minor;
    p->app_minor = __gui_app_minor;
    p->import = (unsigned)__gui_imp[last];
    p->fallback = __gui_imp[last] == __gui_imp_fallback[last];
    p->result = glos_version(v);
    return 0;
}
