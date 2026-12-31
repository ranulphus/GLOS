/* damage_test.c - what a change damages, drawn alone, is what the window drawn whole shows (make host-test;
 * 2026-12-19). Each present here also draws its window whole and compares (damagecheck.h, core.c's gui_damage_check);
 * each check makes a change, draws what it damaged and finds no place drawn otherwise than whole. The checks find a
 * change made behind the toolkit's back (a label's text replaced without gui_set_text). A code view given a line wider
 * than itself: its bar across with that line's range at once (it was measured as the lines were drawn, after the bar
 * was). A combo box's list closed by Enter with nothing on it chosen: its drop button up again (combo_close damaged
 * nothing). A grid with a frozen column and a bar across, its lower rows alone drawn again: the frozen column's edge
 * down all of them (it stopped at the height of the rows drawn, from the top). A window shown: its focus's look with
 * the keyboard and a terminal's cursor drawn (the window is drawn before it has the keyboard), and gone again as it
 * loses it. An editor's bar across alone drawn again: the range of the widest line shown (the rows in the piece drawn
 * measured it, none). A field's text and a code view's margin drawn inside what is drawn: the rest of the window as it
 * was (drawn past it, they were drawn again over themselves in each piece). A layout damages what moved: a label's new
 * text of the same size, a status line's, its own place alone (with a terminal beside it too); a label grown, the
 * button after it; a button hidden and shown, the one after it; a line added to a scrolling area and taken away, its
 * bar; a page's title, its tabs' strip (of the same size, and grown); a widget given the focus lower in a scrolling
 * area, the area scrolled and its bar. A rich text view's focus: the ring round its link alone as its window loses and
 * gains the keyboard and as the focus leaves it and comes back. (2026-12-20) A widget on a hidden page told new text:
 * nothing drawn. A list filled again the same, nothing; one figure changed, its cell; a row chosen, its row; a grid's
 * cell, that cell; an icon's pixels changed in place, its cells. A code view's text set again the same, nothing; a line
 * changed, its row; a key typed, its row. (2026-12-21) What a present gives GLOS, both ways (the shim's VERSION by
 * GLOS_HOST_DRAW, gui_init asking it again): a GLOS without PRESENT_RECTS (2.42's) a PRESENT a rectangle, four at most
 * (six far apart: four calls; twelve: four at most), two near each other merged (one); one with it (2.43's) one
 * PRESENT_RECTS for them all: six far apart six rectangles, the two near each other two, two touching one, twelve far
 * apart eight, twenty (more than 16 pieces) their bounds; an MDI child's two far apart in its parent's present, two
 * PRESENTs or one PRESENT_RECTS. Each time every damaged rectangle inside what was presented. (2026-12-21) A line's new
 * text, what of it can differ: a label aligned left with the same start, its end (a figure as wide as it was, that
 * figure); one aligned right with the same end, its start; a mnemonic's mark kept, after it; moved, from the start; a
 * status line's, its end; a centred label, all of it; a label fitted to its width, all of it. (2026-12-31) A status
 * bar's section told a text, that section alone: its tail, the same text nothing, an icon or a text cut with "..."
 * the section; a progress bar's fill, the section, the same fill nothing. (2026-12-31, the parity plan's R3) A rich text
 * view's change, what of it looks otherwise: a character typed onto a gui_rdoc's last paragraph, its line; a gui_rtext
 * shown, a character typed into a paragraph, its line; the paragraph grown by a line, it and everything under it; a
 * chat's line added while it is scrolled back, its bar alone. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "damagecheck.h"

void glosshim_unit(int bpp);
unsigned glosshim_presented(struct glos_rect_xywh *out, unsigned room, unsigned *calls, unsigned *lists);

static int fails;

#define CHECK(c, ...) do { if (!(c)) { printf("damage_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static void settled(struct gui_window *win, const char *what)
{
    int n = damage_settled(win);
    CHECK(n == 0, "%s: %d place(s) drawn otherwise than the window drawn whole", what, n);
}

static void key_to(struct gui_widget *w, unsigned key, unsigned mods)
{
    struct gui_ev e;
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_KEY, e.key = key, e.mods = mods;
    gui_event_to(w, &e);
}

static void done(struct gui_window *win)
{
    gui_close(win);
    gui_step(0);
}

static unsigned long area(const struct gui_widget *w) { return (unsigned long)w->r.w * (unsigned long)w->r.h; }

/* The checks themselves: a label's text replaced behind the toolkit's back, then something else damaged and drawn. */
static void checker(void)
{
    struct gui_window *win = gui_window("checker", 200, 80, 0);
    struct gui_widget *a = gui_label(win->root, "A label"), *b = gui_label(win->root, "Another");
    gui_show(win, 1);
    settled(win, "two labels shown");
    free(a->text);
    a->text = strdup("Changed!");
    gui_damage(b);
    printf("damage_test: (a place drawn otherwise, as it should be:)\n");
    fflush(stdout);
    CHECK(damage_settled(win) == 1, "a label's text changed without its damage: not found");
    done(win);
}

/* A code view's bar across: its range from the widest line shown, before the bar is drawn. */
static void code_bar(void)
{
    struct gui_window *win = gui_window("code", 300, 160, 0);
    struct gui_widget *w = gui_code(win->root);
    char *text = malloc(400), *p = text;
    int i;
    gui_grow(w, 1);
    gui_show(win, 1);
    settled(win, "a code view shown");
    p += sprintf(p, "short\n");
    for (i = 0; i < 120; i++)
        *p++ = (char)('a' + i % 26);
    p += sprintf(p, "\nshort again\n");
    gui_code_set(w, text, (size_t)(p - text));
    settled(win, "a code view given a line wider than itself");
    done(win);
}

