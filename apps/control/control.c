/* CONTROL: the Control Panel (PRD §10.7, D53; docs/milestones-m9.md step G).
 *
 * GLOS.CFG's settings, drawn from the schema (include/glos/config.h): a page
 * for each of its sections (or for several, each in a group under its heading:
 * Updates' [update] and [report], Memory's [memory] and [power]), with a
 * widget for each setting by its kind (a check box for on and off, a list to
 * choose from, a field, the screen's modes (the ones the card has), lines for
 * a program's environment, a card's address typed or chosen from the PC's
 * cards: cards.c); the programs' profiles (a list of the [program NAME.EXT]
 * sections, a form for the one chosen, New and Remove); the kinds of file and
 * what opens them ([open]). The pages' names
 * are a list down the left (phase D); over it a field that finds a setting
 * by a word of its name or description (Ctrl+F; Enter or F3: the next one).
 * Beside the Desktop page's settings, the desktop's look (look.c). Under the pages,
 * what the setting with the keyboard does and when a change to it takes
 * effect (told as the keyboard moves: the window's on_focus).
 *
 * Each widget is bound to its setting (docs/v1/toolkit-parity-plan.md 4, step B4: the toolkit's gui_bind_setting):
 * it shows GLOS.CFG's value, a change made elsewhere (glos config set, another app) shows at once where the user
 * hasn't changed it, and what the user changes is the binder's until Apply. Each field is checked as SET will check
 * it (a wrong one marked as it is left), and OK and Apply refuse while one is wrong, the first revealed; Apply then
 * sets every change (gui_bind_apply: SETTINGS' SET, which writes the file), a value GLOS refuses marked where it is
 * shown; Apply is greyed while nothing is changed (gui_bind_enable). A new screen mode is tried for fifteen seconds,
 * and goes back unless it is kept (its value the Control Panel's own, bound last: written last). OK applies and
 * closes; Cancel gives up what was changed (gui_bind_revert) and closes. What the other pages show of a setting
 * (the desktop's picture, the services' list, the time zone's place, the saver running small, a device's state)
 * follows its widget as it changes: nothing is polled but the machine's own state (the network, the pads, the
 * clock, the card, the devices).
 *
 *   CONTROL [SECTION]   at that section's page (time, sound, network ...: the
 *                       task bar's clock and icons open theirs so)
 *
 * What it changed goes to stdout as "CONTROL ..." lines (the suites'). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <glos/config.h>
#include <glos/gui.h>

#include "../shared/glosabout.h"
#include "control.h"

/* (parity plan S7) About's: the third-party code and data it uses (THIRD_PARTY.md) */
static const char *const help_credits[] = {
    GUI_N("The PCI ID Project's pci.ids (2026.11.21): the PCI devices' names; BSD-3-Clause, Martin Mares and "
          "Albert Pool"),
    GUI_N("The USB ID list, usb.ids (2026.06.26): the USB devices' names; BSD-3-Clause, Stephen J. Gowdy"),
    GUI_N("stb_image 2.30 by Sean Barrett: the wallpaper's picture read; MIT or public domain"),
    NULL };
static struct gui_about2 help_about;   /* (its Help menu's About: kept) */

#define MAXCTL 160                      /* the pages' settings (the schema's but [open]'s: 125 with [update] and
                                           [report], 2026-12-17; 93 with [display] refresh, 2026-11-25) */
#define MAXPROG 64
#define MAXPKEY 24                      /* a program's profile: the schema's [program] keys (18, 2026-12-16) */
#define MAXKIND 64                      /* [open]'s kinds of file */
#define TRY_SECONDS 15
#define DISPLAY_LIST 128                /* (the kernel's DISPLAY_MODES) */
#define MAXCHOICE 160                   /* (a list's values: the screen's modes are the most, 128 since display
                                           modes M3) */

/* A setting's widget on a page. Its value is the binder's (gui_bind_setting): nothing is kept here but what the
   other pages need of it (a choice's words). */
enum { W_FIELD, W_CHECK, W_CHOICE, W_MODE, W_ENV };
struct ctl {
    const struct cfg_key *k;
    struct gui_widget *w;
    int kind, page;
    const char **choice;                /* (a choice's) its words, NULL-ended: the saver's, the wallpaper's style */
};
static struct ctl ctls[MAXCTL];
static int nctl;

static struct gui_window *win;
static struct gui_widget *tabs, *help, *when_label, *status, *find, *apply_button;
static struct gui_binder *bnd;          /* every setting's widget, the profiles' among them */

static int page_of(int s);

void control_show_section(const char *section)  /* (the Devices page's Settings: the section's page shown) */
{
    int s;
    for (s = 0; cfg_sections[s]; s++)
        if (!strcmp(cfg_sections[s], section)) {
            gui_tabs_set(tabs, page_of(s));
            return;
        }
}
static int find_at = -1;                        /* the setting last found (ctls' index) */
static int field_chars = 30;                    /* a text setting's field: as wide as this at most */
static struct gui_widget *prog_list, *types_list, *prog_remove;
static int prog_page;

static const char *const modes[] = { "none", "640x480x8", "640x480x16", "640x480x32", "800x600x8", "800x600x16",
                                     "800x600x32", "1024x768x8", "1024x768x16", "1024x768x32", "1280x1024x8",
                                     "1280x1024x16", "1280x1024x32" };
static char mode_extra[24];                     /* the file's mode, if it isn't one of these */
/* The modes the card has (DRAW's MODES; phase D), 640 by 480 and up as the desktop needs: the Screen list is
   these when the card says, the ones above when it doesn't. */
static char card_modes[MAXCHOICE - 2][16];
static char card_labels[MAXCHOICE - 2][48];    /* (M5: what the list shows: the shape, refresh, where from) */
static int ncard;
/* The Screen list's items: each one's mode and what the list shows of it (the card's modes by their labels). */
static const char *mode_vals[MAXCHOICE], *mode_labels[MAXCHOICE];
static int nmodes;

static const char *shape(int w, int h)          /* a mode's shape, if a usual one */
{
    static const struct { int a, b; const char *name; } s[] = { { 4, 3, "4:3" }, { 5, 4, "5:4" }, { 16, 10, "16:10" },
        { 16, 9, "16:9" }, { 3, 2, "3:2" }, { 5, 3, "5:3" } };
    unsigned i;
    for (i = 0; i < sizeof s / sizeof s[0]; i++) {
        int d = w * s[i].b - h * s[i].a;        /* (within 1%: 1366x768 is 16:9) */
        if (d < 0)
            d = -d;
        if (d * 100 <= h * s[i].a)
            return s[i].name;
    }
    return NULL;
}

static void modes_read(void)
{
    static struct glos_mode_info m[DISPLAY_LIST];
    static const char *const kinds[] = { "", GUI_N("native"), GUI_N("monitor"), GUI_N("custom"), GUI_N("standard"),
                                         GUI_N("quarter") };
    unsigned count = 0, i;
    int r = glos_modes_info(m, DISPLAY_LIST, &count), tries;
    for (tries = 0; r == GLOS_E_REFUSED && tries < 10; tries++) {      /* (DOS is busy: a moment) */
        glos_sleep(200);
        r = glos_modes_info(m, DISPLAY_LIST, &count);
    }
    ncard = 0;
    if (r != 0 && r != GLOS_E_ROOM)
        return;
    for (i = 0; i < count && i < DISPLAY_LIST && ncard < MAXCHOICE - 2; i++)
        if (m[i].w >= 640 && m[i].h >= 480) {
            const char *sh = shape(m[i].w, m[i].h);
            char hz[16] = "";
            int n;
            if (m[i].mhz)
                snprintf(hz, sizeof hz, GUI_T(", %u Hz"), (m[i].mhz + 500) / 1000);
            snprintf(card_modes[ncard], sizeof card_modes[0], "%dx%dx%u", m[i].w, m[i].h, m[i].bits);
            n = snprintf(card_labels[ncard], sizeof card_labels[0], "%s%s%s%s", card_modes[ncard], sh ? ", " : "",
                         sh ? sh : "", hz);
            if (m[i].kind < sizeof kinds / sizeof kinds[0] && m[i].kind)
                snprintf(card_labels[ncard] + n, sizeof card_labels[0] - (size_t)n, ", %s", GUI_T(kinds[m[i].kind]));
            ncard++;
        }
}

