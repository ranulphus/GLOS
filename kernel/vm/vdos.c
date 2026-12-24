/* The system VM's own DOS on a native boot (docs/v1/native-dos.md, native boot, NB2): GLOSLDR.SYS started GLOS
 * with no DOS under it, so INT 20h and 21h in the system VM are GLOS's own DOS's (kernel/ndos/dos21.c), over the
 * VM's memory as DOS's own structures in DOS's layouts (the SDA, the List of Lists, the file table, the MCB chain,
 * PSPs), so that the kernel's readers of them, the stub, the agent, sessions, apps and the DPMI host work as they
 * do over a DOS.
 *
 * The loader (its PSP from bootinfo's int2f_entry, its memory to the word at PSP:2 the prelude wrote) is adopted
 * as the running program, its own parent; DOS's tables go in a block of DOS's own at the top of conventional
 * memory; INT 20h and 21h's vectors point at ARPLs there (a far call to "DOS's handler", as rm_call and the DPMI
 * host's reflection make, arrives as a #UD: vdos_arpl). A call that would wait for a key comes back to the program
 * at its INT, the VM idling in between as at DOS's own console wait (no wait in a trap: the VM thread is also the
 * apps' and the DOS server's). C: is the volume GLOS started from, mounted at the first call: fsv.c over GLOS's
 * IDE driver (in the trap, as the cache's own INT 13h is) when the BIOS's disk is an IDE disk GLOS drives, else
 * over the BIOS's own calls (a USB stick, a SCSI or SATA disk: "the BIOS's disks" below). */
#include <string.h>

#include "glos/bootinfo.h"
#include "glos/api.h"
#include "agent.h"
#include "app.h"
#include "arch.h"
#include "clock.h"
#include "dpmi.h"
#include "kmutex.h"
#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "timer.h"
#include "vm.h"
#include "../drv/ide.h"
#include "../ndos/dos21.h"
#include "../ndos/dtime.h"
#include "../ndos/exe.h"
#include "../ndos/path.h"
#include "cache.h"
#include "vdos.h"
#include "sched.h"
#include "cdrom.h"
#include "mscdex.h"
#include "ndm.h"
#include "pci.h"
#include "ems.h"
#include "../drv/pcicard.h"
#include "../disk/letters.h"
#include "watch.h"
#include "lpt.h"

/* GLOS's DOS's state (32 KB: its file table, CDS, ...), from the heap at vdos_init and kept; static, it took 8 of
   the kernel image's 768 pages (its one page table; the diet, 2026-12-14). Everything here that reaches it is
   behind ready (or comes from what only exists once ready is set: the vectors' ARPLs, mounted drives, CD and disk
   letters), which is set only once it is there. */
static struct dos_m *vdm;
#define vd (*vdm)
static struct ata_dev *cdev;
static unsigned long cbase;
static int ready, mounted, unanswered;

/* (U7, API 2.35) the register of open handles: below, "who holds each file open" */
#define OPENS 96

struct open_rec {
    struct fsv_file *f;                         /* 0: free */
    struct fsv_vol *v;
    u32 app, machine, mode;
    char holder[16];
    char path[128];
};
static struct open_rec *opens;                  /* (vdos_init's: OPENS of them) */
static void file_opened(struct fsv_file *f, const char *path);
static void file_closed(struct fsv_file *f);
static volatile int drives_up;                 /* C: and the rest mounted (mount_c done) */

static void vd_window(void);
static int sys_alloc_high(unsigned paras, unsigned *seg);   /* (12-24) DOS's small blocks, last fit */
static u8 given_up;                             /* (a kill while the window was open: vd_window, below) */

/* GLOS's clock, read with interrupts off (a call's work runs with them on: vdos_int). */
static u32 local_now(void)
{
    u32 f = irq_save(), t = clock_local();

    irq_restore(f);
    return t;
}

/* ---- the BIOS's disks

   A disk GLOS has no driver for is read and written by the BIOS's INT 13h, as nested real-mode calls from the
   trap (the VM's thread: rm_call; the disk cache answers what it holds on the way, as for a program's INT 13h).
   The calls' stack and the sectors' buffer are a block of DOS's memory under its tables (dos_m_init_vm's extra;
   the BIOS wants its data below 1 MB), given back when C: turns out to be GLOS's own driver's: 2 KB for a
   request packet at its start and the stack above it, then 16 KB of sectors, the part of them used never across
   a 64 KB boundary (a BIOS's DMA). */
#define X_HEAD      0x800u
#define X_PARAS     (X_HEAD / 16 + 0x400)
static unsigned xseg;                           /* the block; 0: none */
static u32 xdata, xrun;                         /* the buffer (linear) and the sectors it holds */
static struct bi_disk *bdsk;                    /* the BIOS's disk C: is on (bootinfo's) */
static int cbios;                               /* C: is read by the BIOS's calls */

/* INT 13h: 0, or the BIOS's error (FFh: none said). */
static int bios13(struct rmregs *r)
{
    u32 f = irq_save();                         /* (a call's work runs with interrupts on: vdos_int) */
    int made;

    r->ss = (u16)xseg;
    r->sp = X_HEAD;
    r->flags = 2;
    made = rm_call(0, r, RM_INT, 0x13, 0, 0) == 0;
    irq_restore(f);
    if (!made)
        return 0xFF;
    if (!(r->flags & 1))
        return 0;
    return (r->eax >> 8) & 0xFF ? (int)((r->eax >> 8) & 0xFF) : 0xFF;
}

/* count sectors of the disk at lba: the BIOS's LBA calls where it has them, else cylinder, head and sector, a
   track's rest at a time; a call that fails is made again after a reset, three times. 0, or the BIOS's error. */
static int bios_rw(struct bi_disk *bdsk, int write, u32 lba, u8 *buf, u32 count)
{
    struct rmregs r;
    int e = 0, tries;

    if (!xseg || !bdsk)
        return 0xFF;
    while (count) {
        u32 k = count < xrun ? count : xrun, c = 0, h = 0, s = 0;

        if (!(bdsk->flags & BI_DISK_EDD)) {
            u32 track = bdsk->heads * bdsk->spt, t;

            if (!track)
                return 0x01;
            c = lba / track, t = lba % track, h = t / bdsk->spt, s = t % bdsk->spt;
            if (k > bdsk->spt - s)
                k = bdsk->spt - s;
            if (c > 1023)
                return 0x01;
        }
        if (write)
            memcpy(vm_ptr(xdata), buf, k * 512);
        for (tries = 0; tries < 3; tries++) {
            memset(&r, 0, sizeof r);
            if (bdsk->flags & BI_DISK_EDD) {
                u8 *p = vm_ptr((u32)xseg << 4);

                memset(p, 0, 16);
                p[0] = 16, p[2] = (u8)k, p[4] = (u8)(xdata & 15), p[6] = (u8)(xdata >> 4), p[7] = (u8)(xdata >> 12);
                p[8] = (u8)lba, p[9] = (u8)(lba >> 8), p[10] = (u8)(lba >> 16), p[11] = (u8)(lba >> 24);
                r.eax = write ? 0x4300 : 0x4200;
                r.ds = (u16)xseg;
            } else {
                r.eax = (write ? 0x0300u : 0x0200u) | k;
                r.ecx = ((c & 0xFF) << 8) | ((c >> 2) & 0xC0) | (s + 1);
                r.edx = h << 8;
                r.es = (u16)(xdata >> 4);
                r.ebx = xdata & 15;
            }
            r.edx |= bdsk->dl;
            if ((e = bios13(&r)) == 0)
                break;
            memset(&r, 0, sizeof r);
            r.edx = bdsk->dl;
            bios13(&r);
        }
        if (e)
            return e;
        if (!write)
            memcpy(buf, vm_ptr(xdata), k * 512);
        lba += k, buf += k * 512, count -= k;
    }
    return 0;
}

int vdos_c_bios(void) { return cbios; }

/* GLOS leaves the PC's USB controllers to the BIOS when C: is the BIOS's disk and the BIOS doesn't say that the
   disk is something other than a USB one: its calls for a USB stick stop the moment GLOS takes the controller
   the stick is on (kernel/drv/uhci.c). */
int vdos_usb_bios(void)
{
    if (ready && !mounted)
        kprintf("GLOS-WARN native: USB asked about before C: was mounted\n");
    return cbios && vm.bi->boot_if != BI_IF_ATA && vm.bi->boot_if != BI_IF_OTHER;
}

/* ---- the drives

   A volume: where it is (a disk GLOS's IDE driver has, else one of the BIOS's by its calls; its first sector
   there) and the file system on it. The volume GLOS started from is the first, kept here; the others the loader
   lettered (bootinfo's vols: stage 3) are made as they are mounted. */
struct xdisk;

struct nvol {
    struct fsv_vol v;
    struct xdisk *x;                            /* a disk that comes and goes (vdos_disk_attach): its callbacks */
    struct ata_dev *dev;                        /* 0: the BIOS's calls */
    struct bi_disk *bd;                         /* the BIOS's disk (its number, its geometry) */
    unsigned long base;
    /* a floppy drive's (removable): its geometry the disk's own (its boot sector's), the disk in it mounted when
       the drive is used and again when the BIOS says it changed */
    int removable, mounted, line;               /* line: 1 the drive has a change line, 0 not, -1 not asked */
    u32 used_at, failed_at;
    u32 slow_at;                                /* (rw_here) the first of its disk's resets in this minute, 0 none */
    unsigned resets_seen, slow_from;            /* ... the resets counted so far, and before that minute's first */
    struct bi_disk geo;
    struct kmutex mx;                           /* its fsv calls, one thread's at a time (N6a: the system VM's,
                                                   the native machines', DISK's) */
    u32 reads, writes, errors;                  /* (2.38, DRIVES) its sectors asked of its device (c_read, c_write) */
    u64 rd_sec, wr_sec;
};

static void nv_lock(void *ctx) { kmutex_lock(&((struct nvol *)ctx)->mx); }
static void nv_unlock(void *ctx) { kmutex_unlock(&((struct nvol *)ctx)->mx); }

static struct nvol own;
static struct nvol *flop[2];                    /* A:, B: */

/* Whether the disk in a floppy drive may have changed since it was last used: the BIOS's change line (INT 13h
   16h); a drive without one, after two seconds unused (DOS's rule). */
static int flop_changed(struct nvol *n)
{
    struct rmregs r;
    int e;

    if (n->line < 0) {                          /* (asked once: 15h's type, 2 a drive that has the line) */
        memset(&r, 0, sizeof r);
        r.eax = 0x1500, r.edx = n->geo.dl;
        n->line = bios13(&r) == 0 && ((r.eax >> 8) & 0xFF) == 2;
    }
    if (!n->line)
        return timer_ticks() - n->used_at > 2048;
    memset(&r, 0, sizeof r);
    r.eax = 0x1600, r.edx = n->geo.dl;
    e = bios13(&r);
    return e != 0;                              /* (06h: changed; 80h: no disk, not ready) */
}

/* (through the disk cache, which a program's own INT 13h on the same disk goes through too) */
static int xd_read(struct xdisk *x, unsigned long lba, unsigned char *buf, unsigned count);
static int xd_write(struct xdisk *x, unsigned long lba, const unsigned char *buf, unsigned count);

/* A fixed volume's sectors, on the thread that asks: GLOS's IDE driver (through the disk cache), or the BIOS's
   calls (the VM thread's alone). Nonzero: an error. */
static int rw_here(struct nvol *n, int write, unsigned long lba, unsigned char *buf, unsigned count)
{
    static u32 said, late_said, late_seen;
    int r;

    if (!n->dev)
        return bios_rw(n->bd, write, (u32)(n->base + lba), buf, count) != 0;
    r = write ? cache_kwrite(n->bd ? n->bd->dl : 0x80, n->dev, (u32)(n->base + lba), count, buf)
              : cache_kread(n->bd ? n->bd->dl : 0x80, n->dev, (u32)(n->base + lba), count, buf);
    if (n->dev->drq_late != late_seen && late_said < 4) {      /* (#38: DRQ after BSY, waited for, the first few
                                                   times: the 486's Quantum, whose refused blocks sent C: to the BIOS) */
        late_said++;
        late_seen = n->dev->drq_late;
        kprintf("GLOS-NATIVE ide-late-drq n=%u worst=%lums lba=%u count=%u %s\n", n->dev->drq_late,
                (unsigned long)n->dev->drq_late_ms, (u32)(n->base + lba), count, write ? "write" : "read");
    }
    if (r && said < 8) {                        /* (what the drive said, the first few times: bench H's VIA SATA
                                                   in native mode reads its sector 0 but fails a mount's reads) */
        said++;
        u32 at, lc = cache_last_cmd(&at);

        kprintf("GLOS-NATIVE ide-%s failed lba=%u n=%u r=%d status=%02x err=%02x chan=%x\n", write ? "write" : "read",
                (u32)(n->base + lba), count, r, n->dev->status, n->dev->err, n->dev->ch ? n->dev->ch->base : 0u);
        /* (who else had the drive: the last command the cache's port watch saw, made by the cache's own BIOS call
           (inside) or not, and how long ago; the channels' hold; the cache inside the BIOS now. The 486's Quantum,
           2026-12-02: DRQ set at a command's start, status 58h, with no command of GLOS's unfinished) */
        kprintf("GLOS-NATIVE ide-who last=%02x inside=%u ago=%ums hold=%u mine=%u cache_busy=%d vm=%d drq_left=%u "
                "drq_status=%02x after=%02x\n", lc & 0xFF, (lc >> 8) & 1, lc ? (timer_ticks() - at) * 1000u / 1024u
                : 0u, ide_hold_depth() & 0xFFFF, ide_hold_depth() >> 31, cache_busy(), current == vm.thread,
                n->dev->drq_left, n->dev->drq_status, n->dev->drq_cmd);
    }
    /* Slow: commands that time out again and again (each ten seconds, then a reset and the sectors a sector a
       block), though the BIOS's own calls on the same disk are quick: the P3's ALi M5229 and Maxtor 6L020J1,
       whose writes under GLOS's driver took minutes for a DOS program's few files (2026-12-05). The third reset
       within a minute on a disk hands its volume to the BIOS's calls, as a failure does below, for the rest of this
       start: a drive sick now, not three timeouts a day apart on a PC up for days (ROSS's review). */
    if (!r && n->bd && n->dev->resets != n->resets_seen) {
        u32 now = timer_ticks();
        if (!n->slow_at || now - n->slow_at > 60 * 1024)    /* (a new minute: this reset its first) */
            n->slow_at = now | 1, n->slow_from = n->resets_seen;
        n->resets_seen = n->dev->resets;
    }
    if (!r && n->bd && n->dev->resets - n->slow_from >= 3) {
        kprintf("GLOS-NATIVE ide-slow disk=%02x resets=%u: the BIOS's calls from now on\n", (u32)n->bd->dl,
                n->dev->resets);
        n->dev = 0;
        return 0;
    }
    /* Still failing after the driver's own reset and retry (ata.c's transfer): the volume is the BIOS's calls from
       now on, as a mount that fails is (mount_c), and this call is made again through them where it may be (the
       VM thread's: the BIOS). The P3's Maxtor, 2026-12-02: every write timed out, the drive busy, and with no way
       round it the volume's files hung and one was left cut short. */
    if (r && n->bd) {
        kprintf("GLOS-NATIVE ide-gives-up disk=%02x base=%u resets=%u: the BIOS's calls from now on\n",
                (u32)n->bd->dl, (u32)n->base, n->dev->resets);
        n->dev = 0;
        if (current == vm.thread)
            r = bios_rw(n->bd, write, (u32)(n->base + lba), buf, count);
    }
    return r != 0;
}

