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
#define CFG_MODE    4                   /* none, or WIDTHxHEIGHTxBITS (320-4096 x 200-4096 x 8, 16, 24 or 32) */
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
/* (parity plan V1) value checked as a CFG_TEXT setting of that class checks it, its length aside: "line", "host",
   "hostport", "ipcidr", "ipaddr", "iplist", "routes", "pciaddr", "page", "ems", "boot", "colour", "tz", "channel"
   (the class's name in any case; "channel": lower-case letters, digits and hyphens, [update] channel's).
   0, or -1 and why (a line); a class not among them: -1, "no such kind of value". For a form's field that takes
   what a setting takes (the toolkit's gui_check_host, SETUP's PC's name). */
int cfg_check_class(const char *cls, const char *value, char *why, int room);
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

/* ---- templates (parity plan V1; sdk/config/mask.c): WinForms' MaskedTextBox's masks, for the toolkit's fields
   (gui_field_template) and SETUP's. A template is a line of characters, each a position of the text shown:
     0  a digit                         9  a digit, or empty
     #  a digit, + or -, or empty       L  a letter (A-Z, a-z)          ?  a letter, or empty
     A  a letter or a digit             a  a letter or a digit, or empty
     &  any character, a space too      C  any character, or empty
     H  a hexadecimal digit (GLOS's)    h  a hexadecimal digit, or empty
     .  ,  :  /  the region's decimal mark, thousands mark, time and date separators (seps)
     <  >  |  the places after it in lower case, in upper case, as typed (not positions themselves)
     \  the next character a literal; any other character a literal.
   The text shown (text: the caller's, made by mask_show, as long as the template's positions and a NUL) has a
   character a position: each place's own or MASK_EMPTY, each literal itself. A place holds one byte of ASCII that
   prints (a letter is A-Z or a-z), never MASK_EMPTY. A space typed or pasted in a place that isn't & or C empties it.
   The places are fixed: a character typed overwrites its place, a place deleted is left empty, nothing moves.
   seps: four characters, the decimal mark, the thousands mark, the time's and the date's separators (".,:/", and
   so if NULL or shorter). */
#define MASK_EMPTY '_'
#define MASK_MAX   64                   /* positions at most */
int mask_length(const char *mask);      /* the template's positions (the text's length); -1: not a template (a \ at
                                           its end, more than MASK_MAX positions) */
int mask_place(const char *mask, int at);       /* position at: 1 a place, 0 a literal, -1 past the end */
/* text made for value (fitted as mask_paste fits it at position 0; NULL or "": every place empty, which mask_strip
   gives back so). Its length, or -1: not a template, or room too small. */
int mask_show(const char *mask, const char *seps, const char *value, char *text, int room);
/* c typed at position at: a literal there (or before the next place) that c is, stepped over; else into the next
   place if it fits it (its case shifted); else, if c is the next literal after that place, the caret past it (the
   place left as it was: "1/" in 90/90/0000). The caret after it, past the literals that follow (the next place, or
   the end); -1 refused, text unchanged. */
int mask_put(const char *mask, const char *seps, char *text, int at, int c);
/* n bytes of s fitted from position at, place by place: a character that is the literal at its position steps over
   it, MASK_EMPTY (or a space, as above) leaves a place empty, one that fits no place there is dropped (the next
   tried in the same place); what is left when the places run out is dropped. The caret after the last place
   written, past the literals that follow; -1 if no character was taken (text unchanged). */
int mask_paste(const char *mask, const char *seps, char *text, int at, const char *s, int n);
int mask_delete(const char *mask, char *text, int from, int to);       /* the places in [from, to) emptied: how many
                                           had a character */
int mask_complete(const char *mask, const char *text);  /* 1: every place that isn't optional has a character */
/* The value: each place's character in order, the literals left out, an empty place a space, the spaces at the end
   left out; at most room - 1 bytes and a NUL. Its length (0: every place empty), or -1 (room 0). */
int mask_strip(const char *mask, const char *text, char *out, int room);

#endif
