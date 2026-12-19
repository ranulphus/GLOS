/* The desktop and GLOS's updates (docs/v1/update-plan.md 3, the owner's choices of 2026-12-16: downloaded in the
 * background, installed at the next restart; "As built: the desktop's side, updates"). UPDATE (apps/update, GLOS's)
 * stages a release in GLOS's UPDATE folder and names it in UPDATE\PENDING.TXT; the next start installs it
 * (kernel/core/update.c): INSTALLED.TXT, KEEP.TXT while its kernel is on trial, FAILED.TXT if it was put back. Here:
 *   - the tray's icon while an update is staged (desktray.c draws it: "GLOS V is ready: restart to install"), its
 *     menu: Restart to install GLOS V, What's new... (the release's notes, MANIFEST.TXT's line, as a notice), Later;
 *     twice: the Control Panel's Updates page;
 *   - a notice when one is staged, "GLOS V is ready", its button Restart (deskshell_note_act: a notice's one button);
 *   - after a restart, "GLOS was updated to V" (once its kernel is kept) or "The update to V didn't start, so GLOS
 *     went back to W" (FAILED.TXT's why; W its back:, else this kernel's build);
 *   - Restart: as the Start menu's Restart the PC (FILES' apps/shared/endflow.c; Desktop 12-19), lines of GLOS's shell
 *     (kernel/shell/shsess.c; sshd.c's): glos reboot --update --check first; DOS programs it would end, a pop-up names
 *     them and asks ("These DOS programs will be ended: WP.EXE. Restart to install GLOS V anyway?"), Restart anyway
 *     runs glos reboot --update --end-dos; none, glos reboot --update. GLOS asks its apps then (API 2.40: their
 *     questions say "restart to install an update"), a notice kept up to date from the lines while it does
 *     ("Restarting to install GLOS V: waiting for Notepad..."); the session kept to its end (freed sooner, the
 *     asking would be dropped). A refusal, the notice's words ("Notepad cancelled the restart. The update is still
 *     ready.").
 * Each notice once: UPDATE\TOLD.TXT keeps the versions told (updwords.c decides). A line each in the log: "GLOS-DESK
 * update ready|installed|failed|restart V".
 *
 * The disk is never the desktop's to wait on: UPDATE is read by a thread of its own (a look), at the desktop's start
 * (three seconds after its first turn) and once a minute (the update service posts no notification: this file's
 * notice is the only one, GLOS's updfix); GLOS's folder on the file system's own drive alone (a BIOS disk's would go through DOS: never
 * looked at). A look reads PENDING.TXT (and the release's notes when it names another), and INSTALLED, KEEP and
 * FAILED.TXT until no kernel is on trial; TOLD.TXT once. */
#include <string.h>

#include "deskint.h"
#include "io.h"
#include "kapi.h"
#include "kfile.h"
#include "kprintf.h"
#include "mm.h"
#include "popmenu.h"
#include "sched.h"
#include "shsess.h"
#include "timer.h"
#include "updwords.h"
#include "vm.h"

#define LOOK_FIRST (3 * 1024u)          /* the first look, so long after the desktop's first turn (ticks) */
#define LOOK_EVERY (60 * 1024u)         /* then once a minute */
#define TEXT 1024u                      /* a file's first bytes read (a manifest's header) */

/* A look's results: its thread's until `done`, then the desktop's until the next look. */
static struct {
    struct updw_state s;
    struct updw_told told;
    char notes[UPDW_NOTES], why[UPDW_WHY], back[UPDW_VER];
    u32 tell;                           /* UPDW_TELL_ */
    u8 native, told_read, settled;      /* GLOS's folder the file system's own; TOLD.TXT read; no kernel on trial */
} lk;
static volatile u8 busy, done;          /* a look's thread under way; its results ready */

/* The desktop's thread's alone. */
static char pending[UPDW_VER], notes[UPDW_NOTES];
static u8 off;                          /* GLOS's folder isn't the file system's own: never looked at */
static u32 first_turn, last_look;

enum { GO_RESTART = 1, GO_ANYWAY, GO_NEWS, GO_LATER };

static void home_of(char *out, u32 room)
{
    u32 n;
    vm_glos_home(out, room);
    n = (u32)strlen(out);
    if (n && out[n - 1] == '\\')
        out[n - 1] = 0;
}

/* ---- the look, on a thread of its own */

/* home's UPDATE\name read into b (TEXT - 1 bytes at most, a NUL after): 1 if it is there. */
static int read_upd(const char *home, const char *name, char *b)
{
    char path[140];
    int n;
    ksnprintf(path, sizeof path, "%s\\UPDATE\\%s", home, name);
    n = kfile_read(path, b, TEXT - 1);
    b[n > 0 ? n : 0] = 0;
    return n >= 0;
}

