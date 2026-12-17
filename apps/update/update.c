/* UPDATE: GLOS's updates from our server (docs/v1/update-plan.md 2-3, stage UP1; the owner, 2026-12-16).
 *
 *   UPDATE CHECK    [/URL BASE] [/CHANNEL NAME] [/CERTS FILE] [/RESOLVE NAME:ADDRESS]
 *   UPDATE DOWNLOAD [the same]
 *   UPDATE STATUS
 *   UPDATE SERVICE  [the same] [/EVERY HOURS] [/FIRST MINUTES]
 *
 * BASE (https://updates.nulph.dev/glos/; GLOSUPDATE names another) has a channel's LATEST.TXT and LATEST.SIG
 * ("GLOS-LATEST 1", then "version: V" and "folder: releases/V/") and each release's folder: MANIFEST.TXT and
 * MANIFEST.SIG ("GLOS-RELEASE 1", "version:", "build:", "api:", "loader:", "notes:", a blank line, then a line a file:
 * its path under GLOS's folder, '/' between its parts, its size, its SHA-256 and its kind, tab-separated) and the
 * files under files/. Both signatures are PKG's form, by a key in GLOS's KEYS\PKG (the owner's offline one): the server
 * and any mirror are trusted for nothing. Channel: stable (/CHANNEL testing for the benches).
 * CHECK says which of the release's files differ from the PC's (by SHA-256); DOWNLOAD fetches those alone into
 * UPDATE\<version>\ in GLOS's folder, each checked against the manifest, with MANIFEST.TXT and .SIG kept beside them
 * and STAGED.TXT listing them, and UPDATE\PENDING.TXT naming the version: the next start installs it (UP2,
 * kernel/core/update.c), its signature and each file checked again there. A release never touches what is the PC's own:
 * GLOS.CFG, GLOS.DAT, STARTS, BOOTNEXT, INSTALL.ID, NETRESC.TXT, the secrets, KEYS but KEYS\PKG's *.PUB, CRASH, REPORTS
 * and UPDATE themselves: a manifest naming one is refused whole. At the end, a line:
 *
 *   UPDATE current version=V build=B
 *   UPDATE available version=V build=B files=N bytes=M (from build=OURS)
 *   UPDATE downloaded version=V files=N bytes=M folder=C:\GLOS\UPDATE\V
 *   UPDATE staged version=V files=N        (STATUS; or "UPDATE nothing staged")
 *   UPDATE failed: WHY
 *
 * SERVICE (UP4: `[services] run = UPDATE.EXE SERVICE`, a background app of GLOS's) waits /FIRST minutes (5: the
 * network up), then every /EVERY hours (24) checks; a release not staged yet is downloaded (PENDING.TXT: the desk's
 * own notice and its Restart tell the user, Desktop's upd-tray; this service posts none since 2026-12-17), one
 * whose kernel was put back here (FAILED.TXT's version) not again until a newer one is the latest. Every check,
 * its own and CHECK's or DOWNLOAD's, leaves UPDATE\CHECKED.TXT (the date and what it found: the Updates page's
 * "Last checked"). Its lines ("UPDATE service ...") go to its output, the services' log.
 *
 * Exit status 0, 1 (failed), 2 (usage). */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "bearssl.h"
#include <glos/glos.h>
#include <glos/http.h>
#include <glos/tls.h>

#include "sigcheck.h"

#define URL_DEFAULT "https://updates.nulph.dev/glos/"
#define MAX_TEXT (256u * 1024u)
#define MAX_FILES 512

struct rfile {
    char path[96];                              /* under GLOS's folder, '\' between its parts */
    char url[96];                               /* ... as the URL has it ('/') */
    unsigned long size;
    char sha[65], kind[12];
    int differs;
};

static struct rfile files[MAX_FILES];
static int nfiles;
static char home[128], base[200], channel[16] = "stable", version[32], build[40], api[16], loader[16], notes[120];
static const char *certs, *resolve;
static struct tls_anchors anchors;
static int anchors_loaded;

