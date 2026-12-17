/* Before GLOS ends (API 2.39, proposed: docs/v1/end-session.md; docs/v1/toolkit-2.md, "Before GLOS ends").
 *
 * GLOS asks every app whether it may end (GLOS_EV_QUERY_END: a restart, shutting down, glos exit, an update's
 * restart) and waits 5 seconds for its answer (CORE END: YES, NO, or ASKING and then YES or NO within 5 minutes).
 * The toolkit answers for the app: YES at once with no window modified (gui_window_modified); else ASKING at once,
 * and once the event is done (gui_end_turn, from the end of gui_step's turn) each modified window is brought to
 * the front and asked about: Save, Don't Save, Cancel. Or the app answers for itself (gui_on_query_end), asking
 * with gui_end_ask and answering with gui_end_reply. GLOS_EV_END_CANCELLED (someone said NO) closes the question
 * that is up. The windows' modified marks are GLOS's too (GLOS_PROP_WIN_MODIFIED): an app that is silent at 5 s
 * with one is taken as ASKING, not YES, so a busy app keeps its work. A GLOS before 2.39 sends neither event and
 * refuses the property: the app ends as it always has. */
#include <stdio.h>

#include "guiint.h"

static struct {
    unsigned ask, why;                  /* the asking's (GLOS_EV_QUERY_END's) */
    int on;                             /* it is on, and this app's YES or NO not given yet */
    int due;                            /* the toolkit's asking of the user is due, once the event is done */
    int busy;                           /* ... and is under way (a question of it may be up) */
    struct gui_window *up;              /* the question shown (gui_end_dialog's), or NULL */
    int (*fn)(int why);                 /* the app's own answer (gui_on_query_end), or NULL */
} E;

static void say(unsigned answer)
{
    glos_end_reply(E.ask, answer);
    if (answer != GLOS_END_ASKING)
        E.on = 0;
}

/* ---- the windows' marks */

static void modified_put(struct gui_window *top)       /* GLOS told: top's own mark, or any of its children's */
{
    struct gui_window *c;
    int any = top->modified;
    for (c = gui_win_list(); c && !any; c = c->next)
        if (c->flags & GUI_W_CHILD && c->owner == top && c->modified && !c->closing)
            any = 1;
    if (top->id)                                /* (a GLOS before 2.39 refuses it: nothing more to do) */
        glos_set(top->id, GLOS_PROP_WIN_MODIFIED, any);
}

void gui_window_modified(struct gui_window *w, int on)
{
    if (!w || w->modified == (on != 0))
        return;
    w->modified = on != 0;
    modified_put(w->flags & GUI_W_CHILD && w->owner ? w->owner : w);
}

void gui_window_on_save(struct gui_window *w, int (*save)(struct gui_window *w))
{
    if (w)
        w->on_save = save;
}

void gui_end_made(struct gui_window *w)         /* (core.c) w's GLOS window made: its mark, set before, told */
{
    struct gui_window *c;
    int any = w->modified;
    for (c = gui_win_list(); c && !any; c = c->next)
        any = c->flags & GUI_W_CHILD && c->owner == w && c->modified;
    if (any)
        modified_put(w);
}

void gui_end_gone(struct gui_window *w)         /* (core.c) w closing: a modified MDI child's parent told anew */
{
    if (w->modified && w->flags & GUI_W_CHILD && w->owner) {
        w->modified = 0;
        modified_put(w->owner);
    }
}

/* ---- the question */

/* What it says GLOS will do (why), round the document's name. */
static const char *words(unsigned why)
{
    switch (why) {
    case GLOS_END_RESTART: return GUI_T("Save changes to %s before GLOS restarts?");
    case GLOS_END_POWEROFF: return GUI_T("Save changes to %s before GLOS shuts down?");
    case GLOS_END_EXIT: return GUI_T("Save changes to %s before GLOS leaves for DOS?");
    case GLOS_END_UPDATE: return GUI_T("Save changes to %s before GLOS restarts to install an update?");
    }
    return GUI_T("Save changes to %s before GLOS ends?");      /* (a reason a later GLOS has) */
}

/* A title's name, less a "*" marking changes (at either end) and the spaces round it. */
static void bare(const char *from, size_t n, char *out, size_t room)
{
    while (n && (*from == '*' || *from == ' '))
        from++, n--;
    while (n && (from[n - 1] == '*' || from[n - 1] == ' '))
        n--;
    snprintf(out, room, "%.*s", (int)n, from);
}

/* The window's document: its title up to the last " - " ("NOTES.TXT - Notepad"), an MDI child's whole title. */
static void doc_name(const struct gui_window *w, char *out, size_t room)
{
    const char *t = w->gw.title, *p, *cut = NULL;
    for (p = t; (p = strstr(p, " - ")) != NULL; p += 3)
        cut = p;
    bare(t, cut && !(w->flags & GUI_W_CHILD) ? (size_t)(cut - t) : strlen(t), out, room);
}

/* The app's name, the question's title: its window's title after the last " - " ("Notepad"), or all of it. */
static void app_name(const struct gui_window *w, char *out, size_t room)
{
    const char *t = w->gw.title, *p, *cut = NULL;
    for (p = t; (p = strstr(p, " - ")) != NULL; p += 3)
        cut = p + 3;
    bare(cut ? cut : t, strlen(cut ? cut : t), out, room);
    if (!out[0])
        snprintf(out, room, "GLOS");
}

