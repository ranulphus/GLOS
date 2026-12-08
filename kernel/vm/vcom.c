/* A DOS program's serial port: a virtual 16550A (vcom.h; usb-plan.md U9, 2026-12-06). Pure state: the machine
 * (ndm.c) or the system VM traps the port's eight addresses and hands each access here with GLOS's tick; the
 * back end (vcom_ops) is the wire.
 *
 * The transmitter: a FIFO of 16 (1 with the FIFOs off) before the shift register, whose byte is tx[txh]. A paced
 * back end takes the shift register's byte when a character's time has gone (start bit, word, parity, stop bits
 * at the speed of the divisor), then the next moves down: "transmitter holding register empty" (LSR bit 5) is
 * set while no byte waits behind the shift register's, "transmitter empty" (bit 6) once that has gone too. A
 * back end that is not paced (the log's) takes each byte as it is written. The receiver: bytes are taken from the
 * back end only while the FIFO has room, so a slow reader leaves them with the back end (its own buffer, its own
 * flow control) rather than losing them, and, paced, no faster than the speed set. */
#include <string.h>

#include "vcom.h"

static const u8 triggers[4] = {1, 4, 8, 14};

static unsigned tx_room(const struct vcom *c) { return (c->fifo ? VCOM_FIFO : 1u) + 1u; }
static unsigned rx_room(const struct vcom *c) { return c->fifo ? VCOM_FIFO : 1u; }
static int loopback(const struct vcom *c) { return (c->mcr & 0x10) != 0; }

static unsigned char_bits(u8 lcr)
{
    unsigned word = 5u + (lcr & 3u);
    return 1u + word + ((lcr & 0x08) ? 1u : 0u) + ((lcr & 0x04) ? 2u : 1u);   /* (1.5 stop bits as 2) */
}

u32 vcom_baud(const struct vcom *c)
{
    u32 div = (u32)c->dll | (u32)c->dlm << 8, b;
    if (c->baud)
        return c->baud;
    b = 115200u / (div ? div : 65536u);
    return b ? b : 1u;
}

/* A tick's worth of the line, in 65536ths of a character (1024 ticks a second). */
static u32 per_tick(const struct vcom *c)
{
    u32 inc = vcom_baud(c) * 64u / char_bits(c->lcr);
    return inc ? inc : 1u;
}

/* The receive FIFO's time-out: 4 characters' time with nothing come and nothing read, at least a tick. */
static u32 timeout_ticks(const struct vcom *c)
{
    u32 t = (4u * char_bits(c->lcr) * 1024u + vcom_baud(c) - 1u) / vcom_baud(c);
    return t ? t : 1u;
}

static void rx_push(struct vcom *c, u8 b)
{
    if (c->rxn >= rx_room(c)) {
        c->lsr_err |= 0x02;                     /* (overrun: the byte lost) */
        c->overruns++;
        return;
    }
    c->rx[(c->rxh + c->rxn) % VCOM_FIFO] = b;
    c->rxn++;
    c->rx_at = c->at;
}

/* The highest interrupt waiting that IER lets through, as IIR's bits 0-3 (1: none). */
static u8 cause(const struct vcom *c)
{
    if ((c->ier & 0x04) && (c->lsr_err & 0x1E))
        return 0x06;
    if ((c->ier & 0x01) && c->rxn) {
        if (!c->fifo || c->rxn >= c->trigger)
            return 0x04;
        if (c->at - c->rx_at >= timeout_ticks(c))
            return 0x0C;
    }
    if ((c->ier & 0x02) && c->thre_ip)
        return 0x02;
    if ((c->ier & 0x08) && (c->msr & 0x0F))
        return 0x00;
    return 0x01;
}

/* The line to the PIC: up while an interrupt waits and OUT2 lets it out (not in loopback, where the outputs are
   the chip's own); each rise is an edge. */
