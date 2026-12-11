/* Host test for the Web Reader's Gemini and Gopher pages (apps/shared/gemtext.c): text/gemini and Gopher menus made
 * into HTML, then read by the Web Reader's own reader (apps/shared/html.c) into a line a block, held against what
 * they should be: links with and without labels (made whole against the page's address), headings and the title,
 * lists, quotes, preformatted text kept as it is, blank lines, CR LF and LF, text that HTML would take as markup;
 * a menu's items of every kind, information lines, an error, a Web item's URL, Telnet named, "." its end; Gemini's
 * headers; gopher: URLs taken apart (types, selectors' escapes, a search's words in the path or the query); the
 * escape for queries. And whatever bytes: no harm. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../apps/shared/gemtext.h"
#include "../../apps/shared/html.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { printf("FAIL %s:%d %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); \
                                                printf("\n"); fails++; } } while (0)

static char got[16384];
static unsigned ngot;

static void add(const char *s)
{
    size_t n = strlen(s);
    if (ngot + n + 1 < sizeof got)
        memcpy(got + ngot, s, n + 1), ngot += (unsigned)n;
}

static void s_block(void *c, int kind, int depth)
{
    static const char *const names[] = { "P", "H1", "H2", "H3", "B", "N", "Q", "C", "R", "T" };
    char t[24];
    (void)c, (void)depth;
    snprintf(t, sizeof t, "%s%s:", ngot ? "\n" : "", kind >= 0 && kind < 10 ? names[kind] : "?");
    add(t);
}

static void s_text(void *c, const char *text, int n, unsigned style, const char *link)
{
    char t[1300];
    int i, k = 0;
    (void)c, (void)style;
    for (i = 0; i < n && k < 1200; i++)
        if (text[i] == '\n')
            t[k++] = '\\', t[k++] = 'n';
        else
            t[k++] = text[i];
    t[k] = 0;
    if (link)
        add("<"), add(link), add("|");
    add(t);
    if (link)
        add(">");
}

static void s_title(void *c, const char *title) { (void)c; add(ngot ? "\nTITLE:" : "TITLE:"); add(title); }

static const struct html_sink sink = { s_block, s_text, NULL, NULL, NULL, s_title, NULL, NULL, NULL, NULL };

/* text/gemini read as the Web Reader reads it: made HTML, then read against the page's address. */
static const char *gem(const char *text, const char *url)
{
    unsigned long n;
    char *h = gemtext_html(text, strlen(text), &n);
    ngot = 0, got[0] = 0;
    if (!h)
        return "(no memory)";
    html_read(h, n, "text/html; charset=utf-8", url, &sink);
    free(h);
    return got;
}

static const char *menu(const char *text, const char *url)
{
    unsigned long n;
    char *h = gopher_menu_html(text, strlen(text), "A hole", &n);
    ngot = 0, got[0] = 0;
    if (!h)
        return "(no memory)";
    html_read(h, n, "text/html; charset=utf-8", url, &sink);
    free(h);
    return got;
}

#define SAME(have, want) CHECK(!strcmp((have), (want)), "\n  got  [%s]\n  want [%s]", (have), (want))

