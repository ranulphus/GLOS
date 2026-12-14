/* The Startup lists' two settings, [desktop] start and start_off, as one list (startup.h). */
#include <stdio.h>
#include <string.h>

#include "startup.h"

/* A value's names, each `on`, into out after the n there are (room in all): how many there are then. A name out has
   already is passed over; *passed (if not NULL) counts those that were start's (on) and named again off. */
static int split(const char *p, int on, struct startup_prog *out, int n, int room, int *passed)
{
    while (*p && n < room) {
        char name[sizeof out->name];
        size_t k = 0;
        int i;
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        for (; *p && *p != ' '; p++)
            if (k < sizeof name - 1)
                name[k++] = *p;
        name[k] = 0;
        for (i = 0; i < n && strcmp(out[i].name, name); i++)
            ;
        if (i < n) {                            /* (named before: start's wins; twice in one value: once) */
            if (passed && out[i].on && !on)
                (*passed)++;
            continue;
        }
        memcpy(out[n].name, name, k + 1);
        out[n++].on = on;
    }
    return n;
}

int startup_read(const char *start, const char *off, struct startup_prog *out, int room, int *both)
{
    int n;
    if (both)
        *both = 0;
    n = split(start ? start : "", 1, out, 0, room, NULL);
    return split(off ? off : "", 0, out, n, room, both);
}

int startup_write(const struct startup_prog *p, int n, char *start, size_t start_room, char *off, size_t off_room)
{
    size_t a = 0, b = 0, k;
    int i;
    for (i = 0; i < n; i++) {
        size_t *at = p[i].on ? &a : &b;
        k = strlen(p[i].name) + (*at ? 1 : 0);
        if (*at + k > STARTUP_LONGEST)
            return -1;
        *at += k;
    }
    if (a >= start_room || b >= off_room)
        return -1;
    start[0] = off[0] = 0;
    for (a = b = 0, i = 0; i < n; i++)
        if (p[i].on)
            a += (size_t)snprintf(start + a, start_room - a, "%s%s", a ? " " : "", p[i].name);
        else
            b += (size_t)snprintf(off + b, off_room - b, "%s%s", b ? " " : "", p[i].name);
    return 0;
}

void startup_keep_order(struct startup_prog *now, int n, const struct startup_prog *was, int nwas)
{
    struct startup_prog sorted[STARTUP_MAX];
    int i, k, m = 0, taken[STARTUP_MAX];
    if (n > STARTUP_MAX)
        return;
    memset(taken, 0, sizeof taken);
    for (k = 0; k < nwas; k++)                  /* those it had, in its order */
        for (i = 0; i < n; i++)
            if (!taken[i] && !strcmp(now[i].name, was[k].name)) {
                sorted[m++] = now[i], taken[i] = 1;
                break;
            }
    for (i = 0; i < n; i++)                     /* then the new ones */
        if (!taken[i])
            sorted[m++] = now[i];
    memcpy(now, sorted, (size_t)n * sizeof *now);
}
