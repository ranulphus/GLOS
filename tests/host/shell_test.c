/* shell_test ROOT SCRIPT: GLOS's shell (sdk/shell) on the host, against files under ROOT (ROOT/C is C:\).
 * What the shell writes, and what it asks of its host, is printed as a transcript, which the Makefile compares
 * with the one kept beside the script (tests/shell/NAME.out).
 *
 * The script's lines:
 *   > LINE          a line typed (the prompt and the output follow in the transcript)
 *   ended CODE      the program under way has ended
 *   up, down        the history: the line the shell puts in the input
 *   tab TEXT        completion of what is typed
 *   mkdir PATH      a folder made (DOS path)
 *   file PATH TEXT  a file made, with TEXT and a CR LF
 *   line PATH TEXT  a line added to a file (a batch file's next line)
 *   bytes PATH TEXT TEXT's bytes added to a file (made if not there), nothing after them: \r \n \t \\ and \xHH as
 *                   in C, and \*Nc the character c N times (FIND's and SORT's files: no line end, Ctrl+Z, long lines)
 *   key C           the key the shell waits for (PAUSE, "Terminate batch job (Y/N)?")
 *   stop            Ctrl+C: the shell is told when it next asks
 *   nokeys          from here nobody is at a keyboard
 *   keys            from here somebody is again
 *   tree PATH       a folder's files and folders, all the way down, by name
 *   cat PATH        a file's bytes shown (CR and LF as \r and \n)
 *   mem PROFILE     what MEM is told: none (nothing), plain, high or ems (MS-DOS 7.1's own figures on the reference
 *                   disk: no HIMEM; HIMEM, EMM386 NOEMS and DOS=HIGH,UMB; the same with EMS)
 *   termsize C L    the terminal's size MODE is told (80 by 25 until then; 0 0: none)
 *   lfn             from here the DOS has long names (sh.lfn): the host's names are as the files are, each with
 *                   an 8.3 alias as Windows' DOS makes them (NAME~N.EXT), and a path is found in any case and by
 *                   its aliases; file, line and bytes take a path in quotes (one with spaces)
 *   # ...           a comment
 * In the transcript: errors are in <<...>>, the prompt in [[...]], a file's own text (TYPE) in {{...}};
 * RUN lines are programs handed to the host (A.COM under way, B.COM too; anything else is refused with -1
 * unless detached); XTRA is a host's command that ends with 7, XWAIT one that goes on. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../sdk/shell/shell.h"
#include "../../kernel/fs/fat.h"
#include "../../kernel/fs/fatchk.h"

static const char *root;
static struct sh sh;
static int lfn;                         /* (the lfn line) the DOS has long names */

static int valid83(const char *n)       /* an 8.3 name, in capitals: a DOS's own, with no alias */
{
    const char *dot = strchr(n, '.');
    size_t b = dot ? (size_t)(dot - n) : strlen(n);
    if (!b || b > 8 || (dot && (strlen(dot + 1) > 3 || strchr(dot + 1, '.'))))
        return 0;
    for (; *n; n++)
        if ((*n >= 'a' && *n <= 'z') || *n == ' ' || *n == '+' || *n == ',' || *n == ';' || *n == '=' || *n == '['
            || *n == ']')
            return 0;
    return 1;
}

/* The 8.3 alias of a long name in folder dir, as Windows' DOS makes it: up to six of its first characters (no
   spaces or dots, in capitals), ~N (N: its place among the folder's names that begin so, by name), and the first
   three of its extension. "" for a name that is 8.3 already. */
