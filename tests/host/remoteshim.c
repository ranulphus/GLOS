/* The host's stand-in for apps/shared/remote.c (2026-12-14, the Terminal's SFTP pane): "a computer" that is a folder
 * of this PC's ($GLOS_HOST_REMOTE, else build/host/gui-remote), for GUI scripts. The computer "shimhost" alone; its
 * key is SHA256:shimkey (a pin of any other refused, as remote.c refuses); the user "pw" is asked for a password
 * (secret), others log in at once. Paths are "/..." under the folder; home is /home/glos. */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../apps/shared/remote.h"

struct remote {
    char root[512], why[160];
};

static void *(*opener)(const char *path, const char *mode);

void remote_files(void *(*open)(const char *path, const char *mode)) { opener = open; }

static FILE *here(const char *path, const char *mode)
{
    return opener ? (FILE *)opener(path, mode) : fopen(path, mode);
}

static void at(const struct remote *r, const char *path, char *out, size_t room)
{
    snprintf(out, room, "%s%s", r->root, path[0] == '/' ? path : "/");
}

static struct remote *shim_open(const char *host, const char *user, const char *pin, const struct remote_ui *ui,
                                void *ctx, int *err, char *why, unsigned room)
{
    struct remote *r;
    const char *root = getenv("GLOS_HOST_REMOTE");
    int dummy;
    if (!err)
        err = &dummy;
    if (strcmp(host, "shimhost")) {
        *err = REMOTE_E_NAME;
        if (why)
            snprintf(why, room, "no computer of that name was found");
        return NULL;
    }
    if (pin && pin[0] && strcmp(pin, "SHA256:shimkey")) {
        *err = REMOTE_E_HOSTKEY;
        if (why)
            snprintf(why, room, "its key (SHA256:shimkey) is not the one the session in this tab checked (%s): this "
                     "isn't the computer the session is connected to", pin);
        return NULL;
    }
    if (!strcmp(user, "pw")) {
        char pw[64];
        int again = 0;
        for (;;) {
            if (!ui || !ui->password || !ui->password(ctx, user, host, again, pw, sizeof pw)) {
                *err = REMOTE_E_LOGIN;
                if (why)
                    snprintf(why, room, "no password was given");
                return NULL;
            }
            if (!strcmp(pw, "secret"))
                break;
            again = 1;
        }
    }
    if (!(r = calloc(1, sizeof *r))) {
        *err = REMOTE_E_MEMORY;
        return NULL;
    }
    snprintf(r->root, sizeof r->root, "%s", root && *root ? root : "build/host/gui-remote");
    *err = REMOTE_OK;
    return r;
}

struct remote *remote_open(const char *host, unsigned port, const char *user, const char *dir, const char *key_file,
                           const struct remote_ui *ui, void *ctx, int *err, char *why, unsigned room)
{
    (void)port, (void)dir, (void)key_file;
    return shim_open(host, user, NULL, ui, ctx, err, why, room);
}

struct remote *remote_open_pinned(const char *host, unsigned port, const char *user, const char *dir,
                                  const char *key_file, const char *pin, const struct remote_ui *ui, void *ctx,
                                  int *err, char *why, unsigned room)
{
    (void)port, (void)dir, (void)key_file;
    return shim_open(host, user, pin, ui, ctx, err, why, room);
}

void remote_close(struct remote *r) { free(r); }
const char *remote_home(const struct remote *r) { (void)r; return "/home/glos"; }
const char *remote_why(const struct remote *r) { return r->why; }
const char *remote_fingerprint(const struct remote *r) { (void)r; return "SHA256:shimkey"; }

