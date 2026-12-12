/* FILES: the desktop's wallpaper (phase D, docs/v1/phase-d.md D4).
 *
 * [desktop] wallpaper names a picture; [desktop] wallpaper_style says how it is put on the desktop (wallmake.h:
 * fill, stretch, centre or tile). The shell makes it once into a picture the desktop's size, draws that under the
 * icons, and makes it again when either setting or the screen changes. With none, or one that can't be read, the
 * desktop is its theme's colour. The 2D library dithers it on an 8-bit desktop. */
#define WALLMAKE_STB_ELSEWHERE          /* (the decoders' code is picfile.c's here: thumbs.c) */
#include "wallmake.h"

#include "files.h"

static unsigned *wall;                  /* the desktop's picture, 00RRGGBBh, wall_w by wall_h (NULL: none) */
static int wall_w, wall_h;

/* The wallpaper made for a desktop w by h, from the settings as they are now. 1 if there is one. */
int wall_load(int w, int h)
{
    char path[200], style[16];
    int set = 0;
    free(wall);
    wall = NULL;
    path[0] = style[0] = 0;
    if (glos_setting_get("desktop", "wallpaper", path, sizeof path, &set) != 0 || !path[0])
        return 0;
    glos_setting_get("desktop", "wallpaper_style", style, sizeof style, &set);
    wall = wallmake(path, style, w, h, GUI_ROLE(GLOS_ROLE_DESK));
    wall_w = w, wall_h = h;
    return wall != NULL;
}

/* The desktop's background in a part of the surface w by h at ox, oy (the desktop's window): the wallpaper, or
   the theme's colour. */
void wall_draw(struct gfx_surface *s, int ox, int oy, int w, int h)
{
    unsigned a = GUI_ROLE(GLOS_ROLE_DESK), b = gui_theme.colour2[GLOS_ROLE2_DESK2];
    int y, k;
    if (wall && wall_w == w && wall_h == h) {
        gfx_image(s, ox, oy, wall, wall_w, wall_h, (unsigned)wall_w);
        return;
    }
    if (b == a || (b >> 24) || h < 2 || gui_theme.title_fill != GLOS_FILL_GRADIENT) {
        gfx_fill(s, ox, oy, w, h, a);           /* (the theme's colour: a gradient only with a theme of gradients,
                                                   synthwave's, 2.27; [desktop] colour makes DESK2 the same) */
        return;
    }
    for (y = 0; y < h; y++) {                   /* from the desktop's colour at the top to DESK2 at the bottom */
        unsigned c = 0;
        for (k = 0; k < 24; k += 8) {
            int ca = (int)(a >> k & 255), cb = (int)(b >> k & 255);
            c |= (unsigned)(ca + (cb - ca) * y / (h - 1)) << k;
        }
        gfx_fill(s, ox, oy + y, w, 1, c);
    }
}
