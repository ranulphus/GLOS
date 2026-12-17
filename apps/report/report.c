/* REPORT: a report sent by hand to GLOS's server (docs/v1/update-plan.md 5; the owner, 2026-12-16: "the ability for
 * me to post log files to the server as reports, even when nothing has crashed ... about a particular device that
 * we are trying to add support for").
 *
 *   REPORT [/SAVE] [/URL URL] [/CERTS FILE] [/RESOLVE NAME:ADDRESS] [NOTE ...]
 *                                                           gather, keep a copy, send; the server's id said
 *   REPORT /SEND FILE                                       a kept report sent (again)
 *   REPORT /CRASH FILE                                      a crash report (CRASH\CRASHnnn.TXT) sent: kind crash,
 *                                                           that file, glos cpu and devices, the log; then moved to
 *                                                           CRASH\SENT (docs/v1/update-plan.md 5: asked each time,
 *                                                           the desktop's dialog runs this)
 *
 * It gathers, as text: the note; GLOS's log (SYS LOG); the shell's own words on the PC (glos cpu, mem, boot,
 * devices, pci and every function's configuration space, usb, audio, net, display, its modes and monitor, mtrr,
 * irq, pnp, temp, config); the CPU's CPUID leaves; the crash reports in GLOS's CRASH folder. GLOS.CFG's settings come
 * as `glos config` lists them, a program's env values left out (they are anyone's); the KEYS folder, PASSWD and the
 * secrets store are never read. A random install id (INSTALL.ID in GLOS's folder, made the first time) stands for
 * the PC: never its name or its network card's address. A copy is kept in GLOS's REPORTS folder (Lnnnn.TXT) before
 * anything is sent; /SAVE keeps it and sends nothing. Sent: POST https://updates.nulph.dev/glos/report, its id
 * answered (R-YYYYMMDD-NNNN) and added to REPORTS\SENT.TXT. At the end, a line:
 *
 *   REPORT sent id=R-20261216-0042 bytes=N file=C:\GLOS\REPORTS\L0003.TXT
 *   REPORT saved bytes=N file=...            (/SAVE)
 *   REPORT failed: WHY (kept: REPORT /SEND FILE sends it)
 *
 * Exit status 0, 1 (failed), 2 (usage). */
#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <glos/glos.h>
#include <glos/http.h>
#include <glos/tls.h>

#define URL_DEFAULT "https://updates.nulph.dev/glos/report"
#define MAX_REPORT (1024u * 1024u)
#define CMD_ROOM (96u * 1024u)                  /* a command's words at most */

static char *rep;                               /* the report as it is gathered */
static unsigned rep_len, rep_room;
static int quiet;

static void add(const char *s, unsigned n)
{
    if (rep_len + n + 1 > rep_room) {
        unsigned room = rep_room ? rep_room : 65536;
        char *p;
        while (rep_len + n + 1 > room)
            room *= 2;
        if (!(p = realloc(rep, room)))
            return;                             /* (out of memory: what fits is sent) */
        rep = p, rep_room = room;
    }
    memcpy(rep + rep_len, s, n);
    rep_len += n;
    rep[rep_len] = 0;
}

static void addf(const char *fmt, ...)
{
    char b[512];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n > 0)
        add(b, (unsigned)n < sizeof b ? (unsigned)n : sizeof b - 1);
}

static void section(const char *name)
{
    if (!quiet)
        fprintf(stderr, "REPORT: %s (%u bytes so far, room %u)\n", name, rep_len, rep_room);
    addf("\n=== %s\n", name);
}

static void add_text(const char *s, unsigned n)  /* (CRs out: the report's lines end in LF alone) */
{
    unsigned i, from = 0;
    for (i = 0; i < n; i++)
        if (s[i] == '\r') {
            add(s + from, i - from);
            from = i + 1;
        }
    add(s + from, n - from);
    if (n && s[n - 1] != '\n')
        add("\n", 1);
}

