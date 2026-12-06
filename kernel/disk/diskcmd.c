/* The shell's DISK command (docs/v1/shell.md, step S3): the hard disks as the BIOS has them, their
 * partitions; a disk laid out anew, a partition formatted, boot records written. What FreeDOS's FDISK,
 * FORMAT and SYS did for the setup floppy (docs/floppy.md), with kernel/disk's code (disk.h) over the BIOS's
 * sectors (bdisk.c).
 *
 *   DISK                             the hard disks and their partitions
 *   DISK n                           disk n's alone (1: the BIOS's first, 80h)
 *   DISK n NEW /Y                    a new table: one partition over the whole disk, the one the PC starts
 *                                    from, of the FAT kind its size asks for; GLOS's boot record
 *   DISK n FORMAT [p] [/V:label] /Y  partition p (1 unless said; one of the table's four) made an empty FAT
 *                                    volume
 *   DISK n BOOT [p] [/GLOS] /Y       the disk's boot record and partition p's written: the PC starts FreeDOS's
 *                                    KERNEL.SYS from p (the files themselves are COPY's to put there); /GLOS: it
 *                                    starts GLOS itself, GLOSLDR.SYS, with no DOS (docs/v1/native-dos.md)
 *   DISK n INSTALL [/ERASE] /Y       GLOS put on disk n to start from it with no DOS: NEW, FORMAT and BOOT /GLOS,
 *                                    then GLOSLDR.SYS and GLOS's folder copied there from the disk GLOS runs
 *                                    from (a USB stick's start, for one). A disk with partitions: only with /ERASE
 *   DISK n INSTALL /FREE /Y          ... beside what is on the disk: a new partition in its largest free stretch
 *                                    (the other entries and their volumes untouched), formatted, GLOS's boot
 *                                    records (the first sector's code starts GLOS's partition whichever is
 *                                    active; GLOS's loader offers the others), the files
 *   DISK n INSTALL p [/ERASE] /Y     ... into partition p (one that holds a volume: only with /ERASE)
 *   ... INSTALL ... /SET:section.key=value   (up to eight) GLOS.CFG's copy on the new volume with that setting,
 *                                    checked against the schema first (the setup floppy's installer: the PC's
 *                                    name, its keyboard; the floppy's own GLOS.CFG as it was)
 *   ... INSTALL ... /FROM:X:\FOLDER  GLOS's files (and GLOSLDR.SYS) from that folder, not from the one GLOS runs
 *                                    from: a boot CD's \GLOS, the whole system, while GLOS runs from the small
 *                                    setup floppy the CD emulates (its GLOS.CFG the copy's, /SET's put in it)
 *   DISK d: [FORMAT|BOOT] ...        the same for the partition DOS's drive d: is (by its serial number, a
 *                                    primary one of a disk the BIOS has): the shell's FORMAT d: and SYS d:
 *   DISK n INSTALL p /Y              p the volume GLOS's own folder is on (a GLOS that DOS starts): that GLOS
 *                                    made to start by itself, nothing erased: GLOSLDR.SYS into the volume's
 *                                    first folder, its boot sector kept as BOOTSECT.DOS beside GLOS's files (the
 *                                    start-up menu starts it again), GLOS's boot code in its place (phase G's
 *                                    upgrade, docs/v1/native-dos.md)
 *
 * The rules of whatever writes a disk (the owner, 2026-11-12):
 *   - It says what would be lost, and does nothing without /Y: the command as typed is the question, the same
 *     command with /Y the plain yes (over SSH as at a terminal).
 *   - Never the disk GLOS runs from, nor the one DOS started from: a volume is known by its serial number,
 *     which DOS is asked for (INT 21h 440Dh, 66h) for the drives of GLOS.CFG, COMSPEC and DOS's start, and which
 *     each FAT partition's first sector says. Where DOS can't say (and the drive is no floppy), no hard disk
 *     is written at all.
 *   - DOS read the disk's table and the volume's shape when it started: after a write the PC is to be
 *     restarted before DOS uses that disk, and the command says so.
 *
 * The work is a thread's (the BIOS's calls wait for the stub's idle turn); what it says is read by the ssh
 * thread, a stream of the command's channel (sshd.c). */
#include <string.h>

#include "kmutex.h"
#include "glos/bootinfo.h"
#include "glos/config.h"
#include "bdisk.h"
#include "clock.h"
#include "diskcmd.h"
#include "dos.h"
#include "io.h"
#include "kprintf.h"
#include "randombytes.h"
#include "mm.h"
#include "sched.h"
#include "timer.h"
#include "vm.h"
#include "disk.h"
#include "../fs/fsv.h"
#include "kfile.h"
#include "../ndos/dtime.h"

#define OUT_MAX 6144
#define VOLS    20                              /* a disk's partitions shown: the table's four, and logical drives */

struct diskcmd {
    char args[200];
    char out[OUT_MAX];
    volatile u32 head;                          /* (the worker's) */
    u32 tail;                                   /* (the reader's) */
    volatile u8 done, gone;
    int code;
    void (*kick)(void);
    u32 own[6];                                 /* the serial numbers of the volumes GLOS and DOS run from */
    u32 nown;
    u8 own_unknown;                             /* ... and one of them on a hard disk has none DOS could say */
    u8 own_floppy;                              /* bit 0: GLOS or DOS runs from A:; bit 1: from B: */
    u8 dd;                                      /* the command is DD */
    u8 mute;                                    /* INSTALL's steps: only their errors are said ("DISK: ...") */
    u8 to_conn;                                 /* DD's output is the connection: what is said goes apart (errors) */
    u8 *data;                                   /* ... its bytes, a ring the reader empties */
    volatile u32 dh;                            /* (the worker's) */
    volatile u32 dt;                            /* (the reader's) */
    struct waitq roomq;                         /* the worker waits here for room in it */
};
#define DATA 32768u

/* (S5) Who asked for the command under way (one at a time): its DOS calls are that COMMAND.COM's to make while it
   runs a program's /C (SETUP.EXE's, under GLOS), in that COMMAND.COM's own buffer; else the resident stub's, in the
   server's 32 KB. A /C COMMAND.COM waits in V86 asking for its session's next request, inside the program that
   shelled out, so the system VM's DOS makes them meanwhile (dos_vm_next_for); left the stub's, they would wait for
   that program to end, which waits for them (shsess.c refused DISK and DD there until 2026-12-04). */
static struct diskcmd_from asked;

static u32 dxfer(void);

static int dcall(struct dos_req *q)
{
    if ((q->in && q->in_at + q->in_len > dxfer()) || (q->out && q->out_at + q->out_len > dxfer())) {
        kprintf("GLOS-WARN disk request larger than its buffer in=%u out=%u buffer=%u: refused\n", q->in_len,
                q->out_len, dxfer());           /* (it would write past it, or its bytes never come back) */
        return -1;
    }
    q->via = asked.via;
    if (asked.via)
        q->gone = asked.gone;
    return dos_call(q);
}

static u32 dxfer(void) { return asked.via && asked.xfer ? asked.xfer : dos_xfer_size(); }

struct vol {
    u8 n;                                       /* 1-4 the table's; 5 on: logical drives, in their order */
    u8 type, active;
    u8 fat;                                     /* 12, 16, 32 by its first sector; 0: not a FAT volume (yet) */
    u8 has_serial;
    u32 start, sectors, serial;
    char label[12];
};

struct layout {
    struct bdisk_geo g;
    int table;                                  /* mbr_parse's count; -1: no table; < -1: the sector wasn't read */
    int bios;                                   /* ... the BIOS's error then */
    u8 first[512];                              /* the disk's first sector */
    struct vol v[VOLS];
    u32 nv;
};

static void say(struct diskcmd *c, const char *fmt, ...)
{
    __builtin_va_list ap;
    u32 room = OUT_MAX - c->head;
    int n;
    if (room < 2 || (c->mute && strncmp(fmt, "DISK:", 5)))
        return;
    __builtin_va_start(ap, fmt);
    n = kvsnprintf(c->out + c->head, room, fmt, ap);
    __builtin_va_end(ap);
    if (n > 0)
        c->head += (u32)n < room ? (u32)n : room - 1;
    {
        void (*kick)(void) = c->kick;           /* (diskcmd_free() may take it away meanwhile) */
        if (kick)
            kick();
    }
}

/* (kprintf's formats have no capitals for hexadecimal and nothing set to the left) */
static const char *hex2(u32 v, char *b)
{
    b[0] = "0123456789ABCDEF"[v >> 4 & 15], b[1] = "0123456789ABCDEF"[v & 15], b[2] = 0;
    return b;
}

static void pad(char *s, u32 width)
{
    u32 n = (u32)strlen(s);
    while (n < width)
        s[n++] = ' ';
    s[n] = 0;
}

static u32 rd16(const u8 *p) { return p[0] | (u32)p[1] << 8; }
static u32 rd32(const u8 *p) { return rd16(p) | rd16(p + 2) << 16; }

static const char *type_name(u8 t)
{
    switch (t) {
    case 0x01: return "FAT12";
    case 0x04: case 0x06: case 0x0E: return "FAT16";
    case 0x0B: case 0x0C: return "FAT32";
    case 0x05: case 0x0F: case 0x85: return "extended";
    case 0x07: return "NTFS or HPFS";
    case 0x82: return "Linux swap";
    case 0x83: return "Linux";
    case 0x8E: return "Linux LVM";
    case 0xA5: case 0xA6: case 0xA9: return "BSD";
    case 0xEE: return "GPT";
    case 0xEF: return "EFI system";
    }
    return "another system's";
}

static int is_extended(u8 t) { return t == 0x05 || t == 0x0F || t == 0x85; }

static int type_fat(u8 t) { return t == 0x01 ? 12 : t == 0x0B || t == 0x0C ? 32 : mbr_is_fat(t) ? 16 : 0; }

/* A volume's first sector: the FAT kind its figures give, as Microsoft's specification counts it (by the
   number of clusters); 0 if it is no FAT volume's. */
static int fat_kind(const u8 *s)
{
    u32 spc = s[13], reserved = rd16(s + 14), fats = s[16], root = (rd16(s + 17) * 32 + 511) / 512;
    u32 fatsz = rd16(s + 22) ? rd16(s + 22) : rd32(s + 36), total = rd16(s + 19) ? rd16(s + 19) : rd32(s + 32);
    u32 meta, clusters;
    if (s[510] != 0x55 || s[511] != 0xAA || rd16(s + 11) != 512 || !spc || (spc & (spc - 1)) || !reserved || !fats
        || fats > 2 || !fatsz || !total)
        return 0;
    meta = reserved + fats * fatsz + root;
    if (fatsz > total || meta >= total)
        return 0;
    clusters = (total - meta) / spc;
    return clusters < 4085 ? 12 : clusters < 65525 ? 16 : 32;
}

static void look(struct vol *v, const u8 *s)
{
    u32 at, i;
    v->fat = (u8)fat_kind(s);
    v->has_serial = 0;
    v->label[0] = 0;
    if (!v->fat)
        return;
    at = rd16(s + 22) ? 38 : 66;                /* (the extended boot record: FAT12/16's, or FAT32's) */
    if (s[at] != 0x29)
        return;
    v->serial = rd32(s + at + 1);
    v->has_serial = 1;
    for (i = 0; i < 11; i++)
        v->label[i] = (char)(s[at + 5 + i] >= 32 && s[at + 5 + i] < 127 ? s[at + 5 + i] : ' ');
    for (i = 11; i && v->label[i - 1] == ' '; i--)
        ;
    v->label[i] = 0;
    if (!strcmp(v->label, "NO NAME"))
        v->label[0] = 0;
}

/* The disk's layout read. 0; BDISK_NONE: no such disk; other errors of the BIOS's are in the layout (the disk is
   there, its first sector isn't read). */
