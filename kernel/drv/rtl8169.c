/* Realtek RTL8169 and RTL8110S/SB/SC (the PCI gigabit family: 10EC:8169, 10EC:8167, and D-Link's DGE-528T,
 * 1186:4300): bench H's onboard 8110SC (the owner, 2026-12-01). Also the RTL8139C+ in its C+ mode, whose
 * descriptors are the same (/RTLCPLUS, a test's: 86Box's RTL8139C+ models that mode, and has no 8169, so Loop A
 * runs this file that way; without the switch rtl8139.c drives an 8139 in the mode every 8139 has).
 *
 * The card reads and writes memory itself, through two rings of 16-byte descriptors (four words: OWN, EOR, FS,
 * LS, status and the length or the buffer's size; a VLAN word; the buffer's address, low and high), one for
 * frames received and one for frames to send. A descriptor is the card's while its first word has OWN; the last
 * of a ring has EOR, the card going back to the first after it. A received frame's descriptor is given back with
 * its buffer when the frame has been taken; a frame to send is copied into its descriptor's buffer, given, and
 * the card told to look (TPPoll: 38h on the 8169, 0D9h on the 8139C+). Whole frames only: one buffer of 2 KB
 * each, frames over 1536 bytes refused by the card (RMS).
 *
 * Written from Realtek's RTL8169S/8110S and RTL8139C+ data sheets' register descriptions, and FreeBSD's re(4)
 * (BSD) for the order of the start; Linux's r8169 (GPL) as a behaviour reference only. The link (autonegotiated
 * by the PHY inside, 10/100/1000) is read from PHYstatus. */
#include <string.h>

#include "glos/bootinfo.h"
#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "nic.h"
#include "pci.h"
#include "vm.h"
#include "kmod.h"

#define IDR0     0x00
#define MAR0     0x08
#define TNPDS    0x20                   /* the transmit ring's address, low and high (256-byte aligned) */
#define CR       0x37
#define TPPOLL   0x38                   /* (8169) bit 6: look at the normal-priority transmit ring */
#define IMR      0x3C
#define ISR      0x3E
#define TCR      0x40
#define RCR      0x44
#define CFG9346  0x50                   /* C0h: the configuration registers may be written; 00h: not */
#define PHYSTAT  0x6C                   /* (8169) the link: bit 1 up, 0 full duplex, 2 10 Mb/s, 3 100, 4 1000 */
#define CP_TXPOLL 0xD9                  /* (8139C+) bit 6, as TPPOLL */
#define RMS      0xDA                   /* (8169) the longest frame received */
#define CPCR     0xE0                   /* C+ command: (8139C+) bits 0, 1 transmit and receive in C+ mode; bit 3
                                           PCI multiple read/write */
#define INTMIT   0xE2                   /* (8169) interrupt mitigation: none */
#define RDSAR    0xE4                   /* the receive ring's address, low and high */
#define MTPS     0xEC                   /* (8169) the longest frame sent, in 128-byte units */

#define CR_TE    0x04
#define CR_RE    0x08
#define CR_RST   0x10

#define INT_ROK  0x0001
#define INT_RER  0x0002
#define INT_TOK  0x0004
#define INT_TER  0x0008
#define INT_RDU  0x0010                 /* no receive descriptor free: frames lost */
#define INT_LINK 0x0020
#define INT_FOVW 0x0040
#define INT_SERR 0x8000
#define INTS     (INT_ROK | INT_RER | INT_TOK | INT_TER | INT_RDU | INT_LINK | INT_FOVW | INT_SERR)

#define D_OWN    0x80000000u
#define D_EOR    0x40000000u
#define D_FS     0x20000000u
#define D_LS     0x10000000u

#define RX_N     32                     /* descriptors (their buffers: 64 KB) */
#define TX_N     16                     /* (32 KB) */
#define BUF      2048u
#define MAX_RX   1536u                  /* RMS: frames past it the card drops */

struct desc {
    volatile u32 w0, vlan, lo, hi;
};

static struct nic rtl;
static int cplus;                       /* an RTL8139C+ in C+ mode (/RTLCPLUS) */
static struct desc *rx, *tx;            /* the rings, in one page: receive's at 0, transmit's at 512 */
static u8 *rxbuf, *txbuf;
static u32 ring_phys, rxbuf_phys, txbuf_phys;
static u32 rx_cur, tx_cur;
static u8 link_was = 0xFF;

static u8 rd8(u32 r) { return inb((u16)(rtl.base + r)); }
static u16 rd16(u32 r) { return inw((u16)(rtl.base + r)); }
static void wr8(u32 r, u8 v) { outb((u16)(rtl.base + r), v); }
static void wr16(u32 r, u16 v) { outw((u16)(rtl.base + r), v); }
static void wr32(u32 r, u32 v) { outl((u16)(rtl.base + r), v); }

