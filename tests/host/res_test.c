/* res_test.c - styles in resource files and the property grid (make host-test; docs/v1/toolkit-parity-plan.md 6, step
 * S6). Each style property's text on a widget: what it takes, the text it reads back (the writer's), what it refuses
 * and why, a refused value changing nothing, a default making no style. Sharing: a resource's section shared by two
 * widgets, one widget's property set making its own copy, Style naming, sharing again, letting go; a section no widget
 * uses kept by the window and written. Before anything puts the styles to use (gui_res_styles), a styled resource is
 * read with its style lines left: no refusal, no style, none written back. Writing: a resource with sections, widgets'
 * own lines, the window's own style and pictures by name read and written back byte for byte; a window made in code
 * written with its shared and named styles as sections (unnamed ones Style1 ..., two of one name made two names), a
 * picture with no name a comment, and that text read and written again the same; the old resource (GUITEST's, before
 * styles) unchanged. Refusals, each by its line and why. The property grid: a widget's groups (Style, then Colours
 * closed), a choice stepped, a text typed and refused (the value given back in its field, marked, the property as it
 * was), put right, made the widget's own form; Esc; left while refused; a refused yes-or-no marking the grid. Last, the
 * reader fuzzed: texts mutated at random, none crashing it, each refused one with a line in it, each read one written,
 * read and written again the same. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/gui.h>

#include "../../sdk/gui/guiint.h"

void glosshim_unit(int bpp);                     /* (glosshim.c's: a screen for a unit test's windows) */

static int fails;

#define CHECK(c, ...) do { if (!(c)) { printf("res_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static unsigned sky[6 * 4], dot[3 * 3], dot2[3 * 3], big[5 * 5], loose[2 * 2];

/* name set to `set` on w, then read: want */
static void takes(struct gui_widget *w, const char *name, const char *set, const char *want)
{
    char v[256];
    if (gui_wprop_set(w, name, set) != 0) {
        CHECK(0, "%s = \"%s\" refused: %s", name, set, gui_wprop_error());
        return;
    }
    gui_wprop_get(w, name, v, sizeof v);
    CHECK(!strcmp(v, want), "%s = \"%s\" reads \"%s\", want \"%s\"", name, set, v, want);
}

/* name set to `set` on w refused, why starting so, w's value as it was */
static void refuses(struct gui_widget *w, const char *name, const char *set, const char *why)
{
    char before[256], after[256];
    gui_wprop_get(w, name, before, sizeof before);
    if (gui_wprop_set(w, name, set) == 0) {
        CHECK(0, "%s = \"%s\" taken, want refused", name, set);
        return;
    }
    CHECK(!strncmp(gui_wprop_error(), why, strlen(why)), "%s = \"%s\": why \"%s\", want \"%s...\"", name, set,
          gui_wprop_error(), why);
    gui_wprop_get(w, name, after, sizeof after);
    CHECK(!strcmp(before, after), "%s = \"%s\" refused changed it: \"%s\" to \"%s\"", name, set, before, after);
}

static struct gui_style *style_of(struct gui_widget *w) { return w && w->ext ? w->ext->style : NULL; }

/* text read and written back: the same bytes? (0 yes; else the line it differs at, the text written printed) */
static int round_trip(const char *text, const char *what)
{
    static char back[16384];
    char err[200];
    struct gui_window *w = gui_load_text(text, err, sizeof err);
    int i, line = 1;
    if (!w) {
        CHECK(0, "%s: not read: %s", what, err);
        return -1;
    }
    gui_save(w, back, sizeof back);
    gui_close(w);
    for (i = 0; back[i] && back[i] == text[i]; i++)
        line += back[i] == '\n';
    if (!back[i] && !text[i])
        return 0;
    CHECK(0, "%s: written back differs at line %d:\n%s", what, line, back);
    return line;
}

static void refused_by(const char *text, const char *want)
{
    char err[200];
    struct gui_window *w = gui_load_text(text, err, sizeof err);
    if (w) {
        CHECK(0, "read, want refused: %s", want);
        gui_close(w);
        return;
    }
    CHECK(!strcmp(err, want), "refused \"%s\", want \"%s\"", err, want);
}

/* ---- the texts */

/* GUITEST's settings dialog (C9), before styles: read and written as before */
static const char old_text[] =
    "object Settings: Dialog\n"
    "  Title = \"GUITEST Loaded\"\n"
    "  object Body: VBox\n"
    "    object Fields: Form\n"
    "      object NameRow: Row\n"
    "        Label = \"&Name:\"\n"
    "        object NameField: Field\n"
    "          Chars = 16\n"
    "          Text = \"Ada\"\n"
    "        end\n"
    "      end\n"
    "      object KindRow: Row\n"
    "        Label = \"&Kind:\"\n"
    "        object Kind: Choice\n"
    "          Items = \"Small|Medium|Large\"\n"
    "          Value = 1\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "    object Options: Group\n"
    "      Title = \"Options\"\n"
    "      object Bold: Check\n"
    "        Text = \"&Bold\"\n"
    "        Checked = true\n"
    "      end\n"
    "    end\n"
    "    object Ok: Button\n"
    "      Text = \"OK\"\n"
    "      Default = true\n"
    "      Command = 1\n"
    "    end\n"
    "  end\n"
    "end\n";

