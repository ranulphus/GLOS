/* ARP's, NETSTAT's, ip neigh's and ss's words (kernel/net/tabfmt.c; C3c): each table's whole output into b (room
   bytes, NUL-ended), its length back. Plain C for the kernel and the host's tests. Addresses are lwIP's u32 (the
   first octet lowest). */
#ifndef GLOS_TABFMT_H
#define GLOS_TABFMT_H

struct tf_arp {                         /* an ARP cache entry */
    unsigned long ip;
    unsigned char mac[6];
};

enum { TB_TCP = 6, TB_UDP = 17 };
/* a TCP state as lwIP's tcp_state numbers it */
enum { TB_CLOSED, TB_LISTEN, TB_SYN_SENT, TB_SYN_RCVD, TB_ESTABLISHED, TB_FIN_WAIT_1, TB_FIN_WAIT_2, TB_CLOSE_WAIT,
       TB_CLOSING, TB_LAST_ACK, TB_TIME_WAIT };

struct tf_conn {                        /* a TCP connection or listener, or a UDP socket */
    unsigned char proto, state;         /* TB_TCP or TB_UDP; a TCP state (UDP: 0) */
    unsigned short lport, rport;
    unsigned long lip, rip;             /* (0: any) */
};

int tf_arp_a(char *b, int room, unsigned long iface, const struct tf_arp *e, int n);   /* Windows' ARP -a */
int tf_ip_neigh(char *b, int room, const struct tf_arp *e, int n);                       /* Linux's ip neigh */
int tf_netstat(char *b, int room, const struct tf_conn *c, int n, int all);              /* Windows' NETSTAT [-a] */
/* Linux's ss: TCP and/or UDP; listening only (-l), or every socket (-a), else those connected */
int tf_ss(char *b, int room, const struct tf_conn *c, int n, int tcp, int udp, int listening, int all);

#endif
