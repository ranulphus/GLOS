/* The shared toolkit's own start (docs/v1/shared-toolkit-plan.md 4.3, 5.3; step S1): __gui_lib_start, slot 0 of
 * GUI.SHL's jump table. Linked into the library alone (sdk/gui/shlib.ld), never into libgui.a or the host's builds.
 *
 * The library's calls to the C library and libglos go through the import table, one slot an import in
 * sdk/gui/imports.list's order, in the library's read-write part: each app's own (tools/mkshlib.py's imps.s: each
 * import a `jmp *slot`). The app's stub (sdk/gui/stub.c) hands its own pointers in, from its own link, once MAP has
 * mapped the library, before main; a library newer than the app fills the slots the app doesn't know of with its
 * fallbacks. Until then every import is 0: nothing here calls one (no C library function, and built with
 * -fno-tree-loop-distribute-patterns so that the loop stays a loop and not a memcpy). */

extern const void *__gui_imp[];                 /* (imps.s) the slots */
extern const void *const __gui_imp_fallback[];  /* (imps.s) each import's fallback, 0 for those of 1.0 */
extern const unsigned __gui_imp_count;          /* (imps.s) how many imports this library has */
extern const unsigned __gui_lib_minor;          /* (imps.s) its minor: the lists' latest */

/* The minor the app was built for (0 before the start): for the toolkit to keep an older app's ways, should a
   later minor need to */
unsigned __gui_app_minor;

int __gui_lib_start(const void *const *imports, unsigned count, unsigned need);
void gui_res_styles(void);                      /* (resstyle.c's: the library has resource files' styles always) */

/* imports: the app's pointers, in imports.list's order; count: how many (its SDK's); need: the minor it was built
   for. 0, or -1 if the app needs a newer library (MAP refuses that first) or leaves out an import that has no
   fallback (one of 1.0's: not an app's stub) */
int __gui_lib_start(const void *const *imports, unsigned count, unsigned need)
{
    unsigned i;
    if (need > __gui_lib_minor)
        return -1;
    for (i = 0; i < __gui_imp_count; i++) {
        const void *p = i < count ? imports[i] : __gui_imp_fallback[i];
        if (!p)
            return -1;
        __gui_imp[i] = p;
    }
    __gui_app_minor = need;
    gui_res_styles();                           /* (the parity plan's S6: a pointer set, no import called) */
    return 0;
}
