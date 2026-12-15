/* Host test for the templates (sdk/config/mask.c; docs/v1/toolkit-parity-plan.md 3, step V1): each template
 * character, literals stepped over, case shifts, the region's separators, typing, deleting, pasting, completeness
 * and the value stripped of literals. (make host-test) */
#include <stdio.h>
#include <string.h>
#include <glos/config.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static char t[MASK_MAX + 1];
static char v[MASK_MAX + 1];

/* text made for value: the text */
static const char *show(const char *mask, const char *seps, const char *value)
{
    if (mask_show(mask, seps, value, t, sizeof t) < 0)
        return "(refused)";
    return t;
}

/* each of s typed in turn from at: the text, or "(refused at N)" at the first refused */
static const char *typed(const char *mask, const char *seps, int at, const char *s)
{
    static char r[80];
    int i;
    for (i = 0; s[i]; i++)
        if ((at = mask_put(mask, seps, t, at, (unsigned char)s[i])) < 0) {
            snprintf(r, sizeof r, "(refused at %d)", i);
            return r;
        }
    return t;
}

static const char *strip(const char *mask)
{
    mask_strip(mask, t, v, sizeof v);
    return v;
}

/* one character typed at position 0 of an empty text of a one-place template: what the place took, or 0 */
static int one(const char *mask, int c)
{
    show(mask, NULL, NULL);
    if (mask_put(mask, NULL, t, 0, c) < 0)
        return 0;
    return (unsigned char)t[0];
}

