/* SETUP.EXE: GLOS's installer, from plain DOS (MS-DOS 7.1, Windows 98's DOS mode, FreeDOS) or GLOS's own media,
 * in GLOS's look (docs/v1/setup.md; the owner's choices, 2026-12-03). Open Watcom, real mode, large model, 386+.
 *
 *   SETUP [/LOG]        /LOG: each screen and step said on COM1 ("HX-SETUP ...", for Loop A)
 *
 * Its first part (S1, S2, S3's own side): GLOS beside DOS on a drive (GLOS's files in X:\GLOS, its loader
 * GLOSLDR.SYS in X:\, the volume's boot sector kept as X:\GLOS\BOOTSECT.DOS and GLOS's boot code put in its place:
 * GLOS's start-up menu then offers GLOS and DOS, DISK n INSTALL p's way), and an installed GLOS updated (its
 * GLOS.CFG, keys and name kept). It asks for the PC's name, the start-up menu's choice and wait, and a password
 * (KEYS\PASSWD: PBKDF2-HMAC-SHA256, GLOS's SSH server checks it); KEYS\SEED.BIN gets 32 bytes of the typing's
 * timing for the host key GLOS makes at its first start. Nothing is written before the last question.
 *
 * S4: in a disk's free space (a partition of GLOS's own, the others as they are) or on a whole disk (erased), as
 * DISK n INSTALL /FREE and /ERASE lay them out: GLOS's mbr.c and fatfmt.c, built 16-bit, by the BIOS's calls (the
 * new volume is DOS's only after a restart: setup/fatnew.c writes the files into it). The disk's first sector's
 * code changes last, so a stop part-way leaves the PC starting as it did. */
#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dosio.h"
#include "sha256.h"
#include "tui.h"
#include "disk.h"
#include "fatnew.h"
#include "fields.h"

#define ITERATIONS 10000UL              /* (GLOS's SSH server takes 1000 to 1000000; the time on a real 486 unmeasured) */

static char src[128];                   /* GLOS's files: the folder that has GLOSK.BIN and GLOSLDR.SYS */
static char cfg[4096];                  /* GLOS.CFG's text as it is to be written */
static char msg[1024];                  /* (every write to it bounded: snprintf) */
static struct sha256 seed;              /* the typing's timing, hashed as it comes (KEYS\SEED.BIN) */

/* ---- the seed: the PIT's counter at each key, the RTC and the BIOS's tick count */

static void stir(void)
{
    unsigned char b[8];
    unsigned long t = *(unsigned long __far *)MK_FP(0x40, 0x6C);

    outp(0x43, 0x00);                           /* (channel 0's count latched) */
    b[0] = (unsigned char)inp(0x40), b[1] = (unsigned char)inp(0x40);
    outp(0x70, 0x00), b[2] = (unsigned char)inp(0x71);
    outp(0x70, 0x02), b[3] = (unsigned char)inp(0x71);
    b[4] = (unsigned char)t, b[5] = (unsigned char)(t >> 8), b[6] = (unsigned char)(t >> 16), b[7] = (unsigned char)(t >> 24);
    sha256_add(&seed, b, sizeof b);
}

/* ---- GLOS.CFG: a key's value set in its section (the section made where it isn't) */

static int same(const char *a, const char *b, unsigned n)
{
    for (; n; n--, a++, b++)
        if ((*a | 32) != (*b | 32))
            return 0;
    return 1;
}

/* Drive k's own \GLOS is where GLOS's files come from: never an install to update, nor a drive to install on (its
   files would be copied onto themselves). A USB stick DOS sees through the BIOS is a fixed drive, its \GLOS
   GLOS.CFG and all: the nc6000, 2026-12-04, SETUP run from bench H's stick offered "Update GLOS on drive D:", the
   stick itself, as its first choice. */
static int src_is(int k)
{
    char p[8];

    snprintf(p, sizeof p, "%c:\\GLOS", 'A' + k - 1);
    return strlen(src) == strlen(p) && same(src, p, (unsigned)strlen(p));
}

static void cfg_set(const char *section, const char *key, const char *value)
{
    char line[96];
    char *p = cfg, *sec = 0, *end;
    unsigned sl = (unsigned)strlen(section), kl = (unsigned)strlen(key);

    snprintf(line, sizeof line, "%s = %s\r\n", key, value);
    for (p = cfg; *p; p = end) {                /* (the section's header) */
        end = strchr(p, '\n');
        end = end ? end + 1 : p + strlen(p);
        if (*p == '[' && same(p + 1, section, sl) && p[1 + sl] == ']') {
            sec = end;
            break;
        }
    }
    if (!sec) {
        if (strlen(cfg) + sl + strlen(line) + 8 >= sizeof cfg)
            return;
        if (*cfg && cfg[strlen(cfg) - 1] != '\n')
            strcat(cfg, "\r\n");
        sprintf(cfg + strlen(cfg), "\r\n[%s]\r\n%s", section, line);
        return;
    }
    for (p = sec; *p && *p != '['; p = end) {    /* (the key in it) */
        char *q = p;

        end = strchr(p, '\n');
        end = end ? end + 1 : p + strlen(p);
        while (*q == ' ' || *q == '\t')
            q++;
        if (same(q, key, kl) && (q[kl] == ' ' || q[kl] == '=' || q[kl] == '\t')) {
            if (strlen(cfg) - (end - p) + strlen(line) >= sizeof cfg)
                return;
            memmove(p + strlen(line), end, strlen(end) + 1);
            memcpy(p, line, strlen(line));
            return;
        }
    }
    if (strlen(cfg) + strlen(line) >= sizeof cfg)
        return;
    memmove(sec + strlen(line), sec, strlen(sec) + 1);     /* (first in its section) */
    memcpy(sec, line, strlen(line));
}

