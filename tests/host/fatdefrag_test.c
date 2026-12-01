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

/* (-o, D3) the files a program has open: their first clusters */
static unsigned long opened[2];

static int test_open(void *ctx, unsigned long first)
{
    (void)ctx;
    return first && (first == opened[0] || first == opened[1]);
}

/* an entry's runs, by its chain on the disk */
static unsigned long runs_of(struct fat_vol *v, unsigned long c)
{
    unsigned long next, runs = 1;
    for (;;) {
        if (fat_get(v, c, &next) != 0 || fat_is_end(v, next))
            return runs;
        if (next != c + 1)
            runs++;
        c = next;
    }
}

/* (-r, D3) another program's file, written between two moves: \NEWFILE.DAT, three clusters and a bit of a known
   pattern; 0, or the step's error */
static int other_write(struct fat_vol *v)
{
    struct fat_file f;
    unsigned long n = 3ul * v->spc * FAT_SECTOR + 77, i;
    unsigned char *b = malloc(n);
    int e;
    for (i = 0; i < n; i++)
        b[i] = (unsigned char)(i * 7 + 3);
    if ((e = fat_create(v, "\\NEWFILE.DAT", 0, &f)) == 0) {
        if (fat_write(&f, b, n) != (long)n)
            e = -1;
        if (fat_close(&f) != 0)
            e = -1;
    }
    free(b);
    return e;
}

static int new_file_whole(struct fat_vol *v)
{
    struct fat_file f;
    unsigned long n = 3ul * v->spc * FAT_SECTOR + 77, i;
    unsigned char *b = malloc(n + 1);
    int ok = fat_open(v, "\\NEWFILE.DAT", &f) == 0 && fat_read(&f, b, n + 1) == (long)n;
    for (i = 0; ok && i < n; i++)
        ok = b[i] == (unsigned char)(i * 7 + 3);
    if (f.v)
        fat_close(&f);
    free(b);
    return ok;
}

static const char *way_name(int w) { return w == FDG_FULL ? "full" : w == FDG_FILES ? "files" : "none"; }

int main(int argc, char **argv)
{
    static struct fat_vol v;
    static struct fdg d;
    int way = FDG_LOOK, hidden = 0, verbose = 0, names = 0, open = 0, a, e;
    unsigned long kmax = 0, entries, steps = 0, relook_at = 0, open_new = 0;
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
        else if (!strcmp(argv[a], "-o"))
            open = 1;
        else if (!strcmp(argv[a], "-r") && a + 1 < argc - 1)
            relook_at = strtoul(argv[++a], 0, 10);
        else if (!strcmp(argv[a], "-R") && a + 1 < argc - 1)    /* (-r's file kept open, closed N moves later) */
            relook_at = strtoul(argv[++a], 0, 10), open_new = 1;
        else if (!strcmp(argv[a], "-k") && a + 1 < argc - 1)
            kmax = strtoul(argv[++a], 0, 10);
        else if (!strcmp(argv[a], "-c") && a + 1 < argc - 1)
            cut = strtoul(argv[++a], 0, 10);
        else
            break;
    }
    if (a != argc - 1 || !(f = fopen(argv[a], way == FDG_LOOK ? "rb" : "r+b"))) {
        fprintf(stderr, "fatdefrag_test [-l|-u|-f] [-h] [-v] [-n] [-o] [-r MOVES] [-k CLUSTERS] [-c N] IMAGE\n");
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
    if (open) {                                 /* (the first two files in pieces open in a program: they stay) */
        unsigned long i, k = 0;
        for (i = 0; i < d.nheads && k < 2; i++)
            if (!(d.head[i].attr & FAT_A_DIR) && runs_of(&v, d.head[i].first) > 1)
                opened[k++] = d.head[i].first;
        d.is_open = test_open;
        if ((e = fdg_begin(&d, &v, room, entries, buf, kmax * v.spc * FAT_SECTOR, way, hidden)) != 0) {
            printf("begin again: %d\n", e);
            return 1;
        }
        printf("  open: %lu files left where they are\n", d.open_left);
    }
    while ((e = fdg_step(&d)) == FDG_MOVED) {
        steps++;
        if (steps > 200000) {                   /* (a step that makes no headway: the run would never end) */
            printf("  no end after %lu moves\n", steps);
            return 5;
        }
        if (relook_at && (steps == relook_at || (open_new && steps == relook_at + 4))) {
            unsigned long more;
            void *room2;
            /* (another program writes between two moves: looked at again; -R: its file open, left where it is,
               then closed four moves later, looked at again) */
            if (steps == relook_at && (e = other_write(&v)) != 0) {
                printf("  another's write: %d\n", e);
                return 1;
            }
            if (open_new && steps == relook_at) {
                struct fat_file f;
                if (fat_open(&v, "\\NEWFILE.DAT", &f) == 0) {
                    opened[0] = f.first;
                    fat_close(&f);
                }
                d.is_open = test_open;
            } else if (open_new) {
                opened[0] = 0;
            }
            if ((e = fdg_count(&v, &more)) != 0 || !(room2 = malloc(fdg_room(&v, more)))
                || (e = fdg_relook(&d, room2, more)) != 0) {
                printf("  looked again: %d\n", e);
                return 1;
            }
            free(room);
            room = room2;
            printf("  looked again after %lu moves: files %lu, in pieces %lu, open %lu, looks again %lu\n", steps,
                   d.files, d.in_pieces, d.open_left, d.relooks);
        }
    }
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
    if (open)
        printf("  open files still in pieces: %lu of 2\n", (unsigned long)((opened[0] && runs_of(&v, opened[0]) > 1)
               + (opened[1] && runs_of(&v, opened[1]) > 1)));
    if (relook_at && d.relooks && !new_file_whole(&v)) {
        printf("  the new file isn't whole\n");
        return 4;
    }
    free(buf);
    free(room);
    fclose(f);
    return 0;
}
