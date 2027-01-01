/* GLOS's toolkit (PRD D49, §10.6; docs/gui.md): widgets for GLOS apps, on
 * the 2D library (glos/gfx.h) and the API (2.0: glos/api.h, through libglos's glos/glos.h), in sdk/gui.
 *
 * Retained: a window holds a tree of widgets, each of which keeps its own
 * state and draws itself when asked. A change marks the widget's rectangle
 * damaged; when the app next waits for events, what is damaged is drawn
 * again, in the window's own pixels, and shown (GLOS_FN_PRESENT). Nothing is
 * drawn that didn't change: the window manager keeps the pixels (M6).
 *
 * Every widget lies in its window's client area, its rectangle in the
 * window's coordinates. Containers (boxes, forms, tabs, groups, a scrolling
 * area) place their children; the rest are leaves. A window's layout is done
 * again when something asks for it (gui_relayout) and before it is drawn.
 *
 * The keyboard first (PRD D34): Tab and Shift-Tab move the focus through the
 * widgets that take it, in the order they were made; "&" before a letter in
 * a label, button or menu marks Alt and that letter (it is drawn underlined);
 * F10 goes to the menu bar; Enter presses the window's default button and
 * Esc its cancel button.
 *
 * Text is UTF-8 everywhere; the fonts have Latin-1 and Latin Extended-A,
 * Greek, Cyrillic and common signs (M10; docs/gui.md §1.10). DOS's names are
 * bytes in its code page: gui_dos_text and gui_text_dos convert.
 *
 * The same code builds for the host (tests/host/glosshim.c in place of
 * libglos), where the tests drive it and keep its pictures. */
#ifndef GLOS_GUI_H
#define GLOS_GUI_H
#include "glos/glos.h"
#include "glos/gfx.h"
#ifdef __cplusplus
extern "C" {
#endif

/* ---- the look: the theme's colours, by what they are for (toolkit 2, docs/v1/toolkit-2.md 5; API 2.0's THEME).
   gui_theme is the theme in force: read at gui_init and again when it changes (everything is then laid out and
   drawn again; an app that draws for itself is told by GLOS_EV_THEME through gui_on_event). Before gui_init, and
   under a GLOS with no themes, it is Slate's colours (PRD D7; Slate itself went with the 2026-12-12 overhaul). Every widget and every app draws with these and never with
   a colour of its own: the built-in themes' colours are all of the 8-bit palette's cube, so a window is the same
   picture at every depth. */
extern struct glos_theme gui_theme;
/* (parity plan S1, "styles" below) While the toolkit draws, measures, lays out or sends an event to a widget with a
   style, gui_theme holds the style's look (a scope), and the theme's again after: a canvas's draw function sees the
   look of its widget. The app's `on` functions, gui_step and gui_modal see the theme's own. So gui_theme is read on
   the window's thread only: other threads (a task drawing a picture) read gui_theme_base(), the theme's look always
   (a whole read while the theme may change under glos_libc_lock(), which the toolkit writes it under). */
const struct glos_theme *gui_theme_base(void);  /* (new function) */
#define GUI_ROLE(role) (gui_theme.colour[role])
#define GUI_FACE        GUI_ROLE(GLOS_ROLE_FACE)        /* a window's background, buttons ... */
#define GUI_TEXT        GUI_ROLE(GLOS_ROLE_FACE_TEXT)   /* ... and text on it */
#define GUI_FIELD       GUI_ROLE(GLOS_ROLE_FIELD)       /* where the user types or chooses: fields, lists, menus ... */
#define GUI_FIELD_TEXT  GUI_ROLE(GLOS_ROLE_FIELD_TEXT)  /* ... and text there */
#define GUI_LINE        GUI_ROLE(GLOS_ROLE_LINE)        /* outlines and rules (text has its own roles) */
#define GUI_DIM         GUI_ROLE(GLOS_ROLE_DIM)         /* what can't be used now; a pressed button */
#define GUI_SHADE       GUI_ROLE(GLOS_ROLE_SHADE)       /* scroll bars' troughs, a slider's track */
#define GUI_DARK        GUI_ROLE(GLOS_ROLE_DARK)        /* strong fills: headers (text on it: GUI_CHOSEN_TEXT) */
#define GUI_CHOSEN      GUI_ROLE(GLOS_ROLE_CHOSEN)      /* what is chosen: its ground ... */
#define GUI_CHOSEN_TEXT GUI_ROLE(GLOS_ROLE_CHOSEN_TEXT) /* ... and its text */
#define GUI_MARK        GUI_ROLE(GLOS_ROLE_MARK)        /* the accent (D7's one colour) ... */
#define GUI_MARK_TEXT   GUI_ROLE(GLOS_ROLE_MARK_TEXT)   /* ... and text on it */
#define GUI_LINK        GUI_ROLE(GLOS_ROLE_LINK)        /* a link's text, on a field */

/* The UI's face, the UI's bold and the mono face. From gui_init on each points at the same object for the program's
   life (never assign them); what changes is the object's contents: the theme's text size and face (a mono theme,
   Terminal: gui_font and gui_bold are the mono font), and while a styled widget is drawn, measured or sent an event,
   its style's face and size. A widget or an app that keeps one of the pointers (gui_label_style(w, gui_bold, ...))
   keeps "the UI's font" and follows every change. For a font of a given face and size that doesn't follow:
   gui_font_get. */
extern const struct gfx_font *gui_font, *gui_bold, *gui_mono;

/* ---- what a widget is sent */
enum {
    GUI_EV_KEY = 1,                     /* a key went down: key, ch, mods (the focus's) */
    GUI_EV_PRESS,                       /* a button went down on it: x, y, button, clicks */
    GUI_EV_RELEASE,                     /* ... and up (to the widget it went down on) */
    GUI_EV_MOVE,                        /* the pointer moved over it, or anywhere while a button pressed on it is down */
    GUI_EV_LEAVE,                       /* the pointer left it */
    GUI_EV_FOCUS,                       /* it has the keyboard */
    GUI_EV_BLUR,                        /* ... and no longer */
    GUI_EV_TIMER,                       /* its timer (gui_timer) */
    GUI_EV_WHEEL,                       /* the mouse's wheel turned over it: x, y, wheel (to it, then its parents
                                           until one takes it; a scroll bar's widget scrolls) */
    GUI_EV_DRAG,                        /* (toolkit 2) a drag is over it, a drop target: x, y, key the effects
                                           allowed (a list shows where a drop would go) */
    GUI_EV_DRAG_LEAVE,                  /* ... and left it */
    GUI_EV_DROP                         /* ... was dropped on it: x, y; the class sets ch to the place it goes (a
                                           list's row; -1: the whole widget) */
};

struct gui_ev {
    int type;
    int x, y;                           /* the pointer, in the window's coordinates */
    unsigned buttons;                   /* the buttons down now (1 left, 2 right, 4 middle) */
    unsigned button;                    /* PRESS, RELEASE: the one that changed */
    unsigned clicks;                    /* PRESS: 1, or 2 for the second of a double click */
    unsigned key, ch, mods;             /* KEY: as GLOS's key event has them */
    unsigned time;                      /* milliseconds (glos_ticks) */
    int wheel;                          /* WHEEL: notches, positive away from the user (up) */
    unsigned repeat;                    /* KEY: 1 if the keyboard repeated a key that is held (GLOS's key event's
                                           repeat): a piano's key or a game's sees one press (2026-12-20) */
};

/* Keys (GLOS's key codes: set 1 make codes, 100h added for an E0 prefix). */
#define GUI_K_ESC    0x01
#define GUI_K_BACK   0x0E
#define GUI_K_TAB    0x0F
#define GUI_K_ENTER  0x1C
#define GUI_K_SPACE  0x39
#define GUI_K_F1     0x3B
#define GUI_K_F4     0x3E
#define GUI_K_F10    0x44
#define GUI_K_MENU   0x15D              /* the Menu key (a context menu, as Shift+F10) */
#define GUI_K_KPENTER 0x11C
#define GUI_K_HOME   0x147
#define GUI_K_UP     0x148
#define GUI_K_PGUP   0x149
#define GUI_K_LEFT   0x14B
#define GUI_K_RIGHT  0x14D
#define GUI_K_END    0x14F
#define GUI_K_DOWN   0x150
#define GUI_K_PGDN   0x151
#define GUI_K_INS    0x152
#define GUI_K_DEL    0x153

/* What a widget tells the app (its `on` function's `what`). */
enum {
    GUI_ON_CLICK = 1,                   /* a button was pressed (by the mouse, Space, Enter or its letter) */
    GUI_ON_CHANGE,                      /* its value changed (a check box, a field's text, a slider) */
    GUI_ON_SELECT,                      /* what is chosen in it changed (a list, a tree, tabs, a choice) */
    GUI_ON_ACTIVATE,                    /* an item was opened (Enter, a double click); a field's Enter */
    GUI_ON_SORT,                        /* a virtual list's column head was pressed: the app sorts (gui_vlist_sort) */
    GUI_ON_CONTEXT,                     /* its context menu is about to open (gui_context): the app may change the
                                           menu for what is chosen there */
    GUI_ON_CLOSE,                       /* a page's close was asked (tabs with GUI_TABS_CLOSE: gui_tabs_closing) */
    GUI_ON_MOVE,                        /* a page was moved along the tabs (GUI_TABS_MOVE): the pages' order is new */
    GUI_ON_NEW,                         /* the tabs' "+" was pressed (GUI_TABS_NEW): the app adds a page */
    GUI_ON_DROP                         /* a title was dragged out of the tabs' strip and let go (GUI_TABS_DRAG:
                                           gui_tabs_dropped) */
};

struct gui_widget;
struct gui_window;
struct gui_ext;                         /* (opaque, docs/v1/shared-toolkit-plan.md 5.4: the toolkit's own record,
                                           sdk/gui/guiint.h, gui_widget's ext) */

struct gui_class {
    const char *name;
    unsigned flags;                     /* GUI_C_ */
    void (*draw)(struct gui_widget *w, struct gfx_surface *s);  /* within w->r, s already clipped there */
    int (*event)(struct gui_widget *w, struct gui_ev *e);       /* 1: taken */
    void (*measure)(struct gui_widget *w, int *pw, int *ph);    /* the size it would like */
    void (*layout)(struct gui_widget *w);                       /* its children placed in w->r */
    void (*destroy)(struct gui_widget *w);                      /* its own memory (not the widget's) */
};
#define GUI_C_FOCUS 1                   /* it takes the keyboard (in Tab's order) */

/* Widget flags. */
#define GUI_HIDDEN   0x01
#define GUI_DISABLED 0x02
#define GUI_DEFAULT  0x04               /* a button: Enter in its window */
#define GUI_CANCEL   0x08               /* a button: Esc in its window */
#define GUI_NOTAB    0x10               /* not in Tab's order (it may still take the focus from the mouse) */
#define GUI_CHECKS   0x20               /* (parity plan V3) a button: its window's checks (gui_set_check) run before it
                                           is acted on, as a default button's do; a cancel button's never */

struct gui_widget {
    const struct gui_class *cls;
    struct gui_window *win;
    struct gui_widget *parent, *first, *last, *next, *prev;
    struct gfx_rect r;                  /* in the window's client area */
    unsigned flags;
    int pw, ph;                         /* its size as set (0: as measured) */
    int grow;                           /* its share of what a box has to spare, along the box */
    int id;                             /* the app's */
    void (*on)(struct gui_widget *w, int what);
    void *user;                         /* the app's */
    char *text;                         /* its label (malloc'd), if it has one */
    char *tip;                          /* its tooltip (gui_tip), or NULL */
    struct gui_menu *context;           /* its context menu (gui_context), or NULL: its parent's */
    unsigned mnemonic;                  /* the letter after "&" in it (lower case), or 0 */
    void *dnd;                          /* (toolkit 2) its drag and drop, if it has any (dnd.c) */
    char *name;                         /* (toolkit 2) its name (gui_set_name, a resource file's), or NULL */
    int cmd;                            /* (toolkit 2) a command: pressed, with no function of its own, its window's
                                           on_command is told it */
    int (*keys)(struct gui_widget *w, struct gui_ev *e);        /* (phase F) the app's, asked before the widget for
                                           each key it would have (gui_keys): 1: taken */
    struct gui_ext *ext;                /* (the toolkit's; the first spare word, docs/v1/toolkit-parity-plan.md's
                                           shared ground) the toolkit's own record of what few widgets have (a style,
                                           a check, a binding), made when one is first wanted and freed with the
                                           widget; NULL: none. Not the app's to read or set */
    unsigned spare[7];                  /* (the shared toolkit, docs/v1/shared-toolkit-plan.md 5.4) 0: room for the
                                           fields a later toolkit adds, taken from the front, so that an app's own
                                           widget class (gui_new), its fields after these, keeps its layout */
};

/* ---- windows */
#define GUI_W_FIXED   1                 /* GLOS_WIN_FIXED */
#define GUI_W_POPUP   2                 /* a pop-up (menus): bare, above the others; on_popdown when a press elsewhere
                                           takes the keyboard from it. One with on_key set is a panel of widgets
                                           (the Start menu) and has a window's keys: Tab, Alt and a letter, on_key */
#define GUI_W_DIALOG  4                 /* fixed, and sized to what it holds */
#define GUI_W_DESKTOP 8                 /* GLOS_WIN_DESKTOP: under every window, the whole desktop */
#define GUI_W_BARE    16                /* GLOS_WIN_BARE */
#define GUI_W_TOOL    32                /* a tool window (GLOS_WK_TOOL): framed, in front of its owner (set
                                           w->owner before it is shown), no button of its own: a floating pane */
#define GUI_W_CHILD   64                /* (parity plan M2) an MDI child (gui_mdi_child's, never given to
                                           gui_window): the toolkit's own window inside an MDI area, framed and drawn
                                           into its parent's pixels; it has no GLOS window (id 0) */

struct gui_menubar;
struct gui_cmd;
struct gui_mdi;                         /* (opaque, docs/v1/shared-toolkit-plan.md 5.4: gui_window's mdi, the
                                           toolkit's own record of an MDI child or of an MDI parent's area) */

struct gui_window {
    struct gui_window *next;
    struct gui_window *owner;           /* a pop-up's or a dialog's */
    struct gui_window *modal_prev;      /* (while it is the modal window without gui_modal: the one before it) */
    unsigned id;                        /* GLOS's: the window's handle */
    char icon[24];                      /* its own picture's name (gui_window_icon), given to GLOS's window when
                                           that is made */
    unsigned flags;                     /* GUI_W_ */
    struct {                            /* as it was asked for: where, GLOS_WF_ANYWHERE or not, its title */
        int x, y;
        unsigned flags;
        char title[64];
    } gw;
    struct glos_pixels px;              /* where its pixels are (after it is made, and after every change of size) */
    struct gfx_surface s;               /* the window's pixels (found again before each use: glos_ptr) */
    struct gfx_surface back;            /* drawn here first, then copied in whole: the composer never sees half */
    void *back_mem;
    int w, h;                           /* the client area */
    int active;                         /* it has the keyboard */
    struct gui_widget *root;            /* a vertical box the size of the client area */
    struct gui_widget *focus, *capture, *hover;
    struct gui_menubar *menubar;
    struct gui_widget *toolbar;         /* its toolbar (gui_toolbar), or NULL */
    struct gfx_region dirty;
    int relayout, shown, closing;
    int result;                         /* a modal window's answer (gui_modal) */
    void (*on_close)(struct gui_window *w);     /* the user asked for it to close (NULL: it closes) */
    void (*on_command)(struct gui_window *w, int id);   /* a menu item, a toolbar's button or a shortcut */
    void (*on_update)(struct gui_window *w);    /* which commands can be used now? (gui_command_enable, _check):
                                                   asked before a menu opens, before a shortcut is looked up and
                                                   before a toolbar is drawn */
    struct gui_cmd *cmds;                       /* its commands (gui_command) */
    int ncmds;
    void (*on_resize)(struct gui_window *w);
    int (*on_key)(struct gui_window *w, struct gui_ev *e);      /* keys no widget took: 1 taken */
    void (*on_popdown)(struct gui_window *w);   /* a pop-up lost the keyboard (a press elsewhere) */
    void *user;
    unsigned last_press_time;
    int last_press_x, last_press_y;
    unsigned last_press_button;
    void (*on_key_up)(struct gui_window *w, struct gui_ev *e);  /* (2026-11-26) a key let go of, in the order of
                                                   the events (no widget has it): for an app that wants keys held
                                                   together as the events had them, not as the keyboard is now
                                                   (MIDI Studio's chords); 0: none */
    int steps[4];                       /* (2.18) gui_window_steps': base_w, base_h, step_w, step_h */
    int grip;                           /* (2026-12-14) its size grip is drawn: resizable, and as the user left it
                                           (not maximised, snapped to a half or full screen) */
    int grip_ptr;                       /* (the pointer's shape is the grip's) */
    struct gui_mdi *mdi;                /* (parity plan M2; the toolkit's, at the end: 5.4's rule) an MDI child's
                                           record (GUI_W_CHILD), or an MDI parent's, its area's; NULL: neither. Not
                                           the app's to read or set */
    void (*on_focus)(struct gui_window *w, struct gui_widget *to);     /* (parity plan B4; at the end: 5.4's rule)
                                           the keyboard moved to `to` in w (Tab, a press, a letter, gui_focus,
                                           gui_reveal): what says what the focused widget does follows it without
                                           polling (the Control Panel's line under its pages); NULL: not told */
    int modified;                       /* (API 2.40; at the end: 5.4's rule) 1 while its document has changes not
                                           saved: gui_window_modified's to set (it tells GLOS), the app's to read */
    int (*on_save)(struct gui_window *w);       /* (2.40; at the end) gui_window_on_save's: its document saved when
                                           the user says Save as GLOS ends (NULL: no Save offered) */
    unsigned nav;                       /* (the dashboard plan's 8.1, 8.2; at the end: 5.4's rule) gui_window_spatial's
                                           and gui_pads' bits. Not the app's to set */
};

int gui_init(int argc, char **argv);    /* the app (glos_init): 0, or -1 without GLOS (an app on the shared toolkit,
                                           libguis.a: also when GLOS's GUI.SHL couldn't be mapped, the stub's line said
                                           and posted; called before anything else of the toolkit: docs/gui.md
                                           §1.15) */
struct gui_window *gui_window(const char *title, int w, int h, unsigned flags);       /* hidden */
struct gui_window *gui_window_at(const char *title, int x, int y, int w, int h, unsigned flags);
void gui_show(struct gui_window *w, int on);
void gui_close(struct gui_window *w);   /* gone, with its widgets */
void gui_close_later(struct gui_window *w);     /* ... once the event being handled is done */
void gui_title(struct gui_window *w, const char *title);
void gui_resize(struct gui_window *w, int cw, int ch);
/* (API 2.18) The user sizes it in steps: its client area base + n * step wide and high (a terminal's characters),
   the size in steps shown as it is sized. Steps 0: any size. Kept for GLOS's window if that isn't made yet. */
void gui_window_steps(struct gui_window *w, int base_w, int base_h, int step_w, int step_h);
void gui_fit(struct gui_window *w);     /* the size its widgets want */
int gui_origin(struct gui_window *w, int *x, int *y);  /* the client area's corner on the screen */
void gui_screen_size(int *w, int *h);

/* ---- the loop */
void gui_run(void);                     /* events until gui_quit() or every window is gone */
void gui_quit(int code);
int gui_exit_code(void);
int gui_step(unsigned wait_ms);         /* one turn: what is damaged drawn, then one event (waiting at most
                                           wait_ms): 1 if there was one */
int gui_modal(struct gui_window *w);    /* w shown, the app's other windows deaf, until gui_end_modal(w, r): r.
                                           It closes w before it returns: the window and its widgets are gone
                                           (what a dialog's fields hold is read before gui_end_modal, and w is
                                           not closed again) */
void gui_end_modal(struct gui_window *w, int result);
void gui_timer(struct gui_widget *w, unsigned ms);     /* GUI_EV_TIMER to w every ms (0: no more) */
void gui_idle(void (*fn)(void *), void *arg, unsigned ms);     /* fn every ms while the loop runs (0: off) */

/* ---- widgets in general */
void gui_damage(struct gui_widget *w);  /* to be drawn again */
void gui_damage_rect(struct gui_window *win, const struct gfx_rect *r);
void gui_relayout(struct gui_window *w);
void gui_focus(struct gui_widget *w);
/* (new function; docs/v1/toolkit-parity-plan.md, "Shared ground") w made visible and given the keyboard: the page of
   tabs holding it chosen (each, where tabs hold tabs), a split folded over it unfolded, each scrolling area round it
   scrolled to it, then the focus to w (or, if it takes none, to the first widget inside it that does, in Tab's
   order). The tabs tell GUI_ON_SELECT and the split GUI_ON_CHANGE, as when the user does it. 1: it shows now; 0:
   something of the app's still hides it (gui_visible off on it or round it, a docked pane put away): nothing is
   scrolled for it, and the focus stays where it was. For a field a check refused, a setting found by its name. */
int gui_reveal(struct gui_widget *w);
/* (new functions; docs/v1/apps/dashboard-plan.md 8.1 and 8.2) A television's keys, each the window's to ask for (a
   window that doesn't keeps Tab's order and hears no pad, as before):
     - gui_window_spatial: the arrows move the focus to the nearest widget in Tab's order that way (by the rectangles'
       centres, one overlapping the way along preferred: Down from a tab reaches what is under it), where the widget
       with the focus doesn't take the arrow itself (a list, a field, radio buttons keep theirs); none that way, the
       key goes on to on_key. Ctrl+Page Up, Ctrl+Page Down and Ctrl+Tab in such a window with no tabs widget go on to
       its on_key too (a strip of its own: the dashboard's tabs);
     - gui_pads: GLOS's pads (GLOS_EV_PAD) as keys to the window while it (or a dialog or pop-up of it) has the
       keyboard: the D-pad and the left stick the arrows, held: again after 400 ms, then every 80 ms; A Enter, B Esc,
       X F2, Y F3, LB Ctrl+Page Up, RB Ctrl+Page Down, Menu the Menu key (the context menu); the right stick Page Up and
       Page Down; View, Guide, the sticks' clicks and any other button GUI_K_PAD + its number, which no widget takes
       (the app's on_key). Each a press, then a release (on_key_up). The app's gui_on_event still gets each GLOS_EV_PAD
       (a pad plugged in or taken out). GLOS's pad events are asked for (glos_pads with GLOS_PADS_EVENTS): an app that
       polls glos_pads too passes that flag, or the events stop. */
void gui_window_spatial(struct gui_window *w, int on);
void gui_pads(struct gui_window *w, int on);
#define GUI_K_PAD        0x200          /* (gui_pads) a pad's button n as a key: GUI_K_PAD + n, above GLOS's key codes */
#define GUI_K_PAD_VIEW   (GUI_K_PAD + 7)        /* View (Back) */
#define GUI_K_PAD_LS     (GUI_K_PAD + 9)        /* the left stick pressed */
#define GUI_K_PAD_RS     (GUI_K_PAD + 10)       /* the right stick pressed */
#define GUI_K_PAD_GUIDE  (GUI_K_PAD + 11)       /* Guide (the plan's ask 1: button 11, once GLOS passes it) */
void gui_enable(struct gui_widget *w, int on);
void gui_visible(struct gui_widget *w, int on);
void gui_set_text(struct gui_widget *w, const char *text);     /* a label's, a button's, a field's */
const char *gui_get_text(struct gui_widget *w);
void gui_size(struct gui_widget *w, int pw, int ph);   /* its size (0: as measured) */
void gui_grow(struct gui_widget *w, int share);
void gui_on(struct gui_widget *w, void (*on)(struct gui_widget *, int), int id);
/* (phase F) The app's own keys in a widget that has the keyboard: asked first for every key (Tab too, which would
   else move on to the next widget); 1: taken, 0: the widget's as ever. A chat's input line completes names by
   Tab and has its history on the arrows so. NULL: no more. */
