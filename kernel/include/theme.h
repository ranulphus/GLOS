/* The built-in themes ([desktop] theme; API 2.0's SETTINGS THEME; docs/v1/toolkit-2.md 5): colours by role and
 * the sizes that go with them. The window manager's look and every app's toolkit are drawn from the one in
 * force. Built for the host too (tests/host/theme_test.c). */
#ifndef K_THEME_H
#define K_THEME_H
#include "types.h"

#define THEME_ROLES 32                  /* (GLOS_ROLES) */
#define THEME_DESK_THEME 0xFFFFFFFFu    /* theme_desk: the theme's own desktop colour */

/* (2026-12-12, the owner's theme overhaul) How a theme draws, besides its colours: the window manager's frames and
   title bars and the toolkit's widgets (API 2.27's glos_theme carries it to apps). */
enum { THEME_FRAME_FLAT, THEME_FRAME_BEVEL, THEME_FRAME_RIDGE };       /* a window's border: a line; raised; a ridge */
enum { THEME_FILL_SOLID, THEME_FILL_STRIPES, THEME_FILL_GRADIENT, THEME_FILL_SCANLINES };   /* the active title bar */
enum { THEME_BEVEL_FLAT, THEME_BEVEL_RAISED, THEME_BEVEL_SOFT, THEME_BEVEL_DEEP };   /* widgets: flat; a line and a
                                           shade (GLOS's first look); light and shade, rounded; two rings, square */
enum { THEME_FACE_SANS, THEME_FACE_MONO };                             /* the UI's typeface */
struct theme_style {
    u8 frame, fill, centre, bevel;      /* THEME_FRAME_, THEME_FILL_, titles centred, THEME_BEVEL_ */
    u8 corner, shadow, face;            /* windows' corners' radius and shadows' size (with effects), THEME_FACE_ */
};
/* More roles (the 32 GLOS_ROLE_ are all used): API 2.27's GLOS_ROLE2_. */
enum { THEME_LIGHT, THEME_TITLE2, THEME_DESK2, THEME_GLOW, THEME_SHADOW, THEME_ROLES2 = 8 };

struct theme {
    const char *name;
    u32 flags;                          /* GLOS_THEME_ */
    u32 colour[THEME_ROLES];            /* by GLOS_ROLE_, 0x00RRGGBB */
    s32 border, title, box, bar, scroll, icon, text;
    struct theme_style style;
    u32 colour2[THEME_ROLES2];          /* THEME_LIGHT ... (GFX_NONE where a role isn't used: a glow none) */
};

/* The window manager's part of a theme (its roles, by name: wm.h's look takes them). */
struct theme_look {
    u32 desk, edge, face, text, face_off, text_off, mark, bar, bar_text, bar_on, bar_on_text;
    u32 ground;                         /* (2026-12-12) the theme's face (widgets'): a bevelled border's own */
    u32 light, shade, title2, desk2, glow, shadow;  /* (2026-12-12) bevels' light and shade, the title bar's second
                                           colour, the desktop's, a neon edge (GFX_NONE: none), shadows' */
    struct theme_style style;
    s32 border, title, box;             /* a window's border, its title bar's height, a title box's side */
    /* (2026-12-19, at the end: the toolkit's frame.c and mdi.c have it too) the task bar's: its accent (a button
       that asks for attention, a window's work's progress, the count of notifications held back, a
       notification's top line: GLOS_ROLE_MARK, or where that isn't apart from the bar's text, theme_apart, the
       chosen colour, then the links'), and a minimised window's title, and what can't be used in the desk's
       pop-ups (the bar's text half way to the bar, in the palette's cube; a high-contrast theme's own inactive
       titles' text, which keeps its 7:1) */
    u32 accent, bar_dim;
};
void theme_look(const struct theme *t, struct theme_look *l);
u32 theme_half(u32 a, u32 b);           /* (2026-12-19) half way from a to b, in the palette's cube */
int theme_apart(u32 a, u32 b);          /* (2026-12-19) 1: told apart at a glance (parts' differences 66h or more) */

extern const struct theme themes[];
extern const u32 themes_n;
const struct theme *theme_find(const char *name);       /* 0: no such theme */
#define THEME_DEFAULT "classic"         /* (the owner, 2026-12-12) a fresh GLOS's */

/* [desktop] colour (kernel/core/config.c sets it): the desktop's colour in place of every theme's, or
   THEME_DESK_THEME. theme_desk_of: the desktop's colour now, with t the theme in force. */
extern u32 theme_desk;
u32 theme_desk_of(const struct theme *t);

#endif
