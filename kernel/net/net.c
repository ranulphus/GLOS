/* The net thread (urgent class, supervisor.md §7) and lwIP's glue (M3
 * item 3). The card's IRQ masks its line and wakes the thread, which
 * services the card (frames go straight into lwIP), unmasks, and runs
 * lwIP's timers; it sleeps until the next IRQ or timer. lwIP runs with
 * NO_SYS=1 in this thread alone, so nothing else may call it. DHCP brings
 * the interface up (GLOS-NET dhcp). The PC answers to NAME.local (mDNS:
 * lwIP's responder; the name is GLOS.CFG's [net] hostname, or "glos") and
 * offers its SSH server as a service (_ssh._tcp). Under /SELFTEST a TCP echo
 * service listens on port 7, and the responder is asked for its own name
 * with a query made up here (tests/loopa/jobs.py net: SLiRP carries no
 * multicast, so nothing outside can ask).
 *
 * M10: other threads hand the net thread work (net_run: name lookups, SNTP's
 * restarts, apps' connections: kernel/net/sock.c). The clock is set by SNTP (lwIP's
 * client, kernel/core/clock.c), started once DHCP has given an address and
 * GLOS.CFG has been read, and started again when [time] changes. */
#include "lwip/apps/mdns.h"
#include "lwip/apps/sntp.h"
#include "lwip/dns.h"
#include "lwip/dhcp.h"
#include "lwip/prot/dhcp.h"
#include "lwip/etharp.h"
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/tcp.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"

#include <string.h>

#include "glos/bootinfo.h"
#include "glos/config.h"
#include "app.h"
#include "ipconf.h"
#include "clock.h"
#include "io.h"
#include "kcfg.h"
#include "member.h"
#include "lcon.h"
#include "kmod.h"
#include "kprintf.h"
#include "slip.h"
#include "line.h"
#include "nic.h"
#include "sched.h"
#include "sock.h"
#include "sshd.h"
#include "timer.h"
#include "vm.h"

static struct waitq netq = WAITQ("network");
static volatile u8 pending;
static int selftest;
static struct netif nif;
static u8 started;                              /* the thread runs (with a card, or for the cable link alone) */
static u8 txbuf[ETH_MAX];
static const char *hostname = "glos";
static char host_now[16];                       /* (C3a) a name set while GLOS runs (HOSTNAME, [net] hostname) */
static u8 fixed;                                /* (C3a) [net] address is the PC's own, not DHCP's */
static u8 released;                             /* (C3a) IPCONFIG /RELEASE: DHCP stopped until /RENEW */
static u32 dns_set[2];                          /* (C3a) [net] dns (0: DHCP's)*/
static u8 told;                                 /* (C3a) DHCP's address said (status_cb, or dhcp_watch) */
static volatile u8 apply_due;                   /* (C3a) addr_apply queued: changes in a row apply once */
static u32 bound_at;                            /* the tick DHCP gave an address at */
static u8 mdns_asked, mdns_answered;            /* /SELFTEST's question to the responder */
static u32 rng;
static u8 sntp_due = 1;                         /* SNTP to be (re)started when it can be */

/* ---- work for the net thread, from others (lwIP is this thread's alone) */

struct net_work {
    void (*fn)(void *arg);                      /* (set: the slot taken) */
    void *arg;
    volatile u8 done;
    u8 nowait;                                  /* (2026-12-20) nobody waits: work_turn frees the slot */
    struct net_work *next;
};
static struct net_work *work_head, *work_tail;
static struct waitq work_doneq = WAITQ("network");

/* Another thread has work for this one (the ssh thread's output, an app's connection); from any context. */
void net_kick(void)
{
    u32 f;
    __asm__ volatile("pushfl; popl %0; cli" : "=r"(f) :: "memory");
    pending = 1;
    thread_wake(&netq);
    if (f & 0x200)
        sti();
}

/* fn(arg) on the net thread; with wait, once it has run (not from the net thread itself). 0, or -1 without a
   network card. */
int net_run(void (*fn)(void *arg), void *arg, int wait)
{
    static struct net_work pool[16];
    struct net_work *w = 0;
    u32 f, i;
    if (!started)
        return -1;
    f = irq_save();
    for (i = 0; i < 16 && !w; i++)
        if (!pool[i].fn)
            w = &pool[i];
    if (!w) {
        irq_restore(f);
        return -1;
    }
    w->fn = fn, w->arg = arg, w->done = 0, w->nowait = !wait, w->next = 0;
    if (work_tail)
        work_tail->next = w;
    else
        work_head = w;
    work_tail = w;
    irq_restore(f);
    net_kick();
    if (wait) {
        f = irq_save();
        while (!w->done)
            thread_block(&work_doneq);
        w->fn = 0;
        irq_restore(f);
    }
    return 0;
}

static void work_turn(void)
{
    for (;;) {
        struct net_work *w;
        u32 f = irq_save();
        if (!(w = work_head)) {
            irq_restore(f);
            return;
        }
        work_head = w->next;
        if (!work_head)
            work_tail = 0;
        irq_restore(f);
        w->fn(w->arg);
        f = irq_save();
        /* (2026-12-20, Desktop's gate15: PKG's window fetches all said "no network") A no-wait call's slot freed
           here: only a waiter freed one, so each net_run(..., 0) held its slot for good (each DNS lookup's:
           net_lookup_start), and after 16 since the start every net_run failed: connects GLOS_E_NET_DOWN,
           lookups refused, while the net thread's own sshd went on. */
        if (w->nowait)
            w->fn = 0;
        else {
            w->done = 1;
            thread_wake(&work_doneq);
        }
        irq_restore(f);
    }
}

/* ---- SNTP: [time] sntp, server (NAME or ADDRESS, :PORT), interval */

static u32 atoi_k(const char *p)
{
    u32 n = 0;
    while (*p >= '0' && *p <= '9')
        n = n * 10 + (u32)(*p++ - '0');
    return n;
}

