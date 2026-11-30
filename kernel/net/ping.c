/* PING's and TRACERT's echoes (C3b, docs/v1/cli.md): ICMP echo requests through lwIP's raw PCB (LWIP_RAW), and
 * what comes back for them: an echo reply, or a router's "time exceeded" (a TTL run out: TRACERT's hops) or
 * "unreachable" that quotes the request. The PCB is the net thread's (net_run, as all of lwIP); the SSH server's
 * commands (kernel/ssh/sshd.c) send from their own thread and take the answers from a ring the PCB's callback
 * fills, each with the tick it came at. An echo request to GLOS itself isn't taken: lwIP's ICMP answers it. */
#include "lwip/icmp.h"
#include "lwip/inet_chksum.h"
#include "lwip/ip4.h"
#include "lwip/pbuf.h"
#include "lwip/prot/icmp.h"
#include "lwip/raw.h"

#include <string.h>

#include "kprintf.h"
#include "mm.h"
#include "nic.h"
#include "timer.h"

#define NREPLY 16

struct net_ping {
    struct raw_pcb *pcb;
    u16 id;
    volatile u32 rh, rt;                        /* the ring: taken at rh, put at rt */
    struct net_ping_reply r[NREPLY];
    /* the request being sent (the net thread's, while net_run waits) */
    u32 to, size;
    u16 seq;
    u8 ttl;
    int sent;
};

static void put(struct net_ping *p, const struct net_ping_reply *r)
{
    if (p->rt - p->rh < NREPLY) {
        p->r[p->rt % NREPLY] = *r;
        p->rt++;
    }
}

/* What came for the PCB (the net thread's): ours, kept and eaten (1); anything else lwIP's (0). The pbuf starts
   at the IP header. */
static u8 got(void *arg, struct raw_pcb *pcb, struct pbuf *pb, const ip_addr_t *addr)
{
    struct net_ping *p = arg;
    struct net_ping_reply r;
    u8 b[96];
    u32 n = pbuf_copy_partial(pb, b, sizeof b, 0), ihl, total;
    const u8 *icmp;
    (void)pcb;
    if (n < 20 + 8)
        return 0;
    ihl = (u32)(b[0] & 15) * 4;
    total = (u32)b[2] << 8 | b[3];
    if (ihl < 20 || n < ihl + 8)
        return 0;
    icmp = b + ihl;
    memset(&r, 0, sizeof r);
    r.at = timer_ticks();
    r.from = ip4_addr_get_u32(ip_2_ip4(addr));
    r.ttl = b[8];
    if (icmp[0] == ICMP_ER) {                   /* an echo reply: ours by its identifier */
        if ((u32)(icmp[4] << 8 | icmp[5]) != p->id)
            return 0;
        r.kind = NET_PING_REPLY;
        r.seq = (u16)(icmp[6] << 8 | icmp[7]);
        r.bytes = total > ihl + 8 ? total - ihl - 8 : 0;
    } else if (icmp[0] == ICMP_TE || icmp[0] == ICMP_DUR) {
        const u8 *in = icmp + 8;                /* the request quoted: its IP header, then 8 bytes of its ICMP */
        u32 iihl;
        if (n < ihl + 8 + 20)
            return 0;
        iihl = (u32)(in[0] & 15) * 4;
        if (in[9] != IP_PROTO_ICMP || n < ihl + 8 + iihl + 8 || in[iihl] != ICMP_ECHO
            || (u32)(in[iihl + 4] << 8 | in[iihl + 5]) != p->id)
            return 0;
        r.kind = icmp[0] == ICMP_TE ? NET_PING_EXPIRED : NET_PING_UNREACHABLE;
        r.code = icmp[1];
        r.seq = (u16)(in[iihl + 6] << 8 | in[iihl + 7]);
    } else {
        return 0;
    }
    put(p, &r);
    pbuf_free(pb);
    return 1;
}

static void open_fn(void *arg)
{
    struct net_ping *p = arg;
    if (!(p->pcb = raw_new(IP_PROTO_ICMP)))
        return;
    raw_recv(p->pcb, got, p);
}

static void send_fn(void *arg)
{
    struct net_ping *p = arg;
    struct pbuf *pb = pbuf_alloc(PBUF_IP, (u16)(8 + p->size), PBUF_RAM);
    ip_addr_t to;
    u8 *d;
    u32 i;
    p->sent = 0;
    if (!pb)
        return;
    d = pb->payload;                            /* (PBUF_RAM: one piece) */
    d[0] = ICMP_ECHO, d[1] = 0, d[2] = d[3] = 0;
    d[4] = (u8)(p->id >> 8), d[5] = (u8)p->id;
    d[6] = (u8)(p->seq >> 8), d[7] = (u8)p->seq;
    for (i = 0; i < p->size; i++)               /* (Windows' data: abcdefghijklmnopqrstuvw again and again) */
        d[8 + i] = (u8)('a' + i % 23);
    {
        u16 sum = inet_chksum(d, (u16)(8 + p->size));
        d[2] = (u8)sum, d[3] = (u8)(sum >> 8);  /* (inet_chksum's is in network order already) */
    }
    ip_addr_set_ip4_u32(&to, p->to);
    p->pcb->ttl = p->ttl;
    p->sent = raw_sendto(p->pcb, pb, &to) == ERR_OK;
    pbuf_free(pb);
}

static void close_fn(void *arg)
{
    struct net_ping *p = arg;
    if (p->pcb)
        raw_remove(p->pcb);
    p->pcb = 0;
}

struct net_ping *net_ping_open(void)
{
    static u16 ids = 0x4700;
    struct net_ping *p = kmalloc(sizeof *p);
    if (!p)
        return 0;
    memset(p, 0, sizeof *p);
    p->id = ++ids;
    if (net_run(open_fn, p, 1) != 0 || !p->pcb) {
        kfree(p);
        return 0;
    }
    return p;
}

int net_ping_send(struct net_ping *p, u32 ip, u16 seq, u32 size, u8 ttl)
{
    if (size > 1472)
        size = 1472;
    p->to = ip, p->seq = seq, p->size = size, p->ttl = ttl ? ttl : 128;
    if (net_run(send_fn, p, 1) != 0)
        return -1;
    return p->sent ? 0 : -1;
}

int net_ping_take(struct net_ping *p, struct net_ping_reply *r)
{
    if (p->rh == p->rt)
        return 0;
    *r = p->r[p->rh % NREPLY];
    p->rh++;
    return 1;
}

void net_ping_close(struct net_ping *p)
{
    if (!p)
        return;
    net_run(close_fn, p, 1);
    kfree(p);
}
