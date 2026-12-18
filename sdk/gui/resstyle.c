/* Styles in resource files and the property grid (include/glos/gui.h's resource files; docs/v1/toolkit-parity-plan.md
 * 6, step S6; docs/v1/toolkit-2.md, "Styles in resource files"): a widget's style as properties every widget has, each
 * a text read (or refused, with why) and written back exactly; the pictures a program names for them; a window's
 * styles by name.
 *
 * The properties come after the common ones (res.c's), in this order: Style, Font, Border, Padding, Margin,
 * Transparent, Picture, PictureLayout, Bevel, ButtonLook, Shape, ButtonPlace, ButtonPictures, then Colour.Face to
 * Colour.Good (GLOS_ROLE_'s order). Each is read and written on a style (a resource's style section: the ops' get
 * and set) and on a widget (its gui_wprop's get and set: its style's). A widget's set changes its own style: made at
 * the first, a copy when others share it (gui_own_style's), so that one widget's property never changes another's; a
 * value it has already changes nothing (a default makes no style, a shared one isn't copied). Each text, its default
 * first:
 *
 *   Style           "" | a style section's name (a widget's alone: res.c reads it, gui_save writes it)
 *   Font            "" (the theme's) | a face and a size: Theme, Sans, Bold, Mono (GUI_FONT_), or Scaled Sans, Serif
 *                   or Mono with Bold and Italic after it (GUI_FAMILY_, GUI_FS_); then a step, +1, -1, +2, or pixels,
 *                   16px (none: the step 0). "Bold +1", "Scaled Serif Italic 16px", "Theme -1"
 *   Border          Theme None Line Sunken Raised
 *   Padding, Margin "0" | "8" (the four sides) | "8 3 8 3" (left, top, right, bottom): 0 to 255 pixels
 *   Transparent     false true
 *   Picture         "" | a name the program gave (gui_res_picture)
 *   PictureLayout   Tile Centre Stretch Zoom Cover (kept with no picture: the next one's)
 *   Bevel           Theme Flat Raised Soft Deep
 *   ButtonLook      Theme Flat Popup Toggle Picture
 *   Shape           Rect Rounded Round Picture
 *   ButtonPlace     Beside Above Alone
 *   ButtonPictures  "" | "normal [pointed-at [pressed [off]]]": names, "-" one made from the normal, one size
 *   Colour.ROLE     "" (the theme's) | a role's name (Mark: the theme's, as it changes) | #RRGGBB
 *
 * A picture the program gave a style with no name reads "(unnamed)": gui_save writes a comment for it, not the
 * property.
 *
 * Put to use by gui_res_styles (res.c, reswrite.c and resgrid.c reach this file through gui_res_style_ops): a program
 * that makes a style (stylenew.c), names a picture, asks for a style by name or fills a property grid calls it, and
 * GUI.SHL's start; a program that does none of these doesn't link this file, and reads a resource's style lines as
 * known and left (res.c). Reading is strict about each value (words as written here, spaces between): the text it
 * writes is the one it reads back. */
#include <stdio.h>

#include "guiint.h"

#define ROLES gui_res_roles                      /* (res.c's: it knows the properties' names without this file) */
static const char *const BORDERS[] = { "Theme", "None", "Line", "Sunken", "Raised", NULL };     /* GUI_BORDER_ */
static const char *const LAYOUTS[] = { "Tile", "Centre", "Stretch", "Zoom", "Cover", NULL };    /* GUI_PIC_ - 1 */
static const char *const BEVELS[] = { "Theme", "Flat", "Raised", "Soft", "Deep", NULL };       /* GLOS_BEVEL_ + 1 */
static const char *const LOOKS[] = { "Theme", "Flat", "Popup", "Toggle", "Picture", NULL };    /* GUI_BTN_ */
static const char *const SHAPES[] = { "Rect", "Rounded", "Round", "Picture", NULL };           /* GUI_SHAPE_ */
static const char *const PLACES[] = { "Beside", "Above", "Alone", NULL };                      /* GUI_PLACE_ */
static const char *const FAMILIES[3] = { "Sans", "Serif", "Mono" };    /* GUI_FAMILY_SANS (10h), _SERIF, _MONO */
static const char *const FACES[4] = { "Theme", "Sans", "Bold", "Mono" };       /* GUI_FONT_THEME (-1) to _MONO */

