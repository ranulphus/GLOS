/* richlay_test.c - the rich-text view's incremental layout (make host-test; the parity plan's step R3, sdk/gui/rlay.c,
 * rich.c, rtview.c). A view in a shown window is given random changes, a gui_rdoc's (blocks of every kind added, text
 * added to the last, the first blocks dropped as a chat's limit drops them, the last dropped, a block that opens and
 * closes opened or closed, a link's words replaced) or a gui_rtext's (text typed and put in with paragraphs, ranges
 * deleted, formats and paragraph formats, pictures, undo and redo, a load), scrolled now and then, its width changed
 * now and then. After each:
 *   - what the change damaged, drawn alone, is the window drawn whole (damagecheck.h: the finer damage misses nothing);
 *   - the layout as the change left it (the blocks it marked laid out again, the rest kept, the tops summed again) is,
 *     block by block, the layout made whole from the document: each block's top and advance, each line's place,
 *     height, extent, mark, frame, baseline, first byte and look, each piece's kind, place, width, run, bytes.
 * Then a typed character is shown to damage less than a fifth of the view, in both kinds.
 *
 *     richlay_test [CHANGES [SEEDS]]    (250 changes, 4 seeds of each kind; GLOS_HOST_DRIVES: C:\GLOS with FONTS.DAT,
 *                                       SMOOTH.DAT, and PDFFONTS.DAT for the scaled fonts; RICHLAY_TRACE=1 says each
 *                                       change, RICHLAY_ALARM=S stops it after S seconds, for a debugger) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glos/gui.h>

#include "../../sdk/gui/richint.h"
#include "../../sdk/gui/rtint.h"
#include "damagecheck.h"

void glosshim_unit(int bpp);

static int fails, checks;

#define CHECK(c, ...) do { checks++; if (!(c)) { printf("richlay_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static unsigned rnd_state = 1;
static unsigned rnd(void)
{
    rnd_state = rnd_state * 1103515245u + 12345u;
    return rnd_state >> 16;
}
static int rn(int n) { return (int)(rnd() % (unsigned)n); }

/* ---- the layout as it is, kept; and compared with it laid out whole */
struct sblock {
    int y, h, nl, np;
    struct rl_line *l;
    struct rl_piece *p;
};
struct snap {
    int n, total;
    struct sblock *b;
};

static void placed(struct gui_widget *w) { gui_richview_set_pos(w, gui_richview_pos(w)); }       /* (place()) */

static struct snap take(struct gui_widget *w)
{
    struct rview *v = RV(w);
    struct snap s;
    int i;
    s.n = v->L.n, s.total = v->total;
    s.b = calloc((size_t)(s.n ? s.n : 1), sizeof *s.b);
    for (i = 0; i < s.n; i++) {
        struct rl_block *b = &v->L.b[i];
        s.b[i].y = rl_top(&v->L, i), s.b[i].h = b->h, s.b[i].nl = b->nl, s.b[i].np = b->np;
        s.b[i].l = malloc((size_t)(b->nl + 1) * sizeof *b->l), s.b[i].p = malloc((size_t)(b->np + 1) * sizeof *b->p);
        memcpy(s.b[i].l, b->l, (size_t)b->nl * sizeof *b->l), memcpy(s.b[i].p, b->p, (size_t)b->np * sizeof *b->p);
    }
    return s;
}

static void snap_free(struct snap *s)
{
    int i;
    for (i = 0; i < s->n; i++)
        free(s->b[i].l), free(s->b[i].p);
    free(s->b);
}

static int lines_same(const struct rl_line *a, const struct rl_line *b)
{
    return a->y == b->y && a->h == b->h && a->first == b->first && a->n == b->n && a->x0 == b->x0 && a->x1 == b->x1
           && a->mark == b->mark && a->mark_x == b->mark_x && a->cell_box == b->cell_box && a->base == b->base
           && a->at == b->at && a->look == b->look;
}

static int pieces_same(const struct rl_piece *a, const struct rl_piece *b)
{
    return a->kind == b->kind && a->x == b->x && a->w == b->w && a->at == b->at && a->len == b->len
           && (a->kind != P_TEXT || (a->run == b->run && a->off == b->off && a->fmt == b->fmt));
}