static int scan(u8 d, struct layout *L)
{
    struct mbr_part part[4];
    u8 s[512];
    u32 i, ext = 0, ext_n = 0, at, turns;
    int e;
    memset(L, 0, sizeof *L);
    if ((e = bdisk_geo(d, &L->g)) != 0)
        return e;
    if ((e = bdisk_read(d, 0, 1, L->first)) != 0) {
        L->table = -2, L->bios = e;
        return 0;
    }
    L->table = mbr_parse(L->first, part);
    if (L->table <= 0)
        return 0;
    for (i = 0; i < 4; i++) {
        struct vol *v;
        if (!part[i].type)
            continue;
        v = &L->v[L->nv++];
        v->n = (u8)(i + 1), v->type = part[i].type, v->active = part[i].active;
        v->start = (u32)part[i].start, v->sectors = (u32)part[i].sectors;
        if (is_extended(v->type) && !ext)
            ext = v->start, ext_n = v->sectors;
        else if (mbr_is_fat(v->type) && v->start && v->start < L->g.sectors && bdisk_read(d, v->start, 1, s) == 0)
            look(v, s);
    }
    for (at = ext, turns = 0; ext && turns < VOLS - 4 && L->nv < VOLS; turns++) {      /* the logical drives' chain */
        struct mbr_part lp[4];
        struct vol *v;
        if (at >= L->g.sectors || bdisk_read(d, at, 1, s) != 0 || mbr_parse(s, lp) < 0)
            break;
        if (lp[0].type && !is_extended(lp[0].type)) {
            v = &L->v[L->nv++];
            v->n = (u8)(5 + turns), v->type = lp[0].type, v->active = 0;
            v->start = at + (u32)lp[0].start, v->sectors = (u32)lp[0].sectors;
            if (mbr_is_fat(v->type) && v->start < L->g.sectors && bdisk_read(d, v->start, 1, s) == 0)
                look(v, s);                     /* (lp has the chain's sector already) */
        }
        if (!is_extended(lp[1].type) || !lp[1].start || (u32)lp[1].start >= ext_n)
            break;
        at = ext + (u32)lp[1].start;
    }
    return 0;
}

/* ---- the volumes GLOS and DOS run from */

static int dos_serial(u8 letter, u32 *serial)
{
    static const u16 kinds[] = { 0x0866, 0x4866 };      /* (a FAT32 volume's is asked for by its own category) */
    struct dos_req q;
    u8 id[32];
    u32 k;
    for (k = 0; k < 2; k++) {
        memset(&q, 0, sizeof q);
        memset(id, 0, sizeof id);
        q.n = 1;
        q.r[0].ax = 0x440D, q.r[0].bx = (u16)(letter - 'A' + 1), q.r[0].cx = kinds[k], q.r[0].dx = 0;
        q.r[0].ds = q.r[0].es = DOS_XFER;
        q.out = id, q.out_len = sizeof id, q.out_at = 0;
        if (dcall(&q) != 0)
            return -1;
        if (!q.error && !(q.r[0].flags & 1)) {
            *serial = rd32(id + 2);
            return 0;
        }
    }
    return -1;
}

static void own_volumes(struct diskcmd *c)
{
    char letters[3];
    struct dos_req q;
    u32 i, k, serial;
    /* GLOS started with no DOS from a drive of the floppies' numbers (a floppy; a USB stick a BIOS starts as one):
       its volume is on no hard disk, and no DOS runs from one. */
    if ((vm.bi->flags & BI_F_NATIVE) && vm.bi->boot_disk.spt && vm.bi->boot_disk.dl < 0x80) {
        c->own_floppy |= (u8)(1u << (vm.bi->boot_disk.dl & 1));
        return;
    }
    letters[0] = vm.bi->cfg_path[0], letters[2] = 0;
    letters[1] = vm.bi->comspec[0] && vm.bi->comspec[1] == ':' ? vm.bi->comspec[0] : 0;  /* (the DOS's COMMAND.COM,
                                                   where there is one: a bare name is none found, as on a disk
                                                   with FreeDOS's kernel and GLOS as its shell) */
    dos_hold();
    memset(&q, 0, sizeof q);
    q.n = 1, q.r[0].ax = 0x3305;                /* the drive DOS started from, in DL */
    if (dcall(&q) == 0 && !q.error && (q.r[0].dx & 0xFF) >= 1 && (q.r[0].dx & 0xFF) <= 26)
        letters[2] = (char)('A' + (q.r[0].dx & 0xFF) - 1);
    for (i = 0; i < 3; i++) {
        char l = letters[i];
        if (l >= 'a' && l <= 'z')
            l = (char)(l - 32);
        if (l == 'A' || l == 'B')
            c->own_floppy |= (u8)(1u << (l - 'A'));
        if (!l || l == 'A' || l == 'B')
            continue;                           /* (not said; or a floppy: no hard disk's) */
        for (k = 0; k < i && letters[k] != letters[i]; k++)
            ;
        if (k < i)
            continue;
        if (l < 'C' || l > 'Z' || dos_serial((u8)l, &serial) != 0)
            c->own_unknown = 1;                 /* (unknown where from, or DOS doesn't say which volume) */
        else if (c->nown < ARRAY_SIZE(c->own))
            c->own[c->nown++] = serial;
    }
    dos_release();
    for (i = 0; i < c->nown && !c->own_unknown; i++) {  /* each is to be found on a disk the BIOS has: one that
                                                   isn't (a volume read otherwise than here, a disk of a driver's)
                                                   could be written over unknown */
        static struct layout L;
        u32 n, k2, found = 0;
        for (n = 1; n <= 4 && !found && scan((u8)(0x7F + n), &L) == 0; n++)
            for (k2 = 0; k2 < L.nv; k2++)
                if (L.v[k2].has_serial && L.v[k2].serial == c->own[i])
                    found = 1;
        if (!found)
            c->own_unknown = 1;
    }
}

static int own_vol(const struct diskcmd *c, const struct vol *v)
{
    u32 i;
    for (i = 0; v->has_serial && i < c->nown; i++)
        if (c->own[i] == v->serial)
            return 1;
    return 0;
}

static int own_disk(const struct diskcmd *c, const struct layout *L)
{
    u32 i;
    for (i = 0; i < L->nv; i++)
        if (own_vol(c, &L->v[i]))
            return 1;
    return 0;
}

/* ---- DISK, DISK n */

static u32 mb(u32 sectors) { return sectors / 2048; }

static void show(struct diskcmd *c, u32 n, const struct layout *L)
{
    char type[40], what[80], kind[12], h[3];
    u32 i;
    say(c, "Disk %u: %u MB, %u cylinders, %u heads, %u sectors%s\n", n, mb(L->g.sectors), L->g.cyls, L->g.heads, L->g.spt,
        L->g.edd ? " (LBA)" : "");
    if (L->table < -1)
        say(c, "  its first sector can't be read (the BIOS's error %sh)\n", hex2(L->bios < 0 ? 0xFF : (u32)L->bios, h));
    else if (L->table < 0)
        say(c, "  no partition table\n");
    else if (!L->nv)
        say(c, "  no partitions\n");
    for (i = 0; i < L->nv; i++) {
        const struct vol *v = &L->v[i];
        ksnprintf(type, 24, "%s [%s]", type_name(v->type), hex2(v->type, h));
        pad(type, 18);
        strcpy(kind, v->active ? "active" : v->n > 4 ? "logical" : "");
        pad(kind, 7);
        what[0] = 0;
        if (mbr_is_fat(v->type))
            ksnprintf(what, sizeof what, "%s%s%s", !v->fat ? "not formatted" : v->label[0] ? "volume " : "no label",
                      v->fat ? v->label : "", own_vol(c, v) ? ", GLOS or DOS runs from it" : "");
        say(c, "  %u  %s %6u MB  %s %s\n", v->n, type, mb(v->sectors), kind, what);
    }
}

static int list(struct diskcmd *c, u32 only)
{
    static struct layout L;                     /* (one DISK at a time: start()) */
    u32 n, found = 0;
    int e;
    for (n = only ? only : 1; n <= (only ? only : 4); n++) {
        if ((e = scan((u8)(0x7F + n), &L)) != 0) {
            if (e == BDISK_BUSY || e == BDISK_MEMORY) {
                say(c, e == BDISK_BUSY ? "DISK: a program has the PC: the disks are read when it has ended\n"
                    : "DISK: DOS has no memory for the sectors' buffer\n");
                return 1;
            }
            break;
        }
        show(c, n, &L);
        found++;
    }
    if (!found)
        say(c, only ? "DISK: the BIOS has no hard disk %u\n" : "The BIOS has no hard disk.\n", only);
    return found ? 0 : 1;
}

/* ---- the writes */

static struct layout W;                         /* (one DISK at a time) */

/* The disk for a write: 0, or its exit code with the reason said. */
static int target(struct diskcmd *c, u32 n)
{
    int e = scan((u8)(0x7F + n), &W);
    if (e == BDISK_BUSY)
        say(c, "DISK: a program has the PC: try again when it has ended\n");
    else if (e == BDISK_MEMORY)
        say(c, "DISK: DOS has no memory for the sectors' buffer\n");
    else if (e)
        say(c, "DISK: the BIOS has no hard disk %u\n", n);
    else if (W.table < -1)
        say(c, "DISK: disk %u's first sector can't be read (the BIOS's error %02xh)\n", n, W.bios < 0 ? 0xFF : W.bios);
    else if (c->own_unknown)
        say(c, "DISK: DOS doesn't say which disk it and GLOS run from, so no hard disk is written from here.\n"
            "Started from GLOS's setup floppy, the hard disks are free to write.\n");
    else
        return 0;
    return 1;
}

static const char restart[] = "Restart the PC before DOS uses the disk (REBOOT): DOS knows it as it was.\n";

static int bios_failed(struct diskcmd *c, int e, const char *what)
{
    if (e == BDISK_BUSY)
        say(c, "DISK: %s stopped: a program has the PC\n", what);
    else
        say(c, "DISK: %s stopped: the BIOS's error %02xh\n", what, e < 0 ? 0xFF : e);
    return 1;
}

static int do_new(struct diskcmd *c, u32 n, int yes)
{
    struct mbr_part made;
    u8 s[512], zero[512], back[512];
    u8 d = (u8)(0x7F + n);
    u32 i, junk = 0;
    int e;
    if ((e = target(c, n)) != 0)
        return e;
    if (own_disk(c, &W)) {
        say(c, "DISK: disk %u is the one GLOS or DOS runs from: it is not written.\n", n);
        return 1;
    }
    memset(s, 0, sizeof s);
    if (W.table >= 0)
        memcpy(s, W.first, 512);
    for (i = 0; i < 512; i++)
        junk |= W.first[i];
    if (mbr_one(s, W.g.sectors, W.g.heads, W.g.spt, &made) != 0) {
        say(c, "DISK: disk %u is too small for a partition, or the BIOS's figures for it make no sense\n", n);
        return 1;
    }
    mbr_boot(s);
    say(c, "Disk %u (%u MB): one %s partition of %u MB over all of it, which the PC starts from.\n", n, mb(W.g.sectors),
        type_name(made.type), mb((u32)made.sectors));
    if (W.nv)
        say(c, "Its %u partition%s and EVERYTHING ON THE DISK %s LOST.\n", W.nv, W.nv == 1 ? "" : "s", yes ? "ARE" : "WOULD BE");
    else if (W.table < 0 && junk)
        say(c, "It has no partition table, but its first sector isn't empty: whatever is on the disk %s lost.\n",
            yes ? "is" : "would be");
    if (!yes) {
        say(c, "Nothing was done. To do it: DISK %u NEW /Y\n", n);
        return 2;
    }
    memset(zero, 0, sizeof zero);               /* (an old volume's first sector there would be taken for the new one's) */
    if ((e = bdisk_write(d, (u32)made.start, 1, zero)) != 0 || (e = bdisk_write(d, 0, 1, s)) != 0
        || (e = bdisk_read(d, 0, 1, back)) != 0)
        return bios_failed(c, e, "the write");
    if (memcmp(s, back, 512)) {
        say(c, "DISK: the disk's first sector reads back differently: the table was not written\n");
        return 1;
    }
    kprintf("GLOS-DISK new disk=%02x type=%02x start=%u sectors=%u\n", d, made.type, (u32)made.start, (u32)made.sectors);
    say(c, "Done. Next: DISK %u FORMAT /Y\n%s", n, restart);
    return 0;
}

