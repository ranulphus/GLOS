/* GLOS.CFG in the kernel (PRD §10.7, D53; docs/milestones-m9.md step B;
 * include/glos/config.h is the schema).
 *
 * The kernel keeps the file's lines, as they are, and is their keeper from
 * when it has read them: glos config and GLOS_FN_CONFIG read and change
 * them, a change is checked against the schema, made to the lines (the
 * changed line in place, a new key at its section's end, a new section at
 * the file's end: comments, blank lines, order and unknown keys all kept),
 * applied at once where the setting can be, and written back to the file.
 *
 * The file is read and written through the DOS server (dos.c), which makes
 * its calls only while the resident stub is idle: so a thread of its own
 * does it, and waits. Until the file has been read, a change is refused (it
 * would be lost); the settings in effect meanwhile are those the loader
 * read. The copy in memory is the one that counts: the file catches up. */
#include <string.h>

#include "glos/bootinfo.h"
#include "glos/config.h"
#include "kcfg.h"
#include "update.h"
#include "sshauth.h"
#include "agent.h"
#include "cache.h"
#include "clock.h"
#include "display.h"
#include "lcon.h"
#include "gpu.h"
#include "joy.h"
#include "usb.h"
#include "mixer.h"
#include "mixgain.h"
#include "nic.h"
#include "vm.h"
#include "shellwords.h"
#include "desk.h"
#include "theme.h"
#include "dos.h"
#include "glos/region.h"
#include "idle.h"
#include "services.h"
#include "io.h"
#include "kdata.h"
#include "secrets.h"
#include "pci.h"
#include "arch.h"
#include "keymap.h"
#include "kfile.h"
#include "kprintf.h"
#include "power.h"
#include "mgadisp.h"
#include "mm.h"
#include "sched.h"
#include "timer.h"

#define MAX_LINES 512
#define MAX_TEXT  16384u                        /* the file's bytes at most */

static struct {
    char *line[MAX_LINES];                      /* each kmalloc'd, without its line end */
    u32 n;
    char path[80];
    u8 loaded, failed, dirty, writing;
    volatile u8 settled;                        /* the first read is over and the DOS server let go */
    u32 writes, write_errors, changes;
    struct waitq q, lockq;
    struct thread *owner;
    void (*apply)(const char *section, const char *key, const char *value);
} c;

static void lock(void)
{
    u32 f = irq_save();
    while (c.owner && c.owner != current)
        thread_block(waitq_named(&c.lockq, "settings"));
    c.owner = current;
    irq_restore(f);
}

static void unlock(void)
{
    u32 f = irq_save();
    c.owner = 0;
    thread_wake(&c.lockq);
    irq_restore(f);
}

static int lower(int ch) { return ch >= 'A' && ch <= 'Z' ? ch + 32 : ch; }

static const char *chr(const char *s, int ch)          /* (the kernel's C library has no strchr) */
{
    for (; *s; s++)
        if (*s == ch)
            return s;
    return 0;
}

static int same(const char *a, const char *b)
{
    for (; *a && lower((u8)*a) == lower((u8)*b); a++, b++)
        ;
    return !*a && !*b;
}

static char *dup(const char *s, u32 n)
{
    char *d = kmalloc(n + 1);
    if (d) {
        memcpy(d, s, n);
        d[n] = 0;
    }
    return d;
}

/* ---- parsing the lines */

/* Line i's section header, into sec ("program FWHEEL.EXE": the word "program" and the name, one space): 1 if
   it is one. */
static int header(const char *l, char *sec, u32 room)
{
    const char *e;
    u32 n = 0;
    while (*l == ' ' || *l == '\t')
        l++;
    if (*l != '[' || !(e = chr(l, ']')))
        return 0;
    for (l++; l < e && (*l == ' ' || *l == '\t'); l++)
        ;
    while (l < e && n < room - 1) {
        if (*l == ' ' || *l == '\t') {          /* (inner spaces: one) */
            while (l < e && (*l == ' ' || *l == '\t'))
                l++;
            if (l < e && n < room - 1)
                sec[n++] = ' ';
            continue;
        }
        sec[n++] = *l++;
    }
    sec[n] = 0;
    return 1;
}

