/* API 2.0's JOB (include/glos/api.h; docs/v1/phase-b.md step 9): programs run for an app by the agent
 * (kernel/dos/agent.c), each a handle. RUN starts one; READ takes what it has written to its standard output or
 * error (kept by the agent as DOS's console calls bring it); WRITE is its standard input (answered by the agent
 * in place of DOS's console input calls) or, for a job in the app's window, its keys; SIGNAL is Ctrl+C or
 * Ctrl+Break as from the keyboard, or its end; STATUS says how it is doing. The app is told by GLOS_EV_JOB when
 * the job moves on and when it writes where it had written nothing; no call here waits. */
#include <string.h>

#include "agent.h"
#include "api2int.h"
#include "desk.h"
#include "dpmi.h"
#include "glos/vgapix.h"
#include "io.h"
#include "kmutex.h"
#include "kprintf.h"
#include "mm.h"
#include "ndm.h"
#include "shsess.h"
#include "sshd.h"
#include "timer.h"

static u32 seq_of(struct app *a, struct trapframe *tf, u32 h, int *fail)
{
    void *obj = handle_obj(&a->v2->h, h, GLOS_HK_JOB);
    if (!obj) {
        *fail = a2_fail(tf, handle_kind(&a->v2->h, h) ? GLOS_E_KIND : GLOS_E_HANDLE);
        return 0;
    }
    return (u32)obj;
}

/* ---- GLOS_RUN_SHELL (2.1; docs/v1/shell.md, step S2c): a session of GLOS's shell (kernel/shell/shsess.c) as a
   job. Its handle's object is SH_OBJ and a slot here, where a program's is the agent's number for it: READ is
   what the session wrote for its terminal, WRITE's GLOS_JOB_IN what was typed there, SIZE the terminal's size,
   STATUS and GLOS_EV_JOB the session's state (RUNNING, then DONE with the exit code); SIGNAL's INT and BREAK
   are Ctrl+C typed, END the session's end. */
#define SH_OBJ  0x80000000u
#define SH_JOBS 8
static struct shjob {
    struct app *a;                              /* 0: free */
    struct shsess *s;                           /* 0: ended by SIGNAL (its code 255) */
    u32 t0;
    u8 told;                                    /* an event stands for what there is to READ */
    u8 was_done;
} shjobs[SH_JOBS];

static struct shjob *shjob_of(struct app *a, u32 obj)
{
    u32 i = obj & ~SH_OBJ;
    return (obj & SH_OBJ) && i < SH_JOBS && shjobs[i].a == a ? &shjobs[i] : 0;
}

/* The session has written, or has ended (its thread's call, or the ssh thread's): its app is told, once until it
   has read. */
static void shjob_kick(void *arg)
{
    struct shjob *j = arg;
    struct kevent e;
    int code = 0, done;
    u32 f = irq_save();
    if (j->a && j->s) {
        done = shsess_ended(j->s, &code);
        if (!j->told || (done && !j->was_done)) {
            j->told = 1;
            j->was_done = (u8)done;
            memset(&e, 0, sizeof e);
            e.type = KEV_JOB;
            e.key = SH_OBJ | (u32)(j - shjobs);
            e.x = done ? GLOS_JS_DONE : GLOS_JS_RUNNING;
            e.y = code;
            app_event(j->a, &e);
        }
    }
    irq_restore(f);
}

static int shjob_new(struct app *a, struct trapframe *tf, struct glos_job_run *q, u32 size, const char *line,
                     const char *dir, int full, const char *env);

/* (2.29) A shell's variables from its starter (RUN's env): NAME=VALUE strings to their double NUL, at most 511
   bytes, read into out; each with a name (no '=' in it, not empty) and no control character; a lone NUL, none
   (GLOS's review: a block built in a loop may have nothing in it). 0, or -1. */
