/* The host's stand-ins for PKG's network and its DOS paths (the Makefile's build/host/pkg, for its window's #host-only
 * GUI scripts, tests/gui/pkg-*.txt, whose sources tests/gui/mkpkgsrc.py makes):
 *   - http_get (glos/http.h): http://HOST/PATH is GLOS_HOST_DRIVES's net/HOST/PATH, its body given as sdk/http gives
 *     one, a kilobyte at a time to the body function (and then the progress function), by the shim's clock: the
 *     connection half a second, then a piece each tenth of a second, each given once its time has come (glos_sleep
 *     until then, which on a worker's thread gives up its turn until the clock has moved so far; a script's pause
 *     lets every piece due by then through), so a script's keys land while the work runs. The body function's no
 *     stops it ("stopped", as sdk/http says); no file is HTTP 404. No TLS: https is never asked for, as
 *     tls_anchors_load finds no anchors (PKG says so first).
 *   - fopen, remove, mkdir, rmdir, stat and opendir of DOS's paths (pkgshim.h), as the toolkit's on the host.
 * The program is built with AddressSanitizer: its default options here (the toolkit's windows aren't all freed at the
 * end, which is no fault). */
#define PKGSHIM_NO_MACROS
#include "pkgshim.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <glos/glos.h>
#include <glos/http.h>
#include <glos/tls.h>

#define PIECE 1024
#define PIECE_MS 100
#define CONNECT_MS 500

const char *__asan_default_options(void);
const char *__asan_default_options(void) { return "detect_leaks=0"; }

/* A DOS path's place in the host's drives (C:\GLOS\X is DRIVES/C/GLOS/X, in capitals as DOS takes a name); another
   path as it is. */
static const char *native(const char *path, char *buf, size_t room)
{
    const char *root = getenv("GLOS_HOST_DRIVES");
    char *p;
    size_t n;
    if (!root || !path[0] || path[1] != ':')
        return path;
    snprintf(buf, room, "%s/%c%s", root, toupper((unsigned char)path[0]), path + 2);
    for (p = buf + strlen(root); *p; p++)
        *p = *p == '\\' ? '/' : (char)toupper((unsigned char)*p);
    n = strlen(buf);
    if (n > 1 && buf[n - 1] == '/')
        buf[n - 1] = 0;
    return buf;
}

FILE *pkgshim_fopen(const char *path, const char *mode)
{
    char b[600];
    return fopen(native(path, b, sizeof b), mode);
}

int pkgshim_remove(const char *path)
{
    char b[600];
    return remove(native(path, b, sizeof b));
}

int pkgshim_mkdir(const char *path, mode_t mode)
{
    char b[600];
    return mkdir(native(path, b, sizeof b), mode);
}

int pkgshim_rmdir(const char *path)
{
    char b[600];
    return rmdir(native(path, b, sizeof b));
}

int pkgshim_stat(const char *path, struct stat *st)
{
    char b[600];
    return stat(native(path, b, sizeof b), st);
}

DIR *pkgshim_opendir(const char *path)
{
    char b[600];
    return opendir(native(path, b, sizeof b));
}

int tls_anchors_load(struct tls_anchors *a, const char *path)
{
    (void)a, (void)path;
    errno = ENOENT;
    return -1;
}

int http_get(struct http_get *g)
{
    const char *root = getenv("GLOS_HOST_DRIVES");
    char path[700];
    unsigned char *data;
    unsigned long at = 0, size;
    unsigned due;
    long n;
    FILE *f;
    g->status = 0, g->length = 0, g->why[0] = 0, g->tls[0] = 0, g->type[0] = 0;
    snprintf(g->url_got, sizeof g->url_got, "%s", g->url);
    if (strncmp(g->url, "http://", 7)) {
        snprintf(g->why, sizeof g->why, "no TLS on the host");
        return -1;
    }
    snprintf(path, sizeof path, "%s/net/%s", root ? root : ".", g->url + 7);
    due = glos_ticks() + CONNECT_MS;
    glos_sleep(CONNECT_MS);
    if (!(f = fopen(path, "rb"))) {
        g->status = 404;
        snprintf(g->why, sizeof g->why, "HTTP 404");
        return -1;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    size = n > 0 ? (unsigned long)n : 0;
    if (!(data = malloc(size + 1)) || fread(data, 1, size, f) != size) {
        fclose(f);
        free(data);
        snprintf(g->why, sizeof g->why, "can't read %s", path);
        return -1;
    }
    fclose(f);
    g->status = 200;
    while (at < size) {
        unsigned k = size - at < PIECE ? (unsigned)(size - at) : PIECE;
        due += PIECE_MS;
        if ((int)(due - glos_ticks()) > 0)
            glos_sleep(due - glos_ticks());
        if (g->body && g->body(g->arg, data + at, k) != 0) {
            snprintf(g->why, sizeof g->why, "stopped");
            free(data);
            return -1;
        }
        at += k;
        g->length = at;
        if (g->progress)
            g->progress(g->arg, g->length, size);
    }
    free(data);
    return 0;
}