/* Line l as KEY = VALUE: the key's and the value's start and length; 0 if it isn't one. */
static int pair(const char *l, const char **k, u32 *kn, const char **v, u32 *vn)
{
    const char *eq, *e;
    while (*l == ' ' || *l == '\t')
        l++;
    if (*l == ';' || *l == '#' || *l == '[' || !*l || !(eq = chr(l, '=')))
        return 0;
    for (e = eq; e > l && (e[-1] == ' ' || e[-1] == '\t'); e--)
        ;
    *k = l, *kn = (u32)(e - l);
    for (l = eq + 1; *l == ' ' || *l == '\t'; l++)
        ;
    for (e = l + strlen(l); e > l && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r'); e--)
        ;
    *v = l, *vn = (u32)(e - l);
    return *kn > 0;
}

static int same_n(const char *a, u32 an, const char *b)
{
    u32 i;
    for (i = 0; i < an; i++)
        if (!b[i] || lower((u8)a[i]) != lower((u8)b[i]))
            return 0;
    return !b[an];
}

/* The section a line is in (the last header above it), into sec. "" before the first. */
static void section_of(u32 i, char *sec, u32 room)
{
    sec[0] = 0;
    while (i-- > 0)
        if (header(c.line[i], sec, room))
            return;
}

/* The lines of section: the header's index (or -1) and the index after its last line. */
static int find_section(const char *section, u32 *end)
{
    char sec[48];
    u32 i;
    int at = -1;
    for (i = 0; i < c.n; i++) {
        if (header(c.line[i], sec, sizeof sec)) {
            if (at >= 0)
                break;
            if (same(sec, section))
                at = (int)i;
        }
    }
    *end = i;
    return at;
}

/* ---- reading */

int kcfg_loaded(void) { return c.loaded; }
int kcfg_settled(void) { return c.settled; }

/* A start's settings set aside (the start-up menu's F8, docs/v1/native-dos.md: bootinfo's cfg_aside), copied at
   kcfg_init: "section.key=value" lines. */
static char aside[sizeof ((struct bootinfo *)0)->cfg_aside + 1];

/* Setting section.key in this start's set-aside list into out: 1, or -1 (not there). */
static int aside_get(const char *section, const char *key, char *out, u32 room)
{
    const char *p = aside;
    u32 sn = (u32)strlen(section), kn = (u32)strlen(key);

    while (*p) {
        const char *e = p, *v;
        u32 n;

        while (*e && *e != '\n')
            e++;
        if ((u32)(e - p) > sn + kn + 1 && !strncmp(p, section, sn) && p[sn] == '.' && !strncmp(p + sn + 1, key, kn)
            && p[sn + 1 + kn] == '=') {
            v = p + sn + kn + 2;
            n = (u32)(e - v);
            if (n > room - 1)
                n = room - 1;
            memcpy(out, v, n);
            out[n] = 0;
            return 1;
        }
        p = *e ? e + 1 : e;
    }
    return -1;
}

int kcfg_get(const char *section, const char *key, char *out, u32 room)
{
    if (room && aside[0] && cfg_find(section, key) && aside_get(section, key, out, room) > 0)
        return 1;
    return kcfg_get_file(section, key, out, room);
}

int kcfg_get_file(const char *section, const char *key, char *out, u32 room)
{
    const struct cfg_key *k = cfg_find(section, key);
    u32 end, i, n = 0;
    int at, found = 0;
    if (!k || room == 0)
        return -1;
    lock();
    at = find_section(section, &end);
    for (i = at < 0 ? end : (u32)at + 1; at >= 0 && i < end; i++) {
        const char *kk, *v;
        u32 kn, vn;
        if (pair(c.line[i], &kk, &kn, &v, &vn) && same_n(kk, kn, key)) {
            if (k->type == CFG_ENV && found) {  /* (env: every line, one to a line) */
                if (n < room - 1)
                    out[n++] = '\n';
            } else {
                n = 0;
            }
            if (vn > room - 1 - n)
                vn = room - 1 - n;
            memcpy(out + n, v, vn);
            n += vn;
            found = 1;
        }
    }
    unlock();
    if (!found) {
        n = strlen(k->def);
        if (n > room - 1)
            n = room - 1;
        memcpy(out, k->def, n);
    }
    out[n] = 0;
    return found;
}

/* (N6g.5) A section's name with DOS's wildcards, * any run of characters and ? one, against a program's file
   name (both upper case): [program T??.EXE], [program D*.EXE] (DOS-GL's runner's programs, kept in the system VM by
   one line each while machines are new to its benches). */
static int wild(const char *pat, const char *name)
{
    for (; *pat; pat++, name++) {
        if (*pat == '*') {
            for (pat++; *name; name++)
                if (wild(pat, name))
                    return 1;
            return wild(pat, name);
        }
        if (!*name || (*pat != '?' && lower((u8)*pat) != lower((u8)*name)))
            return 0;
    }
    return !*name;
}

/* The [program NAME.EXT] section for program file name prog (upper case): the same NAME.EXT, or the same
   NAME when either has no extension (session.c's rule), into sec; else (N6g.5) the first whose name has * or ? and
   matches it. 0, or -1. */
static int profile_section(const char *prog, char *sec, u32 room)
{
    char s[48];
    u32 i, n, m;
    int pass;
    for (n = 0; prog[n] && prog[n] != '.'; n++) ;
    lock();
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < c.n; i++) {
            const char *name;
            if (!header(c.line[i], s, sizeof s) || strncmp(s, "program ", 8))
                continue;
            name = s + 8;
            for (m = 0; name[m] && name[m] != '.'; m++) ;
            if (pass == 0 ? same(name, prog) || (m == n && !strncmp(name, prog, n) && (!name[m] || !prog[n]))
                          : (chr(name, '*') || chr(name, '?')) && wild(name, prog)) {
                ksnprintf(sec, room, "%s", s);
                unlock();
                return 0;
            }
        }
    unlock();
    return -1;
}

/* (soft FM, 2026-12-11) A profile's direct written by GLOS, not by the user: 1 learned (the vif-stuck watchdog's,
   session_learn_direct), 2 library (the Games library's, for a game known to need it); 0 anything else (0, 1: the
   user's, as written by hand or chosen in the Control Panel or the Games library's page). Any case. */
int kcfg_direct_auto(const char *v)
{
    static const char *const w[2] = { "learned", "library" };
    u32 k, i;
    for (k = 0; k < 2; k++) {
        for (i = 0; w[k][i] && (v[i] | 0x20) == w[k][i]; i++) ;
        if (!w[k][i] && !v[i])
            return (int)k + 1;
    }
    return 0;
}

int kcfg_profile_key(const char *name, const char *key, char *v, u32 room)
{
    char sec[48];
    if (room)
        v[0] = 0;
    if (!c.loaded || strlen(name) > 12 || profile_section(name, sec, sizeof sec) != 0)
        return -1;
    return kcfg_get(sec, key, v, room);
}

/* The program's profile from its section (supervisor.md §11.2): 0, or -1 if it has none. */
int kcfg_profile(const char *name, struct bi_profile *p)
{
    char sec[48], v[200];
    u32 n = strlen(name);
    if (!c.loaded || n > 12)
        return -2;                              /* (not read yet: the loader's profiles) */
    if (profile_section(name, sec, sizeof sec) != 0)
        return -1;
    memset(p, 0, sizeof *p);
    memcpy(p->name, sec + 8, strlen(sec + 8) < sizeof p->name ? strlen(sec + 8) + 1 : sizeof p->name - 1);
    kcfg_get(sec, "direct", v, sizeof v);
    if (v[0] == '1')
        p->flags |= BI_PROF_DIRECT;
    else if (kcfg_direct_auto(v) == 1)
        p->flags |= BI_PROF_LEARNED;
    else if (kcfg_direct_auto(v) == 2)
        p->flags |= BI_PROF_LIBRARY;
    kcfg_get(sec, "memory", v, sizeof v);
    if ((v[0] | 32) == 'n' && (v[1] | 32) == 'o' && (v[2] | 32) == 'n' && (v[3] | 32) == 'e' && !v[4])
        p->memory_kb = BI_MEM_NONE;             /* (none: no limit; auto, or 0: its kind's, session_cap_kb) */
    else {
        const char *q = v;
        while (*q >= '0' && *q <= '9')
            p->memory_kb = p->memory_kb * 10 + (u32)(*q++ - '0');
    }
    if (kcfg_get(sec, "env", v, sizeof v) > 0) {
        u32 i, o = 0;
        for (i = 0; v[i] && o < sizeof p->env - 2; i++)
            p->env[o++] = v[i] == '\n' ? 0 : v[i];
        p->env[o++] = 0;
        p->env[o] = 0;
    }
    return 0;
}

