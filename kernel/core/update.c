/* GLOS's updates installed at the start (docs/v1/update-plan.md 3, stage UP2; the owner, 2026-12-16: downloaded in
 * the background, installed at the next restart).
 *
 * UPDATE (apps/update) leaves UPDATE\<version>\ in GLOS's folder: the files that differ, MANIFEST.TXT and .SIG, and
 * STAGED.TXT; and UPDATE\PENDING.TXT naming the version. At the start, GLOS.CFG read and nothing started yet (the
 * settings' thread, config.c's writer, before its "settled": the agent's first job and the desktop wait for that),
 * this:
 * 1. checks the manifest's signature again, against KEYS\PKG's keys, and each staged file against it (its path the
 *    manifest's, its size and SHA-256 too: STAGED.TXT is trusted for nothing), and refuses a release naming what is
 *    the PC's own (apps/update's own() list, the same);
 * 2. writes the journal, UPDATE\INSTALL.TXT, then moves each file in: the one it replaces to UPDATE\PREVIOUS\ first
 *    (renames on the one volume: a power cut leaves the old file or the new, never half of one), the journal read
 *    again at the next start if the PC stopped midway (each step one that can be taken again);
 * 3. a release with a kernel: GLOSK.NEW, the loader's BOOTNEXT for one start (kernel_try), UPDATE\KEEP.TXT, and the
 *    PC restarted at once. That kernel, up two minutes, is kept (kernel_keep: GLOSK.BIN, the one before GLOSK.PRV).
 *    A start that finds KEEP.TXT and isn't that kernel (its own stamp isn't GLOSK.NEW's: the new one never got two
 *    minutes up, and the loader's next start was the usual one) puts the release's other files back from PREVIOUS,
 *    and says so in UPDATE\FAILED.TXT. */
#include <string.h>

#include "arch.h"
#include "crypto_sign_ed25519.h"
#include "../fs/fsv.h"
#include "kapi.h"
#include "kfile.h"
#include "mm.h"
#include "kprintf.h"
#include "power.h"
#include "sched.h"
#include "sha256s.h"
#include "sshbuf.h"
#include "starts.h"
#include "timer.h"
#include "update.h"
#include "vm.h"

extern const u32 _start[];                      /* (entry.S: the image's header; [4] "ASUM", [5] its sum) */

#define MAX_TEXT 65536u
#define MAX_LIST 512

static char home[80];
static u8 trial;                                /* this start is a release's kernel on its trial */
static char trial_version[32];

struct item {
    char path[96];                              /* under GLOS's folder, '\' between its parts */
    char sha[65], kind[12];
    u32 size;
};

static struct item *items;
static u32 nitems;

static void at(char *out, u32 room, const char *rest)
{
    ksnprintf(out, room, "%s\\%s", home, rest);
}

static int there(const char *path)
{
    char b[1];
    return kfile_read(path, b, 0) >= 0;          /* (0 bytes asked: its being there alone) */
}

static char *read_text(const char *path, u32 *len)
{
    char *b = kmalloc(MAX_TEXT + 1);
    int n;
    if (!b)
        return 0;
    if ((n = kfile_read(path, b, MAX_TEXT)) <= 0) {
        kfree(b);
        return 0;
    }
    b[n] = 0;
    if (len)
        *len = (u32)n;
    return b;
}

static void field(const char *text, const char *name, char *out, u32 room)
{
    const char *l = text;
    u32 n = (u32)strlen(name), k;
    out[0] = 0;
    while (l && *l && *l != '\n' && *l != '\r') {
        if (!strncmp(l, name, n) && l[n] == ':') {
            const char *v = l + n + 1;
            while (*v == ' ')
                v++;
            for (k = 0; v[k] && v[k] != '\r' && v[k] != '\n' && k + 1 < room; k++)
                out[k] = v[k];
            out[k] = 0;
            return;
        }
        l = strchr(l, '\n');
        l = l ? l + 1 : 0;
    }
}

static int same_ci(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a, y = *b >= 'a' && *b <= 'z' ? (char)(*b - 32) : *b;
        if (x != y)
            return 0;
    }
    return *a == *b;
}

static int starts_ci(const char *s, const char *p)
{
    for (; *p; s++, p++) {
        char x = *s >= 'a' && *s <= 'z' ? (char)(*s - 32) : *s;
        if (x != *p)
            return 0;
    }
    return 1;
}