static void update_irq(struct vcom *c)
{
    u8 up = (c->mcr & 0x08) && !loopback(c) && cause(c) != 0x01;
    if (up && !c->level && c->irq)
        c->irq(c->owner);
    c->level = up;
}

static void update_modem(struct vcom *c)
{
    u8 m, was = c->msr & 0xF0, d = 0;
    if (loopback(c))                            /* (RTS to CTS, DTR to DSR, OUT1 to RI, OUT2 to DCD) */
        m = (u8)(((c->mcr & 0x02) ? 0x10 : 0) | ((c->mcr & 0x01) ? 0x20 : 0) | ((c->mcr & 0x04) ? 0x40 : 0)
                 | ((c->mcr & 0x08) ? 0x80 : 0));
    else
        m = (u8)((c->ops && c->ops->modem ? c->ops->modem(c->ctx) : 0xB0) & 0xF0);
    if ((m ^ was) & 0x10)
        d |= 0x01;
    if ((m ^ was) & 0x20)
        d |= 0x02;
    if ((was & 0x40) && !(m & 0x40))            /* (RI's trailing edge) */
        d |= 0x04;
    if ((m ^ was) & 0x80)
        d |= 0x08;
    c->msr = (u8)(m | (c->msr & 0x0F) | d);
}

/* The shift register's byte onto the wire (or back to the receiver, in loopback): 0 if the back end is full. */
static int send_one(struct vcom *c)
{
    u8 b = c->tx[c->txh];
    if (loopback(c))
        rx_push(c, b);
    else if (!c->ops || !c->ops->put || c->ops->put(c->ctx, &b, 1) == 0)
        return 0;
    c->txh = (u8)((c->txh + 1) % (VCOM_FIFO + 1));
    c->txn--;
    c->txc++;
    if (c->txn == 1)                            /* (the holding register empty again: an interrupt owed) */
        c->thre_ip = 1;
    return 1;
}

static int paced(const struct vcom *c) { return loopback(c) || (c->ops && c->ops->paced); }

static void clock(struct vcom *c, u32 now)
{
    u32 dt = now - c->at, inc;
    unsigned room, n, got, i;
    u8 buf[VCOM_FIFO];

    c->at = now;
    if (dt > 1024)
        dt = 1024;
    inc = per_tick(c);
    if (c->txn && paced(c)) {
        c->tcredit += dt * inc;
        while (c->txn && c->tcredit >= 65536u && send_one(c))
            c->tcredit -= 65536u;
        if (!c->txn || c->tcredit > 65536u)     /* (an idle line, or a back end that is full: no burst after) */
            c->tcredit = c->txn ? 65536u : 0;
    }
    while (c->txn && !paced(c) && send_one(c))
        ;
    if (loopback(c))
        return;
    room = rx_room(c) - c->rxn;
    if (c->ops && c->ops->paced) {
        c->rcredit += dt * inc;
        if (c->rcredit > (u32)rx_room(c) << 16)
            c->rcredit = (u32)rx_room(c) << 16;
        n = c->rcredit >> 16;
        if (n > room)
            n = room;
    } else
        n = room;
    if (n && c->ops && c->ops->get) {
        got = c->ops->get(c->ctx, buf, n);
        for (i = 0; i < got; i++)
            rx_push(c, buf[i]);
        if (c->ops->paced) {
            c->rcredit = got < n ? 0 : c->rcredit - ((u32)got << 16);  /* (none waiting: no burst saved up) */
            if (c->rcredit > 65536u)            /* (a full FIFO: the wire's next byte waits, no more after it) */
                c->rcredit = 65536u;
        }
    }
    if (c->ops && c->ops->errors)
        c->lsr_err |= (u8)(c->ops->errors(c->ctx) & 0x1E);
}

