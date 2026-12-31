/* The shared toolkit's stub (docs/v1/shared-toolkit-plan.md 4.3, 5.2 and 5.3; step S1): what an app linked with
 * build/sdk/libguis.a, in place of libgui.a, has of the toolkit.
 *
 *   abs.o (tools/mkshlib.py's abs.s)  each slot of GUI.SHL's jump table at its absolute address in the window
 *                                     (__gui_slot_NAME), and each exported variable at its place: the app reads
 *                                     the variables there.
 *   NAME.o (thunks/NAME.s, generated) each exported function but gui_init, a member of its own (an app links those it
 *                                     calls): `jmp *` its word, which leads here (__gui_resolve) until the
 *                                     function's first call and to its slot from then on.
 *   stub.o (this file)                the import table (__gui_imports, the app's own pointers in
 *                                     sdk/gui/imports.list's order), the minor the app needs (its SDK's), the
 *                                     binding (__gui_bind: GUI.SHL mapped at the program's first toolkit call), the
 *                                     thunks' resolver, and gui_init, the one export that is the stub's own function.
 *
 * Mapped lazily (2026-12-31, the owner's optional item, GLOS's agreed design): the first call of any toolkit function
 * maps GUI.SHL (MAP), starts the library with the app's imports, binds that function's word and goes on into it with
 * the caller's arguments and return address; every other function's word is bound at its own first call, from then
 * with no MAP and no lock. So a program that never calls the toolkit (DISKS -backup and -restore, PKG's commands,
 * WEB -dump, PLAYER -time) never maps it: no load, and it runs with GUI.SHL missing or damaged. For an app, nothing
 * changes as GLOS sees it: its first toolkit call is gui_init, so MAP still comes before the library's gui_init makes
 * it an app (INIT), from the same thread, after crt0 instead of before main. A refused MAP is said at the first toolkit
 * call: gui_init's line and -1 as before; any other function's first call says the same line and ends the program
 * (exit 1), having nothing to call. The variables are bound with the library, at the first function call: a program
 * must call a toolkit function (gui_init) before it reads one (none of the 22 shared apps reads one before: each calls
 * gui_init first, and their headless ways read none), or call __gui_bind() itself first, as SHLTEST does before main.
 *
 * GLOS's note (2026-12-31): the library's window (the program's base plus GLOS_MOD_AT, 7F400000h) is not reserved by
 * the DPMI allocator; mapping before main reserved it only by taking it first. DPMI blocks grow upward from 4 MB, so a
 * program would need about 2 GB of allocations before its first toolkit call to collide with it, which the memory caps
 * rule out.
 *
 * DJGPP's only: never in libgui.a or the host's builds. An app linked with it is linked with libglos's lock too
 * (@build/sdk/gloswrap.opt, plan 4.3): the table names glos_libc_lock, and its malloc is then __wrap_malloc.
 *
 * Built in S1; linked into the Makefile's SHARED_APPS since S3 (CALC first) and GUITESTS. MAP is API 2.32's (S2). */
#include <crt0.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glos/glos.h>
#include <glos/gui.h>
#include <glos/shlib.h>

#include "guishl.h"             /* (tools/mkshlib.py --generate, build/sdk/shlib: GUI_SHL_MAJOR, _MINOR, _IMPORTS,
                                   _IMPORT_LIST) */

int __glos_open_limits(void);   /* libglos (gloswrap.c) */
int __gui_slot_lib_start(const void *const *imports, unsigned count, unsigned need);  /* (abs.s) slot 0 */
int __gui_slot_gui_init(int argc, char **argv);                                     /* (abs.s) gui_init's slot */
int __gui_bind(void);
void __gui_bound(void);
void __gui_lazy(void);

/* The import table: each name as the app's own link has it (with --wrap, the C library's under libglos's lock). By
   its assembler name, so that no header's declaration of it is needed or contradicted. */
#define GUI_IMPORT_SYM(n) extern const char __gui_import_##n[] __asm__("_" #n);
GUI_SHL_IMPORT_LIST(GUI_IMPORT_SYM)
#define GUI_IMPORT_PTR(n) __gui_import_##n,
const void *const __gui_imports[GUI_SHL_IMPORTS] = { GUI_SHL_IMPORT_LIST(GUI_IMPORT_PTR) };
const unsigned __gui_need_minor = GUI_SHL_MINOR;       /* what this app needs: its SDK's minor (plan 5.3) */

