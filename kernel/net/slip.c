/* The cable link (slip.h; docs/cable.md): IP between this PC and one other over a cable. A serial cable: IP
 * packets framed as RFC 1055 says (SLIP). A parallel (LapLink) cable: Ethernet frames by PLIP (kernel/drv/
 * plip.c; docs/v1/cable-network.md, N2), the interface then an Ethernet one with ARP, as a card's is. Either
 * way an interface of lwIP's beside the network card's, or the only one on a PC with no card GLOS drives: SSH,
 * SFTP, VNC and the apps' sockets go over it as over Ethernet.
 *
 * Point to point, with fixed addresses by role: the server's 192.168.250.1, the client's 192.168.250.2 (the
 * roles say no more than that). SLIP has no checks of its own: a damaged packet fails IP's or TCP's checksum
 * and is sent again.
 *
 * As a client with no card of its own, the PC also asks for an address over the cable (DHCP, as over a card):
 * a GLOS PC at the far end with a network card passes the request to its network (kernel/net/member.c), and
 * the cable's interface then has an address of that network, with its gateway and name servers. Until an
 * answer comes, and whenever the far end has no network to offer, the fixed pair stands. [net] cable_join =
 * off: never asked. */
#include <string.h>

#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/etharp.h"
#include "lwip/ip.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "netif/ethernet.h"

#include "glos/bootinfo.h"
#include "kcfg.h"
#include "kprintf.h"
#include "member.h"
#include "nic.h"
#include "vm.h"
#include "plip.h"
#include "slip.h"
#include "uart.h"
#include "line.h"
#include "usbline.h"

#define END     0xC0
#define ESC     0xDB
#define ESC_END 0xDC
#define ESC_ESC 0xDD
#define MTU     576                             /* (a packet's 50 ms on the line at 115,200 baud) */

static struct netif sl;
static u8 on, added;
static u8 par;                          /* the cable is a parallel one (PLIP): com is then the LPT's number */
static u32 role, com;
static int lh = LINE_CABLE;
static void lost(const char *why, u32 len);             /* the serial line's (line.h): the PC's own UART, or USB adapter n (U9) */
static u32 baud_set;                    /* (a USB line's speed, for glos net) */
static u8 frame[1600];
static u32 flen;
static u8 esc, bad;
static u32 rx_packets, tx_packets, rx_bad, tx_dropped;
static u32 rx_bytes, tx_bytes;          /* (2.33) the packets' bytes (PLIP: the frames'), as they are counted */
static u8 asking, asked, member;        /* a client alone: DHCP runs on the cable; it has an address by it */
static ip4_addr_t fixed_ip, fixed_mask, fixed_peer;

static err_t slip_out(struct netif *n, struct pbuf *p, const ip4_addr_t *to)
{
    u8 b[128];
    struct pbuf *q;
    u32 need = 2, k = 0, i;
    (void)n;
    (void)to;
    for (q = p; q; q = q->next)
        for (i = 0; i < q->len; i++) {
            u8 c = ((const u8 *)q->payload)[i];
            need += c == END || c == ESC ? 2 : 1;
        }
    if (!on || line_room(lh) < need) {            /* (the line is behind: TCP sends it again later) */
        tx_dropped++;
        lost("tx-room", need);
        return ERR_MEM;
    }
    b[k++] = END;                               /* (what the line picked up since the last packet ends there) */
    for (q = p; q; q = q->next)
        for (i = 0; i < q->len; i++) {
            u8 c = ((const u8 *)q->payload)[i];
            if (k > sizeof b - 3) {
                line_write(lh, b, k);
                k = 0;
            }
            if (c == END)
                b[k++] = ESC, b[k++] = ESC_END;
            else if (c == ESC)
                b[k++] = ESC, b[k++] = ESC_ESC;
            else
                b[k++] = c;
        }
    b[k++] = END;
    line_write(lh, b, k);
    tx_packets++;
    tx_bytes += p->tot_len;
    return ERR_OK;
}

/* A frame for the parallel wire. */
static err_t par_out(struct netif *n, struct pbuf *p)
{
    static u8 out[1600];
    u16 len = pbuf_copy_partial(p, out, sizeof out, 0);
    (void)n;
    if (!on || plip_send(out, len < 60 ? 60 : len) != 0) {     /* (short frames padded, as a card pads them) */
        tx_dropped++;
        return ERR_MEM;
    }
    tx_packets++;
    tx_bytes += len;
    return ERR_OK;
}