/* The divisor or the frame changed: the back end told (the speed it really set paces the line from now; one it
   can't do leaves the divisor's). Not while the divisor latch is open (DLAB): a program setting its speed writes
   LCR 80h, the divisor's two bytes, then its frame, and each step would be a setting of a USB adapter's own (5N1,
   then the new speed, then 8N1): the owner's PL2303 spoiled the next byte sent after such a change (bench A,
   2026-12-08). The back end is told once, when the latch closes, and not again for the same speed and frame. */
static void tell_speed(struct vcom *c)
{
    u32 got = 0, baud, kept = c->baud;
    u8 lcr = (u8)(c->lcr & 0x3F);

    if (c->lcr & 0x80) {
        c->speed_owed = 1;
        return;
    }
    c->speed_owed = 0;
    c->baud = 0;                                /* (the divisor's speed, not the back end's last) */
    baud = vcom_baud(c);
    if (c->told_baud == baud && c->told_lcr == lcr) {
        c->baud = kept;
        return;
    }
    c->told_baud = baud, c->told_lcr = lcr;
    if (c->ops && c->ops->set && c->ops->set(c->ctx, baud, lcr, &got) == 0 && got)
        c->baud = got;
}

void vcom_init(struct vcom *c, const struct vcom_ops *ops, void *ctx, void (*irq)(void *owner), void *owner, u32 now)
{
    memset(c, 0, sizeof *c);
    c->ops = ops, c->ctx = ctx, c->irq = irq, c->owner = owner;
    c->at = c->rx_at = now;
    c->dll = 12, c->lcr = 0x03;                 /* (9600 baud, 8N1: a BIOS's own after INT 14h AH=0 E3h) */
    c->told_baud = 9600, c->told_lcr = 0x03;    /* (as the back ends open their lines: ndm.c's real_open, usb_open) */
    c->trigger = 1;
    update_modem(c);
    c->msr &= 0xF0;
}

void vcom_poll(struct vcom *c, u32 now)
{
    clock(c, now);
    update_modem(c);
    update_irq(c);
}

int vcom_due(const struct vcom *c)
{
    return c->txn || ((c->ier & 0x01) && c->fifo && c->rxn && c->rxn < c->trigger);
}

void vcom_out(struct vcom *c, unsigned reg, u8 v, u32 now)
{
    u8 old;

    clock(c, now);
    switch (reg & 7) {
    case 0:
        if (c->lcr & 0x80) {
            c->dll = v;
            tell_speed(c);
            break;
        }
        c->thre_ip = 0;
        if (c->txn >= tx_room(c)) {             /* (written over a full FIFO: lost, as on the chip) */
            c->overruns++;
            break;
        }
        if (!c->txn)
            c->tcredit = 0;                     /* (a character's time from now) */
        c->tx[(c->txh + c->txn) % (VCOM_FIFO + 1)] = v;
        c->txn++;
        while (c->txn && !paced(c) && send_one(c))
            ;
        if (c->txn <= 1)                        /* (straight into the shift register: the holding one empty) */
            c->thre_ip = 1;
        break;
    case 1:
        if (c->lcr & 0x80) {
            c->dlm = v;
            tell_speed(c);
            break;
        }
        old = c->ier;
        c->ier = v & 0x0F;
        if (!(old & 0x02) && (c->ier & 0x02) && c->txn <= 1)
            c->thre_ip = 1;                     /* (the 16550A's: "empty" told at once when it is asked for) */
        break;
    case 2:
        old = c->fifo;
        c->fifo = v & 1;
        if ((v & 0x02) || old != c->fifo)
            c->rxn = 0, c->rxh = 0;
        if (((v & 0x04) || old != c->fifo) && c->txn > 1)
            c->txn = 1;                         /* (the shift register's byte still goes) */
        c->trigger = c->fifo ? triggers[v >> 6] : 1;
        break;
    case 3:
        old = c->lcr;
        c->lcr = v;
        if ((old & 0x3F) != (v & 0x3F) || ((old & 0x80) && !(v & 0x80) && c->speed_owed))
            tell_speed(c);                      /* (a changed frame; or the latch closed with a speed owed) */
        if (((old ^ v) & 0x40) && !loopback(c) && c->ops && c->ops->brk)
            c->ops->brk(c->ctx, (v & 0x40) != 0);
        break;
    case 4:
        c->mcr = v & 0x1F;
        if (!loopback(c) && c->ops && c->ops->lines)
            c->ops->lines(c->ctx, (u8)(c->mcr & 0x03));
        break;
    case 7:
        c->scr = v;
        break;
    default:                                    /* (LSR and MSR: read only) */
        break;
    }
    update_modem(c);
    update_irq(c);
}

