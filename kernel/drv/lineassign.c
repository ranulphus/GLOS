/* Who has each COM number (line.h): the PC's own ports first, then the USB adapters' fixed choices, then the rest
 * by auto. Plain C, run by tests/host/line_test.c. */
#include "line.h"

void line_assign(const int real[4], const int want[LINE_USB], const int present[LINE_USB], int com_of[LINE_USB],
                 int line_of[4])
{
    int taken[4], i, k;

    for (k = 0; k < 4; k++)
        taken[k] = real[k] != 0, line_of[k] = 0;
    for (i = 0; i < LINE_USB; i++)
        com_of[i] = 0;
    /* fixed choices, in the lines' order: one a real port or an earlier line has falls back to auto */
    for (i = 0; i < LINE_USB; i++)
        if (present[i] && want[i] >= 1 && want[i] <= 4 && !taken[want[i] - 1]) {
            taken[want[i] - 1] = 1;
            com_of[i] = want[i];
            line_of[want[i] - 1] = i + 1;
        }
    /* auto (and the fixed ones that fell back): the lowest number nobody has */
    for (i = 0; i < LINE_USB; i++) {
        if (!present[i] || com_of[i] || want[i] == LINE_NONE)
            continue;
        for (k = 0; k < 4 && taken[k]; k++)
            ;
        if (k < 4) {
            taken[k] = 1;
            com_of[i] = k + 1;
            line_of[k] = i + 1;
        }
    }
}
