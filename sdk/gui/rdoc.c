/* The rich-text view's document (toolkit 2, step C8; docs/v1/toolkit-2.md, Widgets): Help's pages, the Web
 * browser's, the Chat's lines, the IDE's conversation. Split from rich.c (the parity plan's step R3).
 *
 * A document (struct gui_rdoc) is a list of blocks: paragraphs, three levels of heading, items of bulleted and
 * numbered lists (nested by depth), quotes, code, rules, the rows of simple tables, pictures, and blocks that open
 * and close (their summary shown, what they hold below it while open). A block's text is runs, each with a style
 * (bold, italic, code, a link to somewhere). Markdown (sdk/gui/markdown.c) and the app build documents; the view
 * keeps the one it is given.
 *
 * (R3) Each change marks the blocks it changed (or the count taken from the start), which the view reads at
 * gui_richview_changed and lays out again alone: a line added to a chat lays out that line, not the chat. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "richint.h"

/* ---- what changed */
void rdoc_mark(struct gui_rdoc *d, int i)
{
    if (i < 0 || i >= d->n)
        return;
    d->b[i].changed = 1;
    if (d->lo >= d->hi)
        d->lo = i, d->hi = i + 1;
    else if (i < d->lo)
        d->lo = i;
    else if (i >= d->hi)
        d->hi = i + 1;
}

void rdoc_mark_held(struct gui_rdoc *d, int i) /* (what a block holds follows it: the blocks added while it was open) */
{
    int k, p;
    rdoc_mark(d, i);
    for (k = i + 1; k < d->n; k++) {
        for (p = d->b[k].parent; p >= 0 && p != i; p = d->b[p].parent)
            ;
        if (p != i)
            break;
        rdoc_mark(d, k);
    }
}

/* ---- the document */
struct gui_rdoc *gui_rdoc_new(void)
{
    struct gui_rdoc *d = calloc(1, sizeof *d);
    if (d)
        d->in = -1, d->rgb = GFX_NONE;
    return d;
}

void gui_rdoc_free(struct gui_rdoc *d)
{
    int i, k;
    if (!d)
        return;
    for (i = 0; i < d->n; i++) {
        for (k = 0; k < d->b[i].nrun; k++)
            free(d->b[i].run[k].text), free(d->b[i].run[k].link);
        free(d->b[i].run);
    }
    free(d->b);
    free(d);
}

int gui_rdoc_blocks(const struct gui_rdoc *d) { return d ? d->n : 0; }

/* Block i as a line, for tests: its kind, depth and number, then its runs, each marked by its style (*bold*,
   /italic/, `code`, ~struck~, [text](link), | between cells). Its length. */
int gui_rdoc_describe(const struct gui_rdoc *d, int i, char *out, int room)
{
    static const char *const kinds[] = { "P", "H1", "H2", "H3", "BULLET", "NUMBER", "QUOTE", "CODE", "RULE", "ROW",
                                         "IMAGE", "DETAILS" };
    const struct rblock *b;
    int n, r, k;
    if (!d || i < 0 || i >= d->n || room < 1)
        return -1;
    b = &d->b[i];
    n = snprintf(out, (size_t)room, "%s", b->kind >= 0 && b->kind < 12 ? kinds[b->kind] : "?");
    if (b->depth && n < room)
        n += snprintf(out + n, (size_t)(room - n), " d%d", b->depth);
    if (b->kind == GUI_RB_NUMBER && n < room)
        n += snprintf(out + n, (size_t)(room - n), " %d.", b->number);
    if (b->parent >= 0 && n < room)
        n += snprintf(out + n, (size_t)(room - n), " in%d", b->parent);
    if (b->kind == GUI_RB_DETAILS && n < room)
        n += snprintf(out + n, (size_t)(room - n), b->open ? " open" : " shut");
    if (n < room)
        n += snprintf(out + n, (size_t)(room - n), ":");
    for (r = 0; r < b->nrun && n < room - 1; r++) {
        const struct rrun *rr = &b->run[r];
        const char *pre = rr->style & GUI_RS_CELL ? " |" : rr->link ? "[" : rr->style & GUI_RS_CODE ? "`"
                          : rr->style & GUI_RS_BOLD ? "*" : rr->style & GUI_RS_ITALIC ? "/" : rr->style & GUI_RS_STRIKE
                          ? "~" : "";
        const char *post = rr->style & GUI_RS_CELL ? "" : rr->link ? "]" : pre;
        n += snprintf(out + n, (size_t)(room - n), " %s", pre);
        for (k = 0; k < rr->len && n < room - 1; k++)
            out[n++] = rr->text[k] == '\n' ? '|' : rr->text[k];
        if (n < room - 1)
            n += snprintf(out + n, (size_t)(room - n), "%s", post);
        if (rr->link && n < room - 1)
            n += snprintf(out + n, (size_t)(room - n), "(%s)", rr->link);
    }
    out[n < room ? n : room - 1] = 0;
    return n;
}

