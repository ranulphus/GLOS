/* The parallel ports' printers (lpt.h; 2026-12-11). The standard port's three registers: data (base), status
 * (base + 1: 80h not BUSY, 40h ACK low, 20h out of paper, 10h selected, 08h no ERROR), control (base + 2: 01h STROBE
 * on, 04h not INIT, 08h SELECT IN on; the BIOS's own sense of each). A byte: the printer's state looked at, BUSY
 * waited for, the byte put on the data lines, STROBE pulsed. The wait is the caller's thread's: a DOS call's (the
 * system VM's or a machine's, both made with interrupts on, as their disks' waits are) looks a few times, then
 * sleeps a tick at a time, so a slow printer holds only its writer, never the system or the mixer. Called with
 * interrupts off (no caller is) it counts its looks instead of ticks, and gives up as not ready: it never spins
 * on a clock that doesn't move. No interrupt is used and nothing is queued: a spooler can come later.
 *
 * One program prints on a port at a time (GLOS's review, 2026-12-11): its writer is its owner, a machine (all its
 * programs, as one PC's) or a program of the system VM's (its PSP: the apps share that VM's DOS). The owner keeps
 * the port until IDLE after its last byte; another's write is refused at once (LPT_E_HELD), never kept waiting:
 * in the system VM a wait would hold every app's DOS calls (they are made one at a time there). */
#include <string.h>

#include "io.h"
#include "kprintf.h"
#include "lpt.h"
#include "sched.h"
#include "timer.h"
#include "vm.h"

#define ST_NOT_BUSY 0x80u
#define ST_PAPER    0x20u
#define ST_SELECTED 0x10u
#define ST_NO_ERROR 0x08u
#define CT_STROBE   0x01u
#define CT_NOT_INIT 0x04u
#define CT_SELECT   0x08u

#define IDLE (3u * 1024u)               /* a printing owner's hold after its last byte: 3 s of ticks */
#define OFF_LOOKS 2000u                 /* (interrupts off) the looks a wait gives up after: a millisecond or two */

static struct {
    char who[12];                       /* "" free; "plip"; "printing" */
    u32 uses;                           /* PLIP's claims; printing's writes under way */
    const void *ctx;                    /* printing's owner: the DOS's (a machine's) ... */
    u32 tag;                            /* ... and in the system VM the program (its PSP; 0 a whole machine) */
    u32 last;                           /* printing: the tick its last write ended */
} own[3];

static void idle_free(u32 i)            /* (interrupts off) printing's hold over once IDLE has passed */
{
    if (!strcmp(own[i].who, "printing") && !own[i].uses && timer_ticks() - own[i].last > IDLE)
        own[i].who[0] = 0;
}

u16 lpt_base(u32 n)
{
    if (n < 1 || n > 3)
        return 0;
    return (u16)(vm_rd8(0x408 + 2 * (n - 1)) | (u16)vm_rd8(0x409 + 2 * (n - 1)) << 8);
}

int lpt_claim(u32 n, const char *who)
{
    u32 f;
    int r = LPT_OK;
    if (!lpt_base(n))
        return LPT_E_NONE;
    f = irq_save();
    idle_free(n - 1);
    if (own[n - 1].who[0] && strcmp(own[n - 1].who, who))
        r = LPT_E_HELD;
    else {
        strncpy(own[n - 1].who, who, sizeof own[0].who - 1);
        own[n - 1].uses++;
    }
    irq_restore(f);
    return r;
}

void lpt_release(u32 n, const char *who)
{
    u32 f;
    if (n < 1 || n > 3)
        return;
    f = irq_save();
    if (!strcmp(own[n - 1].who, who) && own[n - 1].uses && !--own[n - 1].uses)
        own[n - 1].who[0] = 0;
    irq_restore(f);
}

const char *lpt_holder(u32 n)
{
    u32 f;
    if (n < 1 || n > 3)
        return "";
    f = irq_save();
    idle_free(n - 1);
    irq_restore(f);
    return own[n - 1].who;
}

/* The port taken for a printing owner's write: 0, or LPT_E_HELD (PLIP's, or another owner's still). */
static int claim_print(u32 n, const void *ctx, u32 tag)
{
    u32 f = irq_save();
    int r = LPT_OK;
    idle_free(n - 1);
    if (!own[n - 1].who[0]) {
        strcpy(own[n - 1].who, "printing");
        own[n - 1].ctx = ctx, own[n - 1].tag = tag, own[n - 1].uses = 1;
    } else if (!strcmp(own[n - 1].who, "printing") && own[n - 1].ctx == ctx && own[n - 1].tag == tag) {
        own[n - 1].uses++;
    } else {
        r = LPT_E_HELD;
    }
    irq_restore(f);
    return r;
}

void lpt_owner_gone(const void *ctx, u32 tag)
{
    u32 f = irq_save(), i;
    for (i = 0; i < 3; i++)
        if (!strcmp(own[i].who, "printing") && own[i].ctx == ctx && (tag == LPT_ANY || own[i].tag == tag)
            && !own[i].uses)
            own[i].who[0] = 0;
    irq_restore(f);
}

static void release_print(u32 n)        /* (held IDLE more: the owner's next write follows) */
{
    u32 f = irq_save();
    if (own[n - 1].uses)
        own[n - 1].uses--;
    own[n - 1].last = timer_ticks();
    irq_restore(f);
}

