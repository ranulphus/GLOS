/* SHLTEST: the shared toolkit as an app has it (docs/v1/shared-toolkit-plan.md, step S2's tests; API 2.32's
 * MODULES). Linked with build/sdk/libguis.a, the stub, in place of libgui.a (plan 7: with libglos's lock,
 * @build/sdk/gloswrap.opt, and its map checked by tools/wrapcheck.py). The stub maps GUI.SHL at a program's first
 * toolkit call (since 2026-12-31: lazy-map); SHLTEST asks it to before main (its constructor's __gui_bind), as the stub
 * did for every program before, in every mode but lazy: its modes read the library's variables and code before
 * gui_init, and the gdbshl case's gdb writes into its code at main. Run by tests/loopa/jobs.py's shlib suite (make
 * loopa-shlib) over SSH; it writes on stdout, a line `SHLTEST MODE ...` at its end, and its exit code is 0 when every
 * check held.
 *
 *   SHLTEST map        the library's data as the file has it before gui_init (gui_theme "slate", gui_font the
 *                      library's gfx_font_ui), its code at GLOS_MOD_AT the file's byte for byte; gui_init through
 *                      the library, then exports called (gfx_init, gfx_fill, gfx_get, gfx_px, gfx_text_width,
 *                      gui_theme_base): `SHLTEST map ok lib=GUI ver=1.N at=7f400000 theme=NAME`
 *   SHLTEST own V      an app (gui_init) that writes V into its toolkit's variable (gui_theme's FACE colour) and
 *                      waits, up to 300 s, for SHLSTOP.TXT in GLOS's folder (SHLTEST stop): its own value is still
 *                      V then, whatever the others mapping the same copy wrote into theirs
 *   SHLTEST own2       another app meanwhile: before its gui_init it sees the library's initial data (gui_theme
 *                      "slate", FACE CCCCCCh, the read-write exports the file's bytes), not V; it writes its own
 *                      value (W, 0BADF00Dh) and waits for SHLSTOP.TXT too
 *   SHLTEST stop       SHLSTOP.TXT made in GLOS's folder: the waiting ones end
 *   SHLTEST prv        (2.42, shlib-prv) mapped though GUI.SHL is damaged or gone (GUI.PRV's library): gui_init
 *                      through it, nothing compared with GUI.SHL's file: `SHLTEST prv ok ver=1.N flags=F` (INFO's)
 *   SHLTEST wcode      a write into the library's code (its jump table) faults, and the program's own SIGSEGV
 *                      handler catches it: `SHLTEST wcode caught`, the code unchanged
 *   SHLTEST guard      the library's code as a GLOS call's buffer (SYS STAT's, VERSION's structure) and a DPMI
 *                      call's (000Bh's descriptor): each refused, nothing written: `SHLTEST guard refused err=N`
 *   SHLTEST nested     runs itself as a child (SHLTEST refused: a DPMI client nested in its parent's context,
 *                      level 2), whose MAP is refused (GLOS_E_REFUSED, the log's `why=level`): its gui_init -1 with
 *                      the stub's line, and the parent's own mapping untouched
 *   SHLTEST refused    gui_init must say -1 (the library not mapped: a nested child, no GUI.SHL), the stub's line
 *                      before it: `SHLTEST refused gui_init=-1`, code 0
 *
 * Step S5's (versions; the test library 1.(n+1), tests/dos/shlib, and SHLNEXT, this program built with its stub:
 * SHLTEST_NEXT):
 *   SHLTEST next       the test library's new export, gui_next_probe, called: SHLNEXT by its symbol, SHLTEST (built
 *                      for 1.n) by its slot's address, the first past its own (guishl.h's GUI_SHL_SLOTS), once INFO
 *                      says the library has more slots than it knows. The export calls the library's new import,
 *                      glos_time, through its slot: SHLNEXT's own function, SHLTEST's the library's fallback (its
 *                      stub's import table ends before it). `SHLTEST next ok lib=1.N app=1.M import=own|fallback
 *                      time=UTC`; code 0. On a library without the export: `SHLTEST next none`, code 1
 *   SHLTEST refuse     (SHLNEXT on 1.n) gui_init must say -1: the stub has written its line ("SHLNEXT needs GLOS's
 *                      toolkit 1.N or later; this GLOS has 1.M. Update GLOS.") and made the program an app for the same
 *                      line as a notification. The program goes on, as an app, until GLOS says what became of that
 *                      notification (GLOS_EV_NOTIFY: 4, its time ran out on the screen), 60 s at most:
 *                      `SHLTEST refuse gui_init=-1 app=1 notify=4 waited=MS`, code 3 (a refused toolkit's own: 1 is a
 *                      check's failure, here gui_init 0)
 *
 * Step S6's (debugging and crashes):
 *   SHLTEST crash      a fault inside the library, on purpose (shlib-crash): an app (gui_init) gives its exception
 *                      handlers back to the host (as CRASHME does) and hands an exported function, gui_checked, a
 *                      widget pointer into the page DJGPP's start-up uncommitted; the library's code reads the widget's
 *                      class there and faults (a page fault, EIP in gui_checked, in the window), and GLOS ends it with
 *                      a crash report that has the library's line (kernel/dbg/crash.c), named by tools/symcrash.py
 *                      --lib build/sdk/GUI.COF. No export of the library's own for it: an exported function's own
 *                      dereference does it. `SHLTEST crash faulting now in=gui_checked slot=ADDRESS app=N` first; a
 *                      program that comes back says `SHLTEST crash FAIL still-here`, code 1
 *
 * The stub's own way (lazy-map, 2026-12-31):
 *   SHLTEST lazy       nothing mapped before main (no __gui_bind of SHLTEST's own): at main GUI.SHL's window isn't
 *                      there (the limits opened, as the stub opens them, its first page read: a fault caught); then
 *                      the program's first toolkit call, not gui_init (gfx_text_width of gfx_font_ui: the variable's
 *                      address alone, the library reads it) maps it and binds that function: the window there, its
 *                      code the file's, INFO's users counting this program, the width right; the same call again
 *                      (straight through its bound word) the same width; another function's first call (gfx_px)
 *                      bound with no second MAP (the shlib suite counts the program's maps in GLOS's log: one);
 *                      then gui_init through the library: `SHLTEST lazy ok before=unmapped after=mapped users=N
 *                      width=W`
 *
 * Every mode first says what MODULES' INFO says (`SHLTEST start ...`), and every one but stop, refused, refuse and lazy
 * checks that the library is there (its first page read at GLOS_MOD_AT, a fault caught): one whose early __gui_bind
 * couldn't map it says `SHLTEST MODE FAIL not-mapped`, code 1. */
