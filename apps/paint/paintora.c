/* PAINT's layered pictures: OpenRaster (paintora.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../shared/arc.h"
#include "../shared/picfile.h"
#include "paintora.h"

/* The blend modes' names in stack.xml (OpenRaster's, after SVG's compositing), in paintdoc's order. */
static const char *const ops[PD_MODES] = { "svg:src-over", "svg:multiply", "svg:plus", "svg:screen", "svg:overlay",
                                           "svg:difference", "svg:lighten", "svg:darken" };

int ora_is(const char *path)
{
    const char *e = pic_ext(path);
    return (e[0] & ~0x20) == 'O' && (e[1] & ~0x20) == 'R' && (e[2] & ~0x20) == 'A' && !e[3];
}

/* ---- writing */

static void xml_text(char *out, size_t room, const char *s)    /* s with &, <, > and " as XML has them */
{
    size_t n = 0;
    for (; *s && n + 7 < room; s++) {
        const char *ent = *s == '&' ? "&amp;" : *s == '<' ? "&lt;" : *s == '>' ? "&gt;" : *s == '"' ? "&quot;" : NULL;
        if (ent)
            n += (size_t)sprintf(out + n, "%s", ent);
        else
            out[n++] = *s;
    }
    out[n] = 0;
}

/* The picture as it shows, made at most 256 pixels a side: each of its pixels the mean of those it stands for. */
static unsigned *thumbnail(const unsigned *px, int w, int h, int *tw, int *th)
{
    int big = w > h ? w : h, x, y;
    unsigned *t;
    *tw = big > 256 ? (int)((long)w * 256 / big) : w, *th = big > 256 ? (int)((long)h * 256 / big) : h;
    *tw = *tw < 1 ? 1 : *tw, *th = *th < 1 ? 1 : *th;
    if (!(t = malloc((size_t)*tw * (size_t)*th * sizeof *t)))
        return NULL;
    for (y = 0; y < *th; y++)
        for (x = 0; x < *tw; x++) {
            int x0 = (int)((long)x * w / *tw), x1 = (int)((long)(x + 1) * w / *tw), y0 = (int)((long)y * h / *th);
            int y1 = (int)((long)(y + 1) * h / *th), i, j, k;
            unsigned long sum[4] = { 0, 0, 0, 0 }, n = 0;
            unsigned c = 0;
            for (j = y0; j < y1; j++)
                for (i = x0; i < x1; i++, n++)
                    for (k = 0; k < 4; k++)
                        sum[k] += px[(size_t)j * w + i] >> (8 * k) & 255;
            for (k = 0; n && k < 4; k++)
                c |= (unsigned)((sum[k] + n / 2) / n) << (8 * k);
            t[(size_t)y * *tw + x] = c;
        }
    return t;
}

static int store_png(struct arcw *z, const char *name, const unsigned *px, int w, int h, unsigned date, unsigned tm)
{
    int len = 0, r;
    unsigned char *png = pic_png_argb(px, w, h, &len);
    if (!png)
        return ARC_E_MEMORY;
    r = arcw_store(z, name, png, (unsigned)len, date, tm);
    free(png);
    return r;
}

