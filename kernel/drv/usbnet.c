/* USB network adapters (U10: docs/v1/usb-plan.md; usbnet.h): CDC-ECM, from USB's CDC 1.2 and its Ethernet Control
 * Model subclass. An ECM adapter's data interface carries plain Ethernet frames on its bulk pair, a frame a
 * transfer (a short packet ends it); its MAC address is a string descriptor (12 hex digits), its packet filter a
 * class request. Its frames go by the controller's streams (usbhc.h, uhci.c: started and looked at by the USB
 * thread, never waited for), through a ring each way between the USB thread and the net thread, so that neither
 * waits on the other: the net thread's send queues a frame and wakes the USB thread; the USB thread puts each frame
 * that comes in the receive ring and kicks the net thread, whose service gives them to lwIP (net_rx). It has no IRQ
 * of its own (irq 0). One adapter at a time: the network has one card (net.c's net_card_arrive). */
#include <string.h>

#include "kprintf.h"
#include "mm.h"
#include "nic.h"
#include "usb.h"
#include "usbhc.h"
#include "usbnet.h"
#include "timer.h"

#define RXQ   8
#define TXQ   16                                /* (U10.5: STREAM_SENDS in a send, and as many queued behind them) */
#define FRAME 1536                              /* (24 packets of 64: a frame of 1514 bytes, a VLAN's 1518) */
#define AX_RX 24576                             /* (an AX88179's aggregated transfer: EHCI's ERX_BUF) */

struct unet {
    struct nic nic;                             /* (first: the net thread's card is this) */
    int dev;                                    /* uhci.c's device */
    volatile u8 gone;
    u8 rx_on, tx_on;                            /* (tx_on: the frames in the send now, from tt) */
    volatile u32 rh, rt;                        /* (rh the USB thread's, rt the net thread's) */
    volatile u32 th, tt;                        /* (th the net thread's, tt the USB thread's) */
    u16 rxlen[RXQ], txlen[TXQ];
    u8 rx[RXQ][FRAME], tx[TXQ][FRAME];
    u32 rx_short, tx_errors, rx_full;
    u32 tx_sends;                               /* (U10.5) sends done: tx_frames / tx_sends their frames each */
    int kind;                                   /* usbnet_kind's: 1 CDC-ECM, 2 an ASIX AX88179 */
    u8 link;                                    /* (the AX88179's) its PHY's link, as last looked at */
    u32 link_at;                                /* ... looked at again at this tick */
    u8 *big;                                    /* ... its aggregated transfer (AX_RX, kmalloc's) */
    u32 rx_bad, rx_long, rx_drop;
};

static struct unet *un;                         /* (kmalloc's, 36 KB: not the kernel's image, whose 3 MB are near full) */

static void barrier(void) { __asm__ volatile("" ::: "memory"); }

/* ---- the net thread's side: its card */

static int un_send(struct nic *n, const void *frame, u32 len)
{
    struct unet *u = (struct unet *)n;
    u32 k;

    if (u->gone || len > FRAME || u->th - u->tt >= TXQ)
        return -1;                              /* (busy: lwIP sends again) */
    k = u->th % TXQ;
    if (u->kind == 2) {                         /* (the AX88179's: an 8-byte header, its length first) */
        if (len + 8 > FRAME)
            return -1;
        memset(u->tx[k], 0, 8);
        u->tx[k][0] = (u8)len, u->tx[k][1] = (u8)(len >> 8);
        memcpy(u->tx[k] + 8, frame, len);
        u->txlen[k] = (u16)(len + 8);
    } else {
        memcpy(u->tx[k], frame, len);
        u->txlen[k] = (u16)len;
    }
    barrier();
    u->th++;
    usb_poke_thread();
    return 0;
}

static void un_service(struct nic *n)
{
    struct unet *u = (struct unet *)n;
    int was_full = u->rh - u->rt >= RXQ;

    while (u->rt != u->rh) {
        u32 k = u->rt % RXQ;

        net_rx(n, u->rx[k], u->rxlen[k]);
        barrier();
        u->rt++;
    }
    if (was_full)
        usb_poke_thread();                      /* (room: the USB thread asks for the next frame) */
}

static void un_stop(struct nic *n) { (void)n; }  /* (the controllers are given back by usb_leave) */

static void un_free(struct nic *n)
{
    struct unet *u = (struct unet *)n;

    if (u->big)
        kfree(u->big);
    kfree(n);
}

/* ---- the USB thread's side */

