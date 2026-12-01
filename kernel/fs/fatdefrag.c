/* DEFRAG's engine (fatdefrag.h; docs/v1/defrag.md, D1). A walk of the folders from the root gives every entry
 * with clusters a number (its fdg_head: where its short entry is) and every cluster a word: free, bad, staying,
 * the head of an entry's chain (the entry's number), or the cluster before it in its chain, with flags for a
 * folder's cluster and a chain in pieces. A move needs nothing else: the one pointer to a run is the word's.
 * Then Files only goes through the files in pieces, each to the first free run long enough; Full keeps a cursor
 * from the data area's start and brings the next cluster of the folders' chains, then of the files', to it,
 * moving what is there out of the way first. */
#include <string.h>

#include "fatdefrag.h"

#define T_FREE   0x00000000ul
#define T_STAY   0xFFFFFFFFul                   /* in use, not moved: a staying entry's, a folder's first */
#define T_BAD    0xFFFFFFFEul
#define T_UNSEEN 0xFFFFFFFDul                   /* (while the table is made) in use, nobody's yet */
#define T_HEAD   0x80000000ul                   /* the low 28 bits: the head's number */
#define T_PIECES 0x40000000ul                   /* its chain was in pieces (the map's) */
#define T_DIR    0x20000000ul                   /* a folder's cluster (entries in it move with it) */
#define T_MASK   0x0FFFFFFFul                   /* the head's number, or the cluster before */

#define FH_STAY   1                             /* fdg_head.flags: it doesn't move */
#define FH_PIECES 2                             /* its chain is in pieces */
#define FH_FAILED 4                             /* (Files only) no free run long enough, this round */
#define FH_PLACED 8                             /* (Full) laid in its place */
#define FH_OPEN   16                            /* (D3) open in a program: it stays, for this look */

#define DEPTH 40                                /* folders deeper than this: refused (FAT_ECORRUPT) */

static int special(unsigned long t) { return t >= T_UNSEEN; }
static int is_cluster(const struct fat_vol *v, unsigned long c) { return c >= 2 && c <= v->clusters + 1; }
static unsigned long csize(const struct fat_vol *v) { return (unsigned long)v->spc * FAT_SECTOR; }
static unsigned long lba_of(const struct fat_vol *v, unsigned long c) { return v->data_start + (c - 2) * v->spc; }

static unsigned long bad_mark(const struct fat_vol *v)
{
    return v->fat == 12 ? 0xFF7ul : v->fat == 16 ? 0xFFF7ul : 0x0FFFFFF7ul;
}

static unsigned long first_of(const struct fat_vol *v, const unsigned char *e)
{
    unsigned long first = (unsigned long)e[26] | (unsigned long)e[27] << 8;
    if (v->fat == 32)
        first |= ((unsigned long)e[20] | (unsigned long)e[21] << 8) << 16;
    return first;
}

/* ---- the walk: every entry of every folder (not ".", "..", deleted ones, long names' parts, the label) */

struct wframe {
    unsigned long first, clus, sec;
    unsigned ent;
};

typedef int (*walk_fn)(void *ctx, const unsigned char *e, unsigned long lba, unsigned off);

