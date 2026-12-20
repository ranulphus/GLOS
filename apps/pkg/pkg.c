/* PKG: GLOS's packages (M10 step E, PRD D58): installed from signed sources,
 * removed exactly. For the terminal and SSH.
 *
 *   PKG SOURCES                 the sources and how they're trusted
 *   PKG LIST [-I]               what can be installed (-I: what is)
 *   PKG INSTALL NAME...         from the first source that has it
 *   PKG REMOVE NAME...
 *   PKG UPGRADE [NAME...]       installed packages a source has newer
 *   options: --certs FILE, --resolve NAME:ADDRESS (as FETCH's)
 *
 * A GLOS source is a URL with INDEX.TXT, INDEX.SIG and the zips; INDEX.SIG
 * must be the Ed25519 signature over INDEX.TXT's bytes by a key in
 * KEYS\PKG\*.PUB, and each zip's size and SHA-256 must be INDEX.TXT's. A
 * FreeDOS source (its repositories' index.lst and zips) is unsigned: trusted
 * through HTTPS and its CRC-32 alone, and said so. Everything is under
 * GLOS's folder (PKG.EXE's; GLOSPKG in the environment names another):
 * PKG\SOURCES.TXT ("glos URL" or "freedos URL" a line), PKG\NAME.LST (what a
 * package put where, and its profile's keys), KEYS\PKG\, CERTS.DAT. A
 * GLOS package goes where its GLOSPKG.INI says (\APPS\NAME by default); a
 * FreeDOS one under DOSDIR (\FREEDOS), its sources left out: both on the
 * drive DOS started from, or on GLOS's own when that one is a floppy.
 *
 * (The shared toolkit's S9, docs/v1/shared-toolkit-plan.md) A GLOS package
 * whose programs are built with GLOS's shared toolkit says the GUI.SHL they
 * need, "needs = GUI-1.N" in its GLOSPKG.INI and the last field of its index
 * line (tools/pkg/pkg.py make and index write both). PKG asks MODULES' INFO
 * which library this GLOS has, and refuses an install or upgrade on an older
 * one with the line the program itself would say (sdk/gui/stub.c's): from
 * the index before anything is fetched, and from the package's own
 * GLOSPKG.INI once read (a file on this PC; an index made before it). */
#include <ctype.h>
#include <stdarg.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "bearssl.h"
#include "crypto_sign_ed25519.h"
#include "sshbuf.h"
#include <glos/glos.h>
#include <glos/http.h>
#include <glos/tls.h>

#include "pkg.h"
#include "sigcheck.h"

#define MAX_DOWNLOAD (16L << 20)
#define MAX_PKGS 512

static char base[260];                  /* GLOS's folder */
static int windowed;

/* (The window's work runs on a worker's thread, win.c's task: one piece of work at a time, which has every static
   here to itself while it runs. The commands run here, at once, and ask the window nothing.) */
static int stopped(void) { return windowed && pkg_cancelled(); }

