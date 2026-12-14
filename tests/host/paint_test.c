/* PAINT's picture and tools (apps/paint/paintdoc.c) on the host: each tool on a small picture, which is then
   written out as text ('.' paper, '#' the first colour, 'o' the second, '?' anything else) and compared with
   what it should be; a flood's count; steps undone and done again; layers one over another. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../apps/paint/paintdoc.h"

#define PAPER 0xFFFFFFu
#define INK 0x000000u
#define RED 0xFF0000u

static int bad;

static void show(const struct pd_doc *d, char *out)
{
    int x, y;
    for (y = 0; y < d->h; y++) {
        for (x = 0; x < d->w; x++) {
            unsigned c = pd_get(d, x, y);
            *out++ = c == PAPER ? '.' : c == INK ? '#' : c == RED ? 'o' : '?';
        }
        *out++ = '\n';
    }
    *out = 0;
}

static void check(const char *name, struct pd_doc *d, const char *want)
{
    char got[4096];
    pd_flatten(d, 0, 0, d->w, d->h);
    show(d, got);
    if (strcmp(got, want)) {
        printf("paint_test: %s:\n%swanted:\n%s", name, got, want);
        bad++;
    }
}

static unsigned at(struct pd_doc *d, int x, int y)     /* what shows there, made again first */
{
    pd_flatten(d, 0, 0, d->w, d->h);
    return pd_get(d, x, y);
}

static void is(const char *name, long got, long want)
{
    if (got != want) {
        printf("paint_test: %s: %ld, wanted %ld\n", name, got, want);
        bad++;
    }
}