void gui_keys(struct gui_widget *w, int (*keys)(struct gui_widget *w, struct gui_ev *e));
void gui_tip(struct gui_widget *w, const char *text);  /* its tooltip: shown by the pointer once it has rested over
                                           the widget (NULL: none). A toolbar's buttons have their commands' */
void gui_tip_at(struct gui_widget *w, int key, const char *text);      /* for a widget of an app's own, from its
                                           handling of GUI_EV_MOVE: what a tooltip here would say (key: which part
                                           of the widget; text NULL: nothing here) */
void gui_remove(struct gui_widget *w);  /* gone, with its children */
void gui_clear(struct gui_widget *w);   /* its children gone */
struct gui_widget *gui_new(struct gui_widget *parent, const struct gui_class *cls, size_t size);

/* ---- styles (docs/v1/toolkit-parity-plan.md 6, steps S1-S4; docs/v1/toolkit-2.md, "Styles"): a partial theme
   for a widget. A style (opaque, counted) holds only what it overrides, and everything else follows the theme:
     - colours by role: another role's (GUI_STYLE_ROLE(r): it follows the theme as it changes), or a colour of its
       own (00RRGGBBh; at 8 bits the palette's nearest). Under a contrast theme (GLOS_THEME_CONTRAST: Synthwave) its
       own colours give way to the theme's roles; the roles it names still apply;
     - the font: a face (GUI_FONT_SANS, _BOLD, _MONO; GUI_FONT_THEME the theme's) and a size, a step from the
       theme's text size (GUI_SIZE_STEP(-1) to (+2), kept within GLOS's three sizes). (R1) Or a size in pixels to the
       em (GUI_FONT_PX_MIN to _MAX), and a scaled font's face (GUI_FAMILY_SANS, _SERIF or _MONO, with GUI_FS_BOLD and
       GUI_FS_ITALIC or'ed in): the TrueType faces gui_font_scaled gives, the face in the UI's slot (gui_font), its
       bold in the bold one and mono of the same style in mono's. A scaled face by a step is the step's size in
       pixels (9, 11 or 14); GUI_FONT_SANS, _BOLD and _MONO in pixels are Sans, Sans bold and Mono. Without
       PDFFONTS.DAT the nearest bitmap face and size.
   The toolkit puts the style in force (a scope) while it draws, measures, lays out or sends an event to the widget:
   every widget draws and measures with gui_theme and gui_font as ever, and so draws the styled look. The widgets
   inside it inherit its font and its face's colours (GLOS_ROLE_FACE, FACE_TEXT and DIM), as WinForms' ambient
   properties; a box whose style sets the face colour fills its ground with it. The app's `on` functions, gui_step
   and gui_modal see the theme's own look (gui_theme as the theme has it); a canvas's draw function sees its widget's.
   A change to a style (shared by any number of widgets) lays them out and draws them again at the next turn. */
struct gui_style;
#define GUI_STYLE_ROLE(r) (0xFD000000u | (unsigned)(r))        /* a colour: role r's as it is there and then (the
                                           theme's, or a styled parent's) */
#define GUI_SIZE_STEP(n)  (0x10000 + (n))       /* a font's size: the theme's text size and n more (-1 to +2) */
#define GUI_FONT_THEME    (-1)                  /* a style's face: the theme's own */
struct gui_style *gui_style_new(void);  /* (new function) a style overriding nothing, counted once: the caller's
                                           (NULL: no memory) */
struct gui_style *gui_style_ref(struct gui_style *s);  /* (new function) counted once more: s */
void gui_style_unref(struct gui_style *s);     /* (new function) once less: freed at none (each widget given it
                                           holds one) */
int gui_style_colour(struct gui_style *s, int role, unsigned value);   /* (new function) role's colour: a colour, a
                                           GUI_STYLE_ROLE, or GFX_NONE (the theme's again). -1: no such role or value */
int gui_style_font(struct gui_style *s, int face, int size);   /* (new function) face (GUI_FONT_THEME: the theme's;
                                           GUI_FAMILY_ | GUI_FS_) and size (GUI_SIZE_STEP(n), or pixels);
                                           GUI_FONT_THEME, GUI_SIZE_STEP(0): the theme's font again. -1: a face or
                                           size it can't have */
void gui_set_style(struct gui_widget *w, struct gui_style *s); /* (new function) w drawn with s (counted while w
                                           has it); NULL: none */
struct gui_style *gui_own_style(struct gui_widget *w);         /* (new function) a style of w's alone, made at the
                                           first call (a copy of the one it shares, if any): w's, not the caller's to
                                           let go of (NULL: no memory) */
/* (parity plan S2) A style's edges and ground. Its own (none is inherited), and in pixels:
     - a border at the widget's edge, in place of its class's own frame (a field's or a list's line, a group's
       frame, a boxed label's): GUI_BORDER_THEME the class's own, as without a style (a box, a label, an image view:
       none); _NONE none (a grid's editor); _LINE a line in GLOS_ROLE_LINE's colour (the style's, if it sets it);
       _SUNKEN and _RAISED two pixels of 3D (the theme's shade and light, line and face). A button keeps its bevel,
       the border round it;
     - padding inside the border, added to the widget's measured size: its class draws, lays out and is told of the
       mouse in what is inside it (w->r, from the next layout), and the ground of a box, a button, a field or a group
       (its frame) reaches the border over it; the classes with no ground of their own (a label, a check box), lists
       and image views show their parent's there;
     - a margin outside the widget, added by the box or form it is in (a vbox, an hbox, gui_form's rows), to the box's
       gap and pad; other containers (tabs, a split, a scrolling area's own child) leave it;
     - transparent: the widget leaves its ground (the parent's shows beneath, drawn first): a box, a button (its bevel
       on the parent's ground), a group's title, the tabs' strip, the status bar, the menu bar, the toolbar, the tour's
       bubble. Fields and lists keep theirs.
   Each returns 0, or -1 for a kind or a size it can't have (pixels 0 to 255). */
#define GUI_BORDER_THEME  0
#define GUI_BORDER_NONE   1
#define GUI_BORDER_LINE   2
#define GUI_BORDER_SUNKEN 3
#define GUI_BORDER_RAISED 4
int gui_style_border(struct gui_style *s, int kind);    /* (new function) GUI_BORDER_ */
int gui_style_padding(struct gui_style *s, int left, int top, int right, int bottom);  /* (new function) */
int gui_style_margin(struct gui_style *s, int left, int top, int right, int bottom);   /* (new function) */
int gui_style_transparent(struct gui_style *s, int on); /* (new function) 1: its ground left; 0: filled again */
/* (parity plan S3) A style's background picture: px, w by h pixels (00RRGGBBh, the app's: kept, not copied, until
   another or NULL; pixels changed in place are shown once it is given again), drawn in the widget's ground (its whole
   less its border: the padding too) before its class draws, in a layout:
     - GUI_PIC_TILE side by side from the ground's top left corner; GUI_PIC_CENTRE in its middle at its own size;
       GUI_PIC_STRETCH made the ground's size; GUI_PIC_ZOOM as large as fits, its shape kept (fitted whole);
       GUI_PIC_COVER as large as covers the ground, its shape kept, what is over cut away (its middle kept);
     - its class then leaves its ground to it (as when transparent: a box's fill, a button's face, a group's title, the
       tabs' strip, the status bar, the menu bar, the toolbar); fields and lists keep theirs, over it;
     - where a centred or zoomed picture doesn't reach, the widget's ground colour (a box's background, else its face)
       fills; transparent, its parent's shows there;
     - a stretched, zoomed or covering picture is scaled once for the widget's size and kept until that changes (the
       mean of the pixels a place stands for when made smaller, the nearest when larger); at 8 bits gfx dithers it;
     - a contrast theme (GLOS_THEME_CONTRAST) gives it way: the widget is drawn as without one.
   NULL: none. 0, or -1 for a size (1 to 16384) or a layout it can't have. Nothing is laid out again: a picture doesn't
   size its widget. */
#define GUI_PIC_TILE    1
#define GUI_PIC_CENTRE  2
#define GUI_PIC_STRETCH 3
#define GUI_PIC_ZOOM    4
#define GUI_PIC_COVER   5
int gui_style_picture(struct gui_style *s, const unsigned *px, int w, int h, int layout);      /* (new function) */
/* (parity plan S3) A picture w by h made from px (pw by ph, 00RRGGBBh) in a layout (GUI_PIC_), back where it doesn't
   reach (a centred one smaller than w by h, a zoomed one's bars): w * h pixels (malloc'd: the caller's to free), or
   NULL (a size it can't have: pw and ph 1 to 65535, w and h 1 to 16384; a layout it can't have; no memory). The same
   scaling as a style's picture: Files' wallpaper and the Control Panel's picture of it are made by it. It reads
   nothing of the theme's: a task may call it. */
unsigned *gui_picture_fit(const unsigned *px, int pw, int ph, int layout, int w, int h, unsigned back);   /* (new
                                           function) */
/* (parity plan S4) A style's bevel: the theme's own field (GLOS_BEVEL_FLAT, _RAISED, _SOFT, _DEEP: how buttons,
   spin boxes, sliders' knobs and combo boxes' buttons are edged), inherited by the widgets inside as the font is (a
   panel's buttons all flat); GUI_BEVEL_THEME the theme's again. 0, or -1 for a bevel it can't have. */
#define GUI_BEVEL_THEME (-1)
int gui_style_bevel(struct gui_style *s, int bevel);    /* (new function) */
/* (parity plan S4) A button's look, shape and picture: its own (not inherited), as WinForms' FlatStyle, Region and
   Image. The look:
     - GUI_BTN_THEME the theme's bevel, as without a style;
     - GUI_BTN_FLAT a line round its face, no bevel;
     - GUI_BTN_POPUP flat until the pointer is over it (or it is held down), then the theme's;
     - GUI_BTN_TOGGLE the theme's, held in while it is checked: a click, Space or Enter turns it over before it says
       GUI_ON_CLICK (gui_checked says which way it is now); gui_set_checked sets it, saying nothing;
     - GUI_BTN_PICTURE its picture (and its text, placed so) alone: no face, no edge.
   The shape: GUI_SHAPE_RECT; GUI_SHAPE_ROUNDED its corners rounded; GUI_SHAPE_ROUND an ellipse in its rectangle (a
   circle when it is square: a round button is measured larger, its text inside the ellipse); GUI_SHAPE_PICTURE its
   picture's own pixels, drawn as GUI_BTN_PICTURE. The mouse hits the shape alone: a press outside it (a round
   button's corner) is what is beneath's (its parent's), and a press held and moved out of it lets it go. A shape
   other than the rectangle is its edge: a style's border isn't drawn round it (padding still is). Any widget given a
   shape is hit-tested by it (a canvas drawing something round); a button draws it.
   The picture's place (gui_style_button_pictures): GUI_PLACE_BESIDE before its text, GUI_PLACE_ABOVE over it,
   GUI_PLACE_ALONE its text not shown (still its name, its letter's key and what a screen reader says).
   A style with none of these (the theme's look, the rectangle, no picture) leaves a button as it is drawn without
   one. 0, or -1 for a look, shape or place it can't have. */
#define GUI_BTN_THEME     0
#define GUI_BTN_FLAT      1
#define GUI_BTN_POPUP     2
#define GUI_BTN_TOGGLE    3
#define GUI_BTN_PICTURE   4
#define GUI_SHAPE_RECT    0
#define GUI_SHAPE_ROUNDED 1
#define GUI_SHAPE_ROUND   2
#define GUI_SHAPE_PICTURE 3
#define GUI_PLACE_BESIDE  0
#define GUI_PLACE_ABOVE   1
#define GUI_PLACE_ALONE   2
int gui_style_button(struct gui_style *s, int look, int shape, int place);     /* (new function) */
/* (parity plan S4) A button's pictures, each w by h pixels (00RRGGBBh, the app's: kept, not copied; a pixel whose top
   bit is set, as GFX_NONE's, is clear: not drawn, and not hit by GUI_SHAPE_PICTURE): normal (NULL: none, the others
   with it), hot (the pointer over it), pressed (held down, or a toggle checked) and off (disabled). Each of the last
   three NULL is made from normal: hot as normal, pressed moved a pixel right and down (as its text is), off its shape
   in the theme's dim colour (gui_draw_icon_dim's way). Pictures are kept under a contrast theme (they are what the
   button says, not its ground). 0, or -1 for a size it can't have (1 to 16384). */
int gui_style_button_pictures(struct gui_style *s, const unsigned *normal, const unsigned *hot, const unsigned *pressed,
                              const unsigned *off, int w, int h);       /* (new function) */

/* ---- containers */
struct gui_widget *gui_vbox(struct gui_widget *parent, int gap, int pad);
struct gui_widget *gui_hbox(struct gui_widget *parent, int gap, int pad);
struct gui_widget *gui_form(struct gui_widget *parent);        /* rows of a label and a widget: gui_row() */
struct gui_widget *gui_row(struct gui_widget *form, const char *label, struct gui_widget **label_out);  /* the row's
                                           box, for its widget(s) */
struct gui_widget *gui_group(struct gui_widget *parent, const char *title);    /* a frame with a title, a vbox in it */
struct gui_widget *gui_space(struct gui_widget *parent, int w, int h);         /* grow 1 if both are 0 */
struct gui_widget *gui_scroll(struct gui_widget *parent);      /* a vbox that scrolls up and down */
void gui_scroll_reveal(struct gui_widget *w);   /* (M9) w scrolled into view in its scrolling area (gui_focus does) */
/* A splitter (toolkit 2): two panes, made in it by the app (the first, then the second), and a bar between them,
   side by side (vertical 0: the bar upright) or one above the other (1). at: the first pane's size in pixels, kept
   as the window's size changes; less than 0: minus the second pane's, kept instead. The bar is dragged, or takes
   the keyboard between the panes in Tab's order: the arrows move it 8 pixels (Ctrl: 1); Home folds the first pane
   away, End the second, the same key again unfolds it. GUI_ON_CHANGE (the split's gui_on) when the user moved or
   folded it, for the app to keep gui_split_get in its settings. */
struct gui_widget *gui_split(struct gui_widget *parent, int vertical, int at);
int gui_split_get(struct gui_widget *split);            /* `at` as it is now (the place when unfolded) */
void gui_split_set(struct gui_widget *split, int at);   /* (unfolded) */
void gui_split_min(struct gui_widget *split, int first, int second);   /* the least each pane has while both fit (32) */
int gui_split_folded(struct gui_widget *split);         /* 0, or 1 / 2: that pane folded away */
void gui_split_fold(struct gui_widget *split, int which);      /* fold pane 1 or 2 away (0: neither) */
void gui_split_gone(struct gui_widget *split, int which);      /* (2026-12-14: an app's too) pane 1 or 2 folded away
                                           with the bar, so nothing of it shows or takes room (0: both back) */
/* Docking panes (toolkit 2): a window's main area, the app's content in its centre (gui_dock_centre, a vbox) and
   panes at its left, right and bottom, several at a side as tabs, or floating in tool windows; a side with none is
   folded away. A pane's title: a close box (hidden), dragged along to reorder, and a context menu to dock it at
   another side, float it or hide it. GUI_ON_CHANGE (the dock's gui_on) when the user changed the layout. */
enum { GUI_DOCK_LEFT, GUI_DOCK_RIGHT, GUI_DOCK_BOTTOM, GUI_DOCK_FLOAT };
struct gui_widget *gui_dock(struct gui_widget *parent);
struct gui_widget *gui_dock_centre(struct gui_widget *dock);
struct gui_widget *gui_pane(struct gui_widget *dock, int id, const char *title, int side);     /* the pane's vbox,
                                           for what goes in it (id: the app's, not 0); NULL: none more (16) */
void gui_pane_show(struct gui_widget *dock, int id, int on);   /* hidden and shown again (the View menu's checks) */
int gui_pane_shown(struct gui_widget *dock, int id);
void gui_pane_move(struct gui_widget *dock, int id, int side); /* (and shown) */
int gui_pane_side(struct gui_widget *dock, int id);
int gui_dock_save(struct gui_widget *dock, char *buf, int room);       /* the layout as one line of text, for the
                                           app's settings: its length, or -1 if room is short */
int gui_dock_load(struct gui_widget *dock, const char *text);  /* and back: 0, or -1 (not a layout); panes it
                                           doesn't name stay hidden */
struct gui_widget *gui_tabs(struct gui_widget *parent);
struct gui_widget *gui_tab(struct gui_widget *tabs, const char *title);        /* the page: a vbox */
int gui_tabs_get(struct gui_widget *tabs);
void gui_tabs_set(struct gui_widget *tabs, int page);
void gui_tabs_icon(struct gui_widget *tabs, int page, const unsigned char *icon);    /* (2026-12-11) a GUI_ICON_W
                                           colour icon (gui_icon's) before a page's title; NULL: none. It stays
                                           with its page when the page moves */
enum { GUI_TABS_ROWS, GUI_TABS_SCROLL, GUI_TABS_LIST };
#define GUI_TABS_CLOSE 1                /* a close box on each title; its press, the middle button on a title or
                                           Ctrl+F4 in the pages: GUI_ON_CLOSE (the app removes the page if it agrees) */
#define GUI_TABS_MOVE  2                /* a title dragged along the strip moves its page (GUI_ON_MOVE) */
#define GUI_TABS_NEW   4                /* a "+" at the strip's end (GUI_ON_NEW) */
#define GUI_TABS_MENU  8                /* a button at the strip's end that drops a list of every title */
#define GUI_TABS_DRAG  16               /* (with GUI_TABS_MOVE) a title dragged well out of the strip is dropped
                                           there, not moved along: GUI_ON_DROP (a docked pane: dock.c) */
int gui_tabs_dropped(struct gui_widget *tabs, int *x, int *y);  /* at GUI_ON_DROP: the page, and where it was let go
                                           (the window's coordinates) */
void gui_tabs_flags(struct gui_widget *tabs, unsigned flags);  /* (the strip's styles, not GUI_TABS_LIST) */
int gui_tabs_closing(struct gui_widget *tabs);         /* at GUI_ON_CLOSE: the page asked to close */
struct gui_widget *gui_tabs_page(struct gui_widget *tabs, int page);   /* a page by its place, or NULL */
void gui_tab_remove(struct gui_widget *tabs, int page);        /* a page gone (its widgets too); the one after it
                                           chosen if it was the chosen one (else the one before) */
void gui_tabs_style(struct gui_widget *tabs, int style);       /* titles that don't fit in a row: in more rows
                                           (GUI_TABS_ROWS, the default), one row with arrows that scroll it
                                           (GUI_TABS_SCROLL), or a list down the left (GUI_TABS_LIST); each laid out
                                           for the width the tabs have, so a wider window takes fewer rows */

/* ---- MDI (docs/v1/toolkit-parity-plan.md 5, step M2; WinForms' IsMdiContainer, MdiChildren and LayoutMdi): several
   documents in one window. The area (gui_mdi) is a widget in the parent's layout; its children are windows of the
   toolkit's own (GUI_W_CHILD, no GLOS window), each with its widgets, focus and back buffer as any window, framed by
   the window manager's own frame code (kernel/wm/frame.c: the same pixels as a window's in every theme, without the
   effects' corners and shadows) and drawn into the parent's pixels, clipped to the area. The toolkit moves and sizes
   them inside the area (live; a title bar stays inside), keeps their order and which is active, and gives the active
   one the keyboard while the area has it. A key the child's widgets don't take is the parent's (its menu bar and
   commands, Alt and a letter, F1). Keys: Ctrl+F6 and Ctrl+Tab the next child, with Shift the one before (tabs inside
   a child take Ctrl+Tab only while the keyboard is in them); Ctrl+F4 closes the active child (after a page of tabs
   has had it); Alt+minus opens the active child's menu; Alt+F4 is the parent's. Maximised: the active child fills the
   area with no frame, its title joined to the parent's ("Paint - [house.bmp]"), its icon at the left end of the
   parent's menu bar (its menu: Restore, Minimise, Maximise, Close, Next) and its boxes at the right end; switching
   children keeps them maximised (with no menu bar its title bar stays). Minimised: its title bar alone, along the
   area's foot. The area's `on`: GUI_ON_SELECT when another child is active, GUI_ON_CLOSE when the last has gone. A
   child's on_close: its close box, Ctrl+F4, its menu's Close (NULL: it closes). One area a window; none in a child. */
#define GUI_MDI_CASCADE     0           /* each a title bar below and right of the one before, the active one last */
#define GUI_MDI_TILE_ACROSS 1           /* side by side (WinForms' TileVertical, the Window menu's Tile Vertically);
                                           past three, in rows */
#define GUI_MDI_TILE_DOWN   2           /* one under another (TileHorizontal, Tile Horizontally); past three, in
                                           columns */
#define GUI_MDI_ICONS       3           /* the minimised ones packed along the area's foot, left to right */
#define GUI_MDI_DOC_TITLE   1           /* (gui_mdi_style; parity plan M3) the parent's title with a child maximised is
                                           the child's first, as GLOS's apps title a document ("house.bmp - Paint");
                                           without it, Windows' order ("Paint - [house.bmp]") */
#define GUI_MDI_OWN_TITLE   2           /* (gui_mdi_style; parity plan M4) the parent's title stays its own with a child
                                           maximised ("PDF Viewer": the app names the document elsewhere) */
struct gui_widget *gui_mdi(struct gui_widget *parent); /* (new function) the area (grow it: gui_grow); NULL in a child,
                                           or in a window that has one */
struct gui_window *gui_mdi_child(struct gui_widget *area, const char *title, int w, int h);     /* (new function) a
                                           child with a client area w by h (0: what its widgets want), hidden until
                                           gui_show, then placed below and right of the one made before it and made
                                           the active one (maximised while the others are); NULL: not an area */
struct gui_window *gui_mdi_active(struct gui_widget *area);    /* (new function) the active child, or NULL */
void gui_mdi_activate(struct gui_window *child);       /* (new function) it in front, active, the keyboard its (a
                                           minimised one stays so; GUI_ON_SELECT if it changed) */
void gui_mdi_arrange(struct gui_widget *area, int how);        /* (new function) GUI_MDI_: the shown children (not
                                           the minimised, but for GUI_MDI_ICONS), in the order they were made; a
                                           maximised one restored first */
int gui_mdi_state(struct gui_window *child, int state);        /* (new function) GLOS_WS_NORMAL, _MIN or _MAX: 0, or
                                           -1 (not a child, another state) */
int gui_mdi_get_state(struct gui_window *child);       /* (new function) GLOS_WS_NORMAL, _MIN or _MAX (-1: not a
                                           child) */
void gui_mdi_menu(struct gui_widget *area, struct gui_menu *menu);     /* (new function) menu (the app's Window
                                           menu, empty) filled and kept by the toolkit: Cascade, Tile Horizontally,
                                           Tile Vertically, Arrange Icons, then the children by title, 1 to 9 (the
                                           active one ticked), More Windows... past nine (a list to choose from) */