static int cfg_get(const char *section, const char *key, char *out, unsigned room)
{
    char *p, *end, *sec = 0;
    unsigned sl = (unsigned)strlen(section), kl = (unsigned)strlen(key), n;

    for (p = cfg; *p; p = end) {
        end = strchr(p, '\n');
        end = end ? end + 1 : p + strlen(p);
        if (*p == '[')
            sec = same(p + 1, section, sl) && p[1 + sl] == ']' ? end : 0;
        else if (sec) {
            char *q = p;

            while (*q == ' ' || *q == '\t')
                q++;
            if (same(q, key, kl) && (q[kl] == ' ' || q[kl] == '=')) {
                q = strchr(q, '=');
                if (!q)
                    continue;
                for (q++; *q == ' '; q++)
                    ;
                for (n = 0; q[n] && q[n] != '\r' && q[n] != '\n' && n + 1 < room; n++)
                    out[n] = q[n];
                out[n] = 0;
                return 0;
            }
        }
    }
    return -1;
}

/* ---- where GLOS's files are */

static int has_glos(const char *dir)
{
    char p[160];

    /* (No GLOS.EXE since hosted mode's end, #67, 2026-12-11: GLOS starts the PC itself, its loader GLOSLDR.SYS.) */
    snprintf(p, sizeof p, "%s\\GLOSK.BIN", dir);
    if (!dos_exists(p))
        return 0;
    snprintf(p, sizeof p, "%s\\GLOSLDR.SYS", dir);
    return dos_exists(p);
}

static int find_source(const char *argv0)
{
    char *b;

    strncpy(src, argv0, sizeof src - 8);
    src[sizeof src - 8] = 0;
    b = strrchr(src, '\\');
    if (!b)
        return -1;
    *b = 0;
    if (has_glos(src))
        return 0;
    strcat(src, "\\GLOS");
    return has_glos(src) ? 0 : -1;
}

/* (S5) Under GLOS, as SETUP.BAT did: GLOS's boot CD's \GLOS where a drive has GLOSCD.ID in its root (DISK's
   /FROM:), else the GLOS running, its COMMAND.COM's folder (the floppy's or the stick's A:\GLOS: no GLOS.EXE there,
   and GLOSLDR.SYS in the root; DISK takes the running GLOS's own). 0, or -1. */
static int from_cd;
static int under_glos(void);

static int glos_source(void)
{
    char p[160], *b, *comspec = getenv("COMSPEC");
    int d;

    for (d = 'C'; d <= 'Z'; d++) {
        snprintf(p, sizeof p, "%c:\\GLOSCD.ID", d);
        if (dos_exists(p)) {
            snprintf(src, sizeof src, "%c:\\GLOS", d);
            snprintf(p, sizeof p, "%s\\GLOSK.BIN", src);
            if (dos_exists(p)) {
                from_cd = 1;
                return 0;
            }
        }
    }
    if (!comspec || strlen(comspec) >= sizeof src)
        return -1;
    strcpy(src, comspec);
    if (!(b = strrchr(src, '\\')))
        return -1;
    *b = 0;
    snprintf(p, sizeof p, "%s\\GLOSK.BIN", src);
    return dos_exists(p) ? 0 : -1;
}

/* What isn't copied as it is: GLOS.CFG (written from cfg), a medium's host key, password and seed (each PC its
   own: the owner, 2026-12-03), and an update's keys. */
static int updating;

static int skip(const char *rel)
{
    if (!strcmp(rel, "GLOS.CFG") || !strcmp(rel, "KEYS\\HOSTKEY") || !strcmp(rel, "KEYS\\HOSTKEY.PUB")
        || !strcmp(rel, "KEYS\\PASSWD") || !strcmp(rel, "KEYS\\SEED.BIN") || !strcmp(rel, "BOOTSECT.DOS"))
        return 1;
    return updating && !strncmp(rel, "KEYS", 4) && (rel[4] == 0 || rel[4] == '\\');
}

/* ---- the screens */

static unsigned long total_bytes;

static void copy_tick(unsigned long done, const char *rel)
{
    char line[64];

    snprintf(line, sizeof line, "%-48.48s %3lu%%", rel, total_bytes ? done * 100UL / total_bytes : 100UL);
    tui_progress(done, total_bytes, line);
}

static void hash_tick(unsigned long done)
{
    tui_progress(done, ITERATIONS, "");
}

static void hex(char *out, const unsigned char *b, unsigned n)
{
    static const char d[] = "0123456789abcdef";
    unsigned i;

    for (i = 0; i < n; i++)
        out[2 * i] = d[b[i] >> 4], out[2 * i + 1] = d[b[i] & 15];
    out[2 * n] = 0;
}

static char name[16], password[64];          /* ([net] hostname: 15 at most) */
static int start_glos = 1, wait_secs = 5;
static int shell_way;                           /* [boot] shell: 0 desktop (GLOS's default), 1 dashboard, 2 console */
static const char *const shell_words[] = { "desktop", "dashboard", "console" };

/* (parity plan V5) checked as SET checks [net] hostname: setup/fields.c, sdk/config's cfg_check */
static int ask_name(void)
{
    if (tui_ask("The PC's name", "The name this PC answers to on the network (name.local). Letters, digits and "
                "hyphens.", "Name: ", name, sizeof name, 0, field_name) != 0)
        return -1;
    stir();
    return 0;
}

static int ask_start(void)
{
    static const char *const how[] = { "GLOS", "DOS (or Windows)" };
    static const char *const waits[] = { "3 seconds", "5 seconds", "10 seconds", "30 seconds" };
    static const int secs[] = { 3, 5, 10, 30 };
    static const char *const shells[] = { "The desktop", "The games dashboard (the desktop a step away)",
                                          "The text console (no desktop)" };   /* ([boot] shell: the dashboard plan's
                                                   section 4; GLOS's default the desktop, as a fresh install's) */
    int c, w;

    c = tui_choose("Starting the PC", "GLOS's start-up menu appears when the PC starts. Which should it start if "
                   "nobody presses a key?", how, 2, start_glos ? 0 : 1, 0);
    if (c < 0)
        return -1;
    stir();
    start_glos = c == 0;
    w = tui_choose("Starting the PC", "How long should the menu wait for a key?", waits, 4, 1, 0);
    if (w < 0)
        return -1;
    stir();
    wait_secs = secs[w];
    w = tui_choose("Starting the PC", "What should GLOS show when it starts? (The Control Panel's Start-up page "
                   "changes it later.)", shells, 3, (unsigned)shell_way, 0);
    if (w < 0)
        return -1;
    stir();
    shell_way = w;
    return 0;
}

