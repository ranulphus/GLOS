/* Many callers on a FAT volume (docs/v1/native-dos.md, N1d): kernel/fs/fat.c under a lock per volume, with the
 * open files kept as nodes every handle of a file shares. Plain C over callbacks (the lock's too), as fat.c is,
 * so that tests/host/fsv_test.c runs the same code.
 *
 * What it keeps right:
 *   - a file open twice is one file: its size and first cluster are the node's, so a write through one handle
 *     is what a read through the other finds, and a handle's cached place in the cluster chain is dropped when
 *     another changes the chain (the node's generation);
 *   - an open file's directory entry is where the node says: entries never move when others are made, deleted
 *     or renamed, nor when a folder is renamed or moved (its first cluster stays); an open file itself can't be
 *     made again (FSV_ESHARE, as DOS with SHARE answers), but can be renamed (the node follows it to its new
 *     entry) and deleted (its entry gone, the node's dir FAT_NO_ENTRY, its chain freed at the last close), as
 *     MS-DOS 7.1 renames and deletes one;
 *   - a file's size and first cluster go to its directory entry, and the FATs' sectors its writes changed to
 *     the disk, when a handle on it is closed, at fsv_commit and at fsv_flush, not at every write (DOS's way:
 *     until then they are the node's, and what a power cut leaves is the file as it was, the volume sound);
 *   - sharing: each open says its access (read, write, both) and what it denies others (DOS's sharing modes);
 *     a new open that conflicts with one already there is refused (FSV_ESHARE). DOS's compatibility mode and
 *     whose process opened what are N2's (the DOS personality decides, with this as its mechanism).
 * A folder being listed holds no lock between entries: what others do meanwhile may or may not be seen, as
 * under DOS. */
#ifndef K_FSV_H
#define K_FSV_H

#include "fat.h"

struct fsv_lock {
    void (*lock)(void *ctx);
    void (*unlock)(void *ctx);
    void *ctx;
};

#define FSV_NODES 64                    /* files open at once on a volume */

enum { FSV_ESHARE = -20, FSV_ENFILE = -21, FSV_EBADF = -22 };

/* Access and sharing, as DOS's open (3Dh) has them in AL: access in bits 0-2, sharing in bits 4-6. */
enum { FSV_READ = 0, FSV_WRITE = 1, FSV_RW = 2 };
enum { FSV_COMPAT = 0, FSV_DENY_ALL = 1, FSV_DENY_WRITE = 2, FSV_DENY_READ = 3, FSV_DENY_NONE = 4 };

struct fsv_node {
    int refs;                           /* handles open on it (0: free) */
    unsigned long dir, index;           /* its short entry */
    unsigned long first, size;
    unsigned gen;                       /* changed when the cluster chain changes under the handles */
    unsigned readers, writers;          /* handles open with read, with write access */
    unsigned deny_read, deny_write;     /* handles that deny others reading, writing */
    int gone;                           /* deleted while open: no entry (dir FAT_NO_ENTRY), its chain freed at the
                                           last close */
    int changed;                        /* written since its entry was last brought up to date */
    int time_fixed, time_due;           /* (5701h) its written date and time set: every write-back of its entry
                                           keeps them (not the clock's) until a write; due: not yet written */
    unsigned short fixed_date, fixed_time;
    int acc_fixed, acc_due;             /* (5705h) its last access date set: kept by every write-back of its entry
                                           while it's open, writes too (MS-DOS 7.1's DOSDIFF, 2026-12-18); due:
                                           not yet written */
    unsigned short acc_date;
};

struct fsv_vol {
    struct fat_vol fat;
    struct fsv_lock lk;
    struct fsv_node node[FSV_NODES];
};

struct fsv_file {
    struct fsv_vol *v;
    struct fsv_node *n;                 /* 0: closed */
    int access, share;
    unsigned long pos;
    unsigned long cl, cl_ord;           /* a place in the chain, good while gen is the node's */
    unsigned gen;
};

int fsv_mount(struct fsv_vol *v, fat_read_fn read, fat_write_fn write, fat_time_fn now, void *ctx, int cp,
              const struct fsv_lock *lk);
/* Every open file's entry brought up to date, then the volume's own (fat_flush). Nothing is written if nothing
   was since the last one. */
int fsv_flush(struct fsv_vol *v);
/* (CK2) The volume's own sectors (from its start), what waits for fsv_flush written first, both under the
   volume's lock so that no other writer's change lands between (INT 21h 7305h's read: CHKDSK's checker). 0, or
   FAT_EIO. */
int fsv_read_raw(struct fsv_vol *v, unsigned long lba, unsigned long n, void *buf);
/* (CK3, CHKDSK /F) fn run on the volume under its lock (every fsv call, any machine's, waits meanwhile), what
   waits for fsv_flush written first, and only while no file is open on it (FSV_ESHARE: one is): fn's answer. It
   may write the volume through v->fat (whose cache is the volume's own); the free-cluster search starts again
   after it. */
