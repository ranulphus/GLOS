/* The toolkit's core (include/glos/gui.h; docs/gui.md): windows, the tree
 * of widgets, layout, events and the loop.
 *
 * A window's GLOS window is made when it is first shown, at the size its
 * widgets want if it is a dialog or was given none. Drawing: what is damaged
 * is drawn into the window's back buffer, widget by widget from the root
 * down, each clipped to its rectangle (and to its parents'), then copied
 * into the window's pixels and presented, a rectangle at a time (with API 2.43's PRESENT_RECTS, up to eight in one
 * call: present_rects). */
#include <stdio.h>

#include "guiint.h"

const struct gfx_font *gui_font = &gfx_font_ui, *gui_bold = &gfx_font_bold, *gui_mono = &gfx_font_mono;

#define MAX_TIMERS 32
#define MAX_IDLE   8

static struct {
    struct gui_window *wins;
    int quit, code;
    struct { struct gui_window *w; int id; } cmd[8];   /* commands to run when the event is done, in order
                                                           (gui_post_command) */
    int ncmd;
    struct gui_window *modal;           /* the innermost modal window */
    struct { struct gui_widget *w; unsigned ms, due; } timer[MAX_TIMERS];
    struct { void (*fn)(void *); void *arg; unsigned ms, due; } idle[MAX_IDLE];
} G;

unsigned gui_now(void) { return glos_ticks(); }

/* GLOS's events of a window, as the toolkit takes them: one record for every kind (os_from fills it). */
struct os_event {
    unsigned type, window, time;
    int x, y;
    unsigned buttons, key, ch, mods, down;      /* (key: a key's code, a mouse's button, a wheel's notches) */
    unsigned repeat;                            /* (a key: the keyboard's repeat of one held) */
};
enum { OS_KEY = 1, OS_MOUSE, OS_WHEEL, OS_FOCUS, OS_RESIZE, OS_CLOSE, OS_LEAVE };

static unsigned dblclick = GUI_DBLCLICK;       /* [input] double_click (M9) */
static int present_list;                        /* (2.43) the GLOS has PRESENT_RECTS: a present's rectangles in one
                                                   call (gui_init; present_rects, redraw) */

unsigned gui_dblclick_ms(void) { return dblclick; }

/* The theme in force (gui.h). Slate until GLOS says. */
struct glos_theme gui_theme = {
    sizeof(struct glos_theme), "slate", 0, GLOS_ROLES,
    { [GLOS_ROLE_FACE] = 0xCCCCCC, [GLOS_ROLE_FACE_TEXT] = 0x000000, [GLOS_ROLE_FIELD] = 0xFFFFFF,
      [GLOS_ROLE_FIELD_TEXT] = 0x000000, [GLOS_ROLE_LINE] = 0x000000, [GLOS_ROLE_DIM] = 0x999999,
      [GLOS_ROLE_SHADE] = 0x666666, [GLOS_ROLE_DARK] = 0x333333, [GLOS_ROLE_MARK] = 0xCC6633,
      [GLOS_ROLE_MARK_TEXT] = 0xFFFFFF, [GLOS_ROLE_CHOSEN] = 0x333333, [GLOS_ROLE_CHOSEN_TEXT] = 0xFFFFFF,
      [GLOS_ROLE_LINK] = 0x0033CC, [GLOS_ROLE_DESK] = 0x666666, [GLOS_ROLE_FRAME] = 0x000000,
      [GLOS_ROLE_TITLE] = 0x333333, [GLOS_ROLE_TITLE_TEXT] = 0xFFFFFF, [GLOS_ROLE_TITLE_OFF] = 0x999999,
      [GLOS_ROLE_TITLE_OFF_TEXT] = 0x333333, [GLOS_ROLE_CLOSE] = 0xCC6633, [GLOS_ROLE_BAR] = 0x333333,
      [GLOS_ROLE_BAR_TEXT] = 0xFFFFFF, [GLOS_ROLE_BAR_ON] = 0xCC6633, [GLOS_ROLE_BAR_ON_TEXT] = 0xFFFFFF,
      [GLOS_ROLE_CODE_KEYWORD] = 0x0033CC, [GLOS_ROLE_CODE_STRING] = 0x006633, [GLOS_ROLE_CODE_COMMENT] = 0x666666,
      [GLOS_ROLE_CODE_NUMBER] = 0x993300, [GLOS_ROLE_CODE_TYPE] = 0x660099, [GLOS_ROLE_CODE_DIRECTIVE] = 0x996600,
      [GLOS_ROLE_ERROR] = 0xCC0000, [GLOS_ROLE_GOOD] = 0x006633 },
    1, 18, 20, 14, 16, 1,
    GLOS_FRAME_FLAT, GLOS_FILL_SOLID, 0, GLOS_BEVEL_RAISED, 0, 0, GLOS_FACE_SANS, 0,      /* (2.27: slate's style) */
    { 0xFFFFFF, 0x333333, 0x666666, 0xFF000000u, 0x000000 },
    10 };                                       /* (2.31: a title bar box's side) */

static void theme_read(void)
{
    struct glos_theme t;
    /* (2.27) what a GLOS before 2.27 doesn't say (it writes only the struct it knows): as GLOS has always drawn */
    memset(&t, 0, sizeof t);
    t.bevel = GLOS_BEVEL_RAISED;
    t.colour2[GLOS_ROLE2_LIGHT] = 0xFFFFFF, t.colour2[GLOS_ROLE2_GLOW] = 0xFF000000u;
    if (glos_theme(&t) == 0 && t.roles >= GLOS_ROLES)
        gui_theme = t;
}

/* Help (phase F): F1 in a window, when neither the app nor the widget with the keyboard has a use for it, opens
   the guide at the program's own page: HELP.EXE, beside the program, started with the program's name (NOTEPAD:
   the page NOTEPAD.MD; a program the guide has no page for gets its first page). */
static char help_dir[128], help_name[16];

int gui_help(const char *page)
{
    char cmd[300];
    if (!page || !page[0])
        page = help_name;
    snprintf(cmd, sizeof cmd, "%sHELP.EXE %s", help_dir, page);
    glos_job_run(cmd, NULL, NULL, GLOS_RUN_HIDDEN, GLOS_RUNF_DETACH, NULL);
    return glos_error() == 0;
}

int gui_init(int argc, char **argv)
{
    char v[16], name[32] = "App";
    const char *p = argc > 0 && argv[0] ? argv[0] : "", *q, *start = p;
    unsigned i;
    for (q = p; *q; q++)                        /* the program's name, for GLOS's lists: its file's, less the folder */
        if (*q == '\\' || *q == '/' || *q == ':')
            p = q + 1;
    for (i = 0; i < sizeof name - 1 && p[i] && p[i] != '.'; i++)
        name[i] = p[i];
    if (i)
        name[i] = 0;
    snprintf(help_name, sizeof help_name, "%s", i ? name : "");
    if ((size_t)(p - start) < sizeof help_dir) {        /* (its folder, with the sign that ends it; as DOS writes
                                                           a path: DJGPP's has "/", with which GLOS would take the
                                                           command for COMMAND.COM's, and that starts no app) */
        memcpy(help_dir, start, (size_t)(p - start));
        help_dir[p - start] = 0;
        for (i = 0; help_dir[i]; i++)
            if (help_dir[i] == '/')
                help_dir[i] = '\\';
    }
    if (glos_init(name, "", "") != 0)
        return -1;
    {                                           /* (2.43) PRESENT_RECTS: a present's rectangles in one call */
        struct glos_version gv;
        memset(&gv, 0, sizeof gv);
        gv.size = sizeof gv;
        present_list = glos_version(&gv) == 0 && GLOS_HAS(&gv, GLOS_DRAW_PRESENT_RECTS);
    }
    if (glos_setting_get("input", "double_click", v, sizeof v, 0) == 0 && atoi(v) >= 200 && atoi(v) <= 1000)
        dblclick = (unsigned)atoi(v);
    {
        const char *t = getenv("GUI_TRACE");    /* (the tests' lines: gui_trace) */
        gui_tracing = t && t[0] && strcmp(t, "0");
    }
    theme_read();
    gui_fonts_start(argc > 0 ? argv[0] : NULL);
    gui_style_rebase();                         /* (the base look kept: gui_theme_base, scopes' base entries) */
    return 0;
}

void gui_screen_size(int *w, int *h)
{
    struct glos_screen s;
    memset(&s, 0, sizeof s);
    s.size = sizeof s;
    if (glos_screen(&s) != 0)
        s.w = 640, s.h = 480;
    *w = s.w, *h = s.h;
}

/* (gate11) The screen less the task bar, at its foot or its top (glos_screen's work area), for what the toolkit puts
   on the screen itself: a dialog, a combo box's dropped list. The screen less 20 at its foot where GLOS gives none. */
void gui_work_area(int *x, int *y, int *w, int *h)
{
    struct glos_screen s;
    memset(&s, 0, sizeof s);
    s.size = sizeof s;
    if (glos_screen(&s) != 0)
        s.w = 640, s.h = 480;
    if (s.work_w > 0 && s.work_h > 0)
        *x = s.work_x, *y = s.work_y, *w = s.work_w, *h = s.work_h;
    else
        *x = 0, *y = 0, *w = s.w, *h = s.h - 20;
}

/* ---- the tree */

struct gui_widget *gui_new(struct gui_widget *parent, const struct gui_class *cls, size_t size)
{
    struct gui_widget *w = calloc(1, size);
    if (!w)
        abort();
    w->cls = cls;
    if (parent) {
        struct gui_widget *before = NULL;
        w->win = parent->win;
        w->parent = parent;
        if (parent->win && parent == parent->win->root && parent->last && parent->last->cls == &gui_status_class)
            before = parent->last;              /* (the status bar stays last) */
        if (before) {
            w->next = before;
            w->prev = before->prev;
            if (before->prev)
                before->prev->next = w;
            else
                parent->first = w;
            before->prev = w;
        } else {
            w->prev = parent->last;
            if (parent->last)
                parent->last->next = w;
            else
                parent->first = w;
            parent->last = w;
        }
        if (w->win)
            gui_relayout(w->win);
    }
    return w;
}

static void drop_timers(struct gui_widget *w)
{
    int i;
    for (i = 0; i < MAX_TIMERS; i++)
        if (G.timer[i].w == w)
            G.timer[i].w = NULL;
}

/* ---- the extension record (guiint.h): made when first wanted, freed with the widget (its parts with it, as the
   parity plan's steps add them) */
struct gui_ext *gui_ext_of(struct gui_widget *w)
{
    if (!w->ext)
        w->ext = calloc(1, sizeof *w->ext);
    return w->ext;
}

const struct gui_own_ops *gui_own_ops;          /* (parity plan S5) owner.c's, once a hook is set */

static void ext_free(struct gui_widget *w)
{
    gui_style_drop(w);
    if (w->ext) {
        free(w->ext->tmpl);
        free(w->ext->allow);
        free(w->ext->own);                      /* (S5: its owner-draw hooks) */
        gui_check_free(w->ext);
        if ((w->ext->bind || w->ext->binders) && gui_bind_ops)
            gui_bind_ops->forget(w);            /* (B1: its bindings gone; a root's, its window's binders) */
    }
    free(w->ext);
    w->ext = NULL;
}

/* ---- (2026-12-20) Comparisons owed before a window is next drawn (vlist.c's and code.c's finer damage): a widget whose
   content changed is compared then, after the window's layout, with what it showed when last drawn, and damages what
   differs (its settle function). */
#define OWED_MAX 32
static struct {
    struct gui_widget *w;
    void (*settle)(struct gui_widget *w);
} owed[OWED_MAX];
static int nowed;

int gui_owe(struct gui_widget *w, void (*settle)(struct gui_widget *w))
{
    int i;
    for (i = 0; i < nowed; i++)
        if (owed[i].w == w)
            return 0;
    if (nowed == OWED_MAX)
        return -1;
    owed[nowed].w = w, owed[nowed].settle = settle;
    nowed++;
    return 0;
}

static void owed_drop(struct gui_widget *w)
{
    int i = 0;
    while (i < nowed)
        if (owed[i].w == w)
            owed[i] = owed[--nowed];
        else
            i++;
}

static void owed_settle(struct gui_window *win)        /* (paint's, after the layout) win's widgets' */
{
    int i = 0;
    while (i < nowed) {
        struct gui_widget *w = owed[i].w;
        void (*settle)(struct gui_widget *w) = owed[i].settle;
        if (w->win && w->win != win) {
            i++;
            continue;
        }
        owed[i] = owed[--nowed];
        if (w->win)
            settle(w);
    }
}

static void destroy(struct gui_widget *w)
{
    struct gui_window *win = w->win;
    while (w->first) {
        struct gui_widget *c = w->first;
        w->first = c->next;
        destroy(c);
    }
    if (win) {
        if (win->focus == w)
            win->focus = NULL;
        if (win->capture == w)
            win->capture = NULL;
        if (win->hover == w)
            win->hover = NULL;
    }
    drop_timers(w);
    gui_tip_forget(w);
    if (nowed)
        owed_drop(w);
    free(w->dnd);
    if (w->cls->destroy)
        w->cls->destroy(w);
    free(w->text);
    free(w->tip);
    free(w->name);
    ext_free(w);
    free(w);
}

static void unlink_widget(struct gui_widget *w)
{
    struct gui_widget *p = w->parent;
    if (!p)
        return;
    if (w->prev)
        w->prev->next = w->next;
    else
        p->first = w->next;
    if (w->next)
        w->next->prev = w->prev;
    else
        p->last = w->prev;
    w->parent = w->next = w->prev = NULL;
}

static void set_win(struct gui_widget *w, struct gui_window *win)
{
    struct gui_widget *c;
    w->win = win;
    for (c = w->first; c; c = c->next)
        set_win(c, win);
}

static int inside_of(struct gui_widget *x, struct gui_widget *w)
{
    for (; x; x = x->parent)
        if (x == w)
            return 1;
    return 0;
}

/* w and what is in it moved to the end of another parent's children, in this window or another (a docked pane
   moved or floated: dock.c). What the old window had of it (the keys, the mouse, the pointer) it has no more. */
