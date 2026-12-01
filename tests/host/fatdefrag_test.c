/* fatdefrag_test [-l|-u|-f] [-h] [-v] [-k CLUSTERS] [-c N] IMAGE: DEFRAG's engine (kernel/fs/fatdefrag.c, D1) run on a
   volume image: looked at only (-l, the default), Files only (-u) or Full (-f); -h moves hidden files too; -k: a
   move's most clusters (the buffer's size); -c N: the disk "loses power" at the Nth write (that write and every
   one after fail), as tests/host/fatdefrag_test.sh cuts a run at every point it picks. Prints the figures and a map
   of the volume before and after, for the script to keep (tests/host/fatdefrag.out) and to check. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fat.h"
#include "fatdefrag.h"

static unsigned long writes, cut;

static int rd(void *ctx, unsigned long lba, unsigned char *buf, unsigned count)
{
    FILE *f = ctx;
    if (fseek(f, (long)(lba * FAT_SECTOR), SEEK_SET) != 0)
        return -1;
    return fread(buf, FAT_SECTOR, count, f) == count ? 0 : -1;
}

static int wr(void *ctx, unsigned long lba, const unsigned char *buf, unsigned count)
{
    FILE *f = ctx;
    if (cut && ++writes >= cut)                 /* (the cut: this write and the rest never reach the disk) */
        return -1;
    if (!cut)
        writes++;
    if (fseek(f, (long)(lba * FAT_SECTOR), SEEK_SET) != 0)
        return -1;
    return fwrite(buf, FAT_SECTOR, count, f) == count ? 0 : -1;
}

static unsigned long when(void *ctx)
{
    (void)ctx;
    return (unsigned long)((2026 - 1980) << 9 | 11 << 5 | 30) << 16 | (6 << 11 | 30 << 5);
}

static void show_map(const struct fdg *d)
{
    static const char sym[] = ".#%XB rw";       /* FDG_FREE .. FDG_WRITE */
    unsigned char cells[64];
    int i;
    fdg_map(d, cells, 64);
    printf("  map ");
    for (i = 0; i < 64; i++)
        putchar(sym[cells[i] < 8 ? cells[i] : 0]);
    putchar('\n');
}

/* (-v) the entries in pieces: their first cluster and their runs */
static void show_pieces(struct fdg *d)
{
    unsigned long i;
    for (i = 0; i < d->nheads; i++) {
        unsigned long c = d->head[i].first, next, start = c, runs = 0;
        char line[160];
        int n = 0;
        for (;;) {
            if (fat_get(d->v, c, &next) != 0)
                return;
            if (fat_is_end(d->v, next) || next != c + 1) {
                runs++;
                if (n < 120)
                    n += snprintf(line + n, sizeof line - (size_t)n, " %lu-%lu", start, c);
                if (fat_is_end(d->v, next))
                    break;
                start = next;
            }
            c = next;
        }
        if (runs > 1)
            printf("    pieces: attr %02x first %lu:%s\n", d->head[i].attr, d->head[i].first, line);
    }
}

/* (-n) the names fdg_name gives (D3: Disk Tools' cell clicked): at the look, each file in pieces' path; after a
   run, how many of the entries it names by their first cluster (all, folders' and staying files' too) */
static void show_names(const struct fdg *d, int after)
{
    unsigned long i, named = 0, of = 0;
    char path[300];
    for (i = 0; i < d->nheads; i++) {
        const struct fdg_head *hd = &d->head[i];
        unsigned long c = hd->first, next, runs = 1;
        int ok;
        if (d->v->fat == 32 && hd->first == d->v->root_cluster)
            continue;
        of++;
        ok = fdg_name(d, hd->first - 2, d->v->clusters, path, sizeof path) == 0;
        named += ok;
        if (after || (hd->attr & FAT_A_DIR))
            continue;
        for (;;) {
            if (fat_get(d->v, c, &next) != 0 || fat_is_end(d->v, next))
                break;
            if (next != c + 1)
                runs++;
            c = next;
        }
        if (runs > 1)
            printf("    name: %s\n", ok ? path : "(none)");
    }
    if (after)
        printf("  named %lu of %lu entries\n", named, of);
}