static void look_thread(void *arg)
{
    char home[80], *b = kmalloc(TEXT), v[UPDW_VER], name[UPDW_VER + 16];
    (void)arg;
    home_of(home, sizeof home);
    lk.tell = 0;
    lk.native = home[0] && kfile_native(home);
    if (lk.native && b) {                       /* (no memory now: nothing new, looked at again in a minute) */
        if (!read_upd(home, "PENDING.TXT", b) || !updw_pending(b, v, sizeof v))
            v[0] = 0;
        if (strcmp(v, lk.s.pending)) {          /* (another staged: its notes) */
            memcpy(lk.s.pending, v, sizeof v);
            lk.notes[0] = 0;
            ksnprintf(name, sizeof name, "%s\\MANIFEST.TXT", v);
            if (v[0] && read_upd(home, name, b))
                updw_notes(b, lk.notes, sizeof lk.notes);
        }
        if (!lk.settled) {                      /* (the last start's install: until no kernel is on trial) */
            if (!read_upd(home, "INSTALLED.TXT", b) || !updw_installed(b, lk.s.installed, sizeof lk.s.installed))
                lk.s.installed[0] = 0;
            lk.s.trial = (u8)read_upd(home, "KEEP.TXT", b);
            if (!read_upd(home, "FAILED.TXT", b)
                || !updw_failed(b, lk.s.failed, sizeof lk.s.failed, lk.why, sizeof lk.why, lk.back, sizeof lk.back))
                lk.s.failed[0] = 0;
            lk.settled = !lk.s.trial;
        }
        if (!lk.told_read) {
            if (read_upd(home, "TOLD.TXT", b))
                updw_told_read(b, &lk.told);
            lk.told_read = 1;
        }
        if ((lk.tell = updw_decide(&lk.s, &lk.told)) != 0) {     /* (said once: kept before it is said) */
            char path[140];
            ksnprintf(path, sizeof path, "%s\\UPDATE\\TOLD.TXT", home);
            kfile_write(path, b, updw_told_make(&lk.told, b, TEXT));
        }
    }
    if (b)
        kfree(b);
    __asm__ volatile("" ::: "memory");          /* (lk whole before the desktop is told) */
    done = 1;
    desk_kick();
    thread_exit();
}

/* ---- the restart: glos reboot --update, lines of a shell (as the Start menu's Restart the PC runs them) */

enum { RB_CHECK = 1, RB_ASK };
static struct shsess *rb;               /* the line under way: kept to its end (its free drops an asking) */
static u8 rb_kind;                      /* RB_ */
static char rb_err[128];                /* its errors: a refusal's words */
static u32 rb_nerr, rb_note;            /* ...; the notice while GLOS asks (deskshell_note_put's) */
static struct updw_ask ra;              /* its lines followed: the DOS programs, the apps asked */

static void rb_kick(void *arg)
{
    (void)arg;
    desk_kick();
}

static void rb_run(const char *line, u8 kind)
{
    memset(&ra, 0, sizeof ra);
    rb_kind = kind;
    rb_nerr = 0;
    if (!(rb = shsess_exec(line, rb_kick, 0)))
        deskshell_note("Restart", "GLOS couldn't begin its restart: there is no memory for it now.");
}

static void restart_go(void)
{
    if (rb)
        return;                                 /* (under way) */
    kprintf("GLOS-DESK update restart %s\n", pending);
    rb_note = 0;
    rb_run("glos reboot --update --check", RB_CHECK);
}

static void chosen(struct wm *m, u32 data);

/* --check named DOS programs: asked about, at the icon */
static void dos_ask(struct wm *m)
{
    struct popmenu *pm = deskpop_begin(m);
    struct gfx_rect r;
    char t[PM_TEXT];
    u32 i;
    int below;
    s32 edge = wm_bar_edge(m, &below);
    updw_dos_head(ra.ndos, t, sizeof t);
    pm_add(pm, t, PMI_TEXT, 0);
    for (i = 0; i < ra.ndos && i < UPDW_DOS; i++)
        pm_add(pm, ra.dos[i], PMI_TEXT, 0);
    if (ra.ndos > UPDW_DOS) {
        updw_more_line(ra.ndos - UPDW_DOS, t, sizeof t);
        pm_add(pm, t, PMI_TEXT, 0);
    }
    updw_dos_ask(pending, t, sizeof t);
    pm_add(pm, t, PMI_TEXT, 0);
    pm_add(pm, "", PMI_SEP, 0);
    pm_add(pm, "&Restart anyway", 0, GO_ANYWAY);
    pm_add(pm, "&Cancel", 0, GO_LATER);
    kprintf("GLOS-DESK update restart dos=%u\n", ra.ndos);
    deskpop_show(m, desktray_update_at(m, &r) ? r.x : m->w, edge, !below, chosen);
}

