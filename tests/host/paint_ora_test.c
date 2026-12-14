/* PAINT's layered pictures (apps/paint/paintora.c) on the host: a picture of three layers (names XML must escape,
   blend modes, half opacity, one hidden, clear parts) saved as OpenRaster and read back: the same layers, pixel
   for pixel. The ZIP as OpenRaster has it: its mimetype first and stored as it is, stack.xml, a PNG for each
   layer, mergedimage.png and a thumbnail no more than 256 pixels a side. And an OpenRaster made here as another
   program might write it (a layer at a place, an opacity of ".5", a mode Paint has not, a group, another
   element's name beginning "layer") read as it should be.

     paint_ora_test DIR */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../apps/paint/paintora.h"
#include "../../apps/shared/arc.h"
#include "../../apps/shared/picfile.h"

void *gui_fopen(const char *path, const char *mode);   /* (picfile.c's way to files: the toolkit's in the app) */
int gui_unlink(const char *path);
void *gui_fopen(const char *path, const char *mode) { return fopen(path, mode); }
int gui_unlink(const char *path) { return remove(path); }

static int bad;

static void is(const char *name, long got, long want)
{
    if (got != want) {
        printf("paint_ora_test: %s: %ld, wanted %ld\n", name, got, want);
        bad++;
    }
}

struct grab {
    unsigned char *p;
    unsigned long n;
};

static int grab(void *ctx, const void *p, unsigned n)  /* (into room enough for the whole entry) */
{
    struct grab *g = ctx;
    memcpy(g->p + g->n, p, n);
    g->n += n;
    return 0;
}

static int take(void *ctx, const void *p, unsigned n)
{
    char *out = ctx;
    size_t had = strlen(out);
    if (had + n < 64) {
        memcpy(out + had, p, n);
        out[had + n] = 0;
    }
    return 0;
}