enum { SP_STYLE, SP_FONT, SP_BORDER, SP_PADDING, SP_MARGIN, SP_CLEAR, SP_PICTURE, SP_LAYOUT, SP_BEVEL, SP_LOOK,
       SP_SHAPE, SP_PLACE, SP_BPICS, SP_COLOUR };
typedef char sp_colour_is_guiint_s[SP_COLOUR == GUI_SP_COLOUR ? 1 : -1];

/* ---- the pictures a program names */
struct pic {
    char name[32];
    const unsigned *px;
    int w, h;
};
static struct pic *pics;
static int npics, rpics;

static int pic_name_ok(const char *n, size_t len)      /* letters, digits, _ . and -; not "-" alone */
{
    size_t i;
    if (len < 1 || len > 31 || (len == 1 && n[0] == '-'))
        return 0;
    for (i = 0; i < len; i++)
        if (!((n[i] >= 'A' && n[i] <= 'Z') || (n[i] >= 'a' && n[i] <= 'z') || (n[i] >= '0' && n[i] <= '9')
              || n[i] == '_' || n[i] == '.' || n[i] == '-'))
            return 0;
    return 1;
}

static struct pic *pic_named(const char *n, size_t len)
{
    int i;
    for (i = 0; i < npics; i++)
        if (strlen(pics[i].name) == len && !strncmp(pics[i].name, n, len))
            return &pics[i];
    return NULL;
}

static const char *pic_name(const unsigned *px, int w, int h)  /* the name px was given (the first), or NULL */
{
    int i;
    for (i = 0; i < npics; i++)
        if (pics[i].px == px && pics[i].w == w && pics[i].h == h)
            return pics[i].name;
    return NULL;
}

int gui_res_picture(const char *name, const unsigned *px, int w, int h)
{
    struct pic *p;
    gui_res_styles();                           /* (a program naming pictures reads styles) */
    if (!name || !pic_name_ok(name, strlen(name)) || (px && (w < 1 || h < 1 || w > 16384 || h > 16384)))
        return -1;
    p = pic_named(name, strlen(name));
    if (!px) {                                  /* (forgotten: the last moved into its place) */
        if (p)
            *p = pics[--npics];
        return 0;
    }
    if (!p) {
        if (npics == rpics) {
            int room = rpics * 2 + 8;
            struct pic *m = realloc(pics, (size_t)room * sizeof *m);
            if (!m)
                return -1;
            pics = m, rpics = room;
        }
        p = &pics[npics++];
        snprintf(p->name, sizeof p->name, "%s", name);
    }
    p->px = px, p->w = w, p->h = h;
    return 0;
}

/* ---- a value read: its words */

static const char *token(const char **p, size_t *n, int commas)  /* the next word (spaces, and commas if said,
                                                   between), or NULL at the end */
{
    const char *s = *p, *t;
    while (*s == ' ' || *s == '\t' || (commas && *s == ','))
        s++;
    if (!*s) {
        *p = s;
        return NULL;
    }
    for (t = s; *t && *t != ' ' && *t != '\t' && !(commas && *t == ','); t++)
        ;
    *n = (size_t)(t - s);
    *p = t;
    return s;
}

static int is(const char *t, size_t n, const char *word) { return strlen(word) == n && !strncmp(t, word, n); }

static int item_of(const char *const *items, const char *v)
{
    int i;
    for (i = 0; items[i]; i++)
        if (!strcmp(items[i], v))
            return i;
    return -1;
}

static int refuse_items(const char *what, const char *const *items)
{
    char t[120];
    int i, n = 0;
    for (i = 0; items[i] && n < (int)sizeof t - 1; i++)
        n += snprintf(t + n, sizeof t - (size_t)n, "%s%s", i ? ", " : "", items[i]);
    gui_res_why("%s is one of %s", what, t);
    return -1;
}

/* What a value is, read before it is put in a style (so that a refused one changes nothing). */
struct val {
    int font, face, step, px;           /* SP_FONT */
    int n;                              /* a choice's place; SP_CLEAR's 0 or 1 */
    unsigned char sides[4];             /* SP_PADDING, SP_MARGIN */
    const struct pic *pic[4];           /* SP_PICTURE (pic[0]: NULL none), SP_BPICS (normal ... off; NULL made from
                                           the normal) */
    unsigned colour;                    /* SP_COLOUR: a colour, a role's, or GFX_NONE */
};