static int walk(struct fat_vol *v, walk_fn fn, void *ctx)
{
    struct wframe st[DEPTH + 1];
    unsigned char sec[FAT_SECTOR];
    unsigned long have = 0xFFFFFFFFul;
    int sp = 0, r;

    memset(&st[0], 0, sizeof st[0]);
    st[0].first = st[0].clus = v->fat == 32 ? v->root_cluster : 0;
    sp = 1;
    while (sp > 0) {
        struct wframe *f = &st[sp - 1];
        unsigned long lba;
        const unsigned char *e;
        if (f->ent == FAT_SECTOR / 32) {
            f->ent = 0;
            f->sec++;
            if (f->first && f->sec == v->spc) {
                unsigned long next;
                f->sec = 0;
                if (fat_get(v, f->clus, &next) != 0)
                    return FAT_EIO;
                if (fat_is_end(v, next) || !is_cluster(v, next)) {
                    sp--;
                    continue;
                }
                f->clus = next;
            }
        }
        if (!f->first) {                        /* a FAT12/16 root: its fixed sectors */
            if (f->sec >= v->root_sectors) {
                sp--;
                continue;
            }
            lba = v->root_start + f->sec;
        } else {
            lba = lba_of(v, f->clus) + f->sec;
        }
        if (lba != have) {
            if (v->read(v->ctx, lba, sec, 1) != 0)
                return FAT_EIO;
            have = lba;
        }
        e = sec + 32 * f->ent++;
        if (e[0] == 0) {                        /* the folder's end */
            sp--;
            continue;
        }
        if (e[0] == 0xE5 || e[0] == '.' || (e[11] & 0x3F) == FAT_A_LFN || (e[11] & FAT_A_LABEL))
            continue;
        if ((r = fn(ctx, e, lba, (unsigned)(e - sec))) != 0)
            return r;
        if ((e[11] & FAT_A_DIR) && is_cluster(v, first_of(v, e))) {
            if (sp > DEPTH)
                return FAT_ECORRUPT;
            f = &st[sp++];
            memset(f, 0, sizeof *f);
            f->first = f->clus = first_of(v, e);
        }
    }
    return FAT_OK;
}

/* ---- counting */

struct counting {
    struct fat_vol *v;
    unsigned long n;
};

static int count_one(void *ctx, const unsigned char *e, unsigned long lba, unsigned off)
{
    struct counting *k = ctx;
    (void)lba, (void)off;
    if (first_of(k->v, e))
        k->n++;
    return 0;
}

int fdg_count(struct fat_vol *v, unsigned long *entries)
{
    struct counting k;
    int r;
    k.v = v;
    k.n = v->fat == 32 ? 1 : 0;                 /* (FAT32's root: an entry of its own here, its chain's) */
    r = walk(v, count_one, &k);
    *entries = k.n;
    return r;
}

unsigned long fdg_room(const struct fat_vol *v, unsigned long entries)
{
    unsigned long t = (v->clusters + 2) * sizeof(unsigned long);
    t = (t + 7) & ~7ul;
    return t + (entries + 1) * sizeof(struct fdg_head);
}

/* ---- the table */

/* Entry h's chain given its words; its length and whether it is in pieces. FAT_ECORRUPT where a chain meets a
   cluster that isn't in use or is somebody's already (CHKDSK's to say). */
static int claim(struct fdg *d, unsigned long h)
{
    struct fat_vol *v = d->v;
    struct fdg_head *hd = &d->head[h];
    unsigned long c = hd->first, prev = 0, n = 0, next, runs = 1, flags;
    int dir = (hd->attr & FAT_A_DIR) != 0;
    flags = dir ? T_DIR : 0;
    for (;;) {
        if (d->tab[c] != T_UNSEEN)
            return FAT_ECORRUPT;
        if (hd->flags & FH_STAY)
            d->tab[c] = T_STAY;
        else if (dir && !prev)
            d->tab[c] = T_STAY;                 /* (a folder's first cluster: "." and ".." name it) */
        else
            d->tab[c] = (prev ? prev : (T_HEAD | h)) | flags;
        n++;
        if (fat_get(v, c, &next) != 0)
            return FAT_EIO;
        if (fat_is_end(v, next))
            break;
        if (!is_cluster(v, next) || n > v->clusters)
            return FAT_ECORRUPT;
        if (next != c + 1)
            runs++;
        prev = c;
        c = next;
    }
    hd->len = n;
    if (runs > 1) {
        hd->flags |= FH_PIECES;
        if (!(hd->flags & FH_STAY) && !dir) {  /* (the map's: a file's clusters shown in pieces; a folder's first
                                                   cluster stays, so a folder is in two places by nature) */
            c = hd->first;
            while (!fat_is_end(v, c) && is_cluster(v, c)) {
                if (!special(d->tab[c]))
                    d->tab[c] |= T_PIECES;
                if (fat_get(v, c, &next) != 0)
                    return FAT_EIO;
                c = next;
            }
        }
    }
    return FAT_OK;
}

