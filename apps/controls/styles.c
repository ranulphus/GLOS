/* Controls' Styles page (docs/v1/toolkit-parity-plan.md 6, steps S1-S3): styles, a partial theme for a widget.
 * Fonts by a step from the theme's text size, colours by the theme's roles (they follow it) or of a widget's own (a
 * contrast theme gives them way), a panel whose face, text and font reach what is in it, and a style two buttons
 * share, changed by a press. Then (S2) borders in place of a class's own frame, padding inside them, margins outside
 * (a box's), and a transparent button on a panel; and (S3) a background picture in each of its five layouts, a
 * transparent button over each. The page's code between its marks is what the page shows (tools/mksnips.py). */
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
    page_told(w, what, what == GUI_ON_CHANGE ? (gui_checked(w) ? "on" : "off") : NULL);
}

static struct gui_widget *sized(struct gui_widget *w, int face, int step)     /* w in a style of its own */
{
    gui_style_font(gui_own_style(w), face, GUI_SIZE_STEP(step));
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
}
/* CONTROLS: end */
