/* The desktop and crash reports (docs/v1/update-plan.md 5, the owner's choice of 2026-12-16: asked each time; "As
 * built: the desktop's side"). A program's crash report (kernel/dbg/crash.c) or a panic's kept at the next start
 * (kernel/dbg/panicsave.c) is a CRASHnnn.TXT in GLOS's CRASH folder; this decides, on the desktop's turn, what
 * becomes of each by [report] send:
 *   ask (the default)  REPORTS.EXE /CRASH NAME ... started (apps/reports: the dialog that shows it, Send or Don't
 *                      Send, and the choice for next time), as the desktop starts its other programs
 *                      (api2_shell_start: the clock's CONTROL.EXE time);
 *   always             REPORT /CRASH PATH run (GLOS's program: apps/report), a job of the desktop's own with no window,
 *                      its last line read: a notice "A crash report was sent: R-..." or "... kept, and will be sent
 *                      later"; one at a time;
 *   never              nothing.
 * A line each in the log: "GLOS-DESK crash ask|sent|never PATH" (sent with its id; "kept" for a send REPORT failed).
 *
 * What it is told: desk_crash_event (desk.h), crash.h's crash_notice, set at the desktop's first turn (as
 * deskdrv.c sets watch_drive_notice). crash.c calls it on a fault's path: it only copies the path into a queue
 * (interrupts off) and wakes the desktop; all the rest is the turn's.
 *
 * At the desktop's start (ten seconds after its first turn: its start list's programs first), the crash reports not
 * sent yet, from before a restart (a panic's among them), in crashwords.c's order (crashw_look_next): GLOS's
 * CRASH\CRASH*.TXT listed with their dates by a thread of its own (the desktop never waits on a disk; not
 * CRASH\SENT's). None, the usual start: the end, no program run (a DOS program at each start would cost a 486, and
 * land in Loop A's timed cases). Some: REPORT /? says whether this REPORT lists them (/LIST: the outbox's, sent
 * already when the network answers, left out; main's REPORT has no /LIST), then /LIST; the newest three left are
 * dealt with as above, so that a PC with many old ones isn't flooded. GLOS's folder on the BIOS's disk (not the
 * file system's own: unread): nothing. A path is dealt with once while the desktop runs, told twice or told and
 * found. With send = never nothing is looked for. "GLOS-DESK crash look found=N [offered=K]" ends it. */
#include <string.h>

#include "agent.h"
#include "crash.h"
#include "crashwords.h"
#include "deskint.h"
#include "glos/api.h"
#include "io.h"
#include "kapi.h"
#include "kcfg.h"
#include "kfile.h"
#include "kprintf.h"
#include "mm.h"
#include "sched.h"
#include "timer.h"
#include "vm.h"
#include "../fs/fsv.h"

#define PATH 96
#define CQ 4                            /* paths told, not yet taken (each turn takes them all) */
#define WORK 8                          /* crash reports to deal with */
#define SEEN 16                         /* paths dealt with since the desktop started */
#define START_MAX 3                     /* at the start: the newest so many */
#define FOUND 16                        /* crash files the start's look keeps (the newest) */
#define LOOK_AFTER (10 * 1024u)         /* the start's look, so long after the first turn (ticks: 1024 a second) */
#define JOB_LIMIT (60 * 1024u)          /* REPORT /? and /LIST: a minute at most */
#define SEND_LIMIT (300 * 1024u)        /* a send (its gathering, the server): five minutes */

/* News from crash.c and panicsave.c, for the next turn (interrupts off while it is changed). */
static char cq[CQ][PATH];
static u32 ncq, lost;

/* The desktop's thread's alone from here. */
static char work[WORK][PATH], seen[SEEN][PATH];
static u32 nwork, nseen, first_turn;

static int owner;                       /* (its address: whose the jobs are) */
enum { J_NONE, J_PROBE, J_LIST, J_SEND };
static u8 job;                          /* the job running: one at a time */
static u32 job_seq, job_t0;
static char job_path[PATH];             /* a send's crash report */
static char out[1536];                  /* its words (a send's and the probe's: the last of them) */
static u32 nout;
static char line[160];                  /* /LIST's line being read */
static u32 nline;

