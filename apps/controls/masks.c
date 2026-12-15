/* Controls' Templates and checks page (docs/v1/toolkit-parity-plan.md 3, steps V2 and V3): fields given a template
 * (WinForms' MaskedTextBox's masks: include/glos/config.h's characters), so that they take only what fits as it is
 * typed or pasted, the region's separators shown; a field of digits alone, at most six. The value under each, the
 * literals left out, as gui_field_raw gives it. The page's code between its marks is what the page shows
 * (tools/mksnips.py). */
#include <stdio.h>

#include "controls.h"

/* CONTROLS: masks */
static struct gui_widget *value;                /* the last field's value, as gui_field_raw gives it */

static void masks_on(struct gui_widget *w, int what)       /* a field's text changed */
{
    char raw[64], t[96];
    if (what != GUI_ON_CHANGE)
        return;
    gui_field_raw(w, raw, sizeof raw);          /* (the value: the places' characters, no literals) */
    snprintf(t, sizeof t, GUI_T("Its value: \"%s\""), raw);
    gui_set_text(value, t);
    page_told(w, what, gui_get_text(w));        /* (what is shown: literals and '_' for each empty place) */
}

static struct gui_widget *templated(struct gui_widget *form, const char *label, const char *mask, int chars)
{
    struct gui_widget *w = gui_field(gui_row(form, label, NULL), chars);
    gui_field_template(w, mask);
    gui_on(w, masks_on, 0);
    return w;
}

void page_masks(void)
{
    struct gui_widget *live = page_new("masks", GUI_N("Templates and checks"), "keyboard", 1);
    struct gui_widget *form, *w;

    form = gui_form(live);                      /* 0 a digit, 9 a digit or none, H hexadecimal, > upper case ... */
    page_add(templated(form, GUI_T("&Date:"), "0000/00/00", 12), GUI_N("Date template"));   /* (/: the region's) */
    page_add(templated(form, GUI_T("&MAC address:"), ">HH:HH:HH:HH:HH:HH", 19), GUI_N("MAC template"));
    page_add(templated(form, GUI_T("&Phone:"), "(999) 000-0000", 16), GUI_N("Phone template"));
    page_add(templated(form, GUI_T("Product &key:"), ">AAAAA-AAAAA-AAAAA", 19), GUI_N("Key template"));
    w = page_add(gui_field(gui_row(form, GUI_T("&Number:"), NULL), 8), GUI_N("Digits field"));
    gui_field_allow(w, "0123456789");           /* (no template: only these, at most six) */
    gui_field_limit(w, 6);
    gui_on(w, masks_on, 0);
    value = page_add(gui_label(live, GUI_T("Its value: \"\"")), GUI_N("Value"));
}
/* CONTROLS: end */
