/* DEFRAG's engine (docs/v1/defrag.md, D1): a FAT volume's files made one run each (Files only, /U) or laid one
 * after another from the data area's start (Full, /F), a move at a time. Plain C over kernel/fs/fat.c's volume
 * mounted for writing, as fatchk.c is, so the host's tests run it on images. The volume must be one CHKDSK's checker
 * finds nothing wrong with (the shell runs fck_check first and refuses), and nothing else may use it meanwhile.
 *
 * A move takes a run of a chain's clusters (consecutive, up to the buffer's size) to a free run, in an order a power
 * cut can't hurt: the data written there; the new run's FAT entries made a chain ending where the old one did; the
 * one pointer to the old run (the file's entry, or the FAT entry before it) pointed at the new; the old run freed.
 * Every file stays whole on the clusters its chain reaches; a cut leaves at most a lost chain (CHKDSK /F).
 *
 * What stays where it is: files with the system attribute, hidden ones unless asked, bad clusters, every folder's
 * first cluster (its "." and its subfolders' ".." name it), FAT32's root's first cluster. */
#ifndef K_FATDEFRAG_H
#define K_FATDEFRAG_H

#include "fat.h"

enum { FDG_LOOK, FDG_FILES, FDG_FULL };         /* the way: look only, Files only (/U), Full (/F) */

enum {                                          /* a map cell, by what its clusters are */
    FDG_FREE, FDG_USED, FDG_PIECES,             /* free; in use; in use by a file in pieces */
    FDG_STAY, FDG_BAD,                          /* in use and staying where it is; bad */
    FDG_READ, FDG_WRITE                         /* the last move's source and destination */
};

#define FDG_DONE 0                              /* fdg_step: nothing more to do */
#define FDG_MOVED 1                             /* ... one move made */

struct fdg_head {                               /* an entry with clusters: a file, a folder */
    unsigned long first;                        /* its first cluster */
    unsigned long lba;                          /* its short entry's sector, */
    unsigned short off;                         /* ... and its place there */
    unsigned char attr;
    unsigned char flags;                        /* (fatdefrag.c's FH_: it stays, it is in pieces) */
    unsigned long len;                          /* its chain's clusters */
    char name[11];                              /* its short name as the entry has it (D3: a map cell's file named) */
};

struct fdg {
    struct fat_vol *v;
    unsigned long *tab;                         /* a word a cluster (fdg_room): free, staying, bad, a chain's head
                                                   (its fdg_head) or the cluster before it in its chain */
    struct fdg_head *head;
    unsigned long nheads;
    unsigned char *buf;                         /* a move's data (its size: how many clusters a move takes) */
    unsigned long bufclus;
    int way, hidden;
    /* the figures */
    unsigned long files, dirs;                  /* entries with clusters */
    unsigned long in_pieces;                    /* files (and folders) in more than one run, now */
    unsigned long in_pieces_before;
    unsigned long stays;                        /* entries that stay */
    unsigned long free_clusters, free_runs;     /* (fdg_free_runs counts them again) */
    unsigned long moves, moved_clusters;
    unsigned long left;                         /* (Files only) files in pieces with no free run long enough */
    /* where it is */
    unsigned long item;                         /* the next entry in heads' order (Full: folders, then files) */
    unsigned long cur;                          /* (Full) the entry being placed: item's, or a later one that fills
                                                   the room before a cluster that stays */
    int phase;                                  /* (Full) 0: folders, 1: files, 2: done */
    unsigned long cursor;                       /* (Full) the cluster the next one goes to */
    unsigned long at;                           /* (Full) the current entry's cluster to place next (0: none yet) */
    unsigned long read_at, write_at, moved_n;   /* the last move: its source, destination, clusters */
    unsigned long base, placed;                 /* (Files only) the free run the file goes to, its clusters there */
    int moved_round;                            /* (Files only) a file moved in this round */
    unsigned long cap;                          /* the entries the room has */
    /* (D3: a run that takes the volume's lock a move at a time) set before fdg_begin, kept by it */
    int (*is_open)(void *ctx, unsigned long first);     /* a file with that first cluster is open: it stays */
    void *open_ctx;
    unsigned long open_left;                    /* files left where they are for being open (counted at the look) */
    unsigned long relooks;                      /* looks again (fdg_relook) */
};

/* The entries with clusters (the folders walked from the root), for fdg_room. 0 or a FAT_E error. */
int fdg_count(struct fat_vol *v, unsigned long *entries);
/* The bytes fdg_begin wants for the volume's table and that many entries. */
unsigned long fdg_room(const struct fat_vol *v, unsigned long entries);
/* Looked at: the table built, the figures counted (in_pieces, free runs). room: fdg_room's bytes; buf: a move's
   buffer, a cluster at least (64 KB is plenty). 0, or FAT_EIO, FAT_ECORRUPT (a chain the walk can't follow: run
   CHKDSK), FAT_EROFS (a way that moves, on a volume not mounted for writing). */
int fdg_begin(struct fdg *d, struct fat_vol *v, void *room, unsigned long entries, unsigned char *buf,
              unsigned long buflen, int way, int hidden);
/* One move: FDG_MOVED, FDG_DONE (and the volume flushed clean), or a FAT_E error (the volume is whole: every
   file on its chain). */
int fdg_step(struct fdg *d);
/* The volume in n cells, each the clusters it covers summed up (FDG_READ and FDG_WRITE first, then a file in
   pieces, in use, staying, bad, free). */
void fdg_map(const struct fdg *d, unsigned char *cells, unsigned long n);
/* The free space's runs (and free clusters in *free_clusters). */
unsigned long fdg_free_runs(const struct fdg *d, unsigned long *free_clusters);
/* The way the volume wants: files in pieces: FDG_FULL with a tenth of the volume free, FDG_FILES with less; nothing in
   pieces: FDG_FULL for holes its gap fill would fill (a free run below the last file that moves, which a file
   beyond it fits in) coming to a twentieth of what the files take or more, else FDG_LOOK (no need). */
int fdg_advice(const struct fdg *d);
/* A run ended early (asked to stop): the figures counted again, FSInfo's free count set, the volume flushed, as at
   its own end. FDG_DONE, or a FAT_E error. */
int fdg_end(struct fdg *d);
/* How far a run has come, in thousandths (Full: the clusters laid; Files only: the entries gone through). */
unsigned fdg_permille(const struct fdg *d);
/* (D3) The volume looked at again, other programs having changed it between two moves (or opened a file the run
   would move): the table, the entries and the way's place made anew from what is on the disk now, the figures of
   the moves made so far kept (and the files in pieces at the very start). room for fdg_count's entries now. */
int fdg_relook(struct fdg *d, void *room, unsigned long entries);
/* 1 if first is the first cluster of an entry the run may move (not one that stays): opened now, the run looks
   again before its next move (fdg_relook) and leaves it be. */
int fdg_would_move(const struct fdg *d, unsigned long first);
/* (Disk Tools: a map cell clicked) The path ("\\DOCS\\F1.DAT": short names, from the table, nothing read) of the
   file or folder with the first cluster in cell `cell` of `cells` (fdg_map's spread) that one has: 0, or -1 (the
   cell is free or bad, or its clusters are a staying file's whose entry the table doesn't know). */
int fdg_name(const struct fdg *d, unsigned long cell, unsigned long cells, char *out, unsigned long room);

#endif
