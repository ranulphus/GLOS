/* tab_test: ARP's, NETSTAT's, ip neigh's and ss's words (kernel/net/tabfmt.c; C3c) for made-up tables, printed to
   be compared with tests/host/tab.out: Windows' and Linux's columns to the character. */
#include <stdio.h>

#include "tabfmt.h"

#define IP(a, b, c, d) ((unsigned long)(a) | (unsigned long)(b) << 8 | (unsigned long)(c) << 16 | (unsigned long)(d) << 24)

int main(void)
{
    static char b[4096];
    struct tf_arp e[2] = { { IP(10, 0, 2, 2), { 0x52, 0x55, 0x0A, 0x00, 0x02, 0x02 } },
                           { IP(10, 0, 2, 3), { 0x52, 0x55, 0x0A, 0x00, 0x02, 0x03 } } };
    struct tf_conn c[5] = {
        { TB_TCP, TB_LISTEN, 22, 0, 0, 0 },
        { TB_TCP, TB_LISTEN, 5900, 0, IP(10, 0, 2, 15), 0 },
        { TB_TCP, TB_ESTABLISHED, 22, 51234, IP(10, 0, 2, 15), IP(10, 0, 2, 2) },
        { TB_UDP, 0, 5353, 0, 0, 0 },
        { TB_UDP, 0, 49152, 53, IP(10, 0, 2, 15), IP(10, 0, 2, 3) } };
    tf_arp_a(b, sizeof b, IP(10, 0, 2, 15), e, 2), fputs(b, stdout);
    tf_arp_a(b, sizeof b, IP(10, 0, 2, 15), e, 0), fputs(b, stdout);
    tf_ip_neigh(b, sizeof b, e, 2), fputs(b, stdout);
    tf_netstat(b, sizeof b, c, 5, 0), fputs(b, stdout);
    tf_netstat(b, sizeof b, c, 5, 1), fputs(b, stdout);
    tf_ss(b, sizeof b, c, 5, 1, 1, 1, 0), fputs(b, stdout);
    tf_ss(b, sizeof b, c, 5, 1, 0, 0, 0), fputs(b, stdout);
    return 0;
}