static int ints_on(void)
{
    u32 f;
    __asm__ volatile("pushfl; popl %0" : "=r"(f));
    return (f & 0x200u) != 0;
}

/* A moment's wait, the n-th of one wait: 1 if it may go on, 0 when `ticks` have passed since t0 (or, interrupts off,
   as many looks as ticks would have taken). */
static int wait_more(u32 t0, u32 ticks, u32 n)
{
    static int told;
    if (!ints_on()) {                           /* (no caller should be here: a millisecond or two, said once) */
        if (n >= OFF_LOOKS && !told) {
            told = 1;
            kprintf("GLOS-LPT a wait with interrupts off: given up after %u looks\n", OFF_LOOKS);
        }
        (void)ticks;
        return n < OFF_LOOKS;
    }
    if (timer_ticks() - t0 > ticks)
        return 0;
    if (n >= 32)                                /* (a fast printer is busy for microseconds: looked at first) */
        thread_sleep_until(timer_ticks() + 1);
    return 1;
}

static void settle(u16 base)            /* (a microsecond or so: reads of the status port, the ISA bus's own pace) */
{
    int i;
    for (i = 0; i < 4; i++)
        (void)inb((u16)(base + 1));
}

int lpt_init(u32 n)
{
    u16 base = lpt_base(n);
    u32 t0, k = 0;
    if (!base)
        return LPT_E_NONE;
    outb((u16)(base + 2), CT_SELECT);                   /* INIT low ... */
    t0 = timer_ticks();
    while (wait_more(t0, 2, k++))                       /* (a millisecond and more: printers want 50 us at least) */
        settle(base);
    outb((u16)(base + 2), CT_SELECT | CT_NOT_INIT);     /* ... and up again, selected */
    return LPT_OK;
}

u8 lpt_status(u32 n)
{
    u16 base = lpt_base(n);
    if (!base)
        return 0;
    return (u8)((inb((u16)(base + 1)) & 0xF8u) ^ 0x48u);       /* (as the BIOS gives it: ACK and ERROR the right way up) */
}

/* Why the printer can't take a byte now, from its status port (0: it can, once it isn't busy). */
static int why_not(u8 st)
{
    if (st & ST_PAPER)
        return LPT_E_PAPER;
    if (!(st & ST_SELECTED))
        return LPT_E_NOT_READY;
    if (!(st & ST_NO_ERROR))
        return LPT_E_FAULT;
    return LPT_OK;
}

int lpt_write(u32 n, const void *ctx, u32 tag, const u8 *b, u32 len, u32 *done, u32 wait_ms)
{
    u16 base = lpt_base(n);
    u32 i, wait = wait_ms * 1024u / 1000u + 1;
    int r;
    *done = 0;
    if (!base)
        return LPT_E_NONE;
    if ((r = claim_print(n, ctx, tag)) != LPT_OK)
        return r;
    outb((u16)(base + 2), CT_SELECT | CT_NOT_INIT);     /* (selected, STROBE off, as the BIOS leaves it) */
    for (i = 0; i < len; i++) {
        u32 t0 = timer_ticks(), k = 0;
        u8 st;
        for (;;) {                                      /* the printer's state, and BUSY waited for */
            st = inb((u16)(base + 1));
            if ((r = why_not(st)) != LPT_OK)
                goto out;
            if (st & ST_NOT_BUSY)
                break;
            if (!wait_more(t0, wait, k++)) {
                r = LPT_E_NOT_READY;                    /* (busy longer than the wait: as not ready) */
                goto out;
            }
        }
        outb(base, b[i]);
        settle(base);
        outb((u16)(base + 2), CT_SELECT | CT_NOT_INIT | CT_STROBE);
        settle(base);
        outb((u16)(base + 2), CT_SELECT | CT_NOT_INIT);
        (*done)++;
    }
    r = LPT_OK;
out:
    release_print(n);
    if (r != LPT_OK)
        kprintf("GLOS-LPT lpt%u stopped why=%02x after=%u status=%02x\n", n, (unsigned)r, *done,
                (unsigned)inb((u16)(base + 1)));
    return r;
}

/* GLOS's DOS's printer (dos21.h: print): LPT n, waiting up to 10 s a byte. A machine's (lpt_print: the machine is
   the owner, ctx its DOS's) or the system VM's (lpt_print_psp: each program its own, by its PSP). */
static int print_as(void *ctx, u32 tag, unsigned n, const unsigned char *b, unsigned long len, unsigned long *did)
{
    u32 got = 0;
    int r = lpt_write(n, ctx, tag, b, (u32)len, &got, 10000);
    *did = got;
    return r == LPT_E_NONE ? LPT_E_NOT_READY : r;       /* (no such port: not ready, as the BIOS's time-out says it) */
}

int lpt_print(void *ctx, unsigned n, unsigned psp, const unsigned char *b, unsigned long len, unsigned long *did)
{
    (void)psp;
    return print_as(ctx, 0, n, b, len, did);
}

int lpt_print_psp(void *ctx, unsigned n, unsigned psp, const unsigned char *b, unsigned long len, unsigned long *did)
{
    return print_as(ctx, psp ? psp : 0xFFFFu, n, b, len, did);
}

void lpt_print_end(void *ctx, unsigned psp) { (void)psp; lpt_owner_gone(ctx, 0); }
void lpt_print_end_psp(void *ctx, unsigned psp) { lpt_owner_gone(ctx, psp ? psp : 0xFFFFu); }