void gui_adopt(struct gui_widget *w, struct gui_widget *parent)
{
    struct gui_window *old = w->win;
    if (old) {
        if (inside_of(old->focus, w))
            old->focus = NULL;
        if (inside_of(old->capture, w))
            old->capture = NULL;
        if (inside_of(old->hover, w))
            old->hover = NULL;
        gui_damage(w);
        gui_relayout(old);
    }
    unlink_widget(w);
    w->parent = parent;
    w->prev = parent->last, w->next = NULL;
    if (parent->last)
        parent->last->next = w;
    else
        parent->first = w;
    parent->last = w;
    set_win(w, parent->win);
    gui_damage(w);                              /* (in its new window: a layout damages it only if it moves) */
    if (parent->win)
        gui_relayout(parent->win);
}

void gui_remove(struct gui_widget *w)
{
    struct gui_window *win = w->win;
    if (win && w->parent)
        gui_damage(w->parent);
    unlink_widget(w);
    destroy(w);
    if (win)
        gui_relayout(win);
}

void gui_clear(struct gui_widget *w)
{
    while (w->first)
        gui_remove(w->first);
    gui_damage(w);
}

int gui_visible_in(struct gui_widget *w)
{
    for (; w; w = w->parent)
        if (w->flags & GUI_HIDDEN)
            return 0;
    return 1;
}

static int usable(struct gui_widget *w)
{
    for (; w; w = w->parent)
        if (w->flags & (GUI_HIDDEN | GUI_DISABLED))
            return 0;
    return 1;
}

/* (2026-12-20) A widget not shown (it, or what it is in, hidden: another tab's page) damages nothing: nothing of it is
   drawn, and its place, where it was last laid out, is what shows there now (the Task Manager's Performance graphs and
   System page's "Running for", told each second, drew the Programs page's list under them again). What hides or shows
   it damages what it is in (gui_visible, a tab's change), and so draws it whole when it shows again. */
void gui_damage(struct gui_widget *w)
{
    if (w && w->win && gui_visible_in(w))
        gui_damage_rect(w->win, w->ext && w->ext->edged ? &w->ext->outer : &w->r);  /* (its border, padding too) */
}

static int (*focus_hooks[4])(struct gui_widget *w);   /* (view.c's, rich.c's: 2026-12-19, more than one) */

void gui_focus_damage_add(int (*hook)(struct gui_widget *w))
{
    unsigned i;
    for (i = 0; i < sizeof focus_hooks / sizeof focus_hooks[0]; i++)
        if (focus_hooks[i] == hook || !focus_hooks[i]) {
            focus_hooks[i] = hook;
            return;
        }
}

void gui_damage_focus(struct gui_widget *w)
{
    unsigned i;
    for (i = 0; i < sizeof focus_hooks / sizeof focus_hooks[0] && focus_hooks[i]; i++)
        if (focus_hooks[i](w))
            return;
    gui_damage(w);
}

void gui_damage_rect(struct gui_window *win, const struct gfx_rect *r)
{
    struct gfx_rect c = *r, all = { 0, 0, win->w, win->h };
    if (gfx_rect_cut(&c, &all))
        gfx_region_add(&win->dirty, &c);
}

void gui_relayout(struct gui_window *w)
{
    if (w)
        w->relayout = 1;
}

void (*gui_active_damage_hook)(struct gui_window *win);

/* (2026-12-19) win gained or lost the keyboard (its `active` set): its focus's look damaged, and what else is drawn by
   whether its window has it (gui_active_damage_hook, term.c's once a terminal is made: a terminal's cursor shows while
   its window is active, whatever has its focus). A layout damaged the whole window soon after before, which hid it. */
void gui_active_changed(struct gui_window *win)
{
    if (win->focus)
        gui_damage_focus(win->focus);
    if (gui_active_damage_hook && win->root)
        gui_active_damage_hook(win);
    if (win->mdi && !(win->flags & GUI_W_CHILD))       /* (parity plan M2: an MDI parent's active child, its frame,
                                                   a maximised one's boxes in the menu bar) */
        gui_mdi_ops->active(win);
}

void gui_enable(struct gui_widget *w, int on)
{
    unsigned f = on ? w->flags & ~GUI_DISABLED : w->flags | GUI_DISABLED;
    if (f != w->flags) {
        w->flags = f;
        if (!on && w->win && w->win->focus == w)
            gui_focus_next(w->win, 0);
        gui_damage(w);
    }
}

void gui_visible(struct gui_widget *w, int on)
{
    unsigned f = on ? w->flags & ~GUI_HIDDEN : w->flags | GUI_HIDDEN;
    if (f != w->flags) {
        w->flags = f;
        if (w->parent)
            gui_damage(w->parent);
        if (w->win)
            gui_relayout(w->win);
    }
}

void gui_set_mnemonic(struct gui_widget *w, const char *text)
{
    const char *p;
    w->mnemonic = 0;
    for (p = text; p && *p; p++)
        if (*p == '&') {
            if (p[1] == '&') {
                p++;
                continue;
            }
            if (p[1]) {
                unsigned c = (unsigned char)p[1];
                w->mnemonic = c >= 'A' && c <= 'Z' ? c + 32 : c;
            }
            break;
        }
}

void gui_set_text(struct gui_widget *w, const char *text)
{
    char *t, *was;
    if (w->text && !strcmp(w->text, text ? text : "") && w->cls != &gui_field_class && w->cls != &gui_combo_class) {
        /* (2026-12-19) The text it has: nothing to lay out or draw again (its key from it as ever). The window's
           layout damages all of it: the Control Panel's Eject, set as each key in a setting's field was taken, drew
           the whole window again for every key, ~0.5 s a key on the 486 (gate10). A field's caret goes to the end
           of the text it is given, so a field's and a combo box's text is set as before. */
        gui_set_mnemonic(w, w->text);
        return;
    }
    t = strdup(text ? text : "");
    if (!t)
        abort();
    if (w->parent && w->parent->cls == &gui_tabs_class)
        gui_tabs_title_damage(w);               /* (a page's title, drawn by its tabs; a new size moves the page, which
                                                   the layout damages) */
    was = w->text;
    w->text = t;
    gui_set_mnemonic(w, t);
    if (!was || !gui_text_damage(w, was, t))    /* (2026-12-21: a label's or a status line's, what of its line can
                                                   differ; a new size moves it, which the layout damages) */
        gui_damage(w);
    free(was);
    if (w->win)
        gui_relayout(w->win);
    if (w->cls == &gui_field_class || w->cls == &gui_combo_class)      /* (a field keeps its caret in its text) */
        gui_field_changed(w);
}

const char *gui_get_text(struct gui_widget *w) { return w->text ? w->text : ""; }

void gui_size(struct gui_widget *w, int pw, int ph)
{
    w->pw = pw, w->ph = ph;
    if (w->win)
        gui_relayout(w->win);
}

void gui_grow(struct gui_widget *w, int share)
{
    w->grow = share;
    if (w->win)
        gui_relayout(w->win);
}

void gui_on(struct gui_widget *w, void (*on)(struct gui_widget *, int), int id)
{
    w->on = on;
    w->id = id;
}

/* (The app's `on` functions see the theme's own look, a style's scope set aside while they run: GLOS's review's
   condition 2, docs/v1/toolkit-parity-plan.md 6.) */
void gui_send(struct gui_widget *w, int what)
{
    struct gui_scope sc;
    gui_scope_base(&sc);
    if (w->ext && (what == GUI_ON_CHANGE || what == GUI_ON_SELECT || what == GUI_ON_SORT))
        gui_check_changed(w, what);             /* (V3: touched; marked, so checked again as its value changes. B1: its
                                                   binding has the value first, a bound grid's sorting) */
    if (what == GUI_ON_CLICK && w->flags & (GUI_DEFAULT | GUI_CHECKS) && gui_check_button(w) < 0) {
        gui_scope_leave(&sc);                   /* (V3: the window's checks found something wrong: not acted on) */
        return;
    }
    if (w->on)
        w->on(w, what);
    else if (what == GUI_ON_CLICK && w->cmd && w->win)
        gui_do_command(w->win, w->cmd);         /* (a resource file's button: its command) */
    gui_scope_leave(&sc);
}

/* e to w's class, in w's look (its style's scope, its styled parents' inherited parts): 1 if it took it. */
int gui_event_to(struct gui_widget *w, struct gui_ev *e)
{
    struct gui_scope sc;
    int r;
    if (!w->cls->event)
        return 0;
    if (!gui_style_live)
        return w->cls->event(w, e);
    gui_scope_enter(w, &sc);
    r = w->cls->event(w, e);
    gui_scope_leave(&sc);
    return r;
}

int gui_is_focus(struct gui_widget *w) { return w->win && w->win->focus == w && w->win->active; }

/* ---- layout */

void gui_measure(struct gui_widget *w, int *pw, int *ph)
{
    int mw = 0, mh = 0;
    if (w->flags & GUI_HIDDEN) {
        *pw = *ph = 0;
        return;
    }
    if (gui_style_live) {                       /* (a style's scope: its font measured with; its border and padding
                                                   added, parity plan S2) */
        if (w->cls->measure) {
            struct gui_scope sc;
            gui_scope_enter(w, &sc);
            w->cls->measure(w, &mw, &mh);
            gui_scope_leave(&sc);
        }
        if (w->ext && w->ext->style)
            gui_style_grow(w, &mw, &mh);
    } else if (w->cls->measure) {
        w->cls->measure(w, &mw, &mh);
    }
    *pw = w->pw > 0 ? w->pw : mw;
    *ph = w->ph > 0 ? w->ph : mh;
}

void gui_place(struct gui_widget *w, int x, int y, int cw, int ch)
{
    w->r.x = x, w->r.y = y, w->r.w = cw, w->r.h = ch;
    if (gui_style_live) {
        if (w->ext && w->ext->style)            /* (S2: w->r inside its border and padding, its whole kept) */
            gui_style_inset(w);
        if (w->cls->layout) {
            struct gui_scope sc;
            gui_scope_enter(w, &sc);
            w->cls->layout(w);
            gui_scope_leave(&sc);
        }
    } else if (w->cls->layout) {
        w->cls->layout(w);
    }
}

/* ---- boxes */

/* (parity plan S2) A child's margins, left, top, right, bottom, are added round it: to the box's gap between it and
   the next, to its pad at the ends and the sides. */
static void box_measure(struct gui_widget *w, int *pw, int *ph)
{
    struct gui_box *b = (struct gui_box *)w;
    struct gui_widget *c;
    int along = 0, across = 0, n = 0, cw, chh, m[4];
    for (c = w->first; c; c = c->next) {
        if (c->flags & GUI_HIDDEN)
            continue;
        gui_measure(c, &cw, &chh);
        if (GUI_MARGINS(c, m))
            cw += m[0] + m[2], chh += m[1] + m[3];
        if (b->vertical) {
            along += chh;
            if (cw > across)
                across = cw;
        } else {
            along += cw;
            if (chh > across)
                across = chh;
        }
        n++;
    }
    if (n > 1)
        along += b->gap * (n - 1);
    if (b->vertical)
        *pw = across + 2 * b->pad, *ph = along + 2 * b->pad;
    else
        *pw = along + 2 * b->pad, *ph = across + 2 * b->pad;
}

/* (box_layout's) c placed with its margins round the place it is given: pos, past it and the gap, returned. */
static GUI_APART int place_in_margins(struct gui_widget *w, struct gui_widget *c, int pos, int size, int across,
                                      const int m[4])
{
    struct gui_box *b = (struct gui_box *)w;
    int a = b->vertical ? m[1] : m[0], z = b->vertical ? m[3] : m[2];
    int s = b->vertical ? m[0] : m[1], e = b->vertical ? m[2] : m[3];
    int room = across - s - e > 0 ? across - s - e : 0;
    if (b->vertical)
        gui_place(c, w->r.x + b->pad + s, w->r.y + pos + a, room, size);
    else
        gui_place(c, w->r.x + pos + a, w->r.y + b->pad + s, size, room);
    return pos + a + size + z + b->gap;
}

static void box_layout(struct gui_widget *w)
{
    struct gui_box *b = (struct gui_box *)w;
    struct gui_widget *c;
    int avail = (b->vertical ? w->r.h : w->r.w) - 2 * b->pad;
    int across = (b->vertical ? w->r.w : w->r.h) - 2 * b->pad;
    int total = 0, shares = 0, n = 0, extra, pos, cw, chh, given = 0, left, m[4];
    for (c = w->first; c; c = c->next) {
        if (c->flags & GUI_HIDDEN)
            continue;
        gui_measure(c, &cw, &chh);
        if (GUI_MARGINS(c, m))
            cw += m[0] + m[2], chh += m[1] + m[3];
        total += b->vertical ? chh : cw;
        shares += c->grow;
        n++;
    }
    if (n > 1)
        total += b->gap * (n - 1);
    extra = avail - total;
    left = shares;
    pos = b->pad;
    for (c = w->first; c; c = c->next) {
        int size;
        if (c->flags & GUI_HIDDEN) {
            c->r.w = c->r.h = 0;
            continue;
        }
        gui_measure(c, &cw, &chh);
        size = b->vertical ? chh : cw;
        if (c->grow > 0 && shares > 0) {
            int part = left == c->grow ? extra - given : extra * c->grow / shares;
            given += part;
            left -= c->grow;
            size += part;
            if (size < 0)
                size = 0;
        }
        if (GUI_MARGINS(c, m)) {                /* (its margins round the place it is given) */
            pos = place_in_margins(w, c, pos, size, across, m);
            continue;
        }
        if (b->vertical)
            gui_place(c, w->r.x + b->pad, w->r.y + pos, across, size);
        else
            gui_place(c, w->r.x + pos, w->r.y + b->pad, size, across);
        pos += size + b->gap;
    }
}

static void box_draw(struct gui_widget *w, struct gfx_surface *s)
{
    struct gui_box *b = (struct gui_box *)w;
    struct gfx_rect g = w->r;
    if (!w->ext) {                              /* (no style: the one test) */
        if (b->bg != GFX_NONE)
            gui_fill(s, &w->r, GUI_BG_RGB(b->bg));
        return;
    }
    if (gui_style_clear(w))                     /* (transparent: its parent's ground shows) */
        return;
    gui_own_edge(w, s, &g);                     /* (its ground over its padding to its border) */
    if (b->bg != GFX_NONE)
        gui_fill(s, &g, GUI_BG_RGB(b->bg));
    else if (gui_style_sets(w, GLOS_ROLE_FACE)) /* (its style's face: its ground) */
        gui_fill(s, &g, GUI_FACE);
}