static int ask_password(void)
{
    char again[64];

    for (;;) {
        password[0] = 0, again[0] = 0;
        if (tui_ask("A password", "The password for logging in to this PC over the network (SSH, as the user "
                    "glos). At least 6 characters.", "Password: ", password, sizeof password, 1, field_password) != 0)
            return -1;
        stir();
        if (tui_ask("A password", "The same password again, to be sure of it.", "Again:    ", again, sizeof again,
                    1, 0) != 0)
            return -1;
        stir();
        if (!strcmp(password, again))
            return 0;
        tui_say("A password", "The two were not the same. Please type it again.", 1);
    }
}

/* A fixed FAT drive to install on: its number, or -1. */
static int ask_drive(unsigned long need_kb)
{
    static char lines[24][64];
    static const char *items[24];
    static int nums[24];
    struct drive d;
    unsigned n = 0, at = 0;
    unsigned long off = 0;
    int k, boot = dos_boot_drive(), c;

    for (k = 3; k <= 26 && n < 24; k++) {
        if (dos_drive(k, &d) != 0 || !d.fixed)
            continue;
        snprintf(lines[n], sizeof lines[n], "%c:  %lu MB free of %lu MB%s", 'A' + k - 1, d.free_kb / 1024, d.total_kb / 1024,
                src_is(k) ? "  (GLOS's files come from here)" : !d.fat ? "  (not FAT)" : !d.primary ? "  (can't start a PC)"
                : d.free_kb < need_kb ? "  (too full)" : !d.active ? "  (not the active partition)" : "");
        if (src_is(k) || !d.fat || !d.primary || d.free_kb < need_kb)
            off |= 1UL << n;
        if (k == boot)
            at = n;
        items[n] = lines[n], nums[n] = k, n++;
    }
    if (!n) {
        tui_say("No hard disk", "DOS has no hard disk drive here to put GLOS on.", 1);
        return -1;
    }
    snprintf(msg, sizeof msg, "GLOS goes into a folder GLOS on the drive (%lu MB). Its start-up menu appears when the PC starts "
            "from that drive: a primary partition of the first disk, the active one as a rule (the one DOS started "
            "from).", (need_kb + 1023) / 1024);
    c = tui_choose("Which drive?", msg, items, n, at, off);
    return c < 0 ? -1 : nums[c];
}

/* GLOS's boot code on drive n's volume, its own sector kept as X:\GLOS\BOOTSECT.DOS: 0, or -1 (msg). */
static int make_bootable(int n)
{
    static unsigned char s[512], keep[512];
    char path[64];
    unsigned i, backup;
    int fat;

    if (dos_sectors(n, 0, 1, s, 0) != 0 || s[510] != 0x55 || s[511] != 0xAA) {
        snprintf(msg, sizeof msg, "Drive %c:'s first sector could not be read.", 'A' + n - 1);
        return -1;
    }
    for (i = 0; i + 11 <= 510 && memcmp(s + i, "GLOSLDR SYS", 11); i++)
        ;
    if (i + 11 <= 510)
        return 0;                               /* (GLOS's boot code already: an update, or a second run) */
    fat = s[0x16] == 0 && s[0x17] == 0 ? 32 : !memcmp(s + 0x36, "FAT12", 5) ? 12 : 16;
    memcpy(keep, s, 512);
    snprintf(path, sizeof path, "%c:\\GLOS\\BOOTSECT.DOS", 'A' + n - 1);
    if (dos_write_file(path, keep, 512) != 0) {
        snprintf(msg, sizeof msg, "%s could not be written.", path);
        return -1;
    }
    fat_boot(s, fat);                           /* (fatfmt.c's: the parameters kept, GLOS's code after them) */
    for (i = 0; i + 11 <= 510 && memcmp(s + i, "KERNEL  SYS", 11); i++)
        ;
    if (i + 11 > 510) {
        snprintf(msg, sizeof msg, "GLOS Setup's boot code has no loader's name in it: nothing was written.");
        return -1;
    }
    memcpy(s + i, "GLOSLDR SYS", 11);           /* (fdboot.S's code loads the name it carries: DISK's way) */
    if (dos_sectors(n, 0, 1, s, 1) != 0) {
        snprintf(msg, sizeof msg, "Drive %c:'s first sector could not be written: nothing of DOS's was changed.", 'A' + n - 1);
        return -1;
    }
    backup = fat == 32 ? (unsigned)(keep[0x32] | keep[0x33] << 8) : 0;
    if (backup && backup < (unsigned)(keep[0x0E] | keep[0x0F] << 8) && dos_sectors(n, backup, 1, s, 1) != 0) {
        snprintf(msg, sizeof msg, "Drive %c:'s copy of its first sector could not be written.", 'A' + n - 1);
        return -1;
    }
    tui_serial("HX-SETUP step=boot written");
    return 0;
}

/* ---- where the files go: a DOS drive (beside DOS, an update), or a new volume (fatnew.c) */

static char droot[4];                   /* a DOS drive's root, "C:\"; empty: the new volume */

static int t_mkdir(const char *rel)
{
    char p[160];

    if (!droot[0])
        return fn_mkdir(rel) == 0 ? 0 : (snprintf(msg, sizeof msg, "%s", fn_why), -1);
    snprintf(p, sizeof p, "%s%s", droot, rel);
    if (dos_mkdirs(p) != 0) {
        snprintf(msg, sizeof msg, "The folder %s could not be made.", p);
        return -1;
    }
    return 0;
}

static unsigned long done_bytes;

static void byte_tick(unsigned long n)
{
    done_bytes += n;
    tui_progress(done_bytes, total_bytes, 0);
}

static int t_file(const char *rel, const char *from, unsigned attr)
{
    char p[160];

    if (!droot[0])
        return fn_file(rel, from, attr, byte_tick) == 0 ? 0 : (snprintf(msg, sizeof msg, "%s", fn_why), -1);
    snprintf(p, sizeof p, "%s%s", droot, rel);
    if (dos_copy(from, p) != 0) {
        snprintf(msg, sizeof msg, "%s could not be copied to %s (the disk full, or the file read-only?).", from, p);
        return -1;
    }
    return 0;
}

