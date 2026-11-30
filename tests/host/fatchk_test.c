/* fatchk_test [-f N|Y] IMAGE: CHKDSK's checker (kernel/fs/fatchk.c, CK1) run on a volume image: what it says of
   each entry, and its figures, printed for tests/host/fatchk_test.sh to compare with tests/host/fatchk.out. -f
   (CK3, CHKDSK /F): the image mended (its lost chains made files, Y, or freed, N), then checked again. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fat.h"
#include "fatchk.h"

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
    if (fseek(f, (long)(lba * FAT_SECTOR), SEEK_SET) != 0)
        return -1;
    return fwrite(buf, FAT_SECTOR, count, f) == count ? 0 : -1;
}

static unsigned long when(void *ctx)
{
    (void)ctx;
    return (unsigned long)((2026 - 1980) << 9 | 11 << 5 | 30) << 16 | (6 << 11 | 30 << 5);
}

static void said(void *ctx, int kind, const char *path, unsigned long a, unsigned long b)
{
    static const char *const names[] = { "?", "first", "chain", "size", "cross", "dots", "dirsize", "lost" };
    (void)ctx;
    printf("  %s %s %lu %lu\n", kind >= 1 && kind <= 7 ? names[kind] : "?", path, a, b);
}

int main(int argc, char **argv)
{
    static struct fat_vol v;
    struct fck_result r;
    unsigned long *own;
    FILE *f;
    int e, fix = argc == 4 && !strcmp(argv[1], "-f"), files = fix && argv[2][0] == 'Y';
    const char *img = argv[argc - 1];
    if ((argc != 2 && !fix) || !(f = fopen(img, fix ? "r+b" : "rb"))) {
        fprintf(stderr, "fatchk_test [-f N|Y] IMAGE\n");
        return 2;
    }
    if ((e = fix ? fat_mount_rw(&v, rd, wr, when, f, 437) : fat_mount(&v, rd, f, 437)) != 0) {
        printf("mount: %d\n", e);
        return 1;
    }
    own = malloc(fck_room(&v));
    if (fix) {
        e = fck_fix(&v, own, files, said, 0, &r);
        printf("  /F %s: %d; recovered %lu; free %lu\n", files ? "Y" : "N", e, r.recovered, r.free_clusters);
        fflush(f);
        memset(&v, 0, sizeof v);
        if ((e = fat_mount(&v, rd, f, 437)) != 0) {
            printf("mount again: %d\n", e);
            return 1;
        }
        printf("  after:\n");
    }
    e = fck_check(&v, own, said, 0, &r);
    printf("  FAT%d: %d; files %lu (hidden %lu), folders %lu; clusters: files %lu, folders %lu, free %lu, bad %lu;"
           " lost %lu in %lu chains; shared %lu; problems %lu\n", v.fat, e, r.files, r.hidden, r.dirs, r.file_clusters,
           r.dir_clusters, r.free_clusters, r.bad_clusters, r.lost_clusters, r.lost_chains, r.crossed, r.problems);
    free(own);
    fclose(f);
    return 0;
}
