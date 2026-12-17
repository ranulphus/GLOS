/* Checks and their marks (include/glos/gui.h; docs/v1/toolkit-parity-plan.md 3, step V3): WinForms' Validating and
 * ErrorProvider. A widget's check (gui_set_check) is run when the keyboard leaves it (once its value has been
 * changed: one the user only passes through isn't marked for being empty), and for every checked widget of a
 * window (or of the page of tabs the button is on) when its default button, or a button with GUI_CHECKS, is about
 * to be acted on (gui_send): if one is wrong, the button isn't, the first wrong widget is revealed (gui_reveal) and
 * each wrong one shows its mark. A marked widget is checked again at each change of its value, so the mark goes as
 * soon as it is right. The mark: the widget's frame in the theme's error colour and the error glyph inside it at its
 * right end (a field's text 18 pixels narrower while it shows: nothing moves), the reason as its tooltip, and on the
 * window's status bar while it has the keyboard (what the bar said put back after). Leaving a widget never traps
 * the keyboard: it is only marked. A field with a template is wrong while it is partly filled, before its check is
 * asked.
 *
 * The check, its context and the mark live in the widget's extension record (guiint.h's gui_ext). The toolkit's
 * own checks (gui_check_setting, gui_check_host ...) are checks.c's, so that an app that uses none links nothing of
 * the settings' code. */
#include <stdio.h>

#include "glos/config.h"
#include "guiint.h"

const struct gui_bind_ops *gui_bind_ops;        /* (B1: bind.c's, set by gui_binder; NULL in a program that binds
                                                   nothing) */

/* ---- the value a check is given */

/* w's value as text: a field's or a combo box's text (one with a template: what is shown when every place it needs
   has a character, "" when none has; -1 while it is partly filled, the reason in why), a spin box's or a slider's
   number, a choice's item, a date field's yyyymmdd or a time field's hhmmss, an editor's lines; else its text. */
static int value_of(struct gui_widget *w, char *out, int room, char *why, int wroom)
{
    const char *m = w->ext ? w->ext->tmpl : NULL;
    if ((w->cls == &gui_field_class || w->cls == &gui_combo_class) && m) {
        char raw[MASK_MAX + 1];
        if (mask_strip(m, gui_get_text(w), raw, sizeof raw) == 0) {
            snprintf(out, (size_t)room, "%s", "");
            return 0;
        }
        if (!mask_complete(m, gui_get_text(w))) {
            snprintf(why, (size_t)wroom, GUI_T("Not filled in: each _ wants a character"));
            return -1;
        }
        snprintf(out, (size_t)room, "%s", gui_get_text(w));
        return 0;
    }
    if (!strcmp(w->cls->name, "number")) {
        snprintf(out, (size_t)room, "%d", gui_value(w));
    } else if (!strcmp(w->cls->name, "choice")) {
        const char *items[64];
        int chars, n = gui_res_choice(w, &chars, items, 64), v = gui_value(w);
        snprintf(out, (size_t)room, "%s", v >= 0 && v < n && v < 64 ? items[v] : "");
    } else if (!strcmp(w->cls->name, "datetime")) {
        snprintf(out, (size_t)room, "%d", gui_datetime_get(w));
    } else if (!strcmp(w->cls->name, "editor")) {      /* (V4: its lines, as much as fits; its text isn't w->text) */
        size_t n = gui_editor_get(w, out, (size_t)room - 1);
        out[n < (size_t)room - 1 ? n : (size_t)room - 1] = 0;
    } else {
        snprintf(out, (size_t)room, "%s", gui_get_text(w));
    }
    return 0;
}

/* ---- marks */

static struct gui_widget *status_of(struct gui_window *win)    /* the window's status bar (kept last), or NULL */
{
    struct gui_widget *s = win && win->root ? win->root->last : NULL;
    return s && s->cls == &gui_status_class ? s : NULL;
}

/* The status bar as the keyboard's widget has it: its reason while it is marked, what the bar said before put back
   when it no longer is (unless the app has written the bar since). */