/* The layout as the changes left it, then laid out whole: the same, block by block. */
static int as_whole(struct gui_widget *w, const char *what, int op)
{
    struct rview *v = RV(w);
    struct snap s;
    int i, k, bad = 0;
    placed(w);
    s = take(w);
    v->L.width = 0;                             /* (all of it laid out again, as a change of width does) */
    placed(w);
    CHECK(s.n == v->L.n, "%s (op %d): %d blocks laid out as it changed, %d whole", what, op, s.n, v->L.n);
    CHECK(s.total == v->total, "%s (op %d): the height %d as it changed, %d whole", what, op, s.total, v->total);
    for (i = 0; i < s.n && i < v->L.n && !bad; i++) {
        struct rl_block *b = &v->L.b[i];
        if (s.b[i].y != rl_top(&v->L, i) || s.b[i].h != b->h || s.b[i].nl != b->nl || s.b[i].np != b->np) {
            CHECK(0, "%s (op %d): block %d: top %d advance %d, %d lines, %d pieces as it changed; %d %d %d %d whole", what,
                  op, i, s.b[i].y, s.b[i].h, s.b[i].nl, s.b[i].np, rl_top(&v->L, i), b->h, b->nl, b->np);
            bad = 1;
            break;
        }
        for (k = 0; k < b->nl && !bad; k++)
            if (!lines_same(&s.b[i].l[k], &b->l[k])) {
                CHECK(0, "%s (op %d): block %d line %d: y %d h %d at %d look %08x as it changed; %d %d %d %08x whole", what,
                      op, i, k, s.b[i].l[k].y, s.b[i].l[k].h, s.b[i].l[k].at, s.b[i].l[k].look, b->l[k].y, b->l[k].h,
                      b->l[k].at, b->l[k].look);
                bad = 1;
            }
        for (k = 0; k < b->np && !bad; k++)
            if (!pieces_same(&s.b[i].p[k], &b->p[k])) {
                CHECK(0, "%s (op %d): block %d piece %d: x %d w %d at %d len %d as it changed; %d %d %d %d whole", what, op,
                      i, k, s.b[i].p[k].x, s.b[i].p[k].w, s.b[i].p[k].at, s.b[i].p[k].len, b->p[k].x, b->p[k].w,
                      b->p[k].at, b->p[k].len);
                bad = 1;
            }
    }
    checks++;
    snap_free(&s);
    return !bad;
}

static int trace;                       /* (RICHLAY_TRACE in the environment: each change said before it is drawn) */

static int settled(struct gui_window *win, const char *what, int op)
{
    int n;
    if (trace)
        fprintf(stderr, "richlay_test: op %d: %s\n", op, what);
    n = damage_settled(win);
    CHECK(n == 0, "%s (op %d): %d place(s) drawn otherwise than the window drawn whole", what, op, n);
    return n == 0;
}

/* ---- a gui_rdoc's changes */
static const char *const words[] = { "the", "window", "a", "of", "printer", "is", "folder", "GLOS", "document",
                                     "configuration", "\xC3\xA9t\xC3\xA9", "x", "picture", "and", "resolution" };
static unsigned px[16 * 12];

static void some_text(struct gui_rdoc *d, int kind, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        unsigned st = rn(5) == 0 ? (unsigned)(1 << rn(4)) : 0;
        const char *link = rn(8) == 0 ? (rn(2) ? "here" : "there") : NULL;
        char t[64];
        snprintf(t, sizeof t, "%s%s", i ? (kind == GUI_RB_CODE && rn(4) == 0 ? "\n" : " ") : "", words[rn(15)]);
        gui_rdoc_text(d, t, -1, st, link);
    }
}

