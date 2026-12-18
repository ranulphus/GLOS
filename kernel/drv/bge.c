/* Broadcom NetXtreme gigabit, the "5705-plus" chips that start the plain way (the owner, 2026-12-02: "PCIe
 * 5705-5764 first"): the BCM5705 and 5705M (14E4:1653, 165D, 165E; the HP Compaq nc6000's 5705M first, on PCI),
 * and the PCIe 5721 (1659), 5751 and 5751M (1677, 167D), 5752 and 5752M (1600, 1601), 5753 and 5753M (16F7,
 * 16FD), 5754 (167A), 5755 and 5755M (167B, 1673), 5787 and 5787M (169B, 1693). A card is taken only when the
 * ASIC revision it reports is one of those families' (5705, 5750, 5752, 5755, 5754/5787). Left out: the 5761
 * (1681: its APE, a management processor with locks of its own behind a second BAR), the 5764M (1684: of the 5784
 * class, its revision in the product-ID register, with a CPMU and the read DMA's FIFO fixes), and the 5717, the
 * 57765 and later, the 5906, the 5714/5780 and the 5700 to 5704. No emulator models any of them: this file has
 * been compiled, never run.
 *
 * The chip reads and writes memory itself, through rings of descriptors in the host's memory: the standard receive
 * ring (empty buffers given to it, each with an index of ours; 512 entries, the first few used), the receive return
 * ring (the frames it has put in those buffers: their length, flags and our index) and the send ring (frames to
 * send). Where the host has got to in each it is told through a mailbox register (the standard ring's producer,
 * the return ring's consumer, the send ring's producer); where it has got to it writes into a status block in the
 * host's memory, with an "updated" flag, before it interrupts. The send and return rings' control blocks are in
 * its own memory, written through the 32 KB window at register 8000h; other words of its memory are reached
 * through PCI configuration space (7Ch, 84h).
 *
 * Its bootcode (in its NVRAM, run by the chip's own processor) sets it up after every reset: a magic number left at
 * B50h of its memory before the reset comes back complemented when the bootcode is done. It also leaves the MAC
 * address in a mailbox at C14h, marked "HK". A board with ASF (remote management firmware) has that paused before
 * a reset, told the driver's state around it, and given a heartbeat every few seconds while GLOS runs.
 *
 * Written from FreeBSD's bge(4) (sys/dev/bge/if_bge.c and if_bgereg.h, BSD licence: Bill Paul's driver) as the
 * behaviour reference: the registers and their bits, and the order of its reset and start on the 5705-plus path
 * (bge_reset, bge_chipinit, bge_blockinit, bge_init_locked, bge_stop). The copper PHY inside (MII address 1),
 * reached through MI_COMM, is autonegotiated, its result read from IEEE 802.3's registers. */
#include <string.h>

#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "nic.h"
#include "pci.h"
#include "timer.h"
#include "vm.h"

/* PCI configuration space */
#define CFG_CMD        0x04
#define CFG_CACHESZ    0x0C
#define CFG_MISC_CTL   0x68             /* misc. host control: swapping, the interrupt mask; the chip ID in 31:16 */
#define CFG_DMA_RW     0x6C
#define CFG_PCISTATE   0x70
#define CFG_REG_BASE   0x78             /* a register written through configuration space (the 5705's reset) */
#define CFG_MEMWIN_BASE 0x7C
#define CFG_REG_DATA   0x80
#define CFG_MEMWIN_DATA 0x84
#define CFG_PRODID     0xBC             /* the ASIC revision, where MISC_CTL's says Fh */

/* Registers (BAR0, memory, 64 KB; the first 256 bytes a copy of configuration space) */
#define PCI_MISC_CTL   0x0068
#define PCI_STATE      0x0070
#define MEMWIN_BASE    0x007C
#define MBX_IRQ0       0x0204           /* (the low halves of the 64-bit mailboxes) */
#define MBX_RX_STD     0x026C
#define MBX_RX_CONS0   0x0284
#define MBX_TX_PROD0   0x0304
#define MBX_TX_NIC0    0x0384
#define MAC_MODE       0x0400
#define MAC_STS        0x0404
#define MAC_EVT        0x0408
#define MAC_ADDR1_LO   0x0410
#define MAC_ADDR1_HI   0x0414
#define TX_BACKOFF     0x0438
#define RX_MTU         0x043C
#define MI_COMM        0x044C
#define MI_STS         0x0450
#define MI_MODE        0x0454
#define TX_MODE        0x045C
#define TX_LENGTHS     0x0464
#define RX_MODE        0x0468
#define MAR0           0x0470
#define RX_RULES_CFG   0x0500
#define RX_FRAME_LOWAT 0x0504
#define SDI_MODE       0x0C00
#define SDI_STATS_CTL  0x0C08
#define SDI_STATS_MASK 0x0C0C
#define SDC_MODE       0x1000
#define SRS_MODE       0x1400
#define SBDI_MODE      0x1800
#define SBDC_MODE      0x1C00
#define RXLP_MODE      0x2000
#define RXLP_CFG       0x2010
#define RXLP_STATS_CTL 0x2014
#define RXLP_STATS_MASK 0x2018
#define RXLP_OUT_OF_BDS 0x224C          /* frames lost for want of a buffer (cleared as it is read) */
#define RDBDI_MODE     0x2400
#define STD_RCB        0x2450           /* the standard ring's control block: address high, low, size, NIC address */
#define RDC_MODE       0x2800
#define RBDI_MODE      0x2C00
#define RBDI_STD_THRESH 0x2C18
#define RBDC_MODE      0x3000
#define HCC_MODE       0x3C00           /* host coalescing: the status block's updates and the interrupts */
#define HCC_RX_TICKS   0x3C08
#define HCC_TX_TICKS   0x3C0C
#define HCC_RX_BDS     0x3C10
#define HCC_TX_BDS     0x3C14
#define HCC_RX_BDS_INT 0x3C20
#define HCC_TX_BDS_INT 0x3C24
#define HCC_SBLK_HI    0x3C38
#define HCC_SBLK_LO    0x3C3C
#define MARB_MODE      0x4000
#define BMAN_MODE      0x4400
#define BMAN_RDMA_LOWAT 0x4410
#define BMAN_MACRX_LOWAT 0x4414
#define BMAN_HIWAT     0x4418
#define BMAN_DESC_LOWAT 0x4434
#define BMAN_DESC_HIWAT 0x4438
#define RDMA_MODE      0x4800
#define WDMA_MODE      0x4C00
#define FTQ_RESET      0x5C00
#define MODE_CTL       0x6800
#define MISC_CFG       0x6804
#define MISC_LOCAL_CTL 0x6808
#define RX_CPU_EVENT   0x6810
#define EE_ADDR        0x6838
#define EE_DATA        0x683C
#define FASTBOOT_PC    0x6894
#define NVRAM_SWARB    0x7020
#define PCIE_FIFO      0x7C00           /* (PCIe) bit 25: the data FIFO's protection */
#define PCIE_TL        0x7E2C           /* (PCIe) 60h: PCIe 1.0 mode, set to 20h before the reset */
#define MEMWIN         0x8000           /* the chip's memory from MEMWIN_BASE's address, 32 KB */