static struct vol *part_of(struct diskcmd *c, u32 n, u32 p)
{
    u32 i;
    for (i = 0; i < W.nv; i++)
        if (W.v[i].n == p)
            break;
    if (p < 1 || p > 4)
        say(c, "DISK: partition %u: one of the table's four (1 to 4)\n", p);
    else if (i == W.nv)
        say(c, W.nv ? "DISK: disk %u has no partition %u\n" : "DISK: disk %u has no partitions (DISK %u NEW makes one)\n",
            n, W.nv ? p : n);
    else if (!mbr_is_fat(W.v[i].type))
        say(c, "DISK: partition %u of disk %u is %s [%02x], not one of DOS's\n", p, n, type_name(W.v[i].type), W.v[i].type);
    else if (!W.v[i].start || W.v[i].start >= W.g.sectors || W.v[i].sectors > W.g.sectors - W.v[i].start)
        say(c, "DISK: partition %u of disk %u doesn't lie within the disk\n", p, n);
    else if (own_vol(c, &W.v[i]))
        say(c, "DISK: partition %u of disk %u is the volume GLOS or DOS runs from: it is not written.\n", p, n);
    else
        return &W.v[i];
    return 0;
}

struct writer {
    u8 drive;
    u32 base;                                   /* the volume's start */
    u8 *buf;
    u32 at, n, run, sectors;
    int e;
};

static int flush(struct writer *w)
{
    if (w->n && !w->e) {
        w->e = bdisk_write(w->drive, w->base + w->at, w->n, w->buf);
        w->sectors += w->n;
    }
    w->n = 0;
    return w->e;
}

static int put(void *ctx, unsigned long lba, const unsigned char *data, unsigned count)
{
    struct writer *w = ctx;
    for (; count && !w->e; count--, lba++, data += 512) {
        if (w->n && (lba != w->at + w->n || w->n == w->run))
            flush(w);
        if (!w->n)
            w->at = (u32)lba;
        memcpy(w->buf + w->n * 512, data, 512);
        w->n++;
    }
    return w->e;
}

static int do_format(struct diskcmd *c, u32 n, u32 p, const char *label, int yes)
{
    struct fat_geo g;
    struct fat_made made;
    struct writer w;
    struct vol *v;
    char lab[12];
    u32 i;
    int e;
    if ((e = target(c, n)) != 0)
        return e;
    if (!(v = part_of(c, n, p)))
        return 1;
    for (i = 0; label && label[i] && i < 11; i++)
        lab[i] = label[i];
    lab[i] = 0;
    if (label && (label[i] || strpbrk(lab, "*?/\\|.,;:+=<>[]\""))) {
        say(c, "DISK: a label is 11 characters at most, with none of * ? / \\ | . , ; : + = < > [ ] \"\n");
        return 1;
    }
    say(c, "Partition %u of disk %u (%s, %u MB%s%s): made an empty volume%s%s.\n", p, n, type_name(v->type), mb(v->sectors),
        v->fat ? v->label[0] ? ", volume " : ", no label" : ", not formatted", v->fat ? v->label : "",
        lab[0] ? " named " : "", lab);
    if (v->fat)
        say(c, "EVERYTHING IN IT %s LOST.\n", yes ? "IS" : "WOULD BE");
    if (!yes) {
        say(c, "Nothing was done. To do it: the same command with /Y\n");
        return 2;
    }
    memset(&w, 0, sizeof w);
    w.drive = (u8)(0x7F + n), w.base = v->start, w.run = bdisk_run();
    if (w.run > 64)
        w.run = 64;
    if (!(w.buf = kmalloc(64 * 512))) {
        say(c, "DISK: no memory\n");
        return 1;
    }
    memset(&g, 0, sizeof g);
    g.sectors = v->sectors, g.hidden = v->start, g.heads = W.g.heads, g.spt = W.g.spt, g.drive = 0x80;
    g.serial = clock_utc() ^ timer_ticks() << 12 ^ v->start;
    g.label = lab[0] ? lab : 0;
    g.fat = type_fat(v->type);
    e = fat_format(&g, put, &w, &made);
    if (!e)
        flush(&w);
    kfree(w.buf);
    if (e == -1) {
        say(c, "DISK: a partition of this size and type [%02x] holds no %s volume (DISK %u NEW lays the disk out anew)\n",
            v->type, type_name(v->type), n);
        return 1;
    }
    if (w.e)
        return bios_failed(c, w.e, "the format");
    kprintf("GLOS-DISK format disk=%02x part=%u fat=%d clusters=%u cluster=%u wrote=%u\n", w.drive, p, made.fat,
            (u32)made.clusters, made.cluster_sectors * 512, w.sectors);
    say(c, "Done: FAT%d, %u clusters of %u bytes, %u MB for files.\n%s", made.fat, (u32)made.clusters,
        made.cluster_sectors * 512, (u32)(made.clusters / 2048 * made.cluster_sectors
                                          + made.clusters % 2048 * made.cluster_sectors / 2048), restart);
    return 0;
}

static int do_boot(struct diskcmd *c, u32 n, u32 p, int yes, int native)
{
    struct vol *v;
    u8 s[512], m[512];
    u8 d = (u8)(0x7F + n);
    u32 i, copy;
    int e;
    if ((e = target(c, n)) != 0)
        return e;
    if (own_disk(c, &W)) {
        say(c, "DISK: disk %u is the one GLOS or DOS runs from: its boot records are not written.\n", n);
        return 1;
    }
    if (!(v = part_of(c, n, p)))
        return 1;
    if (!v->fat) {
        say(c, "DISK: partition %u of disk %u isn't formatted (DISK %u FORMAT %u)\n", p, n, n, p);
        return 1;
    }
    say(c, "Disk %u: its boot record and partition %u's written anew. The PC then starts from partition %u, which\n"
        "starts %s in its first folder). No file is touched; another system's start-up code or a\n"
        "boot manager there %s lost.%s\n", n, p, p, native ? "GLOS with no DOS (GLOSLDR.SYS" : "FreeDOS (KERNEL.SYS",
        yes ? "is" : "would be", native ? " GLOS's start-up menu offers the disk's other partitions." : "");
    if (!yes) {
        say(c, "Nothing was done. To do it: the same command with /Y\n");
        return 2;
    }
    if ((e = bdisk_read(d, v->start, 1, s)) != 0)
        return bios_failed(c, e, "the read");
    copy = v->fat == 32 ? rd16(s + 50) : 0;     /* (FAT32's copy of its first sector: the sixth, as a rule) */
    if (fat_boot(s, v->fat) != 0) {
        say(c, "DISK: no boot code for this volume\n");
        return 1;
    }
    for (i = 0; native && i + 11 <= 510; i++)   /* (the file the boot code loads, by its name there) */
        if (!memcmp(s + i, "KERNEL  SYS", 11)) {
            memcpy(s + i, "GLOSLDR SYS", 11);
            break;
        }
    if (native && i + 11 > 510) {
        say(c, "DISK: no boot code for this volume\n");
        return 1;
    }
    memcpy(m, W.first, 512);
    if (native) {
        /* GLOS's partition by its number in the first sector's code, whichever is active: the active one stays the
           other system's (Windows gives its letters by it), GLOS's only if none is. */
        u32 any = 0;
        mbr_boot_part(m, p);
        for (i = 0; i < 4; i++)
            any |= m[446 + i * 16 + 4] && m[446 + i * 16] == 0x80;
        if (!any)
            m[446 + (p - 1) * 16] = 0x80;
    } else {
        mbr_boot(m);
        for (i = 0; i < 4; i++)                 /* the PC starts from p, and from no other */
            if (m[446 + i * 16 + 4])
                m[446 + i * 16] = i + 1 == p ? 0x80 : 0;
    }
    if ((e = bdisk_write(d, v->start, 1, s)) != 0
        || (copy && copy < rd16(s + 14) && (e = bdisk_write(d, v->start + copy, 1, s)) != 0)
        || (e = bdisk_write(d, 0, 1, m)) != 0)
        return bios_failed(c, e, "the write");
    kprintf("GLOS-DISK boot disk=%02x part=%u fat=%u%s\n", d, p, v->fat, native ? " native" : "");
    if (native)
        say(c, "Done. The volume needs GLOSLDR.SYS in its first folder and GLOS's folder (DISK %u INSTALL puts them there).\n", n);
    else
        say(c, "Done. The volume needs FreeDOS's KERNEL.SYS and COMMAND.COM in its first folder (COPY, once DOS sees it).\n");
    return 0;
}


/* ---- DD: a raw copy between disks, files and the connection
 *
 *   DD IF=source OF=destination [SKIP=n] [SEEK=n] [COUNT=n] [/Y]
 *
 * A source or destination is DISKn (hard disk n, all of it), DISKn:p (its partition p, one of the table's
 * four), A: or B: (a floppy, all of it), a file by its full path (C:\IMAGES\DISK.IMG), or - : the connection
 * the command was given over (as a destination: `ssh pc "glos dd if=disk1 of=-" > disk.img`). SKIP, SEEK and
 * COUNT are in sectors of 512 bytes: where the source is read from, where the destination is written from,
 * and how many (all of the source unless said). A disk is written only with /Y, after what it would
 * destroy is said, and never the disk, volume or floppy GLOS or DOS runs from. A file is written over, as COPY
 * does. From the connection to a disk is not here yet. */

struct dd_end {
    char kind;                                  /* 'd' a disk's sectors, 'f' a file, 'c' the connection */
    u8 drive;                                   /* the BIOS's number */
    u8 disk, part;                              /* DISKn, and :p (0: all of it); 0, 0: a floppy */
    u32 start, sectors;                         /* the range on the disk; a file's size, rounded up */
    u32 bytes;                                  /* a file's size */
    u16 handle;
    const char *name;
};

static void dq(struct dos_req *q, u16 ax, u16 bx, u16 cx, u16 dx)
{
    memset(q, 0, sizeof *q);
    q->n = 1;
    q->r[0].ax = ax, q->r[0].bx = bx, q->r[0].cx = cx, q->r[0].dx = dx;
    q->r[0].ds = q->r[0].es = DOS_XFER;
}

static int dq_made(struct dos_req *q) { return dcall(q) != 0 || q->error || (q->r[0].flags & 1) ? -1 : 0; }

/* Files natively (hosted mode's end, step 3, 2026-12-06): a path with its drive from the root on one of the system
   VM's fixed drives ("C:\GLOS\BOOTSECT.DOS") is read and written by its volume's file system (kfile_volume: the
   lock and cache the system VM's DOS uses), not by requests to the DOS server; any other path (relative: the
   shell's folder; a floppy's, a CD's) through the server as before. A native file's handle is NATIVE_H + its slot
   here, above any DOS handle, so the calls below take either. */
#define NATIVE_H 0x8000u
#define NATIVE_N 4
static struct fsv_file nf[NATIVE_N];
static u8 nf_used[NATIVE_N];
#define PATIENT(stmt) do { u8 was_ = current->patient_io; current->patient_io = 1; stmt; \
                           current->patient_io = was_; } while (0)

static int f_open(const char *path, int create, u16 *h)
{
    struct dos_req q;
    struct fsv_vol *v;
    const char *rest;
    char p[128];
    int k, e;
    if ((v = kfile_volume(path, &rest)) != 0) {
        for (k = 0; k < NATIVE_N && nf_used[k]; k++)
            ;
        if (k < NATIVE_N) {
            if (create)
                PATIENT(e = fsv_create(v, rest, 0, 1, FSV_RW, FSV_COMPAT, &nf[k]));
            else
                PATIENT(e = fsv_open(v, rest, FSV_READ, FSV_COMPAT, &nf[k]));
            if (e != 0)
                return -1;
            nf_used[k] = 1;
            *h = (u16)(NATIVE_H + k);
            return 0;
        }                                       /* (all four in use: the server's way) */
    }
    memset(p, 0, sizeof p);
    strcpy(p, path);
    dq(&q, create ? 0x3C00 : 0x3D00, 0, 0, 0);
    q.in = (const u8 *)p, q.in_len = sizeof p, q.in_at = 0;
    if (dq_made(&q) != 0)
        return -1;
    *h = q.r[0].ax;
    return 0;
}

static struct fsv_file *native(u16 h)
{
    return h >= NATIVE_H && h < NATIVE_H + NATIVE_N && nf_used[h - NATIVE_H] ? &nf[h - NATIVE_H] : 0;
}

static int f_seek(u16 h, u32 pos, int from_end, u32 *at)
{
    struct dos_req q;
    struct fsv_file *f = native(h);
    if (f) {
        u32 to = from_end ? (u32)fsv_size(f) + pos : pos;
        int e;
        PATIENT(e = fsv_seek(f, to));
        if (e != 0)
            return -1;
        if (at)
            *at = to;
        return 0;
    }
    dq(&q, from_end ? 0x4202 : 0x4200, h, (u16)(pos >> 16), (u16)pos);
    if (dq_made(&q) != 0)
        return -1;
    if (at)
        *at = (u32)q.r[0].dx << 16 | q.r[0].ax;
    return 0;
}