static void rdoc_op(struct gui_widget *w, struct gui_rdoc *d, char *what, int room)
{
    int c = rn(100);
    if (c < 40 || d->n < 3) {                   /* a block added */
        static const int kinds[] = { GUI_RB_PARA, GUI_RB_PARA, GUI_RB_PARA, GUI_RB_HEAD1, GUI_RB_HEAD2, GUI_RB_HEAD3,
                                     GUI_RB_BULLET, GUI_RB_NUMBER, GUI_RB_QUOTE, GUI_RB_CODE, GUI_RB_RULE, GUI_RB_ROW,
                                     GUI_RB_ROW, GUI_RB_IMAGE, GUI_RB_DETAILS };
        int kind = kinds[rn((int)(sizeof kinds / sizeof kinds[0]))], k;
        if (kind == GUI_RB_IMAGE) {
            gui_rdoc_image(d, rn(2) ? px : NULL, 16, 12, "a picture's words");
        } else if (kind == GUI_RB_DETAILS) {
            gui_rdoc_details(d, rn(2));
            some_text(d, kind, 1 + rn(4));
        } else {
            gui_rdoc_block(d, kind, rn(3));
            if (kind == GUI_RB_ROW)
                for (k = rn(4); k >= 0; k--) {
                    some_text(d, kind, 1 + rn(3));
                    if (k)
                        gui_rdoc_cell(d);
                }
            else if (kind != GUI_RB_RULE)
                some_text(d, kind, rn(5) == 0 ? 0 : 1 + rn(30));
        }
        if (rn(6) == 0)
            gui_rdoc_end_details(d);
        snprintf(what, (size_t)room, "a block of kind %d added", kind);
    } else if (c < 70) {                        /* typed onto the last */
        int k = 1 + rn(3);
        while (k--)
            gui_rdoc_text(d, rn(5) == 0 ? " " : words[rn(15)], -1, rn(6) == 0 ? GUI_RS_BOLD : 0, NULL);
        snprintf(what, (size_t)room, "text added to the last block");
    } else if (c < 78) {                        /* the first dropped (a chat's limit) */
        int k = 1 + rn(3);
        gui_rdoc_drop_first(d, k);
        snprintf(what, (size_t)room, "the first %d dropped", k);
    } else if (c < 83) {
        gui_rdoc_drop_last(d);
        snprintf(what, (size_t)room, "the last dropped");
    } else if (c < 93) {                        /* opened or closed, as the view does it */
        int i, k = rn(d->n);
        for (i = 0; i < d->n && d->b[(k + i) % d->n].kind != GUI_RB_DETAILS; i++)
            ;
        if (i < d->n) {
            k = (k + i) % d->n;
            d->b[k].open = !d->b[k].open;
            rdoc_mark_held(d, k);
        }
        snprintf(what, (size_t)room, "block %d opened or closed", k);
    } else {
        gui_richview_set_words_of(w, rn(2) ? "here" : "there", words[rn(15)]);
        snprintf(what, (size_t)room, "a link's words replaced");
        return;                                 /* (it lays out and damages itself) */
    }
    gui_richview_changed(w);
}

static void view_op(struct gui_window *win, struct gui_widget *w, char *what, int room)  /* scrolled, resized, tight */
{
    int c = rn(100);
    if (c < 50) {
        gui_richview_set_pos(w, rn(RV(w)->total + 1));
        snprintf(what, (size_t)room, "scrolled");
    } else if (c < 80) {
        gui_resize(win, 260 + rn(300), 120 + rn(200));
        snprintf(what, (size_t)room, "resized");
    } else {
        gui_richview_tight(w, rn(2));
        snprintf(what, (size_t)room, "tight or not");
    }
}

static void rdoc_fuzz(unsigned seed, int ops)
{
    struct gui_window *win = gui_window("richlay", 420, 260, 0);
    struct gui_widget *w = gui_richview(win->root);
    struct gui_rdoc *d = gui_rdoc_new();
    char what[80];
    int i, f0 = fails;
    rnd_state = seed;
    gui_grow(w, 1);
    gui_richview_set(w, d);
    gui_show(win, 1);
    settled(win, "a gui_rdoc shown", 0);
    for (i = 0; i < ops && fails < f0 + 4; i++) {
        if (rn(10) == 0)
            view_op(win, w, what, sizeof what);
        else
            rdoc_op(w, d, what, sizeof what);
        if (rn(12) == 0)
            gui_richview_follow(w, rn(2));
        if (settled(win, what, i))
            as_whole(w, what, i);
    }
    printf("richlay_test: gui_rdoc seed %u: %d changes, %d blocks at the end\n", seed, i, d->n);
    gui_close(win);
    gui_step(0);
}

/* ---- a gui_rtext's changes */
static long rpos(struct gui_rtext *d)          /* an offset on a character's boundary */
{
    long n = gui_rtext_length(d), at = n ? rn((int)n + 1) : 0;
    char c;
    while (at > 0 && at < n && gui_rtext_read(d, at, &c, 1) == 1 && (c & 0xC0) == 0x80)
        at--;
    return at;
}

