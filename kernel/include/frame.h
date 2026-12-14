/* A window's frame (2026-12-14; step M1 of docs/v1/toolkit-parity-plan.md): its sizes, the part of it at a point and
 * its drawing, from a look and a rectangle alone. The window manager draws its windows' frames with it, and the
 * toolkit its MDI children's (libgui.a and GUI.SHL link kernel/wm/frame.c, as the host shim does), so that a child's
 * frame inside an app's window is the same pixels as a window's on the desktop, in every theme. */
#ifndef K_FRAME_H
#define K_FRAME_H
#include "wm.h"

struct frame {
    struct gfx_rect r;                  /* the frame's rectangle, in the surface's coordinates */
    u32 flags;                          /* the window's WF_: WF_TOOL, WF_FIXED, WF_MAX, WF_NOMIN and WF_HUNG count */
    int focus;                          /* drawn as the focus's (its title bar's colours, the close box marked) */
    const char *title;                  /* UTF-8 */
    const u32 *icon;                    /* its picture, 16 by 16, 0xAARRGGBB; 0: none */
};

#define FRAME_CORNER 12                 /* this near a corner, an edge sizes both ways */

/* A look from a theme's: its colours, style, typeface and frame sizes (the fonts gfx's own); effects as they were.
   The window manager's look (wm_theme) and a toolkit's for its children come from the same theme alike. */
void frame_look(struct wm_look *l, const struct theme_look *c);
extern const struct wm_look wm_look_default;   /* (the core's own, before a theme: the host's tests') */

void frame_sizes(const struct wm_look *l, u32 flags, s32 *b, s32 *th, s32 *bx);   /* border, title bar, boxes' side */
int frame_can(u32 flags, int part);     /* WH_SIZE, WH_MAX, WH_MIN: the frame has it */
int frame_box(const struct wm_look *l, const struct frame *f, int part, struct gfx_rect *r);  /* WH_CLOSE/MAX/MIN */
void frame_client(const struct wm_look *l, const struct frame *f, struct gfx_rect *c);         /* inside it */
int frame_part(const struct wm_look *l, const struct frame *f, s32 x, s32 y);    /* WH_ (WH_SIZE | WD_ for edges) */
void frame_draw(const struct wm_look *l, struct gfx_surface *s, const struct frame *f);  /* within s's clip; nothing
                                           when the clip is inside the client area */

/* What the window manager's other drawing shares with frames. */
void frame_bevel(struct gfx_surface *s, s32 x, s32 y, s32 w, s32 h, u32 lt, u32 dk);
void frame_icon(struct gfx_surface *s, s32 x, s32 y, const u32 *icon);
#endif
