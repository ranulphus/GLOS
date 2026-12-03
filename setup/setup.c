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
 * timing for the host key GLOS makes at its first start. Nothing is written before the last question. */
#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dosio.h"
#include "sha256.h"
#include "tui.h"
#include "bootcode.h"

#define ITERATIONS 10000UL              /* (GLOS's SSH server takes 1000 to 1000000; the time on a real 486 unmeasured) */

static char src[128];                   /* GLOS's files: the folder that has GLOSK.BIN, GLOS.EXE and GLOSLDR.SYS */
static char cfg[4096];                  /* GLOS.CFG's text as it is to be written */
static char msg[256];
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

static void cfg_set(const char *section, const char *key, const char *value)
{
    char line[96];
    char *p = cfg, *sec = 0, *end;
    unsigned sl = (unsigned)strlen(section), kl = (unsigned)strlen(key);

    sprintf(line, "%s = %s\r\n", key, value);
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

    sprintf(p, "%s\\GLOSK.BIN", dir);
    if (!dos_exists(p))
        return 0;
    sprintf(p, "%s\\GLOS.EXE", dir);
    if (!dos_exists(p))
        return 0;
    sprintf(p, "%s\\GLOSLDR.SYS", dir);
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

    sprintf(line, "%-48.48s %3lu%%", rel, total_bytes ? done * 100UL / total_bytes : 100UL);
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

static int ask_name(void)
{
    char v[24];
    unsigned i;

    for (;;) {
        if (tui_ask("The PC's name", "The name this PC answers to on the network (name.local). Letters, digits and "
                    "hyphens.", "Name: ", name, sizeof name, 0) != 0)
            return -1;
        stir();
        for (i = 0; name[i] && ((name[i] >= 'a' && name[i] <= 'z') || (name[i] >= 'A' && name[i] <= 'Z')
                                || (name[i] >= '0' && name[i] <= '9') || name[i] == '-'); i++)
            ;
        if (i && !name[i] && name[0] != '-')
            return 0;
        strcpy(v, name);
        tui_say("The PC's name", "Use letters, digits and hyphens only, not starting with a hyphen.", 1);
        strcpy(name, v);
    }
}

static int ask_start(void)
{
    static const char *const how[] = { "GLOS", "DOS (or Windows)" };
    static const char *const waits[] = { "3 seconds", "5 seconds", "10 seconds", "30 seconds" };
    static const int secs[] = { 3, 5, 10, 30 };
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
    return 0;
}

static int ask_password(void)
{
    char again[64];

    for (;;) {
        password[0] = 0, again[0] = 0;
        if (tui_ask("A password", "The password for logging in to this PC over the network (SSH, as the user "
                    "glos). At least 6 characters.", "Password: ", password, sizeof password, 1) != 0)
            return -1;
        stir();
        if (strlen(password) < 6) {
            tui_say("A password", "That is too short: at least 6 characters, please.", 1);
            continue;
        }
        if (tui_ask("A password", "The same password again, to be sure of it.", "Again:    ", again, sizeof again,
                    1) != 0)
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
        sprintf(lines[n], "%c:  %lu MB free of %lu MB%s", 'A' + k - 1, d.free_kb / 1024, d.total_kb / 1024,
                !d.fat ? "  (not FAT)" : !d.primary ? "  (can't start a PC)" : d.free_kb < need_kb ? "  (too full)"
                : !d.active ? "  (not the active partition)" : "");
        if (!d.fat || !d.primary || d.free_kb < need_kb)
            off |= 1UL << n;
        if (k == boot)
            at = n;
        items[n] = lines[n], nums[n] = k, n++;
    }
    if (!n) {
        tui_say("No hard disk", "DOS has no hard disk drive here to put GLOS on.", 1);
        return -1;
    }
    sprintf(msg, "GLOS goes into a folder GLOS on the drive (%lu MB). Its start-up menu appears when the PC starts "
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
    const unsigned char *code;
    unsigned len, at, i, backup;
    int fat;

    if (dos_sectors(n, 0, 1, s, 0) != 0 || s[510] != 0x55 || s[511] != 0xAA) {
        sprintf(msg, "Drive %c:'s first sector could not be read.", 'A' + n - 1);
        return -1;
    }
    for (i = 0; i + 11 <= 510 && memcmp(s + i, "GLOSLDR SYS", 11); i++)
        ;
    if (i + 11 <= 510)
        return 0;                               /* (GLOS's boot code already: an update, or a second run) */
    fat = s[0x16] == 0 && s[0x17] == 0 ? 32 : !memcmp(s + 0x36, "FAT12", 5) ? 12 : 16;
    memcpy(keep, s, 512);
    sprintf(path, "%c:\\GLOS\\BOOTSECT.DOS", 'A' + n - 1);
    if (dos_write_file(path, keep, 512) != 0) {
        sprintf(msg, "%s could not be written.", path);
        return -1;
    }
    code = fat == 12 ? fdboot12 : fat == 16 ? fdboot16 : fdboot32;
    len = fat == 12 ? sizeof fdboot12 : fat == 16 ? sizeof fdboot16 : sizeof fdboot32;
    at = fat == 32 ? 90 : 62;                   /* (where the volume's parameters end: fat_boot's, fatfmt.c) */
    s[0] = 0xEB, s[1] = (unsigned char)(at - 2), s[2] = 0x90;
    for (i = 0; i < 510 - at; i++)
        s[at + i] = i < len ? code[i] : 0;
    s[510] = 0x55, s[511] = 0xAA;
    for (i = at; i + 11 <= 510 && memcmp(s + i, "KERNEL  SYS", 11); i++)
        ;
    if (i + 11 > 510) {
        sprintf(msg, "GLOS Setup's boot code has no loader's name in it: nothing was written.");
        return -1;
    }
    memcpy(s + i, "GLOSLDR SYS", 11);           /* (fdboot.S's code loads the name it carries: DISK's way) */
    if (dos_sectors(n, 0, 1, s, 1) != 0) {
        sprintf(msg, "Drive %c:'s first sector could not be written: nothing of DOS's was changed.", 'A' + n - 1);
        return -1;
    }
    backup = fat == 32 ? (unsigned)(keep[0x32] | keep[0x33] << 8) : 0;
    if (backup && backup < (unsigned)(keep[0x0E] | keep[0x0F] << 8) && dos_sectors(n, backup, 1, s, 1) != 0) {
        sprintf(msg, "Drive %c:'s copy of its first sector could not be written.", 'A' + n - 1);
        return -1;
    }
    tui_serial("HX-SETUP step=boot written");
    return 0;
}

static int install(int n, int update)
{
    char dst[32], path[64], line[200];
    unsigned files;
    unsigned char salt[16], dk[32], sd[32];

    sprintf(dst, "%c:\\GLOS", 'A' + n - 1);
    updating = update;
    dos_tree_size(src, &total_bytes, &files, skip);
    tui_progress_begin("Copying", update ? "GLOS's files over the ones there:" : "GLOS's files into its folder:");
    tui_serial("HX-SETUP step=copy");
    if (dos_tree_copy(src, dst, skip, copy_tick, msg, sizeof msg) != 0)
        return -1;
    /* the loader in the root, which GLOS's boot code loads (an update: the one there replaced, where there is one) */
    sprintf(path, "%c:\\GLOSLDR.SYS", 'A' + n - 1);
    sprintf(line, "%s\\GLOSLDR.SYS", src);
    if ((!update || dos_exists(path)) && dos_copy(line, path) != 0) {
        sprintf(msg, "%s could not be written.", path);
        return -1;
    }
    if (!update) {
        cfg_set("net", "hostname", name);
        cfg_set("boot", "default", start_glos ? "glos" : "dos");
        sprintf(line, "%d", wait_secs);
        cfg_set("boot", "timeout", line);
        sprintf(path, "%s\\GLOS.CFG", dst);
        if (dos_write_file(path, cfg, (unsigned)strlen(cfg)) != 0) {
            sprintf(msg, "%s could not be written.", path);
            return -1;
        }
        /* the password's hash, its salt from the seed so far (KEYS\PASSWD: GLOS's SSH server's format) */
        tui_progress_begin("The password", "Making the password's hash (a few seconds):");
        stir();
        {
            struct sha256 c = seed;

            sha256_add(&c, "salt", 4);
            sha256_end(&c, dk);
            memcpy(salt, dk, 16);
        }
        pbkdf2_sha256((const unsigned char *)password, (unsigned)strlen(password), salt, 16, ITERATIONS, dk,
                      hash_tick);
        memset(password, 0, sizeof password);
        sprintf(path, "%s\\KEYS", dst);
        dos_mkdirs(path);
        sprintf(line, "glos:pbkdf2-sha256:%lu:", ITERATIONS);
        hex(line + strlen(line), salt, 16);
        strcat(line, ":");
        hex(line + strlen(line), dk, 32);
        strcat(line, "\r\n");
        sprintf(path, "%s\\KEYS\\PASSWD", dst);
        if (dos_write_file(path, line, (unsigned)strlen(line)) != 0) {
            sprintf(msg, "%s could not be written.", path);
            return -1;
        }
        stir();
        sha256_add(&seed, dk, 32);              /* (never the password itself) */
        sha256_end(&seed, sd);
        sprintf(path, "%s\\KEYS\\SEED.BIN", dst);
        if (dos_write_file(path, sd, 32) != 0) {
            sprintf(msg, "%s could not be written.", path);
            return -1;
        }
        tui_serial("HX-SETUP step=keys");
        if (make_bootable(n) != 0)
            return -1;
    }
    tui_serial("HX-SETUP step=done");
    return 0;
}

static int find_installed(int *drives, unsigned room)
{
    char p[24];
    int k;
    unsigned n = 0;

    for (k = 3; k <= 26 && n < room; k++) {
        struct drive d;

        sprintf(p, "%c:\\GLOS\\GLOS.CFG", 'A' + k - 1);
        if (dos_drive(k, &d) == 0 && d.fixed && dos_exists(p))
            drives[n++] = k;
    }
    return (int)n;
}

int main(int argc, char **argv)
{
    static const char *items[4];
    static char upd[48];
    int installed[8], ni, way, n, i;
    unsigned long need_kb;
    unsigned files;
    char path[64];

    for (i = 1; i < argc; i++)
        if (!strcmp(argv[i], "/LOG") || !strcmp(argv[i], "/log"))
            tui_log = 1;
    sha256_init(&seed);
    stir();
    if (find_source(argv[0]) != 0) {
        printf("GLOS Setup: GLOS's files (GLOSK.BIN, GLOS.EXE, GLOSLDR.SYS) are not beside SETUP.EXE or in its "
               "folder GLOS.\n");
        tui_serial("HX-SETUP error=no-source");
        return 2;
    }
    sprintf(path, "%s\\GLOS.CFG", src);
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
        unsigned long off = (1UL << 2) | (1UL << 3);    /* (S4: not yet) */

        items[0] = "Install GLOS beside DOS on a drive";
        if (ni)
            sprintf(upd, "Update GLOS on drive %c:", 'A' + installed[0] - 1);
        else
            strcpy(upd, "Update GLOS (none found here)"), off |= 1UL << 1;
        items[1] = upd;
        items[2] = "Install GLOS in free disk space (to come)";
        items[3] = "Install GLOS on a whole disk, erasing it (to come)";
        way = tui_choose("How?", "What should GLOS Setup do?", items, 4, ni ? 1 : 0, off);
        if (way < 0) {
            tui_end();
            printf("GLOS Setup: nothing was changed.\n");
            return 1;
        }
        dos_tree_size(src, &need_kb, &files, skip);
        need_kb = need_kb / 1024 + 1024;
        if (way == 1) {
            n = installed[0];
            sprintf(msg, "GLOS's files on drive %c: are replaced by these; its settings (GLOS.CFG), keys and "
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
        n = ask_drive(need_kb);
        if (n < 0)
            continue;
        if (ask_name() != 0 || ask_start() != 0 || ask_password() != 0)
            continue;
        sprintf(msg, "Ready to install:\n\n  Drive:         %c:\\GLOS\n  Name:          %s\n  Menu starts:   %s after "
                "%d seconds\n  Password:      set\n\nDOS's files are not changed. The drive's boot sector is kept as "
                "%c:\\GLOS\\BOOTSECT.DOS. Enter installs; Esc goes back.", 'A' + n - 1, name,
                start_glos ? "GLOS" : "DOS", wait_secs, 'A' + n - 1);
        if (!tui_button("Install?", msg, 0, "Install"))
            continue;
        if (install(n, 0) != 0)
            break;
        {
            static const char *const then[] = { "Restart the PC now", "Leave GLOS Setup (back to DOS)" };
            int r = tui_choose("Done", "GLOS is installed. When the PC starts, GLOS's start-up menu offers GLOS and "
                               "DOS.", then, 2, 0, 0);

            tui_end();
            if (r == 0)
                dos_reboot();
            printf("GLOS Setup: GLOS installed on drive %c:.\n", 'A' + n - 1);
            return 0;
        }
    }
    tui_say("Setup stopped", msg, 1);
    tui_serial("HX-SETUP error=stopped");
    tui_end();
    printf("GLOS Setup stopped: %s\n", msg);
    return 3;
}