/* A message: on stdout, and on the window's status line when there is one. */
void pkg_say(const char *fmt, ...)
{
    char line[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    fputs(line, stdout);
    fflush(stdout);
    if (windowed) {
        line[strcspn(line, "\n")] = 0;
        pkg_status(strncmp(line, "PKG ", 4) ? (strncmp(line, "PKG: ", 5) ? line : line + 5) : line + 4);
    }
}
static const char *certs_opt, *resolve_opt;
static struct tls_anchors anchors;
static int anchors_loaded;

struct src {
    int freedos;
    char url[300];
    int signed_by;                      /* (GLOS: the index checked) */
    char key[64];
    int local;                          /* a file on this PC (PKG INSTALL PATH): no index, no signature */
};

struct avail {
    char name[16], version[32], file[64], summary[100], sha[65];
    char needs[64];                     /* (a GLOS package's: the shared libraries its programs need, "GUI-1.0") */
    unsigned long size, crc;
    const struct src *src;
};

static struct src srcs[16];
static int nsrc;
static struct avail av[MAX_PKGS];
static int nav;

/* ---- downloads */

struct mem {
    unsigned char *p;
    size_t n, room;
    int too_big;
    int cut;                            /* the window's Cancel: the download let go of (it is in memory alone) */
};

static int mem_put(void *arg, const void *d, unsigned n)
{
    struct mem *m = arg;
    if (stopped()) {
        m->cut = 1;
        return -1;
    }
    if (m->n + n > (size_t)MAX_DOWNLOAD) {
        m->too_big = 1;
        return -1;
    }
    if (m->n + n > m->room) {
        size_t room = (m->n + n) * 2 + 4096;
        unsigned char *p = realloc(m->p, room);
        if (!p)
            return -1;
        m->p = p, m->room = room;
    }
    memcpy(m->p + m->n, d, n);
    m->n += n;
    return 0;
}

static void got_some(void *arg, unsigned long got, unsigned long total)
{
    (void)arg;
    pkg_progress(got, total);
}

/* url's body into m: 0; or -1 and why (the window's Cancel too: stopped() says so; what came is let go of). */
static int download(const char *url, struct mem *m, char *why, size_t room)
{
    struct http_get g;
    memset(m, 0, sizeof *m);
    if (stopped()) {
        snprintf(why, room, "%s: cancelled", url);
        return -1;
    }
    if (!strncmp(url, "https://", 8) && !anchors_loaded) {
        char path[300];
        snprintf(path, sizeof path, "%s\\CERTS.DAT", base);
        if (tls_anchors_load(&anchors, certs_opt ? certs_opt : getenv("GLOSCERTS") ? getenv("GLOSCERTS") : path)
            != 0) {
            snprintf(why, room, "no trust anchors (%s)", certs_opt ? certs_opt : path);
            return -1;
        }
        anchors_loaded = 1;
    }
    memset(&g, 0, sizeof g);
    g.url = url;
    g.anchors = &anchors;
    g.resolve = resolve_opt;
    g.body = mem_put;
    g.progress = windowed ? got_some : 0;
    g.arg = m;
    if (windowed)
        pkg_progress(0, 0);
    if (http_get(&g) != 0) {
        snprintf(why, room, "%s: %s", url, m->cut ? "cancelled" : m->too_big ? "too big" : g.why);
        free(m->p);
        m->p = 0;
        return -1;
    }
    return 0;
}

/* ---- sources */

static void join(char *out, size_t room, const char *url, const char *file)
{
    snprintf(out, room, "%s%s%s", url, url[0] && url[strlen(url) - 1] == '/' ? "" : "/", file);
}

static void load_sources(void)
{
    char path[300], line[400];
    FILE *f;
    snprintf(path, sizeof path, "%s\\PKG\\SOURCES.TXT", base);
    nsrc = 0;
    if ((f = fopen(path, "r")) != NULL) {
        while (fgets(line, sizeof line, f) && nsrc < 16) {
            char kind[16], url[300];
            if (line[0] == '#' || sscanf(line, "%15s %299s", kind, url) != 2)
                continue;
            srcs[nsrc].freedos = !strcmp(kind, "freedos");
            if (!srcs[nsrc].freedos && strcmp(kind, "glos"))
                continue;
            snprintf(srcs[nsrc].url, sizeof srcs[nsrc].url, "%s", url);
            nsrc++;
        }
        fclose(f);
        return;
    }
    /* (none written: GLOS's own and FreeDOS 1.4's base and utilities) */
    snprintf(srcs[0].url, sizeof srcs[0].url, "https://raw.githubusercontent.com/ranulphus/glos-packages/main/");
    srcs[1].freedos = srcs[2].freedos = 1;
    snprintf(srcs[1].url, sizeof srcs[1].url, "https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.4/base/");
    snprintf(srcs[2].url, sizeof srcs[2].url, "https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.4/util/");
    nsrc = 3;
}

/* INDEX.SIG against the keys in KEYS\PKG: the key's comment into who, 0; or -1 (apps/shared/sigcheck.c). */
static int check_signature(const unsigned char *text, size_t n, const char *sigline, char *who, size_t room)
{
    char kdir[300];
    snprintf(kdir, sizeof kdir, "%s\\KEYS\\PKG", base);
    return sig_check(kdir, text, n, sigline, who, room);
}

static void add_glos(struct src *s, char *text)
{
    char *line = strtok(text, "\n");
    if (!line || strncmp(line, "GLOS-PKG-INDEX 1", 16))
        return;
    while ((line = strtok(NULL, "\n")) != NULL && nav < MAX_PKGS) {
        char *f[7];                     /* (NAME VERSION SIZE SHA256 FILE SUMMARY, and NEEDS when it has one) */
        int i;
        for (i = 0; i < 7; i++) {
            f[i] = line;
            line = strchr(line, '\t');
            if (!line && i < 5)
                break;
            if (line)
                *line++ = 0;
            else
                line = f[i] + strlen(f[i]);
        }
        if (i < 5)
            continue;
        snprintf(av[nav].name, sizeof av[nav].name, "%s", f[0]);
        snprintf(av[nav].version, sizeof av[nav].version, "%s", f[1]);
        av[nav].size = strtoul(f[2], 0, 10);
        snprintf(av[nav].sha, sizeof av[nav].sha, "%s", f[3]);
        snprintf(av[nav].file, sizeof av[nav].file, "%s", f[4]);
        snprintf(av[nav].summary, sizeof av[nav].summary, "%s", f[5]);
        av[nav].summary[strcspn(av[nav].summary, "\r")] = 0;
        snprintf(av[nav].needs, sizeof av[nav].needs, "%s", f[6]);
        av[nav].needs[strcspn(av[nav].needs, "\r")] = 0;
        av[nav].src = s;
        nav++;
    }
}

static void add_freedos(struct src *s, char *text)
{
    char *line = strtok(text, "\n");
    if (!line || strncmp(line, "FD-REPOv1", 9))
        return;
    while ((line = strtok(NULL, "\n")) != NULL && nav < MAX_PKGS) {
        char name[64], version[64], *p = line, *t[4];
        int i;
        for (i = 0; i < 4 && p; i++) {
            t[i] = p;
            p = strchr(p, '\t');
            if (p)
                *p++ = 0;
        }
        if (i < 4)
            continue;
        snprintf(name, sizeof name, "%s", t[0]);
        snprintf(version, sizeof version, "%s", t[1]);
        for (p = name; *p; p++)
            *p = (char)toupper((unsigned char)*p);
        if (strlen(name) > 8)
            continue;
        snprintf(av[nav].name, sizeof av[nav].name, "%s", name);
        snprintf(av[nav].version, sizeof av[nav].version, "%s", version);
        snprintf(av[nav].summary, sizeof av[nav].summary, "%s", t[2]);
        av[nav].crc = strtoul(t[3], 0, 16);
        snprintf(av[nav].file, sizeof av[nav].file, "%s.zip", t[0]);
        av[nav].src = s;
        nav++;
    }
}

/* Every source's index read (a source that fails is said and passed over): 0; 1 if the window's Cancel stopped it,
   with what was read so far in the list. */
static int load_indexes(int quiet)
{
    int i;
    nav = 0;
    for (i = 0; i < nsrc; i++) {
        struct src *s = &srcs[i];
        char url[400], why[200];
        struct mem m, sig;
        join(url, sizeof url, s->url, s->freedos ? "index.lst" : "INDEX.TXT");
        if (download(url, &m, why, sizeof why) != 0) {
            if (stopped())
                return 1;
            if (!quiet)
                pkg_say("PKG: %s\n", why);
            continue;
        }
        if (s->freedos) {
            mem_put(&m, "", 1);
            add_freedos(s, (char *)m.p);
        } else {
            join(url, sizeof url, s->url, "INDEX.SIG");
            if (download(url, &sig, why, sizeof why) != 0) {
                if (stopped()) {
                    free(m.p);
                    return 1;
                }
                pkg_say("PKG: %s: no signature: passed over\n", s->url);
            } else {
                mem_put(&sig, "", 1);
                if (check_signature(m.p, m.n, (char *)sig.p, s->key, sizeof s->key) != 0) {
                    pkg_say("PKG: %s: the index isn't signed by a key in %s\\KEYS\\PKG: passed over\n", s->url, base);
                } else {
                    s->signed_by = 1;
                    mem_put(&m, "", 1);
                    add_glos(s, (char *)m.p);
                }
                free(sig.p);
            }
        }
        free(m.p);
    }
    return 0;
}

/* ---- versions */

static int vcmp(const char *a, const char *b)
{
    while (*a || *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            unsigned long x = strtoul(a, (char **)&a, 10), y = strtoul(b, (char **)&b, 10);
            if (x != y)
                return x < y ? -1 : 1;
        } else {
            int x = (unsigned char)*a, y = (unsigned char)*b;
            if (x != y)
                return x < y ? -1 : 1;
            if (*a) a++;
            if (*b) b++;
        }
    }
    return 0;
}

