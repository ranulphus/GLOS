/* PING's, TRACERT's and traceroute's words (C3b, docs/v1/cli.md): their lines as Windows' PING and TRACERT and
 * Linux's traceroute print them, from what the echoes found (kernel/net/ping.c, kernel/ssh/sshd.c). Plain C for
 * the kernel and the host's tests (tests/host/ping_test.c). Addresses are lwIP's u32 (the first octet lowest);
 * times microseconds (Windows shows whole milliseconds, "<1ms" under one; traceroute three decimals). */
#include "pingfmt.h"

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

static void putw(struct out *o, unsigned long v, int width)     /* right-aligned in width */
{
    char t[12];
    int i = 0;
    do
        t[i++] = (char)('0' + v % 10);
    while (v /= 10);
    for (; width > i; width--)
        put(o, " ");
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

static int is_ip(const char *name, unsigned long ip)    /* the name is the address as typed: no [address] after it */
{
    char t[16];
    struct out o = { t, sizeof t, 0 };
    const char *a, *b;
    putip(&o, ip);
    for (a = name, b = t; *a && *a == *b; a++, b++)
        ;
    return !*a && !*b;
}

int pf_ping_head(char *b, int room, const char *name, unsigned long ip, unsigned long size)
{
    struct out o = { b, room, 0 };
    put(&o, "\nPinging ");
    if (name && name[0] && !is_ip(name, ip)) {
        put(&o, name), put(&o, " [");
        putip(&o, ip), put(&o, "]");
    } else {
        putip(&o, ip);
    }
    put(&o, " with "), putu(&o, size), put(&o, " bytes of data:\n");
    return o.n;
}

int pf_ping_reply(char *b, int room, unsigned long from, unsigned long bytes, unsigned long us, unsigned ttl)
{
    struct out o = { b, room, 0 };
    put(&o, "Reply from "), putip(&o, from), put(&o, ": bytes="), putu(&o, bytes);
    if (us < 1000)
        put(&o, " time<1ms");
    else
        put(&o, " time="), putu(&o, us / 1000), put(&o, "ms");
    put(&o, " TTL="), putu(&o, ttl), put(&o, "\n");
    return o.n;
}

int pf_ping_expired(char *b, int room, unsigned long from)
{
    struct out o = { b, room, 0 };
    put(&o, "Reply from "), putip(&o, from), put(&o, ": TTL expired in transit.\n");
    return o.n;
}

int pf_ping_unreachable(char *b, int room, unsigned long from, unsigned code)
{
    static const char *const what[] = { "net", "host", "protocol", "port" };
    struct out o = { b, room, 0 };
    put(&o, "Reply from "), putip(&o, from), put(&o, ": Destination ");
    put(&o, code < 4 ? what[code] : "host"), put(&o, " unreachable.\n");
    return o.n;
}

int pf_ping_timeout(char *b, int room)
{
    struct out o = { b, room, 0 };
    put(&o, "Request timed out.\n");
    return o.n;
}

int pf_ping_stats(char *b, int room, unsigned long ip, unsigned long sent, unsigned long got, unsigned long min_ms,
                  unsigned long max_ms, unsigned long sum_ms)
{
    struct out o = { b, room, 0 };
    unsigned long lost = sent > got ? sent - got : 0;
    put(&o, "\nPing statistics for "), putip(&o, ip), put(&o, ":\n");
    put(&o, "    Packets: Sent = "), putu(&o, sent), put(&o, ", Received = "), putu(&o, got);
    put(&o, ", Lost = "), putu(&o, lost), put(&o, " ("), putu(&o, sent ? lost * 100 / sent : 0), put(&o, "% loss),\n");
    if (got) {
        put(&o, "Approximate round trip times in milli-seconds:\n    Minimum = "), putu(&o, min_ms);
        put(&o, "ms, Maximum = "), putu(&o, max_ms), put(&o, "ms, Average = "), putu(&o, sum_ms / got), put(&o, "ms\n");
    }
    return o.n;
}

int pf_tracert_head(char *b, int room, const char *name, unsigned long ip, unsigned hops)
{
    struct out o = { b, room, 0 };
    put(&o, "\nTracing route to ");
    if (name && name[0] && !is_ip(name, ip)) {
        put(&o, name), put(&o, " ["), putip(&o, ip), put(&o, "]\nover a maximum of ");
        putu(&o, hops), put(&o, " hops:\n\n");
    } else {
        putip(&o, ip), put(&o, " over a maximum of "), putu(&o, hops), put(&o, " hops\n\n");
    }
    return o.n;
}

/* A hop: its three probes' times (-1: none came), and who answered (0: nobody). */
int pf_tracert_hop(char *b, int room, unsigned hop, const long us[3], unsigned long from)
{
    struct out o = { b, room, 0 };
    int i;
    putw(&o, hop, 3);
    for (i = 0; i < 3; i++) {
        if (us[i] < 0)
            put(&o, "     *   ");
        else if (us[i] < 1000)
            put(&o, "    <1 ms");
        else
            putw(&o, (unsigned long)us[i] / 1000, 6), put(&o, " ms");
    }
    put(&o, "  ");
    if (from)
        putip(&o, from);
    else
        put(&o, "Request timed out.");
    put(&o, "\n");
    return o.n;
}

int pf_tracert_done(char *b, int room)
{
    struct out o = { b, room, 0 };
    put(&o, "\nTrace complete.\n");
    return o.n;
}

int pf_traceroute_head(char *b, int room, const char *name, unsigned long ip, unsigned hops, unsigned bytes)
{
    struct out o = { b, room, 0 };
    put(&o, "traceroute to "), put(&o, name && name[0] ? name : ""), put(&o, " (");
    putip(&o, ip), put(&o, "), "), putu(&o, hops), put(&o, " hops max, "), putu(&o, bytes), put(&o, " byte packets\n");
    return o.n;
}

/* A hop as Linux's traceroute says it: who answered before its first time (its address twice: GLOS asks no
   names back), each time to three places, * for a probe nobody answered. */
int pf_traceroute_hop(char *b, int room, unsigned hop, const long us[3], const unsigned long from[3])
{
    struct out o = { b, room, 0 };
    unsigned long last = 0;
    int i;
    putw(&o, hop, 2), put(&o, " ");
    for (i = 0; i < 3; i++) {
        if (us[i] < 0) {
            put(&o, " *");
            continue;
        }
        if (from[i] != last) {
            put(&o, " "), putip(&o, from[i]), put(&o, " ("), putip(&o, from[i]), put(&o, ")");
            last = from[i];
        }
        put(&o, "  "), putu(&o, (unsigned long)us[i] / 1000), put(&o, ".");
        {
            unsigned long f = (unsigned long)us[i] % 1000;
            char t[4] = { (char)('0' + f / 100), (char)('0' + f / 10 % 10), (char)('0' + f % 10), 0 };
            put(&o, t);
        }
        put(&o, " ms");
    }
    put(&o, "\n");
    return o.n;
}