static int env_in(struct trapframe *tf, u32 at, char *out, u32 room)
{
    u32 i, from = 0;
    for (i = 0; i < room - 1; i++) {
        if (user_rd((u16)tf->ds, at + i, &out[i], 1) != 0)
            return -1;
        if (!out[i]) {
            const char *eq;
            if (i == from)                      /* (the NUL after the last, or a lone one: the end) */
                return 0;
            eq = memchr(out + from, '=', i - from);
            if (!eq || eq == out + from)
                return -1;
            from = i + 1;
        } else if ((u8)out[i] < 0x20 || (u8)out[i] == 0x7F) {
            return -1;
        }
    }
    return -1;                                  /* (past 511 bytes) */
}

static int run_shell(struct app *a, struct trapframe *tf, struct glos_job_run *q, u32 size)
{
    static char line[512];                      /* (the shell's longest line; no wait while it is used) */
    char dir[80] = "", *env = 0;                /* (env, 2.29: kmalloc'd, not static, and not on a kernel thread's
                                                   16 KB stack: GLOS's review) */
    int has, r;
    if ((q->flags & ~(u32)GLOS_RUNF_FULL_START) || q->profile || q->in || q->out || q->err || q->cols > 500
        || q->rows > 200
        || !q->cols != !q->rows)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (q->env) {
        if (!(env = kmalloc(512)))
            return a2_fail(tf, GLOS_E_MEMORY);
        if (env_in(tf, q->env, env, 512) != 0) {
            kfree(env);
            return a2_fail(tf, GLOS_E_ARGUMENT);
        }
    }
    has = q->command ? a2_text_in(tf, q->command, line, sizeof line) : 0;
    if (has < 0 || (!has && !q->cols) || (q->dir && a2_text_in(tf, q->dir, dir, sizeof dir) <= 0)) {
        if (env)                                /* (a login is at a terminal) */
            kfree(env);
        return a2_fail(tf, GLOS_E_ARGUMENT);
    }
    r = shjob_new(a, tf, q, size, has ? line : 0, dir[0] ? dir : 0, (q->flags & GLOS_RUNF_FULL_START) != 0,
                  env && env[0] ? env : 0);     /* (the session keeps its own copy: shsess.c's make) */
    if (env)
        kfree(env);
    return r;
}

/* A session as a's job, its handle written back in q (RUN's answer). */
static int shjob_new(struct app *a, struct trapframe *tf, struct glos_job_run *q, u32 size, const char *line,
                     const char *dir, int full, const char *env)
{
    struct shjob *j;
    u32 i, f;

    f = irq_save();
    for (i = 0; i < SH_JOBS && shjobs[i].a; i++)
        ;
    if (i < SH_JOBS)
        shjobs[i].a = a;
    irq_restore(f);
    if (i == SH_JOBS)
        return a2_fail(tf, GLOS_E_MEMORY);
    j = &shjobs[i];
    j->told = j->was_done = 0;
    j->t0 = timer_ticks();
    f = irq_save();                             /* (j->s set before its thread's first kick: shsess_app's own
                                                   irq_save keeps interrupts off to here) */
    j->s = shsess_app(q->cols, q->rows, line, dir, full, env, shjob_kick, j);
    irq_restore(f);
    f = irq_save();                             /* (the desktop's thread looks handles up for its events) */
    q->handle = j->s ? handle_new(&a->v2->h, GLOS_HK_JOB, (void *)(SH_OBJ | i)) : 0;
    irq_restore(f);
    q->id = 0;
    if (!q->handle || a2_wr(tf, q, sizeof *q, size) != 0) {
        int memory = !q->handle;
        f = irq_save();
        if (q->handle)
            handle_close(&a->v2->h, q->handle);
        j->a = 0;
        irq_restore(f);
        if (j->s)
            shsess_free(j->s);
        j->s = 0;
        return a2_fail(tf, memory ? GLOS_E_MEMORY : GLOS_E_ARGUMENT);
    }
    return a2_ok(tf, 0);
}

