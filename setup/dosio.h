/* SETUP.EXE's DOS work (setup/dosio.c): drives, files and a volume's sectors, by DOS's own calls only, so that it
 * runs under any DOS (MS-DOS 7.1, Windows 98's DOS mode, FreeDOS) and under GLOS's own DOS. */
#ifndef SETUP_DOSIO_H
#define SETUP_DOSIO_H

struct drive {
    int n;                              /* 3: C: */
    int fixed;                          /* not removable (IOCTL 4408h) */
    unsigned long free_kb, total_kb;
    int fat;                            /* 12, 16, 32, or 0 (not FAT, or not read) */
    int primary;                        /* 1-4: the first disk's (80h's) primary partition it is, or 0 (a PC starts
                                           only those: a logical drive, or one on another disk, can't start GLOS) */
    int active;                         /* that partition is the active one (the one the PC starts) */
};

int dos_drive(int n, struct drive *d);  /* 0, or -1 (no such drive) */
int dos_boot_drive(void);               /* the drive DOS started from (3: C:) */
int dos_exists(const char *path);
int dos_mkdirs(const char *path);       /* every folder on the way: 0, or -1 */
/* Every file under src (folders too), its bytes and count; skip(name) says which of src's own names to leave out
   (relative path, upper case). */
int dos_tree_size(const char *src, unsigned long *bytes, unsigned *files, int (*skip)(const char *rel));
/* src's tree copied into dst; tick(bytes so far, the file's path) as it goes. 0, or -1 (msg says what failed). */
int dos_tree_copy(const char *src, const char *dst, int (*skip)(const char *rel),
                  void (*tick)(unsigned long done, const char *rel), char *msg, unsigned room);
int dos_copy(const char *from, const char *to);       /* one file: 0, or -1 */
long dos_read_file(const char *path, char *buf, unsigned room);         /* bytes, or -1 */
int dos_write_file(const char *path, const void *buf, unsigned n);    /* 0, or -1 */

/* A volume's sectors (drive n, from its own sector 0): 0, or a DOS error. The write is made with the volume
   locked where DOS has locks (Windows 98's); real-mode DOS needs none. */
int dos_sectors(int n, unsigned long lba, unsigned count, void __far *buf, int write);

void dos_reboot(void);                  /* the keyboard controller's reset, as REBOOT.COM's */

#endif
