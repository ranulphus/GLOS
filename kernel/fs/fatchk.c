/* CHKDSK's checker of a FAT volume (fatchk.h; docs/v1/shell.md, CHKDSK, CK1). Two walks of the folders: the
 * first gives every entry a number (the root 1) and every cluster of its chain that number as its owner, so a
 * chain that comes back to a cluster of its own loops, and one that comes to another's shares it (marked, the
 * high bit); the second, only where something is shared, says each entry whose chain has a shared cluster. A
 * folder is looked into only by the entry that owns its first cluster, in both walks alike. Then the FAT: the
 * clusters in use that nobody owns are lost, and those another lost cluster doesn't point to begin a chain. */
#include <string.h>

#include "fatchk.h"

#define CROSSED 0x80000000ul
#define LOST    0x7FFFFFFFul
#define OWNER(o) ((o) & ~CROSSED)

struct frame {
    unsigned long first;                /* the folder's first cluster (0: a FAT12/16 root) */
    unsigned long serial;               /* its number */
    unsigned long parent;               /* its parent's first cluster (0: the root) */
    unsigned long clus, left;           /* the cluster being read, and the clusters it may still read */
    unsigned long sec;                  /* the sector within it (a FAT12/16 root: within the root) */
    unsigned ent, index;                /* the entry within the sector; the entry's number in the folder */
    int plen;                           /* its path's length */
    int dots, dots_said;                /* its "." and ".." found right; Invalid sub-directory entry said */
};

struct walk {
    struct fat_vol *v;
    unsigned long *own;
    fck_say_fn say;
    void *ctx;
    struct fck_result *r;
    int pass;                           /* 1: owners given, everything but sharing said; 2: sharing said */
    int io;                             /* a sector couldn't be read (or, mending, written) */
    int fix;                            /* (CK3) mending as it goes, in the first walk (fck_fix) */
    unsigned long serial;
    struct frame st[FCK_DEPTH + 1];
    int sp;
    unsigned char sec[FAT_SECTOR];
    unsigned long sec_lba;              /* the sector in sec (0xFFFFFFFF: none) */
    char path[FCK_DEPTH * 13 + 16];
};

static unsigned long bad_mark(const struct fat_vol *v)
{
    return v->fat == 12 ? 0xFF7ul : v->fat == 16 ? 0xFFF7ul : 0x0FFFFFF7ul;
}

static int is_cluster(const struct fat_vol *v, unsigned long c) { return c >= 2 && c <= v->clusters + 1; }

static unsigned long csize(const struct fat_vol *v) { return (unsigned long)v->spc * FAT_SECTOR; }

static void say(struct walk *w, int kind, const char *path, unsigned long a, unsigned long b)
{
    w->r->problems++;
    if (w->say)
        w->say(w->ctx, kind, path, a, b);
}

/* A chain from first, owned by serial in the first walk: the clusters it has up to its end or the first that
   can't follow (*bad 1); *last its last good one; *shared the first of its clusters another entry has too; *fresh
   those it was the first to own (the summary's, each cluster counted once). A chain that comes round to a cluster
   of its own ends there, that cluster marked shared: MS-DOS 7.1's CHKDSK says such a file is cross linked on it. */
static unsigned long chain(struct walk *w, unsigned long first, unsigned long serial, int *bad, unsigned long *last,
                           unsigned long *shared, unsigned long *fresh)
{
    struct fat_vol *v = w->v;
    unsigned long c = first, n = 0, next;
    *bad = 0, *last = 0, *shared = 0, *fresh = 0;
    for (;;) {
        unsigned long o = w->own[c];
        if (w->pass == 1) {
            if (OWNER(o) == serial) {           /* round to one of its own: it loops */
                w->own[c] = o | CROSSED;
                return n;
            }
            if (OWNER(o)) {
                w->own[c] = o | CROSSED;
                if (!*shared)
                    *shared = c;
            } else {
                w->own[c] = serial;
                ++*fresh;
            }
        } else {
            if ((o & CROSSED) && !*shared)
                *shared = c;
            if (n > v->clusters) {              /* (the loop the first walk cut: the second ends it so) */
                *bad = 1;
                return n;
            }
        }
        n++;
        *last = c;
        if (fat_get(v, c, &next) != 0) {
            w->io = 1;
            return n;
        }
        if (next == bad_mark(v)) {              /* a cluster marked bad, in use */
            *bad = 1;
            return n;
        }
        if (fat_is_end(v, next))
            return n;
        if (!is_cluster(v, next)) {             /* free, reserved, or outside */
            *bad = 1;
            return n;
        }
        if (w->pass == 2 && OWNER(w->own[next]) == serial && (w->own[next] & CROSSED)) {
            if (!*shared)                       /* (round to its own: where the first walk cut it) */
                *shared = next;
            return n;
        }
        c = next;
    }
}

