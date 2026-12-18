/* Controls' pages of dialogs, and of menus, the toolbar and the status bar. Each page's code between its marks is
 * what the page shows (tools/mksnips.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"

/* CONTROLS: dialogs */
static struct gui_widget *answer;               /* what the last dialog gave */
static struct gui_find finder;                  /* (the app's, kept while the dialog may be shown) */
static const char sentence[] = "The quick brown fox jumps over the lazy dog. The fox is quick.";
static int found_at;

enum { D_MESSAGE = 1, D_QUESTION, D_CHECK, D_ASK, D_SECRET, D_OPEN, D_SAVE, D_FOLDER, D_FONT, D_COLOUR, D_FIND,
       D_PRINT, D_ABOUT, D_TOUR, D_WORK };

static void said(struct gui_widget *w, const char *text)       /* the answer shown, and told */
{
    gui_set_text(answer, text);
    page_told(w, GUI_ON_CLICK, text);
}

static void find_on(struct gui_find *f, int what)       /* Find and Replace's: the app searches its own text */
{
    struct gui_found at;
    char t[48];
    int from = what == GUI_FIND_NEXT ? found_at : 0;
    if (gui_match(f->what, f->flags, sentence, (int)strlen(sentence), from, &at) != 1) {
        gui_find_say(f, GUI_T("Not found"));
        found_at = 0;
        return;
    }
    found_at = at.end;
    snprintf(t, sizeof t, GUI_T("Found at %d"), at.start);
    gui_find_say(f, t);
    gui_set_text(answer, t);
}

static void tour_done(int step, int finished)
{
    char t[32];
    snprintf(t, sizeof t, finished ? "tour finished" : "tour left at %d", step);
    gui_set_text(answer, t);
    controls_say("%s", t);
}

static void work(struct gui_task *t, void *arg)         /* on a worker's thread: no widgets touched here */
{
    int i;
    (void)arg;
    for (i = 0; i < 40 && !gui_task_cancelled(t); i++) {
        gui_task_progress(t, i, 40, GUI_T("Counting to forty"));
        glos_sleep(100);
    }
}

static void work_done(struct gui_window *owner, void *arg, int cancelled)  /* on the window's thread again */
{
    (void)owner;
    said((struct gui_widget *)arg, cancelled ? "work cancelled" : "work done");
}

static unsigned glow[48];                       /* (About's banner: a band of colour, its style's picture) */
static unsigned hill[96 * 40];                  /* (the tour's first step: its picture, kept while the tour shows) */
static struct gui_style *banner;