/* The chip's memory */
#define NIC_SEND_RCB   0x0100
#define NIC_RET_RCB    0x0200
#define NIC_STATS      0x0300           /* to 0AFFh */
#define NIC_STATUS     0x0B00           /* to 0B4Fh */
#define SRAM_FW_MB     0x0B50           /* the bootcode's handshake */
#define SRAM_DATA_SIG  0x0B54
#define SRAM_DATA_CFG  0x0B58
#define SRAM_FW_CMD    0x0B78
#define SRAM_FW_CMD_LEN 0x0B7C
#define SRAM_FW_CMD_DATA 0x0B80
#define SRAM_DRV_STATE 0x0C04
#define SRAM_MAC_HI    0x0C14
#define SRAM_MAC_LO    0x0C18
#define NIC_SEND_RING  0x4000           /* the send ring's copy in the chip */
#define NIC_STD_RING   0x6000

#define FW_MB_MAGIC    0x4B657654u      /* "KevT" */
#define DATA_SIG_MAGIC 0x4B657654u
#define HWCFG_ASF      0x00000080u
#define DRV_START      0x00000001u
#define DRV_START_DONE 0x80000001u
#define DRV_UNLOAD     0x00000002u
#define DRV_UNLOAD_DONE 0x80000002u
#define FW_CMD_PAUSE   0x00000002u
#define FW_CMD_ALIVE   0x00000001u
#define RX_CPU_DRV_EVENT 0x00004000u

#define MISC_CLEAR_INTA 0x01u
#define MISC_MASK_INTR 0x02u
#define MISC_WORDSWAP  0x08u
#define MISC_PCISTATE_RW 0x10u
#define MISC_INDIRECT  0x80u
#define PCISTATE_NOT_INTA 0x02u         /* (believed: set while the chip's INTA# is not asserted) */
#define PCISTATE_PCI   0x04u            /* 1 conventional PCI, 0 PCI-X */
#define PCISTATE_ROM   0x60u            /* the expansion ROM and its retries enabled */

#define MODE_SWAP      0x00000034u      /* words of non-frame data swapped; frame data's bytes and words */
#define MODE_STACKUP   0x00010000u      /* a driver is running (for the firmware) */
#define MODE_HOST_SEND 0x00020000u      /* the send ring in host memory */
#define MODE_NO_PHDR   0x00100000u
#define MODE_MAC_ATTN  0x04000000u

#define MISCCFG_RESET  0x00000001u      /* the core's clocks reset: the whole chip */
#define MISCCFG_66MHZ  0x00000082u      /* the timer's prescaler */
#define MISCCFG_GPHY_PD 0x04000000u     /* the PHY kept powered through the reset */
#define MLC_INTR_ONATTN 0x00000008u
#define MLC_AUTO_EEPROM 0x01000000u
#define SWARB_SET1     0x00000002u
#define SWARB_GNT1     0x00000200u
#define EEADDR_DONE    0x40000000u
#define EEADDR_RESET   0x20000000u
#define EE_HALFCLK     (0x60u << 16)
#define EE_READ        (EE_HALFCLK | 0x02000000u | 0x80000000u | EEADDR_DONE)

#define MACMODE_HALF   0x00000002u
#define MACMODE_PORT   0x0000000Cu
#define PORT_MII       0x00000004u
#define PORT_GMII      0x00000008u
#define MACMODE_START  0x00E0D800u      /* DMA both ways, the statistics cleared and on, frame headers' DMA */
#define MACSTAT_LINK_CHANGED 0x00001000u
#define MACSTAT_ACK    0x00401018u      /* the link's, configuration's, sync's and MI's changes acknowledged */
#define EVT_LINK_CHANGED 0x00001000u
#define TXMODE_ENABLE  0x00000002u
#define TXMODE_LOCKUP_FIX 0x00000100u
#define RXMODE_ENABLE  0x00000002u
#define RXMODE_PROMISC 0x00000100u
#define RXMODE_KEEP_VLAN 0x00000400u
#define RXMODE_IPV6    0x01000000u

#define MODE_ENABLE    0x00000002u      /* every state machine's "mode" register: bit 1 */
#define MODE_ATTN      0x00000004u
#define ALL_ATTNS      0x000003FCu
#define BMAN_LOMBUF_ATTN 0x00000010u
#define HCC_32BYTE     0x00000100u      /* a status block of 32 bytes */
#define WDMA_TAG_FIX   0x20000000u
#define RDMA_LONG_BURST 0x00030000u
#define SDI_STATS_ON   0x00000003u
#define RCB_DISABLED   0x00000002u

#define MI_BUSY        0x20000000u
#define MI_READFAIL    0x10000000u
#define MI_READ        0x08000000u
#define MI_WRITE       0x04000000u
#define MI_PHY         (1u << 21)       /* the PHY at address 1 */
#define MIMODE_BASE    0x000C0000u
#define MIMODE_AUTOPOLL 0x00000010u
#define MISTS_LINK     0x00000001u

/* The PHY's registers (IEEE 802.3 clause 22) */
#define MII_BMCR       0
#define MII_BMSR       1
#define MII_ANAR       4
#define MII_ANLPAR     5
#define MII_GTCR       9                /* 1000BASE-T control: what we advertise */
#define MII_GTSR       10               /* ... and status: what the partner does */
#define MII_EXTSR      15
#define BMCR_RESTART   0x1200u          /* autonegotiation on, and begun again (power-down and isolate off) */
#define BMSR_LINK      0x0004u
#define BMSR_EXTSTAT   0x0100u
#define EXTSR_1000FD   0x2000u
#define EXTSR_1000HD   0x1000u

/* ASIC revisions (the chip ID's top bits) */
#define ASIC_5705      0x3u
#define ASIC_5750      0x4u
#define ASIC_5752      0x6u
#define ASIC_5755      0xAu
#define ASIC_5787      0xBu             /* (and the 5754) */
#define CHIP_5705_A0   0x3000u
#define CHIP_5750_A0   0x4000u

#define STD_N          512              /* the standard and return rings' sizes on these chips; the send ring's */
#define RET_N          512
#define SEND_N         512
#define RX_N           64               /* buffers given at once (128 KB) */
#define TX_N           32               /* frames being sent at once (64 KB) */
#define BUF            2048u
#define RX_OFF         2u               /* (the reference's ETHER_ALIGN: a frame 2 bytes into its buffer) */
#define RX_LEN         (BUF - RX_OFF)
#define STD_OFF        0x0000u          /* the rings and the status block in one block of 11 pages */
#define RET_OFF        0x4000u
#define SEND_OFF       0x8000u
#define SB_OFF         0xA000u
#define RING_PAGES     11u
#define TIMEOUT        100000u          /* the reference's polls: 100000 times 10 microseconds */