int main(int argc, char **argv)
{
    char path[600], other[600], got[64];
    struct pd_doc *d, *e;
    struct arc *a;
    int err = 0, i, same, k;

    snprintf(path, sizeof path, "%s/PAINTORA.ORA", argc > 1 ? argv[1] : ".");
    snprintf(other, sizeof other, "%s/OTHER.ORA", argc > 1 ? argv[1] : ".");
    is("the name's end", ora_is("A:\\X.ora") && ora_is("Y.ORA") && !ora_is("Z.ORAX") && !ora_is("ORA"), 1);

    d = pd_new(300, 200, 0xFFFFFF);
    pd_rect(d, 10, 10, 100, 80, 0xFF0000, 0, 0xFF0000);
    pd_layer_add(d);
    pd_ellipse(d, 50, 40, 250, 190, 0x0000FF, 4, 0x00FF00);
    pd_layer_mode(d, 1, PD_MULTIPLY);
    pd_layer_set(d, 1, 1, 128);
    snprintf(d->layer[1].name, sizeof d->layer[1].name, "Fish & <Chips>");
    pd_layer_add(d);
    pd_rect(d, 0, 0, 299, 20, 0x123456, 0, 0x123456);
    pd_layer_mode(d, 2, PD_DIFFERENCE);
    pd_layer_set(d, 2, 0, -1);
    is("saved", ora_save(path, d), 0);

    a = arc_open(path, &err);
    is("a ZIP", a != NULL, 1);
    if (a) {
        const struct arc_entry *m = arc_at(a, 0);
        is("the mimetype first", m && !strcmp(m->name, "mimetype"), 1);
        is("stored as it is", m && m->packed == 16 && m->size == 16, 1);
        got[0] = 0;
        arc_extract(a, 0, take, got);
        is("image/openraster", strcmp(got, "image/openraster"), 0);
        is("stack.xml", arc_find(a, "stack.xml") >= 0, 1);
        is("the layers' PNGs", arc_find(a, "data/layer0.png") >= 0 && arc_find(a, "data/layer2.png") >= 0, 1);
        is("the merged picture", arc_find(a, "mergedimage.png") >= 0, 1);
        k = arc_find(a, "Thumbnails/thumbnail.png");
        is("the thumbnail", k >= 0, 1);
        if (k >= 0) {                           /* (its bytes, to see how large it is) */
            struct grab g;
            int tw = 0, th = 0;
            g.n = 0;
            if ((g.p = malloc(arc_at(a, (unsigned)k)->size + 1)) != NULL) {
                arc_extract(a, (unsigned)k, grab, &g);
                is("the thumbnail's size", pic_info(g.p, g.n, &tw, &th) && tw == 256 && th == 170, 1);
                free(g.p);
            }
        }
        arc_close(a);
    }

    e = ora_load(path, &err);
    is("read back", e != NULL && err == 0, 1);
    if (e) {
        is("its size", e->w * 1000 + e->h, 300200);
        is("three layers", e->n, 3);
        is("the top one current", e->cur, 2);
        is("a name with & and <>", strcmp(e->layer[1].name, "Fish & <Chips>"), 0);
        is("the bottom one's name", strcmp(e->layer[0].name, "Background"), 0);
        is("multiply", e->layer[1].mode, PD_MULTIPLY);
        is("difference", e->layer[2].mode, PD_DIFFERENCE);
        is("half opacity", e->layer[1].opacity, 128);
        is("hidden", e->layer[2].visible * 10 + e->layer[1].visible, 1);
        for (same = 1, k = 0; k < 3; k++)
            for (i = 0; i < 300 * 200; i++)
                same &= e->layer[k].px[i] == d->layer[k].px[i];
        is("every pixel, clear ones too", same, 1);
        is("as it shows", (long)pd_get(e, 60, 50), (long)pd_get(d, 60, 50));
        pd_free(e);
    }
    pd_free(d);

    {                                           /* another program's: places, ".5", a mode not here, a group */
        static const char xml[] = "<?xml version='1.0'?>\n<image w='4' h='3' version='0.0.3'>"
                                  "<stack><layerish name='no'/>"
                                  "<layer name='Top' src='data/t.png' x='2' y='1' opacity='.5' composite-op='svg:hue'/>"
                                  "<stack name='group'><layer name='Inside' src='data/i.png' visibility='hidden'/></stack>"
                                  "<layer\nname=\"Base\" src=\"data/b.png\" opacity=\"1.000\"/></stack></image>";
        unsigned one[1] = { 0xFF00FF00u }, base[12];
        struct arcw *w = arcw_open(other, 0, 1, &err);
        unsigned char *png;
        int len = 0;
        for (i = 0; i < 12; i++)
            base[i] = 0x80FF0000u;
        if (w) {
            arcw_store(w, "mimetype", "image/openraster", 16, 33, 0);
            arcw_begin(w, "stack.xml", 33, 0);
            arcw_data(w, xml, sizeof xml - 1);
            arcw_end(w);
            png = pic_png_argb(one, 1, 1, &len);
            arcw_store(w, "data/t.png", png, (unsigned)len, 33, 0);
            arcw_store(w, "data/i.png", png, (unsigned)len, 33, 0);
            free(png);
            png = pic_png_argb(base, 4, 3, &len);
            arcw_store(w, "data/b.png", png, (unsigned)len, 33, 0);
            free(png);
            is("another's written", arcw_close(w, 1), 0);
        }
        e = ora_load(other, &err);
        is("another's read", e != NULL, 1);
        if (e) {
            is("its layers (the group's among them)", e->n, 3);
            is("the bottom", strcmp(e->layer[0].name, "Base"), 0);
            is("the group's layer, hidden", strcmp(e->layer[1].name, "Inside") == 0 && !e->layer[1].visible, 1);
            is("the top one at its place", (long)e->layer[2].px[1 * 4 + 2], (long)0xFF00FF00u);
            is("and clear elsewhere", (long)e->layer[2].px[0], 0);
            is("an opacity of .5", e->layer[2].opacity, 128);
            is("a mode not here: normal", e->layer[2].mode, PD_NORMAL);
            is("half-clear red kept", (long)e->layer[0].px[5], (long)0x80FF0000u);
            pd_free(e);
        }
    }
    e = ora_load("no such file.ora", &err);
    is("none there", e == NULL && err == -1, 1);

    if (bad) {
        printf("paint_ora_test: %d failed\n", bad);
        return 1;
    }
    printf("paint_ora_test: PASS\n");
    return 0;
}
