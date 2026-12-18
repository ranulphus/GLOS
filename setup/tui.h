/* SETUP.EXE's screens (setup/tui.c): 80 x 25 text at B800h in GLOS's look, the start-up menu's (loader/main.c):
 * the blue desktop, the cyan bar at the top, grey dialogs with EDIT's shadow, the keys in the bottom strip. */
#ifndef SETUP_TUI_H
#define SETUP_TUI_H

enum { A_DESK = 0x17, A_TOP = 0x30, A_DLG = 0x70, A_SEL = 0x0F, A_KEYS = 0x70, A_SHADE = 0x08, A_FIELD = 0x1F,
       A_WARN = 0x74, A_OFF = 0x78, A_BAR = 0x1E };

/* keys, as INT 16h 00h's AX where it matters */
#define K_UP    0x4800
#define K_DOWN  0x5000
#define K_LEFT  0x4B00
#define K_RIGHT 0x4D00
#define K_HOME  0x4700
#define K_END   0x4F00
#define K_ENTER 0x000D
#define K_ESC   0x001B
#define K_TAB   0x0009
#define K_BKSP  0x0008

void tui_start(void);                   /* the text mode, no cursor */
void tui_end(void);                     /* the screen cleared, the cursor back */
void tui_cell(unsigned x, unsigned y, unsigned char c, unsigned char a);
void tui_fill(unsigned x, unsigned y, unsigned w, unsigned h, unsigned char c, unsigned char a);
void tui_text(unsigned x, unsigned y, const char *s, unsigned char a, unsigned w);  /* padded to w (0: as long as s) */
void tui_frame(const char *title, const char *keys);   /* the desktop, the top bar, the keys */
void tui_dialog(unsigned x, unsigned y, unsigned w, unsigned h, const char *title);
unsigned tui_key(void);                 /* the next key (waits); key codes as above, the character in the low byte */
unsigned tui_wrap(unsigned x, unsigned y, unsigned w, const char *s, unsigned char a);     /* lines used */

/* A dialog of lines and a list to choose from: the item chosen (0..n-1), or -1 (Esc). off: items shown greyed and
   not choosable (bit i). */
int tui_choose(const char *title, const char *intro, const char *const *items, unsigned n, unsigned at,
               unsigned long off);
/* A field's check (setup/fields.h's): 0, or -1 with the reason in why (room bytes at most). */
typedef int (*tui_check_fn)(const char *value, char *why, unsigned room);
/* A dialog asking for a line of text: 0, or -1 (Esc). hide: a password's stars. check (0: none): Enter goes on only
   when it finds the value right; while it doesn't, its reason shows on the line under the field (said on COM1 too,
   "HX-SETUP refused=TITLE why=REASON") and the value is checked again at each change, the reason gone as soon as
   it is right (the toolkit's marks' rule, parity plan V3). */
int tui_ask(const char *title, const char *intro, const char *label, char *buf, unsigned room, int hide,
            tui_check_fn check);
/* A message: Enter (1) or Esc (0). */
int tui_say(const char *title, const char *text, int warn);
int tui_button(const char *title, const char *text, int warn, const char *button);     /* (its button's word) */
/* A progress dialog: the box drawn once (tui_progress_begin), its bar and line then (tui_progress). */
void tui_progress_begin(const char *title, const char *what);
void tui_progress(unsigned long done, unsigned long total, const char *line);

/* (Loop A) Each screen's name to COM1 as it is shown, "HX-SETUP screen=NAME", when tui_log is set (SETUP /LOG). */
extern int tui_log;
void tui_serial(const char *line);

#endif