static void link_say(void)                      /* the PHY's link (the 8169's PHYstatus), when it changes */
{
    u8 s = cplus ? 0x02 : rd8(PHYSTAT);
    if (s == link_was)
        return;
    link_was = s;
    rtl.speed = (u16)(cplus ? 100u : !(s & 2) ? 0u : (s & 0x10) ? 1000u : (s & 0x08) ? 100u : (s & 0x04) ? 10u : 0u);
    rtl.duplex = (u8)(!(s & 2) ? 0 : cplus || (s & 1) ? 2 : 1);
    rtl.link = (u8)((s & 2) ? NIC_LINK_UP : NIC_LINK_DOWN);
    kprintf("GLOS-NET %s link=%s speed=%u %s\n", rtl.name, (s & 2) ? "up" : "down", rtl.speed,
            rtl.duplex == 1 ? "half" : "full");
}

static void rings(void)                         /* every receive descriptor the card's; every transmit one ours */
{
    u32 i;
    for (i = 0; i < RX_N; i++) {
        rx[i].vlan = 0;
        rx[i].lo = rxbuf_phys + i * BUF, rx[i].hi = 0;
        rx[i].w0 = D_OWN | (i == RX_N - 1 ? D_EOR : 0) | BUF;
    }
    for (i = 0; i < TX_N; i++) {
        tx[i].vlan = 0;
        tx[i].lo = txbuf_phys + i * BUF, tx[i].hi = 0;
        tx[i].w0 = i == TX_N - 1 ? D_EOR : 0;
    }
    rx_cur = tx_cur = 0;
}

/* The card reset and set going: 0, or -1 if it doesn't come out of reset. */
static int start(void)
{
    u32 n;
    wr8(CR, CR_RST);
    for (n = 0; n < 100000 && (rd8(CR) & CR_RST); n++) ;
    if (rd8(CR) & CR_RST)
        return -1;
    rings();
    wr8(CFG9346, 0xC0);                         /* (the configuration registers open) */
    wr16(CPCR, (u16)((cplus ? 0x0003 : 0) | 0x0008));   /* (C+ mode on an 8139C+; multiple reads and writes) */
    if (!cplus)
        wr16(INTMIT, 0);
    wr32(TNPDS, ring_phys + 512), wr32(TNPDS + 4, 0);
    wr32(RDSAR, ring_phys), wr32(RDSAR + 4, 0);
    wr8(CR, CR_RE | CR_TE);                     /* (before TCR and RCR, as the 8169 wants) */
    if (!cplus) {
        wr16(RMS, (u16)MAX_RX);
        wr8(MTPS, 0x3B);                        /* (7.5 KB: more than any frame of ours) */
    }
    wr32(TCR, 0x03000700);                      /* the standard gap between frames; DMA bursts unlimited */
    wr32(RCR, 0x0000E70E);                      /* frames for us, multicasts and broadcasts; the FIFO hands over
                                                   whole frames; DMA bursts unlimited */
    wr32(MAR0, 0xFFFFFFFF);                     /* every multicast group (mDNS's is one) */
    wr32(MAR0 + 4, 0xFFFFFFFF);
    wr8(CFG9346, 0x00);
    wr16(ISR, 0xFFFF);
    wr16(IMR, INTS);
    return 0;
}

/* At leave: a reset, which turns receive and transmit off; the card reads and writes no more of the rings, and
   its interrupts are masked. */
static void rtl_stop(struct nic *c)
{
    u32 n;
    (void)c;
    wr16(IMR, 0);
    wr8(CR, CR_RST);
    for (n = 0; n < 100000 && (rd8(CR) & CR_RST); n++) ;
}

/* Its interrupts off (the IRQ handler's: IMR 0, so the line it shares stays open for the BIOS's disk) and on
   again after the service (anything still pending in ISR asks again at once). */
static int rtl_irq_off(struct nic *c)
{
    u16 imr = rd16(IMR), isr = rd16(ISR);
    (void)c;
    wr16(IMR, 0);
    if (isr != 0xFFFF && (isr & imr)) {         /* (it was this card that asked: not the VM's, v86.c's vm_irq_mine) */
        vm_irq_mine(rtl.irq);
        return 1;
    }
    return 0;
}
static void rtl_irq_on(struct nic *c) { (void)c; wr16(IMR, INTS); }