/* A shell line run with no terminal (JOB RUN, GLOS_RUN_SHELL): its words into buf, 0 if none came in 30 s. */
static unsigned shell(const char *line, char *buf, unsigned room)
{
    struct glos_job_status st;
    unsigned n = 0, t0 = glos_ticks();
    glos_handle j = glos_job_shell(line, 0, 0);
    int r;
    if (!j)
        return 0;
    for (;;) {
        while (n + 1 < room && (r = glos_job_read(j, GLOS_JOB_OUT, buf + n, room - 1 - n)) > 0)
            n += (unsigned)r;
        while (n + 1 < room && (r = glos_job_read(j, GLOS_JOB_ERR, buf + n, room - 1 - n)) > 0)
            n += (unsigned)r;
        if (glos_job_status(j, &st) != 0 || (st.state == GLOS_JS_DONE && !st.out && !st.err))
            break;
        if (glos_ticks() - t0 > 30000)
            break;
        glos_sleep(20);
    }
    glos_close(j);
    buf[n] = 0;
    return n;
}

static void command(const char *line, char *buf)
{
    unsigned n;
    section(line);
    n = shell(line, buf, CMD_ROOM);
    if (n)
        add_text(buf, n);
    else
        addf("(nothing: %d)\n", glos_error());
}

/* `glos config`, each program's env values left out (NAME=VALUE: the value anyone's). */
static void config(char *buf)
{
    unsigned n;
    char *l, *e;
    section("glos config");
    n = shell("glos config", buf, CMD_ROOM);
    for (l = buf; l < buf + n; l = e + 1) {
        char *eq;
        if (!(e = strchr(l, '\n')))
            e = buf + n;
        *e = 0;
        if (e > l && e[-1] == '\r')
            e[-1] = 0;
        if (l[0] == '[' && strstr(l, "] env = ") && (eq = strchr(strstr(l, "] env = ") + 8, '=')) != 0)
            addf("%.*s=(left out)\n", (int)(eq - l), l);
        else if (*l)
            addf("%s\n", l);
        if (e == buf + n)
            break;
    }
}

/* Every PCI function's configuration space: `glos pci` lists them ("BB:DD.F VVVV:DDDD class=..."). */
static void pci(char *buf)
{
    static char one[4096];
    unsigned n, k;
    char *l, *e, where[16];
    command("glos pci", buf);
    n = (unsigned)strlen(buf);
    for (l = buf; l < buf + n; l = e + 1) {
        if (!(e = strchr(l, '\n')))
            e = buf + n;
        if (e - l > 8 && isxdigit((unsigned char)l[0]) && l[2] == ':' && l[5] == '.') {
            for (k = 0; k < sizeof where - 1 && l + k < e && l[k] != ' '; k++)
                where[k] = l[k];
            where[k] = 0;
            char line[40];
            snprintf(line, sizeof line, "glos pci %s", where);
            section(line);
            k = shell(line, one, sizeof one);
            if (k)
                add_text(one, k);
        }
        if (e == buf + n)
            break;
    }
}

static int has_cpuid(void)
{
    unsigned a, b;
    __asm__ volatile("pushfl; popl %0; movl %0, %1; xorl $0x200000, %0; pushl %0; popfl; pushfl; popl %0; pushl %1; popfl"
                     : "=&r"(a), "=&r"(b));
    return ((a ^ b) & 0x200000) != 0;
}

static void cpuid(unsigned leaf, unsigned sub, unsigned r[4])
{
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(sub));
}

static void cpuids(void)
{
    static const unsigned bases[2] = { 0, 0x80000000u };   /* (a loop's base += 0x80000000 wraps to 0: for ever) */
    unsigned r[4], max, leaf, base, k;
    section("cpuid");
    if (!has_cpuid()) {
        add("(no CPUID: a 386 or an early 486)\n", 35);
        return;
    }
    for (k = 0; k < 2; k++) {
        base = bases[k];
        cpuid(base, 0, r);
        max = r[0];
        if (base && (max < base || max > base + 0x40))
            continue;                           /* (no extended leaves) */
        if (!base && max > 0x40)
            max = 0x40;
        for (leaf = base; leaf <= max; leaf++) {
            cpuid(leaf, 0, r);
            addf("%08x.0: %08x %08x %08x %08x\n", leaf, r[0], r[1], r[2], r[3]);
        }
    }
}

