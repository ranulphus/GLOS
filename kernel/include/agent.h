/* The agent shell and output capture (kernel/dos/agent.c; supervisor.md
 * §17.3, §17.4). The ssh thread posts DOS commands and empties their
 * output; the VM thread runs them through the resident stub. */
#ifndef K_AGENT_H
#define K_AGENT_H
#include "types.h"
#include "dos.h"

struct trapframe;
struct krun;

/* The ssh thread's side. owner is its channel. */
void agent_init(void (*kick_ssh)(void));       /* kick_ssh: output or an end is waiting */
int agent_tables(void);                         /* the job table from the heap (vm_start, once): 0, or -1 (no jobs) */
int agent_post(void *owner, const char *cmd);   /* 0, or -1 when every job slot is taken */
void agent_pause(int on);                       /* (glos ssh reset) no queued job begins while on */
int agent_post_run(void *owner, const char *cmd, int direct, int how, const char *profile, const char *dir,
                   const char *env);    /* glos run's
                                                   (how: 0, 1 --exclusive, 2 --app) */
void agent_drop(void *owner);                   /* the channel has gone */
void agent_service(u32 (*write)(void *owner, int stream, const u8 *d, u32 n),
                   void (*done)(void *owner, u32 code));       /* code: the exit status */
#define AGENT_RESTART 200                       /* glos restart's exit code: the stub's soft restart (native_end) */
#define AGENT_POWEROFF 201                      /* glos poweroff's: ACPI's S5 at vm_leave's end (power.c), else the
                                                   stub's stop as glos exit's (the loader is given 0) */
void agent_exit(u32 delay_ticks, u8 code);      /* glos exit (code 0), glos restart (AGENT_RESTART): leave once
                                                   idle, this many ticks on, with the code */
u8 agent_exit_code(void);
int agent_exiting(void);                        /* asked to leave, and not refused */
void agent_on_done(void (*fn)(u32 seq, u32 code));      /* told of every job's end (its code; 126: not run);
                                                           four may listen */
void agent_exit_cancel(void);                   /* that leave refused: GLOS stays (docs/upper-memory.md) */
int agent_kill(void);                           /* glos kill: the running job, or the one app job; -1 none, -3 several apps */
int agent_kill_seq(u32 seq);                    /* glos kill SEQ: that job, running or waiting; -1 if none */
int agent_busy(void);                           /* a job runs or waits */
int agent_dos_busy(void);                       /* ... one not GLOS's own app's (power.c's deep idle) */
void agent_job_kind(int kind);                  /* the running job's program's kind, at its EXEC (session.c) */
u32 agent_new_seq(void);                        /* (N6g.5) a job number for a machine's line */
u32 agent_ps(char *buf, u32 max);               /* "job SEQ STATE COMMAND" lines */

/* Apps' jobs (GLOS_FN_RUN, GLOS_FN_JOB; M9 step C), on the app's thread. app: its struct app. */
int agent_post_app(void *app, const struct krun *r, u32 *seq);    /* (app may be 0 with KRUN_DETACH) */
int agent_post_detached(const char *cmd, const char *dir, u32 *seq);   /* the kernel's own: nobody's: 0 (its number in
                                                   *seq, unless NULL), or a GLOS_E_ */