static int size_of(const char *t, size_t n, struct val *x)     /* +1, -1, +2, 0; 16px */
{
    char b[16];
    long v;
    char *end;
    if (n >= sizeof b)
        goto bad;
    memcpy(b, t, n), b[n] = 0;
    if (n > 2 && !strcmp(b + n - 2, "px") && b[0] >= '0' && b[0] <= '9') {
        v = strtol(b, &end, 10);
        if (end != b + n - 2)
            goto bad;
        if (v < GUI_FONT_PX_MIN || v > GUI_FONT_PX_MAX) {
            gui_res_why("%s: pixels are %dpx to %dpx", b, GUI_FONT_PX_MIN, GUI_FONT_PX_MAX);
            return -1;
        }
        x->px = (int)v, x->step = 0;
        return 0;
    }
    if ((b[0] == '+' || b[0] == '-' || b[0] == '0') && n <= 2) {
        v = strtol(b, &end, 10);
        if (*end || (b[0] != '0' && n != 2) || (b[1] && (b[1] < '0' || b[1] > '9')))
            goto bad;
        if (v < -1 || v > 2) {
            gui_res_why("%s: a step is -1, +1 or +2 from the theme's size", b);
            return -1;
        }
        x->step = (int)v, x->px = 0;
        return 0;
    }
bad:
    gui_res_why("Not a size: a step (+1, -1, +2) or pixels (%dpx to %dpx)", GUI_FONT_PX_MIN, GUI_FONT_PX_MAX);
    return -1;
}

static int font_read(const char *v, struct val *x)
{
    const char *p = v, *t;
    size_t n = 0;
    int i;
    x->face = GUI_FONT_THEME, x->step = 0, x->px = 0;
    if (!(t = token(&p, &n, 0))) {              /* "": the theme's */
        x->font = 0;
        return 0;
    }
    if (is(t, n, "Scaled")) {
        if (!(t = token(&p, &n, 0)))
            goto face;
        for (i = 0; i < 3 && !is(t, n, FAMILIES[i]); i++)
            ;
        if (i == 3)
            goto face;
        x->face = GUI_FAMILY_SANS * (i + 1);
        t = token(&p, &n, 0);
        if (t && is(t, n, "Bold"))
            x->face |= GUI_FS_BOLD, t = token(&p, &n, 0);
        if (t && is(t, n, "Italic"))
            x->face |= GUI_FS_ITALIC, t = token(&p, &n, 0);
    } else {
        for (i = 0; i < 4 && !is(t, n, FACES[i]); i++)
            ;
        if (i < 4) {
            x->face = i - 1;
            t = token(&p, &n, 0);
        } else if (!(t[0] == '+' || t[0] == '-' || (t[0] >= '0' && t[0] <= '9'))) {
            goto face;                          /* (a size alone is the theme's face at it) */
        }
    }
    if (t && size_of(t, n, x) != 0)
        return -1;
    if (t && token(&p, &n, 0))
        goto face;
    x->font = x->face != GUI_FONT_THEME || x->step || x->px;
    return 0;
face:
    gui_res_why("Not a font: a face (Theme, Sans, Bold, Mono; Scaled Sans, Serif or Mono, then Bold, Italic) and a "
                "size (+1, -1, +2; %dpx to %dpx)", GUI_FONT_PX_MIN, GUI_FONT_PX_MAX);
    return -1;
}

static int sides_read(const char *v, struct val *x, const char *what)
{
    const char *p = v, *t;
    size_t n = 0, i;
    int k = 0, s[4] = { 0, 0, 0, 0 };
    while ((t = token(&p, &n, 1)) != NULL) {
        int d = 0;
        if (k == 4 || n > 3)
            goto bad;
        for (i = 0; i < n; i++) {
            if (t[i] < '0' || t[i] > '9')
                goto bad;
            d = d * 10 + (t[i] - '0');
        }
        if (d > 255)
            goto bad;
        s[k++] = d;
    }
    if (k == 0 && !v[0])                        /* ("": none) */
        s[0] = 0, k = 1;
    if (k == 1)
        s[1] = s[2] = s[3] = s[0];
    else if (k != 4)
        goto bad;
    for (k = 0; k < 4; k++)
        x->sides[k] = (unsigned char)s[k];
    return 0;
bad:
    gui_res_why("%s is one number or four (left, top, right, bottom), each 0 to 255", what);
    return -1;
}

