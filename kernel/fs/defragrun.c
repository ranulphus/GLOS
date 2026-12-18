/* DEFRAG's run on a drive of GLOS's own DOS (defragrun.h; docs/v1/defrag.md, D2, D3).
 *
 * The volume's lock is taken a move at a time (the owner, 2026-12-01: Windows 98's way, so that GLOS and its DOS
 * programs go on while it runs), each time after what the handles hold is written out (fsv_locked). Before each
 * move the run looks again if another program wrote to the volume since its own last move (fat.c's count of
 * content written), or opened a file it would move; open files stay where they are, and once the rest is done the
 * run looks once more for those closed meanwhile. */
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
#define DFR_ENOMEM (-100)                       /* (no room for the table: none of fat.h's errors) */

static struct fsv_vol *vol_of(int drive)
{
    char path[4] = { (char)('A' + drive), ':', '\\', 0 };
    int d = -1;
    struct fsv_vol *v = drive >= 0 && drive < 26 ? vdos_machine_volume(path, &d) : 0;
    return v && d == drive ? v : 0;
}

static int open_first(void *ctx, unsigned long first)
{
    return fsv_is_open(ctx, first);
}

/* (the volume's lock held) The table made, the first time or again: the room for the entries there are now. */
static int look(struct fsv_vol *v, struct dfr *r)
{
    struct fat_vol *fv = &v->fat;
    unsigned long entries, need;
    int e;
    if ((e = fdg_count(fv, &entries)) != 0)
        return e;
    need = fdg_room(fv, entries);
    if (need > r->room_bytes) {                 /* (with room to spare: a look again seldom needs more) */
        kfree(r->room);
        r->room_bytes = fdg_room(fv, entries + entries / 4 + 64);
        if (!(r->room = kmalloc(r->room_bytes))) {
            r->room_bytes = 0;
            return DFR_ENOMEM;
        }
    }
    r->d.is_open = open_first, r->d.open_ctx = v;
    e = r->looked ? fdg_relook(&r->d, r->room, entries) : fdg_begin(&r->d, fv, r->room, entries, r->buf, BUF_BYTES,
                                                                     r->way, r->hidden);
    r->looked = 1;
    r->changes = fv->changes;
    return e;
}

/* (the volume's lock held) A file the run would move opened since its look. */
static int newly_open(struct fsv_vol *v, struct dfr *r)
{
    int i;
    for (i = 0; i < FSV_NODES; i++)
        if (v->node[i].refs && !v->node[i].gone && fdg_would_move(&r->d, v->node[i].first))
            return 1;
    return 0;
}

/* Under the volume's lock: CHKDSK's checker, and the first look. */
static int begin(struct fsv_vol *v, void *arg)
{
    struct dfr *r = arg;
    struct fat_vol *fv = &v->fat;
    struct fck_result ck;
    unsigned long *own;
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
    if (!(r->buf = kmalloc(BUF_BYTES))) {
        ksnprintf(r->why, sizeof r->why, "Not enough memory");
        r->state = DFR_FAILED;
        return 0;
    }
    if ((e = look(v, r)) != 0) {
        ksnprintf(r->why, sizeof r->why, e == FAT_ECORRUPT ? "Errors found: run CHKDSK /F first"
                  : e == DFR_ENOMEM ? "Not enough memory" : "The volume couldn't be read (%d)", e);
        r->state = e == FAT_ECORRUPT ? DFR_REFUSED : DFR_FAILED;
        return 0;
    }
    r->advice = fdg_advice(&r->d);
    r->state = r->way == FDG_LOOK ? DFR_DONE : DFR_RUNNING;
    kprintf("GLOS-DEFRAG %c: way=%d files=%lu in-pieces=%lu free=%lu runs=%lu open=%lu\n", 'A' + r->drive, r->way,
            r->d.files, r->d.in_pieces, r->d.free_clusters, r->d.free_runs, r->d.open_left);
    return 0;
}

/* Under the volume's lock: a look again if the volume changed under the run, then a move. FDG_MOVED, FDG_DONE, or
   a FAT_E error. */
static int step(struct fsv_vol *v, void *arg)
{
    struct dfr *r = arg;
    struct fat_vol *fv = &v->fat;
    int e;
    r->where = "step";
    if (fv->changes != r->changes || newly_open(v, r)) {
        r->where = "look-again";
        if ((e = look(v, r)) != 0)
            return e;
        kprintf("GLOS-DEFRAG %c: looked again (the drive changed) files=%lu in-pieces=%lu open=%lu\n",
                'A' + r->drive, r->d.files, r->d.in_pieces, r->d.open_left);
    }
    r->where = "move";
    e = fdg_step(&r->d);
    if (e == FDG_DONE && r->d.open_left && !r->last_look) {
        r->last_look = 1;                       /* (the files left for being open: once more, closed now or not) */
        if ((e = look(v, r)) != 0)
            return e;
        e = fdg_step(&r->d);
    }
    r->changes = fv->changes;                   /* (its own writes: no change of another's) */
    return e;
}

