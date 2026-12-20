/* PKG (M10 step E): what its parts give each other. */
#ifndef PKG_H
#define PKG_H
#include <stddef.h>
#include <stdio.h>

#define ZIP_MAX 512

struct zip_entry {
    char name[80];                      /* as DOS has it: "BIN\\NOTES.EXE" */
    int dir;
    unsigned method;
    unsigned long crc, csize, usize, offset;
};

struct zip {
    const unsigned char *data;
    size_t size;
    struct zip_entry e[ZIP_MAX];
    int n;
};

unsigned long pkg_crc32(unsigned long crc, const void *data, size_t n);
int zip_open(struct zip *z, const unsigned char *data, size_t size, char *why, size_t room);
const struct zip_entry *zip_find(const struct zip *z, const char *name);
unsigned char *zip_read(const struct zip *z, const struct zip_entry *e, char *why, size_t room);   /* malloc'd */

/* pkg.c, for the window. pkg_count and pkg_row on the window's thread; the rest are its work, on a worker's thread
   (win.c's task), one at a time and never while the window's thread reads the list. */
void pkg_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int pkg_count(void);
void pkg_row(int i, const char **cells, char *inst, size_t room);
int pkg_reload(void);                   /* 0; 1 if cancelled (the list as it was) */
int pkg_install(const char *name);      /* 0; 1 failed or cancelled (said) */
int pkg_remove(const char *name);       /* (never cancelled: a removal goes to its end) */
int pkg_upgrade_all(void);
/* win.c */
int pkg_window(int argc, char **argv);
/* win.c, for pkg.c while the window has work (pkg.c calls them only with the window: the commands' PKG calls nothing
   of the toolkit) */
void pkg_status(const char *text);      /* a message for the status line */
int pkg_cancelled(void);                /* the work asked to stop (Cancel, or the window closed) */
void pkg_progress(unsigned long done, unsigned long total);     /* a download's bytes (total 0: not known) */

#endif