static int rtl_send(struct nic *c, const void *frame, u32 len)
{
    struct desc *d = &tx[tx_cur];
    u32 n = len < 60 ? 60 : len;
    u8 *b = txbuf + tx_cur * BUF;
    (void)c;
    if (len > ETH_MAX || (d->w0 & D_OWN))       /* (the ring is full: the card hasn't sent that one yet) */
        return -1;
    memcpy(b, frame, len);
    if (n > len)                                /* (the card doesn't pad a short frame) */
        memset(b + len, 0, n - len);
    __asm__ volatile("" ::: "memory");          /* (the frame before the descriptor is given) */
    d->w0 = D_OWN | D_FS | D_LS | (tx_cur == TX_N - 1 ? D_EOR : 0) | n;
    wr8(cplus ? CP_TXPOLL : TPPOLL, 0x40);
    tx_cur = (tx_cur + 1) % TX_N;
    rtl.tx_frames++;
    return 0;
}

static void rtl_service(struct nic *c)
{
    u16 isr = rd16(ISR);
    u32 guard = 0, bad = cplus ? 0x00100000u : 0x00200000u, lmask = cplus ? 0x1FFFu : 0x3FFFu;
    (void)c;
    if (!isr || isr == 0xFFFF)                  /* (not this card's: another on the same line) */
        return;
    wr16(ISR, isr);
    if (isr & (INT_RDU | INT_FOVW))
        rtl.overruns++;
    if (isr & INT_LINK)
        link_say();
    if (isr & INT_SERR) {                       /* (a PCI error: the card stops; started again) */
        rtl.rx_errors++;
        kprintf("GLOS-NET %s error=pci-system restart\n", rtl.name);
        start();
        return;
    }
    while (!(rx[rx_cur].w0 & D_OWN) && guard++ < RX_N) {
        u32 w = rx[rx_cur].w0, len = w & lmask;
        if ((w & (D_FS | D_LS)) == (D_FS | D_LS) && !(w & bad) && len >= 18 && len <= MAX_RX + 4) {
            rtl.rx_frames++;
            net_rx(&rtl, rxbuf + rx_cur * BUF, len - 4);       /* without its CRC */
        } else {
            rtl.rx_errors++;
        }
        rx[rx_cur].w0 = D_OWN | (rx_cur == RX_N - 1 ? D_EOR : 0) | BUF;     /* (the buffer the card's again) */
        rx_cur = (rx_cur + 1) % RX_N;
    }
    if (isr & INT_RER)
        rtl.rx_errors++;
}

static struct pci_dev *find(void)
{
    static const u16 ids[][2] = { { 0x10EC, 0x8169 }, { 0x10EC, 0x8167 }, { 0x1186, 0x4300 } };
    struct pci_dev *d;
    u32 i;
    if (boot_flags() & BI_F_RTLCPLUS) {
        cplus = 1;
        return pci_find(0x10EC, 0x8139, 0);
    }
    for (i = 0; i < sizeof ids / sizeof ids[0]; i++)
        if ((d = pci_find(ids[i][0], ids[i][1], 0)) != 0)
            return d;
    return 0;
}

int rtl8169_probe(void)
{
    struct pci_dev *d = find();
    const char *name;
    u32 i;
    if (!d)
        return -1;
    name = cplus ? "rtl8139c+" : d->device == 0x8167 ? "rtl8110sc" : "rtl8169";
    if (!(d->bar[0] & 1) || !(d->bar[0] & ~3u)) {
        kprintf("GLOS-NET refuse card=%s reason=no-io\n", name);
        return -1;
    }
    if (nic_pci(d, name) != 0)
        return -1;
    if (!(rx = dma_alloc(1, &ring_phys)) || !(rxbuf = dma_alloc(RX_N * BUF / 4096, &rxbuf_phys))
        || !(txbuf = dma_alloc(TX_N * BUF / 4096, &txbuf_phys))) {
        kprintf("GLOS-NET refuse card=%s reason=no-memory\n", name);
        return -1;
    }
    tx = (struct desc *)((u8 *)rx + 512);
    nic_pci_on(d);
    rtl.name = name;
    rtl.base = (u16)(d->bar[0] & ~3u);
    rtl.irq = d->irq;
    if (start() != 0) {
        kprintf("GLOS-NET refuse card=%s base=%x reason=no-response\n", name, rtl.base);
        return -1;
    }
    for (i = 0; i < 6; i++)
        rtl.mac[i] = rd8(IDR0 + i);
    rtl.send = rtl_send;
    rtl.service = rtl_service;
    rtl.stop = rtl_stop;
    rtl.irq_off = rtl_irq_off;
    rtl.irq_on = rtl_irq_on;
    vdev_hide(rtl.base, 0x100);
    nic_claimed(&rtl, d);
    kprintf("GLOS-NET %s rings=%x rxbuf=%x txbuf=%x\n", name, ring_phys, rxbuf_phys, txbuf_phys);
    link_say();
    return 0;
}
