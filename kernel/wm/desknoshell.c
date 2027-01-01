/* The desktop with no shell (the Desktop session, 2026-12-20; docs/v1/shared-toolkit-plan.md, "As built (S8, fifth
 * batch)" 4). FILES, the desktop's shell (icons, the Start menu, Ctrl+Alt+Del's task list), is one of [desktop]
 * start's programs, a detached job of the agent's (kernel/core/config.c kcfg_desktop_started, which tells
 * desk_shell_posted its job). If it can't start (GUI.SHL missing or damaged, FILES.EXE not there) or its program ends
 * while the desktop is up (a crash), the desktop says so in a notice of its own: why, if GLOS knows (the job's exit
 * code, a crash report as it ended, GUI.SHL's map refused since it was started: shlib.c's shlib_gui_refused), and
 * two buttons: Try again (it is started once more) and Text console (the desktop off, as glos display off). The
 * notice stays: its time up, it is put back behind the others; closed, the keys the shell would have had bring it
 * back (Ctrl+Esc, the Windows key, the task bar's mark, Ctrl+Alt+Del: deskin.c's to_shell). While it is on the
 * screen, Ctrl+Alt+Del is Text console, and Enter (no app's window in front) Try again.
 *
 * Nothing is said while the shell's program runs, registered or not (the 486's Files registers seconds after its
 * start): only its end counts, never a time. One automatic start again, if it crashed (255) after running 30 s as
 * the shell; none for a program that failed at its start. Nothing either when GLOS is ending its apps (glos exit,
 * restart, reboot: app.c's app_exit_asked), or with no FILES.EXE in [desktop] start. shellwords.c decides (the host's
 * test). Lines in the log: "GLOS-DESK shell up seq=N secs=S", "GLOS-DESK noshell why=W code=C by=end|key[ shell=dash]",
 * "GLOS-DESK noshell again seq=N [auto] [failed]", "GLOS-DESK noshell console".
 *
 * (API 2.42) And the toolkit's fallback: when GLOS's MAP maps GUI.PRV, the library an update kept, because GUI.SHL is
 * missing or damaged (shlib.c: desk_shl_fallback, whoever maps it: an app, the system VM, a machine's client), a notice
 * once a boot says so, its button Update the Control Panel's Updates page: "GLOS-DESK toolkit previous name=N why=W".
 *
 * (2027-01-01, the dashboard's D1: docs/v1/apps/dashboard-plan.md 4, §9 item 3) The shell may be DASH.EXE (dashboard
 * mode: config.c posts it as FILES'), and what is watched is the registered shell: when another program registers
 * (SHELL HANDOVER's next shell, or one started by hand) its job is watched from then ("GLOS-DESK shell now seq=N
 * prog=P"), the old one's end no news. Nothing is said while a hand-over is under way (api2_shell_handing). When the
 * shell that ended was the dashboard, the notice's second button is Desktop (FILES.EXE started as the shell: "GLOS-DESK
 * noshell desktop", then its "again" line), the text console still Ctrl+Alt+Del's, as its text says. And the Guide's
 * turn (desknoshell_guide, deskin.c's deskin_guide): the shell told, or DASH.EXE started. */
#include <string.h>

#include "agent.h"
#include "app.h"
#include "deskint.h"
#include "display.h"
#include "dpmi.h"
#include "io.h"
#include "kprintf.h"
#include "notes.h"
#include "shellwords.h"
#include "timer.h"

/* The shell's job, told by the VM thread (desk_shell_posted) and the agent (done), taken by the desktop's turn:
   interrupts off while it is changed or read. */
static struct {
    char cmd[160], dir[80];             /* as [desktop] start posted it ("": no shell expected) */
    u32 seq;                            /* its job (0: its post failed) */
    u32 gen;                            /* a new desktop's start: counted */
    u32 end, code;                      /* its end (tick |1) and exit code */
    u8 dash;                            /* (D1) it is DASH.EXE */
} sh;
static u8 hooked;
static char fb_name[9], fb_why[16];     /* (2.42) the library mapped from NAME.PRV, NAME.SHL's why */
static volatile u8 fb;                  /* ... 1 to be said, 2 said (once a boot) */

/* The desktop's thread's alone. */
static struct shellw w;
static u32 gen, note;                   /* sh.gen taken; the notice's id */
static u32 seen;                        /* (D1) the registered shell last looked at (its app id) */

