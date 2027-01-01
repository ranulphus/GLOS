/* nav_test.c - a television's keys (sdk/gui/nav.c; docs/v1/apps/dashboard-plan.md 8.1, 8.2; make host-test;
 * 2027-01-01, the dashboard's D1). The focus by direction: a window that didn't ask keeps its arrows and Tab's order
 * (the arrows move nothing, Ctrl+Page Down never reaches on_key); one that did: a grid's neighbour each way, an edge
 * with nothing beyond it left to on_key, a wide button under a row reached from any of it and back to the nearest, a
 * tab's Down to what overlaps it below rather than what is nearer aside, but to a nearer row aside than a far one
 * below it (the beam's far-edge rule), hidden, disabled and Tab-less widgets passed over, a list keeping its own arrows,
 * a window's first widget when nothing has the focus, Ctrl+Page Up and Down to on_key with no tabs widget and to the
 * tabs with one. Pads as keys: nothing before gui_pads; then A presses the focused button, B is Esc, X F2, Y F3, LB
 * Ctrl+Page Up, RB Ctrl+Page Down, View GUI_K_PAD_VIEW, each a press and a release; the stick moves the focus, held:
 * again after 400 ms and then every 80; a pad taken out lets go of what it held; a button held as gui_pads is called
 * presses nothing; the app still told each GLOS_EV_PAD; gui_pads off, no keys. "nav_test: 0 failures" when all held. */
#include <stdio.h>
#include <string.h>

#include <glos/gui.h>

#include "../../sdk/gui/guiint.h"           /* (gui_win_key: a key as GLOS gives one to a window) */

void glosshim_unit(int bpp);
int glosshim_pad(unsigned index, int present, int lx, int ly, unsigned buttons, unsigned ms);

static int fails;

#define CHECK(c, ...) do { if (!(c)) { printf("nav_test: line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); \
                           fails++; } } while (0)

/* what on_key, on_key_up, the buttons and gui_on_event saw */
static unsigned last_key, last_mods, keys_seen, ups_seen, last_up, pad_events;
static int pressed = -1;

static int on_key(struct gui_window *w, struct gui_ev *e)
{
    (void)w;
    last_key = e->key, last_mods = e->mods, keys_seen++;
    return 1;
}

static void on_key_up(struct gui_window *w, struct gui_ev *e)
{
    (void)w;
    last_up = e->key, ups_seen++;
}

static void on_button(struct gui_widget *w, int what)
{
    if (what == GUI_ON_CLICK)
        pressed = w->id;
}

static void on_event(const struct glos_ev *ev)
{
    if (ev->kind == GLOS_EV_PAD)
        pad_events++;
}

static unsigned key(struct gui_window *w, unsigned k, unsigned mods)   /* a key as GLOS gives one: 1 if taken */
{
    struct gui_ev e;
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_KEY, e.key = k, e.mods = mods;
    return (unsigned)gui_win_key(w, &e);
}

static struct gui_widget *button(struct gui_widget *parent, const char *t, int id, int w, int h)
{
    struct gui_widget *b = gui_button(parent, t, on_button, id);
    gui_size(b, w, h);
    return b;
}

/* A 3 by 3 grid of buttons g[row][col], 60 by 30 with gaps of 10. */
static struct gui_window *grid(struct gui_widget *g[3][3], const char *title)
{
    struct gui_window *win = gui_window(title, 300, 200, 0);
    int r, c;
    char t[8];
    for (r = 0; r < 3; r++) {
        struct gui_widget *row = gui_hbox(win->root, 10, 0);
        for (c = 0; c < 3; c++) {
            snprintf(t, sizeof t, "%d%d", r, c);
            g[r][c] = button(row, t, 10 * r + c + 1, 60, 30);
        }
    }
    win->on_key = on_key;
    gui_show(win, 1);
    gui_step(0);
    return win;
}

static void not_asked(void)
{
    struct gui_widget *g[3][3];
    struct gui_window *win = grid(g, "plain");
    gui_focus(g[0][0]);
    keys_seen = 0;
    key(win, GUI_K_RIGHT, 0);
    key(win, GUI_K_DOWN, 0);
    CHECK(win->focus == g[0][0], "a window that didn't ask: the arrows moved the focus");
    CHECK(keys_seen == 2 && last_key == GUI_K_DOWN, "... and went to on_key (%u)", keys_seen);
    key(win, GUI_K_TAB, 0);
    CHECK(win->focus == g[0][1], "Tab's order as ever");
    keys_seen = 0;
    key(win, GUI_K_PGDN, GLOS_MOD_CTRL);
    CHECK(keys_seen == 0, "Ctrl+Page Down reached on_key in a window that didn't ask");
    gui_close(win);
}