/* An IP packet for the parallel cable: to a member of the card's network at the far end (and to that network's
   broadcast address) straight to its hardware address, which member.c has: the cable's own interface is not on
   that network, and lwIP's ARP would find no way to it. Everything else by ARP as on any Ethernet. */
static err_t par_ip_out(struct netif *n, struct pbuf *p, const ip4_addr_t *to)
{
    struct eth_addr dst;
    if (member_cable_mac(ip4_addr_get_u32(to), dst.addr))
        return ethernet_output(n, p, (const struct eth_addr *)n->hwaddr, &dst, ETHTYPE_IP);
    return etharp_output(n, p, to);
}

/* (a cable's lost frame said, the first ten: its counts and the UART's, for a flake's cause; 2026-12-09) */
static u32 lost_said;

static void lost(const char *why, u32 len)
{
    struct uart_counts c;
    u16 base;
    u32 irq, baud;
    int fifo;

    if (lost_said >= 10)
        return;
    lost_said++;
    memset(&c, 0, sizeof c);
    if (lh == LINE_CABLE)
        uart_info(&base, &irq, &baud, &fifo, &c);
    kprintf("GLOS-NET cable lost why=%s len=%u rx_bad=%u tx_dropped=%u room=%u overruns=%u errors=%u dropped=%u\n",
            why, len, rx_bad, tx_dropped, line_room(lh), c.overruns, c.errors, c.dropped);
}

static void deliver(void)
{
    struct pbuf *p;
    if (flen < 20 || (frame[0] >> 4) != 4 || !(p = pbuf_alloc(PBUF_LINK, (u16_t)flen, PBUF_POOL))) {   /* (with room
                                                   in front for an Ethernet header: a member's packet is
                                                   forwarded out of the card as it is, member.c) */
        rx_bad++;                               /* (noise, a log's line from the other end, or no memory) */
        lost(flen < 20 ? "rx-short" : (frame[0] >> 4) != 4 ? "rx-not-ip" : "rx-no-pbuf", flen);
        return;
    }
    {                                           /* (its IP header's checksum: a frame short of bytes passes SLIP) */
        u32 sum = 0, i, hl = (frame[0] & 15u) * 4;
        for (i = 0; i + 1 < hl && i + 1 < flen; i += 2)
            sum += (u32)frame[i] << 8 | frame[i + 1];
        while (sum >> 16)
            sum = (sum & 0xFFFF) + (sum >> 16);
        if (sum != 0xFFFF)
            lost("rx-ipsum", flen);
    }
    pbuf_take(p, frame, (u16_t)flen);
    rx_packets++;
    rx_bytes += flen;
    if (sl.input(p, &sl) != ERR_OK)
        pbuf_free(p);
}

void slip_turn(void)
{
    u8 b[256];
    u32 n, i;
    if (!on)
        return;
    if (role == BI_CABLE_CLIENT && !nic0 && !asked && kcfg_settled()) {
        char v[8];                              /* (once GLOS.CFG is read: is the far end's network to be joined?) */
        v[0] = 0;
        kcfg_get("net", "cable_join", v, sizeof v);
        asked = 1;
        if (strcmp(v, "off") && dhcp_start(&sl) == ERR_OK)
            asking = 1;
    }
    if (par) {                                  /* frames from the parallel wire, as from a card */
        while ((n = plip_recv(frame, sizeof frame)) != 0) {
            struct pbuf *p = pbuf_alloc(PBUF_RAW, (u16_t)n, PBUF_POOL);
            if (!p) {
                rx_bad++;
                continue;
            }
            pbuf_take(p, frame, (u16_t)n);
            rx_packets++;
            rx_bytes += n;
            member_cable_frame(frame, n);       /* (the far PC a member of the card's network: member.c) */
            if (sl.input(p, &sl) != ERR_OK)
                pbuf_free(p);
        }
        return;
    }
    if (lh == LINE_CABLE) {                     /* (the UART's own losses, as they happen) */
        static u32 seen;
        struct uart_counts c;
        u16 base;
        u32 irq, baud;
        int fifo;
        if (uart_info(&base, &irq, &baud, &fifo, &c) == 0 && c.overruns + c.errors + c.dropped != seen) {
            seen = c.overruns + c.errors + c.dropped;
            lost("uart", 0);
        }
    }
    while ((n = line_read(lh, b, sizeof b)) != 0)
        for (i = 0; i < n; i++) {
            u8 c = b[i];
            if (c == END) {
                if (flen && !bad && !esc)
                    deliver();
                else if (flen) {
                    rx_bad++;
                    lost(bad ? "rx-bad" : "rx-esc", flen);
                }
                flen = 0, esc = bad = 0;
                continue;
            }
            if (esc) {
                esc = 0;
                if (c == ESC_END)
                    c = END;
                else if (c == ESC_ESC)
                    c = ESC;
                else
                    bad = 1;
            } else if (c == ESC) {
                esc = 1;
                continue;
            }
            if (flen < sizeof frame)
                frame[flen++] = c;
            else
                bad = 1;
        }
}

