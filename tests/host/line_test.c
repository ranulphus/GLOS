/* line_test: kernel/drv/lineassign.c, the COM numbers of the PC's own ports and the USB adapters (the owner's
 * model, 2026-12-08: auto the lowest number nobody has; a fixed choice a real port or an earlier line has falls back
 * to auto; a real port turned off frees its number). "line_test: 0 failures" when all held. */
#include <stdio.h>
#include <string.h>

#include "../../kernel/include/line.h"

static int fails;

/* real: "1100" (COM1, COM2 the PC's); want: the lines' settings; present: "1000"; expect: com_of per line */
static void t(const char *name, const char *real, const int want[LINE_USB], const char *present, const int expect[LINE_USB])
{
    int r[4], p[LINE_USB], com_of[LINE_USB], line_of[4], k, bad = 0;

    for (k = 0; k < 4; k++)
        r[k] = real[k] == '1';
    for (k = 0; k < LINE_USB; k++)
        p[k] = present[k] == '1';
    line_assign(r, want, p, com_of, line_of);
    for (k = 0; k < LINE_USB; k++)
        bad |= com_of[k] != expect[k];
    for (k = 0; k < 4; k++)                     /* (line_of agrees: each line's number points back at it) */
        if (line_of[k] && com_of[line_of[k] - 1] != k + 1)
            bad = 1;
    for (k = 0; k < LINE_USB; k++)
        if (com_of[k] && (r[com_of[k] - 1] || line_of[com_of[k] - 1] != k + 1))
            bad = 1;
    if (bad) {
        printf("FAIL %s: got %d %d %d %d, want %d %d %d %d\n", name, com_of[0], com_of[1], com_of[2], com_of[3],
               expect[0], expect[1], expect[2], expect[3]);
        fails++;
    }
}

int main(void)
{
    static const int AUTO4[4] = { LINE_AUTO, LINE_AUTO, LINE_AUTO, LINE_AUTO };

    t("no port of the PC's, one adapter", "0000", AUTO4, "1000", (const int[]){ 1, 0, 0, 0 });
    t("COM1 and COM2 the PC's: the adapter COM3", "1100", AUTO4, "1000", (const int[]){ 3, 0, 0, 0 });
    t("COM1 the PC's (QEMU): COM2", "1000", AUTO4, "1000", (const int[]){ 2, 0, 0, 0 });
    t("COM1 turned off: the adapter has it", "0100", AUTO4, "1000", (const int[]){ 1, 0, 0, 0 });
    t("two adapters past COM1-COM2", "1100", AUTO4, "1100", (const int[]){ 3, 4, 0, 0 });
    t("a fixed COM4, the other auto", "1000", (const int[]){ 4, LINE_AUTO, 0, 0 }, "1100", (const int[]){ 4, 2, 0, 0 });
    t("a later fixed choice before an earlier auto", "0000", (const int[]){ LINE_AUTO, 1, 0, 0 }, "1100",
      (const int[]){ 2, 1, 0, 0 });
    t("a fixed COM2 the PC has: auto", "1100", (const int[]){ 2, 0, 0, 0 }, "1000", (const int[]){ 3, 0, 0, 0 });
    t("two fixed on COM4: the first has it", "1100", (const int[]){ 4, 4, 0, 0 }, "1100", (const int[]){ 4, 3, 0, 0 });
    t("none: no number", "0000", (const int[]){ LINE_NONE, LINE_AUTO, 0, 0 }, "1100", (const int[]){ 0, 1, 0, 0 });
    t("a line not plugged in has none", "0000", (const int[]){ 3, LINE_AUTO, 0, 0 }, "0100", (const int[]){ 0, 1, 0, 0 });
    t("every number taken", "1110", AUTO4, "1111", (const int[]){ 4, 0, 0, 0 });
    t("four adapters, no port of the PC's", "0000", AUTO4, "1111", (const int[]){ 1, 2, 3, 4 });
    printf("line_test: %d failures\n", fails);
    return fails != 0;
}
