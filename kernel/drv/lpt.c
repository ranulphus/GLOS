/* The parallel ports' printers (lpt.h; 2026-12-11). The standard port's three registers: data (base), status
 * (base + 1: 80h not BUSY, 40h ACK low, 20h out of paper, 10h selected, 08h no ERROR), control (base + 2: 01h STROBE
 * on, 04h not INIT, 08h SELECT IN on; the BIOS's own sense of each). A byte: the printer's state looked at, BUSY
 * waited for, the byte put on the data lines, STROBE pulsed. The wait is the caller's thread's: a DOS call's (the
 * system VM's or a machine's, both made with interrupts on, as their disks' waits are) looks a few times, then
 * sleeps a tick at a time, so a slow printer holds only its writer, never the system or the mixer. Called with
 * interrupts off (no caller is) it counts its looks instead of ticks, and gives up as not ready: it never spins
 * on a clock that doesn't move. No interrupt is used and nothing is queued: a spooler can come later. */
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

static struct {
    char who[12];                       /* "" free; "plip"; "printing" */
    u32 uses;                           /* printing's writers at once (each holds it while it writes) */
} own[3];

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

const char *lpt_holder(u32 n) { return n >= 1 && n <= 3 ? own[n - 1].who : ""; }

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
    if (!ints_on())
        return n < ticks * 64u;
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

int lpt_write(u32 n, const u8 *b, u32 len, u32 *done, u32 wait_ms)
{
    u16 base = lpt_base(n);
    u32 i, wait = wait_ms * 1024u / 1000u + 1;
    int r;
    *done = 0;
    if (!base)
        return LPT_E_NONE;
    if ((r = lpt_claim(n, "printing")) != LPT_OK)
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
    lpt_release(n, "printing");
    if (r != LPT_OK)
        kprintf("GLOS-LPT lpt%u stopped why=%02x after=%u status=%02x\n", n, (unsigned)r, *done,
                (unsigned)inb((u16)(base + 1)));
    return r;
}

/* GLOS's DOS's printer (dos21.h: print), the system VM's and every machine's: LPT n, waiting up to 10 s a byte. */
int lpt_print(void *ctx, unsigned n, const unsigned char *b, unsigned long len, unsigned long *did)
{
    u32 got = 0;
    int r;
    (void)ctx;
    r = lpt_write(n, b, (u32)len, &got, 10000);
    *did = got;
    return r == LPT_E_NONE ? LPT_E_NOT_READY : r;       /* (no such port: not ready, as the BIOS's time-out says it) */
}
