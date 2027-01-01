/* The toolkit's own (sdk/gui; include/glos/gui.h is the app's side). */
#ifndef GUIINT_H
#define GUIINT_H
#include <stdlib.h>
#include <string.h>

#include "glos/gui.h"

#define GUI_PAD      6                  /* a window's edge to its widgets */
#define GUI_GAP      6                  /* between widgets */
/* Heights by the UI font's (toolkit 2, C1b): with the normal size (14 rows) these are the 22, 20 and 16 pixels
   they always were; the small and the large size (12 and 17 rows) make them smaller and larger. */
#define GUI_BTN_H    (gui_font->height + 8)
#define GUI_BTN_W    (gui_font->height * 5 + 2) /* a button's width at least (72) */
#define GUI_FIELD_H  (gui_font->height + 6)
#define GUI_ROW_H    (gui_font->height + 2)     /* a list's row, a tree's, a menu's item less its gap */
#define GUI_DBLCLICK 500                /* milliseconds (step B makes it a setting) */

/* Classes the toolkit's files share. */
extern const struct gui_class gui_box_class, gui_label_class, gui_button_class, gui_menubar_class, gui_status_class,
    gui_field_class, gui_tabs_class;
void gui_fonts_start(const char *argv0);        /* (fonts.c) the UI's fonts of the theme's text size, and with
                                                   [display] font_smoothing their coverage (SMOOTH.DAT) */
void gui_fonts_apply(void);                     /* ... again, the theme having changed */
void gui_field_changed(struct gui_widget *w);          /* its text was set: the caret at its end */
void gui_tabs_step(struct gui_widget *tabs, int by);

/* A box (gui_vbox, gui_hbox; the window's root). */
struct gui_box {
    struct gui_widget w;
    int vertical, gap, pad;
    unsigned bg;                        /* GFX_NONE: its parent's background shows; GUI_BG(role): the theme's
                                           colour of that role, as it is when the box is drawn */
};
#define GUI_BG(role) (0xFE000000u | (unsigned)(role))
#define GUI_BG_RGB(v) (((v) & 0xFF000000u) == 0xFE000000u ? GUI_ROLE((v) & 0xFFu) : (v))

/* ---- core.c: the extension record (docs/v1/toolkit-parity-plan.md, "Shared ground"): what a widget has that few
   widgets do, in a record of the toolkit's own that gui_widget's ext points at (ext took the first of its spare
   words: the toolkit's rule, docs/v1/shared-toolkit-plan.md 5.4). gui_ext_of makes it when it is first wanted; it is
   freed with the widget, and a widget with none has ext NULL and costs nothing more. No app sees it (opaque), so it
   grows as it likes: the style came with the parity plan's step S1, the check and its error come with V3, the
   binding with B1, the owner-drawing hooks with S5. */
struct gui_ext {
    struct gui_style *style;            /* (S1) its style (gui_set_style: one of its counts), or NULL */
    unsigned gen;                       /* the style's generation it was laid out and drawn with */
    unsigned swept;                     /* (a window's root's) gui_style_epoch when the window was last swept */
    char *tmpl;                         /* (V2) a field's template (gui_field_template, include/glos/config.h's), or
                                           NULL: none */
    char *allow;                        /* (V2) the characters a field takes (gui_field_allow, UTF-8), or NULL: any */
    int limit;                          /* (V2) the most characters a field takes (gui_field_limit), 0: any */
    gui_check_fn check;                 /* (V3) its check (gui_set_check), or NULL */
    void *check_ctx;                    /* ... and the check's ctx */
    char *why;                          /* (V3) the reason its mark shows (malloc'd), or NULL: no mark */
    unsigned char app_error;            /* (V3) the mark is the app's (gui_error), not its check's */
    unsigned char mark_drawn;           /* (V3) its class drew the mark this time (draw_tree draws it for one that
                                           doesn't) */
    unsigned char touched;              /* (V3) its value has changed (GUI_ON_CHANGE, _SELECT): checked as it is left */
    char *status_was;                   /* (V3, a status bar's) its text before a mark's reason was put there ... */
    char *status_put;                   /* ... and the reason put there (NULL: none) */
    struct gfx_rect outer;              /* (S2, while edged) its whole rectangle, as its parent placed it */
    unsigned char edged;                /* (S2) 1: its style has a border or padding, and w->r is what is inside them
                                           (gui_place's) */
    unsigned char border, bw;           /* (S2, while edged) its border's kind (GUI_BORDER_) and width */
    unsigned *pic;                      /* (S3) its style's picture scaled for its ground (stretched or covering: the
                                           ground's size; zoomed: the fitted size), or a small one tiled into a block
                                           (64 pixels or more a side), or NULL */
    unsigned pic_key;                   /* ... made from the picture gui_style_picture gave that key ... */
    int pic_w, pic_h;                   /* ... for a ground this size (a block: the block's) */
    unsigned char shape;                /* (S4, while edged) its style's shape (GUI_SHAPE_): hit_edged asks it */
    struct gfx_rect shown;              /* (S4, a button with GUI_SHAPE_PICTURE) where its class last drew its
                                           picture: what the mouse hits */
    void (*left)(struct gui_widget *w); /* (G2, a grid's editor) told as the keyboard leaves it (gui_check_left) */
    struct gui_binder *bind;            /* (B1) the binder w is bound in (bind.c: its bindings there are w's), or NULL */
    struct gui_binder *binders;         /* (B1, a window's root's) its window's binders, freed with it */
    struct gui_owner *own;              /* (S5) its items drawn by the app (gui_owner_draw), or NULL */
    struct gui_style **styles;          /* (S6, a window's root's) the style sections of the resource it was made from
                                           (named, each counted once here: gui_style_named finds them, gui_save writes
                                           them), let go of with it */
    int nstyles;
};
struct gui_ext *gui_ext_of(struct gui_widget *w);       /* w's record, made if it has none (NULL: no memory) */
/* ---- check.c (V3): checks and their marks */
#define GUI_MARK_W 18                   /* the room a mark's glyph takes at a widget's right end inside its frame */
int gui_marked(const struct gui_widget *w);     /* its mark shows */
/* w's mark, if it has one: frame (NULL: w->r) in the theme's error colour, and the error glyph inside it ending at x
   right (its right edge, exclusive; 0, or no room left of it: none). A class that leaves its text GUI_MARK_W
   narrower for the glyph draws it at the end of its own drawing; draw_tree draws it for the others, at w's right. */
