/* The network commands' words (C3a, docs/v1/cli.md): IPCONFIG's, ip addr's and ifconfig's pictures of the card's
 * interface, from a view of it (plain C, no lwIP: the host's tests draw made-up states). Each address as lwIP keeps
 * one in memory: the first number in the low byte (config.h's cfg_ip4). */
#ifndef IPCONF_H
#define IPCONF_H

struct ipc_view {
    char card[16], host[16];                    /* the card's name (rtl8029, ne2000 ...); GLOS's name on the network */
    unsigned char mac[6];
    int up;                                     /* an address it may use */
    int dhcp;                                   /* asked of DHCP ([net] address = dhcp) */
    int bound;                                  /* ... and DHCP gave one */
    unsigned long ip, mask, gw, dns[2], server; /* 0: none */
    unsigned long lease, lease_left;            /* seconds (DHCP's) */
    unsigned long rx, tx;                       /* frames */
};

int ipc_ipconfig(const struct ipc_view *v, int all, char *b, int room);  /* IPCONFIG [/ALL]: its length */
int ipc_ip_addr(const struct ipc_view *v, char *b, int room);           /* ip addr (show) */
int ipc_ifconfig(const struct ipc_view *v, char *b, int room);          /* ifconfig */

#endif
