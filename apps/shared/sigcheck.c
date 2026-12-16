/* A text's signature in PKG's form against GLOS's keys (sigcheck.h). Taken out of apps/pkg/pkg.c's check_signature
 * as it was, for UPDATE too. */
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "crypto_sign_ed25519.h"
#include "sshbuf.h"
#include "sigcheck.h"

int sig_check(const char *keydir, const unsigned char *text, size_t n, const char *sigline, char *who, size_t room)
{
    char path[400], line[300];
    unsigned char sig[64], pk[40], *sm, *m;
    unsigned long long mlen;
    DIR *d;
    struct dirent *de;
    int ok = -1;
    const char *b = strchr(sigline, ' ');
    if (strncmp(sigline, "glos-pkg-ed25519 ", 17) || !b
        || b64_decode(sig, sizeof sig, b + 1, (uint32_t)strcspn(b + 1, " \r\n")) != 64)
        return -1;
    if (!(d = opendir(keydir)))
        return -1;
    sm = malloc(n + 64);
    m = malloc(n + 64);
    while (sm && m && ok != 0 && (de = readdir(d)) != NULL) {
        FILE *f;
        size_t l = strlen(de->d_name);
        if (l < 5 || strcasecmp(de->d_name + l - 4, ".PUB"))
            continue;
        snprintf(path, sizeof path, "%s\\%s", keydir, de->d_name);
        if (!(f = fopen(path, "r")))
            continue;
        if (fgets(line, sizeof line, f) && !strncmp(line, "glos-pkg-ed25519 ", 17)) {
            const char *k = line + 17, *c = strchr(k, ' ');
            if (b64_decode(pk, sizeof pk, k, (uint32_t)strcspn(k, " \r\n")) == 32) {
                memcpy(sm, sig, 64);
                memcpy(sm + 64, text, n);
                if (crypto_sign_ed25519_open(m, &mlen, sm, n + 64, pk) == 0) {
                    ok = 0;
                    snprintf(who, room, "%.*s", c ? (int)strcspn(c + 1, "\r\n") : 0, c ? c + 1 : "");
                }
            }
        }
        fclose(f);
    }
    closedir(d);
    free(sm);
    free(m);
    return ok;
}
