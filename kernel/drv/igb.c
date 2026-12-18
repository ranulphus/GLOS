/* Intel's igb gigabit family (the owner, 2026-12-02: the PRO/1000 "whole family", generation 3): the 82575, 82576,
 * 82580, I350, I210 and I211. QEMU's igb models the 82576.
 *
 * As kernel/drv/e1000.c, with the newer chips' queue 0: its registers at C000h (receive) and E000h (transmit), each
 * queue enabled by its own control (RXDCTL, TXDCTL bit 25) once its ring is set, the receive buffers' size and the
 * descriptors' format in SRRCTL: 2 KB, "advanced, one buffer" (the address in, the status, errors and length
 * written back over it: given back, a descriptor's address is written again). QEMU's 82576 writes that format
 * whatever SRRCTL asks, so it is the one used; frames to send go in the 8254x's legacy descriptors. The
 * copper PHY may come up powered down (the I210's): its control register's power-down bit cleared through MDIC.
 * The MAC address is receive address 0, loaded from the NVM (or the I210/I211's iNVM) at reset.
 *
 * Written from Intel's public 82576 and I210 datasheets; Linux's igb (GPL) as a behaviour reference only. */
#include <string.h>

#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "nic.h"
#include "pci.h"
#include "vm.h"

#define CTRL     0x0000
#define STATUS   0x0008
#define EEC      0x0010
#define EERD     0x0014
#define CTRL_EXT 0x0018
#define MDIC     0x0020
#define ICR      0x00C0
#define IMS      0x00D0
#define IMC      0x00D8
#define RCTL     0x0100
#define TCTL     0x0400
#define MTA      0x5200
#define RAL0     0x5400
#define RAH0     0x5404
#define RDBAL    0xC000
#define RDBAH    0xC004
#define RDLEN    0xC008
#define SRRCTL   0xC00C
#define RDH      0xC010
#define RDT      0xC018
#define RXDCTL   0xC028
#define TDBAL    0xE000
#define TDBAH    0xE004
#define TDLEN    0xE008
#define TDH      0xE010
#define TDT      0xE018
#define TXDCTL   0xE028

#define CTRL_GIO_MASTER_DISABLE (1u << 2)
#define CTRL_SLU   (1u << 6)
#define CTRL_RST   (1u << 26)
#define STATUS_GIO_MASTER (1u << 19)
#define EEC_AUTO_RD (1u << 9)
#define CTRL_EXT_DRV_LOAD (1u << 28)
#define QUEUE_ENABLE (1u << 25)

#define RCTL_EN    (1u << 1)
#define RCTL_MPE   (1u << 4)
#define RCTL_BAM   (1u << 15)
#define RCTL_SECRC (1u << 26)
#define TCTL_EN    (1u << 1)
#define TCTL_PSP   (1u << 3)

#define I_TXDW     (1u << 0)
#define I_LSC      (1u << 2)
#define I_RXDMT0   (1u << 4)
#define I_RXO      (1u << 6)            /* (the 82576's "RX_MISS"-class overrun) */
#define I_RXDW     (1u << 7)            /* a received frame's descriptor written back */
#define INTS       (I_TXDW | I_LSC | I_RXDMT0 | I_RXO | I_RXDW)

#define RX_DD      0x01
#define RX_EOP     0x02
#define TX_EOP     0x01
#define TX_IFCS    0x02
#define TX_RS      0x08
#define TX_DD      0x01

#define RX_N     32
#define TX_N     16
#define BUF      2048u

/* The advanced receive descriptor: read (the buffer's address, the header buffer's: none) and written back
   (dword 2: the extended status, DD bit 0, EOP bit 1, and the errors in 31:20, RXE 31; dword 3: the length). */
struct rxd {
    volatile u32 lo, hi, hlo, hhi;
};
#define RXD_STATUS(d) ((d)->hlo)
#define RXD_LEN(d) ((d)->hhi & 0xFFFFu)

struct txd {
    volatile u32 lo, hi;
    volatile u16 len;
    volatile u8 cso, cmd, status, css;
    volatile u16 special;
};

static struct nic ig;
static volatile u8 *regs;
static struct rxd *rx;
static struct txd *tx;
static u8 *rxbuf, *txbuf;
static u32 ring_phys, rxbuf_phys, txbuf_phys;
static u32 rx_cur, tx_cur;
static u32 pending;
static u32 link_was = 0xFFFFFFFFu;

static u32 rd(u32 r) { return *(volatile u32 *)(regs + r); }
static void wr(u32 r, u32 v) { *(volatile u32 *)(regs + r) = v; }

static void delay(u32 n)
{
    while (n--)
        outb(0x80, 0);
}

static void link_say(void)
{
    u32 s = rd(STATUS) & 0xC3u, sp = (s >> 6) & 3;
    if (s == link_was)
        return;
    link_was = s;
    ig.speed = (u16)(!(s & 2) ? 0u : sp == 0 ? 10u : sp == 1 ? 100u : 1000u);
    ig.duplex = (u8)(!(s & 2) ? 0 : (s & 1) ? 2 : 1);
    ig.link = (u8)((s & 2) ? NIC_LINK_UP : NIC_LINK_DOWN);
    kprintf("GLOS-NET %s link=%s speed=%u %s\n", ig.name, (s & 2) ? "up" : "down", ig.speed, (s & 1) ? "full" : "half");
}