static const char *way_name(int w) { return w == FDG_FULL ? "full" : w == FDG_FILES ? "files" : "none"; }

int main(int argc, char **argv)
{
    static struct fat_vol v;
    static struct fdg d;
    int way = FDG_LOOK, hidden = 0, verbose = 0, names = 0, a, e;
    unsigned long kmax = 0, entries, steps = 0;
    unsigned char *buf;
    void *room;
    FILE *f;
    for (a = 1; a < argc - 1; a++) {
        if (!strcmp(argv[a], "-l"))
            way = FDG_LOOK;
        else if (!strcmp(argv[a], "-u"))
            way = FDG_FILES;
        else if (!strcmp(argv[a], "-f"))
            way = FDG_FULL;
        else if (!strcmp(argv[a], "-h"))
            hidden = 1;
        else if (!strcmp(argv[a], "-v"))
            verbose = 1;
        else if (!strcmp(argv[a], "-n"))
            names = 1;
        else if (!strcmp(argv[a], "-k") && a + 1 < argc - 1)
            kmax = strtoul(argv[++a], 0, 10);
        else if (!strcmp(argv[a], "-c") && a + 1 < argc - 1)
            cut = strtoul(argv[++a], 0, 10);
        else
            break;
    }
    if (a != argc - 1 || !(f = fopen(argv[a], way == FDG_LOOK ? "rb" : "r+b"))) {
        fprintf(stderr, "fatdefrag_test [-l|-u|-f] [-h] [-v] [-n] [-k CLUSTERS] [-c N] IMAGE\n");
        return 2;
    }
    setvbuf(f, 0, _IONBF, 0);                   /* (a cut write must not reach the file later from a buffer) */
    if ((e = way == FDG_LOOK ? fat_mount(&v, rd, f, 437) : fat_mount_rw(&v, rd, wr, when, f, 437)) != 0) {
        printf("mount: %d\n", e);
        return 1;
    }
    if ((e = fdg_count(&v, &entries)) != 0) {
        printf("count: %d\n", e);
        return 1;
    }
    room = malloc(fdg_room(&v, entries));
    if (!kmax)
        kmax = 65536 / ((unsigned long)v.spc * FAT_SECTOR);
    if (!kmax)
        kmax = 1;
    buf = malloc(kmax * v.spc * FAT_SECTOR);
    if ((e = fdg_begin(&d, &v, room, entries, buf, kmax * v.spc * FAT_SECTOR, way, hidden)) != 0) {
        printf("begin: %d\n", e);
        return 1;
    }
    printf("  FAT%d: files %lu, folders %lu, staying %lu; in pieces %lu; free %lu in %lu runs; advice %s\n", v.fat,
           d.files, d.dirs, d.stays, d.in_pieces, d.free_clusters, d.free_runs, way_name(fdg_advice(&d)));
    show_map(&d);
    if (verbose)
        show_pieces(&d);
    if (names && way == FDG_LOOK)
        show_names(&d, 0);
    if (way == FDG_LOOK)
        return 0;
    while ((e = fdg_step(&d)) == FDG_MOVED)
        steps++;
    if (e != FDG_DONE) {
        printf("  /%c: stopped %d at write %lu, after %lu moves\n", way == FDG_FULL ? 'F' : 'U', e, writes, d.moves);
        return 3;
    }
    printf("  /%c%s: %lu moves (%lu clusters), %lu writes\n", way == FDG_FULL ? 'F' : 'U', hidden ? " /H" : "",
           d.moves, d.moved_clusters, writes);
    printf("  after: in pieces %lu; free %lu in %lu runs; left in pieces for want of room %lu\n", d.in_pieces,
           d.free_clusters, d.free_runs, d.left);
    show_map(&d);
    if (verbose)
        show_pieces(&d);
    if (names)
        show_names(&d, 1);
    free(buf);
    free(room);
    fclose(f);
    return 0;
}
