/* The toolkit's structures as an app sees them (docs/v1/shared-toolkit-plan.md 5.4): one variable of each type,
 * so that DJGPP's gcc with -g writes every structure's layout into this file's DWARF. tools/mkshlib.py reads
 * that (i586-pc-msdosdjgpp-objdump --dwarf=info) and compares it with sdk/gui/abi.txt under each structure's
 * rule. Never linked into anything: compiled by mkshlib.py alone.
 *
 * Each variable's name carries its structure's rule: abi__KIND__NAME.
 *   grow_at_end         the toolkit's, apps read and write their fields: fields keep their offsets, new ones
 *                       only at the end (and what they embed)
 *   filled_by_callback  the toolkit's, filled by the app's callback: as above, and the toolkit clears each
 *                       before the call, so an older app leaves the new fields 0
 *   frozen              the app's, read by the toolkit: size and layout fixed at 1.0; more is a new structure
 *                       (its size first) and a new function
 *   opaque              declared, never defined in the headers: stays so (a pointer here)
 * A new structure in gui.h (or the other export headers: gfx.h, ttf.h) is added here with its rule, then
 * `tools/mkshlib.py --write-abi`. */
#include <stddef.h>
#include "glos/gui.h"
#include "glos/ttf.h"

#define ABI(kind, s) struct s abi__##kind##__##s
#define ABI_OPAQUE(s) struct s *abi__opaque__##s

/* The toolkit's, apps read and write their fields (5.4's first row), and what they embed. */
ABI(grow_at_end, gui_widget);
ABI(grow_at_end, gui_window);
ABI(grow_at_end, gui_ev);
ABI(grow_at_end, glos_pixels);          /* (the API's: its size first) in gui_window */
ABI(grow_at_end, glos_format);          /* ... in glos_pixels */
/* gfx_surface, gfx_region and gfx_rect are in 5.4's first row too, but apps make their own and hand them to the
   toolkit (paint.c and ski.c their surfaces; rectangles everywhere: gui_draw_box): the app's as well, so the
   third row's rule, the stricter. gfx_fmt is in gfx_surface, and apps make their own (gfx_init's). */
ABI(frozen, gfx_surface);
ABI(frozen, gfx_region);
ABI(frozen, gfx_rect);
ABI(frozen, gfx_fmt);
/* Not in 5.4's table: the toolkit's, apps read them. */
ABI(grow_at_end, gui_viewport);         /* given to a canvas view's draw */
ABI(grow_at_end, gui_wclass);           /* gui_wclass_at and _find's (the form designer's) */
ABI(grow_at_end, gui_wprop);            /* ... and their properties (gui_wprop_at) */
ABI(grow_at_end, glos_theme);           /* gui_theme's (the API's THEME: its size first): 1 KB room (5.2) */
ABI(grow_at_end, gfx_font);             /* gui_font's, gfx_font_ui's, gui_font_rom's */

/* The toolkit's, filled by the app's callback (5.4's second row). */
ABI(filled_by_callback, gui_vrow);
ABI(filled_by_callback, gui_tnode);
ABI(filled_by_callback, gui_tile);
ABI(filled_by_callback, gui_cell);      /* (parity plan G1) a grid's cell */
ABI(filled_by_callback, gui_item);      /* (parity plan S5) an owner-drawn item, told to the app's draw and measure */

/* The app's, read by the toolkit (5.4's third row). */
ABI(frozen, gui_model);
ABI(frozen, gui_tmodel);
ABI(frozen, gui_tiles_model);
ABI(frozen, gui_file_opts);
ABI(frozen, gui_dirent);
ABI(frozen, gui_found);
ABI(frozen, gui_find);
ABI(frozen, gui_tour_step);
ABI(frozen, gui_term_cb);
ABI(frozen, gui_print);
ABI(frozen, gui_fontspec);
ABI(frozen, gui_about);
ABI(frozen, gui_class);
/* Not in 5.4's table: the app's. */
ABI(frozen, gui_prop);                  /* gui_prop_add and _set's */
ABI(frozen, gui_sb);                    /* in an app's own widget (gui_sb_draw, _event, _clamp) */
ABI(frozen, gui_column);                /* (parity plan G1) a grid's columns, in an array, their size first */
ABI(frozen, gui_grid_model);            /* (G1) a grid's model, its size first */
ABI(frozen, gui_value);                 /* (parity plan B1) a bound value of the app's own, its size first */
ABI(frozen, gui_member);                /* (B3) a table's members, in an array stepped through by its member_size */
ABI(frozen, gui_table);                 /* (B3) an array of the app's elements, its size first */
ABI(frozen, ttf);                       /* (parity plan R1) the TrueType reader's (include/glos/ttf.h): the app's, */
ABI(frozen, ttf_sink);                  /* ... which the reader fills and reads */
ABI(frozen, gui_rformat);               /* (parity plan R2) a rich-text document's character format, its size first */
ABI(frozen, gui_rpara);                 /* (R2) ... a paragraph format, its size first */
ABI(frozen, gui_rpic);                  /* (R2) ... a picture, its size first */
ABI(frozen, gui_about2);                /* (parity plan S7) About's second form, its size first */
ABI(frozen, gui_tour_step2);            /* (parity plan S9) a tour's steps with pictures, in an array, their size first */

/* Opaque (5.4's fourth row), and the ones the table doesn't name. */
ABI_OPAQUE(gui_node);
ABI_OPAQUE(gui_dir);
ABI_OPAQUE(gui_menu);
ABI_OPAQUE(gui_task);
ABI_OPAQUE(gui_cmd);
ABI_OPAQUE(gui_menubar);
ABI_OPAQUE(gui_undo);
ABI_OPAQUE(gui_rdoc);
ABI_OPAQUE(gui_ext);                    /* gui_widget's ext: the toolkit's own record (sdk/gui/guiint.h; the parity
                                           plan's shared ground) */
ABI_OPAQUE(gui_style);                  /* a style (the parity plan's 6, step S1: gui_style_new) */
ABI_OPAQUE(gui_binder);                 /* a window's bindings (the parity plan's 4, step B1: gui_binder) */
ABI_OPAQUE(gui_rtext);                  /* a rich-text document (the parity plan's 1, step R2: sdk/gui/rtext.c) */
ABI_OPAQUE(gui_mdi);                    /* gui_window's mdi: an MDI child's or an MDI parent's area's record (the parity
                                           plan's 5, step M2: sdk/gui/mdi.c) */
