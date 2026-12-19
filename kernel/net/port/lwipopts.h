/* lwIP's options for GLOS (M3 item 3): IPv4 with ARP, ICMP, UDP, TCP, DHCP
 * and (M5) IGMP with the mDNS responder, raw API only, NO_SYS: everything runs in the net thread, so there
 * is no locking. The heap and pools are static, in the kernel's bss. */
#ifndef GLOS_LWIPOPTS_H
#define GLOS_LWIPOPTS_H

#define NO_SYS                      1
#define SYS_LIGHTWEIGHT_PROT        0
#define LWIP_TIMERS                 1
#define LWIP_SOCKET                 0
#define LWIP_NETCONN                0

#define LWIP_IPV4                   1
#define LWIP_IPV6                   0
#define LWIP_ARP                    1
#define LWIP_ETHERNET               1
#define LWIP_ICMP                   1
#define LWIP_RAW                    1           /* (C3b: PING and TRACERT, kernel/net/ping.c) */
#define LWIP_UDP                    1
#define LWIP_TCP                    1
#define LWIP_DHCP                   1
#define LWIP_AUTOIP                 0
#define LWIP_ACD                    0
#define LWIP_DHCP_DOES_ACD_CHECK    0
#define LWIP_IGMP                   1           /* for mDNS's group, 224.0.0.251 */
#define LWIP_MDNS_RESPONDER         1           /* NAME.local (M5): third_party/lwip/src/apps/mdns */
#define LWIP_NUM_NETIF_CLIENT_DATA  1           /* (the responder's, on the interface) */
#define LWIP_NETIF_EXT_STATUS_CALLBACK 1        /* (it follows the address DHCP gives) */
#define MDNS_MAX_SERVICES           1
#define MEMP_NUM_SYS_TIMEOUT        (LWIP_NUM_SYS_TIMEOUT_INTERNAL + 12)    /* (and its timers, SNTP's) */
#define LWIP_DNS                    1           /* (M10) the names DHCP's servers answer for */
#define DNS_TABLE_SIZE              8
#define DNS_MAX_NAME_LENGTH         128
#define DNS_MAX_SERVERS             2

/* SNTP (M10): lwIP's client (third_party/lwip/src/apps/sntp), the time handed to kernel/core/clock.c. The interval
   is [time] interval's, an hour at least (RFC 4330's 15 seconds kept); the port 123, or the server's as GLOS.CFG
   gives it (a test's on the host). */
extern unsigned short clock_sntp_port;
unsigned int clock_sntp_interval(void);
void clock_sntp(unsigned int sec, unsigned int us);
void clock_get_us(unsigned int *sec, unsigned int *us);
#define SNTP_SERVER_DNS             1
#define SNTP_MAX_SERVERS            1
#define SNTP_CHECK_RESPONSE         2
#define SNTP_COMP_ROUNDTRIP         1
#define SNTP_STARTUP_DELAY          0
#define SNTP_SUPPRESS_DELAY_CHECK   1
#define SNTP_UPDATE_DELAY           clock_sntp_interval()
/* An answer is waited for 5 s and asked for again 15 s after that (RFC 4330's least between two questions): the
   second question at 20 s, within the 30 s glos time sync waits. (lwIP's 15 s wait put it at 30 s: one lost
   answer, or a pool's server that would not answer twice in a row, and the sync failed.) */
#define SNTP_RECV_TIMEOUT           5000
#define SNTP_RETRY_TIMEOUT          15000
#define SNTP_PORT                  clock_sntp_port
#define SNTP_SET_SYSTEM_TIME_US(sec, us) clock_sntp((unsigned int)(sec), (unsigned int)(us))
#define SNTP_GET_SYSTEM_TIME(sec, us) do { unsigned int s_, u_; clock_get_us(&s_, &u_); (sec) = s_; (us) = u_; } while (0)

#define LWIP_NETIF_STATUS_CALLBACK  1
#define SO_REUSE                    1       /* (a port an app listens on again while its old connections wind down: sock.c) */
#define LWIP_NETIF_HOSTNAME         1
#define LWIP_STATS                  0