#define RXBD_END       0x0004u
#define RXBD_JUMBO     0x0020u
#define RXBD_ERROR     0x0400u
#define TXBD_END       0x0004u
#define SB_UPDATED     0x00000001u
#define SB_LINK_CHANGED 0x00000002u

/* A receive descriptor, as given (the standard ring) and as returned (the return ring): 32 bytes, laid out for the
   swapping MODE_SWAP sets (the address's high word first). */
struct rx_bd {
    volatile u32 addr_hi, addr_lo;
    volatile u16 len, idx;
    volatile u16 flags, type;
    volatile u16 tcp_csum, ip_csum;
    volatile u16 vlan, error;
    volatile u32 rsvd, opaque;
};

struct tx_bd {
    volatile u32 addr_hi, addr_lo;
    volatile u16 flags, len;
    volatile u16 vlan, mss;
};

/* The status block's first 20 bytes (32 written): ring 0's return producer and send consumer. */
struct sblk {
    volatile u32 status, tag;
    volatile u16 jumbo_cons, std_cons, mini_cons, rsvd;
    volatile u16 rx_prod, tx_cons;
};

static struct nic bge;
static struct pci_dev *pd;
static volatile u8 *regs;
static struct rx_bd *std, *ret;
static struct tx_bd *txr;
static struct sblk *sb;
static u8 *rxbuf, *txbuf, *rings;
static u32 ring_phys, rxbuf_phys, txbuf_phys;
static u32 chipid, asic;
static int pcie, pcix, plus5755, autopoll, asf, asf_new, have_gt;
static u32 pcie_cap, pcix_cap, mps, mi_mode;
static u32 std_prod, rx_cons, tx_prod, tx_done;
static int link_up = -1, link_speed, link_full;
static u32 next_tick, asf_count, fw_seen;
static int handshake_ok;

static u32 rd(u32 r) { return *(volatile u32 *)(regs + r); }
static void wr(u32 r, u32 v) { *(volatile u32 *)(regs + r) = v; }
static u32 cfg_rd(u32 r) { return pci_read32(pd->bus, pd->dev, pd->fn, r); }
static void cfg_wr(u32 r, u32 v) { pci_write32(pd->bus, pd->dev, pd->fn, r, v); }

static void delay(u32 n)                        /* about n microseconds: an ISA cycle each */
{
    while (n--)
        outb(0x80, 0);
}

/* A word of the chip's memory through configuration space's window (its base set, the word read or written, the
   base back at 0: the reference's bge_readmem_ind and bge_writemem_ind). */
static u32 mem_rd(u32 a)
{
    u32 v;
    cfg_wr(CFG_MEMWIN_BASE, a);
    v = cfg_rd(CFG_MEMWIN_DATA);
    cfg_wr(CFG_MEMWIN_BASE, 0);
    return v;
}

static void mem_wr(u32 a, u32 v)
{
    cfg_wr(CFG_MEMWIN_BASE, a);
    cfg_wr(CFG_MEMWIN_DATA, v);
    cfg_wr(CFG_MEMWIN_BASE, 0);
}

/* A register's bits polled for a value: 0, or -1 after the reference's second. */
static int wait_for(u32 r, u32 mask, u32 want)
{
    u32 i;
    for (i = 0; i < TIMEOUT; i++) {
        delay(10);
        if ((rd(r) & mask) == want)
            return 0;
    }
    return -1;
}

/* A capability in the function's list (10h PCI Express, 07h PCI-X): its offset, or 0. */
static u32 cap_find(u32 id)
{
    u32 p, v, n;
    if (!((cfg_rd(CFG_CMD) >> 16) & 0x10))
        return 0;
    p = cfg_rd(0x34) & 0xFC;
    for (n = 0; p && n < 48; n++) {
        v = cfg_rd(p);
        if ((v & 0xFF) == id)
            return p;
        p = (v >> 8) & 0xFC;
    }
    return 0;
}

/* ---- the firmware (ASF: bge_stop_fw, bge_sig_pre_reset, bge_sig_legacy, bge_sig_post_reset, bge_asf_driver_up) */

static void fw_pause(void)
{
    u32 i;
    if (!asf)
        return;
    mem_wr(SRAM_FW_CMD, FW_CMD_PAUSE);
    wr(RX_CPU_EVENT, rd(RX_CPU_EVENT) | RX_CPU_DRV_EVENT);
    for (i = 0; i < 100 && (rd(RX_CPU_EVENT) & RX_CPU_DRV_EVENT); i++)
        delay(10);
}

static void fw_before(int start)
{
    if (asf)
        mem_wr(SRAM_FW_MB, FW_MB_MAGIC);
    if (asf_new)
        mem_wr(SRAM_DRV_STATE, start ? DRV_START : DRV_UNLOAD);
}

static void fw_after(int start)
{
    if (asf)
        mem_wr(SRAM_DRV_STATE, start ? DRV_START : DRV_UNLOAD);
    if (asf_new)
        mem_wr(SRAM_DRV_STATE, start ? DRV_START_DONE : DRV_UNLOAD_DONE);
}

/* Once a second: the heartbeat every third (its time-out, 3 seconds, in the command's data). */
static void fw_alive(void)
{
    if (!asf)
        return;
    if (asf_count) {
        asf_count--;
        return;
    }
    asf_count = 2;
    mem_wr(SRAM_FW_CMD, FW_CMD_ALIVE);
    mem_wr(SRAM_FW_CMD_LEN, 4);
    mem_wr(SRAM_FW_CMD_DATA, 3);
    wr(RX_CPU_EVENT, rd(RX_CPU_EVENT) | RX_CPU_DRV_EVENT);
}

/* ---- reset and start */

