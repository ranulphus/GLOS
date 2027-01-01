/* DASH: GLOS's games dashboard (docs/v1/apps/dashboard-plan.md), full screen (GLOS_WS_FULL): the Library, the Store,
 * the Hardware, the Controllers and the System, one window's pages, driven by a pad, the keys or a mouse.
 *
 * Step D1's first part, its frame (the plan's 2.1, 3 and 7):
 *   - the header: GLOS's wordmark; the tabs; at the right the pad's mark while a pad is plugged in (GLOS_EV_PAD's
 *     news), the network's (NETIFS: up with an address, its link not down; looked at every 5 seconds) and the clock
 *     (as [region] writes times);
 *   - each tab a page of its own, empty for now but for what it will hold and the step that brings it;
 *   - the footer: the pad's buttons that do something on the tab and their words (A Launch, X Config, B Back on the
 *     Library; A Select, X Preview, B Back on the Store), and the pills: the PC's processor (SYSTEM's name and the
 *     clock GLOS measured) and its sound card (glos audio's), facts.c's words;
 *   - the two looks (look.c): full at 16 or 32 bits on a PC that rates (CPURATE's 1 or more: a Pentium II 300), as
 *     the desktop's effects have it (kernel/wm/desk.c: [desktop] effects on or off says, auto the rule), flat
 *     otherwise; sizes from the screen's height; made again when the screen's size or the setting changes;
 *   - the keys (the toolkit's: gui_window_spatial, gui_pads): the arrows, a pad's D-pad and left stick move the focus
 *     to the nearest that way; Enter, Space or A chooses the focused tab; Ctrl+Page Up and Down, Ctrl+Tab, LB and RB
 *     the tab before and after (round); Esc, Backspace or B back: in a page, to its tab; at a tab's top, as an app
 *     on the desktop, the dashboard ends; as the shell, nothing (it can't end the shell).
 *
 * D1's second part, the shell (the plan's 4; GLOS's API 2.46): started with no argument, as GLOS starts it in
 * dashboard mode (and as Files is the desktop's shell with none), DASH asks to be the shell (GLOS_SHELL_DESKTOP);
 * refused (Files or another is the shell), it is an app on the desktop. A tab's name as its argument: an app always.
 * As the shell: the Guide button, Win+G, the Windows key and Ctrl+Esc (GLOS_SHELL_GUIDE, _LAUNCH) bring it in front at
 * the Library's top; Ctrl+Alt+Del (_TASKS) Monitor's task list (the dashboard's own list is D4's); the System page's
 * Switch to desktop hands the shell to FILES.EXE (SHELL HANDOVER). Told it went (GLOS_SHELL_HANDED, x 0), DASH is an
 * app from then: on a PC of 24 MB or more it stays, minimised (the plan's answer to question 3: back at once by the
 * Guide, Files' to bring in front: a hidden window can't be given the focus by another program), else it ends; told
 * Files didn't register in 30 s (x 1), it says so and stays the shell.
 *
 *   DASH [library|store|hardware|controllers|system]     (the tab it starts at, as an app; none: the shell if it may)
 *
 * "DASH ..." lines on stdout for the tests: start, shell, look, tab, focus, pad, network, guide, launcher, handover,
 * handed, end. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <glos/glos.h>
#include <glos/gui.h>

#include "facts.h"
#include "look.h"

enum { T_LIBRARY, T_STORE, T_HARDWARE, T_CONTROLLERS, T_SYSTEM, TABS };
static const char *const tab_words[TABS] = { "library", "store", "hardware", "controllers", "system" };
static const char *const tab_names[TABS] = { GUI_N("Library"), GUI_N("Store"), GUI_N("Hardware"), GUI_N("Controllers"),
                                             GUI_N("System") };
/* What each page will hold, and the plan's step that brings it. */
static const char *const tab_coming[TABS] = {
    GUI_N("Coming in D2: your games on a shelf, Quick Launch, and PLAY NATIVE"),
    GUI_N("Coming in D5: GLOS's free games, and games from your own disks"),
    GUI_N("Coming in D4: this PC for games: its processor, memory, display and sound"),
    GUI_N("Coming in D4: the pads plugged in, live, and their mappings"),
    GUI_N("Coming in D4: what GLOS starts with, the look, updates, restart") };
