/* apps/shared/oscfilt.c: OSC 7801 dropped from a stream, whole or split across reads; everything else as it came. */
#include <stdio.h>
#include <string.h>
#include "../../apps/shared/oscfilt.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL oscfilt: " __VA_ARGS__); printf("\n"); } } while (0)

/* in, fed in pieces of `step` bytes (0: whole), then flushed: what came out */
static const char *run(const char *in, int step)
{
    static char out[4096 + 64];
    struct oscfilt f;
    int n = (int)strlen(in), i, k = 0;
    oscfilt_init(&f);
    for (i = 0; i < n; i += step ? step : n)
        k += oscfilt_run(&f, in + i, step && n - i > step ? step : n - i, out + k);
    k += oscfilt_flush(&f, out + k);
    out[k] = 0;
    return out;
}

int main(void)
{
    static const struct { const char *in, *want; } t[] = {
        { "plain text\r\n", "plain text\r\n" },
        { "a\033]7801;ssh;c=1;host=evil;mac=00\007b", "ab" },
        { "a\033]7801;ssh-end;c=2\033\\b", "ab" },
        { "a\033]7801;gfx;id=1\033Xb", "aXb" },                 /* (ESC and another byte end it: that byte kept) */
        { "a\033]7801\007b", "ab" },
        { "a\033]0;a title\007b", "a\033]0;a title\007b" },     /* (another OSC passes) */
        { "a\033]7;file://h/x\007b", "a\033]7;file://h/x\007b" },
        { "a\033]78012;x\007b", "a\033]78012;x\007b" },         /* (7801 then a digit: another number) */
        { "a\033]780;x\007b", "a\033]780;x\007b" },
        { "\033[1;31mred\033[0m", "\033[1;31mred\033[0m" },
        { "\033\033]7801;x\007y", "\033y" },                    /* (an ESC before one) */
        { "x\033", "x\033" },                                   /* (an ESC at the end: given up by the flush) */
        { "x\033]78", "x\033]78" },
    };
    unsigned i;
    int step;
    for (i = 0; i < sizeof t / sizeof t[0]; i++)
        for (step = 0; step <= 3; step++) {
            const char *got = run(t[i].in, step);
            CHECK(!strcmp(got, t[i].want), "case %u in pieces of %d: got \"%s\"", i, step, got);
        }
    {   /* one that never ends: dropped up to OSCFILT_MAX, then the rest passes */
        static char in[OSCFILT_MAX + 100];
        const char *got;
        memcpy(in, "\033]7801;", 7);
        memset(in + 7, 'z', OSCFILT_MAX + 20);
        in[7 + OSCFILT_MAX + 20] = 0;
        got = run(in, 0);
        CHECK(strlen(got) == 20 && got[0] == 'z', "an endless one: %u bytes passed", (unsigned)strlen(got));
    }
    printf("oscfilt_test: %d failures\n", fails);
    return fails != 0;
}