/* The Screen list's items made again: none, and what the card has (by their labels), or the usual modes. */
static void modes_items(struct gui_widget *w)
{
    int i;
    nmodes = 0;
    if (ncard) {
        mode_vals[0] = mode_labels[0] = modes[0];
        for (nmodes = 1; nmodes <= ncard; nmodes++)
            mode_vals[nmodes] = card_modes[nmodes - 1], mode_labels[nmodes] = card_labels[nmodes - 1];
    } else {
        for (; nmodes < (int)(sizeof modes / sizeof *modes); nmodes++)
            mode_vals[nmodes] = mode_labels[nmodes] = modes[nmodes];
    }
    gui_choice_clear(w);
    for (i = 0; i < nmodes; i++)
        gui_choice_add(w, mode_labels[i]);
}

static const char *const titles[] = { GUI_N("Display"), GUI_N("Input"), GUI_N("Joystick"), GUI_N("USB"),
    GUI_N("Sound"), GUI_N("Network"), GUI_N("Devices"), GUI_N("Date and Time"), GUI_N("Region"), GUI_N("Disk Cache"), GUI_N("Memory"),
    NULL, GUI_N("Remote Desktop"), GUI_N("Desktop"), GUI_N("Saver"), GUI_N("Services"), GUI_N("Shell"), GUI_N("File Types"),
    GUI_N("Programs"), GUI_N("Start-up"), GUI_N("Editor"), GUI_N("SSH"), GUI_N("DOS"), GUI_N("Updates"), NULL };
                                                /* (cfg_sections' order: one for each, or a page's title is read
                                                   past the end, as [boot]'s was: the search crashed, 2026-11-25.
                                                   NULL: the section is on the page before's, each section of a
                                                   page of several in a group under its heading (section_heads[]):
                                                   [update] and [report] on one page, 2026-12-17; [memory] and
                                                   [power], 2026-12-21: GLOS's own use of the PC, as it starts, and
                                                   room for a group, which the Saver page hasn't. A title no wider
                                                   than Remote Desktop's: a wider one widens the list and narrows
                                                   every page, which cut off Joystick's By pressing..., Shell's
                                                   fields and Date and Time's Ask the server now at 640x480) */
_Static_assert(sizeof titles / sizeof titles[0] == 25, "a title for each of cfg_sections");
static const char *const page_icons[] = { "display", "keyboard", "joystick", "computer", "sound", "network",
    "computer", "app-clock", "app-calendar", "drive", "computer", NULL, "desktop", "desktop", "display", "settings",
    "app-terminal", "file", "file-program", "settings", "app-notepad", "key", "app-terminal", "app-pkg", NULL };
                                                /* (2026-12-11) each page's icon in the list (the toolkit's colour
                                                   icons: sdk/gui/icons/colour.list), in cfg_sections' order (NULL:
                                                   the page before's, as its title) */
_Static_assert(sizeof page_icons / sizeof page_icons[0] == 25, "an icon for each of cfg_sections");
/* A section's heading on a page of several: its group's title. */
static const struct { const char *section, *head; } section_heads[] = { { "update", GUI_N("Updates") },
                                                                        { "report", GUI_N("Crash reports") },
                                                                        { "memory", GUI_N("Memory") },
                                                                        { "power", GUI_N("Power") } };
#define MAXPAGE 32
static const char *page_title[MAXPAGE];         /* each page's title as listed (titles[]'s that aren't NULL) */
static int npages;

/* The page section s (cfg_sections' index) is on: a section with no title of its own is on the page before's. */
static int page_of(int s)
{
    int i, p = -1;
    for (i = 0; i <= s; i++)
        if (titles[i])
            p++;
    return p;
}

/* Whether section s shares its page with another. */
static int page_shared(int s)
{
    return !titles[s] || (cfg_sections[s + 1] && !titles[s + 1]);
}

static const char *head_of(const char *section)
{
    unsigned i;
    for (i = 0; i < sizeof section_heads / sizeof section_heads[0]; i++)
        if (!strcmp(section_heads[i].section, section))
            return GUI_T(section_heads[i].head);
    return section;
}

static char *dup(const char *s) { return s ? strcpy(malloc(strlen(s) + 1), s) : NULL; }

static int same(const char *a, const char *b)
{
    for (; *a && *b && ((*a | 0x20) == (*b | 0x20) || *a == *b); a++, b++)
        ;
    return !*a && !*b;
}

/* A setting's value as GLOS.CFG has it (its default when it isn't set there): 1 if it is set. */
static int setting_now(const char *sec, const struct cfg_key *k, char *out, size_t room)
{
    int set = 0;
    if (glos_setting_get(sec, k->key, out, (unsigned)room, &set) != 0 || !set) {
        snprintf(out, room, "%s", k->def ? k->def : "");
        return 0;
    }
    return 1;
}

static void capital(char *t)            /* (cfg's reasons begin in lower case: a mark shows a sentence) */
{
    if (t[0] >= 'a' && t[0] <= 'z')
        t[0] = (char)(t[0] - 0x20);
}

static void mirrors_sync(void);

/* ---- the widgets */

/* 1 if word is one of list's "a|b|c" (any case). */
static int in_list(const char *list, const char *word)
{
    size_t n = strlen(word);
    const char *p;
    for (p = list; *p; p += strcspn(p, "|"), p += *p == '|')
        if (!strncasecmp(p, word, n) && (p[n] == '|' || !p[n]))
            return 1;
    return 0;
}

/* A setting's widget in form, by its kind (*kind): a check box for on and off (and 0|1), a list to choose from (the
   choices the card or the monitor can't take left out; *words its words, NULL-ended), the screen's modes, lines for
   an environment, a combo box for a card's address (cards.c), a field. Not bound yet. */
static struct gui_widget *setting_widget(struct gui_widget *form, const struct cfg_key *k, int *kind,
                                         const char ***words)
{
    struct gui_widget *row, *w;
    const char *list[MAXCHOICE];
    int n = 0, i;
    if (words)
        *words = NULL;
    if (k->type == CFG_CHOICE) {                /* "a|b|c" into its parts */
        char allow[96];
        int caps = status_caps(k->section, k->key, allow, sizeof allow);
        const char *p = k->choices, *e;
        for (; *p && n < MAXCHOICE - 1; p = *e ? e + 1 : e) {
            char one[48];
            e = p + strcspn(p, "|");
            snprintf(one, sizeof one, "%.*s", (int)(e - p), p);
            if (caps && !in_list(allow, one))  /* (the card or the monitor can't: the owner, 2026-12-02; listed by the
                                                   binder only while GLOS.CFG has it) */
                continue;
            list[n++] = dup(one);
        }
        list[n] = NULL;
    }
    if (k->type == CFG_CHOICE && ((n == 2 && !strcmp(list[0], "on") && !strcmp(list[1], "off"))
                                  || (n >= 2 && !strcmp(list[0], "0") && !strcmp(list[1], "1")))) {
        /* (0|1 and more: a check all the same, its other words GLOS's own ones for 1: direct's learned and library,
           soft FM, 2026-12-11; the binder keeps them while the box isn't changed) */
        *kind = W_CHECK;
        row = gui_row(form, "", NULL);
        w = gui_check(row, k->label, 0);
    } else if (k->type == CFG_CHOICE || k->type == CFG_MODE) {
        *kind = k->type == CFG_MODE ? W_MODE : W_CHOICE;
        row = gui_row(form, k->label, NULL);
        w = gui_choice(row, k->type == CFG_MODE ? 30 : 10);
        if (*kind == W_MODE)
            modes_items(w);                     /* (the card's modes by their labels: M5) */
        for (i = 0; i < n; i++)
            gui_choice_add(w, list[i]);
    } else if (k->type == CFG_ENV) {
        *kind = W_ENV;
        row = gui_row(form, k->label, NULL);
        w = gui_editor(row);
        gui_editor_font(w, gui_mono);
        gui_editor_wrap(w, 1);
        gui_size(w, 260, 56);
        gui_grow(w, 1);
        gui_check_setting(w, k->section, k->key);       /* (each line as SET checks it: parity plan V4) */
    } else if (cards_setting(k)) {
        /* (2026-12-18) a setting that names a PCI card ([display] card; [net] card once it is a text of the class
           netcard): a combo box, typed into as the field was and checked so (V4), its list the class's words and the
           PC's cards of its kind (cards.c: read as its page is shown), a card's address alone put in by choosing it */
        *kind = W_FIELD;
        row = gui_row(form, k->label, NULL);
        w = gui_combo(row, field_chars);
        cards_fill(w, k, 0);                    /* (its words for now: items of its own, so the binder adds none) */
        gui_check_setting(w, k->section, k->key);
    } else {
        int padmap = !strcmp(k->section, "joystick") && !strcmp(k->key, "map");
        *kind = W_FIELD;
        row = gui_row(form, k->label, NULL);
        w = gui_field(row, k->type == CFG_NUMBER ? 8 : padmap ? 22 : k->max >= field_chars ? field_chars
                                                                         : (int)k->max + 1);
        if (padmap)
            padmap_add(row, w);                 /* (the words found by moving and pressing: padmap.c; the field
                                                   narrower for its button) */
        /* (parity plan V4) checked as SET checks it, as the keyboard leaves it changed and at OK and Apply: a wrong
           one marked, the first revealed, nothing set. A number with no words (off, auto) takes digits alone. No
           setting has one fixed shape for a template: those with a shape take a word as well (the card's auto, the
           colour's theme, the page's off), and the addresses are free-form (dhcp, a size, a list). */
        gui_check_setting(w, k->section, k->key);
        if (k->type == CFG_NUMBER && !k->choices)
            gui_field_allow(w, "0123456789");
    }
    if (n && words && *kind == W_CHOICE && (*words = malloc((size_t)(n + 1) * sizeof **words)) != NULL)
        memcpy(*words, list, (size_t)(n + 1) * sizeof **words);         /* (kept: the saver's, the style's names) */
    else
        for (i = 0; i < n; i++)                 /* (the choice has its own copies) */
            free((char *)list[i]);
    return w;
}