static int add_head(void *ctx, const unsigned char *e, unsigned long lba, unsigned off)
{
    struct fdg *d = ctx;
    struct fdg_head *hd;
    unsigned long first = first_of(d->v, e);
    if (!first)
        return 0;
    if (!is_cluster(d->v, first) || d->nheads >= d->cap)
        return FAT_ECORRUPT;
    hd = &d->head[d->nheads++];
    memset(hd, 0, sizeof *hd);
    hd->first = first, hd->lba = lba, hd->off = (unsigned short)off, hd->attr = e[11];
    memcpy(hd->name, e, 11);
    if ((unsigned char)hd->name[0] == 0x05)     /* (a first byte E5h, kept as 05h: E5h marks a deleted entry) */
        hd->name[0] = (char)0xE5;
    if ((e[11] & FAT_A_SYSTEM) || ((e[11] & FAT_A_HIDDEN) && !d->hidden && !(e[11] & FAT_A_DIR)))
        hd->flags |= FH_STAY;
    else if (d->is_open && !(e[11] & FAT_A_DIR) && d->is_open(d->open_ctx, first)) {
        hd->flags |= FH_STAY | FH_OPEN;         /* (a program has it open: its clusters stay, this look) */
        d->open_left++;
    }
    return 0;
}

static int in_pieces(const struct fdg *d)
{
    unsigned long i, n = 0;
    for (i = 0; i < d->nheads; i++)
        if (!(d->head[i].attr & FAT_A_DIR) && !(d->head[i].flags & FH_STAY) && (d->head[i].flags & FH_PIECES))
            n++;
    return (int)n;
}

int fdg_begin(struct fdg *d, struct fat_vol *v, void *room, unsigned long entries, unsigned char *buf,
              unsigned long buflen, int way, int hidden)
{
    unsigned long c, t, i;
    int (*is_open)(void *, unsigned long) = d->is_open;
    void *open_ctx = d->open_ctx;
    int r;

    memset(d, 0, sizeof *d);
    d->is_open = is_open, d->open_ctx = open_ctx;
    d->v = v, d->way = way, d->hidden = hidden, d->buf = buf;
    d->bufclus = buflen / csize(v);
    if (!d->bufclus)
        return FAT_EINVAL;
    if (way != FDG_LOOK && !v->write)
        return FAT_EROFS;
    d->tab = room;
    t = ((v->clusters + 2) * sizeof(unsigned long) + 7) & ~7ul;
    d->head = (struct fdg_head *)((unsigned char *)room + t);
    for (c = 2; c <= v->clusters + 1; c++) {    /* the FAT's: free, bad, in use */
        unsigned long next;
        if (fat_get(v, c, &next) != 0)
            return FAT_EIO;
        d->tab[c] = !next ? T_FREE : next == bad_mark(v) ? T_BAD : T_UNSEEN;
    }
    d->cap = entries;
    if (v->fat == 32) {                         /* FAT32's root: head 0, no entry (its first stays) */
        memset(&d->head[0], 0, sizeof d->head[0]);
        d->head[0].first = v->root_cluster;
        d->head[0].attr = FAT_A_DIR;
        d->nheads = 1;
    }
    if ((r = walk(v, add_head, d)) != 0)
        return r;
    for (i = 0; i < d->nheads; i++)
        if ((r = claim(d, i)) != 0)
            return r;
    for (c = 2; c <= v->clusters + 1; c++)
        if (d->tab[c] == T_UNSEEN)              /* in use and nobody's: lost (CHKDSK /F first) */
            return FAT_ECORRUPT;
    d->files = d->dirs = 0;
    for (i = 0; i < d->nheads; i++) {
        if (d->head[i].attr & FAT_A_DIR)
            d->dirs++;
        else
            d->files++;
        if (d->head[i].flags & FH_STAY)
            d->stays++;
    }
    d->in_pieces = d->in_pieces_before = (unsigned long)in_pieces(d);
    d->free_runs = fdg_free_runs(d, &d->free_clusters);
    d->cursor = 2;
    return FAT_OK;
}

