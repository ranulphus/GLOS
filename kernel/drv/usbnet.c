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

#define RXQ   8
#define TXQ   8
#define FRAME 1536                              /* (24 packets of 64: a frame of 1514 bytes, a VLAN's 1518) */

struct unet {
    struct nic nic;                             /* (first: the net thread's card is this) */
    int dev;                                    /* uhci.c's device */
    volatile u8 gone;
    u8 rx_on, tx_on;
    volatile u32 rh, rt;                        /* (rh the USB thread's, rt the net thread's) */
    volatile u32 th, tt;                        /* (th the net thread's, tt the USB thread's) */
    u16 rxlen[RXQ], txlen[TXQ];
    u8 rx[RXQ][FRAME], tx[TXQ][FRAME];
    u32 rx_short, tx_errors, rx_full;
};

static struct unet *un;                         /* (kmalloc's, 24 KB: not the kernel's image, whose 3 MB are near full) */

static void barrier(void) { __asm__ volatile("" ::: "memory"); }

/* ---- the net thread's side: its card */

static int un_send(struct nic *n, const void *frame, u32 len)
{
    struct unet *u = (struct unet *)n;
    u32 k;

    if (u->gone || len > FRAME || u->th - u->tt >= TXQ)
        return -1;                              /* (busy: lwIP sends again) */
    k = u->th % TXQ;
    memcpy(u->tx[k], frame, len);
    u->txlen[k] = (u16)len;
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

static void un_free(struct nic *n) { kfree(n); }

/* ---- the USB thread's side */

int usbnet_kind(const struct usb_dev *d)
{
    if (d->iclass == 0x02 && d->isub == 0x06 && d->ecm_mac && d->ep_bin && d->ep_bout)
        return 1;
    return 0;                                   /* (ASIX's AX88179, 0B95:1790: its driver next, U10.4) */
}

static int hex(u8 c) { return c >= '0' && c <= '9' ? c - '0' : (c | 0x20) >= 'a' && (c | 0x20) <= 'f' ? (c | 0x20) - 'a' + 10 : -1; }

int usbnet_attach(int i, const struct usb_dev *d)
{
    u8 alt[8] = { 0x01, 0x0B, 0, 0, 0, 0, 0, 0 }, str[8] = { 0x80, 0x06, 0, 0x03, 0x09, 0x04, 26, 0 };
    u8 filt[8] = { 0x21, 0x43, 0x0E, 0, 0, 0, 0, 0 }, s[32], mac[6];
    struct unet *u;
    u32 k;
    int ok = 1;

    if (un)
        return 0;                               /* (one at a time) */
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
    if (!(u = kmalloc(sizeof *u)))
        return 0;
    memset(u, 0, sizeof *u);
    u->dev = i;
    u->nic.name = "usb-ecm";
    memcpy(u->nic.mac, mac, 6);
    u->nic.send = un_send, u->nic.service = un_service, u->nic.stop = un_stop;
    un = u;
    kprintf("GLOS-USB net=1 is=net-ecm mac=%02x:%02x:%02x:%02x:%02x:%02x%s maxseg=%u data=%u/%u\n", mac[0], mac[1],
            mac[2], mac[3], mac[4], mac[5], ok ? "" : " (made)", d->ecm_maxseg, d->ecm_data_if, d->ecm_data_alt);
    if (net_card_arrive(&u->nic) != 0) {
        kprintf("GLOS-USB net=1 not-used (another card is the network's)\n");
        un = 0;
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
    for (;;) {                                  /* receiving: each frame come, and the next asked for */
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
        u->tx_on = 0;
        if (r < 0)
            u->tx_errors++;
        else
            u->nic.tx_frames++;
        u->tt++;
    }
    if (!u->tx_on && u->tt != u->th) {
        k = u->tt % TXQ;
        if (usb_dev_stream_start(u->dev, 1, u->tx[k], u->txlen[k]) == 0)
            u->tx_on = 1;
        else
            u->tx_errors++, u->tt++;            /* (dropped: TCP sends it again) */
    }
}

u32 usbnet_stat(char *b, u32 room)
{
    struct unet *u = un;

    if (!u || !room)
        return 0;
    return (u32)ksnprintf(b, room, "net USB1 is=%s rx=%u tx=%u rx_errors=%u tx_errors=%u rx_short=%u rx_full=%u\n",
                          u->nic.name, u->nic.rx_frames, u->nic.tx_frames, u->nic.rx_errors, u->tx_errors, u->rx_short,
                          u->rx_full);
}
