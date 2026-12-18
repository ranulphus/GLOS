/* Apps' TCP connections (M10 step B, kernel/net/sock.c; the API's NET). */
#ifndef K_SOCK_H
#define K_SOCK_H
#include "types.h"

struct app;
struct trapframe;

void sock_net_poll(void);               /* the net thread, each turn: output into TCP, reads told, closes */
void sock_app_gone(struct app *a);      /* its connections closed (what they had to send still goes) */
u32 sock_count(void);                   /* connections in the table, closing ones too */

/* The calls themselves (the API's NET comes through them, kernel/app/api2net.c): 0, or a GLOS_E_ number.
   Addresses are IPv4 as they are in memory; times are milliseconds (0: no wait; FFFFFFFFh: for ever). */
int sock_resolve(struct app *a, const char *name, u32 ms, u32 *addr);
int sock_connect(struct app *a, u32 addr, u32 port, u32 ms, u32 flags, u32 *id);
int sock_send(struct app *a, u32 id, u16 ds, u32 off, u32 n, u32 ms, u32 *taken);
#define SOCK_AGAIN 0x7FFFu      /* (N6g.6b) a machine's app's wait cut short for its interrupt: the call again after
                                   its handler, a->cut_left ms left */
int sock_connect_cut(struct app *a, u32 addr, u32 port, u32 ms, u32 flags, u32 *id, int cut, int resume);
int sock_send_cut(struct app *a, u32 id, u16 ds, u32 off, u32 n, u32 ms, u32 *taken, u32 start, int cut);
int sock_resolve_cut(struct app *a, const char *name, u32 ms, u32 *addr, int *lk, int cut);
void sock_lookup_drop(int k);
int sock_recv(struct app *a, u32 id, u16 ds, u32 off, u32 room, u32 ms, u32 *got, u32 *state);
int sock_close(struct app *a, u32 id, int reset);       /* (reset -1: as sock_hard says) */
int sock_hard(struct app *a, u32 id, int v);            /* its close resets it: read (-1) or set; -1 none, -2 a port */
int sock_state(struct app *a, u32 id, u32 *waiting, u32 *state, u32 *room);
int sock_peer(struct app *a, u32 id, u32 *addr, u32 *port);
int sock_near(struct app *a, u32 id, u32 *port);        /* (2026-12-18) its own port (a connection's near end) */
int sock_dgram(struct app *a, u32 port, u32 flags, u32 *id);    /* a datagram port (UDP; 0: any) */
/* (API 2.10) A COM port as a connection, and its wires (set 0: read; 1: DTR and RTS from v's bits 0 and 1;
   2: a break on or off): the wires as UART_LINE_ bits, or -1 (no such line). */
int sock_serial(struct app *a, u32 com, u32 baud, u32 bits, u32 parity, u32 stop, u32 flow, u32 flags, u32 *id);
int sock_serial_lines(struct app *a, u32 id, int set, u32 v);
int sock_bcast(struct app *a, u32 id, int v);           /* it may send to broadcast addresses: read (-1) or set; -1 none */
int sock_sendto(struct app *a, u32 id, u16 ds, u32 off, u32 n, u32 ms, u32 addr, u32 port);
int sock_recvfrom(struct app *a, u32 id, u16 ds, u32 off, u32 room, u32 ms, u32 *got, u32 *len, u32 *addr, u32 *port);
int sock_listen(struct app *a, u32 port, u32 backlog, u32 flags, u32 *id);     /* a port listened on (0: any) */
int sock_accept(struct app *a, u32 id, u32 ms, u32 flags, u32 *conn, u32 *addr, u32 *port);
/* (C3d) The kernel's own connections (the SSH server's nc): this app's calls take kernel pointers as the offsets
   (ds unused), with no waits (ms 0); 0 without memory. sock_shutdown: its side of a TCP connection ended (a FIN
   once its output has gone), any app's. */
struct app *sock_kernel(void);
int sock_shutdown(struct app *a, u32 id);

#endif