int gui_mdi_count(struct gui_widget *area);    /* (new function) its children, in the order they were made ... */
struct gui_window *gui_mdi_at(struct gui_widget *area, int i); /* (new function) ... and one of them (NULL: none) */
int gui_mdi_close_all(struct gui_widget *area);        /* (new function) each child asked in turn (its on_close: its
                                           "save changes?"; with none it closes), the front one first: 0 when all have
                                           gone, -1 at the first that stayed (the rest not asked) */
int gui_mdi_save(struct gui_widget *area, char *buf, int room);        /* (new function) the children's places,
                                           sizes, states and order, which is active, as one line for the app's
                                           settings: its length, or -1 if room is short */
int gui_mdi_load(struct gui_widget *area, const char *text);   /* (new function) and back, child by child in the
                                           order they were made (one the line doesn't name stays as it is): 0, or -1
                                           (not such a line) */
void gui_mdi_style(struct gui_widget *area, int style);        /* (new function; parity plan M3) GUI_MDI_ flags (0:
                                           none, as made) */

/* ---- simple widgets */
struct gui_widget *gui_label(struct gui_widget *parent, const char *text);
void gui_label_style(struct gui_widget *w, const struct gfx_font *font, unsigned rgb, int align);   /* -1 left, 0
                                           centred, 1 right; rgb GFX_NONE: the theme's text, whatever the theme
                                           comes to be (a colour given stays as given) */
void gui_label_box(struct gui_widget *w, int on);      /* drawn in a white box, as a field (a display) */
/* (new function, 2026-12-20) A label that fits its text to its width: while the text is wider than the label (inside a
   box's edge), drawn in its font's face a step smaller at a time, none smaller than min_px pixels to the em; still too
   wide at the smallest, cut with "..." (at its start when the label is aligned right: a number's last digits kept,
   else at its end). The steps' sizes: 9, 11, 14, and a quarter more each beyond (18, 22, 27, ...) or less (7, 6 ...);
   a scaled font (gui_font_scaled's, or a style's in gui_font) goes to the same face at the step below its size, a
   bitmap face (gui_font_get's, gui_font's as the theme has it) to its next smaller size of 9, 11 and 14 pixels, where
   FONTS.DAT has it; an app's own font is only cut. Its size as measured is still its font's (the box gives it its
   width). min_px 0: off, its font always (as before) */
void gui_label_fit(struct gui_widget *w, int min_px);
struct gui_widget *gui_button(struct gui_widget *parent, const char *text, void (*on)(struct gui_widget *, int), int id);
struct gui_widget *gui_check(struct gui_widget *parent, const char *text, int on);
struct gui_widget *gui_radio(struct gui_widget *parent, const char *text, struct gui_widget *first_of_group);
int gui_checked(struct gui_widget *w);         /* a check box's or radio button's; (parity plan S4) a button's, a
                                           toggle's (GUI_BTN_TOGGLE) */
void gui_set_checked(struct gui_widget *w, int on);
struct gui_widget *gui_progress(struct gui_widget *parent, int max);
void gui_progress_set(struct gui_widget *w, int value, int max);
struct gui_widget *gui_canvas(struct gui_widget *parent, int w, int h,
                              void (*draw)(struct gui_widget *, struct gfx_surface *),
                              int (*event)(struct gui_widget *, struct gui_ev *));
struct gui_widget *gui_image(struct gui_widget *parent, const unsigned *rgb, int w, int h);    /* rgb is kept */
struct gui_widget *gui_status(struct gui_window *win);         /* a bar along the bottom: gui_set_text */
int gui_status_section(struct gui_widget *status, int width);  /* a section more at its right end, so wide (pixels):
                                           its number, from 1 (the text gui_set_text sets is section 0's, which has
                                           what the others leave) */
void gui_status_set(struct gui_widget *status, int section, const char *text, const unsigned char *icon);
                                        /* its text, and a GUI_ICON_W icon before it (or NULL) */
void gui_status_progress(struct gui_widget *status, int section, int value, int max);  /* a small bar there instead
                                           (max 0: the text again) */
struct gui_widget *gui_sep(struct gui_widget *parent);         /* a line across */

/* ---- numbers */
struct gui_widget *gui_spin(struct gui_widget *parent, int min, int max, int value);
struct gui_widget *gui_slider(struct gui_widget *parent, int min, int max, int value);
#define GUI_SLIDER_VERTICAL 1           /* (toolkit 2) upright, the minimum at the bottom (Up raises it) */
#define GUI_SLIDER_VALUE    2           /* its value shown beside it (under it, upright) */
void gui_slider_style(struct gui_widget *w, unsigned style, int marks, void (*fmt)(int value, char *out, int room));
/* (toolkit 2) A level meter: one or two channels' levels (0 to 1000) as bars, across or upright, green, yellow past
   70%, red past 90%, each peak held a second and a half. */
struct gui_widget *gui_meter(struct gui_widget *parent, int channels, int vertical);
void gui_meter_set(struct gui_widget *w, int left, int right);         /* (right: a second channel's) */
/* (toolkit 2) A graph: the last `points` samples of up to four series as lines, the newest at the right, scaled to
   their highest (or gui_graph_range), each series named in its colour. */
struct gui_widget *gui_graph(struct gui_widget *parent, int series, int points);
void gui_graph_series(struct gui_widget *w, int i, const char *name, unsigned rgb);    /* rgb GFX_NONE: its own */
void gui_graph_range(struct gui_widget *w, int lo, int hi);            /* hi <= lo: the samples' own */
void gui_graph_add(struct gui_widget *w, const int *values);           /* a sample of each series */
/* (toolkit 2) Dates as one number, yyyymmdd (20261117), times as hhmmss (140500); the Gregorian calendar, years
   1601 to 9999. Written as GLOS.CFG's [region] says (read when first needed). */
int gui_today(void);
int gui_date_valid(int date);
int gui_month_days(int year, int month);
int gui_weekday(int date);                      /* 0 Sunday .. 6 Saturday */
int gui_date_add(int date, int days);
int gui_date_text(int date, char *out, int room);        /* "2026-11-17", "17/11/2026", ... */
/* A month's calendar: the arrows, the region's weekdays, six weeks; today framed, the chosen day (or days) filled,
   the days the app marks bold. GUI_ON_CHANGE as the day changes, GUI_ON_ACTIVATE on a double click. date 0:
   today. */
struct gui_widget *gui_calendar(struct gui_widget *parent, int date);
#define GUI_CAL_RANGE 1                 /* several days chosen together (Shift with a click or the keys) */
void gui_calendar_style(struct gui_widget *w, unsigned flags, int today, int (*mark)(void *ctx, int date), void *ctx);
                                        /* today: the day framed (0: the machine's); mark: bold days (NULL: none) */
int gui_calendar_get(struct gui_widget *w, int *to);    /* the first day chosen; *to the last */
void gui_calendar_set(struct gui_widget *w, int from, int to);
/* A date field (a calendar dropped down by its button, Alt+Down or F4) and a time field (twenty-four or twelve
   hours as the region says, seconds if asked): each part changed by Up and Down or typed; GUI_ON_CHANGE. */
struct gui_widget *gui_date_field(struct gui_widget *parent, int date);
struct gui_widget *gui_time_field(struct gui_widget *parent, int hms, int seconds);
int gui_datetime_get(struct gui_widget *w);     /* yyyymmdd or hhmmss */
void gui_datetime_set(struct gui_widget *w, int value);
                                        /* marks: a mark every so many (0: none); fmt: the value as text ("1:23" for
                                           seconds), NULL: the number */
int gui_value(struct gui_widget *w);    /* a spin's, a slider's, a choice's (its item), a progress bar's */
void gui_set_value(struct gui_widget *w, int value);

/* ---- text */
struct gui_widget *gui_field(struct gui_widget *parent, int chars);    /* one line */
/* A combo box (toolkit 2): a field with a drop button and a list (the app's items, and its history). Typing drops
   the items that begin with what is typed, the field keeping the keys (Up, Down, Enter, Esc steer the list);
   Alt+Down or F4 drops all of them. Its text is the value; GUI_ON_CHANGE as it changes, GUI_ON_ACTIVATE at Enter. */
struct gui_widget *gui_combo(struct gui_widget *parent, int chars);
void gui_combo_add(struct gui_widget *combo, const char *text);
void gui_combo_add_top(struct gui_widget *combo, const char *text);    /* at the top, once (moved if it was there) */
void gui_combo_add_value(struct gui_widget *combo, const char *text, const char *value);    /* (new function,
                                           2026-12-18) an item the list shows as text that puts value in the field
                                           when it is chosen (a card's address and name, the address alone kept: the
                                           Control Panel's cards); what is typed finds it by either's beginning */
void gui_combo_clear(struct gui_widget *combo);
void gui_combo_history(struct gui_widget *combo, int keep);    /* a text accepted by Enter goes to the top of the
                                           list, which keeps so many (0: no history) */
void gui_combo_source(struct gui_widget *combo, void (*fn)(struct gui_widget *combo, const char *typed));
                                        /* asked before the list is shown for what is typed: the app may clear and
                                           add the items to suit it (Files' folders) */
int gui_combo_count(struct gui_widget *combo);
const char *gui_combo_item(struct gui_widget *combo, int i);
void gui_field_mask(struct gui_widget *w, int on);             /* shown as stars */
/* (parity plan V2) A field's template (a combo box's too): WinForms' MaskedTextBox's mask, called so here because
   gui_field_mask is the stars. Its characters are include/glos/config.h's (0 a digit, 9 a digit or empty, L a letter,
   H a hexadecimal digit, A a letter or a digit, & any character ...; . , : / the region's separators; > upper case;
   \ a literal; anything else a literal). The text is the template shown, an empty place as '_' (MASK_EMPTY): each
   place takes only what fits it as typed, the caret steps over the literals, a space empties a place, Backspace and
   Delete empty places (nothing moves), and a paste is fitted place by place. gui_get_text gives what is shown,
   gui_field_raw the value. gui_set_text fits its text in as a paste is fitted (the value, or the text as shown).
   NULL or "": no template (the text its value). 0, or -1: not a template (or no memory). */
int gui_field_template(struct gui_widget *w, const char *mask);        /* (new function) */
int gui_field_raw(struct gui_widget *w, char *out, int room);  /* (new function) its value: with a template the
                                           places' characters (an empty one a space, those at the end left out),
                                           else its text; at most room - 1 bytes and a NUL. Its length */
void gui_field_limit(struct gui_widget *w, int n);     /* (new function) at most n characters typed or pasted in
                                           (0: any); the app's own gui_set_text isn't cut */
void gui_field_allow(struct gui_widget *w, const char *chars); /* (new function) only these characters (UTF-8) typed
                                           or pasted in, a paste's others left out ("0123456789": a number's
                                           digits); NULL: any */

/* ---- checks and their marks (parity plan V3; WinForms' Validating, CausesValidation and ErrorProvider). A widget's
   check is run as the keyboard leaves it once its value has changed (one only passed through waits), and every
   checked widget's in a window (in the page of tabs the button is on, if it is on one) when its default button, or a
   button with GUI_CHECKS, is about to be acted on (by the mouse, Space, Enter or its letter): if one is wrong, the
   button's `on` isn't told (nor its command), each wrong widget shows its mark and the first is revealed
   (gui_reveal). A cancel button never checks, and leaving a wrong widget is never refused: it is only marked. Once
   marked, a widget is checked again at each change of its value, so the mark goes as soon as it is right. The mark:
   its frame in the theme's error colour (GLOS_ROLE_ERROR) and the "error" glyph inside it at its right end (a
   field's text 18 pixels narrower while it shows: nothing is laid out again), the reason as its tooltip, and on the
   window's status bar while it has the keyboard (the bar's text put back after, unless the app wrote it since). A
   field with a template is also wrong while it is partly filled. A check is given the widget's value as text: a
   field's or a combo box's (with a template, what is shown, or "" while every place is empty), a spin box's or a
   slider's number, a choice's item, a date field's yyyymmdd, a time field's hhmmss, an editor's lines (V4); another
   widget's text. */
typedef int (*gui_check_fn)(struct gui_widget *w, const char *text, char *why, int room, void *ctx);
                                        /* 0 right; -1 wrong, the reason (a line) in why, room bytes */
void gui_set_check(struct gui_widget *w, gui_check_fn fn, void *ctx);  /* (new function) w's check, its ctx given
                                           it (NULL: none; the plan's gui_check, which is the check box's name) */
void gui_error(struct gui_widget *w, const char *why);  /* (new function) the app's own mark (a server's refusal): its
                                           reason; NULL: none. It goes when w's value changes; it doesn't hold a
                                           button back */
int gui_check_all(struct gui_window *win);      /* (new function) every check in win run now: 0, or -1 with each
                                           wrong widget marked and the first revealed (the keyboard on it). Widgets
                                           disabled, or hidden but by tabs' pages and folded splits, aren't checked */
int gui_errors(struct gui_window *win);         /* (new function) how many marks show in win (the app's too) */
/* The toolkit's checks (new functions): each a gui_check_fn, its ctx NULL (a value is wanted: empty is wrong) or
   GUI_CHECK_OPTIONAL (empty is right too). A GLOS.CFG setting's is set by name: gui_check_setting. */
#define GUI_CHECK_OPTIONAL ((void *)1)
int gui_check_setting(struct gui_widget *w, const char *section, const char *key);     /* (new function) w's check:
                                           as SET checks [section] key (GLOS.CFG's schema as the toolkit has it,
                                           which is the running GLOS's). 0; -1 for no such setting, w's check left
                                           as it was. A setting of lines (an editor's) is checked line by line,
                                           CRs and empty lines left out as SET is given them */
int gui_check_host(struct gui_widget *w, const char *text, char *why, int room, void *ctx);     /* a host's name:
                                           letters, digits and hyphens (GLOS.CFG's host class) */
int gui_check_hostport(struct gui_widget *w, const char *text, char *why, int room, void *ctx); /* a name or an
                                           address, and :port if any (hostport) */
int gui_check_ipv4(struct gui_widget *w, const char *text, char *why, int room, void *ctx);     /* an IPv4 address,
                                           a.b.c.d (ipaddr) */
int gui_check_port(struct gui_widget *w, const char *text, char *why, int room, void *ctx);     /* 1 to 65535 */
int gui_check_server(struct gui_widget *w, const char *text, char *why, int room, void *ctx);   /* (V4) a server
                                           to connect to: a computer's name (parts of letters, digits and hyphens
                                           between dots: irc.libera.chat) or its IPv4 address; no port, no user */
int gui_check_dosname(struct gui_widget *w, const char *text, char *why, int room, void *ctx);  /* a DOS name:
                                           NOTES.TXT */
int gui_check_path(struct gui_widget *w, const char *text, char *why, int room, void *ctx);     /* a DOS path:
                                           C:\GLOS\NOTES.TXT, NOTES.TXT, ..\NOTES */
struct gui_widget *gui_editor(struct gui_widget *parent);      /* many lines, scrolling */
void gui_editor_set(struct gui_widget *w, const char *text, size_t n);  /* the whole text, bytes as they are */
size_t gui_editor_get(struct gui_widget *w, char *out, size_t room);    /* its length; as much as fits copied */
size_t gui_editor_length(struct gui_widget *w);
int gui_editor_modified(struct gui_widget *w);
void gui_editor_saved(struct gui_widget *w);
void gui_editor_wrap(struct gui_widget *w, int on);
void gui_editor_font(struct gui_widget *w, const struct gfx_font *f);
int gui_editor_find(struct gui_widget *w, const char *what, int match_case, int forward);   /* found and chosen */
void gui_editor_replace_sel(struct gui_widget *w, const char *text);
void gui_editor_goto(struct gui_widget *w, int line);         /* (1 is the first) */
void gui_editor_where(struct gui_widget *w, int *line, int *col);       /* the caret's (from 1) */
int gui_editor_command(struct gui_widget *w, int cmd);        /* GUI_CMD_: 1 done */
enum { GUI_CMD_CUT = 1, GUI_CMD_COPY, GUI_CMD_PASTE, GUI_CMD_DELETE, GUI_CMD_ALL, GUI_CMD_UNDO,
       GUI_CMD_END };                    /* (END: the caret to the text's end, shown at the bottom) */

/* ---- lists and trees */
struct gui_widget *gui_list(struct gui_widget *parent, int columns, const char *const *heads, const int *widths);
                                        /* heads NULL: no header; widths in pixels (the last takes what is left) */
int gui_list_add(struct gui_widget *w, const char *const *cells, const unsigned char *icon, void *user);  /* its row */
void gui_list_clear(struct gui_widget *w);
int gui_list_count(struct gui_widget *w);
int gui_list_get(struct gui_widget *w);         /* the row chosen, or -1 */
void gui_list_set(struct gui_widget *w, int row);
void *gui_list_user(struct gui_widget *w, int row);
const char *gui_list_cell(struct gui_widget *w, int row, int col);
void gui_list_sort(struct gui_widget *w, int col, int (*cmp)(struct gui_widget *, int a, int b, int col));
void gui_list_multi(struct gui_widget *w, int on);      /* more than one row chosen (Ctrl, Shift; Ctrl+A: all) */
int gui_list_chosen(struct gui_widget *w, int row);
void gui_list_icons(struct gui_widget *w, int big);     /* rows (0), or 32-pixel icons in a grid (1) */
void gui_list_view(struct gui_widget *w, int view);     /* any of the virtual list's views (GUI_VIEW_, below) */
void gui_list_big(struct gui_widget *w, int row, const unsigned char *big);    /* a row's GUI_BIG_W icon for the
                                           grids of big pictures (without it the row's one icon is drawn there),
                                           so that a list changes its view without being filled again */
void gui_list_thumb(struct gui_widget *w, int row, const unsigned *px, int tw, int th);        /* a row's
                                           thumbnail for GUI_VIEW_THUMBS (00RRGGBBh, at most GUI_THUMB each way):
                                           the app's pixels, to be kept while the row has them (NULL: none) */
void gui_list_resort(struct gui_widget *w);     /* rows were added to a sorted list: in their places (gui_list_sort's
                                           comparison, the column and the way the header shows) */
int gui_list_shown(struct gui_widget *w, int *first);   /* how many rows are on the screen now, and the first's
                                           place: what a thumbnail is wanted for first */
void gui_list_dim(struct gui_widget *w, int row, int on);      /* (new function) a row drawn dimmed (gui_vrow's
                                           dim), or not; it stays with the row as the list is sorted */
/* An icon: GUI_ICON_W x GUI_ICON_W pixels, a byte each: 0 clear, else a palette index of the 8-bit palette. */
#define GUI_ICON_W 16
#define GUI_BIG_W  32
/* GLOS's own icons, by name (docs/gui.md 1.11). Wherever a 16-pixel icon is taken (a command's, a row's, a
   node's, a status section's) either kind may be given. */
void gui_window_icon(struct gui_window *w, const char *name);   /* the window's own picture (its title bar, the task
                                                                   bar's button, Alt+Tab's strip): a colour icon by
                                                                   its name ("app-calc"); NULL or unknown: none */
const unsigned char *gui_icon(const char *name, int big);      /* a colour icon ("folder", "file-text", "drive",
                                           "app-files" ...: sdk/gui/icons/colour.list) of GUI_ICON_W, or big:
                                           GUI_BIG_W; from ICONS.DAT beside the program. NULL: no such icon */
const unsigned char *gui_glyph(const char *name);              /* a one-colour glyph ("save", "cut", "undo" ...:
                                           sdk/gui/icons/glyphs.list), drawn in the text's colour where it is
                                           shown: for toolbars and menus. NULL: no such glyph */

/* ---- the virtual list (toolkit 2; docs/v1/toolkit-2.md 2): a list that keeps no rows. The app's model says
   how many there are and, for those on the screen alone, what is in them; rows may go on arriving while the
   list shows. What is chosen is kept by the rows' ids, so it survives sorting and arrivals. */
#define GUI_VCOLS 8
struct gui_vrow {
    const char *cell[GUI_VCOLS];        /* its cells' texts (the model's to keep until it is next asked) */
    const unsigned char *icon;          /* a GUI_ICON_W icon before the first cell, or NULL */
    const unsigned char *big;           /* a GUI_BIG_W icon for the icon view (NULL: the small one, in its middle) */
    unsigned long id;                   /* the row's own, whatever place it has (not 0) */
    const unsigned *thumb;              /* GUI_VIEW_THUMBS: a picture, 00RRGGBBh pixels, thumb_w by thumb_h (at most
                                           GUI_THUMB of each shown), the model's to keep until it is next asked; NULL:
                                           the big icon in its place (a picture not made yet, a folder) */
    int thumb_w, thumb_h;
    int dim;                            /* (new) 1: its text and icon drawn dimmed, as a disabled list's (a thing
                                           not working now: a program not answering); the row is chosen as any */
};
#define GUI_THUMB 96
struct gui_model {
    int (*count)(void *ctx);            /* the rows there are now */
    void (*row)(void *ctx, int row, struct gui_vrow *out);     /* a row's content */
    int (*find)(void *ctx, unsigned long id);  /* the place of the row with that id now, or -1 (the function NULL:
                                           the list looks a screen either side of where the row was) */
    int (*match)(void *ctx, const char *typed, int from);      /* the first row from `from` on (and round to the
                                           start) whose first cell begins with what was typed, or -1 (NULL: typing
                                           does nothing): the app's search, since only it has all the rows */
    void *ctx;
};
struct gui_widget *gui_vlist(struct gui_widget *parent, int columns, const char *const *heads, const int *widths,
                             const struct gui_model *model);   /* heads NULL: no header; widths in pixels (NULL:
                                           100 each; the last column has what is left) */
void gui_vlist_changed(struct gui_widget *w);          /* rows came, went, or were sorted: drawn again, the current
                                           row found by its id */
int gui_vlist_get(struct gui_widget *w);               /* the current row's place, or -1 */
unsigned long gui_vlist_id(struct gui_widget *w);      /* ... its id, or 0 */
void gui_vlist_set(struct gui_widget *w, int row);     /* the current row, chosen alone (-1: none) */
void gui_vlist_multi(struct gui_widget *w, int on);    /* more than one row chosen (Ctrl, Shift) */
enum { GUI_VIEW_DETAIL, GUI_VIEW_ICONS, GUI_VIEW_SMALL, GUI_VIEW_THUMBS };
void gui_vlist_view(struct gui_widget *w, int view);   /* rows of cells under the header (GUI_VIEW_DETAIL), or big
                                           icons in a grid with the first cell's text under each (GUI_VIEW_ICONS:
                                           the arrows move four ways; with gui_vlist_multi, a press on nothing
                                           held and moved is a rubber band that chooses the icons it touches);
                                           GUI_VIEW_SMALL: small icons in a grid, each name beside its icon;
                                           GUI_VIEW_THUMBS: the rows' thumbnails (else their big icons), each
                                           name under; the arrows and the band as in the icon view */
int gui_vlist_shown(struct gui_widget *w, int *first);  /* how many rows are on the screen now (with the line
                                           that is partly there), and the first's place */
int gui_vlist_chosen(struct gui_widget *w, unsigned long *ids, int room);      /* how many rows are chosen, and the
                                           ids of as many as there is room for */
void gui_vlist_sort(struct gui_widget *w, int *col, int *down);        /* at GUI_ON_SORT: the column whose head was
                                           pressed, and whether downward (a second press on the same head) */
void gui_vlist_columns(struct gui_widget *w, int *order, int *widths);   /* the columns as they are: the model's
                                           column at each place, left to right, and each column's width by the
                                           model's number (either NULL), for the app to keep */
