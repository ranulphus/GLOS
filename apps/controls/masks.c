/* Controls' Templates and checks page (docs/v1/toolkit-parity-plan.md 3, steps V2 and V3): fields given a template
 * (WinForms' MaskedTextBox's masks: include/glos/config.h's characters), so that they take only what fits as it is
 * typed or pasted, the region's separators shown; a field of digits alone, at most six. The value under each, the
 * literals left out, as gui_field_raw gives it. Then checks (WinForms' Validating and ErrorProvider): the toolkit's
 * (a host's name, a port, an address, a DOS name, a GLOS.CFG setting as SET checks it) and the app's own (an even
 * number), run as each is left and by OK and Save before they are acted on; a mark of the app's own (a server's
 * refusal); Cancel, which checks nothing. The page's code between its marks is what the page shows
 * (tools/mksnips.py). */
#include <stdio.h>
#include <stdlib.h>

#include <glos/config.h>

#include "controls.h"

/* CONTROLS: masks */
static struct gui_widget *value;                /* the last field's value, as gui_field_raw gives it */
static struct gui_widget *host, *marks;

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

static int even(struct gui_widget *w, const char *text, char *why, int room, void *ctx)   /* the app's own check */
{
    (void)w, (void)ctx;
    if (atoi(text) % 2 == 0)
        return 0;
    snprintf(why, (size_t)room, "%s", GUI_T("An even number, please"));
    return -1;
}

static void checks_on(struct gui_widget *w, int what)     /* OK and Save: told only when every check is right */
{
    char n[32];
    if (what != GUI_ON_CLICK)
        return;
    if (w->id == 3)                             /* the app's own mark: a server's refusal, say */
        gui_error(host, GUI_T("The server doesn't know this host"));
    snprintf(n, sizeof n, GUI_T("%d marks"), gui_errors(w->win));
    gui_set_text(marks, n);
    page_told(w, what, n);
}

static void checks(struct gui_widget *live)
{
    struct gui_widget *form = gui_form(gui_group(live, GUI_T("Checks"))), *row, *w;

    host = page_add(gui_field(gui_row(form, GUI_T("Hos&t name:"), NULL), 20), GUI_N("Host field"));
    gui_set_check(host, gui_check_host, NULL);  /* (NULL: wanted; GUI_CHECK_OPTIONAL: may be empty) */
    gui_on(host, masks_on, 0);
    w = page_add(gui_field(gui_row(form, GUI_T("Po&rt:"), NULL), 6), GUI_N("Port field"));
    gui_set_check(w, gui_check_port, NULL);
    gui_field_allow(w, "0123456789");
    gui_on(w, masks_on, 0);
    w = page_add(gui_field(gui_row(form, GUI_T("&Address:"), NULL), 16), GUI_N("Address field"));
    gui_set_check(w, gui_check_ipv4, GUI_CHECK_OPTIONAL);
    gui_on(w, masks_on, 0);
    w = page_add(gui_field(gui_row(form, GUI_T("DOS f&ile name:"), NULL), 13), GUI_N("File name field"));
    gui_set_check(w, gui_check_dosname, GUI_CHECK_OPTIONAL);
    gui_on(w, masks_on, 0);
    w = page_add(gui_field(gui_row(form, GUI_T("P&C's name:"), NULL), 16), GUI_N("Setting field"));
    gui_set_check(w, gui_check_setting, (void *)cfg_find("net", "hostname"));   /* (as SET checks it) */
    gui_on(w, masks_on, 0);
    w = page_add(gui_spin(gui_row(form, GUI_T("&Even number:"), NULL), 0, 20, 2), GUI_N("Even spin"));
    gui_set_check(w, even, NULL);               /* (a spin box's check is given its number) */

    row = gui_hbox(live, 6, 0);
    w = page_add(gui_button(row, GUI_T("OK"), checks_on, 1), GUI_N("OK button"));
    w->flags |= GUI_DEFAULT;                    /* (Enter: the checks first) */
    w = page_add(gui_button(row, GUI_T("&Save"), checks_on, 2), GUI_N("Save button"));
    w->flags |= GUI_CHECKS;                     /* (the checks first too) */
    gui_button(row, GUI_T("Ser&ver Says No"), checks_on, 3);
    w = gui_button(row, GUI_T("Cancel"), checks_on, 4);
    w->flags |= GUI_CANCEL;                     /* (Esc: never checks) */
    marks = gui_label(live, GUI_T("0 marks"));  /* (how many show, gui_errors) */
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
    checks(live);
}
/* CONTROLS: end */