/* ... for a native machine's thread (N6a): GLOS's IDE driver from that thread while the disk cache traps every
   INT 13h (the BIOS's own calls on a hard disk then hold the channels: cache.c, ide_hold); else, and for a BIOS's
   disk, the work posted to the VM thread, which may do it inside a call of its own while it waits for the
   volume's lock (inline_ok: this thread may hold it). */
struct offvm {
    struct vm_work w;
    struct nvol *n;
    int write;
    unsigned long lba;
    unsigned char *buf;
    unsigned count;
    int r;
};
static struct waitq offvm_q = WAITQ("system vm");

static int offvm_fn(struct vm_work *w, struct trapframe *tf)
{
    struct offvm *o = (struct offvm *)w;

    (void)tf;
    if (o->write && o->n->removable && flop_changed(o->n)) {   /* (a machine's write meant for the disk taken out:
                                                   not onto another, as c_write's: N6g.2) */
        o->n->mounted = 0;
        o->r = 1;
        return 0;
    }
    o->r = rw_here(o->n, o->write, o->lba, o->buf, o->count);
    return 0;
}

static void offvm_done(void) { thread_wake(&offvm_q); }

/* (N6g.2) fn(arg) on the system VM's thread, and its answer: at once if this is that thread; else posted and waited
   for, as rw_off_vm's sectors are. inline_ok: it may run inside a call that thread is in, while the call waits for
   a lock (a native machine's ATAPI packet: the call may be waiting for cdrom.c's lock, which the poster holds); 0:
   only where the VM's own code runs (a floppy's media: never inside the system VM's own look at the same drive). */
struct onvm {
    struct vm_work w;
    int (*fn)(void *arg);
    void *arg;
    int r;
};

static int onvm_fn(struct vm_work *w, struct trapframe *tf)
{
    struct onvm *o = (struct onvm *)w;

    (void)tf;
    o->r = o->fn(o->arg);
    return 0;
}

static int on_vm(int (*fn)(void *arg), void *arg, int inline_ok)
{
    struct onvm o;

    if (!vm.thread || current == vm.thread)
        return fn(arg);
    memset(&o, 0, sizeof o);
    o.fn = fn, o.arg = arg;
    o.w.fn = onvm_fn;
    o.w.done = offvm_done;
    o.w.patience = 64;
    o.w.inline_ok = (u8)inline_ok;
    while (vm_post(&o.w) != 0)                  /* (another's work first) */
        thread_sleep_until(timer_ticks() + 2);
    while (o.w.state != VW_DONE)
        thread_wait(&offvm_q, timer_ticks() + 256);
    return o.r;
}

int vdos_on_vm(int (*fn)(void *arg), void *arg) { return on_vm(fn, arg, 1); }

static int rw_off_vm(struct nvol *n, int write, unsigned long lba, unsigned char *buf, unsigned count)
{
    struct offvm o;

    if (n->dev && cache_trapping())
        return rw_here(n, write, lba, buf, count);
    memset(&o, 0, sizeof o);
    o.n = n, o.write = write, o.lba = lba, o.buf = buf, o.count = count;
    o.w.fn = offvm_fn;
    o.w.done = offvm_done;
    o.w.patience = 64;
    o.w.inline_ok = 1;
    while (vm_post(&o.w) != 0)                  /* (another's work first) */
        thread_sleep_until(timer_ticks() + 2);
    while (o.w.state != VW_DONE)
        thread_wait(&offvm_q, timer_ticks() + 256);
    return o.r;
}

/* (2.38) DRIVES' counters: a volume's calls to its device and their sectors, every caller's (DOS's, GLOS's own). */
static int counted(struct nvol *n, int write, unsigned count, int r)
{
    if (write)
        n->writes++, n->wr_sec += count;
    else
        n->reads++, n->rd_sec += count;
    if (r)
        n->errors++;
    return r;
}

static int c_read1(void *ctx, unsigned long lba, unsigned char *buf, unsigned count)
{
    struct nvol *n = ctx;

    if (n->x)
        return xd_read(n->x, n->base + lba, buf, count);
    if (current != vm.thread)
        return rw_off_vm(n, 0, lba, buf, count);
    vd_window();
    if (given_up)
        return 1;                               /* (a kill: the call is being given up) */
    return rw_here(n, 0, lba, buf, count);
}

static int c_read(void *ctx, unsigned long lba, unsigned char *buf, unsigned count)
{
    return counted(ctx, 0, count, c_read1(ctx, lba, buf, count));
}

static int c_write1(void *ctx, unsigned long lba, const unsigned char *buf, unsigned count)
{
    struct nvol *n = ctx;

    if (n->x)
        return xd_write(n->x, n->base + lba, buf, count);
    if (current != vm.thread)
        return rw_off_vm(n, 1, lba, (unsigned char *)buf, count);
    vd_window();
    if (given_up)
        return 1;
    if (n->removable && flop_changed(n)) {      /* (what was meant for the disk taken out: not onto another) */
        n->mounted = 0;
        return 1;
    }
    return rw_here(n, 1, lba, (unsigned char *)buf, count);
}

static int c_write(void *ctx, unsigned long lba, const unsigned char *buf, unsigned count)
{
    return counted(ctx, 1, count, c_write1(ctx, lba, buf, count));
}

static unsigned long c_now(void *ctx)
{
    struct dos_date d;
    struct dos_time t;
    u32 local = local_now();

    (void)ctx;
    if (local < 315532800u)
        return 0;
    dos_from_seconds(local - 315532800u, &d, &t);
    return (unsigned long)dos_pack_date(&d) << 16 | dos_pack_time(&t);
}

/* fsv_mount for n, its lock n's own. */
static int nv_mount(struct nvol *n)
{
    struct fsv_lock lk;

    lk.lock = nv_lock, lk.unlock = nv_unlock, lk.ctx = n;
    return fsv_mount(&n->v, c_read, c_write, c_now, n, 437, &lk);
}

static int fat_first(const unsigned char *s);

static void cd_entry_points(unsigned seg);     /* (below the ARPLs' table) */
static void ems_entry(void);
static void card_entry(void);
static void set_vec(u32 n, u32 v);

/* GLOS's own DOS asks which disc is in CD drive `drive` (dos21.h: cdmedia; N4's CD-ROM): cdrom.c's volume. */
static signed char cd_letter[4] = { -1, -1, -1, -1 };

/* (N6g.2) The system VM's MSCDEX: its memory (the first MB and the HMA's wrap, as the VM addresses it). */
static u8 *vd_cd_at(void *ctx, u32 lin, u32 n)
{
    (void)ctx;
    return lin + n <= 0x110000u && lin + n >= lin ? vm_ptr(lin) : 0;
}

static struct mscdex_vm vd_cd = { vd_cd_at, 0, 0, 0 };

static struct iso_vol *vd_cdmedia(void *ctx, int drive, unsigned *err)
{
    int k;

    (void)ctx;
    for (k = 0; k < 4; k++)
        if (cd_letter[k] == drive)
            return cdrom_media(k, err);
    *err = 0x0F;
    return 0;
}

/* GLOS's own DOS asks which volume is in floppy drive `drive` now (dos21.h: media): the one mounted while the
   disk hasn't changed, or while files are open on it (DOS's "invalid disk change": they stay that disk's); else
   the disk there now, mounted afresh, its geometry its boot sector's. 15h: no disk, or none that is a FAT
   volume. */
static struct fsv_vol *xd_media(int drive, unsigned *err);
static struct fsv_vol *xd_here(int drive);

static struct fsv_vol *vd_media(void *ctx, int drive, unsigned *err)
{
    struct nvol *n = drive >= 0 && drive < 2 ? flop[drive] : 0;

    if (drive >= 2)
        return xd_media(drive, err);            /* (a disk that comes and goes: a USB stick's volume) */
    static unsigned char bs[512];
    int i, open = 0;

    (void)ctx;
    *err = 0x0F;
    if (!n)
        return 0;
    *err = 0x15;
    if (n->mounted && !flop_changed(n)) {
        n->used_at = timer_ticks();
        return &n->v;
    }
    if (n->mounted) {
        for (i = 0; i < FSV_NODES; i++)
            open |= n->v.node[i].refs != 0;
        if (open) {
            n->used_at = timer_ticks();
            return &n->v;
        }
    }
    if (!n->mounted && n->failed_at && timer_ticks() - n->failed_at < 2048 && flop_changed(n))
        return 0;                               /* (still no disk: no new wait for one) */
    n->mounted = 0;
    n->geo.heads = n->geo.spt = 1;              /* (sector 0 is the first of track 0, whatever the disk) */
    if (bios_rw(&n->geo, 0, 0, bs, 1) != 0 || !fat_first(bs) || !bs[0x18] || !bs[0x1A]) {
        n->failed_at = timer_ticks() | 1;
        return 0;
    }
    n->geo.spt = bs[0x18] | (u32)bs[0x19] << 8;
    n->geo.heads = bs[0x1A] | (u32)bs[0x1B] << 8;
    if (nv_mount(n) != 0) {
        n->failed_at = timer_ticks() | 1;
        return 0;
    }
    kprintf("GLOS-NATIVE step=floppy %c: mounted spt=%u heads=%u line=%d\n", 'A' + drive, n->geo.spt, n->geo.heads, n->line);
    n->mounted = 1, n->failed_at = 0, n->used_at = timer_ticks();
    return &n->v;
}

/* (N6g.2) A native machine's media: a floppy's through the system VM's thread (the BIOS's calls), never inside one
   of its own calls (vd_media's look at the same drive under way there); a USB disk's volume at once while the
   disk is there (its letters change with interrupts off), else through that thread too (xd_sweep frees them). */
struct mmedia {
    int drive;
    unsigned err;
    struct fsv_vol *v;
};

static int mmedia_fn(void *arg)
{
    struct mmedia *q = arg;

    q->v = vd_media(0, q->drive, &q->err);
    return 0;
}

static struct fsv_vol *m_media(void *ctx, int drive, unsigned *err)
{
    struct mmedia q;

    (void)ctx;
    if (drive >= 2) {
        struct fsv_vol *v;
        u32 f = irq_save();

        v = xd_here(drive);
        irq_restore(f);
        if (v)
            return v;
    }
    q.drive = drive, q.err = 0x0F, q.v = 0;
    on_vm(mmedia_fn, &q, 0);
    *err = q.err;
    return q.v;
}

static int is_fat(unsigned t)
{
    return t == 0x01 || t == 0x04 || t == 0x06 || t == 0x0B || t == 0x0C || t == 0x0E;
}

/* A FAT volume's first sector, by its figures (512 bytes a sector, sectors a cluster a power of two, one or two
   FATs, a media byte), not a partition table's: a disk with no table, and a USB stick a BIOS starts as a floppy
   (its "disk" is then the stick's partition). */
static int fat_first(const unsigned char *s)
{
    return s[510] == 0x55 && s[511] == 0xAA && (s[0] == 0xEB || s[0] == 0xE9) && s[11] == 0 && s[12] == 2 && s[13]
           && !(s[13] & (s[13] - 1)) && (s[16] == 1 || s[16] == 2) && s[21] >= 0xF0;
}

/* The disk GLOS started from (the BIOS's number of it and its geometry from the loader: bootinfo's boot_disk):
   the one IDE disk GLOS drives whose first sector is that disk's as the BIOS reads it, and whose size is its size
   (the size the BIOS's 48h gives, or up to a cylinder more, a BIOS's rounding; at least the size of 08h's geometry
   on a BIOS without 48h), by GLOS's IDE driver; none, or two alike, and the disk is read by the BIOS's calls (so
   is every disk with /BIOSDISK, the tests', and a disk of the floppies' numbers: a USB stick a BIOS starts as
   one). If the BIOS can't be asked: the ATA disk of its size, else the first. Then the volume: where the loader
   found it (bootinfo's boot_lba); without its word, the disk itself if its first sector is a FAT volume's, else
   its active FAT partition. */
