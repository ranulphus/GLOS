/* PAINT's layered pictures (phase F): OpenRaster (.ORA), a ZIP of PNG pieces as GIMP, Krita and MyPaint write it,
   so that a picture's layers survive saving: its mimetype first and stored as it is, stack.xml (the picture's size
   and each layer's name, place, opacity, whether it shows and its blend mode, the top one first), a PNG of each
   layer under data/, mergedimage.png (the picture as it shows) and Thumbnails/thumbnail.png (the same, at most
   256 pixels a side). The ZIP is apps/shared/arc.c's, the PNGs picfile.c's (stb's). */
#ifndef PAINTORA_H
#define PAINTORA_H

#include "paintdoc.h"

int ora_is(const char *path);                           /* by its name's end */
/* The picture written: 0, or -1 (the file couldn't be written), -3 (no memory). */
int ora_save(const char *path, const struct pd_doc *d);
/* A picture read: NULL and *err -1 (no such file, or no OpenRaster), -2 (more layers than Paint has, or too
   large), -3 (no memory). Groups of layers are read as the layers in them. */
struct pd_doc *ora_load(const char *path, int *err);
#endif
