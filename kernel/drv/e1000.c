/* Intel PRO/1000 (the owner, 2026-12-02: "the whole family"): the PCI/PCI-X 8254x (82540EM and EP, the "PRO/1000 MT
 * Mobile Connection" of the ThinkPad T42, 8086:101E; the 82541, 82543, 82544, 82545, 82546, 82547), and the PCIe
 * PRO/1000s that keep the 8254x's legacy descriptors: the 82571, 82572, 82573, 82574, 82583, the 80003ES2LAN and
 * the ICH8, ICH9 and ICH10 chipsets' onboard ports (82566, 82567, 82562V/G/GT). QEMU models the 82540EM (e1000),
 * the 82544GC, the 82545EM and the 82574L (e1000e). (The 82575 and later, igb's, are kernel/drv/igb.c; the PCH
 * ports, 82577 to I219, aren't in: their Management Engine's rules want a machine to test on.)
 *
 * The card reads and writes memory itself through two rings of 16-byte "legacy" descriptors: a buffer's address,
 * its length, and a status byte the card sets (DD, descriptor done; EOP, the frame's last). The receive ring's
 * descriptors from its head (RDH, the card's) to its tail (RDT, ours) are the card's to fill; a frame taken, its
 * descriptor goes back by moving the tail on. Frames to send go in at the transmit tail (TDT), the card sending up
 * to it and marking each DD (RS asks it to). Whole frames only: buffers of 2 KB, the card's CRC stripped (SECRC).
 *
 * Written from Intel's PCI/PCI-X Family of Gigabit Ethernet Controllers Software Developer's Manual (8254x,
 * public): the registers, the descriptors, the initialisation of chapter 14. The link is autonegotiated by the
 * PHY inside (10/100/1000), read from STATUS. The registers through BAR0 (memory, 128 KB). */
#include <string.h>

#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "nic.h"
#include "pci.h"
#include "timer.h"
#include "vm.h"

#define CTRL     0x0000
#define STATUS   0x0008
#define EECD     0x0010
#define EERD     0x0014
#define CTRL_EXT 0x0018
#define EEMNGCTL 0x1010
#define TXDCTL   0x3828
#define ICR      0x00C0                 /* the interrupt causes: reading clears them */
#define IMS      0x00D0                 /* the mask's bits set */
#define IMC      0x00D8                 /* ... and cleared */
#define RCTL     0x0100
#define TCTL     0x0400
#define TIPG     0x0410
#define RDBAL    0x2800
#define RDBAH    0x2804
#define RDLEN    0x2808
#define RDH      0x2810
#define RDT      0x2818
#define RDTR     0x2820                 /* the receive interrupt's delay: none */
#define TDBAL    0x3800
#define TDBAH    0x3804
#define TDLEN    0x3808
#define TDH      0x3810
#define TDT      0x3818
#define MTA      0x5200                 /* the multicast table, 128 words */
#define RAL0     0x5400
#define RAH0     0x5404

#define CTRL_FD    (1u << 0)
#define CTRL_GIO_MASTER_DISABLE (1u << 2)
#define STATUS_GIO_MASTER (1u << 19)
#define STATUS_LAN_INIT_DONE (1u << 9)
#define EECD_AUTO_RD (1u << 9)
#define CTRL_EXT_DRV_LOAD (1u << 28)
#define CTRL_LRST  (1u << 3)
#define CTRL_ASDE  (1u << 5)
#define CTRL_SLU   (1u << 6)
#define CTRL_ILOS  (1u << 7)
#define CTRL_RST   (1u << 26)
#define CTRL_VME   (1u << 30)
#define CTRL_PHY_RST (1u << 31)
#define MDIC     0x0020                 /* (the PHY's registers: data, register, PHY address, op; ready, error) */

