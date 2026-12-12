/* The present state and the visible rectangles of app-presented windows (kernel/wm/pstate.c; API 2.28's
 * DRAW_PRESENT_BEGIN and END, docs/v1/glwin-api.md §4 and §5).
 *
 * Pure, so the host test (tests/host/pstate_test.c) runs it: the kernel's side (kernel/wm/present.c) keeps one
 * struct pstate for the desktop, interrupts off around each call, and gives it what the window manager and the
 * card say. Nothing here knows of either.
 *
 *   - The present state: one present at a time on the screen, an app's on one of its windows, from BEGIN until
 *     END (or the app's end, or the limit: 100 ms). Ended other than by END it is first SETTLING: the engine is
 *     to be quieted (the card's settle) before GLOS touches the screen again, and the state is shut until then.
 *   - A window's generation: a count, bumped at a BEGIN when anything that BEGIN answers is not what it was at
 *     the window's last BEGIN (its place and size, what of it shows, the screen's surface, the card taken and
 *     given back), seen as a 64-bit hash of all of it. 0 is never a generation (an app's "none yet").
 *   - The visible rectangles: a window's content area, clipped to the screen, less what lies over it, as
 *     rectangles that don't overlap, top to bottom and left to right in each band of rows (the regions of X's
 *     "y-x banded" kind: rows with the same spans are one rectangle). */
#ifndef K_PSTATE_H
#define K_PSTATE_H

#include "types.h"

#define PSTATE_LIMIT   103u                     /* ticks (1024 to the second) a present may be open: 100 ms */
#define PSTATE_WINDOWS 16                       /* windows with a present's record at once */
#define PSTATE_OVER    64                       /* rectangles over a window taken one by one; past that, the rest
                                                   as one with their bounding box (it says less shows than does:
                                                   never more) */

struct pstate_rect { s32 x, y, w, h; };         /* (the layout of glos_rect_xywh and gfx_rect) */

enum { PS_NONE, PS_OPEN, PS_SETTLING };

/* What a window's generation is a hash of, besides its rectangles. */
struct pstate_view {
    struct pstate_rect content;                 /* its content area on the screen, as it is (unclipped) */
    u32 shown;                                  /* 0: hidden or minimised */
    u32 surf_offset, surf_pitch;                /* the screen's surface: where in the card's memory, its rows */
    s32 surf_w, surf_h;
    u32 surf_format;                            /* its pixels, packed (bpp and the fields' places and sizes) */
    u32 taken;                                  /* the card taken (a session, a machine) and given back: a count */
};

/* A window's record: its generation, and what its last END left for the desktop. */
struct pstate_win {
    u32 id, app;                                /* (id 0: a free record) */
    u32 gen;
    u32 sent;                                   /* the generation whose rectangles an opened present gave the app (not
                                                   OBSCURED's, GLOS_E_ROOM's): SAME only for that one */
    u64 hash;                                   /* at its last BEGIN */
    u32 drawn;                                  /* the window's draw count at its last END (pstate_end) */
    u8 seen;                                    /* a present of it has ended */
    s32 w, h;                                   /* its content's size at its last BEGIN (END's front checked by it) */
    u32 bpp;                                    /* ... and the screen's bits a pixel then */
    u32 fmt;                                    /* its front block's format, as its first END found the screen
                                                   (16: 565, 32: x8r8g8b8; 0: no END yet), kept: a screen of another
                                                   format after it is the app's to leave (pstate_fmt_ok) */
};

/* The rectangle builder's room (kept with the state: one BEGIN at a time builds). */
struct pstate_scratch {
    struct pstate_rect over[PSTATE_OVER];
    s32 ys[2 * PSTATE_OVER + 2];
    s32 span[PSTATE_OVER + 1][2], pend[PSTATE_OVER + 1][2];
    s32 cut[PSTATE_OVER][2];
};

struct pstate {
    u8 state;                                   /* PS_ */
    u32 app, win, gen;                          /* while not PS_NONE: whose, which window, BEGIN's generation */
    u32 start;                                  /* BEGIN's tick */
    u32 drawn;                                  /* the window's draw count at BEGIN */
    struct pstate_win w[PSTATE_WINDOWS];
    struct pstate_scratch sc;
};

/* The visible rectangles of content (screen coordinates) on a screen, under `over` (n of them, any; clipped
   here): how many there are. The first `room` are written to out; every one is folded into *hash (FNV-1a,
   start it at PSTATE_HASH0). 0: nothing of it shows. */
#define PSTATE_HASH0 0xCBF29CE484222325ull
u32 pstate_rects(struct pstate_scratch *sc, const struct pstate_rect *content, const struct pstate_rect *screen,
                 const struct pstate_rect *over, u32 n, struct pstate_rect *out, u32 room, u64 *hash);
u64 pstate_hash(const struct pstate_view *v, u32 n_rects, u64 rects_hash);     /* all that BEGIN answers */

/* A window's record (make: one made if it has none; NULL when every record is taken, or none and !make). */
struct pstate_win *pstate_win(struct pstate *ps, u32 id, u32 app, int make);
u32 pstate_gen(struct pstate_win *pw, u64 hash);        /* its generation now: bumped if hash isn't its last */
int pstate_again(const struct pstate_win *pw, u32 drawn);       /* GLOS drew it since its last present (or it has
                                                   had none): PRESENT_AGAIN */
int pstate_same(const struct pstate_win *pw, u32 gen_in);      /* PRESENT_SAME: the app's gen is the window's now,
                                                   and its rectangles were given for it */
void pstate_sent(struct pstate_win *pw);        /* (a present opened, the rectangles in the app) for its gen now */
u32 pstate_fmt(struct pstate_win *pw, u32 now);  /* (END) its front's format: the one it has, or now's, kept */
int pstate_fmt_ok(const struct pstate *ps, u32 app, u32 now);  /* none of the app's windows' fronts is of a format
                                                   other than the screen's now: it may present (BEGIN, gpuwin) */
void pstate_win_gone(struct pstate *ps, u32 id);
void pstate_app_gone(struct pstate *ps, u32 app);       /* its windows' records */

/* The state. */
#define PS_E_SHUT  (-1)                         /* (begin) a present is open, or settling: anyone's */
#define PS_E_GEN   (-2)                         /* (end) not BEGIN's generation: the present stays open */
#define PS_E_NONE  (-3)                         /* (end) no present of this app's is open */
#define PS_E_OTHER (-4)                         /* (end) the app's present is on another window, or settling */
int pstate_begin(struct pstate *ps, u32 app, u32 win, u32 gen, u32 drawn, u32 now);    /* 0 (open), PS_E_SHUT */
int pstate_end(struct pstate *ps, u32 app, u32 win, u32 gen);  /* 0 (closed), PS_E_ */
int pstate_abort(struct pstate *ps, u32 app);   /* an open present of the app's (0: anyone's) now SETTLING: 1 */
void pstate_settled(struct pstate *ps);         /* SETTLING: done (PS_NONE) */
int pstate_expired(const struct pstate *ps, u32 now);  /* open longer than the limit */
int pstate_shut(const struct pstate *ps);       /* open or settling: GLOS keeps off the screen */
int pstate_holds(const struct pstate *ps, u32 app);    /* ... the app's */

#endif