static int t_data(const char *rel, const void *buf, unsigned n)
{
    char p[160];

    if (!droot[0])
        return fn_data(rel, buf, n) == 0 ? 0 : (snprintf(msg, sizeof msg, "%s", fn_why), -1);
    snprintf(p, sizeof p, "%s%s", droot, rel);
    if (dos_write_file(p, buf, n) != 0) {
        snprintf(msg, sizeof msg, "%s could not be written.", p);
        return -1;
    }
    return 0;
}

static int one_item(const char *path, const char *rel, unsigned long size, void *ctx)
{
    char to[160], line[64];
    unsigned long before = done_bytes;

    (void)ctx;
    snprintf(to, sizeof to, "GLOS\\%s", rel);
    if (size == 0xFFFFFFFFUL)
        return t_mkdir(to);
    snprintf(line, sizeof line, "%-48.48s %3lu%%", rel, total_bytes ? done_bytes * 100UL / total_bytes : 100UL);
    tui_progress(done_bytes, total_bytes, line);
    if (t_file(to, path, 0x20) != 0)
        return -1;
    done_bytes = before + size;
    return 0;
}

/* GLOS's files, GLOS.CFG, the password and the seed (a new install), where the targets above put them */
/* KEYS\PASSWD's line (CR LF ended) and SEED.BIN's 32 bytes: the password's hash, its salt from the seed so far
   (GLOS's SSH server's format); then the seed, with the derived key (never the password itself). The password
   and the key are wiped. */
static void make_keys(char *line, unsigned room, unsigned char sd[32])
{
    unsigned char salt[16], dk[32];

    tui_progress_begin("The password", "Making the password's hash (a few seconds):");
    stir();
    {
        struct sha256 c = seed;

        sha256_add(&c, "salt", 4);
        sha256_end(&c, dk);
        memcpy(salt, dk, 16);
    }
    pbkdf2_sha256((const unsigned char *)password, (unsigned)strlen(password), salt, 16, ITERATIONS, dk, hash_tick);
    memset(password, 0, sizeof password);
    snprintf(line, room, "glos:pbkdf2-sha256:%lu:", ITERATIONS);
    hex(line + strlen(line), salt, 16);
    strcat(line, ":");
    hex(line + strlen(line), dk, 32);
    strcat(line, "\r\n");
    stir();
    sha256_add(&seed, dk, 32);
    sha256_end(&seed, sd);
    memset(dk, 0, sizeof dk);
}

static int put_files(int update, const unsigned char *keep_mbr, int disk_no)
{
    char path[64], line[200];
    unsigned files;
    unsigned char sd[32];

    updating = update;
    dos_tree_size(src, &total_bytes, &files, skip);
    done_bytes = 0;
    tui_progress_begin("Copying", update ? "GLOS's files over the ones there:" : "GLOS's files into its folder:");
    tui_serial("HX-SETUP step=copy");
    if (t_mkdir("GLOS") != 0 || dos_walk(src, skip, one_item, 0) != 0)
        return -1;
    /* the loader in the root, which GLOS's boot code loads (an update: the one there replaced, where there is one) */
    snprintf(line, sizeof line, "%s\\GLOSLDR.SYS", src);
    snprintf(path, sizeof path, "%sGLOSLDR.SYS", droot);
    if ((!update || dos_exists(path)) && t_file("GLOSLDR.SYS", line, 0x27) != 0)
        return -1;
    if (update)
        return 0;
    if (keep_mbr) {                             /* (the disk's first sector as it was: DD IF=it OF=DISKn COUNT=1 /Y) */
        snprintf(path, sizeof path, "GLOS\\DISK%d.MBR", disk_no);
        if (t_data(path, keep_mbr, 512) != 0)
            return -1;
    }
    cfg_set("net", "hostname", name);
    cfg_set("boot", "default", start_glos ? "glos" : "dos");
    snprintf(line, sizeof line, "%d", wait_secs);
    cfg_set("boot", "timeout", line);
    if (shell_way || cfg_get("boot", "shell", line, sizeof line) == 0)     /* (the default left unwritten, unless
                                                   the medium's file says otherwise) */
        cfg_set("boot", "shell", shell_words[shell_way]);
    if (t_data("GLOS\\GLOS.CFG", cfg, (unsigned)strlen(cfg)) != 0)
        return -1;
    make_keys(line, sizeof line, sd);
    if (t_mkdir("GLOS\\KEYS") != 0)
        return -1;
    if (t_data("GLOS\\KEYS\\PASSWD", line, (unsigned)strlen(line)) != 0)
        return -1;
    memset(line, 0, sizeof line);
    if (t_data("GLOS\\KEYS\\SEED.BIN", sd, 32) != 0)
        return -1;
    memset(sd, 0, sizeof sd);
    tui_serial("HX-SETUP step=keys");
    return 0;
}

static int install(int n, int update)
{
    if (src_is(n)) {                            /* (the menus never offer it: this is the last word) */
        snprintf(msg, sizeof msg, "GLOS's files come from %s: they can't be copied onto themselves.", src);
        return -1;
    }
    sprintf(droot, "%c:\\", 'A' + n - 1);
    if (put_files(update, 0, 0) != 0)
        return -1;
    if (!update && make_bootable(n) != 0)
        return -1;
    tui_serial("HX-SETUP step=done");
    return 0;
}

/* ---- a disk's free space, or a whole disk */

static struct disk_plan {
    struct bdisk b;
    unsigned char first[512];           /* the disk's first sector as it is */
    unsigned char plan[512];            /* ... as it is to be (the table with GLOS's partition) */
    struct mbr_part made;
    unsigned slot;                      /* GLOS's partition's entry (0-3) */
    int nparts;                         /* the partitions there are */
} D;

/* the volume serials of DOS's fixed drives, to tell a disk DOS's drives are on */
static unsigned long dos_serials[24];
static char dos_letters[24];
static int ndos;