int usbnet_kind(const struct usb_dev *d)
{
    if (d->iclass == 0x02 && d->isub == 0x06 && d->ecm_mac && d->ep_bin && d->ep_bout)
        return 1;
    if (d->vendor == 0x0B95 && (d->product == 0x1790 || d->product == 0x178A))
        return 2;                               /* (ASIX's AX88179, its AX88178A) */
    return 0;
}

static int hex(u8 c) { return c >= '0' && c <= '9' ? c - '0' : (c | 0x20) >= 'a' && (c | 0x20) <= 'f' ? (c | 0x20) - 'a' + 10 : -1; }

/* ---- the ASIX AX88179 (0B95:1790, and the AX88178A's 178A): its vendor requests (01h a MAC register: wValue the
   register, wIndex and wLength its bytes; 02h a PHY register: wValue the PHY, 3, wIndex the register, 2 bytes), its
   start, its link by its PHY (looked at, not its interrupt IN's word), its aggregated receive (frames, then a header
   each, then the transfer's own 4 bytes: how many, where their headers are), an 8-byte header on each frame sent.
   From what Fuchsia's and NetBSD's drivers (BSD) show of the chip. */

#define AX_PLSR   0x02                          /* (1) USB FS 01h HS 02h SS 04h; its PHY at 10 10h, 100 20h, 1000 40h */
#define AX_RCR    0x0B                          /* (2) receive: AMALL 02h AB 08h AM 10h SO 80h, 0100h, IPE 0200h */
#define AX_NIDR   0x10                          /* (6) its MAC address */
#define AX_MFA    0x16                          /* (8) the multicast hash */
#define AX_MSR    0x22                          /* (2) medium: the speed, duplex, flow control, receive on */
#define AX_EPPRCR 0x26                          /* (2) the PHY's power and reset: IPRL 0020h */
#define AX_RQCR   0x2E                          /* (5) the receive queue's aggregation */
#define AX_CLKSR  0x33                          /* (1) clocks: ACS 02h BCS 01h */
#define AX_CRCR   0x34                          /* (1) receive checksum offload */
#define AX_CTCR   0x35                          /* (1) send checksum offload */
#define AX_PWLHR  0x54
#define AX_PWLLR  0x55

static int ax_wr(int dev, u8 reg, const u8 *v, u32 len)
{
    u8 setup[8] = { 0x40, 0x01, 0, 0, 0, 0, 0, 0 }, b[8];

    setup[2] = reg, setup[4] = setup[6] = (u8)len;
    memcpy(b, v, len);
    return usb_dev_control(dev, setup, b);
}

static int ax_rd(int dev, u8 reg, u8 *v, u32 len)
{
    u8 setup[8] = { 0xC0, 0x01, 0, 0, 0, 0, 0, 0 };

    setup[2] = reg, setup[4] = setup[6] = (u8)len;
    return usb_dev_control(dev, setup, v);
}

static int ax_wr8(int dev, u8 reg, u8 v) { return ax_wr(dev, reg, &v, 1); }
static int ax_wr16(int dev, u8 reg, u16 v) { u8 b[2] = { (u8)v, (u8)(v >> 8) }; return ax_wr(dev, reg, b, 2); }

static int phy_rd(int dev, u8 reg, u16 *v)
{
    u8 setup[8] = { 0xC0, 0x02, 0x03, 0, 0, 0, 2, 0 }, b[2] = { 0, 0 };
    int r;

    setup[4] = reg;
    r = usb_dev_control(dev, setup, b);
    *v = (u16)(b[0] | b[1] << 8);
    return r;
}

static int phy_wr(int dev, u8 reg, u16 v)
{
    u8 setup[8] = { 0x40, 0x02, 0x03, 0, 0, 0, 2, 0 }, b[2] = { (u8)v, (u8)(v >> 8) };

    setup[4] = reg;
    return usb_dev_control(dev, setup, b);
}

