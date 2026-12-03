/* SETUP.EXE's DOS work (setup/dosio.h). Open Watcom, real mode, large model. */
#include <conio.h>
#include <direct.h>
#include <dos.h>
#include <i86.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include "dosio.h"

static char __far *big;                         /* a copy's buffer, 16 KB (the far heap's: not in the EXE) */
static unsigned char __far *bounce2;            /* the BIOS's transfers' buffer, 32 KB (a 16 KB window of it crosses
                                                   no 64 KB line) */

int dos_buffers(void)
{
    if (!big)
        big = _fmalloc(16384);
    if (!bounce2)
        bounce2 = _fmalloc(32768);
    return big && bounce2 ? 0 : -1;
}

int dos_boot_drive(void)
{
    union REGS r;

    r.x.ax = 0x3305;
    intdos(&r, &r);
    return r.h.dl ? r.h.dl : 3;
}

/* FAT32's free space (7303h, DOS 7.1 and FreeDOS): 0, or -1 where DOS hasn't it */
static int free32(int n, unsigned long *free_kb, unsigned long *total_kb)
{
    static unsigned char ext[48];
    static char root[4] = "C:\\";
    union REGS r;
    struct SREGS s;
    unsigned long spc, bps, fr, tot;

    root[0] = (char)('A' + n - 1);
    memset(ext, 0, sizeof ext);
    segread(&s);
    r.x.ax = 0x7303, r.x.dx = FP_OFF(root), s.ds = FP_SEG(root), r.x.di = FP_OFF(ext), s.es = FP_SEG(ext);
    r.x.cx = sizeof ext;
    r.x.cflag = 1;
    intdosx(&r, &r, &s);
    if (r.x.cflag || r.x.ax == 0x7300)
        return -1;
    spc = *(unsigned long *)(ext + 4), bps = *(unsigned long *)(ext + 8);
    fr = *(unsigned long *)(ext + 12), tot = *(unsigned long *)(ext + 16);
    *free_kb = fr * (spc * bps / 512) / 2, *total_kb = tot * (spc * bps / 512) / 2;
    return 0;
}

/* The first disk's partition table (INT 13h 02h: every BIOS's): the primary entry starting at the volume's hidden
   sectors (a primary partition's BPB has its start there; a logical drive's counts from its own table). */
static void primary(unsigned long hidden, struct drive *d)
{
    static unsigned char mbr[512];
    union REGS r;
    struct SREGS s;
    unsigned i, tries;

    for (tries = 0; tries < 3; tries++) {
        segread(&s);
        r.x.ax = 0x0201, r.x.cx = 0x0001, r.x.dx = 0x0080, r.x.bx = FP_OFF(mbr), s.es = FP_SEG(mbr);
        int86x(0x13, &r, &r, &s);
        if (!r.x.cflag)
            break;
        r.h.ah = 0x00, r.h.dl = 0x80;
        int86(0x13, &r, &r);
    }
    if (tries == 3 || mbr[510] != 0x55 || mbr[511] != 0xAA)
        return;
    for (i = 0; i < 4; i++) {
        unsigned char *e = mbr + 446 + 16 * i;

        if (e[4] && *(unsigned long *)(e + 8) == hidden) {
            d->primary = (int)i + 1, d->active = e[0] == 0x80;
            return;
        }
    }
}

int dos_drive(int n, struct drive *d)
{
    union REGS r;
    static unsigned char s0[512];

    memset(d, 0, sizeof *d);
    d->n = n;
    r.x.ax = 0x4408, r.h.bl = (unsigned char)n;
    intdos(&r, &r);
    if (r.x.cflag)
        return -1;
    d->fixed = r.x.ax == 1;
    if (free32(n, &d->free_kb, &d->total_kb) != 0) {
        r.h.ah = 0x36, r.h.dl = (unsigned char)n;
        intdos(&r, &r);
        if (r.x.ax == 0xFFFF)
            return -1;
        d->free_kb = (unsigned long)r.x.ax * r.x.bx * r.x.cx / 1024;
        d->total_kb = (unsigned long)r.x.ax * r.x.dx * r.x.cx / 1024;
    }
    if (d->fixed && dos_sectors(n, 0, 1, s0, 0) == 0 && s0[510] == 0x55 && s0[511] == 0xAA) {
        if (s0[0x16] == 0 && s0[0x17] == 0 && !memcmp(s0 + 0x52, "FAT32", 5))
            d->fat = 32;
        else if (!memcmp(s0 + 0x36, "FAT16", 5))
            d->fat = 16;
        else if (!memcmp(s0 + 0x36, "FAT12", 5))
            d->fat = 12;
        else if (!memcmp(s0 + 0x36, "FAT", 3))
            d->fat = 16;
        if (d->fat)
            primary(*(unsigned long *)(s0 + 0x1C), d);
    }
    return 0;
}

