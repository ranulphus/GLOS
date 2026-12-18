/* The network card GLOS owns (supervisor.md §10; PRD §4.4, §8.1). One card:
 * an RTL8139 or an Intel 8255x on PCI (M5), else an NE2000 (the RTL8029 on
 * PCI, or an ISA card). Its ports read FFh for the system VM, its PCI
 * function disappears from the VM's view, and its IRQ is the kernel's. All
 * register access happens in the net thread; the IRQ only masks the line
 * and wakes it. */
#ifndef K_NIC_H
#define K_NIC_H
#include "types.h"

struct trapframe;
struct pci_dev;

#define ETH_MAX 1514

struct nic {
    const char *name;
    u8 mac[6];
    u16 base;
    u8 irq;
    int (*send)(struct nic *n, const void *frame, u32 len);    /* 0, or -1 if the card is busy or broken */
    void (*service)(struct nic *n);     /* the net thread: interrupts acknowledged, frames to net_rx() */
    void (*stop)(struct nic *n);        /* at leave: the card quiet, no more DMA or interrupts */
    /* (bench H, 2026-12-01) The card's own interrupts off (its IRQ handler's) and on again (after the net thread's
       service): a card that has them keeps its interrupt line open, for a BIOS's or DOS's device on the same line
       (bench H's IRQ 10: the BIOS's SATA, mounting the boot disk before the net thread first runs). NULL: the line
       is masked at the PIC until the service, as before. */
    int (*irq_off)(struct nic *n);      /* (D4, 2026-12-05) ... and 1 if the card was asking: 0, another device's
                                           interrupt on a shared line, its own interrupts at once on again (net.c) */
    void (*irq_on)(struct nic *n);
    u32 rx_frames, tx_frames, rx_errors, overruns;
    u32 rx_bytes, tx_bytes;             /* (2.33) the frames' bytes each way, and the frames the card wouldn't take */
    u32 tx_dropped;                     /* (busy or broken): counted where they pass (net.c's net_rx, net_send) */
    u16 speed;                          /* (2.33) its link's Mbit/s and duplex (1 half, 2 full), where its driver */
    u8 duplex;                          /* knows them (it reads its PHY's result): else 0 */
    u8 link;                            /* (2.38) NIC_LINK_: where its driver reads its PHY's link (link_say), else 0;
                                           (in duplex's padding: struct nic's size and offsets as before, so a
                                           driver built before it leaves it 0, unknown) */
};
#define NIC_LINK_UNKNOWN 0
#define NIC_LINK_DOWN    1
#define NIC_LINK_UP      2

extern struct nic *nic0;

int nic_probe(void);                    /* finds, refuses or claims a card (kernel/drv/nic.c); sets nic0 */
int nic_probe_own(void);                /* (U10) ... the PC's own, whatever [net] card = usb says */
int nic_pci(struct pci_dev *d, const char *name);       /* a PCI card may be taken: 0, or -1 with the refusal said */
void nic_claimed(struct nic *n, struct pci_dev *d);     /* its IRQ and PCI function are the kernel's; the card line */
void nic_pci_on(struct pci_dev *d);     /* I/O and bus mastering on: as found again at nic_leave */
void nic_leave(void);                   /* GLOS leaving: the card stopped, its PCI command as found */
int ne2k_probe(void);                   /* each: 0 once it has claimed its card */
int rtl8139_probe(void);
int rtl8169_probe(void);                 /* (bench H) the RTL8169/8110 family, kernel/drv/rtl8169.c; an
                                           RTL8139C+ in C+ mode with /RTLCPLUS */
int e100_probe(void);
int e1000_probe(void);                  /* (the owner, 2026-12-02) Intel's PRO/1000 family, kernel/drv/e1000.c */
int igb_probe(void);                    /* ... and its igb generation (82575 to I211), kernel/drv/igb.c */
int bge_probe(void);                    /* (the owner, 2026-12-02) Broadcom NetXtreme 5705-plus, kernel/drv/bge.c */
int rhine_probe(void);
int pcnet_probe(void);                  /* (phase H) AMD PCnet-PCI, kernel/drv/pcnet.c */
int tulip_probe(void);                  /* (phase H) DEC's 21140 and 21143, kernel/drv/tulip.c */
void net_start(int selftest);           /* the net thread, once a card is claimed */
int net_card_late(int selftest);        /* (loadable drivers) nic0 claimed after the start: started, or joined */
/* (U10) A card that comes after start-up (a USB network adapter), from any thread: the network's if it has none
   (the net thread started for it if there is none yet): 0, or -1 (it has one). One that goes: let go by the net
   thread (its interface down), then released (release(n), on that thread). irq 0: a card with no IRQ of its own. */
int net_card_arrive(struct nic *n);
void net_card_gone(struct nic *n, void (*release)(struct nic *n));
void net_rx(struct nic *n, const u8 *frame, u32 len);
int net_send(struct nic *n, const void *frame, u32 len);        /* a frame out of the card, counted: 0, or -1 */
void net_irq(struct trapframe *tf);     /* the card's IRQ handler */
void net_report(void);                  /* GLOS-NET counters, at leave */
int net_address(char ip[16], const char **name);        /* 1 with DHCP's address and the PC's name; 0: none yet */
int net_run(void (*fn)(void *arg), void *arg, int wait);       /* fn on the net thread (M10): 0, or -1 */
int net_cable(u32 role, u32 com, u32 baud);     /* the cable link set (role 0: off) while GLOS runs: 0, uart_open()'s
                                                   error, or -4: no network thread */
