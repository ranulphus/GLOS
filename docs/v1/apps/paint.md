# Images and Paint: plan (GLOS v1, phase A)

**Today: Images, a viewer.**
- **Formats:** PNG, JPEG, BMP, GIF (its first frame), TGA, PNM (stb_image), PCX (its own).
- **Viewing:** fitted or at a zoom, the folder's next and previous picture, dithered on an 8-bit desktop.

**In v1 (the owner's choice, 2026-11-06): two programs.**
- **Images stays the viewer:** light and quick to open, grown as below.
- **Paint is a new editor** after Paint.NET: layers, tools, adjustments, effects, undo. Images opens the picture in
  it with Edit (E, or a toolbar button); Paint can also be started on its own or from Files' "Edit".
- **They share their code:** the decoders, the tiled image, the filmstrip and the view are one library in both, so
  a picture looks the same in each.

## What it does

- **Images, the viewer, as today and more:**
  - full screen and a slideshow;
  - rotate by 90 degrees without loss (JPEG too, by re-encoding at the same quality, or a lossless path where the
    decoder allows: settled in C);
  - a picture's details (size, depth, format, date);
  - a filmstrip of the folder's pictures, loaded as they come.
- **Images:** any size memory allows, in 32-bit RGBA internally, kept as tiles so that big ones don't need one huge
  block; on an 8-bit or 16-bit desktop shown dithered.
- **Layers:** add, delete, duplicate, merge down, reorder, hide, opacity, the blend modes Paint.NET has (normal,
  multiply, additive, screen, overlay, difference, lighten, darken).
- **Tools:**
  - **Selecting:** rectangle, ellipse, lasso, magic wand (tolerance, global); move a selection or its pixels.
  - **Drawing:** pencil, brush (size, hardness, antialiasing), eraser, bucket fill (tolerance), gradient (linear,
    radial), line and curve, rectangle, ellipse, rounded rectangle (outline, fill, both).
  - **The rest:** text (the system's fonts, and fonts from files where loaded), colour picker, clone stamp, recolour,
    zoom and pan.
- **Colours:** a palette, primary and secondary colours, a colour dialog (RGB, HSV, hex, alpha), recent colours.
- **The image:** resize (nearest, bilinear, bicubic), canvas size, rotate and flip, crop to the selection.
- **Adjustments:** auto level, brightness and contrast, hue and saturation, levels, curves, invert, black and white,
  sepia, posterize.
- **Effects:** blur (gaussian, motion, zoom), sharpen, noise (add, reduce, median), artistic (oil paint, pencil
  sketch, ink), distort (pixelate, tile reflection, twist), edge detect, emboss, relief.
- **History:** undo and redo of every step, as a list to click back through, kept in memory and spilled to disk for
  big images.
- **Files:**
  - **In:** PNG, JPEG, BMP, GIF, TGA, PNM, PCX.
  - **Out:** PNG, BMP, PCX, and JPEG (quality chosen).
  - **Layers:** Paint's own layered format (PNG pieces in a ZIP, as OpenRaster does), so layers survive saving.
- **The clipboard:** copy and paste pictures (CLIP's image format), paste as a new layer or a new picture.
- **Several pictures at once** (toolkit-parity-plan.md 5, steps M3 and M6, 2026-12-16): each a child window of the
  toolkit's MDI area, maximised alone as Paint's window always was; New, Open, Paste as New Picture, and a picture
  handed to the running Paint (Images' Edit, Files' Open of a kind Paint has) each a picture of its own; the Window
  menu; View's Keep Session.
- **DOS-era touches:** a picture reduced to 256 or 16 colours, with a palette chosen (an optimised palette, the VGA's
  default, a file's), dithered or not, for DOS games and VGA work.

## How it looks

```
+------------------------------------------------------------------+
| File Edit View Image Layers Adjustments Effects Help             |
| [New][Open][Save] | [Undo][Redo] | [Crop][Resize] | zoom [100% v] |
+----+----------------------------------------------+--------------+
|Sel |                                              | Layers       |
|Lso |                                              | [x] Text     |
|Wnd |               the picture                    | [x] Layer 2  |
|Brs |                                              | [x] Background|
|Fil |                                              +--------------+
|Txt |                                              | History      |
|... |                                              | Brush        |
+----+----------------------------------------------+ Fill         |
| [prim][sec] palette .....................        |              |
| 640 x 480 | 100% | x 312 y 140 | 1 layer selected                 |
+------------------------------------------------------------------+
```

## From toolkit 2

- **Panels:** dockable panels (tools, layers, history, colours, the IDE's docking too), splitters, the toolbar with
  drop-downs.
- **The canvas:** a canvas widget with scrolling, zoom, and a pointer of the tool's (the API's cursors), with the
  mouse captured during a stroke.
- **Dialogs:** a colour dialog (RGB, HSV, hex, alpha), a font dialog (for the text tool), a preview in each
  adjustment's and effect's dialog, the progress dialog.
- **Helpers:** the undo framework (a history list), background work on the app's threads (effects, saving).

## From API 2.0

- **DRAW:** pixels shown in the desktop's format, fast blits of the visible part.
- **INPUT:** the mouse with its buttons, wheel (zoom with Ctrl), capture while dragging; graphics tablets aren't
  planned.
- **WIN:** cursors (the tool's own: crosshair, brush outline, fill bucket, hand).
- **CLIP:** an image format (32-bit RGBA, with a size), and PNG bytes for apps that want a file format.
- **DND:** pictures dropped on the window open; a layer dragged to Files saves it.
- **THREAD:** effects, decoding and saving off the window's thread, with progress.
- **FS:** long file names, the folder's pictures listed as they load (the filmstrip).

## Libraries

- **Decoding:** stb_image (public domain / MIT), as today.
- **Encoding:** stb_image_write (public domain / MIT) for PNG, BMP and JPEG (PCX GLOS's own).
- **The layered format:** miniz (MIT) for its ZIP.
- **The tools and effects:** GLOS's own.

## CPU floor

- **A 486DX2** for viewing, drawing and the simple adjustments on pictures up to 640x480.
- **A Pentium II** for effects on big pictures, gaussian blur and resampling at large sizes (they run in the
  background with progress, and work, slower, on a 486).
- **MMX inner loops** where they matter (blur, blend modes, resampling): measured on the P4.

## Tests

- **Host:** each tool and effect on test pictures against stored results (pixel exact for the deterministic ones);
  the formats read and written, round-tripped; layers and the layered format; GUI scripts of a drawing session at 8,
  16 and 32 bits.
- **Loop A smoke:** open a 2,000x2,000 JPEG and show it at once (decoded in the background, the first screen
  first); a blur with progress; copy a picture to the clipboard and paste it into a new one.
- **The P4:** effects' timings at real speed; the 486 floor on 86Box's 486.

## Open points

- **Tablets:** none planned; a serial or USB tablet would be a later device class.

## As built (2026-12-14)

Paint is `apps/paint`: `paint.c` the window, `paintdoc.c` the picture and everything done to it (host-tested by
itself: `tests/host/paint_test.c`), `paintora.c` its layered files. Phase E built its first part (`docs/v1/phase-e.md`):
pencil, brush, eraser, line, rectangle, ellipse, fill, picker, rectangle select, text; layers (add, duplicate,
delete, up, down, merge down, shown, opacity); invert, black and white, sepia, brightness and contrast; blur,
sharpen, emboss, find edges, pixelate; turn and flip, resize, canvas size, crop; undo and redo; PNG, BMP, PCX and
JPEG out. Phase F added the rest of this plan's editor:

- **Blend modes:** normal, multiply, additive, screen, overlay, difference, lighten, darken. The layers are put
  together from clear (W3C's compositing) and then onto the chequered ground or the paper, so the ground is no
  layer to blend with; Merge Down merges in the top layer's mode. Layers' **Properties** (F4, or Enter or a double
  click in the list): name, blend mode, opacity, shown; the list says a mode other than normal.
- **Adjustments:** Hue and Saturation (Ctrl+Shift+U), Levels (Ctrl+L: black, white, gamma), Posterize
  (Ctrl+Shift+P), Auto Level (Ctrl+Shift+L: each channel stretched, a two-hundredth left out at each end) and
  Curves (Ctrl+M: up to 16 points, a smooth curve through them; worked by the mouse or the keys, as its dialog
  says). Values are asked in a dialog of spins that keeps them for the next time.
- **Effects** (in Paint.NET's groups; the five of phase E keep their letters): Gaussian Blur (three box blurs:
  as quick at a radius of 100 as of 1), Motion Blur, Zoom Blur, Add Noise (the same noise each time for the same
  picture), Reduce Noise and Median (a sliding count of each channel's values), Oil Painting, Pencil Sketch, Twist,
  Tile Reflection, Relief.
- **Whole numbers:** every effect and adjustment is worked in whole numbers (a sine table, integer square roots,
  fixed-point log2 and 2^x for the gamma), so the host's goldens and GLOS's pictures are one picture.
- **DOS-era pictures:** Image's **Reduce Colours** flattens the picture and reduces it to 256 or 16 colours: the
  best for it (median cut on five bits a channel, a box's colour the mean of its exact colours, so a picture of
  few colours keeps them), the VGA's own as its BIOS sets them (EGA's 16 for 16), or a palette file's (JASC's or
  RIFF's .PAL, or an 8-bit PCX's 256); dithered (Floyd and Steinberg's) or not. The palette is then the picture's:
  saved as PCX or BMP it is written as 8 bits while every pixel is one of its colours (24 bits once drawn on in
  another), and an 8-bit PCX opened keeps its palette so. Image's **Flatten** (Ctrl+Shift+F) merges the layers,
  keeping what is clear.
- **Tools:** Gradient (G: from the button's colour to the other; Tools' Radial Gradient for one out from a point),
  Magic Wand (W), Ellipse Select (Shift+S), Rounded Rectangle (Shift+R: corners of 10 pixels; outline, fill or
  both). The Fill and the Magic Wand take a tolerance (the tip's spin is the tolerance for those two, per cent;
  [ and ] by five) and Tools' Global Flood Mode (all the pixels alike, touching or not).
- **The selection** is a rectangle or a shape in it (the ellipse's, the wand's), marked by dashes along its edges;
  every tool, adjustment and effect, Cut and Copy change or take only what is selected (the rectangle's was not
  kept to before), and Crop to Selection of a shape leaves what is outside it clear.
- **Layered files:** OpenRaster (.ORA), opened and saved, so that layers survive: the mimetype first and stored,
  `stack.xml` (each layer's name, opacity, visibility and blend mode as SVG names it), `data/layerN.png` with
  alpha, `mergedimage.png` and `Thumbnails/thumbnail.png`; layers at places, groups (read as their layers) and
  modes Paint has not (normal) are read from other programs' files. The ZIP is `apps/shared/arc.c`'s
  (`arcw_store`, new, writes a file stored as it is); the PNGs `picfile.c`'s.
- **History:** View's **History** (F6), a panel under the layers: every step, the undone greyed; a row chosen
  undoes or redoes to it (the toolkit's `gui_undo_list`). Hidden at first.
- **Toolkit:** `gui_image_view_mask` (a selection of any shape on the image view); four glyphs (gradient, wand,
  select-ellipse, rounded-rect).
- **Size:** PAINT.EXE was 702 KB before phase F's part and is 861 KB after it, most of that (some 120 KB) the
  archive code OpenRaster's ZIPs bring, as Files has it.
- **Tests:** `paint_test` (each new function on small pictures, exact pixels or tolerances), `paint_ora_test`
  (layers saved and read back pixel for pixel, the ZIP's form, another program's file), `arcw_test` (stored
  entries); GUI scripts `paint-blend`, `paint-adjust`, `paint-curves`, `paint-effects2`, `paint-reduce`,
  `paint-tools`, `paint-ora`, `paint-history`, at 8, 16 and 32 bits on the host. Their Loop A runs are owed.

**Left for later:**

- **Set aside for now (the owner's list):** pictures kept as tiles (a layer is one block, at most 4,096 pixels a
  side) and the history spilled to disk; the clone stamp; the lasso; the curve tool; text from font files; the
  viewer's part (full screen, slideshow, lossless turns of a JPEG, a picture's details, the filmstrip: Images').
- **The rest of the plan not built:** moving a selection or its pixels; the brush's hardness and antialiasing;
  recolour; the ink effect; bicubic resizing; JPEG's quality asked; previews in the dialogs; effects and saving on a
  thread with progress; MMX inner loops; 16 colours as 4-bit files (they are written as 8 bits); a palette saved to
  a file; the Loop A smoke and the P4 and 486 timings.
