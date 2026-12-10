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
}

void vpit_fine(struct vpit *p, u32 counts) { p->fine = counts; }

u32 vpit_tick(struct vpit *p, u32 now)
{
    u32 n = now - p->at, k;

    p->at = now;
    p->fine = 0;
    if (n > 2048)
        n = 2048;
    p->acc += n * (VPIT_HZ / 1024);
    p->frac += n * (VPIT_HZ % 1024);
    p->acc += p->frac >> 10;
    p->frac &= 1023;
    k = p->acc / p->reload;
    p->acc %= p->reload;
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

    if (c >= p->reload)                         /* (2026-12-10) that measure past the period's end before its tick
                                                   is counted (vpit_tick, a millisecond's steps): the end held (a
                                                   count of 1), not a new period begun while the BIOS's tick count
                                                   (0040:006C) hasn't moved on, a whole tick back to DJGPP's uclock
                                                   (PilotIslands' programs in a machine, bench A: 3 to 120 a run;
                                                   CLOCKMON in Loop A: 345 in 20 s, none after) */
        c = p->reload - 1;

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
