/* SHLTEST: the shared toolkit as an app has it (docs/v1/shared-toolkit-plan.md, step S2's tests; API 2.32's
 * MODULES). Linked with build/sdk/libguis.a, the stub, in place of libgui.a (plan 7: with libglos's lock,
 * @build/sdk/gloswrap.opt, and its map checked by tools/wrapcheck.py), so the stub's constructor has mapped GUI.SHL
 * from GLOS's folder before main. Run by tests/loopa/jobs.py's shlib suite (make loopa-shlib) over SSH; it writes
 * on stdout, a line `SHLTEST MODE ...` at its end, and its exit code is 0 when every check held.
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
 * Every mode first says what MODULES' INFO says (`SHLTEST start ...`), and every one but stop and refused checks that
 * the library is there (its first page read at GLOS_MOD_AT, a fault caught): one whose constructor couldn't map it
 * says `SHLTEST MODE FAIL not-mapped`, code 1. */
#include <dpmi.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <process.h>
#include <sys/segments.h>

#include <glos/glos.h>
#include <glos/gui.h>
#include <glos/shlib.h>

#define STOP_FILE "SHLSTOP.TXT"
#define OWN2_VALUE 0x0BADF00Du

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

/* The library's first page readable at GLOS_MOD_AT (the stub's constructor mapped it and opened the limits): 1, or
   0 with a line (a read there faults otherwise: caught). */
static int mapped(void)
{
    unsigned long lim = __dpmi_get_segment_limit(_my_ds());
    volatile unsigned w = 0;
    if (lim < GLOS_MOD_AT + GLOS_MOD_SIZE - 1) {
        check("mapped", 0, "ds_limit=%lx", lim);
        return 0;
    }
    caught = 0;
    signal(SIGSEGV, on_segv);
    if (!setjmp(caught_at))
        w = *(volatile const unsigned *)GLOS_MOD_AT;
    signal(SIGSEGV, SIG_DFL);
    check("mapped", !caught, "ds_limit=%lx sig=%d first=%x", lim, caught, w);
    return !caught;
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
    printf("SHLTEST: map | own V | own2 | stop | wcode | guard | nested | refused\n");
    return 2;
}