static int pictures_read(const char *v, struct val *x, int most)
{
    const char *p = v, *t;
    size_t n = 0;
    int k = 0;
    memset(x->pic, 0, sizeof x->pic);
    while ((t = token(&p, &n, 0)) != NULL) {
        if (k == most) {
            gui_res_why("%s", most == 1 ? "One picture's name"
                                        : "At most four pictures: normal, pointed at, pressed, off");
            return -1;
        }
        if (k > 0 && n == 1 && t[0] == '-') {   /* (made from the normal one) */
            k++;
            continue;
        }
        if (!(x->pic[k] = pic_named(t, n))) {
            gui_res_why("No picture is named %.*s: the program names its pictures (gui_res_picture)",
                        (int)(n < 40 ? n : 40), t);
            return -1;
        }
        if (k && (x->pic[k]->w != x->pic[0]->w || x->pic[k]->h != x->pic[0]->h)) {
            gui_res_why("The button's pictures are one size: %s is %d by %d, %s %d by %d", x->pic[0]->name,
                        x->pic[0]->w, x->pic[0]->h, x->pic[k]->name, x->pic[k]->w, x->pic[k]->h);
            return -1;
        }
        k++;
    }
    return 0;
}

static int colour_read(const char *v, struct val *x)
{
    int i;
    if (!v[0]) {
        x->colour = GFX_NONE;
        return 0;
    }
    if (v[0] == '#' && strlen(v) == 7) {
        unsigned c = 0;
        for (i = 1; i < 7; i++) {
            int d = v[i] >= '0' && v[i] <= '9' ? v[i] - '0' : v[i] >= 'A' && v[i] <= 'F' ? v[i] - 'A' + 10
                    : v[i] >= 'a' && v[i] <= 'f' ? v[i] - 'a' + 10 : -1;
            if (d < 0)
                goto bad;
            c = c << 4 | (unsigned)d;
        }
        x->colour = c;
        return 0;
    }
    for (i = 0; i < GLOS_ROLES; i++)
        if (!strcmp(v, ROLES[i])) {
            x->colour = GUI_STYLE_ROLE(i);
            return 0;
        }
bad:
    gui_res_why("Not a colour: #RRGGBB (six hexadecimal digits) or a role's name (Face, FaceText, Field, Mark, "
                "Chosen ...)");
    return -1;
}

static int read_val(int i, const char *v, struct val *x)
{
    memset(x, 0, sizeof *x);
    switch (i) {
    case SP_FONT: return font_read(v, x);
    case SP_BORDER: return (x->n = item_of(BORDERS, v)) < 0 ? refuse_items("A border", BORDERS) : 0;
    case SP_PADDING: return sides_read(v, x, "Padding");
    case SP_MARGIN: return sides_read(v, x, "A margin");
    case SP_CLEAR:
        if (strcmp(v, "true") && strcmp(v, "false")) {
            gui_res_why("Transparent is true or false");
            return -1;
        }
        x->n = !strcmp(v, "true");
        return 0;
    case SP_PICTURE: return pictures_read(v, x, 1);
    case SP_LAYOUT: return (x->n = item_of(LAYOUTS, v)) < 0 ? refuse_items("A picture's layout", LAYOUTS) : 0;
    case SP_BEVEL: return (x->n = item_of(BEVELS, v)) < 0 ? refuse_items("A bevel", BEVELS) : 0;
    case SP_LOOK: return (x->n = item_of(LOOKS, v)) < 0 ? refuse_items("A button's look", LOOKS) : 0;
    case SP_SHAPE: return (x->n = item_of(SHAPES, v)) < 0 ? refuse_items("A shape", SHAPES) : 0;
    case SP_PLACE: return (x->n = item_of(PLACES, v)) < 0 ? refuse_items("A picture's place", PLACES) : 0;
    case SP_BPICS: return pictures_read(v, x, 4);
    }
    if (i >= SP_COLOUR && i < GUI_SP_COUNT)
        return colour_read(v, x);
    gui_res_why("A style section has no Style of its own");
    return -1;
}