const struct gui_class gui_box_class = { "box", 0, box_draw, NULL, box_measure, box_layout, NULL };

static struct gui_widget *box(struct gui_widget *parent, int vertical, int gap, int pad)
{
    struct gui_box *b = (struct gui_box *)gui_new(parent, &gui_box_class, sizeof *b);
    b->vertical = vertical;
    b->gap = gap < 0 ? GUI_GAP : gap;
    b->pad = pad < 0 ? GUI_PAD : pad;
    b->bg = GFX_NONE;
    return &b->w;
}

struct gui_widget *gui_vbox(struct gui_widget *parent, int gap, int pad) { return box(parent, 1, gap, pad); }
struct gui_widget *gui_hbox(struct gui_widget *parent, int gap, int pad) { return box(parent, 0, gap, pad); }

static void space_measure(struct gui_widget *w, int *pw, int *ph) { (void)w, *pw = 0, *ph = 0; }
static const struct gui_class space_class = { "space", 0, NULL, NULL, space_measure, NULL, NULL };

struct gui_widget *gui_space(struct gui_widget *parent, int w, int h)
{
    struct gui_widget *s = gui_new(parent, &space_class, sizeof *s);
    s->pw = w, s->ph = h;
    if (!w && !h)
        s->grow = 1;
    return s;
}

/* ---- hit-testing and drawing (children clipped to their parents) */

static struct gui_widget *hit(struct gui_widget *w, int x, int y, struct gfx_rect clip);

/* (parity plan S2) A widget with edges: its border and padding are its; what is in it is inside them. (S4) A shaped
   one is hit inside its shape alone: a press outside it is what is beneath's (its style decides, not its class). */
static GUI_APART struct gui_widget *hit_edged(struct gui_widget *w, int x, int y, struct gfx_rect clip)
{
    struct gui_widget *c, *found;
    struct gfx_rect r = w->ext->outer;
    if (w->flags & GUI_HIDDEN || !gfx_rect_cut(&r, &clip) || x < r.x || y < r.y || x >= r.x + r.w || y >= r.y + r.h)
        return NULL;
    if (w->ext->shape && !gui_style_in(w, x, y))
        return NULL;
    r = w->r;
    if (gfx_rect_cut(&r, &clip))
        for (c = w->last; c; c = c->prev)
            if ((found = hit(c, x, y, r)) != NULL)
                return found;
    return w;
}

static struct gui_widget *hit(struct gui_widget *w, int x, int y, struct gfx_rect clip)
{
    struct gui_widget *c, *found;
    struct gfx_rect r = w->r;
    if (w->ext && w->ext->edged)
        return hit_edged(w, x, y, clip);
    if (w->flags & GUI_HIDDEN || !gfx_rect_cut(&r, &clip) || x < r.x || y < r.y || x >= r.x + r.w || y >= r.y + r.h)
        return NULL;
    for (c = w->last; c; c = c->prev)          /* (the last made is above) */
        if ((found = hit(c, x, y, r)) != NULL)
            return found;
    return w;
}

struct gui_widget *gui_hit(struct gui_widget *w, int x, int y)
{
    struct gfx_rect all = { 0, 0, w->win ? w->win->w : 1 << 20, w->win ? w->win->h : 1 << 20 };
    return hit(w, x, y, all);
}

/* ---- the size grip (2026-12-14, the owner's: a window that can be sized shows it at rest; GLOS's review): the client
   area's bottom-right square, GUI_SB on a side (a scroll bar's width, as the classic size box), drawn after the widgets,
   over what is there: three ridges in the theme's light and shade on its face. A press on it sizes the window as the
   frame's corner does (glos_drag: the corner's own pixels the WM takes already); scroll bars and the status bar that run
   into it stop short (gui_grip_cut). None where the corner doesn't size the window: a fixed one, a dialog, a pop-up, a
   bare one, the desktop's, and one maximised, snapped to a half or full screen (its state, read as it is shown and as
   its size changes). Programs drawing their own windows (DOS-GL's, SDL's, the raw API's) have none: GLOS's frame is as
   it was (docs/v1/toolkit-2.md). */
struct gui_window *gui_painting;

static void grip_state(struct gui_window *w, int state)
{
    w->grip = !(w->flags & (GUI_W_FIXED | GUI_W_POPUP | GUI_W_DIALOG | GUI_W_BARE | GUI_W_DESKTOP | GUI_W_CHILD))
              && state == GLOS_WS_NORMAL && w->w >= 3 * GUI_SB && w->h >= 3 * GUI_SB;
}

static int in_grip(const struct gui_window *w, int x, int y)
{
    return w->grip && x >= w->w - GUI_SB && y >= w->h - GUI_SB && x < w->w && y < w->h;
}

int gui_grip_cut(const struct gui_window *w, struct gfx_rect *r)
{
    int gx, gy;
    if (!w || !w->grip)
        return 0;
    gx = w->w - GUI_SB, gy = w->h - GUI_SB;
    if (r->x + r->w <= gx || r->y + r->h <= gy)
        return 0;
    if (r->h > r->w) {                          /* upright: its bottom end above the square */
        if (r->y >= gy)
            return 0;
        r->h = gy - r->y;
    } else {                                    /* flat: its right end left of it */
        if (r->x >= gx)
            return 0;
        r->w = gx - r->x;
    }
    return 1;
}

static void grip_draw(const struct gui_window *w, struct gfx_surface *s)
{
    unsigned lt = gui_theme.colour2[GLOS_ROLE2_LIGHT];
    int n = GUI_SB, gx = w->w - n, gy = w->h - n, k, t, x, y;
    gfx_fill(s, gx, gy, n, n, GUI_FACE);
    for (k = 0; k < 3; k++) {                   /* a ridge: a light line (x + y == top) and two of shade below it */
        int top = 2 * (n - 2) - 2 - 4 * k;
        if (top < n - 1)
            break;
        for (t = 0; t < 3; t++)
            for (x = 1; x <= n - 2; x++)
                if ((y = top + t - x) >= 1 && y <= n - 2)
                    gfx_fill(s, gx + x, gy + y, 1, 1, t ? GUI_DIM : lt);
    }
}

/* (parity plan S2) While a widget with edges is drawn: what of its ground the piece has (its whole less its border),
   for gui_own_edge. */
static struct gui_widget *edge_w;
static struct gfx_rect edge_ground;

int gui_own_edge(struct gui_widget *w, struct gfx_surface *s, struct gfx_rect *r)
{
    struct gfx_rect g, in = w->r;
    int bw;
    if (!w->ext || !w->ext->edged)              /* (no edges: the one test) */
        return 1;
    bw = w->ext->bw;
    g.x = w->ext->outer.x + bw, g.y = w->ext->outer.y + bw;
    g.w = w->ext->outer.w - 2 * bw, g.h = w->ext->outer.h - 2 * bw;
    if (r->x == in.x)                           /* (each side on w->r's out to the border) */
        r->w += r->x - g.x, r->x = g.x;
    if (r->y == in.y)
        r->h += r->y - g.y, r->y = g.y;
    if (r->x + r->w == in.x + in.w)
        r->w = g.x + g.w - r->x;
    if (r->y + r->h == in.y + in.h)
        r->h = g.y + g.h - r->y;
    if (w == edge_w)                            /* (drawn now: the clip its ground's) */
        gfx_clip(s, &edge_ground);
    return w->ext->border == GUI_BORDER_THEME;
}

/* A styled widget and what is in it: in its scope (the children in what they inherit of it); with edges (S2), its
   class drawn in its ground (its whole less its border: gui_own_edge reaches it, the clip w->r's at first), its
   border drawn round it after, its children inside them; with a picture (S3), the picture in that ground first. */
static void draw_tree(struct gui_widget *w, struct gfx_surface *s, struct gfx_rect clip);

static GUI_APART void draw_styled(struct gui_widget *w, struct gfx_surface *s, struct gfx_rect clip)
{
    struct gui_widget *c, *was = edge_w;
    struct gfx_rect r = w->r, o;
    struct gfx_rect ground = edge_ground;
    struct gui_scope sc;
    int edged = w->ext->edged;
    o = edged ? w->ext->outer : w->r;
    if (w->flags & GUI_HIDDEN || !gfx_rect_cut(&o, &clip))
        return;
    gui_scope_enter(w, &sc);
    if (w->ext->style)                          /* (S3) its picture in its ground, before its class, which leaves
                                                   its ground to it (GUI_CLEAR): picture.c's, kept apart (the code's
                                                   layout here: the parity plan's As built (S3)) */
        gui_picture_draw(w, s, &clip);
    if (w->cls->draw) {
        if (edged) {
            int bw = w->ext->bw;
            edge_ground.x = w->ext->outer.x + bw, edge_ground.y = w->ext->outer.y + bw;
            edge_ground.w = w->ext->outer.w - 2 * bw, edge_ground.h = w->ext->outer.h - 2 * bw;
            gfx_rect_cut(&edge_ground, &clip);
            edge_w = w;
        }
        gfx_rect_cut(&r, &clip);                /* (empty: nothing of what is inside it in the piece) */
        gfx_clip(s, &r);
        w->ext->mark_drawn = 0;
        w->cls->draw(w, s);
        edge_w = was, edge_ground = ground;
    }
    if (w->ext->why && !w->ext->mark_drawn) {   /* (V3: the mark of a class that doesn't draw it) */
        struct gfx_rect m = w->r;
        if (gfx_rect_cut(&m, &clip)) {
            gfx_clip(s, &m);
            gui_mark_draw(w, s, NULL, w->r.x + w->r.w - 1);
        }
    }
    if (edged && w->ext->border > GUI_BORDER_NONE) {
        gfx_clip(s, &o);
        gui_style_border_draw(w, s);
    }
    gui_scope_children(w, &sc);
    r = w->r;
    if (gfx_rect_cut(&r, &clip))
        for (c = w->first; c; c = c->next)
            draw_tree(c, s, r);
    gui_scope_leave(&sc);
}

/* Each widget in the piece, its parents first. A widget with a style is drawn in its scope, and its children in what
   they inherit of it; one with none costs the one test (ext NULL, or no style in it: the parity plan's condition 5). */
static void draw_tree(struct gui_widget *w, struct gfx_surface *s, struct gfx_rect clip)
{
    struct gui_widget *c;
    struct gfx_rect r = w->r;
    if (w->ext && (w->ext->style || w->ext->why)) {     /* (styled, or marked (V3): out of line, the plain
                                                   path's one test kept) */
        draw_styled(w, s, clip);
        return;
    }
    if (w->flags & GUI_HIDDEN || !gfx_rect_cut(&r, &clip))
        return;
    if (w->cls->draw) {
        gfx_clip(s, &r);
        w->cls->draw(w, s);
    }
    for (c = w->first; c; c = c->next)
        draw_tree(c, s, r);
}

/* win->dirty drawn into its back buffer: the widgets (in the scope sc entered, left after), the size grip last, over
   what they drew. */
static void draw_dirty(struct gui_window *win, struct gui_scope *sc)
{
    unsigned i;
    gui_painting = win;
    for (i = 0; i < win->dirty.n; i++)
        draw_tree(win->root, &win->back, win->dirty.r[i]);
    gui_painting = NULL;
    gui_scope_leave(sc);
    if (win->grip) {                            /* (last: over what the widgets drew) */
        struct gfx_rect g = { win->w - GUI_SB, win->h - GUI_SB, GUI_SB, GUI_SB }, r;
        for (i = 0; i < win->dirty.n; i++) {
            r = g;
            if (gfx_rect_cut(&r, &win->dirty.r[i])) {
                gfx_clip(&win->back, &r);
                grip_draw(win, &win->back);
            }
        }
        gfx_clip(&win->back, NULL);
    }
}

/* The window's pixels and back buffer, found again (an app's memory may have moved: glos_ptr). */
static int surfaces(struct gui_window *win)
{
    void *pix = win->id ? glos_ptr(win->px.pixels) : 0;
    if (!pix)
        return -1;
    {
        struct gfx_fmt f = { (unsigned char)win->px.format.bpp, win->px.format.rpos, win->px.format.rsize, win->px.format.gpos,
                             win->px.format.gsize, win->px.format.bpos, win->px.format.bsize };
        gfx_init(&win->s, pix, win->px.w, win->px.h, win->px.pitch, &f);
    }
    if (!win->back_mem || win->back.w != win->w || win->back.h != win->h || win->back.fmt.bpp != win->s.fmt.bpp) {
        unsigned pitch = (unsigned)win->w * (win->s.fmt.bpp / 8u);
        free(win->back_mem);
        win->back_mem = malloc((size_t)pitch * (unsigned)(win->h > 0 ? win->h : 1) + 4);
        if (!win->back_mem)
            abort();
        gfx_init(&win->back, win->back_mem, win->w, win->h, pitch, &win->s.fmt);
        gfx_region_set(&win->dirty, NULL);
        {
            struct gfx_rect all = { 0, 0, win->w, win->h };
            gfx_region_add(&win->dirty, &all);
        }
    }
    return 0;
}

/* ---- (2026-12-19) A layout damages what it moved: each widget's place (its whole: its border too) before it, kept
   for the time it takes, against its place after; one that moved or changed its size damaged where it was and where
   it is, what is inside it with it (drawn inside it, clipped to it). What stayed where it was is left as it is: what
   changed in it, its text, its value, its class's own state laid out (a scroll bar's range), damaged it already. The
   whole window was damaged before at every layout, and any label's new text lays the window out: the Task Manager's
   status line set each second, Notepad's at each key, the Control Panel's help line at each focus move drew all of
   their windows again (a real cost on a 486). The whole as before if the tree changed while it was laid out (a class
   that makes or takes widgets as it lays them out) or the layout is another's, inside it. */
struct placed {
    struct gui_widget *w;
    struct gfx_rect r, whole;
};

static struct placed *places;
static unsigned places_room, places_n;
static int placing;

static struct gfx_rect whole_of(const struct gui_widget *w)
{
    return w->ext && w->ext->edged ? w->ext->outer : w->r;
}