void gui_mark_draw(struct gui_widget *w, struct gfx_surface *s, const struct gfx_rect *frame, int right);
const char *gui_tip_of(struct gui_widget *w);   /* its tooltip: its mark's reason, else its own (NULL: none) */
void gui_check_left(struct gui_widget *left, struct gui_widget *to);   /* (gui_focus) the keyboard went from left
                                                   (NULL: nothing) to `to`: left checked, the status bar as `to` has it */
void gui_check_changed(struct gui_widget *w, int what);  /* (gui_send, w with a record) GUI_ON_CHANGE or _SELECT: w's
                                                   value changed (its binding told first; touched, and checked again
                                                   if marked); GUI_ON_SORT: its binding told alone */
int gui_check_button(struct gui_widget *w);     /* (gui_send) a button about to be acted on: 0, or -1 held back by
                                                   its window's checks */
void gui_check_free(struct gui_ext *e);         /* (ext_free) */
/* (B1, bind.c's) Each of the n widgets checked now: 0, or -1 with each wrong one marked, the first revealed and the
   status bar saying why (as a window's checks do). */
int gui_check_these(struct gui_widget *const *ws, int n);
/* ---- bind.c (parity plan B1-B3): bindings. Reached through gui_bind_ops, which gui_binder sets, so that a program
   that binds nothing links none of bind.c (check.c, core.c and the toolkit's lists name only the pointer). Each is
   told only for a widget whose record names a binder (ext->bind; forget: ext->binders too). */
struct gui_bind_ops {
    void (*sent)(struct gui_widget *w, int what);       /* (gui_check_changed) GUI_ON_CHANGE, _SELECT or _SORT, before
                                                           the app's `on` */
    int (*check)(struct gui_widget *w, char *why, int room);   /* (check.c's run, after its own check) the binding's:
                                                           0, or -1 with the reason */
    void (*left)(struct gui_widget *w);                 /* (gui_check_left, after its check) the keyboard left it */
    void (*forget)(struct gui_widget *w);               /* (ext_free) w destroyed: its bindings gone (a root's: its
                                                           window's binders) */
    void (*setting)(const struct glos_ev *ev);          /* (gui_step) GLOS_EV_SETTING: bound settings follow */
};
extern const struct gui_bind_ops *gui_bind_ops;
/* (B4) What would link more than a value's binding needs is in files of its own, which bind.c reaches through these:
   bindset.c's gui_bind_setting (sdk/config's schema and checks: cfg.o and tz.o) sets gui_bind_cfg_check and calls
   gui_bind_setting_k with the schema's entry; bindgrid.c's gui_bind_grid (grid.c) calls gui_bind_grid_with with the
   grid's making. A program that binds values alone (the Terminal's Sessions, Chat's settings) links neither. */
struct cfg_key;
extern int (*gui_bind_cfg_check)(const struct cfg_key *k, const char *value, char *why, int room);
int gui_bind_setting_k(struct gui_binder *b, struct gui_widget *w, const struct cfg_key *k, const char *section,
                       const char *key);
struct gui_widget *gui_bind_grid_with(struct gui_binder *b, struct gui_widget *parent, const struct gui_table *t,
                                      struct gui_widget *(*make)(struct gui_widget *parent, const struct gui_column *cols,
                                                                 int n, const struct gui_grid_model *model),
                                      void (*flags)(struct gui_widget *w, unsigned flags));
/* (V2) The region's separators for a template: its decimal mark, thousands mark (a space for none), the time's and
   the date's, and a NUL (mask.c's seps). */
void gui_template_seps(char seps[5]);
int gui_datetime_dropped(struct gui_widget *w);        /* (calendar.c, for grid.c) a date field's calendar dropped */
/* (calendar.c) the region's formats, asked of GLOS when first wanted (its defaults without it) */
const struct glos_region *gui_region(void);

/* ---- style.c: styles' scopes (docs/v1/toolkit-parity-plan.md 6, step S1). A scope puts a widget's look in force
   (its styled parents' ambient parts, its own style) for what the toolkit does with it, and gui_scope_leave puts
   back what was. Entered on the window's thread only. gui_style_live is 0 while no widget has a style and no
   scope is in force: then a scope does nothing (the one test an unstyled tree pays). */
struct gui_scope {
    unsigned depth;                     /* (the stack's as it was) */
    struct gui_widget *at;
};
extern unsigned gui_style_live, gui_style_epoch;
void gui_scope_enter(struct gui_widget *w, struct gui_scope *f);       /* w's look: draw_tree, gui_measure, gui_place,
                                                   gui_event_to */
void gui_scope_children(struct gui_widget *w, struct gui_scope *f);    /* (draw_tree's, after w's own drawing) what
                                                   its children inherit of it alone: the font and the face's colours */
void gui_scope_base(struct gui_scope *f);       /* the theme's look (gui_send, gui_step, gui_modal, redraw) */
void gui_scope_leave(struct gui_scope *f);
int gui_scope_depth(void);                      /* scopes' entries in force (0: none) */
int gui_scope_is_base(void);                    /* (2026-12-21) the theme's own look in force: no scope, or a base
                                                   entry on top (the fonts' slots hold the theme's) */
void gui_style_rebase(void);                    /* (core.c) gui_theme read again: the base kept anew */
void gui_style_sweep(struct gui_window *win);   /* (redraw's) widgets whose style changed: damaged, laid out again */
void gui_style_drop(struct gui_widget *w);      /* (destroy's) its style let go of */
int gui_style_sets(const struct gui_widget *w, int role);      /* its own style sets that role */
/* (S2) The edges, from a widget's own style (geometry and its ground: nothing inherits them, no scope writes them).
   gui_style_grow, gui_style_inset (w->ext->style set) and gui_style_margins, gui_style_clear (w->ext set) are
   core.c's; GUI_MARGINS and GUI_CLEAR test ext first (the one test a widget with none pays). */
void gui_style_grow(const struct gui_widget *w, int *pw, int *ph);    /* (gui_measure) its border and padding added */
void gui_style_inset(struct gui_widget *w);     /* (gui_place) w->r inside its border and padding, its whole kept */
int gui_style_margins(const struct gui_widget *w, int m[4]);   /* left, top, right, bottom: 1 if any */
int gui_style_clear(const struct gui_widget *w);       /* transparent, or (S3) a picture in its ground: its
                                                   ground left */
void gui_style_border_draw(const struct gui_widget *w, struct gfx_surface *s);  /* (draw_tree) at its edge */
#define GUI_MARGINS(w, m) ((w)->ext && gui_style_margins((w), (m)))
/* (S2) A styled widget's path kept out of line, so that the unstyled tree's hot functions (draw_tree's recursion,
   hit's, a box's layout) keep their size and their frames: the one test is all they pay (measured: the parity plan's
   As built (S2)). */
