/* The kernel's own whole files: GLOS.CFG, GLOS.DAT, the secrets, the SSH keys (kernel/core/kfile.c). For a kernel
 * thread (the config thread's); paths as DOS has them ("C:\GLOS\GLOS.CFG"). */
#ifndef K_KFILE_H
#define K_KFILE_H
#include "types.h"

#define KFILE_NONE (-2)                         /* no such file */

int kfile_read(const char *path, void *out, u32 room);         /* its length (room at most), KFILE_NONE or -1 */
int kfile_read_at(const char *path, u32 off, void *out, u32 room, u32 *size);  /* (native volumes) room bytes at
                                                   most from off, and the file's size: the bytes read, KFILE_NONE
                                                   or -1 (loadable drivers' pack, kernel/core/kmod.c) */
int kfile_write(const char *path, const void *data, u32 n);
int kfile_copy(const char *from, const char *to);              /* (native volumes) whole: 0, KFILE_NONE or -1 */    /* made or emptied, then written: 0 or -1 */
int kfile_size_set(const char *path, u32 size, u32 spare); /* (native) made/lengthened with zeros/cut to SIZE,
                                                   spare bytes left free: 0 or -1 */
int kfile_mkdir(const char *path);                             /* 0, or -1 (there already, or not made) */
int kfile_unlink(const char *path);                            /* 0, KFILE_NONE or -1 */
int kfile_rename(const char *from, const char *to);            /* 0 or -1 (none, or the new name taken) */
int kfile_error(void);                          /* the last failure's code: the DOS server's, the file system's (< 0) */
struct fsv_vol;
struct fsv_vol *kfile_volume(const char *path, const char **rest);  /* path's volume natively ("C:\..." on one of
                                                   the system VM's fixed drives), the path on it in *rest; else 0 */
int kfile_native(const char *path);             /* 1 if path's drive is the file system's own (no DOS server) */

#endif