static const struct avail *best(const char *name)
{
    const struct avail *b = 0;
    int i;
    for (i = 0; i < nav; i++)
        if (!strcasecmp(av[i].name, name) && (!b || (b->src->freedos && !av[i].src->freedos)
                                               || (b->src == av[i].src && vcmp(av[i].version, b->version) > 0)))
            b = &av[i];
    return b;
}

/* ---- what is installed */

static void list_path(char *out, size_t room, const char *name)
{
    snprintf(out, room, "%s\\PKG\\%s.LST", base, name);
}

/* The installed version into out: 1, or 0 if it isn't installed; 2 if it came from a file on this PC (a
   "local" package: its list says so). */
static int installed(const char *name, char *version, size_t room)
{
    char path[300], line[300];
    FILE *f;
    int local = 0;
    list_path(path, sizeof path, name);
    if (!(f = fopen(path, "r")))
        return 0;
    version[0] = 0;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "version ", 8))
            snprintf(version, room, "%.*s", (int)strcspn(line + 8, "\r\n"), line + 8);
        if (!strncmp(line, "source local ", 13))
            local = 1;
    }
    fclose(f);
    return local ? 2 : 1;
}

static void mkdirs(const char *path)          /* each folder of path (a file's) made */
{
    char p[300];
    char *s;
    snprintf(p, sizeof p, "%s", path);
    for (s = p + 3; (s = strchr(s, '\\')) != NULL; s++) {
        *s = 0;
        mkdir(p, 0777);
        *s = '\\';
    }
}

static int remove_pkg(const char *name, int quiet)
{
    char path[300], line[400], dirs[64][260];
    int nd = 0, files = 0, keys = 0, i;
    FILE *f;
    list_path(path, sizeof path, name);
    if (!(f = fopen(path, "r"))) {
        pkg_say("PKG: %s isn't installed\n", name);
        return 1;
    }
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "file ", 5)) {
            if (remove(line + 5) == 0 || errno == ENOENT)
                files++;
        } else if (!strncmp(line, "dir ", 4) && nd < 64) {
            snprintf(dirs[nd++], sizeof dirs[0], "%s", line + 4);
        } else if (!strncmp(line, "cfg ", 4)) {
            char *sec = line + 4, *key = strchr(sec, '\t');
            if (key) {
                *key++ = 0;
                if (glos_setting_set(sec, key, 0, 0, 0, 0) == 0)
                    keys++;
            }
        }
    }
    fclose(f);
    for (i = nd - 1; i >= 0; i--)               /* (deepest first: they were written in the order made) */
        rmdir(dirs[i]);
    remove(path);
    if (!quiet)
        pkg_say("PKG removed %s: %d files, %d settings\n", name, files, keys);
    return 0;
}

static unsigned char *fetch_zip(const struct avail *a, size_t *n, char *why, size_t room)
{
    char url[400];
    struct mem m;
    join(url, sizeof url, a->src->url, a->file);
    if (download(url, &m, why, room) != 0)
        return 0;
    if (a->src->freedos) {
        if (pkg_crc32(0, m.p, m.n) != a->crc) {
            snprintf(why, room, "%s: its CRC-32 isn't the index's", a->file);
            free(m.p);
            return 0;
        }
    } else {
        br_sha256_context h;
        unsigned char sum[32];
        char hex[65];
        int i;
        br_sha256_init(&h);
        br_sha256_update(&h, m.p, m.n);
        br_sha256_out(&h, sum);
        for (i = 0; i < 32; i++)
            sprintf(hex + 2 * i, "%02x", sum[i]);
        if (m.n != a->size || strcmp(hex, a->sha)) {
            snprintf(why, room, "%s: its size or SHA-256 isn't the signed index's: refused", a->file);
            free(m.p);
            return 0;
        }
    }
    *n = m.n;
    return m.p;
}

