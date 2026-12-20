/* The kernel's own whole files (hosted mode's end, step 3, 2026-12-06; docs/v1/native-dos.md): GLOS.CFG
 * (config.c), GLOS.DAT (kdata.c), the secrets (secrets.c) and the SSH keys (sshauth.c), each read and written
 * whole by the config thread. Each had its own copy of the same calls through the DOS server: a request posted
 * into the system VM and waited for at its safe point, with GLOS's own DOS answering it natively.
 *
 * A path on one of the system VM's fixed drives goes to that volume's file system (fsv.c) instead: its lock
 * and its cache are the ones the system VM's DOS uses (vdos.c), so both see the same files. The volume is
 * mounted at the system VM's first DOS call, which may come after the config thread starts, so the first call
 * waits for that. A drive that is not one of those (a start from a floppy, a CD or a stick) goes through the
 * DOS server as before. */
#include <string.h>

#include "glos/bootinfo.h"
#include "dos.h"
#include "../fs/fsv.h"
#include "kfile.h"
#include "kprintf.h"
#include "sched.h"
#include "timer.h"
#include "vdos.h"
#include "vm.h"

static struct waitq kq = WAITQ("file");
static int last_error;

int kfile_error(void) { return last_error; }

/* ---- a fixed drive: the volume's file system */

/* The volume of path's drive, and the path on it ("\GLOS\GLOS.CFG"); 0 for the DOS server's way. Only a path
   with its drive and from the root ("C:\..."): one without is the system VM's current drive's or folder's, which
   only its DOS knows. */
static struct fsv_vol *volume(const char *path, const char **rest)
{
    static int waited;
    struct fsv_vol *v;
    u32 t0 = timer_ticks();
    int drive;

    if (!path || !path[0] || path[1] != ':' || (path[2] != '\\' && path[2] != '/'))
        return 0;
    while (!waited && !vdos_drives_up() && timer_ticks() - t0 < 60u * 1024u)
        thread_sleep_until(timer_ticks() + 32);     /* (C: mounted at the system VM's first DOS call: waited for
                                                       once, then never again whatever came of it) */
    waited = 1;
    if (!vdos_drives_up() || !(v = vdos_machine_volume(path, &drive)))
        return 0;
    *rest = path + 2;
    return v;
}

struct fsv_vol *kfile_volume(const char *path, const char **rest) { return volume(path, rest); }

/* Around each call of the file system's: the thread's disk waits nap with interrupts on (ide.c's k_ms), as
   dosnat.c's thread has them; as they were after. */
#define PATIENT(stmt) do { u8 was_ = current->patient_io; current->patient_io = 1; stmt; \
                           current->patient_io = was_; } while (0)

int kfile_native(const char *path)
{
    const char *rest;
    return volume(path, &rest) != 0;
}

/* ---- any other drive: the DOS server */

static int dos_wait(struct dos_req *q)
{
    if (dos_post(q) != 0) {
        last_error = -1;
        return -1;
    }
    while (q->state != DR_DONE)
        thread_wait(&kq, timer_ticks() + 64);
    if (q->error)
        last_error = q->error;
    return q->error ? -1 : 0;
}

static int dos_one(u16 ax, const char *path)
{
    struct dos_req q;
    memset(&q, 0, sizeof q);
    q.n = 1;
    q.r[0].ax = ax, q.r[0].ds = DOS_XFER;
    q.in = (const u8 *)path, q.in_len = strlen(path) + 1;
    if (dos_wait(&q) == 0)
        return 0;
    return q.error == 2 ? KFILE_NONE : -1;
}

/* ---- the calls */