int ora_save(const char *path, const struct pd_doc *d)
{
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    unsigned date = lt ? (unsigned)((lt->tm_year - 80) << 9 | (lt->tm_mon + 1) << 5 | lt->tm_mday) : 33,
             tm = lt ? (unsigned)(lt->tm_hour << 11 | lt->tm_min << 5 | lt->tm_sec / 2) : 0;
    size_t room = 256 + (size_t)d->n * 400, n;
    char *xml = malloc(room), name[24 * 6 + 8], src[32];
    unsigned *shown = malloc((size_t)d->w * (size_t)d->h * sizeof *shown), *thumb;
    struct arcw *z;
    int err, r, i, tw, th;
    if (!xml || !shown) {
        free(xml), free(shown);
        return -3;
    }
    if (!(z = arcw_open(path, 0, 1, &err))) {
        free(xml), free(shown);
        return err == ARC_E_MEMORY ? -3 : -1;
    }
    n = (size_t)snprintf(xml, room, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                    "<image version=\"0.0.5\" w=\"%d\" h=\"%d\">\n <stack>\n", d->w, d->h);
    for (i = d->n - 1; i >= 0; i--) {           /* (the top one first) */
        const struct pd_layer *l = &d->layer[i];
        int milli = (l->opacity * 1000 + 127) / 255;
        xml_text(name, sizeof name, l->name);
        n += (size_t)snprintf(xml + n, room - n, "  <layer name=\"%s\" src=\"data/layer%d.png\" x=\"0\" y=\"0\" "
                              "opacity=\"%d.%03d\" visibility=\"%s\" composite-op=\"%s\"/>\n", name, i, milli / 1000,
                              milli % 1000, l->visible ? "visible" : "hidden", ops[l->mode < PD_MODES ? l->mode : 0]);
    }
    n += (size_t)snprintf(xml + n, room - n, " </stack>\n</image>\n");
    r = arcw_store(z, "mimetype", "image/openraster", 16, date, tm);    /* (first, as it is: a reader looks there) */
    if (!r && !(r = arcw_begin(z, "stack.xml", date, tm)) && !(r = arcw_data(z, xml, (unsigned)n)))
        r = arcw_end(z);
    for (i = 0; !r && i < d->n; i++) {
        snprintf(src, sizeof src, "data/layer%d.png", i);
        r = store_png(z, src, d->layer[i].px, d->w, d->h, date, tm);
    }
    pd_render(d, shown, PD_NONE);
    if (!r)
        r = store_png(z, "mergedimage.png", shown, d->w, d->h, date, tm);
    if (!r && !(thumb = thumbnail(shown, d->w, d->h, &tw, &th)))
        r = ARC_E_MEMORY;
    else if (!r) {
        r = store_png(z, "Thumbnails/thumbnail.png", thumb, tw, th, date, tm);
        free(thumb);
    }
    free(xml), free(shown);
    err = arcw_close(z, r == 0);
    return r == ARC_E_MEMORY ? -3 : r || err ? -1 : 0;
}

/* ---- reading */

struct grow {
    unsigned char *p;
    unsigned long n, room;
};

static int take(void *ctx, const void *p, unsigned n)
{
    struct grow *g = ctx;
    if (g->n + n + 1 > g->room) {
        unsigned long room = (g->n + n + 1) * 2;
        unsigned char *q = room > 64ul << 20 ? NULL : realloc(g->p, room);    /* (no piece of one is that large) */
        if (!q)
            return -1;
        g->p = q, g->room = room;
    }
    memcpy(g->p + g->n, p, n);
    g->n += n;
    g->p[g->n] = 0;
    return 0;
}

static unsigned char *entry(struct arc *a, const char *name, unsigned long *n)       /* its bytes (and a 0) */
{
    struct grow g = { NULL, 0, 0 };
    int k = arc_find(a, name);
    if (k < 0 || arc_extract(a, (unsigned)k, take, &g) != ARC_OK || !g.p) {
        free(g.p);
        return NULL;
    }
    *n = g.n;
    return g.p;
}

/* An attribute of the element from el to end: its value, with XML's entities made characters again. 1, or 0 if
   it has none such. */