#include <crt0.h>
#include <dpmi.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <process.h>
#include <sys/exceptn.h>
#include <sys/segments.h>

#include <glos/glos.h>
#include <glos/gui.h>
#include <glos/shlib.h>

#include "guishl.h"             /* (the stub's, build/sdk/shlib or the test library's build/sdk/next/shlib: this program's
                                   minor and the slots it knows, GUI_SHL_MINOR, GUI_SHL_SLOTS) */
#include "next.h"               /* (tests/dos/shlib: the test library's new export) */

#define STOP_FILE "SHLSTOP.TXT"
#define OWN2_VALUE 0x0BADF00Du

int __gui_bind(void);           /* (the stub's: GUI.SHL mapped and started now, if not yet; 0, or -1) */
int __glos_open_limits(void);   /* (libglos's: CS, DS and the alias opened as far as they go, as the stub opens them) */

/* GUI.SHL mapped before main, as the stub mapped it for every program before it waited for the first toolkit call:
   every mode but lazy, the stub's own way. A refusal is said by gui_init (refused, refuse) or found by mapped(). */
__attribute__((constructor)) static void shltest_early(void)
{
    if (!(__crt0_argc > 1 && !strcmp(__crt0_argv[1], "lazy")))
        __gui_bind();
}

static int fails;
static char home[84] = "C:\\TEST";

static void check(const char *name, int ok, const char *fmt, ...)
{
    char what[160] = "";
    va_list ap;
    if (fmt) {
        va_start(ap, fmt);
        vsnprintf(what, sizeof what, fmt, ap);
        va_end(ap);
    }
    printf("SHLTEST check=%s ok=%d%s%s\n", name, ok != 0, what[0] ? " " : "", what);
    if (!ok)
        fails++;
}

/* GLOS's folder (SYS STAT's home), where GUI.SHL is. */
static void find_home(void)
{
    struct glos_sys_system s;
    unsigned len = 0, count = 0;
    memset(&s, 0, sizeof s);
    s.size = sizeof s;
    if (glos_sys_stat(GLOS_STAT_SYSTEM, &s, sizeof s, &len, &count) == 0 && count == 1 && s.home[0])
        snprintf(home, sizeof home, "%s", s.home);
}

