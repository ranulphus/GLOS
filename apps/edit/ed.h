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
    ED_K_DEL, ED_K_ESC, ED_K_F1, ED_K_F12 = ED_K_F1 + 11,
    ED_K_MOUSE                          /* (E5) a mouse report came: struct ed's mb, mx, my, mup */
};
/* (API 2.39) GLOS's asking before it ends, as ed_query_end and the asking's answer have it (edit.c's to send) */
enum { ED_END_NONE, ED_END_YES, ED_END_NO, ED_END_ASKING };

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
    int done;                           /* the editor has ended: ed_end() */
    /* the menus (E2): the bar in use (-1: not), its menu open, the item chosen */
    int menu, drop, mi;
    /* a dialog (E2: ED_DLG_ in ed.c), what has its keyboard, and what is done after it (save it? then exit ...) */
    int dlg, focus, act;
    char field[260];                    /* its text field */
    int nfield, field_new;              /* (field_new: as EDIT.COM's, what is typed first takes its text's place) */
    char ddir[260];                     /* Open's and Save As's folder: "" the current one, relative, or whole */
    char filter[64];
    struct ed_name { char n[64]; int dir; } *names;     /* Open's list: its folder's ".." and folders, then files */
    int nnames, sel, ltop;
    char box[3][100], box_title[40];    /* a message's lines */
    char field2[128];                   /* (E3) Change's second field: what goes in */
    int nfield2, field2_new;
    /* (E3) a selection: from (sy, sx) to the cursor; the editor's own clipboard (when the host has none), the
       code page's bytes with \n between lines; whether the last key was Ctrl+K (another adds its line) */
    int sel_on, sy, sx;
    char *clip;
    int nclip, last_cut;
    char find[128];                     /* the last Find's text, and how it matched */
    int find_case, find_word, help_top, changes;
    /* the host's clipboard (0: the editor's own): text in UTF-8, \n between lines; get's is malloc()ed, or 0 */
    int (*clip_put)(void *ctx, const char *utf8, int n);
    char *(*clip_get)(void *ctx, int *n);
    /* the folder a dialog shows as "here" (0: none shown; the host test's is the same everywhere) */
    void (*where)(void *ctx, char *buf, int room);
    unsigned char kb[32];               /* a key's bytes, not all come yet */
    int kn;
    unsigned u8, u8_left;               /* a typed UTF-8 character being read */
    int tab;                            /* (E4) a tab's width: 1 to 16 ([edit] tabs; 0: 8) */
    int mb, mx, my, mup;                /* (E5) the last mouse report (xterm's SGR): its button word, the cell, let go */
    int mdrag, may, max;                /* ... a left button held in the text, and where it went down (the line, the
                                           byte): a drag selects from there */
    int bar;                            /* (E4) nano's shortcut bar ([edit] shortcuts, /N, Options) */
    int fresh;                          /* the terminal has nothing of ours: all is sent */
    int ox, oy, ofg, obg;               /* where the terminal's cursor and colours are as we left them (-1: not known) */
    int cur_x, cur_y, cur_on;           /* the cursor as last shown (nothing new to draw, nothing sent) */
    char obuf[2048];
    int on;
    struct ed_cell want_scr[ED_COLS * ED_ROWS], shown[ED_COLS * ED_ROWS];
    /* (API 2.39) GLOS's asking before it ends: what GLOS is about to do, for the question ("restarts"); the answer
       once the user has given it (ED_END_YES, ED_END_NO; edit.c sends it and sets it back to ED_END_NONE) */
    char end_what[48];
    int end_answer;
};

/* path: 0 or "" for a new, unnamed file. 0, or -1 (its message in e->msg: the file couldn't be read). */
int ed_start(struct ed *e, int cols, int rows, int page, const char *path,
             void (*out)(void *ctx, const char *d, int n), void *ctx);
void ed_input(struct ed *e, const unsigned char *b, int n);   /* what the terminal sent */
void ed_idle(struct ed *e);             /* nothing more came: an Esc that waited for more is an Esc */
void ed_key(struct ed *e, int key);
void ed_resize(struct ed *e, int cols, int rows);
void ed_settings(struct ed *e, int tab, int bar);        /* (E4) [edit]'s, after ed_start: a tab's width (0: 8), the bar */
void ed_draw(struct ed *e);             /* what changed, to the terminal */
void ed_end(struct ed *e);              /* the terminal as it was before (its main screen) */
/* (API 2.39) GLOS asks before it ends; what: what it is about to do, for the question ("restarts", "shuts down").
   ED_END_YES at once with nothing changed; else ED_END_ASKING: "Save changes to NAME before GLOS restarts?" is up
   (Yes saves, as Exit's question does; No; Cancel), and e->end_answer says the user's answer when there is one. */
int ed_query_end(struct ed *e, const char *what);
void ed_end_cancelled(struct ed *e);    /* the asking called off (another app said no): its question gone */
void ed_free(struct ed *e);

#endif