static void read_dos_serials(void)
{
    static unsigned char s[512];
    struct drive d;
    int k;

    for (ndos = 0, k = 3; k <= 26 && ndos < 24; k++)
        if (dos_drive(k, &d) == 0 && d.fixed && d.fat && dos_sectors(k, 0, 1, s, 0) == 0) {
            dos_serials[ndos] = *(unsigned long *)(s + (d.fat == 32 ? 0x43 : 0x27));
            dos_letters[ndos++] = (char)('A' + k - 1);
        }
}

/* a DOS drive on disk b (a FAT volume there, primary or logical, with a DOS drive's serial): its letter, or 0 */
static char dos_drive_on(const struct bdisk *b, const unsigned char *first)
{
    static unsigned char s[512], e[512];
    struct mbr_part part[4];
    unsigned long ext = 0, at;
    int i, k, n, links;

    if (mbr_parse(first, part) < 0)
        return 0;
    for (i = 0; i < 4; i++) {
        if (part[i].type == 0x05 || part[i].type == 0x0F) {
            ext = part[i].start;
            continue;
        }
        if (!mbr_is_fat(part[i].type) || bios_io(b, part[i].start, 1, s, 0) != 0)
            continue;
        for (k = 0; k < ndos; k++)
            if (*(unsigned long *)(s + 0x27) == dos_serials[k] || *(unsigned long *)(s + 0x43) == dos_serials[k])
                return dos_letters[k];
    }
    for (at = ext, links = 0; ext && at && links < 32; links++) {       /* (the logical drives' chain) */
        struct mbr_part l[4];

        if (bios_io(b, at, 1, e, 0) != 0 || mbr_parse(e, l) < 0)
            break;
        if (mbr_is_fat(l[0].type) && bios_io(b, at + l[0].start, 1, s, 0) == 0)
            for (k = 0; k < ndos; k++)
                if (*(unsigned long *)(s + 0x27) == dos_serials[k] || *(unsigned long *)(s + 0x43) == dos_serials[k])
                    return dos_letters[k];
        n = l[1].type == 0x05 || l[1].type == 0x0F;
        at = n ? ext + l[1].start : 0;
    }
    return 0;
}

/* The disk to install on (erase: the whole of it), D filled in: 0, or -1 (Esc). */
static int ask_disk(int erase, unsigned long need_kb)
{
    static char lines[4][72];
    static const char *items[4];
    static struct disk_plan plans[4];
    struct mbr_part part[4];
    unsigned long off = 0;
    unsigned n;
    int count = bios_disks(), c;

    read_dos_serials();
    for (n = 0; n < 4 && (int)n < count; n++) {
        struct disk_plan *P = &plans[n];
        unsigned long mb;
        char on;
        int e;

        memset(P, 0, sizeof *P);
        if (bios_disk(0x80 + n, &P->b) != 0 || bios_io(&P->b, 0, 1, P->first, 0) != 0) {
            snprintf(lines[n], sizeof lines[n], "Disk %u: can't be read", n + 1);
            off |= 1UL << n, items[n] = lines[n];
            continue;
        }
        mb = P->b.sectors / 2048;
        P->nparts = mbr_parse(P->first, part);
        memcpy(P->plan, P->first, 512);
        if (erase) {
            on = dos_drive_on(&P->b, P->first);
            memset(P->plan, 0, 512);
            e = mbr_one(P->plan, P->b.sectors, P->b.heads, P->b.spt, &P->made);
            P->slot = 0;
            if (on)
                snprintf(lines[n], sizeof lines[n], "Disk %u: %lu MB  (DOS's drive %c: is on it: no)", n + 1, mb, on);
            else if (e)
                snprintf(lines[n], sizeof lines[n], "Disk %u: %lu MB  (too small)", n + 1, mb);
            else
                snprintf(lines[n], sizeof lines[n], "Disk %u: %lu MB, %d partition%s: ALL ERASED", n + 1, mb,
                        P->nparts < 0 ? 0 : P->nparts, P->nparts == 1 ? "" : "s");
            if (on || e)
                off |= 1UL << n;
        } else {
            e = mbr_add(P->plan, P->b.sectors, P->b.heads, P->b.spt, &P->made, &P->slot);
            if (e == -1)
                snprintf(lines[n], sizeof lines[n], "Disk %u: %lu MB  (no partition table)", n + 1, mb);
            else if (e == -2)
                snprintf(lines[n], sizeof lines[n], "Disk %u: %lu MB  (its table is full: four partitions)", n + 1, mb);
            else if (e)
                snprintf(lines[n], sizeof lines[n], "Disk %u: %lu MB  (no free stretch of 32 MB)", n + 1, mb);
            else if (P->made.sectors / 2 < need_kb)
                snprintf(lines[n], sizeof lines[n], "Disk %u: %lu MB, %lu MB free  (too little)", n + 1, mb, P->made.sectors / 2048);
            else
                snprintf(lines[n], sizeof lines[n], "Disk %u: %lu MB, %lu MB free beside %d partition%s", n + 1, mb,
                        P->made.sectors / 2048, P->nparts, P->nparts == 1 ? "" : "s");
            if (e || P->made.sectors / 2 < need_kb)
                off |= 1UL << n;
        }
        items[n] = lines[n];
    }
    if (!n) {
        tui_say("No hard disk", "The BIOS has no hard disk here to put GLOS on.", 1);
        return -1;
    }
    c = tui_choose("Which disk?", erase ? "GLOS takes the whole disk: everything on it is erased. A disk DOS's drives "
                   "are on is not offered (start GLOS Setup from GLOS's floppy, USB stick or CD to erase that one)."
                   : "GLOS gets a partition of its own in the disk's largest free stretch. The partitions there and "
                   "what they hold stay as they are; GLOS's start-up menu offers their systems.", items, n, 0, off);
    if (c < 0)
        return -1;
    D = plans[c];
    return 0;
}

static unsigned long fmt_written;