/* A setting's widget changed by the user (the binder has its value): what the other pages show of it follows. */
static void ctl_on(struct gui_widget *w, int what)
{
    (void)w;
    if (what == GUI_ON_CHANGE || what == GUI_ON_SELECT)
        mirrors_sync();
}

static struct ctl *ctl_add(struct gui_widget *form, const struct cfg_key *k, int page)
{
    struct ctl *c = &ctls[nctl < MAXCTL - 1 ? nctl++ : nctl];   /* (past the last: the last's widget again) */
    memset(c, 0, sizeof *c);
    c->k = k;
    c->page = page;
    c->w = setting_widget(form, k, &c->kind, &c->choice);
    return c;
}

/* ---- the settings tried for fifteen seconds as they are applied: the screen's mode, and its refresh rate (G2: a rate
   the monitor can't show leaves it dark). Values of the Control Panel's own (gui_bind_value), bound after every other
   setting so that the binder writes them last; their set writes the setting and keeps what it was, to go back to.
   Their value as the binder has it is what the list shows: a mode's label. */

struct tried {
    struct gui_value v;
    struct ctl *c;
    char was[64];                       /* the value before Apply wrote it ... */
    int was_set, written;               /* ... set in the file or not; written by this Apply */
    unsigned when;
};
static struct tried tries[2];
static int ntries;

static int tried(const struct cfg_key *k)
{
    return k->type == CFG_MODE || (!strcmp(k->section, "display") && !strcmp(k->key, "refresh"));
}

static const char *mode_label(const char *v)    /* a mode as the Screen list shows it */
{
    int i;
    for (i = 0; i < nmodes && !same(mode_vals[i], v); i++)
        ;
    return i < nmodes ? mode_labels[i] : v;
}

static const char *mode_value(const char *label)        /* ... and back */
{
    int i;
    for (i = 0; i < nmodes && strcmp(mode_labels[i], label); i++)
        ;
    return i < nmodes ? mode_vals[i] : label;
}

static const char *tried_value(const struct tried *t, const char *shown)
{
    return t->c->kind == W_MODE ? mode_value(shown) : shown;
}

/* The file's value listed (a mode the card doesn't list, a rate the monitor can't take: so that Apply keeps it). */
static void tried_items(struct tried *t)
{
    static char held[2][48];
    char v[64];
    const char **p;
    int i, k = (int)(t - tries);
    setting_now(t->c->k->section, t->c->k, v, sizeof v);
    if (t->c->kind == W_MODE) {
        for (i = 0; i < nmodes && !same(mode_vals[i], v); i++)
            ;
        if (i == nmodes && nmodes < MAXCHOICE) {
            snprintf(mode_extra, sizeof mode_extra, "%s", v);
            mode_vals[nmodes] = mode_labels[nmodes] = mode_extra;
            nmodes++;
            gui_choice_add(t->c->w, mode_extra);
        }
        return;
    }
    for (p = t->c->choice; p && *p && !same(*p, v); p++)
        ;
    if ((!p || !*p) && v[0] && strcmp(held[k], v)) {
        snprintf(held[k], sizeof held[k], "%s", v);
        gui_choice_add(t->c->w, held[k]);
    }
}

static void tried_get(void *ctx, char *out, int room)
{
    struct tried *t = ctx;
    char v[64];
    setting_now(t->c->k->section, t->c->k, v, sizeof v);
    snprintf(out, (size_t)room, "%s", t->c->kind == W_MODE ? mode_label(v) : v);
}

static int tried_check(void *ctx, const char *shown, char *why, int room)
{
    struct tried *t = ctx;
    if (cfg_check(t->c->k, tried_value(t, shown), why, room) == 0)
        return 0;
    capital(why);
    return -1;
}

static int tried_set(void *ctx, const char *shown, char *why, int room)
{
    struct tried *t = ctx;
    const char *v = tried_value(t, shown);
    char was[64];
    int set = setting_now(t->c->k->section, t->c->k, was, sizeof was);
    unsigned when = 0;
    why[0] = 0;
    if (glos_setting_set(t->c->k->section, t->c->k->key, v, &when, why, (unsigned)room) != 0) {
        printf("CONTROL not set [%s] %s: %s\n", t->c->k->section, t->c->k->key, why);
        fflush(stdout);
        if (!why[0])
            snprintf(why, (size_t)room, "%s", GUI_T("GLOS didn't take it"));
        capital(why);
        return -1;
    }
    if (!t->written) {
        snprintf(t->was, sizeof t->was, "%s", was);
        t->was_set = set;
    }
    t->written = 1;
    t->when = when;
    return 0;
}

static void tried_bind(struct ctl *c)
{
    struct tried *t;
    if (ntries == 2)
        return;
    t = &tries[ntries++];
    memset(t, 0, sizeof *t);
    t->c = c;
    t->v.size = sizeof t->v;
    t->v.get = tried_get;
    t->v.set = tried_set;
    t->v.check = tried_check;
    t->v.ctx = t;
    tried_items(t);
    if (gui_bind_value(bnd, c->w, &t->v) != 0)
        fprintf(stderr, "CONTROL unbound [%s] %s\n", c->k->section, c->k->key);
}

/* (GLOS_EV_SETTING: the screen's mode or rate changed elsewhere) listed, and shown where the user hasn't changed it */
static void tried_again(void)
{
    int i;
    for (i = 0; i < ntries; i++)
        tried_items(&tries[i]);
    gui_bind_refresh(bnd);
}

/* ---- what the setting with the keyboard does (the window's on_focus: told as the keyboard moves) */

static const struct cfg_key *prof_key(struct gui_widget *w);

static void help_show(struct gui_window *w, struct gui_widget *to)
{
    static const struct cfg_key *shown = (const struct cfg_key *)1;
    static const char *const when[] = { GUI_N("Takes effect at once."), GUI_N("Takes effect when GLOS next starts."),
                                        GUI_N("Takes effect when the program next starts."),
                                        GUI_N("Takes effect when the desktop next starts."),
                                        GUI_N("Takes effect when an app next starts.") };
    const struct cfg_key *k = NULL;
    int i;
    (void)w;
    for (i = 0; i < nctl && !k; i++)
        if (to == ctls[i].w)
            k = ctls[i].k;
    if (!k)
        k = prof_key(to);
    if (to == types_list)
        k = cfg_find("open", ".TXT");
    if (k == shown)
        return;
    shown = k;
    gui_set_text(help, k ? k->desc : "");
    gui_set_text(when_label, k ? GUI_T(when[k->when < 5 ? k->when : 0]) : "");
}