int dos_exists(const char *path)
{
    unsigned attr;

    return _dos_getfileattr(path, &attr) == 0;
}

int dos_mkdirs(const char *path)
{
    char p[128];
    unsigned i, n = (unsigned)strlen(path);

    if (n >= sizeof p)
        return -1;
    strcpy(p, path);
    for (i = 3; i <= n; i++)
        if (p[i] == '\\' || p[i] == 0) {
            char c = p[i];

            p[i] = 0;
            if (!dos_exists(p) && mkdir(p) != 0)
                return -1;
            p[i] = c;
        }
    return 0;
}

int dos_copy(const char *from, const char *to)
{
    int in, out;
    unsigned got, put;
    unsigned date, time;
    int r = 0;

    if (_dos_open(from, 0, &in) != 0)
        return -1;
    if (_dos_creat(to, _A_NORMAL, &out) != 0) {
        _dos_close(in);
        return -1;
    }
    for (;;) {
        if (_dos_read(in, big, 16384, &got) != 0) {
            r = -1;
            break;
        }
        if (!got)
            break;
        if (_dos_write(out, big, got, &put) != 0 || put != got) {
            r = -1;
            break;
        }
    }
    if (_dos_getftime(in, &date, &time) == 0)
        _dos_setftime(out, date, time);
    _dos_close(in);
    if (_dos_close(out) != 0)
        r = -1;
    return r;
}

long dos_read_file(const char *path, char *buf, unsigned room)
{
    int h;
    unsigned got;

    if (_dos_open(path, 0, &h) != 0)
        return -1;
    if (_dos_read(h, buf, room, &got) != 0)
        got = 0;
    _dos_close(h);
    return (long)got;
}

int dos_write_file(const char *path, const void *buf, unsigned n)
{
    int h;
    unsigned put;
    int r;

    if (_dos_creat(path, _A_NORMAL, &h) != 0)
        return -1;
    r = _dos_write(h, buf, n, &put) == 0 && put == n ? 0 : -1;
    if (_dos_close(h) != 0)
        r = -1;
    return r;
}

static void upper(char *s)
{
    for (; *s; s++)
        if (*s >= 'a' && *s <= 'z')
            *s = (char)(*s - 32);
}

/* (the tree walk: for each file under dir, fn(path, rel, size); rel the path below the top, upper case) */
static int walk(const char *top, const char *rel, int (*skip)(const char *rel),
                int (*fn)(const char *path, const char *rel, unsigned long size, void *ctx), void *ctx)
{
    struct find_t f;
    char pat[160], path[160], sub[128];
    unsigned rc;

    snprintf(pat, sizeof pat, "%s%s%s\\*.*", top, *rel ? "\\" : "", rel);
    for (rc = _dos_findfirst(pat, _A_NORMAL | _A_RDONLY | _A_HIDDEN | _A_SYSTEM | _A_ARCH | _A_SUBDIR, &f); rc == 0;
         rc = _dos_findnext(&f)) {
        if (f.name[0] == '.')
            continue;
        snprintf(sub, sizeof sub, "%s%s%s", rel, *rel ? "\\" : "", f.name);
        upper(sub);
        if (skip && skip(sub))
            continue;
        snprintf(path, sizeof path, "%s\\%s", top, sub);
        if (f.attrib & _A_SUBDIR) {
            if (fn(path, sub, 0xFFFFFFFFUL, ctx) != 0 || walk(top, sub, skip, fn, ctx) != 0)
                return -1;
        } else if (fn(path, sub, f.size, ctx) != 0) {
            return -1;
        }
    }
    return 0;
}

struct sizes {
    unsigned long bytes;
    unsigned files;
};

static int add(const char *path, const char *rel, unsigned long size, void *ctx)
{
    struct sizes *z = ctx;

    (void)path, (void)rel;
    if (size != 0xFFFFFFFFUL)
        z->bytes += size, z->files++;
    return 0;
}

int dos_walk(const char *top, int (*skip)(const char *rel),
             int (*fn)(const char *path, const char *rel, unsigned long size, void *ctx), void *ctx)
{
    return walk(top, "", skip, fn, ctx);
}

int dos_tree_size(const char *src, unsigned long *bytes, unsigned *files, int (*skip)(const char *rel))
{
    struct sizes z;
    int r;

    z.bytes = 0, z.files = 0;
    r = walk(src, "", skip, add, &z);
    *bytes = z.bytes, *files = z.files;
    return r;
}

struct copying {
    const char *dst;
    unsigned long done;
    void (*tick)(unsigned long done, const char *rel);
    char *msg;
    unsigned room;
};

