/* GLOS.CFG's settings (PRD §10.7, D53; docs/milestones-m9.md step B): every
 * setting GLOS has, described once. The loader reads the file with it, the
 * kernel keeps and writes the file and applies what it can at once with it,
 * `glos config` and GLOS_FN_CONFIG answer from it, and the Control Panel is
 * drawn from it. Plain C (sdk/config/cfg.c), for Open Watcom, the kernel,
 * DJGPP and the host.
 *
 * The file: [section] lines, then KEY = VALUE lines; whole lines of
 * comment (";" or "#"); a value runs to its line's end (PATH has
 * semicolons). A [program NAME.EXT] section is a program's profile (PRD
 * D36); [open] has a key per kind of file (".TXT = NOTEPAD.EXE"). */
#ifndef GLOS_CONFIG_H
#define GLOS_CONFIG_H

/* A setting's kind of value. */
#define CFG_CHOICE  1                   /* one of `choices` ("on|off"; any case) */
#define CFG_NUMBER  2                   /* min..max, or one of `choices` as well ("off") */
#define CFG_TEXT    3                   /* up to max characters of the class `choices` names (CFG_CLASS_) */
#define CFG_MODE    4                   /* none, or WIDTHxHEIGHTxBITS (320-1600 x 200-1200 x 8, 16 or 32) */
#define CFG_PATH    5                   /* a DOS path, up to max characters */
#define CFG_BLASTER 6                   /* a BLASTER line: A220 I5 D1 H5 (A, I, D, H, others kept) */
#define CFG_ENV     7                   /* NAME=VALUE; the key may come more than once */

/* When a change takes effect. */
#define CFG_NOW      0                  /* at once */
#define CFG_RESTART  1                  /* at GLOS's next start */
#define CFG_PROGRAM  2                  /* when the program next starts */
#define CFG_DESKTOP  3                  /* when the desktop next starts */
#define CFG_APP      4                  /* when an app next starts */

struct cfg_key {
    const char *section;                /* "display"; "program" for every [program NAME.EXT] */
    const char *key;                    /* "mode"; "*" for any (an [open] section's extensions) */
    unsigned char type, when;
    long min, max;                      /* CFG_NUMBER's range; CFG_TEXT's and CFG_PATH's longest */
    const char *choices;                /* CFG_CHOICE's (and CFG_NUMBER's words); CFG_TEXT's class */
    const char *def;                    /* the default, as text ("" for none) */
    const char *label;                  /* the Control Panel's */
    const char *desc;                   /* a line: what it does */
};

extern const struct cfg_key cfg_schema[];
extern const int cfg_schema_n;

/* The sections a file may have, in the order the Control Panel shows them. */
extern const char *const cfg_sections[];

const struct cfg_key *cfg_find(const char *section, const char *key);  /* section: "program FWHEEL.EXE" too */

/* 0 if value is right for k; else -1 and why (a line) in why. */
int cfg_check(const struct cfg_key *k, const char *value, char *why, int room);
/* (C3a) IPv4 as GLOS.CFG writes it, each address as lwIP keeps one in memory (the first number in the low byte):
   a.b.c.d (the character after it, or 0); a.b.c.d/nn or a.b.c.d m.m.m.m (the size in bits, or -1); one or two
   separated by spaces or commas (how many, or -1). */
const char *cfg_ip4(const char *s, unsigned long *ip);
int cfg_ip4_net(const char *s, unsigned long *ip, unsigned long *mask);
int cfg_ip4_list(const char *s, unsigned long out[2]);
/* (C3c) [net] routes: networks a.b.c.d/nn, each with its router and "metric n" if not 1, separated by commas;
   at most max into the arrays (or none: 0 pointers, only checked); how many, or -1. */
int cfg_routes(const char *s, unsigned long *dest, unsigned long *mask, unsigned long *gw, unsigned *metric, int max);

/* GLOS.CFG's text (in, n bytes) with one key set, into out: its line in the section changed (the first; any more
   taken out), or added after the section's last line that isn't blank, or the section added at the end with it.
   Lines end as the text's first one does (CR LF if it has none); comments and other lines as they were. The new
   length, or -1 if it doesn't fit in room. (DISK n INSTALL's /SET: GLOS.CFG as it is copied; no check of the
   value: cfg_check's.) */
int cfg_text_set(const char *in, int n, const char *section, const char *key, const char *value, char *out, int room);

/* The section's kind: "program" for "program NAME.EXT", else the section itself (lower case) into out. */
void cfg_kind(const char *section, char *out, int room);

/* A section name as written: "display", "program FWHEEL.EXE" (the name upper case). */
int cfg_section_ok(const char *section);

/* [memory] stub_page's value (docs/upper-memory.md): 0 off, 1 auto, the segment of a 4 KB page from C800h to
   EF00h written as four hex digits (D800), or -1. */
long cfg_page(const char *value);
/* [desktop] colour: 0 a colour (*rgb 0x00RRGGBB, from six hexadecimal digits RRGGBB), 1 "theme" (the theme's own
   desktop colour), -1 neither. */
int cfg_colour(const char *value, unsigned *rgb);

#endif