static void status_sync(struct gui_window *win)
{
    struct gui_widget *s = status_of(win), *f = win ? win->focus : NULL;
    struct gui_ext *e;
    const char *why = f && f->ext && f->ext->why ? f->ext->why : NULL;
    if (!s || !(e = why || s->ext ? gui_ext_of(s) : NULL))
        return;
    if (why) {
        if (!e->status_was && !(e->status_was = strdup(gui_get_text(s))))
            return;
        free(e->status_put);
        e->status_put = strdup(why);
        if (strcmp(gui_get_text(s), why))
            gui_set_text(s, why);
    } else if (e->status_was) {
        if (e->status_put && !strcmp(gui_get_text(s), e->status_put))
            gui_set_text(s, e->status_was);     /* (the bar as it was: the app hasn't written it since) */
        free(e->status_was);
        free(e->status_put);
        e->status_was = e->status_put = NULL;
    }
}

/* w's mark: why (NULL: none), and whose (1 the app's, gui_error; 0 its check's). */
static void mark(struct gui_widget *w, const char *why, int app)
{
    struct gui_ext *e = why || w->ext ? gui_ext_of(w) : NULL;
    if (!e || (!why && !e->why) || (why && e->why && !strcmp(why, e->why) && e->app_error == app))
        return;
    free(e->why);
    e->why = why ? strdup(why) : NULL;
    e->app_error = (unsigned char)(e->why && app);
    gui_damage(w);
    if (w->win)
        status_sync(w->win);
}

int gui_marked(const struct gui_widget *w) { return w->ext && w->ext->why; }

const char *gui_tip_of(struct gui_widget *w) { return w->ext && w->ext->why ? w->ext->why : w->tip; }

void gui_mark_draw(struct gui_widget *w, struct gfx_surface *s, const struct gfx_rect *frame, int right)
{
    const struct gfx_rect *f = frame ? frame : &w->r;
    if (!w->ext || !w->ext->why)
        return;
    w->ext->mark_drawn = 1;
    gui_frame(s, f, GUI_ROLE(GLOS_ROLE_ERROR));
    if (right - GUI_ICON_W - 1 > f->x)          /* (the glyph inside the frame at its right end, if it fits) */
        gui_draw_icon_ink(s, right - GUI_ICON_W - 1, f->y + (f->h - GUI_ICON_W) / 2, gui_glyph("error"), GUI_ICON_W,
                          GUI_ROLE(GLOS_ROLE_ERROR));
}

/* w can be put right by the user: it and its parents enabled, and nothing hides it but a page of tabs not chosen or
   a split's pane folded away (which gui_reveal opens). */
static int check_usable(struct gui_widget *w)
{
    struct gui_widget *p;
    for (p = w; p; p = p->parent) {
        if (p->flags & GUI_DISABLED)
            return 0;
        if (p->flags & GUI_HIDDEN && !(p->parent && (p->parent->cls == &gui_tabs_class
                                                     || !strcmp(p->parent->cls->name, "split"))))
            return 0;
    }
    return 1;
}

/* ---- running a check */

/* w checked now: marked or not. 0 right (or no check), -1 wrong (its check's, its template's or, B1, its binding's:
   after its own). An app's own mark (gui_error) stays while the check finds nothing wrong. */
static int run(struct gui_widget *w)
{
    struct gui_ext *e = w->ext;
    char text[1024], why[160];                 /* (an editor's lines: a setting of lines, 1 KB as the binding's) */
    if (!e || (!e->check && !e->tmpl && !e->bind))
        return 0;
    why[0] = 0;
    if (value_of(w, text, sizeof text, why, sizeof why) == 0) {
        struct gui_scope sc;
        int r = 0;
        if (e->check) {                         /* (an app's function: in the theme's look, as its `on` is) */
            gui_scope_base(&sc);
            r = e->check(w, text, why, sizeof why, e->check_ctx);
            gui_scope_leave(&sc);
        }
        if (r == 0 && e->bind && gui_bind_ops)  /* (B1: the value's form, room and check: the binding's) */
            r = gui_bind_ops->check(w, why, sizeof why);
        if (r == 0) {
            if (e->why && !e->app_error)
                mark(w, NULL, 0);
            return 0;
        }
        if (!why[0])
            snprintf(why, sizeof why, "%s", GUI_T("Not right"));
    }
    mark(w, why, 0);
    return -1;
}

void gui_set_check(struct gui_widget *w, gui_check_fn fn, void *ctx)
{
    struct gui_ext *e = fn || w->ext ? gui_ext_of(w) : NULL;
    if (!e)
        return;
    e->check = fn, e->check_ctx = ctx;
    if (!fn && e->why && !e->app_error)
        mark(w, NULL, 0);
}