static void rtext_op(struct gui_rtext *d, char *what, int room)
{
    int c = rn(100);
    if (c < 40) {                               /* typed (a character, a word, a paragraph's end) */
        long at = rpos(d);
        const char *s = rn(8) == 0 ? "\n" : rn(3) == 0 ? " " : rn(10) == 0 ? "\t" : words[rn(15)];
        gui_rtext_insert(d, at, s, -1, NULL);
        snprintf(what, (size_t)room, "\"%s\" typed at %ld", s[0] == '\n' ? "\\n" : s, at);
    } else if (c < 50) {                        /* a few paragraphs put in */
        long at = rpos(d);
        gui_rtext_insert(d, at, "Two lines\nof text put in, and\na third", -1, NULL);
        snprintf(what, (size_t)room, "paragraphs put in at %ld", at);
    } else if (c < 62) {
        long a = rpos(d), b = rpos(d), t;
        if (a > b)
            t = a, a = b, b = t;
        if (b - a > 40)
            b = a + 40;
        while (b > a && b < gui_rtext_length(d) && (gui_rtext_read(d, b, what, 1), (what[0] & 0xC0) == 0x80))
            b--;
        gui_rtext_delete(d, a, b);
        snprintf(what, (size_t)room, "deleted %ld to %ld", a, b);
    } else if (c < 74) {                        /* a format */
        long a = rpos(d), b = rpos(d), t;
        struct gui_rformat f;
        memset(&f, 0, sizeof f);
        f.size = sizeof f;
        if (a > b)
            t = a, a = b, b = t;
        switch (rn(6)) {
        case 0: f.set = GUI_RF_BOLD, f.flags = rn(2) ? GUI_RF_BOLD : 0; break;
        case 1: f.set = GUI_RF_SIZE, f.px = 9 + rn(20); break;
        case 2: f.set = GUI_RF_FAMILY, f.family = rn(3) == 0 ? GUI_FAMILY_SERIF : rn(2) ? GUI_FAMILY_MONO : GUI_FAMILY_SANS; break;
        case 3: f.set = GUI_RF_BACK, f.back = rn(2) ? 0xFFFF00 : GFX_NONE; break;
        case 4: f.set = GUI_RF_RAISED | GUI_RF_UNDERLINE, f.flags = rn(2) ? GUI_RF_RAISED : GUI_RF_UNDERLINE; break;
        default: f.set = GUI_RF_ITALIC | GUI_RF_RGB, f.flags = GUI_RF_ITALIC, f.rgb = 0x2040C0; break;
        }
        gui_rtext_format(d, a, b, &f);
        snprintf(what, (size_t)room, "format %x %ld to %ld", f.set, a, b);
    } else if (c < 86) {                        /* a paragraph format */
        long a = rpos(d), b = rpos(d), t;
        struct gui_rpara p;
        memset(&p, 0, sizeof p);
        p.size = sizeof p;
        if (a > b)
            t = a, a = b, b = t;
        switch (rn(7)) {
        case 0: p.set = GUI_RP_ALIGN, p.align = rn(4); break;
        case 1: p.set = GUI_RP_LIST | GUI_RP_DEPTH, p.list = rn(7), p.depth = rn(3); break;
        case 2: p.set = GUI_RP_LEFT | GUI_RP_FIRST, p.left = rn(60), p.first = rn(40) - 20; break;
        case 3: p.set = GUI_RP_BEFORE | GUI_RP_AFTER, p.before = rn(12), p.after = rn(12); break;
        case 4: p.set = GUI_RP_KIND, p.kind = rn(2) ? GUI_RB_QUOTE : rn(2) ? GUI_RB_CODE : GUI_RB_PARA; break;
        case 5: p.set = GUI_RP_LINE, p.line = 50 + rn(200); break;
        default: p.set = GUI_RP_TABS, p.ntabs = 2, p.tabs[0] = 30 + rn(30), p.tabs[1] = 100 + rn(80); break;
        }
        gui_rtext_para(d, a, b, &p);
        snprintf(what, (size_t)room, "paragraph format %x %ld to %ld", p.set, a, b);
    } else if (c < 90) {                        /* a picture */
        struct gui_rpic pc;
        long at = rpos(d);
        memset(&pc, 0, sizeof pc);
        pc.size = sizeof pc, pc.type = "png", pc.data = "PNG", pc.len = 3, pc.w = 16, pc.h = 12;
        pc.show_w = rn(2) ? 0 : 10 + rn(40), pc.show_h = rn(2) ? 0 : 8 + rn(30), pc.px = rn(2) ? px : NULL;
        gui_rtext_picture(d, at, &pc);
        snprintf(what, (size_t)room, "a picture at %ld", at);
    } else if (c < 97) {
        int k = 1 + rn(4), redo = rn(3) == 0;
        while (k--)
            redo ? gui_redo(gui_rtext_undo(d)) : gui_undo(gui_rtext_undo(d));
        snprintf(what, (size_t)room, "%s", redo ? "redone" : "undone");
    } else {                                    /* saved and loaded again: every paragraph told */
        long n;
        char *g = gui_rtext_save(d, GUI_RT_GRT, &n);
        if (g)
            gui_rtext_load(d, g, n, GUI_RT_GRT, NULL, 0);
        free(g);
        snprintf(what, (size_t)room, "loaded again");
    }
}