static struct rblock *last(struct gui_rdoc *d) { return d->n ? &d->b[d->n - 1] : NULL; }

void gui_rdoc_block(struct gui_rdoc *d, int kind, int depth)
{
    struct rblock *b, *prev;
    if (d->n == d->room) {
        int room = d->room * 2 + 16;
        struct rblock *nb = realloc(d->b, (size_t)room * sizeof *nb);
        if (!nb)
            return;
        d->b = nb, d->room = room;
    }
    prev = last(d);                             /* (R3: after the realloc, which may move it: AddressSanitizer) */
    b = &d->b[d->n++];
    memset(b, 0, sizeof *b);
    b->kind = kind, b->depth = depth < 0 ? 0 : depth > 7 ? 7 : depth;
    b->parent = d->in;
    if (kind == GUI_RB_NUMBER) {               /* (numbered from 1, again after anything but deeper items) */
        if (!prev || !(prev->kind == GUI_RB_NUMBER || (prev->kind == GUI_RB_BULLET) || prev->depth > b->depth))
            memset(d->numbers, 0, sizeof d->numbers);
        else if (prev->depth < b->depth)
            d->numbers[b->depth] = 0;
        b->number = ++d->numbers[b->depth];
    }
    if (kind == GUI_RB_ROW)
        b->table = prev && prev->kind == GUI_RB_ROW ? prev->table : ++d->tables;
    rdoc_mark(d, d->n - 1);
}

void gui_rdoc_text(struct gui_rdoc *d, const char *text, int n, unsigned style, const char *link)
{
    struct rblock *b = last(d);
    struct rrun *r;
    if (!b)
        gui_rdoc_block(d, GUI_RB_PARA, 0), b = last(d);
    if (!b || !text)
        return;
    rdoc_mark(d, d->n - 1);
    n = n < 0 ? (int)strlen(text) : n;
    if (b->nrun && !link && !b->run[b->nrun - 1].link && b->run[b->nrun - 1].style == style && !(style & GUI_RS_CELL)
        && b->run[b->nrun - 1].rgb == d->rgb) {
        r = &b->run[b->nrun - 1];               /* (more of the same style: one run) */
        char *t = realloc(r->text, (size_t)(r->len + n + 1));
        if (!t)
            return;
        memcpy(t + r->len, text, (size_t)n), t[r->len + n] = 0;
        r->text = t, r->len += n;
        return;
    }
    if (b->nrun == b->room) {
        int room = b->room * 2 + 4;
        struct rrun *nr = realloc(b->run, (size_t)room * sizeof *nr);
        if (!nr)
            return;
        b->run = nr, b->room = room;
    }
    r = &b->run[b->nrun++];
    r->text = malloc((size_t)n + 1);
    if (r->text)
        memcpy(r->text, text, (size_t)n), r->text[n] = 0;
    r->len = r->text ? n : 0;
    r->style = style;
    r->link = link ? strdup(link) : NULL;
    r->rgb = d->rgb;
}