#define RCTL_EN    (1u << 1)
#define RCTL_MPE   (1u << 4)            /* every multicast (mDNS's group among them) */
#define RCTL_BAM   (1u << 15)
#define RCTL_SECRC (1u << 26)           /* the CRC stripped */
#define TCTL_EN    (1u << 1)
#define TCTL_PSP   (1u << 3)            /* short frames padded */

#define I_TXDW     (1u << 0)
#define I_LSC      (1u << 2)            /* the link changed */
#define I_RXSEQ    (1u << 3)
#define I_RXDMT0   (1u << 4)            /* receive descriptors running low */
#define I_RXO      (1u << 6)            /* frames lost: no room */
#define I_RXT0     (1u << 7)            /* frames received */
#define INTS       (I_TXDW | I_LSC | I_RXSEQ | I_RXDMT0 | I_RXO | I_RXT0)

#define RX_DD      0x01
#define RX_EOP     0x02
#define TX_EOP     0x01
#define TX_IFCS    0x02                 /* the card adds the CRC */
#define TX_RS      0x08                 /* ... and says DD when sent */
#define TX_DD      0x01

#define RX_N     32                     /* descriptors: multiples of 8 (a ring's length in 128 bytes) */
#define TX_N     16
#define BUF      2048u

struct rxd {
    volatile u32 lo, hi;
    volatile u16 len, csum;
    volatile u8 status, errors;
    volatile u16 special;
};

struct txd {
    volatile u32 lo, hi;
    volatile u16 len;
    volatile u8 cso, cmd, status, css;
    volatile u16 special;
};

static struct nic e1;
static volatile u8 *regs;
static struct rxd *rx;
static struct txd *tx;
static u8 *rxbuf, *txbuf;
static u32 ring_phys, rxbuf_phys, txbuf_phys;
static u32 rx_cur, tx_cur;
static u32 pending;                     /* the causes the IRQ handler read (ICR clears as it is read) */
static u32 link_was = 0xFFFFFFFFu;
/* The chip's generation, as the start differs: */
enum { G_8254X, G_82541, G_82543, G_8257X, G_82573, G_80003, G_ICH };
static int gen;
static int eerd_new;                    /* EERD with the address at bit 2, done at bit 1 (the 82541's and the PCIe
                                           ones'; the 82540's at 8 and 4; the 82543 and 82544 have none) */

static u32 rd(u32 r) { return *(volatile u32 *)(regs + r); }
static void wr(u32 r, u32 v) { *(volatile u32 *)(regs + r) = v; }

static void delay(u32 n)                        /* about n microseconds: an ISA cycle each */
{
    while (n--)
        outb(0x80, 0);
}

static void link_say(void)                      /* STATUS's link, when it changes: LU, FD, the speed in 7:6 */
{
    u32 s = rd(STATUS) & 0xC3u, sp = (s >> 6) & 3;
    if (s == link_was)
        return;
    link_was = s;
    e1.speed = (u16)(!(s & 2) ? 0u : sp == 0 ? 10u : sp == 1 ? 100u : 1000u);
    e1.duplex = (u8)(!(s & 2) ? 0 : (s & 1) ? 2 : 1);
    e1.link = (u8)((s & 2) ? NIC_LINK_UP : NIC_LINK_DOWN);
    kprintf("GLOS-NET %s link=%s speed=%u %s ticks=%u\n", e1.name, (s & 2) ? "up" : "down", e1.speed,
            (s & 1) ? "full" : "half", timer_ticks());
}

/* A PHY register through MDIC (the internal PHY at address 1): read (op 2) or written (op 1); -1 on an error or a
   time-out (igb.c's). */
static int mdic(u32 op, u32 reg, u32 data)
{
    u32 i, v;
    wr(MDIC, (data & 0xFFFF) | reg << 16 | 1u << 21 | op << 26);
    for (i = 0; i < 2000; i++) {
        v = rd(MDIC);
        if (v & (1u << 28))
            return (v & (1u << 30)) ? -1 : (int)(v & 0xFFFF);
        delay(5);
    }
    return -1;
}