static const char *in_home(const char *name)
{
    static char p[128];
    size_t n = strlen(home);
    snprintf(p, sizeof p, "%s%s%s", home, n && home[n - 1] == '\\' ? "" : "\\", name);
    return p;
}

/* GUI.SHL's header and up to `room` bytes of its code (from `at` in it) or, with data set, of its initialised
   data: the bytes read, or -1. */
static long shl_read(struct glos_shl_header *h, int data, unsigned at, void *buf, unsigned room)
{
    FILE *f = fopen(in_home("GUI.SHL"), "rb");
    long n = -1;
    if (!f)
        return -1;
    if (fread(h, sizeof *h, 1, f) == 1) {
        unsigned part = data ? h->data : h->code, off = GLOS_SHL_HEADER + (data ? h->code : 0) + at;
        if (at < part && fseek(f, (long)off, SEEK_SET) == 0)
            n = (long)fread(buf, 1, room < part - at ? room : part - at, f);
    }
    fclose(f);
    return n;
}

/* The code in memory against the file's, its first `n` bytes (0: all of it). 1 if the same. */
static int code_same(unsigned n, unsigned *checked)
{
    static unsigned char buf[16384];
    struct glos_shl_header h;
    unsigned at = 0;
    long k;
    *checked = 0;
    if (shl_read(&h, 0, 0, buf, 1) < 0)
        return 0;
    if (!n || n > h.code)
        n = h.code;
    while (at < n) {
        if ((k = shl_read(&h, 0, at, buf, n - at < sizeof buf ? n - at : sizeof buf)) <= 0)
            return 0;
        if (memcmp(buf, (const void *)(GLOS_MOD_AT + at), (size_t)k))
            return 0;
        at += (unsigned)k;
    }
    *checked = at;
    return 1;
}

static jmp_buf caught_at;
static volatile int caught;

static void on_segv(int sig)
{
    caught = sig;
    longjmp(caught_at, 1);
}

/* The library's first page read at GLOS_MOD_AT, the limits open (the stub opens them before MAP): 1 if read, 0 if the
   read faulted (caught: nothing mapped there) or the limits are shut; what was seen in why. */
static int readable(char *why, size_t room)
{
    unsigned long lim = __dpmi_get_segment_limit(_my_ds());
    volatile unsigned w = 0;
    if (lim < GLOS_MOD_AT + GLOS_MOD_SIZE - 1) {
        snprintf(why, room, "ds_limit=%lx", lim);
        return 0;
    }
    caught = 0;
    signal(SIGSEGV, on_segv);
    if (!setjmp(caught_at))
        w = *(volatile const unsigned *)GLOS_MOD_AT;
    signal(SIGSEGV, SIG_DFL);
    snprintf(why, room, "ds_limit=%lx sig=%d first=%x", lim, caught, w);
    return !caught;
}

/* The library there (SHLTEST's early __gui_bind mapped it and opened the limits): 1, or 0 with a line. */
static int mapped(void)
{
    char why[80];
    int ok = readable(why, sizeof why);
    check("mapped", ok, "%s", why);
    return ok;
}

static int mod_info(struct glos_mod_info *in)
{
    memset(in, 0, sizeof *in);
    in->size = sizeof *in;
    strcpy(in->name, "GUI");
    return glos_call(GLOS_MOD_INFO, in);
}

/* The library's initial data where an app's toolkit hasn't written it: before gui_init, the read-write exports
   (gui_theme, gui_font, gui_bold, gui_mono: the 2 KB from GLOS_MOD_DATA_AT) as the file has them. */
static int initial_data(char *why, size_t room)
{
    static unsigned char buf[0x460];
    struct glos_shl_header h;
    long n = shl_read(&h, 1, 0, buf, sizeof buf);
    if (n != (long)sizeof buf) {
        snprintf(why, room, "file=%ld", n);
        return 0;
    }
    if (memcmp(buf, (const void *)GLOS_MOD_DATA_AT, sizeof buf)) {
        snprintf(why, room, "data-differs");
        return 0;
    }
    if (strcmp(gui_theme.name, "slate") || gui_theme.colour[GLOS_ROLE_FACE] != 0xCCCCCCu || gui_font != &gfx_font_ui) {
        snprintf(why, room, "name=%.15s face=%x font=%p", gui_theme.name, gui_theme.colour[GLOS_ROLE_FACE],
                 (const void *)gui_font);
        return 0;
    }
    snprintf(why, room, "name=slate face=cccccc font=gfx_font_ui file=same");
    return 1;
}