static int f_read(u16 h, u8 *buf, u32 n, u32 *got)
{
    struct dos_req q;
    struct fsv_file *f = native(h);
    if (f) {
        long r;
        PATIENT(r = fsv_read(f, buf, n));
        if (r < 0)
            return -1;
        *got = (u32)r;
        return 0;
    }
    dq(&q, 0x3F00, h, (u16)n, 0);
    q.out = buf, q.out_len = n, q.out_at = 0;
    if (dq_made(&q) != 0)
        return -1;
    *got = q.r[0].ax;
    return 0;
}

static int f_write(u16 h, const u8 *buf, u32 n)        /* 0; -1; -2: the disk is full */
{
    struct dos_req q;
    struct fsv_file *f = native(h);
    if (f) {
        long r;
        PATIENT(r = fsv_write(f, buf, n));
        return r == (long)n ? 0 : r >= 0 || r == FAT_ENOSPC ? -2 : -1;
    }
    dq(&q, 0x4000, h, (u16)n, 0);
    q.in = buf, q.in_len = n, q.in_at = 0;
    if (dq_made(&q) != 0)
        return -1;
    return q.r[0].ax == n ? 0 : -2;
}

static void f_close(u16 h)
{
    struct dos_req q;
    struct fsv_file *f = native(h);
    if (f) {
        PATIENT(fsv_close(f));
        nf_used[h - NATIVE_H] = 0;
        return;
    }
    dq(&q, 0x3E00, h, 0, 0);
    (void)dcall(&q);
}

static void f_unlink(const char *path)
{
    struct dos_req q;
    struct fsv_vol *v;
    const char *rest;
    char p[128];
    if ((v = kfile_volume(path, &rest)) != 0) {
        PATIENT(fsv_unlink(v, rest));
        return;
    }
    memset(p, 0, sizeof p);
    strcpy(p, path);
    dq(&q, 0x4100, 0, 0, 0);
    q.in = (const u8 *)p, q.in_len = sizeof p, q.in_at = 0;
    (void)dcall(&q);
}

/* ---- DISK n INSTALL: GLOS put on a disk, to start from it with no DOS
 *
 * NEW, FORMAT (the volume named GLOS) and BOOT /GLOS, their own checks and refusals kept; then the files, from
 * the disk GLOS runs from: GLOSLDR.SYS (the root folder's, as a native start has it, else one beside GLOS's files)
 * to the new volume's root, and the folder GLOS's files are in (GLOS.CFG's), whole, to the same path there (the
 * loader's command line names it). The files are read through the DOS server, as DD reads a file, and written
 * by GLOS's own FAT code (kernel/fs) over the BIOS's sectors: the new volume needs no drive letter, and no
 * restart in between. Dates, times and attributes are the sources'. */
#define I_PATH 0                                /* the transfer buffer: a path, */
#define I_DTA  256                              /* a find's DTA */
#define I_DEPTH 6

struct inst {
    struct diskcmd *c;
    u8 drive;
    u32 base;                                   /* the volume's start */
    int bios;                                   /* a BIOS call's error, kept */
    u8 *buf;
    u32 chunk, files, kb, bytes;
};
static struct fsv_vol ifs;                      /* (one DISK at a time) */
static struct kmutex ifs_mx;                    /* (its lock: one thread uses it, but every mount has one) */
static void ifs_lock(void *ctx) { kmutex_lock(ctx); }
static void ifs_unlock(void *ctx) { kmutex_unlock(ctx); }
static const struct fsv_lock ifs_lk = { ifs_lock, ifs_unlock, &ifs_mx };
static struct { char sec[24], key[24], val[64]; } sets[8];     /* /SET's, for GLOS.CFG's copy */
static u32 nsets;
static u8 cfg_copied;
static char from_dir[80];                       /* /FROM's folder ("" without it) */
static u8 first_was[512];                       /* the disk's first sector before INSTALL, to keep on the new volume */
static char cfg_src[96];                        /* the GLOS.CFG the copy's comes from (/SET's settings put in it) */

static int same_path(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if ((*a >= 'a' && *a <= 'z' ? *a - 32 : *a) != (*b >= 'a' && *b <= 'z' ? *b - 32 : *b))
            return 0;
    return !*a && !*b;
}

/* GLOS.CFG's text (n bytes in t, room for more) with /SET's settings: its new length, or -1. */
static int with_sets(char *t, int n, int room)
{
    char *tmp = kmalloc((u32)room);
    u32 i;
    if (!tmp)
        return -1;
    for (i = 0; i < nsets && n >= 0; i++) {
        n = cfg_text_set(t, n, sets[i].sec, sets[i].key, sets[i].val, tmp, room);
        if (n >= 0)
            memcpy(t, tmp, (u32)n);
    }
    kfree(tmp);
    return n;
}

static int i_read(void *ctx, unsigned long lba, unsigned char *buf, unsigned count)
{
    struct inst *I = ctx;
    u32 run = bdisk_run();
    while (count && !I->bios) {
        u32 k = count < run ? count : run;
        I->bios = bdisk_read(I->drive, I->base + (u32)lba, k, buf);
        lba += k, buf += k * 512, count -= k;
    }
    return I->bios;
}

static int i_write(void *ctx, unsigned long lba, const unsigned char *buf, unsigned count)
{
    struct inst *I = ctx;
    u32 run = bdisk_run();
    while (count && !I->bios) {
        u32 k = count < run ? count : run;
        I->bios = bdisk_write(I->drive, I->base + (u32)lba, k, buf);
        lba += k, buf += k * 512, count -= k;
    }
    return I->bios;
}

static unsigned long i_now(void *ctx)
{
    struct dos_date d;
    struct dos_time t;
    u32 local = clock_local();
    (void)ctx;
    if (local < 315532800u)
        return 0;
    dos_from_seconds(local - 315532800u, &d, &t);
    return (unsigned long)dos_pack_date(&d) << 16 | dos_pack_time(&t);
}

/* A folder's next entry into the DTA (first: of the pattern): 0; 1: no more; -1: the DOS server can't. */
static int i_find(const char *pattern, u8 *dta, int first)
{
    struct dos_req q;
    char p[128];
    memset(&q, 0, sizeof q);
    q.n = 2;
    q.r[0].ax = 0x1A00, q.r[0].dx = I_DTA, q.r[0].ds = q.r[0].es = DOS_XFER;
    q.r[1].ax = first ? 0x4E00 : 0x4F00, q.r[1].cx = 0x37, q.r[1].dx = I_PATH, q.r[1].ds = q.r[1].es = DOS_XFER;
    if (first) {
        memset(p, 0, sizeof p);
        strcpy(p, pattern);
        q.in = (const u8 *)p, q.in_len = sizeof p, q.in_at = I_PATH;
    } else {
        q.in = dta, q.in_len = 43, q.in_at = I_DTA;
    }
    q.out = dta, q.out_len = 43, q.out_at = I_DTA;
    if (dcall(&q) != 0)
        return -1;
    return q.error || q.ran < 2 || (q.r[1].flags & 1) ? 1 : 0;
}

/* One file: 0, or 1 with the reason said. */
static int i_file(struct inst *I, const char *src, const char *dst, const u8 *dta, u8 attr)
{
    struct fsv_file f;
    u16 h;
    u32 got = 0;
    int e;
    if (nsets && same_path(src, cfg_src)) {     /* GLOS.CFG with /SET's settings */
        enum { ROOM = 32768 };
        char *t = kmalloc(ROOM);
        int n = 0;
        if (!t) {
            say(I->c, "DISK: no memory\n");
            return 1;
        }
        if (f_open(src, 0, &h) == 0) {
            while (n < ROOM / 2 && f_read(h, (u8 *)t + n, (u32)(ROOM / 2 - n) < dxfer() ? (u32)(ROOM / 2 - n)
                                          : dxfer(), &got) == 0 && got)
                n += (int)got;                  /* (each read the buffer's size at most: a COMMAND.COM's 4 KB) */
            f_close(h);
        }
        n = n < ROOM / 2 ? with_sets(t, n, ROOM) : -1;
        e = n < 0;
        if (e)
            say(I->c, "DISK: %s is too long to change\n", src);
        else if ((e = fsv_create(&ifs, dst, 0x20, 1, FSV_WRITE, FSV_DENY_NONE, &f)) != 0)
            say(I->c, "DISK: %s can't be made on the new volume (%d)\n", dst, e);
        else {
            e = fsv_write(&f, t, (u32)n) != (long)n;
            if (fsv_close(&f) != 0)
                e = 1;
            if (e)
                bios_failed(I->c, I->bios, "the copy");
        }
        kfree(t);
        I->files += !e;
        cfg_copied = !e;
        return e;
    }
    if (f_open(src, 0, &h) != 0) {
        say(I->c, "DISK: %s can't be opened\n", src);
        return 1;
    }
    if ((e = fsv_create(&ifs, dst, 0x20, 1, FSV_WRITE, FSV_DENY_NONE, &f)) != 0) {
        f_close(h);
        say(I->c, "DISK: %s can't be made on the new volume (%d)\n", dst, e);
        return 1;
    }
    for (;;) {
        if (f_read(h, I->buf, I->chunk, &got) != 0) {
            e = 1;
            say(I->c, "DISK: reading %s failed\n", src);
            break;
        }
        if (got && fsv_write(&f, I->buf, got) != (long)got) {
            e = 1;
            if (I->bios)
                bios_failed(I->c, I->bios, "the copy");
            else
                say(I->c, "DISK: the new volume is full at %s\n", dst);
            break;
        }
        I->bytes += got;
        I->kb += I->bytes >> 10, I->bytes &= 1023;
        if (got < I->chunk)
            break;
    }
    f_close(h);
    if (fsv_close(&f) != 0 && !e) {
        e = 1;
        bios_failed(I->c, I->bios, "the copy");
    }
    if (!e && dta)
        fsv_settime(&ifs, dst, (unsigned short)rd16(dta + 0x18), (unsigned short)rd16(dta + 0x16));
    if (!e && attr != 0x20)
        fsv_setattr(&ifs, dst, attr);
    I->files += !e;
    return e;
}

/* A folder's files and folders, the folders' own after: 0, or 1 with the reason said. */
/* GLOS's KEYS\ files that are a PC's own, never a medium's: its host key (GLOS makes one at its first start: the
   owner, 2026-12-01 "an SSH key generated by the installer, so that we don't need an installer for each PC", and
   2026-12-03 "a new host key per install") and its seed; its password where SETUP gave one (S5). Every new install
   leaves the medium's behind: SETUP's, DISK INSTALL typed, install.py's. AUTHKEYS, PKG\'s keys and a medium's
   PASSWD otherwise are copied. (DISK n INSTALL p's upgrade of a GLOS's own volume copies no keys.) */
static int own_key(const char *folder, const char *name)
{
    static const char *const own[] = { "HOSTKEY", "HOSTKEY.PUB", "SEED.BIN" };
    u32 n = (u32)strlen(folder), i;

    if (n < 5 || strcmp(folder + n - 5, "\\KEYS") != 0)
        return 0;
    if (!strcmp(name, "PASSWD"))
        return asked.passwd[0] != 0;
    for (i = 0; i < sizeof own / sizeof *own; i++)
        if (!strcmp(name, own[i]))
            return 1;
    return 0;
}

/* KEYS\PASSWD's line and SEED.BIN's 32 bytes that the program which asked gave (GLOS_SETUP_PASSWD, GLOS_SETUP_SEED:
   S5, SETUP.EXE under GLOS), on the new volume in dst\KEYS; with no seed given, one of this GLOS's own random bytes
   (the medium's is never copied: own_key), so that the PC's first start makes its host key from it, not from its
   timing alone (GLOS-WARN ssh-hostkey-thin). Never said: an error names the file alone. 0, or 1. */
