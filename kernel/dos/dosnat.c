/* The DOS server's requests on a thread of their own, natively (docs/v1/native-dos.md, hosted mode's end, step 3).
 *
 * Under a native boot the DOS server's requests (kernel/dos/dos.c) are made by the resident stub in the system VM
 * while it idles: each one waits for the VM's thread, and its disk waits are that thread's (patient, its
 * interrupts taken in windows). A user whose calls need nothing of the system VM's DOS but its drives (an SFTP
 * session: every path it sends is a whole one, "C:\...", its home asked once) has them made here instead: GLOS's
 * own DOS (kernel/ndos/dos21.c) over a context of its own, as a machine's (kernel/vm/ndm.c) but with no program
 * and no V86 code, on the system VM's fixed drives (vdos_machine_drives: the volumes, their caches and locks are
 * the same ones), from a kernel thread whose disk waits nap (patient_io). The requests are the DOS server's own
 * (struct dos_req: up to four INT 21h calls, DS or ES DOS_XFER for the transfer buffer, bytes copied in before
 * and out after), so the user posts the same requests to either. A handle or a search is the context's: the user
 * keeps to one side for what it opened there. Floppies, USB disks, CDs and images go to the DOS server as before
 * (machines have them since N6g.2: vdos_machine_all; this worker keeps to the fixed drives).
 *
 * With GLOS's own DOS not up (vdos_init failed) there is no context (dosnat_open: 0) and everything goes to the DOS
 * server. */
#include <string.h>

#include "glos/bootinfo.h"
#include "clock.h"
#include "dosnat.h"
#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "sched.h"
#include "vdos.h"
#include "vm.h"
#include "../ndos/dos21.h"
#include "../ndos/mcb.h"

