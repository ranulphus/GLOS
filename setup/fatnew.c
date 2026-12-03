/* Files into a FAT volume fat_format has just made (setup/fatnew.h). Every file and folder takes the clusters after
 * the last one's, so each is one run and the FAT is written once, at the end, from the runs: the files first
 * (their sizes are known as they are copied), then the folders (their entries are known only then). fat_format
 * has written the FATs' sectors empty already: only those that hold the runs' entries are written again. The
 * names are DOS's 8.3 ones, as findfirst gives them; no long names. Open Watcom, real mode, large model. */
#include <dos.h>
#include <io.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include "fatnew.h"

#define MAX_ENTS 256
#define MAX_RUNS 300

char fn_why[96];

static const struct bdisk *disk;
static unsigned long base, data_start, clusters, next, fat_sectors, root_cluster;
static unsigned spc, reserved, root_entries, media;
static int fat;

static struct ent {
    unsigned char name[11], attr;
    unsigned date, time;
    unsigned long start, size;
    int parent;                         /* (-1: the root) */
} __far ents[MAX_ENTS];
static int nents;

static struct run {
    unsigned long start, count;
} __far runs[MAX_RUNS];
static int nruns;

static unsigned char __far *buf;       /* 16 KB, the far heap's */
#define BUFSIZE 16384u
static unsigned char sec[512];

static unsigned rd16(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned long rd32(const unsigned char *p) { return rd16(p) | (unsigned long)rd16(p + 2) << 16; }
static void wr16(unsigned char __far *p, unsigned v) { p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8); }
static void wr32(unsigned char __far *p, unsigned long v) { wr16(p, (unsigned)v), wr16(p + 2, (unsigned)(v >> 16)); }

static int put(unsigned long lba, unsigned count, void __far *from)
{
    int e = bios_io(disk, base + lba, count, from, 1);

    if (e)
        snprintf(fn_why, sizeof fn_why, "the disk's write failed (BIOS error %02Xh, sector %lu)", e, base + lba);
    return e ? -1 : 0;
}

static unsigned long cluster_lba(unsigned long c) { return data_start + (c - 2) * spc; }

int fn_begin(const struct bdisk *b, unsigned long at, unsigned long data, unsigned long n)
{
    int e;

    disk = b, base = at, data_start = data, clusters = n, nents = 0, nruns = 0;
    if (!buf && !(buf = _fmalloc(BUFSIZE))) {
        snprintf(fn_why, sizeof fn_why, "no memory");
        return -1;
    }
    if ((e = bios_io(disk, base, 1, sec, 0)) != 0) {
        snprintf(fn_why, sizeof fn_why, "the new volume's first sector can't be read (BIOS error %02Xh)", e);
        return -1;
    }
    spc = sec[13], reserved = rd16(sec + 14), root_entries = rd16(sec + 17), media = sec[21];
    fat_sectors = rd16(sec + 22) ? rd16(sec + 22) : rd32(sec + 36);
    fat = !rd16(sec + 22) ? 32 : clusters < 4085 ? 12 : 16;
    root_cluster = fat == 32 ? rd32(sec + 44) : 0;
    next = fat == 32 ? root_cluster + 1 : 2;    /* (FAT32's root folder has cluster 2, fat_format's) */
    if (!spc || sec[16] != 2) {
        snprintf(fn_why, sizeof fn_why, "the new volume isn't one fat_format made");
        return -1;
    }
    return 0;
}

/* "NAME.EXT" as a directory entry's 11 bytes: 0, or -1 if it isn't an 8.3 name */
static int name83(const char *s, unsigned char out[11])
{
    unsigned i = 0, j;

    memset(out, ' ', 11);
    for (j = 0; s[j] && s[j] != '.'; j++)
        if (j >= 8)
            return -1;
        else
            out[i++] = (unsigned char)(s[j] >= 'a' && s[j] <= 'z' ? s[j] - 32 : s[j]);
    if (!j)
        return -1;
    if (s[j] == '.')
        for (i = 8, j++; s[j]; j++)
            if (i >= 11)
                return -1;
            else
                out[i++] = (unsigned char)(s[j] >= 'a' && s[j] <= 'z' ? s[j] - 32 : s[j]);
    return 0;
}

