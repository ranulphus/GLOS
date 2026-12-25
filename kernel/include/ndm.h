/* Native machines (docs/v1/native-dos.md, native-DOS sessions, NS1-NS2): V86 machines with no DOS under them,
 * whose INT 21h GLOS's own DOS answers (kernel/vm/ndm.c over kernel/ndos/dos21.c). A command starts one with a
 * program and reads what the program writes, as diskcmd.h's do. */
#ifndef K_NDM_H
#define K_NDM_H
#include "types.h"

struct ndm;
struct fsv_vol;

/* A machine started with its first program: path on volume v (the machine's C:, or 0 for none), or image (len
   bytes, a .COM or an .EXE) named name in C:'s root; tail its command tail (" abc"). 0 with *dos_err DOS's error
   for the load (02h no such file, 0Bh not a program, 08h no memory). kick(kick_ctx): called when it has something
   to read or has ended. */
struct ndm *ndm_start(struct fsv_vol *v, const char *path, const u8 *image, u32 len, const char *name,
                      const char *tail, void (*kick)(void *ctx), void *kick_ctx, int *dos_err);
/* ... on the system VM's own drives instead (N6a): its fixed disks' volumes, the same ones its DOS has (each
   volume's lock between them), path a full DOS path ("C:\TEST\NDOSTEST.EXE"); the machine starts on its drive. */
#define NDM_SCREEN 1                    /* (flags) its screen is what its reader gets, as xterm has it (N6c: a
                                           terminal's); else what it writes, as a stream */
#define NDM_SPLIT 4                     /* ... (a stream's) what it writes to stderr kept apart: ndm_read_err (N6g.1) */
#define NDM_SEAMLESS 2                  /* ... a stream until it takes its screen, then its screen on the terminal's
                                           alternate one until it ends (the shell's programs: the owner's choice) */
/* cwd: "D:\\PATH", the folder it starts in (the shell's; 0: its program's), env: NAME=VALUE strings ending with an
   empty one, added to its environment (the shell's variables), or 0. */
struct ndm *ndm_start_dos(const char *path, const char *name, const char *profile, const char *tail,
                          void (*kick)(void *ctx), void *kick_ctx, int flags, const char *cwd, const char *env,
                          int *dos_err);         /* (profile: its profile's name, 0 its program's: a line GLOS's
                                                   COMMAND.COM runs whole has the line's first program's) */
/* The machines running: a line each, "id prog state" (glos ndos list); and one ended as its command's going ends
   it (glos ndos kill id): 0, or -1 (no such machine). */
u32 ndm_list(char *buf, u32 room);
int ndm_kill(u32 id);
int ndm_kill_code(u32 id, u8 code);           /* (N6g.6b) ... with that exit code */
int ndm_kill_one(void);                         /* (N6g.5) the one machine running: 0, -1 none, -2 several */
/* (N6g.5) The shell's line's job number for it (agent_new_seq); that job killed (0, -1 none); glos ps's lines for
   them; and one of them runs (glos reboot refused). */
void ndm_job(struct ndm *m, u32 seq, const char *line);
int ndm_kill_job(u32 seq);
u32 ndm_jobs(char *buf, u32 room);
u32 ndm_dos_list(char *buf, u32 room);  /* (2.40) "NAME ID" a line each: the machines running a DOS program that isn't an
                                           app, a desktop's too (no job number): those "may we end?" can't ask */
int ndm_busy(void);
int ndm_dos_busy(void);                         /* a machine runs a program not GLOS's own app (power.c) */
int ndm_fg_mouse(int dx, int dy, int buttons);  /* (N6g.5) glos mouse for the machine with the PC's mouse: 1 */
struct thread;
struct dpmi_ctx;
int ndm_thread_dpmi(const struct thread *t, struct dpmi_ctx **ctx);    /* (N6g.5, glos gdb) a machine's thread: 1 */
int ndm_thread_ending(const struct thread *t);                          /* ... ending or gone */
u32 ndm_id(const struct ndm *m);
struct app;
struct app *ndm_app(const void *m);             /* (N6g.6b) its DPMI client's app, or 0 */
void ndm_app_set(void *m, struct app *a);
void ndm_set_term(void *m, void *sess);         /* (#84) the shell's session at a terminal that started it, or 0 */
void *ndm_term(const void *m);                  /* ... (interrupts off while it is used: the session's own thread
                                                   clears it before it lets go of the machine) */