static int i_secrets(struct inst *I, const char *dst)
{
    char p[128];
    u8 seed[32];
    struct fsv_file f;
    u32 i, n;
    int e = 0;

    ksnprintf(p, sizeof p, "%s\\KEYS", dst);
    (void)fsv_mkdir(&ifs, p);                   /* (there already, from the medium: its failure is nothing) */
    if (asked.passwd[0]) {
        char line[204];
        n = (u32)ksnprintf(line, sizeof line, "%s\r\n", asked.passwd);
        ksnprintf(p, sizeof p, "%s\\KEYS\\PASSWD", dst);
        if (fsv_create(&ifs, p, 0x20, 1, FSV_WRITE, FSV_DENY_NONE, &f) != 0)
            e = 1;
        else {
            e = fsv_write(&f, line, n) != (long)n;
            if (fsv_close(&f) != 0)
                e = 1;
        }
        memset(line, 0, sizeof line);
        if (e) {
            say(I->c, "DISK: KEYS\\PASSWD can't be made on the new volume\n");
            return 1;
        }
    }
    if (!asked.seed[0])
        randombytes(seed, 32);
    else
        for (i = 0; i < 32; i++) {
            u32 v = 0, k;
            for (k = 0; k < 2; k++) {
                char ch = asked.seed[2 * i + k];
                v = v << 4 | (u32)(ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10
                                   : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : 0x100);
            }
            if (v > 0xFF) {
                say(I->c, "DISK: GLOS_SETUP_SEED isn't 64 hex digits\n");
                return 1;
            }
            seed[i] = (u8)v;
        }
    {
        ksnprintf(p, sizeof p, "%s\\KEYS\\SEED.BIN", dst);
        if (fsv_create(&ifs, p, 0x20, 1, FSV_WRITE, FSV_DENY_NONE, &f) != 0)
            e = 1;
        else {
            e = fsv_write(&f, seed, 32) != 32;
            if (fsv_close(&f) != 0)
                e = 1;
        }
        memset(seed, 0, sizeof seed);
        if (e) {
            say(I->c, "DISK: KEYS\\SEED.BIN can't be made on the new volume\n");
            return 1;
        }
    }
    kprintf("GLOS-DISK install keys passwd=%d seed=%s\n", asked.passwd[0] != 0, asked.seed[0] ? "given" : "made");
    return 0;
}

static int i_folder(struct inst *I, const char *src, const char *dst, u32 depth)
{
    u8 *dta = kmalloc(43 + 2 * 128);
    char *s = (char *)dta + 43, *d = s + 128;
    int r = 0, first = 1, e = 0;
    if (!dta) {
        say(I->c, "DISK: no memory\n");
        return 1;
    }
    ksnprintf(s, 128, "%s\\*.*", src);
    while (!e && (r = i_find(s, dta, first)) == 0) {
        const char *name = (const char *)dta + 0x1E;
        u8 attr = dta[0x15];
        first = 0;
        dta[0x1E + 12] = 0;
        if (name[0] == '.' || (attr & 0x08))
            continue;
        if (strlen(src) + strlen(name) + 2 > 128 || strlen(dst) + strlen(name) + 2 > 128 || depth >= I_DEPTH) {
            say(I->c, "DISK: %s\\%s lies too deep to copy\n", src, name);
            e = 1;
            break;
        }
        ksnprintf(s, 128, "%s\\%s", src, name);
        ksnprintf(d, 128, "%s\\%s", dst, name);
        if (depth == 1 && !(attr & 0x10) && own_key(src, name))
            continue;                           /* (the medium's own: never another PC's) */
        if (attr & 0x10) {
            if (fsv_mkdir(&ifs, d) != 0) {
                say(I->c, "DISK: the folder %s can't be made on the new volume\n", d);
                e = 1;
            } else {
                e = i_folder(I, s, d, depth + 1);
                if (!e)                         /* (the folder's own date and time, as its files') */
                    fsv_settime(&ifs, d, (unsigned short)rd16(dta + 0x18), (unsigned short)rd16(dta + 0x16));
            }
        } else {
            e = i_file(I, s, d, dta, attr & 0x27);
        }
    }
    if (!e && r < 0) {
        say(I->c, "DISK: %s can't be listed\n", src);
        e = 1;
    }
    kfree(dta);
    return e;
}

/* ---- DISK n INSTALL p on GLOS's own volume: a GLOS that DOS starts made to start by itself (phase G's upgrade)
 *
 * The volume GLOS.CFG's folder is on (the one DOS started from, as a rule) is neither formatted nor emptied, and no
 * file of DOS's or GLOS's is touched. GLOSLDR.SYS (GLOS's folder's) is copied into its first folder through DOS,
 * which has the volume (GLOS's own FAT code would write behind DOS's buffers); its boot sector as it is now is kept
 * as BOOTSECT.DOS in GLOS's folder, which the loader's start-up menu starts again ("on GLOS's volume", as NT starts
 * a BOOTSECT.DOS); then GLOS's boot code is written in its place, and in FAT32's copy, the volume's own figures
 * kept. MS-DOS 7.1's FAT32 code goes on in the volume's third sector, which is not written. The disk's first sector
 * is not written either: its code (DOS's, or a boot manager's) starts the volume as before, which then starts
 * GLOS. 1 if p is GLOS's volume (*ret: the command's result), 0 if it isn't (DISK INSTALL's other cases). */
static int glos_volume(struct diskcmd *c, struct vol *v)
{
    u32 serial;
    u8 l = (u8)vm.bi->cfg_path[0];
    int e;

    if (l >= 'a' && l <= 'z')
        l = (u8)(l - 32);
    if (!v->has_serial || l < 'C' || l > 'Z' || vm.bi->cfg_path[1] != ':')
        return 0;
    dos_hold();
    e = dos_serial(l, &serial);
    dos_release();
    (void)c;
    return e == 0 && serial == v->serial;
}

static int do_upgrade(struct diskcmd *c, u32 n, u32 p, struct vol *v, int yes, int *ret)
{
    u8 s[512], old[512], *buf;
    u8 d = (u8)(0x7F + n);
    char dir[80], src[96], dst[16], keep[96];
    u32 i, copy, got, total = 0;
    u16 h, out;
    int e, from_dir;
    const char *sys;

    if (!glos_volume(c, v))
        return 0;
    *ret = 1;
    if (v->n > 4) {
        say(c, "DISK: GLOS's volume is a logical drive (partition %u of disk %u): a PC starts only a primary one.\n", p, n);
        return 1;
    }
    if ((e = bdisk_read(d, v->start, 1, s)) != 0) {
        *ret = bios_failed(c, e, "the read");
        return 1;
    }
    for (i = 0; i + 11 <= 510 && memcmp(s + i, "GLOSLDR SYS", 11); i++)
        ;
    if (i + 11 <= 510) {
        say(c, "Partition %u of disk %u, GLOS's volume, starts GLOS by itself already: nothing to do.\n", p, n);
        *ret = 0;
        return 1;
    }
    if (s[510] != 0x55 || s[511] != 0xAA) {
        say(c, "DISK: GLOS's volume (partition %u of disk %u) has no boot code of DOS's to keep: DISK %u BOOT %u /GLOS\n"
            "makes it start GLOS (no other system on it is then started).\n", p, n, n, p);
        return 1;
    }
    memset(dir, 0, sizeof dir);
    strncpy(dir, vm.bi->cfg_path, sizeof dir - 1);
    if (dir[1] != ':' || dir[2] != '\\' || !strrchr(dir + 3, '\\')) {
        say(c, "DISK: GLOS's own folder isn't known (%s)\n", vm.bi->cfg_path);
        return 1;
    }
    *strrchr(dir, '\\') = 0;
    ksnprintf(src, sizeof src, "%s\\GLOSLDR.SYS", dir);
    ksnprintf(dst, sizeof dst, "%c:\\GLOSLDR.SYS", dir[0]);
    ksnprintf(keep, sizeof keep, "%s\\BOOTSECT.DOS", dir);
    dos_hold();
    from_dir = f_open(src, 0, &h) == 0;
    if (from_dir)
        f_close(h);
    else if (f_open(dst, 0, &h) == 0)
        f_close(h);                             /* (one in the root already: that one) */
    else {
        dos_release();
        say(c, "DISK: no GLOSLDR.SYS in %s or in %c:\\: this GLOS has no loader of its own to start it.\n", dir, dir[0]);
        return 1;
    }
    dos_release();
    for (i = 0; i + 11 <= 510 && memcmp(s + i, "KERNEL  SYS", 11); i++)
        ;
    sys = !memcmp(s + 3, "MSWIN4", 6) ? "Windows 95/98's or MS-DOS 7's"
          : !memcmp(s + 3, "FRDOS", 5) || !memcmp(s + 3, "FreeDOS", 7) || i + 11 <= 510 ? "FreeDOS's"
          : !memcmp(s + 3, "MSDOS", 5) || !memcmp(s + 3, "IBM ", 4) ? "MS-DOS's" : "the other system's";
    say(c, "Partition %u of disk %u (%s, %u MB), the volume GLOS's folder %s is on: made to start GLOS by itself,\n"
        "with no DOS. Nothing on it is erased: GLOSLDR.SYS goes into its first folder, its boot sector as it is now\n"
        "(%s) is kept as %s, and GLOS's start-up code takes its place. GLOS's start-up menu\n"
        "then offers that system on this volume beside GLOS. The disk's first sector is not written.\n",
        p, n, type_name(v->type), mb(v->sectors), dir, sys, keep);
    if (!v->active)
        say(c, "Partition %u isn't the disk's active one: its first sector's code starts another (a boot manager may\n"
            "offer this one).\n", p);
    if (!yes) {
        say(c, "Nothing was done. To do it: DISK %u INSTALL %u /Y\n", n, p);
        *ret = 2;
        return 1;
    }
    memcpy(old, s, 512);
    copy = v->fat == 32 ? rd16(s + 50) : 0;     /* (FAT32's copy of its first sector) */
    if (fat_boot(s, v->fat) != 0) {
        say(c, "DISK: no boot code for this volume\n");
        return 1;
    }
    for (i = 0; i + 11 <= 510 && memcmp(s + i, "KERNEL  SYS", 11); i++)
        ;
    if (i + 11 > 510) {
        say(c, "DISK: no boot code for this volume\n");
        return 1;
    }
    memcpy(s + i, "GLOSLDR SYS", 11);
    /* The files first, through DOS: if one can't be written, the boot sector is as it was. */
    if (!(buf = kmalloc(4096))) {
        say(c, "DISK: no memory\n");
        return 1;
    }
    dos_hold();
    e = f_open(keep, 1, &out);
    if (e == 0) {
        e = f_write(out, old, 512);
        f_close(out);
    }
    if (e == 0 && from_dir) {
        if ((e = f_open(src, 0, &h)) == 0) {
            if ((e = f_open(dst, 1, &out)) == 0) {
                while ((e = f_read(h, buf, 4096, &got)) == 0 && got && (e = f_write(out, buf, got)) == 0)
                    total += got;
                f_close(out);
            }
            f_close(h);
        }
    }
    dos_release();
    kfree(buf);
    if (e != 0) {
        say(c, "DISK: %s or %s couldn't be written (%s): the volume's boot sector is as it was.\n", keep, dst,
            e == -2 ? "the disk is full" : "DOS's error");
        return 1;
    }
    if ((e = bdisk_write(d, v->start, 1, s)) != 0
        || (copy && copy < rd16(s + 14) && (e = bdisk_write(d, v->start + copy, 1, s)) != 0)) {
        *ret = bios_failed(c, e, "the write");
        return 1;
    }
    kprintf("GLOS-DISK upgrade disk=%02x part=%u fat=%u loader=%u kept=%s\n", d, p, v->fat, total, keep);
    say(c, "Done. Restarted, the PC starts GLOS by itself; its start-up menu offers the old system too (from %s).\n"
        "DOS started from there runs its AUTOEXEC.BAT as before. To undo: DD IF=%s OF=DISK%u SEEK=%u COUNT=1 /Y\n",
        keep, keep, n, v->start);
    *ret = 0;
    return 1;
}