static void log_whole(void)
{
    static char b[4096];
    unsigned pos = 0, next = 0;
    int n, tries = 0;
    section("log");
    while ((n = glos_sys_log(pos, b, sizeof b, &next, 0)) > 0 && tries++ < 64) {
        add_text(b, (unsigned)n);
        if (next == pos)
            break;
        pos = next;
    }
    if (n < 0)
        addf("(the log: refused, %d)\n", glos_error());
}

static void crashes(const char *home)
{
    char dir[160], path[200];
    DIR *d;
    struct dirent *e;
    int any = 0;
    section("crash reports");
    snprintf(dir, sizeof dir, "%s\\CRASH", home);
    if (!(d = opendir(dir))) {
        add("(none)\n", 7);
        return;
    }
    while ((e = readdir(d)) != 0 && rep_len < MAX_REPORT / 2) {
        FILE *f;
        char b[4096];
        size_t n;
        size_t nl = strlen(e->d_name);
        if (strncasecmp(e->d_name, "CRASH", 5) || nl < 4 || strcasecmp(e->d_name + nl - 4, ".TXT"))
            continue;
        snprintf(path, sizeof path, "%s\\%s", dir, e->d_name);
        if (!(f = fopen(path, "rb")))
            continue;
        addf("--- %s\n", e->d_name);
        while ((n = fread(b, 1, sizeof b, f)) > 0)
            add_text(b, (unsigned)n);
        fclose(f);
        any = 1;
    }
    closedir(d);
    if (!any)
        add("(none)\n", 7);
}

/* The PC's random install id: INSTALL.ID in GLOS's folder, 32 hex digits made the first time. */
static void install_id(const char *home, char out[33])
{
    char path[160];
    unsigned char r[16];
    FILE *f;
    int i;
    snprintf(path, sizeof path, "%s\\INSTALL.ID", home);
    if ((f = fopen(path, "r")) != 0) {
        if (fgets(out, 33, f) && strlen(out) == 32) {
            fclose(f);
            return;
        }
        fclose(f);
    }
    if (glos_random(r, sizeof r) != 0)
        for (i = 0; i < 16; i++)
            r[i] = (unsigned char)(rand() ^ (glos_ticks() >> i));
    for (i = 0; i < 16; i++)
        sprintf(out + 2 * i, "%02x", r[i]);
    if ((f = fopen(path, "w")) != 0) {
        fprintf(f, "%s\n", out);
        fclose(f);
    }
}

/* What would name the PC, scrubbed before the report is kept (docs/v1/update-plan.md 5: never its name or its
   network card's address): a MAC's last three bytes ("00:e0:4c:xx:xx:xx": the maker's half kept, the hardware's
   clue), the PC's own host name where it was set (the default "glos" left: it is every GLOS's), a public IPv4
   address's last two numbers (the private ranges kept: they explain a network's faults and name nobody). */
static int hexd(char c) { return isxdigit((unsigned char)c) != 0; }

static int word_char(char c) { return isalnum((unsigned char)c) || c == '-' || c == '_'; }

