/* The shared toolkit's stub (sdk/gui/stub.c; docs/v1/shared-toolkit-plan.md 4.3 and 5.3; step S5) on the host, in
 * make host-test:
 *
 *   shlib_stub_test FILE=bound|refused ...
 *
 * stub.c is compiled into this program (#include) with the guishl.h of the -I it is built with: the tree's
 * (build/sdk/shlib: 1.n, CALC's, NOTEPAD's and SHLTEST's stub) or the test library's (build/sdk/next/shlib: 1.(n+1),
 * SHLNEXT's). What the stub calls of DJGPP and libglos are stand-ins here that record what they are asked; GLOS's MAP
 * is one with the kernel's rule (kernel/dpmi/shlib.c's map_call and file_open: the file's header as glos_shl_check
 * takes it and its name, then GLOS_E_VERSION, have_* said, for another major or an older minor), over the GUI.SHL each
 * argument names. For each file:
 *   - bound: the constructor binds (MAP asked for "GUI", the stub's major and minor; __gui_lib_start's slot handed the
 *     stub's import table, its count and its minor) and gui_init is the library's (its slot's), nothing said;
 *   - refused: gui_init says -1; the stub's line on the output ("SHLNEXT needs GLOS's toolkit 1.N or later; this GLOS
 *     has 1.M. Update GLOS.", plan 5.3's words); the program made an app (glos_init, its name) and the same line posted
 *     as a notification (glos_notify: its name the title, the line the text); __gui_lib_start never called.
 * What each argument says is held against the rule as well (a file the rule binds, said to be refused, is this test's
 * mistake, and says so). Then the stub's other ways, on the first file: no GLOS (-1, nothing said, no app), a program
 * built with _CRT0_FLAG_UNIX_SBRK, a GLOS without MAP, the limits not opened, no file (GLOS_E_NOT_FOUND), no memory,
 * MAP refused, the library's start refusing the imports; DJGPP's own argv[0] ("c:/test/shlnext.exe") named as the stub
 * names it; and the import table: imports.list's entries in its order, each the app's own symbol. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glos/glos.h"
#include "glos/gui.h"
#include "glos/shlib.h"

static int stub_printf(const char *fmt, ...);
#define printf stub_printf      /* (the stub's line: recorded) */
#include "../../sdk/gui/stub.c"
#undef printf

static int failures;

/* ---- the stand-ins, and what they were asked */

static struct {
    int running, has_map, limits, start_result, map_force;     /* (map_force: MAP's answer, the file aside) */
    const char *lib;                                            /* the GUI.SHL MAP reads (0: none) */
    int maps, starts, slot_inits, inits, notifies;
    struct glos_mod_map map;
    const void *const *imports;
    unsigned count, need;
    char init_name[64], title[64], text[256], said[512];
} st;

int _crt0_startup_flags;

static int stub_printf(const char *fmt, ...)
{
    size_t n = strlen(st.said);
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsnprintf(st.said + n, sizeof st.said - n, fmt, ap);
    va_end(ap);
    return r;
}

int glos_running(void)
{
    return st.running;
}

int glos_version(struct glos_version *v)
{
    unsigned size = v->size;
    memset(v, 0, sizeof *v);
    v->size = size;
    v->major = GLOS_MAJOR;
    v->minor = GLOS_MINOR;
    if (st.has_map)             /* (VERSION's bit for MODULES' MAP: kernel/app/api2.c's version()) */
        v->functions[GLOS_FN_AREA(GLOS_MOD_MAP)][(GLOS_MOD_MAP & 0xFFu) / 32] |= 1u << ((GLOS_MOD_MAP & 0xFFu) % 32);
    return 0;
}

int __glos_open_limits(void)
{
    return st.limits;
}

/* GLOS's MAP as the kernel answers it (kernel/dpmi/shlib.c: file_open's header and name, map_call's version rule), the
   part a 32-bit program at its level 1 with its limits open sees. */
