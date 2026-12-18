/* SETUP.EXE's screens: GLOS's look in 80 x 25 text (setup/tui.h). Open Watcom, real mode, large model. */
#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <string.h>

#include "tui.h"

int tui_log;

static unsigned short __far *screen(void) { return (unsigned short __far *)MK_FP(0xB800, 0); }

void tui_cell(unsigned x, unsigned y, unsigned char c, unsigned char a)
{
    if (x < 80 && y < 25)
        screen()[y * 80 + x] = (unsigned short)(c | a << 8);
}

void tui_fill(unsigned x, unsigned y, unsigned w, unsigned h, unsigned char c, unsigned char a)
{
    unsigned i, j;

    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            tui_cell(x + i, y + j, c, a);
}

void tui_text(unsigned x, unsigned y, const char *s, unsigned char a, unsigned w)
{
    unsigned i, n = w ? w : (unsigned)strlen(s);

    for (i = 0; i < n; i++)
        tui_cell(x + i, y, *s ? (unsigned char)*s++ : ' ', a);
}

static void shade(unsigned x, unsigned y, unsigned w, unsigned h)
{
    unsigned short __far *v = screen();
    unsigned i, j;

    for (j = y; j < y + h && j < 25; j++)
        for (i = x; i < x + w && i < 80; i++)
            v[j * 80 + i] = (unsigned short)((v[j * 80 + i] & 0xFF) | A_SHADE << 8);
}

static void cursor(int on, unsigned x, unsigned y)
{
    union REGS r;

    r.h.ah = 0x01, r.x.cx = on ? 0x0607 : 0x2000;
    int86(0x10, &r, &r);
    if (on) {
        r.h.ah = 0x02, r.h.bh = 0, r.h.dh = (unsigned char)y, r.h.dl = (unsigned char)x;
        int86(0x10, &r, &r);
    }
}

void tui_start(void)
{
    union REGS r;

    r.x.ax = 0x0003;
    int86(0x10, &r, &r);
    r.x.ax = 0x1003, r.h.bl = 0;                /* (bit 7 of an attribute: bright, not blinking) */
    int86(0x10, &r, &r);
    cursor(0, 0, 0);
}

void tui_end(void)
{
    union REGS r;

    r.x.ax = 0x0003;
    int86(0x10, &r, &r);
}

void tui_frame(const char *title, const char *keys)
{
    tui_fill(0, 0, 80, 1, ' ', A_TOP);
    tui_text(1, 0, "GLOS Setup", A_TOP, 0);
    tui_text(80 - 1 - (unsigned)strlen(title), 0, title, A_TOP, 0);
    tui_fill(0, 1, 80, 23, ' ', A_DESK);
    tui_fill(0, 24, 80, 1, ' ', A_KEYS);
    tui_text(1, 24, keys, A_KEYS, 78);
}

void tui_dialog(unsigned x0, unsigned y0, unsigned w, unsigned h, const char *title)
{
    unsigned i, n = (unsigned)strlen(title);

    shade(x0 + 2, y0 + 1, w, h);
    tui_fill(x0, y0, w, h, ' ', A_DLG);
    tui_cell(x0, y0, 0xDA, A_DLG), tui_cell(x0 + w - 1, y0, 0xBF, A_DLG);
    tui_cell(x0, y0 + h - 1, 0xC0, A_DLG), tui_cell(x0 + w - 1, y0 + h - 1, 0xD9, A_DLG);
    for (i = 1; i < w - 1; i++)
        tui_cell(x0 + i, y0, 0xC4, A_DLG), tui_cell(x0 + i, y0 + h - 1, 0xC4, A_DLG);
    for (i = 1; i < h - 1; i++)
        tui_cell(x0, y0 + i, 0xB3, A_DLG), tui_cell(x0 + w - 1, y0 + i, 0xB3, A_DLG);
    i = x0 + (w - n - 2) / 2;
    tui_cell(i, y0, ' ', A_DLG);
    tui_text(i + 1, y0, title, A_DLG, n);
    tui_cell(i + 1 + n, y0, ' ', A_DLG);
}