/* ---- MODULES' MAP (plan 5.1; API 2.32: include/glos/api.h's GLOS_MOD_MAP and struct glos_mod_map). MAP refuses
   (GLOS_E_REFUSED) a client above level 1, a 16-bit one, CS's base unlike DS's, a CS or DS limit below the window's
   end (7F7FFFFFh: __glos_open_limits opens CS, DS and the alias first), a window that isn't free, a second MAP, and
   a call inside DOS; GLOS_E_VERSION for an older library or another major (with have_*), GLOS_E_NOT_FOUND for no
   file or a damaged one, GLOS_E_MEMORY. A GLOS before 2.32 has no MAP: VERSION's bit for it (MODULES' function 0,
   kernel/app/api2.c's version()) is clear. (API 2.42, GLOS's, the owner's choice of 2026-12-20: an update keeps the
   GUI.SHL before it as GUI.PRV, and MAP maps that when GUI.SHL is missing or damaged; GLOS_E_DAMAGED when GUI.SHL is
   damaged and there is no GUI.PRV to fall back to. Before 2.42 a damaged file is GLOS_E_NOT_FOUND, as here.) */
#ifndef GLOS_E_DAMAGED
#define GLOS_E_DAMAGED GLOS_E_NOT_FOUND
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

/* ---- binding, at the first toolkit call (plan 4.3) */
enum {
    BIND_NOT_RUN,               /* (no toolkit call yet) */
    BIND_OK,
    BIND_NO_GLOS,               /* not under GLOS: gui_init says -1 as the static toolkit's does */
    BIND_UNIX_SBRK,             /* _CRT0_FLAG_UNIX_SBRK: sbrk may move the first block, and the base with it */
    BIND_NO_MAP,                /* a GLOS without MODULES' MAP: older than shared libraries */
    BIND_LIMITS,                /* CS, DS and the alias not opened to the window */
    BIND_MAP,                   /* MAP refused it: map_error says why (GLOS_E_VERSION: have_* say what GLOS has), or
                                   GLOS_E_REFUSED for a library mapped elsewhere than the window */
    BIND_START                  /* the library refused the app's imports (__gui_lib_start) */
};
static volatile int bind = BIND_NOT_RUN;
static int map_error;
static unsigned have_major, have_minor;
static volatile unsigned bind_lock;    /* (1: a thread is binding; the kernel refuses a second MAP, "mapped") */
static int said, ending;                /* (gui_stub_say's line said; __gui_lazy ending the program) */

static void gui_stub_bind(void)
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
        map_error = r ? r : GLOS_E_REFUSED;
        have_major = m.have_major;
        have_minor = m.have_minor;
        bind = BIND_MAP;
        return;
    }
    bind = __gui_slot_lib_start(__gui_imports, GUI_SHL_IMPORTS, GUI_SHL_MINOR) == 0 ? BIND_OK : BIND_START;
}

/* A debugger's hook: called once, on the thread that bound the library, as soon as it is mapped and started (its
   code and the exported variables there from then on). gdb: `break __gui_bound`, then a breakpoint in GUI.COF's code
   (Loop A's shlib-gdb stops here before it sets one at the library's gui_button). */
void __attribute__((noinline)) __gui_bound(void)
{
    __asm__ __volatile__("" ::: "memory");
}

/* The library mapped and started, here if not yet (once, whichever thread asks first: the others wait for it): 0, or
   -1 when it can't be (bind says why; nothing said, nor tried again). The thunks' way in, gui_init's, and a program's
   own when it wants the library before its first toolkit call (to read an exported variable first: SHLTEST). */
int __gui_bind(void)
{
    unsigned held = 1;
    if (bind == BIND_OK)
        return 0;
    __asm__ __volatile__("xchgl %0, %1" : "+r"(held), "+m"(bind_lock) :: "memory");
    while (held) {              /* (another thread is binding: only an app has threads, so glos_sleep is there) */
        glos_sleep(1);
        held = 1;
        __asm__ __volatile__("xchgl %0, %1" : "+r"(held), "+m"(bind_lock) :: "memory");
    }
    if (bind == BIND_NOT_RUN) {
        gui_stub_bind();
        if (bind == BIND_OK)
            __gui_bound();
    }
    __asm__ __volatile__("" ::: "memory");
    bind_lock = 0;
    return bind == BIND_OK ? 0 : -1;
}

