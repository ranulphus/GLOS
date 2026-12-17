/* The test library 1.(n+1)'s one new export (docs/v1/shared-toolkit-plan.md, step S5; tests/dos/shlib/next.list):
 * gui_next_probe, in build/sdk/next/GUI.SHL alone (make shlib-next), never in the toolkit's own GUI.SHL.
 *
 * It calls the library's one new import, glos_version, through its slot, and says whose function the slot holds:
 * the app's own glos_version for an app built for 1.(n+1) (SHLNEXT: its stub's import table names it), the library's
 * own fallback (fb_glos_version.c, over glos_call) for an app built for 1.n (SHLTEST, CALC: their tables end before
 * it, so __gui_lib_start filled the slot from the fallbacks' table). SHLTEST's `next` mode calls it (tests/dos/
 * shltest.c): SHLNEXT by its symbol, SHLTEST by its slot's address. */
#ifndef SHLIB_NEXT_H
#define SHLIB_NEXT_H

#include <glos/api.h>

struct gui_next_probe {
    unsigned size;              /* sizeof, the caller's */
    unsigned lib_minor;         /* -> the library's minor: 1.(n+1) */
    unsigned app_minor;         /* -> the minor the app was built for, as its stub told the library */
    unsigned fallback;          /* -> 1: the new import's slot holds the library's own fallback; 0: the app's own */
    unsigned import;            /* -> what that slot holds: the function the library's calls of glos_version reach */
    int result;                 /* -> what glos_version, called through the slot, said: 0 or a GLOS_E_ code */
};

/* p->size and v->size set by the caller. 0, or -1 if p is too small (v not touched then). */
int gui_next_probe(struct gui_next_probe *p, struct glos_version *v);

#endif
