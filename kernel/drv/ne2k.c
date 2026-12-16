/* NE2000 (DP8390 core): the RTL8029 on PCI, else an ISA card at a common
 * base (PRD §4.4). 16 KB of card memory: transmit buffer at 4000h (pages
 * 40h-45h), receive ring 4600h-7FFFh. Word-wide remote DMA throughout.
 *
 * What makes GLOS refuse a card is in nic.c. An ISA card's IRQ is found by
 * making it interrupt and reading the PICs' request registers. */
#include "devlist.h"
#include "io.h"
#include "kprintf.h"
#include "nic.h"
#include "pci.h"
#include "timer.h"
#include "vm.h"

#define CR      0x00
#define PSTART  0x01
#define PSTOP   0x02
#define BNRY    0x03
#define TPSR    0x04
#define TBCR0   0x05
#define TBCR1   0x06
#define ISR     0x07
#define RSAR0   0x08
#define RSAR1   0x09
#define RBCR0   0x0A
#define RBCR1   0x0B
#define RCR     0x0C
#define TCR     0x0D
#define DCR     0x0E
#define IMR     0x0F
#define CURR    0x07                    /* page 1 */
#define DATA    0x10
#define RESET   0x1F

#define TX_PAGE   0x40
#define RX_START  0x46
#define RX_STOP   0x80

#define ISR_PRX 0x01
#define ISR_PTX 0x02
#define ISR_RXE 0x04
#define ISR_TXE 0x08
#define ISR_OVW 0x10
#define ISR_CNT 0x20
#define ISR_RDC 0x40
#define ISR_RST 0x80

static struct nic ne;
static u8 frame[ETH_MAX + 6];
static int tx_busy;
static u32 restarts;                    /* the times the ring was begun again for what was found in it */

static u8 rd(u8 reg) { return inb((u16)(ne.base + reg)); }
static void wr(u8 reg, u8 v) { outb((u16)(ne.base + reg), v); }

static int wait_rdc(void)
{
    u32 n;
    for (n = 0; n < 100000; n++)
        if (rd(ISR) & ISR_RDC) {
            wr(ISR, ISR_RDC);
            return 0;
        }
    return -1;
}

/* Remote DMA: card memory to dst, len bytes (word transfers, len rounded up). */
static int dma_read(u32 src, u8 *dst, u32 len)
{
    u32 i, words = (len + 1) / 2;
    u16 w;
    wr(CR, 0x22);
    wr(RBCR0, (u8)(words * 2));
    wr(RBCR1, (u8)((words * 2) >> 8));
    wr(RSAR0, (u8)src);
    wr(RSAR1, (u8)(src >> 8));
    wr(CR, 0x0A);                               /* start, remote read */
    for (i = 0; i < words; i++) {
        w = inw((u16)(ne.base + DATA));
        dst[2 * i] = (u8)w;
        if (2 * i + 1 < len)
            dst[2 * i + 1] = (u8)(w >> 8);
    }
    return wait_rdc();
}

static int dma_write(u32 dst, const u8 *src, u32 len)
{
    u32 i, words = (len + 1) / 2;
    wr(ISR, ISR_RDC);
    wr(CR, 0x22);
    wr(RBCR0, (u8)(words * 2));
    wr(RBCR1, (u8)((words * 2) >> 8));
    wr(RSAR0, (u8)dst);
    wr(RSAR1, (u8)(dst >> 8));
    wr(CR, 0x12);                               /* start, remote write */
    for (i = 0; i < words; i++)
        outw((u16)(ne.base + DATA), (u16)(src[2 * i] | ((2 * i + 1 < len ? src[2 * i + 1] : 0) << 8)));
    return wait_rdc();
}

static int reset(void)
{
    u32 n;
    wr(RESET, rd(RESET));
    for (n = 0; n < 100000; n++)
        if (rd(ISR) & ISR_RST)
            break;
    if (!(rd(ISR) & ISR_RST))
        return -1;
    wr(ISR, 0xFF);
    return 0;
}