/* Every style property, the window's own style, sections used and not, pictures by name. */
static const char styled[] =
    "object Styled: Window\n"
    "  Title = \"Styled\"\n"
    "  Width = 400\n"
    "  Height = 300\n"
    "  style Accent\n"
    "    Font = \"Bold\"\n"
    "    Colour.Face = \"Mark\"\n"
    "    Colour.FaceText = \"MarkText\"\n"
    "  end\n"
    "  style Spare\n"
    "    Border = Line\n"
    "    Colour.Line = \"Error\"\n"
    "  end\n"
    "  Font = \"Theme -1\"\n"
    "  object Body: VBox\n"
    "    Padding = \"4\"\n"
    "    Picture = \"sky\"\n"
    "    PictureLayout = Zoom\n"
    "    object Heading: Label\n"
    "      Text = \"Styles\"\n"
    "      Font = \"Scaled Serif Italic 16px\"\n"
    "      Colour.FaceText = \"#336699\"\n"
    "    end\n"
    "    object Name: Field\n"
    "      Chars = 16\n"
    "      Text = \"Ada\"\n"
    "      Border = Line\n"
    "      Padding = \"2 1 2 1\"\n"
    "      Colour.Field = \"#FFFFCC\"\n"
    "      Colour.FieldText = \"Link\"\n"
    "    end\n"
    "    object Panel: HBox\n"
    "      Border = Raised\n"
    "      Margin = \"0 4 0 4\"\n"
    "      Transparent = true\n"
    "      Bevel = Deep\n"
    "      object One: Button\n"
    "        Text = \"&One\"\n"
    "        Style = \"Accent\"\n"
    "      end\n"
    "      object Two: Button\n"
    "        Text = \"&Two\"\n"
    "        Style = \"Accent\"\n"
    "      end\n"
    "      object Three: Button\n"
    "        Text = \"T&hree\"\n"
    "        ButtonLook = Picture\n"
    "        Shape = Round\n"
    "        ButtonPlace = Alone\n"
    "        ButtonPictures = \"dot - dot2\"\n"
    "      end\n"
    "    end\n"
    "    object Glass: Check\n"
    "      Text = \"&Glass\"\n"
    "      Font = \"Scaled Mono Bold 13px\"\n"
    "      Colour.Good = \"#00FF00\"\n"
    "    end\n"
    "  end\n"
    "end\n";

/* ---- the property grid's app */
static struct gui_widget *target;
static int refuse_all, told;

static void grid_on(struct gui_widget *g, int what)
{
    if (what != GUI_ON_CHANGE)
        return;
    told++;
    if (refuse_all)
        gui_prop_refuse(g, "Not now");
    else
        gui_props_apply(g, target);
}

static void press_key(struct gui_window *win, unsigned key, unsigned ch, unsigned mods)  /* (to the keyboard's) */
{
    struct gui_ev e;
    struct gui_widget *f = win->focus;
    memset(&e, 0, sizeof e);
    e.type = GUI_EV_KEY, e.key = key, e.ch = ch, e.mods = mods;
    if (f && f->keys && f->keys(f, &e))
        return;
    if (f)
        gui_event_to(f, &e);
}

static void typing(struct gui_window *win, const char *t)
{
    for (; *t; t++)
        press_key(win, 0x10, (unsigned char)*t, 0);
}

static void row(struct gui_window *win, int n)  /* the grid's row n (from the first shown) */
{
    press_key(win, GUI_K_HOME, 0, 0);
    while (n-- > 0)
        press_key(win, GUI_K_DOWN, 0, 0);
}

static int grid_id(struct gui_widget *w, const char *name)     /* a property's id in the grid gui_props_fill made */
{
    const struct gui_wclass *c = gui_wclass_of(w);
    int i;
    for (i = 0; i < gui_wprop_count(c); i++)
        if (!strcmp(gui_wprop_at(c, i)->name, name))
            return i;
    return -1;
}

static const char *grid_text(struct gui_widget *grid, struct gui_widget *w, const char *name)
{
    const struct gui_prop *q = gui_prop_get(grid, grid_id(w, name));
    return q && q->text ? q->text : "";
}

/* ---- fuzzing */
static unsigned seed = 20261217;

static unsigned rnd(unsigned n)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) % n;
}

