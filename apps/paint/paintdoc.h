/* PAINT's picture and what its tools do to it (paintdoc.c): no window in it, so that the host tests each tool
   against pictures written out as text (tests/host/paint_test.c).

   A picture is layers, the bottom one first; a layer's pixels are AARRGGBBh (FFh: opaque). What shows is the
   layers one over another, each blended onto what is under it in its own way (its mode), and all of that on a
   chequered ground, kept as `flat` (00RRGGBBh, for the toolkit's image view) and made again for the part a tool
   has changed (pd_flatten). The tools draw on the current layer. */
#ifndef PAINTDOC_H
#define PAINTDOC_H

#define PD_LAYERS 16
#define PD_MAX 4096                     /* a side's most pixels */

/* How a layer's colours are put onto the layers under it (Paint.NET's blend modes, and OpenRaster's): normal (over
   them), multiply (darker: white changes nothing), additive (the two added), screen (lighter: black changes
   nothing), overlay (multiply where what is under it is dark, screen where it is light), difference, lighten (the
   lighter of the two, each channel), darken (the darker). Where nothing is under it, a layer is as it is. */
enum { PD_NORMAL, PD_MULTIPLY, PD_ADDITIVE, PD_SCREEN, PD_OVERLAY, PD_DIFFERENCE, PD_LIGHTEN, PD_DARKEN, PD_MODES };

struct pd_layer {
    unsigned *px;
    char name[24];
    unsigned char visible, opacity;     /* opacity: 255 all of it */
    unsigned char mode;                 /* PD_NORMAL ... */
};

struct pd_doc {
    int w, h, n, cur;
    struct pd_layer layer[PD_LAYERS];
    unsigned *flat;
    int x0, y0, x1, y1;                 /* what the tools have changed since pd_clean: x0 <= x < x1; none: x1 <= x0 */
    int npal;                           /* the palette it was last reduced to (pd_reduce): so many colours (0: none) */
    unsigned pal[256];
    int cx, cy, cw, ch;                 /* the selection the tools are kept inside (pd_clip; none: cw 0) ... */
    const unsigned char *cmask;         /* ... and its shape in that rectangle (NULL: all of it) */
};

struct pd_doc *pd_new(int w, int h, unsigned paper);    /* one layer of that colour (00RRGGBBh); NULL: no memory */
struct pd_doc *pd_from(unsigned *px, int w, int h);     /* a picture read (00RRGGBBh, taken over) as its one layer */
void pd_free(struct pd_doc *d);
void pd_flatten(struct pd_doc *d, int x0, int y0, int x1, int y1);      /* `flat` made again there */
void pd_clean(struct pd_doc *d);        /* nothing changed, from here */

/* The selection (phase F): the tools, the adjustments, the effects, Cut and Copy change or take only the pixels
   inside it: a rectangle (w 0: none, all of the picture), and a shape in it (mask: w by h bytes, not 0 where
   selected; the caller's, kept while it is the selection; NULL: the whole rectangle). pd_oval_mask: an ellipse's
   shape, filling w by h (malloc'd). pd_wand: the pixels of the current layer like the one at (x, y), within
   `tolerance` in every channel, those that touch it or (global) all of them in the picture, as a shape
   (malloc'd) in its rectangle (*rx ...); NULL: none, or no memory. pd_mask_clear: every layer made clear in the
   rectangle where mask is 0 (a crop to a shape). */
void pd_clip(struct pd_doc *d, int x, int y, int w, int h, const unsigned char *mask);
unsigned char *pd_oval_mask(int w, int h);
unsigned char *pd_wand(const struct pd_doc *d, int x, int y, int tolerance, int global, int *rx, int *ry, int *rw, int *rh);
void pd_mask_clear(struct pd_doc *d, int x, int y, int w, int h, const unsigned char *mask);

/* The tools: colours are 00RRGGBBh, places are pixels (any, clipped), size is a round tip's width (1 a pixel). */
void pd_dot(struct pd_doc *d, int x, int y, unsigned colour, int size);
void pd_stamp(struct pd_doc *d, const unsigned char *mask, int w, int h, int x, int y, unsigned colour);       /* the
                                           pixels where mask (w by h bytes, its corner at x, y) isn't 0: text's */
