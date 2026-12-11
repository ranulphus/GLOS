/* Host test for printing's page layout (sdk/gui/prtfmt.c: gui_print_format, gui_print_port; 2026-12-11). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glos/cp.h>
#include <glos/gui.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int cp_active(void) { return 437; }     /* (libglos's asks DOS: the host's tests have 437) */

static struct gui_print P;
static size_t len;
static int pages;

static void plain(void)
{
    memset(&P, 0, sizeof P);
    P.copies = 1, P.lines = 66, P.columns = 80;
    snprintf(P.title, sizeof P.title, "NOTES.TXT");
}

/* text laid out, compared with want (pages too); what came out shown if it differs. */
static int is(const char *text, const char *want, int want_pages)
{
    char *b = gui_print_format(&P, text, strlen(text), &len, &pages);
    int ok = b && len == strlen(want) && !memcmp(b, want, len) && pages == want_pages && b[len] == 0;
    if (!ok && b) {
        size_t i;
        printf("  got %d page(s), %u bytes: \"", pages, (unsigned)len);
        for (i = 0; i < len; i++)
            printf(b[i] == '\r' ? "\\r" : b[i] == '\n' ? "\\n" : b[i] == '\f' ? "\\f" : "%c", b[i]);
        printf("\"\n");
    }
    free(b);
    return ok;
}

int main(void)
{
    char want[400];

    /* Lines as CR LF, a form feed after the page; no header asked for. */
    plain();
    CHECK(is("Hello\nWorld\n", "Hello\r\nWorld\r\n\f", 1));
    CHECK(is("Hello\r\nWorld", "Hello\r\nWorld\r\n\f", 1));    /* (CR LF in, and no break at the end) */
    CHECK(is("a\n\nb\n", "a\r\n\r\nb\r\n\f", 1));               /* (an empty line kept) */
    CHECK(is("", "\f", 1));                                     /* (nothing: an empty page) */
    CHECK(is("trailing   \n", "trailing\r\n\f", 1));            /* (no spaces at a line's end) */

    /* The header: the name on the left, "Page N" at the right edge, an empty line under it. */
    plain();
    P.header = 1, P.columns = 30;
    CHECK(is("x\n", "NOTES.TXT               Page 1\r\n\r\nx\r\n\f", 1));
    P.margin = 2;                       /* (the margin before it too; the edge is the line's) */
    CHECK(is("x\n", "  NOTES.TXT             Page 1\r\n\r\n  x\r\n\f", 1));

    /* Pages: top lines empty, the header's two, `bottom` only shortens the text. lines 8 - top 1 - bottom 1 - 2 = 4. */
    plain();
    P.lines = 8, P.top = 1, P.bottom = 1, P.header = 1, P.columns = 20;
    snprintf(want, sizeof want, "\r\nNOTES.TXT     Page 1\r\n\r\n1\r\n2\r\n3\r\n4\r\n\f"
                                "\r\nNOTES.TXT     Page 2\r\n\r\n5\r\n6\r\n\f");
    CHECK(is("1\n2\n3\n4\n5\n6\n", want, 2));
    snprintf(want, sizeof want, "\r\nNOTES.TXT     Page 1\r\n\r\n1\r\n2\r\n3\r\n4\r\n\f");
    CHECK(is("1\n2\n3\n4\n", want, 1));    /* (exactly a page: no empty one after it) */
    P.lines = 2;                            /* (no room for text: a line a page all the same) */
    CHECK(is("1\n2\n", "\r\nNOTES.TXT     Page 1\r\n\r\n1\r\n\f\r\nNOTES.TXT     Page 2\r\n\r\n2\r\n\f", 2));

    /* A form feed in the text: a new page (alone on its line, or after some text). */
    plain();
    CHECK(is("p1\n\fp2\n", "p1\r\n\fp2\r\n\f", 2));
    CHECK(is("p1\fp2", "p1\r\n\fp2\r\n\f", 2));
    CHECK(is("p1\n\f\n", "p1\r\n\f", 1));          /* (the text's last form feed: the page's own) */
    CHECK(is("\f\fx", "\f\fx\r\n\f", 3));          /* (empty pages asked for are pages) */

    /* Long lines broken at the last space that fits, else at the edge; a space just past the edge is the break. */
    plain();
    P.columns = 10;
    CHECK(is("aaaa bbbb cccc\n", "aaaa bbbb\r\ncccc\r\n\f", 1));
    CHECK(is("abcdefghijklmno\n", "abcdefghij\r\nklmno\r\n\f", 1));
    CHECK(is("aaaaaaaaaa bb\n", "aaaaaaaaaa\r\nbb\r\n\f", 1));
    CHECK(is("aaaaaaaaaa    bb\n", "aaaaaaaaaa\r\nbb\r\n\f", 1));
    CHECK(is("aa bbbbbbbbbbbbbb\n", "aa\r\nbbbbbbbbbb\r\nbbbb\r\n\f", 1));
    P.margin = 4;                       /* (the room is the line's less the margin: 10 - 4 = 6, the least is 10) */
    CHECK(is("aaaa bbbb cccc\n", "    aaaa bbbb\r\n    cccc\r\n\f", 1));

    /* Tabs every 8 columns; control characters left out. */
    plain();
    CHECK(is("a\tb\n", "a       b\r\n\f", 1));
    CHECK(is("\tx\n", "        x\r\n\f", 1));
    CHECK(is("a\x01" "b\x1b" "c\n", "abc\r\n\f", 1));

    /* The code page's bytes: é is 82h in 437, 82h in 850 too; the euro is in neither ('?'); ö 94h. */
    plain();
    CHECK(is("caf\xc3\xa9 \xe2\x82\xac 5\n", "caf\x82 ? 5\r\n\f", 1));
    P.page = 850;
    CHECK(is("\xc3\xb6\xc3\x98\n", "\x94\x9d\r\n\f", 1));
    P.page = 437, P.header = 1, P.columns = 20;        /* (the header's name as well) */
    snprintf(P.title, sizeof P.title, "Caf\xc3\xa9");
    CHECK(is("", "Caf\x82          Page 1\r\n\r\n\f", 1));

    /* Copies one after another, each numbered from page 1; the count is the pages all told. */
    plain();
    P.copies = 2;
    CHECK(is("x\n", "x\r\n\fx\r\n\f", 2));
    P.header = 1, P.columns = 20;
    CHECK(is("x\n", "NOTES.TXT     Page 1\r\n\r\nx\r\n\fNOTES.TXT     Page 1\r\n\r\nx\r\n\f", 2));
    P.header = 0, P.columns = 80;
    P.copies = 0;                       /* (out of range: one) */
    CHECK(is("x\n", "x\r\n\f", 1));

    /* The port a name says. */
    CHECK(gui_print_port("LPT1") == 1 && gui_print_port("lpt3:") == 3 && gui_print_port("PRN") == 1);
    CHECK(gui_print_port("prn:") == 1 && gui_print_port("LPT2") == 2);
    CHECK(gui_print_port("LPT4") == 0 && gui_print_port("LPT1.TXT") == 0 && gui_print_port("C:\\OUT\\P.TXT") == 0);
    CHECK(gui_print_port("LPT") == 0 && gui_print_port("") == 0 && gui_print_port("LPT1:x") == 0);

    printf("prtfmt_test: %d failures\n", fails);
    return fails != 0;
}
