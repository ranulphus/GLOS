/* The shared toolkit's stub (sdk/gui/stub.c; docs/v1/shared-toolkit-plan.md 4.3 and 5.3; step S5; lazy-map) on the
 * host, in make host-test:
 *
 *   shlib_stub_test FILE=bound|refused ...
 *
 * stub.c is compiled into this program (#include) with the guishl.h of the -I it is built with: the tree's
 * (build/sdk/shlib: 1.n, CALC's, NOTEPAD's and SHLTEST's stub) or the test library's (build/sdk/next/shlib: 1.(n+1),
 * SHLNEXT's). What the stub calls of DJGPP and libglos are stand-ins here that record what they are asked; GLOS's MAP
 * is one with the kernel's rule (kernel/dpmi/shlib.c's map_call and file_open: the file's header as glos_shl_check
 * takes it and its name, then GLOS_E_VERSION, have_* said, for another major or an older minor), over the GUI.SHL each
 * argument names. For each file:
 *   - bound: gui_init, the program's first toolkit call, binds (MAP asked for "GUI", the stub's major and minor;
 *     __gui_lib_start's slot handed the stub's import table, its count and its minor) and is the library's (its
 *     slot's), nothing said;
 *   - refused: gui_init says -1; the stub's line on the output ("SHLNEXT needs GLOS's toolkit 1.N or later; this GLOS
 *     has 1.M. Update GLOS.", plan 5.3's words); the program made an app (glos_init, its name) and the same line posted
 *     as a notification (glos_notify: its name the title, the line the text); __gui_lib_start never called.
 * What each argument says is held against the rule as well (a file the rule binds, said to be refused, is this test's
 * mistake, and says so). Then the stub's other ways, on the first file: no GLOS (-1, nothing said, no app), a program
 * built with _CRT0_FLAG_UNIX_SBRK, a GLOS without MAP, the limits not opened, no file (GLOS_E_NOT_FOUND), no memory,
 * MAP refused, the library's start refusing the imports; DJGPP's own argv[0] ("c:/test/shlnext.exe") named as the stub
 * names it; and the import table: imports.list's entries in its order, each the app's own symbol.
 *
 * Lazy mapping (2026-12-31), on the first file the stub binds, through real thunks: build/host/shlib_thunk_[abcd].s,
 * the generated thunks/gui_quit.s with ELF's names (the leading underscore off) and the function's renamed
 * host_thunk_a ... _d, each bound to a slot of this program's (__gui_slot_host_thunk_a ...):
 *   - a program that calls no toolkit function maps nothing (nor opens the limits): the stub has no start of its own
 *     (shlib_test.py: its object has no constructor);
 *   - the first call (host_thunk_a, not gui_init) maps once, starts the library and binds its word, then runs the slot
 *     with the caller's arguments, its answer back; again, straight through the bound word; another function's first
 *     call (b) bound with no second MAP; a structure returned through a thunk (c: the caller's hidden pointer, the
 *     slot's `ret 4`) and a double (d: the x87 stack); gui_init after them the library's, no second MAP;
 *   - two threads calling first: one MAP (the second waits on the stub's lock while the first is inside MAP, then takes
 *     the bound library), both answers right;
 *   - a refused MAP at a first call that isn't gui_init (a child process): the stub's line on the output, the program
 *     made an app and the line posted, exit code 1, the slot never run; without GLOS, its own line, exit 1, no app;
 *   - the variables' way (bound with the library at the first function call, or by __gui_bind first, as SHLTEST does
 *     before main): __gui_bind maps once and binds; a thunk's first call after it, no second MAP. */
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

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
    int maps, starts, slot_inits, inits, notifies, limit_calls, is_app;
    volatile int map_hold, in_map, sleeps;                      /* (two threads: MAP held till the other waits) */
    struct glos_mod_map map;
    const void *const *imports;
    unsigned count, need;
    char init_name[64], title[64], text[256], said[512];
} st;

int _crt0_startup_flags;
int __crt0_argc;
char **__crt0_argv;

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
    st.limit_calls++;
    return st.limits;
}

int glos_sleep(unsigned ms)     /* (the stub's wait for another thread's binding) */
{
    st.sleeps++;
    usleep(ms * 1000);
    return 0;
}

/* GLOS's MAP as the kernel answers it (kernel/dpmi/shlib.c: file_open's header and name, map_call's version rule), the
   part a 32-bit program at its level 1 with its limits open sees. */