#define GUI_APART __attribute__((noinline))
#define GUI_CLEAR(w) ((w)->ext && gui_style_clear(w))
/* (a class's draw) r, a rectangle on w's own (its ground's, its frame's), its sides on w->r's moved out over w's
   padding to its border, and the surface's clip widened with it, so that its ground and frame reach w's edge: 1 if
   the class draws its own frame there (the theme's border); 0 if a style's border is drawn round it instead (the
   class fills its ground, with no frame of its own). 1, r as it was, for a widget with no edges. */
int gui_own_edge(struct gui_widget *w, struct gfx_surface *s, struct gfx_rect *r);
void gui_field_edge(struct gui_widget *w, struct gfx_surface *s, const struct gfx_rect *r, int enabled, int over);
                                                /* (draw.c) gui_draw_field on r as w's own: framed unless its style
                                                   has a border of its own; over 1, over its padding too (r's sides on
                                                   w->r's: a field's; 0: a list's, its scroll bar at its side) */
void gui_draw_box_edge(struct gfx_surface *s, const struct gfx_rect *r, int pressed);  /* (draw.c) gui_draw_box's
                                                   edge alone, its ground left (a transparent button's) */
int gui_event_to(struct gui_widget *w, struct gui_ev *e);      /* (core.c) e to w's class, in w's scope: 1 taken */
/* (S3) A style's background picture (picture.c draws it; style.c keeps it). gui_style_pic: w's style's picture in
   force (none under a contrast theme): 1 and what it is, or 0. gui_picture_draw (draw_styled's, in w's scope, before
   its class draws; w styled): it in w's ground (its whole less its border) within the piece's clip, the ground's
   colour round it; a scaled copy made for the ground's size and kept in w's record. gui_picture_forget: that copy
   let go of. */
struct gui_pic {
    const unsigned *px;
    int w, h, layout;                           /* GUI_PIC_ */
    unsigned key;                               /* (each gui_style_picture's own: a copy made from it is good while
                                                   it is the same) */
    int clear;                                  /* the style is transparent too */
};
int gui_style_pic(const struct gui_widget *w, struct gui_pic *p);
void gui_picture_draw(struct gui_widget *w, struct gfx_surface *s, const struct gfx_rect *clip);
void gui_picture_forget(struct gui_widget *w);
/* (S4) A button's look from its style (style.c's gui_style_btn: 1 if its style has a look, a shape or a picture),
   drawn and measured by btnlook.c for the button class (basic.c), whose state it is told. */
struct gui_btnlook {
    int look, shape, place;                     /* GUI_BTN_, GUI_SHAPE_, GUI_PLACE_ */
    const unsigned *pic[4];                     /* normal (NULL: none), pointed at, pressed, off (NULL: made from
                                                   normal) */
    int pw, ph;
};
int gui_style_btn(const struct gui_widget *w, struct gui_btnlook *b);
#define GUI_BS_PRESSED 1                        /* (gui_btnlook_draw's state) held down, the pointer on it */
#define GUI_BS_HOT     2                        /* the pointer over it */
#define GUI_BS_CHECKED 4                        /* (a toggle) checked */
void gui_btnlook_measure(struct gui_widget *w, const struct gui_btnlook *b, int *pw, int *ph);
void gui_btnlook_draw(struct gui_widget *w, struct gfx_surface *s, const struct gui_btnlook *b, int state);
int gui_btnlook_hot(const struct gui_btnlook *b);      /* its look changes as the pointer comes and goes */
/* (S4) Shapes: row y's span [*a, *b) of shape (GUI_SHAPE_ROUNDED, _ROUND; else the whole row) in a w by h rectangle
   (empty: *a == *b); x, y in r's shape; (edged) x, y in w's whole and its shape (hit_edged's, the button's). */
void gui_shape_span(int shape, int w, int h, int y, int *a, int *b);
int gui_shape_has(int shape, const struct gfx_rect *r, int x, int y);
int gui_style_in(const struct gui_widget *w, int x, int y);
struct gui_style_stats {                        /* (the host tests': tests/host/style_test.c) */
    unsigned entered;                           /* styled widgets' scopes put in force */
    unsigned pushed;                            /* entries pushed for styles (a widget's, its children's ambient) */
    unsigned base;                              /* base entries pushed (the app's boundaries, entries afresh) */
    unsigned overflow;                          /* scopes past the depth */
    unsigned copies;                            /* (S3) pictures copied for a widget: scaled for its ground, or a
                                                   small tile repeated into a block */
};
extern struct gui_style_stats gui_style_stats;
/* fonts.c's, for a scope: the fonts in force (the contents of the slots gui_font, gui_bold and gui_mono point at,
   which never change, and the smoothing list) */
struct gui_fontstate {
    struct gfx_font cur[3];
    const struct gfx_aa *aa;
};
void gui_fonts_save(struct gui_fontstate *f);
void gui_fonts_load(const struct gui_fontstate *f);
int gui_fonts_base(struct gui_fontstate *f);    /* as the theme has them: 1 (0: none kept yet, no gui_init) */
void gui_fonts_style(int face, int step, int px, struct gfx_aa list[3]);       /* a style's face at the theme's size
                                                   and step more, or (R1) at px pixels to the em (0: by the step) */
const struct gfx_font *gui_font_smaller(const struct gfx_font *f, int min);    /* (gui_label_fit) f's face a step
                                                   smaller, none smaller than min pixels: NULL if none (fonts.c) */
/* (scaled.c, parity plan R1) The scaled fonts' cache, for fonts.c and the host tests (tests/host/rtext_test.c). */
struct gui_scaled_stats {
    unsigned fonts;                             /* fonts made */
    unsigned made;                              /* glyphs rasterised */
    unsigned dropped;                           /* glyphs dropped to make room */
    unsigned packed;                            /* times the cache was packed */
    unsigned refused;                           /* glyphs not made (no room for the text being drawn) */
    unsigned flushed;                           /* times every glyph was dropped (smoothing changed, a smaller budget) */
};
extern struct gui_scaled_stats gui_scaled_stats;
void gui_scaled_smoothing(int on);              /* glyphs made with their coverage (on) or without: all made again */
const struct gfx_aa *gui_scaled_aa(const struct gfx_font *f);  /* a scaled font's (or a copy's) coverage, or NULL */
unsigned gui_scaled_filled(void);               /* the cache's bytes in use */
void gui_scaled_link(void);                     /* gui_scaled_ops set: the scaled fonts put to fonts.c's use */
struct gui_scaled_ops {                         /* scaled.c's, which fonts.c calls through (a program that makes no
                                                   scaled font doesn't link scaled.c) */
    const struct gfx_font *(*font)(int family, unsigned style, int px);   /* gui_font_scaled */
    const struct gfx_aa *(*aa)(const struct gfx_font *f);                 /* gui_scaled_aa */
    void (*smoothing)(int on);                                            /* gui_scaled_smoothing */
    int (*spec)(const struct gfx_font *f, int *family, unsigned *style, int *px);    /* (2026-12-20) 1 and its face
                                                   and size if f is a scaled font (or a slot's copy of one); else 0 */
};
extern const struct gui_scaled_ops *gui_scaled_ops;     /* (fonts.c) NULL until gui_scaled_link */
extern struct gfx_aa gui_aa_scaled;             /* (fonts.c) every smoothing list's end; the scaled fonts' coverage after
                                                   it */
