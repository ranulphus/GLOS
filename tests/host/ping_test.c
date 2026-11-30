/* ping_test: PING's, TRACERT's and traceroute's lines (kernel/net/pingfmt.c; C3b) for made-up echoes, printed to
   be compared with tests/host/ping.out: Windows' and Linux's words to the character. */
#include <stdio.h>

#include "pingfmt.h"

#define IP(a, b, c, d) ((unsigned long)(a) | (unsigned long)(b) << 8 | (unsigned long)(c) << 16 | (unsigned long)(d) << 24)

int main(void)
{
    char b[512];
    long t1[3] = { 400, 1200, 15800 }, t2[3] = { -1, -1, -1 }, t3[3] = { 5100, -1, 4900 };
    unsigned long f1[3] = { IP(10, 0, 2, 2), IP(10, 0, 2, 2), IP(10, 0, 2, 2) }, f3[3] = { IP(10, 0, 0, 1), 0, IP(10, 0, 0, 9) };
    pf_ping_head(b, sizeof b, "10.0.2.2", IP(10, 0, 2, 2), 32), fputs(b, stdout);
    pf_ping_reply(b, sizeof b, IP(10, 0, 2, 2), 32, 400, 255), fputs(b, stdout);
    pf_ping_reply(b, sizeof b, IP(10, 0, 2, 2), 32, 12345, 64), fputs(b, stdout);
    pf_ping_timeout(b, sizeof b), fputs(b, stdout);
    pf_ping_expired(b, sizeof b, IP(192, 168, 1, 1)), fputs(b, stdout);
    pf_ping_unreachable(b, sizeof b, IP(192, 168, 1, 1), 1), fputs(b, stdout);
    pf_ping_stats(b, sizeof b, IP(10, 0, 2, 2), 4, 2, 0, 12, 12), fputs(b, stdout);
    pf_ping_head(b, sizeof b, "glos.example", IP(93, 184, 216, 34), 32), fputs(b, stdout);
    pf_ping_stats(b, sizeof b, IP(93, 184, 216, 34), 4, 0, 0, 0, 0), fputs(b, stdout);
    pf_tracert_head(b, sizeof b, "10.0.2.2", IP(10, 0, 2, 2), 30), fputs(b, stdout);
    pf_tracert_hop(b, sizeof b, 1, t1, IP(10, 0, 2, 2)), fputs(b, stdout);
    pf_tracert_hop(b, sizeof b, 2, t2, 0), fputs(b, stdout);
    pf_tracert_done(b, sizeof b), fputs(b, stdout);
    pf_tracert_head(b, sizeof b, "glos.example", IP(93, 184, 216, 34), 30), fputs(b, stdout);
    pf_traceroute_head(b, sizeof b, "10.0.2.2", IP(10, 0, 2, 2), 30, 60), fputs(b, stdout);
    pf_traceroute_hop(b, sizeof b, 1, t1, f1), fputs(b, stdout);
    pf_traceroute_hop(b, sizeof b, 2, t2, f1), fputs(b, stdout);
    pf_traceroute_hop(b, sizeof b, 3, t3, f3), fputs(b, stdout);
    return 0;
}