static void mutate(char *t, size_t room)
{
    static const char *const bits[] = {
        "object ", "style ", "end\n", " = ", "\"", "\n", "Colour.Face", "Style", "Font", "\"#12345\"", "\"Mark\"",
        "Padding = \"1 2\"", "Bold +9", "999px", "Scaled", "ButtonPictures = \"dot big\"", "object X: VBox\n",
        "style S\n", "\\", "#", "//", ": ", "Button", "Picture = \"nope\"", "= Sunken", "\"dot - -\"", "\t", "-1"
    };
    static const char *const values[] = {
        "Mark", "#123456", "Bold +1", "Scaled Serif 20px", "8 3 8 3", "12", "sky", "dot - dot2", "", "Accent",
        "Spare", "a b", "true", "Sunken", "Theme -1", "ChosenText", "x\\\"y"
    };
    size_t n = strlen(t), at = n ? rnd((unsigned)n) : 0, k;
    switch (rnd(7)) {
    case 5:                                     /* a quoted value made another (the text kept whole) */
    case 6: {
        char *q = strchr(t + at, '"'), *e = q ? strchr(q + 1, '"') : NULL;
        const char *v = values[rnd(sizeof values / sizeof values[0])];
        k = strlen(v);
        if (e && !memchr(q + 1, '\n', (size_t)(e - q - 1)) && n - (size_t)(e - q - 1) + k + 1 < room) {
            memmove(q + 1 + k, e, strlen(e) + 1);
            memcpy(q + 1, v, k);
        }
        break;
    }
    case 0:                                     /* a byte changed */
        if (n)
            t[at] = (char)(" \n\"=:#\\aZ09-._"[rnd(14)]);
        break;
    case 1:                                     /* a span gone */
        k = rnd(40) + 1;
        if (at + k > n)
            k = n - at;
        memmove(t + at, t + at + k, n - at - k + 1);
        break;
    case 2: {                                   /* a piece put in */
        const char *b = bits[rnd(sizeof bits / sizeof bits[0])];
        k = strlen(b);
        if (n + k + 1 < room) {
            memmove(t + at + k, t + at, n - at + 1);
            memcpy(t + at, b, k);
        }
        break;
    }
    case 3:                                     /* a span copied elsewhere */
        k = rnd(60) + 1;
        if (at + k <= n && n + k + 1 < room) {
            size_t to = rnd((unsigned)n + 1);
            char span[64];
            memcpy(span, t + at, k);
            memmove(t + to + k, t + to, n - to + 1);
            memcpy(t + to, span, k);
        }
        break;
    default:                                    /* cut short */
        t[at] = 0;
    }
}

static void fuzz(void)
{
    static char text[8192], a[16384], b[16384];
    char err[200];
    int it, read_ok = 0, refused = 0, bad_line = 0, unstable = 0;
    for (it = 0; it < 4000; it++) {
        struct gui_window *w;
        int m, lines = 1, at;
        size_t i;
        snprintf(text, sizeof text, "%s", it % 2 ? styled : old_text);
        for (m = rnd(3) + 1; m > 0; m--)
            mutate(text, sizeof text);
        for (i = 0; text[i]; i++)
            lines += text[i] == '\n';
        err[0] = 0;
        if (!(w = gui_load_text(text, err, sizeof err))) {
            refused++;
            if (sscanf(err, "line %d:", &at) != 1 || at < 1 || at > lines) {
                if (bad_line++ < 3)
                    printf("res_test: fuzz %d refused with \"%s\" (%d lines):\n%s\n", it, err, lines, text);
            }
            continue;
        }
        read_ok++;
        gui_save(w, a, sizeof a);
        gui_close(w);
        if (!(w = gui_load_text(a, err, sizeof err))) {
            if (unstable++ < 3)
                printf("res_test: fuzz %d: its text written isn't read back: %s\n%s\n", it, err, a);
            continue;
        }
        gui_save(w, b, sizeof b);
        gui_close(w);
        if (strcmp(a, b) && unstable++ < 3)
            printf("res_test: fuzz %d: written, read and written again differs:\n%s\n---\n%s\n", it, a, b);
    }
    CHECK(!bad_line, "fuzz: %d refusals without a line of the text", bad_line);
    CHECK(!unstable, "fuzz: %d texts not written the same again", unstable);
    CHECK(read_ok > 150 && refused > 150, "fuzz: %d read, %d refused (both wanted)", read_ok, refused);
    printf("res_test: fuzz: 4000 texts, %d read and written twice the same, %d refused by line\n", read_ok, refused);
}