static void done(u32 seq, u32 code)     /* (agent_on_done: every job's end, the VM thread's or an app's) */
{
    u32 f = irq_save();
    if (seq && seq == sh.seq && !sh.end) {
        sh.end = timer_ticks() | 1;
        sh.code = code;
        desk_kick();
    }
    irq_restore(f);
}

void desk_shell_posted(const char *cmd, const char *dir, u32 seq)
{
    u32 f;
    int k = cmd ? shellw_is_shell(cmd) : 0;
    if (cmd && !k)
        return;
    if (!hooked) {
        hooked = 1;
        agent_on_done(done);
    }
    shlib_gui_refused = 0;              /* (GUI.SHL's refusals from now: this start's) */
    f = irq_save();
    ksnprintf(sh.cmd, sizeof sh.cmd, "%s", cmd ? cmd : "");
    ksnprintf(sh.dir, sizeof sh.dir, "%s", dir ? dir : "");
    sh.seq = seq;
    sh.end = cmd && !seq ? timer_ticks() | 1 : 0;      /* (not posted: as if it couldn't be run) */
    sh.code = 126;
    sh.dash = k == 2;
    sh.gen++;
    irq_restore(f);
    desk_kick();
}

void desk_shl_fallback(const char *name, const char *why)
{
    u32 f = irq_save(), i;
    if (!fb) {
        for (i = 0; name[i] && i < sizeof fb_name - 1; i++)
            fb_name[i] = name[i];
        fb_name[i] = 0;
        for (i = 0; why[i] && i < sizeof fb_why - 1; i++)
            fb_why[i] = why[i];
        fb_why[i] = 0;
        fb = 1;
    }
    irq_restore(f);
    desk_kick();
}

static void update(struct wm *m, u32 arg)       /* (its notice's button) */
{
    (void)m, (void)arg;
    api2_shell_start("CONTROL.EXE", "update");
}

static void drop(void)
{
    deskshell_note_drop(note);
    note = 0;
}

static void told(struct wm *m, u32 what);

static void tell(const char *by)
{
    char text[NOTE_TEXT];
    u32 at = deskcrash_at();
    const char *why = shellw_text(&w, shlib_gui_refused, w.code == 255 && at && w.ended - at < 10 * 1024u, text,
                                  sizeof text);
    if (by)
        kprintf("GLOS-DESK noshell why=%s code=%u by=%s%s\n", why, w.code, by, w.dash ? " shell=dash" : "");
    drop();
    note = deskshell_note_two("No desktop shell", text, "Try again", shellw_second(&w), told, 60);
}

static void again(int automatic)
{
    char cmd[160], dir[80];
    u32 f = irq_save();
    int e;
    memcpy(cmd, sh.cmd, sizeof cmd);
    memcpy(dir, sh.dir, sizeof dir);
    sh.end = 0;
    sh.code = 126;
    irq_restore(f);
    shlib_gui_refused = 0;
    drop();
    w.up = w.ended = w.told = 0;
    w.posted = timer_ticks() | 1;
    e = api2_shell_run(cmd, dir, (u32 *)&sh.seq);       /* (its number set before the job can run: interrupts off) */
    if (e) {
        f = irq_save();
        sh.seq = 0;
        sh.end = timer_ticks() | 1;
        irq_restore(f);
    }
    kprintf("GLOS-DESK noshell again seq=%u%s%s\n", e ? 0 : sh.seq, automatic ? " auto" : "", e ? " failed" : "");
}

static void desktop(void)                       /* (D1) the dashboard's notice's Desktop: Files the shell this time */
{
    u32 f = irq_save();
    ksnprintf(sh.cmd, sizeof sh.cmd, "%s\\FILES.EXE", sh.dir);
    sh.dash = 0;
    irq_restore(f);
    w.dash = 0;
    kprintf("GLOS-DESK noshell desktop\n");
    again(0);
}

/* (D1) Another program registered as the shell: its job watched from now, its name for the words and Try again */
static void adopt(struct app *a, u32 id, u32 now)
{
    void *own = a;
    u32 ids[8], n, i, seq = app_began_as(id), f;
    char names[8][16];
    if (!seq || seq == sh.seq)
        return;                         /* (the one started as the shell: watched already) */
    f = irq_save();
    n = app_askable(&own, 1, ids, names, 8);
    for (i = 0; i < n && ids[i] != id; i++) ;
    if (i < n)
        ksnprintf(sh.cmd, sizeof sh.cmd, "%s\\%s", sh.dir, names[i]);
    sh.seq = seq;
    sh.end = 0;
    sh.code = 126;
    sh.dash = i < n && shellw_is_shell(names[i]) == 2;
    irq_restore(f);
    shellw_adopt(&w, now, sh.dash);
    kprintf("GLOS-DESK shell now seq=%u prog=%s\n", seq, i < n ? names[i] : "?");
}

