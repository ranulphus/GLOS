/* A native machine's virtual 8254 channel 0 (vpit.h). */
#include "vpit.h"

void vpit_reset(struct vpit *p, u32 now)
{
    p->mode = 2;                                /* (N6g.5: as GLOS keeps the PC's own, mode 2 counting by ones, the
                                                   system VM's programs' timing by it the machines' too: JOYTEST) */
    p->access = 3;
    p->wr_hi = p->rd_hi = p->latched = 0;
    p->wr_lo = 0;
    p->latch = 0;
    p->reload = 0x10000;
    p->acc = p->frac = 0;
    p->at = now;
    p->fine = 0;
    p->early = p->carry = p->hold = 0;
}

void vpit_fine(struct vpit *p, u32 counts) { p->fine = counts; p->hold = 0; }

void vpit_hold(struct vpit *p) { p->hold = 1; }

/* (ROSS, 2026-12-14) The periods given already and not yet counted by a tick: early ones since it, and those carried
   from before it (a measure ahead of the tick's own counting, as the 486's by channel 2 is). Both are past for the
   BIOS's tick count, so neither is given again (vpit_due) nor read as still to come (count). */
static u32 given(const struct vpit *p) { return p->early + p->carry; }

u32 vpit_due(struct vpit *p)
{
    u32 n, g, d;
    if (p->hold)
        return 0;
    n = (p->acc + p->fine) / p->reload;
    g = given(p);
    if (n <= g)
        return 0;
    d = n - g;
    p->early += d;
    return d;
}

int vpit_wraps(const struct vpit *p) { return !p->hold && (p->acc + p->fine) / p->reload > given(p); }

u32 vpit_tick(struct vpit *p, u32 now)
{
    u32 n = now - p->at, k;

    p->at = now;
    p->fine = 0;
    p->hold = 0;
    if (n > 2048)
        n = 2048;
    p->acc += n * (VPIT_HZ / 1024);
    p->frac += n * (VPIT_HZ % 1024);
    p->acc += p->frac >> 10;
    p->frac &= 1023;
    k = p->acc / p->reload;
    p->acc %= p->reload;
    p->carry += p->early;                       /* (those given early: not again) */
    p->early = 0;
    if (k >= p->carry) {
        k -= p->carry;
        p->carry = 0;
    } else {
        p->carry -= k;
        k = 0;
    }
    return k;
}

u32 vpit_until(const struct vpit *p)
{
    u32 left = p->reload - p->acc, t = (left * 1024 + VPIT_HZ - 1) / VPIT_HZ;  /* (65536 * 1024 fits in 32 bits) */

    return t ? t : 1;
}

/* The counter now. */
static u16 count(const struct vpit *p)
{
    u32 c = p->acc + p->fine;                   /* (N6g.5: its caller's measure since the tick too) */

    if (p->hold)                                /* (N6g.6b, vpit_hold: another thread's read while the period's
                                                   interrupt is owed: its end, so the BIOS's tick is never behind) */
        c = p->reload - 1;
    else if (c / p->reload < given(p))         /* (ROSS, 2026-12-14) a period given before the measure reached it
                                                   (a tick's counting behind the measure that gave it, the 486's):
                                                   at that period's start until the measure catches up, never back
                                                   before it - the BIOS's tick has counted it (CLOCKMON in a 486's
                                                   machine: uclock 11 to 15 steps back in 30 s without this) */
        c = 0;
    else                                        /* (2026-12-14) past the period's end: wrapped, as a PIT's count
                                                   does, its interrupt given at once by the caller (vpit_due) so
                                                   that the BIOS's tick isn't behind it. Until then (2026-12-10's
                                                   way) the count stood at 1 for the rest of the kernel's tick: on
                                                   the 486 at 1000 Hz (a period a little over a tick) half of all
                                                   reads read 1, two reads apart the same (nddev's count=stuck) */
        c %= p->reload;

    if (p->mode == 3) {                         /* a square wave counts down twice a period, by twos */
        c *= 2;
        if (c >= p->reload)
            c -= p->reload;
        return (u16)((p->reload - c) & ~1u);
    }
    return (u16)(p->reload - c);
}

static void latch(struct vpit *p)
{
    p->latch = count(p);
    p->latched = p->access == 3 ? 2 : 1;
    p->rd_hi = p->access == 2;
}

u8 vpit_read(struct vpit *p)
{
    u8 v;

    if (!p->latched)                            /* not latched: the count as it is, for both bytes */
        latch(p);
    v = p->rd_hi ? (u8)(p->latch >> 8) : (u8)p->latch;
    p->rd_hi = !p->rd_hi && p->access == 3;
    p->latched--;
    return v;
}

static void load(struct vpit *p, u32 c, u32 now)
{
    p->reload = c ? c : 0x10000;
    p->acc = p->frac = 0;
    p->at = now;
    p->fine = 0;
    p->early = p->carry = p->hold = 0;
}

void vpit_write(struct vpit *p, u8 v, u32 now)
{
    switch (p->access) {
    case 1:
        load(p, v, now);
        break;
    case 2:
        load(p, (u32)v << 8, now);
        break;
    default:
        if (!p->wr_hi) {
            p->wr_lo = v;
            p->wr_hi = 1;
        } else {
            p->wr_hi = 0;
            load(p, p->wr_lo | (u32)v << 8, now);
        }
    }
}

void vpit_control(struct vpit *p, u8 v)
{
    if (v >> 6)                                 /* channels 1 and 2, the read-back command: not the machine's */
        return;
    if (!(v & 0x30)) {                          /* the counter latch */
        if (!p->latched)
            latch(p);
        return;
    }
    p->access = (v >> 4) & 3;
    p->mode = ((v >> 1) & 3) == 3 ? 3 : 2;
    p->wr_hi = p->rd_hi = 0;
    p->latched = 0;
}