u8 vcom_in(struct vcom *c, unsigned reg, u32 now)
{
    u8 v = 0xFF;

    clock(c, now);
    update_modem(c);
    switch (reg & 7) {
    case 0:
        if (c->lcr & 0x80) {
            v = c->dll;
            break;
        }
        v = 0;
        if (c->rxn) {
            v = c->rx[c->rxh];
            c->rxh = (u8)((c->rxh + 1) % VCOM_FIFO);
            c->rxn--;
            c->rxc++;
            c->rx_at = now;
        }
        break;
    case 1:
        v = (c->lcr & 0x80) ? c->dlm : c->ier;
        break;
    case 2:
        v = cause(c);
        if (v == 0x02)
            c->thre_ip = 0;                     /* (told: the reading of IIR ends it) */
        v |= c->fifo ? 0xC0 : 0;
        break;
    case 3:
        v = c->lcr;
        break;
    case 4:
        v = c->mcr;
        break;
    case 5:
        v = (u8)((c->rxn ? 0x01 : 0) | c->lsr_err | (c->txn <= 1 ? 0x20 : 0)
                 | (c->txn == 0 && (loopback(c) || !c->ops || !c->ops->tx_empty || c->ops->tx_empty(c->ctx)) ? 0x40 : 0)
                 | (c->fifo && (c->lsr_err & 0x1E) ? 0x80 : 0));
        c->lsr_err = 0;
        break;
    case 6:
        v = c->msr;
        c->msr &= 0xF0;
        break;
    case 7:
        v = c->scr;
        break;
    }
    update_irq(c);
    return v;
}

/* ---- the null-modem pair ---- */

static unsigned pipe_put(void *ctx, const u8 *b, unsigned n)
{
    struct vcom_pipe_end *p = ((struct vcom_pipe_end *)ctx)->peer;
    unsigned i;
    for (i = 0; i < n && p->n < sizeof p->ring; i++, p->n++)
        p->ring[(p->h + p->n) % sizeof p->ring] = b[i];
    return i;
}

static unsigned pipe_get(void *ctx, u8 *b, unsigned n)
{
    struct vcom_pipe_end *e = ctx;
    unsigned i;
    for (i = 0; i < n && e->n; i++, e->n--) {
        b[i] = e->ring[e->h];
        e->h = (u16)((e->h + 1) % sizeof e->ring);
    }
    return i;
}

static void pipe_lines(void *ctx, u8 mcr) { ((struct vcom_pipe_end *)ctx)->mcr = mcr; }

static u8 pipe_modem(void *ctx)
{
    u8 pm = ((struct vcom_pipe_end *)ctx)->peer->mcr;
    return (u8)(((pm & 0x02) ? 0x10 : 0) | ((pm & 0x01) ? 0xA0 : 0));
}

const struct vcom_ops vcom_pipe_ops = {pipe_put, pipe_get, 0, 0, pipe_lines, pipe_modem, 0, 0, 1, 0};

void vcom_pipe_join(struct vcom_pipe_end *a, struct vcom_pipe_end *b)
{
    memset(a, 0, sizeof *a);
    memset(b, 0, sizeof *b);
    a->peer = b, b->peer = a;
}
