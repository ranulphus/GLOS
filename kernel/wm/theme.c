/* The built-in themes (theme.h). Every colour is one of the 8-bit desktop's palette (each part 00, 33, 66, 99,
 * CC or FF: kernel/gfx/pal.c's cube), so a theme looks the same at every depth (a gradient's steps between are
 * the nearest at 8 bits). Since the owner's overhaul (2026-12-12) there are four, Classic first (a fresh GLOS's),
 * each with its own sizes and style (theme.h): Slate, GLOS's look since M7, and its Dark and High contrast went
 * with it. A theme's frame sizes change every window's frame round its client area (wm_sizes). */
#include "glos/api.h"
#include "gfx.h"
#include "theme.h"

const struct theme themes[] = {
    /* (2026-12-12, the owner's overhaul) Classic: GLOS's own grey desktop in the spirit of the late-90s classics
       (no one's patterns, icons or fonts copied): light grey faces, soft raised bevels, the active title bar ribbed
       in light and shade with its title centred on plain grey, raised title boxes and task bar, slightly rounded
       corners and a soft shadow where effects are on. A fresh GLOS's theme, so it keeps GLOS's frame sizes (a
       line round a window, an 18-pixel title bar): the apps were made to fit 640x480 in those. */
    { "classic", 0, {
        [GLOS_ROLE_FACE] = 0xCCCCCC, [GLOS_ROLE_FACE_TEXT] = 0x000000,
        [GLOS_ROLE_FIELD] = 0xFFFFFF, [GLOS_ROLE_FIELD_TEXT] = 0x000000,
        [GLOS_ROLE_LINE] = 0x666666, [GLOS_ROLE_DIM] = 0x999999, [GLOS_ROLE_SHADE] = 0x999999,
        [GLOS_ROLE_DARK] = 0x666666,
        [GLOS_ROLE_MARK] = 0x336699, [GLOS_ROLE_MARK_TEXT] = 0xFFFFFF,
        [GLOS_ROLE_CHOSEN] = 0x333399, [GLOS_ROLE_CHOSEN_TEXT] = 0xFFFFFF,
        [GLOS_ROLE_LINK] = 0x0033CC,
        [GLOS_ROLE_DESK] = 0x666699, [GLOS_ROLE_FRAME] = 0x000000,
        [GLOS_ROLE_TITLE] = 0xCCCCCC, [GLOS_ROLE_TITLE_TEXT] = 0x000000,
        [GLOS_ROLE_TITLE_OFF] = 0xCCCCCC, [GLOS_ROLE_TITLE_OFF_TEXT] = 0x666666,
        [GLOS_ROLE_CLOSE] = 0xCCCCCC,
        [GLOS_ROLE_BAR] = 0xCCCCCC, [GLOS_ROLE_BAR_TEXT] = 0x000000,
        [GLOS_ROLE_BAR_ON] = 0x999999, [GLOS_ROLE_BAR_ON_TEXT] = 0x000000,
        [GLOS_ROLE_CODE_KEYWORD] = 0x0033CC, [GLOS_ROLE_CODE_STRING] = 0x006633,
        [GLOS_ROLE_CODE_COMMENT] = 0x666666, [GLOS_ROLE_CODE_NUMBER] = 0x993300,
        [GLOS_ROLE_CODE_TYPE] = 0x660099, [GLOS_ROLE_CODE_DIRECTIVE] = 0x996600,
        [GLOS_ROLE_ERROR] = 0xCC0000, [GLOS_ROLE_GOOD] = 0x006633 },
      1, 18, 10, 20, 14, 16, 1,         /* (GLOS's frame: apps sized for 640x480 fit as they always have) */
      { THEME_FRAME_RIDGE, THEME_FILL_STRIPES, 1, THEME_BEVEL_SOFT, 4, 4, THEME_FACE_SANS },
      { 0xFFFFFF, 0x999999, 0x666699, GFX_NONE, 0x000000 } },
    /* Terminal: a hacker's screen, and GLOS's dark theme (the owner, 2026-12-12): black, phosphor green, the mono
       face for everything, thin square frames, the active title bar in scan lines. No corners, no shadows. */
    { "terminal", GLOS_THEME_DARK, {
        [GLOS_ROLE_FACE] = 0x000000, [GLOS_ROLE_FACE_TEXT] = 0x33FF33,
        [GLOS_ROLE_FIELD] = 0x000000, [GLOS_ROLE_FIELD_TEXT] = 0x33FF33,
        [GLOS_ROLE_LINE] = 0x009900, [GLOS_ROLE_DIM] = 0x006600, [GLOS_ROLE_SHADE] = 0x003300,
        [GLOS_ROLE_DARK] = 0x00CC00,
        [GLOS_ROLE_MARK] = 0x33FF33, [GLOS_ROLE_MARK_TEXT] = 0x000000,
        [GLOS_ROLE_CHOSEN] = 0x33FF33, [GLOS_ROLE_CHOSEN_TEXT] = 0x000000,
        [GLOS_ROLE_LINK] = 0x99FF99,
        [GLOS_ROLE_DESK] = 0x000000, [GLOS_ROLE_FRAME] = 0x00CC00,
        [GLOS_ROLE_TITLE] = 0x006600, [GLOS_ROLE_TITLE_TEXT] = 0x99FF99,
        [GLOS_ROLE_TITLE_OFF] = 0x000000, [GLOS_ROLE_TITLE_OFF_TEXT] = 0x009900,
        [GLOS_ROLE_CLOSE] = 0x33FF33,
        [GLOS_ROLE_BAR] = 0x000000, [GLOS_ROLE_BAR_TEXT] = 0x33FF33,
        [GLOS_ROLE_BAR_ON] = 0x33FF33, [GLOS_ROLE_BAR_ON_TEXT] = 0x000000,
        [GLOS_ROLE_CODE_KEYWORD] = 0x99FF99, [GLOS_ROLE_CODE_STRING] = 0xCCCC33,
        [GLOS_ROLE_CODE_COMMENT] = 0x339933, [GLOS_ROLE_CODE_NUMBER] = 0x33FFCC,
        [GLOS_ROLE_CODE_TYPE] = 0x66FF66, [GLOS_ROLE_CODE_DIRECTIVE] = 0xFFCC33,
        [GLOS_ROLE_ERROR] = 0xFF3333, [GLOS_ROLE_GOOD] = 0x33FF33 },
      1, 18, 10, 20, 14, 16, 1,
      { THEME_FRAME_FLAT, THEME_FILL_SCANLINES, 0, THEME_BEVEL_FLAT, 0, 0, THEME_FACE_MONO },
      { 0x33FF33, 0x003300, 0x000000, GFX_NONE, 0x000000 } },
    /* Synthwave: a retro sunset, and GLOS's high-contrast theme (the owner, 2026-12-12: every text on its ground
       7:1 or more, WCAG's AAA, theme_test's): deep indigo faces, magenta and cyan neon, light pinks and cyan under
       black text, the active title bar a gradient from deep pink to indigo under a cyan edge, soft rounded widgets,
       the desktop a gradient from indigo to orange. */
    { "synthwave", GLOS_THEME_DARK | GLOS_THEME_CONTRAST, {
        [GLOS_ROLE_FACE] = 0x330066, [GLOS_ROLE_FACE_TEXT] = 0xFFCCFF,
        [GLOS_ROLE_FIELD] = 0x000033, [GLOS_ROLE_FIELD_TEXT] = 0x66FFFF,
        [GLOS_ROLE_LINE] = 0xFF99FF, [GLOS_ROLE_DIM] = 0x9966CC, [GLOS_ROLE_SHADE] = 0x000033,
        [GLOS_ROLE_DARK] = 0x6633CC,
        [GLOS_ROLE_MARK] = 0xFF66FF, [GLOS_ROLE_MARK_TEXT] = 0x000000,
        [GLOS_ROLE_CHOSEN] = 0x33FFFF, [GLOS_ROLE_CHOSEN_TEXT] = 0x000000,
        [GLOS_ROLE_LINK] = 0x33FFFF,
        [GLOS_ROLE_DESK] = 0x330066, [GLOS_ROLE_FRAME] = 0xFF33CC,
        [GLOS_ROLE_TITLE] = 0x990066, [GLOS_ROLE_TITLE_TEXT] = 0xFFFFFF,
        [GLOS_ROLE_TITLE_OFF] = 0x330066, [GLOS_ROLE_TITLE_OFF_TEXT] = 0xCC99FF,
        [GLOS_ROLE_CLOSE] = 0x33FFFF,
        [GLOS_ROLE_BAR] = 0x000033, [GLOS_ROLE_BAR_TEXT] = 0xFF99FF,
        [GLOS_ROLE_BAR_ON] = 0xFF66FF, [GLOS_ROLE_BAR_ON_TEXT] = 0x000000,
        [GLOS_ROLE_CODE_KEYWORD] = 0xFF66CC, [GLOS_ROLE_CODE_STRING] = 0x66FFFF,
        [GLOS_ROLE_CODE_COMMENT] = 0xCC99FF, [GLOS_ROLE_CODE_NUMBER] = 0xFFCC33,
        [GLOS_ROLE_CODE_TYPE] = 0x99CCFF, [GLOS_ROLE_CODE_DIRECTIVE] = 0xFF9933,
        [GLOS_ROLE_ERROR] = 0xFF9999, [GLOS_ROLE_GOOD] = 0x33FFCC },
      2, 20, 10, 22, 14, 16, 1,
      { THEME_FRAME_FLAT, THEME_FILL_GRADIENT, 1, THEME_BEVEL_SOFT, 3, 6, THEME_FACE_SANS },
      { 0xFF99FF, 0x330066, 0xFF6633, 0x33FFFF, 0x000000 } },
    /* Ninety-Eight: GLOS's own late-90s office desktop (no one's names, logos or fonts): a teal desktop, grey faces
       with deep square bevels, the active title bar a gradient from navy to light blue under a white bold title
       on the left, raised title buttons. Square corners, no shadows. */
    { "ninety-eight", 0, {
        [GLOS_ROLE_FACE] = 0xCCCCCC, [GLOS_ROLE_FACE_TEXT] = 0x000000,
        [GLOS_ROLE_FIELD] = 0xFFFFFF, [GLOS_ROLE_FIELD_TEXT] = 0x000000,
        [GLOS_ROLE_LINE] = 0x000000, [GLOS_ROLE_DIM] = 0x999999, [GLOS_ROLE_SHADE] = 0x666666,
        [GLOS_ROLE_DARK] = 0x333333,
        [GLOS_ROLE_MARK] = 0x000099, [GLOS_ROLE_MARK_TEXT] = 0xFFFFFF,
        [GLOS_ROLE_CHOSEN] = 0x000099, [GLOS_ROLE_CHOSEN_TEXT] = 0xFFFFFF,
        [GLOS_ROLE_LINK] = 0x0000CC,
        [GLOS_ROLE_DESK] = 0x006666, [GLOS_ROLE_FRAME] = 0x000000,
        [GLOS_ROLE_TITLE] = 0x000066, [GLOS_ROLE_TITLE_TEXT] = 0xFFFFFF,
        [GLOS_ROLE_TITLE_OFF] = 0x666666, [GLOS_ROLE_TITLE_OFF_TEXT] = 0xCCCCCC,
        [GLOS_ROLE_CLOSE] = 0xCCCCCC,
        [GLOS_ROLE_BAR] = 0xCCCCCC, [GLOS_ROLE_BAR_TEXT] = 0x000000,
        [GLOS_ROLE_BAR_ON] = 0xFFFFFF, [GLOS_ROLE_BAR_ON_TEXT] = 0x000000,
        [GLOS_ROLE_CODE_KEYWORD] = 0x0000CC, [GLOS_ROLE_CODE_STRING] = 0x006600,
        [GLOS_ROLE_CODE_COMMENT] = 0x666666, [GLOS_ROLE_CODE_NUMBER] = 0x993300,
        [GLOS_ROLE_CODE_TYPE] = 0x660099, [GLOS_ROLE_CODE_DIRECTIVE] = 0x996600,
        [GLOS_ROLE_ERROR] = 0xCC0000, [GLOS_ROLE_GOOD] = 0x006600 },
      4, 20, 14, 22, 16, 16, 1,
      { THEME_FRAME_BEVEL, THEME_FILL_GRADIENT, 0, THEME_BEVEL_DEEP, 0, 0, THEME_FACE_SANS },
      { 0xFFFFFF, 0x3399CC, 0x006666, GFX_NONE, 0x000000 } },
};
const u32 themes_n = sizeof themes / sizeof themes[0];