enum { L_WAIT, L_DIR, L_PROBE, L_LIST, L_DONE };
static u8 look, has_list, list_read;
static char listed[FOUND][13];          /* /LIST's crash files not sent */
static u32 nlisted;
static struct crashw_file found[FOUND]; /* ... and the folder's, with their dates (the look's thread's until done) */
static u32 nfound;
static volatile u8 dir_done, dir_native;

void desk_crash_event(const char *path)
{
    u32 f = irq_save(), i;
    if (ncq < CQ) {
        for (i = 0; path[i] && i < PATH - 1; i++)
            cq[ncq][i] = path[i];
        cq[ncq][i] = 0;
        ncq++;
    } else {
        lost++;
    }
    irq_restore(f);
    desk_kick();
}

static void home_of(char *out_, u32 room)
{
    u32 n;
    vm_glos_home(out_, room);
    n = (u32)strlen(out_);
    if (n > 3 && out_[n - 1] == '\\')
        out_[n - 1] = 0;                        /* ("C:\GLOS": "C:\" kept as it is) */
}

/* A crash report to deal with, unless it was already. */
static void add(const char *path)
{
    u32 i;
    for (i = 0; i < nseen && i < SEEN; i++)
        if (crashw_same(seen[i], path))
            return;
    ksnprintf(seen[nseen++ % SEEN], PATH, "%s", path);
    if (nwork == WORK) {
        kprintf("GLOS-DESK crash dropped %s why=too-many\n", path);
        return;
    }
    ksnprintf(work[nwork++], PATH, "%s", path);
}

static void taken(u32 k)                        /* work's first k dealt with */
{
    memmove(work, work[k], (nwork - k) * sizeof work[0]);
    nwork -= k;
}

/* ---- REPORT, a job of the desktop's own (as services.c's and saver.c's) */

static void notify(void *o) { (void)o; desk_kick(); }  /* its job moved on, or wrote: looked at next turn */

static int post(int kind, const char *args)
{
    static struct krun run;                     /* (the desktop's thread alone fills and posts it) */
    struct agent_opts o;
    char home[80];
    memset(&run, 0, sizeof run);
    memset(&o, 0, sizeof o);
    run.size = sizeof run;
    home_of(home, sizeof home);
    if ((u32)ksnprintf(run.command, sizeof run.command, "%s%sREPORT.EXE %s", home,
                       home[strlen(home) - 1] == '\\' ? "" : "\\", args) >= sizeof run.command - 1)
        return -1;                              /* (cut: never a wrong path run) */
    if (strlen(home) < sizeof run.dir)
        strcpy(run.dir, home);
    o.keep = 1;
    o.exclusive = 2;                            /* (an app, as REPORT is: it never holds DOS) */
    o.notify = notify;
    if (agent_post_job(&owner, &run, &o, &job_seq) != 0)
        return -1;
    job = (u8)kind;
    job_t0 = timer_ticks();
    nout = nline = 0;
    out[0] = 0;
    return 0;
}

static void list_line(void)
{
    char name[13];
    line[nline] = 0;
    if (nline && line[nline - 1] == '\r')
        line[nline - 1] = 0;
    if (nlisted < FOUND && crashw_list_line(line, name, sizeof name))
        memcpy(listed[nlisted++], name, sizeof name);
    nline = 0;
}

static void took(const char *b, u32 n)
{
    u32 i;
    if (job == J_LIST) {                        /* (line by line: a PC's many kept reports come before its crashes) */
        for (i = 0; i < n; i++)
            if (b[i] == '\n')
                list_line();
            else if (nline < sizeof line - 1)
                line[nline++] = b[i];
        return;
    }
    for (i = 0; i < n; i++) {                   /* (the last words kept: REPORT's line is its last) */
        if (nout == sizeof out - 1) {
            memmove(out, out + sizeof out / 2, nout - sizeof out / 2);
            nout -= sizeof out / 2;
        }
        out[nout++] = b[i];
    }
    out[nout] = 0;
}

static void drain(void)
{
    static u8 b[256];
    int s, r;
    for (s = 0; s < 2; s++)
        while ((r = agent_app_read1(&owner, job_seq, s, b, sizeof b)) > 0)
            took((const char *)b, (u32)r);
}

static void look_step(int step);

