/* PKG on the host (the Makefile's build/host/pkg), forced into apps/pkg/pkg.c and apps/shared/sigcheck.c (-include):
 * their own file calls take DOS's paths ("C:\GLOS\PKG\SOURCES.TXT"), which go to GLOS_HOST_DRIVES's folders here, as
 * the toolkit's gui_fopen takes them on the host (sdk/gui/files.c's native()). The system's headers first, so that
 * the names below are macros only in PKG's own code. Its network: tests/host/pkgshim.c. */
#ifndef PKGSHIM_H
#define PKGSHIM_H
#include <dirent.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

FILE *pkgshim_fopen(const char *path, const char *mode);
int pkgshim_remove(const char *path);
int pkgshim_mkdir(const char *path, mode_t mode);
int pkgshim_rmdir(const char *path);
int pkgshim_stat(const char *path, struct stat *st);
DIR *pkgshim_opendir(const char *path);

#ifndef PKGSHIM_NO_MACROS
#define fopen(p, m) pkgshim_fopen(p, m)
#define remove(p) pkgshim_remove(p)
#define mkdir(p, m) pkgshim_mkdir(p, m)
#define rmdir(p) pkgshim_rmdir(p)
#define stat(p, s) pkgshim_stat(p, s)
#define opendir(p) pkgshim_opendir(p)
#endif
#endif
