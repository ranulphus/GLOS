/* Controls' pages of views and the larger widgets: rich text, code, the terminal, canvases and pictures, meters and
 * graphs, the calendar and colours, the property grid, the wizard. Each page's code between its marks is what the
 * page shows (tools/mksnips.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"

/* CONTROLS: rich */
static void rich_on(struct gui_widget *w, int what)     /* a link pressed, or reached by Tab and Enter */
{
    page_told(w, what, what == GUI_ON_ACTIVATE ? gui_richview_link(w) : NULL);
}

void page_rich(void)
{
    static const char md[] =
        "# Rich text\n\nMarkdown's **bold**, *italic*, `code` and [a link](https://example.org/).\n\n"
        "- a list\n- of two items\n\n> A quote.\n\n"
        "| Kind | Count |\n|------|------:|\n| Text | 12 |\n| Picture | 3 |\n\n"
        "<details>\n<summary>More, folded</summary>\n\nWhat a summary holds, shown when it is pressed.\n\n"
        "</details>\n";
    struct gui_widget *live = page_new("rich", GUI_N("Rich text"), "app-help", 0);
    struct gui_widget *split, *w;

    split = gui_split(live, 0, 250);
    gui_grow(split, 1);
    w = page_add(gui_richview(split), GUI_N("Rich text view"));        /* a document: built, or from Markdown */
    gui_richview_set(w, gui_markdown(md, -1, NULL, NULL));     /* (the view keeps it, and frees it) */
    gui_on(w, rich_on, 0);
    w = page_add(gui_chatview(split, 100), GUI_N("Chat view"));        /* lines at its end, the oldest of 100 go */
    gui_chat_line(w, "alice", 0xC03020, "Has anyone tried the **new** toolkit?");
    gui_chat_line(w, "bob", 0x208040, "Yes: Controls shows `every` widget.");
    gui_chat_markdown(w, "A message of *several* blocks:\n\n- one\n- two\n");
}
/* CONTROLS: end */

/* CONTROLS: code */
static void code_on(struct gui_widget *w, int what)     /* GUI_ON_CHANGE: the text changed */
{
    char t[24];
    if (what != GUI_ON_CHANGE)
        return;
    snprintf(t, sizeof t, "%u bytes", (unsigned)gui_code_length(w));
    page_told(w, what, t);
}

static void code_words(struct gui_widget *w, const char *word)  /* Ctrl+Space: words that may finish this one */
{
    static const char *const words[] = { "printf", "puts", "putchar", "return" };
    const char *found[4];
    int i, n = 0;
    for (i = 0; i < 4; i++)
        if (!strncmp(words[i], word, strlen(word)))
            found[n++] = words[i];
    gui_code_complete(w, found, n);
}

void page_code(void)
{
    static const char c[] = "#include <stdio.h>\n\n/* The code editor, in C's colours */\nint main(void)\n{\n"
                            "    int i;\n\n    for (i = 0; i < 3; i++)\n        printf(\"%d\\n\", i);\n"
                            "    return 0;\n}\n";
    struct gui_widget *live = page_new("code", GUI_N("Code"), "file-code", 0);
    struct gui_widget *w = page_add(gui_code(live), GUI_N("Code editor"));
    char *text = malloc(sizeof c);

    gui_grow(w, 1);
    if (text) {
        memcpy(text, c, sizeof c);
        gui_code_set(w, text, sizeof c - 1);   /* (malloc'd: the editor's from now on) */
    }
    gui_code_lexer(w, gui_code_lex_c, NULL);   /* the toolkit's C; an app may give its own */
    gui_code_mark(w, 4, GUI_CODE_BOOK, GUI_T("A bookmark"));
    gui_code_mark(w, 9, GUI_CODE_WARN, GUI_T("A warning: its note shows where the pointer rests"));
    gui_code_on_complete(w, code_words);
    gui_on(w, code_on, 0);
}
/* CONTROLS: end */