static void scrub(const char *host)
{
    unsigned i, hl = host ? (unsigned)strlen(host) : 0;
    for (i = 0; i + 17 <= rep_len; i++)         /* MACs: hh:hh:hh:hh:hh:hh (or -) */
        if (hexd(rep[i]) && hexd(rep[i + 1]) && (rep[i + 2] == ':' || rep[i + 2] == '-') && (!i || !hexd(rep[i - 1]))) {
            unsigned k, ok = 1;
            for (k = 0; k < 6 && ok; k++)
                ok = hexd(rep[i + k * 3]) && hexd(rep[i + k * 3 + 1]) && (k == 5 || rep[i + k * 3 + 2] == rep[i + 2]);
            if (ok && (i + 17 == rep_len || !hexd(rep[i + 17]))) {
                for (k = 3; k < 6; k++)
                    rep[i + k * 3] = rep[i + k * 3 + 1] = 'x';
                i += 16;
            }
        }
    if (hl >= 3 && strcasecmp(host, "glos"))   /* the PC's name, a word of its own */
        for (i = 0; i + hl <= rep_len; i++)
            if (!strncasecmp(rep + i, host, hl) && (!i || !word_char(rep[i - 1]))
                && (i + hl == rep_len || !word_char(rep[i + hl]))) {
                unsigned k;
                for (k = 0; k < hl; k++)
                    rep[i + k] = k == 0 ? '(' : k == hl - 1 ? ')' : '*';
                i += hl - 1;
            }
    for (i = 0; i < rep_len; i++) {             /* public IPv4 addresses: a.b.x.x */
        unsigned v[4], at = i, k, len;
        if (!isdigit((unsigned char)rep[i]) || (i && (isalnum((unsigned char)rep[i - 1]) || rep[i - 1] == '.')))
            continue;
        for (k = 0; k < 4; k++) {
            len = 0, v[k] = 0;
            while (at < rep_len && isdigit((unsigned char)rep[at]) && len < 4)
                v[k] = v[k] * 10 + (unsigned)(rep[at++] - '0'), len++;
            if (!len || v[k] > 255 || (k < 3 && (at >= rep_len || rep[at++] != '.')))
                break;
        }
        if (k < 4 || (at < rep_len && (isalnum((unsigned char)rep[at]) || rep[at] == '.')))
            continue;
        if (v[0] == 10 || v[0] == 127 || (v[0] == 192 && v[1] == 168) || (v[0] == 172 && v[1] >= 16 && v[1] < 32)
            || (v[0] == 169 && v[1] == 254) || v[0] == 0 || v[0] >= 224)
            continue;
        {                                       /* (the last two numbers' digits as x: the line's length kept) */
            unsigned dots = 0, j;
            for (j = i; j < at; j++) {
                if (rep[j] == '.')
                    dots++;
                else if (dots >= 2)
                    rep[j] = 'x';
            }
        }
        i = at;
    }
}

struct reply {
    char text[96];
    unsigned n;
};

static int got(void *arg, const void *data, unsigned n)
{
    struct reply *r = arg;
    if (r->n + n >= sizeof r->text)
        n = (unsigned)(sizeof r->text - 1 - r->n);
    memcpy(r->text + r->n, data, n);
    r->n += n;
    r->text[r->n] = 0;
    return 0;
}

static const char *resolve;                     /* (/RESOLVE: a name's address, as FETCH's --resolve: tests) */

static int send(const char *url, const char *certs, const char *body, unsigned len, char id[24], char *why,
                unsigned wroom)
{
    struct tls_anchors a = { 0, 0 };
    struct http_get g;
    struct reply r;
    int https = !strncmp(url, "https://", 8), rc;
    unsigned i;
    if (https && tls_anchors_load(&a, certs) != 0) {
        snprintf(why, wroom, "no trust anchors (%s)", certs);
        return -1;
    }
    memset(&g, 0, sizeof g);
    memset(&r, 0, sizeof r);
    g.url = url;
    g.anchors = https ? &a : 0;
    g.resolve = resolve;
    g.body = got;
    g.arg = &r;
    g.agent = "GLOS-REPORT/1";
    g.accept = "text/plain";
    g.post = body;
    g.post_len = len;
    g.post_type = "text/plain";
    rc = http_get(&g);
    tls_anchors_free(&a);
    if (rc != 0) {
        snprintf(why, wroom, "%s%s%s", g.why, r.n ? ": " : "", r.text);
        return -1;
    }
    for (i = 0; i < r.n && i < 23 && r.text[i] > ' '; i++)
        id[i] = r.text[i];
    id[i] = 0;
    if (strncmp(id, "R-", 2) || i < 12) {
        snprintf(why, wroom, "the server's answer isn't an id: %.60s", r.text);
        return -1;
    }
    return 0;
}