static int map_standin(struct glos_mod_map *q)
{
    struct glos_shl_header h;
    FILE *f;
    long len = -1;
    int got = 0;
    st.maps++;
    st.map = *q;
    q->have_major = q->have_minor = q->at = q->data_at = 0;
    if (st.map_force)
        return st.map_force;
    if (!st.lib || !(f = fopen(st.lib, "rb")))
        return GLOS_E_NOT_FOUND;
    if (fseek(f, 0, SEEK_END) == 0 && (len = ftell(f)) >= 0 && fseek(f, 0, SEEK_SET) == 0)
        got = fread(&h, sizeof h, 1, f) == 1;
    fclose(f);
    if (!got || glos_shl_check(&h, (unsigned)len) || strncmp(h.name, q->name, GLOS_SHL_NAME_LEN))
        return GLOS_E_NOT_FOUND;
    q->have_major = h.major, q->have_minor = h.minor;
    if (h.major != q->major || h.minor < q->minor)      /* (map_call's, as it is there) */
        return GLOS_E_VERSION;
    q->at = GLOS_MOD_AT, q->data_at = GLOS_MOD_DATA_AT;
    return 0;
}

int glos_call(unsigned fn, void *s)
{
    return fn == GLOS_MOD_MAP ? map_standin(s) : GLOS_E_FUNCTION;
}

int glos_init(const char *name, const char *help, const char *category)
{
    (void)help;
    (void)category;
    st.inits++;
    snprintf(st.init_name, sizeof st.init_name, "%s", name);
    return 0;
}

glos_handle glos_notify(const char *title, const char *text, const char *action1, const char *action2,
                        const unsigned *icon, unsigned seconds)
{
    st.notifies++;
    snprintf(st.title, sizeof st.title, "%s", title ? title : "(none)");
    snprintf(st.text, sizeof st.text, "%s", text ? text : "(none)");
    return action1 || action2 || icon || seconds ? 0 : 1;      /* (the stub asks for none of them) */
}

int __gui_slot_lib_start(const void *const *imports, unsigned count, unsigned need)
{
    st.starts++;
    st.imports = imports;
    st.count = count;
    st.need = need;
    return st.start_result;
}

int __gui_slot_gui_init(int argc, char **argv)          /* (the library's gui_init) */
{
    (void)argc;
    (void)argv;
    st.slot_inits++;
    return 0;
}

/* The import table's entries: the app's own symbols (the stub names each by its assembler name, _NAME). */
#define HOST_IMPORT(n) const char __gui_import_##n[1] = { 0 };
GUI_SHL_IMPORT_LIST(HOST_IMPORT)
#define HOST_IMPORT_ROW(n) { #n, __gui_import_##n },
static const struct {
    const char *name;
    const void *at;
} host_imports[] = { GUI_SHL_IMPORT_LIST(HOST_IMPORT_ROW) };

/* ---- the cases */

static void fail(const char *what, const char *fmt, ...)
{
    va_list ap;
    printf("shlib_stub_test: FAIL stub %u.%u, %s: ", GUI_SHL_MAJOR, GUI_SHL_MINOR, what);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    failures++;
}

static void ready(const char *lib)              /* a GLOS with MAP and the file, the program built as an app is */
{
    memset(&st, 0, sizeof st);
    st.running = st.has_map = 1;
    st.lib = lib;
    _crt0_startup_flags = 0;
}

static int start_app(const char *argv0)              /* the program's start: the constructor, then main's gui_init */
{
    char *argv[2];
    argv[0] = (char *)argv0;
    argv[1] = 0;
    bind = BIND_NOT_RUN;
    map_error = 0;
    have_major = have_minor = 0;
    gui_stub_bind();
    return gui_init(1, argv);
}

static void bound(const char *what, int r)
{
    if (r != 0 || st.slot_inits != 1)
        fail(what, "gui_init %d, the library's gui_init called %d times (not bound)", r, st.slot_inits);
    if (st.maps != 1 || strcmp(st.map.name, GUI_SHL_NAME) || st.map.major != GUI_SHL_MAJOR
        || st.map.minor != GUI_SHL_MINOR || st.map.size != sizeof st.map)
        fail(what, "MAP asked %d times, for '%.12s' %u.%u (size %u)", st.maps, st.map.name, st.map.major, st.map.minor,
             st.map.size);
    if (st.starts != 1 || st.imports != __gui_imports || st.count != GUI_SHL_IMPORTS || st.need != GUI_SHL_MINOR)
        fail(what, "__gui_lib_start called %d times, with %s, %u imports, minor %u", st.starts,
             st.imports == __gui_imports ? "the stub's table" : "another table", st.count, st.need);
    if (st.said[0] || st.inits || st.notifies)
        fail(what, "said '%s', %d glos_init, %d notifications", st.said, st.inits, st.notifies);
}

/* gui_init -1, the line said and posted, as the program named `name`; started tells whether the library's start may
   have been called (only for its own refusal) */