/* Stopped, loopback, the station address from the PROM, then running. */
static int setup(void)
{
    u8 prom[32];
    int i, doubled = 1;

    wr(CR, 0x21);                               /* page 0, stopped, no DMA */
    wr(DCR, 0x49);                              /* word-wide, normal, 8-byte FIFO */
    wr(RBCR0, 0);
    wr(RBCR1, 0);
    wr(IMR, 0);
    wr(ISR, 0xFF);
    wr(RCR, 0x20);                              /* monitor */
    wr(TCR, 0x02);                              /* internal loopback */
    if (dma_read(0, prom, 32) != 0)
        return -1;
    for (i = 0; i < 12; i += 2)                 /* word-wide PROM reads repeat each byte */
        if (prom[i] != prom[i + 1])
            doubled = 0;
    for (i = 0; i < 6; i++)
        ne.mac[i] = doubled ? prom[2 * i] : prom[i];
    wr(PSTART, RX_START);
    wr(PSTOP, RX_STOP);
    wr(BNRY, RX_START);
    wr(CR, 0x61);                               /* page 1 */
    for (i = 0; i < 6; i++)
        wr((u8)(1 + i), ne.mac[i]);
    wr(CURR, RX_START + 1);
    for (i = 0; i < 8; i++)
        wr((u8)(8 + i), 0xFF);                  /* multicast: all (IPv4 multicast later) */
    wr(CR, 0x21);
    wr(ISR, 0xFF);
    wr(IMR, ISR_PRX | ISR_PTX | ISR_RXE | ISR_TXE | ISR_OVW);
    wr(CR, 0x22);                               /* started */
    wr(TCR, 0x00);
    wr(RCR, 0x0C);                              /* broadcasts and multicasts too (mDNS's group) */
    return 0;
}

/* At leave: stopped, no remote DMA, no interrupts. */
static void ne_stop(struct nic *n)
{
    (void)n;
    wr(CR, 0x21);
    wr(IMR, 0);
}

static int ne_send(struct nic *n, const void *f, u32 len)
{
    u32 spin;
    (void)n;
    if (len > ETH_MAX)
        return -1;
    for (spin = 0; tx_busy && spin < 200000; spin++) {  /* the last frame is still going */
        if (rd(ISR) & (ISR_PTX | ISR_TXE)) {
            wr(ISR, ISR_PTX | ISR_TXE);
            tx_busy = 0;
        } else if (!(rd(CR) & 0x04)) {          /* (the transmitter stands idle: its interrupt was taken with
                                                   another's, or the card was stopped under the frame. Without
                                                   this look every later frame waited the whole count and was
                                                   refused) */
            tx_busy = 0;
        }
    }
    if (tx_busy)
        return -1;
    memcpy(frame, f, len);
    if (len < 60) {                             /* the minimum Ethernet frame */
        memset(frame + len, 0, 60 - len);
        len = 60;
    }
    if (dma_write(TX_PAGE << 8, frame, len) != 0)
        return -1;
    wr(TPSR, TX_PAGE);
    wr(TBCR0, (u8)len);
    wr(TBCR1, (u8)(len >> 8));
    wr(CR, 0x26);                               /* transmit */
    tx_busy = 1;
    ne.tx_frames++;
    return 0;
}

/* The ring begun again, empty: the DP8390's recovery sequence for a receive-buffer overflow, which stops the
   card (a frame it was sending is lost with it: the transmitter is free again), puts the ring's two pointers
   at its start and starts the card. */
static void ring_reset(void)
{
    u32 n;
    wr(CR, 0x21);
    for (n = 0; n < 2000; n++)
        (void)rd(ISR);
    wr(RBCR0, 0);
    wr(RBCR1, 0);
    wr(TCR, 0x02);
    wr(CR, 0x22);
    wr(BNRY, RX_START);
    wr(CR, 0x62);
    wr(CURR, RX_START + 1);
    wr(CR, 0x22);
    wr(ISR, ISR_OVW);
    wr(TCR, 0x00);
    tx_busy = 0;
}

static void overflow(void)
{
    ne.overruns++;
    ring_reset();
}

/* What was found in the ring is no frame's: the ring begun again, and a line in the log (the first few times,
   then every 256th). */
static void ring_restart(const char *why, u32 page, u32 curr, const u8 *hdr)
{
    ne.rx_errors++;
    if (restarts++ < 8 || !(restarts & 255))
        kprintf("GLOS-NET ne2000 ring restart why=%s page=%02x curr=%02x header=%02x.%02x.%02x.%02x times=%u\n", why, page,
                curr, hdr[0], hdr[1], hdr[2], hdr[3], restarts);
    ring_reset();
}

/* The page a frame's header must name as the next frame's: the page after those its own length fills, as the
   DP8390 counts them (the frame's first page, one more, and the length's high byte), or the one after that
   (cards and emulators differ by the four bytes of the CRC); round the ring's end. */