/* A PHY register through MDIC (the internal PHY at address 1): read (op 2) or written (op 1); -1 on an error or a
   time-out. */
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

static u16 eeprom(u32 word)
{
    u32 i, v;
    wr(EERD, (word << 2) | 1u);
    for (i = 0; i < 10000; i++) {
        v = rd(EERD);
        if (v & 2u)
            return (u16)(v >> 16);
        delay(1);
    }
    return 0xFFFF;
}

static void rings(void)
{
    u32 i;
    for (i = 0; i < RX_N; i++)
        rx[i].lo = rxbuf_phys + i * BUF, rx[i].hi = 0, rx[i].hlo = 0, rx[i].hhi = 0;
    for (i = 0; i < TX_N; i++) {
        tx[i].lo = txbuf_phys + i * BUF, tx[i].hi = 0;
        tx[i].cmd = 0, tx[i].status = TX_DD, tx[i].len = 0;
    }
    rx_cur = tx_cur = 0;
}

static int queue_on(u32 reg, u32 v)             /* a queue's control written with ENABLE, which it then reads */
{
    u32 n;
    wr(reg, v | QUEUE_ENABLE);
    for (n = 0; n < 10000 && !(rd(reg) & QUEUE_ENABLE); n++)
        delay(1);
    return (rd(reg) & QUEUE_ENABLE) ? 0 : -1;
}

static int start(void)
{
    u32 n;
    int b;
    wr(IMC, 0xFFFFFFFFu);
    wr(CTRL, rd(CTRL) | CTRL_GIO_MASTER_DISABLE);       /* (its DMA stopped first) */
    for (n = 0; n < 10000 && (rd(STATUS) & STATUS_GIO_MASTER); n++)
        delay(1);
    wr(RCTL, 0);
    wr(TCTL, TCTL_PSP);
    (void)rd(STATUS);
    delay(10000);
    wr(CTRL, rd(CTRL) | CTRL_RST);
    delay(2000);
    for (n = 0; n < 100000 && (rd(CTRL) & CTRL_RST); n++)
        delay(1);
    if (rd(CTRL) & CTRL_RST)
        return -1;
    for (n = 0; n < 10000 && !(rd(EEC) & EEC_AUTO_RD); n++)    /* (the NVM's load) */
        delay(1);
    wr(IMC, 0xFFFFFFFFu);
    (void)rd(ICR);
    wr(CTRL_EXT, rd(CTRL_EXT) | CTRL_EXT_DRV_LOAD);
    wr(CTRL, (rd(CTRL) | CTRL_SLU) & ~CTRL_GIO_MASTER_DISABLE);
    /* (the copper PHY powered up, BMCR's power-down bit 11 cleared, and its autonegotiation on and begun again:
       after the MAC's reset QEMU's 82576 PHY waits for that restart before it says the link, BMSR's "complete") */
    if ((b = mdic(2, 0, 0)) >= 0)
        mdic(1, 0, ((u32)b & ~0x0800u) | 0x1000u | 0x0200u);
    for (n = 0; n < 128; n++)
        wr(MTA + n * 4, 0);
    rings();
    wr(RDBAL, ring_phys), wr(RDBAH, 0);
    wr(RDLEN, RX_N * sizeof(struct rxd));
    wr(SRRCTL, 2u | (1u << 25) | (1u << 31));  /* (2 KB buffers, advanced one-buffer descriptors, frames dropped
                                                   when full) */
    wr(RDH, 0), wr(RDT, 0);
    if (queue_on(RXDCTL, 0) != 0)
        return -1;
    wr(RDT, RX_N - 1);
    wr(RCTL, RCTL_EN | RCTL_BAM | RCTL_MPE | RCTL_SECRC);
    wr(TDBAL, ring_phys + 1024), wr(TDBAH, 0);
    wr(TDLEN, TX_N * sizeof(struct txd));
    wr(TDH, 0), wr(TDT, 0);
    if (queue_on(TXDCTL, 1u << 16) != 0)        /* (WTHRESH 1: each descriptor's DD written back) */
        return -1;
    wr(TCTL, TCTL_EN | TCTL_PSP | (0x0Fu << 4) | (0x40u << 12));
    (void)rd(ICR);
    wr(IMS, INTS);
    return 0;
}

static void ig_stop(struct nic *c)
{
    u32 n;
    (void)c;
    wr(IMC, 0xFFFFFFFFu);
    wr(RCTL, 0);
    wr(TCTL, 0);
    delay(1000);
    wr(CTRL_EXT, rd(CTRL_EXT) & ~CTRL_EXT_DRV_LOAD);
    wr(CTRL, rd(CTRL) | CTRL_GIO_MASTER_DISABLE);
    for (n = 0; n < 10000 && (rd(STATUS) & STATUS_GIO_MASTER); n++)
        delay(1);
    wr(CTRL, rd(CTRL) | CTRL_RST);
    for (n = 0; n < 100000 && (rd(CTRL) & CTRL_RST); n++)
        delay(1);
}