static void sntp_start(void)
{
    static char server[64];
    char v[64], *colon;
    sntp_stop();
    sntp_due = 0;
    kcfg_get("time", "interval", v, sizeof v);
    clock_set_interval((u32)atoi_k(v));
    kcfg_get("time", "sntp", v, sizeof v);
    if (strcmp(v, "on"))
        return;
    kcfg_get("time", "server", server, sizeof server);
    clock_sntp_port = 123;
    if ((colon = strchr(server, ':')) != 0) {
        *colon = 0;
        clock_sntp_port = (u16)atoi_k(colon + 1);
    }
    clock_sntp_asked(server);
    sntp_setoperatingmode(SNTP_OPMODE_POLL);
    sntp_setservername(0, server);
    sntp_init();
    kprintf("GLOS-TIME sntp server=%s port=%u\n", server, clock_sntp_port);
}

static void sntp_again(void *arg) { (void)arg; sntp_due = 1; }

/* [time] changed, or glos time sync: SNTP starts again (asking at once) when the network is up. */
void net_sntp_restart(void) { net_run(sntp_again, 0, 0); }

/* ---- names (glos net resolve; apps' in step B). A lookup stays in the pool until lwIP's resolver has done with
   it (it keeps the pointer until an answer or its own time-out), even when its asker has given up. */

#define NLOOK 8
static struct lookup {
    char name[128];
    ip_addr_t addr;
    volatile u8 state;                          /* LK_ */
    volatile u8 abandoned;                      /* nobody waits: free once lwIP has done */
    struct waitq q;
} looks[NLOOK];
enum { LK_FREE, LK_ASKING, LK_FOUND, LK_NOT };

static void found(const char *name, const ip_addr_t *ip, void *arg)
{
    struct lookup *l = arg;
    u32 f = irq_save();
    (void)name;
    if (ip)
        l->addr = *ip;
    l->state = l->abandoned ? LK_FREE : ip ? LK_FOUND : LK_NOT;
    thread_wake(&l->q);
    irq_restore(f);
}

static void dns_mine(void);

static void lookup_start(void *arg)
{
    struct lookup *l = arg;
    err_t e;
    dns_mine();                                 /* ([net] dns's, whatever DHCP's last answer said) */
    e = dns_gethostbyname(l->name, &l->addr, found, l);
    if (e != ERR_INPROGRESS) {
        u32 f = irq_save();
        l->state = l->abandoned ? LK_FREE : e == ERR_OK ? LK_FOUND : LK_NOT;
        thread_wake(&l->q);
        irq_restore(f);
    }
}

/* A lookup of name begun: its number, or -1 (none free, too long, no card). */
int net_lookup_start(const char *name)
{
    u32 f = irq_save(), i;
    if (!nic0 || strlen(name) >= sizeof looks[0].name) {
        irq_restore(f);
        return -1;
    }
    for (i = 0; i < NLOOK && looks[i].state != LK_FREE; i++)
        ;
    if (i == NLOOK) {
        irq_restore(f);
        return -1;
    }
    looks[i].state = LK_ASKING;
    looks[i].abandoned = 0;
    irq_restore(f);
    strcpy(looks[i].name, name);
    if (net_run(lookup_start, &looks[i], 0) != 0) {
        looks[i].state = LK_FREE;
        return -1;
    }
    return (int)i;
}

/* 0 still asking; 1 found (ip set) or -1 not, after which the lookup is free. */
int net_lookup_poll(int i, u8 ip[4])
{
    struct lookup *l = &looks[i];
    u32 a;
    if (l->state == LK_ASKING)
        return 0;
    if (l->state == LK_NOT) {
        l->state = LK_FREE;
        return -1;
    }
    a = ip4_addr_get_u32(ip_2_ip4(&l->addr));
    ip[0] = (u8)a, ip[1] = (u8)(a >> 8), ip[2] = (u8)(a >> 16), ip[3] = (u8)(a >> 24);
    l->state = LK_FREE;
    return 1;
}

/* The asker gives up: freed now, or by the resolver when it has done. */
void net_lookup_drop(int i)
{
    u32 f = irq_save();
    if (looks[i].state == LK_ASKING)
        looks[i].abandoned = 1;
    else
        looks[i].state = LK_FREE;
    irq_restore(f);
}

/* name's IPv4 address (a dotted one is taken as it is), waiting `ms` at most: 0 and ip, or -1. */
int net_resolve(const char *name, u8 ip[4], u32 ms)
{
    u32 until = timer_ticks() + ms * 1024 / 1000, f;
    int i = net_lookup_start(name), r;
    if (i < 0)
        return -1;
    f = irq_save();
    while ((r = net_lookup_poll(i, ip)) == 0 && (s32)(timer_ticks() - until) < 0)
        thread_wait(waitq_named(&looks[i].q, "network"), until);
    irq_restore(f);
    if (r == 0)
        net_lookup_drop(i);
    return r == 1 ? 0 : -1;
}

/* A card, and an address from DHCP. */
int net_up(void) { return (nic0 && bound_at) || slip_up(); }

int net_address(char ip[16], const char **name)
{
    *name = hostname;
    if (nic0 && bound_at) {
        ip4addr_ntoa_r(netif_ip4_addr(&nif), ip, 16);
        return 1;
    }
    return slip_address(ip);                    /* (the cable link's, where that is all there is) */
}

void net_irq(struct trapframe *tf)
{
    (void)tf;
    if (!nic0)
        return;                                 /* (no card the kernel's: none of its interrupts to serve) */
    if (nic0->irq_off) {                        /* (the card quiet, the line open for another's on it) */
        if (!nic0->irq_off(nic0)) {             /* (D4: not its card that asked, another device's on a shared line:
                                                   its interrupts on again, the thread not woken. A device holding
                                                   the line up with nobody serving it woke the net thread for every
                                                   one of a thousand a second, which then never let go: a panic) */
            if (nic0->irq_on)
                nic0->irq_on(nic0);
            return;
        }
    } else {
        vm_kmask(nic0->irq, 1);
    }
    pending = 1;
    thread_wake(&netq);
}

/* ---- lwIP's port */

u32_t sys_now(void) { return (u32_t)(((u64)timer_ticks() * 1000) >> 10); }