void gui_vlist_set_columns(struct gui_widget *w, const int *order, const int *widths);    /* and back (an order
                                           that doesn't name each column once is not used; either NULL) */
int gui_vlist_follow_end(struct gui_widget *w);        /* (2026-12-15) rows came at the end of a list still being
                                           filled: if End (or Ctrl+End) made the last row the current one and no
                                           key, press or wheel's turn has come to the list since, the last row is
                                           the current one again, chosen alone (GUI_ON_SELECT if it moved): 1 if so */
int gui_vlist_is_chosen(struct gui_widget *w, unsigned long id);       /* (new function; parity plan G4) the row
                                           with that id is chosen */
void gui_vlist_sort_show(struct gui_widget *w, int col, int down);     /* (new function; G4) the header shows the
                                           rows sorted by the model's column col (-1: by none), downward or not: an app
                                           that sorts its rows itself says so from the start (Files: by name) */

/* ---- the virtual tree (toolkit 2; docs/v1/toolkit-2.md 2): a tree that keeps no texts. The app's model says a
   node's children's ids when the node is opened, and a node's text, icon and badge when it is drawn. */
struct gui_tnode {
    const char *text;                   /* (the model's to keep until it is next asked) */
    const unsigned char *icon;          /* a GUI_ICON_W icon, or NULL */
    const char *badge;                  /* a short text at the row's right end (a count), or NULL */
    int may;                            /* it has, or may have, children: a box to open it */
};
struct gui_tmodel {
    int (*children)(void *ctx, unsigned long id, unsigned long *ids, int room, int from);  /* the ids of the node's
                                           children (id 0: the top's) from the from'th on, as many as there is
                                           room for: how many it has in all */
    void (*node)(void *ctx, unsigned long id, struct gui_tnode *out);
    void *ctx;
};
struct gui_widget *gui_vtree(struct gui_widget *parent, const struct gui_tmodel *model);
unsigned long gui_vtree_get(struct gui_widget *w);     /* the current node's id, or 0 */
unsigned long gui_vtree_id_at(struct gui_widget *w, int row);  /* the node on show at that row (a drop's place), or 0 */
int gui_vtree_set(struct gui_widget *w, unsigned long id);     /* the current node (one on show: its parents open):
                                           0, or -1 */
int gui_vtree_open(struct gui_widget *w, unsigned long id, int on);    /* a node on show opened or closed: 0, or -1 */
void gui_vtree_changed(struct gui_widget *w, unsigned long id);        /* a node's children changed (0: the top's):
                                           asked for again; what was open under it, and the current node, are
                                           found by their ids */

/* ---- the grid (docs/v1/toolkit-parity-plan.md 2, steps G1-G3; WinForms' DataGridView in its virtual mode): the
   virtual list's detail view with columns of its own, any number of them. It keeps no cells: the app's model says how
   many rows there are and, for the rows and columns on the screen alone, what is in each cell. Rows are chosen, kept
   by their ids, sorted by the app (GUI_ON_SORT, gui_vlist_sort: the model's column) and scrolled as in any virtual
   list (gui_vlist_* serve a grid too, gui_vlist_changed among them). Columns wider than the list together scroll
   across under a bar of their own, the first gui_grid_frozen ones staying where they are; while everything fits, the
   last column takes what is left. A column's edge in the header is dragged to size it, its head dragged sideways to
   move it (a frozen column among the frozen ones). One row height for all, the toolkit's.
   Editing (step G2), in a column with GUI_COL_EDIT whose model has set: F2 (the text kept, the caret at its end), and
   with GUI_GRID_CELLS typing (the text replaced), Enter or a double click, begin it in the current cell; the toolkit's
   own widget for the kind is put over the cell (a field with no border, a choice with its list dropped, a date field
   with its calendar, a time field; a check needs none: Space or a press on its box turns it). Enter commits it and goes
   down, Tab across (Shift+Tab back), leaving the grid commits it, Esc leaves the cell as it was; a field's Up and Down
   commit and go up and down. The value goes to the model's set; taken, GUI_ON_CHANGE (gui_grid_cell: the cell
   changed); refused, the editor stays, showing the reason as a check's mark (parity plan V3). A number that isn't one
   or is out of its column's range, and a template partly filled, are refused so before set is asked.
   Rows (step G3): with GUI_GRID_ADD a gui_grid has a row more at its end, marked "*" (gui_grid_cell's row: the model's
   count), whose cells nobody is asked for: an edit begun there asks the model's add first, then goes on in the row
   added (Esc after it leaves that row, empty: the app's). With GUI_GRID_DELETE, Del asks the model's del for the rows
   chosen (or the current one). Ctrl+C copies the rows chosen (or the current one) as text: a line each, in their
   order, the cells of the columns shown as they are shown (a check's Yes or No), a tab between.
   A list with icon views too (Files') gets the grid in its details: gui_vlist_grid.
   (Step G4) A grid without GUI_GRID_CELLS edits as a list's names are edited (Explorer's, a ListView's labels): F2,
   gui_grid_edit and (with GUI_GRID_SLOW) a slow second press on the row chosen alone begin it with the text chosen
   whole, so that what is typed replaces it; Enter commits it and stays on the row; Tab commits it and goes on to the
   row's next editable cell (Shift+Tab back): an editor there, or a check's cell framed while Space turns it, until
   Tab goes past the last or Esc. In the icon views of a list made a grid by gui_vlist_grid, column 0 is the name under
   or beside each icon, edited there. gui_grid_show shows and hides a column after the grid is made; a drag over the
   detail view shows where its drop would go, as a list's. */
#define GUI_CELL_TEXT   0               /* a column's kind */
#define GUI_CELL_NUMBER 1
#define GUI_CELL_CHECK  2
#define GUI_CELL_CHOICE 3
#define GUI_CELL_DATE   4
#define GUI_CELL_TIME   5
#define GUI_COL_EDIT    0x01            /* (a column's flags) its cells can be edited */
#define GUI_COL_RIGHT   0x02            /* its cells' text at their right (a number's is) */
#define GUI_COL_SORT    0x04            /* a press on its head asks the app to sort by it (GUI_ON_SORT) */
#define GUI_COL_HIDDEN  0x08            /* not shown */
#define GUI_COL_SECONDS 0x10            /* a time's seconds shown */
#define GUI_COL_OWN     0x20            /* (parity plan S5) its cells drawn by the grid's owner-draw hook
                                           (gui_owner_draw: GUI_PART_CELL), still edited, sorted and copied as its
                                           kind */
/* (the app's: frozen; an array of them, stepped through by the first one's size, which is never less than this
   structure's) A column. What the toolkit keeps it copies, but for items, which it keeps the app's. */
struct gui_column {
    unsigned size;                      /* sizeof (struct gui_column) */
    const char *head;                   /* its head's text (GUI_T'd: a table's, GUI_N in the app) */
    int kind;                           /* GUI_CELL_ */
    int width;                          /* pixels (0: 100) */
    unsigned flags;                     /* GUI_COL_ */
    long long min, max;                 /* a number's least and most (both 0: any) ... */
    int decimals;                       /* ... and its places after the region's decimal mark (the cell's number is
                                           in those units: 1234 with 2 is 12.34) */
    const char *const *items;           /* a choice's, NULL-ended (the app's to keep) */
    const char *tmpl;                   /* a text's template (gui_field_template's), shown and edited by it; NULL:
                                           none */
};
#define GUI_CELL_LOCKED 0x01            /* (a cell's flags) not to be edited, in an editable column */
#define GUI_CELL_ERROR  0x02            /* it shows the mark of a value that is wrong, why its reason */
#define GUI_CELL_EMPTY  0x04            /* (G4) nothing shown, whatever its kind (a folder's size, a check where there
                                           is no value), and not to be edited */
/* (filled by the app's callback: the toolkit clears it first, so new fields come at its end) A cell's content. */
struct gui_cell {
    const char *text;                   /* a text's (the model's to keep until it is next asked); with a template,
                                           its value (the places' characters) */
    long long number;                   /* a number's, in its column's decimals */
    int on;                             /* a check's */
    int item;                           /* a choice's: its place in the column's items */
    int date;                           /* a date's, yyyymmdd */
    int time;                           /* a time's, hhmmss */
    const unsigned char *icon;          /* a GUI_ICON_W icon before its text, or NULL */
    unsigned rgb;                       /* its text's colour: 0 the theme's; GUI_STYLE_ROLE(r) a role's;
                                           GUI_CELL_RGB(c) a colour of its own */
    unsigned flags;                     /* GUI_CELL_ */
    const char *why;                    /* GUI_CELL_ERROR's reason */
};
#define GUI_CELL_RGB(c) (0xFC000000u | ((c) & 0xFFFFFFu))
/* (the app's: frozen, its size first) The grid's model. */
struct gui_grid_model {
    unsigned size;                      /* sizeof (struct gui_grid_model) */
    int (*count)(void *ctx);            /* the rows there are now */
    unsigned long (*id)(void *ctx, int row);   /* a row's id, whatever place it has (not 0, nor ~0: the new row's) */
    void (*cell)(void *ctx, int row, int col, struct gui_cell *out);   /* a cell's content (col: the model's) */
    int (*set)(void *ctx, int row, int col, const struct gui_cell *in, char *why, int room);  /* a cell edited: in has
                                           its kind's field (a text's text, with a template its value); 0 taken, or
                                           -1 with the reason in why (a line, room bytes). NULL: nothing editable */
    int (*add)(void *ctx, int at);      /* (GUI_GRID_ADD) a row added, empty, for an edit begun in the new row (at:
                                           the count): its place, or -1 (refused). NULL: no new row */
    int (*del)(void *ctx, const unsigned long *ids, int n);    /* (GUI_GRID_DELETE) Del on the rows with those ids:
                                           0 gone (the app may ask the user first), or -1 kept */
    int (*find)(void *ctx, unsigned long id);  /* the place of the row with that id now, or -1 (NULL: the grid looks
                                           a screen either side of where it was) */
    void *ctx;
};
struct gui_widget *gui_grid(struct gui_widget *parent, const struct gui_column *cols, int n,
                            const struct gui_grid_model *model);       /* (new function) */
int gui_vlist_grid(struct gui_widget *w, const struct gui_column *cols, int n, const struct gui_grid_model *model);
                                        /* (new function) a virtual list's detail view made a grid (its gui_model
                                           still has the rows' ids, the icon views and typing's search): 0, or -1 */
#define GUI_GRID_CELLS  0x01            /* the current cell framed in the current row: Left and Right go from cell to
                                           cell, Home and End to the row's first and last, Ctrl+Home and Ctrl+End to
                                           the first and last row (without it the current row is framed as in a list,
                                           and Left and Right scroll across) */
#define GUI_GRID_LINES  0x02            /* lines between the cells */
#define GUI_GRID_ADD    0x04            /* (a gui_grid's) a new row at the end: the model's add */
#define GUI_GRID_DELETE 0x08            /* Del deletes the rows chosen: the model's del */
#define GUI_GRID_SLOW   0x10            /* (G4) a slow second press on the row chosen alone (not a double click: begun
                                           after the double click's time) edits the cell pressed, Explorer's rename */
void gui_grid_flags(struct gui_widget *w, unsigned flags);     /* (new function) GUI_GRID_ */
void gui_grid_show(struct gui_widget *w, int col, int on);     /* (new function; G4) the model's column col shown or
                                           hidden (GUI_COL_HIDDEN) now: an edit in it committed first, the current
                                           column moved off it */
void gui_grid_frozen(struct gui_widget *w, int n);     /* (new function) the first n columns shown kept at the left
                                           while the rest scroll across */
int gui_grid_cell(struct gui_widget *w, int *row, int *col);   /* (new function) the current cell: its row's place
                                           and its column (the model's); 0, or -1 with no current row */
void gui_grid_go(struct gui_widget *w, int row, int col);      /* (new function) the current cell (its row chosen
                                           alone, as gui_vlist_set; col the model's), shown */
int gui_grid_edit(struct gui_widget *w, int row, int col);     /* (new function) an edit begun by the app in that cell
                                           (made the current one, as by F2): 0, or -1 (not editable, or an edit under
                                           way refused) */
void gui_grid_cell_error(struct gui_widget *w, unsigned long id, int col, const char *why);    /* (new function) the
                                           app's mark on a cell (its row's id, the model's column): framed in the error
                                           colour with the glyph, as a check's (V3), why its tooltip; NULL: none */

/* ---- owner-drawn items (docs/v1/toolkit-parity-plan.md 6, step S5; WinForms' DrawMode, DrawItem and MeasureItem): the
   app draws a widget's items itself:
     - a list's rows (gui_list, gui_vlist: the detail view, each row whole; the icon views stay the toolkit's);
     - a grid's cells in its columns with GUI_COL_OWN (the other columns the toolkit's): each still edited, sorted and
       copied as its kind;
     - a combo box's and a choice's dropped list's items, and a choice's closed box (its item now; a combo box's is the
       field typed in, the toolkit's);
     - tabs' titles (in a strip, or GUI_TABS_LIST's list);
     - a menu's items (gui_menu_owner_draw: a menu bar's, a pop-up, a context menu; separators stay the toolkit's).
   draw is told each item as it is drawn (struct gui_item: a surface clipped to the item, its rectangle, what it is,
   its state, the colours and font the toolkit would draw it in). Unless GUI_OWN_ALL, the toolkit has drawn the item's
   ground first (a chosen row's or a hot item's colour) and draws the focus's dots after, so the hook draws its
   content, in it->fg on it->bg. With GUI_OWN_ALL the toolkit draws nothing of the item: the hook its ground and its
   focus too. What isn't the item's stays the toolkit's either way: a tab's shape and close box, a choice's box and drop
   arrow, a submenu's arrow, a grid's lines and its chosen row's colour, a check's mark. draw returns 1 if it drew the
   item, 0 for the toolkit's own drawing of it; gui_item_default draws parts of the toolkit's for a hook that adds to
   them.
   measure (NULL: the toolkit's sizes) is told an item with it->height the toolkit's height for it and it->width its
   text's width (the room the toolkit makes for it: what else it draws round it is added, a menu's tick and shortcut,
   a tab's icon and close box, a choice's arrow), and may change them: with GUI_OWN_VARIABLE for each item (it->index
   its place), else once for every item (it->index -1). A list's rows take their height (scrolling stays by rows: the
   rows on the screen are measured, and the list's last screen's, where its scroll bar ends; never all of them), a
   dropped list's items and a menu's their height (a menu's and a choice's items their width too: the widest sizes
   the menu and the choice), tabs' titles their width (the strip's height is the toolkit's). A grid's cells and a
   choice's closed box aren't measured: the grid's rows and the box keep the toolkit's height.
   Both run in the widget's styled look (a style's font and colours in force, as for a canvas's draw), on the window's
   thread, and change none of the widget's items. Keys, typing's search, what is chosen and what the widget tells the
   app are as without a hook. */
#define GUI_PART_ROW  1                 /* (a gui_item's part) a list's row */
#define GUI_PART_CELL 2                 /* a grid's cell, in a column with GUI_COL_OWN */
#define GUI_PART_LIST 3                 /* an item of a combo box's or a choice's dropped list */
#define GUI_PART_BOX  4                 /* a choice's closed box: the item chosen */
#define GUI_PART_TAB  5                 /* a page's title in tabs */
#define GUI_PART_MENU 6                 /* a menu's item */
#define GUI_IS_CHOSEN   0x01            /* (a gui_item's state) chosen: a list's row, a cell's row, the item a choice
                                           or a combo box has, the tab whose page shows, a choice's box */
#define GUI_IS_FOCUS    0x02            /* the keyboard's: a list's current row, a grid's current cell, the tab or the
                                           choice, with the keyboard; the item the arrows are on in a dropped list or a
                                           menu */
#define GUI_IS_HOT      0x04            /* the item under the pointer or the arrows in a dropped list or a menu (its
                                           ground the chosen colour) */
#define GUI_IS_DISABLED 0x08            /* its widget disabled, a row dimmed (gui_vrow's dim), a menu's item off */
#define GUI_IS_CHECKED  0x10            /* a menu's item ticked, a grid's check cell on */
/* (the toolkit's, filled by it for the app's hook: cleared first, so new fields come at its end) An item to draw or
   measure. */
struct gui_item {
    struct gfx_surface *s;              /* (draw) the surface, clipped to the item and to what is drawn again; (measure)
                                           NULL */
    struct gfx_rect r;                  /* (draw) the item's rectangle, in the window's coordinates */
    struct gui_widget *w;               /* the list, grid, combo box, choice or tabs it is in; NULL: a menu's */
    struct gui_menu *menu;              /* a menu's item: its menu; else NULL */
    void *ctx;                          /* gui_owner_draw's (gui_menu_owner_draw's) ctx */
    int part;                           /* GUI_PART_ */
    int index;                          /* its place: the row's, the item's, the page's, the menu's item's; (measure)
                                           -1: one size for every item */
    int col;                            /* a cell's column (the model's); else 0 */
    unsigned long id;                   /* a row's id, a menu's item's id; else 0 */
    unsigned state;                     /* GUI_IS_ */
    const char *text;                   /* its text as the toolkit shows it (a row's first cell, a cell's as shown, an
                                           item's, a title, a menu's item's with its "&"), or NULL */
    const unsigned char *icon;          /* its icon (a row's, a cell's, a title's, a menu's item's), or NULL */
    const char *shortcut;               /* a menu's item's shortcut ("Ctrl+S"), or NULL */
    const struct gui_vrow *row;         /* a list's row as its model gave it (its cells, icon, dim), or NULL */
    const struct gui_cell *cell;        /* a grid's cell as its model gave it, or NULL */
    unsigned fg, bg;                    /* (draw) the colours the toolkit would draw its text in and its ground in */
    const struct gfx_font *font;        /* the font the toolkit would draw its text in (a chosen title's: gui_bold) */
    int width, height;                  /* (measure) its text's width and its height, the toolkit's: the hook's to
                                           change; (draw) r's */
};
#define GUI_OWN_ALL      0x01           /* (gui_owner_draw's flags) the hook draws each item whole: its ground and its
                                           focus too */
#define GUI_OWN_VARIABLE 0x02           /* measure is told each item (else once, for every item) */
struct gui_menu;
/* (new function) w's items drawn by draw and measured by measure (both NULL: the toolkit's again): w a list, a grid, a
   combo box, a choice or tabs. 0, or -1 for another widget (or no memory). w is laid out and drawn again. */
int gui_owner_draw(struct gui_widget *w, unsigned flags, int (*draw)(struct gui_item *it),
                   void (*measure)(struct gui_item *it), void *ctx);
/* (new function) m's items so, from the next time it opens (m a menu bar's, gui_menu_new's or a submenu: each menu its
   own). 0, or -1 (no memory). */
int gui_menu_owner_draw(struct gui_menu *m, unsigned flags, int (*draw)(struct gui_item *it),
                        void (*measure)(struct gui_item *it), void *ctx);
#define GUI_DRAW_GROUND  0x01           /* (gui_item_default's parts) the item's ground: a chosen row's or a hot item's
                                           colour, the current cell's frame */
#define GUI_DRAW_CONTENT 0x02           /* what the toolkit shows of it: its text, icon, cells, tick, shortcut */
#define GUI_DRAW_FOCUS   0x04           /* the focus's dots, if it is the keyboard's */
/* (new function) In draw: those parts of the item drawn as the toolkit draws them, in it->r with it->fg and it->font
   (it: the item the hook was told, as it was told it). */
void gui_item_default(struct gui_item *it, unsigned parts);

/* ---- data binding (docs/v1/toolkit-parity-plan.md 4, steps B1-B3; WinForms' Binding and BindingSource): widgets
   bound to the app's values, so that no app copies them both ways by hand. A binder (opaque; its window's, gone with
   it) holds bindings that are applied, reverted and asked whether changed together; a window may have several. A
   widget shows its value as soon as it is bound. What the user changes in it is the binder's, not yet written:
   written by gui_bind_apply (a dialog's OK, an Apply button), or with GUI_BIND_NOW as the widget is left. Two widgets
   bound to one value follow each other at once.
   The widget's kind decides the shape: a check box is 0 or 1; a spin box, a slider or a progress bar a number; a
   choice its item (a number's place among its items, a text's the item of that text); a field, a combo box, the
   editor or a label text; a date field or a calendar yyyymmdd, a time field hhmmss. Between a number and a text a
   format comes (gui_bind_format), or a value's own (struct gui_value).
   What is written passes the widget's checks first (V3's: its own check, its template, then the binding's: the
   format's form, a text's room, the value's check): a value that fails isn't written, and its widget shows the mark
   (a refusal as it is written, the value's set's reason, shows as gui_error's). GUI_ON_CHANGE and _SELECT reach the
   widget's `on` as before, once the binder has the value. C has no change notices: a value the app changes in its
   code shows only when the app says so (gui_bind_changed); the binder never polls. */
struct gui_binder;
#define GUI_BIND_NOW 1                  /* (gui_binder's flags) a value written as its widget is left, if it passes its
                                           checks; without it, by gui_bind_apply */
struct gui_binder *gui_binder(struct gui_window *win, unsigned flags);  /* (new function) a binder for win's widgets,
                                           freed with win; NULL: no memory */
/* Values (each a new function): w bound to it and showing it; 0, or -1 (a widget that can't show such a value, one
   bound in another binder, no memory). A widget bound again is bound anew. */
int gui_bind_int(struct gui_binder *b, struct gui_widget *w, int *value);
int gui_bind_text(struct gui_binder *b, struct gui_widget *w, char *text, int room);  /* (room: bytes, the NUL's
                                           among them; a field takes room - 1 characters at most) */
int gui_bind_flag(struct gui_binder *b, struct gui_widget *w, unsigned *flags, unsigned bit);  /* a check box: bit
                                           set in *flags or not */
/* (the app's: frozen, its size first) A value of the app's own, as text (a number's in its digits, a date's
   yyyymmdd). The structure is kept, not copied. */
struct gui_value {
    unsigned size;                      /* sizeof (struct gui_value) */
    void (*get)(void *ctx, char *out, int room);       /* the value now, at most room - 1 bytes and a NUL */
    int (*set)(void *ctx, const char *value, char *why, int room);     /* the value written: 0, or -1 refused with
                                           the reason (a line) in why */
    void (*format)(void *ctx, const char *value, char *out, int room);  /* the value as a text widget shows it
                                           (NULL: as it is) */
    int (*parse)(void *ctx, const char *shown, char *out, int room, char *why, int wroom);     /* ... and back: 0,
                                           or -1 with the reason (NULL: as typed) */
    int (*check)(void *ctx, const char *value, char *why, int room);   /* 0 right, -1 wrong with the reason (NULL:
                                           any) */
    void *ctx;
};
int gui_bind_value(struct gui_binder *b, struct gui_widget *w, const struct gui_value *v);
/* Formats: how a number bound to a text widget (a field, a combo box, a label) is shown and read back. */
#define GUI_FMT_PLAIN  0                /* its digits (with decimals: that many places after the region's mark) */
#define GUI_FMT_NUMBER 1                /* the region's thousands and decimal marks, decimals places ("12,345.67") */
#define GUI_FMT_SIZE   2                /* bytes: "512 bytes", "1.5 KB", "20.0 MB" (read back with or without a unit:
                                           "2 MB", "2048") */
