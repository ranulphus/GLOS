/* The shared toolkit's stub (docs/v1/shared-toolkit-plan.md 4.3, 5.2 and 5.3; step S1): what an app linked with
 * build/sdk/libguis.a, in place of libgui.a, has of the toolkit.
 *
 *   abs.o (tools/mkshlib.py's abs.s)  each export's symbol at its absolute address in GUI.SHL's window: a function
 *                                     at its jump table slot, a variable at its place. The app's calls go straight
 *                                     to the slots.
 *   stub.o (this file)                the import table (__gui_imports, the app's own pointers in
 *                                     sdk/gui/imports.list's order), the minor the app needs (its SDK's), the
 *                                     constructor that maps and binds the library before main, and gui_init, the
 *                                     one export that is the stub's own function.
 *
 * DJGPP's only: never in libgui.a or the host's builds. An app linked with it is linked with libglos's lock too
 * (@build/sdk/gloswrap.opt, plan 4.3): the table names glos_libc_lock, and its malloc is then __wrap_malloc.
 *
 * Built in S1, not yet linked into any app (S3: CALC). MAP is S2's kernel call (API 2.32; below). */
#include <crt0.h>
#include <stdio.h>
#include <string.h>

#include <glos/glos.h>
#include <glos/gui.h>
#include <glos/shlib.h>

#include "guishl.h"             /* (tools/mkshlib.py --generate, build/sdk/shlib: GUI_SHL_MAJOR, _MINOR, _IMPORTS,
                                   _IMPORT_LIST) */

int __glos_open_limits(void);   /* libglos (gloswrap.c) */
int __gui_slot_lib_start(const void *const *imports, unsigned count, unsigned need);  /* (abs.s) slot 0 */
int __gui_slot_gui_init(int argc, char **argv);                                     /* (abs.s) gui_init's slot */

/* The import table: each name as the app's own link has it (with --wrap, the C library's under libglos's lock). By
   its assembler name, so that no header's declaration of it is needed or contradicted. */
#define GUI_IMPORT_SYM(n) extern const char __gui_import_##n[] __asm__("_" #n);
GUI_SHL_IMPORT_LIST(GUI_IMPORT_SYM)
#define GUI_IMPORT_PTR(n) __gui_import_##n,
const void *const __gui_imports[GUI_SHL_IMPORTS] = { GUI_SHL_IMPORT_LIST(GUI_IMPORT_PTR) };
const unsigned __gui_need_minor = GUI_SHL_MINOR;       /* what this app needs: its SDK's minor (plan 5.3) */

/* ---- MODULES' MAP (plan 5.1; step S2, API 2.32). Until include/glos/api.h has it, this stand-in, exactly as S2's
   api.h has it (branch shlib-s2), gives the stub its numbers and structure; once api.h does, the #ifndef leaves it
   out, and it is deleted. MAP refuses (GLOS_E_REFUSED) a client above level 1, a 16-bit one, CS's base unlike DS's,
   a CS or DS limit below the window's end (7F7FFFFFh: __glos_open_limits opens CS, DS and the alias first), a window
   that isn't free, a second MAP, and a call inside DOS; GLOS_E_VERSION for an older library or another major (with
   have_*), GLOS_E_NOT_FOUND for no file or a damaged one, GLOS_E_MEMORY. A GLOS before 2.32 has no MAP: VERSION's
   bit for it is clear. */
#ifndef GLOS_MOD_MAP
#define GLOS_MOD_MAP  GLOS_FN(GLOS_AREA_MODULES, 0)     /* struct glos_mod_map: a library mapped into the caller */
#define GLOS_MOD_INFO GLOS_FN(GLOS_AREA_MODULES, 1)     /* the library GLOS has (PKG, the Task Manager) */
struct glos_mod_map {
    unsigned size;              /* at least 24 */
    char name[12];              /* "GUI", upper case, NUL-ended */
    unsigned major, minor;      /* needed */
    unsigned have_major, have_minor;    /* out, with GLOS_E_VERSION too */
    unsigned at;                /* out: GLOS_MOD_AT */
    unsigned data_at;           /* out: GLOS_MOD_AT + 2 MB */
};
#endif

static int gui_stub_has_map(void)
{
    struct glos_version v;
    memset(&v, 0, sizeof v);
    v.size = sizeof v;
    return glos_version(&v) == 0 && GLOS_HAS(&v, GLOS_MOD_MAP);
}

static int gui_stub_map(struct glos_mod_map *m)
{
    return glos_call(GLOS_MOD_MAP, m);
}