static void mount_c(void)
{
    static unsigned char s[512], s0[512];
    struct bi_disk *bd = &vm.bi->boot_disk;
    int said = bd->bps == 512 && (bd->spt || (bd->flags & BI_DISK_PARAMS));    /* (the loader's word on it) */
    u32 dl = said ? bd->dl : 0x80;
    unsigned long want;
    struct ata_dev *d;
    int i, r = -1, hits = 0, asked, differ = 0, failed = 0, letter, needs_bios = 0;

    mounted = 1;
    if (said)
        bdsk = bd;
    for (i = 0; !bdsk && i < (int)vm.bi->n_disks; i++)
        if (vm.bi->disks[i].dl == dl && vm.bi->disks[i].bps == 512)
            bdsk = &vm.bi->disks[i];
    want = bdsk ? bdsk->sectors_lo : 0;
    /* The BIOS is asked first, and GLOS's IDE driver looks at the disks as it does beside a DOS: with no reset
       and no settings of its own (ATA_PROBE_OWN's). The BIOS goes on reading these disks: the one GLOS started
       from when it has no driver for it, any of them for DISK and for programs' INT 13h. After a reset a drive
       has lost what the BIOS set (the sectors a block of its READ MULTIPLE, its timing): 86Box's BIOS then read
       16 sectors of a longer call right and the rest wrong, and the owner's PCChips M925G gave a first sector
       that was none (2026-11-23). */
    asked = bios_rw(bdsk, 0, 0, s0, 1) == 0;
    ide_probe(0);
    for (i = 0; dl >= 0x80 && (d = ide_dev(i)) != 0; i++) {
        if (!d->present || d->atapi)
            continue;
        if (asked) {
            int size = d->sectors_hi || d->sectors_lo >= want;

            if (size && (bdsk->flags & BI_DISK_PARAMS) && !bdsk->sectors_hi)
                size = !d->sectors_hi && d->sectors_lo - want <= 255u * 63;
            if (size && !(vm.bi->flags & BI_F_BIOSDISK)) {
                if (ata_read(d, 0, 0, 1, s, 0) != 0)
                    failed++;
                else if (memcmp(s, s0, 512))
                    differ++;
                else
                    hits++, cdev = d;
            }
            continue;
        }
        if (want && d->sectors_lo == want) {
            cdev = d;
            break;
        }
        if (!cdev)
            cdev = d;
    }
    if (asked && hits != 1)
        cdev = 0, cbios = 1;
    /* (what was found, for a PC's log: the BIOS's sector's first bytes and its last two, the IDE disks that
       had the same sector, another, or none to give) */
    kprintf("GLOS-NATIVE step=c-disk dl=%02x chs=%u/%u/%u flags=%x asked=%d first=%02x%02x%02x sig=%02x%02x "
            "same=%d differ=%d failed=%d\n", dl, bdsk ? (u32)bdsk->cyls : 0, bdsk ? (u32)bdsk->heads : 0,
            bdsk ? (u32)bdsk->spt : 0, bdsk ? (u32)bdsk->flags : 0, asked, s0[0], s0[1], s0[2], s0[510], s0[511],
            hits, differ, failed);
    for (;;) {
        if (cbios) {
            memcpy(s, s0, 512);
            r = 0;
        } else if (cdev) {
            r = ata_read(cdev, 0, 0, 1, s, 0);
        }
        if (r == 0) {
            r = -1;
            cbase = 0;
            if (said)                           /* (the loader's volume: the partition GLOS started from, active
                                                   or not) */
                cbase = vm.bi->boot_lba;
            else if (!fat_first(s) && s[510] == 0x55 && s[511] == 0xAA)
                for (i = 0; i < 4; i++)
                    if ((s[446 + i * 16] & 0x80) && is_fat(s[446 + i * 16 + 4])) {
                        cbase = (unsigned long)s[446 + i * 16 + 8] | (unsigned long)s[446 + i * 16 + 9] << 8
                                | (unsigned long)s[446 + i * 16 + 10] << 16
                                | (unsigned long)s[446 + i * 16 + 11] << 24;
                        break;
                    }
            own.dev = cbios ? 0 : cdev;
            own.bd = bdsk;
            own.base = cbase;
            r = nv_mount(&own);
        }
        /* GLOS's own driver failed it, by a read or the mount (bench H's VIA SATA in native mode, 2026-12-01: the
           first sector read once, then I/O errors): the BIOS's calls again, which read it */
        if (r == 0 || cbios || !cdev || !bdsk || (!asked && bios_rw(bdsk, 0, 0, s0, 1) != 0))
            break;
        kprintf("GLOS-NATIVE step=c dl=%02x disk=%s mount=%d status=%02x err=%02x drq_left=%u drq_status=%02x "
                "after=%02x: by the BIOS's calls again\n", dl, cdev->model, r, cdev->status, cdev->err, cdev->drq_left,
                cdev->drq_status, cdev->drq_cmd);
        memset(&own, 0, sizeof own);
        cdev = 0, cbios = 1;
    }
    letter = vm.bi->boot_drive >= 1 && vm.bi->boot_drive <= DOS_DRIVES ? (int)vm.bi->boot_drive - 1 : 2;
    vd.vol[letter] = r == 0 ? &own.v : 0;
    vd.cds.valid = r == 0 ? 1u << letter : 0;
    kprintf("GLOS-NATIVE step=c dl=%02x disk=%s if=%u base=%u mount=%d drive=%c\n", dl,
            cbios ? "bios" : cdev ? cdev->model : "none", (u32)vm.bi->boot_if, (u32)cbase, r, 'A' + letter);
    /* The other volumes, by the letters the loader gave them (MS-DOS's order: kernel/disk/letters.c). A disk
       other than the one GLOS started from is GLOS's IDE driver's if exactly one of its disks, not yet another's,
       has the BIOS's first sector of it; else the BIOS's calls read it. A volume that doesn't mount (not
       formatted, not a FAT volume after all) has no drive. */
    for (i = 0; i < (int)vm.bi->n_vols && i < BI_VOLS; i++) {
        struct bi_vol *bv = &vm.bi->vols[i];
        struct bi_disk *bd = 0;
        struct ata_dev *dev = 0;
        struct nvol *n;
        int k, m;

        if ((bv->flags & BI_VOL_OWN) || bv->letter >= DOS_DRIVES || vd.vol[bv->letter])
            continue;
        if (bv->flags & BI_VOL_REMOVABLE) {     /* (a floppy drive: its disk looked at when it is used) */
            if (bv->letter > 1 || !(n = kmalloc(sizeof *n)))
                continue;
            memset(n, 0, sizeof *n);
            n->removable = 1, n->line = -1, n->bd = &n->geo;
            n->geo.dl = bv->dl, n->geo.bps = 512;
            flop[bv->letter] = n;
            vd.removable |= 1u << bv->letter;
            vd.cds.valid |= 1u << bv->letter;
            vd.media = vd_media;
            needs_bios = 1;
            kprintf("GLOS-NATIVE step=drive %c: dl=%02x removable\n", 'A' + (int)bv->letter, (u32)bv->dl);
            continue;
        }
        if (bdsk && bv->dl == bdsk->dl) {
            bd = bdsk, dev = cbios ? 0 : cdev;
        } else {
            for (k = 0; k < (int)vm.bi->n_disks; k++)
                if (vm.bi->disks[k].dl == bv->dl && vm.bi->disks[k].bps == 512)
                    bd = &vm.bi->disks[k];
            if (!bd || bios_rw(bd, 0, 0, s0, 1) != 0)
                continue;
            for (k = 0, hits = 0; !(vm.bi->flags & BI_F_BIOSDISK) && (d = ide_dev(k)) != 0; k++)
                if (d->present && !d->atapi && d != cdev && ata_read(d, 0, 0, 1, s, 0) == 0 && !memcmp(s, s0, 512))
                    hits++, dev = d;
            if (hits != 1)
                dev = 0;
        }
        if (!(n = kmalloc(sizeof *n)))
            break;
        memset(n, 0, sizeof *n);
        n->dev = dev, n->bd = bd, n->base = bv->start;
        m = nv_mount(n);
        kprintf("GLOS-NATIVE step=drive %c: dl=%02x disk=%s base=%u type=%02x mount=%d\n", 'A' + (int)bv->letter, (u32)bv->dl,
                dev ? dev->model : "bios", (u32)bv->start, (u32)bv->type, m);
        if (m != 0 && dev && bd) {              /* GLOS's own driver failed it (bench H's VIA SATA, native mode, 2026-12-01:
                                                   the first sector read once, then I/O errors): the BIOS's way again,
                                                   which reads it */
            memset(n, 0, sizeof *n);
            n->dev = dev = 0, n->bd = bd, n->base = bv->start;
            m = nv_mount(n);
            kprintf("GLOS-NATIVE step=drive %c: dl=%02x disk=bios base=%u type=%02x mount=%d (after GLOS's driver)\n",
                    'A' + (int)bv->letter, (u32)bv->dl, (u32)bv->start, (u32)bv->type, m);
        }
        if (m != 0)
            continue;                           /* (its memory stays: a few KB, once) */
        vd.vol[bv->letter] = &n->v;
        vd.cds.valid |= 1u << bv->letter;
        needs_bios |= !dev;
    }
    /* The CD-ROM drives (N4): letters after the last one the disks have, as MSCDEX gives them. */
    {
        int nc = cdrom_find(), k, top = 2;

        for (k = 0; k < DOS_DRIVES; k++)
            if (vd.vol[k] || (vd.removable >> k & 1))
                top = k;
        for (k = 0; k < nc && k < 4 && top + 1 + k < DOS_DRIVES; k++) {
            cd_letter[k] = (signed char)(top + 1 + k);
            vd.cdrives |= 1u << (top + 1 + k);
            vd.cds.valid |= 1u << (top + 1 + k);
            kprintf("GLOS-NATIVE step=drive %c: cdrom %d\n", 'A' + top + 1 + k, k);
        }
        {                                       /* (MSCDEX's driver header, mscdex.c: now, while nothing runs, for
                                                   the images mounted later too) */
            unsigned seg, largest;
            vd.cdmedia = vd_cdmedia;
            (void)largest;
            if (sys_alloc_high(2, &seg) == 0) {
                int k2, first = -1, units = 0;

                for (k2 = 0; k2 < 4; k2++)
                    if (cd_letter[k2] >= 0 && (units++, first < 0 || cd_letter[k2] < first))
                        first = cd_letter[k2];
                mscdex_units(cd_letter);
                mscdex_setup(&vd_cd, seg);
                kprintf("GLOS-MSCDEX units=%d first=%c header=%04x:0000\n", units, first >= 0 ? 'A' + first : '-', seg);
                cd_entry_points(seg);
            }
        }
        card_entry();                           /* ([display] card's BIOS: pcicard.c; before EMS's window, so the
                                                   card's ROM image at C0000h keeps EMS off its pages) */
        ems_entry();                            /* (EMS: emsvm.c) */
    }
    if (!cbios && !needs_bios && xseg) {        /* (GLOS's own driver for all: the BIOS's calls' block back to DOS) */
        dos_mem_free(&vd.mcb, xseg);
        xseg = 0;
    }
}

/* ---- the machine */

/* A program's CON output, a character at a time where a DOS's console driver would make INT 29h: the agent's
   hook there first (a console job's window has it, and nothing else; a job whose output is kept has it too), then
   the screen, as the BIOS's teletype writes it. */
static void vd_out(void *ctx, const char *s, unsigned n)
{
    struct trapframe f;
    u32 fl = irq_save();                        /* (the agent's and the console's own state: interrupts off, as in
                                                   every trap's path; the call's work runs with them on) */

    (void)ctx;
    for (; n; n--, s++) {
        f.eax = (u8)*s;
        if (!agent_vm_int29(&f))
            vcon_tty(s, 1);
    }
    irq_restore(fl);
}

static unsigned long vd_now(void *ctx)
{
    u32 local = local_now();

    (void)ctx;
    return local > 315532800u ? local - 315532800u : 0;
}

static unsigned long vd_now_h(void *ctx, unsigned *hundredths)        /* (2026-12-18: INT 21h 2Ch's DL) */
{
    u32 h, local = clock_local_h(&h);

    (void)ctx;
    *hundredths = h;
    return local > 315532800u ? local - 315532800u : 0;
}

/* A key the BIOS's INT 09h has put in its buffer (the VM's keyboard: the PC's, lcon's and the shell's typing, glos
   type's) into GLOS's DOS's ring when it is empty, one at a time, as DOS takes them through INT 16h: so a program
   that reads a line through DOS and then a key through INT 16h finds that key still in the BIOS's buffer. For a
   call that looks for Ctrl-C without input, only Ctrl-C is taken (DOS_FILL_CTRLC); for the rest, nothing. */
static void vd_fill1(int input);

static void vd_fill(void *ctx, int input)
{
    u32 f = irq_save();

    (void)ctx;
    vd_fill1(input);
    irq_restore(f);
}

static void vd_fill1(int input)
{
    u32 head = vm_rd16(0x41A), tail = vm_rd16(0x41C), start = vm_rd16(0x480), end = vm_rd16(0x482), key;

    if (input == DOS_FILL_NONE || head == tail || dos_key_peek(&vd) >= 0)
        return;
    if (start < 0x1E || end > 0x100 || start >= end)
        start = 0x1E, end = 0x3E;
    key = vm_rd16(0x400 + head);
    if (input == DOS_FILL_CTRLC && (key & 0xFF) != 0x03)
        return;
    dos_key_push(&vd, key);
    head += 2;
    if (head >= end)
        head = start;
    vm_wr16(0x41A, head);
}

/* The segment behind a parent's PSP:2Ch for an EXEC that inherits it (dos21.c): the DPMI client's own while its
   selector is there (host.c puts it there at the client's start and back at its end). A native machine's too
   (ndm.c): its thread's context is the loaded one when its DOS runs. */
unsigned vd_env_seg_of(void *ctx, unsigned psp, unsigned at_2ch)
{
    (void)ctx;
    if (dctx && dctx->psp == psp && at_2ch == dctx->env_sel && dctx->env_seg)
        return dctx->env_seg;
    return at_2ch;
}

static int vd_wait(void *ctx)
{
    vd_fill(ctx, DOS_FILL_ANY);
    return dos_key_peek(&vd) >= 0 ? 0 : -1;     /* (none yet: the call comes back to its INT, no waiting in a trap) */
}

/* DOS's bytes for the vectors (the layout's misc + 4 on): ARPLs for INT 21h, 20h, 29h and 23h (DOS's own Ctrl-C
   handler), one a program's INT 23h returns to, and an IRET that ends INT 2Fh's chain. */
enum { V21, V20, V29, V23, VC23, V33, V74, V74R, V09, VCDS, VCDI, V67, NV };  /* (V33: GLOS's INT 33h, the
                                                           mouse: vmouse.c; V74 its IRQ 12, V74R where the program's
                                                           mouse routine returns to; V09 the keyboard's layout,
                                                           vkeyb.c; VCDS, VCDI the CD driver's strategy and interrupt
                                                           routines, called far, in its header's block: mscdex.c;
                                                           V67 INT 67h, EMS, in the EMM's block: emsvm.c. NV 12 is
                                                           the most DOS_MISC's 20h bytes hold) */
static u32 old09;                               /* the BIOS's INT 09h, which V09 chains to */
static u32 arpl[NV];                            /* (seg << 16 | off) */

/* The CD driver's strategy and interrupt routines (MSCDEX's header, mscdex.c): ARPLs in the header's own block,
   where a program that calls the driver itself finds them (its header's offsets). mount_c's, after vdos_init. */
static void cd_entry_points(unsigned seg)
{
    arpl[VCDS] = (u32)seg << 16 | 0x16;
    arpl[VCDI] = (u32)seg << 16 | 0x18;
}

/* (2026-12-24, DOS-Ports' Car & Driver under GLOS: MEM /D showed the loader's freed 95 KB at 02C9h cut off from the
   big block by MSCDEX's header (2 paragraphs, 1A83h) and EMS's (3, 1A86h), allocated first fit while the loader still
   filled 02C9h-1A83h: every program loaded at 1A8Ah, 95 KB higher than it could) DOS's own small blocks made at the
   mount, last fit: at the top of conventional memory, beside DOS's tables (dos21.c), the hole the loader leaves
   joining the program's block. 0, or -1 with no room. */
static int sys_alloc_high(unsigned paras, unsigned *seg)
{
    unsigned largest;
    int r;
    dos_mem_strategy(&vd.mcb, 0x02);
    r = dos_mem_alloc(&vd.mcb, paras, 8, seg, &largest);
    dos_mem_strategy(&vd.mcb, 0x00);
    return r;
}

/* EMS's (emsvm.c): INT 67h at an ARPL in a block whose segment holds an EMM's device header, EMMXXXX0 at 0Ah, as
   programs look for one there; and DOS's device name. mount_c's, after vdos_init. */
static void card_entry(void)
{
    unsigned seg, largest;
    if (!pcicard_named() || dos_mem_alloc(&vd.mcb, 0x100, 8, &seg, &largest) != 0)
        return;
    pcicard_start(seg, 4096);                   /* (its start's stack: 4 KB of DOS's memory, given back after) */
    dos_mem_free(&vd.mcb, seg);
}

static void ems_entry(void)
{
    unsigned seg, largest;
    u32 h;

    (void)largest;
    if (ems_vm_init() != 0 || sys_alloc_high(3, &seg) != 0)
        return;
    h = (u32)seg << 4;
    vm_wr16(h, 0xFFFF), vm_wr16(h + 2, 0xFFFF);
    vm_wr16(h + 4, 0xC000);                     /* (a character device, IOCTL) */
    vm_wr16(h + 6, 0x12), vm_wr16(h + 8, 0x12); /* (its strategy and interrupt: a RETF; nothing calls them) */
    memcpy(vm_ptr(h + 10), "EMMXXXX0", 8);
    vm_wr8(h + 0x12, 0xCB);
    vm_wr8(h + 0x14, 0x63), vm_wr8(h + 0x15, 0xC0);
    arpl[V67] = (u32)seg << 16 | 0x14;
    set_vec(0x67, arpl[V67]);
    vd.emm_dev = 1;
}

