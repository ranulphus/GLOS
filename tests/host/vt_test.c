/* sdk/gui/vt.c on the host: each family of sequences against the screen xterm would show (ctlseqs): text and
 * wrapping, cursor movement, erasing, the scroll region, insertion and deletion, the alternate screen, SGR's
 * colours, the line-drawing set, UTF-8, the reports, a resize; and vt_key's encodings. */
#include <stdio.h>
#include <string.h>

#include "vt.h"

static struct vt t;
static int fails;
static char got[VT_COLS_MAX * VT_ROWS_MAX * 3 + VT_ROWS_MAX + 1];

#define CHECK(c, ...) do { if (!(c)) { printf("vt_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static void feed(const char *s) { vt_feed(&t, (const unsigned char *)s, (int)strlen(s)); }

/* The screen's text against want, lines joined by '|' (the last ones blank may be left out). */
static void screen(const char *name, const char *want)
{
    char w[4096];
    int i, n = 0, rows = 1;
    for (i = 0; want[i]; i++) {
        w[n++] = want[i] == '|' ? '\n' : want[i];
        rows += want[i] == '|';
    }
    w[n++] = '\n';
    for (; rows < t.rows; rows++)
        w[n++] = '\n';
    w[n] = 0;
    vt_dump(&t, got, sizeof got);
    CHECK(!strcmp(got, w), "%s: the screen is\n%s---- not\n%s----", name, got, w);
}

static void cursor(const char *name, int x, int y) { CHECK(t.x == x && t.y == y, "%s: cursor %d,%d not %d,%d", name, t.x, t.y, x, y); }

static void key(const char *name, int app, unsigned k, unsigned ch, unsigned mods, const char *want)
{
    char out[32];
    int n;
    t.app_cursor = app;
    n = vt_key(&t, k, ch, mods, out, sizeof out);
    CHECK(n == (int)strlen(want) && !memcmp(out, want, (size_t)n), "key %s: %d bytes %.*s", name, n, n, out);
}