/* x put in s (read_val's: right). */
static int put_val(struct gui_style *s, int i, const struct val *x)
{
    struct gui_style_parts p;
    gui_style_parts(s, &p);
    switch (i) {
    case SP_FONT: return gui_style_font_set(s, x->font ? x->face : GUI_FONT_THEME, x->step, x->px);
    case SP_BORDER: return gui_style_border(s, x->n);
    case SP_PADDING: return gui_style_padding(s, x->sides[0], x->sides[1], x->sides[2], x->sides[3]);
    case SP_MARGIN: return gui_style_margin(s, x->sides[0], x->sides[1], x->sides[2], x->sides[3]);
    case SP_CLEAR: return gui_style_transparent(s, x->n);
    case SP_PICTURE:
        if (!x->pic[0]) {
            gui_style_picture(s, NULL, 0, 0, 0);
            gui_style_layout_keep(s, p.layout);         /* (its layout kept for the next) */
            return 0;
        }
        return gui_style_picture(s, x->pic[0]->px, x->pic[0]->w, x->pic[0]->h, p.layout ? p.layout : GUI_PIC_TILE);
    case SP_LAYOUT:
        if (!p.pic) {
            gui_style_layout_keep(s, x->n + 1);
            return 0;
        }
        return gui_style_picture(s, p.pic, p.pw, p.ph, x->n + 1);
    case SP_BEVEL: return gui_style_bevel(s, x->n - 1);
    case SP_LOOK: return gui_style_button(s, x->n, p.shape, p.place);
    case SP_SHAPE: return gui_style_button(s, p.look, x->n, p.place);
    case SP_PLACE: return gui_style_button(s, p.look, p.shape, x->n);
    case SP_BPICS:
        if (!x->pic[0])
            return gui_style_button_pictures(s, NULL, NULL, NULL, NULL, 0, 0);
        return gui_style_button_pictures(s, x->pic[0]->px, x->pic[1] ? x->pic[1]->px : NULL,
                                         x->pic[2] ? x->pic[2]->px : NULL, x->pic[3] ? x->pic[3]->px : NULL,
                                         x->pic[0]->w, x->pic[0]->h);
    }
    return gui_style_colour(s, i - SP_COLOUR, x->colour);
}

/* ---- a style's property as text */

static int pics_text(char *o, int room, const unsigned *const px[4], int w, int h)
{
    int k, last = 0, n = 0;
    for (k = 0; k < 4; k++)
        if (px[k])
            last = k;
    o[0] = 0;
    for (k = 0; k <= last && px[0] && n < room; k++) {
        const char *nm = px[k] ? pic_name(px[k], w, h) : "-";
        if (!nm)                                /* (pixels with no name: gui_save leaves them out, saying so) */
            return snprintf(o, (size_t)room, "(unnamed)");
        n += snprintf(o + n, (size_t)(room - n), "%s%s", k ? " " : "", nm);
    }
    return n;
}

static int style_get(const struct gui_style *s, int i, char *o, int room)
{
    struct gui_style_parts p;
    const unsigned *one[4] = { NULL, NULL, NULL, NULL };
    int n;
    if (room < 1)
        return 0;
    gui_style_parts(s, &p);
    o[0] = 0;
    switch (i) {
    case SP_STYLE: return snprintf(o, (size_t)room, "%s", s && gui_style_name_of(s) ? gui_style_name_of(s) : "");
    case SP_FONT:
        if (!p.font)
            return 0;
        if (p.face >= GUI_FAMILY_SANS)
            n = snprintf(o, (size_t)room, "Scaled %s%s%s", FAMILIES[((p.face & 0x30) >> 4) - 1],
                         p.face & GUI_FS_BOLD ? " Bold" : "", p.face & GUI_FS_ITALIC ? " Italic" : "");
        else
            n = snprintf(o, (size_t)room, "%s", FACES[p.face + 1]);
        if (n < room && p.px)
            n += snprintf(o + n, (size_t)(room - n), " %dpx", p.px);
        else if (n < room && p.step)
            n += snprintf(o + n, (size_t)(room - n), " %+d", p.step);
        return n;
    case SP_BORDER: return snprintf(o, (size_t)room, "%s", BORDERS[p.border]);
    case SP_PADDING:
    case SP_MARGIN: {
        const unsigned char *d = i == SP_PADDING ? p.pad : p.margin;
        if (d[0] == d[1] && d[1] == d[2] && d[2] == d[3])
            return snprintf(o, (size_t)room, "%d", d[0]);
        return snprintf(o, (size_t)room, "%d %d %d %d", d[0], d[1], d[2], d[3]);
    }
    case SP_CLEAR: return snprintf(o, (size_t)room, "%s", p.clear ? "true" : "false");
    case SP_PICTURE:
        one[0] = p.pic;
        return pics_text(o, room, one, p.pw, p.ph);
    case SP_LAYOUT: return snprintf(o, (size_t)room, "%s", LAYOUTS[p.layout >= GUI_PIC_TILE ? p.layout - 1 : 0]);
    case SP_BEVEL: return snprintf(o, (size_t)room, "%s", BEVELS[p.bevel + 1]);
    case SP_LOOK: return snprintf(o, (size_t)room, "%s", LOOKS[p.look]);
    case SP_SHAPE: return snprintf(o, (size_t)room, "%s", SHAPES[p.shape]);
    case SP_PLACE: return snprintf(o, (size_t)room, "%s", PLACES[p.place]);
    case SP_BPICS: return pics_text(o, room, p.bpic, p.bpw, p.bph);
    }
    if (i < SP_COLOUR || i >= GUI_SP_COUNT || !(p.mask & 1u << (i - SP_COLOUR)))
        return 0;
    if ((p.colour[i - SP_COLOUR] & 0xFF000000u) == 0xFD000000u)
        return snprintf(o, (size_t)room, "%s", ROLES[p.colour[i - SP_COLOUR] & 0xFFu]);
    return snprintf(o, (size_t)room, "#%06X", p.colour[i - SP_COLOUR] & 0xFFFFFFu);
}