void net_kick(void);                    /* the net thread to take a turn now (output waiting), from any context */
void net_stuck_test(void);              /* the suites' (glos stuck, under /SELFTEST): the net thread never lets go again */
int net_up(void);                       /* a card, and an address from DHCP */
int net_resolve(const char *name, unsigned char ip[4], u32 ms);  /* a name's IPv4 address: 0, or -1 */
int net_lookup_start(const char *name);  /* a lookup begun, not waited for: its number, or -1 ... */
int net_lookup_poll(int i, unsigned char ip[4]);       /* ... 0 asking; 1 found, -1 not (then it is free) ... */
void net_lookup_drop(int i);            /* ... or given up */
void net_sntp_restart(void);            /* [time] changed, or glos time sync: SNTP again */
int net_counts(u8 ip[4], u32 *rx, u32 *tx, char *card, u32 room);     /* GLOS_FN_STAT's (M9) */
const char *nic_refusal(void);          /* why no card was looked for ([net] card = off, a packet driver), or 0 */
u32 net_stat(char *buf, u32 max, int json);     /* glos net's lines, or glos stat's JSON object */
struct net_if {                         /* API 2.0's NET STATE: the interface as it is now */
    char card[16], host[16];
    u8 mac[6], up, dhcp;
    u32 ip, mask, gw, dns[2];           /* (as they are in memory) */
    u32 lease, lease_left;              /* seconds */
    u32 rx, tx, rx_errors, overruns;
    u32 rx_bytes, tx_bytes, tx_errors, drops;   /* (2.33: SYS STAT's NETIFS) */
    u32 io, irq, speed, duplex;         /* (irq FFh: none) */
    u32 link;                           /* (2.38) NIC_LINK_ */
};
int net_if_info(struct net_if *o);      /* 0, or -1 without a card */
/* (C3a, net.c) The network commands' side: the card's interface as they show it (ipconf.h; 0, or -1 without a
   card); IPCONFIG /RENEW (1) and /RELEASE (0): 0, -1 without a card, -2 with an address by hand; a [net] setting
   changed while GLOS runs (address, gateway, dns, hostname: applied at once). */
struct ipc_view;
int net_view(struct ipc_view *v);
int net_dhcp(int renew);
/* (C3b, ping.c) ICMP echoes for PING and TRACERT: a raw PCB of the net thread's; requests sent (an address as
   lwIP's u32, the TTL 0 for 128), and what came back for them taken in order: an echo reply, or a router's "time
   exceeded" (code 0: the TTL) or "unreachable" (its code) quoting one, each with the tick it came at. */
enum { NET_PING_REPLY, NET_PING_EXPIRED, NET_PING_UNREACHABLE };
struct net_ping_reply {
    u16 seq;
    u8 kind, code, ttl;
    u32 from, bytes, at;
};
struct net_ping;
struct net_ping *net_ping_open(void);           /* 0 without a card or memory */
int net_ping_send(struct net_ping *p, u32 ip, u16 seq, u32 size, u8 ttl);      /* 0, or -1 */
int net_ping_take(struct net_ping *p, struct net_ping_reply *r);                /* 1 one taken; 0 none waits */
void net_ping_close(struct net_ping *p);
/* (C3c, nettab.c) The tables ARP, NETSTAT and ss show (tabfmt.h's types): lwIP's ARP cache, its settled entries;
   its TCP and UDP PCBs. Each: how many, or -1 without a network. net_arp_clear: ARP -d, the cache emptied. */
#include "tabfmt.h"
int net_arp(struct tf_arp *out, int max);
int net_arp_clear(void);
int net_conns(struct tf_conn *out, int max);
/* (C3c, dnsq.c) NSLOOKUP's, host's and dig's queries: a UDP PCB of the net thread's; a query (dnsfmt.h's) sent to a
   server's port (an address as lwIP's u32), and the first answer from there taken: its length, 0 none yet. */
struct net_dns;
struct net_dns *net_dns_open(void);             /* 0 without a card or memory */
int net_dns_send(struct net_dns *d, u32 server, u16 port, const u8 *q, int n); /* 0, or -1; port 0: 53 */
int net_dns_take(struct net_dns *d, u8 *r, int room);
void net_dns_close(struct net_dns *d);
/* (C3c, route.c) The routes beyond the card's network (routefmt.h's): [net] routes' read again (route_load: on the
   net thread; wait: before it returns); a copy (how many, -1 without a network); one added (0; -2 one to that
   network there already, -3 no room, -1 no network); those to dest deleted (its mask too, with_mask): 0 none,
   bit 0 one of ROUTE ADD's, bit 1 a saved one; -1 no network. */
#include "routefmt.h"
void route_load(void);
void net_routes_load(int wait);
int net_routes(struct rt_route *out, int max);
int net_route_add(const struct rt_route *r);
int net_route_del(unsigned long dest, unsigned long mask, int with_mask);
void net_setting_changed(const char *key);
int slip_if_info(struct net_if *o, u32 *kind);  /* the cable link's (slip.c): 0 and 1 (serial) or 2 (parallel), or
                                           -1 with none up */

#endif
