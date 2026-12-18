/* endask_test: "may we end?" (kernel/app/endask.c, API 2.39; docs/v1/end-session.md): answers in every order, the
 * 5 s and 5 min deadlines, silence with and without a modified window, End anyway, an app gone meanwhile, a second
 * asking refused, late and wrong answers ignored, and the names of who refused or is still to answer. */
#include <stdio.h>
#include <string.h>

#include "../../kernel/app/endask.h"

static int fails;
static u32 modified_id = 0;             /* the app with a modified window (0: none) */

#define CHECK(c, ...) do { if (!(c)) { printf("endask_test: FAIL line %d: ", __LINE__); printf(__VA_ARGS__); \
                                       printf("\n"); fails++; } } while (0)

static int modified(u32 id) { return id == modified_id; }

static u32 begin(struct endask *e, u32 *next, u32 now, u32 n)
{
    static const u32 ids[] = { 11, 12, 13, 14 };
    static const char names[][16] = { "NOTEPAD.EXE", "PAINT.EXE", "EDIT.EXE", "FILES.EXE" };
    return endask_begin(e, next, 1, now, ids, names, n);
}

int main(void)
{
    static struct endask e;
    u32 next = 0, ask, t = 1000, n;
    char names[128];

    /* all YES at once: ending */
    ask = begin(&e, &next, t, 3);
    CHECK(ask == 1, "first ask %u", ask);
    CHECK(begin(&e, &next, t, 2) == 0, "a second asking while one is on: refused");
    CHECK(endask_turn(&e, t, modified) == EA_ON, "asked, none answered: on");
    CHECK(endask_answer(&e, 11, ask, 1, t) == 0 && endask_answer(&e, 12, ask, 1, t) == 0, "yes, yes");
    CHECK(endask_turn(&e, t + 10, modified) == EA_ON, "one still asked: on");
    CHECK(endask_answer(&e, 13, ask, 1, t + 20) == 0, "yes");
    CHECK(endask_turn(&e, t + 30, modified) == EA_ENDING, "all yes: ending");
    CHECK(endask_answer(&e, 13, ask, 0, t + 40) == ENDASK_E_REFUSED, "a final answer changed: refused");
    endask_end(&e);

    /* one NO: refused, named, once nobody is still open */
    ask = begin(&e, &next, t, 3);
    CHECK(ask == 2, "second ask %u", ask);
    CHECK(endask_answer(&e, 12, ask, 0, t) == 0, "no");
    CHECK(endask_turn(&e, t + 10, modified) == EA_ON, "a no, two still asked: on (their dialogs aren't cut short)");
    endask_answer(&e, 11, ask, 1, t + 20);
    endask_answer(&e, 13, ask, 1, t + 20);
    CHECK(endask_turn(&e, t + 30, modified) == EA_REFUSED, "a no, the rest yes: refused");
    n = endask_names(&e, EA_NO, names, sizeof names);
    CHECK(n == 1 && !strcmp(names, "PAINT.EXE"), "refused by %u: %s", n, names);
    CHECK(endask_answer(&e, 11, 1, 1, t + 40) == ENDASK_E_HANDLE, "an earlier asking's number: ignored");
    endask_end(&e);

    /* silence: YES at 5 s, unless a window is modified (then ASKING, and NO at 5 min more) */
    modified_id = 12;
    ask = begin(&e, &next, t, 2);
    CHECK(endask_turn(&e, t + ENDASK_ANSWER - 1, modified) == EA_ON, "before 5 s: on");
    CHECK(endask_turn(&e, t + ENDASK_ANSWER, modified) == EA_ON, "at 5 s: the modified one asking");
    CHECK(e.m[0].state == EA_YES && e.m[0].silent, "the clean silent one: yes by silence");
    CHECK(e.m[1].state == EA_ASKING, "the modified silent one: asking (%u)", e.m[1].state);
    n = endask_names(&e, EA_ASKING, names, sizeof names);
    CHECK(n == 1 && !strcmp(names, "PAINT.EXE"), "waiting for %u: %s", n, names);
    CHECK(endask_turn(&e, t + 2 * ENDASK_ANSWER + ENDASK_USER, modified) == EA_REFUSED,
          "5 minutes with no answer: no, nothing ends");
    endask_end(&e);
    modified_id = 0;

    /* ASKING then YES; ASKING then NO; ASKING twice keeps its first time */
    ask = begin(&e, &next, t, 2);
    CHECK(endask_answer(&e, 11, ask, 2, t + 100) == 0, "asking");
    CHECK(endask_answer(&e, 11, ask, 2, t + 4000) == 0 && e.m[0].since == t + 100, "asking again: its first time");
    CHECK(endask_answer(&e, 12, ask, 2, t + 100) == 0, "asking");
    CHECK(endask_turn(&e, t + ENDASK_ANSWER * 3, modified) == EA_ON, "both asking past 5 s: still on (5 min)");
    endask_answer(&e, 11, ask, 1, t + 20000);
    endask_answer(&e, 12, ask, 0, t + 21000);
    CHECK(endask_turn(&e, t + 22000, modified) == EA_REFUSED, "asking -> yes, asking -> no: refused");
    endask_end(&e);

    /* End anyway, and an app gone */
    ask = begin(&e, &next, t, 3);
    endask_answer(&e, 11, ask, 2, t);
    endask_gone(&e, 13);
    CHECK(endask_turn(&e, t + 10, modified) == EA_ON, "one asking, one asked: on");
    endask_anyway(&e);
    CHECK(endask_turn(&e, t + 20, modified) == EA_ENDING, "End anyway: ending");
    endask_end(&e);
    ask = begin(&e, &next, t, 2);
    endask_answer(&e, 11, ask, 0, t);
    endask_anyway(&e);
    CHECK(endask_turn(&e, t + 20, modified) == EA_REFUSED, "End anyway keeps a no that was said");
    endask_end(&e);

    /* wrong answers: not a member, not an answer, no asking on */
    ask = begin(&e, &next, t, 1);
    CHECK(endask_answer(&e, 99, ask, 1, t) == ENDASK_E_REFUSED, "not a member");
    CHECK(endask_answer(&e, 11, ask, 3, t) == ENDASK_E_ARGUMENT, "not an answer");
    endask_end(&e);
    CHECK(endask_answer(&e, 11, ask, 1, t) == ENDASK_E_HANDLE, "no asking on");
    CHECK(endask_turn(&e, t, modified) == EA_ENDING, "no asking on: nothing to wait for");

    /* no apps at all: ending at once; the ask number wraps past 0 */
    next = 0xFFFFFFFFu;
    ask = begin(&e, &next, t, 0);
    CHECK(ask == 1, "the number after the last is 1, never 0 (%u)", ask);
    CHECK(endask_turn(&e, t, modified) == EA_ENDING, "nobody to ask: ending");
    endask_end(&e);

    printf("endask_test: %d failures\n", fails);
    return fails != 0;
}
