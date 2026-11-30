/* ARP's, NETSTAT's, ip neigh's and ss's words (C3c, docs/v1/cli.md): the tables as Windows' ARP -a and NETSTAT
 * and Linux's ip neigh and ss print them, from what lwIP holds (kernel/net/nettab.c). Plain C for the kernel and
 * the host's tests (tests/host/tab_test.c). Only numbers: GLOS asks no names back for addresses (NETSTAT's -n is
 * as without it). */
#include "tabfmt.h"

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

static int text_u(char *t, unsigned long v)     /* v in decimal into t: its length */
{
    char r[12];
    int i = 0, k = 0;
    do
        r[i++] = (char)('0' + v % 10);
    while (v /= 10);
    while (i)
        t[k++] = r[--i];
    t[k] = 0;
    return k;
}

static int text_ip(char *t, unsigned long a)
{
    int i, k = 0;
    for (i = 0; i < 4; i++) {
        if (i)
            t[k++] = '.';
        k += text_u(t + k, (a >> (8 * i)) & 0xFF);
    }
    return k;
}

static void pad(struct out *o, const char *s, int width, int right)  /* s in a column of width */
{
    int n = 0;
    while (s[n])
        n++;
    if (right)
        for (; n < width; n++)
            put(o, " ");
    put(o, s);
    if (!right)
        for (; n < width; n++)
            put(o, " ");
}

static void mac_text(char *t, const unsigned char *m, char sep, int upper)
{
    static const char lo[] = "0123456789abcdef", up[] = "0123456789ABCDEF";
    const char *h = upper ? up : lo;
    int i, k = 0;
    for (i = 0; i < 6; i++) {
        if (i)
            t[k++] = sep;
        t[k++] = h[m[i] >> 4];
        t[k++] = h[m[i] & 15];
    }
    t[k] = 0;
}

int tf_arp_a(char *b, int room, unsigned long iface, const struct tf_arp *e, int n)
{
    struct out o = { b, room, 0 };
    char t[32];
    int i;
    if (!n) {
        put(&o, "No ARP Entries Found.\n");
        return o.n;
    }
    text_ip(t, iface);
    put(&o, "\nInterface: "), put(&o, t), put(&o, " --- 0x2\n");
    put(&o, "  Internet Address      Physical Address      Type\n");
    for (i = 0; i < n; i++) {
        put(&o, "  ");
        text_ip(t, e[i].ip), pad(&o, t, 22, 0);
        mac_text(t, e[i].mac, '-', 0), pad(&o, t, 22, 0);
        put(&o, "dynamic\n");
    }
    return o.n;
}

int tf_ip_neigh(char *b, int room, const struct tf_arp *e, int n)
{
    struct out o = { b, room, 0 };
    char t[32];
    int i;
    for (i = 0; i < n; i++) {
        text_ip(t, e[i].ip), put(&o, t), put(&o, " dev eth0 lladdr ");
        mac_text(t, e[i].mac, ':', 0), put(&o, t), put(&o, " REACHABLE\n");
    }
    return o.n;
}

static const char *win_state(int s)
{
    static const char *const n[] = { "CLOSED", "LISTENING", "SYN_SENT", "SYN_RECEIVED", "ESTABLISHED", "FIN_WAIT_1",
                                     "FIN_WAIT_2", "CLOSE_WAIT", "CLOSING", "LAST_ACK", "TIME_WAIT" };
    return s >= 0 && s <= TB_TIME_WAIT ? n[s] : "UNKNOWN";
}

static const char *linux_state(int s)
{
    static const char *const n[] = { "CLOSE", "LISTEN", "SYN-SENT", "SYN-RECV", "ESTAB", "FIN-WAIT-1", "FIN-WAIT-2",
                                     "CLOSE-WAIT", "CLOSING", "LAST-ACK", "TIME-WAIT" };
    return s >= 0 && s <= TB_TIME_WAIT ? n[s] : "UNKNOWN";
}

static void end_text(char *t, unsigned long ip, unsigned port, int star)   /* ip:port; star: "*" for a port of 0 */
{
    int k = text_ip(t, ip);
    t[k++] = ':';
    if (star && !port)
        t[k++] = '*', t[k] = 0;
    else
        text_u(t + k, port);
}

int tf_netstat(char *b, int room, const struct tf_conn *c, int n, int all)
{
    struct out o = { b, room, 0 };
    char t[32];
    int i;
    put(&o, "\nActive Connections\n\n  Proto  Local Address          Foreign Address        State\n");
    for (i = 0; i < n; i++) {
        if (!all && (c[i].proto != TB_TCP || c[i].state == TB_LISTEN))
            continue;                           /* (without -a: connections, no listeners, no UDP) */
        put(&o, "  "), pad(&o, c[i].proto == TB_TCP ? "TCP" : "UDP", 7, 0);
        end_text(t, c[i].lip, c[i].lport, 0), pad(&o, t, 23, 0);
        if (c[i].proto == TB_UDP) {
            if (c[i].rport) {
                end_text(t, c[i].rip, c[i].rport, 0);
                put(&o, t);
            } else {
                put(&o, "*:*");
            }
            put(&o, "\n");
            continue;
        }
        end_text(t, c[i].rip, c[i].rport, 0), pad(&o, t, 23, 0);
        put(&o, win_state(c[i].state)), put(&o, "\n");
    }
    return o.n;
}

int tf_ss(char *b, int room, const struct tf_conn *c, int n, int tcp, int udp, int listening, int all)
{
    struct out o = { b, room, 0 };
    char t[32];
    int i;
    put(&o, "Netid State      Recv-Q Send-Q      Local Address:Port        Peer Address:Port\n");
    for (i = 0; i < n; i++) {
        int listener = c[i].proto == TB_TCP ? c[i].state == TB_LISTEN : !c[i].rport;  /* (a UDP socket: unconnected) */
        if ((c[i].proto == TB_TCP && !tcp) || (c[i].proto == TB_UDP && !udp))
            continue;
        if (!all && (listening ? !listener : listener))
            continue;
        pad(&o, c[i].proto == TB_TCP ? "tcp" : "udp", 6, 0);
        pad(&o, c[i].proto == TB_TCP ? linux_state(c[i].state) : listener ? "UNCONN" : "ESTAB", 11, 0);
        pad(&o, "0", 6, 0), put(&o, " "), pad(&o, "0", 6, 0);
        end_text(t, c[i].lip, c[i].lport, 1), pad(&o, t, 24, 1);
        end_text(t, c[i].rip, c[i].rport, 1), pad(&o, t, 26, 1);
        put(&o, "\n");
    }
    return o.n;
}