/* path's folder's entry: its index, -1 for the root, -2 if it isn't there */
static int parent_of(const char *path)
{
    char part[16];
    unsigned char nm[11];
    const char *p = path, *q;
    int parent = -1, i;

    while ((q = strchr(p, '\\')) != NULL) {
        if ((unsigned)(q - p) >= sizeof part)
            return -2;
        memcpy(part, p, q - p);
        part[q - p] = 0;
        if (name83(part, nm) != 0)
            return -2;
        for (i = 0; i < nents; i++)
            if (ents[i].parent == parent && (ents[i].attr & 0x10) && !_fmemcmp(ents[i].name, nm, 11))
                break;
        if (i == nents)
            return -2;
        parent = i, p = q + 1;
    }
    return parent;
}

/* The entry for path, made (its folder must be there): its index, or -1. */
static int entry(const char *path, unsigned attr)
{
    char part[16];
    unsigned char nm[11];
    int parent = -1, i;
    const char *p = path, *q;

    for (;;) {
        q = strchr(p, '\\');
        if ((unsigned)((q ? q : p + strlen(p)) - p) >= sizeof part) {
            snprintf(fn_why, sizeof fn_why, "%s: not an 8.3 name", path);
            return -1;
        }
        memcpy(part, p, (q ? q : p + strlen(p)) - p);
        part[(q ? q : p + strlen(p)) - p] = 0;
        if (name83(part, nm) != 0) {
            snprintf(fn_why, sizeof fn_why, "%s: not an 8.3 name", path);
            return -1;
        }
        for (i = 0; i < nents; i++)
            if (ents[i].parent == parent && !_fmemcmp(ents[i].name, nm, 11))
                break;
        if (!q)
            break;
        if (i == nents || !(ents[i].attr & 0x10)) {
            snprintf(fn_why, sizeof fn_why, "%s: its folder isn't there", path);
            return -1;
        }
        parent = i, p = q + 1;
    }
    if (i < nents) {
        snprintf(fn_why, sizeof fn_why, "%s is there already", path);
        return -1;
    }
    if (nents == MAX_ENTS) {
        snprintf(fn_why, sizeof fn_why, "too many files");
        return -1;
    }
    _fmemcpy(ents[i].name, nm, 11);
    ents[i].attr = (unsigned char)attr, ents[i].parent = parent, ents[i].start = 0, ents[i].size = 0;
    dos_now(&ents[i].date, &ents[i].time);
    nents++;
    return i;
}

/* the next clusters for n bytes, as a run: its first cluster (0 for none), or 0 with fn_why if the volume is full */
static unsigned long take(unsigned long bytes, int *full)
{
    unsigned long n = (bytes + spc * 512UL - 1) / (spc * 512UL), first = next;

    *full = 0;
    if (!n)
        return 0;
    if (next + n > clusters + 2 || nruns == MAX_RUNS) {
        snprintf(fn_why, sizeof fn_why, nruns == MAX_RUNS ? "too many files" : "the new volume is full");
        *full = 1;
        return 0;
    }
    runs[nruns].start = first, runs[nruns].count = n, nruns++;
    next += n;
    return first;
}

int fn_mkdir(const char *path)
{
    int i;
    const char *leaf = strrchr(path, '\\');
    unsigned char nm[11];

    /* (one there already: done) */
    if (name83(leaf ? leaf + 1 : path, nm) == 0)
        for (i = 0; i < nents; i++)
            if ((ents[i].attr & 0x10) && !_fmemcmp(ents[i].name, nm, 11) && ents[i].parent == parent_of(path))
                return 0;
    return entry(path, 0x10) < 0 ? -1 : 0;
}