struct mem {
    char *p;
    unsigned n, room;
    int over;
};

static int to_mem(void *arg, const void *data, unsigned n)
{
    struct mem *m = arg;
    if (m->n + n + 1 > m->room) {
        unsigned room = m->room ? m->room * 2 : 8192;
        char *q;
        while (m->n + n + 1 > room)
            room *= 2;
        if (room > MAX_TEXT || !(q = realloc(m->p, room))) {
            m->over = 1;
            return 1;                           /* (too big for a manifest: stopped) */
        }
        m->p = q, m->room = room;
    }
    memcpy(m->p + m->n, data, n);
    m->n += n;
    m->p[m->n] = 0;
    return 0;
}

struct to_file {
    FILE *f;
    br_sha256_context sha;
    unsigned long n;
    int failed;
};

static int to_disk(void *arg, const void *data, unsigned n)
{
    struct to_file *t = arg;
    if (fwrite(data, 1, n, t->f) != n) {
        t->failed = 1;
        return 1;
    }
    br_sha256_update(&t->sha, data, n);
    t->n += n;
    return 0;
}

static int get(const char *url, int (*body)(void *, const void *, unsigned), void *arg, char *why, unsigned wroom)
{
    struct http_get g;
    int https = !strncmp(url, "https://", 8);
    if (https && !anchors_loaded) {
        if (tls_anchors_load(&anchors, certs) != 0) {
            snprintf(why, wroom, "no trust anchors (%s)", certs);
            return -1;
        }
        anchors_loaded = 1;
    }
    memset(&g, 0, sizeof g);
    g.url = url;
    g.anchors = https ? &anchors : 0;
    g.resolve = resolve;
    g.body = body;
    g.arg = arg;
    g.agent = "GLOS-UPDATE/1";
    if (http_get(&g) != 0) {
        snprintf(why, wroom, "%s: %s", url, g.why);
        return -1;
    }
    return 0;
}

/* A text and its .SIG, the signature checked against KEYS\PKG: the text (malloc'd), or 0 and why. */
static char *signed_text(const char *url, char *who, char *why, unsigned wroom)
{
    struct mem t = { 0, 0, 0, 0 }, s = { 0, 0, 0, 0 };
    char surl[240], kdir[160];
    size_t n = strlen(url);
    if (n < 4 || n + 1 > sizeof surl) {
        snprintf(why, wroom, "a bad URL: %s", url);
        return 0;
    }
    snprintf(surl, sizeof surl, "%.*sSIG", (int)(n - 3), url);
    if (get(url, to_mem, &t, why, wroom) != 0 || get(surl, to_mem, &s, why, wroom) != 0 || !t.p || !s.p) {
        if (!why[0])
            snprintf(why, wroom, "%s: empty", url);
        free(t.p), free(s.p);
        return 0;
    }
    snprintf(kdir, sizeof kdir, "%s\\KEYS\\PKG", home);
    if (sig_check(kdir, (const unsigned char *)t.p, t.n, s.p, who, 64) != 0) {
        snprintf(why, wroom, "%s isn't signed by a key in %s", url, kdir);
        free(t.p), free(s.p);
        return 0;
    }
    free(s.p);
    return t.p;
}