static int note_places(struct gui_widget *w)    /* w and what is in it, in order: 0, or -1 with no memory */
{
    struct gui_widget *c;
    if (places_n == places_room) {
        unsigned room = places_room ? places_room * 2 : 64;
        struct placed *p = realloc(places, room * sizeof *p);
        if (!p)
            return -1;
        places = p, places_room = room;
    }
    places[places_n].w = w, places[places_n].r = w->r, places[places_n].whole = whole_of(w);
    places_n++;
    for (c = w->first; c; c = c->next)
        if (note_places(c) != 0)
            return -1;
    return 0;
}

static int same_rect(const struct gfx_rect *a, const struct gfx_rect *b)
{
    return a->x == b->x && a->y == b->y && a->w == b->w && a->h == b->h;
}

/* w and what is in it against their places before (from *i on): what moved damaged (inside: in what moved, damaged
   with it). -1 if the tree isn't the one that was. */
static int damage_moved(struct gui_window *win, struct gui_widget *w, unsigned *i, int inside)
{
    struct gui_widget *c;
    struct placed *p;
    int moved = 0;
    if (*i >= places_n || places[*i].w != w)
        return -1;
    p = &places[(*i)++];
    if (!inside) {
        struct gfx_rect now = whole_of(w);
        if (!same_rect(&p->r, &w->r) || !same_rect(&p->whole, &now)) {
            gui_damage_rect(win, &p->whole);
            gui_damage_rect(win, &now);
            moved = 1;
        }
    }
    for (c = w->first; c; c = c->next)
        if (damage_moved(win, c, i, inside || moved) != 0)
            return -1;
    return 0;
}

static void layout_window(struct gui_window *win)
{
    struct gfx_rect all = { 0, 0, win->w, win->h };
    unsigned i = 0;
    int partial = 0;
    win->relayout = 0;
    if (!placing) {
        places_n = 0;
        partial = note_places(win->root) == 0;
    }
    placing++;
    gui_place(win->root, 0, 0, win->w, win->h);
    placing--;
    if (!partial || damage_moved(win, win->root, &i, 0) != 0 || i != places_n)
        gfx_region_set(&win->dirty, &all);
}

#ifndef __DJGPP__
/* (host, 2026-12-20) What paint drew: its damage's pieces and their pixels (tests/host/glosshim.c's
   GUI_PRESENT_STATS says them at a run's end, with what was presented). */
unsigned long gui_drawn_area, gui_drawn_pieces;
#endif

/* What is damaged drawn into the window's back buffer, laid out first if it must be: 0 if nothing was. win->dirty
   says what (redraw copies it on and presents it; an MDI child's area shows it: gui_win_paint). */
static int paint(struct gui_window *win)
{
    struct gfx_rect all = { 0, 0, win->w, win->h };
    struct gui_scope sc;
    if (gui_style_epoch)                        /* (a style changed: its widgets damaged and laid out again) */
        gui_style_sweep(win);
    gui_scope_base(&sc);                        /* (a window drawn from a class's event, a pop-up's: from the theme) */
    if (win->relayout)
        layout_window(win);
    if (win->mdi && !(win->flags & GUI_W_CHILD))        /* (parity plan M2: an MDI parent's children first, which
                                                   damage it where they show) */
        gui_mdi_ops->children(win);
    if (nowed)                                  /* (what changed in its lists and code views: their finer damage) */
        owed_settle(win);
    if (!win->dirty.n) {
        gui_scope_leave(&sc);
        return 0;
    }
    if (win->dirty.rough) {                     /* (too many pieces: all of it, once) */
        gfx_region_set(&win->dirty, &all);
    }
#ifndef __DJGPP__
    {
        unsigned i;
        for (i = 0; i < win->dirty.n; i++)
            gui_drawn_area += (unsigned long)win->dirty.r[i].w * (unsigned long)win->dirty.r[i].h;
        gui_drawn_pieces += win->dirty.n;
    }
#endif
    draw_dirty(win, &sc);
    return 1;
}

#ifndef __DJGPP__
/* ---- (host, 2026-12-19) GUI_DAMAGE_CHECK=1 in the environment: each window drawn where it is damaged, then whole
   again, and the two compared (gui_damage_check). A place drawn otherwise than it is drawn whole is one whose change
   damaged too little: what the window showed there was old. Said on stderr (with the script's line, on the host's
   player) and counted; the window then shows what it is drawn whole, so that each such place is said once, where it
   happened. With GUI_DAMAGE_DUMP=DIR too, at 32 bits, its two pictures are written there (dmgNNN-part.ppm, as the
   damage drew it, and dmgNNN-whole.ppm). */
int gui_damage_misses;
unsigned long gui_damage_area;
int glosshim_line(void) __attribute__((weak));

int gui_damage_check(struct gui_window *win)
{
    struct gfx_rect all = { 0, 0, win->w, win->h }, bad;
    struct gfx_region was = win->dirty;
    struct gui_scope sc;
    int bpp = win->back.fmt.bpp / 8, x0 = win->w, y0 = win->h, x1 = -1, y1 = -1, y;
    size_t row = (size_t)win->w * (size_t)bpp, size = (size_t)win->back.pitch * (size_t)win->h;
    unsigned char *part, *px = win->back_mem;
    unsigned i;
    for (i = 0; i < win->dirty.n; i++)          /* (the pixels the damage drew) */
        gui_damage_area += (unsigned long)win->dirty.r[i].w * (unsigned long)win->dirty.r[i].h;
    if (!px || win->w <= 0 || win->h <= 0 || win->back.w != win->w || win->back.h != win->h || !(part = malloc(size)))
        return 0;
    memcpy(part, px, size);
    gfx_region_set(&win->dirty, &all);
    gui_scope_base(&sc);
    draw_dirty(win, &sc);
    win->dirty = was;
    for (y = 0; y < win->h; y++) {
        const unsigned char *a = part + (size_t)y * win->back.pitch, *b = px + (size_t)y * win->back.pitch;
        size_t i, j;
        if (!memcmp(a, b, row))
            continue;
        for (i = 0; i < row && a[i] == b[i]; i++)
            ;
        for (j = row; j > i && a[j - 1] == b[j - 1]; j--)
            ;
        if ((int)(i / (size_t)bpp) < x0)
            x0 = (int)(i / (size_t)bpp);
        if ((int)((j - 1) / (size_t)bpp) > x1)
            x1 = (int)((j - 1) / (size_t)bpp);
        if (y < y0)
            y0 = y;
        y1 = y;
    }
    if (y1 >= 0 && bpp == 4 && getenv("GUI_DAMAGE_DUMP")) {    /* (the place's two pictures, at 32 bits) */
        static int k;
        char fn[256];
        int pass, xx, yy;
        for (pass = 0; pass < 2; pass++) {
            FILE *f;
            snprintf(fn, sizeof fn, "%s/dmg%03d-%s.ppm", getenv("GUI_DAMAGE_DUMP"), k, pass ? "whole" : "part");
            if (!(f = fopen(fn, "wb")))
                break;
            fprintf(f, "P6\n%d %d\n255\n", x1 - x0 + 1, y1 - y0 + 1);
            for (yy = y0; yy <= y1; yy++)
                for (xx = x0; xx <= x1; xx++) {
                    const unsigned char *q = (pass ? px : part) + (size_t)yy * win->back.pitch + (size_t)xx * 4;
                    fputc(q[2], f), fputc(q[1], f), fputc(q[0], f);
                }
            fclose(f);
        }
        k++;
    }
    free(part);
    if (y1 < 0)
        return 0;
    bad.x = x0, bad.y = y0, bad.w = x1 - x0 + 1, bad.h = y1 - y0 + 1;
    gfx_region_add(&win->dirty, &bad);          /* (shown as drawn whole) */
    gui_damage_misses++;
    fprintf(stderr, "GUI-DAMAGE line %d: window \"%s\" %dx%d: %d,%d %dx%d drawn otherwise than whole\n",
            glosshim_line ? glosshim_line() : 0, win->gw.title, win->w, win->h, bad.x, bad.y, bad.w, bad.h);
    return 1;
}

int gui_damage_checks = -1;

/* (the host's player, as a script's shot is taken) Each shown window as it is against it drawn whole: a change that
   damaged nothing at all is drawn by no present, which leaves it for a later one to find, or none. */
void gui_damage_check_shown(void)
{
    struct gui_window *w;
    if (gui_damage_checks > 0)
        for (w = G.wins; w; w = w->next)
            if (w->id && w->shown && !w->closing && w->back_mem)
                gui_damage_check(w);
}

static int damage_checking(void)
{
    if (gui_damage_checks < 0) {
        const char *e = getenv("GUI_DAMAGE_CHECK");
        gui_damage_checks = e && e[0] && strcmp(e, "0");
    }
    return gui_damage_checks;
}
#endif

/* ---- (2026-12-20) What a present gives GLOS: the damage's pieces, merged into a few rectangles. GLOS_DRAW_PRESENT
   takes one rectangle a call, and each call is a kernel call that wakes the desktop's composer for a turn of its own
   (on a 486 that turn, and the call, cost about what composing a few thousand pixels does); the damage's bounds, one
   call, composed everything between two small changes far apart (a clock's second and a caret: the window between).
   So two rectangles are merged while their bounds cost no more than 1.3 times what they cost apart, plus
   PRESENT_CALL pixels for the call saved; while more than PRESENT_MAX are left, the pair whose bounds add the fewest
   pixels is merged. More than PRESENT_PIECES pieces (a window drawn whole in many, a rough region): their bounds, as
   before (the search is a pair at a time).
   (2.43) A GLOS with PRESENT_RECTS (VERSION's DRAW bit 14, asked at gui_init: present_list) takes up to
   GLOS_PRESENT_RECTS_MAX rectangles in one call, damaged under one lock of the desktop's, so one composer turn for
   them all: there is no call to save. So two are merged only where their bounds add no more than LIST_SPARE pixels
   to what they cover (pieces that touch or overlap, or that the region cut from one rectangle as it grew: often
   none); a rectangle inside the new bounds is dropped; while more than LIST_MAX are left, the pair whose bounds add
   the fewest pixels. All of them in one call. Chosen by the host's counts (GUI_PRESENT_STATS, the gui goldens at 16
   bits, 2026-12-21): only those that add nothing 18,954 rectangles; LIST_SPARE 256, 18,801 for 19,852 pixels more
   (130 a rectangle saved); 1,024, 18,531 (438 a rectangle); a twentieth of theirs as well, 17,752 (2,490 a
   rectangle). Without bit 14, as above. */
#define PRESENT_MAX 4
#define PRESENT_PIECES GUI_PAINT_RECTS
#define PRESENT_CALL 4096L
#define LIST_MAX GLOS_PRESENT_RECTS_MAX
#define LIST_SPARE 256L

static long rect_area(const struct gfx_rect *r) { return (long)r->w * r->h; }

static long rect_both(const struct gfx_rect *a, const struct gfx_rect *b)      /* the pixels a and b share */
{
    struct gfx_rect c = *a;
    return gfx_rect_cut(&c, b) ? rect_area(&c) : 0;
}

static int rect_in(const struct gfx_rect *a, const struct gfx_rect *b)         /* a is inside b */
{
    return a->x >= b->x && a->y >= b->y && a->x + a->w <= b->x + b->w && a->y + a->h <= b->y + b->h;
}

static void rect_join(struct gfx_rect *a, const struct gfx_rect *b)    /* a becomes a's and b's bounds */
{
    int x1 = a->x + a->w > b->x + b->w ? a->x + a->w : b->x + b->w, y1 = a->y + a->h > b->y + b->h ? a->y + a->h : b->y + b->h;
    a->x = a->x < b->x ? a->x : b->x, a->y = a->y < b->y ? a->y : b->y;
    a->w = x1 - a->x, a->h = y1 - a->y;
}

/* g's rectangles to present, into out (room for PRESENT_PIECES): how many (PRESENT_MAX at most; with PRESENT_RECTS,
   LIST_MAX). */
static unsigned present_rects(const struct gfx_region *g, struct gfx_rect *out)
{
    unsigned n = g->n, i, j, most = present_list ? LIST_MAX : PRESENT_MAX;
    if (n > PRESENT_PIECES) {
        gfx_region_bounds(g, out);
        return out->w > 0 && out->h > 0;
    }
    for (i = 0; i < n; i++)
        out[i] = g->r[i];
    while (n > 1) {
        long best_over = 0, best_add = 0;
        unsigned oi = 0, oj = 1, ai = 0, aj = 1;
        for (i = 0; i < n; i++)
            for (j = i + 1; j < n; j++) {
                struct gfx_rect b = out[i];
                long apart = rect_area(&out[i]) + rect_area(&out[j]), add, over;
                rect_join(&b, &out[j]);
                add = rect_area(&b) - apart;            /* (the pixels merging adds) */
                if (present_list) {                     /* (2.43: ... to what the two cover; no call to save) */
                    add += rect_both(&out[i], &out[j]);
                    over = add;
                } else {
                    over = add * 10 - apart * 3;        /* (... past 1.3 times apart: tenths) */
                }
                if (j == 1 || over < best_over)
                    best_over = over, oi = i, oj = j;
                if (j == 1 || add < best_add)
                    best_add = add, ai = i, aj = j;
            }
        if (n > most)
            oi = ai, oj = aj;
        else if (best_over > (present_list ? LIST_SPARE : PRESENT_CALL * 10))
            break;
        rect_join(&out[oi], &out[oj]);
        out[oj] = out[--n];
        if (present_list) {                     /* (what the new bounds took in: gone) */
            struct gfx_rect m = out[oi];
            unsigned k = 0;
            for (i = 0; i < n; i++)
                if (i == oi || !rect_in(&out[i], &m))
                    out[k++] = out[i];
            n = k;
        }
    }
    return n;
}