static int shell_io(struct shjob *j, struct trapframe *tf, struct glos_job_io *q, u32 size, int write)
{
    u8 buf[512];
    u32 done = 0, n;
    if (!j->s)
        return a2_fail(tf, write ? GLOS_E_REFUSED : GLOS_E_HANDLE);
    if (!write) {
        if (q->stream != GLOS_JOB_OUT && q->stream != GLOS_JOB_ERR)
            return a2_fail(tf, q->stream == GLOS_JOB_KEYS ? GLOS_E_REFUSED : GLOS_E_ARGUMENT);
        j->told = 0;                            /* (what comes from here on is said again) */
        while (done < q->length) {
            u32 want = q->length - done < sizeof buf ? q->length - done : sizeof buf;
            n = shsess_read(j->s, q->stream == GLOS_JOB_ERR, buf, want);
            if (n && user_wr((u16)tf->ds, q->buffer + done, buf, n) != 0)
                return a2_fail(tf, GLOS_E_ARGUMENT);
            done += n;
            if (n < want)
                break;
        }
    } else {
        if (q->stream != GLOS_JOB_IN)
            return a2_fail(tf, q->stream == GLOS_JOB_KEYS ? GLOS_E_REFUSED : GLOS_E_ARGUMENT);
        while (done < q->length) {
            u32 want = q->length - done < sizeof buf ? q->length - done : sizeof buf;
            if (user_rd((u16)tf->ds, q->buffer + done, buf, want) != 0)
                return a2_fail(tf, GLOS_E_ARGUMENT);
            n = shsess_write(j->s, buf, want);
            done += n;
            if (n < want)
                break;                          /* (full: the rest when the session has taken some) */
        }
    }
    q->done = done;
    return a2_wr(tf, q, sizeof *q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
}

static void shell_end(struct shjob *j)
{
    struct shsess *s = j->s;
    j->s = 0;
    if (s) {
        shsess_free(s);
        sshd_wake();                            /* (its thread frees what the session's leaves: shsess_turn) */
    }
}

/* ---- (N6g.6b's last step; GLOS's (a) of 2026-12-11) A GLOS app the desktop starts, detached, with [dos]
   apps_in_machines on: its line a session's with no terminal (its machine's job: glos ps under the program's name,
   glos kill reaching it), read by nobody. Its last DJ_TAIL bytes are kept; if it ends before it was made an app (no
   INIT, or INIT refused) with a code not 0 or within DJ_QUICK ticks, a notification says so (its name, its code, its
   last line) and the log has the whole tail: a double-click that can't start (a missing file, memory) isn't
   silent. Only its session's thread kicks it (stream_bytes from mjob_turn, job_turn, ext_turn and the shell's
   output; shsess_term_write is a terminal's, which this session has none of): its last kick, after s->ended, frees j
   and s here, and that thread then calls thread_exit() with kick and kick_arg in locals, touching s no more (GLOS's
   review, 2026-12-11). A caller of this kick from any other thread must keep to that. */
#define DJ_TAIL  1024
#define DJ_QUICK (3 * 1024)
struct deskjob {
    struct shsess *s;
    u32 t0, n;                                  /* (n: every byte it wrote; the last DJ_TAIL are in tail) */
    u8 done;
    char name[13];
    u8 tail[DJ_TAIL];
};

/* The tail's last line with something in it, from its end: at most room - 1 bytes of it, printable. */
static void deskjob_last(const struct deskjob *j, char *out, u32 room)
{
    u32 have = j->n < DJ_TAIL ? j->n : DJ_TAIL, e = have, b, k = 0;
    u8 c;

    while (e && ((c = j->tail[(j->n - have + e - 1) % DJ_TAIL]) == '\r' || c == '\n' || c == ' '))
        e--;
    for (b = e; b && (c = j->tail[(j->n - have + b - 1) % DJ_TAIL]) != '\r' && c != '\n'; b--)
        ;
    if (e - b > room - 1)
        b = e - (room - 1);                     /* (its end: what went wrong is said last) */
    for (; b < e; b++) {
        c = j->tail[(j->n - have + b) % DJ_TAIL];
        out[k++] = c >= ' ' && c < 0x7F ? (char)c : ' ';
    }
    out[k] = 0;
}

static void deskjob_kick(void *arg)
{
    struct deskjob *j = arg;
    u8 buf[128];
    char line[96], text[128];
    u32 n, i, ms;
    int code = 0, stream, bad;

    if (!j->s || j->done)
        return;
    for (stream = 0; stream < 2; stream++)
        while ((n = shsess_read(j->s, stream, buf, sizeof buf)) != 0)
            for (i = 0; i < n; i++)
                j->tail[j->n++ % DJ_TAIL] = buf[i];
    if (!shsess_ended(j->s, &code))
        return;
    j->done = 1;
    ms = (timer_ticks() - j->t0) * 1000 / 1024;
    bad = !shsess_was_app(j->s) && (code != 0 || timer_ticks() - j->t0 < DJ_QUICK);
    kprintf("GLOS-JOB desktop app end name=%s code=%d app=%d ms=%u%s\n", j->name, code, shsess_was_app(j->s), ms,
            bad ? " told=1" : "");
    if (bad) {
        u32 have = j->n < DJ_TAIL ? j->n : DJ_TAIL, at = 0, k;
        char out[100];

        while (at < have) {                     /* (its tail to the log, a line at a time) */
            for (k = 0; at < have && k < sizeof out - 1; at++) {
                u8 c = j->tail[(j->n - have + at) % DJ_TAIL];
                if (c == '\n')
                    break;
                if (c != '\r')
                    out[k++] = c >= ' ' && c < 0x7F ? (char)c : '.';
            }
            at++;
            out[k] = 0;
            if (k)
                kprintf("GLOS-JOB desktop app out=%s\n", out);
        }
        deskjob_last(j, line, sizeof line);
        if (code)
            ksnprintf(text, sizeof text, "It ended with code %d before it started.%s%s", code, line[0] ? " " : "",
                      line);
        else
            ksnprintf(text, sizeof text, "It ended at once, before it started.%s%s", line[0] ? " " : "", line);
        desk_notify_own(j->name, text);
    }
    shsess_free(j->s);                          /* (ended: its memory goes now) */
    j->s = 0;
    kfree(j);
}

/* Started: 0, else GLOS_E_. */
static int deskjob_start(const char *cmd, const char *dir)
{
    struct deskjob *j = kmalloc(sizeof *j);
    const char *p = cmd, *b;
    u32 f, n;

    if (!j)
        return GLOS_E_MEMORY;
    memset(j, 0, sizeof *j);
    while (*p == ' ')
        p++;
    for (n = 0; p[n] && p[n] != ' '; n++)
        ;
    for (b = p + n; b > p && b[-1] != '\\'; b--)
        ;
    n = (u32)(p + n - b) < sizeof j->name ? (u32)(p + n - b) : sizeof j->name - 1;
    memcpy(j->name, b, n);
    j->t0 = timer_ticks();
    f = irq_save();                             /* (j->s set before its thread's first kick) */
    j->s = shsess_app(0, 0, cmd, dir, 0, 0, deskjob_kick, j);
    irq_restore(f);
    if (!j->s) {
        kfree(j);
        return GLOS_E_MEMORY;
    }
    kprintf("GLOS-JOB desktop app machine name=%s dir=%s\n", j->name, dir);
    return 0;
}

static int run(struct app *a, struct trapframe *tf)
{
    static struct krun r;                   /* (what the agent takes; no wait while it is used) */
    static char cmd[1024];                      /* (a command line may be longer than that structure's) */
    struct glos_job_run q;
    struct agent_opts o;
    char profile[16], file[3][80];
    u32 size, seq, i, f, off[3];
    int e, detach;
    if (a2_rd(tf, &q, sizeof q, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (q.how == GLOS_RUN_SHELL)
        return run_shell(a, tf, &q, size);
    if (q.how > GLOS_RUN_APP
        || (q.flags & ~(u32)(GLOS_RUNF_DETACH | GLOS_RUNF_STDIN | GLOS_RUNF_DIRECT | GLOS_RUNF_APPEND_OUT | GLOS_RUNF_APPEND_ERR
                               | GLOS_RUNF_DEBUG))
        || ((q.flags & GLOS_RUNF_STDIN) && q.in))
        return a2_fail(tf, GLOS_E_ARGUMENT);
    detach = (q.flags & GLOS_RUNF_DETACH) != 0;
    if ((q.flags & GLOS_RUNF_STDIN) && (detach || q.how != GLOS_RUN_HIDDEN))
        return a2_fail(tf, GLOS_E_ARGUMENT);    /* (a window's job is typed to; a session's has the keyboard and stops
                                                   the app; nobody writes to nobody's) */
    memset(&r, 0, sizeof r);
    memset(&o, 0, sizeof o);
    r.size = sizeof r;
    if (a2_text_in(tf, q.command, cmd, sizeof cmd) <= 0 || (q.dir && a2_text_in(tf, q.dir, r.dir, sizeof r.dir) < 0)
        || (q.profile && a2_text_in(tf, q.profile, profile, sizeof profile) <= 0))
        return a2_fail(tf, GLOS_E_ARGUMENT);
    for (i = 0; q.env && i < sizeof r.env - 1; i++) {   /* its strings, to the NUL after the last one's */
        if (user_rd((u16)tf->ds, q.env + i, &r.env[i], 1) != 0)
            return a2_fail(tf, GLOS_E_ARGUMENT);
        if (!r.env[i] && (!i || !r.env[i - 1]))
            break;
    }
    if (q.env && i == sizeof r.env - 1)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (q.how == GLOS_RUN_HIDDEN && !q.env && !q.profile && !q.in && !q.out && !q.err
        && !(q.flags & (GLOS_RUNF_STDIN | GLOS_RUNF_DIRECT | GLOS_RUNF_DEBUG))) {
        /* (N6g.5 part two, the owner's choice of 2026-12-08) A DOS program the desktop starts (Files, Games, the
           launcher) that runs in a machine of its own: in a Terminal window of its own (TERM -close, the job
           TERM's: its end the program's), full-screen from its start where its profile says screen = full or the
           app starting it is full-screen itself. (WINDOW and FULL are an app's own console, which it reads: as
           before) */
        static char term[1024];                 /* (no wait while it is used, as cmd) */
        if (detach && strlen(cmd) < 511 /* (SH_LINE) */ && shsess_desktop_app(cmd, r.dir, term, sizeof term)) {
            /* (detached alone: an app that keeps its job's handle finds the program by the agent's number for it,
               glos_programs' job = STATUS's id: gui_preview's embedding; a session's job has none, so those stay
               the agent's, the system VM's, as before) */
            if ((e = deskjob_start(cmd, term)) != 0)
                return a2_fail(tf, (u32)e);
            q.id = 0;
            q.handle = 0;
            return a2_wr(tf, &q, sizeof q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
        }
        if (shsess_desktop_line(cmd, r.dir, desk_app_full(a), term, sizeof term)) {
            kprintf("GLOS-JOB desktop machine line=\"%s\"\n", term);
            strcpy(cmd, term);                  /* (TERM is an app: its window its own) */
        }
    }
    r.flags = (detach ? KRUN_DETACH : 0u) | (q.how <= GLOS_RUN_FULL ? KRUN_CONSOLE : 0u)
            | (q.how == GLOS_RUN_FULL ? KRUN_FULL : 0u);
    o.hidden = q.how == GLOS_RUN_HIDDEN;        /* (a console job without a window: the desktop stays as it is) */
    o.direct = (q.flags & GLOS_RUNF_DIRECT) != 0;
    o.exclusive = q.how == GLOS_RUN_EXCLUSIVE ? 1 : q.how == GLOS_RUN_APP ? 2 : 0;
    o.stdin_pipe = (q.flags & GLOS_RUNF_STDIN) != 0;
    o.debug = (q.flags & GLOS_RUNF_DEBUG) != 0 && !detach;
    o.keep = (u8)!detach;
    o.command = cmd;
    o.profile = q.profile ? profile : 0;
    off[0] = q.in, off[1] = q.out, off[2] = q.err;
    for (i = 0; i < 3; i++) {                   /* (in DOS's bytes: the stub opens them) */
        if (off[i] && api2_fs_path(tf, off[i], file[i], sizeof file[i]) <= 0)
            return a2_fail(tf, GLOS_E_ARGUMENT);
        o.file[i] = off[i] ? file[i] : 0;
    }
    o.append = (u8)((q.flags & GLOS_RUNF_APPEND_OUT ? 2 : 0) | (q.flags & GLOS_RUNF_APPEND_ERR ? 4 : 0));
    if ((e = agent_post_job(detach ? 0 : a, &r, &o, &seq)) != 0)
        return a2_fail(tf, (u32)e);
    q.id = seq;
    q.handle = 0;
    if (!detach) {
        f = irq_save();                         /* (the desktop's thread looks handles up for its events) */
        q.handle = handle_new(&a->v2->h, GLOS_HK_JOB, (void *)seq);
        irq_restore(f);
    }
    if ((!detach && !q.handle) || a2_wr(tf, &q, sizeof q, size) != 0) {
        if (q.handle) {
            f = irq_save();
            handle_close(&a->v2->h, q.handle);
            irq_restore(f);
        }
        if (!detach) {                          /* (it is not to run for nobody) */
            agent_app_kill(a, seq);
            agent_app_forget(a, seq);
        }
        return a2_fail(tf, !detach && !q.handle ? GLOS_E_MEMORY : GLOS_E_ARGUMENT);
    }
    return a2_ok(tf, 0);
}

static int io(struct app *a, struct trapframe *tf, int write)
{
    struct glos_job_io q;
    u8 buf[512];
    u16 keys[64];
    u32 size, seq, done = 0, i;
    int n, fail = 0;
    if (a2_rd(tf, &q, sizeof q, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (!(seq = seq_of(a, tf, q.handle, &fail)))
        return fail;
    if (seq & SH_OBJ)
        return shjob_of(a, seq) ? shell_io(shjob_of(a, seq), tf, &q, size, write) : a2_fail(tf, GLOS_E_HANDLE);
    if (!write && q.stream == GLOS_JOB_KEYS) {  /* what was typed to it and it ended without reading */
        if ((n = agent_app_keys(a, seq, keys, q.length / 2 < 64 ? q.length / 2 : 64)) < 0)
            return a2_fail(tf, GLOS_E_REFUSED);
        if (n && user_wr((u16)tf->ds, q.buffer, keys, (u32)n * 2) != 0)
            return a2_fail(tf, GLOS_E_ARGUMENT);
        done = (u32)n * 2;
    } else if (!write) {
        if (q.stream != GLOS_JOB_OUT && q.stream != GLOS_JOB_ERR)
            return a2_fail(tf, GLOS_E_ARGUMENT);
        while (done < q.length) {
            u32 want = q.length - done < sizeof buf ? q.length - done : sizeof buf;
            if ((n = agent_app_read1(a, seq, (int)q.stream, buf, want)) < 0)
                return a2_fail(tf, GLOS_E_HANDLE);
            if (n && user_wr((u16)tf->ds, q.buffer + done, buf, (u32)n) != 0)
                return a2_fail(tf, GLOS_E_ARGUMENT);
            done += (u32)n;
            if ((u32)n < want)
                break;
        }
    } else if (q.stream == GLOS_JOB_KEYS) {
        if (q.length & 1)
            return a2_fail(tf, GLOS_E_ARGUMENT);
        for (i = 0; i < q.length / 2 && i < 64; i++)
            if (user_rd((u16)tf->ds, q.buffer + i * 2, &keys[i], 2) != 0)
                return a2_fail(tf, GLOS_E_ARGUMENT);
        if ((n = agent_app_type(a, seq, keys, i)) < 0)
            return a2_fail(tf, GLOS_E_REFUSED); /* (not a job in a window of the app's) */
        done = (u32)n * 2;
    } else if (q.stream == GLOS_JOB_IN) {
        if (!q.length && agent_app_write(a, seq, buf, 0, 1) < 0)
            return a2_fail(tf, GLOS_E_REFUSED);
        while (done < q.length) {
            u32 want = q.length - done < sizeof buf ? q.length - done : sizeof buf;
            if (user_rd((u16)tf->ds, q.buffer + done, buf, want) != 0)
                return a2_fail(tf, GLOS_E_ARGUMENT);
            if ((n = agent_app_write(a, seq, buf, want, 0)) < 0)
                return a2_fail(tf, GLOS_E_REFUSED);     /* (its input is not the app's: no GLOS_RUNF_STDIN) */
            done += (u32)n;
            if ((u32)n < want)
                break;                          /* (full: the rest when its program has read some) */
        }
    } else {
        return a2_fail(tf, GLOS_E_ARGUMENT);
    }
    q.done = done;
    return a2_wr(tf, &q, sizeof q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
}

static int signal_call(struct app *a, struct trapframe *tf)
{
    struct glos_job_signal q;
    u32 size, seq;
    int r, fail = 0;
    if (a2_rd(tf, &q, sizeof q, &size) != 0 || q.what < GLOS_SIGNAL_INT || q.what > GLOS_SIGNAL_END)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (!(seq = seq_of(a, tf, q.handle, &fail)))
        return fail;
    if (seq & SH_OBJ) {
        struct shjob *j = shjob_of(a, seq);
        static const u8 ctrl_c = 3;
        if (!j || !j->s)
            return a2_fail(tf, GLOS_E_REFUSED);
        if (q.what == GLOS_SIGNAL_END) {
            shell_end(j);
            j->told = 0, j->was_done = 1;
            api2_job_event(a, seq, GLOS_JS_DONE, 255);
        } else {
            shsess_write(j->s, &ctrl_c, 1);
        }
        return a2_ok(tf, 0);
    }
    r = q.what == GLOS_SIGNAL_END ? agent_app_kill(a, seq) : agent_app_signal(a, seq, q.what == GLOS_SIGNAL_BREAK);
    return r != 0 ? a2_fail(tf, GLOS_E_REFUSED) : a2_ok(tf, 0);    /* (it is not running: waiting, ended, or an app) */
}

static int status(struct app *a, struct trapframe *tf)
{
    struct glos_job_status q;
    u32 size, seq, ticks = 0;
    int fail = 0;
    if (a2_rd(tf, &q, sizeof q, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (!(seq = seq_of(a, tf, q.handle, &fail)))
        return fail;
    if (seq & SH_OBJ) {
        struct shjob *j = shjob_of(a, seq);
        int code = 255;
        if (!j)
            return a2_fail(tf, GLOS_E_HANDLE);
        q.state = !j->s || shsess_ended(j->s, &code) ? GLOS_JS_DONE : GLOS_JS_RUNNING;
        q.code = q.state == GLOS_JS_DONE ? (u32)code : 0;
        q.out = j->s ? shsess_waiting(j->s) : 0;
        q.err = 0;
        q.ms = a2_ms_of(timer_ticks() - j->t0);
        q.id = 0;
        return a2_wr(tf, &q, sizeof q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
    }
    if (agent_app_status(a, seq, &q.state, &q.code, &q.out, &q.err, &ticks) != 0)
        return a2_fail(tf, GLOS_E_HANDLE);
    q.ms = a2_ms_of(ticks);
    q.id = seq;
    return a2_wr(tf, &q, sizeof q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
}

/* SIZE (2.1): a shell's terminal has another size. */
static int size_call(struct app *a, struct trapframe *tf)
{
    struct glos_job_size q;
    struct shjob *j;
    u32 size, seq;
    int fail = 0;
    if (a2_rd(tf, &q, sizeof q, &size) != 0 || !q.cols || !q.rows || q.cols > 500 || q.rows > 200)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (!(seq = seq_of(a, tf, q.handle, &fail)))
        return fail;
    if (!(j = shjob_of(a, seq)) || !j->s)
        return a2_fail(tf, GLOS_E_REFUSED);     /* (a program's job has no terminal; a session ended has none) */
    shsess_resize(j->s, q.cols, q.rows);
    return a2_ok(tf, 0);
}

/* FRAME (2.15, N6e): the picture of the machine a shell's session runs, for the Terminal to draw in its tab. Only
   the session's own machine (its id as the stream's 7801 said it); copied through a kernel buffer, the calls one at
   a time (a page of the app's that has to be brought in may let another thread run in between). */
static struct kmutex frame_mx;
static u8 *frame_buf;                           /* (VGA_MEM_MAX: made at the first call) */

static int frame_call(struct app *a, struct trapframe *tf)
{
    struct glos_job_frame q;
    struct vga_state st;
    struct shjob *j;
    u32 size, seq, id;
    int fail = 0, got, e = 0;
    if (a2_rd(tf, &q, sizeof q, &size) != 0 || !q.pixels || !q.state)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (!(seq = seq_of(a, tf, q.handle, &fail)))
        return fail;
    if (!(j = shjob_of(a, seq)) || !j->s || !(id = shsess_machine_id(j->s)) || id != q.id)
        return a2_fail(tf, GLOS_E_REFUSED);     /* (a program's job, a session's that runs no machine, another's) */
    kmutex_lock(&frame_mx);
    if (!frame_buf && !(frame_buf = kmalloc(VGA_MEM_MAX)))
        e = GLOS_E_MEMORY;
    memset(&st, 0, sizeof st);
    got = e ? -1 : ndm_frame(id, q.since, frame_buf, VGA_MEM_MAX, &st);
    if (!e && got < 0)
        e = GLOS_E_REFUSED;                     /* (its program is in a text mode, or one not shown, or it ended) */
    else if (!e && (u32)got != q.since) {
        if (st.bytes > q.room)
            e = GLOS_E_ARGUMENT;
        else if (user_wr((u16)tf->ds, q.pixels, frame_buf, st.bytes) != 0
                 || user_wr((u16)tf->ds, q.state, &st, sizeof st) != 0)
            e = GLOS_E_ARGUMENT;
    }
    kmutex_unlock(&frame_mx);
    if (e)
        return a2_fail(tf, e);
    q.changes = (u32)got;
    return a2_wr(tf, &q, sizeof q, size) != 0 ? a2_fail(tf, GLOS_E_ARGUMENT) : a2_ok(tf, 0);
}

int api2_job(struct app *a, struct trapframe *tf, u32 n)
{
    switch (GLOS_FN(GLOS_AREA_JOB, n)) {
    case GLOS_JOB_RUN:
        return run(a, tf);
    case GLOS_JOB_READ:
        return io(a, tf, 0);
    case GLOS_JOB_WRITE:
        return io(a, tf, 1);
    case GLOS_JOB_SIGNAL:
        return signal_call(a, tf);
    case GLOS_JOB_STATUS:
        return status(a, tf);
    case GLOS_JOB_SIZE:
        return size_call(a, tf);
    case GLOS_JOB_FRAME:
        return frame_call(a, tf);
    }
    return a2_fail(tf, GLOS_E_FUNCTION);
}

/* CLOSE of a job's handle: it is nobody's from now. One still running runs on, what it writes dropped (SIGNAL's
   END first ends it). */
void api2_job_close(struct app *a, void *obj)
{
    struct shjob *j = shjob_of(a, (u32)obj);
    u32 f;
    if (!j) {
        if (!((u32)obj & SH_OBJ))
            agent_app_forget(a, (u32)obj);
        return;
    }
    shell_end(j);                               /* (a shell's session ends with its terminal) */
    f = irq_save();
    j->a = 0;
    irq_restore(f);
}

/* KEV_JOB (the agent's tell and put): JOB's event, for the job's handle. */
void api2_job_event(struct app *a, u32 seq, u32 state, u32 code)
{
    struct glos_ev_job e;
    u32 i = 0, h, f = irq_save();
    void *obj;
    memset(&e, 0, sizeof e);
    while (a->v2 && handle_next(&a->v2->h, &i, &h, &obj) == 0)
        if (GLOS_HANDLE_KIND(h) == GLOS_HK_JOB && (u32)obj == seq)
            e.ev.handle = h;
    irq_restore(f);
    if (!e.ev.handle)
        return;
    e.ev.size = sizeof e;
    e.ev.kind = GLOS_EV_JOB;
    e.state = state;                            /* (the agent's states are GLOS_JS_) */
    e.code = code;
    a2_post(a, &e.ev, 0);
}
