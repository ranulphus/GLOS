/* Controls (CONTROLS.EXE): every widget of GLOS's toolkit on show, the SDK's living reference and a golden test of
 * the whole toolkit (docs/v1/toolkit-parity-plan.md 7; docs/v1/apps/controls.md).
 *
 * The pages, a family of widgets each, are a list down the window's left (as the Control Panel's). Each page has
 * its widgets live; under them a property grid of the one chosen in "Properties of" (its properties as resource
 * files have them, gui_props_fill; each change made at once, gui_props_apply), beside the code that made the page:
 * its own source, cut out of this folder's sources at build time by tools/mksnips.py between its marks, so the
 * reference can't drift from what runs; "Copy code" puts it on the clipboard. Find a widget (Ctrl+F) by its name:
 * gui_reveal chooses its page, unfolds the split over it, scrolls to it and gives it the keyboard.
 *
 *   CONTROLS [PAGE] [-today YYYYMMDD]   at that page (buttons, text, numbers, lists, tabs, rich, code, terminal,
 *                                       canvas, meters, calendar, props, wizard, dialogs, menus, styles, masks,
 *                                       grid, binding, mdi, owner); the calendar's today fixed (the scripts')
 *
 * What the widgets told it goes to stdout as "CONTROLS ..." lines (the scripts'). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "controls.h"

struct controls_snip {
    const char *name, *text;
    int lines;
};
#include "snips.h"                      /* (build/controls/snips.h: tools/mksnips.py's, from this folder's sources) */

#define WIN_W    620
#define WIN_H    430                    /* (as large as 640x480 allows, with the task bar) */
#define BOTTOM_H 146                    /* the grid's and the code's height, kept as the window grows */
#define GRID_W   196
#define PAGES    24
#define WIDGETS  48                     /* (a page's widgets in its list: the Styles page has 36, and the dialog
                                           its resource makes 7 while it is open) */

struct page {
    const char *key, *title;
    const char *code;                   /* its snippet (NULL: none) */
    int lines;
    struct gui_widget *page, *split, *chooser, *grid, *code_view;
    struct gui_widget *w[WIDGETS];
    char wtitle[WIDGETS][32];
    int n, chosen;
};

struct gui_window *controls_win;
int controls_today;
void (*controls_command)(int id);
static struct page pages[PAGES];
static int npages;
static struct gui_widget *tabs, *find, *status;

enum { CMD_COPY = 1, CMD_FIND, CMD_EXIT, CMD_ABOUT };

void controls_say(const char *fmt, ...)
{
    va_list a;
    printf("CONTROLS ");
    va_start(a, fmt);
    vprintf(fmt, a);
    va_end(a);
    printf("\n");
    fflush(stdout);
}

void controls_status(const char *fmt, ...)
{
    char t[160];
    va_list a;
    va_start(a, fmt);
    vsnprintf(t, sizeof t, fmt, a);
    va_end(a);
    if (status)
        gui_set_text(status, t);
}

static const struct controls_snip *snip(const char *key)
{
    const struct controls_snip *s;
    for (s = controls_snips; s->name; s++)
        if (!strcmp(s->name, key))
            return s;
    return NULL;
}

/* ---- each page's widgets in its grid */

static struct page *page_of(struct gui_widget *w)      /* the page w is on, or NULL */
{
    int i, k;
    for (i = 0; i < npages; i++)
        for (k = 0; k < pages[i].n; k++)
            if (pages[i].w[k] == w)
                return &pages[i];
    return NULL;
}

static void choose(struct page *p, int k)               /* widget k's properties in the page's grid */
{
    if (k < 0 || k >= p->n)
        return;
    p->chosen = k;
    gui_set_value(p->chooser, k);
    gui_prop_clear(p->grid);
    gui_props_fill(p->grid, p->w[k]);
}

static void chooser_on(struct gui_widget *w, int what)
{
    struct page *p = &pages[w->id];
    if (what != GUI_ON_SELECT)
        return;
    choose(p, gui_value(w));
    controls_say("chose %s %s", p->key, gui_name(p->w[p->chosen]));
}