/* ---- interrupts during a call

   A DOS under GLOS does a call's work in the VM, as any program's code: interrupts on, the PC's own taken by
   their handlers there, other threads given their turns by the scheduler. GLOS's own DOS does that work in the
   kernel, in a trap's path, where interrupts are off: the clock stood still for a call's length, no other thread
   ran but at the disk's waits, and a timer's tick that came stayed unacknowledged (the line with it) until the
   VM was back in its own code, which for an app's calls, one after another, is hardly ever. An app's first thread
   got 7 to 14 of 27 alarms on the 486 while two others wrote files (thr's `interrupts`; 22 under a DOS). So:

   - a call's work runs with interrupts on (vdos_int: sti to cli; the IDE driver's waits take no moment of their
     own then, ide_patient); what it calls that keeps its own state by having them off turns them off for
     itself (the console's output and keys, the BIOS's disk calls, the windows below);
   - an interrupt of the VM's that waits is taken, as DOS takes it, when a call begins, at each sector read or
     written and at each turn of a disk wait (ide_wait_hook): three bytes of code among DOS's tables (STI, NOP,
     RETF) run in the VM, a nested real-mode call, on the DPMI host's stack where a client runs, else on the
     caller's own a little below its top. A program's handler that calls DOS from there, InDOS set or not, is
     refused (vdos_int): DOS is not entered twice. */
static u32 gone_at, gone_if;                    /* a call that went back to wait for a key (not through an ARPL):
                                                   where its INT is (+ 1), and its caller's interrupt flag */
static u32 dirty_at[DOS_DRIVES];                /* each drive's volume: when it was first seen to have something
                                                   unwritten (0: nothing) */
static struct trapframe *call_tf;               /* the caller's frame while a call is at work */

static int flush_due(int now);
static u32 win;                                 /* the three bytes (seg << 16 | off) */
static u8 in_window;
static u32 reentered;
/* A kill while the window is open (N7, 2026-11-29: an app's tick handler that never returns, taken in an app's DOS
   call's window: the kill's 4Ch there was refused for ever and the PC hung): v86.c's kill ends the window's nested
   call (rm_nest_end at win_depth) instead of killing into it; the call in progress is then given up: no window
   opens again, every sector read or written fails, the call not yet begun isn't made, and it comes back as an
   error (AX 05h, CF) with its own ends tied (InDOS, the disk's patience, call_tf, the interrupt flag), so that the
   kill lands at the program's own frame. A write cut short is the risk DOS's own kill runs too. */
static int win_depth;                           /* rm_nesting() as the window's rm_call is made (0: no window) */

int vdos_window_depth(void)
{
    return in_window ? win_depth + 1 : 0;       /* (the window's own call's depth, rm_nest_end's d: a DOS call made
                                                   at the top, a session's, has its window at 1, not 0) */
}

/* A disk wait's sleep to the next tick, where the VM's thread sleeps for anything (vm.waitq): an interrupt of
   the PC's wakes it there at once and ahead of other threads (vm_kick), so the wait's next look takes that
   interrupt (the window) before an app's thread has its own of the same tick. An app's timer handler that
   reads the BIOS's count of ticks (DJGPP's, for its signals) found it one behind otherwise, whenever the app's
   thread was the one running when the tick came: half an app's timer signals lost while its other threads
   were in DOS (thr's `interrupts` case natively, on the 486 and the bf6: 8 to 14 of 27; 22 under FreeDOS, whose
   code in the VM is woken so). */
static void vd_nap(void)
{
    u32 now = timer_ticks();

    thread_wait(&vm.waitq, now + 1 ? now + 1 : 1);
}

static void vd_window(void)
{
    struct rmregs r;
    u32 f;

    if (current != vm.thread || !call_tf || in_window || given_up || !vpic_pending(&vm.pic))
        return;
    memset(&r, 0, sizeof r);
    if (!dctx) {
        u32 sp = call_tf->esp & 0xFFFF;

        if (sp < 0x180)
            return;
        r.ss = (u16)call_tf->ss, r.sp = (u16)(sp - 0x40);
    }
    r.cs = (u16)(win >> 16), r.ip = (u16)win;
    r.flags = 2;
    f = irq_save();
    win_depth = rm_nesting();
    in_window = 1;
    rm_call(0, &r, RM_FAR, 0, 0, 0);
    in_window = 0;
    win_depth = 0;
    if (vm.kill_req)                            /* (the kill ended the window: the call is given up) */
        given_up = 1;
    irq_restore(f);
}
static struct dos_regs86 c23;                   /* the call Ctrl-C stopped: its registers, where its INT was (a */
static u32 c23_sp, c23_at;                      /* call made again may wait), whether it came through the vector */
static int c23_via;

static void set_vec(u32 n, u32 v)
{
    vm_wr16(n * 4, v & 0xFFFF);
    vm_wr16(n * 4 + 2, v >> 16);
}

static u32 vec(u32 n) { return (u32)vm_rd16(n * 4 + 2) << 16 | vm_rd16(n * 4); }

int vdos_init(struct bootinfo *bi)
{
    unsigned psp = bi->int2f_entry >> 16;
    unsigned top = vm_rd16((u32)psp * 16 + 2), low_top = vm_rd16(0x413) * 64u;
    unsigned long a;
    u8 *mem = vm_ptr(0);
    int i;

    dos_files_guard = kguard;                   /* (5Ch's regions: one table for every machine, N6a) */
    dos_changed = watch_dos_change;             /* (N6g.6b: GLOS's DOS's changes to the watches, FS_WATCH) */

    if (!vdm && !(vdm = kmalloc(sizeof *vdm))) {
        kprintf("GLOS-WARN native: no memory for GLOS's DOS (%u bytes)\n", (u32)sizeof *vdm);
        kprintf("GLOS-NATIVE step=dos error psp=%04x top=%04x low_top=%04x\n", psp, top, low_top);
        return -1;
    }
    memset(vdm, 0, sizeof *vdm);                /* (as the static one's zeros were) */
    /* (its memory: all V86 code reaches, 1 MB and the HMA, not the conventional top alone. 2026-12-24, DOS-Ports'
       [memory] stub_page = auto: the stub in its page at C800h, every EXEC's path read there as zeros, past the
       conventional top, and every agent job "cannot-run" (code 3). A program's buffer in upper memory or video
       memory is DOS's to use as well, as any DOS's; the arena still ends at the conventional top, low_top) */
    if (dos_m_init_vm(&vd, mem, 0x110000ul, psp, top, low_top, 0,
                      bi->boot_drive >= 1 && bi->boot_drive <= DOS_DRIVES ? (int)bi->boot_drive - 1 : 2, 437, X_PARAS,
                      &xseg) != 0) {
        kprintf("GLOS-NATIVE step=dos error psp=%04x top=%04x low_top=%04x\n", psp, top, low_top);
        return -1;
    }
    {                                           /* the sectors' buffer: the larger side of a 64 KB boundary in it */
        u32 lin = ((u32)xseg << 4) + X_HEAD, end = ((u32)xseg + X_PARAS) << 4, edge = (lin + 0xFFFF) & ~0xFFFFu;

        if (edge > lin && edge < end) {
            if (edge - lin >= end - edge)
                end = edge;
            else
                lin = edge;
        }
        xdata = lin, xrun = (end - lin) / 512;
    }
    vd.out = vd_out, vd.now = vd_now, vd.now_h = vd_now_h, vd.wait = vd_wait, vd.fill = vd_fill, vd.env_seg_of = vd_env_seg_of;
    vd.print = lpt_print_psp;                   /* (2026-12-11: PRN, LPT1-3 to the ports' printers; each program
                                                   of the system VM's printing its own, GLOS's review) */
    vd.print_end = lpt_print_end_psp;
    vd.boot_drive = bi->boot_drive >= 1 && bi->boot_drive <= DOS_DRIVES ? bi->boot_drive : 3;
    bi->indos = vd.lay.sda + 1;
    bi->sda = vd.lay.sda;
    bi->lol = vd.lay.lol;
    a = vd.lay.misc + 4;
    for (i = 0; i < NV; i++) {
        mem[a + 2 * i] = 0x63, mem[a + 2 * i + 1] = 0xC0;
        arpl[i] = (u32)(a >> 4) << 16 | (u32)((a & 0xF) + 2 * i);
    }
    mem[a + 2 * NV] = 0xCF;                     /* (IRET) */
    /* the window: STI, NOP, RETF, after the IRET (it was at misc + 10h, a fixed place the ARPLs grew into: with
       INT 33h's the IRET that ends INT 2Fh's chain became its STI, with INT 74h's that ARPL did; 2026-11-25) */
    a = vd.lay.misc + 4 + 2 * NV + 1;
    mem[a] = 0xFB, mem[a + 1] = 0x90, mem[a + 2] = 0xCB;
    win = (u32)(a >> 4) << 16 | (u32)(a & 0xF);
    ide_wait_hook(vd_window, vd_nap);
    set_vec(0x21, arpl[V21]), set_vec(0x20, arpl[V20]), set_vec(0x29, arpl[V29]), set_vec(0x23, arpl[V23]);
    set_vec(0x33, arpl[V33]);                   /* (the mouse's: no CuteMouse; a driver loaded later takes it over) */
    set_vec(0x74, arpl[V74]);                   /* (its IRQ 12's, here as a driver sets it when it loads: a program's
                                                   reset changed it, and every session that used the mouse ended with
                                                   INT 74h not as it began, irq=74: N7, the census gate's Quake 2) */
    old09 = vec(0x09);
    set_vec(0x09, arpl[V09]);                   /* (the layout's, in front of the BIOS's handler: vkeyb.c) */
    set_vec(0x2F, arpl[V21] + 2 * NV);          /* (INT 2Fh's chain ends here: GLOS's int2f_hook answers before it) */
    if ((opens = kmalloc(OPENS * sizeof *opens)) != 0) {   /* (U7, 2.35: who holds each file open) */
        memset(opens, 0, OPENS * sizeof *opens);
        fsv_closed = file_closed;
        fsv_opened = file_opened;
    }
    ready = 1;
    kprintf("GLOS-NATIVE step=dos psp=%04x top=%04x tables=%05x sda=%05x lol=%05x\n", psp, top,
            (u32)(vd.lay.sda - 0x70 - 0x26), (u32)vd.lay.sda, (u32)vd.lay.lol);
    return 0;
}

int vdos_on(void) { return ready; }

/* (N6g.5) The system VM's current drive and folder ("C:\\TEST"), read from its DOS's own tables (GLOS's DOS,
   natively): no DOS call, so a session that asks DOS nothing (`ssh pc PROG`) can still start a machine where the
   system VM's program would have run. 0, or -1 (not native, or no room). */
int vdos_current_folder(char *out, u32 room)
{
    u32 f, d;
    int r = -1;

    if (!ready || room < 4)
        return -1;
    f = irq_save();
    d = vd.cds.current;
    if (d < DOS_DRIVES && strlen(vd.cds.cwd[d]) + 3 <= room) {
        out[0] = (char)('A' + d), out[1] = ':';
        strcpy(out + 2, vd.cds.cwd[d][0] ? vd.cds.cwd[d] : "\\");
        r = 0;
    }
    irq_restore(f);
    return r;
}
int vdos_drives_up(void) { return ready && drives_up; }

#define LO16(x, v) ((x) = ((x) & 0xFFFF0000u) | ((v) & 0xFFFF))

static void to_regs(const struct trapframe *tf, struct dos_regs86 *r, u32 ret)
{
    r->ax = tf->eax & 0xFFFF, r->bx = tf->ebx & 0xFFFF, r->cx = tf->ecx & 0xFFFF, r->dx = tf->edx & 0xFFFF;
    r->si = tf->esi & 0xFFFF, r->di = tf->edi & 0xFFFF, r->bp = tf->ebp & 0xFFFF;
    r->ds = tf->v86_ds & 0xFFFF, r->es = tf->v86_es & 0xFFFF;
    r->cs = tf->cs & 0xFFFF, r->ip = ret & 0xFFFF, r->ss = tf->ss & 0xFFFF, r->sp = tf->esp & 0xFFFF;
    r->flags = tf->eflags & 0xFFFF;
}

/* A FLAGS image (a call's result, an INT's frame) into the program's real EFLAGS: its arithmetic flags, TF, DF and
   OF, and its IF only in direct mode (IOPL 3, where the real IF is the program's own). Otherwise the image's IF is
   the program's virtual one (vif, VIF), and the real IF stays on: an INT 21h made with interrupts off (a DPMI
   client's, reflected) left V86 running with the real IF clear until 2026-11-29, so a JMP $ after it (an app's INT
   1Ch) never saw another interrupt, the kill's keys included (the apps suite's tickhang). */
static u32 flags_into(u32 eflags, u32 image)
{
    if (vm.direct)
        return (eflags & ~0x0FD5u) | (image & 0x0FD5u);
    return (eflags & ~0x0DD5u) | (image & 0x0DD5u) | 0x200u;
}

/* ... and the other way: the FLAGS an interrupt's frame holds, the program's IF the virtual one (but in direct
   mode); and a handler entered as an interrupt enters it, TF and the program's IF off (the real IF stays on). */
static u32 flags_image(const struct trapframe *tf)
{
    if (vm.direct)
        return tf->eflags & 0xFFFF;
    return (tf->eflags & 0xFFFF & ~0x200u) | (vm.thread->vif ? 0x200u : 0);
}

static void as_interrupt(struct trapframe *tf)
{
    tf->eflags &= ~0x0100u;
    if (vm.direct)
        tf->eflags &= ~0x0200u;
    vm.thread->vif = 0;
}

static void from_regs(struct trapframe *tf, const struct dos_regs86 *r)
{
    LO16(tf->eax, r->ax), LO16(tf->ebx, r->bx), LO16(tf->ecx, r->cx), LO16(tf->edx, r->dx);
    LO16(tf->esi, r->si), LO16(tf->edi, r->di), LO16(tf->ebp, r->bp);
    tf->v86_ds = r->ds, tf->v86_es = r->es;
    tf->cs = r->cs, tf->eip = r->ip, tf->ss = r->ss;
    LO16(tf->esp, r->sp);
    tf->eflags = flags_into(tf->eflags, r->flags);
}

static void push16(struct trapframe *tf, u32 v)
{
    LO16(tf->esp, (tf->esp - 2) & 0xFFFF);
    vm_wr16((tf->ss & 0xFFFF) * 16 + (tf->esp & 0xFFFF), v);
}

/* The program ends as DOS's own Ctrl-C handler ends it (4Dh's AH 01h): its parent runs on. */
static void ctrl_c_end(struct trapframe *tf, struct dos_regs86 *r)
{
    if (dos_ctrl_c_end(&vd, r) == DOS21_END)
        kprintf("GLOS-NATIVE dos end-of-root ctrl-c psp=%04x\n", dos_cur_psp(&vd));
    from_regs(tf, r);
}

