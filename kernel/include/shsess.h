/* A shell's session in the kernel (kernel/shell/shsess.c; docs/v1/shell.md, step S2): GLOS's shell
 * (sdk/shell) on a thread of its own, with a terminal that is bytes each way. (kernel/include/session.h is
 * another thing: a DOS program's hold of the screen.) */
#ifndef K_SHSESS_H
#define K_SHSESS_H
#include "types.h"

struct shsess;

/* For the terminal's side (the ssh thread; later the CONSOLE call and the PC's own screen). cols 0: no
   terminal. kick(arg) is called, from the session's thread, when there is something to read or it has ended. */
struct shsess *shsess_new(u32 cols, u32 rows, void (*kick)(void *arg), void *arg);  /* NULL: no memory, or no DOS
                                                            server */
struct shsess *shsess_app(u32 cols, u32 rows, const char *line, const char *dir, int full, const char *env,
                          void (*kick)(void *arg), void *arg);  /* (full, N6g.5 part two: its machines full-screen
                                           from their start; env, 2.29: NAME=VALUE strings, a NUL after each and one
                                           more, set after the shell's own, or 0) */
/* (N6g.5 part two) A DOS program the desktop starts, its line for a Terminal window of its own (TERM -close; -full):
   1, or 0 (the system VM's, as before) */
int shsess_desktop_line(const char *command, const char *dir, int full, char *out, u32 room);
/* (N6g.6b) ... a GLOS app the desktop starts with [dos] apps_in_machines on that runs in a machine: 1 and the folder
   to run its line in (shsess_app with no terminal), or 0 */
int shsess_desktop_app(const char *command, const char *dir, char *dir_out, u32 room);
int shsess_was_app(const struct shsess *s);     /* (N6g.6b) a machine it ran was made an app (INIT) */
                                                         /* an app's (GLOS_RUN_SHELL): a login (line 0) or a line run,
                                                            with a terminal or none, in a folder (0: DOS's own) */
struct shsess *shsess_local(u32 cols, u32 rows, void (*kick)(void *arg), void *arg);    /* the PC's own screen's
                                                            (kernel/shell/lcon.c): a login in the root of the drive
                                                            DOS started from; a DOS program it runs has the PC's
                                                            screen and keyboard itself */
void shsess_note(struct shsess *s, const char *text);    /* (any context) a line the person at its terminal should
                                                            see: shown above the line being typed, at the prompt
                                                            alone, never among a program's output */
void shsess_redraw(struct shsess *s);                    /* its prompt and the line being typed again, on a fresh
                                                            row: something else wrote on its terminal's screen */
struct shsess *shsess_exec(const char *line, void (*kick)(void *arg), void *arg);   /* no terminal: the one line run, the
                                                            session's end its exit code; what it writes as it is
                                                            (no UTF-8 made of it), errors apart (stream 1) */
u32 shsess_read(struct shsess *s, int stream, u8 *buf, u32 room);       /* what it has written (a terminal's: UTF-8,
                                                            stream 0 alone) */
u32 shsess_waiting(const struct shsess *s);              /* ... how much of it is yet to be read */
u32 shsess_write(struct shsess *s, const u8 *d, u32 n);  /* what was typed there: the bytes taken (the rest is lost) */
void shsess_resize(struct shsess *s, u32 cols, u32 rows);
u32 shsess_machine_id(struct shsess *s);        /* (N6e) the native machine it runs (ndm_id), 0 if none */
/* (S5) For a command the session asked the server for (DISK): who makes its DOS calls (0: the resident stub; else
   the COMMAND.COM of GLOS's whose session this is, with its buffer's size and the flag set when it goes), and a
   variable of that COMMAND.COM's environment as the program that started it gave it (1, or 0: not there). */
void *shsess_dos_via(struct shsess *s, u32 *xfer, const volatile u8 **gone);
int shsess_cmd_env(struct shsess *s, const char *name, char *out, u32 room);
void shsess_size(const struct shsess *s, u32 *cols, u32 *rows);      /* (DEFRAG) its terminal's */
int shsess_ended(const struct shsess *s, int *code);     /* 1 once it has ended (EXIT, Ctrl+D): its exit code */
void shsess_free(struct shsess *s);                      /* the terminal has gone, or the end is taken: the session
                                                            ends if it hasn't, and its memory goes once it has */
void shsess_kill_job(struct shsess *s);                  /* its terminal gone: its program killed (or taken off the
                                                            queue) now, not at the session's next turn */
u32 shsess_feed(struct shsess *s, int stream, const u8 *d, u32 n);       /* (the ssh thread) what a command of the
                                                            server's wrote for it: the bytes taken */
void shsess_fed(struct shsess *s, int code);             /* ... and that command's end */
void shsess_poke(struct shsess *s);                      /* (C3d) ... it has taken input: more may be given it */
int shsess_tty(const struct shsess *s);                  /* (C3d) a terminal's session (a person types there) */
int shsess_ext_in(const struct shsess *s);               /* (C3d) the server's command it runs has a < file */
/* A GLOS_INIT_TERMINAL app's side (interrupts off; kernel/app/api2sys.c): 1 if the terminal is job seq's app's. */
int shsess_term_is(struct shsess *s, u32 seq, u32 *cols, u32 *rows);
u32 shsess_term_read(struct shsess *s, u8 *buf, u32 room);      /* what was typed for it */
u32 shsess_term_write(struct shsess *s, const u8 *d, u32 n);    /* bytes for the terminal: those taken */
/* A COMMAND.COM of GLOS's (kernel/shell/cmdcom.c): its session, with no terminal: the line run (or none), with
   that program's environment (strings, a second NUL after the last); its DOS calls are via's to make. */
struct shsess *shsess_cmd(void *via, const char *line, int shell, const char *env, u32 xfer, const char *pre,
                          void (*kick)(void *arg),
                          void *arg);                    /* xfer: the bytes of its own buffer for DOS calls */
                                                         /* shell: after the line, lines are read (by DOS) and run
                                                            until EXIT */
void shsess_cmd_wake(struct shsess *s);                  /* (the VM's thread) the program it started has ended */
void shsess_cmd_stop(struct shsess *s);                  /* ... or was killed */
/* The session that runs AUTOEXEC.BAT when GLOS is DOS's shell (S4d): the PC's own, or (cols 0) with no terminal;
   the prompt after it where there is a terminal. What the file SET becomes the system's environment. */
struct shsess *shsess_boot(u32 cols, u32 rows, const char *line, void (*kick)(void *arg), void *arg);
void shsess_turn(void);                                  /* the ssh thread's turn: sessions freed whose threads
                                                            have ended since shsess_free() */

#endif