static void sent(void)                          /* a send's end: its words, a notice */
{
    char id[32], why[96], title[48], text[128];
    int r = crashw_result(out, id, sizeof id, why, sizeof why);
    if (r == 1)
        kprintf("GLOS-DESK crash sent %s id=%s\n", job_path, id);
    else
        kprintf("GLOS-DESK crash kept %s why=%s\n", job_path, r == 0 ? why : "REPORT said nothing");
    crashw_notice(r == 1, id, r == 0 ? why : "", title, sizeof title, text, sizeof text);
    deskshell_note(title, text);
}

static void job_turn(void)
{
    u32 st = GLOS_JS_DONE, code = 0, nout_, nerr, ticks, kind = job;
    if (job == J_NONE)
        return;
    drain();
    if (agent_app_status(&owner, job_seq, &st, &code, &nout_, &nerr, &ticks) != 0)
        st = GLOS_JS_DONE, code = 126;
    else if (st != GLOS_JS_DONE && timer_ticks() - job_t0 > (job == J_SEND ? SEND_LIMIT : JOB_LIMIT)) {
        agent_app_kill(&owner, job_seq);
        kprintf("GLOS-DESK crash report-job seq=%u killed why=time\n", job_seq);
        st = GLOS_JS_DONE;
    }
    if (st != GLOS_JS_DONE)
        return;
    drain();                                    /* (what it wrote at its end) */
    agent_app_forget(&owner, job_seq);
    job = J_NONE;
    if (kind == J_SEND) {
        sent();
    } else if (kind == J_PROBE) {
        has_list = (u8)crashw_usage_has(out, "/LIST");
        kprintf("GLOS-DESK crash look report=%s\n", has_list ? "list" : code == 2 ? "no-list" : "none");
        look_step(CWL_PROBE);
    } else if (kind == J_LIST) {
        if (nline)
            list_line();
        list_read = 1;
        look_step(CWL_LIST);
    }
}

/* ---- the start's look: the folder's crash files and their dates, on a thread of its own */

static void dir_thread(void *arg)
{
    char home[80], dir[96];
    const char *rest;
    struct fsv_vol *v;
    struct fat_dir d;
    struct fat_ent *e = kmalloc(sizeof *e);
    u32 i, k;
    (void)arg;
    home_of(home, sizeof home);
    ksnprintf(dir, sizeof dir, "%s%sCRASH", home, home[strlen(home) - 1] == '\\' ? "" : "\\");
    if (e && (v = kfile_volume(dir, &rest)) != 0 && fsv_opendir(v, rest, &d) == 0) {
        dir_native = 1;
        while (fsv_readdir(v, &d, e) > 0) {
            struct crashw_file f;
            if ((e->attr & 0x18) || !crashw_is_name(e->sname))
                continue;                       /* (CRASH\SENT, a label, PANIC.DAT, another file) */
            ksnprintf(f.name, sizeof f.name, "%s", e->sname);
            f.when = (u32)e->wdate << 16 | e->wtime;
            if (nfound < FOUND) {
                found[nfound++] = f;
                continue;
            }
            for (i = 1, k = 0; i < FOUND; i++)  /* (more than FOUND: the oldest kept goes, if this is newer) */
                if (found[i].when < found[k].when)
                    k = i;
            if (f.when > found[k].when)
                found[k] = f;
        }
    }
    if (e)
        kfree(e);
    __asm__ volatile("" ::: "memory");          /* (found[] whole before the desktop is told) */
    dir_done = 1;
    desk_kick();
    thread_exit();
}

static void look_dir(void)
{
    look = L_DIR;
    nfound = 0;
    dir_done = dir_native = 0;
    if (!thread_create_sized("crashlook", PRIO_NORMAL, dir_thread, 0, SHELL_STACK)) {
        kprintf("GLOS-DESK crash look none why=memory\n");
        look = L_DONE;
    }
}

static void offer(void)                         /* the newest START_MAX not sent, dealt with as if told */
{
    char home[80], path[PATH];
    u32 i, n, all = nfound;
    look = L_DONE;
    if (list_read)                              /* (/LIST's crashes not sent: one waiting in the outbox is left) */
        nfound = crashw_listed_only(found, nfound, (const char (*)[13])listed, nlisted);
    n = crashw_newest(found, nfound, START_MAX);
    kprintf("GLOS-DESK crash look found=%u offered=%u%s\n", all, n, list_read ? " list" : "");
    home_of(home, sizeof home);
    for (i = 0; i < n; i++) {
        ksnprintf(path, sizeof path, "%s%sCRASH\\%s", home, home[strlen(home) - 1] == '\\' ? "" : "\\", found[i].name);
        add(path);
    }
}