/* A combo box's drop button, pressed while its list is down, up as the list closes. */
static void combo_button(void)
{
    struct gui_window *win = gui_window("combo", 300, 160, 0);
    struct gui_widget *c = gui_combo(win->root, 20);
    gui_combo_add(c, "One");
    gui_combo_add(c, "Two");
    gui_combo_add(c, "Three");
    gui_show(win, 1);
    gui_focus(c);
    settled(win, "a combo box shown");
    key_to(c, GUI_K_F4, 0);
    settled(win, "its list dropped");
    key_to(c, GUI_K_ENTER, 0);
    settled(win, "its list closed by Enter, nothing on it chosen");
    done(win);
}

/* A grid with its first column frozen and a bar across: the frozen column's edge, its lower rows drawn again alone. */
static int g_count(void *ctx) { (void)ctx; return 40; }
static unsigned long g_id(void *ctx, int row) { (void)ctx; return (unsigned long)row + 1; }
static void g_cell(void *ctx, int row, int col, struct gui_cell *out)
{
    static char t[32];
    (void)ctx;
    snprintf(t, sizeof t, "r%d c%d", row, col);
    out->text = t;
}

static void grid_edge(void)
{
    struct gui_window *win = gui_window("grid", 300, 200, 0);
    struct gui_column cols[6];
    struct gui_grid_model m;
    struct gui_widget *g;
    struct gfx_rect low;
    int i;
    memset(cols, 0, sizeof cols);
    for (i = 0; i < 6; i++)
        cols[i].size = sizeof cols[i], cols[i].head = "Col", cols[i].width = 90;
    memset(&m, 0, sizeof m);
    m.size = sizeof m, m.count = g_count, m.id = g_id, m.cell = g_cell;
    g = gui_grid(win->root, cols, 6, &m);
    gui_grow(g, 1);
    gui_grid_frozen(g, 1);
    gui_show(win, 1);
    settled(win, "a grid with a frozen column shown");
    low.x = g->r.x + 1, low.y = g->r.y + g->r.h * 2 / 3, low.w = g->r.w - 2, low.h = GUI_ROW_H;
    gui_damage_rect(win, &low);                 /* (a row low in it drawn again: a cell changed there) */
    settled(win, "a grid's low row drawn again");
    done(win);
}

/* A window shown, then without the keyboard and with it again: its focus's look, a terminal's cursor. */
static void activation(void)
{
    struct gui_window *win = gui_window("active", 320, 220, 0);
    struct gui_widget *b = gui_button(win->root, "Focus", NULL, 0), *l = gui_label(win->root, "A label");
    struct gui_widget *t = gui_terminal(win->root, 0);
    gui_grow(t, 1);
    gui_term_feed(t, "C:\\>", 4);
    gui_show(win, 1);
    CHECK(win->focus == b, "the first focus: %p, not the button", (void *)win->focus);
    gui_damage(l);                              /* (something drawn: the window compared whole) */
    settled(win, "a window shown: its focus and a terminal's cursor with the keyboard's look");
    win->active = 0;
    gui_active_changed(win);
    settled(win, "the window without the keyboard");
    win->active = 1;
    gui_active_changed(win);
    settled(win, "the window with the keyboard again");
    done(win);
}

/* An editor's bar across alone drawn again: its range from the widest line shown, none of them in the piece drawn. */
static void editor_bar(void)
{
    struct gui_window *win = gui_window("editor", 300, 200, 0);
    struct gui_widget *e = gui_editor(win->root);
    char text[600], *p = text;
    struct gfx_rect low;
    int i;
    gui_grow(e, 1);
    for (i = 0; i < 120; i++)
        *p++ = (char)('a' + i % 26);
    for (i = 0; i < 30; i++)
        p += sprintf(p, "\nline %d", i);
    gui_editor_set(e, text, (size_t)(p - text));
    gui_show(win, 1);
    settled(win, "an editor with a wide first line shown");
    low.x = e->r.x, low.y = e->r.y + e->r.h - GUI_SB, low.w = e->r.w - GUI_SB, low.h = GUI_SB;
    gui_damage_rect(win, &low);                 /* (a piece of damage that holds its bar across alone) */
    settled(win, "the editor's bar across alone drawn again");
    done(win);
}

/* What a widget draws stays inside what is drawn: the back buffer filled with a colour no widget draws, a piece of
   it damaged and drawn (the checks off: they draw the window whole), the pixels outside the piece that changed. */
static unsigned long outside(struct gui_window *win, const struct gfx_rect *piece)
{
    unsigned *px = win->back_mem;
    unsigned long n = 0;
    int x, y, was = gui_damage_checks;
    for (y = 0; y < win->h; y++)
        for (x = 0; x < win->w; x++)
            px[y * win->w + x] = 0x123456;
    gui_damage_checks = 0;
    gui_damage_rect(win, piece);
    gui_step(0);
    gui_damage_checks = was;
    for (y = 0; y < win->h; y++)
        for (x = 0; x < win->w; x++)
            if (px[y * win->w + x] != 0x123456 && (x < piece->x || y < piece->y || x >= piece->x + piece->w
                                                   || y >= piece->y + piece->h))
                n++;
    damage_drawn();
    return n;
}