/* The pad's buttons that do something on each tab (the plan's 2.1: A, X and B as in the owner's pictures). */
enum { H_A, H_X, H_B };
static const struct { int n; int hint[3]; const char *say[3]; } tab_hints[TABS] = {
    { 3, { H_A, H_X, H_B }, { GUI_N("Launch"), GUI_N("Config"), GUI_N("Back") } },
    { 3, { H_A, H_X, H_B }, { GUI_N("Select"), GUI_N("Preview"), GUI_N("Back") } },
    { 2, { H_A, H_B }, { GUI_N("Details"), GUI_N("Back") } },
    { 2, { H_A, H_B }, { GUI_N("Select"), GUI_N("Back") } },
    { 2, { H_A, H_B }, { GUI_N("Select"), GUI_N("Back") } } };

static struct gui_window *win;
static int tab;                                 /* the chosen tab */
static int built_w, built_h, built_full = -1;   /* the frame as it was last made */
static struct look_header hd;
static struct gui_widget *page[TABS], *hints_box;
static struct gui_widget *switch_btn;           /* the System page's Switch to desktop (the shell's), or NULL */
static int shell;                               /* DASH is the desktop's shell (registered at its start) */
static int handing;                             /* a hand-over to Files asked, its end not told yet */
static struct look_hint hints[3];               /* (the footer's canvases read them as they draw) */
static const char *says[3];
static char cpu_text[64], audio_text[64], clock_now[16];
static int pad_on[GLOS_PADS], net_on, ticks;

static void say(const char *what, const char *arg)
{
    printf("DASH %s %s\n", what, arg);
    fflush(stdout);
}

/* ---- the PC's facts (GLOS's) */

static void facts_read(void)
{
    struct glos_sys_system y;
    static char text[1024];
    unsigned len = 0;
    char cpu[48], audio[48];
    memset(&y, 0, sizeof y);
    if (glos_sys_stat(GLOS_STAT_SYSTEM, &y, sizeof y, NULL, NULL) != 0)
        memset(&y, 0, sizeof y);
    facts_cpu(y.cpu_name, y.cpu_family, y.cpu_mhz, cpu, sizeof cpu);
    snprintf(cpu_text, sizeof cpu_text, GUI_T("CPU: %s"), cpu);
    text[0] = 0;
    if (glos_sys_stat(GLOS_STAT_AUDIO, text, sizeof text - 1, &len, NULL) == 0 || len)
        text[len < sizeof text - 1 ? len : sizeof text - 1] = 0;
    facts_audio(text[0] ? text : NULL, audio, sizeof audio);
    snprintf(audio_text, sizeof audio_text, GUI_T("AUDIO: %s"), GUI_T(audio));
}

static int net_up(void)                         /* an interface carrying frames with its address, its link not down */
{
    struct glos_sys_netif n[4];
    int i, got = glos_sys_records(GLOS_STAT_NETIFS, n, sizeof n[0], 4);
    if (got < 0) {                              /* (a GLOS before NETIFS: NET's state) */
        struct glos_net_if f[2];
        unsigned count = 0;
        int r = glos_net_state(f, sizeof f, &count);
        if (r != 0 && r != GLOS_E_ROOM)
            return 0;
        for (i = 0; i < (int)count && i < 2; i++)
            if (f[i].flags & GLOS_NETIF_UP && f[i].address)
                return 1;
        return 0;
    }
    for (i = 0; i < got && i < 4; i++)
        if (n[i].up && n[i].ip && n[i].link != GLOS_LINK_DOWN)
            return 1;
    return 0;
}

static void clock_text(char *out, size_t room)  /* the time now as [region] writes it */
{
    struct glos_time t;
    struct glos_region r;
    unsigned s, h, m;
    memset(&t, 0, sizeof t);
    t.size = sizeof t;
    if (glos_time(&t) != 0) {
        snprintf(out, room, "--:--");
        return;
    }
    s = t.utc + (unsigned)t.offset;
    h = s / 3600 % 24, m = s / 60 % 60;
    if (glos_region(&r) == 0 && r.clock12)
        snprintf(out, room, "%u:%02u %s", h % 12 ? h % 12 : 12, m, h < 12 ? "AM" : "PM");
    else
        snprintf(out, room, "%02u:%02u", h, m);
}