#define GUI_FMT_DATE   3                /* a date, yyyymmdd, as the region writes it */
#define GUI_FMT_TIME   4                /* a time, hhmmss, as the time field shows it (decimals 1: with seconds) */
int gui_bind_format(struct gui_binder *b, struct gui_widget *w, int fmt, int decimals);       /* (new function) w's
                                           binding's format: 0, or -1 (w not bound in b) */
void gui_bind_changed(struct gui_binder *b, const void *value); /* (new function) the app changed that value in
                                           code (the pointer it was bound with): every widget bound to it shows it
                                           again, a change of the user's not yet written given up */
int gui_bind_apply(struct gui_binder *b);       /* (new function) every changed value checked, then written, in the
                                           order the values were first bound (B4: one bound last is written last, the
                                           Control Panel's screen mode): 0; -1 with nothing written, each wrong widget
                                           marked and the first revealed (gui_reveal); or -1 when a value's set
                                           refused it (its widget marked, the others written) */
void gui_bind_revert(struct gui_binder *b);     /* (new function) what the user changed given up: each widget shows
                                           its value again, its mark gone */
int gui_bind_dirty(struct gui_binder *b);       /* (new function) 1: something the user changed isn't written yet */
void gui_bind_touch(struct gui_binder *b);      /* (new function; B4) the user changed something the app keeps for
                                           b's window in no bound widget (a list edited through dialogs, a record
                                           removed): b dirty, its Apply button (gui_bind_enable) enabled, until a
                                           gui_bind_apply that writes everything, or gui_bind_revert. The app writes
                                           its own after gui_bind_apply, and touches again what it couldn't */
void gui_bind_refresh(struct gui_binder *b);    /* (new function) every value read again: the widgets the user hasn't
                                           changed show it */
void gui_bind_enable(struct gui_binder *b, struct gui_widget *w);       /* (new function) w (an Apply button)
                                           enabled only while gui_bind_dirty (NULL: none) */
/* (B2; new function) w bound to a GLOS.CFG setting ("program NAME.EXT" for a program's profile), made to fit it from
   the toolkit's copy of the schema (sdk/config's cfg_find: GUI.SHL's own for an app on the shared toolkit, so the
   running GLOS's; the app's for one linked with libgui.a): a choice's or a combo box's items (when it has none of its
   own), a spin box's or a slider's range, a field's length; a check box for a setting of two words (on|off, 0|1: its
   other words kept while the box isn't changed). Read by glos_setting_get, checked by cfg_check (as SET checks it: its
   reason the mark), written by glos_setting_set (a refusal of GLOS's, its why, the mark too). Its tooltip, if it has
   none, says what the setting does and when a change takes effect. The binder watches the setting's section
   (glos_setting_watch: GLOS_EV_SETTING, which the app's gui_on_event still gets; past GLOS_WATCH_MAX sections, B4,
   every section, as GLOS allows): a change made elsewhere (glos config
   set, another app) shows at once in a widget the user hasn't changed; one the user has changed keeps the user's, and
   the window's status bar says the setting changed meanwhile. 0, or -1 (no such setting, a widget that can't show
   it). */
int gui_bind_setting(struct gui_binder *b, struct gui_widget *w, const char *section, const char *key);
/* (B3) Collections (WinForms' BindingSource over a list): an array of the app's elements, its table, bound to a grid
   (gui_bind_grid: its cells are the elements' members, edited in place; the toolkit sorts it, by an index over the
   array that rows coming and going keep; new rows and Del through the table's add and del), to a list's, a choice's or
   a combo box's items (gui_bind_items), and to a form of its current element: widgets bound to its members follow the
   element the grid, the list or the choice has chosen (master-detail). What the user changes in a member's widget is
   written into the current element as any value is (Apply, or as it is left with GUI_BIND_NOW), and at the latest when
   another element is chosen: a member that is wrong then holds the choice back (its widget revealed and marked). The
   grid writes a cell into its element as it is committed. A table the app changes in code (an element added, a member
   set) shows when the app says so: gui_bind_changed with the table, its array or its count. */
/* (the app's: frozen; in an array stepped through by its table's member_size, which is never less than this
   structure's size) A member of each element. */
struct gui_member {
    const char *head;                   /* its grid column's head (GUI_N in the app) */
    int kind;                           /* GUI_CELL_ (a grid column's kind) */
    unsigned offset;                    /* where it is in an element (offsetof) ... */
    unsigned room;                      /* ... and its size: a text's char array; a number's, a check's, a choice's
                                           item's, a date's (yyyymmdd) or a time's (hhmmss) signed integer of 1, 2,
                                           4 or 8 bytes */
    int width;                          /* its column's width in a grid (0: 100) */
    unsigned flags;                     /* GUI_COL_ (GUI_COL_EDIT: a grid edits it; GUI_COL_SORT: its head sorts the
                                           grid, the toolkit's doing) */
    long long min, max;                 /* a number's least and most (both 0: any) ... */
    int decimals;                       /* ... and its places after the region's mark */
    const char *const *items;           /* a choice's items, NULL-ended (the app's to keep) */
    const char *tmpl;                   /* a text's template (gui_field_template's) */
    int (*check)(void *ctx, const void *element, const char *value, char *why, int room);  /* its own check, the
                                           value as text (a number's digits): 0, or -1 with the reason. NULL: any */
};
/* (the app's: frozen, its size first) An array of the app's elements. The structure is kept, not copied: its address
   names the table. */
struct gui_table {
    unsigned size;                      /* sizeof (struct gui_table) */
    void *base;                         /* the array; or NULL, and ... */
    void **at;                          /* ... the app's pointer to it, for an array that moves (realloc'd) */
    int *count;                         /* how many elements it has now */
    unsigned stride;                    /* an element's size (sizeof) */
    const struct gui_member *members;
    int nmembers;
    unsigned member_size;               /* sizeof (struct gui_member) */
    int (*add)(void *ctx);              /* an element added at the end, as a new one is (*count one more; the array
                                           may move): its place, or -1. NULL: none added */
    int (*del)(void *ctx, const int *places, int n);   /* the elements at those places (rising) taken out, those after
                                           them moved down (*count n less): 0, or -1 kept (the app may ask the user
                                           first). NULL: none deleted */
    void *ctx;
};
struct gui_widget *gui_bind_grid(struct gui_binder *b, struct gui_widget *parent, const struct gui_table *t);
                                        /* (new function) a grid of t's elements, a column a member: GUI_GRID_CELLS and
                                           _LINES, _ADD with an add and _DELETE with a del (gui_grid_flags may change
                                           them); NULL refused */
int gui_bind_items(struct gui_binder *b, struct gui_widget *w, const struct gui_table *t, int member);
                                        /* (new function) a list's (made by gui_list), a choice's or a combo box's items:
                                           each element's member, in the array's order. A list's or a choice's choice is
                                           the table's current element; a choice also bound to a value (an element's
                                           place: a lookup) and a combo box only offer them. 0, or -1 */
int gui_bind_member(struct gui_binder *b, struct gui_widget *w, const struct gui_table *t, int member);
                                        /* (new function) w bound to that member of the current element, made to fit
                                           it (a choice's items, a spin box's range, a field's room and template); w
                                           greyed while there is none. 0, or -1 */
int gui_bind_current(struct gui_binder *b, const struct gui_table *t);  /* (new function) the current element's
                                           place in the array, or -1 (none, or t not bound in b) */
int gui_bind_go(struct gui_binder *b, const struct gui_table *t, int element);  /* (new function) that element made
                                           the current one, as by the user: 0, or -1 (none such, or held back by a
                                           wrong member) */

struct gui_node;
struct gui_widget *gui_tree(struct gui_widget *parent);
struct gui_node *gui_tree_add(struct gui_widget *w, struct gui_node *parent, const char *text,
                              const unsigned char *icon, void *user, int may_have_children);
void gui_tree_expand(struct gui_widget *w, struct gui_node *n, int open);      /* its `on` is told (GUI_ON_CHANGE)
                                           before a node opens, to add its children then */
void gui_tree_clear(struct gui_widget *w, struct gui_node *n);  /* n's children (NULL: everything) */
struct gui_node *gui_tree_get(struct gui_widget *w);
void gui_tree_set(struct gui_widget *w, struct gui_node *n);
struct gui_node *gui_tree_opening(struct gui_widget *w);        /* in GUI_ON_CHANGE: the node opening (or asked
                                           again: gui_tree_refresh; NULL: the top's) */
void *gui_node_user(struct gui_node *n);
const char *gui_node_text(struct gui_node *n);
struct gui_node *gui_node_parent(struct gui_node *n);
struct gui_node *gui_tree_child(struct gui_widget *w, struct gui_node *n, const char *text);     /* n's child by its
                                           text (n NULL: the top's), or NULL */
void gui_tree_refresh(struct gui_widget *w, struct gui_node *n);       /* (new function) n's children (NULL: the
                                           top's) asked for again as when it opens (its `on` told GUI_ON_CHANGE,
                                           gui_tree_opening n), if they have been (it opened, or was given some; else
                                           nothing: asked for when it opens). While it is told, the old ones are still
                                           there to gui_tree_child (one's user may be taken over). A new one with an
                                           old one's text is that node still (its icon and user the new one's): open
                                           or shut as it was, with what was under it. The others go, with all under
                                           them; the chosen node with them: the nearest above it left is chosen */

/* ---- tiles (2026-12-11; sdk/gui/tiles.c; the Start menu's): an app's things as tiles in groups, each group under
   its name; a small tile is a cell (its big icon: its name the tooltip), a medium one two cells by two (its big icon
   over its name). As many cells across as fit; a group's tiles in the model's order, each at the first free place
   after the one before (small ones fill in beside medium ones). The arrows go to the nearest tile that way, Home
   and End to the first and last; Enter or a double press: GUI_ON_ACTIVATE; the current tile changed:
   GUI_ON_SELECT. A tile dragged (with a move function) is let go before another, at a group's end, or below the
   last group (a new one): the model's move says where; the app moves it and calls gui_tiles_changed. */
#define GUI_TILE_SMALL  0
#define GUI_TILE_MEDIUM 1
struct gui_tile {
    const char *text;
    const unsigned char *icon, *big;    /* GUI_ICON_W and GUI_BIG_W pictures (NULL: none) */
    int group;                          /* its group's number, 0 to the model's groups less 1 */
    int size;                           /* GUI_TILE_ */
    unsigned long id;                   /* the app's, not 0 (the current tile is kept by it across changes) */
};
struct gui_tiles_model {
    int (*count)(void *ctx);
    void (*tile)(void *ctx, int i, struct gui_tile *out);
    int (*groups)(void *ctx);           /* (NULL: one) */
    const char *(*group)(void *ctx, int g);     /* its name ("" or NULL: none shown) */
    void (*move)(void *ctx, int i, int group, int at); /* (NULL: no dragging) tile i let go in group (groups(): a
                                           new one), before that group's at-th other tile (their count: at its end) */
    void *ctx;
};
struct gui_widget *gui_tiles(struct gui_widget *parent, const struct gui_tiles_model *m);
void gui_tiles_changed(struct gui_widget *w);  /* the tiles or the groups changed: laid out again */
int gui_tiles_get(struct gui_widget *w);       /* the current tile, or -1 */
unsigned long gui_tiles_id(struct gui_widget *w);
void gui_tiles_set(struct gui_widget *w, int i);       /* (no GUI_ON_SELECT) */

/* ---- choosing one of a few */
struct gui_widget *gui_choice(struct gui_widget *parent, int chars);   /* a button that drops a list down */
void gui_choice_add(struct gui_widget *w, const char *text);
void gui_choice_clear(struct gui_widget *w);

/* ---- commands (toolkit 2; docs/v1/toolkit-2.md 1): what the app can be asked to do, each set once for its
   window; menus and toolbars show them, and follow when one changes. on_command is told the id. */
void gui_command(struct gui_window *w, int id, const char *text, const char *shortcut, const unsigned char *icon,
                 const char *tip);      /* made, or changed: "&Save", "Ctrl+S" (or NULL), a GUI_ICON_W icon (or NULL:
                                           kept by the caller), a tooltip (or NULL) */
void gui_command_enable(struct gui_window *w, int id, int on);
void gui_command_check(struct gui_window *w, int id, int on);  /* a tick in a menu, a toolbar's button held in */
void gui_command_radio(struct gui_window *w, int id, int on);  /* one of a group: a dot when it is the one chosen */
unsigned gui_command_state(struct gui_window *w, int id);      /* GUI_CS_ */
#define GUI_CS_OFF     1                /* it can't be used now */
#define GUI_CS_CHECKED 2
#define GUI_CS_RADIO   4
/* (2026-12-11) w's on_command(id) run once the event or idle turn under way is over, as a menu's choice is (after
   its menu has gone): for what is not to be done inside the caller, a modal dialog wanted by an idle function or a
   widget's event (the Web Reader's question from a fetch that came). In order; eight may wait: 0, or -1 when they
   do already. */
int gui_post_command(struct gui_window *w, int id);

/* ---- the toolbar (toolkit 2; docs/v1/toolkit-2.md 7): a bar under the menu bar whose buttons show commands:
   an icon (and the text, if asked for; the text alone where a command has no icon), greyed while the command
   can't be used, held in while it is checked. What doesn't fit goes into a menu at the bar's end. */
struct gui_widget *gui_toolbar(struct gui_window *win);        /* the window's (made at the first call) */
void gui_toolbar_command(struct gui_widget *bar, int id);
void gui_toolbar_sep(struct gui_widget *bar);
void gui_toolbar_text(struct gui_widget *bar, int on);         /* the commands' texts beside their icons */

/* ---- menus */
struct gui_menu;
struct gui_menubar *gui_menubar(struct gui_window *w);
struct gui_menu *gui_menu(struct gui_menubar *bar, const char *title);
struct gui_menu *gui_menu_new(void);    /* for gui_popup_menu */
void gui_menu_item(struct gui_menu *m, const char *text, int id, const char *shortcut);  /* "Ctrl+S", "F3", "Del" */
void gui_menu_command(struct gui_menu *m, int id);      /* an item that shows the window's command of that id */
void gui_menu_sep(struct gui_menu *m);
struct gui_menu *gui_menu_sub(struct gui_menu *m, const char *text);   /* an item that opens a menu of its own
                                           beside it (Right or Enter, the mouse; Left or Esc closes it): that menu,
                                           to be filled. It is freed with m */
void gui_menu_clear(struct gui_menu *m);               /* its items gone */
/* (parity plan S7) The standard Help menu, made at the menu bar's end (WinForms has none; every GLOS app's is alike):
     &Help Topics  F1     the guide at the program's own page (gui_help(NULL), as F1 does anywhere)
     ...                  the app's own items: those it adds to the menu returned go here, before the line
     ----
     Send a &Report...    GLOS's REPORTS.EXE /SEND (the Start menu's Send a Report, the Control Panel's)
     &About NAME          gui_about2 with `about` (kept, not copied: the app's while the menu bar lasts)
   Their ids, GUI_ID_HELP_TOPICS, _REPORT and _ABOUT, the toolkit acts on itself (chosen in the menu, by F1, through
   gui_post_command); an app that makes a command of one of them (gui_command: its text and shortcut its own) is told
   instead, as of any command of its own (Help's Help Topics is its own page). `about` NULL: About has the window's
   title for a name. The menu returned, or NULL (no bar). */
#define GUI_ID_HELP_TOPICS 0x7F01
#define GUI_ID_REPORT      0x7F02
#define GUI_ID_ABOUT       0x7F03
struct gui_about2;                      /* (below, with the dialogs) */
struct gui_menu *gui_help_menu(struct gui_menubar *bar, const struct gui_about2 *about);       /* (new function) */
void gui_menu_free(struct gui_menu *m);                /* a gui_menu_new one, gone */
void gui_menu_enable(struct gui_menu *m, int id, int on);
void gui_menu_check(struct gui_menu *m, int id, int on);
void gui_popup_menu(struct gui_window *w, struct gui_menu *m, int x, int y);    /* at x, y of w's client area */
void gui_context(struct gui_widget *w, struct gui_menu *m);    /* w's context menu (a gui_menu_new one; NULL: none):
                                           opened by the right button over w or what is in it, after the press
                                           has chosen what is under the pointer, and by the Menu key or Shift+F10
                                           while the keyboard is there, by the widget. Its `on` is told
                                           (GUI_ON_CONTEXT) first; the menu's commands are asked for as for any
                                           menu. The menu stays the app's to free */

/* ---- dialogs (modal) */
enum { GUI_OK = 1, GUI_CANCEL_R = 2, GUI_YES = 3, GUI_NO = 4 };
#define GUI_MB_OK     1
#define GUI_MB_OKCANCEL 2
#define GUI_MB_YESNO  3
#define GUI_MB_YESNOCANCEL 4
int gui_message(struct gui_window *owner, const char *title, const char *text, int buttons);    /* GUI_OK ... */
int gui_ask(struct gui_window *owner, const char *title, const char *prompt, char *buf, int room);  /* 1: OK */
int gui_ask_secret(struct gui_window *owner, const char *title, const char *prompt, char *buf, int room);   /* the
                                           same, the answer shown as stars as it is typed (a password) */
int gui_message_check(struct gui_window *owner, const char *title, const char *text, int buttons, const char *check,
                      int *checked);    /* (toolkit 2) with a check box under the text ("&Don't ask again", "Do
                                           this for &all"): its state in and out through *checked, the app's to
                                           keep */
struct gui_about {
    const char *name, *version, *copyright;
    const char *licence;                /* its text, or a line naming it */
    const char *const *credits;         /* what it uses, a line each ("stb_image 2.30: pictures, public domain"),
                                           NULL-ended; the toolkit's own fonts and icons are added */
    const unsigned char *icon;          /* a GUI_BIG_W icon, or NULL */
};
void gui_about(struct gui_window *owner, const struct gui_about *a);  /* (toolkit 2) */
/* (parity plan S7) About, the second form: the app's icon, name and version, a line or two of what it is, its
   copyright and licence, the third-party code it uses (the toolkit's own fonts and icons added, and the scaled fonts'
   when the program has made one), OK. Laid out by the text's size: its lines wrap at some fifty characters of the
   UI's font; taller than the screen holds, the credits scroll. The app's (5.4): frozen once released, its size
   first; read while the box shows (and, given to gui_help_menu, whenever About is chosen: kept, not copied). */
struct gui_about2 {
    unsigned size;                      /* sizeof (struct gui_about2): less is refused */
    const char *name;                   /* the app's name ("Calculator"): the box's title is "About NAME" */
    const char *version;                /* its version; NULL: GLOS's build ("Part of GLOS, build ...") */
    const char *description;            /* a line or two: what it is (NULL: none) */
    const char *copyright;              /* (NULL: none) */
    const char *licence;                /* its text, or a line naming it (NULL: none) */
    const char *const *credits;         /* the third-party code it uses, a line each ("stb_image 2.30 by Sean
                                           Barrett: pictures read; MIT or public domain"), NULL-ended (NULL: none) */
    const unsigned char *icon;          /* a GUI_BIG_W icon (gui_icon's); NULL: its owner window's own picture
                                           (gui_window_icon's) */
    struct gui_style *banner;           /* a strip across the box's top with the icon, name and version on it, drawn
                                           in this style (its picture, colours, font: S1-S3), counted while the box
                                           shows; NULL: none, the three on the box's own face */
    int banner_h;                       /* the strip's height at least, in pixels (0: what is on it) */
};
int gui_about2(struct gui_window *owner, const struct gui_about2 *a);  /* (new function) modal: 0 once it was
                                           closed; -1 refused (a size less than the structure's, no name) */
/* Undo (toolkit 2): an app's history of changes. A step is a name, the app's undo and redo functions and its data
   (bytes: what it holds, for the limit; drop frees it when the step goes). Steps pushed with the same merge key
   (not 0) within a second are one, merge folding the newer data into the older (1: folded). */
struct gui_undo;
struct gui_undo *gui_undo_new(unsigned limit_bytes);   /* (0: 256 KB of steps' data) */
void gui_undo_free(struct gui_undo *u);
void gui_undo_push(struct gui_undo *u, const char *name, void (*undo)(void *), void (*redo)(void *), void *data,
                   unsigned bytes, void (*drop)(void *), int (*merge)(void *into, void *data), unsigned key);
int gui_undo(struct gui_undo *u);                      /* 1 if a step was undone */
int gui_redo(struct gui_undo *u);
void gui_undo_to(struct gui_undo *u, int done);        /* undone or redone until so many steps are done */
const char *gui_undo_name(struct gui_undo *u, int redo);       /* the step Undo (redo: Redo) would act on, or NULL */
int gui_undo_steps(struct gui_undo *u, int *done);     /* the steps, and how many are done */
const char *gui_undo_step(struct gui_undo *u, int i);
void gui_undo_clear(struct gui_undo *u);               /* (a file saved or opened: a new start) */
void gui_undo_commands(struct gui_undo *u, struct gui_window *w, int undo_id, int redo_id);   /* the window's Undo
                                           and Redo commands kept named ("&Undo Fill", Ctrl+Z, Ctrl+Y) and enabled */
void gui_undo_watch(struct gui_undo *u, void (*fn)(struct gui_undo *u, void *ctx), void *ctx);       /* fn after
                                           every change to the history (a "changed" mark, the screen redrawn) */
struct gui_widget *gui_undo_list(struct gui_widget *parent, struct gui_undo *u);       /* the history list: a row
                                           a step, the undone ones marked; choosing a row undoes or redoes to it */
void gui_undo_list_set(struct gui_widget *list, struct gui_undo *u);   /* (new function; parity plan M3) the history
                                           list shows another history (an MDI app's active document's); NULL: none.
                                           A history a list shows is freed only once the list shows another */

/* Drag and drop (toolkit 2; on API 2.0's DND and CLIP). A source: offer fills t (a writing clipboard
   transaction: gui_clip_put_text, _image, _files, gui_clip_put) with what is chosen in w and returns 0 (-1: no
   drag); done hears what was done (GLOS_DND_MOVE: the app takes what was moved away; 0: nothing). A list starts a
   drag when its chosen rows are dragged. A target: the formats and effects w takes; drop gets where (a list: the
   row the drop goes before, 0 to its count; a tree: the row of the node under the pointer; -1: the whole widget),
   the data (a reading transaction: gui_drop_read, then glos_close) and the effect. Within one widget the effect
   is a move (a list's rows reordered). */
void gui_drag_source(struct gui_widget *w, unsigned effects, int (*offer)(struct gui_widget *w, glos_handle t),
                     void (*done)(struct gui_widget *w, unsigned effect));
void gui_drop_target(struct gui_widget *w, const unsigned *formats, int n, unsigned effects,
                     void (*drop)(struct gui_widget *w, int where, glos_handle data, unsigned effect));
void *gui_drop_read(glos_handle data, unsigned format, size_t *n);     /* a format's data (malloc'd), or NULL */
struct gui_widget *gui_drag_from(void);         /* the widget of this app's a drag under way came from, or NULL */

/* Finding text (toolkit 2): the matching every app's Find uses (sdk/gui/regex.c says what a regular expression
   may hold). */
#define GUI_FIND_CASE  1                /* case matters */
#define GUI_FIND_WORDS 2                /* whole words only */
#define GUI_FIND_REGEX 4                /* what is a regular expression */
#define GUI_FIND_BACK  8                /* the last that starts before `from` */
struct gui_found {
    int start, end;                     /* bytes in the text */
    int group[10][2];                   /* \0 (the whole) to \9: start and end, -1 if the group matched nothing */
};
int gui_match(const char *what, unsigned flags, const char *text, int len, int from, struct gui_found *f);
                                        /* 1 found (f filled), 0 not, -1 the expression is wrong */