static void grid_on(struct gui_widget *w, int what)    /* a property changed in the grid: the widget at once */
{
    struct page *p = &pages[w->id];
    struct gui_widget *x = p->w[p->chosen];
    const struct gui_wprop *pr = gui_wprop_at(gui_wclass_of(x), gui_prop_changed(w));
    char v[128];
    if (what != GUI_ON_CHANGE || !pr)
        return;
    if (gui_props_apply(w, x) != 0) {           /* (refused: the grid gives the value back, marked, the reason on the
                                                   status bar while it has the keyboard) */
        controls_say("refused %s %s: %s", gui_name(x), pr->name, gui_wprop_error());
        return;
    }
    if (gui_wprop_get(x, pr->name, v, sizeof v) < 0)
        v[0] = 0;
    controls_status(GUI_T("%s's %s is now %s."), gui_name(x), pr->name, v);
    controls_say("set %s %s=%s", gui_name(x), pr->name, v);
}

static void copy_code(struct page *p)
{
    size_t n = p->code ? strlen(p->code) : 0, got = 0;
    char *back;
    int same;
    if (!p->code) {
        controls_status(GUI_T("This page has no code to copy."));
        return;
    }
    if (gui_clip_set(p->code, n) != 0) {
        controls_status(GUI_T("The clipboard didn't take the code."));
        return;
    }
    back = gui_clip_get(&got);                  /* (read back: the scripts' check that it is the page's code) */
    same = back && got == n && !memcmp(back, p->code, n);
    free(back);
    controls_status(GUI_T("Copied the %s page's code: %d lines."), GUI_T(p->title), p->lines);
    controls_say("copied %s%s", p->key, same ? "" : " (the clipboard has something else)");
}

static void copy_on(struct gui_widget *w, int what)
{
    if (what == GUI_ON_CLICK)
        copy_code(&pages[w->id]);
}

static void split_on(struct gui_widget *w, int what)    /* (the page's split folded or moved) */
{
    if (what == GUI_ON_CHANGE)
        controls_say("layout %s folded=%d", pages[w->id].key, gui_split_folded(w));
}

struct gui_widget *page_new(const char *key, const char *title, const char *icon, int scrolls)
{
    struct page *p = &pages[npages];
    struct gui_widget *bottom, *left, *right, *row, *live;
    const struct controls_snip *s = snip(key);
    int i;
    if (npages == PAGES)                        /* (PAGES: room for the steps' pages to come) */
        abort();
    i = npages++;
    p->key = key, p->title = title;
    p->page = gui_tab(tabs, GUI_T(title));
    gui_tabs_icon(tabs, i, gui_icon(icon, 0));
    p->split = gui_split(p->page, 1, -BOTTOM_H);       /* the widgets over the grid and the code */
    gui_split_min(p->split, 60, 60);
    gui_grow(p->split, 1);
    gui_on(p->split, split_on, i);
    live = scrolls ? gui_scroll(p->split) : gui_vbox(p->split, 6, 2);
    bottom = gui_split(p->split, 0, GRID_W);
    left = gui_vbox(bottom, 4, 0);
    row = gui_hbox(left, 6, 0);
    gui_label(row, GUI_T("Pr&operties of:"));
    p->chooser = gui_choice(row, 14);
    gui_grow(p->chooser, 1);
    gui_on(p->chooser, chooser_on, i);
    p->grid = gui_propgrid(left);
    gui_grow(p->grid, 1);
    gui_on(p->grid, grid_on, i);
    right = gui_vbox(bottom, 4, 0);
    p->code_view = gui_code(right);
    gui_grow(p->code_view, 1);
    gui_code_style(p->code_view, GUI_CODE_READONLY);
    gui_code_lexer(p->code_view, gui_code_lex_c, NULL);
    gui_code_zoom(p->code_view, 0);
    p->code = s ? s->text : NULL;
    p->lines = s ? s->lines : 0;
    {
        const char *t = p->code ? p->code : GUI_T("/* (no code: this page's sources have no marks of its name) */\n");
        size_t n = strlen(t);
        char *c = malloc(n + 1);
        if (c) {
            memcpy(c, t, n + 1);
            gui_code_set(p->code_view, c, n);
        }
    }
    row = gui_hbox(right, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("Cop&y Code"), copy_on, i);
    return live;
}

static struct page *page_keyed(const char *key)
{
    int i;
    for (i = 0; i < npages; i++)
        if (!strcmp(pages[i].key, key))
            return &pages[i];
    return NULL;
}

