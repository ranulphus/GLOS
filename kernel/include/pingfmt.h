/* PING's, TRACERT's and traceroute's lines (kernel/net/pingfmt.c; C3b): each into b (room bytes, NUL-ended), its
   length back. Addresses are lwIP's u32; times microseconds. */
#ifndef GLOS_PINGFMT_H
#define GLOS_PINGFMT_H

int pf_ping_head(char *b, int room, const char *name, unsigned long ip, unsigned long size);
int pf_ping_reply(char *b, int room, unsigned long from, unsigned long bytes, unsigned long us, unsigned ttl);
int pf_ping_expired(char *b, int room, unsigned long from);
int pf_ping_unreachable(char *b, int room, unsigned long from, unsigned code);
int pf_ping_timeout(char *b, int room);
int pf_ping_stats(char *b, int room, unsigned long ip, unsigned long sent, unsigned long got, unsigned long min_ms,
                  unsigned long max_ms, unsigned long sum_ms);
int pf_tracert_head(char *b, int room, const char *name, unsigned long ip, unsigned hops);
int pf_tracert_hop(char *b, int room, unsigned hop, const long us[3], unsigned long from);
int pf_tracert_done(char *b, int room);
int pf_traceroute_head(char *b, int room, const char *name, unsigned long ip, unsigned hops, unsigned bytes);
int pf_traceroute_hop(char *b, int room, unsigned hop, const long us[3], const unsigned long from[3]);

#endif
