/* The tables C3c's commands show (docs/v1/cli.md): lwIP's ARP cache (its settled entries) and its TCP and UDP
 * PCBs (GLOS's own and the apps': kernel/net/sock.c's are lwIP's too), copied on the net thread (net_run, as
 * all of lwIP) for the SSH server's commands to print (kernel/net/tabfmt.c). ARP -d empties the cache. */
#include "lwip/etharp.h"
#include "lwip/netif.h"
#include "lwip/priv/tcp_priv.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"

#include <string.h>

#include "nic.h"

struct arp_job {
    struct tf_arp *out;
    int max, n;
};

static void arp_fn(void *arg)
{
    struct arp_job *j = arg;
    size_t i;
    for (i = 0; i < ARP_TABLE_SIZE && j->n < j->max; i++) {
        ip4_addr_t *ip;
        struct netif *nf;
        struct eth_addr *eth;
        if (etharp_get_entry(i, &ip, &nf, &eth)) {
            j->out[j->n].ip = ip4_addr_get_u32(ip);
            memcpy(j->out[j->n].mac, eth->addr, 6);
            j->n++;
        }
    }
}

int net_arp(struct tf_arp *out, int max)
{
    struct arp_job j = { out, max, 0 };
    return net_run(arp_fn, &j, 1) != 0 ? -1 : j.n;
}

static void arp_clear_fn(void *arg)
{
    struct netif *nf;
    (void)arg;
    NETIF_FOREACH(nf)
        etharp_cleanup_netif(nf);
}

int net_arp_clear(void) { return net_run(arp_clear_fn, 0, 1); }

struct conn_job {
    struct tf_conn *out;
    int max, n;
};

static void conn_add(struct conn_job *j, int proto, int state, const ip_addr_t *lip, u16 lport, const ip_addr_t *rip,
                     u16 rport)
{
    struct tf_conn *c;
    if (j->n >= j->max)
        return;
    c = &j->out[j->n++];
    c->proto = (u8)proto, c->state = (u8)state;
    c->lip = lip ? ip4_addr_get_u32(ip_2_ip4(lip)) : 0, c->lport = lport;
    c->rip = rip ? ip4_addr_get_u32(ip_2_ip4(rip)) : 0, c->rport = rport;
}

static void conn_fn(void *arg)
{
    struct conn_job *j = arg;
    struct tcp_pcb_listen *l;
    struct tcp_pcb *p;
    struct udp_pcb *u;
    for (l = tcp_listen_pcbs.listen_pcbs; l; l = l->next)
        conn_add(j, TB_TCP, TB_LISTEN, &l->local_ip, l->local_port, 0, 0);
    for (p = tcp_active_pcbs; p; p = p->next)
        conn_add(j, TB_TCP, p->state, &p->local_ip, p->local_port, &p->remote_ip, p->remote_port);
    for (p = tcp_tw_pcbs; p; p = p->next)
        conn_add(j, TB_TCP, p->state, &p->local_ip, p->local_port, &p->remote_ip, p->remote_port);
    for (u = udp_pcbs; u; u = u->next)
        conn_add(j, TB_UDP, 0, &u->local_ip, u->local_port, (u->flags & UDP_FLAGS_CONNECTED) ? &u->remote_ip : 0,
                 (u->flags & UDP_FLAGS_CONNECTED) ? u->remote_port : 0);
}

int net_conns(struct tf_conn *out, int max)
{
    struct conn_job j = { out, max, 0 };
    return net_run(conn_fn, &j, 1) != 0 ? -1 : j.n;
}
