/* EDIT's core (docs/v1/edit.md, C2): the text, the keys and the screen it wants, in plain C with no GLOS calls.
 * apps/edit/edit.c is the program round it (the terminal's bytes and size); tests/host/editapp_test.c drives it
 * as a terminal would and reads what it drew through the toolkit's xterm screen (sdk/gui/vt.c). */
#ifndef ED_H
#define ED_H

#define ED_COLS 200                     /* the biggest terminal drawn (a bigger one: this much of it) */
#define ED_ROWS 100

/* A key: below 100h the code page's character (01h-1Ah: Ctrl+A to Ctrl+Z; 08h Backspace, 09h Tab, 0Dh Enter),
   or one of these, with ED_SHIFT, ED_CTRL and ED_ALT added (Alt+letter: ED_ALT + its capital). */
enum {
    ED_K_UP = 0x100, ED_K_DOWN, ED_K_LEFT, ED_K_RIGHT, ED_K_HOME, ED_K_END, ED_K_PGUP, ED_K_PGDN, ED_K_INS,
    ED_K_DEL, ED_K_ESC, ED_K_F1, ED_K_F12 = ED_K_F1 + 11
};
#define ED_SHIFT 0x1000
#define ED_CTRL  0x2000
#define ED_ALT   0x4000

struct ed_line {
    char *t;                            /* its bytes (no ending), in the code page */
    int n, room;
};

struct ed_cell {
    unsigned short ch;                  /* Unicode */
    unsigned char fg, bg;               /* 0-15, the PC's colours */
};

enum { ED_ASK_NONE, ED_ASK_SAVE, ED_ASK_NAME };

struct ed {
    void (*out)(void *ctx, const char *d, int n);       /* bytes for the terminal */
    void *ctx;
    int cols, rows, page;
    struct ed_line *l;                  /* the text: nl lines, at least one */
    int nl, nroom;
    int cy, cx, want;                   /* the cursor: a line, a byte in it; the column it keeps going up and down */
    int top, left;                      /* the first line and column shown */
    int overwrite;
    char path[260];                     /* the file ("": none yet) */
    int crlf, eofz, ro, changed;
    char msg[160];                      /* the status line's message, until the next key */
    int ask, exit_after;                /* a question on the status line, and whether Ctrl+X asked it */
    char ans[260];
    int nans;
    int done;                           /* the editor has ended: ed_end() */
    unsigned char kb[32];               /* a key's bytes, not all come yet */
    int kn;
    unsigned u8, u8_left;               /* a typed UTF-8 character being read */
    int fresh;                          /* the terminal has nothing of ours: all is sent */
    int ox, oy, ofg, obg;               /* where the terminal's cursor and colours are as we left them (-1: not known) */
    char obuf[2048];
    int on;
    struct ed_cell want_scr[ED_COLS * ED_ROWS], shown[ED_COLS * ED_ROWS];
};

/* path: 0 or "" for a new, unnamed file. 0, or -1 (its message in e->msg: the file couldn't be read). */
int ed_start(struct ed *e, int cols, int rows, int page, const char *path,
             void (*out)(void *ctx, const char *d, int n), void *ctx);
void ed_input(struct ed *e, const unsigned char *b, int n);   /* what the terminal sent */
void ed_idle(struct ed *e);             /* nothing more came: an Esc that waited for more is an Esc */
void ed_key(struct ed *e, int key);
void ed_resize(struct ed *e, int cols, int rows);
void ed_draw(struct ed *e);             /* what changed, to the terminal */
void ed_end(struct ed *e);              /* the terminal as it was before (its main screen) */
void ed_free(struct ed *e);

#endif
