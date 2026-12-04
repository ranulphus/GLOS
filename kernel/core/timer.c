/* The kernel clock: the RTC periodic interrupt (IRQ 8), 1024 Hz. Its handler
 * reads register C every time: a real MC146818 stops interrupting until C is
 * read, 86Box does not (supervisor.md §8.1, V86TEST case Q). PIT channel 0 is
 * never touched; channel 2 times the measurement.
 *
 * A tick is lost whenever interrupts stay off for a millisecond, and a log
 * line to COM1 takes that for every 11 characters (115200 baud, written
 * there and then). The PC's timer loses nothing in such a time: its period
 * is 55 ms. So while it runs as GLOS keeps it (no session has its ports),
 * each of its interrupts checks the count: 56.24 ticks should have passed
 * since the last (with how late each was taken, which its counter tells),
 * and what is missing is added (M6: GLOS apps read this clock beside the
 * BIOS's, which the PC's timer drives). */
#include "arch.h"
#include "io.h"
#include "kprintf.h"
#include "sched.h"
#include "timer.h"
#include "uart.h"
#include "pmc.h"

static volatile u32 ticks, spurious_c;
static u8 rtc_a, rtc_b;
static void (*tick_hook)(struct trapframe *tf, u8 c);

void pic_init(u8 master_base, u8 slave_base, u16 mask)
{
    outb(0x20, 0x11); outb(0xA0, 0x11);         /* ICW1: edge, cascade, ICW4 follows */
    outb(0x21, master_base); outb(0xA1, slave_base);
    outb(0x21, 0x04); outb(0xA1, 0x02);         /* slave on IRQ 2 */
    outb(0x21, 0x01); outb(0xA1, 0x01);         /* 8086 mode, normal EOI */
    pic_set_mask(mask);
}

void pic_set_mask(u16 mask)
{
    outb(0x21, (u8)mask);
    outb(0xA1, (u8)(mask >> 8));
}

/* A register's index then its data, with no interrupt between: the RTC's own handler leaves the index at 0Ch,
   and code it came between would read or write register C instead of its own (GLOS, 2026-12-04). */
static u8 cmos(u8 reg)
{
    u32 f = irq_save();
    u8 v;

    outb(0x70, reg);
    v = inb(0x71);
    irq_restore(f);
    return v;
}

static void cmos_set(u8 reg, u8 v)
{
    u32 f = irq_save();

    outb(0x70, reg);
    outb(0x71, v);
    irq_restore(f);
}

/* The RTC's interrupts counted as they come (not the tick, which the PIT's check moves on by itself), and the
   watch on them from IRQ 0. The MC146818 raises IRQ 8 and holds it up until register C is read; one left up
   without a new edge, and the PIC, edge-triggered, sees no more: GLOS's tick stops and with it everything timed
   by it. The 486 under two SFTP transfers at once, 2026-12-04: no ping, no IRQ 8 or 10 while IRQ 0 went on,
   the real PICs idle and register C D0h; read, it gave the ticks back at once. So IRQ 0 reads C when no RTC
   interrupt has come across two PIT interrupts of GLOS's own (110 ms), or 64 of a program's PIT. */
static u32 rtc_n, watch_n, watch_seen, rearms;
static u8 stalled;                              /* (glos rtcstall, /SELFTEST: the RTC's interrupts ignored until
                                                   register C is read, as the 486's stopped coming: 86Box's RTC
                                                   interrupts again with C unread, so a lost edge is acted) */

void timer_rtc_stall(void) { stalled = 1; }

static void rtc_watch(int ours)
{
    u8 c;

    if (rtc_n != watch_n) {
        watch_n = rtc_n;
        watch_seen = 0;
        return;
    }
    if (++watch_seen < (ours ? 2u : 64u))
        return;
    watch_seen = 0;
    c = cmos(0x0C);
    stalled = 0;
    if (rearms++ < 8)
        kprintf("GLOS-WARN rtc-rearm c=%02x n=%u: the RTC's interrupt had stopped (register C read)\n", c, rearms);
}

static void rtc_irq(struct trapframe *tf)
{
    u8 c;

    if (stalled)                                /* (the test's lost edge: none of them counts till C is read) */
        return;
    rtc_n++;
    PROF(PS_CMOS, c = cmos(0x0C));
    if (c & 0x40) {                             /* PF: a periodic interrupt */
        ticks++;
        PROF(PS_STICK, sched_tick());
        PROF(PS_SWATCH, sched_watch(tf));
    } else {
        spurious_c++;
    }
    if (tick_hook)
        PROF(PS_HOOK, tick_hook(tf, c));
}