/* (The PHY as the last system left it isn't GLOS's to keep: Windows 98's PRO/1000 driver leaves it, for its
   Wake-on-LAN, advertising 10 and 100 alone, and the standby power keeps that through a shutdown. The T42 came
   up at 100 after Windows 98 and later lost its link until its cable was put in again, 2026-12-03.) The 8254x's
   PHY reset (CTRL's PHY_RST for 10 ms: not the 82541's, whose IGP PHY wants an init script after one, nor the
   82543's, reset by its pins), then every speed advertised (MII 4: 10 and 100, half and full; 9: 1000 full) and the
   autonegotiation begun again (MII 0: on, restart, the power-down bit clear). */
static void phy_fresh(u32 ctrl)
{
    int a, g, b;
    if (gen != G_8254X && gen != G_82541)
        return;
    if (gen == G_8254X) {
        wr(CTRL, ctrl | CTRL_PHY_RST);
        delay(10000);
        wr(CTRL, ctrl);
        delay(1000);
    }
    a = mdic(2, 4, 0), g = mdic(2, 9, 0), b = mdic(2, 0, 0);
    if (a < 0 || g < 0 || b < 0) {
        kprintf("GLOS-WARN %s phy unread: the link as the PHY has it\n", e1.name);
        return;
    }
    mdic(1, 4, ((u32)a & ~0x03E0u) | 0x01E0u);
    mdic(1, 9, ((u32)g & ~0x0100u) | 0x0200u);    /* (1000 full alone: the 8254x has no 1000 half) */
    mdic(1, 0, ((u32)b & ~0x0800u) | 0x1000u | 0x0200u);
    kprintf("GLOS-NET %s phy reset=%d adv=%04x/%04x was=%04x/%04x\n", e1.name, gen == G_8254X,
            ((u32)a & ~0x03E0u) | 0x01E0u, ((u32)g & ~0x0100u) | 0x0200u, (u32)a, (u32)g);
}

/* A word of the EEPROM through EERD (words 0-2: the MAC address), or 0xFFFF on a time-out (or no EERD). */
static u16 eeprom(u32 word)
{
    u32 i, v;
    if (gen == G_82543)
        return 0xFFFF;
    wr(EERD, eerd_new ? (word << 2) | 1u : (word << 8) | 1u);
    for (i = 0; i < 10000; i++) {
        v = rd(EERD);
        if (v & (eerd_new ? 0x2u : 0x10u))
            return (u16)(v >> 16);
        delay(1);
    }
    return 0xFFFF;
}

static void rings(void)
{
    u32 i;
    for (i = 0; i < RX_N; i++) {
        rx[i].lo = rxbuf_phys + i * BUF, rx[i].hi = 0;
        rx[i].status = 0, rx[i].errors = 0, rx[i].len = 0;
    }
    for (i = 0; i < TX_N; i++) {
        tx[i].lo = txbuf_phys + i * BUF, tx[i].hi = 0;
        tx[i].cmd = 0, tx[i].status = TX_DD, tx[i].len = 0;   /* (every one free) */
    }
    rx_cur = tx_cur = 0;
}