int kfile_read(const char *path, void *out, u32 room)
{
    struct fsv_vol *v;
    struct fsv_file f;
    struct dos_req q;
    const char *rest;
    long got;
    int e;
    u16 h;

    if ((v = volume(path, &rest)) != 0) {
        PATIENT(e = fsv_open(v, rest, FSV_READ, FSV_COMPAT, &f));
        if (e != 0) {
            last_error = e;
            return e == FAT_ENOENT ? KFILE_NONE : -1;
        }
        PATIENT(got = fsv_read(&f, out, room); fsv_close(&f));
        if (got < 0)
            last_error = (int)got;
        return got < 0 ? -1 : (int)got;
    }
    memset(&q, 0, sizeof q);
    q.n = 1;
    q.r[0].ax = 0x3D00, q.r[0].ds = DOS_XFER;   /* open, to read */
    q.in = (const u8 *)path, q.in_len = strlen(path) + 1;
    if (dos_wait(&q) != 0)
        return q.error == 2 ? KFILE_NONE : -1;
    h = q.r[0].ax;
    if (room > dos_xfer_size())
        room = dos_xfer_size();
    memset(&q, 0, sizeof q);
    q.n = 2;
    q.r[0].ax = 0x3F00, q.r[0].bx = h, q.r[0].cx = (u16)room, q.r[0].ds = DOS_XFER;
    q.r[1].ax = 0x3E00, q.r[1].bx = h;
    q.out = out, q.out_len = room;
    if (dos_wait(&q) != 0 && q.ran < 1)
        return -1;
    return q.r[0].ax;
}

/* (loadable drivers, K2) A piece of a file on a native volume (the kernel's own: its pack's trailer, then the pack),
   and its size. The DOS server's drives aren't asked: the kernel's file is on the boot volume, which is GLOS's own. */
int kfile_read_at(const char *path, u32 off, void *out, u32 room, u32 *size)
{
    struct fsv_vol *v;
    struct fsv_file f;
    const char *rest;
    long got;
    int e;

    if (!(v = volume(path, &rest)))
        return -1;
    PATIENT(e = fsv_open(v, rest, FSV_READ, FSV_COMPAT, &f));
    if (e != 0) {
        last_error = e;
        return e == FAT_ENOENT ? KFILE_NONE : -1;
    }
    if (size)
        *size = (u32)fsv_size(&f);
    PATIENT(got = fsv_seek(&f, off) == 0 ? fsv_read(&f, out, room) : -1; fsv_close(&f));
    if (got < 0)
        last_error = (int)got;
    return got < 0 ? -1 : (int)got;
}

/* (2.42, update.c's NAME.PRV) A file copied whole on native volumes, 16 KB at a time, TO made or emptied: 0, or -1
   (FROM missing: KFILE_NONE). The DOS server's drives: -1, not asked. */
int kfile_copy(const char *from, const char *to)
{
    struct fsv_vol *vf, *vt;
    struct fsv_file a, b;
    const char *rf, *rt;
    long got = 0, put = 0;
    u8 *buf;
    int e, c;

    if (!(vf = volume(from, &rf)) || !(vt = volume(to, &rt)))
        return -1;
    PATIENT(e = fsv_open(vf, rf, FSV_READ, FSV_COMPAT, &a));
    if (e != 0) {
        last_error = e;
        return e == FAT_ENOENT ? KFILE_NONE : -1;
    }
    if (!(buf = kmalloc(16384))) {
        PATIENT(fsv_close(&a));
        return -1;
    }
    PATIENT(e = fsv_create(vt, rt, 0, 1, FSV_WRITE, FSV_COMPAT, &b));
    if (e == 0) {
        for (;;) {                              /* (to the end, got 0; or a read or a write that failed) */
            PATIENT(got = fsv_read(&a, buf, 16384));
            if (got <= 0)
                break;
            PATIENT(put = fsv_write(&b, buf, (unsigned long)got));
            if (put != got)
                break;
        }
        PATIENT(c = fsv_close(&b));
        if (got < 0)
            e = (int)got;
        else if (got > 0)                       /* (a short write: the disk full) */
            e = put < 0 ? (int)put : -1;
        else if (c != 0)
            e = c;
    }
    PATIENT(fsv_close(&a));
    kfree(buf);
    if (e != 0)
        last_error = e;
    return e == 0 ? 0 : -1;
}