/* Its start (as Fuchsia's driver does it), its MAC address into mac: 0, or -1 (a request refused) */
static int ax_start(int dev, u8 mac[6])
{
    static const u8 rq0[5] = { 0x07, 0x4F, 0x00, 0x12, 0xFF }, zero[8] = { 0 };
    u16 bmcr;

    if (ax_wr16(dev, AX_EPPRCR, 0x0000) != 0)   /* (its PHY powered, then out of reset: 200 ms) */
        return -1;
    usb_wait_ms(1);
    ax_wr16(dev, AX_EPPRCR, 0x0020);
    usb_wait_ms(200);
    ax_wr8(dev, AX_CLKSR, 0x03);                /* (its clocks at their speed) */
    usb_wait_ms(1);
    if (ax_rd(dev, AX_NIDR, mac, 6) != 0)
        return -1;
    ax_wr16(dev, AX_RCR, 0x0000);
    ax_wr(dev, AX_RQCR, rq0, 5);
    ax_wr8(dev, AX_PWLLR, 0x3C);
    ax_wr8(dev, AX_PWLHR, 0x5C);
    ax_wr8(dev, AX_CRCR, 0x00);                 /* (no checksum offload: lwIP's own checksums, both ways) */
    ax_wr8(dev, AX_CTCR, 0x00);
    if (phy_rd(dev, 0x00, &bmcr) == 0)          /* (BMCR: autonegotiation on and begun again) */
        phy_wr(dev, 0x00, (u16)(bmcr | 0x1200));
    ax_wr16(dev, AX_MSR, 0x013B);
    ax_wr16(dev, AX_RCR, 0x039A);               /* (all multicast, broadcast, multicast, started, IP alignment) */
    ax_wr(dev, AX_MFA, zero, 8);
    return 0;
}

/* Its link looked at (BMSR's link bit, read twice: it latches a loss): when it is up, its medium set from the PHY's
   speed and duplex (PHYSR 11h), and its receive's aggregation from the USB's and the link's speeds. 1 up, 0 not. */
static int ax_link(struct unet *u)
{
    static const u16 msr[6] = { 0x0130, 0x0132, 0x0330, 0x0332, 0, 0x0133 };    /* 10/100 half/full, -, 1000 full */
    static const u8 rq[3][3][5] = {
        { { 7, 0xCC, 0x4C, 0x18, 8 }, { 7, 0xCC, 0x4C, 0x18, 8 }, { 7, 0xCC, 0x4C, 0x18, 8 } },      /* FS */
        { { 7, 0xCC, 0x4C, 0x18, 8 }, { 7, 0xAE, 0x07, 0x18, 0xFF }, { 7, 0x20, 0x03, 0x16, 0xFF } },  /* HS */
        { { 7, 0xCC, 0x4C, 0x18, 8 }, { 7, 0xAE, 0x07, 0x18, 0xFF }, { 7, 0x4F, 0x00, 0x12, 0xFF } },  /* SS */
    };
    u16 bmsr = 0, physr = 0;
    u8 plsr = 0;
    u32 mode, us, sp;

    phy_rd(u->dev, 0x01, &bmsr);
    if (phy_rd(u->dev, 0x01, &bmsr) != 0 || !(bmsr & 0x0004))
        return 0;
    if (phy_rd(u->dev, 0x11, &physr) != 0)
        return 0;
    mode = (physr & 0xE000u) >> 13;
    if (mode == 4 || mode > 5)
        return 0;
    ax_wr16(u->dev, AX_MSR, msr[mode]);
    ax_rd(u->dev, AX_PLSR, &plsr, 1);
    us = plsr & 0x04 ? 2 : plsr & 0x02 ? 1 : 0;
    sp = plsr & 0x40 ? 2 : plsr & 0x20 ? 1 : 0;
    ax_wr(u->dev, AX_RQCR, rq[us][sp], 5);
    kprintf("GLOS-USB net=1 ax88179 link=%s duplex=%s usb=%s plsr=%02x physr=%04x\n",
            mode >= 5 ? "1000" : mode >= 2 ? "100" : "10", mode & 1 ? "full" : "half", us == 2 ? "super" : us ? "high" : "full",
            plsr, physr);
    return 1;
}

/* An aggregated transfer (n bytes) taken apart: its frames into the receive ring */
static void ax_rx(struct unet *u, const u8 *b, u32 n)
{
    u32 cnt, off, i, at = 0, put = 0;

    if (n < 4)
        goto bad;
    cnt = b[n - 4] | (u32)b[n - 3] << 8, off = b[n - 2] | (u32)b[n - 1] << 8;
    if (!cnt || off >= n - 4 || off + 4 * cnt > n - 4)
        goto bad;
    for (i = 0; i < cnt; i++) {
        const u8 *h = b + off + 4 * i;
        u32 w = h[0] | (u32)h[1] << 8 | (u32)h[2] << 16 | (u32)h[3] << 24, len = (w >> 16) & 0x1FFF;

        if (at + len > off)
            break;
        if ((w & 0xE0000000u) || !(w & 0x0800) || len < 2 + 14 || len - 2 > FRAME)
            u->rx_drop++;                       /* (an error said, or a header with no frame) */
        else if (u->rh - u->rt >= RXQ)
            u->rx_full++;
        else {
            u32 k = u->rh % RXQ;

            memcpy(u->rx[k], b + at + 2, len - 2);      /* (after its 2 bytes of IP alignment) */
            u->rxlen[k] = (u16)(len - 2);
            u->nic.rx_frames++;
            barrier();
            u->rh++;
            put++;
        }
        at = (at + len + 7) & ~7u;              /* (each frame 8-byte aligned) */
    }
    if (put)
        net_kick();
    return;
bad:
    u->rx_bad++;
}