int remote_list(struct remote *r, const char *dir, int (*each)(void *ctx, const struct remote_entry *e), void *ctx)
{
    char p[1024];
    DIR *d;
    struct dirent *de;
    at(r, dir, p, sizeof p);
    if (!(d = opendir(p)))
        return REMOTE_E_FAILED;
    while ((de = readdir(d)) != NULL) {
        struct remote_entry e;
        struct stat st;
        char f[1400];
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        snprintf(f, sizeof f, "%s/%s", p, de->d_name);
        if (stat(f, &st) != 0)
            continue;
        memset(&e, 0, sizeof e);
        e.name = de->d_name;
        e.size = (unsigned long long)st.st_size, e.mtime = 1765670400u, e.dir = S_ISDIR(st.st_mode);
        if (each(ctx, &e))
            break;
    }
    closedir(d);
    return REMOTE_OK;
}

int remote_stat(struct remote *r, const char *path, struct remote_entry *e)
{
    char p[1024];
    struct stat st;
    at(r, path, p, sizeof p);
    if (stat(p, &st) != 0)
        return REMOTE_E_FAILED;
    memset(e, 0, sizeof *e);
    e->size = (unsigned long long)st.st_size, e->dir = S_ISDIR(st.st_mode);
    return REMOTE_OK;
}

static int copy(FILE *in, FILE *out, unsigned long long total, void (*progress)(void *, unsigned long long,
                unsigned long long), void *ctx)
{
    char b[4096];
    size_t n;
    unsigned long long done = 0;
    while ((n = fread(b, 1, sizeof b, in)) > 0) {
        if (fwrite(b, 1, n, out) != n)
            return REMOTE_E_FAILED;
        done += n;
        if (progress)
            progress(ctx, done, total);
    }
    return REMOTE_OK;
}

int remote_get(struct remote *r, const char *path, const char *local,
               void (*progress)(void *ctx, unsigned long long done, unsigned long long total), void *ctx)
{
    char p[1024];
    FILE *in, *out;
    struct stat st;
    int e;
    at(r, path, p, sizeof p);
    if (stat(p, &st) != 0 || !(in = fopen(p, "rb")))
        return REMOTE_E_FAILED;
    if (!(out = here(local, "wb"))) {
        fclose(in);
        return REMOTE_E_LOCAL;
    }
    e = copy(in, out, (unsigned long long)st.st_size, progress, ctx);
    fclose(in), fclose(out);
    printf("REMOTESHIM got %s -> %s\n", path, local);
    fflush(stdout);
    return e;
}

int remote_put(struct remote *r, const char *local, const char *path,
               void (*progress)(void *ctx, unsigned long long done, unsigned long long total), void *ctx)
{
    char p[1024];
    FILE *in, *out;
    int e;
    at(r, path, p, sizeof p);
    if (!(in = here(local, "rb")))
        return REMOTE_E_LOCAL;
    if (!(out = fopen(p, "wb"))) {
        fclose(in);
        return REMOTE_E_FAILED;
    }
    e = copy(in, out, 0, progress, ctx);
    fclose(in), fclose(out);
    printf("REMOTESHIM put %s -> %s\n", local, path);
    fflush(stdout);
    return e;
}

int remote_mkdir(struct remote *r, const char *path)
{
    char p[1024];
    at(r, path, p, sizeof p);
    return mkdir(p, 0777) == 0 ? REMOTE_OK : REMOTE_E_FAILED;
}

int remote_remove(struct remote *r, const char *path, int dir)
{
    char p[1024];
    at(r, path, p, sizeof p);
    return (dir ? rmdir(p) : unlink(p)) == 0 ? REMOTE_OK : REMOTE_E_FAILED;
}

int remote_rename(struct remote *r, const char *from, const char *to)
{
    char a[1024], b[1024];
    at(r, from, a, sizeof a), at(r, to, b, sizeof b);
    return rename(a, b) == 0 ? REMOTE_OK : REMOTE_E_FAILED;
}

const char *remote_error(int err)
{
    switch (err) {
    case REMOTE_OK: return "done";
    case REMOTE_E_FAILED: return "the other computer said no";
    case REMOTE_E_LOCAL: return "this PC's file couldn't be opened";
    case REMOTE_E_HOSTKEY: return "not the computer the session checked";
    default: return "it failed";
    }
}