/* The whole chip reset (bge_reset), and the bootcode waited for: it writes the magic number's complement back. */
static void chip_reset(void)
{
    u32 keep, cachesz, cmd, reset, i, v = 0;
    keep = rd(MAC_MODE) & (MACMODE_HALF | MACMODE_PORT);
    wr(NVRAM_SWARB, SWARB_SET1);                /* (the NVRAM's arbitration, so the bootcode isn't cut off in it) */
    for (i = 0; i < 8000 && !(rd(NVRAM_SWARB) & SWARB_GNT1); i++)
        delay(20);
    cachesz = cfg_rd(CFG_CACHESZ);
    cmd = cfg_rd(CFG_CMD);
    cfg_wr(CFG_MISC_CTL, MISC_INDIRECT | MISC_MASK_INTR | MISC_WORDSWAP | MISC_PCISTATE_RW);
    if (asic == ASIC_5752 || plus5755)          /* (no "fast boot": the bootcode runs in full) */
        wr(FASTBOOT_PC, 0);
    mem_wr(SRAM_FW_MB, FW_MB_MAGIC);
    reset = MISCCFG_RESET | MISCCFG_66MHZ | MISCCFG_GPHY_PD;
    if (pcie) {
        if (rd(PCIE_TL) == 0x60)
            wr(PCIE_TL, 0x20);
        if (chipid != CHIP_5750_A0) {           /* (no link training during the reset) */
            wr(MISC_CFG, 1u << 29);
            reset |= 1u << 29;
        }
    }
    /* The reset written as the reference does for each: the 5705's through configuration space's register window,
       a PCIe chip's directly, another 575x's through the memory window. */
    if (asic == ASIC_5705) {
        cfg_wr(CFG_REG_BASE, MISC_CFG);
        cfg_wr(CFG_REG_DATA, reset);
    } else if (pcie) {
        wr(MISC_CFG, reset);
    } else {
        mem_wr(MISC_CFG, reset);
    }
    delay(pcie ? 100000 : 1000);
    if (pcie) {
        if (chipid == CHIP_5750_A0) {
            delay(500000);
            cfg_wr(0xC4, cfg_rd(0xC4) | 1u << 15);
        }
        /* Device control: relaxed ordering and no-snoop off, reads of up to 4 KB asked; device status's error bits
           (the upper half) cleared by writing them. */
        v = cfg_rd(pcie_cap + 8) & 0xFFFF;
        v = (v & ~(0x0010u | 0x0800u | 0x7000u)) | 0x5000u;
        cfg_wr(pcie_cap + 8, v | 0x000F0000u);
    }
    cfg_wr(CFG_MISC_CTL, MISC_INDIRECT | MISC_MASK_INTR | MISC_WORDSWAP | MISC_PCISTATE_RW);
    cfg_wr(CFG_PCISTATE, PCISTATE_ROM);
    cfg_wr(CFG_CACHESZ, cachesz);
    cfg_wr(CFG_CMD, cmd);
    if (pcix)                                   /* (PCI-X: relaxed ordering off, the status block before the frames) */
        cfg_wr(pcix_cap, cfg_rd(pcix_cap) & ~(1u << 17));
    wr(MARB_MODE, MODE_ENABLE);
    wr(MODE_CTL, MODE_SWAP);
    wr(MAC_MODE, (rd(MAC_MODE) & ~(MACMODE_HALF | MACMODE_PORT)) | keep);
    delay(40);
    for (i = 0; i < TIMEOUT; i++) {
        delay(10);
        v = mem_rd(SRAM_FW_MB);
        if (v == ~FW_MB_MAGIC)
            break;
    }
    handshake_ok = i < TIMEOUT;
    fw_seen = v;
    if (pcie && chipid != CHIP_5750_A0)
        wr(PCIE_FIFO, rd(PCIE_FIFO) | 1u << 25);
}

/* Swapping, PCI and DMA (bge_chipinit). */
static void chip_init(void)
{
    u32 i, dma;
    cfg_wr(CFG_MISC_CTL, MISC_WORDSWAP | MISC_CLEAR_INTA | MISC_MASK_INTR | MISC_INDIRECT);
    cfg_wr(CFG_MEMWIN_BASE, 0);
    for (i = NIC_STATS; i < NIC_STATUS + 0x50; i += 4)     /* (the statistics and status blocks in its memory) */
        wr(MEMWIN + i, 0);
    dma = 6u << 24 | 7u << 28;                  /* (the PCI read and write commands) */
    if (pcie)
        dma |= (mps >= 256 ? 7u : 3u) << 19;
    else if (pcix)
        dma |= 3u << 16 | 3u << 19 | 0x0F;
    else {
        dma |= 7u << 16 | 7u << 19;             /* (the read and write watermarks) */
        if (asic != ASIC_5705 && asic != ASIC_5750)
            dma |= 0x0F;
    }
    cfg_wr(CFG_DMA_RW, dma);
    wr(MODE_CTL, MODE_SWAP | MODE_MAC_ATTN | MODE_HOST_SEND | MODE_NO_PHDR | (asf ? MODE_STACKUP : 0));
    cfg_wr(CFG_CMD, cfg_rd(CFG_CMD) & 0xFFFF & ~0x10u);    /* (memory write and invalidate off) */
    wr(MISC_CFG, MISCCFG_66MHZ);
}

/* Two words of the EEPROM through its automatic interface (bge_eeprom_getbyte, a word at a time): 0, or -1. */
static int ee_read(u32 addr, u32 *v)
{
    wr(MISC_LOCAL_CTL, rd(MISC_LOCAL_CTL) | MLC_AUTO_EEPROM);
    wr(EE_ADDR, EEADDR_RESET | EE_HALFCLK);
    delay(20);
    wr(EE_ADDR, EE_READ | (addr & 0xFFFC));
    if (wait_for(EE_ADDR, EEADDR_DONE, EEADDR_DONE) != 0)
        return -1;
    *v = rd(EE_DATA);
    return 0;
}

static int mac_ok(const u8 *m)
{
    return !(m[0] & 1) && (m[0] | m[1] | m[2] | m[3] | m[4] | m[5]);
}

/* The MAC address (bge_get_eaddr's order for these chips): the bootcode's mailbox; else the EEPROM's, at 7Eh;
   else the address register the bootcode set. Where it came from, or 0. */
static const char *mac_find(u8 *m)
{
    u32 hi, lo;
    hi = mem_rd(SRAM_MAC_HI);
    if ((hi >> 16) == 0x484B) {                 /* "HK" */
        lo = mem_rd(SRAM_MAC_LO);
        m[0] = (u8)(hi >> 8), m[1] = (u8)hi;
        m[2] = (u8)(lo >> 24), m[3] = (u8)(lo >> 16), m[4] = (u8)(lo >> 8), m[5] = (u8)lo;
        if (mac_ok(m))
            return "sram";
    }
    if (ee_read(0x7C, &hi) == 0 && ee_read(0x80, &lo) == 0) {
        m[0] = (u8)(hi >> 16), m[1] = (u8)(hi >> 24);
        m[2] = (u8)lo, m[3] = (u8)(lo >> 8), m[4] = (u8)(lo >> 16), m[5] = (u8)(lo >> 24);
        if (mac_ok(m))
            return "eeprom";
    }
    hi = rd(MAC_ADDR1_LO), lo = rd(MAC_ADDR1_HI);
    m[0] = (u8)(hi >> 8), m[1] = (u8)hi;
    m[2] = (u8)(lo >> 24), m[3] = (u8)(lo >> 16), m[4] = (u8)(lo >> 8), m[5] = (u8)lo;
    return mac_ok(m) ? "register" : 0;
}

/* The rings, the buffer manager and the state machines (bge_blockinit, its 5705-plus path): 0, or -1 with what
   didn't start. */