void pd_line(struct pd_doc *d, int xa, int ya, int xb, int yb, unsigned colour, int size);
/* A rectangle and an ellipse between two corners (either way round), an outline `size` wide (0: none) in
   colour, filled with `fill` unless that is PD_NONE. */
#define PD_NONE 0xFF000000u
#define PD_CLEAR 0xFE000000u            /* as a colour: the pixels made clear (an eraser's on a layer over another) */
void pd_rect(struct pd_doc *d, int xa, int ya, int xb, int yb, unsigned colour, int size, unsigned fill);
void pd_ellipse(struct pd_doc *d, int xa, int ya, int xb, int yb, unsigned colour, int size, unsigned fill);
/* A rectangle with its corners rounded, `radius` pixels (at most half its shorter side), as pd_rect draws. */
void pd_rrect(struct pd_doc *d, int xa, int ya, int xb, int yb, unsigned colour, int size, unsigned fill, int radius);
/* A gradient over the layer (the selection, if there is one) from c1 at (xa, ya) to c2 at (xb, yb): along that
   line, the same across it (beyond the ends, the end's colour); radial: by the distance from (xa, ya). */
void pd_gradient(struct pd_doc *d, int xa, int ya, int xb, int yb, unsigned c1, unsigned c2, int radial);
/* The pixels that touch (x, y) and are within `tolerance` of its colour in every channel (0: the same) take
   colour: how many did. */
long pd_fill(struct pd_doc *d, int x, int y, unsigned colour, int tolerance);
long pd_fill_ex(struct pd_doc *d, int x, int y, unsigned colour, int tolerance, int global);  /* global: every
                                           pixel within the tolerance of (x, y)'s colour, touching it or not */
unsigned pd_get(const struct pd_doc *d, int x, int y);  /* what shows there (00RRGGBBh); outside: 0 */

/* Layers. A new one is clear, over the current one, and current; a copy likewise. Delete takes the current one
   away (not the only one). Move changes it over with the one above (up) or under it. Merge puts the current one
   down onto the one under it, as it shows (its opacity and its mode), and takes it away. 0, or -1 with nothing
   changed. */
int pd_layer_add(struct pd_doc *d);
int pd_layer_copy(struct pd_doc *d);
int pd_layer_delete(struct pd_doc *d);
int pd_layer_move(struct pd_doc *d, int up);
int pd_layer_merge(struct pd_doc *d);
void pd_layer_set(struct pd_doc *d, int i, int visible, int opacity);  /* shown or not; 0 to 255 (-1: as it is) */
void pd_layer_mode(struct pd_doc *d, int i, int mode);                  /* PD_NORMAL ... */
const char *pd_mode_name(int mode);     /* "normal", "multiply" ... (what the app's lines say) */
/* The picture as it shows, over a plain ground and not the chequered one (to save it): out is w by h pixels
   (paper PD_NONE: no ground, AARRGGBBh as the layers make it, what is clear clear). */
void pd_render(const struct pd_doc *d, unsigned *out, unsigned paper);

/* The whole picture (every layer) turned a quarter right (PD_RIGHT) or left, or flipped across or over. 0, or
   -1 with nothing changed (no memory). pd_turn_back: the turn that undoes one. */
enum { PD_RIGHT = 1, PD_LEFT, PD_ACROSS, PD_OVER };
int pd_turn(struct pd_doc *d, int how);
int pd_turn_back(int how);

/* Adjustments: the current layer's colours changed in a rectangle (clipped; what is clear stays clear). Invert;
   black and white (each pixel its brightness); sepia; brightness (a: -100 darkest to 100) and contrast (b: -100
   none to 100 twice as much), together. pd_adjust_ex takes three values (v), for these and the rest:
   auto level (each channel stretched so that the darkest of it there is 0 and the lightest 255, a two-hundredth
   of the pixels at each end left out as stray), hue and saturation (v: the hue turned by -180 to 180 degrees, the
   saturation 0 to 200 per cent, the lightness -100 to 100), levels (v: what becomes black, 0 to 254; what becomes
   white, 1 to 255; the gamma in hundredths, 10 to 999: more than 100 lightens the middle) and posterize (v[0]:
   2 to 64 levels of each channel). */