/* The next of a folder's entries (32 bytes), or 0 at its end (or a sector that couldn't be read). */
static const unsigned char *next_entry(struct walk *w, struct frame *f)
{
    struct fat_vol *v = w->v;
    unsigned long lba;
    if (f->ent == FAT_SECTOR / 32) {
        f->ent = 0;
        f->sec++;
        if (f->first && f->sec == v->spc) {     /* the cluster's end: the next of its chain */
            unsigned long next;
            f->sec = 0;
            if (!--f->left || fat_get(v, f->clus, &next) != 0 || fat_is_end(v, next) || !is_cluster(v, next))
                return 0;
            f->clus = next;
        }
    }
    if (!f->first && v->fat != 32) {           /* a FAT12/16 root: its fixed sectors */
        if (f->sec >= v->root_sectors)
            return 0;
        lba = v->root_start + f->sec;
    } else {
        lba = v->data_start + (f->clus - 2) * v->spc + f->sec;
    }
    if (lba != w->sec_lba) {
        if (v->read(v->ctx, lba, w->sec, 1) != 0) {
            w->io = 1;
            return 0;
        }
        w->sec_lba = lba;
    }
    f->index++;
    return w->sec + 32 * f->ent++;
}

/* The entry's short name, "NAME.EXT", after the path's backslash */
static int add_name(struct walk *w, int at, const unsigned char *e)
{
    int i, n = at;
    w->path[n++] = '\\';
    for (i = 0; i < 8 && e[i] != ' '; i++)
        w->path[n++] = (char)(i == 0 && e[0] == 0x05 ? 0xE5 : e[i]);
    if (e[8] != ' ') {
        w->path[n++] = '.';
        for (i = 8; i < 11 && e[i] != ' '; i++)
            w->path[n++] = (char)e[i];
    }
    w->path[n] = 0;
    return n;
}

static void push(struct walk *w, unsigned long first, unsigned long serial, unsigned long parent, unsigned long len,
                 int plen)
{
    struct frame *f = &w->st[w->sp++];
    memset(f, 0, sizeof *f);
    f->first = first, f->serial = serial, f->parent = parent, f->clus = first, f->left = len, f->plen = plen;
}

static unsigned long first_of(const struct fat_vol *v, const unsigned char *e)
{
    unsigned long first = (unsigned long)e[26] | (unsigned long)e[27] << 8;
    if (v->fat == 32)
        first |= ((unsigned long)e[20] | (unsigned long)e[21] << 8) << 16;
    return first;
}

static void count(struct walk *w, int dir, unsigned char attr, unsigned long len)
{
    if (dir) {
        w->r->dirs++;
        w->r->dir_clusters += len;
    } else {
        w->r->files++;
        w->r->file_clusters += len;
        if (attr & FAT_A_HIDDEN) {
            w->r->hidden++;
            w->r->hidden_clusters += len;
        }
    }
}

static unsigned long end_mark(const struct fat_vol *v)
{
    return v->fat == 12 ? 0xFFFul : v->fat == 16 ? 0xFFFFul : 0x0FFFFFFFul;
}

/* (CK3) An entry mended in place: its first cluster and size (the sector it is in, w->sec, written back). */
static void mend(struct walk *w, const unsigned char *ce, unsigned long first, unsigned long size)
{
    unsigned char *e = w->sec + (ce - w->sec);
    e[26] = (unsigned char)first, e[27] = (unsigned char)(first >> 8);
    if (w->v->fat == 32)
        e[20] = (unsigned char)(first >> 16), e[21] = (unsigned char)(first >> 24);
    e[28] = (unsigned char)size, e[29] = (unsigned char)(size >> 8);
    e[30] = (unsigned char)(size >> 16), e[31] = (unsigned char)(size >> 24);
    if (fat_sector_put(w->v, w->sec_lba, w->sec) != 0)
        w->io = 1;
}