static void alias(const char *dir, const char *name, char *out, size_t room)
{
    char base[8], ext[4], other[8];
    const char *dot = strrchr(name, '.'), *c;
    int b = 0, x = 0, n = 1;
    DIR *d;
    struct dirent *de;
    out[0] = 0;
    if (valid83(name))
        return;
    {                                           /* (8.3 but for its case: the alias is it in capitals) */
        char up[16];
        size_t k;
        for (k = 0; name[k] && k < sizeof up - 1; k++)
            up[k] = (char)(name[k] >= 'a' && name[k] <= 'z' ? name[k] - 32 : name[k]);
        up[k] = 0;
        if (!name[k] && valid83(up)) {
            snprintf(out, room, "%s", up);
            return;
        }
    }
    for (c = name; *c && c != dot && b < 6; c++)
        if (*c != ' ' && *c != '.')
            base[b++] = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
    base[b] = 0;
    for (c = dot ? dot + 1 : ""; *c && x < 3; c++)
        if (*c != ' ')
            ext[x++] = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
    ext[x] = 0;
    if ((d = opendir(dir)) != NULL) {
        while ((de = readdir(d)) != NULL) {
            const char *odot = strrchr(de->d_name, '.');
            int k = 0;
            if (valid83(de->d_name) || strcmp(de->d_name, name) >= 0)
                continue;
            for (c = de->d_name; *c && c != odot && k < 6; c++)
                if (*c != ' ' && *c != '.')
                    other[k++] = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
            other[k] = 0;
            n += !strcmp(other, base);
        }
        closedir(d);
    }
    snprintf(out, room, "%s~%d%s%s", base, n, x ? "." : "", ext);
}

/* (long names) each part of a path as it is in its folder: found in any case, or by its alias; what isn't there
   (a name being made) as typed */
static void resolve(char *path, size_t room)
{
    char done[900], part[300], al[16];
    const char *p = path + strlen(root) + 2;
    struct stat st;
    snprintf(done, sizeof done, "%.*s", (int)(p - path), path);
    while (*p) {
        size_t n = strcspn(p, "/");
        DIR *d;
        struct dirent *de;
        snprintf(part, sizeof part, "%.*s", (int)n, p);
        p += n + (p[n] == '/');
        if (!part[0])
            continue;
        if (lstat(done, &st) == 0 && (d = opendir(done)) != NULL) {
            while ((de = readdir(d)) != NULL) {
                alias(done, de->d_name, al, sizeof al);
                if (!strcasecmp(de->d_name, part) || (al[0] && !strcasecmp(al, part))) {
                    snprintf(part, sizeof part, "%s", de->d_name);
                    break;
                }
            }
            closedir(d);
        }
        snprintf(done + strlen(done), sizeof done - strlen(done), "/%s", part);
    }
    snprintf(path, room, "%s", done);
}

static void native(const char *dos, char *out, size_t room)
{
    char *p;
    snprintf(out, room, "%s/%c%s", root, dos[0], dos + 2);
    for (p = out + strlen(root); *p; p++)
        if (*p == '\\')
            *p = '/';
    while (strlen(out) > strlen(root) + 2 && out[strlen(out) - 1] == '/')
        out[strlen(out) - 1] = 0;
    if (lfn)
        resolve(out, room);
}

/* (file, line, bytes) the path, in quotes if it has spaces; *rest what follows it */
static char *path_arg(char *arg, char **rest)
{
    char *end;
    if (*arg == '"' && (end = strchr(arg + 1, '"')) != NULL) {
        *end = 0;
        *rest = end[1] ? end + 2 : end + 1;
        return arg + 1;
    }
    if ((end = strchr(arg, ' ')) != NULL) {
        *end = 0;
        *rest = end + 1;
    } else {
        *rest = 0;
    }
    return arg;
}

static void h_write(void *ctx, int kind, const char *s, int n)
{
    static const char *const open[] = { "", "<<", "[[", "{{" }, *const close[] = { "", ">>", "]]", "}}" };
    (void)ctx;
    printf("%s%.*s%s", open[kind], n, s, close[kind]);
}

static int h_clear(void *ctx) { (void)ctx; printf("(CLEAR)\n"); return 0; }
static void h_prompted(void *ctx) { (void)ctx; printf("\n"); }
static void h_input(void *ctx, const char *line) { (void)ctx; printf("(INPUT \"%s\")\n", line); }
static void h_quit(void *ctx, int code) { (void)ctx; printf("(QUIT %d)\n", code); }

static int by_kind_name(const void *a, const void *b)
{
    const struct sh_dirent *x = a, *y = b;
    return x->dir != y->dir ? y->dir - x->dir : lfn ? strcasecmp(x->name, y->name) : strcmp(x->name, y->name);
}

/* ATTRIB's attributes: the host's files have none, so they are kept here by path (archive for a file, none for a
   folder, until set) */
static struct { char path[600]; unsigned attr; } attrs[64];
static int nattrs;