void gui_error(struct gui_widget *w, const char *why)
{
    mark(w, why && *why ? why : NULL, 1);
}

/* (core.c's gui_focus) the keyboard left `left` for `to`: left checked if its value was changed (or it is marked: one
   the user only passes through waits for the window's checks), the status bar to what `to` has */
void gui_check_left(struct gui_widget *left, struct gui_widget *to)
{
    if (left && left->ext && left->ext->left)  /* (G2: a grid's editor: its edit committed, or marked) */
        left->ext->left(left);
    if (left && left->ext && (left->ext->touched || left->ext->why) && check_usable(left))
        run(left);
    if (left && left->ext && left->ext->bind && gui_bind_ops)  /* (B1: GUI_BIND_NOW's value written, if it passed) */
        gui_bind_ops->left(left);
    if (to && to->win)
        status_sync(to->win);
    else if (left && left->win)
        status_sync(left->win);
}

/* (core.c's gui_send) w's value changed: its binding told first (B1: the binder has the value before the app's `on`);
   touched (checked as it is left); a mark of the app's gone with the value it was about; a marked widget checked
   again. GUI_ON_SORT (a bound grid's head): the binding alone. */
void gui_check_changed(struct gui_widget *w, int what)
{
    struct gui_ext *e = w->ext;
    if (!e)
        return;
    if (e->bind && gui_bind_ops)
        gui_bind_ops->sent(w, what);
    if (what == GUI_ON_SORT || !(e = w->ext))
        return;
    e->touched = 1;
    if (!e->why)
        return;
    if (e->app_error)
        mark(w, NULL, 0);
    run(w);
}

/* ---- a window's checks */

static void check_tree(struct gui_widget *w, struct gui_widget **first, int *wrong)
{
    struct gui_widget *c;
    if (w->ext && (w->ext->check || w->ext->tmpl || w->ext->bind) && check_usable(w) && run(w) < 0) {
        if (!*first)
            *first = w;
        ++*wrong;
    }
    for (c = w->first; c; c = c->next)
        check_tree(c, first, wrong);
}

/* The checks of what is in w (a window's root, or a page of tabs): 0, or -1 with the first wrong widget revealed. */
static int check_in(struct gui_widget *w)
{
    struct gui_widget *first = NULL;
    int wrong = 0;
    check_tree(w, &first, &wrong);
    if (!first)
        return 0;
    gui_reveal(first);                          /* (its page chosen, unfolded, scrolled to, the keyboard given it) */
    status_sync(first->win);
    return -1;
}

/* (bind.c's) each of ws checked: 0, or -1 with the wrong ones marked and the first revealed */
int gui_check_these(struct gui_widget *const *ws, int n)
{
    struct gui_widget *first = NULL;
    int i;
    for (i = 0; i < n; i++)
        if (run(ws[i]) < 0 && !first)
            first = ws[i];
    if (!first)
        return 0;
    gui_reveal(first);
    status_sync(first->win);
    return -1;
}

int gui_check_all(struct gui_window *win)
{
    return win && win->root ? check_in(win->root) : 0;
}

static int count_marks(struct gui_widget *w)
{
    struct gui_widget *c;
    int n = w->ext && w->ext->why;
    for (c = w->first; c; c = c->next)
        n += count_marks(c);
    return n;
}

int gui_errors(struct gui_window *win)
{
    return win && win->root ? count_marks(win->root) : 0;
}

/* (core.c's gui_send) a button about to be acted on: the checks first, if it is the default button or has GUI_CHECKS
   (a cancel button never): of the page of tabs it is on, its own (Controls' pages, a wizard's), or of the whole
   window if it is on none (a dialog's OK under its pages). 0: go on; -1: something is wrong, the button isn't
   acted on. */
int gui_check_button(struct gui_widget *w)
{
    struct gui_widget *p;
    if (w->cls != &gui_button_class || !(w->flags & (GUI_DEFAULT | GUI_CHECKS)) || w->flags & GUI_CANCEL || !w->win)
        return 0;
    for (p = w; p->parent && p->parent->cls != &gui_tabs_class; p = p->parent)
        ;
    return check_in(p->parent ? p : w->win->root);
}

/* (core.c's ext_free) the record's parts of V3 */
void gui_check_free(struct gui_ext *e)
{
    free(e->why);
    free(e->status_was);
    free(e->status_put);
}