/* CONTROLS: terminal */
/* What is typed, echoed (no program here: the app answers as one would). */
static void term_send(struct gui_widget *w, const char *data, int n, int typed)
{
    int i;
    if (!typed)
        return;
    for (i = 0; i < n; i++)
        if (data[i] == '\r')
            gui_term_feed(w, "\r\n> ", 4);
        else if (data[i] == 0x7F || data[i] == 8)
            gui_term_feed(w, "\b \b", 3);
        else
            gui_term_feed(w, &data[i], 1);
    page_told(w, GUI_ON_CHANGE, "typed");
}

void page_terminal(void)
{
    static const char hello[] =
        "\033[1mGLOS\033[0m's terminal: \033[31mred\033[0m, \033[32mgreen\033[0m, \033[34mblue\033[0m, "
        "\033[7mreversed\033[0m.\r\nIt answers what is typed here.\r\n\r\n> ";
    static const struct gui_term_cb cb = { term_send, NULL, NULL, NULL, NULL };
    struct gui_widget *live = page_new("terminal", GUI_N("Terminal"), "app-terminal", 0);
    struct gui_widget *w = page_add(gui_terminal(live, 200), GUI_N("Terminal"));     /* 200 lines kept above it */

    gui_grow(w, 1);
    gui_term_callbacks(w, &cb);
    gui_term_feed(w, hello, (int)sizeof hello - 1);    /* (a program's output: xterm's sequences) */
}
/* CONTROLS: end */

/* CONTROLS: canvas */
static int dot_x = -1, dot_y = -1;

static void canvas_draw(struct gui_widget *w, struct gfx_surface *s)   /* the app draws it all, in w->r */
{
    struct gfx_rect r = w->r;
    gfx_fill(s, r.x, r.y, r.w, r.h, GUI_FIELD);
    gfx_frame(s, r.x, r.y, r.w, r.h, GUI_LINE);
    gfx_line(s, r.x + 4, r.y + r.h - 5, r.x + r.w - 5, r.y + 4, GUI_MARK);
    gfx_fill(s, r.x + 10, r.y + 10, 30, 20, GUI_CHOSEN);
    if (dot_x >= 0)
        gfx_fill(s, r.x + dot_x - 2, r.y + dot_y - 2, 5, 5, GUI_TEXT);
}

static int canvas_event(struct gui_widget *w, struct gui_ev *e)        /* a press puts the dot there */
{
    char t[24];
    if (e->type != GUI_EV_PRESS || e->button != 1)
        return 0;
    dot_x = e->x - w->r.x, dot_y = e->y - w->r.y;
    gui_damage(w);
    snprintf(t, sizeof t, "%d,%d", dot_x, dot_y);
    page_told(w, GUI_ON_CLICK, t);
    return 1;
}

static void sheet_draw(struct gui_widget *w, struct gfx_surface *s, const struct gui_viewport *v)
{
    int x, y, k = v->num, d = v->den;          /* a unit x is the screen's v->ox + x * num / den */
    (void)w;
    gfx_fill(s, v->ox, v->oy, 400 * k / d, 300 * k / d, GUI_FIELD);
    for (x = 0; x <= 400; x += 50)
        gfx_fill(s, v->ox + x * k / d, v->oy, 1, 300 * k / d, GUI_SHADE);
    for (y = 0; y <= 300; y += 50)
        gfx_fill(s, v->ox, v->oy + y * k / d, 400 * k / d, 1, GUI_SHADE);
    gfx_fill(s, v->ox + 100 * k / d, v->oy + 100 * k / d, 150 * k / d, 50 * k / d, GUI_MARK);
}

static void zoom_on(struct gui_widget *w, int what)     /* GUI_ON_CHANGE: the zoom changed */
{
    char t[16];
    snprintf(t, sizeof t, "%d%%", gui_cview_get_zoom(w));
    page_told(w, what, t);
}