static void rtext_fuzz(unsigned seed, int ops)
{
    struct gui_window *win = gui_window("richlay", 420, 260, 0);
    struct gui_widget *w = gui_richview(win->root);
    struct gui_rtext *d = gui_rtext_new();
    char what[80];
    int i, f0 = fails;
    rnd_state = seed;
    gui_grow(w, 1);
    gui_rtext_insert(d, 0, "A document of a few words to begin with.", -1, NULL);
    gui_richview_set_rtext(w, d);
    gui_show(win, 1);
    settled(win, "a gui_rtext shown", 0);
    for (i = 0; i < ops && fails < f0 + 4; i++) {
        if (rn(10) == 0)
            view_op(win, w, what, sizeof what);
        else
            rtext_op(d, what, sizeof what);
        if (settled(win, what, i))
            as_whole(w, what, i);
    }
    printf("richlay_test: gui_rtext seed %u: %d changes, %ld paragraphs, %ld bytes at the end\n", seed, i,
           gui_rtext_paras(d), gui_rtext_length(d));
    gui_rtext_free(d);                          /* (the view told: it shows nothing now) */
    CHECK(RV(w)->src == NULL && RV(w)->L.n == 0, "the document freed: the view shows it still");
    settled(win, "its document freed", ops);
    gui_close(win);
    gui_step(0);
}

/* ---- a typed character damages its line, not the view */
static void key_damage(void)
{
    struct gui_window *win = gui_window("richlay", 420, 300, 0);
    struct gui_widget *w = gui_richview(win->root);
    struct gui_rdoc *d = gui_rdoc_new();
    struct gui_rtext *t = gui_rtext_new();
    unsigned long n, all;
    int i;
    gui_grow(w, 1);
    for (i = 0; i < 8; i++) {
        gui_rdoc_block(d, GUI_RB_PARA, 0);
        gui_rdoc_text(d, "Some words in a paragraph of the document, and more of them", -1, 0, NULL);
        gui_rtext_insert(t, gui_rtext_length(t), i ? "\nSome words in a paragraph of the document" : "The first", -1, NULL);
    }
    gui_richview_set(w, d);
    gui_show(win, 1);
    settled(win, "a gui_rdoc of eight paragraphs", 0);
    all = (unsigned long)w->r.w * (unsigned long)w->r.h;
    damage_drawn();
    gui_rdoc_text(d, "s", 1, 0, NULL);
    gui_richview_changed(w);
    settled(win, "a character typed onto its last paragraph", 0);
    n = damage_drawn();
    CHECK(n && n < all / 5, "a character typed onto a gui_rdoc: %lu pixels drawn, the view %lu", n, all);
    gui_richview_set_rtext(w, t);
    settled(win, "a gui_rtext of eight paragraphs", 0);
    damage_drawn();
    gui_rtext_insert(t, gui_rtext_para_start(t, 3) + 5, "x", 1, NULL);
    settled(win, "a character typed into its fourth paragraph", 0);
    n = damage_drawn();
    CHECK(n && n < all / 5, "a character typed into a gui_rtext: %lu pixels drawn, the view %lu", n, all);
    gui_rtext_insert(t, gui_rtext_para_start(t, 3) + 5, "\n", 1, NULL);
    settled(win, "a paragraph's end typed: everything under it moved", 0);
    n = damage_drawn();
    CHECK(n > all / 3, "a paragraph's end typed into a gui_rtext: %lu pixels drawn, the view %lu", n, all);
    gui_richview_set(w, NULL);
    gui_rtext_free(t);
    gui_close(win);
    gui_step(0);
}

int main(int argc, char **argv)
{
    char *args[] = { "C:\\GLOS\\RICHLAY.EXE", NULL };
    unsigned s;
    int ops = argc > 1 ? atoi(argv[1]) : 250, seeds = argc > 2 ? atoi(argv[2]) : 4;
    trace = getenv("RICHLAY_TRACE") != NULL;
    if (getenv("RICHLAY_ALARM"))                /* (a debugger's: stopped after so many seconds) */
        alarm((unsigned)atoi(getenv("RICHLAY_ALARM")));
    glosshim_unit(32);
    if (gui_init(1, args) != 0)
        return printf("richlay_test: no gui_init\n"), 1;
    damage_checks_on();
    for (s = 0; s < 16 * 12; s++)
        px[s] = s * 0x10305u;
    for (s = 1; s <= (unsigned)seeds; s++)
        rdoc_fuzz(s * 2654435761u, ops);
    for (s = 1; s <= (unsigned)seeds; s++)
        rtext_fuzz(s * 2246822519u, ops);
    key_damage();
    printf("richlay_test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