/* ---- changing */

static int insert(u32 at, char *l)
{
    if (c.n >= MAX_LINES || !l)
        return -1;
    memmove(&c.line[at + 1], &c.line[at], (c.n - at) * sizeof c.line[0]);
    c.line[at] = l;
    c.n++;
    return 0;
}

static void drop(u32 at)
{
    kfree(c.line[at]);
    memmove(&c.line[at], &c.line[at + 1], (c.n - at - 1) * sizeof c.line[0]);
    c.n--;
}

static u32 text_size(void)
{
    u32 i, t = 0;
    for (i = 0; i < c.n; i++)
        t += strlen(c.line[i]) + 2;
    return t;
}

/* "KEY = VALUE" for a new line */
static char *make_line(const char *key, const char *value)
{
    u32 kn = strlen(key), vn = strlen(value);
    char *l = kmalloc(kn + vn + 4);
    if (l) {
        memcpy(l, key, kn);
        memcpy(l + kn, " = ", 3);
        memcpy(l + kn + 3, value, vn + 1);
    }
    return l;
}

static void wake_writer(void)
{
    u32 f = irq_save();
    c.dirty = 1;
    thread_wake(&c.q);
    irq_restore(f);
}

/* Set (value) or unset (value NULL) a key. env takes lines separated by ';' or '\n', each one line. The
   setting's `when`, or -1 with why. */
int kcfg_set(const char *section, const char *key, const char *value, char *why, u32 room)
{
    const struct cfg_key *k = cfg_find(section, key);
    const char *given = value;                  /* (value is used up below; this is what was asked for) */
    char one[200], semi = ';';                  /* (env: lines, or with none, parts by ";" as ssh gives them) */
    u32 end, i;
    int at, r;
    if (!k || !cfg_section_ok(section)) {
        ksnprintf(why, room, "no such setting: [%s] %s", section, key);
        return -1;
    }
    if (!c.loaded) {
        ksnprintf(why, room, c.failed ? "GLOS.CFG couldn't be read" : "GLOS.CFG isn't read yet");
        return -1;
    }
    if (value) {                                /* every part checked first */
        const char *p = value;
        for (i = 0; value[i]; i++)
            if (value[i] == '\n')
                semi = '\n';
        do {
            u32 n = 0;
            while (*p && (k->type != CFG_ENV || (*p != semi && *p != '\n')) && n < sizeof one - 1)
                one[n++] = *p++;
            one[n] = 0;
            if (*p)
                p++;
            if (cfg_check(k, one, why, (int)room) != 0)
                return -1;
        } while (k->type == CFG_ENV && *p);
    }
    lock();
    at = find_section(section, &end);
    for (i = at < 0 ? end : (u32)at + 1; at >= 0 && i < end;) {        /* the key's lines go */
        const char *kk, *v;
        u32 kn, vn;
        if (pair(c.line[i], &kk, &kn, &v, &vn) && same_n(kk, kn, key)) {
            if (k->type != CFG_ENV && value) {  /* (one: changed in place) */
                char *l = make_line(key, value);
                if (!l) {
                    unlock();
                    ksnprintf(why, room, "no memory");
                    return -1;
                }
                kfree(c.line[i]);
                c.line[i] = l;
                value = 0;
                i++;
                continue;
            }
            drop(i);
            end--;
            continue;
        }
        i++;
    }
    if (!given && at >= 0) {                    /* (M10) unset: a section with nothing left but blank lines goes, with
                                                   the blank line before it, as a set made them; a package's profile
                                                   taken out leaves the file as it was */
        u32 j;
        for (j = (u32)at + 1; j < end && !c.line[j][0]; j++) ;
        if (j == end) {
            drop((u32)at);
            if (at > 0 && !c.line[at - 1][0])
                drop((u32)at - 1);
        }
    }
    r = 0;
    if (value) {
        const char *p = value;
        if (at < 0) {                           /* a new section at the end, after a blank line */
            char hdr[48];
            if (c.n && c.line[c.n - 1][0])
                r |= insert(c.n, dup("", 0));
            ksnprintf(hdr, sizeof hdr, "[%s]", section);
            r |= insert(c.n, dup(hdr, strlen(hdr)));
            end = c.n;
        }
        while (end > (u32)(at < 0 ? 0 : at + 1) && !c.line[end - 1][0])
            end--;                              /* (after the section's last line, before blank ones) */
        do {
            u32 n = 0;
            while (*p && (k->type != CFG_ENV || (*p != semi && *p != '\n')) && n < sizeof one - 1)
                one[n++] = *p++;
            one[n] = 0;
            if (*p)
                p++;
            r |= insert(end++, make_line(key, one));
        } while (k->type == CFG_ENV && *p);
    }
    if (text_size() > MAX_TEXT)
        r = -1;
    c.changes++;
    unlock();
    if (r) {
        ksnprintf(why, room, "GLOS.CFG is too long");
        return -1;
    }
    wake_writer();
    if (k->when == CFG_NOW)
        kcfg_apply(section, key, given ? given : k->def);
    if (c.apply)
        c.apply(section, key, given ? given : k->def);
    return k->when;
}

/* ---- what can be applied at once */

static u32 num(const char *s)
{
    u32 v = 0;
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (u32)(*s++ - '0');
    return v;
}