/* The card reset and set going (chapter 14's order): 0, or -1 if it doesn't come out of reset. */
static int start(void)
{
    u32 n, c;
    wr(IMC, 0xFFFFFFFFu);
    if (gen >= G_8257X) {
        /* (PCIe: the card's own DMA stopped first, GIO master disable, its "pending" bit seen clear; receive and
           transmit off) */
        wr(CTRL, rd(CTRL) | CTRL_GIO_MASTER_DISABLE);
        for (n = 0; n < 10000 && (rd(STATUS) & STATUS_GIO_MASTER); n++)
            delay(1);
        wr(RCTL, 0);
        wr(TCTL, TCTL_PSP);
        (void)rd(STATUS);
        delay(10000);
    }
    wr(CTRL, rd(CTRL) | CTRL_RST);
    delay(2000);                                /* (the manual: 1 us before the next access; the EEPROM's load) */
    for (n = 0; n < 100000 && (rd(CTRL) & CTRL_RST); n++)
        delay(1);
    if (rd(CTRL) & CTRL_RST)
        return -1;
    /* (the NVM's settings loaded after the reset: the 82571/72's EECD auto-read, the 82573/74/83's EEMNGCTL
       configuration done for port 0, the ICH's LAN_INIT_DONE (then cleared); at most about 10 ms each) */
    for (n = 0; n < 10000; n++) {
        if (gen == G_8257X || gen == G_80003 ? (rd(EECD) & EECD_AUTO_RD) != 0
            : gen == G_82573 ? (rd(EEMNGCTL) & (1u << 18)) != 0
            : gen == G_ICH ? (rd(STATUS) & STATUS_LAN_INIT_DONE) != 0 : 1)
            break;
        delay(1);
    }
    if (gen == G_ICH)
        wr(STATUS, rd(STATUS) & ~STATUS_LAN_INIT_DONE);
    if (gen >= G_8257X)                         /* (a driver loaded: the management firmware's to know) */
        wr(CTRL_EXT, rd(CTRL_EXT) | CTRL_EXT_DRV_LOAD);
    wr(IMC, 0xFFFFFFFFu);
    (void)rd(ICR);
    /* The link: up, the speed the PHY autonegotiates; not reset, no VLANs, loss of signal as it is. */
    c = rd(CTRL);
    c |= CTRL_SLU | CTRL_ASDE;
    c &= ~(CTRL_LRST | CTRL_PHY_RST | CTRL_VME | CTRL_ILOS);
    wr(CTRL, c);
    phy_fresh(c);
    for (n = 0; n < 128; n++)
        wr(MTA + n * 4, 0);
    rings();
    wr(RDBAL, ring_phys), wr(RDBAH, 0);
    wr(RDLEN, RX_N * sizeof(struct rxd));
    wr(RDH, 0), wr(RDT, RX_N - 1);              /* (every descriptor but one the card's) */
    wr(RDTR, 0);
    wr(RCTL, RCTL_EN | RCTL_BAM | RCTL_MPE | RCTL_SECRC);  /* (buffers of 2048: BSIZE 0) */
    wr(TDBAL, ring_phys + 1024), wr(TDBAH, 0);
    wr(TDLEN, TX_N * sizeof(struct txd));
    wr(TDH, 0), wr(TDT, 0);
    wr(TIPG, 0x0060200Au);                      /* (the gap between frames: the manual's for copper) */
    if (gen == G_8257X || gen == G_82573 || gen == G_80003)
        wr(TXDCTL, rd(TXDCTL) | (1u << 22));    /* (bit 22: "must be 1" on the PCIe 8257x's) */
    wr(TCTL, TCTL_EN | TCTL_PSP | (0x0Fu << 4) | (0x40u << 12));   /* (collision threshold, distance: full duplex) */
    (void)rd(ICR);
    wr(IMS, INTS);
    return 0;
}

/* At leave: interrupts masked, receive and transmit off, then a reset: the card reads and writes no more memory. */
static void e1_stop(struct nic *c)
{
    u32 n;
    (void)c;
    wr(IMC, 0xFFFFFFFFu);
    wr(RCTL, 0);
    wr(TCTL, 0);
    delay(1000);
    if (gen >= G_8257X) {                       /* (PCIe: its DMA stopped; the port the firmware's again) */
        wr(CTRL_EXT, rd(CTRL_EXT) & ~CTRL_EXT_DRV_LOAD);
        wr(CTRL, rd(CTRL) | CTRL_GIO_MASTER_DISABLE);
        for (n = 0; n < 10000 && (rd(STATUS) & STATUS_GIO_MASTER); n++)
            delay(1);
    }
    wr(CTRL, rd(CTRL) | CTRL_RST);
    for (n = 0; n < 100000 && (rd(CTRL) & CTRL_RST); n++)
        delay(1);
}