static int one(const char *path, const char *rel, unsigned long size, void *ctx)
{
    struct copying *c = ctx;
    char to[160];

    snprintf(to, sizeof to, "%s\\%s", c->dst, rel);
    if (size == 0xFFFFFFFFUL) {
        if (!dos_exists(to) && mkdir(to) != 0) {
            snprintf(c->msg, c->room, "The folder %s could not be made.", to);
            return -1;
        }
        return 0;
    }
    if (c->tick)
        c->tick(c->done, rel);
    if (dos_copy(path, to) != 0) {
        snprintf(c->msg, c->room, "%s could not be copied to %s (the disk full, or the file read-only?).", path, to);
        return -1;
    }
    c->done += size;
    return 0;
}

int dos_tree_copy(const char *src, const char *dst, int (*skip)(const char *rel),
                  void (*tick)(unsigned long done, const char *rel), char *msg, unsigned room)
{
    struct copying c;

    c.dst = dst, c.done = 0, c.tick = tick, c.msg = msg, c.room = room;
    msg[0] = 0;
    if (dos_mkdirs(dst) != 0) {
        snprintf(msg, room, "The folder %s could not be made.", dst);
        return -1;
    }
    if (walk(src, "", skip, one, &c) != 0)
        return -1;
    if (tick)
        tick(c.done, "");
    return 0;
}

/* ---- a volume's sectors */

static struct {
    unsigned long start;
    unsigned short count;
    void __far *buf;
} pkt;

/* INT 25h/26h with the packet form (CX FFFFh): they leave the flags on the stack */
extern unsigned abs25(unsigned drive0, void __far *p);
#pragma aux abs25 = \
    "push ds" \
    "push bp" \
    "mov ds, dx" \
    "mov cx, 0FFFFh" \
    "int 25h" \
    "pop cx" \
    "pop bp" \
    "pop ds" \
    "sbb cx, cx" \
    "and ax, cx" \
    parm [ax] [dx bx] value [ax] modify [bx cx dx si di es];
extern unsigned abs26(unsigned drive0, void __far *p);
#pragma aux abs26 = \
    "push ds" \
    "push bp" \
    "mov ds, dx" \
    "mov cx, 0FFFFh" \
    "int 26h" \
    "pop cx" \
    "pop bp" \
    "pop ds" \
    "sbb cx, cx" \
    "and ax, cx" \
    parm [ax] [dx bx] value [ax] modify [bx cx dx si di es];

static void lock(int n, int on)
{
    union REGS r;

    r.x.ax = 0x440D, r.h.bl = (unsigned char)n, r.h.bh = 0, r.x.cx = on ? 0x084A : 0x086A, r.x.dx = 0x0001;
    intdos(&r, &r);                             /* (no locks in real-mode DOS: refused, and nothing needed) */
}

int dos_sectors(int n, unsigned long lba, unsigned count, void __far *buf, int write)
{
    union REGS r;
    struct SREGS s;
    unsigned e;

    pkt.start = lba, pkt.count = (unsigned short)count, pkt.buf = buf;
    if (write)
        lock(n, 1);
    segread(&s);
    r.x.ax = 0x7305, r.x.cx = 0xFFFF, r.h.dl = (unsigned char)n, r.x.si = write ? 0x0001 : 0x0000;
    r.x.bx = FP_OFF(&pkt), s.ds = FP_SEG(&pkt);
    r.x.cflag = 1;
    intdosx(&r, &r, &s);
    if (!r.x.cflag) {
        e = 0;
    } else if (r.x.ax == 0x7300 || r.x.ax == 0x0001) {     /* (no 7305h: DOS before 7.1) */
        e = write ? abs26((unsigned)(n - 1), &pkt) : abs25((unsigned)(n - 1), &pkt);
    } else {
        e = r.x.ax ? r.x.ax : 0xFF;
    }
    if (write)
        lock(n, 0);
    return (int)e;
}

void dos_reboot(void)
{
    unsigned n;

    *(unsigned short __far *)MK_FP(0x40, 0x72) = 0x1234;      /* (a warm start: no memory test) */
    for (n = 0; n < 65535u && (inp(0x64) & 2); n++)
        ;
    outp(0x64, 0xFE);
    for (;;)
        ;
}

int dos_in_windows(void)
{
    union REGS r;

    r.x.ax = 0x1600;
    int86(0x2F, &r, &r);
    return r.h.al != 0 && r.h.al != 0x80 && r.h.al != 0x01 && r.h.al != 0xFF ? 1 : 0;
}

void dos_now(unsigned *date, unsigned *time)
{
    struct dosdate_t d;
    struct dostime_t t;

    _dos_getdate(&d);
    _dos_gettime(&t);
    *date = (unsigned)((d.year - 1980) << 9 | d.month << 5 | d.day);
    *time = (unsigned)(t.hour << 11 | t.minute << 5 | t.second / 2);
}

/* ---- the BIOS's hard disks */

