/* MONITOR's records and words, which its pages share (monitor.h).
 *
 * SYS's STAT structure kinds and PROGRAMS (API 2.33's rule): GLOS's own records, one after another, each beginning
 * with its size, GLOS's (a later GLOS's may be longer, an older one's shorter). Each is stepped over by that size
 * and copied into the page's own structure, cut to it or its end left 0: a field a record hasn't is 0, so a page
 * asks MON_HAS for a field whose 0 means something. */
#include <stdio.h>
#include <string.h>

#include "monitor.h"

static unsigned raw[7168];              /* (28 KB: the most DEVICE_LIST gives, 128 records of 2.40's 220 bytes) */

int mon_records(unsigned kind, void *out, unsigned size, int room)
{
    unsigned length = sizeof raw, count = 0, off = 0, have;
    int n = 0, r;
    if (kind == MON_PROGRAMS)
        r = glos_programs((struct glos_program *)raw, sizeof raw, &count);
    else
        r = glos_sys_stat(kind, raw, sizeof raw, &length, &count);
    if (r != 0 && count == 0)                   /* (GLOS_E_ROOM: as many whole ones as fit, read) */
        return 0;
    have = length < sizeof raw ? length : sizeof raw;
    while (n < room && (unsigned)n < count && off + 4 <= have) {
        unsigned s;
        memcpy(&s, (unsigned char *)raw + off, 4);
        if (s < 4 || off + s > have)
            break;
        memset((char *)out + (size_t)n * size, 0, size);
        memcpy((char *)out + (size_t)n * size, (unsigned char *)raw + off, s < size ? s : size);
        off += s;
        n++;
    }
    return n;
}

void mon_kb(char *b, size_t room, unsigned kb)
{
    if (kb >= 10240)
        snprintf(b, room, GUI_T("%u MB"), kb / 1024);
    else
        snprintf(b, room, GUI_T("%u KB"), kb);
}

void mon_bytes(char *b, size_t room, unsigned n)
{
    if (n < 1024)
        snprintf(b, room, n == 1 ? GUI_T("%u byte") : GUI_T("%u bytes"), n);
    else if (n < 10240)
        snprintf(b, room, GUI_T("%u.%u KB"), n / 1024, n % 1024 * 10 / 1024);
    else if (n < 1048576)
        snprintf(b, room, GUI_T("%u KB"), n / 1024);
    else if (n < 10485760)
        snprintf(b, room, GUI_T("%u.%u MB"), n / 1048576, n % 1048576 * 10 / 1048576);
    else
        snprintf(b, room, GUI_T("%u MB"), n / 1048576);
}

void mon_rate(char *b, size_t room, unsigned n)
{
    if (n < 1024)
        snprintf(b, room, GUI_T("%u B/s"), n);
    else if (n < 10240)
        snprintf(b, room, GUI_T("%u.%u KB/s"), n / 1024, n % 1024 * 10 / 1024);
    else if (n < 1048576)
        snprintf(b, room, GUI_T("%u KB/s"), n / 1024);
    else
        snprintf(b, room, GUI_T("%u.%u MB/s"), n / 1048576, n % 1048576 * 10 / 1048576);
}

void mon_ip(char *b, size_t room, unsigned ip)
{
    snprintf(b, room, "%u.%u.%u.%u", ip & 255, ip >> 8 & 255, ip >> 16 & 255, ip >> 24);
}

/* ---- (stat kinds stage two) whose a thread, a stream or the card is: PROGRAMS' names, read again at most each half
   second (the pages that want them ask as they are filled). */
static struct glos_program names[96];
static int nnames;
static unsigned names_at;

static void read_names(void)
{
    unsigned now = glos_ticks();
    if (names_at && now - names_at < 500)
        return;
    names_at = now ? now : 1;
    nnames = mon_records(MON_PROGRAMS, names, sizeof names[0], 96);
}

const char *mon_app_name(unsigned id)
{
    int i;
    read_names();
    for (i = 0; i < nnames; i++)
        if (names[i].kind == GLOS_PROG_APP && names[i].id == id)
            return names[i].name;
    return NULL;
}

const char *mon_machine_name(unsigned machine)
{
    int i, app = -1;
    read_names();
    for (i = 0; machine && i < nnames; i++)
        if (MON_HAS(struct glos_program, &names[i], machine) && names[i].machine == machine) {
            if (names[i].kind == GLOS_PROG_JOB)
                return names[i].name;           /* (a DOS program in it, before an app it runs) */
            if (app < 0)
                app = i;
        }
    return app >= 0 ? names[app].name : NULL;
}

void mon_whose(unsigned app, unsigned machine, char *b, size_t room)
{
    const char *a = app ? mon_app_name(app) : NULL, *m = machine ? mon_machine_name(machine) : NULL;
    if (machine && (m || a))
        snprintf(b, room, GUI_T("%s, in machine %u"), m ? m : a, machine);
    else if (machine)
        snprintf(b, room, GUI_T("Machine %u"), machine);
    else if (a)
        snprintf(b, room, "%s", a);
    else
        snprintf(b, room, GUI_T("App %u"), app);
}
