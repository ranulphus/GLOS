/* The terminal's xterm screen (vt.c; M10 step D; in the toolkit since toolkit 2, C8): what a session's
 * programs draw with escape sequences, as a grid of cells. Plain C, no GUI: the terminal widget draws it
 * (sdk/gui/term.c), the kernel's text screen shows it (kernel/shell/lcon.c), the host tests it
 * (tests/host/vt_test.c). */
#ifndef VT_H
#define VT_H

#ifndef VT_COLS_MAX                     /* (the kernel's, for the PC's own text screen, is smaller: lcon.c) */
#define VT_COLS_MAX 200
#define VT_ROWS_MAX 100
#endif
#define VT_DEFAULT  0xFFFF              /* a cell's colour: the default foreground or background */

enum { VT_BOLD = 1, VT_DIM = 2, VT_ITALIC = 4, VT_UNDER = 8, VT_BLINK = 16, VT_REVERSE = 32, VT_HIDDEN = 64,
       VT_STRIKE = 128 };

struct vt_cell {
    unsigned short ch;                  /* Unicode (the basic plane), ' ' when empty */
    unsigned short fg, bg;              /* 0-255 the xterm palette, 0x1000000 | RGB doesn't fit: direct colours are
                                           taken to the nearest of the 256; VT_DEFAULT */
    unsigned char attr;                 /* VT_ */
};

struct vt {
    int cols, rows;
    struct vt_cell *cell;               /* the screen in use: main or alt */
    struct vt_cell main[VT_COLS_MAX * VT_ROWS_MAX], alt[VT_COLS_MAX * VT_ROWS_MAX];
    int on_alt;
    int x, y, wrap_next;                /* the cursor; a character written in the last column waits to wrap */
    int top, bottom;                    /* the scroll region, rows (inclusive) */
    unsigned short fg, bg;
    unsigned char attr;
    int origin, autowrap, insert, cursor_on, app_cursor, app_keypad, bracketed, reverse_screen, lnm;
    int g0_lines, g1_lines, shift_out;  /* the DEC line-drawing set in G0, G1; SO in force */
    struct { int x, y, fg, bg, attr, origin, wrap_next, g0, g1, so; } saved, saved_alt;
    unsigned char tabs[VT_COLS_MAX];
    /* the parser */
    int state, priv, inter, np, param[16], have_param;
    char osc[768];                      /* (2026-12-13: 768 for OSC 7's paths and SSH.EXE's announcement) */
    int osc_n, osc_over;                /* osc_over: it was longer than that (ignored whole, never cut short) */
    unsigned u8, u8_left;               /* a UTF-8 sequence being read */
    unsigned last_ch;                   /* REP's */
    /* for the terminal */
    char title[128];
    int title_set;                      /* the title changed (cleared by the terminal) */
    /* (2026-12-13, the SFTP pane) GLOS's SSH.EXE's word (ESC ] 7801 ; ssh ; ... or ; ssh-end ; ...): what follows
       "7801;", as sent, for the app to check (its MAC is the Terminal's to verify, by the tab's secret); and the
       shell's folder (OSC 7: file://HOST/PATH), PATH decoded, HOST dropped: absolute, no NUL, 512 bytes at most,
       else not kept. *_set: new (cleared by the terminal). */
    char ssh[400];
    int ssh_set;
    char folder[513];
    int folder_set;
    /* (N6c) a size the program asked for, xterm's way: CSI 8;rows;cols t (characters; 0: as they are) and CSI
       4;height;width t (its screen's pixels: a DOS program's text mode, GLOS's machines say which font). want_set:
       bit 0 the characters, bit 1 the pixels (cleared by the terminal) */
    int want_rows, want_cols, want_h, want_w, want_set;
    /* (N6e) the mouse's reports the program asked for: mouse 1000 (presses and releases), 1002 (and moves with a
       button down), 1003 (and every move), 0 none; mouse_enc 1006 (SGR, cells from 1), 1016 (SGR, the picture's
       pixels from 0, as GLOS's machines read them), 0 (X10's bytes). vt_mouse encodes an event so. */
    int mouse, mouse_enc;
    /* (N6e) GLOS's machines' picture: ESC ] 7801 ; gfx ; id=N ; mode=13 ; w=320 ; h=200 BEL (its program in a
       graphics mode: JOB's FRAME has its pixels) and ESC ] 7801 ; text BEL (back in a text mode). gfx_set: 1 gfx, 2
       text (cleared by the terminal). */
    int gfx_set, gfx_w, gfx_h;
    unsigned gfx_id;
    char gfx_mode[8];
    /* (N6f.3) a GLOS machine's program has the screen: any 7801 seen since its alternate screen came (gfx, or the
       text a machine announces with it), cleared when the alternate screen goes. Alt+Enter is then its: the
       terminal sends ESC ] 7801 ; full BEL, never to a shell or a remote host. */
    int machine;
    unsigned char dirty[VT_ROWS_MAX];   /* rows changed since the terminal last drew */
    int bell;
    char reply[64];                     /* bytes to send back (DSR, DA): the terminal sends and clears them */
    int reply_n;
    long scrolled;                      /* lines that went off the top of the main screen, in all */
    void (*gone)(void *ctx, const struct vt_cell *row, int cols);  /* ... each of them, as it goes (may be 0) */
    void *gone_ctx;
};

void vt_init(struct vt *t, int cols, int rows);
void vt_resize(struct vt *t, int cols, int rows);       /* what fits is kept, from the top left */
void vt_feed(struct vt *t, const unsigned char *data, int n);
/* A key as the program wants it (xterm's encoding), in out: its length, 0 if the key sends nothing. key is a
   scan code (100h added for E0 keys) as glos_event has it, ch its character, mods GLOS_MOD_. */
int vt_key(const struct vt *t, unsigned key, unsigned ch, unsigned mods, char *out, int room);
unsigned vt_rgb(unsigned short colour, int fg);         /* a cell colour as 0xRRGGBB (fg: the default's) */
/* (N6e) A mouse event as the program asked for it (vt->mouse, vt->mouse_enc), in out: its length, 0 if it wants
   none. what: VT_M_PRESS, VT_M_RELEASE, VT_M_MOVE, VT_M_WHEEL_UP, VT_M_WHEEL_DOWN; button 0 left, 1 middle, 2 right
   (a move's: the one held, -1 none); col, row its cell from 1; px, py its pixel in the picture from 0 (?1016h's);
   mods GLOS_MOD_. */
enum { VT_M_PRESS, VT_M_RELEASE, VT_M_MOVE, VT_M_WHEEL_UP, VT_M_WHEEL_DOWN };
int vt_mouse(const struct vt *t, int what, int button, int col, int row, int px, int py, unsigned mods, char *out,
             int room);
/* A screen taken over as it stands (the PC's own text screen after a program had it: kernel/shell/lcon.c): a cell
   as it is there, and where the cursor is. */
void vt_set(struct vt *t, int x, int y, unsigned ch, unsigned fg, unsigned bg);
void vt_goto(struct vt *t, int x, int y);
int vt_dump(const struct vt *t, char *out, int room);   /* the screen as text, a line a row, trailing blanks off
                                           (the tests'); its length */

#endif