/* GLOSPKG.INI: [package]'s dir, and each [program X] key into the list (cfg lines) as set. */
static int apply_manifest(const char *ini, char *dir, size_t room, FILE *lst, int dry, char *why, size_t wroom)
{
    char copy[8192], *line, section[64] = "";
    snprintf(copy, sizeof copy, "%s", ini);
    for (line = strtok(copy, "\n"); line; line = strtok(NULL, "\n")) {
        char *eq, *k, *v, *e;
        line[strcspn(line, "\r")] = 0;
        while (*line == ' ' || *line == '\t')
            line++;
        if (!*line || *line == ';' || *line == '#')
            continue;
        if (*line == '[') {
            snprintf(section, sizeof section, "%.*s", (int)strcspn(line + 1, "]"), line + 1);
            continue;
        }
        if (!(eq = strchr(line, '=')))
            continue;
        *eq = 0;
        k = line, v = eq + 1;
        for (e = k + strlen(k); e > k && (e[-1] == ' ' || e[-1] == '\t'); e--) ;
        *e = 0;
        while (*v == ' ' || *v == '\t')
            v++;
        if (!strcasecmp(section, "package")) {
            if (!strcasecmp(k, "dir"))
                snprintf(dir, room, "%s", v);
        } else if (!strncasecmp(section, "program ", 8) && !dry) {
            char sec[80];
            int i;
            snprintf(sec, sizeof sec, "program %s", section + 8);
            for (i = 8; sec[i]; i++)
                sec[i] = (char)toupper((unsigned char)sec[i]);
            if (glos_setting_set(sec, k, v, 0, why, (unsigned)wroom) != 0) {
                return -1;
            }
            fprintf(lst, "cfg %s\t%s\n", sec, k);
        }
    }
    return 0;
}

/* A "local" package: one built on this PC and installed from its file (PKG INSTALL C:\\WORK\\NOTES.ZIP), with no
   source's index and no signature: it is trusted because the user named the file, and its list says "local".
   What names a file and not a package: a drive, a folder, or .ZIP. */
static struct src local_src;
static struct avail local_av;

static int is_file(const char *s)
{
    size_t l = strlen(s);
    return strpbrk(s, ":\\/") != NULL || (l > 4 && !strcasecmp(s + l - 4, ".ZIP"));
}

/* The file read, and its package's name and version from its GLOSPKG.INI: the package (and its bytes, the
   caller's to free), or NULL with why. */
static const struct avail *local_pkg(const char *path, unsigned char **zip, size_t *n, char *why, size_t room)
{
    static struct zip z;
    const struct zip_entry *e;
    char *ini, *line, section[64] = "";
    unsigned char *data;
    const char *file = path;
    FILE *f;
    long size;
    size_t i;
    if (!(f = fopen(path, "rb"))) {
        snprintf(why, room, "%s: no such file", path);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0 || size > 16L * 1024 * 1024 || !(data = malloc((size_t)size)) || fread(data, 1, (size_t)size, f) != (size_t)size) {
        fclose(f);
        snprintf(why, room, "%s: can't be read (16 MB at most)", path);
        return NULL;
    }
    fclose(f);
    if (zip_open(&z, data, (size_t)size, why, room) != 0) {
        free(data);
        return NULL;
    }
    if (!(e = zip_find(&z, "GLOSPKG.INI")) || !(ini = (char *)zip_read(&z, e, why, room))) {
        if (!e)
            snprintf(why, room, "%s: no GLOSPKG.INI: not a GLOS package", path);
        free(data);
        return NULL;
    }
    ini = realloc(ini, e->usize + 1);
    ini[e->usize] = 0;
    memset(&local_av, 0, sizeof local_av);
    for (line = strtok(ini, "\n"); line; line = strtok(NULL, "\n")) {
        char *eq, *k, *v, *end;
        line[strcspn(line, "\r")] = 0;
        while (*line == ' ' || *line == '\t')
            line++;
        if (*line == '[') {
            snprintf(section, sizeof section, "%.*s", (int)strcspn(line + 1, "]"), line + 1);
            continue;
        }
        if (strcasecmp(section, "package") || !(eq = strchr(line, '=')))
            continue;
        *eq = 0;
        k = line, v = eq + 1;
        for (end = k + strlen(k); end > k && (end[-1] == ' ' || end[-1] == '\t'); end--) ;
        *end = 0;
        while (*v == ' ' || *v == '\t')
            v++;
        if (!strcasecmp(k, "name"))
            snprintf(local_av.name, sizeof local_av.name, "%s", v);
        else if (!strcasecmp(k, "version"))
            snprintf(local_av.version, sizeof local_av.version, "%s", v);
        else if (!strcasecmp(k, "summary"))
            snprintf(local_av.summary, sizeof local_av.summary, "%s", v);
        else if (!strcasecmp(k, "needs"))
            snprintf(local_av.needs, sizeof local_av.needs, "%s", v);
    }
    free(ini);
    for (i = 0; local_av.name[i]; i++) {
        local_av.name[i] = (char)toupper((unsigned char)local_av.name[i]);
        if (!isalnum((unsigned char)local_av.name[i]) && local_av.name[i] != '_')
            local_av.name[0] = 0;
    }
    if (!local_av.name[0] || strlen(local_av.name) > 8 || !local_av.version[0]) {
        snprintf(why, room, "%s: its GLOSPKG.INI wants a name of 8 letters or digits, and a version", path);
        free(data);
        return NULL;
    }
    for (i = 0; path[i]; i++)
        if (path[i] == '\\' || path[i] == '/' || path[i] == ':')
            file = path + i + 1;
    snprintf(local_av.file, sizeof local_av.file, "%s", file);
    memset(&local_src, 0, sizeof local_src);
    local_src.local = 1;
    snprintf(local_src.url, sizeof local_src.url, "%s", path);
    for (i = 0; local_src.url[i]; i++)
        local_src.url[i] = local_src.url[i] == '/' ? '\\' : (char)toupper((unsigned char)local_src.url[i]);
    local_av.src = &local_src;
    local_av.size = (unsigned long)size;
    *zip = data;
    *n = (size_t)size;
    return &local_av;
}