static int map_mode(int argc, char **argv)
{
    static unsigned px[16 * 8];
    struct gfx_surface s;
    struct glos_mod_info in;
    char why[96];
    unsigned checked = 0;
    int r, w, same;

    r = initial_data(why, sizeof why);
    check("initial", r, "%s", why);
    same = code_same(0, &checked);
    check("code", same, "bytes=%u", checked);
    r = gui_init(argc, argv);
    check("gui-init", r == 0, "r=%d", r);
    if (r != 0)
        return 1;
    gfx_init(&s, px, 16, 8, 16 * 4, &gfx_fmt888);           /* (the library's gfx, its ro export gfx_fmt888) */
    gfx_fill(&s, 2, 2, 5, 3, 0x123456);
    w = gfx_text_width(&gfx_font_ui, "SHLTEST", 7);
    check("gfx", gfx_get(&s, 4, 3) == gfx_px(&gfx_fmt888, 0x123456) && gfx_get(&s, 0, 0) == 0 && w > 20,
          "px=%x text=%d", gfx_get(&s, 4, 3), w);
    check("theme", gui_theme.name[0] && strcmp(gui_theme.name, "slate") && gui_theme_base()
          && !strcmp(gui_theme_base()->name, gui_theme.name), "name=%.15s", gui_theme.name);
    r = mod_info(&in);
    check("info", r == 0 && (in.flags & (GLOS_MODF_FILE | GLOS_MODF_LOADED)) == (GLOS_MODF_FILE | GLOS_MODF_LOADED)
          && in.users >= 1 && in.copies >= 1, "r=%d flags=%x ver=%u.%u users=%u copies=%u", r, in.flags, in.major,
          in.minor, in.users, in.copies);
    if (fails)
        printf("SHLTEST map FAIL fails=%d\n", fails);
    else
        printf("SHLTEST map ok lib=GUI ver=%u.%u at=%x theme=%.15s users=%u\n", in.major, in.minor, GLOS_MOD_AT,
               gui_theme.name, in.users);
    return fails != 0;
}

/* Waits (an app: glos_sleep) for SHLSTOP.TXT in GLOS's folder, up to `secs`: 1 if it came. */
static int wait_stop(unsigned secs)
{
    unsigned i;
    FILE *f;
    for (i = 0; i < secs * 2; i++) {
        if ((f = fopen(in_home(STOP_FILE), "rb")) != 0) {
            fclose(f);
            return 1;
        }
        glos_sleep(500);
    }
    return 0;
}

static int own_mode(int argc, char **argv, unsigned v)
{
    unsigned checked = 0;
    int r, stopped;

    remove(in_home(STOP_FILE));                 /* (a stale one would end the wait at once) */
    r = gui_init(argc, argv);
    check("gui-init", r == 0, "r=%d", r);
    if (r != 0)
        return 1;
    gui_theme.colour[GLOS_ROLE_FACE] = v;
    printf("SHLTEST own wrote=%x read=%x app=%u\n", v, gui_theme.colour[GLOS_ROLE_FACE], glos_app());
    fflush(stdout);
    stopped = wait_stop(300);
    check("stop", stopped, 0);
    check("kept", gui_theme.colour[GLOS_ROLE_FACE] == v, "face=%x", gui_theme.colour[GLOS_ROLE_FACE]);
    check("code", code_same(8192, &checked), "bytes=%u", checked);
    printf("SHLTEST own %s kept=%x\n", fails ? "FAIL" : "ok", gui_theme.colour[GLOS_ROLE_FACE]);
    return fails != 0;
}