/* The interface's address has changed. DHCP's (this PC a member of the far end's network): said, and the rest
   of GLOS told. None (a lease that ran out, with nobody to renew it): the fixed pair again. */
static void sl_status(struct netif *n)
{
    static u8 busy;
    char ip[16], gw[16], mask[16];
    if (busy || !asking)
        return;
    if (ip4_addr_isany_val(*netif_ip4_addr(n))) {
        busy = 1;
        netif_set_addr(n, &fixed_ip, &fixed_mask, &fixed_peer);
        busy = 0;
        if (member) {
            member = 0;
            kprintf("GLOS-NET cable member=no\n");
            net_cable_member(n, 0);
        }
        return;
    }
    if (ip4_addr_eq(netif_ip4_addr(n), &fixed_ip))
        return;
    member = 1;
    ip4addr_ntoa_r(netif_ip4_addr(n), ip, sizeof ip);
    ip4addr_ntoa_r(netif_ip4_gw(n), gw, sizeof gw);
    ip4addr_ntoa_r(netif_ip4_netmask(n), mask, sizeof mask);
    kprintf("GLOS-NET cable member ip=%s gw=%s mask=%s\n", ip, gw, mask);
    net_cable_member(n, 1);
}

static err_t sl_init(struct netif *n)
{
    const struct bootinfo *bi = vm.bi;
    u32 h = 2166136261u, i;
    n->name[0] = par ? 'p' : 's', n->name[1] = 'l';
    if (par) {                                  /* Ethernet frames: lwIP's ARP in front, as for a card */
        n->output = par_ip_out;
        n->linkoutput = par_out;
        n->mtu = 1500;
        n->flags = NETIF_FLAG_LINK_UP | NETIF_FLAG_BROADCAST | NETIF_FLAG_IGMP | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
    } else {
        n->output = slip_out;
        n->mtu = MTU;
        n->flags = NETIF_FLAG_LINK_UP | NETIF_FLAG_BROADCAST | NETIF_FLAG_IGMP;
    }
    /* A hardware address of its own, for DHCP to know the PC by (a serial port has none): made of the PC's host
       key and name, so the same at every start; the bit that says "made up here" set. */
    for (i = 0; i < bi->hostkey_len; i++)
        h = (h ^ ((const u8 *)bi->hostkey)[i]) * 16777619u;
    for (i = 0; bi->hostname[i]; i++)
        h = (h ^ (u8)bi->hostname[i]) * 16777619u;
    n->hwaddr_len = 6;
    n->hwaddr[0] = 0x02, n->hwaddr[1] = 0x47, n->hwaddr[2] = 0x4C;
    n->hwaddr[3] = (u8)(h >> 16), n->hwaddr[4] = (u8)(h >> 8), n->hwaddr[5] = (u8)h;
    netif_set_hostname(n, bi->hostname[0] ? bi->hostname : "glos");
    return ERR_OK;
}