static int do_install(struct diskcmd *c, u32 n, u32 p, int into_free, int erase, int yes)
{
    struct inst I;
    struct vol *v;
    struct mbr_part made;
    char dir[80], own[80], ldr[96], part[80];
    u8 plan[512];
    u32 i, junk = 0, t0;
    unsigned slot = 0;
    u16 h;
    int e, keep_late = 0;
    char keep[96];
    if ((e = target(c, n)) != 0)
        return e;
    if (p && !into_free && !erase)              /* (GLOS's own volume: the upgrade) */
        for (i = 0; i < W.nv; i++)
            if (W.v[i].n == p && W.v[i].fat && glos_volume(c, &W.v[i])) {
                if (nsets || from_dir[0]) {
                    say(c, nsets ? "DISK: /SET is for GLOS copied to another volume; here GLOS.CFG is this GLOS's "
                        "own (CONFIG SET)\n" : "DISK: /FROM is for GLOS copied to another volume; here GLOS is "
                        "made to start from where it is\n");
                    return 2;
                }
                if (do_upgrade(c, n, p, &W.v[i], yes, &e))
                    return e;
            }
    if (own_disk(c, &W)) {
        say(c, "DISK: disk %u is the one GLOS runs from: GLOS is not installed over itself.\n", n);
        return 1;
    }
    for (i = 0; i < 512; i++)
        junk |= W.first[i];
    /* The source: the folder GLOS.CFG is in, or /FROM's (a boot CD's whole system: GLOS runs from the setup
       floppy it emulates), and a GLOSLDR.SYS. */
    memset(dir, 0, sizeof dir);
    strncpy(dir, vm.bi->cfg_path, sizeof dir - 1);
    if (dir[1] != ':' || dir[2] != '\\' || !strrchr(dir + 3, '\\')) {
        say(c, "DISK: GLOS's own folder isn't known (%s)\n", vm.bi->cfg_path);
        return 1;
    }
    *strrchr(dir, '\\') = 0;
    memcpy(own, dir, sizeof own);
    strncpy(cfg_src, vm.bi->cfg_path, sizeof cfg_src - 1);
    if (from_dir[0]) {
        u8 dta[43];
        size_t fl = strlen(from_dir);
        while (fl > 3 && from_dir[fl - 1] == '\\')
            from_dir[--fl] = 0;
        if (fl < 4 || from_dir[1] != ':' || from_dir[2] != '\\') {
            say(c, "DISK: /FROM:X:\\FOLDER, a folder that holds GLOS's files (%s)\n", from_dir);
            return 2;
        }
        dos_hold();
        ksnprintf(ldr, sizeof ldr, "%s\\GLOSK.BIN", from_dir);
        if (i_find(ldr, dta, 1) != 0) {
            dos_release();
            say(c, "DISK: %s has no GLOSK.BIN: it isn't a folder of GLOS's files\n", from_dir);
            return 1;
        }
        dos_release();
        strcpy(dir, from_dir);
        ksnprintf(cfg_src, sizeof cfg_src, "%s\\GLOS.CFG", dir);
    }
    dos_hold();
    ksnprintf(ldr, sizeof ldr, "%c:\\GLOSLDR.SYS", dir[0]);
    if (f_open(ldr, 0, &h) != 0) {
        ksnprintf(ldr, sizeof ldr, "%s\\GLOSLDR.SYS", dir);
        if (f_open(ldr, 0, &h) != 0) {
            dos_release();
            say(c, "DISK: no GLOSLDR.SYS in %c:\\ or in %s: this GLOS has no loader of its own to install.\n"
                "A USB stick made by `make usb-stick` has one.\n", dir[0], dir);
            return 1;
        }
    }
    f_close(h);
    if (into_free) {
        /* Beside what is there: a partition of its own in the disk's largest free stretch, the table's other
           entries and their volumes as they are. */
        memcpy(plan, W.first, 512);
        e = W.table < 0 ? -1 : mbr_add(plan, W.g.sectors, W.g.heads, W.g.spt, &made, &slot);
        if (e) {
            dos_release();
            say(c, e == -1 ? "DISK: disk %u has no partition table: DISK %u INSTALL takes all of it\n"
                : e == -2 ? "DISK: disk %u's partition table is full (four entries)\n"
                : "DISK: disk %u has no free stretch of 32 MB or more outside its partitions\n", n, n);
            return 1;
        }
        p = slot + 1;
        say(c, "Disk %u (%u MB): GLOS put beside what is on it, to start with no DOS. A new partition (%u: %s, %u MB)\n"
            "in the disk's free space, an empty volume named GLOS in it, GLOS's boot records; then %s\nand %s copied "
            "there. The disk's %u other partition%s and what they hold stay as they are;\nGLOS's start-up menu offers "
            "them.\n", n, mb(W.g.sectors), p, type_name(made.type), mb((u32)made.sectors), ldr, dir, W.nv,
            W.nv == 1 ? "" : "s");
        if (!yes) {
            dos_release();
            say(c, "Nothing was done. To do it: DISK %u INSTALL /FREE /Y\n", n);
            return 2;
        }
    } else if (p) {
        /* Into a partition that is there. */
        if (!(v = part_of(c, n, p))) {
            dos_release();
            return 1;
        }
        say(c, "Partition %u of disk %u (%s, %u MB%s%s): made an empty volume named GLOS, GLOS's boot records; then\n"
            "%s and %s copied there, to start with no DOS. The disk's other\npartitions stay as they are; GLOS's "
            "start-up menu offers them.\n", p, n, type_name(v->type), mb(v->sectors),
            v->fat ? v->label[0] ? ", volume " : ", no label" : ", not formatted", v->fat ? v->label : "", ldr, dir);
        if (v->fat)
            say(c, "EVERYTHING IN THAT PARTITION %s LOST.\n", yes && erase ? "IS" : "WOULD BE");
        if (v->fat && !erase) {
            dos_release();
            say(c, "Nothing was done. A partition that holds a volume is taken only with /ERASE: DISK %u INSTALL %u /ERASE /Y\n",
                n, p);
            return 2;
        }
        if (!yes) {
            dos_release();
            say(c, "Nothing was done. To do it: DISK %u INSTALL %u%s /Y\n", n, p, v->fat ? " /ERASE" : "");
            return 2;
        }
    } else {
    say(c, "Disk %u (%u MB): GLOS put on it, to start from it with no DOS. A new partition table with one partition\n"
        "over all of the disk, an empty volume named GLOS, GLOS's boot records; then %s and\n%s copied there.\n",
        n, mb(W.g.sectors), ldr, dir);
    if (W.nv)
        say(c, "Its %u partition%s and EVERYTHING ON THE DISK %s LOST.\n", W.nv, W.nv == 1 ? "" : "s",
            yes && erase ? "ARE" : "WOULD BE");
    else if (W.table < 0 && junk)
        say(c, "It has no partition table, but its first sector isn't empty: whatever is on the disk %s lost.\n",
            yes ? "is" : "would be");
    if (W.nv && !erase) {
        dos_release();
        say(c, "Nothing was done. A disk that has partitions is taken only with /ERASE: DISK %u INSTALL /ERASE /Y\n", n);
        return 2;
    }
    if (!yes) {
        dos_release();
        say(c, "Nothing was done. To do it: DISK %u INSTALL%s /Y\n", n, W.nv ? " /ERASE" : "");
        return 2;
    }
    }
    t0 = timer_ticks();
    if (into_free || p) {
        /* Beside other systems: the disk's first sector as it is (its table, another system's start-up code),
           kept in a file beside GLOS's own on the disk GLOS runs from, before anything is written. DD puts it
           back: DD IF=that file OF=DISKn COUNT=1 /Y. Where that can't be written (a boot CD: the CD and the
           floppy it emulates are both read-only), it is kept on the new volume instead, the first file there
           (written before GLOS's: only the table's new entry is on the disk by then). */
        u16 kh;
        int k;
        for (k = 0; k < 2; k++) {
            ksnprintf(keep, sizeof keep, "%s\\DISK%u.MBR", k ? own : dir, n);
            if ((k && !strcmp(own, dir)) || f_open(keep, 1, &kh) != 0)
                continue;
            if (f_write(kh, W.first, 512) == 0) {
                f_close(kh);
                break;
            }
            f_close(kh);
            f_unlink(keep);                     /* (a part written, on a full disk: not copied over the real one) */
        }
        if (k < 2) {
            say(c, "The disk's first sector as it was is kept in %s\n(to put it back: DD IF=%s OF=DISK%u COUNT=1 "
                "/Y).\n", keep, keep, n);
        } else {
            /* (W.first is read again after the writes: the sector as it is now is taken here) */
            memcpy(first_was, W.first, 512);
            keep_late = 1;
        }
    }
    c->mute = 1;
    e = 0;
    if (into_free) {
        /* The table with its new entry (the first sector's code as it is until BOOT), an old volume's first sector
           in the new partition's place made empty first, the table read back. */
        u8 zero[512], back[512];
        u8 d = (u8)(0x7F + n);
        int b;
        memset(zero, 0, sizeof zero);
        if ((b = bdisk_write(d, (u32)made.start, 1, zero)) != 0 || (b = bdisk_write(d, 0, 1, plan)) != 0
            || (b = bdisk_read(d, 0, 1, back)) != 0)
            e = bios_failed(c, b, "the write");
        else if (memcmp(plan, back, 512)) {
            say(c, "DISK: the disk's first sector reads back differently: the table was not written\n");
            e = 1;
        } else {
            kprintf("GLOS-DISK add disk=%02x part=%u type=%02x start=%u sectors=%u\n", d, p, made.type, (u32)made.start,
                    (u32)made.sectors);
        }
    } else if (!p) {
        e = do_new(c, n, 1);
        p = 1;
    }
    if (!e)
        e = do_format(c, n, p, "GLOS", 1);
    if (!e)
        e = do_boot(c, n, p, 1, 1);
    if (!e)
        e = target(c, n);
    v = e ? 0 : part_of(c, n, p);
    c->mute = 0;
    if (e || !v) {
        dos_release();
        if (!e)
            say(c, "DISK: the new partition isn't there\n");
        return e ? e : 1;
    }
    say(c, "Partition %u is formatted (%s, %u MB). Copying GLOS's files...\n", p, type_name(v->type), mb(v->sectors));
    memset(&I, 0, sizeof I);
    I.c = c, I.drive = (u8)(0x7F + n), I.base = v->start;
    I.chunk = dxfer() & ~511u;
    if (I.chunk > 32768)
        I.chunk = 32768;
    if (!I.chunk || !(I.buf = kmalloc(I.chunk))) {
        dos_release();
        say(c, "DISK: no memory\n");
        return 1;
    }
    if (fsv_mount(&ifs, i_read, i_write, i_now, &I, 437, &ifs_lk) != 0) {
        kfree(I.buf);
        dos_release();
        say(c, "DISK: the new volume can't be read back\n");
        return 1;
    }
    {                                           /* (the loader, with its own date and time) */
        u8 dta[43];
        e = i_file(&I, ldr, "\\GLOSLDR.SYS", i_find(ldr, dta, 1) == 0 ? dta : 0, 0x27);
    }
    for (i = 3; !e && dir[i - 1]; i++)          /* GLOS's folder's path, a folder at a time */
        if (dir[i] == '\\' || !dir[i]) {
            memcpy(part, dir + 2, i - 2);
            part[i - 2] = 0;
            if (fsv_mkdir(&ifs, part) != 0) {
                say(c, "DISK: the folder %s can't be made on the new volume\n", part);
                e = 1;
            }
        }
    if (!e && keep_late) {                      /* (the first sector where nothing else could keep it) */
        struct fsv_file f;
        ksnprintf(keep, sizeof keep, "%s\\DISK%u.MBR", dir + 2, n);
        if (fsv_create(&ifs, keep, 0x20, 1, FSV_WRITE, FSV_DENY_NONE, &f) != 0) {
            say(c, "DISK: %s can't be made on the new volume\n", keep);
            e = 1;
        } else {
            e = fsv_write(&f, first_was, 512) != 512;
            if (fsv_close(&f) != 0)
                e = 1;
            if (e)
                bios_failed(c, I.bios, "the copy");
            else
                say(c, "The disk's first sector as it was is kept on the new volume, in %s\n(to put it back from "
                    "there: DD IF=that file OF=DISK%u COUNT=1 /Y).\n", keep, n);
        }
    }
    if (!e)
        e = i_folder(&I, dir, dir + 2, 0);
    if (!e)
        e = i_secrets(&I, dir + 2);
    if (!e && nsets && !cfg_copied && cfg_src[1] == ':') {     /* (no GLOS.CFG there: one of /SET's alone) */
        char t[512];
        struct fsv_file f;
        int tn = with_sets(t, 0, (int)sizeof t);
        if (tn < 0 || fsv_create(&ifs, cfg_src + 2, 0x20, 1, FSV_WRITE, FSV_DENY_NONE, &f) != 0) {
            say(c, "DISK: GLOS.CFG can't be made on the new volume\n");
            e = 1;
        } else {
            if (fsv_write(&f, t, (u32)tn) != (long)tn)
                e = 1;
            if (fsv_close(&f) != 0)
                e = 1;
            if (e)
                bios_failed(c, I.bios, "the copy");
        }
    }
    if (!e && nsets)
        kprintf("GLOS-DISK install settings=%u\n", nsets);
    if (!e) {
        u8 dta[43];
        if (i_find(dir, dta, 1) == 0)
            fsv_settime(&ifs, dir + 2, (unsigned short)rd16(dta + 0x18), (unsigned short)rd16(dta + 0x16));
    }
    if (fsv_flush(&ifs) != 0 && !e) {
        e = 1;
        bios_failed(c, I.bios, "the copy");
    }
    kfree(I.buf);
    dos_release();
    kprintf("GLOS-DISK install disk=%02x files=%u kb=%u seconds=%u ok=%d\n", I.drive, I.files, I.kb,
            (timer_ticks() - t0) / 1024, !e);
    if (e) {
        say(c, "The disk is left unfinished: it does not start GLOS. The same command again starts afresh.\n");
        return 1;
    }
    say(c, "Done: %u files, %u KB, in %u seconds. Take out the disk GLOS runs from now and restart the PC\n"
        "(REBOOT): it starts GLOS from disk %u, as its drive C:%s\n", I.files, I.kb, (timer_ticks() - t0) / 1024, n,
        W.nv > 1 ? ", after a menu of the disk's partitions." : ".");
    return 0;
}


