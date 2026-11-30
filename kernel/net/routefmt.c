/* ROUTE PRINT's, NETSTAT -r's and ip route's words (C3c, docs/v1/cli.md): the card's own routes (its network, its
 * address, the broadcast, the default gateway), loopback's, and those GLOS keeps beyond them (kernel/net/route.c),
 * as Windows' ROUTE PRINT and Linux's ip route print them; and the saved ones as [net] routes says them. Plain C
 * for the kernel and the host's tests (tests/host/route_test.c). GLOS weighs no metrics: the longest prefix wins,
 * and a route's metric is shown as it was given (1 unsaid; the card's own routes 1). */
#include "ipconf.h"
#include "routefmt.h"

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

static int text_u(char *t, unsigned long v)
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

static void right(struct out *o, const char *s, int width)
{
    int n = 0;
    while (s[n])
        n++;
    for (; n < width; n++)
        put(o, " ");
    put(o, s);
}

static unsigned long swap(unsigned long a)     /* lwIP's order and the address's own, either way */
{
    return (a & 0xFF) << 24 | (a & 0xFF00) << 8 | (a >> 8 & 0xFF00) | (a >> 24 & 0xFF);
}

unsigned long rt_len_mask(int len)
{
    return len <= 0 ? 0 : swap(len >= 32 ? 0xFFFFFFFFul : (0xFFFFFFFFul << (32 - len)) & 0xFFFFFFFFul);
}

int rt_mask_len(unsigned long mask)
{
    int len;
    for (len = 0; len <= 32; len++)
        if (rt_len_mask(len) == mask)
            return len;
    return -1;
}

int rt_text(char *b, int room, const struct rt_route *r, int n)
{
    struct out o = { b, room, 0 };
    char t[20];
    int i, any = 0;
    if (room)
        b[0] = 0;
    for (i = 0; i < n; i++) {
        if (!r[i].saved)
            continue;
        if (any++)
            put(&o, ", ");
        text_ip(t, r[i].dest), put(&o, t), put(&o, "/");
        text_u(t, (unsigned long)rt_mask_len(r[i].mask)), put(&o, t), put(&o, " ");
        text_ip(t, r[i].gw), put(&o, t);
        if (r[i].metric > 1)
            put(&o, " metric "), text_u(t, r[i].metric), put(&o, t);
    }
    return o.n;
}

struct row {
    unsigned long dest, mask, gw, iface;        /* gw 0: on-link */
    unsigned metric;
};

static void row_add(struct row *w, int *n, unsigned long dest, unsigned long mask, unsigned long gw,
                    unsigned long iface, unsigned metric)
{
    w[*n].dest = dest, w[*n].mask = mask, w[*n].gw = gw, w[*n].iface = iface, w[*n].metric = metric;
    (*n)++;
}

int rt_route_print(char *b, int room, const struct ipc_view *v, const struct rt_route *r, int n)
{
    static const char bar[] = "===========================================================================\n";
    struct out o = { b, room, 0 };
    struct row w[RT_MAX + 8];
    char t[40];
    int rows = 0, i, j, kept = 0;
    unsigned long lo = 0x0100007Ful;            /* 127.0.0.1 */
    put(&o, bar), put(&o, "Interface List\n");
    if (v->card[0]) {
        static const char hex[] = "0123456789abcdef";
        put(&o, "  2...");
        for (i = 0; i < 6; i++) {
            char h[4] = { hex[v->mac[i] >> 4], hex[v->mac[i] & 15], ' ', 0 };
            put(&o, h);
        }
        put(&o, "......"), put(&o, v->card), put(&o, "\n");
    }
    put(&o, "  1...........................Software Loopback Interface 1\n"), put(&o, bar);
    put(&o, "\nIPv4 Route Table\n"), put(&o, bar), put(&o, "Active Routes:\n");
    put(&o, "Network Destination        Netmask          Gateway       Interface  Metric\n");
    if (v->up && v->ip) {
        if (v->gw)
            row_add(w, &rows, 0, 0, v->gw, v->ip, 1);
        row_add(w, &rows, v->ip & v->mask, v->mask, 0, v->ip, 1);
        row_add(w, &rows, v->ip, 0xFFFFFFFFul, 0, v->ip, 1);
        if (v->mask != 0xFFFFFFFFul)
            row_add(w, &rows, (v->ip & v->mask) | (~v->mask & 0xFFFFFFFFul), 0xFFFFFFFFul, 0, v->ip, 1);
        for (i = 0; i < n && rows < RT_MAX + 7; i++)
            row_add(w, &rows, r[i].dest, r[i].mask, r[i].gw, v->ip, r[i].metric ? r[i].metric : 1);
    }
    row_add(w, &rows, 0x7F, 0xFF, 0, lo, 1);
    row_add(w, &rows, lo, 0xFFFFFFFFul, 0, lo, 1);
    for (i = 1; i < rows; i++)                  /* by destination, as Windows lists them */
        for (j = i; j > 0 && (swap(w[j].dest) < swap(w[j - 1].dest)
                              || (w[j].dest == w[j - 1].dest && swap(w[j].mask) < swap(w[j - 1].mask))); j--) {
            struct row k = w[j];
            w[j] = w[j - 1], w[j - 1] = k;
        }
    for (i = 0; i < rows; i++) {
        text_ip(t, w[i].dest), right(&o, t, 17);
        text_ip(t, w[i].mask), right(&o, t, 17);
        if (w[i].gw)
            text_ip(t, w[i].gw), right(&o, t, 17);
        else
            right(&o, "On-link", 16);           /* (Windows' On-link stands a column left of the addresses) */
        text_ip(t, w[i].iface), right(&o, t, w[i].gw ? 17 : 18);
        text_u(t, w[i].metric), right(&o, t, 7);
        put(&o, "\n");
    }
    put(&o, bar), put(&o, "Persistent Routes:\n");
    for (i = 0; i < n; i++)
        if (r[i].saved) {
            if (!kept++)
                put(&o, "  Network Address          Netmask  Gateway Address  Metric\n");
            text_ip(t, r[i].dest), right(&o, t, 17);
            text_ip(t, r[i].mask), right(&o, t, 17);
            text_ip(t, r[i].gw), right(&o, t, 17);
            text_u(t, r[i].metric ? r[i].metric : 1), right(&o, t, 8);
            put(&o, "\n");
        }
    if (!kept)
        put(&o, "  None\n");
    put(&o, bar);
    return o.n;
}

int rt_ip_route(char *b, int room, const struct ipc_view *v, const struct rt_route *r, int n)
{
    struct out o = { b, room, 0 };
    char t[40];
    int i;
    if (room)
        b[0] = 0;
    if (!v->up || !v->ip)
        return 0;
    if (v->gw)
        text_ip(t, v->gw), put(&o, "default via "), put(&o, t), put(&o, " dev eth0\n");
    text_ip(t, v->ip & v->mask), put(&o, t), put(&o, "/");
    text_u(t, (unsigned long)rt_mask_len(v->mask)), put(&o, t), put(&o, " dev eth0 proto kernel scope link src ");
    text_ip(t, v->ip), put(&o, t), put(&o, "\n");
    for (i = 0; i < n; i++) {
        text_ip(t, r[i].dest), put(&o, t), put(&o, "/");
        text_u(t, (unsigned long)rt_mask_len(r[i].mask)), put(&o, t), put(&o, " via ");
        text_ip(t, r[i].gw), put(&o, t), put(&o, " dev eth0");
        if (r[i].metric > 1)
            put(&o, " metric "), text_u(t, r[i].metric), put(&o, t);
        put(&o, "\n");
    }
    return o.n;
}