static void inside_damage(void)
{
    struct gui_window *win = gui_window("inside", 320, 220, 0);
    struct gui_widget *f = gui_field(win->root, 30), *c = gui_code(win->root);
    struct gfx_rect piece;
    char *text = strdup("one\ntwo\nthree\nfour\nfive\nsix\n");
    unsigned long n;
    gui_grow(c, 1);
    gui_set_text(f, "Some text in a field, past its middle");
    gui_code_set(c, text, strlen(text));
    gui_show(win, 1);
    settled(win, "a field and a code view shown");
    piece.x = f->r.x, piece.y = f->r.y, piece.w = f->r.w / 3, piece.h = f->r.h;
    n = outside(win, &piece);
    CHECK(n == 0, "a field's left third drawn again: %lu pixels changed outside it", n);
    piece.x = c->r.x + c->r.w / 2, piece.y = c->r.y + 4, piece.w = c->r.w / 4, piece.h = c->r.h / 2;
    n = outside(win, &piece);
    CHECK(n == 0, "a piece of a code view's text drawn again: %lu pixels changed outside it", n);
    done(win);
}

/* A layout damages what moved, and a change in place its own place alone. */
static void relayout(void)
{
    struct gui_window *win = gui_window("relayout", 420, 320, 0);
    struct gui_widget *lab = gui_label(win->root, "Status: ready"), *row = gui_hbox(win->root, -1, -1);
    struct gui_widget *grow = gui_label(row, "Short"), *b1 = gui_button(row, "One", NULL, 0);
    struct gui_widget *b2 = gui_button(row, "Two", NULL, 0), *tabs = gui_tabs(win->root), *sc, *low, *line;
    struct gui_widget *p2, *st, *t;
    unsigned long n;
    int i;
    gui_label(gui_tab(tabs, "First"), "On the first page");
    p2 = gui_tab(tabs, "Second");
    gui_label(p2, "On the second page");
    sc = gui_scroll(win->root);
    for (i = 0; i < 8; i++)
        gui_label(sc, "A line in a scrolling area");
    low = gui_button(sc, "Low down", NULL, 0);
    t = gui_terminal(win->root, 0);
    gui_size(t, 0, 40);
    st = gui_status(win);
    gui_set_text(st, "Ready");
    gui_show(win, 1);
    settled(win, "a window of widgets shown");
    damage_drawn();

    gui_set_text(lab, "Status: yaedr");         /* (the same letters: the same width) */
    settled(win, "a label's text, its size the same");
    n = damage_drawn();
    CHECK(n && n <= area(lab), "a label's text, its size the same: %lu pixels drawn, the label %lu", n, area(lab));
    gui_set_text(st, "Ydrea");
    settled(win, "the status line's text, its size the same");
    n = damage_drawn();
    CHECK(n && n <= area(st), "the status line's text: %lu pixels drawn, the line %lu", n, area(st));
    gui_set_text(grow, "Much longer than it was");
    settled(win, "a label grown, the buttons after it moved");
    gui_visible(b1, 0);
    settled(win, "a button hidden, the one after it moved");
    gui_visible(b1, 1);
    settled(win, "the button shown again");
    (void)b2;
    line = gui_label(sc, "Another line");
    settled(win, "a line added to a scrolling area: its bar");
    gui_remove(line);
    settled(win, "the line taken away again");
    gui_set_text(p2, "Sceond");                 /* (the same letters: the strip's titles where they were) */
    settled(win, "a page's title, its size the same: its tabs' strip");
    gui_set_text(p2, "The second page");
    settled(win, "a page's title grown");
    gui_focus(low);
    settled(win, "a widget low in a scrolling area given the focus: the area scrolled, its bar");
    damage_drawn();
    gui_set_text(lab, "Status: ready");
    settled(win, "a label's text again, a terminal beside it");
    n = damage_drawn();
    CHECK(n && n <= area(lab), "a label's text with a terminal in the window: %lu pixels drawn, the label %lu", n,
          area(lab));
    done(win);
}

/* A rich text view's look by the focus: the ring round the link Tab reached, and nothing else of it. */
static void rich_focus(void)
{
    struct gui_window *win = gui_window("rich", 360, 240, 0);
    struct gui_widget *v = gui_richview(win->root), *other = gui_button(win->root, "Other", NULL, 0);
    struct gui_rdoc *d = gui_rdoc_new();
    unsigned long n;
    int i;
    gui_grow(v, 1);
    for (i = 0; i < 12; i++) {
        gui_rdoc_block(d, GUI_RB_PARA, 0);
        gui_rdoc_text(d, "A paragraph of the document, with ", -1, 0, NULL);
        gui_rdoc_text(d, "a link", -1, 0, i == 3 ? "there" : NULL);
        gui_rdoc_text(d, " in it.", -1, 0, NULL);
    }
    gui_richview_set(v, d);
    gui_show(win, 1);
    gui_focus(v);
    key_to(v, GUI_K_TAB, 0);                    /* (to the link: its ring) */
    settled(win, "a rich text view's link reached by Tab");
    damage_drawn();
    win->active = 0;
    gui_active_changed(win);
    settled(win, "its window without the keyboard");
    n = damage_drawn();
    CHECK(n && n < area(v) / 20, "its window without the keyboard: %lu pixels drawn, the view %lu", n, area(v));
    win->active = 1;
    gui_active_changed(win);
    settled(win, "its window with the keyboard again");
    n = damage_drawn();
    CHECK(n && n < area(v) / 20, "its window with the keyboard again: %lu pixels drawn, the view %lu", n, area(v));
    gui_focus(other);
    settled(win, "the focus gone to a button");
    n = damage_drawn();
    CHECK(n && n < area(v) / 20 + area(other), "the focus gone to a button: %lu pixels drawn", n);
    gui_focus(v);
    settled(win, "the focus back in the view");
    n = damage_drawn();
    CHECK(n && n < area(v) / 20 + area(other), "the focus back in the view: %lu pixels drawn", n);
    done(win);
}