int gui_fonts_smoothing(void);                  /* (fonts.c) [display] font_smoothing as last read */
const struct gfx_aa *gui_fonts_aa(void);        /* (fonts.c, 2026-12-21) the smoothing list the 2D library has now
                                                   (NULL: none) */
int gui_style_font_set(struct gui_style *s, int face, int step, int px);   /* (style.c) stylefont.c's, checked */
/* (S6) What resource files and the property grid read of a style (style.c): its parts as they are (gui_style_parts:
   a NULL style overrides nothing), its name (a resource's style section: NULL none) and its counts. */
struct gui_style_parts {
    unsigned mask;                              /* the roles it sets ... */
    unsigned colour[GLOS_ROLES];                /* ... to a colour, or GUI_STYLE_ROLE(r) */
    int font, face, step, px;                   /* font 1: face (GUI_FONT_THEME, _SANS ... or GUI_FAMILY_ | GUI_FS_),
                                                   a step, or px pixels (0: by the step) */
    int border, clear;                          /* GUI_BORDER_; transparent */
    unsigned char pad[4], margin[4];            /* left, top, right, bottom */
    const unsigned *pic;                        /* its background picture (NULL: none), its size and layout (GUI_PIC_;
                                                   kept without a picture: gui_style_layout_keep) */
    int pw, ph, layout;
    int bevel;                                  /* GLOS_BEVEL_, or GUI_BEVEL_THEME */
    int look, shape, place;                     /* a button's: GUI_BTN_, GUI_SHAPE_, GUI_PLACE_ */
    const unsigned *bpic[4];                    /* its pictures: normal (NULL: none), pointed at, pressed, off */
    int bpw, bph;
};
void gui_style_parts(const struct gui_style *s, struct gui_style_parts *p);
const char *gui_style_name_of(const struct gui_style *s);
int gui_style_name_ok(const char *name);       /* a letter, then letters, digits and _ (31 at most) */
unsigned gui_style_refs(const struct gui_style *s);
void gui_style_layout_keep(struct gui_style *s, int layout);   /* a picture's layout kept with no picture */
/* (S6) Resource files' style properties: every widget has them, after the common ones (Style, Font, Border ...
   ButtonPictures, then Colour.Face to Colour.Good), and a style has them (a resource's style section). resstyle.c reads
   and writes them; res.c, reswrite.c and resgrid.c reach it through gui_res_style_ops, which gui_res_styles sets (a
   program that makes a style: stylenew.c's; a picture named, a property grid filled; GUI.SHL's start), so that a
   program using none doesn't link it. Without them a resource's style lines are known and left: read, not refused,
   not written back (gui_res_style_known). */
#define GUI_SP_STYLE   0                        /* (the widget's alone: a style section's name) */
#define GUI_SP_COLOUR  13                       /* Colour.Face; GUI_SP_COLOUR + role */
#define GUI_SP_COUNT   (GUI_SP_COLOUR + GLOS_ROLES)
struct gui_res_style_ops {
    const struct gui_wprop *props;              /* GUI_SP_COUNT of them, a widget's (their get and set its style's) */
    int (*find)(const char *name);              /* a style property's place, or -1 */
    int (*get)(const struct gui_style *s, int i, char *out, int room);    /* its text (a NULL style: the default) */
    int (*set)(struct gui_style *s, int i, const char *v);                /* 0, or -1 with gui_res_why's reason */
};
extern const struct gui_res_style_ops *gui_res_style_ops;      /* (res.c's) NULL until gui_res_styles */
int gui_res_style_known(const char *name);      /* (res.c) one of the style's properties' names */
extern const char *const gui_res_roles[GLOS_ROLES];    /* (res.c) the roles' names: Face, FaceText ... Good */
int gui_wprop_plain(const struct gui_wclass *c);       /* (res.c) a class's own properties and the common ones: how
                                                   many (the style's come after them) */
struct gui_style *gui_style_make(void);         /* (style.c) gui_style_new without the resources' styles (the
                                                   toolkit's own: a grid's editors) */
struct gui_style *gui_style_own(struct gui_widget *w);         /* (style.c) gui_own_style's work */
extern char gui_res_reason[200];               /* (res.c) why a property was refused (gui_wprop_error's): */
#define gui_res_why(...) snprintf(gui_res_reason, sizeof gui_res_reason, __VA_ARGS__)  /* (snprintf: GUI.SHL's
                                                   import already, where vsnprintf would be another) */
void gui_prop_fold(struct gui_widget *grid);    /* (props.c) the group added last shown closed */

/* ---- owner.c (parity plan S5): owner-drawn items. A widget's hooks are in its extension record (ext->own), a menu's
   in the menu (menu.c). */
struct gui_owner {
    unsigned flags;                             /* GUI_OWN_ */
    int (*draw)(struct gui_item *it);
    void (*measure)(struct gui_item *it);
    void *ctx;
};
#define GUI_OWNER(w) ((w)->ext ? (w)->ext->own : NULL)
/* The classes' owner-drawn paths are owner.c's, reached through gui_own_ops, which gui_owner_draw and
   gui_menu_owner_draw set (core.c has the pointer): a program that draws no item of its own links none of them, as a
   program with no grid links none of grid.c. A class comes here only for a widget or a menu with hooks, so the pointer
   is set by then. */