/* ---- a move */

/* Clusters src .. src+k-1 (consecutive in their chain) to the free dst .. dst+k-1. */
static int move(struct fdg *d, unsigned long src, unsigned long dst, unsigned long k)
{
    struct fat_vol *v = d->v;
    unsigned long tsrc = d->tab[src], flags = tsrc & (T_DIR | T_PIECES), next, i, secs = k * v->spc;
    int r;

    if (fat_get(v, src + k - 1, &next) != 0)
        return FAT_EIO;
    /* 1: the data */
    if (v->read(v->ctx, lba_of(v, src), d->buf, (unsigned)secs) != 0)
        return FAT_EIO;
    if ((r = fat_sectors_write(v, lba_of(v, dst), d->buf, secs)) != 0)
        return r;
    /* 2: the new run's chain, ending where the old one did */
    for (i = 0; i + 1 < k; i++)
        if ((r = fat_set(v, dst + i, dst + i + 1)) != 0)
            return r;
    if ((r = fat_set(v, dst + k - 1, next)) != 0)
        return r;
    /* 3: the one pointer to it */
    if (tsrc & T_HEAD) {
        struct fdg_head *hd = &d->head[tsrc & T_MASK];
        unsigned char s[FAT_SECTOR], *e = s + hd->off;
        if ((r = fat_sector_get(v, hd->lba, s)) != 0)
            return r;
        e[26] = (unsigned char)dst, e[27] = (unsigned char)(dst >> 8);
        if (v->fat == 32)
            e[20] = (unsigned char)(dst >> 16), e[21] = (unsigned char)(dst >> 24);
        if ((r = fat_sector_put(v, hd->lba, s)) != 0)
            return r;
        hd->first = dst;
    } else if ((r = fat_set(v, tsrc & T_MASK, dst)) != 0) {
        return r;
    }
    /* 4: the old run freed */
    for (i = 0; i < k; i++)
        if ((r = fat_set(v, src + i, 0)) != 0)
            return r;
    /* the table (Files only: the file is going to one run, so its clusters aren't shown in pieces) */
    if (d->way == FDG_FILES)
        flags &= ~T_PIECES;
    d->tab[dst] = (tsrc & ~T_PIECES) | (flags & T_PIECES);
    for (i = 1; i < k; i++)
        d->tab[dst + i] = (dst + i - 1) | flags;
    for (i = 0; i < k; i++)
        d->tab[src + i] = T_FREE;
    if (!fat_is_end(v, next) && is_cluster(v, next) && !special(d->tab[next]))
        d->tab[next] = (d->tab[next] & ~T_MASK) | (dst + k - 1);
    if (flags & T_DIR) {                        /* entries in a folder's clusters: where they are now */
        unsigned long lo = lba_of(v, src), hi = lo + secs, j;
        for (j = 0; j < d->nheads; j++)
            if (d->head[j].lba >= lo && d->head[j].lba < hi)
                d->head[j].lba = d->head[j].lba - lo + lba_of(v, dst);
    }
    d->moves++;
    d->moved_clusters += k;
    d->read_at = src, d->write_at = dst, d->moved_n = k;
    return FAT_OK;
}

/* The clusters from c on that follow one another in c's chain, up to max. */
static unsigned long run_from(struct fdg *d, unsigned long c, unsigned long max)
{
    unsigned long n = 1, next;
    while (n < max && fat_get(d->v, c + n - 1, &next) == 0 && next == c + n && !special(d->tab[c + n]))
        n++;
    return n;
}

/* The free clusters from c on, up to max. */
static unsigned long free_from(const struct fdg *d, unsigned long c, unsigned long max)
{
    unsigned long n = 0;
    while (n < max && c + n <= d->v->clusters + 1 && d->tab[c + n] == T_FREE)
        n++;
    return n;
}

/* The first free run of at least n clusters: its first, or 0. */
static unsigned long first_fit(const struct fdg *d, unsigned long n)
{
    unsigned long c = 2, last = d->v->clusters + 1;
    while (c <= last) {
        unsigned long k;
        if (d->tab[c] != T_FREE) {
            c++;
            continue;
        }
        k = free_from(d, c, n);
        if (k >= n)
            return c;
        c += k;
    }
    return 0;
}