static void dialog_on(struct gui_widget *w, int what)
{
    static const char *const filters[] = { GUI_N("Text|*.TXT;*.CFG"), GUI_N("All files|*.*"), NULL };
    static const char *const formats[] = { GUI_N("Text (CR LF)"), GUI_N("Text (LF)"), NULL };
    static const char *const credits[] = { GUI_N("An example line: what an app uses, and its licence"), NULL };
    static int dont;
    static unsigned rgb = 0x336699;
    static struct gui_fontspec font = { GUI_FONT_SANS, 1 };
    static struct gui_tour_step2 tour[2];       /* (kept while the tour shows: the toolkit reads it then) */
    struct gui_file_opts o;
    struct gui_print pr;
    struct gui_about2 a;
    char path[160] = "C:\\", t[200];
    int r;
    if (what != GUI_ON_CLICK)
        return;
    memset(&o, 0, sizeof o);
    switch (w->id) {
    case D_MESSAGE:
        gui_message(w->win, GUI_T("A Message"), GUI_T("Something the user is told, with OK."), GUI_MB_OK);
        said(w, "ok");
        break;
    case D_QUESTION:
        r = gui_message(w->win, GUI_T("A Question"), GUI_T("Save the changes first?"), GUI_MB_YESNOCANCEL);
        said(w, r == GUI_YES ? "yes" : r == GUI_NO ? "no" : "cancel");
        break;
    case D_CHECK:
        r = gui_message_check(w->win, GUI_T("With a Check Box"), GUI_T("Delete the file?"), GUI_MB_YESNO,
                              GUI_T("&Don't ask again"), &dont);
        snprintf(t, sizeof t, "%s, don't ask %d", r == GUI_YES ? "yes" : "no", dont);
        said(w, t);
        break;
    case D_ASK:
        snprintf(t, sizeof t, "%s", "GLOS");
        said(w, gui_ask(w->win, GUI_T("A Question to Answer"), GUI_T("Your name:"), t, 64) ? t : "cancelled");
        break;
    case D_SECRET:
        t[0] = 0;
        r = gui_ask_secret(w->win, GUI_T("A Password"), GUI_T("The password:"), t, 64);
        snprintf(t + 100, 100, r ? "%d characters" : "cancelled", (int)strlen(t));
        said(w, t + 100);
        break;
    case D_OPEN:                                /* Open and Save: places, a list of files, a filter */
        o.filters = filters;
        said(w, gui_file_dialog_ex(w->win, GUI_T("Open"), 0, path, sizeof path, &o) ? path : "cancelled");
        break;
    case D_SAVE:
        snprintf(path, sizeof path, "%s", "C:\\NOTES.TXT");
        o.filters = filters, o.formats = formats;
        said(w, gui_file_dialog_ex(w->win, GUI_T("Save As"), 1, path, sizeof path, &o) ? path : "cancelled");
        break;
    case D_FOLDER:
        said(w, gui_folder_dialog(w->win, GUI_T("Choose a Folder"), path, sizeof path) ? path : "cancelled");
        break;
    case D_FONT:
        r = gui_font_dialog(w->win, GUI_T("Font"), &font);
        snprintf(t, sizeof t, r ? "face %d size %d" : "cancelled", font.face, font.size);
        said(w, t);
        break;
    case D_COLOUR:
        r = gui_colour_dialog(w->win, GUI_T("Colour"), &rgb);
        snprintf(t, sizeof t, r ? "%06X" : "cancelled", rgb);
        said(w, t);
        break;
    case D_FIND:                                /* modeless: the app is told what to do (find_on) */
        finder.on_find = find_on;
        snprintf(finder.what, sizeof finder.what, "%s", "fox");
        gui_find(w->win, &finder);
        said(w, "find shown");
        break;
    case D_PRINT:                               /* the printers and their state, a file instead, copies */
        gui_print_defaults(&pr);
        said(w, gui_print_dialog(w->win, &pr) ? pr.to : "cancelled");
        break;
    case D_ABOUT:                               /* About's second form (its size first), a banner across its top */
        if (!banner) {                          /* (a style: a band from blue to teal stretched, the text white on it) */
            for (r = 0; r < 48; r++)
                glow[r] = (unsigned)(0x10 + r) << 16 | (unsigned)(0x40 + r * 3) << 8 | (unsigned)(0xA0 - r);
            banner = gui_style_new();
            gui_style_picture(banner, glow, 48, 1, GUI_PIC_STRETCH);
            gui_style_colour(banner, GLOS_ROLE_FACE_TEXT, 0xFFFFFF);
        }
        memset(&a, 0, sizeof a);
        a.size = sizeof a;
        a.name = GUI_T("An App"), a.version = GUI_T("1.0");
        a.description = GUI_T("What it is and does, in a line or two.");
        a.copyright = GUI_T("Its authors'"), a.licence = GUI_T("Its licence's text, or a line naming it.");
        a.credits = credits;
        a.icon = gui_icon("app-files", 1);
        a.banner = banner, a.banner_h = 52;
        gui_about2(w->win, &a);
        said(w, "about closed");
        break;
    case D_TOUR:                                /* steps (their size first) pointing at a widget (at), a part of
                                                   the shell, or none; a picture on a step (a sky over a hill) */
        for (r = 0; r < 96 * 40; r++)
            hill[r] = (r / 96 - 52) * (r / 96 - 52) + (r % 96 - 48) * (r % 96 - 48) / 4 < 576 ? 0x339933u
                      : (unsigned)(0x50 + r / 96 * 3) << 16 | (unsigned)(0x90 + r / 96 * 2) << 8 | 0xE8u;
        memset(tour, 0, sizeof tour);
        tour[0].size = tour[1].size = sizeof tour[0];
        tour[0].title = GUI_T("A tour");
        tour[0].text = GUI_T("A bubble a step, beside what it is about: Next goes on, Esc ends it.");
        tour[0].px = hill, tour[0].pw = 96, tour[0].ph = 40;
        tour[1].title = GUI_T("The answer"), tour[1].text = GUI_T("What each dialog gave is said here.");
        tour[1].at = answer;
        gui_tour2(w->win, tour, 2, tour_done);
        said(w, "tour shown");
        break;
    case D_WORK:                                /* background work, its dialog once it has run a second */
        if (!gui_task_start(w->win, GUI_T("Working"), work, w, work_done, GUI_TASK_DIALOG))
            said(w, "no threads");
        break;
    }
}