static void entry(struct walk *w, struct frame *f, const unsigned char *e)
{
    struct fat_vol *v = w->v;
    unsigned char attr = e[11];
    unsigned long first = first_of(v, e), size, len = 0, last, shared, serial, fresh;
    int dir = (attr & FAT_A_DIR) != 0, bad = 0, plen;
    size = (unsigned long)e[28] | (unsigned long)e[29] << 8 | (unsigned long)e[30] << 16 | (unsigned long)e[31] << 24;
    plen = add_name(w, f->plen, e);
    serial = ++w->serial;
    if (!first || !is_cluster(v, first)) {      /* nothing of its own (an empty file's right), or a cluster that
                                                   can't be */
        if (w->pass == 1) {
            if (first || dir) {                 /* (a folder at cluster 0 is no folder) */
                say(w, FCK_FIRST, w->path, first, size);
                if (w->fix && !dir)
                    mend(w, e, 0, 0);           /* ("entry truncated": nothing of its own) */
            } else if (size) {
                say(w, FCK_SIZE, w->path, size, 0);
                if (w->fix)
                    mend(w, e, 0, 0);
            }
            count(w, dir, attr, 0);
        }
        w->path[f->plen] = 0;
        return;
    }
    len = chain(w, first, serial, &bad, &last, &shared, &fresh);
    if (w->pass == 2) {
        if (shared)
            say(w, FCK_CROSS, w->path, shared, 0);
    } else {
        if (bad) {
            say(w, FCK_CHAIN, w->path, len, last);
            if (w->fix) {                       /* (the chain ended at its last good cluster; the size within it:
                                                   MS-DOS 7.1's /F leaves the size, and its next CHKDSK says
                                                   "Allocation error") */
                if (fat_set(v, last, end_mark(v)) != 0)
                    w->io = 1;
                if (!dir && size > len * csize(v))
                    mend(w, e, first, len * csize(v));
            }
        }
        if (!dir && !bad && size > len * csize(v)) {   /* (a chain too short for the size: MS-DOS 7.1 says
                                                   nothing of one longer than it needs) */
            say(w, FCK_SIZE, w->path, size, len);
            if (w->fix)
                mend(w, e, first, len * csize(v));      /* ("size adjusted") */
        }
        if (dir && size) {
            say(w, FCK_DIRSIZE, w->path, size, 0);
            if (w->fix)
                mend(w, e, first, 0);
        }
        count(w, dir, attr, fresh);
    }
    if (dir && OWNER(w->own[first]) == serial) {        /* (a folder whose first cluster is its own: looked into) */
        if (w->sp <= FCK_DEPTH)
            push(w, first, serial, w->sp == 1 ? 0 : f->first, len, plen);  /* (the root's ".." is 0, FAT32's too) */
        else if (w->pass == 1)
            w->r->deep++;
        return;                                 /* (the path stays: the folder's own) */
    }
    w->path[f->plen] = 0;
}

static void walk(struct walk *w)
{
    struct fat_vol *v = w->v;
    unsigned long rlen = 0;
    w->serial = 1;
    w->sp = 0;
    w->sec_lba = 0xFFFFFFFFul;
    w->path[0] = 0;
    if (v->fat == 32) {                         /* FAT32's root: a chain of its own */
        int bad;
        unsigned long last, shared, fresh;
        rlen = chain(w, v->root_cluster, 1, &bad, &last, &shared, &fresh);
        if (w->pass == 1) {
            if (bad)
                say(w, FCK_CHAIN, "\\", rlen, last);
            w->r->dir_clusters += fresh;
        }
        push(w, v->root_cluster, 1, 0, rlen, 0);
        w->st[0].parent = 0;
    } else {
        push(w, 0, 1, 0, 0, 0);
    }
    while (w->sp > 0 && !w->io) {
        struct frame *f = &w->st[w->sp - 1];
        const unsigned char *e = next_entry(w, f);
        if (!e || e[0] == 0) {                  /* the folder's end */
            if (w->pass == 1 && w->sp > 1 && f->dots < 2 && !f->dots_said)
                say(w, FCK_DOTS, w->path, (unsigned long)f->dots, 0);
            w->sp--;
            w->path[w->sp > 0 ? w->st[w->sp - 1].plen : 0] = 0;
            w->sec_lba = 0xFFFFFFFFul;          /* (the parent's sector read again) */
            continue;
        }
        if (e[0] == 0xE5 || (e[11] & 0x3F) == FAT_A_LFN || (e[11] & FAT_A_LABEL))
            continue;                           /* deleted; a long name's part; the volume's label */
        if (w->sp > 1 && f->index <= 2) {       /* a folder's first two entries: "." then ".." */
            int k = (int)f->index - 1, is = e[0] == '.' && e[1] == (k ? '.' : ' ') && e[2] == ' ';
            unsigned long want = k ? f->parent : f->first, got = first_of(w->v, e);
            if (is && (got == want || (k && !want && got == w->v->root_cluster)))
                f->dots++;
            else if (w->pass == 1 && !f->dots_said) {
                say(w, FCK_DOTS, w->path, (unsigned long)k, 0);
                f->dots_said = 1;
            }
            if (is)
                continue;
        }
        if (e[0] == '.')
            continue;                           /* ("." or ".." anywhere else: not an entry of its own) */
        entry(w, f, e);
    }
}

