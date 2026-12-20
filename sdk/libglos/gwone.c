/* One of libglos's wrappers (sdk/libglos/gwfns.h), chosen by GW_<name>: built once for each name in wrap.list
 * (the Makefile's LIBGLOS_GW), so that a program links only those its calls reach. */
#include <dir.h>
#include <dirent.h>
#include <fcntl.h>
#include <io.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

void glos_libc_lock(void);              /* (gloswrap.c) */
void glos_libc_unlock(void);

#include "gwfns.h"
