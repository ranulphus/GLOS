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
 * test). Lines in the log: "GLOS-DESK shell up seq=N secs=S", "GLOS-DESK noshell why=W code=C by=end|key",
 * "GLOS-DESK noshell again seq=N [auto] [failed]", "GLOS-DESK noshell console".
 *
 * (API 2.42) And the toolkit's fallback: when GLOS's MAP maps GUI.PRV, the library an update kept, because GUI.SHL is
 * missing or damaged (shlib.c: desk_shl_fallback, whoever maps it: an app, the system VM, a machine's client), a notice
 * once a boot says so, its button Update the Control Panel's Updates page: "GLOS-DESK toolkit previous name=N why=W". */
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
} sh;
static u8 hooked;
static char fb_name[9], fb_why[16];     /* (2.42) the library mapped from NAME.PRV, NAME.SHL's why */
static volatile u8 fb;                  /* ... 1 to be said, 2 said (once a boot) */

/* The desktop's thread's alone. */
static struct shellw w;
static u32 gen, note;                   /* sh.gen taken; the notice's id */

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
    if (cmd && !shellw_is_shell(cmd))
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
        kprintf("GLOS-DESK noshell why=%s code=%u by=%s\n", why, w.code, by);
    drop();
    note = deskshell_note_two("No desktop shell", text, "Try again", "Text console", told, 60);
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
    u32 f = irq_save(), now = timer_ticks(), g = sh.gen, end = sh.end, code = sh.code;
    int want = sh.cmd[0] != 0;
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
    }
    if (end && !w.ended)
        w.ended = end, w.code = code;
    if (!w.posted)
        return;
    if (desk_shell_app()) {
        if (!w.up) {
            w.up = now | 1;
            kprintf("GLOS-DESK shell up seq=%u secs=%u\n", sh.seq, (now - w.posted) >> 10);
        }
        if (note)
            drop();
    }
    switch (shellw_next(&w, desk_shell_app() != 0, app_exit_asked())) {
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
