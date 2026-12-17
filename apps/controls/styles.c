/* Controls' Styles page (docs/v1/toolkit-parity-plan.md 6, steps S1-S4; 1, step R1): styles, a partial theme for a widget.
 * Fonts by a step from the theme's text size, colours by the theme's roles (they follow it) or of a widget's own (a
 * contrast theme gives them way), a panel whose face, text and font reach what is in it, and a style two buttons
 * share, changed by a press. Then (S2) borders in place of a class's own frame, padding inside them, margins outside
 * (a box's), and a transparent button on a panel; (S3) a background picture in each of its five layouts, a
 * transparent button over each; and (S4) buttons' looks (flat, pop-up, a toggle), pictures beside and above their
 * text and alone (one disabled), shapes (rounded, round: a press outside the circle isn't its), and a panel whose
 * bevel its buttons and spin box inherit; (R1) scaled fonts, GLOS's TrueType faces at a size in pixels: labels in
 * serif, mono italic and sans bold by their styles, one keeping a font of its own (gui_font_scaled), and a panel whose
 * serif font its button and check box inherit. The page's code between its marks is what the page shows
 * (tools/mksnips.py). */
#include <stdio.h>

#include "controls.h"

/* CONTROLS: styles */
static struct gui_style *accent;                /* shared by two buttons: a change to it changes both */
static int accent_at;
static struct gui_style *glass;                 /* the transparent button's */

static void styles_on(struct gui_widget *w, int what)
{
    static const int ground[] = { GLOS_ROLE_MARK, GLOS_ROLE_CHOSEN, GLOS_ROLE_DARK };
    static const int text[] = { GLOS_ROLE_MARK_TEXT, GLOS_ROLE_CHOSEN_TEXT, GLOS_ROLE_CHOSEN_TEXT };
    char n[16];
    if (what == GUI_ON_CLICK && w->id == 1) {   /* the shared style's next pair of roles: both buttons follow */
        accent_at = (accent_at + 1) % 3;
        gui_style_colour(accent, GLOS_ROLE_FACE, GUI_STYLE_ROLE(ground[accent_at]));
        gui_style_colour(accent, GLOS_ROLE_FACE_TEXT, GUI_STYLE_ROLE(text[accent_at]));
        snprintf(n, sizeof n, "roles %d", accent_at);
        page_told(w, what, n);
        return;
    }
    if (what == GUI_ON_CHANGE && w->id == 11)   /* the button's ground left, or filled again: drawn again at once */
        gui_style_transparent(glass, gui_checked(w));
    if (what == GUI_ON_CLICK && w->id == 20) {  /* (S4) a toggle: turned over before its click */
        page_told(w, what, gui_checked(w) ? "on" : "off");
        return;
    }
    if (what == GUI_ON_CLICK && w->id == 21) {  /* the round button: its clicks counted (a press outside it isn't) */
        static int rounds;
        snprintf(n, sizeof n, "%d", ++rounds);
        page_told(w, what, n);
        return;
    }
    page_told(w, what, what == GUI_ON_CHANGE ? (gui_checked(w) ? "on" : "off") : NULL);
}

static struct gui_widget *sized(struct gui_widget *w, int face, int step)     /* w in a style of its own */
{
    gui_style_font(gui_own_style(w), face, GUI_SIZE_STEP(step));
    return w;
}

static struct gui_widget *scaled(struct gui_widget *w, int face, int px)      /* (R1) w in a scaled font: a face,
                                                   GUI_FAMILY_ and GUI_FS_ bits, at px pixels to the em */
{
    gui_style_font(gui_own_style(w), face, px);
    return w;
}

static struct gui_widget *edged(struct gui_widget *w, int border, int across, int down)    /* a border and padding */
{
    struct gui_style *s = gui_own_style(w);
    gui_style_border(s, border);
    gui_style_padding(s, across, down, across, down);
    return w;
}

static unsigned scene[48 * 32];                 /* (S3) a picture of the page's own: kept by the styles, not copied */

/* A sky, a sun and striped ground, 48 by 32 (00RRGGBBh): what each layout does to it shows. */
static void scene_make(void)
{
    int x, y;
    for (y = 0; y < 32; y++)
        for (x = 0; x < 48; x++) {
            unsigned c;
            if ((x - 34) * (x - 34) + (y - 9) * (y - 9) <= 25)
                c = 0xFFCC00;                   /* the sun */
            else if (y < 20)                    /* the sky, lighter down to the land */
                c = (unsigned)(0x99 + y * 2) << 16 | (unsigned)(0xCC + y) << 8 | 0xFF;
            else                                /* the land, striped */
                c = (x + y) % 8 < 3 ? 0x558833 : 0x77AA44;
            scene[y * 48 + x] = c;
        }
}

