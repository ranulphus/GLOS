/* Resource files written (toolkit 2, step C9; docs/v1/toolkit-2.md 8): gui_save, a window as the text gui_load_text
 * reads (res.c), each widget's properties that are not its class's defaults. A file of its own (the parity plan's S6),
 * so that a program that only reads resources (gui_ask's and Find's dialogs) doesn't link the writer.
 *
 * (S6) Styles: the window's style sections (its resource's, then, as they come, those its widgets have that are named
 * or that two or more share), each widget's own style lines, through gui_res_style_ops: a program that hasn't put the
 * style properties to use (gui_res_styles) has no style a resource gave it, and writes none. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "guiint.h"

/* ---- writing: each widget's class and the properties that are not its class's defaults */
struct wr {
    char *o;
    int n, room;
};

static void out(struct wr *x, const char *fmt, const char *a, const char *b, int depth)
{
    int k;
    for (k = 0; k < depth * 2 && x->n < x->room - 1; k++)
        x->o[x->n++] = ' ';
    if (x->n < x->room)
        x->n += snprintf(x->o + x->n, (size_t)(x->room - x->n), fmt, a, b);
    if (x->n > x->room - 1)
        x->n = x->room - 1;
}

static void quoted(char *dst, int room, const char *v, int kind)       /* (words bare: numbers, yes or no, a
                                                   choice's; (S6) a colour, a font, a picture quoted, as text is) */
{
    int n = 0;
    if (kind == GUI_PK_NUMBER || kind == GUI_PK_BOOL || kind == GUI_PK_CHOICE || kind == GUI_PK_COMMAND) {
        snprintf(dst, (size_t)room, "%s", v);
        return;
    }
    dst[n++] = '"';
    for (; *v && n < room - 3; v++) {
        if (*v == '"' || *v == '\\')
            dst[n++] = '\\';
        if (*v == '\n') {
            dst[n++] = '\\', dst[n++] = 'n';
            continue;
        }
        dst[n++] = *v;
    }
    dst[n++] = '"';
    dst[n] = 0;
}

static void props(struct wr *x, struct gui_widget *w, const struct gui_wclass *c, int depth)
{
    int i;
    char v[512], q[1100];
    for (i = 0; i < gui_wprop_plain(c); i++) { /* (the class's own and the common ones) */
        const struct gui_wprop *p = gui_wprop_at(c, i);
        if (!strcmp(p->name, "Name"))
            continue;                           /* (it is the object's name) */
        p->get(w, v, sizeof v);
        if (!strcmp(v, p->def))
            continue;
        quoted(q, sizeof q, v, p->kind);
        out(x, "%s = %s\n", p->name, q, depth);
    }
}

/* (S6) The styles written as sections: the window's own (its resource's sections), then, as they come, those of its
   widgets written that are named or that two or more of them share; each under a name that is its alone (a second
   style of one name: Name2; one unnamed: Style1 ...). The rest are each its widget's own lines. */
struct sect {
    const struct gui_style *s;
    int uses, listed;                   /* the widgets written that have it; the window's */
    char name[40];                      /* as written ("": not a section) */
};
struct sects {
    struct sect *v;
    int n, room;
};

static struct sect *sect_of(struct sects *ss, const struct gui_style *s)
{
    int i;
    for (i = 0; i < ss->n; i++)
        if (ss->v[i].s == s)
            return &ss->v[i];
    return NULL;
}

static struct sect *sect_add(struct sects *ss, const struct gui_style *s, int listed)
{
    struct sect *t = sect_of(ss, s);
    if (t || !s)
        return t;
    if (ss->n == ss->room) {
        int room = ss->room * 2 + 8;
        struct sect *v = realloc(ss->v, (size_t)room * sizeof *v);
        if (!v)
            return NULL;                        /* (no memory: its widgets' own lines) */
        ss->v = v, ss->room = room;
    }
    t = &ss->v[ss->n++];
    memset(t, 0, sizeof *t);
    t->s = s, t->listed = listed;
    return t;
}

static void sect_count(struct sects *ss, struct gui_widget *w)  /* w and what is in it, as object() writes them */
{
    const struct gui_wclass *c = gui_wclass_of(w);
    struct gui_widget *k, *in = w;
    struct sect *t;
    if (!c)
        return;
    if (w->ext && w->ext->style && (t = sect_add(ss, w->ext->style, 0)) != NULL)
        t->uses++;
    if (!strcmp(c->name, "Group"))
        in = w->first;
    for (k = in ? in->first : NULL; k; k = k->next)
        sect_count(ss, k);
}

static int sect_taken(const struct sects *ss, const char *name, int but)
{
    int i;
    for (i = 0; i < ss->n; i++)
        if (i != but && !strcmp(ss->v[i].name, name))
            return 1;
    return 0;
}

static void sect_names(struct sects *ss)
{
    int i, k, n = 0;
    for (i = 0; i < ss->n; i++) {               /* named: their names, made the first's alone */
        const char *nm = gui_style_name_of(ss->v[i].s);
        if (!nm)
            continue;
        snprintf(ss->v[i].name, sizeof ss->v[i].name, "%s", nm);
        for (k = 2; sect_taken(ss, ss->v[i].name, i); k++)
            snprintf(ss->v[i].name, sizeof ss->v[i].name, "%.27s%d", nm, k % 1000);
    }
    for (i = 0; i < ss->n; i++) {               /* shared, or the window's, with no name: Style1 ... */
        struct sect *t = &ss->v[i];
        if (t->name[0] || (t->uses < 2 && !t->listed))
            continue;
        do
            snprintf(t->name, sizeof t->name, "Style%d", ++n);
        while (sect_taken(ss, t->name, i));
    }
}