void glos_lwip_diag(const char *fmt, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    kprintf("GLOS-LWIP ");
    kvprintf(fmt, ap);
    __builtin_va_end(ap);
}

void glos_lwip_assert(const char *msg, const char *file, int line)
{
    kprintf("GLOS-LWIP assert=\"%s\" at=%s:%d\n", msg, file, line);
    panic("lwip-assert", NULL);
}

/* DHCP transaction ids and TCP initial sequence numbers. Not for keys: the
   entropy pool (M3 item 4) is. */
unsigned int glos_net_rand(void)
{
    if (!rng)
        rng = 0x9E3779B9u ^ (nic0 ? (u32)nic0->mac[3] << 16 | (u32)nic0->mac[4] << 8 | nic0->mac[5] : vm_rd32(0x46C) * 2654435761u);
    rng ^= timer_ticks();
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

/* ---- the interface */

/* /SELFTEST: is this frame the responder's answer, our address for our name?
   (UDP from port 5353 with an A record whose data is the interface's address.) */
static void mdns_watch(const u8 *f, u32 len)
{
    u32 ip = ip4_addr_get_u32(netif_ip4_addr(&nif)), ihl, i;
    if (len < 14 + 20 + 8 + 12 || f[12] != 8 || f[13] != 0 || f[23] != 17)
        return;
    ihl = (f[14] & 15u) * 4;
    if (len < 14 + ihl + 8 + 12 || f[14 + ihl] != 0x14 || f[14 + ihl + 1] != 0xE9 || !(f[14 + ihl + 8 + 2] & 0x80))
        return;                                 /* (not from port 5353, or not a response) */
    for (i = 14 + ihl + 8 + 12; i + 14 <= len; i++)     /* type A, class IN (cache flush or not), TTL, 4 bytes */
        if (f[i] == 0 && f[i + 1] == 1 && (f[i + 2] & 0x7F) == 0 && f[i + 3] == 1 && f[i + 8] == 0 && f[i + 9] == 4
            && !memcmp(f + i + 10, &ip, 4)) {
            mdns_answered = 1;
            kprintf("GLOS-NET mdns answer=ok name=%s.local\n", hostname);
            return;
        }
}

static err_t link_out(struct netif *n, struct pbuf *p)
{
    u16 len = pbuf_copy_partial(p, txbuf, sizeof txbuf, 0);
    (void)n;
    if (mdns_asked && !mdns_answered)
        mdns_watch(txbuf, len);
    if (!nic0)
        return ERR_IF;                          /* (a USB adapter pulled out: U10) */
    return net_send(nic0, txbuf, len) == 0 ? ERR_OK : ERR_IF;
}

int net_send(struct nic *c, const void *f, u32 len)
{
    if (c->send(c, f, len) != 0) {
        c->tx_dropped++;
        return -1;
    }
    c->tx_bytes += len;
    return 0;
}

static err_t nif_init(struct netif *n)
{
    n->name[0] = 'e';
    n->name[1] = 'n';
    n->output = etharp_output;
    n->linkoutput = link_out;
    n->mtu = 1500;
    n->hwaddr_len = 6;
    memcpy(n->hwaddr, nic0->mac, 6);
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET | NETIF_FLAG_LINK_UP | NETIF_FLAG_IGMP;
    netif_set_hostname(n, hostname);
    return ERR_OK;
}

void net_rx(struct nic *c, const u8 *f, u32 len)
{
    struct pbuf *p;
    c->rx_bytes += len;                         /* (its frames: the driver's count, each one passing here) */
    member_card_frame(f, len);                  /* (a cable's far PC that is this network's member: member.c) */
    p = pbuf_alloc(PBUF_RAW, (u16)len, PBUF_POOL);
    if (!p) {
        c->rx_errors++;
        return;
    }
    pbuf_take(p, f, (u16)len);
    if (nif.input(p, &nif) != ERR_OK)
        pbuf_free(p);
}

/* ---- (C3a) the address by hand or by DHCP: GLOS.CFG's [net] address, gateway and dns, applied when the network
   starts and at once when they change (IPCONFIG /SET, ip addr, the Control Panel); IPCONFIG /RENEW and /RELEASE
   (not saved: the next start asks DHCP again) */

/* [net] dns's servers in place of DHCP's, both of them (a second one DHCP gave doesn't stay beside one by hand).
   DHCP sets its own again with every answer, a renewal's too, which changes nothing else that anyone is told
   about: so this is called again before each name is looked up (lookup_start), as well as when the address
   changes. */
static void dns_mine(void)
{
    int i;
    if (!dns_set[0])
        return;
    for (i = 0; i < 2; i++) {
        ip_addr_t s;
        IP_ADDR4(&s, dns_set[i] & 0xFF, dns_set[i] >> 8 & 0xFF, dns_set[i] >> 16 & 0xFF, dns_set[i] >> 24);
        dns_setserver((u8)i, &s);
    }
}

static void say_bound(struct netif *n)  /* ("GLOS-NET dhcp ip=...": the tests wait for it) */
{
    char ip[16], gw[16], mask[16];
    ip4addr_ntoa_r(netif_ip4_addr(n), ip, sizeof ip);
    ip4addr_ntoa_r(netif_ip4_gw(n), gw, sizeof gw);
    ip4addr_ntoa_r(netif_ip4_netmask(n), mask, sizeof mask);
    kprintf("GLOS-NET %s ip=%s gw=%s mask=%s ticks=%u\n", fixed ? "fixed" : "dhcp", ip, gw, mask, timer_ticks());
}

/* DHCP started while the interface keeps an address (by hand until now): when DHCP gives that same one, lwIP
   changes nothing and the status callback isn't called, so this says so (every 250 ms until DHCP answers). */
static void dhcp_watch(void *arg)
{
    (void)arg;
    if (told || fixed || released)
        return;
    if (dhcp_supplied_address(&nif)) {
        told = 1;
        say_bound(&nif);
        dns_mine();
        api2_net_changed();
        return;
    }
    sys_timeout(250, dhcp_watch, 0);
}

static void dhcp_go(void)
{
    told = 0;
    dhcp_start(&nif);
    sys_untimeout(dhcp_watch, 0);
    sys_timeout(250, dhcp_watch, 0);
}

/* DHCP stopped for an address by hand. lwIP's stop sends DHCP's server a release and takes the address away
   first, which ends every connection that uses it (lwIP aborts those when the address changes): an SSH
   session that sets the address it already has by hand (IPCONFIG /SET) would lose itself. So when the address
   stays, DHCP is put out of its bound state first, which lwIP's stop takes as no address of DHCP's to give
   back: the address and its connections stay, and the lease is left to run out (released, the server could
   hand the address to another PC while this one goes on using it). */
static void dhcp_off(u32 keep)
{
    struct dhcp *d = netif_dhcp_data(&nif);
    if (d && keep && dhcp_supplied_address(&nif) && ip4_addr_get_u32(netif_ip4_addr(&nif)) == keep)
        d->state = DHCP_STATE_INIT;
    dhcp_release_and_stop(&nif);
}

/* (the net thread's) */
static void addr_apply(void *arg)
{
    char a[40], g[20], d[40];
    unsigned long ip = 0, mask = 0, gw = 0, l[2] = { 0, 0 };
    int n;
    (void)arg;
    apply_due = 0;                              /* (before the settings are read: a later change queues again) */
    kcfg_get("net", "address", a, sizeof a);
    kcfg_get("net", "gateway", g, sizeof g);
    kcfg_get("net", "dns", d, sizeof d);
    n = cfg_ip4_list(d, l);
    dns_set[0] = n > 0 ? (u32)l[0] : 0, dns_set[1] = n > 1 ? (u32)l[1] : 0;
    if (!strcmp(a, "dhcp")) {
        /* (an address by hand stays until DHCP answers: the same one again keeps its connections) */
        if (fixed || released || !netif_dhcp_data(&nif)) {
            fixed = released = 0;
            dhcp_go();
            kprintf("GLOS-NET address dhcp\n");
        }
    } else {
        ip4_addr_t i, m, w;
        int k;
        if (strcmp(a, "none"))
            cfg_ip4_net(a, &ip, &mask);
        if (g[0])
            cfg_ip4(g, &gw);
        dhcp_off((u32)ip);
        ip4_addr_set_u32(&i, (u32)ip), ip4_addr_set_u32(&m, (u32)mask), ip4_addr_set_u32(&w, (u32)gw);
        fixed = 1, released = 0;
        netif_set_addr(&nif, &i, &m, &w);
        kprintf("GLOS-NET address %s gateway=%s\n", a, g[0] ? g : "none");
        if (!dns_set[0])                        /* (no name servers given: DHCP's are another network's) */
            for (k = 0; k < 2; k++)
                dns_setserver((u8)k, NULL);
        if (!ip)                                /* (none: no address, the status callback not told) */
            bound_at = 0;
    }
    dns_mine();
    api2_net_changed();                         /* (DHCP's or not: the same address may say another thing) */
}

static void renew(void *arg)
{
    (void)arg;
    if (released || !netif_dhcp_data(&nif)) {
        released = 0;
        dhcp_go();
    } else {
        dhcp_renew(&nif);
    }
}

static void release(void *arg)
{
    (void)arg;
    dhcp_release_and_stop(&nif);
    netif_set_addr(&nif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4);
    released = 1;
    bound_at = 0;
    api2_net_changed();
    kprintf("GLOS-NET address released\n");
}

/* IPCONFIG /RENEW (DHCP asked again, or started again after /RELEASE) and /RELEASE: 0; -1 without a card, -2 with
   an address by hand ([net] address isn't dhcp). */
int net_dhcp(int renew_it)
{
    if (!nic0)
        return -1;
    if (fixed)
        return -2;
    return net_run(renew_it ? renew : release, 0, 1);
}

static void host_apply(void *arg)
{
    (void)arg;
    netif_set_hostname(&nif, hostname);
    if (mdns_resp_rename_netif(&nif, hostname) == ERR_OK)
        kprintf("GLOS-NET mdns name=%s.local\n", hostname);
    if (bound_at) {
        char ip[16];
        ip4addr_ntoa_r(netif_ip4_addr(&nif), ip, sizeof ip);
        lcon_network(ip, hostname);
    }
}

/* A [net] setting changed while GLOS runs (kcfg's hook: api2set.c): the address's, the name's, applied now. */
void net_setting_changed(const char *key)
{
    if (!strcmp(key, "address") || !strcmp(key, "gateway") || !strcmp(key, "dns")) {
        /* (IPCONFIG /SET changes three in a row: applied once, with all three) */
        if (nic0 && !apply_due) {
            apply_due = 1;
            if (net_run(addr_apply, 0, 0) != 0)
                apply_due = 0;
        }
    } else if (!strcmp(key, "routes")) {
        net_routes_load(0);                     /* (C3c: route.c) */
    } else if (!strcmp(key, "hostname")) {
        kcfg_get("net", "hostname", host_now, sizeof host_now);
        if (host_now[0])
            hostname = host_now;
        if (nic0)
            net_run(host_apply, 0, 0);
    }
}

/* The card's interface as the network commands show it (ipconf.c). 0, or -1 without a card. */
int net_view(struct ipc_view *v)
{
    struct net_if k;
    const struct dhcp *d;
    u32 i;
    if (net_if_info(&k) != 0)
        return -1;
    memset(v, 0, sizeof *v);
    for (i = 0; k.card[i] && i < sizeof v->card - 1; i++)
        v->card[i] = k.card[i];
    for (i = 0; hostname[i] && i < sizeof v->host - 1; i++)
        v->host[i] = hostname[i];
    memcpy(v->mac, k.mac, 6);
    v->up = k.ip != 0;
    v->dhcp = !fixed;
    v->bound = k.dhcp;
    v->ip = k.ip, v->mask = k.mask, v->gw = k.gw, v->dns[0] = k.dns[0], v->dns[1] = k.dns[1];
    if (dns_set[0])                             /* (a renewal may have put DHCP's back until the next lookup) */
        v->dns[0] = dns_set[0], v->dns[1] = dns_set[1];
    v->lease = k.lease, v->lease_left = k.lease_left;
    v->rx = k.rx, v->tx = k.tx;
    if (!fixed && (d = netif_dhcp_data(&nif)) != 0 && k.dhcp)
        v->server = ip4_addr_get_u32(ip_2_ip4(&d->server_ip_addr));
    return 0;
}

static void status_cb(struct netif *n)
{
    char ip[16];
    api2_net_changed();                         /* (API 2.0's apps: the network's state is another now) */
    if (ip4_addr_isany_val(*netif_ip4_addr(n))) {
        if (bound_at)
            lcon_network(0, hostname);
        bound_at = 0;                           /* (the address went: the lease ran out) */
        return;
    }
    ip4addr_ntoa_r(netif_ip4_addr(n), ip, sizeof ip);
    say_bound(n);
    if (!fixed)
        told = 1;
    dns_mine();                                 /* (DHCP's offer set its servers: [net] dns's come back) */
    bound_at = timer_ticks() | 1;
    lcon_network(ip, hostname);                 /* (the prompt on the PC's own screen says so) */
    {                                           /* the idle screen says the address (vm/vcon.c): a PC with no
                                                   serial cable is found by it */
        u32 f = irq_save();
        vm.notice_due = 1;
        vm_kick();
        irq_restore(f);
    }
}

/* /SELFTEST: a question for NAME.local's address, as if from the gateway to
   mDNS's group, handed to the stack as a received frame. The answer is seen
   on its way out (mdns_watch). */
static void mdns_ask(void)
{
    static u8 f[14 + 20 + 8 + 12 + 40];
    static const u8 head[14 + 20] = { 0x01, 0x00, 0x5E, 0x00, 0x00, 0xFB, 0x52, 0x55, 0x0A, 0x00, 0x02, 0x02, 0x08, 0x00,
                                      0x45, 0x00, 0, 0, 0x12, 0x34, 0, 0, 0xFF, 17, 0, 0, 10, 0, 2, 2, 224, 0, 0, 251 };
    u32 n = 14 + 20 + 8 + 12, l = (u32)strlen(hostname), sum = 0, i, ip, udp;
    memcpy(f, head, sizeof head);
    f[n - 12 + 5] = 1;                          /* one question */
    f[n++] = (u8)l;
    memcpy(f + n, hostname, l);
    n += l;
    memcpy(f + n, "\005local\0\0\001\0\001", 11);     /* .local, type A, class IN */
    n += 11;
    ip = n - 14;
    udp = ip - 20;
    f[16] = (u8)(ip >> 8), f[17] = (u8)ip;
    f[34] = 0x14, f[35] = 0xE9, f[36] = 0x14, f[37] = 0xE9;     /* ports 5353; no UDP checksum */
    f[38] = (u8)(udp >> 8), f[39] = (u8)udp;
    for (i = 14; i < 34; i += 2)
        sum += ((u32)f[i] << 8) | f[i + 1];
    sum = (sum & 0xFFFF) + (sum >> 16);
    sum = ~((sum & 0xFFFF) + (sum >> 16));
    f[24] = (u8)(sum >> 8), f[25] = (u8)sum;
    mdns_asked = 1;
    net_rx(nic0, f, n);
    nic0->rx_bytes -= n;                        /* (no frame of the card's) */
}

/* ---- /SELFTEST: TCP echo on port 7; the connection closes after a line */

static err_t echo_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    struct pbuf *q;
    int line = 0;
    (void)arg;
    (void)err;
    if (!p) {
        tcp_close(pcb);
        return ERR_OK;
    }
    tcp_recved(pcb, p->tot_len);
    for (q = p; q; q = q->next) {
        tcp_write(pcb, q->payload, q->len, TCP_WRITE_FLAG_COPY);
        if (memchr(q->payload, '\n', q->len))
            line = 1;
    }
    kprintf("GLOS-NET echo bytes=%u\n", p->tot_len);
    pbuf_free(p);
    if (line)
        tcp_close(pcb);                         /* after what was written */
    else
        tcp_output(pcb);
    return ERR_OK;
}