/* ---- the programs' profiles: a form each (made when it is first shown), its widgets bound to [program NAME.EXT]; one
   shown at a time, the others hidden with what the user changed in them, written by the same Apply. With none, a
   form of the defaults, greyed. */

static const struct cfg_key *pkeys[MAXPKEY];    /* the schema's [program] keys */
static int npkeys;
struct prof {
    char name[16];
    struct gui_widget *form;
    struct gui_widget *w[MAXPKEY];      /* a widget for each of pkeys */
    int changed;                        /* the user changed something in it (checked at Apply, shown or not) */
};
static struct prof progs[MAXPROG];
static int nprogs, prog_at = -1;
static char gone[MAXPROG][16];          /* profiles removed: their keys taken out of the file by Apply */
static int ngone;
static struct gui_widget *prog_box, *prog_none;   /* the forms' box (in the scrolling area); the defaults' form */

static const struct cfg_key *prof_key(struct gui_widget *w)
{
    int j;
    for (j = 0; prog_at >= 0 && j < npkeys; j++)
        if (progs[prog_at].w[j] == w)
            return pkeys[j];
    return NULL;
}

/* The widget that shows a setting of the Programs page now: the profile shown's, or the defaults' form's. */
static struct gui_widget *shown_widget(const struct ctl *c)
{
    int j;
    if (c->page != prog_page || prog_at < 0 || !progs[prog_at].form)
        return c->w;
    for (j = 0; j < npkeys && pkeys[j] != c->k; j++)
        ;
    return j < npkeys ? progs[prog_at].w[j] : c->w;
}

static void prof_on(struct gui_widget *w, int what)
{
    (void)w;
    if ((what == GUI_ON_CHANGE || what == GUI_ON_SELECT) && prog_at >= 0)
        progs[prog_at].changed = 1;
}

static void prof_make(struct prof *p)
{
    char sec[48];
    int j, kind;
    snprintf(sec, sizeof sec, "program %s", p->name);
    p->form = gui_form(prog_box);
    gui_grow(p->form, 1);
    gui_visible(p->form, 0);
    field_chars = 30;
    for (j = 0; j < npkeys; j++) {
        p->w[j] = setting_widget(p->form, pkeys[j], &kind, NULL);
        if (gui_bind_setting(bnd, p->w[j], sec, pkeys[j]->key) != 0)
            fprintf(stderr, "CONTROL unbound [%s] %s\n", sec, pkeys[j]->key);
        gui_on(p->w[j], prof_on, 0);
    }
}

/* The defaults' form (no program chosen): each widget its default, greyed. */
static void prog_none_show(void)
{
    int i;
    for (i = 0; i < nctl; i++) {
        struct ctl *c = &ctls[i];
        const char *d = c->k->def ? c->k->def : "";
        const char **p;
        if (c->page != prog_page)
            continue;
        gui_enable(c->w, 0);
        if (c->kind == W_CHECK)
            gui_set_checked(c->w, !strcmp(d, "on") || !strcmp(d, "1"));
        else if (c->kind == W_CHOICE) {
            for (p = c->choice; p && *p && !same(*p, d); p++)
                ;
            gui_set_value(c->w, p && *p ? (int)(p - c->choice) : 0);
        } else if (c->kind == W_ENV)
            gui_editor_set(c->w, d, strlen(d));
        else
            gui_set_text(c->w, d);
    }
}

static void prog_fill(void)
{
    int i;
    gui_list_clear(prog_list);
    for (i = 0; i < nprogs; i++) {
        const char *cells[1];
        cells[0] = progs[i].name;
        gui_list_add(prog_list, cells, NULL, NULL);
    }
}

static void prog_choose(int i)
{
    struct gui_widget *show;
    int k;
    prog_at = i >= 0 && i < nprogs ? i : -1;
    if (prog_at >= 0 && !progs[prog_at].form)
        prof_make(&progs[prog_at]);
    show = prog_at >= 0 ? progs[prog_at].form : prog_none;
    gui_visible(prog_none, show == prog_none);
    for (k = 0; k < nprogs; k++)
        if (progs[k].form)
            gui_visible(progs[k].form, show == progs[k].form);
    gui_enable(prog_remove, prog_at >= 0);
}

static void prog_select(struct gui_widget *w, int what)
{
    if (what == GUI_ON_SELECT)
        prog_choose(gui_list_get(w));
}

static void prog_new(struct gui_widget *w, int what)
{
    char name[32] = "", sec[48];
    int i;
    (void)w, (void)what;
    if (!gui_ask(win, GUI_T("New Program"), GUI_T("The program's file name (NAME.EXE):"), name, sizeof name))
        return;
    for (i = 0; name[i]; i++)
        if (name[i] >= 'a' && name[i] <= 'z')
            name[i] -= 32;
    snprintf(sec, sizeof sec, "program %s", name);
    if (!name[0] || strlen(name) > 12 || !cfg_section_ok(sec)) {
        gui_message(win, GUI_T("New Program"), GUI_T("That isn't a DOS program's file name."), GUI_MB_OK);
        return;
    }
    for (i = 0; i < nprogs && !same(progs[i].name, name); i++)
        ;
    if (i == nprogs && nprogs < MAXPROG) {
        memset(&progs[nprogs], 0, sizeof progs[0]);
        snprintf(progs[nprogs++].name, sizeof progs[0].name, "%s", name);
        for (i = 0; i < ngone && !same(gone[i], name); i++)
            ;
        if (i < ngone)                          /* (removed and made again before Apply: not removed after all; its
                                                   form shows what the file has) */
            memmove(gone[i], gone[i + 1], (size_t)(--ngone - i) * sizeof gone[0]);
        i = nprogs - 1;
    }
    prog_fill();
    gui_list_set(prog_list, i);
    prog_choose(i);
}

static void prog_del(struct gui_widget *w, int what)
{
    char q[96];
    int i;
    (void)w, (void)what;
    if (prog_at < 0)
        return;
    snprintf(q, sizeof q, GUI_T("Remove %s's profile? It runs with GLOS's defaults then."), progs[prog_at].name);
    if (gui_message(win, GUI_T("Remove"), q, GUI_MB_YESNO) != GUI_YES)
        return;
    for (i = 0; i < ngone && !same(gone[i], progs[prog_at].name); i++)
        ;
    if (i == ngone && ngone < MAXPROG)
        snprintf(gone[ngone++], sizeof gone[0], "%s", progs[prog_at].name);
    if (progs[prog_at].form)
        gui_remove(progs[prog_at].form);        /* (its widgets' bindings with it: what the user changed there too) */
    memmove(&progs[prog_at], &progs[prog_at + 1], (size_t)(nprogs - prog_at - 1) * sizeof progs[0]);
    nprogs--;
    prog_at = -1;
    prog_fill();
    prog_choose(nprogs ? 0 : -1);
    if (nprogs)
        gui_list_set(prog_list, 0);
    gui_bind_touch(bnd);                        /* (Apply takes it out of the file) */
}

/* ---- a setting found by a word of its name or description */

/* Whether s has t in it, whatever the capitals (s's & for its letter left out). */
static int has_text(const char *s, const char *t)
{
    for (; *s; s++) {
        const char *a = s, *b = t;
        while (*b) {
            if (*a == '&')
                a++;
            if (!*a || (*a | 0x20) != (*b | 0x20))
                break;
            a++, b++;
        }
        if (!*b)
            return 1;
    }
    return 0;
}

/* The next setting after the one last found that has the field's text: its page, and the keyboard to it. */
static void find_step(void)
{
    const char *t = gui_get_text(find);
    char say[160], label[64];
    int i, k;
    size_t a, b;
    if (!t[0])
        return;
    for (i = 1; i <= nctl; i++) {
        const struct cfg_key *key;
        k = (find_at + i) % nctl;
        key = ctls[k].k;
        if (!has_text(key->label, t) && !has_text(key->desc, t) && !has_text(GUI_T(page_title[ctls[k].page]), t))
            continue;
        find_at = k;
        gui_tabs_set(tabs, ctls[k].page);
        gui_focus(shown_widget(&ctls[k]));
        for (a = b = 0; key->label[a] && b < sizeof label - 1; a++)
            if (key->label[a] != '&')
                label[b++] = key->label[a];
        label[b] = 0;
        snprintf(say, sizeof say, GUI_T("Found: %s, %s. F3 finds the next."), GUI_T(page_title[ctls[k].page]), label);
        gui_set_text(status, say);
        return;
    }
    gui_set_text(status, GUI_T("No setting has that in its name or description."));
}

