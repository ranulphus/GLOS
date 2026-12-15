/* Exclusive sessions (supervisor.md §11; kernel/vm/session.c). */
#ifndef K_SESSION_H
#define K_SESSION_H
#include "arch.h"

void session_exec(const struct trapframe *tf);  /* INT 21h 4B00h from V86 code */
void session_terminate(void);
void session_kill(u8 mode, u8 leds);
void session_wait_ticks(u32 t0);                /* after a full-screen program's GLOS call that waited: the BIOS clock's
                                                   lost ticks (api2sess.c) */            /* after a kill's (or abort's) snapshot restore (E5) */                   /* INT 20h, INT 21h 4Ch or 00h from V86 code */
void session_exit_code(void);                   /* INT 21h 4Dh from V86 code */
void session_stub_next(void);                   /* the loader's resident stub's NEXT */
int session_active(void);
u32 session_n(void);                            /* (the running session's number: 0 none) */
const char *session_prog(void);                 /* the session's program's file name */
const u32 *session_ivt(void);                   /* the real-mode vectors as the session found them */
int session_exclusive(void);                    /* glos run --exclusive: it stays a session (app.c) */
int session_app(void);                          /* glos run --app: its program is to be an app without asking */
int session_console(void);
u8 session_bios_mode(void);          /* the BIOS's video mode byte, as it is but for a console job's (session.c) */                      /* a console job's program runs in its window (M9) */
void session_console_full(void);                /* ... and wants the screen */
void session_video(void);                       /* the program in front set a video mode */
int session_pauses(void);                       /* GLOS apps wait for it (not for a program marked as an app, while
                                                   it starts; its end's work) */
u32 session_memory_kb(void);                    /* the session's memory cap (session_cap_kb's), KB: 0 none */
int session_direct(void);                       /* direct mode: its profile, glos run --direct or /DIRECT */
void session_vif_stuck(void);                   /* (vdev.c, any context) its protected-mode code stuck with its virtual IF
                                                   clear: direct mode learned at its end (2026-12-09) */
void session_learn_direct(const char *prog, const char *top_prog);     /* ... the learning: direct = learned in
                                                   prog's profile (top_prog: the session's or machine's first program;
                                                   none where soft FM plays) */
int session_direct_value(const char *prog, const char *v);     /* a profile's direct v gives prog direct mode: 1 the
                                                   user's; learned or library, unless soft FM plays (said once) */
void session_job(int direct, int how, const char *profile, const char *env, int env_base);     /* glos run's options for the stub's next EXEC
                                                   (how: 0, 1 --exclusive, 2 --app) */
int session_profile_known(const char *name);    /* GLOS.CFG has [program NAME] */
u32 session_profile_memory_kb(const char *name);   /* its profile's memory: KB, 0 auto, BI_MEM_NONE none */
/* (the owner's of 2026-12-08) A program's memory cap, KB of each kind (DPMI, XMS, EMS), 0 for none: its profile's
   memory (prof_kb, session_profile_memory_kb's); for auto, its kind (exe.c's dos_exe_glos_kind: kind_of(ctx),
   called only then) says: [dos] memory for a plain DOS program (0), none for an app (1) or a DOS-GL program (2). */
u32 session_cap_kb(u32 prof_kb, int (*kind_of)(void *ctx), void *ctx);
u32 session_stat(char *buf, u32 max);           /* glos stat: the session as a JSON object, or null */
#endif