u32 ndm_job_seq(const void *m);                 /* its job's number (ndm_job), 0 none */
int ndm_was_app(const struct ndm *m);
struct dpmi_ctx;
int ndm_cache(void *m, struct dpmi_ctx *c, u32 lin, u32 bytes, int wc);  /* (N6g.6c) its DOS memory WC (1) or WB:
                                                   0; -1 not such a range; -2 this CPU can't */
int ndm_cache_query(void *m, u32 lin, u32 bytes);
void ndm_cache_client_end(void *m, struct dpmi_ctx *c);     /* (N6g.6c) its client ends: its WC range given back */   /* (... 2.19's query) 1 all WC, 0 none, 2 some; -1 not its own */
int ndm_stopping(const void *m);                /* (2026-12-17) a kill of it asked for (its session's waits end) */
int ndm_client_marked(void *m);                  /* (N6g.6b) its client's program carries GLOS's app mark (1Ch) */           /* (N6g.6b) 1 if its program was ever made an app (INIT) */
const char *ndm_prog(const void *m);            /* its program's name ("APITEST.EXE") */
int ndm_on_dos_drives(const void *m);
void ndm_post_wake(void *m);                    /* (N6g.6b) its app's other thread posted a DOS call */
void ndm_serve_in_wait(void *m);                /* ... served in its first thread's GLOS wait */
u32 ndm_thread_port(void *m, u32 port, int out, u32 v);    /* ... and such a thread's port: its PIT read only */           /* on the system VM's drives (ndm_start_dos), not the native volume's */
int ndm_irq_pending(const void *m);             /* an interrupt raised on its PIC, or owed by its timer */
u32 ndm_wait_slice(const void *m);              /* ticks to its timer's next period (1-55): an app's wait's slice */
struct iso_vol;
int ndm_cd_open(const struct iso_vol *v);      /* a machine has a file open on that CD volume (N6g.2) */
/* Moves (mickeys) and buttons (bit 0 left, 1 right, 2 middle, as they are now) for machine id's mouse (NDOS MOUSE,
   N6b; a window's focus later): 0, or -1 (no such machine). */
int ndm_mouse(u32 id, int dx, int dy, unsigned buttons);
/* The machine with the game port, as a window's focus will say (NDOS FOCUS, N6b; N6c): 0, or -1 (none such); 0
   for none. */
int ndm_focus(u32 id);
/* What the machines' Sound Blasters play, added to acc (GLOS's mixer's period: its card's interrupt). */
void ndm_mix(s32 *acc, u32 frames, u32 rate);
int ndm_sb_on(void);                            /* a machine has its virtual Sound Blaster: the real card kept running */
u32 ndm_read(struct ndm *m, char *buf, u32 room);       /* what the program wrote since the last read */
u32 ndm_read_err(struct ndm *m, char *buf, u32 room);   /* (NDM_SPLIT) ... to stderr (N6g.1) */
int ndm_done(const struct ndm *m, int *code);           /* 1 once it has ended: its first program's exit code */
void ndm_free(struct ndm *m);                           /* its reader has done with it (or gone) */
/* The characters typed for it that it never read (its end: the shell's type-ahead, as DOS's buffer keeps them for
   COMMAND.COM): how many, taken. */
u32 ndm_unread(struct ndm *m, u8 *buf, u32 room);
void ndm_type(struct ndm *m, const u8 *b, u32 n);       /* its terminal's bytes, typed (NS3) */
void ndm_input_end(struct ndm *m);                      /* nothing more will be typed: a wait for a key ends it */
void ndm_stop(struct ndm *m);                           /* its command has gone: it ends */

/* A test program built into the kernel (NS1, before native volumes): "HELLO". */
extern const u8 ndm_hello[];
extern const u32 ndm_hello_len;

/* A machine's DPMI client (N6d): its context runs on its machine's thread (thread_ctx: the thread's ctx, the
   machine), in its machine's memory, its real-mode entries in its BIOS page (F000:F000: ndm_stub), on its own devices.
   kernel/dpmi's side: */