static err_t echo_accept(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)arg;
    (void)err;
    tcp_recv(pcb, echo_recv);
    return ERR_OK;
}

static void echo_start(void)
{
    struct tcp_pcb *pcb = tcp_new();
    if (!pcb || tcp_bind(pcb, IP_ADDR_ANY, 7) != ERR_OK || !(pcb = tcp_listen(pcb)))
        kprintf("GLOS-NET error=echo-listen\n");
    else
        tcp_accept(pcb, echo_accept);
}

/* The card's interface: its address asked of DHCP, its name said by mDNS. */
static u8 eth_added;

static void eth_up(void)
{
    eth_added = 1;
    netif_add(&nif, NULL, NULL, NULL, NULL, nif_init, ethernet_input);
    netif_set_default(&nif);
    netif_set_status_callback(&nif, status_cb);
    netif_set_up(&nif);
    addr_apply(0);                              /* (C3a: [net] address, DHCP's by default) */
    route_load();                               /* (C3c: [net] routes) */
    mdns_resp_init();
    if (mdns_resp_add_netif(&nif, hostname) != ERR_OK
        || mdns_resp_add_service(&nif, hostname, "_ssh", DNSSD_PROTO_TCP, 22, NULL, NULL) < 0)
        kprintf("GLOS-NET error=mdns\n");
    else
        kprintf("GLOS-NET mdns name=%s.local\n", hostname);
}