/* Where packages go by default: the root of the drive DOS started from; of the drive GLOS runs from when that is
   a floppy (A: or B:), which has no room for them and is often taken out again (the owner, 2026-11-14). No drive
   is C: by name. */
static const char *install_root(void)
{
    static char root[4];
    const char *boot = glos_boot_root(), *home = glos_home();
    int floppy = (boot[0] | 32) == 'a' || (boot[0] | 32) == 'b';
    snprintf(root, sizeof root, "%c:\\", floppy && home[0] && home[1] == ':' ? home[0] : boot[0]);
    return root;
}

/* A package to be installed: read and checked, every entry of it, before anything is written (prepare); then written
   (commit). The window's Cancel is heeded while it downloads and while it is checked (nothing written yet: what came
   is let go of), and between its files as they are written (those written so far, and the folders made for them,
   taken away again by its list, as PKG REMOVE takes them: the package not installed). */
struct prep {
    const struct avail *a;
    unsigned char *zip;
    size_t n;
    char *ini;                          /* (a GLOS package's GLOSPKG.INI) */
    char dir[260];                      /* where it goes */
};
static struct zip z;                    /* (the package's entries: one package at a time) */

static void prep_free(struct prep *p)
{
    free(p->zip);
    free(p->ini);
    p->zip = 0, p->ini = 0;
}

static int skipped(const struct prep *p, const struct zip_entry *e)    /* not one of the files written */
{
    return e->dir || !strcmp(e->name, "GLOSPKG.INI") || (p->a->src->freedos && !strncmp(e->name, "SOURCE\\", 7));
}

/* ---- the shared libraries a package needs (the shared toolkit's S9) */

/* needs ("GUI-1.0", words apart, as GLOSPKG.INI's needs and the index's last field have it) against the libraries this
   GLOS has (MODULES' INFO, any program's): 0 if it has each, at the same major and that minor or later; 1 refused, said
   with the line the program would say itself (sdk/gui/stub.c's, under the package's name, the toolkit's words for
   GUI). A word PKG can't read is passed over (a later pkg.py's). Without GLOS (PKG from plain DOS, installing for a
   GLOS to come) nothing is asked: that GLOS's own MAP says it when the program starts. */
static int needs_refused(const char *pkg, const char *needs)
{
    char word[24], what[40], line[300];
    const char *p = needs;
    unsigned major, minor;
    int n, r;

    while (glos_running() && sscanf(p, " %23[^ ,]%n", word, &n) == 1) {
        struct glos_mod_info in;
        char *dash = strrchr(word, '-');
        p += n;
        while (*p == ',' || *p == ' ')
            p++;
        if (!dash || dash == word || dash - word > 8 || sscanf(dash + 1, "%u.%u", &major, &minor) != 2)
            continue;
        *dash = 0;
        memset(&in, 0, sizeof in);
        in.size = sizeof in;
        snprintf(in.name, sizeof in.name, "%s", word);
        if (!strcasecmp(word, "GUI"))
            snprintf(what, sizeof what, "GLOS's toolkit");
        else
            snprintf(what, sizeof what, "GLOS's library %s", word);
        r = glos_call(GLOS_MOD_INFO, &in);
        if (r == 0 && in.major == major && in.minor >= minor)
            continue;
        if (r == GLOS_E_FUNCTION)               /* (a GLOS before shared libraries, API 2.32) */
            snprintf(line, sizeof line, "%s needs %s %u.%u or later; this GLOS has none. Update GLOS.", pkg, what,
                     major, minor);
        else if (r != 0)                        /* (GLOS_E_NOT_FOUND, GLOS_E_DAMAGED: NAME.SHL missing or damaged) */
            snprintf(line, sizeof line, "%s needs %s, %s.SHL in GLOS's folder, and it is missing or damaged. "
                     "Reinstall GLOS.", pkg, what, word);
        else
            snprintf(line, sizeof line, "%s needs %s %u.%u or later; this GLOS has %u.%u. Update GLOS.", pkg, what,
                     major, minor, in.major, in.minor);
        pkg_say("PKG: %s\n", line);
        return 1;
    }
    return 0;
}

