/* The words for the PC's processor and sound card in the dashboard's footer (facts.h). Nothing of GLOS's: the host's
 * tests/host/dashfacts_test.c builds this file alone. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "facts.h"

/* s with every `what` taken out (in place) */
static void drop(char *s, const char *what)
{
    size_t n = strlen(what);
    char *p;
    while ((p = strstr(s, what)) != NULL)
        memmove(p, p + n, strlen(p + n) + 1);
}

static void squeeze(char *s)                    /* spaces: one between words, none at the ends */
{
    char *r = s, *w = s;
    int space = 0;
    while (*r == ' ')
        r++;
    for (; *r; r++) {
        if (*r == ' ') {
            space = 1;
            continue;
        }
        if (space && w != s)
            *w++ = ' ';
        space = 0;
        *w++ = *r;
    }
    *w = 0;
}

/* A word that is a clock ("1400MHz", "3.06GHz", "@"): the brand string's own, which GLOS's measure replaces */
static int clock_word(const char *w, size_t n)
{
    size_t i = 0;
    if (n == 1 && w[0] == '@')
        return 1;
    while (i < n && ((w[i] >= '0' && w[i] <= '9') || w[i] == '.'))
        i++;
    return i > 0 && n - i == 3 && ((w[i] | 0x20) == 'm' || (w[i] | 0x20) == 'g') && (w[i + 1] | 0x20) == 'h'
           && (w[i + 2] | 0x20) == 'z';
}

static void drop_clocks(char *s)
{
    char *p = s;
    while (*p) {
        size_t n = strcspn(p, " ");
        if (clock_word(p, n))
            memmove(p, p + n, strlen(p + n) + 1);
        else
            p += n;
        while (*p == ' ')
            p++;
    }
}

/* "GenuineIntel family 6 model 5" and the like (no brand string): its family's name; 0 if name isn't so */
static int by_family(const char *name, char *out, size_t room)
{
    static const struct { const char *maker; unsigned family, lo, hi; const char *what; } t[] = {
        { "GenuineIntel", 4, 0, 15, "486" }, { "GenuineIntel", 5, 4, 4, "Pentium MMX" },
        { "GenuineIntel", 5, 0, 15, "Pentium" }, { "GenuineIntel", 6, 1, 1, "Pentium Pro" },
        { "GenuineIntel", 6, 3, 5, "Pentium II" }, { "GenuineIntel", 6, 6, 6, "Celeron" },
        { "GenuineIntel", 6, 7, 8, "Pentium III" }, { "GenuineIntel", 6, 10, 11, "Pentium III" },
        { "GenuineIntel", 6, 9, 9, "Pentium M" }, { "GenuineIntel", 6, 13, 13, "Pentium M" },
        { "GenuineIntel", 15, 0, 15, "Pentium 4" },
        { "AuthenticAMD", 4, 0, 15, "Am486" }, { "AuthenticAMD", 5, 0, 3, "K5" }, { "AuthenticAMD", 5, 6, 7, "K6" },
        { "AuthenticAMD", 5, 8, 8, "K6-2" }, { "AuthenticAMD", 5, 9, 13, "K6-III" }, { "AuthenticAMD", 6, 0, 15, "Athlon" },
        { "AuthenticAMD", 15, 0, 15, "Athlon 64" },
        { "CyrixInstead", 4, 0, 15, "Cyrix 486" }, { "CyrixInstead", 5, 0, 15, "Cyrix 6x86" },
        { "CyrixInstead", 6, 0, 15, "Cyrix 6x86MX" }, { "CentaurHauls", 5, 0, 15, "WinChip" },
        { "CentaurHauls", 6, 0, 15, "VIA C3" } };
    unsigned f, m, i;
    char maker[16];
    const char *at = strstr(name, " family ");
    size_t k;
    if (!at || at - name > 15 || sscanf(at, " family %u model %u", &f, &m) != 2)
        return 0;
    for (k = (size_t)(at - name); k && name[k - 1] == ' '; k--)        /* (the maker's 12 bytes, a space in them) */
        ;
    memcpy(maker, name, k);
    maker[k] = 0;
    for (i = 0; i < sizeof t / sizeof *t; i++)
        if (!strcmp(maker, t[i].maker) && f == t[i].family && m >= t[i].lo && m <= t[i].hi) {
            snprintf(out, room, "%s", t[i].what);
            return 1;
        }
    snprintf(out, room, "%s family %u", maker, f);
    return 1;
}

