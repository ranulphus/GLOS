/* GLOS's own DOS, its INT 21h (dos21.h). What isn't answered yet is said (DOS21_UNANSWERED: the caller logs it)
 * and refused as MS-DOS 7.1 refuses a function it hasn't got. Marked "to check": answers made from RBIL that
 * MS-DOS 7.1 itself is to be compared with (docs/v1/native-dos.md, N7). */
#include <string.h>

#include "dos21.h"
#include "dtime.h"
#include "exe.h"
#include "find.h"
#include "names.h"
#include "psp.h"
#include "glos/cp.h"
#include "glos/devnames.h"

#define CF      0x0001u
#define ZF      0x0040u
/* A machine's: the List of Lists after the file table (0800h + 6 + 40 entries = 113Eh), at 0113:0026h as MS-DOS's
   is at its data segment's 26h (MS-DOS 7.1's MEM reads its fields from 52h's ES, not ES:BX, and takes that ES for
   DOS's segment, sized up to the first MCB: at 0540h it said IO below nothing and 25 MB conventional, 2026-12-02);
   the root PSP and the chain 50h bytes up for it. */
const struct dos_layout dos_layout_machine = { 0x1156, 0x05A0, 0x05E0, 0x0800, 0x011D, 0x012D, 0xA000, 0 };

/* ---- the machine's memory: nothing outside it is read (0) or written */

static unsigned long lin(unsigned seg, unsigned off) { return ((unsigned long)(seg & 0xFFFF) << 4) + (off & 0xFFFF); }
static unsigned rd8(struct dos_m *m, unsigned long a) { return a < m->size ? m->mem[a] : 0; }
static unsigned rd16(struct dos_m *m, unsigned long a) { return rd8(m, a) | rd8(m, a + 1) << 8; }

static void wr8(struct dos_m *m, unsigned long a, unsigned v)
{
    if (a < m->size)
        m->mem[a] = (unsigned char)v;
}

static void wr16(struct dos_m *m, unsigned long a, unsigned v)
{
    wr8(m, a, v);
    wr8(m, a + 1, v >> 8);
}

/* An ASCIZ string at seg:off into out (room bytes): 0, or -1 if it doesn't end there. */
static int str_in(struct dos_m *m, unsigned seg, unsigned off, char *out, unsigned room)
{
    unsigned i;

    for (i = 0; i < room; i++)
        if (!(out[i] = (char)rd8(m, lin(seg, off + i))))
            return 0;
    out[room - 1] = 0;
    return -1;
}

/* The SDA's current PSP and DTA. */
static unsigned cur_psp(struct dos_m *m) { return rd16(m, m->lay.sda + 0x10); }
static void set_psp(struct dos_m *m, unsigned seg) { wr16(m, m->lay.sda + 0x10, seg); }
static unsigned dta_seg(struct dos_m *m) { return rd16(m, m->lay.sda + 0x0E); }
static unsigned dta_off(struct dos_m *m) { return rd16(m, m->lay.sda + 0x0C); }

static void set_dta(struct dos_m *m, unsigned seg, unsigned off)
{
    wr16(m, m->lay.sda + 0x0C, off);
    wr16(m, m->lay.sda + 0x0E, seg);
}

unsigned dos_cur_psp(struct dos_m *m) { return cur_psp(m); }

static void str_out(struct dos_m *m, unsigned seg, unsigned off, const char *s)
{
    unsigned i;

    for (i = 0; s[i]; i++)
        wr8(m, lin(seg, off + i), (unsigned char)s[i]);
    wr8(m, lin(seg, off + i), 0);
}

/* ---- answers */

static unsigned ah_of(const struct dos_regs86 *r) { return (r->ax >> 8) & 0xFF; }
static unsigned al_of(const struct dos_regs86 *r) { return r->ax & 0xFF; }
static void set_al(struct dos_regs86 *r, unsigned v) { r->ax = (r->ax & 0xFF00) | (v & 0xFF); }

static int ok(struct dos_regs86 *r)
{
    r->flags &= ~CF;
    return DOS21_DONE;
}

static int err(struct dos_m *m, struct dos_regs86 *r, unsigned code)
{
    m->last_error = code;
    r->ax = code;
    r->flags |= CF;
    return DOS21_DONE;
}

static int done(struct dos_m *m, struct dos_regs86 *r, int e) { return e ? err(m, r, (unsigned)e) : ok(r); }

/* (2026-12-11) Bytes to a printer (PRN, LPT1-3: kernel/drv/lpt.c), in this call's thread (a DOS call's: interrupts
   on). 0 and *did all of them; else the call's error. GLOS's DOS makes no INT 24h, so a printer that can't take them
   is as a critical error failed (its handler's Fail): the call says 1Fh, general failure, and 59h the reason, as the
   critical error's code plus 13h: 15h not ready (offline, busy past the wait, no such port), 1Ch out of paper, 1Dh
   write fault; 20h when GLOS's cable link has the port (a sharing violation's). */
static int lpt_out(struct dos_m *m, int dev, const unsigned char *b, unsigned long n, unsigned long *did)
{
    int r;
    *did = n;
    if (!m->print || !n || (r = m->print(m->ctx, DOS_DEV_LPT_N(dev), cur_psp(m), b, n, did)) == 0)
        return 0;                               /* (no printer hook: nowhere, as before) */
    m->last_error = r == 0x09 ? 0x1C : r == 0x0A ? 0x1D : r == 0x20 ? 0x20 : 0x15;
    return 0x1F;
}

/* A volume's error as DOS gives it; nf: what "no such name" is for the call (02h a file, 03h a folder). */
static int fs_err(int r, int nf)
{
    switch (r) {
    case 0: return 0;
    case FAT_ENOENT: return nf;
    case FAT_ENOTDIR: return 0x03;
    case FAT_EINVAL: return nf == 0x02 ? 0x02 : 0x03;
    case FSV_ESHARE: return 0x20;
    case FSV_ENFILE: return 0x04;
    case FAT_EIO: case FAT_ECORRUPT: return 0x1F;  /* (general failure) */
    default: return 0x05;               /* (exists, full, not empty, read-only: access denied, as DOS says) */
    }
}

/* ---- names and paths */

/* A device's name as the last part of a path, in any folder, with or without an extension: DOS_DEV_*, or 0. */

