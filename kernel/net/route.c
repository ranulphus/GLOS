/* The routes GLOS keeps beyond the card's own network and its default gateway (C3c, docs/v1/cli.md): a network
 * reached through another router on the card's network, as Windows' ROUTE ADD and Linux's ip route add give one.
 * lwIP has one gateway a card; its ETHARP_GET_GW hook (lwipopts.h) asks route_gw for a packet bound off the card's
 * network, and the longest prefix matching it wins (GLOS weighs no metrics), the default gateway otherwise. The
 * table is the net thread's (net_run, as all of lwIP): the saved routes are [net] routes' (read again whenever it
 * changes), the others ROUTE ADD's without -p, until GLOS stops. */
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"

#include <string.h>

#include "glos/config.h"
#include "kcfg.h"
#include "kprintf.h"
#include "nic.h"
#include "routefmt.h"

static struct rt_route routes[RT_MAX];
static ip4_addr_t gws[RT_MAX];
static int nroutes;

/* (the net thread's: lwIP's hook) the router for dest, off nf's network; 0: the default gateway */
const ip4_addr_t *route_gw(struct netif *nf, const ip4_addr_t *dest)
{
    u32 d = ip4_addr_get_u32(dest);
    int i, best = -1, blen = -1;
    for (i = 0; i < nroutes; i++) {
        int len;
        if ((d & routes[i].mask) != routes[i].dest
            || !ip4_addr_net_eq(&gws[i], netif_ip4_addr(nf), netif_ip4_netmask(nf)))
            continue;                           /* (a router the card can't reach directly is passed over) */
        if ((len = rt_mask_len(routes[i].mask)) > blen)
            best = i, blen = len;
    }
    return best < 0 ? 0 : &gws[best];
}

static void put(const struct rt_route *r)
{
    routes[nroutes] = *r;
    ip4_addr_set_u32(&gws[nroutes], (u32)r->gw);
    nroutes++;
}

/* (the net thread's) the saved routes made [net] routes' again; ROUTE ADD's own kept */
static void load_fn(void *arg)
{
    static char s[200];
    unsigned long d[RT_MAX], m[RT_MAX], g[RT_MAX];
    unsigned k[RT_MAX];
    struct rt_route keep[RT_MAX];
    int i, n, kept = 0;
    (void)arg;
    for (i = 0; i < nroutes; i++)
        if (!routes[i].saved)
            keep[kept++] = routes[i];
    kcfg_get("net", "routes", s, sizeof s);
    if ((n = cfg_routes(s, d, m, g, k, RT_MAX)) < 0) {
        kprintf("GLOS-WARN net-routes setting=\"%s\" (not routes: none kept)\n", s);
        n = 0;
    }
    nroutes = 0;
    for (i = 0; i < n; i++) {
        struct rt_route r = { d[i], m[i], g[i], k[i], 1 };
        put(&r);
    }
    for (i = 0; i < kept && nroutes < RT_MAX; i++) {
        int j, dup = 0;
        for (j = 0; j < nroutes; j++)
            dup |= routes[j].dest == keep[i].dest && routes[j].mask == keep[i].mask;
        if (!dup)
            put(&keep[i]);
    }
    if (n)
        kprintf("GLOS-NET routes=%d\n", n);
}

void net_routes_load(int wait) { net_run(load_fn, 0, wait); }

void route_load(void) { load_fn(0); }

struct job {
    struct rt_route *r;
    int max, n;
};

static void list_fn(void *arg)
{
    struct job *j = arg;
    for (j->n = 0; j->n < nroutes && j->n < j->max; j->n++)
        j->r[j->n] = routes[j->n];
}

int net_routes(struct rt_route *out, int max)
{
    struct job j = { out, max, 0 };
    return net_run(list_fn, &j, 1) != 0 ? -1 : j.n;
}

static void add_fn(void *arg)
{
    struct job *j = arg;
    int i;
    for (i = 0; i < nroutes; i++)
        if (routes[i].dest == j->r->dest && routes[i].mask == j->r->mask) {
            j->n = -2;
            return;
        }
    if (nroutes == RT_MAX) {
        j->n = -3;
        return;
    }
    put(j->r);
    j->n = 0;
}

int net_route_add(const struct rt_route *r)
{
    struct rt_route c = *r;
    struct job j = { &c, 0, -1 };
    return net_run(add_fn, &j, 1) != 0 ? -1 : j.n;
}

static void del_fn(void *arg)
{
    struct job *j = arg;
    int i, k = 0;
    j->n = 0;
    for (i = 0; i < nroutes; i++) {
        if (routes[i].dest == j->r->dest && (!j->max || routes[i].mask == j->r->mask)) {
            j->n |= routes[i].saved ? 2 : 1;
            continue;
        }
        routes[k] = routes[i], gws[k] = gws[i];
        k++;
    }
    nroutes = k;
}

int net_route_del(unsigned long dest, unsigned long mask, int with_mask)
{
    struct rt_route c = { dest, mask, 0, 0, 0 };
    struct job j = { &c, with_mask, 0 };
    return net_run(del_fn, &j, 1) != 0 ? -1 : j.n;
}