static int fmt_write(void *ctx, unsigned long lba, const unsigned char *buf, unsigned count)
{
    char line[40];

    (void)ctx;
    fmt_written += count;
    if (!(fmt_written & 63)) {
        snprintf(line, sizeof line, "%lu sectors", fmt_written);
        tui_progress(0, 1, line);
    }
    return bios_io(&D.b, D.made.start + lba, count, (void __far *)buf, 1);
}

/* GLOS on D's new partition: the table, the volume, the files, its boot code; the first sector's code last. */
static int install_disk(int erase, int disk_no)
{
    static unsigned char z[512], s[512], back[512];
    struct fat_geo g;
    struct fat_made m;
    unsigned char sd[32];
    unsigned i, any;
    int e;

    tui_progress_begin("Partition", erase ? "The disk's new partition table (all of the disk):"
                       : "The disk's partition table with GLOS's partition:");
    /* the new partition's first sector empty first (an old volume there is not taken for one), then the table */
    memset(z, 0, sizeof z);
    snprintf(msg, sizeof msg, "HX-SETUP disk drive=%02X ext=%d sectors=%lu heads=%u spt=%u start=%lu size=%lu slot=%u", D.b.drive,
            D.b.ext, D.b.sectors, D.b.heads, D.b.spt, D.made.start, D.made.sectors, D.slot);
    tui_serial(msg);
    if ((e = bios_io(&D.b, D.made.start, 1, z, 1)) != 0) {
        snprintf(msg, sizeof msg, "GLOS's partition's first sector could not be written (BIOS error %02Xh).", e);
        return -1;
    }
    if ((e = bios_io(&D.b, 0, 1, D.plan, 1)) != 0 || (e = bios_io(&D.b, 0, 1, back, 0)) != 0) {
        snprintf(msg, sizeof msg, "The disk's first sector could not be written (BIOS error %02Xh).", e);
        return -1;
    }
    if (memcmp(back, D.plan, 512)) {
        snprintf(msg, sizeof msg, "The disk's first sector reads back differently: the table was not written.");
        return -1;
    }
    tui_serial("HX-SETUP step=table");
    /* the volume (fatfmt.c, DOS's cluster sizes), named GLOS, its serial from the seed */
    tui_progress_begin("Formatting", "GLOS's partition made empty (FAT):");
    memset(&g, 0, sizeof g);
    g.sectors = D.made.sectors, g.hidden = D.made.start, g.heads = D.b.heads, g.spt = D.b.spt;
    g.drive = D.b.drive, g.label = "GLOS", g.fat = 0;
    {
        struct sha256 c = seed;

        sha256_add(&c, "serial", 6);
        sha256_end(&c, sd);
        g.serial = *(unsigned long *)sd;
    }
    fmt_written = 0;
    if ((e = fat_format(&g, fmt_write, 0, &m)) != 0) {
        snprintf(msg, sizeof msg, e == -1 ? "The partition is too small or too large for FAT." : "The format's writes failed.");
        return -1;
    }
    tui_serial("HX-SETUP step=format");
    if (fn_begin(&D.b, D.made.start, m.data_start, m.clusters) != 0) {
        snprintf(msg, sizeof msg, "%s", fn_why);
        return -1;
    }
    droot[0] = 0;
    if (put_files(0, erase ? 0 : D.first, disk_no) != 0)
        return -1;
    if (fn_end() != 0) {
        snprintf(msg, sizeof msg, "%s", fn_why);
        return -1;
    }
    tui_serial("HX-SETUP step=files");
    /* the volume's boot code (its loader GLOSLDR.SYS), and FAT32's copy */
    if ((e = bios_io(&D.b, D.made.start, 1, s, 0)) != 0 || fat_boot(s, m.fat) != 0) {
        snprintf(msg, sizeof msg, "GLOS's partition's first sector could not be read (BIOS error %02Xh).", e);
        return -1;
    }
    for (i = 0; i + 11 <= 510 && memcmp(s + i, "KERNEL  SYS", 11); i++)
        ;
    if (i + 11 > 510) {
        snprintf(msg, sizeof msg, "GLOS Setup's boot code has no loader's name in it.");
        return -1;
    }
    memcpy(s + i, "GLOSLDR SYS", 11);
    if ((e = bios_io(&D.b, D.made.start, 1, s, 1)) != 0
        || (m.fat == 32 && (e = bios_io(&D.b, D.made.start + 6, 1, s, 1)) != 0)) {
        snprintf(msg, sizeof msg, "GLOS's partition's first sector could not be written (BIOS error %02Xh).", e);
        return -1;
    }
    /* the disk's first sector's code: GLOS's, which starts GLOS's partition whichever is active (the active one
       stays the other system's: Windows gives its letters by it), GLOS's only if none is */
    memcpy(s, D.plan, 512);
    mbr_boot_part(s, D.slot + 1);
    for (any = 0, i = 0; i < 4; i++)
        any |= s[446 + i * 16 + 4] && s[446 + i * 16] == 0x80;
    if (!any)
        s[446 + D.slot * 16] = 0x80;
    if ((e = bios_io(&D.b, 0, 1, s, 1)) != 0) {
        snprintf(msg, sizeof msg, "The disk's first sector could not be written (BIOS error %02Xh).", e);
        return -1;
    }
    tui_serial("HX-SETUP step=boot written");
    tui_serial("HX-SETUP step=done");
    return 0;
}

/* (S5) Under GLOS (its own floppy, USB stick or CD started it: OS_NAME=GLOS, the native loader's): SETUP writes no
   sector itself. The disk's partition, format, files and boot code are GLOS's DISK command's (DISK n INSTALL), run
   by EXEC of GLOS's COMMAND.COM (/C), whose DOS calls GLOS's DOS makes while SETUP waits (docs/v1/setup.md). The
   password's line and the seed go to DISK in that COMMAND.COM's environment (GLOS_SETUP_PASSWD, GLOS_SETUP_SEED),
   never on a command line, which may be said or logged. */
static int under_glos(void)
{
    const char *o = getenv("OS_NAME");

    return o && !stricmp(o, "GLOS");
}

/* The medium's GLOS.CFG (or GLOS's default, def, where it hasn't the key) has the key so. */
static int cfg_is(const char *section, const char *key, const char *def, const char *value)
{
    char v[24];

    if (cfg_get(section, key, v, sizeof v) != 0)
        snprintf(v, sizeof v, "%s", def);
    return !stricmp(v, value);
}

