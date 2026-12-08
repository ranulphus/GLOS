/* USB RS232 adapters as GLOS's lines (usbline.h; U9: docs/v1/usb-plan.md). A ring each way. Bytes in come from the
 * adapter's IN pipe (uhci.c's pipes_poll, the USB thread), which is left unarmed while the receive ring has no room
 * for another packet: the bytes stay with the adapter and its flow control, not lost here. Bytes out go a packet at a
 * time from the adapter's second pipe slot, started and looked at again in the thread's rounds (usbline_service),
 * so that receiving never stops for sending. Its settings (speed, frame, flow, DTR and RTS, a break) are requests
 * the thread sends (usbser.c makes them), asked for here from any thread and at any time. */
#include <string.h>

#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "sched.h"
#include "timer.h"
#include "usb.h"
#include "usbhc.h"
#include "usbline.h"
#include "usbser.h"

#define RX 4096u                                /* (powers of two: the rings' counts run free) */
#define TX 2048u

struct uline {
    u8 used, open, gone;                        /* an adapter has the number; open; pulled out while open */
    int dev, kind;                              /* uhci.c's device; usbser's kind */
    u32 maxp, where;                            /* its IN's packet size; its place on the bus */
    struct usbser_cfg cfg;                      /* (changed with interrupts off: the thread copies it so) */
    volatile u32 want, sent;                    /* its settings asked for, and sent (counts: sent == want, all sent) */
    volatile u8 opening;                        /* the opening requests too, with the next sending */
    volatile signed char sent_r;                /* the last sending's: 0 taken, -1 refused */
    u8 *rx, *tx;                                /* (kmalloc's, RX + TX, while it has the number: not the kernel's
                                                   image, whose 3 MB are near full) */
    volatile u32 rh, rt;                        /* (rh the thread's, rt the reader's) */
    volatile u32 th, tt;                        /* (th the writer's, tt the thread's) */
    u8 out[64];
    u32 out_len;
    u8 out_busy;
    volatile u32 lines;                         /* the far side's, as its last packet said */
    volatile u8 errs;
    /* (the PL2303's) its line state's interrupt IN (usbser_notifies): asked while none is out; st_none: the device
       has no slot for it (its lines unknown); after an error, asked again at st_at */
    u8 st_busy, st_none;
    u32 st_at, states, st_errors;
    u8 st_buf[16];                              /* (a CDC notification in two packets, the endpoint's 8 bytes each) */
    u32 st_len;
    u32 poll_at;                                /* (the CP210x's: its lines asked for at this time, while open) */
    void (*kick)(void);
    u32 in_bytes, out_bytes, lost, out_errors, got;
};

static struct uline ul[USB_LINES];

static struct uline *line_of(u32 n) { return n >= 1 && n <= USB_LINES && ul[n - 1].used ? &ul[n - 1] : 0; }

/* (its user told: with interrupts off, as uart.c's app line calls its kick from its interrupt, so that one kick
   serves either; a kick that wakes a thread needs them off: thread_wake) */
static void kick_of(void (*kick)(void))
{
    u32 f;

    if (!kick)
        return;
    f = irq_save();
    kick();
    irq_restore(f);
}

/* (its number free: its rings given back) */
static void unuse(struct uline *l)
{
    l->used = 0;
    if (l->rx)
        kfree(l->rx);
    l->rx = l->tx = 0;
}

int usb_line_present(u32 n)
{
    struct uline *l = line_of(n);

    return l && !l->gone;
}

/* (uart.h's frame as the chip's) */
static void cfg_of(struct usbser_cfg *c, const struct uart_setup *su)
{
    memset(c, 0, sizeof *c);
    c->baud = su->baud, c->bits = su->bits, c->parity = su->parity, c->stop = su->stop, c->flow = su->flow;
    c->dtr = c->rts = 1;                        /* (raised at open, as a terminal program's port has them) */
}

int usb_line_open(u32 n, const struct uart_setup *su, void (*kick)(void))
{
    struct uline *l = line_of(n);
    struct usbser_req r[16];
    struct usbser_cfg c;
    u32 got, t0, f, w;

    if (!l || l->gone)
        return -1;
    if (l->open)
        return -2;
    cfg_of(&c, su);
    c.variant = l->cfg.variant, c.iface = l->cfg.iface;
    if (!usbser_reqs(l->kind, &c, 1, r, 16, &got))
        return -3;
    f = irq_save();
    l->cfg = c;
    l->got = got;
    l->rh = l->rt = l->th = l->tt = 0;
    l->errs = 0;
    l->kick = kick;
    l->open = 1;
    l->opening = 1;
    w = ++l->want;
    irq_restore(f);
    usb_poke_thread();
    for (t0 = timer_ticks(); (s32)(l->sent - w) < 0 && !l->gone && timer_ticks() - t0 < 1024; )
        thread_sleep_until(timer_ticks() + 2);
    if ((s32)(l->sent - w) < 0 || l->gone || l->sent_r) {
        l->open = 0, l->kick = 0;
        return -1;
    }
    return 0;
}