/* What is the PC's own, never a release's (apps/update/update.c's own(): the same list). */
static int own(const char *p)
{
    static const char *const names[] = { "GLOS.CFG", "GLOS.DAT", "STARTS", "BOOTNEXT", "INSTALL.ID", "NETRESC.TXT",
                                         "SECRETS.DAT", "SECRETS.NEW", "GLOSK.RCV", "GLOSK.PRV", 0 };
    static const char *const folders[] = { "CRASH\\", "REPORTS\\", "UPDATE\\", "SSH\\", 0 };
    u32 i, n = (u32)strlen(p);
    for (i = 0; names[i]; i++)
        if (same_ci(p, names[i]))
            return 1;
    for (i = 0; folders[i]; i++)
        if (starts_ci(p, folders[i]))
            return 1;
    if (starts_ci(p, "KEYS\\"))
        return !starts_ci(p, "KEYS\\PKG\\") || n < 13 || !same_ci(p + n - 4, ".PUB");
    return 0;
}

static int safe(const char *p)
{
    const char *c;
    if (!p[0] || p[0] == '\\' || p[0] == '/' || strchr(p, ':') || strstr(p, ".."))
        return 0;
    for (c = p; *c; c++)
        if ((u8)*c < 0x21 || *c == '*' || *c == '?')
            return 0;
    return 1;
}

static u32 word_len(const char *s)              /* (to a space or a line's end: the kernel's libc has no strcspn) */
{
    u32 n = 0;
    while (s[n] && s[n] != ' ' && s[n] != '\r' && s[n] != '\n')
        n++;
    return n;
}

static void hex(const u8 *b, char out[65])
{
    static const char d[] = "0123456789abcdef";
    int i;
    for (i = 0; i < 32; i++)
        out[2 * i] = d[b[i] >> 4], out[2 * i + 1] = d[b[i] & 15];
    out[64] = 0;
}

static int hash_file(const char *path, char out[65], u32 *size)
{
    struct sha256s c;
    u8 sum[32], *buf = kmalloc(8192);
    u32 off = 0, total = 0;
    int n;
    if (!buf)
        return -1;
    sha256s_init(&c);
    for (;;) {
        n = kfile_read_at(path, off, buf, 8192, off ? 0 : &total);
        if (n < 0) {
            kfree(buf);
            return -1;
        }
        if (n == 0)
            break;
        sha256s_update(&c, buf, (u32)n);
        off += (u32)n;
        if (off >= total)
            break;
    }
    kfree(buf);
    sha256s_final(&c, sum);
    hex(sum, out);
    *size = off;
    return 0;
}

/* text's signature (sigline: "glos-pkg-ed25519 BASE64 COMMENT") by a key among KEYS\PKG\*.PUB: 0, or -1. */
static int signed_by_ours(const char *text, u32 n, const char *sigline)
{
    char kdir[100], path[140], line[200];
    const char *rest, *b = strchr(sigline, ' ');
    u8 sig[64], pk[40], *sm, *m;
    unsigned long long mlen;
    struct fsv_vol *v;
    struct fat_dir d;
    struct fat_ent e;
    int ok = -1;
    if (strncmp(sigline, "glos-pkg-ed25519 ", 17) || !b
        || b64_decode(sig, sizeof sig, b + 1, word_len(b + 1)) != 64)
        return -1;
    at(kdir, sizeof kdir, "KEYS\\PKG");
    if (!(v = kfile_volume(kdir, &rest)) || fsv_opendir(v, rest, &d) != 0)
        return -1;
    sm = kmalloc(n + 64);
    m = kmalloc(n + 64);
    while (sm && m && ok != 0 && fsv_readdir(v, &d, &e) > 0) {
        u32 l = (u32)strlen(e.sname);
        int k;
        if (l < 5 || !same_ci(e.sname + l - 4, ".PUB") || (e.attr & 0x10))
            continue;
        ksnprintf(path, sizeof path, "%s\\%s", kdir, e.sname);
        if ((k = kfile_read(path, line, sizeof line - 1)) <= 0)
            continue;
        line[k] = 0;
        if (!strncmp(line, "glos-pkg-ed25519 ", 17)
            && b64_decode(pk, sizeof pk, line + 17, word_len(line + 17)) == 32) {
            memcpy(sm, sig, 64);
            memcpy(sm + 64, text, n);
            if (crypto_sign_ed25519_open(m, &mlen, sm, n + 64, pk) == 0)
                ok = 0;
        }
    }
    kfree(sm);
    kfree(m);
    return ok;
}