static int block_init(const char **why)
{
    u32 i, n, rcb;
    wr(MEMWIN_BASE, 0);
    wr(BMAN_RDMA_LOWAT, 0);                     /* (the 5705-plus chips' own buffer pool: its watermarks only) */
    wr(BMAN_MACRX_LOWAT, 0x10);
    wr(BMAN_HIWAT, 0x60);
    wr(BMAN_DESC_LOWAT, 5);
    wr(BMAN_DESC_HIWAT, 10);
    wr(BMAN_MODE, MODE_ENABLE | BMAN_LOMBUF_ATTN);
    if (wait_for(BMAN_MODE, MODE_ENABLE, MODE_ENABLE) != 0) {
        *why = "buffer-manager";
        return -1;
    }
    wr(FTQ_RESET, 0xFFFFFFFFu);                 /* (the flow-through queues reset) */
    wr(FTQ_RESET, 0);
    if (wait_for(FTQ_RESET, 0xFFFFFFFFu, 0) != 0) {
        *why = "queues";
        return -1;
    }
    /* The standard receive ring: 512 entries (bits 31:16), enabled; its copy in the chip at 6000h. No jumbo or
       mini rings on these chips. */
    wr(STD_RCB, 0);
    wr(STD_RCB + 4, ring_phys + STD_OFF);
    wr(STD_RCB + 8, STD_N << 16);
    wr(STD_RCB + 12, NIC_STD_RING);
    wr(MBX_RX_STD, 0);
    wr(RBDI_STD_THRESH, 8);                     /* (buffers fetched 8 at a time) */
    /* The send ring's control block (one on these chips), disabled, then set: the host's ring, 512 entries. */
    rcb = MEMWIN + NIC_SEND_RCB;
    wr(rcb + 8, RCB_DISABLED);
    wr(rcb + 12, 0);
    wr(rcb, 0);
    wr(rcb + 4, ring_phys + SEND_OFF);
    wr(rcb + 12, NIC_SEND_RING);
    wr(rcb + 8, SEND_N << 16);
    /* The return rings' (the 5755's four, the others' one) disabled, then the first set: 512 entries. */
    n = asic == ASIC_5755 ? 4 : 1;
    for (i = 0; i < n; i++) {
        rcb = MEMWIN + NIC_RET_RCB + i * 16;
        wr(rcb, 0);
        wr(rcb + 4, 0);
        wr(rcb + 8, RCB_DISABLED);
        wr(rcb + 12, 0);
        wr(MBX_RX_CONS0 + i * 8, 0);
    }
    rcb = MEMWIN + NIC_RET_RCB;
    wr(rcb, 0);
    wr(rcb + 4, ring_phys + RET_OFF);
    wr(rcb + 12, 0);
    wr(rcb + 8, RET_N << 16);
    wr(TX_BACKOFF, (u32)(bge.mac[0] + bge.mac[1] + bge.mac[2] + bge.mac[3] + bge.mac[4] + bge.mac[5]) & 0x3FF);
    wr(TX_LENGTHS, 0x2620);                     /* (the gap between frames, slot time) */
    wr(RX_RULES_CFG, 0x08);                     /* (frames no rule matches: ring 0) */
    wr(RXLP_CFG, 0x181);
    wr(RXLP_STATS_MASK, 0x007FFFFF);
    wr(RXLP_STATS_CTL, 1);
    wr(HCC_MODE, 0);
    if (wait_for(HCC_MODE, MODE_ENABLE, 0) != 0) {
        *why = "coalescing";
        return -1;
    }
    /* Interrupts after 150 microseconds or 10 descriptors, 1 while they are masked (the reference's defaults). */
    wr(HCC_RX_TICKS, 150);
    wr(HCC_TX_TICKS, 150);
    wr(HCC_RX_BDS, 10);
    wr(HCC_TX_BDS, 10);
    wr(HCC_RX_BDS_INT, 1);
    wr(HCC_TX_BDS_INT, 1);
    wr(HCC_SBLK_HI, 0);
    wr(HCC_SBLK_LO, ring_phys + SB_OFF);
    memset((void *)sb, 0, 32);
    wr(HCC_MODE, HCC_32BYTE | MODE_ENABLE);
    wr(RBDC_MODE, MODE_ENABLE | MODE_ATTN);
    wr(RXLP_MODE, MODE_ENABLE);
    wr(MAC_MODE, MACMODE_START | PORT_MII);
    delay(40);
    wr(MISC_LOCAL_CTL, rd(MISC_LOCAL_CTL) | MLC_INTR_ONATTN);
    wr(WDMA_MODE, MODE_ENABLE | ALL_ATTNS | (plus5755 ? WDMA_TAG_FIX : 0));
    delay(40);
    wr(RDMA_MODE, MODE_ENABLE | ALL_ATTNS | (pcie ? RDMA_LONG_BURST : 0));
    delay(40);
    wr(RDC_MODE, MODE_ENABLE);
    wr(RBDI_MODE, MODE_ENABLE);
    wr(RDBDI_MODE, MODE_ENABLE);
    wr(SBDC_MODE, MODE_ENABLE);
    wr(SDC_MODE, MODE_ENABLE);
    wr(SDI_MODE, MODE_ENABLE);
    wr(SBDI_MODE, MODE_ENABLE);
    wr(SRS_MODE, MODE_ENABLE);
    wr(SDI_STATS_MASK, 0x007FFFFF);
    wr(SDI_STATS_CTL, SDI_STATS_ON);
    wr(MAC_STS, MACSTAT_ACK);
    wr(MI_STS, 0);
    if (autopoll) {                             /* (the 5705: the MAC polls the PHY's link itself) */
        wr(MI_MODE, mi_mode);
        delay(80);
    }
    wr(MAC_STS, MACSTAT_ACK);
    wr(MAC_EVT, rd(MAC_EVT) | EVT_LINK_CHANGED);
    return 0;
}

/* A buffer given to the chip at the standard ring's next entry. */
static void rx_post(u32 b)
{
    struct rx_bd *d = &std[std_prod % STD_N];
    d->addr_hi = 0;
    d->addr_lo = rxbuf_phys + b * BUF + RX_OFF;
    d->len = (u16)RX_LEN;
    d->idx = (u16)b;
    d->flags = RXBD_END;
    d->type = 0, d->vlan = 0, d->error = 0;
    std_prod++;
}

/* ---- the PHY (bge_miibus_readreg, bge_miibus_writereg: the 5705's autopolling off around each access) */

static int mii_rd(u32 reg)
{
    u32 i, v = 0;
    if (autopoll) {
        wr(MI_MODE, mi_mode & ~MIMODE_AUTOPOLL);
        delay(80);
    }
    wr(MI_COMM, MI_READ | MI_BUSY | MI_PHY | (reg & 0x1F) << 16);
    for (i = 0; i < 5000; i++) {
        delay(10);
        v = rd(MI_COMM);
        if (!(v & MI_BUSY)) {
            delay(5);
            v = rd(MI_COMM);
            break;
        }
    }
    if (autopoll) {
        wr(MI_MODE, mi_mode);
        delay(80);
    }
    return i == 5000 || (v & MI_READFAIL) ? -1 : (int)(v & 0xFFFF);
}