/* s's lines: each of its properties that isn't the default (a picture with no name: a comment saying so). */
static void style_lines(struct wr *x, const struct gui_style *s, int depth)
{
    char v[512], q[1100];
    int i;
    for (i = GUI_SP_STYLE + 1; i < GUI_SP_COUNT && gui_res_style_ops; i++) {
        const struct gui_wprop *p = &gui_res_style_ops->props[i];
        gui_res_style_ops->get(s, i, v, sizeof v);
        if (!strcmp(v, p->def))
            continue;
        if (v[0] == '(') {
            out(x, "# %s: %s\n", p->name, "the program's pixels, given no name (gui_res_picture): left out", depth);
            continue;
        }
        quoted(q, sizeof q, v, p->kind);
        out(x, "%s = %s\n", p->name, q, depth);
    }
}

static void widget_style(struct wr *x, struct gui_widget *w, int depth, struct sects *ss)
{
    const struct gui_style *s = w->ext ? w->ext->style : NULL;
    const struct sect *t = s ? sect_of(ss, s) : NULL;
    char q[80];
    if (!gui_res_style_ops)                     /* (none put to use: no style a resource could have written) */
        return;
    if (t && t->name[0]) {                      /* a section's: named */
        quoted(q, sizeof q, t->name, GUI_PK_TEXT);
        out(x, "Style = %s\n%s", q, "", depth);
    } else if (s) {
        style_lines(x, s, depth);
    }
}

static int word_ok(const char *s)               /* a name the reader takes back (word()'s: 63 at most) */
{
    int n;
    for (n = 0; s && s[n]; n++)
        if (n == 63 || !(s[n] == '_' || s[n] == '.' || s[n] == '-' || (s[n] >= '0' && s[n] <= '9')
                         || (s[n] >= 'a' && s[n] <= 'z') || (s[n] >= 'A' && s[n] <= 'Z')))
            return 0;
    return n > 0;
}

static void object(struct wr *x, struct gui_widget *w, int depth, int *anon, struct sects *ss)
{
    const struct gui_wclass *c = gui_wclass_of(w);
    struct gui_widget *k, *in = w;
    char name[32];
    int named = word_ok(w->name);               /* (S6: a name with a space in it, the app's or Name = "a b", isn't
                                                   one the reader takes back: one of the writer's in its place) */
    if (!c)
        return;
    if (!named)
        snprintf(name, sizeof name, "%s%d", c->name, ++*anon);
    out(x, "object %s: %s\n", named ? w->name : name, c->name, depth);
    props(x, w, c, depth + 1);
    widget_style(x, w, depth + 1, ss);
    if (!strcmp(c->name, "Group"))              /* (its widgets are its inner box's) */
        in = w->first;
    for (k = in ? in->first : NULL; k; k = k->next)
        object(x, k, depth + 1, anon, ss);
    out(x, "end\n%s%s", "", "", depth);
}

int gui_save(struct gui_window *win, char *o, int room)
{
    struct wr x;
    struct gui_widget *k;
    struct gui_box *rb = (struct gui_box *)win->root;
    struct sects ss;
    struct sect *t;
    char q[200];
    int anon = 0, i;
    x.o = o, x.n = 0, x.room = room;
    if (room > 0)
        o[0] = 0;
    out(&x, "object %s: %s\n", word_ok(win->root->name) ? win->root->name : "Window1",
        win->flags & GUI_W_DIALOG ? "Dialog" : "Window", 0);
    quoted(q, sizeof q, win->gw.title, GUI_PK_TEXT);
    out(&x, "Title = %s\n%s", q, "", 1);
    if (!(win->flags & GUI_W_DIALOG)) {
        char a[16], b[16];
        snprintf(a, sizeof a, "%d", win->w), snprintf(b, sizeof b, "%d", win->h);
        out(&x, "Width = %s\n%s", a, "", 1);
        out(&x, "Height = %s\n%s", b, "", 1);
    }
    if (rb->gap || rb->pad) {                   /* (a window's root box has none of its own) */
        char a[16], b[16];
        snprintf(a, sizeof a, "%d", rb->gap), snprintf(b, sizeof b, "%d", rb->pad);
        out(&x, "Gap = %s\n%s", a, "", 1);
        out(&x, "Pad = %s\n%s", b, "", 1);
    }
    memset(&ss, 0, sizeof ss);                  /* (S6) the styles: the window's sections, then its widgets' */
    for (i = 0; gui_res_style_ops && win->root->ext && i < win->root->ext->nstyles; i++)
        sect_add(&ss, win->root->ext->styles[i], 1);
    if (gui_res_style_ops && win->root->ext && win->root->ext->style
        && (t = sect_add(&ss, win->root->ext->style, 0)) != NULL)
        t->uses++;
    for (k = win->root->first; gui_res_style_ops && k; k = k->next)
        sect_count(&ss, k);
    sect_names(&ss);
    for (i = 0; i < ss.n; i++)
        if (ss.v[i].name[0]) {
            out(&x, "style %s\n%s", ss.v[i].name, "", 1);
            style_lines(&x, ss.v[i].s, 2);
            out(&x, "end\n%s%s", "", "", 1);
        }
    widget_style(&x, win->root, 1, &ss);        /* (its root's: what is in it inherits its font and face) */
    for (k = win->root->first; k; k = k->next)
        object(&x, k, 1, &anon, &ss);
    out(&x, "end\n%s%s", "", "", 0);
    free(ss.v);
    return x.n;
}