static void mkdirs(const char *path)            /* each folder of path, its last part a file's */
{
    char p[160];
    u32 i;
    ksnprintf(p, sizeof p, "%s", path);
    for (i = 3; p[i]; i++)
        if (p[i] == '\\') {
            p[i] = 0;
            kfile_mkdir(p);
            p[i] = '\\';
        }
}

/* A list's lines after its header's blank line: PATH SIZE SHA KIND (STAGED.TXT, the manifest), or PATH KIND (the
   journal, INSTALLED.TXT). slash: the manifest's '/' made '\'. The count, or -1. */
static int parse_list(char *text, int four, int slash)
{
    char *l = text, *e;
    int body = 0;
    nitems = 0;
    for (; l && *l; l = e ? e + 1 : 0) {
        char *t[4];
        int k;
        e = strchr(l, '\n');
        if (e)
            *e = 0;
        if (e && e > l && e[-1] == '\r')
            e[-1] = 0;
        if (!body) {
            body = !*l;
            continue;
        }
        if (!*l)
            continue;
        t[0] = l;
        for (k = 1; k < (four ? 4 : 2) && (t[k] = strchr(t[k - 1], '\t')) != 0; k++)
            *t[k]++ = 0;
        if (k < (four ? 4 : 2) || nitems >= MAX_LIST || strlen(t[0]) >= sizeof items[0].path)
            return -1;
        {
            struct item *it = &items[nitems++];
            char *c;
            ksnprintf(it->path, sizeof it->path, "%s", t[0]);
            if (slash)
                for (c = it->path; *c; c++)
                    if (*c == '/')
                        *c = '\\';
            if (four) {
                it->size = 0;
                for (c = t[1]; *c >= '0' && *c <= '9'; c++)
                    it->size = it->size * 10 + (u32)(*c - '0');
                ksnprintf(it->sha, sizeof it->sha, "%s", t[2]);
                ksnprintf(it->kind, sizeof it->kind, "%s", t[3]);
            } else {
                it->sha[0] = 0, it->size = 0;
                ksnprintf(it->kind, sizeof it->kind, "%s", t[1]);
            }
            if (!safe(it->path) || own(it->path))
                return -1;
        }
    }
    return (int)nitems;
}

static int write_list(const char *path, const char *head)
{
    char *b = kmalloc(MAX_TEXT);
    u32 n, i;
    int r;
    if (!b)
        return -1;
    n = (u32)ksnprintf(b, MAX_TEXT, "%s\r\n", head);
    for (i = 0; i < nitems && n + 120 < MAX_TEXT; i++)
        n += (u32)ksnprintf(b + n, MAX_TEXT - n, "%s\t%s\r\n", items[i].path, items[i].kind);
    r = kfile_write(path, b, n);
    kfree(b);
    return r;
}

static int is_kernel(const struct item *it) { return !strcmp(it->kind, "kernel") && same_ci(it->path, "GLOSK.BIN"); }

/* The release staged as version: its manifest signed by our key, each staged file the manifest's. The journal
   written. 0, or -1 (and why). */