static void mii_wr(u32 reg, u32 val)
{
    u32 i;
    if (autopoll) {
        wr(MI_MODE, mi_mode & ~MIMODE_AUTOPOLL);
        delay(80);
    }
    wr(MI_COMM, MI_WRITE | MI_BUSY | MI_PHY | (reg & 0x1F) << 16 | (val & 0xFFFF));
    for (i = 0; i < 5000; i++) {
        delay(10);
        if (!(rd(MI_COMM) & MI_BUSY)) {
            delay(5);
            (void)rd(MI_COMM);
            break;
        }
    }
    if (autopoll) {
        wr(MI_MODE, mi_mode);
        delay(80);
    }
}

/* Every ability the PHY has advertised (not pause: the MAC's flow control stays off) and autonegotiation begun
   again (mii_phy_auto's way; the PHY not reset, see below). */
static void phy_start(void)
{
    int bmsr = mii_rd(MII_BMSR), ext;
    u32 gt = 0;
    have_gt = 0;
    if (bmsr <= 0 || bmsr == 0xFFFF) {
        kprintf("GLOS-NET %s phy=none bmsr=%x\n", bge.name, (u32)bmsr);
        return;
    }
    if ((bmsr & BMSR_EXTSTAT) && (ext = mii_rd(MII_EXTSR)) >= 0) {
        if (ext & EXTSR_1000FD)
            gt |= 0x0200;
        if (ext & EXTSR_1000HD)
            gt |= 0x0100;
        have_gt = gt != 0;
    }
    mii_wr(MII_ANAR, ((u32)bmsr & 0xF800) >> 6 | 0x0001);
    if (have_gt)
        mii_wr(MII_GTCR, gt);
    mii_wr(MII_BMCR, BMCR_RESTART);
}

/* What autonegotiation settled on: 1000 if both sides advertise it, else the best ability both have; a partner
   that doesn't negotiate (parallel detection) is half duplex. */
static void phy_result(int *speed, int *full)
{
    int gtcr, gtsr, anar, lpar, c;
    if (have_gt && (gtcr = mii_rd(MII_GTCR)) >= 0 && (gtsr = mii_rd(MII_GTSR)) >= 0) {
        if ((gtcr & 0x0200) && (gtsr & 0x0800)) {
            *speed = 1000, *full = 1;
            return;
        }
        if ((gtcr & 0x0100) && (gtsr & 0x0400)) {
            *speed = 1000, *full = 0;
            return;
        }
    }
    anar = mii_rd(MII_ANAR), lpar = mii_rd(MII_ANLPAR);
    if (anar < 0 || lpar < 0)
        anar = lpar = 0;
    c = anar & lpar;
    *full = (c & 0x0100) || (!(c & 0x0380) && (c & 0x0040));
    if (c & 0x0380)
        *speed = 100;
    else if (c & 0x0060)
        *speed = 10;
    else
        *speed = (lpar & 0x0380) ? 100 : 10, *full = 0;
}

/* The PHY's link read (bge_miibus_statchg): up, the MAC's port set to match (GMII at 1000, MII below; half
   duplex), and said when it changes. */
static void link_phy(void)
{
    int bmsr, up, speed = 0, full = 0;
    u32 m;
    (void)mii_rd(MII_BMSR);
    bmsr = mii_rd(MII_BMSR);                    /* (read twice: its link bit holds a drop until it is read) */
    up = bmsr >= 0 && (bmsr & BMSR_LINK);
    if (up) {
        phy_result(&speed, &full);
        m = rd(MAC_MODE) & ~(MACMODE_HALF | MACMODE_PORT);
        m |= speed == 1000 ? PORT_GMII : PORT_MII;
        if (!full)
            m |= MACMODE_HALF;
        wr(MAC_MODE, m);
        delay(40);
    }
    if (up != link_up || speed != link_speed || full != link_full) {
        link_up = up, link_speed = speed, link_full = full;
        bge.speed = (u16)(up ? speed : 0), bge.duplex = (u8)(up ? (full ? 2 : 1) : 0);
        bge.link = (u8)(up ? NIC_LINK_UP : NIC_LINK_DOWN);
        kprintf("GLOS-NET %s link=%s speed=%u %s\n", bge.name, up ? "up" : "down", (u32)speed, full ? "full" : "half");
    }
}

/* The 5705's autopolling given up, the PHY read as the other chips' is: its MI status had no link though its PHY
   had one (the nc6000's 5705M, 2026-12-04 and -07). Each service then found the two apart and read the PHY again,
   the autopolling turned off and on around each access (mii_rd), and each turn raised the MAC's attention once
   more: IRQ 11 at ~840/s, every one bge's (glos irq), the net thread on 90% of the CPU and receiving at 0.5 KB/s. */
static void autopoll_off(void)
{
    autopoll = 0;
    mi_mode &= ~MIMODE_AUTOPOLL;
    wr(MI_MODE, mi_mode);
    delay(80);
    wr(MAC_STS, MACSTAT_ACK);
    kprintf("GLOS-NET bge autopoll=off why=mi-status-stale\n");
}

/* The link looked at (bge_link_upd, bge_tick): the 5705 by its autopolled MI status, the PHY read when that
   changes; the others' PHY read on a link event, and once a second while the link is down (left alone while up). */
static void link_check(int event)
{
    if (autopoll) {
        /* (and the PHY read once a second while the link is down: the nc6000's 5705M, 2026-12-04, never set MI_STS's
           link bit with autopolling on, though its PHY had the link: BMSR 796d, the partner's 100 full) */
        if ((int)(rd(MI_STS) & MISTS_LINK) != link_up || (!event && link_up != 1))
            link_phy();
        if (autopoll && link_up == 1 && !(rd(MI_STS) & MISTS_LINK))
            autopoll_off();
    } else if (event || link_up != 1) {
        link_phy();
    }
    wr(MAC_STS, MACSTAT_ACK);
}