int gui_match_replace(const char *with, unsigned flags, const struct gui_found *f, const char *text, char *out,
                      int room);        /* what replaces it (\0-\9, & with GUI_FIND_REGEX): its length, or -1 */

/* Find and Replace (toolkit 2): a modeless dialog over its window; the app is told what to do and searches its
   own text (best with gui_match), and puts its answer in the dialog (gui_find_say). The struct is the app's and
   lives as long as the dialog may: what was found and put and the flags stay in it between uses. */
enum { GUI_FIND_NEXT = 1, GUI_FIND_PREV, GUI_FIND_REPLACE, GUI_FIND_ALL };
struct gui_find {
    char what[128], with[128];          /* in and out */
    unsigned flags;                     /* GUI_FIND_CASE, _WORDS, _REGEX: in and out */
    int replace;                        /* 1: what to put in its place, Replace and Replace all too */
    void (*on_find)(struct gui_find *f, int what);     /* GUI_FIND_NEXT ... (what, with and flags are filled) */
    void *ctx;                          /* the app's */
    struct gui_window *w;               /* (the dialog's own, while it shows) */
    struct gui_widget *what_box, *with_box, *case_box, *words_box, *regex_box, *said;
};
void gui_find(struct gui_window *owner, struct gui_find *f);   /* shown (again: in front) */
void gui_find_say(struct gui_find *f, const char *text);       /* "Not found", "3 replaced" in the dialog */
void gui_find_close(struct gui_find *f);

/* Open and Save (toolkit 2): places (the drives, the recent folders), the folder in a combo box, the files in a
   virtual list (details or icons, sorted by a column), a filter, an optional preview the app draws, and saving,
   an optional format. path in: where to start (a folder, or a file there); out: the file. 1: chosen. o NULL (and
   gui_file_dialog): every file, no preview, no format. */
struct gui_file_opts {
    const char *const *filters;         /* "Pictures|*.BMP;*.PNG", ..., NULL-ended (NULL: every file) */
    int filter;                         /* in and out: the one chosen */
    const char *const *formats;         /* saving: "Text (CR LF)", ..., NULL-ended (NULL: no choice) */
    int format;                         /* in and out */
    const char *const *recent;          /* recent folders (the places, the folder's list), NULL-ended */
    int view;                           /* GUI_VIEW_DETAIL or GUI_VIEW_ICONS, in and out */
    void (*preview)(struct gui_widget *pane, struct gfx_surface *s, const char *path, void *ctx);   /* draws the
                                           chosen file in the pane (NULL: no pane) */
    void *ctx;
};
int gui_file_dialog_ex(struct gui_window *owner, const char *title, int save, char *path, int room,
                       struct gui_file_opts *o);
/* Fonts for an app's own text (toolkit 2): GLOS's three faces at three sizes (0 small, 9 pixels; 1 normal, 11; 2
   large, 14). gui_font_get: NULL for a face or a size out of range, and for the small or the large size when it
   isn't there (no FONTS.DAT beside the program, where the toolkit's small and large text want it, or no memory to
   read it). The normal size is built in and always there: an app's chain of fonts ends at gui_font_get(face, 1), or
   at gui_font, gui_bold or gui_mono, never at a NULL. (2027-01-01) A NULL passed on anyway doesn't fault: the text
   calls (gui_draw_text, gui_text_w, gui_char_w, gui_text_fit) take it for gui_font, gfx_text and gfx_text_width for
   gfx_font_ui; gui_label_style keeps the label's font; gui_editor_font and gui_term_font take the mono face. But a
   widget's own measures from the font an app holds (its height, its ascent) are the app's: DASH's faulted there. */
enum { GUI_FONT_SANS, GUI_FONT_BOLD, GUI_FONT_MONO };
struct gui_fontspec { int face, size; };
const struct gfx_font *gui_font_get(int face, int size);
/* (Parity plan R1, docs/v1/toolkit-parity-plan.md 1) Scaled fonts: the twelve TrueType faces GLOS installs
   (PDFFONTS.DAT beside the program, the PDF Viewer's stand-ins: Sans, Serif and Mono, each regular, bold, italic and
   bold italic; made from the Liberation fonts, SIL OFL 1.1) at px pixels to the em, GUI_FONT_PX_MIN to _MAX:
     - a struct gfx_font like any other (gfx_text, gfx_text_width, gui_label_style, gui_editor_font ...), the same
       pointer for the same face and size for the program's life;
     - its glyphs rasterised by the toolkit as they are first drawn (unhinted: the PDF Viewer's coverage, the pixels
       at least half covered in 1 bit), with [display] font_smoothing on smoothed at 16 and 32 bits, and kept in a
       cache of gui_font_budget's bytes (the least recently used dropped, made again when drawn);
     - its height the face's ascender and descender, rounded up; its advances whole pixels;
     - some 250 characters (ASCII, Latin-1, Windows' extras, a few signs): any other is drawn as the face's box.
   NULL for a family, style or size it can't have, without PDFFONTS.DAT, or without memory: the caller falls back to
   gui_font_get (at a size FONTS.DAT gives, NULL without it: then gui_font_get(face, 1)). The window's thread's, as
   gui_font. The bitmap faces stay the UI's own fonts; scaled ones are for styles (gui_style_font with a size in
   pixels) and documents. */
#define GUI_FAMILY_SANS   0x10
#define GUI_FAMILY_SERIF  0x20
#define GUI_FAMILY_MONO   0x30
#define GUI_FS_BOLD       0x100
#define GUI_FS_ITALIC     0x200
#define GUI_FONT_PX_MIN   4
#define GUI_FONT_PX_MAX   180                   /* (an advance is a byte: the faces' widest glyph is 1.39 ems) */
const struct gfx_font *gui_font_scaled(int family, unsigned style, int px);    /* (new function) style: GUI_FS_
                                           bits, or 0 */
/* The scaled fonts' glyph cache, in bytes, 64 KB to 16 MB (256 KB unless said): given before the first scaled font is
   made, its size; after, no more than that (one block, made with the first font: fonts point into it), and less
   drops every glyph. 0 asks. The budget in force, or -1: refused. */
int gui_font_budget(int bytes);         /* (new function) */
/* A face's TrueType bytes (family and style as gui_font_scaled's: include/glos/ttf.h reads them), read from
   PDFFONTS.DAT when first asked for and kept for the program's life, *len their count (len may be NULL); NULL when
   it isn't there. Any thread (under the C library's lock): the PDF Viewer's stand-ins are these. */
const unsigned char *gui_font_face(int family, unsigned style, unsigned long *len);    /* (new function) */
int gui_font_dialog(struct gui_window *owner, const char *title, struct gui_fontspec *f);     /* the faces, the
                                           sizes there are, and a line shown in the one chosen. f in and out. 1:
                                           chosen */
int gui_colour_dialog(struct gui_window *owner, const char *title, unsigned *rgb);     /* (toolkit 2) swatches (the
                                           basic sixteen, the theme's, the recent), a saturation-and-value square
                                           with a hue bar, RGB and HSV spin boxes, hex, old beside new. rgb in and
                                           out (00RRGGBBh). 1: chosen */
#define GUI_COLOUR_ALPHA 1              /* (toolkit 2) the colour has an alpha: AARRGGBBh, FFh opaque */
int gui_colour_dialog_ex(struct gui_window *owner, const char *title, unsigned *rgb, unsigned flags);
/* (toolkit 2) A button showing its colour (over a checkerboard with GUI_COLOUR_ALPHA) that opens the colour dialog;
   GUI_ON_CHANGE when another is taken. */
struct gui_widget *gui_colour_button(struct gui_widget *parent, unsigned rgb, unsigned flags);
unsigned gui_colour_get(struct gui_widget *w);
void gui_colour_set(struct gui_widget *w, unsigned rgb);
/* (toolkit 2) A palette: swatches in rows (`across` to a row); the left button takes the primary colour, the right
   (or Shift+Space) the secondary (GUI_ON_SELECT); a double click or Enter edits a swatch (GUI_ON_CHANGE). */
struct gui_widget *gui_palette(struct gui_widget *parent, const unsigned *colours, int n, int across);
unsigned gui_palette_get(struct gui_widget *w, int which);     /* 0: the primary colour, 1: the secondary */
unsigned gui_palette_colour(struct gui_widget *w, int i);
/* (toolkit 2) A canvas view: a document doc_w by doc_h units, at a zoom (a percentage, or 0: fitted, never
   enlarged), scrolled both ways (bars, the wheel; Shift+wheel across; Ctrl+wheel zooms about the pointer; the
   arrows, Page Up and Down, Home, End, + and - if the app leaves them), rulers if asked. The app's draw is given
   where the document is: a unit x is the screen's ox + x * num / den; doc is the part of the document that shows
   (in units), area the view's part of the screen. The app's event has the pointer in units (a drag keeps the mouse
   until let go; the middle button pans); it returns 1 if it took the event. GUI_ON_CHANGE: the zoom changed. */
struct gui_viewport {
    struct gfx_rect area, doc;
    int ox, oy, num, den, zoom;
};
struct gui_widget *gui_canvas_view(struct gui_widget *parent, int doc_w, int doc_h,
                                   void (*draw)(struct gui_widget *, struct gfx_surface *, const struct gui_viewport *),
                                   int (*event)(struct gui_widget *, struct gui_ev *, int x, int y));
#define GUI_CV_RULERS 1                 /* rulers along the top and the left, labelled in units */
#define GUI_CV_CENTRE 2                 /* a document smaller than the view in its middle (else at its corner) */
#define GUI_CV_RING   4                 /* the focus ring inside the view when it has the keyboard */
#define GUI_CV_TOOLS  8                 /* an image view whose left button is the app's (an editor's tools), not the
                                           view's own moving of the picture: the middle button still moves it */
void gui_cview_style(struct gui_widget *w, unsigned flags, int ruler_unit);    /* ruler_unit: labels at a multiple of it */
void gui_cview_size(struct gui_widget *w, int doc_w, int doc_h);
void gui_cview_zoom(struct gui_widget *w, int percent);        /* about the middle of what shows; 0: fitted */
int gui_cview_get_zoom(struct gui_widget *w);                  /* the percentage shown */
void gui_cview_cursor(struct gui_widget *w, int shape);        /* GLOS_CURSOR_: the pointer over the document */
void gui_cview_scroll(struct gui_widget *w, int doc_x, int doc_y);     /* that point to the view's corner */
/* (2026-11-23) The point at the view's corner, and how much of the document shows (its height), in document units:
   any of them may be NULL. */
void gui_cview_get_scroll(struct gui_widget *w, int *doc_x, int *doc_y, int *doc_h);
void gui_cview_scale(struct gui_widget *w, int num, int den);  /* exactly num/den: an app's own zoom steps */
void gui_cview_get_scale(struct gui_widget *w, int *num, int *den);
void gui_cview_on_event(struct gui_widget *w, int (*event)(struct gui_widget *, struct gui_ev *, int x, int y));
                                        /* the app's, before the view's own (the image view's keys; and
                                           (2026-12-11) its left button's press, which then moves no picture: a
                                           link pressed); nonzero: taken */
/* (toolkit 2) An image view: a canvas view of a picture (00RRGGBBh pixels, kept, not copied), fitted or at a zoom
   (gui_cview_zoom), centred; the left button pans it; + and - zoom, 0 fits, 1 shows it at its size. */
struct gui_widget *gui_image_view(struct gui_widget *parent);
void gui_image_view_mark(struct gui_widget *w, int x, int y, int mw, int mh);  /* a rectangle of the picture's
                                           pixels marked by dashes round it (a selection); mw 0: none */
void gui_image_view_mask(struct gui_widget *w, const unsigned char *mask, int x, int y, int mw, int mh);
                                        /* (2026-12-14) a selection of any shape: mw by mh bytes for the picture's
                                           pixels from x, y, not 0 where selected (kept, not copied: the app's until
                                           it marks another or none), marked by dashes along its edges. It takes
                                           gui_image_view_mark's place, as that takes its; NULL: none */
/* (toolkit 2) A property grid: names and values under groups that open and close, each value edited as its kind
   wants (text and numbers in a field over it, a yes-or-no ticked, a choice stepped, a colour and a font by their
   dialogs), the current one's help under the grid. GUI_ON_CHANGE: gui_prop_changed says which property. */
enum { GUI_PROP_TEXT, GUI_PROP_NUMBER, GUI_PROP_BOOL, GUI_PROP_CHOICE, GUI_PROP_COLOUR, GUI_PROP_FONT };
struct gui_prop {
    int kind;
    const char *text;                   /* TEXT (copied) */
    int value, min, max;                /* NUMBER; BOOL (0, 1); CHOICE (the item's place) */
    const char *const *items;           /* CHOICE: ending with NULL (kept, not copied) */
    unsigned rgb;                       /* COLOUR */
    struct gui_fontspec font;           /* FONT */
};
struct gui_widget *gui_propgrid(struct gui_widget *parent);
void gui_prop_group(struct gui_widget *w, const char *name);   /* the properties added after it are in it */
int gui_prop_add(struct gui_widget *w, const char *name, const char *help, const struct gui_prop *p);  /* its id */
const struct gui_prop *gui_prop_get(struct gui_widget *w, int id);
void gui_prop_set(struct gui_widget *w, int id, const struct gui_prop *p);
int gui_prop_changed(struct gui_widget *w);
void gui_prop_clear(struct gui_widget *w);      /* (new function; docs/v1/toolkit-parity-plan.md 7) every group and
                                           property gone (an edit under way not kept), to be filled again: another
                                           widget's properties (gui_props_fill) */
void gui_prop_refuse(struct gui_widget *w, const char *why);   /* (new function; parity plan S6) in the grid's
                                           GUI_ON_CHANGE: the change refused, why. The property is as it was; a value
                                           typed is given back in its field, marked (V3's mark: its frame, the glyph,
                                           why as its tooltip and on the status bar while it has the keyboard), to be
                                           put right or left by Esc; any other kind marks the grid */
/* (toolkit 2) A wizard: pages with Back, Next (Finish on the last) and Cancel; GUI_ON_CHANGE when the page shown
   changes, GUI_ON_ACTIVATE on Finish, GUI_ON_CLOSE on Cancel. Each page starts with Next usable. */
#define GUI_WIZ_STEPS 1                 /* the pages' titles listed down the left */
struct gui_widget *gui_wizard(struct gui_widget *parent, unsigned flags);
struct gui_widget *gui_wizard_page(struct gui_widget *w, const char *title, const char *text);   /* a box to fill */
void gui_wizard_go(struct gui_widget *w, int page);
int gui_wizard_at(struct gui_widget *w);
void gui_wizard_next_ok(struct gui_widget *w, int ok);
void gui_wizard_skip(struct gui_widget *w, int page, int skip);
/* (toolkit 2) A terminal: an xterm screen (sdk/gui/vt.c) as big as fits, lines_kept lines kept above it. The app
   feeds it what its program writes; send has what is typed or pasted (typed 1) and the screen's answers to the
   program's questions (typed 0); resize the screen's size when it changes; line a double-clicked line's text.
   Ctrl+Shift+C copies what the mouse chose, Shift+Ins and Ctrl+Shift+V paste, Shift+PgUp and PgDn look back.
   GUI_ON_CHANGE: the program set the title (gui_term_title). */
struct gui_term_cb {
    void (*send)(struct gui_widget *w, const char *data, int n, int typed);
    void (*resize)(struct gui_widget *w, int cols, int rows);
    void (*line)(struct gui_widget *w, int line, const char *text);
    /* (N6c) the program asked for a size, xterm's way (CSI 8;rows;cols t and CSI 4;height;width t): its columns
       and rows, its screen's pixels (0: not said). The app may resize its window to fit (gui_term_fit). */
    void (*want)(struct gui_widget *w, int cols, int rows, int px_w, int px_h);
    /* (N6e) GLOS's machine's program went into a graphics mode (on 1: ESC ] 7801 ; gfx ; id ; mode ; w ; h: JOB's
       FRAME has its picture, gui_term_picture shows it) or back to text (on 0). May be 0. */
    void (*gfx)(struct gui_widget *w, int on, unsigned id, const char *mode, int px_w, int px_h);
};
struct gui_widget *gui_terminal(struct gui_widget *parent, int lines_kept);
/* (N6e) A picture shown in place of the text (rgb: px_w by px_h 0x00RRGGBB, the app's, kept until another or NULL:
   the text again), at the grid's top left. The mouse's reports, while the program asks for them, are its pixels
   (?1016h) or the cells under them. */
void gui_term_picture(struct gui_widget *w, const unsigned *rgb, int px_w, int px_h);
void gui_term_cell(struct gui_widget *w, int *cw, int *ch);     /* (N6e) a character cell's pixels in its font */
void gui_term_callbacks(struct gui_widget *w, const struct gui_term_cb *cb);
/* (2026-12-13, the SFTP pane; a function of its own, not gui_term_cb's: an app's structure stays as it is,
   docs/v1/shared-toolkit-plan.md 5.4) ssh: GLOS's SSH.EXE said where it logged in, or that it ended: what follows
   "ESC ] 7801 ;" as sent ("ssh;c=..;host=..;...;mac=.." or "ssh-end;c=..;mac=.."); anything in the tab can print
   one, so the app believes it only with a right MAC (docs/v1/apps/term.md). folder: the shell's folder (OSC 7), its
   path decoded, absolute, at most 512 bytes (the host it named isn't said). Either may be 0. */
void gui_term_watch(struct gui_widget *w, void (*ssh)(struct gui_widget *w, const char *fields),
                    void (*folder)(struct gui_widget *w, const char *path));
/* (phase F) A terminal's own look: colours (0xRRGGBB) for the text and the ground its program leaves as they
   are, in place of the theme's (on 0: the theme's again); its own text, a monospaced font of gui_font_get's
   (NULL: the UI's, in the theme's size). Another size of text is another number of columns and rows. */
void gui_term_colours(struct gui_widget *w, int on, unsigned text, unsigned back);
void gui_term_font(struct gui_widget *w, const struct gfx_font *font);
/* (N6c) The terminal's size in pixels for cols by rows in its font, and whether its program has the alternate screen
   (a full-screen program: the shell's screen comes back when it leaves). */
void gui_term_fit(struct gui_widget *w, int cols, int rows, int *pw, int *ph);
int gui_term_alt(struct gui_widget *w);
/* (N6c) A font from a VGA card's ROM (INT 10h 1130h): 256 glyphs 8 pixels wide and height high, a byte a row with
   the first pixel in bit 7, in code page 437's order; its characters are 437's as Unicode, with 437's pictures for
   01h-1Fh and 7Fh. The bits are copied. NULL without memory; gui_font_rom_free when done. */
struct gfx_font *gui_font_rom(const unsigned char *bits, int height, const char *name);
void gui_font_rom_free(struct gfx_font *f);
void gui_term_feed(struct gui_widget *w, const void *data, int n);
void gui_term_size(struct gui_widget *w, int *cols, int *rows);        /* the screen's, as laid out */
void gui_term_end(struct gui_widget *w);        /* the program has gone: no cursor, no keys taken */
void gui_term_copy(struct gui_widget *w);
void gui_term_paste(struct gui_widget *w);
void gui_term_clear(struct gui_widget *w);      /* the lines kept go; what the program wipes next isn't kept */
const char *gui_term_title(struct gui_widget *w);
int gui_term_kept(struct gui_widget *w);        /* lines kept; the screen's rows follow them (gui_term_line) */
int gui_term_rows(struct gui_widget *w);
int gui_term_cols(struct gui_widget *w);
int gui_term_line(struct gui_widget *w, int line, char *out, int room);        /* its text (UTF-8), trailing blanks
                                           off: its length, or -1 */
int gui_term_find(struct gui_widget *w, const char *what, unsigned flags, int back);   /* (GUI_FIND_ flags, by
                                           gui_match) the next match after what is chosen (back: the one before it),
                                           in the lines kept and the screen's, round the end once: chosen and
                                           scrolled to, 1; 0 none; -1 a wrong expression. With nothing chosen, from
                                           the top of what shows (back: from its bottom) */
int gui_term_dump(struct gui_widget *w, char *out, int room);  /* the screen as text, a line a row (the tests') */
/* (toolkit 2) A tour: steps one after another, each a bubble beside its place with a tab towards it, the place
   framed in the accent colour: a part of the shell (point: GLOS_POINT_) or a widget of the app's (at), or no place
   (the middle of the screen). Back, Next (Done on the last), Close; Enter is Next, Esc closes. done hears the step
   it ended at and whether it was finished. */
struct gui_tour_step {
    const char *title, *text;
    int point;                          /* GLOS_POINT_, or 0 */
    struct gui_widget *at;              /* (point 0) a widget, or NULL */
    void (*show)(int step);             /* (2026-11-23) or NULL: a "Show Me" button on the step, which calls it (the
                                           real thing opened: Help's opens the Start menu); the tour goes on */
};
void gui_tour(struct gui_window *owner, const struct gui_tour_step *steps, int n, void (*done)(int step, int finished));
                                        /* (steps kept, not copied: the app's until done is told) */
void gui_tour_end(void);
/* (parity plan S9) A tour's steps with pictures: the first form's fields, and a picture under the step's heading
   (framed, at its own size; made smaller, its shape kept, when it is wider than the screen less 64 or taller than
   half of it). The bubble is laid out by the text's size, not in pixels: its text wraps at some fifty characters of
   the UI's font (two alphabets), wider when the picture or the buttons are; its heading is a band in the accent's
   colours, bold, a size larger. gui_tour's bubble is laid out so too. The app's (5.4): frozen once released, its size
   first; the array is stepped through by its first one's size.
   A picture is the app's pixels (px), all of them kept while the tour shows; or, for pictures that cost memory to keep
   (unpacked from a file), the app's picture function's, asked for as each step is shown: one at a time. */
struct gui_tour_step2 {
    unsigned size;                      /* sizeof (struct gui_tour_step2): less is refused */
    const char *title, *text;
    int point;                          /* GLOS_POINT_, or 0 */
    struct gui_widget *at;              /* (point 0) a widget, or NULL */
    void (*show)(int step);             /* or NULL: a "Show Me" button on the step, which calls it */
    const unsigned *px;                 /* the picture: pw by ph pixels, 00RRGGBBh (the app's: kept, not copied, until
                                           done is told); NULL: none, or picture's */
    int pw, ph;
    const struct gfx_surface *(*picture)(int step, const struct gfx_fmt *fmt);  /* (px NULL) or NULL: the step's
                                           picture, asked for each time the step is shown: best in fmt, the screen's
                                           own (copied as it is; another format of 8, 16 or 32 bits is converted as it
                                           is drawn). The app's until the function is asked again or done is told:
                                           only then may it be let go of. NULL: none. Shown at its size, cut to the
                                           room px would be made smaller to */
};
int gui_tour2(struct gui_window *owner, const struct gui_tour_step2 *steps, int n, void (*done)(int step, int finished));
                                        /* (new function; steps kept, not copied, until done is told) 0 shown; -1
                                           refused (no steps, a size less than the structure's, a picture's side
                                           outside 1 to 16384): nothing shown, a tour already showing left as it is.
                                           A picture is the step's content: a contrast theme leaves it */
/* (toolkit 2) A preview surface: another program's window inside the widget (WIN's EMBED), as large as it and
   following it. gui_preview_run starts the program (hidden) and takes its window in once it has one; until then,
   and after it has ended, the widget says so. GUI_ON_CHANGE when the window is in and when the program ends. The
   program is ended when the widget goes (or by gui_preview_stop). */
