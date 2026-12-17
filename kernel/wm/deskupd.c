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
 *   - Restart: if programs are open (windows of apps), a pop-up names them and asks; then glos reboot, as the Start
 *     menu's Restart the PC runs it (a shell's line: kernel/shell/shsess.c, sshd.c's checks: refused while a DOS job
 *     runs or waits, the apps asked to end first), its refusal a notice.
 * Each notice once: UPDATE\TOLD.TXT keeps the versions told (updwords.c decides). A line each in the log: "GLOS-DESK
 * update ready|installed|failed|heard|restart V".
 *
 * The disk is never the desktop's to wait on: UPDATE is read by a thread of its own (a look), at the desktop's start
 * (three seconds after its first turn), at once when the update service's notification comes (desk_update_heard,
 * from api2shell.c's NOTIFY: the service's own notification is never shown, this file's in its place), and once a
 * minute otherwise; GLOS's folder on the file system's own drive alone (a BIOS disk's would go through DOS: never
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
#define SHOWN 3                         /* programs named by the restart's question */

/* A look's results: its thread's until `done`, then the desktop's until the next look. */
static struct {
    struct updw_state s;
    struct updw_told told;
    char notes[UPDW_NOTES], why[UPDW_WHY], back[UPDW_VER];
    u32 tell;                           /* UPDW_TELL_ */
    u8 native, told_read, settled;      /* GLOS's folder the file system's own; TOLD.TXT read; no kernel on trial */
} lk;
static volatile u8 busy, done;          /* a look's thread under way; its results ready */
static volatile u8 heard;               /* the update service's notification: a look at once */
static char heard_ver[UPDW_VER];        /* ... its version (interrupts off while it is written) */

/* The desktop's thread's alone. */
static char pending[UPDW_VER], notes[UPDW_NOTES];
static u8 off;                          /* GLOS's folder isn't the file system's own: never looked at */
static u32 first_turn, last_look, heard_ids;

enum { GO_RESTART = 1, GO_SURE, GO_NEWS, GO_LATER };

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

u32 desk_update_heard(const char *prog, const char *title)
{
    char v[UPDW_VER];
    u32 f;
    if (off || !updw_service_note(prog, title, v, sizeof v))
        return 0;                               /* (never looked at: the service's own notification is shown) */
    f = irq_save();
    memcpy(heard_ver, v, sizeof v);
    heard = 1;
    heard_ids = (heard_ids + 1) & 0xFFFFFF;
    irq_restore(f);
    desk_kick();
    return 0x7F000000u | heard_ids;             /* (none of notes.c's: they count up from 1) */
}

/* ---- the restart: glos reboot, a shell's line (as the Start menu's Restart the PC runs it) */

static struct shsess *rb;
static char rb_words[160];
static u32 rb_n;

static void rb_kick(void *arg)
{
    (void)arg;
    desk_kick();
}

static void restart_go(void)
{
    kprintf("GLOS-DESK update restart %s\n", pending);
    if (rb)
        return;                                 /* (under way) */
    rb_n = 0;
    rb_words[0] = 0;
    if (!(rb = shsess_exec("glos reboot", rb_kick, 0)))
        deskshell_note("Restart", "GLOS couldn't begin its restart: there is no memory for it now.");
}

static void restart_turn(void)
{
    u8 b[64];
    u32 n, i;
    int s, code;
    if (!rb)
        return;
    for (s = 1; s >= 0; s--)                    /* (its errors first: glos reboot's refusal) */
        while ((n = shsess_read(rb, s, b, sizeof b)) != 0)
            for (i = 0; i < n; i++)
                if (rb_n + 1 < sizeof rb_words)
                    rb_words[rb_n++] = (char)b[i];
    rb_words[rb_n] = 0;
    if (!shsess_ended(rb, &code))
        return;
    shsess_free(rb);
    rb = 0;
    if (code) {                                 /* (0: the apps are asked to end, then the PC restarts) */
        char text[128];
        kprintf("GLOS-DESK update restart refused code=%d\n", code);
        updw_refused(rb_words, text, sizeof text);
        deskshell_note("Restart", text);
    }
}

static void chosen(struct wm *m, u32 data);

/* Restart, chosen: asked first if programs are open (their windows: an app's own on the task bar), at the icon. */
static void restart_ask(struct wm *m)
{
    struct popmenu *pm = 0;
    struct wm_window *w, *v;
    struct gfx_rect r;
    char t[PM_TEXT];
    u32 n = 0;
    int below;
    s32 edge = wm_bar_edge(m, &below);
    for (w = m->bottom; w; w = w->above) {
        if (!w->owner || w->parent || (w->flags & (WF_NOBAR | WF_POPUP | WF_DESKTOP | WF_EMBED))
            || !(w->flags & (WF_SHOWN | WF_MIN)))
            continue;
        for (v = m->bottom; v != w && !(v->owner == w->owner && !v->parent
                                        && !(v->flags & (WF_NOBAR | WF_POPUP | WF_DESKTOP | WF_EMBED))
                                        && (v->flags & (WF_SHOWN | WF_MIN))); v = v->above) ;
        if (v != w)
            continue;                           /* (a program once, whatever its windows) */
        if (!n) {
            pm = deskpop_begin(m);
            ksnprintf(t, sizeof t, "Restart to install GLOS %s?", pending);
            pm_add(pm, t, PMI_TEXT, 0);
            pm_add(pm, "These programs will be closed:", PMI_TEXT, 0);
        }
        if (++n <= SHOWN) {
            updw_program_line(w->title[0] ? w->title : "A program", t, sizeof t);
            pm_add(pm, t, PMI_TEXT, 0);
        }
    }
    if (!n) {
        restart_go();
        return;
    }
    if (n > SHOWN) {
        updw_more_line(n - SHOWN, t, sizeof t);
        pm_add(pm, t, PMI_TEXT, 0);
    }
    pm_add(pm, "", PMI_SEP, 0);
    pm_add(pm, "&Restart now", 0, GO_SURE);
    pm_add(pm, "&Cancel", 0, GO_LATER);
    kprintf("GLOS-DESK update restart asked programs=%u\n", n);
    deskpop_show(m, desktray_update_at(m, &r) ? r.x : m->w, edge, !below, chosen);
}

static void chosen(struct wm *m, u32 data)
{
    char title[48], text[128];
    if (!pending[0])
        return;                                 /* (gone since: installed by another way, or put aside) */
    if (data == GO_RESTART) {
        restart_ask(m);
    } else if (data == GO_SURE) {
        restart_go();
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
    u32 now = timer_ticks(), f;
    (void)m;
    if (!first_turn)
        first_turn = now | 1;
    restart_turn();
    if (done) {
        done = 0;
        busy = 0;
        last_look = now | 1;
        news();
    }
    if (heard && !busy) {                       /* (logged here: kprintf never on the app's call) */
        char v[UPDW_VER];
        f = irq_save();
        memcpy(v, heard_ver, sizeof v);
        irq_restore(f);
        kprintf("GLOS-DESK update heard %s\n", v);
    }
    if (busy || off || !updw_look_due(now, first_turn, last_look, heard, LOOK_FIRST, LOOK_EVERY))
        return;
    heard = 0;
    busy = 1;
    if (!thread_create_sized("updlook", PRIO_NORMAL, look_thread, 0, SHELL_STACK)) {
        busy = 0;
        last_look = now | 1;                    /* (no memory now: a minute on) */
    }
}