int main(void)
{
    char sel[256], words[256], type, e[256], meta[64];
    int status, i;
    const char *r;

    /* ---- gemtext */
    r = gem("# A Capsule\r\nSome text here.\r\n\r\n=> /about.gmi About this\r\n=> gemini://other.net/\r\n"
            "* one\n* two\n> a quote\n## Two\n### Three\n```art\n  <b>  & </b>\n```\nAfter.\n",
            "gemini://cap.example/dir/index.gmi");
    SAME(r, "TITLE:A Capsule\nH1:A Capsule\nP:Some text here.\nP:<gemini://cap.example/about.gmi|About this>"
            "\nP:<gemini://other.net/|gemini://other.net/>\nB:one\nB:two\nQ:a quote\nH2:Two\nH3:Three"
            "\nC:  <b>  & </b>\\n\nP:After.");
    r = gem("=> sub/page.gmi\n=>\tdeep.gmi\tTabbed label\n=>\n", "gemini://cap.example/dir/index.gmi");
    SAME(r, "P:<gemini://cap.example/dir/sub/page.gmi|sub/page.gmi>\nP:<gemini://cap.example/dir/deep.gmi|Tabbed label>\nP:=>");
    r = gem("Text with <tags> & \"quotes\".\n#Tight heading\n*not a list\n", "gemini://x/");
    SAME(r, "P:Text with <tags> & \"quotes\".\nTITLE:Tight heading\nH1:Tight heading\nP:*not a list");
    r = gem("```\nopen to the end\n", "gemini://x/");
    SAME(r, "C:open to the end\\n");
    r = gem("", "gemini://x/");
    SAME(r, "");
    r = gem("#### Four hashes\n", "gemini://x/");     /* (three at most: the fourth is the heading's text) */
    SAME(r, "TITLE:# Four hashes\nH3:# Four hashes");

    /* ---- Gemini's headers */
    CHECK(gemini_header("20 text/gemini; lang=en\r\n", 25, &status, meta, sizeof meta) == 0 && status == 20
          && !strcmp(meta, "text/gemini; lang=en"), "%d [%s]", status, meta);
    CHECK(gemini_header("31 /moved\r\n", 11, &status, meta, sizeof meta) == 0 && status == 31 && !strcmp(meta, "/moved"),
          "%d [%s]", status, meta);
    CHECK(gemini_header("10\r\n", 4, &status, meta, sizeof meta) == 0 && status == 10 && !meta[0], "%d [%s]", status, meta);
    CHECK(gemini_header("HTTP/1.1 200 OK\r\n", 17, &status, meta, sizeof meta) == -1, "http");
    CHECK(gemini_header("200 x\r\n", 7, &status, meta, sizeof meta) == -1, "three digits");
    CHECK(gemini_header("70 x\r\n", 6, &status, meta, sizeof meta) == -1, "no status 70");
    CHECK(gemini_header("51 Not found, at all and then some more\r\n", 41, &status, meta, 8) == 0 && !strcmp(meta, "Not fou"),
          "cut [%s]", meta);

    /* ---- gopher: URLs */
    gopher_split("", NULL, 0, &type, sel, words, sizeof sel);
    CHECK(type == '1' && !sel[0] && !words[0], "empty [%c|%s|%s]", type, sel, words);
    gopher_split("/", NULL, 0, &type, sel, words, sizeof sel);
    CHECK(type == '1' && !sel[0], "root [%c|%s]", type, sel);
    gopher_split("/0/docs/read%20me.txt", NULL, 0, &type, sel, words, sizeof sel);
    CHECK(type == '0' && !strcmp(sel, "/docs/read me.txt"), "text [%c|%s]", type, sel);
    gopher_split("/7/search%09old games", NULL, 0, &type, sel, words, sizeof sel);
    CHECK(type == '7' && !strcmp(sel, "/search") && !strcmp(words, "old games"), "tab [%c|%s|%s]", type, sel, words);
    gopher_split("/7/search", "dos%20games", 1, &type, sel, words, sizeof sel);
    CHECK(type == '7' && !strcmp(sel, "/search") && !strcmp(words, "dos games"), "query [%c|%s|%s]", type, sel, words);
    gopher_split("/1selector-without-slash", NULL, 0, &type, sel, words, sizeof sel);
    CHECK(type == '1' && !strcmp(sel, "selector-without-slash"), "bare [%c|%s]", type, sel);

    /* ---- the escape */
    gemini_escape("a b+c/d?e#f&g~h", e, sizeof e);
    SAME(e, "a%20b%2Bc/d%3Fe%23f%26g~h");
    gemini_escape("\xC3\xA9t\xC3\xA9", e, sizeof e);
    SAME(e, "%C3%A9t%C3%A9");
    gemini_escape("abcdef", e, 4);
    SAME(e, "abc");
    gemini_escape("a b", e, 4);                 /* (an escape that doesn't fit isn't begun) */
    SAME(e, "a");

    /* ---- Gopher menus */
    r = menu("iWelcome to the hole\tfake\t(NULL)\t0\r\n"
             "1Old software\t/software\tgopher.example\t70\r\n"
             "0Read me\t/readme.txt\tgopher.example\t70\r\n"
             "7Search the archive\t/search\tother.example\t7070\r\n"
             "hA web page\tURL:https://www.example.com/\tgopher.example\t70\r\n"
             "IA picture\t/pics/cat one.png\tgopher.example\t70\r\n"
             "9A disk image\t/disk.img\tgopher.example\t70\r\n"
             "3Something went wrong\t\terror.host\t1\r\n"
             "8A BBS\t\tbbs.example\t23\r\n"
             "no tabs at all\r\n"
             ".\r\n"
             "1After the end\t/x\tgopher.example\t70\r\n",
             "gopher://gopher.example/");
    SAME(r, "TITLE:A hole\nC:Welcome to the hole\\n"
            "DIR <gopher://gopher.example/1/software|Old software>\\n"
            "TXT <gopher://gopher.example/0/readme.txt|Read me>\\n"
            "ASK <gopher://other.example:7070/7/search|Search the archive>\\n"
            "WEB <https://www.example.com/|A web page>\\n"
            "PIC <gopher://gopher.example/I/pics/cat%20one.png|A picture>\\n"
            "BIN <gopher://gopher.example/9/disk.img|A disk image>\\n"
            "(error) Something went wrong\\n"
            "TEL A BBS (Telnet to bbs.example, not opened here)\\n"
            "o tabs at all\\n");
    /* (a line that isn't an item, "no tabs at all", is its text but for the type's character: as clients show it) */
    r = menu("1Odd <name> & \"more\"\t/a?b#c\th\t70\n", "gopher://h/");
    SAME(r, "TITLE:A hole\nC:DIR <gopher://h/1/a%3Fb%23c|Odd <name> & \"more\">\\n");

    /* ---- whatever bytes */
    srand(1211);
    for (i = 0; i < 4000; i++) {
        char b[600];
        int n = rand() % (int)sizeof b, k;
        unsigned long on;
        char *h;
        for (k = 0; k < n; k++)
            b[k] = (char)(rand() % 4 ? " \t\r\n=>#*`.019ihgI<&\"%"[rand() % 21] : rand());
        if ((h = gemtext_html(b, (unsigned long)n, &on)) != NULL) {
            ngot = 0;
            html_read(h, on, "text/html; charset=utf-8", "gemini://x/y", &sink);
            free(h);
        }
        if ((h = gopher_menu_html(b, (unsigned long)n, "t", &on)) != NULL) {
            ngot = 0;
            html_read(h, on, "text/html; charset=utf-8", "gopher://x/", &sink);
            free(h);
        }
        gemini_header(b, (unsigned long)n, &status, meta, sizeof meta);
        b[n] = 0;
        gopher_split(b, b, 1, &type, sel, words, sizeof sel);
        gemini_escape(b, e, sizeof e);
    }
    CHECK(1, "random");

    printf("gemtext_test: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