/* (R3) A rich text view's change: the lines that look otherwise, and what is under a paragraph that grew. */
static void rich_finer(void)
{
    struct gui_window *win = gui_window("rich finer", 360, 240, 0);
    struct gui_widget *v = gui_richview(win->root), *c;
    struct gui_rdoc *d = gui_rdoc_new();
    struct gui_rtext *t = gui_rtext_new();
    unsigned long n, line;
    int i;
    gui_grow(v, 1);
    for (i = 0; i < 6; i++) {
        gui_rdoc_block(d, GUI_RB_PARA, 0);
        gui_rdoc_text(d, "Words of a paragraph, ", -1, 0, NULL);
        gui_rdoc_text(d, "some of them bold", -1, GUI_RS_BOLD, NULL);
        gui_rtext_insert(t, gui_rtext_length(t), i ? "\nWords of a paragraph, a short one" : "The first", -1, NULL);
    }
    gui_richview_set(v, d);
    gui_show(win, 1);
    settled(win, "a rich text view of six paragraphs");
    line = (unsigned long)v->r.w * 24;          /* (a line's band: its height and 7 pixels more, across the view) */
    damage_drawn();
    gui_rdoc_text(d, "!", 1, GUI_RS_BOLD, NULL);
    gui_richview_changed(v);
    settled(win, "a character typed onto its last paragraph");
    n = damage_drawn();
    CHECK(n && n <= line, "a character typed onto a gui_rdoc: %lu pixels drawn, a line %lu", n, line);
    gui_richview_set_rtext(v, t);
    settled(win, "a gui_rtext of six paragraphs shown");
    damage_drawn();
    gui_rtext_insert(t, gui_rtext_para_start(t, 1) + 3, "x", 1, NULL);
    settled(win, "a character typed into its second paragraph");
    n = damage_drawn();
    CHECK(n && n <= line, "a character typed into a gui_rtext: %lu pixels drawn, a line %lu", n, line);
    gui_rtext_insert(t, gui_rtext_para_start(t, 1) + 3, " and words enough to take this paragraph past its line", -1,
                     NULL);
    settled(win, "its second paragraph grown by a line");
    n = damage_drawn();
    CHECK(n > area(v) / 2, "a gui_rtext's paragraph grown by a line: %lu pixels drawn, the view %lu", n, area(v));
    gui_richview_set(v, NULL);
    gui_rtext_free(t);
    done(win);
    win = gui_window("chat finer", 360, 240, 0);
    c = gui_chatview(win->root, 100);
    gui_grow(c, 1);
    for (i = 0; i < 30; i++)
        gui_chat_line(c, "alice", 0xC03020, "A line of the chat, said again");
    gui_show(win, 1);
    settled(win, "a chat of thirty lines");
    gui_richview_set_pos(c, 0);
    settled(win, "scrolled back to its start");
    damage_drawn();
    gui_chat_line(c, "bob", 0x208040, "One more");
    settled(win, "a line added while it is scrolled back");
    n = damage_drawn();
    CHECK(n && n <= (unsigned long)GUI_SB * (unsigned long)c->r.h, "a chat's line added, scrolled back: %lu pixels drawn, "
          "its bar %lu", n, (unsigned long)GUI_SB * (unsigned long)c->r.h);
    done(win);
}

/* (2026-12-20) A widget on a hidden page told new text damages nothing (its place is the shown page's); the page shown,
   it is drawn whole there. */
static void hidden_page(void)
{
    struct gui_window *win = gui_window("hidden", 320, 200, 0);
    struct gui_widget *tabs = gui_tabs(win->root), *p1 = gui_tab(tabs, "Shown"), *p2 = gui_tab(tabs, "Hidden"), *lab;
    unsigned long n;
    gui_grow(tabs, 1);
    gui_label(p1, "On the page shown");
    lab = gui_label(p2, "On the hidden page");
    gui_show(win, 1);
    settled(win, "two pages, the first shown");
    gui_tabs_set(tabs, 1);
    settled(win, "the second page shown");
    gui_tabs_set(tabs, 0);
    settled(win, "the first page shown again");
    damage_drawn();
    gui_set_text(lab, "Told while its page is hidden");
    settled(win, "a label on a hidden page told new text");
    n = damage_drawn();
    CHECK(n == 0, "a label on a hidden page told new text: %lu pixels drawn", n);
    gui_tabs_set(tabs, 1);
    settled(win, "the hidden page shown, the label's new text");
    done(win);
}

/* (2026-12-21) A line's new text damages what of it can differ: w told `now`, the damage's bounds before it is drawn
   (the change's own: the window's damage drawn before) inside x0 .. x1 of w's window, or (WHOLE) all of w, then drawn
   alone and compared with the window drawn whole. */
#define WHOLE -9999, 0
static void line_told(struct gui_window *win, struct gui_widget *w, const char *now, int x0, int x1, const char *what)
{
    struct gfx_rect b;
    gui_set_text(w, now);
    gfx_region_bounds(&win->dirty, &b);
    if (x0 == -9999)
        CHECK(win->dirty.n && b.x == w->r.x && b.y == w->r.y && b.w == w->r.w && b.h == w->r.h,
              "%s: damaged %d,%d %dx%d, the whole label %d,%d %dx%d wanted", what, b.x, b.y, b.w, b.h, w->r.x, w->r.y,
              w->r.w, w->r.h);
    else
        CHECK(win->dirty.n && b.x >= x0 && b.x + b.w <= x1 && b.y >= w->r.y && b.y + b.h <= w->r.y + w->r.h,
              "%s: damaged %d,%d %dx%d, inside %d .. %d of the line %d,%d %dx%d wanted", what, b.x, b.y, b.w, b.h, x0,
              x1, w->r.x, w->r.y, w->r.w, w->r.h);
    settled(win, what);
}

