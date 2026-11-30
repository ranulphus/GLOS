/* NSLOOKUP's, host's and dig's side of DNS (kernel/net/dnsfmt.c; C3c): a query made, an answer read, and the
   words each command says of it. Plain C for the kernel and the host's tests. Addresses are lwIP's u32 (the first
   octet lowest). */
#ifndef GLOS_DNSFMT_H
#define GLOS_DNSFMT_H

enum { DNS_A = 1, DNS_CNAME = 5 };

struct dns_rr {                         /* an answer's record: an address (A) or an alias (CNAME) */
    char name[128];
    unsigned type;
    unsigned long ttl;
    unsigned long ip;                   /* (A) */
    char target[128];                   /* (CNAME) */
};

/* A query for name's records of type (DNS_A), recursion asked: its length, or -1 (the name won't go). */
int dns_query(unsigned char *q, int room, unsigned id, const char *name, unsigned type);
/* An answer: its records (A and CNAME, in order) into out, how many; -1 not an answer to query id. *rcode: the
   server's word (0 found, 3 no such name, 2 its failure ...). */
int dns_answer(const unsigned char *r, int n, unsigned id, struct dns_rr *out, int max, int *rcode);

/* NSLOOKUP's (Windows): the server, then the answer, or why there is none. rcode -1: no answer in time. */
int dns_nslookup(char *b, int room, unsigned long server, const char *name, const struct dns_rr *rr, int n, int rcode);
/* host's (Linux) */
int dns_host(char *b, int room, const char *name, const struct dns_rr *rr, int n, int rcode);
/* dig's: +short (the addresses and aliases alone), or its answer section and the server (its port) */
int dns_dig(char *b, int room, unsigned long server, unsigned port, const char *name, const struct dns_rr *rr, int n,
            int rcode, int brief);

#endif
