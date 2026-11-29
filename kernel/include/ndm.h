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
#define NDM_SEAMLESS 2                  /* ... a stream until it takes its screen, then its screen on the terminal's
                                           alternate one until it ends (the shell's programs: the owner's choice) */
/* cwd: "D:\\PATH", the folder it starts in (the shell's; 0: its program's), env: NAME=VALUE strings ending with an
   empty one, added to its environment (the shell's variables), or 0. */
struct ndm *ndm_start_dos(const char *path, const char *name, const char *tail, void (*kick)(void *ctx),
                          void *kick_ctx, int flags, const char *cwd, const char *env, int *dos_err);
/* The machines running: a line each, "id prog state" (glos ndos list); and one ended as its command's going ends
   it (glos ndos kill id): 0, or -1 (no such machine). */
u32 ndm_list(char *buf, u32 room);
int ndm_kill(u32 id);
u32 ndm_id(const struct ndm *m);
/* Moves (mickeys) and buttons (bit 0 left, 1 right, 2 middle, as they are now) for machine id's mouse (NDOS MOUSE,
   N6b; a window's focus later): 0, or -1 (no such machine). */
int ndm_mouse(u32 id, int dx, int dy, unsigned buttons);
/* The machine with the game port, as a window's focus will say (NDOS FOCUS, N6b; N6c): 0, or -1 (none such); 0
   for none. */
int ndm_focus(u32 id);
/* What the machines' Sound Blasters play, added to acc (GLOS's mixer's period: its card's interrupt). */
void ndm_mix(s32 *acc, u32 frames, u32 rate);
u32 ndm_read(struct ndm *m, char *buf, u32 room);       /* what the program wrote since the last read */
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

/* A machine's DPMI client (N6d): rm_call's nests on its thread (dpmi.h's struct rm_nests; 0 for a machine with
   no client yet: its thread's ctx is the machine), and the ARPL its nested calls return to. */
struct rm_nests;
struct rm_nests *ndm_nests(void *thread_ctx);
#define NDM_NEST_SEG 0x005Eu
#define NDM_NEST_OFF 0x0008u

#endif