/* ---- the thread */

static volatile u8 stuck_test;                  /* glos stuck (the suites', under /SELFTEST): this thread goes round
                                                   for ever from its next turn, for the scheduler's watch to find */
void net_stuck_test(void)
{
    stuck_test = 1;
    net_kick();
}

unsigned char *glos_lwip_heap;                  /* (lwipopts.h: lwIP's heap, kmalloc's) */

/* (U9) The cable link as it is wanted ([net] cable, glos net ...): its port may be a USB adapter's COM number
   (line.c), which comes after the network starts (USB finds it later), or goes and comes back. Looked at every two
   seconds: a link whose adapter was pulled out stopped; a wanted one that isn't up started once its COM number is
   an adapter's again (after a failed try, not again for half a minute: a machine may hold the line). */
static u32 want_role, want_com, want_baud;
static u32 watch_quiet;
static u32 usb_watch_t0;                        /* ([net] card = usb, U10: usb_card_watch, below) */
static void usb_card_watch(void *arg);

static void cable_watch(void *arg)
{
    (void)arg;
    if (slip_line_gone()) {
        kprintf("GLOS-NET cable lost com=%u why=usb-gone\n", want_com);
        slip_stop();
        member_links(nic0 ? &nif : 0, slip_netif(1));
        api2_net_changed();
    } else if (watch_quiet) {
        watch_quiet--;
    } else if (want_role && !slip_up() && want_com >= 1 && want_com <= 4 && line_com(want_com) > 0) {
        if (slip_start(want_role, want_com, want_baud, !nic0) == 0) {
            member_links(nic0 ? &nif : 0, slip_netif(1));
            api2_net_changed();
        } else {
            watch_quiet = 15;
        }
    }
    sys_timeout(2000, cable_watch, 0);
}