static int own2_mode(int argc, char **argv)
{
    char why[96];
    unsigned face = gui_theme.colour[GLOS_ROLE_FACE];
    int r, ok = initial_data(why, sizeof why), stopped;

    check("initial", ok, "%s", why);
    r = gui_init(argc, argv);
    check("gui-init", r == 0, "r=%d", r);
    if (r != 0)
        return 1;
    gui_theme.colour[GLOS_ROLE_FACE] = OWN2_VALUE;
    printf("SHLTEST own2 saw face=%x %s wrote=%x app=%u\n", face, why, OWN2_VALUE, glos_app());
    fflush(stdout);
    stopped = wait_stop(300);
    check("stop", stopped, 0);
    check("kept", gui_theme.colour[GLOS_ROLE_FACE] == OWN2_VALUE, "face=%x", gui_theme.colour[GLOS_ROLE_FACE]);
    printf("SHLTEST own2 %s saw=%x\n", fails ? "FAIL" : "ok", face);
    return fails != 0;
}

static int stop_mode(void)
{
    FILE *f = fopen(in_home(STOP_FILE), "wb");
    int ok = f && fputs("stop\r\n", f) >= 0;
    if (f)
        ok = fclose(f) == 0 && ok;
    printf("SHLTEST stop %s %s\n", ok ? "ok" : "FAIL", in_home(STOP_FILE));
    return !ok;
}

static int wcode_mode(void)
{
    volatile unsigned *slot = (volatile unsigned *)(GLOS_MOD_AT + 0x1000);   /* (slot 0's jmp: __gui_lib_start) */
    unsigned was = *slot, checked = 0;

    caught = 0;
    signal(SIGSEGV, on_segv);
    if (!setjmp(caught_at))
        *slot = 0xCCCCCCCCu;                    /* (int3s: a fault here, never in the others' copy) */
    signal(SIGSEGV, SIG_DFL);
    check("fault", caught == SIGSEGV, "sig=%d", caught);
    check("unchanged", *slot == was, "was=%x is=%x", was, *slot);
    check("code", code_same(8192, &checked), "bytes=%u", checked);
    if (fails)
        printf("SHLTEST wcode FAIL sig=%d\n", caught);
    else
        printf("SHLTEST wcode caught sig=SIGSEGV slot=%x\n", was);
    return fails != 0;
}

static int guard_mode(void)
{
    static unsigned char before[8192];
    struct glos_version *v = (struct glos_version *)(GLOS_MOD_AT + 0x1000);    /* (its size word: a jmp's bytes) */
    unsigned len = 0, count = 0, checked = 0;
    int r1, r2, r3;

    memcpy(before, (const void *)GLOS_MOD_AT, sizeof before);
    r1 = glos_sys_stat(GLOS_STAT_SYSTEM, (void *)GLOS_MOD_AT, sizeof(struct glos_sys_system), &len, &count);
    r2 = glos_version(v);
    r3 = __dpmi_get_descriptor(_my_cs(), (void *)(GLOS_MOD_AT + 0x800));      /* (000Bh: ES:EDI written) */
    check("stat", r1 == GLOS_E_ARGUMENT, "r=%d", r1);
    check("version", r2 == GLOS_E_ARGUMENT, "r=%d size=%x", r2, v->size);
    check("dpmi-000b", r3 == -1, "r=%d", r3);
    check("unchanged", !memcmp(before, (const void *)GLOS_MOD_AT, sizeof before), 0);
    check("code", code_same(8192, &checked), "bytes=%u", checked);
    if (fails)
        printf("SHLTEST guard FAIL r=%d,%d,%d\n", r1, r2, r3);
    else
        printf("SHLTEST guard refused err=%d version=%d dpmi=%d\n", r1, r2, r3);
    return fails != 0;
}

/* (the stub's MAP refused or failed, gui_init -1; GLOS_MOD_AT is not its to read) */
static int refused_mode(int argc, char **argv)
{
    int r = gui_init(argc, argv);
    printf("SHLTEST refused gui_init=%d\n", r);
    return r == -1 ? 0 : 1;
}

static int nested_mode(const char *self)
{
    unsigned checked = 0;
    int r = spawnl(P_WAIT, self, self, "refused", (char *)0);
    check("child", r == 0, "code=%d", r);
    check("code", code_same(8192, &checked), "bytes=%u", checked);
    printf("SHLTEST nested %s child=%d\n", fails ? "FAIL" : "ok", r);
    return fails != 0;
}

/* ---- step S5: versions */

int __gui_slot_lib_start(const void *const *imports, unsigned count, unsigned need);  /* (abs.s) slot 0: the jump table */