/* (S4) Two pictures of the page's own for buttons (00RRGGBBh; GFX_NONE, its top bit set, clear): a play arrow, 16
   by 16, and a sun, 20 by 20. */
static unsigned play[16 * 16], sun[20 * 20];

static void icons_make(void)
{
    int x, y;
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++) {
            int d = 2 * y - 15;
            play[y * 16 + x] = x >= 4 && x <= 13 && (d < 0 ? -d : d) * 9 <= (13 - x) * 11 ? 0x2E8B57 : GFX_NONE;
        }
    for (y = 0; y < 20; y++)
        for (x = 0; x < 20; x++) {
            int r = (2 * x - 19) * (2 * x - 19) + (2 * y - 19) * (2 * y - 19);
            sun[y * 20 + x] = r <= 144 ? 0xFFCC00 : r <= 324 ? 0xE07000 : GFX_NONE;
        }
}

static struct gui_widget *looked(struct gui_widget *w, int look, int shape, int place, const unsigned *px, int side)
{                                               /* w in a style of its own: a look, a shape, a picture */
    struct gui_style *s = gui_own_style(w);
    gui_style_button(s, look, shape, place);
    if (px)
        gui_style_button_pictures(s, px, NULL, NULL, NULL, side, side);
    return w;
}

void page_styles(void)
{
    static const int layouts[] = { GUI_PIC_TILE, GUI_PIC_CENTRE, GUI_PIC_STRETCH, GUI_PIC_ZOOM, GUI_PIC_COVER };
    static const char *const names[] = { GUI_N("Picture tiled"), GUI_N("Picture centred"), GUI_N("Picture stretched"),
                                         GUI_N("Picture zoomed"), GUI_N("Picture covering") };
    static const char *const titles[] = { GUI_N("Tile"), GUI_N("Centre"), GUI_N("Stretch"), GUI_N("&Zoom"),
                                          GUI_N("Cover") };
    struct gui_widget *live = page_new("styles", GUI_N("Styles"), "file-font", 1);
    struct gui_widget *row, *panel, *w;
    struct gui_style *s, *see;
    const struct gfx_font *f;
    int i;

    row = gui_hbox(live, 10, 0);                /* fonts by a step from the theme's text size (they follow it) */
    page_add(sized(gui_label(row, GUI_T("A size down")), GUI_FONT_THEME, -1), GUI_N("Label a size down"));
    gui_label(row, GUI_T("The theme's"));
    page_add(sized(gui_label(row, GUI_T("Up one")), GUI_FONT_THEME, 1), GUI_N("Label a size up"));
    sized(gui_label(row, GUI_T("Up two")), GUI_FONT_THEME, 2);
    row = gui_hbox(live, 10, 0);                /* ... and by face */
    page_add(sized(gui_label(row, GUI_T("Bold")), GUI_FONT_BOLD, 0), GUI_N("Label in bold"));
    page_add(sized(gui_label(row, GUI_T("Mono, up one")), GUI_FONT_MONO, 1), GUI_N("Label in mono"));

    row = gui_hbox(live, 6, 0);
    accent = gui_style_new();                   /* colours by role: the theme's accent, whatever the theme */
    gui_style_colour(accent, GLOS_ROLE_FACE, GUI_STYLE_ROLE(GLOS_ROLE_MARK));
    gui_style_colour(accent, GLOS_ROLE_FACE_TEXT, GUI_STYLE_ROLE(GLOS_ROLE_MARK_TEXT));
    gui_set_style(page_add(gui_button(row, GUI_T("&Next Roles"), styles_on, 1), GUI_N("Button by roles")), accent);
    gui_set_style(gui_button(row, GUI_T("Sharing"), styles_on, 2), accent);    /* (the same style: counted) */
    w = page_add(gui_button(row, GUI_T("Own &Colours"), styles_on, 3), GUI_N("Button with its own colours"));
    s = gui_own_style(w);                       /* colours of its own: a contrast theme (Synthwave) gives them way */
    gui_style_colour(s, GLOS_ROLE_FACE, 0x993333);
    gui_style_colour(s, GLOS_ROLE_FACE_TEXT, 0xFFFFFF);

    w = page_add(gui_field(live, 30), GUI_N("Field with its own colours"));
    gui_set_text(w, GUI_T("Typed on yellow paper"));
    s = gui_own_style(w);
    gui_style_colour(s, GLOS_ROLE_FIELD, 0xFFFFCC);
    gui_style_colour(s, GLOS_ROLE_FIELD_TEXT, 0x003366);

    panel = page_add(gui_vbox(live, 4, 6), GUI_N("Panel"));   /* its face, text and font reach what is in it */
    s = gui_own_style(panel);
    gui_style_colour(s, GLOS_ROLE_FACE, GUI_STYLE_ROLE(GLOS_ROLE_DARK));
    gui_style_colour(s, GLOS_ROLE_FACE_TEXT, GUI_STYLE_ROLE(GLOS_ROLE_CHOSEN_TEXT));
    gui_style_font(s, GUI_FONT_BOLD, GUI_SIZE_STEP(0));
    gui_label(panel, GUI_T("A panel's face, text and font, inherited:"));
    row = gui_hbox(panel, 6, 0);
    gui_on(gui_check(row, GUI_T("&Inside it"), 1), styles_on, 4);
    gui_button(row, GUI_T("&A Button"), styles_on, 5);

    row = gui_hbox(live, 6, 0);                 /* borders: at the widget's edge, padding inside them */
    page_add(edged(gui_label(row, GUI_T("Line")), GUI_BORDER_LINE, 8, 3), GUI_N("Label with a line"));
    edged(gui_label(row, GUI_T("Sunken")), GUI_BORDER_SUNKEN, 8, 3);
    edged(gui_label(row, GUI_T("Raised")), GUI_BORDER_RAISED, 8, 3);
    w = edged(gui_label(row, GUI_T("Boxed, its frame gone")), GUI_BORDER_NONE, 4, 0);
    gui_label_box(w, 1);
    row = gui_hbox(live, 6, 0);                 /* ... in place of a field's own frame */
    w = page_add(edged(gui_field(row, 10), GUI_BORDER_NONE, 0, 0), GUI_N("Field as a grid's editor"));
    gui_set_text(w, GUI_T("No border"));
    gui_set_text(edged(gui_field(row, 8), GUI_BORDER_SUNKEN, 0, 0), GUI_T("Sunken"));
    w = page_add(edged(gui_field(row, 8), GUI_BORDER_THEME, 4, 4), GUI_N("Field padded"));
    gui_set_text(w, GUI_T("Padded"));

    row = gui_hbox(live, 6, 0);                 /* a group's frame: raised, or the theme's with padding */
    w = gui_group(row, GUI_T("Raised group"));  /* (its box: the group is its parent) */
    edged(w->parent, GUI_BORDER_RAISED, 4, 2);
    gui_label(w, GUI_T("Its frame given way"));
    w = gui_group(row, GUI_T("Padded group"));
    edged(w->parent, GUI_BORDER_THEME, 12, 4);
    gui_label(w, GUI_T("Further in"));

    panel = page_add(gui_hbox(live, 6, 0), GUI_N("Panel in a line"));  /* padding round what is in it, margins */
    edged(panel, GUI_BORDER_LINE, 8, 6);
    gui_style_colour(gui_own_style(panel), GLOS_ROLE_LINE, GUI_STYLE_ROLE(GLOS_ROLE_MARK));   /* (the accent's) */
    gui_button(panel, GUI_T("Plain"), styles_on, 6);
    w = page_add(gui_button(panel, GUI_T("&Margins"), styles_on, 7), GUI_N("Button with margins"));
    gui_style_margin(gui_own_style(w), 20, 0, 20, 0);
    w = page_add(gui_button(panel, GUI_T("&Padded"), styles_on, 8), GUI_N("Button padded"));
    gui_style_padding(gui_own_style(w), 16, 4, 16, 4);

    panel = gui_hbox(live, 6, 6);               /* transparent: its ground left, the panel's beneath */
    s = gui_own_style(panel);
    gui_style_colour(s, GLOS_ROLE_FACE, GUI_STYLE_ROLE(GLOS_ROLE_DARK));
    gui_style_colour(s, GLOS_ROLE_FACE_TEXT, GUI_STYLE_ROLE(GLOS_ROLE_CHOSEN_TEXT));
    w = gui_button(panel, GUI_T("Opa&que"), styles_on, 9);
    s = gui_own_style(w);                       /* the accent's face ... */
    gui_style_colour(s, GLOS_ROLE_FACE, GUI_STYLE_ROLE(GLOS_ROLE_MARK));
    w = page_add(gui_button(panel, GUI_T("&Glass"), styles_on, 10), GUI_N("Transparent button"));
    glass = gui_own_style(w);                   /* ... and the same left: the panel's shows */
    gui_style_colour(glass, GLOS_ROLE_FACE, GUI_STYLE_ROLE(GLOS_ROLE_MARK));
    gui_style_transparent(glass, 1);
    gui_on(gui_check(live, GUI_T("&Transparent"), 1), styles_on, 11);

    scene_make();                               /* background pictures: one picture, a panel in each layout, */
    see = gui_style_new();                      /* and a transparent button over each (one style, shared) */
    gui_style_transparent(see, 1);
    for (i = 0; i < 5; i++) {
        if (i % 3 == 0)
            row = gui_hbox(live, 6, 0);
        panel = page_add(gui_vbox(row, 0, 6), names[i]);
        gui_size(panel, 120, 56);               /* (wider than the picture's shape: zoomed has bars, covering is cut) */
        gui_style_picture(gui_own_style(panel), scene, 48, 32, layouts[i]);
        gui_set_style(gui_button(panel, GUI_T(titles[i]), styles_on, 12 + i), see);
    }
    gui_style_unref(see);                       /* (the buttons' now) */

    icons_make();                               /* buttons' looks: flat, pop-up (the theme's under the pointer), */
    row = gui_hbox(live, 6, 0);                 /* a toggle held in while checked, rounded corners */
    page_add(looked(gui_button(row, GUI_T("Flat"), styles_on, 17), GUI_BTN_FLAT, GUI_SHAPE_RECT, 0, NULL, 0),
             GUI_N("Button flat"));
    page_add(looked(gui_button(row, GUI_T("Pop-&up"), styles_on, 18), GUI_BTN_POPUP, GUI_SHAPE_RECT, 0, NULL, 0),
             GUI_N("Button pop-up"));
    page_add(looked(gui_button(row, GUI_T("Togg&le"), styles_on, 20), GUI_BTN_TOGGLE, GUI_SHAPE_RECT, 0, NULL, 0),
             GUI_N("Toggle button"));
    page_add(looked(gui_button(row, GUI_T("Rounded"), styles_on, 19), GUI_BTN_THEME, GUI_SHAPE_ROUNDED, 0, NULL, 0),
             GUI_N("Rounded button"));
    row = gui_hbox(live, 6, 0);                 /* pictures: beside the text, above it, alone; off (made from it) */
    page_add(looked(gui_button(row, GUI_T("&Start"), styles_on, 22), GUI_BTN_THEME, GUI_SHAPE_RECT, GUI_PLACE_BESIDE,
                    play, 16), GUI_N("Button with a picture"));
    page_add(looked(gui_button(row, GUI_T("Sunny"), styles_on, 23), GUI_BTN_THEME, GUI_SHAPE_RECT, GUI_PLACE_ABOVE,
                    sun, 20), GUI_N("Picture above its text"));
    page_add(looked(gui_button(row, GUI_T("Sun"), styles_on, 24), GUI_BTN_PICTURE, GUI_SHAPE_RECT, GUI_PLACE_ALONE,
                    sun, 20), GUI_N("Picture button"));
    w = looked(gui_button(row, GUI_T("Off"), styles_on, 25), GUI_BTN_THEME, GUI_SHAPE_RECT, GUI_PLACE_BESIDE, play, 16);
    gui_enable(w, 0);
    row = gui_hbox(live, 6, 0);                 /* round, in a row of its own (a box stretches what is in it across:
                                                   here it keeps the height it asks, a circle) */
    w = looked(gui_button(row, GUI_T("&Round"), styles_on, 21), GUI_BTN_THEME, GUI_SHAPE_ROUND, GUI_PLACE_ALONE, play,
               16);                             /* (a press in its corners is the row's, not its) */
    page_add(w, GUI_N("Round button"));
    panel = page_add(gui_hbox(live, 6, 4), GUI_N("Panel with a deep bevel"));  /* a bevel, inherited */
    gui_style_bevel(gui_own_style(panel), GLOS_BEVEL_DEEP);
    gui_button(panel, GUI_T("&Deep"), styles_on, 26);
    gui_spin(panel, 0, 9, 4);

    row = gui_hbox(live, 10, 0);                /* scaled fonts: the TrueType faces at any size in pixels (a style's) */
    page_add(scaled(gui_label(row, GUI_T("Serif, 20 pixels")), GUI_FAMILY_SERIF, 20), GUI_N("Label in serif"));
    scaled(gui_label(row, GUI_T("Mono italic, 13")), GUI_FAMILY_MONO | GUI_FS_ITALIC, 13);
    page_add(scaled(gui_label(live, GUI_T("Sans bold, 32 pixels")), GUI_FAMILY_SANS | GUI_FS_BOLD, 32),
             GUI_N("Label in sans bold"));
    f = gui_font_scaled(GUI_FAMILY_SERIF, GUI_FS_ITALIC, 16);  /* a font of its own, kept by the label (NULL without
                                                                  the faces: a bitmap one) */
    w = gui_label(live, GUI_T("Its own font: serif italic, 16 pixels"));
    gui_label_style(w, f ? f : gui_font_get(GUI_FONT_SANS, 1), GFX_NONE, -1);
    page_add(w, GUI_N("Label with a font of its own"));
    panel = page_add(gui_hbox(live, 6, 4), GUI_N("Panel in serif"));  /* a scaled font, inherited */
    scaled(panel, GUI_FAMILY_SERIF, 16);
    gui_button(panel, GUI_T("Serif Button"), styles_on, 27);
    gui_on(gui_check(panel, GUI_T("Serif check box"), 0), styles_on, 28);
}
/* CONTROLS: end */