/* Its interrupts off in the IRQ handler (the line stays open for others on it) and on after the service. ICR
   clears as it is read: what it said is kept for the service. */
static int e1_irq_off(struct nic *c)
{
    u32 icr;
    (void)c;
    wr(IMC, 0xFFFFFFFFu);
    icr = rd(ICR);
    if (icr && icr != 0xFFFFFFFFu) {
        pending |= icr;
        vm_irq_mine(e1.irq);                    /* (this card asked: not the VM's) */
        return 1;
    }
    return 0;
}

static void e1_irq_on(struct nic *c) { (void)c; wr(IMS, INTS); }

static int e1_send(struct nic *c, const void *frame, u32 len)
{
    struct txd *d = &tx[tx_cur];
    (void)c;
    if (len > ETH_MAX || !(d->status & TX_DD))  /* (the ring is full: that one isn't sent yet) */
        return -1;
    memcpy(txbuf + tx_cur * BUF, frame, len);
    d->len = (u16)len;
    d->cso = 0, d->css = 0, d->special = 0;
    d->status = 0;
    d->cmd = TX_EOP | TX_IFCS | TX_RS;
    tx_cur = (tx_cur + 1) % TX_N;
    __asm__ volatile("" ::: "memory");          /* (the descriptor before the tail moves) */
    wr(TDT, tx_cur);
    e1.tx_frames++;
    return 0;
}

static void e1_service(struct nic *c)
{
    u32 icr = pending | rd(ICR), guard = 0;
    (void)c;
    pending = 0;
    if (icr == 0xFFFFFFFFu)
        return;                                 /* (the card gone) */
    if (icr & I_RXO)
        e1.overruns++;
    if (icr & (I_LSC | I_RXSEQ))
        link_say();
    while ((rx[rx_cur].status & RX_DD) && guard++ < RX_N) {
        struct rxd *d = &rx[rx_cur];
        u32 len = d->len;
        if ((d->status & RX_EOP) && !d->errors && len >= 14 && len <= ETH_MAX) {
            e1.rx_frames++;
            net_rx(&e1, rxbuf + rx_cur * BUF, len);
        } else {
            e1.rx_errors++;
        }
        d->status = 0, d->errors = 0;
        wr(RDT, rx_cur);                        /* (the buffer the card's again: the tail one past it) */
        rx_cur = (rx_cur + 1) % RX_N;
    }
}

/* The family's members with legacy descriptors, by device ID (pci.ids's names): the generation, or -1. */
static int known(u16 id)
{
    switch (id) {
    case 0x100E: case 0x1015: case 0x1016: case 0x1017: case 0x101E:       /* 82540EM, 82540EP (101E: Mobile) */
    case 0x100F: case 0x1011: case 0x1026: case 0x1027: case 0x1028:       /* 82545EM, 82545GM */
    case 0x1010: case 0x1012: case 0x101D: case 0x1079: case 0x107A: case 0x107B:   /* 82546 */
        return G_8254X;
    case 0x1013: case 0x1018: case 0x1076: case 0x1077: case 0x1078: case 0x107C:   /* 82541 (1018, 1077: Mobile) */
    case 0x1019: case 0x101A: case 0x1075:                                  /* 82547 */
        return G_82541;
    case 0x1001: case 0x1004: case 0x1008: case 0x1009: case 0x100C: case 0x100D:   /* 82543, 82544 */
        return G_82543;
    case 0x105E: case 0x105F: case 0x1060: case 0x10A0: case 0x10A1: case 0x10A4: case 0x10A5: case 0x10BC:
    case 0x10D5: case 0x10D9: case 0x10DA:                                  /* 82571 */
    case 0x107D: case 0x107E: case 0x107F: case 0x10B9:                     /* 82572 */
        return G_8257X;
    case 0x108B: case 0x108C: case 0x109A: case 0x10B0: case 0x10B2: case 0x10B3: case 0x10B4:   /* 82573 */
    case 0x10D3: case 0x10F6: case 0x150C:                                  /* 82574L, 82583V */
        return G_82573;
    case 0x1096: case 0x1098: case 0x10BA: case 0x10BB:                     /* 80003ES2LAN */
        return G_80003;
    case 0x1049: case 0x104A: case 0x104B: case 0x104C: case 0x104D: case 0x10C4: case 0x10C5:   /* ICH8 */
    case 0x10BD: case 0x10BF: case 0x10C0: case 0x10C2: case 0x10C3: case 0x10CB: case 0x10CC: case 0x10CD:
    case 0x10CE: case 0x10F5: case 0x294C:                                  /* ICH9 */
    case 0x10DE: case 0x10DF: case 0x10E5: case 0x1501: case 0x1525:      /* ICH10 */
        return G_ICH;
    }
    return -1;
}

