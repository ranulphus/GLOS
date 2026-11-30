/* route_test: ROUTE PRINT's, NETSTAT -r's and ip route's words and [net] routes' text (kernel/net/routefmt.c;
   C3c) for made-up routes, printed to be compared with tests/host/route.out: Windows' and Linux's columns to the
   character. */
#include <stdio.h>
#include <string.h>

#include "ipconf.h"
#include "routefmt.h"

#define IP(a, b, c, d) ((unsigned long)(a) | (unsigned long)(b) << 8 | (unsigned long)(c) << 16 | (unsigned long)(d) << 24)

int main(void)
{
    static char b[8192];
    struct ipc_view v;
    struct rt_route r[3] = { { IP(192, 168, 5, 0), IP(255, 255, 255, 0), IP(10, 0, 2, 9), 1, 1 },
                             { IP(172, 16, 0, 0), IP(255, 240, 0, 0), IP(10, 0, 2, 8), 3, 0 },
                             { IP(10, 9, 9, 9), IP(255, 255, 255, 255), IP(10, 0, 2, 8), 1, 1 } };
    int fails = 0, i;
    memset(&v, 0, sizeof v);
    strcpy(v.card, "rtl8029");
    v.mac[0] = 0x52, v.mac[1] = 0x54, v.mac[2] = 0x00, v.mac[3] = 0x12, v.mac[4] = 0x34, v.mac[5] = 0x56;
    v.up = 1, v.ip = IP(10, 0, 2, 15), v.mask = IP(255, 255, 255, 0), v.gw = IP(10, 0, 2, 2);

    for (i = 0; i <= 32; i++)
        if (rt_mask_len(rt_len_mask(i)) != i)
            printf("FAIL mask %d\n", i), fails++;
    if (rt_len_mask(24) != IP(255, 255, 255, 0) || rt_len_mask(12) != IP(255, 240, 0, 0) || rt_len_mask(0) != 0
        || rt_mask_len(IP(255, 0, 255, 0)) != -1)
        printf("FAIL masks\n"), fails++;
    rt_text(b, sizeof b, r, 3), printf("[net] routes = %s\n", b);
    rt_text(b, sizeof b, r + 1, 1), printf("[net] routes = %s (none saved)\n", b);
    rt_route_print(b, sizeof b, &v, r, 3), fputs(b, stdout);
    rt_ip_route(b, sizeof b, &v, r, 3), fputs(b, stdout);
    v.gw = 0;
    rt_route_print(b, sizeof b, &v, r + 1, 1), fputs(b, stdout);
    rt_ip_route(b, sizeof b, &v, 0, 0), fputs(b, stdout);
    v.up = 0, v.ip = 0;
    printf("(no address) ip route: %d bytes\n", rt_ip_route(b, sizeof b, &v, r, 3));
    rt_route_print(b, sizeof b, &v, r, 3), fputs(b, stdout);
    printf("route_test: %d failures\n", fails);    /* (in route.out: a failure shows in the diff) */
    return 0;
}