/* Bytes for the connection: into the ring, waiting for the reader while it is full. -1: the reader has gone. */
static int conn_put(struct diskcmd *c, const u8 *d, u32 n)
{
    while (n) {
        u32 room = DATA - (c->dh - c->dt), k = n < room ? n : room, i, f;
        void (*kick)(void) = c->kick;
        if (c->gone)
            return -1;
        for (i = 0; i < k; i++)
            c->data[(c->dh + i) & (DATA - 1)] = d[i];
        c->dh += k, d += k, n -= k;
        if (kick)
            kick();
        if (n) {
            f = irq_save();
            if (DATA - (c->dh - c->dt) == 0 && !c->gone)
                thread_wait(&c->roomq, timer_ticks() + 256);
            irq_restore(f);
        }
    }
    return 0;
}

/* One end, from its word (in capitals). 0, or -1 with the reason said. */
static int dd_end(struct diskcmd *c, struct dd_end *e, const char *w, int dest)
{
    static struct layout L;
    struct bdisk_geo g;
    u32 i = 0;
    memset(e, 0, sizeof *e);
    e->name = w;
    if (!strcmp(w, "-")) {
        e->kind = 'c';
        if (!dest)
            say(c, "DD: from the connection is not here yet (a file, sent by SFTP, can be the source)\n");
        return dest ? 0 : -1;
    }
    if ((w[0] == 'A' || w[0] == 'B') && w[1] == ':' && !w[2]) {
        e->kind = 'd', e->drive = (u8)(w[0] - 'A');
        if (bdisk_geo(e->drive, &g) != 0 || !g.sectors) {
            say(c, "DD: no floppy drive %s, or nothing in it\n", w);
            return -1;
        }
        if (dest && (c->own_floppy & (1u << e->drive))) {
            say(c, "DD: %s is the floppy GLOS or DOS runs from: it is not written.\n", w);
            return -1;
        }
        e->sectors = g.sectors;
        return 0;
    }
    if (!strncmp(w, "DISK", 4) && w[4] >= '1' && w[4] <= '4' && (!w[5] || (w[5] == ':' && w[6] >= '1' && w[6] <= '4' && !w[7]))) {
        e->kind = 'd', e->disk = (u8)(w[4] - '0'), e->part = (u8)(w[5] ? w[6] - '0' : 0);
        e->drive = (u8)(0x7F + e->disk);
        if (scan(e->drive, &L) != 0 || L.table < -1) {
            say(c, "DD: the BIOS has no hard disk %u, or it can't be read\n", e->disk);
            return -1;
        }
        e->sectors = L.g.sectors;
        if (e->part) {
            for (i = 0; i < L.nv && L.v[i].n != e->part; i++)
                ;
            if (i == L.nv || !L.v[i].start || L.v[i].start >= L.g.sectors || L.v[i].sectors > L.g.sectors - L.v[i].start) {
                say(c, "DD: disk %u has no partition %u\n", e->disk, e->part);
                return -1;
            }
            e->start = L.v[i].start, e->sectors = L.v[i].sectors;
        }
        if (!dest)
            return 0;
        if (c->own_unknown)
            say(c, "DD: DOS doesn't say which disk it and GLOS run from, so no hard disk is written from here.\n");
        else if (e->part ? own_vol(c, &L.v[i]) : own_disk(c, &L))
            say(c, "DD: %s is what GLOS or DOS runs from: it is not written.\n", w);
        else
            return 0;
        return -1;
    }
    if (!(w[0] >= 'A' && w[0] <= 'Z' && w[1] == ':' && w[2] == '\\' && w[3]) || strlen(w) > 79) {
        say(c, "DD: %s: DISKn, DISKn:p, A:, a file by its full path (C:\\FOLDER\\NAME), or -\n", w);
        return -1;
    }
    e->kind = 'f';
    if (dest)
        return 0;
    if (f_open(w, 0, &e->handle) != 0 || f_seek(e->handle, 0, 1, &e->bytes) != 0 || f_seek(e->handle, 0, 0, 0) != 0) {
        say(c, "DD: %s can't be opened\n", w);
        return -1;
    }
    e->sectors = e->bytes / 512 + (e->bytes % 512 != 0);
    return 0;
}

static int dd_fail(struct diskcmd *c, const char *what, const char *name, int e, u32 at)
{
    if (e == -2)
        say(c, "DD: %s is full, at sector %u\n", name, at);
    else if (e == BDISK_BUSY)
        say(c, "DD: a program has the PC: %s %s stopped at sector %u\n", what, name, at);
    else if (e > 0)
        say(c, "DD: %s %s stopped at sector %u: the BIOS's error %02xh\n", what, name, at, e);
    else
        say(c, "DD: %s %s stopped at sector %u\n", what, name, at);
    return 1;
}

static int num32(const char *w, u32 *v)         /* a count of sectors: decimal, up to 2^32 - 1 */
{
    u32 n = 0;
    if (!*w)
        return -1;
    for (; *w; w++) {
        if (*w < '0' || *w > '9' || n > 429496729u || (n == 429496729u && *w > '5'))
            return -1;
        n = n * 10 + (u32)(*w - '0');
    }
    *v = n;
    return 0;
}

static int run_dd(struct diskcmd *c)
{
    struct dd_end in, out;
    char *w[8], *a = c->args, *src = 0, *dst = 0;
    u32 nw = 0, i, skip = 0, seek = 0, count = 0xFFFFFFFFu, done = 0, run, k, got, next_say = 0, t0, bytes;
    int yes = 0, e = 0, ok = 1, has_count = 0;
    u8 *buf;
    while (*a) {
        while (*a == ' ' || *a == '\t')
            *a++ = 0;
        if (!*a)
            break;
        if (nw == ARRAY_SIZE(w)) {
            nw = 0;
            break;
        }
        w[nw++] = a;
        for (; *a && *a != ' ' && *a != '\t'; a++)
            if (*a >= 'a' && *a <= 'z')
                *a = (char)(*a - 32);
    }
    for (i = 0; i < nw && ok; i++) {
        if (!strcmp(w[i], "/Y"))
            yes = 1;
        else if (!strncmp(w[i], "IF=", 3) && w[i][3])
            src = w[i] + 3;
        else if (!strncmp(w[i], "OF=", 3) && w[i][3])
            dst = w[i] + 3;
        else if (!strncmp(w[i], "SKIP=", 5))
            ok = num32(w[i] + 5, &skip) == 0;
        else if (!strncmp(w[i], "SEEK=", 5))
            ok = num32(w[i] + 5, &seek) == 0;
        else if (!strncmp(w[i], "COUNT=", 6))
            ok = num32(w[i] + 6, &count) == 0, has_count = 1;
        else
            ok = 0;
    }
    if (!nw || !ok || !src || !dst) {
        say(c, "DD IF=source OF=destination [SKIP=n] [SEEK=n] [COUNT=n] [/Y]\n"
            "A source or destination: DISKn (a hard disk), DISKn:p (its partition p), A: (a floppy),\n"
            "a file by its full path, or - (the connection, as a destination). SKIP, SEEK and COUNT\n"
            "are in sectors of 512 bytes. A disk is written only with /Y, and never the one GLOS or\n"
            "DOS runs from.\n");
        return 2;
    }
    c->to_conn = !strcmp(dst, "-");             /* (before anything is said: it goes apart from the bytes) */
    own_volumes(c);
    dos_hold();
    if (dd_end(c, &in, src, 0) != 0 || dd_end(c, &out, dst, 1) != 0) {
        if (in.kind == 'f' && in.handle)
            f_close(in.handle);
        dos_release();
        return 1;
    }
    if (skip > in.sectors)
        skip = in.sectors;
    if (count > in.sectors - skip)
        count = in.sectors - skip;
    if (in.kind == 'd' && out.kind == 'd' && in.drive == out.drive
        && in.start + skip < out.start + seek + count && out.start + seek < in.start + skip + count) {
        say(c, "DD: the source and the destination overlap\n");
        dos_release();
        return 1;
    }
    if (out.kind == 'd') {
        if (seek > out.sectors || count > out.sectors - seek) {
            say(c, "DD: %u sectors from sector %u don't fit in %s (%u sectors)\n", count, seek, dst, out.sectors);
            ok = 0;
        } else {
            say(c, "%u sectors (%u MB) of %s to %s, from its sector %u: what is there %s LOST.\n", count, mb(count), src,
                dst, seek, yes ? "IS" : "WOULD BE");
            if (!yes)
                say(c, "Nothing was done. To do it: the same command with /Y\n");
        }
        if (!ok || !yes) {
            if (in.kind == 'f')
                f_close(in.handle);
            dos_release();
            return ok ? 2 : 1;
        }
    }
    if (!(buf = kmalloc(64 * 512)) || (out.kind == 'c' && !(c->data = kmalloc(DATA)))) {
        say(c, "DD: no memory\n");
        ok = 0;
    } else if (out.kind == 'f' && (f_open(dst, 1, &out.handle) != 0 || (seek && f_seek(out.handle, seek * 512, 0, 0) != 0))) {
        say(c, "DD: %s can't be made\n", dst);
        ok = 0;
    } else if (in.kind == 'f' && skip && f_seek(in.handle, skip * 512, 0, 0) != 0) {
        say(c, "DD: %s can't be read from sector %u\n", src, skip);
        ok = 0;
    }
    run = bdisk_run();                          /* (the most the BIOS's calls take here) */
    if (run > 64)
        run = 64;
    if ((in.kind == 'f' || out.kind == 'f') && run > dxfer() / 512)
        run = dxfer() / 512;            /* (a file's pieces by the DOS server's buffer) */
    if (!run)
        run = 1;
    t0 = timer_ticks();
    while (ok && done < count) {
        k = count - done < run ? count - done : run;
        bytes = k * 512;
        if (in.kind == 'd') {
            if ((e = bdisk_read(in.drive, in.start + skip + done, k, buf)) != 0)
                ok = !dd_fail(c, "reading", src, e, skip + done);
        } else {
            if (f_read(in.handle, buf, bytes, &got) != 0 || !got)
                ok = !dd_fail(c, "reading", src, 0, skip + done);
            else if (got < bytes) {             /* the file's last sector, part of one: the rest zeros for a disk */
                memset(buf + got, 0, bytes - got);
                k = got / 512 + (got % 512 != 0);
                bytes = out.kind == 'd' ? k * 512 : got;
            }
        }
        if (!ok)
            break;
        if (in.kind == 'f' && !has_count && done + k >= count && in.bytes % 512 && out.kind != 'd')
            bytes = (k - 1) * 512 + in.bytes % 512;         /* (a file's own length, to the byte) */
        if (out.kind == 'd')
            e = bdisk_write(out.drive, out.start + seek + done, k, buf);
        else if (out.kind == 'f')
            e = f_write(out.handle, buf, bytes);
        else
            e = conn_put(c, buf, bytes) ? -9 : 0;
        if (e == -9)                            /* (the connection has gone: nobody to tell) */
            break;
        if (e) {
            ok = !dd_fail(c, "writing", dst, e, seek + done);
            break;
        }
        done += k;
        if (done / 204800 > next_say) {         /* every 100 MB */
            next_say = done / 204800;
            say(c, "  %u MB\n", mb(done));
        }
    }
    if (in.kind == 'f')
        f_close(in.handle);
    if (out.kind == 'f' && out.handle)
        f_close(out.handle);
    dos_release();
    kfree(buf);
    if (ok && done == count) {
        u32 secs = (timer_ticks() - t0) >> 10;
        kprintf("GLOS-DISK dd from=%s to=%s skip=%u seek=%u sectors=%u seconds=%u\n", src, dst, skip, seek, done, secs);
        say(c, "%u sectors (%u MB) copied in %u seconds.\n", done, mb(done), secs);
        if (out.kind == 'd' && out.disk)
            say(c, "%s", restart);
        return 0;
    }
    return 1;
}

