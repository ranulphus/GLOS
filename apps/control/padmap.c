/* The Joystick page's "Map by pressing..." (phase D's D5 leftover; the owner's "finish the shell", 2026-12-11):
 * [joystick] map's eight words found by moving and pressing, not typed. A dialog asks for each of the game port's
 * parts in turn: joystick A's stick to the right, then down; joystick B's (a second stick, a throttle or a rudder)
 * the same, or Skip; then the buttons A1, A2, B1 and B2, or Skip. The pads are read ten times a second (PADS): the
 * stick that moves furthest from where it rested when the step began is the one (its axis turned round, "-ly",
 * if it went the other way), a button newly down is the one (its number); each step waits for the stick or button
 * to be let go before the next. Back goes a step back; at the end the words are shown, and OK puts them in the
 * Mapping field, which the page's OK or Apply keeps like any other.
 *
 * "CONTROL padmap ..." lines on stdout say what it found (the suite's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/glos.h>
#include <glos/gui.h>

#include "control.h"

#define STEPS 8
#define FAR   80                        /* a stick this far from its rest (of 127): that way */
#define NEAR  30                        /* ... back within this: let go */

static const char *const ask[STEPS] = {
    GUI_N("Joystick A: move the stick to the right."), GUI_N("Joystick A: move the stick down."),
    GUI_N("Joystick B: move its stick to the right."), GUI_N("Joystick B: move its stick down."),
    GUI_N("Press the button for A1."), GUI_N("Press the button for A2."),
    GUI_N("Press the button for B1."), GUI_N("Press the button for B2."),
};
static const char *const hint[STEPS] = {
    "", "", GUI_N("A second stick, a throttle or a rudder; or Skip."), GUI_N("Or Skip."),
    GUI_N("The first fire button."), GUI_N("Or Skip."), GUI_N("Or Skip."), GUI_N("Or Skip."),
};
static const char *const part[STEPS] = { "A's X", "A's Y", "B's X", "B's Y", "A1", "A2", "B1", "B2" };

static struct {
    struct gui_window *win;
    struct gui_widget *field;           /* the page's Mapping field */
    struct gui_widget *say, *hint, *found, *count, *skip, *back, *ok;
    int step;                           /* 0 to STEPS (STEPS: done, the words shown) */
    int waiting;                        /* 1: what was found is still held: let go first */
    int pad;                            /* the pad it was found on */
    char word[STEPS][8];
    struct glos_pad rest[GLOS_PADS];    /* the pads as the step began */
} M;

static const char *axis_name(int a) { static const char *const n[4] = { "lx", "ly", "rx", "ry" }; return n[a & 3]; }

static int axis(const struct glos_pad *p, int a) { return a == 0 ? p->lx : a == 1 ? p->ly : a == 2 ? p->rx : p->ry; }

static void words(char *out, int room)
{
    int i, n = 0;
    out[0] = 0;
    for (i = 0; i < STEPS && n < room; i++)
        n += snprintf(out + n, (size_t)(room - n), "%s%s", i ? " " : "", M.word[i][0] ? M.word[i] : "none");
}

static void show(void)
{
    char t[200], w[64];
    if (M.step < STEPS) {
        snprintf(t, sizeof t, GUI_T("Step %d of %d"), M.step + 1, STEPS);
        gui_set_text(M.count, t);
        gui_set_text(M.say, M.waiting ? GUI_T("Got it. Let it go.") : GUI_T(ask[M.step]));
        gui_set_text(M.hint, M.waiting || !hint[M.step][0] ? "" : GUI_T(hint[M.step]));
    } else {
        gui_set_text(M.count, GUI_T("Done"));
        gui_set_text(M.say, GUI_T("OK puts this in the Mapping field;"));
        gui_set_text(M.hint, GUI_T("the page's OK or Apply keeps it."));
    }
    words(w, sizeof w);
    snprintf(t, sizeof t, GUI_T("Mapping: %s"), w);
    gui_set_text(M.found, t);
    gui_enable(M.skip, M.step < STEPS && M.step != 0 && M.step != 1 && M.step != 4);
    gui_enable(M.back, M.step > 0);
    gui_enable(M.ok, M.step == STEPS);
    if (M.step == STEPS)
        gui_focus(M.ok);                        /* (done: Enter is OK, not the button that had the keyboard) */
}

static void begin(void)                 /* a step begins: the pads as they rest now */
{
    struct glos_pads now;
    memset(&now, 0, sizeof now);
    now.size = sizeof now;
    if (glos_pads(&now, 0) == 0)
        memcpy(M.rest, now.pad, sizeof M.rest);
    M.waiting = 0;
    show();
}