static int next_mode(void)
{
    struct gui_next_probe p;
    struct glos_time t, mine;
    struct glos_mod_info in;
    int (*probe)(struct gui_next_probe *, struct glos_time *);
    int r = mod_info(&in), fallback;

#ifdef SHLTEST_NEXT
    probe = gui_next_probe;                     /* (its stub's thunk, by name: bound to the slot at the call) */
#else
    /* An app built before the export came doesn't know it: the first slot past its own, 8 bytes each (plan 5.2),
       there when the library says it has more slots than the app's stub was made with. */
    if (r != 0 || in.exports <= GUI_SHL_SLOTS) {
        printf("SHLTEST next none info=%d exports=%u mine=%u\n", r, in.exports, GUI_SHL_SLOTS);
        return 1;
    }
    probe = (int (*)(struct gui_next_probe *, struct glos_time *))((char *)__gui_slot_lib_start + 8 * GUI_SHL_SLOTS);
#endif
    memset(&p, 0, sizeof p);
    p.size = sizeof p;
    memset(&t, 0, sizeof t);
    t.size = sizeof t;
    memset(&mine, 0, sizeof mine);
    mine.size = sizeof mine;
    r = probe(&p, &t);
    /* (an app built for a minor before the import's gets the fallback: the import is the test library's latest) */
    fallback = GUI_SHL_MINOR < p.lib_minor;
    check("probe", r == 0, "r=%d", r);
    check("lib", p.lib_minor == in.minor && p.lib_minor > 0, "lib=%u info=%u", p.lib_minor, in.minor);
    check("app", p.app_minor == GUI_SHL_MINOR, "app=%u mine=%u", p.app_minor, GUI_SHL_MINOR);
    check("slot", (int)p.fallback == fallback, "fallback=%u want=%d", p.fallback, fallback);
    /* (the slot's function: the app's own glos_time, or the library's own code, in its read-only part) */
    check("import", fallback ? p.import >= GLOS_MOD_AT && p.import < GLOS_MOD_DATA_AT
          : p.import == (unsigned)&glos_time, "import=%x own=%x", p.import, (unsigned)&glos_time);
    /* (TIME through the slot as the app's own call says it just after: the same clock, a second or two on at most) */
    check("time", p.result == 0 && glos_time(&mine) == 0 && t.utc && mine.utc - t.utc <= 2 && t.how == mine.how
          && t.offset == mine.offset, "r=%d utc=%u how=%u offset=%d mine=%u,%u,%d", p.result, t.utc, t.how, t.offset,
          mine.utc, mine.how, mine.offset);
    if (fails)
        printf("SHLTEST next FAIL lib=1.%u app=1.%u fallback=%u\n", p.lib_minor, p.app_minor, p.fallback);
    else
        printf("SHLTEST next ok lib=1.%u app=1.%u import=%s time=%u\n", p.lib_minor, p.app_minor,
               p.fallback ? "fallback" : "own", t.utc);
    return fails != 0;
}

static int refuse_mode(int argc, char **argv)
{
    static unsigned char ev[512];
    unsigned what = 0, t0, app;
    int r = gui_init(argc, argv), n;

    if (r != -1) {
        printf("SHLTEST refuse FAIL gui_init=%d\n", r);
        return 1;
    }
    app = glos_app();                           /* (the stub's glos_init, for its notification) */
    t0 = glos_ticks();
    while (app && !what && glos_ticks() - t0 < 60000) {
        n = glos_event(ev, sizeof ev, 1000, 0);
        if (n < 0)
            break;
        if (n > 0 && ((struct glos_ev *)ev)->kind == GLOS_EV_NOTIFY)
            what = ((struct glos_ev_notify *)ev)->what;
    }
    printf("SHLTEST refuse gui_init=-1 app=%d notify=%u waited=%u\n", app != 0, what, glos_ticks() - t0);
    return 3;
}

/* ---- step S6: a crash inside the library */

extern const char __gui_slot_gui_checked[];     /* (abs.s: its slot; gui_checked itself is the app's thunk) */

static int crash_mode(int argc, char **argv)
{
    struct gui_widget *volatile bad = (struct gui_widget *)0x40;  /* (in the null page: uncommitted, 0507h) */
    int r = gui_init(argc, argv);

    if (r != 0) {
        printf("SHLTEST crash FAIL gui_init=%d\n", r);
        return 1;
    }
    printf("SHLTEST crash faulting now in=gui_checked slot=%x app=%u\n", (unsigned)__gui_slot_gui_checked, glos_app());
    fflush(stdout);
    __djgpp_exception_toggle();                 /* its handlers back to the host: the fault is the host's to report */
    r = gui_checked(bad);                       /* (the library's gui_checked reads bad->cls: a page fault there) */
    printf("SHLTEST crash FAIL still-here r=%d\n", r);
    return 1;
}