struct gui_widget *gui_preview(struct gui_widget *parent);
int gui_preview_run(struct gui_widget *w, const char *command);        /* 0, or GLOS_E_; the program's path as DOS
                                           writes it (C:\TEST\SAVER.EXE): through COMMAND.COM it could not be an app */
unsigned gui_preview_window(struct gui_widget *w);     /* the window taken in (its number), or 0 */
int gui_preview_info(struct gui_widget *w, struct glos_win_info *out);     /* ... as GLOS has it (its size) */
void gui_preview_stop(struct gui_widget *w);
/* (toolkit 2) A rich-text document: blocks, each of runs of text with a style; built by the app or from Markdown
   (gui_markdown). The view keeps the document it is given (and frees it when given another, or when it goes). */
enum { GUI_RB_PARA, GUI_RB_HEAD1, GUI_RB_HEAD2, GUI_RB_HEAD3, GUI_RB_BULLET, GUI_RB_NUMBER, GUI_RB_QUOTE, GUI_RB_CODE,
       GUI_RB_RULE, GUI_RB_ROW, GUI_RB_IMAGE, GUI_RB_DETAILS };
#define GUI_RS_BOLD   1
#define GUI_RS_ITALIC 2
#define GUI_RS_CODE   4
#define GUI_RS_STRIKE 8
#define GUI_RS_CELL   16                /* (gui_rdoc_cell's mark: a table row's next cell begins) */
struct gui_rdoc;
struct gui_rdoc *gui_rdoc_new(void);
void gui_rdoc_free(struct gui_rdoc *d);
void gui_rdoc_block(struct gui_rdoc *d, int kind, int depth);  /* a new block: the text added next is its (depth:
                                           a list's or a quote's nesting, from 0) */
void gui_rdoc_text(struct gui_rdoc *d, const char *text, int n, unsigned style, const char *link);    /* n -1:
                                           to its NUL; link: where it goes (NULL: not a link) */
void gui_rdoc_cell(struct gui_rdoc *d);         /* (a GUI_RB_ROW) the next cell */
void gui_rdoc_colour(struct gui_rdoc *d, unsigned rgb);        /* the text added next in this colour (GFX_NONE:
                                           as its style has it) */
void gui_rdoc_image(struct gui_rdoc *d, const unsigned *px, int w, int h, const char *alt);   /* a picture (kept,
                                           not copied; NULL: alt shown in a frame) */
void gui_rdoc_details(struct gui_rdoc *d, int open);   /* a block that opens and closes: its text the summary, the
                                           blocks added until gui_rdoc_end_details what it holds */
void gui_rdoc_end_details(struct gui_rdoc *d);
int gui_rdoc_blocks(const struct gui_rdoc *d);
int gui_rdoc_describe(const struct gui_rdoc *d, int i, char *out, int room);   /* block i as a line (tests') */
void gui_rdoc_drop_first(struct gui_rdoc *d, int n);   /* the first n blocks go */
/* The view: wrapped, scrolled, text chosen by the mouse (Ctrl+C, Ctrl+A), links pressed or reached by Tab and
   Enter (GUI_ON_ACTIVATE, gui_richview_link), summaries pressed to open and close what they hold. */
struct gui_widget *gui_richview(struct gui_widget *parent);
void gui_richview_set(struct gui_widget *w, struct gui_rdoc *doc);
struct gui_rdoc *gui_richview_doc(struct gui_widget *w);
void gui_richview_changed(struct gui_widget *w);       /* (after the document grew or changed) laid out again
                                           where it did (R3: the blocks added, changed or taken from its start, alone),
                                           what of it looks otherwise drawn again */
void gui_richview_follow(struct gui_widget *w, int on);        /* kept at the end as the document grows */
void gui_richview_tight(struct gui_widget *w, int on);         /* (phase F) its blocks a pixel apart, not a
                                           paragraph's gap: the lines of a log or of a chat */
const char *gui_richview_link(struct gui_widget *w);
/* (2026-11-23) The link last activated (GUI_ON_ACTIVATE): where its words are, in the window (scrolled into
   view): 1; 0 none. And its words replaced (a form's field showing what was typed in it). */
int gui_richview_link_place(struct gui_widget *w, struct gfx_rect *r);
void gui_richview_set_link_words(struct gui_widget *w, const char *text);
int gui_richview_link_words(struct gui_widget *w, char *out, int room);        /* its words now: their length */
int gui_richview_set_words_of(struct gui_widget *w, const char *link, const char *text);       /* every link to
                                           `link` given those words (a remade page's fields): how many */
char *gui_richview_text(struct gui_widget *w, int chosen);     /* the text (all, or what is chosen): malloc'd */
int gui_richview_show(struct gui_widget *w, int block);        /* (phase F) scrolled to put block i at the top (a
                                           closed block round it opened): 0; -1 no such block */
int gui_richview_find(struct gui_widget *w, const char *what, unsigned flags, int back);       /* (phase F;
                                           GUI_FIND_ flags, by gui_match) the next match after what is chosen (back:
                                           the one before it), in a block's text, round the end once: chosen and
                                           scrolled to, 1; 0 none; -1 a wrong expression. With nothing chosen, from
                                           the start (back: the end) */
/* (2026-11-23) Every match of what (GUI_FIND_ flags) tinted, as the matches Find has not chosen are shown: how many
   (at most 2000 tinted); -1 a wrong expression. NULL or "": none tinted. Kept until the document is set again. */
int gui_richview_tint(struct gui_widget *w, const char *what, unsigned flags);
int gui_richview_pos(struct gui_widget *w);    /* (phase F) how far it is scrolled: pixels from the top */
void gui_richview_set_pos(struct gui_widget *w, int pos);      /* ... scrolled there (laid out first; held to the
                                           document's length) */
int gui_richview_chosen(struct gui_widget *w, int *from, int *to);     /* (phase F) the block what is chosen
                                           begins in, and its bytes there (to: in the block it ends in); -1 none */
/* Markdown (CommonMark's headings, paragraphs, lists, quotes, code, rules, tables, emphasis, code spans, links,
   pictures; and <details> and <summary> alone on their lines) into a document; image finds a picture's pixels (0:
   found; NULL or not found: its words shown). len -1: to the NUL. */
struct gui_rdoc *gui_markdown(const char *text, int len,
                              int (*image)(void *ctx, const char *src, const unsigned **px, int *w, int *h), void *ctx);
/* (toolkit 2) A chat view: a rich-text view that keeps to its end as lines come (unless scrolled back), at most
   limit blocks (the oldest go). A line: who in bold in its colour, then the text (Markdown's inline styles and
   links); or a message of several blocks in Markdown. */
struct gui_widget *gui_chatview(struct gui_widget *parent, int limit);
void gui_chat_line(struct gui_widget *w, const char *who, unsigned rgb, const char *text);
void gui_chat_markdown(struct gui_widget *w, const char *md);
/* ---- (The parity plan's item 1, step R2; docs/v1/toolkit-2.md, "Rich text documents"; docs/v1/grt.md) An editable
   rich-text document, Write's and the rich-text editor's (R3 lays it out, R4 edits it; this is the document alone):
     - UTF-8 text in paragraphs: each ends with '\n', the last with the document's end. Offsets are bytes, from 0, on
       characters' boundaries (one inside a character, or a text that isn't UTF-8 or holds a NUL, is refused);
     - character formats in runs: each byte has one, and so has the document's end (what is typed into an empty
       last paragraph). A paragraph's '\n' has one too: what is typed into the paragraph while it is empty;
     - paragraph formats, one a paragraph;
     - pictures: each U+FFFC with a picture of its own (its file's bytes, its size, its pixels if given);
     - every change a step of the document's undo (gui_rtext_undo: the toolkit's history), typing a word one step.
   Text typed at an offset takes the format of the character before it, or at a paragraph's start the one after it
   (an empty paragraph's: its '\n''s), a picture's left out. Deleting across paragraphs joins them in the first one's
   format, or in the last one's when the first went whole. The window's thread's, as the widgets are. */
struct gui_rtext;                       /* (opaque) */
/* (The app's: frozen, its size first) A character format. Given: only what `set` names is applied (the other fields
   are not read); read: every field, `set` naming them all. A smaller size is refused (-1). */
struct gui_rformat {
    unsigned size;                      /* sizeof (struct gui_rformat) */
    unsigned set;                       /* GUI_RF_: the fields given */
    int family;                         /* GUI_FAMILY_SANS, _SERIF or _MONO (gui_font_scaled's) */
    int px;                             /* the size: pixels to the em, GUI_FONT_PX_MIN to _MAX */
    unsigned flags;                     /* GUI_RF_BOLD ... _LOWERED: the ones `set` names, on or off */
    unsigned rgb;                       /* the text's colour: GUI_STYLE_ROLE(r) (the theme's, as it changes) or
                                           00RRGGBBh */
    unsigned back;                      /* its highlight: GFX_NONE (none), GUI_STYLE_ROLE(r) or 00RRGGBBh */
    const char *link;                   /* (reserved for step R7: where a link goes) NULL */
};
#define GUI_RF_FAMILY    0x01           /* (set and mixed bits: the fields) */
#define GUI_RF_SIZE      0x02
#define GUI_RF_RGB       0x04
#define GUI_RF_BACK      0x08
#define GUI_RF_LINK      0x10           /* (R7; refused until then) */
#define GUI_RF_BOLD      GUI_FS_BOLD    /* (set, mixed and flags bits: each flag; bold and italic are gui_font_scaled's
                                           style bits) */
#define GUI_RF_ITALIC    GUI_FS_ITALIC
#define GUI_RF_UNDERLINE 0x400
#define GUI_RF_STRIKE    0x800
#define GUI_RF_RAISED    0x1000         /* above the line, smaller (superscript) ... */
#define GUI_RF_LOWERED   0x2000         /* ... and below it (subscript): one turned on turns the other off */
/* (The app's: frozen, its size first) A paragraph format, as gui_rformat: `set` (GUI_RP_) names what is given. */
#define GUI_RTABS 32
struct gui_rpara {
    unsigned size;                      /* sizeof (struct gui_rpara) */
    unsigned set;                       /* GUI_RP_: the fields given */
    int kind;                           /* GUI_RB_PARA, _HEAD1, _HEAD2, _HEAD3, _QUOTE or _CODE (gui_rdoc's) */
    int list;                           /* GUI_RL_ */
    int depth;                          /* a list's (or a quote's) level, 0 to 8 */
    int start;                          /* a numbered list's first number, 1 to 32767; 0: on from the list before */
    int align;                          /* GUI_RA_ */
    int left, right;                    /* indents, pixels from the edges, 0 to GUI_RLEN_MAX ... */
    int first;                          /* ... and the first line's from the left one, -GUI_RLEN_MAX to GUI_RLEN_MAX
                                           (held to -left: never left of the edge) */
    int before, after;                  /* space above and below it, pixels, 0 to GUI_RLEN_MAX */
    int line;                           /* line spacing, per cent of a single line's (100, 150, 200), 50 to 500 */
    int ntabs;                          /* its tab stops, 0 to GUI_RTABS ... */
    int tabs[GUI_RTABS];                /* ... pixels from the left edge, rising, 1 to GUI_RLEN_MAX */
};
#define GUI_RP_KIND   0x001
#define GUI_RP_LIST   0x002
#define GUI_RP_DEPTH  0x004
#define GUI_RP_START  0x008
#define GUI_RP_ALIGN  0x010
#define GUI_RP_LEFT   0x020
#define GUI_RP_RIGHT  0x040
#define GUI_RP_FIRST  0x080
#define GUI_RP_BEFORE 0x100
#define GUI_RP_AFTER  0x200
#define GUI_RP_LINE   0x400
#define GUI_RP_TABS   0x800             /* (ntabs and tabs) */
enum { GUI_RL_NONE, GUI_RL_BULLET, GUI_RL_DECIMAL, GUI_RL_ALPHA, GUI_RL_UALPHA, GUI_RL_ROMAN, GUI_RL_UROMAN };
                                        /* (a list's marks: none, a bullet, 1. a. A. i. I.) */
enum { GUI_RA_LEFT, GUI_RA_CENTRE, GUI_RA_RIGHT, GUI_RA_JUSTIFY };
#define GUI_RLEN_MAX 4000
/* (The app's: frozen, its size first) A picture: given, copied; read, the document's own (good until it next
   changes). */
struct gui_rpic {
    unsigned size;                      /* sizeof (struct gui_rpic) */
    const char *type;                   /* what its bytes are: "png", "jpeg" ... (1 to 15 small letters and digits) */
    const void *data;                   /* its file's bytes, as GRT keeps them (the document never decodes them) */
    unsigned long len;
    int w, h;                           /* its pixels, 1 to 16384 each */
    int show_w, show_h;                 /* its size in the document, pixels (given 0: w and h), 1 to 16384 */
    const unsigned *px;                 /* its pixels (w * h, 00RRGGBBh), or NULL: not decoded */
};
struct gui_rtext *gui_rtext_new(void);  /* (new function) empty: one paragraph, typed in Sans at 13 pixels in a
                                           field's text colour (GUI_STYLE_ROLE(GLOS_ROLE_FIELD_TEXT)). NULL: no memory */
void gui_rtext_free(struct gui_rtext *d);      /* (new function) with its undo (a history list shows another first) */
long gui_rtext_length(struct gui_rtext *d);    /* (new function) bytes */
long gui_rtext_read(struct gui_rtext *d, long at, char *out, long n);  /* (new function) the bytes copied */
char *gui_rtext_text(struct gui_rtext *d, long from, long to);         /* (new function) malloc'd, NUL ended */
long gui_rtext_paras(struct gui_rtext *d);     /* (new function) paragraphs: its '\n's and 1 */
long gui_rtext_para_start(struct gui_rtext *d, long para);     /* (new function) where it starts (from 0; past the
                                           last: the length) */
long gui_rtext_para_of(struct gui_rtext *d, long at);  /* (new function) the paragraph `at` is in */
/* Changes: 0, or -1 (refused: a range or a value it can't have, no memory; the document as it was). */
int gui_rtext_insert(struct gui_rtext *d, long at, const char *text, long n, const struct gui_rformat *f);
                                        /* (new function) n -1: to its NUL. In the format typed there, f (NULL: none)
                                           applied over it (R4's format for what is typed next) */
int gui_rtext_delete(struct gui_rtext *d, long from, long to); /* (new function) */
int gui_rtext_picture(struct gui_rtext *d, long at, const struct gui_rpic *p); /* (new function) U+FFFC at `at`,
                                           with p (copied), in the format typed there */
int gui_rtext_get_picture(struct gui_rtext *d, long at, struct gui_rpic *out); /* (new function) the picture of
                                           the U+FFFC at `at`: 1; 0 none there */
int gui_rtext_picture_size(struct gui_rtext *d, long at, int show_w, int show_h);      /* (new function) shown so */
int gui_rtext_format(struct gui_rtext *d, long from, long to, const struct gui_rformat *f);   /* (new function)
                                           f's fields over [from, to), and the document's end's when `to` is it (so
                                           an empty document's is what is typed into it) */
int gui_rtext_get_format(struct gui_rtext *d, long from, long to, struct gui_rformat *out, unsigned *mixed);
                                        /* (new function) a toolbar's: from == to, what is typed there; else the first
                                           character's, `mixed` (or NULL) the GUI_RF_ bits of what differs in the
                                           range (its '\n's not counted, but in a range of nothing else). 0, -1 */
int gui_rtext_para(struct gui_rtext *d, long from, long to, const struct gui_rpara *p);       /* (new function)
                                           p's fields over the paragraphs [from, to) touches (from == to: the one
                                           `from` is in; `to` at a paragraph's start: not that one) */
int gui_rtext_get_para(struct gui_rtext *d, long from, long to, struct gui_rpara *out, unsigned *mixed);
                                        /* (new function) the first of them, and GUI_RP_ of what differs */
long gui_rtext_run(struct gui_rtext *d, long at, long *end, struct gui_rformat *out);         /* (new function)
                                           R3's layout: the run of one format `at` is in: its start, *end past its
                                           last byte (out: its format; NULL: not wanted). At the length: the end's,
                                           start and end the length. -1 past it */
struct gui_rtext *gui_rtext_copy(struct gui_rtext *d, long from, long to);    /* (new function) a document of
                                           [from, to): its formats, its paragraphs' and pictures (the clipboard's) */
int gui_rtext_paste(struct gui_rtext *d, long at, struct gui_rtext *src);     /* (new function) src's text with
                                           its formats at `at`: its paragraphs keep theirs (its first one only at a
                                           paragraph's start; its last joins the one it lands in) */
/* Undo: the document's history (the toolkit's: gui_undo, gui_undo_commands, gui_undo_list), 1 MB of steps. Typing
   (one character inserted, '\n' too) is one step while it is a burst (gui_undo's second between keys) and goes on
   where it stopped, until a word begins after a space; Backspace and Delete alike. Between gui_rtext_begin and
   _end every change is one step, `name` (nested: the outer one's). */
struct gui_undo *gui_rtext_undo(struct gui_rtext *d);  /* (new function) */
void gui_rtext_begin(struct gui_rtext *d, const char *name);   /* (new function) */
void gui_rtext_end(struct gui_rtext *d);       /* (new function) */
unsigned gui_rtext_changes(struct gui_rtext *d);       /* (new function) counted up at every change (undone and
                                           redone too, and a load) */
unsigned gui_rtext_state(struct gui_rtext *d); /* (new function) the text and formats as a number: undo and redo
                                           bring a state's back (saved == now: not modified) */
void gui_rtext_watch(struct gui_rtext *d, void (*fn)(void *ctx, long para, long gone, long made), void *ctx);
                                        /* (new function) after each change: paragraphs [para, para + gone) were
                                           made [para, para + made) (R3's layout, again for those) */
/* Files: GUI_RT_GRT, GLOS rich text (docs/v1/grt.md: everything the document holds, back the same); GUI_RT_TEXT,
   UTF-8 text (in: CR LF and CR are '\n', what isn't UTF-8 or is NUL U+FFFD; out: '\n'). Load: the document
   replaced, its undo cleared; 0, or -1 with err (room bytes; NULL: not wanted) saying why (the document as it was).
   Save: malloc'd, *n its bytes (NULL: no memory) */
#define GUI_RT_GRT  1
#define GUI_RT_TEXT 2
#define GUI_RT_RTF  3                   /* (step R5) */
int gui_rtext_load(struct gui_rtext *d, const char *bytes, long n, int format, char *err, int room);  /* (new
                                           function) */
char *gui_rtext_save(struct gui_rtext *d, int format, long *n);        /* (new function) */
/* (The parity plan's step R3) A rich-text view showing a gui_rtext (the app's: the view never frees it; NULL: none),
   its paragraphs laid out with their formats (fonts at their sizes, colours, highlight, underline, strike, raised and
   lowered; alignment, indents, spacing, line spacing, tabs, lists' marks, a quote's bar, code's shading; a picture its
   shown size, its pixels if it has them at that size). Laid out again as the document changes, the paragraphs that
   changed alone (it tells the view, as gui_rtext_watch tells the app: gui_richview_changed isn't needed), and only
   what of them looks otherwise drawn again. Scrolled, its text chosen and copied, found and tinted as a gui_rdoc's
   (a block is a paragraph, its bytes from the paragraph's start); read-only (the editor, R4, edits). The view given
   a gui_rdoc (gui_richview_set), another gui_rtext or NULL shows it no more; so does another view given it, and its
   own view as the document is freed. */
void gui_richview_set_rtext(struct gui_widget *w, struct gui_rtext *d);        /* (new function) */
/* (toolkit 2) A code editor: the text in a piece table (big files), a margin (numbers, marks with notes the pointer
   shows, fold boxes for what is indented under a line), colours from a lexer, brackets matched, columns chosen
   (Alt), zoom (Ctrl with the wheel, + and -), completion (Ctrl+Space asks the app; gui_code_complete shows its words)
   and a call's signature over the caret; the toolkit's undo (Ctrl+Z, Ctrl+Y). GUI_ON_CHANGE: the text (or the
   zoom) changed; GUI_ON_SELECT: the caret moved. Lines and columns from 1. */
enum { GUI_TOK_TEXT, GUI_TOK_KEYWORD, GUI_TOK_TYPE, GUI_TOK_STRING, GUI_TOK_NUMBER, GUI_TOK_COMMENT, GUI_TOK_PREPROC,
       GUI_TOK_OP };
typedef int (*gui_lexer)(void *ctx, const char *line, int n, int state, unsigned char *cls);  /* a GUI_TOK_ a
                                           byte of the line; the state at its end (0 at the text's start) */
int gui_code_lex_c(void *ctx, const char *line, int n, int state, unsigned char *cls);   /* the toolkit's, for C */
#define GUI_CODE_BOOK  1                /* a margin's marks: a bookmark ... */
#define GUI_CODE_BREAK 2                /* ... a breakpoint ... */
#define GUI_CODE_ERROR 4                /* ... an error ... */
#define GUI_CODE_WARN  8                /* ... a warning */
struct gui_widget *gui_code(struct gui_widget *parent);
int gui_code_set(struct gui_widget *w, char *text, size_t n);  /* text malloc'd: the editor's from now on */
char *gui_code_text(struct gui_widget *w, size_t *n);          /* a copy (malloc'd, NUL ended) */
char *gui_code_selection(struct gui_widget *w);                /* what is chosen (malloc'd) */
size_t gui_code_length(struct gui_widget *w);
int gui_code_modified(struct gui_widget *w);
void gui_code_saved(struct gui_widget *w);
void gui_code_where(struct gui_widget *w, int *line, int *col);
void gui_code_goto(struct gui_widget *w, int line, int col);   /* (a fold round it opened) */
void gui_code_select(struct gui_widget *w, size_t from, size_t to);    /* bytes */
void gui_code_lexer(struct gui_widget *w, gui_lexer lex, void *ctx);
void gui_code_mark(struct gui_widget *w, int line, unsigned marks, const char *note);  /* GUI_CODE_ (0: none) */
const char *gui_code_note(struct gui_widget *w, int line);
unsigned gui_code_marks(struct gui_widget *w, int line);       /* the line's marks (GUI_CODE_), or 0: they move
                                           with their lines as the text is edited, so the editor is asked */
int gui_code_mark_next(struct gui_widget *w, int line, unsigned flags, int back);      /* the nearest line after
                                           `line` (back: before it) with one of those marks, round the text's
                                           end; 0 if none has */
void gui_code_fold(struct gui_widget *w, int line, int folded);
void gui_code_zoom(struct gui_widget *w, int size);    /* 0 small, 1 normal, 2 large */
int gui_code_get_zoom(struct gui_widget *w);
void gui_code_on_complete(struct gui_widget *w, void (*fn)(struct gui_widget *w, const char *word));
void gui_code_complete(struct gui_widget *w, const char *const *words, int n);
void gui_code_signature(struct gui_widget *w, const char *text);       /* NULL: none */
#define GUI_CODE_WRAP  1                /* (gui_code_style) long lines wrapped at the last space that fits */
#define GUI_CODE_PLAIN 2                /* ... no margin (no numbers, marks or folds): Notepad's look */
#define GUI_CODE_READONLY 4             /* (the parity plan's P1: Controls' source) ... the text shown, not changed by the
                                           user: the caret moves, text is chosen and copied, Tab goes on to the next
                                           widget and Enter to the window's; gui_code_command refuses cut, paste,
                                           delete and undo (0). The app's own gui_code_set and _replace_sel still
                                           change it */