/* [region] as it is now: the schema's defaults until the file is read. */
static struct region region = { REGION_YMD, '-', 0, '.', ',', 1, 0, "us", "en" };

/* [display] write_combining (the owner, 2026-11-14, after the MTRR command's trial): the video card's linear
   framebuffer made write-combining as GLOS starts. auto (the default): for the cards it has been checked on with
   real hardware, whose registers are in a range of their own (Matrox's G-series: the G400 measured; NVIDIA's
   TNT and TNT2: the TNT2 M64 measured; NV11, the Quadro2 MXR: bench E; NV34, the FX 5200: bench G; NV43, the
   GeForce 6200, and G73, the GeForce 7600 GT: p4cuda); on: any card with a framebuffer PCI shows; off. A card auto leaves alone is said in the
   log, and MTRR LFB ON still tries it by hand. (ATI's Rage Pro and S3's cards have registers
   inside the framebuffer's range: not auto's until looked at; the Trio3D since 2026-12-03, below. The Rage 128 Pro, 1002:5046, has them in a BAR of
   its own: auto's since 2026-11-23, after DOS-GL's Glide and DOS-GL conformance and GTA's replays were the same
   with its aperture write-combining on bench B.)
   The NVIDIA cards' checks by DOS-GL, each its framebuffer's whole range:
   - NV11, bench E's 0113: conformance 44/44, GLQuake 65.0 -> 70.1 fps, nothing wrong (2026-11-27).
   - NV34, the FX 5200 (0322), bench G, 128 MB: conformance 45/45 at 16 and 32 bits, Glide 26/27 as without, GTA's
     and Screamer Rally's replays the same, GLQuake 71.2 -> 75.3 fps (2026-12-01).
   - NV43, the GeForce 6200 (014F), p4cuda, 128 MB of a 64-bit BAR 1 (MTRR WC E0000000 128): conformance 46/46 at
     16 and 32 bits, Glide 26/27 (t22: a capture device), GTA's and Screamer Rally's replays as without, no trap,
     time-out or GLOS-WARN; GLQuake demo1 640x480 68.5 -> 191.1 fps, -mtex 59.1 -> 171.5, 320x200 59.8 -> 139.0,
     -mtex 52.0 -> 135.1 (2026-12-02).
   - G73, the GeForce 7600 GT (0391), p4cuda, 256 MB of a 64-bit BAR 1 (MTRR WC D0000000 256): conformance 46/46 at
     16 and 32 bits, Glide 26/27 (t22), GTA's and Screamer Rally's replays as on the 6200, no trap or GLOS-WARN;
     GLQuake demo1 640x480 229.8 fps (-mtex 216.5), 320x200 139.8 (138.3) (2026-12-02, the 6200 swapped out). */
static void wc_config(void)
{
    static u8 done;
    const struct pci_dev *card = 0;
    char v[8];
    u32 base = 0, bytes;
    int known, e;
    if (done)
        return;
    done = 1;
    v[0] = 0;
    kcfg_get("display", "write_combining", v, sizeof v);
    if (same(v, "off") || !(bytes = pci_lfb_range(&base, &card)))
        return;
    known = (card->vendor == 0x102B && (card->device == 0x0520 || card->device == 0x0521 || card->device == 0x0525
                                        || card->device == 0x1000 || card->device == 0x1001 || card->device == 0x2527))
        || (card->vendor == 0x10DE && (card->device == 0x0020 || (card->device >= 0x0028 && card->device <= 0x002F)
                                       || (card->device >= 0x0110 && card->device <= 0x0113)
                                       || card->device == 0x0322 || card->device == 0x014F || card->device == 0x0391))
        || (card->vendor == 0x1002 && (card->device == 0x5046      /* (phase H tier 2: the Rage 128 Pro, its
                                                   registers in a BAR of their own; checked on bench B by DOS-GL,
                                                   2026-11-23) */
                                       || card->device == 0x5159      /* (... and the Radeon 7000 VE, the same way:
                                                   DOS-GL's and Glide's conformance and its own tests, 2026-11-24) */
                                       || card->device == 0x5157      /* (... and the Radeon 7500 LE, the same day) */
                                       || card->device == 0x5B63      /* (... and the Radeon X550, RV370, bench F:
                                                   65 -> 1,286 MB/s, nothing wrong, 2026-11-25) */
                                       || (card->device >= 0x4150 && card->device <= 0x4156)  /* (... and the
                                                   RV350s, RetroGPU's radeon.h: the 9600/9550s and FireGL T2s, and the
                                                   Mobility 9600s below; checked on t42pro's Mobility 9600, 1002:4E50,
                                                   by DOS-GL, 2026-12-16: DWC read back exact both ways, dword stores
                                                   52 -> 176 MB/s, a 640x480 frame 11.6 -> 3.4 ms) */
                                       || (card->device >= 0x4E50 && card->device <= 0x4E56 && card->device != 0x4E55)
                                       || card->device == 0x5961))    /* (... and the Radeon 9200, RV280, bench B,
                                                   DOS-GL 2026-12-06: its transform engine's draws, written into the
                                                   card's memory, 50 -> 12 us of CPU each; Fifth Wheel FW1 on the engine
                                                   35.7 -> 96.2 fps, GLQuake the same; video memory read back exact,
                                                   DOS-GL's conformance 50/50 at 16 and 32 bits, Glide's 26/27 (t22),
                                                   GTA's and Screamer Rally's replays within tolerance) */
        /* (S3's Trio3D, 5333:8904, bench A: its registers at +16 MB in the one 64 MB BAR, the range BAR 0's first
           16 MB (pci_lfb_range's S3 cap), so they stay outside it. DOS-GL, 2026-12-03, its range f4000000 16 MB:
           Glide's conformance 26/27 and DOS-GL's 48/48 the same as without; GTA's replay's frame the same; VWC's
           stores 48 -> 174 MB/s (dwords), 24 -> 171 (16-bit), a 640x480x16 frame 13.0 -> 3.4 ms, the read-back
           and the engine's view of the CPU's writes exact both ways) */
        || (card->vendor == 0x5333 && card->device == 0x8904)
        /* (S3's Savage4, 5333:8A22, bench E: BAR 1's first 32 MB (pci_lfb_range's cap), its registers in BAR 0.
           DOS-GL, 2026-12-06, native GLOS b233b719, MTRR LFB ON against OFF in one boot: the CPU's writes to the
           card's memory 65.5 -> 190.5 MB/s, reads 6.7 the same, 4 MB written and read back exact; GLQuake demo1
           640x480x16 61.4 -> 67.9 fps by command DMA, Fifth Wheel FW1 88.6 the same; DOS-GL's conformance 49/49
           at 16 and at 32 bits, Glide's 26/27 (t22), GTA's and Screamer Rally's replays' frames the same) */
        || (card->vendor == 0x5333 && card->device == 0x8A22)
        /* (SiS 6326, 1039:6326, the P3 (bench B): its range df000000 8 MB. DOS-GL's SiS lane, 2026-12-14, a Dec 11
           kernel, MTRR LFB ON against OFF in one boot: dword stores 9 -> 45 MB/s, 16-bit 4 -> 45, reads 8 -> 6, a
           640x480x16 frame copied 66.6 -> 17.0 ms (in a machine 67.2 -> 17.2); written memory read back exact, the
           2D engine's and the 3D engine's views of the CPU's writes exact (262,144 dwords; 81,920 and 288,000
           pixels), in the system VM and in a machine; GTA's replay 13.0 -> 13.4 fps and Screamer Rally's 10.4 ->
           11.6 with their frames the same, GLQuake demo1 8.54 -> 8.72) */
        || (card->vendor == 0x1039 && card->device == 0x6326);
    if (!same(v, "on") && !known) {
        kprintf("GLOS-MTRR wc skip card=%04x:%04x reason=unchecked-card (MTRR LFB ON tries it)\n", card->vendor, card->device);
        return;
    }
    e = mtrr_wc(base, bytes, 1);
    if (e)
        kprintf("GLOS-MTRR wc none card=%04x:%04x reason=%s\n", card->vendor, card->device,
                e == 1 ? "bios-has-it" : e == -1 ? "cpu" : e == -3 ? "meets-a-range" : e == -4 ? "no-range-free" : "range");
}