/* A label aligned left told a text with the same start: its end from the first character that differs (to the end of
   the wider text; where what differs is as wide as it was, to the last that differs); one aligned right, its start to
   the last character that differs; a status line's text, its end; "&" a mnemonic's mark in it, as it is drawn. A
   centred label, all of it; a label fitted to its width (gui_label_fit), all of it, fitted or not. */
static void line_damage(void)
{
    struct gui_window *win = gui_window("lines", 400, 220, 0);
    struct gui_widget *left = gui_label(win->root, "Copied 3 files"), *right = gui_label(win->root, "12 files");
    struct gui_widget *amp = gui_label(win->root, "&Name: Alpha"), *mid = gui_label(win->root, "Centred 1");
    struct gui_widget *fit = gui_label(win->root, "Fitted 1"), *st = gui_status(win);
    int edge = 4;                               /* (the font's reach past a glyph's advance, and a pixel more) */
    gui_label_style(right, NULL, GFX_NONE, 1);
    gui_label_style(mid, NULL, GFX_NONE, 0);
    gui_label_fit(fit, 9);
    gui_set_text(st, "Ready 1");
    gui_show(win, 1);
    settled(win, "labels of each kind and a status line shown");
    line_told(win, left, "Copied 12 files", left->r.x + gui_text_w(gui_font, "Copied ") - edge,
              left->r.x + gui_text_w(gui_font, "Copied 12 files") + edge, "a label aligned left, its start the same");
    line_told(win, left, "Copied 13 files", left->r.x + gui_text_w(gui_font, "Copied 1") - edge,
              left->r.x + gui_text_w(gui_font, "Copied 13") + edge, "a label aligned left, a figure as wide as it was");
    line_told(win, left, "Copied 13 files and folders", left->r.x + gui_text_w(gui_font, "Copied 13 files") - edge,
              left->r.x + gui_text_w(gui_font, "Copied 13 files and folders") + edge, "a label aligned left, grown");
    line_told(win, right, "123 files", right->r.x + right->r.w - gui_text_w(gui_font, "123 files") - edge,
              right->r.x + right->r.w - gui_text_w(gui_font, " files") + edge, "a label aligned right, its end the same");
    line_told(win, amp, "&Name: Beta", amp->r.x + gui_text_w(gui_font, "&Name: ") - edge,
              amp->r.x + gui_text_w(gui_font, "&Name: Alpha") + edge, "a label with a mnemonic, its start the same");
    line_told(win, amp, "N&ame: Beta", amp->r.x - edge, amp->r.x + gui_text_w(gui_font, "Name: Beta") + edge,
              "a label's mnemonic moved");
    line_told(win, st, "Ready 2", st->r.x + 6 + gui_text_w(gui_font, "Ready ") - edge,
              st->r.x + 6 + gui_text_w(gui_font, "Ready 2") + edge, "a status line, its start the same");
    line_told(win, mid, "Centred 2", WHOLE, "a centred label");
    line_told(win, fit, "Fitted 2", WHOLE, "a label fitted to its width, its text fitting");
    line_told(win, fit, "Fitted to its width, a text far too long for a label 400 pixels wide, so drawn smaller", WHOLE,
              "a label fitted to its width, its text too wide for it");
    done(win);
}

/* (2026-12-31) A status bar's section told a text (gui_status_set) or a progress bar's value (gui_status_progress):
   the damage's bounds before it is drawn inside x0 .. x1 of the bar (NOTHING: nothing damaged; exact: from x0 to x1,
   the whole section), then drawn alone and compared with the window drawn whole. */
#define NOTHING 0, 0, 0
static void sec_check(struct gui_window *win, struct gui_widget *st, int x0, int x1, int exact, const char *what)
{
    struct gfx_rect b;
    gfx_region_bounds(&win->dirty, &b);
    if (x0 == x1)
        CHECK(!win->dirty.n, "%s: damaged %d,%d %dx%d, nothing wanted", what, b.x, b.y, b.w, b.h);
    else
        CHECK(win->dirty.n && b.x >= x0 && b.x + b.w <= x1 && b.y >= st->r.y && b.y + b.h <= st->r.y + st->r.h
              && (!exact || (b.x == x0 && b.x + b.w == x1)), "%s: damaged %d,%d %dx%d, %s %d .. %d of the bar %d,%d "
              "%dx%d wanted", what, b.x, b.y, b.w, b.h, exact ? "all of" : "inside", x0, x1, st->r.x, st->r.y,
              st->r.w, st->r.h);
    settled(win, what);
}

static void sec_told(struct gui_window *win, struct gui_widget *st, int i, const char *now, const unsigned char *icon,
                     int x0, int x1, int exact, const char *what)
{
    gui_status_set(st, i, now, icon);
    sec_check(win, st, x0, x1, exact, what);
}

/* A section's text with the same start: its end alone, inside the section (a figure as wide as it was, that figure;
   grown, to the end of the wider); the same text again, nothing; an icon given, the section from its line to the next
   one's; the same icon with a new text, inside the section; a text cut there with "...", the section; a progress bar
   in place of its text, the section, its fill changed, the section, the same fill, nothing, and its text again, the
   section. The bar's own text, with sections, its end. A section is as wide as it was made (gui_status_section), never
   as its text: no change moves another section, so none damages past its own. */