/* (API 2.27) The style's numbers are the API's. */
_Static_assert(THEME_FRAME_RIDGE == GLOS_FRAME_RIDGE && THEME_FILL_SCANLINES == GLOS_FILL_SCANLINES
               && THEME_BEVEL_DEEP == GLOS_BEVEL_DEEP && THEME_FACE_MONO == GLOS_FACE_MONO
               && THEME_SHADOW == GLOS_ROLE2_SHADOW && THEME_ROLES2 == 8, "theme.h's style as api.h's");

const struct theme *theme_find(const char *name)
{
    u32 i, k;
    for (i = 0; i < themes_n; i++) {
        for (k = 0; themes[i].name[k] && themes[i].name[k] == name[k]; k++) ;
        if (themes[i].name[k] == name[k])
            return &themes[i];
    }
    return 0;
}

u32 theme_desk = THEME_DESK_THEME;

u32 theme_desk_of(const struct theme *t) { return theme_desk != THEME_DESK_THEME ? theme_desk : t->colour[GLOS_ROLE_DESK]; }

/* (2026-12-19) Half way from one colour to another, each part to the nearest of the palette's six levels (so the
   same at every depth, as the themes' own colours are). */
u32 theme_half(u32 a, u32 b)
{
    u32 r = 0, k, v;
    for (k = 0; k < 24; k += 8) {
        v = ((a >> k & 255) + (b >> k & 255) + 1) / 2;
        r |= (v + 25) / 0x33 * 0x33 << k;
    }
    return r;
}