const struct region *kcfg_region(void) { return &region; }

int kcfg_layout(void)                       /* keymap.h's number for [region] layout */
{
    int id = keymap_id(region.layout);
    return id < 0 ? KEYMAP_US : id;
}

/* [display] refresh at start-up: the desktop's first mode was set before this file was read (the loader gives
   its size), so it is set again at the rate asked for; auto leaves it as it is. */
/* [display] quarter (display modes M6): the first mode set comes before GLOS.CFG is read, so a way other than auto
   lists the modes again, and the mode asked for is tried again if it fell back without them. */
static void quarter_config(void)
{
    char v[12];
    if ((kcfg_get("display", "quarter", v, sizeof v) >= 0 && !same(v, "auto"))
        || (kcfg_get("display", "aspect", v, sizeof v) >= 0 && !same(v, "stretch")))
        display_quarter_changed();              /* (M9's aspect the same way) */
}

static void refresh_config(void)
{
    char v[8];
    if (kcfg_get("display", "refresh", v, sizeof v) >= 0 && !same(v, "auto"))
        display_refresh_changed();
}

void kcfg_apply(const char *section, const char *key, const char *v)
{
    if (same(section, "display") && same(key, "mode")) {
        u32 w = num(v), h = 0, b = 0;
        const char *p = chr(v, 'x');
        if (p) {
            h = num(p + 1);
            if ((p = chr(p + 1, 'x')) != 0)
                b = num(p + 1);
        }
        if (same(v, "none"))
            display_ask(DISPLAY_OFF, 0, 0, 0);
        else
            display_ask(DISPLAY_ON, w, h, b);
    } else if (same(section, "display") && same(key, "refresh")) {
        display_refresh_changed();
    } else if (same(section, "shell") && same(key, "text_mode")) {
        lcon_text_mode_changed();               /* (display modes M10: the PC's screen at its next turn) */
    } else if (same(section, "display") && (same(key, "quarter") || same(key, "aspect"))) {
        display_quarter_changed();              /* (display modes M6: the modes listed again) */
    } else if (same(section, "display") && same(key, "gpu_watchdog")) {
        gpu_watchdog(same(v, "off") ? 0 : num(v));
    } else if (same(section, "sound") && same(key, "mixer")) {
        mixer_enable(same(v, "on"));
    } else if (same(section, "sound") && same(key, "rate")) {
        mixer_set_rate(num(v));
    } else if (same(section, "sound") && (same(key, "volume") || same(key, "mute"))) {
        char vol[8], mu[8];                     /* (the two together are the master: API 2.0's AUDIO MIXER) */
        if (kcfg_get("sound", "volume", vol, sizeof vol) < 0)
            ksnprintf(vol, sizeof vol, "100");
        if (kcfg_get("sound", "mute", mu, sizeof mu) < 0)
            mu[0] = 0;
        mixer_master_set(mix_from_percent(same(key, "volume") ? num(v) : num(vol)), same(key, "mute") ? same(v, "on") : same(mu, "on"));
    } else if (same(section, "net")) {
        net_setting_changed(key);               /* (C3a: the address, the gateway, the name servers, the name) */
    } else if (same(section, "input") && (same(key, "repeat_delay") || same(key, "repeat_rate"))) {
        char d[16], r[16];
        kcfg_get("input", "repeat_delay", d, sizeof d);
        kcfg_get("input", "repeat_rate", r, sizeof r);
        vkbc_typematic(num(d), num(r));
    } else if (same(section, "input") && same(key, "pointer_speed")) {
        deskin_pointer_speed((int)num(v));
    } else if (same(section, "input") && same(key, "double_click")) {
        deskin_double_click(num(v));
    } else if (same(section, "time") && same(key, "zone")) {
        clock_zone(v);
    } else if (same(section, "time")) {         /* (sntp, server, interval: asked again, now) */
        net_sntp_restart();
    } else if (same(section, "cache")) {        /* enabled, size: the disk cache (kernel/drv/cache.c) */
        cache_apply(key, v);
    } else if (same(section, "joystick")) {     /* port, range: the virtual game port (kernel/vm/vjoy.c) */
        joy_config();
    } else if (same(section, "desktop") && same(key, "snap")) {
        deskin_snap(same(v, "on"));
    } else if (same(section, "desktop") && (same(key, "bar") || same(key, "bar_hide"))) {
        char b[16], hd[8];
        kcfg_get("desktop", "bar", b, sizeof b);
        kcfg_get("desktop", "bar_hide", hd, sizeof hd);
        desk_bar_place(same(b, "top"), same(hd, "on"));
    } else if (same(section, "desktop") && same(key, "quiet")) {
        desk_quiet(same(v, "on"));
    } else if (same(section, "desktop") && same(key, "group")) {
        desk_bar_group(same(v, "always") ? WG_ALWAYS : same(v, "never") ? WG_NEVER : WG_AUTO);
    } else if (same(section, "desktop") && same(key, "theme")) {
        desk_theme_set(v);
    } else if (same(section, "desktop") && same(key, "effects")) {
        desk_effects_set(same(v, "on") ? 1 : same(v, "off") ? 2 : 0);
    } else if (same(section, "desktop") && same(key, "colour")) {
        unsigned rgb;
        desk_colour_set(cfg_colour(v, &rgb) == 0 ? rgb : THEME_DESK_THEME);
    } else if (same(section, "region")) {       /* (the task bar's clock is written again) */
        u32 f = irq_save();
        region_set(&region, key, v);
        irq_restore(f);
        desk_kick();
    } else if (same(section, "saver")) {        /* wait, saver, power (kernel/wm/idle.c) */
        idle_config();
    } else if (same(section, "services")) {     /* run: the background apps (kernel/core/services.c) */
        services_changed();
    }
}

