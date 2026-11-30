/* ROUTE's, NETSTAT -r's and ip route's words (kernel/net/routefmt.c; C3c): the routes GLOS keeps beyond the
   card's own network and its default gateway, as [net] routes says them (cfg_routes in sdk/config/cfg.c reads
   it), and the tables Windows' ROUTE PRINT and Linux's ip route print. Plain C for the kernel and the host's
   tests. Addresses are lwIP's u32 (the first octet lowest). */
#ifndef GLOS_ROUTEFMT_H
#define GLOS_ROUTEFMT_H

#define RT_MAX 8

struct rt_route {                       /* to dest (mask) through gw */
    unsigned long dest, mask, gw;
    unsigned metric;
    int saved;                          /* in [net] routes (ROUTE -p, ip route, the setting) */
};

struct ipc_view;

/* The saved ones among r, as [net] routes says them ("192.168.5.0/24 10.0.2.9, ..."): its length. */
int rt_text(char *b, int room, const struct rt_route *r, int n);
/* A mask's length (24 for 255.255.255.0), or -1 not a run of ones from the left */
int rt_mask_len(unsigned long mask);
unsigned long rt_len_mask(int len);

/* Windows' ROUTE PRINT (and NETSTAT -r): the card, the routes active, those kept (saved) */
int rt_route_print(char *b, int room, const struct ipc_view *v, const struct rt_route *r, int n);
/* Linux's ip route */
int rt_ip_route(char *b, int room, const struct ipc_view *v, const struct rt_route *r, int n);

#endif