/* The last free cluster above c, and how many free ones end there (up to max): *n; 0 if none. */
static unsigned long last_free(const struct fdg *d, unsigned long above, unsigned long max, unsigned long *n)
{
    unsigned long c = d->v->clusters + 1, k = 0;
    while (c > above && d->tab[c] != T_FREE)
        c--;
    if (c <= above)
        return 0;
    while (k < max && c - k > above && d->tab[c - k] == T_FREE)
        k++;
    *n = k;
    return c - k + 1;
}

/* ---- the end */

static int finish(struct fdg *d)
{
    unsigned long i;
    int r;
    for (i = 0; i < d->nheads; i++) {           /* (what is in pieces now, for the summary) */
        struct fdg_head *hd = &d->head[i];
        unsigned long c = hd->first, next;
        hd->flags &= ~FH_PIECES;
        for (;;) {
            if (fat_get(d->v, c, &next) != 0)
                return FAT_EIO;
            if (fat_is_end(d->v, next) || !is_cluster(d->v, next))
                break;
            if (next != c + 1)
                hd->flags |= FH_PIECES;
            c = next;
        }
    }
    d->in_pieces = (unsigned long)in_pieces(d);
    d->free_runs = fdg_free_runs(d, &d->free_clusters);
    d->read_at = d->write_at = d->moved_n = 0;
    if (d->way != FDG_LOOK && d->moves) {
        unsigned long c = 2;
        while (c <= d->v->clusters + 1 && d->tab[c] != T_FREE)
            c++;
        d->v->free_count = d->free_clusters;    /* (FAT32's FSInfo: the count known exactly, not "unknown", which
                                                   fat_set leaves and fsck.fat asks to set) */
        d->v->next_free = c <= d->v->clusters + 1 ? c : 2;
        if ((r = fat_flush(d->v)) != 0)
            return r;
    }
    d->phase = 2;
    return FDG_DONE;
}

/* ---- Files only: each file in pieces to the first free run long enough, in the folders' order; a round
   again while one moved something and others found no room */

static int step_files(struct fdg *d)
{
    for (;;) {
        struct fdg_head *hd;
        unsigned long dst, k, next;
        int r;
        if (!d->at) {
            if (d->item >= d->nheads) {
                unsigned long i, failed = 0;
                for (i = 0; i < d->nheads; i++)
                    if (d->head[i].flags & FH_FAILED)
                        failed++;
                if (!failed || !d->moved_round)
                    break;
                for (i = 0; i < d->nheads; i++)
                    d->head[i].flags &= ~FH_FAILED;
                d->item = 0, d->moved_round = 0, d->left = 0;
                continue;
            }
            hd = &d->head[d->item];
            if ((hd->attr & FAT_A_DIR) || (hd->flags & FH_STAY) || !(hd->flags & FH_PIECES)) {
                d->item++;
                continue;
            }
            if (!(d->base = first_fit(d, hd->len))) {
                hd->flags |= FH_FAILED;
                d->left++;
                d->item++;
                continue;
            }
            d->at = hd->first;
            d->placed = 0;
        }
        hd = &d->head[d->item];
        dst = d->base + d->placed;
        k = run_from(d, d->at, d->bufclus);
        if ((r = move(d, d->at, dst, k)) != 0)
            return r;
        d->placed += k;
        d->moved_round = 1;
        if (fat_get(d->v, dst + k - 1, &next) != 0)
            return FAT_EIO;
        if (fat_is_end(d->v, next)) {           /* the file is one run */
            hd->flags &= ~FH_PIECES;
            d->at = 0;
            d->item++;
        } else {
            d->at = next;
        }
        return FDG_MOVED;
    }
    return finish(d);
}

/* ---- Full: the folders' chains (but their first clusters), then the files', laid from the start. A file that
   would be cut by a cluster that stays (a folder's first, a system file) waits while the largest later file that
   fits the room before it goes there, as long as one does. */