void usb_line_close(u32 n)
{
    struct uline *l = line_of(n);
    u32 f;

    if (!l || !l->open)
        return;
    f = irq_save();
    l->open = 0;
    l->kick = 0;
    l->th = l->tt;                              /* (what was still to go, dropped) */
    l->cfg.dtr = l->cfg.rts = 0;                /* (as a port closed: its lines down) */
    l->cfg.brk = 0;
    if (!l->gone)
        l->want++;
    irq_restore(f);
    if (l->gone)
        unuse(l);                               /* (its number free now) */
    usb_poke_thread();
}

u32 usb_line_read(u32 n, u8 *buf, u32 room)
{
    struct uline *l = line_of(n);
    u32 got = 0;

    if (!l || !l->open)
        return 0;
    while (got < room && l->rt != l->rh) {
        buf[got++] = l->rx[l->rt % RX];
        l->rt++;
    }
    if (got && !l->gone && RX - (l->rh - l->rt) >= l->maxp + 2)
        usb_poke_thread();                      /* (a held pipe armed again: the thread looks) */
    return got;
}

u32 usb_line_room(u32 n)
{
    struct uline *l = line_of(n);

    return l && l->open && !l->gone ? TX - (l->th - l->tt) : 0;
}

void usb_line_write(u32 n, const u8 *d, u32 len)
{
    struct uline *l = line_of(n);
    u32 k;

    if (!l || !l->open || l->gone)
        return;
    for (k = 0; k < len && l->th - l->tt < TX; k++) {
        l->tx[l->th % TX] = d[k];
        l->th++;
    }
    usb_poke_thread();
}

int usb_line_idle(u32 n)
{
    struct uline *l = line_of(n);

    return !l || l->gone || (l->th == l->tt && !l->out_busy);
}

u32 usb_line_lines(u32 n)
{
    struct uline *l = line_of(n);

    if (!l || !l->open)
        return 0;
    return (l->gone ? 0 : l->lines) | (l->cfg.dtr ? UART_LINE_DTR : 0) | (l->cfg.rts ? UART_LINE_RTS : 0);
}

/* (a setting changed: the thread sends the requests; any thread, interrupts off too) */
static void settle(struct uline *l)
{
    l->want++;
    usb_poke_thread();
}

void usb_line_set(u32 n, u32 dtr, u32 rts)
{
    struct uline *l = line_of(n);
    u32 f;

    if (!l || !l->open)
        return;
    f = irq_save();
    l->cfg.dtr = dtr != 0, l->cfg.rts = rts != 0;
    settle(l);
    irq_restore(f);
}

void usb_line_break(u32 n, int on)
{
    struct uline *l = line_of(n);
    u32 f;

    if (!l || !l->open)
        return;
    f = irq_save();
    l->cfg.brk = on != 0;
    settle(l);
    irq_restore(f);
}

int usb_line_speed(u32 n, u32 baud, u8 lcr, u32 *got)
{
    struct uline *l = line_of(n);
    struct usbser_cfg c;
    struct usbser_req r[16];
    u32 f, g;

    if (!l || !l->open)
        return -1;
    c = l->cfg;
    c.baud = baud;
    c.bits = 5u + (lcr & 3u);
    c.stop = lcr & 4 ? 2 : 1;
    c.parity = !(lcr & 8) ? UART_PARITY_NONE : lcr & 0x20 ? (lcr & 0x10 ? 4u : 3u)       /* (stick: space, mark) */
               : lcr & 0x10 ? UART_PARITY_EVEN : UART_PARITY_ODD;
    if (!usbser_reqs(l->kind, &c, 0, r, 16, &g))
        return -1;
    f = irq_save();
    l->cfg.baud = c.baud, l->cfg.bits = c.bits, l->cfg.stop = c.stop, l->cfg.parity = c.parity;
    l->got = g;
    settle(l);
    irq_restore(f);
    if (got)
        *got = g;
    return 0;
}

u8 usb_line_errors(u32 n)
{
    struct uline *l = line_of(n);
    u8 e;
    u32 f;

    if (!l)
        return 0;
    f = irq_save();
    e = l->errs;
    l->errs = 0;
    irq_restore(f);
    return e;
}