void gui_code_style(struct gui_widget *w, unsigned style);
void gui_code_tabs(struct gui_widget *w, int width);   /* a tab's stops: 4 unless said */
int gui_code_find(struct gui_widget *w, const char *what, int match_case, int forward);        /* found: chosen */
int gui_code_find_ex(struct gui_widget *w, const char *what, unsigned flags, struct gui_found *found);
                                        /* (GUI_FIND_ flags, by gui_match) the next match after what is chosen, or
                                           with GUI_FIND_BACK the last before it, chosen: 1; 0 none; -1 a wrong
                                           expression. found (or NULL): where, and its groups */
void gui_code_sel(struct gui_widget *w, size_t *from, size_t *to);     /* what is chosen: bytes (from == to: the caret) */
void gui_code_replace_sel(struct gui_widget *w, const char *text);
int gui_code_command(struct gui_widget *w, int cmd);   /* GUI_CMD_ (cut, copy, paste, delete, all, undo, end) */

/* ---- (toolkit 2, C9) resource files, names, the widgets' properties, translation */
#define GUI_T(s) (s)                    /* every string a user sees: itself in v1; later the language's catalogue's */
#define GUI_N(s) s                      /* the same in a table's initializer: marked for the catalogue, translated
                                           with GUI_T where it is used (list heads, a file dialog's filters and
                                           formats: by the toolkit) */
void gui_set_name(struct gui_widget *w, const char *name);
const char *gui_name(struct gui_widget *w);
struct gui_widget *gui_named(struct gui_window *w, const char *name);  /* the widget of that name, or NULL */
/* A window from a resource file's text (nested "object Name: Class" blocks of "Property = value" lines, as
   Delphi's DFM text): made, not shown; NULL and err ("line 3: no such class") if it can't be.
   (Parity plan S6) Every widget's style is in it too (docs/v1/toolkit-2.md, "Styles in resource files"): after the
   common properties, Style (a style section's name), Font ("Bold +1", "Scaled Serif Italic 16px"), Border, Padding,
   Margin ("8" or "8 3 8 3"), Transparent, Picture (a name gui_res_picture gave), PictureLayout, Bevel, ButtonLook,
   Shape, ButtonPlace, ButtonPictures (one to four names) and Colour.Face to Colour.Good (a role's name, "Mark", or
   "#RRGGBB"). A style several widgets share is a section of the window's (style Accent ... end, before the widgets
   that have it: Style = "Accent"), kept by the window as long as it is (gui_style_named); a widget's own style is its
   own lines. A wrong value is refused with its line and why ("line 7: Colour.Face: Not a colour ..."). A scaled face
   (R1's) read from a resource is drawn once the program has put the scaled fonts to use (gui_font_budget(0), or a
   scaled font or style of its own); until then in the nearest bitmap face (the text kept, and written back as read).
   The style lines are read by a program that has put resource styles to use (gui_res_styles): it makes a style
   (gui_style_new, gui_own_style), names a picture, asks for a style by name or fills a property grid; GUI.SHL always.
   Before, they are known and left: no refusal, the widgets in the theme's look, and gui_save doesn't write them. */
struct gui_window *gui_load_text(const char *text, char *err, int errroom);
struct gui_window *gui_load(const char *path, char *err, int errroom);
int gui_save(struct gui_window *w, char *out, int room);       /* its text (each widget's properties that aren't
                                           its class's defaults; (S6) the styles: those that are named or shared as
                                           sections, the others as the widget's own lines); its length. Loaded and
                                           written again, it is the same text */
enum { GUI_PK_TEXT, GUI_PK_NUMBER, GUI_PK_BOOL, GUI_PK_CHOICE, GUI_PK_COLOUR, GUI_PK_FONT, GUI_PK_COMMAND,
       GUI_PK_PICTURE };
struct gui_wprop {                      /* a property: its name, kind and default, as text */
    const char *name;
    int kind;
    const char *def;
    int (*get)(struct gui_widget *w, char *out, int room);
    int (*set)(struct gui_widget *w, const char *value);
    const char *const *items;           /* (S6) GUI_PK_CHOICE's values, NULL-ended (NULL for the other kinds) */
};
struct gui_wclass {                     /* a class as resource files and the form designer know it */
    const char *name;
    const struct gui_wprop *props;      /* its own (every class has the common ones too: gui_wprop_at) */
    int nprops;
    struct gui_widget *(*make)(struct gui_widget *parent, struct gui_widget **children);   /* a new one; where
                                           its children go (NULL: it has none) */
};
int gui_wclass_count(void);
const struct gui_wclass *gui_wclass_at(int i);
const struct gui_wclass *gui_wclass_find(const char *name);
const struct gui_wclass *gui_wclass_of(struct gui_widget *w);  /* NULL: not one a file describes */
int gui_wprop_count(const struct gui_wclass *c);
const struct gui_wprop *gui_wprop_at(const struct gui_wclass *c, int i);
int gui_wprop_get(struct gui_widget *w, const char *name, char *out, int room);        /* -1: no such property */
int gui_wprop_set(struct gui_widget *w, const char *name, const char *value);  /* 0, or -1: refused (gui_wprop_error
                                           says why). (S6) A style property set on a widget whose style others share
                                           sets its own copy (gui_own_style's): the others keep theirs */
const char *gui_wprop_error(void);      /* (new function; parity plan S6) why the last property refused was: by
                                           gui_wprop_set, gui_props_apply or a resource's line ("" none) */
void gui_props_fill(struct gui_widget *grid, struct gui_widget *w);   /* a widget's properties in a property grid
                                           (added to what it has: gui_prop_clear first for another widget's); a class
                                           no resource file describes has the common ones alone. (S6) Then its style's,
                                           under Style, and its colours by role under Colours (closed) */
int gui_props_apply(struct gui_widget *grid, struct gui_widget *w);   /* (the grid's GUI_ON_CHANGE) to the widget:
                                           0, or -1 refused, the grid told (gui_prop_refuse: the value typed given back
                                           marked with why) */
/* (new function; parity plan S6) Resource files' style lines read and written from now on (above): for a program that
   reads styled resources and makes no style of its own (a static program that doesn't call it, or one of the calls
   that do, doesn't link them: some 14 KB; GUI.SHL has them always). */
void gui_res_styles(void);
/* (new function; parity plan S6) A picture resource files name (Picture = "sky", ButtonPictures = "play"): px, w by h
   pixels (00RRGGBBh, the app's: kept, not copied) by name (letters, digits, _ . and -, 31 at most), for this program;
   given before a resource naming it is loaded; px NULL forgets the name. A style's picture the app gave with no name
   isn't written (gui_save says so in a comment). 0, or -1 for a name or a size (1 to 16384) it can't have. */
int gui_res_picture(const char *name, const unsigned *px, int w, int h);
/* (new function; parity plan S6) A style's name in resource files: a letter, then letters, digits and _ (31 at most);
   NULL or "" none. Named, gui_save writes it as a section of the window's (as it does a style widgets share), and
   gui_style_named finds it. 0, or -1 for a name it can't have. */
int gui_style_name(struct gui_style *s, const char *name);
/* (new function; parity plan S6) The style so named in w: a style section of the resource it was made from, or a
   named style one of its widgets has; NULL none. The window's (not counted for the caller): changing it changes every
   widget that has it. */
struct gui_style *gui_style_named(struct gui_window *w, const char *name);
void gui_image_view_set(struct gui_widget *w, const unsigned *rgb, int iw, int ih, int stride);
int gui_folder_dialog(struct gui_window *owner, const char *title, char *path, int room);     /* (toolkit 2) a
                                           folder chosen in a tree of the drives' folders, or typed; New folder
                                           makes one. path in: where to start; out: the folder. 1: chosen */
int gui_file_dialog(struct gui_window *owner, const char *title, int save, char *path, int room);  /* path in: the
                                           folder (and the name); out: the file chosen. 1: chosen. (Since C10:
                                           gui_file_dialog_ex with no options) */

/* ---- files, by DOS paths ("C:\GLOS\GLOS.CFG"). The host tests map each drive to a directory
   ($GLOS_HOST_DRIVES/C and so on), so an app shows the same names there as on DOS. */
struct gui_dirent {
    char name[64];                      /* DOS's bytes, for paths */
    char text[128];                     /* name as text to show (gui_dos_text) */
    unsigned long size;
    unsigned short date, time;          /* DOS's: ((year - 1980) << 9 | month << 5 | day), (h << 11 | m << 5 | s / 2) */
    unsigned char dir, attr;            /* attr: GUI_ATTR_ (G4: DOS's, as its find says them; on the host, the
                                           archive's for a file until gui_set_attr says otherwise) */
};
#define GUI_ATTR_READONLY 0x01          /* a file's (or a folder's) attributes, DOS's bits */
#define GUI_ATTR_HIDDEN   0x02
#define GUI_ATTR_SYSTEM   0x04
#define GUI_ATTR_ARCHIVE  0x20
int gui_dir_read(const char *dir, struct gui_dirent **out);    /* its entries (malloc'd; no "." or ".."), sorted:
                                           folders first, then by name; -1 if it can't be read */
struct gui_dir;                         /* a folder read a piece at a time (a big one's first screenful at once) */
struct gui_dir *gui_dir_open(const char *dir);         /* NULL: no such folder, or no memory */
int gui_dir_next(struct gui_dir *d, struct gui_dirent *out, int room); /* up to `room` more of its entries, in the
                                           folder's own order (no "." or ".."): how many; 0 at its end */
void gui_dir_close(struct gui_dir *d);
void gui_dir_sort(struct gui_dirent *e, int n);        /* as gui_dir_read gives them: folders first, then by name */
int gui_drives(char *letters);          /* the drives there are, "ACD": their number */
int gui_is_dir(const char *path);
void *gui_fopen(const char *path, const char *mode);    /* a FILE * */
/* A file beside the program (its own data: FONTS.DAT is found so), to read: a FILE *, or NULL. */
void *gui_open_beside(const char *name);
int gui_mkdir(const char *path);
int gui_rmdir(const char *path);
int gui_unlink(const char *path);
int gui_rename(const char *from, const char *to);
int gui_stat(const char *path, struct gui_dirent *e);
int gui_set_time(const char *path, unsigned short date, unsigned short time);
int gui_set_attr(const char *path, unsigned attr);      /* (new function; parity plan G4) its attributes (GUI_ATTR_,
                                           the rest ignored): DOS's INT 21h 4301h (7143h with long names) in the
                                           app's own DOS; on the host a table the toolkit keeps for the run, by
                                           which a read-only file's time isn't set nor is it deleted, as on DOS.
                                           0, or -1 */
void gui_path_join(char *out, int room, const char *dir, const char *name);
void gui_path_up(char *path);           /* "C:\A\B" -> "C:\A"; "C:\A" -> "C:\" */
const char *gui_path_name(const char *path);    /* the last part */
/* DOS's names and paths are bytes in its code page (glos/cp.h, cp_active's); the toolkit's text is UTF-8 (M10). */
const char *gui_dos_text(const char *dos, char *out, int room); /* a name or path DOS has, as text to show: out */
int gui_text_dos(const char *text, char *out, int room);        /* text typed, as DOS's bytes: 0, or -1 if the
                                           code page hasn't got one of its characters ('?' there) or out is short */

/* ---- Help (phase F): the guide opened at a page ("NOTEPAD": NOTEPAD.MD; NULL: the program's own, by its
   file's name). F1 does it in any window whose app and widgets leave the key alone. 1: Help was started. */
int gui_help(const char *page);

/* ---- background work (toolkit 2; docs/v1/toolkit-2.md 3): a function run on a thread of the app's own, while
   the window's thread goes on taking events. Only the window's thread touches widgets: the work tells it things
   by the calls below. The program is linked with @gloswrap.opt (libglos's lock round the C library). */
struct gui_task;
typedef void (*gui_task_fn)(struct gui_task *t, void *arg);
#define GUI_TASK_DIALOG 1               /* a dialog over the owner (the title, a bar, a line, Cancel) once the work
                                           has run a second */
struct gui_task *gui_task_start(struct gui_window *owner, const char *title, gui_task_fn work, void *arg,
                                void (*done)(struct gui_window *owner, void *arg, int cancelled), unsigned flags);
                                        /* work(task, arg) runs on a worker's thread when one is free; done (or
                                           NULL) on the window's thread when it has returned. NULL: no threads */
void gui_task_cancel(struct gui_task *t);       /* asked: the work looks (gui_task_cancelled) and returns early */
void gui_task_threads(int n);           /* the workers (before the first task): 2, and 1 on a 486, unless said */
/* From the work: */
void gui_task_progress(struct gui_task *t, int done, int total, const char *text);     /* (text NULL: as it was) */
int gui_task_cancelled(struct gui_task *t);
void gui_task_post(struct gui_task *t, void (*fn)(void *data), void *data);    /* fn(data) on the window's thread,
                                           in the order posted (rows for a list, a picture made): the data is
                                           the app's to free there */

/* ---- printing (2026-12-11; API 2.25's STAT PRINTERS; sdk/gui/print.c): text on a parallel port's printer (LPT1-3)
   or in a file, as DOS's programs print: lines of the DOS code page's characters, CR LF, a form feed after each
   page. The writing is DOS's (the port's device), on a worker's thread: a slow printer holds only that. */
struct gui_print {
    char to[260];               /* "LPT1", "LPT2", "LPT3", or a file's path */
    char title[80];             /* the header's name (UTF-8) */
    int copies;                 /* 1-99 */
    int lines;                  /* a page's lines: 66 (11 inches at 6 an inch) */
    int columns;                /* a line's characters, margin and all: 80 */
    int margin;                 /* characters left empty on the left */
    int top, bottom;            /* lines left empty at a page's top and its bottom */
    int header;                 /* the name and the page's number at the top of each page */
    int selection;              /* only what is chosen (the dialog's Selection); in: -1, nothing is chosen */
    int page;                   /* the code page the printer takes; 0: DOS's own (cp_active) */
};
void gui_print_defaults(struct gui_print *p);   /* the first printer there is (else a file), 66 lines of 80, a header */
int gui_print_dialog(struct gui_window *owner, struct gui_print *p);   /* the printers and their state, a file
                                           instead, copies, all or the selection, the page. p in and out. 1: Print */
char *gui_print_format(const struct gui_print *p, const char *text, size_t n, size_t *len, int *pages);
                                        /* text (UTF-8) as the printer's bytes (malloc'd; NULL: no memory): long
                                           lines wrapped, tabs every 8, a form feed in the text a new page */
struct gui_task *gui_print_start(struct gui_window *owner, const struct gui_print *p, const char *text, size_t n,
                                 void (*done)(struct gui_window *owner, void *ctx, int pages, const char *error),
                                 void *ctx);
                                        /* text copied, laid out and written on a worker's thread, a dialog over the
                                           owner (the page, Cancel) while it lasts; done on the window's thread:
                                           error NULL when every page went, "" when it was cancelled, else why not
                                           ("The printer on LPT1 is out of paper, or not connected."); pages: those
                                           that went. NULL: no threads, it was printed here (done told) */
int gui_printer_state(unsigned port, char *text, int room);    /* LPTport's GLOS_PRINTER_ and words for it ("ready");
                                           -1: the PC has no such port */
int gui_print_port(const char *to);     /* the LPT port's number "LPT2" (PRN: 1) names, or 0: a file */

/* ---- the clipboard (GLOS_FN_CLIP) */
int gui_clip_set(const char *text, size_t n);
char *gui_clip_get(size_t *n);          /* malloc'd (NUL after), or NULL */
/* (toolkit 2) The clipboard's other formats (GLOS_CLIP_IMAGE, _FILES, private ones by glos_clip_format), alone or
   several at once: gui_clip_start, the puts, gui_clip_done (the clipboard changes then, whole). */
int gui_clip_set_image(const unsigned *argb, int w, int h);    /* 0xAARRGGBB pixels */
int gui_clip_set_files(const char *const *paths, int n);       /* full DOS paths */
glos_handle gui_clip_start(void);       /* 0 if refused */
int gui_clip_put_text(glos_handle t, const char *text, size_t n);
int gui_clip_put_image(glos_handle t, const unsigned *argb, int w, int h);
int gui_clip_put_files(glos_handle t, const char *const *paths, int n);
int gui_clip_put(glos_handle t, unsigned format, const void *data, size_t n);  /* any format */
int gui_clip_done(glos_handle t);       /* (after a put failed it changes nothing: the clipboard stays whole) */
int gui_clip_has(unsigned format);      /* 1 if the clipboard has that format now (Paste enabled or not) */
void *gui_clip_read(unsigned format, size_t *n);       /* any format's data (malloc'd, NUL after), or NULL */
unsigned *gui_clip_get_image(int *w, int *h);          /* malloc'd, or NULL */
char **gui_clip_get_files(int *n);      /* the paths, NULL-ended, in one malloc'd block, or NULL */

/* ---- scroll bars, for widgets of an app's own (a part of the widget that has one) */
#define GUI_SB (gui_theme.scroll)        /* a scroll bar's width: the theme's (14 in the built-in ones) */
struct gui_sb {
    int pos, page, total;               /* the first unit shown, how many show, how many there are */
    struct gfx_rect r;                  /* the bar (empty: none) */
    int drag, drag_off;                 /* the thumb held, and where in it */
    int held;                           /* an arrow (1 up, 2 down) or the trough (3 above, 4 below) held */
};
void gui_sb_draw(struct gfx_surface *s, const struct gui_sb *b, int enabled);
int gui_sb_event(struct gui_widget *w, struct gui_sb *b, struct gui_ev *e, int line);  /* 1: taken; pos may move */
void gui_sb_clamp(struct gui_sb *b);


/* ---- GLOS's events that are not a window's keys, mouse, focus, size or close (a job's, a watched folder's, the
   shell's, a setting's): as GLOS gives them (struct glos_ev and what follows it, glos/api.h) */
void gui_on_event(void (*fn)(const struct glos_ev *ev));
/* (parity plan M6; API 2.31: 5.6) The app takes documents while it runs: GLOS_PROP_WIN_OPENS set on its first window
   (now, or once GLOS has made that window), so that SHELL's OPEN of a file with this program alone (the kind's
   program, or `with`; no arguments, no verb) hands the file to this copy, its window brought to the front, rather
   than starting another. fn is told the file's full path and the verb asked ("open"). A file handed over while a
   dialog of the app's is up (gui_modal) is told when that has gone. NULL: none taken any more (the property
   cleared). On a GLOS before 2.31, or for JOB's RUN, nothing is ever handed over: a copy is started as before. */
void gui_on_open(void (*fn)(const char *path, const char *verb));       /* (new function) */
/* (API 2.40, proposed: docs/v1/end-session.md; docs/v1/toolkit-2.md, "Before GLOS ends") GLOS asks every app before
   it ends (a restart, shutting down, glos exit, an update's restart) whether it may: GLOS_EV_QUERY_END, answered
   within 5 seconds with GLOS_END_YES, GLOS_END_NO, or GLOS_END_ASKING (its user: then YES or NO within 5 minutes).
   The toolkit answers for an app: YES at once with no window modified; else ASKING at once, then each modified
   window brought to the front (an MDI child made the active one) and asked about in turn, "Save changes to NAME
   before GLOS restarts?" (shuts down, leaves for DOS, restarts to install an update) with Save (if the window has
   on_save), Don't Save and Cancel: Save saves it (a save that fails or is cancelled is Cancel), Cancel answers NO,
   all asked answers YES. NAME is the window's title up to its last " - " (an MDI child's whole title), less a "*"
   marking changes. GLOS_EV_END_CANCELLED (someone said NO) closes the question. A GLOS before 2.40 never asks: the
   app ends as before. */
void gui_window_modified(struct gui_window *w, int on);        /* (new function) w's document has changes not saved
                                           (1), or not (0: saved, or given up): w->modified, and GLOS told
                                           (GLOS_PROP_WIN_MODIFIED on its GLOS window, which an MDI parent has while
                                           it or a child of it is modified), so that GLOS takes the app's silence as
                                           ASKING, and the task bar may mark it */
void gui_window_on_save(struct gui_window *w, int (*save)(struct gui_window *w));      /* (new function) how w's
                                           document is saved when the user says Save: 0 saved, else not (failed, or
                                           Save As cancelled); NULL: no Save offered */
/* (new function) The app answers for itself: fn(why) (GLOS_END_RESTART ...) when GLOS asks, inside the event: it
   returns GLOS_END_YES or GLOS_END_NO, or GLOS_END_ASKING and asks its user once the event is done
   (gui_post_command), with gui_end_ask for each document, then answers with gui_end_reply. fn(0): the asking was
   called off (GLOS_EV_END_CANCELLED; a question of gui_end_ask's has closed already). NULL: the toolkit's own
   answer, above. */
void gui_on_query_end(int (*fn)(int why));
int gui_end_reply(int answer);          /* (new function) the app's YES or NO to the asking on: 0; -1: none is on (none
                                           came, it was called off, or it was answered already) */
/* (new function) The toolkit's question for a document named name, owner's (owner brought to the front first; an MDI
   child made the active one), in the asking's words: GUI_YES (Save: the app's to do), GUI_NO (Don't Save),
   GUI_CANCEL_R (Cancel, or the question closed by its box); 0: the asking is over (called off, or GLOS ended the
   app): nothing to answer. 0 at once with no asking on. */
int gui_end_ask(struct gui_window *owner, const char *name);

/* ---- drawing, for widgets of an app's own */
void gui_draw_text(struct gfx_surface *s, int x, int y, const struct gfx_font *f, const char *text, unsigned rgb);
                                        /* with "&x" drawn as x underlined ("&&": "&"); f NULL: gui_font, in
                                           each of the text calls here (gui_font_get's note) */
int gui_text_w(const struct gfx_font *f, const char *text);    /* ... its width */
void gui_draw_focus(struct gfx_surface *s, const struct gfx_rect *r);  /* a dotted line inside r */
void gui_draw_box(struct gfx_surface *s, const struct gfx_rect *r, unsigned face, int pressed);   /* a button's */
void gui_draw_field(struct gfx_surface *s, const struct gfx_rect *r, int enabled);     /* white, framed */
void gui_draw_bevel(struct gfx_surface *s, const struct gfx_rect *r, unsigned lt, unsigned dk);     /* (2.27) a ring:
                                           lt above and left, dk below and right (raised; the other way: sunk) */
void gui_draw_icon(struct gfx_surface *s, int x, int y, const unsigned char *icon, int side);
void gui_draw_icon_dim(struct gfx_surface *s, int x, int y, const unsigned char *icon, int side);       /* its shape,
                                           as what can't be used now */
void gui_draw_icon_ink(struct gfx_surface *s, int x, int y, const unsigned char *icon, int side, unsigned ink);
                                        /* ... a glyph in the colour ink (the text's, where it is drawn); a colour
                                           icon as it is */
int gui_is_focus(struct gui_widget *w);
int gui_char_w(const struct gfx_font *f, unsigned c);   /* one character's advance */
void gui_text_fit(struct gfx_surface *s, int x, int y, int w, const struct gfx_font *f, const char *text,
                  unsigned rgb);        /* cut with "..." to fit w */
void gui_send(struct gui_widget *w, int what);          /* its `on` told, as if the user did it */
int gui_window_active(struct gui_window *w);            /* it has the keyboard */



#ifdef __cplusplus
}
#endif
#endif