static void find_on(struct gui_widget *w, int what)
{
    (void)w;
    if (what == GUI_ON_CHANGE)
        find_at = -1;                           /* (another word: from the first setting) */
    else if (what == GUI_ON_ACTIVATE)
        find_step();
}

/* Ctrl+F: the keyboard to the search; F3: the next setting found. */
static int on_key(struct gui_window *w, struct gui_ev *e)
{
    (void)w;
    if (e->type != GUI_EV_KEY)
        return 0;
    if (e->key == 0x21 && (e->mods & GLOS_MOD_CTRL)) {
        gui_focus(find);
        return 1;
    }
    if (e->key == 0x3D) {
        find_step();
        return 1;
    }
    return 0;
}

/* ---- the kinds of file ([open]): a list, changed through Add..., Change... and Remove, kept here (no widget shows
   one kind's value) and written by Apply after the binder's; the binder told (gui_bind_touch) so that Apply is
   usable. */

struct kind {
    char ext[8];
    char *was, *now;                    /* as the file has it, and as the user has made it (NULL: none) */
};
static struct kind kinds[MAXKIND];
static int nkinds;

static int kind_changed(const struct kind *v)
{
    return (v->was == NULL) != (v->now == NULL) || (v->was && strcmp(v->was, v->now));
}

static struct kind *kind_of(const char *ext)    /* that kind, listed or made (its value the file's) */
{
    char buf[256];
    int i, set = 0;
    for (i = 0; i < nkinds; i++)
        if (same(kinds[i].ext, ext))
            return &kinds[i];
    if (nkinds == MAXKIND || !cfg_find("open", ext))
        return NULL;
    memset(&kinds[nkinds], 0, sizeof kinds[0]);
    snprintf(kinds[nkinds].ext, sizeof kinds[0].ext, "%s", ext);
    if (glos_setting_get("open", ext, buf, sizeof buf, &set) == 0 && set) {
        kinds[nkinds].was = dup(buf);
        kinds[nkinds].now = dup(buf);
    }
    return &kinds[nkinds++];
}

static void types_fill(void)
{
    int i, keep = gui_list_get(types_list);
    gui_error(types_list, NULL);                /* (a mark was about the kinds shown before: V4's rule) */
    gui_list_clear(types_list);
    for (i = 0; i < nkinds; i++)
        if (kinds[i].now) {
            const char *cells[2];
            cells[0] = kinds[i].ext, cells[1] = kinds[i].now;
            gui_list_add(types_list, cells, NULL, &kinds[i]);
        }
    if (gui_list_count(types_list))
        gui_list_set(types_list, keep >= 0 && keep < gui_list_count(types_list) ? keep : 0);
}

/* [open] as the file has it now (read at the start, and again when it changes elsewhere): each kind the user hasn't
   changed as the file says. */
static void kinds_read(void)
{
    char buf[2048], *p, *e, *eq, v[256];
    int n, i, set;
    buf[0] = 0;
    n = glos_setting_keys("open", buf, sizeof buf);
    if (n != 0 && n != GLOS_E_ROOM)
        buf[0] = 0;
    for (i = 0; i < nkinds; i++) {              /* (one gone from the file, unchanged here: gone) */
        set = 0;
        if (!kind_changed(&kinds[i]) && kinds[i].was
            && (glos_setting_get("open", kinds[i].ext, v, sizeof v, &set) != 0 || !set)) {
            free(kinds[i].was), free(kinds[i].now);
            kinds[i].was = kinds[i].now = NULL;
        }
    }
    for (p = buf; *p; p = e) {
        struct kind *k;
        e = strchr(p, '\n');
        if (e)
            *e++ = 0;
        else
            e = p + strlen(p);
        if ((eq = strstr(p, " = ")) == NULL)
            continue;
        *eq = 0;
        for (i = 0; i < nkinds && !same(kinds[i].ext, p); i++)
            ;
        if (i == nkinds) {
            kind_of(p);
            continue;
        }
        k = &kinds[i];
        set = 0;
        if (glos_setting_get("open", k->ext, v, sizeof v, &set) != 0 || !set)
            continue;
        if (!kind_changed(k)) {
            free(k->now);
            k->now = dup(v);
        }
        free(k->was);
        k->was = dup(v);
    }
}

static void types_add(struct gui_widget *w, int what)
{
    char ext[16] = ".", prog[80] = "", q[96];
    struct kind *v;
    int i;
    (void)what;
    if (w->id == 2) {                           /* Change: the one chosen */
        int r = gui_list_get(types_list);
        if (r < 0)
            return;
        v = gui_list_user(types_list, r);
        snprintf(prog, sizeof prog, "%s", v->now ? v->now : "");
        snprintf(q, sizeof q, GUI_T("The program that opens %s files:"), v->ext);
        if (!gui_ask(win, GUI_T("Change"), q, prog, sizeof prog))
            return;
        free(v->now);
        v->now = dup(prog);
        types_fill();
        gui_bind_touch(bnd);
        return;
    }
    if (!gui_ask(win, GUI_T("Add"), GUI_T("The kind of file (.EXT):"), ext, sizeof ext))
        return;
    for (i = 0; ext[i]; i++)
        if (ext[i] >= 'a' && ext[i] <= 'z')
            ext[i] -= 32;
    if (ext[0] != '.' || !ext[1] || strlen(ext) > 4 || !(v = kind_of(ext))) {
        gui_message(win, GUI_T("Add"), GUI_T("A kind of file is a dot and up to three letters: .TXT"), GUI_MB_OK);
        return;
    }
    snprintf(q, sizeof q, GUI_T("The program that opens %s files:"), ext);
    snprintf(prog, sizeof prog, "%s", v->now ? v->now : "");
    if (!gui_ask(win, GUI_T("Add"), q, prog, sizeof prog))
        return;
    free(v->now);
    v->now = dup(prog);
    types_fill();
    gui_bind_touch(bnd);
}

static void types_del(struct gui_widget *w, int what)
{
    int r = gui_list_get(types_list);
    struct kind *v;
    (void)w, (void)what;
    if (r < 0)
        return;
    v = gui_list_user(types_list, r);
    free(v->now);
    v->now = NULL;
    types_fill();
    gui_bind_touch(bnd);
}

/* ---- Apply */

static struct gui_window *try_w;
static struct gui_widget *try_text;
static int try_left;

/* The question, from a resource file's text (toolkit 2, C10: its words through GUI_T as it is loaded). */
static const char try_res[] =
    "object Screen: Dialog\n"
    "  Title = \"Screen\"\n"
    "  object Box: VBox\n"
    "    Gap = 10\n"
    "    Pad = 12\n"
    "    object Says: Label\n"
    "    end\n"
    "    object Buttons: HBox\n"
    "      Pad = 0\n"
    "      object Fill: Space\n"
    "      end\n"
    "      object Keep: Button\n"
    "        Text = \"&Keep\"\n"
    "        Default = true\n"
    "        Command = 1\n"
    "      end\n"
    "      object Back: Button\n"
    "        Text = \"&Back\"\n"
    "        Cancel = true\n"
    "        Command = 2\n"
    "      end\n"
    "    end\n"
    "  end\n"
    "end\n";

static void try_say(void)
{
    char t[80];
    snprintf(t, sizeof t, GUI_T("Keep this screen? It goes back in %d second%s."), try_left, try_left == 1 ? "" : "s");
    gui_set_text(try_text, t);
}

static void try_tick(void *arg)                 /* a second gone */
{
    (void)arg;
    if (--try_left <= 0)
        gui_end_modal(try_w, GUI_CANCEL_R);
    else
        try_say();
}

static void try_command(struct gui_window *w, int id)  /* Keep (1) or Back (2) */
{
    gui_end_modal(w, id == 1 ? GUI_OK : GUI_CANCEL_R);
}

int control_try(struct gui_window *owner)
{
    char err[96];
    int r;
    if (!(try_w = gui_load_text(try_res, err, sizeof err)))
        return 0;                               /* (no question to ask: the old screen again, to be safe) */
    try_w->owner = owner;
    try_w->on_command = try_command;
    try_text = gui_named(try_w, "Says");
    try_left = TRY_SECONDS;
    try_say();
    gui_idle(try_tick, NULL, 1000);
    r = gui_modal(try_w);                       /* (which closes it: it was closed again here, after it had
                                                   been freed, since M9) */
    gui_idle(try_tick, NULL, 0);
    return r == GUI_OK;
}

