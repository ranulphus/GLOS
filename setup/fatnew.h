/* Files into a FAT volume fat_format has just made (setup/fatnew.c): SETUP.EXE's way to fill a new partition from
 * plain DOS, which sees the partition only after a restart. */
#ifndef SETUP_FATNEW_H
#define SETUP_FATNEW_H

#include "dosio.h"

/* The volume at sector base of disk b, as fat_format made it (its boot sector read for the rest). 0, or -1. */
int fn_begin(const struct bdisk *b, unsigned long base, unsigned long data_start, unsigned long clusters);
int fn_mkdir(const char *path);         /* "GLOS", then "GLOS\KEYS": the folder above it first */
/* A DOS file's bytes as path (attr: 20h, or 27h for the loader), tick(bytes) as they go: 0, or -1 */
int fn_file(const char *path, const char *from, unsigned attr, void (*tick)(unsigned long bytes));
int fn_data(const char *path, const void *buf, unsigned n);           /* bytes in memory as a file */
int fn_end(void);                       /* the folders, the FATs, FAT32's FSInfo: 0, or -1 */
extern char fn_why[96];                 /* what failed */

#endif