static int install_by_disk(int erase, int disk_no)
{
    static char env_pw[240], env_seed[96], cmd[128], *envp[64];
    char line[200], hs[72], *comspec = getenv("COMSPEC");
    unsigned char sd[32];
    unsigned n = 0, i;
    int rc, sets_default, sets_timeout;

    if (!comspec || !comspec[0]) {
        snprintf(msg, sizeof msg, "COMSPEC isn't set: GLOS's COMMAND.COM can't be found.");
        return -1;
    }
    snprintf(line, sizeof line, "%d", wait_secs);      /* (the shell only when it isn't the default, and then room on
                                                   DOS's short line made by leaving out what the medium's GLOS.CFG,
                                                   which DISK copies, has already) */
    sets_default = !shell_way || !cfg_is("boot", "default", "glos", start_glos ? "glos" : "dos");
    sets_timeout = !shell_way || !cfg_is("boot", "timeout", "5", line);
    snprintf(cmd, sizeof cmd, "DISK %d INSTALL %s%s%s /SET:net.hostname=%s%s%s%s%s%s%s /Y", disk_no,
             erase ? "/ERASE" : "/FREE", from_cd ? " /FROM:" : "", from_cd ? src : "", name,
             sets_default ? " /SET:boot.default=" : "", sets_default ? (start_glos ? "glos" : "dos") : "",
             sets_timeout ? " /SET:boot.timeout=" : "", sets_timeout ? line : "",
             shell_way ? " /SET:boot.shell=" : "", shell_way ? shell_words[shell_way] : "");
    if (strlen(cmd) > 120) {                    /* (a DOS command line's 126 bytes, with "/C ") */
        snprintf(msg, sizeof msg, "The DISK command is too long for DOS's command line (GLOS's folder %s).", src);
        return -1;
    }
    make_keys(line, sizeof line, sd);
    line[strcspn(line, "\r\n")] = 0;           /* (DISK ends the line) */
    hex(hs, sd, 32);
    memset(sd, 0, sizeof sd);
    snprintf(env_pw, sizeof env_pw, "GLOS_SETUP_PASSWD=%s", line);
    snprintf(env_seed, sizeof env_seed, "GLOS_SETUP_SEED=%s", hs);
    memset(line, 0, sizeof line);
    memset(hs, 0, sizeof hs);
    for (i = 0; environ && environ[i] && n < 60; i++)       /* SETUP's own environment, and the two */
        if (strncmp(environ[i], "GLOS_SETUP_", 11))
            envp[n++] = environ[i];
    envp[n++] = env_pw;
    envp[n++] = env_seed;
    envp[n] = 0;
    snprintf(msg, sizeof msg, "HX-SETUP disk-cmd %s", cmd);
    tui_serial(msg);
    tui_end();                                  /* (DISK says its steps on the screen) */
    printf("GLOS Setup: GLOS's DISK command puts GLOS on disk %d.\n\n", disk_no);
    rc = (int)spawnle(P_WAIT, comspec, comspec, "/C", cmd, (char *)0, envp);
    memset(env_pw, 0, sizeof env_pw);
    memset(env_seed, 0, sizeof env_seed);
    snprintf(msg, sizeof msg, "HX-SETUP disk-done code=%d", rc);
    tui_serial(msg);
    if (rc != 0) {
        printf("\nPress a key.\n");
        (void)getch();
    }
    tui_start();
    if (rc < 0) {
        snprintf(msg, sizeof msg, "GLOS's COMMAND.COM (%s) couldn't be started.", comspec);
        return -1;
    }
    if (rc != 0) {
        snprintf(msg, sizeof msg, "GLOS's DISK command stopped (exit code %d), having said why. The disk may have GLOS's "
                 "partition on it, empty or part copied: run GLOS Setup again.", rc);
        return -1;
    }
    tui_serial("HX-SETUP step=keys");
    return 0;
}

static int find_installed(int *drives, unsigned room)
{
    char p[24];
    int k;
    unsigned n = 0;

    for (k = 3; k <= 26 && n < room; k++) {
        struct drive d;

        snprintf(p, sizeof p, "%c:\\GLOS\\GLOS.CFG", 'A' + k - 1);
        if ((under_glos() && (src[0] & 0xDF) == 'A' + k - 1) || src_is(k))
            continue;                           /* (the stick GLOS started from is the medium, not an install; nor
                                                   is the folder SETUP takes GLOS's files from, under DOS too) */
        if (dos_drive(k, &d) == 0 && d.fixed && dos_exists(p))
            drives[n++] = k;
    }
    return (int)n;
}

static void finished(const char *what, const char *then_text)
{
    static const char *const then[] = { "Restart the PC now", "Leave GLOS Setup (back to DOS)" };
    static const char *const then_glos[] = { "Restart the PC now", "Leave GLOS Setup (back to GLOS's prompt)" };
    int r = tui_choose("Done", then_text, under_glos() ? then_glos : then, 2, 0, 0);
    char *comspec = getenv("COMSPEC");

    tui_end();
    if (r == 0 && under_glos() && comspec)      /* (GLOS's own restart: its REBOOT, as SETUP.BAT's) */
        (void)spawnl(P_WAIT, comspec, comspec, "/C", "REBOOT", (char *)0);
    else if (r == 0)
        dos_reboot();
    printf("GLOS Setup: %s\n", what);
}