void facts_cpu(const char *name, unsigned family, unsigned mhz, char *out, size_t room)
{
    char n[64];
    size_t len;
    if (!room)
        return;
    if (!name || !name[0])
        snprintf(n, sizeof n, "%s", family == 4 ? "486" : family == 5 ? "Pentium" : "x86");
    else if (!strncmp(name, "a 486", 5))
        snprintf(n, sizeof n, "486");
    else if (!by_family(name, n, sizeof n)) {
        static const char *const marks[] = { "(R)", "(r)", "(TM)", "(tm)", "(C)", "CPU family", " CPU", " Processor",
                                             " processor", "Genuine ", "Intel ", "AMD " };
        unsigned i;
        snprintf(n, sizeof n, " %s ", name);    /* (spaces round it: " Intel Pentium", "AMD ..." found at its start) */
        for (i = 0; i < sizeof marks / sizeof *marks; i++)
            drop(n, marks[i]);
        drop_clocks(n);
        squeeze(n);
        if (!n[0])
            snprintf(n, sizeof n, "x86");
    }
    len = strlen(n);
    if (len > 28) {                             /* (a pill's room: cut at a word) */
        n[28] = 0;
        if (strrchr(n, ' '))
            *strrchr(n, ' ') = 0;
    }
    if (!mhz)
        snprintf(out, room, "%s", n);
    else if (mhz < 1000)
        snprintf(out, room, "%s %u MHz", n, mhz);
    else {                                      /* (to 10 MHz: "1.4 GHz", "3.06 GHz") */
        unsigned c = (mhz + 5) / 10;
        if (c % 10)
            snprintf(out, room, "%s %u.%02u GHz", n, c / 100, c % 100);
        else if (c % 100)
            snprintf(out, room, "%s %u.%u GHz", n, c / 100, c % 100 / 10);
        else
            snprintf(out, room, "%s %u GHz", n, c / 100);
    }
}

void facts_audio(const char *text, char *out, size_t room)
{
    static const struct { const char *word, *name; } cards[] = {
        { "sb16", "Sound Blaster 16" }, { "crystal", "Crystal CS423x" }, { "es1371", "Ensoniq AudioPCI" },
        { "cmi8738", "C-Media CMI8738" }, { "ess", "ESS AudioDrive" }, { "opti", "OPTi 82C93x" },
        { "ich97", "Intel AC'97" }, { "hda", "HD Audio" }, { "via686", "VIA 686 AC'97" },
        { "via8233", "VIA 8233 AC'97" } };
    const char *line = text, *c;
    char word[24];
    unsigned i;
    if (!room)
        return;
    for (; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL)
        if (!strncmp(line, "audio ", 6))
            break;
    if (!line || !*line) {
        snprintf(out, room, "not known");
        return;
    }
    if (!strncmp(line, "audio off", 9)) {
        snprintf(out, room, "none");
        return;
    }
    c = strstr(line, " card=");
    if (!c || (strchr(line, '\n') && c > strchr(line, '\n'))) {
        snprintf(out, room, "not known");
        return;
    }
    c += 6;
    for (i = 0; i < sizeof word - 1 && c[i] && c[i] != ' ' && c[i] != '\n'; i++)
        word[i] = c[i];
    word[i] = 0;
    for (i = 0; i < sizeof cards / sizeof *cards; i++)
        if (!strcmp(word, cards[i].word)) {
            snprintf(out, room, "%s", cards[i].name);
            return;
        }
    snprintf(out, room, "%s", word[0] ? word : "not known");
}