static int wanted(const struct fdg *d, const struct fdg_head *hd)
{
    return !(hd->flags & (FH_STAY | FH_PLACED)) && ((hd->attr & FAT_A_DIR) != 0) == (d->phase == 0);
}

/* The clusters from c on that aren't staying or bad, up to max. */
static unsigned long room_from(const struct fdg *d, unsigned long c, unsigned long max)
{
    unsigned long n = 0;
    while (n < max && c + n <= d->v->clusters + 1 && d->tab[c + n] != T_STAY && d->tab[c + n] != T_BAD)
        n++;
    return n;
}

static int step_full(struct fdg *d)
{
    struct fat_vol *v = d->v;
    unsigned long last = v->clusters + 1, spins = 0;
    for (;;) {
        struct fdg_head *hd;
        unsigned long next;
        while (d->cursor <= last && (d->tab[d->cursor] == T_STAY || d->tab[d->cursor] == T_BAD))
            d->cursor++;
        if (d->cursor > last)
            return finish(d);
        if (!d->at) {                           /* the next entry */
            if (d->item >= d->nheads) {
                if (++d->phase >= 2)
                    return finish(d);
                d->item = 0;
                continue;
            }
            if (!wanted(d, &d->head[d->item])) {
                d->item++;
                continue;
            }
            d->cur = d->item;
            hd = &d->head[d->cur];
            if (d->phase == 1) {                /* (a file the room before a staying cluster would cut) */
                unsigned long room = room_from(d, d->cursor, hd->len), j, best = 0, blen = 0;
                if (room < hd->len) {
                    for (j = d->item + 1; j < d->nheads; j++)
                        if (wanted(d, &d->head[j]) && d->head[j].len <= room && d->head[j].len > blen)
                            best = j, blen = d->head[j].len;
                    if (blen) {
                        d->cur = best, hd = &d->head[best];
                    } else if (d->cursor + room <= last) {      /* (none fits: the room is left free, and the
                                                   file goes whole after what stays, rather than in pieces) */
                        d->cursor += room;
                        continue;
                    }
                }
            }
            d->at = hd->first;
            if (hd->attr & FAT_A_DIR) {         /* (a folder: from its second cluster) */
                if (fat_get(v, d->at, &next) != 0)
                    return FAT_EIO;
                if (fat_is_end(v, next) || !is_cluster(v, next)) {
                    hd->flags |= FH_PLACED;
                    d->at = 0;
                    continue;
                }
                d->at = next;
            }
        }
        if (d->at == d->cursor) {               /* in its place already */
            d->tab[d->cursor] &= ~T_PIECES;
            d->cursor++;
        } else if (d->tab[d->cursor] != T_FREE) {       /* somebody else's: out of the way, to the free end */
            unsigned long k = run_from(d, d->cursor, d->bufclus), n = 0, to;
            int r;
            to = last_free(d, d->cursor, k, &n);
            if (!to)
                return finish(d);               /* (no free cluster at all: as far as it goes) */
            if (n < k)
                k = n;
            if ((r = move(d, d->cursor, to, k)) != 0)
                return r;
            return FDG_MOVED;
        } else {                                /* free: the entry's next run brought here */
            unsigned long k = run_from(d, d->at, d->bufclus), room = free_from(d, d->cursor, k), i;
            int r;
            if (room < k)
                k = room;
            if ((r = move(d, d->at, d->cursor, k)) != 0)
                return r;
            for (i = 0; i < k; i++)
                d->tab[d->cursor + i] &= ~T_PIECES;
            d->cursor += k;
            d->at = d->cursor - 1;              /* (its next is looked for below, as an in-place one's) */
            spins = 4095;                       /* (a move: the step ends below) */
        }
        if (fat_get(v, d->cursor - 1, &next) != 0)
            return FAT_EIO;
        if (fat_is_end(v, next) || !is_cluster(v, next)) {
            d->head[d->cur].flags |= FH_PLACED;
            d->at = 0;
            if (d->cur == d->item)
                d->item++;
        } else {
            d->at = next;
        }
        if (++spins >= 4096)                    /* (a step stays short: the caller draws, and others run) */
            return FDG_MOVED;
    }
}