int kfile_write(const char *path, const void *data, u32 n)
{
    struct fsv_vol *v;
    struct fsv_file f;
    struct dos_req q;
    const char *rest;
    long put;
    int e;
    u16 h;

    if ((v = volume(path, &rest)) != 0) {
        PATIENT(e = fsv_create(v, rest, 0, 1, FSV_WRITE, FSV_COMPAT, &f));
        if (e != 0) {
            last_error = e;
            return -1;
        }
        PATIENT(put = fsv_write(&f, data, n); e = fsv_close(&f));
        if (put != (long)n || e != 0)
            last_error = put < 0 ? (int)put : e ? e : -1;
        return put == (long)n && e == 0 ? 0 : -1;
    }
    memset(&q, 0, sizeof q);
    q.n = 1;
    q.r[0].ax = 0x3C00, q.r[0].cx = 0, q.r[0].ds = DOS_XFER;    /* made, or emptied */
    q.in = (const u8 *)path, q.in_len = strlen(path) + 1;
    if (dos_wait(&q) != 0)
        return -1;
    h = q.r[0].ax;
    memset(&q, 0, sizeof q);
    q.n = 2;
    q.r[0].ax = 0x4000, q.r[0].bx = h, q.r[0].cx = (u16)n, q.r[0].ds = DOS_XFER;
    q.r[1].ax = 0x3E00, q.r[1].bx = h;
    q.in = data, q.in_len = n;
    return dos_wait(&q) == 0 && q.r[0].ax == n ? 0 : -1;
}

/* A native volume's file made SIZE bytes long: made if it isn't there, lengthened with zeros or cut. With spare, only
   when the volume would keep that many bytes free after it. 0, or -1 (no native volume, no room, a failure). For
   the native rescue's GLOSK.RCV (kernel/core/starts.c: a file the loader writes a received kernel into, in place)
   and a kept kernel cut to its own length. */
int kfile_size_set(const char *path, u32 size, u32 spare)
{
    struct fsv_vol *v;
    struct fsv_file f;
    const char *rest;
    unsigned long free_cl = 0;
    int e, c;

    if (!(v = volume(path, &rest)))
        return -1;
    if (spare) {
        PATIENT(e = fsv_free(v, &free_cl));
        if (e != 0 || (u32)(((u64)free_cl * v->fat.spc) >> 11) < ((size >> 20) + (spare >> 20) + 1))
            return -1;                          /* (in MB: free clusters x sectors a cluster / 2,048) */
    }
    PATIENT(e = fsv_open(v, rest, FSV_RW, FSV_COMPAT, &f));
    if (e == FAT_ENOENT)
        PATIENT(e = fsv_create(v, rest, 0, 0, FSV_RW, FSV_COMPAT, &f));
    if (e != 0) {
        last_error = e;
        return -1;
    }
    PATIENT(e = fsv_seek(&f, size); if (e == 0) e = fsv_truncate(&f); c = fsv_close(&f));
    if (e != 0 || c != 0)
        last_error = e ? e : c;
    return e == 0 && c == 0 ? 0 : -1;
}

int kfile_mkdir(const char *path)
{
    struct fsv_vol *v;
    const char *rest;
    int e;

    if ((v = volume(path, &rest)) != 0) {
        PATIENT(e = fsv_mkdir(v, rest));
        if (e != 0)
            last_error = e;
        return e ? -1 : 0;
    }
    return dos_one(0x3900, path) == 0 ? 0 : -1;
}

int kfile_unlink(const char *path)
{
    struct fsv_vol *v;
    const char *rest;
    int e;

    if ((v = volume(path, &rest)) != 0) {
        PATIENT(e = fsv_unlink(v, rest));
        if (e != 0)
            last_error = e;
        return e == 0 ? 0 : e == FAT_ENOENT ? KFILE_NONE : -1;
    }
    return dos_one(0x4100, path);
}

int kfile_rename(const char *from, const char *to)
{
    struct fsv_vol *v, *w;
    struct dos_req q;
    const char *rf, *rt;
    char both[160];
    u32 a = strlen(from) + 1, b = strlen(to) + 1;
    int e;

    if ((v = volume(from, &rf)) != 0 && (w = volume(to, &rt)) == v) {
        PATIENT(e = fsv_rename(v, rf, rt));
        if (e != 0)
            last_error = e;
        return e ? -1 : 0;
    }
    if (v || a + b > sizeof both)               /* (across volumes: never asked of it) */
        return -1;
    memcpy(both, from, a);
    memcpy(both + a, to, b);
    memset(&q, 0, sizeof q);
    q.n = 1;
    q.r[0].ax = 0x5600, q.r[0].ds = DOS_XFER, q.r[0].dx = 0, q.r[0].es = DOS_XFER, q.r[0].di = (u16)a;
    q.in = (const u8 *)both, q.in_len = a + b;
    return dos_wait(&q);
}