static void say_value(const char *what, const char *sec, const char *key, const char *value)
{
    char t[1024];
    size_t i;
    snprintf(t, sizeof t, "%s", value ? value : "");
    for (i = 0; t[i]; i++)
        if (t[i] == '\n')
            t[i] = '|';
    if (value)
        printf("CONTROL %s [%s] %s = %s\n", what, sec, key, t);
    else
        printf("CONTROL %s [%s] %s\n", what, sec, key);
    fflush(stdout);
}

/* A value refused (its reason why, cfg's or GLOS's) where no field shows it now (another program's profile, a kind
   of file): shown (the profile chosen; its page chosen, scrolled to it, the keyboard given it: gui_reveal, the
   toolkit's since the parity plan's P1), marked with the reason (gui_error: the status bar says it while it has the
   keyboard; parity plan V4, a message box before). */
static void refuse(struct gui_widget *w, const char *ext, const char *why)
{
    char t[240];
    gui_reveal(w);
    snprintf(t, sizeof t, "%s%s%s", ext ? ext : "", ext ? ": " : "", why);
    capital(t);
    gui_error(w, t);
}

/* (M5) The modes read again after Custom Resolutions changed the monitor's list: the Screen list made again, its
   choice kept where it still is (the binder told, as by the user: pending or not as it differs from the file's),
   else the value as the file has it. */
void control_modes_changed(void)
{
    int i, j;
    for (i = 0; i < ntries; i++) {
        struct tried *t = &tries[i];
        char cur[24];
        int at = gui_value(t->c->w);
        if (t->c->kind != W_MODE)
            continue;
        snprintf(cur, sizeof cur, "%s", at >= 0 && at < nmodes ? mode_vals[at] : "");
        modes_read();
        if (!ncard)
            continue;
        modes_items(t->c->w);
        tried_items(t);
        for (j = 0; j < nmodes && strcmp(mode_vals[j], cur); j++)
            ;
        if (j < nmodes) {
            gui_set_value(t->c->w, j);
            gui_send(t->c->w, GUI_ON_SELECT);
        } else {
            gui_bind_changed(bnd, &t->v);
        }
    }
    if (!ntries)
        modes_read();
    status_display_changed();
    printf("CONTROL modes read\nCONTROL modes count=%d\n", ncard);
    fflush(stdout);
}

/* What Apply may write: each bound setting's section, key and value before (for its "CONTROL set" line). */
struct snap {
    char sec[48];
    const struct cfg_key *k;
    char *was;                          /* NULL: not in the file */
};

static int snap_add(struct snap *s, int n, const char *sec, const struct cfg_key *k)
{
    char v[1024];
    snprintf(s[n].sec, sizeof s[n].sec, "%s", sec);
    s[n].k = k;
    s[n].was = setting_now(sec, k, v, sizeof v) ? dup(v) : NULL;
    return n + 1;
}

/* The snapshot against the file now: a line for each value written. How many; *later if one takes effect later. */
static int snap_said(struct snap *s, int n, int *later)
{
    char v[1024];
    int i, said = 0, set;
    for (i = 0; i < n; i++) {
        set = setting_now(s[i].sec, s[i].k, v, sizeof v);
        if (set == (s[i].was != NULL) && (!set || !strcmp(v, s[i].was)))
            continue;
        say_value(set ? "set" : "unset", s[i].sec, s[i].k->key, set ? v : NULL);
        if (s[i].k->when > CFG_NOW)
            *later = 1;
        said++;
    }
    for (i = 0; i < n; i++)
        free(s[i].was);
    free(s);
    return said;
}

/* A profile not shown that the user changed: each of its values checked as SET will check it (the toolkit checks the
   fields shown before Apply is told). 0, or -1 with the first wrong one shown and marked. */
static int profiles_check(void)
{
    char why[200], text[1024], sec[48];
    int i, j;
    for (i = 0; i < nprogs; i++) {
        if (i == prog_at || !progs[i].form || !progs[i].changed)
            continue;
        for (j = 0; j < npkeys; j++) {
            const struct cfg_key *k = pkeys[j];
            struct gui_widget *w = progs[i].w[j];
            const char *p;
            if (k->type == CFG_CHOICE)
                continue;                       /* (a check box's or a list's: one of its words) */
            if (k->type == CFG_ENV) {
                size_t n = gui_editor_get(w, text, sizeof text - 1);
                text[n < sizeof text - 1 ? n : sizeof text - 1] = 0;
            } else {
                snprintf(text, sizeof text, "%s", gui_get_text(w));
            }
            for (p = text;;) {                  /* (a setting of lines: each) */
                char one[1024];
                size_t m = k->type == CFG_ENV ? strcspn(p, "\r\n") : strlen(p);
                snprintf(one, sizeof one, "%.*s", (int)m, p);
                if ((m || k->type != CFG_ENV) && cfg_check(k, one, why, sizeof why) != 0) {
                    snprintf(sec, sizeof sec, "program %s", progs[i].name);
                    printf("CONTROL refused [%s] %s: %s\n", sec, k->key, why);
                    fflush(stdout);
                    gui_list_set(prog_list, i);
                    prog_choose(i);
                    refuse(w, NULL, why);
                    return -1;
                }
                p += m;
                if (!*p)
                    break;
                p++;
            }
        }
    }
    return 0;
}

/* Every change checked, then set (the binder's, then the kinds of file and the profiles removed): 1 if they all
   were. */
static int apply(void)
{
    char why[200], msg[300];
    struct snap *s;
    const struct cfg_key *open = cfg_find("open", ".TXT");
    int i, j, n = 0, later = 0, ns = 0;
    struct tried *t1 = NULL;
    for (i = 0; i < nkinds; i++) {              /* the kinds of file: no field shows them (refused: the list marked) */
        if (!kind_changed(&kinds[i]) || !kinds[i].now)
            continue;
        if (cfg_check(open, kinds[i].now, why, sizeof why) != 0) {
            printf("CONTROL refused [open] %s: %s\n", kinds[i].ext, why);
            fflush(stdout);
            refuse(types_list, kinds[i].ext, why);
            return 0;
        }
    }
    if (profiles_check() != 0)
        return 0;
    if (!(s = malloc((size_t)(nctl + nprogs * npkeys + 1) * sizeof *s)))
        return 0;
    for (i = 0; i < nctl; i++)
        if (ctls[i].page != prog_page && !tried(ctls[i].k))
            ns = snap_add(s, ns, ctls[i].k->section, ctls[i].k);
    for (i = 0; i < nprogs; i++)
        for (j = 0; progs[i].form && j < npkeys; j++) {
            char sec[48];
            snprintf(sec, sizeof sec, "program %s", progs[i].name);
            ns = snap_add(s, ns, sec, pkeys[j]);
        }
    for (i = 0; i < ntries; i++)
        tries[i].written = 0;
    if (gui_bind_apply(bnd) != 0) {             /* (a wrong value revealed and marked; or GLOS refused one, marked:
                                                   what was written meanwhile said) */
        snap_said(s, ns, &later);
        mirrors_sync();
        return 0;
    }
    n += snap_said(s, ns, &later);
    for (i = 0; i < ntries; i++)                /* (the binder wrote them last: said, and tried below) */
        if (tries[i].written) {
            char v[64];
            setting_now(tries[i].c->k->section, tries[i].c->k, v, sizeof v);
            say_value("set", tries[i].c->k->section, tries[i].c->k->key, v);
            n++;
            if (tries[i].when > CFG_NOW)
                later = 1;
            else if (!t1)
                t1 = &tries[i];
        }
    for (i = 0; i < nkinds; i++) {              /* the kinds of file */
        unsigned when = 0;
        if (!kind_changed(&kinds[i]))
            continue;
        why[0] = 0;
        if (glos_setting_set("open", kinds[i].ext, kinds[i].now, &when, why, sizeof why) != 0) {
            printf("CONTROL not set [open] %s: %s\n", kinds[i].ext, why);
            fflush(stdout);
            if (why[0])
                snprintf(msg, sizeof msg, GUI_T("GLOS refused it: %s"), why);
            else
                snprintf(msg, sizeof msg, "%s", GUI_T("GLOS refused it"));
            refuse(types_list, kinds[i].ext, msg);
            gui_bind_touch(bnd);
            return 0;
        }
        say_value(kinds[i].now ? "set" : "unset", "open", kinds[i].ext, kinds[i].now);
        free(kinds[i].was);
        kinds[i].was = dup(kinds[i].now);
        n++;
    }
    for (i = 0; i < ngone; i++) {               /* the profiles removed: every key they have taken out of the file */
        char sec[48], v[1024];
        snprintf(sec, sizeof sec, "program %s", gone[i]);
        for (j = 0; j < npkeys; j++) {
            if (!setting_now(sec, pkeys[j], v, sizeof v))
                continue;
            if (glos_setting_set(sec, pkeys[j]->key, NULL, NULL, why, sizeof why) == 0) {
                say_value("unset", sec, pkeys[j]->key, NULL);
                n++;
                if (pkeys[j]->when > CFG_NOW)
                    later = 1;
            }
        }
    }
    ngone = 0;
    for (i = 0; i < nprogs; i++)
        progs[i].changed = 0;
    if (t1) {                                   /* the screen, tried */
        char v[64];
        setting_now(t1->c->k->section, t1->c->k, v, sizeof v);
        if (strcmp(v, "none")) {
            if (control_try(win)) {
                for (j = 0; j < ntries; j++)
                    if (tries[j].written && tries[j].when <= CFG_NOW) {
                        setting_now(tries[j].c->k->section, tries[j].c->k, v, sizeof v);
                        printf("CONTROL %s kept %s\n", tries[j].c->kind == W_MODE ? "mode" : tries[j].c->k->key, v);
                    }
            } else {                            /* as it was before, again */
                for (j = ntries - 1; j >= 0; j--) {
                    struct tried *t = &tries[j];
                    if (!t->written || t->when > CFG_NOW)
                        continue;
                    glos_setting_set(t->c->k->section, t->c->k->key, t->was_set ? t->was : NULL, 0, why, sizeof why);
                    gui_bind_changed(bnd, &t->v);
                    setting_now(t->c->k->section, t->c->k, v, sizeof v);
                    printf("CONTROL %s back %s\n", t->c->kind == W_MODE ? "mode" : t->c->k->key, v);
                }
            }
            fflush(stdout);
        }
    }
    mirrors_sync();
    gui_set_text(status, !n       ? GUI_T("Nothing was changed.")
                         : later ? GUI_T("Applied. Some changes take effect later (see each one).")
                                 : GUI_T("Applied."));
    return 1;
}