/* (2026-12-19) Two colours told apart at a glance: their parts' differences add up to two of the palette's steps
   (66h) or more. */
int theme_apart(u32 a, u32 b)
{
    u32 k, d = 0;
    s32 v;
    for (k = 0; k < 24; k += 8) {
        v = (s32)(a >> k & 255) - (s32)(b >> k & 255);
        d += (u32)(v < 0 ? -v : v);
    }
    return d >= 0x66;
}

void theme_look(const struct theme *t, struct theme_look *l)
{
    l->desk = theme_desk_of(t);
    l->edge = t->colour[GLOS_ROLE_FRAME];
    l->face = t->colour[GLOS_ROLE_TITLE];
    l->text = t->colour[GLOS_ROLE_TITLE_TEXT];
    l->face_off = t->colour[GLOS_ROLE_TITLE_OFF];
    l->text_off = t->colour[GLOS_ROLE_TITLE_OFF_TEXT];
    l->mark = t->colour[GLOS_ROLE_CLOSE];
    l->bar = t->colour[GLOS_ROLE_BAR];
    l->bar_text = t->colour[GLOS_ROLE_BAR_TEXT];
    l->bar_on = t->colour[GLOS_ROLE_BAR_ON];
    l->bar_on_text = t->colour[GLOS_ROLE_BAR_ON_TEXT];
    l->ground = t->colour[GLOS_ROLE_FACE];
    l->light = t->colour2[THEME_LIGHT], l->shade = t->colour[GLOS_ROLE_SHADE];
    l->title2 = t->colour2[THEME_TITLE2], l->desk2 = t->colour2[THEME_DESK2];
    l->glow = t->colour2[THEME_GLOW], l->shadow = t->colour2[THEME_SHADOW];
    l->style = t->style;
    l->border = t->border, l->title = t->title, l->box = t->box;
    l->accent = t->colour[GLOS_ROLE_MARK];      /* (the task bar's accent: told from the bar's text, or a button that
                                                   asks for attention isn't; Synthwave's chosen colour, Terminal's
                                                   links', whose mark is too near it or the same) */
    if (!theme_apart(l->accent, l->bar_text))
        l->accent = t->colour[GLOS_ROLE_CHOSEN];
    if (!theme_apart(l->accent, l->bar_text))
        l->accent = t->colour[GLOS_ROLE_LINK];
    l->bar_dim = t->flags & GLOS_THEME_CONTRAST ? t->colour[GLOS_ROLE_TITLE_OFF_TEXT] : theme_half(l->bar_text, l->bar);
}