static int attr_at(const char *path, int dir)
{
    int i;
    for (i = 0; i < nattrs; i++)
        if (!strcmp(attrs[i].path, path))
            return (int)attrs[i].attr;
    return dir ? 0x10 : 0x20;
}

static int fill(const char *path, const char *name, struct sh_dirent *e)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return -1;
    memset(e, 0, sizeof *e);
    snprintf(e->name, sizeof e->name, "%s", name);
    if (lfn) {                                  /* (its alias, from its folder's other names) */
        char dir[900], *slash;
        snprintf(dir, sizeof dir, "%s", path);
        if ((slash = strrchr(dir, '/')) != NULL)
            *slash = 0;
        alias(dir, name, e->sname, sizeof e->sname);
    }
    e->dir = S_ISDIR(st.st_mode);
    e->attr = (unsigned char)(attr_at(path, e->dir) | (e->dir ? 0x10 : 0));
    e->size = e->dir ? 0 : (unsigned long)st.st_size;
    e->date = (unsigned short)((2026 - 1980) << 9 | 11 << 5 | 13);     /* (the same for all: the transcript is kept) */
    e->time = (unsigned short)(12 << 11 | 34 << 5);
    return 0;
}

static int h_dir_read(void *ctx, const char *dir, struct sh_dirent **out)
{
    char path[600], full[900];
    struct sh_dirent *e = NULL;
    struct dirent *de;
    DIR *d;
    int n = 0;
    (void)ctx;
    native(dir, path, sizeof path);
    *out = NULL;
    if (!(d = opendir(path)))
        return -1;
    while ((de = readdir(d)) != NULL) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        e = realloc(e, (size_t)(n + 1) * sizeof *e);
        snprintf(full, sizeof full, "%s/%s", path, de->d_name);
        if (fill(full, de->d_name, &e[n]) == 0)
            n++;
    }
    closedir(d);
    if (n)
        qsort(e, (size_t)n, sizeof *e, by_kind_name);
    *out = e;
    return n;
}

static void h_dir_free(void *ctx, struct sh_dirent *e) { (void)ctx; free(e); }

static int h_stat(void *ctx, const char *path, struct sh_dirent *e)
{
    char p[600];
    const char *name = strrchr(path, '\\');
    (void)ctx;
    native(path, p, sizeof p);
    if (lfn && strrchr(p, '/'))                 /* (its name as its folder has it) */
        name = strrchr(p, '/');
    return fill(p, name ? name + 1 : path, e);
}

static int h_is_dir(void *ctx, const char *path)
{
    struct sh_dirent e;
    return h_stat(ctx, path, &e) == 0 && e.dir;
}

static void *h_open(void *ctx, const char *path, int mode)
{
    char p[600];
    (void)ctx;
    native(path, p, sizeof p);
    return fopen(p, mode == 'r' ? "rb" : mode == 'w' ? "wb" : "ab");
}

static int h_read(void *ctx, void *f, void *buf, int n) { (void)ctx; return (int)fread(buf, 1, (size_t)n, f); }
static int h_put(void *ctx, void *f, const void *buf, int n) { (void)ctx; return fwrite(buf, 1, (size_t)n, f) == (size_t)n ? 0 : -1; }
static int h_close(void *ctx, void *f) { (void)ctx; return fclose(f) != 0 ? -1 : 0; }

static int h_mkdir(void *ctx, const char *path)
{
    char p[600];
    (void)ctx;
    native(path, p, sizeof p);
    return mkdir(p, 0777);
}

static int h_rmdir(void *ctx, const char *path)
{
    char p[600];
    (void)ctx;
    native(path, p, sizeof p);
    return rmdir(p);
}

static int h_unlink(void *ctx, const char *path)
{
    char p[600];
    (void)ctx;
    native(path, p, sizeof p);
    return unlink(p);
}

static int h_rename(void *ctx, const char *from, const char *to)
{
    char a[600], b[600];
    struct stat st;
    (void)ctx;
    native(from, a, sizeof a);
    native(to, b, sizeof b);
    if (stat(b, &st) == 0)
        return -1;                              /* (DOS renames onto nothing that is there) */
    return rename(a, b);
}

