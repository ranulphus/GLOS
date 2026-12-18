/* A style made by the program (include/glos/gui.h's "styles"; docs/v1/toolkit-parity-plan.md 6, steps S1 and S6): a
 * file of its own, apart from style.c (which every program linking the toolkit has: core.c's scopes are there),
 * because a program that makes a style reads resource files' styles too: gui_style_new and gui_own_style put their
 * properties to use (gui_res_styles, resstyle.c's), and so link them, as stylefont.c links the scaled fonts. The
 * toolkit's own styles (a grid's editors) are made by style.c's gui_style_make, and link nothing more. */
#include "guiint.h"

struct gui_style *gui_style_new(void)
{
    gui_res_styles();
    return gui_style_make();
}

struct gui_style *gui_own_style(struct gui_widget *w)
{
    gui_res_styles();
    return gui_style_own(w);
}
