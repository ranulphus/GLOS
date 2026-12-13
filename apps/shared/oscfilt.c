/* OSC 7801 out of a stream (oscfilt.h). */
#include <string.h>
#include "oscfilt.h"

enum { F_GROUND, F_ESC, F_NUM, F_DROP, F_DROP_ESC };

void oscfilt_init(struct oscfilt *f)
{
    memset(f, 0, sizeof *f);
}

int oscfilt_flush(struct oscfilt *f, void *out)
{
    int n = 0;
    if (f->state == F_ESC || f->state == F_NUM) {
        memcpy(out, f->held, (size_t)f->nheld);
        n = f->nheld;
        f->nheld = 0, f->state = F_GROUND;
    }
    return n;
}

int oscfilt_run(struct oscfilt *f, const void *in, int n, void *out)
{
    const unsigned char *p = in;
    unsigned char *o = out;
    int i, k = 0;
    for (i = 0; i < n; i++) {
        unsigned char b = p[i];
        switch (f->state) {
        case F_GROUND:
            if (b == 0x1B) {
                f->held[0] = (char)b, f->nheld = 1, f->state = F_ESC;
                continue;
            }
            o[k++] = b;
            continue;
        case F_ESC:
            if (b == ']') {
                f->held[f->nheld++] = (char)b, f->state = F_NUM;
                continue;
            }
            memcpy(o + k, f->held, (size_t)f->nheld), k += f->nheld, f->nheld = 0, f->state = F_GROUND;
            i--;                                /* (this byte afresh: another ESC starts again) */
            continue;
        case F_NUM: {                           /* ESC ] and digits: "7801" then ';', BEL or ESC is GLOS's */
            int d = f->nheld - 2;
            if (d < 4 && b == (unsigned char)"7801"[d]) {
                f->held[f->nheld++] = (char)b;
                continue;
            }
            if (d == 4 && (b == ';' || b == 7 || b == 0x1B)) {
                f->nheld = 0, f->dropped = 0;
                f->state = b == 7 ? F_GROUND : b == 0x1B ? F_DROP_ESC : F_DROP;
                continue;
            }
            memcpy(o + k, f->held, (size_t)f->nheld), k += f->nheld, f->nheld = 0, f->state = F_GROUND;
            i--;
            continue;
        }
        case F_DROP:
            if (b == 7)
                f->state = F_GROUND;
            else if (b == 0x1B)
                f->state = F_DROP_ESC;
            else if (++f->dropped >= OSCFILT_MAX)
                f->state = F_GROUND;            /* (never ended: what follows passes; its ESC ] 7801 is gone) */
            continue;
        case F_DROP_ESC:                        /* (ESC \ ends it; ESC and anything else end it too, as the */
            f->state = F_GROUND;                /* terminal has it: that byte afresh) */
            if (b != '\\')
                i--;
            continue;
        }
    }
    return k;
}