struct gui_own_ops {
    /* vlist.c's rows (the detail view of a list that isn't a grid; w the list) */
    void (*vl_sync)(struct gui_widget *w);                              /* (its measure) owned or not, one height */
    int (*vl_fit)(struct gui_widget *w, int n);                         /* the rows from the first shown that fit */
    void (*vl_place)(struct gui_widget *w, int n);                      /* the first row shown kept in range; the bar */
    void (*vl_see)(struct gui_widget *w, int row);                      /* row whole on the screen */
    int (*vl_y)(struct gui_widget *w, int row);                         /* row's top under the first shown */
    int (*vl_h)(struct gui_widget *w, int row);                         /* row's height */
    int (*vl_at)(struct gui_widget *w, int y, int n, int edge);         /* the row at y (edge: a drop's nearer edge) */
    void (*vl_rows)(struct gui_widget *w, struct gfx_surface *s, int y0, int n, int on, int focus);
    /* grid.c's cells of a column with GUI_COL_OWN (r its rectangle, text as shown, why its mark's reason or NULL) */
    void (*cell)(struct gui_widget *grid, struct gfx_surface *s, int row, unsigned long id, int col, int kind,
                 unsigned flags, const struct gfx_rect *r, unsigned state, unsigned fg, const struct gui_cell *k,
                 const char *text, const char *why);
    /* field.c's combo box's dropped list: its items (their places in match), the hot one, their heights */
    void (*combo_list)(struct gui_widget *view, struct gfx_surface *s, struct gui_widget *combo, char *const *items,
                       const int *match, int nmatch, int hot, const short *hs);
    void (*combo_heights)(struct gui_widget *combo, char *const *items, const int *match, int nmatch, short *hs,
                          int shown, int *h);
    /* menu.c's menus and choices: each item's size (the widest text's width), a level drawn, a choice's box */
    int (*menu_sizes)(struct gui_menu *m, struct gui_widget *choice, const struct gui_owner *o);
    void (*menu_view)(struct gui_widget *view, struct gfx_surface *s, struct gui_menu *m, int hot,
                      struct gui_widget *choice);
    void (*choice_box)(struct gui_widget *w, struct gfx_surface *s, const struct gui_menu *m, int value, int mark);
    /* basic.c's tabs: a title's width (w the toolkit's, padding in it), a title drawn inside a */
    int (*tab_w)(struct gui_widget *tabs, struct gui_widget *page, int i, const unsigned char *icon, int at, int w);
    void (*tab_head)(struct gui_widget *tabs, struct gfx_surface *s, struct gui_widget *page, int i,
                     const unsigned char *icon, const struct gfx_rect *a, int at, int list, int moved);
};
extern const struct gui_own_ops *gui_own_ops;

/* ---- core.c */
struct gui_widget *gui_hit(struct gui_widget *w, int x, int y);
void gui_measure(struct gui_widget *w, int *pw, int *ph);
void gui_place(struct gui_widget *w, int x, int y, int cw, int ch);    /* w->r, and its children laid out */
void gui_set_mnemonic(struct gui_widget *w, const char *text);
struct gui_window *gui_window_of(unsigned id);
unsigned gui_now(void);
unsigned gui_dblclick_ms(void);                /* (G4) a double click's time ([input] double_click) */
void gui_win_realize(struct gui_window *w, int x, int y, int anywhere);
int gui_shortcut_parse(const char *s, unsigned *key, unsigned *mods);
int gui_visible_in(struct gui_widget *w);               /* it and its parents not hidden */
void gui_focus_next(struct gui_window *win, int back);
void gui_work_area(int *x, int *y, int *w, int *h);    /* the screen less the task bar (glos_screen's work area) */

/* ---- draw.c */
/* (2027-01-01) The font the toolkit's text calls draw and measure in: f, or with none (NULL: gui_font_get's for a size
   there is no FONTS.DAT to give, passed on, as DASH's was) the UI's, gui_font; gfx_text's own NULL is gfx_font_ui. */
static inline const struct gfx_font *gui_font_or_ui(const struct gfx_font *f) { return f ? f : gui_font; }
void gui_fill(struct gfx_surface *s, const struct gfx_rect *r, unsigned rgb);
void gui_frame(struct gfx_surface *s, const struct gfx_rect *r, unsigned rgb);
void gui_text_latin1(struct gfx_surface *s, int x, int y, const struct gfx_font *f, const char *bytes, int n,
                     unsigned rgb);     /* bytes as Latin-1 code points (a file's text) */
int gui_latin1_w(const struct gfx_font *f, const char *bytes, int n);
void gui_draw_arrow(struct gfx_surface *s, int cx, int cy, int dir, unsigned rgb);    /* 0 up 1 down 2 left 3 right */
/* text in lines no wider than width at its spaces, in gui_font, drawn from x, y on if s is given: the height it takes
   (the tour's text, the wizard's pages) */
int gui_wrap_text(struct gfx_surface *s, int x, int y, int width, const char *text, unsigned rgb);
int gui_utf8_bytes(const unsigned char *p);     /* the bytes p's character takes, as gfx reads UTF-8 (its wrap's) */
void gui_draw_check(struct gfx_surface *s, int x, int y, int on, int enabled);
void gui_draw_radio(struct gfx_surface *s, int x, int y, int on, int enabled);
void gui_strip_amp(char *out, const char *in, int room);       /* "&File" -> "File" */
/* (2026-12-21) The pen's advance as gui_draw_text draws text's first `upto` bytes (-1: all of it; else the start of
   a character as it draws them): each piece's own advances, as it draws them a piece at a time. */
int gui_text_pen(const struct gfx_font *f, const char *text, int upto);
/* (2026-12-21) The most any glyph's ink of f reaches before its pen (*before) and past its advance (*after), its
   bitmap's and, if the 2D library smooths f now, its coverage's: 0, or -1 if that isn't known (a font whose glyphs
   are made as they are drawn: a scaled font's). */
int gui_font_overhang(const struct gfx_font *f, int *before, int *after);
/* (2026-12-19) w's own scroll bar laid out again, was as it was: drawn again where it was and is if it changed */
void gui_sb_relaid(struct gui_widget *w, const struct gui_sb *was, const struct gui_sb *b);

/* ---- icons.c, glyphs.c */
struct gui_glyph_def {
    const char *name;
    unsigned char mask[4 + 2 * GUI_ICON_W];     /* GUI_MASK_MAGIC's four bytes, then 16 rows of two bytes */
};
extern const struct gui_glyph_def gui_glyphs[];
extern const int gui_glyphs_n;
#define GUI_MASK_MAGIC(p) ((p)[0] == 0xFF && (p)[1] == 'G' && (p)[2] == 'M' && (p)[3] == 0xFF)
void *gui_open_beside(const char *name);        /* (fonts.c) a file beside the program, to read: a FILE *, or NULL */