static void net_thread(void *arg)
{
    u32 ms, deadline, rested = timer_ticks();
    (void)arg;
    /* (lwIP's heap: pages of the DMA window, mapped for good, so neither the kernel's image (d6034cab) nor its heap:
       128 KB more in the kernel's 4 MB heap left no room for a VNC viewer's whole-screen update at 16 bits, one
       kmalloc of about 1.3 MB, and the viewer got nothing (loopa-vnc's bf6-g200-16, 2026-12-08). The heap only if
       the window is full.) */
    {
        u32 phys;
        int dma = (glos_lwip_heap = dma_alloc((GLOS_LWIP_HEAP_BYTES + 4095) / 4096, &phys)) != 0;

        if (!dma && !(glos_lwip_heap = kmalloc(GLOS_LWIP_HEAP_BYTES))) {
            kprintf("GLOS-NET off reason=no-memory heap=%u\n", (u32)GLOS_LWIP_HEAP_BYTES);
            thread_exit();
        }
        kprintf("GLOS-NET heap=%s kb=%u dma_window_kb=%u\n", dma ? "dma" : "kernel", (u32)GLOS_LWIP_HEAP_BYTES / 1024,
                mm_dma_used() * 4);
    }
    lwip_init();
    if (nic0)                                   /* (a PC with no card GLOS drives has the cable link alone) */
        eth_up();
    if (selftest)
        echo_start();
    sshd_net_start(net_kick);
    if (vm.bi->cable_role) {                    /* [net] cable (docs/cable.md) */
        want_role = vm.bi->cable_role, want_com = vm.bi->cable_com, want_baud = vm.bi->cable_baud;
        slip_start(vm.bi->cable_role, vm.bi->cable_com, vm.bi->cable_baud, !nic0);
    }
    member_links(nic0 ? &nif : 0, slip_netif(1));
    sys_timeout(2000, cable_watch, 0);
    if (vm.bi->flags & BI_F_USBCARD) {          /* ([net] card = usb: the PC's own card if no adapter does, U10) */
        usb_watch_t0 = timer_ticks();
        sys_timeout(1000, usb_card_watch, 0);
    }
    for (;;) {
        ms = sys_timeouts_sleeptime();
        if (ms > 60000)
            ms = 60000;
        deadline = timer_ticks() + (ms * 1024 + 999) / 1000 + 1;
        cli();
        if (!pending) {
            thread_wait(&netq, deadline);
            rested = timer_ticks();
        }
        pending = 0;
        sti();
        if ((s32)(timer_ticks() - rested) > 100) {      /* a tenth of a second with something to do at every turn
                                                           (a flood of frames, a card that asks without end):
                                                           this thread outranks every other, so it lets them
                                                           have a turn. The card's ring may fill meanwhile:
                                                           what cannot be kept up with is lost either way. */
            thread_sleep_until(timer_ticks() + 10);
            rested = timer_ticks();
        }
        while (stuck_test)
            ;
        if (nic0) {
            nic0->service(nic0);
            cli();
            if (nic0->irq_on)
                nic0->irq_on(nic0);
            else if (nic0->irq)                 /* (a USB adapter has none: U10) */
                vm_kmask(nic0->irq, 0);
            sti();
        }
        slip_turn();
        member_turn();
        work_turn();
        sys_check_timeouts();
        if (sntp_due && bound_at && kcfg_loaded())
            sntp_start();
        clock_second();
        sshd_net_poll();
        sock_net_poll();
        /* What this PC has sent to itself (127.0.0.1, its own address) is taken in; what that sends in its turn
           (the answers) waits for the next turn, which then comes at once. */
        netif_poll_all();
        {
            struct netif *n;
            NETIF_FOREACH(n)
                if (n->loop_first)
                    pending = 1;
        }
        if (selftest && nic0 && bound_at && !mdns_asked && timer_ticks() - bound_at > 3 * 1024)
            mdns_ask();                         /* (the responder has probed for its name by then) */
    }
}

void net_report(void)
{
    char ip[16];
    if (slip_up()) {                            /* (the cable link's counts too: its overruns tell a busy kernel) */
        static char b[256];
        u32 n = slip_stat(b, sizeof b), i, at = 0;
        for (i = 0; i < n; i++)
            if (b[i] == '\n') {
                b[i] = 0;
                kprintf("GLOS-NET %s\n", b + at);
                at = i + 1;
            }
    }
    if (!nic0)
        return;
    ip4addr_ntoa_r(netif_ip4_addr(&nif), ip, sizeof ip);
    kprintf("GLOS-NET card=%s ip=%s rx=%u tx=%u rx_errors=%u overruns=%u\n", nic0->name, ip, nic0->rx_frames,
            nic0->tx_frames, nic0->rx_errors, nic0->overruns);
}