void page_canvas(void)
{
    static unsigned picture[160 * 120], small[48 * 48];
    struct gui_widget *live = page_new("canvas", GUI_N("Canvas and pictures"), "app-paint", 0);
    struct gui_widget *row, *left, *w;
    int x, y;

    for (y = 0; y < 120; y++)                   /* pictures: 00RRGGBBh pixels, the app's */
        for (x = 0; x < 160; x++) {
            int dx = x - 110, dy = y - 60;
            picture[y * 160 + x] = dx * dx + dy * dy < 900 ? 0x2030C0u
                                   : (unsigned)(x * 255 / 159) << 16 | (unsigned)(y * 255 / 119) << 8 | 0x60;
        }
    for (y = 0; y < 48; y++)
        for (x = 0; x < 48; x++)
            small[y * 48 + x] = (x / 8 + y / 8) % 2 ? 0xE0C040u : 0x406080u;
    row = gui_hbox(live, 6, 0);
    gui_grow(row, 1);
    left = gui_vbox(row, 6, 0);
    w = page_add(gui_canvas(left, 120, 90, canvas_draw, canvas_event), GUI_N("Canvas"));
    page_add(gui_image(left, small, 48, 48), GUI_N("Picture"));       /* (its pixels kept, not copied) */
    w = page_add(gui_canvas_view(row, 400, 300, sheet_draw, NULL), GUI_N("Canvas view"));
    gui_cview_style(w, GUI_CV_RULERS | GUI_CV_RING, 50);       /* rulers along the top and the left */
    gui_cview_zoom(w, 50);                      /* (Ctrl with the wheel, + and - zoom it) */
    gui_grow(w, 1);
    gui_on(w, zoom_on, 0);
    w = page_add(gui_image_view(row), GUI_N("Picture view"));
    gui_image_view_set(w, picture, 160, 120, 160);     /* fitted; + and - zoom, 0 fits, 1 its size */
    gui_grow(w, 1);
}
/* CONTROLS: end */

/* CONTROLS: meters */
static struct gui_widget *stereo, *mono, *upright, *graph;
static int step;

static void meters_step(void *arg)              /* (Animate) a new level and a sample, every tenth of a second */
{
    int v[2];
    (void)arg;
    step++;
    v[0] = 50 + (step * 7) % 50;
    v[1] = 90 - (step * 3) % 60;
    gui_meter_set(stereo, v[0] * 10, v[1] * 10);
    gui_meter_set(mono, (step * 37) % 1000, 0);
    gui_meter_set(upright, v[1] * 10, v[0] * 10);
    gui_graph_add(graph, v);
}

static void animate_on(struct gui_widget *w, int what)
{
    gui_idle(meters_step, NULL, gui_checked(w) ? 100 : 0);     /* (0: no more) */
    page_told(w, what, gui_checked(w) ? "on" : "off");
}

void page_meters(void)
{
    struct gui_widget *live = page_new("meters", GUI_N("Meters and graphs"), "app-monitor", 0);
    struct gui_widget *row, *form, *w;
    int i, v[2];

    row = gui_hbox(live, 16, 0);
    form = gui_form(row);
    gui_grow(form, 1);
    stereo = page_add(gui_meter(gui_row(form, GUI_T("Stereo:"), NULL), 2, 0), GUI_N("Level meter"));
    gui_meter_set(stereo, 600, 850);            /* 0 to 1000: green, yellow past 70%, red past 90% */
    mono = page_add(gui_meter(gui_row(form, GUI_T("Mono:"), NULL), 1, 0), GUI_N("Mono meter"));
    gui_meter_set(mono, 950, 0);
    w = page_add(gui_check(gui_row(form, "", NULL), GUI_T("&Animate"), 0), GUI_N("Animate"));
    gui_on(w, animate_on, 0);
    upright = page_add(gui_meter(row, 2, 1), GUI_N("Upright meter"));
    gui_meter_set(upright, 300, 750);
    graph = page_add(gui_graph(live, 2, 40), GUI_N("Graph"));     /* two series, the last 40 samples */
    gui_grow(graph, 1);
    gui_graph_series(graph, 0, GUI_T("Up"), GFX_NONE);
    gui_graph_series(graph, 1, GUI_T("Down"), GFX_NONE);
    gui_graph_range(graph, 0, 100);
    for (i = 0; i < 40; i++) {
        v[0] = 10 + i * 2 + (i % 5) * 3;
        v[1] = 95 - i * 2 + (i % 3) * 4;
        gui_graph_add(graph, v);
    }
}
/* CONTROLS: end */