static int h_run(void *ctx, const char *command, const char *prog, const char *name, const char *cwd, const char *env,
                 int detach)
{
    const char *e;
    int r = prog && (strstr(prog, "\\A.COM") || strstr(prog, "\\B.COM")) ? 1 : -1;
    (void)ctx;
    if (detach == 1)                            /* (START's: not waited for; START /WAIT's, 2, as any program's) */
        r = 0;
    printf("(RUN command=\"%s\" prog=%s name=%s cwd=%s env=", command, prog ? prog : "-", name, cwd);
    for (e = env; *e; e += strlen(e) + 1)
        printf("%s;", e);
    printf(" detach=%d -> %d)\n", detach, r);
    return r;
}

static const char *const extra_names[] = { "XTRA", "XWAIT", 0 };
static const char *const extra_help[] = { "XTRA                a command of the host's", 0 };

static int h_extra(void *ctx, int argc, char **argv, const char *line)
{
    (void)ctx;
    if (!strcmp(argv[0], "DISK")) {             /* (FORMAT, FDISK, SYS: what they run) */
        printf("(EXTRA \"%s\" args=%d)\n", line, argc - 1);
        return SH_UNDER_WAY;
    }
    printf("(EXTRA %s args=%d)\n", argv[0], argc - 1);
    return !strcmp(argv[0], "XTRA") || !strcmp(argv[0], "xtra") ? 7 : SH_UNDER_WAY;
}

static void *h_alloc(void *ctx, unsigned n) { (void)ctx; return malloc(n); }
static void h_free(void *ctx, void *p) { (void)ctx; free(p); }

/* Two drives: C: of 100 MB with a quarter free and a label (LABEL's to change), and a floppy with none; D: of 20 GB,
   nearly full. */
static char c_label[12] = "TESTDISK";

static int h_space(void *ctx, int drive, unsigned long *total, unsigned long *left, char label[12])
{
    (void)ctx;
    if (drive == 2)
        *total = 102400, *left = 25600, strcpy(label, c_label);
    else if (drive == 0)
        *total = 1424, *left = 1000, label[0] = 0;
    else if (drive == 3)
        *total = 20971520ul, *left = 104857, strcpy(label, "BIG");
    else
        return -1;
    return 0;
}

static int keys = 1, stopped;

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* tree's lines: each name under dir (native), with its path from top, folders ending with a backslash */
static void tree(const char *dir, const char *rel)
{
    char *names[256], path[900], r[900];
    struct dirent *de;
    struct stat st;
    DIR *d = opendir(dir);
    int n = 0, i;
    if (!d)
        return;
    while ((de = readdir(d)) != NULL && n < 256)
        if (strcmp(de->d_name, ".") && strcmp(de->d_name, ".."))
            names[n++] = strdup(de->d_name);
    closedir(d);
    qsort(names, (size_t)n, sizeof *names, by_name);
    for (i = 0; i < n; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        snprintf(r, sizeof r, "%s%s", rel, names[i]);
        if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
            printf(" %s\\", r);
            strcat(r, "\\");
            tree(path, r);
        } else {
            printf(" %s", r);
        }
        free(names[i]);
    }
}

static int h_seek(void *ctx, void *f, unsigned long pos) { (void)ctx; return fseek(f, (long)pos, SEEK_SET) ? -1 : 0; }

static int h_key(void *ctx)
{
    (void)ctx;
    if (!keys)
        return 0;
    printf("(KEY?)\n");
    return SH_UNDER_WAY;
}

static int h_stop(void *ctx)
{
    int was = stopped;
    (void)ctx;
    stopped = 0;
    return was;
}

static void h_io(void *ctx, const char *in, const char *out, int append)
{
    (void)ctx;
    printf("(IO in=%s out=%s%s)\n", in ? in : "-", out ? out : "-", append ? " append" : "");
}

static int h_setattr(void *ctx, const char *path, unsigned attr)
{
    char p[600];
    struct stat st;
    int i;
    (void)ctx;
    native(path, p, sizeof p);
    if (stat(p, &st) != 0)
        return -1;
    for (i = 0; i < nattrs && strcmp(attrs[i].path, p); i++)
        ;
    if (i == nattrs) {
        if (nattrs == 64)
            return -1;
        snprintf(attrs[nattrs++].path, sizeof attrs[0].path, "%s", p);
    }
    attrs[i].attr = attr & 0x27;
    printf("(SETATTR %s %02X)\n", path, attr & 0x27);
    return 0;
}