static void restart_turn(struct wm *m)
{
    char b[64], text[128];
    u32 n, i;
    int code = 0, end, tell = 0;
    if (!rb)
        return;
    end = shsess_ended(rb, &code);              /* (first: then all it wrote is there to read) */
    while ((n = shsess_read(rb, 1, (u8 *)b, sizeof b)) != 0)
        for (i = 0; i < n; i++)
            if (rb_nerr + 1 < sizeof rb_err)
                rb_err[rb_nerr++] = b[i];
    rb_err[rb_nerr] = 0;
    while ((n = shsess_read(rb, 0, (u8 *)b, sizeof b)) != 0)
        tell |= updw_ask_feed(&ra, b, n, 0);
    tell |= updw_ask_feed(&ra, "", 0, end);
    if (tell && rb_kind == RB_ASK) {            /* (GLOS asks its apps: the notice as the lines have it) */
        updw_ask_notice(pending, &ra, text, sizeof text);
        rb_note = deskshell_note_put(rb_note, "Restart", text, 60);
    }
    if (!end)
        return;
    shsess_free(rb);
    rb = 0;
    if (rb_kind == RB_CHECK) {
        if (updw_check_asks(code, &ra))
            dos_ask(m);
        else
            rb_run("glos reboot --update", RB_ASK);
    } else if (code) {                          /* (0: GLOS may end, and the PC restarts) */
        kprintf("GLOS-DESK update restart refused code=%d\n", code);
        updw_refused(rb_err, text, sizeof text);
        rb_note = deskshell_note_put(rb_note, "Restart", text, 0);
    }
}

static void chosen(struct wm *m, u32 data)
{
    char title[48], text[128];
    (void)m;
    if (!pending[0])
        return;                                 /* (gone since: installed by another way, or put aside) */
    if (data == GO_RESTART) {
        restart_go();
    } else if (data == GO_ANYWAY && !rb) {      /* (the DOS programs ended, the apps still asked) */
        kprintf("GLOS-DESK update restart anyway\n");
        rb_run("glos reboot --update --end-dos", RB_ASK);
    } else if (data == GO_NEWS && notes[0]) {
        updw_news_notice(pending, notes, title, sizeof title, text, sizeof text);
        deskshell_note_act(title, text, 0, 0, 0, 20);
    }
}

static void ready_pressed(struct wm *m, u32 arg)   /* the notice's Restart */
{
    (void)arg;
    chosen(m, GO_RESTART);
}

void deskupd_press(struct wm *m, int what, const struct gfx_rect *r, s32 edge, int below)
{
    struct popmenu *pm;
    char t[PM_TEXT];
    if (!pending[0])
        return;
    if (what == 2) {                            /* twice: the Control Panel's Updates page */
        api2_shell_start("CONTROL.EXE", "update");
        return;
    }
    pm = deskpop_begin(m);
    updw_menu_restart(pending, t, sizeof t);
    pm_add(pm, t, rb ? PMI_OFF : 0, GO_RESTART);
    if (notes[0])
        pm_add(pm, "&What's new...", 0, GO_NEWS);
    pm_add(pm, "", PMI_SEP, 0);
    pm_add(pm, "&Later", 0, GO_LATER);
    deskpop_show(m, r->x, edge, !below, chosen);
}

int deskupd_tip(char *tip, u32 room)
{
    tip[0] = 0;
    if (!pending[0])
        return 0;
    updw_tip(pending, tip, room);
    return 1;
}

/* ---- each turn */

static void news(void)                          /* a look's end: the icon's version, and what is news */
{
    char title[48], text[128];
    __asm__ volatile("" ::: "memory");          /* (lk as its thread left it) */
    if (!lk.native) {
        off = 1;                                /* (GLOS's folder on a disk the file system doesn't have: unread) */
        kprintf("GLOS-DESK update look off why=folder-not-native\n");
        return;
    }
    memcpy(pending, lk.s.pending, sizeof pending);     /* (the icon follows: desktray.c) */
    memcpy(notes, lk.notes, sizeof notes);
    if (lk.tell & UPDW_TELL_INSTALLED) {
        kprintf("GLOS-DESK update installed %s\n", lk.s.installed);
        updw_installed_notice(lk.s.installed, title, sizeof title, text, sizeof text);
        deskshell_note(title, text);
    }
    if (lk.tell & UPDW_TELL_FAILED) {
        const char *back = lk.back[0] ? lk.back : api2_build();
        kprintf("GLOS-DESK update failed %s back=%s\n", lk.s.failed, back);
        updw_failed_notice(lk.s.failed, back, lk.why, title, sizeof title, text, sizeof text);
        deskshell_note_act(title, text, 0, 0, 0, 15);
    }
    if (lk.tell & UPDW_TELL_READY) {
        kprintf("GLOS-DESK update ready %s\n", pending);
        updw_ready_notice(pending, title, sizeof title, text, sizeof text);
        deskshell_note_act(title, text, "Restart", ready_pressed, 0, 15);
    }
}

void deskupd_turn(struct wm *m)
{
    u32 now = timer_ticks();
    if (!first_turn)
        first_turn = now | 1;
    restart_turn(m);
    if (done) {
        done = 0;
        busy = 0;
        last_look = now | 1;
        news();
    }
    if (busy || off || !updw_look_due(now, first_turn, last_look, 0, LOOK_FIRST, LOOK_EVERY))
        return;
    busy = 1;
    if (!thread_create_sized("updlook", PRIO_NORMAL, look_thread, 0, SHELL_STACK)) {
        busy = 0;
        last_look = now | 1;                    /* (no memory now: a minute on) */
    }
}