/* Once the file has been read: what it says that the loader didn't apply (the M9 settings). */
static void apply_read(void)
{
    char v[32];
    char z[48];
    kcfg_get("input", "pointer_speed", v, sizeof v);
    kcfg_apply("input", "pointer_speed", v);
    kcfg_get("input", "double_click", v, sizeof v);
    kcfg_apply("input", "double_click", v);
    kcfg_apply("input", "repeat_rate", "");
    kcfg_get("time", "zone", z, sizeof z);      /* (M10: SNTP starts by itself once the file is read) */
    clock_zone(z);
    {                                           /* (API 2.0 step 5's: the desktop's, the region's, the saver's) */
        static const char *const keys[] = { "date", "clock", "decimal", "thousands", "first_day", "codepage", "layout",
                                            "language" };
        u32 i;
        kcfg_get("desktop", "snap", v, sizeof v);
        kcfg_apply("desktop", "snap", v);
        kcfg_get("desktop", "group", v, sizeof v);
        kcfg_apply("desktop", "group", v);
        kcfg_get("desktop", "quiet", v, sizeof v);
        kcfg_apply("desktop", "quiet", v);
        kcfg_apply("desktop", "bar", "");
        kcfg_get("desktop", "theme", v, sizeof v);
        kcfg_apply("desktop", "theme", v);
        kcfg_get("desktop", "colour", v, sizeof v);
        kcfg_apply("desktop", "colour", v);
        for (i = 0; i < ARRAY_SIZE(keys); i++) {
            kcfg_get("region", keys[i], v, sizeof v);
            kcfg_apply("region", keys[i], v);
        }
        idle_config();
    }
    /* [cache] driver: GLOS's IDE driver (N1c), from the next INT 13h. The loader gives it in bootinfo too; this
       is for a GLOS.CFG the kernel reads later (agent and desktop modes). */
    v[0] = 0;
    if (kcfg_get("cache", "driver", v, sizeof v) < 0)
        v[0] = 0;
    kcfg_apply("cache", "driver", v);
    mixer_late();                               /* a Crystal chip, with no SB16 ([sound] crystal) */
    joy_config();                               /* [joystick] port and range */
    usb_late();                                 /* [usb] enabled: GLOS's USB controllers */
    power_config();                             /* [power] idle: C2 or the halt (power.c) */
    wc_config();                                /* [display] write_combining */
    mga_clocks_config();                        /* [display] clocks: a G400 on Matrox's own (gfx/mga.c) */
    refresh_config();                           /* [display] refresh */
    quarter_config();                           /* [display] quarter */
}

/* The desktop has come on (display.c, the VM thread): [desktop] start's programs, in GLOS's folder when they have
   no folder of their own, each a job of nobody's; the desktop told of each (FILES.EXE, its shell, is watched:
   kernel/wm/desknoshell.c). */
/* (2027-01-01, the dashboard's D1, docs/v1/apps/dashboard-plan.md §9 item 2) This start's shell: the loader's
   flags (F8's "Dashboard this time" or "Desktop this time", BOOTNEXT's words, [boot] shell = console's text start),
   else GLOS.CFG's [boot] shell. */
int kcfg_shell_mode(void)
{
    char v[16];
    u32 fl = vm.bi ? vm.bi->flags : 0;
    if (fl & BI_F_SHELL_DASH)
        return 1;
    if (fl & BI_F_SHELL_DESK)
        return 0;
    if (fl & BI_F_SHELL_CON)
        return 2;
    v[0] = 0;
    if (kcfg_get("boot", "shell", v, sizeof v) == 1)
        return same(v, "dashboard") ? 1 : same(v, "console") ? 2 : 0;     /* (any case, as the schema and the loader) */
    return 0;
}

/* (D1) DASH.EXE, GLOS's folder's, started as the shell: the desktop's no-shell notice watches it as FILES.EXE's */
static void dash_start(const char *dir)
{
    char cmd[120];
    u32 seq;
    ksnprintf(cmd, sizeof cmd, "%s\\DASH.EXE", dir);
    desk_shell_posted(cmd, dir, agent_post_detached(cmd, dir, &seq) == 0 ? seq : 0);
    kprintf("GLOS-CFG desktop-start cmd=%s (the dashboard: [boot] shell)\n", cmd);
}