/* LABEL's and TREE's: C:'s serial number (A: has none) and its label set */
static int h_serial(void *ctx, int drive, unsigned long *serial)
{
    (void)ctx;
    if (drive != 2 && drive != 3)
        return -1;
    *serial = drive == 2 ? 0x71071071ul : 0x0BADF00Dul;
    return 0;
}

static int h_setlabel(void *ctx, int drive, const char *label)
{
    (void)ctx;
    printf("(SETLABEL %c: \"%s\")\n", 'A' + drive, label);
    if (drive != 2)
        return -1;
    snprintf(c_label, sizeof c_label, "%s", label);
    return 0;
}

/* MEM's: MS-DOS 7.1's figures (its MEM, on the reference disk) and blocks like its, by profile */
static int mem_profile;                         /* 0 none, 1 plain, 2 high, 3 ems */

static int h_mem(void *ctx, struct sh_mem *m)
{
    (void)ctx;
    if (!mem_profile)
        return -1;
    m->conv_total = 655360;
    m->conv_free = mem_profile == 1 ? 564576 : 629840;
    m->umb_total = mem_profile == 2 ? 125456 : mem_profile == 3 ? 59920 : 0;
    m->umb_free = mem_profile == 2 ? 106464 : mem_profile == 3 ? 40928 : 0;
    m->xms_total = mem_profile == 1 ? 65994752ul : mem_profile == 2 ? 65869296ul : 65934832ul;
    m->xms_free = mem_profile == 1 ? 0 : mem_profile == 2 ? 65552384ul : 65388544ul;
    m->ems_total = mem_profile == 3 ? 4587520ul : 0;
    m->ems_free = mem_profile == 3 ? 4194304ul : 0;
    m->largest = mem_profile == 1 ? 563440 : 628800;
    m->largest_umb = mem_profile == 2 ? 73712 : mem_profile == 3 ? 27168 : 0;
    m->hma = mem_profile != 1;
    return 0;
}

static int h_mem_blocks(void *ctx, struct sh_mem_block **out)
{
    static const struct sh_mem_block plain[] = {
        { 0x0070, 80096, "MSDOS", SH_MB_SYSDATA, 0 }, { 0x13A6, 80, "", SH_MB_FREE, 0 },
        { 0x13AC, 32, "COMMAND", SH_MB_DATA, 0 }, { 0x13AF, 16, "", SH_MB_FREE, 0 },
        { 0x13B1, 90464, "", SH_MB_FREE, 0 }, { 0x29C0, 472992, "", SH_MB_FREE, 0 },
        { 0x9D3A, 8816, "COMMAND", SH_MB_PROGRAM, 0 }, { 0x9F61, 80, "COMMAND", SH_MB_DATA, 0 },
        { 0x9F66, 1440, "COMMAND", SH_MB_ENV, 0 }, { 0x9FC0, 1024, "", SH_MB_FREE, 0 },
        { 0x0000, 0, "", 0, 0 } };
    static const struct sh_mem_block high[] = {
        { 0x0070, 9552, "SYSTEM", SH_MB_SYSDATA, 0 }, { 0x02C6, 1120, "HIMEM", SH_MB_DEVICE, 0 },
        { 0x030D, 4320, "EMM386", SH_MB_DEVICE, 0 }, { 0x03A7, 32, "COMMAND", SH_MB_DATA, 0 },
        { 0x03B4, 90464, "", SH_MB_FREE, 0 }, { 0x19CA, 538352, "", SH_MB_FREE, 0 },
        { 0x9D39, 8816, "COMMAND", SH_MB_PROGRAM, 0 }, { 0x9F60, 80, "COMMAND", SH_MB_DATA, 0 },
        { 0x9F65, 1440, "COMMAND", SH_MB_ENV, 0 }, { 0x9FBF, 1024, "", SH_MB_FREE, 0 },
        { 0xC95C, 18992, "SYSTEM", SH_MB_SYSDATA, 1 }, { 0xCDFF, 73712, "", SH_MB_FREE, 1 },
        { 0xE801, 32752, "", SH_MB_FREE, 2 },
        { 0x0000, 0, "", 0, 0 } };
    const struct sh_mem_block *from = mem_profile == 1 ? plain : high;
    int n = 0;
    (void)ctx;
    if (!mem_profile)
        return -1;
    while (from[n].bytes)
        n++;
    *out = malloc((size_t)n * sizeof **out);
    memcpy(*out, from, (size_t)n * sizeof **out);
    return n;
}