static void status_sections(void)
{
    struct gui_window *win = gui_window("sections", 420, 160, GUI_W_FIXED);    /* (no size grip: the bar's end) */
    struct gui_widget *above = gui_label(win->root, "A label above the bar"), *st = gui_status(win);
    static unsigned char icon[GUI_ICON_W * GUI_ICON_W];
    int size, zoom, end, zx, sx, edge = 4;      /* (the font's reach past a glyph's advance, and a pixel more) */
    gui_grow(above, 1);                         /* (the bar at the window's foot) */
    icon[3 * GUI_ICON_W + 3] = 9;
    gui_set_text(st, "Ready");
    size = gui_status_section(st, 90);          /* (Paint's: the picture's size, then its zoom at the bar's end) */
    zoom = gui_status_section(st, 60);
    gui_status_set(st, size, "640 x 480", NULL);
    gui_status_set(st, zoom, "50%", NULL);
    gui_show(win, 1);
    settled(win, "a status bar with two sections shown");
    end = st->r.x + st->r.w, zx = end - 60, sx = zx - 90;
    sec_told(win, st, size, "640 x 400", NULL, sx + 6 + gui_text_w(gui_font, "640 x 4") - edge,
             sx + 6 + gui_text_w(gui_font, "640 x 40") + edge, 0, "a section's tail, a figure as wide as it was");
    sec_told(win, st, size, "640 x 400", NULL, NOTHING, "a section told the text it has");
    sec_told(win, st, zoom, "100%", NULL, zx + 6 - edge, zx + 6 + gui_text_w(gui_font, "100%") + edge, 0,
             "the last section's figure grown");
    sec_told(win, st, zoom, "100%", icon, zx, end, 1, "the last section given an icon");
    sec_told(win, st, zoom, "200%", icon, zx, end, 0, "the same icon, a new text");
    sec_told(win, st, size, "640 x 400 pixels, 256 colours", NULL, sx, zx, 1, "a section's text cut with ...");
    sec_told(win, st, size, "640 x 480", NULL, sx, zx, 1, "a section's text no longer cut");
    gui_status_progress(st, size, 10, 100);
    sec_check(win, st, sx, zx, 1, "a progress bar in a section's place");
    gui_status_progress(st, size, 50, 100);
    sec_check(win, st, sx, zx, 1, "its fill changed");
    gui_status_progress(st, size, 50, 100);
    sec_check(win, st, NOTHING, "the same fill");
    gui_status_progress(st, size, 0, 0);
    sec_check(win, st, sx, zx, 1, "the section's text again");
    gui_set_text(st, "Ready 2");
    sec_check(win, st, st->r.x + 6 + gui_text_w(gui_font, "Ready") - edge,
              st->r.x + 6 + gui_text_w(gui_font, "Ready 2") + edge, 0, "the bar's own text, with sections");
    done(win);
}

/* (2026-12-20) Finer damage in lists: a list filled again (gui_list_clear, gui_list_add) with the same rows draws
   nothing, with one figure changed that cell alone (the Task Manager's lists, each second); a row chosen, its row, and
   another, the two; a grid's cell changed, that cell; an icon's pixels changed in place, the cells that show it. */
static char fig[10][3][16], gfig[10][3][16];   /* (the list's rows, the grid's model) */
static unsigned char meter_icon[GUI_ICON_W * GUI_ICON_W];

static int f_count(void *ctx) { (void)ctx; return 10; }
static unsigned long f_id(void *ctx, int row) { (void)ctx; return (unsigned long)row + 1; }
static void f_cell(void *ctx, int row, int col, struct gui_cell *out)
{
    (void)ctx;
    out->text = gfig[row][col];
    if (col == 0)
        out->icon = meter_icon;
}

static void refill(struct gui_widget *l)
{
    int r;
    gui_list_clear(l);
    for (r = 0; r < 10; r++) {
        const char *cells[3];
        cells[0] = fig[r][0], cells[1] = fig[r][1], cells[2] = fig[r][2];
        gui_list_add(l, cells, NULL, NULL);
    }
}

static void list_finer(void)
{
    static const char *const heads[3] = { "Name", "Use", "Memory" };
    static const int widths[3] = { 100, 50, 80 };
    struct gui_window *win = gui_window("lists", 560, 300, 0);
    struct gui_widget *row = gui_hbox(win->root, -1, -1), *l, *g;
    struct gui_column cols[3];
    struct gui_grid_model m;
    unsigned long n, cell = (unsigned long)widths[1] * GUI_ROW_H;
    int r, k;
    for (r = 0; r < 10; r++) {
        snprintf(fig[r][0], 16, "Program %d", r);
        snprintf(fig[r][1], 16, "%d%%", r);
        snprintf(fig[r][2], 16, "%d KB", 100 + r);
    }
    memcpy(gfig, fig, sizeof gfig);
    l = gui_list(row, 3, heads, widths);
    memset(cols, 0, sizeof cols);
    for (k = 0; k < 3; k++)
        cols[k].size = sizeof cols[k], cols[k].head = heads[k], cols[k].width = widths[k];
    memset(&m, 0, sizeof m);
    m.size = sizeof m, m.count = f_count, m.id = f_id, m.cell = f_cell;
    g = gui_grid(row, cols, 3, &m);
    gui_grow(g, 1);
    gui_grow(row, 1);
    refill(l);
    gui_vlist_changed(g);                       /* (its model told, as an app tells it: its first comparison as it is
                                                   first drawn, which makes its table) */
    gui_show(win, 1);
    settled(win, "a list and a grid shown");
    damage_drawn();
    refill(l);
    settled(win, "a list filled again with the same rows");
    n = damage_drawn();
    CHECK(n == 0, "a list filled again with the same rows: %lu pixels drawn", n);
    snprintf(fig[4][1], 16, "%d%%", 77);
    refill(l);
    settled(win, "a list filled again, one figure changed");
    n = damage_drawn();
    CHECK(n && n <= cell, "a list filled again, one figure changed: %lu pixels drawn, its cell %lu", n, cell);
    gui_list_set(l, 2);
    settled(win, "a row chosen");
    n = damage_drawn();
    CHECK(n && n <= (unsigned long)l->r.w * GUI_ROW_H, "a row chosen: %lu pixels drawn, a row %lu", n,
          (unsigned long)l->r.w * GUI_ROW_H);
    gui_list_set(l, 5);
    settled(win, "another row chosen");
    n = damage_drawn();
    CHECK(n && n <= 2ul * (unsigned long)l->r.w * GUI_ROW_H, "another row chosen: %lu pixels drawn, two rows %lu", n,
          2ul * (unsigned long)l->r.w * GUI_ROW_H);
    snprintf(gfig[6][1], 16, "%d%%", 55);
    gui_vlist_changed(g);
    settled(win, "a grid's cell changed");
    n = damage_drawn();
    CHECK(n && n <= cell, "a grid's cell changed: %lu pixels drawn, its cell %lu", n, cell);
    meter_icon[5 * GUI_ICON_W + 5] = 9;
    gui_vlist_changed(g);
    settled(win, "an icon's pixels changed in place");
    n = damage_drawn();
    CHECK(n && n <= 10ul * (unsigned long)widths[0] * GUI_ROW_H, "an icon's pixels changed in place: %lu pixels drawn, "
          "its column %lu", n, 10ul * (unsigned long)widths[0] * GUI_ROW_H);
    done(win);
}