static int clock_width(void)                    /* the widest time (its figures are all as wide: the face's) */
{
    const struct gfx_font *f = look_font(look_fs(22, 12), 1);
    int a = gui_text_w(f, "00:00 AM"), p = gui_text_w(f, "00:00 PM");
    struct glos_region r;
    if (glos_region(&r) != 0 || !r.clock12)
        return gui_text_w(f, "00:00") + 1;
    return (a > p ? a : p) + 1;
}

static int pads_any(void)
{
    int i;
    for (i = 0; i < GLOS_PADS; i++)
        if (pad_on[i])
            return 1;
    return 0;
}

/* The look by the desktop's rule: [desktop] effects on or off; auto, 16 or 32 bits on a PC that rates. */
static int look_full(int bpp)
{
    char v[16];
    int set = 0;
    if (glos_setting_get("desktop", "effects", v, sizeof v, &set) != 0)
        strcpy(v, "auto");
    if (!strcasecmp(v, "on"))
        return 1;
    if (!strcasecmp(v, "off"))
        return 0;
    return bpp >= 16 && glos_cpu_rating(NULL) >= 1;
}

/* ---- the frame */

static void hints_for(int t)
{
    static const char *const letter[3] = { "A", "X", "B" };
    const unsigned rgb[3] = { dl.c.green, dl.c.blue, dl.c.red };
    int i;
    for (i = 0; i < tab_hints[t].n; i++) {
        hints[i].letter = letter[tab_hints[t].hint[i]];
        hints[i].rgb = rgb[tab_hints[t].hint[i]];
        says[i] = GUI_T(tab_hints[t].say[i]);
    }
}

static void choose(int t);

static void tab_pressed(struct gui_widget *w, int what)
{
    if (what == GUI_ON_CLICK)
        choose(w->id);
}

static void switch_pressed(struct gui_widget *w, int what);

static void switch_add(struct gui_widget *pg)  /* (the shell's) System's Switch to desktop, under its words */
{
    struct gui_widget *row;
    gui_space(pg, 0, look_s(28));
    row = gui_hbox(pg, 0, 0);
    gui_space(row, 0, 0);
    switch_btn = look_button(row, GUI_T("Switch to desktop"),
                             look_btn_style(dl.c.panel, dl.c.text, dl.c.line, look_fs(17, 11), 1, look_s(18), look_s(7)));
    gui_on(switch_btn, switch_pressed, 0);
    gui_space(row, 0, 0);
}

static void build(void)
{
    const char *names[TABS];
    struct gui_widget *area, *row;
    int i, bpp = (int)win->s.fmt.bpp, full = look_full(bpp);
    gui_clear(win->root);
    switch_btn = NULL;
    look_init(win->w, win->h, bpp, full);
    look_ground(win->root);
    for (i = 0; i < TABS; i++)
        names[i] = GUI_T(tab_names[i]);
    clock_text(clock_now, sizeof clock_now);
    look_header(win->root, names, TABS, tab, pads_any(), net_on, clock_now, clock_width(), &hd);
    for (i = 0; i < TABS; i++) {
        hd.tab[i]->id = i;
        gui_on(hd.tab[i], tab_pressed, i);
    }
    area = gui_vbox(win->root, 0, 0);          /* (the pages, the chosen one shown) */
    gui_grow(area, 1);
    for (i = 0; i < TABS; i++) {
        page[i] = gui_vbox(area, 0, 0);
        gui_grow(page[i], 1);
        gui_space(page[i], 0, 0);
        row = gui_hbox(page[i], 0, 0);
        gui_space(row, 0, 0);
        look_label(row, GUI_T(tab_names[i]), look_fs(40, 18), 1, dl.c.text, 0);
        gui_space(row, 0, 0);
        gui_space(page[i], 0, look_s(12));
        row = gui_hbox(page[i], 0, 0);
        gui_space(row, 0, 0);
        look_label(row, GUI_T(tab_coming[i]), look_fs(17, 11), 0, dl.c.dim, 0);
        gui_space(row, 0, 0);
        if (i == T_SYSTEM && shell)
            switch_add(page[i]);
        gui_space(page[i], 0, 0);
        gui_visible(page[i], i == tab);
    }
    hints_for(tab);
    hints_box = look_footer(win->root, hints, says, tab_hints[tab].n, cpu_text, audio_text);
    built_w = win->w, built_h = win->h, built_full = full;
    gui_focus(hd.tab[tab]);
    printf("DASH look %dx%dx%d %s\n", win->w, win->h, bpp, full ? "full" : "flat");
    fflush(stdout);
}