static int prepare(const char *version, char *why, u32 room)
{
    char path[160], *man = 0, *sig = 0, *staged = 0, mv[32];
    struct item *manifest = kmalloc(MAX_LIST * sizeof *manifest);  /* (the heap's, only while it is looked at:
                                                   the image's .bss counts against its 768 pages) */
    u32 mn = 0, i, j, mlen = 0;
    int r = -1;
    if (!manifest) {
        ksnprintf(why, room, "no memory");
        return -1;
    }
    ksnprintf(path, sizeof path, "%s\\UPDATE\\%s\\MANIFEST.TXT", home, version);
    if (!(man = read_text(path, &mlen))) {
        ksnprintf(why, room, "no MANIFEST.TXT");
        goto out;
    }
    ksnprintf(path, sizeof path, "%s\\UPDATE\\%s\\MANIFEST.SIG", home, version);
    if (!(sig = read_text(path, 0)) || signed_by_ours(man, mlen, sig) != 0) {
        ksnprintf(why, room, "MANIFEST.TXT isn't signed by a key in KEYS\\PKG");
        goto out;
    }
    if (strncmp(man, "GLOS-RELEASE 1", 14)) {
        ksnprintf(why, room, "not a GLOS-RELEASE 1 manifest");
        goto out;
    }
    field(strchr(man, '\n') + 1, "version", mv, sizeof mv);
    if (strcmp(mv, version)) {
        ksnprintf(why, room, "the manifest is version %s, not %s", mv, version);
        goto out;
    }
    if (parse_list(man, 1, 1) < 0) {
        ksnprintf(why, room, "the manifest names a file no release may change, or a bad line");
        goto out;
    }
    memcpy(manifest, items, nitems * sizeof *items);
    mn = nitems;
    ksnprintf(path, sizeof path, "%s\\UPDATE\\%s\\STAGED.TXT", home, version);
    if (!(staged = read_text(path, 0)) || parse_list(staged, 1, 0) <= 0) {
        ksnprintf(why, room, "STAGED.TXT unreadable or empty");
        goto out;
    }
    for (i = 0; i < nitems; i++) {              /* each staged file the manifest's, and itself */
        char got[65];
        u32 size;
        for (j = 0; j < mn && !(same_ci(manifest[j].path, items[i].path) && !strcmp(manifest[j].sha, items[i].sha)
                                && manifest[j].size == items[i].size && !strcmp(manifest[j].kind, items[i].kind));
             j++) ;
        if (j == mn) {
            ksnprintf(why, room, "%s isn't in the manifest as staged", items[i].path);
            goto out;
        }
        ksnprintf(path, sizeof path, "%s\\UPDATE\\%s\\%s", home, version, items[i].path);
        if (hash_file(path, got, &size) != 0 || size != items[i].size || strcmp(got, items[i].sha)) {
            ksnprintf(why, room, "%s staged isn't the manifest's", items[i].path);
            goto out;
        }
    }
    {                                           /* the last install's PREVIOUS: of no use now */
        char *last;
        u32 kn = nitems;
        memcpy(manifest, items, nitems * sizeof *items);    /* (the staged list kept: manifest's room, done with) */
        at(path, sizeof path, "UPDATE\\INSTALLED.TXT");
        if ((last = read_text(path, 0)) != 0) {
            if (parse_list(last, 0, 0) > 0)
                for (i = 0; i < nitems; i++) {
                    char p[160];
                    ksnprintf(p, sizeof p, "%s\\UPDATE\\PREVIOUS\\%s", home, items[i].path);
                    kfile_unlink(p);
                }
            kfree(last);
            kfile_unlink(path);
        }
        memcpy(items, manifest, kn * sizeof *items);
        nitems = kn;
    }
    {
        char head[64];
        ksnprintf(head, sizeof head, "GLOS-INSTALL 1\r\nversion: %s\r\n", version);
        at(path, sizeof path, "UPDATE\\INSTALL.TXT");
        if (write_list(path, head) != 0) {
            ksnprintf(why, room, "the journal couldn't be written");
            goto out;
        }
    }
    r = 0;
out:
    kfree(manifest);
    kfree(man);
    kfree(sig);
    kfree(staged);
    return r;
}

static void restart_now(void)
{
    thread_sleep_until(timer_ticks() + 2048);   /* (the volumes' writes out first) */
    power_flush("update");                      /* (and anything younger, and the disks' own caches: power.c) */
    kprintf_flush(1);
    vm_quiet_for_reset();
    cpu_reboot();
}