/* INT n (20h, 21h) for the program at the trap frame: ret its return address (CS:IP after the INT), at where the
   INT was (for a call made again after a wait), via_arpl when it came through the vector (a far call). */
void vdos_int(struct trapframe *tf, u8 n, u32 ret, u32 at, int via_arpl)
{
    struct dos_regs86 r;
    u32 vif0 = vm.thread->vif;
    int res;

    if (call_tf) {                              /* from an interrupt taken in a call's window: not twice */
        if (reentered++ < 8)
            kprintf("GLOS-WARN native: INT %02xh ax=%04x from an interrupt while DOS is in a call: refused\n", n,
                    tf->eax & 0xFFFF);
        tf->eflags |= 1;
        return;
    }
    if (gone_at == at + 1 && !via_arpl)         /* (the INT made again after a wait for a key: its caller's own
                                                   interrupt flag, kept from the first time) */
        vif0 = gone_if;
    gone_at = 0;
    if (!mounted) {
        mount_c();
        drives_up = 1;                          /* (vdos_drives_up: the kernel's own files may come now, kfile.c) */
    }
    to_regs(tf, &r, ret);
    /* DOS turns interrupts on as a call begins, whatever the caller had: a call that came through the vector (a
       DPMI program's, reflected: interrupts off, as an INT leaves them) and takes its time in the kernel here (a
       file read) is no stretch of the program's with its interrupts off. Left off, the watch on such stretches
       (vdev.c: vif-stuck) put the VM's thread before every other for 50 ms of each long call and then warned:
       95 of the 163 jobs on the owner's bench G (2026-11-23). The caller's own flag comes back at the call's
       end. */
    vm.thread->vif = 1;
    call_tf = tf;
    vd_window();                                /* (one that waits now is taken at once, as at DOS's own STI: a call
                                                   with no disk wait in it has no other moment, and an app's calls
                                                   come one after another with the VM never back in its own code) */
    /* The call, its work with interrupts on ("interrupts during a call", above): an app's own threads, the mixer
       and the network go on while a program is in DOS. */
    ide_patient(1);
    vm_wr8(vm.indos, (u8)(vm_rd8(vm.indos) + 1));        /* (InDOS, as a DOS has it during a call: the agent's hooks
                                                           and the kill look at it) */
    sti();
    {
        u16 ax0 = r.ax;

        res = given_up ? DOS21_DONE : n == 0x20 ? dos20(&vd, &r) : dos21(&vd, &r);
        /* (A kill ended the window: an error, and no wait. Not for a call that had already ended its program or
           started one: r is then the other program's, and its own call (the parent's EXEC, as the program's end
           returns there) didn't fail. The P3's kill stub's 4CFFh, given up in its files' flush to a slow disk,
           2026-12-05: the parent's EXEC came back with CF and AX 5, and the agent ran the killed job again
           through COMMAND.COM.) */
        if (given_up && res != DOS21_SWITCH && res != DOS21_END) {
            kprintf("GLOS-NATIVE dos call given up for a kill int=%02xh ax=%04x\n", n, ax0);
            r.ax = 0x0005;
            r.flags |= 1;
            res = DOS21_DONE;
        } else if (given_up) {
            kprintf("GLOS-NATIVE dos call given up for a kill int=%02xh ax=%04x, its %s kept\n", n, ax0,
                    res == DOS21_END ? "end" : "switch");
        }
    }
    flush_due(0);
    cli();
    vm_wr8(vm.indos, (u8)(vm_rd8(vm.indos) - 1));
    ide_patient(0);
    call_tf = 0;
    given_up = 0;
    vm.thread->vif = vif0;
    if (res == DOS21_GONE) {                    /* a key waited for: back to the INT, the VM idling meanwhile */
        if (via_arpl) {
            push16(tf, (tf->eflags & 0xFDFF) | vif0 << 9);     /* (the caller's own interrupt flag in the frame) */
            push16(tf, tf->cs & 0xFFFF);
            push16(tf, ret & 0xFFFF);
            tf->cs = arpl[n == 0x20 ? V20 : V21] >> 16;
            tf->eip = arpl[n == 0x20 ? V20 : V21] & 0xFFFF;
        } else {
            tf->eip = at;
            gone_at = at + 1, gone_if = vif0;
        }
        /* DOS waits for a key with interrupts on, whatever its caller had: the VM idles so. (With the caller's
           flag, off for a call made through the DPMI host, the watchdog saw a VM halted with its interrupts
           off: GLOS-WARN vif-stuck, 2026-11-24.) The caller's own comes back with the call made again. */
        vm.thread->vif = 1;
        app_vm_idle_turn(0);                    /* (an app's own calls meanwhile, as at a DOS's wait for a key: its
                                                   console job's keys may be what it is about to type) */
        if (vm_rd16(0x41A) == vm_rd16(0x41C))
            vm_idle(timer_ticks() + 8);
        return;
    }
    if (res == DOS21_CTRLC) {
        int up = vec(0x23) == arpl[V23] && dctx && !dctx->ending;

        if (vec(0x23) == arpl[V23] && !up) {    /* (no handler of the program's: DOS's own ends it) */
            ctrl_c_end(tf, &r);
            return;
        }
        c23 = r;                                /* its INT 23h, the call's registers, back by an ARPL of GLOS's */
        c23_at = at, c23_via = via_arpl;
        from_regs(tf, &r);
        /* A DPMI program's, its real-mode vector still DOS's: INT 23h goes up to its protected-mode handler, or is
           ignored where it has none, as for a DOS in the VM (v86.c's INT trap: deliver.c's dpmi_passup); either way
           the call is then made again (VC23), as DOS does. Ended by DOS's own handler here, a DJGPP program lost
           the SIGINT it raises once the call is back (APITEST's job-ctrl-c natively: code 0, not 7; 2026-11-24).
           Nothing of GLOS's is on the program's stack, so VC23's look for a RETF with CF set never matches. */
        if (up) {
            c23_sp = (tf->esp + 4) & 0xFFFF;
            tf->cs = arpl[VC23] >> 16;
            if (dpmi_passup(tf, 0x23, arpl[VC23] & 0xFFFF))
                return;
            ctrl_c_end(tf, &r);                 /* (not taken: as before; from_regs puts its CS:IP back) */
            return;
        }
        c23_sp = tf->esp & 0xFFFF;
        push16(tf, flags_image(tf));
        push16(tf, arpl[VC23] >> 16);
        push16(tf, arpl[VC23] & 0xFFFF);
        tf->cs = vec(0x23) >> 16;
        tf->eip = vec(0x23) & 0xFFFF;
        as_interrupt(tf);                       /* (IF and TF, as an interrupt clears them: the program's IF) */
        return;
    }
    if (res == DOS21_END)
        kprintf("GLOS-NATIVE dos end-of-root ax=%04x psp=%04x\n", r.ax, dos_cur_psp(&vd));     /* (the stub never ends) */
    if (res == DOS21_UNANSWERED && unanswered++ < 40)
        kprintf("GLOS-NATIVE unanswered int=%02x ax=%04x psp=%04x\n", n, tf->eax & 0xFFFF, dos_cur_psp(&vd));
    from_regs(tf, &r);
}

/* The mouse's (vmouse.c): IRQ 12 unmasked in the VM's PIC, the slave's line on the master too, as a mouse driver
   sets them at a reset (INT 74h is GLOS's ARPL from the start: above). */
static struct dos_regs86 m74;                   /* the code a mouse routine's call interrupted */
static u32 m74_vif;

void vdos_mouse_irq(void)
{
    if (!ready)
        return;
    vpic_write(&vm.pic, 0xA1, (u8)(vpic_read(&vm.pic, 0xA1) & ~0x10));
    vpic_write(&vm.pic, 0x21, (u8)(vpic_read(&vm.pic, 0x21) & ~0x04));
}

/* ---- images as CD drives (C7: glos cdrom, sshd.c) */

/* ---- native machines on the system VM's drives (N6a: vdos.h) */

static int machine_drive(u32 k)
{
    struct fsv_vol *fv = k < DOS_DRIVES ? vd.vol[k] : 0;

    return fv && !(vd.removable >> k & 1) && !(vd.cdrives >> k & 1) && !((struct nvol *)fv)->x;
}

int vdos_machine_drives(struct dos_m *m)
{
    u32 k, valid = 0, f;
    int n = 0;

    if (!ready || !mounted)
        return 0;
    f = irq_save();
    for (k = 0; k < DOS_DRIVES; k++) {
        int ok = machine_drive(k);

        m->vol[k] = ok ? vd.vol[k] : 0;
        if (ok)
            valid |= 1u << k, n++;
    }
    m->cds.valid = valid;
    irq_restore(f);
    return n;
}

/* (N6g.2) ... and the rest of the system VM's drives: the floppies and USB disks (removable: m_media asks at each
   use), the CD drives and images (vd_cdmedia; MSCDEX's calls are the machine's own, ndm.c). */
int vdos_machine_all(struct dos_m *m)
{
    u32 f;
    int n = vdos_machine_drives(m);

    if (!ready || !mounted)
        return n;
    f = irq_save();
    m->removable = vd.removable;
    m->media = m_media;
    m->cdrives = vd.cdrives;
    m->cdmedia = vd_cdmedia;
    m->cds.valid |= vd.removable | vd.cdrives;
    irq_restore(f);
    return n;
}

struct fsv_vol *vdos_machine_volume(const char *path, int *drive)
{
    u32 k = 2;

    if (!ready || !mounted)
        return 0;
    if (path && path[0] && path[1] == ':')
        k = (u32)((path[0] >= 'a' && path[0] <= 'z' ? path[0] - 32 : path[0]) - 'A');
    else if (vm.bi->boot_drive >= 1 && vm.bi->boot_drive <= DOS_DRIVES)
        k = vm.bi->boot_drive - 1;
    if (!machine_drive(k))
        return 0;
    *drive = (int)k;
    return vd.vol[k];
}

/* (UP3, panics kept: kernel/dbg/panicsave.c) A file's sectors on a fixed drive that GLOS's own IDE driver reads,
   counted from the disk's start, in the file's order: their count (max at most), the drive in *dev; -1 where the
   file's drive is the BIOS's or a removable one, or the file isn't there. Read under the volume's lock, so that a
   writer's chain is whole; a later writer (DEFRAG) may move the file: the panic's writer checks each sector's mark
   before it writes there. */
int vdos_path_ide(const char *path)
{
    struct fsv_vol *v;
    struct nvol *nv;
    int drive;

    if (!path || !(v = vdos_machine_volume(path, &drive)))
        return 0;
    nv = (struct nvol *)v;
    return nv->dev && !nv->x && !nv->removable;
}

int vdos_file_sectors(const char *path, struct ata_dev **dev, u32 *lba, u32 max)
{
    struct fsv_vol *v;
    struct nvol *nv;
    struct fat_ent e;
    unsigned long c, next, first;
    u32 n = 0, i;
    int drive, r;

    if (!path || !(v = vdos_machine_volume(path, &drive)))
        return -1;
    nv = (struct nvol *)v;                      /* (a drive's volume is its nvol's first member) */
    if (!nv->dev || nv->x || nv->removable)
        return -1;
    kmutex_lock(&nv->mx);
    r = fat_lookup(&nv->v.fat, path + 2, &e);
    for (c = r == 0 && !(e.attr & 0x10) ? e.cluster : 0; c >= 2 && n < max; c = next) {
        first = nv->base + nv->v.fat.data_start + (c - 2) * nv->v.fat.spc;
        for (i = 0; i < nv->v.fat.spc && n < max; i++)
            lba[n++] = (u32)(first + i);
        if (fat_get(&nv->v.fat, c, &next) != 0 || fat_is_end(&nv->v.fat, next))
            break;
    }
    kmutex_unlock(&nv->mx);
    *dev = nv->dev;
    return r == 0 ? (int)n : -1;
}

/* (the owner's memory cap for DOS programs, 2026-12-08: session.c's session_cap_kb) What a program's file is, by
   exe.c's dos_exe_glos_kind: 1 a GLOS app, 2 a DOS-GL program, 0 neither (a .COM, or no mark), -1 not read. Its
   headers and its .data alone are read. */
static long kind_rd(void *ctx, unsigned long off, void *buf, unsigned long n)
{
    struct fsv_file *f = ctx;

    return fsv_seek(f, off) != 0 ? -1 : fsv_read(f, buf, n);
}

int vdos_file_kind(struct fsv_vol *v, const char *path)
{
    struct fsv_file f;
    unsigned char *buf;
    int k;

    if (!v || !(buf = kmalloc(DOS_EXE_KIND_BUF)))
        return -1;
    if (fsv_open(v, path, FSV_READ, FSV_DENY_NONE, &f) != 0) {
        kfree(buf);
        return -1;
    }
    k = dos_exe_glos_kind(kind_rd, &f, buf, DOS_EXE_KIND_BUF);
    fsv_close(&f);
    kfree(buf);
    return k;
}

/* ... a name as the system VM's program gave it to EXEC (its folder's, its drive's), from the system VM's thread:
   with interrupts on, its disk waits patient, as a DOS call's (vdos_int). -1 before the drives are mounted,
   from another thread, or not found. */
int vdos_exe_kind(const char *name)
{
    char full[128];
    int drive, k = -1;
    u32 f;

    if (!ready || !mounted || current != vm.thread
        || dos_resolve(&vd.cds, vd.cp, name, &drive, full, sizeof full) != 0 || (vd.cdrives >> drive & 1)
        || !vd.vol[drive])
        return -1;
    f = irq_save();
    ide_patient(1);
    sti();
    k = vdos_file_kind(vd.vol[drive], full);
    cli();
    ide_patient(0);
    irq_restore(f);
    return k;
}

static int free_letter(void)
{
    int k, top = 2;
    for (k = 0; k < DOS_DRIVES; k++)
        if (vd.vol[k] || (vd.removable >> k & 1) || (vd.cdrives >> k & 1))
            top = k;
    return top + 1 < DOS_DRIVES ? top + 1 : -1;
}

int vdos_cd_mount(const char *path, char *msg, unsigned room)
{
    char full[128];
    int drive, u, l;
    u32 f;

    if (!ready || dos_resolve(&vd.cds, vd.cp, path, &drive, full, sizeof full) != 0 || !(vd.cdrives >> drive & 1 ? 0 : vd.vol[drive])) {
        ksnprintf(msg, room, "glos cdrom: %s isn't a file on one of GLOS's disks\n", path);
        return -1;
    }
    if ((l = free_letter()) < 0) {
        ksnprintf(msg, room, "glos cdrom: no drive letter is free\n");
        return -1;
    }
    u = cdrom_mount_image(vd.vol[drive], full, path);
    if (u < 0) {
        ksnprintf(msg, room, u == -2 ? "glos cdrom: four CD drives already\n" : u == -4 ?
                  "glos cdrom: %s has no data track GLOS reads (MODE1/2048 or 2352 first)\n" :
                  "glos cdrom: %s can't be opened\n", path);
        return -1;
    }
    f = irq_save();
    cd_letter[u] = (signed char)l;
    vd.cdrives |= 1u << l;
    vd.cds.valid |= 1u << l;
    mscdex_units(cd_letter);
    mscdex_header(&vd_cd);
    irq_restore(f);
    kprintf("GLOS-CD image=%d letter=%c\n", u, 'A' + l);
    ksnprintf(msg, room, "%c: is %s\n", 'A' + l, path);
    return l;
}