/* ---- binding, before main (plan 4.3) */
enum {
    BIND_NOT_RUN,               /* (the constructor hasn't run: a program whose own constructor calls the toolkit) */
    BIND_OK,
    BIND_NO_GLOS,               /* not under GLOS: gui_init says -1 as the static toolkit's does */
    BIND_UNIX_SBRK,             /* _CRT0_FLAG_UNIX_SBRK: sbrk may move the first block, and the base with it */
    BIND_NO_MAP,                /* a GLOS without MODULES' MAP: older than shared libraries */
    BIND_LIMITS,                /* CS, DS and the alias not opened to the window */
    BIND_MAP,                   /* MAP refused it: map_error says why (GLOS_E_VERSION: have_* say what GLOS has), or
                                   GLOS_E_REFUSED for a library mapped elsewhere than the window */
    BIND_START                  /* the library refused the app's imports (__gui_lib_start) */
};
static int bind = BIND_NOT_RUN, map_error;
static unsigned have_major, have_minor;

__attribute__((constructor)) static void gui_stub_bind(void)
{
    struct glos_mod_map m;
    int r;
    if (_crt0_startup_flags & _CRT0_FLAG_UNIX_SBRK) {
        bind = BIND_UNIX_SBRK;
        return;
    }
    if (!glos_running()) {
        bind = BIND_NO_GLOS;
        return;
    }
    if (!gui_stub_has_map()) {
        bind = BIND_NO_MAP;
        return;
    }
    if (__glos_open_limits() != 0) {
        bind = BIND_LIMITS;
        return;
    }
    memset(&m, 0, sizeof m);
    m.size = sizeof m;
    strncpy(m.name, GUI_SHL_NAME, sizeof m.name - 1);
    m.major = GUI_SHL_MAJOR;
    m.minor = GUI_SHL_MINOR;
    if ((r = gui_stub_map(&m)) != 0 || m.at != GLOS_MOD_AT || m.data_at != GLOS_MOD_DATA_AT) {
        bind = BIND_MAP;
        map_error = r ? r : GLOS_E_REFUSED;
        have_major = m.have_major;
        have_minor = m.have_minor;
        return;
    }
    bind = __gui_slot_lib_start(__gui_imports, GUI_SHL_IMPORTS, GUI_SHL_MINOR) == 0 ? BIND_OK : BIND_START;
}

/* gui_init: the stub's own function (plan 5.2). Bound, the library's; not, the reason in a line on the program's
   output and, once the program is an app, in a notification (seen when the desktop started it), and -1: the app
   ends as without GLOS (plan 5.3). Without GLOS, -1 alone, as the static toolkit's gui_init. */
int gui_init(int argc, char **argv)
{
    char name[32] = "App", line[200];
    const char *p = argc > 0 && argv[0] ? argv[0] : "", *q;
    unsigned i;
    if (bind == BIND_OK)
        return __gui_slot_gui_init(argc, argv);
    if (bind == BIND_NO_GLOS)
        return -1;
    for (q = p; *q; q++)                /* (the program's name as gui_init makes it: its file's, less the folder) */
        if (*q == '\\' || *q == '/' || *q == ':')
            p = q + 1;
    for (i = 0; i < sizeof name - 1 && p[i] && p[i] != '.'; i++)
        name[i] = p[i];
    if (i)
        name[i] = 0;
    switch (bind) {
    case BIND_UNIX_SBRK:
        snprintf(line, sizeof line, "%s can't use GLOS's shared toolkit: it is built with _CRT0_FLAG_UNIX_SBRK.",
                 name);
        break;
    case BIND_NO_MAP:
        snprintf(line, sizeof line, "%s needs GLOS's toolkit %u.%u or later; this GLOS has none. Update GLOS.",
                 name, GUI_SHL_MAJOR, GUI_SHL_MINOR);
        break;
    case BIND_LIMITS:
        snprintf(line, sizeof line, "%s can't start: its memory can't reach GLOS's toolkit.", name);
        break;
    case BIND_MAP:
        if (map_error == GLOS_E_VERSION)
            snprintf(line, sizeof line, "%s needs GLOS's toolkit %u.%u or later; this GLOS has %u.%u. Update GLOS.",
                     name, GUI_SHL_MAJOR, GUI_SHL_MINOR, have_major, have_minor);
        else if (map_error == GLOS_E_NOT_FOUND)
            snprintf(line, sizeof line, "%s needs GLOS's toolkit, %s.SHL in GLOS's folder, and it is missing or "
                     "damaged. Reinstall GLOS.", name, GUI_SHL_NAME);
        else if (map_error == GLOS_E_MEMORY)
            snprintf(line, sizeof line, "%s can't start: there is no memory for GLOS's toolkit.", name);
        else if (map_error == GLOS_E_REFUSED)
            snprintf(line, sizeof line, "%s can't start: GLOS won't map its toolkit into it (its memory, its kind, "
                     "or inside DOS).", name);
        else
            snprintf(line, sizeof line, "%s can't start: GLOS refused it its toolkit (error %d).", name, map_error);
        break;
    case BIND_START:
        snprintf(line, sizeof line, "%s can't start: GLOS's toolkit refused it (its imports).", name);
        break;
    default:
        snprintf(line, sizeof line, "%s called the toolkit before its start.", name);
        break;
    }
    printf("%s\n", line);
    if (bind != BIND_NOT_RUN && glos_init(name, "", "") == 0)
        glos_notify(name, line, 0, 0, 0, 0);
    return -1;
}