int fn_file(const char *path, const char *from, unsigned attr, void (*tick)(unsigned long bytes))
{
    int h, i, full;
    unsigned got;
    unsigned long size, lba, done = 0;
    unsigned date, time;

    if ((i = entry(path, attr)) < 0)
        return -1;
    if (_dos_open(from, 0, &h) != 0) {
        snprintf(fn_why, sizeof fn_why, "%s can't be read", from);
        return -1;
    }
    size = filelength(h);
    if (_dos_getftime(h, &date, &time) == 0)
        ents[i].date = date, ents[i].time = time;
    ents[i].size = size;
    ents[i].start = take(size, &full);
    if (full) {
        _dos_close(h);
        return -1;
    }
    lba = ents[i].start ? cluster_lba(ents[i].start) : 0;
    while (done < size) {
        unsigned n;

        if (_dos_read(h, buf, BUFSIZE, &got) != 0 || !got) {
            snprintf(fn_why, sizeof fn_why, "%s can't be read", from);
            _dos_close(h);
            return -1;
        }
        n = (got + 511) / 512;
        if (got % 512)
            _fmemset(buf + got, 0, n * 512 - got);
        if (put(lba, n, buf) != 0) {
            _dos_close(h);
            return -1;
        }
        lba += n, done += got;
        if (tick)
            tick(got);
    }
    _dos_close(h);
    return 0;
}

int fn_data(const char *path, const void *data, unsigned n)
{
    int i, full;

    if (n > BUFSIZE) {
        snprintf(fn_why, sizeof fn_why, "%s: too large", path);
        return -1;
    }
    if ((i = entry(path, 0x20)) < 0)
        return -1;
    ents[i].size = n;
    ents[i].start = take(n, &full);
    if (full)
        return -1;
    if (!n)
        return 0;
    _fmemset(buf, 0, BUFSIZE);
    _fmemcpy(buf, data, n);
    return put(cluster_lba(ents[i].start), (n + 511) / 512, buf);
}

static void dirent(unsigned char __far *d, const unsigned char __far *name, unsigned attr, unsigned date,
                   unsigned time, unsigned long start, unsigned long size)
{
    _fmemset(d, 0, 32);
    _fmemcpy(d, name, 11);
    d[11] = (unsigned char)attr;
    wr16(d + 14, time), wr16(d + 16, date), wr16(d + 18, date);
    wr16(d + 20, (unsigned)(start >> 16)), wr16(d + 22, time), wr16(d + 24, date), wr16(d + 26, (unsigned)start);
    wr32(d + 28, size);
}

/* a folder's entries (parent's children) from d on, after `first` entries there: how many */
static unsigned children(int parent, unsigned char __far *d)
{
    unsigned k = 0;
    int i;

    for (i = 0; i < nents; i++)
        if (ents[i].parent == parent) {
            dirent(d + 32 * k, ents[i].name, ents[i].attr, ents[i].date, ents[i].time, ents[i].start,
                   ents[i].attr & 0x10 ? 0 : ents[i].size);
            k++;
        }
    return k;
}

static unsigned long fat_entry(unsigned long c, int *r)
{
    unsigned long eoc = fat == 12 ? 0xFFF : fat == 16 ? 0xFFFF : 0x0FFFFFFFUL;

    if (c == 0)
        return (fat == 12 ? 0xF00 : fat == 16 ? 0xFF00 : 0x0FFFFF00UL) | media;
    if (c == 1 || (fat == 32 && c == root_cluster))
        return eoc;
    while (*r < nruns && runs[*r].start + runs[*r].count <= c)
        (*r)++;
    if (*r < nruns && c >= runs[*r].start)
        return c + 1 < runs[*r].start + runs[*r].count ? c + 1 : eoc;
    return 0;
}