int vdos_cd_eject(int letter, char *msg, unsigned room)
{
    int u, k;
    u32 f;

    for (u = 0; u < 4 && cd_letter[u] != letter; u++)
        ;
    if (u == 4) {
        ksnprintf(msg, room, "glos cdrom: %c: is no CD drive\n", 'A' + letter);
        return -1;
    }
    for (k = 0; k < (int)vd.files.n && k < DOS_SFT_MAX; k++)
        if (vd.files.k[k].cd && vd.files.k[k].cd == cdrom_vol(u)) {    /* (cd is cleared when a file closes) */
            ksnprintf(msg, room, "glos cdrom: a program has a file open on %c:\n", 'A' + letter);
            return -1;
        }
    if (ndm_cd_open(cdrom_vol(u))) {            /* (N6g.2: a native machine's file there) */
        ksnprintf(msg, room, "glos cdrom: a program has a file open on %c:\n", 'A' + letter);
        return -1;
    }
    if (!cdrom_is_image(u)) {                   /* (a drive: its tray opened) */
        cdrom_tray(u, 1);
        ksnprintf(msg, room, "%c:'s tray is open\n", 'A' + letter);
        return 0;
    }
    f = irq_save();
    cd_letter[u] = -1;
    vd.cdrives &= ~(1u << letter);
    vd.cds.valid &= ~(1u << letter);
    mscdex_units(cd_letter);
    mscdex_header(&vd_cd);
    irq_restore(f);
    cdrom_unmount_image(u);
    ksnprintf(msg, room, "%c: is gone\n", 'A' + letter);
    return 0;
}

int vdos_cd_list(char *out, unsigned room)
{
    int u, n = 0;
    out[0] = 0;
    for (u = 0; u < 4; u++)
        if (cd_letter[u] >= 0)
            n += ksnprintf(out + n, room - (unsigned)n, "%c:  %s\n", 'A' + cd_letter[u],
                           cdrom_is_image(u) ? cdrom_image_name(u) : "a CD-ROM drive");
    if (!n)
        ksnprintf(out, room, "No CD drives\n");
    return 0;
}

/* ---- disks that come and go (a USB stick: the GLOS session's USB mass storage; vdos.h)

   A disk attached gives each FAT volume let_scan finds on it (a superfloppy's too) the next free letter, as a
   removable drive of GLOS's DOS: vd_media asks xd_media at each use. Its sectors are the device's callbacks',
   512 bytes each, uncached (a write held in a cache would be lost when the stick goes). detach refuses while a file
   is open on one of its volumes; gone (pulled out without warning) makes them answer 15h at once, open files or
   not, and frees each letter once nothing has a file open there. */
#define XD_MAX 4
#define XD_VOLS 8

#define XD_RA 128                               /* (U6) sectors a sequential read takes at once: 64 KB */

struct xdisk {
    int used, gone;
    int unmounted;                              /* (U7: its volumes given up by UNMOUNT or EJECT, the device still here:
                                                   MOUNT n mounts them again) */
    int pins;                                   /* (U7) flush_due writing a volume of it out: not dropped meanwhile */
    char device[24];                            /* (U7, API 2.35) the device it is on ("usb1:2"), "" not known */
    unsigned unclean;                           /* (U7) its volumes (bit k) whose FAT said, when mounted, that it was not
                                                   put away cleanly (taken out while written): CHKDSK checks it */
    unsigned long sectors;
    void (*eject)(void *ctx, int load);         /* (U7: the device told it may go, load 0: a stick's START STOP UNIT;
                                                   load 1: its medium loaded again before MOUNT n; 0 none) */
    int ejected;                                /* (U7) EJECT told the device: MOUNT n loads it first */
    unsigned char *ra;                          /* (U6) XD_RA sectors read ahead (0: none), from ra_lba, ra_n of them */
    unsigned long ra_lba, next_lba;             /* (next_lba: where the last read ended: a read there is sequential) */
    unsigned ra_n;
    int (*read)(void *ctx, unsigned long lba, unsigned char *buf, unsigned count);
    int (*write)(void *ctx, unsigned long lba, const unsigned char *buf, unsigned count);
    void *ctx;
    int nv;
    struct nvol *v[XD_VOLS];
    signed char letter[XD_VOLS];
    struct kmutex mx;                           /* (N6g.2) its reads and writes, one thread's at a time: each volume
                                                   has its own lock, and two of one disk's (the system VM's D:, a
                                                   machine's E:) share its read-ahead */
};
static struct xdisk xd[XD_MAX];

/* (U6, 2026-12-06) A read that goes on from where the last one ended reads XD_RA sectors at once, the rest kept for
   the reads after it: GLOS's DOS asks a cluster at a time, and each command of a USB stick's costs its round trip
   (bench A's stick: a 1 MB DOS COPY from it read 4 sectors a command, 36 KB/s, where SFTP's big reads went at 706).
   A read elsewhere is read as asked (FAT and folder lookups jump about: a whole 64 KB each would cost them more).
   Writes go to the device at once as ever; one over what is kept drops it. */
static int xd_read1(struct xdisk *x, unsigned long lba, unsigned char *buf, unsigned count)
{
    if (x->gone)
        return 1;
    if (x->ra && x->ra_n && lba >= x->ra_lba && lba + count <= x->ra_lba + x->ra_n) {
        memcpy(buf, x->ra + (lba - x->ra_lba) * 512, (unsigned long)count * 512);
        x->next_lba = lba + count;
        return 0;
    }
    if (x->ra && count < XD_RA && lba == x->next_lba && lba < x->sectors) {
        unsigned n = x->sectors - lba < XD_RA ? (unsigned)(x->sectors - lba) : XD_RA;
        x->ra_n = 0;
        if (n >= count && x->read(x->ctx, lba, x->ra, n) == 0) {
            x->ra_lba = lba, x->ra_n = n;
            memcpy(buf, x->ra, (unsigned long)count * 512);
            x->next_lba = lba + count;
            return 0;
        }
    }
    x->next_lba = lba + count;
    return x->read(x->ctx, lba, buf, count) != 0;
}

static int xd_read(struct xdisk *x, unsigned long lba, unsigned char *buf, unsigned count)
{
    int r;

    kmutex_lock(&x->mx);
    r = xd_read1(x, lba, buf, count);
    kmutex_unlock(&x->mx);
    return r;
}

static int xd_write(struct xdisk *x, unsigned long lba, const unsigned char *buf, unsigned count)
{
    int r;

    kmutex_lock(&x->mx);
    if (x->ra_n && lba < x->ra_lba + x->ra_n && lba + count > x->ra_lba)
        x->ra_n = 0;                            /* (what was read ahead there is old now) */
    r = x->gone || !x->write || x->write(x->ctx, lba, buf, count) != 0;
    kmutex_unlock(&x->mx);
    return r;
}

static void xd_free_ra(struct xdisk *x)
{
    if (x->ra)
        kfree(x->ra);
    x->ra = 0, x->ra_n = 0;
}

static int xd_open_files(const struct nvol *n)
{
    int i;
    for (i = 0; i < FSV_NODES; i++)
        if (n->v.node[i].refs)
            return 1;
    return 0;
}

/* Volume k of x given up: its letter free, its memory back. */
static void xd_drop(struct xdisk *x, int k)
{
    u32 f = irq_save();
    int l = x->letter[k];
    if (l >= 0) {
        vd.vol[l] = 0;
        vd.removable &= ~(1u << l);
        vd.cds.valid &= ~(1u << l);
        x->letter[k] = -1;
    }
    irq_restore(f);
    if (x->v[k]) {
        kprintf("GLOS-DISK xdisk drop letter=%c%s\n", l >= 0 ? 'A' + l : '-', x->gone ? " gone" : "");
        kfree(x->v[k]);
        x->v[k] = 0;
    }
}

static void xd_sweep(struct xdisk *x)
{
    int k, left = 0;
    for (k = 0; k < x->nv; k++) {
        if (x->v[k] && x->gone && !x->pins && !xd_open_files(x->v[k]))
            xd_drop(x, k);
        left |= x->v[k] != 0;
    }
    if (x->gone && !left && !x->pins) {
        x->used = 0;
        xd_free_ra(x);
    }
}

/* What files' writes left for later (kernel/fs/fsv.c: a written file's entry and the FATs go to the disk at its
   close, as DOS's do) is flushed when it has waited two seconds, and the volume marked clean (FAT's clean bit,
   FSInfo): a program that keeps a file open and goes on calling DOS loses no more than that to a power cut.
   (U7, 2026-12-15) A removable drive's (a stick's, a floppy's) after one second, and not only at the end of a DOS
   call but at the VM's idle too (vdos_idle_flush): a stick pulled a second after its last write, without EJECT, is
   whole and says clean at its next mount; before, its clean bit stayed cleared until EJECT, UNMOUNT or another
   DOS call. A stick's volume is pinned meanwhile (pins: xd_sweep and UNMOUNT leave it be). The VM's thread. */
static int flush_due(int now)                  /* the volumes flushed */
{
    int d, flushed = 0;

    for (d = 0; d < DOS_DRIVES; d++) {
        struct fsv_vol *fv;
        struct xdisk *x = 0;
        int removable;
        u32 f = irq_save();

        fv = vd.vol[d];
        removable = (int)(vd.removable >> d & 1);
        if (fv && removable && (x = ((struct nvol *)fv)->x) != 0) {
            if (x->gone || x->unmounted)
                fv = 0, x = 0;
            else
                x->pins++;
        }
        irq_restore(f);
        if (!fv || !fsv_dirty(fv))
            dirty_at[d] = 0;
        else if (now || (dirty_at[d] && (s32)(timer_ticks() - dirty_at[d]) >= (removable ? 1024 : 2048))) {
            fsv_flush(fv);                      /* (now: whatever it has waited, a write since the last look too:
                                                   GLOS's review, 2026-12-22, where "now" came after the marking
                                                   and a volume first seen dirty was only marked) */
            dirty_at[d] = 0;
            flushed++;
        } else if (!dirty_at[d]) {
            dirty_at[d] = timer_ticks() ? timer_ticks() : 1;   /* (not "| 1": a tick ahead, the unsigned difference
                                                               wrapped and the volume was flushed at the next call,
                                                               at every other write of a copy: QEMU, 2026-12-15) */
        }
        if (x) {
            f = irq_save();
            x->pins--;
            irq_restore(f);
            if (x->gone)
                xd_sweep(x);                    /* (pulled while it was being written out: given up now) */
        }
    }
    return flushed;
}

/* (U7) The VM at its idle (the stub's HLT, a program's INT 16h polls: v86.c): what flush_due has waited for. Not
   inside a DOS call (its volume's lock may be the caller's), nor during the disk cache's INT 13h. */
static volatile u32 flush_asked, flush_served; /* (vdos_flush_now from another thread: the VM's idle serves it) */
static volatile int flush_count;

void vdos_idle_flush(void)
{
    if (ready && !call_tf && current == vm.thread && !cache_busy()) {
        u32 a = flush_asked;
        if (a != flush_served) {
            flush_count = flush_due(1);
            flush_served = a;
        } else {
            flush_due(0);
        }
    }
}

/* Every volume's held writes out now, whatever they have waited: the power goes or the PC resets next (glos exit,
   restart, poweroff at vm_leave's start; glos reboot, Ctrl+Alt+Del, an update's restart before the reset:
   power_flush). On the VM's thread at once (between DOS calls, as vdos_idle_flush); from another, asked of the
   VM's idle and waited for up to wait_ms (a DOS program that never idles: not done). The volumes flushed, or -1. */
int vdos_flush_wanted(void) { return flush_asked != flush_served; }

int vdos_flush_now(u32 wait_ms)
{
    u32 a, until;
    if (!ready)
        return 0;
    if (current == vm.thread)
        return !call_tf && !cache_busy() ? flush_due(1) : -1;
    a = ++flush_asked;
    vm_kick();                                  /* (the VM out of its wait: the stub's idle serves it at once) */
    until = timer_ticks() + wait_ms * 1024 / 1000;
    while (flush_served != a && (s32)(timer_ticks() - until) < 0)
        thread_sleep_until(timer_ticks() + 16);
    return flush_served == a ? flush_count : -1;
}

static struct fsv_vol *xd_media(int drive, unsigned *err)
{
    int i, k;

    *err = 0x0F;
    for (i = 0; i < XD_MAX; i++)
        for (k = 0; xd[i].used && k < xd[i].nv; k++)
            if (xd[i].letter[k] == drive && xd[i].v[k]) {
                if (!xd[i].gone)
                    return &xd[i].v[k]->v;
                *err = 0x15;                    /* (pulled out: not ready, and its letter free once nothing is open) */
                xd_sweep(&xd[i]);
                return 0;
            }
    return 0;
}

/* (N6g.2) drive's USB volume while its disk is there, else 0: interrupts off. */
static struct fsv_vol *xd_here(int drive)
{
    int i, k;

    for (i = 0; i < XD_MAX; i++)
        for (k = 0; xd[i].used && k < xd[i].nv; k++)
            if (xd[i].letter[k] == drive && xd[i].v[k] && !xd[i].gone)
                return &xd[i].v[k]->v;
    return 0;
}

static int xd_mount(struct xdisk *x, int i, char *msg, unsigned room);
static u32 xd_letters(const struct xdisk *x, unsigned *first);

static int xd_scan_read(void *ctx, unsigned long lba, unsigned char *sector)
{
    struct xdisk *x = ctx;
    return x->read(x->ctx, lba, sector, 1);
}

int vdos_disk_attach(int (*read)(void *ctx, unsigned long lba, unsigned char *buf, unsigned count),
                     int (*write)(void *ctx, unsigned long lba, const unsigned char *buf, unsigned count), void *ctx,
                     unsigned long sectors, char *msg, unsigned room)
{
    struct xdisk *x;
    int i, got;

    msg[0] = 0;
    if (!ready) {
        ksnprintf(msg, room, "disk: a native GLOS's alone\n");
        return -1;
    }
    for (i = 0; i < XD_MAX && xd[i].used; i++)
        ;
    if (i == XD_MAX) {
        ksnprintf(msg, room, "disk: %d such disks already\n", XD_MAX);
        return -1;
    }
    x = &xd[i];
    memset(x, 0, sizeof *x);
    x->used = 1, x->read = read, x->write = write, x->ctx = ctx, x->sectors = sectors;
    x->ra = kmalloc(XD_RA * 512);               /* (U6: none if there's no room: reads as asked) */
    got = xd_mount(x, i, msg, room);
    if (!got) {
        x->used = 0;
        xd_free_ra(x);
        ksnprintf(msg, room, "disk: no FAT volume on it\n");
        return 0;
    }
    return got;
}