void page_dialogs(void)
{
    static const struct { const char *text, *title; } buttons[] = {
        { GUI_N("&Message"), GUI_N("Message") }, { GUI_N("&Question"), GUI_N("Question") },
        { GUI_N("With a &Check"), GUI_N("Check") }, { GUI_N("&Ask"), GUI_N("Ask") },
        { GUI_N("&Password"), GUI_N("Password") }, { GUI_N("Op&en..."), GUI_N("Open") },
        { GUI_N("&Save As..."), GUI_N("Save as") }, { GUI_N("Fo&lder..."), GUI_N("Folder") },
        { GUI_N("Fo&nt..."), GUI_N("Font") }, { GUI_N("Colo&ur..."), GUI_N("Colour dialog") },
        { GUI_N("Fin&d..."), GUI_N("Find") }, { GUI_N("Pr&int..."), GUI_N("Print") },
        { GUI_N("A&bout..."), GUI_N("About") }, { GUI_N("&Tour"), GUI_N("Tour") }, { GUI_N("&Work"), GUI_N("Work") } };
    struct gui_widget *live = page_new("dialogs", GUI_N("Dialogs"), "info", 1);
    struct gui_widget *row = NULL;
    int i;

    for (i = 0; i < (int)(sizeof buttons / sizeof *buttons); i++) {    /* each dialog from a button, four a row */
        if (i % 4 == 0)
            row = gui_hbox(live, 6, 0);
        page_add(gui_button(row, GUI_T(buttons[i].text), dialog_on, i + 1), buttons[i].title);
    }
    answer = page_add(gui_label(live, GUI_T("What a dialog gives is shown here.")), GUI_N("Answer"));
    gui_label_box(answer, 1);
}
/* CONTROLS: end */

/* CONTROLS: menus */
enum { M_NEW = 100, M_OPEN, M_SAVE, M_CLOSE, M_CUT, M_COPY, M_PASTE, M_TEXT, M_SMALL, M_LARGE, M_ONE, M_TWO,
       M_TIPS };
static struct gui_widget *bar_status;
static int small_icons = 1, with_text;

static void own_update(struct gui_window *w)    /* asked before a menu opens and the toolbar is drawn */
{
    gui_command_check(w, M_TEXT, with_text);
    gui_command_radio(w, M_SMALL, small_icons);
    gui_command_radio(w, M_LARGE, !small_icons);
}

static void own_command(struct gui_window *w, int id)  /* a menu's item, a toolbar's button or a shortcut */
{
    char t[32];
    if (id == M_CLOSE) {
        gui_close(w);
        controls_say("menus window closed");
        return;
    }
    if (id == M_TEXT)
        gui_toolbar_text(gui_toolbar(w), with_text = !with_text);
    if (id == M_SMALL || id == M_LARGE)
        small_icons = id == M_SMALL;
    snprintf(t, sizeof t, GUI_T("Command %d"), id);
    gui_status_set(bar_status, 1, t, gui_glyph("check"));
    controls_say("menus command %d", id);
}

