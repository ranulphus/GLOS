/* The task bar's Menu button: its word and how wide it is (2026-12-13). One measure for the window manager
 * (kernel/wm/wm.c, which draws the button and starts the windows' buttons after it) and for the host's shim
 * (tests/host/glosshim.c, whose SHELL POINT START says where it is): the shim's own figure (62, the "GLOS"
 * button's) outlived the button and put the Help tour's arrow beside it. */
#ifndef K_WMMENU_H
#define K_WMMENU_H
#include "gfx.h"

#define WM_MENU_TEXT   "Menu"           /* (the owner, 2026-12-12) the Start menu's button: its icon and this */
#define WM_MENU_ICON_W 11               /* (the icon: three bars, wm.c's ico_menu) */

/* Its width: a gap, the icon, a gap, the word in the bar's bold font (the theme's: the mono one in Terminal), a gap */
static inline s32 wm_menu_w(const struct gfx_font *bold)
{
    return 6 + WM_MENU_ICON_W + 5 + (bold ? gfx_text_width(bold, WM_MENU_TEXT, -1) : 30) + 10;
}
#endif