int main(void)
{
    struct pd_doc *d;
    unsigned *before;
    struct pd_step *s;

    d = pd_new(8, 5, PAPER);                    /* dots: one pixel, and tips two, three and four wide */
    pd_dot(d, 0, 0, INK, 1);
    pd_dot(d, 3, 1, INK, 2);
    pd_dot(d, 6, 3, INK, 3);
    check("dots", d,
          "#.##....\n"
          "..##....\n"
          "......#.\n"
          ".....###\n"
          "......#.\n");
    is("dots changed x0", d->x0, 0);
    is("dots changed x1", d->x1, 8);
    is("dots changed y1", d->y1, 5);
    pd_free(d);

    {                                           /* a shape stamped from its picture (text's way), clipped */
        static const unsigned char m[3 * 4] = { 1, 0, 1, 1,  0, 9, 0, 0,  1, 1, 1, 0 };
        d = pd_new(6, 4, PAPER);
        pd_clean(d);
        pd_stamp(d, m, 4, 3, 1, 0, INK);
        pd_stamp(d, m, 4, 3, 4, 2, INK);
        check("a stamp, and one cut by the edges", d,
              ".#.##.\n"
              "..#...\n"
              ".####.\n"
              ".....#\n");
        is("the stamps changed x0", d->x0, 1);
        is("the stamps changed y1", d->y1, 4);
        pd_free(d);
    }

    /* Effects: each pixel from its neighbours as they were. */
    d = pd_new(3, 3, 0xFFFFFF);                 /* blur: a black middle is shared out; what is outside counts as the
                                                   pixel itself, so the corners come to the same */
    pd_dot(d, 1, 1, 0x000000, 1);
    is("blur", pd_effect(d, PD_BLUR, 1, 0, 0, 3, 3), 0);
    pd_flatten(d, 0, 0, 3, 3);
    is("blur: the middle", (long)pd_get(d, 1, 1), 0xE3E3E3);
    is("blur: a corner", (long)pd_get(d, 0, 0), 0xE3E3E3);
    pd_free(d);
    d = pd_new(4, 3, 0x406080);                 /* a plain picture: sharpened it is itself, embossed grey, no edges */
    pd_effect(d, PD_SHARPEN, 0, 0, 0, 4, 3);
    pd_flatten(d, 0, 0, 4, 3);
    is("sharpen: plain stays", (long)pd_get(d, 2, 1), 0x406080);
    pd_effect(d, PD_EMBOSS, 0, 0, 0, 4, 3);
    pd_flatten(d, 0, 0, 4, 3);
    is("emboss: plain is grey", (long)pd_get(d, 2, 1), 0x808080);
    pd_effect(d, PD_EDGES, 0, -5, -5, 99, 99);  /* (a rectangle bigger than the picture: clipped) */
    pd_flatten(d, 0, 0, 4, 3);
    is("edges: none in a plain picture", (long)pd_get(d, 0, 0), 0x000000);
    pd_free(d);
    d = pd_new(4, 2, 0x000000);                 /* edges: bright where black meets white, dark away from it */
    pd_rect(d, 2, 0, 3, 1, 0xFFFFFF, 0, 0xFFFFFF);
    pd_effect(d, PD_EDGES, 0, 0, 0, 4, 2);
    pd_flatten(d, 0, 0, 4, 2);
    is("edges: at the step", (long)pd_get(d, 1, 0), 0xFFFFFF);
    is("edges: away from it", (long)pd_get(d, 0, 0), 0x000000);
    pd_free(d);
    d = pd_new(4, 2, 0x202020);                 /* pixelate: a block's mean; a block that is one colour stays */
    pd_dot(d, 0, 0, 0xFFFFFF, 1);
    pd_dot(d, 1, 1, 0xFFFFFF, 1);
    pd_dot(d, 1, 0, 0x000000, 1);
    pd_dot(d, 0, 1, 0x000000, 1);
    pd_effect(d, PD_PIXELATE, 2, 0, 0, 4, 2);
    pd_flatten(d, 0, 0, 4, 2);
    is("pixelate: a block's mean", (long)pd_get(d, 1, 0), 0x808080);
    is("pixelate: a plain block", (long)pd_get(d, 3, 1), 0x202020);
    is("the effects changed x1", d->x1, 4);
    pd_layer_add(d);                            /* a clear layer over it: nothing of it is changed, nor shows */
    pd_effect(d, PD_BLUR, 3, 0, 0, 4, 2);
    pd_effect(d, PD_EMBOSS, 0, 0, 0, 4, 2);
    pd_flatten(d, 0, 0, 4, 2);
    is("effects leave clear pixels clear", (long)pd_get(d, 1, 0), 0x808080);
    pd_free(d);

    d = pd_new(9, 9, PAPER);
    pd_dot(d, 4, 4, INK, 5);
    check("a tip five wide", d,
          ".........\n"
          ".........\n"
          "...###...\n"
          "..#####..\n"
          "..#####..\n"
          "..#####..\n"
          "...###...\n"
          ".........\n"
          ".........\n");
    pd_free(d);

    d = pd_new(8, 6, PAPER);                    /* lines: level, upright, slanting both ways, off the picture */
    pd_line(d, 0, 0, 7, 0, INK, 1);
    pd_line(d, 0, 2, 0, 5, INK, 1);
    pd_line(d, 2, 2, 5, 5, RED, 1);
    pd_line(d, 7, 2, 4, 5, INK, 1);
    pd_line(d, -5, -5, -1, -1, RED, 1);
    pd_line(d, 6, 5, 20, 5, RED, 1);
    check("lines", d,
          "########\n"
          "........\n"
          "#.o....#\n"
          "#..o..#.\n"
          "#...o#..\n"
          "#...#ooo\n");
    pd_free(d);

    d = pd_new(8, 4, PAPER);
    pd_line(d, 1, 1, 6, 2, INK, 1);
    check("a shallow line", d,
          "........\n"
          ".###....\n"
          "....###.\n"
          "........\n");
    pd_free(d);

    d = pd_new(10, 7, PAPER);                   /* rectangles: an outline, a thick one filled, corners the other way */
    pd_rect(d, 0, 0, 3, 2, INK, 1, PD_NONE);
    pd_rect(d, 9, 6, 4, 1, INK, 2, RED);
    check("rectangles", d,
          "####......\n"
          "#..#######\n"
          "##########\n"
          "....##oo##\n"
          "....##oo##\n"
          "....######\n"
          "....######\n");
    pd_free(d);

    d = pd_new(6, 4, PAPER);
    pd_rect(d, 1, 1, 4, 2, INK, 0, RED);
    check("a rectangle filled, no outline", d,
          "......\n"
          ".oooo.\n"
          ".oooo.\n"
          "......\n");
    pd_free(d);

    d = pd_new(11, 7, PAPER);                   /* ellipses */
    pd_ellipse(d, 0, 0, 10, 6, INK, 1, PD_NONE);
    check("an ellipse", d,
          "...#####...\n"
          ".##.....##.\n"
          "#.........#\n"
          "#.........#\n"
          "#.........#\n"
          ".##.....##.\n"
          "...#####...\n");
    pd_free(d);

    d = pd_new(9, 9, PAPER);
    pd_ellipse(d, 8, 8, 0, 0, INK, 2, RED);
    check("a circle, a thick outline, filled", d,
          "..#####..\n"
          ".#######.\n"
          "###ooo###\n"
          "##ooooo##\n"
          "##ooooo##\n"
          "##ooooo##\n"
          "###ooo###\n"
          ".#######.\n"
          "..#####..\n");
    pd_free(d);

    d = pd_new(8, 6, PAPER);                    /* floods: inside a rectangle, then the paper round it */
    pd_rect(d, 1, 1, 6, 4, INK, 1, PD_NONE);
    pd_clean(d);
    is("a flood's pixels", pd_fill(d, 3, 3, RED, 0), 8);
    is("the flood changed x0", d->x0, 2);
    is("the flood changed x1", d->x1, 6);
    check("a flood inside", d,
          "........\n"
          ".######.\n"
          ".#oooo#.\n"
          ".#oooo#.\n"
          ".######.\n"
          "........\n");
    is("the same colour again", pd_fill(d, 3, 3, RED, 0), 8);
    is("the paper round it", pd_fill(d, 0, 0, INK, 0), 48 - 24);
    is("outside the picture", pd_fill(d, 9, 9, INK, 0), 0);
    check("a flood outside", d,
          "########\n"
          "########\n"
          "##oooo##\n"
          "##oooo##\n"
          "########\n"
          "########\n");
    pd_free(d);

    d = pd_new(6, 3, PAPER);                    /* a flood round corners, and one with a tolerance */
    pd_line(d, 1, 0, 1, 1, INK, 1);
    pd_line(d, 3, 2, 3, 1, INK, 1);
    pd_line(d, 5, 0, 5, 1, INK, 1);
    is("round corners", pd_fill(d, 0, 0, RED, 0), 12);
    check("a flood round corners", d,
          "o#ooo#\n"
          "o#o#o#\n"
          "ooo#oo\n");
    pd_free(d);
    d = pd_new(4, 1, PAPER);
    pd_dot(d, 1, 0, 0xFFFFF0u, 1);
    pd_dot(d, 2, 0, 0xFFFFC0u, 1);
    is("no tolerance", pd_fill(d, 0, 0, RED, 0), 1);
    is("a tolerance of 16", pd_fill(d, 3, 0, INK, 16), 1);
    pd_free(d);
    d = pd_new(4, 1, PAPER);
    pd_dot(d, 1, 0, 0xFFFFF0u, 1);
    pd_dot(d, 2, 0, 0xFFFFC0u, 1);
    is("within the tolerance", pd_fill(d, 0, 0, RED, 16), 2);
    pd_free(d);

    d = pd_new(6, 4, PAPER);                    /* a step: undone, done again; a shape dragged out anew */
    before = pd_before(d);
    pd_clean(d);
    pd_rect(d, 1, 1, 3, 2, INK, 1, PD_NONE);
    s = pd_step(d, before);
    is("a step", s != NULL, 1);
    is("its place", s ? s->x * 100 + s->y * 10 + s->w : -1, 113);
    pd_apply(d, s, 0);
    check("undone", d,
          "......\n"
          "......\n"
          "......\n"
          "......\n");
    pd_apply(d, s, 1);
    check("done again", d,
          "......\n"
          ".###..\n"
          ".###..\n"
          "......\n");
    pd_step_free(s);
    before = pd_before(d);
    pd_clean(d);
    pd_line(d, 0, 0, 5, 0, RED, 1);
    pd_restore(d, before);
    pd_line(d, 0, 3, 5, 3, RED, 1);
    check("a shape drawn anew", d,
          "......\n"
          ".###..\n"
          ".###..\n"
          "oooooo\n");
    s = pd_step(d, before);
    is("its step is the last shape's", s ? s->y * 10 + s->h : -1, 31);
    pd_step_free(s);
    is("nothing changed, no step", pd_step(d, (pd_clean(d), pd_before(d))) == NULL, 1);
    pd_free(d);

    {                                           /* a picture read: its pixels are the one layer's, opaque */
        unsigned *px = malloc(4 * sizeof *px);
        px[0] = INK, px[1] = RED, px[2] = PAPER, px[3] = INK;
        d = pd_from(px, 2, 2);
        check("a picture read", d,
              "#o\n"
              ".#\n");
        is("its layer is opaque", d->layer[0].px[1] >> 24, 255);
        d->layer[0].px[2] = 0;                  /* clear: the chequered ground shows (white, at the corner) */
        pd_flatten(d, 0, 0, 2, 2);
        is("clear shows the ground", (long)pd_get(d, 0, 1), 0xFFFFFF);
        pd_free(d);
    }

    d = pd_new(3, 2, PAPER);                    /* the whole picture turned and flipped */
    pd_dot(d, 0, 0, INK, 1);
    pd_dot(d, 2, 0, RED, 1);
    pd_dot(d, 2, 1, RED, 1);
    check("before turning", d,
          "#.o\n"
          "..o\n");
    is("turned right", pd_turn(d, PD_RIGHT), 0);
    is("its size", d->w * 10 + d->h, 23);
    check("a quarter right", d,
          ".#\n"
          "..\n"
          "oo\n");
    is("and back", pd_turn(d, pd_turn_back(PD_RIGHT)), 0);
    check("back again", d,
          "#.o\n"
          "..o\n");
    pd_turn(d, PD_LEFT);
    check("a quarter left", d,
          "oo\n"
          "..\n"
          "#.\n");
    pd_turn(d, PD_RIGHT);
    pd_turn(d, PD_ACROSS);
    check("flipped across", d,
          "o.#\n"
          "o..\n");
    pd_turn(d, PD_OVER);
    check("and over", d,
          "o..\n"
          "o.#\n");
    is("no such turn", pd_turn(d, 9), -1);
    pd_free(d);

    {                                           /* the whole picture another size, and kept for undoing that */
        struct pd_kept *k;
        d = pd_new(2, 2, PAPER);
        pd_dot(d, 0, 0, INK, 1);
        pd_dot(d, 1, 1, RED, 1);
        k = pd_keep(d);
        is("resized", pd_resize(d, 4, 4, 0), 0);
        check("twice as large, by the nearest", d,
              "##..\n"
              "##..\n"
              "..oo\n"
              "..oo\n");
        is("kept, and changed over", k && pd_swap(d, k) == 0, 1);
        check("as it was", d,
              "#.\n"
              ".o\n");
        is("and over again", pd_swap(d, k), 0);
        is("its size again", d->w * 10 + d->h, 44);
        pd_kept_free(k);
        is("made smaller", pd_resize(d, 2, 2, 0), 0);
        check("half as large", d,
              "#.\n"
              ".o\n");
        pd_free(d);
        d = pd_new(2, 1, PAPER);                /* smooth: a black and a white pixel, four wide */
        pd_dot(d, 0, 0, INK, 1);
        pd_resize(d, 4, 1, 1);
        is("smooth: the ends as they were", (long)(pd_get(d, 0, 0) == INK && pd_get(d, 3, 0) == PAPER), 1);
        is("smooth: a dark grey", (long)pd_get(d, 1, 0), 0x404040);
        is("smooth: a light grey", (long)pd_get(d, 2, 0), 0xBFBFBF);
        pd_free(d);
        d = pd_new(2, 2, PAPER);                /* a canvas: larger about the middle, then cut to a corner */
        pd_rect(d, 0, 0, 1, 1, INK, 0, INK);
        is("a larger canvas", pd_canvas(d, 4, 4, 1, 1, RED), 0);
        check("the picture in its middle", d,
              "oooo\n"
              "o##o\n"
              "o##o\n"
              "oooo\n");
        is("a smaller canvas", pd_canvas(d, 2, 3, 2, 2, PAPER), 0);
        check("its bottom right corner kept", d,
              "#o\n"
              "#o\n"
              "oo\n");
        is("no such size", pd_resize(d, 0, 5, 0), -1);
        pd_free(d);
    }

    {                                           /* layers */
        struct pd_kept *k;
        unsigned out[2];
        d = pd_new(3, 2, PAPER);
        pd_dot(d, 0, 0, INK, 1);
        is("a layer added", pd_layer_add(d), 0);
        is("it is the current one, of two", d->cur * 10 + d->n, 12);
        is("its name", strcmp(d->layer[1].name, "Layer 2"), 0);
        check("clear: the one under shows", d,
              "#..\n"
              "...\n");
        pd_dot(d, 0, 0, RED, 1);
        pd_dot(d, 1, 0, RED, 1);
        check("drawn on it, over the other", d,
              "oo.\n"
              "...\n");
        pd_dot(d, 0, 0, PD_CLEAR, 1);
        check("made clear again there", d,
              "#o.\n"
              "...\n");
        pd_layer_set(d, 1, 0, -1);
        check("not shown", d,
              "#..\n"
              "...\n");
        pd_layer_set(d, 1, 1, -1);
        is("copied", pd_layer_copy(d), 0);
        is("the copy is the current one, of three", d->cur * 10 + d->n, 23);
        is("moved down", pd_layer_move(d, 0), 0);
        is("and up again", pd_layer_move(d, 1), 0);
        is("no further than the top", pd_layer_move(d, 1), -1);
        k = pd_keep(d);
        is("merged down", pd_layer_merge(d), 0);
        is("and again", pd_layer_merge(d), 0);
        is("one layer", d->n * 10 + d->cur, 10);
        check("as it showed", d,
              "#o.\n"
              "...\n");
        is("the bottom one merges onto nothing", pd_layer_merge(d), -1);
        is("the only one stays", pd_layer_delete(d), -1);
        is("undone", k && pd_swap(d, k) == 0, 1);
        is("three layers again", d->n * 10 + d->cur, 32);
        check("as it showed before", d,
              "#o.\n"
              "...\n");
        is("the top one taken away", pd_layer_delete(d), 0);
        is("two left", d->n * 10 + d->cur, 21);
        pd_kept_free(k);
        pd_free(d);
        d = pd_new(2, 1, PAPER);                /* half shown; and clear to the ground */
        pd_layer_add(d);
        pd_dot(d, 0, 0, INK, 1);
        pd_layer_set(d, 1, 1, 128);
        is("half of black over white", (long)pd_get(d, 0, 0), 0x7F7F7F);
        d->cur = 0;
        pd_dot(d, 1, 0, PD_CLEAR, 1);
        pd_flatten(d, 0, 0, 2, 1);
        is("clear shows the chequered ground", (long)pd_get(d, 1, 0), 0xFFFFFF);
        pd_render(d, out, RED);
        is("and a plain one when it is saved", (long)out[1], RED);
        is("the rest as it shows", (long)out[0], 0x7F7F7F);
        pd_free(d);
    }

    {                                           /* blend modes: a layer's colour onto the one under it */
        static const unsigned want[PD_MODES] = { 0x40C0FF, 0x203020, 0xC0FFFF, 0xA0D0FF, 0x416040, 0x4080DF,
                                                 0x80C0FF, 0x404020 };
        int m;
        d = pd_new(2, 1, 0x804020);
        pd_layer_add(d);
        pd_dot(d, 0, 0, 0x40C0FF, 1);
        pd_dot(d, 1, 0, 0x40C0FF, 1);
        for (m = 0; m < PD_MODES; m++) {
            char name[40];
            pd_layer_mode(d, 1, m);
            snprintf(name, sizeof name, "mode %s", pd_mode_name(m));
            is(name, (long)pd_get(d, 0, 0), (long)want[m]);
        }
        is("a mode's name", strcmp(pd_mode_name(PD_OVERLAY), "overlay"), 0);
        pd_layer_mode(d, 1, PD_MULTIPLY);
        pd_layer_set(d, 1, 1, 128);
        is("multiply, half of it", (long)pd_get(d, 0, 0), 0x4F3720);
        d->layer[0].px[1] = 0;                  /* nothing under it: the layer as it is, whatever its mode */
        pd_layer_set(d, 1, 1, 255);
        is("multiply onto nothing", (long)pd_get(d, 1, 0), 0x40C0FF);
        is("a copy keeps the mode", pd_layer_copy(d) == 0 && d->layer[2].mode == PD_MULTIPLY, 1);
        pd_layer_delete(d);
        is("merged down, as it showed", pd_layer_merge(d), 0);
        is("multiplied in", (long)pd_get(d, 0, 0), 0x203020);
        is("and where nothing was under it", (long)d->layer[0].px[1], (long)0xFF40C0FFu);
        is("the bottom one's mode stays", d->layer[0].mode, PD_NORMAL);
        pd_free(d);
    }

    {                                           /* a part of the picture: copied, pasted as a layer, cut down to */
        unsigned *part;
        int w = 2, h = 2;
        d = pd_new(4, 3, PAPER);
        pd_rect(d, 1, 0, 2, 1, INK, 0, INK);
        pd_dot(d, 3, 2, RED, 1);
        check("before", d,
              ".##.\n"
              ".##.\n"
              "...o\n");
        part = pd_copy(d, 2, 1, &w, &h);
        is("a part copied", part != NULL && w == 2 && h == 2, 1);
        is("its pixels", part ? (long)((part[0] & 0xFFFFFF) == INK && (part[3] & 0xFFFFFF) == RED) : 0, 1);
        is("pasted", pd_paste(d, part, w, h, 0, 1), 0);
        is("as a layer of its own", d->n * 10 + d->cur, 21);
        check("over the picture, its corner where asked", d,
              ".##.\n"
              "#.#.\n"
              ".o.o\n");
        free(part);
        w = 9, h = 9;
        part = pd_copy(d, 3, 2, &w, &h);        /* (clipped to the picture: one pixel, the pasted layer's: clear) */
        is("clipped", part != NULL && w == 1 && h == 1 && part[0] == 0, 1);
        free(part);
        w = 2, h = 2;
        is("nothing outside it", pd_copy(d, 7, 7, &w, &h) == NULL, 1);
        is("cut down", pd_crop(d, 1, 1, 9, 9), 0);
        is("its size", d->w * 10 + d->h, 32);
        check("the part that was there", d,
              ".#.\n"
              "o.o\n");
        is("nothing to cut down to", pd_crop(d, 5, 5, 2, 2), -1);
        pd_free(d);
    }

    d = pd_new(3, 1, PAPER);                    /* adjustments: all of it, a part of it; clear stays clear */
    pd_dot(d, 0, 0, RED, 1);
    pd_dot(d, 2, 0, 0x204060, 1);
    pd_clean(d);
    pd_adjust(d, PD_INVERT, 0, 0, 0, 0, 2, 1);
    pd_flatten(d, 0, 0, 3, 1);
    is("inverted: red is cyan", (long)pd_get(d, 0, 0), 0x00FFFF);
    is("inverted: white is black", (long)pd_get(d, 1, 0), 0x000000);
    is("outside the part: as it was", (long)pd_get(d, 2, 0), 0x204060);
    is("what changed: the part", d->x0 * 10 + d->x1, 2);
    pd_adjust(d, PD_INVERT, 0, 0, -5, -5, 99, 99);
    pd_adjust(d, PD_GREY, 0, 0, 0, 0, 3, 1);
    pd_flatten(d, 0, 0, 3, 1);
    is("black and white: red's brightness", (long)pd_get(d, 0, 0), 0x4D4D4D);
    is("black and white: white stays", (long)pd_get(d, 1, 0), 0xFFFFFF);
    pd_adjust(d, PD_BRIGHT, 20, 0, 0, 0, 1, 1);
    pd_flatten(d, 0, 0, 3, 1);
    is("brighter by a fifth", (long)pd_get(d, 0, 0), 0x808080);
    pd_adjust(d, PD_BRIGHT, 0, 100, 2, 0, 1, 1);
    pd_flatten(d, 0, 0, 3, 1);
    is("twice the contrast", (long)pd_get(d, 2, 0), ((long)pd_get(d, 2, 0) & 0xFF) * 0x010101);
    pd_adjust(d, PD_SEPIA, 0, 0, 1, 0, 1, 1);
    pd_flatten(d, 0, 0, 3, 1);
    is("sepia: white is cream", (long)pd_get(d, 1, 0), 0xFFFFEF);
    d->layer[0].px[0] = 0;
    pd_adjust(d, PD_INVERT, 0, 0, 0, 0, 1, 1);
    is("clear stays clear", (long)d->layer[0].px[0], 0);
    pd_free(d);

    {                                           /* the adjustments with three values */
        int v[3];
        d = pd_new(2, 1, 0x205000);             /* auto level: each channel by itself; one that is all one value stays */
        pd_dot(d, 1, 0, 0xA050FF, 1);
        v[0] = v[1] = v[2] = 0;
        pd_adjust_ex(d, PD_AUTOLEVEL, v, 0, 0, 2, 1);
        is("auto level: the darkest", (long)at(d, 0, 0), 0x005000);
        is("auto level: the lightest", (long)at(d, 1, 0), 0xFF50FF);
        pd_free(d);
        d = pd_new(4, 1, 0x406080);
        pd_dot(d, 0, 0, RED, 1);
        pd_dot(d, 1, 0, RED, 1);
        pd_dot(d, 2, 0, RED, 1);
        v[0] = 120, v[1] = 100, v[2] = 0;       /* hue and saturation: red turned a third of the way round is green */
        pd_adjust_ex(d, PD_HUESAT, v, 0, 0, 1, 1);
        is("a third round: green", (long)at(d, 0, 0), 0x00FF00);
        v[0] = -120;
        pd_adjust_ex(d, PD_HUESAT, v, 1, 0, 1, 1);
        is("a third back: blue", (long)at(d, 1, 0), 0x0000FF);
        v[0] = 0, v[1] = 0;
        pd_adjust_ex(d, PD_HUESAT, v, 2, 0, 1, 1);
        is("no saturation: grey", (long)at(d, 2, 0), 0x808080);
        v[0] = 0, v[1] = 100, v[2] = 0;
        pd_adjust_ex(d, PD_HUESAT, v, 3, 0, 1, 1);
        is("nothing asked, nothing changed", (long)at(d, 3, 0), 0x406080);
        v[2] = -50;
        pd_adjust_ex(d, PD_HUESAT, v, 2, 0, 1, 1);
        is("darker by half", (long)at(d, 2, 0), 0x404040);
        v[2] = 100;
        pd_adjust_ex(d, PD_HUESAT, v, 2, 0, 1, 1);
        is("light as can be", (long)at(d, 2, 0), 0xFFFFFF);
        pd_free(d);
        d = pd_new(4, 1, 0x808080);             /* levels: 64 black, 192 white; the gamma lightens the middle */
        pd_dot(d, 1, 0, 0x303030, 1);
        pd_dot(d, 2, 0, 0xD0D0D0, 1);
        v[0] = 64, v[1] = 192, v[2] = 100;
        pd_adjust_ex(d, PD_LEVELS, v, 0, 0, 3, 1);
        is("levels: the middle stays", (long)at(d, 0, 0), 0x808080);
        is("levels: under the black point", (long)at(d, 1, 0), 0x000000);
        is("levels: over the white point", (long)at(d, 2, 0), 0xFFFFFF);
        v[2] = 200;
        pd_adjust_ex(d, PD_LEVELS, v, 3, 0, 1, 1);
        is("levels: a gamma of 2", (long)at(d, 3, 0), 0xB4B4B4);
        pd_free(d);
        d = pd_new(3, 1, 0x7F8060);             /* posterize: two levels, then four */
        v[0] = 2;
        pd_adjust_ex(d, PD_POSTERIZE, v, 0, 0, 1, 1);
        is("two levels", (long)at(d, 0, 0), 0x00FF00);
        v[0] = 4;
        pd_adjust_ex(d, PD_POSTERIZE, v, 1, 0, 1, 1);
        is("four levels", (long)at(d, 1, 0), 0x55AA55);
        d->layer[0].px[2] = 0;
        pd_adjust_ex(d, PD_POSTERIZE, v, 2, 0, 1, 1);
        is("clear stays clear", (long)d->layer[0].px[2], 0);
        pd_free(d);
    }

    {                                           /* the further effects, on small pictures */
        int v[2], i, n, same, grey;
        long sum;
        struct pd_doc *e;
        d = pd_new(9, 9, PAPER);                /* gaussian blur: a black dot spread, evenly, as far as asked */
        pd_dot(d, 4, 4, INK, 1);
        v[0] = 3, v[1] = 0;
        is("gaussian", pd_effect_ex(d, PD_GAUSSIAN, v, 0, 0, 9, 9), 0);
        is("gaussian: the middle", (long)at(d, 4, 4), 0xEEEEEE);
        is("gaussian: beside it", (long)at(d, 3, 4), 0xF0F0F0);
        is("gaussian: the same each way", at(d, 4, 3) == at(d, 3, 4) && at(d, 5, 4) == at(d, 4, 5), 1);
        is("gaussian: two from it", (long)at(d, 2, 4), 0xF8F8F8);
        is("gaussian: no further than asked", (long)at(d, 0, 4), 0xFFFFFF);
        pd_free(d);
        d = pd_new(7, 1, PAPER);                /* motion blur: five samples along the row, fewer at its end */
        pd_dot(d, 3, 0, INK, 1);
        v[0] = 0, v[1] = 4;
        pd_effect_ex(d, PD_MOTION, v, 0, 0, 7, 1);
        is("motion: one black of five", (long)at(d, 3, 0), 0xCCCCCC);
        is("motion: one of four at the end", (long)at(d, 5, 0), 0xBFBFBF);
        is("motion: too far from it", (long)at(d, 0, 0), 0xFFFFFF);
        pd_dot(d, 3, 0, INK, 1);
        v[0] = 90;                              /* (upright, in a picture one pixel high: nothing else to take) */
        pd_effect_ex(d, PD_MOTION, v, 0, 0, 7, 1);
        is("motion upright: itself", (long)at(d, 3, 0), 0x000000);
        pd_free(d);
        d = pd_new(5, 5, PAPER);                /* zoom blur: the middle as it is; a corner smeared towards it */
        pd_dot(d, 2, 2, INK, 1);
        pd_dot(d, 0, 0, RED, 1);
        v[0] = 100;
        pd_effect_ex(d, PD_ZOOM, v, 0, 0, 5, 5);
        is("zoom: the middle", (long)at(d, 2, 2), 0x000000);
        is("zoom: a corner", (long)at(d, 0, 0), 0x8F8080);
        pd_free(d);
        d = pd_new(16, 16, 0x808080);           /* add noise: none asked, none; grey noise stays grey; the same again */
        e = pd_new(16, 16, 0x808080);
        v[0] = 0, v[1] = 100;
        pd_effect_ex(d, PD_NOISE, v, 0, 0, 16, 16);
        is("no noise", (long)at(d, 5, 5), 0x808080);
        v[0] = 50, v[1] = 0;
        pd_effect_ex(d, PD_NOISE, v, 0, 0, 16, 16);
        pd_effect_ex(e, PD_NOISE, v, 0, 0, 16, 16);
        for (sum = 0, n = 0, same = 1, grey = 1, i = 0; i < 256; i++) {
            unsigned p = d->layer[0].px[i];
            sum += p & 255;
            n += (p & 0xFFFFFF) != 0x808080;
            grey &= (p >> 16 & 255) == (p & 255) && (p >> 8 & 255) == (p & 255);
            same &= p == e->layer[0].px[i];
        }
        is("noise: most pixels changed", n > 200, 1);
        is("noise: about the same brightness", sum / 256 >= 122 && sum / 256 <= 134, 1);
        is("noise: grey stays grey", grey, 1);
        is("noise: the same each time", same, 1);
        pd_free(e);
        pd_free(d);
        d = pd_new(5, 5, PAPER);                /* median: a stray dot gone; the darkest spreads it; half way */
        pd_dot(d, 2, 2, INK, 1);
        v[0] = 1, v[1] = 0;
        pd_effect_ex(d, PD_MEDIAN, v, 0, 0, 5, 5);
        is("the darkest: round it", (long)(at(d, 1, 1) | at(d, 3, 3) | at(d, 2, 2)), 0x000000);
        is("the darkest: away from it", (long)at(d, 0, 0), 0xFFFFFF);
        pd_free(d);
        d = pd_new(5, 5, PAPER);
        pd_dot(d, 2, 2, INK, 1);
        v[0] = 1, v[1] = 50;
        pd_effect_ex(d, PD_MEDIAN, v, 0, 0, 5, 5);
        is("the median: a stray dot gone", (long)at(d, 2, 2), 0xFFFFFF);
        pd_dot(d, 2, 2, INK, 1);
        pd_effect_ex(d, PD_DENOISE, v, 0, 0, 5, 5);
        is("reduce noise: half way", (long)at(d, 2, 2), 0x808080);
        pd_free(d);
        d = pd_new(6, 1, PAPER);                /* oil painting: each pixel the commonest round it */
        pd_rect(d, 0, 0, 2, 0, INK, 0, INK);
        v[0] = 1, v[1] = 8;
        pd_effect_ex(d, PD_OIL, v, 0, 0, 6, 1);
        is("oil: two blacks of three", (long)at(d, 2, 0), 0x000000);
        is("oil: two whites of three", (long)at(d, 3, 0), 0xFFFFFF);
        pd_free(d);
        d = pd_new(8, 2, 0x808080);             /* pencil sketch: plain is white paper; black stays */
        pd_rect(d, 0, 1, 3, 1, INK, 0, INK);
        v[0] = 2;
        pd_effect_ex(d, PD_SKETCH, v, 0, 0, 8, 2);
        is("sketch: plain is paper", (long)at(d, 7, 0), 0xFFFFFF);
        is("sketch: black stays", (long)at(d, 0, 1), 0x000000);
        pd_free(d);
        d = pd_new(5, 5, PAPER);                /* twist: the middle and outside the circle stay; inside moves */
        pd_dot(d, 2, 1, INK, 1);
        pd_dot(d, 0, 0, RED, 1);
        v[0] = 0;
        pd_effect_ex(d, PD_TWIST, v, 0, 0, 5, 5);
        is("no twist", (long)at(d, 2, 1), 0x000000);
        v[0] = 180;
        pd_effect_ex(d, PD_TWIST, v, 0, 0, 5, 5);
        is("twist: turned away", (long)at(d, 2, 1), 0xFFFFFF);
        is("twist: outside the circle", (long)at(d, 0, 0), RED);
        pd_free(d);
        d = pd_new(8, 1, PAPER);                /* tile reflection: each tile from its middle out */
        for (i = 0; i < 8; i++)
            pd_dot(d, i, 0, (unsigned)(i * 30) * 0x010101u, 1);
        v[0] = 4, v[1] = 50;
        pd_effect_ex(d, PD_TILES, v, 0, 0, 8, 1);
        {
            static const unsigned want[8] = { 0, 0, 60, 120, 60, 120, 180, 210 };
            for (n = 0, i = 0; i < 8; i++)
                n += at(d, i, 0) == want[i] * 0x010101u;
            is("tiles: from each one's middle", n, 8);
        }
        pd_free(d);
        d = pd_new(4, 1, 0x404040);             /* relief: plain stays; lit where it rises towards the light */
        pd_rect(d, 2, 0, 3, 0, 0xC0C0C0, 0, 0xC0C0C0);
        v[0] = 0;
        pd_effect_ex(d, PD_RELIEF, v, 0, 0, 4, 1);
        is("relief: plain stays", (long)at(d, 0, 0), 0x404040);
        is("relief: facing the light", (long)at(d, 1, 0), 0x808080);
        d->layer[0].px[0] = 0;                  /* (what is clear stays clear) */
        v[0] = 5;
        pd_effect_ex(d, PD_GAUSSIAN, v, 0, 0, 4, 1);
        pd_effect_ex(d, PD_OIL, v, 0, 0, 4, 1);
        is("effects leave clear pixels clear", (long)d->layer[0].px[0], 0);
        pd_free(d);
    }

    {                                           /* DOS-era: palettes, and the picture reduced to one */
        unsigned pal[256], two[2] = { 0x000000, 0xFFFFFF };
        struct pd_doc *e;
        unsigned char *idx, file[128 + 769];
        int n, i, white;
        is("the VGA's colours", pd_palette_vga(pal, 256), 256);
        is("EGA's red", (long)pal[4], 0xAA0000);
        is("EGA's brown", (long)pal[6], 0xAA5500);
        is("a grey", (long)pal[23], 0x616161);
        is("the first ring: blue", (long)pal[32], 0x0000FF);
        is("red", (long)pal[40], 0xFF0000);
        is("yellow", (long)pal[44], 0xFFFF00);
        is("a dark ring's blue", (long)pal[104], 0x000071);
        is("the last eight black", (long)(pal[248] | pal[255]), 0);
        is("EGA's sixteen", pd_palette_vga(pal, 16), 16);
        d = pd_new(4, 1, 0x101010);             /* the best palette: four colours kept exactly; two, dark and light */
        pd_dot(d, 1, 0, 0x202020, 1);
        pd_dot(d, 2, 0, 0xE0E0E0, 1);
        pd_dot(d, 3, 0, 0xF8F0E8, 1);
        n = pd_palette_optimal(d, 256, pal);
        is("four colours, four in the palette", n, 4);
        for (white = 0, i = 0; i < n; i++)
            white += pal[i] == 0x101010 || pal[i] == 0x202020 || pal[i] == 0xE0E0E0 || pal[i] == 0xF8F0E8;
        is("each exactly", white, 4);
        n = pd_palette_optimal(d, 2, pal);
        is("asked for two", n, 2);
        {                                       /* (two colours, one far commoner: each its own, no empty half) */
            struct pd_doc *f = pd_new(4, 1, 0xCCDDEE);
            unsigned two2[2];
            pd_dot(f, 3, 0, 0x112233, 1);
            is("an uneven two", pd_palette_optimal(f, 2, two2), 2);
            is("each as it is", (two2[0] == 0x112233 && two2[1] == 0xCCDDEE) || (two2[1] == 0x112233 && two2[0] == 0xCCDDEE), 1);
            pd_free(f);
        }
        is("one dark, one light", (pal[0] < 0x404040 && pal[1] > 0xC0C0C0) || (pal[1] < 0x404040 && pal[0] > 0xC0C0C0), 1);
        is("reduced to them", pd_reduce(d, pal, n, 0), 0);
        is("the dark ones alike", at(d, 0, 0) == at(d, 1, 0), 1);
        is("the light ones alike", at(d, 2, 0) == at(d, 3, 0), 1);
        is("the picture's palette now", d->npal, 2);
        idx = pd_indices(d, PAPER);
        is("its places", idx && idx[0] == idx[1] && idx[2] == idx[3] && idx[0] != idx[2], 1);
        free(idx);
        pd_dot(d, 0, 0, RED, 1);                /* (a colour drawn since that is not the palette's: no places) */
        is("drawn on: no places", pd_indices(d, PAPER) == NULL, 1);
        pd_free(d);
        d = pd_new(16, 16, 0x808080);           /* grey to black and white: all white; dithered, half and half */
        e = pd_new(16, 16, 0x808080);
        pd_reduce(d, two, 2, 0);
        is("nearest: white", (long)at(d, 7, 7), 0xFFFFFF);
        pd_reduce(e, two, 2, 1);
        for (white = 0, n = 0, i = 0; i < 256; i++) {
            white += (e->layer[0].px[i] & 0xFFFFFF) == 0xFFFFFF;
            n += (e->layer[0].px[i] & 0xFFFFFF) == 0;
        }
        is("dithered: only the two", white + n, 256);
        is("dithered: half white", white >= 120 && white <= 136, 1);
        pd_free(e);
        pd_free(d);
        d = pd_new(2, 1, PAPER);                /* flattened: the layers as they show, one opaque layer */
        pd_layer_add(d);
        pd_dot(d, 0, 0, INK, 1);
        pd_layer_set(d, 1, 1, 128);
        is("flattened", pd_flatten_all(d, PAPER), 0);
        is("one layer", d->n * 10 + d->cur, 10);
        is("as it showed", (long)d->layer[0].px[0], (long)0xFF7F7F7Fu);
        pd_free(d);
        {                                       /* palette files: JASC's, RIFF's, an 8-bit PCX's */
            static const char jasc[] = "JASC-PAL\r\n0100\r\n3\r\n255 0 0\r\n0 255 0\r\n0 0 255\r\n";
            static const unsigned char riff[] = { 'R', 'I', 'F', 'F', 16, 0, 0, 0, 'P', 'A', 'L', ' ', 'd', 'a', 't',
                                                  'a', 12, 0, 0, 0, 0, 3, 2, 0, 1, 2, 3, 0, 250, 251, 252, 0 };
            is("JASC", pd_palette_read((const unsigned char *)jasc, sizeof jasc - 1, pal), 3);
            is("JASC's colours", pal[0] == 0xFF0000 && pal[1] == 0x00FF00 && pal[2] == 0x0000FF, 1);
            is("RIFF", pd_palette_read(riff, sizeof riff, pal), 2);
            is("RIFF's colours", pal[0] == 0x010203 && pal[1] == 0xFAFBFC, 1);
            memset(file, 0, sizeof file);
            file[0] = 0x0A, file[3] = 8, file[65] = 1, file[128] = 0x0C;
            file[129 + 5 * 3] = 0x12, file[129 + 5 * 3 + 2] = 0x34;
            is("a PCX's", pd_palette_read(file, sizeof file, pal), 256);
            is("its sixth colour", (long)pal[5], 0x120034);
            is("none of those", pd_palette_read((const unsigned char *)"GIF89a", 6, pal), 0);
        }
    }

    {                                           /* phase F's tools and the selection's shapes */
        unsigned char *oval = pd_oval_mask(5, 5), *m;
        int rx = 0, ry = 0, rw = 0, rh = 0;
        unsigned *part;
        int w, h;
        d = pd_new(5, 5, PAPER);                /* an ellipse's shape; the fill kept inside it */
        pd_clip(d, 0, 0, 5, 5, oval);
        is("a fill inside an oval", pd_fill(d, 2, 2, INK, 0), 21);
        check("an oval selection filled", d,
              ".###.\n"
              "#####\n"
              "#####\n"
              "#####\n"
              ".###.\n");
        pd_clip(d, 0, 0, 0, 0, NULL);
        pd_rect(d, 0, 0, 4, 4, RED, 0, RED);    /* (no selection: all of it) */
        pd_clip(d, 1, 1, 3, 2, NULL);           /* a rectangle selected: a brush stroke across it stays inside */
        pd_line(d, 0, 2, 4, 2, INK, 1);
        pd_dot(d, 1, 1, INK, 3);
        check("strokes inside the rectangle", d,
              "ooooo\n"
              "o##oo\n"
              "o###o\n"
              "ooooo\n"
              "ooooo\n");
        pd_clip(d, 0, 0, 5, 5, oval);           /* inverted inside the oval; an effect and a copy likewise */
        pd_adjust(d, PD_INVERT, 0, 0, 0, 0, 5, 5);
        is("inverted inside", (long)at(d, 2, 4), 0x00FFFF);
        is("not at a corner", (long)at(d, 0, 0), RED);
        pd_effect(d, PD_PIXELATE, 5, 0, 0, 5, 5);
        is("an effect not at a corner", (long)at(d, 4, 4), RED);
        w = 5, h = 5;
        part = pd_copy(d, 0, 0, &w, &h);
        is("a copy: the corner clear", part && part[0] == 0 && part[12] >> 24 == 255, 1);
        free(part);
        pd_mask_clear(d, 0, 0, 5, 5, oval);     /* (a crop to the shape: clear outside it) */
        is("cleared outside the shape", (long)d->layer[0].px[4], 0);
        pd_free(d);
        free(oval);
        d = pd_new(7, 3, PAPER);                /* the magic wand: touching, or all alike in the picture */
        pd_rect(d, 0, 0, 1, 1, INK, 0, INK);
        pd_rect(d, 5, 1, 6, 2, 0x101010, 0, 0x101010);
        m = pd_wand(d, 0, 0, 0, 0, &rx, &ry, &rw, &rh);
        is("the wand: one part", m != NULL && rx == 0 && ry == 0 && rw == 2 && rh == 2, 1);
        free(m);
        m = pd_wand(d, 0, 0, 16, 1, &rx, &ry, &rw, &rh);
        is("the wand: all alike", m != NULL && rx == 0 && ry == 0 && rw == 7 && rh == 3, 1);
        is("its shape", m && m[0] && m[6] == 0 && m[2 * 7 + 6] && !m[2 * 7 + 3], 1);
        free(m);
        is("nothing outside", pd_wand(d, 9, 9, 0, 0, &rx, &ry, &rw, &rh) == NULL, 1);
        is("a global fill", pd_fill_ex(d, 0, 0, RED, 16, 1), 8);
        is("a fill touching it", pd_fill_ex(d, 3, 1, INK, 0, 0), 13);
        pd_free(d);
        d = pd_new(7, 5, PAPER);                /* a rounded rectangle, outlined and filled */
        pd_rrect(d, 0, 0, 6, 4, INK, 1, RED, 2);
        check("a rounded rectangle", d,
              ".#####.\n"
              "#ooooo#\n"
              "#ooooo#\n"
              "#ooooo#\n"
              ".#####.\n");
        pd_free(d);
        d = pd_new(5, 1, PAPER);                /* gradients: along a line, and out from a point */
        pd_gradient(d, 0, 0, 4, 0, INK, PAPER, 0);
        is("a gradient's start", (long)at(d, 0, 0), 0x000000);
        is("a quarter along", (long)at(d, 1, 0), 0x404040);
        is("half way", (long)at(d, 2, 0), 0x808080);
        is("its end", (long)at(d, 4, 0), 0xFFFFFF);
        pd_gradient(d, 2, 0, 4, 0, INK, PAPER, 1);
        is("radial: the middle", (long)at(d, 2, 0), 0x000000);
        is("radial: half out", (long)at(d, 1, 0), 0x808080);
        is("radial: as far as the end", (long)at(d, 0, 0), 0xFFFFFF);
        pd_clip(d, 3, 0, 2, 1, NULL);
        pd_gradient(d, 0, 0, 4, 0, RED, RED, 0);
        is("a gradient in a selection", at(d, 2, 0) == 0x000000 && at(d, 3, 0) == RED, 1);
        pd_free(d);
    }

    {                                           /* curves: straight is no change; a point raised; turned over */
        static const int xs[3] = { 0, 128, 255 }, up[3] = { 0, 192, 255 }, flat[2] = { 0, 255 }, over[2] = { 255, 0 };
        unsigned char map[256];
        int i, same, rising;
        {
            static const int ends[2] = { 0, 255 };
            pd_curve(ends, flat, 2, map);
            for (same = 1, i = 0; i < 256; i++)
                same &= map[i] == i;
            is("a straight curve: no change", same, 1);
            pd_curve(ends, over, 2, map);
            is("turned over: inverted", map[0] == 255 && map[255] == 0 && map[100] == 155, 1);
        }
        pd_curve(xs, up, 3, map);
        is("through its points", map[0] == 0 && map[128] == 192 && map[255] == 255, 1);
        for (rising = 1, i = 1; i < 256; i++)
            rising &= map[i] >= map[i - 1];
        is("rising all the way", rising, 1);
        is("smooth: above the straight line", map[64] > 96 && map[200] > 220, 1);
        d = pd_new(2, 1, 0x808080);
        d->layer[0].px[1] = 0;
        pd_adjust_map(d, map, 0, 0, 2, 1);
        is("a curve on the picture", (long)at(d, 0, 0), 0xC0C0C0);
        is("clear stays clear", (long)d->layer[0].px[1], 0);
        pd_free(d);
    }

    is("too large is refused", pd_new(PD_MAX + 1, 1, PAPER) == NULL, 1);
    is("nothing is refused", pd_new(0, 4, PAPER) == NULL, 1);

    if (bad) {
        printf("paint_test: %d failed\n", bad);
        return 1;
    }
    printf("paint_test: PASS\n");
    return 0;
}