/* GLOSPKG.INI's [package] needs into out ("" when it has none). */
static void ini_needs(const char *ini, char *out, size_t room)
{
    char section[64] = "", line[300];
    const char *p = ini, *e;
    out[0] = 0;
    while (*p) {
        size_t n = strcspn(p, "\n");
        char *k, *v, *eq, *end;
        snprintf(line, sizeof line, "%.*s", (int)(n < sizeof line ? n : sizeof line - 1), p);
        p += n + (p[n] == '\n');
        line[strcspn(line, "\r")] = 0;
        for (k = line; *k == ' ' || *k == '\t'; k++) ;
        if (*k == '[') {
            e = strchr(k + 1, ']');
            snprintf(section, sizeof section, "%.*s", (int)(e ? e - k - 1 : (long)strlen(k + 1)), k + 1);
            continue;
        }
        if (strcasecmp(section, "package") || !(eq = strchr(k, '=')))
            continue;
        *eq = 0;
        for (end = eq; end > k && (end[-1] == ' ' || end[-1] == '\t'); end--) ;
        *end = 0;
        for (v = eq + 1; *v == ' ' || *v == '\t'; v++) ;
        if (!strcasecmp(k, "needs"))
            snprintf(out, room, "%s", v);
    }
}

/* name's package (a file's, or the best a source has) fetched, opened and checked: 0; 1 refused (said); 2 the window's
   Cancel (not said: p->a is the package). An upgrade's (the installed one still there) isn't refused for that. */
static int prepare(const char *name, int upgrade, struct prep *p)
{
    char why[300], ver[32];
    int local = is_file(name), i;
    memset(p, 0, sizeof *p);
    p->a = local ? local_pkg(name, &p->zip, &p->n, why, sizeof why) : best(name);
    if (!p->a) {
        if (local)
            pkg_say("PKG: %s\n", why);
        else
            pkg_say("PKG: no source has %s\n", name);
        return 1;
    }
    if (!upgrade && installed(p->a->name, ver, sizeof ver)) {
        pkg_say("PKG: %s %s is installed already%s\n", p->a->name, ver,
               local ? " (PKG REMOVE it first)" : vcmp(p->a->version, ver) > 0 ? " (PKG UPGRADE for the newer one)" : "");
        prep_free(p);
        return 1;
    }
    if (needs_refused(p->a->name, p->a->needs)) {      /* (the index's, or a file's GLOSPKG.INI's: nothing fetched) */
        prep_free(p);
        return 1;
    }
    if (!local && !(p->zip = fetch_zip(p->a, &p->n, why, sizeof why))) {
        if (stopped())
            return 2;
        pkg_say("PKG: %s\n", why);
        return 1;
    }
    if (zip_open(&z, p->zip, p->n, why, sizeof why) != 0) {
        pkg_say("PKG: %s: %s\n", p->a->file, why);
        prep_free(p);
        return 1;
    }
    if (p->a->src->freedos) {
        const char *d = getenv("DOSDIR");
        if (d && *d)
            snprintf(p->dir, sizeof p->dir, "%s", d);
        else                                    /* (FreeDOS's own folder) */
            snprintf(p->dir, sizeof p->dir, "%sFREEDOS", install_root());
    } else {
        const struct zip_entry *e = zip_find(&z, "GLOSPKG.INI");
        if (!e || !(p->ini = (char *)zip_read(&z, e, why, sizeof why))) {
            pkg_say("PKG: %s: no GLOSPKG.INI%s%s\n", p->a->file, e ? ": " : "", e ? why : "");
            prep_free(p);
            return 1;
        }
        p->ini = realloc(p->ini, e->usize + 1);
        p->ini[e->usize] = 0;
        {                                       /* (its own GLOSPKG.INI's needs: an index made before them hasn't) */
            char needs[sizeof p->a->needs];
            ini_needs(p->ini, needs, sizeof needs);
            if (strcmp(needs, p->a->needs) && needs_refused(p->a->name, needs)) {
                prep_free(p);
                return 1;
            }
        }
        snprintf(p->dir, sizeof p->dir, "%sAPPS\\%s", install_root(), p->a->name);
        apply_manifest(p->ini, p->dir, sizeof p->dir, 0, 1, why, sizeof why);
    }
    for (i = 0; i < z.n; i++) {                 /* every entry read and checked before anything is written */
        unsigned char *d;
        if (skipped(p, &z.e[i]))
            continue;
        if (stopped()) {
            prep_free(p);
            return 2;
        }
        if (!(d = zip_read(&z, &z.e[i], why, sizeof why))) {
            pkg_say("PKG: %s: %s: refused\n", p->a->file, why);
            prep_free(p);
            return 1;
        }
        free(d);
    }
    return 0;
}

/* p's files written where it goes, each in its list as it is (so that PKG REMOVE takes away exactly what was written,
   however far it got), then its settings: 0; 1 (said); 2 the window's Cancel between two files (may_cut): its list
   has what was written, and no setting, for the caller to take away (remove_pkg: not from here, whose folders' list
   is as large as remove_pkg's, on a worker's stack). p freed. */
