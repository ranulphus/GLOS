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
 *   state                 whether the editor has ended; its file's name; changed
 *   queryend WHAT         (API 2.39) GLOS asks whether it may end, WHAT what it is about to do ("restarts"): the
 *                         editor's answer, yes at once or asking (its question up), as EDIT.EXE gives it to GLOS
 *   endcancel             ... the asking called off (another app said no)
 *   answer                the user's answer to the question, when there is one (and taken, as EDIT.EXE takes it) */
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

/* The host's clipboard, as GLOS's would be (UTF-8): "clipboard" in a script gives it to the editor. */
static char host_clip[4096];
static int host_n = -1;

static int clip_put(void *ctx, const char *utf8, int n)
{
    (void)ctx;
    host_n = n < (int)sizeof host_clip ? n : (int)sizeof host_clip - 1;
    memcpy(host_clip, utf8, (size_t)host_n);
    host_clip[host_n] = 0;
    return 0;
}

static char *clip_get(void *ctx, int *n)
{
    char *t;
    (void)ctx;
    if (host_n < 0 || !(t = malloc((size_t)host_n + 1)))
        return 0;
    memcpy(t, host_clip, (size_t)host_n + 1);
    *n = host_n;
    return t;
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

/* A row's colours as the terminal has them, said as the PC's (1 blue, 3 cyan, 7 grey ...): the terminal's are
   ANSI's (4 blue, 6 cyan), so an editor that sent the PC's numbers as they are shows here as other digits (it did,
   2026-11-28: the text on red, the status line yellow, on a real terminal). */
static int pc_colour(unsigned c)
{
    static const unsigned char pc[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };
    return c < 8 ? pc[c] : c < 16 ? 8 + pc[c - 8] : -1;
}

static void colours(int y)
{
    static const char hex[] = "0123456789ABCDEF";
    int x;
    printf("colours %d: ", y);
    for (x = 0; x < vt.cols && y < vt.rows; x++) {
        const struct vt_cell *c = vt.cell + y * VT_COLS_MAX + x;
        int f = pc_colour(c->fg), b = pc_colour(c->bg);
        putchar(f >= 0 ? hex[f] : '?');
        putchar(b >= 0 ? hex[b] : '?');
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
        } else if (!strcmp(a, "settings")) {   /* (E4) [edit] tabs and shortcuts, as EDIT.EXE gives them */
            int t = 0, bar = 0;
            sscanf(arg, "%d %d", &t, &bar);
            ed_settings(&ed, t, bar);
            printf("> settings tabs %d bar %d\n", t, bar);
        } else if (!strcmp(a, "idle")) {
            ed_idle(&ed);
        } else if (!strcmp(a, "screen")) {
            ed_draw(&ed);
            screen();
        } else if (!strcmp(a, "colours")) {
            ed_draw(&ed);
            colours(atoi(arg));
        } else if (!strcmp(a, "clipboard")) {
            ed.clip_put = clip_put, ed.clip_get = clip_get;
        } else if (!strcmp(a, "host-clip")) {
            host_n = unescape(arg, host_clip, sizeof host_clip - 1);
            host_clip[host_n] = 0;
        } else if (!strcmp(a, "clip")) {
            int i;
            printf("clip: ");
            for (i = 0; i < host_n; i++)
                if (host_clip[i] == '\n')
                    printf("\\n");
                else if ((unsigned char)host_clip[i] >= 0x80)
                    printf("\\x%02X", (unsigned char)host_clip[i]);
                else
                    putchar(host_clip[i]);
            printf("\n");
        } else if (!strcmp(a, "cat")) {
            cat(arg);
        } else if (!strcmp(a, "state")) {
            printf("state: %s, file \"%s\", %s\n", ed.done ? "ended" : "running", ed.path,
                   ed.changed ? "changed" : "as saved");
        } else if (!strcmp(a, "queryend")) {
            n = ed_query_end(&ed, arg);
            printf("> queryend %s: %s\n", arg, n == ED_END_YES ? "yes" : n == ED_END_ASKING ? "asking" : "?");
        } else if (!strcmp(a, "endcancel")) {
            ed_end_cancelled(&ed);
            printf("> endcancel\n");
        } else if (!strcmp(a, "answer")) {
            printf("answer: %s\n", ed.end_answer == ED_END_YES ? "yes" : ed.end_answer == ED_END_NO ? "no" : "none");
            ed.end_answer = ED_END_NONE;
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