static void by_direction(void)
{
    struct gui_widget *g[3][3];
    struct gui_window *win = grid(g, "spatial");
    gui_window_spatial(win, 1);
    gui_focus(g[0][0]);
    key(win, GUI_K_RIGHT, 0);
    CHECK(win->focus == g[0][1], "Right: the neighbour");
    key(win, GUI_K_DOWN, 0);
    CHECK(win->focus == g[1][1], "Down: the one under it");
    key(win, GUI_K_DOWN, 0);
    key(win, GUI_K_LEFT, 0);
    CHECK(win->focus == g[2][0], "Down, Left: the corner");
    key(win, GUI_K_UP, 0);
    CHECK(win->focus == g[1][0], "Up");
    keys_seen = 0;
    CHECK(key(win, GUI_K_LEFT, 0) && win->focus == g[1][0] && keys_seen == 1 && last_key == GUI_K_LEFT,
          "an edge: the focus stays, the key on_key's (%u)", keys_seen);
    key(win, GUI_K_TAB, 0);
    CHECK(win->focus == g[1][1], "Tab's order still");
    gui_visible(g[1][2], 0);                    /* (hidden, disabled, out of Tab's order: passed over) */
    key(win, GUI_K_RIGHT, 0);
    CHECK(win->focus == g[0][2] || win->focus == g[2][2], "a hidden widget passed over (%s)",
          win->focus ? win->focus->text : "none");
    gui_visible(g[1][2], 1);
    gui_focus(g[0][0]);
    gui_enable(g[0][1], 0);
    g[0][2]->flags |= GUI_NOTAB;
    key(win, GUI_K_RIGHT, 0);
    CHECK(win->focus == g[1][1], "Right past a disabled one and a Tab-less one: the nearest beside (%s)",
          win->focus ? win->focus->text : "none");
    gui_enable(g[0][1], 1);
    g[0][2]->flags &= ~(unsigned)GUI_NOTAB;
    win->focus = NULL;
    key(win, GUI_K_DOWN, 0);
    CHECK(win->focus == g[0][0], "nothing focused: the first in Tab's order");
    keys_seen = 0;
    key(win, GUI_K_PGDN, GLOS_MOD_CTRL);
    CHECK(keys_seen == 1 && last_key == GUI_K_PGDN && last_mods == GLOS_MOD_CTRL, "Ctrl+Page Down: on_key's");
    key(win, GUI_K_TAB, GLOS_MOD_CTRL | GLOS_MOD_SHIFT);
    CHECK(keys_seen == 2 && last_key == GUI_K_TAB, "Ctrl+Shift+Tab: on_key's");
    gui_close(win);
}

/* A strip of tabs over a page, as the dashboard's: the tabs at the top right; under them, at the left and near, a row
   of two; far below, one right under the middle tab. A wide button at the bottom. */
static void beams(void)
{
    struct gui_window *win = gui_window("beams", 400, 300, 0);
    struct gui_widget *top = gui_hbox(win->root, 10, 0), *mid, *low, *t1, *t2, *t3, *a, *b, *far, *wide;
    gui_space(top, 150, 0);
    t1 = button(top, "T1", 1, 60, 24), t2 = button(top, "T2", 2, 60, 24), t3 = button(top, "T3", 3, 60, 24);
    mid = gui_hbox(win->root, 10, 0);
    a = button(mid, "A", 4, 60, 30), b = button(mid, "B", 5, 60, 30);
    gui_space(win->root, 0, 120);
    low = gui_hbox(win->root, 0, 0);
    gui_space(low, 220, 0);
    far = button(low, "Far", 6, 60, 30);
    wide = button(win->root, "Wide", 7, 380, 30);
    win->on_key = on_key;
    gui_window_spatial(win, 1);
    gui_show(win, 1);
    gui_step(0);
    gui_focus(t2);
    key(win, GUI_K_DOWN, 0);
    CHECK(win->focus == b, "Down from a tab: the nearer row aside (B), not the far one under it (%s; T2 %d..%d, B "
          "%d..%d, Far %d..%d)", win->focus ? win->focus->text : "none", t2->r.x, t2->r.x + t2->r.w, b->r.x,
          b->r.x + b->r.w, far->r.x, far->r.x + far->r.w);
    gui_focus(t2);
    gui_visible(mid, 0);
    key(win, GUI_K_DOWN, 0);
    CHECK(win->focus == far, "... with that row hidden: the one under it (%s)", win->focus ? win->focus->text : "none");
    key(win, GUI_K_DOWN, 0);
    CHECK(win->focus == wide, "Down: the wide one");
    key(win, GUI_K_UP, 0);
    CHECK(win->focus == far, "Up from the wide one: the one overlapping it above (%s)",
          win->focus ? win->focus->text : "none");
    gui_visible(mid, 1);
    gui_focus(a);
    key(win, GUI_K_UP, 0);
    CHECK(win->focus == t1, "Up from the row: the nearest tab (%s)", win->focus ? win->focus->text : "none");
    key(win, GUI_K_RIGHT, 0);
    key(win, GUI_K_RIGHT, 0);
    CHECK(win->focus == t3, "along the tabs");
    gui_close(win);
    (void)t3;
}