static void found(const char *w)
{
    char t[64];
    snprintf(M.word[M.step], sizeof M.word[0], "%s", w);
    snprintf(t, sizeof t, "%s %s", part[M.step], w);
    printf("CONTROL padmap %s\n", t);
    fflush(stdout);
}

static void poll(void *arg)
{
    struct glos_pads now;
    int n, a, best = -1, best_d = 0, sign = 1, held = 0;
    (void)arg;
    if (!M.win || M.step >= STEPS)
        return;
    memset(&now, 0, sizeof now);
    now.size = sizeof now;
    if (glos_pads(&now, 0) != 0)
        return;
    for (n = 0; n < GLOS_PADS; n++) {
        const struct glos_pad *p = &now.pad[n], *r = &M.rest[n];
        if (!p->present)
            continue;
        if (M.waiting) {                        /* (let go: every stick near its rest, no new button down) */
            for (a = 0; a < 4; a++)
                held |= abs(axis(p, a) - axis(r, a)) > NEAR;
            held |= (p->buttons & ~r->buttons) != 0;
            continue;
        }
        if (M.step < 4) {                       /* a stick: the axis furthest from its rest */
            for (a = 0; a < 4; a++) {
                int d = axis(p, a) - axis(r, a);
                if ((d < 0 ? -d : d) > best_d)
                    best = a, best_d = d < 0 ? -d : d, sign = d < 0 ? -1 : 1, M.pad = n;
            }
        } else if (p->buttons & ~r->buttons) {  /* a button: the lowest newly down */
            unsigned b = p->buttons & ~r->buttons;
            for (a = 0; !(b & 1u << a); a++)
                ;
            best = a, best_d = FAR + 1, M.pad = n;
        }
    }
    if (M.waiting) {
        if (!held) {
            M.step++;
            begin();
        }
        return;
    }
    if (best < 0 || best_d < FAR)
        return;
    if (M.step < 4) {
        char w[8];
        snprintf(w, sizeof w, "%s%s", sign < 0 ? "-" : "", axis_name(best));
        found(w);
    } else {
        char w[8];
        snprintf(w, sizeof w, "%d", best + 1);
        found(w);
    }
    M.waiting = 1;
    show();
}

static void on_button(struct gui_widget *b, int ev)
{
    (void)ev;
    switch (b->id) {
    case 1:                                     /* Skip: none for this part */
        if (M.step < STEPS) {
            found("none");
            M.step++;
            begin();
        }
        break;
    case 2:                                     /* Back */
        if (M.step > 0) {
            M.step--;
            M.word[M.step][0] = 0;
            begin();
        }
        break;
    case 3: {                                   /* OK: the words to the page's field */
        char w[64];
        words(w, sizeof w);
        gui_set_text(M.field, w);
        gui_send(M.field, GUI_ON_CHANGE);       /* (the binder's, Apply's to write, as typed: parity plan B4) */
        printf("CONTROL padmap done %s\n", w);
        fflush(stdout);
        gui_end_modal(M.win, 1);
        break;
    }
    default:
        gui_end_modal(M.win, 0);
    }
}

static void start(struct gui_widget *b, int ev)
{
    struct gui_widget *box, *row;
    (void)ev;
    memset(&M, 0, sizeof M);
    M.field = (struct gui_widget *)b->user;
    M.win = gui_window(GUI_T("Map a Pad"), 380, 0, GUI_W_DIALOG);
    M.win->owner = b->win;
    box = gui_vbox(M.win->root, 6, 8);
    M.count = gui_label(box, "");
    M.say = gui_label(box, "");
    gui_size(M.say, 340, 0);
    M.hint = gui_label(box, "");
    M.found = gui_label(box, "");
    row = gui_hbox(box, 6, 0);
    M.back = gui_button(row, GUI_T("&Back"), on_button, 2);
    M.skip = gui_button(row, GUI_T("&Skip"), on_button, 1);
    gui_space(row, 0, 0);
    M.ok = gui_button(row, GUI_T("OK"), on_button, 3);
    M.ok->flags |= GUI_DEFAULT;
    gui_button(row, GUI_T("Cancel"), on_button, 4)->flags |= GUI_CANCEL;
    begin();
    gui_idle(poll, NULL, 100);
    gui_modal(M.win);                           /* (which closes it) */
    gui_idle(poll, NULL, 0);
    M.win = NULL;
}

void padmap_add(struct gui_widget *row, struct gui_widget *field)
{
    struct gui_widget *b = gui_button(row, GUI_T("&By pressing..."), start, 0);
    b->user = field;
}