struct rm_state;
struct dpmi_ctx;
struct dpmi_stub;
struct vpic;
struct trapframe;
#define NDM_BIOS_SEG 0xF000u
#define NDM_LOW_END  0xA0000u
static inline int ndm_low_ok(u32 lin) { return lin < NDM_LOW_END || lin - 0xB8000u < 0x8000u; }  /* (and B8000h) */
struct rm_state *ndm_rm(void *thread_ctx);              /* its thread's real-mode state */
struct dpmi_ctx *ndm_dpmi(void *thread_ctx);            /* its client's context, or 0 */
int ndm_status_own(void *thread_ctx);                   /* full-screen: the VGA's status port passed (host.c) */
struct xms;
struct xms *ndm_xms(void *m);           /* (12-25) a machine's XMS (DRAW CACHE's look at its locked blocks) */
int ndm_fm_own(void *thread_ctx);       /* (12-24) it has the PC's own FM chip, at 388h: its ports passed (host.c) */
void ndm_dpmi_set(void *thread_ctx, struct dpmi_ctx *c);
u8 *ndm_low(void *thread_ctx);                          /* its memory from 0 (its window), for ndm_low_ok's */
u16 ndm_psp(void *thread_ctx);                          /* its DOS's current program */
const struct dpmi_stub *ndm_stub(void);
const struct vpic *ndm_pic(void *thread_ctx);
u32 ndm_memory_kb(void *thread_ctx);                    /* its program's profile's memory, 0 for none */
u32 ndm_held_kb(void);                                  /* (2.33) the machines' memory in all, KB */
/* ... on its thread: */
void ndm_int(struct trapframe *tf, u8 n, u32 next);     /* INT n through its table, back at next */
void ndm_end_now(int code, const char *why) __attribute__((noreturn));  /* it ends (its client's context with it) */
u32 ndm_port_in(u32 port, u32 width);                   /* its devices */
void ndm_port_out(u32 port, u32 v, u32 width);
void ndm_idle(void);                                    /* its client's HLT */
void ndm_fpu_irq(void);                                 /* the FPU's IRQ 13 while its thread ran */
int ndm_screen_fault(u32 lin, u32 err);                 /* a write to its seamless screen: taken, 1 */
void ndm_return(struct trapframe *tf);                  /* back into its V86 code */
void ndm_dpmi_return(struct trapframe *tf);             /* back into its client's protected-mode code */

/* A machine's picture for its viewer (N6e; the API's machine frame, the Terminal's tab): if machine id's counter
   (a mode, a colour or a pixel changed: glos/vgapix.h) is no longer since, its mode's memory copied into dst (room
   bytes: VGA_MEM_MAX) and its state into *st; the counter, == since when nothing changed (nothing copied), or -1
   (no such machine, or a text mode). The viewer's right to it is the caller's to check (ndm_id: the session's). */
/* The screen machine (N6f): the PC's keyboard's and mouse's bytes while a machine has the screen (from their
   interrupt: 1 if that machine took it), and the kill hotkey (1 if a machine had the screen: it ends). */
int ndm_screen_key(u8 b);
int ndm_screen_aux(u8 b);
int ndm_screen_kill(void);
int ndm_screen_switch(void);                     /* Ctrl+Alt+Tab: 1 if a full-screen machine went or came (N6f.2) */
int ndm_screen_window(void);                     /* Alt+Enter on the card: 1 if it goes back to its window (N6f.3) */
int ndm_full(u32 id, int on);                    /* glos ndos full/window: 0, or -1 (no such machine) */
int ndm_lfb_ok(u32 phys, u32 size);              /* DPMI 0800h: the screen machine's card's LFB (N6f.4), or one of its
                                                   own locked XMS blocks (12-25) */
int ndm_shot_park_ask(void);                     /* glos shot: the full-screen machine to stand still (1: asked) */
int ndm_shot_parked(void);                       /* ... it does (or there is none) */
void ndm_shot_unpark(void);                      /* ... the capture done: it goes on */
struct vga_state;
int ndm_frame(u32 id, u32 since, void *dst, u32 room, struct vga_state *st);

struct trapframe;
int ndm_gp_fast(struct trapframe *tf, const u8 *b);    /* (#86) its DPMI client's CLI, STI, PIT read and latch at once:
                                                   1 done, 0 the general way */
int ndm_agp_sysvm(u32 addr, u32 port, u32 v, int w);     /* (W1b) the system VM's write to an AGP command (the
                                                   bridge's or the card's): 1 done here (written or refused), 0 not one */
void ndm_agp_sysvm_drop(void);
void ndm_agp_sysvm_session_end(u32 n);          /* (W1b) a system-VM session's end, its card settled: its own open
                                                   AGP record dropped */                  /* (W1b) an owned window's end, its engine idle: the system VM's AGP put
                                                   back as before its first write; a no-op with nothing recorded */
int ndm_ending_wait(void);                      /* (#89) GLOS leaving: 1 while a stopped machine's end isn't done
                                                   yet (bounded, then said and 0) */
#endif