static int end(struct fsv_vol *v, void *arg)
{
    struct dfr *r = arg;
    (void)v;
    return fdg_end(&r->d);                      /* (stopped: the figures, FSInfo and the flush as at its end) */
}

/* ---- (D3) an app's call's map or name, made by the run's thread */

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

static void serve(struct dfr *r)                /* (its thread's: the table its own) */
{
    u32 f = irq_save();
    struct dfr_ask *k = r->ask;
    r->ask = 0;
    irq_restore(f);
    if (!k)
        return;
    if (!r->d.tab)
        k->result = -1;
    else if (k->name)
        k->result = fdg_name(&r->d, k->cell, k->n, k->out, k->room);
    else
        fdg_map(&r->d, k->cells, k->n), k->result = 0;
    f = irq_save();
    k->done = 1;
    thread_wake(&k->q);
    irq_restore(f);
}

static void worker(void *arg)
{
    struct dfr *r = arg;
    struct fsv_vol *v;
    int e = FDG_DONE;
    u32 f;
    /* Its disk waits with interrupts on, napping (ide.c): a move's 64 KB each way otherwise held the CPU with
       interrupts off for the whole transfer, the VM thread waiting past its 50 ms (vif-stuck) and the SSH
       thread's screenshot taking 26 s (D3, 2026-12-01). */
    current->patient_io = 1;
    v = vol_of(r->drive);
    if (!v) {
        ksnprintf(r->why, sizeof r->why, "The drive went away");
        r->state = DFR_FAILED;
    } else {
        kmutex_lock(&r->mx);
        fsv_locked(v, begin, r);
        kmutex_unlock(&r->mx);
    }
    while (v && r->state == DFR_RUNNING) {
        r->where = "run-lock";
        kmutex_lock(&r->mx);
        r->where = "volume-lock";
        if (r->stop) {
            r->stopped = 1;
            e = fsv_locked(v, end, r);
        } else {
            e = fsv_locked(v, step, r);
        }
        kmutex_unlock(&r->mx);
        r->where = "serve";
        serve(r);
        if (r->stopped || e != FDG_MOVED)
            break;
        r->where = "yield";
        thread_yield();                         /* (others run between moves: the bulk priority's way) */
    }
    if (v && r->state == DFR_RUNNING) {
        if (e != FDG_MOVED && e != FDG_DONE) {
            ksnprintf(r->why, sizeof r->why, "A sector couldn't be read or written (%d): the volume is whole", e);
            r->state = DFR_FAILED;
        } else {
            r->state = DFR_DONE;
        }
        kprintf("GLOS-DEFRAG %c: %s moves=%lu clusters=%lu in-pieces=%lu runs=%lu relooks=%lu open=%lu\n",
                'A' + r->drive, r->stopped ? "stopped" : r->state == DFR_DONE ? "done" : "failed", r->d.moves,
                r->d.moved_clusters, r->d.in_pieces, r->d.free_runs, r->d.relooks, r->d.open_left);
    }
    r->finished = 1;
    for (;;) {                                  /* (the run over: its map and names asked for until let go) */
        serve(r);
        f = irq_save();
        if (!r->ask && r->orphan) {
            irq_restore(f);
            break;
        }
        if (!r->ask)
            thread_block(waitq_named(&r->wq, "defrag"));
        irq_restore(f);
    }
    dfr_free(r);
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
    r->where = "start";
    if (!(r->thread = thread_create("defrag", PRIO_BULK, worker, r))) {
        kfree(r);
        ksnprintf(why, room, "No thread for it");
        return 0;
    }
    return r;
}

int dfr_map(struct dfr *r, unsigned char *cells, unsigned long n)
{
    int ok;
    if (r->state == DFR_STARTING || !n)
        return 0;
    kmutex_lock(&r->mx);                        /* (a look again makes the table anew meanwhile) */
    ok = r->d.tab != 0;
    if (ok)
        fdg_map(&r->d, cells, n);
    kmutex_unlock(&r->mx);
    return ok;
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
    if (!r)
        return;
    f = irq_save();
    r->orphan = 1;
    if (!r->finished)
        r->stop = 1;
    thread_wake(&r->wq);                        /* (its thread, waiting with the run over: it frees it) */
    irq_restore(f);
}

/* ---- (D3) a map or a name for an app's call: asked of the run's thread, waited for */

static int ask(struct dfr_ask *k)
{
    struct dfr *r = k->r;
    u32 f;
    if (r->state == DFR_STARTING)
        return -1;
    kmutex_lock(&r->ask_mx);
    k->done = 0;                                /* (k->q zeroed by the caller: no waiters) */
    f = irq_save();
    r->ask = k;
    thread_wake(&r->wq);
    irq_restore(f);
    for (;;) {
        f = irq_save();
        if (!k->done)
            thread_wait(waitq_named(&k->q, "defrag"), timer_ticks() + 512);
        irq_restore(f);
        if (k->done)
            break;
    }
    kmutex_unlock(&r->ask_mx);
    return k->result;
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