static int commit(struct prep *p, int quiet, int may_cut)
{
    const struct avail *a = p->a;
    char why[300], lpath[300];
    FILE *lst;
    int i, files = 0, cut = 0;
    snprintf(lpath, sizeof lpath, "%s\\PKG\\X", base);
    mkdirs(lpath);
    list_path(lpath, sizeof lpath, a->name);
    if (!(lst = fopen(lpath, "w"))) {
        pkg_say("PKG: can't write %s\n", lpath);
        prep_free(p);
        return 1;
    }
    fprintf(lst, "GLOS-PKG-LIST 1\nname %s\nversion %s\nsource %s %s\n", a->name, a->version,
            a->src->local ? "local" : a->src->freedos ? "freedos" : "glos", a->src->url);
    {
        char path[300], made[64][260];
        int nm = 0, j;
        snprintf(path, sizeof path, "%s\\X", p->dir);   /* the folders made, outermost first, for the list (and removal) */
        for (j = 3; path[j]; j++)
            if (path[j] == '\\') {
                struct stat st;
                path[j] = 0;
                if (stat(path, &st) != 0 && nm < 64) {
                    mkdir(path, 0777);
                    snprintf(made[nm++], sizeof made[0], "%s", path);
                }
                path[j] = '\\';
            }
        for (i = 0; i < z.n; i++) {
            const struct zip_entry *e = &z.e[i];
            unsigned char *d;
            FILE *f;
            if (skipped(p, e))
                continue;
            if (may_cut && stopped()) {
                cut = 1;
                break;
            }
            snprintf(path, sizeof path, "%s\\%s", p->dir, e->name);
            for (j = (int)strlen(p->dir) + 1; path[j]; j++)    /* its folders inside the package's */
                if (path[j] == '\\') {
                    struct stat st;
                    path[j] = 0;
                    if (stat(path, &st) != 0 && nm < 64) {
                        mkdir(path, 0777);
                        snprintf(made[nm++], sizeof made[0], "%s", path);
                    }
                    path[j] = '\\';
                }
            if ((f = fopen(path, "rb")) != NULL) {
                fclose(f);
                pkg_say("PKG: %s is there already: left as it is, not the package's\n", path);
                continue;
            }
            d = zip_read(&z, e, why, sizeof why);
            if (!d || !(f = fopen(path, "wb")) || fwrite(d, 1, e->usize, f) != e->usize || fclose(f) != 0) {
                pkg_say("PKG: can't write %s\n", path);
                free(d);
                continue;
            }
            free(d);
            fprintf(lst, "file %s\n", path);
            files++;
        }
        for (j = 0; j < nm; j++)
            fprintf(lst, "dir %s\n", made[j]);
    }
    if (cut) {                                  /* (no setting written yet: the list has the files and folders) */
        fclose(lst);
        prep_free(p);
        return 2;
    }
    if (p->ini && apply_manifest(p->ini, p->dir, sizeof p->dir, lst, 0, why, sizeof why) != 0)
        pkg_say("PKG: a setting refused: %s\n", why);
    fclose(lst);
    if (!quiet)
        pkg_say("PKG installed %s %s in %s: %d files (%s)\n", a->name, a->version, p->dir, files,
               a->src->local ? "local: from a file on this PC, not signed" : a->src->freedos
               ? "FreeDOS's, unsigned: trusted through HTTPS" : "signed");
    prep_free(p);
    return 0;
}

static int install(const char *name, int quiet)
{
    struct prep p;
    int r = prepare(name, 0, &p);
    if (r == 0 && (r = commit(&p, quiet, 1)) == 2)
        remove_pkg(p.a->name, 1);               /* (cut as it was written: what it wrote taken away again) */
    if (r == 2)
        pkg_say("PKG cancelled: %s not installed\n", p.a->name);
    prep_free(&p);
    return r ? 1 : 0;
}

/* Installed packages that a source has newer (names: those alone; n 0: all), each one's new version read and checked
   before its old one is removed (so that a download that fails, or the window's Cancel, leaves the old one there);
   once removed, the new one is written to its end. 0, or 1 if any failed. */
static int upgrade(char **names, int n)
{
    char ver[32];
    int i, j, rc = 0, any = 0;
    for (i = 0; i < nav; i++) {
        const struct avail *b;
        struct prep p;
        int how, wanted = n <= 0, r;
        for (j = 0; j < n; j++)
            wanted |= !strcasecmp(names[j], av[i].name);
        if (!wanted || !(how = installed(av[i].name, ver, sizeof ver)) || (b = best(av[i].name)) != &av[i]
            || vcmp(b->version, ver) <= 0)
            continue;
        if (how == 2) {                         /* (the user's own build stays until the user takes it away) */
            pkg_say("PKG %s is a local package: not upgraded from a source (PKG REMOVE it first)\n", av[i].name);
            continue;
        }
        any = 1;
        if (stopped()) {
            pkg_say("PKG cancelled: %s %s kept\n", b->name, ver);
            break;
        }
        pkg_say("PKG upgrading %s %s to %s\n", b->name, ver, b->version);
        r = prepare(b->name, 1, &p);
        if (r == 2) {
            pkg_say("PKG cancelled: %s %s kept\n", b->name, ver);
            break;
        }
        if (r == 0 && remove_pkg(b->name, 1) != 0)
            r = 1;
        if (r == 0)
            r = commit(&p, 0, 0);
        prep_free(&p);
        if (r != 0)
            rc = 1;
    }
    if (!any)
        pkg_say("PKG nothing to upgrade\n");
    return rc;
}

/* ---- for the window (win.c): each but the first two on its worker's thread */

int pkg_count(void) { return nav; }