static struct gui_widget *add_to(struct page *p, struct gui_widget *w, const char *title, int keep_name)
{
    char name[32];
    int i, k = 0, up = 1;
    if (!p || p->n == WIDGETS)
        return w;
    for (i = 0; title[i] && k < (int)sizeof name - 1; i++) {   /* "Default button": DefaultButton */
        unsigned char c = (unsigned char)title[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            name[k++] = (char)(up && c >= 'a' && c <= 'z' ? c - 32 : c);
            up = 0;
        } else {
            up = 1;
        }
    }
    name[k] = 0;
    if (!keep_name || !gui_name(w)[0])          /* (S6: a resource's widget keeps its own) */
        gui_set_name(w, name);
    snprintf(p->wtitle[p->n], sizeof p->wtitle[0], "%s", title);
    p->w[p->n++] = w;
    gui_choice_add(p->chooser, GUI_T(title));
    return w;
}

struct gui_widget *page_add(struct gui_widget *w, const char *title)
{
    return add_to(&pages[npages - 1], w, title, 0);
}

struct gui_widget *page_add_to(const char *key, struct gui_widget *w, const char *title)
{
    return add_to(page_keyed(key), w, title, 1);
}

int page_count(const char *key)
{
    struct page *p = page_keyed(key);
    return p ? p->n : 0;
}

void page_show(const char *key, int k)
{
    struct page *p = page_keyed(key);
    if (p)
        choose(p, k);
}

void page_drop(const char *key, int n)
{
    struct page *p = page_keyed(key);
    int k;
    if (!p || n < 0 || n >= p->n)
        return;
    p->n = n;
    gui_choice_clear(p->chooser);
    for (k = 0; k < p->n; k++)
        gui_choice_add(p->chooser, GUI_T(p->wtitle[k]));
    choose(p, p->chosen < n ? p->chosen : 0);
}

static void strip_letter(char *out, const char *in, size_t room)      /* "&Italic": "Italic" */
{
    size_t k = 0;
    for (; *in && k + 1 < room; in++)
        if (*in != '&' || in[1] == '&')
            out[k++] = *in;
    out[k] = 0;
}

void page_told(struct gui_widget *w, int what, const char *detail)
{
    static const char *const whats[] = { "", "clicked", "changed", "selected", "activated", "sorted", "context",
                                         "closing", "moved", "new", "dropped" };
    const char *n = what > 0 && what < (int)(sizeof whats / sizeof *whats) ? whats[what] : "told";
    struct page *p = page_of(w);
    char text[40];
    const char *t;
    int k;
    strip_letter(text, gui_get_text(w), sizeof text);      /* (one not in the list: by its text, "Italic") */
    t = gui_name(w)[0] ? gui_name(w) : text;
    for (k = 0; p && k < p->n; k++)
        if (p->w[k] == w)
            t = p->wtitle[k];
    controls_status("%s: %s%s%s", t, n, detail ? " " : "", detail ? detail : "");
    controls_say("%s %s%s%s", gui_name(w)[0] ? gui_name(w) : text, n, detail ? " " : "", detail ? detail : "");
}

/* ---- finding a widget by its name: its page chosen, shown and given the keyboard (gui_reveal) */

static int find_widget(const char *what, int *pi, int *wi)
{
    int pass, i, k;
    size_t n = strlen(what);
    if (!n)
        return 0;
    for (pass = 0; pass < 3; pass++)            /* the whole name, then its start, then anywhere in it */
        for (i = 0; i < npages; i++)
            for (k = 0; k < pages[i].n; k++) {
                const char *t = pages[i].wtitle[k], *s;
                int hit = 0;
                if (pass == 0)
                    hit = !strcasecmp(t, what);
                else if (pass == 1)
                    hit = !strncasecmp(t, what, n);
                else
                    for (s = t; *s && !hit; s++)
                        hit = !strncasecmp(s, what, n);
                if (hit) {
                    *pi = i, *wi = k;
                    return 1;
                }
            }
    return 0;
}

static void find_on(struct gui_widget *w, int what)
{
    const char *t = gui_get_text(w);
    int i, k;
    if (what != GUI_ON_ACTIVATE || !t[0])
        return;
    if (!find_widget(t, &i, &k)) {
        controls_status(GUI_T("No widget is called \"%s\"."), t);
        controls_say("found none %s", t);
        return;
    }
    if (!gui_reveal(pages[i].w[k])) {
        controls_status(GUI_T("%s is hidden (its Visible is false)."), pages[i].wtitle[k]);
        controls_say("found hidden %s", gui_name(pages[i].w[k]));
        return;
    }
    choose(&pages[i], k);
    controls_status(GUI_T("%s, on the %s page."), pages[i].wtitle[k], GUI_T(pages[i].title));
    controls_say("found %s on %s", gui_name(pages[i].w[k]), pages[i].key);
}

/* ---- the window */