void kcfg_desktop_started(void)
{
    char list[128], cmd[200], dir[80], v[8];
    u32 i, n, seq;
    const char *p, *slash = 0;
    int dash, dashed = 0;
    desk_shell_posted(0, 0, 0);                 /* (a new start: no shell until one is posted) */
    for (p = c.path; *p; p++)
        if (*p == '\\')
            slash = p;
    n = slash ? (u32)(slash - c.path) : 0;
    memcpy(dir, c.path, n);
    dir[n] = 0;
    dash = kcfg_shell_mode() == 1;
    /* Help's tour of the desktop, once ([desktop] tour: the installer's, for the first start), or else the tip of
       the day ([desktop] tips). HELP.EXE is in GLOS's folder. Neither over the dashboard (D1): its own. */
    v[0] = 0;
    if (dash) {
        ;
    } else if (kcfg_get("desktop", "tour", v, sizeof v) == 1 && !strcmp(v, "on")) {
        char why[64];
        ksnprintf(cmd, sizeof cmd, "%s\\HELP.EXE /TOUR", dir);
        agent_post_detached(cmd, dir, 0);
        kcfg_set("desktop", "tour", "off", why, sizeof why);
        kprintf("GLOS-CFG desktop-tour cmd=%s\n", cmd);
    } else if (v[0] = 0, kcfg_get("desktop", "tips", v, sizeof v) == 1 && !strcmp(v, "on")) {
        ksnprintf(cmd, sizeof cmd, "%s\\HELP.EXE /TIP", dir);
        agent_post_detached(cmd, dir, 0);
        kprintf("GLOS-CFG desktop-tip cmd=%s\n", cmd);
    }
    if (kcfg_get("desktop", "start", list, sizeof list) < 0 || !list[0]) {
        if (dash)                               /* (D1: the dashboard the shell, [desktop] start or none) */
            dash_start(dir);
        return;
    }
    for (p = list; *p; ) {
        u32 k = 0;
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        for (i = 0; p[i] && p[i] != ' ' && i < 60; i++)
            ;
        if (chr(p, ':') && chr(p, ':') < p + i)
            k = (u32)ksnprintf(cmd, sizeof cmd, "%s", "");
        else
            k = (u32)ksnprintf(cmd, sizeof cmd, "%s\\", dir);
        memcpy(cmd + k, p, i);
        cmd[k + i] = 0;
        p += i;
        if (dash && shellw_is_shell(cmd)) {     /* (D1: the dashboard in the desktop's shell's place) */
            dash_start(dir);
            dashed = 1;
            continue;
        }
        desk_shell_posted(cmd, dir, agent_post_detached(cmd, dir, &seq) == 0 ? seq : 0);
        kprintf("GLOS-CFG desktop-start cmd=%s\n", cmd);
    }
    if (dash && !dashed)
        dash_start(dir);
}

/* ---- listing */

/* Every setting of the schema that applies, with its value, then the file's own sections' (programs, [open]):
   "[section] key = value" lines; "(default)" after one the file doesn't set. */
u32 kcfg_list(char *buf, u32 max)
{
    u32 n = 0, i;
    int s;
    char v[200], sec[48];
    for (s = 0; s < cfg_schema_n && n < max; s++) {
        const struct cfg_key *k = &cfg_schema[s];
        int set;
        if (!strcmp(k->section, "program") || !strcmp(k->section, "open"))
            continue;
        set = kcfg_get(k->section, k->key, v, sizeof v);
        n += (u32)ksnprintf(buf + n, max - n, "[%s] %s = %s%s\n", k->section, k->key, v, set > 0 ? "" : " (default)");
    }
    lock();
    for (i = 0; i < c.n && n < max; i++) {      /* programs' and [open]'s keys as the file has them */
        const char *kk, *vv;
        u32 kn, vn;
        if (!pair(c.line[i], &kk, &kn, &vv, &vn))
            continue;
        section_of(i, sec, sizeof sec);
        if (strncmp(sec, "program ", 8) && !same(sec, "open"))
            continue;
        {
            char kb[32], vb[200];               /* (no %.*s in ksnprintf) */
            if (kn > sizeof kb - 1)
                kn = sizeof kb - 1;
            if (vn > sizeof vb - 1)
                vn = sizeof vb - 1;
            memcpy(kb, kk, kn);
            kb[kn] = 0;
            memcpy(vb, vv, vn);
            vb[vn] = 0;
            n += (u32)ksnprintf(buf + n, max - n, "[%s] %s = %s\n", sec, kb, vb);
        }
    }
    unlock();
    return n < max ? n : max;
}

/* The sections the file has: one a line. */
u32 kcfg_sections(char *buf, u32 max)
{
    u32 n = 0, i;
    char sec[48];
    lock();
    for (i = 0; i < c.n && n < max; i++)
        if (header(c.line[i], sec, sizeof sec))
            n += (u32)ksnprintf(buf + n, max - n, "%s\n", sec);
    unlock();
    return n < max ? n : max;
}

/* One section's KEY = VALUE lines as the file has them ([open]'s kinds of file): "key = value" a line. */
u32 kcfg_keys(const char *section, char *buf, u32 max)
{
    u32 n = 0, i, end;
    int at;
    lock();
    at = find_section(section, &end);
    for (i = at < 0 ? end : (u32)at + 1; at >= 0 && i < end && n < max; i++) {
        const char *kk, *vv;
        u32 kn, vn;
        char kb[32], vb[200];                   /* (no %.*s in ksnprintf) */
        if (!pair(c.line[i], &kk, &kn, &vv, &vn))
            continue;
        if (kn > sizeof kb - 1)
            kn = sizeof kb - 1;
        if (vn > sizeof vb - 1)
            vn = sizeof vb - 1;
        memcpy(kb, kk, kn);
        kb[kn] = 0;
        memcpy(vb, vv, vn);
        vb[vn] = 0;
        n += (u32)ksnprintf(buf + n, max - n, "%s = %s\n", kb, vb);
    }
    unlock();
    return n < max ? n : max;
}