unsigned tui_key(void)
{
    union REGS r;

    r.h.ah = 0x00;
    int86(0x16, &r, &r);
    if (r.h.al == 0x0D || r.h.al == 0x1B || r.h.al == 0x09 || r.h.al == 0x08)
        return r.h.al;                          /* (Enter, Esc, Tab, Backspace: by their characters) */
    if (r.h.al == 0 || r.h.al == 0xE0)
        return r.x.ax & 0xFF00;                 /* (arrows and the rest: their scan codes) */
    return r.h.al;
}

/* Words wrapped into w columns from (x, y); the lines it took. */
unsigned tui_wrap(unsigned x, unsigned y, unsigned w, const char *s, unsigned char a)
{
    unsigned lines = 0;

    while (*s) {
        unsigned n = 0, cut = 0;

        while (s[n] && s[n] != '\n' && n < w) {
            if (s[n] == ' ')
                cut = n;
            n++;
        }
        if (s[n] && s[n] != '\n' && cut)
            n = cut;
        {
            unsigned i;

            for (i = 0; i < n; i++)
                tui_cell(x + i, y + lines, (unsigned char)s[i], a);
        }
        s += n;
        if (*s == ' ' || *s == '\n')
            s++;
        lines++;
    }
    return lines;
}

/* the lines tui_wrap would take, drawn nowhere */
static unsigned measure(unsigned w, const char *s)
{
    unsigned lines = 0;

    while (*s) {
        unsigned n = 0, cut = 0;

        while (s[n] && s[n] != '\n' && n < w) {
            if (s[n] == ' ')
                cut = n;
            n++;
        }
        if (s[n] && s[n] != '\n' && cut)
            n = cut;
        s += n;
        if (*s == ' ' || *s == '\n')
            s++;
        lines++;
    }
    return lines;
}

void tui_serial(const char *line)
{
    unsigned n;

    if (!tui_log)
        return;
    for (; *line; line++) {
        for (n = 0; n < 60000u && !(inp(0x3FD) & 0x20); n++)
            ;
        outp(0x3F8, *line);
    }
    for (n = 0; n < 60000u && !(inp(0x3FD) & 0x20); n++)
        ;
    outp(0x3F8, '\r');
    for (n = 0; n < 60000u && !(inp(0x3FD) & 0x20); n++)
        ;
    outp(0x3F8, '\n');
}

static void said(const char *title)
{
    char line[96];

    strcpy(line, "HX-SETUP screen=");
    strncat(line, title, sizeof line - strlen(line) - 1);
    tui_serial(line);
}

/* (a field's value refused at Enter) "HX-SETUP refused=TITLE why=REASON" */
static void refused(const char *title, const char *why)
{
    char line[128];

    strcpy(line, "HX-SETUP refused=");
    strncat(line, title, 40);
    strcat(line, " why=");
    strncat(line, why, sizeof line - strlen(line) - 1);
    tui_serial(line);
}

int tui_choose(const char *title, const char *intro, const char *const *items, unsigned n, unsigned at,
               unsigned long off)
{
    unsigned w = 64, x = (80 - 64) / 2, lines = intro ? measure(w - 4, intro) : 0, h = lines + n + 4;
    unsigned y = (25 - h) / 2, i, k;

    if (at >= n)
        at = 0;
    while ((off >> at) & 1 && at + 1 < n)
        at++;
    tui_frame(title, "Up/Down: choose   Enter: go on   Esc: back");
    tui_dialog(x, y, w, h, title);
    if (lines)
        tui_wrap(x + 2, y + 1, w - 4, intro, A_DLG);
    said(title);
    for (;;) {
        for (i = 0; i < n; i++) {
            unsigned char a = (off >> i) & 1 ? A_OFF : i == at ? A_SEL : A_DLG;

            tui_fill(x + 2, y + 2 + lines + i, w - 4, 1, ' ', a);
            tui_text(x + 3, y + 2 + lines + i, items[i], a, w - 6);
        }
        k = tui_key();
        if (k == K_ESC)
            return -1;
        if (k == K_ENTER && !((off >> at) & 1))  /* (every choice greyed: Enter does nothing, Esc goes back) */
            return (int)at;
        if (k == K_UP || k == K_DOWN) {
            unsigned j = at;

            do
                j = k == K_UP ? (j + n - 1) % n : (j + 1) % n;
            while ((off >> j) & 1 && j != at);
            at = j;
        } else if (k == K_HOME || k == K_END) {
            unsigned j = k == K_HOME ? 0 : n - 1;

            while ((off >> j) & 1 && j != (k == K_HOME ? n - 1 : 0))
                j = k == K_HOME ? j + 1 : j - 1;
            at = j;
        } else if (k >= '1' && k <= '9' && k - '1' < n && !((off >> (k - '1')) & 1)) {
            return (int)(k - '1');
        }
    }
}