/* Why the library couldn't be bound, as `name` (argv[0], less its folder and extension) would say it: on the program's
   output once and, once the program is an app (made one here when it isn't yet), in a notification (seen when the
   desktop started it). Without GLOS only gui_init's -1 has nothing to say (as the static toolkit's gui_init): a
   later toolkit call does. */
static void gui_stub_say(const char *argv0)
{
    char name[32] = "App", line[200];
    const char *p = argv0 ? argv0 : "", *q;
    unsigned i;
    if (said)
        return;
    said = 1;
    for (q = p; *q; q++)                /* (the program's name as gui_init makes it: its file's, less the folder) */
        if (*q == '\\' || *q == '/' || *q == ':')
            p = q + 1;
    for (i = 0; i < sizeof name - 1 && p[i] && p[i] != '.'; i++)
        name[i] = p[i];
    if (i)
        name[i] = 0;
    switch (bind) {
    case BIND_NO_GLOS:
        snprintf(line, sizeof line, "%s needs GLOS's toolkit, and GLOS isn't running.", name);
        break;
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
        else if (map_error == GLOS_E_NOT_FOUND || map_error == GLOS_E_DAMAGED)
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
    default:                            /* (BIND_START) */
        snprintf(line, sizeof line, "%s can't start: GLOS's toolkit refused it (its imports).", name);
        break;
    }
    printf("%s\n", line);
    if (bind != BIND_NO_GLOS && (glos_is_app() || glos_init(name, "", "") == 0))
        glos_notify(name, line, 0, 0, 0, 0);
}

/* gui_init: the stub's own function (plan 5.2), and an app's first toolkit call. Bound (here, at once, if not yet), the
   library's; not, the reason said (gui_stub_say) and -1: the app ends as without GLOS (plan 5.3). Without GLOS, -1
   alone, as the static toolkit's gui_init. */
int gui_init(int argc, char **argv)
{
    if (__gui_bind() == 0)
        return __gui_slot_gui_init(argc, argv);
    if (bind != BIND_NO_GLOS)
        gui_stub_say(argc > 0 ? argv[0] : "");
    return -1;
}

/* A thunk's first call (__gui_resolve's, below): returns with the library bound, or never. Not bound, there is
   nothing to call: the reason said as gui_init says it, and the program ended (exit 1; at once if this comes again
   while it ends, from an atexit function's toolkit call). */
void __gui_lazy(void)
{
    if (__gui_bind() == 0)
        return;
    if (ending)
        _exit(1);
    ending = 1;
    gui_stub_say(__crt0_argc > 0 && __crt0_argv ? __crt0_argv[0] : "");
    fflush(stdout);
    exit(1);
}

/* The thunks' resolver. A thunk not yet bound (thunks/NAME.s) pushes the address of its word (two longs: the word,
   then the slot it binds to) and jumps here, so the stack is the word's address, then the caller's return address
   and its arguments, as cdecl left them. EAX, ECX and EDX are kept (cdecl passes nothing in them, but they cost
   nothing), EBX, ESI, EDI and EBP are the C function's to keep, and the stack is aligned for it; then the word is
   bound to its slot and the slot's address put where the word's was, so that RET goes into the slot with the
   caller's return address on top and its arguments under it, untouched: the function runs as if called directly. */
#define GUI_STUB_STR2(x) #x
#define GUI_STUB_STR(x) GUI_STUB_STR2(x)
#define GUI_STUB_SYM(n) GUI_STUB_STR(__USER_LABEL_PREFIX__) #n
__asm__(
    "\t.text\n"
    "\t.globl " GUI_STUB_SYM(__gui_resolve) "\n"
    GUI_STUB_SYM(__gui_resolve) ":\n"
    "\tpushl %eax\n"
    "\tpushl %ecx\n"
    "\tpushl %edx\n"
    "\tpushl %ebp\n"
    "\tmovl %esp, %ebp\n"
    "\tandl $-16, %esp\n"
    "\tcld\n"
    "\tcall " GUI_STUB_SYM(__gui_lazy) "\n"
    "\tmovl %ebp, %esp\n"
    "\tpopl %ebp\n"
    "\tmovl 12(%esp), %eax\n"           /* (the word's address) */
    "\tmovl 4(%eax), %ecx\n"            /* (its slot) */
    "\tmovl %ecx, (%eax)\n"             /* (bound: the next call goes straight there) */
    "\tmovl %ecx, 12(%esp)\n"           /* (... and this one) */
    "\tpopl %edx\n"
    "\tpopl %ecx\n"
    "\tpopl %eax\n"
    "\tret\n");