/* glos net (lines) and glos stat (a JSON object, or null). */
u32 net_stat(char *buf, u32 max, int json)
{
    char ip[16], gw[16], mask[16];
    if (!nic0 && slip_address(ip))              /* the cable link alone */
        return json ? (u32)ksnprintf(buf, max, "{\"card\":\"cable\",\"ip\":\"%s\",\"rx\":0,\"tx\":0,\"rx_errors\":0,"
                                     "\"overruns\":0}", ip)
               : (u32)ksnprintf(buf, max, "no network card\n") + slip_stat(buf + 16, max - 16);
    if (!nic0)
        return (u32)ksnprintf(buf, max, json ? "null" : "no network card\n");
    ip4addr_ntoa_r(netif_ip4_addr(&nif), ip, sizeof ip);
    ip4addr_ntoa_r(netif_ip4_gw(&nif), gw, sizeof gw);
    ip4addr_ntoa_r(netif_ip4_netmask(&nif), mask, sizeof mask);
    if (json)
        return (u32)ksnprintf(buf, max, "{\"card\":\"%s\",\"ip\":\"%s\",\"rx\":%u,\"tx\":%u,\"rx_errors\":%u,\"overruns\":%u}",
                              nic0->name, ip, nic0->rx_frames, nic0->tx_frames, nic0->rx_errors, nic0->overruns);
    {
        char dns[16];
        ip4addr_ntoa_r(ip_2_ip4(dns_getserver(0)), dns, sizeof dns);
        return (u32)ksnprintf(buf, max, "card=%s io=%04x irq=%u mac=%02x:%02x:%02x:%02x:%02x:%02x\n"
                              "ip=%s mask=%s gw=%s dns=%s\nrx=%u tx=%u rx_errors=%u overruns=%u\nsockets=%u\n",
                              nic0->name, nic0->base, nic0->irq, nic0->mac[0], nic0->mac[1], nic0->mac[2], nic0->mac[3],
                              nic0->mac[4], nic0->mac[5], ip, mask, gw, dns, nic0->rx_frames, nic0->tx_frames,
                              nic0->rx_errors, nic0->overruns, sock_count())
               + slip_stat(buf + strlen(buf), max - (u32)strlen(buf))
               + member_stat(buf + strlen(buf), max - (u32)strlen(buf));
    }
}

/* The cable's interface has an address of the network at its far end (slip.c: this PC is a member there, by
   the far PC's doing: member.c), or has lost it. The clock's server, the names and the apps hear of it as of a
   card's address. */
static u8 cable_named;                  /* the .local name's responder is on the cable's interface */

void net_cable_gone(struct netif *n)
{
    if (cable_named) {
        mdns_resp_remove_netif(n);
        cable_named = 0;
    }
}

void net_cable_member(struct netif *n, int on)
{
    api2_net_changed();
    bound_at = on ? timer_ticks() | 1 : nic0 ? bound_at : 0;
    if (on && !cable_named && !nic0) {          /* (its name on that network: the responder on the cable) */
        cable_named = 1;
        mdns_resp_init();
        if (mdns_resp_add_netif(n, hostname) != ERR_OK
            || mdns_resp_add_service(n, hostname, "_ssh", DNSSD_PROTO_TCP, 22, NULL, NULL) < 0)
            kprintf("GLOS-NET error=mdns\n");
        else
            kprintf("GLOS-NET mdns name=%s.local\n", hostname);
    }
    if (on) {
        char ip[16];
        ip4addr_ntoa_r(netif_ip4_addr(n), ip, sizeof ip);
        lcon_network(ip, hostname);
    }
}

/* API 2.0's NET STATE. Read from an app's thread: a word at a time, as glos net reads them. */
int net_if_info(struct net_if *o)
{
    const struct dhcp *d;
    u32 i;
    if (!nic0)
        return -1;
    memset(o, 0, sizeof *o);
    for (i = 0; nic0->name[i] && i < sizeof o->card - 1; i++)
        o->card[i] = nic0->name[i];
    for (i = 0; hostname[i] && i < sizeof o->host - 1; i++)
        o->host[i] = hostname[i];
    memcpy(o->mac, nic0->mac, 6);
    o->up = bound_at != 0;
    o->ip = ip4_addr_get_u32(netif_ip4_addr(&nif));
    o->mask = ip4_addr_get_u32(netif_ip4_netmask(&nif));
    o->gw = ip4_addr_get_u32(netif_ip4_gw(&nif));
    o->dns[0] = ip4_addr_get_u32(ip_2_ip4(dns_getserver(0)));
    o->dns[1] = ip4_addr_get_u32(ip_2_ip4(dns_getserver(1)));
    if ((d = netif_dhcp_data(&nif)) != 0 && o->up) {
        u32 used = (u32)d->lease_used * DHCP_COARSE_TIMER_SECS;
        o->dhcp = 1;
        o->lease = d->offered_t0_lease;
        o->lease_left = used < o->lease ? o->lease - used : 0;
    }
    o->rx = nic0->rx_frames, o->tx = nic0->tx_frames, o->rx_errors = nic0->rx_errors, o->overruns = nic0->overruns;
    o->rx_bytes = nic0->rx_bytes, o->tx_bytes = nic0->tx_bytes;
    o->tx_errors = nic0->tx_dropped, o->drops = nic0->overruns;  /* (2.38: a frame the card refused or failed to send
                                                   is a send error, apart from what arrived with no room for it) */
    o->io = nic0->base, o->irq = nic0->irq ? nic0->irq : 0xFF;
    o->speed = nic0->speed, o->duplex = nic0->duplex, o->link = nic0->link;
    return 0;
}

/* For GLOS_FN_STAT (M9): the address, the frames each way, the card's name; 0, or -1 without a card. */
int net_counts(u8 ip[4], u32 *rx, u32 *tx, char *card, u32 room)
{
    u32 a, i;
    if (!nic0)
        return -1;
    a = ip4_addr_get_u32(netif_ip4_addr(&nif));
    ip[0] = (u8)a, ip[1] = (u8)(a >> 8), ip[2] = (u8)(a >> 16), ip[3] = (u8)(a >> 24);
    *rx = nic0->rx_frames;
    *tx = nic0->tx_frames;
    for (i = 0; nic0->name[i] && i < room - 1; i++)
        card[i] = nic0->name[i];
    card[i] = 0;
    return 0;
}