/* MODE's terminal; KEYB's and MODE's settings, a few of GLOS.CFG's */
static int term_cols = 80, term_lines = 25;

static int h_term_size(void *ctx, int *cols, int *lines)
{
    (void)ctx;
    if (!term_cols)
        return -1;
    *cols = term_cols, *lines = term_lines;
    return 0;
}

static struct { const char *section, *key; char value[16]; } settings[] = {
    { "region", "layout", "us" }, { "region", "codepage", "437" }, { "input", "repeat_rate", "10" },
    { "input", "repeat_delay", "500" } };

static int h_setting(void *ctx, const char *section, const char *key, const char *value, char *out, unsigned room)
{
    size_t i;
    (void)ctx;
    for (i = 0; i < sizeof settings / sizeof *settings; i++)
        if (!strcmp(settings[i].section, section) && !strcmp(settings[i].key, key)) {
            if (!value) {
                snprintf(out, room, "%s", settings[i].value);
                return 0;
            }
            printf("(SETTING [%s] %s = %s)\n", section, key, value);
            snprintf(settings[i].value, sizeof settings[i].value, "%s", value);
            return 0;
        }
    snprintf(out, room, "no such setting: [%s] %s", section, key);
    return -1;
}

/* (CK2) A drive that is a volume image (`image D: FILE`: tests/host/fatchk_test.sh's), checked by the kernel's
   checker (kernel/fs/fatchk.c) as the kernel's host does it. */
static char images[26][260];

static int img_read(void *ctx, unsigned long lba, unsigned char *buf, unsigned count)
{
    FILE *f = ctx;
    if (fseek(f, (long)(lba * FAT_SECTOR), SEEK_SET) != 0)
        return -1;
    return fread(buf, FAT_SECTOR, count, f) == count ? 0 : -1;
}

static int img_write(void *ctx, unsigned long lba, const unsigned char *buf, unsigned count)
{
    FILE *f = ctx;
    if (fseek(f, (long)(lba * FAT_SECTOR), SEEK_SET) != 0)
        return -1;
    return fwrite(buf, FAT_SECTOR, count, f) == count ? 0 : -1;
}

static FILE *img_mount_rw(int drive, struct fat_vol *v, int rw)
{
    FILE *f;
    if (drive < 0 || drive > 25 || !images[drive][0] || !(f = fopen(images[drive], rw ? "r+b" : "rb")))
        return 0;
    if ((rw ? fat_mount_rw(v, img_read, img_write, 0, f, 437) : fat_mount(v, img_read, f, 437)) != 0) {
        fclose(f);
        return 0;
    }
    return f;
}

static FILE *img_mount(int drive, struct fat_vol *v) { return img_mount_rw(drive, v, 0); }

static int h_check(void *ctx, int drive, int mode, sh_check_say say, void *sctx, struct sh_check *r)
{
    static struct fat_vol v;
    struct fck_result fr;
    unsigned long *own;
    FILE *f;
    int e;
    (void)ctx;
    if (!(f = img_mount_rw(drive, &v, mode != SH_CK_CHECK)))
        return -1;
    if (!say) {
        fclose(f);
        return 0;
    }
    own = malloc(fck_room(&v));
    e = mode == SH_CK_CHECK ? fck_check(&v, own, say, sctx, &fr) : fck_fix(&v, own, mode == SH_CK_FILES, say, sctx, &fr);
    r->recovered = fr.recovered;
    free(own);
    fclose(f);
    r->files = fr.files, r->hidden = fr.hidden, r->dirs = fr.dirs;
    r->file_units = fr.file_clusters, r->hidden_units = fr.hidden_clusters, r->dir_units = fr.dir_clusters;
    r->bad_units = fr.bad_clusters, r->free_units = fr.free_clusters;
    r->lost_units = fr.lost_clusters, r->lost_chains = fr.lost_chains, r->crossed = fr.crossed;
    r->problems = fr.problems;
    return e ? -1 : 0;
}