/* The journal's moves, each one that can be taken again. */
static void run_journal(void)
{
    char path[160], version[32], *j;
    u32 i, moved = 0;
    int kernel = 0;
    at(path, sizeof path, "UPDATE\\INSTALL.TXT");
    if (!(j = read_text(path, 0)))
        return;
    field(strchr(j, '\n') ? strchr(j, '\n') + 1 : j, "version", version, sizeof version);
    if (strncmp(j, "GLOS-INSTALL 1", 14) || !version[0] || parse_list(j, 0, 0) < 0) {
        kprintf("GLOS-UPDATE journal unreadable: left as it is\n");
        kfree(j);
        return;
    }
    kfree(j);
    for (i = 0; i < nitems; i++) {
        char staged[160], target[160], prev[160];
        ksnprintf(staged, sizeof staged, "%s\\UPDATE\\%s\\%s", home, version, items[i].path);
        ksnprintf(prev, sizeof prev, "%s\\UPDATE\\PREVIOUS\\%s", home, items[i].path);
        if (is_kernel(&items[i])) {
            kernel = 1;
            at(target, sizeof target, "GLOSK.NEW");
        } else {
            at(target, sizeof target, items[i].path);
        }
        if (!there(staged))
            continue;                           /* (moved in already: a start before this one) */
        if (!is_kernel(&items[i]) && there(target) && !there(prev)) {
            mkdirs(prev);
            if (kfile_rename(target, prev) != 0) {
                kprintf("GLOS-UPDATE install stopped file=%s why=its old copy couldn't be put aside (open?)\n",
                        items[i].path);
                return;                         /* (the journal kept: the next start goes on) */
            }
        }
        if (is_kernel(&items[i]))
            kfile_unlink(target);
        mkdirs(target);
        if (kfile_rename(staged, target) != 0) {
            kprintf("GLOS-UPDATE install stopped file=%s why=it couldn't be moved in\n", items[i].path);
            return;
        }
        moved++;
    }
    /* (2.42, the owner's choice of 12-20) A shared library replaced (NAME.SHL in GLOS's folder): the one it replaced
       kept as NAME.PRV too, MAP's fallback when NAME.SHL is missing or damaged (kernel/dpmi/shlib.c). A copy, not
       the move: PREVIOUS's is the roll-back's; the next install empties PREVIOUS, NAME.PRV stays until the next one
       that replaces NAME.SHL. Done again after a power cut here (the journal still there). */
    for (i = 0; i < nitems; i++) {
        u32 n = (u32)strlen(items[i].path);
        char prev[160], keep[160], base[13];
        if (is_kernel(&items[i]) || n < 5 || n > 12 || strchr(items[i].path, '\\')
            || strcmp(items[i].path + n - 4, ".SHL"))
            continue;
        memcpy(base, items[i].path, n - 4);     /* (NAME: ksnprintf has no %.*s) */
        base[n - 4] = 0;
        ksnprintf(prev, sizeof prev, "%s\\UPDATE\\PREVIOUS\\%s", home, items[i].path);
        ksnprintf(keep, sizeof keep, "%s\\%s.PRV", home, base);
        if (!there(prev))
            continue;                           /* (a library new with the release: none before it) */
        if (kfile_copy(prev, keep) == 0)
            kprintf("GLOS-UPDATE kept file=%s.PRV (the %s it replaced)\n", base, items[i].path);
        else
            kprintf("GLOS-UPDATE kept file=%s.PRV failed error=%d\n", base, kfile_error());
    }
    at(path, sizeof path, "UPDATE\\INSTALLED.TXT");
    {
        char head[64];
        ksnprintf(head, sizeof head, "GLOS-INSTALLED 1\r\nversion: %s\r\n", version);
        write_list(path, head);
    }
    at(path, sizeof path, "UPDATE\\INSTALL.TXT");
    kfile_unlink(path);
    at(path, sizeof path, "UPDATE\\PENDING.TXT");
    kfile_unlink(path);
    if (kernel) {
        char why[100], keep[100];
        at(path, sizeof path, "UPDATE\\KEEP.TXT");
        ksnprintf(keep, sizeof keep, "GLOS-KEEP 1\r\nversion: %s\r\n", version);
        if (kernel_try("GLOSK.NEW", "normal", why, sizeof why) != 0 || kfile_write(path, keep, (u32)strlen(keep)) != 0) {
            kprintf("GLOS-UPDATE installed version=%s files=%u kernel=not-tried why=%s\n", version, moved, why);
            return;
        }
        kprintf("GLOS-UPDATE installed version=%s files=%u kernel=next: restarting for it\n", version, moved);
        restart_now();
    }
    kprintf("GLOS-UPDATE installed version=%s files=%u\n", version, moved);
    at(path, sizeof path, "UPDATE\\FAILED.TXT");
    kfile_unlink(path);                         /* (a good install: an earlier release's failure said no more) */
}