/* glos net server|client COMn [BAUD], glos net cable off (the net thread's, by net_run): the link's state
   changed while GLOS runs. arg: role << 28 | port << 20 | baud (port: 1 to 4 a COM port, 17 to 19 an LPT); role
   0: off. */
static int cable_result;

static void cable_set(void *arg)
{
    u32 a = (u32)arg;
    want_role = a >> 28, want_com = (a >> 20) & 0xFF, want_baud = a & 0xFFFFF;
    slip_stop();
    cable_result = a >> 28 ? slip_start(a >> 28, (a >> 20) & 0xFF, a & 0xFFFFF, !nic0) : 0;
    member_links(nic0 ? &nif : 0, slip_netif(1));
    api2_net_changed();
}

int net_cable(u32 role, u32 com, u32 baud)
{
    if (net_run(cable_set, (void *)(role << 28 | (com & 0xFF) << 20 | (baud & 0xFFFFF)), 1) != 0)
        return -4;                              /* (no network thread: GLOS.CFG's [net] cable starts one) */
    return cable_result;
}

/* ---- (U10) a card that comes after start-up (a USB network adapter, kernel/drv/usbnet.c) and goes */

static struct nic *volatile arriving;
static void (*gone_release)(struct nic *n);

static u32 usb_card_at;                         /* ([net] card = usb) when a USB adapter became the card */

/* (the net thread's) nic0's interface up: made the first time, else up again with DHCP asked again */
static void card_up(struct nic *n)
{
    if (!eth_added)
        eth_up();                               /* (its interface made: DHCP, mDNS, as a PCI card's at start) */
    else {                                      /* (the interface a card before had: up again, DHCP asked again) */
        memcpy(nif.hwaddr, n->mac, 6);
        netif_set_up(&nif);
        netif_set_link_up(&nif);
        released = 1;
        addr_apply(0);
    }
    member_links(&nif, slip_netif(1));
    api2_net_changed();
}

static void card_arrive(void *arg)
{
    struct nic *n = arg;

    nic0 = n;
    arriving = 0;
    usb_card_at = timer_ticks() | 1;
    card_up(n);
    kprintf("GLOS-NET card=%s arrived mac=%02x:%02x:%02x:%02x:%02x:%02x\n", n->name, n->mac[0], n->mac[1], n->mac[2],
            n->mac[3], n->mac[4], n->mac[5]);
}

/* ([net] card = usb, U10) The USB adapter is the card; the PC's own instead if none has come a minute after the
   start, or if the one that came has no address two minutes after it came: a bench reached by its network alone
   stays reachable through a test of an adapter. Looked at every second until one of them has an address. */
static void usb_card_watch(void *arg)
{
    const char *why = 0;

    (void)arg;
    if (nic0 && nic0->irq) {
        kmod_net_settled();                     /* (loadable drivers: their pack wanted no more) */
        return;                                 /* (the PC's own card already: the watch is over) */
    }
    if (nic0 && (bound_at || fixed)) {
        kmod_net_settled();
        return;                                 /* (the adapter has its address) */
    }
    if (!nic0 && timer_ticks() - usb_watch_t0 >= 60u * 1024u)
        why = "no-usb-card";
    else if (nic0 && timer_ticks() - usb_card_at >= 120u * 1024u)
        why = "usb-no-address";
    if (!why) {
        sys_timeout(1000, usb_card_watch, 0);
        return;
    }
    kprintf("GLOS-NET fallback why=%s (the PC's own card instead)\n", why);
    if (nic0) {                                 /* (the adapter let go, not freed: its driver still has it) */
        if (netif_dhcp_data(&nif))
            dhcp_release_and_stop(&nif);
        netif_set_link_down(&nif);
        netif_set_down(&nif);
        nic0 = 0;
    }
    if (nic_probe_own() == 0 && nic0)
        card_up(nic0);
    kmod_net_settled();                         /* (the fallback's probe made: the pack wanted no more) */
}

static void card_gone(void *arg)
{
    struct nic *n = arg;

    if (nic0 == n) {
        if (netif_dhcp_data(&nif))
            dhcp_release_and_stop(&nif);        /* (its release can't go: the card's send refuses) */
        netif_set_link_down(&nif);
        netif_set_down(&nif);
        nic0 = 0;
        bound_at = 0;
        member_links(0, slip_netif(1));
        api2_net_changed();
        kprintf("GLOS-NET card gone=%s rx=%u tx=%u\n", n->name, n->rx_frames, n->tx_frames);
    }
    if (gone_release)
        gone_release(n);
}

/* (loadable drivers, K2) nic0 claimed after the start, in kmod's thread: the network started for it, or, running
   already for a cable link, its interface brought up and joined to the cable's as a USB adapter's is (card_arrive). */
int net_card_late(int selftest)
{
    if (!nic0)
        return -1;
    if (!started) {
        net_start(selftest);
        return 0;
    }
    return net_run(card_arrive, nic0, 0);
}

int net_card_arrive(struct nic *n)
{
    u32 f;

    if (vm.bi->flags & BI_F_NOCARD)
        return -1;                              /* ([net] card = off: none, a USB adapter's neither) */
    f = irq_save();
    if (nic0 || arriving) {
        irq_restore(f);
        return -1;
    }
    arriving = n;
    irq_restore(f);
    if (!started) {                             /* (no PCI card, no cable: the thread started for it, which brings up
                                                   nic0's interface as it starts) */
        nic0 = n;
        arriving = 0;
        net_start((vm.bi->flags & BI_F_SELFTEST) != 0);
        return 0;
    }
    if (net_run(card_arrive, n, 0) != 0) {
        arriving = 0;
        return -1;
    }
    return 0;
}

void net_card_gone(struct nic *n, void (*release)(struct nic *n))
{
    gone_release = release;
    if (!started || net_run(card_gone, n, 0) != 0)
        release(n);
}

void net_start(int st)
{
    started = 1;
    selftest = st;
    if (vm.bi->hostname[0])
        hostname = vm.bi->hostname;
    thread_create("net", PRIO_URGENT, net_thread, NULL);
}
