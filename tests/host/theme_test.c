/* Host test for the built-in themes (kernel/wm/theme.c; API 2.0 step 5): every role has a colour, every colour
 * is in the 8-bit desktop's palette, and text can be read on its ground. */
#include <stdio.h>
#include <string.h>
#include "glos/api.h"
#include "theme.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static double part(unsigned v)                  /* an sRGB part's light, 0 to 1: the palette's six levels */
{
    static const double level[6] = { 0.0, 0.03310, 0.13287, 0.31855, 0.60383, 1.0 };
    return level[v / 0x33 > 5 ? 5 : v / 0x33];
}

static double light(u32 rgb) { return 0.2126 * part(rgb >> 16 & 255) + 0.7152 * part(rgb >> 8 & 255) + 0.0722 * part(rgb & 255); }

static double contrast(u32 a, u32 b)            /* WCAG's ratio: 1 to 21 */
{
    double la = light(a), lb = light(b);
    return la > lb ? (la + 0.05) / (lb + 0.05) : (lb + 0.05) / (la + 0.05);
}

/* Text and the ground it is written on. */
static const struct { int text, ground; const char *what; } pairs[] = {
    { GLOS_ROLE_FACE_TEXT, GLOS_ROLE_FACE, "face" }, { GLOS_ROLE_FIELD_TEXT, GLOS_ROLE_FIELD, "field" },
    { GLOS_ROLE_MARK_TEXT, GLOS_ROLE_MARK, "mark" }, { GLOS_ROLE_CHOSEN_TEXT, GLOS_ROLE_CHOSEN, "chosen" },
    { GLOS_ROLE_TITLE_TEXT, GLOS_ROLE_TITLE, "title" }, { GLOS_ROLE_TITLE_OFF_TEXT, GLOS_ROLE_TITLE_OFF, "title-off" },
    { GLOS_ROLE_BAR_TEXT, GLOS_ROLE_BAR, "bar" }, { GLOS_ROLE_BAR_ON_TEXT, GLOS_ROLE_BAR_ON, "bar-on" },
    { GLOS_ROLE_LINK, GLOS_ROLE_FIELD, "link" }, { GLOS_ROLE_CODE_KEYWORD, GLOS_ROLE_FIELD, "keyword" },
    { GLOS_ROLE_CODE_STRING, GLOS_ROLE_FIELD, "string" }, { GLOS_ROLE_CODE_COMMENT, GLOS_ROLE_FIELD, "comment" },
    { GLOS_ROLE_CODE_NUMBER, GLOS_ROLE_FIELD, "number" }, { GLOS_ROLE_CODE_TYPE, GLOS_ROLE_FIELD, "type" },
    { GLOS_ROLE_CODE_DIRECTIVE, GLOS_ROLE_FIELD, "directive" }, { GLOS_ROLE_ERROR, GLOS_ROLE_FIELD, "error" },
    { GLOS_ROLE_GOOD, GLOS_ROLE_FIELD, "good" }, { GLOS_ROLE_LINE, GLOS_ROLE_FACE, "line" },
};