int fdg_step(struct fdg *d)
{
    if (d->phase == 2 || d->way == FDG_LOOK)
        return FDG_DONE;
    return d->way == FDG_FILES ? step_files(d) : step_full(d);
}

/* ---- what it looks like */

void fdg_map(const struct fdg *d, unsigned char *cells, unsigned long n)
{
    unsigned long total = d->v->clusters, per = total / n, rem = total % n, i;
    for (i = 0; i < n; i++) {                   /* (cell i: per clusters, one more for the first rem) */
        unsigned long a = 2 + i * per + (i < rem ? i : rem);
        unsigned long b = a + per + (i < rem ? 1 : 0), c;
        int got = FDG_FREE, used = 0, pieces = 0, stay = 0, bad = 0;
        if (b <= a)
            b = a + 1;
        for (c = a; c < b && c <= total + 1; c++) {
            unsigned long t = d->tab[c];
            if (d->moved_n && c >= d->read_at && c < d->read_at + d->moved_n)
                got = FDG_READ;
            else if (d->moved_n && c >= d->write_at && c < d->write_at + d->moved_n && got != FDG_READ)
                got = FDG_WRITE;
            if (t == T_FREE)
                continue;
            if (t == T_BAD)
                bad = 1;
            else if (t == T_STAY)
                stay = 1;
            else if (t & T_PIECES)
                pieces = 1;
            else
                used = 1;
        }
        if (got == FDG_FREE)
            got = pieces ? FDG_PIECES : used ? FDG_USED : stay ? FDG_STAY : bad ? FDG_BAD : FDG_FREE;
        cells[i] = (unsigned char)got;
    }
}

unsigned long fdg_free_runs(const struct fdg *d, unsigned long *free_clusters)
{
    unsigned long c, runs = 0, n = 0;
    int in = 0;
    for (c = 2; c <= d->v->clusters + 1; c++) {
        if (d->tab[c] == T_FREE) {
            n++;
            if (!in)
                runs++;
            in = 1;
        } else {
            in = 0;
        }
    }
    *free_clusters = n;
    return runs;
}

int fdg_advice(const struct fdg *d)
{
    unsigned long c, last = 1, fill = 0, used = d->v->clusters - d->free_clusters, i;
    if (d->in_pieces)
        return d->free_clusters * 10 >= d->v->clusters ? FDG_FULL : FDG_FILES;
    if (d->free_runs <= 1)
        return FDG_LOOK;
    for (c = d->v->clusters + 1; c >= 2; c--)
        if (d->tab[c] != T_FREE && !special(d->tab[c])) {
            last = c;                           /* (the last cluster a file that moves has) */
            break;
        }
    /* Nothing in pieces: Full for the holes it would fill, as its own gap fill does: a free run below that last
       cluster that a file lying beyond it fits in (what stays where it is leaves holes no later file fits: Full
       leaves those too), if they come to a twentieth of what the files take or more. */
    for (c = 2; c < last;) {
        unsigned long start, n;
        if (d->tab[c] != T_FREE) {
            c++;
            continue;
        }
        for (start = c; c < last && d->tab[c] == T_FREE; c++) ;
        n = c - start;
        for (i = 0; i < d->nheads; i++) {
            const struct fdg_head *hd = &d->head[i];
            if (!(hd->flags & FH_STAY) && !(hd->attr & FAT_A_DIR) && hd->first > start && hd->len <= n) {
                fill += n;
                break;
            }
        }
    }
    return fill && fill * 20 >= used ? FDG_FULL : FDG_LOOK;
}

int fdg_end(struct fdg *d)
{
    return d->phase == 2 ? FDG_DONE : finish(d);
}

unsigned fdg_permille(const struct fdg *d)
{
    unsigned long used, at;
    if (d->phase == 2)
        return 1000;
    if (d->way == FDG_FILES)
        return d->nheads ? (unsigned)(d->item * 1000 / (d->nheads + 1)) : 0;
    used = d->v->clusters > d->free_clusters ? d->v->clusters - d->free_clusters : 1;
    at = d->cursor > 2 ? d->cursor - 2 : 0;
    if (at >= used)
        return 999;
    return used > 4000000ul ? (unsigned)(at / (used / 1000)) : (unsigned)(at * 1000 / used);   /* (32 bits: no
                                                   overflow on a big FAT32) */
}