/* CONTROLS: calendar */
static int marked(void *ctx, int date)          /* the days the calendar shows in bold: the 1st and the 15th */
{
    (void)ctx;
    return date % 100 == 1 || date % 100 == 15;
}

static void day_on(struct gui_widget *w, int what)
{
    char t[24];
    int to, from = gui_calendar_get(w, &to);
    snprintf(t, sizeof t, "%d-%d", from, to);
    page_told(w, what, t);
}

static void colour_on(struct gui_widget *w, int what)  /* another colour taken (by its dialog) */
{
    char t[16];
    snprintf(t, sizeof t, "%06X", gui_colour_get(w));
    page_told(w, what, t);
}

static void swatch_on(struct gui_widget *w, int what)  /* the primary or secondary colour chosen; a swatch edited */
{
    char t[24];
    snprintf(t, sizeof t, "%06X %06X", gui_palette_get(w, 0), gui_palette_get(w, 1));
    page_told(w, what, t);
}

void page_calendar(void)
{
    static const unsigned basic[16] = { 0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500,
                                        0xAAAAAA, 0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF,
                                        0xFFFF55, 0xFFFFFF };
    struct gui_widget *live = page_new("calendar", GUI_N("Calendar and colours"), "app-calendar", 0);
    struct gui_widget *row, *form, *w;
    int today = controls_today ? controls_today : gui_today();

    row = gui_hbox(live, 16, 0);
    w = page_add(gui_calendar(row, today), GUI_N("Calendar"));        /* the arrows, Page Up and Down, Home and End */
    gui_calendar_style(w, GUI_CAL_RANGE, today, marked, NULL); /* (Shift chooses a run of days) */
    gui_on(w, day_on, 0);
    form = gui_form(row);
    w = page_add(gui_colour_button(gui_row(form, GUI_T("&Colour:"), NULL), 0x336699, 0), GUI_N("Colour button"));
    gui_on(w, colour_on, 0);
    w = page_add(gui_colour_button(gui_row(form, GUI_T("&Tint:"), NULL), 0x80FF8000u, GUI_COLOUR_ALPHA),
                 GUI_N("Colour with alpha"));
    gui_on(w, colour_on, 0);
    w = page_add(gui_palette(gui_row(form, GUI_T("&Swatches:"), NULL), basic, 16, 8), GUI_N("Palette"));
    gui_on(w, swatch_on, 0);
}
/* CONTROLS: end */

/* CONTROLS: props */
static void props_on(struct gui_widget *w, int what)    /* GUI_ON_CHANGE: which property, and its value now */
{
    const struct gui_prop *p = gui_prop_get(w, gui_prop_changed(w));
    char t[64];
    if (!p)
        return;
    if (p->kind == GUI_PROP_TEXT)
        snprintf(t, sizeof t, "%d %s", gui_prop_changed(w), p->text ? p->text : "");
    else if (p->kind == GUI_PROP_COLOUR)
        snprintf(t, sizeof t, "%d %06X", gui_prop_changed(w), p->rgb);
    else if (p->kind == GUI_PROP_FONT)
        snprintf(t, sizeof t, "%d %d,%d", gui_prop_changed(w), p->font.face, p->font.size);
    else
        snprintf(t, sizeof t, "%d %d", gui_prop_changed(w), p->value);
    page_told(w, what, t);
}

