/* Host test for the kmap window's slots (kernel/mm/kslots.c): a held slot is never handed out again however
   often the window goes round, until it is given back (the 2026-12-12 panic: a machine's start clearing a page
   lost it to other kmaps and faulted). */
#include <stdio.h>
#include <string.h>
#include "kslots.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main(void)
{
    static struct kslots k;
    static unsigned char seen[KSLOTS];
    int s, a, b, held, i, taken;

    /* every slot once, then full */
    for (i = 0; i < KSLOTS; i++) {
        s = kslots_take(&k);
        CHECK(s >= 0 && s < KSLOTS && !seen[s]);
        if (s >= 0 && s < KSLOTS)
            seen[s] = 1;
    }
    CHECK(k.n == KSLOTS && k.peak == KSLOTS);
    CHECK(kslots_take(&k) == -1);
    /* one given back is the one taken next; a second give of it is refused */
    CHECK(kslots_give(&k, 700) == 0);
    CHECK(kslots_give(&k, 700) == -1);
    CHECK(kslots_give(&k, KSLOTS) == -1);
    CHECK(kslots_take(&k) == 700);
    for (i = 0; i < KSLOTS; i++)
        CHECK(kslots_give(&k, (unsigned)i) == 0);
    CHECK(k.n == 0 && k.peak == KSLOTS);

    /* the wrap with a holder: slot `held` kept while 10000 others come and go (each given back at once, as
       cache.c's and shot.c's do); never handed out meanwhile */
    memset(&k, 0, sizeof k);
    held = kslots_take(&k);
    for (i = 0; i < 10000; i++) {
        s = kslots_take(&k);
        CHECK(s >= 0 && s != held);
        CHECK(kslots_give(&k, (unsigned)s) == 0);
    }
    CHECK(k.n == 1 && k.peak == 2);
    /* the rotating start: a page just given back is not the next taken while others are free */
    a = kslots_take(&k);
    CHECK(kslots_give(&k, (unsigned)a) == 0);
    b = kslots_take(&k);
    CHECK(b != a);
    CHECK(kslots_give(&k, (unsigned)b) == 0);

    /* nested holds (a copy between two mapped pages, put_phys into put) and many holders at once */
    memset(&k, 0, sizeof k);
    memset(seen, 0, sizeof seen);
    for (taken = 0; taken < 1000; taken++) {
        s = kslots_take(&k);
        CHECK(s >= 0 && !seen[s]);
        if (s >= 0)
            seen[s] = 1;
    }
    for (i = 0; i < 5000; i++) {                /* the 24 free slots go round under the 1000 held */
        s = kslots_take(&k);
        CHECK(s >= 0 && !seen[s]);
        if (s >= 0)
            CHECK(kslots_give(&k, (unsigned)s) == 0);
    }
    CHECK(k.n == 1000 && k.peak == 1001);
    /* full words skipped: every slot held but the last */
    memset(&k, 0, sizeof k);
    for (i = 0; i < KSLOTS; i++)
        kslots_take(&k);
    CHECK(kslots_give(&k, KSLOTS - 1) == 0);
    k.next = 1;
    CHECK(kslots_take(&k) == KSLOTS - 1);
    CHECK(kslots_take(&k) == -1);

    printf("kslots_test: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