int main(void)
{
    int at;

    /* The template's positions. */
    CHECK(mask_length("0000-00-00") == 10 && mask_length("") == 0 && mask_length(">LL<ll|LL") == 6);
    CHECK(mask_length("\\0\\\\9") == 3 && mask_length("abc\\") == -1 && mask_length(NULL) == -1);
    {
        char big[MASK_MAX + 2];
        memset(big, '0', sizeof big - 1);
        big[MASK_MAX + 1] = 0;
        CHECK(mask_length(big) == -1);
        big[MASK_MAX] = 0;
        CHECK(mask_length(big) == MASK_MAX);
    }
    CHECK(mask_place("(000) 9", 0) == 0 && mask_place("(000) 9", 1) == 1 && mask_place("(000) 9", 4) == 0
          && mask_place("(000) 9", 6) == 1 && mask_place("(000) 9", 7) == -1 && mask_place("(000) 9", -1) == -1);

    /* Each place's characters. */
    CHECK(one("0", '7') == '7' && !one("0", 'a') && !one("0", '+') && !one("0", MASK_EMPTY));
    CHECK(one("9", '7') == '7' && !one("9", 'x'));
    CHECK(one("#", '7') == '7' && one("#", '+') == '+' && one("#", '-') == '-' && !one("#", '*'));
    CHECK(one("L", 'q') == 'q' && one("L", 'Q') == 'Q' && !one("L", '1') && !one("L", 0xE9));
    CHECK(one("?", 'z') == 'z' && !one("?", '5'));
    CHECK(one("A", 'b') == 'b' && one("A", '5') == '5' && !one("A", '-'));
    CHECK(one("a", 'b') == 'b' && one("a", '5') == '5' && !one("a", '.'));
    CHECK(one("&", '%') == '%' && one("&", ' ') == ' ' && !one("&", MASK_EMPTY) && !one("&", 0x7F) && !one("&", 9));
    CHECK(one("C", '~') == '~' && one("C", ' ') == ' ' && !one("C", MASK_EMPTY));
    CHECK(one("H", 'f') == 'f' && one("H", 'C') == 'C' && one("H", '9') == '9' && !one("H", 'g'));
    CHECK(one("h", 'A') == 'A' && !one("h", 'x'));

    /* Case shifts: > upper, < lower, | as typed; on the places after them. */
    CHECK(!strcmp(show(">LL<LL|LL", NULL, "aBcDeF"), "ABcdeF"));
    CHECK(!strcmp(show(">HH:HH", NULL, "0a1b"), "0A:1B"));
    show(">L", NULL, NULL);
    CHECK(mask_put(">L", NULL, t, 0, 'x') == 1 && !strcmp(t, "X"));

    /* Literals: shown as themselves; \ makes a template character one; the caret steps over them. */
    CHECK(!strcmp(show("(000) 000-0000", NULL, NULL), "(___) ___-____"));
    CHECK(!strcmp(show("\\0\\L-00", NULL, "12"), "0L-12"));
    CHECK(!strcmp(show("\\\\0", NULL, "5"), "\\5"));
    show("(000) 000-0000", NULL, NULL);
    CHECK(mask_put("(000) 000-0000", NULL, t, 0, '5') == 2 && t[1] == '5');      /* (at the literal: the place after) */
    at = mask_put("(000) 000-0000", NULL, t, 2, '5');
    at = mask_put("(000) 000-0000", NULL, t, at, '5');
    CHECK(at == 6 && !strcmp(t, "(555) ___-____"));             /* (past ") " to the next place) */
    CHECK(mask_put("(000) 000-0000", NULL, t, 0, '(') == 1);   /* (a literal typed: stepped over) */
    CHECK(mask_put("(000) 000-0000", NULL, t, 4, ')') == 6 && !strcmp(t, "(555) ___-____"));
    /* ... typed as shown: the literals the caret was just moved past, typed, taken as they come. */
    show("(000) 000-0000", NULL, NULL);
    CHECK(!strcmp(typed("(000) 000-0000", NULL, 0, "(555) 123-4567"), "(555) 123-4567"));
    show("(000) 000-0000", NULL, NULL);
    CHECK(!strcmp(typed("(000) 000-0000", NULL, 0, "5551234567"), "(555) 123-4567"));
    show("(000) 000-0000", NULL, NULL);
    CHECK(!strcmp(typed("(000) 000-0000", NULL, 0, "555)) 1"), "(555) 1__-____"));

    /* The region's separators: . , : / are its decimal and thousands marks, time and date separators. */
    CHECK(!strcmp(show("0000/00/00", NULL, "20261215"), "2026/12/15"));
    CHECK(!strcmp(show("0000/00/00", ".,:-", "20261215"), "2026-12-15"));
    CHECK(!strcmp(show("00/00/0000", ",. .", "15122026"), "15.12.2026"));
    CHECK(!strcmp(show("90:00", ".,:/", "1230"), "12:30"));
    CHECK(!strcmp(show("9,990.00", ", :/", "1234567"), "1 234,56"));
    CHECK(!strcmp(show("9,990.00", "", "1234567"), "1,234.56"));       /* (a short seps: the defaults) */
    CHECK(!strcmp(show("\\/0\\.", ",. -", "5"), "/5."));         /* (escaped: literal, not the region's) */
    show("0000/00/00", ".,:-", "2026");
    CHECK(mask_put("0000/00/00", ".,:-", t, 4, '-') == 5);       /* (the region's separator typed: stepped over) */
    CHECK(mask_put("0000/00/00", ".,:-", t, 4, '/') < 0);        /* (the template's own character is not shown) */

    /* Typing: a character that fits no place refused, the text as it was; one at the end refused. */
    show("00-00", NULL, NULL);
    CHECK(!strcmp(typed("00-00", NULL, 0, "1234"), "12-34"));
    CHECK(mask_put("00-00", NULL, t, 5, '9') < 0 && !strcmp(t, "12-34"));
    CHECK(mask_put("00-00", NULL, t, 0, 'x') < 0 && !strcmp(t, "12-34"));
    CHECK(mask_put("00-00", NULL, t, 1, '7') == 3 && !strcmp(t, "17-34"));     /* (overwrites; nothing moves) */
    /* A space empties a place (any but & and C, where it is a character). */
    CHECK(mask_put("00-00", NULL, t, 0, ' ') == 1 && !strcmp(t, "_7-34"));
    show("&&&", NULL, NULL);
    CHECK(!strcmp(typed("&&&", NULL, 0, "a b"), "a b"));
    /* The next literal typed where a place is: the caret past it, the places before it as they were. */
    show("90/90/0000", NULL, NULL);
    at = mask_put("90/90/0000", NULL, t, 0, '1');
    CHECK(at == 1);
    at = mask_put("90/90/0000", NULL, t, at, '/');
    CHECK(at == 3 && !strcmp(t, "1_/__/____"));
    CHECK(mask_put("90/90/0000", NULL, t, 3, '-') < 0);

    /* Deleting: places emptied, literals kept, nothing moves. */
    show("00-00", NULL, "1234");
    CHECK(mask_delete("00-00", t, 1, 4) == 2 && !strcmp(t, "1_-_4"));
    CHECK(mask_delete("00-00", t, 1, 4) == 0 && !strcmp(t, "1_-_4"));
    CHECK(mask_delete("00-00", t, -3, 99) == 2 && !strcmp(t, "__-__"));

    /* Pasting: place by place; a literal in the text matching steps over it; the mark or a space leaves a place
       empty; a character that fits no place is dropped; what is left at the end is dropped. */
    show("HH:HH:HH:HH:HH:HH", NULL, NULL);
    CHECK(mask_paste("HH:HH:HH:HH:HH:HH", NULL, t, 0, "00-1b-21-3c-4d-5e", 17) == 17
          && !strcmp(t, "00:1b:21:3c:4d:5e"));
    show(">HH:HH:HH:HH:HH:HH", NULL, NULL);
    CHECK(mask_paste(">HH:HH:HH:HH:HH:HH", NULL, t, 0, "001b213c4d5e77", 14) == 17
          && !strcmp(t, "00:1B:21:3C:4D:5E"));
    show("(000) 000-0000", NULL, NULL);
    at = mask_paste("(000) 000-0000", NULL, t, 0, "(555) 123-4567", 14);
    CHECK(at == 14 && !strcmp(t, "(555) 123-4567"));
    show("(000) 000-0000", NULL, NULL);
    at = mask_paste("(000) 000-0000", NULL, t, 6, "98", 2);
    CHECK(at == 8 && !strcmp(t, "(___) 98_-____"));
    CHECK(mask_paste("(000) 000-0000", NULL, t, 0, "abc", 3) < 0 && !strcmp(t, "(___) 98_-____"));
    show("0000/00/00", ".,:-", NULL);
    CHECK(mask_paste("0000/00/00", ".,:-", t, 0, "2026/12/15", 10) == 10 && !strcmp(t, "2026-12-15"));
    show("00-00", NULL, "1234");
    CHECK(mask_paste("00-00", NULL, t, 0, "_9 8", 4) == 5 && !strcmp(t, "_9-_8"));

    /* Completeness: every place that isn't optional has a character. */
    CHECK(!mask_complete("(999) 000-0000", show("(999) 000-0000", NULL, NULL)));
    CHECK(mask_complete("(999) 000-0000", show("(999) 000-0000", NULL, "   1234567")));
    CHECK(!strcmp(t, "(___) 123-4567"));
    CHECK(!mask_complete("(999) 000-0000", show("(999) 000-0000", NULL, "555123456")));
    CHECK(mask_complete("LL?", show("LL?", NULL, "ab")) && !mask_complete("LL?", show("LL?", NULL, "a")));
    CHECK(mask_complete("", "") && mask_complete("-", "-"));
    CHECK(!mask_complete("00", "1"));           /* (a text shorter than the template: the rest empty) */

    /* The value: the places' characters, an empty place a space, the empty ones at the end left out; and back. */
    show("(999) 000-0000", NULL, "   1234567");
    CHECK(!strcmp(strip("(999) 000-0000"), "   1234567"));
    show("(999) 000-0000", NULL, "5551234");
    CHECK(!strcmp(strip("(999) 000-0000"), "5551234"));
    CHECK(!strcmp(show("(999) 000-0000", NULL, v), "(555) 123-4___"));
    show("00-00", NULL, NULL);
    CHECK(mask_strip("00-00", t, v, sizeof v) == 0 && !strcmp(v, ""));
    show("00-00", NULL, "1");
    t[4] = '7';
    CHECK(!strcmp(strip("00-00"), "1  7") && !strcmp(show("00-00", NULL, v), "1_-_7"));
    CHECK(mask_strip("00-00", "12-34", v, 3) == 2 && !strcmp(v, "12"));
    CHECK(mask_strip("00-00", "12-34", v, 0) == -1);

    /* Room: the text and its NUL. */
    CHECK(mask_show("00-00", NULL, NULL, v, 5) == -1 && mask_show("00-00", NULL, NULL, v, 6) == 5);
    CHECK(mask_show("0\\", NULL, NULL, v, sizeof v) == -1);

    printf("mask_test: %d failures\n", fails);
    return fails != 0;
}
