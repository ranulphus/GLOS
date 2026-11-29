/* The network commands' words (kernel/net/ipconf.c, C3a): IPCONFIG, IPCONFIG /ALL, ip addr and ifconfig for three
 * made-up states of the card's interface (DHCP's address, one by hand, none yet), printed for
 * tests/host/ipconf.out (the Makefile compares them). */
#include <stdio.h>
#include <string.h>

#include "../../kernel/include/ipconf.h"

static unsigned long ip(int a, int b, int c, int d)
{
    return (unsigned long)a | (unsigned long)b << 8 | (unsigned long)c << 16 | (unsigned long)d << 24;
}

static void show(const char *what, const struct ipc_view *v)
{
    char b[2048];
    printf("==== %s: IPCONFIG\n", what);
    ipc_ipconfig(v, 0, b, sizeof b), fputs(b, stdout);
    printf("==== %s: IPCONFIG /ALL\n", what);
    ipc_ipconfig(v, 1, b, sizeof b), fputs(b, stdout);
    printf("==== %s: ip addr\n", what);
    ipc_ip_addr(v, b, sizeof b), fputs(b, stdout);
    printf("==== %s: ifconfig\n", what);
    ipc_ifconfig(v, b, sizeof b), fputs(b, stdout);
}

int main(void)
{
    struct ipc_view v;
    char small[40];
    memset(&v, 0, sizeof v);
    strcpy(v.card, "rtl8029"), strcpy(v.host, "glos");
    memcpy(v.mac, "\x52\x54\x00\x12\x34\x56", 6);
    v.up = v.dhcp = v.bound = 1;
    v.ip = ip(10, 0, 2, 15), v.mask = ip(255, 255, 255, 0), v.gw = ip(10, 0, 2, 2);
    v.dns[0] = ip(10, 0, 2, 3), v.server = ip(10, 0, 2, 2), v.lease = 86400, v.lease_left = 86313;
    v.rx = 120, v.tx = 98;
    show("dhcp", &v);
    v.dhcp = v.bound = 0, v.ip = ip(192, 168, 1, 50), v.mask = ip(255, 255, 255, 128), v.gw = ip(192, 168, 1, 1);
    v.dns[0] = ip(1, 1, 1, 1), v.dns[1] = ip(8, 8, 8, 8), v.server = 0;
    show("by hand", &v);
    memset(&v.up, 0, sizeof v - ((char *)&v.up - (char *)&v));
    v.dhcp = 1;
    show("none yet", &v);
    printf("==== a small buffer: %d, \"%s\"\n", ipc_ip_addr(&v, small, sizeof small), small);
    return 0;
}