/* The look's next step after `step` (crashwords.c's order: the folder first; REPORT only for crash files there) */
static void look_step(int step)
{
    char mode[16];
    kcfg_get("report", "send", mode, sizeof mode);
    switch (crashw_look_next(step, crashw_mode(mode), dir_native, nfound, has_list)) {
    case CWL_FOLDER:
        look_dir();
        return;
    case CWL_PROBE:                             /* (its usage: main's REPORT names no /LIST, and would take "/LIST"
                                                   for a hand report's note and send it) */
        if (post(J_PROBE, "/?") == 0)
            look = L_PROBE;
        else
            offer();
        return;
    case CWL_LIST:
        if (post(J_LIST, "/LIST") == 0)
            look = L_LIST;
        else
            offer();
        return;
    case CWL_OFFER:
        offer();
        return;
    }
    look = L_DONE;                              /* (the usual start: nothing there, no REPORT run) */
    kprintf("GLOS-DESK crash look found=%u%s\n", nfound, crashw_mode(mode) == CW_NEVER ? " why=send-never"
            : step == CWL_FOLDER && !dir_native ? " why=folder-unread" : "");
}

static void look_turn(void)
{
    if (look == L_WAIT && timer_ticks() - first_turn >= LOOK_AFTER)
        look_step(CWL_START);
    if (look == L_DIR && dir_done && job == J_NONE) {  /* (REPORT /? next: after a send under way, one job at a
                                                   time) */
        __asm__ volatile("" ::: "memory");      /* (found[] as the thread left it) */
        look_step(CWL_FOLDER);
    }
}

/* ---- each turn */

static void work_turn(void)
{
    char mode[16], home[80], args[160];
    u32 i, at, k;
    int how, r;
    if (!nwork)
        return;
    kcfg_get("report", "send", mode, sizeof mode);
    how = crashw_mode(mode);
    if (how == CW_NEVER) {
        for (i = 0; i < nwork; i++)
            kprintf("GLOS-DESK crash never %s\n", work[i]);
        nwork = 0;
        return;
    }
    if (how == CW_ASK) {                        /* the dialog, for as many as its line holds (three at the start) */
        home_of(home, sizeof home);
        at = (u32)ksnprintf(args, sizeof args, "/CRASH");
        for (k = 0; k < nwork && k < START_MAX; k++) {
            const char *a = crashw_arg(work[k], home);
            if (at + 1 + strlen(a) >= 100)      /* (api2_shell_start's line: GLOS's folder and REPORTS.EXE too) */
                break;
            at += (u32)ksnprintf(args + at, sizeof args - at, " %s", a);
        }
        if (!k)                                 /* (a path too long for any line: never offered) */
            k = 1;
        r = at > 6 ? api2_shell_start("REPORTS.EXE", args) : -1;
        for (i = 0; i < k; i++)
            kprintf("GLOS-DESK crash ask %s%s\n", work[i], r ? " not-started" : "");
        taken(k);
        return;
    }
    if (job != J_NONE)                          /* always: one REPORT at a time */
        return;
    ksnprintf(args, sizeof args, "/QUIET /CRASH %s", work[0]);
    ksnprintf(job_path, sizeof job_path, "%s", work[0]);
    if (post(J_SEND, args) != 0) {
        kprintf("GLOS-DESK crash kept %s why=not-started\n", work[0]);
        deskshell_note("Crash report kept", "A crash report wasn't sent: it is kept, and will be sent later.");
    }
    taken(1);
}

void deskcrash_turn(void)
{
    static char q[CQ][PATH];                    /* (the desktop's thread's alone: not on its stack) */
    u32 f, n, i, gone;
    if (!crash_notice) {                        /* (crash.h: crash.c and panicsave.c tell the desktop through it) */
        crash_notice = desk_crash_event;
        first_turn = timer_ticks();
    }
    f = irq_save();
    n = ncq;
    memcpy(q, cq, n * sizeof q[0]);
    ncq = 0;
    gone = lost;
    lost = 0;
    irq_restore(f);
    if (gone)                                   /* (more than CQ in one turn: never seen so far) */
        kprintf("GLOS-DESK crash lost=%u\n", gone);
    for (i = 0; i < n; i++)
        add(q[i]);
    job_turn();
    look_turn();
    work_turn();
}