/* (2026-12-20) Finer damage in a code view: its text set again the same draws nothing, with a line changed that line's
   row (the Task Manager's log, set again as it grows); a key typed in it, its row. */
static void code_finer(void)
{
    struct gui_window *win = gui_window("codefine", 360, 240, 0);
    struct gui_widget *b = gui_button(win->root, "Other", NULL, 0), *c = gui_code(win->root);
    struct gui_ev e;
    unsigned long n, row;
    char *text = strdup("one\ntwo\nthree\nfour\nfive\n");
    gui_grow(c, 1);
    gui_code_set(c, text, strlen(text));
    gui_show(win, 1);
    gui_focus(b);
    settled(win, "a code view shown");
    damage_drawn();
    row = (unsigned long)c->r.w * 20;           /* (a row's band at most: the view across, a line's height) */
    text = strdup("one\ntwo\nthree\nfour\nfive\n");
    gui_code_set(c, text, strlen(text));
    settled(win, "a code view's text set again, the same");
    n = damage_drawn();
    CHECK(n == 0, "a code view's text set again, the same: %lu pixels drawn", n);
    text = strdup("one\ntwo\nTHREE\nfour\nfive\n");
    gui_code_set(c, text, strlen(text));
    settled(win, "a code view's text set again, a line changed");
    n = damage_drawn();
    CHECK(n && n <= row, "a code view's line changed: %lu pixels drawn, a row %lu", n, row);
    gui_focus(c);
    settled(win, "the code view given the focus");
    damage_drawn();
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_KEY, e.ch = 'x';
    gui_event_to(c, &e);
    settled(win, "a key typed in the code view");
    n = damage_drawn();
    CHECK(n && n <= row, "a key typed in the code view: %lu pixels drawn, a row %lu", n, row);
    done(win);
}

/* ---- (2026-12-21) what a present gives GLOS (core.c's present_rects and redraw), with and without PRESENT_RECTS */
struct presented {
    unsigned calls, lists, n;                   /* (calls: PRESENT's and PRESENT_RECTS's; lists: the latter's) */
    struct glos_rect_xywh r[64];
};

static int presented_has(const struct presented *p, int x, int y)
{
    unsigned i;
    for (i = 0; i < p->n && i < 64; i++)
        if (x >= p->r[i].x && y >= p->r[i].y && x < p->r[i].x + p->r[i].w && y < p->r[i].y + p->r[i].h)
            return 1;
    return 0;
}

/* rs's n rectangles damaged in win, and drawn (by top's present: win's, or its MDI parent's): what was presented, in
   p, each of them checked inside it (dx, dy: where win's client area is in top's) */
static void present_these(struct gui_window *win, struct gui_window *top, int dx, int dy, const struct gfx_rect *rs,
                          unsigned n, struct presented *p, const char *what)
{
    unsigned i;
    int x, y, in;
    glosshim_presented(p->r, 64, NULL, NULL);   /* (what came before, forgotten) */
    for (i = 0; i < n; i++)
        gui_damage_rect(win, &rs[i]);
    settled(top, what);
    p->n = glosshim_presented(p->r, 64, &p->calls, &p->lists);
    for (i = 0; i < n; i++) {
        for (y = rs[i].y, in = 1; in && y < rs[i].y + rs[i].h; y++)
            for (x = rs[i].x; in && x < rs[i].x + rs[i].w; x++)
                in = presented_has(p, x + dx, y + dy);
        CHECK(in, "%s: %d,%d %dx%d damaged, not all of it presented", what, rs[i].x, rs[i].y, rs[i].w, rs[i].h);
    }
}

static unsigned grid(struct gfx_rect *rs, int cols, int rows, int sx, int sy)  /* 20 by 20 squares, sx and sy apart */
{
    int c, r;
    unsigned n = 0;
    for (r = 0; r < rows; r++)
        for (c = 0; c < cols; c++)
            rs[n].x = c * sx, rs[n].y = r * sy, rs[n].w = rs[n].h = 20, n++;
    return n;
}

static void present_way(const char *draw)       /* the shim's VERSION's DRAW bits, and the toolkit told */
{
    char *argv[] = { "C:\\GLOS\\DAMAGE.EXE", NULL };
    setenv("GLOS_HOST_DRAW", draw, 1);
    CHECK(gui_init(1, argv) == 0, "gui_init with GLOS_HOST_DRAW=%s", draw);
}