int e1000_probe(void)
{
    struct pci_dev *d = 0;
    const char *name = "e1000";
    u32 i, ral, rah, cmd;
    int k = -1;
    for (i = 0; (d = pci_at((int)i)) != 0; i++)
        if (d->vendor == 0x8086 && (k = known(d->device)) >= 0)
            break;
    if (!d)
        return -1;
    gen = k;
    eerd_new = gen == G_82541 || gen >= G_8257X;
    if (gen >= G_8257X)
        name = "e1000e";
    if ((d->bar[0] & 1) || !(d->bar[0] & ~0xFu)) {
        kprintf("GLOS-NET refuse card=%s device=%04x reason=no-memory-bar\n", name, d->device);
        return -1;
    }
    if (nic_pci(d, name) != 0)
        return -1;
    if (!(regs = mm_dev_map(d->bar[0] & ~0xFu, 0x20000)) || !(rx = dma_alloc(1, &ring_phys))
        || !(rxbuf = dma_alloc(RX_N * BUF / 4096, &rxbuf_phys)) || !(txbuf = dma_alloc(TX_N * BUF / 4096, &txbuf_phys))) {
        kprintf("GLOS-NET refuse card=%s reason=no-memory\n", name);
        return -1;
    }
    tx = (struct txd *)((u8 *)rx + 1024);
    nic_pci_on(d);
    cmd = pci_read32(d->bus, d->dev, d->fn, 4) & 0xFFFF;
    pci_write32(d->bus, d->dev, d->fn, 4, cmd | 0x06);     /* (memory and bus mastering) */
    e1.name = name;
    e1.base = 0;
    e1.irq = d->irq;
    if (start() != 0) {
        kprintf("GLOS-NET refuse card=%s device=%04x reason=no-response\n", name, d->device);
        return -1;
    }
    /* The MAC address: the card's own receive address 0, loaded from its EEPROM at reset (AV set); else the
       EEPROM's first three words, then put there. */
    ral = rd(RAL0), rah = rd(RAH0);
    if (!(rah & 0x80000000u) || !(ral | (rah & 0xFFFF))) {
        u16 w0 = eeprom(0), w1 = eeprom(1), w2 = eeprom(2);
        ral = w0 | (u32)w1 << 16, rah = w2 | 0x80000000u;
        wr(RAL0, ral), wr(RAH0, rah);
    }
    for (i = 0; i < 4; i++)
        e1.mac[i] = (u8)(ral >> (8 * i));
    e1.mac[4] = (u8)rah, e1.mac[5] = (u8)(rah >> 8);
    e1.send = e1_send;
    e1.service = e1_service;
    e1.stop = e1_stop;
    e1.irq_off = e1_irq_off;
    e1.irq_on = e1_irq_on;
    nic_claimed(&e1, d);
    kprintf("GLOS-NET %s device=%04x regs=%x rings=%x rxbuf=%x txbuf=%x\n", name, d->device, d->bar[0] & ~0xFu,
            ring_phys, rxbuf_phys, txbuf_phys);
    link_say();
    return 0;
}