/* (U7) Each FAT volume on x the next free letter: how many, their letters in msg. */
static int xd_mount(struct xdisk *x, int i, char *msg, unsigned room)
{
    struct let_vol vols[XD_VOLS];
    int k, n, got = 0, at = 0;
    msg[0] = 0;
    x->nv = 0;
    x->unclean = 0;
    for (k = 0; k < XD_VOLS; k++)
        x->letter[k] = -1, x->v[k] = 0;
    n = let_scan((unsigned)(0x10 + i), x->sectors, xd_scan_read, x, vols, 0, XD_VOLS);
    for (k = 0; k < n; k++) {
        struct nvol *v = kmalloc(sizeof *v);
        int l = free_letter();
        u32 f;
        if (!v || l < 0) {
            if (v)
                kfree(v);
            break;
        }
        memset(v, 0, sizeof *v);
        v->x = x, v->base = vols[k].start;
        if (nv_mount(v) != 0) {
            kfree(v);
            continue;
        }
        if (v->v.fat.was_dirty) {               /* (U7: FAT's clean bit cleared: taken out while it was written) */
            kprintf("GLOS-DISK xdisk unclean letter=%c: not put away cleanly (taken out without EJECT while written?):"
                    " CHKDSK %c: /F checks it\n", 'A' + l, 'A' + l);
            x->unclean |= 1u << x->nv;
        }
        f = irq_save();
        vd.vol[l] = &v->v;
        vd.removable |= 1u << l;
        vd.cds.valid |= 1u << l;
        vd.media = vd_media;
        x->v[x->nv] = v, x->letter[x->nv] = (signed char)l;
        x->nv++;
        irq_restore(f);
        at += ksnprintf(msg + at, room - (unsigned)at, "%s%c:", got ? " " : "", 'A' + l);
        got++;
    }
    kprintf("GLOS-DISK xdisk attach slot=%d sectors=%u volumes=%d letters=%d\n", i, (u32)x->sectors, n, got);
    if (got) {
        unsigned first;
        u32 mask = xd_letters(x, &first);
        ksnprintf(msg + at, room - (unsigned)at, "\n");
        watch_drive_event(GLOS_DRV_CAME, first, (unsigned)i + 1, 0, mask);     /* (U7, 2.35) */
        for (k = 0; k < x->nv; k++)
            if (x->unclean >> k & 1)
                watch_drive_event(GLOS_DRV_UNCLEAN, (unsigned)('A' + x->letter[k]), (unsigned)i + 1, 0, mask);
    }
    return got;
}

/* (U7, 2.35) x's letters (bit 0 A:), its first, its slot (1 up): for GLOS_EV_DRIVE. */
static u32 xd_letters(const struct xdisk *x, unsigned *first)
{
    u32 m = 0;
    int k;
    *first = 0;
    for (k = 0; k < x->nv; k++)
        if (x->v[k] && x->letter[k] >= 0) {
            m |= 1u << x->letter[k];
            if (!*first)
                *first = (unsigned)('A' + x->letter[k]);
        }
    return m;
}

static struct xdisk *xd_of(void *ctx)
{
    int i;
    for (i = 0; i < XD_MAX; i++)
        if (xd[i].used && xd[i].ctx == ctx)
            return &xd[i];
    return 0;
}

int vdos_disk_detach(void *ctx, char *msg, unsigned room)
{
    struct xdisk *x = xd_of(ctx);
    int k;

    if (!x || x->gone) {
        ksnprintf(msg, room, "disk: not attached\n");
        return -1;
    }
    if (x->unmounted) {                         /* (U7: nothing of it mounted: only forgotten) */
        x->used = 0;
        xd_free_ra(x);
        ksnprintf(msg, room, "disk: taken away\n");
        return 0;
    }
    for (k = 0; k < x->nv; k++)
        if (x->v[k] && xd_open_files(x->v[k])) {
            ksnprintf(msg, room, "disk: a program has a file open on %c:\n", 'A' + x->letter[k]);
            return -1;
        }
    for (k = 0; k < x->nv; k++) {
        if (x->v[k])
            fsv_flush(&x->v[k]->v);             /* (what is cached of its FAT and folders, to the device first) */
        xd_drop(x, k);
    }
    x->used = 0;
    xd_free_ra(x);
    ksnprintf(msg, room, "disk: taken away\n");
    return 0;
}

void vdos_disk_gone(void *ctx)
{
    struct xdisk *x = xd_of(ctx);

    if (!x)
        return;
    kprintf("GLOS-DISK xdisk gone%s\n", x->unmounted ? " unmounted" : "");
    if (x->unmounted) {                         /* (U7: taken out after EJECT or UNMOUNT: nothing to lose) */
        watch_drive_event(GLOS_DRV_WENT, 0, (unsigned)(x - xd) + 1, 0, 0);       /* (2.35) */
        x->used = 0;
        xd_free_ra(x);
        return;
    }
    {                                           /* (2.35) PULLED: lost if writes were held back or files open */
        unsigned first;
        u32 mask = xd_letters(x, &first), lost = 0;
        int k;
        for (k = 0; k < x->nv; k++)
            if (x->v[k] && (fsv_dirty(&x->v[k]->v) || xd_open_files(x->v[k])))
                lost = 1;
        watch_drive_event(GLOS_DRV_PULLED, first, (unsigned)(x - xd) + 1, lost, mask);
    }
    x->gone = 1;
    xd_sweep(x);
}

/* ---- U7 (2026-12-05; the owner: one eject for every removable drive, the command line's and GLOS's desktop's):
   UNMOUNT X: and EJECT X: give up every volume of X:'s device (GLOS's FAT and folder data written out first) and
   free their letters, refused while a program has a file open on one; the device stays known, unmounted, until it
   goes (MOUNT n mounts it again). EJECT then tells the device it may go (its driver's eject: a stick's START STOP
   UNIT), and a CD's EJECT opens its tray as glos cdrom eject does. MOUNT lists the devices. */
/* ---- (U7, API 2.35) who holds each file open, and the drives as SYS STAT's records

   fsv tells of each handle opened and closed (fsv_opened, fsv_closed): kept here with who opened it (a machine's
   program and its app; the system VM's DOS; GLOS's own threads by name, SFTP's worker as "SFTP") and the path as it
   was opened, for OPEN_FILES and EJECT's refusal. OPENS of them at most: past that a handle is not listed (DRIVES'
   open_files counts from the volume's own handles all the same). Interrupts off while the table is changed. */

static void open_who(struct open_rec *o)
{
    struct thread *t = current;
    o->app = o->machine = 0;
    if (t->user == TU_NDOS && t->ctx) {
        struct app *a = ndm_app(t->ctx);
        o->machine = ndm_id((const struct ndm *)t->ctx);
        o->app = a ? app_id(a) : 0;
        ksnprintf(o->holder, sizeof o->holder, "%s", ndm_prog(t->ctx));
    } else if (t == vm.thread) {
        ksnprintf(o->holder, sizeof o->holder, "DOS");
    } else {
        ksnprintf(o->holder, sizeof o->holder, "%s", strcmp(t->name, "dosnat") ? t->name : "SFTP");
    }
}

static void file_opened(struct fsv_file *f, const char *path)
{
    struct open_rec one;
    u32 fl;
    int i, at = -1;
    size_t n;

    if (!opens)
        return;
    memset(&one, 0, sizeof one);
    one.f = f, one.v = f->v;
    one.mode = (f->access == FSV_READ ? GLOS_OPEN_READ : 0) | (f->access != FSV_READ ? GLOS_OPEN_WRITE : 0)
               | (f->access == FSV_RW ? GLOS_OPEN_READ : 0);
    open_who(&one);
    n = strlen(path);
    if (n < sizeof one.path)
        memcpy(one.path, path, n + 1);
    else {                                      /* (cut, "..." at its end) */
        memcpy(one.path, path, sizeof one.path - 4);
        memcpy(one.path + sizeof one.path - 4, "...", 4);
    }
    fl = irq_save();
    for (i = 0; i < OPENS; i++) {
        if (opens[i].f == f)                    /* (a handle used again without a close told: the old one gone) */
            opens[i].f = 0;
        if (!opens[i].f && at < 0)
            at = i;
    }
    if (at >= 0)
        opens[at] = one;
    irq_restore(fl);
}

static void file_closed(struct fsv_file *f)
{
    u32 fl;
    int i;

    if (!opens)
        return;
    fl = irq_save();
    for (i = 0; i < OPENS; i++)
        if (opens[i].f == f)
            opens[i].f = 0;
    irq_restore(fl);
}

static int letter_of_vol(const struct fsv_vol *v)
{
    int l;
    for (l = 0; l < DOS_DRIVES; l++)
        if (vd.vol[l] == v)
            return l;
    return -1;
}

/* OPEN_FILES: a record for each handle the table has, its drive's letter put before its path. */
u32 vdos_open_records(struct glos_sys_open *o, u32 max)
{
    u32 n = 0, fl;
    int i;

    if (!opens)
        return 0;
    for (i = 0; i < OPENS && n < max; i++) {
        struct open_rec r;
        int l;
        fl = irq_save();
        r = opens[i];
        irq_restore(fl);
        if (!r.f || (l = letter_of_vol(r.v)) < 0)
            continue;
        memset(&o[n], 0, sizeof o[n]);
        o[n].size = sizeof o[n];
        o[n].drive = (unsigned)('A' + l);
        o[n].app = r.app, o[n].machine = r.machine, o[n].mode = r.mode;
        memcpy(o[n].holder, r.holder, sizeof o[n].holder);
        ksnprintf(o[n].path, sizeof o[n].path, "%c:%s%s", 'A' + l, r.path[0] == '\\' ? "" : "\\", r.path);
        n++;
    }
    return n;
}

static unsigned vol_handles(const struct fsv_vol *v)
{
    unsigned k = 0;
    int i;
    for (i = 0; i < FSV_NODES; i++)
        k += v->node[i].refs > 0 ? (unsigned)v->node[i].refs : 0;
    return k;
}

static void drive_sizes(struct glos_sys_drive *d, const struct fsv_vol *v)
{
    const struct fat_vol *fv = &v->fat;
    const struct nvol *nv = (const struct nvol *)v;
    d->reads = nv->reads, d->writes = nv->writes, d->errors = nv->errors;
    d->read_kb = (unsigned)(nv->rd_sec >> 1), d->write_kb = (unsigned)(nv->wr_sec >> 1);
    d->total_kb = (unsigned)(fv->clusters * fv->spc / 2);
    d->free_kb = fv->free_count == 0xFFFFFFFFUL ? 0xFFFFFFFFu : (unsigned)(fv->free_count * fv->spc / 2);
    memcpy(d->label, fv->label, sizeof d->label);
    d->label[sizeof d->label - 1] = 0;
}

/* (2.35) A fixed disk's device as DEVICE_LIST names it: the PCI IDE function (class 01h, 01h) whose BARs are its
   channel's ports, or, at the legacy ports (1F0h, 170h), the first IDE function; "" none found. */
static void ide_device(const struct nvol *nv, char *out, u32 room)
{
    unsigned base = nv->dev && nv->dev->ch ? nv->dev->ch->base : 0;
    struct pci_dev *p, *legacy = 0;
    char w[12];
    int i, b;
    out[0] = 0;
    if (!base)
        return;
    for (i = 0; (p = pci_at(i)) != 0; i++) {
        if (p->class != 0x01 || p->subclass != 0x01)
            continue;
        if (!legacy)
            legacy = p;
        for (b = 0; b < 4; b++)
            if ((p->bar[b] & 1) && (p->bar[b] & ~3u) == base) {
                ksnprintf(out, room, "%s", pci_where(p, w));
                return;
            }
    }
    if ((base == 0x1F0 || base == 0x170) && legacy)
        ksnprintf(out, room, "%s", pci_where(legacy, w));
}

/* DRIVES: a record for each letter GLOS's DOS has (A: to Z:), then one for each removable disk known but unmounted.
   Nothing is read from a disk: a floppy's or a CD's details are given only while they are known already. */
u32 vdos_drive_records(struct glos_sys_drive *o, u32 max)
{
    u32 n = 0;
    int l, i, k;

    if (!ready)
        return 0;
    for (l = 0; l < DOS_DRIVES && n < max; l++) {
        struct glos_sys_drive *d = &o[n];
        struct fsv_vol *v = vd.vol[l];
        struct nvol *nv = (struct nvol *)v;
        int cd = (int)(vd.cdrives >> l & 1), flopl = l < 2 && flop[l];

        if (!v && !cd && !flopl)
            continue;
        memset(d, 0, sizeof *d);
        d->size = sizeof *d;
        d->letter = (unsigned)('A' + l);
        d->total_kb = d->free_kb = 0xFFFFFFFFu;
        if (cd) {
            d->kind = GLOS_DRIVE_CD, d->bus = GLOS_BUS_IDE;
            d->flags = GLOS_DRVS_REMOVABLE | GLOS_DRVS_EJECTABLE;
        } else if (flopl && (!v || nv == flop[l])) {
            d->kind = GLOS_DRIVE_FLOPPY, d->bus = GLOS_BUS_BIOS;
            d->flags = GLOS_DRVS_REMOVABLE | GLOS_DRVS_LONG;
            ksnprintf(d->device, sizeof d->device, "fdc");    /* (DEVICE_LIST's floppy controller) */
            if (v && flop[l]->mounted) {
                d->flags |= GLOS_DRVS_MOUNTED | (fsv_dirty(v) ? GLOS_DRVS_DIRTY : 0);
                d->open_files = vol_handles(v);
                drive_sizes(d, v);
            }
        } else {
            struct xdisk *x = nv->x;
            d->kind = GLOS_DRIVE_HARD;
            d->bus = x ? (x->device[0] == 'u' ? GLOS_BUS_USB : GLOS_BUS_MEMORY) : nv->dev ? GLOS_BUS_IDE : GLOS_BUS_BIOS;
            d->flags = GLOS_DRVS_MOUNTED | GLOS_DRVS_LONG | (fsv_dirty(v) ? GLOS_DRVS_DIRTY : 0)
                       | (v->fat.was_dirty ? GLOS_DRVS_UNCLEAN : 0);
            if (x) {
                d->flags |= GLOS_DRVS_REMOVABLE | (x->eject ? GLOS_DRVS_EJECTABLE : 0);
                d->slot = (unsigned)(x - xd) + 1;
                ksnprintf(d->device, sizeof d->device, "%s", x->device);
            } else if (nv->dev) {
                ide_device(nv, d->device, sizeof d->device);
            }
            d->open_files = vol_handles(v);
            drive_sizes(d, v);
        }
        n++;
    }
    for (i = 0; i < XD_MAX && n < max; i++) {
        struct glos_sys_drive *d = &o[n];
        if (!xd[i].used || !xd[i].unmounted)
            continue;
        memset(d, 0, sizeof *d);
        d->size = sizeof *d;
        d->kind = GLOS_DRIVE_HARD;
        d->bus = xd[i].device[0] == 'u' ? GLOS_BUS_USB : GLOS_BUS_MEMORY;
        d->flags = GLOS_DRVS_REMOVABLE | (xd[i].eject ? GLOS_DRVS_EJECTABLE : 0);
        d->slot = (unsigned)i + 1;
        d->total_kb = (unsigned)(xd[i].sectors / 2), d->free_kb = 0xFFFFFFFFu;
        ksnprintf(d->device, sizeof d->device, "%s", xd[i].device);
        n++;
    }
    (void)k;
    return n;
}

