/* CHKDSK's checker of a FAT volume (docs/v1/shell.md, CHKDSK; CK1: reading only). Plain C over kernel/fs/fat.c's
 * mounted volume (its geometry, fat_get, its sector callback), so the host's tests run it on images mkfs.fat made
 * and damage was planted in (tests/host/fatchk_test.c). It walks the folders from the root, follows every
 * entry's chain, and says what DOS's CHKDSK says of one: a first cluster that can't be, a chain that runs into a
 * free, reserved or bad cluster, out of the volume or round on itself, a size its chain doesn't fit, a folder
 * whose "." or ".." is missing or wrong, clusters two entries share; then the clusters the FAT has in use that
 * no entry reaches (lost, in chains), and the figures for the summary. Short names (DOS's), as CHKDSK shows. */
#ifndef K_FATCHK_H
#define K_FATCHK_H

#include "fat.h"

enum {
    FCK_FIRST = 1,                      /* its first cluster can't be ("First allocation unit is invalid, entry
                                           truncated"); a: that cluster, b: its size */
    FCK_CHAIN,                          /* its chain runs into a cluster that can't follow (free, reserved, bad,
                                           outside, or one of its own again: "Has invalid allocation unit, file
                                           truncated"); a: the clusters good up to there, b: its last good one */
    FCK_SIZE,                           /* its size and its chain disagree ("Allocation error, size adjusted"); a:
                                           the size, b: the clusters its chain has */
    FCK_CROSS,                          /* it shares cluster a with another entry ("Is cross linked on allocation
                                           unit a"): each of them is said */
    FCK_DOTS,                           /* a folder's "." (a 0) or ".." (a 1) is missing or points elsewhere
                                           ("Invalid sub-directory entry") */
    FCK_DIRSIZE                         /* a folder's entry gives a size (a), where it should give 0 */
};

#define FCK_DEPTH 32                    /* folders deeper than this are not looked into (r->deep counts them) */

struct fck_result {
    unsigned long files, dirs, hidden;  /* entries: files (hidden ones among them), folders (not the root) */
    unsigned long file_clusters, hidden_clusters, dir_clusters;  /* their chains' clusters (the root's: FAT32's) */
    unsigned long bad_clusters, free_clusters;
    unsigned long lost_clusters, lost_chains;
    unsigned long crossed;              /* clusters shared */
    unsigned long problems;             /* each thing said, and the lost chains as one */
    unsigned long deep;
};

/* path: the entry's, DOS's short names from the root ("\DIR\FILE.TXT"; the root itself "\") */
typedef void (*fck_say_fn)(void *ctx, int kind, const char *path, unsigned long a, unsigned long b);

/* The bytes fck_check wants for its table of the clusters' owners (4 a cluster). */
unsigned long fck_room(const struct fat_vol *v);
/* The volume checked, nothing written; own: fck_room's bytes. 0, or FAT_EIO (a sector couldn't be read). */
int fck_check(struct fat_vol *v, unsigned long *own, fck_say_fn say, void *ctx, struct fck_result *r);

#endif