enum { PD_INVERT = 1, PD_GREY, PD_SEPIA, PD_BRIGHT, PD_AUTOLEVEL, PD_HUESAT, PD_LEVELS, PD_POSTERIZE };
void pd_adjust(struct pd_doc *d, int kind, int a, int b, int x, int y, int w, int h);
void pd_adjust_ex(struct pd_doc *d, int kind, const int *v, int x, int y, int w, int h);
/* Curves: pd_curve makes map (256 values) from n points of a curve (xs rising, the first at 0, the last at 255;
   the values ys 0 to 255), smooth through them (a cubic between each two, its slopes from the points beside
   them: Catmull and Rom's), in whole numbers; pd_adjust_map puts every channel of the current layer through it,
   in a rectangle as pd_adjust does. */
void pd_curve(const int *xs, const int *ys, int n, unsigned char *map);
void pd_adjust_map(struct pd_doc *d, const unsigned char *map, int x, int y, int w, int h);

/* Effects: the current layer's pixels in a rectangle (clipped; what is clear stays clear) made from their
   neighbours as they were. Blur (amount: how far, 1 to 12 pixels each way), sharpen, emboss (lit from the top
   left; grey where nothing changes), edges (bright where the colour changes), pixelate (amount: a block's side,
   2 to 64). pd_effect_ex takes two values (v), for these and the rest:
     gaussian blur (v[0]: how far it reaches, 1 to 100 pixels: three box blurs one after another);
     motion blur (v[0]: its direction, 0 to 359 degrees anticlockwise from the right; v[1]: how long, 1 to 200
       pixels, about the pixel);
     zoom blur (v[0]: 1 to 100, how far towards the rectangle's middle each pixel is smeared, per cent);
     add noise (v[0]: how much, 0 to 100; v[1]: how coloured, 0 to 100 per cent: the same noise each time for
       the same picture and rectangle);
     reduce noise (v[0]: 1 to 10 pixels each way; v[1]: 0 to 100 per cent of the way to the median) and median
       (v[0] likewise; v[1]: the percentile, 0 to 100: 50 the median, 0 the darkest, 100 the lightest), each
       channel by itself;
     oil painting (v[0]: the brush, 1 to 8 pixels each way; v[1]: 2 to 64 levels of brightness: each pixel the
       mean of the commonest level round it);
     pencil sketch (v[0]: the tip, 1 to 20 pixels: grey lines on white where the picture changes);
     twist (v[0]: -720 to 720 degrees at the middle of the rectangle, less further out, none at the circle in it);
     tile reflection (v[0]: a tile's side, 4 to 200; v[1]: its curvature, -100 a mirror to 100);
     relief (v[0]: where the light is from, 0 to 359 degrees: the picture's own colours, lit).
   Twist and tile reflection move whole pixels (what is clear too); the rest keep each pixel's alpha. 0, or -1
   with nothing changed (no memory). */
enum { PD_BLUR = 1, PD_SHARPEN, PD_EMBOSS, PD_EDGES, PD_PIXELATE, PD_GAUSSIAN, PD_MOTION, PD_ZOOM, PD_NOISE,
       PD_DENOISE, PD_MEDIAN, PD_OIL, PD_SKETCH, PD_TWIST, PD_TILES, PD_RELIEF };
int pd_effect(struct pd_doc *d, int kind, int amount, int x, int y, int w, int h);
int pd_effect_ex(struct pd_doc *d, int kind, const int *v, int x, int y, int w, int h);