void timer_set_hook(void (*fn)(struct trapframe *tf, u8 c)) { tick_hook = fn; }
u8 rtc_read(u8 reg) { return cmos(reg); }
void rtc_write(u8 reg, u8 v) { cmos_set(reg, v); }
u8 timer_found_a(void) { return rtc_a; }
u8 timer_found_b(void) { return rtc_b; }

/* Register B as the program wants it but with the kernel's PIE: only SET,
   SQWE, DM, 24/12 and DSE reach the chip (supervisor.md §10). */
void timer_write_b(u8 b) { cmos_set(0x0B, (u8)((b & 0x8F) | 0x40)); }

/* Direct mode (supervisor.md §9.7): protected-mode code at IOPL 3 reaches
   the RTC itself. When register A's rate or B's PIE is no longer the
   kernel's, the kernel's go back (B's other bits as the program left them)
   and 1 is returned, with what the program had written in *a and *b. */
int timer_reclaim(u8 *a, u8 *b)
{
    u8 ra = cmos(0x0A), rb = cmos(0x0B);
    if ((ra & 0x7F) == 0x26 && (rb & 0x40))
        return 0;
    *a = (u8)(ra & 0x7F);
    *b = rb;
    cmos_set(0x0A, 0x26);
    timer_write_b(rb);
    (void)cmos(0x0C);
    return 1;
}

void timer_start(void)
{
    rtc_a = cmos(0x0A);
    rtc_b = cmos(0x0B);
    set_irq_handler(8, rtc_irq);
    cmos_set(0x0A, 0x26);                       /* 32.768 kHz base, rate 6: 1024 Hz */
    cmos_set(0x0B, (u8)(rtc_b | 0x40));         /* PIE */
    (void)cmos(0x0C);
}

void timer_stop(void) { timer_stop_to(rtc_a, rtc_b); }

void timer_stop_to(u8 a, u8 b)
{
    cmos_set(0x0B, b);
    cmos_set(0x0A, a);
    (void)cmos(0x0C);
    set_irq_handler(8, NULL);
}

/* The PC's timer interrupted (IRQ 0; interrupts off). ours: it runs as GLOS
   keeps it, mode 2 with count FFFFh. */
static u32 pit_n, pit_base, caught_up, win_at, win_n;
static u8 pit_on, pit_off;

void timer_pit_irq(int ours)
{
    u32 want, late;
    s32 behind;
    rtc_watch(ours);
    uart_watch();                               /* (the cable's and an app's serial lines: a lost edge, drv/uart.c) */
    if (!ours) {                                /* (a session: the check starts again after it) */
        pit_on = pit_off = 0;
        return;
    }
    if (pit_off)
        return;
    outb(0x43, 0x00);                           /* how long ago it interrupted: the counter began again then */
    late = inb(0x40);
    late = (0xFFFF - (late | (u32)inb(0x40) << 8)) / 1165;      /* (1165 counts to a tick) */
    if (!pit_on || pit_n >= 0x1000000) {        /* from here */
        pit_on = 1;
        pit_n = 0;
        pit_base = ticks - late;
        return;
    }
    pit_n++;                                    /* 65535 * 1024 / 1193182 = 56.2428 ticks each */
    want = pit_base + pit_n * 56 + (u32)(((unsigned long long)pit_n * 1042614360ull) >> 32) + late;
    behind = (s32)(want - ticks);
    if (behind >= 2) {                          /* (1: the two clocks' own jitter) */
        if (ticks - win_at >= 1024) {
            win_at = ticks;
            win_n = 0;
        }
        if ((win_n += (u32)behind - 1) > 300) { /* more than interrupts held off could lose: the timer runs fast, */
            pit_off = 1;                        /* left so by a program unseen. No check until a session's end */
            kprintf("GLOS-TIMER check=off behind=%u\n", (u32)behind);     /* has put it right (session.c) */
            return;
        }
        ticks += (u32)behind - 1;
        caught_up += (u32)behind - 1;
    } else if (behind < -8) {                   /* one before this was lost, or the timer was set going again: */
        pit_n = 0;                              /* from here */
        pit_base = ticks - late;
    }
}

u32 timer_caught_up(void) { return caught_up; }

u32 timer_ticks(void) { return ticks; }
u32 timer_spurious(void) { return spurious_c; }

void pit2_wait(void)
{
    u8 g = inb(0x61);
    u32 spin = 0;
    outb(0x61, (u8)((g & ~0x02) | 0x01));       /* gate on, speaker off */
    outb(0x43, 0xB0);                           /* channel 2, lo/hi, mode 0 */
    outb(0x42, 0xFF);
    outb(0x42, 0xFF);
    while (!(inb(0x61) & 0x20) && ++spin < 200000000u) ;
    outb(0x61, g);
}