int fn_end(void)
{
    static const unsigned char dot[11] = { '.', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' };
    static const unsigned char dotdot[11] = { '.', '.', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' };
    unsigned long c, fsec, last_sec, per;
    unsigned k, n;
    int i, j, r, full;

    /* the folders' clusters, each after the files' */
    for (i = 0; i < nents; i++)
        if (ents[i].attr & 0x10) {
            for (k = 2, j = 0; j < nents; j++)
                k += ents[j].parent == i;
            if (k * 32UL > BUFSIZE) {
                snprintf(fn_why, sizeof fn_why, "a folder of more than %u files", (unsigned)(BUFSIZE / 32 - 2));
                return -1;
            }
            ents[i].start = take(k * 32UL, &full);
            if (full)
                return -1;
        }
    for (i = 0; i < nents; i++)
        if (ents[i].attr & 0x10) {
            unsigned long lba = cluster_lba(ents[i].start), left;

            for (k = 2, j = 0; j < nents; j++)
                k += ents[j].parent == i;
            /* every sector of its clusters: what the partition held before is still in those not written */
            left = (k * 32UL + spc * 512UL - 1) / (spc * 512UL) * spc;
            _fmemset(buf, 0, BUFSIZE);
            dirent(buf, dot, 0x10, ents[i].date, ents[i].time, ents[i].start, 0);
            dirent(buf + 32, dotdot, 0x10, ents[i].date, ents[i].time,
                   ents[i].parent < 0 ? 0 : ents[ents[i].parent].start, 0);
            children(i, buf + 64);
            while (left) {
                n = left > 32 ? 32 : (unsigned)left;
                if (put(lba, n, buf) != 0)
                    return -1;
                _fmemset(buf, 0, BUFSIZE);
                lba += n, left -= n;
            }
        }
    /* the root: the volume's name (fat_format's entry), then its files and folders */
    {
        unsigned long at = fat == 32 ? cluster_lba(root_cluster) : reserved + 2 * fat_sectors;
        unsigned room = fat == 32 ? spc * 16 : root_entries;

        if (bios_io(disk, base + at, 1, sec, 0) != 0) {
            snprintf(fn_why, sizeof fn_why, "the new volume's root folder can't be read");
            return -1;
        }
        _fmemset(buf, 0, 512 * 2);
        k = sec[11] == 0x08 ? 1 : 0;
        if (k)
            _fmemcpy(buf, sec, 32);
        for (j = 0; j < nents; j++)
            k += ents[j].parent < 0;
        if (k > room || k > 32) {
            snprintf(fn_why, sizeof fn_why, "too many files in the root");
            return -1;
        }
        children(-1, buf + (sec[11] == 0x08 ? 32 : 0));
        if (put(at, 2, buf) != 0)               /* (32 entries at most: two sectors, both in the root's room) */
            return -1;
    }
    /* the FATs: their sectors up to the last run's last entry, twice */
    per = fat == 32 ? 128 : 256;
    if (fat == 12) {
        unsigned long bytes = (next * 3 + 1) / 2;

        last_sec = (bytes + 511) / 512;
        if (last_sec * 512 > BUFSIZE) {
            snprintf(fn_why, sizeof fn_why, "a FAT12 too large");
            return -1;
        }
        _fmemset(buf, 0, (unsigned)(last_sec * 512));
        for (c = 0, r = 0; c < next; c++) {
            unsigned long v = fat_entry(c, &r);
            unsigned o = (unsigned)(c * 3 / 2);

            if (c & 1)
                buf[o] = (unsigned char)((buf[o] & 0x0F) | (v << 4 & 0xF0)), buf[o + 1] = (unsigned char)(v >> 4);
            else
                buf[o] = (unsigned char)v, buf[o + 1] = (unsigned char)((buf[o + 1] & 0xF0) | (v >> 8 & 0x0F));
        }
        for (k = 0; k < 2; k++)
            if (put(reserved + k * fat_sectors, (unsigned)last_sec, buf) != 0)
                return -1;
    } else {
        last_sec = (next + per - 1) / per;
        for (fsec = 0; fsec < last_sec; fsec++) {
            _fmemset(buf, 0, 512);
            for (r = 0, c = fsec * per; c < (fsec + 1) * per && c < next; c++) {
                unsigned long v = fat_entry(c, &r);

                if (fat == 32)
                    wr32(buf + (unsigned)(c - fsec * per) * 4, v);
                else
                    wr16(buf + (unsigned)(c - fsec * per) * 2, (unsigned)v);
            }
            for (k = 0; k < 2; k++)
                if (put(reserved + k * fat_sectors + fsec, 1, buf) != 0)
                    return -1;
        }
    }
    /* FAT32's FSInfo (and its copy): the free clusters, where the next one is */
    if (fat == 32) {
        if (bios_io(disk, base + 1, 1, sec, 0) != 0) {
            snprintf(fn_why, sizeof fn_why, "the new volume's FSInfo can't be read");
            return -1;
        }
        _fmemcpy(buf, sec, 512);
        wr32(buf + 488, clusters - (next - 2));
        wr32(buf + 492, next);
        if (put(1, 1, buf) != 0 || put(7, 1, buf) != 0)
            return -1;
    }
    return 0;
}