static void redraw(struct gui_window *win)
{
    struct gfx_rect p[PRESENT_PIECES];
    unsigned i, n;
    if (!win->id || !win->shown || win->closing)
        return;
    if (surfaces(win) != 0)
        return;
    if (!paint(win))
        return;
#ifndef __DJGPP__
    if (damage_checking())
        gui_damage_check(win);
#endif
    gfx_clip(&win->s, NULL);
    for (i = 0; i < win->dirty.n; i++) {
        const struct gfx_rect *r = &win->dirty.r[i];
        gfx_blit(&win->s, r->x, r->y, &win->back, r->x, r->y, r->w, r->h);
    }
    n = present_rects(&win->dirty, p);
    if (present_list && n) {                    /* (2.43: all in one call) */
        struct glos_rect_xywh q[LIST_MAX];
        for (i = 0; i < n; i++)
            q[i].x = p[i].x, q[i].y = p[i].y, q[i].w = p[i].w, q[i].h = p[i].h;
        glos_present_rects(win->id, q, n);
    } else {
        for (i = 0; i < n; i++)
            glos_present(win->id, p[i].x, p[i].y, p[i].w, p[i].h);
    }
    gfx_region_set(&win->dirty, NULL);
}

/* (parity plan M2, mdi.c's) An MDI child's present: its back buffer made at its client size in its parent's format
   (all of it damaged then), and what is damaged drawn there; its area shows it. How many rectangles say where, in b
   (the damage merged as a window's present merges it: room for GUI_PAINT_RECTS), or 0. */
int gui_win_paint(struct gui_window *win, const struct gfx_fmt *fmt, struct gfx_rect *b)
{
    unsigned n;
    if (win->w <= 0 || win->h <= 0 || !win->root)
        return 0;
    if (!win->back_mem || win->back.w != win->w || win->back.h != win->h || win->back.fmt.bpp != fmt->bpp) {
        unsigned pitch = (unsigned)win->w * (fmt->bpp / 8u);
        struct gfx_rect all = { 0, 0, win->w, win->h };
        free(win->back_mem);
        win->back_mem = malloc((size_t)pitch * (unsigned)win->h + 4);
        if (!win->back_mem)
            abort();
        gfx_init(&win->back, win->back_mem, win->w, win->h, pitch, fmt);
        gfx_region_set(&win->dirty, &all);
    }
    if (!paint(win))
        return 0;
#ifndef __DJGPP__
    if (damage_checking())
        gui_damage_check(win);
#endif
    n = present_rects(&win->dirty, b);
    gfx_region_set(&win->dirty, NULL);
    return (int)n;
}

/* ---- windows */

static void window_root(struct gui_window *w)
{
    struct gui_box *b = (struct gui_box *)gui_new(NULL, &gui_box_class, sizeof *b);
    b->vertical = 1;
    b->gap = 0;
    b->pad = 0;
    b->bg = GUI_BG(GLOS_ROLE_FACE);
    b->w.win = w;
    w->root = &b->w;
}

struct gui_window *gui_window_at(const char *title, int x, int y, int w, int h, unsigned flags)
{
    struct gui_window *win = calloc(1, sizeof *win);
    if (!win)
        abort();
    win->flags = flags;
    win->w = w, win->h = h;
    win->gw.x = x, win->gw.y = y;
    win->gw.flags = x < 0 && y < 0 ? GLOS_WF_ANYWHERE : 0;
    strncpy(win->gw.title, title ? title : "", sizeof win->gw.title - 1);
    window_root(win);
    win->next = G.wins;
    G.wins = win;
    return win;
}

struct gui_window *gui_window(const char *title, int w, int h, unsigned flags)
{
    return gui_window_at(title, -1, -1, w, h, flags);
}

struct gui_window *gui_window_of(unsigned id)
{
    struct gui_window *w;
    for (w = G.wins; w && id; w = w->next)     /* (0 is no GLOS window's: one not made yet, an MDI child) */
        if (w->id == id && !w->closing)
            return w;
    return NULL;
}

/* The pop-ups closed lately, and whose they were. GLOS sends a key to the window that has the keyboard as it is
   pressed: a key typed just after a menu's item was chosen, while the app (a slow PC's) had not yet closed the
   menu, comes for the pop-up, which is gone by the time it is looked at: it is the pop-up's owner's then (it was
   dropped: B typed after Layers' New Layer in Paint's suite on the 486 chose no brush). Alt+F4 the same: GLOS
   asks the pop-up to close, and the request is its owner's (Notepad was not closed after View's Line Numbers). */
static struct {
    unsigned id;
    struct gui_window *owner;
} gone_pop[8];
static unsigned gone_n;

static void popup_gone(struct gui_window *w)
{
    unsigned i;
    if (!(w->flags & GUI_W_POPUP) || !w->id || !w->owner)
        return;
    for (i = 0; i < 8; i++)
        if (gone_pop[i].id == w->id) {          /* (GLOS gives a window's number out again: whose it is now) */
            gone_pop[i].owner = w->owner;
            return;
        }
    gone_pop[gone_n % 8].id = w->id, gone_pop[gone_n % 8].owner = w->owner;
    gone_n++;
}

static struct gui_window *popup_owner(unsigned id)     /* of a pop-up that has gone: its owner, if that is there */
{
    struct gui_window *w;
    unsigned i;
    for (i = 0; i < 8; i++)
        if (gone_pop[i].id == id && gone_pop[i].owner) {
            for (w = G.wins; w; w = w->next)
                if (w == gone_pop[i].owner && !w->closing)
                    return w;
            return NULL;
        }
    return NULL;
}

int gui_window_active(struct gui_window *w) { return w->active; }

void gui_fit(struct gui_window *w)
{
    int pw, ph;
    gui_measure(w->root, &pw, &ph);
    if (pw < 80)
        pw = 80;
    if (ph < 20)
        ph = 20;
    if (w->id || w->flags & GUI_W_CHILD)
        gui_resize(w, pw, ph);
    else
        w->w = pw, w->h = ph;
}

static void put_steps(struct gui_window *w);

/* (parity plan M6; API 2.31: 5.6) Files handed to the running app (gui_on_open): GLOS_PROP_WIN_OPENS on its first
   window (the oldest made that is no dialog, pop-up, tool window or MDI child), set once GLOS has made that window;
   GLOS_EV_OPEN told to the app's fn, or kept while a modal dialog is up (the app's code under gui_modal must find
   the document it began with) and told once it has gone. */
#define OPENS_KEPT 8
static void (*open_fn)(const char *path, const char *verb);
static struct gui_window *opens_win;            /* the window the property is on (NULL: none yet) */
static struct opens_rec { char path[200], verb[16]; } *opens_kept;     /* (OPENS_KEPT of them, made by gui_on_open:
                                                   a program that takes no documents pays nothing) */
static int opens_n;

static void opens_put(void)
{
    struct gui_window *w, *first = NULL;
    if (!open_fn || opens_win)
        return;
    for (w = G.wins; w; w = w->next)            /* (the list is the newest first) */
        if (!(w->flags & (GUI_W_DIALOG | GUI_W_POPUP | GUI_W_TOOL | GUI_W_CHILD)) && !w->closing)
            first = w;
    if (first && first->id && glos_set(first->id, GLOS_PROP_WIN_OPENS, 1) == 0)
        opens_win = first;                      /* (a GLOS before 2.31 refuses it: nothing is handed over) */
}

void gui_on_open(void (*fn)(const char *path, const char *verb))
{
    if (!fn && opens_win && opens_win->id)
        glos_set(opens_win->id, GLOS_PROP_WIN_OPENS, 0);
    if (!fn)
        opens_win = NULL, opens_n = 0;
    if (fn && !opens_kept && !(opens_kept = calloc(OPENS_KEPT, sizeof *opens_kept)))
        return;                                 /* (no memory: nothing taken) */
    open_fn = fn;
    opens_put();
}

static void opens_tell(void)                    /* the files kept, told now that no modal dialog is up */
{
    while (opens_n && !G.modal && open_fn) {
        char path[200], verb[16];
        memcpy(path, opens_kept[0].path, sizeof path);
        memcpy(verb, opens_kept[0].verb, sizeof verb);
        memmove(opens_kept, opens_kept + 1, (size_t)--opens_n * sizeof opens_kept[0]);
        open_fn(path, verb);
    }
}

static void opens_got(const struct glos_ev_open *e)
{
    unsigned i;
    if (e->ev.size < sizeof *e || opens_n == OPENS_KEPT)
        return;                                 /* (eight waiting for a dialog to go: the ninth is lost) */
    for (i = 0; i < sizeof e->path - 1 && e->path[i]; i++)
        opens_kept[opens_n].path[i] = e->path[i];
    opens_kept[opens_n].path[i] = 0;
    for (i = 0; i < sizeof e->verb - 1 && e->verb[i]; i++)
        opens_kept[opens_n].verb[i] = e->verb[i];
    opens_kept[opens_n].verb[i] = 0;
    opens_n++;
    opens_tell();
}

void gui_win_realize(struct gui_window *w, int x, int y, int anywhere)
{
    unsigned f = 0, kind = GLOS_WK_NORMAL;
    glos_handle h;
    if (w->id || w->flags & GUI_W_CHILD)        /* (an MDI child has none: its area shows it) */
        return;
    if (w->flags & GUI_W_DIALOG || w->w <= 0 || w->h <= 0)
        gui_fit(w);
    if (w->flags & (GUI_W_FIXED | GUI_W_DIALOG))
        f |= GLOS_WF_FIXED;
    if (w->flags & GUI_W_POPUP)
        kind = GLOS_WK_POPUP;
    if (w->flags & GUI_W_BARE)
        f |= GLOS_WF_BARE;
    if (w->flags & GUI_W_DESKTOP)
        kind = GLOS_WK_DESKTOP;
    if (w->flags & GUI_W_TOOL)
        kind = GLOS_WK_TOOL;
    if (anywhere)
        f |= GLOS_WF_ANYWHERE;
    if (!(h = glos_window(w->gw.title, x, y, w->w, w->h, kind, f,
                          w->flags & GUI_W_TOOL && w->owner ? w->owner->id : 0)))
        return;
    memset(&w->px, 0, sizeof w->px);
    w->px.size = sizeof w->px;
    if (glos_pixels(h, &w->px) != 0) {
        glos_close(h);
        return;
    }
    w->id = h;
    w->gw.x = x, w->gw.y = y;
    w->w = w->px.w, w->h = w->px.h;
    w->relayout = 1;
    if (w->icon[0])                             /* (its own picture, asked for before GLOS's window was there) */
        gui_window_icon(w, w->icon);
    if (w->steps[2] || w->steps[3])             /* (2.18: its steps, likewise) */
        put_steps(w);
    if (w->mdi)                                 /* (an MDI parent: its title joined to a maximised child's) */
        gui_mdi_ops->title(w);
    if (gui_dnd_hook)                           /* (its widgets' drop targets: the window's DND target) */
        gui_dnd_register(w);
    if (open_fn && !opens_win)                  /* (M6: the app's first window takes documents) */
        opens_put();
    gui_end_made(w);                            /* (2.40: its modified mark, set before GLOS's window was there) */
}

/* Where a dialog goes (its frame's corner): the middle of its owner, its frame (the theme's border and title bar round
   it) within the screen less the task bar. (gate11) The sizes were GLOS's before themes, and the top a fixed 19: About
   boxes as tall as the screen leaves room for (gui_about2's, 432 pixels at 640 by 480) had their foot under the task
   bar. */
static void place_dialog(struct gui_window *w, int *x, int *y)
{
    int sw, sh, wx, wy, ww, wh, ox, oy;
    int fw = w->w + 2 * gui_theme.border, fh = w->h + 3 * gui_theme.border + gui_theme.title;
    gui_screen_size(&sw, &sh);
    gui_work_area(&wx, &wy, &ww, &wh);
    if (w->owner && gui_origin(w->owner, &ox, &oy) == 0) {
        *x = ox + (w->owner->w - w->w) / 2;
        *y = oy + (w->owner->h - w->h) / 2;
    } else {
        *x = (sw - w->w) / 2;
        *y = (sh - w->h) / 3;
    }
    if (*x + fw > wx + ww)
        *x = wx + ww - fw;
    if (*y + fh > wy + wh)
        *y = wy + wh - fh;
    if (*x < wx)
        *x = wx;
    if (*y < wy)
        *y = wy;
}

static struct gui_widget *first_focus(struct gui_widget *w)
{
    struct gui_widget *c, *f;
    if (w->flags & (GUI_HIDDEN | GUI_DISABLED))
        return NULL;
    if (w->cls->flags & GUI_C_FOCUS && !(w->flags & GUI_NOTAB))
        return w;
    for (c = w->first; c; c = c->next)
        if ((f = first_focus(c)) != NULL)
            return f;
    return NULL;
}

static void trace_focus(struct gui_widget *w);

/* (parity plan M2) An MDI child shown in its area (placed there and made the active one: mdi.c), its first focus told
   it has the keyboard; or hidden. It has no GLOS window: its area draws it. */
static void child_show(struct gui_window *w, int on)
{
    struct gui_widget *f;
    if (!w->mdi || !on == !w->shown)
        return;
    if (!on) {
        w->shown = 0;
        gui_mdi_ops->shown(w, 0);
        return;
    }
    if (w->w <= 0 || w->h <= 0)
        gui_fit(w);
    w->shown = 1;
    gui_mdi_ops->shown(w, 1);
    f = w->focus ? w->focus : first_focus(w->root);
    w->focus = NULL;
    if (f)
        gui_focus(f);
    if (gui_tracing && w->focus) {              /* (the first focus's place: laid out now) */
        if (w->relayout)
            layout_window(w);
        trace_focus(w->focus);
    }
}

void gui_show(struct gui_window *w, int on)
{
    if (w->flags & GUI_W_CHILD) {
        child_show(w, on);
        return;
    }
    if (on && !w->id) {
        int x = w->gw.x, y = w->gw.y, any = w->gw.flags & GLOS_WF_ANYWHERE;
        if (w->flags & GUI_W_DIALOG) {
            gui_fit(w);
            place_dialog(w, &x, &y);
            any = 0;
        }
        gui_win_realize(w, x, y, any);
        if (!w->id)
            return;
    }
    if (!w->id)
        return;
    if (on && !w->shown) {                      /* the first focus, told it has the keyboard (a field chooses its text) */
        struct gui_widget *f = w->focus ? w->focus : first_focus(w->root);
        w->focus = NULL;
        if (f)
            gui_focus(f);
    }
    w->shown = on;
    if (on) {
        grip_state(w, GLOS_WS_NORMAL);          /* (as it is about to be shown) */
        if (!w->active) {                       /* (2026-12-19: drawn as it will be, with the keyboard; it was drawn
                                                   without it and made active after, which damaged nothing: its
                                                   focus's look, Paint's MDI boxes and a terminal's cursor waited for
                                                   GLOS's focus event or a layout's whole damage) */
            w->active = 1;
            gui_active_changed(w);
        }
        redraw(w);                              /* (drawn before it is seen) */
        if (gui_tracing && w->focus)            /* (the first focus's place: laid out now) */
            trace_focus(w->focus);
    }
    glos_show(w->id, on ? GLOS_WS_NORMAL : GLOS_WS_HIDDEN);
}

