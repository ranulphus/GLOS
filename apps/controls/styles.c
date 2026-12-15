/* Controls' Styles page (docs/v1/toolkit-parity-plan.md 6, step S1): styles, a partial theme for a widget. Fonts by a
 * step from the theme's text size, colours by the theme's roles (they follow it) or of a widget's own (a contrast
 * theme gives them way), a panel whose face, text and font reach what is in it, and a style two buttons share, changed
 * by a press. The page's code between its marks is what the page shows (tools/mksnips.py). */
#include <stdio.h>

#include "controls.h"

/* CONTROLS: styles */
static struct gui_style *accent;                /* shared by two buttons: a change to it changes both */
static int accent_at;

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
    page_told(w, what, what == GUI_ON_CHANGE ? (gui_checked(w) ? "on" : "off") : NULL);
}

static struct gui_widget *sized(struct gui_widget *w, int face, int step)     /* w in a style of its own */
{
    gui_style_font(gui_own_style(w), face, GUI_SIZE_STEP(step));
    return w;
}

void page_styles(void)
{
    struct gui_widget *live = page_new("styles", GUI_N("Styles"), "file-font", 1);
    struct gui_widget *row, *panel, *w;
    struct gui_style *s;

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
}
/* CONTROLS: end */
