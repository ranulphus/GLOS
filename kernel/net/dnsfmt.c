/* NSLOOKUP's, host's and dig's side of DNS (C3c, docs/v1/cli.md): a query for a name's addresses (RFC 1035:
 * recursion asked), the answer's A and CNAME records read (names decompressed), and each command's words for them,
 * as Windows' NSLOOKUP and Linux's host and dig say them. Plain C for the kernel (kernel/ssh/sshd.c sends and takes
 * through kernel/net/dnsq.c) and the host's tests (tests/host/dns_test.c). */
#include "dnsfmt.h"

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

int dns_query(unsigned char *q, int room, unsigned id, const char *name, unsigned type)
{
    int n = 12, len = 0;
    const char *p = name;
    if (room < 12 + 2 + 4 + 255)
        return -1;
    q[0] = (unsigned char)(id >> 8), q[1] = (unsigned char)id;
    q[2] = 0x01, q[3] = 0;                      /* recursion desired */
    q[4] = 0, q[5] = 1;                         /* one question */
    q[6] = q[7] = q[8] = q[9] = q[10] = q[11] = 0;
    while (*p) {
        const char *e = p;
        int k;
        while (*e && *e != '.')
            e++;
        k = (int)(e - p);
        if (k < 1 || k > 63 || (len += k + 1) > 253)
            return -1;
        q[n++] = (unsigned char)k;
        while (p < e)
            q[n++] = (unsigned char)*p++;
        if (*p == '.')
            p++;
    }
    q[n++] = 0;
    q[n++] = (unsigned char)(type >> 8), q[n++] = (unsigned char)type;
    q[n++] = 0, q[n++] = 1;                     /* class IN */
    return n;
}

/* A name at off, compression followed, into out ("a.b.c"): the offset after it where it began, or -1. */
static int read_name(const unsigned char *r, int n, int off, char *out, int room)
{
    int after = -1, jumps = 0, k = 0;
    while (off < n) {
        int len = r[off];
        if (!len) {
            if (after < 0)
                after = off + 1;
            if (room)
                out[k < room ? k : room - 1] = 0;
            return after;
        }
        if ((len & 0xC0) == 0xC0) {             /* a pointer */
            if (off + 1 >= n || ++jumps > 16)
                return -1;
            if (after < 0)
                after = off + 2;
            off = (len & 0x3F) << 8 | r[off + 1];
            continue;
        }
        if (off + 1 + len > n)
            return -1;
        if (k && k < room - 1)
            out[k++] = '.';
        for (off++; len--; off++)
            if (k < room - 1)
                out[k++] = (char)r[off];
    }
    return -1;
}

int dns_answer(const unsigned char *r, int n, unsigned id, struct dns_rr *out, int max, int *rcode)
{
    int off = 12, qd, an, i, got = 0;
    char skip[128];
    if (n < 12 || ((unsigned)r[0] << 8 | r[1]) != id || !(r[2] & 0x80))
        return -1;
    *rcode = r[3] & 15;
    qd = r[4] << 8 | r[5];
    an = r[6] << 8 | r[7];
    for (i = 0; i < qd; i++) {
        if ((off = read_name(r, n, off, skip, sizeof skip)) < 0 || off + 4 > n)
            return -1;
        off += 4;
    }
    for (i = 0; i < an && got < max; i++) {
        struct dns_rr *rr = &out[got];
        unsigned type, rdlen;
        if ((off = read_name(r, n, off, rr->name, sizeof rr->name)) < 0 || off + 10 > n)
            return -1;
        type = (unsigned)r[off] << 8 | r[off + 1];
        rr->ttl = (unsigned long)r[off + 4] << 24 | (unsigned long)r[off + 5] << 16 | (unsigned long)r[off + 6] << 8
                  | r[off + 7];
        rdlen = (unsigned)r[off + 8] << 8 | r[off + 9];
        off += 10;
        if (off + (int)rdlen > n)
            return -1;
        if (type == DNS_A && rdlen == 4) {
            rr->type = DNS_A;
            rr->ip = r[off] | (unsigned long)r[off + 1] << 8 | (unsigned long)r[off + 2] << 16
                     | (unsigned long)r[off + 3] << 24;
            got++;
        } else if (type == DNS_CNAME) {
            rr->type = DNS_CNAME;
            if (read_name(r, n, off, rr->target, sizeof rr->target) < 0)
                return -1;
            got++;
        }
        off += (int)rdlen;
    }
    return got;
}