unsigned long fck_room(const struct fat_vol *v) { return (v->clusters + 2) * sizeof(unsigned long); }

#define LOSTP 0x7FFFFFFEul                      /* (CK3) a lost cluster another lost one points to: no chain's head */
#define ROOT_SECS 256                           /* the root's sectors looked in for a lost chain's entry */

/* (CK3) The root folder's sectors (FAT32's: its chain's), at most ROOT_SECS: how many. */
static unsigned root_secs(struct fat_vol *v, unsigned long *lba)
{
    unsigned n = 0, k;
    unsigned long c, next;
    if (v->fat != 32) {
        for (; n < v->root_sectors && n < ROOT_SECS; n++)
            lba[n] = v->root_start + n;
        return n;
    }
    for (c = v->root_cluster; is_cluster(v, c) && n + v->spc <= ROOT_SECS; c = next) {
        for (k = 0; k < v->spc; k++)
            lba[n++] = v->data_start + (c - 2) * v->spc + k;
        if (fat_get(v, c, &next) != 0 || fat_is_end(v, next))
            break;
    }
    return n;
}

/* (CK3) The lost chains made files in the root, FILE0000.CHK on (past the numbers there already), each as long as
   its chain's clusters; where the root has no room, the rest freed. *files: how many were made. */
static int lost_to_files(struct walk *w, unsigned long *files, unsigned long *freed)
{
    static unsigned long lba[ROOT_SECS];
    struct fat_vol *v = w->v;
    unsigned n = root_secs(v, lba), i, k, num = 0;
    unsigned long c, val, head = 2;
    *files = *freed = 0;
    for (i = 0; i < n; i++) {                   /* (the numbers taken) */
        if (fat_sector_get(v, lba[i], w->sec) != 0)
            return FAT_EIO;
        for (k = 0; k < FAT_SECTOR; k += 32) {
            const unsigned char *e = w->sec + k;
            if (!memcmp(e, "FILE", 4) && !memcmp(e + 8, "CHK", 3) && e[4] >= '0' && e[4] <= '9') {
                unsigned m = (unsigned)(e[4] - '0') * 1000 + (unsigned)(e[5] - '0') * 100 + (unsigned)(e[6] - '0') * 10
                             + (unsigned)(e[7] - '0');
                if (m >= num)
                    num = m + 1;
            }
        }
    }
    for (i = 0; i < n && head <= v->clusters + 1; i++) {
        int put = 0;
        if (fat_sector_get(v, lba[i], w->sec) != 0)
            return FAT_EIO;
        for (k = 0; k < FAT_SECTOR && head <= v->clusters + 1; k += 32) {
            unsigned char *e = w->sec + k;
            unsigned long len = 0, now = v->now ? v->now(v->ctx) : 0;
            if (e[0] != 0 && e[0] != 0xE5)
                continue;
            while (head <= v->clusters + 1 && w->own[head] != LOST)     /* (the next chain's head) */
                head++;
            if (head > v->clusters + 1 || num > 9999)
                break;
            for (c = head; is_cluster(v, c) && (w->own[c] == LOST || w->own[c] == LOSTP) && len <= v->clusters;
                 c = val) {
                len++;
                if (fat_get(v, c, &val) != 0 || fat_is_end(v, val))
                    break;
            }
            memset(e, 0, 32);
            memcpy(e, "FILE0000CHK", 11);
            e[4] = (unsigned char)('0' + num / 1000), e[5] = (unsigned char)('0' + num / 100 % 10);
            e[6] = (unsigned char)('0' + num / 10 % 10), e[7] = (unsigned char)('0' + num % 10);
            e[11] = FAT_A_ARCHIVE;
            e[22] = (unsigned char)now, e[23] = (unsigned char)(now >> 8);
            e[24] = (unsigned char)(now >> 16), e[25] = (unsigned char)(now >> 24);
            e[26] = (unsigned char)head, e[27] = (unsigned char)(head >> 8);
            if (v->fat == 32)
                e[20] = (unsigned char)(head >> 16), e[21] = (unsigned char)(head >> 24);
            len *= csize(v);
            e[28] = (unsigned char)len, e[29] = (unsigned char)(len >> 8);
            e[30] = (unsigned char)(len >> 16), e[31] = (unsigned char)(len >> 24);
            w->own[head] = LOSTP;               /* (made: no head now) */
            num++, ++*files, put = 1;
            head++;
        }
        if (put && fat_sector_put(v, lba[i], w->sec) != 0)
            return FAT_EIO;
    }
    for (c = 2; c <= v->clusters + 1; c++)      /* (no room for the rest: freed) */
        if (w->own[c] == LOST) {
            if (fat_set(v, c, 0) != 0)
                return FAT_EIO;
            ++*freed;
        }
    return 0;
}