int usbnet_attach(int i, const struct usb_dev *d)
{
    u8 alt[8] = { 0x01, 0x0B, 0, 0, 0, 0, 0, 0 }, str[8] = { 0x80, 0x06, 0, 0x03, 0x09, 0x04, 26, 0 };
    u8 filt[8] = { 0x21, 0x43, 0x0E, 0, 0, 0, 0, 0 }, s[32], mac[6];
    struct unet *u;
    u32 k;
    int ok = 1;

    if (un)
        return 0;                               /* (one at a time) */
    if (usbnet_kind(d) == 2) {
        if (ax_start(i, mac) != 0)
            return 0;
        ok = 1;
        goto made;
    }
    alt[2] = d->ecm_data_alt, alt[4] = d->ecm_data_if;     /* SET_INTERFACE: the data interface's setting with its
                                                           bulk pair (toggles DATA0 again) */
    if (usb_dev_control(i, alt, 0) != 0)
        return 0;
    str[2] = d->ecm_mac;                        /* its MAC address: a string, 12 hex digits in UTF-16 */
    memset(s, 0, sizeof s);
    if (usb_dev_control(i, str, s) != 0 || s[0] < 26 || s[1] != 3)
        ok = 0;
    for (k = 0; ok && k < 6; k++) {
        int a = hex(s[2 + 4 * k]), b = hex(s[4 + 4 * k]);

        if (a < 0 || b < 0)
            ok = 0;
        else
            mac[k] = (u8)(a << 4 | b);
    }
    if (!ok) {                                  /* (none said: a local one of its own, from where it is) */
        mac[0] = 0x02, mac[1] = 0x47, mac[2] = 0x4C, mac[3] = 0x55, mac[4] = (u8)(d->vendor ^ d->product);
        mac[5] = (u8)i;
    }
    filt[4] = d->ifnum;                         /* SET_ETHERNET_PACKET_FILTER: its own, broadcast, all multicast (mDNS);
                                                   a device that hasn't the request filters as it likes */
    usb_dev_control(i, filt, 0);
made:
    if (!(u = kmalloc(sizeof *u)))
        return 0;
    memset(u, 0, sizeof *u);
    u->dev = i;
    u->kind = usbnet_kind(d);
    if (u->kind == 2 && !(u->big = kmalloc(AX_RX))) {
        kfree(u);
        return 0;
    }
    u->nic.name = u->kind == 2 ? "usb-ax88179" : "usb-ecm";
    memcpy(u->nic.mac, mac, 6);
    u->nic.send = un_send, u->nic.service = un_service, u->nic.stop = un_stop;
    un = u;
    kprintf("GLOS-USB net=1 is=%s mac=%02x:%02x:%02x:%02x:%02x:%02x%s maxseg=%u data=%u/%u\n",
            u->kind == 2 ? "net-ax88179" : "net-ecm", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], ok ? "" : " (made)",
            d->ecm_maxseg, d->ecm_data_if, d->ecm_data_alt);
    if (net_card_arrive(&u->nic) != 0) {
        kprintf("GLOS-USB net=1 not-used (another card is the network's)\n");
        un = 0;
        if (u->big)
            kfree(u->big);
        kfree(u);
        return 0;
    }
    usb_poke_thread();                          /* (its first receive asked at its next turn) */
    return 1;
}

void usbnet_detach(int n)
{
    struct unet *u = un;

    (void)n;
    if (!u)
        return;
    un = 0;
    u->gone = 1;
    net_card_gone(&u->nic, un_free);            /* (the net thread lets it go, then frees it) */
}