static void on_button(struct gui_widget *w, int what)
{
    (void)what;
    if (w->id == GUI_OK) {
        if (apply())
            gui_quit(0);
    } else if (w->id == GUI_CANCEL_R) {
        gui_bind_revert(bnd);                   /* (nothing set) */
        gui_quit(0);
    } else {
        apply();
    }
}

/* ---- what the other pages show of a setting, following its widget: told as the user changes one (ctl_on), as the
   binder shows one changed elsewhere (GLOS_EV_SETTING), and after Apply. Each compares with what it showed last. */

static void mirrors_sync(void)
{
    look_sync(0);                               /* (the desktop's picture: look.c) */
    status_settings_sync();                     /* (the services' list, the time zone's place, the saver: status.c) */
    devices_sync();                             /* (the chosen device's state: devices.c) */
}

/* (2026-12-18) The page shown: the lists of its settings that name a card made again from the cards GLOS lists now
   (cards.c; read as a page is shown, not polled). */
static void cards_shown(void)
{
    int i, p = gui_tabs_get(tabs);
    for (i = 0; i < nctl; i++)
        if (ctls[i].page == p && cards_setting(ctls[i].k))
            cards_fill(ctls[i].w, ctls[i].k, 1);
}

static void tabs_on(struct gui_widget *w, int what)    /* (another page: the saver runs small on its own alone; the
                                                   cards read for its settings that name one; the clock told) */
{
    (void)w;
    if (what == GUI_ON_SELECT) {
        status_settings_sync();
        status_page_shown();
        cards_shown();
    }
}

static void events(const struct glos_ev *ev)   /* (after the binder's: it has shown the setting where it may) */
{
    const struct glos_ev_setting *st = (const struct glos_ev_setting *)ev;
    if (ev->kind != GLOS_EV_SETTING)
        return;
    if (same(st->section, "display") && (same(st->key, "mode") || same(st->key, "refresh")))
        tried_again();
    if (same(st->section, "open")) {
        kinds_read();
        types_fill();
    }
    mirrors_sync();
}

/* The machine's own state, read again (the network once a second, the card and the devices every two, the pads ten
   times): none of it a setting. */
static void machine_poll(void *arg)
{
    (void)arg;
    status_poll();
    devices_poll();
}

/* ---- the window */

static void read_file(void)
{
    char buf[2048], *p, *e;
    int n, i;
    buf[0] = 0;
    n = glos_setting_sections(buf, sizeof buf);
    if (n != 0 && n != GLOS_E_ROOM)
        buf[0] = 0;
    for (p = buf; *p; p = e) {
        e = strchr(p, '\n');
        if (e)
            *e++ = 0;
        else
            e = p + strlen(p);
        if (!strncmp(p, "program ", 8) && nprogs < MAXPROG) {
            for (i = 0; i < nprogs && !same(progs[i].name, p + 8); i++)
                ;
            if (i == nprogs)
                snprintf(progs[nprogs++].name, sizeof progs[0].name, "%s", p + 8);
        }
    }
    kinds_read();
}