static int next_ok(u32 page, u32 named, u32 len)
{
    u32 expect = page + 1 + (len >> 8);
    if (expect >= RX_STOP)
        expect -= RX_STOP - RX_START;
    return named == expect || named == (expect + 1 >= RX_STOP ? RX_START : expect + 1);
}

/* The frames the card has for us, from the ring. Each has the card's own header before it: its state, the
   page of the next frame, its length. A real DP8390 now and then leaves a header that is not one (the status
   byte never written, a ring gone round under load, noise on an old bus; 86Box's never does): it is believed
   only if its next page is the one its own length ends at, and one turn takes no more frames than four rings
   full (a card that fills it faster than that is not being kept up with anyway). Otherwise the ring is begun
   again. This loop believed any header whose next page lay in the ring:
   one that named its own page, or pages behind it, kept it going round for ever, in the network's thread,
   which outranks every other: the PC stood still with no word (the 486 bench, 2026-11-18 and 19). */
static void receive(void)
{
    u8 hdr[4] = { 0, 0, 0, 0 };
    u32 next, curr, len, at, first, taken = 0;
    for (;;) {
        wr(CR, 0x62);
        curr = rd(CURR);
        wr(CR, 0x22);
        next = rd(BNRY) + 1u;
        if (next >= RX_STOP)
            next = RX_START;
        if (next == curr)
            return;
        if (curr < RX_START || curr >= RX_STOP) {       /* (the card's own pointer is nowhere in its ring) */
            ring_restart("pointer", next, curr, hdr);
            return;
        }
        if (taken++ >= 4 * (RX_STOP - RX_START)) {      /* (round and round, the card's pointer never met) */
            ring_restart("endless", next, curr, hdr);
            return;
        }
        if (dma_read(next << 8, hdr, 4) != 0)
            return;
        len = (u32)(hdr[2] | (hdr[3] << 8));
        if (hdr[1] < RX_START || hdr[1] >= RX_STOP || len < 4 + 14 || len > ETH_MAX + 4 + 4
            || !next_ok(next, hdr[1], len)) {
            ring_restart("header", next, curr, hdr);
            return;
        }
        len -= 4;
        if (len > ETH_MAX)
            len = ETH_MAX;                      /* the CRC, if the card counts it */
        at = (next << 8) + 4;
        first = (RX_STOP << 8) - at;
        if (len <= first) {
            dma_read(at, frame, len);
        } else {                                /* the frame wraps round the ring */
            dma_read(at, frame, first);
            dma_read(RX_START << 8, frame + first, len - first);
        }
        if (hdr[0] & 0x01) {                    /* received intact */
            ne.rx_frames++;
            net_rx(&ne, frame, len);
        } else {
            ne.rx_errors++;
        }
        wr(BNRY, (u8)(hdr[1] == RX_START ? RX_STOP - 1 : hdr[1] - 1));
    }
}

/* Until the card has nothing left to report: an event arriving while we work
   keeps its interrupt line high, and on an edge-triggered line that would
   never interrupt again. */
static void ne_service(struct nic *n)
{
    u8 isr;
    int rounds;
    (void)n;
    wr(CR, 0x22);
    for (rounds = 0; rounds < 16; rounds++) {
        isr = rd(ISR) & (ISR_PRX | ISR_PTX | ISR_RXE | ISR_TXE | ISR_OVW | ISR_CNT);
        if (!isr)
            return;
        if (isr & ISR_OVW)
            overflow();
        if (isr & (ISR_PTX | ISR_TXE))
            tx_busy = 0;
        wr(ISR, isr);
        if (isr & (ISR_PRX | ISR_RXE | ISR_OVW))
            receive();
    }
}

/* An ISA card's IRQ: have it interrupt (remote DMA complete) with every line masked, and see which request
   appears. The card's own interrupts are off and its status clear before the first look: setup() leaves a received
   packet's interrupt on, and a packet that came in first (after a warm restart the network is busy: Loop A's SSH
   asking again, 2026-12-13's idle case on the 486) held the line high already, so no request appeared and the card
   was refused. A miss is said, with what the 8259s showed, and tried again. */