/* ---- command.c */
struct gui_cmd {
    int id;
    char *text, *shortcut, *tip;
    const unsigned char *icon;
    unsigned key, mods;                 /* the shortcut's (key 0: none) */
    unsigned state;                     /* GUI_CS_ */
};
struct gui_cmd *gui_cmd_find(struct gui_window *w, int id);
struct gui_cmd *gui_cmd_key(struct gui_window *w, unsigned key, unsigned mods);
void gui_cmd_update(struct gui_window *w);      /* the window's on_update */
void gui_cmd_free(struct gui_window *w);
extern const struct gui_class gui_toolbar_class;
/* (parity plan S7) A command to its window (core.c): the app's on_command, or the standard Help menu's own when the
   program has made one (gui_help_hook, helpmenu.c's: 1 if it acted) and the app has no command of that id. Every
   menu's, shortcut's, toolbar's and resource button's command goes through it. */
void gui_do_command(struct gui_window *w, int id);
extern int (*gui_help_hook)(struct gui_window *w, int id);
/* (2026-12-19) win gained or lost the keyboard (core.c's GLOS_EV_FOCUS and gui_show, an MDI child made active or not):
   its focus's look damaged (gui_damage_focus), and what else is drawn by whether win is active
   (gui_active_damage_hook, term.c's once a terminal is made: its cursor). */
void gui_active_changed(struct gui_window *win);
extern void (*gui_active_damage_hook)(struct gui_window *win);
/* (perf11) The focused widget's look as its window gains or loses the keyboard (core.c's GLOS_EV_FOCUS, an MDI child
   made active or not), or as it gains or loses the focus (gui_focus, 2026-12-19): damaged (gui_damage_focus), or what
   of it shows the focus, when its class says where that is (a hook given to gui_focus_damage_add: view.c's once a
   picture view is made, its ring, so the picture isn't drawn again for a dotted line; rich.c's once a rich text view
   is made, its link's ring. 1 if it damaged its widget's). */
void gui_damage_focus(struct gui_widget *w);
void gui_focus_damage_add(int (*hook)(struct gui_widget *w));
void gui_menu_tail(struct gui_menu *m, int n);  /* (menu.c) m's last n items stay last: those added go before them */
void gui_menubar_set_about(struct gui_menubar *b, const struct gui_about2 *a);  /* (menu.c) its Help menu's About */
const struct gui_about2 *gui_menubar_about(struct gui_menubar *b);
extern const char *const gui_toolkit_credits[]; /* (dialog.c) the toolkit's own fonts and icons, for About */
void gui_wrapped(struct gui_widget *box, const char *text, int width); /* (dialog.c) text in lines no wider than
                                                   width (at spaces), a label each */

/* ---- dnd.c */
/* (core.c, 2026-12-14) The size grip: a resizable window's client area's bottom-right square, GUI_SB on a side.
   gui_grip_cut: a scroll bar's or a status bar's rectangle that runs into it made to stop short of it (an upright one
   at its top, a flat one at its left); 0 if it doesn't reach it. gui_painting: the window being drawn (NULL between). */
int gui_grip_cut(const struct gui_window *w, struct gfx_rect *r);
extern struct gui_window *gui_painting;
/* (2026-12-20, core.c's) A comparison owed by w before its window is next drawn (after its layout): settle(w) then,
   which damages what of w changed (vlist.c's and code.c's finer damage); 0, or -1 (no room: the caller damages w
   whole). Forgotten as w is freed. */
int gui_owe(struct gui_widget *w, void (*settle)(struct gui_widget *w));
/* (core.c, 2026-12-15) GUI_TRACE in the app's environment: a line on its standard output for the tests as the
   keyboard's focus moves (gui_focus) and as a list's row is chosen (vlist.c), "GUI WHAT X Y W H", the rectangle
   x, y, w, h of win's client area put on the screen. gui_tracing: 0 unless GUI_TRACE is set (and not 0). */
extern int gui_tracing;
void gui_trace(struct gui_window *win, const char *what, int x, int y, int w, int h);

extern int (*gui_dnd_hook)(const struct glos_ev *ev);  /* (core.c) DND's events: 1 if taken; NULL until used */
/* ---- nav.c (the dashboard plan's 8.1, 8.2): a window's nav bits, core.c's hooks (NULL until a window asks) */
#define GUI_NAV_SPATIAL 1               /* gui_window_spatial: the arrows move the focus by direction */
#define GUI_NAV_PADS    2               /* gui_pads: the pads' keys */
extern int (*gui_nav_hook)(struct gui_window *w, struct gui_ev *e);    /* (core.c's key_in) a key no widget took, in
                                                   a window with nav bits: 1 if taken */
extern int (*gui_pad_hook)(const struct glos_ev *ev);  /* (core.c's gui_step) GLOS_EV_PAD: its keys made */
void gui_key_as(struct gui_window *w, unsigned key, unsigned mods, int down, int repeat);   /* (core.c) a key made by
                                                   the toolkit to w, as GLOS gives one (dispatched) */
void gui_dnd_register(struct gui_window *win);  /* the window's DND target made again from its widgets' */
int gui_drag_start(struct gui_widget *w);       /* (a class's) its chosen things dragged: 1 if a drag began */

/* ---- field.c */
extern const struct gui_class gui_combo_class;

/* ---- basic.c */
void gui_tabs_fix(struct gui_widget *tabs);     /* pages came or went other than by the tabs: the chosen one kept
                                                   among them */
void gui_tabs_title_damage(struct gui_widget *page);    /* a page's title changed: its tabs' strip drawn again */
const struct gfx_font *gui_label_font_now(struct gui_widget *w, int *cut);     /* (gui_label_fit) the font a label's
                                                   text is drawn in at its width now; *cut 1: cut with "..." too */
/* (2026-12-21, core.c's gui_set_text) w's text changed from was to now: what of a label's or a status bar's line can
   differ damaged (1), or 0: nothing done, the caller damages it whole. */
int gui_text_damage(struct gui_widget *w, const char *was, const char *now);

/* ---- split.c */
void gui_split_gone(struct gui_widget *split, int which);      /* pane 1 or 2 folded away with the bar (0: back) */

/* gui_reveal's (core.c): each 1 if it changed something. */
int gui_tabs_show_page(struct gui_widget *page);        /* (basic.c) a page of tabs chosen */
int gui_split_show_pane(struct gui_widget *pane);       /* (split.c) a split's pane folded away unfolded */
int gui_scroll_show(struct gui_widget *area, struct gui_widget *w);    /* (basic.c) a scrolling area round w scrolled
                                                   so that w shows (as the window is laid out now) */

/* ---- core.c */
void gui_adopt(struct gui_widget *w, struct gui_widget *parent);       /* moved, with what is in it, to the end of
                                                   parent's children (another window's too) */

/* ---- mdi.c (parity plan M2): MDI areas and their children. Reached through gui_mdi_ops, which gui_mdi sets, so that a
   program with no MDI links none of mdi.c, frame.c or theme.c (core.c and menu.c name only the pointer). For a window
   whose `mdi` is set, core.c asks it what it would otherwise ask GLOS for that window (a child has none: id 0). */