static unsigned char __far *bounce(void)
{
    unsigned long p = ((unsigned long)FP_SEG(bounce2) << 4) + FP_OFF(bounce2);

    if ((p & 0xFFFF0000UL) != ((p + 16383) & 0xFFFF0000UL))
        return bounce2 + 16384;
    return bounce2;
}

int bios_disks(void)
{
    union REGS r;
    struct SREGS s;

    segread(&s);
    r.h.ah = 0x08, r.h.dl = 0x80, r.x.di = 0, s.es = 0;
    int86x(0x13, &r, &r, &s);
    return r.x.cflag ? 0 : r.h.dl;
}

int bios_disk(int drive, struct bdisk *b)
{
    static unsigned char ep[30];
    union REGS r;
    struct SREGS s;

    memset(b, 0, sizeof *b);
    b->drive = drive;
    segread(&s);
    r.h.ah = 0x08, r.h.dl = (unsigned char)drive, r.x.di = 0, s.es = 0;
    int86x(0x13, &r, &r, &s);
    if (r.x.cflag || !(r.h.cl & 0x3F))
        return -1;
    b->spt = r.h.cl & 0x3F, b->heads = r.h.dh + 1u;
    b->sectors = ((unsigned long)(r.h.ch | (r.h.cl & 0xC0) << 2) + 1) * b->heads * b->spt;
    r.h.ah = 0x41, r.x.bx = 0x55AA, r.h.dl = (unsigned char)drive;
    int86(0x13, &r, &r);
    if (!r.x.cflag && r.x.bx == 0xAA55 && (r.x.cx & 1)) {
        b->ext = 1;
        memset(ep, 0, sizeof ep);
        *(unsigned short *)ep = sizeof ep;
        segread(&s);
        r.h.ah = 0x48, r.h.dl = (unsigned char)drive, r.x.si = FP_OFF(ep), s.ds = FP_SEG(ep);
        int86x(0x13, &r, &r, &s);
        if (!r.x.cflag && *(unsigned long *)(ep + 20) == 0 && *(unsigned long *)(ep + 16) > b->sectors)
            b->sectors = *(unsigned long *)(ep + 16);          /* (a disk past 2 TB: its first 2 TB) */
    }
    return 0;
}

static struct {
    unsigned char size, zero;
    unsigned short count;
    void __far *buf;
    unsigned long lba_lo, lba_hi;
} dap;

static int io_once(const struct bdisk *b, unsigned long lba, unsigned count, unsigned char __far *at, int write)
{
    union REGS r;
    struct SREGS s;
    int tries, err = 0xFF;

    for (tries = 0; tries < 3; tries++) {
        segread(&s);
        if (b->ext) {
            dap.size = 16, dap.zero = 0, dap.count = (unsigned short)count, dap.buf = at;
            dap.lba_lo = lba, dap.lba_hi = 0;
            r.h.ah = write ? 0x43 : 0x42, r.h.al = 0, r.h.dl = (unsigned char)b->drive;
            r.x.si = FP_OFF(&dap), s.ds = FP_SEG(&dap);
        } else {
            unsigned long c = lba / ((unsigned long)b->heads * b->spt);
            unsigned h = (unsigned)(lba / b->spt % b->heads), sec = (unsigned)(lba % b->spt) + 1;

            if (c > 1023)
                return 0x04;                    /* (past the CHS calls' reach, and no LBA calls) */
            if (count > b->spt - (sec - 1))
                count = b->spt - (sec - 1);     /* (some BIOSes stop at a track's end) */
            r.h.ah = write ? 0x03 : 0x02, r.h.al = (unsigned char)count;
            r.h.ch = (unsigned char)c, r.h.cl = (unsigned char)(sec | (c >> 2 & 0xC0));
            r.h.dh = (unsigned char)h, r.h.dl = (unsigned char)b->drive;
            r.x.bx = FP_OFF(at), s.es = FP_SEG(at);
        }
        int86x(0x13, &r, &r, &s);
        if (!r.x.cflag)
            return -(int)count;                 /* (done: the sectors moved, as a negative) */
        err = r.h.ah ? r.h.ah : 0xFF;
        r.h.ah = 0x00, r.h.dl = (unsigned char)b->drive;  /* (the disk reset, and again) */
        int86(0x13, &r, &r);
    }
    return err;
}

int bios_io(const struct bdisk *b, unsigned long lba, unsigned count, void __far *buf, int write)
{
    unsigned char __far *p = buf, __far *w = bounce();

    while (count) {
        unsigned n = count > 32 ? 32 : count;
        int e;

        if (write)
            _fmemcpy(w, p, n * 512);
        e = io_once(b, lba, n, w, write);
        if (e > 0)
            return e;
        n = (unsigned)-e;
        if (!write)
            _fmemcpy(p, w, n * 512);
        p += n * 512, lba += n, count -= n;
    }
    return 0;
}