/* Where the beam decides against the distances alone (the rectangles set by hand after the layout): Right from A to
   R, level with it far off, not N, near but below (left and right, the beam always wins); Down from T to B under it,
   not M, nearer and to its side, whose far edge is further than B's near edge (up and down, the far-edge rule). */
static void place(struct gui_widget *w, int x, int y, int cw, int ch)
{
    w->r.x = x, w->r.y = y, w->r.w = cw, w->r.h = ch;
}

static void beam_rule(void)
{
    struct gui_window *win = gui_window("beam rule", 400, 300, 0);
    struct gui_widget *a = button(win->root, "A", 1, 10, 10), *r = button(win->root, "R", 2, 10, 10);
    struct gui_widget *n = button(win->root, "N", 3, 10, 10), *t = button(win->root, "T", 4, 10, 10);
    struct gui_widget *b = button(win->root, "B", 5, 10, 10), *m = button(win->root, "M", 6, 10, 10);
    gui_window_spatial(win, 1);
    gui_show(win, 1);
    gui_step(0);
    place(a, 0, 0, 60, 30), place(r, 300, 0, 60, 30), place(n, 70, 40, 60, 30);
    place(t, 100, 150, 60, 24), place(b, 100, 210, 60, 30), place(m, 161, 176, 10, 110);
    gui_focus(a);
    key(win, GUI_K_RIGHT, 0);
    CHECK(win->focus == r, "Right: the one level with it, far off, not the near one below (%s)",
          win->focus ? win->focus->text : "none");
    gui_focus(t);
    key(win, GUI_K_DOWN, 0);
    CHECK(win->focus == b, "Down: the one under it, not the nearer one aside reaching further down (%s)",
          win->focus ? win->focus->text : "none");
    place(m, 161, 176, 10, 20);
    gui_focus(t);
    key(win, GUI_K_DOWN, 0);
    CHECK(win->focus == m, "... the one aside short, its far edge nearer than B: it (%s)",
          win->focus ? win->focus->text : "none");
    gui_close(win);
}

static void a_list_keeps_its_own(void)
{
    static const char *const rows[] = { "one", "two", "three" };
    struct gui_window *win = gui_window("list", 300, 200, 0);
    struct gui_widget *l = gui_list(win->root, 1, NULL, NULL), *under;
    int i;
    gui_size(l, 200, 80);
    for (i = 0; i < 3; i++)
        gui_list_add(l, &rows[i], NULL, NULL);
    gui_list_set(l, 0);
    under = button(win->root, "Under", 1, 60, 30);
    gui_window_spatial(win, 1);
    gui_show(win, 1);
    gui_step(0);
    gui_focus(l);
    key(win, GUI_K_DOWN, 0);
    CHECK(win->focus == l && gui_list_get(l) == 1, "a list's Down: its own (%d)", gui_list_get(l));
    gui_focus(under);
    key(win, GUI_K_UP, 0);
    CHECK(win->focus == l, "Up from under it: the list");
    gui_close(win);
}

static void turns(int n)                        /* the loop turned n times, events given */
{
    while (n--)
        gui_step(0);
}