/* ---- lazy-map (2026-12-31): the stub's own way, GUI.SHL mapped at the program's first toolkit call */

static int lazy_mode(int argc, char **argv)
{
    struct glos_mod_info before, after;
    char why[80];
    unsigned checked = 0;
    int was, is, w1, w2, r;

    __glos_open_limits();               /* (so that a read of the window faults for want of a page, not the limit) */
    was = readable(why, sizeof why);
    check("before-unmapped", !was, "%s", why);
    mod_info(&before);
    w1 = gfx_text_width(&gfx_font_ui, "SHLTEST", 7);           /* (the first toolkit call: MAP, bound) */
    is = readable(why, sizeof why);
    check("after-mapped", is, "%s", why);
    check("code", is && code_same(8192, &checked), "bytes=%u", checked);
    r = mod_info(&after);
    check("info", r == 0 && (after.flags & GLOS_MODF_LOADED) && after.users == before.users + 1,
          "r=%d flags=%x users=%u before=%u", r, after.flags, after.users, before.users);
    w2 = gfx_text_width(&gfx_font_ui, "SHLTEST", 7);           /* (straight through the bound word) */
    check("width", w1 > 20 && w2 == w1, "first=%d again=%d", w1, w2);
    check("px", gfx_px(&gfx_fmt888, 0x123456) == 0x123456, 0);  /* (another function's first call: no second MAP) */
    r = gui_init(argc, argv);
    check("gui-init", r == 0, "r=%d", r);
    if (fails)
        printf("SHLTEST lazy FAIL before=%s after=%s\n", was ? "mapped" : "unmapped", is ? "mapped" : "unmapped");
    else
        printf("SHLTEST lazy ok before=unmapped after=mapped users=%u width=%d\n", after.users, w1);
    return fails != 0;
}

int main(int argc, char **argv)
{
    struct glos_mod_info in;
    int r;

    setvbuf(stdout, 0, _IOLBF, 0);
    find_home();
    r = mod_info(&in);
    printf("SHLTEST start mode=%s info=%d flags=%x ver=%u.%u users=%u copies=%u home=%s\n", argc > 1 ? argv[1] : "",
           r, in.flags, in.major, in.minor, in.users, in.copies, home);
    if (argc > 1 && !strcmp(argv[1], "refused"))
        return refused_mode(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "refuse"))
        return refuse_mode(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "lazy"))
        return lazy_mode(argc, argv);
    if (argc > 1 && strcmp(argv[1], "stop") && !mapped()) {
        printf("SHLTEST %s FAIL not-mapped\n", argv[1]);
        return 1;
    }
    if (argc > 1 && !strcmp(argv[1], "map"))
        return map_mode(argc, argv);
    if (argc > 2 && !strcmp(argv[1], "own"))
        return own_mode(argc, argv, (unsigned)strtoul(argv[2], 0, 0));
    if (argc > 1 && !strcmp(argv[1], "own2"))
        return own2_mode(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "stop"))
        return stop_mode();
    if (argc > 1 && !strcmp(argv[1], "wcode"))
        return wcode_mode();
    if (argc > 1 && !strcmp(argv[1], "guard"))
        return guard_mode();
    if (argc > 1 && !strcmp(argv[1], "nested"))
        return nested_mode(argv[0]);
    if (argc > 1 && !strcmp(argv[1], "next"))
        return next_mode();
    if (argc > 1 && !strcmp(argv[1], "prv")) {  /* (2.42, shlib-prv: GUI.PRV mapped, GUI.SHL damaged or missing: map's
                                                   checks against the file aren't its; the toolkit at work is) */
        int ok = gui_init(argc, argv) == 0;
        printf("SHLTEST prv %s ver=%u.%u flags=%x\n", ok ? "ok" : "FAIL", in.major, in.minor, in.flags);
        return !ok;
    }
    if (argc > 1 && !strcmp(argv[1], "crash"))
        return crash_mode(argc, argv);
    printf("SHLTEST: map | own V | own2 | stop | wcode | guard | nested | refused | next | refuse | prv | crash | "
           "lazy\n");
    return 2;
}