/* CHKDSK's: C: as the reference disk's volume is (MS-DOS 7.1's CHKDSK of it), its label made 2026-11-27 16:18; an
   image's drive, its own (the label's date made up: 2026-11-30 03:14) */
static int h_fsinfo(void *ctx, int drive, struct sh_fsinfo *f)
{
    static struct fat_vol v;
    FILE *img;
    (void)ctx;
    if ((img = img_mount(drive, &v)) != 0) {
        fclose(img);
        f->unit = (unsigned long)v.spc * FAT_SECTOR, f->units = v.clusters, f->free_units = 0;
        snprintf(f->label, sizeof f->label, "%s", v.label);
        f->date = (unsigned short)((2026 - 1980) << 9 | 11 << 5 | 30);
        f->time = (unsigned short)(3 << 11 | 14 << 5);
        f->serial = v.serial, f->has_serial = 1;
        return 0;
    }
    if (drive != 2)
        return -1;
    f->unit = 512, f->units = 251998, f->free_units = 250958;
    snprintf(f->label, sizeof f->label, "%s", c_label);
    f->date = (unsigned short)((2026 - 1980) << 9 | 11 << 5 | 27);
    f->time = (unsigned short)(16 << 11 | 18 << 5);
    f->serial = 0x71071071ul, f->has_serial = 1;
    return 0;
}

static const struct sh_host host = {
    0, h_write, h_clear, h_prompted, h_input, h_quit, h_dir_read, h_dir_free, h_is_dir, h_stat, h_open, h_read, h_put,
    h_close, h_mkdir, h_rmdir, h_unlink, h_rename, h_space, h_run, 0, extra_names, extra_help, h_extra, h_alloc, h_free,
    h_seek, h_key, h_stop, h_io, h_setattr, h_serial, h_setlabel, h_mem, h_mem_blocks, h_term_size, h_setting,
    h_fsinfo, 0, h_check, 0 };