u32 kcfg_stat(char *buf, u32 max)
{
    return (u32)ksnprintf(buf, max, "config %s path=%s lines=%u changes=%u writes=%u errors=%u%s\n",
                          c.loaded ? "loaded" : c.failed ? "unread" : "loading", c.path, c.n, c.changes, c.writes,
                          c.write_errors, c.dirty || c.writing ? " pending" : "");
}

void kcfg_on_change(void (*apply)(const char *section, const char *key, const char *value)) { c.apply = apply; }

u32 kcfg_dir(char *out, u32 room)
{
    const char *p, *slash = 0;
    u32 n;
    for (p = c.path; *p; p++)
        if (*p == '\\')
            slash = p;
    n = slash ? (u32)(slash - c.path) : 0;
    if (n >= room)
        n = room ? room - 1 : 0;
    memcpy(out, c.path, n);
    if (room)
        out[n] = 0;
    return n;
}

/* ---- the file, on the writer's own thread (kfile.c: natively the volume's file system, else the DOS server) */

static void defaults_late(void)
{
    mixer_late();                               /* (the defaults: [sound] crystal = auto) */
    joy_config();
    usb_late();
    wc_config();
    mga_clocks_config();
}

static void load(void)
{
    u32 got, i, start;
    char *buf = kmalloc(MAX_TEXT + 1);
    int n;
    if (!buf)
        return;
    n = kfile_read(c.path, buf, MAX_TEXT);
    if (n < 0) {
        if (n == KFILE_NONE) {                  /* no file: an empty one, written when something is set */
            c.loaded = 1;
            kprintf("GLOS-CFG none path=%s\n", c.path);
        } else {
            c.failed = 1;
            kprintf("GLOS-CFG error=read code=%d path=%s\n", kfile_error(), c.path);
        }
        kfree(buf);
        defaults_late();
        return;
    }
    got = (u32)n;
    lock();
    for (i = start = 0; i <= got; i++)
        if (i == got || buf[i] == '\n' || buf[i] == 0x1A) {
            u32 e = i;
            if (e > start && buf[e - 1] == '\r')
                e--;
            if (i < got || e > start)
                insert(c.n, dup(buf + start, e - start));
            if (i < got && buf[i] == 0x1A)
                break;
            start = i + 1;
        }
    c.loaded = 1;
    unlock();
    kprintf("GLOS-CFG loaded lines=%u bytes=%u\n", c.n, got);
    kfree(buf);
    apply_read();
}

static int save(void)
{
    u32 i, n = 0;
    char *buf = kmalloc(MAX_TEXT + 2);
    int r;
    if (!buf)
        return -1;
    lock();
    for (i = 0; i < c.n; i++) {
        u32 l = strlen(c.line[i]);
        if (n + l + 2 > MAX_TEXT)
            break;
        memcpy(buf + n, c.line[i], l);
        n += l;
        buf[n++] = '\r', buf[n++] = '\n';
    }
    c.dirty = 0;
    unlock();
    r = kfile_write(c.path, buf, n);
    kfree(buf);
    return r;
}

static void writer(void *arg)
{
    int r;
    (void)arg;
    dos_hold();                                 /* the DOS server's 32 KB transfer buffer only while the file is */
    load();                                     /* read or written: kept for good, it cost programs 32 KB of */
    kdata_load();
    secrets_load();                             /* (SECRETS.DAT beside them: kernel/core/secrets.c) */
    sshauth_load();                             /* (KEYS\PASSWD: password logins, kernel/ssh/sshauth.c) */
    update_install();                           /* (a staged release in before anything starts: update.c, UP2) */
    c.settled = 1;                              /* conventional memory in agent mode (P7) */
    dos_release();                              /* (and the agent's first job waits for this: kcfg_settled) */
    display_cfg_settled();                      /* (display modes M7: the modes listed with no desktop) */
    for (;;) {
        u32 f = irq_save();
        int cfg;
        while (!c.dirty && !kdata_dirty() && !secrets_dirty() && !sshauth_due())
            thread_block(waitq_named(&c.q, "settings"));
        if (sshauth_due()) {                    /* (no KEYS\HOSTKEY, and a network now: one made, kernel/ssh/sshauth.c) */
            irq_restore(f);
            sshauth_hostkey_first();
            continue;
        }
        cfg = c.dirty;
        c.writing = 1;
        irq_restore(f);
        dos_hold();
        if (cfg) {
            r = save();
            if (r == 0) {
                c.writes++;
                kprintf("GLOS-CFG written lines=%u\n", c.n);
            } else {
                c.write_errors++;
                kprintf("GLOS-CFG error=write\n");
            }
        }
        if (kdata_dirty())                      /* GLOS.DAT beside it (kernel/core/kdata.c) */
            kdata_save();
        if (secrets_dirty())                    /* ... and SECRETS.DAT (kernel/core/secrets.c) */
            secrets_save();
        dos_release();
        f = irq_save();
        c.writing = 0;
        vm_kick();                              /* (glos exit waits for what was to be written: agent.c) */
        irq_restore(f);
    }
}

void kcfg_writer_kick(void)
{
    u32 f = irq_save();
    thread_wake(&c.q);
    irq_restore(f);
}

int kcfg_pending(void) { return c.dirty || c.writing || kdata_dirty() || secrets_dirty(); }

void kcfg_init(const struct bootinfo *bi)
{
    if (bi->version >= 18 && bi->cfg_aside[0]) {
        const char *p;

        memcpy(aside, bi->cfg_aside, sizeof bi->cfg_aside);
        aside[sizeof aside - 1] = 0;
        for (p = aside; *p;) {                  /* (each said: what this start has in place of GLOS.CFG's) */
            char one[sizeof aside];
            u32 n = 0;

            while (*p && *p != '\n')
                one[n++] = *p++;
            one[n] = 0;
            kprintf("GLOS-CFG aside %s\n", one);
            if (*p)
                p++;
        }
    }
    memcpy(c.path, bi->cfg_path, sizeof c.path);
    c.path[sizeof c.path - 1] = 0;
    if (!c.path[0]) {
        c.failed = 1;
        return;
    }
    kdata_init(c.path);
    secrets_init(c.path);
    thread_create("config", PRIO_BULK, writer, 0);
}