static void tabs_on(struct gui_widget *w, int what)
{
    int at = gui_tabs_get(w);
    if (what != GUI_ON_SELECT || at < 0 || at >= npages)
        return;
    controls_status("%s", GUI_T(pages[at].title));
    controls_say("page %s", pages[at].key);
}

static void about(void)
{
    static const char *const credits[] = { NULL };
    struct gui_about a;
    memset(&a, 0, sizeof a);
    a.name = GUI_T("Controls");
    a.version = GUI_T("1.0 (toolkit reference)");
    a.copyright = GUI_T("GLOS's own");
    a.licence = GUI_T("Every widget of GLOS's toolkit, live, with its properties and the code that made it.");
    a.credits = credits;
    a.icon = gui_icon("file-code", 1);
    gui_about(controls_win, &a);
    controls_say("about done");
}

static void on_command(struct gui_window *w, int id)
{
    int at = gui_tabs_get(tabs);
    switch (id) {
    case CMD_COPY:
        if (at >= 0 && at < npages)
            copy_code(&pages[at]);
        break;
    case CMD_FIND:
        gui_focus(find);
        break;
    case CMD_EXIT:
        gui_close(w);
        break;
    case CMD_ABOUT:
        about();
        break;
    default:
        if (id >= 100 && controls_command)      /* (a pop-up's or a context menu's: the Menus page's) */
            controls_command(id);
    }
}

int main(int argc, char **argv)
{
    struct gui_widget *box, *row;
    struct gui_menubar *bar;
    struct gui_menu *m;
    const char *start = NULL;
    int i, k, total = 0;
    if (gui_init(argc, argv) != 0) {
        printf("CONTROLS no GLOS\n");
        return 1;
    }
    gui_res_styles();                           /* (the parity plan's S6: resources' styles read, written and shown in
                                                   the grids, whatever the pages make: the toolkit's reference) */
    for (i = 1; i < argc; i++)
        if (!strcasecmp(argv[i], "-today") && i + 1 < argc)
            controls_today = atoi(argv[++i]);
        else
            start = argv[i];
    controls_win = gui_window(GUI_T("Controls"), WIN_W, WIN_H, 0);
    gui_window_icon(controls_win, "file-code");
    controls_win->on_command = on_command;
    bar = gui_menubar(controls_win);
    m = gui_menu(bar, GUI_T("&File"));
    gui_menu_item(m, GUI_T("&Copy the Page's Code"), CMD_COPY, NULL);
    gui_menu_item(m, GUI_T("&Find a Widget"), CMD_FIND, "Ctrl+F");
    gui_menu_sep(m);
    gui_menu_item(m, GUI_T("E&xit"), CMD_EXIT, NULL);
    m = gui_menu(bar, GUI_T("&Help"));
    gui_menu_item(m, GUI_T("&About Controls"), CMD_ABOUT, "F1");
    box = gui_vbox(controls_win->root, 6, 6);
    gui_grow(box, 1);
    row = gui_hbox(box, 6, 0);
    gui_label(row, GUI_T("Find a widget (Ctrl+F):"));
    find = gui_combo(row, 24);
    gui_on(find, find_on, 0);
    tabs = gui_tabs(box);
    gui_tabs_style(tabs, GUI_TABS_LIST);        /* (the pages' names down the left, as the Control Panel's) */
    gui_grow(tabs, 1);
    page_buttons();
    page_text();
    page_numbers();
    page_lists();
    page_tabs();
    page_rich();
    page_code();
    page_terminal();
    page_canvas();
    page_meters();
    page_calendar();
    page_props();
    page_wizard();
    page_dialogs();
    page_menus();
    page_styles();
    page_masks();
    page_grid();
    page_binding();
    page_mdi();
    page_owner();
    for (i = 0; i < npages; i++) {              /* every widget's name in Find's list; the first's properties shown */
        for (k = 0; k < pages[i].n; k++)
            gui_combo_add(find, pages[i].wtitle[k]);
        total += pages[i].n;
        choose(&pages[i], 0);
    }
    gui_on(tabs, tabs_on, 0);                   /* (after the pages: making them told nothing) */
    status = gui_status(controls_win);
    for (i = 0; start && i < npages; i++)
        if (!strcasecmp(start, pages[i].key))
            gui_tabs_set(tabs, i);
    controls_status("%s", GUI_T(pages[gui_tabs_get(tabs)].title));
    gui_show(controls_win, 1);
    controls_say("start pages=%d widgets=%d", npages, total);
    gui_run();
    controls_say("end");
    return 0;
}