/* ---- (D3) a cell's file named */

/* The head whose chain has cluster c, from the table: back along the chain to its head; a staying cluster's by
   the heads' first clusters (a folder's first, a staying file's first). -1: none known. */
static long head_of(const struct fdg *d, unsigned long c)
{
    unsigned long steps = 0, i, t;
    for (;;) {
        if (c < 2 || c > d->v->clusters + 1)
            return -1;
        t = d->tab[c];
        if (t == T_STAY) {
            for (i = 0; i < d->nheads; i++)
                if (d->head[i].first == c)
                    return (long)i;
            return -1;
        }
        if (special(t) || t == T_FREE)
            return -1;
        if (t & T_HEAD)
            return (t & T_MASK) < d->nheads ? (long)(t & T_MASK) : -1;
        c = t & T_MASK;
        if (++steps > d->v->clusters)
            return -1;
    }
}

int fdg_name(const struct fdg *d, unsigned long cell, unsigned long cells, char *out, unsigned long room)
{
    unsigned long total = d->v->clusters, per, rem, a, b, c, at = 0;
    long chain[16], h = -1;
    int n = 0, k;
    if (!cells || cell >= cells || room < 2)
        return -1;
    per = total / cells, rem = total % cells;
    a = 2 + cell * per + (cell < rem ? cell : rem);
    b = a + per + (cell < rem ? 1 : 0);
    if (b <= a)
        b = a + 1;
    for (c = a; c < b && c <= total + 1 && h < 0; c++)
        h = head_of(d, c);
    while (h >= 0 && n < 16) {                  /* (the entry, then the folders it is in, up to the root) */
        const struct fdg_head *hd = &d->head[h];
        if (d->v->fat == 32 && hd->first == d->v->root_cluster)
            break;                              /* (FAT32's root: head 0, no name) */
        chain[n++] = h;
        if (hd->lba < d->v->data_start)
            break;                              /* (FAT12 and FAT16: an entry in the root's fixed place) */
        c = 2 + (hd->lba - d->v->data_start) / d->v->spc;
        h = head_of(d, c);                      /* (the folder whose cluster has the entry) */
        if (h == chain[n - 1])
            break;
    }
    if (!n)
        return -1;
    for (k = n - 1; k >= 0; k--) {
        const char *nm = d->head[chain[k]].name;
        int i, j;
        if (at + 14 > room)
            break;
        out[at++] = '\\';
        for (i = 8; i > 0 && nm[i - 1] == ' '; i--) ;
        for (j = 0; j < i; j++)
            out[at++] = nm[j];
        for (i = 3; i > 0 && nm[8 + i - 1] == ' '; i--) ;
        if (i)
            out[at++] = '.';
        for (j = 0; j < i; j++)
            out[at++] = nm[8 + j];
    }
    out[at] = 0;
    return 0;
}

/* ---- (D3) looked at again */

int fdg_relook(struct fdg *d, void *room, unsigned long entries)
{
    unsigned long moves = d->moves, moved = d->moved_clusters, before = d->in_pieces_before, relooks = d->relooks;
    int r = fdg_begin(d, d->v, room, entries, d->buf, d->bufclus * csize(d->v), d->way, d->hidden);
    d->moves = moves, d->moved_clusters = moved, d->in_pieces_before = before, d->relooks = relooks + 1;
    return r;
}

int fdg_would_move(const struct fdg *d, unsigned long first)
{
    unsigned long t;
    if (!d->tab || first < 2 || first > d->v->clusters + 1)
        return 0;
    t = d->tab[first];
    if (special(t) || t == T_FREE || !(t & T_HEAD) || (t & T_MASK) >= d->nheads)
        return 0;
    return !(d->head[t & T_MASK].flags & FH_STAY);
}