/* ---- the command */

static const char usage[] =
    "DISK                              the hard disks and their partitions\n"
    "DISK n                            disk n's alone (1: the first)\n"
    "DISK n NEW /Y                     a new table: one partition over all of the disk\n"
    "DISK n FORMAT [p] [/V:label] /Y   partition p (1 unless said) made an empty FAT volume\n"
    "DISK n BOOT [p] [/GLOS] /Y        boot records: the PC starts FreeDOS from partition p\n"
    "                                  (/GLOS: GLOS itself, with no DOS)\n"
    "DISK n INSTALL [/ERASE] /Y        GLOS put on disk n, all of it, to start with no DOS\n"
    "DISK n INSTALL /FREE /Y           ... in a new partition in the disk's free space, beside\n"
    "                                  what is there (its start-up menu offers the others)\n"
    "DISK n INSTALL p [/ERASE] /Y      ... in partition p, which is made empty\n"
    "DISK n INSTALL p /Y               p GLOS's own volume: this GLOS made to start with no DOS\n"
    "DISK d: [FORMAT|BOOT] ...          the same for drive d:'s partition (FORMAT d:, SYS d:)\n"
    "  ... /SET:section.key=value      GLOS.CFG's copy with that setting (up to eight)\n"
    "  ... /FROM:X:\\FOLDER             GLOS's files copied from that folder (a boot CD's \\GLOS)\n"
    "Without /Y a command says what would be lost and does nothing. The disk GLOS or DOS runs\n"
    "from is never written.\n";

static int number(const char *w, u32 *v)
{
    u32 n = 0;
    if (!*w)
        return -1;
    for (; *w; w++) {
        if (*w < '0' || *w > '9' || n > 9999)
            return -1;
        n = n * 10 + (u32)(*w - '0');
    }
    *v = n;
    return 0;
}

static int run(struct diskcmd *c)
{
    char *w[8], *label = 0, *verb;
    u32 nw = 0, i, n = 0, p = 1;
    int yes = 0, native = 0, erase = 0, into_free = 0;
    nsets = 0, cfg_copied = 0, from_dir[0] = 0;
    char *a = c->args;
    while (*a) {                                /* words, in capitals; the switches taken out */
        while (*a == ' ' || *a == '\t')
            *a++ = 0;
        if (!*a)
            break;
        if (nw == ARRAY_SIZE(w)) {
            say(c, "%s", usage);
            return 2;
        }
        w[nw++] = a;
        for (; *a && *a != ' ' && *a != '\t'; a++)
            if (*a >= 'a' && *a <= 'z')
                *a = (char)(*a - 32);
    }
    for (i = 0; i < nw;) {
        if (w[i][0] != '/') {
            i++;
            continue;
        }
        if (!strcmp(w[i], "/Y"))
            yes = 1;
        else if (!strcmp(w[i], "/GLOS"))
            native = 1;
        else if (!strcmp(w[i], "/ERASE"))
            erase = 1;
        else if (!strcmp(w[i], "/FREE"))
            into_free = 1;
        else if (!strncmp(w[i], "/V:", 3))
            label = w[i] + 3;
        else if (!strncmp(w[i], "/FROM:", 6)) {
            if (strlen(w[i] + 6) >= sizeof from_dir) {
                say(c, "DISK: /FROM's folder is too long (%s)\n", w[i] + 6);
                return 2;
            }
            strcpy(from_dir, w[i] + 6);
        } else if (!strncmp(w[i], "/SET:", 5)) {
            char *s = w[i] + 5, *dot = strchr(s, '.'), *eq = strchr(s, '='), why[96], *q;
            const struct cfg_key *k;
            if (!dot || !eq || dot > eq || nsets == ARRAY_SIZE(sets) || dot - s >= (int)sizeof sets[0].sec
                || eq - dot - 1 >= (int)sizeof sets[0].key || strlen(eq + 1) >= sizeof sets[0].val || !eq[1]) {
                say(c, "DISK: /SET:section.key=value, up to %u of them (%s)\n", (u32)ARRAY_SIZE(sets), w[i]);
                return 2;
            }
            memset(&sets[nsets], 0, sizeof sets[nsets]);
            memcpy(sets[nsets].sec, s, (u32)(dot - s));
            memcpy(sets[nsets].key, dot + 1, (u32)(eq - dot - 1));
            strcpy(sets[nsets].val, eq + 1);
            for (q = sets[nsets].sec; *q; q++)  /* (as GLOS.CFG writes them: lower case, as the words came upper) */
                *q = (char)(*q >= 'A' && *q <= 'Z' ? *q + 32 : *q);
            for (q = sets[nsets].key; *q; q++)
                *q = (char)(*q >= 'A' && *q <= 'Z' ? *q + 32 : *q);
            for (q = sets[nsets].val; *q; q++)
                *q = (char)(*q >= 'A' && *q <= 'Z' ? *q + 32 : *q);
            if (!(k = cfg_find(sets[nsets].sec, sets[nsets].key)) || !cfg_section_ok(sets[nsets].sec)) {
                say(c, "DISK: no such setting: [%s] %s\n", sets[nsets].sec, sets[nsets].key);
                return 2;
            }
            if (cfg_check(k, sets[nsets].val, why, (int)sizeof why) != 0) {
                say(c, "DISK: [%s] %s = %s: %s\n", sets[nsets].sec, sets[nsets].key, sets[nsets].val, why);
                return 2;
            }
            nsets++;
        } else {
            say(c, "%s", usage);
            return !strcmp(w[i], "/?") ? 0 : 2;
        }
        memmove(w + i, w + i + 1, (nw - i - 1) * sizeof *w);
        nw--;
    }
    if (!nw || (nw == 1 && !strcmp(w[0], "LIST"))) {
        own_volumes(c);
        return list(c, 0);
    }
    /* A DOS drive letter for "n p" (FORMAT d: and SYS d:, the shell's: C1d): the volume DOS gives the letter's
       serial number, which must be one primary partition's on a disk the BIOS has; the rules stand as for n p. */
    if (w[0][0] >= 'C' && w[0][0] <= 'Z' && w[0][1] == ':' && !w[0][2] && nw <= 2) {
        static struct layout L;
        u32 serial, d, k, found = 0;
        int got;
        dos_hold();
        got = dos_serial((u8)w[0][0], &serial);
        dos_release();
        if (got != 0) {
            say(c, "DISK: DOS doesn't say which volume %s is\n", w[0]);
            return 2;
        }
        for (d = 1; d <= 4 && scan((u8)(0x7F + d), &L) == 0; d++)
            for (k = 0; k < L.nv; k++)
                if (L.v[k].has_serial && L.v[k].serial == serial)
                    found++, n = d, p = L.v[k].n;
        if (found != 1) {
            say(c, found ? "DISK: more than one volume has %s's serial number: name the disk and partition\n"
                         : "DISK: %s is on none of the BIOS's hard disks' partitions\n", w[0]);
            return 2;
        }
        if (p > 4) {
            say(c, "DISK: %s is a logical drive (disk %u): FORMAT and BOOT take the table's four partitions\n", w[0], n);
            return 2;
        }
        if (nw == 2)
            say(c, "%s is partition %u of disk %u: DISK %u %s %u\n", w[0], p, n, n, w[1], p);
        else
            say(c, "%s is partition %u of disk %u.\n", w[0], p, n);
        own_volumes(c);
        if (nw == 1)
            return list(c, n);
        if (!nsets && !from_dir[0] && (!strcmp(w[1], "FORMAT") || !strcmp(w[1], "BOOT")))
            return w[1][0] == 'F' ? do_format(c, n, p, label, yes) : do_boot(c, n, p, yes, native);
        say(c, "%s", usage);
        return 2;
    }
    if (number(w[0], &n) != 0 || n < 1 || n > 4) {
        say(c, "%s", usage);
        return 2;
    }
    own_volumes(c);
    if (nw == 1)
        return list(c, n);
    verb = w[1];
    if (!strcmp(verb, "NEW") && nw == 2)
        return do_new(c, n, yes);
    if (!strcmp(verb, "INSTALL") && (nw == 2 || (nw == 3 && !into_free && number(w[2], &p) == 0)))
        return do_install(c, n, nw == 3 ? p : 0, into_free, erase, yes);
    if (nsets || from_dir[0]) {
        say(c, "DISK: %s is DISK n INSTALL's alone\n", nsets ? "/SET" : "/FROM");
        return 2;
    }
    if ((!strcmp(verb, "FORMAT") || !strcmp(verb, "BOOT")) && (nw == 2 || (nw == 3 && number(w[2], &p) == 0)))
        return verb[0] == 'F' ? do_format(c, n, p, label, yes) : do_boot(c, n, p, yes, native);
    say(c, "%s", usage);
    return 2;
}

static u8 busy;                                 /* one DISK at a time (the layouts above are its) */

static void worker(void *arg)
{
    struct diskcmd *c = arg;
    void (*kick)(void);
    u32 f;
    int gone;
    bdisk_open();
    c->code = c->dd ? run_dd(c) : run(c);
    bdisk_close();
    memset(&asked, 0, sizeof asked);            /* (the password's line and the seed gone with the command) */
    f = irq_save();
    busy = 0;
    gone = c->gone, kick = c->kick;
    c->done = 1;                                /* (the reader's to free from here, unless it has gone) */
    irq_restore(f);
    if (gone) {
        kfree(c->data);
        kfree(c);
    } else if (kick)
        kick();
    thread_exit();
}

struct diskcmd *diskcmd_start(const char *args, void (*kick)(void), int dd, const struct diskcmd_from *from)
{
    struct diskcmd *c;
    u32 f = irq_save();
    if (busy || strlen(args) >= sizeof c->args) {
        irq_restore(f);
        return 0;
    }
    busy = 1;
    irq_restore(f);
    memset(&asked, 0, sizeof asked);
    if (from)
        asked = *from;
    if (!(c = kmalloc(sizeof *c))) {
        busy = 0;
        return 0;
    }
    memset(c, 0, sizeof *c);
    strcpy(c->args, args);
    c->kick = kick;
    c->dd = (u8)(dd != 0);
    if (!thread_create("disk", PRIO_NORMAL, worker, c)) {
        kfree(c);
        busy = 0;
        return 0;
    }
    return c;
}

u32 diskcmd_read(struct diskcmd *c, char *buf, u32 room)
{
    u32 n = c->head - c->tail;
    if (n > room)
        n = room;
    memcpy(buf, c->out + c->tail, n);
    c->tail += n;
    return n;
}

int diskcmd_done(const struct diskcmd *c, int *code)
{
    if (!c->done)
        return 0;
    *code = c->code;
    return 1;
}

void diskcmd_free(struct diskcmd *c)
{
    u32 f = irq_save();
    if (!c->done) {                             /* (its channel has gone: the work goes on to its end; a DD
                                                   that waits for its reader stops) */
        c->gone = 1;
        c->kick = 0;
        thread_wake(&c->roomq);
        irq_restore(f);
        return;
    }
    irq_restore(f);
    kfree(c->data);
    kfree(c);
}

int diskcmd_errors_apart(const struct diskcmd *c) { return c->to_conn; }

u32 diskcmd_data(struct diskcmd *c, u8 *buf, u32 room)
{
    u32 n = c->dh - c->dt, i, f;
    if (!c->data || !n)
        return 0;
    if (n > room)
        n = room;
    for (i = 0; i < n; i++)
        buf[i] = c->data[(c->dt + i) & (DATA - 1)];
    f = irq_save();
    c->dt += n;
    thread_wake(&c->roomq);
    irq_restore(f);
    return n;
}
