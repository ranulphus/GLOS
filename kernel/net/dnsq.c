/* NSLOOKUP's, host's and dig's DNS queries (C3c, docs/v1/cli.md): lwIP's own resolver gives one address and asks
 * only the servers set, where these show every record and may ask a server named; so a UDP PCB of their own, the
 * net thread's (net_run, as all of lwIP), sends a query (kernel/net/dnsfmt.c makes it) to a server's port 53 (or
 * one said) and keeps the first answer from there for the SSH server's command (kernel/ssh/sshd.c) to take. */
#include "lwip/pbuf.h"
#include "lwip/udp.h"

#include <string.h>

#include "mm.h"
#include "nic.h"

struct net_dns {
    struct udp_pcb *pcb;
    u32 server;
    u16 port;
    volatile int have;                          /* an answer kept (set by the net thread, cleared by take) */
    int n;
    u8 r[512];
    /* the query being sent (the net thread's, while net_run waits) */
    const u8 *q;
    int qn, sent;
};

static void got(void *arg, struct udp_pcb *pcb, struct pbuf *pb, const ip_addr_t *addr, u16_t port)
{
    struct net_dns *d = arg;
    (void)pcb;
    if (!d->have && port == d->port && ip4_addr_get_u32(ip_2_ip4(addr)) == d->server) {
        d->n = pbuf_copy_partial(pb, d->r, sizeof d->r, 0);
        __asm__ volatile("" ::: "memory");      /* (the answer before its flag) */
        d->have = 1;
    }
    pbuf_free(pb);
}

static void open_fn(void *arg)
{
    struct net_dns *d = arg;
    if (!(d->pcb = udp_new()))
        return;
    if (udp_bind(d->pcb, IP_ADDR_ANY, 0) != ERR_OK) {
        udp_remove(d->pcb);
        d->pcb = 0;
        return;
    }
    udp_recv(d->pcb, got, d);
}

static void send_fn(void *arg)
{
    struct net_dns *d = arg;
    struct pbuf *pb = pbuf_alloc(PBUF_TRANSPORT, (u16)d->qn, PBUF_RAM);
    ip_addr_t to;
    d->sent = 0;
    if (!pb)
        return;
    memcpy(pb->payload, d->q, (size_t)d->qn);   /* (PBUF_RAM: one piece) */
    ip_addr_set_ip4_u32(&to, d->server);
    d->sent = udp_sendto(d->pcb, pb, &to, d->port) == ERR_OK;
    pbuf_free(pb);
}

static void close_fn(void *arg)
{
    struct net_dns *d = arg;
    if (d->pcb)
        udp_remove(d->pcb);
    d->pcb = 0;
}

struct net_dns *net_dns_open(void)
{
    struct net_dns *d = kmalloc(sizeof *d);
    if (!d)
        return 0;
    memset(d, 0, sizeof *d);
    if (net_run(open_fn, d, 1) != 0 || !d->pcb) {
        kfree(d);
        return 0;
    }
    return d;
}

int net_dns_send(struct net_dns *d, u32 server, u16 port, const u8 *q, int n)
{
    if (n < 12 || n > 512)
        return -1;
    d->server = server, d->port = port ? port : 53, d->q = q, d->qn = n;
    if (net_run(send_fn, d, 1) != 0)
        return -1;
    return d->sent ? 0 : -1;
}

int net_dns_take(struct net_dns *d, u8 *r, int room)
{
    int n;
    if (!d->have)
        return 0;
    __asm__ volatile("" ::: "memory");
    n = d->n < room ? d->n : room;
    memcpy(r, d->r, (size_t)n);
    d->have = 0;
    return n;                                   /* (an empty datagram: as none) */
}

void net_dns_close(struct net_dns *d)
{
    if (!d)
        return;
    net_run(close_fn, d, 1);
    kfree(d);
}