static void own_window(void)                    /* a window of its own: a menu bar, a toolbar, a status bar */
{
    struct gui_window *w = gui_window(GUI_T("Menus and Bars"), 360, 180, 0);
    struct gui_menubar *bar = gui_menubar(w);
    struct gui_widget *tb;
    struct gui_menu *m, *sub;
    int s;

    w->on_command = own_command;
    w->on_update = own_update;
    gui_command(w, M_NEW, GUI_T("&New"), "Ctrl+N", gui_glyph("new"), GUI_T("Start again"));   /* each command once */
    gui_command(w, M_OPEN, GUI_T("&Open..."), "Ctrl+O", gui_glyph("open"), GUI_T("Open a file"));
    gui_command(w, M_SAVE, GUI_T("&Save"), "Ctrl+S", gui_glyph("save"), GUI_T("Save it"));
    gui_command(w, M_CLOSE, GUI_T("&Close"), NULL, NULL, NULL);
    gui_command(w, M_CUT, GUI_T("Cu&t"), "Ctrl+X", gui_glyph("cut"), NULL);
    gui_command(w, M_COPY, GUI_T("&Copy"), "Ctrl+C", gui_glyph("copy"), NULL);
    gui_command(w, M_PASTE, GUI_T("&Paste"), "Ctrl+V", gui_glyph("paste"), NULL);
    gui_command(w, M_TEXT, GUI_T("&Text on the Toolbar"), NULL, NULL, NULL);
    gui_command(w, M_SMALL, GUI_T("&Small"), NULL, NULL, NULL);
    gui_command(w, M_LARGE, GUI_T("&Large"), NULL, NULL, NULL);
    m = gui_menu(bar, GUI_T("&File"));          /* menus show the commands, and follow when one changes */
    gui_menu_command(m, M_NEW);
    gui_menu_command(m, M_OPEN);
    gui_menu_command(m, M_SAVE);
    gui_menu_sep(m);
    gui_menu_command(m, M_CLOSE);
    m = gui_menu(bar, GUI_T("&Edit"));
    gui_menu_command(m, M_CUT);
    gui_menu_command(m, M_COPY);
    gui_menu_command(m, M_PASTE);
    m = gui_menu(bar, GUI_T("&View"));
    gui_menu_command(m, M_TEXT);                /* a tick */
    gui_menu_sep(m);
    gui_menu_command(m, M_SMALL);               /* one of a group: a dot */
    gui_menu_command(m, M_LARGE);
    sub = gui_menu_sub(m, GUI_T("&More"));      /* a menu beside it */
    gui_menu_item(sub, GUI_T("&One"), M_ONE, NULL);
    gui_menu_item(sub, GUI_T("T&wo"), M_TWO, NULL);
    m = gui_help_menu(bar, NULL);               /* the standard Help menu (About named by the window's title) ... */
    gui_menu_item(m, GUI_T("&Tips"), M_TIPS, NULL);    /* ... and an item of its own, before its line */
    tb = gui_toolbar(w);                        /* what doesn't fit goes into a menu at its end */
    gui_toolbar_command(tb, M_NEW);
    gui_toolbar_command(tb, M_OPEN);
    gui_toolbar_command(tb, M_SAVE);
    gui_toolbar_sep(tb);
    gui_toolbar_command(tb, M_CUT);
    gui_toolbar_command(tb, M_COPY);
    gui_toolbar_command(tb, M_PASTE);
    gui_label(gui_vbox(w->root, 6, 6), GUI_T("The window's own: its menus, toolbar and status bar."));
    bar_status = gui_status(w);                 /* section 0 has what the others leave */
    gui_set_text(bar_status, GUI_T("Ready"));
    s = gui_status_section(bar_status, 120);
    gui_status_set(bar_status, s, GUI_T("No command"), NULL);
    s = gui_status_section(bar_status, 60);
    gui_status_progress(bar_status, s, 30, 100);  /* (a small bar in place of text) */
    gui_show(w, 1);
}

static struct gui_menu *popup;

static void page_command(int id)                /* the pop-up's and the context menu's choices: the window's */
{
    char t[16];
    snprintf(t, sizeof t, "%d", id);
    controls_status(GUI_T("Chose item %d."), id);
    controls_say("menus chose %s", t);
}

static void menus_on(struct gui_widget *w, int what)
{
    if (what == GUI_ON_CONTEXT)                 /* (the field's context menu about to open: the app may change it) */
        page_told(w, what, NULL);
    if (what != GUI_ON_CLICK)
        return;
    page_told(w, what, NULL);
    if (w->id == 1)
        own_window();
    else
        gui_popup_menu(w->win, popup, w->r.x, w->r.y + w->r.h);    /* at the button's foot */
}

void page_menus(void)
{
    struct gui_widget *live = page_new("menus", GUI_N("Menus and bars"), "desktop", 1);
    struct gui_widget *row, *w;
    struct gui_menu *context;

    controls_command = page_command;
    popup = gui_menu_new();                     /* a menu of its own, for gui_popup_menu */
    gui_menu_item(popup, GUI_T("&First"), 201, NULL);
    gui_menu_item(popup, GUI_T("&Second"), 202, NULL);
    gui_menu_sep(popup);
    gui_menu_item(popup, GUI_T("&Third"), 203, NULL);
    gui_menu_check(popup, 203, 1);
    row = gui_hbox(live, 6, 0);
    page_add(gui_button(row, GUI_T("A &Window with Bars"), menus_on, 1), GUI_N("Window with bars"));
    page_add(gui_button(row, GUI_T("Pop-up &Menu"), menus_on, 2), GUI_N("Pop-up menu"));
    gui_label(live, GUI_T("Con&text menu (the right button, or Shift+F10 here):"));
    w = page_add(gui_field(live, 30), GUI_N("Context menu"));
    gui_set_text(w, GUI_T("Its own menu, not the field's"));
    context = gui_menu_new();
    gui_menu_item(context, GUI_T("&Upper Case"), 301, NULL);
    gui_menu_item(context, GUI_T("&Lower Case"), 302, NULL);
    gui_context(w, context);                    /* (the menu stays the app's to free) */
    gui_on(w, menus_on, 3);
}
/* CONTROLS: end */