struct gui_mdi_ops {
    void (*children)(struct gui_window *parent);        /* (paint, the parent laid out) its children's damage drawn
                                                           into their buffers, and where they show damaged in it */
    void (*shown)(struct gui_window *child, int on);    /* (gui_show, gui_close_later) placed and made active; gone */
    void (*title)(struct gui_window *w);                /* (gui_title, gui_window_icon, gui_win_realize) a child's frame
                                                           drawn again; a parent's title (joined to its maximised
                                                           child's) given to GLOS */
    int (*origin)(struct gui_window *child, int *x, int *y);   /* (gui_origin) its client area on the screen */
    void (*resize)(struct gui_window *child, int cw, int ch);  /* (gui_resize) */
    void (*closed)(struct gui_window *w);               /* (gui_close, first) a child out of its area; a parent's
                                                           children closed with it, the area told nothing */
    void (*active)(struct gui_window *parent);          /* (GLOS's focus event) the parent has the keyboard, or not */
    void (*reveal)(struct gui_window *child);           /* (gui_reveal) a widget in it revealed: it restored if
                                                           minimised, active, its area with its parent's keyboard */
    int (*bar_lead)(struct gui_window *parent);         /* (menu.c) a maximised child's icon's room at the bar's left */
    void (*bar_draw)(struct gui_widget *bar, struct gfx_surface *s);   /* (menu.c) its icon and boxes */
    int (*bar_event)(struct gui_widget *bar, struct gui_ev *e);        /* (menu.c) a press or release on them: 1 */
};
extern const struct gui_mdi_ops *gui_mdi_ops;
/* core.c's, for mdi.c: a child's damage drawn into its back buffer (its client size, in fmt): how many rectangles say
   where, in b (room for GUI_PAINT_RECTS: its damage merged as a present merges a window's, 2026-12-20), or 0;
   a child's keys (gui_win_key: 1 taken; the parent's own, F1 and its menu bar's, left), its pointer (PRESS, RELEASE,
   MOVE in its coordinates: as GLOS would give its window), its wheel (1 taken), the pointer gone from it. */
#define GUI_PAINT_RECTS 16
int gui_win_paint(struct gui_window *win, const struct gfx_fmt *fmt, struct gfx_rect *b);
int gui_win_key(struct gui_window *win, struct gui_ev *e);
void gui_win_mouse(struct gui_window *win, const struct gui_ev *e);
int gui_win_wheel(struct gui_window *win, const struct gui_ev *e);
void gui_win_leave(struct gui_window *win);
unsigned gui_win_handle(const struct gui_window *w);    /* the GLOS window it shows in: its own, a child's parent's */
void gui_win_cursor(struct gui_window *w, int shape);   /* the pointer's shape over it (GLOS_CURSOR_) */
int gui_menu_open_now(const struct gui_menu *m);        /* (menu.c) m is showing (a level of the open menu) */

/* ---- endask.c (API 2.40: before GLOS ends) and what it asks of core.c and dialog.c */
int gui_end_event(const struct glos_ev *e);     /* (gui_step) GLOS_EV_QUERY_END or _END_CANCELLED taken: 1 */
void gui_end_turn(void);                        /* (gui_step, at its turn's end) the toolkit's asking of the user */
void gui_end_made(struct gui_window *w);        /* (gui_win_realize) w's GLOS window made: its modified mark told */
void gui_end_gone(struct gui_window *w);        /* (gui_close) w going: a modified MDI child's parent told anew */
int gui_end_dialog(struct gui_window *owner, const char *title, const char *text, int with_save,
                   struct gui_window **up);     /* (dialog.c) the question: GUI_YES, GUI_NO, GUI_CANCEL_R, or 0 */
struct gui_window *gui_win_list(void);          /* (core.c) the app's windows, the newest first (next) */
int gui_quitting(void);                         /* (core.c) the loop is to end (gui_quit, GLOS_EV_END) */

/* ---- menu.c */
void gui_menu_to(struct gui_menu *m, struct gui_widget *w, void (*fn)(struct gui_widget *w, int id));
                                                /* the menu's choice to w's fn, not the window's on_command */

/* ---- task.c */
extern void (*gui_libc_hook)(int on);           /* (files.c) the C library's lock taken (1) and given back (0), in a
                                                   program with tasks (task.c sets it: glos_libc_lock is in such a
                                                   program only); NULL: one thread, nothing to lock */
struct gui_window *gui_menu_popup_of(struct gui_window *owner);  /* (menu.c) its open menu's deepest pop-up (owner:
                                           the menu's window, or a pop-up of the menu with a submenu over it), or NULL */
void gui_menu_gone(struct gui_window *w);       /* (menu.c) w is being closed: an open menu that is its is forgotten */
extern int (*gui_post_hook)(unsigned code);     /* (core.c) an event of the app's own: 1 if it was the tasks'
                                                   (handled); NULL until a task is started */
void gui_modal_on(struct gui_window *w);        /* (core.c) w shown, the app's other windows deaf, without waiting
                                                   for its end (gui_modal waits) ... */
void gui_modal_off(struct gui_window *w);       /* ... and heard again */

/* ---- tip.c */
void gui_tip_hide(void);
void gui_tip_forget(struct gui_widget *w);
void gui_tip_left(struct gui_window *win);      /* (2026-12-20) the pointer gone from win: its tooltip still to come
                                                   given up */
void gui_tip_moved(int x, int y);
unsigned gui_tip_due(unsigned now, unsigned wait);
void gui_tip_fire(unsigned now);
void gui_show_nofocus(struct gui_window *w, int sx, int sy);   /* (core.c) a pop-up shown at sx, sy of the screen,
                                                                   the keyboard staying where it is */

/* ---- menu.c */
int gui_menubar_key(struct gui_window *w, struct gui_ev *e, int late);  /* Alt+letter, F10, shortcuts: 1 taken.
                                           late 0: before the focus has the key (shortcuts with Ctrl or Alt); 1: after
                                           it has left it (those without) */
void gui_popdown_all(void);
int gui_menubar_height(struct gui_menubar *b);

/* res.c's: what a resource file has of the widgets whose data is their own (basic.c, field.c, menu.c) */
void gui_res_check(struct gui_widget *w, int *radio, struct gui_widget **group);
void gui_res_number(struct gui_widget *w, int *slider, int *min, int *max);
void gui_res_number_range(struct gui_widget *w, int min, int max);
int gui_res_progress_max(struct gui_widget *w);
int gui_res_field(struct gui_widget *w, int *mask);
void gui_res_field_chars(struct gui_widget *w, int chars);
int gui_res_combo_items(struct gui_widget *w, char ***items);
int gui_res_choice(struct gui_widget *w, int *chars, const char **items, int room);
void gui_res_choice_chars(struct gui_widget *w, int chars);