static int ig_irq_off(struct nic *c)
{
    u32 icr;
    (void)c;
    wr(IMC, 0xFFFFFFFFu);
    icr = rd(ICR);
    if (icr && icr != 0xFFFFFFFFu) {
        pending |= icr;
        vm_irq_mine(ig.irq);
        return 1;
    }
    return 0;
}

static void ig_irq_on(struct nic *c) { (void)c; wr(IMS, INTS); }

static int ig_send(struct nic *c, const void *frame, u32 len)
{
    struct txd *d = &tx[tx_cur];
    (void)c;
    if (len > ETH_MAX || !(d->status & TX_DD))
        return -1;
    memcpy(txbuf + tx_cur * BUF, frame, len);
    d->len = (u16)len;
    d->cso = 0, d->css = 0, d->special = 0;
    d->status = 0;
    d->cmd = TX_EOP | TX_IFCS | TX_RS;
    tx_cur = (tx_cur + 1) % TX_N;
    __asm__ volatile("" ::: "memory");
    wr(TDT, tx_cur);
    ig.tx_frames++;
    return 0;
}

static void ig_service(struct nic *c)
{
    u32 icr = pending | rd(ICR), guard = 0;
    (void)c;
    pending = 0;
    if (icr == 0xFFFFFFFFu)
        return;
    if (icr & I_RXO)
        ig.overruns++;
    if (icr & I_LSC)
        link_say();
    while ((RXD_STATUS(&rx[rx_cur]) & RX_DD) && guard++ < RX_N) {
        struct rxd *d = &rx[rx_cur];
        u32 st = RXD_STATUS(d), len = RXD_LEN(d);
        if ((st & RX_EOP) && !(st & 0x80000000u) && len >= 14 && len <= ETH_MAX) {
            ig.rx_frames++;
            net_rx(&ig, rxbuf + rx_cur * BUF, len);
        } else {
            ig.rx_errors++;
        }
        d->lo = rxbuf_phys + rx_cur * BUF, d->hi = 0, d->hlo = 0, d->hhi = 0;    /* (read format again) */
        wr(RDT, rx_cur);
        rx_cur = (rx_cur + 1) % RX_N;
    }
}

/* The family by device ID (pci.ids's names; not the virtual functions, the unprogrammed I210, the SoCs' I354 and
   DH89xx). */
static int known(u16 id)
{
    switch (id) {
    case 0x10A7: case 0x10A9: case 0x10D6: case 0x10E2:                     /* 82575 */
    case 0x10C9: case 0x10E6: case 0x10E7: case 0x10E8: case 0x150A: case 0x150D: case 0x1518: case 0x1526:   /* 82576 */
    case 0x1509: case 0x150E: case 0x150F: case 0x1510: case 0x1511: case 0x1516: case 0x1527:   /* 82580 */
    case 0x1521: case 0x1522: case 0x1523: case 0x1524:                     /* I350 */
    case 0x1533: case 0x1536: case 0x1537: case 0x1538: case 0x157B: case 0x157C: case 0x15F6:   /* I210 */
    case 0x1539:                                                            /* I211 */
        return 1;
    }
    return 0;
}

int igb_probe(void)
{
    struct pci_dev *d = 0;
    const char *name = "igb";
    u32 i, ral, rah, cmd;
    for (i = 0; (d = pci_at((int)i)) != 0; i++)
        if (d->vendor == 0x8086 && known(d->device))
            break;
    if (!d)
        return -1;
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
    pci_write32(d->bus, d->dev, d->fn, 4, cmd | 0x06);
    ig.name = name;
    ig.base = 0;
    ig.irq = d->irq;
    if (start() != 0) {
        kprintf("GLOS-NET refuse card=%s device=%04x reason=no-response\n", name, d->device);
        return -1;
    }
    ral = rd(RAL0), rah = rd(RAH0);
    if (!(rah & 0x80000000u) || !(ral | (rah & 0xFFFF))) {
        u16 w0 = eeprom(0), w1 = eeprom(1), w2 = eeprom(2);
        ral = w0 | (u32)w1 << 16, rah = w2 | 0x80000000u;
        wr(RAL0, ral), wr(RAH0, rah);
    }
    for (i = 0; i < 4; i++)
        ig.mac[i] = (u8)(ral >> (8 * i));
    ig.mac[4] = (u8)rah, ig.mac[5] = (u8)(rah >> 8);
    ig.send = ig_send;
    ig.service = ig_service;
    ig.stop = ig_stop;
    ig.irq_off = ig_irq_off;
    ig.irq_on = ig_irq_on;
    nic_claimed(&ig, d);
    kprintf("GLOS-NET %s device=%04x regs=%x rings=%x rxbuf=%x txbuf=%x\n", name, d->device, d->bar[0] & ~0xFu,
            ring_phys, rxbuf_phys, txbuf_phys);
    link_say();
    return 0;
}
