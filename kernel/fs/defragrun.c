/* DEFRAG's run on a drive of GLOS's own DOS (defragrun.h; docs/v1/defrag.md, D2). */
#include <string.h>

#include "defragrun.h"
#include "fatchk.h"
#include "fsv.h"
#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "sched.h"
#include "timer.h"
#include "vdos.h"

#define BUF_BYTES 65536u                        /* a move's most (64 KB, a read and a write) */

static struct fsv_vol *vol_of(int drive)
{
    char path[4] = { (char)('A' + drive), ':', '\\', 0 };
    int d = -1;
    struct fsv_vol *v = drive >= 0 && drive < 26 ? vdos_machine_volume(path, &d) : 0;
    return v && d == drive ? v : 0;
}

/* Under the volume's lock: CHKDSK's checker, then the engine to its end or a stop. */
static int locked(struct fsv_vol *v, void *arg)
{
    struct dfr *r = arg;
    struct fat_vol *fv = &v->fat;
    struct fck_result ck;
    unsigned long *own, entries;
    int e;
    if (!(own = kmalloc(fck_room(fv)))) {
        ksnprintf(r->why, sizeof r->why, "Not enough memory to check the volume");
        r->state = DFR_FAILED;
        return 0;
    }
    e = fck_check(fv, own, 0, 0, &ck);
    kfree(own);
    if (e != 0 || ck.problems) {
        ksnprintf(r->why, sizeof r->why, e ? "The volume couldn't be read" : "Errors found: run CHKDSK /F first");
        r->state = DFR_REFUSED;
        return 0;
    }
    if ((e = fdg_count(fv, &entries)) != 0 || !(r->room = kmalloc(fdg_room(fv, entries)))
        || !(r->buf = kmalloc(BUF_BYTES))) {
        ksnprintf(r->why, sizeof r->why, e ? "The volume's folders couldn't be read" : "Not enough memory");
        r->state = DFR_FAILED;
        return 0;
    }
    if ((e = fdg_begin(&r->d, fv, r->room, entries, r->buf, BUF_BYTES, r->way, r->hidden)) != 0) {
        ksnprintf(r->why, sizeof r->why, e == FAT_ECORRUPT ? "Errors found: run CHKDSK /F first"
                                                            : "The volume couldn't be read (%d)", e);
        r->state = e == FAT_ECORRUPT ? DFR_REFUSED : DFR_FAILED;
        return 0;
    }
    r->advice = fdg_advice(&r->d);
    r->state = r->way == FDG_LOOK ? DFR_DONE : DFR_RUNNING;
    kprintf("GLOS-DEFRAG %c: way=%d files=%lu in-pieces=%lu free=%lu runs=%lu\n", 'A' + r->drive, r->way, r->d.files,
            r->d.in_pieces, r->d.free_clusters, r->d.free_runs);
    if (r->way == FDG_LOOK)
        return 0;
    while ((e = fdg_step(&r->d)) == FDG_MOVED) {
        if (r->stop) {
            r->stopped = 1;
            break;
        }
        thread_yield();                         /* (others run between moves: the bulk priority's way) */
    }
    if (e != FDG_MOVED && e != FDG_DONE) {
        ksnprintf(r->why, sizeof r->why, "A sector couldn't be read or written (%d): the volume is whole", e);
        r->state = DFR_FAILED;
    } else {
        if (e == FDG_MOVED)                     /* (stopped: the figures, FSInfo and the flush as at its end) */
            fdg_end(&r->d);
        r->state = DFR_DONE;
    }
    kprintf("GLOS-DEFRAG %c: %s moves=%lu clusters=%lu in-pieces=%lu runs=%lu\n", 'A' + r->drive,
            r->stopped ? "stopped" : r->state == DFR_DONE ? "done" : "failed", r->d.moves, r->d.moved_clusters,
            r->d.in_pieces, r->d.free_runs);
    return 0;
}