static void pads(void)
{
    struct gui_widget *g[3][3];
    struct gui_window *win = grid(g, "pads");
    gui_window_spatial(win, 1);
    win->on_key_up = on_key_up;
    gui_on_event(on_event);
    gui_focus(g[0][0]);
    glosshim_pad(0, 1, 0, 0, 1, 10);            /* (before gui_pads: no events asked, nothing) */
    turns(2);
    CHECK(pressed == -1 && pad_events == 0, "a pad before gui_pads: %d %u", pressed, pad_events);
    gui_pads(win, 1);                           /* (A held as it is asked: presses nothing when let go) */
    glosshim_pad(0, 1, 0, 0, 0, 10);
    turns(2);
    CHECK(pressed == -1 && pad_events == 1, "A held before gui_pads, let go: nothing pressed (%d), the app told (%u)",
          pressed, pad_events);
    glosshim_pad(0, 1, 0, 0, 1, 10);
    turns(2);
    CHECK(pressed == 1, "A presses the focused button (%d)", pressed);
    pressed = -1;
    ups_seen = 0;
    glosshim_pad(0, 1, 0, 0, 0, 10);
    turns(2);
    CHECK(ups_seen == 1 && last_up == GUI_K_ENTER, "A let go: Enter's release (%u, %X)", ups_seen, last_up);
    {
        static const struct { unsigned button, key, mods; const char *what; } B[] = {
            { 2, GUI_K_ESC, 0, "B: Esc" }, { 4, 0x3C, 0, "X: F2" }, { 8, 0x3D, 0, "Y: F3" },
            { 16, GUI_K_PGUP, GLOS_MOD_CTRL, "LB: Ctrl+Page Up" }, { 32, GUI_K_PGDN, GLOS_MOD_CTRL, "RB: Ctrl+Page Down" },
            { 64, GUI_K_PAD_VIEW, 0, "View: GUI_K_PAD_VIEW" }, { 1024, GUI_K_PAD_GUIDE, 0, "Guide (11): GUI_K_PAD_GUIDE" } };
        unsigned i;
        for (i = 0; i < sizeof B / sizeof *B; i++) {
            keys_seen = 0;
            glosshim_pad(0, 1, 0, 0, B[i].button, 10);
            turns(2);
            CHECK(keys_seen == 1 && last_key == B[i].key && last_mods == B[i].mods, "%s (%u keys, %X %X)", B[i].what,
                  keys_seen, last_key, last_mods);
            glosshim_pad(0, 1, 0, 0, 0, 10);
            turns(2);
        }
    }
    CHECK(pressed == -1, "no button pressed by the others (%d)", pressed);
    gui_focus(g[0][0]);
    glosshim_pad(0, 1, 127, 0, 0, 10);          /* (the D-pad right, held) */
    turns(2);
    CHECK(win->focus == g[0][1], "the stick right: the focus right");
    gui_step(300);
    CHECK(win->focus == g[0][1], "held 300 ms: no repeat yet");
    gui_step(300);
    turns(1);
    CHECK(win->focus == g[0][2], "held 400 ms: again (%s)", win->focus ? win->focus->text : "none");
    keys_seen = 0;
    gui_step(100);
    turns(1);
    CHECK(keys_seen == 1 && last_key == GUI_K_RIGHT, "then every 80 ms, at the edge on_key's (%u)", keys_seen);
    glosshim_pad(0, 1, 0, 100, 0, 10);          /* (right let go, down) */
    turns(2);
    CHECK(win->focus == g[1][2], "the stick down: the focus down (%s)", win->focus ? win->focus->text : "none");
    ups_seen = 0;
    glosshim_pad(0, 1, 30, 50, 0, 10);          /* (past 48 still: held) */
    turns(2);
    CHECK(ups_seen == 0, "held past 48: not let go");
    glosshim_pad(0, 0, 0, 0, 0, 10);            /* (taken out: all let go) */
    turns(2);
    CHECK(ups_seen == 1 && last_up == GUI_K_DOWN, "taken out: Down let go (%u, %X)", ups_seen, last_up);
    keys_seen = 0;
    gui_step(500);
    turns(1);
    CHECK(keys_seen == 0 && win->focus == g[1][2], "no repeat after it (%u)", keys_seen);
    gui_pads(win, 0);
    glosshim_pad(0, 1, 0, 0, 2, 10);
    turns(2);
    CHECK(keys_seen == 0, "gui_pads off: no key (%u)", keys_seen);
    glosshim_pad(0, 1, 0, 0, 0, 10);
    turns(2);
    gui_on_event(NULL);
    gui_close(win);
}

int main(void)
{
    glosshim_unit(16);
    if (gui_init(0, NULL) != 0) {
        printf("nav_test: no GLOS\n");
        return 1;
    }
    not_asked();
    by_direction();
    beams();
    beam_rule();
    a_list_keeps_its_own();
    pads();
    printf("nav_test: %d failures\n", fails);
    return fails != 0;
}