#define MEM_LIBC_MALLOC             0
#define MEMP_MEM_MALLOC             0
#define MEM_ALIGNMENT               4
/* This PC's own packets to itself (API 2.9): 127.0.0.1 by an interface of lwIP's own for it (so that a packet
   for 127.x that comes in by a card is nobody's), the PC's own address by its card's; they wait in a queue, 32
   at most an interface, and are taken in on the network thread's turns (net.c: netif_poll_all). */
#define LWIP_NETIF_LOOPBACK         1
#define LWIP_HAVE_LOOPIF            1
#define LWIP_LOOPBACK_MAX_PBUFS     32
/* (2026-12-18, DOS-Ports: NFS II's UDP join, bench E answering athlon64) Packets to an address not yet in the ARP cache
   wait while ARP asks, up to ARP_QUEUE_LEN each. With ARP_QUEUEING 0 only the last was kept (etharp_query frees the
   one queued), so a burst to a fresh peer lost all but its last packet: NFS II's answer to :1030 then :1029 left only
   the :1029 copy, and the join never came. MEMP_NUM_ARP_QUEUE (30) bounds them all; their copies are lwIP's heap's. */
#define ARP_QUEUEING                1
#define ARP_QUEUE_LEN               8
#define MEM_SIZE                    (128 * 1024)
/* The heap's memory: the DMA window's (kmalloc's if it is full), taken by net.c before lwip_init, not 128 KB of the
   kernel's image, whose one page
   table (768 pages from C0100000h) the image had all but filled (2026-12-07: 761 pages). MEM_SIZE aligned, lwIP's two
   struct mem (12 bytes each here) and its alignment: 64 bytes more is room enough. */
extern unsigned char *glos_lwip_heap;
#define LWIP_RAM_HEAP_POINTER       glos_lwip_heap
#define GLOS_LWIP_HEAP_BYTES        (MEM_SIZE + 64)
#define MEMP_NUM_PBUF               32
#define MEMP_NUM_TCP_PCB            40      /* (apps' connections, 32 in all, and GLOS's own) */
#define MEMP_NUM_TCP_PCB_LISTEN     8       /* (GLOS's own, and the ports apps listen on) */
#define MEMP_NUM_UDP_PCB            24      /* (GLOS's own: DHCP, names, the clock; and apps' datagram ports) */
#define IP_REASS_MAX_PBUFS          12      /* (2026-12-17) a datagram reassembled from at most 12 fragments (17 KB:
                                               sock.c keeps 16376 bytes of one; a Quake server's signon is 2-3 KB),
                                               out of PBUF_POOL_SIZE's 48 */
#define MEMP_NUM_TCP_SEG            64
#define PBUF_POOL_SIZE              48

#define TCP_MSS                     1460
#define TCP_WND                     (8 * TCP_MSS)
#define TCP_SND_BUF                 (8 * TCP_MSS)
#define TCP_SND_QUEUELEN            ((4 * TCP_SND_BUF + TCP_MSS - 1) / TCP_MSS)
#define LWIP_TCP_KEEPALIVE          1
/* A cable's far PC as a member of the card's network (kernel/net/member.c; docs/v1/cable-network.md): its
   packets are forwarded there (not by lwIP's IP_FORWARD: 2.2.0's ip4_forward clears the checksums of what it
   forwards), this PC's own packets for it routed down its cable, its DHCP requests and broadcasts taken off the
   cable. */
struct netif;
struct pbuf;
int member_ip_hook(struct pbuf *p, struct netif *inp);
struct netif *member_route(const void *src, const void *dest);
#define LWIP_HOOK_IP4_INPUT(p, inp)             member_ip_hook(p, inp)
#define LWIP_HOOK_IP4_ROUTE_SRC(src, dest)      member_route(src, dest)
/* (C3c) The router for a packet bound off the card's network: one of ROUTE's (kernel/net/route.c), the longest
   prefix, or 0 for the card's default gateway. */
struct ip4_addr;
const struct ip4_addr *route_gw(struct netif *nf, const struct ip4_addr *dest);
#define LWIP_HOOK_ETHARP_GET_GW(netif, dest)    route_gw(netif, dest)

#endif