/* The card reset and set going (bge_init_locked's order): 0, or -1 with why not. */
static int start(const char **why, const char **mac_from)
{
    u32 i, v;
    memset(rings, 0, RING_PAGES * 4096);        /* (the rings and the status block empty) */
    fw_pause();
    fw_before(1);
    chip_reset();
    fw_after(1);
    chip_init();
    if (!(*mac_from = mac_find(bge.mac))) {
        *why = "no-mac-address";
        return -1;
    }
    if (block_init(why) != 0)
        return -1;
    wr(RX_MTU, ETH_MAX + 4 + 4);                /* (with a VLAN tag and the CRC) */
    wr(MAC_ADDR1_LO, (u32)bge.mac[0] << 8 | bge.mac[1]);
    wr(MAC_ADDR1_HI, (u32)bge.mac[2] << 24 | (u32)bge.mac[3] << 16 | (u32)bge.mac[4] << 8 | bge.mac[5]);
    wr(RX_MODE, (rd(RX_MODE) & ~RXMODE_PROMISC) | RXMODE_KEEP_VLAN);   /* (a VLAN's tag left in its frame) */
    for (i = 0; i < 4; i++)                     /* (every multicast group: mDNS's is one) */
        wr(MAR0 + i * 4, 0xFFFFFFFFu);
    std_prod = 0;
    for (i = 0; i < RX_N; i++)
        rx_post(i);
    wr(MBX_RX_STD, std_prod % STD_N);
    if (chipid == CHIP_5705_A0) {               /* (the 5705 A0: the ring's first entry seen read) */
        for (i = 0; i < 10; i++) {
            delay(20);
            if (mem_rd(NIC_STD_RING + 8) == RX_LEN)
                break;
        }
        if (i == 10)
            kprintf("GLOS-NET %s warn=5705-a0-ring-not-loaded\n", bge.name);
    }
    rx_cons = 0;
    tx_prod = tx_done = 0;
    wr(MBX_TX_PROD0, 0);
    wr(MBX_TX_NIC0, 0);
    v = rd(TX_MODE);
    if (plus5755)
        v |= TXMODE_LOCKUP_FIX;
    wr(TX_MODE, v | TXMODE_ENABLE);
    delay(100);
    v = rd(RX_MODE);
    if (plus5755)
        v |= RXMODE_IPV6;
    wr(RX_MODE, v | RXMODE_ENABLE);
    delay(10);
    wr(RX_FRAME_LOWAT, 2);
    (void)rd(RXLP_OUT_OF_BDS);                  /* (the count cleared) */
    wr(MODE_CTL, rd(MODE_CTL) | MODE_STACKUP);  /* (the firmware told a driver runs) */
    wr(PCI_MISC_CTL, (rd(PCI_MISC_CTL) | MISC_CLEAR_INTA) & ~MISC_MASK_INTR);
    wr(MBX_IRQ0, 0);
    /* The PHY isn't reset (the reference's brgphy then applies DSP fixes this file doesn't have): its advertisement
       is written and autonegotiation begun again. */
    phy_start();
    next_tick = timer_ticks() + 1024;
    return 0;
}

/* A state machine's enable bit cleared, and seen clear (bge_stop_block; a tenth of a second at most). */
static void stop_block(u32 r, u32 bit)
{
    u32 i;
    wr(r, rd(r) & ~bit);
    for (i = 0; i < 1000 && (rd(r) & bit); i++)
        delay(100);
}

/* At leave (bge_stop): interrupts masked, the receive and transmit machines stopped, the chip reset; the bootcode
   sets it up again for whoever comes next. */
static void bge_stop(struct nic *c)
{
    (void)c;
    wr(PCI_MISC_CTL, rd(PCI_MISC_CTL) | MISC_MASK_INTR);
    wr(MBX_IRQ0, 1);
    fw_pause();
    fw_before(0);
    stop_block(RX_MODE, RXMODE_ENABLE);
    stop_block(RBDI_MODE, MODE_ENABLE);
    stop_block(RXLP_MODE, MODE_ENABLE);
    stop_block(RDBDI_MODE, MODE_ENABLE);
    stop_block(RDC_MODE, MODE_ENABLE);
    stop_block(RBDC_MODE, MODE_ENABLE);
    stop_block(SRS_MODE, MODE_ENABLE);
    stop_block(SBDI_MODE, MODE_ENABLE);
    stop_block(SDI_MODE, MODE_ENABLE);
    stop_block(RDMA_MODE, MODE_ENABLE);
    stop_block(SDC_MODE, MODE_ENABLE);
    stop_block(SBDC_MODE, MODE_ENABLE);
    stop_block(HCC_MODE, MODE_ENABLE);
    stop_block(WDMA_MODE, MODE_ENABLE);
    wr(FTQ_RESET, 0xFFFFFFFFu);
    wr(FTQ_RESET, 0);
    chip_reset();
    fw_after(0);
    if (asf)
        wr(MODE_CTL, rd(MODE_CTL) | MODE_STACKUP);
    else
        wr(MODE_CTL, rd(MODE_CTL) & ~MODE_STACKUP);
}

/* Its interrupts off in the IRQ handler: any write to the interrupt mailbox lowers INTA#, a non-zero one keeps it
   from asking again until 0 is written (irq_on). It asked if its status block was updated or its INTA# is low. */
static u8 irq_masked;                   /* (its interrupt mailbox written 1: off until bge_irq_on) */

/* (D4, nic.h: 1 if it was asking) Asking only if its interrupt was on at entry and its status block was updated or
   its INTA# is low: once masked, an update waits for the service, and another device's interrupts on the shared
   line would have found it again and again, each taken for bge's (rtl8139.c's and e100.c's lesson). The mailbox's
   1 also lets INTA# go: nothing else of its to clear. */
static int bge_irq_off(struct nic *c)
{
    u32 st = sb->status, ps = rd(PCI_STATE);
    int was_on = !irq_masked;
    (void)c;
    wr(MBX_IRQ0, 1);
    irq_masked = 1;
    if (was_on && ps != 0xFFFFFFFFu && ((st & SB_UPDATED) || !(ps & PCISTATE_NOT_INTA))) {
        vm_irq_mine(bge.irq);
        return 1;
    }
    return 0;
}

static void bge_irq_on(struct nic *c)
{
    (void)c;
    irq_masked = 0;
    wr(MBX_IRQ0, 0);
}

/* The send ring's entries the chip has finished with, up to its consumer index. */
static void tx_eof(u32 cons)
{
    while (tx_done != tx_prod && tx_done % SEND_N != cons)
        tx_done++;
}

static int bge_send(struct nic *c, const void *frame, u32 len)
{
    u32 n = len < 60 ? 60 : len, slot;
    struct tx_bd *d;
    u8 *b;
    (void)c;
    if (len > ETH_MAX)
        return -1;
    if (tx_prod - tx_done >= TX_N) {
        tx_eof(sb->tx_cons);
        if (tx_prod - tx_done >= TX_N)          /* (every buffer still being sent) */
            return -1;
    }
    slot = tx_prod % TX_N;
    b = txbuf + slot * BUF;
    memcpy(b, frame, len);
    if (n > len)                                /* (a short frame padded with zeros) */
        memset(b + len, 0, n - len);
    d = &txr[tx_prod % SEND_N];
    d->addr_hi = 0;
    d->addr_lo = txbuf_phys + slot * BUF;
    d->len = (u16)n;
    d->vlan = 0, d->mss = 0;
    d->flags = TXBD_END;
    tx_prod++;
    __asm__ volatile("" ::: "memory");          /* (the descriptor before the producer index moves) */
    wr(MBX_TX_PROD0, tx_prod % SEND_N);
    bge.tx_frames++;
    return 0;
}

/* The return ring's frames up to the chip's producer index (bge_rxeof): each to net_rx without its CRC, its buffer
   given back at the standard ring's next entry. */
