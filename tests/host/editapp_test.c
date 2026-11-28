/* EDIT's core (apps/edit/ed.c; docs/v1/edit.md) driven as a terminal drives it: a script's keys sent as a
 * terminal's bytes, what the editor sent fed to the toolkit's xterm screen (sdk/gui/vt.c), and that screen read
 * back as text, so the transcript is what a terminal shows. tests/host/editapp_test.sh runs every script in
 * tests/editapp and compares its transcript with the one kept beside it.
 *
 * editapp_test DIR SCRIPT: the script's files are made in DIR (its working folder). A script's lines:
 *   size COLS ROWS        the terminal's size (before start; after it: a resize)
 *   file NAME BYTES       a file made, BYTES with \r \n \t \e \xHH \\ escapes
 *   ro NAME               a file made read-only
 *   start [NAME]          the editor started (code page 437)
 *   keys BYTES            what the terminal sends (escapes as file's)
 *   idle                  nothing more for a while (an Esc that waited is an Esc)
 *   screen                the screen as the terminal shows it, and where its cursor is
 *   colours ROW           a row's cells as foreground/background letters (0-9, A-F)
 *   cat NAME              a file's bytes (escaped)
 *   state                 whether the editor has ended; its file's name; changed */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../apps/edit/ed.h"
#include "vt.h"

static struct vt vt;
static struct ed ed;
static long sent;

static void here(void *ctx, char *buf, int room)     /* (the same in every tree: the transcripts are kept) */
{
    (void)ctx;
    snprintf(buf, (size_t)room, "C:\\TEST");
}

static void to_vt(void *ctx, const char *d, int n)
{
    (void)ctx;
    vt_feed(&vt, (const unsigned char *)d, n);
    sent += n;
}

static int unescape(const char *s, char *out, int room)
{
    int n = 0;
    while (*s && n < room) {
        if (*s != '\\' || !s[1]) {
            out[n++] = *s++;
            continue;
        }
        s++;
        switch (*s) {
        case 'r': out[n++] = '\r'; s++; break;
        case 'n': out[n++] = '\n'; s++; break;
        case 't': out[n++] = '\t'; s++; break;
        case 'e': out[n++] = 0x1B; s++; break;
        case 'x': {
            unsigned v = 0;
            int i;
            for (s++, i = 0; i < 2 && *s; i++, s++)
                v = v * 16 + (unsigned)(*s <= '9' ? *s - '0' : (*s | 32) - 'a' + 10);
            out[n++] = (char)v;
            break;
        }
        default: out[n++] = *s++; break;
        }
    }
    return n;
}

static void put_utf8(unsigned u)
{
    if (u < 0x80)
        putchar((int)u);
    else if (u < 0x800)
        putchar((int)(0xC0 | u >> 6)), putchar((int)(0x80 | (u & 0x3F)));
    else
        putchar((int)(0xE0 | u >> 12)), putchar((int)(0x80 | ((u >> 6) & 0x3F))), putchar((int)(0x80 | (u & 0x3F)));
}

static void screen(void)
{
    int x, y, last;
    printf("--- screen %dx%d, cursor at row %d column %d%s\n", vt.cols, vt.rows, vt.y + 1, vt.x + 1,
           vt.cursor_on ? "" : " (hidden)");
    for (y = 0; y < vt.rows; y++) {
        const struct vt_cell *row = vt.cell + y * VT_COLS_MAX;
        for (last = vt.cols - 1; last >= 0 && row[last].ch == ' '; last--)
            ;
        printf("|");
        for (x = 0; x <= last; x++)
            put_utf8(row[x].ch);
        printf("\n");
    }
    printf("---\n");
}

static void colours(int y)
{
    static const char hex[] = "0123456789ABCDEF";
    int x;
    printf("colours %d: ", y);
    for (x = 0; x < vt.cols && y < vt.rows; x++) {
        const struct vt_cell *c = vt.cell + y * VT_COLS_MAX + x;
        putchar(c->fg < 16 ? hex[c->fg] : '?');
        putchar(c->bg < 16 ? hex[c->bg] : '?');
        putchar(' ');
    }
    printf("\n");
}

static void cat(const char *name)
{
    FILE *f = fopen(name, "rb");
    int c;
    if (!f) {
        printf("cat %s: none\n", name);
        return;
    }
    printf("cat %s: ", name);
    while ((c = fgetc(f)) != EOF) {
        if (c == '\r')
            printf("\\r");
        else if (c == '\n')
            printf("\\n");
        else if (c == '\t')
            printf("\\t");
        else if (c == '\\')
            printf("\\\\");
        else if (c < 0x20 || c >= 0x7F)
            printf("\\x%02X", c);
        else
            putchar(c);
    }
    fclose(f);
    printf("\n");
}

int main(int argc, char **argv)
{
    char line[2048], b[2048];
    FILE *sc;
    int cols = 80, rows = 25, started = 0;
    if (argc != 3 || !(sc = fopen(argv[2], "r")) || chdir(argv[1]) != 0) {
        fprintf(stderr, "editapp_test DIR SCRIPT\n");
        return 2;
    }
    while (fgets(line, sizeof line, sc)) {
        char *a = line, *arg;
        int n;
        line[strcspn(line, "\n")] = 0;
        if (!line[0] || line[0] == '#')
            continue;
        arg = strchr(a, ' ');
        if (arg)
            *arg++ = 0;
        else
            arg = a + strlen(a);
        if (!strcmp(a, "size")) {
            sscanf(arg, "%d %d", &cols, &rows);
            if (started) {
                vt_resize(&vt, cols, rows);
                ed_resize(&ed, cols, rows);
                printf("> size %d %d\n", cols, rows);
            }
        } else if (!strcmp(a, "file")) {
            char *sp = strchr(arg, ' ');
            FILE *f;
            if (sp)
                *sp++ = 0;
            n = sp ? unescape(sp, b, sizeof b) : 0;
            if ((f = fopen(arg, "wb")) != 0) {
                fwrite(b, 1, (size_t)n, f);
                fclose(f);
            }
        } else if (!strcmp(a, "mkdir")) {
            mkdir(arg, 0755);
        } else if (!strcmp(a, "ro")) {
            chmod(arg, 0444);
        } else if (!strcmp(a, "start")) {
            if (started)
                ed_free(&ed);
            vt_init(&vt, cols, rows);
            n = ed_start(&ed, cols, rows, 437, arg, to_vt, 0);
            ed.where = here;
            started = 1;
            printf("> start %s: %d%s%s\n", arg, n, ed.msg[0] ? ", " : "", ed.msg);
        } else if (!strcmp(a, "keys")) {
            n = unescape(arg, b, sizeof b);
            printf("> keys %s\n", arg);
            ed_input(&ed, (const unsigned char *)b, n);
        } else if (!strcmp(a, "idle")) {
            ed_idle(&ed);
        } else if (!strcmp(a, "screen")) {
            ed_draw(&ed);
            screen();
        } else if (!strcmp(a, "colours")) {
            ed_draw(&ed);
            colours(atoi(arg));
        } else if (!strcmp(a, "cat")) {
            cat(arg);
        } else if (!strcmp(a, "state")) {
            printf("state: %s, file \"%s\", %s\n", ed.done ? "ended" : "running", ed.path,
                   ed.changed ? "changed" : "as saved");
        } else if (!strcmp(a, "end")) {
            ed_end(&ed);
            printf("> end: the main screen back: %s\n", vt.on_alt ? "no" : "yes");
        } else {
            printf("?? %s\n", a);
        }
    }
    ed_free(&ed);
    fclose(sc);
    return 0;
}