int fsv_locked_idle(struct fsv_vol *v, int (*fn)(struct fsv_vol *v, void *arg), void *arg);
/* (DEFRAG D3) fn(v, arg) with the volume's lock held and what the handles have written out first (their entries, the
   held FAT sectors), files open or not: a move at a time between other programs' calls. fn's answer. */
int fsv_locked(struct fsv_vol *v, int (*fn)(struct fsv_vol *v, void *arg), void *arg);
/* (DEFRAG D3; the lock held) 1 if a file whose first cluster is `first` is open (its clusters must stay). */
int fsv_is_open(const struct fsv_vol *v, unsigned long first);
/* Whether anything waits for fsv_flush (a file's entry, the FATs, the clean mark). */
int fsv_dirty(const struct fsv_vol *v);

/* An existing file opened: FAT_ENOENT, FAT_EISDIR, FAT_EACCES (write access to a read-only file), FSV_ESHARE,
   FSV_ENFILE. */
int fsv_open(struct fsv_vol *v, const char *path, int access, int share, struct fsv_file *f);
/* A file made, or (replace) one there made empty, and opened: FAT_EEXIST (there, and !replace), FSV_ESHARE (it
   is open), FAT_EACCES (read-only, or a folder). */
int fsv_create(struct fsv_vol *v, const char *path, unsigned char attr, int replace, int access, int share,
               struct fsv_file *f);
long fsv_read(struct fsv_file *f, void *buf, unsigned long n);
long fsv_write(struct fsv_file *f, const void *buf, unsigned long n);
int fsv_seek(struct fsv_file *f, unsigned long pos);
/* The file cut (or lengthened with zeros) to the handle's position: DOS's write of 0 bytes. */
int fsv_truncate(struct fsv_file *f);
/* The file's entry and the FATs brought up to date now (DOS's commit, 68h; a duplicate handle closed). */
int fsv_commit(struct fsv_file *f);
unsigned long fsv_size(struct fsv_file *f);
int fsv_close(struct fsv_file *f);
/* (U7, API 2.35) Told of each handle opened (its path as given to fsv_open or fsv_create, on its volume) and of each
   closed, for SYS STAT's OPEN_FILES (the kernel's register: vdos.c). 0: nobody is told (the host tests). A handle
   a failed create closed again is told of its close alone. */
extern void (*fsv_opened)(struct fsv_file *f, const char *path);
extern void (*fsv_closed)(struct fsv_file *f);

/* Folders and names, each under the lock; deleting, renaming and attributes of an open file: FSV_ESHARE. */
int fsv_lookup(struct fsv_vol *v, const char *path, struct fat_ent *e);
int fsv_unlink(struct fsv_vol *v, const char *path);
int fsv_rename(struct fsv_vol *v, const char *from, const char *to);
int fsv_mkdir(struct fsv_vol *v, const char *path);
int fsv_rmdir(struct fsv_vol *v, const char *path);
int fsv_setattr(struct fsv_vol *v, const char *path, unsigned char attr);
int fsv_settime(struct fsv_vol *v, const char *path, unsigned short date, unsigned short time);
/* An open file's written date and time (INT 21h 5701h, MS-DOS's way): its entry has them from its next write-back
   on (fsv_flush, the last close); a write or a cut after it (fsv_write, fsv_truncate) ends them, the clock's
   then, as MS-DOS 7.1's close does (DOSDIFF); writes before it don't. */
int fsv_file_settime(struct fsv_file *f, unsigned short date, unsigned short time);
/* (INT 21h 5704h, 5706h) An open file's last-access date and creation date and time, as its entry has them.
   FAT_EINVAL: closed, or deleted while open (no entry). */
int fsv_file_dates(struct fsv_file *f, struct fat_dates *d);
/* (5704h/5705h) A file's last access date: read (set 0: the one set, else its entry's), or set (set 1: its entry's
   from its next write-back on). */
int fsv_file_access(struct fsv_file *f, int set, unsigned short *date);
int fsv_opendir(struct fsv_vol *v, const char *path, struct fat_dir *d);
int fsv_readdir(struct fsv_vol *v, struct fat_dir *d, struct fat_ent *e);
int fsv_free(struct fsv_vol *v, unsigned long *clusters);

/* The volume's label (fat.h's label calls under the lock). fsv_setlabel, as MS-DOS 7.1's LABEL.EXE sets one (the
   old label deleted, then the new one made: the root folder's entry and the boot sector's copy), from a string of
   the code page's bytes: 11 at most, spaces allowed, a-z made upper case, none of * ? / \ | . , ; : + = < > [ ] "
   nor control characters (FAT_EINVAL); "" deletes it. 0, or an error (FAT_EROFS read-only, FAT_EIO, ...). */
int fsv_label_get(struct fsv_vol *v, unsigned char out[11], unsigned char entry[32]);
int fsv_label_make(struct fsv_vol *v, const unsigned char name11[11]);
int fsv_label_rename(struct fsv_vol *v, const unsigned char name11[11]);
int fsv_label_delete(struct fsv_vol *v);
int fsv_set_media(struct fsv_vol *v, unsigned long serial, const unsigned char label[11],
                  const unsigned char fstype[8]);
int fsv_setlabel(struct fsv_vol *v, const char *label);

#endif