static void rx_eof(u32 prod)
{
    u32 n = 0, given = 0;
    while (rx_cons != prod && n++ < RET_N) {
        struct rx_bd *r = &ret[rx_cons];
        u32 b = r->idx, len = r->len, fl = r->flags;
        rx_cons = (rx_cons + 1) % RET_N;
        if (b >= RX_N) {                        /* (not an index of ours: nothing to give back) */
            bge.rx_errors++;
            continue;
        }
        if (!(fl & (RXBD_ERROR | RXBD_JUMBO)) && len >= 14 + 4 && len <= ETH_MAX + 4) {
            bge.rx_frames++;
            net_rx(&bge, rxbuf + b * BUF + RX_OFF, len - 4);
        } else {
            bge.rx_errors++;
        }
        rx_post(b);
        given++;
    }
    wr(MBX_RX_CONS0, rx_cons);
    if (given)
        wr(MBX_RX_STD, std_prod % STD_N);
}

/* The net thread's turn (bge_intr's order): the interrupt acknowledged and allowed first, so a status update
   after this asks again; then the link, the frames received, the frames sent. */
static void bge_service(struct nic *c)
{
    u32 mac, st, rx_prod, tx_cons, now;
    int tick;
    (void)c;
    irq_masked = 0;
    wr(MBX_IRQ0, 0);
    mac = rd(MAC_STS);
    if (mac == 0xFFFFFFFFu)
        return;                                 /* (the card gone) */
    rx_prod = sb->rx_prod;
    tx_cons = sb->tx_cons;
    st = sb->status;
    sb->status = 0;
    now = timer_ticks();
    tick = (s32)(now - next_tick) >= 0;
    if (tick)
        next_tick = now + 1024;
    if ((st & SB_LINK_CHANGED) || (mac & MACSTAT_LINK_CHANGED))
        link_check(1);
    else if (tick)
        link_check(0);
    if (tick) {
        fw_alive();
        bge.overruns += rd(RXLP_OUT_OF_BDS);
    }
    if (rx_prod < RET_N)
        rx_eof(rx_prod);
    if (tx_cons < SEND_N)
        tx_eof(tx_cons);
}

/* The chips of the 5705-plus path the owner chose (if_bgereg.h's IDs). */
static int known(u16 id)
{
    switch (id) {
    case 0x1653: case 0x165D: case 0x165E:      /* 5705, 5705M */
    case 0x1659:                                /* 5721 */
    case 0x1677: case 0x167D:                   /* 5751, 5751M */
    case 0x1600: case 0x1601:                   /* 5752, 5752M */
    case 0x16F7: case 0x16FD:                   /* 5753, 5753M */
    case 0x167A:                                /* 5754 */
    case 0x167B: case 0x1673:                   /* 5755, 5755M */
    case 0x169B: case 0x1693:                   /* 5787, 5787M */
        return 1;
    }
    return 0;
}

int bge_probe(void)
{
    struct pci_dev *d = 0;
    const char *name = "bge", *why = 0, *from = 0;
    u32 i, cmd;
    for (i = 0; (d = pci_at((int)i)) != 0; i++)
        if (d->vendor == 0x14E4 && known(d->device))
            break;
    if (!d)
        return -1;
    pd = d;
    if ((d->bar[0] & 1) || !(d->bar[0] & ~0xFu)) {
        kprintf("GLOS-NET refuse card=%s device=%04x reason=no-memory-bar\n", name, d->device);
        return -1;
    }
    if ((d->bar[0] & 6) == 4 && d->bar[1]) {    /* (a 64-bit BAR placed above 4 GB) */
        kprintf("GLOS-NET refuse card=%s device=%04x reason=bar-above-4g\n", name, d->device);
        return -1;
    }
    chipid = cfg_rd(CFG_MISC_CTL) >> 16;
    if ((chipid >> 12) == 0xF)                  /* (the newer chips' revision in the product-ID register) */
        chipid = cfg_rd(CFG_PRODID);
    asic = chipid >> 12;
    if (asic != ASIC_5705 && asic != ASIC_5750 && asic != ASIC_5752 && asic != ASIC_5755 && asic != ASIC_5787) {
        kprintf("GLOS-NET refuse card=%s device=%04x reason=asic asic=%x chip=%x\n", name, d->device, asic, chipid);
        return -1;
    }
    if (nic_pci(d, name) != 0)
        return -1;
    if (!(regs = mm_dev_map(d->bar[0] & ~0xFu, 0x10000)) || !(rings = dma_alloc(RING_PAGES, &ring_phys))
        || !(rxbuf = dma_alloc(RX_N * BUF / 4096, &rxbuf_phys))
        || !(txbuf = dma_alloc(TX_N * BUF / 4096, &txbuf_phys))) {
        kprintf("GLOS-NET refuse card=%s reason=no-memory\n", name);
        return -1;
    }
    std = (struct rx_bd *)(rings + STD_OFF);
    ret = (struct rx_bd *)(rings + RET_OFF);
    txr = (struct tx_bd *)(rings + SEND_OFF);
    sb = (struct sblk *)(rings + SB_OFF);
    nic_pci_on(d);
    cmd = cfg_rd(CFG_CMD) & 0xFFFF;
    cfg_wr(CFG_CMD, (cmd | 0x06) & ~0x0400u);  /* (memory and bus mastering; INTx not disabled) */
    plus5755 = asic == ASIC_5755 || asic == ASIC_5787;
    autopoll = asic == ASIC_5705;
    mi_mode = MIMODE_BASE | (autopoll ? MIMODE_AUTOPOLL : 0);
    pcie_cap = cap_find(0x10);
    pcie = pcie_cap != 0;
    if (pcie)                                   /* (the largest payload it supports, as the reference's bge_mps) */
        mps = 128u << (cfg_rd(pcie_cap + 4) & 7);
    pcix_cap = pcie ? 0 : cap_find(0x07);
    pcix = pcix_cap && !(cfg_rd(CFG_PCISTATE) & PCISTATE_PCI);
    if (mem_rd(SRAM_DATA_SIG) == DATA_SIG_MAGIC && (mem_rd(SRAM_DATA_CFG) & HWCFG_ASF)) {
        asf = 1;
        asf_new = asic != ASIC_5705;            /* (the 575x's newer handshake) */
    }
    bge.name = name;
    bge.base = 0;
    bge.irq = d->irq;
    if (start(&why, &from) != 0) {
        kprintf("GLOS-NET refuse card=%s device=%04x reason=no-response what=%s\n", name, d->device, why);
        return -1;
    }
    bge.send = bge_send;
    bge.service = bge_service;
    bge.stop = bge_stop;
    bge.irq_off = bge_irq_off;
    bge.irq_on = bge_irq_on;
    nic_claimed(&bge, d);
    kprintf("GLOS-NET %s device=%04x asic=%x chip=%x bus=%s regs=%x rings=%x rxbuf=%x txbuf=%x mac-from=%s asf=%u"
            " handshake=%s fw=%08x\n", name, d->device, asic, chipid, pcie ? "pcie" : pcix ? "pcix" : "pci",
            d->bar[0] & ~0xFu, ring_phys, rxbuf_phys, txbuf_phys, from, (u32)asf, handshake_ok ? "ok" : "timeout",
            fw_seen);
    link_check(1);
    return 0;
}
