/* APITEST: API 2.0's conformance suite (docs/v1/phase-b.md: grown a step at
 * a time), on libglos. Run as GLOS.EXE /RUN APITEST.EXE (tests/loopa/jobs.py
 * api, make loopa-api): before INIT, the calls any program may make; then it
 * becomes an app and runs each area's cases. Each case says on COM1 (an app's
 * lines go into GLOS's log):
 *     HX-APITEST case=NAME ok=1|0 [what]
 * then HX-APITEST done pass=N fail=M, and the exit code is the failures (at
 * most 99).
 * Step 1: CORE (VERSION, INIT, CLOSE, GET, SET, EVENT, POST, TIMER, TICKS,
 * SLEEP, YIELD, TIME, RANDOM), with their errors, structures smaller than
 * GLOS's, and handles closed or never made.
 * Step 2: WIN and DRAW: a window made, shown, placed, maximised, minimised,
 * full screen and back, each with its events; its pixels and properties;
 * the list of windows; a dialog; the errors.
 *
 *   APITEST win    becomes an app with a window "APITEST W" and writes each
 *                  event it is sent as a line on stdout (the test drives the
 *                  desktop with glos key and glos mouse), until the window
 *                  is closed: WIN-OK closed, exit code 40.
 *   APITEST present  (2.28) DRAW_PRESENT_BEGIN and END on a Matrox desktop
 *                  (GLOS_MACHINE_GPUWIN), and GLOS_GPU_RELEASE: its cases,
 *                  then done, exit code the failures. */
#include <fcntl.h>
#include <time.h>
#include <io.h>
#include <pc.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/nearptr.h>
#include <sys/segments.h>
#include <stdarg.h>
#include <ctype.h>
#include <dpmi.h>
#include <go32.h>
#include <sys/farptr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/glos.h>

static int pass, fails;

static void com1(const char *s)
{
    for (; *s; s++) {
        while (!(inportb(0x3FD) & 0x20))
            ;
        outportb(0x3F8, (unsigned char)*s);
    }
}

static char home[80] = "C:\\TEST", home_slash[84] = "C:/TEST/";   /* the folder the test is in (GLOS's own) */

static void find_home(const char *argv0)
{
    const char *end = strrchr(argv0, '/') > strrchr(argv0, '\\') ? strrchr(argv0, '/') : strrchr(argv0, '\\');
    unsigned i, n = end ? (unsigned)(end - argv0) : 0;
    if (n < 3 || n >= sizeof home || argv0[1] != ':')
        return;
    for (i = 0; i < n; i++) {
        home[i] = argv0[i] == '/' ? '\\' : (char)toupper((unsigned char)argv0[i]);
        home_slash[i] = home[i] == '\\' ? '/' : home[i];
    }
    home[n] = 0;
    home_slash[n] = '/', home_slash[n + 1] = 0;
}

/* A path in the test's folder: fmt with one %s for it (hp: backslashes; hps: slashes, one at its end). */
static const char *hp_of(const char *fmt, const char *dir)
{
    static char b[8][200];
    static int i;
    i = (i + 1) & 7;
    snprintf(b[i], sizeof b[i], fmt, dir);
    return b[i];
}
#define hp(fmt)  hp_of(fmt, home)
#define hps(fmt) hp_of(fmt, home_slash)

static void monitor_case(const struct glos_mode *modes, unsigned count);

static void check(const char *name, int ok, const char *fmt, ...)
{
    char line[160], what[100] = "";
    va_list ap;
    if (fmt) {
        va_start(ap, fmt);
        vsnprintf(what, sizeof what, fmt, ap);
        va_end(ap);
    }
    snprintf(line, sizeof line, "HX-APITEST case=%s ok=%d%s%s\r\n", name, ok != 0, what[0] ? " " : "", what);
    com1(line);
    if (ok)
        pass++;
    else
        fails++;
}

/* (2.32) MODULES, for any program (pre: "" or a machine's "m-"): INFO; MAP's refusals of a bad name, of limits
   short of the window, of a window that isn't free (a block of the program's own in it); then MAP itself: no
   GUI.SHL in GLOS's folder, GLOS_E_NOT_FOUND through the program's own DOS; with one (Loop A's images have
   build/sdk/GUI.SHL in GLOS's folder since S2's tests: jobs.py's GLOS_FILES), the library mapped, a second MAP
   refused, and its code refused as a GLOS call's buffer, unchanged. The level-2 and 16-bit refusals need a child or
   a 16-bit program: the shlib suite's. */
static void modules_case(const char *pre)
{
    struct glos_mod_info in;
    struct glos_mod_map m;
    __dpmi_meminfo mi;
    unsigned long base = 0, cs_limit = __dpmi_get_segment_limit(_my_cs());
    char name[40];
    int ri, r1, r2, r3, near, file;

    memset(&in, 0, sizeof in);
    in.size = sizeof in;
    strcpy(in.name, "gui");                     /* (any case: GUI.SHL) */
    ri = glos_call(GLOS_MOD_INFO, &in);
    snprintf(name, sizeof name, "%smod-info", pre);
    file = ri == 0 && (in.flags & GLOS_MODF_FILE);  /* (no file but a copy in memory: LOADED alone, its users') */
    check(name, ri == GLOS_E_NOT_FOUND || (ri == 0 && in.major >= 1 && in.code > 0
                                           && (file || (in.flags == GLOS_MODF_LOADED && in.users > 0
                                                        && in.copies >= 1))),
          "r=%d flags=%x ver=%u.%u code=%u users=%u copies=%u", ri, in.flags, in.major, in.minor, in.code, in.users,
          in.copies);
    memset(&m, 0, sizeof m);
    m.size = sizeof m;
    m.major = 1;
    strcpy(m.name, "..\\GUI");
    r1 = glos_call(GLOS_MOD_MAP, &m);
    strcpy(m.name, "TOOLONGNM");
    r2 = glos_call(GLOS_MOD_MAP, &m);
    in.name[0] = 0;
    r3 = glos_call(GLOS_MOD_INFO, &in);
    snprintf(name, sizeof name, "%smod-name", pre);
    check(name, r1 == GLOS_E_ARGUMENT && r2 == GLOS_E_ARGUMENT && r3 == GLOS_E_ARGUMENT, "r=%d,%d,%d", r1, r2, r3);
    strcpy(m.name, "GUI");
    r1 = cs_limit < 0x7F7FFFFFul ? glos_call(GLOS_MOD_MAP, &m) : GLOS_E_REFUSED;  /* (limits as a program has them) */
    snprintf(name, sizeof name, "%smod-limits", pre);
    check(name, r1 == GLOS_E_REFUSED, "r=%d cs_limit=%lx", r1, cs_limit);
    near = __djgpp_nearptr_enable();            /* (CS, DS and its alias to 4 GB, as the shared toolkit's stub opens
                                                   them) */
    __dpmi_get_segment_base_address(_my_ds(), &base);
    memset(&mi, 0, sizeof mi);
    mi.address = base + GLOS_MOD_AT + 0x200000ul;   /* (a page of the program's own where the library's data goes) */
    mi.size = 4096;
    r2 = __dpmi_allocate_linear_memory(&mi, 0);
    r1 = r2 == 0 ? glos_call(GLOS_MOD_MAP, &m) : -1;
    if (r2 == 0)
        __dpmi_free_memory(mi.handle);
    snprintf(name, sizeof name, "%smod-window", pre);
    check(name, near && r2 == 0 && r1 == GLOS_E_REFUSED, "near=%d 0504h=%d r=%d at=%lx", near, r2, r1, mi.address);
    r1 = glos_call(GLOS_MOD_MAP, &m);
    snprintf(name, sizeof name, "%smod-map", pre);
    check(name, file ? r1 == 0 && m.at == GLOS_MOD_AT && m.data_at == GLOS_MOD_AT + 0x200000u
                       && m.have_major == in.major
                     : r1 == GLOS_E_NOT_FOUND, "r=%d info=%d at=%x data_at=%x have=%u.%u", r1, ri, m.at, m.data_at,
          m.have_major, m.have_minor);           /* (MAP reads the file's header: a copy in memory alone isn't mapped) */
    if (file && r1 == 0) {                      /* (a GUI.SHL there: mapped now, for the program's life) */
        unsigned char was[64], is[64];
        struct glos_version *v = (struct glos_version *)GLOS_MOD_AT;     /* (the library's code: read-only, shared) */

        r2 = glos_call(GLOS_MOD_MAP, &m);
        memcpy(was, (const void *)GLOS_MOD_AT, sizeof was);
        r3 = glos_version(v);
        memcpy(is, (const void *)GLOS_MOD_AT, sizeof is);
        snprintf(name, sizeof name, "%smod-guard", pre);
        check(name, r2 == GLOS_E_REFUSED && r3 == GLOS_E_ARGUMENT && !memcmp(was, is, sizeof was),
              "map-again=%d version-into-code=%d same=%d", r2, r3, !memcmp(was, is, sizeof was));
    }
    if (near)
        __djgpp_nearptr_disable();
}

/* Before INIT: the calls any program may make, and those it may not yet. */
static void before(void)
{
    struct glos_version v;
    struct { struct glos_version v; unsigned guard; } small;
    struct glos_post p = { sizeof p, 1, 0, 0, 0, 0 };
    unsigned t;

    check("present", glos_running(), 0);
    {                                           /* CACHE and STAT, for any program: before INIT */
        struct glos_sys_stat st = { sizeof st, GLOS_STAT_SYSTEM, 0, 0, 0, 0 };
        int sel = 0, seg = __dpmi_allocate_dos_memory(0x2000, &sel), r1, r2, r3 = -1, r4 = -1;  /* (128 KB of DOS's) */
        unsigned at = seg > 0 ? (((unsigned)seg << 4) + 0xFFFF) & ~0xFFFFu : 0;         /* (the 64 KB step inside it) */
        r1 = glos_cache(0xA0000, 4096, GLOS_CACHE_WC);                  /* (the screen's: no block of DOS's) */
        r2 = at ? glos_cache(at, 0x10000, 99) : GLOS_E_ARGUMENT;        /* (no such type; or no such registers) */
        if (at && at < 0x80000) {               /* write-combining, and back: done, or this CPU has no such registers */
            r3 = glos_cache(at, 0x10000, GLOS_CACHE_WC);
            r4 = glos_cache(at, 0x10000, GLOS_CACHE_WB);
        }
        if (seg > 0)
            __dpmi_free_dos_memory(sel);
        check("cache-any", r1 == GLOS_E_ARGUMENT && (r2 == GLOS_E_ARGUMENT || r2 == GLOS_E_FUNCTION)
              && (r3 == 0 || r3 == GLOS_E_FUNCTION || r3 == -1) && r3 == r4, "seg=%x at=%x r=%d,%d,%d,%d", seg, at, r1, r2, r3, r4);
        r1 = glos_call(GLOS_SYS_STAT, &st);
        check("stat-any", r1 == GLOS_E_ROOM && st.length > 0, "r=%d length=%u", r1, st.length);
        {
            char lb[256];
            unsigned next = 0;
            int n = glos_sys_log(0, lb, sizeof lb, &next, 0);   /* (the log: for any program, GLOSLOG's) */
            int f = glos_sys_log(0, lb, sizeof lb, 0, 1);       /* (following it is an app's) */
            check("log-any", n > 0 && next > 0 && f == -1 && glos_error() == GLOS_E_NOT_APP, "n=%d next=%u follow=%d error=%d",
                  n, next, f, glos_error());
        }
        r1 = glos_call(0, 0);                   /* (API 1.x's VERSION and INIT: that API is gone) */
        r2 = glos_call(1, 0);
        check("1x-gone", r1 == GLOS_E_VERSION && r2 == GLOS_E_VERSION, "r=%d,%d", r1, r2);
    }
    memset(&v, 0, sizeof v);
    v.size = sizeof v;
    check("version", glos_version(&v) == 0 && v.major == 2 && v.minor == GLOS_MINOR && v.build[0]
          && v.functions[GLOS_AREA_CORE][0] == 0x3FFFu && GLOS_HAS(&v, GLOS_CORE_RANDOM) && GLOS_HAS(&v, GLOS_CORE_END)
          && GLOS_HAS(&v, GLOS_WIN_CREATE) && GLOS_HAS(&v, GLOS_DRAW_SCREEN) && GLOS_HAS(&v, GLOS_WIN_EMBED)
          && GLOS_HAS(&v, GLOS_DRAW_MONITOR) && GLOS_HAS(&v, GLOS_DRAW_PRESENT_BEGIN) && GLOS_HAS(&v, GLOS_DRAW_PRESENT_END)
          && GLOS_HAS(&v, GLOS_DRAW_PRESENT_RECTS) && !GLOS_HAS(&v, GLOS_FN(GLOS_AREA_DRAW, 15))
          && !GLOS_HAS(&v, GLOS_FN(GLOS_AREA_WIN, 7))
          && GLOS_HAS(&v, GLOS_SHELL_SCHEDULE) && GLOS_HAS(&v, GLOS_SHELL_SHOW) && GLOS_HAS(&v, GLOS_SHELL_HANDOVER) && !GLOS_HAS(&v, GLOS_FN(GLOS_AREA_SHELL, 12))
          && GLOS_HAS(&v, GLOS_FS_SECTORS) && GLOS_HAS(&v, GLOS_FS_FORMAT) && GLOS_HAS(&v, GLOS_FS_DEFRAG)
          && GLOS_HAS(&v, GLOS_FS_DRIVE) && !GLOS_HAS(&v, GLOS_FN(GLOS_AREA_FS, 8))
          && GLOS_HAS(&v, GLOS_JOB_STATUS) && GLOS_HAS(&v, GLOS_JOB_SIZE) && GLOS_HAS(&v, GLOS_JOB_FRAME) && !GLOS_HAS(&v, GLOS_FN(GLOS_AREA_JOB, 7))
          && GLOS_HAS(&v, GLOS_SYS_PROGRAMS) && GLOS_HAS(&v, GLOS_SYS_TERMINAL) && !GLOS_HAS(&v, GLOS_FN(GLOS_AREA_SYS, 5))
          && GLOS_HAS(&v, GLOS_AUDIO_IN) && GLOS_HAS(&v, GLOS_AUDIO_MIDI_OUT) && GLOS_HAS(&v, GLOS_AUDIO_DEVICES)
          && !GLOS_HAS(&v, GLOS_FN(GLOS_AREA_AUDIO, 7))
          && GLOS_HAS(&v, GLOS_NET_STATE) && GLOS_HAS(&v, GLOS_NET_RECVFROM) && GLOS_HAS(&v, GLOS_NET_SERIAL)
          && !GLOS_HAS(&v, GLOS_FN(GLOS_AREA_NET, 11))
          && GLOS_HAS(&v, GLOS_CAPTURE_MOUSE) && !GLOS_HAS(&v, GLOS_FN(GLOS_AREA_CAPTURE, 3))
          && GLOS_HAS(&v, GLOS_DEBUG_WRITE) && !GLOS_HAS(&v, GLOS_FN(GLOS_AREA_DEBUG, 3))
          && GLOS_HAS(&v, GLOS_SECRETS_REMOVE) && GLOS_HAS(&v, GLOS_SECRETS_STORE)
          && GLOS_HAS(&v, GLOS_SECRETS_GRANT) && !GLOS_HAS(&v, GLOS_FN(GLOS_AREA_SECRETS, 6))
          && GLOS_HAS(&v, GLOS_MOD_MAP) && GLOS_HAS(&v, GLOS_MOD_INFO) && !GLOS_HAS(&v, GLOS_FN(GLOS_AREA_MODULES, 2)),
          "major=%u minor=%u build=%s core=%x machine=%x", v.major, v.minor, v.build, v.functions[0][0], v.machine);
    /* 2.6: a card's engine or a DOS-GL window on the desktop is never said without the desktop itself. */
    check("version-desktop", !(v.machine & (GLOS_MACHINE_GPU | GLOS_MACHINE_GLWIN)) || (v.machine & GLOS_MACHINE_DESKTOP),
          "machine=%x", v.machine);
    memset(&small, 0xAB, sizeof small);
    small.v.size = 12;                                  /* (size, major, minor: an older program's) */
    check("version-small", glos_version(&small.v) == 0 && small.v.major == 2 && small.v.minor == GLOS_MINOR
          && small.v.machine == 0xABABABABu && small.guard == 0xABABABABu, "machine=%x", small.v.machine);
    t = glos_ticks();
    check("ticks-any", t > 0, "ms=%u", t);
    check("post-not-app", glos_call(GLOS_CORE_POST, &p) == GLOS_E_NOT_APP, 0);
    modules_case("");                           /* (2.32: before INIT, as the shared toolkit's stub asks) */
}

static void init(void)
{
    struct glos_init in;
    int r;
    memset(&in, 0, sizeof in);
    in.size = sizeof in;
    in.major = 3;
    check("init-major", glos_call(GLOS_CORE_INIT, &in) == GLOS_E_VERSION, 0);
    r = glos_init("API test", "apitest", "Tests");
    check("init", r == 0 && glos_app() > 0, "r=%d app=%u", r, glos_app());
    memset(&in, 0, sizeof in);
    in.size = sizeof in;
    in.major = 2;
    r = glos_call(GLOS_CORE_INIT, &in);
    check("init-twice", r == GLOS_E_INIT && in.why == GLOS_WHY_ALREADY, "r=%d why=%u", r, in.why);
}

static void calls(void)
{
    struct glos_time t;
    unsigned char buf[300];
    unsigned i, zero = 0;
    int r;

    r = glos_call(2, 0);                                /* (1.x's YIELD: a 2.0 app makes 2.0's calls) */
    check("1x-refused", r == GLOS_E_VERSION, "r=%d", r);
    check("unknown-core", glos_call(GLOS_FN(GLOS_AREA_CORE, 200), 0) == GLOS_E_FUNCTION, 0);
    check("unknown-area", glos_call(GLOS_FN(GLOS_AREAS, 0), 0) == GLOS_E_FUNCTION                /* (no such area) */
          && glos_call(GLOS_FN(GLOS_AREA_MODULES, 2), 0) == GLOS_E_FUNCTION, 0);    /* (MODULES's calls since 2.32) */
    check("unknown-win", glos_call(GLOS_FN(GLOS_AREA_WIN, 200), 0) == GLOS_E_FUNCTION, 0);
    check("yield", glos_yield() == 0, 0);
    memset(&t, 0, sizeof t);
    t.size = sizeof t;
    r = glos_time(&t);
    check("time", r == 0 && t.utc > 315532800u && t.how <= 2, "utc=%u how=%u offset=%d", t.utc, t.how, t.offset);
    memset(buf, 0, sizeof buf);
    r = glos_random(buf, 32);
    for (i = 0; i < 32; i++)
        zero += !buf[i];
    check("random", r == 0 && zero < 8, "zeros=%u", zero);
    check("random-long", glos_random(buf, 300) == GLOS_E_ARGUMENT, 0);
}

static void events(void)
{
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev_post *p = (struct glos_ev_post *)ev;
    struct glos_wait w;
    unsigned t0, t1;
    int n, r, i;

    check("post", glos_post(7, 1, 2, 3) == 0, 0);
    n = glos_event(ev, sizeof ev, 0, 0);
    check("event-post", n == (int)sizeof *p && p->ev.kind == GLOS_EV_POST && p->code == 7 && p->a == 1 && p->b == 2
          && p->c == 3 && p->ev.handle == 0, "n=%d kind=%x", n, n > 0 ? p->ev.kind : 0);
    check("event-none", glos_event(ev, sizeof ev, 0, 0) == 0, 0);
    /* (2.13) to an app by its id: its own comes as any post; one that isn't there is not found */
    check("post-to-self", glos_post_to(glos_app(), 17, 4, 5, 6) == 0, 0);
    n = glos_event(ev, sizeof ev, 0, 0);
    check("event-post-to", n == (int)sizeof *p && p->ev.kind == GLOS_EV_POST && p->code == 17 && p->a == 4 && p->c == 6,
          "n=%d", n);
    check("post-to-none", glos_post_to(0x7FFFFFF0u, 1, 0, 0, 0) == GLOS_E_NOT_FOUND, 0);

    glos_post(8, 0, 0, 0);
    memset(&w, 0, sizeof w);
    w.size = sizeof w;
    w.buffer = (unsigned)ev;
    w.room = 8;
    r = glos_call(GLOS_CORE_EVENT, &w);
    check("event-room", r == GLOS_E_ROOM && w.length == sizeof *p, "r=%d length=%u", r, w.length);
    n = glos_event(ev, sizeof ev, 0, 1u << GLOS_AREA_WIN);
    check("event-filter-other", n == 0, "n=%d", n);
    n = glos_event(ev, sizeof ev, 0, 1u << GLOS_AREA_CORE);
    check("event-filter-core", n == (int)sizeof *p && p->code == 8, "n=%d", n);

    for (i = 0; i < 2000 && glos_post(9, (unsigned)i, 0, 0) == 0; i++)
        ;
    check("queue-full", i > 100 && i < 2000 && glos_post(9, 0, 0, 0) == GLOS_E_MEMORY, "posted=%d", i);
    for (n = 0; glos_event(ev, sizeof ev, 0, 0) > 0; n++)
        if (p->a != (unsigned)n)
            break;
    check("queue-order", n == i, "taken=%d", n);

    n = glos_event(ev, sizeof ev, 150, 0);
    check("event-wait", n == 0, "n=%d", n);
    /* (2026-11-28) a wait for one area's events with another's queued ends when its time is up (it went round
       with the whole wait again for ever: EDIT, asking for SYS's, hung once the clipboard changed) */
    glos_post(10, 0, 0, 0);
    t0 = glos_ticks();
    n = glos_event(ev, sizeof ev, 150, 1u << GLOS_AREA_WIN);
    t1 = glos_ticks();
    check("event-wait-other", n == 0 && t1 - t0 < 1000, "n=%d ms=%u", n, t1 - t0);
    n = glos_event(ev, sizeof ev, 0, 0);
    check("event-wait-kept", n == (int)sizeof *p && p->code == 10, "n=%d", n);
}

static void timers(void)
{
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev_timer *te = (struct glos_ev_timer *)ev;
    glos_handle h, once, again;
    unsigned t0, got = 0, last = 0, ms;
    int v = 0, r, n;
    char name[8];
    struct { struct glos_timer t; unsigned guard; } small;

    h = glos_timer(50, 1);
    check("timer", h != 0 && GLOS_HANDLE_KIND(h) == GLOS_HK_TIMER, "h=%x", h);
    t0 = glos_ticks();
    while (glos_ticks() - t0 < 1000) {
        n = glos_event(ev, sizeof ev, 200, 0);
        if (n > 0 && te->ev.kind == GLOS_EV_TIMER && te->ev.handle == h) {
            got++;
            last = te->count;
        }
    }
    check("timer-rate", got >= 15 && got <= 22, "events=%u count=%u", got, last);
    r = glos_get(h, GLOS_PROP_TIMER_COUNT, &v);
    check("prop-count", r == 0 && (unsigned)v >= last, "r=%d count=%d", r, v);
    r = glos_set(h, GLOS_PROP_TIMER_MS, 20) || glos_get(h, GLOS_PROP_TIMER_MS, &v);
    check("prop-ms", r == 0 && v == 20, "r=%d ms=%d", r, v);
    check("prop-ro", glos_set(h, GLOS_PROP_TIMER_COUNT, 5) == GLOS_E_PROPERTY, 0);
    check("prop-none", glos_get(h, GLOS_PROP(GLOS_HK_TIMER, 99), &v) == GLOS_E_PROPERTY, 0);
    r = glos_set_text(h, GLOS_PROP_TIMER_NAME, "ticker") || glos_get_text(h, GLOS_PROP_TIMER_NAME, name, sizeof name);
    check("prop-text", r == 0 && !strcmp(name, "ticker"), "r=%d name=%s", r, name);
    r = glos_get_text(h, GLOS_PROP_TIMER_NAME, name, 4);
    check("prop-text-room", r == GLOS_E_ROOM && !memcmp(name, "tick", 4), "r=%d", r);
    check("close", glos_close(h) == 0, 0);
    check("close-again", glos_close(h) == GLOS_E_HANDLE, 0);
    check("get-closed", glos_get(h, GLOS_PROP_TIMER_MS, &v) == GLOS_E_HANDLE, 0);
    again = glos_timer(1000, 1);
    check("handle-new-gen", again != 0 && again != h && (again & 0xFFFF) == (h & 0xFFFF)
          && glos_get(h, GLOS_PROP_TIMER_MS, &v) == GLOS_E_HANDLE, "h=%x again=%x", h, again);
    glos_close(again);
    while (glos_event(ev, sizeof ev, 0, 0) > 0)         /* (what the closed timers queued before they went) */
        ;

    once = glos_timer(30, 0);
    got = 0;
    t0 = glos_ticks();
    while (glos_ticks() - t0 < 400)
        if (glos_event(ev, sizeof ev, 100, 0) > 0 && te->ev.kind == GLOS_EV_TIMER && te->ev.handle == once)
            got++;
    check("timer-once", got == 1, "events=%u", got);
    glos_close(once);

    memset(&small, 0xCD, sizeof small);
    small.t.size = 8;                                   /* (size and ms only: repeat 0, handle not given back) */
    small.t.ms = 40;
    r = glos_call(GLOS_CORE_TIMER, &small.t);
    check("timer-small", r == 0 && small.t.repeat == 0xCDCDCDCDu && small.t.handle == 0xCDCDCDCDu
          && small.guard == 0xCDCDCDCDu, "r=%d", r);
    check("timer-zero", glos_timer(0, 1) == 0, 0);
    /* (the small timer's handle is unknown here: GLOS closes it at the app's end) */

    t0 = glos_ticks();
    r = glos_sleep(200);
    ms = glos_ticks() - t0;
    check("sleep", r == 0 && ms >= 190 && ms <= 300, "ms=%u", ms);
}

/* The next event of that kind (for that handle, if one is given) within ms; those before it are let go. */
static int await(unsigned kind, glos_handle h, void *ev, unsigned ms)
{
    unsigned t0 = glos_ticks();
    for (;;) {
        unsigned waited = glos_ticks() - t0;
        struct glos_ev *e = ev;
        int n = glos_event(ev, GLOS_EV_MAX, waited < ms ? ms - waited : 0, 0);
        if (n > 0 && e->kind == kind && (!h || e->handle == h))
            return n;
        if (n <= 0 && glos_ticks() - t0 >= ms)
            return 0;
    }
}

static int prop(glos_handle h, unsigned p)
{
    int v = -12345;
    return glos_get(h, p, &v) == 0 ? v : -12345;
}

static void fill(glos_handle w, unsigned char byte)
{
    struct glos_pixels p;
    unsigned char *pix;
    if (glos_pixels(w, &p) == 0 && (pix = glos_ptr(p.pixels)) != 0) {
        memset(pix, byte, p.pitch * (unsigned)p.h);
        glos_present(w, 0, 0, 0, 0);
    }
}

/* (N6g.6b) The machine this program runs in (API 2.22's glos_sys_system.machine): 0 the system VM. */
static unsigned machine_no(void)
{
    struct glos_sys_system st;
    unsigned len = 0, count = 0;
    memset(&st, 0, sizeof st);
    st.size = sizeof st;
    return glos_sys_stat(GLOS_STAT_SYSTEM, &st, sizeof st, &len, &count) == 0 && count == 1 ? st.machine : 0;
}

static int in_machine;                          /* (N6g.6b) machine mode: windows() run in a native machine */

static void windows(void)
{
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev_focus *fo = (struct glos_ev_focus *)ev;
    struct glos_ev_size *sz = (struct glos_ev_size *)ev;
    struct glos_ev_state *st = (struct glos_ev_state *)ev;
    struct glos_screen scr;
    struct glos_pixels p;
    struct glos_win_info list[8];
    struct glos_win_create bad;
    glos_handle w, d, t;
    unsigned count = 99;
    unsigned char *pix;
    char title[64];
    int r, n, maxw, maxh;

    r = glos_screen(&scr);
    check("screen", r == 0 && scr.w >= 320 && scr.h >= 200 && (scr.format.bpp == 8 || scr.format.bpp == 16 || scr.format.bpp == 32)
          && scr.work_w == scr.w && scr.work_h > 0 && scr.work_h <= scr.h, "r=%d %dx%dx%u work=%dx%d", r, scr.w, scr.h,
          scr.format.bpp, scr.work_w, scr.work_h);
    maxw = scr.work_w - 2, maxh = scr.work_h - 21;

    w = glos_window("APITEST W", 40, 50, 200, 120, GLOS_WK_NORMAL, 0, 0);
    check("win-create", w && GLOS_HANDLE_KIND(w) == GLOS_HK_WINDOW && prop(w, GLOS_PROP_WIN_STATE) == GLOS_WS_HIDDEN
          && prop(w, GLOS_PROP_WIN_ID) > 0, "h=%x err=%d", w, glos_error());
    r = glos_show(w, GLOS_WS_NORMAL);
    n = await(GLOS_EV_FOCUS, w, ev, 2000);
    check("win-show", r == 0 && n == (int)sizeof *fo && fo->got == 1 && prop(w, GLOS_PROP_WIN_STATE) == GLOS_WS_NORMAL,
          "r=%d n=%d", r, n);
    check("win-where", prop(w, GLOS_PROP_WIN_X) == 41 && prop(w, GLOS_PROP_WIN_Y) == 70 && prop(w, GLOS_PROP_WIN_W) == 200
          && prop(w, GLOS_PROP_WIN_H) == 120, "%d,%d %dx%d", prop(w, GLOS_PROP_WIN_X), prop(w, GLOS_PROP_WIN_Y),
          prop(w, GLOS_PROP_WIN_W), prop(w, GLOS_PROP_WIN_H));
    r = glos_pixels(w, &p);
    pix = r ? 0 : glos_ptr(p.pixels);
    check("win-pixels", r == 0 && pix && p.w == 200 && p.h == 120 && p.pitch >= 200 * scr.format.bpp / 8
          && p.format.bpp == scr.format.bpp, "r=%d %dx%d pitch=%u bpp=%u", r, p.w, p.h, p.pitch, p.format.bpp);
    if (pix) {
        memset(pix, 0x55, p.pitch * (unsigned)p.h);
        pix[0] = 1, pix[p.pitch * (unsigned)p.h - 1] = 2;
    }
    check("win-present", glos_present(w, 0, 0, 0, 0) == 0 && glos_present(w, 10, 10, 50, 20) == 0
          && glos_present(w, 0, 0, -1, 5) == GLOS_E_ARGUMENT, 0);
    {                                           /* (2.43) PRESENT_RECTS: several at once; none, nine, or a negative
                                                   size refused; a 0 size skipped; another's handle refused */
        struct glos_rect_xywh rs[9] = { { 0, 0, 20, 10 }, { 30, 40, 50, 20 }, { 5, 5, 0, 7 }, { 100, 80, 99, 39 } };
        int r1 = glos_present_rects(w, rs, 4), r2 = glos_present_rects(w, rs, 0), r3 = glos_present_rects(w, rs, 9);
        int r4, r5;
        rs[1].w = -1;
        r4 = glos_present_rects(w, rs, 2);
        r5 = glos_present_rects(0x7FFF0000u, rs, 1);
        check("win-present-rects", r1 == 0 && r2 == GLOS_E_ARGUMENT && r3 == GLOS_E_ARGUMENT && r4 == GLOS_E_ARGUMENT
              && r5 != 0, "r=%d,%d,%d,%d,%d", r1, r2, r3, r4, r5);
    }
    r = glos_get_text(w, GLOS_PROP_WIN_TITLE, title, sizeof title);
    check("win-title", r == 0 && !strcmp(title, "APITEST W") && glos_set_text(w, GLOS_PROP_WIN_TITLE, "Renamed") == 0
          && glos_get_text(w, GLOS_PROP_WIN_TITLE, title, sizeof title) == 0 && !strcmp(title, "Renamed"), "r=%d %s", r, title);
    check("win-limits", glos_set(w, GLOS_PROP_WIN_MIN_W, 120) == 0 && prop(w, GLOS_PROP_WIN_MIN_W) == 120
          && glos_set(w, GLOS_PROP_WIN_MAX_H, -1) == GLOS_E_ARGUMENT && glos_set(w, GLOS_PROP_WIN_W, 5) == GLOS_E_PROPERTY, 0);
    check("win-steps", prop(w, GLOS_PROP_WIN_STEP_W) == 0 && glos_set(w, GLOS_PROP_WIN_STEP_W, 8) == 0     /* (2.18) */
          && glos_set(w, GLOS_PROP_WIN_STEP_H, 16) == 0 && glos_set(w, GLOS_PROP_WIN_BASE_W, 30) == 0
          && glos_set(w, GLOS_PROP_WIN_BASE_H, 70) == 0 && prop(w, GLOS_PROP_WIN_STEP_W) == 8
          && prop(w, GLOS_PROP_WIN_STEP_H) == 16 && prop(w, GLOS_PROP_WIN_BASE_W) == 30
          && prop(w, GLOS_PROP_WIN_BASE_H) == 70 && glos_set(w, GLOS_PROP_WIN_STEP_W, 5000) == GLOS_E_ARGUMENT
          && glos_set(w, GLOS_PROP_WIN_STEP_W, 0) == 0 && glos_set(w, GLOS_PROP_WIN_STEP_H, 0) == 0, 0);
    check("win-cursor", glos_set(w, GLOS_PROP_WIN_CURSOR, GLOS_CURSOR_HAND) == 0
          && prop(w, GLOS_PROP_WIN_CURSOR) == GLOS_CURSOR_HAND && glos_set(w, GLOS_PROP_WIN_CURSOR, 99) == GLOS_E_ARGUMENT, 0);

    r = glos_move(w, 60, 70);
    check("win-move", r == 0 && prop(w, GLOS_PROP_WIN_X) == 61 && prop(w, GLOS_PROP_WIN_Y) == 90, "r=%d", r);
    r = glos_resize(w, 240, 150);
    n = await(GLOS_EV_SIZE, w, ev, 2000);
    check("win-resize", r == 0 && n == (int)sizeof *sz && sz->w == 240 && sz->h == 150 && prop(w, GLOS_PROP_WIN_W) == 240
          && glos_pixels(w, &p) == 0 && p.w == 240 && p.h == 150, "r=%d n=%d", r, n);
    fill(w, 0x33);

    r = glos_show(w, GLOS_WS_MAX);
    n = await(GLOS_EV_SIZE, w, ev, 2000);
    check("win-max-size", r == 0 && n && sz->w == maxw && sz->h == maxh, "r=%d %dx%d want %dx%d", r, n ? sz->w : 0,
          n ? sz->h : 0, maxw, maxh);
    n = await(GLOS_EV_STATE, w, ev, 2000);
    check("win-max-state", n == (int)sizeof *st && st->state == GLOS_WS_MAX && prop(w, GLOS_PROP_WIN_STATE) == GLOS_WS_MAX
          && prop(w, GLOS_PROP_WIN_X) == 1 && prop(w, GLOS_PROP_WIN_Y) == 20, "n=%d", n);
    fill(w, 0x44);
    r = glos_resize(w, 180, 100);               /* while maximised: the size it goes back to */
    check("win-max-place", r == 0 && prop(w, GLOS_PROP_WIN_W) == maxw && glos_event(ev, sizeof ev, 100, 1u << GLOS_AREA_WIN) == 0,
          "r=%d", r);
    r = glos_show(w, GLOS_WS_NORMAL);
    n = await(GLOS_EV_SIZE, w, ev, 2000);
    check("win-restore", r == 0 && n && sz->w == 180 && sz->h == 100 && prop(w, GLOS_PROP_WIN_X) == 61
          && await(GLOS_EV_STATE, w, ev, 2000) && st->state == GLOS_WS_NORMAL, "r=%d", r);

    r = glos_show(w, GLOS_WS_MIN);
    n = await(GLOS_EV_STATE, w, ev, 2000);
    check("win-min", r == 0 && n && st->state == GLOS_WS_MIN && prop(w, GLOS_PROP_WIN_STATE) == GLOS_WS_MIN
          && await(GLOS_EV_FOCUS, w, ev, 2000) && fo->got == 0, "r=%d n=%d", r, n);
    r = glos_show(w, GLOS_WS_SHOWN);
    n = await(GLOS_EV_STATE, w, ev, 2000);
    check("win-unmin", r == 0 && n && st->state == GLOS_WS_NORMAL && await(GLOS_EV_FOCUS, w, ev, 2000) && fo->got == 1,
          "r=%d n=%d", r, n);

    r = glos_show(w, GLOS_WS_FULL);
    n = await(GLOS_EV_SIZE, w, ev, 2000);
    check("win-full", r == 0 && n && sz->w == scr.w && sz->h == scr.h && await(GLOS_EV_STATE, w, ev, 2000)
          && st->state == GLOS_WS_FULL && prop(w, GLOS_PROP_WIN_X) == 0 && prop(w, GLOS_PROP_WIN_Y) == 0, "r=%d", r);
    fill(w, 0x66);
    r = glos_show(w, GLOS_WS_NORMAL);
    n = await(GLOS_EV_SIZE, w, ev, 2000);
    check("win-unfull", r == 0 && n && sz->w == 180 && sz->h == 100 && prop(w, GLOS_PROP_WIN_Y) == 90, "r=%d", r);

    memset(list, 0, sizeof list);
    r = glos_windows(0, list, 8, &count);
    check("win-enum", r == 0 && count == 1 && list[0].size == sizeof list[0] && !strcmp(list[0].title, "Renamed")
          && list[0].focus == 1 && list[0].kind == GLOS_WK_NORMAL && list[0].state == GLOS_WS_NORMAL && list[0].w == 180
          && list[0].app == glos_app() && list[0].id == (unsigned)prop(w, GLOS_PROP_WIN_ID), "r=%d count=%u", r, count);
    r = glos_windows(GLOS_ENUM_ALL, list, 8, &count);
    check("win-enum-all", (r == 0 || r == GLOS_E_ROOM) && count >= 1, "r=%d count=%u", r, count);
    r = glos_windows(0, list, 0, &count);
    check("win-enum-room", r == GLOS_E_ROOM && count == 1, "r=%d count=%u", r, count);

    {                                           /* its other properties */
        static unsigned icon[256], back[256];
        struct glos_cursor cur;
        unsigned len = 99, i;
        check("win-topmost", prop(w, GLOS_PROP_WIN_TOPMOST) == 0 && glos_set(w, GLOS_PROP_WIN_TOPMOST, 1) == 0
              && prop(w, GLOS_PROP_WIN_TOPMOST) == 1 && glos_set(w, GLOS_PROP_WIN_TOPMOST, 0) == 0
              && prop(w, GLOS_PROP_WIN_TOPMOST) == 0, 0);
        check("win-progress", prop(w, GLOS_PROP_WIN_PROGRESS) == -1 && glos_set(w, GLOS_PROP_WIN_PROGRESS, 50) == 0
              && prop(w, GLOS_PROP_WIN_PROGRESS) == 50 && glos_set(w, GLOS_PROP_WIN_PROGRESS, 101) == GLOS_E_ARGUMENT
              && glos_set(w, GLOS_PROP_WIN_PROGRESS, -1) == 0 && prop(w, GLOS_PROP_WIN_PROGRESS) == -1, 0);
        check("win-taskbar", prop(w, GLOS_PROP_WIN_TASKBAR) == 1 && glos_set(w, GLOS_PROP_WIN_TASKBAR, 0) == 0
              && prop(w, GLOS_PROP_WIN_TASKBAR) == 0 && glos_set(w, GLOS_PROP_WIN_TASKBAR, 1) == 0, 0);
        check("win-flash-focus", glos_set(w, GLOS_PROP_WIN_FLASH, 1) == 0 && prop(w, GLOS_PROP_WIN_FLASH) == 0, 0);
        for (i = 0; i < 256; i++)
            icon[i] = 0xFF000000u | (i * 0x010203u);
        r = glos_get_data(w, GLOS_PROP_WIN_ICON, back, sizeof back, &len);
        check("win-icon-none", r == 0 && len == 0, "r=%d len=%u", r, len);
        r = glos_set_data(w, GLOS_PROP_WIN_ICON, icon, sizeof icon);
        n = glos_get_data(w, GLOS_PROP_WIN_ICON, back, sizeof back, &len);
        check("win-icon", r == 0 && n == 0 && len == 1024 && !memcmp(icon, back, sizeof icon)
              && glos_set_data(w, GLOS_PROP_WIN_ICON, icon, 100) == GLOS_E_ARGUMENT
              && glos_get_data(w, GLOS_PROP_WIN_ICON, back, 16, &len) == GLOS_E_ROOM && len == 1024, "r=%d n=%d len=%u", r, n, len);
        r = glos_set_data(w, GLOS_PROP_WIN_ICON, icon, 0);
        check("win-icon-off", r == 0 && glos_get_data(w, GLOS_PROP_WIN_ICON, back, sizeof back, &len) == 0 && len == 0, "r=%d", r);
        {   /* (phase D: the picture of 32 pixels, 4096 bytes: more than a property's usual room) */
            static unsigned big[1024], bigback[1024];
            for (i = 0; i < 1024; i++)
                big[i] = 0xFF000000u | (i * 0x000305u);
            r = glos_get_data(w, GLOS_PROP_WIN_ICON_BIG, bigback, sizeof bigback, &len);
            check("win-icon-big-none", r == 0 && len == 0, "r=%d len=%u", r, len);
            r = glos_set_data(w, GLOS_PROP_WIN_ICON_BIG, big, sizeof big);
            n = glos_get_data(w, GLOS_PROP_WIN_ICON_BIG, bigback, sizeof bigback, &len);
            check("win-icon-big", r == 0 && n == 0 && len == 4096 && !memcmp(big, bigback, sizeof big)
                  && glos_set_data(w, GLOS_PROP_WIN_ICON_BIG, big, 1024) == GLOS_E_ARGUMENT
                  && glos_get_data(w, GLOS_PROP_WIN_ICON_BIG, bigback, 16, &len) == GLOS_E_ROOM && len == 4096,
                  "r=%d n=%d len=%u", r, n, len);
            r = glos_set_data(w, GLOS_PROP_WIN_ICON_BIG, big, 0);
            check("win-icon-big-off", r == 0 && glos_get_data(w, GLOS_PROP_WIN_ICON_BIG, bigback, sizeof bigback, &len) == 0
                  && len == 0, "r=%d", r);
            glos_set_data(w, GLOS_PROP_WIN_ICON_BIG, big, sizeof big);  /* (left on: let go with the window) */
        }
        check("win-pointer-none", glos_set(w, GLOS_PROP_WIN_CURSOR, GLOS_CURSOR_CUSTOM) == GLOS_E_ARGUMENT, 0);
        memset(&cur, 0, sizeof cur);
        cur.w = 8, cur.h = 8, cur.hot_x = 4, cur.hot_y = 4;
        for (i = 0; i < 8; i++)
            cur.black[i][0] = (unsigned char)(0x80 >> i), cur.white[i][0] = (unsigned char)(0x01 << i);
        r = glos_set_data(w, GLOS_PROP_WIN_POINTER, &cur, sizeof cur);
        check("win-pointer", r == 0 && prop(w, GLOS_PROP_WIN_CURSOR) == GLOS_CURSOR_CUSTOM, "r=%d", r);
        cur.hot_x = 8;
        check("win-pointer-bad", glos_set_data(w, GLOS_PROP_WIN_POINTER, &cur, sizeof cur) == GLOS_E_ARGUMENT
              && glos_set_data(w, GLOS_PROP_WIN_POINTER, &cur, 10) == GLOS_E_ARGUMENT
              && glos_set(w, GLOS_PROP_WIN_CURSOR, GLOS_CURSOR_ARROW) == 0, 0);
        r = glos_set_text(w, GLOS_PROP_WIN_HELP, "apitest/windows");
        check("win-help", r == 0 && glos_get_text(w, GLOS_PROP_WIN_HELP, title, sizeof title) == 0
              && !strcmp(title, "apitest/windows"), "r=%d %s", r, title);
    }

    {                                           /* BLIT: the app's own formats into the window's */
        static const struct glos_format f32 = { 32, 16, 8, 8, 8, 0, 8, { 0, 0 } }, f8 = { 8, 0, 0, 0, 0, 0, 0, { 0, 0 } };
        static const struct glos_format f24 = { 24, 16, 8, 8, 8, 0, 8, { 0, 0 } };
        static const unsigned cols[6] = { 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF, 0x000000, 0x333333 };
        static unsigned src32[6 * 3], pal[256];
        static unsigned char src8[6 * 3], own[6 * 4 * 3];
        unsigned bytes, i;
        struct glos_version v;
        for (i = 0; i < 18; i++)
            src32[i] = cols[i % 6], src8[i] = (unsigned char)(10 + i % 6);
        for (i = 0; i < 6; i++)
            pal[10 + i] = cols[i];
        fill(w, 0x11);
        glos_pixels(w, &p);
        pix = glos_ptr(p.pixels);
        bytes = p.format.bpp / 8;
        r = glos_blit(w, 4, 2, src32, 6, 3, 6 * 4, &f32, 0);
        n = glos_blit(w, 4, 20, src8, 6, 3, 6, &f8, pal);
        check("blit", r == 0 && n == 0 && pix && !memcmp(pix + 2 * p.pitch + 4 * bytes, pix + 20 * p.pitch + 4 * bytes, 6 * bytes)
              && memcmp(pix + 2 * p.pitch + 4 * bytes, pix + 2 * p.pitch + 5 * bytes, bytes)
              && pix[2 * p.pitch + 3 * bytes] == 0x11 && pix[2 * p.pitch + 10 * bytes] == 0x11 && pix[5 * p.pitch + 4 * bytes] == 0x11,
              "r=%d n=%d", r, n);
        if (pix)                                /* the screen's own format: as they are */
            for (i = 0; i < 3; i++)
                memcpy(own + i * 6 * bytes, pix + (2 + i) * p.pitch + 4 * bytes, 6 * bytes);
        r = glos_blit(w, 30, 40, own, 6, 3, 6 * bytes, &p.format, 0);
        check("blit-same", r == 0 && pix && !memcmp(pix + 40 * p.pitch + 30 * bytes, pix + 2 * p.pitch + 4 * bytes, 6 * bytes)
              && !memcmp(pix + 42 * p.pitch + 30 * bytes, pix + 4 * p.pitch + 4 * bytes, 6 * bytes), "r=%d", r);
        r = glos_blit(w, -2, -1, src32, 6, 3, 6 * 4, &f32, 0);          /* partly outside: what is inside drawn */
        n = glos_blit(w, p.w - 3, p.h - 2, src32, 6, 3, 6 * 4, &f32, 0);
        check("blit-clip", r == 0 && n == 0 && pix && !memcmp(pix, pix + 3 * p.pitch + 6 * bytes, 4 * bytes)
              && glos_blit(w, 5000, 5000, src32, 6, 3, 6 * 4, &f32, 0) == 0, "r=%d n=%d", r, n);
        check("blit-bad", glos_blit(w, 0, 0, src32, 6, 3, 6 * 4, &f24, 0) == GLOS_E_ARGUMENT
              && glos_blit(w, 0, 0, src32, 6, 3, 8, &f32, 0) == GLOS_E_ARGUMENT
              && glos_blit(w, 0, 0, (void *)0xFFFFFF00u, 6, 3, 24, &f32, 0) == GLOS_E_ARGUMENT
              && glos_blit(w, 0, 0, src32, 0, 3, 24, &f32, 0) == GLOS_E_ARGUMENT, 0);
        memset(&v, 0, sizeof v);
        v.size = sizeof v;
        glos_version(&v);
        if (in_machine) {                       /* (N6g.6b) in a native machine: the engine and the card's memory are
                                                   the system VM's, whatever the card */
            struct glos_gpu g;
            struct glos_vram vr;
            memset(&g, 0, sizeof g);
            g.size = sizeof g;
            memset(&vr, 0, sizeof vr);
            vr.size = sizeof vr, vr.least = 65536, vr.align = 4096;
            check("gpu-machine", glos_call(GLOS_DRAW_GPU, &g) == GLOS_E_REFUSED
                  && glos_call(GLOS_DRAW_GPU_LOCK, 0) == GLOS_E_REFUSED      /* (GLOS's review: the engine's lock */
                  && glos_call(GLOS_DRAW_GPU_UNLOCK, 0) == GLOS_E_REFUSED   /* too, which api2_call answers itself) */
                  && glos_call(GLOS_DRAW_VRAM, &vr) == GLOS_E_REFUSED, 0);
        } else if (!(v.machine & GLOS_MACHINE_GPU)) {   /* no Matrox engine on this desktop: its calls say so */
            struct glos_gpu g;
            struct glos_vram vr;
            memset(&g, 0, sizeof g);
            g.size = sizeof g;
            memset(&vr, 0, sizeof vr);
            vr.size = sizeof vr, vr.least = 65536, vr.align = 4096;
            check("gpu-none", glos_call(GLOS_DRAW_GPU, &g) == GLOS_E_NO_GPU && glos_call(GLOS_DRAW_VRAM, &vr) != 0, 0);
        }
    }

    {                                           /* INPUT: the keyboard, the mode, pads, the game port, capture */
        struct glos_keys k;
        struct glos_pads pads;
        struct glos_gameport gp;
        struct glos_input_mode im = { sizeof im, 0, 99 };
        unsigned i, any = 0;
        r = glos_keys(&k);
        for (i = 0; i < sizeof k.down; i++)
            any |= k.down[i];
        check("input-keys", r == 0 && !any && k.mods == 0 && !GLOS_KEY_DOWN(&k, 0x1E), "r=%d any=%u mods=%u", r, any, k.mods);
        r = glos_call(GLOS_INPUT_MODE, &im);
        check("input-mode", r == 0 && im.flags == 0 && glos_input_mode(GLOS_INPUT_RAW) == 0
              && glos_call(GLOS_INPUT_MODE, &im) == 0 && im.flags == GLOS_INPUT_RAW && glos_input_mode(8) == GLOS_E_ARGUMENT
              && glos_input_mode(0) == 0, "r=%d flags=%u", r, im.flags);
        r = glos_pads(&pads, 1);
        /* (Loop A's PCs have no pad; a bench may: whichever, the game port's pads are those there are) */
        any = pads.pad[0].present | pads.pad[1].present;
        check("input-pads", r == 0 && pads.pad[0].present <= 1 && pads.pad[1].present <= 1 && glos_pads(&pads, 0) == 0,
              "r=%d present=%u,%u", r, pads.pad[0].present, pads.pad[1].present);
        r = glos_gameport(&gp);
        check("input-gameport", r == 0 && gp.mode <= 2 && gp.range >= 100 && (gp.pads != 0) == (any != 0), "r=%d on=%u mode=%u range=%u", r,
              gp.virtual_on, gp.mode, gp.range);
        r = glos_capture(w, 1);
        check("input-capture", r == 0 && glos_capture(w, 0) == 0 && glos_capture(w, 0) == 0, "r=%d", r);
    }

    d = glos_window("A dialog", 0, 0, 120, 60, GLOS_WK_DIALOG, GLOS_WF_ANYWHERE, w);
    r = glos_windows(0, list, 8, &count);
    check("win-dialog", d && r == 0 && count == 2 && (list[0].kind == GLOS_WK_DIALOG || list[1].kind == GLOS_WK_DIALOG)
          && prop(d, GLOS_PROP_WIN_STATE) == GLOS_WS_HIDDEN, "d=%x r=%d count=%u err=%d", d, r, count, glos_error());
    check("input-capture-hidden", glos_capture(d, 1) == GLOS_E_REFUSED, 0);
    check("win-dialog-props", prop(d, GLOS_PROP_WIN_TASKBAR) == 0 && glos_set(d, GLOS_PROP_WIN_FLASH, 1) == 0
          && prop(d, GLOS_PROP_WIN_FLASH) == 1, 0);
    {                                           /* a modal dialog: the focus asked for its owner goes to it */
        glos_handle md = glos_window("Modal", 0, 0, 100, 50, GLOS_WK_DIALOG, GLOS_WF_ANYWHERE | GLOS_WF_MODAL, w);
        int got_d = 0, lost_w = 0, k;
        r = md ? glos_show(md, GLOS_WS_NORMAL) : -1;
        for (k = 0; k < 20 && !(got_d && lost_w); k++)
            if (glos_event(ev, sizeof ev, 200, 1u << GLOS_AREA_WIN) > 0 && fo->ev.kind == GLOS_EV_FOCUS) {
                got_d |= fo->ev.handle == md && fo->got == 1;
                lost_w |= fo->ev.handle == w && fo->got == 0;
            }
        check("win-modal", md && r == 0 && got_d && lost_w, "md=%x r=%d got=%d lost=%d", md, r, got_d, lost_w);
        r = glos_focus(w);
        memset(list, 0, sizeof list);
        glos_windows(0, list, 8, &count);
        for (k = 0, n = -1; k < (int)count && k < 8; k++)
            if (list[k].focus)
                n = k;
        check("win-modal-keeps", r == 0 && n >= 0 && !strcmp(list[n].title, "Modal") && (list[n].flags & GLOS_WF_MODAL)
              && glos_event(ev, sizeof ev, 100, 1u << GLOS_AREA_WIN) == 0, "r=%d focus=%s", r, n >= 0 ? list[n].title : "?");
        check("win-modal-owner", !glos_window("x", 0, 0, 50, 50, GLOS_WK_DIALOG, GLOS_WF_MODAL, 0)
              && glos_error() == GLOS_E_ARGUMENT, "err=%d", glos_error());
        r = glos_close(md);
        n = await(GLOS_EV_FOCUS, w, ev, 2000);
        check("win-modal-gone", r == 0 && n && fo->got == 1, "r=%d n=%d", r, n);
    }
    r = glos_windows(0, list, 8, &count);
    t = glos_timer(5000, 0);
    check("win-owner-kind", !glos_window("x", 0, 0, 50, 50, GLOS_WK_DIALOG, 0, t) && glos_error() == GLOS_E_KIND, "err=%d",
          glos_error());
    check("win-owner-none", !glos_window("x", 0, 0, 50, 50, GLOS_WK_DIALOG, 0, 0x02000077u) && glos_error() == GLOS_E_HANDLE,
          "err=%d", glos_error());
    memset(&bad, 0, sizeof bad);
    bad.size = sizeof bad, bad.kind = 9, bad.w = bad.h = 50;
    check("win-kind", glos_call(GLOS_WIN_CREATE, &bad) == GLOS_E_ARGUMENT, 0);
    bad.kind = 0, bad.w = 0;
    check("win-empty", glos_call(GLOS_WIN_CREATE, &bad) == GLOS_E_ARGUMENT, 0);
    check("win-not-window", glos_show(t, GLOS_WS_NORMAL) == GLOS_E_KIND && glos_pixels(t, &p) == GLOS_E_KIND
          && glos_show(w, 9) == GLOS_E_ARGUMENT && glos_capture(t, 1) == GLOS_E_KIND, 0);
    check("win-drag-refused", glos_drag(w, GLOS_DRAG_MOVE) == GLOS_E_REFUSED, 0);
    glos_close(t);
    r = glos_close(d) || glos_close(w);
    check("win-close", r == 0 && glos_get(w, GLOS_PROP_WIN_STATE, &n) == GLOS_E_HANDLE && glos_pixels(w, &p) == GLOS_E_HANDLE
          && glos_windows(0, list, 8, &count) == 0 && count == 0, "r=%d count=%u", r, count);
    while (glos_event(ev, sizeof ev, 0, 0) > 0)
        ;
}

/* APITEST win: the events of a window, a line each, until it is closed. */
/* SETTINGS, DRAW's MODES and IDLE (step 5): what can be asked without changing anything. (The changes, their
   events, the theme's change and the saver are APITEST set's, under the agent: /RUN has no GLOS.CFG to write.) */
static void settings(void)
{
    static struct glos_mode modes[64];
    static char buf[1024];
    struct glos_schema sc;
    struct glos_theme th;
    struct glos_region rg;
    struct glos_time tm;
    struct glos_screen scr;
    struct glos_saver sv;
    struct glos_power pw;
    glos_handle h, h2;
    unsigned i, count = 0, found = 0, sorted = 1, texts = 1, n;
    int set = -1, r, e;

    r = glos_setting_get("input", "double_click", buf, sizeof buf, &set);
    check("setting-get", r == 0 && !strcmp(buf, "500") && set == 0, "r=%d value=%s set=%d", r, buf, set);
    r = glos_setting_get("Display", "ACCEL", buf, sizeof buf, &set);    /* (names in any case) */
    check("setting-case", r == 0 && !strcmp(buf, "on"), "r=%d value=%s", r, buf);
    memset(buf, 'x', 8);
    r = glos_setting_get("time", "server", buf, 5, &set);
    check("setting-room", r == GLOS_E_ROOM && !strcmp(buf, "pool"), "r=%d value=%.8s", r, buf);
    check("setting-none", glos_setting_get("input", "nothing", buf, sizeof buf, 0) == GLOS_E_SETTING
          && glos_setting_get("nowhere", "mode", buf, sizeof buf, 0) == GLOS_E_SETTING
          && glos_setting_get(0, "mode", buf, sizeof buf, 0) == GLOS_E_ARGUMENT, 0);

    r = glos_schema(0, &sc, buf, sizeof buf);
    count = sc.count;
    for (i = 0; r == 0 && i < count; i++) {
        const char *sec, *key, *choices, *def, *label, *desc;
        if (glos_schema(i, &sc, buf, sizeof buf) != 0 || sc.count != count) {
            texts = 0;
            break;
        }
        sec = buf, key = sec + strlen(sec) + 1, choices = key + strlen(key) + 1, def = choices + strlen(choices) + 1;
        label = def + strlen(def) + 1, desc = label + strlen(label) + 1;
        texts &= sec[0] && key[0] && label[0] && desc[0] && (unsigned)(desc + strlen(desc) + 1 - buf) == sc.length
                 && sc.kind >= GLOS_SK_CHOICE && sc.kind <= GLOS_SK_ENV && sc.when <= GLOS_SET_APP;
        if (!strcmp(sec, "desktop") && !strcmp(key, "theme"))
            found += sc.kind == GLOS_SK_CHOICE && sc.when == GLOS_SET_NOW && !strcmp(choices, "classic|terminal|synthwave|ninety-eight")
                     && !strcmp(def, "classic") && strchr(label, '&') != 0;
        if (!strcmp(sec, "saver") && !strcmp(key, "wait"))
            found += sc.kind == GLOS_SK_NUMBER && sc.min == 1 && sc.max == 240 && !strcmp(choices, "off");
    }
    check("schema", r == 0 && count >= 50 && texts && found == 2, "r=%d count=%u texts=%u found=%u", r, count, texts, found);
    e = glos_schema(count, &sc, buf, sizeof buf);
    r = glos_schema(0, &sc, buf, 4);
    check("schema-ends", e == GLOS_E_ARGUMENT && sc.count == count && r == GLOS_E_ROOM && sc.length > 4, "e=%d r=%d", e, r);

    for (i = 0, r = 0; i < GLOS_WATCH_MAX; i++) {       /* as many sections as may be watched, and no more */
        char name[8] = "s0";
        name[1] = (char)('0' + i);
        r |= glos_setting_watch(name, 1);
    }
    e = glos_setting_watch("ninth", 1);
    check("watch", r == 0 && e == GLOS_E_MEMORY && glos_setting_watch("s3", 1) == 0 && glos_setting_watch("s3", 0) == 0
          && glos_setting_watch("ninth", 1) == 0 && glos_setting_watch(0, 0) == 0, "r=%d e=%d", r, e);

    r = glos_theme(&th);
    /* (2.27) Classic (the suite's, and a fresh GLOS's): its colours, sizes and style; effects out only */
    check("theme", r == 0 && !strcmp(th.name, "classic") && th.flags == 0 && th.roles == GLOS_ROLES
          && th.colour[GLOS_ROLE_FACE] == 0xCCCCCC && th.colour[GLOS_ROLE_MARK] == 0x336699
          && th.colour[GLOS_ROLE_TITLE] == 0xCCCCCC && th.border == 1 && th.title == 18 && th.bar == 20 && th.text == 1
          && th.frame == GLOS_FRAME_RIDGE && th.title_fill == GLOS_FILL_STRIPES && th.title_align == 1
          && th.bevel == GLOS_BEVEL_SOFT && th.corner == 4 && th.shadow == 4 && th.face == GLOS_FACE_SANS
          && (th.effects == 0 || th.effects == 1) && th.colour2[GLOS_ROLE2_LIGHT] == 0xFFFFFF
          && th.colour2[GLOS_ROLE2_GLOW] == 0xFF000000u && th.box == 10,       /* (2.31: box) */
          "r=%d name=%s face=%06x title=%d frame=%d fill=%d bevel=%d effects=%d", r, th.name, th.colour[GLOS_ROLE_FACE],
          th.title, th.frame, th.title_fill, th.bevel, th.effects);
    memset(&tm, 0, sizeof tm);
    tm.size = sizeof tm;
    glos_time(&tm);
    r = glos_region(&rg);
    check("region", r == 0 && rg.date == GLOS_DATE_YMD && rg.date_sep == '-' && rg.clock12 == 0 && rg.decimal == '.'
          && rg.thousands == ',' && rg.first_day == 1 && rg.codepage == 0 && !strcmp(rg.layout, "us")
          && !strcmp(rg.language, "en") && rg.offset == tm.offset,
          "r=%d date=%u%c clock12=%u offset=%d", r, rg.date, rg.date_sep, rg.clock12, rg.offset);

    memset(&scr, 0, sizeof scr);
    scr.size = sizeof scr;
    glos_screen(&scr);
    r = glos_modes(modes, 64, &count);
    for (i = 0, found = 0; r == 0 && i < count && i < 64; i++) {
        found |= modes[i].w == scr.w && modes[i].h == scr.h && modes[i].bits == scr.format.bpp;
        if (i && (modes[i].w < modes[i - 1].w || (modes[i].w == modes[i - 1].w && modes[i].h < modes[i - 1].h)))
            sorted = 0;
    }
    check("modes", r == 0 && count >= 3 && found && sorted, "r=%d count=%u screen=%dx%dx%u found=%u sorted=%u", r, count,
          scr.w, scr.h, scr.format.bpp, found, sorted);
    n = 0;
    r = glos_modes(modes, 1, &n);
    check("modes-room", r == GLOS_E_ROOM && n == count, "r=%d count=%u", r, n);
    monitor_case(modes, count);

    n = glos_idle();
    glos_sleep(300);
    i = glos_idle();
    check("idle", i >= n + 250 && i < n + 2000, "before=%u after=%u", n, i);
    h = glos_awake();
    h2 = glos_awake();
    r = glos_saver(GLOS_SAVER_STATE, &sv);
    e = (int)sv.awake;
    glos_close(h);
    glos_saver(GLOS_SAVER_STATE, &sv);
    check("awake", h && h2 && h != h2 && r == 0 && e == 2 && sv.awake == 1 && sv.on == 0 && sv.wait == 0
          && glos_close(h2) == 0 && glos_close(h2) == GLOS_E_HANDLE && glos_saver(7, 0) == GLOS_E_ARGUMENT,
          "r=%d awake=%d then=%u on=%u wait=%u", r, e, sv.awake, sv.on, sv.wait);
    r = glos_power(0, 0, &pw);
    e = pw.can & (1u << GLOS_POWER_OFF) ? 0 : glos_power(1, GLOS_POWER_OFF, 0);     /* (never turned off here) */
    check("power", r == 0 && pw.state == GLOS_POWER_ON && (pw.can == 0 || (pw.can & 1)) && (e == 0 || e == GLOS_E_REFUSED)
          && glos_power(1, 9, 0) == GLOS_E_ARGUMENT, "r=%d state=%u can=%x off=%d", r, pw.state, pw.can, e);
}

/* CLIP (step 6): the clipboard in one format and in several, read whole while it is changed, private formats,
   large data in pieces, transactions dropped, its event; and DND's refusals (a drag itself needs the mouse:
   APITEST dnd, under the agent). */
static void clipboard(void)
{
    static unsigned char big[300000], back[300000];
    unsigned char ev[GLOS_EV_MAX];
    struct glos_clip_formats f;
    struct { struct glos_clip_image h; unsigned px[6]; } img = { { 3, 2 }, { 1, 2, 3, 4, 5, 6 } }, img2;
    char buf[64];
    glos_handle w, r, r2;
    unsigned len = 0, serial, priv, priv2, i, total = 0, sum = 0, sum2 = 0, text[1] = { GLOS_CLIP_TEXT };
    int e, n, ok;

    while (glos_event(ev, sizeof ev, 0, 0) > 0)         /* (the cases before: their events out of the way) */
        ;
    glos_clip_formats(0, &f);
    serial = f.serial;
    e = glos_clip_put(GLOS_CLIP_TEXT, "hello, clipboard", 16);
    n = await(GLOS_EV_CLIP, 0, ev, 2000);
    memset(buf, 0, sizeof buf);
    ok = e == 0 && n == (int)sizeof(struct glos_ev_clip) && glos_clip_get(GLOS_CLIP_TEXT, buf, sizeof buf, &len) == 0
         && len == 16 && !strcmp(buf, "hello, clipboard") && glos_clip_formats(0, &f) == 0 && f.count == 1
         && f.format[0] == GLOS_CLIP_TEXT && f.length[0] == 16 && f.serial > serial
         && ((struct glos_ev_clip *)ev)->serial == f.serial;
    check("clip-text", ok, "e=%d ev=%d len=%u text=%s count=%u serial=%u", e, n, len, buf, f.count, f.serial);
    memset(buf, 'x', sizeof buf);
    e = glos_clip_get(GLOS_CLIP_TEXT, buf, 5, &len);
    check("clip-room", e == GLOS_E_ROOM && len == 16 && !memcmp(buf, "hellox", 6)
          && glos_clip_get(GLOS_CLIP_IMAGE, buf, sizeof buf, &len) == GLOS_E_ARGUMENT, "e=%d len=%u", e, len);

    priv = glos_clip_format("glos.test.one");
    priv2 = glos_clip_format("glos.test.two");
    check("clip-private", priv >= GLOS_CLIP_PRIVATE && priv2 >= GLOS_CLIP_PRIVATE && priv != priv2
          && glos_clip_format("glos.test.one") == priv && glos_clip_format("") == 0 && glos_clip_format("two words") == 0,
          "one=%x two=%x", priv, priv2);

    /* Several formats at once; a reader keeps the clipboard it opened whatever is put meanwhile. */
    w = glos_clip_open(1);
    e = glos_clip_add(w, GLOS_CLIP_TEXT, "first", 5) | glos_clip_add(w, GLOS_CLIP_IMAGE, &img, sizeof img)
        | glos_clip_add(w, priv, "private!", 8) | glos_clip_add(w, GLOS_CLIP_TEXT, "three formats", 13);
    glos_clip_get(GLOS_CLIP_TEXT, buf, sizeof buf, &len);       /* (not yet the clipboard: until its CLOSE) */
    ok = e == 0 && len == 16 && glos_close(w) == 0;
    r = glos_clip_open(0);
    e = glos_clip_put(GLOS_CLIP_TEXT, "newer", 5);
    memset(buf, 0, sizeof buf);
    memset(&img2, 0, sizeof img2);
    ok &= e == 0 && glos_clip_formats(r, &f) == 0 && f.count == 3 && glos_clip_read(r, GLOS_CLIP_TEXT, buf, sizeof buf, 0, &total) == 13
          && total == 13 && !strcmp(buf, "three formats") && glos_clip_read(r, GLOS_CLIP_IMAGE, &img2, sizeof img2, 0, 0) == (int)sizeof img
          && !memcmp(&img, &img2, sizeof img) && glos_clip_read(r, priv, buf, sizeof buf, 0, 0) == 8 && !memcmp(buf, "private!", 8)
          && glos_clip_read(r, priv2, buf, sizeof buf, 0, 0) == -GLOS_E_ARGUMENT;
    r2 = glos_clip_open(0);
    memset(buf, 0, sizeof buf);
    ok &= glos_clip_read(r2, GLOS_CLIP_TEXT, buf, sizeof buf, 0, 0) == 5 && !strcmp(buf, "newer") && glos_clip_formats(r2, &f) == 0
          && f.count == 1 && glos_close(r) == 0 && glos_close(r2) == 0 && glos_close(r2) == GLOS_E_HANDLE;
    check("clip-transactions", ok, "e=%d count=%u total=%u text=%s", e, f.count, total, buf);

    /* Transactions that change nothing: no PUT; COMMIT set to 0; and what a transaction refuses. */
    w = glos_clip_open(1);
    glos_close(w);
    w = glos_clip_open(1);
    glos_clip_add(w, GLOS_CLIP_TEXT, "dropped", 7);
    e = glos_set(w, GLOS_PROP_CLIP_COMMIT, 0);
    glos_close(w);
    memset(buf, 0, sizeof buf);
    glos_clip_get(GLOS_CLIP_TEXT, buf, sizeof buf, &len);
    r = glos_clip_open(0);
    w = glos_clip_open(1);
    ok = e == 0 && !strcmp(buf, "newer") && glos_clip_add(r, GLOS_CLIP_TEXT, "x", 1) == GLOS_E_REFUSED
         && glos_set(r, GLOS_PROP_CLIP_COMMIT, 0) == GLOS_E_REFUSED && glos_clip_add(w, 0, "x", 1) == GLOS_E_ARGUMENT
         && glos_clip_add(w, 77, "x", 1) == GLOS_E_ARGUMENT && glos_clip_add(w, GLOS_CLIP_TEXT, (void *)0xFFFFFF00u, 64) == GLOS_E_ARGUMENT
         && glos_clip_add(0x0D000077u, GLOS_CLIP_TEXT, "x", 1) == GLOS_E_HANDLE && glos_clip_read(w, GLOS_CLIP_TEXT, buf, 4, 0, 0) == 0;
    glos_close(r);
    glos_close(w);                                      /* (its only PUTs failed: nothing to commit) */
    check("clip-dropped", ok, "e=%d text=%s", e, buf);

    /* Large data, read back a piece at a time. */
    for (i = 0; i < sizeof big; i++) {
        big[i] = (unsigned char)(i * 7 + (i >> 9));
        sum += big[i];
    }
    e = glos_clip_put(priv, big, sizeof big);
    r = glos_clip_open(0);
    for (i = 0; i < sizeof back; i += (unsigned)n)
        if ((n = glos_clip_read(r, priv, back + i, 70001, i, &total)) <= 0)
            break;
    for (len = 0; len < sizeof back; len++)
        sum2 += back[len];
    check("clip-large", e == 0 && i == sizeof big && total == sizeof big && sum == sum2 && !memcmp(big, back, sizeof big)
          && glos_clip_read(r, priv, back, 10, sizeof big, 0) == 0, "e=%d read=%u total=%u", e, i, total);
    glos_close(r);
    glos_clip_put(GLOS_CLIP_TEXT, "left by APITEST", 15);       /* (it stays when the app has ended) */

    /* DND without the mouse: every way a drag is refused. */
    w = glos_clip_open(1);
    glos_clip_add(w, GLOS_CLIP_TEXT, "drag", 4);
    r = glos_window("APITEST D", 300, 300, 80, 60, GLOS_WK_NORMAL, 0, 0);
    glos_show(r, GLOS_WS_NORMAL);
    e = glos_dnd(r, w, GLOS_DND_COPY, 0, 0, 0);                 /* no button is down in it */
    ok = e == GLOS_E_REFUSED && glos_close(w) == GLOS_E_HANDLE;  /* (the call closed the transaction) */
    w = glos_clip_open(1);
    e = glos_dnd(r, w, GLOS_DND_COPY, 0, 0, 0);                 /* nothing was put in it */
    ok &= e == GLOS_E_ARGUMENT && glos_dnd(r, 0, GLOS_DND_COPY, 0, 0, 0) == GLOS_E_ARGUMENT;
    ok &= glos_dnd_target(r, GLOS_DND_COPY | GLOS_DND_MOVE, text, 1) == 0 && glos_dnd_target(r, GLOS_DND_COPY, text, 0) == GLOS_E_ARGUMENT
          && glos_dnd_target(r, 8, text, 1) == GLOS_E_ARGUMENT && glos_dnd_target(0x02000077u, GLOS_DND_COPY, text, 1) == GLOS_E_HANDLE
          && glos_dnd_answer(r, GLOS_DND_COPY) == GLOS_E_REFUSED && glos_dnd_target(r, 0, 0, 0) == 0
          && glos_dnd_target(0, GLOS_DND_COPY, text, 1) == GLOS_E_REFUSED      /* (the bare desktop's are the shell's) */
          && glos_dnd_target(0, 0, 0, 0) == 0;
    glos_close(r);
    check("dnd-refused", ok, "e=%d", e);
}

/* FS (step 7): a folder's entries in batches, several files' details, the drives, watches, a disk's sectors. The
   folder of many files is made here (C:\OUT\MANY: `many` files; 2,000 in Loop A). */
static struct glos_fs_entry *entry_named(void *buf, unsigned count, const char *name)
{
    struct glos_fs_entry *e = buf;
    unsigned i;
    for (i = 0; i < count; i++, e = GLOS_FS_NEXT(e))
        if (!strcmp(e->name, name))
            return e;
    return 0;
}

/* (2.17) DRAW's MODES with kinds and refresh (the same modes, in the same order), and MONITOR: the EDID in use and
   the monitor's own; bad bytes refused; the bytes in use written as the override (from=override, the same bytes,
   the desktop not set again) and taken away again. */
static void monitor_case(const struct glos_mode *modes, unsigned count)
{
    static struct glos_mode_info info[128];
    static unsigned char edid[512], own[512], zero[128];
    struct glos_monitor q, o;
    unsigned n = 0, i, same = 1, kinds = 1;
    int r = glos_modes_info(info, 128, &n);
    for (i = 0; r == 0 && i < n && i < count && i < 64; i++) {
        same &= info[i].w == modes[i].w && info[i].h == modes[i].h && info[i].bits == modes[i].bits;
        kinds &= info[i].kind <= GLOS_MODE_QUARTER && (info[i].kind != GLOS_MODE_QUARTER || (info[i].flags & GLOS_MODE_ZOOM));
    }
    check("modes-info", r == 0 && n == count && same && kinds, "r=%d count=%u same=%u kinds=%u", r, n, same, kinds);
    memset(&q, 0, sizeof q);
    q.what = GLOS_MONITOR_GET, q.buffer = (unsigned)edid, q.room = sizeof edid;
    r = glos_monitor(&q);
    memset(&o, 0, sizeof o);
    o.what = GLOS_MONITOR_OWN, o.buffer = (unsigned)own, o.room = sizeof own;
    i = (unsigned)glos_monitor(&o);
    check("monitor-get", r == 0 && i == 0 && q.length % 128 == 0 && q.from <= GLOS_MONITOR_FROM_OVERRIDE
          && (!q.length || (edid[0] == 0 && edid[1] == 0xFF && edid[7] == 0)) && q.file[0]
          && (q.from != GLOS_MONITOR_FROM_MONITOR || (o.length == q.length && !memcmp(own, edid, q.length))),
          "r=%d own=%d length=%u from=%u own-length=%u maker=%s product=%04x file=%s", r, (int)i, q.length, q.from,
          o.length, q.maker, q.product, q.file);
    memset(&o, 0, sizeof o);
    o.what = GLOS_MONITOR_SET, o.buffer = (unsigned)zero, o.room = sizeof zero;
    r = glos_monitor(&o);
    o.room = 100;
    i = (unsigned)glos_monitor(&o);
    check("monitor-refused", r == GLOS_E_ARGUMENT && i == GLOS_E_ARGUMENT, "r=%d short=%d", r, (int)i);
    if (!q.length || q.from != GLOS_MONITOR_FROM_MONITOR)
        return;                                 /* (no EDID, or an override there already: left as it is) */
    memset(&o, 0, sizeof o);
    o.what = GLOS_MONITOR_SET, o.buffer = (unsigned)edid, o.room = q.length;
    r = glos_monitor(&o);
    memset(&q, 0, sizeof q);
    q.what = GLOS_MONITOR_GET, q.buffer = (unsigned)own, q.room = sizeof own;
    i = (unsigned)glos_monitor(&q);
    check("monitor-set", r == 0 && o.changed == 0 && i == 0 && q.from == GLOS_MONITOR_FROM_OVERRIDE
          && q.length == o.room && !memcmp(own, edid, q.length), "r=%d changed=%u get=%d from=%u length=%u", r,
          o.changed, (int)i, q.from, q.length);
    memset(&o, 0, sizeof o);
    o.what = GLOS_MONITOR_CLEAR;
    r = glos_monitor(&o);
    memset(&q, 0, sizeof q);
    q.what = GLOS_MONITOR_GET, q.buffer = (unsigned)own, q.room = sizeof own;
    i = (unsigned)glos_monitor(&q);
    check("monitor-clear", r == 0 && i == 0 && q.from == GLOS_MONITOR_FROM_MONITOR, "r=%d get=%d from=%u", r, (int)i,
          q.from);
}

/* (2.16) FS's DEFRAG: the arguments refused; C: looked at (natively: the run's state to its end, the figures, a
   map with clusters in use, a cell's file named, the handle closed; hosted, C: is FreeDOS's: refused, saying it
   wants a native start). The line says which ("looked" or "hosted"): jobs.py wants "looked" natively. */
static void fs_defrag(void)
{
    struct glos_fs_defrag q;
    unsigned char map[64];
    unsigned i, used = 0, bad = 0, polls = 0;
    int r, at = -1;
    memset(&q, 0, sizeof q);
    q.drive = 2, q.way = 3;
    bad += glos_fs_defrag(&q) != GLOS_E_ARGUMENT;
    q.way = GLOS_DEFRAG_LOOK, q.cells = 70000, q.map = (unsigned)map;
    bad += glos_fs_defrag(&q) != GLOS_E_ARGUMENT;
    memset(&q, 0, sizeof q);
    q.drive = 2, q.way = GLOS_DEFRAG_LOOK;
    r = glos_fs_defrag(&q);
    if (r == GLOS_E_REFUSED) {
        check("fs-defrag", bad == 0 && strstr(q.text, "native") != 0, "hosted bad=%u text=%s", bad, q.text);
        return;
    }
    while (r == 0 && (q.state == GLOS_DEFRAG_ST_STARTING || q.state == GLOS_DEFRAG_ST_RUNNING) && polls++ < 300) {
        glos_sleep(100);
        r = glos_fs_defrag(&q);
    }
    q.map = (unsigned)map, q.cells = sizeof map;
    r = r ? r : glos_fs_defrag(&q);
    for (i = 0; i < sizeof map; i++)
        if (map[i] == GLOS_DEFRAG_C_USED || map[i] == GLOS_DEFRAG_C_PIECES) {
            used++;
            if (at < 0)
                at = (int)i;
        }
    q.map = 0, q.flags = GLOS_DEFRAG_NAME, q.cell = at < 0 ? 0 : (unsigned)at;
    bad += glos_fs_defrag(&q) != 0 || q.text[0] != '\\';
    check("fs-defrag", r == 0 && bad == 0 && q.state == GLOS_DEFRAG_ST_DONE && q.files > 0 && q.clusters > 0
          && q.cluster_bytes >= 512 && used > 0 && glos_close(q.handle) == 0,
          "looked r=%d bad=%u state=%u files=%u pieces=%u advice=%u clusters=%u used=%u cell=%d name=%s polls=%u",
          r, bad, q.state, q.files, q.in_pieces, q.advice, q.clusters, used, at, q.text, polls);
}

static void files(unsigned many)
{
    static unsigned char buf[16384], seen[4096 / 8];
    static unsigned char sec[4 * 512], back[4 * 512], run[32 * 512], one[32 * 512];
    static struct glos_fs_drive dr[26];
    unsigned char ev[GLOS_EV_MAX];
    struct glos_fs_entry *e;
    struct glos_fs_sectors q;
    glos_handle l = 0, w, w2;
    unsigned count = 0, total = 0, batches = 0, i, n, t0, first_ms = 0, dups = 0, c = 0, a = 0, x;
    char name[64];
    int r, ok, fd;

    /* A small folder in one batch (the test's own: GLOS's folder): what DOS says of a file. */
    r = glos_fs_list(&l, home, buf, sizeof buf, &count, 0);
    e = entry_named(buf, count, "APITEST.EXE");
    ok = r == 0 && l == 0 && count >= 3 && e && e->bytes_lo > 100000 && e->bytes_hi == 0 && !(e->attr & GLOS_FA_FOLDER)
         && (e->mtime >> 25) + 1980 >= 2026 && !e->short_name[0] && !(e->size & 3) && entry_named(buf, count, "GLOSK.BIN")
         && !entry_named(buf, count, ".") && !entry_named(buf, count, "..");
    check("fs-list", ok, "r=%d count=%u bytes=%u attr=%x year=%u", r, count, e ? e->bytes_lo : 0, e ? e->attr : 0,
          e ? (e->mtime >> 25) + 1980 : 0);
    r = glos_fs_list(&l, "C:\\NOSUCH.DIR", buf, sizeof buf, &count, 0);
    mkdir("C:\\OUT\\EMPTY", 0777);
    ok = r == GLOS_E_ARGUMENT && glos_fs_list(&l, "C:\\OUT\\EMPTY", buf, sizeof buf, &count, 0) == 0 && count == 0 && l == 0
         && glos_fs_list(&l, home_slash, buf, sizeof buf, &count, 0) == 0 && count >= 3      /* (slashes either way) */
         && glos_fs_list(&l, home, buf, 512, &count, 0) == GLOS_E_ARGUMENT                    /* (too little room) */
         && glos_fs_list(&l, 0, buf, sizeof buf, &count, 0) == GLOS_E_ARGUMENT;
    rmdir("C:\\OUT\\EMPTY");
    check("fs-list-none", ok, "r=%d count=%u", r, count);

    /* A folder of many files, a small batch at a time: every name once; then in large batches; a listing closed
       before its end. */
    mkdir("C:\\OUT\\MANY", 0777);
    for (i = 0; i < many; i++) {
        snprintf(name, sizeof name, "C:\\OUT\\MANY\\F%04u.TMP", i);
        if ((fd = _creat(name, 0)) < 0)
            break;
        _close(fd);
        if (i % 50 == 49)                       /* (Loop A takes a minute's silence for a hang: natively on the
                                                   486, 2026-12-10, a create in a folder of 1,300 files took 255 ms,
                                                   each one a scan of the folder, so 200 between lines ran over) */
            com1("HX-APITEST making\r\n");
    }
    n = i;
    memset(seen, 0, sizeof seen);
    t0 = glos_ticks();
    l = 0;
    do {
        if ((r = glos_fs_list(&l, "C:\\OUT\\MANY", buf, 2048, &count, 0)) != 0)
            break;
        if (!batches++)
            first_ms = glos_ticks() - t0;
        for (i = 0, e = (struct glos_fs_entry *)buf; i < count; i++, e = GLOS_FS_NEXT(e)) {
            if (sscanf(e->name, "F%u.TMP", &x) == 1 && x < many && strlen(e->name) == 9) {
                dups += seen[x / 8] >> (x % 8) & 1;
                seen[x / 8] |= (unsigned char)(1u << (x % 8));
            } else {
                dups += 1000;
            }
        }
        total += count;
    } while (l);
    t0 = glos_ticks() - t0;
    check("fs-list-many", r == 0 && n == many && total == many && !dups && batches > many / 60 && !l,
          "r=%d made=%u listed=%u dups=%u batches=%u first=%ums all=%ums", r, n, total, dups, batches, first_ms, t0);
    total = batches = 0;
    t0 = glos_ticks();
    do {
        if ((r = glos_fs_list(&l, "C:\\OUT\\MANY", buf, sizeof buf, &count, 0)) != 0)
            break;
        batches++;
        total += count;
    } while (l);
    t0 = glos_ticks() - t0;
    check("fs-list-large", r == 0 && total == many && batches >= 1 && batches <= many / 250 + 2, "r=%d listed=%u batches=%u all=%ums",
          r, total, batches, t0);
    l = 0;
    r = glos_fs_list(&l, "C:\\OUT\\MANY", buf, 1024, &count, 0);
    w = l;
    ok = r == 0 && l && count && glos_close(l) == 0 && glos_fs_list(&w, 0, buf, 1024, &count, 0) == GLOS_E_HANDLE;
    check("fs-list-closed", ok, "r=%d count=%u", r, count);
    for (i = 0; i < many; i++) {
        snprintf(name, sizeof name, "C:\\OUT\\MANY\\F%04u.TMP", i);
        remove(name);
        if (i % 50 == 49)
            com1("HX-APITEST removing\r\n");
    }
    rmdir("C:\\OUT\\MANY");

    /* Several files' details at once: a file, a folder, a drive's root, one that isn't there. */
    {
        static char paths[400];
        int k = 0;
        k += snprintf(paths + k, sizeof paths - k, "%s\\APITEST.EXE", home) + 1;
        k += snprintf(paths + k, sizeof paths - k, "%s", home) + 1;
        k += snprintf(paths + k, sizeof paths - k, "C:\\") + 1;
        k += snprintf(paths + k, sizeof paths - k, "%s\\NOPE.XXX", home) + 1;
        paths[k] = 0;
        r = glos_fs_info(paths, 4, buf, sizeof buf, 0);
    }
    e = (struct glos_fs_entry *)buf;
    ok = r == 0 && !strcmp(e->name, "APITEST.EXE") && e->bytes_lo > 100000 && !(e->attr & GLOS_FA_FOLDER);
    e = GLOS_FS_NEXT(e);
    ok = ok && (e->attr & GLOS_FA_FOLDER) && !strcasecmp(e->name, strrchr(home, '\\') + 1);
    e = GLOS_FS_NEXT(e);
    ok = ok && (e->attr & GLOS_FA_FOLDER) && e->attr != GLOS_FA_NONE;
    e = GLOS_FS_NEXT(e);
    ok = ok && e->attr == GLOS_FA_NONE && (e->bytes_lo == 2 || e->bytes_lo == 18);
    check("fs-info", ok && glos_fs_info(home, 1, buf, 8, 0) == GLOS_E_ROOM && glos_fs_info("X\0", 0, buf, 64, 0) == GLOS_E_ARGUMENT,
          "r=%d none=%x error=%u", r, e->attr, e->bytes_lo);

    /* The drives: C is a hard disk with its details; a drive asked for by its letter; one that isn't there. */
    r = glos_fs_drives(0, dr, 26, &count);
    for (i = 0; i < count; i++) {
        if (dr[i].letter == 'C')
            c = i + 1;
        if (dr[i].letter == 'A')
            a = i + 1;
    }
    ok = r == 0 && c && dr[c - 1].kind == GLOS_DRIVE_HARD && (dr[c - 1].flags & GLOS_DRIVE_DETAILS) && dr[c - 1].total_kb > 1000
         && dr[c - 1].free_kb <= dr[c - 1].total_kb && !strncmp(dr[c - 1].system, "FAT", 3)
         && (!a || (dr[a - 1].kind == GLOS_DRIVE_FLOPPY && !(dr[a - 1].flags & GLOS_DRIVE_DETAILS)));
    check("fs-drives", ok, "r=%d count=%u C=%u kind=%u flags=%x total=%uK free=%uK system=%s label=%s", r, count, c,
          c ? dr[c - 1].kind : 0, c ? dr[c - 1].flags : 0, c ? dr[c - 1].total_kb : 0, c ? dr[c - 1].free_kb : 0,
          c ? dr[c - 1].system : "", c ? dr[c - 1].label : "");
    r = glos_fs_drives('c', dr, 1, &n);
    ok = r == 0 && n == 1 && dr[0].letter == 'C' && (dr[0].flags & GLOS_DRIVE_DETAILS) && glos_fs_drives('Q', dr, 1, &n) == 0 && n == 0
         && glos_fs_drives('1', dr, 1, &n) == GLOS_E_ARGUMENT && glos_fs_drives(0, dr, 0, &n) == GLOS_E_ROOM && n == count;
    check("fs-drive-one", ok, "r=%d n=%u long=%u", r, n, (dr[0].flags & GLOS_DRIVE_LONG) != 0);

    /* Watches: a folder (a file made in it), a file (another file made beside it is not its change; it is). */
    while (glos_event(ev, sizeof ev, 0, 0) > 0)
        ;
    w = glos_fs_watch("C:\\OUT");
    w2 = glos_fs_watch("C:\\OUT\\WATCHED.TXT");
    fd = _creat("C:\\OUT\\OTHER.TXT", 0);
    _close(fd);
    n = (unsigned)await(GLOS_EV_FS, w, ev, 3000);
    x = (unsigned)await(GLOS_EV_FS, w2, ev, 700);        /* (the file's watch: not told of the other file) */
    fd = _creat("C:\\OUT\\WATCHED.TXT", 0);
    _close(fd);
    i = (unsigned)await(GLOS_EV_FS, w2, ev, 3000);
    ok = w && w2 && n == sizeof(struct glos_ev) && !x && i == sizeof(struct glos_ev) && glos_close(w) == 0 && glos_close(w2) == 0;
    remove("C:\\OUT\\OTHER.TXT");
    remove("C:\\OUT\\WATCHED.TXT");
    while (glos_event(ev, sizeof ev, 300, 1u << GLOS_AREA_FS) > 0)
        x += 100;                                       /* (closed: told no more) */
    check("fs-watch", ok && x == 0 && !glos_fs_watch("OUT") && !glos_fs_watch(0) && glos_close(w) == GLOS_E_HANDLE,
          "folder=%u other=%u file=%u", n, x, i);

    /* Sectors: the first hard disk read, never written; the scratch disk (the second) written and read back. */
    memset(&q, 0, sizeof q);
    q.disk = 0x80;
    q.count = 1;
    q.buffer = (unsigned)sec;
    r = glos_fs_sectors(&q);
    ok = r == 0 && q.bytes == 512 && q.total_lo > 1000 && sec[510] == 0x55 && sec[511] == 0xAA;
    q.write = 1;
    ok = ok && glos_fs_sectors(&q) == GLOS_E_REFUSED;   /* (GLOS's own disk) */
    q.write = 0;
    q.count = 33;
    ok = ok && glos_fs_sectors(&q) == GLOS_E_ARGUMENT;
    q.count = 1;
    q.disk = 0x8F;                                      /* no such disk: the BIOS says so */
    x = (unsigned)glos_fs_sectors(&q);
    check("fs-sectors", ok && x == GLOS_E_REFUSED && q.error, "r=%d total=%u sig=%02x%02x none=%u error=%x", r, q.total_lo, sec[510],
          sec[511], x, q.error);
    /* A call's most, 32 sectors, in one run: the same bytes as sector by sector. Of the hard disk; and of the
       floppy drive if a disk is in it (its tracks are 18 sectors: the run is three of the BIOS's calls). The hard
       disk's are sectors 0-31, the MBR and the gap before the first partition, which nothing writes while the
       suite runs: sectors 50-81 were the first FAT's on Loop A's native disk, and native GLOS's DOS writes a FAT
       up to 2 s after a change, so the run and the singles could straddle a write (the native-dos session's
       finding, 1 run in 4 on the native 486 beside another emulator). */
    for (c = 0; c < 2; c++) {
        memset(&q, 0, sizeof q);
        q.disk = c ? 0 : 0x80;
        q.lba_lo = c ? 10 : 0;
        q.count = 32;
        q.buffer = (unsigned)run;
        memset(run, 0xEE, sizeof run), memset(one, 0xDD, sizeof one);
        r = glos_fs_sectors(&q);
        if (r != 0 && c) {
            check("fs-sectors-floppy", 1, "no floppy to read (r=%d error=%x)", r, q.error);
            break;
        }
        for (i = 0, x = 0; i < 32; i++) {
            q.lba_lo = (c ? 10 : 0) + i;
            q.count = 1;
            q.buffer = (unsigned)(one + i * 512);
            x += glos_fs_sectors(&q) != 0;
        }
        for (i = 0, n = 0; i < sizeof run; i++)
            n += run[i] != 0;
        check(c ? "fs-sectors-floppy" : "fs-sectors-run", r == 0 && x == 0 && !memcmp(run, one, sizeof run),
              "r=%d singles failed=%u same=%d bytes set=%u total=%u", r, x, !memcmp(run, one, sizeof run), n, q.total_lo);
        /* (the two were filled with other bytes: the same now, both were read) */
    }
    /* (2.14) FORMAT's and SHOW's refusals of what they can't be asked (no floppy is formatted here: the suite's
       PC may have a disk in the drive that is not the suite's); and a floppy's sectors read by a layout given,
       the drive's own: the same bytes as without (if a disk is in). */
    {
        struct glos_fs_format f;
        unsigned bad = 0;
        memset(&f, 0, sizeof f);
        f.disk = 2, f.cylinders = 80, f.sectors = 18;
        bad += glos_fs_format(&f) != GLOS_E_ARGUMENT;
        f.disk = 0, f.cylinder = 80;
        bad += glos_fs_format(&f) != GLOS_E_ARGUMENT;
        f.cylinder = 0, f.sectors = 0;
        bad += glos_fs_format(&f) != GLOS_E_ARGUMENT;
        f.sectors = 37;
        bad += glos_fs_format(&f) != GLOS_E_ARGUMENT;
        bad += glos_shell_show(99) != GLOS_E_ARGUMENT;
        memset(&q, 0, sizeof q);
        q.disk = 0x80, q.count = 1, q.buffer = (unsigned)sec, q.spt = 18, q.heads = 2, q.cylinders = 80;
        bad += glos_fs_sectors(&q) != GLOS_E_ARGUMENT;  /* (a layout is a floppy's only) */
        memset(&q, 0, sizeof q);
        q.disk = 0, q.lba_lo = 20, q.count = 1, q.buffer = (unsigned)one;
        r = glos_fs_sectors(&q);
        if (r == 0) {
            q.spt = 18, q.heads = 2, q.cylinders = 80, q.buffer = (unsigned)(one + 512);
            r = glos_fs_sectors(&q);
            bad += r != 0 || memcmp(one, one + 512, 512) != 0 || q.total_lo != 2880;
        }
        check("fs-format", bad == 0, "bad=%u floppy=%d total=%u", bad, r, q.total_lo);
    }
    c = 0;
    memset(&q, 0, sizeof q);
    q.disk = 0x81;
    r = glos_fs_sectors(&q);                            /* (count 0: only its size) */
    n = q.total_lo;
    for (i = 0; i < sizeof sec; i++)
        sec[i] = (unsigned char)(i * 13 + 7);
    q.write = 1;
    q.lba_lo = 100;
    q.count = 4;
    q.buffer = (unsigned)sec;
    if (r != 0) {                                       /* no second disk (a bench PC): only that GLOS's own is */
        q.disk = 0x80;                                  /* never written */
        x = (unsigned)glos_fs_sectors(&q);
        check("fs-sectors-write", x == GLOS_E_REFUSED, "r=%d own=%u (no second disk)", r, x);
        return;
    }
    ok = r == 0 && n > 1000 && glos_fs_sectors(&q) == 0;
    q.write = 0;
    q.buffer = (unsigned)back;
    ok = ok && glos_fs_sectors(&q) == 0 && !memcmp(sec, back, sizeof sec);
    for (i = 0; i < sizeof run; i++)                    /* a run of 32 written, read back as two of 16 */
        run[i] = (unsigned char)(i * 7 + (i >> 9) * 31 + 3);
    q.write = 1;
    q.lba_lo = 200;
    q.count = 32;
    q.buffer = (unsigned)run;
    ok = ok && glos_fs_sectors(&q) == 0;
    q.write = 0;
    q.count = 16;
    q.buffer = (unsigned)one;
    ok = ok && glos_fs_sectors(&q) == 0;
    q.lba_lo = 216;
    q.buffer = (unsigned)(one + 16 * 512);
    ok = ok && glos_fs_sectors(&q) == 0 && !memcmp(run, one, sizeof run);
    q.lba_lo = n;                                       /* past its end */
    q.count = 1;
    x = (unsigned)glos_fs_sectors(&q);
    check("fs-sectors-write", ok && x == GLOS_E_REFUSED, "r=%d total=%u past=%u", r, n, x);
}

/* APITEST present (2.28; docs/v1/glwin-api.md §4, tests/loopa/jobs.py api_present_case): a window presented as
   DOS-GL's DGL_GLWIN=present path does, but with no drawing of its own: what BEGIN and END answer and refuse. On
   a desktop where GLOS_MACHINE_GPUWIN holds (a Matrox card's, at 16 or 32 bits). The look's border and title bar
   (kernel/wm/wm.c) place the second window's frame. While a present is open nothing is written to COM1 (the
   limit is 100 ms): the answers are kept, and said after END. */
#define PB 1                                    /* (the look's border and title bar) */
#define PT 18

static unsigned rects_area(const struct glos_rect_xywh *r, unsigned n)
{
    unsigned a = 0, i;
    for (i = 0; i < n; i++)
        a += (unsigned)(r[i].w * r[i].h);
    return a;
}

static int rects_miss(const struct glos_rect_xywh *r, unsigned n, int x, int y, int w, int h)   /* none in it, in order */
{
    unsigned i;
    for (i = 0; i < n; i++) {
        if (r[i].x < x + w && x < r[i].x + r[i].w && r[i].y < y + h && y < r[i].y + r[i].h)
            return 0;
        if (i && (r[i].y < r[i - 1].y || (r[i].y == r[i - 1].y && r[i].x <= r[i - 1].x)))
            return 0;
    }
    return 1;
}

/* BEGIN with the engine the app's. BEGIN never waits: with the desktop busy (its turn, which may want the engine
   the app holds) it is refused; then a moment's sleep (a GLOS call: the engine may change hands there), the lock
   again, and BEGIN again. */
static int begin_locked(glos_handle w, unsigned gen, struct glos_rect_xywh *rc, unsigned room, struct glos_present_begin *b)
{
    int r = -1, k;
    for (k = 0; k < 25; k++) {
        if (glos_gpu_lock() != 0)
            return -1;
        if ((r = glos_present_begin(w, gen, rc, room, b)) != GLOS_E_REFUSED)
            break;
        glos_sleep(20);
    }
    return r;
}

/* APITEST presentspin SECONDS (2026-12-19, athlon64's W2 stalls): presents back to back as fast as it can, BEGIN then
   END (or END outside one when BEGIN is refused), for SECONDS, while the harness asks GLOS things that need the
   desktop's lock and the screen (glos desk, glos shot): each must still be answered. Prints its presents and
   refusals; exit 0. */
static int presentspin_mode(unsigned seconds)
{
    static struct glos_rect_xywh rc[64];
    unsigned char ev[GLOS_EV_MAX];
    struct glos_present_begin b;
    struct glos_gpu g;
    glos_handle w;
    unsigned off = 0, bytes = 0, pitch, t0, n_ok = 0, n_refused = 0, n_other = 0;
    int r;
    if (glos_init("Present spin", "apitest", "Tests") != 0)
        return 98;
    w = glos_window("APITEST S", 60, 60, 160, 100, GLOS_WK_NORMAL, GLOS_WF_FIXED, 0);
    if (!w || glos_show(w, GLOS_WS_NORMAL) != 0)
        return 97;
    await(GLOS_EV_FOCUS, w, ev, 2000);
    glos_sleep(500);
    if (glos_gpu_present(&g) != 0 || !g.gpuwin)
        return 96;
    pitch = (160u * (g.surf_format.bpp / 8) + 63) & ~63u;
    if (glos_vram(pitch * 100, 0, 4096, &off, &bytes) != 0 || glos_gpu_lock() != 0)
        return 95;
    printf("SPIN start\n");
    fflush(stdout);
    for (t0 = glos_ticks(); glos_ticks() - t0 < seconds * 1000u;) {
        memset(&b, 0, sizeof b);
        if (glos_gpu_lock() != 0)
            return 94;
        r = glos_present_begin(w, 0, rc, 64, &b);
        if (r == 0 && b.n_rects) {
            glos_present_end(w, b.gen, off, pitch, 0, 0, 0, 0);
            n_ok++;
        } else {
            glos_present_end(w, r == 0 ? b.gen : 0, off, pitch, 0, 0, 0, 0);    /* (outside a present) */
            if (r == GLOS_E_REFUSED)
                n_refused++;
            else
                n_other++;
        }
    }
    printf("SPIN presents=%u refused=%u other=%u\n", n_ok, n_refused, n_other);
    fflush(stdout);
    return 0;
}

static int present_mode(void)
{
    static struct glos_rect_xywh rc[64];
    unsigned char ev[GLOS_EV_MAX];
    struct glos_present_begin b, b2;
    struct glos_win_info list[4];
    struct glos_version v;
    struct glos_gpu g;
    glos_handle w, w2;
    unsigned off[2] = { 0, 0 }, bytes = 0, pitch, gen, count = 0, i, need, lost;
    volatile struct glos_gpu_share *sh;
    int r, r2, r3, r4, r5, s, t, t2, cx, cy, n, fx = 0, fy = 0, fw = 0, fh = 0;
    char line[64];

    memset(&v, 0, sizeof v);                    /* (before INIT, as DOS-GL asks: the program's session still has
                                                   the screen, and GPUWIN is the desktop's all the same) */
    v.size = sizeof v;
    r = glos_version(&v);
    check("present-preinit", r == 0 && (v.machine & GLOS_MACHINE_GPUWIN), "r=%d machine=%x", r, v.machine);
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 98;
    memset(&v, 0, sizeof v);
    v.size = sizeof v;
    r = glos_version(&v);
    check("present-version", r == 0 && GLOS_HAS(&v, GLOS_DRAW_PRESENT_BEGIN) && GLOS_HAS(&v, GLOS_DRAW_PRESENT_END)
          && (v.machine & GLOS_MACHINE_GPUWIN) && (v.machine & GLOS_MACHINE_GPU), "r=%d machine=%x", r, v.machine);
    w = glos_window("APITEST P", 60, 60, 160, 100, GLOS_WK_NORMAL, GLOS_WF_FIXED, 0);
    r = w ? glos_show(w, GLOS_WS_NORMAL) : -1;
    await(GLOS_EV_FOCUS, w, ev, 2000);
    glos_sleep(500);                            /* (the desktop has drawn it) */
    cx = prop(w, GLOS_PROP_WIN_X), cy = prop(w, GLOS_PROP_WIN_Y);
    check("present-window", w && r == 0 && cx > 0 && cy > 0, "w=%x r=%d at=%d,%d", w, r, cx, cy);
    r = glos_gpu(&g);                           /* (the engine only: no claim on the present path) */
    check("present-noclaim", r == 0 && g.gpuwin == 0 && g.vendor == 0x102B && g.engine == 0, "r=%d gpuwin=%u engine=%u",
          r, g.gpuwin, g.engine);
    r = glos_gpu_present(&g);
    check("present-gpu", r == 0 && g.gpuwin == 1 && g.vendor == 0x102B && g.regs_bytes == 16384 && !g.regs2 && !g.regs2_bytes
          && g.surf_w >= 640 && g.surf_h >= 480 && (g.surf_format.bpp == 16 || g.surf_format.bpp == 32)
          && g.surf_pitch >= (unsigned)g.surf_w * (g.surf_format.bpp / 8) && g.surf_offset < g.vram && g.bpp == g.surf_format.bpp,
          "r=%d gpuwin=%u vendor=%x regs=%u surf=%x+%u %dx%dx%u", r, g.gpuwin, g.vendor, g.regs_bytes, g.surf_offset,
          g.surf_pitch, g.surf_w, g.surf_h, g.surf_format.bpp);
    check("present-engine", g.engine == GLOS_GPU_ENGINE_OWNED, "engine=%u", g.engine);   /* (2.30, W1b) */
    pitch = (160u * (g.surf_format.bpp / 8) + 63) & ~63u;
    r2 = glos_vram(pitch * 100, 0, 4096, &off[0], &bytes);
    r3 = glos_vram(pitch * 100, 0, 4096, &off[1], &bytes);
    r = glos_gpu_lock();
    check("present-lock", r == 0 && r2 == 0 && r3 == 0 && off[0] != off[1], "r=%d,%d,%d off=%x,%x", r, r2, r3, off[0], off[1]);
    {                                           /* (2.44) DRAW_VRAM op 2, a screen block (a Matrox's: any block);
                                                   op 3 refused */
        unsigned so = 0, sb = 0;
        struct glos_vram q3 = { sizeof q3, 3, 4096, 0, 4096, 0, 0 };
        int s1 = glos_vram_screen(8192, 0, 4096, &so, &sb), s2 = s1 == 0 ? glos_vram_free(so) : -1;
        int s3 = glos_call(GLOS_DRAW_VRAM, &q3);
        check("vram-screen", s1 == 0 && sb >= 8192 && s2 == 0 && s3 == GLOS_E_ARGUMENT, "r=%d,%d,%d bytes=%u", s1, s2,
              s3, sb);
    }

    /* BEGIN for a window nothing covers: its content, one rectangle; the first: AGAIN. Inside it every GLOS call
       but END is refused; END with another generation, or a block not the app's, is refused too, and the present
       stays open; then END. */
    memset(&b, 0, sizeof b);
    r = begin_locked(w, 0, rc, 64, &b);
    r2 = glos_get(w, GLOS_PROP_WIN_STATE, &n);
    t = glos_call(GLOS_CORE_TICKS, 0);
    r3 = glos_present_end(w, b.gen + 1, off[0], pitch, 0, 0, 0, 0);
    r4 = glos_present_end(w, b.gen, off[0] + 4, pitch, 0, 0, 0, 0);
    r5 = glos_present_end(w, b.gen, g.surf_offset, pitch, 0, 0, 0, 0);
    t2 = glos_present_end(w, 0, off[0], pitch, 0, 0, 0, 0);     /* (0: only outside a present) */
    s = glos_get(w, GLOS_PROP_WIN_STATE, &n);   /* (still open) */
    i = (unsigned)glos_present_end(w, b.gen, off[0], pitch, 0, 0, 0, 0);
    check("present-begin", r == 0 && b.gen != 0 && (b.flags & GLOS_PRESENT_AGAIN)
          && !(b.flags & (GLOS_PRESENT_OBSCURED | GLOS_PRESENT_SAME)) && b.origin_x == cx && b.origin_y == cy && b.n_rects == 1
          && rc[0].x == cx && rc[0].y == cy && rc[0].w == 160 && rc[0].h == 100 && b.surf_offset == g.surf_offset
          && b.surf_pitch == g.surf_pitch && b.surf_w == g.surf_w && b.surf_format.bpp == g.surf_format.bpp,
          "r=%d gen=%u flags=%u origin=%d,%d n=%u rect=%d,%d %dx%d", r, b.gen, b.flags, b.origin_x, b.origin_y, b.n_rects,
          rc[0].x, rc[0].y, rc[0].w, rc[0].h);
    check("present-refused", r2 == GLOS_E_REFUSED && t == GLOS_E_REFUSED && s == GLOS_E_REFUSED, "r=%d,%d,%d", r2, t, s);
    check("present-end-bad", r3 == GLOS_E_ARGUMENT && r4 == GLOS_E_ARGUMENT && r5 == GLOS_E_ARGUMENT && t2 == GLOS_E_ARGUMENT,
          "r=%d,%d,%d,%d", r3, r4, r5, t2);
    check("present-end", i == 0 && glos_get(w, GLOS_PROP_WIN_STATE, &n) == 0, "r=%d", (int)i);

    /* again with the generation it gave: SAME, the rectangles not written again; END with a damage rectangle */
    gen = b.gen;
    memset(rc, 0x55, sizeof rc);
    memset(&b2, 0, sizeof b2);
    r = begin_locked(w, gen, rc, 64, &b2);
    r2 = glos_present_end(w, b2.gen, off[1], pitch, 10, 10, 20, 20);
    check("present-same", r == 0 && r2 == 0 && b2.gen == gen && (b2.flags & GLOS_PRESENT_SAME) && b2.n_rects == 1
          && rc[0].x == 0x55555555, "r=%d,%d gen=%u flags=%u n=%u", r, r2, b2.gen, b2.flags, b2.n_rects);
    /* the engine not the app's: refused; END outside a present names the front all the same (gen 0 after a BEGIN
       that failed outright, or BEGIN's answer; another refused) */
    glos_gpu_unlock();
    r = glos_present_begin(w, gen, rc, 64, &b2);
    r3 = glos_present_end(w, 0, off[0], pitch, 0, 0, 0, 0);
    r4 = glos_present_end(w, gen + 7, off[0], pitch, 0, 0, 0, 0);
    r5 = glos_present_end(w, gen, off[1], pitch, 0, 0, 0, 0);
    r2 = glos_gpu_lock();
    check("present-unlocked", r == GLOS_E_REFUSED && r3 == 0 && r4 == GLOS_E_ARGUMENT && r5 == 0 && r2 == 0,
          "r=%d,%d,%d,%d,%d", r, r3, r4, r5, r2);

    /* a window over its bottom right: a new generation, the rectangles round the other's frame, top to bottom */
    w2 = glos_window("APITEST Q", cx + 100, cy + 50, 120, 80, GLOS_WK_NORMAL, GLOS_WF_FIXED, 0);
    r = w2 ? glos_show(w2, GLOS_WS_NORMAL) : -1;
    await(GLOS_EV_FOCUS, w2, ev, 2000);
    glos_sleep(500);
    glos_windows(0, list, 4, &count);
    for (i = 0; i < count && i < 4; i++)
        if (!strcmp(list[i].title, "APITEST Q"))
            fx = list[i].x, fy = list[i].y, fw = list[i].w + 2 * PB, fh = list[i].h + 3 * PB + PT;
    need = 160 * 100;                           /* (what of the content the other's frame leaves) */
    {
        int x0 = fx > cx ? fx : cx, y0 = fy > cy ? fy : cy;
        int x1 = fx + fw < cx + 160 ? fx + fw : cx + 160, y1 = fy + fh < cy + 100 ? fy + fh : cy + 100;
        if (x1 > x0 && y1 > y0)
            need -= (unsigned)((x1 - x0) * (y1 - y0));
    }
    /* first too little room: GLOS_E_ROOM, the new generation and how many there are, nothing open; then again with
       room and the generation GLOS_E_ROOM gave, as DOS-GL retries: the rectangles written, not SAME (the app never
       had them for it) */
    memset(rc, 0, sizeof rc);
    r2 = begin_locked(w, gen, rc, 1, &b);
    n = glos_get(w, GLOS_PROP_WIN_STATE, &s);
    memset(rc, 0, sizeof rc);
    r3 = begin_locked(w, b.gen, rc, 64, &b2);
    r4 = glos_present_end(w, b2.gen, off[0], pitch, 0, 0, 0, 0);
    check("present-room", w2 && r == 0 && r2 == GLOS_E_ROOM && b.n_rects == 2 && b.gen != gen && n == 0,
          "r=%d,%d n=%u gen=%u->%u get=%d", r, r2, b.n_rects, gen, b.gen, n);
    check("present-covered", r3 == 0 && r4 == 0 && b2.gen == b.gen && !(b2.flags & GLOS_PRESENT_SAME)
          && b2.n_rects == 2 && need < 160 * 100 && rects_area(rc, b2.n_rects) == need && rects_miss(rc, b2.n_rects, fx, fy, fw, fh),
          "r=%d,%d gen=%u flags=%u n=%u area=%u need=%u frame=%d,%d %dx%d", r3, r4, b2.gen, b2.flags, b2.n_rects,
          rects_area(rc, b2.n_rects), need, fx, fy, fw, fh);
    gen = b2.gen;
    /* minimised: OBSCURED, a new generation, nothing open; END names its front all the same */
    r = glos_show(w, GLOS_WS_MIN);
    glos_sleep(300);
    r2 = begin_locked(w, gen, rc, 64, &b2);
    r3 = glos_get(w, GLOS_PROP_WIN_STATE, &n);
    r4 = glos_present_end(w, b2.gen, off[1], pitch, 0, 0, 0, 0);
    check("present-obscured", r == 0 && r2 == 0 && (b2.flags & GLOS_PRESENT_OBSCURED) && b2.n_rects == 0 && b2.gen != gen
          && r3 == 0 && r4 == 0, "r=%d,%d,%d,%d flags=%u n=%u", r, r2, r3, r4, b2.flags, b2.n_rects);

    /* the card let go for good (GLOS_GPU_RELEASE): its blocks gone with it; DRAW_GPU again starts afresh (a new share
       page, `lost` moved, blocks to allocate again), the card for windowed GL the app's again */
    glos_close(w2);
    glos_close(w);
    sh = (volatile struct glos_gpu_share *)glos_ptr(g.share);
    lost = sh ? sh->lost : 0;
    r = glos_vram_free(off[1]);
    r2 = glos_gpu_release();
    r3 = glos_vram_free(off[0]);
    memset(&g, 0, sizeof g);
    r4 = glos_gpu_present(&g);                  /* (a fresh open: a new share page, `lost` moved, no blocks) */
    sh = (volatile struct glos_gpu_share *)glos_ptr(g.share);
    r5 = glos_vram(pitch * 100, 0, 4096, &off[0], &bytes);
    t = glos_gpu_lock();
    check("present-release", r == 0 && r2 == 0 && r3 == GLOS_E_ARGUMENT && r4 == 0 && g.gpuwin == 1 && g.vendor == 0x102B
          && g.surf_w > 0 && sh && sh->lost != lost && r5 == 0 && t == 0 && glos_gpu_unlock() == 0
          && glos_vram_free(off[0]) == 0 && glos_gpu_release() == 0, "r=%d,%d,%d,%d,%d,%d gpuwin=%u lost=%u->%u", r, r2,
          r3, r4, r5, t, g.gpuwin, lost, sh ? sh->lost : 0);
    snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
    com1(line);
    return fails > 99 ? 99 : fails;
}

/* APITEST lfn: long file names where DOS has them (a driver loaded before GLOS: DOSLFN; tests/loopa/jobs.py
   api_lfn_case). The C library makes the files by their long names; LIST and INFO give both names. */
static int lfn_mode(void)
{
    static unsigned char buf[8192];
    static struct glos_fs_drive dr[1];
    unsigned char ev[GLOS_EV_MAX];
    struct glos_fs_entry *e;
    glos_handle l = 0, w;
    unsigned count = 0, n = 0;
    FILE *f;
    int r, ok;
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 1;
    mkdir("C:\\OUT\\Long folder name", 0777);
    f = fopen("C:\\OUT\\Long folder name\\A long file name.text", "w");
    if (f) {
        fputs("long", f);
        fclose(f);
    }
    f = fopen("C:\\OUT\\Long folder name\\SHORT.TXT", "w");
    if (f)
        fclose(f);
    r = glos_fs_drives('C', dr, 1, &n);
    check("lfn-drive", r == 0 && n == 1 && (dr[0].flags & GLOS_DRIVE_LONG), "r=%d flags=%x", r, dr[0].flags);
    r = glos_fs_list(&l, "C:\\OUT\\Long folder name", buf, sizeof buf, &count, 0);
    e = entry_named(buf, count, "A long file name.text");
    ok = r == 0 && l == 0 && count == 2 && e && e->bytes_lo == 4 && !strncmp(e->short_name, "ALONGF~1.TEX", 12);
    e = entry_named(buf, count, "SHORT.TXT");
    check("lfn-list", ok && e, "r=%d count=%u short=%s", r, count, entry_named(buf, count, "A long file name.text")
          ? entry_named(buf, count, "A long file name.text")->short_name : "?");
    r = glos_fs_list(&l, "C:\\OUT\\Long folder name", buf, sizeof buf, &count, GLOS_FS_SHORT);
    check("lfn-short", r == 0 && count == 2 && entry_named(buf, count, "ALONGF~1.TEX") && !entry_named(buf, count, "A long file name.text"),
          "r=%d count=%u", r, count);
    r = glos_fs_info("C:\\OUT\\Long folder name\\A long file name.text\0C:\\OUT\\Long folder name\0", 2, buf, sizeof buf, 0);
    e = (struct glos_fs_entry *)buf;
    ok = r == 0 && !strcmp(e->name, "A long file name.text") && e->bytes_lo == 4;
    e = GLOS_FS_NEXT(e);
    check("lfn-info", ok && (e->attr & GLOS_FA_FOLDER) && !strcmp(e->name, "Long folder name"), "r=%d name=%s", r, e->name);
    while (glos_event(ev, sizeof ev, 0, 0) > 0)
        ;
    w = glos_fs_watch("C:\\OUT\\Long folder name");
    f = fopen("C:\\OUT\\Long folder name\\Another long name.text", "w");
    if (f)
        fclose(f);
    n = (unsigned)await(GLOS_EV_FS, w, ev, 3000);
    check("lfn-watch", w && n == sizeof(struct glos_ev), "w=%x ev=%u", w, n);
    glos_close(w);
    remove("C:\\OUT\\Long folder name\\Another long name.text");
    remove("C:\\OUT\\Long folder name\\A long file name.text");
    remove("C:\\OUT\\Long folder name\\SHORT.TXT");
    rmdir("C:\\OUT\\Long folder name");
    {
        char line[64];
        snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
        com1(line);
    }
    return fails > 99 ? 99 : fails;
}

/* APITEST dnd NAME X: drag and drop between two of these, under the agent (tests/loopa/jobs.py api_dnd_case moves
   the mouse). A window at X,60 that takes text (copy or move) and whose left half answers copy, its right half
   move; a press in it starts a drag of the text "from NAME" with a picture. What it is told goes to stdout:
   DND enter/over/leave/drop/done ...; p puts "clip NAME" on the clipboard, g says what the clipboard's text is,
   q ends it (42). */
static int dnd_mode(const char *name, int x)
{
    static unsigned picture[16 * 12];
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev *e = (struct glos_ev *)ev;
    unsigned text[1] = { GLOS_CLIP_TEXT }, i, overs = 0;
    char title[24], buf[64];
    glos_handle w, t;
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 1;
    snprintf(title, sizeof title, "APITEST %s", name);
    w = glos_window(title, x, 60, 160, 100, GLOS_WK_NORMAL, 0, 0);
    if (!w || glos_show(w, GLOS_WS_NORMAL) != 0)
        return 2;
    fill(w, 0x2A);
    for (i = 0; i < sizeof picture / sizeof picture[0]; i++)
        picture[i] = (i % 16 + i / 16) % 3 ? 0xFF3366CCu : 0;
    printf("DND %s target r=%d\n", name, glos_dnd_target(w, GLOS_DND_COPY | GLOS_DND_MOVE, text, 1));
    fflush(stdout);
    for (;;) {
        int n = glos_event(ev, sizeof ev, GLOS_FOREVER, 0);
        if (n <= 0)
            continue;
        if (e->kind == GLOS_EV_MOUSE) {
            struct glos_ev_mouse *m = (struct glos_ev_mouse *)ev;
            if (m->button == 1 && m->down) {    /* a press: what it has is dragged from here */
                snprintf(buf, sizeof buf, "from %s", name);
                t = glos_clip_open(1);
                glos_clip_add(t, GLOS_CLIP_TEXT, buf, strlen(buf));
                printf("DND %s drag r=%d\n", name, glos_dnd(w, t, GLOS_DND_COPY | GLOS_DND_MOVE, picture, 16, 12));
            } else if (m->button) {
                printf("DND %s button-up\n", name);        /* (never during its own drag) */
            }
        } else if (e->kind == GLOS_EV_DND_ENTER || e->kind == GLOS_EV_DND_OVER) {
            struct glos_ev_dnd *d = (struct glos_ev_dnd *)ev;
            int r = glos_dnd_answer(w, d->x < 80 ? GLOS_DND_COPY : GLOS_DND_MOVE);
            if (e->kind == GLOS_EV_DND_ENTER)
                printf("DND %s enter at=%d,%d allowed=%u formats=%u:%u answer=%d\n", name, d->x, d->y, d->effects, d->count,
                       d->format[0], r);
            else
                overs++;
        } else if (e->kind == GLOS_EV_DND_LEAVE) {
            printf("DND %s leave overs=%u\n", name, overs > 0);
            overs = 0;
        } else if (e->kind == GLOS_EV_DND_DROP) {
            struct glos_ev_dnd *d = (struct glos_ev_dnd *)ev;
            int got;
            memset(buf, 0, sizeof buf);
            got = glos_clip_read(d->data, GLOS_CLIP_TEXT, buf, sizeof buf - 1, 0, 0);
            printf("DND %s drop at=%d,%d effect=%u overs=%u text=%s got=%d close=%d\n", name, d->x, d->y, d->effects, overs > 0,
                   buf, got, glos_close(d->data));
            overs = 0;
        } else if (e->kind == GLOS_EV_DND_DONE) {
            printf("DND %s done effect=%u\n", name, ((struct glos_ev_dnd *)ev)->effects);
        } else if (e->kind == GLOS_EV_CLIP) {
            printf("DND %s clip-changed\n", name);
        } else if (e->kind == GLOS_EV_KEY && !((struct glos_ev_key *)ev)->down) {
            unsigned key = ((struct glos_ev_key *)ev)->key, len = 0;
            if (key == 0x19) {                  /* p */
                snprintf(buf, sizeof buf, "clip %s", name);
                printf("DND %s put r=%d\n", name, glos_clip_put(GLOS_CLIP_TEXT, buf, strlen(buf)));
            } else if (key == 0x22) {           /* g */
                int r;
                memset(buf, 0, sizeof buf);
                r = glos_clip_get(GLOS_CLIP_TEXT, buf, sizeof buf - 1, &len);
                printf("DND %s got r=%d text=%s\n", name, r, buf);
            } else if (key == 0x10) {           /* q */
                printf("DND %s end\n", name);
                fflush(stdout);
                return 42;
            }
        }
        fflush(stdout);
    }
}

/* APITEST set: the settings' changes and their events, the theme's change, and the saver, under the agent
   (tests/loopa/jobs.py api_set_case drives it with glos config, glos idle and keys). It writes what it is told
   on stdout: EV setting SECTION KEY (it watches desktop and region), EV theme NAME, EV region ..., EV saver N,
   EV key ...; s runs the set and unset cases (SET ok=N); a takes or closes an AWAKE handle; q ends it (41). */
static int setting_cases(void)
{
    char buf[256], why[120];
    unsigned when = 99;
    int set = -1, ok = 1, r;
    r = glos_setting_set("input", "double_click", "400", &when, why, sizeof why);
    ok &= r == 0 && when == GLOS_SET_APP;
    ok &= glos_setting_get("input", "double_click", buf, sizeof buf, &set) == 0 && !strcmp(buf, "400") && set == 1;
    ok &= glos_setting_keys("input", buf, sizeof buf) == 0 && strstr(buf, "double_click = 400") != 0;
    ok &= glos_setting_sections(buf, sizeof buf) == 0 && strstr(buf, "input") != 0;
    ok &= glos_setting_set("input", "double_click", 0, &when, 0, 0) == 0;
    ok &= glos_setting_get("input", "double_click", buf, sizeof buf, &set) == 0 && !strcmp(buf, "500") && set == 0;
    r = glos_setting_set("input", "double_click", "5", 0, why, sizeof why);
    ok &= r == GLOS_E_SETTING && why[0];
    printf("SET refused r=%d why=%s\n", r, why);
    ok &= glos_setting_set("input", "nothing", "1", 0, why, sizeof why) == GLOS_E_SETTING;
    ok &= glos_setting_set("program APITEST.EXE", "title", "Api Test", &when, 0, 0) == 0 && when == GLOS_SET_NOW;
    ok &= glos_setting_get("program apitest.exe", "title", buf, sizeof buf, &set) == 0 && !strcmp(buf, "Api Test") && set == 1;
    ok &= glos_setting_set("program APITEST.EXE", "title", 0, 0, 0, 0) == 0;
    return ok;
}

static int setting_mode(void)
{
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev *e = (struct glos_ev *)ev;
    struct glos_theme th;
    struct glos_region rg;
    glos_handle w, awake = 0;
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 1;
    w = glos_window("APITEST S", 40, 40, 200, 120, GLOS_WK_NORMAL, 0, 0);
    if (!w || glos_show(w, GLOS_WS_NORMAL) != 0)
        return 2;
    fill(w, 0x2A);
    printf("SET watch r=%d\n", glos_setting_watch("desktop", 1) | glos_setting_watch("region", 1));
    fflush(stdout);
    for (;;) {
        int n = glos_event(ev, sizeof ev, GLOS_FOREVER, 0);
        if (n <= 0)
            continue;
        if (e->kind == GLOS_EV_KEY) {
            struct glos_ev_key *k = (struct glos_ev_key *)ev;
            printf("EV key %03X down=%u\n", k->key, k->down);
            if (k->key == 0x1F && !k->down)     /* s let go */
                printf("SET ok=%d\n", setting_cases());
            if (k->key == 0x1E && !k->down) {   /* a let go: an AWAKE handle taken, or closed */
                if (awake) {
                    printf("EV awake 0 r=%d\n", glos_close(awake));
                    awake = 0;
                } else {
                    awake = glos_awake();
                    printf("EV awake 1 r=%d\n", awake != 0);
                }
            }
            if (k->key == 0x10 && !k->down) {   /* q let go */
                printf("SET-OK end\n");
                fflush(stdout);
                return 41;
            }
        } else if (e->kind == GLOS_EV_SETTING) {
            struct glos_ev_setting *s = (struct glos_ev_setting *)ev;
            printf("EV setting %s %s\n", s->section, s->key);
            if (!strcmp(s->section, "region") && glos_region(&rg) == 0)
                printf("EV region date=%u%c clock12=%u decimal=%c thousands=%u first=%u cp=%u\n", rg.date, rg.date_sep,
                       rg.clock12, rg.decimal, rg.thousands, rg.first_day, rg.codepage);
        } else if (e->kind == GLOS_EV_THEME) {
            if (glos_theme(&th) == 0)
                printf("EV theme %s flags=%u face=%06x desk=%06x\n", th.name, th.flags, th.colour[GLOS_ROLE_FACE],
                       th.colour[GLOS_ROLE_DESK]);
        } else if (e->kind == GLOS_EV_SAVER) {
            printf("EV saver %u\n", ((struct glos_ev_saver *)ev)->on);
        }
        fflush(stdout);
    }
}

static int interactive(void)
{
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev *e = (struct glos_ev *)ev;
    glos_handle w;
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 1;
    struct glos_pads pads;
    int raw_mode = 0, captured = 0;
    w = glos_window("APITEST W", 40, 40, 200, 120, GLOS_WK_NORMAL, 0, 0);
    if (!w || glos_show(w, GLOS_WS_NORMAL) != 0)
        return 2;
    fill(w, 0x2A);
    glos_pads(&pads, 1);
    for (;;) {
        int n = glos_event(ev, sizeof ev, GLOS_FOREVER, 0);
        if (n <= 0)
            continue;
        if (e->kind == GLOS_EV_KEY) {
            struct glos_ev_key *k = (struct glos_ev_key *)ev;
            printf("EV key %03X ch=%u down=%u mods=%u\n", k->key, k->ch, k->down, k->mods);
            if (k->key == 0x13 && !k->down) {   /* r let go: raw keys, or no longer */
                raw_mode = !raw_mode;
                printf("EV raw %d r=%d\n", raw_mode, glos_input_mode(raw_mode ? GLOS_INPUT_RAW : 0));
            }
            if (k->key == 0x2E && !k->down) {   /* c let go: the mouse captured, or let go */
                captured = !captured;
                printf("EV capture %d r=%d\n", captured, glos_capture(w, captured));
            }
            if (k->key == 0x23 && !k->down) {   /* h let go: 14 seconds without taking an event ("not answering":
                                                   said after 5, so there for 9: 3 were too few for a busy host to see) */
                unsigned t0 = glos_ticks();
                while (glos_ticks() - t0 < 14000)
                    ;
                printf("EV woke\n");
            }
        } else if (e->kind == GLOS_EV_MOUSE) {
            struct glos_ev_mouse *m = (struct glos_ev_mouse *)ev;
            if (m->button && m->down)
                printf("EV mouse %d,%d buttons=%u button=%u down=1 clicks=%u\n", m->x, m->y, m->buttons, m->button, m->clicks);
            else if (m->button)
                printf("EV mouse %d,%d buttons=%u button=%u down=0\n", m->x, m->y, m->buttons, m->button);
        } else if (e->kind == GLOS_EV_LEAVE) {
            printf("EV leave\n");
        } else if (e->kind == GLOS_EV_TEXT) {
            printf("EV text %u\n", ((struct glos_ev_text *)ev)->ch);
        } else if (e->kind == GLOS_EV_PAD) {
            struct glos_ev_pad *pe = (struct glos_ev_pad *)ev;
            printf("EV pad %u present=%u lx=%d buttons=%x changed=%x\n", pe->index, pe->pad.present, pe->pad.lx,
                   pe->pad.buttons, pe->changed);
        } else if (e->kind == GLOS_EV_WHEEL) {
            printf("EV wheel %d\n", ((struct glos_ev_wheel *)ev)->notches);
        } else if (e->kind == GLOS_EV_FOCUS) {
            printf("EV focus %u\n", ((struct glos_ev_focus *)ev)->got);
        } else if (e->kind == GLOS_EV_SIZE) {
            printf("EV size %dx%d\n", ((struct glos_ev_size *)ev)->w, ((struct glos_ev_size *)ev)->h);
            fill(w, 0x2A);
        } else if (e->kind == GLOS_EV_STATE) {
            printf("EV state %u\n", ((struct glos_ev_state *)ev)->state);
        } else if (e->kind == GLOS_EV_CLOSE) {
            printf("EV close\n");
            glos_close(w);
            printf("WIN-OK closed\n");
            fflush(stdout);
            return 40;
        }
        fflush(stdout);
    }
}

/* (2.33) SYS STAT's NETIFS: the interfaces there are, each sane (no card on the API suite's default PC: none).
   With want (the net mode's, after NET STATE gave nif): the card's own, as NET STATE has it, its frames' bytes
   counted (60 at least a frame: Ethernet's least, without its sum); and want's bytes more each way than *base's. */
static int netifs(struct glos_sys_netif *nf, unsigned *nn, const struct glos_net_if *want, const struct glos_sys_netif *base,
                  unsigned more)
{
    unsigned len = 0, k;
    int r = glos_sys_stat(GLOS_STAT_NETIFS, nf, 2 * sizeof nf[0], &len, nn), ok = r == 0 && *nn <= 2 && len == *nn * sizeof nf[0];
    for (k = 0; ok && k < *nn; k++)
        ok = nf[k].size == sizeof nf[0] && nf[k].name[0] && !nf[k].name[sizeof nf[k].name - 1]
             && nf[k].kind <= GLOS_NETIF_CABLE && nf[k].up <= 1 && nf[k].duplex <= 2
             && nf[k].link <= GLOS_LINK_UP && (!nf[k].speed || nf[k].link != GLOS_LINK_DOWN);   /* (2.38) */
    if (ok && want)
        ok = *nn >= 1 && nf[0].kind == GLOS_NETIF_CARD && !strcmp(nf[0].name, want->card) && nf[0].up == 1
             && nf[0].ip == want->address && nf[0].mask == want->mask && nf[0].gateway == want->gateway
             && nf[0].dns == want->dns[0] && !memcmp(nf[0].mac, want->mac, 6) && nf[0].rx_frames >= want->rx_frames
             && nf[0].rx_bytes >= nf[0].rx_frames * 60 && nf[0].tx_frames && nf[0].tx_bytes >= nf[0].tx_frames * 42
             && nf[0].io && nf[0].irq != 0xFF && nf[0].link != GLOS_LINK_DOWN
             && (!base || (nf[0].rx_bytes - base->rx_bytes >= more
                                                           && nf[0].tx_bytes - base->tx_bytes >= more));
    if (ok && *nn)                              /* (too little room: none, length both) */
        ok = glos_sys_stat(GLOS_STAT_NETIFS, nf + 1, 5, &len, &k) == GLOS_E_ROOM && k == 0 && len == *nn * sizeof nf[0];
    return ok;
}

/* (2.33) SYS STAT's SERVICE_LIST: those there are (none on the API suite's GLOS.CFG), each sane; then this program
   as one ([services] run, a copy in its svc mode): running as an app, its job's number, its command; gone, its
   app too, once the setting is unset. */
static void services_case(void)
{
    static struct glos_sys_service sv[8];
    static struct glos_program pg[32];
    unsigned ns0 = 99, ns = 0, np = 0, len = 0, k, w = 99, app = 0, t0;
    int r = glos_sys_stat(GLOS_STAT_SERVICE_LIST, sv, sizeof sv, &len, &ns0), set, ok = r == 0 && len == ns0 * sizeof sv[0];
    for (k = 0; ok && k < ns0; k++)
        ok = sv[k].size == sizeof sv[0] && sv[k].name[0] && sv[k].state >= GLOS_SVC_WAITING && sv[k].state <= GLOS_SVC_REFUSED
             && !sv[k].command[sizeof sv[k].command - 1];
    set = glos_setting_set("services", "run", hp("%s\\APITEST.EXE svc"), 0, 0, 0);
    for (t0 = glos_ticks(); ok && set == 0 && !app && glos_ticks() - t0 < 30000; glos_sleep(250)) {
        glos_sys_stat(GLOS_STAT_SERVICE_LIST, sv, sizeof sv, &len, &ns);
        for (k = 0, w = 99; k < ns; k++)
            if (!strcmp(sv[k].name, "APITEST.EXE"))
                w = k;
        glos_programs(pg, sizeof pg, &np);      /* (its copy an app: then the service is surely running) */
        for (k = 0; w < ns && sv[w].state == GLOS_SVC_RUNNING && k < np; k++)
            if (pg[k].kind == GLOS_PROG_APP && pg[k].id != glos_app() && !strcmp(pg[k].name, "APITEST.EXE"))
                app = pg[k].id;
    }
    ok = ok && app && ns == ns0 + 1 && sv[w].seq && !sv[w].restarts && strstr(sv[w].command, "APITEST.EXE svc");
    glos_setting_set("services", "run", 0, 0, 0, 0);
    for (t0 = glos_ticks(); set == 0 && glos_ticks() - t0 < 20000; glos_sleep(250)) {
        glos_sys_stat(GLOS_STAT_SERVICE_LIST, sv, sizeof sv, &len, &ns);
        glos_programs(pg, sizeof pg, &np);
        for (k = 0; k < np && pg[k].id != app; k++)
            ;
        if (ns == ns0 && k == np)
            break;
    }
    check("sys-service-list", ok && set == 0 && ns == ns0 && k == np, "r=%d before=%u set=%d app=%u count=%u state=%u seq=%u",
          r, ns0, set, app, ns, w < 8 ? sv[w].state : 0, w < 8 ? sv[w].seq : 0);
}

/* (2.35, U7) SYS STAT's DRIVES: records walked by their size; C: a mounted hard disk of GLOS's DOS's with its sizes
   known; every record's letter (or 0 with a slot) and flags such as they can be; too little room: GLOS_E_ROOM with
   the count. OPEN_FILES: a file this program holds open listed with its path and access, gone after its close. FS
   DRIVE: C: is no removable drive (REFUSED), slot 99 none (ARGUMENT); the removable drives' watch ("*:") taken and
   closed. */
/* (2.36) SYS STAT's USB_LIST: every record well formed (size, kind, NULs ended), the controllers first, each device's
   parent one of the list's ids, a controller's id a PCI address and its hc and speed in range; a room for one
   record says GLOS_E_ROOM with the whole count. (Loop A's PCs have a UHCI and nothing plugged in, mostly: the case
   holds for any tree.) */
/* (2.37) APITEST usblist: USB_LIST's records, a line each on COM1 (HX-USB kind= id= parent= is= vendor:product
   maker="" name=""): tools/qemu/usbtest.py reads the stick's. */
static int usblist_mode(void)
{
    static struct glos_sys_usb u[24];
    char line[200];
    unsigned len = 0, n = 0, k;
    int r = glos_init("API test", "apitest", "Tests");
    if (r == 0)
        r = glos_sys_stat(GLOS_STAT_USB_LIST, u, sizeof u, &len, &n);
    for (k = 0; r == 0 && k < n; k++) {
        snprintf(line, sizeof line, "HX-USB kind=%u id=%s parent=%s is=%s id=%04x:%04x maker=\"%s\" name=\"%s\"\r\n",
                 u[k].kind, u[k].id, u[k].parent, u[k].is, u[k].vendor, u[k].product, u[k].maker, u[k].name);
        com1(line);
    }
    snprintf(line, sizeof line, "HX-USB done r=%d count=%u\r\n", r, n);
    com1(line);
    return r != 0;
}

/* (2.38) APITEST netifs: NETIFS' records, a line each on COM1 (HX-NETIF name= kind= up= link= speed= duplex=
   tx_errors= drops=): tools/qemu/usbtest.py wants QEMU's e1000 with its link up. */
static int netifs_mode(void)
{
    static struct glos_sys_netif nf[2];
    char line[160];
    unsigned len = 0, n = 0, k;
    int r = glos_init("API test", "apitest", "Tests");
    if (r == 0)
        r = glos_sys_stat(GLOS_STAT_NETIFS, nf, sizeof nf, &len, &n);
    for (k = 0; r == 0 && k < n; k++) {
        snprintf(line, sizeof line, "HX-NETIF name=%s kind=%u up=%u link=%u speed=%u duplex=%u tx_errors=%u drops=%u\r\n",
                 nf[k].name, nf[k].kind, nf[k].up, nf[k].link, nf[k].speed, nf[k].duplex, nf[k].tx_errors, nf[k].drops);
        com1(line);
    }
    snprintf(line, sizeof line, "HX-NETIF done r=%d count=%u\r\n", r, n);
    com1(line);
    return r != 0;
}

static void usblist_case(void)
{
    static struct glos_sys_usb u[24];
    unsigned len = 0, n = 0, k, j, bad = 0, ctl = 0, devs = 0, n2 = 0;
    int r, r2;
    r = glos_sys_stat(GLOS_STAT_USB_LIST, u, sizeof u, &len, &n);
    for (k = 0; r == 0 && k < n; k++) {
        const struct glos_sys_usb *e = &u[k];
        int found = 0;
        if (e->size != sizeof *e || e->id[sizeof e->id - 1] || e->parent[sizeof e->parent - 1]
            || e->is[sizeof e->is - 1] || e->drive[sizeof e->drive - 1] || e->maker[sizeof e->maker - 1]
            || e->name[sizeof e->name - 1] || e->hc < GLOS_USBHC_UHCI
            || e->hc > GLOS_USBHC_EHCI || e->speed < GLOS_USBSPEED_LOW || e->speed > GLOS_USBSPEED_HIGH)
            bad++;
        if (e->kind == GLOS_USBR_CONTROLLER) {
            ctl++;
            if (devs || e->parent[0] || strlen(e->id) != 7 || e->id[2] != ':' || e->id[5] != '.' || !e->vendor)
                bad++;
        } else if (e->kind == GLOS_USBR_DEVICE) {
            devs++;
            for (j = 0; j < n; j++)
                found |= j != k && !strcmp(u[j].id, e->parent);
            if (!found || !e->port)
                bad++;
        } else {
            bad++;
        }
    }
    r2 = glos_sys_stat(GLOS_STAT_USB_LIST, u, sizeof u[0], &len, &n2);
    check("sys-usb-list", r == 0 && len == n * sizeof u[0] && !bad && (n == 0 || (r2 == GLOS_E_ROOM) == (n > 1)),
          "r=%d count=%u controllers=%u devices=%u bad=%u small=%d/%u", r, n, ctl, devs, bad, r2, n2);
}

/* (2.38) SYS STAT's THREAD_LIST, STREAM_LIST and GPU: well formed; the idle thread there (id 0, the idle class), one
   thread running (the caller's own, as its call runs), every id once, no stack deeper than itself; a stream's peak at
   most 255; GPU one record, its holder nobody, the kernel or an app. */
static void statk2_case(void)
{
    static struct glos_sys_thread t[128];
    static struct glos_sys_stream s[16];
    struct glos_sys_gpu g;
    unsigned len = 0, n = 0, k, j, bad = 0, idle = 0, running = 0, sn = 0, gn = 0, waiting = 0, worded = 0;
    char some[240] = "", info[260];
    int r, rs, rg;
    r = glos_sys_stat(GLOS_STAT_THREAD_LIST, t, sizeof t, &len, &n);
    for (k = 0; r == 0 && k < n; k++) {
        if (t[k].size != sizeof t[k] || t[k].name[sizeof t[k].name - 1] || t[k].wait[sizeof t[k].wait - 1]
            || t[k].kind > GLOS_THR_MACHINE || t[k].klass > GLOS_THRC_IDLE || t[k].state > GLOS_THRS_WAITING
            || !t[k].stack_kb || t[k].stack_used_kb > t[k].stack_kb)
            bad++;
        idle += t[k].id == 0 && t[k].klass == GLOS_THRC_IDLE;
        running += t[k].state == GLOS_THRS_RUNNING;
        if (t[k].state == GLOS_THRS_WAITING || t[k].state == GLOS_THRS_SLEEPING) {     /* (2.38: why, in a word) */
            waiting++;
            if (t[k].wait[0]) {
                worded++;
                if (strlen(some) + strlen(t[k].name) + strlen(t[k].wait) + 3 < sizeof some)
                    snprintf(some + strlen(some), sizeof some - strlen(some), "%s%s:%s", some[0] ? "," : "",
                             t[k].name, t[k].wait);
            }
        }
        if ((t[k].state == GLOS_THRS_RUNNING || t[k].state == GLOS_THRS_READY) && t[k].wait[0])
            bad++;                              /* (only a thread that waits has a reason) */
        for (j = 0; j < k; j++)
            bad += t[j].id == t[k].id;
    }
    rs = glos_sys_stat(GLOS_STAT_STREAM_LIST, s, sizeof s, &len, &sn);
    for (k = 0; rs == 0 && k < sn; k++)
        if (s[k].size != sizeof s[k] || s[k].peak > 255 || !s[k].period_frames)
            bad++;
    memset(&g, 0, sizeof g);
    rg = glos_sys_stat(GLOS_STAT_GPU, &g, sizeof g, &len, &gn);
    check("sys-stat-k2", r == 0 && n >= 4 && idle == 1 && running == 1 && rs == 0 && rg == 0 && gn == 1
          && g.size == sizeof g && !bad && worded >= 3 && worded + 1 >= waiting,
          "threads=%u idle=%u running=%u waiting=%u worded=%u streams=%u gpu=%u/%x turns=%u bad=%u r=%d/%d/%d",
          n, idle, running, waiting, worded, sn, gn, g.holder, g.turns, bad, r, rs, rg);
    snprintf(info, sizeof info, "HX-THREAD-WAITS %s\r\n", some);       /* (the words, for the log) */
    com1(info);
}

/* (2.41) LOG_KINDS: each kind well formed, GLOS's own and lines in them; then LOG with prefixes: the busiest GLOS
   kind's lines alone, and "other"'s none of GLOS's. */
static void logkinds_case(void)
{
    static struct glos_sys_log_kind kd[48];
    static char text[8192];
    unsigned len = 0, n = 0, k, best = 0, bad = 0, glos = 0, lines = 0, wrong = 0, other_wrong = 0, next = 0;
    int r = glos_sys_stat(GLOS_STAT_LOG_KINDS, kd, sizeof kd, &len, &n), m, mo;
    const char *p;
    for (k = 0; r == 0 && k < n; k++) {
        if (kd[k].size != sizeof kd[k] || kd[k].prefix[sizeof kd[k].prefix - 1] || !kd[k].lines
            || kd[k].warnings > kd[k].lines)
            bad++;
        if (!strncmp(kd[k].prefix, "GLOS-", 5)) {
            glos++;
            if (!best || kd[k].lines > kd[best - 1].lines)
                best = k + 1;
        }
    }
    m = best ? glos_sys_log_with(0, text, sizeof text - 1, &next, 0, kd[best - 1].prefix) : -1;
    if (m > 0) {
        size_t pl = strlen(kd[best - 1].prefix);
        text[m] = 0;
        for (p = text; *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : p + strlen(p)) {
            lines++;
            wrong += strncmp(p, kd[best - 1].prefix, pl) || (p[pl] != ' ' && p[pl] != '=' && p[pl] != ':'
                                                              && p[pl] != '\n');
        }
    }
    mo = glos_sys_log_with(0, text, sizeof text - 1, &next, 0, "other");
    if (mo > 0) {
        text[mo] = 0;
        for (p = text; *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : p + strlen(p))
            other_wrong += !strncmp(p, "GLOS-", 5);
    }
    check("sys-log-kinds", r == 0 && n >= 3 && glos >= 2 && !bad && m > 0 && lines && !wrong && mo >= 0 && !other_wrong,
          "kinds=%u glos=%u bad=%u best=%s lines=%u wrong=%u other=%d/%u r=%d", n, glos, bad,
          best ? kd[best - 1].prefix : "-", lines, wrong, mo, other_wrong, r);
}

static void drives_case(void)
{
    static struct glos_sys_drive dr[40];
    static struct glos_sys_open op[96];
    unsigned len = 0, n = 0, k, c_ok = 0, bad = 0, seen = 0, n2 = 0, letters = 0, seen_after = 0;
    unsigned c_writes = 0, c_wkb = 0, c_reads = 0, c_errors = 0, wrote = 0;
    static char block[8192];
    struct glos_sys_memory m;
    int r, r2, f;
    glos_handle w;
    r = glos_sys_stat(GLOS_STAT_DRIVES, dr, sizeof dr, &len, &n);
    for (k = 0; r == 0 && k < n; k++) {
        const struct glos_sys_drive *d = &dr[k];
        if (d->size != sizeof *d || (d->letter && (d->letter < 'A' || d->letter > 'Z')) || (!d->letter && !d->slot)
            || d->kind < GLOS_DRIVE_FLOPPY || d->kind > GLOS_DRIVE_RAM || d->label[sizeof d->label - 1]
            || d->device[sizeof d->device - 1] || ((d->flags & GLOS_DRVS_EJECTABLE) && !(d->flags & GLOS_DRVS_REMOVABLE)))
            bad++;
        if (d->letter == 'C')
            c_writes = d->writes, c_wkb = d->write_kb, c_reads = d->reads, c_errors = d->errors;
        if (d->letter == 'C')
            c_ok = d->kind == GLOS_DRIVE_HARD && (d->flags & GLOS_DRVS_MOUNTED) && !(d->flags & GLOS_DRVS_REMOVABLE)
                   && d->total_kb && d->total_kb != 0xFFFFFFFFu && (d->bus == GLOS_BUS_IDE || d->bus == GLOS_BUS_BIOS);
    }
    r2 = glos_sys_stat(GLOS_STAT_DRIVES, dr, sizeof dr[0], &len, &n2);
    check("sys-drive-list", r == 0 && n >= 1 && len == n * sizeof dr[0] && c_ok && !bad && r2 == GLOS_E_ROOM && n2 == 1,
          "r=%d count=%u c=%u bad=%u small=%d/%u", r, n, c_ok, bad, r2, n2);
    f = open("C:\\OUT\\HELD.TXT", O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0666);
    r = glos_sys_stat(GLOS_STAT_OPEN_FILES, op, sizeof op, &len, &n);
    for (k = 0; r == 0 && k < n; k++)
        if (op[k].size == sizeof op[k] && op[k].drive == 'C' && strstr(op[k].path, "HELD.TXT")
            && (op[k].mode & GLOS_OPEN_WRITE) && op[k].holder[sizeof op[k].holder - 1] == 0)
            seen++;
    memset(block, 'd', sizeof block);
    if (f >= 0) {
        wrote = (unsigned)write(f, block, sizeof block);
        close(f);
    }
    r2 = glos_sys_stat(GLOS_STAT_OPEN_FILES, op, sizeof op, &len, &n2);
    for (k = 0; r2 == 0 && k < n2; k++)
        if (strstr(op[k].path, "HELD.TXT"))
            seen_after++;
    check("sys-open-files", f >= 0 && r == 0 && seen == 1 && r2 == 0 && seen_after == 0,
          "open=%d r=%d count=%u seen=%u after=%d/%u", f, r, n, seen, r2, seen_after);
    /* (2.38) C:'s counters: the 8 KB written (its data sectors go out by the close at the latest) */
    r = glos_sys_stat(GLOS_STAT_DRIVES, dr, sizeof dr, &len, &n);
    for (k = 0, seen = 0; r == 0 && k < n; k++)
        if (dr[k].letter == 'C')
            seen = 1, n2 = k;
    memset(&m, 0, sizeof m);
    r2 = glos_sys_stat(GLOS_STAT_MEMORY, &m, sizeof m, &len, &k);
    check("sys-drive-counts", r == 0 && seen && wrote == sizeof block && dr[n2].writes - c_writes >= 1
          && dr[n2].write_kb - c_wkb >= 8 && dr[n2].reads >= c_reads && dr[n2].reads && dr[n2].errors == c_errors
          && r2 == 0 && m.size == sizeof m, "writes=%u+%u kb=%u+%u reads=%u errors=%u cache_writes=%u wrote=%u r=%d/%d",
          c_writes, seen ? dr[n2].writes - c_writes : 0, c_wkb, seen ? dr[n2].write_kb - c_wkb : 0,
          seen ? dr[n2].reads : 0, seen ? dr[n2].errors : 0, m.cache_writes, wrote, r, r2);
    r = glos_fs_drive(GLOS_DRIVE_EJECT, 'C', 0, &letters);
    r2 = glos_fs_drive(GLOS_DRIVE_MOUNT, 0, 99, &letters);
    w = glos_fs_watch("*:");
    check("fs-drive", r == GLOS_E_REFUSED && r2 == GLOS_E_ARGUMENT && glos_fs_drive(7, 'C', 0, 0) == GLOS_E_ARGUMENT
          && w != 0 && glos_close(w) == 0, "eject-c=%d mount-99=%d watch=%x", r, r2, (unsigned)w);
}

/* (2.35, U7) APITEST drivewatch [seconds]: the removable drives' watch ("*:") taken, then a line on COM1 for each
   GLOS_EV_DRIVE until a WENT or the seconds (600) are up: tools/qemu/usbtest.py plugs, ejects and pulls a stick
   meanwhile and reads them back (HX-DRIVE what= letter= slot= lost= letters=). */
static int drivewatch_mode(unsigned seconds)
{
    static unsigned char ev[GLOS_EV_MAX];
    char line[120];
    glos_handle w;
    uclock_t until;
    int r = glos_init("API test", "apitest", "Tests"), n;
    if (r != 0 || !(w = glos_fs_watch("*:"))) {
        snprintf(line, sizeof line, "HX-DRIVEWATCH failed init=%d\r\n", r);
        com1(line);
        return 1;
    }
    snprintf(line, sizeof line, "HX-DRIVEWATCH ready watch=%x\r\n", (unsigned)w);
    com1(line);
    until = uclock() + (uclock_t)(seconds ? seconds : 600) * UCLOCKS_PER_SEC;
    while (uclock() < until) {
        const struct glos_ev_drive *d = (const struct glos_ev_drive *)ev;
        if ((n = glos_event(ev, sizeof ev, 500, 1u << GLOS_AREA_FS)) <= 0)
            continue;
        if (d->ev.kind != GLOS_EV_DRIVE)
            continue;
        snprintf(line, sizeof line, "HX-DRIVE what=%u letter=%c slot=%u lost=%u letters=%08x watch=%d\r\n", d->what,
                 d->letter ? (char)d->letter : '-', d->slot, d->lost, d->letters, d->ev.handle == w);
        com1(line);
        if (d->what == GLOS_DRV_WENT)
            break;
    }
    glos_close(w);
    com1("HX-DRIVEWATCH done\r\n");
    return 0;
}

/* (2.33) SYS STAT's DEVICE_LIST against the list's text (STAT DEVICES): a record for each of its devices, in its
   order, by its id; each id once; a PCI function's place in pci, the others none; the keyboard's controller
   GLOS's, at 60h on IRQ 1; a PCI display; with net (the net mode's card), a network card that GLOS's driver
   serves, its ports and line. Too little room: the records that fit, length all of them. */
static void devlist_case(int net)
{
    static struct glos_sys_device dv[160];
    static char text[12288];
    const char *p = text;
    unsigned nd = 0, len = 0, k, j, have = 0, i = 999, lines = 0;
    int r = glos_sys_stat(GLOS_STAT_DEVICES, text, sizeof text - 1, &len, &nd), n, ok = r == 0;
    text[ok ? len : 0] = 0;
    for (p = text; *p; p++)
        lines += (p == text || p[-1] == '\n') && *p != ' ';
    p = text;
    r = glos_sys_stat(GLOS_STAT_DEVICE_LIST, dv, sizeof dv, &len, &nd);
    ok = ok && r == 0 && len == nd * sizeof dv[0] && nd == lines && nd >= 6;
    for (k = 0; ok && k < nd; k++) {
        const struct glos_sys_device *d = &dv[k];
        const char *z = memchr(d->id, 0, sizeof d->id);
        size_t l = z ? (size_t)(z - d->id) : sizeof d->id;
        unsigned b, dev, fn;
        while (*p && (p != text && p[-1] != '\n' ? 1 : *p == ' '))      /* (the text's next device line) */
            p++;
        ok = d->size == sizeof *d && l && l < sizeof d->id && !strncmp(p, d->id, l) && p[l] == ' '
             && !d->name[sizeof d->name - 1] && !d->driver[sizeof d->driver - 1] && d->kind <= GLOS_DEV_BRIDGE
             && d->state <= GLOS_DEVS_OFF && d->keeper <= GLOS_KEEPER_QUIET
             && d->pci == (sscanf(d->id, "%2x:%2x.%u", &b, &dev, &fn) == 3 && l == 7 ? b << 8 | dev << 3 | fn : 0xFFFFu)
             /* (2.41) the rest of the line: words ended, flags known, each range first <= last, the first port's */
             && !d->why[sizeof d->why - 1] && !d->parent[sizeof d->parent - 1] && !d->source[sizeof d->source - 1]
             && !(d->flags & ~(GLOS_DEVF_LISTED | GLOS_DEVF_CAN_OFF)) && d->io_ranges[0][0] == d->io
             && d->io_ranges[0][0] <= d->io_ranges[0][1] && d->io_ranges[3][0] <= d->io_ranges[3][1]
             && d->mem_ranges[0][0] <= d->mem_ranges[0][1];
        for (j = 0; ok && j < k; j++)
            ok = strcmp(dv[j].id, d->id) != 0;
        if (!strcmp(d->id, "kbd"))
            have |= (d->kind == GLOS_DEV_INPUT && d->state == GLOS_DEVS_OK && d->keeper == GLOS_KEEPER_GLOS
                     && !strcmp(d->driver, "8042") && d->io == 0x60 && d->irq == 1
                     && d->io_ranges[1][0] == 0x64 && d->io_ranges[1][1] == 0x64) ? 1 : 0;   /* (2.41: io=0060,0064) */
        if (d->kind == GLOS_DEV_DISPLAY && d->pci != 0xFFFF)
            have |= 2;
        if (d->kind == GLOS_DEV_NET && d->driver[0] && d->state == GLOS_DEVS_OK
            && d->keeper == GLOS_KEEPER_GLOS && d->irq != 0xFF && d->io)
            have |= 4;
        if (!ok)
            i = k;
        p++;
    }
    n = glos_sys_stat(GLOS_STAT_DEVICE_LIST, dv, sizeof dv[0] * 2 + 5, &len, &j);
    check(net ? "net-device-list" : "sys-device-list", ok && (have & (net ? 7u : 3u)) == (net ? 7u : 3u) && n == GLOS_E_ROOM && j == 2
          && len == nd * sizeof dv[0], "r=%d count=%u lines=%u have=%u bad=%u:%s n=%d given=%u", r, nd, lines, have, i,
          i < nd ? dv[i].id : "-", n, j);
}

/* SYS (step 9): the system's figures, the programs, the log, an app asked to end; what KILL refuses. (A job
   ended by KILL is the job mode's.) */
static void sys(void)
{
    static struct glos_sys_pci pci[40];
    static struct glos_sys_printer lp[4];
    static struct glos_program progs[16];
    static char text[4096];
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev *e = (struct glos_ev *)ev;
    struct glos_sys_system st;
    struct glos_sys_memory mem;
    struct glos_init again;
    unsigned len = 0, count = 0, next = 0, i, me = 99;
    int r, n, ok;

    r = glos_sys_stat(GLOS_STAT_SYSTEM, &st, sizeof st, &len, &count);
    ok = r == 0 && len == sizeof st && count == 1 && st.size == sizeof st && st.uptime_ms > 0 && st.busy_ms <= st.uptime_ms
         && st.cpu_family >= 4 && st.threads > 3 && st.apps >= 1 && st.hostname[0] && st.agent <= 1
         && st.machine == 0;                    /* (2.22: the system VM's) */
    check("sys-system", ok, "r=%d len=%u up=%u busy=%u cpu=%u threads=%u apps=%u windows=%u host=%s agent=%u", r, len,
          st.uptime_ms, st.busy_ms, st.cpu_family, st.threads, st.apps, st.windows, st.hostname, st.agent);
    r = glos_sys_stat(GLOS_STAT_MEMORY, &mem, sizeof mem, &len, &count);
    ok = r == 0 && count == 1 && mem.size == sizeof mem && mem.total_kb >= 4096 && mem.free_kb > 0 && mem.free_kb < mem.total_kb
         && mem.kernel_kb > 100 && mem.heap_kb <= mem.heap_max_kb && glos_sys_stat(GLOS_STAT_MEMORY, &mem, 8, &len, &count) == GLOS_E_ROOM
         && len == sizeof mem && count == 0;
    check("sys-memory", ok, "r=%d total=%uK free=%uK kernel=%uK heap=%uK cache=%uK vram=%uK", r, mem.total_kb, mem.free_kb,
          mem.kernel_kb, mem.heap_kb, mem.cache_kb, mem.vram_kb);
    /* (2.33) whose the rest is: the apps' (this one's 100 KB and more), DOS programs'; the cache's reads */
    ok = mem.apps_kb > 100 && mem.apps_kb < mem.total_kb && mem.dos_kb < mem.total_kb
         && (!mem.cache_kb || mem.cache_hits + mem.cache_misses > 0);
    check("sys-memory-whose", ok, "apps=%uK dos=%uK hits=%u misses=%u", mem.apps_kb, mem.dos_kb, mem.cache_hits,
          mem.cache_misses);
    r = glos_sys_stat(GLOS_STAT_PCI, pci, sizeof pci, &len, &count);
    ok = r == 0 && count >= 3 && len == count * sizeof pci[0];
    for (i = 0; i < count; i++)
        ok = ok && pci[i].size == sizeof pci[0] && pci[i].vendor != 0xFFFF && pci[i].vendor && pci[i].keeper <= GLOS_KEEPER_QUIET;
    n = glos_sys_stat(GLOS_STAT_PCI, pci, sizeof pci[0] * 2 + 5, &len, &i);
    check("sys-pci", ok && n == GLOS_E_ROOM && i == 2 && len == count * sizeof pci[0], "r=%d count=%u first=%04x:%04x n=%d given=%u",
          r, count, pci[0].vendor, pci[0].device, n, i);
    {   /* The printers (2.25): each port the PC has, LPT1-3 in order, its state one GLOS knows (none on a PC without:
           the harness's LPT1 only with run.py --lpt1). */
        unsigned np = 99, last = 0;
        r = glos_sys_stat(GLOS_STAT_PRINTERS, lp, sizeof lp, &len, &np);
        ok = r == 0 && np <= 3 && len == np * sizeof lp[0];
        for (i = 0; i < np; i++) {
            ok = ok && lp[i].size == sizeof lp[0] && lp[i].port > last && lp[i].port <= 3 && lp[i].io
                 && lp[i].state <= GLOS_PRINTER_HELD && lp[i].holder[sizeof lp[i].holder - 1] == 0;
            last = lp[i].port;
        }
        if (np)                                 /* (room for none: the count given is 0, the length all of it) */
            ok = ok && glos_sys_stat(GLOS_STAT_PRINTERS, lp, 5, &len, &i) == GLOS_E_ROOM && i == 0
                 && len == np * sizeof lp[0];
        check("sys-printers", ok, "r=%d count=%u first=LPT%u io=%x status=%02x state=%u holder=%s", r, np,
              np ? lp[0].port : 0, np ? lp[0].io : 0, np ? lp[0].status : 0, np ? lp[0].state : 0,
              np ? lp[0].holder : "-");
    }
    ok = 1;
    for (i = GLOS_STAT_NET; i <= GLOS_STAT_THREADS; i++) {
        text[0] = 0;
        r = glos_sys_stat(i, text, sizeof text - 1, &len, &count);
        ok = ok && (r == 0 || r == GLOS_E_ROOM) && count == 0 && len < 8192;
    }
    ok = ok && len > 10 && glos_sys_stat(100, text, sizeof text, &len, &count) == GLOS_E_ARGUMENT
         && glos_sys_stat(GLOS_STAT_SYSTEM, (void *)0xFFFFFF00u, 4096, &len, &count) == GLOS_E_ARGUMENT;
    check("sys-text", ok, "r=%d threads=%u bytes", r, len);
    {
        static struct glos_sys_netif nf[2];
        unsigned nn = 99;
        ok = netifs(nf, &nn, 0, 0, 0);
        check("sys-netifs", ok, "count=%u name=%s up=%u rx=%u", nn, nn && nn < 3 ? nf[0].name : "-", nn && nn < 3 ? nf[0].up : 0,
              nn && nn < 3 ? nf[0].rx_frames : 0);
    }
    {   /* The devices (2.12): every PCI function a line, the keyboard's controller and GLOS's clock among the PC's
           own; too little room: what fits, and the length all of it wants. */
        static char devs[12288];
        unsigned lines = 0, pcis = 0;
        const char *p;
        devs[0] = 0;
        r = glos_sys_stat(GLOS_STAT_DEVICES, devs, sizeof devs - 1, &len, &count);
        devs[r == 0 && len < sizeof devs ? len : sizeof devs - 1] = 0;
        for (p = devs; *p; p++)
            if (p == devs || (p[-1] == '\n' && *p != ' ')) {
                lines++;
                pcis += p[0] >= '0' && p[0] <= '9' && p[2] == ':' && p[5] == '.';
            }
        n = glos_sys_stat(GLOS_STAT_DEVICES, devs, 20, &i, &count);
        check("sys-devices", r == 0 && strstr(devs, "\nkbd kind=input state=on driver=8042 ") != 0
              && strstr(devs, "\nrtc kind=system state=on ") != 0 && pcis >= 3 && lines > 6 && n == GLOS_E_ROOM && i == len,
              "r=%d len=%u lines=%u pci=%u n=%d whole=%u", r, len, lines, pcis, n, i);
        devlist_case(0);
        drives_case();                          /* (2.35, U7) */
        usblist_case();
        statk2_case();                          /* (2.38) */
        logkinds_case();                        /* (2.41) */
    }

    /* The programs: this one among them. */
    r = glos_programs(progs, sizeof progs, &count);
    for (i = 0; i < count; i++)
        if (progs[i].kind == GLOS_PROG_APP && !strcmp(progs[i].name, "APITEST.EXE"))
            me = i;
    ok = r == 0 && count >= 1 && me < count && progs[me].size == sizeof progs[0] && progs[me].id > 0 && progs[me].mem_kb > 100
         && progs[me].state == 0;
    check("sys-programs", ok, "r=%d count=%u id=%u by=%u job=%u mem=%uK windows=%u", r, count, me < count ? progs[me].id : 0,
          me < count ? progs[me].by : 0, me < count ? progs[me].job : 0, me < count ? progs[me].mem_kb : 0,
          me < count ? progs[me].windows : 0);
    ok = me < count && progs[me].answering == 1 && progs[me].threads >= 1 && progs[me].machine == st.machine;
    for (i = 0; i < count; i++)                 /* (2.33: a job is answering, of no thread of its own, the VM's) */
        ok = ok && (progs[i].kind == GLOS_PROG_APP || (progs[i].answering == 1 && !progs[i].threads && !progs[i].machine));
    check("sys-programs-more", ok, "answering=%u threads=%u machine=%u", me < count ? progs[me].answering : 0,
          me < count ? progs[me].threads : 0, me < count ? progs[me].machine : 0);
    services_case();

    /* The log: from its oldest line; then followed, a line of the test's own making. */
    n = glos_sys_log(0, text, sizeof text - 1, &next, 0);
    text[n > 0 ? n : 0] = 0;
    ok = n > 20 && strstr(text, "GLOS-") && next >= (unsigned)n;
    while (n > 0)                                       /* (to its end) */
        n = glos_sys_log(next, text, sizeof text - 1, &next, 1);
    while (glos_event(ev, sizeof ev, 0, 1u << GLOS_AREA_SYS) > 0) ;
    memset(&again, 0, sizeof again);
    again.size = sizeof again;
    again.major = 2;
    glos_call(GLOS_CORE_INIT, &again);                  /* (refused: the kernel says so in its log) */
    r = await(GLOS_EV_LOG, 0, ev, 3000);
    n = glos_sys_log(next, text, sizeof text - 1, &next, 0);
    text[n > 0 ? n : 0] = 0;
    while (glos_event(ev, sizeof ev, 0, 1u << GLOS_AREA_SYS) > 0) ;     /* (another line's, logged while it still followed) */
    glos_call(GLOS_CORE_INIT, &again);                  /* (no longer followed: no event) */
    check("sys-log", ok && r > 0 && n > 0 && strstr(text, "GLOS-APP refuse") && glos_event(ev, sizeof ev, 300, 1u << GLOS_AREA_SYS) == 0
          && glos_sys_log(0, (char *)0xFFFFFF00u, 100, &next, 0) == -1, "ok=%d r=%d n=%d", ok, r, n);

    /* Asked to end: the event; what KILL refuses. */
    while (glos_event(ev, sizeof ev, 0, 0) > 0) ;
    r = glos_sys_kill(GLOS_KILL_ASK, progs[me < count ? me : 0].id);
    n = glos_event(ev, sizeof ev, 1000, 1u << GLOS_AREA_CORE);
    ok = r == 0 && n > 0 && e->kind == GLOS_EV_END && glos_sys_kill(GLOS_KILL_ASK, 9999) == GLOS_E_NOT_FOUND
         && glos_sys_kill(GLOS_KILL_APP, 9999) == GLOS_E_NOT_FOUND && glos_sys_kill(GLOS_KILL_JOB, 9999) == GLOS_E_NOT_FOUND
         && glos_sys_kill(7, 1) == GLOS_E_ARGUMENT;
    check("sys-kill", ok, "r=%d n=%d kind=%x", r, n, n > 0 ? e->kind : 0);
}

/* SHELL (step 8): the shell's identity, where the task bar's parts are, the tray, notifications, kinds of file
   and their programs and verbs, OPEN, HELP. What the user's hands do to an icon and a notification is the shell
   mode's (shell_mode, under the agent). */
#define OPENED hp("%s\\OPENED.TXT")

static char opened_cwd[200];                    /* (2.34) the folder it was started in: its second line */

static int opened_is(const char *want, unsigned ms)    /* the program OPEN started has said what it was given */
{
    unsigned t0 = glos_ticks();
    char got[200];
    for (;;) {
        FILE *f = fopen(OPENED, "r");
        got[0] = opened_cwd[0] = 0;
        if (f) {
            if (!fgets(got, sizeof got, f))
                got[0] = 0;
            else if (!fgets(opened_cwd, sizeof opened_cwd, f))
                opened_cwd[0] = 0;
            fclose(f);
            if (strchr(got, '\n')) {                    /* (written whole) */
                *strchr(got, '\n') = 0;
                remove(OPENED);
                if (strcmp(got, want))
                    printf("opened: got \"%s\" want \"%s\"\n", got, want);
                return !strcmp(got, want);
            }
        }
        if (glos_ticks() - t0 >= ms)
            return 0;
        glos_sleep(200);
    }
}

static void shell(void)
{
    static unsigned icon[256];
    static char longtip[80], longtitle[60];
    unsigned char ev[GLOS_EV_MAX];
    struct glos_point bar;
    unsigned text[1] = { GLOS_CLIP_TEXT }, i, made;
    glos_handle t, n, n2, many[16];
    char buf[128];
    int r, e, ok, job;

    for (i = 0; i < 256; i++)
        icon[i] = 0xFF2060C0u;
    memset(longtip, 'x', sizeof longtip - 1);
    memset(longtitle, 'y', sizeof longtitle - 1);

    /* The shell: one of GLOS's own programs (this one is in GLOS's folder); the bare desktop's drops are its. (In a
       native machine the shell is the system VM's: refused, N6g.6b; the rest of SHELL is any app's.) */
    if (in_machine) {
        r = glos_shell(1);
        check("shell-machine", r == GLOS_E_REFUSED, "r=%d", r);
    } else {
        r = glos_shell(1);
        e = glos_shell(1);
        ok = r == 0 && e == 0 && glos_dnd_target(0, GLOS_DND_COPY, text, 1) == 0 && glos_dnd_target(0, 0, 0, 0) == 0;
        check("shell-on", ok, "r=%d e=%d", r, e);
        r = glos_shell(0);
        check("shell-off", r == 0 && glos_dnd_target(0, GLOS_DND_COPY, text, 1) == GLOS_E_REFUSED, "r=%d", r);
    }

    check("point-bad", glos_point(0, &bar) == GLOS_E_ARGUMENT && glos_point(6, &bar) == GLOS_E_ARGUMENT, 0);

    /* The tray (GLOS /RUN has no screen: where an icon is, and a notification's time, are the store mode's). */
    t = glos_tray(icon, "APITEST's icon");
    buf[0] = 0;
    e = glos_get_text(t, GLOS_PROP_TRAY_TIP, buf, sizeof buf);
    ok = t && GLOS_HANDLE_KIND(t) == GLOS_HK_TRAY && e >= 0 && !strcmp(buf, "APITEST's icon");
    check("tray", ok, "t=%x e=%d tip=%s", t, e, buf);
    r = glos_set_text(t, GLOS_PROP_TRAY_TIP, "Another");
    glos_get_text(t, GLOS_PROP_TRAY_TIP, buf, sizeof buf);
    e = glos_set_data(t, GLOS_PROP_TRAY_ICON, icon, sizeof icon);
    ok = r == 0 && !strcmp(buf, "Another") && e == 0 && glos_set_data(t, GLOS_PROP_TRAY_ICON, icon, 100) == GLOS_E_ARGUMENT
         && glos_set_text(t, GLOS_PROP_TRAY_TIP, longtip) == GLOS_E_ARGUMENT && glos_set_text(t, GLOS_PROP_TRAY_TIP, "") == 0;
    check("tray-props", ok, "r=%d e=%d tip=%s", r, e, buf);
    ok = glos_tray(0, 0) == 0 && glos_error() == GLOS_E_ARGUMENT && glos_tray(icon, longtip) == 0
         && glos_error() == GLOS_E_ARGUMENT;
    for (i = 0; i < GLOS_TRAY_MAX - 1 && (many[i] = glos_tray(icon, 0)) != 0; i++)
        ;                                       /* (the tray is everybody's: with the desktop up, GLOS's own icons
                                                   too, so as many as there is room for, N6g.6b) */
    made = i;
    ok &= made >= 1 && glos_tray(icon, 0) == 0 && glos_error() == GLOS_E_MEMORY;
    for (i = 0; i < made; i++)
        ok &= glos_close(many[i]) == 0;
    ok &= glos_close(t) == 0 && glos_close(t) == GLOS_E_HANDLE;
    check("tray-full", ok, "err=%d made=%u", glos_error(), made);

    /* Notifications: closed while shown or waiting; what one may not be; too many. */
    while (glos_event(ev, sizeof ev, 0, 0) > 0) ;
    n = glos_notify("Shown", 0, 0, 0, 0, 0);
    n2 = glos_notify("Waiting", "It never has its turn.", 0, 0, 0, 3);
    glos_sleep(300);
    ok = n && n2 && glos_close(n) == 0 && glos_close(n2) == 0 && glos_event(ev, sizeof ev, 500, 1u << GLOS_AREA_SHELL) == 0;
    check("notify-closed", ok, "n=%x n2=%x", n, n2);
    ok = glos_notify(0, "x", 0, 0, 0, 0) == 0 && glos_error() == GLOS_E_ARGUMENT && glos_notify("", 0, 0, 0, 0, 0) == 0
         && glos_notify("t", 0, 0, 0, 0, 1) == 0 && glos_error() == GLOS_E_ARGUMENT && glos_notify("t", 0, 0, 0, 0, 61) == 0
         && glos_notify("t", 0, 0, "No", 0, 0) == 0 && glos_notify(longtitle, 0, 0, 0, 0, 0) == 0
         && glos_notify("t", 0, "A label too long by far", 0, 0, 0) == 0 && glos_error() == GLOS_E_ARGUMENT;
    check("notify-bad", ok, "err=%d", glos_error());
    ok = 1;
    for (i = 0; i < 8; i++)
        ok &= (many[i] = glos_notify("Many", 0, 0, 0, 0, 60)) != 0;
    ok &= glos_notify("One too many", 0, 0, 0, 0, 0) == 0 && glos_error() == GLOS_E_MEMORY;
    for (i = 0; i < 8; i++)
        ok &= glos_close(many[i]) == 0;
    check("notify-many", ok && (n = glos_notify("Room again", 0, 0, 0, 0, 0)) != 0 && glos_close(n) == 0, "err=%d", glos_error());

    /* Under GLOS /RUN no setting is kept and nothing can be started (the store mode has these, under the agent).
       Under the agent (a bench PC's run) the first set succeeds: it is undone, and the rest is not tried. */
    r = glos_assoc_set(".ZZT", "APITEST.EXE");
    if (r == 0) {
        check("run-refused", glos_assoc_set(".ZZT", 0) == 0, "(the agent's: settings are kept)");
    } else {
        job = glos_open(hp("%s\\APITEST.EXE"), 0, 0);
        e = glos_schedule_set("never", "start", "C:\\NEVER.BAT");
        if (glos_job_run("C:\\NEVER.BAT", 0, 0, GLOS_RUN_HIDDEN, 0, 0) != 0 || glos_error() != GLOS_E_REFUSED)
            e = -1;
        check("run-refused", r == GLOS_E_SETTING && job == -1 && glos_error() == GLOS_E_REFUSED && e == GLOS_E_REFUSED
              && glos_entry_set("APITEST", 0, 0, 0) == GLOS_E_SETTING, "r=%d job=%d err=%d e=%d", r, job, glos_error(), e);
    }

    /* Help is an app of phase E's: not there yet. */
    r = glos_help("windows");
    check("help", r == GLOS_E_NOT_FOUND && glos_help(0) == GLOS_E_NOT_FOUND, "r=%d", r);
}

/* The test's own profile, as the entry's cases leave it: out of GLOS.CFG. */
static void forget_profile(void)
{
    static const char *const key[] = { "title", "group", "icon", "args", "path", "tasks", "verbs", "menu" };
    char why[80];
    unsigned i;
    for (i = 0; i < sizeof key / sizeof key[0]; i++)
        glos_setting_set("program APITEST.EXE", key[i], 0, 0, why, sizeof why);
}

/* SHELL on a screen (under the agent, the display on): where the task bar's parts and a tray icon are, a
   notification shown for its time. */
static void on_screen(void)
{
    static unsigned icon[256];
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev_notify *ne = (struct glos_ev_notify *)ev;
    struct glos_point bar, work, start, clock, tray;
    struct glos_screen scr;
    unsigned t0, took, i;
    glos_handle t, n;
    int r, e, ok, own;
    for (i = 0; i < 256; i++)
        icon[i] = 0xFF2060C0u;
    glos_screen(&scr);
    /* Where the task bar's parts are. */
    r = glos_point(GLOS_POINT_BAR, &bar);
    r |= glos_point(GLOS_POINT_WORK, &work) | glos_point(GLOS_POINT_START, &start) | glos_point(GLOS_POINT_CLOCK, &clock);
    e = glos_point(GLOS_POINT_TRAY, &tray);
    ok = r == 0 && bar.x == 0 && bar.w == scr.w && bar.y + bar.h == scr.h && work.x == 0 && work.y == 0 && work.w == scr.w
         && work.h == bar.y && start.x == 0 && start.y == bar.y && start.w > 8 && start.w < 100 && clock.y == bar.y
         && clock.x > scr.w / 2 && clock.x + clock.w <= scr.w && clock.w > 8 && e == 0 && tray.w >= 0 && tray.w <= 4 * 24;
    own = tray.w;                               /* (GLOS's own icons, phase D: the network's on a PC with a card) */
    check("point", ok, "r=%d bar=%d,%d %dx%d work=%dx%d start=%d clock=%d,%d tray=%d", r, bar.x, bar.y, bar.w, bar.h, work.w,
          work.h, start.w, clock.x, clock.w, tray.w);
    t = glos_tray(icon, "APITEST's icon");
    r = glos_point(GLOS_POINT_TRAY, &tray);
    ok = t && r == 0 && tray.w - own >= 16 && tray.w - own <= 24 && tray.y == bar.y && tray.x + tray.w <= clock.x + 2;
    glos_close(t);
    ok = ok && glos_point(GLOS_POINT_TRAY, &bar) == 0 && bar.w == own;
    check("tray-place", ok, "t=%x r=%d at=%d,%d w=%d clock=%d after=%d", t, r, tray.x, tray.y, tray.w, clock.x, bar.w);
    /* A notification shown for its time. */
    while (glos_event(ev, sizeof ev, 0, 0) > 0) ;
    t0 = glos_ticks();
    n = glos_notify("APITEST", "A notification of the test's.\nIts second line.", "Yes", "No", icon, 2);
    r = await(GLOS_EV_NOTIFY, n, ev, 6000);
    took = glos_ticks() - t0;
    check("notify-timeout", n && GLOS_HANDLE_KIND(n) == GLOS_HK_NOTIFY && r > 0 && ne->what == GLOS_NOTIFY_TIMEOUT
          && took >= 1900 && took < 4000 && glos_close(n) == 0, "n=%x err=%d r=%d what=%u took=%u", n, glos_error(), r,
          r > 0 ? ne->what : 0, took);
}

/* SHELL's calls that keep settings and start programs (under the agent): kinds of file, verbs, OPEN. */
static int store_mode(void)
{
    static char list[512];
    unsigned len = 0;
    char buf[128], line[64];
    int r, e, ok, job;
    FILE *f;
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 98;
    on_screen();
    /* Kinds of file and their programs. */
    r = glos_assoc_set(".ZZT", "APITEST.EXE");
    buf[0] = 'x';
    e = glos_assoc_get("C:\\DOCS\\Letter.zzt", buf, sizeof buf);
    ok = r == 0 && e == 0 && !strcmp(buf, "APITEST.EXE") && glos_assoc_get("zzt", buf, 4) == GLOS_E_ROOM
         && glos_assoc_get("NOKIND", buf, sizeof buf) == GLOS_E_ARGUMENT && glos_assoc_get(".LONGER", buf, sizeof buf) == GLOS_E_ARGUMENT;
    check("assoc", ok, "r=%d e=%d program=%s", r, e, buf);

    /* Verbs: this program's own, in its profile. */
    r = glos_assoc_verb(".ZZT", "Say it", "said");
    e = glos_assoc_verb("zzt", "Show", "");
    glos_assoc_verb(".ZZU", "Other kind", "x");
    list[0] = 0;
    ok = r == 0 && e == 0 && glos_assoc_verbs("A.ZZT", list, sizeof list, &len) == 0 && len == strlen(list)
         && strstr(list, "Say it\tAPITEST.EXE said\n") && strstr(list, "Show\tAPITEST.EXE\n") && !strstr(list, "Other")
         && glos_assoc_verbs(".ZZT", list, 8, &len) == GLOS_E_ROOM && len > 8
         && glos_assoc_verb(".ZZT", "Bad;label", "x") == GLOS_E_ARGUMENT && glos_assoc_verb(".ZZT", "Bad", "a;b") == GLOS_E_ARGUMENT;
    check("verbs", ok, "r=%d e=%d len=%u list=%s", r, e, len, list);

    /* OPEN: by the kind's program, by a verb, with a program named; a link; what can't be opened. */
    remove(OPENED);
    if ((f = fopen(hp("%s\\OPENME.ZZT"), "w")) != 0) {
        fputs("open me\n", f);
        fclose(f);
    }
    job = glos_open(hp("%s\\OPENME.ZZT"), 0, 0);
    check("open-kind", job > 0 && opened_is(hp("%s\\OPENME.ZZT"), 60000), "job=%d err=%d", job, glos_error());
    {                                           /* (2.34) started in the document's folder: APITEST's own (the
                                                   second line opened_is kept: the file is gone after it) */
        char got[2][200], want[200];
        unsigned k;
        snprintf(got[1], sizeof got[1], "%s", opened_cwd);
        snprintf(want, sizeof want, "%s", hp("%s"));
        for (k = 0; got[1][k]; k++)             /* (DJGPP's getcwd: c:/test; GLOS's home: C:\TEST) */
            got[1][k] = got[1][k] == '/' ? '\\' : (char)toupper((unsigned char)got[1][k]);
        got[1][strcspn(got[1], "\r\n")] = 0;
        for (k = 0; want[k]; k++)
            want[k] = (char)toupper((unsigned char)want[k]);
        check("open-folder", !strcmp(got[1], want), "cwd=%s want=%s", got[1], want);
    }
    job = glos_open(hps("%sopenme.zzt"), "APITEST.EXE", "say it");
    check("open-verb", job > 0 && opened_is(hp("said %s\\openme.zzt"), 60000), "job=%d err=%d", job, glos_error());
    job = glos_open(hp("%s\\OPENME.ZZT"), hp("%s\\APITEST.EXE with"), 0);
    check("open-with", job > 0 && opened_is(hp("with %s\\OPENME.ZZT"), 60000), "job=%d err=%d", job, glos_error());
    glos_assoc_set(".URL", "APITEST.EXE");     /* (2.24: with none set a link is the Web Reader's, GLOS's own app
                                                   for it, which this would start: assoc_test has that on the host) */
    job = glos_open("http://example.com/a.zzt", 0, 0);
    check("open-link", job > 0 && opened_is("http://example.com/a.zzt", 60000), "job=%d err=%d", job, glos_error());
    glos_assoc_set(".URL", 0);
    ok = glos_open(hp("%s\\NOSUCH.ZZT"), 0, 0) == -1 && glos_error() == GLOS_E_NOT_FOUND
         && glos_open(hp("%s\\*.ZZT"), 0, 0) == -1 && glos_error() == GLOS_E_NOT_FOUND
         && glos_open(hp("%s\\OPENME.ZZT"), "APITEST.EXE", "No such verb") == -1 && glos_error() == GLOS_E_NOT_FOUND
         && glos_open(hp("%s\\OPENME.ZZT"), 0, "Say it") == -1 && glos_error() == GLOS_E_ARGUMENT
         && glos_open(0, 0, 0) == -1 && glos_error() == GLOS_E_ARGUMENT;
    r = glos_assoc_set(".ZZT", 0);
    buf[0] = 'x';
    e = glos_assoc_get(".ZZT", buf, sizeof buf);
    ok &= r == 0 && e == 0 && !buf[0] && glos_open(hp("%s\\OPENME.ZZT"), 0, 0) == -1 && glos_error() == GLOS_E_NOT_FOUND;
    check("open-refused", ok, "r=%d e=%d err=%d program=%s", r, e, glos_error(), buf);
    {   /* (2.31) A file handed to a running copy of its program: this app's own window takes documents
           (GLOS_PROP_WIN_OPENS), so OPEN with this program posts it GLOS_EV_OPEN there rather than starting another
           APITEST; with OPENS off again (or an asker built for 2.30, its struct without `window`) one is started. */
        static unsigned char evb[GLOS_EV_MAX];
        struct glos_ev_open *eo = (struct glos_ev_open *)evb;
        struct glos_open q;
        char self[200], doc[200];
        glos_handle ow = glos_window("APITEST opens", 60, 60, 120, 60, GLOS_WK_NORMAL, 0, 0);
        int v0 = -1, v1 = -1, v2 = -1, n = 0, id = 0;
        snprintf(self, sizeof self, "%s", hp("%s\\APITEST.EXE"));
        snprintf(doc, sizeof doc, "%s", hp("%s\\OPENME.ZZT"));
        glos_show(ow, GLOS_WS_NORMAL);
        glos_get(ow, GLOS_PROP_WIN_ID, &id);
        glos_get(ow, GLOS_PROP_WIN_OPENS, &v0);
        glos_set(ow, GLOS_PROP_WIN_OPENS, 1);
        glos_get(ow, GLOS_PROP_WIN_OPENS, &v1);
        memset(&q, 0, sizeof q);
        q.size = sizeof q, q.path = (unsigned)doc, q.with = (unsigned)self, q.job = 99;
        r = glos_call(GLOS_SHELL_OPEN, &q);
        if (r == 0)
            n = await(GLOS_EV_OPEN, ow, evb, 5000);
        glos_set(ow, GLOS_PROP_WIN_OPENS, 0);
        glos_get(ow, GLOS_PROP_WIN_OPENS, &v2);
        check("open-handoff", r == 0 && v0 == 0 && v1 == 1 && v2 == 0 && q.job == 0 && q.window == (unsigned)id && id > 0
              && n == (int)sizeof *eo && !strcmp(eo->verb, "open") && !strcmp(eo->path, doc),
              "r=%d opens=%d,%d,%d job=%u window=%u id=%d n=%d verb=%s path=%s", r, v0, v1, v2, q.job, q.window, id, n,
              n > 0 ? eo->verb : "", n > 0 ? eo->path : "");
        glos_close(ow);
    }
    remove(hp("%s\\OPENME.ZZT"));

    /* The verbs taken away again: the profile is as it was. */
    r = glos_assoc_verb(".ZZT", "Say it", 0);
    ok = r == 0 && glos_assoc_verb(".ZZT", "Say it", 0) == GLOS_E_NOT_FOUND && glos_assoc_verb(".ZZT", "show", 0) == 0
         && glos_assoc_verb(".ZZU", "Other kind", 0) == 0 && glos_assoc_verbs(".ZZT", list, sizeof list, &len) == 0 && len == 0;
    check("verbs-gone", ok, "r=%d len=%u list=%s", r, len, list);

    /* The recent documents: OPEN's (the three files' opens above, the newest first, each path once), the app's
       own, by program, forgotten. */
    list[0] = 0;
    r = glos_recent_list(0, list, sizeof list, &len);
    check("recent-open", r == 0 && len == strlen(list) && strstr(list, hp("%s\\OPENME.ZZT\tAPITEST.EXE\n")) == list
          && strstr(list, hps("%sopenme.zzt\tAPITEST.EXE\n")) && !strstr(list, "http:"), "r=%d len=%u list=%s", r, len, list);
    glos_recent_clear(0);
    r = glos_recent_add("C:\\DOCS\\One.txt");
    glos_recent_add("C:\\DOCS\\Two.txt");
    e = glos_recent_add("c:\\docs\\ONE.TXT");            /* (the same file: its place changes, and its spelling) */
    list[0] = 0;
    ok = r == 0 && e == 0 && glos_recent_list(0, list, sizeof list, &len) == 0
         && !strcmp(list, "c:\\docs\\ONE.TXT\tAPITEST.EXE\nC:\\DOCS\\Two.txt\tAPITEST.EXE\n")
         && glos_recent_list("apitest.exe", list, sizeof list, &len) == 0 && len == 56
         && glos_recent_list("OTHER.EXE", list, sizeof list, &len) == 0 && len == 0
         && glos_recent_list(0, list, 10, &len) == GLOS_E_ROOM && len == 56
         && glos_recent_add("") == GLOS_E_ARGUMENT && glos_recent_add("a\tb") == GLOS_E_ARGUMENT;
    check("recent", ok, "r=%d e=%d len=%u list=%s", r, e, len, list);
    for (r = 0; r < GLOS_RECENT_MAX + 5; r++) {         /* more than it keeps: the oldest go */
        snprintf(buf, sizeof buf, "C:\\DOCS\\F%d.TXT", r);
        glos_recent_add(buf);
    }
    {
        static char all[4096];
        int lines = 0;
        char *c;
        e = glos_recent_list(0, all, sizeof all, &len);
        for (c = all; *c; c++)
            lines += *c == '\n';
        ok = e == 0 && lines == GLOS_RECENT_MAX && !strncmp(all, "C:\\DOCS\\F36.TXT\t", 16) && !strstr(all, "F4.TXT")
             && strstr(all, "F5.TXT") && !strstr(all, "Two.txt");
        check("recent-most", ok, "e=%d lines=%d len=%u", e, lines, len);
    }
    r = glos_recent_clear("C:\\DOCS\\F36.TXT");
    e = glos_recent_clear("C:\\DOCS\\F36.TXT");
    glos_recent_list(0, list, sizeof list, &len);
    ok = r == 0 && e == GLOS_E_NOT_FOUND && !strncmp(list, "C:\\DOCS\\F35.TXT\t", 16) && glos_recent_clear(0) == 0
         && glos_recent_list(0, list, sizeof list, &len) == 0 && len == 0;
    check("recent-clear", ok, "r=%d e=%d len=%u", r, e, len);

    /* The Start menu's entry: this program's, its tasks; every entry listed. */
    r = glos_entry_set("API test", 0, "tool", "shell");
    list[0] = 0;
    e = glos_entry_list(list, sizeof list, &len);
    ok = r == 0 && e == 0 && len == strlen(list) && strstr(list, hp("APITEST.EXE\tAPI test\tTests\ttool\t%s\tshell\t\n"));
    check("entry", ok, "r=%d e=%d len=%u list=%s", r, e, len, list);
    r = glos_entry_task("New window", "win");
    e = glos_entry_task("Plain", "");
    glos_entry_set(0, "Tools", 0, 0);
    glos_entry_list(list, sizeof list, &len);
    ok = r == 0 && e == 0 && strstr(list, hp("APITEST.EXE\tAPI test\tTools\ttool\t%s\tshell\tNew window=win;Plain=\n"))
         && glos_entry_task("new WINDOW", 0) == 0 && glos_entry_task("New window", 0) == GLOS_E_NOT_FOUND
         && glos_entry_task("Plain", 0) == 0 && glos_entry_task("a=b", "x") == GLOS_E_ARGUMENT
         && glos_entry_set(0, 0, "no such picture", 0) == GLOS_E_SETTING && glos_entry_list(list, 4, &len) == GLOS_E_ROOM && len > 4;
    check("entry-tasks", ok, "r=%d e=%d list=%s", r, e, list);
    r = glos_entry_remove();
    e = glos_entry_list(list, sizeof list, &len);
    check("entry-removed", r == 0 && e == 0 && !strstr(list, "APITEST.EXE"), "r=%d e=%d list=%s", r, e, list);
    forget_profile();                                   /* (nothing of the test's is left in GLOS.CFG) */

    /* The schedule: set, changed, listed, removed; what it refuses. (Its running is the schedule case's.) */
    r = glos_schedule_set("nightly", "Daily 3:00", "C:\\TEST\\APITEST.EXE said nightly");
    e = glos_schedule_set("boot", "start", "C:\\TEST\\APITEST.EXE said started");
    list[0] = 0;
    ok = r == 0 && e == 0 && glos_schedule_list(list, sizeof list, &len) == 0 && len == strlen(list)
         && !strcmp(list, "nightly\tdaily 03:00\tC:\\TEST\\APITEST.EXE said nightly\t0\t0\n"
                          "boot\tstart\tC:\\TEST\\APITEST.EXE said started\t0\t0\n");
    check("schedule", ok, "r=%d e=%d len=%u list=%s", r, e, len, list);
    r = glos_schedule_set("NIGHTLY", "weekly sat 23:30", "C:\\X.BAT");
    glos_schedule_list(list, sizeof list, &len);
    ok = r == 0 && !strncmp(list, "NIGHTLY\tweekly sat 23:30\tC:\\X.BAT\t0\t0\nboot\t", 43)
         && glos_schedule_set("two words", "start", "x") == GLOS_E_ARGUMENT && glos_schedule_set("x", "hourly", "x") == GLOS_E_ARGUMENT
         && glos_schedule_set("x", "daily 25:00", "x") == GLOS_E_ARGUMENT && glos_schedule_set("x", "start", "") == GLOS_E_ARGUMENT
         && glos_schedule_set("x", "start", "a\tb") == GLOS_E_ARGUMENT && glos_schedule_remove("nosuch") == GLOS_E_NOT_FOUND
         && glos_schedule_list(list, 8, &len) == GLOS_E_ROOM && len > 8;
    check("schedule-change", ok, "r=%d list=%s", r, list);
    r = glos_schedule_remove("nightly");
    e = glos_schedule_remove("boot");
    check("schedule-remove", r == 0 && e == 0 && glos_schedule_list(list, sizeof list, &len) == 0 && len == 0, "r=%d e=%d len=%u",
          r, e, len);

    snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
    com1(line);
    return fails > 90 ? 90 : fails;
}

/* The schedule's running (under the agent, over two starts of GLOS): "set" schedules a command at each start and
   one daily at 03:00; "clear" takes them away. */
static int sched_mode(const char *what)
{
    int r, e;
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 98;
    if (!strcmp(what, "set")) {
        r = glos_schedule_set("boot", "start", hp("%s\\APITEST.EXE said started"));
        e = glos_schedule_set("nightly", "daily 03:00", hp("%s\\APITEST.EXE said nightly"));
    } else {
        r = glos_schedule_remove("boot");
        e = glos_schedule_remove("nightly");
    }
    printf("SCHED %s r=%d e=%d\n", what, r, e);
    return r || e;
}

/* JOB (step 9), under the agent: programs run for the app (tests/api/jobtool.c is the program). */
static void no_cr(char *t)
{
    char *o = t;
    for (; *t; t++)
        if (*t != '\r')
            *o++ = *t;
    *o = 0;
}

/* What the job has written is added to out and err (text, their rooms); 1 once it has ended and all is read, or
   once `until` is in out; 0 when the time is up. */
static int file_is(const char *path, const char *want)  /* a text file's whole contents are these */
{
    static char got[1024];
    FILE *f = fopen(path, "r");
    size_t n;
    if (!f)
        return 0;
    n = fread(got, 1, sizeof got - 1, f);
    got[n] = 0;
    fclose(f);
    if (strcmp(got, want))
        printf("file_is %s: got \"%s\"\n", path, got);
    return !strcmp(got, want);
}

static unsigned job_events, job_last;           /* the job's events seen while waiting, and the last one's state */

/* APITEST endchild HOW ID (2.40, "May we end?", docs/v1/end-session.md): a window that answers GLOS_EV_QUERY_END as
   HOW says (no: NO at once; modno: its window marked modified (WIN MODIFIED), silent past the 5 s, then NO at 7 s),
   once it has told app ID (the case's APITEST, by POST 0xE5D) that its window is up. Exit 41: END_CANCELLED came for
   the asking it answered, and every answer's result was as it should be; 50 and up: what wasn't. */
static int endchild_mode(const char *how, unsigned to)
{
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev *e = (struct glos_ev *)ev;
    unsigned ask = 0, t0 = 0;
    int modno = !strcmp(how, "modno"), late = 0, v = -1, n;
    glos_handle w;
    if (glos_init("End child", "apitest", "Tests") != 0)
        return 98;
    w = glos_window("ENDCHILD", 240, 140, 120, 80, GLOS_WK_NORMAL, 0, 0);
    if (!w)
        return 97;
    glos_show(w, GLOS_WS_NORMAL);
    if (modno && (glos_set(w, GLOS_PROP_WIN_MODIFIED, 1) != 0 || glos_get(w, GLOS_PROP_WIN_MODIFIED, &v) != 0 || v != 1))
        return 60;
    if (glos_post_to(to, 0xE5D, 0, 0, 0) != 0)
        return 96;
    for (;;) {
        n = glos_event(ev, sizeof ev, late ? 100 : 60000, 0);
        if (n < 0 || (n == 0 && !late))
            return 95;                          /* (nobody came) */
        if (late && glos_ticks() - t0 >= 7000) {        /* (silent past the 5 s, modified: still asked) */
            late = 0;
            if (glos_end_reply(ask, GLOS_END_NO) != 0)
                return 51;
            if (glos_end_reply(ask, GLOS_END_YES) != GLOS_E_REFUSED)
                return 52;                      /* (a NO is final) */
        }
        if (n == 0)
            continue;
        if (e->kind == GLOS_EV_QUERY_END) {
            struct glos_ev_query_end *q = (struct glos_ev_query_end *)ev;
            ask = q->ask, t0 = glos_ticks();
            if (glos_end_reply(ask, 7) != GLOS_E_ARGUMENT)
                return 53;
            if (glos_end_reply(ask + 1000, GLOS_END_NO) != GLOS_E_HANDLE)
                return 54;
            if (modno)
                late = 1;
            else if (glos_end_reply(ask, GLOS_END_NO) != 0)
                return 55;
        } else if (e->kind == GLOS_EV_END_CANCELLED) {
            return ask && ((struct glos_ev_end_cancelled *)ev)->ask == ask ? 41 : 56;
        } else if (e->kind == GLOS_EV_END) {
            return 57;                          /* (GLOS ending: it said NO, nothing should) */
        }
    }
}

/* (2.40) glos exit run as a shell job (and with second, another 2 s into the asking), while this app answers its
   GLOS_EV_QUERY_END with YES: what each said and its exit code, the asking's number and why, END_CANCELLED's
   number, and how long the first took. */
struct endrun {
    unsigned code, code2, ask, why, cancelled, ms;
    int yes;
    char out[512], out2[256];
};

static void end_read(glos_handle j, char *out, unsigned room, unsigned *no)
{
    int n;
    while (*no + 1 < room && (n = glos_job_read(j, GLOS_JOB_OUT, out + *no, room - 1 - *no)) > 0)
        *no += (unsigned)n;
    while (*no + 1 < room && (n = glos_job_read(j, GLOS_JOB_ERR, out + *no, room - 1 - *no)) > 0)
        *no += (unsigned)n;
    out[*no] = 0;
}

static int end_done(glos_handle j, unsigned *code)
{
    struct glos_job_status st;
    if (!j || glos_job_status(j, &st) != 0)
        return 1;
    if (st.state != GLOS_JS_DONE || st.out || st.err)
        return 0;
    *code = st.code;
    return 1;
}

static void end_run(struct endrun *r, int second)
{
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev *e = (struct glos_ev *)ev;
    glos_handle j, j2 = 0;
    unsigned t0 = glos_ticks(), no = 0, no2 = 0, k;
    int d1 = 0, d2 = !second;
    memset(r, 0, sizeof *r);
    r->code = r->code2 = 999;
    r->yes = -1;
    if (!(j = glos_job_shell("glos exit", 0, 0)))
        return;
    while (!(d1 && d2) && glos_ticks() - t0 < 60000) {
        end_read(j, r->out, sizeof r->out, &no);
        if (j2)
            end_read(j2, r->out2, sizeof r->out2, &no2);
        if (second && !j2 && r->ask && glos_ticks() - t0 > 2000)
            j2 = glos_job_shell("glos exit", 0, 0);
        if (!d1 && (d1 = end_done(j, &r->code)) != 0)
            r->ms = glos_ticks() - t0;
        if (j2 && !d2)
            d2 = end_done(j2, &r->code2);
        if (glos_event(ev, sizeof ev, 100, 0) <= 0)
            continue;
        if (e->kind == GLOS_EV_QUERY_END) {
            struct glos_ev_query_end *q = (struct glos_ev_query_end *)ev;
            r->ask = q->ask, r->why = q->why;
            r->yes = glos_end_reply(q->ask, GLOS_END_YES);
        } else if (e->kind == GLOS_EV_END_CANCELLED) {
            r->cancelled = ((struct glos_ev_end_cancelled *)ev)->ask;
        }
    }
    for (k = 0; k < 20 && !r->cancelled; k++)   /* (END_CANCELLED may come after the job's end) */
        if (glos_event(ev, sizeof ev, 100, 0) > 0 && e->kind == GLOS_EV_END_CANCELLED)
            r->cancelled = ((struct glos_ev_end_cancelled *)ev)->ask;
    glos_close(j);
    if (j2)
        glos_close(j2);
}

static int end_up(unsigned ms)                  /* the child's POST: its window is up */
{
    unsigned char ev[GLOS_EV_MAX];
    unsigned t0 = glos_ticks();
    while (glos_ticks() - t0 < ms)
        if (glos_event(ev, sizeof ev, 200, 1u << GLOS_AREA_CORE) > 0 && ((struct glos_ev *)ev)->kind == GLOS_EV_POST
            && ((struct glos_ev_post *)ev)->code == 0xE5D)
            return 1;
    return 0;
}

static int job_take(glos_handle j, char *out, unsigned room, char *err, unsigned eroom, const char *until, unsigned ms,
                    struct glos_job_status *st);

/* (2.40) "May we end?": WIN MODIFIED set, read and refused; END with no asking; glos exit refused by a child that
   says NO (this app, asked too, says YES), both told END_CANCELLED; a child silent past the 5 s with a modified
   window still asked (NO at 7 s), and a second glos exit meanwhile told "already asking"; END after the asking. */
static void end_cases(void)
{
    static char out[512];
    struct glos_job_status st;
    struct endrun r;
    glos_handle w, c;
    char cmd[160];
    int v = -1, ok, up;
    unsigned code;
    w = glos_window("ENDASK", 20, 300, 100, 60, GLOS_WK_NORMAL, 0, 0);
    if (w)
        glos_show(w, GLOS_WS_NORMAL);
    ok = w && glos_set(w, GLOS_PROP_WIN_MODIFIED, 1) == 0 && glos_get(w, GLOS_PROP_WIN_MODIFIED, &v) == 0 && v == 1
         && glos_set(w, GLOS_PROP_WIN_MODIFIED, 2) == GLOS_E_ARGUMENT && glos_set(w, GLOS_PROP_WIN_MODIFIED, 0) == 0
         && glos_get(w, GLOS_PROP_WIN_MODIFIED, &v) == 0 && v == 0;
    check("end-modified", ok, "w=%x v=%d err=%d", w, v, glos_error());
    v = glos_end_reply(1, GLOS_END_YES);
    check("end-none", v == GLOS_E_HANDLE, "r=%d", v);

    snprintf(cmd, sizeof cmd, "%s endchild no %u", hp("%s\\APITEST.EXE"), glos_app());
    c = glos_job_run(cmd, 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    up = c && end_up(30000);
    memset(&r, 0, sizeof r);
    if (up)
        end_run(&r, 0);
    out[0] = 0;
    code = c && job_take(c, out, sizeof out, 0, 0, 0, 30000, &st) ? st.code : 999;
    if (c)
        glos_close(c);
    check("end-refused", up && r.code == 2 && strstr(r.out, "glos exit: refused by APITEST.EXE") && r.why == GLOS_END_EXIT
          && r.yes == 0 && r.ask && r.cancelled == r.ask && code == 41, "up=%d code=%u why=%u yes=%d ask=%u cancelled=%u "
          "child=%u out=%.80s", up, r.code, r.why, r.yes, r.ask, r.cancelled, code, r.out);
    /* (the progress lines the Start menu shows: Desktop, 12-18) */
    check("end-lines", up && strstr(r.out, "glos exit: asking 2 programs\n") && strstr(r.out, "glos exit: APITEST.EXE said no\n")
          && strstr(r.out, "glos exit: APITEST.EXE said yes\n"), "out=%.200s", r.out);

    snprintf(cmd, sizeof cmd, "%s endchild modno %u", hp("%s\\APITEST.EXE"), glos_app());
    c = glos_job_run(cmd, 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    up = c && end_up(30000);
    memset(&r, 0, sizeof r);
    if (up)
        end_run(&r, 1);
    out[0] = 0;
    code = c && job_take(c, out, sizeof out, 0, 0, 0, 30000, &st) ? st.code : 999;
    if (c)
        glos_close(c);
    check("end-modified-waits", up && r.code == 2 && strstr(r.out, "refused by APITEST.EXE") && r.ms >= 6500
          && code == 41, "up=%d code=%u ms=%u child=%u out=%.80s", up, r.code, r.ms, code, r.out);
    check("end-already", up && r.code2 == 2 && strstr(r.out2, "already asking"), "code=%u out=%.80s", r.code2, r.out2);
    check("end-waiting-line", up && strstr(r.out, "glos exit: waiting for APITEST.EXE (asking its user)\n"), "out=%.200s",
          r.out);
    {                                           /* --check: the DOS programs that would end unasked: not this
                                                   APITEST, an app job (it's asked: Desktop's rule, 12-19). A DOS job's
                                                   line and --end-dos: jobs.py's reboot_case */
        glos_handle j = glos_job_shell("glos exit --check", 0, 0);
        out[0] = 0;
        code = j && job_take(j, out, sizeof out, 0, 0, 0, 30000, &st) ? st.code : 999;
        if (j)
            glos_close(j);
        check("end-check", code == 0 && !strstr(out, "running:"), "code=%u out=%.160s", code, out);
    }
    v = glos_end_reply(r.ask, GLOS_END_YES);
    check("end-over", r.ask && v == GLOS_E_HANDLE, "ask=%u r=%d", r.ask, v);
    if (w)
        glos_close(w);
}

static int job_take(glos_handle j, char *out, unsigned room, char *err, unsigned eroom, const char *until, unsigned ms,
                    struct glos_job_status *st)
{
    unsigned char ev[GLOS_EV_MAX];
    unsigned t0 = glos_ticks(), no = strlen(out), ne = err ? strlen(err) : 0;
    int n;
    for (;;) {
        while (no + 1 < room && (n = glos_job_read(j, GLOS_JOB_OUT, out + no, room - 1 - no)) > 0)
            no += (unsigned)n;
        while (err && ne + 1 < eroom && (n = glos_job_read(j, GLOS_JOB_ERR, err + ne, eroom - 1 - ne)) > 0)
            ne += (unsigned)n;
        out[no] = 0;
        if (err)
            err[ne] = 0;
        if (glos_job_status(j, st) != 0)
            return 0;
        if (until ? strstr(out, until) || (err && strstr(err, until)) : st->state == GLOS_JS_DONE && !st->out && (!err || !st->err))
            return 1;
        if (until && st->state == GLOS_JS_DONE && !st->out && !st->err)
            return 0;
        if (glos_ticks() - t0 > ms)
            return 0;
        if (glos_event(ev, sizeof ev, 100, 1u << GLOS_AREA_JOB) > 0 && ((struct glos_ev *)ev)->kind == GLOS_EV_JOB
            && ((struct glos_ev *)ev)->handle == j) {
            job_events++;
            job_last = ((struct glos_ev_job *)ev)->state;
        }
    }
}

static int job_mode(void)
{
    static char out[8192], err[2048];
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev_job *je = (struct glos_ev_job *)ev;
    struct glos_job_status st, st2;
    struct glos_job_run bad;
    unsigned short keys[3] = { 0x1E61, 0x3062, 0x342E };        /* a, b, a full stop */
    glos_handle j, j2;
    unsigned t0;
    char line[64];
    int r, e, ok, n;
    FILE *f;
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 98;
    job_events = 0;
#define TOOL(args) hp("%s\\JOBTOOL.EXE " args)

    /* A program with arguments: its output read, its end told, its code. */
    out[0] = 0;
    j = glos_job_run(TOOL("args one two"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    r = job_take(j, out, sizeof out, 0, 0, 0, 60000, &st);
    no_cr(out);
    check("job-run", j && GLOS_HANDLE_KIND(j) == GLOS_HK_JOB && r && !strcmp(out, "3 [args] [one] [two]\n") && st.code == 0
          && st.state == GLOS_JS_DONE && st.id > 0 && st.ms > 0 && st.ms < 60000, "j=%x err=%d r=%d out=%s code=%u ms=%u", j,
          glos_error(), r, out, st.code, st.ms);
    n = (int)job_events;                                /* (its events came while it was waited for) */
    while (glos_event(ev, sizeof ev, 300, 1u << GLOS_AREA_JOB) > 0)
        n++, job_last = je->state;
    check("job-events", n >= 2 && job_last == GLOS_JS_DONE && glos_close(j) == 0 && glos_job_status(j, &st) == GLOS_E_HANDLE,
          "events=%d last=%u", n, job_last);

    /* Its folder and its environment. */
    out[0] = 0;
    j = glos_job_run(TOOL("where JT"), "C:\\", "JT=hello\0", GLOS_RUN_HIDDEN, 0, 0);
    r = job_take(j, out, sizeof out, 0, 0, 0, 60000, &st);
    check("job-where", r && (strstr(out, "cwd=c:/ ") || strstr(out, "cwd=C:/ ") || strstr(out, "cwd=C:\\ ")) && strstr(out, "JT=hello"),
          "r=%d out=%s", r, out);
    glos_close(j);

    /* Its two outputs apart; its exit code. */
    out[0] = err[0] = 0;
    j = glos_job_run(TOOL("both"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    r = job_take(j, out, sizeof out, err, sizeof err, 0, 60000, &st);
    no_cr(out), no_cr(err);
    check("job-streams", r && !strcmp(out, "to out\n") && !strcmp(err, "to err\n") && st.code == 3, "r=%d out=%s err=%s code=%u",
          r, out, err, st.code);
    glos_close(j);

    /* Its standard input from the app: a line at a time, then its end. */
    out[0] = err[0] = 0;
    j = glos_job_run(TOOL("echo"), 0, 0, GLOS_RUN_HIDDEN, GLOS_RUNF_STDIN, 0);
    r = glos_job_write(j, "one\n", 4);
    ok = r == 4 && job_take(j, out, sizeof out, err, sizeof err, "ONE", 60000, &st) && st.state != GLOS_JS_DONE;
    r = glos_job_write(j, "!two\r\nthr", 9);
    ok = ok && r == 9 && job_take(j, out, sizeof out, err, sizeof err, "!TWO", 30000, &st);
    r = glos_job_write(j, "ee\n", 3);
    e = glos_job_eof(j);
    ok = ok && r == 3 && e == 0 && job_take(j, out, sizeof out, err, sizeof err, 0, 30000, &st);
    no_cr(out), no_cr(err);
    check("job-stdin", ok && !strcmp(out, "ONE\n!TWO\nTHREE\nend 3\n") && !strcmp(err, "!TWO\n") && st.code == 3,
          "ok=%d out=%s err=%s code=%u", ok, out, err, st.code);
    glos_close(j);

    /* ... and a character at a time, through DOS's console calls. */
    out[0] = 0;
    j = glos_job_run(TOOL("chars"), 0, 0, GLOS_RUN_HIDDEN, GLOS_RUNF_STDIN, 0);
    r = glos_job_write(j, "xy.", 3);
    ok = job_take(j, out, sizeof out, 0, 0, 0, 60000, &st);
    no_cr(out);
    check("job-chars", r == 3 && ok && !strcmp(out, "<x><y>\n") && st.code == 2, "r=%d ok=%d out=%s code=%u", r, ok, out, st.code);
    glos_close(j);

    /* Ctrl+C and Ctrl+Break, half way through a long run. */
    out[0] = 0;
    j = glos_job_run(TOOL("stream 2000"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    ok = job_take(j, out, sizeof out, 0, 0, "line 5\r", 60000, &st);
    r = glos_job_signal(j, GLOS_SIGNAL_INT);
    t0 = glos_ticks();
    e = job_take(j, out, sizeof out, 0, 0, 0, 30000, &st);
    check("job-ctrl-c", ok && r == 0 && e && strstr(out, "interrupted") && st.code == 7 && !strstr(out, "line 400"),
          "ok=%d r=%d e=%d code=%u took=%u tail=%s", ok, r, e, st.code, glos_ticks() - t0, out + (strlen(out) > 30 ? strlen(out) - 30 : 0));
    glos_close(j);
    out[0] = 0;
    j = glos_job_run(TOOL("stream 2000"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    ok = job_take(j, out, sizeof out, 0, 0, "line 5\r", 60000, &st);
    r = glos_job_signal(j, GLOS_SIGNAL_BREAK);
    e = job_take(j, out, sizeof out, 0, 0, 0, 30000, &st);
    check("job-ctrl-break", ok && r == 0 && e && strstr(out, "interrupted") && st.code == 7, "ok=%d r=%d e=%d code=%u", ok, r, e,
          st.code);
    glos_close(j);

    /* Ended, whatever it is doing; and one that waits its turn behind another. */
    out[0] = 0;
    j = glos_job_run(TOOL("stream 100000"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    j2 = glos_job_run(TOOL("args behind"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    ok = job_take(j, out, sizeof out, 0, 0, "line 3\r", 60000, &st);
    e = glos_job_status(j2, &st2);
    ok = ok && e == 0 && st2.state == GLOS_JS_QUEUED && glos_job_signal(j2, GLOS_SIGNAL_INT) == GLOS_E_REFUSED;
    r = glos_job_signal(j, GLOS_SIGNAL_END);
    t0 = glos_ticks();
    e = job_take(j, out, sizeof out, 0, 0, 0, 30000, &st);
    check("job-end", ok && r == 0 && e && st.state == GLOS_JS_DONE && st.code != 0 && glos_ticks() - t0 < 15000,
          "ok=%d r=%d e=%d code=%u took=%u", ok, r, e, st.code, glos_ticks() - t0);
    out[0] = 0;
    e = job_take(j2, out, sizeof out, 0, 0, 0, 60000, &st2);
    no_cr(out);
    check("job-queue", e && !strcmp(out, "2 [args] [behind]\n") && glos_job_signal(j2, GLOS_SIGNAL_INT) == GLOS_E_REFUSED,
          "e=%d out=%s", e, out);
    glos_close(j);
    glos_close(j2);

    /* A command line longer than DOS passes: all of its arguments arrive. */
    {
        static char longcmd[1024], want[1024];
        int k, at = snprintf(longcmd, sizeof longcmd, "%s\\JOBTOOL.EXE args", home), w = snprintf(want, sizeof want, "61 [args]");
        for (k = 0; k < 60; k++) {
            at += snprintf(longcmd + at, sizeof longcmd - at, " arg%02d", k);
            w += snprintf(want + w, sizeof want - w, " [arg%02d]", k);
        }
        snprintf(want + w, sizeof want - w, "\n");
        out[0] = 0;
        j = glos_job_run(longcmd, 0, "JT=kept\0", GLOS_RUN_HIDDEN, 0, 0);
        r = job_take(j, out, sizeof out, 0, 0, 0, 60000, &st);
        no_cr(out);
        check("job-long", j && r && !strcmp(out, want) && st.code == 0, "j=%x err=%d r=%d len=%d code=%u out=%.60s", j, glos_error(),
              r, at, st.code, out);
        glos_close(j);
    }

    /* Files for its streams: its input from one, its output made and then added to, its error to a file of its
       own; output and error into one file; a file that isn't there. */
    {
        struct glos_job_run q;
        char in[100], o1[100], o2[100];
        snprintf(in, sizeof in, "%s\\JOBIN.TXT", home);
        snprintf(o1, sizeof o1, "%s\\JOBOUT.TXT", home);
        snprintf(o2, sizeof o2, "%s\\JOBERR.TXT", home);
        if ((f = fopen(in, "w")) != 0) {
            fputs("alpha\n!beta\n", f);
            fclose(f);
        }
        remove(o1), remove(o2);
        memset(&q, 0, sizeof q);
        q.command = (unsigned)TOOL("echo");
        q.in = (unsigned)in, q.out = (unsigned)o1, q.err = (unsigned)o2;
        out[0] = err[0] = 0;
        j = glos_job_start(&q);
        r = job_take(j, out, sizeof out, err, sizeof err, 0, 60000, &st);
        glos_close(j);
        ok = j && r && st.code == 2 && !out[0] && !err[0] && file_is(o1, "ALPHA\n!BETA\nend 2\n") && file_is(o2, "!BETA\n");
        memset(&q, 0, sizeof q);                        /* added to; and one file for both, in the job's folder */
        q.command = (unsigned)TOOL("both");
        q.dir = (unsigned)home;
        q.out = (unsigned)"JOBOUT.TXT", q.err = (unsigned)"jobout.txt";
        q.flags = GLOS_RUNF_APPEND_OUT;
        j = glos_job_start(&q);
        r = job_take(j, out, sizeof out, err, sizeof err, 0, 60000, &st);
        glos_close(j);
        check("job-files", ok && j && r && st.code == 3 && !out[0] && !err[0]
              && file_is(o1, "ALPHA\n!BETA\nend 2\nto out\nto err\n"), "ok=%d j=%x r=%d code=%u out=%s err=%s", ok, j, r,
              st.code, out, err);
        memset(&q, 0, sizeof q);
        q.command = (unsigned)TOOL("echo");
        q.in = (unsigned)"C:\\NOSUCH\\INPUT.TXT";
        j = glos_job_start(&q);
        r = job_take(j, out, sizeof out, 0, 0, 0, 60000, &st);
        glos_close(j);
        ok = j && r && st.code == 126;
        q.in = (unsigned)in;                            /* (a file and the app's writes both: no) */
        q.flags = GLOS_RUNF_STDIN;
        ok = ok && glos_job_start(&q) == 0 && glos_error() == GLOS_E_ARGUMENT;
        out[0] = 0;                                     /* (the console's handles are the stub's own again) */
        j = glos_job_run(TOOL("args back"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
        r = job_take(j, out, sizeof out, 0, 0, 0, 60000, &st);
        glos_close(j);
        check("job-files-none", ok && r && strstr(out, "[back]"), "ok=%d r=%d code=%u out=%s", ok, r, st.code, out);
        remove(in), remove(o1), remove(o2);
    }

    /* SYS: a running job among the programs, with who started it; ended by KILL. */
    {
        static struct glos_program progs[16];
        unsigned count = 0, i, mine = 0, by = 0, self = 0;
        out[0] = 0;
        j = glos_job_run(TOOL("stream 100000"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
        ok = job_take(j, out, sizeof out, 0, 0, "line 3\r", 60000, &st);
        r = glos_programs(progs, sizeof progs, &count);
        for (i = 0; i < count; i++) {
            if (progs[i].kind == GLOS_PROG_APP && !strcmp(progs[i].name, "APITEST.EXE"))
                self = progs[i].id;
            if (progs[i].kind == GLOS_PROG_JOB && progs[i].id == st.id)
                mine = 1, by = progs[i].by;
        }
        e = glos_sys_kill(GLOS_KILL_JOB, st.id);
        n = job_take(j, out, sizeof out, 0, 0, 0, 30000, &st);
        check("sys-kill-job", ok && r == 0 && mine && self && by == self && e == 0 && n && st.state == GLOS_JS_DONE,
              "ok=%d r=%d mine=%u by=%u self=%u e=%d n=%d code=%u", ok, r, mine, by, self, e, n, st.code);
        glos_close(j);
    }

    /* What is refused. */
    j = glos_job_run(TOOL("both"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    ok = j && glos_job_write(j, "x", 1) == -1 && glos_error() == GLOS_E_REFUSED && glos_job_eof(j) == -1
         && glos_job_read(j, 5, out, 10) == -1 && glos_error() == GLOS_E_ARGUMENT
         && glos_job_keys(j, keys, 1) == -1 && glos_error() == GLOS_E_REFUSED
         && glos_job_read(0x08000077u, GLOS_JOB_OUT, out, 10) == -1 && glos_error() == GLOS_E_HANDLE
         && glos_job_signal(j, 9) == GLOS_E_ARGUMENT;
    out[0] = 0;
    job_take(j, out, sizeof out, 0, 0, 0, 60000, &st);
    glos_close(j);
    ok = ok && glos_job_run(0, 0, 0, 0, 0, 0) == 0 && glos_error() == GLOS_E_ARGUMENT
         && glos_job_run("x", 0, 0, 9, 0, 0) == 0 && glos_error() == GLOS_E_ARGUMENT
         && glos_job_run("x", 0, 0, GLOS_RUN_WINDOW, GLOS_RUNF_STDIN, 0) == 0 && glos_error() == GLOS_E_ARGUMENT
         && glos_job_run("x", 0, 0, 0, 64, 0) == 0 && glos_error() == GLOS_E_ARGUMENT;
    memset(&bad, 0, sizeof bad);
    bad.size = 8;                                       /* (too small to say what to run) */
    ok = ok && glos_call(GLOS_JOB_RUN, &bad) == GLOS_E_ARGUMENT;
    check("job-refused", ok, "err=%d", glos_error());

    /* A program that isn't there: the job ends, with a code that says so. */
    out[0] = err[0] = 0;
    j = glos_job_run("C:\\NOSUCH\\PROGRAM.EXE now", 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    r = job_take(j, out, sizeof out, err, sizeof err, 0, 60000, &st);
    check("job-none", j && r && st.state == GLOS_JS_DONE && st.code == 126, "j=%x r=%d code=%u", j, r, st.code);
    glos_close(j);
    out[0] = 0;
    j = glos_job_run("NOSUCHPG one", 0, 0, GLOS_RUN_HIDDEN, 0, 0);     /* (nor on the PATH) */
    r = job_take(j, out, sizeof out, 0, 0, 0, 60000, &st);
    check("job-none-path", j && r && st.code == 126 && !out[0], "j=%x r=%d code=%u out=%s", j, r, st.code, out);
    glos_close(j);

    /* Nobody's: no handle; it runs. A handle closed while its job runs: the job runs on, and the next after it. */
    remove(hp("%s\\DET.TXT"));
    j = glos_job_run(hp("echo detached > %s\\DET.TXT"), 0, 0, GLOS_RUN_HIDDEN, GLOS_RUNF_DETACH, 0);
    e = glos_error();
    j2 = glos_job_run(TOOL("stream 20"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    r = glos_close(j2);
    out[0] = 0;
    j2 = glos_job_run(TOOL("args after"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    ok = job_take(j2, out, sizeof out, 0, 0, 0, 60000, &st);
    line[0] = 0;
    if ((f = fopen(hp("%s\\DET.TXT"), "r")) != 0) {
        if (!fgets(line, sizeof line, f))
            line[0] = 0;
        fclose(f);
    }
    remove(hp("%s\\DET.TXT"));
    check("job-detached", j == 0 && e == 0 && r == 0 && ok && strstr(out, "[after]") && !strncmp(line, "detached", 8),
          "j=%x e=%d r=%d ok=%d line=%s", j, e, r, ok, line);
    glos_close(j2);

    /* In the app's window: what it writes to the screen is read, its keys are typed. */
    out[0] = 0;
    j = glos_job_run(TOOL("chars"), 0, 0, GLOS_RUN_WINDOW, 0, 0);
    ok = j != 0;
    glos_sleep(1500);                                   /* (its program is up, waiting for a key) */
    r = glos_job_keys(j, keys, 3);
    e = job_take(j, out, sizeof out, 0, 0, 0, 60000, &st);
    no_cr(out);
    check("job-window", ok && r == 3 && e && strstr(out, "<a><b>") && st.code == 2, "j=%x err=%d r=%d e=%d out=%s code=%u", j,
          glos_error(), r, e, out, st.code);
    glos_close(j);

    /* 2.1: GLOS's shell as a job (GLOS_RUN_SHELL; docs/v1/shell.md, S2c). A line run with no terminal: what it
       writes as it is, errors apart, the session's end its exit code. A login at a terminal: the prompt, a
       command typed, the terminal's size changed, EXIT. A session ended by SIGNAL. What is refused. */
    out[0] = err[0] = 0;
    job_last = 99;
    j = glos_job_shell("echo from the shell&& dir C:\\NOSUCH.DIR", 0, 0);
    r = job_take(j, out, sizeof out, err, sizeof err, 0, 60000, &st);
    no_cr(out), no_cr(err);
    check("shell-line", j && r && !strncmp(out, "from the shell\n", 15) && strstr(err, "File not found") && st.state == GLOS_JS_DONE
          && st.code == 1, "j=%x err=%d r=%d state=%u code=%u out=%s err=%s", j, glos_error(), r, st.state, st.code, out, err);
    glos_close(j);
    /* (2.29) A shell with its starter's variables (RUN's env): set after the shell's own, one it has already
       (PATH) in its place; a name with no '=', an empty name, a control character, 512 bytes: refused. */
    {
        static char big[600];
        const char *bad[4];
        unsigned b;
        out[0] = err[0] = 0;
        j = glos_job_shell_env("echo [%GLOSTST%] [%PATH%]", 0, 0, 0, 0, "GLOSTST=two words\0PATH=C:\\X\0");
        r = job_take(j, out, sizeof out, err, sizeof err, 0, 60000, &st);
        no_cr(out);
        check("shell-env", j && r && !strcmp(out, "[two words] [C:\\X]\n") && st.code == 0, "j=%x err=%d r=%d code=%u "
              "out=%s", j, glos_error(), r, st.code, out);
        glos_close(j);
        memset(big, 'A', sizeof big - 2), memcpy(big, "BIG=", 4), big[sizeof big - 2] = big[sizeof big - 1] = 0;
        bad[0] = "NOEQUALS\0", bad[1] = "=VALUE\0", bad[2] = "A=line\nfeed\0", bad[3] = big;
        for (b = 0, n = 0; b < 4; b++) {        /* (each refused at once: its error read before the next call) */
            glos_handle h = glos_job_shell_env("echo x", 0, 0, 0, 0, bad[b]);
            n += h == 0 && glos_error() == GLOS_E_ARGUMENT;
            if (h)
                glos_close(h);
        }
        check("shell-env-refused", n == 4, "%d of 4 refused", n);
        out[0] = err[0] = 0;                    /* (job_take adds to what out has) */
        j = glos_job_shell_env("echo [started]", 0, 0, 0, 0, "");       /* (a lone NUL: no variables, started) */
        r = job_take(j, out, sizeof out, err, sizeof err, 0, 60000, &st);
        no_cr(out);
        check("shell-env-empty", j && r && !strcmp(out, "[started]\n") && st.code == 0, "j=%x err=%d r=%d out=%s", j,
              glos_error(), r, out);
        glos_close(j);
    }
    out[0] = 0;
    j = glos_job_shell(0, 80, 25);
    r = job_take(j, out, sizeof out, 0, 0, ">", 60000, &st);
    ok = j && r && st.state == GLOS_JS_RUNNING;
    n = glos_job_write(j, "ver\r", 4);
    r = job_take(j, out, sizeof out, 0, 0, "GLOS shell 1.0 (GLOS API 2." , 60000, &st);
    e = glos_job_size(j, 100, 30);
    check("shell-login", ok && n == 4 && r && e == 0, "j=%x err=%d ok=%d n=%d r=%d e=%d out=%.80s", j, glos_error(), ok, n, r, e, out);
    job_last = 99;
    n = glos_job_write(j, "exit\r", 5);
    r = job_take(j, out, sizeof out, 0, 0, 0, 60000, &st);
    for (t0 = glos_ticks(); job_last != GLOS_JS_DONE && glos_ticks() - t0 < 3000;)     /* (its end is told too) */
        if (glos_event(ev, sizeof ev, 100, 1u << GLOS_AREA_JOB) > 0 && je->ev.kind == GLOS_EV_JOB && je->ev.handle == j)
            job_last = je->state;
    check("shell-exit", n == 5 && r && st.state == GLOS_JS_DONE && st.code == 0 && job_last == GLOS_JS_DONE,
          "n=%d r=%d state=%u code=%u last=%u", n, r, st.state, st.code, job_last);
    glos_close(j);
    out[0] = 0;
    j = glos_job_shell(0, 80, 25);
    r = job_take(j, out, sizeof out, 0, 0, ">", 60000, &st);
    e = glos_job_signal(j, GLOS_SIGNAL_END);
    ok = glos_job_status(j, &st) == 0 && st.state == GLOS_JS_DONE && st.code == 255;
    check("shell-ended", j && r && e == 0 && ok && glos_job_size(j, 80, 25) == GLOS_E_REFUSED, "j=%x r=%d e=%d state=%u code=%u",
          j, r, e, st.state, st.code);
    glos_close(j);
    out[0] = 0;
    j = glos_job_run(TOOL("args x"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    e = glos_job_size(j, 80, 25);                       /* (a program's job has no terminal) */
    r = job_take(j, out, sizeof out, 0, 0, 0, 60000, &st);
    glos_close(j);
    ok = j && r && e == GLOS_E_REFUSED;
    {
        struct glos_job_run q;
        memset(&q, 0, sizeof q);
        q.how = GLOS_RUN_SHELL;                         /* a login with no terminal; a terminal with one side */
        ok = ok && glos_job_start(&q) == 0 && glos_error() == GLOS_E_ARGUMENT;
        q.cols = 80;
        ok = ok && glos_job_start(&q) == 0 && glos_error() == GLOS_E_ARGUMENT;
        q.rows = 25, q.flags = GLOS_RUNF_STDIN;         /* (a session's input is WRITE's as it is: no flags) */
        ok = ok && glos_job_start(&q) == 0 && glos_error() == GLOS_E_ARGUMENT;
    }
    check("shell-refused", ok, "j=%x r=%d e=%d err=%d", j, r, e, glos_error());

    end_cases();                                /* (2.40: "May we end?", last: a wrong YES ends GLOS) */

    snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
    com1(line);
    return fails > 90 ? 90 : fails;
}

/* AUDIO (step 10), under the agent with the desktop on and a sound card: a stream out and its properties, levels,
   the mixer (the master, the streams, the chip's channels and input), the devices. The tone is a triangle of
   a known peak, so levels can be checked against it. */
#define TONE_PEAK 16000

static void tone(short *out, unsigned frames, unsigned channels, unsigned *phase)
{
    unsigned i, c;
    for (i = 0; i < frames; i++) {
        unsigned p = (*phase)++ % 50;                   /* 441 Hz at 22050 */
        int v = p < 25 ? -TONE_PEAK + (int)p * (2 * TONE_PEAK / 25) : TONE_PEAK - (int)(p - 25) * (2 * TONE_PEAK / 25);
        for (c = 0; c < channels; c++)
            out[i * channels + c] = (short)v;
    }
}

/* The stream fed for ms milliseconds (its ring kept about half full), then left with what it has. */
static void feed(struct glos_audio_ring *r, unsigned ms, unsigned *phase)
{
    static short buf[2048];
    unsigned t0 = glos_ticks();
    while (glos_ticks() - t0 < ms) {
        while (r->write - r->read < r->bytes / 2) {
            unsigned frames = sizeof buf / 2 / r->channels;
            tone(buf, frames, r->channels, phase);
            glos_audio_write(r, buf, frames * r->channels * 2);
        }
        glos_sleep(10);
    }
}

static int near(unsigned v, unsigned want, unsigned slack) { return v + slack >= want && v <= want + slack; }

/* AUDIO for a program that is not an app (API 2.5; kernel/app/api2sess.c): no INIT here. A stream out opens and
   plays (beside the desktop, the program being a job with no window); the program takes the PC's own screen (a
   mode set: it is a full-screen session from there, and the card was the session's alone until 2.5) and the
   stream plays on; closed there, the card is the session's again, and a stream opened anew takes it back. The
   last one is left open: GLOS closes it at the program's end. (A stream runs short while a mode is set, the
   program not feeding it: what is asked is that it plays at its rate before and after.) */
static int sndsess_mode(void)
{
    struct glos_audio_ring *ring = 0;
    glos_handle s;
    unsigned id = 0, phase = 0;
    int before, after;
    char line[64];
    __dpmi_regs r;
    struct glos_version ver;

    memset(&ver, 0, sizeof ver);                /* 2.6: the desktop this runs beside is said (and the mixer) */
    ver.size = sizeof ver;
    check("sess-desktop", glos_version(&ver) == 0 && (ver.machine & GLOS_MACHINE_DESKTOP) && (ver.machine & GLOS_MACHINE_AUDIO),
          "machine=%x", ver.machine);
    s = glos_audio_out(22050, 2, 16384, &ring, &id);
    check("sess-open", s && GLOS_HANDLE_KIND(s) == GLOS_HK_STREAM && ring && ring->rate == 22050 && id
          && prop(s, GLOS_PROP_STREAM_ID) == (int)id && !glos_is_app(), "s=%x err=%d id=%u app=%d", s, glos_error(), id,
          glos_is_app());
    if (!s) {
        snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
        com1(line);
        return fails ? fails : 1;
    }
    feed(ring, 300, &phase);
    before = prop(s, GLOS_PROP_STREAM_POSITION);
    feed(ring, 700, &phase);
    after = prop(s, GLOS_PROP_STREAM_POSITION);
    check("sess-plays", after - before > 22050 * 7 / 10 * 6 / 10 && after - before < 22050 * 7 / 10 * 14 / 10,
          "frames=%d underruns=%u periods=%u", after - before, ring->underruns, ring->periods);

    memset(&r, 0, sizeof r);                    /* the PC's own screen: a session from here */
    r.x.ax = 0x0013;
    __dpmi_int(0x10, &r);
    feed(ring, 300, &phase);
    before = prop(s, GLOS_PROP_STREAM_POSITION);
    feed(ring, 1000, &phase);
    after = prop(s, GLOS_PROP_STREAM_POSITION);
    check("sess-full-plays", after - before > 22050 * 6 / 10 && after - before < 22050 * 14 / 10,
          "frames=%d underruns=%u periods=%u", after - before, ring->underruns, ring->periods);
    check("sess-volume", glos_set(s, GLOS_PROP_STREAM_VOLUME, 128) == 0 && prop(s, GLOS_PROP_STREAM_VOLUME) == 128, "err=%d",
          glos_error());
    check("sess-close", glos_close(s) == 0, "err=%d", glos_error());

    ring = 0, id = 0, phase = 0;                /* the card is the session's again; a stream anew takes it back */
    s = glos_audio_out(11025, 1, 8192, &ring, &id);
    check("sess-again", s && ring && ring->rate == 11025 && ring->channels == 1, "s=%x err=%d", s, glos_error());
    if (s) {
        feed(ring, 300, &phase);
        before = prop(s, GLOS_PROP_STREAM_POSITION);
        feed(ring, 700, &phase);
        after = prop(s, GLOS_PROP_STREAM_POSITION);
        check("sess-again-plays", after - before > 11025 * 7 / 10 * 6 / 10 && after - before < 11025 * 7 / 10 * 14 / 10,
              "frames=%d underruns=%u periods=%u", after - before, ring->underruns, ring->periods);
    }
    r.x.ax = 0x0003;                            /* (text again; the stream is left for GLOS to close) */
    __dpmi_int(0x10, &r);
    snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
    com1(line);
    return fails;
}

static int audio_mode(int loop)
{
    static struct glos_audio_stream streams[8];
    static struct glos_audio_channel chans[8];
    static struct glos_audio_device devs[8];        /* (the card out and in, and the MIDI ports) */
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev *e = (struct glos_ev *)ev;
    struct glos_audio_ring *ring = 0, *ring2 = 0;
    struct glos_audio_mixer m;
    glos_handle s, s2, more[8];
    unsigned id = 0, id2 = 0, phase = 0, phase2 = 0, l = 0, r = 0, ol = 0, orr = 0, count = 0, i, wave = 99;
    int v = 0, before, after, ok, n;
    char line[64];
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 98;

    s = glos_audio_out(22050, 2, 16384, &ring, &id);
    ok = s && GLOS_HANDLE_KIND(s) == GLOS_HK_STREAM && ring && ring->size == sizeof *ring && ring->rate == 22050
         && ring->channels == 2 && ring->bytes == 16384 && ring->ring >= sizeof *ring && ring->mixer_rate >= 8000 && id
         && prop(s, GLOS_PROP_STREAM_ID) == (int)id && prop(s, GLOS_PROP_STREAM_VOLUME) == 256
         && prop(s, GLOS_PROP_STREAM_BALANCE) == 0 && prop(s, GLOS_PROP_STREAM_POSITION) == 0;
    check("audio-open", ok, "s=%x err=%d id=%u mixer=%u", s, glos_error(), id, ring ? ring->mixer_rate : 0);
    if (!s) {                                           /* (no card: nothing more to try) */
        snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
        com1(line);
        return fails;
    }
    if (!machine_no()) {    /* The virtual Sound Blaster is a session's program's: an app, which has the mixer,
           finds no card at BLASTER's ports (a DSP reset there, and nothing to read). (N6g.6b: in a machine those are
           its machine's own virtual card's: not asked) */
        unsigned base = 0x220, got;
        const char *b = getenv("BLASTER"), *a = b ? strchr(b, 'A') : 0;
        if (a)
            base = (unsigned)strtoul(a + 1, 0, 16);
        outportb(base + 6, 1);
        for (i = 0; i < 8; i++)
            (void)inportb(base + 6);
        outportb(base + 6, 0);
        for (i = 0; i < 64; i++)
            (void)inportb(base + 0xE);
        got = inportb(base + 0xA);
        check("audio-no-blaster", got == 0xFF, "base=%x read=%02x", base, got);
    }

    /* Played: its position moves at its rate, nothing runs short, its level is the tone's, and the output's. */
    feed(ring, 300, &phase);
    before = prop(s, GLOS_PROP_STREAM_POSITION);
    feed(ring, 1000, &phase);
    after = prop(s, GLOS_PROP_STREAM_POSITION);
    glos_audio_levels(id, &l, &r);
    n = glos_audio_levels(0, &ol, &orr);
    ok = after - before > 22050 * 8 / 10 && after - before < 22050 * 12 / 10 && ring->underruns == 0
         && near(l, TONE_PEAK, 1500) && near(r, TONE_PEAK, 1500) && n == 0 && near(ol, TONE_PEAK, 1500) && near(orr, TONE_PEAK, 1500);
    check("audio-plays", ok, "frames=%d underruns=%u level=%u,%u out=%u,%u periods=%u", after - before, ring->underruns, l, r, ol,
          orr, ring->periods);

    /* Its volume, its balance, its mute. */
    glos_set(s, GLOS_PROP_STREAM_VOLUME, 128);
    feed(ring, 250, &phase);
    glos_audio_levels(id, &l, &r);
    ok = near(l, TONE_PEAK / 2, 1000) && near(r, TONE_PEAK / 2, 1000);
    glos_set(s, GLOS_PROP_STREAM_BALANCE, 256);
    feed(ring, 250, &phase);
    glos_audio_levels(id, &ol, &orr);
    ok = ok && ol < 200 && near(orr, TONE_PEAK / 2, 1000);
    glos_set(s, GLOS_PROP_STREAM_BALANCE, -128);
    feed(ring, 250, &phase);
    glos_audio_levels(id, &ol, &orr);
    ok = ok && near(ol, TONE_PEAK / 2, 1000) && near(orr, TONE_PEAK / 4, 800);
    check("audio-volume", ok, "half=%u,%u left-half=%u,%u", l, r, ol, orr);
    glos_set(s, GLOS_PROP_STREAM_BALANCE, 0);
    glos_set(s, GLOS_PROP_STREAM_VOLUME, 256);
    glos_set(s, GLOS_PROP_STREAM_MUTE, 1);
    before = prop(s, GLOS_PROP_STREAM_POSITION);
    feed(ring, 250, &phase);
    glos_audio_levels(id, &l, &r);
    after = prop(s, GLOS_PROP_STREAM_POSITION);
    ok = l == 0 && r == 0 && after - before > 3000 && prop(s, GLOS_PROP_STREAM_MUTE) == 1;        /* (silent, and still used up) */
    glos_set(s, GLOS_PROP_STREAM_MUTE, 0);
    check("audio-mute", ok, "level=%u,%u frames=%d", l, r, after - before);

    /* Paused: it stands still, and what it has waits. */
    feed(ring, 100, &phase);
    glos_set(s, GLOS_PROP_STREAM_PAUSED, 1);
    glos_sleep(50);
    before = prop(s, GLOS_PROP_STREAM_POSITION);
    v = prop(s, GLOS_PROP_STREAM_QUEUED);
    glos_sleep(300);
    after = prop(s, GLOS_PROP_STREAM_POSITION);
    glos_audio_levels(id, &l, &r);
    ok = after == before && prop(s, GLOS_PROP_STREAM_QUEUED) == v && v > 0 && l == 0 && ring->underruns == 0;
    glos_set(s, GLOS_PROP_STREAM_PAUSED, 0);
    feed(ring, 200, &phase);
    check("audio-pause", ok && prop(s, GLOS_PROP_STREAM_POSITION) > after + 2000, "held=%d queued=%d then=%d", after - before, v,
          prop(s, GLOS_PROP_STREAM_POSITION) - after);

    /* NOTIFY: told when it has little left, once. */
    while (glos_event(ev, sizeof ev, 0, 0) > 0) ;
    feed(ring, 100, &phase);
    glos_set(s, GLOS_PROP_STREAM_NOTIFY, 4096);
    n = await(GLOS_EV_AUDIO, s, ev, 3000);
    v = prop(s, GLOS_PROP_STREAM_QUEUED);
    ok = n > 0 && e->handle == s && v < 4096 && glos_event(ev, sizeof ev, 300, 1u << GLOS_AREA_AUDIO) == 0;
    glos_set(s, GLOS_PROP_STREAM_NOTIFY, 0);
    check("audio-notify", ok, "n=%d queued=%d", n, v);

    /* The master (this program is one of GLOS's own): half, mute, back. */
    memset(&m, 0, sizeof m);
    m.what = GLOS_MIXER_MASTER;
    n = glos_mixer(&m);
    ok = n == 0 && m.volume == 100 && m.mute == 0;
    m.what = GLOS_MIXER_MASTER_SET, m.volume = 50, m.mute = -1;
    n = glos_mixer(&m);
    feed(ring, 300, &phase);
    glos_audio_levels(id, &l, &r);
    glos_audio_levels(0, &ol, &orr);
    ok = ok && n == 0 && near(l, TONE_PEAK, 1500) && near(ol, TONE_PEAK / 2, 1000);
    m.what = GLOS_MIXER_MASTER_SET, m.volume = -1, m.mute = 1;
    glos_mixer(&m);
    feed(ring, 300, &phase);
    glos_audio_levels(0, &i, &count);
    ok = ok && i == 0 && count == 0;
    m.what = GLOS_MIXER_MASTER;
    glos_mixer(&m);
    ok = ok && m.volume == 50 && m.mute == 1;
    m.what = GLOS_MIXER_MASTER_SET, m.volume = 100, m.mute = 0;
    glos_mixer(&m);
    m.what = GLOS_MIXER_MASTER_SET, m.volume = 101, m.mute = 0;
    check("audio-master", ok && glos_mixer(&m) == GLOS_E_ARGUMENT, "n=%d stream=%u out=%u muted=%u vol=%d mute=%d", n, l, ol, i,
          m.volume, m.mute);

    /* A second stream of another rate and shape beside it; the mixer lists both and sets one. */
    s2 = glos_audio_out(11025, 1, 8192, &ring2, &id2);
    feed(ring, 100, &phase);                            /* (it ran dry for NOTIFY: full again before the count is taken) */
    before = (int)ring->underruns;
    for (i = 0; i < 40; i++) {
        feed(ring, 15, &phase);
        feed(ring2, 15, &phase2);
    }
    memset(&m, 0, sizeof m);
    m.what = GLOS_MIXER_STREAMS, m.buffer = (unsigned)streams, m.room = sizeof streams;
    n = glos_mixer(&m);
    ok = s2 && n == 0 && m.count == 2 && (int)ring->underruns == before && ring2->underruns == 0;
    for (i = 0; i < m.count; i++)
        ok = ok && streams[i].size == sizeof streams[0] && (streams[i].id == id || streams[i].id == id2)
             && streams[i].rate == (streams[i].id == id ? 22050u : 11025u) && streams[i].channels == (streams[i].id == id ? 2u : 1u)
             && streams[i].volume == 256 && streams[i].left > 1000;
    m.what = GLOS_MIXER_STREAM_SET, m.id = id2, m.volume = 64, m.balance = -1000, m.mute = -1;
    n = glos_mixer(&m);
    ok = ok && n == 0 && prop(s2, GLOS_PROP_STREAM_VOLUME) == 64 && prop(s2, GLOS_PROP_STREAM_BALANCE) == 0;
    m.id = 9999;
    check("audio-streams", ok && glos_mixer(&m) == GLOS_E_NOT_FOUND, "s2=%x n=%d count=%u under=%u,%u", s2, n, m.count,
          ring->underruns - (unsigned)before, ring2 ? ring2->underruns : 99);
    glos_close(s2);

    /* The chip's own channels and the input recorded. */
    memset(&m, 0, sizeof m);
    m.what = GLOS_MIXER_CHANNELS, m.buffer = (unsigned)chans, m.room = sizeof chans;
    n = glos_mixer(&m);
    for (i = 0; i < m.count; i++)
        if (chans[i].id == GLOS_CHANNEL_WAVE && !strcmp(chans[i].name, "Wave"))
            wave = i;
    ok = n == 0 && m.count >= 3 && wave < m.count && chans[wave].left <= 255;
    count = m.count;
    m.what = GLOS_MIXER_CHANNEL_SET, m.id = GLOS_CHANNEL_WAVE, m.volume = 128, m.balance = 64, m.mute = -1;
    n = glos_mixer(&m);
    ok = ok && n == 0 && near((unsigned)m.volume, 128, 9) && near((unsigned)m.balance, 64, 9);
    l = (unsigned)m.volume, r = (unsigned)m.balance;
    m.what = GLOS_MIXER_CHANNEL_SET, m.id = GLOS_CHANNEL_WAVE, m.volume = (int)chans[wave < 8 ? wave : 0].left,
        m.balance = (int)chans[wave < 8 ? wave : 0].right, m.mute = -1;
    glos_mixer(&m);                                     /* (as it was) */
    m.what = GLOS_MIXER_INPUT_SET, m.id = GLOS_INPUT_LINE;
    n = glos_mixer(&m);
    m.what = GLOS_MIXER_INPUT, m.id = 99;
    v = glos_mixer(&m);
    ok = ok && n == 0 && v == 0 && m.id == GLOS_INPUT_LINE;
    m.what = GLOS_MIXER_CHANNEL_SET, m.id = 17, m.volume = 1, m.balance = 1, m.mute = 0;
    check("audio-chip", ok && glos_mixer(&m) == GLOS_E_ARGUMENT, "n=%d channels=%u wave=%u set=%u,%u input=%u", n, count, wave, l, r,
          m.id);

    /* The devices. */
    n = glos_audio_devices(devs, sizeof devs, &count);
    ok = n == 0 && count >= 1 && count <= 7 && devs[0].size == sizeof devs[0] && devs[0].kind == GLOS_AUDIO_DEV_OUT && devs[0].name[0]
         && devs[0].rate == ring->mixer_rate && devs[0].streams == 1;
    check("audio-devices", ok, "n=%d count=%u name=%s rate=%u streams=%u", n, count, devs[0].name, devs[0].rate, devs[0].streams);

    /* Recording: a stream in fills at its rate; told when it has a block; what is not read is lost; its level.
       With the input set to what the card plays (argument "loop": a card that can, and a real one), the tone
       played is the tone recorded. */
    {
        static short rec[8192];
        struct glos_audio_ring *in = 0;
        unsigned in_id = 0, got = 0, peak = 0, k;
        glos_handle si = glos_audio_in(11025, 1, 8192, &in, &in_id);
        if (!si && glos_error() == GLOS_E_NO_AUDIO) {
            check("audio-in", !loop, "(the card can't record beside playing)");
        } else {
            memset(&m, 0, sizeof m);
            m.what = GLOS_MIXER_INPUT_SET, m.id = GLOS_INPUT_MIX;
            glos_mixer(&m);
            while (glos_event(ev, sizeof ev, 0, 0) > 0) ;
            glos_set(si, GLOS_PROP_STREAM_NOTIFY, 2048);
            feed(ring, 600, &phase);                    /* (the tone plays meanwhile) */
            n = await(GLOS_EV_AUDIO, si, ev, 2000);
            while (glos_audio_read(in, rec, sizeof rec) != 0) ;         /* (emptied: a full ring takes no more) */
            before = prop(si, GLOS_PROP_STREAM_POSITION);
            for (count = 0; count < 5; count++) {       /* half a second, read as it comes */
                feed(ring, 100, &phase);
                while ((k = glos_audio_read(in, rec, sizeof rec)) != 0) {
                    for (i = 0; i < k / 2; i++)
                        if ((unsigned)abs(rec[i]) > peak)
                            peak = (unsigned)abs(rec[i]);
                    got += k;
                }
            }
            after = prop(si, GLOS_PROP_STREAM_POSITION);
            glos_audio_levels(GLOS_LEVELS_INPUT, &l, &r);
            ok = si && in && in->rate == 11025 && in->channels == 1 && n > 0 && after - before > 11025 * 4 / 10
                 && after - before < 11025 * 7 / 10 && got >= 2048 && prop(si, GLOS_PROP_STREAM_QUEUED) < 2048
                 && glos_get(si, GLOS_PROP_STREAM_VOLUME, &v) == GLOS_E_PROPERTY
                 && glos_set(si, GLOS_PROP_STREAM_PAUSED, 1) == GLOS_E_PROPERTY && (!loop || peak > 1500);
            check("audio-in", ok, "si=%x err=%d n=%d frames=%d read=%u peak=%u level=%u,%u%s", si, glos_error(), n, after - before,
                  got, peak, l, r, loop ? " loop" : "");
            feed(ring, 1200, &phase);                   /* nobody reads: the ring fills, and the rest is lost */
            k = in->underruns, v = prop(si, GLOS_PROP_STREAM_QUEUED);  /* (the ring is gone with the stream) */
            ok = k > 0 && v > 8192 - 64
                 && glos_audio_devices(devs, sizeof devs, &count) == 0 && count >= 2 && devs[1].kind == GLOS_AUDIO_DEV_IN
                 && devs[1].streams == 1 && glos_close(si) == 0 && glos_audio_levels(in_id, &l, &r) == GLOS_E_NOT_FOUND
                 && glos_audio_levels(GLOS_LEVELS_INPUT, &l, &r) == 0 && l == 0;
            check("audio-in-lost", ok, "lost=%u queued=%d devices=%u", k, v, count);
        }
    }

    /* What is refused; as many streams as there are; closed. */
    ok = glos_audio_out(100, 2, 16384, 0, 0) == 0 && glos_error() == GLOS_E_ARGUMENT
         && glos_audio_out(22050, 3, 16384, 0, 0) == 0 && glos_audio_out(22050, 2, 5000, 0, 0) == 0 && glos_error() == GLOS_E_ARGUMENT
         && glos_set(s, GLOS_PROP_STREAM_VOLUME, 257) == GLOS_E_ARGUMENT && glos_set(s, GLOS_PROP_STREAM_BALANCE, -300) == GLOS_E_ARGUMENT
         && glos_set(s, GLOS_PROP_STREAM_POSITION, 1) == GLOS_E_PROPERTY && glos_audio_levels(9999, &l, &r) == GLOS_E_NOT_FOUND;
    for (i = 0; i < 7; i++)
        ok = ok && (more[i] = glos_audio_out(8000, 1, 4096, 0, 0)) != 0;
    ok = ok && glos_audio_out(8000, 1, 4096, 0, 0) == 0 && glos_error() == GLOS_E_MEMORY;
    for (i = 0; i < 7; i++)
        ok = ok && glos_close(more[i]) == 0;
    ok = ok && glos_close(s) == 0 && glos_get(s, GLOS_PROP_STREAM_VOLUME, &v) == GLOS_E_HANDLE
         && glos_audio_devices(devs, sizeof devs, &count) == 0 && devs[0].streams == 0;
    check("audio-refused", ok, "err=%d streams=%u", glos_error(), devs[0].streams);

    snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
    com1(line);
    return fails > 90 ? 90 : fails;
}

/* APITEST midi [mpu]: API 2.0's MIDI ports (phase B step 10), under the agent with the desktop on and a sound
   card. The FM port: the devices, what is refused, notes at their times (an A, then an E: the recording has
   them), the queue full and flushed; then a C again and again for 12 seconds, sent a little ahead, which becomes
   a G once the app has stood still for a second or more (a session had the machine: the test starts one, whose
   program plays the FM chip itself). With "mpu": the MPU-401's port out and in. */
static struct glos_midi_msg midi_m[600];

static void midi_note(struct glos_midi_msg *m, unsigned on, unsigned off, unsigned key)
{
    m[0].time = on, m[0].status = 0x90, m[0].data1 = (unsigned char)key, m[0].data2 = 127, m[0].pad = 0;
    m[1].time = off, m[1].status = 0x80, m[1].data1 = (unsigned char)key, m[1].data2 = 0, m[1].pad = 0;
}

static int midi_mode(int mpu)
{
    static struct glos_audio_device devs[8];
    static const unsigned char gm_on[] = { 0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7 };
    unsigned char ev[GLOS_EV_MAX];
    struct glos_midi_msg *m = midi_m;
    glos_handle fm, out, in;
    unsigned count = 0, taken = 0, queued = 0, i, t, fm_at = 99, mpu_out = 99, mpu_in = 99, last, key = 72, stood = 0;
    int ok, r, r2;
    char line[64];
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 98;

    r = glos_audio_devices(devs, sizeof devs, &count);
    for (i = 0; i < count; i++) {
        if (devs[i].kind == GLOS_AUDIO_DEV_MIDI_OUT && devs[i].rate == GLOS_MIDI_PORT_FM)
            fm_at = i;
        if (devs[i].kind == GLOS_AUDIO_DEV_MIDI_OUT && devs[i].rate == GLOS_MIDI_PORT_MPU)
            mpu_out = i;
        if (devs[i].kind == GLOS_AUDIO_DEV_MIDI_IN && devs[i].rate == GLOS_MIDI_PORT_MPU)
            mpu_in = i;
    }
    ok = r == 0 && fm_at != 99 && !strncmp(devs[fm_at].name, "opl", 3) && devs[fm_at].streams == 0
         && (!mpu || (mpu_out != 99 && mpu_in != 99 && !strcmp(devs[mpu_out].name, "mpu401")));
    check("midi-devices", ok, "r=%d count=%u fm=%s mpu=%u,%u", r, count, fm_at != 99 ? devs[fm_at].name : "-", mpu_out, mpu_in);

    fm = glos_midi_out(GLOS_MIDI_PORT_FM);
    ok = fm && GLOS_HANDLE_KIND(fm) == GLOS_HK_MIDI && glos_midi_out(GLOS_MIDI_PORT_FM) == 0 && glos_error() == GLOS_E_REFUSED
         && glos_audio_devices(devs, sizeof devs, &count) == 0 && devs[fm_at].streams == 1;
    check("midi-open", ok, "fm=%x err=%d", fm, glos_error());
    if (!fm) {
        snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
        com1(line);
        return fails;
    }

    /* Refused: a port there isn't, the FM chip as a port in, bytes as they are to it, a message that is none
       (those before it are taken), another handle's kind. */
    m[0].time = 0, m[0].status = 0xC0, m[0].data1 = 73, m[0].data2 = 0;         /* (a flute, for all that follows) */
    m[1].time = 0, m[1].status = 0xF8, m[1].data1 = 0, m[1].data2 = 0;
    m[2].time = 0, m[2].status = 0xC0, m[2].data1 = 1, m[2].data2 = 0;
    r = glos_midi_send(fm, m, 3, &taken, &queued);
    ok = glos_midi_out(7) == 0 && glos_error() == GLOS_E_NOT_FOUND && glos_midi_in(GLOS_MIDI_PORT_FM) == 0
         && glos_error() == GLOS_E_NOT_FOUND && glos_midi_raw(fm, gm_on, sizeof gm_on) == GLOS_E_REFUSED
         && r == GLOS_E_ARGUMENT && taken == 1 && glos_midi_send(0x12345678, m, 1, 0, 0) == GLOS_E_HANDLE;
    check("midi-refused", ok, "err=%d r=%d taken=%u", glos_error(), r, taken);

    /* Notes at their times: a short one first (86Box's first FM note after power-on is faint), then an A for a
       second and a half, then an E: all sent at once, played by GLOS while the app sleeps. Sent out of order:
       GLOS sorts them. */
    t = glos_ticks();
    midi_note(m + 0, t + 3300, t + 4800, 76);
    midi_note(m + 2, t + 1500, t + 3000, 69);
    midi_note(m + 4, t + 100, t + 900, 57);
    r = glos_midi_send(fm, m, 6, &taken, &queued);
    ok = r == 0 && taken == 6 && queued == 6;
    glos_sleep(2000);
    r = glos_midi_send(fm, m, 0, &taken, &i);           /* (nothing sent: how many wait) */
    ok = ok && r == 0 && i == 3;
    glos_sleep(3200);
    r2 = glos_midi_send(fm, m, 0, &taken, &last);
    ok = ok && r2 == 0 && last == 0;
    check("midi-timed", ok, "r=%d taken=%u queued=%u then=%u at-end=%u", r, taken, queued, i, last);

    /* The queue: full at GLOS_MIDI_QUEUE; flushed, nothing waits (and nothing of it is heard). */
    t = glos_ticks();
    for (i = 0; i < 300; i++)
        midi_note(m + 2 * i, t + 60000 + i, t + 60500 + i, 40 + i % 40);
    r = glos_midi_send(fm, m, 600, &taken, &queued);
    ok = r == 0 && taken == GLOS_MIDI_QUEUE && queued == GLOS_MIDI_QUEUE;
    midi_note(m, 0, t + 60000, 100);                    /* (one more isn't taken) */
    r = glos_midi_send(fm, m, 1, &taken, &i);
    ok = ok && r == 0 && taken == 0 && glos_midi_flush(fm) == 0 && glos_midi_send(fm, m, 0, 0, &i) == 0 && i == 0;
    check("midi-queue", ok, "r=%d taken=%u queued=%u after-flush=%u", r, taken, queued, i);

    /* The MPU-401: notes and a system exclusive message out (nothing is heard: nothing is plugged in); its port
       in gives no event with nothing playing into it; both closed. */
    if (mpu) {
        out = glos_midi_out(GLOS_MIDI_PORT_MPU);
        in = glos_midi_in(GLOS_MIDI_PORT_MPU);
        ok = out && in && out != in && glos_midi_in(GLOS_MIDI_PORT_MPU) == 0 && glos_error() == GLOS_E_REFUSED
             && glos_midi_raw(out, gm_on, sizeof gm_on) == 0;
        t = glos_ticks();
        for (i = 0; i < 20; i++)
            midi_note(m + 2 * i, t + 50 + 20 * i, t + 60 + 20 * i, 60 + i);
        r = glos_midi_send(out, m, 40, &taken, &queued);
        ok = ok && r == 0 && taken == 40 && glos_midi_send(in, m, 1, 0, 0) == GLOS_E_ARGUMENT;
        glos_sleep(1000);
        r2 = glos_midi_send(out, m, 0, 0, &last);
        ok = ok && r2 == 0 && last == 0 && glos_event(ev, sizeof ev, 0, 1u << GLOS_AREA_AUDIO) == 0 && glos_close(out) == 0 && glos_close(in) == 0
             && glos_midi_flush(out) == GLOS_E_HANDLE;
        check("midi-mpu", ok, "out=%x in=%x err=%d r=%d taken=%u left=%u", out, in, glos_error(), r, taken, last);
    }

    /* A player: a C every half second, each sent 300 ms ahead, for 12 seconds. A session meanwhile takes the
       chip: what waited is dropped, and after it the port plays again (a G from then on). */
    com1("HX-APITEST midi-player\r\n");
    t = last = glos_ticks();
    for (i = 0; i < 24; i++) {
        unsigned now;
        midi_note(m, t + 500 * i + 300, t + 500 * i + 700, key);
        r = glos_midi_send(fm, m, 2, &taken, 0);
        while ((int)((now = glos_ticks()) - (t + 500 * (i + 1))) < 0) {
            if (now - last >= 1000) {                   /* (stood still: a session had the machine) */
                stood++, key = 79;
                t += now - last;
            }
            last = now;
            glos_sleep(20);
        }
    }
    glos_sleep(800);
    ok = glos_close(fm) == 0 && glos_midi_flush(fm) == GLOS_E_HANDLE && glos_audio_devices(devs, sizeof devs, &count) == 0
         && devs[fm_at].streams == 0;
    check("midi-player", ok, "stood=%u err=%d", stood, glos_error());

    snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d stood=%u\r\n", pass, fails, stood);
    com1(line);
    return fails > 90 ? 90 : fails;
}

/* APITEST net HOST ECHO CLOSED PORT: API 2.0's NET (phase B step 11), under the agent with a network. HOST is
   the test's host as the PC sees it (dotted), ECHO a port there that echoes, CLOSED one where nothing listens,
   PORT the port this PC listens on, which the test reaches from outside. The network's state; a name; a
   connection out, echoed through; what is refused; events; then a server: the test's host connects to PORT (told
   when by lines on COM1) once, then twice at once, then once more for a connection nobody takes. Then 2.9's:
   the PC's own ports from the PC itself (127.0.0.1, its own address), and a port of its programs alone
   (PORT + 1, which the test's host tries too, in vain). */
static unsigned char net_buf[8192], net_back[8192];

static int net_all(glos_handle h, const unsigned char *b, unsigned n)        /* all of it sent: 1 */
{
    unsigned done = 0;
    while (done < n) {
        int k = glos_net_send(h, b + done, n - done, 20000);
        if (k <= 0)
            return 0;
        done += (unsigned)k;
    }
    return 1;
}

static int net_line(glos_handle h, char *line, unsigned room)   /* what comes within 10 s, as text: its length */
{
    unsigned state = 0;
    int n = glos_net_receive(h, line, room - 1, 10000, &state);
    line[n > 0 ? n : 0] = 0;
    return n;
}

/* `total` bytes from one end of a connection to the other and back again, both ends this program's: 0 if they
   came back as they were sent, or where it went wrong. */
static int net_round(glos_handle a, glos_handle b, unsigned total)
{
    unsigned sent = 0, mid = 0, got = 0, i, state = 0, turns = 0;
    int n;
    while (got < total) {
        if (++turns > 6000)
            return 9;
        if (sent < total) {                     /* a's bytes out: what there is room for */
            unsigned k = total - sent < sizeof net_buf ? total - sent : sizeof net_buf;
            for (i = 0; i < k; i++)
                net_buf[i] = (unsigned char)((sent + i) * 11 + ((sent + i) >> 7));
            if ((n = glos_net_send(a, net_buf, k, 0)) < 0)
                return 1;
            sent += (unsigned)n;
        }
        n = glos_net_receive(b, net_back, sizeof net_back, 5, &state);  /* b's end: straight back */
        if (n < 0)
            return 2;
        if (n > 0 && !net_all(b, net_back, (unsigned)n))
            return 3;
        mid += n > 0 ? (unsigned)n : 0;
        n = glos_net_receive(a, net_back, sizeof net_back, 5, &state);
        if (n < 0)
            return 4;
        for (i = 0; n > 0 && i < (unsigned)n; i++)
            if (net_back[i] != (unsigned char)((got + i) * 11 + ((got + i) >> 7)))
                return 5;
        got += n > 0 ? (unsigned)n : 0;
    }
    return mid == total ? 0 : 6;
}

static int net_mode(int argc, char **argv)
{
    static struct glos_net_if nif[2];
    static struct glos_sys_netif nfs[2], nfs_base;
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev_net *e = (struct glos_ev_net *)ev;
    glos_handle c, c2, l, s, s2;
    unsigned host = 0, echo, closed, port, count = 0, state = 0, addr = 0, from = 0, i, sent, got, bad, x = 0;
    int ok, r, n, v = 0;
    char line[96], text[64];
    if (argc < 6 || glos_init("API test", "apitest", "Tests") != 0)
        return 98;
    echo = (unsigned)atoi(argv[3]), closed = (unsigned)atoi(argv[4]), port = (unsigned)atoi(argv[5]);

    /* The network's state: one interface, up, its address from DHCP. */
    r = glos_net_state(nif, sizeof nif, &count);
    ok = r == 0 && count == 1 && nif[0].size == sizeof nif[0] && nif[0].kind == GLOS_NETIF_ETHERNET
         && (nif[0].flags & (GLOS_NETIF_UP | GLOS_NETIF_DHCP)) == (GLOS_NETIF_UP | GLOS_NETIF_DHCP) && nif[0].address
         && nif[0].mask && nif[0].gateway && nif[0].dns[0] && nif[0].lease && nif[0].lease_left <= nif[0].lease
         && nif[0].lease_left && nif[0].card[0] && nif[0].host[0] && nif[0].rx_frames && nif[0].tx_frames
         && (nif[0].mac[0] | nif[0].mac[1] | nif[0].mac[2] | nif[0].mac[3] | nif[0].mac[4] | nif[0].mac[5])
         && glos_net_state(nif, 8, &count) == GLOS_E_ROOM && count == 0;
    check("net-state", ok, "r=%d card=%s host=%s flags=%x ip=%08x gw=%08x dns=%08x lease=%u left=%u rx=%u tx=%u", r, nif[0].card,
          nif[0].host, nif[0].flags, nif[0].address, nif[0].gateway, nif[0].dns[0], nif[0].lease, nif[0].lease_left,
          nif[0].rx_frames, nif[0].tx_frames);
    ok = netifs(nfs, &count, &nif[0], 0, 0);    /* (2.33: SYS STAT's NETIFS, the card's, as NET STATE has it) */
    check("net-netifs", ok, "count=%u up=%u rx=%u/%uB tx=%u/%uB io=%x irq=%u speed=%u", count, nfs[0].up, nfs[0].rx_frames,
          nfs[0].rx_bytes, nfs[0].tx_frames, nfs[0].tx_bytes, nfs[0].io, nfs[0].irq, nfs[0].speed);
    nfs_base = nfs[0];
    devlist_case(1);                            /* (2.33: ... and its device) */

    /* A name: a dotted address is taken as it is; an empty one is refused; one that can't be is no name (or,
       with no name server to say so, no answer). */
    r = glos_net_resolve(argv[2], 5000, &host);
    n = glos_net_resolve("no-such-host.invalid", 4000, &x);
    ok = r == 0 && host && glos_net_resolve("", 1000, &x) == GLOS_E_ARGUMENT && (n == GLOS_E_NET_NAME || n == GLOS_E_NET_TIMEOUT);
    check("net-resolve", ok, "r=%d host=%08x invalid=%d", r, host, n);

    /* A connection out: open, its properties; 100,000 bytes echoed through it, the same bytes back. */
    c = glos_net_connect(host, echo, 10000, 0);
    ok = c && GLOS_HANDLE_KIND(c) == GLOS_HK_CONNECTION && prop(c, GLOS_PROP_NET_STATE) == GLOS_NETS_OPEN
         && prop(c, GLOS_PROP_NET_ADDRESS) == (int)host && prop(c, GLOS_PROP_NET_PORT) == (int)echo
         && prop(c, GLOS_PROP_NET_ROOM) == 16384 && prop(c, GLOS_PROP_NET_WAITING) == 0 && prop(c, GLOS_PROP_NET_RESET) == 0;
    check("net-connect", ok, "c=%x err=%d state=%d", c, glos_error(), prop(c, GLOS_PROP_NET_STATE));
    for (sent = got = bad = 0; c && got < 100000 && !bad; ) {
        if (sent < 100000) {
            unsigned k = 100000 - sent < sizeof net_buf ? 100000 - sent : sizeof net_buf;
            for (i = 0; i < k; i++)
                net_buf[i] = (unsigned char)((sent + i) * 7 + ((sent + i) >> 8));
            n = glos_net_send(c, net_buf, k, 0);       /* (what there is room for: the rest next time round) */
            if (n < 0)
                bad = 1;
            else
                sent += (unsigned)n;
        }
        n = glos_net_receive(c, net_back, sizeof net_back, sent < 100000 ? 10 : 10000, &state);
        if (n < 0 || (n == 0 && sent == 100000))
            bad = 2;
        for (i = 0; n > 0 && i < (unsigned)n; i++)
            if (net_back[i] != (unsigned char)((got + i) * 7 + ((got + i) >> 8)))
                bad = 3;
        got += n > 0 ? (unsigned)n : 0;
    }
    check("net-echo", c && !bad && got == 100000, "sent=%u got=%u bad=%u state=%u", sent, got, bad, state);
    ok = netifs(nfs, &count, &nif[0], &nfs_base, 100000);       /* (2.33: those bytes counted each way) */
    check("net-netifs-bytes", ok, "count=%u rx=+%uB tx=+%uB", count, nfs[0].rx_bytes - nfs_base.rx_bytes,
          nfs[0].tx_bytes - nfs_base.tx_bytes);

    /* Refused: a port nothing listens on; port 0; a handle that is none, or another kind's; a property a
       connection hasn't. Closed with its RESET set: gone at once. */
    c2 = glos_net_connect(host, closed, 10000, 0);
    r = glos_error();
    ok = !c2 && r == GLOS_E_NET_REFUSED && !glos_net_connect(host, 0, 1000, 0) && glos_error() == GLOS_E_ARGUMENT
         && glos_net_send(0x12345678, "x", 1, 0) == -GLOS_E_HANDLE && glos_net_receive(0, net_back, 1, 0, 0) == -GLOS_E_HANDLE
         && glos_set(c, GLOS_PROP_NET_STATE, 1) == GLOS_E_PROPERTY && glos_set(c, GLOS_PROP_NET_RESET, 2) == GLOS_E_ARGUMENT
         && glos_set(c, GLOS_PROP_NET_RESET, 1) == 0 && prop(c, GLOS_PROP_NET_RESET) == 1 && glos_close(c) == 0
         && glos_get(c, GLOS_PROP_NET_STATE, &v) == GLOS_E_HANDLE;
    check("net-refused", ok, "c2=%x err=%d now=%d", c2, r, glos_error());

    /* Events: a connection begun without waiting says when it is open; what comes back says so once. */
    while (glos_event(ev, sizeof ev, 0, 0) > 0) ;
    c = glos_net_connect(host, echo, 0, GLOS_NETF_EVENTS);
    n = c ? await(GLOS_EV_NET, c, ev, 10000) : 0;
    ok = c && n == (int)sizeof *e && e->state == GLOS_NETS_OPEN && e->ev.handle == c;
    r = glos_net_send(c, "ping", 4, 1000);
    n = await(GLOS_EV_NET, c, ev, 10000);
    ok = ok && r == 4 && n > 0 && e->waiting >= 1 && e->state == GLOS_NETS_OPEN && net_line(c, text, sizeof text) == 4
         && !strcmp(text, "ping") && glos_close(c) == 0;
    check("net-events", ok, "c=%x n=%d state=%u waiting=%u text=%s", c, n, e->state, e->waiting, text);

    /* A port listened on: its properties; the same port again is refused, and GLOS's own (22); nothing waits
       yet. Then the test's host connects: the event, the connection, where it came from; a line each way; all
       it sends echoed until it closes its side. */
    l = glos_net_listen(port, 2, GLOS_NETF_EVENTS);
    ok = l && GLOS_HANDLE_KIND(l) == GLOS_HK_CONNECTION && prop(l, GLOS_PROP_NET_STATE) == GLOS_NETS_LISTENING
         && prop(l, GLOS_PROP_NET_PORT) == (int)port && prop(l, GLOS_PROP_NET_WAITING) == 0
         && glos_get(l, GLOS_PROP_NET_ROOM, &v) == GLOS_E_PROPERTY && !glos_net_listen(port, 2, 0) && glos_error() == GLOS_E_NET_REFUSED
         && !glos_net_listen(22, 2, 0) && glos_error() == GLOS_E_NET_REFUSED && !glos_net_listen(port + 1, 9, 0)
         && glos_error() == GLOS_E_ARGUMENT && !glos_net_accept(l, 0, 0, 0, 0) && glos_error() == GLOS_E_NET_TIMEOUT
         && !glos_net_accept(l, 200, 0, 0, 0) && glos_error() == GLOS_E_NET_TIMEOUT && glos_net_send(l, "x", 1, 0) == -GLOS_E_ARGUMENT;
    check("net-listen", ok, "l=%x err=%d state=%d port=%d", l, glos_error(), prop(l, GLOS_PROP_NET_STATE), prop(l, GLOS_PROP_NET_PORT));
    while (glos_event(ev, sizeof ev, 0, 0) > 0) ;
    com1("HX-APITEST net-listening\r\n");
    n = await(GLOS_EV_NET, l, ev, 120000);
    s = glos_net_accept(l, 5000, 0, &addr, &from);
    ok = n > 0 && e->state == GLOS_NETS_LISTENING && e->waiting == 1 && s && s != l && addr == host && from
         && prop(s, GLOS_PROP_NET_STATE) == GLOS_NETS_OPEN && prop(s, GLOS_PROP_NET_ADDRESS) == (int)addr
         && prop(s, GLOS_PROP_NET_PORT) == (int)from;
    r = net_line(s, text, sizeof text);
    ok = ok && r > 0 && !strcmp(text, "hello GLOS\n") && net_all(s, (const unsigned char *)"hello host\n", 11);
    for (got = 0, state = 0; s; ) {             /* its bytes back until it has closed its side */
        n = glos_net_receive(s, net_back, sizeof net_back, 20000, &state);
        if (n <= 0 || !net_all(s, net_back, (unsigned)n))
            break;
        got += (unsigned)n;
    }
    ok = ok && n == 0 && state == GLOS_NETS_CLOSED && got == 200000 && glos_close(s) == 0;
    check("net-accept", ok, "s=%x err=%d from=%08x:%u line=%d echoed=%u last=%d state=%u", s, glos_error(), addr, from, r, got, n, state);

    /* Two at once: both wait (what each sent with it), taken in the order they came; each told its turn. */
    com1("HX-APITEST net-two\r\n");
    for (i = 0; i < 600 && prop(l, GLOS_PROP_NET_WAITING) < 2; i++)
        glos_sleep(100);
    ok = prop(l, GLOS_PROP_NET_WAITING) == 2;
    s = glos_net_accept(l, 0, 0, 0, 0);
    s2 = glos_net_accept(l, 0, 0, 0, 0);
    ok = ok && s && s2 && s != s2 && prop(l, GLOS_PROP_NET_WAITING) == 0 && net_line(s, text, sizeof text) == 1 && text[0] == 'A'
         && net_line(s2, line, sizeof line) == 1 && line[0] == 'B' && net_all(s, (const unsigned char *)"1", 1)
         && net_all(s2, (const unsigned char *)"2", 1) && glos_close(s) == 0 && glos_close(s2) == 0;
    check("net-two", ok, "s=%x s2=%x first=%s second=%s", s, s2, text, line);

    /* One nobody takes: the port closed, it is reset (the test's host sees that); the port is free again. */
    com1("HX-APITEST net-last\r\n");
    for (i = 0; i < 600 && prop(l, GLOS_PROP_NET_WAITING) < 1; i++)
        glos_sleep(100);
    ok = prop(l, GLOS_PROP_NET_WAITING) == 1 && glos_close(l) == 0 && !glos_net_accept(l, 0, 0, 0, 0) && glos_error() == GLOS_E_HANDLE;
    glos_sleep(500);
    l = glos_net_listen(port, 1, 0);
    ok = ok && l && glos_close(l) == 0 && glos_net_state(nif, sizeof nif, &count) == 0;
    check("net-closed", ok, "l=%x err=%d connections=%u", l, glos_error(), nif[0].connections);

    /* 2.9: this PC's own ports from the PC itself. One listened on is reached at 127.0.0.1 and at the PC's own
       address: 50,000 bytes to the other end and back by each. One listened on with GLOS_NETF_LOCAL is reached
       at 127.0.0.1 and from nowhere else: the PC's own address is refused, and the test's host, told to try
       now (through SLiRP), is nobody's to take. */
    {
        unsigned lo = 0, own = nif[0].address, k, trip[2] = { 99, 99 }, came[2] = { 0, 0 };
        glos_handle ll;
        r = glos_net_resolve("127.0.0.1", 1000, &lo);
        l = glos_net_listen(port, 2, 0);
        for (k = 0; k < 2 && l; k++) {
            c = glos_net_connect(k ? own : lo, port, 5000, 0);
            s = c ? glos_net_accept(l, 5000, 0, &came[k], &from) : 0;
            if (c && s)
                trip[k] = (unsigned)net_round(c, s, 50000);
            if (c)
                glos_close(c);
            if (s)
                glos_close(s);
        }
        ok = r == 0 && l && !trip[0] && !trip[1] && came[0] == lo && came[1] == own;
        {                                       /* ... and a datagram, from one port of the program's to another */
            glos_handle d1 = glos_net_datagram(port + 2, 0), d2 = glos_net_datagram(0, GLOS_NETF_BROADCAST);
            unsigned dfrom = 0, dport = 0, dlen = 0;
            int sent2 = d1 && d2 ? glos_net_sendto(d2, "to myself", 9, 1000, lo, port + 2) : -1, heard;
            n = d1 ? glos_net_recvfrom(d1, text, sizeof text - 1, 5000, &dfrom, &dport, &dlen) : -1;
            text[n > 0 ? n : 0] = 0;
            ok = ok && sent2 == 0 && n == 9 && dlen == 9 && !strcmp(text, "to myself") && dfrom == lo
                 && (int)dport == prop(d2, GLOS_PROP_NET_PORT);
            /* ... and one to everyone: the PC's other port on that port has it, as from the PC's address; the
               sender's own port hears nothing of it */
            sent2 = d1 && d2 ? glos_net_sendto(d2, "to everyone", 11, 1000, 0xFFFFFFFFu, port + 2) : -1;
            dfrom = dport = 0;
            heard = d1 ? glos_net_recvfrom(d1, text, sizeof text - 1, 5000, &dfrom, &dport, &dlen) : -1;
            text[heard > 0 ? heard : 0] = 0;
            ok = ok && sent2 == 0 && heard == 11 && !strcmp(text, "to everyone") && dfrom == own
                 && (int)dport == prop(d2, GLOS_PROP_NET_PORT) && prop(d2, GLOS_PROP_NET_WAITING) == 0;
            if (heard != 11)
                n = -100 - heard;
            if (d1)
                glos_close(d1);
            if (d2)
                glos_close(d2);
        }
        check("net-own", ok, "r=%d l=%x lo=%08x own=%08x round=%u,%u from=%08x,%08x datagram=%d err=%d", r, l, lo, own, trip[0],
              trip[1], came[0], came[1], n, glos_error());
        if (l)
            glos_close(l);
        ll = glos_net_listen(port + 1, 2, GLOS_NETF_LOCAL);
        c = ll ? glos_net_connect(lo, port + 1, 5000, 0) : 0;
        s = c ? glos_net_accept(ll, 5000, 0, &addr, &from) : 0;
        text[0] = 0;
        ok = ll && c && s && addr == lo && net_all(c, (const unsigned char *)"local\n", 6) && net_line(s, text, sizeof text) == 6
             && !strcmp(text, "local\n");
        if (c)
            glos_close(c);
        if (s)
            glos_close(s);
        c2 = ll ? glos_net_connect(own, port + 1, 5000, 0) : 0;
        r = glos_error();
        ok = ok && !c2 && r == GLOS_E_NET_REFUSED;
        com1("HX-APITEST net-local\r\n");
        glos_sleep(6000);
        n = ll ? prop(ll, GLOS_PROP_NET_WAITING) : -1;
        check("net-local", ok && n == 0, "ll=%x c=%x s=%x from=%08x c2=%x err=%d waiting=%d", ll, c, s, addr, c2, r, n);
        if (c2)
            glos_close(c2);
        if (ll)
            glos_close(ll);
    }

    snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
    com1(line);
    return fails > 90 ? 90 : fails;
}

/* APITEST capchild: a window of 120 by 80 that CAPTURE's test looks at and drives: three bands (red, green,
   blue); white once a w is typed; black once the left button is pressed at 33, 44 with nothing else held (purple
   for any other press); a q ends it, with exit code 33. */
static unsigned cap_row[120];

static void cap_paint(glos_handle w, unsigned top, unsigned mid, unsigned bottom)
{
    static const struct glos_format f32 = { 32, 16, 8, 8, 8, 0, 8, { 0, 0 } };
    int x, y;
    for (y = 0; y < 80; y++) {
        for (x = 0; x < 120; x++)
            cap_row[x] = y < 27 ? top : y < 54 ? mid : bottom;
        glos_blit(w, 0, y, cap_row, 120, 1, 120 * 4, &f32, 0);
    }
}

static int capchild_mode(void)
{
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev *e = (struct glos_ev *)ev;
    glos_handle w;
    if (glos_init("Capture child", "apitest", "Tests") != 0)
        return 98;
    w = glos_window("CAPCHILD", 200, 120, 120, 80, GLOS_WK_NORMAL, 0, 0);
    if (!w)
        return 97;
    glos_show(w, GLOS_WS_NORMAL);
    cap_paint(w, 0xFF0000, 0x00FF00, 0x0000FF);
    for (;;) {
        if (glos_event(ev, sizeof ev, 60000, 0) <= 0)
            return 96;                          /* (nobody came) */
        if (e->kind == GLOS_EV_END || e->kind == GLOS_EV_CLOSE)
            return 95;
        if (e->kind == GLOS_EV_KEY) {
            struct glos_ev_key *k = (struct glos_ev_key *)ev;
            if (k->down && k->key == 0x11 && k->ch == 'w' && e->handle == w)
                cap_paint(w, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF);
            if (k->down && k->key == 0x10 && k->ch == 'Q' && (k->mods & GLOS_MOD_SHIFT))
                return 33;
        }
        if (e->kind == GLOS_EV_MOUSE) {
            struct glos_ev_mouse *m = (struct glos_ev_mouse *)ev;
            if (m->button == 1 && m->down) {
                unsigned c = m->x == 33 && m->y == 44 && m->buttons == 1 && m->clicks == 2 ? 0x000000 : 0xFF00FF;
                cap_paint(w, c, c, c);
            }
        }
    }
}

/* APITEST cap: API 2.0's CAPTURE (phase B step 12), under the agent with the desktop on, and another app's
   window on it (the test starts an APITEST win first). It runs APITEST capchild as a job of its own, finds the
   app that became and its window, and then: the window's picture as RGBA; a key typed into it and the mouse
   pressed in it, seen in its picture; the picture as a PNG, written to CAP.PNG beside the test (and the window
   left alone for some seconds: the test takes glos shot's picture of the screen to compare); other apps'
   windows refused. */
static unsigned char cap_pix[120 * 80 * 4 + 64], cap_png[120 * 80 * 3 + 2048];

static int cap_near(const unsigned char *p, unsigned rgb)       /* (a 16-bit screen keeps 5 or 6 bits of each) */
{
    int r = p[0] - (int)(rgb >> 16), g = p[1] - (int)((rgb >> 8) & 255), b = p[2] - (int)(rgb & 255);
    return r > -9 && r < 9 && g > -9 && g < 9 && b > -9 && b < 9 && p[3] == 0xFF;
}

static int cap_mode(void)
{
    static struct glos_program progs[16];
    static struct glos_win_info wins[16];
    struct glos_job_status st;
    struct glos_capture_key keys[2];
    struct glos_capture_mouse ms[2];
    glos_handle job;
    unsigned count = 0, i, child = 0, win = 0, other = 0, len = 0, w = 0, h = 0, len2 = 0;
    int ok, r, r2, r3, tries;
    char line[96];
    FILE *f;
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 98;
    memset(&st, 0, sizeof st);

    /* The child, and what it became. */
    job = glos_job_run(hp("%s\\APITEST.EXE capchild"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
    for (tries = 0; job && tries < 300 && !win; tries++) {
        glos_sleep(100);
        if (glos_job_status(job, &st) != 0 || glos_programs(progs, sizeof progs, &count) != 0)
            continue;
        for (i = 0, child = 0; i < count; i++)
            if (progs[i].kind == GLOS_PROG_APP && progs[i].job == st.id && st.id)
                child = progs[i].id;
        if (child && glos_windows(child, wins, 16, &count) == 0 && count == 1)
            win = wins[0].id;
    }
    glos_sleep(500);                            /* (its first picture drawn) */
    check("cap-child", job && child && win, "job=%x err=%d id=%u app=%u window=%u", job, glos_error(), st.id, child, win);
    if (!win) {
        snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
        com1(line);
        return fails;
    }

    /* Its picture: the size, the three bands; too little room says how much there is. */
    r = glos_capture_pixels(win, GLOS_CAPTURE_RGBA, cap_pix, sizeof cap_pix, &len, &w, &h);
    ok = r == 0 && w == 120 && h == 80 && len == 120 * 80 * 4 && cap_near(cap_pix + (5 * 120 + 5) * 4, 0xFF0000)
         && cap_near(cap_pix + (40 * 120 + 60) * 4, 0x00FF00) && cap_near(cap_pix + (79 * 120 + 119) * 4, 0x0000FF)
         && cap_near(cap_pix + (26 * 120) * 4, 0xFF0000) && cap_near(cap_pix + (27 * 120) * 4, 0x00FF00);
    r2 = glos_capture_pixels(win, GLOS_CAPTURE_RGBA, cap_pix, 100, &len2, 0, 0);
    ok = ok && r2 == GLOS_E_ROOM && len2 == 120 * 80 * 4 && glos_capture_pixels(win, 7, cap_pix, sizeof cap_pix, 0, 0, 0) == GLOS_E_ARGUMENT;
    check("cap-pixels", ok, "r=%d %ux%u len=%u first=%02x%02x%02x small=%d,%u", r, w, h, len, cap_pix[0], cap_pix[1], cap_pix[2], r2, len2);

    /* A key typed into it: it turns white. The mouse pressed in it (a second click at 33, 44): black. */
    keys[0].key = 0x11, keys[0].down = 1, keys[0].mods = 0;
    keys[1].key = 0x11, keys[1].down = 0, keys[1].mods = 0;
    r = glos_capture_keys(win, keys, 2);
    glos_sleep(700);
    r2 = glos_capture_pixels(win, GLOS_CAPTURE_RGBA, cap_pix, sizeof cap_pix, &len, 0, 0);
    ok = r == 0 && r2 == 0 && cap_near(cap_pix, 0xFFFFFF) && cap_near(cap_pix + (79 * 120 + 119) * 4, 0xFFFFFF);
    check("cap-keys", ok, "r=%d r2=%d first=%02x%02x%02x", r, r2, cap_pix[0], cap_pix[1], cap_pix[2]);
    memset(ms, 0, sizeof ms);
    ms[0].x = 33, ms[0].y = 44, ms[0].buttons = 1, ms[0].button = 1, ms[0].down = 1, ms[0].clicks = 2;
    ms[1].x = 33, ms[1].y = 44, ms[1].buttons = 0, ms[1].button = 1, ms[1].down = 0;
    r = glos_capture_mouse(win, ms, 2);
    glos_sleep(700);
    r2 = glos_capture_pixels(win, GLOS_CAPTURE_RGBA, cap_pix, sizeof cap_pix, &len, 0, 0);
    ok = r == 0 && r2 == 0 && cap_near(cap_pix, 0x000000) && cap_near(cap_pix + (40 * 120 + 60) * 4, 0x000000);
    check("cap-mouse", ok, "r=%d r2=%d first=%02x%02x%02x", r, r2, cap_pix[0], cap_pix[1], cap_pix[2]);

    /* EMBED: the child's window shown inside one of this app's: bare, at the rectangle, of its size; what is
       refused; let go, it is where and as large as it was; and so again when the host is closed. */
    {
        glos_handle hw = glos_window("CAPHOST", 40, 60, 300, 200, GLOS_WK_NORMAL, 0, 0);
        unsigned hid = 0, n = 0;
        int in_ok, out_ok = 0, closed_ok = 0;
        glos_show(hw, GLOS_WS_NORMAL);
        if (glos_windows(0, wins, 16, &n) == 0)
            for (i = 0; i < n && i < 16; i++)
                if (!strcmp(wins[i].title, "CAPHOST"))
                    hid = wins[i].id;
        r = glos_embed(hw, win, 20, 30, 100, 60);
        glos_sleep(700);
        r2 = glos_windows(child, wins, 16, &n);
        in_ok = r == 0 && r2 == 0 && n == 1 && wins[0].x == 40 + 1 + 20 && wins[0].y == 60 + 20 + 30 && wins[0].w == 100
                && wins[0].h == 60 && glos_capture_pixels(win, GLOS_CAPTURE_RGBA, cap_pix, sizeof cap_pix, &len, &w, &h) == 0
                && w == 100 && h == 60;
        snprintf(line, sizeof line, "at=%d,%d %dx%d", wins[0].x, wins[0].y, wins[0].w, wins[0].h);
        r3 = glos_embed(hw, hid, 0, 0, 50, 50);         /* (itself; no such window; not a window of its own to take one in) */
        ok = in_ok && r3 == GLOS_E_REFUSED && glos_embed(hw, 999999, 0, 0, 50, 50) == GLOS_E_NOT_FOUND
             && glos_embed(0x12345678, win, 0, 0, 50, 50) != 0 && glos_embed(hw, win, 0, 0, 50, 0) == GLOS_E_ARGUMENT;
        r = glos_embed(hw, win, 0, 0, 0, 0);
        glos_sleep(700);
        if (glos_windows(child, wins, 16, &n) == 0 && n == 1)
            out_ok = r == 0 && wins[0].x == 200 && wins[0].y == 120 && wins[0].w == 120 && wins[0].h == 80;
        r2 = glos_embed(hw, win, 5, 5, 60, 40);
        glos_sleep(700);
        glos_close(hw);
        for (tries = 0; tries < 100 && !closed_ok; tries++) {
            glos_sleep(100);
            if (glos_windows(child, wins, 16, &n) == 0 && n == 1)
                closed_ok = r2 == 0 && wins[0].x == 200 && wins[0].y == 120 && wins[0].w == 120 && wins[0].h == 80;
        }
        check("cap-embed", ok && out_ok && closed_ok, "host=%u in=%d %s refused=%d out=%d closed=%d", hid, in_ok, line, r3, out_ok,
              closed_ok);
    }

    /* (2.23) EMBED shows a window that is hidden as it is first taken in, inside the host (a saver's preview: never
       seen at its own place first); one its program hides afterwards is not shown again by an EMBED that only moves
       it. A window of this program's own (EMBED takes those too). */
    {
        glos_handle hw = glos_window("EMBHOST", 40, 60, 300, 200, GLOS_WK_NORMAL, 0, 0);
        glos_handle cw = glos_window("EMBHID", 400, 300, 80, 50, GLOS_WK_NORMAL, GLOS_WF_BARE, 0);
        unsigned cid = 0, n = 0;
        int r1, r2, st0 = -1, st1 = -1, st2 = -1;
        glos_show(hw, GLOS_WS_NORMAL);
        if (glos_windows(0, wins, 16, &n) == 0)
            for (i = 0; i < n && i < 16; i++)
                if (!strcmp(wins[i].title, "EMBHID"))
                    cid = wins[i].id, st0 = (int)wins[i].state;
        r1 = glos_embed(hw, cid, 10, 10, 80, 50);
        glos_sleep(300);
        if (glos_windows(0, wins, 16, &n) == 0)
            for (i = 0; i < n && i < 16; i++)
                if (wins[i].id == cid)
                    st1 = (int)wins[i].state;
        glos_show(cw, GLOS_WS_HIDDEN);
        r2 = glos_embed(hw, cid, 12, 12, 80, 50);
        glos_sleep(300);
        if (glos_windows(0, wins, 16, &n) == 0)
            for (i = 0; i < n && i < 16; i++)
                if (wins[i].id == cid)
                    st2 = (int)wins[i].state;
        glos_close(cw);
        glos_close(hw);
        check("cap-embed-shows", cid && st0 == GLOS_WS_HIDDEN && r1 == 0 && st1 == GLOS_WS_NORMAL && r2 == 0
              && st2 == GLOS_WS_HIDDEN, "id=%u before=%d r=%d taken-in=%d r2=%d hidden-moved=%d", cid, st0, r1, st1, r2, st2);
    }
    /* ... and into a host that is hidden then: hidden still, and shown once the host is (GLOS's review). */
    {
        glos_handle hw = glos_window("EMBHOST2", 40, 60, 300, 200, GLOS_WK_NORMAL, 0, 0);
        glos_handle cw = glos_window("EMBHID2", 400, 300, 80, 50, GLOS_WK_NORMAL, GLOS_WF_BARE, 0);
        unsigned cid = 0, n = 0;
        int r1, st1 = -1, st2 = -1;
        if (glos_windows(0, wins, 16, &n) == 0)
            for (i = 0; i < n && i < 16; i++)
                if (!strcmp(wins[i].title, "EMBHID2"))
                    cid = wins[i].id;
        r1 = glos_embed(hw, cid, 10, 10, 80, 50);
        glos_sleep(300);
        if (glos_windows(0, wins, 16, &n) == 0)
            for (i = 0; i < n && i < 16; i++)
                if (wins[i].id == cid)
                    st1 = (int)wins[i].state;
        glos_show(hw, GLOS_WS_NORMAL);
        for (tries = 0; tries < 30 && st2 != GLOS_WS_NORMAL; tries++) {
            glos_sleep(100);
            if (glos_windows(0, wins, 16, &n) == 0)
                for (i = 0; i < n && i < 16; i++)
                    if (wins[i].id == cid)
                        st2 = (int)wins[i].state;
        }
        glos_close(cw);
        glos_close(hw);
        check("cap-embed-host-later", cid && r1 == 0 && st1 == GLOS_WS_HIDDEN && st2 == GLOS_WS_NORMAL,
              "id=%u r=%d host-hidden=%d host-shown=%d", cid, r1, st1, st2);
    }

    /* As a PNG: a file's signature, its size in the header; kept for the test to compare with the screen's. */
    keys[0].key = 0x11, keys[0].down = 1;       /* (white again: something to compare) */
    glos_capture_keys(win, keys, 1);
    glos_sleep(700);
    r = glos_capture_pixels(win, GLOS_CAPTURE_PNG, cap_png, sizeof cap_png, &len, &w, &h);
    ok = r == 0 && len > 120 * 80 * 3 && len < sizeof cap_png && !memcmp(cap_png, "\x89PNG\r\n\x1a\n", 8)
         && cap_png[19] == 120 && cap_png[23] == 80 && cap_png[24] == 8 && cap_png[25] == 2
         && glos_capture_pixels(win, GLOS_CAPTURE_PNG, cap_png, 500, &len2, 0, 0) == GLOS_E_ROOM && len2 == len;
    if ((f = fopen(hp("%s\\CAP.PNG"), "wb")) != 0) {
        ok = ok && fwrite(cap_png, 1, len, f) == len;
        fclose(f);
    } else {
        ok = 0;
    }
    check("cap-png", ok, "r=%d len=%u %ux%u", r, len, w, h);
    snprintf(line, sizeof line, "HX-APITEST cap-shot window=%u\r\n", win);
    com1(line);
    glos_sleep(12000);

    /* Refused: a window of an app this one didn't start; GLOS's own; none at all. */
    r = glos_windows(GLOS_ENUM_ALL, wins, 16, &count);
    for (i = 0; i < count && i < 16; i++)
        if (wins[i].app && wins[i].app != child && strcmp(wins[i].title, "CAPCHILD") && !other)
            other = wins[i].id;
    r = glos_capture_pixels(other, GLOS_CAPTURE_RGBA, cap_pix, sizeof cap_pix, &len, 0, 0);
    r2 = glos_capture_keys(other, keys, 1);
    r3 = glos_capture_mouse(other, ms, 1);
    ok = other && r == GLOS_E_REFUSED && r2 == GLOS_E_REFUSED && r3 == GLOS_E_REFUSED
         && glos_capture_pixels(999999, GLOS_CAPTURE_RGBA, cap_pix, sizeof cap_pix, 0, 0, 0) == GLOS_E_NOT_FOUND
         && glos_capture_keys(999999, keys, 1) == GLOS_E_NOT_FOUND && glos_capture_keys(win, keys, 65) == GLOS_E_ARGUMENT;
    check("cap-refused", ok, "other=%u r=%d r2=%d r3=%d", other, r, r2, r3);

    /* A capital Q ends the child: the job is done, with its code; its window is no more. */
    keys[0].key = 0x10, keys[0].down = 1, keys[0].mods = GLOS_MOD_SHIFT;
    r = glos_capture_keys(win, keys, 1);
    for (tries = 0; tries < 100; tries++) {
        glos_sleep(100);
        if (glos_job_status(job, &st) == 0 && st.state == GLOS_JS_DONE)
            break;
    }
    ok = r == 0 && st.state == GLOS_JS_DONE && st.code == 33
         && glos_capture_pixels(win, GLOS_CAPTURE_RGBA, cap_pix, sizeof cap_pix, 0, 0, 0) == GLOS_E_NOT_FOUND && glos_close(job) == 0;
    check("cap-ended", ok, "r=%d state=%u code=%u", r, st.state, st.code);

    snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
    com1(line);
    return fails > 90 ? 90 : fails;
}

/* APITEST dbg MAIN COUNTER: API 2.0's DEBUG (phase B step 12), under the agent with the desktop on. MAIN and
   COUNTER are the addresses (hex) of GDBME's main and its counter. A small debugger: GDBME (a DOS program) run
   stopped at its start; its registers; files written and read while it is stopped; a breakpoint at main, run to;
   a step; its counter read and set; run to its end, which the channel tells with its exit code. Then APITEST
   capchild, which becomes an app: stopped at its start, let go, interrupted once it is an app, let go again,
   ended. */
static glos_handle dbg_h;
static char dbg_in[1200];
static unsigned dbg_len;

static void dbg_send(const char *body)
{
    char pkt[600];
    unsigned i, sum = 0;
    for (i = 0; body[i]; i++)
        sum += (unsigned char)body[i];
    snprintf(pkt, sizeof pkt, "$%s#%02x", body, sum & 255);
    glos_debug_write(dbg_h, pkt, strlen(pkt));
}

/* The stub's next packet's body (its acknowledgements passed over; ours sent), waited for at most ms: its
   length, or -1. */
static int dbg_reply(char *out, unsigned room, unsigned ms)
{
    unsigned t0 = glos_ticks();
    for (;;) {
        char *s = memchr(dbg_in, '$', dbg_len), *e = s ? memchr(s, '#', dbg_len - (unsigned)(s - dbg_in)) : 0;
        int n;
        if (e && (unsigned)(e - dbg_in) + 3 <= dbg_len) {
            unsigned len = (unsigned)(e - s) - 1, used = (unsigned)(e - dbg_in) + 3;
            if (len >= room)
                len = room - 1;
            memcpy(out, s + 1, len);
            out[len] = 0;
            memmove(dbg_in, dbg_in + used, dbg_len - used);
            dbg_len -= used;
            glos_debug_write(dbg_h, "+", 1);
            return (int)len;
        }
        if (glos_ticks() - t0 >= ms)
            return -1;
        n = glos_debug_read(dbg_h, dbg_in + dbg_len, sizeof dbg_in - dbg_len, 200);
        if (n < 0)
            return -1;
        dbg_len += (unsigned)n;
    }
}

static int dbg_cmd(const char *body, char *out, unsigned room)
{
    dbg_send(body);
    return dbg_reply(out, room, 10000);
}

static unsigned dbg_le(const char *hex)         /* a register as the stub writes it: low byte first */
{
    unsigned v = 0, i;
    for (i = 0; i < 4; i++) {
        unsigned b = 0;
        sscanf(hex + 2 * i, "%2x", &b);
        v |= b << (8 * i);
    }
    return v;
}

static const char *dbg_hex_le(unsigned v)
{
    static char s[12];
    snprintf(s, sizeof s, "%02x%02x%02x%02x", v & 255, (v >> 8) & 255, (v >> 16) & 255, v >> 24);
    return s;
}

static int dbg_mode(int argc, char **argv)
{
    static struct glos_program progs[16];
    static struct glos_win_info wins[16];
    unsigned char ev[GLOS_EV_MAX];
    struct glos_job_status st;
    struct glos_capture_key key;
    glos_handle job;
    unsigned mainp, counterp, eip = 0, eip2 = 0, count = 0, i, child = 0, win = 0;
    char r[600], r2[600], cmd[64], orig[8] = "";
    int ok, n, n2, tries;
    FILE *f;
    if (argc < 4 || glos_init("API test", "apitest", "Tests") != 0)
        return 98;
    mainp = (unsigned)strtoul(argv[2], 0, 16), counterp = (unsigned)strtoul(argv[3], 0, 16);
    memset(&st, 0, sizeof st);

    /* A DOS program, stopped at its start: the channel; a second is refused, and what is no job. */
    job = glos_job_run(hp("%s\\GDBME.EXE"), 0, 0, GLOS_RUN_HIDDEN, GLOS_RUNF_DEBUG, 0);
    dbg_h = glos_debug_attach(job);
    ok = job && dbg_h && GLOS_HANDLE_KIND(dbg_h) == GLOS_HK_DEBUG && !glos_debug_attach(job) && glos_error() == GLOS_E_REFUSED
         && !glos_debug_attach(dbg_h) && glos_error() == GLOS_E_HANDLE;
    dbg_send("?");
    n = dbg_reply(r, sizeof r, 60000);
    n2 = dbg_cmd("g", r2, sizeof r2);
    eip = n2 == 128 ? dbg_le(r2 + 8 * 8) : 0;
    check("dbg-start", ok && n == 3 && !strcmp(r, "S05") && n2 == 128 && eip, "job=%x h=%x err=%d stop=%s regs=%d eip=%x", job, dbg_h,
          glos_error(), r, n2, eip);

    /* The debugger's own files while its program is stopped: DOS is this app's to call; the program is as it was. */
    ok = 0;
    if ((f = fopen(hp("%s\\DBG.TMP"), "wb")) != 0) {
        ok = fwrite("stopped all the while", 1, 21, f) == 21;
        fclose(f);
        if ((f = fopen(hp("%s\\DBG.TMP"), "rb")) != 0) {
            ok = ok && fread(r, 1, 21, f) == 21 && !memcmp(r, "stopped all the while", 21);
            fclose(f);
        }
        remove(hp("%s\\DBG.TMP"));
    }
    n = dbg_cmd("g", r, sizeof r);
    check("dbg-files", ok && n == 128 && !strcmp(r, r2), "ok=%d regs=%d same=%d", ok, n, !strcmp(r, r2));

    /* A breakpoint at main (an INT3 the debugger writes): run to it; the event; EIP one past it; put back. */
    snprintf(cmd, sizeof cmd, "m%x,1", mainp);
    n = dbg_cmd(cmd, orig, sizeof orig);
    snprintf(cmd, sizeof cmd, "M%x,1:cc", mainp);
    n2 = dbg_cmd(cmd, r, sizeof r);
    ok = n == 2 && n2 == 2 && !strcmp(r, "OK");
    while (glos_event(ev, sizeof ev, 0, 0) > 0) ;
    dbg_send("c");
    n = await(GLOS_EV_DEBUG, dbg_h, ev, 30000);
    n2 = dbg_reply(r, sizeof r, 5000);
    ok = ok && n > 0 && n2 == 3 && !strcmp(r, "S05") && dbg_cmd("g", r2, sizeof r2) == 128;
    eip = dbg_le(r2 + 8 * 8);
    snprintf(cmd, sizeof cmd, "M%x,1:%s", mainp, orig);
    ok = ok && eip == mainp + 1 && dbg_cmd(cmd, r, sizeof r) == 2;
    snprintf(cmd, sizeof cmd, "P8=%s", dbg_hex_le(mainp));
    ok = ok && dbg_cmd(cmd, r, sizeof r) == 2 && !strcmp(r, "OK");
    check("dbg-break", ok, "event=%d stop=%s eip=%x main=%x orig=%s", n, n2 == 3 ? r : "-", eip, mainp, orig);

    /* A step: stopped again, further on. Its counter: 42; set to 1000. */
    dbg_send("s");
    n = dbg_reply(r, sizeof r, 10000);
    ok = n == 3 && !strcmp(r, "S05") && dbg_cmd("g", r2, sizeof r2) == 128;
    eip2 = dbg_le(r2 + 8 * 8);
    snprintf(cmd, sizeof cmd, "m%x,4", counterp);
    n = dbg_cmd(cmd, r, sizeof r);
    ok = ok && eip2 != mainp && eip2 - mainp < 16 && n == 8 && !strcmp(r, "2a000000");
    snprintf(cmd, sizeof cmd, "M%x,4:e8030000", counterp);
    ok = ok && dbg_cmd(cmd, r2, sizeof r2) == 2 && !strcmp(r2, "OK");
    check("dbg-step", ok, "eip=%x counter=%s", eip2, r);

    /* To its end: the channel says so, with its exit code (2001's low seven bits); the job is done with it. */
    dbg_send("c");
    n = dbg_reply(r, sizeof r, 30000);
    for (tries = 0; tries < 100; tries++) {
        glos_sleep(100);
        if (glos_job_status(job, &st) == 0 && st.state == GLOS_JS_DONE)
            break;
    }
    ok = glos_close(dbg_h) == 0 && glos_debug_read(dbg_h, r2, sizeof r2, 0) == -GLOS_E_HANDLE && glos_close(job) == 0;
    ok = ok && n == 3 && !strcmp(r, "W51") && st.state == GLOS_JS_DONE && st.code == 81;
    check("dbg-end", ok, "reply=%s state=%u code=%u", n > 0 ? r : "-", st.state, st.code);

    /* A program that becomes an app: stopped at its start (a DOS program still), let go; once it is an app, the
       debugger's interrupt stops it (at its next return to its own code: a key wakes it); its registers and its
       memory; let go; ended: the channel says so. */
    dbg_len = 0;
    job = glos_job_run(hp("%s\\APITEST.EXE capchild"), 0, 0, GLOS_RUN_HIDDEN, GLOS_RUNF_DEBUG, 0);
    dbg_h = glos_debug_attach(job);
    dbg_send("?");
    n = dbg_reply(r, sizeof r, 60000);
    ok = job && dbg_h && n == 3 && !strcmp(r, "S05");
    dbg_send("c");
    for (tries = 0; tries < 300 && !win; tries++) {
        glos_sleep(100);
        if (glos_job_status(job, &st) != 0 || glos_programs(progs, sizeof progs, &count) != 0)
            continue;
        for (i = 0, child = 0; i < count; i++)
            if (progs[i].kind == GLOS_PROG_APP && progs[i].job == st.id && st.id)
                child = progs[i].id;
        if (child && glos_windows(child, wins, 16, &count) == 0 && count == 1)
            win = wins[0].id;
    }
    glos_sleep(500);
    glos_debug_write(dbg_h, "\x03", 1);
    memset(&key, 0, sizeof key);
    key.key = 0x1E, key.down = 1;               /* (an a: nothing to it, but it comes back from its wait) */
    glos_capture_keys(win, &key, 1);
    n = dbg_reply(r, sizeof r, 20000);
    n2 = dbg_cmd("g", r2, sizeof r2);
    eip = n2 == 128 ? dbg_le(r2 + 8 * 8) : 0;
    snprintf(cmd, sizeof cmd, "m%x,4", eip);
    ok = ok && win && n == 3 && !strcmp(r, "S02") && n2 == 128 && eip && dbg_cmd(cmd, r2, sizeof r2) == 8;
    check("dbg-app", ok, "app=%u window=%u stop=%s eip=%x mem=%s", child, win, n > 0 ? r : "-", eip, r2);
    dbg_send("c");
    key.key = 0x10, key.mods = GLOS_MOD_SHIFT;  /* (Q: it ends, with 33) */
    glos_capture_keys(win, &key, 1);
    n = dbg_reply(r, sizeof r, 30000);
    ok = glos_close(dbg_h) == 0 && glos_close(job) == 0;
    ok = ok && n == 3 && !strcmp(r, "W21");
    check("dbg-app-end", ok, "reply=%s", n > 0 ? r : "-");

    snprintf(r, sizeof r, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
    com1(r);
    return fails > 90 ? 90 : fails;
}

/* APITEST sec first | second | get | shared | clean: API 2.0's SECRETS (phase B step 13), under the agent, over
   several starts of GLOS. first: secrets put, got, replaced, removed; what is refused; two left for later (one
   of the app's own, one shared). second: both are still there after a restart. get: the app's own one, whatever
   it takes (the master password's dialog, when the store is locked). shared: the shared one, as a program that
   is not GLOS's own (the test runs a copy from another folder). clean: all of them taken away. */
static int sec_mode(const char *what)
{
    static char big[1100], name64[70];
    char v[64];
    unsigned len = 0;
    int ok, r, r2;
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 98;
    memset(v, 0, sizeof v);
    if (!strcmp(what, "first")) {
        r = glos_secret_put("host1", "hunter2", 7, 0);
        r2 = glos_secret_get("host1", v, sizeof v, &len, 0);
        ok = r == 0 && r2 == 0 && len == 7 && !memcmp(v, "hunter2", 7);
        ok = ok && glos_secret_put("host1", "a longer one, in its place", 26, 0) == 0
             && glos_secret_get("host1", v, 8, &len, 0) == GLOS_E_ROOM && len == 26 && !memcmp(v, "a longer", 8)
             && glos_secret_get("host2", v, sizeof v, &len, 0) == GLOS_E_NOT_FOUND
             && glos_secret_get("host1", v, sizeof v, &len, GLOS_SECRET_SHARED) == GLOS_E_NOT_FOUND;    /* (its own is not the shared one) */
        check("sec-put", ok, "r=%d r2=%d len=%u", r, r2, len);
        memset(name64, 'n', 64);
        ok = glos_secret_put("", "x", 1, 0) == GLOS_E_ARGUMENT && glos_secret_put(name64, "x", 1, 0) == GLOS_E_ARGUMENT
             && glos_secret_put("big", big, 1025, 0) == GLOS_E_ARGUMENT && glos_secret_put("x", "x", 1, 2) == GLOS_E_ARGUMENT
             && glos_secret_put("big", big, 1024, 0) == 0 && glos_secret_get("big", big, sizeof big, &len, 0) == 0 && len == 1024
             && glos_secret_remove("big", 0) == 0 && glos_secret_remove("big", 0) == GLOS_E_NOT_FOUND
             && glos_secret_put("empty", "", 0, 0) == 0 && glos_secret_get("empty", v, sizeof v, &len, 0) == 0 && len == 0
             && glos_secret_remove("empty", 0) == 0 && glos_secret_remove("host1", 0) == 0;
        check("sec-refused", ok, "len=%u", len);
        ok = glos_secret_put("keep-me", "across a restart", 16, 0) == 0
             && glos_secret_put("wifi", "shared-value", 12, GLOS_SECRET_SHARED) == 0
             && glos_secret_get("wifi", v, sizeof v, &len, GLOS_SECRET_SHARED) == 0 && len == 12;
        check("sec-kept", ok, "len=%u", len);
    } else if (!strcmp(what, "second")) {
        r = glos_secret_get("keep-me", v, sizeof v, &len, 0);
        ok = r == 0 && len == 16 && !memcmp(v, "across a restart", 16);
        r2 = glos_secret_get("wifi", v, sizeof v, &len, GLOS_SECRET_SHARED);
        ok = ok && r2 == 0 && len == 12 && !memcmp(v, "shared-value", 12) && glos_secret_get("host1", v, sizeof v, &len, 0) == GLOS_E_NOT_FOUND;
        check("sec-again", ok, "r=%d r2=%d len=%u", r, r2, len);
    } else if (!strcmp(what, "get")) {
        r = glos_secret_get("keep-me", v, sizeof v - 1, &len, 0);
        check("sec-get", r == 0 && len == 16, "r=%d value=%s", r, r == 0 ? v : "-");
    } else if (!strcmp(what, "shared")) {
        r = glos_secret_get("wifi", v, sizeof v - 1, &len, GLOS_SECRET_SHARED);
        r2 = glos_secret_get("keep-me", v + 32, 16, &len, 0);          /* (the same program's name: its own) */
        check("sec-shared", r == 0, "r=%d value=%s own=%d", r, r == 0 ? v : "-", r2);
    } else if (!strcmp(what, "grants")) {       /* (2.26) the shared secrets and their grants, as one line */
        static char list[512];
        unsigned i, len2 = 0;
        r = glos_secrets_grants(list, sizeof list, &len);
        r2 = glos_secrets_grants(list + 300, 4, &len2);         /* (no room: what fits, the length all of it) */
        for (i = 0; list[i] && i < 300; i++)
            if (list[i] == '\n' || list[i] == '\t')
                list[i] = list[i] == '\n' ? '|' : ',';
        check("sec-grants", 1, "r=%d len=%u room=%d,%u list=%.120s", r, len, r2, len2, r == 0 ? list : "-");
    } else if (!strcmp(what, "grant-bad")) {    /* (2.26) refused, never cut, before anyone is asked */
        memset(name64, 'n', 64);
        ok = glos_secrets_grant("A\tB.EXE", "wifi", 1) == GLOS_E_ARGUMENT
             && glos_secrets_grant("TOOLONGNAME1.EXE", "wifi", 1) == GLOS_E_ARGUMENT
             && glos_secrets_grant("C:\\X.EXE", "wifi", 1) == GLOS_E_ARGUMENT
             && glos_secrets_grant("CHAT.EXE", "", 1) == GLOS_E_ARGUMENT
             && glos_secrets_grant("CHAT.EXE", "a\nb", 1) == GLOS_E_ARGUMENT
             && glos_secrets_grant("CHAT.EXE", name64, 1) == GLOS_E_ARGUMENT
             && glos_secrets_grant("", "wifi", 1) == GLOS_E_ARGUMENT;
        r = glos_secrets_grant("NOBODY.EXE", "wifi", 0);   /* (nothing to take away: not found, nobody asked) */
        check("sec-grant-bad", ok && (r == GLOS_E_NOT_FOUND || r == GLOS_E_REFUSED), "ok=%d deny-none=%d", ok, r);
    } else if (!strcmp(what, "grant") || !strcmp(what, "deny")) {      /* (2.26) the user's yes asked for */
        r = glos_secrets_grant("chat.exe", "wifi", what[0] == 'g');
        check("sec-grant", 1, "r=%d", r);
    } else if (!strcmp(what, "store") || !strcmp(what, "store-pw")) {   /* (phase D: the store itself) */
        unsigned state = 99, has = 99;
        r = glos_secrets_store(what[5] ? GLOS_STORE_PASSWORD : GLOS_STORE_STATE, &state, &has);
        check(what[5] ? "sec-store-pw" : "sec-store", 1, "r=%d state=%u password=%u", r, state, has);
    } else {
        r = glos_secret_remove("keep-me", 0);
        r2 = glos_secret_remove("wifi", GLOS_SECRET_SHARED);
        check("sec-clean", 1, "r=%d r2=%d", r, r2);
    }
    snprintf(big, sizeof big, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
    com1(big);
    return fails > 90 ? 90 : fails;
}

/* What a run of the test may have left on a PC that is kept (a bench): taken away. */
static int clean_mode(void)
{
    int a, b, c, d, e;
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 98;
    a = glos_assoc_set(".ZZT", 0);
    b = glos_assoc_set(".URL", 0);
    c = glos_schedule_remove("never");
    d = glos_schedule_remove("boot");
    e = glos_schedule_remove("nightly");
    glos_entry_remove();
    forget_profile();
    printf("CLEAN zzt=%d url=%d never=%d boot=%d nightly=%d\n", a, b, c, d, e);
    return 0;
}

/* A program OPEN started (not an app): what it was given, for the test that opened it. */
static int opened_mode(int argc, char **argv)
{
    FILE *f = fopen(OPENED, "w");
    int i;
    if (!f)
        return 1;
    for (i = 1; i < argc; i++)
        fprintf(f, i > 1 ? " %s" : "%s", argv[i]);
    fputc('\n', f);
    {                                           /* (2.34) the folder it was started in, its second line */
        char here[200];
        fprintf(f, "%s\n", getcwd(here, sizeof here) ? here : "?");
    }
    fclose(f);
    return 0;
}

/* The shell under the user's hands (the agent's): the shell's events, a tray icon's presses, what becomes of
   notifications. Each is said on the standard output. */
static int shell_mode(void)
{
    static unsigned icon[256];
    unsigned char ev[GLOS_EV_MAX];
    struct glos_ev *e = (struct glos_ev *)ev;
    struct glos_point tray;
    glos_handle t, n = 0;
    unsigned i, notes = 0;
    if (glos_init("API test", "apitest", "Tests") != 0)
        return 1;
    for (i = 0; i < 256; i++)
        icon[i] = 0xFFC02040u;
    struct glos_win_focus fq = { sizeof fq, 0, 99999 };  /* (any window by its number: GLOS's own programs') */
    t = glos_tray(icon, "The test's icon");
    glos_point(GLOS_POINT_TRAY, &tray);
    printf("SHELL ready shell=%d focus=%d tray=%d,%d,%d,%d\n", glos_shell(1), glos_call(GLOS_WIN_FOCUS, &fq), tray.x, tray.y,
           tray.w, tray.h);
    fflush(stdout);
    for (;;) {
        if (glos_event(ev, sizeof ev, GLOS_FOREVER, 0) <= 0)
            continue;
        if (e->kind == GLOS_EV_TRAY) {
            struct glos_ev_tray *te = (struct glos_ev_tray *)ev;
            printf("SHELL tray what=%u mine=%d at=%d,%d %dx%d\n", te->what, te->ev.handle == t, te->x, te->y, te->w, te->h);
            if (te->what == GLOS_TRAY_MENU) {           /* its menu asked for: the next notification */
                if (n)
                    glos_close(n);
                notes++;
                n = notes == 1 ? glos_notify("First", "Two actions.", "Yes", "No", icon, 60)
                  : notes == 2 ? glos_notify("Second", "One action, and a text long enough to be broken into lines.", "Fine", 0, 0, 60)
                  : notes == 3 ? glos_notify("Third", 0, 0, 0, 0, 2) : glos_notify("Fourth", "Pressed away.", 0, 0, icon, 60);
                printf("SHELL note %u r=%d\n", notes, n ? 0 : glos_error());
            }
        } else if (e->kind == GLOS_EV_NOTIFY) {
            struct glos_ev_notify *ne = (struct glos_ev_notify *)ev;
            printf("SHELL notify what=%u mine=%d\n", ne->what, ne->ev.handle == n);
        } else if (e->kind == GLOS_EV_SHELL) {
            struct glos_ev_shell *se = (struct glos_ev_shell *)ev;
            printf("SHELL shell what=%u at=%d,%d window=%u app=%u\n", se->what, se->x, se->y, se->window, se->app);
            if (se->what == GLOS_SHELL_TASKS)
                break;
        } else if (e->kind == GLOS_EV_END) {
            break;
        }
        fflush(stdout);
    }
    printf("SHELL end\n");
    fflush(stdout);
    return 42;
}

/* APITEST machine (N6g.6a, 2026-12-10; docs/v1/n6g6-plan.md): as a native machine's DPMI client (glos ndos run
   APITEST.EXE machine), the calls that need no app are answered as in the system VM, and INIT, DRAW_CACHE and a
   program's own calls (POST, NET) are refused (GLOS_E_REFUSED), not taken from the system VM's one session for a
   program that is not an app. HX-APITEST lines as the other modes; the exit code is the failures. */
static int machine_mode(int hold)
{
    in_machine = 1;
    struct glos_version v;
    struct glos_time t;
    struct glos_screen scr;
    struct glos_sys_system st;
    struct glos_post p = { sizeof p, 1, 0, 0, 0, 0 };
    unsigned char buf[32];
    char lb[256], line[64];
    unsigned len = 0, count = 0, next = 0;
    int r;

    check("m-present", glos_running(), 0);
    memset(&v, 0, sizeof v);
    v.size = sizeof v;
    r = glos_version(&v);
    check("m-version", r == 0 && v.major == 2 && v.minor == GLOS_MINOR, "r=%d %u.%u", r, v.major, v.minor);
    modules_case("m-");                         /* (2.32: through the machine's own DOS) */
    check("m-ticks", glos_ticks() > 0, 0);
    memset(&t, 0, sizeof t);
    t.size = sizeof t;
    r = glos_time(&t);
    check("m-time", r == 0 && t.utc > 315532800u, "r=%d utc=%u", r, t.utc);
    r = glos_random(buf, sizeof buf);
    check("m-random", r == 0, "r=%d", r);
    r = glos_screen(&scr);
    check("m-screen", r == 0 && scr.w >= 320 && scr.h >= 200, "r=%d %dx%d", r, scr.w, scr.h);
    r = glos_sys_stat(GLOS_STAT_SYSTEM, &st, sizeof st, &len, &count);
    check("m-stat", r == 0 && count == 1 && st.uptime_ms > 0 && st.machine > 0, "r=%d count=%u machine=%u", r,
          count, st.machine);                   /* (2.22: the machine's number) */
    r = glos_sys_log(0, lb, sizeof lb, &next, 0);
    check("m-log", r > 0 && next > 0, "r=%d next=%u", r, next);
    {   /* (N6g.6c) DRAW's CACHE for a machine's own DOS memory (DOS-GL's rings): write-combining by the PAT where
           the CPU has one (done, the query saying so), GLOS_E_FUNCTION where not (the bf6's Pentium II, the 486);
           write-back again either way; the screen's is no DOS block of its own */
        int sel = 0, seg = __dpmi_allocate_dos_memory(0x2000, &sel), r1, r2 = -1, r3 = -1, r4 = -1;
        unsigned at = seg > 0 ? (((unsigned)seg << 4) + 0xFFFF) & ~0xFFFFu : 0, how = 0, after = 0;

        r1 = glos_cache(0xA0000, 4096, GLOS_CACHE_WC);
        if (at && at + 0x10000 <= ((unsigned)seg << 4) + 0x20000) {
            r2 = glos_cache(at, 0x10000, GLOS_CACHE_WC);
            r3 = glos_cache_query(at, 0x10000, &how);
            r4 = glos_cache(at, 0x10000, GLOS_CACHE_WB);
            glos_cache_query(at, 0x10000, &after);
        }
        if (seg > 0)
            __dpmi_free_dos_memory(sel);
        check("m-cache", r1 == GLOS_E_ARGUMENT && (r2 == 0 || r2 == GLOS_E_FUNCTION) && r3 == 0 && r4 == 0
              && how == (r2 == 0 ? GLOS_CACHE_WC : GLOS_CACHE_WB) && after == GLOS_CACHE_WB,
              "seg=%x at=%x r=%d,%d,%d,%d how=%x after=%x", seg, at, r1, r2, r3, r4, how, after);
    }
    r = glos_call(GLOS_CORE_POST, &p);
    check("m-post-refused", r == GLOS_E_REFUSED, "r=%d", r);      /* (not an app yet) */
    {
        struct glos_net_if nif[4];
        unsigned nn = 0;

        r = glos_net_state(nif, 4, &nn);
        check("m-net-implicit", r == 0 || r == GLOS_E_ROOM, "r=%d count=%u", r, nn);    /* (N6g.6b: a program built
                                                   as an app, its first network call before INIT makes it its
                                                   machine's app; INIT then names it) */
    }
    /* N6g.6b: an app on its machine's own thread; CORE's calls, its waits keeping the machine's timer going */
    r = glos_init("API test", "apitest", "Tests");
    check("m-init", r == 0 && glos_app() > 0, "r=%d app=%u", r, glos_app());
    {   /* (2.33) PROGRAMS as the Task Manager has it: this app in its machine, answering, its threads; MEMORY's DOS
           programs' part has the machine's 640 KB at least */
        static struct glos_program pg[32];
        struct glos_sys_memory mem;
        unsigned np = 0, k, me = 99;
        int rm;
        memset(&mem, 0, sizeof mem);
        r = glos_programs(pg, sizeof pg, &np);
        for (k = 0; k < np; k++)
            if (pg[k].kind == GLOS_PROG_APP && pg[k].id == glos_app())
                me = k;
        rm = glos_sys_stat(GLOS_STAT_MEMORY, &mem, sizeof mem, &len, &count);
        check("m-programs", r == 0 && me < np && pg[me].machine == st.machine && pg[me].answering == 1 && pg[me].threads >= 1
              && rm == 0 && mem.dos_kb >= 640,
              "r=%d machine=%u/%u answering=%u threads=%u dos=%uK", r, me < np ? pg[me].machine : 0, st.machine,
              me < np ? pg[me].answering : 0, me < np ? pg[me].threads : 0, mem.dos_kb);
    }
    {
        unsigned char ev[64];
        unsigned long t0, t1;
        int n;
        check("m-post", glos_post(7, 1, 2, 3) == 0, 0);
        n = glos_event(ev, sizeof ev, 500, 0);
        check("m-event", n > 0, "n=%d", n);
        glos_post(10, 0, 0, 0);                 /* (2026-12-13: a wait for WIN's events with a CORE one queued ends when
                                                   its time is up, in a machine too, its timer's interrupts let through
                                                   meanwhile: it went round for ever, smoke's APITEST) */
        t0 = glos_ticks();
        n = glos_event(ev, sizeof ev, 150, 1u << GLOS_AREA_WIN);
        t1 = glos_ticks();
        check("m-event-wait-other", n == 0 && t1 - t0 < 1000, "n=%d ms=%lu", n, t1 - t0);
        n = glos_event(ev, sizeof ev, 0, 0);
        check("m-event-wait-kept", n > 0 && ((struct glos_ev_post *)ev)->code == 10, "n=%d", n);
        t0 = _farpeekl(_dos_ds, 0x46C);
        r = glos_sleep(500);
        t1 = _farpeekl(_dos_ds, 0x46C);
        check("m-sleep", r == 0 && t1 - t0 >= 7 && t1 - t0 <= 12, "r=%d ticks=%lu", r, t1 - t0);   /* (9 in 500 ms:
                                                   its timer's interrupts came during the wait) */
    }
    {                                           /* (N6g.6b) FS: its machine's DOS, in batches on its own thread */
        static unsigned char buf[16384];
        static struct glos_fs_drive dr[26];
        static char paths[200];
        struct glos_fs_entry *e;
        struct glos_fs_sectors q;
        glos_handle l = 0;
        unsigned count = 0, i, c = 0;
        int k = 0, ok;
        r = glos_fs_list(&l, home, buf, sizeof buf, &count, 0);
        e = entry_named(buf, count, "APITEST.EXE");
        check("m-fs-list", r == 0 && l == 0 && count >= 2 && e && e->bytes_lo > 100000 && !(e->attr & GLOS_FA_FOLDER)
              && entry_named(buf, count, "JOBTOOL.EXE") && !entry_named(buf, count, "."), "r=%d count=%u", r, count);
        k += snprintf(paths + k, sizeof paths - k, "%s\\APITEST.EXE", home) + 1;
        k += snprintf(paths + k, sizeof paths - k, "%s\\NOPE.XXX", home) + 1;
        paths[k] = 0;
        r = glos_fs_info(paths, 2, buf, sizeof buf, 0);
        e = (struct glos_fs_entry *)buf;
        ok = r == 0 && !strcmp(e->name, "APITEST.EXE") && e->bytes_lo > 100000;
        e = GLOS_FS_NEXT(e);
        check("m-fs-info", ok && e->attr == GLOS_FA_NONE, "r=%d none=%x", r, e->attr);
        r = glos_fs_drives(0, dr, 26, &count);
        for (i = 0; i < count; i++)
            if (dr[i].letter == 'C')
                c = i + 1;
        check("m-fs-drives", r == 0 && c && dr[c - 1].kind == GLOS_DRIVE_HARD && dr[c - 1].total_kb > 1000,
              "r=%d count=%u C=%u", r, count, c);
        memset(&q, 0, sizeof q);
        q.size = sizeof q;
        r = glos_call(GLOS_FS_SECTORS, &q);
        check("m-fs-disk-refused", r == GLOS_E_REFUSED, "r=%d", r);     /* (the disk tools: the system VM's) */
    }
    {                                           /* (N6g.6b) JOB: a program run for it, its output, its end */
        static char out[2048];
        unsigned char ev[GLOS_EV_MAX];
        struct glos_job_status st;
        glos_handle j;
        int n = 0;
        out[0] = 0;
        j = glos_job_run(hp("%s\\JOBTOOL.EXE args one two"), 0, 0, GLOS_RUN_HIDDEN, 0, 0);
        r = job_take(j, out, sizeof out, 0, 0, 0, 60000, &st);
        no_cr(out);
        check("m-job-run", j && r && !strcmp(out, "3 [args] [one] [two]\n") && st.code == 0 && st.state == GLOS_JS_DONE,
              "j=%x err=%d r=%d out=%s code=%u", j, glos_error(), r, out, st.code);
        while (glos_event(ev, sizeof ev, 300, 1u << GLOS_AREA_JOB) > 0)
            n++;
        check("m-job-events", n + (int)job_events >= 2 && glos_close(j) == 0, "events=%d+%u", n, job_events);
    }
    {                                           /* (N6g.6b) WIN and DRAW's window calls: the system VM's own cases,
                                                   its window's pixels mapped into the machine's context */
        windows();
    }
    {                                           /* (N6g.6b) waits made again after its handler: a second's ACCEPT
                                                   and RECVFROM with nothing coming, its timer's ticks meanwhile (a
                                                   wait that held them had none) */
        unsigned char buf[16];
        unsigned addr = 0, port = 0, len = 0, ms0, ms1;
        unsigned long t0, t1;
        glos_handle l = glos_net_listen(7791, 2, 0), d = glos_net_datagram(7792, 0), c;
        int e;
        t0 = _farpeekl(_dos_ds, 0x46C), ms0 = glos_ticks();
        c = glos_net_accept(l, 1000, 0, &addr, &port);
        e = glos_error();
        t1 = _farpeekl(_dos_ds, 0x46C), ms1 = glos_ticks();
        check("m-accept-wait", l && !c && e == GLOS_E_NET_TIMEOUT && t1 - t0 >= 14 && t1 - t0 <= 26 && ms1 - ms0 >= 900
              && ms1 - ms0 <= 2500, "l=%x c=%x e=%d ticks=%lu ms=%u", l, c, e, t1 - t0, ms1 - ms0);
        t0 = _farpeekl(_dos_ds, 0x46C), ms0 = glos_ticks();
        e = glos_net_recvfrom(d, buf, sizeof buf, 1000, &addr, &port, &len);
        t1 = _farpeekl(_dos_ds, 0x46C), ms1 = glos_ticks();
        check("m-recvfrom-wait", d && e == -GLOS_E_NET_TIMEOUT && t1 - t0 >= 14 && t1 - t0 <= 26 && ms1 - ms0 >= 900
              && ms1 - ms0 <= 2500, "d=%x r=%d ticks=%lu ms=%u", d, e, t1 - t0, ms1 - ms0);
        glos_close(l);
        glos_close(d);
    }
    {                                           /* (N6g.6b step 7) waits that keep their state: a CONNECT to
                                                   TEST-NET's 192.0.2.1 (its SYN unanswered), a RESOLVE with a DNS
                                                   server nobody answers on; each its second and a half, cut and made
                                                   again (its socket, its lookup kept), its timer's ticks meanwhile */
        static char old[64];
        unsigned addr = 0, ms0, ms1, when = 0;
        unsigned long t0, t1;
        glos_handle c;
        int e, set = 0;
        t0 = _farpeekl(_dos_ds, 0x46C), ms0 = glos_ticks();
        c = glos_net_connect(192u | 0u << 8 | 2u << 16 | 1u << 24, 80, 1500, 0);
        e = glos_error();
        t1 = _farpeekl(_dos_ds, 0x46C), ms1 = glos_ticks();
        check("m-connect-wait", !c && e == GLOS_E_NET_TIMEOUT && t1 - t0 >= 22 && t1 - t0 <= 36 && ms1 - ms0 >= 1400
              && ms1 - ms0 <= 3500, "c=%x e=%d ticks=%lu ms=%u", c, e, t1 - t0, ms1 - ms0);
        old[0] = 0;
        glos_setting_get("net", "dns", old, sizeof old, &set);
        e = glos_setting_set("net", "dns", "10.0.2.99", &when, 0, 0);
        glos_sleep(300);                        /* (the net thread applies it) */
        t0 = _farpeekl(_dos_ds, 0x46C), ms0 = glos_ticks();
        e = glos_net_resolve("nobody.example", 1500, &addr);
        t1 = _farpeekl(_dos_ds, 0x46C), ms1 = glos_ticks();
        glos_setting_set("net", "dns", set ? old : 0, &when, 0, 0);    /* (unset if it was: not "", ROSS 12-14) */
        check("m-resolve-wait", e == GLOS_E_NET_TIMEOUT && t1 - t0 >= 22 && t1 - t0 <= 36 && ms1 - ms0 >= 1400
              && ms1 - ms0 <= 3500, "r=%d ticks=%lu ms=%u", e, t1 - t0, ms1 - ms0);
    }
    settings();                                 /* (N6g.6b) SETTINGS and IDLE: GLOS.CFG's, the PC's (as the system
                                                   VM's apps change them) */
    clipboard();                                /* (N6g.6b) CLIP: the desktop's clipboard */
    shell();                                    /* (N6g.6b) SHELL but DESKTOP: the tray, notifications, Help, opening,
                                                   the Start menu's entries */
    snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
    com1(line);
    if (hold) {                                 /* (machine hold) asleep as an app until GLOS ends it: glos exit's
                                                   wait for the last app (a machine's app ends with its machine) */
        int sel = 0, seg = __dpmi_allocate_dos_memory(0x2000, &sel), wc = -1;   /* (N6g.6c: a WC range left */
        unsigned at = seg > 0 ? (((unsigned)seg << 4) + 0xFFFF) & ~0xFFFFu : 0;     /* in place, given back */
                                                                                    /* by its machine's end) */
        if (at && at + 0x10000 <= ((unsigned)seg << 4) + 0x20000)
            wc = glos_cache(at, 0x10000, GLOS_CACHE_WC);
        snprintf(line, sizeof line, "HX-APITEST hold app=%u wc=%d\r\n", glos_app(), wc);
        com1(line);
        for (;;)
            glos_sleep(1000);
    }
    return fails > 99 ? 99 : fails;
}

int main(int argc, char **argv)
{
    char line[64];
    find_home(argv[0]);
    if (argc > 2 && !strcmp(argv[1], "early")) {  /* (N6g.6b) an app that ends before its INIT: a line, then code N
                                                   (the desktop's notification of an app that can't start) */
        printf("APITEST early: C:\\TEST\\NEEDED.DAT can't be opened\n");
        return atoi(argv[2]);
    }
    if (argc > 1 && !strcmp(argv[1], "machine"))
        return machine_mode(argc > 2 && !strcmp(argv[2], "hold"));
    if (argc > 1 && !strcmp(argv[1], "usblist"))         /* (2.37: usbtest.py's look at USB_LIST) */
        return usblist_mode();
    if (argc > 1 && !strcmp(argv[1], "netifs"))          /* (2.38: usbtest.py's look at NETIFS' link) */
        return netifs_mode();
    if (argc > 1 && !strcmp(argv[1], "drivewatch"))      /* (2.35, U7: usbtest.py's watcher) */
        return drivewatch_mode(argc > 2 ? (unsigned)atoi(argv[2]) : 0);
    if (argc > 1 && !strcmp(argv[1], "mods")) {     /* (2.32, the shlib suite) MODULES' cases alone, before INIT:
                                                       INFO and MAP with GUI.SHL in GLOS's folder, as before() has
                                                       them */
        modules_case("");
        snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
        com1(line);
        printf("APITEST mods pass=%d fail=%d\n", pass, fails);
        return fails > 99 ? 99 : fails;
    }
    if (argc > 1 && !strcmp(argv[1], "shell"))
        return shell_mode();
    if (argc > 1 && !strcmp(argv[1], "store"))
        return store_mode();
    if (argc > 1 && !strcmp(argv[1], "clean"))
        return clean_mode();
    if (argc > 1 && !strcmp(argv[1], "job"))
        return job_mode();
    if (argc > 1 && !strcmp(argv[1], "audio"))
        return audio_mode(argc > 2 && !strcmp(argv[2], "loop"));
    if (argc > 1 && !strcmp(argv[1], "sndsess"))
        return sndsess_mode();
    if (argc > 2 && !strcmp(argv[1], "sec"))
        return sec_mode(argv[2]);
    if (argc > 1 && !strcmp(argv[1], "dbg"))
        return dbg_mode(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "capchild"))
        return capchild_mode();
    if (argc > 3 && !strcmp(argv[1], "endchild"))      /* (2.40: "May we end?") */
        return endchild_mode(argv[2], (unsigned)atoi(argv[3]));
    if (argc > 1 && !strcmp(argv[1], "cap"))
        return cap_mode();
    if (argc > 1 && !strcmp(argv[1], "net"))
        return net_mode(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "midi"))
        return midi_mode(argc > 2 && !strcmp(argv[2], "mpu"));
    if (argc > 2 && !strcmp(argv[1], "sched"))
        return sched_mode(argv[2]);
    if (argc > 1 && (strstr(argv[1], ".ZZT") || strstr(argv[1], ".zzt") || !strcmp(argv[1], "said") || !strcmp(argv[1], "with")))
        return opened_mode(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "win"))
        return interactive();
    if (argc > 1 && !strcmp(argv[1], "set"))
        return setting_mode();
    if (argc > 3 && !strcmp(argv[1], "dnd"))
        return dnd_mode(argv[2], atoi(argv[3]));
    if (argc > 1 && !strcmp(argv[1], "lfn"))
        return lfn_mode();
    if (argc > 1 && !strcmp(argv[1], "present"))
        return present_mode();
    if (argc > 2 && !strcmp(argv[1], "presentspin"))     /* (2026-12-19: presents back to back) */
        return presentspin_mode((unsigned)atoi(argv[2]));
    if (argc > 1 && !strcmp(argv[1], "svc")) { /* (2.33) a background app for sys()'s SERVICE_LIST: until its
                                                   service is ended (an app from its start: INIT names it) */
        glos_init("API test service", "apitest", "Tests");
        for (;;)
            glos_sleep(60000);
    }
    before();
    init();
    if (glos_app()) {
        calls();
        events();
        timers();
        windows();
        settings();
        clipboard();
        files(argc > 2 && !strcmp(argv[1], "many") ? (unsigned)atoi(argv[2]) : 300);
        fs_defrag();
        shell();
        sys();
    }
    snprintf(line, sizeof line, "HX-APITEST done pass=%d fail=%d\r\n", pass, fails);
    com1(line);
    return fails > 99 ? 99 : fails;
}