/* A release's kernel that never got two minutes up: its other files put back from PREVIOUS. */
static void roll_back(const char *version)
{
    char path[160], *list, note[160];
    u32 i, back = 0;
    at(path, sizeof path, "UPDATE\\INSTALLED.TXT");
    if ((list = read_text(path, 0)) != 0 && parse_list(list, 0, 0) > 0)
        for (i = 0; i < nitems; i++) {
            char target[160], prev[160];
            if (is_kernel(&items[i]))
                continue;
            at(target, sizeof target, items[i].path);
            ksnprintf(prev, sizeof prev, "%s\\UPDATE\\PREVIOUS\\%s", home, items[i].path);
            kfile_unlink(target);
            if (there(prev))
                kfile_rename(prev, target);     /* (else the release brought it: gone with it) */
            back++;
        }
    kfree(list);
    kfile_unlink(path);
    at(path, sizeof path, "UPDATE\\KEEP.TXT");
    kfile_unlink(path);
    at(path, sizeof path, "UPDATE\\FAILED.TXT");
    ksnprintf(note, sizeof note, "GLOS-FAILED 1\r\nversion: %s\r\nwhy: its kernel never got two minutes up\r\n"
              "back: %s\r\n", version, api2_build());     /* (back: the build this start runs, gone back to: the
                                                   desk's notice names it, 2026-12-17) */
    kfile_write(path, note, (u32)strlen(note));
    kprintf("GLOS-UPDATE rolled back version=%s files=%u why=its kernel never got two minutes up\n", version, back);
}

void update_install(void)
{
    char path[160], version[32], why[120], *t;
    vm_glos_home(home, sizeof home);
    if (home[0] && home[strlen(home) - 1] == '\\')
        home[strlen(home) - 1] = 0;
    if (!items && !(items = kmalloc(MAX_LIST * sizeof *items)))
        return;
    at(path, sizeof path, "UPDATE\\KEEP.TXT");
    if ((t = read_text(path, 0)) != 0) {        /* a release's kernel on its trial, or back from a failed one */
        u32 hdr[6];
        char np[160];
        field(strchr(t, '\n') ? strchr(t, '\n') + 1 : t, "version", version, sizeof version);
        kfree(t);
        at(np, sizeof np, "GLOSK.NEW");
        if (_start[4] == 0x4D555341u && kfile_read_at(np, 0, hdr, sizeof hdr, 0) == (int)sizeof hdr
            && hdr[4] == 0x4D555341u && hdr[5] == _start[5]) {
            trial = 1;
            ksnprintf(trial_version, sizeof trial_version, "%s", version);
            kprintf("GLOS-UPDATE kernel on trial version=%s: kept once up two minutes\n", version);
        } else {
            roll_back(version);
        }
        return;
    }
    at(path, sizeof path, "UPDATE\\INSTALL.TXT");
    if (there(path)) {                          /* (a start before this one stopped midway) */
        kprintf("GLOS-UPDATE install going on (the journal of a start that stopped)\n");
        run_journal();
        return;
    }
    at(path, sizeof path, "UPDATE\\PENDING.TXT");
    if (!(t = read_text(path, 0)))
        return;
    field(strchr(t, '\n') ? strchr(t, '\n') + 1 : t, "version", version, sizeof version);
    kfree(t);
    if (!version[0] || !safe(version) || strchr(version, '\\')) {
        kprintf("GLOS-UPDATE refused: PENDING.TXT names no version\n");
        kfile_unlink(path);
        return;
    }
    if (prepare(version, why, sizeof why) != 0) {
        char bad[160];
        kprintf("GLOS-UPDATE refused version=%s why=%s\n", version, why);
        at(bad, sizeof bad, "UPDATE\\REFUSED.TXT");
        kfile_unlink(bad);
        kfile_rename(path, bad);                /* (not tried at every start again) */
        return;
    }
    run_journal();
}

void update_two_minutes(void)
{
    char why[120], path[160];
    if (!trial)
        return;
    trial = 0;
    if (kernel_keep("GLOSK.NEW", why, sizeof why) != 0) {
        kprintf("GLOS-UPDATE kernel keep failed version=%s why=%s\n", trial_version, why);
        return;
    }
    at(path, sizeof path, "UPDATE\\KEEP.TXT");
    kfile_unlink(path);
    at(path, sizeof path, "UPDATE\\FAILED.TXT");
    kfile_unlink(path);                         /* (a good install: an earlier release's failure said no more) */
    kprintf("GLOS-UPDATE kept version=%s: its kernel is GLOSK.BIN now, the one before GLOSK.PRV\n", trial_version);
}
