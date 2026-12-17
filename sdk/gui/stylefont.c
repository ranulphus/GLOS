/* A style's font (include/glos/gui.h's "styles"; docs/v1/toolkit-parity-plan.md 6, step S1, and 1, step R1): a face and
 * a size. A file of its own, apart from style.c (which every program linking the toolkit has: core.c's scopes are
 * there), because a size in pixels or a scaled face needs the scaled fonts (scaled.c, ttf.c: some 15 KB): a program
 * links them when it calls gui_style_font or gui_font_scaled, and not otherwise. */
#include "guiint.h"

/* A face: the bitmap ones (GUI_FONT_THEME, _SANS, _BOLD, _MONO) or a scaled one (a family with style bits). */
static int face_ok(int face)
{
    int family = face & ~(GUI_FS_BOLD | GUI_FS_ITALIC);
    return (face >= GUI_FONT_THEME && face <= GUI_FONT_MONO) || family == GUI_FAMILY_SANS || family == GUI_FAMILY_SERIF
           || family == GUI_FAMILY_MONO;
}

int gui_style_font(struct gui_style *s, int face, int size)
{
    int step = 0, px = 0;
    if (!s || !face_ok(face))
        return -1;
    if (size >= GUI_SIZE_STEP(-1) && size <= GUI_SIZE_STEP(2))
        step = size - GUI_SIZE_STEP(0);
    else if (size >= GUI_FONT_PX_MIN && size <= GUI_FONT_PX_MAX)
        px = size;
    else
        return -1;
    if (px || face > GUI_FONT_MONO)
        gui_scaled_link();                      /* (the scaled fonts put to fonts.c's use: scaled.c) */
    return gui_style_font_set(s, face, step, px);
}
