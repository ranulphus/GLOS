/* A text's signature in PKG's form against GLOS's keys (PRD D58): "glos-pkg-ed25519 BASE64 COMMENT", Ed25519 by the
 * owner's offline key, its public half a KEYS\PKG\*.PUB in GLOS's folder. PKG's index (apps/pkg) and UPDATE's
 * releases (apps/update, docs/v1/update-plan.md 2) are checked the same way. */
#ifndef SIGCHECK_H
#define SIGCHECK_H

#include <stddef.h>

/* text's n bytes against sigline (a .SIG file's first line) by any key in keydir (KEYS\PKG): 0 and the key's comment
   into who; -1 if no key there signed it (or sigline isn't one). */
int sig_check(const char *keydir, const unsigned char *text, size_t n, const char *sigline, char *who, size_t room);

#endif
