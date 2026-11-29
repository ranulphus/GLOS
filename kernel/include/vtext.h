/* A DOS text screen as an xterm sees it (docs/v1/native-dos.md, N6c; the owner's choice of 2026-11-29: a native
 * machine's text program through xterm, in a Terminal tab or over SSH, the Terminal in the VGA's ROM font). The
 * cells (character, attribute) are compared with what was sent last, and only what changed is sent: the cursor
 * to a run's start (CSI row;col H), the attribute as SGR (the VGA's sixteen colours as 30-37 and 90-97, its eight
 * backgrounds as 40-47, a bright one as 100-107 when bit 7 isn't blink; blink as SGR 5), the characters in UTF-8
 * (the code page's, and CP437's glyphs for 00h-1Fh and 7Fh, which are control characters in a stream). A new size
 * asks the terminal for it (CSI 8;rows;cols t, and in pixels, CSI 4;height;width t, the VGA's: 8 wide, cell_h
 * high, a 40-column mode's doubled, so that a terminal in the ROM font can take the screen's own size) and sends
 * the whole screen again; so does vtext_reset. The cursor
 * ends where the program's is, shown or hidden as its shape says. Pure C: tests/host/vtext_test.c runs it. */
#ifndef K_VTEXT_H
#define K_VTEXT_H

#define VTEXT_COLS 80
#define VTEXT_ROWS 50

struct vtext {
    unsigned char shadow[VTEXT_COLS * VTEXT_ROWS * 2];  /* what the terminal has */
    unsigned cols, rows, cell_h;        /* as last sent; 0: nothing yet */
    int blink;
    unsigned char dirty[VTEXT_ROWS];    /* rows to send whatever the shadow says (a new size, a reset) */
    unsigned cx, cy;
    int cursor_on, cursor_known;
    int attr;                           /* the terminal's SGR, as an attribute; -1: not known */
};

void vtext_reset(struct vtext *v);
/* cells: rows x cols (character, attribute), the cursor at (cx, cy) shown or not; blink: bit 7 of an attribute is
   blink, else a bright background; cp: the code page. What changed goes into out (room bytes at most: a row that
   doesn't fit waits for the next call, what was sent is kept): its length. */
unsigned vtext_render(struct vtext *v, const unsigned char *cells, unsigned cols, unsigned rows, unsigned cell_h,
                      unsigned cx, unsigned cy, int cursor_on, int blink, int cp, char *out, unsigned room);

#endif