void gui_show_nofocus(struct gui_window *w, int sx, int sy)
{
    gui_win_realize(w, sx, sy, 0);
    if (!w->id)
        return;
    w->shown = 1;
    redraw(w);
    glos_show_quiet(w->id, GLOS_WS_NORMAL);
}

void gui_title(struct gui_window *w, const char *title)
{
    strncpy(w->gw.title, title, sizeof w->gw.title - 1);
    w->gw.title[sizeof w->gw.title - 1] = 0;
    if (w->mdi)                                 /* (parity plan M2: a child's frame and its area's Window menu; a
                                                   parent's title joined to its maximised child's) */
        gui_mdi_ops->title(w);
    else if (w->id)
        glos_set_text(w->id, GLOS_PROP_WIN_TITLE, w->gw.title);
}

int gui_origin(struct gui_window *w, int *x, int *y)
{
    if (w->flags & GUI_W_CHILD)                 /* (an MDI child: its parent's, its area's place, its own in that) */
        return w->mdi ? gui_mdi_ops->origin(w, x, y) : -1;
    if (!w->id || glos_get(w->id, GLOS_PROP_WIN_X, x) != 0 || glos_get(w->id, GLOS_PROP_WIN_Y, y) != 0)
        return -1;
    return 0;
}

/* (2026-12-15) The tests' lines (guiint.h): where the focus or a chosen row is on the screen, so that a test driving
   the mouse over SSH finds it without counting pixels. Nothing before the window is on the screen. */
int gui_tracing;

void gui_trace(struct gui_window *win, const char *what, int x, int y, int w, int h)
{
    char line[96];
    int ox, oy;
    if (!win || w <= 0 || h <= 0 || gui_origin(win, &ox, &oy) != 0)
        return;                                 /* (not laid out yet, or not on the screen) */
    snprintf(line, sizeof line, "GUI %s %d %d %d %d", what, ox + x, oy + y, w, h);
    puts(line);
    fflush(NULL);                               /* (every stream: stdout itself is the C library's data, which the
                                                   shared toolkit doesn't import) */
}

static void new_pixels(struct gui_window *w)
{
    struct glos_pixels px;
    memset(&px, 0, sizeof px);
    px.size = sizeof px;
    if (glos_pixels(w->id, &px) != 0)
        return;
    w->px = px;
    w->w = px.w, w->h = px.h;
    w->relayout = 1;
    free(w->back_mem);
    w->back_mem = NULL;
}

static void put_steps(struct gui_window *w)
{
    glos_set(w->id, GLOS_PROP_WIN_BASE_W, w->steps[0]);
    glos_set(w->id, GLOS_PROP_WIN_BASE_H, w->steps[1]);
    glos_set(w->id, GLOS_PROP_WIN_STEP_W, w->steps[2]);
    glos_set(w->id, GLOS_PROP_WIN_STEP_H, w->steps[3]);
}

void gui_window_steps(struct gui_window *w, int base_w, int base_h, int step_w, int step_h)
{
    if (w->steps[0] == base_w && w->steps[1] == base_h && w->steps[2] == step_w && w->steps[3] == step_h)
        return;
    w->steps[0] = base_w, w->steps[1] = base_h, w->steps[2] = step_w, w->steps[3] = step_h;
    if (w->id)
        put_steps(w);
}

void gui_resize(struct gui_window *w, int cw, int ch)
{
    if (w->mdi && w->flags & GUI_W_CHILD) {    /* (parity plan M2: an MDI child, sized in its area) */
        gui_mdi_ops->resize(w, cw, ch);
        return;
    }
    if (!w->id) {
        w->w = cw, w->h = ch;
        return;
    }
    if (glos_resize(w->id, cw, ch) == 0)
        new_pixels(w);
}

void gui_close(struct gui_window *w)
{
    struct gui_window **p;
    if (w->closing)
        return;
    if (w == G.modal) {                         /* (gui_modal frees it) */
        w->closing = 1;
        return;
    }
    if (w->mdi) {                               /* (parity plan M2) an MDI child out of its area (closing already,
                                                   should the area's events close its parent); a parent's children
                                                   closed below, its area told nothing more */
        if (w->flags & GUI_W_CHILD)
            w->closing = 1;
        gui_mdi_ops->closed(w);
    }
    gui_menu_gone(w);                           /* (an open menu of it, or it a menu's pop-up: forgotten) */
    popup_gone(w);
    {                                           /* (and it is no gone pop-up's owner any more) */
        unsigned i;
        for (i = 0; i < 8; i++)
            if (gone_pop[i].owner == w)
                gone_pop[i].owner = NULL;
    }
    for (;;) {                                  /* pop-ups and dialogs of it go first */
        struct gui_window *o;
        for (o = G.wins; o && !(o->owner == w && !o->closing); o = o->next)
            ;
        if (!o)
            break;
        gui_close(o);
    }
    w->closing = 1;
    gui_end_gone(w);                            /* (2.40: a modified MDI child's parent's mark told anew) */
    if (w == opens_win)                         /* (GLOS takes the property away with the window) */
        opens_win = NULL;
    if (w->id)
        glos_close(w->id);
    destroy(w->root);
    w->root = NULL;
    for (p = &G.wins; *p; p = &(*p)->next)
        if (*p == w) {
            *p = w->next;
            break;
        }
    free(w->back_mem);
    gui_cmd_free(w);
    free(w);
}

/* ---- focus */

static void collect(struct gui_widget *w, struct gui_widget **list, int *n, int room)
{
    struct gui_widget *c;
    if (w->flags & (GUI_HIDDEN | GUI_DISABLED))
        return;
    if (w->cls->flags & GUI_C_FOCUS && !(w->flags & GUI_NOTAB) && *n < room)
        list[(*n)++] = w;
    for (c = w->first; c; c = c->next)
        collect(c, list, n, room);
}

static void trace_focus(struct gui_widget *w)   /* (GUI_TRACE) "GUI focus CLASS X Y W H" */
{
    char t[40];
    snprintf(t, sizeof t, "focus %s", w->cls->name ? w->cls->name : "?");
    gui_trace(w->win, t, w->r.x, w->r.y, w->r.w, w->r.h);
}

void gui_focus(struct gui_widget *w)
{
    struct gui_window *win = w ? w->win : NULL;
    struct gui_widget *old;
    struct gui_ev e;
    if (!win || win->focus == w)
        return;
    old = win->focus;
    win->focus = w;
    memset(&e, 0, sizeof e);
    if (old) {
        e.type = GUI_EV_BLUR;
        gui_event_to(old, &e);
        gui_damage_focus(old);                  /* (its look by the focus: 2026-12-19, its ring alone where its class
                                                   says so, gui_focus_damage_add) */
    }
    gui_check_left(old, w);                     /* (V3: what it left checked; the status bar as w's mark has it) */
    e.type = GUI_EV_FOCUS;
    gui_event_to(w, &e);
    gui_damage_focus(w);
    gui_scroll_reveal(w);                       /* (inside a scrolling area: into view) */
    if (gui_tracing)
        trace_focus(w);
    if (win->on_focus) {                        /* (B4: the app told, in the theme's look as its `on` is) */
        struct gui_scope sc;
        gui_scope_base(&sc);
        win->on_focus(win, w);
        gui_scope_leave(&sc);
    }
}

void gui_focus_next(struct gui_window *win, int back)
{
    struct gui_widget *list[256];
    int n = 0, i, at = -1;
    collect(win->root, list, &n, 256);
    if (!n)
        return;
    for (i = 0; i < n; i++)
        if (list[i] == win->focus)
            at = i;
    if (at < 0)
        i = back ? n - 1 : 0;
    else
        i = back ? (at + n - 1) % n : (at + 1) % n;
    gui_focus(list[i]);
}

/* (new function; docs/v1/toolkit-parity-plan.md, "Shared ground") w made visible and given the keyboard: what holds
   it opened from w outwards (a page of tabs chosen, a split's folded pane unfolded), the window laid out at once, each
   scrolling area round w scrolled to it (the innermost first), then the focus to w, or to the first widget inside it
   that takes it. What hides it that is the app's (gui_visible, a docked pane put away) it leaves: 0, the focus where
   it was. */
int gui_reveal(struct gui_widget *w)
{
    struct gui_window *win = w ? w->win : NULL;
    struct gui_widget *p, *list[1];
    int n = 0;
    if (!win)
        return 0;
    if (win->mdi && win->flags & GUI_W_CHILD)  /* (parity plan M2: an MDI child's: it restored and made the active one,
                                                   its area given its parent's keyboard) */
        gui_mdi_ops->reveal(win);
    for (p = w; p->parent; p = p->parent) {
        gui_tabs_show_page(p);
        gui_split_show_pane(p);
    }
    if (win->relayout && win->root)             /* (the pages' and panes' places, and what is hidden, are the layout's) */
        layout_window(win);
    if (!gui_visible_in(w))                     /* (before scrolling: a hidden widget's place is an old one) */
        return 0;
    for (p = w->parent; p; p = p->parent)
        if (gui_scroll_show(p, w))
            layout_window(win);
    if (w->cls->flags & GUI_C_FOCUS)            /* (w, if it takes the keyboard, out of Tab's order or not; else the
                                                   first inside it that does, in Tab's order) */
        list[n++] = w;
    else
        collect(w, list, &n, 1);
    if (n && usable(list[0]))
        gui_focus(list[0]);
    gui_damage(w);
    return 1;
}

/* ---- events */

/* The letter or digit of a set 1 key (for Alt and a letter), or 0. */
static unsigned key_letter(unsigned key)
{
    static const char row[0x33] = {
        0, 0, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', 0, 0, 0, 0,
        'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', 0, 0, 0, 0, 'a', 's',
        'd', 'f', 'g', 'h', 'j', 'k', 'l', 0, 0, 0, 0, 0, 'z', 'x', 'c', 'v',
        'b', 'n', 'm' };
    return key < sizeof row ? (unsigned char)row[key] : 0;
}

static struct gui_widget *find_mnemonic(struct gui_widget *w, unsigned c)
{
    struct gui_widget *k, *f;
    if (w->flags & (GUI_HIDDEN | GUI_DISABLED))
        return NULL;
    if (w->mnemonic == c && w->cls != &gui_menubar_class)
        return w;
    for (k = w->first; k; k = k->next)
        if ((f = find_mnemonic(k, c)) != NULL)
            return f;
    return NULL;
}

static struct gui_widget *find_flag(struct gui_widget *w, unsigned flag)
{
    struct gui_widget *k, *f;
    if (w->flags & (GUI_HIDDEN | GUI_DISABLED))
        return NULL;
    if (w->flags & flag)
        return w;
    for (k = w->first; k; k = k->next)
        if ((f = find_flag(k, flag)) != NULL)
            return f;
    return NULL;
}

/* The widget that takes the focus after w in Tab's order (a label's). */
static struct gui_widget *walk_after(struct gui_widget *x, struct gui_widget *w, int *seen)
{
    struct gui_widget *c, *f;
    if (x->flags & (GUI_HIDDEN | GUI_DISABLED))
        return NULL;
    if (*seen && x->cls->flags & GUI_C_FOCUS && !(x->flags & GUI_NOTAB))
        return x;
    if (x == w)
        *seen = 1;
    for (c = x->first; c; c = c->next)
        if ((f = walk_after(c, w, seen)) != NULL)
            return f;
    return NULL;
}

static struct gui_widget *after(struct gui_widget *w)
{
    int seen = 0;
    return walk_after(w->win->root, w, &seen);
}

static void press_widget(struct gui_widget *w)
{
    struct gui_ev e;
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_KEY;
    e.key = GUI_K_SPACE;
    e.ch = ' ';
    gui_event_to(w, &e);
}

static int deaf(struct gui_window *w)
{
    struct gui_window *o;
    if (!G.modal || w == G.modal)
        return 0;
    for (o = w; o; o = o->owner)                /* (the modal window's own pop-ups hear) */
        if (o == G.modal)
            return 0;
    return 1;
}

static int tabs_key(struct gui_window *w, struct gui_ev *e);

/* The context menu of t, or of the nearest of its parents that has one, opened at x, y of the window: 1 if
   there is one. The widget that has it is told first (GUI_ON_CONTEXT). */
static int context_menu(struct gui_window *w, struct gui_widget *t, int x, int y)
{
    for (; t && !t->context; t = t->parent)
        ;
    if (!t || !usable(t))
        return 0;
    gui_send(t, GUI_ON_CONTEXT);
    if (t->context)
        gui_popup_menu(w, t->context, x, y);
    return 1;
}

void gui_context(struct gui_widget *w, struct gui_menu *m) { w->context = m; }

/* A key in a window: its focus's, its menu bar's, its own (Tab, Enter, Esc, Alt and a letter, on_key, F1): 1 if taken.
   An MDI child's (parity plan M2: gui_win_key, from its area) leaves its parent what is the parent's: the menu bar's
   keys and F1; Ctrl+Tab and Ctrl+PgUp and PgDn while the keyboard isn't in its tabs; Tab while nothing in it takes the
   keyboard. */