static int attr(const char *el, const char *end, const char *name, char *out, size_t room)
{
    size_t len = strlen(name), n = 0;
    const char *p;
    for (p = el; p + len + 2 < end; p++)
        if ((p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n' || p[-1] == '\r') && !strncmp(p, name, len)
            && p[len] == '=' && (p[len + 1] == '"' || p[len + 1] == '\'')) {
            char q = p[len + 1];
            for (p += len + 2; p < end && *p != q && n + 1 < room; p++) {
                static const char *const ents[][2] = { { "&amp;", "&" }, { "&lt;", "<" }, { "&gt;", ">" },
                                                       { "&quot;", "\"" }, { "&apos;", "'" } };
                int k;
                for (k = 0; k < 5 && strncmp(p, ents[k][0], strlen(ents[k][0])); k++)
                    ;
                if (k < 5)
                    out[n++] = ents[k][1][0], p += strlen(ents[k][0]) - 1;
                else
                    out[n++] = *p;
            }
            out[n] = 0;
            return 1;
        }
    return 0;
}

static int number(const char *el, const char *end, const char *name, int dflt)
{
    char v[32];
    return attr(el, end, name, v, sizeof v) ? atoi(v) : dflt;
}

static int thousandths(const char *v)          /* "0.502" as 502 (no floating point: the same everywhere) */
{
    const char *dot = strchr(v, '.');
    int whole = atoi(v), frac = 0, k, more = dot != NULL;
    for (k = 1; k <= 3; k++) {
        more = more && dot[k] >= '0' && dot[k] <= '9';
        frac = frac * 10 + (more ? dot[k] - '0' : 0);
    }
    return whole * 1000 + frac;
}

struct pd_doc *ora_load(const char *path, int *err)
{
    struct {
        const char *el, *end;
    } layers[PD_LAYERS + 1];
    struct arc *a;
    struct pd_doc *d = NULL;
    unsigned char *xml;
    unsigned long n = 0;
    const char *p, *img, *img_end;
    int e, count = 0, w, h, i;
    *err = -1;
    if (!(a = arc_open(path, &e)))
        return NULL;
    if (!(xml = entry(a, "stack.xml", &n)) || !(img = strstr((const char *)xml, "<image"))
        || !(img_end = strchr(img, '>'))) {
        free(xml);
        arc_close(a);
        return NULL;
    }
    w = number(img + 6, img_end, "w", 0), h = number(img + 6, img_end, "h", 0);
    for (p = img_end; (p = strstr(p, "<layer")) != NULL; p++) {      /* (the top one first) */
        const char *end = strchr(p, '>');
        if (!end)
            break;
        if (p[6] != ' ' && p[6] != '\t' && p[6] != '\n' && p[6] != '\r' && p[6] != '/')
            continue;                           /* (another element whose name begins so) */
        if (count == PD_LAYERS) {
            count++;
            break;
        }
        layers[count].el = p + 6, layers[count].end = end;
        count++;
    }
    if (count > PD_LAYERS || w < 1 || h < 1 || w > PD_MAX || h > PD_MAX) {
        *err = -2;
        goto out;
    }
    if (!(d = pd_new(w, h, 0))) {
        *err = -3;
        goto out;
    }
    memset(d->layer[0].px, 0, (size_t)w * (size_t)h * sizeof(unsigned));
    for (i = count - 1; i >= 0; i--) {          /* the bottom one first: each over the last */
        const char *el = layers[i].el, *end = layers[i].end;
        char src[260], v[64];
        struct pd_layer *l;
        unsigned char *png;
        unsigned long len = 0;
        if (i < count - 1 && pd_layer_add(d) != 0) {
            pd_free(d);
            d = NULL;
            *err = -3;
            goto out;
        }
        l = &d->layer[d->cur];
        if (attr(el, end, "name", v, sizeof v))
            snprintf(l->name, sizeof l->name, "%s", v);
        if (attr(el, end, "opacity", v, sizeof v)) {
            int t = thousandths(v);
            l->opacity = (unsigned char)(t <= 0 ? 0 : t >= 1000 ? 255 : (t * 255 + 500) / 1000);
        }
        l->visible = !(attr(el, end, "visibility", v, sizeof v) && !strcmp(v, "hidden"));
        if (attr(el, end, "composite-op", v, sizeof v)) {
            int m;
            for (m = 0; m < PD_MODES && strcmp(v, ops[m]); m++)
                ;
            l->mode = (unsigned char)(m < PD_MODES ? m : PD_NORMAL);
        }
        if (attr(el, end, "src", src, sizeof src) && (png = entry(a, src, &len)) != NULL) {
            int pw = 0, ph = 0, x0 = number(el, end, "x", 0), y0 = number(el, end, "y", 0), x, y;
            unsigned *px = pic_decode_argb(png, len, &pw, &ph);
            free(png);
            for (y = 0; px && y < ph; y++)      /* (at its place; what falls outside the picture is not kept) */
                for (x = 0; x < pw; x++)
                    if (x0 + x >= 0 && y0 + y >= 0 && x0 + x < w && y0 + y < h)
                        l->px[(size_t)(y0 + y) * w + x0 + x] = px[(size_t)y * pw + x];
            free(px);
        }
    }
    pd_flatten(d, 0, 0, w, h);
    pd_clean(d);
    *err = 0;
out:
    free(xml);
    arc_close(a);
    return d;
}