u32 usb_line_stat(char *b, u32 room)
{
    u32 n = 0, i;

    for (i = 0; i < USB_LINES; i++) {
        struct uline *l = &ul[i];

        if (l->used && n < room)
            n += (u32)ksnprintf(b + n, room - n, "line USB%u is=%s%s%s baud=%u in=%u out=%u lost=%u out_errors=%u%s",
                                i + 1, usbser_is(l->kind), l->open ? " open" : "", l->gone ? " gone" : "", l->got,
                                l->in_bytes, l->out_bytes, l->lost, l->out_errors,
                                usbser_notifies(l->kind) && !l->st_none ? "" : "\n");
        if (l->used && n < room && usbser_notifies(l->kind) && !l->st_none)
            n += (u32)ksnprintf(b + n, room - n, " states=%u state_errors=%u far=%02x\n", l->states, l->st_errors,
                                l->lines);
    }
    return n < room ? n : room;
}

/* ---- the USB thread's side */

int usbline_attach(int dev, int kind, int variant, int iface, u32 maxp, u32 where)
{
    u32 i;

    for (i = 0; i < USB_LINES; i++)             /* (open, pulled out and back in the same place: its own number) */
        if (ul[i].used && ul[i].gone && ul[i].where == where && ul[i].kind == kind) {
            ul[i].dev = dev, ul[i].maxp = maxp ? maxp : 64, ul[i].cfg.variant = variant, ul[i].cfg.iface = iface;
            ul[i].out_busy = 0;
            ul[i].st_busy = ul[i].st_none = 0, ul[i].st_len = 0;
            ul[i].gone = 0;
            ul[i].opening = 1;                  /* (its settings again: a new device's are its own) */
            ul[i].want++;
            return (int)i + 1;
        }
    for (i = 0; i < USB_LINES && ul[i].used; i++)
        ;
    if (i == USB_LINES)
        return 0;
    memset(&ul[i], 0, sizeof ul[i]);
    if (!(ul[i].rx = kmalloc(RX + TX)))
        return 0;
    ul[i].tx = ul[i].rx + RX;
    ul[i].used = 1, ul[i].dev = dev, ul[i].kind = kind, ul[i].maxp = maxp ? maxp : 64, ul[i].where = where;
    ul[i].cfg.variant = variant, ul[i].cfg.iface = iface;
    ul[i].lines = usbser_lines0(kind);
    return (int)i + 1;
}

void usbline_detach(int line)
{
    struct uline *l = &ul[line - 1];
    void (*kick)(void) = l->kick;

    l->out_busy = 0;
    l->st_busy = 0;
    l->dev = -1;
    if (!l->open) {
        unuse(l);
        return;
    }
    l->gone = 1;                                /* (its number kept while it is open) */
    kick_of(kick);                              /* (its user looks: nothing more comes, nothing goes) */
}

int usbline_rx(int line, const u8 *p, u32 len)
{
    struct uline *l = &ul[line - 1];
    u8 b[128];
    u32 n, k, lines = l->lines;
    u8 errs = 0;

    if (len > sizeof b)
        len = sizeof b;
    n = usbser_in(l->kind, p, len, l->maxp, b, &lines, &errs);
    l->lines = lines;
    if (!l->open)
        return 0;                               /* (nobody's: dropped, the pipe asked on) */
    l->errs |= errs;
    for (k = 0; k < n; k++) {
        if (l->rh - l->rt >= RX) {
            l->lost += n - k;
            break;
        }
        l->rx[l->rh % RX] = b[k];
        l->rh++;
    }
    l->in_bytes += n;
    if (n)
        kick_of(l->kick);
    return RX - (l->rh - l->rt) < l->maxp + 2;
}

