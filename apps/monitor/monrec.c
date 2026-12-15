/* MONITOR's records and words, which its pages share (monitor.h).
 *
 * SYS's STAT structure kinds and PROGRAMS (API 2.33's rule): GLOS's own records, one after another, each beginning
 * with its size, GLOS's (a later GLOS's may be longer, an older one's shorter). Each is stepped over by that size
 * and copied into the page's own structure, cut to it or its end left 0: a field a record hasn't is 0, so a page
 * asks MON_HAS for a field whose 0 means something. */
#include <stdio.h>
#include <string.h>

#include "monitor.h"

static unsigned raw[3072];              /* (12 KB: the most DEVICE_LIST gives, 128 records of GLOS's 96 bytes) */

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