static void presents(void)
{
    /* six far apart: corners, the middle, and between (no two merged by the 4,096 pixels a PRESENT costs) */
    static const struct gfx_rect six[6] = { { 0, 0, 20, 20 }, { 380, 0, 20, 20 }, { 0, 280, 20, 20 },
                                            { 380, 280, 20, 20 }, { 190, 140, 20, 20 }, { 95, 70, 20, 20 } };
    static const struct gfx_rect near[2] = { { 10, 10, 20, 20 }, { 90, 10, 20, 20 } };
    static const struct gfx_rect touch[2] = { { 200, 200, 20, 20 }, { 220, 200, 20, 20 } };
    struct gfx_rect rs[GFX_REGION_MAX];
    struct presented p;
    struct gui_window *win, *par, *kid;
    struct gui_widget *area;
    unsigned n, pass;
    int kx = 0, ky = 0;
    for (pass = 0; pass < 2; pass++) {
        const char *how = pass ? "with PRESENT_RECTS" : "without PRESENT_RECTS";
        present_way(pass ? "0x7FFF" : "0x3FFF");
        win = gui_window("presents", 400, 300, 0);
        gui_show(win, 1);
        settled(win, "a window shown");
        present_these(win, win, 0, 0, six, 6, &p, "six far apart");
        if (!pass)
            CHECK(p.calls == 4 && !p.lists && p.n == 4, "%s, six far apart: %u calls (%u lists), %u rectangles; "
                  "4, 0, 4 wanted", how, p.calls, p.lists, p.n);
        else
            CHECK(p.calls == 1 && p.lists == 1 && p.n == 6, "%s, six far apart: %u calls (%u lists), %u rectangles; "
                  "1, 1, 6 wanted", how, p.calls, p.lists, p.n);
        present_these(win, win, 0, 0, near, 2, &p, "two near each other");
        CHECK(p.calls == 1 && p.lists == pass && p.n == (pass ? 2u : 1u), "%s, two near each other: %u calls "
              "(%u lists), %u rectangles; 1, %u, %u wanted", how, p.calls, p.lists, p.n, pass, pass ? 2 : 1);
        present_these(win, win, 0, 0, touch, 2, &p, "two touching");
        CHECK(p.calls == 1 && p.lists == pass && p.n == 1, "%s, two touching: %u calls (%u lists), %u rectangles; "
              "1, %u, 1 wanted", how, p.calls, p.lists, p.n, pass);
        n = grid(rs, 4, 3, 120, 130);
        present_these(win, win, 0, 0, rs, n, &p, "twelve far apart");
        if (!pass)                              /* (4,096 pixels a call: some near enough to merge) */
            CHECK(p.calls >= 1 && p.calls <= 4 && !p.lists && p.n == p.calls, "%s, twelve far apart: %u calls "
                  "(%u lists), %u rectangles; 4 at most, a PRESENT each, wanted", how, p.calls, p.lists, p.n);
        else
            CHECK(p.calls == 1 && p.lists == 1 && p.n == 8, "%s, twelve far apart: %u calls (%u lists), %u rectangles; "
                  "1, 1, 8 wanted", how, p.calls, p.lists, p.n);
        n = grid(rs, 5, 4, 90, 90);
        present_these(win, win, 0, 0, rs, n, &p, "twenty, more than 16 pieces");
        CHECK(p.calls == 1 && p.lists == pass && p.n == 1 && p.r[0].x == 0 && p.r[0].y == 0 && p.r[0].w == 380
              && p.r[0].h == 290, "%s, twenty: %u calls (%u lists), %u rectangles (%d,%d %dx%d); their bounds wanted",
              how, p.calls, p.lists, p.n, p.r[0].x, p.r[0].y, p.r[0].w, p.r[0].h);
        done(win);

        /* an MDI child's damage: the parent presents it */
        par = gui_window("mdi presents", 460, 300, 0);
        area = gui_mdi(par->root);
        gui_grow(area, 1);
        kid = gui_mdi_child(area, "Child", 200, 150);
        gui_show(par, 1);
        gui_show(kid, 1);
        settled(par, "an MDI child shown");
        {
            int px = 0, py = 0;
            CHECK(gui_origin(kid, &kx, &ky) == 0 && gui_origin(par, &px, &py) == 0, "%s: the child's place not known",
                  how);
            kx -= px, ky -= py;                 /* (its client area's in the parent's) */
        }
        {
            static const struct gfx_rect two[2] = { { 0, 0, 20, 20 }, { 170, 120, 20, 20 } };
            present_these(kid, par, kx, ky, two, 2, &p, "an MDI child's two far apart");
        }
        CHECK(p.calls == (pass ? 1u : 2u) && p.lists == pass && p.n == 2, "%s, an MDI child's two far apart: %u calls "
              "(%u lists), %u rectangles; %u, %u, 2 wanted", how, p.calls, p.lists, p.n, pass ? 1 : 2, pass);
        done(par);
    }
}

int main(void)
{
    char *argv[] = { "C:\\GLOS\\DAMAGE.EXE", NULL };
    glosshim_unit(32);
    if (gui_init(1, argv) != 0)
        return printf("damage_test: no gui_init\n"), 1;
    damage_checks_on();
    checker();
    code_bar();
    combo_button();
    grid_edge();
    activation();
    editor_bar();
    inside_damage();
    relayout();
    rich_focus();
    rich_finer();
    hidden_page();
    line_damage();
    status_sections();
    list_finer();
    code_finer();
    presents();
    printf("damage_test: %s\n", fails ? "FAILED" : "each change's damage drawn alone is the window drawn whole");
    return fails != 0;
}
