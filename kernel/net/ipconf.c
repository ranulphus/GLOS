/* IPCONFIG's, ip addr's and ifconfig's words (C3a, docs/v1/cli.md): the card's interface as Windows' ipconfig,
 * Linux's ip addr and net-tools' ifconfig show one, from a view of it (ipconf.h). Plain C for the kernel and the
 * host's tests (tests/host/ipconf_test.c). */
#include "ipconf.h"

struct out {
    char *b;
    int room, n;
};

static void put(struct out *o, const char *s)
{
    for (; *s; s++)
        if (o->n < o->room - 1)
            o->b[o->n++] = *s;
    if (o->room)
        o->b[o->n < o->room ? o->n : o->room - 1] = 0;
}

static void putu(struct out *o, unsigned long v)
{
    char t[12];
    int i = 0;
    do
        t[i++] = (char)('0' + v % 10);
    while (v /= 10);
    while (i) {
        char c[2] = { t[--i], 0 };
        put(o, c);
    }
}

static void putip(struct out *o, unsigned long a)
{
    int i;
    for (i = 0; i < 4; i++) {
        if (i)
            put(o, ".");
        putu(o, (a >> (8 * i)) & 0xFF);
    }
}

static void putmac(struct out *o, const unsigned char *m, char sep, int upper)
{
    static const char lo[] = "0123456789abcdef", up[] = "0123456789ABCDEF";
    const char *hex = upper ? up : lo;
    int i;
    for (i = 0; i < 6; i++) {
        char c[4] = { hex[m[i] >> 4], hex[m[i] & 15], 0, 0 };
        if (i) {
            char s[2] = { sep, 0 };
            put(o, s);
        }
        put(o, c);
    }
}

static int bits_of(unsigned long mask)
{
    int n = 0, i;
    for (i = 0; i < 32; i++)
        if (mask >> i & 1)
            n++;
    return n;
}

static unsigned long broadcast(const struct ipc_view *v) { return (v->ip & v->mask) | ~v->mask; }

/* ipconfig's "   Name. . . . : value" lines as Windows lines them up: the dots in the odd columns up to 35, the
   colon in column 37 ("   IPv4 Address. . . ." and "   Subnet Mask . . . .") */
static void row(struct out *o, const char *name)
{
    int n = 3, i;
    put(o, "   ");
    put(o, name);
    for (i = 0; name[i]; i++)
        n++;
    for (; n < 37; n++)
        put(o, n % 2 ? "." : " ");
    put(o, ": ");
}

static void duration(struct out *o, unsigned long s)
{
    if (s >= 86400) {
        putu(o, s / 86400), put(o, " d ");
        s %= 86400;
    }
    putu(o, s / 3600), put(o, " h ");
    putu(o, s / 60 % 60), put(o, " min");
}

int ipc_ipconfig(const struct ipc_view *v, int all, char *b, int room)
{
    struct out o = { b, room, 0 };
    put(&o, "\nGLOS IP Configuration\n\n");
    if (all) {
        row(&o, "Host Name");
        put(&o, v->host), put(&o, "\n");
        row(&o, "IP Routing Enabled");
        put(&o, "No\n\n");
    }
    put(&o, "Ethernet adapter "), put(&o, v->card), put(&o, ":\n\n");
    if (!v->up) {
        row(&o, "Media State");
        put(&o, v->dhcp ? "No address (DHCP asked, no answer yet)\n" : "No address\n");
    }
    if (all) {
        row(&o, "Description");
        put(&o, v->card), put(&o, "\n");
        row(&o, "Physical Address");
        putmac(&o, v->mac, '-', 1), put(&o, "\n");
        row(&o, "DHCP Enabled");
        put(&o, v->dhcp ? "Yes\n" : "No\n");
    }
    if (v->up) {
        row(&o, "IPv4 Address");
        putip(&o, v->ip), put(&o, all ? "(Preferred)\n" : "\n");
        row(&o, "Subnet Mask");
        putip(&o, v->mask), put(&o, "\n");
        if (all && v->dhcp && v->bound) {
            row(&o, "Lease");
            duration(&o, v->lease);
            put(&o, ", ");
            duration(&o, v->lease_left);
            put(&o, " left\n");
        }
        row(&o, "Default Gateway");
        if (v->gw)
            putip(&o, v->gw);
        put(&o, "\n");
        if (all && v->dhcp && v->server) {
            row(&o, "DHCP Server");
            putip(&o, v->server), put(&o, "\n");
        }
    }
    if (all) {
        row(&o, "DNS Servers");
        if (v->dns[0])
            putip(&o, v->dns[0]);
        put(&o, "\n");
        if (v->dns[1]) {
            put(&o, "                                       ");
            putip(&o, v->dns[1]), put(&o, "\n");
        }
    }
    return o.n;
}

int ipc_ip_addr(const struct ipc_view *v, char *b, int room)
{
    struct out o = { b, room, 0 };
    put(&o, "1: eth0: <BROADCAST,MULTICAST,UP");
    put(&o, v->up ? ",LOWER_UP> mtu 1500 state UP\n" : "> mtu 1500 state DOWN\n");
    put(&o, "    link/ether ");
    putmac(&o, v->mac, ':', 0);
    put(&o, " brd ff:ff:ff:ff:ff:ff\n");
    if (v->up) {
        put(&o, "    inet ");
        putip(&o, v->ip), put(&o, "/"), putu(&o, (unsigned long)bits_of(v->mask));
        put(&o, " brd "), putip(&o, broadcast(v));
        put(&o, v->dhcp ? " scope global dynamic eth0\n" : " scope global eth0\n");
        if (v->dhcp && v->bound) {
            put(&o, "       valid_lft "), putu(&o, v->lease_left), put(&o, "sec preferred_lft ");
            putu(&o, v->lease_left), put(&o, "sec\n");
        }
    }
    return o.n;
}

int ipc_ifconfig(const struct ipc_view *v, char *b, int room)
{
    struct out o = { b, room, 0 };
    put(&o, v->up ? "eth0: flags=4163<UP,BROADCAST,RUNNING,MULTICAST>  mtu 1500\n"
                  : "eth0: flags=4099<UP,BROADCAST,MULTICAST>  mtu 1500\n");
    if (v->up) {
        put(&o, "        inet "), putip(&o, v->ip);
        put(&o, "  netmask "), putip(&o, v->mask);
        put(&o, "  broadcast "), putip(&o, broadcast(v)), put(&o, "\n");
    }
    put(&o, "        ether "), putmac(&o, v->mac, ':', 0), put(&o, "  (Ethernet)\n");
    put(&o, "        RX packets "), putu(&o, v->rx), put(&o, "\n");
    put(&o, "        TX packets "), putu(&o, v->tx), put(&o, "\n");
    return o.n;
}