void usbnet_service(void)
{
    struct unet *u = un;
    u32 got, k;
    int r;

    if (!u || u->gone)
        return;
    if (u->kind == 2 && (s32)(timer_ticks() - u->link_at) >= 0) {    /* (the AX88179's link: twice a second down,
                                                   every two up) */
        int up = u->link ? 1 : ax_link(u);
        if (u->link) {
            u16 bmsr = 0;
            phy_rd(u->dev, 0x01, &bmsr);
            if (phy_rd(u->dev, 0x01, &bmsr) == 0 && !(bmsr & 0x0004)) {
                kprintf("GLOS-USB net=1 ax88179 link=down\n");
                up = 0;
            }
        }
        u->link = (u8)up;
        u->nic.link = (u8)(up ? NIC_LINK_UP : NIC_LINK_DOWN);  /* (2.38: NETIFS' link) */
        u->link_at = timer_ticks() + (up ? 2048 : 512);
    }
    for (; u->kind == 2;) {                     /* (the AX88179's: an aggregated transfer at a time, while its link
                                                   is up) */
        if (!u->rx_on) {
            if (!u->link || usb_dev_stream_start(u->dev, 0, 0, AX_RX) != 0)
                break;
            u->rx_on = 1;
        }
        if (!(r = usb_dev_stream_done(u->dev, 0, u->big, AX_RX, &got)))
            break;
        u->rx_on = 0;
        if (r < 0) {
            u->nic.rx_errors++;
            break;
        }
        if (got >= AX_RX)
            u->rx_long++;                       /* (a transfer longer than its buffer: dropped whole) */
        else if (got)
            ax_rx(u, u->big, got);
        if (u->rh - u->rt >= RXQ)
            break;                              /* (asked again when the net thread has taken some) */
    }
    for (; u->kind != 2;) {                     /* receiving: each frame come, and the next asked for */
        if (!u->rx_on) {
            if (u->rh - u->rt >= RXQ) {
                u->rx_full++;                   /* (the net thread behind: asked for again when it has taken some) */
                break;
            }
            if (usb_dev_stream_start(u->dev, 0, 0, FRAME) != 0)
                break;
            u->rx_on = 1;
        }
        k = u->rh % RXQ;
        if (!(r = usb_dev_stream_done(u->dev, 0, u->rx[k], FRAME, &got)))
            break;
        u->rx_on = 0;
        if (r < 0) {
            u->nic.rx_errors++;                 /* (asked again at the next turn, not at once) */
            break;
        }
        if (got < 14) {
            u->rx_short++;                      /* (a zero-length packet alone, or a runt) */
            continue;
        }
        u->rxlen[k] = (u16)got;
        u->nic.rx_frames++;
        barrier();
        u->rh++;
        net_kick();
    }
    if (u->tx_on && (r = usb_dev_stream_done(u->dev, 1, 0, 0, &got)) != 0) {
        if (r < 0)
            u->tx_errors += u->tx_on;           /* (all the send's: TCP sends them again) */
        else
            u->nic.tx_frames += u->tx_on, u->tx_sends++;
        u->tt += u->tx_on;
        u->tx_on = 0;
    }
    if (!u->tx_on && u->tt != u->th) {          /* (U10.5) every frame queued, STREAM_SENDS at most, in one send: the
                                                   controller goes from one to the next by itself, where a frame a
                                                   send waited for this thread's turn between them */
        const u8 *f[STREAM_SENDS];
        u16 l[STREAM_SENDS];
        u32 n = 0;
        int took;

        for (; n < STREAM_SENDS && u->tt + n != u->th; n++) {
            k = (u->tt + n) % TXQ;
            f[n] = u->tx[k], l[n] = u->txlen[k];
        }
        if ((took = usb_dev_stream_send(u->dev, f, l, n)) > 0)
            u->tx_on = (u8)took;
        else
            u->tx_errors++, u->tt++;            /* (dropped: TCP sends it again) */
    }
}

u32 usbnet_stat(char *b, u32 room)
{
    struct unet *u = un;

    if (!u || !room)
        return 0;
    return (u32)ksnprintf(b, room, "net USB1 is=%s rx=%u tx=%u rx_errors=%u tx_errors=%u rx_short=%u rx_full=%u%s"
                          " rx_bad=%u rx_long=%u rx_drop=%u tx_sends=%u\n", u->nic.name, u->nic.rx_frames,
                          u->nic.tx_frames, u->nic.rx_errors, u->tx_errors, u->rx_short, u->rx_full,
                          u->kind == 2 ? (u->link ? " link=up" : " link=down") : "", u->rx_bad, u->rx_long, u->rx_drop,
                          u->tx_sends);
}