int main(int argc, char **argv)
{
    static const char *const env[] = { "PATH=C:\\BIN;C:\\TOOLS", "COMSPEC=C:\\COMMAND.COM", 0 };
    char line[600], p[600], buf[40];
    FILE *script, *f;
    if (argc != 3 || !(script = fopen(argv[2], "r"))) {
        fprintf(stderr, "usage: shell_test ROOT SCRIPT\n");
        return 2;
    }
    root = argv[1];
    if (sh_fmt(buf, sizeof buf, "%-4s|%4d|%04u|%.2s|%lu|%c|%%|%.*s", "ab", -12, 34u, "xyz", 1234567ul, 'q', 1, "zz")
        != 31 || strcmp(buf, "ab  | -12|0034|xy|1234567|q|%|z")) {
        printf("sh_fmt: \"%s\"\n", buf);
        return 1;
    }
    sh_start(&sh, &host, env);
    sh_prompt(&sh);
    while (fgets(line, sizeof line, script)) {
        char *arg;
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0] || line[0] == '#')
            continue;
        arg = strchr(line, ' ');
        arg = arg ? arg + 1 : line + strlen(line);
        if (line[0] == '>') {
            printf("%s\n", arg);
            sh_line(&sh, arg);
        } else if (!strncmp(line, "image ", 6)) {   /* (CK2) image D: FILE: that drive the volume in a copy of FILE
                                                   (the test's own: /F writes it) */
            int d = (arg[0] | 0x20) - 'a';
            if (d >= 0 && d < 26 && arg[1] == ':' && arg[2] == ' ') {
                FILE *from = fopen(arg + 3, "rb"), *to;
                char buf[4096];
                size_t n;
                snprintf(images[d], sizeof images[d], "%s/image-%c.img", argv[1], 'a' + d);
                if (from && (to = fopen(images[d], "wb")) != 0) {
                    while ((n = fread(buf, 1, sizeof buf, from)) > 0)
                        fwrite(buf, 1, n, to);
                    fclose(to);
                }
                if (from)
                    fclose(from);
            }
        } else if (!strncmp(line, "ended", 5)) {
            printf("(ENDED %d)\n", atoi(arg));
            sh_ended(&sh, atoi(arg));
        } else if (!strcmp(line, "up") || !strcmp(line, "down")) {
            sh_history(&sh, line[0] == 'u' ? -1 : 1);
        } else if (!strncmp(line, "tab", 3)) {
            printf("(TAB \"%s\")\n", arg);
            sh_complete(&sh, arg);
        } else if (!strncmp(line, "mkdir ", 6)) {
            native(arg, p, sizeof p);
            mkdir(p, 0777);
        } else if (!strncmp(line, "file ", 5)) {
            char *text, *path = path_arg(arg, &text);
            native(path, p, sizeof p);
            if ((f = fopen(p, "wb")) != NULL) {
                fprintf(f, "%s\r\n", text ? text : "");
                fclose(f);
            }
        } else if (!strncmp(line, "line ", 5)) {
            char *text, *path = path_arg(arg, &text);
            native(path, p, sizeof p);
            if ((f = fopen(p, "ab")) != NULL) {
                fprintf(f, "%s\r\n", text ? text : "");
                fclose(f);
            }
        } else if (!strncmp(line, "bytes ", 6)) {
            char *text, *path = path_arg(arg, &text);
            native(path, p, sizeof p);
            if ((f = fopen(p, "ab")) != NULL) {
                for (; text && *text; text++) {
                    int c = (unsigned char)*text;
                    if (c == '\\' && text[1]) {
                        c = (unsigned char)*++text;
                        if (c == 'r' || c == 'n' || c == 't') {
                            c = c == 'r' ? '\r' : c == 'n' ? '\n' : '\t';
                        } else if (c == 'x' && text[1] && text[2]) {
                            char hex[3] = { text[1], text[2], 0 };
                            c = (int)strtol(hex, NULL, 16);
                            text += 2;
                        } else if (c == '*') {
                            long n = strtol(text + 1, &text, 10);
                            for (c = (unsigned char)*text; n > 1; n--)
                                fputc(c, f);
                        }
                    }
                    fputc(c, f);
                }
                fclose(f);
            }
        } else if (!strncmp(line, "key ", 4)) {
            /* (a character; or ENTER, BS, ESC, CTRLC: SET /P's line, CHOICE's Ctrl+C) */
            int k = !strcmp(arg, "ENTER") ? 13 : !strcmp(arg, "BS") ? 8 : !strcmp(arg, "ESC") ? 27
                    : !strcmp(arg, "CTRLC") ? 3 : (unsigned char)arg[0];
            if (arg[0] && arg[1])
                printf("(KEY %s)\n", arg);
            else
                printf("(KEY %c)\n", arg[0]);
            sh_key(&sh, k);
        } else if (!strcmp(line, "stop")) {
            printf("(CTRL+C)\n");
            stopped = 1;
        } else if (!strcmp(line, "lfn")) {
            printf("(LONG NAMES)\n");
            lfn = sh.lfn = 1;
        } else if (!strcmp(line, "nokeys")) {
            keys = 0;
        } else if (!strcmp(line, "keys")) {
            keys = 1;
        } else if (!strncmp(line, "mem ", 4)) {
            mem_profile = !strcmp(arg, "plain") ? 1 : !strcmp(arg, "high") ? 2 : !strcmp(arg, "ems") ? 3 : 0;
        } else if (!strncmp(line, "termsize ", 9)) {
            if (sscanf(arg, "%d %d", &term_cols, &term_lines) != 2)
                term_cols = 0;
        } else if (!strncmp(line, "tree ", 5)) {
            native(arg, p, sizeof p);
            printf("(TREE %s:", arg);
            tree(p, "");
            printf(")\n");
        } else if (!strncmp(line, "cat ", 4)) {
            int c;
            native(arg, p, sizeof p);
            printf("(CAT %s: ", arg);
            if ((f = fopen(p, "rb")) != NULL) {
                while ((c = fgetc(f)) != EOF)
                    if (c == '\r')
                        printf("\\r");
                    else if (c == '\n')
                        printf("\\n");
                    else
                        putchar(c);
                fclose(f);
            } else {
                printf("no such file");
            }
            printf(")\n");
        } else {
            printf("shell_test: what is \"%s\"?\n", line);
            return 1;
        }
    }
    printf("\n");
    return 0;
}