/* (D1) A pad's Guide or Win+G (deskin.c's deskin_guide, on the desktop's thread): GLOS_SHELL_GUIDE to the shell; with
   none DASH.EXE started as [desktop] start's programs are, not while the shell this start posted is still on its way
   (it registers in a moment: the 486's Files takes seconds), nor again within 15 s of the last (it is starting).
   "GLOS-DESK guide pad=P to=shell|dash|none". */
void desknoshell_guide(int pad)
{
    static u32 dash_at;
    const char *to = "shell";
    if (!api2_shell_guide(pad)) {
        to = "none";
        if (!(w.posted && !w.up && !w.ended) && !(dash_at && timer_ticks() - dash_at < 15 * 1024u)) {
            dash_at = timer_ticks() | 1;
            to = api2_shell_start("DASH.EXE", "") ? "dash failed" : "dash";
        }
    }
    kprintf("GLOS-DESK guide pad=%d to=%s\n", pad, to);
}

static void console(void)
{
    kprintf("GLOS-DESK noshell console\n");
    display_ask(DISPLAY_OFF, 0, 0, 0);
}

static int gone(void) { return w.posted && w.ended && !desk_shell_app(); }

static void told(struct wm *m, u32 what)        /* (the notice gone from the screen: how) */
{
    (void)m;
    note = 0;
    if (!gone())
        return;
    if (what == NOTE_ACTION1)
        again(0);
    else if (what == NOTE_ACTION2 && w.dash)
        desktop();
    else if (what == NOTE_ACTION2)
        console();
    else if (what == NOTE_TIMEOUT)
        tell(0);                        /* (it stays: behind the others, said again) */
}

int desknoshell_key(struct wm *m, int key)
{
    int state;
    (void)m;
    if (!gone())
        return 0;                       /* (none expected, or still starting: as before) */
    state = deskshell_note_state(note);
    if (state == 2 && key != NSK_LAUNCH) {
        if (key == NSK_SYSKEY)
            console();
        else
            again(0);
        return 1;
    }
    if (key == NSK_ENTER)
        return 0;
    if (!state)
        tell("key");
    return 1;
}

void desknoshell_turn(void)
{
    struct app *s;
    u32 f = irq_save(), now = timer_ticks(), g = sh.gen, end, code, id;
    int want = sh.cmd[0] != 0;
    s = desk_shell_app();
    id = s ? app_id(s) : 0;
    irq_restore(f);
    if (fb == 1) {
        char text[NOTE_TEXT];
        fb = 2;
        kprintf("GLOS-DESK toolkit previous name=%s why=%s\n", fb_name, fb_why);
        shellw_prv_text(fb_name, fb_why, text, sizeof text);
        deskshell_note_act("Toolkit", text, "Update", update, 0, 15);
    }
    if (g != gen) {                     /* a new desktop's start: its shell (or none) */
        gen = g;
        drop();
        memset(&w, 0, sizeof w);
        w.posted = want ? now | 1 : 0;
        w.dash = sh.dash;
        seen = 0;
    }
    if (s && w.posted && id != seen) {
        seen = id;
        adopt(s, id, now);              /* (D1: a hand-over's next shell, or one started by hand) */
    }
    f = irq_save();
    end = sh.end, code = sh.code;
    irq_restore(f);
    if (end && !w.ended)
        w.ended = end, w.code = code;
    if (!w.posted)
        return;
    if (s) {
        if (!w.up) {
            w.up = now | 1;
            kprintf("GLOS-DESK shell up seq=%u secs=%u\n", sh.seq, (now - w.posted) >> 10);
        }
        if (note)
            drop();
    }
    switch (shellw_next(&w, s != 0, app_exit_asked() || api2_shell_handing())) {
    case SW_RETRY:
        w.retried = 1;
        again(1);
        break;
    case SW_TELL:
        w.told = 1;
        tell("end");
        break;
    }
}