#define CTX_BYTES   0x18000u                    /* its memory: the DOS area, its chain (tables, environment) */
#define XFER_PARAS  2080u                       /* the transfer buffer: 32 KB of data after SFTP's 512 bytes of paths
                                                   and DTA (sftp.c's DATA_AT), so that a client's 32 KB WRITE is one
                                                   DOS write of 64 sectors. At 32 KB it was 63 and then a lone one,
                                                   which real disks took about 10 s to write (the P3's IDE, the 486's
                                                   BIOS calls): SFTP uploads at 154 ms a sector, 2026-12-03 */

struct dosnat {
    struct dos_m dos;
    unsigned char *mem;
    unsigned xseg;
    struct dos_req *head, *tail;
    struct waitq wq;
    volatile int closing;
    struct thread *t;
};

static void d_out(void *ctx, const char *s, unsigned n) { (void)ctx, (void)s, (void)n; }
static int d_wait(void *ctx) { (void)ctx; return -1; }     /* (no keys: an input call ends at once) */
static void d_idle(void *ctx) { (void)ctx; }

static unsigned long d_now(void *ctx)
{
    u32 local = clock_local();

    (void)ctx;
    return local > 315532800u ? local - 315532800u : 0;        /* (seconds since 1980) */
}

static void run(struct dosnat *x, struct dos_req *q)
{
    unsigned long buf = (unsigned long)x->xseg << 4;
    struct dos_regs86 r;
    u32 k;
    int res, cf = 0;

    vdos_machine_drives(&x->dos);               /* (the system VM's fixed drives as they are now) */
    if (q->in && q->in_len && q->in_at + q->in_len <= XFER_PARAS * 16u)
        memcpy(x->mem + buf + q->in_at, q->in, q->in_len);
    for (k = 0; k < q->n && !cf; k++) {
        const struct dos_regs *in = &q->r[k];

        memset(&r, 0, sizeof r);
        r.ax = in->ax, r.bx = in->bx, r.cx = in->cx, r.dx = in->dx, r.si = in->si, r.di = in->di;
        r.ds = in->ds == DOS_XFER ? x->xseg : in->ds;
        r.es = in->es == DOS_XFER ? x->xseg : in->es;
        r.ss = x->dos.lay.root_psp, r.sp = 0xFE;   /* (its root PSP's own words: nothing here uses a stack) */
        r.flags = 0x0202;
        res = dos21(&x->dos, &r);
        if (res != DOS21_DONE)                  /* (anything that isn't a plain call's answer: refused) */
            r.flags |= 1, r.ax = 1;
        q->r[k].ax = (u16)r.ax, q->r[k].bx = (u16)r.bx, q->r[k].cx = (u16)r.cx, q->r[k].dx = (u16)r.dx;
        q->r[k].si = (u16)r.si, q->r[k].di = (u16)r.di, q->r[k].ds = (u16)r.ds, q->r[k].es = (u16)r.es;
        q->r[k].flags = (u16)r.flags;
        q->ran = k + 1;
        cf = r.flags & 1;
    }
    q->error = cf ? q->r[q->ran - 1].ax : 0;
    if (q->out && q->out_len && q->out_at + q->out_len <= XFER_PARAS * 16u)
        memcpy(q->out, x->mem + buf + q->out_at, q->out_len);
    {
        u32 f = irq_save();

        q->state = DR_DONE;
        if (q->waiter)
            thread_wake(q->waiter);
        else
            dos_kick();
        irq_restore(f);
    }
}

static void worker(void *arg)
{
    struct dosnat *x = arg;
    struct dos_req *q;
    u32 f;

    current->patient_io = 1;                    /* (its disk waits nap with interrupts on: ide.c's k_ms) */
    for (;;) {
        f = irq_save();
        while (!x->head && !x->closing)
            thread_block(waitq_named(&x->wq, "dos"));
        q = x->head;
        if (q) {
            x->head = q->next;
            if (!x->head)
                x->tail = 0;
            q->next = 0;
            q->state = DR_RUNNING;
        }
        irq_restore(f);
        if (!q)
            break;
        run(x, q);
    }
    dos_m_close(&x->dos);                       /* (any file left open: closed, its sharing given back) */
    kfree(x->mem);
    kfree(x);
    thread_exit();
}

struct dosnat *dosnat_open(void)
{
    struct dos_layout lay = dos_layout_machine;
    struct dosnat *x;
    unsigned seg, largest;
    int drive = vm.bi->boot_drive >= 1 && vm.bi->boot_drive <= DOS_DRIVES ? (int)vm.bi->boot_drive - 1 : 2;

    if (!vdos_on())
        return 0;
    if (!(x = kmalloc(sizeof *x)))
        return 0;
    memset(x, 0, sizeof *x);
    if (!(x->mem = kmalloc(CTX_BYTES))) {
        kfree(x);
        return 0;
    }
    memset(x->mem, 0, CTX_BYTES);
    lay.low_top = CTX_BYTES >> 4;
    dos_m_init_env(&x->dos, x->mem, CTX_BYTES, &lay, 0, drive, 437, 0);
    x->dos.out = d_out, x->dos.now = d_now, x->dos.wait = d_wait, x->dos.idle = d_idle, x->dos.ctx = x;
    if (vdos_machine_drives(&x->dos) <= 0
        || dos_mem_alloc(&x->dos.mcb, XFER_PARAS, x->dos.lay.root_psp, &seg, &largest) != 0) {
        kfree(x->mem);
        kfree(x);
        return 0;
    }
    x->xseg = seg;
    if (!(x->t = thread_create("dosnat", PRIO_NORMAL, worker, x))) {
        kfree(x->mem);
        kfree(x);
        return 0;
    }
    return x;
}

int dosnat_has(struct dosnat *x, const char *p)
{
    int k, d;

    if (!x || !p || !p[0] || p[1] != ':')
        return 0;
    k = (p[0] >= 'a' && p[0] <= 'z' ? p[0] - 32 : p[0]) - 'A';
    return k >= 0 && k < DOS_DRIVES && vdos_machine_volume(p, &d) && d == k;   /* (asked of vdos: the worker's
                                                   own table is the worker's to refresh) */
}

u32 dosnat_xfer_size(struct dosnat *x) { (void)x; return XFER_PARAS * 16u; }

int dosnat_post(struct dosnat *x, struct dos_req *q)
{
    u32 f;

    if (!x || !q->n || q->n > DOS_MAX_CALLS)
        return -1;
    q->ran = 0;
    q->error = 0;
    q->next = 0;
    f = irq_save();
    q->state = DR_QUEUED;
    if (x->tail)
        x->tail->next = q;
    else
        x->head = q;
    x->tail = q;
    thread_wake(&x->wq);
    irq_restore(f);
    return 0;
}

void dosnat_close(struct dosnat *x)
{
    u32 f;

    if (!x)
        return;
    f = irq_save();
    x->closing = 1;
    thread_wake(&x->wq);
    irq_restore(f);
}