/* DOS-era pictures (phase F): the picture reduced to a palette of 256 colours or fewer, for VGA work and DOS
   games, and saved as 8 bits where the kind of file allows it.
   pd_flatten_all: every layer merged into one as the picture shows (what is clear: paper, 00RRGGBBh; PD_NONE:
   clear stays clear). 0, or -1.
   pd_palette_optimal: the current layer's colours as at most n (median cut: the colours, five bits of each
   channel, split again and again at the middle of the widest part; each part its colours' mean): how many.
   pd_palette_vga: the VGA's own 256 colours as its BIOS sets them (EGA's 16, 16 greys, nine rings of 24 hues,
   8 black); n 16: EGA's 16 alone.
   pd_palette_read: a palette file's colours (JASC's text PAL, RIFF's PAL, or an 8-bit PCX's own 256): how many,
   or 0 if it is none of those.
   pd_reduce: each pixel of the current layer (what is clear stays clear) the nearest colour of pal, dithered
   (Floyd and Steinberg's: what each pixel is off by shared out over the pixels after it) or not; pal is then the
   picture's (d->pal). 0, or -1 (no memory).
   pd_indices: the picture as it shows, each pixel its colour's place in d->pal (malloc'd, w by h bytes), or NULL
   if a pixel is not one of them (drawn on since) or there is no palette. */
int pd_flatten_all(struct pd_doc *d, unsigned paper);
int pd_palette_optimal(const struct pd_doc *d, int n, unsigned *pal);
int pd_palette_vga(unsigned *pal, int n);
int pd_palette_read(const unsigned char *data, unsigned long len, unsigned *pal);
int pd_reduce(struct pd_doc *d, const unsigned *pal, int n, int dither);
unsigned char *pd_indices(const struct pd_doc *d, unsigned paper);

/* The whole picture another size. pd_resize: every layer scaled (smooth: each new pixel from the four old ones
   round where it falls; else from the nearest). pd_canvas: the picture as it is on a canvas nw by nh, at the
   place ax, ay say (0 the left or top, 1 the middle, 2 the right or bottom): what falls outside is cut off,
   what is new is `paper` on the bottom layer and clear on the others. 0, or -1 with nothing changed. */
int pd_resize(struct pd_doc *d, int nw, int nh, int smooth);
int pd_canvas(struct pd_doc *d, int nw, int nh, int ax, int ay, unsigned paper);
/* A part of the picture. pd_crop: the picture cut down to the rectangle (clipped to it; -1: nothing of it is
   in the picture). pd_copy: the current layer's pixels there (AARRGGBBh, malloc'd; the rectangle clipped, its
   size as taken in *w, *h; NULL: none). pd_paste: such pixels as a new layer over the current one, their
   corner at x, y (what falls outside is not kept), the rest of the layer clear. */
int pd_crop(struct pd_doc *d, int x, int y, int w, int h);
unsigned *pd_copy(const struct pd_doc *d, int x, int y, int *w, int *h);
int pd_paste(struct pd_doc *d, const unsigned *px, int w, int h, int x, int y);

/* The whole picture kept, for a step that changes all of it (a resize, a canvas, a layer added or taken away):
   pd_keep copies it, its layers and what they are; pd_swap changes what is kept and what the picture is over
   (undo, and redo again). */
struct pd_kept {
    int w, h, n, cur;
    struct pd_layer layer[PD_LAYERS];
    int npal;
    unsigned pal[256];
};
struct pd_kept *pd_keep(const struct pd_doc *d);
int pd_swap(struct pd_doc *d, struct pd_kept *k);       /* 0, or -1 (no memory for what shows: nothing changed) */
void pd_kept_free(struct pd_kept *k);
unsigned pd_kept_bytes(const struct pd_kept *k);

/* A step to undo: the current layer's pixels in a rectangle, before and after. pd_before copies the layer (as
   a tool begins); pd_step makes the step of what the tools changed since pd_clean (NULL: nothing did, or no
   memory) and frees the copy; pd_apply puts the before (undo) or the after back and flattens. */
struct pd_step {
    int layer, x, y, w, h;
    unsigned *before, *after;
};
unsigned *pd_before(const struct pd_doc *d);
struct pd_step *pd_step(struct pd_doc *d, unsigned *before);
void pd_restore(struct pd_doc *d, const unsigned *before);      /* the copy put back where the tools changed (a
                                           shape being dragged out is drawn anew at each move); then clean */
void pd_apply(struct pd_doc *d, const struct pd_step *s, int redo);
void pd_step_free(struct pd_step *s);
unsigned pd_step_bytes(const struct pd_step *s);
#endif