static void field(const char *text, const char *name, char *out, size_t room)
{
    const char *l = text;
    size_t n = strlen(name);
    out[0] = 0;
    while (l && *l && *l != '\n' && *l != '\r') {
        if (!strncasecmp(l, name, n) && l[n] == ':') {
            const char *v = l + n + 1;
            size_t k;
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

/* What is the PC's own, never a release's: 1 if path (with '\') is one. */
static int own(const char *path)
{
    static const char *const names[] = { "GLOS.CFG", "GLOS.DAT", "STARTS", "BOOTNEXT", "INSTALL.ID", "NETRESC.TXT",
                                         "SECRETS.DAT", "SECRETS.NEW", "GLOSK.RCV", "GLOSK.PRV", 0 };
    static const char *const folders[] = { "CRASH\\", "REPORTS\\", "UPDATE\\", "SSH\\", 0 };
    int i;
    for (i = 0; names[i]; i++)
        if (!strcasecmp(path, names[i]))
            return 1;
    for (i = 0; folders[i]; i++)
        if (!strncasecmp(path, folders[i], strlen(folders[i])))
            return 1;
    if (!strncasecmp(path, "KEYS\\", 5)) {      /* (KEYS\PKG's public keys alone: the owner's key changed) */
        size_t n = strlen(path);
        return strncasecmp(path, "KEYS\\PKG\\", 9) || n < 13 || strcasecmp(path + n - 4, ".PUB");
    }
    return 0;
}

static int safe_path(const char *p)
{
    const char *c;
    if (!p[0] || p[0] == '/' || p[0] == '\\' || strchr(p, ':') || strstr(p, ".."))
        return 0;
    for (c = p; *c; c++)
        if ((unsigned char)*c < 0x21 || *c == '*' || *c == '?')
            return 0;
    return 1;
}

static int parse_manifest(char *text, char *why, unsigned wroom)
{
    char *l = text, *e;
    int body = 0;
    if (strncmp(text, "GLOS-RELEASE 1", 14)) {
        snprintf(why, wroom, "the manifest isn't GLOS-RELEASE 1");
        return -1;
    }
    field(strchr(text, '\n') + 1, "version", version, sizeof version);
    field(strchr(text, '\n') + 1, "build", build, sizeof build);
    field(strchr(text, '\n') + 1, "api", api, sizeof api);
    field(strchr(text, '\n') + 1, "loader", loader, sizeof loader);
    field(strchr(text, '\n') + 1, "notes", notes, sizeof notes);
    nfiles = 0;
    for (; l && *l; l = e ? e + 1 : 0) {
        char *t[4];
        int k = 0;
        e = strchr(l, '\n');
        if (e)
            *e = 0;
        if (e > l && e[-1] == '\r')
            e[-1] = 0;
        if (!body) {
            if (!*l)
                body = 1;
            continue;
        }
        if (!*l)
            continue;
        t[0] = l;
        for (k = 1; k < 4 && (t[k] = strchr(t[k - 1], '\t')) != 0; k++)
            *t[k]++ = 0;
        if (k < 4 || nfiles >= MAX_FILES || strlen(t[0]) >= sizeof files[0].path || strlen(t[2]) != 64) {
            snprintf(why, wroom, "a manifest line that isn't PATH SIZE SHA256 KIND: %.60s", l);
            return -1;
        }
        {
            struct rfile *f = &files[nfiles];
            char *c;
            snprintf(f->url, sizeof f->url, "%s", t[0]);
            snprintf(f->path, sizeof f->path, "%s", t[0]);
            for (c = f->path; *c; c++)
                if (*c == '/')
                    *c = '\\';
            if (!safe_path(f->path) || own(f->path)) {
                snprintf(why, wroom, "the manifest names %s, which no release may change: refused whole", f->path);
                return -1;
            }
            f->size = strtoul(t[1], 0, 10);
            snprintf(f->sha, sizeof f->sha, "%s", t[2]);
            snprintf(f->kind, sizeof f->kind, "%s", t[3]);
            nfiles++;
        }
    }
    if (!version[0] || !nfiles) {
        snprintf(why, wroom, "the manifest has no version or no files");
        return -1;
    }
    return 0;
}

static void hex(const unsigned char *b, char out[65])
{
    int i;
    for (i = 0; i < 32; i++)
        sprintf(out + 2 * i, "%02x", b[i]);
}

static int sha_of(const char *path, char out[65])
{
    br_sha256_context c;
    unsigned char buf[4096], sum[32];
    size_t n;
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    br_sha256_init(&c);
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        br_sha256_update(&c, buf, n);
    fclose(f);
    br_sha256_out(&c, sum);
    hex(sum, out);
    return 0;
}

static void mkdirs(char *path)                  /* every folder of path, its last part a file's */
{
    char *c;
    for (c = path + 3; *c; c++)
        if (*c == '\\') {
            *c = 0;
            mkdir(path, 0777);
            *c = '\\';
        }
}

/* LATEST, then its release's manifest, both signed; the files that differ marked. 0, or -1 and why. */
static int check(char *folder, unsigned froom, unsigned long *bytes, int *differ, char *why, unsigned wroom)
{
    char url[240], who[64], *latest, *man;
    int i;
    snprintf(url, sizeof url, "%s%s/LATEST.TXT", base, channel);
    if (!(latest = signed_text(url, who, why, wroom)))
        return -1;
    if (strncmp(latest, "GLOS-LATEST 1", 13)) {
        snprintf(why, wroom, "%s isn't GLOS-LATEST 1", url);
        free(latest);
        return -1;
    }
    field(strchr(latest, '\n') + 1, "folder", folder, froom);
    free(latest);
    if (!folder[0] || !safe_path(folder) || folder[strlen(folder) - 1] != '/') {
        snprintf(why, wroom, "LATEST.TXT's folder isn't one: %s", folder);
        return -1;
    }
    snprintf(url, sizeof url, "%s%sMANIFEST.TXT", base, folder);
    if (!(man = signed_text(url, who, why, wroom)))
        return -1;
    if (parse_manifest(man, why, wroom) != 0) {
        free(man);
        return -1;
    }
    free(man);
    *bytes = 0, *differ = 0;
    for (i = 0; i < nfiles; i++) {
        char local[240], sum[65];
        snprintf(local, sizeof local, "%s\\%s", home, files[i].path);
        files[i].differs = sha_of(local, sum) != 0 || strcasecmp(sum, files[i].sha) != 0;
        if (files[i].differs) {
            (*differ)++;
            *bytes += files[i].size;
        }
    }
    return 0;
}

static int download(const char *folder, char *why, unsigned wroom, unsigned long *bytes, int *n)
{
    char url[300], dest[240], stage[200], who[64];
    int i;
    FILE *list;
    snprintf(stage, sizeof stage, "%s\\UPDATE\\%s", home, version);
    *bytes = 0, *n = 0;
    for (i = 0; i < nfiles; i++) {
        struct to_file t;
        unsigned char sum[32];
        char got[65];
        if (!files[i].differs)
            continue;
        snprintf(url, sizeof url, "%s%sfiles/%s", base, folder, files[i].url);
        snprintf(dest, sizeof dest, "%s\\%s", stage, files[i].path);
        mkdirs(dest);
        memset(&t, 0, sizeof t);
        if (!(t.f = fopen(dest, "wb"))) {
            snprintf(why, wroom, "%s can't be written", dest);
            return -1;
        }
        br_sha256_init(&t.sha);
        if (get(url, to_disk, &t, why, wroom) != 0 || t.failed) {
            fclose(t.f);
            remove(dest);
            if (t.failed)
                snprintf(why, wroom, "%s can't be written", dest);
            return -1;
        }
        fclose(t.f);
        br_sha256_out(&t.sha, sum);
        hex(sum, got);
        if (t.n != files[i].size || strcasecmp(got, files[i].sha)) {
            remove(dest);
            snprintf(why, wroom, "%s isn't the manifest's (size %lu, SHA-256 %.16s...)", files[i].path, t.n, got);
            return -1;
        }
        printf("UPDATE got %s bytes=%lu\n", files[i].path, t.n);
        *bytes += t.n;
        (*n)++;
    }
    /* the manifest and its signature beside them (the start checks them again before it installs), and the list */
    {
        static const char *const names[2] = { "MANIFEST.TXT", "MANIFEST.SIG" };
        for (i = 0; i < 2; i++) {
            struct to_file t;
            snprintf(url, sizeof url, "%s%s%s", base, folder, names[i]);
            snprintf(dest, sizeof dest, "%s\\%s", stage, names[i]);
            mkdirs(dest);
            memset(&t, 0, sizeof t);
            br_sha256_init(&t.sha);
            if (!(t.f = fopen(dest, "wb")) || get(url, to_disk, &t, why, wroom) != 0 || t.failed) {
                if (t.f)
                    fclose(t.f);
                if (!why[0])
                    snprintf(why, wroom, "%s can't be kept", dest);
                return -1;
            }
            fclose(t.f);
        }
    }
    (void)who;
    snprintf(dest, sizeof dest, "%s\\STAGED.TXT", stage);
    if (!(list = fopen(dest, "w"))) {
        snprintf(why, wroom, "%s can't be written", dest);
        return -1;
    }
    fprintf(list, "GLOS-STAGED 1\nversion: %s\nbuild: %s\n\n", version, build);
    for (i = 0; i < nfiles; i++)
        if (files[i].differs)
            fprintf(list, "%s\t%lu\t%s\t%s\n", files[i].path, files[i].size, files[i].sha, files[i].kind);
    fclose(list);
    /* ... and the one file the start looks at (kernel/core/update.c, UP2): this version, to install */
    snprintf(dest, sizeof dest, "%s\\UPDATE\\PENDING.TXT", home);
    if (!(list = fopen(dest, "w"))) {
        snprintf(why, wroom, "%s can't be written", dest);
        return -1;
    }
    fprintf(list, "GLOS-PENDING 1\nversion: %s\n", version);
    fclose(list);
    return 0;
}

static int status(void)
{
    char dir[200], path[300], line[200];
    DIR *d;
    struct dirent *e;
    int any = 0, i;
    snprintf(dir, sizeof dir, "%s\\UPDATE", home);
    if ((d = opendir(dir)) != 0) {
        while ((e = readdir(d)) != 0) {
            FILE *f;
            int n = 0;
            if (e->d_name[0] == '.')
                continue;
            snprintf(path, sizeof path, "%s\\%s\\STAGED.TXT", dir, e->d_name);
            if (!(f = fopen(path, "r")))
                continue;
            while (fgets(line, sizeof line, f))
                n += strchr(line, '\t') != 0;
            fclose(f);
            printf("UPDATE staged version=%s files=%d\n", e->d_name, n);
            any = 1;
        }
        closedir(d);
    }
    if (!any)
        printf("UPDATE nothing staged\n");
    {                                           /* what the start did or will do (kernel/core/update.c) */
        static const char *const notes[][2] = { { "PENDING.TXT", "installed at the next start" },
                                                 { "KEEP.TXT", "its kernel on trial: kept once up two minutes" },
                                                 { "FAILED.TXT", "the last one's kernel never came up: put back" },
                                                 { "REFUSED.TXT", "the last one staged was refused at the start" } };
        for (i = 0; i < 4; i++) {
            FILE *f;
            snprintf(path, sizeof path, "%s\\UPDATE\\%s", home, notes[i][0]);
            if ((f = fopen(path, "r")) != 0) {
                fclose(f);
                printf("UPDATE note %s: %s\n", notes[i][0], notes[i][1]);
            }
        }
    }
    return 0;
}

/* The version UPDATE\NAME.TXT names ("" none): PENDING.TXT's, or FAILED.TXT's (a release whose kernel was put
   back). */
static void named_version(const char *name, char *out, unsigned room)
{
    char path[200], line[80];
    FILE *f;
    out[0] = 0;
    snprintf(path, sizeof path, "%s\\UPDATE\\%s.TXT", home, name);
    if (!(f = fopen(path, "r")))
        return;
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, "version: ", 9)) {
            snprintf(out, room, "%.*s", (int)strcspn(line + 9, "\r\n"), line + 9);
            break;
        }
    fclose(f);
}

static void pending_version(char *out, unsigned room) { named_version("PENDING", out, room); }

/* UPDATE\CHECKED.TXT, after every check (the Control Panel's Updates page, "Last checked"): "checked: DATE RESULT",
   the date ISO 8601's, the result "up-to-date", "available VERSION" (CHECK's: not downloaded), "staged VERSION",
   "held VERSION" (its kernel was put back: not staged again until a newer one) or "failed WHY". */
static void checked(const char *result, const char *arg)
{
    char path[200], when[24], line[200];
    time_t t = time(0);
    FILE *f;
    unsigned i;
    strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%S", localtime(&t));
    snprintf(line, sizeof line, "%s%s%s", result, arg ? " " : "", arg ? arg : "");
    for (i = 0; line[i]; i++)                   /* (one line: a why's own line ends made spaces) */
        if (line[i] == '\r' || line[i] == '\n')
            line[i] = ' ';
    snprintf(path, sizeof path, "%s\\UPDATE", home);
    mkdir(path, 0777);
    snprintf(path, sizeof path, "%s\\UPDATE\\CHECKED.TXT", home);
    if ((f = fopen(path, "w")) != 0) {
        fprintf(f, "GLOS-CHECKED 1\nchecked: %s %s\n", when, line);
        fclose(f);
    }
}

/* UP4: the check every so often, a release downloaded once, the user told it is ready. */
static int service(unsigned first_min, unsigned every_h)
{
    unsigned char ev[GLOS_EV_MAX];
    char folder[120], why[300], pend[32], failed[32];
    unsigned long bytes;
    int differ, n;
    unsigned waited, until = first_min * 60u;
    printf("UPDATE service first=%umin every=%uh channel=%s base=%s\n", first_min, every_h, channel, base);
    fflush(stdout);
    for (;;) {
        for (waited = 0; waited < until; waited++)      /* (a second at a time) */
            glos_event(ev, sizeof ev, 1000, 1u << GLOS_AREA_SHELL);
        until = every_h * 3600u;
        why[0] = 0;
        folder[0] = 0;
        if (check(folder, sizeof folder, &bytes, &differ, why, sizeof why) != 0) {
            checked("failed", why);         /* (the record before the line: one who reads the line finds it) */
            printf("UPDATE service check failed: %s\n", why);
            fflush(stdout);
            continue;
        }
        if (!differ) {
            checked("up-to-date", 0);
            printf("UPDATE service current version=%s\n", version);
            fflush(stdout);
            continue;
        }
        named_version("FAILED", failed, sizeof failed);
        if (failed[0] && !strcmp(failed, version)) {    /* (its kernel never came up here: not again, until a newer
                                                           release is the latest) */
            checked("held", version);
            printf("UPDATE service held version=%s: its kernel was put back (FAILED.TXT)\n", version);
            fflush(stdout);
            continue;
        }
        pending_version(pend, sizeof pend);
        if (strcmp(pend, version)) {
            if (download(folder, why, sizeof why, &bytes, &n) != 0) {
                checked("failed", why);
                printf("UPDATE service download failed: %s\n", why);
                fflush(stdout);
                continue;
            }
            printf("UPDATE service downloaded version=%s files=%d bytes=%lu\n", version, n, bytes);
            snprintf(pend, sizeof pend, "%s", version);
        }
        /* (the desk tells the user: it reads PENDING.TXT, its own notice and Restart, Desktop's upd-tray; this
           service posts none, 2026-12-17) */
        checked("staged", version);
        printf("UPDATE service ready version=%s: staged (PENDING.TXT)\n", version);
        fflush(stdout);
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *cmd = 0, *env = getenv("GLOSUPDATE");
    char folder[120] = "", why[300] = "", own_certs[160];
    struct glos_version v;
    unsigned long bytes;
    int i, differ, n;
    unsigned every = 24, first = 5;
    snprintf(base, sizeof base, "%s", env && env[0] ? env : URL_DEFAULT);
    certs = getenv("GLOSCERTS");
    for (i = 1; i < argc; i++) {
        if (!strcasecmp(argv[i], "/URL") && i + 1 < argc)
            snprintf(base, sizeof base, "%s", argv[++i]);
        else if (!strcasecmp(argv[i], "/CHANNEL") && i + 1 < argc)
            snprintf(channel, sizeof channel, "%s", argv[++i]);
        else if (!strcasecmp(argv[i], "/CERTS") && i + 1 < argc)
            certs = argv[++i];
        else if (!strcasecmp(argv[i], "/RESOLVE") && i + 1 < argc)
            resolve = argv[++i];
        else if (!strcasecmp(argv[i], "/EVERY") && i + 1 < argc)
            every = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcasecmp(argv[i], "/FIRST") && i + 1 < argc)
            first = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!cmd && argv[i][0] != '/')
            cmd = argv[i];
        else
            cmd = 0, i = argc;
    }
    if (!cmd || (strcasecmp(cmd, "CHECK") && strcasecmp(cmd, "DOWNLOAD") && strcasecmp(cmd, "STATUS")
                 && strcasecmp(cmd, "SERVICE"))) {
        fprintf(stderr, "usage: UPDATE CHECK|DOWNLOAD|STATUS|SERVICE [/URL BASE] [/CHANNEL NAME] [/CERTS FILE] "
                "[/RESOLVE N:A] [/EVERY HOURS] [/FIRST MINUTES]\n");
        return 2;
    }
    if (base[strlen(base) - 1] != '/' && strlen(base) + 1 < sizeof base)
        strcat(base, "/");
    for (i = 0; channel[i]; i++)                /* (a channel is a word: no folder of the URL's) */
        if (!isalnum((unsigned char)channel[i])) {
            printf("UPDATE failed: a channel is letters and digits: %s\n", channel);
            return 1;
        }
    if (glos_init("UPDATE", "", "") != 0) {
        printf("UPDATE failed: %s\n", glos_running() ? "GLOS refused it as an app" : "this needs GLOS");
        return 1;
    }
    snprintf(home, sizeof home, "%s", glos_home());
    if (home[0] && home[strlen(home) - 1] == '\\')
        home[strlen(home) - 1] = 0;
    if (!certs) {
        snprintf(own_certs, sizeof own_certs, "%s\\%s", home, TLS_CERTS);
        certs = own_certs;
    }
    if (!strcasecmp(cmd, "STATUS"))
        return status();
    if (!strcasecmp(cmd, "SERVICE"))
        return service(first, every ? every : 24);
    if (check(folder, sizeof folder, &bytes, &differ, why, sizeof why) != 0) {
        checked("failed", why);
        printf("UPDATE failed: %s\n", why);
        return 1;
    }
    memset(&v, 0, sizeof v);
    v.size = sizeof v;
    glos_version(&v);
    if (!differ) {
        checked("up-to-date", 0);
        printf("UPDATE current version=%s build=%s\n", version, build);
        return 0;
    }
    if (!strcasecmp(cmd, "CHECK")) {
        for (i = 0; i < nfiles; i++)
            if (files[i].differs)
                printf("UPDATE file %s bytes=%lu kind=%s\n", files[i].path, files[i].size, files[i].kind);
        if (notes[0])
            printf("UPDATE notes %s\n", notes);
        checked("available", version);
        printf("UPDATE available version=%s build=%s files=%d bytes=%lu (from build=%s)\n", version, build, differ,
               bytes, v.build[0] ? v.build : "unknown");
        return 0;
    }
    if (download(folder, why, sizeof why, &bytes, &n) != 0) {
        checked("failed", why);
        printf("UPDATE failed: %s\n", why);
        return 1;
    }
    checked("staged", version);
    printf("UPDATE downloaded version=%s files=%d bytes=%lu folder=%s\\UPDATE\\%s\n", version, n, bytes, home, version);
    return 0;
}