static int key_in(struct gui_window *w, struct gui_ev *e)
{
    int child = (w->flags & GUI_W_CHILD) != 0;
    if (!child && !(w->flags & GUI_W_POPUP) && gui_menubar_key(w, e, 0))
        return 1;
    if (w->focus && usable(w->focus) && w->focus->keys && w->focus->keys(w->focus, e))
        return 1;                               /* (the app's own keys in it: gui_keys) */
    if (w->focus && usable(w->focus) && gui_event_to(w->focus, e))
        return 1;
    /* A pop-up's one widget has had the key (a menu, a drop-down). A pop-up that is a whole panel (the Start
       menu: it has on_key) has a window's keys from here on: Tab, Alt and a letter, its buttons, on_key. */
    if (w->flags & GUI_W_POPUP && !w->on_key)
        return 1;
    if (w->nav && gui_nav_hook && gui_nav_hook(w, e))
        return 1;                               /* (an arrow in a window that asked: the focus by direction, nav.c) */
    if (!child && gui_menubar_key(w, e, 1))
        return 1;
    if ((e->key == GUI_K_MENU && !e->mods) || (e->key == GUI_K_F10 && e->mods == GLOS_MOD_SHIFT)) {
        struct gui_widget *f = w->focus;        /* the context menu of what has the keyboard, by it */
        if (f && context_menu(w, f, f->r.x + 8, f->r.y + (f->r.h > 24 ? 24 : f->r.h)))
            return 1;
    }
    if (e->key == GUI_K_F4 && (e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT)) == GLOS_MOD_CTRL) {
        struct gui_widget *t;                   /* Ctrl+F4 in a page: its tabs' (GUI_TABS_CLOSE) */
        for (t = w->focus; t && t->cls != &gui_tabs_class; t = t->parent)
            ;
        if (t && t != w->focus && gui_event_to(t, e))
            return 1;
    }
    if ((e->key == GUI_K_TAB || e->key == GUI_K_PGUP || e->key == GUI_K_PGDN) && e->mods & GLOS_MOD_CTRL) {
        if (tabs_key(w, e))
            return 1;
        if (!(w->nav & GUI_NAV_SPATIAL))        /* (a window of the focus by direction with no tabs widget: its on_key's,
                                                   below, for a strip of its own; the dashboard plan's 8.7) */
            return !child;
    }
    if (e->key == GUI_K_TAB && !(e->mods & (GLOS_MOD_CTRL | GLOS_MOD_ALT))) {
        if (child && !first_focus(w->root))
            return 0;
        gui_focus_next(w, (e->mods & GLOS_MOD_SHIFT) != 0);
        return 1;
    }
    if ((e->key == GUI_K_ENTER || e->key == GUI_K_KPENTER) && !e->mods) {
        struct gui_widget *d = find_flag(w->root, GUI_DEFAULT);
        if (d) {
            press_widget(d);
            return 1;
        }
    }
    if (e->key == GUI_K_ESC && !e->mods) {
        struct gui_widget *c = find_flag(w->root, GUI_CANCEL);
        if (c) {
            press_widget(c);
            return 1;
        }
    }
    if (e->mods & GLOS_MOD_ALT && !(e->mods & GLOS_MOD_CTRL)) {
        unsigned c = key_letter(e->key);
        struct gui_widget *m = c ? find_mnemonic(w->root, c) : NULL;
        if (m) {
            if (m->cls == &gui_label_class) {
                struct gui_widget *n = after(m);
                if (n)
                    gui_focus(n);
            } else {
                if (m->cls->flags & GUI_C_FOCUS)
                    gui_focus(m);
                press_widget(m);
            }
            return 1;
        }
    }
    if (w->on_key && w->on_key(w, e))
        return 1;
    if (child)
        return 0;
    if (e->key == GUI_K_F1 && !e->mods) {       /* (nobody's: Help's, at this program's page) */
        gui_help(NULL);
        return 1;
    }
    return 0;
}

int gui_win_key(struct gui_window *win, struct gui_ev *e) { return key_in(win, e); }

static void dispatch(const struct os_event *ev);

/* (nav.c's: the dashboard plan's 8.2) A key made by the toolkit (a pad's), to window w as GLOS gives one: w's dialog
   or pop-up's, a modal window's deafness, a menu opening, a key let go of. */
void gui_key_as(struct gui_window *w, unsigned key, unsigned mods, int down, int repeat)
{
    struct os_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = OS_KEY, ev.window = w->id, ev.time = gui_now();
    ev.key = key, ev.mods = mods, ev.down = down != 0, ev.repeat = repeat != 0;
    dispatch(&ev);
}

int (*gui_nav_hook)(struct gui_window *w, struct gui_ev *e);
int (*gui_pad_hook)(const struct glos_ev *ev);

static void key(struct gui_window *w, const struct os_event *ev)
{
    struct gui_ev e;
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_KEY;
    e.key = ev->key, e.ch = ev->ch, e.mods = ev->mods, e.time = ev->time, e.repeat = ev->repeat;
    {                                           /* a key typed while this window's menu was opening (Alt+T, then D
                                                   at once, on a slow PC: GLOS sent it here, the pop-up not yet
                                                   having the keyboard) is the menu's: the letter chose nothing and
                                                   went to the app, the menu left open (Paint's suite, the 486).
                                                   Likewise a key sent to a menu's pop-up whose submenu was opening:
                                                   the submenu's */
        struct gui_window *p = gui_menu_popup_of(w);
        if (p)
            w = p;
    }
    key_in(w, &e);
}

static void send_ev(struct gui_widget *w, struct gui_ev *e)
{
    if (w && w->cls->event && usable(w))
        gui_event_to(w, e);
}

static void mouse(struct gui_window *w, const struct os_event *ev)
{
    struct gui_ev e;
    struct gui_widget *t;
    memset(&e, 0, sizeof e);
    e.x = ev->x, e.y = ev->y, e.buttons = ev->buttons, e.time = ev->time, e.mods = ev->mods;
    if (ev->key == 1 && ev->down && in_grip(w, ev->x, ev->y)) {        /* its size grip: sized as by its corner */
        glos_drag(w->id, GLOS_DRAG_SIZE | GLOS_DRAG_S | GLOS_DRAG_E);
        return;
    }
    if (ev->key && ev->down) {                  /* a press */
        e.type = GUI_EV_PRESS;
        e.button = ev->key;
        e.clicks = 1;
        if (w->last_press_button == ev->key && ev->time - w->last_press_time <= dblclick
            && abs(ev->x - w->last_press_x) <= 4 && abs(ev->y - w->last_press_y) <= 4) {
            e.clicks = 2;
            w->last_press_button = 0;
        } else {
            w->last_press_button = ev->key;
        }
        w->last_press_time = ev->time;
        w->last_press_x = ev->x, w->last_press_y = ev->y;
        t = gui_hit(w->root, ev->x, ev->y);
        if (!t || !usable(t))
            return;
        if (!w->capture)
            w->capture = t;
        {
            struct gui_widget *f;               /* the focus to it, or the nearest that takes it */
            for (f = t; f && !(f->cls->flags & GUI_C_FOCUS); f = f->parent)
                ;
            if (f && usable(f))
                gui_focus(f);
        }
        send_ev(w->capture, &e);
        if (e.button == 2 && !(w->flags & GUI_W_POPUP))        /* the right button: the context menu of what is
                                                                   there, the press having chosen it first */
            context_menu(w, t, ev->x, ev->y);
    } else if (ev->key) {                       /* a release */
        e.type = GUI_EV_RELEASE;
        e.button = ev->key;
        t = w->capture;
        if (!ev->buttons)
            w->capture = NULL;
        send_ev(t, &e);
    } else {                                    /* a move */
        e.type = GUI_EV_MOVE;
        if (w->capture) {
            send_ev(w->capture, &e);
            return;
        }
        if (in_grip(w, ev->x, ev->y)) {         /* over its size grip: the slant, no widget's (left as left) */
            if (w->hover) {
                struct gui_ev l = e;
                l.type = GUI_EV_LEAVE;
                send_ev(w->hover, &l);
                w->hover = NULL;
                gui_tip_at(NULL, 0, NULL);
            }
            if (!w->grip_ptr)
                glos_set(w->id, GLOS_PROP_WIN_CURSOR, GLOS_CURSOR_NWSE);
            w->grip_ptr = 1;
            return;
        }
        if (w->grip_ptr) {
            glos_set(w->id, GLOS_PROP_WIN_CURSOR, GLOS_CURSOR_ARROW);
            w->grip_ptr = 0;
        }
        t = gui_hit(w->root, ev->x, ev->y);
        if (t != w->hover) {
            struct gui_ev l = e;
            l.type = GUI_EV_LEAVE;
            send_ev(w->hover, &l);
            w->hover = t;
        }
        if (!(w->flags & GUI_W_POPUP)) {        /* its tooltip, or the one its handler says this part of it has */
            gui_tip_at(t, 0, t ? gui_tip_of(t) : NULL);    /* (V3: a mark's reason first) */
            send_ev(t, &e);
            gui_tip_moved(ev->x, ev->y);
        } else {
            send_ev(t, &e);
        }
    }
}

/* (parity plan M2, mdi.c's) An MDI child's pointer, from its area, in its own coordinates: as GLOS would give its
   window (a press, a release, a move; its wheel, to the widget under it and then its parents), and gone from it. */
void gui_win_mouse(struct gui_window *win, const struct gui_ev *e)
{
    struct os_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = OS_MOUSE, ev.time = e->time;
    ev.x = e->x, ev.y = e->y, ev.buttons = e->buttons, ev.mods = e->mods;
    if (e->type == GUI_EV_PRESS || e->type == GUI_EV_RELEASE)
        ev.key = e->button, ev.down = e->type == GUI_EV_PRESS;
    mouse(win, &ev);
}

int gui_win_wheel(struct gui_window *win, const struct gui_ev *e)
{
    struct gui_widget *t;
    struct gui_ev w = *e;
    for (t = gui_hit(win->root, e->x, e->y); t; t = t->parent)
        if (usable(t) && gui_event_to(t, &w))
            return 1;
    return 0;
}

void gui_win_leave(struct gui_window *win)
{
    struct gui_ev l;
    gui_tip_left(win);                          /* (its tooltip still to come: not later, elsewhere) */
    if (!win->hover)
        return;
    memset(&l, 0, sizeof l);
    l.type = GUI_EV_LEAVE;
    send_ev(win->hover, &l);
    win->hover = NULL;
    gui_tip_at(NULL, 0, NULL);
}

/* The GLOS window w shows in, and the pointer's shape over it (an MDI child's are its parent's). */
unsigned gui_win_handle(const struct gui_window *w)
{
    return w->flags & GUI_W_CHILD ? (w->owner ? w->owner->id : 0) : w->id;
}

void gui_win_cursor(struct gui_window *w, int shape)
{
    unsigned h = gui_win_handle(w);
    if (h)
        glos_set(h, GLOS_PROP_WIN_CURSOR, shape);
}

static void resized(struct gui_window *w)
{
    int state = GLOS_WS_NORMAL;
    if (glos_get(w->id, GLOS_PROP_WIN_STATE, &state) != 0)
        state = GLOS_WS_NORMAL;
    new_pixels(w);
    grip_state(w, state);                       /* (maximised, snapped, full screen, or back: its grip with it) */
    if (w->on_resize)
        w->on_resize(w);
}

static void (*app_events)(const struct glos_ev *ev);

void gui_on_event(void (*fn)(const struct glos_ev *ev)) { app_events = fn; }
void gui_keys(struct gui_widget *w, int (*keys)(struct gui_widget *w, struct gui_ev *e)) { w->keys = keys; }

/* One of GLOS's events as the toolkit's record of it: 1; 0: not one of a window's (the app's own to take: a
   job's, the shell's); 2: nothing to do (a typed character: its key's event had it). */
static int os_from(const struct glos_ev *e, struct os_event *o)
{
    memset(o, 0, sizeof *o);
    o->window = e->handle;
    o->time = e->time;
    switch (e->kind) {
    case GLOS_EV_KEY: {
        const struct glos_ev_key *k = (const struct glos_ev_key *)e;
        o->type = OS_KEY, o->key = k->key, o->ch = k->ch, o->mods = k->mods, o->down = k->down;
        o->repeat = k->repeat;
        return 1;
    }
    case GLOS_EV_MOUSE: {
        const struct glos_ev_mouse *m = (const struct glos_ev_mouse *)e;
        o->type = OS_MOUSE, o->x = m->x, o->y = m->y, o->buttons = m->buttons, o->key = m->button, o->down = m->down;
        o->mods = m->mods;
        return 1;
    }
    case GLOS_EV_WHEEL: {
        const struct glos_ev_wheel *m = (const struct glos_ev_wheel *)e;
        o->type = OS_WHEEL, o->x = m->x, o->y = m->y, o->buttons = m->buttons, o->key = (unsigned)m->notches, o->mods = m->mods;
        return 1;
    }
    case GLOS_EV_FOCUS:
        o->type = OS_FOCUS, o->down = ((const struct glos_ev_focus *)e)->got;
        return 1;
    case GLOS_EV_SIZE:
        o->type = OS_RESIZE;
        return 1;
    case GLOS_EV_CLOSE:
        o->type = OS_CLOSE;
        return 1;
    case GLOS_EV_LEAVE:                         /* (2.34: the pointer's events gone elsewhere; an older GLOS sends
                                                   none, and what the pointer was over stays lit until it moves in
                                                   the window again) */
        o->type = OS_LEAVE;
        return 1;
    case GLOS_EV_TEXT:
        return 2;
    }
    return 0;
}