int main(void)
{
    struct gui_window *win, *coded, *gwin;
    struct gui_widget *w, *one, *two, *x, *grid, *ed, *other, *b1, *b2, *b3, *b4;
    struct gui_style *s, *dup1, *dup2;
    static char out[16384];
    char err[200], *deep;
    int i, n;
    char *argv[] = { "C:\\GLOS\\RES.EXE", NULL };

    glosshim_unit(32);
    if (gui_init(1, argv) != 0)
        return printf("res_test: no gui_init\n"), 1;

    /* ---- the styles not put to use yet (a program that makes none): a resource's style lines known and left */
    CHECK(!gui_res_style_ops, "nothing has put resources' styles to use yet");
    win = gui_load_text(styled, err, sizeof err);
    CHECK(win != NULL, "styled, the styles not put to use: read (%s)", err);
    if (win) {
        one = gui_named(win, "One");
        CHECK(one && !style_of(one) && !style_of(gui_named(win, "Heading")) && !style_of(win->root),
              "styles not put to use: no style made");
        CHECK(!win->root->ext || !win->root->ext->nstyles, "styles not put to use: no section kept");
        CHECK(gui_wprop_count(gui_wclass_of(one)) == gui_wprop_plain(gui_wclass_of(one)),
              "styles not put to use: no style properties listed");
        CHECK(gui_wprop_set(one, "Font", "Bold") < 0, "styles not put to use: no Font property");
        gui_save(win, out, sizeof out);
        CHECK(!strstr(out, "style ") && !strstr(out, "Font") && !strstr(out, "Colour.") && !strstr(out, "Padding")
              && strstr(out, "      object One: Button\n        Text = \"&One\"\n      end\n"),
              "styles not put to use: written without them:\n%s", out);
        gui_close(win);
    }
    refused_by("object X: Dialog\n  object B: Button\n    Colour.Nope = \"Mark\"\n  end\nend\n",
               "line 3: no such property");
    refused_by("object X: Dialog\n  style S\n    Text = \"T\"\n  end\nend\n", "line 3: a style has no such property");
    win = gui_load_text("object X: Dialog\n  object B: Button\n    Colour.Face = \"#12\"\n    Style = \"Nope\"\n"
                        "  end\nend\n", err, sizeof err);
    CHECK(win != NULL, "styles not put to use: a wrong style value left, not refused (%s)", err);
    if (win)
        gui_close(win);
    gui_res_styles();
    CHECK(gui_res_style_ops != NULL, "gui_res_styles: put to use");
    CHECK(gui_res_picture("sky", sky, 6, 4) == 0 && gui_res_picture("dot", dot, 3, 3) == 0
          && gui_res_picture("dot2", dot2, 3, 3) == 0 && gui_res_picture("big", big, 5, 5) == 0, "pictures named");
    CHECK(gui_res_picture("", dot, 3, 3) < 0 && gui_res_picture("a b", dot, 3, 3) < 0
          && gui_res_picture("-", dot, 3, 3) < 0 && gui_res_picture("abcdefghijabcdefghijabcdefghij12", dot, 3, 3) < 0
          && gui_res_picture("dot3", dot, 0, 3) < 0 && gui_res_picture("dot3", dot, 3, 16385) < 0
          && gui_res_picture(NULL, dot, 3, 3) < 0, "pictures' names and sizes refused");
    CHECK(gui_res_picture("gone", dot, 3, 3) == 0 && gui_res_picture("gone", NULL, 0, 0) == 0, "a name forgotten");

    /* ---- each property's text */
    win = gui_window("props", 400, 300, 0);
    w = gui_label(win->root, "A label");
    takes(w, "Border", "Theme", "Theme");
    CHECK(!style_of(w), "a default makes no style");
    takes(w, "Font", "Bold +1", "Bold +1");
    CHECK(style_of(w) != NULL, "a font makes its style");
    takes(w, "Font", "Theme -1", "Theme -1");
    takes(w, "Font", "-1", "Theme -1");
    takes(w, "Font", "Mono", "Mono");
    takes(w, "Font", "Bold 0", "Bold");
    takes(w, "Font", "Sans 20px", "Sans 20px");
    takes(w, "Font", "Scaled Serif Italic 16px", "Scaled Serif Italic 16px");
    takes(w, "Font", "Scaled Sans Bold 32px", "Scaled Sans Bold 32px");
    takes(w, "Font", "  Scaled   Mono  +2 ", "Scaled Mono +2");
    takes(w, "Font", "Scaled Mono", "Scaled Mono");
    takes(w, "Font", "Theme", "");
    takes(w, "Font", "", "");
    refuses(w, "Font", "Serif", "Not a font");
    refuses(w, "Font", "bold", "Not a font");
    refuses(w, "Font", "Bold +1 more", "Not a font");
    refuses(w, "Font", "Scaled", "Not a font");
    refuses(w, "Font", "Scaled Serif Italic Bold", "Not a size");
    refuses(w, "Font", "Bold 3px", "3px: pixels are 4px to 180px");
    refuses(w, "Font", "Bold 181px", "181px: pixels are 4px to 180px");
    refuses(w, "Font", "Bold +3", "+3: a step is");
    refuses(w, "Font", "Bold 1", "Not a size");
    takes(w, "Border", "Sunken", "Sunken");
    refuses(w, "Border", "sunken", "A border is one of Theme, None, Line, Sunken, Raised");
    takes(w, "Padding", "8", "8");
    takes(w, "Padding", "8 3 8 3", "8 3 8 3");
    takes(w, "Padding", "8, 3, 8, 3", "8 3 8 3");
    takes(w, "Padding", "4 4 4 4", "4");
    takes(w, "Padding", "", "0");
    refuses(w, "Padding", "1 2 3", "Padding is one number or four");
    refuses(w, "Padding", "256", "Padding is one number or four");
    refuses(w, "Padding", "-1", "Padding is one number or four");
    refuses(w, "Padding", "1 2 3 4 5", "Padding is one number or four");
    takes(w, "Margin", "0 6 0 0", "0 6 0 0");
    refuses(w, "Margin", "x", "A margin is one number or four");
    takes(w, "Transparent", "true", "true");
    refuses(w, "Transparent", "yes", "Transparent is true or false");
    takes(w, "Transparent", "false", "false");
    takes(w, "PictureLayout", "Zoom", "Zoom");     /* (kept with no picture, for the next) */
    takes(w, "Picture", "sky", "sky");
    takes(w, "PictureLayout", "Zoom", "Zoom");
    {
        struct gui_pic p;
        CHECK(gui_style_pic(w, &p) && p.px == sky && p.w == 6 && p.h == 4 && p.layout == GUI_PIC_ZOOM,
              "the picture in force: sky, zoomed");
    }
    takes(w, "Picture", "", "");
    takes(w, "PictureLayout", "Cover", "Cover");
    refuses(w, "Picture", "nope", "No picture is named nope");
    refuses(w, "Picture", "sky dot", "One picture's name");
    refuses(w, "PictureLayout", "Fit", "A picture's layout is one of Tile, Centre, Stretch, Zoom, Cover");
    takes(w, "Bevel", "Deep", "Deep");
    takes(w, "Bevel", "Theme", "Theme");
    takes(w, "ButtonLook", "Toggle", "Toggle");
    takes(w, "Shape", "Round", "Round");
    takes(w, "ButtonPlace", "Alone", "Alone");
    {
        struct gui_style_parts p;
        gui_style_parts(style_of(w), &p);
        CHECK(p.look == GUI_BTN_TOGGLE && p.shape == GUI_SHAPE_ROUND && p.place == GUI_PLACE_ALONE,
              "look, shape, place: %d %d %d", p.look, p.shape, p.place);
    }
    refuses(w, "Shape", "Oval", "A shape is one of Rect, Rounded, Round, Picture");
    takes(w, "ButtonPictures", "dot", "dot");
    takes(w, "ButtonPictures", "dot - dot2", "dot - dot2");
    takes(w, "ButtonPictures", "dot dot2 - -", "dot dot2");
    refuses(w, "ButtonPictures", "dot big", "The button's pictures are one size: dot is 3 by 3, big 5 by 5");
    refuses(w, "ButtonPictures", "- dot", "No picture is named -");
    refuses(w, "ButtonPictures", "dot dot dot dot dot", "At most four pictures");
    takes(w, "ButtonPictures", "", "");
    takes(w, "Colour.Face", "#ff8000", "#FF8000");
    takes(w, "Colour.Face", "Mark", "Mark");
    takes(w, "Colour.Good", "ChosenText", "ChosenText");
    takes(w, "Colour.Face", "", "");
    refuses(w, "Colour.Face", "#ff800", "Not a colour");
    refuses(w, "Colour.Face", "mark", "Not a colour");
    refuses(w, "Colour.Face", "#GG0000", "Not a colour");
    refuses(w, "Colour.Face", "Purple", "Not a colour");
    CHECK(gui_wprop_set(w, "Colour.Purple", "Mark") < 0
          && !strcmp(gui_wprop_error(), "No property is called Colour.Purple"), "no such property: %s",
          gui_wprop_error());
    gui_style_picture(gui_own_style(w), loose, 2, 2, GUI_PIC_TILE);   /* (pixels with no name) */
    {
        char v[64];
        gui_wprop_get(w, "Picture", v, sizeof v);
        CHECK(!strcmp(v, "(unnamed)"), "a picture with no name reads %s", v);
    }
    gui_close(win);

    /* ---- old and new texts read and written back */
    CHECK(round_trip(old_text, "the old resource") == 0, "the old resource: unchanged");
    CHECK(round_trip(styled, "the styled resource") == 0, "the styled resource: byte for byte");

    /* ---- sharing */
    win = gui_load_text(styled, err, sizeof err);
    CHECK(win != NULL, "styled: %s", err);
    if (!win)
        return printf("res_test: %d failures\n", fails + 1), 1;
    one = gui_named(win, "One"), two = gui_named(win, "Two");
    s = gui_style_named(win, "Accent");
    CHECK(s && style_of(one) == s && style_of(two) == s, "One and Two share the window's Accent");
    CHECK(gui_style_named(win, "Spare") != NULL, "a section no widget has: the window's");
    CHECK(gui_style_named(win, "Nope") == NULL && gui_style_named(NULL, "Accent") == NULL, "no such style");
    takes(one, "Colour.Face", "#123456", "#123456");
    CHECK(style_of(one) != s && style_of(two) == s, "One's own copy: Two keeps Accent");
    takes(two, "Colour.Face", "Mark", "Mark");
    CHECK(style_of(two) == s, "Two set to what it has: still Accent's");
    {
        char v[64];
        gui_wprop_get(one, "Font", v, sizeof v);
        CHECK(!strcmp(v, "Bold"), "One's copy keeps Accent's font: %s", v);
        gui_wprop_get(one, "Style", v, sizeof v);
        CHECK(!v[0], "One's copy has no name: %s", v);
    }
    takes(one, "Style", "Accent", "Accent");
    CHECK(style_of(one) == s, "One shares Accent again");
    takes(one, "Style", "", "");
    CHECK(style_of(one) != s && style_of(one) && !gui_style_name_of(style_of(one)), "Style \"\": its own, unnamed");
    takes(one, "Style", "Warm", "Warm");
    takes(two, "Style", "Warm", "Warm");
    CHECK(style_of(one) == style_of(two) && gui_style_named(win, "Warm") == style_of(one), "Two shares One's Warm");
    refuses(one, "Style", "2warm", "A style's name is a letter");
    gui_save(win, out, sizeof out);
    CHECK(strstr(out, "  style Accent\n") && strstr(out, "  style Spare\n") && strstr(out, "  style Warm\n")
          && strstr(out, "        Style = \"Warm\"\n") && !strstr(out, "Style = \"Accent\""),
          "written: Accent and Spare kept, Warm a section:\n%s", out);
    CHECK(round_trip(out, "the styles moved") == 0, "the styles moved: byte for byte");
    gui_close(win);

    /* ---- a window made in code, written */
    coded = gui_window("Coded", 300, 200, GUI_W_DIALOG);
    gui_set_name(coded->root, "Coded");
    b1 = gui_button(coded->root, "One", NULL, 0);
    b2 = gui_button(coded->root, "Two", NULL, 0);
    b3 = gui_button(coded->root, "Three", NULL, 0);
    b4 = gui_button(coded->root, "Four", NULL, 0);
    gui_set_name(b1, "B1"), gui_set_name(b2, "B2"), gui_set_name(b3, "B3"), gui_set_name(b4, "B4");
    s = gui_style_new();                        /* shared, unnamed: Style1 */
    gui_style_border(s, GUI_BORDER_LINE);
    gui_set_style(b1, s), gui_set_style(b2, s);
    gui_style_unref(s);
    dup1 = gui_own_style(b3), dup2 = gui_own_style(b4);         /* two named Dup: Dup, Dup2 */
    gui_style_name(dup1, "Dup"), gui_style_name(dup2, "Dup");
    gui_style_bevel(dup1, GLOS_BEVEL_FLAT), gui_style_bevel(dup2, GLOS_BEVEL_DEEP);
    CHECK(gui_style_name(dup1, "9x") < 0 && gui_style_name(dup1, "a-b") < 0 && gui_style_name(NULL, "a") < 0,
          "style names refused");
    n = gui_save(coded, out, sizeof out);
    {
        static const char want[] =
            "object Coded: Dialog\n"
            "  Title = \"Coded\"\n"
            "  style Style1\n"
            "    Border = Line\n"
            "  end\n"
            "  style Dup\n"
            "    Bevel = Flat\n"
            "  end\n"
            "  style Dup2\n"
            "    Bevel = Deep\n"
            "  end\n"
            "  object B1: Button\n"
            "    Text = \"One\"\n"
            "    Style = \"Style1\"\n"
            "  end\n"
            "  object B2: Button\n"
            "    Text = \"Two\"\n"
            "    Style = \"Style1\"\n"
            "  end\n"
            "  object B3: Button\n"
            "    Text = \"Three\"\n"
            "    Style = \"Dup\"\n"
            "  end\n"
            "  object B4: Button\n"
            "    Text = \"Four\"\n"
            "    Style = \"Dup2\"\n"
            "  end\n"
            "end\n";
        CHECK(n == (int)strlen(want) && !strcmp(out, want), "made in code, written:\n%s\nwant:\n%s", out, want);
        CHECK(round_trip(out, "made in code") == 0, "made in code: read and written again the same");
    }
    x = gui_label(coded->root, "Loose");
    gui_set_name(x, "Loose");
    gui_style_picture(gui_own_style(x), loose, 2, 2, GUI_PIC_TILE);
    gui_save(coded, out, sizeof out);
    CHECK(strstr(out, "    # Picture: the program's pixels, given no name (gui_res_picture): left out\n")
          && !strstr(out, "Picture = "), "a picture with no name: a comment:\n%s", out);
    gui_close(coded);

    /* ---- refusals, by line and why */
    refused_by("object X: Dialog\n  object B: Button\n    Colour.Face = \"#E0E8F\"\n  end\nend\n",
               "line 3: Colour.Face: Not a colour: #RRGGBB (six hexadecimal digits) or a role's name (Face, FaceText, "
               "Field, Mark, Chosen ...)");
    refused_by("object X: Dialog\n\n  object L: Label\n    Font = \"Bold 999px\"\n  end\nend\n",
               "line 4: Font: 999px: pixels are 4px to 180px");
    refused_by("object X: Dialog\n  object B: Button\n    Style = \"Nope\"\n  end\nend\n",
               "line 3: no style section of that name comes before it");
    refused_by("object X: Dialog\n  object B: Button\n    Style = \"Late\"\n  end\n  style Late\n  end\nend\n",
               "line 3: no style section of that name comes before it");
    refused_by("object X: Dialog\n  object B: VBox\n    style S\n    end\n  end\nend\n",
               "line 3: a style section is the window's, before its objects: not in one");
    refused_by("object X: Dialog\n  style S\n  end\n  style S\n  end\nend\n",
               "line 4: a style section of that name is already there");
    refused_by("object X: Dialog\n  style 9S\n  end\nend\n",
               "line 2: a style's name was wanted: a letter, then letters, digits and _");
    refused_by("object X: Dialog\n  style S\n    Style = \"T\"\n  end\nend\n",
               "line 3: a style section has no Style of its own");
    refused_by("object X: Dialog\n  style S\n    Text = \"T\"\n  end\nend\n", "line 3: a style has no such property");
    refused_by("object X: Dialog\n  style S\n    object B: Button\n    end\n  end\nend\n",
               "line 3: a style has no such property");
    refused_by("object X: Dialog\n  style S\n    Border = Line\n", "line 4: the text ended inside a style section");
    refused_by("object X: Dialog\n  Font = \"Big\"\nend\n",
               "line 2: Font: Not a font: a face (Theme, Sans, Bold, Mono; Scaled Sans, Serif or Mono, then Bold, "
               "Italic) and a size (+1, -1, +2; 4px to 180px)");
    refused_by("object X: Dialog\n  Style = \"S\"\nend\n", "line 2: no style section of that name comes before it");
    refused_by("object X: Dialog\n  Colour = \"Mark\"\nend\n", "line 2: a window has no such property");
    refused_by("object X: Dialog\n  object B: Button\n    Text = \"open\n  end\nend\n", "line 3: a string has no end");
    deep = malloc(70 * 40 + 64);
    if (deep) {
        n = snprintf(deep, 64, "object X: Window\n");
        for (i = 0; i < 70; i++)
            n += snprintf(deep + n, 40, "object B%d: VBox\n", i);
        refused_by(deep, "line 66: objects nested more than 64 deep");
        free(deep);
    }

    /* ---- the property grid (in a window of its own, the widgets it shows in the styled one) */
    win = gui_load_text(styled, err, sizeof err);
    gwin = gui_window("grid", 420, 440, 0);
    other = gui_button(gwin->root, "Elsewhere", NULL, 0);
    grid = gui_propgrid(gwin->root);
    gui_grow(grid, 1);
    gui_on(grid, grid_on, 0);
    target = gui_named(win, "Name");
    gui_props_fill(grid, target);
    gui_show(gwin, 1);
    gui_step(0);
    ed = grid->first;                           /* (the grid's own field, put over a value being edited) */
    CHECK(gui_prop_get(grid, grid_id(target, "Colour.Good")) && !gui_prop_get(grid, grid_id(target, "Colour.Good") + 1),
          "the field's properties: its class's, the common ones, its style's, 32 colours");
    {
        const struct gui_prop *q = gui_prop_get(grid, grid_id(target, "Border"));
        CHECK(q && q->kind == GUI_PROP_CHOICE && q->items && q->value == GUI_BORDER_LINE, "Border: a choice, Line");
        q = gui_prop_get(grid, grid_id(target, "Transparent"));
        CHECK(q && q->kind == GUI_PROP_BOOL && !q->value, "Transparent: yes or no");
        CHECK(!strcmp(grid_text(grid, target, "Colour.Field"), "#FFFFCC"), "Colour.Field: #FFFFCC");
    }
    gui_focus(grid);
    /* the rows shown: Field (0), its 3, Common (4), its 9, Style (14), its 13, Colours (28, closed) */
    row(gwin, 17);                              /* Border: Space steps it, Line to Sunken */
    press_key(gwin, GUI_K_SPACE, ' ', 0);
    {
        char v[32];
        gui_wprop_get(target, "Border", v, sizeof v);
        CHECK(!strcmp(v, "Sunken"), "Border stepped to %s, want Sunken", v);
    }
    row(gwin, 18);                              /* Padding: a wrong value typed, refused */
    press_key(gwin, GUI_K_ENTER, 0, 0);
    CHECK(gwin->focus == ed, "Enter: its field");
    typing(gwin, "1 2 3");
    press_key(gwin, GUI_K_ENTER, 0, 0);
    CHECK(gwin->focus == ed && gui_marked(ed) && !(ed->flags & GUI_HIDDEN), "refused: its field kept, marked");
    CHECK(gui_tip_of(ed) && !strncmp(gui_tip_of(ed), "Padding is one number or four", 29), "the mark's why: %s",
          gui_tip_of(ed) ? gui_tip_of(ed) : "(none)");
    CHECK(!strcmp(gui_get_text(ed), "1 2 3"), "what was typed given back: %s", gui_get_text(ed));
    CHECK(!strcmp(grid_text(grid, target, "Padding"), "2 1 2 1"), "the grid's Padding as it was: %s",
          grid_text(grid, target, "Padding"));
    press_key(gwin, 0x1E, 1, GLOS_MOD_CTRL);    /* (Ctrl+A) */
    typing(gwin, "3");
    CHECK(!gui_marked(ed), "the mark gone as it is typed in");
    press_key(gwin, GUI_K_ENTER, 0, 0);
    CHECK(gwin->focus == grid && (ed->flags & GUI_HIDDEN), "taken: the field gone, the grid's keyboard");
    CHECK(!strcmp(grid_text(grid, target, "Padding"), "3"), "Padding 3: %s", grid_text(grid, target, "Padding"));
    press_key(gwin, GUI_K_DOWN, 0, 0);          /* Margin: typed, Esc after its refusal */
    typing(gwin, "x");
    press_key(gwin, GUI_K_ENTER, 0, 0);
    CHECK(gui_marked(ed), "Margin x: refused");
    press_key(gwin, GUI_K_ESC, 0, 0);
    CHECK(!gui_marked(ed) && (ed->flags & GUI_HIDDEN) && !strcmp(grid_text(grid, target, "Margin"), "0"),
          "Esc: the field gone unmarked, Margin as it was");
    row(gwin, 28);                              /* the Colours, opened; Colour.Field typed in another form */
    press_key(gwin, GUI_K_RIGHT, 0, 0);
    row(gwin, 31);
    typing(gwin, "#ff8000");
    press_key(gwin, GUI_K_ENTER, 0, 0);
    CHECK(!strcmp(grid_text(grid, target, "Colour.Field"), "#FF8000"), "the grid shows the widget's form: %s",
          grid_text(grid, target, "Colour.Field"));
    typing(gwin, "#12");                        /* refused, then the keyboard taken elsewhere: the field stays */
    press_key(gwin, GUI_K_ENTER, 0, 0);
    gui_focus(other);
    CHECK(gwin->focus == other && gui_marked(ed) && !(ed->flags & GUI_HIDDEN), "left while refused: kept, marked");
    {
        char v[32];
        gui_wprop_get(target, "Colour.Field", v, sizeof v);
        CHECK(!strcmp(v, "#FF8000"), "the widget's colour as it was: %s", v);
    }
    gui_prop_clear(grid);                       /* (another widget's properties: the field gone, unmarked) */
    CHECK(!gui_marked(ed) && (ed->flags & GUI_HIDDEN), "cleared: the field gone, unmarked");
    target = gui_named(win, "Glass");
    gui_props_fill(grid, target);
    gui_focus(grid);
    refuse_all = 1;                             /* a yes-or-no refused: the grid marked */
    row(gwin, 19);                              /* (Check (0), its 2, Common (3), its 9, Style (13), Transparent) */
    told = 0;
    press_key(gwin, GUI_K_SPACE, ' ', 0);
    CHECK(told == 1 && gui_marked(grid) && !gui_prop_get(grid, grid_id(target, "Transparent"))->value,
          "a yes-or-no refused: the grid marked, the value as it was");
    refuse_all = 0;
    press_key(gwin, GUI_K_SPACE, ' ', 0);
    CHECK(!gui_marked(grid), "the next change: the grid's mark gone");
    {
        char v[32];
        gui_wprop_get(target, "Transparent", v, sizeof v);
        CHECK(!strcmp(v, "true"), "Transparent set: %s", v);
    }
    gui_close(gwin);
    gui_close(win);

    fuzz();
    if (fails)
        return printf("res_test: %d failures\n", fails), 1;
    printf("res_test: PASS (each style property's text, sharing, writing, refusals by line, the property grid, "
           "4000 texts fuzzed)\n");
    return 0;
}