static void refused(const char *what, int r, const char *name, const char *line, int started)
{
    char said[300];
    snprintf(said, sizeof said, "%s\n", line);
    if (r != -1)
        fail(what, "gui_init %d, not -1", r);
    if (strcmp(st.said, said))
        fail(what, "said '%s', not '%s'", st.said, line);
    if (st.inits != 1 || strcmp(st.init_name, name))
        fail(what, "%d glos_init, as '%s' (not one, as '%s')", st.inits, st.init_name, name);
    if (st.notifies != 1 || strcmp(st.title, name) || strcmp(st.text, line))
        fail(what, "%d notifications, '%s': '%s'", st.notifies, st.title, st.text);
    if (st.starts != started || st.slot_inits)
        fail(what, "the library's start called %d times, its gui_init %d", st.starts, st.slot_inits);
}

static int header(const char *path, struct glos_shl_header *h)
{
    FILE *f = fopen(path, "rb");
    int ok = f && fread(h, sizeof *h, 1, f) == 1;
    if (f)
        fclose(f);
    return ok;
}

static void file_case(const char *arg)
{
    char path[256], line[200], what[300];
    const char *eq = strrchr(arg, '=');
    struct glos_shl_header h;
    int want, rule, r;
    if (!eq || (strcmp(eq + 1, "bound") && strcmp(eq + 1, "refused")) || (size_t)(eq - arg) >= sizeof path) {
        fail(arg, "an argument is FILE=bound or FILE=refused");
        return;
    }
    memcpy(path, arg, (size_t)(eq - arg));
    path[eq - arg] = 0;
    want = !strcmp(eq + 1, "bound");
    if (!header(path, &h)) {
        fail(path, "can't be read (make shlib shlib-next)");
        return;
    }
    snprintf(what, sizeof what, "%s (%u.%u)", path, h.major, h.minor);
    rule = h.major == GUI_SHL_MAJOR && h.minor >= __gui_need_minor;
    if (rule != want)
        fail(what, "said %s, but the rule (the same major, this minor or later) %s it", eq + 1,
             rule ? "binds" : "refuses");
    ready(path);
    r = start_app("C:\\TEST\\SHLNEXT.EXE");
    if (rule) {
        bound(what, r);
        printf("shlib_stub_test: stub %u.%u on %s: bound, %u imports handed to the library's start\n", GUI_SHL_MAJOR,
               GUI_SHL_MINOR, what, st.count);
        return;
    }
    snprintf(line, sizeof line, "SHLNEXT needs GLOS's toolkit %u.%u or later; this GLOS has %u.%u. Update GLOS.",
             GUI_SHL_MAJOR, GUI_SHL_MINOR, h.major, h.minor);
    refused(what, r, "SHLNEXT", line, 0);
    printf("shlib_stub_test: stub %u.%u on %s: refused: '%s', said and posted as SHLNEXT's notification\n",
           GUI_SHL_MAJOR, GUI_SHL_MINOR, what, line);
}