static int run(struct fat_vol *v, unsigned long *own, int fix, int lost_files, fck_say_fn sayf, void *ctx,
               struct fck_result *r)
{
    static struct walk w;               /* (some 4 KB: not on a kernel thread's stack) */
    unsigned long c, val, pointed = 0;
    memset(r, 0, sizeof *r);
    memset(own, 0, fck_room(v));
    memset(&w, 0, sizeof w);
    w.v = v, w.own = own, w.say = sayf, w.ctx = ctx, w.r = r, w.fix = fix;
    w.pass = 1;
    walk(&w);
    if (w.io)
        return FAT_EIO;
    for (c = 2; c <= v->clusters + 1; c++)
        if (own[c] & CROSSED)
            r->crossed++;
    for (c = 2; c <= v->clusters + 1; c++) {    /* the FAT: free, bad, lost (said before the sharing, as MS-DOS
                                                   7.1's CHKDSK says them) */
        if (fat_get(v, c, &val) != 0)
            return FAT_EIO;
        if (!val && !own[c])
            r->free_clusters++;                 /* (free, and no chain runs through it: MS-DOS 7.1's count) */
        else if (!val)
            ;
        else if (val == bad_mark(v))
            r->bad_clusters++;
        else if (!own[c]) {
            own[c] = LOST;
            r->lost_clusters++;
        }
    }
    for (c = 2; c <= v->clusters + 1 && r->lost_clusters; c++)
        if (own[c] == LOST && fat_get(v, c, &val) == 0 && is_cluster(v, val) && own[val] == LOST && val != c)
            pointed++;
    if (r->lost_clusters) {
        r->lost_chains = r->lost_clusters > pointed ? r->lost_clusters - pointed : 1;
        if (fix) {                              /* (CK3) made files, or freed */
            unsigned long files = 0, freed = 0;
            if (lost_files) {
                for (c = 2; c <= v->clusters + 1; c++)  /* (every lost cluster another points to: no head) */
                    if ((own[c] == LOST || own[c] == LOSTP) && fat_get(v, c, &val) == 0 && is_cluster(v, val)
                        && own[val] == LOST && val != c)
                        own[val] = LOSTP;
                if (lost_to_files(&w, &files, &freed) != 0)
                    return FAT_EIO;
                r->files += files;              /* (the summary as the volume is now) */
                r->file_clusters += r->lost_clusters - freed;
                r->free_clusters += freed;
            } else {
                for (c = 2; c <= v->clusters + 1; c++)
                    if (own[c] == LOST && fat_set(v, c, 0) != 0)
                        return FAT_EIO;
                r->free_clusters += r->lost_clusters;
            }
            r->recovered = files;
        }
        say(&w, FCK_LOST, "", r->lost_clusters, r->lost_chains);
    }
    if (r->crossed) {                           /* the second walk: each entry with a shared cluster said */
        w.pass = 2;
        w.fix = 0;                              /* (cross-links are said, not mended: MS-DOS 7.1's /F leaves them) */
        walk(&w);
        if (w.io)
            return FAT_EIO;
    }
    if (fix) {
        v->free_count = r->free_clusters;
        if (fat_flush(v) != 0)
            return FAT_EIO;
    }
    return 0;
}

int fck_check(struct fat_vol *v, unsigned long *own, fck_say_fn sayf, void *ctx, struct fck_result *r)
{
    return run(v, own, 0, 0, sayf, ctx, r);
}

int fck_fix(struct fat_vol *v, unsigned long *own, int lost_files, fck_say_fn sayf, void *ctx, struct fck_result *r)
{
    if (!v->write)
        return FAT_EROFS;
    return run(v, own, 1, lost_files, sayf, ctx, r);
}
