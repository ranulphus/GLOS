/* App-presented windows: the screen held for an app's present (kernel/wm/present.c; API 2.28's
 * DRAW_PRESENT_BEGIN and END, docs/v1/glwin-api.md §4-7).
 *
 * The card-independent part. A card's own part (struct present_card) says where its screen is in its memory,
 * whether an offset lies in an app's block, and when it was taken and given back; the Matrox's is in
 * kernel/gfx/mga.c. The engine itself is the GPU lock's (kernel/gfx/gpu.c): taken from an app that is ended
 * inside a present, and reset before anyone else uses it or GLOS touches the screen. */
#ifndef K_PRESENT_H
#define K_PRESENT_H

#include "types.h"

struct app;
struct glos_gpu;
struct glos_present_begin;
struct glos_present_end;
struct pstate_rect;

/* ---- a card's part */
struct present_card {
    int (*up)(void);                            /* the desktop is on the card now, its engine the GPU lock's: 1 */
    int (*desk)(void);                          /* the desktop's card, also while a session holds it: 1 */
    void (*surface)(u32 *offset);               /* where the screen begins in the card's memory */
    u32 (*taken)(void);                         /* a count: the card taken (a session, a mode set) and given back */
    int (*block)(u32 app, u32 off, u32 len);    /* [off, off + len) lies in one block of the app's: 1 */
    void *(*ptr)(u32 off);                      /* the kernel's address of an offset in the card's memory */
    u32 vendor, regs_bytes;                     /* DRAW_GPU's 2.28 numbers (regs2: none so far) */
    /* (W1b; W2 G6) The engine lent to windowed GL's claimant: the desktop drawn by the CPU meanwhile, the engine
       back at the claim's end (app 0); lent: whose it is (0: the desktop's); owned: DRAW_GPU says ENGINE_OWNED */
    void (*lend)(u32 app);
    u32 (*lent)(void);
    u32 owned;
};
extern const struct present_card mga_present_card;
extern struct present_card radeon_present_card;        /* (W2 G5: kernel/gfx/radeon_gpu.c; regs_bytes set at its up) */
u32 present_engine_lent(void);
void present_front_drop(u32 app);
u32 present_begins(void);                       /* (W2) BEGINs asked so far */               /* (W2) its fronts' contents undefined: not drawn till its next END */                  /* the claimant the engine is lent to, 0: none (desk.c's ext_own) */

/* ---- the gate: GLOS's own use of the screen's pixels while an app's present may be open */
void screen_wait(void);                         /* until no present is open (its limit ends one); never call with
                                                   desk_lock held, nor anything END needs */
void screen_enter(void);                        /* ... and the screen GLOS's until screen_leave: no BEGIN between */
int screen_try_enter(void);                     /* ... or 0 at once while one is open: the caller comes back later */
void present_want(int on);                      /* (interrupts off) a desk_lock waits at the gate: BEGIN refused till
                                                   it holds the lock (on 1, then 0) */
void screen_leave(void);
int present_shut(void);                         /* (interrupts off) a present is open, or ending */
void present_poll(void);                        /* from anywhere, without waiting: one over its limit ended */

/* ---- the GPU lock's (gpu.c) */
int present_holds(const struct app *a);         /* (interrupts off) the app's present is open: its engine is not
                                                   taken at its safe points (only by its end) */
void present_settled(void);                     /* the engine was reset at a handover: an ended present's screen
                                                   is GLOS's again */

/* ---- the API's (api2.c, api2win.c). BEGIN and END never wait and are never safe points: the engine stays the
   app's across both (gpu.c's held and lost don't move). */
int present_gpuwin(const struct app *a, int in_machine);       /* GLOS_MACHINE_GPUWIN for this program (a: NULL
                                                   for one that isn't an app) */
void present_gpu(struct app *a, struct glos_gpu *g, u32 want);  /* DRAW_GPU's 2.28 answer (want: its gpuwin ask) */
void present_gpu_release(struct app *a);        /* its DRAW_GPU hold let go (GLOS_GPU_RELEASE): the card for
                                                   windowed GL free, its windows' records and fronts forgotten */
typedef int (*present_put)(void *ctx, const struct glos_present_begin *q, const struct pstate_rect *r, u32 n);
int present_begin(struct app *a, u32 win, struct glos_present_begin *q, present_put put, void *ctx);
                                                /* 0 (opened, or OBSCURED), or a GLOS_E_ (GLOS_E_ROOM: nothing open);
                                                   put() writes the answer and the rectangles into the app (0, or -1)
                                                   before anything is opened */
int present_end(struct app *a, u32 win, const struct glos_present_end *q);     /* 0, or a GLOS_E_ */
void present_app_gone(struct app *a);           /* its end (on its thread): an open present closed, the engine
                                                   settled, before its windows and blocks go */

/* ---- the desktop's (deskapp.c, under desk_lock): what ENDs (and ended presents) left for it */
#define PF_SET     1                            /* the window's pixels are the block at off (pitch) from now on, in
                                                   the format of bpp (16: 565, 32: x8r8g8b8) */
#define PF_QUIET   2                            /* ... and the screen shows them already: nothing to compose */
#define PF_DAMAGE  4                            /* the window to be drawn again (a present ended other than by END) */
#define PF_POINTER 8                            /* the pointer to be drawn again (the software's, over it) */
struct present_front { u32 win, app, off, pitch, bpp, how; };
int present_front_take(struct present_front *f);       /* the next: 1, or 0 */
void *present_front_ptr(u32 app, u32 off, u32 pitch, s32 w, s32 h, u32 bpp);   /* the block as a window's pixels
                                                   of that size: its address, or NULL (not the app's now) */
void *present_vram_ptr(u32 off);              /* (12-31) the present card's address of an offset in its memory, 0 none */

#endif