static void choose(int t)
{
    if (t == tab || t < 0 || t >= TABS)
        return;
    look_tab_style(hd.tab[tab], 0);
    look_tab_style(hd.tab[t], 1);
    gui_visible(page[tab], 0);
    gui_visible(page[t], 1);
    tab = t;
    hints_for(t);
    look_footer_hints(hints_box, hints, says, tab_hints[t].n);
    gui_focus(hd.tab[t]);                       /* (the pages hold nothing that takes it yet: the tab keeps it) */
    say("tab", tab_names[t]);
}

/* ---- the window's and GLOS's news */

static int on_tabs(const struct gui_widget *f)  /* the focus on the strip of tabs: a tab's top */
{
    int i;
    for (i = 0; i < TABS; i++)
        if (f == hd.tab[i])
            return 1;
    return 0;
}

static int on_key(struct gui_window *w, struct gui_ev *e)
{
    if ((e->key == GUI_K_PGUP && e->mods == GLOS_MOD_CTRL)
        || (e->key == GUI_K_TAB && e->mods == (GLOS_MOD_CTRL | GLOS_MOD_SHIFT))) {
        choose((tab + TABS - 1) % TABS);        /* (LB) */
        return 1;
    }
    if ((e->key == GUI_K_PGDN && e->mods == GLOS_MOD_CTRL) || (e->key == GUI_K_TAB && e->mods == GLOS_MOD_CTRL)) {
        choose((tab + 1) % TABS);               /* (RB) */
        return 1;
    }
    if ((e->key == GUI_K_ESC || e->key == GUI_K_BACK) && !e->mods) {
        if (w->focus && !on_tabs(w->focus))
            gui_focus(hd.tab[tab]);             /* (B in a page: back to its tab, the page's top) */
        else if (!shell)
            gui_quit(0);                        /* (B at a tab's top: as an app on the desktop, the dashboard ends; as
                                                   the shell nothing: it can't end the shell) */
        return 1;
    }
    return 0;
}

/* ---- the shell's (the plan's 4; API 2.46) */

static void front(const char *why)             /* the Guide, the launcher's keys: in front, at the Library's top */
{
    glos_show(win->id, GLOS_WS_FULL);           /* (shown and given the keyboard, minimised or not) */
    choose(T_LIBRARY);
    gui_focus(hd.tab[T_LIBRARY]);
    say(why, tab_names[T_LIBRARY]);
}

static void switch_pressed(struct gui_widget *w, int what)     /* Switch to desktop: the shell handed to Files */
{
    int r;
    (void)w;
    if (what != GUI_ON_CLICK || handing || !shell)
        return;
    if ((r = glos_shell_handover("FILES.EXE", "")) != 0) {
        printf("DASH handover refused %d\n", r);
        fflush(stdout);
        gui_message(win, GUI_T("Switch to desktop"), GUI_T("GLOS couldn't start the desktop."), GUI_MB_OK);
        return;
    }
    handing = 1;
    say("handover", "FILES.EXE");
}

static unsigned memory_mb(void)
{
    struct glos_sys_memory m;
    memset(&m, 0, sizeof m);
    if (glos_sys_stat(GLOS_STAT_MEMORY, &m, sizeof m, NULL, NULL) != 0)
        return 0;
    return m.total_kb / 1024;
}

static void handed(int failed)                  /* GLOS_SHELL_HANDED: Files the shell (0), or not in 30 s (1) */
{
    handing = 0;
    if (failed) {
        say("handed", "failed");
        gui_message(win, GUI_T("Switch to desktop"), GUI_T("The desktop didn't start."), GUI_MB_OK);
        return;                                 /* (the shell still) */
    }
    shell = 0;
    if (switch_btn) {                           /* (an app now: no shell to hand over) */
        gui_visible(switch_btn, 0);
        gui_focus(hd.tab[tab]);
    }
    if (memory_mb() < 24) {                     /* (the plan's question 3: below 24 MB it ends) */
        say("handed", "end");
        gui_quit(0);
        return;
    }
    say("handed", "away");
    glos_show(win->id, GLOS_WS_MIN);            /* (kept, behind the desktop: the Guide brings it back) */
}