void gui_rdoc_colour(struct gui_rdoc *d, unsigned rgb) { d->rgb = rgb; }      /* the text added next (GFX_NONE: as
                                                   its style has it) */

void gui_rdoc_cell(struct gui_rdoc *d)          /* (a row) the next cell begins */
{
    gui_rdoc_text(d, "", 0, GUI_RS_CELL, NULL);
}

void gui_rdoc_image(struct gui_rdoc *d, const unsigned *px, int w, int h, const char *alt)
{
    struct rblock *b;
    gui_rdoc_block(d, GUI_RB_IMAGE, 0);
    b = last(d);
    if (!b)
        return;
    b->px = px, b->iw = w, b->ih = h;
    if (alt)
        gui_rdoc_text(d, alt, -1, 0, NULL);
}

void gui_rdoc_details(struct gui_rdoc *d, int open)
{
    gui_rdoc_block(d, GUI_RB_DETAILS, 0);
    if (last(d))
        last(d)->open = open != 0;
    d->in = d->n - 1;
}

void gui_rdoc_end_details(struct gui_rdoc *d)
{
    if (d->in >= 0)
        d->in = d->b[d->in].parent;
}

int gui_rdoc_last_empty(const struct gui_rdoc *d)      /* (markdown.c) the last block a paragraph with no text */
{
    int k;
    if (!d || !d->n || d->b[d->n - 1].kind != GUI_RB_PARA)
        return 0;
    for (k = 0; k < d->b[d->n - 1].nrun; k++)
        if (d->b[d->n - 1].run[k].len)
            return 0;
    return 1;
}

void gui_rdoc_drop_last(struct gui_rdoc *d)    /* (markdown.c: a table's head made again) the last block goes */
{
    struct rblock *b = last(d);
    int k;
    if (!b)
        return;
    for (k = 0; k < b->nrun; k++)
        free(b->run[k].text), free(b->run[k].link);
    free(b->run);
    d->n--;
    if (d->in >= d->n)                          /* (R3: an open block dropped is open no more: the blocks added next
                                                   aren't in it, nor in themselves, which looped hidden() and the
                                                   layout's indent) */
        d->in = d->in == d->n ? b->parent : -1;
    if (d->hi > d->n)
        d->hi = d->n;
    rdoc_mark(d, d->n - 1);                     /* (a table's last row gone: the rows before it measured again) */
}

void gui_rdoc_drop_first(struct gui_rdoc *d, int n)    /* (the chat view's limit) the first n blocks go */
{
    int i, k;
    n = n > d->n ? d->n : n;
    if (n <= 0)
        return;
    for (i = 0; i < n; i++) {
        for (k = 0; k < d->b[i].nrun; k++)
            free(d->b[i].run[k].text), free(d->b[i].run[k].link);
        free(d->b[i].run);
    }
    memmove(d->b, d->b + n, (size_t)(d->n - n) * sizeof *d->b);
    d->n -= n;
    d->dropped += n;
    d->lo = d->lo > n ? d->lo - n : 0, d->hi = d->hi > n ? d->hi - n : 0;
    for (i = 0; i < d->n; i++) {                /* (out of what held it, or held in what is: shown or hidden by what is
                                                   left, and less indented; its parents' numbers not yet changed) */
        for (k = d->b[i].parent; k >= n; k = d->b[k - n].parent)
            ;
        if (k >= 0)
            rdoc_mark(d, i);
    }
    for (i = 0; i < d->n; i++)
        d->b[i].parent = d->b[i].parent >= n ? d->b[i].parent - n : -1;
    d->in = d->in >= n ? d->in - n : -1;
    if (d->n && d->b[0].kind == GUI_RB_ROW)
        rdoc_mark(d, 0);                        /* (a table's first rows gone: the rest measured again) */
}