int main(int argc, char **argv)
{
    static const char *const heads[2] = { GUI_N("Kind"), GUI_N("Opened by") };
    static const int widths[2] = { 70, 200 };
    struct gui_widget *box, *page = NULL, *form, *row, *left, *b, *side = NULL;
    struct ctl *wall = NULL, *style = NULL, *begin = NULL, *begin_off = NULL, *colour = NULL, *saver, *run, *zone, *devoff;
    int s, i, p;
    if (gui_init(argc, argv) != 0) {
        printf("CONTROL no GLOS\n");
        return 1;
    }
    modes_read();
    win = gui_window(GUI_T("Control Panel"), 600, 440, 0); /* (as large as 640x480 allows) */
    gui_window_icon(win, "app-control");
    win->on_key = on_key;
    help_about.size = sizeof help_about;        /* (a menu bar for the toolkit's Help menu alone: parity plan S7) */
    help_about.name = GUI_T("Control Panel");
    help_about.description = GUI_T("GLOS's settings, a page for each part of it: the screen, sound, the network, the "
                                   "desktop, programs, devices, updates; each change taking effect when it says.");
    help_about.copyright = GUI_T(GLOS_ABOUT_COPYRIGHT);
    help_about.licence = GUI_T(GLOS_ABOUT_LICENCE);
    help_about.credits = help_credits;
    gui_help_menu(gui_menubar(win), &help_about);
    bnd = gui_binder(win, 0);                   /* (written by Apply, OK) */
    box = gui_vbox(win->root, 6, 8);
    gui_grow(box, 1);
    row = gui_hbox(box, 6, 0);
    gui_label(row, GUI_T("Find a setting (Ctrl+F):"));
    find = gui_field(row, 24);
    gui_on(find, find_on, 0);
    tabs = gui_tabs(box);
    gui_tabs_style(tabs, GUI_TABS_LIST);        /* (the pages' names down the left: phase D) */
    gui_grow(tabs, 1);
    for (i = 0; i < cfg_schema_n; i++)
        if (!strcmp(cfg_schema[i].section, "program") && npkeys < MAXPKEY)
            pkeys[npkeys++] = &cfg_schema[i];
    for (s = 0; cfg_sections[s]; s++) {
        const char *sec = cfg_sections[s];
        if (titles[s] && npages < MAXPAGE) {    /* (a section with none: on this page too) */
            page = gui_tab(tabs, GUI_T(titles[s]));
            gui_tabs_icon(tabs, npages, gui_icon(page_icons[s], 0));
            page_title[npages++] = titles[s];
        }
        p = npages - 1;
        if (!strcmp(sec, "open")) {
            gui_label(page, GUI_T("Kinds of file, and the program the file manager opens each with:"));
            types_list = gui_list(page, 2, heads, widths);
            gui_grow(types_list, 1);
            row = gui_hbox(page, 6, 0);
            gui_space(row, 0, 0);
            gui_button(row, GUI_T("&Add..."), types_add, 1);
            gui_button(row, GUI_T("&Change..."), types_add, 2);
            gui_button(row, GUI_T("&Remove"), types_del, 3);
            continue;
        }
        if (!strcmp(sec, "program")) {
            prog_page = p;
            row = gui_hbox(page, 10, 0);
            gui_grow(row, 1);
            left = gui_vbox(row, 4, 0);
            gui_label(left, GUI_T("Pro&grams:"));
            prog_list = gui_list(left, 1, NULL, NULL);
            gui_size(prog_list, 130, 0);
            gui_grow(prog_list, 1);
            gui_on(prog_list, prog_select, 0);
            b = gui_hbox(left, 6, 0);
            gui_button(b, GUI_T("&New..."), prog_new, 0);
            prog_remove = gui_button(b, GUI_T("&Remove"), prog_del, 0);
            prog_box = gui_scroll(row);         /* (more rows than a 640x480 page: it scrolls, M10; a form a profile in
                                                   it, one shown) */
            form = prog_none = gui_form(prog_box);
            gui_grow(form, 1);
        } else if (!strcmp(sec, "desktop")) {   /* its settings, and the desktop's look beside them (look.c); (more
                                                   rows than a 640x480 page: they scroll, the focus kept in view) */
            row = gui_hbox(page, 10, 0);
            gui_grow(row, 1);
            form = gui_form(gui_scroll(row));
            gui_grow(form, 1);
            side = gui_vbox(row, 6, 0);
        } else if (!strcmp(sec, "display")) {   /* (its settings and lines past a 640x480 page: it scrolls, the
                                                   focus kept in view; display modes M9) */
            page = gui_scroll(page);
            form = gui_form(page);
        } else if (page_shared(s)) {            /* (a page of several sections: each in a group, its heading over it) */
            form = gui_form(gui_group(page, head_of(sec)));
        } else {
            form = gui_form(page);
        }
        field_chars = side && !strcmp(sec, "desktop") ? 20 : 30;        /* (the look takes room beside that page's) */
        saver = run = zone = devoff = NULL;
        for (i = 0; i < cfg_schema_n; i++)
            if (!strcmp(cfg_schema[i].section, sec) && nctl < MAXCTL) {
                struct ctl *c = ctl_add(form, &cfg_schema[i], p);
                if (!strcmp(sec, "saver") && !strcmp(c->k->key, "saver"))
                    saver = c;
                if (!strcmp(sec, "services") && !strcmp(c->k->key, "run"))
                    run = c;
                if (!strcmp(sec, "devices") && !strcmp(c->k->key, "off"))
                    devoff = c;
                if (!strcmp(sec, "time") && !strcmp(c->k->key, "zone"))
                    zone = c;
                if (!strcmp(sec, "desktop") && !strcmp(c->k->key, "wallpaper"))
                    wall = c;
                if (!strcmp(sec, "desktop") && !strcmp(c->k->key, "wallpaper_style"))
                    style = c;
                if (!strcmp(sec, "desktop") && !strcmp(c->k->key, "start"))
                    begin = c;
                if (!strcmp(sec, "desktop") && !strcmp(c->k->key, "start_off"))
                    begin_off = c;
                if (!strcmp(sec, "desktop") && !strcmp(c->k->key, "colour"))
                    colour = c;
            }
        if (!strcmp(sec, "net"))
            status_add_net(page);               /* (how the network is now, under its settings: status.c) */
        if (!strcmp(sec, "joystick"))
            status_add_pads(page);              /* (the pads as they are, for a test) */
        if (!strcmp(sec, "input"))
            status_add_input(page);             /* (a field and a place to try the keys and the mouse) */
        if (!strcmp(sec, "sound"))
            status_add_sound(page);             /* (two notes, to hear that there is sound) */
        if (!strcmp(sec, "display"))
            status_add_display(win, page);      /* (the card, its memory, the mode now, the monitor: M5) */
        if (zone)
            status_add_zone(page, zone->w);     /* (the time zone chosen by place) */
        if (!strcmp(sec, "time"))
            status_add_time(tabs, p, page);     /* (the clock now, set by hand, the server asked) */
        if (run)
            status_add_services(win, page, run->w);     /* (its programs as a list, Add... and Remove) */
        if (devoff)
            devices_add(win, page, devoff->w, argv[0]); /* (every device, what serves it; Turn off: devices.c) */
        if (saver)
            status_add_saver(tabs, p, page, saver->w, saver->choice, argv[0]);  /* (the saver chosen, running small) */
        if (!strcmp(sec, "update") && form)
            status_add_update(tabs, p, form->parent);   /* (the update staged, Restart now; or the last one's end) */
        if (!strcmp(sec, "report") && form)
            status_add_report(form->parent);    /* (Send a Report..., in the Crash reports group: REPORTS.EXE) */
    }
    if (side && wall && style)
        look_add(side, win, wall->w, style->w, style->choice, begin ? begin->w : NULL, begin_off ? begin_off->w : NULL,
                 colour ? colour->w : NULL, argv[0]);
    /* A last page that is not one of GLOS.CFG's: the secrets store (status.c). */
    status_add_secrets(gui_tab(tabs, GUI_T("Secrets")));
    gui_tabs_icon(tabs, npages, gui_icon("lock", 0));     /* (the page just added: after cfg_sections' own) */
    help = gui_label(box, "");
    gui_label_fit(help, 9);                     /* (a setting's description wider than the window: a step smaller, to
                                                   the small size's 9 pixels, then cut with "...": 2026-12-20, it was cut
                                                   mid-word at the window's edge) */
    when_label = gui_label(box, "");
    row = gui_hbox(box, 6, 0);
    gui_space(row, 0, 0);
    gui_button(row, GUI_T("OK"), on_button, GUI_OK)->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), on_button, GUI_CANCEL_R)->flags |= GUI_CANCEL;
    apply_button = gui_button(row, GUI_T("A&pply"), on_button, 3);
    apply_button->flags |= GUI_CHECKS;          /* (OK, the default, checks anyway) */
    status = gui_status(win);

    /* Each page's widget bound to its setting (shown as the file has it: gui_bind_setting), the tried ones last (the
       binder writes in the order bound); Apply usable only while something is changed. */
    for (i = 0; i < nctl; i++)
        if (ctls[i].page != prog_page && !tried(ctls[i].k)) {
            if (gui_bind_setting(bnd, ctls[i].w, ctls[i].k->section, ctls[i].k->key) != 0)
                fprintf(stderr, "CONTROL unbound [%s] %s\n", ctls[i].k->section, ctls[i].k->key);
            gui_on(ctls[i].w, ctl_on, 0);
        }
    for (i = 0; i < nctl; i++)
        if (ctls[i].page != prog_page && tried(ctls[i].k)) {
            tried_bind(&ctls[i]);
            gui_on(ctls[i].w, ctl_on, 0);
        }
    gui_bind_enable(bnd, apply_button);
    read_file();
    look_loaded();                              /* (a program in both start fields: start's alone) */
    prog_none_show();
    prog_fill();
    if (nprogs)
        gui_list_set(prog_list, 0);
    prog_choose(nprogs ? 0 : -1);
    types_fill();
    p = gui_tabs_get(tabs);
    gui_on(tabs, tabs_on, 0);
    for (s = 0; argc > 1 && cfg_sections[s]; s++)  /* CONTROL SECTION: at that page (the task bar's clock: time) */
        if (!strcasecmp(argv[1], cfg_sections[s]))
            gui_tabs_set(tabs, page_of(s));
    if (argc > 1 && !strcasecmp(argv[1], "secrets"))    /* (the page after the sections') */
        gui_tabs_set(tabs, npages);
    if (gui_tabs_get(tabs) == p)
        cards_shown();                          /* (the first page, shown with no change of page told: its cards) */
    win->on_focus = help_show;
    gui_on_event(events);
    glos_setting_watch("open", 1);             /* (the kinds of file: no widget's, so not the binder's to watch) */
    look_sync(1);
    mirrors_sync();
    gui_show(win, 1);
    gui_idle(machine_poll, NULL, 100);
    printf("CONTROL start\n");
    fflush(stdout);
    gui_run();
    printf("CONTROL end\n");
    return 0;
}