static int isa_irq_once(u16 *was, u16 *now)
{
    u8 before[2], after[2];
    u16 saved = (u16)(inb(0x21) | (inb(0xA1) << 8));
    int i;
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF);
    wr(IMR, 0);                                 /* (the card's line low: nothing of its own pending) */
    wr(ISR, 0xFF);
    for (i = 0; i < 1000; i++)
        (void)inb(0x80);                        /* (about a millisecond: the line settles) */
    outb(0x20, 0x0A);
    outb(0xA0, 0x0A);
    before[0] = inb(0x20);
    before[1] = inb(0xA0);
    wr(IMR, ISR_RDC);                           /* a 2-byte remote read: RDC */
    wr(CR, 0x22);
    wr(RBCR0, 2);
    wr(RBCR1, 0);
    wr(RSAR0, 0);
    wr(RSAR1, 0);
    wr(CR, 0x0A);
    (void)inw((u16)(ne.base + DATA));
    for (i = 0; i < 100000 && !(rd(ISR) & ISR_RDC); i++) ;
    after[0] = inb(0x20);                       /* before acknowledging: a request that */
    after[1] = inb(0xA0);                       /* drops early can leave the 8259's IRR */
    wr(ISR, 0xFF);
    wr(IMR, ISR_PRX | ISR_PTX | ISR_RXE | ISR_TXE | ISR_OVW);    /* as setup() left it */
    outb(0x21, (u8)saved);
    outb(0xA1, (u8)(saved >> 8));
    *was = (u16)(before[0] | before[1] << 8);
    *now = (u16)(after[0] | after[1] << 8);
    {                                           /* the one line that rose, never the kernel's own: the timer (0),
                                                   the cascade (2), the RTC (8, the kernel's clock at 1024 Hz) and
                                                   the FPU (13) rise in the window as they like. Two lines rising:
                                                   ambiguous, tried again. (Loadable drivers, 2026-12-16: the probe
                                                   runs in kmod's thread with the RTC ticking, and IRQ 8 rose in
                                                   the window first: the 486's NE2000 taken as on IRQ 8, refused by
                                                   vm_claim_irq, polled) */
        u16 rose = (u16)(*now & ~*was) & (u16)~((1u << 0) | (1u << 2) | (1u << 8) | (1u << 13));
        if (!rose || (rose & (rose - 1)))
            return -1;
        for (i = 0; !(rose & (1u << i)); i++) ;
        return i;
    }
}

static int isa_irq(void)
{
    u16 was, now;
    int tries, irq;
    for (tries = 1; tries <= 3; tries++) {
        if ((irq = isa_irq_once(&was, &now)) >= 0)
            return irq;
        kprintf("GLOS-NET irq-probe miss try=%d irr-before=%04x irr-after=%04x\n", tries, was, now);
    }
    return -1;
}

static int claim(const char *name, u16 base, int irq, struct pci_dev *d)
{
    ne.name = name;
    ne.base = base;
    ne.speed = 10;                              /* (the 8390's Ethernet: 10 Mbit/s alone) */
    if (reset() != 0 || setup() != 0) {
        kprintf("GLOS-NET refuse card=%s base=%x reason=no-response\n", name, base);
        return -1;
    }
    if (irq < 0)
        irq = isa_irq();
    if (irq <= 0 || irq == 2 || irq >= 16) {
        kprintf("GLOS-NET refuse card=%s base=%x reason=no-irq\n", name, base);
        return -1;
    }
    ne.irq = (u8)irq;
    ne.send = ne_send;
    ne.service = ne_service;
    ne.stop = ne_stop;
    vdev_hide(base, 0x20);
    nic_claimed(&ne, d);
    return 0;
}

int ne2k_probe(void)
{
    static const u16 isa[] = { 0x300, 0x280, 0x320, 0x340, 0x360 };
    struct pci_dev *d = pci_find(0x10EC, 0x8029, 0);
    u32 i;

    if (d) {
        if (!(d->bar[0] & 1)) {
            kprintf("GLOS-NET refuse card=rtl8029 reason=no-io\n");
            return -1;
        }
        if (nic_pci(d, "rtl8029") != 0)
            return -1;
        pci_write32(d->bus, d->dev, d->fn, 4, pci_read32(d->bus, d->dev, d->fn, 4) | 0x05);  /* I/O, bus master */
        return claim("rtl8029", (u16)(d->bar[0] & ~3u), d->irq, d);
    }
    if (dev_turned_off("ne2000")) {             /* ([devices] off: an ISA card is DOS's, wherever it is) */
        kprintf("GLOS-NET refuse card=ne2000 reason=off\n");
        dev_note("ne2000", "ne2000", DEVS_OFF, "", 0);
        return -1;
    }
    for (i = 0; i < ARRAY_SIZE(isa); i++) {
        u8 cr = inb(isa[i]);
        if (cr == 0xFF)
            continue;
        ne.base = isa[i];
        if (reset() == 0)
            return claim("ne2000", isa[i], -1, 0);
    }
    return -1;
}