static int style_set_value(struct gui_style *s, int i, const char *v)
{
    struct val x;
    if (!s || read_val(i, v ? v : "", &x) != 0)
        return -1;
    return put_val(s, i, &x);
}

static const struct gui_wprop wprops[GUI_SP_COUNT];

static int style_find(const char *name)
{
    int i;
    for (i = 0; i < GUI_SP_COUNT; i++)
        if (!strcmp(wprops[i].name, name))
            return i;
    return -1;
}

/* ---- on a widget */

static struct gui_style *style_of(struct gui_widget *w) { return w->ext ? w->ext->style : NULL; }

static int no_memory(void)
{
    gui_res_why("No memory for a style");
    return -1;
}

/* Style: "" its own copy, unnamed (the look kept); a name the window has, that style shared; another name, its own
   copy named so (a section of the window's when it is written). */
static int style_set(struct gui_widget *w, const char *v)
{
    struct gui_style *s = style_of(w), *to;
    if (!v[0]) {
        if (!s || !gui_style_name_of(s))
            return 0;
        if (!(s = gui_style_own(w)))
            return no_memory();
        gui_style_name(s, NULL);
        return 0;
    }
    if (!gui_style_name_ok(v)) {
        gui_res_why("A style's name is a letter, then letters, digits and _ (31 at most)");
        return -1;
    }
    if (s && gui_style_name_of(s) && !strcmp(gui_style_name_of(s), v))
        return 0;
    if ((to = gui_style_named(w->win, v)) != NULL) {
        gui_set_style(w, to);
        return 0;
    }
    if (!(s = gui_style_own(w)))
        return no_memory();
    return gui_style_name(s, v);
}

/* (wget and wset kept out of line, and not cloned for each property: the 90 wrappers below are a call each. Inlined,
   gcc -O2 made each a copy of them: 26 KB in GUI.SHL, 29 KB in every static program with a resource.) */
#define ONCE __attribute__((noinline, noclone))

static ONCE int wget(struct gui_widget *w, int i, char *o, int room)
{
    return style_get(style_of(w), i, o, room);
}

/* Is x what w's style has (its text the same as x's would be: "#ff8000" is #FF8000)? Then setting it changes nothing:
   no style made for a default, no copy of a shared one. */
static int as_now(struct gui_widget *w, int i, const struct val *x)
{
    char now[160], then[160];
    struct gui_style *t = gui_style_make();
    if (!t)
        return 0;
    put_val(t, i, x);
    style_get(t, i, then, sizeof then);
    gui_style_unref(t);
    style_get(style_of(w), i, now, sizeof now);
    return !strcmp(now, then);
}