int main(void)
{
    u32 t, r, i, seen;

    /* (2026-12-12, the owner's overhaul) four: Classic (a fresh GLOS's), Terminal, Synthwave, Ninety-Eight; Slate,
       Dark and High contrast gone */
    CHECK(THEME_ROLES == GLOS_ROLES && themes_n == 4);
    CHECK(theme_find("classic") == &themes[0] && theme_find("terminal") == &themes[1] && theme_find("synthwave") == &themes[2]
          && theme_find("ninety-eight") == &themes[3] && theme_find(THEME_DEFAULT) == &themes[0]);
    CHECK(theme_find("slate") == 0 && theme_find("dark") == 0 && theme_find("contrast") == 0);
    CHECK(theme_find("classi") == 0 && theme_find("classics") == 0 && theme_find("") == 0);
    /* (the owner, 2026-12-12) Terminal is the dark theme, Synthwave the high-contrast one (dark too) */
    CHECK(!(themes[0].flags & GLOS_THEME_DARK) && themes[1].flags == GLOS_THEME_DARK
          && themes[2].flags == (GLOS_THEME_DARK | GLOS_THEME_CONTRAST) && !(themes[3].flags & GLOS_THEME_DARK));
    for (t = 0; t < themes_n; t++) {
        const struct theme *th = &themes[t];
        double least = th->flags & GLOS_THEME_CONTRAST ? 7.0 : 3.0;    /* (3: WCAG's least for large text and a
                                                   control's parts; 7, AAA: the high-contrast theme's, Synthwave's) */
        CHECK(strlen(th->name) < 16);
        for (r = 0, seen = 0; r < GLOS_ROLES; r++) {            /* in the palette's cube: each part a multiple of 33h */
            u32 c = th->colour[r];
            if (c >> 24 || (c >> 16 & 255) % 0x33 || (c >> 8 & 255) % 0x33 || (c & 255) % 0x33) {
                printf("FAIL theme %s role %u colour %06x is not in the palette\n", th->name, r, c);
                fails++;
            }
            seen |= c != 0;
        }
        CHECK(seen);
        for (i = 0; i < sizeof pairs / sizeof pairs[0]; i++) {
            double k = contrast(th->colour[pairs[i].text], th->colour[pairs[i].ground]);
            if (k < least) {
                printf("FAIL theme %s: %s contrast %.2f under %.1f\n", th->name, pairs[i].what, k, least);
                fails++;
            }
        }
        /* What can't be used is still told from its ground, and from what can. */
        CHECK(contrast(th->colour[GLOS_ROLE_DIM], th->colour[GLOS_ROLE_FACE]) >= 1.5);
        CHECK(th->colour[GLOS_ROLE_DIM] != th->colour[GLOS_ROLE_FACE_TEXT]);
        /* The window with the focus is told from the others: its title bar's colour, or its ribs (classic's) */
        CHECK(th->colour[GLOS_ROLE_TITLE] != th->colour[GLOS_ROLE_TITLE_OFF] || th->style.fill == THEME_FILL_STRIPES);
        /* (2026-12-12) the style's numbers in range; its second colours in the palette's cube too (or none) */
        CHECK(th->style.frame <= THEME_FRAME_RIDGE && th->style.fill <= THEME_FILL_SCANLINES && th->style.centre <= 1
              && th->style.bevel <= THEME_BEVEL_DEEP && th->style.corner <= 8 && th->style.shadow <= 8
              && th->style.face <= THEME_FACE_MONO);
        for (r = 0; r < THEME_ROLES2; r++) {
            u32 c = th->colour2[r];
            if (c != 0xFF000000u && (c >> 24 || (c >> 16 & 255) % 0x33 || (c >> 8 & 255) % 0x33 || (c & 255) % 0x33)) {
                printf("FAIL theme %s second colour %u %06x is not in the palette\n", th->name, r, c);
                fails++;
            }
        }
        CHECK(th->colour[GLOS_ROLE_BAR_ON] != th->colour[GLOS_ROLE_BAR]);
        CHECK(th->border >= 1 && th->title >= 12 && th->box < th->title && th->bar >= 12 && th->scroll >= 8 && th->icon >= 8);
        CHECK(th->text >= 0 && th->text <= 2);
    }
    /* Each one's style, as the owner chose it (2026-12-12): Classic ridged, ribbed, centred, soft, rounded and shadowed;
       Terminal flat, scan lines, mono; Synthwave a glow, a gradient, soft, rounded, shadowed; Ninety-Eight bevelled,
       a gradient on the left, deep square bevels, no effects. */
    CHECK(themes[0].style.frame == THEME_FRAME_RIDGE && themes[0].style.fill == THEME_FILL_STRIPES && themes[0].style.centre
          && themes[0].style.bevel == THEME_BEVEL_SOFT && themes[0].style.corner && themes[0].style.shadow
          && themes[0].border == 1 && themes[0].title == 18);  /* (GLOS's frame sizes: the apps fit 640x480 in them) */
    CHECK(themes[1].style.frame == THEME_FRAME_FLAT && themes[1].style.fill == THEME_FILL_SCANLINES
          && themes[1].style.face == THEME_FACE_MONO && !themes[1].style.corner && !themes[1].style.shadow);
    CHECK(themes[2].colour2[THEME_GLOW] != 0xFF000000u && themes[2].style.fill == THEME_FILL_GRADIENT
          && themes[2].style.corner && themes[2].style.shadow && themes[2].border >= 2);
    CHECK(themes[3].style.frame == THEME_FRAME_BEVEL && themes[3].style.fill == THEME_FILL_GRADIENT && !themes[3].style.centre
          && themes[3].style.bevel == THEME_BEVEL_DEEP && !themes[3].style.corner && !themes[3].style.shadow
          && themes[3].border >= 3 && themes[3].colour[GLOS_ROLE_DESK] == 0x006666);

    printf("theme_test: %d failures\n", fails);
    return fails != 0;
}