static const char *rcode_name(int rc)
{
    static const char *const n[] = { "NOERROR", "FORMERR", "SERVFAIL", "NXDOMAIN", "NOTIMP", "REFUSED" };
    return rc >= 0 && rc <= 5 ? n[rc] : "SERVFAIL";
}

int dns_nslookup(char *b, int room, unsigned long server, const char *name, const struct dns_rr *rr, int n, int rcode)
{
    struct out o = { b, room, 0 };
    const char *canon = name, *alias = 0;
    int i, addrs = 0;
    if (rcode < 0) {
        put(&o, "DNS request timed out.\n    timeout was 2 seconds.\nServer:  UnKnown\nAddress:  ");
        putip(&o, server), put(&o, "\n\n*** Request to UnKnown timed-out\n");
        return o.n;
    }
    put(&o, "Server:  UnKnown\nAddress:  "), putip(&o, server), put(&o, "\n\n");
    for (i = 0; i < n; i++)
        if (rr[i].type == DNS_CNAME) {
            alias = alias ? alias : rr[i].name;
            canon = rr[i].target;
        } else {
            addrs++;
        }
    if (rcode || !addrs) {
        put(&o, "*** UnKnown can't find "), put(&o, name), put(&o, ": ");
        put(&o, rcode == 3 ? "Non-existent domain\n" : rcode == 2 ? "Server failed\n" : rcode == 5
            ? "Query refused\n" : "No answer\n");
        return o.n;
    }
    put(&o, "Non-authoritative answer:\nName:    "), put(&o, canon), put(&o, "\n");
    put(&o, addrs > 1 ? "Addresses:  " : "Address:  ");
    for (i = 0, addrs = 0; i < n; i++)
        if (rr[i].type == DNS_A) {
            if (addrs++)
                put(&o, "\n          ");
            putip(&o, rr[i].ip);
        }
    put(&o, "\n");
    if (alias)
        put(&o, "Aliases:  "), put(&o, alias), put(&o, "\n");
    put(&o, "\n");
    return o.n;
}

int dns_host(char *b, int room, const char *name, const struct dns_rr *rr, int n, int rcode)
{
    struct out o = { b, room, 0 };
    int i;
    if (rcode < 0) {
        put(&o, ";; connection timed out; no servers could be reached\n");
        return o.n;
    }
    if (rcode) {
        put(&o, "Host "), put(&o, name), put(&o, " not found: "), putu(&o, (unsigned long)rcode);
        put(&o, "("), put(&o, rcode_name(rcode)), put(&o, ")\n");
        return o.n;
    }
    for (i = 0; i < n; i++)
        if (rr[i].type == DNS_CNAME) {
            put(&o, rr[i].name), put(&o, " is an alias for "), put(&o, rr[i].target), put(&o, ".\n");
        } else {
            put(&o, rr[i].name), put(&o, " has address "), putip(&o, rr[i].ip), put(&o, "\n");
        }
    return o.n;
}

int dns_dig(char *b, int room, unsigned long server, unsigned port, const char *name, const struct dns_rr *rr, int n,
            int rcode, int brief)
{
    struct out o = { b, room, 0 };
    int i;
    if (rcode < 0) {
        put(&o, ";; connection timed out; no servers could be reached\n");
        return o.n;
    }
    if (!brief) {
        put(&o, "\n; <<>> DiG (GLOS) <<>> "), put(&o, name), put(&o, "\n;; ->>HEADER<<- opcode: QUERY, status: ");
        put(&o, rcode_name(rcode)), put(&o, "\n");
        if (n)
            put(&o, "\n;; ANSWER SECTION:\n");
    }
    for (i = 0; i < n; i++) {
        if (!brief) {
            int col = 1;                        /* (dig's owner column: tabs to the 24th) */
            const char *p;
            for (p = rr[i].name; *p; p++)
                col++;
            put(&o, rr[i].name), put(&o, ".");
            do
                put(&o, "\t"), col = (col / 8 + 1) * 8;
            while (col < 24);
            putu(&o, rr[i].ttl), put(&o, "\tIN\t");
            put(&o, rr[i].type == DNS_CNAME ? "CNAME\t" : "A\t");
        }
        if (rr[i].type == DNS_CNAME)
            put(&o, rr[i].target), put(&o, ".\n");
        else
            putip(&o, rr[i].ip), put(&o, "\n");
    }
    if (!brief) {
        put(&o, "\n;; SERVER: "), putip(&o, server), put(&o, "#"), putu(&o, port ? port : 53), put(&o, "("), putip(&o, server), put(&o, ")\n\n");
    }
    return o.n;
}