static void worker(void *arg)
{
    struct dfr *r = arg;
    struct fsv_vol *v = vol_of(r->drive);
    int e = v ? fsv_locked_idle(v, locked, r) : -1;
    if (!v) {
        ksnprintf(r->why, sizeof r->why, "The drive went away");
        r->state = DFR_FAILED;
    } else if (e == FSV_ESHARE) {
        ksnprintf(r->why, sizeof r->why, "Files are open on %c: (close the programs that use it)", 'A' + r->drive);
        r->state = DFR_REFUSED;
    }
    {
        u32 f = irq_save();
        int last;
        r->finished = 1;
        last = r->orphan && !r->busy;
        irq_restore(f);
        if (last)
            dfr_free(r);
    }
    thread_exit();
}

struct dfr *dfr_start(int drive, int way, int hidden, char *why, u32 room)
{
    struct dfr *r;
    if (!vol_of(drive)) {
        ksnprintf(why, room, "DEFRAG works on GLOS's own DOS's fixed disks (a native start): not %c:", 'A' + drive);
        return 0;
    }
    if (!(r = kmalloc(sizeof *r))) {
        ksnprintf(why, room, "Not enough memory");
        return 0;
    }
    memset(r, 0, sizeof *r);
    r->drive = drive, r->way = way, r->hidden = hidden;
    r->t0 = timer_ticks();
    if (!thread_create("defrag", PRIO_BULK, worker, r)) {
        kfree(r);
        ksnprintf(why, room, "No thread for it");
        return 0;
    }
    return r;
}

int dfr_map(struct dfr *r, unsigned char *cells, unsigned long n)
{
    if (r->state == DFR_STARTING || !r->d.tab || !n)
        return 0;
    fdg_map(&r->d, cells, n);
    return 1;
}

void dfr_free(struct dfr *r)
{
    if (!r)
        return;
    kfree(r->room);
    kfree(r->buf);
    kfree(r);
}

void dfr_let_go(struct dfr *r)
{
    u32 f;
    int last;
    if (!r)
        return;
    f = irq_save();
    r->orphan = 1;
    if (!r->finished)
        r->stop = 1;
    last = r->finished && !r->busy;
    irq_restore(f);
    if (last)
        dfr_free(r);
}

/* ---- (D3) a map or a name for an app's call, on a thread of its own */

struct dfr_ask {
    struct dfr *r;
    int name;                                   /* 0 the map, 1 a cell's name */
    unsigned char *cells;
    unsigned long n, cell;
    char *out;
    unsigned long room;
    int result;
    volatile int done;
    struct waitq q;
};

static void asker(void *arg)
{
    struct dfr_ask *k = arg;
    struct dfr *r = k->r;
    u32 f;
    int last;
    if (r->state == DFR_STARTING || !r->d.tab)
        k->result = -1;
    else if (k->name)
        k->result = fdg_name(&r->d, k->cell, k->n, k->out, k->room);
    else
        fdg_map(&r->d, k->cells, k->n), k->result = 0;
    f = irq_save();
    r->busy--;
    last = r->finished && r->orphan && !r->busy;
    k->done = 1;
    thread_wake(&k->q);
    irq_restore(f);
    if (last)
        dfr_free(r);
    thread_exit();
}

static int ask(struct dfr_ask *k)
{
    u32 f = irq_save();
    k->r->busy++;
    irq_restore(f);
    k->done = 0;                                /* (k->q zeroed by the caller: no waiters) */
    if (!thread_create("defrag-map", PRIO_BULK, asker, k)) {
        f = irq_save();
        k->r->busy--;
        irq_restore(f);
        return -1;
    }
    for (;;) {
        f = irq_save();
        if (!k->done)
            thread_wait(&k->q, timer_ticks() + 512);
        irq_restore(f);
        if (k->done)
            return k->result;
    }
}

int dfr_map_wait(struct dfr *r, unsigned char *cells, unsigned long n)
{
    struct dfr_ask k;
    memset(&k, 0, sizeof k);
    k.r = r, k.cells = cells, k.n = n;
    return n ? ask(&k) : -1;
}

int dfr_name_wait(struct dfr *r, unsigned long cell, unsigned long cells, char *out, unsigned long room)
{
    struct dfr_ask k;
    memset(&k, 0, sizeof k);
    k.r = r, k.name = 1, k.cell = cell, k.n = cells, k.out = out, k.room = room;
    return ask(&k);
}