static void tasks(void)                         /* Ctrl+Alt+Del as the shell: Monitor's task list (D4: its own) */
{
    char cmd[160];
    snprintf(cmd, sizeof cmd, "%s\\MONITOR.EXE -tasks", glos_home());
    glos_job_run(cmd, glos_home(), 0, GLOS_RUN_HIDDEN, GLOS_RUNF_DETACH, 0);
    say("tasks", "MONITOR.EXE");
}

static void on_focus(struct gui_window *w, struct gui_widget *to)
{
    const char *t = to ? gui_get_text(to) : NULL;
    (void)w;
    say("focus", t && t[0] ? t : "-");
}

static void on_resize(struct gui_window *w)
{
    if (w->w != built_w || w->h != built_h)    /* (a new screen: the frame made again at its size) */
        build();
}

static void events(const struct glos_ev *ev)
{
    if (ev->kind == GLOS_EV_PAD) {              /* (a pad plugged in or taken out: its mark) */
        const struct glos_ev_pad *p = (const struct glos_ev_pad *)ev;
        int was = pads_any();
        if (p->index < GLOS_PADS)
            pad_on[p->index] = p->pad.present != 0;
        if (pads_any() != was) {
            gui_visible(hd.pad_box, pads_any());
            say("pad", pads_any() ? "on" : "off");
        }
    } else if (ev->kind == GLOS_EV_SHELL) {     /* (the shell's news: API 2.46's Guide and hand-over) */
        const struct glos_ev_shell *s = (const struct glos_ev_shell *)ev;
        if (s->what == GLOS_SHELL_GUIDE)
            front("guide");
        else if (s->what == GLOS_SHELL_LAUNCH)
            front("launcher");
        else if (s->what == GLOS_SHELL_TASKS)
            tasks();
        else if (s->what == GLOS_SHELL_HANDED)
            handed(s->x != 0);
    } else if (ev->kind == GLOS_EV_SETTING) {   /* ([desktop] effects: the look again, if it changed) */
        const struct glos_ev_setting *s = (const struct glos_ev_setting *)ev;
        if (!strcmp(s->section, "desktop") && !strcmp(s->key, "effects")
            && look_full((int)win->s.fmt.bpp) != built_full)
            build();
    }
}

static void tick(void *arg)                     /* each second: the clock; every fifth, the network */
{
    char t[16];
    (void)arg;
    clock_text(t, sizeof t);
    if (strcmp(t, clock_now)) {
        snprintf(clock_now, sizeof clock_now, "%s", t);
        gui_set_text(hd.clock, clock_now);
    }
    if (++ticks % 5 == 0 && net_up() != net_on) {
        net_on = !net_on;
        hd.net->user = net_on ? (void *)1 : NULL;
        gui_damage(hd.net);
        say("network", net_on ? "up" : "down");
    }
}

int main(int argc, char **argv)
{
    struct glos_pads q;
    int i, sw, sh;
    if (gui_init(argc, argv) != 0) {
        printf("DASH no GLOS\n");
        return 1;
    }
    for (i = 0; argc > 1 && i < TABS; i++)
        if (!strcasecmp(argv[1], tab_words[i]))
            tab = i;
    if (argc <= 1)                              /* (no tab named: the shell, if GLOS lets it be: refused when Files or
                                                   another is; a hand-over's new shell is let in) */
        shell = glos_shell(1) == 0;
    gui_screen_size(&sw, &sh);
    win = gui_window(GUI_T("Dashboard"), sw, sh, GUI_W_FIXED);
    win->on_key = on_key;
    win->on_resize = on_resize;
    win->on_focus = on_focus;
    gui_window_spatial(win, 1);                 /* (the arrows by direction: the plan's 8.1) */
    gui_pads(win, 1);                           /* (a pad as keys: 8.2) */
    gui_on_event(events);
    glos_setting_watch("desktop", 1);
    if (glos_pads(&q, 1) == 0)                  /* (what is plugged in now; GLOS_EV_PAD from here on) */
        for (i = 0; i < GLOS_PADS; i++)
            pad_on[i] = q.pad[i].present != 0;
    net_on = net_up();
    facts_read();
    gui_show(win, 1);
    glos_show(win->id, GLOS_WS_FULL);
    say("start", tab_names[tab]);
    if (shell)
        say("shell", "on");
    build();
    gui_idle(tick, NULL, 1000);
    gui_run();
    printf("DASH end\n");
    return 0;
}