int slip_start(u32 r, u32 c, u32 baud, int alone)
{
    ip4_addr_t ip, mask, peer;
    int e, p = (c & 16) != 0;                   /* (c: 1 to 4 a COM port; 17 to 19 LPT1 to LPT3) */
    if (on)
        return -2;
    if (r != BI_CABLE_SERVER && r != BI_CABLE_CLIENT)
        return -1;
    if (p)
        e = plip_open(c & 15, net_kick);
    else
        e = line_open_cable(c, baud ? baud : 115200, END, net_kick, &lh);  /* (COMn as the PC has it now: its own
                                                   port, or a USB adapter's: line.c, U9) */
    if (e != 0) {
        kprintf("GLOS-NET cable error=%s %s=%u\n", e == -1 ? "no-port" : e == -2 ? "in-use" : e == -4 ? "memory" : "speed", p ? "lpt" : "com",
                c & 15);
        return e;
    }
    if (added && p != par) {                    /* (another kind of cable than before: the interface made again) */
        net_cable_gone(&sl);
        netif_remove(&sl);
        added = 0;
    }
    par = (u8)p;
    role = r, com = c & 15;
    flen = 0, esc = bad = 0;
    rx_packets = tx_packets = rx_bad = tx_dropped = rx_bytes = tx_bytes = 0;
    IP4_ADDR(&ip, 192, 168, 250, r == BI_CABLE_SERVER ? 1 : 2);
    IP4_ADDR(&peer, 192, 168, 250, r == BI_CABLE_SERVER ? 2 : 1);
    IP4_ADDR(&mask, 255, 255, 255, 252);
    fixed_ip = ip, fixed_mask = mask, fixed_peer = peer;
    asking = asked = member = 0;
    if (!added) {
        memset(&sl, 0, sizeof sl);
        netif_add(&sl, &ip, &mask, &peer, NULL, sl_init, par ? ethernet_input : ip_input);
        netif_set_status_callback(&sl, sl_status);
        added = 1;
    } else {
        netif_set_addr(&sl, &ip, &mask, &peer);
    }
    if (alone)
        netif_set_default(&sl);
    on = 1;
    netif_set_up(&sl);
    if (par) {
        struct plip_counts pc;
        u32 lpt, irq;
        u16 base;
        plip_info(&lpt, &base, &irq, &pc);
        kprintf("GLOS-NET cable role=%s lpt=%u io=%03x irq=%u ip=192.168.250.%u peer=192.168.250.%u\n",
                r == BI_CABLE_SERVER ? "server" : "client", lpt, base, irq, r == BI_CABLE_SERVER ? 1 : 2,
                r == BI_CABLE_SERVER ? 2 : 1);
    } else if (lh > 0) {
        baud_set = baud ? baud : 115200;
        kprintf("GLOS-NET cable role=%s com=%u usb=%d baud=%u ip=192.168.250.%u peer=192.168.250.%u\n",
                r == BI_CABLE_SERVER ? "server" : "client", c, lh, baud_set, r == BI_CABLE_SERVER ? 1 : 2,
                r == BI_CABLE_SERVER ? 2 : 1);
    } else {
        struct uart_counts counts;
        u16 base;
        u32 irq, bd;
        int fifo;
        uart_info(&base, &irq, &bd, &fifo, &counts);
        kprintf("GLOS-NET cable role=%s com=%u io=%03x irq=%u baud=%u fifo=%u ip=192.168.250.%u peer=192.168.250.%u\n",
                r == BI_CABLE_SERVER ? "server" : "client", c, base, irq, bd, fifo, r == BI_CABLE_SERVER ? 1 : 2,
                r == BI_CABLE_SERVER ? 2 : 1);
    }
    return 0;
}

void slip_stop(void)
{
    if (!on)
        return;
    if (asking) {
        asking = 0;                             /* (before DHCP lets go: its doing is not ours to answer now) */
        dhcp_release_and_stop(&sl);
        if (member)
            net_cable_member(&sl, 0);
        member = 0;
    }
    netif_set_down(&sl);
    on = 0;
    if (par)
        plip_close();
    else
        line_close(lh);
    kprintf("GLOS-NET cable off\n");
}

void slip_leave(void)
{
    if (on && !par && lh > 0)
        line_close(lh);
    uart_close();
    plip_close();
}

int slip_up(void) { return on; }

struct netif *slip_netif(int server) { return on && (!server || role == BI_CABLE_SERVER) ? &sl : 0; }

int slip_address(char ip[16])
{
    if (!on)
        return 0;
    ip4addr_ntoa_r(netif_ip4_addr(&sl), ip, 16);
    return 1;
}