void vdos_disk_set_device(void *ctx, const char *id)
{
    struct xdisk *x = xd_of(ctx);
    if (x)
        ksnprintf(x->device, sizeof x->device, "%s", id);
}

void vdos_disk_set_eject(void *ctx, void (*fn)(void *ctx, int load))
{
    struct xdisk *x = xd_of(ctx);
    if (x)
        x->eject = fn;
}

static struct xdisk *xd_of_letter(int l, int *slot)
{
    int i, k;
    for (i = 0; i < XD_MAX; i++)
        for (k = 0; xd[i].used && !xd[i].unmounted && k < xd[i].nv; k++)
            if (xd[i].letter[k] == l && xd[i].v[k]) {
                *slot = i;
                return &xd[i];
            }
    return 0;
}

int vdos_disk_unmount(int l, int eject, char *msg, unsigned room)
{
    struct xdisk *x;
    int slot = 0, k, u, at = 0;
    unsigned safe_first = 0;
    u32 safe_mask = 0;
    msg[0] = 0;
    if (!ready || l < 0 || l > 25) {
        ksnprintf(msg, room, "%s: a native GLOS's removable drives\n", eject ? "EJECT" : "UNMOUNT");
        return VDOS_DISK_REFUSED;
    }
    for (u = 0; u < 4; u++)
        if (cd_letter[u] == l) {
            if (eject)
                return vdos_cd_eject(l, msg, room);
            ksnprintf(msg, room, "%c: is a CD drive: EJECT %c: takes its disc out\n", 'A' + l, 'A' + l);
            return VDOS_DISK_REFUSED;
        }
    if (!(x = xd_of_letter(l, &slot))) {
        ksnprintf(msg, room, vd.vol[l] ? "%c: is not a removable drive\n" : "%c: no such drive\n", 'A' + l);
        return vd.vol[l] ? VDOS_DISK_REFUSED : VDOS_DISK_NONE;
    }
    if (x->gone) {
        ksnprintf(msg, room, "%c: its device has gone\n", 'A' + l);
        return VDOS_DISK_NONE;
    }
    for (k = 0; k < x->nv; k++)
        if (x->v[k] && xd_open_files(x->v[k])) {
            ksnprintf(msg, room, "%c: a program has a file open on %c: (close it first)\n", 'A' + l, 'A' + x->letter[k]);
            return VDOS_DISK_BUSY;
        }
    safe_mask = xd_letters(x, &safe_first);    /* (U7, 2.35: SAFE's, before the letters are given up) */
    for (;;) {                                  /* (U7: flush_due writing it out: done first; then none starts) */
        u32 f = irq_save();
        if (!x->pins) {
            x->unmounted = 1;
            irq_restore(f);
            break;
        }
        irq_restore(f);
        thread_sleep_until(timer_ticks() + 1);
    }
    for (k = 0; k < x->nv; k++) {
        if (x->v[k]) {
            at += ksnprintf(msg + at, room - (unsigned)at, "%c: ", 'A' + x->letter[k]);
            fsv_flush(&x->v[k]->v);             /* (what GLOS holds of its FAT and folders, to the device first) */
        }
        xd_drop(x, k);
    }
    x->nv = 0;
    x->unmounted = 1;
    x->ra_n = 0;                                /* (U6: a card reader's card may change while it is unmounted) */
    if (eject && x->eject) {
        x->eject(x->ctx, 0);
        x->ejected = 1;
    }
    kprintf("GLOS-DISK xdisk unmount slot=%d eject=%d\n", slot, eject);
    watch_drive_event(GLOS_DRV_SAFE, safe_first, (unsigned)slot + 1, 0, safe_mask);     /* (U7, 2.35) */
    ksnprintf(msg + at, room - (unsigned)at, eject ? "can be taken out now\n" : "unmounted: MOUNT %d mounts it again\n",
              slot + 1);
    return 0;
}

int vdos_disk_mount(const char *arg, char *msg, unsigned room)
{
    int i, k, at = 0, n;
    msg[0] = 0;
    if (!ready) {
        ksnprintf(msg, room, "MOUNT: a native GLOS's removable drives\n");
        return -1;
    }
    while (*arg == ' ')
        arg++;
    if (!*arg) {
        for (i = 0; i < XD_MAX; i++) {
            if (!xd[i].used)
                continue;
            at += ksnprintf(msg + at, room - (unsigned)at, "%d  %u MB  ", i + 1, (u32)(xd[i].sectors / 2048));
            if (xd[i].gone)
                at += ksnprintf(msg + at, room - (unsigned)at, "gone");
            else if (xd[i].unmounted)
                at += ksnprintf(msg + at, room - (unsigned)at, "unmounted (MOUNT %d)", i + 1);
            else
                for (k = 0; k < xd[i].nv; k++)
                    if (xd[i].v[k])
                        at += ksnprintf(msg + at, room - (unsigned)at, "%c:%s ", 'A' + xd[i].letter[k],
                                        xd[i].unclean >> k & 1 ? " (not put away cleanly: CHKDSK /F it)" : "");
            at += ksnprintf(msg + at, room - (unsigned)at, "\n");
        }
        if (!at)
            ksnprintf(msg, room, "No removable disks\n");
        return 0;
    }
    i = arg[0] - '1';
    if (i < 0 || i >= XD_MAX || arg[1] || !xd[i].used) {
        ksnprintf(msg, room, "MOUNT n: one of MOUNT's list\n");
        return -1;
    }
    if (!xd[i].unmounted) {
        ksnprintf(msg, room, "MOUNT %d: mounted already\n", i + 1);
        return -1;
    }
    if (xd[i].ejected && xd[i].eject) {         /* (U7: a stick that honoured EJECT's LoEj answers "not ready"
                                                   until its medium is loaded again: START STOP UNIT, LoEj and Start) */
        xd[i].eject(xd[i].ctx, 1);
        xd[i].ejected = 0;
    }
    xd[i].unmounted = 0;
    n = xd_mount(&xd[i], i, msg, room);
    if (!n) {
        xd[i].unmounted = 1;
        ksnprintf(msg, room, "MOUNT %d: no FAT volume on it\n", i + 1);
        return -1;
    }
    return 0;
}

/* (U7, API 2.35: FS DRIVE's MOUNT) The removable disk in slot (1 up) UNMOUNT or EJECT gave up mounted again, as
   MOUNT n does: 0 and its letters (bit 0 A:), or VDOS_DISK_NONE (no such slot, or not unmounted), or
   VDOS_DISK_REFUSED (no FAT volume on it, or not a native GLOS's). */
int vdos_disk_mount_slot(int slot, u32 *letters)
{
    char msg[80], arg[4];
    int i = slot - 1, k;

    *letters = 0;
    if (!ready)
        return VDOS_DISK_REFUSED;
    if (i < 0 || i >= XD_MAX || !xd[i].used || !xd[i].unmounted || xd[i].gone)
        return VDOS_DISK_NONE;
    arg[0] = ' ', arg[1] = (char)('1' + i), arg[2] = 0;
    if (vdos_disk_mount(arg, msg, sizeof msg) != 0)
        return VDOS_DISK_REFUSED;
    for (k = 0; k < xd[i].nv; k++)
        if (xd[i].v[k] && xd[i].letter[k] >= 0)
            *letters |= 1u << xd[i].letter[k];
    return 0;
}

void vdos_disk_breathe(void)
{
    if (current == vm.thread) {
        vd_window();
        vd_nap();
    } else {
        thread_yield();
    }
}

/* glos testdisk (sshd.c): a disk image on one of GLOS's volumes as a disk that comes and goes, through the same
   calls a USB stick's driver makes: attach PATH, detach, gone. For loopa's cases before USB storage is there. */
static struct { struct fsv_file f; int open; } td;

static int td_read(void *ctx, unsigned long lba, unsigned char *buf, unsigned count)
{
    (void)ctx;
    return fsv_seek(&td.f, lba * 512) != 0 || fsv_read(&td.f, buf, (unsigned long)count * 512) != (long)count * 512;
}

static int td_write(void *ctx, unsigned long lba, const unsigned char *buf, unsigned count)
{
    (void)ctx;
    return fsv_seek(&td.f, lba * 512) != 0 || fsv_write(&td.f, buf, (unsigned long)count * 512) != (long)count * 512;
}

int vdos_testdisk(const char *how, char *msg, unsigned room)
{
    char full[128];
    int drive, r;

    if (!strncmp(how, "attach ", 7)) {
        if (td.open) {
            ksnprintf(msg, room, "glos testdisk: one is attached already\n");
            return -1;
        }
        if (!ready || dos_resolve(&vd.cds, vd.cp, how + 7, &drive, full, sizeof full) != 0 || !vd.vol[drive]
            || fsv_open(vd.vol[drive], full, FSV_RW, FSV_DENY_WRITE, &td.f) != 0) {
            ksnprintf(msg, room, "glos testdisk: %s can't be opened\n", how + 7);
            return -1;
        }
        td.open = 1;
        r = vdos_disk_attach(td_read, td_write, &td, fsv_size(&td.f) / 512, msg, room);
        if (r <= 0) {
            fsv_close(&td.f);
            td.open = 0;
        }
        return r > 0 ? 0 : -1;
    }
    if (!strcmp(how, "detach") || !strcmp(how, "gone")) {
        if (!td.open) {
            ksnprintf(msg, room, "glos testdisk: none is attached\n");
            return -1;
        }
        if (how[0] == 'd') {
            if (vdos_disk_detach(&td, msg, room) != 0)
                return -1;
        } else {
            vdos_disk_gone(&td);
            ksnprintf(msg, room, "disk: gone\n");
        }
        fsv_close(&td.f);
        td.open = 0;
        return 0;
    }
    ksnprintf(msg, room, "glos testdisk attach PATH | detach | gone\n");
    return -1;
}

/* MSCDEX's INT 2Fh 15xxh (v86.c's INT 2Fh, at the chain's bottom): 1 if answered. */
int vdos_mscdex(struct trapframe *tf)
{
    struct dos_regs86 r;

    if (!ready)
        return 0;
    to_regs(tf, &r, tf->eip);
    if (!mscdex_int2f(&vd_cd, &r))
        return 0;
    from_regs(tf, &r);
    return 1;
}

/* A #UD at one of DOS's ARPLs (its INT frame on the stack, but VC23's and V74R's: a RETF or an IRET to it, a
   RETF). 1 if it was. */
int vdos_arpl(struct trapframe *tf)
{
    u32 at = (tf->cs & 0xFFFF) << 16 | (tf->eip & 0xFFFF), lin, ip, cs, f;
    struct dos_regs86 r;
    int i;
    char c;

    if (!ready)
        return 0;
    for (i = 0; i < NV && arpl[i] != at; i++)
        ;
    if (i == NV)
        return 0;
    lin = (tf->ss & 0xFFFF) * 16 + (tf->esp & 0xFFFF);
    if (i == VCDS || i == VCDI) {               /* the CD driver called itself: its RETF */
        tf->eip = vm_rd16(lin), tf->cs = vm_rd16(lin + 2);
        LO16(tf->esp, (tf->esp + 4) & 0xFFFF);
        if (i == VCDS)
            mscdex_strategy(&vd_cd, tf->v86_es & 0xFFFF, tf->ebx & 0xFFFF);
        else
            mscdex_interrupt(&vd_cd);
        return 1;
    }
    if (i == V09 && !vkeyb_int09()) {           /* a key the BIOS's handler is to have: there, its frame as it is */
        tf->cs = old09 >> 16;
        tf->eip = old09 & 0xFFFF;
        return 1;
    }
    if (i == V74R) {                            /* back from the program's mouse routine (its RETF) */
        from_regs(tf, &m74);
        vm.thread->vif = m74_vif;
        vmouse_event_done();
        return 1;
    }
    if (i == VC23) {                            /* back from the program's INT 23h */
        if ((tf->esp & 0xFFFF) == ((c23_sp - 2) & 0xFFFF) && (vm_rd16(lin) & 1)) {
            LO16(tf->esp, (tf->esp + 2) & 0xFFFF);      /* (RETF with CF set: the program ends) */
            to_regs(tf, &r, tf->eip);
            ctrl_c_end(tf, &r);
            return 1;
        }
        r = c23;                                /* (IRET, or RETF with CF clear: the call again) */
        from_regs(tf, &r);
        vdos_int(tf, 0x21, r.ip, c23_at, c23_via);
        return 1;
    }
    ip = vm_rd16(lin), cs = vm_rd16(lin + 2), f = vm_rd16(lin + 4);
    LO16(tf->esp, (tf->esp + 6) & 0xFFFF);
    tf->cs = cs;
    tf->eip = ip;
    tf->eflags = flags_into(tf->eflags, f);
    vm.thread->vif = (f >> 9) & 1;              /* (the IRET's: the caller's interrupt flag, as the frame has it;
                                                   left off until 2026-11-24 for a call chained to by a far jump) */
    switch (i) {
    case V21:
    case V20:
        vdos_int(tf, i == V21 ? 0x21 : 0x20, ip, ip, 1);
        break;
    case V29:                                   /* DOS's fast console output */
        c = (char)(tf->eax & 0xFF);
        vcon_tty(&c, 1);
        break;
    case V74: {                                 /* IRQ 12: the program's mouse routine called, if events wait */
        struct dos_regs86 h;
        u32 handler;

        vpic_write(&vm.pic, 0xA0, 0x20);        /* (the EOIs INT 74h's handler sends: the slave's, the master's) */
        vpic_write(&vm.pic, 0x20, 0x20);
        to_regs(tf, &m74, tf->eip);
        m74_vif = vm.thread->vif;
        if (!vmouse_event(&h, &handler))
            break;
        push16(tf, arpl[V74R] >> 16);
        push16(tf, arpl[V74R] & 0xFFFF);
        LO16(tf->eax, h.ax), LO16(tf->ebx, h.bx), LO16(tf->ecx, h.cx), LO16(tf->edx, h.dx);
        LO16(tf->esi, h.si), LO16(tf->edi, h.di);
        tf->cs = handler >> 16;
        tf->eip = handler & 0xFFFF;
        as_interrupt(tf);                       /* (interrupts off in the routine, as in a driver's IRQ: the
                                                   program's IF, the real one on) */
        break;
    }
    case V09:                                   /* (a key GLOS answered: the IRET only) */
        break;
    case V67: {                                 /* INT 67h: EMS (emsvm.c, ems.c) */
        struct ems_regs er;
        to_regs(tf, &r, ip);
        er.ax = r.ax, er.bx = r.bx, er.cx = r.cx, er.dx = r.dx, er.si = r.si, er.di = r.di, er.ds = r.ds, er.es = r.es;
        ems_vm_call(&er);
        r.ax = er.ax, r.bx = er.bx, r.cx = er.cx, r.dx = er.dx, r.si = er.si, r.di = er.di, r.es = er.es;
        from_regs(tf, &r);
        break;
    }
    case V33:                                   /* the mouse (vmouse.c) */
        to_regs(tf, &r, ip);
        vmouse_int33(&r);
        from_regs(tf, &r);
        break;
    case V23:                                   /* DOS's own Ctrl-C handler, called or chained to: the end */
        to_regs(tf, &r, ip);
        ctrl_c_end(tf, &r);
        break;
    }
    return 1;
}