/* w in front, with the keyboard: its GLOS window (restored if minimised), an MDI child made the active one. */
static void to_front(struct gui_window *w)
{
    struct gui_window *top = w->flags & GUI_W_CHILD && w->owner ? w->owner : w;
    int state;
    if (top->id) {
        if (glos_get(top->id, GLOS_PROP_WIN_STATE, &state) == 0 && state == GLOS_WS_MIN)
            glos_show(top->id, GLOS_WS_SHOWN);
        glos_focus(top->id);
    }
    if (w != top && w->mdi && w->shown && gui_mdi_ops)
        gui_mdi_ops->reveal(w);
}

static int ask_one(struct gui_window *w, const char *name, int with_save)
{
    char text[400], title[64];
    unsigned ask = E.ask;
    struct gui_window *top;
    int r;
    if (!E.on || !w || gui_quitting())
        return 0;
    top = w->flags & GUI_W_CHILD && w->owner ? w->owner : w;
    to_front(w);
    app_name(top, title, sizeof title);
    snprintf(text, sizeof text, words(E.why), name && name[0] ? name : GUI_T("Untitled"));
    r = gui_end_dialog(top, title, text, with_save, &E.up);
    if (!E.on || E.ask != ask || gui_quitting())
        return 0;                               /* (called off: closed by GLOS_EV_END_CANCELLED; or the app ends) */
    return r ? r : GUI_CANCEL_R;
}

int gui_end_ask(struct gui_window *owner, const char *name) { return ask_one(owner, name, 1); }

/* ---- the asking */

static int alive(const struct gui_window *w)
{
    const struct gui_window *o;
    for (o = gui_win_list(); o && o != w; o = o->next)
        ;
    return o && !o->closing;
}

/* The toolkit's own answer, once ASKING has been said: each modified window asked about, the oldest first. */
static void ask_all(void)
{
    struct gui_window *list[32], *w;
    unsigned ask = E.ask;
    int n = 0, i, r;
    for (w = gui_win_list(); w && n < 32; w = w->next)        /* (the list is the newest first) */
        if (w->modified && !w->closing)
            list[n++] = w;
    for (i = n - 1; i >= 0; i--) {
        char name[64];
        w = list[i];
        if (!E.on || E.ask != ask)
            return;
        if (!alive(w) || !w->modified)          /* (gone, or saved, since) */
            continue;
        doc_name(w, name, sizeof name);
        if ((r = ask_one(w, name, w->on_save != NULL)) == 0)
            return;                             /* (the asking over: nothing to say) */
        if (r == GUI_NO)
            continue;
        if (r == GUI_YES && alive(w) && w->on_save && w->on_save(w) == 0)
            continue;
        if (E.on && E.ask == ask)               /* Cancel; or the save failed, or its Save As was cancelled */
            say(GLOS_END_NO);
        return;
    }
    if (E.on && E.ask == ask)
        say(GLOS_END_YES);
}

void gui_end_turn(void)                         /* (gui_step's, at its turn's end) the toolkit's asking, if due */
{
    while (E.due && !E.busy) {                  /* (one asked for while the last was under way: now) */
        E.due = 0;
        if (!E.on)
            continue;
        E.busy = 1;
        ask_all();
        E.busy = 0;
    }
}

static int any_modified(void)
{
    struct gui_window *w;
    for (w = gui_win_list(); w; w = w->next)
        if (w->modified && !w->closing)
            return 1;
    return 0;
}

int gui_end_event(const struct glos_ev *e)      /* (gui_step's) 1: GLOS's asking's, taken */
{
    if (e->kind == GLOS_EV_QUERY_END) {
        const struct glos_ev_query_end *q = (const struct glos_ev_query_end *)e;
        int r;
        if (e->size < sizeof *q)
            return 1;
        E.ask = q->ask, E.why = q->why, E.on = 1, E.due = 0;
        if (E.fn) {                             /* the app's own answer */
            r = E.fn((int)q->why);
            if (E.on)
                say(r == GLOS_END_NO ? GLOS_END_NO : r == GLOS_END_ASKING ? GLOS_END_ASKING : GLOS_END_YES);
        } else if (!any_modified()) {
            say(GLOS_END_YES);
        } else {                                /* asking the user: after this event (gui_end_turn) */
            say(GLOS_END_ASKING);
            E.due = 1;
        }
        return 1;
    }
    if (e->kind == GLOS_EV_END_CANCELLED) {
        const struct glos_ev_end_cancelled *c = (const struct glos_ev_end_cancelled *)e;
        if (e->size >= sizeof *c && c->ask != E.ask)
            return 1;                           /* (an earlier asking's) */
        E.on = 0, E.due = 0;
        if (E.up)
            gui_end_modal(E.up, 0);
        if (E.fn)
            E.fn(0);
        return 1;
    }
    return 0;
}

void gui_on_query_end(int (*fn)(int why)) { E.fn = fn; }

int gui_end_reply(int answer)
{
    if (!E.on || answer < GLOS_END_NO || answer > GLOS_END_ASKING)
        return -1;
    say((unsigned)answer);
    return 0;
}