/* vlist.c's, for list.c (gui_list on the virtual list) */
void gui_vlist_hooks(struct gui_widget *w, void (*sort)(struct gui_widget *w, int col, int down), void (*drop)(void *ctx));
void *gui_vlist_ctx(struct gui_widget *w);     /* its model's ctx */
void gui_vlist_set_ctx(struct gui_widget *w, void *ctx);       /* (undo.c's, M3) another ctx, the rows told again */
void gui_vl_owe(struct gui_widget *w);          /* (2026-12-20) a row's look changed (gui_list_dim): the cells that
                                                   differ damaged before its window is next drawn (vlist.c) */
/* (parity plan G1) The grid: a virtual list whose detail view is grid.c's (vlist.c tests its record, NULL in every
   other list). vlist.c's, for grid.c: the record made the list's (and its class the grid's: 0, or -1 if w isn't a
   plain virtual list), found, the rows' room less a bar across at its foot, the current row moved as a key moves it
   (chosen, shown, GUI_ON_SELECT). */
struct gui_grid;
int gui_vl_make_grid(struct gui_widget *w, struct gui_grid *g);
struct gui_grid *gui_vl_grid(struct gui_widget *w);
void gui_vl_foot(struct gui_widget *w, int foot);
void gui_vl_go(struct gui_widget *w, int row, int extend);
/* (G4) one of its icon views is shown; where a drag's drop would go (-1: none); a row's name in an icon view (its
   place, if the row is on the screen: 1, else 0); the row at a point of an icon view (-1: none) */
int gui_vl_icons(struct gui_widget *w);
int gui_vl_drop_at(struct gui_widget *w);
int gui_vl_label(struct gui_widget *w, int row, struct gfx_rect *r);
int gui_vl_row_at(struct gui_widget *w, int x, int y);
/* grid.c's, for vlist.c: the detail view drawn (the vertical bar aside), an event (1 or 0 taken or not; -1 the
   list's), measured, laid out, freed with the list; gui_vlist_columns' and _set_columns' (set 1); rows changed. Through
   gui_grid_ops (vlist.c's), which grid.c's constructors set: so a program that makes no grid links none of grid.c
   (libgui.a's lists, the file dialog's among them, name only the pointer). */
struct gui_grid_ops {
    void (*draw)(struct gui_widget *w, struct gfx_surface *s);
    int (*event)(struct gui_widget *w, struct gui_ev *e);
    void (*measure)(struct gui_widget *w, int *pw, int *ph);
    void (*layout)(struct gui_widget *w);
    void (*free)(struct gui_widget *w);
    void (*columns)(struct gui_widget *w, int *order, int *widths, int set);
    void (*changed)(struct gui_widget *w);
    void (*view)(struct gui_widget *w);  /* (G4) the list's view is changing: an edit committed (or given up) */
    /* (2026-12-20, vlist.c's finer damage) The grid's own part of the look of the whole, mixed into h (its columns'
       places, its scrolling across, its flags): 0 if its cells can't be compared (an edit under way, cells its app
       draws). The cells of row i, shown on the screen's line `line`: each place's look (0 where it shows nothing) and
       rectangle, room places at most, and the row's rectangle in rr; how many places. */
    unsigned (*key)(struct gui_widget *w, unsigned h);
    int (*line)(struct gui_widget *w, int i, int line, unsigned *look, struct gfx_rect *r, struct gfx_rect *rr, int room);
};
extern const struct gui_grid_ops *gui_grid_ops;
/* (2026-12-20) Looks, for the finer damage's comparisons (vlist.c, grid.c): FNV-1a over words and strings (a string's
   end mixed in too, so that "ab" then "c" isn't "a" then "bc"); never 0, which is "not known". */
static inline unsigned gui_look(unsigned h, unsigned v)
{
    int i;
    for (i = 0; i < 4; i++, v >>= 8)
        h = (h ^ (v & 0xFF)) * 16777619u;
    return h ? h : 1;
}
static inline unsigned gui_look_s(unsigned h, const char *s)
{
    for (; s && *s; s++)
        h = (h ^ (unsigned char)*s) * 16777619u;
    h = (h ^ 0x100) * 16777619u;
    return h ? h : 1;
}
/* (... and) an icon's look: its pixels, not its address (an app may draw into its own: the Task Manager's level
   meters), as gui_draw_icon_ink reads them (a mask's 36 bytes, or GUI_ICON_W by GUI_ICON_W) */
static inline unsigned gui_look_icon(unsigned h, const unsigned char *icon)
{
    unsigned n, i, v;
    if (!icon)
        return gui_look(h, 0);
    n = GUI_MASK_MAGIC(icon) ? 4 + GUI_ICON_W * 2 : GUI_ICON_W * GUI_ICON_W;
    for (i = 0; i + 4 <= n; i += 4) {
        memcpy(&v, icon + i, 4);
        h = (h ^ v) * 0x9E3779B1u;
    }
    return gui_look(h, 1);
}
#define GUI_LOOK0 2166136261u
/* vtree.c's, for list.c (gui_tree on the virtual tree) */
void gui_vtree_hooks(struct gui_widget *w, void (*opening)(struct gui_widget *w, unsigned long id), void (*drop)(void *ctx));
void *gui_vtree_ctx(struct gui_widget *w);

/* prtstate.c's, for print.c: the PC's parallel ports (at most room), and a port's state in words ("ready") */
int gui_printers_read(struct glos_sys_printer *lp, int room);
const char *gui_printer_words(const struct glos_sys_printer *p);

/* rich.c */
void gui_rdoc_drop_last(struct gui_rdoc *d);
int gui_rdoc_last_empty(const struct gui_rdoc *d);

#ifndef __DJGPP__
/* (host, 2026-12-19: core.c's damage checks) win's back buffer, drawn where it was damaged, drawn whole again and the
   two compared: 1 (said on stderr, counted in gui_damage_misses, the place added to win->dirty) if they differ;
   gui_damage_area counts the pixels the damage drew. Each present does it with GUI_DAMAGE_CHECK=1 in the
   environment, or gui_damage_checks 1 (tests/host/damagecheck.h; -1: as the environment says). */
int gui_damage_check(struct gui_window *win);
void gui_damage_check_shown(void);      /* (with the checks on) each shown window checked so (a script's shot) */
extern int gui_damage_misses, gui_damage_checks;
extern unsigned long gui_damage_area;
#endif

#endif