u32 slip_stat(char *buf, u32 max)
{
    char ip[16], gw[16];
    if (!on)
        return 0;
    ip4addr_ntoa_r(netif_ip4_addr(&sl), ip, sizeof ip);
    ip4addr_ntoa_r(netif_ip4_gw(&sl), gw, sizeof gw);
    if (par) {
        struct plip_counts c;
        u32 lpt, irq;
        u16 base;
        if (plip_info(&lpt, &base, &irq, &c) != 0)
            return 0;
        return (u32)ksnprintf(buf, max, "cable=%s lpt=%u io=%03x irq=%u ip=%s peer=%s%s\n"
                              "cable rx=%u tx=%u rx_bad=%u tx_dropped=%u rx_errors=%u tx_errors=%u collisions=%u irqs=%u\n",
                              role == BI_CABLE_SERVER ? "server" : "client", lpt, base, irq, ip, gw,
                              member ? " member=yes" : "", c.rx, c.tx, rx_bad + c.rx_dropped,
                              tx_dropped + c.tx_dropped, c.rx_errors, c.tx_errors, c.collisions, c.irqs);
    } else if (lh > 0) {
        return (u32)ksnprintf(buf, max, "cable=%s com=%u usb=%d baud=%u ip=%s peer=%s%s\n"
                              "cable rx=%u tx=%u rx_bad=%u tx_dropped=%u\n",
                              role == BI_CABLE_SERVER ? "server" : "client", com, lh, baud_set, ip, gw,
                              member ? " member=yes" : "", rx_packets, tx_packets, rx_bad, tx_dropped);
    } else {
        struct uart_counts c;
        u16 base;
        u32 irq, baud;
        int fifo;
        if (uart_info(&base, &irq, &baud, &fifo, &c) != 0)
            return 0;
        return (u32)ksnprintf(buf, max, "cable=%s com=%u io=%03x irq=%u baud=%u fifo=%u ip=%s peer=%s%s\n"
                              "cable rx=%u tx=%u rx_bad=%u tx_dropped=%u bytes_rx=%u bytes_tx=%u overruns=%u line_errors=%u\n",
                              role == BI_CABLE_SERVER ? "server" : "client", com, base, irq, baud, fifo, ip, gw,
                              member ? " member=yes" : "", rx_packets, tx_packets, rx_bad, tx_dropped, c.rx, c.tx,
                              c.overruns, c.errors + c.dropped);
    }
}

/* API 2.0's NET STATE: the cable link as an interface. Its name is its port ("COM2", "LPT1"); with an address of
   the far PC's network (this PC a member there) it says DHCP and the lease. Read from an app's thread, a word
   at a time. */
int slip_if_info(struct net_if *o, u32 *kind)
{
    const struct dhcp *d;
    if (!on)
        return -1;
    memset(o, 0, sizeof *o);
    ksnprintf(o->card, sizeof o->card, "%s%u", par ? "LPT" : "COM", com);
    memcpy(o->mac, sl.hwaddr, 6);
    o->up = netif_is_up(&sl) && !ip4_addr_isany_val(*netif_ip4_addr(&sl));
    o->ip = ip4_addr_get_u32(netif_ip4_addr(&sl));
    o->mask = ip4_addr_get_u32(netif_ip4_netmask(&sl));
    o->gw = ip4_addr_get_u32(netif_ip4_gw(&sl));
    if (member && (d = netif_dhcp_data(&sl)) != 0) {
        u32 used = (u32)d->lease_used * DHCP_COARSE_TIMER_SECS;
        o->dhcp = 1;
        o->lease = d->offered_t0_lease;
        o->lease_left = used < o->lease ? o->lease - used : 0;
        o->dns[0] = ip4_addr_get_u32(ip_2_ip4(dns_getserver(0)));
        o->dns[1] = ip4_addr_get_u32(ip_2_ip4(dns_getserver(1)));
    }
    if (par) {
        struct plip_counts c;
        u32 lpt, irq;
        u16 base;
        if (plip_info(&lpt, &base, &irq, &c) == 0) {
            o->rx = c.rx, o->tx = c.tx, o->rx_errors = c.rx_errors + rx_bad;
            o->tx_errors = c.tx_errors, o->drops = tx_dropped + c.rx_dropped + c.tx_dropped;
            o->io = base, o->irq = irq ? irq : 0xFF;
        }
    } else {
        struct uart_counts c;
        u16 base;
        u32 irq, baud;
        int fifo;
        o->rx = rx_packets, o->tx = tx_packets, o->rx_errors = rx_bad;
        o->drops = tx_dropped, o->irq = 0xFF;   /* (a USB adapter's line: no port, no IRQ of its own) */
        if (lh == LINE_CABLE && uart_info(&base, &irq, &baud, &fifo, &c) == 0) {
            o->overruns = c.overruns;
            o->drops += c.overruns + c.dropped, o->io = base, o->irq = irq;
        }
    }
    o->rx_bytes = rx_bytes, o->tx_bytes = tx_bytes;
    *kind = par ? 2 : 1;
    return 0;
}

/* (U9) The cable's line is a USB adapter's that has been pulled out: 1 (its link then stopped by the caller). */
int slip_line_gone(void) { return on && !par && lh > 0 && !usb_line_present((u32)lh); }