static int dev_name(const struct dos_m *m, const char *path)
{
#define DEV_ONE(name, kind) { name, DOS_DEV_##kind },
    static const struct { const char *n; int dev; } devs[] = {
        GLOS_DOS_DEVICES(DEV_ONE)       /* (include/glos/devnames.h: fetched files' names are kept off them too) */
    };
#undef DEV_ONE
    const char *b = path, *p;
    char base[9];
    unsigned i, k;

    for (p = path; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            b = p + 1;
    for (k = 0; b[k] && b[k] != '.' && k < 8; k++)
        base[k] = (char)(b[k] >= 'a' && b[k] <= 'z' ? b[k] - 32 : b[k]);
    if (b[k] && b[k] != '.')
        return 0;
    base[k] = 0;
    for (i = 0; i < sizeof devs / sizeof devs[0]; i++)
        if (!strcmp(base, devs[i].n) && (devs[i].n[0] != 'E' || m->emm_dev))
            return devs[i].dev;
    return 0;
}

/* 02h made 03h when it's a folder on the way that isn't there (as DOS says it), for path on v. */
static int no_file(struct fsv_vol *v, const char *path, int e)
{
    char dir[128];
    struct fat_ent fe;
    unsigned k, cut = 0;

    if (e != 0x02)
        return e;
    for (k = 0; path[k] && k < sizeof dir - 1; k++)
        if ((dir[k] = path[k]) == '\\')
            cut = k;
    if (cut == 0)
        return e;                               /* (in the root) */
    dir[cut] = 0;
    return fsv_lookup(v, dir, &fe) == 0 && (fe.attr & FAT_A_DIR) ? e : 0x03;
}

/* Drive d's volume now (a removable drive's disk asked about first: m->media), or 0 with *err (0Fh: no such
   drive; 15h: not ready). */
static struct fsv_vol *vol_err(struct dos_m *m, int d, unsigned *err)
{
    *err = 0x0F;
    if (d < 0 || d >= DOS_DRIVES)
        return 0;
    if (m->cdrives >> d & 1) {
        *err = 0x05;                            /* (a CD's drive: nothing of FAT's, so no write either) */
        return 0;
    }
    if ((m->removable >> d & 1) && m->media)
        m->vol[d] = m->media(m->ctx, d, err);
    return m->vol[d];
}

static struct fsv_vol *vol_of(struct dos_m *m, int d)
{
    unsigned e;

    return vol_err(m, d, &e);
}

/* A CD drive's disc now (N4): its volume, or 0 with *err (0Fh: no such drive, 15h: not ready). */
static struct iso_vol *cd_of(struct dos_m *m, int d, unsigned *err)
{
    *err = 0x0F;
    if (d < 0 || d >= DOS_DRIVES || !(m->cdrives >> d & 1) || !m->cdmedia)
        return 0;
    *err = 0x15;
    return m->cdmedia(m->ctx, d, err);
}

/* A path's drive and whole path, and its volume: a FAT one in *v, or a CD's in *cv (one of the two set): 0, or a
   DOS error. For the calls a CD drive answers (read only); the rest take resolve_str, which refuses it. */
static int resolve_any(struct dos_m *m, const char *p, struct fsv_vol **v, struct iso_vol **cv, int *drive, char *out)
{
    unsigned e;
    int r = dos_resolve(&m->cds, m->cp, p, drive, out, 128);

    *v = 0, *cv = 0;
    if (r)
        return r;
    if (m->cdrives >> *drive & 1)
        return (*cv = cd_of(m, *drive, &e)) ? 0 : (int)e;
    if (!(*v = vol_err(m, *drive, &e)))
        return (int)e;
    return 0;
}

/* A path made a drive's volume and its whole path there (out: 128 bytes): 0, or a DOS error. */
static int resolve_str(struct dos_m *m, const char *p, struct fsv_vol **v, int *drive, char *out)
{
    unsigned e;
    int r = dos_resolve(&m->cds, m->cp, p, drive, out, 128);

    if (r)
        return r;
    if (!(*v = vol_err(m, *drive, &e)))
        return (int)e;
    return 0;
}

static int resolve(struct dos_m *m, unsigned seg, unsigned off, struct fsv_vol **v, int *drive, char *out)
{
    char p[128];

    if (str_in(m, seg, off, p, sizeof p) != 0)
        return 0x03;
    return resolve_str(m, p, v, drive, out);
}

/* ---- the console */

static void con_out(struct dos_m *m, const char *s, unsigned n)
{
    if (m->out && n)
        m->out(m->ctx, s, n);
}

/* Standard input or output as the console functions see them: DOS 2+ reads and writes 01h-0Ch through the program's
   handles 0 and 1, which COMMAND.COM's < and > make a file's or another device's (N7's survey, 2026-11-27: GLOS's
   DOS read the keyboard and wrote the screen whatever they were; DOSDIFF's redir lines are MS-DOS 7.1's). The
   entry, or -1 for CON (the keyboard, the screen) and a handle not open. */
static int std_entry(struct dos_m *m, unsigned h)
{
    int i = dos_entry(&m->files, cur_psp(m), h);

    return i < 0 || m->files.k[i].dev == DOS_DEV_CON ? -1 : i;
}

/* What the console functions write, and their echo of what they read: through handle 1 where it isn't CON (AUX,
   PRN and NUL take it nowhere, as 40h has them). */
static void std_out(struct dos_m *m, const char *s, unsigned n)
{
    int i = std_entry(m, 1);

    if (i < 0)
        con_out(m, s, n);
    else if (n && !m->files.k[i].dev && !m->files.k[i].cd)
        dos_write(&m->files, cur_psp(m), 1, s, n);
}

/* A byte of a redirected standard input: 0-255; -1 none left, or a device with nothing to read (MS-DOS 7.1 waits
   there for ever: GLOS's DOS goes on from the keyboard, where Ctrl+C ends it); -2 standard input is CON. */
static int std_in(struct dos_m *m)
{
    int i = std_entry(m, 0);
    unsigned char c;
    long got;

    if (i < 0)
        return -2;
    if (m->files.k[i].dev)
        return -1;
    got = m->files.k[i].cd ? dos_read_cd(&m->files, (unsigned)i, &c, 1) : dos_read(&m->files, cur_psp(m), 0, &c, 1);
    return got == 1 ? c : -1;
}

/* 0Bh for a redirected standard input: FFh while it has more (a device: ready), 00h at its end; -1 for CON. */
static int std_status(struct dos_m *m)
{
    int i = std_entry(m, 0);

    if (i < 0)
        return -1;
    if (m->files.k[i].cd)
        return m->files.k[i].cpos < m->files.k[i].ce.size ? 0xFF : 0;
    return m->files.k[i].dev || m->files.k[i].f.pos < fsv_size(&m->files.k[i].f) ? 0xFF : 0;
}

/* The PC's scan code for a character as a US keyboard types it (0: none). */
static unsigned scan_for(unsigned char c)
{
    static const char *const rows[] = { "1234567890-=", "!@#$%^&*()_+", "qwertyuiop[]", "QWERTYUIOP{}",
                                        "asdfghjkl;'`", "ASDFGHJKL:\"~", "zxcvbnm,./", "ZXCVBNM<>?" };
    static const unsigned char first[] = { 0x02, 0x02, 0x10, 0x10, 0x1E, 0x1E, 0x2C, 0x2C };
    unsigned i;
    const char *p;

    if (c == ' ')
        return 0x39;
    if (c == '\\' || c == '|')
        return 0x2B;
    for (i = 0; i < 8; i++)
        if (c && (p = strchr(rows[i], c)) != 0)
            return first[i] + (unsigned)(p - rows[i]);
    return 0;
}

static int kring_put(struct dos_m *m, unsigned k)
{
    unsigned h = m->khead;

    if (h - m->ktail >= sizeof m->keys / sizeof m->keys[0])
        return 0;
    m->keys[h % (sizeof m->keys / sizeof m->keys[0])] = (unsigned short)k;
    m->khead = h + 1;
    return 1;
}

int dos_key_peek(struct dos_m *m)
{
    return m->khead != m->ktail ? m->keys[m->ktail % (sizeof m->keys / sizeof m->keys[0])] : -1;
}

int dos_key_get(struct dos_m *m)
{
    int k;

    while ((k = dos_key_peek(m)) < 0)
        if (!m->wait || m->wait(m->ctx) < 0)
            return -1;
    m->ktail++;
    return k;
}

int dos_key_push(struct dos_m *m, unsigned key) { return kring_put(m, key) ? 0 : 1; }

/* A VT100 sequence's key: ESC [ n ~ (n), ESC [ X or ESC O X (x: the letter). 0: none. */
static unsigned seq_key(unsigned n, unsigned char x)
{
    static const unsigned short tilde[25] = { 0, 0x4700, 0x5200, 0x5300, 0x4F00, 0x4900, 0x5100, 0x4700, 0x4F00, 0,
                                              0, 0x3B00, 0x3C00, 0x3D00, 0x3E00, 0x3F00, 0, 0x4000, 0x4100, 0x4200,
                                              0x4300, 0x4400, 0, 0x8500, 0x8600 };

    switch (x) {
    case '~': return n < 25 ? tilde[n] : 0;
    case 'A': return 0x4800;
    case 'B': return 0x5000;
    case 'C': return 0x4D00;
    case 'D': return 0x4B00;
    case 'H': return 0x4700;
    case 'F': return 0x4F00;
    case 'P': return 0x3B00;
    case 'Q': return 0x3C00;
    case 'R': return 0x3D00;
    case 'S': return 0x3E00;
    }
    return 0;
}

int dos_type(struct dos_m *m, const unsigned char *b, unsigned n)
{
    unsigned i, k, any = 0;

    for (i = 0; i < n; i++) {
        unsigned char c = b[i];

        if (c == 0x1B && i + 2 < n && (b[i + 1] == '[' || b[i + 1] == 'O')) {
            unsigned j = i + 2, num = 0;

            while (j < n && b[j] >= '0' && b[j] <= '9')
                num = num * 10 + (b[j++] - '0');
            while (j < n && (b[j] == ';' || (b[j] >= '0' && b[j] <= '9')))
                j++;                            /* (a modifier's number: the key as it is unmodified) */
            if (j < n && b[j] >= 0x40 && b[j] <= 0x7E) {
                if ((k = seq_key(num, b[j])) != 0)
                    any |= (unsigned)kring_put(m, k);
                i = j;
                m->after_cr = 0;
                continue;
            }
        }
        if (c == '\n' && m->after_cr) {
            m->after_cr = 0;
            continue;
        }
        m->after_cr = c == '\r';
        if (c == '\r' || c == '\n')
            k = 0x1C0D;
        else if (c == 0x7F || c == 0x08)
            k = 0x0E08;
        else if (c == '\t')
            k = 0x0F09;
        else if (c == 0x1B)
            k = 0x011B;
        else if (c < 0x20)
            k = scan_for((unsigned char)('a' + c - 1)) << 8 | c;
        else if (c < 0x80)
            k = scan_for(c) << 8 | c;
        else
            k = c;
        any |= (unsigned)kring_put(m, k);
    }
    return (int)any;
}

/* Ctrl-C waiting (an output call checks, as every call does with BREAK ON): taken, "^C" said, 1. */
static int break_waiting(struct dos_m *m)
{
    int k = dos_key_peek(m);

    if (k < 0 || (k & 0xFF) != 0x03)
        return 0;
    m->ktail++;
    con_out(m, "^C\r\n", 4);
    return 1;
}

/* A character for 01h, 07h, 08h (an extended key: 00h, then its scan code at the next call): -1 the machine is to
   end, -2 Ctrl-C (check: 01h's and 08h's). */
static int getc_dos(struct dos_m *m, int check, int echo)
{
    int k;
    unsigned c;

    if (m->pend_scan) {
        c = m->pend_scan;
        m->pend_scan = 0;
        return (int)c;
    }
    if ((k = std_in(m)) >= 0) {                 /* (a redirected standard input's byte, as it is: no scan code) */
        c = (unsigned)k;
        if (check && c == 0x03) {
            con_out(m, "^C\r\n", 4);
            return -2;
        }
    } else {
        if ((k = dos_key_get(m)) < 0)
            return -1;
        c = (unsigned)k & 0xFF;
        if (check && c == 0x03) {
            con_out(m, "^C\r\n", 4);
            return -2;
        }
        if (c == 0 || c == 0xE0) {
            m->pend_scan = (unsigned char)(k >> 8);
            return 0;
        }
    }
    if (echo) {
        char e = (char)c;

        std_out(m, &e, 1);
    }
    return (int)c;
}

/* 0Ah's line (buf: max, count, the characters and their CR) from the keys, edited as DOS edits it (Backspace,
   Esc a new start; control characters shown as ^X): 0, -1 the machine is to end, -2 Ctrl-C. */
static int read_line(struct dos_m *m, unsigned char *buf, unsigned max)
{
    unsigned n = m->rl_live && m->rl_n < max ? m->rl_n : 0;   /* (a line whose call went back to wait goes on: its
                                                                   characters are in buf still, echoed) */
    int k;

    m->rl_live = 0;
    if (!max)
        return 0;
    for (;;) {
        unsigned c;
        int file = (k = std_in(m)) >= 0;       /* (a redirected standard input's bytes first, then the keys) */

        if (!file && (k = dos_key_get(m)) < 0) {
            m->rl_n = n, m->rl_live = 1;
            return -1;
        }
        c = (unsigned)k & 0xFF;
        if (file && c == 0x0A)
            continue;                           /* (MS-DOS 7.1 takes a file's LF silently: DOSDIFF) */
        if (c == 0x03) {
            con_out(m, "^C\r\n", 4);
            return -2;
        }
        if (c == 0x0D) {
            buf[n] = 0x0D;
            std_out(m, "\r", 1);
            buf[-1] = (unsigned char)n;
            return 0;
        }
        if (c == 0 || c == 0xE0)
            continue;                           /* (F1-F6, the template's keys: to do) */
        if (c == 0x08) {
            if (n) {
                n--;
                std_out(m, buf[n] < 0x20 && buf[n] != '\t' ? "\b \b\b \b" : "\b \b", buf[n] < 0x20 && buf[n] != '\t' ? 6 : 3);
            }
            continue;
        }
        if (c == 0x1B) {
            std_out(m, "\\\r\n", 3);
            n = 0;
            continue;
        }
        if (n + 1 >= max) {
            std_out(m, "\a", 1);
            continue;
        }
        buf[n++] = (unsigned char)c;
        if (c < 0x20 && c != '\t') {
            char e[2];

            e[0] = '^', e[1] = (char)(c + '@');
            std_out(m, e, 2);
        } else {
            char e = (char)c;

            std_out(m, &e, 1);
        }
    }
}

/* 3Fh from CON: raw (its word's bit 5), what's typed as it comes, at least one key; cooked, a line as 0Ah reads
   it with CR LF after it, given out over as many reads as it takes (Ctrl-Z first: the end, 0). Bytes, -1, -2. */
static long con_read(struct dos_m *m, unsigned char *dst, unsigned long cnt, int raw)
{
    unsigned long i = 0;
    int k;

    if (!cnt)
        return 0;
    if (raw) {
        do {
            if ((k = dos_key_get(m)) < 0)
                return i ? (long)i : -1;
            dst[i++] = (unsigned char)k;
        } while (i < cnt && dos_key_peek(m) >= 0);
        return (long)i;
    }
    if (m->line_at >= m->line_n) {
        unsigned char *tmp = m->cooked;         /* (the machine's: a line that waits for a key keeps it) */

        tmp[0] = 128;
        if ((k = read_line(m, tmp + 2, 128)) < 0)
            return k;
        con_out(m, "\n", 1);
        memcpy(m->line, tmp + 2, tmp[1]);
        m->line[tmp[1]] = '\r', m->line[tmp[1] + 1] = '\n';
        m->line_n = tmp[1] + 2u, m->line_at = 0;
        if (tmp[1] && m->line[0] == 0x1A) {
            m->line_n = 0;
            return 0;
        }
    }
    while (i < cnt && m->line_at < m->line_n)
        dst[i++] = (unsigned char)m->line[m->line_at++];
    return (long)i;
}

/* ---- programs */

static unsigned long vec(struct dos_m *m, unsigned n)
{
    return (unsigned long)rd16(m, n * 4) | (unsigned long)rd16(m, n * 4 + 2) << 16;
}

static void set_vec(struct dos_m *m, unsigned n, unsigned long v)
{
    wr16(m, n * 4, (unsigned)v & 0xFFFF);
    wr16(m, n * 4 + 2, (unsigned)(v >> 16) & 0xFFFF);
}

/* The program's name in its block's MCB (DOS 4+: the name without its extension, 8 bytes, NUL-filled). */
static void name_block(struct dos_m *m, unsigned seg, const char *path)
{
    const char *b = path, *p;
    unsigned long mcb = lin(seg - 1, 0);
    unsigned i;

    for (p = path; *p; p++)
        if (*p == '\\' || *p == ':')
            b = p + 1;
    for (i = 0; i < 8; i++)
        wr8(m, mcb + 8 + i, 0);
    for (i = 0; i < 8 && b[i] && b[i] != '.'; i++)
        wr8(m, mcb + 8 + i, (unsigned char)b[i]);
}

static int drive_ok(struct dos_m *m, const unsigned char *fcb)
{
    return !fcb || !fcb[0] || (fcb[0] <= DOS_DRIVES && (m->cds.valid >> (fcb[0] - 1) & 1));
}

/* A program's image: a file on a drive's volume, or bytes in the kernel (dos_m_start_image's). */
struct src {
    struct fsv_file f;
    const unsigned char *buf;
    unsigned long len;
    int drive;
    char full[128];                     /* its whole path on the drive, "\\DIR\\PROG.EXE" */
};

static long src_read(struct src *s, unsigned long off, void *dst, unsigned long n)
{
    if (s->buf) {
        if (off >= s->len)
            return 0;
        if (n > s->len - off)
            n = s->len - off;
        memcpy(dst, s->buf + off, n);
        return (long)n;
    }
    fsv_seek(&s->f, off);
    return fsv_read(&s->f, dst, n);
}

static void src_close(struct src *s)
{
    if (!s->buf)
        fsv_close(&s->f);
}

static unsigned long src_size(struct src *s) { return s->buf ? s->len : fsv_size(&s->f); }

/* Its header read: 0, or 0Bh (and the source closed). */
static int src_header(struct src *s, struct dos_exe *x)
{
    unsigned char head[32];
    long got;

    memset(head, 0, sizeof head);
    got = src_read(s, 0, head, sizeof head);
    if (got < 0 || dos_exe_header(head, (unsigned long)got, src_size(s), x) != 0) {
        src_close(s);
        return 0x0B;                            /* (not a program's format) */
    }
    return 0;
}

/* A program's file opened and its header read. 0 or a DOS error. */
static int open_image(struct dos_m *m, const char *dospath, struct src *s, struct dos_exe *x)
{
    struct fsv_vol *v;
    int e;

    memset(s, 0, sizeof *s);
    if ((e = resolve_str(m, dospath, &v, &s->drive, s->full)) != 0)
        return e;
    if ((e = fsv_open(v, s->full, FSV_READ, FSV_DENY_WRITE, &s->f)) != 0)
        return no_file(v, s->full, fs_err(e, 0x02));
    return src_header(s, x);
}

/* Its image read to segment at_seg (its block ending at end, linear) and an .EXE's relocations by factor. 0 or a
   DOS error. */
static int load_image(struct dos_m *m, struct src *s, const struct dos_exe *x, unsigned at_seg,
                      unsigned long end, unsigned factor)
{
    unsigned char rel[4 * 64];
    unsigned long at = lin(at_seg, 0), n = x->image_len, i;

    if (end > m->size)
        end = m->size;
    if (at >= end)
        return 0x08;
    if (n > end - at)
        n = end - at;
    if (src_read(s, x->image_off, m->mem + at, n) < 0)
        return 0x1F;
    for (i = 0; x->exe && i < x->nrel; i += 64) {
        unsigned c = (unsigned)(x->nrel - i < 64 ? x->nrel - i : 64);

        if (src_read(s, x->rel_off + i * 4, rel, (unsigned long)c * 4) != (long)c * 4)
            return 0x0B;
        dos_exe_relocate(m->mem + at, end - at, rel, c, factor);
    }
    return 0;
}

/* Load and start a program (its source open, its header x) as parent's child: env (0: a copy of the parent's),
   tail, the two FCBs (16 bytes or 0), ret the parent's return point (INT 22h for the child). The source closed;
   r: the child's first registers. 0 or a DOS error. */
static int exec_src(struct dos_m *m, unsigned parent, struct src *s, const struct dos_exe *xx, unsigned env,
                    const char *tail, const unsigned char *fcb1, const unsigned char *fcb2, unsigned long ret,
                    struct dos_regs86 *r)
{
    char whole[132];
    struct dos_exe x = *xx;
    struct dos_regs0 r0;
    struct dos_psp_init pin;
    unsigned char jft[20];
    unsigned long size = src_size(s), need, want, envlen = 0, room;
    unsigned seg, paras, largest, envseg, src, img;
    const unsigned char *sp;
    const char *full = s->full;
    int drive = s->drive, e;

    /* Its environment: the parent's strings (or those given) and the program's whole name. (The parent's PSP:2Ch is a
       selector while it is a DPMI client: its segment is the machine's to say. Read as a segment, a 16-bit client's
       32-bit child had a few bytes of DOS's tables for an environment and its DJGPP stub couldn't find its own
       name: "Load error: can't open", code 102, dpmi16 natively, 2026-12-06.) */
    src = env ? env : rd16(m, lin(parent, 0x2C));
    if (!env && m->env_seg_of)
        src = m->env_seg_of(m->ctx, parent, src);
    sp = src && lin(src, 0) < m->size ? m->mem + lin(src, 0) : 0;
    while (sp && lin(src, 0) + envlen + 1 < m->size && envlen < 32767
           && !(sp[envlen] == 0 && (envlen == 0 || sp[envlen - 1] == 0)))
        envlen++;
    whole[0] = (char)('A' + drive), whole[1] = ':';
    memcpy(whole + 2, full, strlen(full) + 1);
    room = envlen + 2 + 2 + strlen(whole) + 1;
    if (dos_mem_alloc(&m->mcb, (unsigned)((room + 15) / 16), parent, &envseg, &largest) != 0) {
        src_close(s);
        return 0x08;
    }
    if (!dos_env_make(m->mem + lin(envseg, 0), (room + 15) / 16 * 16, sp, sp ? envlen + 2 : 0, whole)) {
        dos_mem_free(&m->mcb, envseg);
        src_close(s);
        return 0x0A;                            /* (a bad environment) */
    }
    /* Its block: as much as it wants, or the largest there is if no less than it needs. */
    dos_exe_memory(&x, size, &need, &want);
    dos_mem_alloc(&m->mcb, 0xFFFF, parent, &seg, &largest);
    paras = (unsigned)(want < largest ? want : largest);
    if (largest < need || dos_mem_alloc(&m->mcb, paras, parent, &seg, &largest) != 0) {
        dos_mem_free(&m->mcb, envseg);
        src_close(s);
        return 0x08;
    }
    img = dos_exe_image_seg(&x, seg, paras);
    e = load_image(m, s, &x, img, lin(seg, 0) + (unsigned long)paras * 16, img);
    src_close(s);
    if (e) {
        dos_mem_free(&m->mcb, seg);
        dos_mem_free(&m->mcb, envseg);
        return e;
    }
    /* Its PSP: the handles it inherits, the vectors to give back at its end, its tail and FCBs. */
    dos_inherit(&m->files, parent, jft);
    memset(&pin, 0, sizeof pin);
    pin.seg = seg;
    pin.top = seg + paras;
    pin.parent = parent;
    pin.env = envseg;
    pin.jft = jft;
    pin.int22 = ret;
    pin.int23 = vec(m, 0x23);
    pin.int24 = vec(m, 0x24);
    pin.version = 0x0A07;
    pin.fcb1 = fcb1;
    pin.fcb2 = fcb2;
    pin.tail = tail ? tail : "";
    dos_psp_make(m->mem + lin(seg, 0), &pin);
    wr16(m, lin(seg - 1, 0) + 1, seg);          /* (its block and its environment are its own) */
    wr16(m, lin(envseg - 1, 0) + 1, seg);
    name_block(m, seg, full);
    set_vec(m, 0x22, ret);
    dos_exe_regs(&x, seg, paras, drive_ok(m, fcb1), drive_ok(m, fcb2), &r0);
    if (r0.push0)
        wr16(m, lin(r0.ss, r0.sp), 0);
    memset(r, 0, sizeof *r);
    r->ax = r0.ax;
    r->cx = 0xFF;                               /* (what DOS leaves: to check) */
    r->cs = r0.cs, r->ip = r0.ip, r->ss = r0.ss, r->sp = r0.sp, r->ds = r0.ds, r->es = r0.es;
    r->flags = 0x0202;
    set_psp(m, seg);
    set_dta(m, seg, 0x80);
    return 0;
}

static int exec(struct dos_m *m, unsigned parent, const char *dospath, unsigned env, const char *tail,
                const unsigned char *fcb1, const unsigned char *fcb2, unsigned long ret, struct dos_regs86 *r)
{
    struct src s;
    struct dos_exe x;
    int e;

    if ((e = open_image(m, dospath, &s, &x)) != 0)
        return e;
    return exec_src(m, parent, &s, &x, env, tail, fcb1, fcb2, ret, r);
}

/* DOSLFN (DOSLFN.COM, DOSLFN.EXE) by its name: GLOS's own DOS has the long names, and DOSLFN loaded above it took
   them over, making them from sectors it reads by 7305h, which this DOS doesn't do (every long-name call failed:
   N7's apilfn, 2026-11-29). So it isn't run (the owner's choice, 2026-11-29): in its place, from its own file's
   name (not found: not found), a program of four instructions says why by 09h and ends with 0, so the line goes
   where the program's own would (a redirection, an agent's capture) and an AUTOEXEC.BAT or a game's batch file
   goes on. */
static const char doslfn_note[] = "\xB4\x09\xBA\x0C\x01\xCD\x21\xB8\x00\x4C\xCD\x21"   /* mov ah,9; mov dx,10Ch; int 21h; */
                                  "DOSLFN: long names are built into GLOS\r\n$";       /* mov ax,4C00h; int 21h */

/* ... DOSLFN's file found, and doslfn_note run under its name instead (builtin_doslfn, below). */
static int exec_note(struct dos_m *m, unsigned parent, const char *dospath, unsigned env, const char *tail,
                     const unsigned char *fcb1, const unsigned char *fcb2, unsigned long ret, struct dos_regs86 *r)
{
    struct src s;
    struct dos_exe x;
    int e;

    if ((e = open_image(m, dospath, &s, &x)) != 0)
        return e;
    if (s.f.n)
        fsv_close(&s.f);
    s.buf = (const unsigned char *)doslfn_note, s.len = sizeof doslfn_note - 1;
    if ((e = src_header(&s, &x)) != 0)
        return e;
    return exec_src(m, parent, &s, &x, env, tail, fcb1, fcb2, ret, r);
}

/* 4B03h: an overlay's image at the segment given, relocated by the factor given; no PSP, no memory of its own. */
static int overlay(struct dos_m *m, const char *dospath, unsigned at, unsigned factor)
{
    struct src s;
    struct dos_exe x;
    int e;

    if ((e = open_image(m, dospath, &s, &x)) != 0)
        return e;
    e = load_image(m, &s, &x, at, m->size, factor);
    src_close(&s);
    return e;
}

/* The running program ends (code, kind: AH of 4Dh): its handles closed, its memory freed, the vectors it had
   given back; the parent runs on where its EXEC was, or the machine ends with the root's child. */
static int end_program(struct dos_m *m, struct dos_regs86 *r, unsigned code, unsigned kind)
{
    unsigned cur = cur_psp(m), parent = rd16(m, lin(cur, 0x16));
    unsigned long ret = (unsigned long)rd16(m, lin(cur, 0x0A)) | (unsigned long)rd16(m, lin(cur, 0x0C)) << 16;

    m->exit_code = (kind & 0xFF) << 8 | (code & 0xFF);
    set_vec(m, 0x22, ret);
    set_vec(m, 0x23, (unsigned long)rd16(m, lin(cur, 0x0E)) | (unsigned long)rd16(m, lin(cur, 0x10)) << 16);
    set_vec(m, 0x24, (unsigned long)rd16(m, lin(cur, 0x12)) | (unsigned long)rd16(m, lin(cur, 0x14)) << 16);
    if (kind == 3) {                            /* (31h: its memory as it asked, its files open: resident) */
        unsigned largest, paras = r->dx < 6 ? 6 : r->dx;

        dos_mem_resize(&m->mcb, cur, paras, &largest);
    } else {
        unsigned k;

        dos_close_all(&m->files, cur);
        if (m->print_end)                       /* (a port its printing held: another program's at once) */
            m->print_end(m->ctx, cur);
        for (k = 0; k < DOS_LFN_FINDS; k++)     /* (its long-name searches left open) */
            if (m->lfn[k].used && m->lfn[k].psp == cur)
                m->lfn[k].used = 0;
        dos_mem_free_owner(&m->mcb, cur);
        for (k = 0; k < DOS_DRIVES; k++)        /* (what it wrote is on the disk when it has ended, and the
                                                   volumes are marked clean again) */
            if (m->vol[k])
                fsv_flush(m->vol[k]);
    }
    if ((parent == m->lay.root_psp && !m->root_runs) || parent == cur || cur == m->lay.root_psp) {
        set_psp(m, m->lay.root_psp);
        set_dta(m, m->lay.root_psp, 0x80);
        m->ended = 1;
        return DOS21_END;
    }
    set_psp(m, parent);
    set_dta(m, parent, 0x80);
    r->cs = (unsigned)(ret >> 16) & 0xFFFF, r->ip = (unsigned)ret & 0xFFFF;
    r->ss = rd16(m, lin(parent, 0x30)), r->sp = rd16(m, lin(parent, 0x2E));
    r->flags &= ~CF;
    return DOS21_SWITCH;
}

/* ---- the machine */

static void lol_make(struct dos_m *m);
static void nls_make(struct dos_m *m);

void dos_m_init(struct dos_m *m, unsigned char *mem, unsigned long size, const struct dos_layout *lay,
                struct fsv_vol *v, int drive, int cp)
{
    dos_m_init_env(m, mem, size, lay, v, drive, cp, 0);
}

void dos_m_init_env(struct dos_m *m, unsigned char *mem, unsigned long size, const struct dos_layout *lay,
                    struct fsv_vol *v, int drive, int cp, const char *extra)
{
    static const char env0[] = "PATH=C:\\\0COMSPEC=C:\\COMMAND.COM\0";
    char env[sizeof env0 + 1200];               /* (N6g.5: a shell's whole environment, [shell] envsize's 1 KB) */
    unsigned envlen = sizeof env0 - 1;      /* (the strings and their 0s: then the 0 that ends them) */
    struct dos_psp_init pin;
    unsigned envseg, largest, i;

    memset(m, 0, sizeof *m);
    m->mem = mem;
    m->size = size;
    m->lay = *lay;
    m->cp = cp ? cp : 437;
    m->vol[drive] = v;
    m->cds.valid = v ? 1u << drive : 0;
    m->cds.current = drive;
    for (i = 0; i < DOS_DRIVES; i++)
        strcpy(m->cds.cwd[i], "\\");
    memset(mem + lay->sda, 0, DOS_SDA_SIZE);
    memset(mem + lay->misc, 0, 6);
    mem[lay->misc + 2] = 0xCB;                  /* (RETF) */
    dos_mem_init(&m->mcb, mem, size, m->lay.first_mcb, m->lay.low_top, 0, 0);
    lol_make(m);                                /* (after the chain: its upper memory field, 66h, is the chain's) */
    dos_files_init(&m->files, mem, m->lay.sft, DOS_FILES);
    if (!m->lay.tables) {                       /* (DOS's own block, "SD", the chain's first) */
        unsigned tseg;

        if (dos_mem_alloc(&m->mcb, DOS_TABLES / 16, 0x0008, &tseg, &largest) == 0) {
            m->lay.tables = lin(tseg, 0);
            for (i = 0; i < 8; i++)
                mem[lin(tseg - 1, 8) + i] = (unsigned char)"SD\0\0\0\0\0\0"[i];
        }
    }
    if (m->lay.tables)
        memset(mem + m->lay.tables, 0, DOS_TABLES);
    nls_make(m);
    memcpy(env, env0, envlen);
    for (; extra && *extra; extra += strlen(extra) + 1) {  /* (the machine's: N6b's BLASTER, N6c's the shell's) */
        unsigned k = (unsigned)strlen(extra);

        if (k >= sizeof env - envlen - 2)
            break;
        if ((!strncmp(extra, "PATH=", 5) || !strncmp(extra, "COMSPEC=", 8)) && envlen >= sizeof env0 - 1) {
            /* (one given for PATH or COMSPEC takes the place of DOS's: the first strings made again without it) */
            char *q = env;
            unsigned n2 = 0;
            const char *v;

            for (v = env; v < env + envlen; v += strlen(v) + 1)
                if (strncmp(v, extra, (unsigned)(strchr(extra, '=') - extra) + 1)) {
                    unsigned l = (unsigned)strlen(v) + 1;

                    memmove(q + n2, v, l);
                    n2 += l;
                }
            envlen = n2;
        }
        memcpy(env + envlen, extra, k + 1);
        envlen += k + 1;
    }
    env[envlen] = 0;
    dos_mem_alloc(&m->mcb, (envlen + 1 + 1 + 15) / 16, m->lay.root_psp, &envseg, &largest);
    memcpy(mem + lin(envseg, 0), env, envlen + 1);      /* (its strings, then the 0 that ends them) */
    mem[lin(envseg, 0) + envlen + 1] = 0;
    memset(&pin, 0, sizeof pin);
    pin.seg = m->lay.root_psp;
    pin.top = m->lay.low_top;
    pin.parent = m->lay.root_psp;
    pin.env = envseg;
    pin.version = 0x0A07;
    pin.tail = "";
    dos_psp_make(mem + lin(m->lay.root_psp, 0), &pin);
    dos_files_first_jft(&m->files, m->lay.root_psp);
    set_psp(m, m->lay.root_psp);
    set_dta(m, m->lay.root_psp, 0x80);
    wr8(m, m->lay.sda + 0x16, (unsigned)drive);
}

int dos_m_init_vm(struct dos_m *m, unsigned char *mem, unsigned long size, unsigned psp, unsigned top,
                  unsigned low_top, struct fsv_vol *v, int drive, int cp, unsigned extra, unsigned *extra_seg)
{
    unsigned long bytes = 0x26 + 0x70 + DOS_SDA_SIZE + DOS_MISC + DOS_TABLES + 6 + (unsigned long)DOS_FILES * DOS_SFT_SIZE;
    unsigned paras = (unsigned)((bytes + 15) / 16), seg, largest, i;
    struct dos_psp_init pin;
    unsigned long base;

    memset(m, 0, sizeof *m);
    m->mem = mem;
    m->size = size;
    m->cp = cp ? cp : 437;
    if (psp < 0x40 || top <= psp || (unsigned long)low_top * 16 > size || top + paras + 2 > low_top)
        return -1;
    /* the chain: the program's block, then everything free, then DOS's tables at the top (last fit) */
    dos_mem_init(&m->mcb, mem, size, psp - 1, low_top, 0, 0);
    if (dos_mem_alloc(&m->mcb, top - psp, psp, &seg, &largest) != 0 || seg != psp)
        return -1;
    dos_mem_strategy(&m->mcb, 0x02);
    if (dos_mem_alloc(&m->mcb, paras, 0x0008, &seg, &largest) != 0)
        return -1;
    if (extra && dos_mem_alloc(&m->mcb, extra, 0x0008, extra_seg, &largest) != 0)
        return -1;
    dos_mem_strategy(&m->mcb, 0x00);
    for (i = 0; i < 8; i++)                     /* (its name, as DOS's own blocks have "SC" or "SD") */
        mem[lin(seg - 1, 8) + i] = (unsigned char)"SD\0\0\0\0\0\0"[i];
    base = lin(seg, 0);
    memset(mem + base, 0, (unsigned long)paras * 16);
    m->lay.lol = base + 0x26;                   /* (52h: ES the block's, BX 26h, as MS-DOS's; below) */
    m->lay.sda = m->lay.lol + 0x70;
    m->lay.misc = m->lay.sda + DOS_SDA_SIZE;
    m->lay.tables = m->lay.misc + DOS_MISC;     /* (misc: 10h on, the system VM's own: vdos.c) */
    m->lay.sft = m->lay.tables + DOS_TABLES;
    /* The List of Lists low, at 0070:0026h, in DOS's own area up to the first MCB, when the start left room there
       (a native start: the prelude's bytes, which never run again, and its command line, read by then; PSP 007Ch,
       the first MCB 007Bh): MS-DOS 7.1's MEM takes 52h's ES for DOS's segment, sizes it up to the first MCB and
       reads the table's fields at fixed offsets from that ES (66h's, the first upper-memory MCB, at ES:008Ch). With
       the table in the block at the top it said "IO" 635K, "MSDOS" below nothing, all 640K used and again as upper
       memory (2026-12-02, the P3). */
    if ((unsigned long)(psp - 1) * 16 >= 0x726 + 0x6E) {
        memset(mem + 0x700, 0, 0x26 + 0x6E);
        m->lay.lol = 0x726;
    }
    m->lay.root_psp = psp;
    m->lay.first_mcb = psp - 1;
    m->lay.low_top = low_top;
    m->vol[drive] = v;
    m->cds.valid = v ? 1u << drive : 0;
    m->cds.current = drive;
    for (i = 0; i < DOS_DRIVES; i++)
        strcpy(m->cds.cwd[i], "\\");
    mem[m->lay.misc + 2] = 0xCB;                /* (RETF) */
    lol_make(m);
    nls_make(m);
    dos_files_init(&m->files, mem, m->lay.sft, DOS_FILES);
    memset(&pin, 0, sizeof pin);
    pin.seg = psp;
    pin.top = low_top;
    pin.parent = psp;
    pin.version = 0x0A07;
    pin.tail = "";
    dos_psp_make(mem + lin(psp, 0), &pin);
    dos_files_first_jft(&m->files, psp);
    set_psp(m, psp);
    set_dta(m, psp, 0x80);
    wr8(m, m->lay.sda + 0x16, (unsigned)drive);
    m->root_runs = 1;
    return 0;
}

int dos_m_start(struct dos_m *m, const char *path, const char *tail, struct dos_regs86 *r)
{
    m->ended = 0;
    return exec(m, m->lay.root_psp, path, 0, tail, 0, 0, 0, r);
}

int dos_m_start_image(struct dos_m *m, const char *name, const unsigned char *image, unsigned long len,
                      const char *tail, struct dos_regs86 *r)
{
    struct src s;
    struct dos_exe x;
    unsigned i;
    int e;

    memset(&s, 0, sizeof s);
    s.buf = image, s.len = len, s.drive = m->cds.current;
    s.full[0] = '\\';
    for (i = 0; name[i] && i < sizeof s.full - 2; i++)
        s.full[i + 1] = name[i];
    if ((e = src_header(&s, &x)) != 0)
        return e;
    m->ended = 0;
    return exec_src(m, m->lay.root_psp, &s, &x, 0, tail, 0, 0, 0, r);
}

void dos_m_close(struct dos_m *m)
{
    unsigned i;
    int d;

    dos_locks_drop(&m->files);                  /* (its 5Ch regions, in every machine's table: N6a) */
    for (i = 0; i < m->files.n && i < DOS_SFT_MAX; i++)
        if (!m->files.k[i].dev && m->files.k[i].f.n)
            fsv_close(&m->files.k[i].f);
    for (d = 0; d < DOS_DRIVES; d++)
        if (m->vol[d])
            fsv_flush(m->vol[d]);
}

int dos20(struct dos_m *m, struct dos_regs86 *r)
{
    return end_program(m, r, 0, 0);
}

/* ---- INT 21h's groups */

static int file_io(struct dos_m *m, struct dos_regs86 *r, unsigned ah)
{
    unsigned long a = lin(r->ds, r->dx), cnt = r->cx;
    int i = dos_entry(&m->files, cur_psp(m), r->bx);
    long got;

    if (i < 0)
        return err(m, r, 0x06);
    if (a >= m->size)
        cnt = 0;
    else if (cnt > m->size - a)
        cnt = m->size - a;
    switch (m->files.k[i].dev) {
    case DOS_DEV_CON: {
        int raw = (rd16(m, m->files.table + 6 + (unsigned long)i * DOS_SFT_SIZE + 5) & 0x20) != 0;

        if (ah == 0x40) {
            if (!raw && break_waiting(m))
                return DOS21_CTRLC;
            m->out_handle = r->bx;              /* (stderr's kept apart where nobody's terminal shows it: N6g.1) */
            con_out(m, (const char *)m->mem + a, (unsigned)cnt);
            m->out_handle = 0;
            r->ax = (unsigned)cnt;
            return ok(r);
        }
        got = con_read(m, m->mem + a, cnt, raw);
        if (got == -1)
            return DOS21_GONE;
        if (got == -2)
            return DOS21_CTRLC;
        r->ax = (unsigned)got;
        return ok(r);
    }
    case DOS_DEV_AUX:
        r->ax = ah == 0x40 ? (unsigned)cnt : 0; /* (no port: what's written goes nowhere) */
        return ok(r);
    case DOS_DEV_PRN:
    case DOS_DEV_LPT2:
    case DOS_DEV_LPT3: {                        /* (2026-12-11) a printer: written to it; read, nothing */
        unsigned long did = 0;
        int e;

        if (ah != 0x40) {
            r->ax = 0;
            return ok(r);
        }
        if ((e = lpt_out(m, m->files.k[i].dev, m->mem + a, (unsigned long)cnt, &did)) != 0) {
            unsigned keep = m->last_error;

            err(m, r, (unsigned)e);
            m->last_error = keep;               /* (59h: the reason, not the 1Fh) */
            return DOS21_DONE;
        }
        r->ax = (unsigned)did;
        return ok(r);
    }
    }
    if (m->files.k[i].cd) {                     /* (a CD's file: read alone) */
        if (ah == 0x40)
            return err(m, r, 0x05);
        if ((got = dos_read_cd(&m->files, (unsigned)i, m->mem + a, cnt)) < 0)
            return err(m, r, 0x1E);             /* (read fault) */
        r->ax = (unsigned)got;
        return ok(r);
    }
    got = ah == 0x3F ? dos_read(&m->files, cur_psp(m), r->bx, m->mem + a, cnt)
                     : dos_write(&m->files, cur_psp(m), r->bx, m->mem + a, cnt);
    if (got < 0)
        return err(m, r, (unsigned)-got);
    r->ax = (unsigned)got;
    return ok(r);
}

static int serial(struct dos_m *m, struct dos_regs86 *r);
static int set_serial(struct dos_m *m, struct dos_regs86 *r);

static int ioctl(struct dos_m *m, struct dos_regs86 *r, unsigned al)
{
    unsigned long en;
    int i, d;

    switch (al) {
    case 0x00:
    case 0x01:
    case 0x06:
    case 0x07:
        if ((i = dos_entry(&m->files, cur_psp(m), r->bx)) < 0)
            return err(m, r, 0x06);
        en = m->files.table + 6 + (unsigned long)i * DOS_SFT_SIZE;
        if (al == 0x00) {
            r->dx = rd16(m, en + 5);
        } else if (al == 0x01) {
            if (!(rd16(m, en + 5) & 0x80))
                return err(m, r, 0x01);         /* (a file's word isn't set) */
            wr8(m, en + 5, (rd16(m, en + 5) & 0xDF) | (r->dx & 0x20));     /* (raw or cooked) */
        } else if (al == 0x06) {
            if (m->files.k[i].dev == DOS_DEV_CON) {
                if (m->fill)
                    m->fill(m->ctx, 1);
                set_al(r, dos_key_peek(m) >= 0 || m->line_at < m->line_n ? 0xFF : 0);
                if (!(r->ax & 0xFF) && m->idle)
                    m->idle(m->ctx);
            } else if (m->files.k[i].cd)
                set_al(r, m->files.k[i].cpos < m->files.k[i].ce.size ? 0xFF : 0);
            else
                set_al(r, m->files.k[i].dev || m->files.k[i].f.pos < fsv_size(&m->files.k[i].f) ? 0xFF : 0);
        } else {
            set_al(r, 0xFF);
        }
        return ok(r);
    case 0x10:
    case 0x11:                                  /* (generic requests: none supported) */
        return err(m, r, 0x01);
    case 0x0D:                                  /* a drive's generic requests: 66h, the volume's serial number,
                                                   label and file system at DS:DX (BL the drive), which is 6900h's
                                                   answer, and 46h setting them (6901h's); category 08h, or
                                                   FAT32's 48h */
        if ((r->cx & 0xFF) == 0x66 && ((r->cx >> 8) == 0x08 || (r->cx >> 8) == 0x48))
            return serial(m, r);
        if ((r->cx & 0xFF) == 0x46 && ((r->cx >> 8) == 0x08 || (r->cx >> 8) == 0x48))
            return set_serial(m, r);            /* (set media ID) */
        return err(m, r, 0x01);
    case 0x08:
    case 0x09:
    case 0x0E:
        d = (r->bx & 0xFF) ? (int)(r->bx & 0xFF) - 1 : m->cds.current;
        if (d >= 0 && d < DOS_DRIVES && (m->cdrives >> d & 1)) {
            if (al == 0x09) {                   /* (a CD's drive: remote, as MSCDEX's; 4408h and 440Eh are the
                                                   redirector's to refuse) */
                r->dx = 0x1000;
                return ok(r);
            }
            return err(m, r, 0x01);
        }
        if (d < 0 || d >= DOS_DRIVES || !(m->vol[d] || (m->removable >> d & 1)))
            return err(m, r, 0x0F);
        if (al == 0x08)
            r->ax = (m->removable >> d & 1) ? 0 : 1;    /* (removable 0, fixed 1) */
        else if (al == 0x09)
            r->dx = 0;                          /* (local) */
        else
            set_al(r, 0);                       /* (one letter for the drive) */
        return ok(r);
    }
    return DOS21_UNANSWERED;
}

/* A device's name with a folder before it (C:\TEST\NUL: COMMAND.COM's IF EXIST DIR\NUL): the device only where
   the folder is, 03h where it isn't, as MS-DOS 7.1 answers (DOSDIFF's dev lines; N7's survey, 2026-11-27: FreeDOS's
   COMMAND.COM on GLOS's DOS found no C:\TEST\NUL). The folder's there if a search of it finds anything or nothing
   (12h): only 03h says it isn't. 0, or the error. */
static int dev_folder(struct dos_m *m, const char *p)
{
    char dir[128], path[128];
    unsigned char t[DOS_DTA_FIND];
    struct fsv_vol *v;
    struct iso_vol *cv;
    const char *last = p;
    int drive, k, e;

    for (k = 0; p[k]; k++)
        if (p[k] == '\\' || p[k] == '/' || (p[k] == ':' && k == 1))
            last = p + k + 1;
    if (last == p || (last == p + 2 && p[1] == ':') || (unsigned long)(last - p) >= sizeof dir)
        return 0;                               /* (no folder: the current one's) */
    memcpy(dir, p, (unsigned long)(last - p));
    dir[last - p] = 0;
    if ((e = resolve_any(m, dir, &v, &cv, &drive, path)) != 0)
        return e == 0x02 ? 0x03 : e;
    e = cv ? dos_findfirst_cd(cv, (unsigned)drive, path, "*.*", 0x16, m->cp, t)
           : dos_findfirst(v, (unsigned)drive, path, "*.*", 0x16, m->cp, t);
    return e == 0x03 ? 0x03 : 0;
}

static int find(struct dos_m *m, struct dos_regs86 *r, unsigned ah)
{
    unsigned long dl = lin(dta_seg(m), dta_off(m));
    unsigned char *dta = m->mem + dl;
    char spec[128], dir[128], path[128];
    const char *last;
    struct fsv_vol *v;
    int drive, e, k;

    if (dl + DOS_DTA_FIND > m->size)
        return err(m, r, 0x09);
    if (ah == 0x4F) {
        if (dta[0] & 0x80) {                    /* (a CD's search: its drive's disc as it is now) */
            unsigned ce;
            struct iso_vol *cv = cd_of(m, dta[0] & 0x7F, &ce);
            return cv ? done(m, r, dos_findnext_cd(cv, dta)) : err(m, r, 0x12);
        }
        if (dta[0] >= DOS_DRIVES || !(v = vol_of(m, dta[0])))
            return err(m, r, 0x12);
        return done(m, r, dos_findnext(v, dta));
    }
    if (str_in(m, r->ds, r->dx, spec, sizeof spec) != 0 || !spec[0])
        return err(m, r, 0x03);                 /* (an empty name: no path, MS-DOS 7.1's 03h; DOSDIFF 6) */
    /* the folder (what comes before the last part), resolved; the last part the template */
    for (last = spec, k = 0; spec[k]; k++)
        if (spec[k] == '\\' || spec[k] == '/' || (spec[k] == ':' && k == 1))
            last = spec + k + 1;
    memcpy(dir, spec, (unsigned long)(last - spec));
    dir[last - spec] = 0;
    if (!dir[0] || dir[last - spec - 1] == ':')
        dir[last - spec] = '.', dir[last - spec + 1] = 0;
    {
        struct iso_vol *cv;
        e = resolve_any(m, dir, &v, &cv, &drive, path);
        if (e)
            return err(m, r, e == 0x02 ? 0x03 : (unsigned)e);
        if (dev_name(m, last) && !strpbrk(last, "*?")) {   /* (a device's name: found as itself where the folder is,
                                                   named as the device, attribute 40h, and nothing after it: 4Fh
                                                   says 12h; as MS-DOS 7.1 finds C:\TEST\NUL) */
            if ((e = dev_folder(m, spec)) != 0)
                return err(m, r, (unsigned)e);
            memset(dta, 0, DOS_DTA_FIND);
            dta[0] = (unsigned char)drive;
            dta[0x0D] = dta[0x0E] = 0xFF;
            dta[0x15] = 0x40;
            for (k = 0; k < 8 && last[k] && last[k] != '.'; k++)
                dta[0x1E + k] = (unsigned char)(last[k] >= 'a' && last[k] <= 'z' ? last[k] - 32 : last[k]);
            return ok(r);
        }
        if (cv)
            return done(m, r, dos_findfirst_cd(cv, (unsigned)drive, path, *last ? last : "*.*", r->cx & 0xFF, m->cp, dta));
    }
    return done(m, r, dos_findfirst(v, (unsigned)drive, path, *last ? last : "*.*", r->cx & 0xFF, m->cp, dta));
}

/* 29h: a name at DS:SI parsed into the FCB at ES:DI, as MS-DOS 2-7 parse it (to check against 7.1): blanks
   skipped, and one separator with AL bit 0; a drive (left as it was with bit 1 if none is given), up to 8 name
   and 3 extension characters to a terminator, upper-cased, '*' the rest of the field as '?', a field not given
   left as it was with bit 2 (name) or 3 (extension), or else blanks. AL: 00h, 01h wildcards, FFh a bad drive;
   DS:SI past what was parsed. */
static int fcb_term(unsigned c) { return c < 0x21 || (c < 0x80 && strchr(":.;,=+/\"[]<>|", (int)c) != 0); }

static void fcb_field(struct dos_m *m, unsigned seg, unsigned *si, unsigned long at, unsigned n, int keep,
                      unsigned *wild)
{
    unsigned k = 0, c, any = 0;

    while ((c = rd8(m, lin(seg, *si))) != 0 && !fcb_term(c)) {
        any = 1;
        if (c == '*') {
            for (; k < n; k++)
                wr8(m, at + k, '?');
            *wild = 1;
        } else if (k < n) {
            if (c == '?')
                *wild = 1;
            wr8(m, at + k++, dos_upper(m->cp, (unsigned char)c));
        }
        (*si)++;
    }
    if (!any && keep)
        return;
    for (; k < n; k++)
        wr8(m, at + k, ' ');
}

static int parse_fcb(struct dos_m *m, struct dos_regs86 *r, unsigned al)
{
    unsigned long f = lin(r->es, r->di);
    unsigned si = r->si, seg = r->ds, c, d, wild = 0, bad = 0;

    while ((c = rd8(m, lin(seg, si))) == ' ' || c == '\t')
        si++;
    if ((al & 1) && c && strchr(":.;,=+", (int)c)) {
        si++;
        while ((c = rd8(m, lin(seg, si))) == ' ' || c == '\t')
            si++;
    }
    d = dos_upper(m->cp, (unsigned char)rd8(m, lin(seg, si)));
    if (d >= 'A' && d <= 'Z' && rd8(m, lin(seg, si + 1)) == ':') {
        wr8(m, f, d - 'A' + 1);
        bad = !(m->cds.valid >> (d - 'A') & 1);
        si += 2;
    } else if (!(al & 2)) {
        wr8(m, f, 0);
    }
    fcb_field(m, seg, &si, f + 1, 8, al & 4, &wild);
    if (rd8(m, lin(seg, si)) == '.') {
        si++;
        fcb_field(m, seg, &si, f + 9, 3, al & 8, &wild);
    } else if (!(al & 8)) {
        for (c = 0; c < 3; c++)
            wr8(m, f + 9 + c, ' ');
    }
    r->si = si;
    set_al(r, bad ? 0xFF : wild ? 1 : 0);
    return DOS21_DONE;
}

/* 6Ch: DS:SI's name opened, made or replaced by DX's actions (bits 0-3 if it is there: 0 fail, 1 open, 2
   replace; bits 4-7 if not: 0 fail, 1 make), BL the mode, CX the new file's attributes. AX the handle, CX what was
   done (1 opened, 2 made, 3 replaced). */
static int ext_open(struct dos_m *m, struct dos_regs86 *r)
{
    char p[128], path[128];
    struct fsv_vol *v;
    struct fat_ent fe;
    unsigned h, mode = r->bx & 0xFF, there_act = r->dx & 0x0F, none_act = (r->dx >> 4) & 0x0F, done_ = 1;
    int drive, e, d, there;

    if (str_in(m, r->ds, r->si, p, sizeof p) != 0)
        return err(m, r, 0x03);
    if ((d = dev_name(m, p)) != 0) {
        if ((e = dev_folder(m, p)) != 0 || (e = dos_open(&m->files, cur_psp(m), 0, 0, "", d, mode, &h)) != 0)
            return err(m, r, (unsigned)e);
        r->ax = h, r->cx = 1;
        return ok(r);
    }
    if (dos_resolve(&m->cds, m->cp, p, &drive, path, 128) == 0 && (m->cdrives >> drive & 1)) {
        unsigned ce;                            /* (a CD's file: opened if it is there and to be read) */
        struct iso_vol *cv = cd_of(m, drive, &ce);
        struct iso_entry ie;
        if (!cv)
            return err(m, r, ce);
        there = iso_lookup(cv, path, &ie) == ISO_OK;
        if (there && ie.dir)
            return err(m, r, 0x05);
        if (there_act > 2 || none_act > 1)
            return err(m, r, 0x01);
        if (!there)
            return err(m, r, none_act ? 0x05 : 0x02);
        if (there_act != 1)
            return err(m, r, there_act ? 0x05 : 0x50);
        if ((e = dos_open_cd(&m->files, cur_psp(m), cv, (unsigned)drive, path, mode, &h)) != 0)
            return err(m, r, (unsigned)e);
        r->ax = h, r->cx = 1;
        return ok(r);
    }
    if ((e = resolve_str(m, p, &v, &drive, path)) != 0)
        return err(m, r, (unsigned)e);
    there = fsv_lookup(v, path, &fe) == 0;
    if (there && (fe.attr & (FAT_A_DIR | FAT_A_LABEL)))
        return err(m, r, 0x05);
    if (there ? there_act == 0 : none_act == 0)
        return err(m, r, there ? 0x50 : (unsigned)no_file(v, path, 0x02));
    if (there_act > 2 || none_act > 1)
        return err(m, r, 0x01);                 /* (MS-DOS 7.1's answer) */
    if (there && there_act == 1)
        e = dos_open(&m->files, cur_psp(m), v, (unsigned)drive, path, 0, mode, &h);
    else
        e = dos_create(&m->files, cur_psp(m), v, (unsigned)drive, path, (unsigned char)r->cx, there, &h),
        done_ = there ? 3 : 2;
    if (e)
        return err(m, r, (unsigned)no_file(v, path, e));
    r->ax = h, r->cx = done_;
    return ok(r);
}

/* 52h's List of Lists, made once at the machine's start: the first MCB, the file table, NUL's header, the
   drives (to check which of its other fields programs read: DOS/4GW, the census says). */
static void lol_make(struct dos_m *m)
{
    unsigned long l = m->lay.lol;
    unsigned i;

    for (i = 0; i < 0x80; i++)
        wr8(m, l - 0x12 + i, 0);
    wr16(m, l - 2, m->lay.first_mcb);
    wr16(m, l + 0x04, (unsigned)(m->lay.sft & 0xF)), wr16(m, l + 0x06, (unsigned)(m->lay.sft >> 4));
    wr16(m, l + 0x10, 512);                     /* (the largest sector) */
    wr8(m, l + 0x20, 1);                        /* (block devices) */
    wr8(m, l + 0x21, DOS_DRIVES);               /* (LASTDRIVE: Z:, as 0Eh says) */
    wr16(m, l + 0x22, 0xFFFF), wr16(m, l + 0x24, 0xFFFF);      /* NUL's header: the last device */
    wr16(m, l + 0x26, 0x8004);                  /* (a character device, NUL) */
    for (i = 0; i < 8; i++)
        wr8(m, l + 0x2C + i, (unsigned char)"NUL     "[i]);
    /* DOS 5+'s first MCB of upper memory (the "SC" link block over A000h), or FFFFh when the chain is the base
       640 KB's alone: MS-DOS 7.1's MEM reads it to tell conventional from upper memory (0, as this table was
       left: all 640 KB said used and again as upper, 2026-12-01, the P3) */
    wr16(m, l + 0x66, m->mcb.link ? m->mcb.link : 0xFFFF);
}

/* 7303h: FAT32's free space for DS:DX's root ("C:\\"), at ES:DI (CX bytes). */
static int free32(struct dos_m *m, struct dos_regs86 *r)
{
    unsigned long b = lin(r->es, r->di), fr, tot;
    struct fsv_vol *v;
    char p[8];
    int d;

    if (str_in(m, r->ds, r->dx, p, sizeof p) != 0 || r->cx < 0x2C)
        return err(m, r, 0x18);
    d = p[0] && p[1] == ':' ? (int)(dos_upper(m->cp, (unsigned char)p[0]) - 'A') : m->cds.current;
    if (d < 0 || d >= DOS_DRIVES || !(v = vol_of(m, d)) || fsv_free(v, &fr) != 0)
        return err(m, r, 0x0F);
    tot = v->fat.clusters;
    wr16(m, b, 0x24), wr16(m, b + 2, 0);
    wr16(m, b + 4, v->fat.spc), wr16(m, b + 6, 0);
    wr16(m, b + 8, 512), wr16(m, b + 10, 0);
    wr16(m, b + 0x0C, (unsigned)fr), wr16(m, b + 0x0E, (unsigned)(fr >> 16));
    wr16(m, b + 0x10, (unsigned)tot), wr16(m, b + 0x12, (unsigned)(tot >> 16));
    fr *= v->fat.spc, tot *= v->fat.spc;
    wr16(m, b + 0x14, (unsigned)fr), wr16(m, b + 0x16, (unsigned)(fr >> 16));
    wr16(m, b + 0x18, (unsigned)tot), wr16(m, b + 0x1A, (unsigned)(tot >> 16));
    fr /= v->fat.spc, tot /= v->fat.spc;
    wr16(m, b + 0x1C, (unsigned)fr), wr16(m, b + 0x1E, (unsigned)(fr >> 16));
    wr16(m, b + 0x20, (unsigned)tot), wr16(m, b + 0x22, (unsigned)(tot >> 16));
    return ok(r);
}

/* (CK2) 7305h, SI bit 0 clear: DL's drive's sectors read (1: A:; 0: the current one), FAT32's absolute read as
   MS-DOS 7.1 has it: CX FFFFh, DS:BX a packet (the first sector, a dword; how many, a word; where to, a far
   pointer); from the volume's own start, its writes put on the disk first (fsv_read_raw: both under the
   volume's lock). CHKDSK's checker reads a volume so
   (kernel/shell/shsess.c's h_check). Writing (SI bit 0 set): not yet (CK3, CHKDSK /F). */
static int abs_read(struct dos_m *m, struct dos_regs86 *r)
{
    unsigned long p = lin(r->ds, r->bx), first, buf;
    unsigned n;
    int d = (r->dx & 0xFF) ? (int)(r->dx & 0xFF) - 1 : m->cds.current;
    struct fsv_vol *v;

    if (r->cx != 0xFFFF || (r->si & 1))
        return err(m, r, 0x57);                 /* (invalid parameter: the old form, or a write) */
    if (d < 0 || d >= DOS_DRIVES || !(v = vol_of(m, d)))
        return err(m, r, 0x0F);
    first = rd16(m, p) | (unsigned long)rd16(m, p + 2) << 16;
    n = rd16(m, p + 4);
    buf = lin(rd16(m, p + 8), rd16(m, p + 6));
    if (!n || buf + (unsigned long)n * 512 > m->size || first + n > v->fat.total)
        return err(m, r, 0x57);
    if (fsv_read_raw(v, first, n, m->mem + buf) != 0)        /* (its writes flushed first, under its lock) */
        return err(m, r, 0x1E);                 /* (read fault) */
    return ok(r);
}

/* 6900h: BL's drive's serial number, label and file system's name at DS:DX (from its boot sector). */
static int serial(struct dos_m *m, struct dos_regs86 *r)
{
    unsigned long b = lin(r->ds, r->dx);
    int d = (r->bx & 0xFF) ? (int)(r->bx & 0xFF) - 1 : m->cds.current;
    struct fsv_vol *v;
    unsigned i;

    if (d < 0 || d >= DOS_DRIVES || !(v = vol_of(m, d)))
        return err(m, r, 0x0F);
    wr16(m, b, 0);                              /* (info level 0) */
    wr16(m, b + 2, (unsigned)v->fat.serial), wr16(m, b + 4, (unsigned)(v->fat.serial >> 16));
    for (i = 0; i < 11; i++)                    /* (the label blank-filled: trailing blanks were dropped) */
        wr8(m, b + 6 + i, (unsigned char)(i < strlen(v->fat.label) ? v->fat.label[i] : ' '));
    for (i = 0; i < 8; i++)
        wr8(m, b + 0x11 + i, (unsigned char)(v->fat.fat == 32 ? "FAT32   " : v->fat.fat == 16 ? "FAT16   "
                                                                                               : "FAT12   ")[i]);
    return ok(r);
}

/* 440Dh 0846h and 6901h: BL's drive's serial number, label and file system's name from DS:DX (6900h's layout)
   into its boot sector; the root folder's label entry stays as it is, as MS-DOS 7.1 leaves it (fat.h). */
static int set_serial(struct dos_m *m, struct dos_regs86 *r)
{
    unsigned long b = lin(r->ds, r->dx);
    int d = (r->bx & 0xFF) ? (int)(r->bx & 0xFF) - 1 : m->cds.current, e;
    struct fsv_vol *v;
    unsigned char label[11], fstype[8];
    unsigned i;

    if (d < 0 || d >= DOS_DRIVES || !(v = vol_of(m, d)))
        return err(m, r, 0x0F);
    for (i = 0; i < 11; i++)
        label[i] = (unsigned char)rd8(m, b + 6 + i);
    for (i = 0; i < 8; i++)
        fstype[i] = (unsigned char)rd8(m, b + 0x11 + i);
    e = fsv_set_media(v, rd16(m, b + 2) | (unsigned long)rd16(m, b + 4) << 16, label, fstype);
    if (e == FAT_EROFS)
        return err(m, r, 0x13);                 /* (write-protected) */
    return e ? err(m, r, 0x1F) : ok(r);         /* (no extended boot signature, or the disk said no) */
}

/* 7302h: DL's drive's extended DPB at ES:DI (CX bytes, 3Fh at least), as MS-DOS 7.1 gives it for any FAT drive:
   the length (3Dh), DOS 4's DPB from the volume's parameters (FAT32's 16-bit fields 0), then FAT32's fields. */
/* Drive d's parameter block as MS-DOS 7.1 lays it out (RBIL table 01395 with FAT32's fields: 3Dh bytes) at p. */
static void dpb_fill(struct dos_m *m, int d, unsigned long p)
{
    const struct fat_vol *f = &m->vol[d]->fat;
    unsigned shift = 0, i, big = f->fat == 32;

    while ((1u << shift) < f->spc && shift < 8)
        shift++;
    for (i = 0; i < 0x3D; i++)
        wr8(m, p + i, 0);
    wr8(m, p + 0x00, (unsigned)d), wr8(m, p + 0x01, (unsigned)d);
    wr16(m, p + 0x02, 512);
    wr8(m, p + 0x04, f->spc - 1), wr8(m, p + 0x05, shift);
    wr16(m, p + 0x06, (unsigned)f->fat0);
    wr8(m, p + 0x08, f->nfats);
    wr16(m, p + 0x09, big ? 0 : (unsigned)(f->root_sectors * 16));
    wr16(m, p + 0x0B, big ? 0 : (unsigned)f->data_start);
    wr16(m, p + 0x0D, big ? 0 : (unsigned)(f->clusters + 1));
    wr16(m, p + 0x0F, big ? 0 : (unsigned)f->fat_sectors);
    wr16(m, p + 0x11, big ? 0 : (unsigned)f->root_start);
    wr8(m, p + 0x17, 0xF8);                     /* (a fixed disk's media byte) */
    wr16(m, p + 0x19, 0xFFFF), wr16(m, p + 0x1B, 0xFFFF);      /* (the last DPB) */
    wr16(m, p + 0x1D, (unsigned)f->next_free);
    wr16(m, p + 0x1F, f->free_count == 0xFFFFFFFFUL ? 0xFFFF : (unsigned)f->free_count);
    wr16(m, p + 0x21, f->free_count == 0xFFFFFFFFUL ? 0xFFFF : (unsigned)(f->free_count >> 16));
    wr16(m, p + 0x25, big ? (unsigned)f->fsinfo : 0xFFFF);
    wr16(m, p + 0x27, big ? 6 : 0xFFFF);
    wr16(m, p + 0x29, (unsigned)f->data_start), wr16(m, p + 0x2B, (unsigned)(f->data_start >> 16));
    wr16(m, p + 0x2D, (unsigned)(f->clusters + 1)), wr16(m, p + 0x2F, (unsigned)((f->clusters + 1) >> 16));
    wr16(m, p + 0x31, (unsigned)f->fat_sectors), wr16(m, p + 0x33, (unsigned)(f->fat_sectors >> 16));
    wr16(m, p + 0x35, (unsigned)f->root_cluster), wr16(m, p + 0x37, (unsigned)(f->root_cluster >> 16));
    wr16(m, p + 0x39, (unsigned)f->next_free), wr16(m, p + 0x3B, (unsigned)(f->next_free >> 16));
}

static int ext_dpb(struct dos_m *m, struct dos_regs86 *r)
{
    unsigned long b = lin(r->es, r->di);
    int d = (r->dx & 0xFF) ? (int)(r->dx & 0xFF) - 1 : m->cds.current;

    if (r->cx < 0x3F)
        return err(m, r, 0x18);
    if (d < 0 || d >= DOS_DRIVES || !vol_of(m, d))
        return err(m, r, 0x0F);
    wr16(m, b, 0x3D);
    dpb_fill(m, d, b + 2);
    return ok(r);
}

/* The country's 34 bytes (38h's buffer, 6501h's after its head): the USA's, as code page 437 is. */
static void country_bytes(struct dos_m *m, unsigned char c[34])
{
    unsigned long map = m->lay.misc + 2;        /* (the case map: a RETF, to check) */

    memset(c, 0, 34);
    c[0x02] = '$';
    c[0x07] = ',';
    c[0x09] = '.';
    c[0x0B] = '-';
    c[0x0D] = ':';
    c[0x10] = 2;
    c[0x12] = (unsigned char)(map & 0xF), c[0x13] = 0;
    c[0x14] = (unsigned char)(map >> 4), c[0x15] = (unsigned char)(map >> 12);
    c[0x16] = ',';
}

static int country(struct dos_m *m, struct dos_regs86 *r)
{
    unsigned long b = lin(r->ds, r->dx);
    unsigned char c[34];
    unsigned i;

    if ((r->dx & 0xFFFF) == 0xFFFF)
        return err(m, r, 0x02);                 /* (setting a country: not this DOS's) */
    country_bytes(m, c);
    for (i = 0; i < 34; i++)
        wr8(m, b + i, c[i]);
    r->bx = 1;
    return ok(r);
}

/* The country's tables in the machine's memory (65h's: the layout's tables, TAB_UCASE on): upper case for the
   bytes 80h-FFh, the same for file names (GLOS folds both by dos_upper: MS-DOS 7.1's COUNTRY.SYS tables where it
   has the code page), and the characters a file name ends at (RBIL table 01750, as MS-DOS 7.1 has it). */
static void nls_make(struct dos_m *m)
{
    static const unsigned char fterm[24] = { 0x16, 0x00, 0x01, 0x00, 0xFF, 0x00, 0x00, 0x20, 0x02, 0x0E,
                                             '.', '"', '/', '\\', '[', ']', ':', '|', '<', '>', '+', '=', ';', ',' };
    unsigned i;

    if (!m->lay.tables)
        return;
    wr16(m, m->lay.tables + TAB_UCASE, 128);
    wr16(m, m->lay.tables + TAB_FUCASE, 128);
    for (i = 0; i < 128; i++) {
        wr8(m, m->lay.tables + TAB_UCASE + 2 + i, dos_upper(m->cp, (unsigned char)(0x80 + i)));
        wr8(m, m->lay.tables + TAB_FUCASE + 2 + i, dos_upper(m->cp, (unsigned char)(0x80 + i)));
    }
    for (i = 0; i < sizeof fterm; i++)
        wr8(m, m->lay.tables + TAB_FTERM + i, fterm[i]);
}

/* 65h, as MS-DOS 7.1 answers with no COUNTRY.SYS loaded (DOSDIFF's S65 lines): 01h the country's information
   (as much of its 41 bytes as CX holds, 5 at least), 02h, 04h, 05h and 07h a table's address (upper case, file
   names' upper case, file names' ends, an empty DBCS table), 06h (the collating table) done with nothing given,
   as there; 20h-22h a character, a counted string, an ASCIZ string made upper case; 23h yes (1), no (0) or
   neither (2). Another code page's or another country's, and what else there is: 01h. */
static int nls(struct dos_m *m, struct dos_regs86 *r, unsigned al)
{
    unsigned long b = lin(r->es, r->di), t;
    unsigned char info[41];
    unsigned i, n;

    switch (al) {
    case 0x20:
        r->dx = (r->dx & 0xFF00) | dos_upper(m->cp, (unsigned char)r->dx);
        return ok(r);
    case 0x21:
    case 0x22:
        b = lin(r->ds, r->dx);
        for (i = 0; al == 0x21 ? i < (r->cx & 0xFFFF) : i < 0xFFFF && rd8(m, b + i) != 0; i++)
            wr8(m, b + i, dos_upper(m->cp, (unsigned char)rd8(m, b + i)));
        return ok(r);
    case 0x23:
        n = r->dx & 0xFF;
        r->ax = n == 'Y' || n == 'y' ? 1 : n == 'N' || n == 'n' ? 0 : 2;
        return ok(r);
    }
    if (al < 1 || al > 7 || al == 3 || (r->cx & 0xFFFF) < 5
        || ((r->bx & 0xFFFF) != 0xFFFF && (int)(r->bx & 0xFFFF) != m->cp)
        || ((r->dx & 0xFFFF) != 0xFFFF && (r->dx & 0xFFFF) != 1))
        return err(m, r, 0x01);
    if (al == 6)
        return ok(r);
    if (al == 1) {
        n = (r->cx & 0xFFFF) > 41 ? 41 : r->cx & 0xFFFF;
        info[0] = 1;
        info[1] = (unsigned char)(n - 3), info[2] = 0;
        info[3] = 1, info[4] = 0;
        info[5] = (unsigned char)m->cp, info[6] = (unsigned char)(m->cp >> 8);
        country_bytes(m, info + 7);
        for (i = 0; i < n; i++)
            wr8(m, b + i, info[i]);
        r->cx = n;
        return ok(r);
    }
    if (al != 7 && !m->lay.tables)
        return err(m, r, 0x01);
    t = al == 7 ? m->lay.misc : m->lay.tables + (al == 2 ? TAB_UCASE : al == 4 ? TAB_FUCASE : TAB_FTERM);
    wr8(m, b, al);
    wr16(m, b + 1, (unsigned)(t & 0xF)), wr16(m, b + 3, (unsigned)(t >> 4));
    r->cx = 5;
    return ok(r);
}

static int builtin_doslfn(const char *path)
{
    const char *b = path, *p;
    static const char *const names[] = { "DOSLFN.COM", "DOSLFN.EXE" };
    unsigned k, i;

    for (p = path; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            b = p + 1;
    for (k = 0; k < 2; k++) {
        for (i = 0; names[k][i] && b[i] && (b[i] >= 'a' && b[i] <= 'z' ? b[i] - 32 : b[i]) == names[k][i]; i++)
            ;
        if (!names[k][i] && !b[i])
            return 1;
    }
    return 0;
}

static int exec_call(struct dos_m *m, struct dos_regs86 *r, unsigned al)
{
    unsigned long pb = lin(r->es, r->bx), f1, f2;
    unsigned env, toff, tseg, len, i, parent = cur_psp(m);
    unsigned char fcb1[16], fcb2[16];
    char path[128], tail[128];
    struct dos_regs86 child;
    int e;

    if (str_in(m, r->ds, r->dx, path, sizeof path) != 0)
        return err(m, r, 0x02);
    if (al == 0x03)
        return done(m, r, overlay(m, path, rd16(m, pb), rd16(m, pb + 2)));
    env = rd16(m, pb), toff = rd16(m, pb + 2), tseg = rd16(m, pb + 4);
    f1 = lin(rd16(m, pb + 8), rd16(m, pb + 6)), f2 = lin(rd16(m, pb + 12), rd16(m, pb + 10));
    /* (up to 127: a length of 127 is Windows 9x's sign of a longer line in CMDLINE, passed on as MS-DOS 7 does) */
    len = rd8(m, lin(tseg, toff));
    for (i = 0; i < len && i < 127; i++)
        tail[i] = (char)rd8(m, lin(tseg, toff + 1 + i));
    tail[i] = 0;
    for (i = 0; i < 16; i++)
        fcb1[i] = (unsigned char)rd8(m, f1 + i), fcb2[i] = (unsigned char)rd8(m, f2 + i);
    /* the parent's SS:SP kept in its PSP, as DOS keeps them, for its child's end */
    wr16(m, lin(parent, 0x2E), r->sp);
    wr16(m, lin(parent, 0x30), r->ss);
    if ((e = al == 0x00 && builtin_doslfn(path)
             ? exec_note(m, parent, path, env, tail, fcb1, fcb2, (unsigned long)r->cs << 16 | r->ip, &child)
             : exec(m, parent, path, env, tail, fcb1, fcb2, (unsigned long)r->cs << 16 | r->ip, &child)) != 0)
        return err(m, r, (unsigned)e);
    if (al == 0x01) {                           /* (loaded, not run: its first SS:SP, with AX on its stack, and
                                                    CS:IP in the block; it is the current process) */
        child.sp = (child.sp - 2) & 0xFFFF;
        wr16(m, lin(child.ss, child.sp), child.ax);
        wr16(m, pb + 0x0E, child.sp), wr16(m, pb + 0x10, child.ss);
        wr16(m, pb + 0x12, child.ip), wr16(m, pb + 0x14, child.cs);
        return ok(r);
    }
    *r = child;
    return DOS21_SWITCH;
}


/* ---- long names (71xxh: Windows 95's calls, which MS-DOS 7.1 on its own refuses; GLOS's own DOS answers them, so
   that programs under a native GLOS have long names with no Windows: docs/v1/native-dos.md, N2)

   Paths are the code page's bytes, resolved whole with their parts as given (path.c), then UTF-8 for kernel/fs,
   which finds a part by its long or its short name. A drive's current folder stays as the CDS has it, short:
   713Bh stores each part's short name, 7147h gives the long ones back. Searches are handles (714Eh, 714Fh,
   71A1h) on a folder being listed; a pattern is matched against the long name and the short one, without regard
   to case in ASCII. Times in a search's record are DOS's packed date and time if the caller asks so (SI 1), else
   Windows's 64-bit count of 100 ns since 1601 (the local time taken as it is). */

static void wr32(struct dos_m *m, unsigned long a, unsigned long v)
{
    wr16(m, a, (unsigned)(v & 0xFFFF));
    wr16(m, a + 2, (unsigned)(v >> 16));
}

static int lfn_refuse(struct dos_m *m, struct dos_regs86 *r)
{
    (void)m;
    r->ax = 0x7100;
    r->flags |= CF;
    return DOS21_DONE;
}

/* The path at seg:off resolved: its volume, drive, and the whole path as UTF-8 in out (2 * DOS_LONG_PATH). */
/* (N6g.6b) done() for a call that changes a drive's files: the watches told when it went (dos_change) */
static int changed(struct dos_m *m, struct dos_regs86 *r, int e, int drive, const char *path)
{
    if (!e)
        dos_change((unsigned)drive, path);
    return done(m, r, e);
}

static int lfn_path(struct dos_m *m, unsigned seg, unsigned off, struct fsv_vol **v, int *drive, char *out)
{
    unsigned u;
    int e;

    if (str_in(m, seg, off, m->lfn_in, sizeof m->lfn_in) != 0)
        return 0x03;
    if ((e = dos_resolve_long(&m->cds, m->lfn_in, drive, m->lfn_res, sizeof m->lfn_res)) != 0)
        return e;
    if (m->cdrives >> *drive & 1)
        return 0x7100;                          /* (a CD's drive has no long names, as under MSCDEX with no Windows:
                                                   "not supported", so DJGPP and others use 3Dh and the rest there) */
    if (!(*v = vol_err(m, *drive, &u)))
        return (int)u;
    cp_to_utf8(m->cp, m->lfn_res, out, DOS_LONG_PATH * 2);
    return 0;
}

/* A whole path (UTF-8) with each part that is there given its short name (want_long 0) or its long one (1), the
   parts that aren't there as they stand: into out (room bytes, the code page's). 0, or 03h if it doesn't fit. */
static int lfn_names(struct dos_m *m, struct fsv_vol *v, const char *path, int want_long, char *out, unsigned room)
{
    char *pre = m->lfn_p[1];
    char one[FAT_NAME_MAX];
    struct fat_ent fe;
    unsigned at = 0, n = 0, k;

    out[0] = 0;
    while (path[at]) {
        unsigned start;

        while (path[at] == '\\')
            at++;
        if (!path[at])
            break;
        start = at;
        while (path[at] && path[at] != '\\')
            at++;
        if (at >= DOS_LONG_PATH * 2)
            return 0x03;
        memcpy(pre, path, at);
        pre[at] = 0;
        if (fsv_lookup(v, pre, &fe) == 0) {
            if (want_long)
                cp_from_utf8(m->cp, fe.name[0] == '\\' ? fe.name + 1 : fe.name, one, sizeof one);
            else
                strcpy(one, fe.sname[0] == '\\' ? fe.sname + 1 : fe.sname);
        } else {
            char raw[FAT_NAME_MAX];

            if (at - start >= sizeof raw)
                return 0x03;
            memcpy(raw, path + start, at - start);
            raw[at - start] = 0;
            cp_from_utf8(m->cp, raw, one, sizeof one);
        }
        k = (unsigned)strlen(one);
        if (n + 1 + k + 1 > room)
            return 0x03;
        out[n++] = '\\';
        memcpy(out + n, one, k + 1);
        n += k;
    }
    if (!n) {
        if (room < 2)
            return 0x03;
        out[0] = '\\', out[1] = 0;
    }
    return 0;
}

static int lfn_fold(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

/* A pattern with * and ? against a name. */
static int lfn_glob(const char *p, const char *s)
{
    for (; *p; p++, s++) {
        if (*p == '*') {
            while (p[1] == '*')
                p++;
            if (!p[1])
                return 1;
            for (; *s; s++)
                if (lfn_glob(p + 1, s))
                    return 1;
            return lfn_glob(p + 1, s);
        }
        if (!*s || (*p != '?' && lfn_fold((unsigned char)*p) != lfn_fold((unsigned char)*s)))
            return 0;
    }
    return !*s;
}

/* A name with no dot is matched as if it ended in one too: "NAME.*" and "*." find it, as under DOS and Windows. */
static int lfn_match1(const char *pat, const char *name)
{
    char dotted[FAT_NAME_MAX + 2];
    unsigned n;

    if (lfn_glob(pat, name))
        return 1;
    if (strchr(name, '.') || (n = (unsigned)strlen(name)) >= FAT_NAME_MAX)
        return 0;
    memcpy(dotted, name, n);
    dotted[n] = '.', dotted[n + 1] = 0;
    return lfn_glob(pat, dotted);
}

static int lfn_match(const char *pat, const struct fat_ent *e)
{
    return !strcmp(pat, "*.*") || !strcmp(pat, "*") || lfn_match1(pat, e->name) || lfn_match1(pat, e->sname);
}

/* A packed date and time as Windows's count of 100 ns since 1601-01-01, at a (8 bytes); or, dos_dates, the time
   and date words and four zero bytes. */
static void lfn_time_out(struct dos_m *m, unsigned long a, unsigned date, unsigned time, int dos_dates)
{
    struct dos_date d;
    struct dos_time t;
    unsigned long long ft;

    if (dos_dates || !date) {
        wr16(m, a, dos_dates ? time : 0), wr16(m, a + 2, dos_dates ? date : 0);
        wr32(m, a + 4, 0);
        return;
    }
    d.year = 1980 + (date >> 9), d.month = (date >> 5) & 15, d.day = date & 31, d.dow = 0;
    t.hour = time >> 11, t.minute = (time >> 5) & 63, t.second = (time & 31) * 2, t.hundredths = 0;
    ft = ((unsigned long long)dos_to_seconds(&d, &t) + 11960006400ULL) * 10000000ULL;
    wr32(m, a, (unsigned long)(ft & 0xFFFFFFFFUL)), wr32(m, a + 4, (unsigned long)(ft >> 32));
}

/* That count made seconds since 1980 (0 before it): a division of 64 bits by hand (the kernel has no library's). */
static unsigned long lfn_ft_seconds(unsigned long lo, unsigned long hi)
{
    unsigned long long n = (unsigned long long)hi << 32 | lo, q = 0, rem = 0;
    int i;

    for (i = 0; i < 64; i++) {                  /* (shifts by one alone: no library call for them either) */
        rem = rem << 1 | n >> 63;
        n <<= 1;
        q <<= 1;
        if (rem >= 10000000ULL)
            rem -= 10000000ULL, q |= 1;
    }
    return q > 11960006400ULL ? (unsigned long)(q - 11960006400ULL) : 0;
}

/* An entry as a search's record at a (318 bytes). */
static void lfn_record(struct dos_m *m, unsigned long a, const struct fat_ent *e, int dos_dates)
{
    char name[FAT_NAME_MAX];
    unsigned i;

    for (i = 0; i < 318; i++)
        wr8(m, a + i, 0);
    wr32(m, a, e->attr);
    lfn_time_out(m, a + 0x04, e->cdate, e->ctime, dos_dates);
    lfn_time_out(m, a + 0x0C, e->adate, 0, dos_dates);
    lfn_time_out(m, a + 0x14, e->wdate, e->wtime, dos_dates);
    wr32(m, a + 0x20, e->size);
    cp_from_utf8(m->cp, e->name, name, sizeof name);
    for (i = 0; name[i] && i < 259; i++)
        wr8(m, a + 0x2C + i, (unsigned char)name[i]);
    if (e->has_long)                            /* (the short name, where the long one isn't it) */
        for (i = 0; e->sname[i] && i < 13; i++)
            wr8(m, a + 0x130 + i, (unsigned char)e->sname[i]);
}

/* The search's next entry that matches into the record: 0, or 12h. */
static int lfn_next(struct dos_m *m, struct dos_lfn_find *f, unsigned long rec)
{
    struct fat_ent e;

    while (fsv_readdir(f->v, &f->dir, &e) == 1) {
        if (!dos_attr_match(f->search, e.attr))
            continue;
        if ((e.attr & f->must) != f->must || !lfn_match(f->pat, &e))
            continue;
        lfn_record(m, rec, &e, f->dos_dates);
        return 0;
    }
    return 0x12;
}

static int lfn(struct dos_m *m, struct dos_regs86 *r, unsigned al)
{
    char *p = m->lfn_p[0], *p2 = m->lfn_p[1];
    struct fsv_vol *v, *v2;
    struct fat_ent fe;
    int drive, drive2, e, d;
    unsigned h, k;

    switch (al) {
    case 0x39:
    case 0x3A:
        if ((e = lfn_path(m, r->ds, r->dx, &v, &drive, p)) != 0)
            return err(m, r, e == 0x02 ? 0x03 : (unsigned)e);
        if (al == 0x3A && !strcmp(p, "\\"))
            return err(m, r, 0x05);
        if (al == 0x3A && lfn_names(m, v, p, 0, m->lfn_res, sizeof m->lfn_res) == 0
            && !strcmp(m->lfn_res, m->cds.cwd[drive]))
            return err(m, r, 0x10);             /* (the current folder) */
        return changed(m, r, fs_err(al == 0x39 ? fsv_mkdir(v, p) : fsv_rmdir(v, p), 0x03), drive, 0);
    case 0x3B:
        if ((e = lfn_path(m, r->ds, r->dx, &v, &drive, p)) != 0)
            return err(m, r, e == 0x02 ? 0x03 : (unsigned)e);
        if (strcmp(p, "\\")) {
            if ((e = fsv_lookup(v, p, &fe)) != 0)
                return err(m, r, (unsigned)fs_err(e, 0x03));
            if (!(fe.attr & FAT_A_DIR))
                return err(m, r, 0x03);
        }
        if (lfn_names(m, v, p, 0, m->lfn_res, sizeof m->lfn_res) != 0 || strlen(m->lfn_res) >= sizeof m->cds.cwd[0])
            return err(m, r, 0x03);             /* (the CDS holds the short path: 64 bytes of it) */
        strcpy(m->cds.cwd[drive], m->lfn_res);
        return ok(r);
    case 0x41:
        if ((e = lfn_path(m, r->ds, r->dx, &v, &drive, p)) != 0)
            return err(m, r, (unsigned)e);
        if (!strchr(p, '*') && !strchr(p, '?'))
            return changed(m, r, no_file(v, p, fs_err(fsv_unlink(v, p), 0x02)), drive, 0);
        if ((r->si & 0xFFFF) != 1)
            return err(m, r, 0x02);             /* (a pattern is SI 1's) */
        {
            /* SI 1: every file of the folder that the last part matches, CL the attributes a search may find,
               CH those a file must have. 02h if none was deleted. */
            char *last = strrchr(p, '\\'), *pat = m->lfn_in;
            unsigned search = r->cx & 0xFF, must = (r->cx >> 8) & 0xFF, n = 0;
            struct fat_dir dir;
            size_t plen;

            if (strlen(last + 1) >= sizeof m->lfn_in)
                return err(m, r, 0x03);
            strcpy(pat, last + 1);
            if (last == p)
                last[1] = 0;                    /* (the root) */
            else
                *last = 0;
            if (fsv_opendir(v, p, &dir) != 0)
                return err(m, r, 0x03);
            plen = strlen(p);
            while (fsv_readdir(v, &dir, &fe) == 1) {
                if ((fe.attr & (FAT_A_DIR | FAT_A_LABEL)) || !dos_attr_match(search, fe.attr)
                    || (fe.attr & must) != must || !lfn_match(pat, &fe)
                    || plen + 1 + strlen(fe.name) >= DOS_LONG_PATH * 2)
                    continue;
                strcpy(p2, p);
                if (plen > 1)
                    p2[plen] = '\\';
                strcpy(p2 + plen + (plen > 1), fe.name);
                n += fsv_unlink(v, p2) == 0;
            }
            return changed(m, r, n ? 0 : 0x02, drive, 0);
        }
    case 0x43: {
        unsigned bl = r->bx & 0xFF;

        if ((e = lfn_path(m, r->ds, r->dx, &v, &drive, p)) != 0)
            return err(m, r, (unsigned)e);
        if (bl == 1) {
            if (r->cx & (FAT_A_LABEL | FAT_A_DIR | 0xC0))
                return err(m, r, 0x05);
            return changed(m, r, fs_err(fsv_setattr(v, p, (unsigned char)r->cx), 0x02), drive, 0);
        }
        if (bl == 3)
            return changed(m, r, fs_err(fsv_settime(v, p, (unsigned short)r->di, (unsigned short)r->cx), 0x02), drive, 0);
        if ((e = fsv_lookup(v, p, &fe)) != 0)
            return err(m, r, (unsigned)no_file(v, p, fs_err(e, 0x02)));
        switch (bl) {
        case 0: r->cx = fe.attr; return ok(r);
        case 2: r->ax = (unsigned)(fe.size & 0xFFFF), r->dx = (unsigned)(fe.size >> 16); return ok(r);
        case 4: r->cx = fe.wtime, r->di = fe.wdate; return ok(r);
        case 5: case 7: return ok(r);           /* (the last access's date, the creation's: kept as they are) */
        case 6: r->di = fe.adate; return ok(r);
        case 8: r->cx = fe.ctime, r->di = fe.cdate, r->si = fe.ctime_10ms; return ok(r);
        }
        return err(m, r, 0x01);
    }
    case 0x47:
        d = (r->dx & 0xFF) ? (int)(r->dx & 0xFF) - 1 : m->cds.current;
        if (d < 0 || d >= DOS_DRIVES || !(v = vol_of(m, d)))
            return err(m, r, 0x0F);
        cp_to_utf8(m->cp, m->cds.cwd[d], p, DOS_LONG_PATH * 2);
        if (lfn_names(m, v, p, 1, m->lfn_res, sizeof m->lfn_res) != 0)
            return err(m, r, 0x03);
        str_out(m, r->ds, r->si, m->lfn_res + 1);       /* (no drive, no first backslash, as 47h's) */
        return ok(r);
    case 0x4E: {
        struct dos_lfn_find *f = 0;
        char *last;

        if ((e = lfn_path(m, r->ds, r->dx, &v, &drive, p)) != 0)
            return err(m, r, e == 0x02 ? 0x03 : (unsigned)e);
        last = strrchr(p, '\\');                /* (the folder; its last part the pattern) */
        for (k = 0; k < DOS_LFN_FINDS; k++)
            if (!m->lfn[k].used) {
                f = &m->lfn[k];
                break;
            } else if (!f || m->lfn[k].age < f->age)
                f = &m->lfn[k];                 /* (none free: the oldest's) */
        memset(f, 0, sizeof *f);
        if (strlen(last + 1) >= sizeof f->pat)
            return err(m, r, 0x03);
        strcpy(f->pat, last[1] ? last + 1 : "*");
        if (last == p)
            last[1] = 0;                        /* (the root) */
        else
            *last = 0;
        if (fsv_opendir(v, p, &f->dir) != 0)
            return err(m, r, 0x03);
        f->v = v, f->psp = cur_psp(m), f->age = ++m->lfn_age;
        f->search = (unsigned char)(r->cx & 0xFF), f->must = (unsigned char)(r->cx >> 8);
        f->dos_dates = (r->si & 0xFFFF) == 1;
        if ((e = lfn_next(m, f, lin(r->es, r->di))) != 0)
            return err(m, r, (unsigned)e);
        f->used = 1;
        r->ax = (unsigned)(f - m->lfn) + 1;
        r->cx = 0;                              /* (nothing lost in the names' conversion) */
        return ok(r);
    }
    case 0x4F:
    case 0xA1:
        k = (r->bx & 0xFFFF) - 1;
        if (k >= DOS_LFN_FINDS || !m->lfn[k].used)
            return err(m, r, 0x06);
        if (al == 0xA1) {
            m->lfn[k].used = 0;
            return ok(r);
        }
        m->lfn[k].age = ++m->lfn_age;
        if ((e = lfn_next(m, &m->lfn[k], lin(r->es, r->di))) != 0)
            return err(m, r, (unsigned)e);
        r->cx = 0;
        return ok(r);
    case 0x56:
        e = lfn_path(m, r->ds, r->dx, &v, &drive, p);
        if (!e && (e = lfn_path(m, r->es, r->di, &v2, &drive2, p2)) == 0 && drive != drive2)
            e = 0x11;
        if (!e)
            e = no_file(v, p, fs_err(fsv_rename(v, p, p2), 0x02));
        return changed(m, r, e, drive, 0);
    case 0x60: {
        unsigned how = r->cx & 0xFF;

        if (how > 2)
            return err(m, r, 0x01);
        if ((e = lfn_path(m, r->ds, r->si, &v, &drive, p)) != 0)
            return err(m, r, (unsigned)e);
        if (how == 0)                           /* (as given, made whole) */
            cp_from_utf8(m->cp, p, m->lfn_res, sizeof m->lfn_res);
        else if (lfn_names(m, v, p, how == 2, m->lfn_res, sizeof m->lfn_res) != 0)
            return err(m, r, 0x03);
        m->lfn_in[0] = (char)('A' + drive), m->lfn_in[1] = ':';
        strcpy(m->lfn_in + 2, m->lfn_res);
        str_out(m, r->es, r->di, m->lfn_in);
        return ok(r);
    }
    case 0x6C: {
        unsigned mode = r->bx & 0xFF, there_act = r->dx & 0x0F, none_act = (r->dx >> 4) & 0x0F, did = 1;
        int there;

        if (str_in(m, r->ds, r->si, m->lfn_in, sizeof m->lfn_in) != 0)
            return err(m, r, 0x03);
        if ((d = dev_name(m, m->lfn_in)) != 0) {
            if ((e = dev_folder(m, m->lfn_in)) != 0 || (e = dos_open(&m->files, cur_psp(m), 0, 0, "", d, mode, &h)) != 0)
                return err(m, r, (unsigned)e);
            r->ax = h, r->cx = 1;
            return ok(r);
        }
        if ((e = lfn_path(m, r->ds, r->si, &v, &drive, p)) != 0)
            return err(m, r, (unsigned)e);
        there = fsv_lookup(v, p, &fe) == 0;
        if (there && (fe.attr & (FAT_A_DIR | FAT_A_LABEL)))
            return err(m, r, 0x05);
        if (there ? there_act == 0 : none_act == 0)
            return err(m, r, there ? 0x50 : (unsigned)no_file(v, p, 0x02));
        if (there_act > 2 || none_act > 1)
            return err(m, r, 0x01);
        if (there && there_act == 1)
            e = dos_open(&m->files, cur_psp(m), v, (unsigned)drive, p, 0, mode, &h);
        else
            e = dos_create(&m->files, cur_psp(m), v, (unsigned)drive, p, (unsigned char)r->cx, there, &h),
            did = there ? 3 : 2;
        if (e)
            return err(m, r, (unsigned)no_file(v, p, e));
        r->ax = h, r->cx = did;
        return ok(r);
    }
    case 0xA0:
        if ((e = lfn_path(m, r->ds, r->dx, &v, &drive, p)) != 0)
            return err(m, r, (unsigned)e);
        if ((r->cx & 0xFFFF) >= 6)
            str_out(m, r->es, r->di, v->fat.fat == 32 ? "FAT32" : "FAT");
        r->bx = 0x4006;                         /* case kept, Unicode on the disk, long names */
        r->cx = 255, r->dx = 260;
        return ok(r);
    case 0xA6: {
        int i = dos_entry(&m->files, cur_psp(m), r->bx);
        unsigned long en, a = lin(r->ds, r->dx);

        if (i < 0)
            return err(m, r, 0x06);
        en = m->files.table + 6 + (unsigned long)i * DOS_SFT_SIZE;
        for (k = 0; k < 52; k++)
            wr8(m, a + k, 0);
        wr32(m, a, rd8(m, en + 0x04));
        lfn_time_out(m, a + 0x04, rd16(m, en + 0x0F), rd16(m, en + 0x0D), 0);
        lfn_time_out(m, a + 0x0C, rd16(m, en + 0x0F), 0, 0);
        lfn_time_out(m, a + 0x14, rd16(m, en + 0x0F), rd16(m, en + 0x0D), 0);
        if (m->files.k[i].f.v)
            wr32(m, a + 0x1C, m->files.k[i].f.v->fat.serial);
        wr32(m, a + 0x24, rd16(m, en + 0x11) | (unsigned long)rd16(m, en + 0x13) << 16);
        wr32(m, a + 0x28, 1);                   /* (one name for it) */
        wr32(m, a + 0x30, (unsigned long)i + 1);
        return ok(r);
    }
    case 0xA7:
        if ((r->bx & 0xFF) == 0) {              /* Windows's count at DS:SI to DOS's words */
            struct dos_date dd;
            struct dos_time tt;
            unsigned long a = lin(r->ds, r->si);
            unsigned long secs = lfn_ft_seconds(rd16(m, a) | (unsigned long)rd16(m, a + 2) << 16,
                                                rd16(m, a + 4) | (unsigned long)rd16(m, a + 6) << 16);

            dos_from_seconds(secs, &dd, &tt);
            r->cx = dos_pack_time(&tt), r->dx = dos_pack_date(&dd);
            r->bx &= 0x00FF;
            return ok(r);
        }
        if ((r->bx & 0xFF) == 1) {
            lfn_time_out(m, lin(r->es, r->di), r->dx, r->cx, 0);
            return ok(r);
        }
        return err(m, r, 0x01);
    }
    m->unanswered++;
    return lfn_refuse(m, r);
}

/* ---- INT 21h */

/* ---- FCBs (0Fh-17h, 21h-24h, 27h, 28h)

   Files as programs written for DOS 1, and for CP/M before it, open them: no handles and no paths, a File
   Control Block of the program's own (RBIL table 01345) with a drive and a name in that drive's current
   folder, records read and written through the DTA. An extended one (FFh first, the FCB seven bytes on) gives
   an attribute: for searches, for the hidden and system files an open may find, for a file made. The open file
   is files.c's (dos_fcb_open): the FCB's reserved bytes keep its place there and a ticket (18h, 1Ah). Every
   call answers in AL alone; the flags stay as they came.

   Every answer here is MS-DOS 7.1's on a FAT12 floppy (DOSDIFF's F lines, tools/ndos/msdos-ref.sh): on a
   FAT32 volume MS-DOS 7.1 opens no file through an FCB at all, and GLOS's DOS does, there as anywhere. Not
   here: a volume's label made or renamed through an FCB (DOS 2's way), a device read through one. */

enum { F_BLOCK = 0x0C, F_RECSIZE = 0x0E, F_SIZE = 0x10, F_DATE = 0x14, F_TIME = 0x16, F_SLOT = 0x18,
       F_MARK = 0x19,                           /* (A5h: an FCB that was opened once, here) */
       F_TICKET = 0x1A, F_REC = 0x20, F_RANDOM = 0x21,
       F_FOUND = 0x15 };                        /* (a search's FCB: its place at 0Ch-14h, the drive here) */

/* The FCB at DS:DX (an extended one's: past its seven bytes), the attribute an extended one gives (else 0),
   whether it is one. */
static unsigned long fcb_at(struct dos_m *m, const struct dos_regs86 *r, unsigned *attr, int *ext)
{
    unsigned long f = lin(r->ds, r->dx);

    *attr = 0;
    *ext = rd8(m, f) == 0xFF;
    if (*ext) {
        *attr = rd8(m, f + 6);
        f += 7;
    }
    return f;
}

/* A drive (0 A:) and a name's eleven bytes as a name DOS's calls take: "C:NAME.EXT", in the drive's current
   folder. 0 if the bytes can't be a name. */
static int fcb_str(int drive, const unsigned char n11[11], char out[16])
{
    unsigned k = 0, i, n;

    out[k++] = (char)('A' + drive);
    out[k++] = ':';
    for (i = 0; i < 11; i++)
        if (n11[i] < 0x20)
            return 0;
    for (n = 8; n && n11[n - 1] == ' '; n--)
        ;
    if (!n)
        return 0;
    for (i = 0; i < n; i++)
        out[k++] = (char)n11[i];
    for (n = 3; n && n11[8 + n - 1] == ' '; n--)
        ;
    if (n)
        out[k++] = '.';
    for (i = 0; i < n; i++)
        out[k++] = (char)n11[8 + i];
    out[k] = 0;
    return 1;
}

/* The FCB at f: its drive (0 A:; the current one for the FCB's 0) and its name as fcb_str makes it; *wild: the
   name has a '?'. 0 if it has no such drive or no name. */
static int fcb_name(struct dos_m *m, unsigned long f, char out[16], int *drive, int *wild)
{
    unsigned d = rd8(m, f), i;
    unsigned char n11[11];

    *wild = 0;
    if (d > DOS_DRIVES)
        return 0;
    *drive = d ? (int)d - 1 : m->cds.current;
    for (i = 0; i < 11; i++)
        if ((n11[i] = (unsigned char)rd8(m, f + 1 + i)) == '?')
            *wild = 1;
    return fcb_str(*drive, n11, out);
}

/* A file an extended FCB's attribute doesn't ask for: a folder, a label, a hidden or system file. */
static int fcb_unseen(const struct fat_ent *fe, unsigned attr)
{
    return (fe->attr & (FAT_A_DIR | FAT_A_LABEL)) || (fe->attr & (FAT_A_HIDDEN | FAT_A_SYSTEM) & ~attr);
}

/* The FCB at f bound to its file: the name's file in the drive's current folder opened (create: made, or cut
   to nothing), a pattern's first match (as MS-DOS opens it: the FCB keeps its pattern), its place and ticket
   put in the FCB. The entry and *drive, or -1 (59h's code set). */
static int fcb_bind(struct dos_m *m, unsigned long f, unsigned attr, int create, int *drive)
{
    unsigned slot, ticket;
    int wild, d, e, i;
    char name[16], path[128];
    unsigned char dta[DOS_DTA_FIND];
    struct fsv_vol *v = 0;
    struct fat_ent fe;

    m->last_error = 0x02;
    if (!fcb_name(m, f, name, drive, &wild) || (wild && create))
        return -1;
    path[0] = 0;
    if ((d = dev_name(m, name)) == 0) {
        if (wild) {
            char here[4];

            here[0] = name[0], here[1] = ':', here[2] = '.', here[3] = 0;
            if (resolve_str(m, here, &v, drive, path) != 0
                || dos_findfirst(v, (unsigned)*drive, path, name + 2, attr & ~(unsigned)(FAT_A_DIR | FAT_A_LABEL), m->cp, dta) != 0)
                return -1;
            memcpy(name + 2, dta + 0x1E, 13);
            name[15] = 0;
        }
        if (resolve_str(m, name, &v, drive, path) != 0)
            return -1;
        if (create ? (attr & (FAT_A_LABEL | FAT_A_DIR)) != 0 : fsv_lookup(v, path, &fe) != 0 || fcb_unseen(&fe, attr))
            return -1;
    }
    e = dos_fcb_open(&m->files, cur_psp(m), v, (unsigned)*drive, path, d, create, (unsigned char)attr, &slot, &ticket);
    if (e || (i = dos_fcb_entry(&m->files, slot, ticket)) < 0) {
        m->last_error = e ? (unsigned)e : 0x02;
        return -1;
    }
    wr8(m, f + F_SLOT, slot);
    wr8(m, f + F_MARK, 0xA5);
    wr16(m, f + F_TICKET, ticket);
    return i;
}

/* An FCB's file for a call: the one it is bound to, or, for an FCB that was opened once and that this DOS no
   longer knows (closed, or forgotten), the file its name says, bound again: MS-DOS reads and writes through a
   closed FCB as if it were open (without SHARE its FCBs hold all it needs), and programs written for it may.
   An FCB never opened has no file (01h from its calls, as MS-DOS says). */
static int fcb_file(struct dos_m *m, unsigned long f, unsigned attr)
{
    int i = dos_fcb_entry(&m->files, rd8(m, f + F_SLOT), rd16(m, f + F_TICKET)), drive;

    if (i >= 0 || rd8(m, f + F_MARK) != 0xA5)
        return i;
    return fcb_bind(m, f, attr, 0, &drive);
}

/* 0Fh, 16h: the file opened (made, or cut to nothing), the FCB filled as DOS fills it: its drive's number,
   block 0, records of 128 bytes, the size, the date and the time; the record within the block and the random
   record are the program's to set. */
static int fcb_open(struct dos_m *m, struct dos_regs86 *r, int create)
{
    unsigned attr, slot, ticket, k;
    int ext, drive, i;
    unsigned long f = fcb_at(m, r, &attr, &ext), e;

    set_al(r, 0xFF);
    if ((i = fcb_bind(m, f, attr, create, &drive)) < 0)
        return DOS21_DONE;
    slot = rd8(m, f + F_SLOT), ticket = rd16(m, f + F_TICKET);
    e = m->files.table + 6 + (unsigned long)i * DOS_SFT_SIZE;
    wr8(m, f, (unsigned)drive + 1);
    wr16(m, f + F_BLOCK, 0);
    wr16(m, f + F_RECSIZE, 0x80);
    wr32(m, f + F_SIZE, rd16(m, e + 0x11) | (unsigned long)rd16(m, e + 0x13) << 16);
    wr16(m, f + F_DATE, rd16(m, e + 0x0F));
    wr16(m, f + F_TIME, rd16(m, e + 0x0D));
    for (k = 0x18; k < 0x20; k++)
        wr8(m, f + k, 0);
    wr8(m, f + F_SLOT, slot);
    wr8(m, f + F_MARK, 0xA5);
    wr16(m, f + F_TICKET, ticket);
    set_al(r, 0);
    return DOS21_DONE;
}

/* An FCB's record size: 128 put in it if it has none, as DOS does. */
static unsigned fcb_recsize(struct dos_m *m, unsigned long f)
{
    unsigned n = rd16(m, f + F_RECSIZE);

    if (!n)
        wr16(m, f + F_RECSIZE, n = 0x80);
    return n;
}

/* The record the sequential calls are at: the block's 128 and the record within it (its low seven bits). */
static unsigned long fcb_seq(struct dos_m *m, unsigned long f)
{
    return (unsigned long)rd16(m, f + F_BLOCK) << 7 | (rd8(m, f + F_REC) & 0x7F);
}

static void fcb_set_seq(struct dos_m *m, unsigned long f, unsigned long rec)
{
    wr16(m, f + F_BLOCK, (unsigned)(rec >> 7 & 0xFFFF));
    wr8(m, f + F_REC, (unsigned)(rec & 0x7F));
}

/* The random record: three bytes, and a fourth where records are shorter than 64 bytes. */
static unsigned long fcb_random(struct dos_m *m, unsigned long f, unsigned size)
{
    unsigned long rec = rd16(m, f + F_RANDOM) | (unsigned long)rd8(m, f + F_RANDOM + 2) << 16;

    if (size < 64)
        rec |= (unsigned long)rd8(m, f + F_RANDOM + 3) << 24;
    return rec;
}

static void fcb_set_random(struct dos_m *m, unsigned long f, unsigned size, unsigned long rec)
{
    wr16(m, f + F_RANDOM, (unsigned)(rec & 0xFFFF));
    wr8(m, f + F_RANDOM + 2, (unsigned)(rec >> 16 & 0xFF));
    if (size < 64)
        wr8(m, f + F_RANDOM + 3, (unsigned)(rec >> 24));
}

/* n records of the FCB at f read, or written, at record rec through the DTA; *did the count done (a last record
   read in part counts, the rest of it zeros). AL: 0; 1 (the file's end with nothing of a record read, the disk
   full, a file that may not be written, an FCB whose file isn't there); 2 (the records don't fit before the
   DTA's segment ends: those that fit were done); 3 (the last record read in part). */
static unsigned fcb_rw(struct dos_m *m, unsigned long f, unsigned attr, int write, unsigned long rec, unsigned n,
                       unsigned *did)
{
    unsigned size = fcb_recsize(m, f), off = dta_off(m), wrap = 0;
    unsigned long a = lin(dta_seg(m), off), bytes;
    int i = fcb_file(m, f, attr);
    long got;

    *did = 0;
    if (i < 0 || rec > 0xFFFFFFFFUL / size)
        return 1;
    if ((unsigned long)n * size > 0x10000UL - off) {
        n = (unsigned)((0x10000UL - off) / size);
        wrap = 1;
    }
    bytes = (unsigned long)n * size;
    if (!n || a >= m->size || bytes > m->size - a)
        return 2;
    switch (m->files.k[i].dev) {
    case DOS_DEV_CON:
    case DOS_DEV_AUX:
    case DOS_DEV_PRN:
    case DOS_DEV_LPT2:
    case DOS_DEV_LPT3:
        if (!write)
            return 1;                           /* (a device's input is the console calls') */
        if (m->files.k[i].dev == DOS_DEV_CON)
            con_out(m, (const char *)m->mem + a, (unsigned)bytes);
        if (DOS_DEV_IS_LPT(m->files.k[i].dev)) {        /* (2026-12-11) a printer: written to it */
            unsigned long went = 0;
            if (lpt_out(m, m->files.k[i].dev, m->mem + a, bytes, &went) != 0) {
                *did = (unsigned)(went / size);
                return 1;
            }
        }
        *did = n;
        return wrap ? 2 : 0;
    }
    if (write) {
        got = dos_fcb_write(&m->files, i, rec * size, m->mem + a, bytes);
        *did = got > 0 ? (unsigned)((unsigned long)got / size) : 0;
        wr32(m, f + F_SIZE, dos_fcb_size(&m->files, i));
        return *did < n ? 1 : wrap ? 2 : 0;
    }
    got = dos_fcb_read(&m->files, i, rec * size, m->mem + a, bytes);
    if (got <= 0)
        return 1;
    *did = (unsigned)((unsigned long)got / size);
    if ((unsigned long)got % size) {
        memset(m->mem + a + got, 0, size - (unsigned)((unsigned long)got % size));
        ++*did;
        return 3;
    }
    return *did < n ? 1 : wrap ? 2 : 0;
}

/* 11h, 12h: the first, or the next, entry of the drive's current folder that the FCB's name (its '?'s any
   character) and an extended FCB's attribute match, put in the DTA as an FCB of its own: the drive's number and
   the entry's 32 bytes as a folder holds them (after the seven bytes of an extended one, if the search's FCB
   is one). The search's place is kept in the search's FCB, 0Ch on. */
static int fcb_find(struct dos_m *m, struct dos_regs86 *r, int first)
{
    unsigned attr, k;
    int ext, wild, drive, e;
    unsigned long f = fcb_at(m, r, &attr, &ext), out = lin(dta_seg(m), dta_off(m));
    unsigned char dta[DOS_DTA_FIND], ent[32];
    char name[16], path[128];
    struct fsv_vol *v;
    struct fat_ent fe;

    set_al(r, 0xFF);
    m->last_error = 0x12;
    if (!fcb_name(m, f, name, &drive, &wild))
        return DOS21_DONE;
    if (first) {
        char here[4];

        here[0] = name[0], here[1] = ':', here[2] = '.', here[3] = 0;
        wr8(m, f + F_FOUND, 0);
        if (resolve_str(m, here, &v, &drive, path) != 0)
            return DOS21_DONE;
        if (attr == FAT_A_LABEL)
            path[0] = '\\', path[1] = 0;        /* (the label: the root's, from any folder) */
        e = dos_findfirst(v, (unsigned)drive, path, name + 2, attr, m->cp, dta);
        if (e && e != 0x12)
            return DOS21_DONE;
    } else {
        memset(dta, 0, sizeof dta);
        drive = rd8(m, f + F_FOUND) & 0x1F;
        if (!(rd8(m, f + F_FOUND) & 0x80) || drive >= DOS_DRIVES || !(v = vol_of(m, drive))
            || dos_template(m->cp, name + 2, dta + 1) < 0)
            return DOS21_DONE;
        dta[0] = (unsigned char)drive;
        for (k = 0x0C; k < 0x15; k++)
            dta[k] = (unsigned char)rd8(m, f + k);
        e = dos_findnext(v, dta);
    }
    for (k = 0x0C; k < 0x15; k++)
        wr8(m, f + k, dta[k]);
    wr8(m, f + F_FOUND, 0x80 | (unsigned)drive);
    if (e)
        return DOS21_DONE;
    memset(ent, 0, sizeof ent);
    dos_name11((const char *)dta + 0x1E, ent);  /* (a label's too: find.c gives it a file's dot) */
    ent[11] = dta[0x15];
    memcpy(ent + 22, dta + 0x16, 4);            /* (the time, the date) */
    memcpy(ent + 28, dta + 0x1A, 4);            /* (the size) */
    memcpy(name + 2, dta + 0x1E, 13);           /* (a name of 12 characters at most, and its NUL) */
    name[15] = 0;
    if (!(ent[11] & FAT_A_LABEL) && resolve_str(m, name, &v, &drive, path) == 0 && fsv_lookup(v, path, &fe) == 0) {
        ent[26] = (unsigned char)fe.cluster, ent[27] = (unsigned char)(fe.cluster >> 8);
        ent[20] = (unsigned char)(fe.cluster >> 16), ent[21] = (unsigned char)(fe.cluster >> 24);
    }
    if (ext) {
        wr8(m, out, 0xFF);
        for (k = 1; k < 6; k++)
            wr8(m, out + k, 0);
        wr8(m, out + 6, attr);
        out += 7;
    }
    wr8(m, out, (unsigned)drive + 1);
    for (k = 0; k < 32; k++)
        wr8(m, out + 1 + k, ent[k]);
    set_al(r, 0);
    return DOS21_DONE;
}

/* The volume's label through an extended FCB with attribute 08h, DOS 2's way, which MS-DOS 7.1 keeps
   (tests/dos/dosdiff.c's L lines, its answers on a FAT12 floppy): 16h makes it in the root (FFh if there is one),
   13h deletes it, 17h renames it, from any folder; making and deleting set the boot sector's copy too, renaming
   doesn't (fat.h). The FCB's 11 bytes are taken as MS-DOS 7.1 takes them: packed as a file's name and parted
   again at its first dot ("DD.IFF" in them is the name DD and the extension IFF), in the code page's capitals; a
   '?' (but in 13h's and 17h's pattern) or a blank name: FFh. */
static int fcb_label11(struct dos_m *m, unsigned long at, unsigned char n11[11])
{
    unsigned char raw[11];
    char packed[16];
    const char *p;
    int i, k;

    for (i = 0; i < 11; i++)
        if ((raw[i] = (unsigned char)rd8(m, at + i)) == '?')
            return 0;
    if (!fcb_str(0, raw, packed))
        return 0;
    memset(n11, ' ', 11);
    for (p = packed + 2, k = 0; *p && *p != '.'; p++)
        if (k < 8)
            n11[k++] = dos_upper(m->cp, (unsigned char)*p);
    if (*p == '.')
        for (p++, k = 8; *p && k < 11; p++)
            n11[k++] = dos_upper(m->cp, (unsigned char)*p);
    return 1;
}

/* The drive an FCB at f names (its first byte: 0 the current one), and its FAT volume, or 0. */
static struct fsv_vol *fcb_vol(struct dos_m *m, unsigned long f, int *drive)
{
    unsigned d = rd8(m, f);

    if (d > DOS_DRIVES)
        return 0;
    *drive = d ? (int)d - 1 : m->cds.current;
    return vol_of(m, *drive);
}

/* The label's 11 bytes, if the FCB's pattern (its '?' any character, capitals or not) is them: 1. */
static int fcb_label_is(struct dos_m *m, unsigned long at, const unsigned char lab[11])
{
    unsigned i, c;

    for (i = 0; i < 11; i++)
        if ((c = rd8(m, at + i)) != '?' && dos_upper(m->cp, (unsigned char)c) != lab[i])
            return 0;
    return 1;
}

/* 16h, 13h, 17h and 10h for an extended FCB whose attribute asks for the label: AL. */
static unsigned fcb_label(struct dos_m *m, unsigned long f, unsigned ah)
{
    unsigned char lab[11], n11[11];
    int drive, have;
    struct fsv_vol *v = fcb_vol(m, f, &drive);

    m->last_error = 0x02;
    if (!v || (have = fsv_label_get(v, lab, 0)) < 0)
        return 0xFF;
    switch (ah) {
    case 0x16:
        if (!fcb_label11(m, f + 1, n11) || fsv_label_make(v, n11) != 0)
            return 0xFF;
        wr8(m, f, (unsigned)drive + 1);         /* (the FCB as an opened file's: nothing to read) */
        wr16(m, f + F_BLOCK, 0);
        wr16(m, f + F_RECSIZE, 0x80);
        wr32(m, f + F_SIZE, 0);
        return 0;
    case 0x13:
        return have && fcb_label_is(m, f + 1, lab) && fsv_label_delete(v) == 0 ? 0 : 0xFF;
    case 0x17: {
        unsigned i, c;
        unsigned char raw[11];

        if (!have || !fcb_label_is(m, f + 1, lab))
            return 0xFF;
        for (i = 0; i < 11; i++)                /* (a '?' keeps the old label's character) */
            raw[i] = (unsigned char)((c = rd8(m, f + 0x11 + i)) == '?' ? lab[i] : c);
        for (i = 0; i < 11; i++)
            wr8(m, f + 0x11 + i, raw[i]);
        return fcb_label11(m, f + 0x11, n11) && fsv_label_rename(v, n11) == 0 ? 0 : 0xFF;
    }
    default:                                    /* (10h: closed, if there is one) */
        return have ? 0 : 0xFF;
    }
}

/* 13h (the files the FCB's name matches deleted: 00h if one was) and 17h (each renamed to the name at the
   FCB's 11h, a '?' there keeping the old name's character: 00h if every one was, and there was one). */
static int fcb_names(struct dos_m *m, struct dos_regs86 *r, int rename)
{
    unsigned attr, k, done = 0, left = 0, failed = 0;
    int ext, wild, drive, d2, e;
    unsigned long f = fcb_at(m, r, &attr, &ext);
    unsigned char dta[DOS_DTA_FIND], o11[11], n11[11];
    char name[16], here[4], dir[128], path[128], path2[128];
    struct fsv_vol *v, *v2;

    set_al(r, 0xFF);
    m->last_error = 0x02;
    if (!fcb_name(m, f, name, &drive, &wild))
        return DOS21_DONE;
    here[0] = name[0], here[1] = ':', here[2] = '.', here[3] = 0;
    if (resolve_str(m, here, &v, &drive, dir) != 0)
        return DOS21_DONE;
    /* (as many as there are at the start: a file found again under its new name isn't taken twice) */
    for (e = dos_findfirst(v, (unsigned)drive, dir, name + 2, attr, m->cp, dta); !e; e = dos_findnext(v, dta))
        left++;
    for (e = dos_findfirst(v, (unsigned)drive, dir, name + 2, attr, m->cp, dta); !e && left; e = dos_findnext(v, dta)) {
        left--;
        memcpy(name + 2, dta + 0x1E, 13);       /* (a name of 12 characters at most, and its NUL) */
        name[15] = 0;
        if (resolve_str(m, name, &v2, &d2, path) != 0)
            continue;
        if (!rename) {
            if (!(dta[0x15] & (FAT_A_DIR | FAT_A_LABEL | FAT_A_RDONLY)) && fsv_unlink(v, path) == 0)
                done++;
            continue;
        }
        dos_name11((const char *)dta + 0x1E, o11);
        for (k = 0; k < 11; k++)
            if ((n11[k] = (unsigned char)rd8(m, f + 0x11 + k)) == '?')
                n11[k] = o11[k];
        if (!fcb_str(drive, n11, name) || resolve_str(m, name, &v2, &d2, path2) != 0
            || fsv_rename(v, path, path2) != 0) {
            failed = 1;
            break;
        }
        done++;
    }
    if (done)
        dos_change((unsigned)drive, 0);         /* (N6g.6b) */
    if (done && !failed)
        set_al(r, 0);
    return DOS21_DONE;
}

static int fcb(struct dos_m *m, struct dos_regs86 *r, unsigned ah)
{
    unsigned attr, did = 0, size, al, n;
    int ext, wild, drive, i;
    unsigned long f = fcb_at(m, r, &attr, &ext), rec;
    char name[16], path[128];
    struct fsv_vol *v;
    struct fat_ent fe;

    /* (16h: any attribute with 08h makes a label, as DOS's create does; 10h, 13h, 17h: 08h alone, so that a file
       opened with 3Fh is closed as a file) */
    if (ext && (ah == 0x16 ? (attr & FAT_A_LABEL) != 0
                           : (ah == 0x10 || ah == 0x13 || ah == 0x17) && (attr & 0xFF) == FAT_A_LABEL)) {
        set_al(r, fcb_label(m, f, ah));
        return DOS21_DONE;
    }
    switch (ah) {
    case 0x0F:
    case 0x16:
        return fcb_open(m, r, ah == 0x16);
    case 0x10:
        /* (an FCB closed before, or forgotten: 00h as MS-DOS says, if its file is there; one never opened: FFh) */
        i = dos_fcb_close(&m->files, rd8(m, f + F_SLOT), rd16(m, f + F_TICKET));
        if (!i)
            wr16(m, f + F_TICKET, 0);
        else if (rd8(m, f + F_MARK) == 0xA5 && fcb_name(m, f, name, &drive, &wild)
                 && resolve_str(m, name, &v, &drive, path) == 0
                 && (wild || (fsv_lookup(v, path, &fe) == 0 && !(fe.attr & (FAT_A_DIR | FAT_A_LABEL)))))
            i = 0;
        set_al(r, i ? 0xFF : 0);
        return DOS21_DONE;
    case 0x11:
    case 0x12:
        return fcb_find(m, r, ah == 0x11);
    case 0x13:
    case 0x17:
        return fcb_names(m, r, ah == 0x17);
    case 0x14:                                  /* the next record read, written */
    case 0x15:
        rec = fcb_seq(m, f);
        al = fcb_rw(m, f, attr, ah == 0x15, rec, 1, &did);
        if (did)
            fcb_set_seq(m, f, rec + 1);
        set_al(r, al);
        return DOS21_DONE;
    case 0x21:                                  /* the random record read, written: the place stays on it */
    case 0x22:
        rec = fcb_random(m, f, fcb_recsize(m, f));
        fcb_set_seq(m, f, rec);
        set_al(r, fcb_rw(m, f, attr, ah == 0x22, rec, 1, &did));
        return DOS21_DONE;
    case 0x23:                                  /* a file's size in records, into the random record */
        set_al(r, 0xFF);
        if (!fcb_name(m, f, name, &drive, &wild) || wild || resolve_str(m, name, &v, &drive, path) != 0
            || fsv_lookup(v, path, &fe) != 0 || fcb_unseen(&fe, attr))
            return DOS21_DONE;
        if ((size = rd16(m, f + F_RECSIZE)) == 0)
            size = 0x80;                        /* (128 if it has none; here MS-DOS leaves the FCB's 0) */
        fcb_set_random(m, f, size, fe.size / size + (fe.size % size != 0));
        set_al(r, 0);
        return DOS21_DONE;
    case 0x24:                                  /* the random record set from the sequential place */
        fcb_set_random(m, f, rd16(m, f + F_RECSIZE), fcb_seq(m, f));
        return DOS21_DONE;
    case 0x27:                                  /* CX records from the random record on, which moves past them */
    case 0x28:
        n = r->cx;
        size = fcb_recsize(m, f);
        rec = fcb_random(m, f, size);
        al = 0;
        if (n) {
            al = fcb_rw(m, f, attr, ah == 0x28, rec, n, &did);
        } else if (ah == 0x28) {                /* (no records: the file's size made the random record's place) */
            i = fcb_file(m, f, attr);
            if (i < 0 || rec > 0xFFFFFFFFUL / size || dos_fcb_write(&m->files, i, rec * size, 0, 0) < 0)
                al = 1;
            else
                wr32(m, f + F_SIZE, dos_fcb_size(&m->files, i));
        }
        r->cx = did;
        fcb_set_random(m, f, size, rec + did);
        fcb_set_seq(m, f, rec + did);
        set_al(r, al);
        return DOS21_DONE;
    }
    return DOS21_UNANSWERED;
}

static int dos21_call(struct dos_m *m, struct dos_regs86 *r)
{
    unsigned ah = ah_of(r), al = al_of(r), h;
    char path[128], path2[128];
    struct fsv_vol *v, *v2;
    struct fat_ent fe;
    int drive, drive2, e, d;

    if (m->fill) {
        /* (A Ctrl-C waiting is taken only by a call that looks for one: an input call; character output (02h,
           09h) and a write to the console in cooked mode; any call while BREAK is ON. Any other leaves it in the
           BIOS's buffer, where a program's own INT 16h finds it: RUNOUT empties that buffer before it runs its
           child, but a Ctrl-C the last child's ending calls had taken into this ring then ended RUNOUT at its next
           0Bh, and the next test never ran: djtst natively, after HANG's and SIGNALS's Ctrl-C, 2026-12-06) */
        int input = ah == 0x01 || ah == 0x07 || ah == 0x08 || ah == 0x0A || ah == 0x0B || ah == 0x0C
                    || (ah == 0x06 && (r->dx & 0xFF) == 0xFF), looks = m->ctrl_break || ah == 0x02 || ah == 0x09;
        if (ah == 0x40 && !looks) {
            int i = dos_entry(&m->files, cur_psp(m), r->bx);
            looks = i >= 0 && m->files.k[i].dev == DOS_DEV_CON
                    && !(rd16(m, m->files.table + 6 + (unsigned long)i * DOS_SFT_SIZE + 5) & 0x20);
        }
        m->fill(m->ctx, input ? DOS_FILL_ANY : looks ? DOS_FILL_CTRLC : DOS_FILL_NONE);
    }
    if (m->ctrl_break && ah != 0x06 && ah != 0x07 && ah != 0x33 && ah != 0x4C && break_waiting(m))
        return DOS21_CTRLC;                     /* (BREAK ON: every call looks) */
    switch (ah) {
    case 0x00:
        return end_program(m, r, 0, 0);
    case 0x01:
    case 0x07:
    case 0x08:
        if ((e = getc_dos(m, ah != 0x07, ah == 0x01)) == -1)
            return DOS21_GONE;
        if (e == -2)
            return DOS21_CTRLC;
        set_al(r, (unsigned)e);
        return DOS21_DONE;
    case 0x02:
    case 0x06:
        if (ah == 0x06 && (r->dx & 0xFF) == 0xFF) {
            int k;

            if (std_entry(m, 0) >= 0 && !m->pend_scan) {    /* (a redirected standard input: its next byte, or
                                                   none at its end, as no key typed) */
                if ((k = std_in(m)) < 0) {
                    r->flags |= ZF;
                    set_al(r, 0);
                    return DOS21_DONE;
                }
                r->flags &= ~ZF;
                set_al(r, (unsigned)k);
                return DOS21_DONE;
            }
            k = m->pend_scan ? 0 : dos_key_peek(m);
            if (k < 0) {                        /* (nothing typed: ZF, and the machine's time given up) */
                r->flags |= ZF;
                set_al(r, 0);
                if (m->idle)
                    m->idle(m->ctx);
                return DOS21_DONE;
            }
            r->flags &= ~ZF;
            set_al(r, (unsigned)getc_dos(m, 0, 0));
            return DOS21_DONE;
        }
        if (ah == 0x02 && break_waiting(m))
            return DOS21_CTRLC;
        {
            char c = (char)(r->dx & 0xFF);

            std_out(m, &c, 1);
            set_al(r, (unsigned char)c);
        }
        return DOS21_DONE;
    case 0x09: {
        unsigned long a = lin(r->ds, r->dx), i;

        if (break_waiting(m))
            return DOS21_CTRLC;
        for (i = 0; i < 65536 && a + i < m->size && m->mem[a + i] != '$'; i++)
            ;
        if (a < m->size)
            std_out(m, (const char *)m->mem + a, (unsigned)i);
        set_al(r, '$');
        return DOS21_DONE;
    }
    case 0x0A: {
        unsigned long b = lin(r->ds, r->dx);
        unsigned max = rd8(m, b);

        if (b + 2 + max > m->size)
            return DOS21_DONE;
        if ((e = read_line(m, m->mem + b + 2, max)) == -1)
            return DOS21_GONE;
        return e == -2 ? DOS21_CTRLC : DOS21_DONE;
    }
    case 0x0B:
        if (break_waiting(m))
            return DOS21_CTRLC;
        if ((e = std_status(m)) >= 0 && !m->pend_scan) {    /* (a redirected standard input: more, or its end) */
            set_al(r, (unsigned)e);
            return DOS21_DONE;
        }
        set_al(r, dos_key_peek(m) >= 0 || m->pend_scan ? 0xFF : 0);
        if (!(r->ax & 0xFF) && m->idle)
            m->idle(m->ctx);
        return DOS21_DONE;
    case 0x0C:
        m->ktail = m->khead;                    /* (what was typed ahead, gone) */
        m->pend_scan = 0;
        m->line_n = m->line_at = 0;
        if (al == 0x01 || al == 0x06 || al == 0x07 || al == 0x08 || al == 0x0A) {
            r->ax = al << 8 | (r->ax & 0xFF);
            return dos21_call(m, r);
        }
        set_al(r, 0);
        return DOS21_DONE;
    case 0x0D:
        for (d = 0; d < DOS_DRIVES; d++)
            if (m->vol[d])
                fsv_flush(m->vol[d]);
        return DOS21_DONE;
    case 0x0E:
        if ((r->dx & 0xFF) < DOS_DRIVES && (m->cds.valid >> (r->dx & 0xFF) & 1)) {
            m->cds.current = (int)(r->dx & 0xFF);
            wr8(m, m->lay.sda + 0x16, (unsigned)m->cds.current);
        }
        set_al(r, DOS_DRIVES);                  /* (MS-DOS 7.1's: 26, LASTDRIVE=Z) */
        return DOS21_DONE;
    case 0x03:                                  /* AUX's input: no port, the end of what there is (Ctrl-Z) */
        set_al(r, 0x1A);
        return DOS21_DONE;
    case 0x04:                                  /* AUX's output: nowhere, as writes by handle */
        return DOS21_DONE;
    case 0x05: {                                /* (2026-12-11) the printer's (PRN, LPT1): DL to it. No error is
                                                   said: a character that couldn't go is gone, and 59h says why */
        unsigned char c = (unsigned char)(r->dx & 0xFF);
        unsigned long did;

        lpt_out(m, DOS_DEV_PRN, &c, 1, &did);
        return DOS21_DONE;
    }
    case 0x1F:                                  /* the current drive's parameter block, a drive's: DS:BX (one
                                                   place for every drive: made at each call) */
    case 0x32:
        d = ah == 0x32 && (r->dx & 0xFF) ? (int)(r->dx & 0xFF) - 1 : m->cds.current;
        if (d < 0 || d >= DOS_DRIVES || !vol_of(m, d) || m->vol[d]->fat.fat == 32) {
            set_al(r, 0xFF);                    /* (a FAT32 drive's is 7302h's, as in MS-DOS 7.1) */
            return DOS21_DONE;
        }
        if (!m->lay.tables) {
            set_al(r, 0xFF);
            return DOS21_DONE;
        }
        dpb_fill(m, d, m->lay.tables + TAB_DPB);
        r->ds = (unsigned)(m->lay.tables >> 4), r->bx = (unsigned)(m->lay.tables & 0xF) + TAB_DPB;
        set_al(r, 0);
        return DOS21_DONE;
    case 0x26:                                  /* a PSP made at DX by the program: 256 bytes of its code
                                                   segment (a .COM's PSP), the vectors as they are now, 20
                                                   handles in it, as MS-DOS 7.1 makes it */
    case 0x55: {                                /* ... and a child's, of the current PSP's bytes: its parent
                                                   the current one, SI the segment past its memory, the
                                                   handles a child inherits; made the current one */
        unsigned cur = cur_psp(m), k;
        unsigned long p = lin(r->dx, 0), c = lin(ah == 0x26 ? r->cs : cur, 0);
        unsigned char jft[20];

        if (p + 0x100 > m->size)
            return DOS21_DONE;
        for (k = 0; k < 0x100; k++)
            wr8(m, p + k, rd8(m, c + k));
        wr16(m, p, 0x20CD);
        for (k = 0; k < 3; k++) {
            wr16(m, p + 0x0A + k * 4, (unsigned)(vec(m, 0x22 + k) & 0xFFFF));
            wr16(m, p + 0x0C + k * 4, (unsigned)(vec(m, 0x22 + k) >> 16));
        }
        wr16(m, p + 0x32, 20);
        wr16(m, p + 0x34, 0x18), wr16(m, p + 0x36, r->dx);
        wr16(m, p + 0x40, rd16(m, lin(cur, 0x40)));
        if (ah == 0x55) {
            wr16(m, p + 0x02, r->si);
            wr16(m, p + 0x16, cur);
            dos_inherit(&m->files, cur, jft);
            for (k = 0; k < 20; k++)
                wr8(m, p + 0x18 + k, jft[k]);
            set_psp(m, r->dx);
        }
        return DOS21_DONE;
    }
    case 0x1B:                                  /* the current drive's clusters, a drive's: DS:BX its media byte */
    case 0x1C:
        d = ah == 0x1C && (r->dx & 0xFF) ? (int)(r->dx & 0xFF) - 1 : m->cds.current;
        if (d < 0 || d >= DOS_DRIVES || !(v = vol_of(m, d))) {
            set_al(r, 0xFF);
            return DOS21_DONE;
        }
        if (!m->lay.tables) {
            set_al(r, 0xFF);
            return DOS21_DONE;
        }
        wr8(m, m->lay.tables + TAB_MEDIA, d < 2 ? 0xF0 : 0xF8);
        set_al(r, v->fat.spc);                  /* (FAT32's large counts cut, as 36h's) */
        r->cx = 512;
        r->dx = (unsigned)(v->fat.clusters > 0xFFFF ? 0xFFFF : v->fat.clusters);
        r->ds = (unsigned)(m->lay.tables >> 4), r->bx = (unsigned)(m->lay.tables & 0xF) + TAB_MEDIA;
        return DOS21_DONE;
    case 0x0F: case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
    case 0x21: case 0x22: case 0x23: case 0x24: case 0x27: case 0x28:
        return fcb(m, r, ah);
    case 0x19:
        set_al(r, (unsigned)m->cds.current);
        return DOS21_DONE;
    case 0x1A:
        set_dta(m, r->ds, r->dx);
        return DOS21_DONE;
    case 0x25:
        set_vec(m, al, (unsigned long)r->ds << 16 | r->dx);
        return DOS21_DONE;
    case 0x29:
        return parse_fcb(m, r, al);
    case 0x2A:
    case 0x2C: {
        struct dos_date dd;
        struct dos_time tt;

        unsigned h = 0;
        unsigned long now = m->now_h ? m->now_h(m->ctx, &h) : m->now ? m->now(m->ctx) : 0;

        dos_get(now, h, m->time_offset, &dd, &tt);      /* (2026-12-18, DOS-GL: DL was 0 always, so DJGPP's
                                                   gettimeofday() moved in whole seconds: ClassiCube drew one frame a
                                                   second. MS-DOS gives the BIOS tick's hundredths) */
        if (ah == 0x2A) {
            r->cx = dd.year, r->dx = dd.month << 8 | dd.day;
            set_al(r, dd.dow);
        } else {
            r->cx = tt.hour << 8 | tt.minute, r->dx = tt.second << 8 | tt.hundredths;
        }
        return DOS21_DONE;
    }
    case 0x2B:
        set_al(r, (unsigned)dos_set_date(m->now ? m->now(m->ctx) : 0, &m->time_offset, r->cx, r->dx >> 8,
                                         r->dx & 0xFF));
        return DOS21_DONE;
    case 0x2D:
        set_al(r, (unsigned)dos_set_time(m->now ? m->now(m->ctx) : 0, &m->time_offset, r->cx >> 8, r->cx & 0xFF,
                                         r->dx >> 8, r->dx & 0xFF));
        return DOS21_DONE;
    case 0x2E:
        m->verify = (unsigned char)(al != 0);
        return DOS21_DONE;
    case 0x2F:
        r->es = dta_seg(m), r->bx = dta_off(m);
        return DOS21_DONE;
    case 0x30:
        r->ax = 0x0A07;                         /* (7.10) */
        r->bx = al == 1 ? 0x0000 : 0xFF00;      /* (OEM FFh, Microsoft; or neither in the HMA nor in ROM) */
        r->cx = 0;
        return DOS21_DONE;
    case 0x33:
        switch (al) {
        case 0x00:
            r->dx = (r->dx & 0xFF00) | m->ctrl_break;
            return DOS21_DONE;
        case 0x01:
            m->ctrl_break = (unsigned char)((r->dx & 0xFF) != 0);
            return DOS21_DONE;
        case 0x05:                              /* (the drive it started from: C: unless the machine says) */
            r->dx = (r->dx & 0xFF00) | (m->boot_drive ? m->boot_drive : 3);
            return DOS21_DONE;
        case 0x06:
            r->bx = 0x0A07, r->dx = 0;          /* (7.10, revision 0) */
            return DOS21_DONE;
        }
        break;
    case 0x31:
        return end_program(m, r, al, 3);
    case 0x34:
        r->es = (unsigned)(m->lay.sda >> 4), r->bx = (unsigned)(m->lay.sda & 0xF) + 1;
        return DOS21_DONE;
    case 0x35: {
        unsigned long x = vec(m, al);

        r->bx = (unsigned)x & 0xFFFF, r->es = (unsigned)(x >> 16) & 0xFFFF;
        return DOS21_DONE;
    }
    case 0x36: {
        unsigned long fr;

        d = (r->dx & 0xFF) ? (int)(r->dx & 0xFF) - 1 : m->cds.current;
        if (d >= 0 && d < DOS_DRIVES && (m->cdrives >> d & 1)) {     /* (a CD: its size, nothing free, as MSCDEX) */
            unsigned ce;
            struct iso_vol *cv = cd_of(m, d, &ce);
            if (!cv) {
                r->ax = 0xFFFF;
                return DOS21_DONE;
            }
            r->ax = 1, r->bx = 0, r->cx = ISO_SECTOR;
            r->dx = (unsigned)(cv->sectors > 0xFFFF ? 0xFFFF : cv->sectors);
            return DOS21_DONE;
        }
        if (d < 0 || d >= DOS_DRIVES || !(v = vol_of(m, d)) || fsv_free(v, &fr) != 0) {
            r->ax = 0xFFFF;
            return DOS21_DONE;
        }
        r->ax = v->fat.spc;                     /* (FAT32's large counts: to check how 7.1 scales them) */
        r->bx = (unsigned)(fr > 0xFFFF ? 0xFFFF : fr);
        r->cx = 512;
        r->dx = (unsigned)(v->fat.clusters > 0xFFFF ? 0xFFFF : v->fat.clusters);
        return DOS21_DONE;
    }
    case 0x37:                                  /* the switch character: '/', and AL as it came whatever was
                                                   asked, as MS-DOS 7.1 answers */
        if (al == 0)
            r->dx = (r->dx & 0xFF00) | '/';
        if (al == 2)
            r->dx = (r->dx & 0xFF00) | 0xFF;    /* (device names need no \DEV\) */
        return DOS21_DONE;
    case 0x38:
        if (al == 0 || al == 1)
            return country(m, r);
        break;
    case 0x39:
    case 0x3A:
        if ((e = resolve(m, r->ds, r->dx, &v, &drive, path)) != 0)
            return err(m, r, e == 0x02 ? 0x03 : (unsigned)e);
        if (ah == 0x3A && !strcmp(path, "\\"))
            return err(m, r, 0x05);             /* (the root: MS-DOS 7.1's 05h) */
        if (ah == 0x3A && !strcmp(path, m->cds.cwd[drive]))
            return err(m, r, 0x10);             /* (the current folder) */
        return changed(m, r, fs_err(ah == 0x39 ? fsv_mkdir(v, path) : fsv_rmdir(v, path), 0x03), drive, path);
    case 0x3B: {
        struct iso_vol *cv;
        char p3b[128];
        if (str_in(m, r->ds, r->dx, p3b, sizeof p3b) != 0)
            return err(m, r, 0x03);
        if ((e = resolve_any(m, p3b, &v, &cv, &drive, path)) != 0)
            return err(m, r, e == 0x02 ? 0x03 : (unsigned)e);
        if (cv && strcmp(path, "\\")) {          /* (a CD's folder) */
            struct iso_entry ce;
            if ((e = iso_lookup(cv, path, &ce)) != ISO_OK || !ce.dir)
                return err(m, r, e == ISO_EIO ? 0x1F : 0x03);
        } else if (strcmp(path, "\\")) {
            if ((e = fsv_lookup(v, path, &fe)) != 0)
                return err(m, r, (unsigned)fs_err(e, 0x03));
            if (!(fe.attr & FAT_A_DIR))
                return err(m, r, 0x03);
        }
    }
        if (strlen(path) >= sizeof m->cds.cwd[0])
            return err(m, r, 0x03);
        strcpy(m->cds.cwd[drive], path);
        return ok(r);
    case 0x3C:
    case 0x5B:
    case 0x3D:
        if (str_in(m, r->ds, r->dx, path2, sizeof path2) != 0)
            return err(m, r, 0x03);
        if (!path2[0] && ah == 0x3D)
            return err(m, r, 0x02);             /* (an empty name: "file not found" to open, as MS-DOS 7.1's) */
        if ((d = dev_name(m, path2)) != 0) {
            if ((e = dev_folder(m, path2)) == 0)        /* (C:\NODIR\NUL: 03h) */
                e = dos_open(&m->files, cur_psp(m), 0, 0, "", d, ah == 0x3D ? al : 2, &h);
        }
        else if (ah == 0x3D && dos_resolve(&m->cds, m->cp, path2, &drive, path, 128) == 0
                 && (m->cdrives >> drive & 1)) {        /* (a CD's file: opened to be read) */
            unsigned ce;
            struct iso_vol *cv = cd_of(m, drive, &ce);
            e = cv ? dos_open_cd(&m->files, cur_psp(m), cv, (unsigned)drive, path, al, &h) : (int)ce;
        } else if ((e = resolve_str(m, path2, &v, &drive, path)) != 0)
            ;
        else if (ah == 0x3D)
            e = no_file(v, path, dos_open(&m->files, cur_psp(m), v, (unsigned)drive, path, 0, al, &h));
        else
            e = no_file(v, path, dos_create(&m->files, cur_psp(m), v, (unsigned)drive, path, (unsigned char)r->cx,
                                            ah == 0x3C, &h));
        if (e)
            return err(m, r, (unsigned)e);
        r->ax = h;
        return ok(r);
    case 0x5A: {
        /* A file with a name of DOS's making in the folder at DS:DX (a path, a backslash at its end or given
           one, 13 bytes of room after it), CX its attributes: the handle, the whole name at DS:DX. */
        unsigned n, k, tries;

        if (str_in(m, r->ds, r->dx, path2, sizeof path2 - 14) != 0)
            return err(m, r, 0x03);
        n = (unsigned)strlen(path2);
        if (n && path2[n - 1] != '\\' && path2[n - 1] != '/' && path2[n - 1] != ':')
            path2[n++] = '\\';
        for (tries = 0, e = 0x50; tries < 100 && e == 0x50; tries++) {
            unsigned long t = (m->now ? m->now(m->ctx) : 0) * 2654435761UL + ++m->temp_n * 0x9E3779B1UL;

            for (k = 0; k < 8; k++)
                path2[n + k] = (char)('A' + (t >> (k * 4) & 15));
            path2[n + 8] = 0;
            if ((e = resolve_str(m, path2, &v, &drive, path)) != 0)
                return err(m, r, e == 0x02 ? 0x03 : (unsigned)e);
            e = no_file(v, path, dos_create(&m->files, cur_psp(m), v, (unsigned)drive, path, (unsigned char)r->cx,
                                            0, &h));
        }
        if (e)
            return err(m, r, e == 0x02 ? 0x03 : (unsigned)e);
        str_out(m, r->ds, r->dx, path2);
        r->ax = h;
        return ok(r);
    }
    case 0x5C: {
        unsigned long off = (unsigned long)r->cx << 16 | (r->dx & 0xFFFF), len = (unsigned long)r->si << 16 | (r->di & 0xFFFF);

        if (al > 1)
            return err(m, r, 0x01);
        return done(m, r, dos_lock(&m->files, cur_psp(m), r->bx, (int)al, off, len));
    }
    case 0x67: {
        /* A program's handle table made BX handles: past 20, in a block of its own (the PSP's 32h and 34h say
           where); 20 or fewer, back in the PSP. 04h if a handle past the new count is open, 08h if there is no
           memory for the table. */
        unsigned psp = cur_psp(m), want = r->bx < 20 ? 20 : r->bx, have = rd16(m, lin(psp, 0x32)), seg = psp, off = 0x18,
                 largest, k;
        unsigned old_seg = rd16(m, lin(psp, 0x36)), old_off = rd16(m, lin(psp, 0x34));
        unsigned long old = lin(old_seg, old_off), neu;

        if (want == have)
            return ok(r);
        for (k = want; k < have; k++)
            if (rd8(m, old + k) != 0xFF)
                return err(m, r, 0x04);
        if (want > 20) {
            if (dos_mem_alloc(&m->mcb, (want + 15) / 16, psp, &seg, &largest) != 0)
                return err(m, r, 0x08);
            off = 0;
        }
        neu = lin(seg, off);
        for (k = 0; k < want; k++)
            wr8(m, neu + k, k < have ? rd8(m, old + k) : 0xFF);
        if (!(old_seg == psp && old_off == 0x18))
            dos_mem_free(&m->mcb, old_seg);
        wr16(m, lin(psp, 0x32), want);
        wr16(m, lin(psp, 0x34), off), wr16(m, lin(psp, 0x36), seg);
        return ok(r);
    }
    case 0x3E: {
        int i = dos_entry(&m->files, cur_psp(m), r->bx), lpt = i >= 0 && DOS_DEV_IS_LPT(m->files.k[i].dev);
        e = dos_close(&m->files, cur_psp(m), r->bx);
        if (!e && lpt && m->print_end)          /* (a printer's handle closed: its job over, the port another's at
                                                   once; a write after claims it again. GLOS's review, 2026-12-11) */
            m->print_end(m->ctx, cur_psp(m));
        return done(m, r, e);
    }
    case 0x3F:
    case 0x40:
        return file_io(m, r, ah);
    case 0x41:
        if ((e = resolve(m, r->ds, r->dx, &v, &drive, path)) == 0)
            e = no_file(v, path, fs_err(fsv_unlink(v, path), 0x02));
        return changed(m, r, e, drive, path);
    case 0x42: {
        unsigned long pos;
        long off = (long)((unsigned long)r->cx << 16 | (r->dx & 0xFFFF));

        if ((e = dos_seek(&m->files, cur_psp(m), r->bx, (int)al, off, &pos)) != 0)
            return err(m, r, (unsigned)e);
        r->ax = (unsigned)(pos & 0xFFFF), r->dx = (unsigned)(pos >> 16) & 0xFFFF;
        return ok(r);
    }
    case 0x43:
        if (al > 1)
            break;
        if (al == 0) {                          /* (a CD's file or folder: its attributes) */
            struct iso_vol *cv;
            char p43[128];
            if (str_in(m, r->ds, r->dx, p43, sizeof p43) != 0)
                return err(m, r, 0x03);
            if ((e = resolve_any(m, p43, &v, &cv, &drive, path)) != 0)
                return err(m, r, (unsigned)e);
            if (cv) {
                struct iso_entry ce;
                e = iso_lookup(cv, path, &ce);
                if (e != ISO_OK)
                    return err(m, r, e == ISO_ENOENT ? 0x02 : e == ISO_EIO ? 0x1F : 0x03);
                r->cx = ce.attr;
                return ok(r);
            }
        }
        if ((e = resolve(m, r->ds, r->dx, &v, &drive, path)) != 0)
            return err(m, r, (unsigned)e);
        if (al == 0) {
            if ((e = fsv_lookup(v, path, &fe)) != 0)
                return err(m, r, (unsigned)no_file(v, path, fs_err(e, 0x02)));
            r->cx = fe.attr;
            return ok(r);
        }
        if (r->cx & (FAT_A_LABEL | FAT_A_DIR | 0xC0))
            return err(m, r, 0x05);
        return changed(m, r, fs_err(fsv_setattr(v, path, (unsigned char)r->cx), 0x02), drive, path);
    case 0x44:
        if ((e = ioctl(m, r, al)) != DOS21_UNANSWERED)
            return e;
        break;
    case 0x45:
        if ((e = dos_dup(&m->files, cur_psp(m), r->bx, &h)) != 0)
            return err(m, r, (unsigned)e);
        r->ax = h;
        return ok(r);
    case 0x46:
        return done(m, r, dos_dup2(&m->files, cur_psp(m), r->bx, r->cx));
    case 0x47:
        if ((e = dos_getcwd(&m->cds, (int)(r->dx & 0xFF), path, 64)) != 0)
            return err(m, r, (unsigned)e);
        str_out(m, r->ds, r->si, path);
        r->ax = 0x0100;                         /* (as DOS leaves AX: to check) */
        return ok(r);
    case 0x48: {
        unsigned seg, largest;

        if ((e = dos_mem_alloc(&m->mcb, r->bx, cur_psp(m), &seg, &largest)) != 0) {
            r->bx = largest;
            return err(m, r, (unsigned)e);
        }
        r->ax = seg;
        return ok(r);
    }
    case 0x49:
        return done(m, r, dos_mem_free(&m->mcb, r->es));
    case 0x4A: {
        unsigned largest;

        if ((e = dos_mem_resize(&m->mcb, r->es, r->bx, &largest)) != 0) {
            r->bx = largest;
            return err(m, r, (unsigned)e);
        }
        return ok(r);
    }
    case 0x4B:
        if (al == 0x00 || al == 0x01 || al == 0x03)
            return exec_call(m, r, al);
        break;
    case 0x4C:
        return end_program(m, r, al, 0);
    case 0x4D:
        r->ax = m->exit_code;                   /* (read once: then 0, as DOS 5+ do) */
        m->exit_code = 0;
        return ok(r);
    case 0x4E:
    case 0x4F:
        return find(m, r, ah);
    case 0x50:
        set_psp(m, r->bx);
        return DOS21_DONE;
    case 0x51:
    case 0x62:
        r->bx = cur_psp(m);
        return DOS21_DONE;
    case 0x52:
        /* (ES:BX with BX 26h where the table's place allows, as MS-DOS's: programs read its fields from ES) */
        r->es = (unsigned)((m->lay.lol - 0x26) >> 4), r->bx = (unsigned)(m->lay.lol - ((m->lay.lol - 0x26) & ~0xFUL));
        return DOS21_DONE;
    case 0x54:
        set_al(r, m->verify);
        return DOS21_DONE;
    case 0x5D:
        if (al == 0x06) {                       /* the swappable data area, all of it always */
            r->ds = (unsigned)(m->lay.sda >> 4), r->si = (unsigned)(m->lay.sda & 0xF);
            r->cx = DOS_SDA_SIZE, r->dx = DOS_SDA_SIZE;
            return ok(r);
        }
        break;
    case 0x60:
        if (str_in(m, r->ds, r->si, path2, sizeof path2) != 0)
            return err(m, r, 0x03);
        if (dev_name(m, path2) && !strchr(path2, '\\') && !strchr(path2, '/') && !strchr(path2, ':')) {
            unsigned k, b;                      /* (a device's bare name: "C:/NUL", as MS-DOS 7.1 gives it) */

            path[0] = (char)('A' + m->cds.current), path[1] = ':', path[2] = '/';
            for (k = 0, b = 3; path2[k] && path2[k] != '.' && b < 12; k++)
                path[b++] = (char)dos_upper(m->cp, (unsigned char)path2[k]);
            path[b] = 0;
        } else if ((e = dos_truename(&m->cds, m->cp, path2, path, sizeof path)) != 0)
            return err(m, r, (unsigned)e);
        str_out(m, r->es, r->di, path);
        return ok(r);
    case 0x68:
    case 0x6A:
        if (dos_entry(&m->files, cur_psp(m), r->bx) < 0)
            return err(m, r, 0x06);
        for (d = 0; d < DOS_DRIVES; d++)        /* (writes go through: the volume's own buffers flushed) */
            if (m->vol[d])
                fsv_flush(m->vol[d]);
        return ok(r);
    case 0x69:
        if (al == 0x00)
            return serial(m, r);
        if (al == 0x01)
            return set_serial(m, r);
        break;
    case 0x6C:
        if (al == 0)
            return ext_open(m, r);
        break;
    case 0x73:
        if (al == 0x03)
            return free32(m, r);
        if (al == 0x05)
            return abs_read(m, r);
        if (al == 0x02)
            return ext_dpb(m, r);
        break;
    case 0x56:
        e = resolve(m, r->ds, r->dx, &v, &drive, path);
        if (!e && (e = resolve(m, r->es, r->di, &v2, &drive2, path2)) == 0 && drive != drive2)
            e = 0x11;                           /* (not the same device) */
        if (!e)
            e = no_file(v, path, fs_err(fsv_rename(v, path, path2), 0x02));
        if (!e)
            dos_change((unsigned)drive, path2);     /* (N6g.6b: where it went; where it was, below) */
        return changed(m, r, e, drive, path);
    case 0x57:
        if (al == 0) {
            int i = dos_entry(&m->files, cur_psp(m), r->bx);
            unsigned long en;

            if (i < 0)
                return err(m, r, 0x06);
            en = m->files.table + 6 + (unsigned long)i * DOS_SFT_SIZE;
            r->cx = rd16(m, en + 0x0D), r->dx = rd16(m, en + 0x0F);
            return ok(r);
        }
        if (al == 1) {                          /* the file's written date (DX) and time (CX), as MS-DOS sets them:
                                                   the SFT's, its flags' "date/time set" (bit 14) and "written" (bit 6
                                                   clear: the close brings the entry up to date), and the entry's from
                                                   its next write-back on, until a write after it (fsv_file_settime;
                                                   MS-DOS 7.1's close then the clock's: DOSDIFF 7); a read-only handle
                                                   may (Desktop's Files, G4: DJGPP's utime) */
            int i = dos_entry(&m->files, cur_psp(m), r->bx);
            unsigned long en;

            if (i < 0)
                return err(m, r, 0x06);
            if (m->files.k[i].cd)
                return err(m, r, 0x05);         /* (a CD's file: nothing of it can change) */
            en = m->files.table + 6 + (unsigned long)i * DOS_SFT_SIZE;
            wr16(m, en + 0x0D, r->cx & 0xFFFF);
            wr16(m, en + 0x0F, r->dx & 0xFFFF);
            if (!m->files.k[i].dev && m->files.k[i].f.n) {
                wr16(m, en + 0x05, (rd16(m, en + 0x05) | 0x4000) & ~0x0040u);
                fsv_file_settime(&m->files.k[i].f, (unsigned short)r->dx, (unsigned short)r->cx);
            }
            return ok(r);
        }
        if (al >= 4 && al <= 7) {               /* (MS-DOS 7's) a file's last-access date (04h; FAT keeps no time:
                                                   CX 0) and its creation date, time and 10 ms (06h: SI), its entry's
                                                   (fsv_file_dates); a device's, a CD's or one deleted while open, with
                                                   no entry: the SFT's written date (and time). 05h and 07h set them:
                                                   taken, the dates kept as they are, as 7143h's BL=5 and 7 take theirs
                                                   (a CD's refused, as 5701h's is). DJGPP's utime gives 05h after its
                                                   5701h when long names are on, and fails if 05h does, the date set
                                                   all the same: Desktop's Files, G4, "Its date couldn't be changed"
                                                   natively, its folder listed again at each try (gate10, 2026-12-17:
                                                   05h unanswered). */
            int i = dos_entry(&m->files, cur_psp(m), r->bx);
            struct dos_sft_k *k;
            struct fat_dates dt;
            unsigned long en;

            if (i < 0)
                return err(m, r, 0x06);
            k = &m->files.k[i];
            if (al == 5 && !k->cd && !k->dev && k->f.n && k->f.n->dir != FAT_NO_ENTRY) {
                unsigned short d5 = (unsigned short)r->dx;      /* (2026-12-19: kept, as MS-DOS 7.1 keeps it, through
                                                   the close and writes after it: DOSDIFF, fsv_file_access) */
                return fsv_file_access(&k->f, 1, &d5) != 0 ? err(m, r, 0x05) : ok(r);
            }
            if (al == 5 || al == 7)
                return k->cd ? err(m, r, 0x05) : ok(r);
            if (k->cd || k->dev || !k->f.n || k->f.n->dir == FAT_NO_ENTRY) {
                en = m->files.table + 6 + (unsigned long)i * DOS_SFT_SIZE;
                dt.adate = dt.cdate = (unsigned short)rd16(m, en + 0x0F);
                dt.ctime = (unsigned short)rd16(m, en + 0x0D);
                dt.ctime_10ms = 0;
            } else if ((e = fs_err(fsv_file_dates(&k->f, &dt), 0x06)) != 0) {
                return err(m, r, (unsigned)e);
            } else {
                unsigned short d4;                      /* (a date 5705h set, before its write-back: that one) */
                if (fsv_file_access(&k->f, 0, &d4) == 0)
                    dt.adate = d4;
            }
            if (al == 4) {
                r->cx = 0, r->dx = dt.adate;
            } else {
                r->cx = dt.ctime, r->dx = dt.cdate;
                r->si = dt.ctime_10ms;
            }
            return ok(r);
        }
        break;
    case 0x58:
        switch (al) {
        case 0x00:
            r->ax = m->mcb.strategy;
            return ok(r);
        case 0x01:
            return done(m, r, dos_mem_strategy(&m->mcb, r->bx & 0xFF));
        case 0x02:
            set_al(r, (unsigned)m->mcb.linked);
            return ok(r);
        case 0x03:
            return done(m, r, dos_mem_link(&m->mcb, r->bx != 0));
        }
        break;
    case 0x59: {
        unsigned c = m->last_error;

        /* class, action and locus as MS-DOS 7.1 gives them (DOSDIFF: 01h, 02h, 03h, 05h, 06h, 09h, 0Ch, 10h,
           12h, 50h); 04h, 08h and 20h as RBIL's tables have them, to check; anything else 07h, 04h, 01h */
        unsigned cls = 7, act = 4, loc = 1;

        if (c == 2 || c == 3 || c == 0x12)
            cls = 8, act = 3, loc = 2;
        else if (c == 5 || c == 0x10)
            cls = 3, act = 3, loc = 2;
        else if (c == 0x50)
            cls = 0x0C, act = 3, loc = 2;
        else if (c == 9)
            loc = 5;
        else if (c == 4 || c == 8)
            cls = 1, act = 4, loc = c == 8 ? 5 : 1;
        else if (c == 0x20)
            cls = 0x0A, act = 2, loc = 2;
        r->ax = c;
        r->bx = cls << 8 | act;
        r->cx = (r->cx & 0x00FF) | loc << 8;
        return DOS21_DONE;
    }
    case 0x5E:
        if (al == 0) {                          /* the machine's name: none (CH 0), fifteen blanks */
            unsigned k;

            for (k = 0; k < 15; k++)
                wr8(m, lin(r->ds, r->dx) + k, ' ');
            wr8(m, lin(r->ds, r->dx) + 15, 0);
            r->cx = 0;
            return ok(r);
        }
        return err(m, r, 0x01);
    case 0x5F:                                  /* redirections: no network, as MS-DOS 7.1 without one says */
        return err(m, r, 0x01);
    case 0x65:
        return nls(m, r, al);
    case 0x63:
        if (al == 0) {
            r->ds = (unsigned)(m->lay.misc >> 4), r->si = (unsigned)(m->lay.misc & 0xF);
            set_al(r, 0);
            return ok(r);
        }
        break;
    case 0x66:
        if (al == 1) {
            r->bx = (unsigned)m->cp, r->dx = (unsigned)m->cp;
            return ok(r);
        }
        break;
    case 0x71:                                  /* (long names: MS-DOS 7.1 with no Windows refuses them all) */
        return lfn(m, r, al);
    }
    m->unanswered++;
    if (ah >= 0x2F) {                           /* (MS-DOS 7.1's way with a function it hasn't got: to check) */
        r->ax = 0x0001;
        r->flags |= CF;
    } else {
        set_al(r, 0);
    }
    return DOS21_UNANSWERED;
}

int dos21(struct dos_m *m, struct dos_regs86 *r)
{
    struct dos_regs86 in = *r;
    int res = dos21_call(m, r);

    if (res == DOS21_CTRLC || res == DOS21_GONE)
        *r = in;                                /* (as it came: INT 23h's, and the call made again after it) */
    return res;
}

int dos_ctrl_c_end(struct dos_m *m, struct dos_regs86 *r)
{
    return end_program(m, r, 0, 1);
}
