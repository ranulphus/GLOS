/* dns_test: NSLOOKUP's, host's and dig's side of DNS (kernel/net/dnsfmt.c; C3c). A query's bytes are checked
   against RFC 1035's; canned answers (a CNAME then two addresses, names compressed; NXDOMAIN; a pointer loop; another
   query's id) are read and the three commands' words printed, compared with tests/host/dns.out. */
#include <stdio.h>
#include <string.h>

#include "dnsfmt.h"

#define IP(a, b, c, d) ((unsigned long)(a) | (unsigned long)(b) << 8 | (unsigned long)(c) << 16 | (unsigned long)(d) << 24)

static int fails;

static void check(int ok, const char *what)
{
    if (!ok)
        printf("FAIL %s\n", what), fails++;
}

/* www.example.com: CNAME example.com (compressed to the question's), two A records */
static const unsigned char found[] = {
    0x12, 0x34, 0x81, 0x80, 0, 1, 0, 3, 0, 0, 0, 0,
    3, 'w', 'w', 'w', 7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 3, 'c', 'o', 'm', 0, 0, 1, 0, 1,
    0xC0, 12, 0, 5, 0, 1, 0, 0, 0x0E, 0x10, 0, 2, 0xC0, 16,                 /* -> example.com, TTL 3600 */
    0xC0, 16, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 93, 184, 216, 34,             /* example.com A, TTL 60 */
    0xC0, 16, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 93, 184, 216, 35,
};

static const unsigned char nx[] = {
    0x00, 0x07, 0x81, 0x83, 0, 1, 0, 0, 0, 0, 0, 0,
    7, 'n', 'o', 's', 'u', 'c', 'h', 'x', 7, 'i', 'n', 'v', 'a', 'l', 'i', 'd', 0, 0, 1, 0, 1,
};

static const unsigned char loop[] = {
    0x00, 0x09, 0x81, 0x80, 0, 1, 0, 1, 0, 0, 0, 0,
    1, 'a', 0, 0, 1, 0, 1,
    0xC0, 19, 0, 1, 0, 1, 0, 0, 0, 1, 0, 4, 1, 2, 3, 4,                    /* a name pointing at itself */
};

int main(void)
{
    static char b[4096];
    unsigned char q[512];
    static const unsigned char want[] = { 0x12, 0x34, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0,
                                          3, 'w', 'w', 'w', 7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 3, 'c', 'o', 'm', 0,
                                          0, 1, 0, 1 };
    struct dns_rr rr[8];
    int n, rc, i;
    unsigned long server = IP(10, 0, 2, 3);

    n = dns_query(q, sizeof q, 0x1234, "www.example.com", DNS_A);
    check(n == (int)sizeof want && !memcmp(q, want, sizeof want), "query bytes");
    check(dns_query(q, sizeof q, 1, "a..b", DNS_A) < 0, "empty label refused");
    check(dns_query(q, sizeof q, 1, "x234567890123456789012345678901234567890123456789012345678901234.com", DNS_A) < 0,
          "64-byte label refused");
    check(dns_query(q, 100, 1, "a.b", DNS_A) < 0, "too little room");
    check(dns_query(q, sizeof q, 1, "example.com.", DNS_A) == 12 + 13 + 4, "a trailing dot");

    n = dns_answer(found, sizeof found, 0x1234, rr, 8, &rc);
    check(n == 3 && rc == 0, "found: three records");
    if (n == 3) {
        check(rr[0].type == DNS_CNAME && !strcmp(rr[0].name, "www.example.com") && !strcmp(rr[0].target, "example.com")
                  && rr[0].ttl == 3600, "found: the alias");
        check(rr[1].type == DNS_A && rr[1].ip == IP(93, 184, 216, 34) && rr[1].ttl == 60
                  && !strcmp(rr[1].name, "example.com"), "found: the first address");
        check(rr[2].ip == IP(93, 184, 216, 35), "found: the second address");
    }
    check(dns_answer(found, sizeof found, 0x1235, rr, 8, &rc) < 0, "another query's id");
    check(dns_answer(found, 40, 0x1234, rr, 8, &rc) < 0, "a short answer");
    check(dns_answer(found, sizeof found, 0x1234, rr, 1, &rc) == 1, "room for one");
    check(dns_answer(loop, sizeof loop, 9, rr, 8, &rc) < 0, "a pointer loop");
    check(dns_answer(q, 12 + 13 + 4, 1, rr, 8, &rc) < 0, "a query is not an answer");

    n = dns_answer(found, sizeof found, 0x1234, rr, 8, &rc);
    dns_nslookup(b, sizeof b, server, "www.example.com", rr, n, rc), fputs(b, stdout);
    dns_host(b, sizeof b, "www.example.com", rr, n, rc), fputs(b, stdout);
    dns_dig(b, sizeof b, server, 0, "www.example.com", rr, n, rc, 0), fputs(b, stdout);
    dns_dig(b, sizeof b, server, 5353, "www.example.com", rr, n, rc, 1), fputs(b, stdout);
    dns_nslookup(b, sizeof b, server, "example.com", rr + 1, 1, 0), fputs(b, stdout);

    n = dns_answer(nx, sizeof nx, 7, rr, 8, &rc);
    check(n == 0 && rc == 3, "nx: no records, rcode 3");
    dns_nslookup(b, sizeof b, server, "nosuchx.invalid", rr, n, rc), fputs(b, stdout);
    dns_host(b, sizeof b, "nosuchx.invalid", rr, n, rc), fputs(b, stdout);
    dns_dig(b, sizeof b, server, 5353, "nosuchx.invalid", rr, n, rc, 0), fputs(b, stdout);

    dns_nslookup(b, sizeof b, server, "slow.example", rr, 0, -1), fputs(b, stdout);
    dns_host(b, sizeof b, "slow.example", rr, 0, -1), fputs(b, stdout);

    i = dns_nslookup(b, 20, server, "www.example.com", rr, 0, 3);
    check(i == 19 && strlen(b) == 19, "a full buffer stops, ended");
    printf("dns_test: %d failures\n", fails);    /* (in dns.out: a failure shows in the diff) */
    return 0;
}