int main(int argc, char **argv)
{
    static const char *items[4];
    static char upd[48];
    int installed[8], ni, way, n, i;
    unsigned long need_kb;
    unsigned files;
    char path[160];

    for (i = 1; i < argc; i++)
        if (!strcmp(argv[i], "/LOG") || !strcmp(argv[i], "/log"))
            tui_log = 1;
    sha256_init(&seed);
    stir();
    if (dos_buffers() != 0) {
        printf("GLOS Setup: not enough memory.\n");
        return 2;
    }
    if (under_glos() ? glos_source() != 0 : find_source(argv[0]) != 0) {
        printf("GLOS Setup: GLOS's files (GLOSK.BIN, GLOSLDR.SYS) are not beside SETUP.EXE or in its "
               "folder GLOS.\n");
        tui_serial("HX-SETUP error=no-source");
        return 2;
    }
    snprintf(path, sizeof path, "%s\\GLOS.CFG", src);
    if (dos_read_file(path, cfg, sizeof cfg - 512) < 0)
        cfg[0] = 0;
    if (cfg_get("net", "hostname", name, sizeof name) != 0 || !strcmp(name, "glos-setup"))
        strcpy(name, "glos");
    tui_start();
    if (!tui_say("Welcome", "GLOS Setup puts GLOS on this PC's hard disk, beside DOS and Windows: they stay as they "
                 "are, and GLOS's start-up menu offers them and GLOS when the PC starts.\n\nNothing is written before "
                 "you have answered every question. Esc goes back, or leaves.", 0)) {
        tui_end();
        return 1;
    }
    stir();
    ni = find_installed(installed, 8);
    for (;;) {
        unsigned long off = 0;

        items[0] = "Install GLOS beside DOS on a drive";
        if (under_glos())                       /* (its boot sector is SETUP's own write: from DOS only) */
            items[0] = "Install GLOS beside DOS on a drive (from DOS only)", off |= 1UL << 0;
        if (ni)
            snprintf(upd, sizeof upd, "Update GLOS on drive %c:", 'A' + installed[0] - 1);
        else
            strcpy(upd, "Update GLOS (none found here)"), off |= 1UL << 1;
        items[1] = upd;
        items[2] = "Install GLOS in a disk's free space";
        items[3] = "Install GLOS on a whole disk, erasing it";
        way = tui_choose("How?", "What should GLOS Setup do?", items, 4, ni ? 1 : under_glos() ? 2 : 0, off);
        if (way < 0) {
            tui_end();
            printf("GLOS Setup: nothing was changed.\n");
            return 1;
        }
        dos_tree_size(src, &need_kb, &files, skip);
        need_kb = need_kb / 1024 + 1024;
        if (way == 1) {
            n = installed[0];
            snprintf(msg, sizeof msg, "GLOS's files on drive %c: are replaced by these; its settings (GLOS.CFG), keys and "
                    "password stay as they are.", 'A' + n - 1);
            if (!tui_button("Update GLOS", msg, 0, "Update"))
                continue;
            if (install(n, 1) != 0)
                break;
            tui_say("Done", "GLOS is updated. It starts with the new files the next time the PC starts it.", 0);
            tui_end();
            printf("GLOS Setup: GLOS updated.\n");
            return 0;
        }
        if (way >= 2) {
            int erase = way == 3, disk_no;

            if (dos_in_windows()) {
                tui_say("Windows is running", "A new partition is written by the BIOS's calls, which Windows doesn't "
                        "allow. Restart the PC in MS-DOS mode, then run GLOS Setup again.", 1);
                continue;
            }
            if (ask_disk(erase, need_kb) != 0)
                continue;
            disk_no = D.b.drive - 0x7F;
            if (erase) {
                snprintf(msg, sizeof msg, "EVERYTHING ON DISK %d IS ERASED: every partition on it and every file in them. This "
                        "can't be undone.", disk_no);
                if (!tui_button("Erase the disk?", msg, 1, "Erase it"))
                    continue;
            }
            if (ask_name() != 0 || ask_start() != 0 || ask_password() != 0)
                continue;
            snprintf(msg, sizeof msg, "Ready to install:\n\n  Disk:          %d, partition %u (%lu MB, %s)\n  Name:          %s\n"
                    "  Menu starts:   %s after %d seconds\n  GLOS shows:    its %s\n  Password:      set\n\n%s Enter "
                    "installs; Esc goes back.",
                    disk_no, D.slot + 1, D.made.sectors / 2048, D.made.sectors > FAT16_MOST ? "FAT32" : "FAT16", name,
                    start_glos ? "GLOS" : "DOS", wait_secs, shell_words[shell_way],
                    erase ? "Everything on the disk is erased." : "The disk's other partitions are not changed; its "
                    "first sector as it was is kept in GLOS's folder.");
            if (!tui_button("Install?", msg, erase, "Install"))
                continue;
            if ((under_glos() ? install_by_disk(erase, disk_no) : install_disk(erase, disk_no)) != 0)
                break;
            snprintf(path, sizeof path, "GLOS installed on disk %d, partition %u.", disk_no, D.slot + 1);
            finished(path, erase ? "GLOS is installed. Take out any floppy or CD: the PC starts GLOS from the disk."
                     : "GLOS is installed. When the PC starts, GLOS's start-up menu offers GLOS and the disk's other "
                     "systems.");
            return 0;
        }
        n = ask_drive(need_kb);
        if (n < 0)
            continue;
        if (ask_name() != 0 || ask_start() != 0 || ask_password() != 0)
            continue;
        snprintf(msg, sizeof msg, "Ready to install:\n\n  Drive:         %c:\\GLOS\n  Name:          %s\n  Menu starts:   %s after "
                "%d seconds\n  GLOS shows:    its %s\n  Password:      set\n\nDOS's files are not changed. The drive's boot "
                "sector is kept as %c:\\GLOS\\BOOTSECT.DOS. Enter installs; Esc goes back.", 'A' + n - 1, name,
                start_glos ? "GLOS" : "DOS", wait_secs, shell_words[shell_way], 'A' + n - 1);
        if (!tui_button("Install?", msg, 0, "Install"))
            continue;
        if (install(n, 0) != 0)
            break;
        snprintf(path, sizeof path, "GLOS installed on drive %c:.", 'A' + n - 1);
        finished(path, "GLOS is installed. When the PC starts, GLOS's start-up menu offers GLOS and DOS.");
        return 0;
    }
    {
        char line[300];

        snprintf(line, sizeof line, "HX-SETUP error=stopped why=%s", msg);
        tui_serial(line);
    }
    tui_say("Setup stopped", msg, 1);
    tui_end();
    printf("GLOS Setup stopped: %s\n", msg);
    return 3;
}