int tui_ask(const char *title, const char *intro, const char *label, char *buf, unsigned room, int hide,
            tui_check_fn check)
{
    unsigned w = 64, x = (80 - 64) / 2, lines = intro ? measure(w - 4, intro) : 0, h = lines + 5;
    unsigned y = (25 - h) / 2, fx = x + 3 + (unsigned)strlen(label), fw = x + w - 3 - fx, n = (unsigned)strlen(buf), k, i;
    char why[64];
    int marked = 0;                             /* (the reason shows, on the dialog's empty line under the field) */

    tui_frame(title, "Type, then Enter: go on   Esc: back");
    tui_dialog(x, y, w, h, title);
    if (lines)
        tui_wrap(x + 2, y + 1, w - 4, intro, A_DLG);
    tui_text(x + 2, y + 2 + lines, label, A_DLG, 0);
    said(title);
    for (;;) {
        tui_fill(fx, y + 2 + lines, fw, 1, ' ', A_FIELD);
        for (i = 0; i < n && i < fw; i++)
            tui_cell(fx + i, y + 2 + lines, hide ? '*' : (unsigned char)buf[n > fw ? n - fw + i : i], A_FIELD);
        cursor(1, fx + (n < fw ? n : fw - 1), y + 2 + lines);
        k = tui_key();
        if (k == K_ESC) {
            cursor(0, 0, 0);
            return -1;
        }
        if (k == K_ENTER) {
            if (check && check(buf, why, sizeof why) != 0) {
                tui_text(fx, y + 3 + lines, why, A_WARN, fw);
                refused(title, why);
                marked = 1;
                continue;
            }
            cursor(0, 0, 0);
            return 0;
        }
        if (k == K_BKSP) {
            if (!n)
                continue;
            buf[--n] = 0;
        } else if (k >= 0x20 && k < 0x100 && k != 0x7F && n + 1 < room) {
            buf[n++] = (char)k;
            buf[n] = 0;
        } else {
            continue;
        }
        if (marked) {                           /* (checked again as it is typed: gone once it is right) */
            marked = check(buf, why, sizeof why) != 0;
            tui_text(fx, y + 3 + lines, marked ? why : "", marked ? A_WARN : A_DLG, fw);
        }
    }
}

int tui_say(const char *title, const char *text, int warn)
{
    return tui_button(title, text, warn, "OK");
}

int tui_button(const char *title, const char *text, int warn, const char *button)
{
    unsigned w = 64, x = (80 - 64) / 2, lines = measure(w - 4, text), h = lines + 4, y = (25 - h) / 2, k;
    unsigned bw = (unsigned)strlen(button) + 4;

    tui_frame(title, "Enter: go on   Esc: back");
    tui_dialog(x, y, w, h, title);
    tui_wrap(x + 2, y + 1, w - 4, text, warn ? A_WARN : A_DLG);
    tui_text(x + (w - bw) / 2, y + h - 2, "< ", A_SEL, 0);
    tui_text(x + (w - bw) / 2 + 2, y + h - 2, button, A_SEL, 0);
    tui_text(x + (w - bw) / 2 + bw - 2, y + h - 2, " >", A_SEL, 0);
    said(title);
    for (;;) {
        k = tui_key();
        if (k == K_ENTER)
            return 1;
        if (k == K_ESC)
            return 0;
    }
}

static unsigned px, py;

void tui_progress_begin(const char *title, const char *what)
{
    px = (80 - 64) / 2, py = 8;
    tui_frame(title, "Please wait");
    tui_dialog(px, py, 64, 8, title);
    tui_text(px + 2, py + 2, what, A_DLG, 60);
    said(title);
}

void tui_progress(unsigned long done, unsigned long total, const char *line)
{
    unsigned i, filled = total ? (unsigned)((done > total ? total : done) * 58UL / total) : 0;

    for (i = 0; i < 58; i++)
        tui_cell(px + 3 + i, py + 4, i < filled ? 0xDB : 0xB0, A_DLG);
    if (line)
        tui_text(px + 2, py + 5, line, A_DLG, 60);
}