static void other_cases(const char *lib)
{
    char line[200];
    int r;

    ready(lib);                                 /* no GLOS: -1, as the static toolkit's gui_init; no line, no app */
    st.running = 0;
    r = start_app("C:\\TEST\\SHLNEXT.EXE");
    if (r != -1 || st.said[0] || st.inits || st.notifies || st.maps)
        fail("no GLOS", "gui_init %d, said '%s', %d glos_init, %d notifications, %d MAPs", r, st.said, st.inits,
             st.notifies, st.maps);

    ready(lib);
    _crt0_startup_flags = _CRT0_FLAG_UNIX_SBRK;
    r = start_app("C:\\TEST\\SHLNEXT.EXE");
    refused("UNIX_SBRK", r, "SHLNEXT", "SHLNEXT can't use GLOS's shared toolkit: it is built with _CRT0_FLAG_UNIX_SBRK.",
            0);
    if (st.maps)
        fail("UNIX_SBRK", "MAP asked");

    ready(lib);
    st.has_map = 0;
    r = start_app("C:\\TEST\\SHLNEXT.EXE");
    snprintf(line, sizeof line, "SHLNEXT needs GLOS's toolkit %u.%u or later; this GLOS has none. Update GLOS.",
             GUI_SHL_MAJOR, GUI_SHL_MINOR);
    refused("a GLOS without MAP", r, "SHLNEXT", line, 0);

    ready(lib);
    st.limits = -1;
    r = start_app("C:\\TEST\\SHLNEXT.EXE");
    refused("limits", r, "SHLNEXT", "SHLNEXT can't start: its memory can't reach GLOS's toolkit.", 0);

    ready("build/host/shlib/no-such/GUI.SHL");
    r = start_app("C:\\TEST\\SHLNEXT.EXE");
    refused("no file", r, "SHLNEXT", "SHLNEXT needs GLOS's toolkit, GUI.SHL in GLOS's folder, and it is missing or "
            "damaged. Reinstall GLOS.", 0);

    ready(lib);
    st.map_force = GLOS_E_MEMORY;
    r = start_app("C:\\TEST\\SHLNEXT.EXE");
    refused("no memory", r, "SHLNEXT", "SHLNEXT can't start: there is no memory for GLOS's toolkit.", 0);

    ready(lib);
    st.map_force = GLOS_E_REFUSED;
    r = start_app("C:\\TEST\\SHLNEXT.EXE");
    refused("MAP refused", r, "SHLNEXT", "SHLNEXT can't start: GLOS won't map its toolkit into it (its memory, its "
            "kind, or inside DOS).", 0);

    ready(lib);                                 /* (DJGPP's argv[0]: the stub names the program by its file's name) */
    st.has_map = 0;
    r = start_app("c:/test/shlnext.exe");
    snprintf(line, sizeof line, "shlnext needs GLOS's toolkit %u.%u or later; this GLOS has none. Update GLOS.",
             GUI_SHL_MAJOR, GUI_SHL_MINOR);
    refused("DJGPP's argv[0]", r, "shlnext", line, 0);
    printf("shlib_stub_test: stub %u.%u: no GLOS, UNIX_SBRK, no MAP, the limits, no file, no memory, MAP refused: each "
           "its line, said and posted\n", GUI_SHL_MAJOR, GUI_SHL_MINOR);
}

static int start_refused(const char *lib)       /* a file the stub binds: the library's start refuses its imports */
{
    struct glos_shl_header h;
    int r;
    if (!header(lib, &h) || h.major != GUI_SHL_MAJOR || h.minor < __gui_need_minor)
        return 0;
    ready(lib);
    st.start_result = -1;
    r = start_app("C:\\TEST\\SHLNEXT.EXE");
    refused("the library's start refused", r, "SHLNEXT", "SHLNEXT can't start: GLOS's toolkit refused it (its imports).",
            1);
    printf("shlib_stub_test: stub %u.%u on %s: the library's start refusing its imports: its line, said and posted\n",
           GUI_SHL_MAJOR, GUI_SHL_MINOR, lib);
    return 1;
}

static void imports_case(void)
{
    unsigned i, n = sizeof host_imports / sizeof host_imports[0];
    if (n != GUI_SHL_IMPORTS)
        fail("imports", "%u in guishl.h's list, GUI_SHL_IMPORTS %u", n, GUI_SHL_IMPORTS);
    for (i = 0; i < n && i < GUI_SHL_IMPORTS; i++)
        if (__gui_imports[i] != host_imports[i].at) {
            fail("imports", "entry %u isn't %s, the app's own", i, host_imports[i].name);
            break;
        }
    if (__gui_need_minor != GUI_SHL_MINOR)
        fail("imports", "__gui_need_minor %u, not %u", __gui_need_minor, GUI_SHL_MINOR);
    printf("shlib_stub_test: stub %u.%u: its import table the app's own %u, in imports.list's order (the last %s); it "
           "needs 1.%u\n", GUI_SHL_MAJOR, GUI_SHL_MINOR, n, n ? host_imports[n - 1].name : "none", __gui_need_minor);
}

int main(int argc, char **argv)
{
    char first[256];
    int i;
    if (argc < 2) {
        fprintf(stderr, "usage: shlib_stub_test FILE=bound|refused ...\n");
        return 2;
    }
    imports_case();
    for (i = 1; i < argc; i++)
        file_case(argv[i]);
    snprintf(first, sizeof first, "%s", argv[1]);
    if (strrchr(first, '='))
        *strrchr(first, '=') = 0;
    other_cases(first);
    for (i = 1; i < argc; i++) {                /* (on the first file it binds) */
        snprintf(first, sizeof first, "%s", argv[i]);
        if (strrchr(first, '='))
            *strrchr(first, '=') = 0;
        if (start_refused(first))
            break;
    }
    printf("shlib_stub_test: stub %u.%u: %d failures\n", GUI_SHL_MAJOR, GUI_SHL_MINOR, failures);
    return failures != 0;
}