int agent_app_type(void *app, u32 seq, const u16 *keys, u32 n);       /* the keys taken, or -1 */
int agent_app_keys(void *app, u32 seq, u16 *out, u32 room);    /* an ended console job's unread keys, or -1 */
int agent_app_kill(void *app, u32 seq);
int agent_app_forget(void *app, u32 seq);
void agent_app_gone(void *app);                 /* the app has ended: its jobs killed (or let go, if apps now) */
u32 agent_jobs_stat(void *out, u32 room);       /* struct kprog for each job */
u32 agent_job_seq(const void *job);             /* a job's number */
void *agent_job_session(const void *job);       /* (interrupts off) the shell's session that has it, or NULL */
u32 agent_job_by(u32 seq);                      /* the app that started it (its id), or 0 */
/* API 2.0's JOB (kernel/app/api2job.c). */
struct agent_opts {
    u8 direct;                                  /* direct mode */
    u8 exclusive;                               /* 1 an exclusive session, 2 made an app without asking */
    u8 stdin_pipe;                              /* its standard input is what its app writes */
    u8 keep;                                    /* its slot is kept after its end, until agent_app_forget() */
    u8 hidden;                                  /* (with KRUN_CONSOLE) no window: beside the desktop, its output
                                                   kept by stream */
    const char *profile;                        /* the profile it runs with, or NULL */
    u8 env_base;                                /* its krun's env is what it inherits (a shell's whole environment:
                                                   kernel/shell), under its profile's strings; else (an app's RUN)
                                                   over them */
    const char *command;                        /* its command line when longer than struct krun holds (NULL:
                                                   the structure's) */
    const char *file[3];                        /* files for its standard input, output and error (NULL: none) */
    u8 append;                                  /* bit 1, bit 2: the output's, the error's file is added to */
    u8 debug;                                   /* its program stops at its first 32-bit code, for its app's
                                                   debugger (API 2.0's DEBUG) */
    void (*notify)(void *owner);                /* its owner is no app (a shell's session, kernel/shell): this is
                                                   called, interrupts on or off, when the job has moved on or
                                                   written; the owner is what agent_post_job()'s `app` was */
};
int agent_post_job(void *app, const struct krun *r, const struct agent_opts *o, u32 *seq);
int agent_app_read1(void *app, u32 seq, int stream, u8 *out, u32 room);        /* one stream's bytes; -1 no such job */
int agent_app_write(void *app, u32 seq, const u8 *d, u32 n, int eof);          /* the bytes taken, or -1 */
int agent_app_status(void *app, u32 seq, u32 *state, u32 *code, u32 *nout, u32 *nerr, u32 *ticks);
int agent_app_signal(void *app, u32 seq, int brk);     /* Ctrl+C or Ctrl+Break: 0; -1 no such job; -2 not running */

/* The VM thread's side (trap context). */
struct agent_exec {
    const char *path, *t1, *t2;                 /* for the stub: EXEC path with the tail t1 t2 */
    u8 longtail;                                /* the tail is longer than DOS passes: its length says 127 */
    struct dos_regs dos;                        /* or an INT 21h call to make first (a job's drive and folder) */
    const char *dos_path;                       /* ... with this string at DS:DX (the stub's path buffer) */
};
int agent_vm_next(u32 result, const char *comspec, struct agent_exec *x);  /* 1 EXEC, 0 wait, -1 leave, 3 the
                                                   DOS call in x->dos (its answer comes back as result FFFFFFFEh) */
int agent_vm_console(void);                     /* a console job's program runs, in its window still */
int agent_vm_console_job(void);                 /* (#87) a console job runs (full-screen or not) */
void agent_vm_console_full(void);               /* ... and wants the screen: it is a session now */
void agent_vm_console_char(u8 c);               /* its BIOS teletype output */
int agent_vm_wake_pending(void);                /* a job or an exit is waiting for the halted stub */
int agent_vm_capturing(void);
int agent_vm_unattended(void);                  /* the running job has nobody at the PC to answer DOS's questions */
int agent_vm_screen(void);              /* a DOS program has the PC's own screen and keyboard */
u32 agent_vm_screen_had(void **whose);  /* how many have had it and ended, and the last one's owner */
int agent_app_is_app(void *app, u32 seq);       /* the job's program is, or was, a GLOS app */
int agent_vm_app_keys(void *mine);              /* an app with no terminal, not mine's, may read the keyboard */
int agent_app_was_full(void *app, u32 seq);     /* ... has, or had before it ended, the PC's own screen */
void *agent_vm_job(void);                       /* the running job, or 0 */
void *agent_vm_as(void *job);                   /* output is this job's from now (an app's); returns the one before */
void agent_app_done(void *job, u32 result);     /* the app that job became has ended */
void agent_vm_tick(u32 now);                    /* every kernel tick: the kills of a job being ended */
void agent_vm_int21(const struct trapframe *tf);
void agent_vm_answer(u16 ax, int refused);      /* DOS's answer to the call agent_vm_next() asked for (3) */
int agent_vm_stdin(struct trapframe *tf);       /* a job's console input from its app: 0 DOS's call, 1 answered here,
                                                   2 nothing yet (wait, and the INT again) */
void agent_vm_traps(void);
int agent_vm_handle_info(u16 h);                /* the program's handle h's device information (SFT), or -1 */                      /* INT 29h, 16h, 28h trapped as the job running needs */
int agent_vm_int29(const struct trapframe *tf);   /* 1: taken (a console job's), not to be reflected */

#endif