void page_props(void)
{
    static const char *const shapes[] = { GUI_N("Square"), GUI_N("Round"), GUI_N("Star"), NULL };
    struct gui_widget *live = page_new("props", GUI_N("Property grid"), "settings", 0);
    struct gui_widget *w = page_add(gui_propgrid(live), GUI_N("Property grid"));
    struct gui_prop p;

    gui_grow(w, 1);
    gui_prop_group(w, GUI_T("Text"));          /* groups that open and close (Left and Right) */
    memset(&p, 0, sizeof p), p.kind = GUI_PROP_TEXT, p.text = "GLOS";
    gui_prop_add(w, GUI_T("Name"), GUI_T("What it is called"), &p);
    memset(&p, 0, sizeof p), p.kind = GUI_PROP_NUMBER, p.value = 12, p.min = 1, p.max = 64;
    gui_prop_add(w, GUI_T("Size"), GUI_T("In points, 1 to 64 (Up and Down step it)"), &p);
    memset(&p, 0, sizeof p), p.kind = GUI_PROP_BOOL, p.value = 1;
    gui_prop_add(w, GUI_T("Bold"), GUI_T("Space ticks it"), &p);
    gui_prop_group(w, GUI_T("Look"));
    memset(&p, 0, sizeof p), p.kind = GUI_PROP_CHOICE, p.value = 1, p.items = shapes;
    gui_prop_add(w, GUI_T("Shape"), GUI_T("Space steps through its items"), &p);
    memset(&p, 0, sizeof p), p.kind = GUI_PROP_COLOUR, p.rgb = 0x336699;
    gui_prop_add(w, GUI_T("Colour"), GUI_T("Enter opens the colour dialog"), &p);
    memset(&p, 0, sizeof p), p.kind = GUI_PROP_FONT, p.font.face = GUI_FONT_SANS, p.font.size = 1;
    gui_prop_add(w, GUI_T("Font"), GUI_T("Enter opens the font dialog"), &p);
    gui_on(w, props_on, 0);
}
/* CONTROLS: end */

/* CONTROLS: wizard */
static struct gui_widget *wizard_field;

static void wizard_on(struct gui_widget *w, int what)   /* the page changed; Finish; Cancel */
{
    char t[16];
    snprintf(t, sizeof t, "%d", gui_wizard_at(w));
    page_told(w, what, t);
    if (what == GUI_ON_CHANGE && gui_wizard_at(w) == 1)        /* (each page starts with Next usable) */
        gui_wizard_next_ok(w, gui_get_text(wizard_field)[0] != 0);
    if (what == GUI_ON_ACTIVATE || what == GUI_ON_CLOSE)
        gui_wizard_go(w, 0);                    /* (done, or given up: back to its start, for another go) */
}

static void wizard_name(struct gui_widget *f, int what)     /* Next held back until a name is typed */
{
    (void)what;
    gui_wizard_next_ok((struct gui_widget *)f->user, gui_get_text(f)[0] != 0);
}

void page_wizard(void)
{
    struct gui_widget *live = page_new("wizard", GUI_N("Wizard"), "app-disks", 0);
    struct gui_widget *w = page_add(gui_wizard(live, GUI_WIZ_STEPS), GUI_N("Wizard"));    /* the steps down its left */
    struct gui_widget *box, *f, *first;

    gui_grow(w, 1);
    gui_wizard_page(w, GUI_T("Welcome"), GUI_T("A wizard takes a task a page at a time: Next goes on, Back back."));
    box = gui_wizard_page(w, GUI_T("Your name"), GUI_T("Next waits until something is typed."));
    gui_label(box, GUI_T("Your na&me:"));
    wizard_field = f = page_add(gui_field(box, 24), GUI_N("Wizard's field"));
    f->user = w;
    gui_on(f, wizard_name, 0);
    box = gui_wizard_page(w, GUI_T("A choice"), GUI_T("The last page: Next is Finish."));
    first = gui_radio(box, GUI_T("&Quick"), NULL);
    gui_radio(box, GUI_T("&Thorough"), first);
    gui_set_checked(first, 1);
    gui_wizard_go(w, 0);
    gui_on(w, wizard_on, 0);
}
/* CONTROLS: end */