void usbline_service(void)
{
    u32 i;

    for (i = 0; i < USB_LINES; i++) {
        struct uline *l = &ul[i];
        u32 st, f, n, k;

        if (!l->used || l->gone || l->dev < 0)
            continue;
        if (l->sent != l->want) {               /* its settings: the requests usbser.c makes, sent in turn */
            struct usbser_req r[16];
            struct usbser_cfg c;
            int open;
            u32 got, w;
            signed char res = 0;

            f = irq_save();
            c = l->cfg;
            open = l->opening;
            l->opening = 0;
            w = l->want;                        /* (asked after this: sent next round) */
            irq_restore(f);
            n = usbser_reqs(l->kind, &c, open, r, 16, &got);
            if (!n)
                res = -1;
            for (k = 0; k < n; k++)
                if (usb_dev_control(l->dev, r[k].setup, r[k].data) != 0) {
                    res = -1;
                    break;
                }
            l->sent_r = res;
            l->sent = w;
        }
        if (l->out_busy && (k = (u32)usb_dev_out_done(l->dev, &st)) != 0) {
            if ((int)k < 0)
                l->out_errors++;                /* (that packet dropped: a stall, the adapter gone) */
            else
                l->out_bytes += l->out_len;
            l->tt += l->out_len;
            l->out_busy = 0;
            if (l->open)
                kick_of(l->kick);               /* (room to send again) */
        }
        if (!l->out_busy && l->open && l->th != l->tt) {
            for (n = 0; n < sizeof l->out && l->tt + n != l->th; n++)
                l->out[n] = l->tx[(l->tt + n) % TX];
            if ((int)(k = (u32)usb_dev_out_start(l->dev, l->out, n)) > 0)
                l->out_busy = 1, l->out_len = k;    /* (its OUT's packet size at most: the rest next time) */
        }
        if (RX - (l->rh - l->rt) >= l->maxp + 2 || !l->open)
            usb_dev_rearm(l->dev);              /* (its pipe, if held, asked again: room now) */
        if (usbser_notifies(l->kind) && !l->st_none) {  /* (the PL2303's line state: its far side's CTS, DSR, DCD, RI) */
            const u8 *r = 0;
            u32 len = 0;
            int d;

            if (!l->st_busy) {
                if ((s32)(timer_ticks() - l->st_at) >= 0) {
                    if (usb_dev_in_start(l->dev) != 0)
                        l->st_none = 1;         /* (no slot was free for it: its lines unknown) */
                    else
                        l->st_busy = 1;
                }
            } else if ((d = usb_dev_in_done(l->dev, &r, &len)) != 0) {
                l->st_busy = 0;
                if (d > 0) {
                    u32 lines = l->lines, need;
                    u8 e = 0;

                    for (k = 0; k < len && l->st_len < sizeof l->st_buf; k++)
                        l->st_buf[l->st_len++] = r[k];
                    need = usbser_notify_len(l->kind, l->st_buf, l->st_len);
                    if (l->st_len >= need || l->st_len == sizeof l->st_buf) {
                        if (usbser_notify(l->kind, l->st_buf, l->st_len, &lines, &e) == 0) {
                            l->lines = lines;
                            l->errs |= e;
                            l->states++;
                            if (l->open)
                                kick_of(l->kick);   /* (its user looks: a virtual port's MSR changes, its
                                                       interrupt) */
                        }
                        l->st_len = 0;          /* (whole, or a packet short of it: begun again) */
                    }
                    l->st_at = timer_ticks();
                    if (usb_dev_in_start(l->dev) == 0)  /* (asked again at once: the next change) */
                        l->st_busy = 1;
                } else {
                    l->st_errors++;             /* (a stall, the adapter going: asked again in 100 ms, not at once) */
                    l->st_at = timer_ticks() + 102;
                    l->st_len = 0;
                }
            }
        }
        if (l->open && (s32)(timer_ticks() - l->poll_at) >= 0) {     /* (the CP210x's lines: asked ten times a second) */
            struct usbser_req q;
            u32 lines = l->lines;

            l->poll_at = timer_ticks() + 102;
            if (usbser_polls(l->kind, &l->cfg, &q) && usb_dev_control(l->dev, q.setup, q.data) == 0) {
                usbser_polled(l->kind, q.data, 1, &lines);
                if (lines != l->lines) {
                    l->lines = lines;
                    l->states++;
                    kick_of(l->kick);
                }
            }
        }
    }
}

/* ---- a test (glos usb line) */

int usb_line_test(u32 n, u32 baud, const char *text, u32 ms, char *b, u32 room)
{
    struct uart_setup su;
    u8 in[512];
    u32 got = 0, t0, len = text ? (u32)strlen(text) : 0, at = 0, k, w;
    int r;

    memset(&su, 0, sizeof su);
    su.com = n, su.baud = baud, su.bits = 8, su.parity = UART_PARITY_NONE, su.stop = 1, su.flow = UART_FLOW_NONE;
    if ((r = usb_line_open(n, &su, 0)) != 0) {
        ksnprintf(b, room, "USB%u: not opened (%d)\n", n, r);
        return -1;
    }
    t0 = timer_ticks();
    while (timer_ticks() - t0 < ms * 1024u / 1000u + 1) {
        if (at < len && (w = usb_line_room(n)) != 0) {
            w = w < len - at ? w : len - at;
            usb_line_write(n, (const u8 *)text + at, w);
            at += w;
        }
        got += usb_line_read(n, in + got, sizeof in - 1 - got);
        thread_sleep_until(timer_ticks() + 2);
    }
    in[got] = 0;
    for (k = 0; k < got; k++)
        if (in[k] < 0x20 || in[k] > 0x7E)
            in[k] = '.';
    k = (u32)ksnprintf(b, room, "USB%u baud=%u sent=%u idle=%d got=%u lines=%02x text=%s\n", n, ul[n - 1].got, at,
                       usb_line_idle(n), got, usb_line_lines(n), (char *)in);
    usb_line_close(n);
    return k ? 0 : -1;
}