static int map_standin(struct glos_mod_map *q)
{
    struct glos_shl_header h;
    FILE *f;
    long len = -1;
    int got = 0, i;
    st.maps++;
    st.map = *q;
    if (st.map_hold) {          /* (inside MAP until the other thread waits on the stub's lock: 2 s at most) */
        st.in_map = 1;
        for (i = 0; i < 2000 && !st.sleeps; i++)
            usleep(1000);
    }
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

int glos_is_app(void)
{
    return st.is_app;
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

/* The thunks (build/host/shlib_thunk_[abcd].s: the generated ones, renamed) and the slots they bind to, this
   program's own; each thunk's word (its two longs: the word, then its slot). */
struct host_big {
    int v[4];
};
int host_thunk_a(int a, int b, const char *s);
int host_thunk_b(int a, int b, const char *s);
struct host_big host_thunk_c(int k);
double host_thunk_d(double x);
extern void *__gui_word_host_thunk_a[2], *__gui_word_host_thunk_b[2], *__gui_word_host_thunk_c[2],
    *__gui_word_host_thunk_d[2];
static volatile int slot_calls;

int __gui_slot_host_thunk_a(int a, int b, const char *s)
{
    __sync_fetch_and_add(&slot_calls, 1);
    return a * 1000 + b * 10 + (int)strlen(s);
}

int __gui_slot_host_thunk_b(int a, int b, const char *s)
{
    __sync_fetch_and_add(&slot_calls, 1);
    return a - b + (int)strlen(s);
}

struct host_big __gui_slot_host_thunk_c(int k)
{
    struct host_big r = { { k, k + 1, k + 2, k + 3 } };
    __sync_fetch_and_add(&slot_calls, 1);
    return r;
}

double __gui_slot_host_thunk_d(double x)
{
    __sync_fetch_and_add(&slot_calls, 1);
    return x / 2;
}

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
    memset((void *)&st, 0, sizeof st);
    st.running = st.has_map = 1;
    st.lib = lib;
    _crt0_startup_flags = 0;
}

static void fresh(const char *argv0)            /* the program started: nothing bound, nothing said; its argv[0] */
{
    static char *argv[2];
    argv[0] = (char *)argv0;
    __crt0_argc = 1;
    __crt0_argv = argv;
    bind = BIND_NOT_RUN;
    bind_lock = 0;
    said = ending = 0;
    map_error = 0;
    have_major = have_minor = 0;
    slot_calls = 0;
}

static void *lazy_words[4];                     /* (each thunk's word as the link left it: its way into the stub) */

static void keep_words(void)                    /* (main's first step, before any call binds one) */
{
    lazy_words[0] = __gui_word_host_thunk_a[0];
    lazy_words[1] = __gui_word_host_thunk_b[0];
    lazy_words[2] = __gui_word_host_thunk_c[0];
    lazy_words[3] = __gui_word_host_thunk_d[0];
}

static void rewind_words(void)                  /* (each word as the link left it, for a program started again) */
{
    __gui_word_host_thunk_a[0] = lazy_words[0];
    __gui_word_host_thunk_b[0] = lazy_words[1];
    __gui_word_host_thunk_c[0] = lazy_words[2];
    __gui_word_host_thunk_d[0] = lazy_words[3];
}

static int start_app(const char *argv0)         /* the program's start, then main's gui_init: its first toolkit call */
{
    char *argv[2];
    argv[0] = (char *)argv0;
    argv[1] = 0;
    fresh(argv0);
    rewind_words();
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
    char said_line[300];
    snprintf(said_line, sizeof said_line, "%s\n", line);
    if (r != -1)
        fail(what, "gui_init %d, not -1", r);
    if (strcmp(st.said, said_line))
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

/* ---- lazy mapping: the thunks' first calls */

static void *first_call(void *arg)
{
    (void)arg;
    return (void *)(long)host_thunk_a(7, 8, "xyz");
}

/* A first call in a child process whose binding is refused: the child's line, its notification and its exit code
   back through a pipe (its exit runs the handler that writes them). */
static int child_fd;

static void child_report(void)
{
    char buf[1024];
    int n = snprintf(buf, sizeof buf, "said=%s|inits=%d %s|notifies=%d %s: %s|slot=%d", st.said, st.inits,
                     st.init_name, st.notifies, st.title, st.text, slot_calls);
    if (write(child_fd, buf, (size_t)n) < 0)
        _exit(9);
}

static void refused_first(const char *what, const char *lib, int running, const char *line, int app)
{
    char got[1024], want[1024];
    int fd[2], status = 0;
    ssize_t n = 0, k;
    pid_t pid;
    fflush(stdout);
    if (pipe(fd) != 0 || (pid = fork()) < 0) {
        fail(what, "no child");
        return;
    }
    if (pid == 0) {
        close(fd[0]);
        child_fd = fd[1];
        ready(lib);
        st.running = running;
        fresh("C:\\TEST\\SHLNEXT.EXE");
        rewind_words();
        atexit(child_report);
        host_thunk_b(1, 2, "never");            /* (the stub ends the program here: exit 1) */
        _exit(8);
    }
    close(fd[1]);
    while (n < (ssize_t)sizeof got - 1 && (k = read(fd[0], got + n, sizeof got - 1 - (size_t)n)) > 0)
        n += k;
    got[n] = 0;
    close(fd[0]);
    waitpid(pid, &status, 0);
    if (app)
        snprintf(want, sizeof want, "said=%s\n|inits=1 SHLNEXT|notifies=1 SHLNEXT: %s|slot=0", line, line);
    else
        snprintf(want, sizeof want, "said=%s\n|inits=0 |notifies=0 : |slot=0", line);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 1 || strcmp(got, want))
        fail(what, "exit %d (status %x), '%s' (want exit 1, '%s')", WIFEXITED(status) ? WEXITSTATUS(status) : -1,
             status, got, want);
}

static void lazy_cases(const char *lib)
{
    pthread_t t1, t2;
    struct host_big big;
    void *r1 = 0, *r2 = 0;
    double half;
    char *argv[2] = { (char *)"C:\\TEST\\SHLNEXT.EXE", 0 };
    int r, i;

    for (i = 0; i < 4; i++)                     /* (as linked: each word's way into the stub, not its slot) */
        if (!lazy_words[i] || lazy_words[i] == (void *)__gui_slot_host_thunk_a || lazy_words[i] == (void *)
            __gui_slot_host_thunk_b || lazy_words[i] == (void *)__gui_slot_host_thunk_c || lazy_words[i] == (void *)
            __gui_slot_host_thunk_d)
            fail("lazy: the words", "thunk %c's word is %p as linked, not its way into the stub", 'a' + i,
                 lazy_words[i]);
    if (__gui_word_host_thunk_a[1] != (void *)__gui_slot_host_thunk_a
        || __gui_word_host_thunk_d[1] != (void *)__gui_slot_host_thunk_d)
        fail("lazy: the words", "a word's second long isn't its slot");

    /* No toolkit call: nothing mapped, nothing opened, nothing said. */
    ready(lib);
    fresh("C:\\TEST\\SHLNEXT.EXE");
    rewind_words();
    if (st.maps || st.limit_calls || st.starts || st.said[0] || bind != BIND_NOT_RUN)
        fail("lazy: no call", "%d MAPs, %d limits, %d starts, said '%s'", st.maps, st.limit_calls, st.starts, st.said);

    /* The first call, a function's not gui_init's: one MAP, the library started, its word bound, the call made. */
    r = host_thunk_a(3, 4, "abcde");
    if (r != 3045 || slot_calls != 1 || st.maps != 1 || st.starts != 1 || st.limit_calls != 1
        || __gui_word_host_thunk_a[0] != (void *)__gui_slot_host_thunk_a || st.said[0] || st.inits)
        fail("lazy: the first call", "%d (want 3045), the slot run %d times, %d MAPs, %d starts, %d limits, word %s, "
             "said '%s', %d glos_init", r, slot_calls, st.maps, st.starts, st.limit_calls,
             __gui_word_host_thunk_a[0] == (void *)__gui_slot_host_thunk_a ? "bound" : "not bound", st.said, st.inits);
    if (st.maps != 1 || strcmp(st.map.name, GUI_SHL_NAME) || st.map.major != GUI_SHL_MAJOR
        || st.map.minor != GUI_SHL_MINOR || st.imports != __gui_imports || st.count != GUI_SHL_IMPORTS
        || st.need != GUI_SHL_MINOR)
        fail("lazy: the first call", "MAP asked for '%.12s' %u.%u; the start handed %u imports, minor %u", st.map.name,
             st.map.major, st.map.minor, st.count, st.need);
    r = host_thunk_a(5, 6, "");                 /* (straight through its bound word) */
    if (r != 5060 || slot_calls != 2 || st.maps != 1 || st.starts != 1)
        fail("lazy: again", "%d (want 5060), the slot run %d times, %d MAPs", r, slot_calls, st.maps);
    r = host_thunk_b(9, 4, "ab");               /* (another function's first call: bound, no MAP) */
    big = host_thunk_c(40);                     /* (a structure back: the caller's hidden pointer) */
    half = host_thunk_d(5.0);                   /* (a double back: the x87 stack) */
    if (r != 7 || big.v[0] != 40 || big.v[3] != 43 || half != 2.5 || st.maps != 1 || st.starts != 1
        || __gui_word_host_thunk_b[0] != (void *)__gui_slot_host_thunk_b
        || __gui_word_host_thunk_c[0] != (void *)__gui_slot_host_thunk_c
        || __gui_word_host_thunk_d[0] != (void *)__gui_slot_host_thunk_d)
        fail("lazy: other functions", "b %d (want 7), c %d..%d (want 40..43), d %g (want 2.5), %d MAPs", r, big.v[0],
             big.v[3], half, st.maps);
    big = host_thunk_c(1);                      /* (again, bound: the struct's way through the word alone) */
    r = gui_init(1, argv);                      /* (gui_init after them: the library's, no second MAP) */
    if (big.v[0] != 1 || big.v[3] != 4 || r != 0 || st.slot_inits != 1 || st.maps != 1 || st.starts != 1)
        fail("lazy: gui_init after", "c %d..%d, gui_init %d, the library's %d times, %d MAPs", big.v[0], big.v[3], r,
             st.slot_inits, st.maps);
    printf("shlib_stub_test: stub %u.%u: lazy: no call, no MAP; the first call (not gui_init) maps once, binds and "
           "runs its slot; again straight; others bound with no MAP (a structure, a double back); gui_init after: the "
           "library's\n", GUI_SHL_MAJOR, GUI_SHL_MINOR);

    /* Two threads calling first: one MAP; the second waits on the stub's lock while the first is in MAP. */
    ready(lib);
    fresh("C:\\TEST\\SHLNEXT.EXE");
    rewind_words();
    st.map_hold = 1;
    if (pthread_create(&t1, 0, first_call, 0) == 0) {
        for (i = 0; i < 2000 && !st.in_map; i++)
            usleep(1000);
        if (pthread_create(&t2, 0, first_call, 0) == 0)
            pthread_join(t2, &r2);
        pthread_join(t1, &r1);
    }
    if ((long)r1 != 7083 || (long)r2 != 7083 || st.maps != 1 || st.starts != 1 || !st.in_map || !st.sleeps
        || slot_calls != 2)
        fail("lazy: two threads", "answers %ld and %ld (want 7083), %d MAPs, %d starts, in MAP %d, the second waited "
             "%d times, the slot run %d times", (long)r1, (long)r2, st.maps, st.starts, st.in_map, st.sleeps,
             slot_calls);
    else
        printf("shlib_stub_test: stub %u.%u: lazy: two threads calling first: one MAP (the second waited %d ms on the "
               "lock), both answers right\n", GUI_SHL_MAJOR, GUI_SHL_MINOR, st.sleeps);

    /* A refused MAP at the first call (not gui_init): the line, the notification, exit 1, the slot never run. */
    refused_first("lazy: refused at the first call", "build/host/shlib/no-such/GUI.SHL", 1, "SHLNEXT needs GLOS's "
                  "toolkit, GUI.SHL in GLOS's folder, and it is missing or damaged. Reinstall GLOS.", 1);
    refused_first("lazy: no GLOS at the first call", lib, 0, "SHLNEXT needs GLOS's toolkit, and GLOS isn't running.",
                  0);
    printf("shlib_stub_test: stub %u.%u: lazy: a first call refused: its line said and posted, exit 1, the slot never "
           "run; without GLOS its own line, exit 1, no app\n", GUI_SHL_MAJOR, GUI_SHL_MINOR);

    /* The variables' way: __gui_bind first (a program reading an exported variable before its first call). */
    ready(lib);
    fresh("C:\\TEST\\SHLNEXT.EXE");
    rewind_words();
    r = __gui_bind();
    i = host_thunk_a(1, 1, "a");
    if (r != 0 || st.maps != 1 || st.starts != 1 || i != 1011 || __gui_bind() != 0 || st.maps != 1)
        fail("lazy: __gui_bind", "%d, %d MAPs, %d starts, then the first call %d (want 1011)", r, st.maps, st.starts,
             i);
    else
        printf("shlib_stub_test: stub %u.%u: lazy: __gui_bind first maps once (the variables there); a first call "
               "after it, no MAP\n", GUI_SHL_MAJOR, GUI_SHL_MINOR);
}

int main(int argc, char **argv)
{
    char first[256];
    int i;
    if (argc < 2) {
        fprintf(stderr, "usage: shlib_stub_test FILE=bound|refused ...\n");
        return 2;
    }
    keep_words();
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
        if (start_refused(first)) {
            lazy_cases(first);
            break;
        }
    }
    if (i == argc)
        fail("lazy", "no file the stub binds");
    printf("shlib_stub_test: stub %u.%u: %d failures\n", GUI_SHL_MAJOR, GUI_SHL_MINOR, failures);
    return failures != 0;
}