static ONCE int wset(struct gui_widget *w, int i, const char *v)
{
    struct val x;
    struct gui_style *s;
    if (i == SP_STYLE)
        return style_set(w, v);
    if (read_val(i, v, &x) != 0)
        return -1;
    if (as_now(w, i, &x))                       /* (nothing changed: no style made, none copied) */
        return 0;
    if (!(s = gui_style_own(w)))
        return no_memory();
    return put_val(s, i, &x);
}

#define W(i) static int g##i(struct gui_widget *w, char *o, int n) { return wget(w, i, o, n); } \
             static int s##i(struct gui_widget *w, const char *v) { return wset(w, i, v); }
W(0) W(1) W(2) W(3) W(4) W(5) W(6) W(7) W(8) W(9) W(10) W(11) W(12) W(13) W(14) W(15) W(16) W(17) W(18) W(19) W(20)
W(21) W(22) W(23) W(24) W(25) W(26) W(27) W(28) W(29) W(30) W(31) W(32) W(33) W(34) W(35) W(36) W(37) W(38) W(39)
W(40) W(41) W(42) W(43) W(44)
#define C(i, role) { "Colour." role, GUI_PK_COLOUR, "", g##i, s##i, NULL }

static const struct gui_wprop wprops[GUI_SP_COUNT] = {
    { "Style", GUI_PK_TEXT, "", g0, s0, NULL },
    { "Font", GUI_PK_FONT, "", g1, s1, NULL },
    { "Border", GUI_PK_CHOICE, "Theme", g2, s2, BORDERS },
    { "Padding", GUI_PK_TEXT, "0", g3, s3, NULL },
    { "Margin", GUI_PK_TEXT, "0", g4, s4, NULL },
    { "Transparent", GUI_PK_BOOL, "false", g5, s5, NULL },
    { "Picture", GUI_PK_PICTURE, "", g6, s6, NULL },
    { "PictureLayout", GUI_PK_CHOICE, "Tile", g7, s7, LAYOUTS },
    { "Bevel", GUI_PK_CHOICE, "Theme", g8, s8, BEVELS },
    { "ButtonLook", GUI_PK_CHOICE, "Theme", g9, s9, LOOKS },
    { "Shape", GUI_PK_CHOICE, "Rect", g10, s10, SHAPES },
    { "ButtonPlace", GUI_PK_CHOICE, "Beside", g11, s11, PLACES },
    { "ButtonPictures", GUI_PK_PICTURE, "", g12, s12, NULL },
    C(13, "Face"), C(14, "FaceText"), C(15, "Field"), C(16, "FieldText"), C(17, "Line"), C(18, "Dim"),
    C(19, "Shade"), C(20, "Dark"), C(21, "Mark"), C(22, "MarkText"), C(23, "Chosen"), C(24, "ChosenText"),
    C(25, "Link"), C(26, "Desk"), C(27, "Frame"), C(28, "Title"), C(29, "TitleText"), C(30, "TitleOff"),
    C(31, "TitleOffText"), C(32, "Close"), C(33, "Bar"), C(34, "BarText"), C(35, "BarOn"), C(36, "BarOnText"),
    C(37, "CodeKeyword"), C(38, "CodeString"), C(39, "CodeComment"), C(40, "CodeNumber"), C(41, "CodeType"),
    C(42, "CodeDirective"), C(43, "Error"), C(44, "Good"),
};

/* ---- a window's styles by name */

static struct gui_style *named_in(struct gui_widget *w, const char *name)
{
    struct gui_widget *c;
    struct gui_style *s = style_of(w);
    if (s && gui_style_name_of(s) && !strcmp(gui_style_name_of(s), name))
        return s;
    for (c = w->first; c; c = c->next)
        if ((s = named_in(c, name)) != NULL)
            return s;
    return NULL;
}

struct gui_style *gui_style_named(struct gui_window *win, const char *name)
{
    const struct gui_ext *e;
    int i;
    gui_res_styles();
    if (!win || !win->root || !name || !name[0])
        return NULL;
    for (e = win->root->ext, i = 0; e && i < e->nstyles; i++)
        if (gui_style_name_of(e->styles[i]) && !strcmp(gui_style_name_of(e->styles[i]), name))
            return e->styles[i];
    return named_in(win->root, name);
}

/* ---- put to use (gui.h's gui_res_styles): res.c, reswrite.c and resgrid.c reach this file through the pointer */

static const struct gui_res_style_ops ops = { wprops, style_find, style_get, style_set_value };

void gui_res_styles(void)
{
    gui_res_style_ops = &ops;
}