int main(void)
{
    vt_init(&t, 10, 4);
    feed("hello\r\nworld");
    screen("text", "hello|world");
    cursor("text", 5, 1);
    feed("\r\n0123456789AB");                   /* (10 columns: the 11th wraps) */
    screen("wrap", "hello|world|0123456789|AB");
    vt_init(&t, 10, 4);
    feed("0123456789");
    cursor("pending wrap", 9, 0);
    feed("\r");
    cursor("CR after a pending wrap", 0, 0);
    feed("\033[2;3HX\033[1;1HY\033[4;10HZ\033[99;99HW");
    screen("CUP", "Y123456789|  X||         W");
    cursor("CUP clamped", 9, 3);
    CHECK(t.cell[3 * VT_COLS_MAX + 9].ch == 'W', "CUP clamped: W at the corner");

    vt_init(&t, 10, 4);
    feed("aaaaaaaaaa\r\nbbbbbbbbbb\r\ncccccccccc\r\ndddddddddd");
    feed("\033[2;5H\033[K");
    screen("EL 0", "aaaaaaaaaa|bbbb|cccccccccc|dddddddddd");
    feed("\033[3;5H\033[1K");
    screen("EL 1", "aaaaaaaaaa|bbbb|     ccccc|dddddddddd");
    feed("\033[1;3H\033[J");
    screen("ED 0", "aa|||");
    feed("\033[2J");
    screen("ED 2", "|||");

    vt_init(&t, 10, 5);
    feed("1\r\n2\r\n3\r\n4\r\n5");
    feed("\033[2;4r");                          /* (the region: rows 2-4; the cursor goes home) */
    cursor("DECSTBM homes", 0, 0);
    feed("\033[4;1H\nX");
    screen("LF in the region", "1|3|4|X|5");
    feed("\033[2;1H\033M");
    screen("RI in the region", "1||3|4|5");
    feed("\033[r\033[5;1H\n");
    screen("LF at the bottom", "|3|4|5|");

    vt_init(&t, 10, 4);
    feed("abcdefghij\r\n2\r\n3\r\n4");
    feed("\033[1;3H\033[2@");
    screen("ICH", "ab  cdefgh|2|3|4");
    feed("\033[2P");
    screen("DCH", "abcdefgh|2|3|4");
    feed("\033[3X");
    screen("ECH", "ab   fgh|2|3|4");
    feed("\033[2;1H\033[L");
    screen("IL", "ab   fgh||2|3");
    feed("\033[M\033[M");
    screen("DL", "ab   fgh|3||");

    vt_init(&t, 10, 3);
    feed("main\r\nscreen");
    feed("\033[?1049h");
    screen("alt screen clean", "||");
    feed("vi here");
    feed("\033[?1049l");
    screen("main screen back", "main|screen|");
    cursor("1049 restores the cursor", 6, 1);

    vt_init(&t, 10, 2);
    feed("\033[1;31mR\033[0;38;5;200mP\033[48;2;255;255;0mY\033[7;4mU\033[mN");
    CHECK(t.cell[0].fg == 1 && (t.cell[0].attr & VT_BOLD), "SGR 1;31");
    CHECK(t.cell[1].fg == 200 && !t.cell[1].attr, "SGR 38;5;200: %u", t.cell[1].fg);
    CHECK(t.cell[2].bg == 226, "SGR 48;2;255;255;0 taken to 226: %u", t.cell[2].bg);
    CHECK((t.cell[3].attr & (VT_REVERSE | VT_UNDER)) == (VT_REVERSE | VT_UNDER), "SGR 7;4");
    CHECK(t.cell[4].fg == VT_DEFAULT && t.cell[4].bg == VT_DEFAULT && !t.cell[4].attr, "SGR 0");
    CHECK(vt_rgb(1, 1) == 0xCD0000 && vt_rgb(16 + 5 * 36, 1) == 0xFF0000 && vt_rgb(244, 1) == 0x808080, "vt_rgb");

    vt_init(&t, 10, 2);
    feed("\033(0lqk\033(Bx\016\017");
    vt_dump(&t, got, sizeof got);
    CHECK(!strncmp(got, "\xe2\x94\x8c\xe2\x94\x80\xe2\x94\x90x", 10), "line drawing: %s", got);
    feed("\r\n\xc3\xa9\xe2\x82\xac!");
    CHECK(t.cell[VT_COLS_MAX].ch == 0xE9 && t.cell[VT_COLS_MAX + 1].ch == 0x20AC && t.cell[VT_COLS_MAX + 2].ch == '!',
          "UTF-8");

    vt_init(&t, 10, 4);
    feed("\033[3;4H\033[6n\033[c");
    CHECK(t.reply_n == 6 + 7 && !memcmp(t.reply, "\033[3;4R\033[?1;2c", 13), "DSR and DA: %.*s", t.reply_n, t.reply);
    feed("\033]0;the title\007\033]2;another\033\\x");
    CHECK(!strcmp(t.title, "another") && t.title_set, "OSC titles: %s", t.title);
    {   /* (2026-12-13, the SFTP pane) OSC 7, the shell's folder: a path only, decoded, absolute, short; and
           SSH.EXE's word (OSC 7801;ssh and ssh-end) kept as sent for the app to check, whoever printed it */
        char big[900];
        t.folder_set = 0;
        feed("\033]7;file://evil.example/home/ross/My%20Files\007");
        CHECK(t.folder_set && !strcmp(t.folder, "/home/ross/My Files"), "OSC 7: %s", t.folder);
        t.folder_set = 0;
        feed("\033]7;file:///tmp\033\\");
        CHECK(t.folder_set && !strcmp(t.folder, "/tmp"), "OSC 7 with no host, ESC \\: %s", t.folder);
        t.folder_set = 0;
        feed("\033]7;file://h/a%00b\007\033]7;file://h\007\033]7;relative/x\007\033]7;file://h/a%zzb\007"
             "\033]7;file://h/a%0Ab\007");
        CHECK(!t.folder_set && !strcmp(t.folder, "/tmp"), "OSC 7 refused (NUL, no path, relative, bad escape, a "
              "control): %d %s", t.folder_set, t.folder);
        memset(big, 'a', sizeof big), memcpy(big, "\033]7;file://h/", strlen("\033]7;file://h/")), big[sizeof big - 2] = 7, big[sizeof big - 1] = 0;
        feed(big);
        CHECK(!t.folder_set, "OSC 7 longer than the terminal takes: ignored, not cut short");
        memset(big, 'b', 600), memcpy(big, "\033]7;file://h/", strlen("\033]7;file://h/")), big[600] = 7, big[601] = 0;
        feed(big);
        CHECK(!t.folder_set, "OSC 7 with a path over 512 bytes: ignored");
        t.ssh_set = 0;
        feed("\033]7801;ssh;c=5;host=pc.example;port=22;user=ross;key=;hostkey=SHA256:abc;mac=00ff\007");
        CHECK(t.ssh_set && !strcmp(t.ssh, "ssh;c=5;host=pc.example;port=22;user=ross;key=;hostkey=SHA256:abc;mac=00ff"),
              "OSC 7801;ssh kept as sent: %s", t.ssh);
        t.ssh_set = 0;
        feed("\033]7801;ssh-end;c=6;mac=11\033\\");
        CHECK(t.ssh_set && !strcmp(t.ssh, "ssh-end;c=6;mac=11"), "OSC 7801;ssh-end: %s", t.ssh);
        t.ssh_set = 0;
        feed("\033]7801;sshx;c=1\007\033]7801;gfx;id=0\007");
        CHECK(!t.ssh_set, "another 7801 is no SSH word");
    }
    feed("\033P+q544e\033\\y");                 /* (a DCS read and skipped) */
    vt_dump(&t, got, sizeof got);
    CHECK(strstr(got, "xy") != NULL, "DCS skipped: %s", got);

    vt_init(&t, 10, 4);
    feed("\tA\033[3g\033[1;5H\033H\r\tB\033[1;5H\033[0g\r\tC");
    screen("tabs", "    B   AC|||");          /* (no stops left: a tab goes to the last column) */

    vt_init(&t, 10, 4);
    feed("1\r\n2\r\n3\r\n4");
    vt_resize(&t, 5, 2);
    screen("shorter: the top goes", "3|4");
    vt_resize(&t, 8, 3);
    screen("longer: blank below", "3|4|");

    /* (N6c) xterm's window operations: a size asked for in characters and in pixels, and the size reported */
    vt_init(&t, 80, 25);
    feed("\033[?1049h\033[8;50;80t\033[4;400;640t");
    CHECK(t.want_set == 3 && t.want_rows == 50 && t.want_cols == 80 && t.want_h == 400 && t.want_w == 640 && t.on_alt,
          "CSI 8 and 4 t: set=%d %dx%d %dx%d alt=%d", t.want_set, t.want_cols, t.want_rows, t.want_w, t.want_h, t.on_alt);
    t.want_set = 0;
    feed("\033[8;;t");
    CHECK(t.want_set == 1 && t.want_rows == 25 && t.want_cols == 80, "CSI 8;;t: as it is, %dx%d", t.want_cols, t.want_rows);
    t.reply_n = 0;
    feed("\033[18t");
    CHECK(t.reply_n == 10 && !memcmp(t.reply, "\033[8;25;80t", 10), "CSI 18 t: %.*s", t.reply_n, t.reply);
    feed("\033[?1049l");
    CHECK(!t.on_alt, "?1049l: the main screen");

    key("up", 0, 0x148, 0, 0, "\033[A");
    key("up (application)", 1, 0x148, 0, 0, "\033OA");
    key("ctrl+right", 0, 0x14D, 0, 2, "\033[1;5C");
    key("home", 0, 0x147, 0, 0, "\033[H");
    key("delete", 0, 0x153, 0, 0, "\033[3~");
    key("pgdn", 0, 0x151, 0, 0, "\033[6~");
    key("F1", 0, 0x3B, 0, 0, "\033OP");
    key("F5", 0, 0x3F, 0, 0, "\033[15~");
    key("backspace", 0, 0x0E, 8, 0, "\x7f");
    key("enter", 0, 0x1C, 13, 0, "\r");
    key("escape", 0, 0x01, 27, 0, "\033");
    key("ctrl+c", 0, 0x2E, 'c', 2, "\x03");
    key("alt+x", 0, 0x2D, 'x', 4, "\033x");
    key("e acute", 0, 0x12, 0xE9, 0, "\xc3\xa9");
    key("shift+tab", 0, 0x0F, 0, 1, "\033[Z");

    /* (N6e) GLOS's machines' picture: OSC 7801's gfx and text; another OSC's title left as it was */
    vt_init(&t, 80, 25);
    feed("\033]7801;gfx;id=3;mode=13;w=320;h=200\007");
    CHECK(t.gfx_set == 1 && t.gfx_id == 3 && t.gfx_w == 320 && t.gfx_h == 200 && !strcmp(t.gfx_mode, "13"),
          "7801 gfx: set %d id %u %dx%d mode %s", t.gfx_set, t.gfx_id, t.gfx_w, t.gfx_h, t.gfx_mode);
    t.gfx_set = 0;
    feed("\033]7801;gfx;id=4;mode=h;w=720;h=348\033\\");      /* (ESC \ ends it too) */
    CHECK(t.gfx_set == 1 && t.gfx_id == 4 && t.gfx_w == 720 && t.gfx_h == 348 && !strcmp(t.gfx_mode, "h"),
          "7801 gfx hercules: set %d id %u %dx%d mode %s", t.gfx_set, t.gfx_id, t.gfx_w, t.gfx_h, t.gfx_mode);
    feed("\033]7801;text\007");
    CHECK(t.gfx_set == 2, "7801 text: set %d", t.gfx_set);
    t.gfx_set = 0;
    feed("\033]7801;gfx;mode=13\007");                         /* (no id, no size: nothing) */
    CHECK(t.gfx_set == 0, "7801 gfx without id: set %d", t.gfx_set);
    screen("7801 draws nothing", "");

    /* (N6e) the mouse's reports: none until asked; SGR in cells (?1006h), in pixels (?1016h, from 0), X10's bytes */
    {
        char out[40];
        int n;
#define MOUSE(name, what, btn, col, row, px, py, mods, want) \
        n = vt_mouse(&t, what, btn, col, row, px, py, mods, out, sizeof out); \
        CHECK(n == (int)strlen(want) && !memcmp(out, want, (size_t)n), "mouse %s: %d bytes %.*s", name, n, n, out)
        vt_init(&t, 80, 25);
        MOUSE("unasked", VT_M_PRESS, 0, 5, 3, 0, 0, 0, "");
        feed("\033[?1000h\033[?1006h");
        MOUSE("1000 press", VT_M_PRESS, 0, 5, 3, 0, 0, 0, "\033[<0;5;3M");
        MOUSE("1000 release", VT_M_RELEASE, 2, 5, 3, 0, 0, 0, "\033[<2;5;3m");
        MOUSE("1000 move", VT_M_MOVE, 0, 6, 3, 0, 0, 0, "");
        feed("\033[?1002h");
        MOUSE("1002 drag", VT_M_MOVE, 0, 6, 3, 0, 0, 0, "\033[<32;6;3M");
        MOUSE("1002 move, no button", VT_M_MOVE, -1, 6, 3, 0, 0, 0, "");
        feed("\033[?1003h");
        MOUSE("1003 move", VT_M_MOVE, -1, 7, 4, 0, 0, 0, "\033[<35;7;4M");
        MOUSE("wheel up", VT_M_WHEEL_UP, -1, 7, 4, 0, 0, 0, "\033[<64;7;4M");
        MOUSE("ctrl+shift press", VT_M_PRESS, 1, 1, 1, 0, 0, 3, "\033[<21;1;1M");
        feed("\033[?1016h");
        MOUSE("1016 pixels", VT_M_PRESS, 0, 5, 3, 0, 399, 0, "\033[<0;0;399M");
        feed("\033[?1016l\033[?1003l");
        MOUSE("off", VT_M_PRESS, 0, 5, 3, 0, 0, 0, "");
        feed("\033[?1000h");                    /* (no SGR: X10's bytes) */
        MOUSE("x10 press", VT_M_PRESS, 0, 5, 3, 0, 0, 0, "\033[M %#");
        MOUSE("x10 release", VT_M_RELEASE, 0, 5, 3, 0, 0, 0, "\033[M#%#");
#undef MOUSE
    }

    printf("vt_test: %d failures\n", fails);
    return fails != 0;
}