static void dispatch(const struct os_event *ev)
{
    struct gui_window *w = gui_window_of(ev->window);
    if (!w && (ev->type == OS_KEY || ev->type == OS_CLOSE))    /* (for a pop-up that has closed since: its owner's) */
        w = popup_owner(ev->window);
    if (w && w->flags & GUI_W_CHILD)            /* (... an MDI child's: its parent's, whose keyboard and close it is) */
        w = w->owner;
    if (!w)
        return;
    if ((ev->type == OS_KEY && ev->down) || ev->type == OS_WHEEL || (ev->type == OS_MOUSE && ev->key && ev->down)
        || (ev->type == OS_FOCUS && !ev->down && !(w->flags & GUI_W_POPUP)))
        gui_tip_hide();                         /* (a key, the wheel, a press, the keyboard gone: no tooltip) */
    switch (ev->type) {
    case OS_KEY:
        if (deaf(w))
            return;
        if (!ev->down) {                        /* a key let go of: to the window that asked for them */
            if (w->on_key_up) {
                struct gui_ev e;
                memset(&e, 0, sizeof e);
                e.type = GUI_EV_KEY;
                e.key = ev->key, e.mods = ev->mods, e.time = ev->time;
                w->on_key_up(w, &e);
            }
            return;
        }
        key(w, ev);
        break;
    case OS_MOUSE:
        if (deaf(w)) {
            if (ev->key && ev->down)
                glos_focus(G.modal->id);
            return;
        }
        mouse(w, ev);
        break;
    case OS_WHEEL:                              /* to the widget under the pointer, then its parents */
        if (!deaf(w)) {
            struct gui_ev e;
            struct gui_widget *t;
            memset(&e, 0, sizeof e);
            e.type = GUI_EV_WHEEL;
            e.x = ev->x, e.y = ev->y, e.buttons = ev->buttons, e.time = ev->time, e.mods = ev->mods;
            e.wheel = (int)ev->key;
            for (t = gui_hit(w->root, ev->x, ev->y); t; t = t->parent)
                if (usable(t) && gui_event_to(t, &e))
                    break;
        }
        break;
    case OS_FOCUS:
        w->active = ev->down != 0;
        gui_active_changed(w);
        if (!ev->down && w->flags & GUI_W_POPUP && w->on_popdown)
            w->on_popdown(w);
        if (ev->down && deaf(w) && G.modal->id)
            glos_focus(G.modal->id);
        break;
    case OS_RESIZE:
        resized(w);
        break;
    case OS_LEAVE:                              /* (deaf or not: what was lit under the pointer goes out; an MDI
                                                   area passes it to the child that had the pointer) */
        gui_win_leave(w);
        if (w->grip_ptr)                        /* (its size grip's slant was GLOS's to show over it) */
            glos_set(w->id, GLOS_PROP_WIN_CURSOR, GLOS_CURSOR_ARROW), w->grip_ptr = 0;
        break;
    case OS_CLOSE:
        /* Alt+F4 with a menu open: GLOS asks the window that has the keyboard, which is the menu's pop-up. The
           menu goes, and the question is the window's whose menu it was (as it is when the pop-up has closed
           since, above: Alt+F4 typed just after a menu's item on a slow PC closed nothing, 2026-11-19). */
        if (w->flags & GUI_W_POPUP && w->owner) {
            struct gui_window *o = w->owner, *t;
            if (w->on_popdown)
                w->on_popdown(w);
            else
                gui_close(w);
            for (t = G.wins; t && t != o; t = t->next)
                ;
            if (!t || t->closing)
                return;
            w = t->flags & GUI_W_CHILD ? t->owner : t;  /* (a menu of an MDI child's: Alt+F4 is its parent's) */
        }
        if (deaf(w))
            return;
        if (w->on_close)
            w->on_close(w);
        else if (w == G.modal)
            gui_end_modal(w, 0);
        else
            gui_close(w);
        break;
    }
}

/* ---- tabs' keys, here because the window has them (Ctrl+Tab, Ctrl+PgUp/PgDn) */

/* (parity plan M2) 1 if tabs had it. In an MDI child or parent tabs have it only while the keyboard is inside them:
   otherwise it is the area's (the next child), however many tabs the window or a child has elsewhere. */
static int tabs_key(struct gui_window *w, struct gui_ev *e)
{
    struct gui_widget *t = w->focus;
    int back = (e->key == GUI_K_TAB && e->mods & GLOS_MOD_SHIFT) || e->key == GUI_K_PGUP;
    while (t && t->cls != &gui_tabs_class)
        t = t->parent;
    if (!t && !w->mdi) {                        /* the first tabs in the window */
        struct gui_widget *stack[64], *x, *k;
        int sp = 0;
        stack[sp++] = w->root;
        while (sp && !t) {
            x = stack[--sp];
            if (x->cls == &gui_tabs_class && !(x->flags & GUI_HIDDEN))
                t = x;
            for (k = x->last; k && sp < 64; k = k->prev)
                stack[sp++] = k;
        }
    }
    if (!t)
        return 0;
    gui_tabs_step(t, back ? -1 : 1);
    return 1;
}

/* ---- the loop */

void gui_timer(struct gui_widget *w, unsigned ms)
{
    int i, free_at = -1;
    for (i = 0; i < MAX_TIMERS; i++) {
        if (G.timer[i].w == w) {
            if (!ms) {
                G.timer[i].w = NULL;
                return;
            }
            G.timer[i].ms = ms;
            G.timer[i].due = gui_now() + ms;
            return;
        }
        if (!G.timer[i].w && free_at < 0)
            free_at = i;
    }
    if (ms && free_at >= 0) {
        G.timer[free_at].w = w;
        G.timer[free_at].ms = ms;
        G.timer[free_at].due = gui_now() + ms;
    }
}

void gui_idle(void (*fn)(void *), void *arg, unsigned ms)
{
    int i, free_at = -1;
    for (i = 0; i < MAX_IDLE; i++) {
        if (G.idle[i].fn == fn && G.idle[i].arg == arg) {
            if (!ms)
                G.idle[i].fn = NULL;
            else
                G.idle[i].ms = ms, G.idle[i].due = gui_now() + ms;
            return;
        }
        if (!G.idle[i].fn && free_at < 0)
            free_at = i;
    }
    if (ms && free_at >= 0) {
        G.idle[free_at].fn = fn;
        G.idle[free_at].arg = arg;
        G.idle[free_at].ms = ms;
        G.idle[free_at].due = gui_now() + ms;
    }
}

static unsigned until_due(unsigned wait)
{
    unsigned now = gui_now();
    int i;
    for (i = 0; i < MAX_TIMERS; i++)
        if (G.timer[i].w) {
            int d = (int)(G.timer[i].due - now);
            if (d < 0)
                d = 0;
            if ((unsigned)d < wait)
                wait = (unsigned)d;
        }
    for (i = 0; i < MAX_IDLE; i++)
        if (G.idle[i].fn) {
            int d = (int)(G.idle[i].due - now);
            if (d < 0)
                d = 0;
            if ((unsigned)d < wait)
                wait = (unsigned)d;
        }
    return gui_tip_due(now, wait);
}

static void fire(void)
{
    unsigned now = gui_now();
    int i;
    for (i = 0; i < MAX_TIMERS; i++)
        if (G.timer[i].w && (int)(now - G.timer[i].due) >= 0) {
            struct gui_widget *w = G.timer[i].w;
            struct gui_ev e;
            G.timer[i].due = now + G.timer[i].ms;
            memset(&e, 0, sizeof e);
            e.type = GUI_EV_TIMER;
            e.time = now;
            gui_event_to(w, &e);
        }
    for (i = 0; i < MAX_IDLE; i++)
        if (G.idle[i].fn && (int)(now - G.idle[i].due) >= 0) {
            G.idle[i].due = now + G.idle[i].ms;
            G.idle[i].fn(G.idle[i].arg);
        }
    gui_tip_fire(now);
}

void gui_close_later(struct gui_window *w)
{
    if (w && !w->closing) {
        popup_gone(w);
        w->closing = 2;
        if (w->id)
            glos_show(w->id, GLOS_WS_HIDDEN);
        else if (w->mdi && w->flags & GUI_W_CHILD && w->shown) {     /* (an MDI child: out of sight in its area) */
            w->shown = 0;
            gui_mdi_ops->shown(w, 0);
        }
    }
}

int gui_post_command(struct gui_window *w, int id)
{
    if (G.ncmd == (int)(sizeof G.cmd / sizeof G.cmd[0]))
        return -1;
    G.cmd[G.ncmd].w = w, G.cmd[G.ncmd++].id = id;
    return 0;
}

static void after_event(void)
{
    struct gui_window *w;
    for (;;) {                                  /* windows closed while their events were handled */
        for (w = G.wins; w && w->closing != 2; w = w->next)
            ;
        if (!w)
            break;
        w->closing = 0;
        gui_close(w);
    }
    while (G.ncmd) {                            /* (in order; one may post more, run after it) */
        struct gui_window *cw = G.cmd[0].w;
        int id = G.cmd[0].id;
        memmove(G.cmd, G.cmd + 1, (size_t)--G.ncmd * sizeof G.cmd[0]);
        for (w = G.wins; w && w != cw; w = w->next)
            ;
        if (w && !w->closing)
            gui_do_command(w, id);
    }
}

/* A command to its window: the app's on_command, or (parity plan S7) the standard Help menu's own (helpmenu.c, once
   the program has made one) when the app has no command of that id. */
int (*gui_help_hook)(struct gui_window *w, int id);

void gui_do_command(struct gui_window *w, int id)
{
    if (gui_help_hook && id >= GUI_ID_HELP_TOPICS && id <= GUI_ID_ABOUT && !gui_cmd_find(w, id)
        && gui_help_hook(w, id))
        return;
    if (w->on_command)
        w->on_command(w, id);
}

int gui_step(unsigned wait_ms)
{
    struct gui_window *w;
    static union {
        struct glos_ev ev;
        unsigned char room[GLOS_EV_MAX];
    } u;
    struct os_event ev;
    struct gui_scope sc;
    int got, how;
    gui_scope_base(&sc);                        /* (the theme's look while the loop turns: a class's dialog's, from
                                                   its event, the app's idle functions; the scope again on return) */
    if (opens_n && !G.modal)                    /* (files handed over while a dialog was up: M6) */
        opens_tell();
    for (w = G.wins; w; w = w->next) {
        if (w->toolbar && w->on_update)         /* (a toolbar shows what can be used now: the app asked before it
                                                   is drawn; what changed damages it) */
            gui_cmd_update(w);
        redraw(w);
    }
    got = glos_event(&u, sizeof u, until_due(wait_ms), 0) > 0;
    if (got) {
        how = os_from(&u.ev, &ev);
        if (how == 1)
            dispatch(&ev);
        else if (how == 0 && u.ev.kind == GLOS_EV_END)
            G.quit = 1;                         /* GLOS asks the app to end: its loop ends, as by gui_quit() */
        else if (how == 0 && gui_end_event(&u.ev)) {
            /* (2.40: GLOS asks whether it may end, or has called that off: endask.c; the user asked below) */
        }
        else if (how == 0 && u.ev.kind == GLOS_EV_THEME) {       /* the theme changed: every window laid out and
                                                                   drawn again in it; then the app's own turn */
            theme_read();
            gui_fonts_apply();
            gui_style_rebase();
            for (w = G.wins; w; w = w->next) {
                struct gfx_rect all = { 0, 0, w->w, w->h };
                gui_relayout(w);
                gui_damage_rect(w, &all);
            }
            if (app_events)
                app_events(&u.ev);
        } else if (how == 0 && u.ev.kind == GLOS_EV_OPEN && open_fn) {
            opens_got((const struct glos_ev_open *)&u.ev);      /* (a file handed to the app: M6) */
        } else if (how == 0 && u.ev.kind == GLOS_EV_SETTING && gui_bind_ops) {
            gui_bind_ops->setting(&u.ev);       /* (B2: settings bound in a binder follow; then the app's own turn) */
            if (app_events)
                app_events(&u.ev);
        } else if (how == 0 && gui_dnd_hook && gui_dnd_hook(&u.ev)) {
            /* (a drag's: dnd.c) */
        } else if (how == 0 && u.ev.kind == GLOS_EV_POST && gui_post_hook
                   && gui_post_hook(((const struct glos_ev_post *)&u.ev)->code)) {
            /* (the tasks' own: what they had for this thread is done) */
        } else if (how == 0 && u.ev.kind == GLOS_EV_PAD && gui_pad_hook) {
            gui_pad_hook(&u.ev);                /* (a pad's keys to the window that asked: nav.c; then the app's turn) */
            if (app_events)
                app_events(&u.ev);
        } else if (how == 0 && app_events)
            app_events(&u.ev);
    }
    after_event();
    /* The app's idle functions and the widgets' timers, while the loop goes on. Not after its end is set: an
       event that closed the last window (GLOS's close box with no on_close of the app's: Monitor) has freed
       every widget, and an idle function due in the same turn went on to use them: the app died there, now and
       then, on a slow PC under load ("no MONITOR end", code 255: one gate, 2026-11-19). */
    if (!G.quit && G.wins)
        fire();
    after_event();
    if (!G.quit)                                /* (2.40: GLOS's asking: the user asked about each modified window,
                                                   now that the event is done; its questions turn the loop) */
        gui_end_turn();
    gui_scope_leave(&sc);
    return got;
}

void gui_run(void)
{
    while (!G.quit && G.wins)
        gui_step(0xFFFFFFFFu);
    {
        struct gui_window *w;                   /* what is still damaged, drawn before the end */
        for (w = G.wins; w; w = w->next)
            redraw(w);
    }
}

void gui_quit(int code)
{
    G.quit = 1;
    G.code = code;
}

int gui_exit_code(void) { return G.code; }

struct gui_window *gui_win_list(void) { return G.wins; }
int gui_quitting(void) { return G.quit; }

int gui_modal(struct gui_window *w)
{
    struct gui_window *prev = G.modal;
    struct gui_scope sc;
    int r;
    gui_scope_base(&sc);                        /* (the theme's look, whoever opened it: the scope again on return) */
    G.modal = w;
    w->result = 0;
    gui_show(w, 1);
    while (!w->closing && !G.quit)
        gui_step(0xFFFFFFFFu);
    r = w->result;
    G.modal = prev;
    w->closing = 0;
    gui_close(w);
    gui_scope_leave(&sc);
    return r;
}

int (*gui_dnd_hook)(const struct glos_ev *ev);  /* (dnd.c sets it at the first source or target) */
int (*gui_post_hook)(unsigned code);    /* (task.c sets it at the first task: a program with no tasks has no
                                           threads, and is not linked with what they need) */
const struct gui_mdi_ops *gui_mdi_ops;  /* (mdi.c's gui_mdi sets it: a program with no MDI area links none of it) */

void gui_modal_on(struct gui_window *w)
{
    w->modal_prev = G.modal;
    G.modal = w;
    gui_show(w, 1);
}

void gui_modal_off(struct gui_window *w)
{
    struct gui_window *m;
    if (G.modal == w) {
        G.modal = w->modal_prev;
    } else {                                    /* (one under another: taken out of the chain) */
        for (m = G.modal; m && m->modal_prev != w; m = m->modal_prev)
            ;
        if (m)
            m->modal_prev = w->modal_prev;
    }
}

void gui_end_modal(struct gui_window *w, int result)
{
    w->result = result;
    w->closing = 1;
}