static int kept_name(const char *home, char *path, unsigned room)
{
    char dir[160];
    int i;
    FILE *f;
    snprintf(dir, sizeof dir, "%s\\REPORTS", home);
    mkdir(dir, 0777);
    for (i = 1; i < 10000; i++) {
        snprintf(path, room, "%s\\L%04d.TXT", dir, i);
        if (!(f = fopen(path, "r")))
            return 0;
        fclose(f);
    }
    return -1;
}

int main(int argc, char **argv)
{
    static char buf[CMD_ROOM];
    const char *url = getenv("GLOSREPORT"), *certs = getenv("GLOSCERTS"), *resend = 0, *crash = 0;
    char note[400] = "", home[128], inst[33], path[200], id[24], why[200], own[160];
    struct glos_version v;
    int save_only = 0, i;
    FILE *f;
    for (i = 1; i < argc; i++) {
        if (!strcasecmp(argv[i], "/SAVE"))
            save_only = 1;
        else if (!strcasecmp(argv[i], "/QUIET"))
            quiet = 1;
        else if (!strcasecmp(argv[i], "/URL") && i + 1 < argc)
            url = argv[++i];
        else if (!strcasecmp(argv[i], "/CERTS") && i + 1 < argc)
            certs = argv[++i];
        else if (!strcasecmp(argv[i], "/RESOLVE") && i + 1 < argc)
            resolve = argv[++i];
        else if (!strcasecmp(argv[i], "/CRASH") && i + 1 < argc)
            crash = argv[++i];
        else if (!strcasecmp(argv[i], "/SEND") && i + 1 < argc)
            resend = argv[++i];
        else if (argv[i][0] == '/' && argv[i][1] && !argv[i][2]) {
            fprintf(stderr, "usage: REPORT [/SAVE] [/URL URL] [/CERTS FILE] [NOTE ...] | REPORT /SEND FILE\n");
            return 2;
        } else
            snprintf(note + strlen(note), sizeof note - strlen(note), "%s%s", note[0] ? " " : "", argv[i]);
    }
    if (glos_init("REPORT", "", "") != 0) {
        printf("REPORT failed: %s\n", glos_running() ? "GLOS refused it as an app" : "this needs GLOS");
        return 1;
    }
    snprintf(home, sizeof home, "%s", glos_home());
    if (home[0] && home[strlen(home) - 1] == '\\')
        home[strlen(home) - 1] = 0;
    if (!url)
        url = URL_DEFAULT;
    if (!certs) {
        snprintf(own, sizeof own, "%s\\%s", home, TLS_CERTS);
        certs = own;
    }
    if (resend) {                               /* a kept report, as it is */
        long n;
        if (!(f = fopen(resend, "rb")) || fseek(f, 0, SEEK_END) || (n = ftell(f)) <= 0 || n > (long)MAX_REPORT
            || fseek(f, 0, SEEK_SET) || !(rep = malloc((size_t)n + 1)) || fread(rep, 1, (size_t)n, f) != (size_t)n) {
            printf("REPORT failed: %s can't be read\n", resend);
            return 1;
        }
        fclose(f);
        rep_len = (unsigned)n;
        snprintf(path, sizeof path, "%s", resend);
    } else {
        for (i = 0; note[i]; i++)               /* (one line: the header's) */
            if (note[i] == '\r' || note[i] == '\n')
                note[i] = ' ';
        install_id(home, inst);
        memset(&v, 0, sizeof v);
        v.size = sizeof v;
        glos_version(&v);
        if (crash && !note[0]) {                /* (a crash's own note: the file's name and its first line) */
            FILE *cf = fopen(crash, "r");
            char first[120] = "";
            if (cf) {
                if (!fgets(first, sizeof first, cf))
                    first[0] = 0;
                fclose(cf);
            }
            first[strcspn(first, "\r\n")] = 0;
            snprintf(note, sizeof note, "%s: %s", strrchr(crash, '\\') ? strrchr(crash, '\\') + 1 : crash, first);
        }
        addf("GLOS-REPORT 1\nkind: %s\ninstall: %s\nbuild: %s\napi: %u.%u\nnote: %s\n", crash ? "crash" : "hand",
             inst, v.build[0] ? v.build : "unknown", v.major, v.minor, note[0] ? note : "(none)");
        {
            time_t t = time(0);
            struct tm *tm = gmtime(&t);
            if (tm)
                addf("made: %04d-%02d-%02d %02d:%02d UTC\n", tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
                     tm->tm_hour, tm->tm_min);
        }
        static const char *const words[] = { "glos cpu", "glos mem", "glos boot", "glos devices", 0, "glos usb",
                                             "glos audio", "glos net", "glos display", "glos display modes",
                                             "glos display monitor", "glos mtrr", "glos irq", "glos pnp", "glos temp" };
        if (crash) {                            /* a crash's report: the file, the PC's kind, the log */
            FILE *cf = fopen(crash, "rb");
            char b[4096];
            size_t k;
            if (!cf) {
                printf("REPORT failed: %s can't be read\n", crash);
                return 1;
            }
            section("crash report");
            addf("--- %s\n", crash);
            while ((k = fread(b, 1, sizeof b, cf)) > 0)
                add_text(b, (unsigned)k);
            fclose(cf);
            command("glos cpu", buf);
            command("glos devices", buf);
            log_whole();
        } else {
            for (i = 0; i < (int)(sizeof words / sizeof words[0]); i++)
                if (words[i])
                    command(words[i], buf);
                else
                    pci(buf);
            cpuids();
            config(buf);
            crashes(home);
            log_whole();                        /* (last: the log has the gathering's own lines too) */
        }
        {
            struct glos_sys_system sys;
            unsigned len = 0, count = 0;
            memset(&sys, 0, sizeof sys);
            sys.size = sizeof sys;
            scrub(glos_sys_stat(GLOS_STAT_SYSTEM, &sys, sizeof sys, &len, &count) == 0 ? sys.hostname : 0);
        }
        if (rep_len > MAX_REPORT) {
            rep_len = MAX_REPORT;
            memcpy(rep + rep_len - 32, "\n=== (cut at 1 MB)\n", 19);
            rep_len = rep_len - 32 + 19;
        }
        if (kept_name(home, path, sizeof path) != 0 || !(f = fopen(path, "wb")) || fwrite(rep, 1, rep_len, f) != rep_len
            || fclose(f) != 0) {
            printf("REPORT failed: it couldn't be kept in %s\\REPORTS\n", home);
            return 1;
        }
    }
    if (save_only) {
        printf("REPORT saved bytes=%u file=%s\n", rep_len, path);
        return 0;
    }
    if (!quiet)
        fprintf(stderr, "REPORT: sending %u bytes to %s\n", rep_len, url);
    if (send(url, certs, rep, rep_len, id, why, sizeof why) != 0) {
        printf("REPORT failed: %s (kept: REPORT /SEND %s sends it)\n", why, path);
        return 1;
    }
    {
        char sent[200];
        snprintf(sent, sizeof sent, "%s\\REPORTS\\SENT.TXT", home);
        if ((f = fopen(sent, "a")) != 0) {
            fprintf(f, "%s %s %s\n", id, path, note[0] ? note : "-");
            fclose(f);
        }
    }
    if (crash) {                                /* (sent: not offered again; kept in CRASH\SENT) */
        char dir[200], to[260];
        snprintf(dir, sizeof dir, "%s\\CRASH\\SENT", home);
        mkdir(dir, 0777);
        snprintf(to, sizeof to, "%s\\%s", dir, strrchr(crash, '\\') ? strrchr(crash, '\\') + 1 : crash);
        remove(to);
        rename(crash, to);
    }
    printf("REPORT sent id=%s bytes=%u file=%s\n", id, rep_len, path);
    return 0;
}