void pkg_row(int i, const char **cells, char *inst, size_t room)
{
    cells[0] = av[i].name;
    cells[1] = av[i].version;
    int how = installed(av[i].name, inst, room);
    if (!how)
        inst[0] = 0;
    cells[2] = inst;
    cells[3] = how == 2 ? "local" : av[i].src->freedos ? "FreeDOS" : "signed";      /* (a local one installed: said so) */
    cells[4] = av[i].summary;
}

/* Every source read again: 0; 1 if cancelled, the list and the sources' state as they were. */
int pkg_reload(void)
{
    static struct src was_src[16];
    struct avail *was = nav ? malloc((size_t)nav * sizeof *was) : NULL;
    int was_n = nav;
    if (was)
        memcpy(was, av, (size_t)nav * sizeof *was);
    memcpy(was_src, srcs, sizeof srcs);
    if (load_indexes(0) == 0) {
        free(was);
        return 0;
    }
    nav = was ? was_n : 0;                      /* (no memory to keep the old list in: an empty one) */
    if (was)
        memcpy(av, was, (size_t)nav * sizeof *was);
    memcpy(srcs, was_src, sizeof srcs);
    free(was);
    pkg_say("PKG cancelled: the list as it was\n");
    return 1;
}

int pkg_install(const char *name) { return install(name, 0); }
int pkg_remove(const char *name) { return remove_pkg(name, 0); }
int pkg_upgrade_all(void) { return upgrade(NULL, 0); }

/* ---- the commands */

static int cmd_list(int inst_only)
{
    char path[300], ver[32];
    int i, n = 0;
    if (inst_only) {
        DIR *d;
        struct dirent *de;
        snprintf(path, sizeof path, "%s\\PKG", base);
        if ((d = opendir(path)) != NULL) {
            while ((de = readdir(d)) != NULL) {
                size_t l = strlen(de->d_name);
                char name[16];
                if (l < 5 || strcasecmp(de->d_name + l - 4, ".LST") || l - 4 >= sizeof name)
                    continue;
                snprintf(name, sizeof name, "%.*s", (int)(l - 4), de->d_name);
                for (i = 0; name[i]; i++)
                    name[i] = (char)toupper((unsigned char)name[i]);
                int how = installed(name, ver, sizeof ver);
                if (how) {
                    pkg_say("PKG installed %-8s %s%s\n", name, ver, how == 2 ? " (local)" : "");
                    n++;
                }
            }
            closedir(d);
        }
        pkg_say("PKG %d installed\n", n);
        return 0;
    }
    load_indexes(0);
    for (i = 0; i < nav; i++)
        pkg_say("PKG %-8s %-10s %s%s%s\n", av[i].name, av[i].version, av[i].summary,
               installed(av[i].name, ver, sizeof ver) ? " [installed]" : "", av[i].src->freedos ? " (FreeDOS)" : "");
    pkg_say("PKG %d available\n", nav);
    return 0;
}

int main(int argc, char **argv)
{
    const char *e = getenv("GLOSPKG");
    char *p;
    int i, rc = 0;
    if (e && *e) {
        snprintf(base, sizeof base, "%s", e);
    } else {
        snprintf(base, sizeof base, "%s", argv[0]);
        for (p = base; *p; p++)
            *p = *p == '/' ? '\\' : (char)toupper((unsigned char)*p);
        if ((p = strrchr(base, '\\')) != NULL)
            *p = 0;
        else
            snprintf(base, sizeof base, "%s", glos_home());
    }
    while (argc > 2 && argv[1][0] == '-') {
        if (!strcmp(argv[1], "--certs"))
            certs_opt = argv[2];
        else if (!strcmp(argv[1], "--resolve"))
            resolve_opt = argv[2];
        else
            break;
        argv += 2, argc -= 2;
    }
    if (argc < 2) {                             /* the window */
        windowed = 1;
        load_sources();
        return pkg_window(argc, argv);
    }
    for (p = argv[1]; *p; p++)
        *p = (char)toupper((unsigned char)*p);
    if (glos_init("PKG", "", "") != 0) {
        pkg_say("PKG: this needs GLOS\n");
        return 1;
    }
    load_sources();
    if (!strcmp(argv[1], "SOURCES")) {
        load_indexes(0);
        for (i = 0; i < nsrc; i++)
            pkg_say("PKG source %s %s %s%s\n", srcs[i].freedos ? "freedos" : "glos", srcs[i].url,
                   srcs[i].freedos ? "unsigned: trusted through HTTPS" : srcs[i].signed_by ? "signed by " : "not verified",
                   srcs[i].signed_by ? srcs[i].key : "");
    } else if (!strcmp(argv[1], "LIST")) {
        rc = cmd_list(argc > 2 && !strcasecmp(argv[2], "-I"));
    } else if (!strcmp(argv[1], "INSTALL") && argc > 2) {
        for (i = 2; i < argc && is_file(argv[i]); i++) ;        /* (files alone: no source is asked) */
        if (i < argc)
            load_indexes(1);
        for (i = 2; i < argc; i++)
            rc |= install(argv[i], 0);
    } else if (!strcmp(argv[1], "REMOVE") && argc > 2) {
        for (i = 2; i < argc; i++)
            rc |= remove_pkg(argv[i], 0);
    } else if (!strcmp(argv[1], "UPGRADE")) {
        load_indexes(1);
        rc = upgrade(argv + 2, argc - 2);
    } else {
        pkg_say("PKG: %s? (SOURCES, LIST, INSTALL, REMOVE, UPGRADE)\n", argv[1]);
        rc = 2;
    }
    return rc;
}
